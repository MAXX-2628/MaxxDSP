@echo off
rem Build a driver solution/project with the WDK from a plain shell. Run this on the driver build machine
rem (VS 2022 Build Tools + Windows SDK/WDK 10.0.26100, see docs/driver-dev-setup.md).
rem
rem   build_driver.cmd <solution-or-vcxproj> [Release|Debug]
rem
rem Prints "BUILD OK" or the first error line; exit code 0 or 1. Full output: build_driver.log next to the project.
setlocal
if "%~1"=="" goto :usage
set "CFG=%~2"
if "%CFG%"=="" set "CFG=Release"
rem 64-bit MSBuild: the 32-bit one cannot load the WDK's x86 InfVerif.dll (it is not installed).
set "MSB=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\amd64\MSBuild.exe"
if not exist "%MSB%" goto :nomsbuild
set "LOG=%~dp1build_driver.log"
"%MSB%" "%~1" /t:Rebuild /p:Configuration=%CFG% /p:Platform=x64 /m /nologo /v:m > "%LOG%" 2>&1
if errorlevel 1 goto :failed
echo BUILD OK
exit /b 0

:usage
echo usage: build_driver.cmd ^<solution-or-vcxproj^> [Release^|Debug]
exit /b 1

:nomsbuild
echo BUILD FAILED: 64-bit MSBuild not found, see docs/driver-dev-setup.md
exit /b 1

:failed
for /f "usebackq delims=" %%L in (`findstr /i /c:"error" "%LOG%"`) do (
  echo %%L
  goto :done
)
:done
echo BUILD FAILED, full log: %LOG%
exit /b 1
