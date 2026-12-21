# SPDX-License-Identifier: GPL-3.0-or-later
# Run with PowerShell on Windows to regenerate the checked-in Explorer icons.
# Coordinates use a 32-unit grid. Render each size separately for small-icon details.
using namespace System.Windows
using namespace System.Windows.Media
using namespace System.Windows.Media.Imaging
using namespace System.IO

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationCore
$output = Join-Path $PSScriptRoot '..\..\data\images\filetypes'
[void][Directory]::CreateDirectory($output)
# Qt Quick menus read the first frame. Use 32px for a 16px menu at 200% scaling.
# Explorer and QIcon select the appropriate frame by size.
$sizes = 32, 16, 20, 24, 40, 48, 64, 96, 128, 256
$colors = [ordered]@{
    cplayfile  = '#15ACF1', '#075CCA'
    cplaylist  = '#11B880', '#007554'
    cplaypres  = '#FF903A', '#D43C13'
    cplaymulti = '#B16AF5', '#6932C5'
}

function New-IconFrame([string]$name, [int]$size) {
    $visual = [DrawingVisual]::new()
    $dc = $visual.RenderOpen()
    $dc.PushTransform([ScaleTransform]::new($size / 32, $size / 32))
    $paper = [LinearGradientBrush]::new([Color]$colors[$name][0], [Color]$colors[$name][1], 70)
    $edge = [Pen]::new([Brush]'#34071C43', 1)
    $edge.LineJoin = [PenLineJoin]::Round
    $dc.DrawGeometry($paper, $edge, [Geometry]::Parse(
        'M6,1 H19 L29,11 V28 Q29,31 26,31 H6 Q3,31 3,28 V4 Q3,1 6,1 Z'))
    $dc.DrawGeometry([Brush]'#30082A55', $null, [Geometry]::Parse('M19,1 L29,11 V14 L20,11 Z'))
    $dc.DrawGeometry([Brush]'#C8FFFFFF', $null, [Geometry]::Parse('M19,1 L29,11 H22 Q19,11 19,8 Z'))

    # Keep the C mark out of the smallest list-view icons.
    if ($size -ge 32) {
        $dc.DrawGeometry([Brush]'#E0FFFFFF', $null, [Geometry]::Parse(
            'M11.8,4.2 A3.25,3.25 0 1 0 11.8,8.8 L10.7,7.7 A1.7,1.7 0 1 1 10.7,5.3 Z'))
    }

    $white = [Brushes]::White
    switch ($name) {
        'cplayfile' {
            $dc.DrawGeometry($white, $null, [Geometry]::Parse(
                'M11,13 Q11,11 12.8,12 L24,18 Q25.6,19 24,20 L12.8,26 Q11,27 11,25 Z'))
        }
        'cplaylist' {
            foreach ($y in 12, 18, 24) {
                if ($size -eq 16) {
                    $dc.DrawRectangle($white, $null, [Rect]::new(6, $y, 4, 4))
                    $dc.DrawRectangle($white, $null, [Rect]::new(12, $y, 14, 4))
                } else {
                    $dc.DrawRoundedRectangle($white, $null, [Rect]::new(7, $y, 3.5, 3), 1, 1)
                    $dc.DrawRoundedRectangle($white, $null, [Rect]::new(13, $y, 12, 3), 1, 1)
                }
            }
        }
        'cplaypres' {
            $dc.DrawRoundedRectangle($white, $null, [Rect]::new(6, 12, 20, 2), 1, 1)
            $screen = 'M8,13 H24 V22 H19 L22,27 H19 L16,22 L13,27 H10 L13,22 H8 Z'
            if ($size -ge 32) {
                $screen += ' M11,17 H13 V20 H11 Z M15,15 H17 V20 H15 Z M19,16 H21 V20 H19 Z'
            }
            $dc.DrawGeometry($white, $null, [Geometry]::Parse($screen))
        }
        'cplaymulti' {
            $inset = if ($size -eq 16) { 6 } else { 7 }
            foreach ($x in $inset, (24 - $inset)) {
                foreach ($y in 12, 20) {
                    $dc.DrawRoundedRectangle($white, $null, [Rect]::new($x, $y, 8, 6), 1, 1)
                }
            }
        }
    }
    $dc.Pop()
    $dc.Close()
    $bitmap = [RenderTargetBitmap]::new($size, $size, 96, 96, [PixelFormats]::Pbgra32)
    $bitmap.Render($visual)
    $png = [PngBitmapEncoder]::new()
    $png.Frames.Add([BitmapFrame]::Create($bitmap))
    $stream = [MemoryStream]::new()
    $png.Save($stream)
    return ,$stream.ToArray()
}

foreach ($name in $colors.Keys) {
    $frames = foreach ($size in $sizes) { New-IconFrame $name $size }
    $file = [BinaryWriter]::new([File]::Create((Join-Path $output "$name.ico")))
    try {
        # ICONDIR, followed by one 16-byte ICONDIRENTRY per PNG frame.
        $file.Write([uint16]0)
        $file.Write([uint16]1)
        $file.Write([uint16]$frames.Count)
        $offset = 6 + 16 * $frames.Count
        for ($i = 0; $i -lt $frames.Count; $i++) {
            $dimension = [byte]($sizes[$i] % 256)
            $file.Write($dimension)
            $file.Write($dimension)
            $file.Write([uint16]0)
            $file.Write([uint16]1)
            $file.Write([uint16]32)
            $file.Write([uint32]$frames[$i].Length)
            $file.Write([uint32]$offset)
            $offset += $frames[$i].Length
        }
        foreach ($frame in $frames) { $file.Write($frame) }
    } finally {
        $file.Dispose()
    }
}
