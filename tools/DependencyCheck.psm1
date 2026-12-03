#requires -Version 5.1
<#
Stringra 依赖检查与自动安装模块（PowerShell 5.1，无外部模块依赖）。
导出函数：
  Get-StringraDependencyReport -Scope Build|Package [-IncludeInno]
  Install-StringraDependencies -Report <array> [-AllowVs] [-AllowInno] [-Offline] [-InstallerCache <dir>]
  Assert-StringraDependencies -Scope Build|Package [-AutoInstall] [-InstallVsBuildTools] [-Offline] [-InstallerCache <dir>] [-CheckOnly]
#>

$ErrorActionPreference = "Stop"

# ---------------------------------------------------------------------------
# 基础工具函数
# ---------------------------------------------------------------------------
function Test-StringraCommand {
    param([Parameter(Mandatory = $true)][string]$Name)
    return [bool](Get-Command $Name -ErrorAction SilentlyContinue)
}

function Get-StringraProgramFilesX86 {
    $path = ${env:ProgramFiles(x86)}
    if ([string]::IsNullOrWhiteSpace($path)) { $path = "C:\Program Files (x86)" }
    return $path
}

function ConvertTo-StringraVersion {
    param([string]$Text)
    if ([string]::IsNullOrWhiteSpace($Text)) { return $null }
    $match = [regex]::Match($Text, '(\d+)\.(\d+)(?:\.(\d+))?(?:\.(\d+))?')
    if (-not $match.Success) { return $null }
    $major = [int]$match.Groups[1].Value
    $minor = [int]$match.Groups[2].Value
    $patch = 0
    $revision = 0
    if ($match.Groups[3].Success) { $patch = [int]$match.Groups[3].Value }
    if ($match.Groups[4].Success) {
        $revision = [int]$match.Groups[4].Value
        return (New-Object System.Version($major, $minor, $patch, $revision))
    }
    return (New-Object System.Version($major, $minor, $patch))
}

function Test-StringraVersionAtLeast {
    param([string]$Version, [string]$MinVersion)
    if ([string]::IsNullOrWhiteSpace($MinVersion)) { return $true }
    $actual = ConvertTo-StringraVersion $Version
    if (-not $actual) { return $false }
    $minimum = ConvertTo-StringraVersion $MinVersion
    if (-not $minimum) { return $true }
    return ($actual -ge $minimum)
}

