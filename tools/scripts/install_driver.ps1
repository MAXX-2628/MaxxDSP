<#
.SYNOPSIS
    Stage and install the MaxxDSP driver package with PnPUtil.
.DESCRIPTION
    Safe to run again: pnputil keeps one package per INF version, so a second run leaves one driver.
    Exit code: 0 = installed, 3010 = installed (reboot recommended), 1 = failed (one-line reason on stdout).
#>

param(
    [string]$InfPath = "$PSScriptRoot\..\..\src\driver\maxxdsp_vad\maxxdsp_vad.inf",
    [string]$LogFile = ""   # when set, the one-line failure reason is also written here (the installer shows it)
)

function Fail([string]$reason) {
    Write-Host "Driver install failed: $reason"
    if ($LogFile) { Set-Content -LiteralPath $LogFile -Value $reason -Encoding UTF8 }
    exit 1
}

if (-not (Test-Path -LiteralPath $InfPath)) { Fail "Driver INF not found: $InfPath" }

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { Fail "administrator rights are required" }

$out = & pnputil.exe /add-driver "$InfPath" /install 2>&1 | ForEach-Object { "$_" }
$code = $LASTEXITCODE
$out | ForEach-Object { Write-Host "    $_" }

if ($code -eq 0 -or $code -eq 3010) {
    Write-Host "[OK] MaxxDSP driver installed."
    exit $code
}
$reason = ($out | Where-Object { $_.Trim() } | Select-Object -Last 1)
Fail ("pnputil exit code $code" + $(if ($reason) { ": $($reason.Trim())" } else { "" }))
