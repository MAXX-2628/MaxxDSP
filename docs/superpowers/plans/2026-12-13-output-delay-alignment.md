# Output Delay Alignment Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let the user line up AUX 1 and AUX 2 in time: a delay per output, a Test click to match by ear, a Measure button that uses the microphone, and a starting value from the devices' reported latency.

**Architecture:** A `DelayLine` per output sits in `processChunk` (`tools/aux_router/main.cpp`) between the routing dispatch and each output's ring buffer. A `ClickSequencer` replaces the dispatched audio with clicks for Test click and Measure, before the delay line, so the sliders are heard. Measure records the clicks with the default microphone, finds each click by cross-correlation, and sets the earlier output's delay to the difference. All pure logic is header-only and unit-tested; device code and UI wrap it.

**Tech Stack:** C++20, WASAPI (existing `WasapiCaptureClient` / `WasapiPlaybackClient`), Win32 controls (existing `ControlWindow.cpp`), the repo's `TestFramework.hpp` (`TEST`, `EXPECT_TRUE/FALSE/EQ/NE/NEAR`).

**Spec:** `docs/superpowers/specs/2026-12-13-output-delay-alignment-design.md`

## Global Constraints

- All DSP stays in user space; native Win32 window, no HTML UI.
- The router must still work with no driver, and with a single output device used for both outputs.
- Delay range 0–100 ms per output, step 0.5 ms; settings keys `aux1DelayMs`, `aux2DelayMs`; the saved file stays backward compatible (a missing key means "never set").
- Measure and the auto value only ever delay the earlier output; the other output stays at 0.
- The click and Measure must never leave real audio muted: every exit path of Measure restores normal audio.
- Build and run unit tests with `bash C:/Users/GemIT/AppData/Local/Temp/claude/a39a1631daf0057e/036d24bb-3b31-4aa4-8d1f-aa0f9d5c62a9/scratchpad/bt.sh` (called `BT` below). It configures, builds Release and runs `maxxdsp_tests.exe`. Do not redirect into `build.log` (the script writes it). Expected on success: every test passes and the exit status is 0.
- UI self-test: `<scratchpad>/b/maxxdsp_aux_router.exe --ui-smoke` (called `SMOKE`). Expected: exit 0, "0 failed".
- Commits end with `Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>`. Never write the test PC password anywhere in the repo.

## Review Focus

1. Moving a delay slider while audio plays must not click or pop (crossfade) — pinned in Task 2.
2. Sample rates other than 48 kHz (44.1, 96, 192 kHz): 100 ms must fit the delay line, and the click and measurement are in milliseconds, not frames — Tasks 2 and 3.
3. Every Measure failure (no mic, mic blocked, silence, clicks not found, inconsistent pairs, result over 100 ms, output device switched mid-measure) ends with normal audio restored and sliders unchanged — Tasks 3 and 5.
4. An old settings file with no delay keys gets the auto value once; a saved 0 stays 0 — Task 1.
5. Test click must stop when the window closes and is never saved; it must not survive a restart — Task 4.

---

### Task 1: Delay controls, settings and engine plumbing

**Files:**
- Modify: `tools/aux_router/ControlSpec.hpp`, `tools/aux_router/RouterSettings.hpp`, `tools/aux_router/EngineControl.hpp`, `tools/aux_router/EngineControl.cpp`, `tools/aux_router/main.cpp`
- Test: `tests/unit/Test_ControlSpec.cpp`, `tests/unit/Test_RouterSettings.cpp`, `tests/unit/Test_EngineControl.cpp`

**Interfaces:**
- Produces: `Ctl::Aux1Delay`, `Ctl::Aux2Delay` (last two before `Count`); spec `{min 0, max 100, step 0.5, unit "ms", def 0}`, labels "AUX 1 delay" / "AUX 2 delay"; `RouterSettings::aux1DelayMs`, `aux2DelayMs` (float, default `-1` = never set); `EngineRefs::aux1DelayMs`, `aux2DelayMs` (`std::atomic<float>&`, inserted right after `bassBoostDb`).