function New-StringraDependency {
    param(
        [string]$Name = "",
        [bool]$Required = $true,
        [bool]$Found = $false,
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

function Test-StringraCi {
    $ci = $env:CI
    if ($ci -and $ci -ne "0" -and $ci -ne "false") { return $true }
    $tf = $env:TF_BUILD
    if ($tf -and $tf -ne "0" -and $tf -ne "false") { return $true }
    return $false
}

function Test-StringraAdministrator {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($identity)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Update-StringraSessionPath {
    param([switch]$Quiet)
    $parts = @()
    $machine = [Environment]::GetEnvironmentVariable("Path", "Machine")
    $user = [Environment]::GetEnvironmentVariable("Path", "User")
    if ($machine) { $parts += $machine }
    if ($user) { $parts += $user }
    if ($parts.Count -gt 0) {
        $env:Path = ($parts -join ";")
    }
    if (-not $Quiet) {
        Write-Host "[deps] 已刷新当前会话 PATH（Machine + User）；新开终端后生效。"
    }
}

# ---------------------------------------------------------------------------
# 单项检查
# ---------------------------------------------------------------------------
function Get-StringraGitDependency {
    $min = "2.40"
    if (-not (Test-StringraCommand "git")) {
        return (New-StringraDependency -Name "Git" -Found $false -MinVersion $min `
            -InstallId "Git.Git" -Hint "winget install --id Git.Git -e")
    }
    $version = ""
    try {
        $text = (& git --version 2>&1 | Out-String)
        $parsed = ConvertTo-StringraVersion $text
        if ($parsed) { $version = $parsed.ToString() }
    } catch { }
    $ok = $false
    if ($version) { $ok = Test-StringraVersionAtLeast $version $min }
    $hint = ""
    if (-not $ok) { $hint = "升级 Git 至 $min+：winget upgrade --id Git.Git -e" }
    return (New-StringraDependency -Name "Git" -Found $ok -Version $version -MinVersion $min `
        -InstallId "Git.Git" -Hint $hint)
}

function Get-StringraCMakeDependency {
    $min = "3.28"
    if (-not (Test-StringraCommand "cmake")) {
        return (New-StringraDependency -Name "CMake" -Found $false -MinVersion $min `
            -InstallId "Kitware.CMake" -Hint "winget install --id Kitware.CMake -e")
    }
    $version = ""
    try {
        $text = (& cmake --version 2>&1 | Select-Object -First 1 | Out-String)
        $parsed = ConvertTo-StringraVersion $text
        if ($parsed) { $version = $parsed.ToString() }
    } catch { }
    $ok = $false
    if ($version) { $ok = Test-StringraVersionAtLeast $version $min }
    $hint = ""
    if (-not $ok) { $hint = "升级 CMake 至 $min+：winget upgrade --id Kitware.CMake -e" }
    return (New-StringraDependency -Name "CMake" -Found $ok -Version $version -MinVersion $min `
        -InstallId "Kitware.CMake" -Hint $hint)
}

function Get-StringraNinjaDependency {
    $min = "1.11"
    if (-not (Test-StringraCommand "ninja")) {
        return (New-StringraDependency -Name "Ninja" -Found $false -MinVersion $min `
            -InstallId "Ninja-build.Ninja" -Hint "winget install --id Ninja-build.Ninja -e")
    }
    $version = ""
    try {
        $text = (& ninja --version 2>&1 | Select-Object -First 1 | Out-String)
        $parsed = ConvertTo-StringraVersion $text
        if ($parsed) { $version = $parsed.ToString() }
    } catch { }
    $ok = $false
    if ($version) { $ok = Test-StringraVersionAtLeast $version $min }
    $hint = ""
    if (-not $ok) { $hint = "升级 Ninja 至 $min+：winget upgrade --id Ninja-build.Ninja -e" }
    return (New-StringraDependency -Name "Ninja" -Found $ok -Version $version -MinVersion $min `
        -InstallId "Ninja-build.Ninja" -Hint $hint)
}

function Get-StringraVsWherePath {
    $candidates = @()
    $candidates += (Join-Path (Get-StringraProgramFilesX86) "Microsoft Visual Studio\Installer\vswhere.exe")
    if ($env:ProgramFiles) {
        $candidates += (Join-Path $env:ProgramFiles "Microsoft Visual Studio\Installer\vswhere.exe")
    }
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path $candidate)) { return $candidate }
    }
    return $null
}

function Get-StringraVisualStudioDependency {
    $min = "17.8"
    $vswhere = Get-StringraVsWherePath
    if (-not $vswhere) {
        return (New-StringraDependency -Name "Visual Studio 2022 C++" -Found $false -MinVersion $min `
            -InstallId "Microsoft.VisualStudio.2022.BuildTools" `
            -Hint "安装 VS2022 Build Tools 的 VCTools 工作负载（需管理员）：bootstrap.ps1 -AutoInstall -InstallVsBuildTools")
    }
    $requires = "Microsoft.VisualStudio.Component.VC.Tools.x86.x64"
    $installPath = (& $vswhere -latest -products * -requires $requires -property installationPath 2>$null | Select-Object -First 1)
    if (-not $installPath) {
        return (New-StringraDependency -Name "Visual Studio 2022 C++" -Found $false -MinVersion $min `
            -InstallId "Microsoft.VisualStudio.2022.BuildTools" `
            -Hint "VS 缺少 C++ 工作负载：在 VS 安装器中勾选“使用 C++ 的桌面开发”，或 bootstrap.ps1 -AutoInstall -InstallVsBuildTools")
    }
    $version = ""
    $rawVersion = (& $vswhere -latest -products * -requires $requires -property installationVersion 2>$null | Select-Object -First 1)
    if ($rawVersion) {
        $parsed = ConvertTo-StringraVersion $rawVersion
        if ($parsed) { $version = $parsed.ToString() }
    }
    $ok = $false
    if ($version) { $ok = Test-StringraVersionAtLeast $version $min }
    $hint = ""
    if (-not $ok) { $hint = "升级 Visual Studio 2022 至 $min+（VS Installer）" }
    return (New-StringraDependency -Name "Visual Studio 2022 C++" -Found $ok -Version $version -MinVersion $min `
        -InstallId "Microsoft.VisualStudio.2022.BuildTools" -Hint $hint)
}

function Get-StringraWindowsSdkDependency {
    $min = "10.0.22621.0"
    $found = $false
    $version = ""
    if ($env:WindowsSdkVerBinPath) {
        $candidate = Join-Path $env:WindowsSdkVerBinPath "x64\fxc.exe"
        if (Test-Path $candidate) {
            $found = $true
            $parsed = ConvertTo-StringraVersion $env:WindowsSdkVerBinPath
            if ($parsed) { $version = $parsed.ToString() }
        }
    }
    if (-not $found) {
        $kitsBin = Join-Path (Get-StringraProgramFilesX86) "Windows Kits\10\bin"
        if (Test-Path $kitsBin) {
            $dirs = Get-ChildItem -Path $kitsBin -Directory -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -match '^\d+\.\d+\.\d+' } |
                Sort-Object -Property { ConvertTo-StringraVersion $_.Name } -Descending
            foreach ($dir in $dirs) {
                $candidate = Join-Path $dir.FullName "x64\fxc.exe"
                if (Test-Path $candidate) {
                    $found = $true
                    $parsed = ConvertTo-StringraVersion $dir.Name
                    if ($parsed) { $version = $parsed.ToString() }
                    break
                }
            }
        }
    }
    $ok = $false
    if ($found) { $ok = Test-StringraVersionAtLeast $version $min }
    $hint = ""
    if (-not $ok) {
        $hint = "安装 Windows 11 SDK $min+（VS 安装器组件 Microsoft.VisualStudio.Component.Windows11SDK.22621）"
    }
    return (New-StringraDependency -Name "Windows SDK" -Found $ok -Version $version -MinVersion $min `
        -InstallId "Microsoft.VisualStudio.Component.Windows11SDK.22621" -Hint $hint)
}

function Get-StringraVcpkgDependency {
    $candidates = @()
    $roots = @()
    if ($env:VCPKG_ROOT) { $roots += $env:VCPKG_ROOT }
    $userRoot = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "User")
    if ($userRoot) { $roots += $userRoot }
    $machineRoot = [Environment]::GetEnvironmentVariable("VCPKG_ROOT", "Machine")
    if ($machineRoot) { $roots += $machineRoot }
    foreach ($root in $roots) {
        $candidates += (Join-Path $root "vcpkg.exe")
    }
    $candidates += "C:\dev\vcpkg\vcpkg.exe"
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path $candidate)) {
            $version = ""
            try {
                $text = (& $candidate version 2>&1 | Out-String)
                $match = [regex]::Match($text, 'version\s+(\S+)')
                if ($match.Success) { $version = $match.Groups[1].Value }
            } catch { }
            return (New-StringraDependency -Name "vcpkg" -Found $true -Version $version `
                -InstallId "" -Hint "")
        }
    }
    return (New-StringraDependency -Name "vcpkg" -Found $false -InstallId "" `
        -Hint "运行 tools\bootstrap.ps1 -AutoInstall（自动 clone 并 bootstrap 到 C:\dev\vcpkg）")
}

function Get-StringraInnoDependency {
    $candidates = @()
    $candidates += (Join-Path (Get-StringraProgramFilesX86) "Inno Setup 6\ISCC.exe")
    if ($env:ProgramFiles) {
        $candidates += (Join-Path $env:ProgramFiles "Inno Setup 6\ISCC.exe")
    }
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path $candidate)) {
            return (New-StringraDependency -Name "Inno Setup 6" -Required $false -Found $true `
                -Version "6" -InstallId "JRSoftware.InnoSetup" -Hint "")
        }
    }
    return (New-StringraDependency -Name "Inno Setup 6" -Required $false -Found $false `
        -Version "" -InstallId "JRSoftware.InnoSetup" `
        -Hint "winget install --id JRSoftware.InnoSetup -e（仅 -Installer 打包需要）")
}

# ---------------------------------------------------------------------------
# 报告
# ---------------------------------------------------------------------------
function Get-StringraDependencyReport {
    [CmdletBinding()]
    param(
        [ValidateSet("Build", "Package")]
        [string]$Scope = "Build",
        [switch]$IncludeInno
    )
    $report = New-Object System.Collections.ArrayList
    [void]$report.Add((Get-StringraGitDependency))
    [void]$report.Add((Get-StringraCMakeDependency))
    [void]$report.Add((Get-StringraNinjaDependency))
    [void]$report.Add((Get-StringraVisualStudioDependency))
    [void]$report.Add((Get-StringraWindowsSdkDependency))
    [void]$report.Add((Get-StringraVcpkgDependency))
    if ($Scope -eq "Package" -or $IncludeInno) {
        [void]$report.Add((Get-StringraInnoDependency))
    }
    return $report.ToArray()
}

# ---------------------------------------------------------------------------
# 安装辅助
# ---------------------------------------------------------------------------
function Find-StringraCachedPackage {
    param(
        [string]$CacheDir,
        [string[]]$Patterns
    )
    if ([string]::IsNullOrWhiteSpace($CacheDir) -or -not (Test-Path $CacheDir)) { return $null }
    foreach ($pattern in $Patterns) {
        $hit = Get-ChildItem -Path $CacheDir -Recurse -File -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -like $pattern } |
            Sort-Object -Property Name -Descending |
            Select-Object -First 1
        if ($hit) { return $hit.FullName }
    }
    return $null
}

function Install-StringraOfflineExecutable {
    param(
        [string]$Name,
        [string]$Path,
        [string[]]$Arguments
    )
    $process = Start-Process -FilePath $Path -ArgumentList $Arguments -Wait -PassThru
    if ($process.ExitCode -ne 0 -and $process.ExitCode -ne 3010) {
        throw "$Name 离线安装失败（退出码 $($process.ExitCode)）"
    }
}

function Install-StringraOfflineMsi {
    param(
        [string]$Name,
        [string]$Path
    )
    $argumentLine = "/i `"$Path`" /qn /norestart"
    $process = Start-Process -FilePath "msiexec.exe" -ArgumentList $argumentLine -Wait -PassThru
    if ($process.ExitCode -ne 0 -and $process.ExitCode -ne 3010) {
        throw "$Name 离线安装失败（msiexec 退出码 $($process.ExitCode)）"
    }
}

function Install-StringraWinget {
    param(
        [string]$Id,
        [switch]$UserScope
    )
    $arguments = @(
        "install", "-e", "--id", $Id, "--silent",
        "--accept-package-agreements", "--accept-source-agreements"
    )
    if ($UserScope) { $arguments += @("--scope", "user") }
    Write-Host "[deps] winget $($arguments -join ' ')"
    & winget @arguments | Out-Host
    return $LASTEXITCODE
}

function Install-StringraWingetWithUserScope {
    param(
        [string]$Id,
        [string]$Name
    )
    $code = Install-StringraWinget -Id $Id -UserScope
    if ($code -ne 0) {
        Write-Host "[deps] $Name 用户级安装失败（退出码 $code），改为默认范围重试"
        $code = Install-StringraWinget -Id $Id
    }
    if ($code -ne 0) { throw "$Name 安装失败（winget 退出码 $code）" }
}

function Install-StringraVcpkg {
    param([switch]$Offline)
    $root = $env:VCPKG_ROOT
    if ([string]::IsNullOrWhiteSpace($root)) { $root = "C:\dev\vcpkg" }
    if (-not (Test-Path (Join-Path $root "vcpkg.exe"))) {
        if ($Offline) {
            throw "离线模式无法 clone/bootstrap vcpkg；请预置 VCPKG_ROOT 或在缓存中提供 vcpkg.exe。"
        }
        if (-not (Test-StringraCommand "git")) {
            throw "安装 vcpkg 需要 git，但当前会话未找到 git。"
        }
        if (-not (Test-Path (Join-Path $root ".git"))) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $root) | Out-Null
            & git clone --depth 1 https://github.com/microsoft/vcpkg.git $root
            if ($LASTEXITCODE -ne 0) { throw "vcpkg clone 失败（退出码 $LASTEXITCODE）" }
        }
        & (Join-Path $root "bootstrap-vcpkg.bat") -disableMetrics
        if ($LASTEXITCODE -ne 0) { throw "vcpkg bootstrap 失败（退出码 $LASTEXITCODE）" }
    }
    [Environment]::SetEnvironmentVariable("VCPKG_ROOT", $root, "User")
    $env:VCPKG_ROOT = $root
    Write-Host "[deps] VCPKG_ROOT=$root"
}

