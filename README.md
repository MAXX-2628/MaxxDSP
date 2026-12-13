<p align="center"><img src="assets/logo/maxxdsp-logo-256.png" width="128" alt="MaxxDSP logo"></p>

<h1 align="center">MaxxDSP</h1>

<p align="center"><b>A Windows audio router that splits one stereo signal across two outputs:<br>satellite speakers get the highs, a woofer gets the bass.</b></p>

![MaxxDSP control window](docs/screenshots/routing.png)

MaxxDSP captures what your PC plays, runs it through a crossover and a mastering chain, and sends it to two playback
devices at once. It is made for desktop 2.1 setups where the speakers and the subwoofer are on separate sound outputs,
so Windows alone cannot split the bass from the highs.

- **Routing:** five modes, crossover 30 to 400 Hz (12, 24 or 48 dB/oct), solo and mute per output, phase invert.
- **Bass tools:** woofer curves, anti-rumble high-pass, bass punch.
- **Mastering:** 10-band EQ, compressor, Dynamic Bass, convolver.
- **Output timing:** per-output delay, a Test click to match by ear, and Measure, which plays sweeps and records them with
  a microphone to set the delay for you.
- **A native Windows window**, sharp at any display scaling, with live meters and a spectrum.

More screens: [Woofer tab](docs/screenshots/woofer.png), [Effects tab](docs/screenshots/effects.png). The full feature
list and the command-line flags are in [PRODUCT.md](PRODUCT.md).

## Install

Download `MaxxDSP-Setup-0.1.0.exe` from the [latest release](https://github.com/MAXX-2628/MaxxDSP/releases/latest) and
run it. It installs for the current user, needs no admin rights and nothing else installed. The installer is not
code-signed, so SmartScreen warns on first run.

**The virtual audio device is optional and, for now, test-signed.** With it, MaxxDSP captures from its own
"MaxxDSP Audio Device"; without it, the router captures from the Windows default device. Because Microsoft has not signed
the driver yet, Windows loads it only with **test mode on and Secure Boot off**. The installer offers it as an unticked
option for an all-users install, and says so. See [docs/driver-release.md](docs/driver-release.md) for what a public
release needs.

## Build from source

C++20, CMake and Ninja with MSVC (Visual Studio 2022 Build Tools).

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\maxxdsp_tests.exe                       # unit tests
build\maxxdsp_aux_router.exe --ui-smoke       # drives every control, prints SMOKE OK
```

The installer is built with [Inno Setup 6](https://jrsoftware.org/isinfo.php):

```
ISCC.exe /DSourceExe="build\maxxdsp_aux_router.exe" installer\MaxxDSP.iss
```

## Layout

| Path | What is there |
|---|---|
| `src/` | audio core, DSP, routing, device (WASAPI), config |
| `tools/aux_router/` | the router and its native control window |
| `src/driver/maxxdsp_vad/` | the virtual audio driver |
| `installer/` | Inno Setup script and wizard artwork |
| `assets/logo/` | the logo (SVG, PNG, ICO) and the scripts that draw it |
| `docs/` | driver setup, release notes and the design notes of each feature |
| `maxxdsp-rust/` | an unsupported browser demo of the DSP, kept for reference |

## Status

Early (0.1.0). Windows 10, 64-bit, has been tested on real hardware; Windows 11 and Bluetooth or USB output pairs have
not. A saved output delay can be off by up to one device period (about 10 ms) after a restart: run Measure again.

## License

None chosen yet, so by default all rights are reserved.
