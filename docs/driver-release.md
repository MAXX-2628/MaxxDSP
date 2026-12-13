# Releasing the MaxxDSP virtual audio driver

Windows only loads a kernel driver on other people's PCs if Microsoft has signed it. The test-signed build used in
development (`docs/driver-dev-setup.md`) loads only on machines with test-signing on. Everything below that needs an
account, a certificate or money is the owner's; the repository side is done.

## What the owner has to do

1. **Decide the publisher name.** It appears in the driver's signature, in Device Manager and in the installer
   (`AppPublisher` in `installer/MaxxDSP.iss`, `ProviderName` in `maxxdsp_vad.inx`; both say `MaxxDSP` today).
2. **Buy an EV code-signing certificate** from a CA Microsoft lists (DigiCert, GlobalSign, Sectigo, SSL.com ...). The
   hardware programme requires an EV certificate; Azure Trusted Signing was reported not to replace it, check the
   current rules. The CA verifies the legal entity first, so this takes days, not minutes.
3. **Register for the Windows Hardware Developer Program** in Partner Center with that organisation and upload the
   certificate's public part on the dashboard's *Manage certificates* page.
4. **Build and pack:** on the driver build machine, `tools\scripts\build_driver.cmd src\driver\maxxdsp_vad\MaxxdspVad.sln`,
   then `tools\scripts\package_driver.ps1`. That writes `dist\driver-submission\maxxdsp_vad.cab` holding exactly
   `maxxdsp_vad.sys` and `maxxdsp_vad.inf`.
5. **Sign the cab** with the EV certificate (`signtool sign` with the CA's token, SHA-256). An unsigned cab is rejected.
6. **Submit** it in Partner Center (*Hardware > Submit new hardware > attestation signing*, Windows 10 and 11 x64),
   wait for the result, and download the signed package. It contains the same files plus Microsoft's `.cat`.
7. **Build the installer** with the signed package in a folder:
   `ISCC /DDriverDir=<folder> /DSourceExe=<router exe> /DDevInstExe=<maxxdsp_devinst.exe> installer\MaxxDSP.iss`.
8. **Test on clean physical machines** with test-signing off, Windows 10 and Windows 11: one `MaxxDSP Audio Device`,
   `maxxdsp_driver_selftest` prints `SELFTEST OK`, the router window shows the driver as installed, and uninstalling
   removes the device and leaves sound working.

## Limits to know

- Attestation signing covers Windows 10 and 11 desktop. It does not publish through Windows Update; distribution is
  through the installer. Windows Update needs a full HLK/WHCP submission, a bigger project.
- Every driver change needs a new submission. Keep the driver small and stable.
- This build has been tested on Windows 10 22H2 only. Windows 11 is untested.

## Shipping without Microsoft's signature (MaxxDSP's own certificate)

Until the steps above are done, the driver can ship signed by our own self-signed certificate. This is a stopgap, not
a replacement: Windows loads such a driver only in *test-signing mode*.

1. Once, on the build PC: `tools\scripts\new_signing_cert.ps1` creates the key (`%USERPROFILE%\.maxxdsp\maxxdsp_signing.pfx`,
   password-protected, never committed) and the public `maxxdsp_signing.cer`. Back the .pfx up: whoever holds it can sign
   drivers that every PC trusting the certificate accepts.
2. After each driver build: `tools\scripts\sign_driver.ps1` signs `maxxdsp_vad.sys` and `.cat` and copies the `.cer`
   into the package folder. Pass that folder to the installer as `DriverDir`.
3. The installer's driver task then (admin, opt-in): refuses when Secure Boot is on (Windows will not allow test mode),
   trusts the certificate in the machine's Root and Trusted Publishers stores, turns on test-signing, installs the
   device and asks for a restart. Uninstall removes the certificate and turns test-signing off again (only if the
   installer turned it on).

Costs to tell users: a "Test Mode" mark on the desktop, a restart, Secure Boot must be off, and some anti-cheat and
banking software refuses to run in test mode. Tested end to end on Windows 10 22H2 (Secure Boot off): install with
test-signing off exits 3010, the device works after the restart, uninstall restores everything. Windows 11 untested.

### Building the installer with the driver

```
# 1. Build + test-sign the driver (on the test PC: src\driver\build_driver.cmd), copy maxxdsp_vad.{sys,inf,cat} into one folder
# 2. Sign it with your key (adds maxxdsp_signing.cer to that folder)
powershell -File tools\scripts\sign_driver.ps1 -Package <folder>
# 3. Build the installer
ISCC.exe /DSourceExe=<build>\maxxdsp_aux_router.exe /DDevInstExe=<build>\maxxdsp_devinst.exe /DDriverDir=<folder> installer\MaxxDSP.iss
```

The installer's driver option works for an all-users (administrator) install only. Both driver scripts re-start themselves
as 64-bit PowerShell because the installer launches the 32-bit one, which cannot see `bcdedit`.
