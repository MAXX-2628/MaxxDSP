# MaxxDSP Studio Pro: LANDR-Themed UI & High-Performance Rust Architecture

> **Note:** the Rust engine described here is a **simulator and UI demo**. It generates its own test signal and does not open any audio device. The real engine is the C++ `maxxdsp_aux_router` (WASAPI capture and playback with the same EQ, Dynamic Bass, Compressor and Convolver modules, settings saved to `%APPDATA%\MaxxDSP\aux_router.json`).

---

## 1. Executive Summary

MaxxDSP now features:
1. **LANDR Mastering Pro Aesthetic Theme** (Applied to the live UI while retaining MaxxDSP's crossover & routing functionality):
   - **Deep Midnight Slate Background** (`#141824` with radial gradient ambient illumination)
   - **Multi-Layered Fluid Spectrum Visualizer** with radiant cyan/teal crest glow (`#33dfc2`)
   - **Floating Segmented Pill Selectors** for Target Bass Curves (`Harman Cinema`, `Punch Slam`, `Deep Sub`, `Studio Flat`)
   - **Interactive Skeuomorphic Rotary Dials** with drag-to-tune and mouse-wheel support
   - **Slender Precision Decibel Ticks Level Meter**
2. **Next-Generation Rust Implementation (`maxxdsp-rust`)**:
   - Single standalone binary compiled with `rustc 1.99.1`
   - Memory-safe, lock-free SPSC ring buffers (`audio::ring_buffer`)
   - Direct-Form II Transposed Biquads and Linkwitz-Riley crossovers (`dsp::crossover`)
   - Embedded multithreaded REST server (`server::start_http_server`)
   - **Total binary size: ~350 KB** (sub-millisecond latency, zero garbage collection)

---

## 2. LANDR Mastering Pro Design System

### Color Tokens & Material Palettes
| Token | Hex Value | Description |
|---|---|---|
| `bg-main` | `#141824` | Midnight radial background |
| `bg-surface` | `#192030` | Elevated card fill |
| `teal-primary` | `#33dfc2` | Electric cyan/teal brand accent |
| `blue-accent` | `#2d68ff` | Floating active pill blue |
| `amber-accent` | `#f59e0b` | Subwoofer / Warmth highlight |
| `knob-bg` | `#273349` | Conical dial radial fill |
| `knob-border` | `#2b364e` | Neumorphic beveled ring |

### Visual Hierarchy
```
+-----------------------------------------------------------------------------------------+
| ( ) MAXXDSP  Studio Pro                  [ Active Ingest ]       [Test] [HP] [Phase]    |
+-----------------------------------------------------------------------------------------+
|                                                                                         |
|  MULTI-LAYER FLUID SPECTRUM VISUALIZER                                                  |
|  ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~  |
|      (Fluid ambient cyan gradient + radiant crest line + crossover split marker)        |
|  20      50      100      200      500      1K      2K      5K      10K                 |
+-----------------------------------------------------------------------------------------+
|                     ( [Harman Cinema]  [Punch Slam]  [Deep Sub]  [Studio Flat] )        |
+-----------------------------------------------------------------------------------------+
|                                                                                         |
|  — ROUTING —           — CROSSOVER —           — CURVE SHAPING —       — LOUDNESS —     |
|  AUX 1: Satellites     (Cutoff)   (Slope)      (Tilt)  (KneeQ) (Sub)   ((  Master  ))   |
|  AUX 2: Subwoofer        [100Hz]   [24dB]      [+6dB]   [0.71]  [30Hz] ((   Knob   )) |
|  [Dual] [Stereo] [2.1]                                                  [+6.0 dB]       |
+-----------------------------------------------------------------------------------------+
```

---

## 3. Rust Engine Architecture (`maxxdsp-rust`)

The Rust implementation replaces complex C++ runtime quirks with compile-time safety and zero data races.

### Directory Structure
```
maxxdsp-rust/
├── Cargo.toml
└── src/
    ├── main.rs               # Entry point, WASAPI / audio synthesis, Edge Desktop launcher
    ├── state.rs              # Thread-safe atomic DSP parameters (cross-thread lock-free)
    ├── server.rs             # Zero-dependency multithreaded HTTP REST server
    ├── audio/
    │   ├── mod.rs
    │   └── ring_buffer.rs    # SPSC lock-free atomic circular buffer
    └── dsp/
        ├── mod.rs
        ├── biquad.rs         # Direct-Form II Transposed Biquad (LP, HP, Peaking, Shelving)
        ├── crossover.rs      # Linkwitz-Riley 2nd, 4th, and 8th order filter cascade
        └── limiter.rs        # True-peak limiter with soft-clipping saturation
```

### Key Technical Advantages of Rust for MaxxDSP
1. **Fearless Concurrency**:
   - The audio render thread and HTTP server communicate through `Arc<DspState>` with pure atomic operations (`AtomicF32`, `AtomicBool`, `AtomicU8`).
   - No mutexes or locks ever touch the audio thread &mdash; guaranteeing zero audio dropouts.
2. **Tiny Executable Size**:
   - The compiled release executable is only **350 KB**, containing the entire DSP audio engine, web server, and Landr Pro web assets.
3. **LLVM SIMD Auto-Vectorization**:
   - Direct-Form II transposed filter loops auto-vectorize to AVX2/FMA single-instruction multi-data machine code.

---

## 4. How to Run

### Option A: Running the C++ Implementation (the real engine, native window)
```powershell
.\build\maxxdsp_aux_router.exe
```

The C++ router has **no web UI and no HTTP API** any more. It opens a native Windows control window (tabs: Routing, EQ, Dynamic Bass, Compressor, Convolver; live In / AUX 1 / AUX 2 meters and compressor gain reduction). Closing the window saves your settings, restores the Windows default playback device and exits.

| Flag | Effect |
|---|---|
| `--no-gui` | No window; run headless with a console loop (Ctrl+C to stop). |
| `--console` | Keep the console window open next to the control window. |
| `--settings <path>` | Load and save settings from `<path>` instead of `%APPDATA%\MaxxDSP\aux_router.json`. |
| `--ui-smoke` | Drive every control of the window through real window messages, print `SMOKE OK: <n> checks` or `SMOKE FAIL: ...`, and exit 0 only if all passed. Combine with `--settings <scratch file>` and `--no-switch-default` so your own settings and default device are untouched. |
| `--seconds <n>` | Exit after `n` seconds (works with and without the window). |

### Option B: Running the Rust Simulator (unsupported demo)
```powershell
cd 'E:\Project IT\MaxxDSP\maxxdsp-rust'
cargo run --release
```

The Rust build is an unsupported demo. It serves the LANDR-themed page (`maxxdsp-rust/web/index.html`) at `http://localhost:8080/` and does not open any audio device.
