#requires -Version 5.1
<#
运行 stringra_editor（M4：ImGui docking 编辑器）。
用法：
  powershell -ExecutionPolicy Bypass -File tools\run-editor.ps1
  powershell -ExecutionPolicy Bypass -File tools\run-editor.ps1 -EditorArgs "--project","samples/minimal/minimal.sgrproject.json"
  powershell -ExecutionPolicy Bypass -File tools\run-editor.ps1 -EditorArgs "--frames","120"
#>
[CmdletBinding()]
param(
    [ValidateSet("windows-x64-debug", "windows-x64-release", "windows-x64-ci")]
    [string]$Preset = "windows-x64-debug",
    [string[]]$EditorArgs = @()
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $repoRoot "out/build/$Preset/bin/stringra_editor.exe"

if (-not (Test-Path $exe)) {
    throw "未找到 $exe。请先运行: pwsh -File tools\build.ps1 -Preset $Preset（并确保 STRINGRA_ENABLE_EDITOR=ON）"
}

if ($EditorArgs.Count -eq 0) {
    $EditorArgs = @("--project", "samples/minimal/minimal.sgrproject.json")
}

Write-Host "[run] $exe $($EditorArgs -join ' ')"
& $exe @EditorArgs
exit $LASTEXITCODE
