<#
.SYNOPSIS
    End-to-end test of the MaxxDSP virtual audio driver. Run it elevated ON THE TEST MACHINE (never on a daily PC):
    it installs and removes a kernel driver and changes the Windows default playback device.
.DESCRIPTION
    Prints "VM TEST OK: <n> checks" (exit 0) or "VM TEST FAIL: <what>" (exit 1).
    The test machine must trust the driver's test certificate and run with test-signing on.
.PARAMETER Package
    Folder holding maxxdsp_vad.inf/.sys/.cat and maxxdsp_devinst.exe (the build's "package" output).
#>

param(
    [string]$Package  = "$PSScriptRoot\package",
    [string]$SelfTest = "$PSScriptRoot\maxxdsp_driver_selftest.exe",
    [string]$Router   = "$PSScriptRoot\maxxdsp_aux_router.exe",
    [string]$Scripts  = $PSScriptRoot
)

$ProgressPreference = 'SilentlyContinue'
$Name    = 'MaxxDSP Audio Device'
$HwId    = 'ROOT\MaxxDSPAudio'
$Inf     = Join-Path $Package 'maxxdsp_vad.inf'
$DevInst = Join-Path $Package 'maxxdsp_devinst.exe'
$checks  = 0

function Fail([string]$what) { Write-Host "VM TEST FAIL: $what"; exit 1 }
function Pass([string]$what) { $script:checks++; Write-Host "  ok $($script:checks): $what" }
function Check([string]$what, [bool]$ok, [string]$detail = '') { if ($ok) { Pass $what } else { Fail "$what $detail".Trim() } }

foreach ($f in $Inf, $DevInst, $SelfTest, $Router, "$Scripts\install_driver.ps1", "$Scripts\uninstall_driver.ps1") {
    if (-not (Test-Path -LiteralPath $f)) { Fail "test input missing: $f" }
}

function RootDevices { @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object {
    $_.InstanceId -like 'ROOT\*' -and (Get-PnpDeviceProperty -InstanceId $_.InstanceId -KeyName DEVPKEY_Device_HardwareIds -ErrorAction SilentlyContinue).Data -contains $HwId }) }
function Endpoints { @(Get-PnpDevice -Class AudioEndpoint -Status OK -ErrorAction SilentlyContinue | Where-Object { $_.FriendlyName -like "*$Name*" }) }
function WaitFor([scriptblock]$cond, [int]$seconds = 20) {
    for ($i = 0; $i -lt $seconds; ++$i) { if (& $cond) { return $true }; Start-Sleep 1 }
    return [bool](& $cond)
}
function CurrentDefault { ((& $SelfTest --print-default) -join '') -replace '^DEFAULT:\s*', '' }
function RunScript([string]$script, [string[]]$extra = @()) {
    $out = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$Scripts\$script" @extra 2>&1 | Out-String
    [pscustomobject]@{ Code = $LASTEXITCODE; Out = $out.Trim() }
}
function Install { RunScript 'install_driver.ps1' @('-InfPath', $Inf, '-DevInst', $DevInst) }
function Uninstall { RunScript 'uninstall_driver.ps1' @('-DevInst', $DevInst) }

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { Fail 'run this elevated' }

# 0. Clean start, and remember which real device Windows uses.
$u = Uninstall
Check 'clean start: uninstall exits 0' ($u.Code -eq 0) $u.Out
$real = CurrentDefault
if (-not $real -or $real -like "*$Name*") { Fail "the default playback device is '$real' before the test; set a real device first" }

# 1. Install, one device, one endpoint.
$i1 = Install
$found = WaitFor { @(Endpoints).Count -ge 1 }
if (-not $found) { Fail "$Name not found (install exit $($i1.Code): $($i1.Out))" }
Check 'install_driver.ps1 exits 0' ($i1.Code -eq 0) $i1.Out
Check 'exactly one MaxxDSP PnP device, started' (@(RootDevices).Count -eq 1 -and @(RootDevices)[0].Status -eq 'OK')
Check "exactly one '$Name' endpoint" (@(Endpoints).Count -eq 1) "(found $(@(Endpoints).Count))"

# 2. It works: formats the driver promises, and a tone through it.
$fmt = (& $SelfTest --formats) -join "`n"
Check '44.1/48/96 kHz x 16/24-bit/float formats accepted' ($LASTEXITCODE -eq 0) $fmt
$tone = (& $SelfTest) -join ''
Check 'tone played to the device is heard by loopback' ($LASTEXITCODE -eq 0) $tone

