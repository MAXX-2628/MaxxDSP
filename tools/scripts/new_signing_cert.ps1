<#
.SYNOPSIS
    Create MaxxDSP's own driver-signing certificate (self-signed). Run once, on the build PC.
.DESCRIPTION
    Writes the PRIVATE key to a password-protected .pfx outside the repository (default: %USERPROFILE%\.maxxdsp\) and the
    PUBLIC certificate to maxxdsp_signing.cer next to it. Keep the .pfx and its password safe and never commit them:
    whoever holds them can sign drivers that every PC that trusts this certificate will accept.
    Windows only loads a driver signed this way when test-signing is on (see install_driver.ps1).
    Prints "CERT OK: <pfx>" (exit 0) or "CERT FAIL: <why>" (exit 1).
#>

param(
    [string]$OutDir = (Join-Path $env:USERPROFILE '.maxxdsp'),
    [securestring]$Password = (Read-Host -AsSecureString 'Password for the new signing key (.pfx)')
)

$pfx = Join-Path $OutDir 'maxxdsp_signing.pfx'
$cer = Join-Path $OutDir 'maxxdsp_signing.cer'
if (Test-Path -LiteralPath $pfx) { Write-Host "CERT FAIL: $pfx already exists (delete it only if you accept that old signatures stop matching)"; exit 1 }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$c = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=MaxxDSP Driver Signing' -KeyAlgorithm RSA -KeyLength 3072 `
    -HashAlgorithm SHA256 -KeyExportPolicy Exportable -NotAfter (Get-Date).AddYears(10) -CertStoreLocation Cert:\CurrentUser\My
try {
    Export-PfxCertificate -Cert $c -FilePath $pfx -Password $Password | Out-Null
    Export-Certificate -Cert $c -FilePath $cer | Out-Null
} finally {
    Remove-Item -LiteralPath "Cert:\CurrentUser\My\$($c.Thumbprint)" -Force   # the key lives only in the .pfx now
}
Write-Host "CERT OK: $pfx (public certificate: $cer, thumbprint $($c.Thumbprint))"
exit 0
