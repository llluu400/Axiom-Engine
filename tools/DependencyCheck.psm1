#requires -Version 5.1
<#
Axiom Engine 依赖检查 / 自动安装模块（Windows PowerShell 5.1，无外部模块依赖）。

导出：
  Get-AxiomDependencyReport  -Scope Build|Package
  Install-AxiomDependencies  -Report <array> [-AllowVs] [-AllowInno] [-Offline] [-InstallerCache <dir>]
  Assert-AxiomDependencies   -Scope Build|Package [-AutoInstall] [-InstallVsBuildTools] [-Offline]
                             [-InstallerCache <dir>] [-CheckOnly]

报告每项字段：Name / Required / Found / Version / MinVersion / InstallId / Hint
#>

$script:CmakeMinVersion = [version]"3.28.0"
$script:VsRequirement = "Microsoft.VisualStudio.Component.VC.Tools.x86.x64"
$script:VsInstallUrl = "https://aka.ms/vs/17/release/vs_BuildTools.exe"
$script:VsInstallArgs = @(
    "--quiet",
    "--wait",
    "--norestart",
    "--nocache",
    "--add", "Microsoft.VisualStudio.Workload.VCTools",
    "--add", "Microsoft.VisualStudio.Component.Windows11SDK.22621",
    "--includeRecommended"
)
$script:InnoInstallId = "JRSoftware.InnoSetup"

# ---------------------------------------------------------------------------
# 通用小工具
# ---------------------------------------------------------------------------

function New-AxiomDependencyItem {
    param(
        [string]$Name,
        [bool]$Required,
        [bool]$Found,
        [string]$Version = "",
        [string]$MinVersion = "",
        [string]$InstallId = "",
        [string]$Hint = ""
    )

    return [pscustomobject]@{
        Name       = $Name
        Required   = $Required
        Found      = $Found
        Version    = $Version
        MinVersion = $MinVersion
        InstallId  = $InstallId
        Hint       = $Hint
    }
}

function ConvertTo-AxiomVersion {
    param([string]$Text)

    if ([string]::IsNullOrWhiteSpace($Text)) { return $null }
    $match = [regex]::Match($Text, "(\d+)\.(\d+)(?:\.(\d+))?")
    if (-not $match.Success) { return $null }

    $major = [int]$match.Groups[1].Value
    $minor = [int]$match.Groups[2].Value
    $patch = 0
    if ($match.Groups[3].Success) { $patch = [int]$match.Groups[3].Value }
    return [version]("$major.$minor.$patch")
}

function Test-AxiomTruthy {
    param([string]$Value)

    if ([string]::IsNullOrWhiteSpace($Value)) { return $false }
    $normalized = $Value.Trim().ToLowerInvariant()
    return -not ($normalized -eq "0" -or $normalized -eq "false" -or $normalized -eq "no" -or $normalized -eq "off")
}

function Test-AxiomCiEnvironment {
    return ((Test-AxiomTruthy $env:CI) -or (Test-AxiomTruthy $env:TF_BUILD))
}

function Test-AxiomAdministrator {
    try {
        $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
        $principal = New-Object Security.Principal.WindowsPrincipal($identity)
        return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
    } catch {
        return $false
    }
}

function Get-AxiomProgramFilesX86 {
    return [Environment]::GetEnvironmentVariable("ProgramFiles(x86)")
}

function Get-AxiomProgramFiles {
    return [Environment]::GetEnvironmentVariable("ProgramFiles")
}

function Get-AxiomVsWherePath {
    $pf86 = Get-AxiomProgramFilesX86
    if ([string]::IsNullOrWhiteSpace($pf86)) { return $null }
    $candidate = Join-Path $pf86 "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $candidate) { return $candidate }
    return $null
}

