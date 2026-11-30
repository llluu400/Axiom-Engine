#requires -Version 5.1
<#
便携包完整性校验：读取同目录 manifest.json，逐项比对 SHA256。
用法：powershell -ExecutionPolicy Bypass -File verify.ps1
输出：checked / missing / mismatch 汇总；PASS 退出 0，否则 1。
#>
[CmdletBinding()]
param()

$ErrorActionPreference = "Stop"

$root = $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($root)) {
    $root = Split-Path -Parent $MyInvocation.MyCommand.Path
}

$manifestPath = Join-Path $root "manifest.json"
if (-not (Test-Path -LiteralPath $manifestPath)) {
    Write-Host "[verify] 未找到 manifest.json: $manifestPath"
    Write-Host "[verify] FAIL"
    exit 1
}

try {
    $manifest = Get-Content -LiteralPath $manifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
} catch {
    Write-Host "[verify] 无法解析 manifest.json: $($_.Exception.Message)"
    Write-Host "[verify] FAIL"
    exit 1
}

$entries = @()
if ($null -ne $manifest.files) { $entries = @($manifest.files) }
if ($entries.Count -eq 0) {
    Write-Host "[verify] manifest.json 中没有任何文件条目。"
    Write-Host "[verify] FAIL"
    exit 1
}

Write-Host "[verify] version=$($manifest.version) gitCommit=$($manifest.gitCommit) generatedAt=$($manifest.generatedAt)"

$checked = 0
$missing = @()
$mismatch = @()

foreach ($entry in $entries) {
    $relative = "$($entry.path)"
    if ([string]::IsNullOrWhiteSpace($relative)) { continue }

    $fullPath = Join-Path $root ($relative -replace "/", "\")
    if (-not (Test-Path -LiteralPath $fullPath)) {
        $missing += $relative
        continue
    }

    $actual = (Get-FileHash -LiteralPath $fullPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $expected = "$($entry.sha256)".ToLowerInvariant()
    if ($actual -ne $expected) {
        $mismatch += $relative
    } else {
        $checked++
    }
}

Write-Host ""
Write-Host "[verify] checked : $checked"
Write-Host "[verify] missing : $($missing.Count)"
foreach ($item in $missing) { Write-Host "         - $item" }
Write-Host "[verify] mismatch: $($mismatch.Count)"
foreach ($item in $mismatch) { Write-Host "         - $item" }

if (($missing.Count -eq 0) -and ($mismatch.Count -eq 0)) {
    Write-Host "[verify] PASS"
    exit 0
}

Write-Host "[verify] FAIL"
exit 1
