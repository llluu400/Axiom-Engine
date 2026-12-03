#requires -Version 5.1
<#
M10 发布打包：构建（Release /MT 静态 CRT）→ 预构建示例逻辑模块 →
CMake install 暂存 → 收集第三方许可证 → portable zip →
SHA256SUMS.txt（可选符号包 / Inno Setup 安装器）。

用法：
  pwsh -File tools\package.ps1
  pwsh -File tools\package.ps1 -Preset windows-x64-release -Version 0.1.0
  pwsh -File tools\package.ps1 -SkipBuild -Symbols
  pwsh -File tools\package.ps1 -SkipBuild -Installer      # 需安装 Inno Setup 6
#>
[CmdletBinding()]
param(
    [ValidateSet("windows-x64-debug", "windows-x64-release")]
    [string]$Preset = "windows-x64-release",
    [string]$Version = "0.1.0",
    [switch]$SkipBuild,
    [switch]$Symbols,
    [switch]$Installer
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $repoRoot

$buildDir = Join-Path $repoRoot "out/build/$Preset"
$stageName = "stringra-mvp-$Version"
$stageDir = Join-Path $repoRoot "dist/$stageName"
$zipPath = Join-Path $repoRoot "dist/$stageName-portable.zip"
$symbolsZip = Join-Path $repoRoot "dist/$stageName-symbols.zip"
$installerPath = Join-Path $repoRoot "dist/$stageName-setup.exe"

if (-not $SkipBuild) {
    & pwsh -NoProfile -File (Join-Path $PSScriptRoot "build.ps1") -Preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "构建失败（退出码 $LASTEXITCODE）" }
}

foreach ($exe in @("stringra_editor.exe", "stringra_player.exe", "stringra_server.exe")) {
    if (-not (Test-Path (Join-Path $buildDir "bin/$exe"))) {
        throw "未找到 $buildDir/bin/$exe。请先构建 $Preset。"
    }
}

# ---------------------------------------------------------------------------
# 预构建示例逻辑模块：解压机没有编译器也能直接 Play。
# 使用 /MT，避免播放器（静态 CRT）与模块 DLL 混用不同 CRT。
# ---------------------------------------------------------------------------
$sampleProjects = @(
    @{ Project = "samples/hello_scene"; Module = "hello_logic" },
    @{ Project = "samples/minimal"; Module = "sample_game_module" }
)
foreach ($entry in $sampleProjects) {
    $module = $entry.Module
    $source = Join-Path $repoRoot "$($entry.Project)/modules/$module"
    if (-not (Test-Path (Join-Path $source "CMakeLists.txt"))) { continue }

    $moduleBuild = Join-Path $buildDir "modules/$module"
    Write-Host "[package] building sample module $module (static CRT)"
    & cmake -S $source -B $moduleBuild -G Ninja -DCMAKE_BUILD_TYPE=Release `
        -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
    if ($LASTEXITCODE -ne 0) { throw "模块 $module 配置失败" }
    & cmake --build $moduleBuild --config Release
    if ($LASTEXITCODE -ne 0) { throw "模块 $module 构建失败" }

    $built = Get-ChildItem -Path $moduleBuild -Recurse -Filter "$module.dll" |
        Select-Object -First 1
    if (-not $built) { throw "模块 $module 未产出 $module.dll" }

    $target = Join-Path $repoRoot "$($entry.Project)/Library/Modules/${module}_packaged.dll"
    New-Item -ItemType Directory -Force (Split-Path -Parent $target) | Out-Null
    Copy-Item $built.FullName $target -Force
    Write-Host "[package] staged module: $target"
}

# ---------------------------------------------------------------------------
# 安装布局 + 运行期 DLL（静态 triplet 下通常为空）
# ---------------------------------------------------------------------------
if (Test-Path $stageDir) { Remove-Item -Recurse -Force $stageDir }
New-Item -ItemType Directory -Force $stageDir | Out-Null

& cmake --install $buildDir --prefix $stageDir --config Release
if ($LASTEXITCODE -ne 0) { throw "cmake --install 失败" }

Get-ChildItem -Path (Join-Path $buildDir "bin") -Filter "*.dll" -ErrorAction SilentlyContinue |
    ForEach-Object { Copy-Item $_.FullName $stageDir -Force }

# ---------------------------------------------------------------------------
# 发布前自检：可执行文件不得依赖 VC runtime / 调试 CRT（M10 验收）。
# ---------------------------------------------------------------------------
$dumpbin = Get-Command dumpbin.exe -ErrorAction SilentlyContinue
if ($dumpbin) {
    $forbidden = "VCRUNTIME|MSVCP|ucrtbased|api-ms-win-crt|MSVCR"
    foreach ($exe in @("stringra_editor.exe", "stringra_player.exe", "stringra_server.exe")) {
        $dependencies = (& $dumpbin.Source /nologo /dependents (Join-Path $stageDir $exe)) -join "`n"
        if ($dependencies -match $forbidden) {
            throw "$exe 仍依赖 VC runtime，请使用 x64-windows-static + STRINGRA_STATIC_CRT=ON 构建。"
        }
    }
    Write-Host "[package] dependency check: no VC runtime DLLs"
} else {
    Write-Warning "未找到 dumpbin，跳过 VC runtime 依赖检查。"
}

# ---------------------------------------------------------------------------
# 第三方许可证原文（兼容 x64-windows-static / -static-md 两种 vcpkg 前缀）
# ---------------------------------------------------------------------------
$vcpkgPrefixes = @()
$vcpkgRoot = Join-Path $buildDir "vcpkg_installed"
if (Test-Path $vcpkgRoot) {
    $vcpkgPrefixes = Get-ChildItem -Path $vcpkgRoot -Directory |
        ForEach-Object { "vcpkg_installed/$($_.Name)" }
}

