<#
.SYNOPSIS
    Deploy and register the MaxxDSP driver package using PnPUtil.
.DESCRIPTION
    Uses Microsoft Windows pnputil.exe to safely stage, install, and activate the driver package.
#>

param(
    [string]$InfPath = "$PSScriptRoot\..\..\src\driver\maxxdsp_vad.inf"
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $InfPath)) {
    throw "Driver INF file not found at: $InfPath"
}

Write-Host "==> Staging and Installing MaxxDSP Driver Package..." -ForegroundColor Cyan
Write-Host "    INF Path: $InfPath"

$result = pnputil.exe /add-driver "$InfPath" /install 2>&1
$result | ForEach-Object { Write-Host "    $_" }

if ($LASTEXITCODE -eq 0 -or $LASTEXITCODE -eq 3010) {
    Write-Host "[OK] Driver package staged successfully." -ForegroundColor Green
    if ($LASTEXITCODE -eq 3010) {
        Write-Host "     (Reboot recommended to complete activation)" -ForegroundColor Yellow
    }
} else {
    Write-Host "[NOTE] PnPUtil exit code $LASTEXITCODE. Run as Administrator on an isolated test machine." -ForegroundColor Yellow
}
