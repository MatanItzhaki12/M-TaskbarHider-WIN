<#
.SYNOPSIS
    Compiles the Inno Setup installer for an already-built M-TaskbarHider.exe.

.EXAMPLE
    ./tools/build-installer.ps1 -Exe build/Release/M-TaskbarHider.exe -OutDir dist
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Exe,
    [string]$OutDir = 'dist',
    [string]$Version
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
if (-not $Version) { $Version = & (Join-Path $root 'tools/get-version.ps1') }

$iscc = @(
    (Get-Command iscc.exe -ErrorAction SilentlyContinue).Source,
    "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
    "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1

if (-not $iscc) {
    throw 'Inno Setup 6 (ISCC.exe) not found. Install it: winget install JRSoftware.InnoSetup'
}

$exePath = (Resolve-Path $Exe).Path
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$outPath = (Resolve-Path $OutDir).Path

& $iscc /Q "/DAppVersion=$Version" "/DSourceExe=$exePath" "/O$outPath" (Join-Path $root 'installer/M-TaskbarHider.iss')
if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE" }
Get-Item (Join-Path $outPath "M-TaskbarHider-Setup-$Version.exe")
