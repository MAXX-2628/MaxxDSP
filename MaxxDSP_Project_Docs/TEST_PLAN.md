# MaxxDSP — Test Plan

**Version:** 0.1.0  
**Status:** Draft

## 1. Objectives

Verify correctness, stability, audio quality, performance, device recovery, driver installation and user workflows.

## 2. Test environments

Maintain a documented matrix:
- Windows 11 x64 supported builds.
- Windows 10 only if explicitly included in release scope.
- Onboard audio codec.
- USB DAC.
- Multi-output USB/interface hardware where available.
- Stereo speakers/headphones.
- 2.1 and 5.1 hardware or channel analyzer/test capture.
- Different endpoint sample rates and channel capabilities.

Use an isolated test machine for kernel driver development. Record OS build, driver version, hardware IDs, firmware and audio settings for each test run.

## 3. Test levels

### Unit tests
- Channel matrix math.
- Gain and mixing.
- Buffer bounds.
- Format conversion.
- Routing graph validation.
- JSON schema validation.
- DSP filter response and stability.
- Resampler behavior.

### Integration tests
- Driver endpoint enumeration.
- WASAPI loopback capture.
- Physical output initialization.
- Capture-to-playback flow.
- Service/UI IPC.
- Device removal and reconnection.
- Profile save/load.

### System tests
- Windows default playback selection.
- Multiple applications playing through endpoint.
- Multiple physical outputs.
- 2.1 and 5.1 channel mapping.
- Installer, upgrade, rollback and uninstall.

### Performance and soak tests
- CPU usage under representative graph load.
- Memory usage over extended playback.
- Buffer underruns/overruns.
- Latency measurement.
- Multi-device clock drift.
- 2-hour minimum soak for release gate; longer overnight soak for release candidates.

## 4. Audio test signals

Use generated deterministic signals:
- Sine waves at known frequencies and amplitudes.
- Frequency sweeps.
- Impulse response.
- White/pink noise at safe digital levels.
- Distinct per-channel tones.
- Stereo correlated and anti-correlated signals.
- Multitone and clipping test signals.

Keep test assets and expected measurements version-controlled where licensing permits.

## 5. Functional test cases

| ID | Test | Expected result |
|---|---|---|
| T-001 | Install driver on clean test system | Endpoint enumerates; no unexpected device errors |
| T-002 | Set MaxxDSP as default playback | Windows accepts selection |
| T-003 | Play test tone through virtual endpoint | Tone reaches selected physical output |
| T-004 | Change physical output | New output starts; old stream closes cleanly |
| T-005 | Disconnect active output | Service remains alive and reports unavailable route |
| T-006 | Reconnect output | Route recovers according to configured policy |
| T-007 | Route source to two outputs | Both receive expected signal |
| T-008 | Mix two sources | Output equals expected gain-weighted sum |
| T-009 | Map stereo to mono | Correct documented downmix |
| T-010 | Bass-only route | Frequencies above configured low-pass are attenuated to specification |
| T-011 | 5.1 channel identification | Each channel reaches correct physical channel |
| T-012 | Save and reload profile | Graph and parameters restore correctly |
| T-013 | Invalid profile | Rejected safely; last known-good profile retained |
| T-014 | Uninstall | Driver and application removed per documented policy |

## 6. DSP validation

- Measure filter magnitude response at passband, cutoff and stopband.
- Verify crossover summation and phase behavior.
- Check EQ gain and frequency settings.
- Check limiter threshold and release behavior.
- Check no NaN/Inf values under extreme but valid inputs.
- Verify channel isolation and crosstalk against defined tolerances.
- Compare output against reference implementation or expected mathematical result.

Define numeric tolerances before declaring each DSP test pass.

## 7. Real-time safety review

Code review and instrumentation must verify:
- No heap allocation in audio callbacks.
- No blocking locks or waits in callbacks.
- No synchronous disk, console or logging calls.
- No UI or IPC calls from callbacks.
- Bounded processing per audio block.
- Buffer sizes and channel counts validated.
- Callback errors safely handled.

## 8. Performance metrics

Record:
- CPU utilization per process.
- Audio callback execution time.
- Buffer duration and queue depth.
- Estimated end-to-end latency.
- Underrun and overrun counts.
- Per-device clock drift correction.
- Memory usage and trend.
- Device recovery time.

Do not publish a universal latency promise; publish measurements with test hardware and settings.

## 9. Release gates

Release candidate must:
1. Pass all P0 tests.
2. Pass all P1 tests included in release scope.
3. Complete 2-hour soak without MaxxDSP-attributable audible dropouts.
4. Show no unbounded memory growth.
5. Pass install, upgrade and uninstall tests.
6. Pass device removal/reconnect tests.
7. Pass driver signing and package validation requirements.
8. Have no unresolved critical or high-severity defects.

## 10. Defect severity

- **Critical:** system crash, data loss, security issue, driver instability.
- **High:** audio path unusable, severe corruption, repeated dropouts.
- **Medium:** feature malfunction with workaround.
- **Low:** cosmetic issue or minor usability defect.

Every defect should include reproduction steps, OS build, hardware, logs, graph/profile and expected versus actual behavior.
