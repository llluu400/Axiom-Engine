#requires -Version 5.1
<#
引导脚本：检查工具链、准备 vcpkg、写入 VCPKG_ROOT 与 vcpkg-configuration.json（首次）。
用法：
  powershell -ExecutionPolicy Bypass -File tools\bootstrap.ps1 [-VcpkgRoot C:\dev\vcpkg] [-Force]
  powershell -ExecutionPolicy Bypass -File tools\bootstrap.ps1 -CheckOnly
  powershell -ExecutionPolicy Bypass -File tools\bootstrap.ps1 -AutoInstall [-InstallVsBuildTools]
  powershell -ExecutionPolicy Bypass -File tools\bootstrap.ps1 -Offline -InstallerCache D:\offline
#>
[CmdletBinding()]
param(
    [string]$VcpkgRoot = "",
    [switch]$Force,
    [switch]$AutoInstall,
    [switch]$InstallVsBuildTools,
    [switch]$CheckOnly,
    [switch]$Offline,
    [string]$InstallerCache = ""
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
Write-Host "[bootstrap] repo root: $repoRoot"

Import-Module (Join-Path $PSScriptRoot "DependencyCheck.psm1") -Force

# 先确定 vcpkg 路径，让依赖报告能检查自定义目录。
if ([string]::IsNullOrWhiteSpace($VcpkgRoot)) {
    if ($env:VCPKG_ROOT) { $VcpkgRoot = $env:VCPKG_ROOT }
    elseif (Test-Path "C:\dev\vcpkg") { $VcpkgRoot = "C:\dev\vcpkg" }
    else { $VcpkgRoot = "C:\dev\vcpkg" }
}
$env:VCPKG_ROOT = $VcpkgRoot

# --- 依赖检查 / 自动安装 ------------------------------------------------------
# 默认只检查；仅 vcpkg 缺失时保留原有自动 clone/bootstrap 行为。
$initialReport = @(Get-StringraDependencyReport -Scope Build)
$missingRequired = @($initialReport | Where-Object { $_.Required -and -not $_.Found })
$onlyVcpkgMissing = ($missingRequired.Count -eq 1 -and $missingRequired[0].Name -eq "vcpkg")
if ($AutoInstall -or $CheckOnly -or -not $onlyVcpkgMissing) {
    $null = Assert-StringraDependencies -Scope Build -AutoInstall:$AutoInstall `
        -InstallVsBuildTools:$InstallVsBuildTools -Offline:$Offline `
        -InstallerCache $InstallerCache -CheckOnly:$CheckOnly
}

if ($CheckOnly) {
    Write-Host ""
    Write-Host "[bootstrap] 依赖状态："
    $status = @(Get-StringraDependencyReport -Scope Build)
    $status | Format-Table Name, Required, Found, Version, MinVersion -AutoSize | Out-String | Write-Host
    Write-Host "[bootstrap] 依赖检查完成（-CheckOnly，不修改系统）。"
    return
}

# --- vcpkg --------------------------------------------------------------------
$vcpkgExe = Join-Path $VcpkgRoot "vcpkg.exe"
if (-not (Test-Path $vcpkgExe)) {
    if ($Offline) {
        throw "离线模式下无法 clone/bootstrap vcpkg。请预置 $vcpkgExe，或改用 -VcpkgRoot 指向已有 vcpkg。"
    }
    if (-not (Test-Path (Join-Path $VcpkgRoot ".git"))) {
        Write-Host "[bootstrap] cloning vcpkg into $VcpkgRoot"
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $VcpkgRoot) | Out-Null
        & git clone --depth 1 https://github.com/microsoft/vcpkg.git $VcpkgRoot
        if ($LASTEXITCODE -ne 0) { throw "vcpkg clone 失败" }
    }
    Write-Host "[bootstrap] bootstrapping vcpkg"
    & (Join-Path $VcpkgRoot "bootstrap-vcpkg.bat") -disableMetrics
    if ($LASTEXITCODE -ne 0) { throw "vcpkg bootstrap 失败" }
}

[Environment]::SetEnvironmentVariable("VCPKG_ROOT", $VcpkgRoot, "User")
$env:VCPKG_ROOT = $VcpkgRoot
Write-Host "[bootstrap] VCPKG_ROOT=$VcpkgRoot"

# --- 首次写入 baseline（保证依赖可重复） ---------------------------------------
$configPath = Join-Path $repoRoot "vcpkg-configuration.json"
if ($Force -or -not (Test-Path $configPath)) {
    try {
        $baseline = (& git -C $VcpkgRoot rev-parse HEAD).Trim()
        if ($baseline) {
            $config = @{
                "default-registry" = @{
                    "kind"       = "git"
                    "repository" = "https://github.com/microsoft/vcpkg"
                    "baseline"   = $baseline
                }
            } | ConvertTo-Json -Depth 4
            # 显式写 UTF-8 无 BOM，避免 vcpkg 的 JSON 解析器拒绝带 BOM 的文件。
            $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
            [System.IO.File]::WriteAllText($configPath, $config, $utf8NoBom)
            Write-Host "[bootstrap] wrote $configPath (baseline=$baseline)"
        }
    } catch {
        Write-Warning "[bootstrap] 无法写入 vcpkg baseline（vcpkg 可能不是 git 仓库），将使用 vcpkg 实例默认 baseline。"
    }
} else {
    Write-Host "[bootstrap] keep existing $configPath"
}

# --- 结束输出依赖状态 ---------------------------------------------------------
Write-Host ""
Write-Host "[bootstrap] 依赖状态："
$status = @(Get-StringraDependencyReport -Scope Build)
$status | Format-Table Name, Required, Found, Version, MinVersion -AutoSize | Out-String | Write-Host

Write-Host "[bootstrap] 完成。下一步："
Write-Host "  powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Preset windows-x64-debug"
Write-Host "  powershell -ExecutionPolicy Bypass -File tools\test.ps1  -Preset windows-x64-debug"
Write-Host "  powershell -ExecutionPolicy Bypass -File tools\run-sandbox.ps1"
Write-Host "提示：新开终端后 VCPKG_ROOT 才会生效；本脚本已在当前会话设置。"
