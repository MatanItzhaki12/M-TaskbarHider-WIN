<#
.SYNOPSIS
    Prints the project version from CMakeLists.txt (the single source of truth).
#>
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$cmake = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
$match = [regex]::Match($cmake, 'project\(\s*MTaskbarHider\s+VERSION\s+(\d+\.\d+\.\d+)')
if (-not $match.Success) { throw 'Could not find "project(MTaskbarHider VERSION x.y.z" in CMakeLists.txt' }
$match.Groups[1].Value