function Find-AxiomFxcPath {
    # 1) 已导入 VS 环境的会话直接使用 WindowsSdkVerBinPath。
    $envBin = $env:WindowsSdkVerBinPath
    if (-not [string]::IsNullOrWhiteSpace($envBin)) {
        $candidate = Join-Path $envBin "x64\fxc.exe"
        if (Test-Path $candidate) { return $candidate }
    }

    # 2) 扫描 Windows Kits\10\bin\<version>\x64\fxc.exe，取最高版本。
    $pf86 = Get-AxiomProgramFilesX86
    if ([string]::IsNullOrWhiteSpace($pf86)) { return $null }
    $kitsBin = Join-Path $pf86 "Windows Kits\10\bin"
    if (-not (Test-Path $kitsBin)) { return $null }

    $versions = @(Get-ChildItem -Path $kitsBin -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match "^\d+\.\d+\.\d+\.\d+$" } |
        Sort-Object { [version]$_.Name } -Descending)
    foreach ($dir in $versions) {
        $candidate = Join-Path $dir.FullName "x64\fxc.exe"
        if (Test-Path $candidate) { return $candidate }
    }
    return $null
}

function Find-AxiomVcpkgExe {
    if (-not [string]::IsNullOrWhiteSpace($env:VCPKG_ROOT)) {
        $candidate = Join-Path $env:VCPKG_ROOT "vcpkg.exe"
        if (Test-Path $candidate) { return $candidate }
    }
    $fallback = "C:\dev\vcpkg\vcpkg.exe"
    if (Test-Path $fallback) { return $fallback }
    return $null
}

function Find-AxiomIsccPath {
    $candidates = @()
    $pf86 = Get-AxiomProgramFilesX86
    $pf = Get-AxiomProgramFiles
    if (-not [string]::IsNullOrWhiteSpace($pf86)) {
        $candidates += (Join-Path $pf86 "Inno Setup 6\ISCC.exe")
    }
    if (-not [string]::IsNullOrWhiteSpace($pf)) {
        $candidates += (Join-Path $pf "Inno Setup 6\ISCC.exe")
    }
    foreach ($candidate in $candidates) {
        if (Test-Path $candidate) { return $candidate }
    }
    $command = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    return $null
}

# ---------------------------------------------------------------------------
# 报告
# ---------------------------------------------------------------------------

