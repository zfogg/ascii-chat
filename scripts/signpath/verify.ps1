param(
    [Parameter(Mandatory)][string]$Tag,
    [Parameter(Mandatory)][ValidateSet('amd64', 'arm64')][string]$Arch,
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

function Test-OwnedFile([string]$Path) {
    $file = Get-Item -LiteralPath $Path
    if ($file.Extension -in '.exe', '.dll') {
        $v = $file.VersionInfo
        if ($v.ProductName -cne 'ascii-chat' -or $v.ProductVersion -cne $version -or $v.OriginalFilename -cne $file.Name) {
            throw "Wrong product metadata on $Path"
        }
        $machine = if ($Arch -eq 'arm64') { 'IMAGE_FILE_MACHINE_ARM64 ' } else { 'IMAGE_FILE_MACHINE_AMD64 ' }
        if (!(llvm-readobj --file-headers $Path | Select-String -SimpleMatch $machine)) {
            throw "Wrong architecture on $Path"
        }
    }
    $sig = Get-AuthenticodeSignature -LiteralPath $Path
    if ($Unsigned) {
        if ($sig.Status -ne 'NotSigned') { throw "Unexpected existing signature on $Path" }
        return
    }
    if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Thumbprint -cne $env:PIN -or
        ($env:POLICY -eq 'release-signing' -and !$sig.TimeStamperCertificate)) {
        throw "Invalid signature, timestamp or signer on $Path ($($sig.Status))"
    }
    Write-Host "$Arch $Path $($sig.Status) $($sig.SignerCertificate.Thumbprint) $((Get-FileHash $Path).Hash)"
}

if (!$Unsigned) {
    if ($env:POLICY -eq 'test-signing') {
        if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted') { throw 'Disposable runner required' }
        $cert = (Get-AuthenticodeSignature $exe).SignerCertificate
        if (!$cert -or $cert.Thumbprint -cne $env:PIN -or $cert.Subject -ne $cert.Issuer) { throw 'Wrong test certificate' }
        $store = [Security.Cryptography.X509Certificates.X509Store]::new('Root','CurrentUser')
        $store.Open('ReadWrite')
        try { $store.Add($cert) } finally { $store.Close() }
    }
    Test-OwnedFile dist/install.ps1
    Test-OwnedFile dist/ascii-chat-install.ps1
    Test-OwnedFile dist/libasciichat-install.ps1
}
Test-OwnedFile $exe
Test-OwnedFile $dll
if ($Arch -eq 'amd64') {
    $msi = (Resolve-Path $msi).Path
    Test-OwnedFile "$runtime/doc/completions/ascii-chat.ps1"
    Test-OwnedFile $msi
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
    if ($inner.Count -ne 2) { throw 'Unexpected MSI inventory' }
    foreach ($relative in 'bin/ascii-chat.exe','doc/completions/ascii-chat.ps1') {
        $match = @($inner | Where-Object { $_.FullName.Replace('\','/').EndsWith("/$relative") })
        if ($match.Count -ne 1) { throw "Missing or duplicate $relative in MSI" }
        Test-OwnedFile $match[0].FullName
        if ($Unsigned -and (Get-FileHash $match[0]).Hash -ne (Get-FileHash "$runtime/$relative").Hash) {
            throw "MSI payload differs from runtime archive: $relative"
        }
    }
    if (!$Unsigned) {
        Invoke-Installer ('/i "{0}"' -f $msi)
        try {
            $installed = "$env:ProgramFiles/ascii-chat/bin/ascii-chat.exe"
            Test-OwnedFile $installed
            & $installed --version
        } finally { Invoke-Installer ('/x "{0}"' -f $msi) }
        if (Test-Path $installed) { throw 'Uninstall left the executable behind' }
    }
}
cmake "-DEXECUTABLE=$exe" "-DEXPECTED_VERSION=$Tag" -P cmake/scripts/VerifyReleaseVersion.cmake
& $exe --help | Out-Null
$audit = (Get-Command llvm-readobj).Source.Replace('\','/')
bash cmake/utils/check_static_linking.sh ($exe.Replace('\','/')) windows $audit
bash cmake/utils/check_static_linking.sh ($dll.Replace('\','/')) windows $audit
@"
__declspec(dllimport) int get_ip_version(const char *);
int main(void) { return get_ip_version("127.0.0.1") != 4; }
"@ | Set-Content "$work/consumer.c"
clang "$work/consumer.c" "$sdk/lib/asciichat.lib" -o "$sdk/bin/consumer.exe"
& "$sdk/bin/consumer.exe"
