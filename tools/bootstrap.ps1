#requires -Version 5.1
<#
引导脚本：检查/安装工具链、准备 vcpkg、写入 VCPKG_ROOT 与 vcpkg-configuration.json（首次）。
用法：
  pwsh -File tools\bootstrap.ps1
  pwsh -File tools\bootstrap.ps1 -AutoInstall                        # 自动安装 Git / CMake / Ninja
  pwsh -File tools\bootstrap.ps1 -AutoInstall -InstallVsBuildTools  # 同时安装 VS Build Tools（需管理员）
  pwsh -File tools\bootstrap.ps1 -CheckOnly                          # 只检查，不安装
  pwsh -File tools\bootstrap.ps1 -Offline -InstallerCache D:\installers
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

# --- 工具链检查（可选自动安装） ------------------------------------------------
if ($CheckOnly) {
    Assert-AxiomDependencies -Scope Build -CheckOnly
    Write-Host "[bootstrap] 依赖检查通过（CheckOnly：不修改系统，跳过 vcpkg 安装步骤）。"
    exit 0
}

Assert-AxiomDependencies -Scope Build -AutoInstall:$AutoInstall -InstallVsBuildTools:$InstallVsBuildTools `
    -Offline:$Offline -InstallerCache $InstallerCache

Write-Host "[bootstrap] $(& cmake --version | Select-Object -First 1)"
Write-Host "[bootstrap] ninja $(& ninja --version)"

# --- Visual Studio 信息 --------------------------------------------------------
$vswhere = Join-Path "${env:ProgramFiles(x86)}" "Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    throw "未找到 vswhere.exe。请安装 Visual Studio 2022（勾选「使用 C++ 的桌面开发」工作负载）。"
}
$vsPath = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)
if (-not $vsPath) {
    throw "未找到带 C++ 工具链的 Visual Studio。请安装 VS2022 C++ 工作负载（含 Windows SDK）。"
}
$devCmd = Join-Path $vsPath "Common7\Tools\VsDevCmd.bat"
if (-not (Test-Path $devCmd)) {
    throw "VsDevCmd.bat 不存在: $devCmd"
}
Write-Host "[bootstrap] Visual Studio: $vsPath"

# --- vcpkg --------------------------------------------------------------------
if ([string]::IsNullOrWhiteSpace($VcpkgRoot)) {
    if ($env:VCPKG_ROOT) { $VcpkgRoot = $env:VCPKG_ROOT }
    elseif (Test-Path "C:\dev\vcpkg") { $VcpkgRoot = "C:\dev\vcpkg" }
    else { $VcpkgRoot = "C:\dev\vcpkg" }
}

$vcpkgExe = Join-Path $VcpkgRoot "vcpkg.exe"
if (-not (Test-Path $vcpkgExe)) {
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

Write-Host ""
Write-Host "[bootstrap] 依赖状态:"
foreach ($item in @(Get-AxiomDependencyReport -Scope Build)) {
    $state = "缺少"
    if ($item.Found) { $state = "OK  " }
    $version = $item.Version
    if ([string]::IsNullOrWhiteSpace($version)) { $version = "-" }
    Write-Host ("  [{0}] {1,-32} {2}" -f $state, $item.Name, $version)
}

Write-Host ""
Write-Host "[bootstrap] 完成。下一步："
Write-Host "  pwsh -File tools\build.ps1 -Preset windows-x64-debug"
Write-Host "  pwsh -File tools\test.ps1  -Preset windows-x64-debug"
Write-Host "  pwsh -File tools\run-sandbox.ps1"
Write-Host "提示：新开终端后 VCPKG_ROOT 才会生效；本脚本已在当前会话设置。"
