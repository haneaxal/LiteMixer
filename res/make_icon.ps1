# Generates res\app.ico: the LiteMixer icon (accent rounded square with three
# white sliders), same drawing as MakeIcon() in src\app.cpp, at several sizes.
# Run once:  powershell -ExecutionPolicy Bypass -File res\make_icon.ps1
Add-Type -AssemblyName System.Drawing
$sizes = 16, 20, 24, 32, 40, 48, 64, 256
$pngs = @()
foreach ($sz in $sizes) {
    $bmp = New-Object System.Drawing.Bitmap $sz, $sz
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'; $g.PixelOffsetMode = 'Half'
    $k = $sz / 16.0
    # rounded square with a vertical gradient (accent-hi -> accent)
    $r = New-Object System.Drawing.RectangleF (0.5 * $k), (0.5 * $k), (15 * $k), (15 * $k)
    $d = 8 * $k
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $p.AddArc($r.X, $r.Y, $d, $d, 180, 90); $p.AddArc($r.Right - $d, $r.Y, $d, $d, 270, 90)
    $p.AddArc($r.Right - $d, $r.Bottom - $d, $d, $d, 0, 90); $p.AddArc($r.X, $r.Bottom - $d, $d, $d, 90, 90); $p.CloseFigure()
    $lb = New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.PointF 0, -1), (New-Object System.Drawing.PointF 0, ($sz + 1)), ([System.Drawing.Color]::FromArgb(225, 85, 66)), ([System.Drawing.Color]::FromArgb(217, 43, 19))
    $g.FillPath($lb, $p)
    # three sliders
    $pen = New-Object System.Drawing.Pen ([System.Drawing.Color]::White), ([Math]::Max(1.0, 1.3 * $k))
    $pen.StartCap = 'Round'; $pen.EndCap = 'Round'
    $xs = 4.6, 8.0, 11.4; $ks = 10.0, 6.0, 8.6
    for ($i = 0; $i -lt 3; $i++) {
        $g.DrawLine($pen, [float]($xs[$i] * $k), [float](3.5 * $k), [float]($xs[$i] * $k), [float](12.5 * $k))
        $g.FillEllipse([System.Drawing.Brushes]::White, [float](($xs[$i] - 1.8) * $k), [float](($ks[$i] - 1.8) * $k), [float](3.6 * $k), [float](3.6 * $k))
    }
    $g.Dispose()
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
    $pngs += , $ms.ToArray()
}
# ICO file = header + one directory entry per size + PNG images
$out = New-Object System.IO.MemoryStream
$w = New-Object System.IO.BinaryWriter $out
$w.Write([UInt16]0); $w.Write([UInt16]1); $w.Write([UInt16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $s = $sizes[$i]; $b = if ($s -ge 256) { 0 } else { $s }
    $w.Write([Byte]$b); $w.Write([Byte]$b); $w.Write([Byte]0); $w.Write([Byte]0)
    $w.Write([UInt16]1); $w.Write([UInt16]32)
    $w.Write([UInt32]$pngs[$i].Length); $w.Write([UInt32]$offset)
    $offset += $pngs[$i].Length
}
foreach ($png in $pngs) { $w.Write($png) }
[System.IO.File]::WriteAllBytes((Join-Path $PSScriptRoot 'app.ico'), $out.ToArray())
"Wrote app.ico"
