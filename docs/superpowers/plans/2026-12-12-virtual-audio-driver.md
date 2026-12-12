# MaxxDSP Virtual Audio Driver Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Ship a signed Windows driver that adds a virtual output called `MaxxDSP Audio Device`, so apps play to it and the router captures it by WASAPI loopback and splits it to separate physical outputs.

**Architecture:** The driver is a render-only ACX (KMDF) endpoint that accepts and discards frames; Windows' audio engine does the loopback, and the router's existing `WasapiCaptureClient::initializeLoopback` reads it. User-space work (health check, stale-default recovery, a self-test tool, installer integration) is built and tested first on this PC; kernel work is built with the WDK and tested only in a test-signed Hyper-V VM; signing is owner-gated.

**Tech Stack:** C++20/MSVC/CMake (user space), WDK + KMDF + ACX 1.1 (driver), PowerShell, Inno Setup 6, Hyper-V.

**Spec:** `docs/superpowers/specs/2026-12-12-virtual-audio-driver-design.md`

## Global Constraints

- Driver endpoint friendly name is exactly `MaxxDSP Audio Device` (the name `tools/aux_router/main.cpp` matches).
- All DSP, routing and settings stay in user space; the driver contains none.
- ACX is the driver model; fall back to the PortCls/SYSVAD model only by a ledgered ruling after the Task 5 spike gate fails. The router must not care which.
- Targets: Windows 10 22H2 and Windows 11, x64 only.
- No kernel driver is ever loaded on the owner's main PC before it is signed by Microsoft; kernel testing happens only in the VM with test-signing (`src/driver/README.md`).
- Router keeps working when the driver is missing (captures the Windows default device) and says so in the window.
- The 76 existing C++ tests and 7 Rust tests keep passing; `--ui-smoke` keeps printing `SMOKE OK`.
- Work on branch `virtual-audio-driver`, never on `main`. Commits end with `Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>`.
- Gates: tasks tagged `[needs WDK]`, `[needs VM]`, `[needs owner]` stop at that gate and report; they are not guessed past.

## Review Focus

1. **Crash leaves the Windows default on the virtual device.** After a crash or kill, the next router start must restore the user's real default device, not remember the virtual one (Task 2).
2. **Driver missing or broken.** The router still starts, captures the default device, and the window says the virtual driver is not installed (Task 1).
3. **Uninstall while the virtual device is the Windows default.** The default must be restored before the driver is removed, so the PC never ends up with no sound device selected (Tasks 2, 3, 6).
4. **Install twice / upgrade.** Running the install step again leaves exactly one `MaxxDSP Audio Device`, no duplicates (Task 6).
5. **Driver install fails (unsigned, no admin, test-signing off).** The installer still installs the app, tells the user plainly, and the app works on the default device (Tasks 3, 6).

## File Structure

| File | Responsibility |
|---|---|
| `tools/aux_router/IngestDevice.hpp` (new) | `kDriverDeviceName`, `isDriverName`, `findIngestIndex`. Pure, unit tested. |
| `tools/aux_router/DefaultDeviceGuard.hpp` (new) | `chooseOriginalDefault` plus save/load/clear of the remembered default id. Pure + file I/O, unit tested. |
| `tools/aux_router/main.cpp` | Use the two headers; `--restore-default`; pass `driverInstalled` to the window. |
| `tools/aux_router/RouterControl.hpp`, `EngineControl.*`, `ControlWindow.cpp` | `Snapshot::driverInstalled`; header line in the window. |
| `tools/driver_selftest/main.cpp`, `Tone.hpp` (new) | `maxxdsp_driver_selftest`: play a tone to a named device, capture it by loopback, verify it. |
| `src/driver/maxxdsp_vad/` (new) | The ACX driver source, INF and build project. Replaces the placeholder `src/driver/maxxdsp_vad.inf`. |
| `tools/scripts/*.ps1` | Install/uninstall (made idempotent), build, soak, package scripts. |
| `installer/MaxxDSP.iss` | Optional driver component, install/uninstall steps. |
| `tests/unit/Test_IngestDevice.cpp`, `Test_DefaultDeviceGuard.cpp`, `Test_ToneDetect.cpp` (new) | Tests; register in `CMakeLists.txt` `maxxdsp_tests`. |

