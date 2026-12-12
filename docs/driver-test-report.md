# MaxxDSP virtual audio driver: hardening report

Status: **partial. The 12 h soak is still running; sleep/resume and Windows 11 are not tested.**
Update the "Soak" section from `C:\drvtest\soak.log` on the test PC when it finishes (about 05:58 test-PC time, 2026-12-13).

## Test machine
Spare PC, Windows 10 Pro 22H2 (build 19045), x64, Secure Boot off, test-signed driver, Driver Verifier `/standard` enabled on `maxxdsp_vad.sys` (persistent). Reached over SSH, so the session is non-interactive (session 0).

## Results
| Check | Result |
|---|---|
| `vm_driver_test.ps1` (install, endpoint present, loopback tone, formats, uninstall) | `VM TEST OK: 17 checks, 4 skipped`, also with Driver Verifier on |
| Renamed endpoint | the test fails, as intended |
| Exclusive-mode streams 44.1 / 48 / 96 kHz x 16 / 24 / float | pass (`soak_driver.ps1` runs them each cycle) |
| `maxxdsp_devinst install` twice | one device only (idempotent) |
| Failed (unsigned) install | no leftover device node |
| 12 h soak (`soak_driver.ps1`: stream, device disable/enable, rate/format streams, pool check) | **running**, started 17:58 on 2026-12-12, pool at start 12510 bytes (MNWR, MNTR, SyAu, MSAS) |
| Sleep/resume twice with a stream open | **not done** (needs someone at the PC or a wake timer) |

## Skipped or not covered
- 4 checks need an interactive desktop session (they change the Windows default device): they were skipped over SSH. Run `vm_driver_test.ps1` once from a logged-in desktop session on the test PC.
- Router crash-recovery checks (kill the router while the virtual device is the default) need the same desktop session.
- Windows 11 is untested. The target is Win10 22H2 and Win11 x64.
- Driver Verifier special-pool and low-resources-simulation modes were not used (only `/standard`).

## Soak
Pending. Expect `SOAK OK: <cycles> cycles (...)` with pool bytes at the end close to 12510; a steady rise means a leak.

## Cleanup left on the test PC
`verifier /reset` then reboot when finished.
