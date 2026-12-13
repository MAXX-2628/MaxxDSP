<#
.SYNOPSIS
    Soak test for the MaxxDSP virtual audio device. Run elevated ON THE TEST MACHINE after vm_driver_test.ps1 passes.
.DESCRIPTION
    Loops until -Hours have passed: every cycle streams silence into the driver at the next rate/format
    (44.1 / 48 / 96 kHz x 16-bit / 24-bit / 32-bit float, exclusive mode so the driver really runs at that rate)
    and plays a tone through the shared-mode path; every -DisableEvery cycles the device is disabled and enabled.
    Records the driver's kernel pool usage (poolmon) at start and end, and fails on any bugcheck or unexpected
    restart during the run. Prints "SOAK OK: <cycles> cycles ..." (exit 0) or "SOAK FAIL: <what>" (exit 1).
    Progress goes to -Log; start it detached (Win32_Process.Create) so an SSH logout does not stop it.
#>

param(
    [double]$Hours = 12,
    [string]$SelfTest = "$PSScriptRoot\maxxdsp_driver_selftest.exe",
    [int]$DisableEvery = 5,
    [int]$PauseSeconds = 10,
    [string]$Log = "$PSScriptRoot\soak.log"
)

$ProgressPreference = 'SilentlyContinue'
$Name  = 'MaxxDSP Audio Device'
$HwId  = 'ROOT\MaxxDSPAudio'
$Start = Get-Date
$End   = $Start.AddHours($Hours)
# Pool tags of the driver as poolmon prints them (the four-character constants in Inc/common.h and definitions.h).
$PoolTags = 'MNWR', 'MNTR', 'SyAu', 'MSAS'
$PoolMon  = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\Tools" -Recurse -Filter poolmon.exe -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -like '*\x64\*' } | Select-Object -First 1 -ExpandProperty FullName

function Say([string]$m) { $line = "{0:yyyy-MM-dd HH:mm:ss} {1}" -f (Get-Date), $m; Add-Content -LiteralPath $Log -Value $line; Write-Host $line }
function Fail([string]$m) { Say "SOAK FAIL: $m"; Write-Host "SOAK FAIL: $m"; exit 1 }
function Endpoints { @(Get-PnpDevice -Class AudioEndpoint -Status OK -ErrorAction SilentlyContinue | Where-Object { $_.FriendlyName -like "*$Name*" }) }
function RootDevice { @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object {
    $_.InstanceId -like 'ROOT\*' -and (Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_HardwareIds -ErrorAction SilentlyContinue).Data -contains $HwId }) }
function WaitFor([scriptblock]$cond, [int]$seconds = 30) {
    for ($i = 0; $i -lt $seconds; ++$i) { if (& $cond) { return $true }; Start-Sleep 1 }
    return [bool](& $cond)
}
function PoolBytes {
    if (-not $PoolMon) { return -1 }
    # poolmon -n APPENDS to an existing file, so the file must be gone before every snapshot (a failed delete once
    # made every reading add up all earlier ones). Keep it next to the script: $env:TEMP can be unusable when detached.
    $tmp = Join-Path $PSScriptRoot 'maxxdsp_pool.txt'
    if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp -Force -ErrorAction Stop }
    & $PoolMon -n $tmp -b | Out-Null
    $sum = 0L
    foreach ($l in (Get-Content $tmp -ErrorAction SilentlyContinue)) {
        if ($l -match '^\s*(\S{4})\s+(Nonp|Paged)\s+\d+\s+\d+\s+\d+\s+(\d+)') { if ($PoolTags -contains $Matches[1]) { $sum += [int64]$Matches[3] } }
    }
    return $sum
}

if (-not (Test-Path -LiteralPath $SelfTest)) { Fail "selftest not found: $SelfTest" }
if (@(Endpoints).Count -ne 1) { Fail "expected exactly one '$Name' endpoint to start; found $(@(Endpoints).Count)" }

$combos = foreach ($f in '16', '24', 'float') { foreach ($r in 44100, 48000, 96000) { , @($r, $f) } }
$poolStart = PoolBytes
Say "soak start: $Hours h, pool bytes at start: $poolStart (tags $($PoolTags -join ','))"

$cycles = 0; $toggles = 0; $streams = 0
while ((Get-Date) -lt $End) {
    $rate, $fmt = $combos[$cycles % $combos.Count]
    $out = (& $SelfTest --exclusive $rate --format $fmt --seconds 2) -join ' '
    if ($LASTEXITCODE -ne 0) { Fail "cycle $($cycles + 1): stream at $rate Hz $fmt failed: $out" }
    $streams++
    $out = (& $SelfTest) -join ' '
    if ($LASTEXITCODE -ne 0) { Fail "cycle $($cycles + 1): tone check failed: $out" }

    if ((($cycles + 1) % $DisableEvery) -eq 0) {
        $dev = @(RootDevice)
        if ($dev.Count -ne 1) { Fail "cycle $($cycles + 1): expected one device, found $($dev.Count)" }
        Disable-PnpDevice -InstanceId $dev[0].InstanceId -Confirm:$false -ErrorAction Stop
        if (-not (WaitFor { @(Endpoints).Count -eq 0 })) { Fail "cycle $($cycles + 1): endpoint did not go away after disable" }
        Enable-PnpDevice -InstanceId $dev[0].InstanceId -Confirm:$false -ErrorAction Stop
        if (-not (WaitFor { @(Endpoints).Count -eq 1 })) { Fail "cycle $($cycles + 1): endpoint did not come back after enable" }
        $toggles++
    }
    $cycles++
    if (($cycles % 50) -eq 0) { Say "cycle ${cycles}: $toggles disable/enable, $streams streams, pool bytes $(PoolBytes)" }
    Start-Sleep $PauseSeconds
}

# A bugcheck or surprise restart during the run is a failure even if the script survived (it would have been restarted).
$bad = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; StartTime = $Start; Id = 41, 1001 } -ErrorAction SilentlyContinue)
if ($bad.Count -gt 0) { Fail "$($bad.Count) bugcheck / unexpected-restart event(s) in the System log since the soak started" }

$poolEnd = PoolBytes
Say "soak end: pool bytes at end: $poolEnd"
# A driver that frees what it allocates ends near where it started; allow 64 KB of slack for in-flight objects.
if ($poolStart -ge 0 -and ($poolEnd - $poolStart) -gt 65536) { Fail "driver pool grew from $poolStart to $poolEnd bytes (leak?)" }
$msg = "SOAK OK: $cycles cycles ($toggles device disable/enable, $streams rate/format streams, pool bytes $poolStart -> $poolEnd)"
Say $msg
Write-Host $msg
exit 0
