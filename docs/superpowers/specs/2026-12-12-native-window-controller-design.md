# Native Windows controller for the AUX router (design)

Status: proposed, awaiting approval. Date: 2026-12-12.
Builds on branch `aux-router-followups` (ModuleChain, RouterSettings, device persistence); merge that first.

## Intent and why

The owner does not want any HTML/browser UI. The C++ router `maxxdsp_aux_router` is the real engine;
today it is controlled only by a web page served from a built-in HTTP server and opened in Edge.
The owner wants a native Windows application window instead. Approach chosen by the owner: a native
Win32 window inside the C++ router (not a Rust port, not a separate controller process).

## Goals

1. Starting `maxxdsp_aux_router.exe` opens one native window that controls everything the web page
   controlled: routing mode, crossover and woofer shaping, AUX 1 tone, gains, mutes/solo/phase/test tone,
   EQ (10 bands + presets), Dynamic Bass, Compressor (+ presets), Convolver, output-device pickers,
   Reset Defaults, and live meters (input, AUX 1, AUX 2, compressor gain reduction).
2. No browser, no localhost port, no HTML in the shipped router.
3. Every control keeps its current range, clamping and effect (the ranges in `ModuleChain` and the
   router's existing clamps stay the single source of truth).
4. Settings keep saving to `%APPDATA%\MaxxDSP\aux_router.json`.

## Non-goals

- Dark theme, tray icon, global hotkeys, installer, localisation.
- WinUI 3 / WPF / .NET (not installed on this machine; not needed).
- Remote or scripted control over HTTP (see Consequences).
- Changing any DSP behaviour.

## Anti-goals (a failure even if it "works")

- Dragging a slider causes an audio glitch or dropout (the UI thread must only call the existing short
  setters, never hold `dspMutex` for long, never do device I/O on the audio thread).
- A control shown in the window that has no audible effect (the dead woofer-volume knob in the web page
  is the cautionary example: the page posted `aux2GainDb`, the router only read `wooferGainDb`).
- Blurry or clipped window at 125% / 150% display scaling.
- Meters that flicker or lag visibly.

## Constraints

- C++20, MSVC, CMake + Ninja, no new dependencies (Win32 + Common Controls v6 only, enabled by manifest).
- Real-time audio thread untouched; the UI thread owns the window and reaches the engine only through the
  same setters the HTTP handler used.
- The router must still run headless (`--no-gui`) as a console program.
- Existing tests (59 C++) keep passing.

## Approaches considered

| | Description | Verdict |
|---|---|---|
| **A. Win32 window inside the router (chosen)** | Plain Win32 + common controls, one process, setters called directly. | Smallest change, no new toolchain, no IPC. |
| B. Separate native controller talking to the router | A second exe over the named pipe / HTTP. | Two processes and a protocol for no benefit here. |
| C. Rust UI/engine | Port audio I/O and router logic to Rust, build a Rust window. | Largest job; rewrites tested engine. Declined by the owner. |

## Design

### Structure

- `tools/aux_router/ControlSpec.hpp` (new, header-only, unit tested): one table describing every numeric
  control: id, label, min, max, step, unit, default. The window builds its sliders from this table and the
  tests check the table against `ModuleChain` / router ranges, so the range lives in one place.
- `tools/aux_router/RouterControl.hpp` (new): a small interface the window talks to:
  `Snapshot status()` (all current values and meters) and typed setters
  (`setCrossover(float)`, `setRoutingMode(int)`, `toggleMute(...)`, `reset()`, `selectDevices(a1, a2)`, ...).
  `main.cpp` implements it with the lambdas and atomics it already has. The old HTTP handler's body
  becomes these methods, so there is one implementation of each control, not two.
- `tools/aux_router/ControlWindow.cpp/.hpp` (new): the Win32 window. Tab control with panels
  Routing, EQ, Dynamic Bass, Compressor, Convolver; header with four meters. Standard controls:
  trackbars with a value label, check boxes, combo boxes, push buttons, owner-drawn meter bars.
  A 50 ms `WM_TIMER` refreshes meters and values from `status()`; user edits are not overwritten while
  a slider is being dragged.
- `main.cpp`: GUI mode runs the window's message loop on the main thread; autosave polling, device
  re-configuration and `--seconds` exit move onto that timer. `--no-gui` keeps today's console loop.
- Removed: `HttpServer.hpp`, `tools/aux_router/web/index.html` (moved, see next point), the Edge launch,
  `--port`, and the `/api/*` handlers.
- Rust simulator: it embeds the page with `include_str!`. **My call:** move the page to
  `maxxdsp-rust/web/index.html` so the Rust crate still builds, label it an unsupported demo, and leave the
  C++ router free of any HTML. If the owner wants the Rust demo and page deleted outright, that is a
  separate, trivial follow-up.

### Look

Standard Windows visual styles (Common Controls v6), Segoe UI 9 pt, per-monitor DPI aware, fixed-size
window about 900 x 640 at 100% scale.

```
+- MaxxDSP -------------------------------------------------+
| In ####..  AUX1 ###...  AUX2 #####.   Comp GR -4.2 dB      |
| [Routing][EQ][Dynamic Bass][Compressor][Convolver]         |
|  Mode [Dual split v]   AUX1 out [Speakers v] AUX2 [..v]    |
|  Crossover  ----o---- 100 Hz     Slope [24 dB/oct v]       |
|  Woofer gain ---o---- +6 dB      Curve [Harman tilt v]  ...|
|  [ ] Mute AUX1  [ ] Mute AUX2  [ ] Phase  [ ] Test tone    |
|                          [Reset defaults]                  |
+------------------------------------------------------------+
```

## Consequences the owner should know

- No more browser or phone control and no `curl` scripting: the HTTP API goes away. (If remote control is
  wanted later it is a new feature.)
- Verification moves from `curl` to an automated UI smoke mode (`--ui-smoke`): the exe creates the window,
  drives each control through window messages, reads the values back from the router, and exits non-zero
  on any mismatch. This also makes the window testable without a human.

## Testing

- Unit: `ControlSpec` table matches the real ranges; clamping of every setter; `RouterControl` fake used to
  test value/label formatting helpers.
- `--ui-smoke` end-to-end run in the build as a manual/CI step.
- Manual by the owner on real outputs: look, DPI scaling, sound.

## Risks

- `main.cpp` is ~1,400 lines of mixed concerns; extracting `RouterControl` is the riskiest edit. Mitigation:
  move the handler bodies one control group at a time, keeping the 59 existing tests and the smoke mode green.
- Win32 layout code is verbose; the `ControlSpec` table keeps it small.

## Left to the builder

- Exact pixel layout and tab contents beyond the sketch.
- Slider step sizes where the web page's feel differs (use the old knob ranges).
- Compressor preset values (copy from the page: Mix Glue, Punchy Slam, Gentle Leveler) and EQ preset names.

## Calls made after a builder read-through (mine, not agreed)

- **Process type:** the exe stays a console-subsystem program so `--no-gui` still works. In GUI mode it hides
  its console window at start (`--console` keeps it visible for debugging). No switch to `WinMain`.
- **Closing the window** takes the same clean-shutdown path as Ctrl+C today: final settings save, restore of
  the original Windows default playback device, then exit.
- **Device list for the pickers** comes from `RouterControl::devices()` (friendly names, same order as the
  console's numbered list); selecting one calls the existing reconfigure path, which already survives
  unplugged devices.
