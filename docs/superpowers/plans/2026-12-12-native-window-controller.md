# Native Windows Controller Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the browser UI of `maxxdsp_aux_router` with a native Win32 controller window that controls everything the web page controlled, with live meters, and remove the HTTP server and the HTML from the C++ router.

**Architecture:** The control logic that lives inside the HTTP handler in `main.cpp` moves into a new `EngineControl` class (implements a `RouterControl` interface) that works on references to the router's existing atomics, `ModuleChain` and `dspMutex`, so it is unit-testable without audio. A new `ControlWindow` (plain Win32 + Common Controls v6) talks only to `RouterControl` and builds its sliders from the `ControlSpec` table, which is the single source of truth for ranges. GUI mode runs the window's message loop on the main thread; a 50 ms timer calls an `onTick` that does autosave, device reconfigure and `--seconds` exit (the same code the console loop uses).

**Tech Stack:** C++20, MSVC, CMake + Ninja, Win32, Common Controls v6 (manifest), the repo's `TestFramework.hpp`. No new dependencies.

**Spec:** `docs/superpowers/specs/2026-12-12-native-window-controller-design.md`

## Global Constraints

- C++20, MSVC, CMake + Ninja, no new dependencies (Win32 + Common Controls v6 via manifest).
- Real-time audio thread untouched. The UI thread reaches the engine only through `RouterControl`; no setter holds `dspMutex` longer than the existing ModuleChain setter call.
- Ranges and clamping unchanged from today's `/api/control` handler and `ModuleChain` (table in Task 1).
- Settings keep saving to `%APPDATA%\MaxxDSP\aux_router.json`; `RouterSettings.hpp` is unchanged.
- The exe stays console-subsystem; GUI mode hides the console (`--console` keeps it); `--no-gui` keeps a console loop.
- Closing the window takes the Ctrl+C shutdown path: final settings save, restore the original Windows default playback device, exit 0.
- Segoe UI 9 pt, per-monitor-v2 DPI aware, fixed-size window about 900 x 640 at 100%.
- No browser, no localhost port, no HTML in the C++ router. Non-goals: dark theme, tray, hotkeys, installer, localisation, WinUI/WPF/.NET, DSP changes.
- The 59 existing C++ tests and 7 Rust tests keep passing (tests for deleted code go with it).
- Work on branch `native-window-controller`, never on `main`.

## Review Focus

1. Dragging a slider while audio plays must not glitch: `setValue` for module controls takes `dspMutex` only around one ModuleChain setter; test: 4 threads hammer `setValue`/`status()` for 200 ms with no deadlock and values always in range (Task 2).
2. NaN/inf or out-of-range values from the window or a test must be ignored/clamped, never reach a filter (Task 1 `clampValue`, Task 2 test).
3. A control in the window with no effect (the dead woofer-volume knob precedent): every `Ctl`/`Toggle` must have a window control and changing it must change the snapshot (Task 10 smoke).
4. Clipped or overlapping controls at 125/150/200% DPI: smoke checks every child rect lies inside the client area at 96/120/144/192 DPI (Task 10).
5. Closing the window (X, Alt+F4, `--seconds`, smoke) must save settings and restore the Windows default playback device; picking a device index that does not exist or the same device for both outputs must not crash (Tasks 3, 5, 10).

---

## File Structure

| File | Responsibility |
|---|---|
| `tools/aux_router/ControlSpec.hpp` (new) | `Ctl` enum, spec table, clamp/format/slider mapping, meter fraction, DPI scale. Pure, unit tested. |
| `tools/aux_router/RouterControl.hpp` (new) | `Toggle`, `DeviceInfo`, `Snapshot`, `snapshotValue`, the `RouterControl` interface. |
| `tools/aux_router/EngineControl.hpp/.cpp` (new) | `EngineRefs` + `EngineControl : RouterControl`. All control semantics moved from the HTTP handler. Unit tested against real atomics + `ModuleChain`. |
| `tools/aux_router/ControlWindow.hpp/.cpp` (new) | Win32 window; `runControlWindow(...)`; smoke driver. |
| `tools/aux_router/aux_router.manifest` (new) | Common Controls v6 + PerMonitorV2. |
| `tools/aux_router/main.cpp` | Build `EngineRefs`; delete HTTP/Edge/`--port`; GUI vs console loop; `--settings`, `--console`, `--ui-smoke`. |
| `tests/unit/Test_ControlSpec.cpp`, `Test_EngineControl.cpp` (new) | Tests; register in `CMakeLists.txt` `maxxdsp_tests`. |
| Removed | `tools/aux_router/HttpServer.hpp`, `QueryParam.hpp`, `tests/unit/Test_QueryParam.cpp`; `tools/aux_router/web/index.html` moves to `maxxdsp-rust/web/index.html`. |

Build/test commands: use the scratchpad helpers from the earlier work (`build.bat` / `bt.sh` in the session scratchpad: vcvars64 + VS bundled cmake/ninja into a fresh build dir). Below, `BUILD` = that build, `TESTS` = `<build>/maxxdsp_tests.exe` (optionally `--filter <Suite>`; if the runner has no filter, run all and read the summary).

---

### Task 1: ControlSpec table and pure helpers

**Files:**
- Create: `tools/aux_router/ControlSpec.hpp`
- Create: `tests/unit/Test_ControlSpec.cpp`
- Modify: `CMakeLists.txt` (add `tests/unit/Test_ControlSpec.cpp` to `maxxdsp_tests`)

