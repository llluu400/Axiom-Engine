#requires -Version 5.1
<#
校验包完整性：读取 manifest.json，逐项比对 SHA256。
用法：
  powershell -ExecutionPolicy Bypass -File verify.ps1
  powershell -ExecutionPolicy Bypass -File verify.ps1 -ManifestPath .\manifest.json
#>
[CmdletBinding()]
param(
    [string]$ManifestPath = ""
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($ManifestPath)) {
    $ManifestPath = Join-Path $PSScriptRoot "manifest.json"
}

if (-not (Test-Path $ManifestPath)) {
    Write-Host "[verify] 未找到 manifest.json: $ManifestPath"
    exit 1
}

$manifestPathFull = (Resolve-Path $ManifestPath).Path
$root = Split-Path -Parent $manifestPathFull
$manifest = Get-Content -Path $manifestPathFull -Raw -Encoding UTF8 | ConvertFrom-Json

$checked = 0
$missing = @()
$mismatch = @()

foreach ($entry in @($manifest.files)) {
    if (-not $entry -or [string]::IsNullOrWhiteSpace($entry.path)) { continue }

    $relative = ($entry.path -replace '/', '\')
    $filePath = Join-Path $root $relative

    if (-not (Test-Path -Path $filePath -PathType Leaf)) {
        $missing += $entry.path
        continue
    }

    $actual = (Get-FileHash -Path $filePath -Algorithm SHA256).Hash.ToLowerInvariant()
    $expected = ([string]$entry.sha256).ToLowerInvariant()
    if ($actual -ne $expected) {
        $mismatch += $entry.path
        continue
    }
    $checked++
}

Write-Host "[verify] checked : $checked"
Write-Host "[verify] missing : $($missing.Count)"
Write-Host "[verify] mismatch: $($mismatch.Count)"
foreach ($path in $missing) { Write-Host "  missing  $path" }
foreach ($path in $mismatch) { Write-Host "  mismatch $path" }

if ($missing.Count -eq 0 -and $mismatch.Count -eq 0) {
    Write-Host "[verify] PASS"
    exit 0
}

Write-Host "[verify] FAIL"
exit 1
