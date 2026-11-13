# MaxxDSP — Technology Stack

**Version:** 0.1.0  
**Status:** Proposed; validate dependency versions and licenses before adoption.

## 1. Stack summary

| Layer | Selection | Reason |
|---|---|---|
| Main language | C++20 | Native Windows audio and DSP |
| Driver | Windows WDK, SYSVAD sample as reference | Windows virtual audio endpoint |
| Audio capture/playback | WASAPI | Native Windows audio client APIs |
| Device discovery | MMDevice API | Endpoint enumeration and notifications |
| DSP | JUCE DSP and custom C++ | Filters and audio processing |
| UI | C# / WinUI 3 | Native Windows desktop interface |
| IPC | Named Pipes initially | Local control communication |
| Build | CMake + Visual Studio | Reproducible native builds |
| Tests | GoogleTest | Unit and integration tests |
| Logging | spdlog | Structured non-real-time diagnostics |
| Config | JSON (nlohmann/json or equivalent) | Human-readable profiles |
| Installer | WiX Toolset | Windows installation package |
| Debugging | WinDbg, Visual Studio | Driver and user-mode debugging |
| Version control | Git | Source and release management |

## 2. Driver

- Use current supported Windows Driver Kit and matching SDK.
- Start from Microsoft's Windows driver samples, especially SYSVAD.
- Treat SYSVAD as a learning/reference sample, not a production-ready drop-in driver.
- Choose and document the exact streaming model and endpoint topology.
- Keep routing and DSP outside kernel mode.
- Establish driver signing and test-signing workflow early.

## 3. Windows audio APIs

### WASAPI
Use `IAudioClient` / `IAudioClient3` where supported, render clients for output, and loopback capture for the virtual render endpoint where validated. Use event-driven buffering where appropriate.

### MMDevice API
Use `IMMDeviceEnumerator` and endpoint notifications to discover devices and react to state changes.

### Format handling
Use Windows audio format structures and explicit channel masks. Do not infer channel semantics from channel count alone.

## 4. DSP

JUCE DSP may provide:
- IIR and FIR filter building blocks.
- Parametric EQ components.
- Gain and dynamics utilities.
- Resampling utilities where suitable.

Custom code is still needed for:
- Routing graph.
- Channel matrix.
- Bus mixer.
- Per-device clock drift correction.
- Product-specific bass management and surround policy.

Review JUCE licensing and distribution obligations before deciding whether to ship JUCE components.

## 5. UI and service

- WinUI 3 / Windows App SDK for Control Center.
- C# view models and UI services.
- Native C++ service/engine with a versioned IPC contract.
- Keep UI updates off audio threads.
- Named Pipes for control and telemetry; consider shared memory only after profiling.

## 6. Build and repository

- CMake for C++ libraries and test targets.
- Visual Studio generator for Windows development.
- Pin toolchain and dependency versions.
- Use separate build configurations for Debug, Release and driver test builds.
- Keep driver project packaging aligned with WDK tooling; do not assume every driver artifact is naturally built through the same CMake path.

## 7. Quality and diagnostics

- GoogleTest for unit tests.
- Audio reference files and deterministic generated test tones for DSP validation.
- spdlog for service/installer diagnostics, never synchronously in real-time callbacks.
- WinDbg for kernel debugging.
- ETW/WPR/WPA where useful for performance analysis.

## 8. Dependency policy

For each third-party dependency:
- Record version and source.
- Record license and notices.
- Pin a known-good revision.
- Review security advisories.
- Avoid unmaintained packages.
- Do not vendor binaries without provenance.

## 9. Alternatives requiring ADR

| Decision | Current choice | Alternative |
|---|---|---|
| UI | WinUI 3 | Qt 6 |
| DSP | JUCE DSP + custom | Fully custom DSP |
| IPC | Named Pipes | RPC or shared memory transport |
| Driver baseline | SYSVAD-derived | Other WDK-supported audio driver architecture |
| Build | CMake + VS | MSBuild-only |

## 10. Initial development machine

Recommended:
- Windows 11 x64 development workstation.
- Visual Studio with C++ desktop workload.
- Matching Windows SDK and WDK.
- CMake and Git.
- Separate test machine where possible.
- Test audio hardware: onboard audio, USB DAC, and multi-output interface if available.

Do not disable Secure Boot or BitLocker on a normal production machine to test an unsigned driver. Use an isolated test environment and follow Microsoft's driver testing guidance.
