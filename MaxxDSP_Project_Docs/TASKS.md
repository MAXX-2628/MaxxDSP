# MaxxDSP — Development Task Backlog

**Version:** 0.1.0  
**Status values:** Todo, In Progress, Blocked, Review, Done  
**Priority:** P0, P1, P2

This is an initial backlog. Add owner, estimate, target milestone and issue URL during implementation.

## Foundation

| ID | Task | Priority | Depends on | Status |
|---|---|---|---|---|
| MAX-001 | Create Git repository and branch policy | P0 | — | Todo |
| MAX-002 | Install Visual Studio, SDK and WDK | P0 | — | Todo |
| MAX-003 | Create CMake C++ solution skeleton | P0 | MAX-001 | Todo |
| MAX-004 | Build and run GoogleTest sample | P0 | MAX-003 | Todo |
| MAX-005 | Create coding standards and PR template | P1 | MAX-001 | Todo |
| MAX-006 | Approve requirements and architecture baseline | P0 | — | Todo |

## Driver

| ID | Task | Priority | Depends on | Status |
|---|---|---|---|---|
| MAX-010 | Build unmodified Microsoft SYSVAD sample | P0 | MAX-002 | Todo |
| MAX-011 | Document SYSVAD endpoint and streaming model | P0 | MAX-010 | Todo |
| MAX-012 | Create isolated driver test procedure | P0 | MAX-010 | Todo |
| MAX-013 | Implement initial stereo render endpoint | P0 | MAX-011 | Todo |
| MAX-014 | Verify endpoint enumeration and default-device selection | P0 | MAX-013 | Todo |
| MAX-015 | Test driver install, update and uninstall | P0 | MAX-013 | Todo |
| MAX-016 | Design multichannel endpoint formats and masks | P1 | MAX-014 | Todo |

## Audio engine

| ID | Task | Priority | Depends on | Status |
|---|---|---|---|---|
| MAX-020 | Define audio buffer and format types | P0 | MAX-003 | Todo |
| MAX-021 | Implement MMDevice endpoint enumeration | P0 | MAX-020 | Todo |
| MAX-022 | Prototype WASAPI loopback capture from virtual endpoint | P0 | MAX-014, MAX-021 | Todo |
| MAX-023 | Implement one WASAPI physical output | P0 | MAX-020 | Todo |
| MAX-024 | Connect capture to output with bounded buffers | P0 | MAX-022, MAX-023 | Todo |
| MAX-025 | Add format negotiation and conversion | P1 | MAX-024 | Todo |
| MAX-026 | Add device arrival/removal notifications | P1 | MAX-021 | Todo |
| MAX-027 | Add underrun/overrun telemetry | P1 | MAX-024 | Todo |
| MAX-028 | Add multi-output workers | P1 | MAX-024 | Todo |
| MAX-029 | Implement adaptive drift correction | P1 | MAX-028 | Todo |

## Routing and DSP

| ID | Task | Priority | Depends on | Status |
|---|---|---|---|---|
| MAX-040 | Define routing graph schema | P1 | MAX-020 | Todo |
| MAX-041 | Implement channel mapping matrix | P1 | MAX-040 | Todo |
| MAX-042 | Implement splitter and mix bus | P1 | MAX-040 | Todo |
| MAX-043 | Implement gain, mute and solo | P1 | MAX-042 | Todo |
| MAX-044 | Implement profile JSON serialization | P1 | MAX-040 | Todo |
| MAX-045 | Create DSP reference-test harness | P1 | MAX-003 | Todo |
| MAX-046 | Implement low-pass/high-pass filters | P1 | MAX-045 | Todo |
| MAX-047 | Implement parametric EQ | P1 | MAX-045 | Todo |
| MAX-048 | Implement crossover and bass-only bus | P1 | MAX-046, MAX-042 | Todo |
| MAX-049 | Implement limiter and clipping telemetry | P1 | MAX-045 | Todo |
| MAX-050 | Evaluate vocal-reduction approach and document limits | P2 | MAX-045 | Todo |

## Surround

| ID | Task | Priority | Depends on | Status |
|---|---|---|---|---|
| MAX-060 | Define channel layout and Windows speaker masks | P1 | MAX-016 | Todo |
| MAX-061 | Implement mono/stereo downmix and mapping | P1 | MAX-060, MAX-041 | Todo |
| MAX-062 | Implement 2.1 bass management | P1 | MAX-048, MAX-060 | Todo |
| MAX-063 | Implement 4.1 and 5.1 routing | P1 | MAX-060 | Todo |
| MAX-064 | Implement stereo-to-surround upmix matrix | P1 | MAX-063 | Todo |
| MAX-065 | Create channel identification test files | P1 | MAX-060 | Todo |
| MAX-066 | Verify LFE and channel order on target devices | P1 | MAX-063, MAX-065 | Todo |

## Service, IPC and UI

| ID | Task | Priority | Depends on | Status |
|---|---|---|---|---|
| MAX-070 | Define versioned IPC messages | P1 | MAX-006 | Todo |
| MAX-071 | Implement named-pipe service endpoint | P1 | MAX-070 | Todo |
| MAX-072 | Add IPC access control and input validation | P1 | MAX-071 | Todo |
| MAX-073 | Create WinUI 3 application shell | P1 | MAX-006 | Todo |
| MAX-074 | Implement dashboard and device list | P1 | MAX-071, MAX-073 | Todo |
| MAX-075 | Implement routing matrix UI | P1 | MAX-040, MAX-071, MAX-073 | Todo |
| MAX-076 | Implement mixer and meters UI | P1 | MAX-043, MAX-071 | Todo |
| MAX-077 | Implement DSP and surround controls | P1 | MAX-048, MAX-063, MAX-071 | Todo |
| MAX-078 | Implement profile manager UI | P1 | MAX-044, MAX-071 | Todo |

## QA and release

| ID | Task | Priority | Depends on | Status |
|---|---|---|---|---|
| MAX-090 | Add DSP frequency-response tests | P1 | MAX-045 | Todo |
| MAX-091 | Add routing matrix unit tests | P1 | MAX-041 | Todo |
| MAX-092 | Add end-to-end playback test | P0 | MAX-024 | Todo |
| MAX-093 | Add 2-hour audio soak test | P1 | MAX-092 | Todo |
| MAX-094 | Add multi-device drift test | P1 | MAX-029 | Todo |
| MAX-095 | Create installer and uninstall workflow | P1 | MAX-015 | Todo |
| MAX-096 | Establish driver signing/release process | P1 | MAX-015 | Todo |
| MAX-097 | Prepare user and troubleshooting documentation | P1 | — | Todo |

## Definition of task completion

A task is Done only when:
- Implementation is merged.
- Relevant tests pass.
- Failure cases are handled.
- Documentation/configuration is updated.
- No unresolved critical review comments remain.
