# MaxxDSP — Software Requirements Specification

**Version:** 0.1.0  
**Status:** Draft; requirements require review and prioritization.

Priority labels: **P0** = MVP blocker, **P1** = first full release, **P2** = later enhancement.

## 1. Product scope

MaxxDSP provides Windows virtual playback endpoints and a user-mode audio engine for routing, mixing, DSP and multi-device playback.

## 2. Functional requirements

### 2.1 Virtual audio driver

- **FR-DRV-001 (P0):** Windows shall enumerate at least one MaxxDSP virtual playback endpoint.
- **FR-DRV-002 (P0):** User shall be able to select the endpoint as Windows default playback device.
- **FR-DRV-003 (P0):** Driver shall advertise documented PCM formats and channel layouts.
- **FR-DRV-004 (P1):** Product shall support a multichannel virtual endpoint suitable for 5.1.
- **FR-DRV-005 (P1):** Product shall support independently configurable virtual endpoints.
- **FR-DRV-006 (P2):** Product may expose a 7.1 endpoint after 5.1 validation.

### 2.2 Device management

- **FR-DEV-001 (P0):** Service shall enumerate active render endpoints.
- **FR-DEV-002 (P0):** UI shall show endpoint name, state and supported format information where available.
- **FR-DEV-003 (P0):** Service shall detect device arrival and removal.
- **FR-DEV-004 (P1):** User shall select physical output for each route.
- **FR-DEV-005 (P1):** Service shall recover or report route state after device reconnection.
- **FR-DEV-006 (P1):** Product shall support multiple physical outputs, subject to hardware and synchronization limits.

### 2.3 Audio engine

- **FR-AUD-001 (P0):** Service shall capture audio submitted to MaxxDSP virtual render endpoint.
- **FR-AUD-002 (P0):** Service shall play captured audio through one physical render endpoint.
- **FR-AUD-003 (P0):** Engine shall use preallocated audio buffers.
- **FR-AUD-004 (P1):** Engine shall support internal 32-bit float processing.
- **FR-AUD-005 (P1):** Engine shall negotiate endpoint formats and resample as required.
- **FR-AUD-006 (P1):** Engine shall expose underrun, overrun and processing-load counters.
- **FR-AUD-007 (P1):** Engine shall handle physical endpoint removal without crashing.

### 2.4 Routing and mixing

- **FR-ROUTE-001 (P1):** User shall route one source to multiple output buses.
- **FR-ROUTE-002 (P1):** User shall mix multiple sources into one bus.
- **FR-ROUTE-003 (P1):** User shall map individual input channels to output channels.
- **FR-ROUTE-004 (P1):** Each bus shall provide independent gain and mute.
- **FR-ROUTE-005 (P1):** Each bus shall provide solo where meaningful.
- **FR-ROUTE-006 (P1):** User shall save and load routing profiles.
- **FR-ROUTE-007 (P2):** User shall create additional logical AUX buses.
- **FR-ROUTE-008 (P2):** Product shall support routing graph presets.

### 2.5 DSP

- **FR-DSP-001 (P1):** Product shall provide configurable low-pass, high-pass and band-pass filters.
- **FR-DSP-002 (P1):** Product shall provide parametric EQ.
- **FR-DSP-003 (P1):** Product shall provide configurable crossover frequencies and slopes.
- **FR-DSP-004 (P1):** Product shall create a bass-only bus using low-pass filtering.
- **FR-DSP-005 (P1):** Product shall provide output gain and peak limiting.
- **FR-DSP-006 (P2):** Product shall provide compressor and phase inversion.
- **FR-DSP-007 (P2):** Product may provide vocal-reduction processing with clearly stated limitations.
- **FR-DSP-008 (P1):** DSP parameters shall be saved in profiles.

### 2.6 Channel layouts and surround

- **FR-SUR-001 (P1):** Product shall support mono and stereo channel mapping.
- **FR-SUR-002 (P1):** Product shall support 2.1 bass-managed output.
- **FR-SUR-003 (P1):** Product shall support 4.1 and 5.1 routing layouts.
- **FR-SUR-004 (P2):** Product shall support 7.1 routing layout.
- **FR-SUR-005 (P1):** Product shall provide configurable stereo downmix.
- **FR-SUR-006 (P1):** Product shall provide configurable stereo upmix to surround speakers.
- **FR-SUR-007 (P1):** Product shall expose LFE routing and crossover settings.
- **FR-SUR-008 (P1):** Product shall identify upmixed channels as generated channels, not discrete source channels.

### 2.7 Control Center

- **FR-UI-001 (P1):** UI shall show engine and device status.
- **FR-UI-002 (P1):** UI shall provide device selection and route configuration.
- **FR-UI-003 (P1):** UI shall provide mixer controls and level meters.
- **FR-UI-004 (P1):** UI shall provide DSP and crossover controls.
- **FR-UI-005 (P1):** UI shall provide profile save/load.
- **FR-UI-006 (P2):** UI shall provide spectrum analyzer and advanced diagnostics.

## 3. Non-functional requirements

- **NFR-PERF-001:** Real-time callbacks shall not perform blocking I/O or unbounded work.
- **NFR-PERF-002:** Engine shall report buffer size, estimated latency and dropout counters.
- **NFR-STAB-001:** Engine shall pass a 2-hour playback soak test on reference hardware without audible dropout attributable to MaxxDSP.
- **NFR-STAB-002:** Device removal/reconnection shall not crash the service.
- **NFR-MEM-001:** Long-duration playback shall not show unbounded memory growth.
- **NFR-SEC-001:** IPC shall be local, permission-controlled and input-validated.
- **NFR-SEC-002:** Release driver packages shall meet applicable Windows signing requirements.
- **NFR-MAINT-001:** Driver, engine, DSP and UI shall have documented module interfaces.
- **NFR-UX-001:** Core routing tasks shall be achievable through UI without manually editing JSON.
- **NFR-COMPAT-001:** Supported Windows versions and hardware combinations shall be explicitly listed per release.

## 4. Acceptance criteria for MVP

1. Windows lists MaxxDSP virtual playback endpoint.
2. User can set it as default playback device.
3. Audio reaches one selected physical output.
4. Engine reports device state and basic audio diagnostics.
5. No callback allocation or blocking operations are found in review.
6. Installer and uninstaller work on clean test systems.
7. Automated tests cover format conversion and basic routing.

## 5. Important product limitations

- Low-pass bass extraction removes frequencies above crossover; it does not perfectly separate musical bass instruments from vocals.
- Vocal reduction is source-dependent and cannot guarantee clean vocal removal.
- Stereo-to-5.1 is an upmix, not recovery of original discrete surround channels.
- Multiple unrelated DACs have independent clocks; software can correct drift but cannot promise identical physical timing on all hardware.
- Supported formats and endpoint behavior must be validated on actual Windows builds and devices.

## 6. Traceability

Every requirement must map to:
- One or more implementation issues.
- One or more tests.
- A milestone/release.
- A status: proposed, approved, implemented, verified or deferred.
