<#
.SYNOPSIS
    Bumps the project version and rolls the changelog.

.DESCRIPTION
    - Updates project(VERSION) in CMakeLists.txt and the version in res/app.manifest.
    - Renames "## [Unreleased]" in CHANGELOG.md to the new version with today's date
      and opens a fresh, empty "Unreleased" section above it.

.EXAMPLE
    ./tools/bump-version.ps1 -Bump minor
#>
[CmdletBinding()]
param(
    [ValidateSet('patch', 'minor', 'major')]
    [string]$Bump = 'patch'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$current = & (Join-Path $root 'tools/get-version.ps1')
$major, $minor, $patch = $current.Split('.') | ForEach-Object { [int]$_ }

switch ($Bump) {
    'major' { $major += 1; $minor = 0; $patch = 0 }
    'minor' { $minor += 1; $patch = 0 }
    'patch' { $patch += 1 }
}
$next = "$major.$minor.$patch"
$utf8 = New-Object System.Text.UTF8Encoding $false

# CMakeLists.txt
$cmakePath = Join-Path $root 'CMakeLists.txt'
$cmake = [IO.File]::ReadAllText($cmakePath)
$cmake = [regex]::Replace($cmake, '(project\(\s*MTaskbarHider\s+VERSION\s+)\d+\.\d+\.\d+', "`${1}$next")
[IO.File]::WriteAllText($cmakePath, $cmake, $utf8)

# res/app.manifest
$manifestPath = Join-Path $root 'res/app.manifest'
$manifest = [IO.File]::ReadAllText($manifestPath)
$manifest = [regex]::Replace($manifest, '(name="MTaskbarHider" version=")\d+\.\d+\.\d+\.\d+', "`${1}$next.0")
[IO.File]::WriteAllText($manifestPath, $manifest, $utf8)

# CHANGELOG.md
$changelogPath = Join-Path $root 'CHANGELOG.md'
$changelog = [IO.File]::ReadAllText($changelogPath)
if ($changelog -notmatch '## \[Unreleased\]') { throw 'CHANGELOG.md has no "## [Unreleased]" section' }
$date = Get-Date -Format 'yyyy-MM-dd'
$changelog = $changelog -replace '## \[Unreleased\]', "## [Unreleased]`n`n## [$next] - $date"
[IO.File]::WriteAllText($changelogPath, $changelog, $utf8)

Write-Host "Version bumped: $current -> $next"