**Interfaces:**
- Consumes: `maxxdsp::routing::ModuleChain` (tests only).
- Produces (namespace `maxxdsp::tools`):
  - `enum class Ctl : int { Crossover, WooferKneeQ, WooferEqGain, WooferEqFreq, WooferEqQ, WooferGain, Aux1Gain, Aux1Bass, Aux1Treble, MasterGain, AntiRumbleFreq, BassBoost, DynBassFreq, DynBassIntensity, CompThreshold, CompRatio, CompAttack, CompRelease, CompMakeup, ConvWetDry, EqBand0, /* … contiguous … */ EqBand9, Count };`
  - `constexpr Ctl eqBand(size_t i)` → `Ctl(int(Ctl::EqBand0)+i)`
  - `struct Spec { Ctl id; const char* label; float min, max, step; const char* unit; float def; };`
  - `const Spec& spec(Ctl)`; `float clampValue(Ctl, float v)` (non-finite → `def`); `std::string formatValue(Ctl, float)` (e.g. `"+6.0 dB"`, `"100 Hz"`, `"45 %"`, `"3.0 : 1"`, `"0.71"`); `int sliderMax(Ctl)` = `round((max-min)/step)`; `int sliderPos(Ctl, float v)`; `float valueFromPos(Ctl, int pos)`; `float meterFraction(float db)` (−60 dB → 0, 0 dB → 1, clamped); `int scaleDpi(int px, int dpi)` = `MulDiv`-style `round(px*dpi/96.0)`.

Table (id: min..max, step, default, unit): Crossover 30..400, 1, 100, Hz · WooferKneeQ 0.3..2.5, 0.01, 0.7071, "" · WooferEqGain −18..18, 0.5, 6, dB · WooferEqFreq 20..200, 1, 75, Hz · WooferEqQ 0.2..4, 0.05, 0.7071, "" · WooferGain −40..30, 0.5, 6, dB · Aux1Gain −40..12, 0.5, 0, dB · Aux1Bass −12..12, 0.5, 0, dB · Aux1Treble −12..12, 0.5, 0, dB · MasterGain −40..6, 0.5, 0, dB · AntiRumbleFreq 10..80, 1, 30, Hz · BassBoost 0..18, 0.5, 0, dB · DynBassFreq 40..160, 1, 75, Hz · DynBassIntensity 0..1, 0.01, 0.45, % (shown ×100) · CompThreshold −40..0, 0.5, −16, dB · CompRatio 1..10, 0.1, 3, ":1" · CompAttack 0.5..50, 0.5, 12, ms · CompRelease 20..500, 5, 140, ms · CompMakeup 0..18, 0.5, 2.5, dB · ConvWetDry 0..1, 0.01, 0.20, % · EqBand0..9 −15..15, 0.5, 0, dB (labels 31 Hz, 63, 125, 250, 500, 1k, 2k, 4k, 8k, 16k).

- [ ] **Step 1: Write the failing tests** in `Test_ControlSpec.cpp` (suite `ControlSpec`):
  - `ControlSpec.TableOrderMatchesEnum`: for every `i < Count`, `spec(Ctl(i)).id == Ctl(i)`; `min < max`, `step > 0`, `def` within `[min,max]`.
  - `ControlSpec.ModuleRangesMatchModuleChain`: build `ModuleChain m(48000.f)`; for each module-backed Ctl (EqBand0..9 via `setEqBandGain`/`eqBandGain`, DynBassFreq/Intensity, Comp* five, ConvWetDry) set `spec.min - 1000` then assert the getter `EXPECT_NEAR` `spec.min`; set `spec.max + 1000`, assert `spec.max`; and `def` equals the getter after `m.restoreDefaults()`.
  - `ControlSpec.ClampValueClampsAndRejectsNonFinite`: `clampValue(Ctl::Crossover, 5) == 30`, `(…, 9999) == 400`, `(…, NAN) == 100`, `(…, INFINITY) == 100`.
  - `ControlSpec.SliderMappingRoundTrips`: for every Ctl, `valueFromPos(c, sliderPos(c, def))` within `step/2` of `def`; `sliderPos(c, min)==0`, `sliderPos(c,max)==sliderMax(c)`.
  - `ControlSpec.FormatsValuesWithUnits`: `formatValue(Ctl::Crossover,100)=="100 Hz"`, `(Ctl::WooferGain,6)=="+6.0 dB"`, `(Ctl::WooferGain,-3.5)=="-3.5 dB"`, `(Ctl::DynBassIntensity,0.45f)=="45 %"`, `(Ctl::CompRatio,3)=="3.0 : 1"`.
  - `ControlSpec.MeterFractionAndDpi`: `meterFraction(-60)==0`, `(0)==1`, `(-30)` ≈ 0.5, `(-200)==0`, `(+6)==1`, `(NAN)==0`; `scaleDpi(100,96)==100`, `(100,144)==150`, `(101,120)==126`.
- [ ] **Step 2: Run to verify failure.** Run: `BUILD`. Expected: compile error, `ControlSpec.hpp` not found.
- [ ] **Step 3: Implement `ControlSpec.hpp`** (header-only, `inline`/`constexpr` table, `std::array<Spec, size_t(Ctl::Count)>`), to the signatures above.
- [ ] **Step 4: Run tests.** Run: `BUILD` then `TESTS`. Expected: all `ControlSpec.*` PASS, total previous 59 + 6 pass, 0 fail.
- [ ] **Step 5: Commit**
```bash
git add tools/aux_router/ControlSpec.hpp tests/unit/Test_ControlSpec.cpp CMakeLists.txt
git commit -m "feat(aux-router): ControlSpec table with ranges, formatting and meter/DPI helpers"
```

---

### Task 2: RouterControl interface and EngineControl (values, toggles, modules, status)

**Files:**
- Create: `tools/aux_router/RouterControl.hpp`, `tools/aux_router/EngineControl.hpp`, `tools/aux_router/EngineControl.cpp`
- Create: `tests/unit/Test_EngineControl.cpp`
- Modify: `CMakeLists.txt` (add test; create a small static lib or add `EngineControl.cpp` to both `maxxdsp_tests` and `maxxdsp_aux_router`)

