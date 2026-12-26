<#
.SYNOPSIS
    Install the LLVM development libraries for Windows.
.PARAMETER Version
    LLVM release in major.minor.patch form.
.PARAMETER Architecture
    Archive architecture, x86_64 or aarch64. Defaults to the host.
.PARAMETER Destination
    Installation directory. Defaults to the repository dependency cache.
.PARAMETER ArchivePath
    Use a local release archive instead of downloading it.
.PARAMETER ExpectedSha256
    Verify the archive against this SHA-256 digest.
.PARAMETER Help
    Show help before installing anything.
#>
[CmdletBinding()]
param(
    [ValidatePattern('^\d+\.\d+\.\d+$')]
    [string]$Version = '23.1.3',
    [ValidateSet('x86_64', 'aarch64')]
    [string]$Architecture = $(if ([System.Runtime.InteropServices.RuntimeInformation]::OSArchitecture -eq 'Arm64') { 'aarch64' } else { 'x86_64' }),
    [string]$Destination = '',
    [string]$ArchivePath = '',
    [string]$ExpectedSha256 = '',
    [switch]$Help
)

if ($Help) {
    Get-Help $PSCommandPath -Full
    return
}

$ErrorActionPreference = 'Stop'

function Get-FileSha256([string]$Path) {
    $stream = [System.IO.File]::OpenRead($Path)
    try {
        $digest = [System.Security.Cryptography.SHA256]::Create().ComputeHash($stream)
        return ([System.BitConverter]::ToString($digest) -replace '-', '').ToLowerInvariant()
    } finally {
        $stream.Dispose()
    }
}

$root = Split-Path $PSScriptRoot -Parent
if (-not $Destination) {
    $suffix = if ($Architecture -eq 'x86_64') { '' } else { '-aarch64' }
    $Destination = Join-Path $root ".deps-cache/llvm-dev-$version$suffix"
}
New-Item -ItemType Directory -Force -Path $Destination | Out-Null
$Destination = (Resolve-Path -LiteralPath $Destination).Path
$members = @('include/llvm', 'include/llvm-c', 'include/clang-c', 'lib/LLVMSupport.lib',
             'lib/LLVMDemangle.lib', 'lib/libclang.lib', 'bin/libclang.dll')
$required = @('include/llvm/Support/CommandLine.h', 'include/llvm-c/DataTypes.h',
              'include/clang-c/Index.h', 'lib/LLVMSupport.lib', 'lib/LLVMDemangle.lib',
              'lib/libclang.lib', 'bin/libclang.dll')
if (@($required | Where-Object { -not (Test-Path -LiteralPath (Join-Path $Destination $_)) }).Count -eq 0) {
    $identityPath = Join-Path $Destination '.ascii-chat-llvm-identity.json'
    if (Test-Path -LiteralPath $identityPath) {
        $identity = Get-Content -Raw -LiteralPath $identityPath | ConvertFrom-Json
        if ($identity.version -ne $Version -or $identity.architecture -ne $Architecture) {
            throw "LLVM development destination contains $($identity.version) $($identity.architecture), requested $Version ${Architecture}: $Destination"
        }
    } else {
        $config = Join-Path $Destination 'include/llvm/Config/llvm-config.h'
        $dll = Join-Path $Destination 'bin/libclang.dll'
        if (-not (Test-Path -LiteralPath $config) -or (Get-Content -Raw -LiteralPath $config) -notmatch "(?m)^#define LLVM_VERSION_STRING `"$([regex]::Escape($Version))`"\s*$") {
            throw "Cannot verify LLVM version at $Destination; use a separate destination"
        }
        $stream = [System.IO.File]::OpenRead($dll)
        try {
            $reader = [System.IO.BinaryReader]::new($stream)
            $stream.Position = 0x3c
            $peOffset = $reader.ReadInt32()
            $stream.Position = $peOffset
            if ($reader.ReadUInt32() -ne 0x4550) { throw 'Invalid PE signature' }
            $machine = $reader.ReadUInt16()
            $expectedMachine = if ($Architecture -eq 'aarch64') { 0xaa64 } else { 0x8664 }
            if ($machine -ne $expectedMachine) { throw "LLVM library architecture does not match $Architecture" }
        } finally { $stream.Dispose() }
    }
    Write-Host "LLVM development files already present: $Destination"
    return
}

$prefix = "clang+llvm-$version-$Architecture-pc-windows-msvc"
$archive = if ($ArchivePath) { $ArchivePath } else { Join-Path $Destination "$prefix.tar.xz" }
$hash = $ExpectedSha256
if (-not $hash -and $Version -eq '23.1.3') {
    $hash = if ($Architecture -eq 'x86_64') {
        '9ee6a2192fbb30c776415af529927f76ca6b5d1d55699bb1315f9878e610b5b8'
    } else {
        '4a42903db59f990a10c245eb32999f1e3247c37ba66de87f8f8dc2338ed9a79b'
    }
}
if (-not $hash) { throw 'Provide -ExpectedSha256 for an LLVM archive other than 23.1.3.' }
if ($hash -notmatch '^[0-9a-fA-F]{64}$') { throw 'ExpectedSha256 must be a SHA-256 digest.' }
if (-not (Test-Path -LiteralPath $archive)) {
    if ($ArchivePath) { throw "LLVM archive not found: $archive" }
    $url = "https://github.com/llvm/llvm-project/releases/download/llvmorg-$version/$prefix.tar.xz"
    Write-Host "Downloading LLVM $version development archive for $Architecture"
    $partial = "$archive.download"
    $downloaded = $false
    for ($attempt = 1; $attempt -le 3 -and -not $downloaded; $attempt++) {
        Remove-Item -LiteralPath $partial -Force -ErrorAction SilentlyContinue
        try {
            Write-Host "LLVM download attempt $attempt/3"
            & curl.exe --fail --location --http1.1 --header 'Connection: close' `
                --connect-timeout 30 --max-time 300 --speed-limit 1024 --speed-time 30 `
                --retry 3 --retry-delay 5 --retry-all-errors --output $partial $url
            if ($LASTEXITCODE -ne 0) { throw "curl.exe exited with code $LASTEXITCODE" }
            $downloaded = $true
        } catch {
            if ($attempt -eq 3) { throw }
            Write-Warning "LLVM download attempt $attempt failed: $($_.Exception.Message); retrying"
            Start-Sleep -Seconds ([int](5 * $attempt))
        }
    }
    if ((Get-FileSha256 $partial) -ne $hash.ToLowerInvariant()) {
        throw "LLVM development archive SHA-256 mismatch: $partial"
    }
    Move-Item -LiteralPath $partial -Destination $archive
}
if ((Get-FileSha256 $archive) -ne $hash.ToLowerInvariant()) {
    throw "LLVM development archive SHA-256 mismatch: $archive"
}
$tar = Join-Path $env:SystemRoot 'System32/tar.exe'
$archiveMembers = @($members | ForEach-Object { "$prefix/$_" })
& $tar -xf $archive -C $Destination --strip-components 1 @archiveMembers
if ($LASTEXITCODE -ne 0) { throw "LLVM development archive extraction failed: $LASTEXITCODE" }
$missing = @($required | Where-Object { -not (Test-Path -LiteralPath (Join-Path $Destination $_)) })
if ($missing.Count) { throw "LLVM development archive is missing: $($missing -join ', ')" }
@{ version = $Version; architecture = $Architecture } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $Destination '.ascii-chat-llvm-identity.json') -Encoding utf8
Write-Host "LLVM development files installed: $Destination"
