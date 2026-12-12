# MaxxDSP Virtual Audio Driver: Design

Status: draft for approval. Date: 2026-12-12.

## Intent and why

Today the router captures whatever plays on the Windows default device. The product the owner wants works like Voicemeeter: Windows apps play to a **MaxxDSP virtual output device**, our own driver is that device, and the router takes the audio from it and splits it to separate physical outputs (satellites and woofer). The owner chose to **build the driver ourselves** (no third-party cable) and to **ship it to everyone**, not only to test machines.

## Goals

1. A signed Windows driver that adds one render endpoint named exactly `MaxxDSP Audio Device` (the name the router already looks for in `tools/aux_router/main.cpp`).
2. Apps play to it like any speaker; the router captures it with the existing WASAPI loopback client (`src/device/WasapiCaptureClient.cpp`, which already feeds a silent keep-alive stream to the loopback clock).
3. The installer (`installer/MaxxDSP.iss`) installs and removes the driver, so a normal user never touches a command line.
4. The router tells the user plainly when the driver is missing or unhealthy, and keeps today's fallback (capture the default device).

## Non-goals

- Any DSP, routing, EQ or settings in the kernel. All of it stays in user space (`ARCHITECTURE.md`).
- A virtual microphone / capture endpoint, multiple virtual devices, or an ASIO driver (possible later, not now).
- Support for Windows 7/8 or 32-bit Windows.
- Windows Update distribution (needs the full hardware certification programme). We ship the driver inside our own installer.

## Anti-goals (failure even if it "works")

- A driver that can blue-screen the PC, leak pool memory, or leave the system with no sound after uninstall.
- Making an unsigned or test-signed driver the thing real users get.
- Leaving the Windows default output pointing at a device that no longer exists after a crash or uninstall.

## Constraints