Build/test commands: scratchpad `bt.sh` (builds into a fresh `b` dir and runs `maxxdsp_tests.exe`, prints the summary line). `TESTS` = `<build>/maxxdsp_tests.exe`.

---

### Task 1: Ingest device selection and "driver installed" in the window

**Files:**
- Create: `tools/aux_router/IngestDevice.hpp`, `tests/unit/Test_IngestDevice.cpp`
- Modify: `tools/aux_router/main.cpp`, `tools/aux_router/RouterControl.hpp`, `tools/aux_router/EngineControl.hpp/.cpp`, `tools/aux_router/ControlWindow.cpp`, `tests/unit/Test_EngineControl.cpp`, `CMakeLists.txt`

**Interfaces:**
- Produces:
  - `inline constexpr const wchar_t* kDriverDeviceName = L"MaxxDSP Audio Device";`
  - `bool isDriverName(const std::wstring& friendlyName);` (case-insensitive substring match of `kDriverDeviceName`)
  - `size_t findIngestIndex(const std::vector<std::wstring>& friendlyNames);` returns the index of the first driver device; else the first name containing `Steam Streaming Speakers` (existing fallback); else `SIZE_MAX`. A driver device always wins over Steam, wherever it sits in the list.
  - `Snapshot::driverInstalled` (bool); `EngineRefs::driverInstalled` (`std::function<bool()>`), copied into the snapshot by `EngineControl::status()`.

- [ ] **Step 1: Write the failing tests** in `Test_IngestDevice.cpp`: `FindsDriverByName` (names `{L"Speakers (Realtek(R) Audio)", L"MaxxDSP Audio Device"}` → 1); `DriverBeatsSteamEvenWhenLater` (`{L"Steam Streaming Speakers", L"MaxxDSP Audio Device"}` → 1); `SteamIsTheFallback` (`{L"Speakers", L"Steam Streaming Speakers"}` → 1); `NoneGivesNpos` (→ `SIZE_MAX`); `MatchIsCaseInsensitive` (`L"maxxdsp audio device"` → 0). In `Test_EngineControl.cpp` add `StatusReportsDriverState`: with `driverInstalled` returning false then true, `status().driverInstalled` follows it.
- [ ] **Step 2: Run to verify failure.** Run: `bash bt.sh`. Expected: build error `IngestDevice.hpp` not found.
- [ ] **Step 3: Implement** `IngestDevice.hpp` (header-only, lowercase both strings with `towlower` per character); register the new test file in `CMakeLists.txt`.
- [ ] **Step 4: Wire it.** `main.cpp` replaces its inline ingest loop with `findIngestIndex` over the device names and passes `driverInstalled = [&]{ return driverFound; }` where `driverFound` is true only when `isDriverName` matches the chosen ingest device. `ControlWindow.cpp` paints one extra header line under the meters: `Virtual driver: installed` or `Virtual driver: not installed - capturing the Windows default device` (grey text, double-buffered like the meters, no new timer).
- [ ] **Step 5: Run to verify pass.** Run: `bash bt.sh`. Expected: `PASSED` with 76 + 6 tests; then `maxxdsp_aux_router.exe --ui-smoke --settings <scratch>.json --no-switch-default --console`. Expected: `SMOKE OK`, exit 0.
- [ ] **Step 6: Commit** `feat(aux-router): driver-aware ingest selection and driver status line`.

---

### Task 2: Crash-safe default device and `--restore-default`

**Files:**
- Create: `tools/aux_router/DefaultDeviceGuard.hpp`, `tests/unit/Test_DefaultDeviceGuard.cpp`
- Modify: `tools/aux_router/main.cpp`, `CMakeLists.txt`

