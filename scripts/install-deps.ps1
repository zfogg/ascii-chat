#!/usr/bin/env pwsh
<#
.SYNOPSIS
    Install dependencies for ascii-chat

.DESCRIPTION
    Installs all dependencies before CMake configuration by default. Use -Package
    to install selected tools or vcpkg ports.

.PARAMETER Triplet
    The vcpkg triplet to use (e.g., x64-windows-static, arm64-windows, x86-windows)
    If not specified, automatically determined based on Config and Architecture

.PARAMETER Config
    Build configuration: Debug, Release, or Dev (default: Debug)

.PARAMETER Architecture
    Target architecture: x64, x86, arm64, or arm (default: auto-detect)

.PARAMETER Release
    Convenience switch to install Release dependencies (equivalent to -Config Release)

.PARAMETER Package
    Install one package. Repeat the argument to install multiple packages.

.PARAMETER ListPackages
    List supported package names and exit

.PARAMETER Help
    Show usage and exit before installing anything

.EXAMPLE
    ./install-deps.ps1
    ./install-deps.ps1 -Package dprint -Package opus
    ./install-deps.ps1 -Release
    ./install-deps.ps1 -Config Release
    ./install-deps.ps1 -Architecture arm64
    ./install-deps.ps1 -Triplet x64-windows-static
#>

param(
    [string]$Triplet = "",
    [ValidateSet("Debug", "Release", "Dev")]
    [string]$Config = "Debug",
    [ValidateSet("x64", "x86", "arm64", "arm", "")]
    [string]$Architecture = "",
    [switch]$Release,
    [switch]$ListPackages,
    [switch]$Help
)

if ($Help) {
    Write-Output @'
Usage: install-deps.ps1 [-Triplet TRIPLET] [-Config Debug|Release|Dev]
    [-Architecture ARCH] [-Release] [-Package NAME ...] [-ListPackages] [-Help]

Install the ascii-chat build dependencies. Repeat -Package to select packages,
or use -ListPackages to list names. With no selection, install all dependencies.
'@
    return
}

$ErrorActionPreference = "Stop"

function Install-Dprint {
    if (-not $env:DPRINT_INSTALL -and (Get-Command dprint -ErrorAction SilentlyContinue)) {
        & dprint --version
        if ($LASTEXITCODE -ne 0) { throw 'dprint version check failed.' }
        return
    }

    $InstallDir = if ($env:DPRINT_INSTALL) { $env:DPRINT_INSTALL } else { Join-Path $env:USERPROFILE '.dprint' }
    $BinDir = Join-Path $InstallDir 'bin'
    $Executable = Join-Path $BinDir 'dprint.exe'
    if (-not (Test-Path -LiteralPath $Executable)) {
        $Version = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'dprint-version') -Raw).Trim()
        $Target = switch ([System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture) {
            'Arm64' { 'aarch64-pc-windows-msvc' }
            'X64' { 'x86_64-pc-windows-msvc' }
            default { throw 'Install dprint for this Windows architecture and put it on PATH.' }
        }
        $Archive = Join-Path ([IO.Path]::GetTempPath()) "ascii-chat-dprint-$([guid]::NewGuid()).zip"
        try {
            Invoke-WebRequest "https://github.com/dprint/dprint/releases/download/$Version/dprint-$Target.zip" -OutFile $Archive
            Expand-Archive -LiteralPath $Archive -DestinationPath $BinDir
        } finally {
            if (Test-Path -LiteralPath $Archive) { Remove-Item -LiteralPath $Archive }
        }
    }
    & $Executable --version
    if ($LASTEXITCODE -ne 0) { throw 'dprint version check failed.' }
    if (($env:Path -split [IO.Path]::PathSeparator) -notcontains $BinDir) {
        $env:Path = "$BinDir;$env:Path"
        Write-Host "Add $BinDir to PATH to run dprint in a new shell."
    }
}

# The PowerShell binder rejects repeated named parameters. Parse -Package from
# the remaining arguments so callers can repeat it without losing named options.
$RequestedPackages = @()
for ($index = 0; $index -lt $args.Count; $index++) {
    if ($args[$index] -ine '-Package') {
        throw "Unknown argument '$($args[$index])'. Use -ListPackages for supported packages."
    }
    $index++
    if ($index -ge $args.Count) { throw '-Package requires a value.' }
    if (@($args[$index]).Count -eq 0) { throw '-Package requires a value.' }
    foreach ($value in @($args[$index])) {
        $value = [string]$value
        if ([string]::IsNullOrWhiteSpace($value) -or $value.StartsWith('-')) {
            throw '-Package requires a value.'
        }
        $RequestedPackages += $value.ToLowerInvariant()
    }
}

