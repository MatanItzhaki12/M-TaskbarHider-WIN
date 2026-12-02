<#
.SYNOPSIS
    Regenerates the application and tray icons in res/icons.

.DESCRIPTION
    Draws the M-TaskbarHider icon (a monitor whose taskbar is "dissolved")
    at every standard icon size and packs the PNG frames into .ico files.
    Run from the repository root:  powershell -File tools/make-icons.ps1
#>
[CmdletBinding()]
param(
    [string]$OutDir
)

$ErrorActionPreference = 'Stop'
if (-not $OutDir) {
    $scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
    $OutDir = Join-Path $scriptDir '..\res\icons'
}
Add-Type -AssemblyName System.Drawing

function New-RoundedPath([single]$x, [single]$y, [single]$w, [single]$h, [single]$r) {
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = [Math]::Max(1, $r * 2)
    $p.AddArc($x, $y, $d, $d, 180, 90)
    $p.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
    $p.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90)
    $p.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
    $p.CloseFigure()
    return $p
}

# Style: 'active' (blue, taskbar dissolved) or 'paused' (grey, taskbar solid).
function New-IconFrame([int]$size, [string]$style) {
    $bmp = New-Object System.Drawing.Bitmap $size, $size, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.PixelOffsetMode = 'HighQuality'
    $g.Clear([System.Drawing.Color]::Transparent)

    $s = [single]$size
    $pad = [Math]::Max(0.5, $s * 0.04)
    $screenX = $pad; $screenY = $s * 0.10
    $screenW = $s - 2 * $pad; $screenH = $s * 0.66
    $radius = [Math]::Max(1, $s * 0.09)

    if ($style -eq 'paused') {
        $top = [System.Drawing.Color]::FromArgb(255, 132, 141, 156)
        $bottom = [System.Drawing.Color]::FromArgb(255, 96, 104, 118)
    } else {
        $top = [System.Drawing.Color]::FromArgb(255, 66, 145, 255)
        $bottom = [System.Drawing.Color]::FromArgb(255, 26, 86, 196)
    }

    # Screen
    $screen = New-RoundedPath $screenX $screenY $screenW $screenH $radius
    $rect = New-Object System.Drawing.RectangleF $screenX, $screenY, $screenW, $screenH
    $grad = New-Object System.Drawing.Drawing2D.LinearGradientBrush $rect, $top, $bottom, 90
    $g.FillPath($grad, $screen)

    # Stand
    $standBrush = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(255, 150, 158, 172))
    $neckW = $s * 0.14
    $g.FillRectangle($standBrush, ($s - $neckW) / 2, $screenY + $screenH, $neckW, $s * 0.10)
    $baseW = $s * 0.46; $baseH = [Math]::Max(1, $s * 0.07)
    $base = New-RoundedPath (($s - $baseW) / 2) ($s * 0.86) $baseW $baseH ($baseH / 2)
    $g.FillPath($standBrush, $base)

    # Taskbar strip at the bottom of the screen
    $barH = [Math]::Max(2, $s * 0.15)
    $barY = $screenY + $screenH - $barH
    $g.SetClip($screen)
    if ($style -eq 'paused') {
        $solid = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(255, 40, 44, 52))
        $g.FillRectangle($solid, $screenX, $barY, $screenW, $barH)
    } else {
        # Dissolving blocks: the taskbar fading away from left to right.
        $blocks = if ($size -le 20) { 3 } else { 5 }
        $gap = [Math]::Max(1, $s * 0.025)
        $bw = ($screenW - $gap * ($blocks + 1)) / $blocks
        for ($i = 0; $i -lt $blocks; $i++) {
            $alpha = [int](230 - $i * (200 / [Math]::Max(1, $blocks - 1)))
            $b = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb($alpha, 255, 255, 255))
            $g.FillRectangle($b, $screenX + $gap + $i * ($bw + $gap), $barY + $gap, $bw, $barH - 2 * $gap)
            $b.Dispose()
        }
    }
    $g.ResetClip()

    # Subtle outline so the icon reads on light and dark taskbars alike
    if ($size -ge 24) {
        $pen = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(70, 0, 0, 0)), ([Math]::Max(1, $s / 64))
        $g.DrawPath($pen, $screen)
        $pen.Dispose()
    }

    $g.Dispose()
    return $bmp
}

