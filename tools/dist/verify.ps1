#requires -Version 5.1
<#
Axiom Engine portable package integrity check (A2).

Usage:
  powershell -ExecutionPolicy Bypass -File verify.ps1

Verifies every file listed in manifest.json against its SHA256.
Exit code 0 = PASS, 1 = missing or mismatched files.
#>
[CmdletBinding()]
param()

$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
$manifestPath = Join-Path $root "manifest.json"

if (-not (Test-Path $manifestPath)) {
    Write-Host "[verify] FAIL: manifest.json not found next to verify.ps1"
    exit 1
}

try {
    $manifest = Get-Content -Raw -Path $manifestPath | ConvertFrom-Json
} catch {
    Write-Host "[verify] FAIL: cannot parse manifest.json: $($_.Exception.Message)"
    exit 1
}

$entries = @($manifest.files)
Write-Host "[verify] Axiom Engine $($manifest.version) (commit $($manifest.gitCommit))"

$missing = 0
$mismatched = 0
$checked = 0

foreach ($entry in $entries) {
    $relative = $entry.path -replace '/', '\'
    $full = Join-Path $root $relative
    if (-not (Test-Path $full)) {
        Write-Host ("[verify] MISSING  {0}" -f $entry.path)
        $missing++
        continue
    }
    $actual = (Get-FileHash -Path $full -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -ne $entry.sha256) {
        Write-Host ("[verify] MISMATCH {0}" -f $entry.path)
        $mismatched++
    }
    $checked++
}

Write-Host ("[verify] checked {0} / {1} files" -f $checked, $entries.Count)
if ($missing -gt 0 -or $mismatched -gt 0) {
    Write-Host "[verify] FAIL"
    exit 1
}

Write-Host "[verify] PASS"
exit 0