$Ports = @(
    'abseil', 'ffmpeg', 'fftw3', 'fontconfig', 'freetype', 'icu', 'libdatachannel',
    'libsodium', 'libuv', 'libwebsockets', 'mimalloc', 'miniupnpc', 'openssl', 'opus',
    'pcre2', 'portaudio', 'sqlite3', 'yyjson', 'zstd'
)
$Tools = @('cmake', 'dprint', 'go', 'llvm', 'llvm-dev', 'meson', 'mingw', 'ninja', 'python', 'sccache', 'uv', 'vite-plus', 'yt-dlp')
$SupportedPackages = $Tools + $Ports
$Aliases = @{ clang = 'llvm'; 'clang++' = 'llvm'; fftw = 'fftw3' }
$SelectedPackages = @()
foreach ($Name in $RequestedPackages) {
    if ($Aliases.ContainsKey($Name)) { $Name = $Aliases[$Name] }
    if ($Name -notin $SupportedPackages) { throw "Unsupported package '$Name'. Use -ListPackages for supported packages." }
    if ($Name -notin $SelectedPackages) { $SelectedPackages += $Name }
}
if ($ListPackages) { $SupportedPackages | Sort-Object; return }
$InstallAll = $SelectedPackages.Count -eq 0
if ($InstallAll) { $SelectedPackages = $SupportedPackages }

function Install-ScoopTool([string]$Name, [string]$Command = $Name) {
    if (Get-Command $Command -ErrorAction SilentlyContinue) { return }
    if (-not (Get-Command scoop -ErrorAction SilentlyContinue)) { throw "Install Scoop to install $Name, or add $Command to PATH." }
    & scoop install $Name
    if ($LASTEXITCODE -ne 0) { throw "Scoop installation of $Name failed." }
    $ScoopRoot = if ($env:SCOOP) { $env:SCOOP } else { Join-Path $env:USERPROFILE 'scoop' }
    $ScoopShims = Join-Path $ScoopRoot 'shims'
    if (Test-Path -LiteralPath $ScoopShims) { $env:Path = "$ScoopShims;$env:Path" }
    if (-not (Get-Command $Command -ErrorAction SilentlyContinue)) { throw "$Name was installed but $Command is not on PATH." }
}

function Install-Uv {
    if (Get-Command uv -ErrorAction SilentlyContinue) { return }
    Invoke-RestMethod https://astral.sh/uv/install.ps1 | Invoke-Expression
    $env:Path = "$env:USERPROFILE\.local\bin;$env:Path"
    if (-not (Get-Command uv -ErrorAction SilentlyContinue)) { throw 'uv installation failed.' }
}

function Invoke-Uv {
    Install-Uv
    & uv @args
    if ($LASTEXITCODE -ne 0) { throw "uv $args failed." }
}

function Install-VitePlus {
    if (-not (Get-Command vp -ErrorAction SilentlyContinue)) {
        Invoke-RestMethod https://vite.plus/ps1 | Invoke-Expression
        $env:Path = "$env:USERPROFILE\.vite-plus\bin;$env:Path"
    }
    if (-not (Get-Command vp -ErrorAction SilentlyContinue)) { throw 'Vite+ was not found on PATH.' }
    if ($InstallAll) {
        Push-Location (Split-Path $PSScriptRoot -Parent)
        try {
            & vp install --frozen-lockfile --ignore-scripts
            if ($LASTEXITCODE -ne 0) { throw 'Vite+ workspace dependencies failed to install.' }
        } finally { Pop-Location }
    } else {
        & vp --version
        if ($LASTEXITCODE -ne 0) { throw 'Vite+ version check failed.' }
    }
}

function Install-Llvm {
    Install-ScoopTool llvm clang.exe
    $Clang = Get-Command clang.exe
    $ClangVersion = (& $Clang.Source --version | Select-Object -First 1)
    $ResourceDir = (& $Clang.Source -print-resource-dir | Select-Object -First 1)
    if (-not $ResourceDir) { throw 'Clang did not report its resource directory.' }
    $LlvmRoot = Split-Path (Split-Path (Split-Path $ResourceDir -Parent) -Parent) -Parent
    $LibClang = Join-Path $LlvmRoot 'bin/libclang.dll'
    if ($ClangVersion -notmatch 'clang version (\d+)\.' -or [int]$Matches[1] -lt 19 -or -not (Test-Path -LiteralPath $LibClang)) {
        throw "LLVM 19 or newer and matching libclang.dll are required. Found $ClangVersion."
    }
}