function Write-Ico([string]$path, [int[]]$sizes, [string]$style) {
    $frames = foreach ($size in $sizes) {
        $bmp = New-IconFrame $size $style
        $ms = New-Object System.IO.MemoryStream
        $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
        $bmp.Dispose()
        , @($size, $ms.ToArray())
    }

    $out = New-Object System.IO.MemoryStream
    $w = New-Object System.IO.BinaryWriter $out
    $w.Write([UInt16]0); $w.Write([UInt16]1); $w.Write([UInt16]$frames.Count)
    $offset = 6 + 16 * $frames.Count
    foreach ($f in $frames) {
        $dim = if ($f[0] -ge 256) { 0 } else { $f[0] }
        $w.Write([byte]$dim); $w.Write([byte]$dim)
        $w.Write([byte]0); $w.Write([byte]0)
        $w.Write([UInt16]1); $w.Write([UInt16]32)
        $w.Write([UInt32]$f[1].Length); $w.Write([UInt32]$offset)
        $offset += $f[1].Length
    }
    foreach ($f in $frames) { $w.Write([byte[]]$f[1]) }
    $w.Flush()
    [System.IO.File]::WriteAllBytes($path, $out.ToArray())
    Write-Host "wrote $path"
}

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
Write-Ico (Join-Path $OutDir 'app.ico')         @(16, 20, 24, 32, 40, 48, 64, 128, 256) 'active'
Write-Ico (Join-Path $OutDir 'tray-active.ico') @(16, 20, 24, 32, 40, 48, 64) 'active'
Write-Ico (Join-Path $OutDir 'tray-paused.ico') @(16, 20, 24, 32, 40, 48, 64) 'paused'

# A preview for the README.
$preview = New-IconFrame 256 'active'
$preview.Save((Join-Path $OutDir 'icon-256.png'), [System.Drawing.Imaging.ImageFormat]::Png)
$preview.Dispose()

# Installer artwork (Inno Setup wants 24-bit BMPs; 100% and 200% DPI sizes).
$installerDir = Join-Path (Split-Path -Parent $OutDir) '..\installer'
New-Item -ItemType Directory -Force -Path $installerDir | Out-Null
$installerDir = (Resolve-Path $installerDir).Path

function Save-Bmp24([System.Drawing.Bitmap]$bmp, [string]$path) {
    $flat = New-Object System.Drawing.Bitmap $bmp.Width, $bmp.Height, ([System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
    $g = [System.Drawing.Graphics]::FromImage($flat)
    $g.DrawImage($bmp, 0, 0, $bmp.Width, $bmp.Height)
    $g.Dispose()
    $flat.Save($path, [System.Drawing.Imaging.ImageFormat]::Bmp)
    $flat.Dispose()
    Write-Host "wrote $path"
}

# Small header image: the icon on white.
foreach ($scale in 1, 2) {
    $size = 55 * $scale
    $bmp = New-Object System.Drawing.Bitmap $size, $size
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::White)
    $icon = New-IconFrame ([int]($size * 0.9)) 'active'
    $g.DrawImage($icon, [int]($size * 0.05), [int]($size * 0.05))
    $icon.Dispose(); $g.Dispose()
    Save-Bmp24 $bmp (Join-Path $installerDir "wizard-small-$($scale * 100).bmp")
    $bmp.Dispose()
}

# Large welcome-page banner: blue gradient with the icon and a dissolving bar.
foreach ($scale in 1, 2) {
    $w = 164 * $scale; $h = 314 * $scale
    $bmp = New-Object System.Drawing.Bitmap $w, $h
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $rect = New-Object System.Drawing.Rectangle 0, 0, $w, $h
    $grad = New-Object System.Drawing.Drawing2D.LinearGradientBrush $rect,
        ([System.Drawing.Color]::FromArgb(255, 46, 128, 250)), ([System.Drawing.Color]::FromArgb(255, 18, 52, 128)), 90
    $g.FillRectangle($grad, $rect)
    $iconSize = [int]($w * 0.62)
    $icon = New-IconFrame $iconSize 'active'
    $g.DrawImage($icon, [int](($w - $iconSize) / 2), [int]($h * 0.30))
    $icon.Dispose()
    # "Dissolving taskbar" motif along the bottom.
    $blocks = 6; $gap = 3 * $scale; $barH = 10 * $scale
    $bw = ($w - $gap * ($blocks + 1)) / $blocks
    for ($i = 0; $i -lt $blocks; $i++) {
        $alpha = [int](200 - $i * 34)
        $b = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb($alpha, 255, 255, 255))
        $g.FillRectangle($b, $gap + $i * ($bw + $gap), $h - $barH - $gap * 3, $bw, $barH)
        $b.Dispose()
    }
    $g.Dispose()
    Save-Bmp24 $bmp (Join-Path $installerDir "wizard-large-$($scale * 100).bmp")
    $bmp.Dispose()
}
