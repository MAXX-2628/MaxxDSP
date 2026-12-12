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

if ($failed) { Write-Host "Driver removal failed"; exit 1 }
if (-not $oemNames) { Write-Host "[INFO] No MaxxDSP driver package is installed." } else { Write-Host "[OK] MaxxDSP driver removed." }
exit 0