function Get-AxiomDependencyReport {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)]
        [ValidateSet("Build", "Package")]
        [string]$Scope
    )

    $items = New-Object System.Collections.ArrayList

    # --- Git ---------------------------------------------------------------
    $git = Get-Command git -ErrorAction SilentlyContinue
    $gitVersion = ""
    if ($git) {
        try {
            $gitVersion = ((& git --version 2>$null) -join " ").Trim()
            $gitVersion = $gitVersion -replace "^git version\s*", ""
        } catch {
            $gitVersion = ""
        }
    }
    [void]$items.Add((New-AxiomDependencyItem -Name "Git" -Required $true -Found ([bool]$git) `
        -Version $gitVersion -InstallId "Git.Git" `
        -Hint "winget install --id Git.Git -e --silent"))

    # --- CMake >= 3.28 -----------------------------------------------------
    $cmake = Get-Command cmake -ErrorAction SilentlyContinue
    $cmakeVersionText = ""
    $cmakeFound = $false
    if ($cmake) {
        try {
            $cmakeVersionText = ((& cmake --version 2>$null | Select-Object -First 1) -join " ").Trim()
            $cmakeVersionText = $cmakeVersionText -replace "^cmake version\s*", ""
        } catch {
            $cmakeVersionText = ""
        }
        $parsed = ConvertTo-AxiomVersion $cmakeVersionText
        if (($null -ne $parsed) -and ($parsed -ge $script:CmakeMinVersion)) { $cmakeFound = $true }
    }
    [void]$items.Add((New-AxiomDependencyItem -Name "CMake" -Required $true -Found $cmakeFound `
        -Version $cmakeVersionText -MinVersion "3.28" -InstallId "Kitware.CMake" `
        -Hint "winget install --id Kitware.CMake -e --silent（需要 3.28+）"))

    # --- Ninja -------------------------------------------------------------
    $ninja = Get-Command ninja -ErrorAction SilentlyContinue
    $ninjaVersion = ""
    if ($ninja) {
        try {
            $ninjaVersion = ((& ninja --version 2>$null) -join " ").Trim()
        } catch {
            $ninjaVersion = ""
        }
    }
    [void]$items.Add((New-AxiomDependencyItem -Name "Ninja" -Required $true -Found ([bool]$ninja) `
        -Version $ninjaVersion -InstallId "Ninja-build.Ninja" `
        -Hint "winget install --id Ninja-build.Ninja -e --silent"))

    # --- Visual Studio 2022 C++ 工作负载 -----------------------------------
    $vswhere = Get-AxiomVsWherePath
    $vsFound = $false
    $vsVersion = ""
    if ($vswhere) {
        try {
            $vsPath = ((& $vswhere -latest -products * -requires $script:VsRequirement -property installationPath 2>$null) -join "").Trim()
            $vsVersion = ((& $vswhere -latest -products * -requires $script:VsRequirement -property installationVersion 2>$null) -join "").Trim()
            if (-not [string]::IsNullOrWhiteSpace($vsPath)) { $vsFound = $true }
        } catch {
            $vsFound = $false
        }
    }
    [void]$items.Add((New-AxiomDependencyItem -Name "Visual Studio 2022 C++ 工作负载" -Required $true -Found $vsFound `
        -Version $vsVersion -InstallId "Microsoft.VisualStudio.2022.BuildTools" `
        -Hint "安装 VS2022「使用 C++ 的桌面开发」工作负载；或 bootstrap.ps1 -AutoInstall -InstallVsBuildTools"))

    # --- Windows SDK fxc.exe -----------------------------------------------
    $fxc = Find-AxiomFxcPath
    $fxcVersion = ""
    if ($fxc) {
        $versionDir = Split-Path -Parent (Split-Path -Parent $fxc)
        $leaf = Split-Path -Leaf $versionDir
        if ($leaf -match "^\d+\.\d+") { $fxcVersion = $leaf }
    }
    [void]$items.Add((New-AxiomDependencyItem -Name "Windows SDK (fxc.exe)" -Required $true -Found ([bool]$fxc) `
        -Version $fxcVersion -InstallId "" `
        -Hint "在 VS Installer 中勾选 Windows 11 SDK；或 bootstrap.ps1 -AutoInstall -InstallVsBuildTools"))

    # --- vcpkg -------------------------------------------------------------
    # vcpkg 由 tools/bootstrap.ps1 负责 clone/bootstrap，不属于 winget 可安装项；
    # Build 范围下不作硬性要求（否则 bootstrap 自身会陷入死循环）。
    $vcpkg = Find-AxiomVcpkgExe
    $vcpkgRequired = ($Scope -eq "Package")
    [void]$items.Add((New-AxiomDependencyItem -Name "vcpkg" -Required $vcpkgRequired -Found ([bool]$vcpkg) `
        -Version "" -InstallId "" `
        -Hint "运行 tools\bootstrap.ps1（自动 clone + bootstrap vcpkg）"))

    # --- Inno Setup 6（仅 Package 报告列出，是否必需由 -Installer 决定） ---
    if ($Scope -eq "Package") {
        $iscc = Find-AxiomIsccPath
        [void]$items.Add((New-AxiomDependencyItem -Name "Inno Setup 6 (ISCC)" -Required $false -Found ([bool]$iscc) `
            -MinVersion "6" -InstallId $script:InnoInstallId `
            -Hint "winget install --id JRSoftware.InnoSetup -e --silent（仅 -Installer 需要）"))
    }

    return $items.ToArray()
}

function Write-AxiomDependencyTable {
    param([object[]]$Report)

    Write-Host ""
    Write-Host ("{0,-32} {1,-6} {2,-6} {3,-16} {4,-8}" -f "依赖", "必需", "已装", "版本", "最低版本")
    Write-Host ("-" * 78)
    foreach ($item in @($Report)) {
        $required = "否"
        if ($item.Required) { $required = "是" }
        $found = "否"
        if ($item.Found) { $found = "是" }
        $version = $item.Version
        if ([string]::IsNullOrWhiteSpace($version)) { $version = "-" }
        $minVersion = $item.MinVersion
        if ([string]::IsNullOrWhiteSpace($minVersion)) { $minVersion = "-" }
        Write-Host ("{0,-32} {1,-6} {2,-6} {3,-16} {4,-8}" -f $item.Name, $required, $found, $version, $minVersion)
    }
    Write-Host ""
}

