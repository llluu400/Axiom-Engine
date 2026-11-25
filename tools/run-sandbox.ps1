#requires -Version 5.1
<#
运行 sandbox（M1 无渲染，窗口内容为空；标题显示 FPS）。
用法：
  powershell -ExecutionPolicy Bypass -File tools\run-sandbox.ps1
  powershell -ExecutionPolicy Bypass -File tools\run-sandbox.ps1 -SandboxArgs "--frames","200"
#>
[CmdletBinding()]
param(
    [ValidateSet("windows-x64-debug", "windows-x64-release", "windows-x64-ci")]
    [string]$Preset = "windows-x64-debug",
    [string[]]$SandboxArgs = @()
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $repoRoot "out/build/$Preset/bin/sandbox.exe"

if (-not (Test-Path $exe)) {
    throw "未找到 $exe。请先运行: pwsh -File tools\build.ps1 -Preset $Preset"
}

Write-Host "[run] $exe $($SandboxArgs -join ' ')"
& $exe @SandboxArgs
exit $LASTEXITCODE
