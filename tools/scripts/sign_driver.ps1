<#
.SYNOPSIS
    Sign the built driver package with MaxxDSP's own certificate and put the public certificate next to it.
.DESCRIPTION
    Signs maxxdsp_vad.sys and maxxdsp_vad.cat (replacing the WDK test signature) with signtool, SHA-256, then copies
    maxxdsp_signing.cer into the package folder; the installer ships that folder, install_driver.ps1 trusts the .cer.
    Prints "SIGN OK: <package>" (exit 0) or "SIGN FAIL: <why>" (exit 1).
#>

param(
    [string]$Package = "$PSScriptRoot\..\..\src\driver\maxxdsp_vad\x64\Release\package",
    [string]$Pfx = (Join-Path $env:USERPROFILE '.maxxdsp\maxxdsp_signing.pfx'),
    [securestring]$Password = (Read-Host -AsSecureString 'Password of the signing key (.pfx)')
)

function Fail([string]$why) { Write-Host "SIGN FAIL: $why"; exit 1 }

foreach ($f in 'maxxdsp_vad.sys', 'maxxdsp_vad.cat') { if (-not (Test-Path -LiteralPath (Join-Path $Package $f))) { Fail "$f not found in $Package (build the driver first)" } }
if (-not (Test-Path -LiteralPath $Pfx)) { Fail "signing key not found: $Pfx (run new_signing_cert.ps1)" }
$signtool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Recurse -Filter signtool.exe -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -like '*\x64\*' } | Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
if (-not $signtool) { Fail 'signtool.exe not found (install the Windows SDK / WDK)' }

$plain = [Net.NetworkCredential]::new('', $Password).Password
foreach ($f in 'maxxdsp_vad.sys', 'maxxdsp_vad.cat') {
    $out = & $signtool sign /fd SHA256 /f $Pfx /p $plain (Join-Path $Package $f) 2>&1 | Out-String
    if ($LASTEXITCODE -ne 0) { Fail "signtool failed on ${f}: $($out.Trim())" }
}
$cert = New-Object Security.Cryptography.X509Certificates.X509Certificate2 -ArgumentList $Pfx, $Password
Export-Certificate -Cert $cert -FilePath (Join-Path $Package 'maxxdsp_signing.cer') | Out-Null
Write-Host "SIGN OK: $Package (certificate $($cert.Thumbprint))"
exit 0
