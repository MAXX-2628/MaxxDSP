@echo off
rem MaxxDSP Command Prompt Environment Activator

set "MAXXDSP_ROOT=%~dp0.."
set "MAXXDSP_ENV=%~dp0"
set "MAXXDSP_BIN=%~dp0bin"

for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do (
    set "VS_INSTALL_DIR=%%i"
)

if not defined VS_INSTALL_DIR (
    echo [ERROR] Visual Studio Build Tools 2022 not found.
    exit /b 1
)

call "%VS_INSTALL_DIR%\VC\Auxiliary\Build\vcvars64.bat" > nul
set "PATH=%MAXXDSP_BIN%;%PATH%"

echo [OK] MaxxDSP Command Prompt Environment Activated.
echo      MAXXDSP_ROOT : %MAXXDSP_ROOT%
echo      MAXXDSP_ENV  : %MAXXDSP_ENV%
