<#
.SYNOPSIS
    MaxxDSP Environment Initializer (PowerShell)
.DESCRIPTION
    Activates the x64 developer toolchain (MSVC, Windows SDK, CMake, Ninja, Git)
    and binds all tooling paths directly into the session.
#>

$ErrorActionPreference = "Stop"

$workspaceRoot = (Get-Item "$PSScriptRoot\..\..").FullName
$envRoot = (Get-Item "$PSScriptRoot\..").FullName
$envBin = Join-Path $envRoot "bin"

# Locate vswhere
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    throw "vswhere.exe not found at $vswhere. Visual Studio Build Tools 2022 is required."
}

# Locate VS installation
$installPath = & $vswhere -latest -products * -property installationPath
if (-not $installPath -or -not (Test-Path $installPath)) {
    throw "Visual Studio installation path could not be resolved."
}

$vcvars = Join-Path $installPath "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $vcvars)) {
    throw "vcvars64.bat not found at $vcvars."
}

Write-Host "==> Initializing MaxxDSP Toolchain Environment from: $installPath" -ForegroundColor Cyan

# Extract environment from vcvars64.bat
$cmd = "`"$vcvars`" > nul && set"
$envLines = cmd.exe /c $cmd

foreach ($line in $envLines) {
    if ($line -match "^([^=]+)=(.*)$") {
        $varName = $matches[1]
        $varVal = $matches[2]
        [System.Environment]::SetEnvironmentVariable($varName, $varVal, [System.EnvironmentVariableTarget]::Process)
    }
}

# Prepend Env\bin to PATH
if ($env:PATH -notlike "*$envBin*") {
    $env:PATH = "$envBin;$env:PATH"
}

# Set MaxxDSP Environment Roots
$env:MAXXDSP_ROOT = $workspaceRoot
$env:MAXXDSP_ENV = $envRoot

Write-Host "[OK] MaxxDSP Environment Activated." -ForegroundColor Green
Write-Host "     MAXXDSP_ROOT : $env:MAXXDSP_ROOT"
Write-Host "     MAXXDSP_ENV  : $env:MAXXDSP_ENV"
