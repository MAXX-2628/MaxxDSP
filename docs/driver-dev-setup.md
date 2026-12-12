# Driver development setup

How the driver build and test machine was set up, so it can be repeated. The router itself builds on any
normal dev PC; only the kernel driver needs this.

## Test machine (physical, no VM)

A spare Windows 10 22H2 (19045) laptop, local admin, Secure Boot off, reached over SSH. Chosen instead of a
Hyper-V VM because the owner supplied it. Windows 11 is **not** covered by this setup.

Never load an unsigned driver on a machine you use daily. Before the first change a System Restore point
was taken (Enable-ComputerRestore + `Checkpoint-Computer`); take another before each risky step.

## Toolchain (on the test machine)

`winget` does not work over SSH (source error 0x8a15000f) and the Enterprise WDK is behind a licence click-through,
so the pieces were downloaded directly (all Microsoft-signed; check `Get-AuthenticodeSignature`):

1. VS 2022 Build Tools: `https://aka.ms/vs/17/release/vs_BuildTools.exe` with
   `--add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Runtimes.x86.x64.Spectre --add Microsoft.VisualStudio.Component.VC.ATL --add Microsoft.VisualStudio.Component.Windows11SDK.26100`
2. WDK 10.0.26100.6584 (the VS 2022 one): `https://go.microsoft.com/fwlink/?linkid=2335869`, `wdksetup.exe /quiet /norestart`.
3. **The step that is easy to miss:** the WDK installer does not add its MSBuild toolset to Build Tools. Run
   `"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\setup.exe" modify --installPath "<BuildTools>" --quiet --add Component.Microsoft.Windows.DriverKit.BuildTools`
   (otherwise MSBuild fails with MSB8020 for `WindowsKernelModeDriver10.0`).

Long installs over SSH die with the session. Start them with
`Invoke-CimMethod -ClassName Win32_Process -MethodName Create` (a scheduled task stayed "Queued").

Build with `tools/scripts/build_driver.cmd <sln|vcxproj>`. It uses the **64-bit** MSBuild
(`...\MSBuild\Current\Bin\amd64`); the 32-bit one fails on a missing `x86\InfVerif.dll`.
The WDK signs the output with an auto-created `WDKTestCert` certificate.

## Test-signing

```
Import-Certificate signer.cer -CertStoreLocation Cert:\LocalMachine\Root
Import-Certificate signer.cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher
bcdedit /set testsigning on      # then reboot
```

## Installing a root-enumerated virtual device

`pnputil /add-device` exists only on Windows 11. On Windows 10 use the WDK's
`Tools\10.0.26100.0\x64\devcon.exe install <inf> ROOT\<hwid>` for development. The shipped installer needs its
own small device-creation step (SetupAPI), see Task 6 of the plan.

## Spike result (ACX vs PortCls)

| Candidate | Result on Windows 10 22H2 (19045) |
|---|---|
| ACX sample `audio/Acx/Samples/AudioCodec`, built for ACX 1.1 | Driver fails to start (problem 37, DriverEntry 0xC000000D). The box only has `Acx01000.sys` 10.0.19041.1503. |
| Same sample built for ACX 1.0 | Starts DriverEntry, fails AddDevice (problem 31, 0xC0000004). |
| PortCls/WaveRT `audio/simpleaudiosample` (INF lowered from `10.0...22000` to `10.0...19041`) | Installs, shows "Speakers (Virtual Audio Device (WDM) - Simple Audio Sample)". `maxxdsp_driver_selftest --device "Virtual Audio Device"` prints `SELFTEST OK: -40.0 dBFS at 1 kHz`. |

Conclusion: the spike gate for ACX failed on a stock Windows 10 22H2. The driver is built on the PortCls
model, starting from `simpleaudiosample` (see the ledger ruling).