function Get-AxiomFixCommand {
    param([object]$Item)

    if ($Item.Name -like "Git*") { return "winget install --id Git.Git -e --silent" }
    if ($Item.Name -like "CMake*") { return "winget install --id Kitware.CMake -e --silent" }
    if ($Item.Name -like "Ninja*") { return "winget install --id Ninja-build.Ninja -e --silent" }
    if ($Item.Name -like "Inno*") { return "winget install --id JRSoftware.InnoSetup -e --silent" }
    if ($Item.Name -like "vcpkg*") { return "powershell -File tools\bootstrap.ps1" }
    if (($Item.Name -like "Visual Studio*") -or ($Item.Name -like "Windows SDK*")) {
        return "powershell -File tools\bootstrap.ps1 -AutoInstall -InstallVsBuildTools"
    }
    if (-not [string]::IsNullOrWhiteSpace($Item.InstallId)) {
        return "winget install --id $($Item.InstallId) -e --silent"
    }
    return $Item.Hint
}

# ---------------------------------------------------------------------------
# 自动安装
# ---------------------------------------------------------------------------

function Invoke-AxiomWingetCommand {
    # winget 把提示写到 stderr；临时放宽 EAP，避免 5.1 下 2>&1 触发 NativeCommandError。
    param([string[]]$ArgumentList)

    $previous = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $text = (& winget @ArgumentList 2>&1) | Out-String
    } finally {
        $ErrorActionPreference = $previous
    }
    return [pscustomobject]@{ ExitCode = $LASTEXITCODE; Output = $text }
}

function Install-AxiomWingetPackage {
    param(
        [Parameter(Mandatory = $true)][string]$Id,
        [switch]$PreferUserScope
    )

    $winget = Get-Command winget -ErrorAction SilentlyContinue
    if (-not $winget) {
        throw "未找到 winget，无法自动安装 $Id。请从 Microsoft Store 安装「应用安装程序」，或手动安装后重试。"
    }

    if ($PreferUserScope) {
        Write-Host "[deps] winget install --id $Id --scope user"
        $result = Invoke-AxiomWingetCommand -ArgumentList @("install", "--id", $Id, "-e", "--silent", "--scope", "user", "--accept-package-agreements", "--accept-source-agreements")
        if ($result.ExitCode -eq 0) { return }
        if ($result.Output -match "(?i)scope") {
            Write-Host "[deps] 该包不支持 user 作用域，改用机器级安装重试。"
        } else {
            throw "winget 安装 $Id 失败（退出码 $($result.ExitCode)）：$($result.Output)"
        }
    }

    Write-Host "[deps] winget install --id $Id"
    $result = Invoke-AxiomWingetCommand -ArgumentList @("install", "--id", $Id, "-e", "--silent", "--accept-package-agreements", "--accept-source-agreements")
    if ($result.ExitCode -ne 0) {
        throw "winget 安装 $Id 失败（退出码 $($result.ExitCode)）：$($result.Output)"
    }
}

