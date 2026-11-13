# MaxxDSP — Master Project Plan

**Project:** MaxxDSP  
**Product:** Windows virtual audio, routing, mixing and DSP platform  
**Target:** Windows 10/11 x64 (exact minimum builds to be confirmed)  
**Status:** Planning  
**Plan version:** 0.1.0  
**Last updated:** 2026-11-13

## 1. Vision

Build a reliable Windows audio platform that exposes virtual playback endpoints, captures audio submitted to those endpoints, processes and routes audio in user mode, and plays it through one or more physical audio devices.

The product combines:
- Virtual audio endpoints visible in Windows sound settings.
- Multi-input and multi-output routing.
- Independent AUX buses and channel mapping.
- Mono, stereo, 2.1, 4.1, 5.1 and 7.1 workflows.
- DSP including EQ, crossover, bass extraction, dynamics and channel processing.
- A desktop control application for routing, monitoring and profiles.

## 2. Goals

1. Provide at least one stable virtual playback endpoint.
2. Deliver audio from the virtual endpoint to one selected physical output.
3. Route one source to multiple physical outputs.
4. Mix multiple sources into configurable buses.
5. Support independent channel mapping, gain, mute and solo.
6. Provide bass management and configurable low-pass/high-pass crossover.
7. Support stereo downmix and configurable surround upmix.
8. Maintain stable playback across devices with different sample rates and hardware clocks.
9. Provide recoverable device disconnect/reconnect behavior.
10. Ship with installer, uninstaller, diagnostics and documentation.

## 3. Non-goals for initial release

- Bit-perfect playback across independently clocked devices simultaneously.
- Guaranteed phase/time alignment across unrelated USB and onboard DACs.
- Perfect vocal removal from arbitrary stereo mixes.
- Encoding/decoding every proprietary surround format.
- macOS or Linux support.
- Kernel-mode DSP effects unless a later requirement proves them necessary.

## 4. Product principles

- Keep kernel-mode driver small; perform routing and DSP in user mode.
- Never allocate memory, perform file I/O, log synchronously, or wait on locks in real-time audio callbacks.
- Make audio formats, channel layouts and routing explicit.
- Prefer measured latency and stability over marketing claims.
- Keep driver, engine, DSP, service and UI independently testable.
- Treat driver installation and signing as first-class release requirements.

## 5. Scope and workstreams

| Workstream | Scope | Primary deliverable |
|---|---|---|
| Driver | SYSVAD-derived virtual render endpoint(s) | Signed/testable driver package |
| Audio engine | Endpoint capture, physical playback, buffers, clocks | Stable audio path |
| Routing | Inputs, buses, matrix, outputs | Configurable routing graph |
| DSP | Filters, EQ, dynamics, bass management | DSP modules |
| Surround | Channel layouts, upmix/downmix, LFE | Channel processing |
| Control plane | Windows service, IPC, configuration | Reliable control API |
| UI | WinUI 3 control center | User-facing application |
| QA/release | Testing, installer, diagnostics | Release candidate |

## 6. Delivery phases

1. **Foundation:** repository, build, coding standards, requirements and architecture.
2. **Driver proof of concept:** SYSVAD-derived stereo render endpoint recognized by Windows.
3. **First audio path:** virtual endpoint audio reaches one physical output.
4. **Multi-output engine:** device discovery, independent output streams, resampling and drift handling.
5. **Routing and mixer:** buses, matrix, channel mapping, gain, mute and solo.
6. **DSP:** filters, EQ, crossover, bass extraction, limiter and metering.
7. **Surround:** channel layouts, downmix/upmix and LFE management.
8. **Control Center:** device, routing, mixer, DSP and profile pages.
9. **Hardening:** soak tests, device recovery, performance and compatibility.
10. **Release:** signing, installer, upgrade/uninstall and documentation.

## 7. Milestones and exit criteria

| ID | Milestone | Exit criteria |
|---|---|---|
| M1 | Foundation complete | Clean clone builds; requirements and architecture reviewed |
| M2 | Virtual endpoint | Windows enumerates endpoint; driver install/remove tested |
| M3 | First audio path | Test tone and system audio play through one physical device |
| M4 | Multi-output | Two or more outputs play with measured drift correction |
| M5 | Routing MVP | Matrix routes, mix buses and profiles work |
| M6 | DSP MVP | EQ, crossover and bass-only route pass reference tests |
| M7 | Surround MVP | Channel mapping and 5.1 test signals verified |
| M8 | UI beta | Core workflows usable without editing config files |
| M9 | Release candidate | Stability, security, installer and compatibility gates pass |

## 8. Schedule estimate

A focused team with Windows driver and real-time audio experience may need roughly 28–36 weeks for a first substantial release. A solo developer or a developer learning WDK/audio simultaneously should expect a longer schedule. Re-estimate after M3, when the first end-to-end audio path is proven.

## 9. Roles

| Role | Responsibilities |
|---|---|
| Technical lead | Architecture, interfaces, code review, release decisions |
| Windows driver engineer | WDK, SYSVAD, endpoint formats, signing |
| Audio engine engineer | WASAPI, buffering, device lifecycle, synchronization |
| DSP engineer | Filters, EQ, crossover, dynamics, test references |
| UI engineer | WinUI 3, view models, accessibility |
| QA engineer | Driver, audio quality, soak, compatibility and installer tests |

One person may hold multiple roles. Do not assume staffing or budget until confirmed.

## 10. Quality targets to baseline

Initial targets are engineering goals, not guarantees:
- No audible glitches in defined reference scenarios during a 2-hour soak test.
- No unbounded memory growth during long playback.
- No blocking operations in real-time callbacks.
- Configurable buffer sizes and reported end-to-end latency.
- Stable operation at 48 kHz / 32-bit float internal processing.
- CPU and latency measured on documented reference hardware.

## 11. Governance

- Every feature has an issue, acceptance criteria and tests.
- Architecture changes require an ADR (Architecture Decision Record).
- Changes to driver interfaces require compatibility review.
- Release branches are protected; changes land through reviewed pull requests.
- Update `CHANGELOG.md` for user-visible changes.
- Keep known limitations visible in release notes.

## 12. Open decisions

- Minimum supported Windows build and editions.
- Whether Windows 10 remains in scope at release.
- Initial virtual endpoint count and channel formats.
- Supported physical output combinations and maximum simultaneous devices.
- Whether microphone/capture virtual endpoints are in MVP.
- License and distribution model for JUCE and other dependencies.
- Code signing certificate and distribution method.