**Interfaces:**
- Consumes: `Ctl`, `clampValue`, `spec` (Task 1); `ModuleChain`.
- Produces in `RouterControl.hpp`:
  - `enum class Toggle { Aux1Mute, Aux2Mute, SatHp, Phase, TestTone, AntiRumble, Eq, DynBass, Comp, Convolver };`
  - `struct DeviceInfo { int idx; std::string name; bool isDefault; };` (idx is 1-based, as the console list)
  - `struct Snapshot { std::array<float, size_t(Ctl::Count)> values; bool aux1Muted, aux2Muted, satHpBypass, phaseInvert, useTestTone, antiRumbleActive, eqEnabled, dynBassEnabled, compEnabled, convolverEnabled; int routingMode, wooferSlopeOrder, wooferProfile, convolverProfile; float meterIn, meterAux1, meterAux2, meterCompGr; int aux1Idx, aux2Idx; };`
  - `float snapshotValue(const Snapshot&, Ctl)`, `bool snapshotToggle(const Snapshot&, Toggle)`.
  - `struct RouterControl { virtual ~RouterControl()=default; virtual Snapshot status()=0; virtual void setValue(Ctl,float)=0; virtual void setToggle(Toggle,bool)=0; virtual void setRoutingMode(int)=0; virtual void setWooferSlope(int)=0; virtual void setWooferProfile(int)=0; virtual void setConvolverProfile(int)=0; virtual void loadEqPreset(const std::string&)=0; virtual void solo(int aux)=0; virtual void unmuteAll()=0; virtual void reset()=0; virtual std::vector<DeviceInfo> devices()=0; virtual void selectDevices(int a1,int a2)=0; };`
- Produces in `EngineControl.hpp`: `struct EngineRefs` holding references to the router's own state: `std::atomic<float>& crossoverFreq, wooferKneeQ, wooferEqGainDb, wooferEqFreq, wooferEqQ, aux2GainDb, aux1GainDb, aux1BassDb, aux1TrebleDb, masterGainDb, antiRumbleFreq, bassBoostDb;` `std::atomic<bool>& aux1Muted, aux2Muted, satelliteHpBypass, phaseInvert, useTestTone, antiRumbleActive;` `std::atomic<int>& wooferSlopeOrder, wooferCurveProfile;` `std::atomic<uint8_t>& routingMode;` `std::atomic<int>& targetAux1, targetAux2;` `std::atomic<bool>& reconfigRequested;` `routing::ModuleChain& modules; std::mutex& dspMutex;` `std::function<void()> updateWooferFilters, updateSubsonicFilter, updateBassPunch, updateAux1ToneFilters;` `std::function<std::array<float,3>()> meters;` (in, aux1, aux2 peak dB) `std::function<int()> chosenAux1, chosenAux2;` `std::vector<DeviceInfo> deviceList;`. And `class EngineControl final : public RouterControl { explicit EngineControl(EngineRefs); … };`

Semantics to preserve (copied from the current `/api/control` handler in `main.cpp`; read it before writing):
`setValue` clamps with `clampValue`, ignores non-finite, then: Crossover → store + `updateWooferFilters()`; WooferKneeQ/EqGain/EqFreq/EqQ → store, `wooferCurveProfile=4` (custom) for the three EQ ones as the handler does, `updateWooferFilters()`; WooferGain → `aux2GainDb` and `aux2Muted=false`; Aux1Gain → store and `aux1Muted=false`; Aux1Bass/Treble → store + `updateAux1ToneFilters()`; MasterGain → store; AntiRumbleFreq → store + `updateSubsonicFilter()`; BassBoost → store + `updateBassPunch()`; module controls → under `dspMutex`, call the one matching ModuleChain setter (`setCompressor` and `setDynamicBass` take all current values with the changed one replaced). `setToggle` stores absolutes (`Eq/DynBass/Comp/Convolver` under `dspMutex`; `AntiRumble` also `updateSubsonicFilter()`; `SatHp` → `updateWooferFilters()` if the handler does). `status()` reads atomics and, under `dspMutex`, the module getters.

- [ ] **Step 1: Write the failing tests** in `Test_EngineControl.cpp` (suite `EngineControl`). A fixture helper `struct Rig` owns the atomics (initialised to the defaults of `RouterSettings`), a `ModuleChain(48000.f)`, a mutex, counters incremented by the four `update*` lambdas, and an `EngineControl`. Tests:
  - `EngineControl.SetValueClampsToSpecRange`: `setValue(Ctl::Crossover, 5)` → `status().values[Crossover]==30` and `updateWooferFilters` counter == 1; `setValue(Ctl::MasterGain, 99)` → 6.
  - `EngineControl.IgnoresNonFiniteValues`: after `setValue(Ctl::CompRatio, NAN)` and `setValue(Ctl::Aux1Gain, INFINITY)` both snapshot values are unchanged and `modules.compRatio()` is finite.
  - `EngineControl.WooferGainUnmutesWoofer`: `setToggle(Toggle::Aux2Mute,true)`; `setValue(Ctl::WooferGain, 3)`; snapshot `aux2Muted==false`, value 3. Same shape for Aux1Gain/aux1Muted.
  - `EngineControl.ToneControlsRebuildFilters`: `setValue(Ctl::Aux1Bass, 4)` → `updateAux1ToneFilters` counter 1; `setValue(Ctl::BassBoost, 6)` → `updateBassPunch` 1; `setValue(Ctl::AntiRumbleFreq, 40)` → `updateSubsonicFilter` 1.
  - `EngineControl.ModuleControlsReachModuleChain`: set each of EqBand3, DynBassFreq, DynBassIntensity, CompThreshold, CompMakeup, ConvWetDry; compare against `modules` getters; also `setToggle(Toggle::Comp,false)` → `modules.compressorEnabled()==false`.
  - `EngineControl.CompressorSetterKeepsOtherFields`: change `CompAttack` only; threshold/ratio/release/makeup unchanged.
  - `EngineControl.StatusReportsMetersAndModuleState`: `meters` lambda returns `{-12,-20,-30}`; snapshot `meterIn==-12`, `meterAux1==-20`, `meterAux2==-30`, `meterCompGr<=0`.
  - `EngineControl.ConcurrentSetAndStatusIsSafe` (Review Focus 1): 4 threads for 200 ms call `setValue` with random values over every Ctl and `status()`; afterwards every snapshot value is within `spec` min/max and the test finishes (no deadlock).
  - `RouterControlSnapshot.SnapshotAccessorsMatchFields`: build a `Snapshot` by hand; `snapshotValue(s, Ctl::Crossover)` returns `values[...]`; `snapshotToggle(s, Toggle::Phase)` returns `phaseInvert`.
