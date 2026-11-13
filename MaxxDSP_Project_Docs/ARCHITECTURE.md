# MaxxDSP — System Architecture

**Version:** 0.1.0  
**Status:** Proposed baseline

## 1. Architectural overview

MaxxDSP is split into a small kernel-mode virtual audio driver and a user-mode audio platform.

```text
Windows applications / games / browser
                  |
          Windows Audio Engine
                  |
       MaxxDSP virtual render endpoint
          (WDK / SYSVAD-derived)
                  |
       WASAPI loopback capture path
                  |
        MaxxDSP Audio Service
       ┌──────────┼─────────────┐
       |          |             |
   Input graph  DSP graph   Control plane
       |          |             |
       └──────────┼─────────────┘
                  |
          Routing / bus mixer
                  |
       Per-device output workers
       ┌──────────┼─────────────┐
       |          |             |
     WASAPI     WASAPI        WASAPI
     Output 1   Output 2      Output N
       |          |             |
    Speakers    USB DAC      Sub / amp

          WinUI 3 Control Center
                  |
        Authenticated local IPC
                  |
          MaxxDSP Audio Service
```

The exact driver-to-engine transport must be validated with the selected SYSVAD implementation. A practical initial design is a virtual render endpoint captured through WASAPI loopback by the user-mode service. Do not assume a generic driver sample already provides a production-ready transport.

## 2. Process boundaries

### 2.1 Kernel-mode driver
Responsibilities:
- Register virtual audio endpoint(s).
- Advertise supported formats and channel layouts.
- Implement Windows audio streaming using a supported WDK architecture, starting from Microsoft SYSVAD.
- Keep kernel responsibilities narrow and deterministic.

Must not contain:
- General routing graph.
- Complex DSP.
- UI logic.
- File/configuration management.
- Network or cloud functionality.

### 2.2 MaxxDSP Audio Service
Responsibilities:
- Discover virtual and physical audio endpoints.
- Capture virtual render streams.
- Own audio graph lifecycle.
- Run routing, mixing and DSP.
- Open physical output streams using WASAPI.
- Handle sample-rate conversion and clock drift.
- Expose status and control API to UI.

Run with least privilege possible. Separate privileged driver installation from normal runtime service where practical.

### 2.3 DSP and routing libraries
Build as reusable user-mode libraries:
- `maxxdsp-audio-core`
- `maxxdsp-routing`
- `maxxdsp-dsp`
- `maxxdsp-device`
- `maxxdsp-config`

### 2.4 Control Center
WinUI 3 application:
- Reads service state.
- Sends validated control commands.
- Displays meters, device status and latency.
- Does not own real-time audio callbacks.

## 3. Audio graph model

Represent audio processing as a directed graph:

`Source -> Input Node -> Bus -> DSP Nodes -> Output Node -> Device`

Node types:
- Source: virtual endpoint capture, supported capture endpoint, test tone.
- Mixer: sums N inputs with per-input gain.
- Splitter: fans one stream to multiple branches.
- Channel mapper: explicit input-to-output matrix.
- DSP: EQ, filters, compressor, limiter, crossover.
- Output: physical WASAPI endpoint.

Graph edits should be prepared off the real-time thread and swapped atomically at a safe audio block boundary. Use immutable graph snapshots or another proven lock-free handoff strategy.

## 4. Audio format policy

- Internal processing: 32-bit floating-point PCM.
- Initial default: 48 kHz.
- Negotiate endpoint formats; do not assume all hardware supports same rate, channel count or sample format.
- Explicitly represent channel layout (not merely channel count).
- Add resampling at device boundaries.
- Preserve source format metadata where possible.

Initial channel layouts:
- Mono: M
- Stereo: FL, FR
- 2.1: FL, FR, LFE
- 4.1: FL, FR, RL, RR, LFE
- 5.1: FL, FR, FC, LFE, SL, SR (document Windows speaker-mask mapping)
- 7.1: FL, FR, FC, LFE, BL, BR, SL, SR

Validate exact speaker masks and ordering against Windows audio APIs and test signals.

## 5. Multi-device synchronization

Different physical devices generally use independent hardware clocks. MaxxDSP must:
- Maintain a per-device output queue.
- Measure queue fill level and timing.
- Use asynchronous sample-rate conversion / adaptive drift correction.
- Detect underruns and overruns.
- Expose per-output latency and drift diagnostics.
- Avoid claiming sample-accurate synchronization unless measured and supported by hardware.

## 6. Real-time audio rules

Inside audio callbacks:
- No heap allocation or deallocation.
- No file, console or synchronous logging.
- No blocking mutexes, waits or IPC.
- No UI calls.
- No unbounded loops.
- No exceptions crossing callback boundaries.
- Use preallocated buffers and bounded work.
- Record diagnostics into lock-free or bounded queues for non-real-time consumption.

## 7. IPC and control plane

Preferred initial approach:
- Named Pipes for commands, events and configuration requests.
- Shared memory only if profiling proves large telemetry/audio transfer requires it.
- Version all IPC messages.
- Validate message size, type, ranges and permissions.
- Restrict pipe access to intended local users/service identity.
- Do not expose unauthenticated network control.

Example command categories:
- `GetDevices`
- `GetEngineStatus`
- `SetRoutingGraph`
- `SetOutputGain`
- `SetMute`
- `LoadProfile`
- `SaveProfile`
- `GetMeters`

## 8. Configuration

Store user profiles as versioned JSON:
- schema version
- endpoint identifiers (with friendly-name fallback)
- source and output mappings
- channel layouts
- gain and mute state
- DSP parameters
- latency/buffer preferences

Never rely solely on friendly device names; Windows endpoint IDs can change. Handle missing devices gracefully.

## 9. Failure handling

- Physical device removed: mark route unavailable, preserve profile, notify UI.
- Device returns: re-enumerate and offer or perform configured reconnect.
- Engine crash: service recovery policy; driver endpoint must fail safely.
- Invalid profile: reject invalid fields and retain last known-good configuration.
- DSP overload: expose overload/underrun counters; avoid silently corrupting stream.
- Driver update: installer must stop service and manage device package safely.

## 10. Security and reliability

- Keep driver code minimal.
- Use signed driver packages for normal distribution.
- Use test-signing only in isolated development environments.
- Validate all IPC and config inputs.
- Avoid requiring administrator rights for ordinary audio routing after installation where possible.
- Log diagnostics outside real-time callbacks.

## 11. Architecture decisions to record

Create ADRs for:
1. SYSVAD-derived driver model and endpoint transport.
2. WASAPI loopback capture versus custom driver-to-service transport.
3. Audio graph and real-time handoff strategy.
4. Resampler and clock-drift algorithm.
5. UI/service IPC protocol.
6. JUCE usage and licensing.
7. Endpoint count and format strategy.
