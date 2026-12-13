# Output delay alignment — design

## Intent
Voice sounds doubled or smeared because the woofer (AUX 2) and the satellites (AUX 1) play at slightly different times. Each output is a separate device with its own buffer and hardware delay, and the router does not correct for it. Give the user a way to see the mismatch and remove it.

## Goals
- A per-output delay (0–100 ms), adjustable by slider, saved in the settings file.
- A **Test click** that plays a click alternately on AUX 1 and AUX 2 so the user can match by ear.
- A **Measure** button that plays a click on each output, records it with the default microphone, finds each click's arrival time, and sets the sliders so both outputs arrive together.
- A sensible starting value from the delay each output device reports (`IAudioClient::GetStreamLatency`).

## Non-goals
- Lowering total latency (the 80 ms cushion stays; it is a separate change).
- Anything about vocal content in the woofer (crossover work) — the user chose the timing reading.
- Room correction, speaker distance in metres, or per-frequency delay.

## Anti-goals
- A delay that makes the earlier output later while the later one also moves (total delay must grow only by the difference between the outputs).
- Measure running while the user's real audio plays and corrupting the result, or clicks at a loud level.

## Constraints
- All DSP stays in user space; native Win32 window, no HTML UI.
- The router must still work with no driver and with only one output device.
- Settings file stays backward compatible (a missing delay reads as the auto value).

## Approaches considered (user chose all three layers)
- A. Reported latency only: automatic, but Bluetooth and some USB devices under-report, and it cannot see the room.
- B. Microphone measurement: measures what is actually heard, needs a mic and a quiet room.
- C. Manual click and slider: simplest, no mic.
- Chosen: C is the base (slider plus Test click), B fills the sliders, A sets the first value.

## Design
1. **Delay line.** One `DelayLine` per output, applied to the interleaved block just before it is written into that output's ring (in `processChunk`, `tools/aux_router/main.cpp`). The delay is read atomically in samples. At 0 it is a straight copy. Changing it crossfades over a few ms to avoid a click. Maximum 100 ms.
2. **Which side is delayed.** The user-facing control is "AUX 1 delay" and "AUX 2 delay", both 0–100 ms. Measure and the auto value always set the earlier output only, leaving the other at 0, so the total delay grows only by the difference.
3. **Auto value.** After the playback clients start, read each output's `GetStreamLatency` plus buffer length; the difference becomes the starting delay on the faster output. It runs only when the saved setting has no delay yet. Manual and measured values win and are saved.
4. **Test click.** A button on the Routing tab. A short click (about 1 ms, moderate level) goes to AUX 1, then AUX 2, repeating every 0.5 s, injected after the delay line so the user hears the effect of the sliders. A second press stops it.
5. **Measure.** A button on the Routing tab. Steps: pause real audio into the rings, open the default capture device, play three clicks per output at a fixed moderate level, record, then locate each click by cross-correlation with the click. Delay of AUX 1 minus delay of AUX 2 gives the offset. The result sets the sliders. Failures (no mic, mic permission denied, click not found, offset over 100 ms) show a message and change nothing. Real audio resumes afterwards in all cases.
6. **UI.** Two sliders with the existing +/−/reset buttons, plus Test click and Measure buttons and a one-line result ("AUX 2 is 18 ms late; AUX 1 delayed 18 ms").
7. **Control spec.** Two new `Ctl` entries in `ControlSpec.hpp`, in milliseconds, saved as `aux1DelayMs` and `aux2DelayMs`.

## Testing
- Unit: `DelayLine` (exact delay, zero delay is bit-exact, crossfade on change), click locator (finds a click at known offsets, rejects noise), offset-to-sliders rule, settings round-trip and missing-value default.
- UI smoke test covers the new sliders and buttons at every DPI like the existing controls.
- Real hardware: on the SSH test PC with its built-in microphone. Two outputs on one device should measure near 0 ms; a deliberately delayed output should be found.

## Risks and what is left to the builder
- An SSH session may not be allowed to record from the microphone. If it cannot, the Measure logic is verified with a recorded or synthetic signal and the user tries the button on the laptop itself.
- The microphone may pick up the room and laptop speakers differently from an external pair; the result is only as good as the placement.
- Latency reported by drivers can be wrong; this is why auto is only the starting value.
- Click level, repeat count and the correlation threshold are the builder's calls and should be ledgered.
