# MaxxDSP

**A Windows audio router that splits one stereo signal across two outputs: satellite speakers get the highs, a woofer gets the bass.**

## What it is

MaxxDSP captures the audio playing on your PC, runs it through a crossover and a mastering chain, and sends it to two playback devices at once:

- **AUX 1**: the main speakers (the highs, or full range if you prefer)
- **AUX 2**: the woofer or subwoofer (the bass)

It is built for desktop 2.1 setups where the speakers and the sub are on separate sound outputs, so Windows alone cannot split the bass from the highs.

## Who it is for

People running a PC with separate outputs for speakers and a subwoofer (two sound cards, or a headphone jack plus line out) who want proper crossover control, bass shaping and a bit of mastering polish, without a hardware processor.

## Features

**Routing**
- Five modes: dual split (AUX 1 highs, AUX 2 bass), split stereo on one jack (L highs, R bass), 2.1 blend on AUX 1, solo woofer, solo satellites
- Crossover from 30 to 400 Hz with 12, 24 or 48 dB/oct slopes and an adjustable knee
- Pick the AUX 1 and AUX 2 output devices in the window
- Solo / mute each output, invert woofer phase, built-in 50 Hz + 800 Hz test tone
- Output timing: a 0 to 100 ms delay on each output so voices do not smear when the speakers and the sub are different devices. Test click lets you match them by ear; Measure plays sweeps and records them with the microphone to set the delay for you (run it again after changing outputs; two outputs can start up to one device period apart, about 10 ms)

**Bass tools**
- Woofer curves: Harman Cinema, Punch Slam, Deep Sub 808, Studio Flat, or Custom (gain, frequency, Q)
- Anti-rumble high-pass (10 to 80 Hz) and a bass punch boost
- AUX 1 gain, bass and treble, plus a master gain

**Mastering modules**
- 10-band graphic EQ with presets (Flat, Studio Master, Bass Punch, Vocal Clarity, Electronic Club)
- Dynamic Bass, with a one-click "Studio Punch"
- Compressor with presets (Mix Glue, Punchy Slam, Gentle Leveler)
- Convolver with room profiles (Neutral reference, Warm studio room, Cinema spatial space, Subwoofer room match) and a wet/dry control

**Everyday use**
- A native Windows window with tabs and live In / AUX 1 / AUX 2 meters and compressor gain reduction; sharp at any display scaling
- Settings save automatically to `%APPDATA%\MaxxDSP\aux_router.json` and come back at the next launch
- Closing the window saves your settings and puts the Windows default playback device back as it was
- Reset defaults in one click

## Install and run

Run `dist/MaxxDSP-Setup-0.1.0.exe`. It installs for the current user (no admin rights needed), adds a Start Menu entry and needs nothing else installed. Then launch MaxxDSP from the Start Menu.

Command line (for scripts and testing):

| Flag | Effect |
|---|---|
| `--no-gui` | Run without a window, with a console loop |
| `--console` | Keep the console visible next to the window |
| `--settings <path>` | Use a different settings file |
| `--no-switch-default` | Don't change the Windows default playback device |
| `--seconds <N>` | Run for N seconds, then exit cleanly |
| `--ui-smoke` | Self-test: drive every control, print `SMOKE OK` or `SMOKE FAIL` |

## What it is not (yet)

- **The virtual audio driver is test-signed only.** The router normally captures from a "MaxxDSP Audio Device". The driver builds and works, but Windows loads it only with test mode on and Secure Boot off, until Microsoft signs it (see `docs/driver-release.md`). Without it, the router captures from the Windows default device.
- **No web UI.** The old browser page and its HTTP API were removed from the C++ router. The Rust project in `maxxdsp-rust/` is an unsupported simulator demo that still serves a web page.
- **Windows only**, 64-bit. The installer is unsigned, so SmartScreen warns on first run.
- Not planned: a light theme, tray icon, global hotkeys.

## Building from source

C++20, CMake and Ninja with MSVC (Visual Studio 2022 Build Tools).

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\maxxdsp_tests.exe
```

To build the installer, install [Inno Setup 6](https://jrsoftware.org/isinfo.php) and run:

```
ISCC.exe /DSourceExe="build\maxxdsp_aux_router.exe" installer\MaxxDSP.iss
```

## Where things live

| Path | What |
|---|---|
| `tools/aux_router/` | The router app: engine, window, controls |
| `src/` | DSP, routing, device and config libraries |
| `tests/` | C++ unit tests |
| `installer/MaxxDSP.iss` | Inno Setup installer script |
| `dist/` | The built installer, `MaxxDSP-Setup-0.1.0.exe` |
| `maxxdsp-rust/` | Rust simulator demo (unsupported) |
| `MaxxDSP_Project_Docs/` | Project planning documents |
