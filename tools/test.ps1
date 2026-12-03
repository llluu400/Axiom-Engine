#requires -Version 5.1
<#
测试脚本：轻量检查 cmake/ctest 可用性后运行 ctest 预设（不做自动安装）。
用法：powershell -ExecutionPolicy Bypass -File tools\test.ps1 [-Preset windows-x64-debug|windows-x64-release|windows-x64-ci] [-Filter <正则>]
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

foreach ($tool in @("cmake", "ctest")) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        throw "未找到 $tool。请先运行: powershell -ExecutionPolicy Bypass -File tools\bootstrap.ps1（或加入 PATH 后重试）。"
    }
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
