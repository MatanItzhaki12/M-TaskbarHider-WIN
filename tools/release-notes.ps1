<#
.SYNOPSIS
    Prints the CHANGELOG.md section of one version, for use as GitHub release notes.
#>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Version)

$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$lines = Get-Content (Join-Path $root 'CHANGELOG.md') -Encoding UTF8
$inSection = $false
$body = foreach ($line in $lines) {
    if ($line -match '^## \[') {
        if ($inSection) { break }
        $inSection = $line -match "^## \[$([regex]::Escape($Version))\]"
        continue
    }
    if ($inSection) { $line }
}
$text = ($body -join "`n").Trim()
if (-not $text) { $text = "M-TaskbarHider v$Version" }
$text + "`n`n---`n**Install:** download and run **M-TaskbarHider-Setup-$Version.exe** " +
    "(no admin rights needed).`n**Portable:** download **M-TaskbarHider.exe** and run it from any local folder.`n" +
    "Verify downloads with ``SHA256SUMS.txt``."