$licenseCandidates = @{
    "SDL3"          = @("_deps/sdl3-src/LICENSE.txt")
    "DearImGui"     = @("_deps/imgui-src/LICENSE.txt")
    "entt"          = @("_deps/entt-src/LICENSE.txt")
    "glm"           = @("_deps/glm-src/copying.txt")
    "nlohmann_json" = @("_deps/json-src/LICENSE.MIT")
    "spdlog"        = @("_deps/spdlog-src/LICENSE")
    "assimp"        = @("_deps/assimp-src/LICENSE")
    "JoltPhysics"   = @("_deps/joltphysics-src/LICENSE")
    "miniaudio"     = @("_deps/miniaudio-src/LICENSE")
    "stb"           = @("_deps/stb-src/LICENSE")
    "ENet"          = @("_deps/enet-src/LICENSE")
}
foreach ($prefix in $vcpkgPrefixes) {
    $licenseCandidates["SDL3"]          += "$prefix/share/sdl3/copyright"
    $licenseCandidates["DearImGui"]     += "$prefix/share/imgui/copyright"
    $licenseCandidates["entt"]          += "$prefix/share/entt/copyright"
    $licenseCandidates["glm"]           += "$prefix/share/glm/copyright"
    $licenseCandidates["nlohmann_json"] += "$prefix/share/nlohmann-json/copyright"
    $licenseCandidates["spdlog"]        += "$prefix/share/spdlog/copyright"
    $licenseCandidates["assimp"]        += "$prefix/share/assimp/copyright"
    $licenseCandidates["JoltPhysics"]   += "$prefix/share/jolt-physics/copyright"
    $licenseCandidates["miniaudio"]     += "$prefix/share/miniaudio/copyright"
    $licenseCandidates["stb"]           += "$prefix/share/stb/copyright"
    $licenseCandidates["ENet"]          += "$prefix/share/enet/copyright"
}

$licenseRoot = Join-Path $stageDir "licenses"
New-Item -ItemType Directory -Force $licenseRoot | Out-Null
$missing = @()
foreach ($name in $licenseCandidates.Keys) {
    $copied = $false
    foreach ($relative in $licenseCandidates[$name]) {
        $candidate = Join-Path $buildDir $relative
        if (Test-Path $candidate) {
            $destination = Join-Path $licenseRoot $name
            New-Item -ItemType Directory -Force $destination | Out-Null
            Copy-Item $candidate (Join-Path $destination "LICENSE.txt") -Force
            $copied = $true
            break
        }
    }
    if (-not $copied) { $missing += $name }
}
if ($missing.Count -gt 0) {
    Write-Warning "未找到以下组件的许可证原文，请手工补入 licenses/：$($missing -join ', ')"
}

# ---------------------------------------------------------------------------
# Portable ZIP（主产物）
# ---------------------------------------------------------------------------
New-Item -ItemType Directory -Force (Split-Path -Parent $zipPath) | Out-Null
if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
Compress-Archive -Path $stageDir -DestinationPath $zipPath -CompressionLevel Optimal
Write-Host "[package] portable zip: $zipPath"

# ---------------------------------------------------------------------------
# 可选：符号包（PDB）
# ---------------------------------------------------------------------------
if ($Symbols) {
    $symbolStage = Join-Path $repoRoot "dist/$stageName-symbols"
    if (Test-Path $symbolStage) { Remove-Item -Recurse -Force $symbolStage }
    New-Item -ItemType Directory -Force $symbolStage | Out-Null

    Get-ChildItem -Path (Join-Path $buildDir "bin") -Filter "*.pdb" -ErrorAction SilentlyContinue |
        ForEach-Object { Copy-Item $_.FullName $symbolStage -Force }
    Get-ChildItem -Path (Join-Path $buildDir "modules") -Recurse -Filter "*.pdb" `
        -ErrorAction SilentlyContinue |
        ForEach-Object { Copy-Item $_.FullName $symbolStage -Force }

    if (Test-Path $symbolsZip) { Remove-Item -Force $symbolsZip }
    Compress-Archive -Path $symbolStage -DestinationPath $symbolsZip -CompressionLevel Optimal
    Write-Host "[package] symbols: $symbolsZip"
}

# ---------------------------------------------------------------------------
# 可选：Inno Setup 安装器
# ---------------------------------------------------------------------------
if ($Installer) {
    $isccCandidates = @(
        "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
        "$env:ProgramFiles\Inno Setup 6\ISCC.exe"
    )
    $iscc = $isccCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $iscc) { throw "未找到 Inno Setup 6（ISCC.exe）。请安装后重试或去掉 -Installer。" }

    $script = Join-Path $repoRoot "tools/installer/stringra.iss"
    & $iscc "/DMyAppVersion=$Version" "/DStageDir=$stageDir" "/O$(Join-Path $repoRoot 'dist')" `
        "/F$stageName-setup" $script
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup 编译失败（退出码 $LASTEXITCODE）" }
    Write-Host "[package] installer: $installerPath"
}

# ---------------------------------------------------------------------------
# SHA256SUMS.txt
# ---------------------------------------------------------------------------
$hashTargets = @($zipPath)
if ($Symbols -and (Test-Path $symbolsZip)) { $hashTargets += $symbolsZip }
if ($Installer -and (Test-Path $installerPath)) { $hashTargets += $installerPath }

$lines = foreach ($file in $hashTargets) {
    $hash = (Get-FileHash -Path $file -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $(Split-Path -Leaf $file)"
}
$checksumPath = Join-Path $repoRoot "dist/SHA256SUMS.txt"
Set-Content -Path $checksumPath -Value $lines -Encoding ASCII
Write-Host "[package] checksums: $checksumPath"
Write-Host "[package] 完成。"