**Interfaces:**
- Produces (all in `maxxdsp::tools`):
  - `std::wstring chooseOriginalDefault(const std::wstring& currentDefaultId, const std::wstring& ingestId, const std::wstring& savedId);` returns `savedId` when `currentDefaultId == ingestId` and `savedId` is not empty (the last run died with the virtual device as default); otherwise `currentDefaultId`.
  - `void saveOriginalDefault(const std::filesystem::path& file, const std::wstring& id);` / `std::wstring loadOriginalDefault(const std::filesystem::path& file);` (empty if missing or unreadable) / `void clearOriginalDefault(const std::filesystem::path& file);`
  - Router flag `--restore-default`: restore the saved default, clear the file, print `[OK] Default restored` or `[OK] Nothing to restore`, exit 0, with no window and no audio started.
  - File location: `%APPDATA%\MaxxDSP\default_device.txt`; `--settings` does not move it.

- [ ] **Step 1: Write the failing tests:** `KeepsCurrentDefaultNormally` (current `A`, ingest `V`, saved `` → `A`); `RecoversFromCrashLeftover` (current `V`, ingest `V`, saved `A` → `A`); `NoSavedIdKeepsCurrent` (current `V`, ingest `V`, saved `` → `V`); `FileRoundTrip` (save in a temp dir, load returns it, clear removes it, load then returns empty); `UnreadableFileGivesEmpty`.
- [ ] **Step 2: Run to verify failure.** Run: `bash bt.sh`. Expected: build error, header missing.
- [ ] **Step 3: Implement** the header (UTF-8 file, one line). In `main.cpp`: at start `g_originalDefaultDeviceId = chooseOriginalDefault(current, ingestId, loadOriginalDefault(path))`; call `saveOriginalDefault` right after the router switches the Windows default to the virtual device; call `clearOriginalDefault` after the normal restore in the shutdown tail, in `ConsoleCtrlHandler`, and in `onEndSession`; add `--restore-default` (parsed before any audio starts).
- [ ] **Step 4: Run to verify pass.** Run: `bash bt.sh`. Expected: all tests pass. Then manual proof with the file: write a fake id file, run `maxxdsp_aux_router.exe --restore-default`; Expected: prints `[OK] Default restored` (or a clear message if the id is unknown), the file is gone, exit 0; run again → `[OK] Nothing to restore`.
- [ ] **Step 5: Commit** `feat(aux-router): remember the real default device across crashes, --restore-default`.

---

### Task 3: Installer driver component (builds with or without a driver)

**Files:**
- Modify: `installer/MaxxDSP.iss`, `tools/scripts/install_driver.ps1`, `tools/scripts/uninstall_driver.ps1`

**Interfaces:**
- Consumes: `--restore-default` (Task 2).
- Produces: `ISCC /DDriverDir=<dir>` where `<dir>` holds `maxxdsp_vad.sys`, `.inf`, `.cat`. Without `/DDriverDir` the installer is exactly today's app-only installer.
  - `install_driver.ps1 -InfPath <path>`: idempotent (same INF twice leaves one driver package and one device), exit 0 on success or 3010 (reboot), non-zero with a one-line reason otherwise (missing INF, not elevated, signature rejected).
  - `uninstall_driver.ps1`: finds the package by original INF name `maxxdsp_vad.inf` from `pnputil /enum-drivers`, removes it with `/uninstall /force`, exit 0 also when nothing is installed.