# 3. Install again: still one device (Review Focus 4).
$i2 = Install
Check 'second install exits 0' ($i2.Code -eq 0) $i2.Out
Start-Sleep 3
Check 'still exactly one device after the second install' (@(RootDevices).Count -eq 1)
Check 'still exactly one endpoint after the second install' (@(Endpoints).Count -eq 1)

# 4. A killed router leaves Windows on the virtual device; --restore-default puts the real one back (Focus 1).
# Changing the Windows default device needs a logged-in desktop session; over SSH (session 0) it is refused.
$interactive = (Get-Process -Id $PID).SessionId -ne 0
$skipped = 0
$settings = Join-Path $env:TEMP 'maxxdsp_vmtest_settings.json'
function StartRouter { Start-Process -FilePath $Router -ArgumentList '--no-gui', '--console', '--seconds', '120', '--autostart', '--settings', $settings -PassThru -WindowStyle Hidden }
if ($interactive) {
    & $SelfTest --set-default --device $real | Out-Null
    Check 'default is the real device before the router starts' ((CurrentDefault) -like "*$real*")
    $router = StartRouter
    $switched = WaitFor { (CurrentDefault) -like "*$Name*" } 25
    Check 'the router makes the virtual device the Windows default' $switched "(default is '$(CurrentDefault)')"
    Stop-Process -Id $router.Id -Force
    Start-Sleep 2
    Check 'a killed router leaves the virtual device as default (the crash case)' ((CurrentDefault) -like "*$Name*")
    & $Router --restore-default | Out-Null
    Check 'router --restore-default brings the real device back' ((CurrentDefault) -like "*$real*") "(default is '$(CurrentDefault)')"
    & $SelfTest --set-default | Out-Null   # virtual device is the default again for step 5
} else {
    $skipped += 4
    Write-Host '  SKIPPED 4 checks (router crash / --restore-default): no desktop session. Run this script from an elevated PowerShell on the PC itself.'
}

# 5. Uninstall while the virtual device is the Windows default (Focus 3), in the installer's order.
# Windows made the new device the default when it was installed; with a desktop session we force it.
$virtualIsDefault = (CurrentDefault) -like "*$Name*"
& $Router --restore-default | Out-Null
$u2 = Uninstall
Check 'uninstall exits 0' ($u2.Code -eq 0) $u2.Out
Check 'default is a real device after uninstall (never left with none)' ((CurrentDefault) -like "*$real*") "(default is '$(CurrentDefault)')"
Check 'no MaxxDSP device is left' (@(RootDevices).Count -eq 0 -and @(Endpoints).Count -eq 0)
if (-not $virtualIsDefault) { Write-Host '  NOTE: the virtual device was not the default, so the fallback was not exercised.' }

# 6. An install that cannot succeed (no catalog, so no valid signature) fails cleanly and leaves nothing (Focus 5).
$bad = Join-Path $env:TEMP 'maxxdsp_vmtest_unsigned'
Remove-Item -Recurse -Force $bad -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $bad | Out-Null
Copy-Item "$Package\maxxdsp_vad.inf", "$Package\maxxdsp_vad.sys" $bad
$log = Join-Path $env:TEMP 'maxxdsp_vmtest_reason.txt'
Remove-Item $log -ErrorAction SilentlyContinue
$ib = RunScript 'install_driver.ps1' @('-InfPath', "$bad\maxxdsp_vad.inf", '-DevInst', $DevInst, '-LogFile', $log)
Check 'unsigned install exits non-zero' ($ib.Code -ne 0) $ib.Out
Check 'unsigned install states a reason' ((Test-Path $log) -and ((Get-Content $log -Raw).Trim().Length -gt 10)) $ib.Out
Check 'failed install leaves no stray device' (@(RootDevices).Count -eq 0)
Remove-Item -Recurse -Force $bad -ErrorAction SilentlyContinue

# 7. Leave the machine with the driver installed.
$i3 = Install
Check 'final install exits 0' ($i3.Code -eq 0) $i3.Out
WaitFor { @(Endpoints).Count -eq 1 } | Out-Null
Check 'final state: one device, one endpoint' (@(RootDevices).Count -eq 1 -and @(Endpoints).Count -eq 1)

Write-Host ("VM TEST OK: $checks checks" + $(if ($skipped) { ", $skipped skipped (see above)" } else { "" }))
exit 0
