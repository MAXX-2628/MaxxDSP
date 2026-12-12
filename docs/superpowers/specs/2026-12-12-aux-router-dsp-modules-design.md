# AUX Router: make the C++ engine the real engine (design)

Status: proposed, awaiting approval. Date: 2026-12-12.

## Intent and why

MaxxDSP has two engines. The C++ `maxxdsp_aux_router` is the only one that touches real audio
(WASAPI loopback capture, two playback endpoints, crossover, filters, limiters). The Rust engine
(`maxxdsp-rust`) does **not** process audio: its DSP thread generates a fake four-tone signal and
only drives the meters. The Rust engine is also the only one that has the EQ, Dynamic Bass,
Compressor and Convolver wired to the web UI, so in the real router those four tabs are hidden.

The owner wants one real engine, the C++ router, with every control in the UI doing something
audible. The C++ library already contains tested versions of all four modules
(`src/dsp/ParametricEq.hpp`, `DynamicBass.hpp`, `Compressor.hpp`, `Convolver.hpp`); the router
just doesn't use them. The router also forgets every setting on exit.

## Goals

1. EQ, Dynamic Bass, Compressor and Convolver run in the C++ router's audio path and are
   controlled from the existing web UI. The hidden tabs appear automatically.
2. Settings survive a restart.
3. The Rust engine stays in the repo but is clearly labelled as a simulator / UI demo so nobody
   mistakes it for the engine.

## Non-goals

- Rewriting the engine in Rust (considered and rejected, see Approaches).
- A WinUI 3 shell, the virtual driver, or the Windows service work in `TECH_STACK.md`.
- New DSP algorithms or changing how the existing modules sound.
- Remembering the chosen output devices across restarts (follow-up; needs stable device IDs).
- A formally versioned API schema (follow-up; this change only makes the C++ router speak the
  same field names the Rust server already uses, so the UI is unchanged).

## Anti-goals (a failure even if it "works")

- Any new audible glitch, added latency, or dropouts caused by the new modules.
- A control that is shown but has no audible effect.
- Stereo image shifting when the compressor engages.

## Constraints

- Real-time audio thread: no allocation, no blocking beyond the existing short `dspMutex`.
- The four C++ modules are mono, per-sample classes: stereo needs one instance per channel.
- The web UI file is shared with the Rust server and must keep working with both.
- Master rate follows the capture device (already so), so modules must accept a sample rate.
- Existing tests (28 C++, 7 Rust) must keep passing.

## Approaches

| | Description | Trade-off |
|---|---|---|
| **A. C++ is the engine (chosen)** | Wire the existing C++ modules into the router, add persistence, relabel Rust. | Smallest change, reuses tested code, matches `TECH_STACK.md` (C++20 + WASAPI). |
| B. Rewrite as Rust | Add Windows audio I/O to Rust, port the router. | Memory safety, but discards working tested code and is a large job. |
| C. Keep both unchanged | Do nothing. | Two copies of everything; the Rust one misleads. |

The owner chose A.

## Design

### Signal chain

```
WASAPI loopback (L,R)
  -> meterIn (raw input level, unchanged)
  -> EQ(L,R) -> DynamicBass(L,R) -> Convolver(L,R)        [new, each can be bypassed]
  -> crossover (existing) -> AUX 1 branch / woofer branch  [existing: gains, tone filters, woofer curve]
  -> Compressor: stereo-linked on AUX 1, one mono instance on the woofer   [new]
  -> routing-mode dispatch (existing) -> rings -> resample + drift trim -> limiter (existing)
```

Order matches the Rust pipeline (EQ -> Bass -> Convolver -> Crossover -> Compressor -> Limiter).

### New pieces

- **`ModuleChain`** (header-only, `src/routing/ModuleChain.hpp`): owns the L/R EQ, Dynamic Bass and
  Convolver instances and the two compressors, exposes parameter setters and
  `processPreCrossover(L, R, frames)` / `processCompressors(...)`. Extracted from `main.cpp` so it
  can be unit tested; `main.cpp` only calls it. *(My call.)*