function Invoke-AxiomVsBuildToolsInstall {
    param([string]$InstallerPath = "")

    $commandLines = @(
        "`$vs = Join-Path `$env:TEMP 'vs_BuildTools.exe'",
        "Invoke-WebRequest -Uri '$script:VsInstallUrl' -OutFile `$vs -UseBasicParsing",
        "& `$vs --quiet --wait --norestart --nocache --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.Windows11SDK.22621 --includeRecommended"
    )

    if (-not (Test-AxiomAdministrator)) {
        Write-Host "[deps] 安装 Visual Studio Build Tools 需要管理员权限。请以管理员身份复制执行以下命令："
        foreach ($line in $commandLines) { Write-Host "  $line" }
        throw "安装 Visual Studio Build Tools 需要管理员权限。请以管理员身份运行上述命令后重试。"
    }

    if ([string]::IsNullOrWhiteSpace($InstallerPath)) {
        $InstallerPath = Join-Path $env:TEMP "vs_BuildTools.exe"
        Write-Host "[deps] 下载 $script:VsInstallUrl -> $InstallerPath"
        try {
            [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        } catch {
            # 旧系统可能不支持 Tls12 枚举，忽略即可。
        }
        Invoke-WebRequest -Uri $script:VsInstallUrl -OutFile $InstallerPath -UseBasicParsing
    }

    Write-Host "[deps] 安装 Visual Studio Build Tools（体积大，请耐心等待）"
    $vsArgs = $script:VsInstallArgs
    & $InstallerPath @vsArgs
    $code = $LASTEXITCODE
    if (($code -ne 0) -and ($code -ne 3010)) {
        throw "Visual Studio Build Tools 安装失败（退出码 $code）"
    }
}

function Invoke-AxiomMsiInstall {
    param([Parameter(Mandatory = $true)][string]$Path)

    Write-Host "[deps] msiexec /i `"$Path`" /qn /norestart"
    & msiexec.exe /i "$Path" /qn /norestart
    $code = $LASTEXITCODE
    if (($code -ne 0) -and ($code -ne 3010)) {
        throw "MSI 安装失败（退出码 $code）: $Path"
    }
}

function Invoke-AxiomSilentExeInstall {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [string[]]$ArgumentList = @("/S")
    )

    Write-Host "[deps] 静默安装: $Path $($ArgumentList -join ' ')"
    & $Path @ArgumentList
    $code = $LASTEXITCODE
    if (($code -ne 0) -and ($code -ne 3010)) {
        throw "静默安装失败（退出码 $code）: $Path"
    }
}

function Find-AxiomCacheInstaller {
    param(
        [Parameter(Mandatory = $true)][string]$CacheDir,
        [Parameter(Mandatory = $true)][string[]]$Patterns
    )

    foreach ($pattern in $Patterns) {
        $hit = Get-ChildItem -Path $CacheDir -Filter $pattern -File -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending | Select-Object -First 1
        if ($hit) { return $hit.FullName }
    }
    return $null
}

function Expand-AxiomNinjaZip {
    param(
        [Parameter(Mandatory = $true)][string]$ZipPath,
        [Parameter(Mandatory = $true)][string]$CacheDir
    )

    $dest = Join-Path $CacheDir "ninja"
    if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
    New-Item -ItemType Directory -Force $dest | Out-Null
    Write-Host "[deps] 解压 Ninja: $ZipPath -> $dest"
    Expand-Archive -LiteralPath $ZipPath -DestinationPath $dest -Force

    $exe = Get-ChildItem -Path $dest -Recurse -Filter "ninja.exe" -File -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if (-not $exe) { return $null }
    return $exe.DirectoryName
}

function Update-AxiomSessionPath {
    param([string[]]$ExtraPaths = @())

    $machine = [Environment]::GetEnvironmentVariable("Path", "Machine")
    $user = [Environment]::GetEnvironmentVariable("Path", "User")

    $segments = New-Object System.Collections.ArrayList
    foreach ($source in @($machine, $user)) {
        if ([string]::IsNullOrWhiteSpace($source)) { continue }
        foreach ($segment in $source.Split(";")) {
            if (-not [string]::IsNullOrWhiteSpace($segment)) { [void]$segments.Add($segment.Trim()) }
        }
    }
    foreach ($extra in @($ExtraPaths)) {
        if (-not [string]::IsNullOrWhiteSpace($extra)) { [void]$segments.Add($extra.Trim()) }
    }

    $seen = @{}
    $merged = @()
    foreach ($segment in $segments) {
        $key = $segment.ToLowerInvariant()
        if ($seen.ContainsKey($key)) { continue }
        $seen[$key] = $true
        $merged += $segment
    }

    $env:Path = ($merged -join ";")
    Write-Host "[deps] 已刷新当前会话 PATH（Machine + User）；新开终端后生效。"
}

function Install-AxiomDependencies {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)]
        [object[]]$Report,
        [switch]$AllowVs,
        [switch]$AllowInno,
        [switch]$Offline,
        [string]$InstallerCache = ""
    )

    $pending = New-Object System.Collections.ArrayList
    $innoItems = @()
    foreach ($item in @($Report)) {
        if ($null -eq $item) { continue }
        if ($item.Found) { continue }
        if ($item.Name -like "Inno*") {
            if ($AllowInno) { $innoItems += $item }
            continue
        }
        if (-not $item.Required) { continue }
        [void]$pending.Add($item)
    }

    $allPending = @($pending) + @($innoItems)
    if ($allPending.Count -eq 0) {
        Write-Host "[deps] 没有需要安装的依赖。"
        return
    }

    if (Test-AxiomCiEnvironment) {
        $names = ($allPending | ForEach-Object { $_.Name }) -join ", "
        throw "检测到 CI 环境（CI/TF_BUILD 为真）：只检查依赖，不执行自动安装。缺失: $names"
    }

    # 分类：winget 小工具 / VS 相关 / 手工项
    $wingetItems = @()
    $vsItems = @()
    $manualItems = @()
    foreach ($item in $pending) {
        if (($item.Name -like "Visual Studio*") -or ($item.Name -like "Windows SDK*")) {
            $vsItems += $item
            continue
        }
        if (-not [string]::IsNullOrWhiteSpace($item.InstallId)) {
            $wingetItems += $item
        } else {
            $manualItems += $item
        }
    }

    if (($vsItems.Count -gt 0) -and (-not $AllowVs)) {
        Write-Warning "[deps] 缺少 Visual Studio / Windows SDK 组件；只有加 -InstallVsBuildTools（-AllowVs）才会自动安装。"
    }

    $installed = $false
    $extraPaths = @()

    if ($Offline) {
        if ([string]::IsNullOrWhiteSpace($InstallerCache) -or (-not (Test-Path -LiteralPath $InstallerCache))) {
            throw "-Offline 需要 -InstallerCache <目录>，且该目录必须存在: $InstallerCache"
        }
        $cacheDir = (Resolve-Path -LiteralPath $InstallerCache).Path
        $offlineMissing = @()

        foreach ($item in $wingetItems) {
            $patterns = @()
            if ($item.Name -like "Git*") { $patterns = @("*git*.exe") }
            elseif ($item.Name -like "CMake*") { $patterns = @("*cmake*.msi", "*cmake*.exe") }
            elseif ($item.Name -like "Ninja*") { $patterns = @("*ninja*.zip") }

            if ($patterns.Count -eq 0) {
                $offlineMissing += $item.Name
                continue
            }

            $installer = Find-AxiomCacheInstaller -CacheDir $cacheDir -Patterns $patterns
            if (-not $installer) {
                $offlineMissing += $item.Name
                continue
            }

            if ($item.Name -like "Ninja*") {
                $ninjaDir = Expand-AxiomNinjaZip -ZipPath $installer -CacheDir $cacheDir
                if ($ninjaDir) {
                    $extraPaths += $ninjaDir
                    $installed = $true
                } else {
                    $offlineMissing += $item.Name
                }
            } elseif ($installer.ToLowerInvariant().EndsWith(".msi")) {
                Invoke-AxiomMsiInstall -Path $installer
                $installed = $true
            } elseif ($item.Name -like "Git*") {
                Invoke-AxiomSilentExeInstall -Path $installer -ArgumentList @("/VERYSILENT", "/NORESTART", "/NOCANCEL")
                $installed = $true
            } else {
                Invoke-AxiomSilentExeInstall -Path $installer -ArgumentList @("/S")
                $installed = $true
            }
        }

        if ($vsItems.Count -gt 0) {
            if (-not $AllowVs) {
                $offlineMissing += "Visual Studio / Windows SDK"
            } else {
                $vsInstaller = Find-AxiomCacheInstaller -CacheDir $cacheDir -Patterns @("vs_BuildTools.exe")
                if (-not $vsInstaller) {
                    $offlineMissing += "Visual Studio Build Tools (vs_BuildTools.exe)"
                } else {
                    Invoke-AxiomVsBuildToolsInstall -InstallerPath $vsInstaller
                    $installed = $true
                }
            }
        }

        foreach ($item in $innoItems) {
            $innoInstaller = Find-AxiomCacheInstaller -CacheDir $cacheDir -Patterns @("innosetup*.exe", "*innosetup*.exe")
            if (-not $innoInstaller) {
                $offlineMissing += $item.Name
            } else {
                Invoke-AxiomSilentExeInstall -Path $innoInstaller -ArgumentList @("/VERYSILENT", "/NORESTART", "/SP-")
                $installed = $true
            }
        }

        foreach ($item in $manualItems) {
            $offlineMissing += $item.Name
        }

        if ($offlineMissing.Count -gt 0) {
            $names = (@($offlineMissing) | Select-Object -Unique) -join ", "
            throw "-Offline 模式下在 $cacheDir 未找到以下依赖的安装包: $names"
        }
    } else {
        foreach ($item in $wingetItems) {
            $preferUser = (($item.Name -like "Git*") -or ($item.Name -like "CMake*") -or ($item.Name -like "Ninja*"))
            Install-AxiomWingetPackage -Id $item.InstallId -PreferUserScope:$preferUser
            $installed = $true
        }

        if (($vsItems.Count -gt 0) -and $AllowVs) {
            Invoke-AxiomVsBuildToolsInstall
            $installed = $true
        }

        foreach ($item in $innoItems) {
            Install-AxiomWingetPackage -Id $item.InstallId
            $installed = $true
        }
    }

    foreach ($item in $manualItems) {
        Write-Warning "[deps] 无法自动安装: $($item.Name)。$($item.Hint)"
    }

    if ($installed) {
        Update-AxiomSessionPath -ExtraPaths $extraPaths
        Write-Host "[deps] 依赖安装完成；新开终端后生效。"
    }
}

# ---------------------------------------------------------------------------
# 断言入口
# ---------------------------------------------------------------------------

function Assert-AxiomDependencies {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)]
        [ValidateSet("Build", "Package")]
        [string]$Scope,
        [switch]$AutoInstall,
        [switch]$InstallVsBuildTools,
        [switch]$Offline,
        [string]$InstallerCache = "",
        [switch]$CheckOnly
    )

    $report = @(Get-AxiomDependencyReport -Scope $Scope)
    $missing = @($report | Where-Object { $_.Required -and (-not $_.Found) })

    if ($missing.Count -eq 0) {
        Write-Host "[deps] $Scope 依赖检查通过。"
        return
    }

    if ($CheckOnly) {
        Write-AxiomDependencyTable -Report $report
        $names = ($missing | ForEach-Object { $_.Name }) -join ", "
        $fixes = (@($missing | ForEach-Object { Get-AxiomFixCommand -Item $_ }) | Select-Object -Unique) -join " ; "
        throw "依赖检查未通过（CheckOnly）。缺失: $names。最短修复命令: $fixes"
    }

    if ($AutoInstall) {
        Install-AxiomDependencies -Report $report -AllowVs:$InstallVsBuildTools -Offline:$Offline -InstallerCache $InstallerCache
        $report = @(Get-AxiomDependencyReport -Scope $Scope)
        $missing = @($report | Where-Object { $_.Required -and (-not $_.Found) })
        if ($missing.Count -gt 0) {
            Write-AxiomDependencyTable -Report $report
            $names = ($missing | ForEach-Object { $_.Name }) -join ", "
            $fixes = (@($missing | ForEach-Object { Get-AxiomFixCommand -Item $_ }) | Select-Object -Unique) -join " ; "
            throw "自动安装后仍缺少依赖: $names。请手动安装后重试: $fixes"
        }
        Write-Host "[deps] 依赖安装完成，$Scope 检查通过。"
        return
    }

    Write-AxiomDependencyTable -Report $report
    $names = ($missing | ForEach-Object { $_.Name }) -join ", "
    $fixes = (@($missing | ForEach-Object { Get-AxiomFixCommand -Item $_ }) | Select-Object -Unique) -join " ; "
    throw "缺少依赖: $names。最短修复命令: $fixes；或运行: powershell -File tools\bootstrap.ps1 -AutoInstall"
}

Export-ModuleMember -Function Get-AxiomDependencyReport, Install-AxiomDependencies, Assert-AxiomDependencies