- [ ] **Step 2: Run to verify failure.** Run: `BUILD`. Expected: compile error, headers not found.
- [ ] **Step 3: Implement** `RouterControl.hpp` as specified, and `EngineControl.hpp/.cpp` with `status`, `setValue`, `setToggle` only; the other interface methods are left to Task 3, so `EngineControl` is declared `final` there once complete — until then give them `{}`-less pure overrides that `assert(false)`-free stubs (`throw std::logic_error("Task 3")`), which tests in this task do not call.
- [ ] **Step 4: Run tests.** Run: `BUILD` then `TESTS`. Expected: the 9 new tests PASS, 0 fail overall.
- [ ] **Step 5: Commit**
```bash
git add tools/aux_router/RouterControl.hpp tools/aux_router/EngineControl.* tests/unit/Test_EngineControl.cpp CMakeLists.txt
git commit -m "feat(aux-router): RouterControl interface and EngineControl for values, toggles and modules"
```

---

### Task 3: EngineControl routing, woofer, presets, solo, reset and devices

**Files:**
- Modify: `tools/aux_router/EngineControl.cpp`, `tests/unit/Test_EngineControl.cpp`

**Interfaces:**
- Consumes: Task 2 `EngineRefs`, `EngineControl`.
- Produces: working `setRoutingMode(int)` (clamp 0..4: 0 Dual Split, 1 Split Stereo, 2 2.1 Blend, 3 Solo Woofer, 4 Solo Satellites), `setWooferSlope(int)` (2/4/8 only, others ignored; also `updateWooferFilters()`), `setWooferProfile(int)` (clamp 0..4; presets 0 Flat gain 0; 1 Harman gain 6 / 75 Hz / Q 0.707; 2 Punch 8 / 60 / 1.2; 3 Deep Sub 9 / 42 / 1.0; 4 custom keeps current EQ; then `updateWooferFilters()`), `setConvolverProfile(int)` (0..3 under lock), `loadEqPreset(string)` (`flat|master|bass|clarity|club`; unknown → flat, like `ModuleChain::loadEqPreset`), `solo(1|2)` (soloAux1: aux1 unmuted + aux2 muted; soloAux2 mirrored), `unmuteAll()`, `reset()`, `devices()` (returns `deviceList`), `selectDevices(a1,a2)`.
  - `reset()` restores exactly the handler's reset block: aux2 gain 6, bassBoost 0, satHpBypass true, crossover 100, slope 4, kneeQ 0.7071, profile 1 with EQ 6 dB/75 Hz/0.707, antiRumble active at 30 Hz, phase false, both unmuted, `modules.restoreDefaults()`; then calls all four `update*` lambdas. It does not touch aux1 gain/tone, master gain, routing mode, test tone (as today).
  - `selectDevices`: ignores indices outside `1..deviceList.size()`; otherwise stores `targetAux1/2` and sets `reconfigRequested`.

- [ ] **Step 1: Write the failing tests** (suite `EngineControl`):
  - `EngineControl.RoutingModeClampsToFiveModes`: `setRoutingMode(9)` → 4, `(-3)` → 0.
  - `EngineControl.SlopeAcceptsOnlyValidOrders`: `setWooferSlope(8)` ok, then `setWooferSlope(3)` leaves 8; `updateWooferFilters` counter increments only on the valid call.
  - `EngineControl.WooferProfilesLoadPresetEq`: profile 3 → values `WooferEqGain==9`, `WooferEqFreq==42`, `WooferEqQ==1.0`; profile 0 → gain 0; profile 4 keeps the previous EQ values.
  - `EngineControl.SoloAndUnmuteAll`: `solo(1)` → `aux1Muted==false, aux2Muted==true`; `solo(2)` mirrored; `unmuteAll()` clears both.
  - `EngineControl.EqPresetLoadsBandsAndUnknownIsFlat`: `loadEqPreset("club")` → band0 `6.0`, band9 `4.5`; `loadEqPreset("nonsense")` → all 0.
  - `EngineControl.ResetRestoresDefaultsAndModules`: scramble ~12 controls and toggles (including `CompRatio`, `EqBand2`, `Convolver` on, slope 8, mutes, phase), call `reset()`; snapshot equals spec defaults for the value controls it resets, `wooferSlopeOrder==4`, `satHpBypass`, `antiRumbleActive`, `!phaseInvert`, mutes false, `modules.compRatio()==3`, band2 0, convolver off; master gain and routing mode untouched; all four update counters incremented.
  - `EngineControl.SelectDevicesValidatesIndices`: with 2 devices, `selectDevices(1,2)` sets targets 1/2 and `reconfigRequested`; `selectDevices(0,2)` and `(1,3)` change nothing; `selectDevices(2,2)` is accepted (same device on both is allowed, as the console path allows).
- [ ] **Step 2: Run to verify failure.** Run: `BUILD` then `TESTS`. Expected: the 7 new tests FAIL with `std::logic_error` "Task 3" (the Task 2 stubs).
- [ ] **Step 3: Implement the methods** per the semantics above, moving each line from the handler (do not retype from memory; read `/api/control`, `soloAux1/soloAux2/unmuteAll`, `wooferProfile` and the `reset` block in `main.cpp`).
- [ ] **Step 4: Run tests.** Run: `TESTS`. Expected: all pass, 0 fail.
- [ ] **Step 5: Commit**
```bash
git add tools/aux_router/EngineControl.cpp tests/unit/Test_EngineControl.cpp
git commit -m "feat(aux-router): EngineControl routing, woofer profiles, presets, solo, reset and device selection"
```