function Install-StringraVsBuildTools {
    param(
        [switch]$Offline,
        [string]$Cache
    )
    if (-not (Test-StringraAdministrator)) {
        $commandLine = "vs_BuildTools.exe --quiet --wait --norestart --nocache --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.Windows11SDK.22621 --includeRecommended"
        Write-Host "[deps] 安装 Visual Studio 2022 Build Tools 需要管理员权限。"
        Write-Host "[deps] 请以管理员身份执行："
        Write-Host "  $commandLine"
        throw "需要管理员权限；请以管理员身份重试 bootstrap.ps1 -AutoInstall -InstallVsBuildTools。"
    }
    $installer = Join-Path $env:TEMP "vs_BuildTools.exe"
    if ($Offline) {
        $cached = Find-StringraCachedPackage -CacheDir $Cache -Patterns @("vs_BuildTools.exe")
        if (-not $cached) { throw "离线缓存缺少 vs_BuildTools.exe" }
        $installer = $cached
    } else {
        Write-Host "[deps] 下载 vs_BuildTools.exe ..."
        Invoke-WebRequest -Uri "https://aka.ms/vs/17/release/vs_BuildTools.exe" -OutFile $installer -UseBasicParsing
    }
    $arguments = @(
        "--quiet", "--wait", "--norestart", "--nocache",
        "--add", "Microsoft.VisualStudio.Workload.VCTools",
        "--add", "Microsoft.VisualStudio.Component.Windows11SDK.22621",
        "--includeRecommended"
    )
    $process = Start-Process -FilePath $installer -ArgumentList $arguments -Wait -PassThru
    if ($process.ExitCode -ne 0) {
        throw "Visual Studio Build Tools 安装失败（退出码 $($process.ExitCode)）"
    }
}