- **Linked stereo compression:** add `Compressor::processStereo(float& l, float& r)` that detects on
  `max(|l|,|r|)` and applies the same gain to both channels, so the stereo image doesn't move.
  *(My call; two independent compressors would shift the image.)*
- **Control and status contract:** the router accepts and reports exactly the field names the Rust
  server already uses, so `index.html` needs no change:
  - controls: `toggleEq`, `eqBand0..9`, `eqPreset` (`flat|master|bass|clarity|club`),
    `toggleDynamicBass`, `dynamicBassIntensity`, `dynamicBassFreq`, `toggleComp`, `compThreshold`,
    `compRatio`, `compAttack`, `compRelease`, `compMakeup`, `toggleConvolver`, `convolverProfile`,
    `convolverWetDry`;
  - status: `eqEnabled`, `eqBands` (array of 10), `dynamicBassEnabled/Intensity/Freq`,
    `compEnabled/Threshold/Ratio/Attack/Release/Makeup`, `meterCompGr`,
    `convolverEnabled/Profile/WetDry`.
  Values are clamped server-side to the ranges the UI knobs use. All setters take `dspMutex`,
  like the existing filter setters.
- **Persistence:** a small `RouterSettings` in `tools/aux_router` saves every user-adjustable value
  to `%APPDATA%\MaxxDSP\aux_router.json`, written about 1 s after the last change and on clean
  exit, loaded before the filters are first configured. Explicit command-line flags override
  saved values. It does not extend `ProfileConfig`, which the service uses and tests at schema
  1.0.0. *(My call.)*
- **Rust engine:** console banner and a short README note say it is a simulator / UI demo. No code
  removed.

### Recommended defaults (first launch, before any saved file)

| Setting | Default |
|---|---|
| Crossover | 100 Hz, 24 dB/oct; subsonic filter 30 Hz |
| EQ | enabled, all bands 0 dB (flat) |
| Dynamic Bass | enabled, 45% intensity at 75 Hz |
| Compressor | enabled, -16 dB threshold, 3:1, 12 ms attack, 140 ms release, +2.5 dB makeup, 6 dB knee |
| Convolver | bypassed, profile 0, 20% wet |
| Limiter | -0.1 dB ceiling; 90 ms release AUX 1, 150 ms AUX 2 |
| Buffering | 80 ms cushion, drift trim max +-0.08% (already implemented) |

These are the UI's existing initial values, so a fresh start looks the same as today. The
compressor and Dynamic Bass default to enabled as in the UI; a builder who finds the defaults
audibly coloured on first run should raise it rather than silently change them.

## Testing

- Unit tests for `ModuleChain`: all modules bypassed is a passthrough; EQ boost raises the target
  band; Dynamic Bass adds harmonic energy; compressor reports gain reduction on a loud tone;
  linked stereo keeps L/R level ratio; toggling modules mid-stream produces no NaN or denormal
  blow-up.
- Unit test for `Compressor::processStereo`.
- Settings round trip test (save, load, compare) and a corrupt/missing file test that falls back
  to defaults.
- Re-run the existing 28 C++ and 7 Rust tests.
- Manual: run the router with the test tone, toggle each module, check the meters and that the
  tabs appear; restart and confirm settings persist.

## Risks

- **CPU cost:** the Convolver does per-sample FIR work for two channels; its cost at 48 kHz and
  192 kHz is unmeasured. Measure before declaring done; if heavy, keep it off by default (already
  so) and document the limit.
- **Time under `dspMutex`:** the audio thread holds it for the whole chunk, and more processing
  lengthens that. UI setters wait at most one chunk, which is acceptable; watch for dropouts.
- **Defaults colour the sound:** see the note under defaults.

## Left to the builder

- Exact clamp ranges per parameter (use the UI knob ranges).
- Mapping of `eqPreset` ids to `ParametricEq::loadPreset` names ("Studio Master", "Bass Punch",
  "Vocal Clarity", "Electronic Club", otherwise flat).
- Whether to expose ProfileManager's small JSON parse helpers or duplicate them for the settings
  file.
- Command-line flag precedence details.
- Whether `meterCompGr` is the max of the AUX 1 and woofer compressors (suggested) or one of them.
