<#
.SYNOPSIS
    Build the submission cab for Microsoft's attestation signing (Partner Center, Windows hardware dashboard).
.DESCRIPTION
    Packs maxxdsp_vad.sys and maxxdsp_vad.inf (nothing else; Microsoft makes the catalog) into
    dist\driver-submission\maxxdsp_vad.cab with makecab, then lists the cab to prove it holds exactly those two files.
    The cab still has to be signed with the owner's EV certificate before upload, see docs\driver-release.md.
    Prints "PACKAGE OK: <cab>" (exit 0) or "PACKAGE FAIL: <why>" (exit 1).
#>

param(
    [string]$Package = "$PSScriptRoot\..\..\src\driver\maxxdsp_vad\x64\Release\package",
    [string]$OutDir  = "$PSScriptRoot\..\..\dist\driver-submission"
)

function Fail([string]$why) { Write-Host "PACKAGE FAIL: $why"; exit 1 }

$files = 'maxxdsp_vad.sys', 'maxxdsp_vad.inf'
foreach ($f in $files) { if (-not (Test-Path -LiteralPath (Join-Path $Package $f))) { Fail "$f not found in $Package (build the driver first)" } }
$Package = (Resolve-Path -LiteralPath $Package).Path
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$OutDir = (Resolve-Path -LiteralPath $OutDir).Path
$cab = Join-Path $OutDir 'maxxdsp_vad.cab'
Remove-Item -LiteralPath $cab -ErrorAction SilentlyContinue

$ddf = Join-Path $env:TEMP 'maxxdsp_vad.ddf'
@(
    '.OPTION EXPLICIT'
    '.Set CabinetNameTemplate=maxxdsp_vad.cab'
    ".Set DiskDirectoryTemplate=`"$OutDir`""
    '.Set Cabinet=on'
    '.Set Compress=on'
    '.Set MaxDiskSize=0'
    '.Set RptFileName=nul'
    '.Set InfFileName=nul'
    ($files | ForEach-Object { "`"$(Join-Path $Package $_)`" $_" })
) | Set-Content -LiteralPath $ddf -Encoding ASCII
$out = & (Join-Path $env:windir 'System32\makecab.exe') /F $ddf 2>&1 | Out-String
Remove-Item -LiteralPath $ddf -ErrorAction SilentlyContinue
if (-not (Test-Path -LiteralPath $cab)) { Fail "makecab did not produce the cab: $($out.Trim())" }

$listed = @(& (Join-Path $env:windir 'System32\expand.exe') -D $cab 2>&1 | ForEach-Object { "$_".Trim() } | Where-Object { $_ -match ':\s*[^\\/:\s]+\.(sys|inf|cat|\w+)$' -and $_ -notmatch 'files total' } |
    ForEach-Object { ($_ -split ':\s*')[-1] }) | Sort-Object
$expected = $files | Sort-Object
if (($listed -join ',') -ne ($expected -join ',')) { Fail "the cab holds [$($listed -join ', ')], expected [$($expected -join ', ')]" }
Write-Host "PACKAGE OK: $cab"
exit 0