function Install-StringraOfflineNinja {
    param([string]$Path)
    $target = Join-Path $env:LOCALAPPDATA "Stringra\tools\ninja"
    if (Test-Path $target) { Remove-Item -Recurse -Force $target }
    New-Item -ItemType Directory -Force -Path $target | Out-Null
    Expand-Archive -Path $Path -DestinationPath $target -Force
    $exe = Get-ChildItem -Path $target -Recurse -Filter "ninja.exe" -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if (-not $exe) { throw "ninja.zip 中未找到 ninja.exe" }
    $dir = $exe.DirectoryName
    $userPath = [Environment]::GetEnvironmentVariable("Path", "User")
    if ($userPath -notlike "*$dir*") {
        if ($userPath) {
            [Environment]::SetEnvironmentVariable("Path", "$userPath;$dir", "User")
        } else {
            [Environment]::SetEnvironmentVariable("Path", $dir, "User")
        }
    }
    $env:Path = "$dir;$env:Path"
    Write-Host "[deps] Ninja 已解压到 $dir 并加入 PATH"
}

function Install-StringraNamedDependency {
    param(
        [object]$Item,
        [switch]$Offline,
        [string]$Cache
    )
    switch ($Item.Name) {
        'Git' {
            if ($Offline) {
                $package = Find-StringraCachedPackage -CacheDir $Cache -Patterns @("*git*.exe")
                if (-not $package) { throw "离线缓存缺少 Git 安装包（*git*.exe）" }
                Install-StringraOfflineExecutable -Name "Git" -Path $package `
                    -Arguments @("/VERYSILENT", "/NORESTART", "/SP-")
            } else {
                Install-StringraWingetWithUserScope -Id "Git.Git" -Name "Git"
            }
        }
        'CMake' {
            if ($Offline) {
                $package = Find-StringraCachedPackage -CacheDir $Cache -Patterns @("*cmake*.msi", "*cmake*.exe")
                if (-not $package) { throw "离线缓存缺少 CMake 安装包（*cmake*.msi|*.exe）" }
                if ($package.ToLowerInvariant().EndsWith(".msi")) {
                    Install-StringraOfflineMsi -Name "CMake" -Path $package
                } else {
                    Install-StringraOfflineExecutable -Name "CMake" -Path $package -Arguments @("/S")
                }
            } else {
                Install-StringraWingetWithUserScope -Id "Kitware.CMake" -Name "CMake"
            }
        }
        'Ninja' {
            if ($Offline) {
                $package = Find-StringraCachedPackage -CacheDir $Cache -Patterns @("*ninja*.zip")
                if (-not $package) { throw "离线缓存缺少 Ninja 包（*ninja*.zip）" }
                Install-StringraOfflineNinja -Path $package
            } else {
                Install-StringraWingetWithUserScope -Id "Ninja-build.Ninja" -Name "Ninja"
            }
        }
        'Visual Studio 2022 C++' {
            Install-StringraVsBuildTools -Offline:$Offline -Cache $Cache
        }
        'Windows SDK' {
            $sdk = Get-StringraWindowsSdkDependency
            if (-not $sdk.Found) {
                throw "Windows SDK 未安装；请通过 VS 安装器添加 Microsoft.VisualStudio.Component.Windows11SDK.22621。"
            }
        }
        'vcpkg' {
            Install-StringraVcpkg -Offline:$Offline
        }
        'Inno Setup 6' {
            if ($Offline) {
                $package = Find-StringraCachedPackage -CacheDir $Cache -Patterns @("innosetup*.exe")
                if (-not $package) { throw "离线缓存缺少 Inno Setup 安装包（innosetup*.exe）" }
                Install-StringraOfflineExecutable -Name "Inno Setup 6" -Path $package `
                    -Arguments @("/VERYSILENT", "/NORESTART", "/SP-")
            } else {
                Install-StringraWingetWithUserScope -Id "JRSoftware.InnoSetup" -Name "Inno Setup 6"
            }
        }
        default {
            throw "未知依赖项：$($Item.Name)"
        }
    }
}

