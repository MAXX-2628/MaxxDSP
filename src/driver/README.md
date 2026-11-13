# MaxxDSP Virtual Audio Device (VAD) Driver Staging

This directory contains the driver package specification, INF configuration, and deployment scripts for the MaxxDSP Virtual Audio Device.

## Stability & Safety Guidelines

Per the MaxxDSP Risk Register (`RISK_REGISTER.md`, R-002 and R-003):
1. **Isolated Test Machine / VM**:
   - Kernel-mode drivers should always be tested on a dedicated test machine, virtual machine (Hyper-V / VirtualBox), or secondary boot environment.
   - Do NOT disable Secure Boot or enable `TESTSIGNING` on primary production workstations.
2. **Microsoft Driver Verifier**:
   - Always run Driver Verifier (`verifier.exe`) against `maxxdsp_vad.sys` during development to catch IRQL violations, deadlocks, and pool leaks before testing user-mode routing.
3. **Keep Kernel Footprint Minimal**:
   - As per `ARCHITECTURE.md`, routing matrices, biquad filters, crossover logic, and configuration parsing live **100% in user space** (`maxxdsp-dsp`, `maxxdsp-routing`, `maxxdsp-service`). The driver only exposes the virtual streaming render endpoint to Windows.

## Driver Package Layout

- `maxxdsp_vad.inf`: WDF/PortCls audio miniport installation definition.
- `tools/scripts/create_test_cert.ps1`: Self-signed test certificate generator.
- `tools/scripts/install_driver.ps1`: Automated staging via `pnputil.exe`.
- `tools/scripts/uninstall_driver.ps1`: Clean driver uninstallation and package purge.