- [ ] **Step 1: Failing check.** Run: `powershell -File tools/scripts/install_driver.ps1 -InfPath C:\nope.inf; echo $LASTEXITCODE`. Expected today: a PowerShell exception, not a clean non-zero exit with a one-line reason.
- [ ] **Step 2: Implement** the two scripts so the check returns exit code 1 with `Driver INF not found: C:\nope.inf`; `uninstall_driver.ps1` with nothing installed returns 0 and says so.
- [ ] **Step 3: Installer.** Under `#ifdef DriverDir` add a component `driver` (default on, description "Virtual audio device (needs administrator rights)"), files copied to `{app}\driver`, a `[Run]` step that runs `install_driver.ps1` with `runhidden` and checks its exit code in `[Code]`: on failure show `MsgBox` with the script's reason plus "MaxxDSP will still work by capturing the Windows default device" and continue; an `[UninstallRun]` step that runs `maxxdsp_aux_router.exe --restore-default` first, then `uninstall_driver.ps1`. If the user chose a per-user install, the driver component is not offered (`PrivilegesRequired` stays `lowest`; the driver step asks for elevation through its own `runas`).
- [ ] **Step 4: Verify.** Run: ISCC without `/DDriverDir`. Expected: `Successful compile`, output identical in behaviour to today (silent install into a temp dir, headless run `stopped cleanly`, uninstall removes it). Run: ISCC with `/DDriverDir=<dir with dummy files>`. Expected: `Successful compile`; do NOT install it on this PC.
- [ ] **Step 5: Commit** `feat(installer): optional virtual audio driver component, idempotent driver scripts`.

---

### Task 4: `maxxdsp_driver_selftest` tool