function Install-StringraDependencies {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][object[]]$Report,
        [switch]$AllowVs,
        [switch]$AllowInno,
        [switch]$Offline,
        [string]$InstallerCache = ""
    )
    if (Test-StringraCi) {
        throw "CI 环境（CI/TF_BUILD）只检查依赖、不自动安装。请预先在运行器镜像中安装所需工具后重试。"
    }

    $targets = @()
    foreach ($item in $Report) {
        if ($item.Found) { continue }
        if ($item.Required) { $targets += $item; continue }
        if ($AllowInno -and $item.Name -eq "Inno Setup 6") { $targets += $item }
    }

    if ($targets.Count -eq 0) {
        Write-Host "[deps] 没有需要安装的依赖。"
        return
    }
    if ($Offline) {
        if ([string]::IsNullOrWhiteSpace($InstallerCache)) {
            throw "离线安装需要 -InstallerCache <目录>。"
        }
        if (-not (Test-Path $InstallerCache)) {
            throw "离线缓存目录不存在：$InstallerCache"
        }
    } elseif (-not (Test-StringraCommand "winget")) {
        throw "未找到 winget，无法自动安装。请安装 App Installer，或改用 -Offline -InstallerCache。"
    }

    $errors = @()
    foreach ($item in $targets) {
        try {
            Write-Host "[deps] 安装 $($item.Name) ..."
            if ($item.Name -eq "Visual Studio 2022 C++" -and -not $AllowVs) {
                throw "安装 VS Build Tools 需显式使用 -InstallVsBuildTools（bootstrap.ps1）或 -AllowVs。"
            }
            if ($item.Name -eq "Inno Setup 6" -and -not $AllowInno) {
                throw "安装 Inno Setup 6 需显式使用 -AllowInno。"
            }
            Install-StringraNamedDependency -Item $item -Offline:$Offline -Cache $InstallerCache
            Update-StringraSessionPath -Quiet
        } catch {
            $errors += "$($item.Name): $($_.Exception.Message)"
        }
    }

    Update-StringraSessionPath
    if ($errors.Count -gt 0) {
        throw ("依赖自动安装未全部成功：`n" + ($errors -join "`n"))
    }
    Write-Host "[deps] 依赖安装完成。"
}

