param(
    [Parameter(Mandatory)][string]$Tag,
    [Parameter(Mandatory)][ValidateSet('amd64', 'arm64')][string]$Arch,
    [string]$CertPath,
    [switch]$Unsigned
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$version = $Tag.Substring(1)
$base = "$version-Windows-$Arch"
$work = Join-Path $env:RUNNER_TEMP ([guid]::NewGuid().ToString())
New-Item -ItemType Directory $work | Out-Null
$runtime = "$work/runtime"
$sdk = "$work/sdk"
Expand-Archive "dist/ascii-chat-$base.zip" $runtime
Expand-Archive "dist/libasciichat-$base.zip" $sdk
$exe = "$runtime/bin/ascii-chat.exe"
$dll = "$sdk/bin/asciichat.dll"
$msi = "dist/ascii-chat-$base.msi"

if (!$Unsigned) {
    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

public static class AsciiChatWinTrust {
    private static readonly Guid WINTRUST_ACTION_GENERIC_VERIFY_V2 =
        new Guid("00AAC56B-CD44-11d0-8CC2-00C04FC295EE");

    private const uint WTD_UI_NONE = 2;
    private const uint WTD_REVOKE_NONE = 0;
    private const uint WTD_CHOICE_FILE = 1;
    private const uint WTD_STATEACTION_VERIFY = 1;
    private const uint WTD_STATEACTION_CLOSE = 2;

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct WINTRUST_FILE_INFO {
        public uint cbStruct;
        public string pcwszFilePath;
        public IntPtr hFile;
        public IntPtr pgKnownSubject;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct WINTRUST_DATA {
        public uint cbStruct;
        public IntPtr pPolicyCallbackData;
        public IntPtr pSIPClientData;
        public uint dwUIChoice;
        public uint fdwRevocationChecks;
        public uint dwUnionChoice;
        public IntPtr pFile;
        public uint dwStateAction;
        public IntPtr hWVTStateData;
        public string pwszURLReference;
        public uint dwProvFlags;
        public uint dwUIContext;
        public IntPtr pSignatureSettings;
    }

    [DllImport("wintrust.dll", ExactSpelling = true, SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern int WinVerifyTrust(IntPtr hwnd, ref Guid pgActionID, ref WINTRUST_DATA pWVTData);

    public static int VerifyFile(string filePath) {
        var fileInfo = new WINTRUST_FILE_INFO {
            cbStruct = (uint)Marshal.SizeOf<WINTRUST_FILE_INFO>(),
            pcwszFilePath = filePath,
            hFile = IntPtr.Zero,
            pgKnownSubject = IntPtr.Zero
        };
        IntPtr pFile = Marshal.AllocHGlobal(Marshal.SizeOf<WINTRUST_FILE_INFO>());
        try {
            Marshal.StructureToPtr(fileInfo, pFile, false);
            var data = new WINTRUST_DATA {
                cbStruct = (uint)Marshal.SizeOf<WINTRUST_DATA>(),
                dwUIChoice = WTD_UI_NONE,
                fdwRevocationChecks = WTD_REVOKE_NONE,
                dwUnionChoice = WTD_CHOICE_FILE,
                pFile = pFile,
                dwStateAction = WTD_STATEACTION_VERIFY,
                hWVTStateData = IntPtr.Zero,
                dwProvFlags = 0,
                dwUIContext = 0
            };
            Guid action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
            int result = WinVerifyTrust(IntPtr.Zero, ref action, ref data);
            data.dwStateAction = WTD_STATEACTION_CLOSE;
            WinVerifyTrust(IntPtr.Zero, ref action, ref data);
            return result;
        } finally {
            Marshal.DestroyStructure<WINTRUST_FILE_INFO>(pFile);
            Marshal.FreeHGlobal(pFile);
        }
    }
}
"@
}

$expectedCert = $null
if (!$Unsigned -and $CertPath) {
    $expectedCert = [System.Security.Cryptography.X509Certificates.X509Certificate2]::new((Resolve-Path $CertPath).Path)
    if ($expectedCert.Thumbprint -cne $env:PIN) {
        throw "Certificate file thumbprint mismatch: $($expectedCert.Thumbprint) != $($env:PIN)"
    }
}

function Test-IsolatedChain([System.Security.Cryptography.X509Certificates.X509Certificate2]$SignerCert) {
    # Validate the self-signed test certificate inside an in-memory CustomRootTrust chain
    # without modifying CurrentUser\Root or LocalMachine\Root trust stores.
    $rootCert = if ($expectedCert) { $expectedCert } else { $SignerCert }
    if ($SignerCert.Subject -cne $SignerCert.Issuer) {
        throw "Expected self-signed test certificate, got Subject='$($SignerCert.Subject)' Issuer='$($SignerCert.Issuer)'"
    }
    if ($expectedCert -and [Convert]::ToBase64String($SignerCert.RawData) -cne [Convert]::ToBase64String($expectedCert.RawData)) {
        throw "Signer certificate bytes differ from expected SignPath X.509 certificate"
    }
    $chain = [System.Security.Cryptography.X509Certificates.X509Chain]::new()
    try {
        $chain.ChainPolicy.TrustMode = [System.Security.Cryptography.X509Certificates.X509ChainTrustMode]::CustomRootTrust
        [void]$chain.ChainPolicy.CustomTrustStore.Add($rootCert)
        [void]$chain.ChainPolicy.ApplicationPolicy.Add([System.Security.Cryptography.Oid]::new('1.3.6.1.5.5.7.3.3'))
        $chain.ChainPolicy.RevocationMode = [System.Security.Cryptography.X509Certificates.X509RevocationMode]::NoCheck
        if (-not $chain.Build($SignerCert)) {
            $statuses = ($chain.ChainStatus | ForEach-Object { "$($_.Status): $($_.StatusInformation)" }) -join '; '
            throw "Isolated CustomRootTrust chain validation failed: $statuses"
        }
    } finally {
        $chain.Dispose()
    }
}

$llvmReadobjCmd = Get-Command llvm-readobj -ErrorAction SilentlyContinue
if (-not $llvmReadobjCmd) {
    $found = @(
        'C:\Program Files\LLVM\bin\llvm-readobj.exe'
    ) | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $found -and (Test-Path 'C:\Program Files\Microsoft Visual Studio')) {
        $found = Get-ChildItem 'C:\Program Files\Microsoft Visual Studio' -Filter llvm-readobj.exe -Recurse -ErrorAction SilentlyContinue |
            Select-Object -First 1 -ExpandProperty FullName
    }
    if ($found) { $llvmReadobjCmd = Get-Command $found }
}
if (-not $llvmReadobjCmd) { throw 'llvm-readobj not found in PATH or standard Visual Studio/LLVM locations' }
$llvmReadobj = $llvmReadobjCmd.Source

function Test-OwnedFile([string]$Path, [string]$Label = $Path) {
    $file = Get-Item -LiteralPath $Path
    if ($file.Extension -in '.exe', '.dll') {
        $v = $file.VersionInfo
        if ($v.ProductName -cne 'ascii-chat' -or $v.ProductVersion -cne $version -or $v.OriginalFilename -cne $file.Name) {
            throw "Wrong product metadata on $Path (ProductName=$($v.ProductName), ProductVersion=$($v.ProductVersion), OriginalFilename=$($v.OriginalFilename))"
        }
        $machine = if ($Arch -eq 'arm64') { 'IMAGE_FILE_MACHINE_ARM64 ' } else { 'IMAGE_FILE_MACHINE_AMD64 ' }
        if (!(& $llvmReadobj --file-headers $Path | Select-String -SimpleMatch $machine)) {
            throw "Wrong architecture on $Path"
        }
    }
    $sig = Get-AuthenticodeSignature -LiteralPath $Path
    if ($Unsigned) {
        if ($sig.Status -ne 'NotSigned') { throw "Unexpected existing signature on $Path" }
        return
    }
    if (!$sig.SignerCertificate -or $sig.SignerCertificate.Thumbprint -cne $env:PIN) {
        throw "Unexpected or missing signer on $Path ($($sig.Status), thumbprint=$($sig.SignerCertificate.Thumbprint))"
    }
    $wvt = [AsciiChatWinTrust]::VerifyFile($file.FullName)
    $wvtHex = ('0x{0:X8}' -f ($wvt -band 0xFFFFFFFF))
    if ($env:POLICY -eq 'release-signing') {
        if ($sig.Status -ne 'Valid' -or $wvt -ne 0 -or !$sig.TimeStamperCertificate) {
            throw "Invalid production signature, timestamp or trust chain on $Path (status=$($sig.Status), wvt=$wvtHex)"
        }
    } elseif ($env:POLICY -eq 'test-signing') {
        # 0x00000000 (S_OK) or 0x800B0109 (CERT_E_UNTRUSTEDROOT): WinVerifyTrust verified the
        # Authenticode digest and signature cryptographically; only the self-signed root is untrusted.
        $untrustedRoot = [BitConverter]::ToInt32([BitConverter]::GetBytes([uint32]0x800B0109), 0)
        if ($wvt -ne 0 -and $wvt -ne $untrustedRoot) {
            throw "Cryptographic Authenticode verification failed on $Path (status=$($sig.Status), wvt=$wvtHex, msg=$($sig.StatusMessage))"
        }
        if ($sig.Status -notin 'Valid', 'UnknownError') {
            throw "Unexpected Authenticode status on $Path ($($sig.Status): $($sig.StatusMessage))"
        }
        Test-IsolatedChain $sig.SignerCertificate
    } else {
        throw "Unsupported SIGNPATH_POLICY '$($env:POLICY)'"
    }
    $tsStatus = if ($sig.TimeStamperCertificate) { "timestamped($($sig.TimeStamperCertificate.Subject))" } else { 'no-timestamp' }
    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash.ToLowerInvariant()
    Write-Host "VERIFIED arch=$Arch file=$Label status=$($sig.Status) wvt=$wvtHex signer=`"$($sig.SignerCertificate.Subject)`" thumbprint=$($sig.SignerCertificate.Thumbprint) timestamp=`"$tsStatus`" sha256=$hash"
}

if (!$Unsigned) {
    Test-OwnedFile dist/install.ps1 'install.ps1'
    Test-OwnedFile dist/ascii-chat-install.ps1 'ascii-chat-install.ps1'
    Test-OwnedFile dist/libasciichat-install.ps1 'libasciichat-install.ps1'
    python scripts/signpath/script.py web/www/install.ps1 dist/install.ps1
    python scripts/signpath/script.py deploy/package-managers/chocolatey/ascii-chat-install.ps1.tmpl dist/ascii-chat-install.ps1
    python scripts/signpath/script.py deploy/package-managers/chocolatey/libasciichat-install.ps1.tmpl dist/libasciichat-install.ps1
}
Test-OwnedFile $exe "ascii-chat-$base.zip/bin/ascii-chat.exe"
Test-OwnedFile $dll "libasciichat-$base.zip/bin/asciichat.dll"

if (!$Unsigned -and $env:POLICY -eq 'test-signing') {
    # Negative cryptographic self-test: flipping 1 byte in the DOS stub (offset 0x40, covered by
    # Authenticode PE hashing without corrupting PE headers) must fail with TRUST_E_BAD_DIGEST.
    $tampered = Join-Path $work 'tampered-ascii-chat.exe'
    $bytes = [IO.File]::ReadAllBytes($exe)
    $bytes[0x40] = $bytes[0x40] -bxor 0xFF
    [IO.File]::WriteAllBytes($tampered, $bytes)
    $badSig = Get-AuthenticodeSignature -LiteralPath $tampered
    $badWvt = [AsciiChatWinTrust]::VerifyFile($tampered)
    $badDigest = [BitConverter]::ToInt32([BitConverter]::GetBytes([uint32]0x80096010), 0)
    if ($badSig.Status -ne 'HashMismatch' -or $badWvt -ne $badDigest) {
        throw "Tamper negative self-test did not detect modification (status=$($badSig.Status), wvt=('0x{0:X8}' -f ($badWvt -band 0xFFFFFFFF)))"
    }
    Write-Host "TAMPER_CHECK arch=$Arch status=$($badSig.Status) wvt=0x80096010 (cryptographic digest enforcement verified)"
}

if ($Arch -eq 'amd64') {
    $msi = (Resolve-Path $msi).Path
    Test-OwnedFile "$runtime/doc/completions/ascii-chat.ps1" "ascii-chat-$base.zip/doc/completions/ascii-chat.ps1"
    Test-OwnedFile $msi "ascii-chat-$base.msi"
    $installer = New-Object -ComObject WindowsInstaller.Installer
    $db = $installer.OpenDatabase((Resolve-Path $msi).Path, 0)
    $query = $db.OpenView("SELECT Value FROM Property WHERE Property='ProductVersion'")
    $query.Execute()
    if ($query.Fetch().StringData(1) -ne $version) { throw 'Wrong MSI version' }
    $query.Close()
    $query = $db.OpenView("SELECT Value FROM Property WHERE Property='ProductName'")
    $query.Execute()
    if ($query.Fetch().StringData(1) -cne 'ascii-chat') { throw 'Wrong MSI product' }
    $query.Close()
    $db = $null
    $installer = $null
    [GC]::Collect()
    [GC]::WaitForPendingFinalizers()
    $image = [IO.Path]::GetFullPath((Join-Path $work 'image'))
    function Invoke-Installer([string]$Arguments) {
        $process = Start-Process msiexec.exe -ArgumentList "$Arguments /qn /norestart" -Wait -PassThru
        if ($process.ExitCode -ne 0) { throw "MSI operation failed ($($process.ExitCode))" }
    }
    Invoke-Installer ('/a "{0}" TARGETDIR="{1}"' -f $msi, $image)
    $inner = @(Get-ChildItem $image -File -Recurse | Where-Object Extension -In '.exe','.dll','.ps1')
    if ($inner.Count -ne 2) { throw "Unexpected MSI inventory ($($inner.Count) files: $($inner.FullName -join ', '))" }
    foreach ($relative in 'bin/ascii-chat.exe','doc/completions/ascii-chat.ps1') {
        $match = @($inner | Where-Object { $_.FullName.Replace('\','/').EndsWith("/$relative") })
        if ($match.Count -ne 1) { throw "Missing or duplicate $relative in MSI" }
        Test-OwnedFile $match[0].FullName "ascii-chat-$base.msi/$relative"
        if ($Unsigned -and (Get-FileHash $match[0]).Hash -ne (Get-FileHash "$runtime/$relative").Hash) {
            throw "MSI payload differs from runtime archive: $relative"
        }
    }
    if (!$Unsigned -and $env:RUNNER_ENVIRONMENT -eq 'github-hosted') {
        Invoke-Installer ('/i "{0}"' -f $msi)
        try {
            $installed = "$env:ProgramFiles/ascii-chat/bin/ascii-chat.exe"
            Test-OwnedFile $installed "installed/ascii-chat.exe"
            & $installed --version
        } finally { Invoke-Installer ('/x "{0}"' -f $msi) }
        if (Test-Path $installed) { throw 'Uninstall left the executable behind' }
    }
}
cmake "-DEXECUTABLE=$exe" "-DEXPECTED_VERSION=$Tag" -P cmake/scripts/VerifyReleaseVersion.cmake
& $exe --help | Out-Null
$audit = $llvmReadobj.Replace('\','/')
bash cmake/utils/check_static_linking.sh ($exe.Replace('\','/')) windows $audit
bash cmake/utils/check_static_linking.sh ($dll.Replace('\','/')) windows $audit
if (!(Test-Path "$sdk/lib/libasciichat.a")) { throw "Missing static library lib/libasciichat.a in SDK ZIP" }
if (!(Test-Path "$sdk/lib/asciichat.lib")) { throw "Missing import library lib/asciichat.lib in SDK ZIP" }
@"
__declspec(dllimport) int get_ip_version(const char *);
int main(void) { return get_ip_version("127.0.0.1") != 4; }
"@ | Set-Content "$work/consumer.c"
if (Get-Command clang -ErrorAction SilentlyContinue) {
    clang "$work/consumer.c" "$sdk/lib/asciichat.lib" -o "$sdk/bin/consumer.exe"
} else {
    cl.exe /nologo "$work/consumer.c" "/Fo$work/consumer.obj" "/Fe$sdk/bin/consumer.exe" /link "$sdk/lib/asciichat.lib"
}
& "$sdk/bin/consumer.exe"
Write-Host "SDK_CONSUMER arch=$Arch exit=$LASTEXITCODE"
