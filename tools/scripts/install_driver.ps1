<#
.SYNOPSIS
    Install the MaxxDSP virtual audio driver: create the root device and bind the driver package to it.
.DESCRIPTION
    Uses maxxdsp_devinst.exe (SetupAPI) because Windows 10 has no "pnputil /add-device". Safe to run again:
    the tool reuses an existing device, so a second run leaves exactly one MaxxDSP Audio Device.
    Exit code: 0 = installed, 1 = failed (one-line reason on stdout).
#>

param(
    [string]$InfPath = "$PSScriptRoot\maxxdsp_vad.inf",
    [string]$DevInst = "$PSScriptRoot\maxxdsp_devinst.exe",
    [string]$LogFile = "",  # when set, the one-line failure reason is also written here (the installer shows it)
    # MaxxDSP's own signing certificate (public part). When this file exists the package is signed by us, not Microsoft:
    # the certificate is trusted on this PC and Windows test-signing is switched on so the kernel will load it.
    [string]$TrustCert = "$PSScriptRoot\maxxdsp_signing.cer"
)

# The installer starts the 32-bit PowerShell, which cannot see bcdedit or Confirm-SecureBootUEFI: run again as 64-bit.
if ([Environment]::Is64BitOperatingSystem -and -not [Environment]::Is64BitProcess) {
    $relaunch = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $PSCommandPath)
    foreach ($k in $PSBoundParameters.Keys) { $relaunch += "-$k"; $relaunch += [string]$PSBoundParameters[$k] }
    & "$env:windir\sysnative\WindowsPowerShell\v1.0\powershell.exe" @relaunch
    exit $LASTEXITCODE
}

$HardwareId = 'ROOT\MaxxDSPAudio'

function Fail([string]$reason) {
    Write-Host "Driver install failed: $reason"
    if ($LogFile) { Set-Content -LiteralPath $LogFile -Value $reason -Encoding UTF8 }
    exit 1
}

if (-not (Test-Path -LiteralPath $InfPath)) { Fail "Driver INF not found: $InfPath" }
if (-not (Test-Path -LiteralPath $DevInst)) { Fail "Device installer not found: $DevInst" }

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { Fail "administrator rights are required" }

$needReboot = $false
if (Test-Path -LiteralPath $TrustCert) {
    # A self-signed driver only loads with test-signing on, and Windows refuses test-signing while Secure Boot is on.
    $secureBoot = $false
    try { $secureBoot = [bool](Confirm-SecureBootUEFI) } catch { }   # throws on a legacy-BIOS PC: no Secure Boot there
    if ($secureBoot) { Fail "Secure Boot is on, so Windows will not load a driver signed by MaxxDSP. Turn Secure Boot off in the PC firmware, or use a Microsoft-signed build." }
    foreach ($store in 'Root', 'TrustedPublisher') {
        Import-Certificate -FilePath $TrustCert -CertStoreLocation "Cert:\LocalMachine\$store" -ErrorAction Stop | Out-Null
    }
    if (-not ((& bcdedit.exe /enum '{current}' 2>&1 | Out-String) -match 'testsigning\s+Yes')) {
        & bcdedit.exe /set testsigning on 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0) { Fail "could not turn on test-signing (bcdedit exit $LASTEXITCODE)" }
        New-Item -ItemType Directory -Force -Path "$env:ProgramData\MaxxDSP" | Out-Null
        Set-Content -LiteralPath "$env:ProgramData\MaxxDSP\testsigning_set_by_installer.txt" -Value (Get-Date -Format s)
        $needReboot = $true
    }
}

$out = & $DevInst install "$InfPath" $HardwareId 2>&1 | ForEach-Object { "$_" }
$code = $LASTEXITCODE
$out | ForEach-Object { Write-Host "    $_" }

if ($code -eq 0) {
    if ($needReboot) { Write-Host "[OK] MaxxDSP driver installed. Restart Windows to finish: test-signing was turned on."; exit 3010 }
    Write-Host "[OK] MaxxDSP driver installed."
    exit 0
}
$reason = ($out | Where-Object { $_.Trim() } | Select-Object -Last 1)
Fail ($(if ($reason) { $reason.Trim() } else { "installer exit code $code" }))
