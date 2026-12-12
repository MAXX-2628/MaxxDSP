# AUX Router DSP Modules Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make the C++ `maxxdsp_aux_router` run the EQ, Dynamic Bass, Compressor and Convolver on real audio, controlled from the existing web UI, with settings that survive a restart.

**Architecture:** A header-only `ModuleChain` owns the per-channel module instances and exposes per-sample methods; `main.cpp` calls it at three points in the existing audio loop. The control/status JSON uses the field names the Rust server already uses, so `index.html` is unchanged. A header-only `RouterSettings` persists user parameters to `%APPDATA%\MaxxDSP\aux_router.json`.

**Tech Stack:** C++20, CMake + Ninja + MSVC, the repo's own test framework (`tests/framework/TestFramework.hpp`: `TEST`, `EXPECT_TRUE/EQ/NEAR`, `ASSERT_TRUE`), WASAPI (existing).

**Spec:** `docs/superpowers/specs/2026-12-12-aux-router-dsp-modules-design.md`

## Global Constraints

- Real-time audio thread: no allocation and no blocking beyond the existing `dspMutex` (`std::mutex` in `tools/aux_router/main.cpp`).
- The four modules are mono, per-sample classes; stereo needs one instance per channel.
- `tools/aux_router/web/index.html` must keep working with both the C++ router and the Rust server. Do not edit it.
- Master rate follows the capture device; modules take `sampleRate` in their constructors.
- Existing tests (28 C++, 7 Rust) must keep passing.
- Defaults (first launch): crossover 100 Hz 24 dB/oct, subsonic 30 Hz; EQ enabled, all bands 0 dB; Dynamic Bass enabled, 0.45 intensity, 75 Hz; Compressor enabled, -16 dB threshold, 3:1, 12 ms attack, 140 ms release, +2.5 dB makeup, 6 dB knee; Convolver bypassed, profile 0, 0.20 wet; limiter -0.1 dB ceiling, 90 ms (AUX 1) / 150 ms (AUX 2) release.
- Clamp ranges (the UI knob ranges): EQ band gain -15..15 dB; Dynamic Bass intensity 0..1, frequency 40..160 Hz; compressor threshold -40..0 dB, ratio 1..10, attack 0.5..50 ms, release 20..500 ms, makeup 0..18 dB; convolver profile 0..3, wet/dry 0..1.
- Build/test commands (the repo's `build/` is stale; use a build dir outside the repo). From a "x64 Native Tools Command Prompt for VS 2022":
  `cmake -S . -B %TEMP%\maxxdsp-build -G Ninja -DCMAKE_BUILD_TYPE=Release` once, then `cmake --build %TEMP%\maxxdsp-build` and `%TEMP%\maxxdsp-build\maxxdsp_tests.exe`. Referred to below as **BUILD** and **TESTS**.
- Commit only the files a task names (`git add -- <paths>`); the working tree has other uncommitted changes that are not part of this plan. End commit messages with `Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>`.

## Review Focus

1. A module toggled on/off while audio is flowing must not produce NaN/inf or a huge spike (Task 2 test).
2. A settings file that is missing, empty, truncated, non-JSON, or from another version (unknown or missing keys) must fall back to defaults per field without crashing (Task 3 tests).
3. Out-of-range or non-numeric control values (`compRatio=abc`, `eqBand3=99`) must be clamped or answered with HTTP 400, never crash or produce NaN (Task 2 clamp test, Task 4 step 6).
4. Silence, a hard-panned signal, and DC into the linked stereo compressor must give finite output; the quiet channel must keep its level relationship (Task 1 tests).
5. Loud full-scale input with every module enabled must stay finite and the chain must run faster than real time (Task 2 tests).

---

### Task 1: Linked stereo compression

**Files:**
- Modify: `src/dsp/Compressor.hpp`
- Test: `tests/dsp/Test_MasteringExtensions.cpp`

**Interfaces:**
- Produces: `void Compressor::processStereo(float& l, float& r) noexcept` in `maxxdsp::dsp::Compressor`. One envelope, detected on `max(|l|,|r|)`; the same gain is applied to both samples. Honors `m_enabled` (disabled: both unchanged, `getGainReductionDb()` is 0) and updates `getGainReductionDb()`.

- [ ] **Step 1: Write failing tests** in `Test_MasteringExtensions.cpp`, suite `Compressor`:
  - `LinkedStereoKeepsChannelRatio`: configure(-20, 4, 1, 50, 6, 0); feed 4000 samples of `l = 0.8*sin`, `r = 0.2*sin` (440 Hz, 48 kHz) through `processStereo`; after the first 2000 samples, `EXPECT_NEAR(|r|max/|l|max, 0.25f, 0.01f)` over the last 2000.
  - `LinkedStereoSilenceAndDcAreFinite`: 4800 samples of `(0,0)` then 4800 of `(0.5,0.5)`; `EXPECT_TRUE(std::isfinite(...))` on every output; `getGainReductionDb() <= 0`.
  - `LinkedStereoDisabledIsPassthrough`: `setEnabled(false)`, `(0.7,-0.3)` returns unchanged and `getGainReductionDb()` is 0.
- [ ] **Step 2: Run TESTS**; expect compile failure (`processStereo` missing).
- [ ] **Step 3: Implement `processStereo`** by extracting the envelope/gain-computer body of `processSample` into a private helper that takes the detector level and returns the linear gain, so mono and stereo share one implementation (no duplicated knee math).
- [ ] **Step 4: BUILD and run TESTS**; expect all pass, including the 3 new ones and the existing `MasteringExtensions.CompressorGainReduction`.
- [ ] **Step 5: Commit** `src/dsp/Compressor.hpp tests/dsp/Test_MasteringExtensions.cpp` — "feat(dsp): add stereo-linked compressor processing".

---

### Task 2: ModuleChain

**Files:**
- Create: `src/routing/ModuleChain.hpp`
- Create: `tests/unit/Test_ModuleChain.cpp`
- Modify: `CMakeLists.txt` (add `tests/unit/Test_ModuleChain.cpp` to `maxxdsp_tests`)

**Interfaces:**
- Consumes: `ParametricEq`, `DynamicBass`, `Convolver`, `Compressor::processStereo` (Task 1) from `src/dsp/`.
- Produces `maxxdsp::routing::ModuleChain` (header-only, include the four dsp headers by relative path like `src/routing/*.hpp` do):
  - `explicit ModuleChain(float sampleRate)` — applies the Global Constraints defaults.
  - EQ: `void setEqEnabled(bool)`, `bool eqEnabled() const`, `void setEqBandGain(size_t band, float db)` (clamped, ignores band >= 10), `float eqBandGain(size_t band) const`, `void loadEqPreset(std::string_view id)` (`"flat"|"master"|"bass"|"clarity"|"club"` → `ParametricEq::loadPreset` names `"Studio Master"|"Bass Punch"|"Vocal Clarity"|"Electronic Club"`, anything else flat; applies to both channels).
  - Dynamic Bass: `setDynamicBassEnabled(bool)`, `setDynamicBass(float freqHz, float intensity)` (clamped), getters `dynamicBassEnabled()`, `dynamicBassFreq()`, `dynamicBassIntensity()`.
  - Convolver: `setConvolverEnabled(bool)`, `setConvolverProfile(int)`, `setConvolverWetDry(float)` (clamped), getters `convolverEnabled()`, `convolverProfile()`, `convolverWetDry()`.
  - Compressor: `setCompressorEnabled(bool)`, `setCompressor(float thresholdDb, float ratio, float attackMs, float releaseMs, float makeupDb)` (clamped; knee fixed 6 dB), getters `compressorEnabled()`, `compThreshold()`, `compRatio()`, `compAttack()`, `compRelease()`, `compMakeup()`.
  - Processing (all `noexcept`, per sample): `void processInput(float& l, float& r)` (EQ → Dynamic Bass → Convolver, each channel its own instance); `void processAux1(float& l, float& r)` (linked compressor); `float processWoofer(float mono)` (second, separate compressor instance).
  - `float gainReductionDb() const noexcept` — the more negative of the two compressors' values.
  - Not thread-safe by itself; the router wraps calls in `dspMutex`.

- [ ] **Step 1: Write failing tests** in `tests/unit/Test_ModuleChain.cpp`, suite `ModuleChain`, add to CMake:
  - `DefaultsMatchSpec`: getters equal the Global Constraints defaults (EQ enabled & flat; bass 75 Hz/0.45/enabled; comp -16/3/12/140/2.5/enabled; convolver disabled/0/0.20).
  - `ModulesBypassedIsNearPassthrough`: disable all four, run a 1 kHz 0.5-amplitude sine through `processInput` + `processAux1`; output within 1e-4 of input.
  - `EqBoostRaisesTargetBand`: `setEqBandGain(5, +12)` (1 kHz band); RMS of a 1 kHz sine through `processInput` (EQ only enabled) is at least 3x the input RMS after settling 4800 samples.
  - `PresetMapsAndUnknownIsFlat`: `loadEqPreset("bass")` → `eqBandGain(0) == 5.0f`; `loadEqPreset("nonsense")` → all bands 0.
  - `ClampsOutOfRangeValues`: `setEqBandGain(3, 99)` → 15; `setCompressor(-100, 99, 0, 0, 99)` → -40, 10, 0.5, 20, 18; `setConvolverWetDry(5)` → 1; `setDynamicBass(500, 9)` → 160, 1.
  - `ToggleMidStreamStaysFinite` (Review Focus 1 & 5): 2 s of full-scale (amplitude 1.0) two-tone noise-free signal at 48 kHz stereo; every 4800 samples flip all four enable flags; every output sample `std::isfinite` and `|x| < 20`.
  - `CompressorReportsGainReduction`: 0.9-amplitude 100 Hz tone for 1 s through `processAux1`; `gainReductionDb() < -2`.
  - `RunsFasterThanRealTime` (Review Focus 5, the spec's CPU risk): enable all four modules incl. Convolver profile 1, process 48000 stereo frames through `processInput`, `processAux1`, `processWoofer`; time with `std::chrono::steady_clock`; print the measured ms; `EXPECT_TRUE(ms < 1000)`. If this fails in Debug, rerun in Release and record the number in the commit message.
- [ ] **Step 2: Run BUILD**; expect compile failure (header missing).
- [ ] **Step 3: Implement `ModuleChain`** in `src/routing/ModuleChain.hpp`. Hold two `ParametricEq`, two `DynamicBass`, two `Convolver` (L/R), two `Compressor` (AUX 1 linked, woofer). Keep the parameter values as plain members so getters need no module introspection; setters clamp, store, then push to every instance (`Convolver` profile/wet/enabled, `DynamicBass::setParameters`, `Compressor::configure(t, r, a, rel, 6.0f, makeup)`).
- [ ] **Step 4: BUILD and run TESTS**; expect all `ModuleChain.*` pass and existing suites still pass.
- [ ] **Step 5: Commit** `src/routing/ModuleChain.hpp tests/unit/Test_ModuleChain.cpp CMakeLists.txt` — "feat(routing): add ModuleChain (EQ, Dynamic Bass, Convolver, linked compressors)".

---

### Task 3: RouterSettings persistence

**Files:**
- Create: `tools/aux_router/RouterSettings.hpp`
- Create: `tests/unit/Test_RouterSettings.cpp`
- Modify: `CMakeLists.txt` (add the test file)

**Interfaces:**
- Produces `struct RouterSettings` (namespace `maxxdsp::tools`, header-only), every field default-initialised to the Global Constraints defaults and the existing router initial values (aux1GainDb 0, aux1BassDb 0, aux1TrebleDb 0, aux2GainDb 6, masterGainDb 0, bassBoostDb 0, bassBoostFreq 60, phaseInvert false, routingMode 0, satHpBypass true, wooferSlopeOrder 4, wooferKneeQ 0.7071, wooferCurveProfile 1, wooferEqGainDb 6, wooferEqFreq 75, wooferEqQ 0.7071, antiRumbleActive true, antiRumbleFreq 30, crossoverFreq 100):
  - fields for every value above plus `eqEnabled`, `std::array<float,10> eqBands`, `dynamicBassEnabled/Freq/Intensity`, `compEnabled/Threshold/Ratio/Attack/Release/Makeup`, `convolverEnabled/Profile/WetDry`. Mutes, test tone and device choice are deliberately **not** persisted.
  - `std::string toJson() const`
  - `static bool fromJson(const std::string& json, RouterSettings& out)` — returns false only when the text has no `{`; otherwise sets each field found and leaves the rest at defaults; values are not clamped here (the router's setters clamp).
  - `static std::filesystem::path defaultPath()` — `%APPDATA%\MaxxDSP\aux_router.json`, falling back to `./aux_router.json`.
  - `bool save(const std::filesystem::path&) const` — writes to `<path>.tmp` then renames over `path`; creates the directory; returns success.
  - `static bool load(const std::filesystem::path&, RouterSettings& out)` — false if the file is missing/unreadable.
  - Uses its own small `jsonNum/jsonBool` finders (do not touch `ProfileManager`).

- [ ] **Step 1: Write failing tests**, suite `RouterSettings`:
  - `DefaultsMatchUi`: default-constructed values equal the list above.
  - `RoundTrip`: set a non-default value in every field (including all 10 `eqBands`), `toJson` → `fromJson` into a fresh object, every field equal.
  - `SaveLoadFile`: `save` to a temp path, `load` back equal; no `.tmp` file left behind.
  - `MissingFileFallsBack` (Review Focus 2): `load` of a nonexistent path returns false and leaves `out` untouched.
  - `GarbageAndTruncatedFallBack` (Review Focus 2): `fromJson("")` false; `fromJson("not json")` false; `fromJson("{\"crossoverFreq\": 120, \"eqBands\": [1,2")` returns true, `crossoverFreq == 120`, every other field default, and does not crash.
  - `UnknownAndMissingKeys` (Review Focus 2): JSON with an unknown key and only `compRatio` set → `compRatio` applied, the rest default.
- [ ] **Step 2: BUILD**; expect compile failure.
- [ ] **Step 3: Implement `RouterSettings`** per the interface. `eqBands` serialises as a JSON array of 10 numbers; the parser reads up to 10 numbers after `"eqBands": [` and leaves missing ones at 0.
- [ ] **Step 4: BUILD and run TESTS**; expect `RouterSettings.*` pass.
- [ ] **Step 5: Commit** `tools/aux_router/RouterSettings.hpp tests/unit/Test_RouterSettings.cpp CMakeLists.txt` — "feat(aux-router): add RouterSettings JSON persistence".

---

### Task 4: Wire ModuleChain into the router

**Files:**
- Modify: `tools/aux_router/main.cpp`

**Interfaces:**
- Consumes: `ModuleChain` (Task 2).
- Produces: `/api/control` keys and `/api/status` fields exactly as listed in the spec's "Control and status contract". `/api/status` adds `eqEnabled`, `eqBands` (JSON array of 10), `dynamicBassEnabled`, `dynamicBassIntensity`, `dynamicBassFreq`, `compEnabled`, `compThreshold`, `compRatio`, `compAttack`, `compRelease`, `compMakeup`, `meterCompGr`, `convolverEnabled`, `convolverProfile`, `convolverWetDry`.

- [ ] **Step 1: Add** `#include "../../src/routing/ModuleChain.hpp"` and a `routing::ModuleChain modules(sampleRate);` constructed after `sampleRate` is final (next to the filter setup).
- [ ] **Step 2: Audio path.** In `processChunk` (already under `dspMutex`): inside the de-interleave loop call `modules.processInput(bufInL[f], bufInR[f])` after writing the raw samples (meterIn still reads the raw `inInterleaved`, so it stays pre-EQ); in the per-sample woofer/AUX 1 loop, call `modules.processAux1(satL, satR)` after the tone filters, and `monoBass = modules.processWoofer(monoBass)` after the woofer low-pass/EQ/subsonic/punch/phase stages, just before writing `bufWooferInterleaved`. The crossover calls stay on the (now processed) `bufInL/R`.
- [ ] **Step 3: Controls.** In the `/api/control` handler add parsing for each key in the spec's contract. Each calls the `ModuleChain` setter under `std::lock_guard<std::mutex> lk(dspMutex)`. Toggles flip the current state. `eqBand0..9` call `setEqBandGain(i, v)`; `eqPreset` calls `loadEqPreset`. Numeric parsing goes through the existing `std::stof/std::stoi` calls, which the `HttpServer` try/catch already turns into HTTP 400.
- [ ] **Step 4: Status.** Extend the `/api/status` JSON with the fields above, snapshotting `modules` under `dspMutex`; `meterCompGr = modules.gainReductionDb()`.
- [ ] **Step 5: BUILD and run TESTS**; expect everything passes, no new warnings from `main.cpp`.
- [ ] **Step 6: Verify live.** Run `maxxdsp_aux_router.exe --no-gui --synth --autostart --seconds 25 --no-switch-default --port 8099` in the background, then with `curl -s localhost:8099/api/status` check: `eqEnabled` present (so the UI tabs will show); `curl -X POST "localhost:8099/api/control?compThreshold=-40&compRatio=10"` makes `meterCompGr` negative within 1 s; `curl -X POST "localhost:8099/api/control?eqBand0=99"` returns ok and status shows `15`; `curl -X POST "localhost:8099/api/control?compRatio=abc"` returns HTTP 400 and the process keeps running (Review Focus 3). Open `http://localhost:8099/` in a browser and confirm the four tabs appear and their controls change the status values.
- [ ] **Step 7: Commit** `tools/aux_router/main.cpp` — "feat(aux-router): run EQ, Dynamic Bass, Compressor and Convolver in the audio path".

---

### Task 5: Persist settings in the router

**Files:**
- Modify: `tools/aux_router/main.cpp`

**Interfaces:**
- Consumes: `RouterSettings` (Task 3), `ModuleChain` (Task 2).
- Produces: nothing new for later tasks.

- [ ] **Step 1: Load.** After argument parsing and before the first `updateWooferFilters()` call, `RouterSettings::load(RouterSettings::defaultPath(), s)`; if loaded, store each field into the matching atomic / `modules` setter. Command-line flags win: apply the saved `crossoverFreq` and `aux2GainDb` only if `--freq` / `--gain` / `--mode` were not given (track with three bools set in the argument loop).
- [ ] **Step 2: Capture and autosave.** Add a lambda `captureSettings()` that builds a `RouterSettings` from the atomics and `modules` (under `dspMutex`). Add `std::atomic<bool> settingsDirty` and a timestamp; set both at the end of every `/api/control` call. In the existing console `while (running)` loop, when dirty and at least 1 s has passed since the last change, clear the flag and `save(defaultPath())`. Also `save` once after the loop exits cleanly.
- [ ] **Step 3: BUILD and run TESTS**; expect all pass.
- [ ] **Step 4: Verify live.** Run the router with `--seconds 20 --no-gui --synth --autostart --no-switch-default --port 8099`; `curl -X POST "localhost:8099/api/control?crossoverFreq=140&compRatio=6&toggleConvolver=1"`; wait 3 s; confirm `%APPDATA%\MaxxDSP\aux_router.json` exists and contains 140 and 6. Start again and confirm `/api/status` returns `crossoverFreq` 140, `compRatio` 6, `convolverEnabled` true. Run once more with `--freq 90`; confirm `crossoverFreq` is 90 but `compRatio` is still 6. Then delete the file and confirm a start gives the defaults.
- [ ] **Step 5: Commit** `tools/aux_router/main.cpp` — "feat(aux-router): save and restore settings".

---

### Task 6: Label the Rust engine and final verification

**Files:**
- Modify: `maxxdsp-rust/src/main.rs` (console banner text only)
- Modify: `MAXXDSP_RUST_AND_LANDR_THEME.md` (one note at the top)

**Interfaces:** none.

- [ ] **Step 1: Banner.** Change the two printed banner/summary lines in `main.rs` to say "Simulator / UI demo (generated test signal, no audio devices)". No logic change.
- [ ] **Step 2: Doc note.** Add a short blockquote at the top of `MAXXDSP_RUST_AND_LANDR_THEME.md`: the Rust engine is a simulator and UI demo; the real engine is `maxxdsp_aux_router` (C++).
- [ ] **Step 3: Run** `cargo test` in `maxxdsp-rust` (expect 7 passed) and TESTS (expect all pass, count = the previous 28 plus the new Compressor, ModuleChain and RouterSettings tests).
- [ ] **Step 4: Page check.** Serve the page against the live router (Task 4 step 6 setup) and confirm in a browser: tabs visible, the EQ sliders move `eqBands` in status, the compressor GR meter moves with the synth tone, a page reload shows the same values.
- [ ] **Step 5: Commit** `maxxdsp-rust/src/main.rs MAXXDSP_RUST_AND_LANDR_THEME.md` — "docs: label the Rust engine as a simulator".

---

## Self-review

- **Spec coverage:** modules in the audio path (Tasks 1, 2, 4); UI tabs appear via the unchanged contract (Task 4); persistence incl. CLI precedence and non-persisted mutes/devices (Tasks 3, 5); Rust relabelled, not removed (Task 6); defaults, clamps, CPU measurement, and the stereo-linked compressor are all pinned to a task. Non-goals (device persistence, API versioning, WinUI) have no task, as intended.
- **Types:** `processInput/processAux1/processWoofer`, `gainReductionDb`, `RouterSettings` field names and `defaultPath/save/load/fromJson/toJson` are used identically across Tasks 2–5.
- **Proportion:** bodies are left to the implementer; each step names the file, signature and the check.
