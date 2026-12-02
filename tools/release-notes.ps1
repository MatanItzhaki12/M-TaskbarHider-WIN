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
$text + "`n`n---`nDownload **M-TaskbarHider.exe**, put it in a local folder and run it. " +
    "Verify the download with ``SHA256SUMS.txt``."
