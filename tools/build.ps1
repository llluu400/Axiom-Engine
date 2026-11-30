#requires -Version 5.1
<#
构建脚本：依赖检查 → 导入 MSVC 环境（Ninja 必需）→ configure → build。
用法：
  pwsh -File tools\build.ps1 [-Preset windows-x64-debug|windows-x64-release|windows-x64-ci] [-Clean] [-SkipConfigure]
  pwsh -File tools\build.ps1 -AutoInstall               # 缺依赖时委托 bootstrap.ps1 自动安装
  pwsh -File tools\build.ps1 -AutoInstall -Offline -InstallerCache D:\installers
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

if ($AutoInstall) {
    Write-Host "[build] 委托 bootstrap.ps1 检查并自动安装依赖"
    $bootstrapArgs = @("-NoProfile", "-File", (Join-Path $PSScriptRoot "bootstrap.ps1"), "-AutoInstall")
    if ($Offline) { $bootstrapArgs += "-Offline" }
    if (-not [string]::IsNullOrWhiteSpace($InstallerCache)) {
        $bootstrapArgs += @("-InstallerCache", $InstallerCache)
    }
    # 用当前 PowerShell 宿主，避免系统只有 Windows PowerShell 5.1（无 pwsh）时失败。
    $hostExe = (Get-Process -Id $PID).Path
    & $hostExe @bootstrapArgs
    if ($LASTEXITCODE -ne 0) { throw "bootstrap 失败（退出码 $LASTEXITCODE）" }
    # 子进程的 PATH 变更不会回传，这里刷新当前会话以识别新装的工具。
    $env:Path = [Environment]::GetEnvironmentVariable("Path", "Machine") + ";" +
                [Environment]::GetEnvironmentVariable("Path", "User")
}

if (-not $env:VCPKG_ROOT) {
    $fallback = "C:\dev\vcpkg"
    if (Test-Path (Join-Path $fallback "vcpkg.exe")) {
        $env:VCPKG_ROOT = $fallback
    } else {
        throw "VCPKG_ROOT 未设置且未找到 C:\dev\vcpkg。请先运行: pwsh -File tools\bootstrap.ps1"
    }
}

Assert-AxiomDependencies -Scope Build

Import-VsEnvironment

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
