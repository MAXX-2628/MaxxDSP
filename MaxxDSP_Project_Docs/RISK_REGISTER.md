# MaxxDSP — Risk Register

**Version:** 0.1.0  
**Review cadence:** Weekly during active development

Scoring: Probability and impact are Low / Medium / High. Ratings are initial estimates and must be revised with evidence.

| ID | Risk | Probability | Impact | Mitigation | Owner |
|---|---|---|---|---|---|
| R-001 | SYSVAD sample requires significant adaptation | Medium | High | Build sample first; prove endpoint and transport before product code | Driver lead |
| R-002 | Driver bug causes system instability | Medium | Critical | Keep driver small; isolated test machine; Driver Verifier and WinDbg workflow | Driver lead |
| R-003 | Driver signing/distribution delays release | High | High | Investigate signing requirements and certificate path early | Release lead |
| R-004 | WASAPI loopback behavior differs from assumptions | Medium | High | Build a dedicated proof of concept and document limitations | Audio lead |
| R-005 | Independent device clocks cause drift | High | High | Per-device queues, adaptive resampling and drift tests | Audio lead |
| R-006 | Audio crackling from buffer underruns | Medium | High | Preallocation, callback profiling, bounded processing and telemetry | Audio lead |
| R-007 | Sample-rate/channel format mismatch | Medium | High | Explicit format negotiation and conversion tests | Audio lead |
| R-008 | Incorrect channel order or speaker mask | Medium | High | Canonical layouts and channel-identification assets | DSP lead |
| R-009 | CPU load grows with DSP graph complexity | Medium | Medium | Profile early; optimize hot paths; set graph limits | DSP lead |
| R-010 | Vocal removal expectations exceed algorithm capability | High | Medium | State limitations; separate bass extraction from vocal reduction | Product lead |
| R-011 | JUCE licensing or dependency terms conflict with distribution | Medium | High | Legal/license review before shipping; record notices | Technical lead |
| R-012 | UI and engine IPC become tightly coupled | Medium | Medium | Versioned protocol and integration tests | UI lead |
| R-013 | Device IDs change after reconnect/update | Medium | Medium | Persist endpoint IDs with fallback matching and user confirmation | Audio lead |
| R-014 | Scope expands before MVP audio path works | High | High | Enforce MVP gates and change control | Project lead |
| R-015 | Target hardware combinations are too broad | Medium | High | Publish tested hardware matrix; prioritize reference devices | QA lead |
| R-016 | Real-time callback performs blocking work | Medium | Critical | Coding rules, review checklist, instrumentation and tests | Technical lead |
| R-017 | Service privilege or IPC permissions are too broad | Low | High | Least privilege, pipe ACLs, input validation and security review | Technical lead |
| R-018 | Installer leaves stale driver/device state | Medium | High | Test clean install, upgrade, rollback and uninstall on snapshots | Release lead |

## Risk response process

1. Review open risks weekly.
2. Assign one accountable owner per risk.
3. Record evidence, trigger conditions and mitigation status.
4. Create an issue for mitigation work.
5. Escalate any Critical-impact risk immediately.
6. Reassess probability and impact after each milestone.

## Current top risks

1. Proving SYSVAD endpoint-to-user-mode capture path.
2. Stable multi-device synchronization.
3. Driver signing and installation lifecycle.
4. Real-time safety and glitch-free playback.
5. Keeping initial release scope controlled.