---

### Task 4: Move `main.cpp` onto EngineControl; delete HTTP, Edge launch and the page

**Files:**
- Modify: `tools/aux_router/main.cpp`, `CMakeLists.txt`, `maxxdsp-rust/src/main.rs:21`
- Move: `tools/aux_router/web/index.html` → `maxxdsp-rust/web/index.html` (`git mv`)
- Delete: `tools/aux_router/HttpServer.hpp`, `tools/aux_router/QueryParam.hpp`, `tests/unit/Test_QueryParam.cpp` (and its `CMakeLists.txt` line); drop `ws2_32` from `maxxdsp_aux_router` if nothing else needs it.

**Interfaces:**
- Consumes: `EngineRefs`, `EngineControl` (Tasks 2–3).
- Produces in `main.cpp`: `EngineControl control(EngineRefs{...})` built after the lambdas it needs exist; a lambda `bool tick()` containing, moved out of the console loop unchanged, the `--seconds` check (returns false), the 250 ms autosave poll, and the `reconfigRequested` handling; the console loop calls `tick()` and keeps its hotkeys/dashboard; a `--settings <path>` flag overriding `settingsPath` (default unchanged); `--port` is removed from parsing and `--help`; the `Web URL`/`App Window` dashboard lines are removed.

- [ ] **Step 1: Capture the baseline.** Run `BUILD`, `TESTS`; record the count. Run `maxxdsp_aux_router.exe --no-gui --seconds 3 --no-switch-default --settings <scratchpad>/s0.json`. Expected: exit 0, "MaxxDSP stopped cleanly", `s0.json` exists (this flag does not exist yet: do Step 2 first, then this run is the baseline for later tasks).
- [ ] **Step 2: Add `--settings <path>`** to flag parsing and `--help`; `settingsPath` uses it when given. Build. Expected: the run in Step 1 now works and writes `s0.json`.
- [ ] **Step 3: Move the handler bodies one group at a time into `EngineControl` use**: construct `EngineRefs` from the existing atomics/lambdas; for `meters` return `{meterIn.peakDb(), meterAux1.peakDb(), meterAux2.peakDb()}`; `chosenAux1/2` return the existing variables; `deviceList` is built from `physicalIndices`/`allDevices` (same names the old `/api/devices` produced, via the existing `wideToUtf8`). After the construction, the `/api/*` handlers have no remaining callers.
- [ ] **Step 4: Delete** `server.start(...)`/`server.stop()`, the handler lambda, `loadWebUiHtml`, the Edge `ShellExecuteW`, `HttpServer.hpp` and `QueryParam.hpp` includes, the `--port` flag, and the two files plus the test file and CMake lines. Move the page with `git mv` and change the `include_str!` path in `maxxdsp-rust/src/main.rs:21` to `../web/index.html`.
- [ ] **Step 5: Run everything.** Run: `BUILD`, `TESTS`, `cd maxxdsp-rust && cargo test`, and the Step 1 run. Expected: C++ tests pass (59 − QueryParam/ControlRequest tests + new), Rust `7 passed`, the router exits 0 after 3 s, `s0.json` written, and `grep -rn "HttpServer\|QueryParam\|localhost" tools/ src/` prints nothing.
- [ ] **Step 6: Commit**
```bash
git add -A tools/aux_router maxxdsp-rust/src maxxdsp-rust/web tests CMakeLists.txt
git commit -m "refactor(aux-router): control logic behind EngineControl; remove HTTP server, Edge launch and web page"
```

---

### Task 5: Window skeleton, manifest, GUI main loop and clean shutdown

**Files:**
- Create: `tools/aux_router/ControlWindow.hpp`, `tools/aux_router/ControlWindow.cpp`, `tools/aux_router/aux_router.manifest`
- Modify: `tools/aux_router/main.cpp`, `CMakeLists.txt` (add `ControlWindow.cpp`, the manifest as a target source, link `comctl32 user32 gdi32`)

**Interfaces:**
- Consumes: `RouterControl`, `Snapshot`, `meterFraction`, `scaleDpi`.
- Produces: `struct WindowOptions { bool smoke = false; int dpiOverride = 0; };` `int runControlWindow(RouterControl& rc, std::function<bool()> onTick, const WindowOptions& opt = {})` — creates the window titled `MaxxDSP`, runs the message loop, returns 0 when the window closes or `onTick` returns false (it posts `WM_CLOSE` itself). Internals this task defines for later tasks: a 50 ms `SetTimer` that calls `onTick` then `refresh(const Snapshot&)`; header with four owner-drawn meters (In, AUX 1, AUX 2, Comp GR as a dB label) using `meterFraction`; a tab control with empty pages Routing / EQ / Dynamic Bass / Compressor / Convolver; `int dpi()` (override or `GetDpiForWindow`); `int px(int)` = `scaleDpi(px, dpi())`; a re-invocable `buildLayout()` called on creation and on `WM_DPICHANGED` (resizes the window to the suggested rect); `WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX` (fixed size), double-buffered meter painting (no flicker).
- main.cpp: GUI mode is the default; `--no-gui` uses the console loop; `--console` keeps the console window visible in GUI mode; otherwise `ShowWindow(GetConsoleWindow(), SW_HIDE)` before the window opens. GUI mode calls `runControlWindow(control, tick)` instead of the console `while(running)` loop; when it returns, the existing shutdown tail runs unchanged (final save, stop clients, restore the Windows default device). `SetConsoleCtrlHandler` still works for Ctrl+C in `--console`.