**Files:**
- Create: `tools/driver_selftest/main.cpp`, `tools/driver_selftest/Tone.hpp`, `tests/unit/Test_ToneDetect.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `device::DeviceEnumerator::enumerateRenderDevices`, `WasapiPlaybackClient::initialize(id, rate)/setRenderCallback/start/stop`, `WasapiCaptureClient::initializeLoopback(id)/setCaptureCallback/start/stop`.
- Produces:
  - `float toneLevelDb(const std::vector<float>& mono, float sampleRate, float freqHz);` (Goertzel; returns dBFS of the amplitude at `freqHz`, `-120` for silence).
  - Executable `maxxdsp_driver_selftest [--device <name substring, default "MaxxDSP Audio Device">] [--rate <Hz, default 48000>] [--seconds <default 3>] [--level-db <default -30>]`. Plays a 1 kHz sine to the device, captures it by loopback, prints `SELFTEST OK: <x> dBFS at 1 kHz (rate <r>)` and exits 0 when the 1 kHz level is within 6 dB of `--level-db` and at least 30 dB above the level at 2.3 kHz; `SELFTEST FAIL: <reason>` exit 1; `SELFTEST NO DEVICE: <name>` exit 2.

- [ ] **Step 1: Write the failing tests** in `Test_ToneDetect.cpp`: `FindsOneKhzSine` (a 0.5-amplitude 1 kHz sine at 48 kHz, one second → within 0.5 dB of -6.02 dBFS); `SilenceIsFloor` (zeros → ≤ -100); `OtherToneIsRejected` (2.3 kHz sine measured at 1 kHz → ≥ 30 dB below the 1 kHz reading of a 1 kHz sine).
- [ ] **Step 2: Run to verify failure.** Run: `bash bt.sh`. Expected: build error, `Tone.hpp` missing.
- [ ] **Step 3: Implement** `Tone.hpp` and the executable; register both in `CMakeLists.txt` (executable links `maxxdsp_device`).
- [ ] **Step 4: Run to verify pass.** Run: `bash bt.sh`. Expected: all tests pass. Then run the tool against the real speakers at a quiet level: `maxxdsp_driver_selftest --device Realtek --level-db -40 --seconds 2`. Expected: `SELFTEST OK`, exit 0 (a quiet 2 s tone plays). And `--device DoesNotExist`. Expected: `SELFTEST NO DEVICE`, exit 2.
- [ ] **Step 5: Commit** `feat(tools): maxxdsp_driver_selftest loopback tone check`.

---

### Task 5: Driver environment and ACX spike `[needs WDK] [needs VM] [needs owner]`

**Files:**
- Create: `docs/driver-dev-setup.md` (how this machine and the VM were set up, so it is repeatable)

**Interfaces:**
- Produces: a command-line driver build that works from a shell (`tools/scripts/build_driver.cmd <project>` prints `BUILD OK` or the first error), and a Hyper-V VM named `maxxdsp-test` with test-signing on and a clean checkpoint `clean-testsigning`.

- [ ] **Step 1: Owner gates.** Ask the owner to approve the WDK install and to enable Hyper-V and supply a Windows 11 ISO. Stop and report until both are answered; do not install anything first.
- [ ] **Step 2: Toolchain.** Install the WDK matching SDK 10.0.26100 (`winget install Microsoft.WindowsWDK.10.0.26100`) or use the Enterprise WDK if the VS Build Tools cannot build drivers from the command line; ledger which and why. Run: `where inf2cat` and a build of Microsoft's own ACX sample (clone `microsoft/Windows-driver-samples` into a scratch folder outside the repo; find the ACX audio samples under `audio/`). Expected: `.sys`, `.inf` produced, no errors.
- [ ] **Step 3: VM.** Create the VM, `bcdedit /set testsigning on`, reboot, take checkpoint `clean-testsigning`. Install the unchanged sample with the existing `create_test_cert.ps1` + `install_driver.ps1`. Expected: a new playback device appears in Sound settings and a played sound does not error.
- [ ] **Step 4: Spike gate (decides ACX vs fallback).** Pass = the sample's endpoint plays and is capturable by loopback in the VM (`maxxdsp_driver_selftest --device <sample endpoint name>` → `SELFTEST OK`). Fail = cannot be reduced to a plain virtual render endpoint after a bounded effort (one working day); then ledger `Ruling: ACX fallback to PortCls/SYSVAD — <why>` and Task 6 uses the SYSVAD sample.
- [ ] **Step 5: Commit** `docs: driver development setup` (docs and scripts only; no sample code yet).

---

### Task 6: The MaxxDSP driver `[needs WDK] [needs VM]`

**Files:**
- Create: `src/driver/maxxdsp_vad/` (driver sources, `maxxdsp_vad.inx`/`.inf`, project file, `LICENSE-THIRD-PARTY.md` for the Microsoft sample licence text kept with any copied code)
- Delete: `src/driver/maxxdsp_vad.inf` (the PortCls placeholder); update `src/driver/README.md` paths
- Create: `tools/scripts/build_driver.cmd`, `tools/scripts/vm_driver_test.ps1`

**Interfaces:**
- Consumes: `maxxdsp_driver_selftest` (Task 4), install/uninstall scripts (Task 3), the VM (Task 5).
- Produces: `maxxdsp_vad.sys/.inf/.cat` (test-signed); one render endpoint with friendly name `MaxxDSP Audio Device`, 2 channels, PCM 16/24-bit and 32-bit float, 44.1/48/96 kHz, frames accepted at device-clock pace and discarded; no capture endpoint, no custom IOCTL. `vm_driver_test.ps1` runs inside the VM and prints `VM TEST OK: <n> checks` or `VM TEST FAIL: <what>`.

- [ ] **Step 1: Failing check (in the VM).** Run `vm_driver_test.ps1` before the driver exists. Expected: `VM TEST FAIL: MaxxDSP Audio Device not found`.
- [ ] **Step 2: Implement** the driver from the sample that passed the Task 5 gate, reduced to the single render endpoint above; keep the sample's licence notice; no code that is not needed for one render stream.
- [ ] **Step 3: Build.** Run: `tools/scripts/build_driver.cmd src/driver/maxxdsp_vad`. Expected: `BUILD OK`, no warnings at the project's highest warning level.
- [ ] **Step 4: Test in the VM** (revert to checkpoint first). `vm_driver_test.ps1` does, and counts: install via `install_driver.ps1`; exactly one device named `MaxxDSP Audio Device` (`Get-PnpDevice`); `maxxdsp_driver_selftest` → `SELFTEST OK` at `--rate 44100`, `48000`, `96000`; run `install_driver.ps1` a second time → still exactly one device (Review Focus 4); set the device as the Windows default, kill the router mid-run, start it again → default restored to the real device (Focus 1); with the virtual device as default run the uninstall script → default is back on a real device and the device is gone (Focus 3); with test-signing turned off, `install_driver.ps1` returns non-zero with a reason and the app installer completes (Focus 5). Expected: `VM TEST OK: <n> checks`, n ≥ 10.
- [ ] **Step 5: Prove the test can fail.** Temporarily change the endpoint name in the INF to `Foo`, rebuild, rerun. Expected: `VM TEST FAIL` naming the missing device; revert and rerun to OK.
- [ ] **Step 6: Commit** `feat(driver): MaxxDSP Audio Device ACX virtual render endpoint`.

---

### Task 7: Hardening `[needs VM]`

**Files:**
- Create: `tools/scripts/soak_driver.ps1`, `docs/driver-test-report.md`

**Interfaces:**
- Produces: `soak_driver.ps1 -Hours <n>` loops `maxxdsp_driver_selftest` and device enable/disable cycles inside the VM and prints `SOAK OK: <cycles> cycles` or `SOAK FAIL: <what>`.

- [ ] **Step 1: Driver Verifier.** In the VM: `verifier /standard /driver maxxdsp_vad.sys`, reboot, run `vm_driver_test.ps1`. Expected: `VM TEST OK`, no bugcheck, no verifier entries in the System event log.
- [ ] **Step 2: Soak.** Run `soak_driver.ps1 -Hours 12` including 100 enable/disable cycles and sample-rate changes between 44.1 / 48 / 96 kHz. Expected: `SOAK OK`, pool usage for the driver tag flat (record `poolmon` start and end in the report).
- [ ] **Step 3: Sleep/resume and uninstall.** Suspend and resume the VM twice with a stream open; then uninstall. Expected: stream recovers or fails cleanly, no bugcheck; after uninstall no `MaxxDSP` device remains and sound still works on the default device.
- [ ] **Step 4: Record** results in `docs/driver-test-report.md` and commit `test(driver): hardening report`.

---

### Task 8: Package for signing and final release `[needs owner]`

**Files:**
- Create: `tools/scripts/package_driver.ps1`, `docs/driver-release.md`
- Modify: `PRODUCT.md`, `installer/MaxxDSP.iss` (publisher name), `dist/` (final installer)

**Interfaces:**
- Produces: `package_driver.ps1` writes `dist/driver-submission/maxxdsp_vad.cab` (the `.sys` + `.inf`, built with `makecab`) ready for the Partner Center attestation upload; `docs/driver-release.md` lists the owner's steps (buy the EV certificate, Partner Center identity verification, upload the cab, download the signed package).

- [ ] **Step 1: Package script and owner doc.** Run `package_driver.ps1`. Expected: the cab exists and `expand` lists exactly the `.sys` and `.inf`.
- [ ] **Step 2: Stop for the owner.** Report what is needed (EV certificate, Partner Center account, publisher name) and wait. Do not continue without the signed package.
- [ ] **Step 3: Final build.** With Microsoft's signed package in a folder: `ISCC /DDriverDir=<folder> installer\MaxxDSP.iss` into `dist/`; install on a clean physical Windows 10 and Windows 11 PC with test-signing off. Expected: one `MaxxDSP Audio Device`, `maxxdsp_driver_selftest` → `SELFTEST OK`, the router window shows `Virtual driver: installed`, uninstall removes everything and leaves sound working.
- [ ] **Step 4: Docs.** Update `PRODUCT.md` (driver now included, requirements, "What it is not" section), commit the final installer to `dist/` and `git commit -m "release: signed driver in the installer"`.

---

## Self-Review

- **Spec coverage:** goal 1 (driver) → Task 6; goal 2 (loopback capture) → Tasks 4, 6; goal 3 (installer) → Task 3, 8; goal 4 (health + fallback) → Task 1; stale default / anti-goals → Task 2, 6; phases 1–5 of the spec → Tasks 5, 6, 7, 3+1+2, 8. Owner-only items appear as gates in Tasks 5 and 8.
- **Order:** Tasks 1 to 4 need nothing but this PC; Tasks 5 to 7 need WDK and the VM; Task 8 needs the owner.
- **Type consistency:** `kDriverDeviceName`, `findIngestIndex`, `chooseOriginalDefault`, `--restore-default`, `toneLevelDb` and the three result strings are named the same in every task that uses them.