# ---------------------------------------------------------------------------
# 断言入口
# ---------------------------------------------------------------------------
function Assert-StringraDependencies {
    [CmdletBinding()]
    param(
        [ValidateSet("Build", "Package")]
        [string]$Scope = "Build",
        [switch]$AutoInstall,
        [switch]$InstallVsBuildTools,
        [switch]$Offline,
        [string]$InstallerCache = "",
        [switch]$CheckOnly
    )

    $report = @(Get-StringraDependencyReport -Scope $Scope)
    $missing = @($report | Where-Object { $_.Required -and -not $_.Found })

    if ($missing.Count -eq 0) {
        Write-Host "[deps] $Scope 依赖检查通过（$($report.Count) 项）。"
        return $report
    }

    if ($CheckOnly) {
        Write-Host "[deps] $Scope 依赖检查未通过，缺失项如下："
        $report | Format-Table Name, Required, Found, Version, MinVersion -AutoSize | Out-String | Write-Host
        foreach ($item in $missing) {
            Write-Host "- $($item.Name)：$($item.Hint)"
        }
        Write-Host "[deps] 最短修复命令：powershell -ExecutionPolicy Bypass -File tools\bootstrap.ps1 -AutoInstall"
        throw "依赖检查失败（缺失 $($missing.Count) 项）。"
    }

    if ($AutoInstall) {
        if ($Offline -and [string]::IsNullOrWhiteSpace($InstallerCache)) {
            throw "离线自动安装需要 -InstallerCache <目录>。"
        }
        Install-StringraDependencies -Report $report -AllowVs:$($InstallVsBuildTools.IsPresent) `
            -Offline:$Offline -InstallerCache $InstallerCache
        $report = @(Get-StringraDependencyReport -Scope $Scope)
        $missing = @($report | Where-Object { $_.Required -and -not $_.Found })
        if ($missing.Count -gt 0) {
            $details = ($missing | ForEach-Object { "- $($_.Name)：$($_.Hint)" }) -join "`n"
            throw "自动安装后仍有缺失依赖：`n$details"
        }
        Write-Host "[deps] $Scope 依赖检查通过（$($report.Count) 项）。"
        return $report
    }

    $details = ($missing | ForEach-Object { "- $($_.Name)（要求 $($_.MinVersion)）：$($_.Hint)" }) -join "`n"
    throw "缺少必需依赖：`n$details`n最短修复命令：powershell -ExecutionPolicy Bypass -File tools\bootstrap.ps1 -AutoInstall"
}

Export-ModuleMember -Function Get-StringraDependencyReport, Install-StringraDependencies, Assert-StringraDependencies
