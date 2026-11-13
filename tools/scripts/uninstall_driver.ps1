<#
.SYNOPSIS
    Cleanly remove and unstage the MaxxDSP driver package using PnPUtil.
#>

param(
    [string]$InfName = "maxxdsp_vad.inf"
)

Write-Host "==> Searching for installed MaxxDSP driver packages..." -ForegroundColor Cyan

$drivers = pnputil.exe /enum-drivers 2>&1
$oemName = ""

for ($i = 0; $i -lt $drivers.Count; ++$i) {
    if ($drivers[$i] -match "maxxdsp_vad\.inf") {
        # Previous line usually contains Published Name: oemXX.inf
        if ($i -gt 0 -and $drivers[$i - 1] -match "oem\d+\.inf") {
            $oemName = $matches[0]
            break;
        }
    }
}

if ($oemName) {
    Write-Host "Found published package: $oemName. Deleting..." -ForegroundColor Cyan
    pnputil.exe /delete-driver "$oemName" /uninstall /force 2>&1 | ForEach-Object { Write-Host "    $_" }
    Write-Host "[OK] Driver package uninstalled." -ForegroundColor Green
} else {
    Write-Host "[INFO] No active MaxxDSP driver package found to delete." -ForegroundColor DarkGray
}