function Install-LlvmDev {
    if (-not $env:ASCIICHAT_LLVM_DEV_ROOT) {
        & (Join-Path $PSScriptRoot 'install-llvm-dev.ps1')
    }
}

# Handle -Release convenience switch
if ($Release) {
    $Config = "Release"
}

# Detect architecture if not specified
if (-not $Architecture) {
    $Architecture = if ([Environment]::Is64BitOperatingSystem) {
        # Check if running on ARM64
        $ProcessorArch = if ($env:PROCESSOR_ARCHITEW6432) { $env:PROCESSOR_ARCHITEW6432 } else { $env:PROCESSOR_ARCHITECTURE }
        if ($ProcessorArch -eq "ARM64") {
            "arm64"
        } else {
            "x64"
        }
    } else {
        # 32-bit OS
        $ProcessorArch = $env:PROCESSOR_ARCHITECTURE
        if ($ProcessorArch -eq "ARM") {
            "arm"
        } else {
            "x86"
        }
    }
    Write-Host "Auto-detected architecture: $Architecture" -ForegroundColor Cyan
}

$RunningOnWindows = [Environment]::OSVersion.Platform -eq [PlatformID]::Win32NT

Write-Host "`n=== ascii-chat Dependency Installer ===`n" -ForegroundColor Cyan

function Install-Go {
    # SQL catalog generation builds mmmbed from its pinned Go sources.
    if (-not (Get-Command go -ErrorAction SilentlyContinue)) {
        if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
            throw "Go is required. Install Go or winget and rerun this script."
        }
        & winget install --id GoLang.Go --exact --accept-package-agreements --accept-source-agreements
        if ($LASTEXITCODE -ne 0) { throw "Go installation failed." }
        $MachinePath = [Environment]::GetEnvironmentVariable('Path', 'Machine')
        $UserPath = [Environment]::GetEnvironmentVariable('Path', 'User')
        $env:Path = "$MachinePath;$UserPath;$env:Path"
        if (-not (Get-Command go -ErrorAction SilentlyContinue)) {
            throw "Go was installed but is not on PATH. Open a new shell and rerun this script."
        }
    }
}

function Initialize-ProjectGo {
    $ModuleFile = Join-Path $PSScriptRoot '../deps/ascii-chat-deps/mmmbed/go.mod'
    if (-not (Test-Path -LiteralPath $ModuleFile)) { throw "mmmbed source is missing ($ModuleFile)." }
    $GoVersion = & go version
    $GoToolVersion = ((Get-Content -LiteralPath $ModuleFile | Where-Object { $_ -match '^go ' }) -replace '^go\s+', '').Trim()
    if (-not $GoToolVersion) { throw "mmmbed/go.mod does not specify a Go version." }
    $GoSwitch = & go env GOTOOLCHAIN 2>$null
    $InstalledGo = if ($GoVersion -match 'go(\d+\.\d+(?:\.\d+)?)') { [version]$Matches[1] } else { [version]'0.0' }
    $GoAutomatic = $GoSwitch -match '^(auto|path|.+\+(auto|path))$'
    if (-not $GoSwitch -or (-not $GoAutomatic -and $InstalledGo -lt [version]$GoToolVersion)) {
        $GoToolDir = & go env GOBIN
        if (-not $GoToolDir) {
            $GoPaths = (& go env GOPATH) -split [IO.Path]::PathSeparator
            $GoToolDir = Join-Path $GoPaths[0] 'bin'
        }
        New-Item -ItemType Directory -Force -Path $GoToolDir | Out-Null
        $PreviousGoBin = $env:GOBIN
        try {
            $env:GOBIN = $GoToolDir
            & go install "golang.org/dl/go$GoToolVersion@latest"
            if ($LASTEXITCODE -ne 0) { throw "Could not install the Go toolchain launcher." }
            & (Join-Path $GoToolDir "go$GoToolVersion.exe") download
            if ($LASTEXITCODE -ne 0) { throw "Could not download the Go toolchain." }
        } finally {
            $env:GOBIN = $PreviousGoBin
        }
    }
}

