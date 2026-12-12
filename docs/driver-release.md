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