- [ ] **Step 1: Write the failing tests**
  - `Test_ControlSpec.cpp`: `TEST(ControlSpec, DelayRange)` — `spec(Ctl::Aux1Delay)` and `Aux2Delay` have min 0, max 100, step 0.5, def 0; `clampValue(Ctl::Aux2Delay, 250)` is 100; `clampValue(Ctl::Aux1Delay, -5)` is 0; `formatValue(Ctl::Aux1Delay, 12.5f)` is `"12.5 ms"`; `sliderMax(Ctl::Aux1Delay)` is 200.
  - `Test_RouterSettings.cpp`: `TEST(RouterSettings, DelayRoundTripAndUnsetDefault)` — a default-constructed object has both delays `-1`; set 12.5 and 0, `toJson()` then `fromJson()` returns them; `fromJson` of text with no delay keys leaves `-1`.
  - `Test_EngineControl.cpp`: add two atomics `aux1Delay{0.0f}, aux2Delay{0.0f}` to `Rig` and pass them after `punch` in the `EngineRefs` initializer. `TEST(EngineControl, DelayValuesClampAndReport)` — `setValue(Ctl::Aux2Delay, 18.0f)` shows 18 in `status()`; 500 clamps to 100; NaN is ignored. `TEST(EngineControl, ResetClearsDelays)` — after setting both to 30, `reset()` gives 0 and 0.
- [ ] **Step 2: Run `BT`; expected: compile errors (the new names do not exist).**
- [ ] **Step 3: Implement.**
  - Add the two `Ctl` entries and two `specTable()` rows (order must match the enum).
  - `RouterSettings`: add the two floats to the struct and to `floats()`.
  - `EngineRefs`/`EngineControl::status()`/`setValue()`/`reset()`: store, report and reset (reset sets both 0).
  - `main.cpp`: declare `std::atomic<float> aux1DelayMs{0.0f}, aux2DelayMs{0.0f};` next to `aux1GainDb`; in the "Saved settings" block restore with `if (s.aux1DelayMs >= 0.0f) aux1DelayMs.store(std::clamp(s.aux1DelayMs, 0.0f, 100.0f));` (same for AUX 2); in `captureSettings()` write both values; pass both atomics to the `EngineRefs` initializer in the new position. Also remember in a `bool delayNeverSet = !haveSaved || (saved.aux1DelayMs < 0.0f && saved.aux2DelayMs < 0.0f);` that Task 5 uses.
- [ ] **Step 4: Run `BT`; expected: all tests pass, including the three new ones.**
- [ ] **Step 5: Commit** `feat(aux-router): per-output delay values, saved in settings`.

---

### Task 2: DelayLine, applied before each output

**Files:**
- Create: `tools/aux_router/DelayLine.hpp`
- Modify: `tools/aux_router/main.cpp`, `CMakeLists.txt` (add `tests/unit/Test_DelayLine.cpp` to `maxxdsp_tests`)
- Test: `tests/unit/Test_DelayLine.cpp`

**Interfaces:**
- Produces, in `namespace maxxdsp::tools`:
  ```cpp
  class DelayLine {
  public:
      void configure(size_t maxFrames);                  // allocates for stereo, clears
      void setDelayFrames(size_t n);                     // clamped to maxFrames; changes crossfade over 256 frames
      void process(float* interleavedStereo, size_t frames); // in place
      size_t delayFrames() const;                        // the target
  };
  inline size_t delayMsToFrames(float ms, float sampleRate); // lround(ms * sampleRate / 1000), clamped to >= 0
  ```

- [ ] **Step 1: Write the failing tests** in `Test_DelayLine.cpp` (all stereo, `configure(4800)` unless noted):
  - `ZeroDelayIsBitExact`: a random block through a line at delay 0 is identical sample for sample.
  - `DelaysByExactFrames`: `setDelayFrames(100)`, process 1024 zero frames to settle, then a block with an impulse of 1.0 on both channels at frame 0 comes out with 1.0 at frame 100 (`EXPECT_NEAR` 1e-6) and 0 elsewhere.
  - `BlockSizeDoesNotMatter`: the same 5000-frame input through 64-frame blocks and 1000-frame blocks gives identical output.
  - `ChangeCrossfades`: a 1 kHz sine at 0.5 amplitude, 48 kHz, delay 0 for 2000 frames then `setDelayFrames(200)`; across the whole run no two adjacent output samples differ by more than 0.2 (a hard switch would jump up to 1.0).
  - `ClampsToMax`: `setDelayFrames(1000000)` reports `4800`.
  - `Fits100MsAt192k`: `configure(delayMsToFrames(100, 192000))`, delay 19200 frames, impulse comes out 19200 frames later.
  - `MsToFrames`: `delayMsToFrames(18.0f, 48000.0f)` is 864; negative ms gives 0.
