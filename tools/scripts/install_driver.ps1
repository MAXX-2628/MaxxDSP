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
    [string]$LogFile = ""   # when set, the one-line failure reason is also written here (the installer shows it)
)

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

$out = & $DevInst install "$InfPath" $HardwareId 2>&1 | ForEach-Object { "$_" }
$code = $LASTEXITCODE
$out | ForEach-Object { Write-Host "    $_" }

if ($code -eq 0) {
    Write-Host "[OK] MaxxDSP driver installed."
    exit 0
}
$reason = ($out | Where-Object { $_.Trim() } | Select-Object -Last 1)
Fail ($(if ($reason) { $reason.Trim() } else { "installer exit code $code" }))
