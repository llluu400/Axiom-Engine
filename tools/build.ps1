#requires -Version 5.1
<#
构建脚本：依赖检查 → 导入 MSVC 环境（Ninja 必需）→ configure → build。
用法：
  powershell -ExecutionPolicy Bypass -File tools\build.ps1 [-Preset windows-x64-debug|windows-x64-release|windows-x64-ci] [-Clean] [-SkipConfigure]
  powershell -ExecutionPolicy Bypass -File tools\build.ps1 -AutoInstall
  powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Offline -InstallerCache D:\offline
#>
[CmdletBinding()]
param(
    [ValidateSet("windows-x64-debug", "windows-x64-release", "windows-x64-ci")]
    [string]$Preset = "windows-x64-debug",
    [switch]$Clean,
    [switch]$SkipConfigure,
    [switch]$AutoInstall,
    [switch]$Offline,
    [string]$InstallerCache = ""
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $repoRoot
$hostExe = (Get-Process -Id $PID).Path

Import-Module (Join-Path $PSScriptRoot "DependencyCheck.psm1") -Force

function Import-VsEnvironment {
    $vswhere = Join-Path "${env:ProgramFiles(x86)}" "Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) {
        throw "未找到 vswhere.exe。请安装 Visual Studio 2022 C++ 工作负载。"
    }
    $vsPath = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)
    if (-not $vsPath) {
        throw "未找到带 C++ 工具链的 Visual Studio。"
    }

    $devCmd = Join-Path $vsPath "Common7\Tools\VsDevCmd.bat"
    if (-not (Test-Path $devCmd)) {
        throw "VsDevCmd.bat 不存在: $devCmd"
    }

    $lines = & cmd.exe /c "`"$devCmd`" -arch=x64 -host_arch=x64 >nul && set"
    foreach ($line in $lines) {
        if ($line -match '^([^=]+)=(.*)$') {
            Set-Item -Path "env:$($matches[1])" -Value $matches[2]
        }
    }
    Write-Host "[build] MSVC environment imported from $vsPath"
}

# --- 依赖检查必须在 VCPKG_ROOT 检查之前，干净机器才能先安装再构建 -----------------
if ($AutoInstall) {
    Write-Host "[build] 委托 bootstrap.ps1 自动安装依赖 ..."
    & $hostExe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "bootstrap.ps1") `
        -AutoInstall -Offline:$Offline -InstallerCache $InstallerCache
    if ($LASTEXITCODE -ne 0) { throw "依赖自动安装失败（退出码 $LASTEXITCODE）" }

    # 子进程安装/写入的环境变量不会回传，重新合并当前进程的 PATH。
    $machinePath = [Environment]::GetEnvironmentVariable("Path", "Machine")
    $userPath = [Environment]::GetEnvironmentVariable("Path", "User")
    $segments = @()
    if (-not [string]::IsNullOrWhiteSpace($machinePath)) { $segments += $machinePath }
    if (-not [string]::IsNullOrWhiteSpace($userPath)) { $segments += $userPath }
    if ($segments.Count -gt 0) { $env:Path = ($segments -join ";") }
}

$null = Assert-StringraDependencies -Scope Build -Offline:$Offline -InstallerCache $InstallerCache

Import-VsEnvironment

if (-not $env:VCPKG_ROOT) {
    $userRoot = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")
    $machineRoot = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "Machine")
    if ($userRoot -and (Test-Path (Join-Path $userRoot "vcpkg.exe"))) {
        $env:VCPKG_ROOT = $userRoot
    } elseif ($machineRoot -and (Test-Path (Join-Path $machineRoot "vcpkg.exe"))) {
        $env:VCPKG_ROOT = $machineRoot
    }
}
if (-not $env:VCPKG_ROOT) {
    $fallback = "C:\dev\vcpkg"
    if (Test-Path (Join-Path $fallback "vcpkg.exe")) {
        $env:VCPKG_ROOT = $fallback
    } else {
        throw "VCPKG_ROOT 未设置且未找到 C:\dev\vcpkg。请先运行: powershell -File tools\bootstrap.ps1"
    }
}

if ($Clean) {
    $binaryDir = Join-Path $repoRoot "out/build/$Preset"
    if (Test-Path $binaryDir) {
        Write-Host "[build] removing $binaryDir"
        Remove-Item -Recurse -Force $binaryDir
    }
}

if (-not $SkipConfigure) {
    Write-Host "[build] configure preset: $Preset"
    & cmake --preset $Preset
    if ($LASTEXITCODE -ne 0) {
        throw "CMake configure 失败（退出码 $LASTEXITCODE）。首次构建需下载依赖，请检查网络与 VCPKG_ROOT。"
    }
}

Write-Host "[build] building preset: $Preset"
& cmake --build --preset $Preset
if ($LASTEXITCODE -ne 0) {
    throw "构建失败（退出码 $LASTEXITCODE）"
}

Write-Host "[build] 成功。产物目录: out/build/$Preset/bin"