- [ ] **Step 2: Run `BT`; expected: compile failure (header missing).**
- [ ] **Step 3: Implement `DelayLine.hpp`.** Ring of `maxFrames + 256 + 1` stereo frames; two read taps (old and new delay) mixed with a linear 256-frame fade when the target changes; with a settled delay of 0 the output must equal the input exactly.
- [ ] **Step 4: Wire into `main.cpp`.** Declare `tools::DelayLine delayAux1, delayAux2;` and `configure(delayMsToFrames(100.0f, sampleRate))` on both before `processChunk`. In `processChunk`, after the routing-mode dispatch and before the ring writes: `delayAux1.setDelayFrames(delayMsToFrames(aux1DelayMs.load(std::memory_order_relaxed), sampleRate));` (same for AUX 2), then `delayAux1.process(bufAux1Dispatch.data(), frames);` and `delayAux2.process(bufAux2Dispatch.data(), frames);`. The meters stay where they are (after the delay is fine; builder's call).
- [ ] **Step 5: Run `BT`; expected: all pass.** Then `SMOKE`; expected exit 0.
- [ ] **Step 6: Commit** `feat(aux-router): delay line on each output`.

---

### Task 3: Click, sequencer, locator and alignment rule (pure logic)

**Files:**
- Create: `tools/aux_router/DelayMeasure.hpp`
- Modify: `CMakeLists.txt` (add `tests/unit/Test_DelayMeasure.cpp`)
- Test: `tests/unit/Test_DelayMeasure.cpp`

**Interfaces:**
- Produces, in `namespace maxxdsp::tools`:
  ```cpp
  std::vector<float> makeClick(float sampleRate);   // 5 ms Hann-windowed chirp, 1 kHz to 6 kHz, peak 0.5
  struct Alignment { float aux1Ms = 0.0f, aux2Ms = 0.0f; };
  std::optional<Alignment> alignDelays(float aux1LatencyMs, float aux2LatencyMs); // earlier output gets the difference; nullopt if difference > 100
  std::optional<std::vector<size_t>> locateClicks(const std::vector<float>& rec, const std::vector<float>& click,
                                                  size_t count, size_t minGapFrames); // sorted sample indices of the click starts
  std::optional<float> latencyDifferenceMs(const std::vector<size_t>& arrivals, float micRate, float beatMs); // median of (AUX 2 - AUX 1)
  std::string alignmentMessage(const Alignment& a, bool measured);
  class ClickSequencer {
  public:
      static ClickSequencer testPattern(float sampleRate);    // loops: AUX 1, AUX 2, both, 0.5 s apart
      static ClickSequencer measurePattern(float sampleRate); // 0.3 s lead-in, then AUX 1, AUX 2 x3, 0.4 s apart, 0.6 s tail
      void fill(float* aux1Stereo, float* aux2Stereo, size_t frames); // writes click-only audio (silence between)
      bool active() const; bool finished() const; bool isMeasure() const;
  };
  ```

- [ ] **Step 1: Write the failing tests** (`Test_DelayMeasure.cpp`):
  - `ClickShape`: `makeClick(48000).size()` is 240; peak is between 0.45 and 0.5; first and last samples have magnitude under 0.01; `makeClick(96000).size()` is 480.
  - `AlignRule`: `alignDelays(0, 18)` gives aux1Ms 18 and aux2Ms 0; `(25, 5)` gives 0 and 20; `(10, 10)` gives 0 and 0; `(0, 150)` is nullopt.
  - `TestPatternBeats`: run `testPattern(48000)` for 3 s in 480-frame blocks; a beat is 24000 frames; AUX 1 has a click starting exactly at the start of beats 0 and 2, AUX 2 at beats 1 and 2, silence everywhere else, and the pattern repeats after 3 beats (beat 3 is a click on AUX 1 again); `finished()` stays false.
  - `MeasurePatternBeats`: run `measurePattern(48000)`; AUX 1 clicks start at 0.3 s, 1.1 s, 1.9 s and AUX 2 at 0.7 s, 1.5 s, 2.3 s (frame-exact); `finished()` is true after 3.3 s; `isMeasure()` is true, and false for `testPattern`.
  - `LocatesClicksInNoise`: build a 4 s recording at 44100 Hz with six clicks (`makeClick(44100)`) at known starts, AUX 2 clicks 18 ms late relative to the 0.4 s beat, plus white noise at -30 dB re the click peak; `locateClicks(rec, click, 6, 4000)` returns six indices each within 1 frame of the truth.
  - `RejectsNoiseAndShortTrains`: pure noise gives nullopt; a recording with only five clicks gives nullopt when six are asked for.
  - `DifferenceMs`: arrivals from the recording above give `latencyDifferenceMs(a, 44100, 400)` within 0.1 of 18; AUX 2 early by 12 ms gives -12 within 0.1; if one of the three pairs is 10 ms off the others the result is nullopt (pairs must agree within 3 ms).
  - `Message`: `alignmentMessage({18, 0}, true)` contains "AUX 1" and "18"; `{0, 0}` says the outputs already line up.
- [ ] **Step 2: Run `BT`; expected: compile failure (header missing).**
- [ ] **Step 3: Implement `DelayMeasure.hpp`.** `locateClicks`: normalized cross-correlation of the template over the recording, then pick the strongest peak, suppress `minGapFrames` either side, repeat `count` times, require every peak at or above a threshold (builder's call, around 0.2, ledger it), return sorted. `latencyDifferenceMs`: pair arrivals `(2k, 2k+1)`, each difference converted to ms minus `beatMs`, median, nullopt unless all pairs lie within 3 ms of the median. Sequencer click level 0.3 (builder's call).
- [ ] **Step 4: Run `BT`; expected: all pass.**
- [ ] **Step 5: Commit** `feat(aux-router): click, sequencer, locator and alignment rule`.

---

### Task 4: Test click and the control interface

**Files:**
- Modify: `tools/aux_router/RouterControl.hpp`, `tools/aux_router/EngineControl.hpp`, `tools/aux_router/EngineControl.cpp`, `tools/aux_router/main.cpp`
- Test: `tests/unit/Test_EngineControl.cpp`

**Interfaces:**
- Produces:
  ```cpp
  struct DelayStatus { bool clickTestOn = false; bool measuring = false; std::string message; };  // RouterControl.hpp; also Snapshot::delay
  struct DelayTools { std::function<void(bool)> clickTest; std::function<void()> measure; std::function<DelayStatus()> status; }; // EngineControl.hpp; EngineRefs::delayTools, the LAST member, optional
  // RouterControl: virtual void setClickTest(bool on) = 0;  virtual void startMeasure() = 0;
  ```
  `EngineControl` forwards both calls to `delayTools` when set (no-op when empty) and fills `Snapshot::delay` from `delayTools.status` when set.

- [ ] **Step 1: Write the failing tests.** `TEST(EngineControl, ClickTestAndMeasureForward)`: a `Rig` with `delayTools` whose lambdas record calls — `setClickTest(true)` reaches the lambda with `true`; `startMeasure()` reaches `measure`; `status().delay` shows what the status lambda returns. `TEST(EngineControl, DelayToolsOptional)`: a `Rig` without `delayTools` — both calls do nothing and `status().delay.message` is empty.
- [ ] **Step 2: Run `BT`; expected: compile failure.**
- [ ] **Step 3: Implement the interface and forwarding.**
- [ ] **Step 4: Wire the click in `main.cpp`.** Hold `tools::ClickSequencer clicks` (default-constructed = inactive) guarded by `dspMutex`. In `processChunk`, after the routing-mode dispatch and before the delay line: if `clicks.active()`, call `clicks.fill(bufAux1Dispatch.data(), bufAux2Dispatch.data(), frames)` (this replaces the audio on both outputs), and use `0` as the delay target while `clicks.isMeasure()`. The click goes before the delay line on purpose: the user must hear the sliders. `delayTools.clickTest(true)` takes the lock and sets `clicks = ClickSequencer::testPattern(sampleRate)`; `false` stops it. Test click is never saved, is stopped in the shutdown tail, and is stopped when outputs are switched (inside the `reconfigRequested` handler).
- [ ] **Step 5: Run `BT`; expected: all pass.** Then `SMOKE`; expected exit 0.
- [ ] **Step 6: Commit** `feat(aux-router): test click through both outputs`.

---

### Task 5: Microphone capture, reported latency, Measure and the auto value

**Files:**
- Modify: `src/device/WasapiCaptureClient.hpp/.cpp`, `src/device/WasapiPlaybackClient.hpp/.cpp`, `tools/aux_router/main.cpp`
- Test: `tests/unit/Test_WasapiClients.cpp` (existing style: skips cleanly with no device)

**Interfaces:**
- Produces: `bool WasapiCaptureClient::initializeMicrophone(const std::wstring& deviceId = L"")` (default capture endpoint, shared mode, event callback, no loopback flag, no keep-alive stream; same float / 16-bit handling and callback as loopback — share code with `initializeLoopback` rather than copying it); `double WasapiPlaybackClient::reportedLatencyMs() const noexcept` = `GetStreamLatency` plus `bufferFrameCount / sampleRate` in ms, 0 when not initialized. `main.cpp` gains the developer flag `--measure-delay` (run Measure once with the GUI off, print the message, exit 0 on success, 1 on failure).

- [ ] **Step 1: Write the failing tests.** In `Test_WasapiClients.cpp`: `initializeMicrophone` on a client with a bogus device id returns false and does not crash; `reportedLatencyMs()` on an uninitialized `WasapiPlaybackClient` is 0.
- [ ] **Step 2: Run `BT`; expected: compile failure.**
- [ ] **Step 3: Implement `initializeMicrophone` and `reportedLatencyMs`.**
- [ ] **Step 4: Run `BT`; expected: all pass.**
- [ ] **Step 5: Measure in `main.cpp`.** `delayTools.measure` starts one worker thread (ignored while one is running; joined in the shutdown tail) that: opens the microphone (failure message: "No microphone found, or Windows is blocking microphone access."); starts recording mono (first channel) with a 4 s budget; under `dspMutex` sets `clicks = ClickSequencer::measurePattern(sampleRate)`; waits for the recording budget; stops the sequencer and the microphone on every path; runs `locateClicks(rec, makeClick(micRate), 6, micRate * 0.2)` then `latencyDifferenceMs(arrivals, micRate, 400)`; on success calls `alignDelays(0, d)` and sets both delay atomics to the result (through the same clamped path as `EngineControl::setValue`), message from `alignmentMessage(a, true)`; on failure sets the message ("Could not hear the clicks. Raise the volume, move the microphone closer and try again." or "The outputs differ by more than 100 ms. Check the device choice.") and leaves the sliders alone. The status lambda reports `measuring` and the message. A device switch while measuring aborts it with the message "Measure stopped: outputs were changed."
- [ ] **Step 6: Auto value.** After `clientAux1.start()` / `clientAux2.start()` at startup, if `delayNeverSet`, compute `alignDelays(clientAux1.reportedLatencyMs(), clientAux2.reportedLatencyMs())` and store the result in the two atomics (if nullopt, leave 0 and 0); print one console line with the numbers and set the status message to "Starting delay set from the devices' reported latency."
- [ ] **Step 7: Run `BT` and `SMOKE`; expected: pass, exit 0.**
- [ ] **Step 8: Hardware check on the SSH test PC** (laptop with built-in microphone; password only through `SSH_ASKPASS`, never in a file in the repo): copy the new `maxxdsp_aux_router.exe` and `maxxdsp_tests.exe`, run the tests (expected: all pass), then run `maxxdsp_aux_router.exe --measure-delay` twice with the two outputs on the same device. Expected: a message and exit 0 with a difference under 2 ms, or, if Windows blocks microphone access from an SSH session, the "No microphone" message with exit 1 and sliders unchanged — record which in the ledger and ask the user to press Measure once on the laptop. Also check `reportedLatencyMs()` prints plausible values (1–200 ms).
- [ ] **Step 9: Commit** `feat(aux-router): measure output delay with the microphone; starting delay from reported latency`.

---

### Task 6: The controls in the window

**Files:**
- Modify: `tools/aux_router/ControlWindow.cpp`
- Test: the in-window self-test (`--ui-smoke`) plus screenshots (`--ui-shot`)

**Interfaces:**
- Consumes: `Ctl::Aux1Delay`, `Ctl::Aux2Delay`; `RouterControl::setClickTest(bool)`, `startMeasure()`, `Snapshot::delay` (`DelayStatus`).
- Produces: ids `kClickTest = 3110`, `kMeasure = 3111` in the `Id` enum; a group "Output timing" on the Routing page (page 0).

- [ ] **Step 1: Write the failing smoke checks** (in the smoke driver, alongside the Solo/Unmute checks): clicking `kClickTest` makes `status().delay.clickTestOn` true and a second click makes it false; `kMeasure` exists, is enabled and clicking it does not crash (main stubs Measure in smoke mode with the message "Measure is skipped in the self-test."). The existing loops over `Ctl::Count` already demand a slider and −/+/↺ buttons for both new controls and check that the engine receives their values. Run `SMOKE`; expected: FAIL (no such controls).
- [ ] **Step 2: Build the group** in `buildRoutingPage`: `addGroup(p, L"Output timing", gx, 280, gw, 140);` `addSlider(p, Ctl::Aux1Delay, ix, 306, iw, 110);` `addSlider(p, Ctl::Aux2Delay, ix, 340, iw, 110);` `addButton(p, kClickTest, L"Test click", ix, 376, 130);` `addButton(p, kMeasure, L"Measure", ix + 140, 376, 130);` and a status label (a `STATIC` kept in `delayNote_`) at `ix + 280, 378`, width `iw - 280`. Route `kClickTest` to `rc_.setClickTest(!status.delay.clickTestOn)` and `kMeasure` to `rc_.startMeasure()` in `onCommand`.
- [ ] **Step 3: Refresh.** In `refresh()`: the click button text is "Stop click" while on and "Test click" otherwise; Measure is disabled while `measuring`; `delayNote_` shows `delay.message`. Check the new controls pass `checkChildren` (no clipping, overlap or cut-off text) at 96/120/144/192 dpi.
- [ ] **Step 4: Run `BT`, then `SMOKE`; expected exit 0 and "0 failed".** Then `--ui-shot <scratchpad>/shots/d` and read `d_0.png`; expected: the new group is fully inside the page, nothing overlaps, the dark style matches the other cards.
- [ ] **Step 5: Commit** `feat(aux-router): delay sliders, Test click and Measure in the window`.

---

### Task 7: Installer and final hardware check

**Files:**
- Modify: `dist/MaxxDSP-Setup-0.1.0.exe` (rebuilt), `PRODUCT.md` (one line about output delay alignment)

- [ ] **Step 1: Rebuild the installer** with the Inno Setup command from the earlier build (`MSYS_NO_PATHCONV=1`, `MSYS2_ARG_CONV_EXCL='*'`, `/DDriverDir`, `/DSourceExe`, `/DDevInstExe` pointing at the scratchpad `drvpkg` and the new Release exes), copy `installer/Output/MaxxDSP-Setup-0.1.0.exe` to `dist/`. Expected: ISCC reports success and the file's timestamp is new.
- [ ] **Step 2: Install on the SSH test PC** and start the router there; expected: window opens, the Output timing group shows both sliders at the auto value, Test click plays.
- [ ] **Step 3: Ledger what could not be verified** (Measure on the laptop's own microphone if the SSH session was blocked; Windows 11; a real USB or Bluetooth output pair) and hand the list to the user.
- [ ] **Step 4: Commit** `build: installer with output delay alignment`.
