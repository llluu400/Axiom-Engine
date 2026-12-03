#requires -Version 5.1
<#
M10 发布打包：构建（Release /MT 静态 CRT）→ 预构建示例逻辑模块 →
CMake install 暂存 → 收集第三方许可证 → portable zip →
SHA256SUMS.txt（可选符号包 / Inno Setup 安装器）。

用法：
  powershell -File tools\package.ps1
  powershell -File tools\package.ps1 -Preset windows-x64-release -Version 0.1.0
  powershell -File tools\package.ps1 -SkipBuild -Symbols
  powershell -File tools\package.ps1 -SkipBuild -Installer      # 需 Inno Setup 6
  powershell -File tools\package.ps1 -AutoInstall [-Offline -InstallerCache D:\packages]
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

Import-Module (Join-Path $PSScriptRoot "DependencyCheck.psm1") -Force

function Get-CurrentHostExe {
    try {
        $path = (Get-Process -Id $PID).Path
        if ($path) { return $path }
    } catch {
    }
    if ($PSVersionTable.PSEdition -eq "Core") {
        return (Join-Path $PSHOME "pwsh.exe")
    }
    return (Join-Path $PSHOME "powershell.exe")
}

function Find-Iscc {
    $pf86 = [Environment]::GetEnvironmentVariable("ProgramFiles(x86)")
    $candidates = @()
    if ($pf86) { $candidates += (Join-Path $pf86 "Inno Setup 6\ISCC.exe") }
    if ($env:ProgramFiles) { $candidates += (Join-Path $env:ProgramFiles "Inno Setup 6\ISCC.exe") }
    $candidates = $candidates | Where-Object { $_ -and (Test-Path $_) }
    return ($candidates | Select-Object -First 1)
}

# --- 0. 打包前 Package 范围依赖检查 -------------------------------------------
$assertArgs = @{ Scope = "Package" }
if ($AutoInstall) { $assertArgs.AutoInstall = $true }
if ($Offline) { $assertArgs.Offline = $true }
if ($InstallerCache) { $assertArgs.InstallerCache = $InstallerCache }
Assert-StringraDependencies @assertArgs | Out-Null

# -Installer 需要 ISCC；缺失时仅在 -AutoInstall 下安装。
$iscc = $null
if ($Installer) {
    $iscc = Find-Iscc
    if (-not $iscc -and $AutoInstall) {
        $innoArgs = @{ Report = @(Get-StringraDependencyReport -Scope Package -IncludeInno); AllowInno = $true }
        if ($Offline) { $innoArgs.Offline = $true }
        if ($InstallerCache) { $innoArgs.InstallerCache = $InstallerCache }
        Install-StringraDependencies @innoArgs
        $iscc = Find-Iscc
    }
    if (-not $iscc) {
        throw "未找到 Inno Setup 6（ISCC.exe）。请安装后重试，或使用 -AutoInstall。"
    }
}

$buildDir = Join-Path $repoRoot "out/build/$Preset"
$stageName = "stringra-mvp-$Version"
$stageDir = Join-Path $repoRoot "dist/$stageName"
$zipPath = Join-Path $repoRoot "dist/$stageName-portable.zip"
$symbolsZip = Join-Path $repoRoot "dist/$stageName-symbols.zip"
$installerPath = Join-Path $repoRoot "dist/$stageName-setup.exe"

