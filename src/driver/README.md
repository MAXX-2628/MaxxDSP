# MaxxDSP Virtual Audio Device driver

`maxxdsp_vad/` is the kernel driver: a render-only PortCls/WaveRT virtual speaker. Windows lists it as
**Speakers (MaxxDSP Audio Device)**; apps play to it, the driver discards the frames at device-clock pace, and the
router reads them back by WASAPI loopback. All DSP and routing stay in user space.

It is derived from Microsoft's `simpleaudiosample` (MS-PL, see `maxxdsp_vad/LICENSE-THIRD-PARTY.md`), reduced to one
stereo render endpoint (44.1/48/96 kHz; 16-bit, 24-bit and 32-bit float PCM). No capture endpoint, no custom IOCTL.
Why PortCls and not ACX: ACX failed to start on a stock Windows 10 22H2, see `docs/driver-dev-setup.md`.

## Build

On the driver build machine (`docs/driver-dev-setup.md`): `tools\scripts\build_driver.cmd src\driver\maxxdsp_vad\MaxxdspVad.sln`.
Output: `maxxdsp_vad\x64\Release\package\maxxdsp_vad.{sys,inf,cat}`, test-signed by the WDK.
`maxxdsp_vad.inx` is the tracked INF source; `*.inf` is generated and git-ignored.

## Install / remove

`tools\scripts\install_driver.ps1` and `uninstall_driver.ps1` (elevated). Windows 10 has no `pnputil /add-device`, so
`tools\devinst` (`maxxdsp_devinst.exe`, SetupAPI) creates the `ROOT\MaxxDSPAudio` device and binds the driver; it is
safe to run twice and leaves exactly one device. The installer ships `maxxdsp_devinst.exe` next to the scripts.

## Test

`tools\scripts\vm_driver_test.ps1`, elevated, **on the test machine only** (test-signing on, test certificate trusted).
It prints `VM TEST OK: <n> checks`. The router crash / `--restore-default` checks need a logged-in desktop session
(Windows refuses default-device changes from SSH); without one they are reported as SKIPPED.

## Safety

- Never load an unsigned or test-signed driver on a machine you use daily. Use a spare PC or VM, take a restore
  point first, and never turn off Secure Boot or turn on test-signing elsewhere.
- Run Driver Verifier against `maxxdsp_vad.sys` before trusting a build.
- Shipping to everyone needs a Microsoft-signed package (EV certificate + Partner Center), see the plan, Task 8. Until then the installer can ship our own certificate with test-signing, see `docs/driver-release.md`.