- [ ] **Step 1: Failing check.** Run: `maxxdsp_aux_router.exe --seconds 4 --no-switch-default --settings <scratchpad>/s1.json` while polling `powershell -c "(Get-Process maxxdsp_aux_router).MainWindowTitle"` after 2 s. Expected now: an empty title (no window).
- [ ] **Step 2: Implement** the manifest (`asmv3` with `Microsoft.Windows.Common-Controls` 6.0.0.0, `dpiAwareness` `PerMonitorV2`, `dpiAware` `true/pm`), `ControlWindow` per Interfaces (register window class, `InitCommonControlsEx` with `ICC_BAR_CLASSES|ICC_TAB_CLASSES|ICC_STANDARD_CLASSES`, create the Segoe UI 9 pt font scaled with `px`, destroy it in `WM_DESTROY`), and the `main.cpp` GUI branch.
- [ ] **Step 3: Verify.** Run: build; repeat Step 1. Expected: title `MaxxDSP` printed at 2 s, the process exits 0 by itself at 4 s, the console log (run once with `--console`) ends with `MaxxDSP stopped cleanly`, `s1.json` exists, and `TESTS` still all pass.
- [ ] **Step 4: Verify close path.** Run with `--console`, close the window with `powershell -c "(Get-Process maxxdsp_aux_router).CloseMainWindow()"`. Expected: console shows `Windows default audio endpoint restored` (or the no-switch variant when `--no-switch-default`), exit 0.
- [ ] **Step 5: Commit**
```bash
git add tools/aux_router/ControlWindow.* tools/aux_router/aux_router.manifest tools/aux_router/main.cpp CMakeLists.txt
git commit -m "feat(aux-router): native control window skeleton with meters, DPI awareness and clean shutdown"
```

---

### Task 6: Routing tab (mode, crossover, woofer, AUX 1 tone, gains, switches)

**Files:**
- Modify: `tools/aux_router/ControlWindow.cpp`

**Interfaces:**
- Consumes: Task 5 window internals; `spec(Ctl)`, `formatValue`, `sliderMax`, `sliderPos`, `valueFromPos`; `RouterControl::setValue/setToggle/setRoutingMode/setWooferSlope/setWooferProfile/solo/unmuteAll`.
- Produces: a generic `addSlider(page, Ctl, x, y, w)` (label from `spec().label`, trackbar `TBM_SETRANGEMAX = sliderMax`, value label updated with `formatValue`), `addCheck(page, Toggle, text, x, y)`, `addCombo(page, id, items, x, y, w)`; a control registry `std::map<int /*ctrl id*/, Binding>` keyed by `Ctl` or `Toggle` used by `refresh` and by the smoke driver (Task 10); `HWND findControl(Ctl)` / `findControl(Toggle)` on the window class for the driver. Control IDs: `1000 + int(Ctl)` for sliders, `2000 + int(Toggle)` for checks, `3000+` for combos/buttons.
- Content (Routing tab): Routing mode combo (Dual Split, Split Stereo, 2.1 Blend, Solo Woofer, Solo Satellites); Slope combo (12 / 24 / 48 dB/oct ↔ 2/4/8); Woofer curve combo (Harman Cinema=1, Punch Slam=2, Deep Sub 808=3, Studio Flat=0, Custom=4); sliders Crossover, WooferKneeQ, WooferEqGain/Freq/Q, WooferGain, Aux1Gain, Aux1Bass, Aux1Treble, MasterGain, AntiRumbleFreq, BassBoost; checks Mute AUX 1, Mute AUX 2, Satellites high-pass, Phase invert, Test tone, Anti-rumble; buttons Solo AUX 1, Solo AUX 2, Unmute all.
- Rules: user edits call the setter immediately (`WM_HSCROLL` → `setValue(id, valueFromPos(...))`); `refresh` writes a slider/combo/check only if it differs from the snapshot and the control is not being dragged (track `TB_THUMBTRACK` start/end) or focused-with-capture; no `setValue` call is made from `refresh` (no feedback loop).

- [ ] **Step 1: Failing check.** Run: `--seconds 4` and `powershell` enumerating child windows is awkward; instead extend the Task 10 smoke later. For now write the failing check as a build-time assertion: in `ControlWindow.cpp` add a debug-only `static_assert`-free runtime `assert` run by `--ui-smoke` is not yet available, so this task's red/green is visual-by-evidence: run `--seconds 6 --console`, take `powershell` screenshot via `Add-Type System.Drawing` `CopyFromScreen` of the window rect to `<scratchpad>/routing-before.png`; Read it. Expected: tab body empty.
- [ ] **Step 2: Implement** the generic helpers and the Routing page with the content above, laid out in a two-column grid (left: mode/devices row placeholder for Task 9, crossover and woofer; right: AUX 1 tone and gains; bottom row: checks and buttons), all coordinates through `px()`.
- [ ] **Step 3: Verify.** Run: build, `--seconds 6 --console`, screenshot again to `<scratchpad>/routing-after.png`, Read it. Expected: all listed controls visible, nothing clipped at 100% DPI; dragging a slider by hand (or `TBM_SETPOS` + `WM_HSCROLL` via PowerShell `SendMessage`) changes the console-visible state, and `TESTS` still pass.
- [ ] **Step 4: Commit**
```bash
git add tools/aux_router/ControlWindow.cpp
git commit -m "feat(aux-router): Routing tab with crossover, woofer shaping, AUX 1 tone, gains and switches"
```

---

### Task 7: EQ and Dynamic Bass tabs

**Files:**
- Modify: `tools/aux_router/ControlWindow.cpp`

**Interfaces:**
- Consumes: Task 6 `addSlider/addCheck/addCombo`, registry; `RouterControl::loadEqPreset`, `setToggle(Toggle::Eq|DynBass)`.
- Produces: EQ page — check "EQ enabled", ten vertical trackbars `eqBand(0..9)` (`TBS_VERT`, labelled 31 Hz … 16k, +15 at top: map inverted via `sliderMax - pos`), value labels, preset buttons Flat / Studio Master / Bass Punch / Vocal Clarity / Electronic Club (ids `master|bass|clarity|club|flat`). Dynamic Bass page — check "Dynamic Bass enabled", sliders `DynBassFreq`, `DynBassIntensity`, a quick button "Studio Punch (80 Hz + 45 %)" calling `setValue(DynBassFreq,80)` and `setValue(DynBassIntensity,0.45f)`.
- Vertical sliders must use the same `valueFromPos/sliderPos` with inversion handled in one helper `posForTrackbar(Ctl, float)` / `valueFromTrackbar(Ctl, int)`; add it to `ControlSpec.hpp` with a test.