- **Kernel code, high blast radius.** Every build is tested in a virtual machine with test-signing before any real PC (`src/driver/README.md`: never test-sign on a production machine).
- **Signing is mandatory to ship.** Windows 10/11 load only signed kernel drivers. Shipping to others needs a Microsoft Partner Center hardware account and attestation signing. Microsoft's docs say the account must have an EV code-signing certificate ([code-signing requirements](https://learn.microsoft.com/windows-hardware/drivers/dashboard/code-signing-reqs)); Microsoft's own Q&A moderators say EV is currently the only supported path ([Q&A](https://learn.microsoft.com/en-us/answers/questions/5688020/how-to-submit-a-virtual-audio-driver-to-microsoft)). **Plan on an EV certificate.** This is the owner's purchase and identity check; Claude cannot do it.
- **Tooling.** The Windows Driver Kit (WDK) is not installed on this PC (only the normal SDK). It must be installed (admin, large) to compile.
- **Windows versions.** The owner's PC runs Windows 11. Target Windows 10 22H2 and Windows 11.
- No new runtime dependencies for the router; the driver ships inside the existing installer.

## Approaches considered

| | What | For | Against |
|---|---|---|---|
| **A. ACX (recommended)** | KMDF driver using Microsoft's Audio Class eXtensions, started from Microsoft's ACX sample in the `Windows-driver-samples` repo | Microsoft says ACX 1.1 is "recommended for all new driver development" ([ACX version overview](https://learn.microsoft.com/windows-hardware/drivers/audio/acx-version-overview)); the version table lists Windows 10 2004 and later, so it covers Windows 10 22H2 and Windows 11; far less code than PortCls, so a smaller bug surface in the kernel | Newer, fewer community examples; a virtual (no hardware) device needs care with the ACX circuit/stream model |
| B. PortCls from SYSVAD | The classic WDM audio miniport model, cut down from the SYSVAD sample | Most examples and Q&A exist; SYSVAD is Microsoft's complete reference, including loopback handling ([SYSVAD](https://learn.microsoft.com/en-us/samples/microsoft/windows-driver-samples/sysvad-virtual-audio-device-driver-sample)); this is what `ARCHITECTURE.md` already names | Large sample to prune; a lot of kernel code to own and audit; older model |
| C. Third-party virtual cable | Capture from VB-CABLE or similar | Fast, no kernel code, no signing | The owner ruled this out; redistribution licence limits |

**Decision (Claude's call, owner delegated: "find the best one"): A, ACX.** A render-only device with loopback is the smallest possible driver, and ACX lets Microsoft's framework carry most of the audio plumbing. **Fallback: B**, if the ACX spike (phase 1) shows the sample cannot be reduced to a virtual render endpoint in reasonable time. The rest of the design does not change between A and B, because the router only sees a render endpoint called `MaxxDSP Audio Device`.

## Design

```
apps -> [MaxxDSP Audio Device]  (our driver: accepts and discards frames)
              |  WASAPI loopback (audio engine copies the stream out)
              v
        maxxdsp_aux_router.exe  -> crossover / EQ / modules -> AUX 1 and AUX 2 physical outputs
```

- **Driver:** one render endpoint, 2 channels, 16/24-bit PCM and 32-bit float, 44.1 / 48 / 96 kHz. It consumes frames at the device clock and drops them. No custom IOCTL, no shared buffers: loopback is done by the Windows audio engine, so no extra path into the kernel.
- **Router, existing:** finds the device by name, sets it as the Windows default (`--no-switch-default` opts out), restores the original default on exit and on logoff.
- **Router, new:** a driver health check at start (device present, state active) with a plain message in the window; a "driver missing" state that links to the install step; if the process dies, the next start restores a stale default.
- **Installer, new:** a `[Run]`/`[Code]` step that stages the signed driver package with `pnputil` (needs admin, so the install runs elevated only when the driver component is selected), and an uninstall step that restores the default device then removes the package. `install_driver.ps1` / `uninstall_driver.ps1` become the tested building blocks.
- **Package contents:** `.sys`, `.inf`, `.cat` (signed by Microsoft after attestation). The existing `src/driver/maxxdsp_vad.inf` is a placeholder written for a PortCls model and will be replaced.

## Work phases (each ends in something testable)

1. **Environment and spike.** Install WDK and a Hyper-V Windows 11 VM with test-signing; build Microsoft's ACX sample unchanged; load it in the VM. Done when its endpoint appears in Sound settings and plays.
2. **MaxxDSP Audio Device.** Reduce the sample to one render endpoint with our name, IDs and formats; remove everything else. Done when the router captures a test tone played to it in the VM, loopback silent-stream case included.
3. **Hardening.** Driver Verifier clean run, 12-hour play soak, rapid enable/disable, sample-rate changes, sleep/resume, uninstall leaves no device.
4. **Installer and router integration.** Driver step in the Inno installer, health check, stale-default recovery; tested in the VM (test-signed).
5. **Signing and release (owner-gated).** Owner buys the EV certificate, completes Partner Center identity verification; Claude prepares the submission package; Microsoft returns the attestation-signed driver; final installer built with it and tested on a clean physical Windows 10 and Windows 11 machine.

## What only the owner can do

- Buy the EV code-signing certificate and finish Microsoft's identity verification (days to weeks; the primary contact must be an individual).
- Enable Hyper-V and provide a Windows 11 ISO; approve the large admin install of the WDK.
- Decide the publisher name that will appear in the driver signature and SmartScreen.

## Risks

| Risk | Mitigation |
|---|---|
| Kernel bug crashes the PC | VM-only until phase 4; Driver Verifier; minimal code; never run on the owner's main PC before signing |
| ACX sample does not reduce to a virtual device | Fallback to the PortCls/SYSVAD path (B) at the end of phase 1 |
| EV approval is slow or refused | Phases 1 to 4 are independent of it; release waits, development does not |
| Antivirus / SmartScreen warnings | Sign the installer too (a separate, ordinary code-signing certificate decision) |
| Loopback delivers nothing while no app plays | Existing silent keep-alive render stream in `WasapiCaptureClient.cpp` |

## Left to the builder

Exact ACX circuit layout, the final supported format list, hardware ID and GUIDs, INF details, version numbering for the driver package, and the names of the new test scripts.

## Open questions for the owner (answers change the work, none block phases 1 to 3)

1. Publisher name for the signature (a person or a company)?
2. Is a Windows 11 VM acceptable as the test bed, or is there a spare physical PC?
