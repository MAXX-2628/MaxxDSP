# MaxxDSP virtual audio driver: hardening report

Status: **12 h soak passed with no driver pool leak; sleep/resume (needs someone at the PC) and Windows 11 are not tested.**

## Test machine
Spare PC, Windows 10 Pro 22H2 (build 19045), x64, Secure Boot off, test-signed driver, Driver Verifier `/standard` enabled on `maxxdsp_vad.sys` (persistent). Reached over SSH, so the session is non-interactive (session 0).

## Results
| Check | Result |
|---|---|
| `vm_driver_test.ps1` (install, endpoint present, loopback tone, formats, uninstall) | `VM TEST OK: 17 checks, 4 skipped`, also with Driver Verifier on |
| Renamed endpoint | the test fails, as intended |
| Exclusive-mode streams 44.1 / 48 / 96 kHz x 16 / 24 / float | pass (run every cycle of the soak) |
| `maxxdsp_devinst install` twice | one device only (idempotent) |
| Failed (unsigned) install | no leftover device node |
| 12 h soak (`soak_driver.ps1`), 2026-12-12 17:58 to 2026-12-13 05:58 | `SOAK OK: 2614 cycles (522 device disable/enable, 2614 rate/format streams)`, no bugcheck, no Driver Verifier violation |
| Driver pool after the soak | 8,478 bytes (tags MNWR, SyAu, MSAS), flat: per-tag outstanding allocations did not change over 10 toggles, 10 exclusive streams and 10 shared tones |
| Short re-check with the fixed script (39 cycles, 19 disable/enable) | pool 8478 -> 8478 |
| Sleep/resume twice with a stream open | **not done**: over SSH Windows logged the SetSuspendState request (Kernel-Power 187) but the PC never entered sleep (Modern Standby only, no interactive session), so nothing was tested. Needs someone at the PC |

## The soak's own pool number was wrong
The soak log showed pool bytes rising from 12,510 to 461,844. That was a measurement bug, not a driver leak: `poolmon -n` appends to an existing file, and the script's delete of its temp file failed in the detached process (bad `$env:TEMP`), so each reading added up all earlier snapshots (55 snapshots, 16.5 MB, in the file afterwards; each step was exactly the 8,478-byte real total). `soak_driver.ps1` now keeps the file next to the script, stops on a failed delete, and fails the soak if the pool grows by more than 64 KB.

## Skipped or not covered
- 4 checks need an interactive desktop session (they change the Windows default device): skipped over SSH. Run `vm_driver_test.ps1` once from a logged-in desktop session on the test PC.
- Router crash-recovery checks (kill the router while the virtual device is the default) need the same desktop session.
- Windows 11 is untested. The target is Win10 22H2 and Win11 x64.
- Driver Verifier special pool and low-resources simulation were not used (only `/standard`).

## Cleanup left on the test PC
`verifier /reset` then reboot when finished.