- [ ] **Step 1: Write the failing test** `ControlSpec.VerticalMappingIsInverted` in `Test_ControlSpec.cpp`: `trackbarPosVertical(Ctl::EqBand0, +15) == 0`, `(…, -15) == sliderMax`, and `valueFromTrackbarVertical(c, trackbarPosVertical(c, v))` round-trips for `v ∈ {-15, -0.5, 0, 7.5, 15}`.
- [ ] **Step 2: Run to verify failure.** Run: `BUILD`. Expected: compile error, functions undefined.
- [ ] **Step 3: Implement** both helpers in `ControlSpec.hpp`, then the two pages in `ControlWindow.cpp`.
- [ ] **Step 4: Verify.** Run: `TESTS` (all pass), build, `--seconds 6 --console`, screenshot the EQ tab (select with `TCM_SETCURSEL` + `TCN_SELCHANGE` via a one-off PowerShell `SendMessage`, or click it) to `<scratchpad>/eq.png` and Read it. Expected: ten bands in a row with labels, five preset buttons, nothing clipped.
- [ ] **Step 5: Commit**
```bash
git add tools/aux_router/ControlWindow.cpp tools/aux_router/ControlSpec.hpp tests/unit/Test_ControlSpec.cpp
git commit -m "feat(aux-router): EQ and Dynamic Bass tabs"
```

---

### Task 8: Compressor and Convolver tabs

**Files:**
- Modify: `tools/aux_router/ControlWindow.cpp`

**Interfaces:**
- Consumes: Task 6 helpers; `setToggle(Toggle::Comp|Convolver)`, `setConvolverProfile`.
- Produces: Compressor page — check "Compressor enabled"; sliders CompThreshold, CompRatio, CompAttack, CompRelease, CompMakeup; a gain-reduction readout (reuses the header value); preset buttons with the page's exact values: **Mix Glue** threshold −14, ratio 2.5, attack 30, release 100, makeup 1.8; **Punchy Slam** −18, 4.0, 10, 150, 3.5; **Gentle Leveler** −10, 1.8, 40, 200, 1.0 (each preset = five `setValue` calls). Convolver page — check "Convolver enabled", profile radio group/combo: 0 Neutral Reference, 1 Warm Studio Room, 2 Cinema Spatial Space, 3 Subwoofer Room Match; slider ConvWetDry.
- To keep the preset values testable, add `struct CompPreset { const char* name; float threshold, ratio, attack, release, makeup; }; constexpr std::array<CompPreset,3> kCompPresets` to `ControlSpec.hpp`.

- [ ] **Step 1: Write the failing test** `ControlSpec.CompPresetsStayInsideRanges`: every preset value of every preset is within `spec(Ctl::CompThreshold|CompRatio|CompAttack|CompRelease|CompMakeup)` min/max; names equal `"Mix Glue"`, `"Punchy Slam"`, `"Gentle Leveler"`; `kCompPresets[1].makeup == 3.5f`.
- [ ] **Step 2: Run to verify failure.** Run: `BUILD`. Expected: compile error, `kCompPresets` undefined.
- [ ] **Step 3: Implement** the table and the two pages.
- [ ] **Step 4: Verify.** Run: `TESTS` (all pass); build; screenshot both tabs as in Task 7 to `<scratchpad>/comp.png`, `conv.png`, Read them. Expected: controls present, unclipped; header Comp GR changes when compressor is engaged with a low threshold (set via the slider while audio plays; if no audio is playing, state that this was not observed).
- [ ] **Step 5: Commit**
```bash
git add tools/aux_router/ControlWindow.cpp tools/aux_router/ControlSpec.hpp tests/unit/Test_ControlSpec.cpp
git commit -m "feat(aux-router): Compressor and Convolver tabs with presets"
```

---

### Task 9: Output-device pickers and Reset Defaults

**Files:**
- Modify: `tools/aux_router/ControlWindow.cpp`

**Interfaces:**
- Consumes: `RouterControl::devices()`, `selectDevices(int,int)`, `reset()`, `Snapshot::aux1Idx/aux2Idx`.
- Produces: on the Routing tab, two combos "AUX 1 out" and "AUX 2 out" filled once at creation from `devices()` (item text = name, plus " (default)" when `isDefault`); selecting in either calls `selectDevices(combo1+1, combo2+1)` using the other combo's current selection; `refresh` keeps the combos on `aux1Idx/aux2Idx` (reverts if the engine rejected the choice); a "Reset defaults" button calling `reset()` after a `MessageBox` Yes/No confirmation (`MB_YESNO|MB_ICONQUESTION`; smoke mode skips the box).

- [ ] **Step 1: Failing check.** Run: `--seconds 6 --console`; screenshot. Expected: no device combos or Reset button.
- [ ] **Step 2: Implement** the combos, button and the reconfigure behaviour (engine side already exists via `tick()`).
- [ ] **Step 3: Verify.** Run: build; screenshot Routing tab. Expected: both combos list the PC's outputs with the current ones selected; with one physical output only, selecting it for both produces `Hardware Switched to AUX 1: [1] | AUX 2: [1]` in the `--console` log and audio continues (state plainly that two-different-device switching could not be tried on this PC). `TESTS` pass.
- [ ] **Step 4: Commit**
```bash
git add tools/aux_router/ControlWindow.cpp
git commit -m "feat(aux-router): output device pickers and Reset defaults"
```

---

### Task 10: `--ui-smoke` end-to-end mode

**Files:**
- Modify: `tools/aux_router/ControlWindow.cpp`, `tools/aux_router/ControlWindow.hpp`, `tools/aux_router/main.cpp`

