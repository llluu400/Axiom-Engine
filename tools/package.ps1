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
  pwsh -File tools\package.ps1 -Installer -AutoInstall    # 缺 Inno 时自动安装
  pwsh -File tools\package.ps1 -AutoInstall -Offline -InstallerCache D:\installers
#>
[CmdletBinding()]
param(
    [ValidateSet("windows-x64-debug", "windows-x64-release")]
    [string]$Preset = "windows-x64-release",
    [string]$Version = "0.1.0",
    [switch]$SkipBuild,
    [switch]$Symbols,
    [switch]$Installer,
    [switch]$AutoInstall,
    [switch]$Offline,
    [string]$InstallerCache = ""
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $repoRoot

$buildDir = Join-Path $repoRoot "out/build/$Preset"
$stageName = "axiom-mvp-$Version"
$stageDir = Join-Path $repoRoot "dist/$stageName"
$zipPath = Join-Path $repoRoot "dist/$stageName-portable.zip"
$symbolsZip = Join-Path $repoRoot "dist/$stageName-symbols.zip"
$installerPath = Join-Path $repoRoot "dist/$stageName-setup.exe"

Import-Module (Join-Path $PSScriptRoot "DependencyCheck.psm1") -Force

function Find-AxiomDumpbinPath {
    # PATH 中没有 dumpbin 时，用 vswhere 定位 MSVC 的 dumpbin.exe（取最高工具集版本）。
    $pf86 = [Environment]::GetEnvironmentVariable("ProgramFiles(x86)")
    if ([string]::IsNullOrWhiteSpace($pf86)) { return $null }
    $vswhere = Join-Path $pf86 "Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { return $null }

    $vsPath = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
    if (-not $vsPath) { return $null }

    $toolsRoot = Join-Path $vsPath "VC\Tools\MSVC"
    if (-not (Test-Path $toolsRoot)) { return $null }

    $versions = @(Get-ChildItem -Path $toolsRoot -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match "^\d+(\.\d+)+$" } |
        Sort-Object { [version]$_.Name } -Descending)
    foreach ($dir in $versions) {
        $candidate = Join-Path $dir.FullName "bin\Hostx64\x64\dumpbin.exe"
        if (Test-Path $candidate) { return $candidate }
    }
    return $null
}

# ---------------------------------------------------------------------------
# 打包前依赖检查（Package 范围）。
# ---------------------------------------------------------------------------
Assert-AxiomDependencies -Scope Package -AutoInstall:$AutoInstall -Offline:$Offline -InstallerCache $InstallerCache

# -Installer 时额外要求 Inno Setup 6 的 ISCC.exe（缺失且 -AutoInstall 则安装）。
if ($Installer) {
    $innoItem = @(Get-AxiomDependencyReport -Scope Package | Where-Object { $_.Name -like "Inno*" })[0]
    if (-not $innoItem) {
        throw "依赖报告中缺少 Inno Setup 项，无法校验 ISCC.exe。"
    }
    if (-not $innoItem.Found) {
        if ($AutoInstall) {
            Write-Host "[package] 未找到 Inno Setup 6，尝试自动安装 ..."
            $innoItem.Required = $true
            Install-AxiomDependencies -Report @($innoItem) -AllowInno -Offline:$Offline -InstallerCache $InstallerCache
            $innoItem = @(Get-AxiomDependencyReport -Scope Package | Where-Object { $_.Name -like "Inno*" })[0]
        }
        if ((-not $innoItem) -or (-not $innoItem.Found)) {
            throw "未找到 Inno Setup 6（ISCC.exe）。请安装后重试：winget install --id JRSoftware.InnoSetup -e --silent，或去掉 -Installer。"
        }
    }
}

if (-not $SkipBuild) {
    # 用当前 PowerShell 宿主，避免系统只有 Windows PowerShell 5.1（无 pwsh）时失败。
    $hostExe = (Get-Process -Id $PID).Path
    & $hostExe -NoProfile -File (Join-Path $PSScriptRoot "build.ps1") -Preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "构建失败（退出码 $LASTEXITCODE）" }
}

