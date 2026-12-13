<#
.SYNOPSIS
    Remove the MaxxDSP virtual audio device and its driver package.
.DESCRIPTION
    Exit code 0 also when nothing is installed. Exit code 1 only when removal was attempted and failed.
    The caller restores the Windows default device first (maxxdsp_aux_router.exe --restore-default).
#>

param(
    [string]$InfName = "maxxdsp_vad.inf",
    [string]$DevInst = "$PSScriptRoot\maxxdsp_devinst.exe"
)

# The installer starts the 32-bit PowerShell, which cannot see bcdedit: run again as 64-bit.
if ([Environment]::Is64BitOperatingSystem -and -not [Environment]::Is64BitProcess) {
    $relaunch = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $PSCommandPath)
    foreach ($k in $PSBoundParameters.Keys) { $relaunch += "-$k"; $relaunch += [string]$PSBoundParameters[$k] }
    & "$env:windir\sysnative\WindowsPowerShell\v1.0\powershell.exe" @relaunch
    exit $LASTEXITCODE
}

$HardwareId = 'ROOT\MaxxDSPAudio'
$failed = $false

# 1. The device first: a driver package cannot be cleanly deleted while a device uses it.
if (Test-Path -LiteralPath $DevInst) {
    $out = & $DevInst remove $HardwareId 2>&1 | ForEach-Object { "$_" }
    $out | ForEach-Object { Write-Host "    $_" }
    if ($LASTEXITCODE -ne 0) { $failed = $true }
}

# 2. Then every staged copy of the package.
$drivers = & pnputil.exe /enum-drivers 2>&1 | ForEach-Object { "$_" }
$oemNames = @()
for ($i = 1; $i -lt $drivers.Count; ++$i) {
    if ($drivers[$i] -match [regex]::Escape($InfName)) {
        # The line before "Original Name" is "Published Name: oemNN.inf"
        for ($j = $i - 1; $j -ge [Math]::Max(0, $i - 3); --$j) {
            if ($drivers[$j] -match "(oem\d+\.inf)") { $oemNames += $matches[1]; break }
        }
    }
}

foreach ($oem in ($oemNames | Select-Object -Unique)) {
    Write-Host "Removing $oem ..."
    & pnputil.exe /delete-driver $oem /uninstall /force 2>&1 | ForEach-Object { Write-Host "    $_" }
    if ($LASTEXITCODE -ne 0 -and $LASTEXITCODE -ne 3010) { $failed = $true }
}

# 3. Undo what the install changed: our certificate, and test-signing if (and only if) the installer turned it on.
$cerFile = Join-Path $PSScriptRoot 'maxxdsp_signing.cer'
if (Test-Path -LiteralPath $cerFile) {
    $thumb = (New-Object Security.Cryptography.X509Certificates.X509Certificate2 -ArgumentList $cerFile).Thumbprint
    foreach ($store in 'Root', 'TrustedPublisher') { Remove-Item -LiteralPath "Cert:\LocalMachine\$store\$thumb" -ErrorAction SilentlyContinue }
}
$marker = "$env:ProgramData\MaxxDSP\testsigning_set_by_installer.txt"
if (Test-Path -LiteralPath $marker) {
    & bcdedit.exe /set testsigning off 2>&1 | Out-Null
    if ($LASTEXITCODE -eq 0) { Remove-Item -LiteralPath $marker -ErrorAction SilentlyContinue; Write-Host "[INFO] Test-signing turned off again; it takes effect after a restart." }
}

if ($failed) { Write-Host "Driver removal failed"; exit 1 }
if (-not $oemNames) { Write-Host "[INFO] No MaxxDSP driver package is installed." } else { Write-Host "[OK] MaxxDSP driver removed." }
exit 0
