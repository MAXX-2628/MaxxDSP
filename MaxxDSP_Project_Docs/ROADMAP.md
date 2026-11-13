# MaxxDSP — Development Roadmap

**Version:** 0.1.0  
**Planning estimate:** 28–36 weeks for an experienced, focused team. Reforecast after the first end-to-end audio path.

## Roadmap principles

- Prove the driver and audio path before building the full UI.
- Build vertical slices that can be tested end to end.
- Do not add endpoints or DSP features before the underlying stream path is stable.
- Re-estimate based on measured complexity, not optimistic task guesses.

## Phase plan

| Phase | Indicative duration | Main work | Exit gate |
|---|---:|---|---|
| 0. Foundation | 2 weeks | Repo, requirements, architecture, toolchain | Clean build and approved baseline |
| 1. Driver proof | 3–5 weeks | SYSVAD study, stereo endpoint, install | Windows enumerates endpoint reliably |
| 2. First audio path | 3–5 weeks | Loopback capture, one WASAPI output | Audio plays through physical device |
| 3. Multi-device | 3–5 weeks | Multiple output workers, resampling, drift | Stable multi-output test |
| 4. Routing MVP | 3–4 weeks | Buses, matrix, channel map, profiles | User-configurable routes work |
| 5. DSP MVP | 3–4 weeks | Filters, EQ, crossover, bass route | DSP reference tests pass |
| 6. Surround MVP | 2–4 weeks | Mono/stereo, 2.1, 4.1, 5.1 | Channel test files pass |
| 7. Control Center | 4–6 weeks | UI, IPC, meters, profile controls | Main workflows usable |
| 8. Hardening | 3–4 weeks | Compatibility, soak, performance | Release gates pass |
| 9. Release | 1–2 weeks | Signing, installer, docs | Release candidate install verified |

Durations overlap in places and should not be summed mechanically. Driver, engine and UI work can proceed in parallel only after interfaces are agreed.

## Milestones

- **M1 — Foundation:** repository and build pipeline operational.
- **M2 — Virtual endpoint:** Windows recognizes MaxxDSP playback endpoint.
- **M3 — First audio:** virtual endpoint audio reaches one physical output.
- **M4 — Multi-output:** two physical outputs operate with drift monitoring/correction.
- **M5 — Routing:** configurable source-to-bus-to-output graph works.
- **M6 — DSP:** bass-only route, filters and EQ pass tests.
- **M7 — Surround:** channel mapping and 5.1 playback verified.
- **M8 — UI beta:** routing and DSP controlled through Control Center.
- **M9 — RC:** stability, compatibility, signing and installer gates pass.

## MVP release definition

MVP should include:
- One virtual stereo render endpoint.
- One physical output route.
- Stable audio engine.
- Basic device discovery and recovery.
- Minimal service diagnostics.
- Installer for controlled test systems.

Do not define MVP as all planned 5.1/7.1, multiple virtual endpoints and full DSP. Those belong to subsequent milestones.

## Release sequence

| Release | Scope |
|---|---|
| 0.1.0 | Build foundation and driver proof |
| 0.2.0 | First end-to-end audio path |
| 0.3.0 | Multi-output and routing prototype |
| 0.4.0 | DSP and bass management |
| 0.5.0 | 5.1 processing and Control Center alpha |
| 0.8.0 | Feature-complete beta |
| 0.9.0 | Release candidate |
| 1.0.0 | First stable release |

## Replanning triggers

Re-estimate schedule if:
- SYSVAD endpoint behavior differs from expected transport.
- Driver signing/distribution requirements change.
- Multiple-device clock drift is worse than expected.
- Target hardware requires unsupported formats.
- UI/service IPC needs redesign.
- A requirement expands beyond approved scope.