foreach ($exe in @("axiom_editor.exe", "axiom_player.exe", "axiom_server.exe")) {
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
# 发布前自检（硬门禁）：可执行文件不得依赖 VC runtime / 调试 CRT，
# 也不得依赖 d3dcompiler_47.dll（应以 AX_ENABLE_RUNTIME_SHADER_COMPILE=OFF 构建）。
# ---------------------------------------------------------------------------
$dumpbinCommand = Get-Command dumpbin.exe -ErrorAction SilentlyContinue | Select-Object -First 1
if ($dumpbinCommand) {
    $dumpbinPath = $dumpbinCommand.Source
} else {
    $dumpbinPath = Find-AxiomDumpbinPath
}
if (-not $dumpbinPath) {
    throw "未找到 dumpbin.exe（PATH 与 Visual Studio 中均未找到）。请安装 VS2022 C++ 工作负载，或从「x64 Native Tools Command Prompt for VS 2022」运行本脚本。"
}

$forbidden = "VCRUNTIME|MSVCP|ucrtbased|api-ms-win-crt|MSVCR"
foreach ($exe in @("axiom_editor.exe", "axiom_player.exe", "axiom_server.exe")) {
    $dependencies = (& $dumpbinPath /nologo /dependents (Join-Path $stageDir $exe)) -join "`n"
    if ($LASTEXITCODE -ne 0) {
        throw "dumpbin 分析 $exe 失败（退出码 $LASTEXITCODE）"
    }
    if ($dependencies -match $forbidden) {
        throw "$exe 仍依赖 VC runtime，请使用 x64-windows-static + AX_STATIC_CRT=ON 构建。"
    }
    if ($dependencies -match "(?i)d3dcompiler") {
        throw "$exe 依赖 d3dcompiler_47.dll，发布包禁止依赖该 DLL。请以 AX_ENABLE_RUNTIME_SHADER_COMPILE=OFF 构建。"
    }
}
Write-Host "[package] dependency check: no VC runtime / d3dcompiler DLLs"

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
# manifest.json：发布包内容清单（SHA256），供 tools/dist/verify.ps1 校验。
# 路径相对 stage 根、统一使用 "/"；排除 manifest.json 自身；UTF-8 无 BOM。
# ---------------------------------------------------------------------------
$stageRoot = (Resolve-Path -LiteralPath $stageDir).Path
$manifestFiles = @()
foreach ($file in @(Get-ChildItem -Path $stageDir -Recurse -File)) {
    $relative = $file.FullName.Substring($stageRoot.Length).TrimStart([char[]]@("\", "/")) -replace "\\", "/"
    if ($relative -eq "manifest.json") { continue }
    $hash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    $manifestFiles += [pscustomobject]@{
        path   = $relative
        sha256 = $hash
    }
}
$manifestFiles = @($manifestFiles | Sort-Object -Property path)

$gitCommit = ""
try {
    $gitOutput = & git rev-parse --short HEAD 2>$null
    if (($LASTEXITCODE -eq 0) -and $gitOutput) {
        $gitCommit = ($gitOutput | Select-Object -First 1).Trim()
    }
} catch {
    $gitCommit = ""
}

$manifest = [ordered]@{
    version     = $Version
    gitCommit   = $gitCommit
    generatedAt = [DateTime]::UtcNow.ToString("o")
    files       = @($manifestFiles)
}
$manifestJson = $manifest | ConvertTo-Json -Depth 5
$manifestPath = Join-Path $stageDir "manifest.json"
$manifestEncoding = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllText($manifestPath, $manifestJson, $manifestEncoding)
Write-Host "[package] manifest: $manifestPath ($($manifestFiles.Count) files)"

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
    if (-not $iscc) {
        $isccCommand = Get-Command ISCC.exe -ErrorAction SilentlyContinue
        if ($isccCommand) { $iscc = $isccCommand.Source }
    }
    if (-not $iscc) { throw "未找到 Inno Setup 6（ISCC.exe）。请安装后重试或去掉 -Installer。" }

    $script = Join-Path $repoRoot "tools/installer/axiom.iss"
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