function Install-Mingw {
    if ($RunningOnWindows -and $Architecture -eq 'arm64' -and -not (Get-Command aarch64-w64-mingw32-clang -ErrorAction SilentlyContinue)) {
        $MsysRoot = $env:MSYS2_ROOT
        if (-not $MsysRoot) { $MsysRoot = Join-Path $env:LOCALAPPDATA 'Programs/ascii-chat-msys2' }
        $MsysBash = Join-Path $MsysRoot 'usr/bin/bash.exe'
        if (-not (Test-Path -LiteralPath $MsysBash)) {
            if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
                throw "MSYS2 is required for the ARM64 CGo compiler. Install MSYS2 or winget and rerun this script."
            }
            & winget install --id MSYS2.MSYS2 --exact --location $MsysRoot --accept-package-agreements --accept-source-agreements
            if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $MsysBash)) {
                throw "MSYS2 installation failed. Set MSYS2_ROOT to an existing installation and rerun this script."
            }
        }
        & $MsysBash -lc 'pacman -S --needed --noconfirm mingw-w64-clang-aarch64-toolchain'
        if ($LASTEXITCODE -ne 0) { throw "ARM64 MinGW toolchain installation failed." }
        $CompilerDir = Join-Path $MsysRoot 'clangarm64/bin'
        if (-not (Test-Path -LiteralPath (Join-Path $CompilerDir 'aarch64-w64-mingw32-clang.exe'))) {
            throw "ARM64 MinGW compiler was not found in $CompilerDir."
        }
        $UserPath = [Environment]::GetEnvironmentVariable('Path', 'User')
        if (($UserPath -split ';') -notcontains $CompilerDir) {
            [Environment]::SetEnvironmentVariable('Path', "$UserPath;$CompilerDir", 'User')
        }
        $env:Path = "$CompilerDir;$env:Path"
    }

    if ($RunningOnWindows -and $Architecture -ne 'arm64' -and -not (Get-Command gcc -ErrorAction SilentlyContinue)) {
        if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
            throw "MinGW GCC is required for CGo. Install it or winget and rerun this script."
        }
        if ($Architecture -ne 'x64') {
            throw "Install a native MinGW GCC toolchain for $Architecture and rerun this script."
        }
        & winget install --id BrechtSanders.WinLibs.POSIX.UCRT --exact --accept-package-agreements --accept-source-agreements
        if ($LASTEXITCODE -ne 0) { throw "MinGW GCC installation failed." }
        $MachinePath = [Environment]::GetEnvironmentVariable('Path', 'Machine')
        $UserPath = [Environment]::GetEnvironmentVariable('Path', 'User')
        $env:Path = "$MachinePath;$UserPath;$env:Path"
        if (-not (Get-Command gcc -ErrorAction SilentlyContinue)) {
            throw "MinGW GCC was installed but is not on PATH. Open a new shell and rerun this script."
        }
    }
}

