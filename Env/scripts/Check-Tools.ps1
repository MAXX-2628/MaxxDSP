<#
.SYNOPSIS
    Verify and report the status of all tools in the MaxxDSP Env.
#>

. "$PSScriptRoot\Init-Environment.ps1"

Write-Host "`n==> Verifying Tool Inventory:" -ForegroundColor Cyan

$tools = @(
    @{ Name = "MSVC Compiler (cl.exe)"; Command = "cl.exe"; Arg = "" },
    @{ Name = "MSVC Linker (link.exe)"; Command = "link.exe"; Arg = "" },
    @{ Name = "CMake (cmake.exe)"; Command = "cmake.exe"; Arg = "--version" },
    @{ Name = "Ninja (ninja.exe)"; Command = "ninja.exe"; Arg = "--version" },
    @{ Name = "Git (git.exe)"; Command = "git.exe"; Arg = "--version" }
)

foreach ($tool in $tools) {
    $cmd = Get-Command $tool.Command -ErrorAction SilentlyContinue
    if ($cmd) {
        Write-Host "  [OK] $($tool.Name)" -ForegroundColor Green
        Write-Host "       Location: $($cmd.Source)" -ForegroundColor DarkGray
        if ($tool.Arg) {
            try {
                $ver = (& $tool.Command $tool.Arg 2>&1 | Select-Object -First 1)
                Write-Host "       Version : $ver" -ForegroundColor DarkGray
            } catch {
                # Ignore
            }
        }
    } else {
        Write-Host "  [MISSING] $($tool.Name)" -ForegroundColor Red
    }
}

# Optional .NET check
$dotnetCmd = Get-Command dotnet.exe -ErrorAction SilentlyContinue
if ($dotnetCmd) {
    $sdks = & dotnet.exe --list-sdks 2>&1
    if ($LASTEXITCODE -eq 0 -and $sdks) {
        Write-Host "  [OK] .NET SDK" -ForegroundColor Green
        Write-Host "       Location: $($dotnetCmd.Source)" -ForegroundColor DarkGray
        Write-Host "       SDKs    : $($sdks -join ', ')" -ForegroundColor DarkGray
    } else {
        Write-Host "  [OPTIONAL] .NET Runtime found but SDK not configured (needed only for WinUI 3 frontend)" -ForegroundColor Yellow
    }
}

Write-Host ""
