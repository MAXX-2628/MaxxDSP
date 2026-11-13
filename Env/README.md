# MaxxDSP — Centralized Toolchain & Environment (`Env`)

All project tools, build shims, environment scripts, and localized dependencies are managed exclusively inside this `Env/` directory.

## Directory Structure

```
Env/
├── Activate.ps1          # PowerShell activator (exports MSVC, WinSDK, CMake, Ninja)
├── activate.bat          # CMD prompt activator
├── bin/                  # Centralized tool shims & portable executables
│   ├── cmake.cmd         # CMake 3.31.6 entrypoint
│   ├── ninja.cmd         # Ninja 1.12.1 entrypoint
│   └── cl.cmd            # MSVC x64 C++ compiler entrypoint
├── scripts/
│   ├── Init-Environment.ps1  # Core environment loader (reads vswhere / vcvars64)
│   └── Check-Tools.ps1       # Tool inventory and diagnostic verifier
├── tools/                # Downloaded/portable developer utilities
└── packages/             # Localized packages, modules, or artifacts
```

## How to Activate the Environment

### In PowerShell
```powershell
. .\Env\Activate.ps1
```

### In Windows Command Prompt (cmd)
```cmd
call Env\activate.bat
```

## Verification

Run the tool inventory script:
```powershell
powershell -ExecutionPolicy Bypass -File Env\scripts\Check-Tools.ps1
```