**Interfaces:**
- Consumes: control registry and `findControl` (Task 6), `RouterControl::status()`, `Snapshot`, `snapshotValue`, `snapshotToggle`.
- Produces: `--ui-smoke` flag (implies `--no-switch-default` is NOT forced; `--settings` should be passed by the caller); `WindowOptions::smoke = true` makes `runControlWindow` run `int runSmoke(HWND, RouterControl&)` after the first layout and return its result as the process exit code, then close the window through the normal shutdown path. `runSmoke` does, and prints `SMOKE OK: <n> checks` or `SMOKE FAIL: <what>` per failure:
  1. For every `Ctl`: `findControl(c)` is non-null (dead-control check); set the trackbar to a position different from the default via `TBM_SETPOS` + `WM_HSCROLL(SB_THUMBPOSITION)`; wait one tick; assert `snapshotValue(status(), c)` is within `step` of `valueFromPos(pos)`.
  2. For every `Toggle`: `findControl(t)` non-null; flip with `BM_CLICK`; assert the snapshot toggle flipped; flip back.
  3. Routing mode combo → each of 0..4 read back; slope combo 2/4/8; woofer-curve combo 0..4 (profile 3 ⇒ `WooferEqFreq==42`); EQ preset button "Electronic Club" ⇒ band0 `6.0`; each compressor preset button ⇒ its preset values; convolver profile combo 0..3; Solo/Unmute buttons; Reset button ⇒ defaults.
  4. Clipping check at DPI 96, 120, 144, 192 (calls `buildLayout()` with `dpiOverride` each time): every child window rectangle lies inside the client rectangle of its parent page, and the window's own client rect is inside the monitor work area scaled (skip the work-area test when the monitor is smaller).
  5. Returns 0 only if there were no failures.

- [ ] **Step 1: Failing check.** Run: `maxxdsp_aux_router.exe --ui-smoke --settings <scratchpad>/smoke.json --no-switch-default`. Expected: unknown flag/ignored, process keeps running (kill it); no `SMOKE OK`.
- [ ] **Step 2: Implement** `--ui-smoke` flag parsing, `runSmoke` and the check helpers (one small lambda per check family; failures are collected, not fatal).
- [ ] **Step 3: Verify.** Run: build; `maxxdsp_aux_router.exe --ui-smoke --settings <scratchpad>/smoke.json --no-switch-default --console; echo exit=$?`. Expected: `SMOKE OK: <n> checks` with n ≥ 60, `exit=0`, and the log shows the clean-stop lines; `grep crossoverFreq <scratchpad>/smoke.json` shows a value saved by the smoke run (final save on close works).
- [ ] **Step 4: Prove the smoke can fail.** Temporarily make one `setValue` branch in `EngineControl` a no-op (e.g. `Ctl::Aux1Treble`), rebuild, rerun the smoke. Expected: `SMOKE FAIL` naming that control and a non-zero exit; revert the change and rerun to `SMOKE OK`.
- [ ] **Step 5: Commit**
```bash
git add tools/aux_router/ControlWindow.* tools/aux_router/main.cpp
git commit -m "feat(aux-router): --ui-smoke end-to-end check driving every control through the window"
```

---

### Task 11: Docs and full verification

**Files:**
- Modify: `README.md` / any doc that mentions the web UI, `--port` or `http://localhost` (find with `grep -rn "localhost\|--port\|web UI\|Web URL" --include=*.md .`)

**Interfaces:**
- Consumes: everything above.
- Produces: docs that describe the native window, `--no-gui`, `--console`, `--settings`, `--ui-smoke`; a note that the Rust simulator's page is an unsupported demo.

- [ ] **Step 1: Update docs** found by the grep; mention the removal of the HTTP API.
- [ ] **Step 2: Full verification.** Run: fresh `BUILD`; `TESTS`; `cd maxxdsp-rust && cargo test`; `--ui-smoke` as in Task 10; `--no-gui --seconds 3 --settings <scratchpad>/s2.json`. Expected: no warnings in `maxxdsp_aux_router` files, all C++ tests pass, `7 passed`, `SMOKE OK`, headless run exits 0.
- [ ] **Step 3: Commit**
```bash
git add -A README.md docs
git commit -m "docs: native controller replaces the web UI"
```

---

## Self-Review

- **Spec coverage:** window controlling every page control (Tasks 6–9: routing mode, crossover, woofer, AUX 1 tone, gains, mutes/solo/phase/test tone, EQ + presets, Dynamic Bass, Compressor + presets, Convolver, devices, Reset); live meters (Task 5); no browser/port/HTML (Task 4); ranges single-sourced (Task 1, tested against `ModuleChain`); settings still save (autosave in `tick`, Tasks 4–5, verified Tasks 5/10); `--no-gui` (Tasks 4, 11); `--console` (Task 5); close = Ctrl+C path (Task 5); `--ui-smoke` (Task 10); Rust page move and `include_str!` (Task 4); DPI (Tasks 1, 5, 10). Spec's `RouterControl` fake for formatting helpers is replaced by pure helpers in `ControlSpec.hpp` plus `EngineControl` tested on real atomics, which covers more.
- **Type consistency:** `Ctl`, `Toggle`, `Snapshot`, `DeviceInfo`, `EngineRefs`, `RouterControl` method names are identical in Tasks 2, 3, 5, 6, 9, 10. `runControlWindow` signature is defined in Task 5 and used in Tasks 4/5/10 with `WindowOptions`. Task 4 creates `tick()` before Task 5 consumes it.
- **Calls made in this plan (mine):** `setValue` for the three woofer EQ controls switches the curve to Custom (4) as the old handler did; a window-owned `--settings` flag is added so the smoke run never touches real settings; the device reconfigure runs on the UI thread inside `tick()` and briefly pauses audio, as it already did on the console thread; `bassBoostFreq` is not exposed in the window (it was never on the page); the page's dead woofer-volume knob bug is not carried over because the window calls the setter directly.