function Install-VcpkgPorts {
    # Check if vcpkg is available
    if (-not $env:VCPKG_ROOT) {
        Write-Host "ERROR: VCPKG_ROOT environment variable not set" -ForegroundColor Red
        Write-Host "Please install vcpkg and set VCPKG_ROOT to point to it" -ForegroundColor Yellow
        Write-Host "Example: `$env:VCPKG_ROOT = 'C:\path\to\vcpkg'" -ForegroundColor Yellow
        exit 1
    }

    $VcpkgRoot = $env:VCPKG_ROOT

    # Detect platform and set vcpkg executable name
    # Windows PowerShell 5.1 does not define the PowerShell Core platform variables.
    if ($RunningOnWindows) {
        $VcpkgExe = Join-Path $VcpkgRoot "vcpkg.exe"
        $Platform = "windows"
    } elseif ($IsMacOS) {
        $VcpkgExe = Join-Path $VcpkgRoot "vcpkg"
        $Platform = "osx"
    } elseif ($IsLinux) {
        $VcpkgExe = Join-Path $VcpkgRoot "vcpkg"
        $Platform = "linux"
    } else {
        Write-Host "ERROR: Unknown platform" -ForegroundColor Red
        exit 1
    }

    if (-not (Test-Path $VcpkgExe)) {
        Write-Host "ERROR: vcpkg not found at: $VcpkgExe" -ForegroundColor Red
        Write-Host "Please bootstrap vcpkg first by running:" -ForegroundColor Yellow
        exit 1
    }

    Write-Host "Found vcpkg at: $VcpkgRoot" -ForegroundColor Green
    Write-Host "Detected platform: $Platform" -ForegroundColor Green

    # Determine triplet based on platform, config, and architecture
    if (-not $Triplet) {
        $BaseTriplet = "$Architecture-$Platform"
        # Only Windows uses -static suffix for Release builds
        # Linux/macOS use regular triplets (vcpkg defaults to static linking on Unix)
        if ($RunningOnWindows -and $Config -eq "Release") {
            $Triplet = "$BaseTriplet-static"
        } else {
            $Triplet = $BaseTriplet
        }
    }

    Write-Host "Target architecture: $Architecture" -ForegroundColor Green
    Write-Host "Using triplet: $Triplet" -ForegroundColor Green
    Write-Host "Build configuration: $Config" -ForegroundColor Green

    # Show what type of libraries will be installed
    if ($RunningOnWindows) {
        if ($Triplet -like "*-static") {
            Write-Host "Installing STATIC libraries (no DLLs required)" -ForegroundColor Cyan
        } else {
            Write-Host "Installing DYNAMIC libraries (DLLs required)" -ForegroundColor Cyan
        }
    } else {
        Write-Host "Installing packages from vcpkg" -ForegroundColor Cyan
    }

    # Classic-mode installs do not read this repository's vcpkg configuration.
    $OverlayPorts = Join-Path (Split-Path $PSScriptRoot -Parent) "vcpkg-overlay"

    foreach ($Port in $SelectedPorts) {
        $PackageSpec = "${Port}:${Triplet}"
        Write-Host "`n  Installing: $PackageSpec" -ForegroundColor Yellow

        # Check if already installed using direct command execution
        $Installed = & $VcpkgExe list $PackageSpec 2>$null

        if ($Installed -match ("^" + [regex]::Escape($PackageSpec) + "\s")) {
            Write-Host "    ✓ Already installed: $PackageSpec" -ForegroundColor DarkGray
            continue
        }

        # Install the package using direct command execution (not Invoke-Expression)
        Write-Host "    Running: vcpkg install $PackageSpec --overlay-ports=$OverlayPorts" -ForegroundColor Gray
        try {
            & $VcpkgExe install $PackageSpec "--overlay-ports=$OverlayPorts"
            if ($LASTEXITCODE -ne 0) {
                throw "vcpkg install failed with exit code $LASTEXITCODE"
            }
            Write-Host "    ✓ Installed: $PackageSpec" -ForegroundColor Green
        } catch {
            Write-Host "    ✗ ERROR: Failed to install $PackageSpec" -ForegroundColor Red
            Write-Host "    $_" -ForegroundColor Red
            exit 1
        }
    }

    Write-Host "`n=== Verifying Installation ===" -ForegroundColor Cyan
    Write-Host ""

    $AllInstalled = $true
    foreach ($Port in $SelectedPorts) {
        $PackageSpec = "${Port}:${Triplet}"
        $Installed = & $VcpkgExe list $PackageSpec 2>$null

        if ($Installed -match ("^" + [regex]::Escape($PackageSpec) + "\s")) {
            Write-Host "  ✓ $PackageSpec" -ForegroundColor Green
        } else {
            Write-Host "  ✗ $PackageSpec (NOT INSTALLED)" -ForegroundColor Red
            $AllInstalled = $false
        }
    }

    Write-Host ""

    if (-not $AllInstalled) { throw "Some selected vcpkg ports failed verification." }
}

if ($InstallAll) {
    $RepoRoot = Split-Path $PSScriptRoot -Parent
    if (Test-Path -LiteralPath (Join-Path $RepoRoot '.git')) {
        & git -C $RepoRoot submodule update --init --recursive --depth 1
        if ($LASTEXITCODE -ne 0) { throw 'Submodule initialization failed.' }
    }
}

foreach ($Name in $SelectedPackages) {
    switch ($Name) {
        'cmake' { Install-ScoopTool cmake }
        'dprint' { Install-Dprint }
        'go' {
            Install-Go
            if ($InstallAll) { Initialize-ProjectGo }
        }
        'llvm' { Install-Llvm }
        'llvm-dev' { Install-LlvmDev }
        'meson' { Invoke-Uv tool install meson }
        'mingw' { Install-Mingw }
        'ninja' { Install-ScoopTool ninja }
        'python' { Invoke-Uv python install 3.15 }
        'sccache' { Install-ScoopTool sccache }
        'uv' { Install-Uv }
        'vite-plus' { Install-VitePlus }
        'yt-dlp' { Invoke-Uv tool install 'yt-dlp[default]' }
    }
}

$SelectedPorts = @($SelectedPackages | Where-Object { $_ -in $Ports })
if ($SelectedPorts.Count) { Install-VcpkgPorts }
if ($InstallAll) {
    Invoke-Uv sync --project (Join-Path $PSScriptRoot '../tests/python/ascii_chat_tests') --frozen --python 3.15 --managed-python
}
