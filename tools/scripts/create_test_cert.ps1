<#
.SYNOPSIS
    Generate and install a development test certificate for MaxxDSP driver package signing.
.DESCRIPTION
    Creates a local self-signed code-signing certificate and imports it into
    the LocalMachine Root and TrustedPublisher stores for driver development.
    SAFETY NOTE: Run only in an isolated development/test environment.
#>

param(
    [string]$CertSubject = "CN=MaxxDSP Development Test Certificate",
    [string]$CertPath = "$PSScriptRoot\..\..\Env\packages\MaxxDSP_TestCert.cer"
)

$ErrorActionPreference = "Stop"

Write-Host "==> Generating MaxxDSP Test Code-Signing Certificate..." -ForegroundColor Cyan

# Check if certificate already exists
$existing = Get-ChildItem -Path Cert:\LocalMachine\My | Where-Object { $_.Subject -eq $CertSubject }
if ($existing) {
    Write-Host "[OK] Existing certificate found: $($existing.Thumbprint)" -ForegroundColor Green
    $cert = $existing
} else {
    $cert = New-SelfSignedCertificate `
        -Type CodeSigningCert `
        -Subject $CertSubject `
        -CertStoreLocation "Cert:\LocalMachine\My" `
        -NotAfter (Get-Date).AddYears(5) `
        -KeyExportPolicy Exportable `
        -KeySpec Signature `
        -HashAlgorithm SHA256

    Write-Host "[OK] Created new certificate: $($cert.Thumbprint)" -ForegroundColor Green
}

# Export public certificate file
$certBytes = $cert.Export([System.Security.Cryptography.X509Certificates.X509ContentType]::Cert)
[System.IO.File]::WriteAllBytes($CertPath, $certBytes)
Write-Host "[OK] Exported public certificate to: $CertPath" -ForegroundColor Green

# Add to TrustedPublisher & Root stores
Write-Host "==> Installing into LocalMachine TrustedPublisher and Root..." -ForegroundColor Cyan
$rootStore = New-Object System.Security.Cryptography.X509Certificates.X509Store "Root", "LocalMachine"
$rootStore.Open("ReadWrite")
$rootStore.Add($cert)
$rootStore.Close()

$pubStore = New-Object System.Security.Cryptography.X509Certificates.X509Store "TrustedPublisher", "LocalMachine"
$pubStore.Open("ReadWrite")
$pubStore.Add($cert)
$pubStore.Close()

Write-Host "[SUCCESS] Test certificate installed and ready for driver signing." -ForegroundColor Green