if (-not $SkipBuild) {
    $hostExe = Get-CurrentHostExe
    $buildArgs = @(
        "-NoProfile", "-ExecutionPolicy", "Bypass",
        "-File", (Join-Path $PSScriptRoot "build.ps1"),
        "-Preset", $Preset
    )
    if ($AutoInstall) { $buildArgs += "-AutoInstall" }
    if ($Offline) { $buildArgs += "-Offline" }
    if ($InstallerCache) { $buildArgs += @("-InstallerCache", $InstallerCache) }

    & $hostExe @buildArgs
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
# 发布前自检：必须找到 dumpbin。
# 1) 可执行文件不得依赖 VC runtime / 调试 CRT（M10 验收）。
# 2) 产物不得依赖 d3dcompiler（运行期着色器编译需显式关闭）。
# ---------------------------------------------------------------------------
$dumpbin = Get-Command dumpbin.exe -ErrorAction SilentlyContinue
$dumpbinPath = $null
if ($dumpbin) {
    $dumpbinPath = $dumpbin.Source
} else {
    $pf86 = [Environment]::GetEnvironmentVariable("ProgramFiles(x86)")
    if (-not $pf86) { $pf86 = "C:\Program Files (x86)" }
    $vswhere = Join-Path $pf86 "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $vsPath = & $vswhere -latest -products * `
            -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
            -property installationPath
        if ($vsPath) {
            $vsPath = ([string]$vsPath).Trim()
            $msvcRoot = Join-Path $vsPath "VC\Tools\MSVC"
            if (Test-Path $msvcRoot) {
                $dumpbinPath = Get-ChildItem -Path $msvcRoot -Directory |
                    Sort-Object Name -Descending |
                    ForEach-Object { Join-Path $_.FullName "bin\Hostx64\x64\dumpbin.exe" } |
                    Where-Object { Test-Path $_ } |
                    Select-Object -First 1
            }
        }
    }
}
if (-not $dumpbinPath) {
    throw "未找到 dumpbin.exe（PATH 与 VS 安装目录均未找到）。请安装 VS 2022 C++ 工作负载后重试。"
}
Write-Host "[package] dumpbin: $dumpbinPath"

$forbidden = "VCRUNTIME|MSVCP|ucrtbased|api-ms-win-crt|MSVCR"
foreach ($exe in @("stringra_editor.exe", "stringra_player.exe", "stringra_server.exe")) {
    $dependencies = (& $dumpbinPath /nologo /dependents (Join-Path $stageDir $exe)) -join "`n"
    if ($dependencies -match $forbidden) {
        throw "$exe 仍依赖 VC runtime，请使用 x64-windows-static + STRINGRA_STATIC_CRT=ON 构建。"
    }
}
Write-Host "[package] dependency check: no VC runtime DLLs"

$productFiles = @(Get-ChildItem -Path $stageDir -Recurse -File -Include "*.exe", "*.dll" -ErrorAction SilentlyContinue)
foreach ($file in $productFiles) {
    $dependencies = (& $dumpbinPath /nologo /dependents $file.FullName) -join "`n"
    if ($dependencies -match "(?i)d3dcompiler") {
        $message = "{0} 依赖 d3dcompiler_*.dll。请使用 -DSTRINGRA_ENABLE_RUNTIME_SHADER_COMPILE=OFF 重新构建，避免运行期着色器编译依赖。" -f $file.Name
        throw $message
    }
}
Write-Host "[package] dependency check: no d3dcompiler runtime dependency"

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
# 包清单：记录版本、提交与每个文件的 SHA256，供解压后 verify.ps1 校验。
# 路径相对 stage 根并使用 '/'，排除 manifest.json 自身；UTF-8 无 BOM。
# ---------------------------------------------------------------------------
$gitCommit = ""
try {
    $gitCommit = (& git -C $repoRoot rev-parse HEAD 2>$null | Select-Object -First 1)
    if ($gitCommit) { $gitCommit = $gitCommit.Trim() }
} catch {
}
if (-not $gitCommit) { $gitCommit = "unknown" }

$generatedAt = (Get-Date).ToUniversalTime().ToString("yyyy-MM-ddTHH:mm:ssZ")
$stageRootFull = (Resolve-Path $stageDir).Path.TrimEnd([char[]]@('\', '/'))
$manifestFiles = @()
foreach ($file in (Get-ChildItem -Path $stageDir -Recurse -File | Sort-Object FullName)) {
    $relative = $file.FullName.Substring($stageRootFull.Length).TrimStart([char[]]@('\', '/')).Replace([char]'\', [char]'/')
    if ($relative -eq "manifest.json") { continue }
    $hash = (Get-FileHash -Path $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    $manifestFiles += [PSCustomObject]@{
        path   = $relative
        sha256 = $hash
    }
}

$manifest = [PSCustomObject]@{
    version     = $Version
    gitCommit   = $gitCommit
    generatedAt = $generatedAt
    files       = @($manifestFiles)
}
$manifestJson = $manifest | ConvertTo-Json -Depth 5
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllText((Join-Path $stageDir "manifest.json"), $manifestJson, $utf8NoBom)
Write-Host "[package] manifest: $(Join-Path $stageDir 'manifest.json') ($($manifestFiles.Count) files)"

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
    if (-not $iscc) {
        throw "未找到 Inno Setup 6（ISCC.exe）。请安装后重试，或使用 -AutoInstall。"
    }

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
