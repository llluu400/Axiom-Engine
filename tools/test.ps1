#requires -Version 5.1
<#
测试脚本：轻量检查 cmake/ctest 可用性，然后运行 ctest 预设。
用法：pwsh -File tools\test.ps1 [-Preset windows-x64-debug|windows-x64-release|windows-x64-ci] [-Filter <正则>]
#>
[CmdletBinding()]
param(
    [ValidateSet("windows-x64-debug", "windows-x64-release", "windows-x64-ci")]
    [string]$Preset = "windows-x64-debug",
    [string]$Filter = ""
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $repoRoot

# 轻量检查：只确认 cmake/ctest 可用，不做安装。
$missingTools = @()
foreach ($tool in @("cmake", "ctest")) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { $missingTools += $tool }
}
if ($missingTools.Count -gt 0) {
    throw "缺少工具: $($missingTools -join ', ')。请先运行: pwsh -File tools\bootstrap.ps1"
}

$arguments = @("--preset", $Preset, "--output-on-failure")
if ($Filter) {
    $arguments += @("-R", $Filter)
}

Write-Host "[test] ctest $($arguments -join ' ')"
& ctest @arguments
if ($LASTEXITCODE -ne 0) {
    throw "测试失败（退出码 $LASTEXITCODE）"
}
Write-Host "[test] 全部通过"
