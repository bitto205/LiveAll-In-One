# Dev helper: crop a region out of a screenshot so it can be inspected 1:1.
#   ui_crop.ps1 -In shot.png -Out crop.png -X 660 -Y 120 -W 900 -H 900
param(
  [Parameter(Mandatory = $true)][string]$In,
  [Parameter(Mandatory = $true)][string]$Out,
  [int]$X = 0,
  [int]$Y = 0,
  [int]$W = 800,
  [int]$H = 600,
  [int]$MaxW = 0
)

Add-Type -AssemblyName System.Drawing
$src = [System.Drawing.Image]::FromFile((Resolve-Path $In))
Write-Host "source: $($src.Width)x$($src.Height)"
$W = [Math]::Min($W, $src.Width - $X)
$H = [Math]::Min($H, $src.Height - $Y)
$rect = New-Object System.Drawing.Rectangle $X, $Y, $W, $H
$dst = New-Object System.Drawing.Bitmap $W, $H
$gfx = [System.Drawing.Graphics]::FromImage($dst)
$gfx.DrawImage($src, (New-Object System.Drawing.Rectangle 0, 0, $W, $H), $rect,
  [System.Drawing.GraphicsUnit]::Pixel)
$gfx.Dispose()

$final = $dst
if ($MaxW -gt 0 -and $W -gt $MaxW) {
  $h2 = [int][Math]::Round($H * $MaxW / $W)
  $small = New-Object System.Drawing.Bitmap $MaxW, $h2
  $g2 = [System.Drawing.Graphics]::FromImage($small)
  $g2.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
  $g2.DrawImage($dst, 0, 0, $MaxW, $h2)
  $g2.Dispose()
  $dst.Dispose()
  $final = $small
}

$final.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
Write-Host "saved $Out ($($final.Width)x$($final.Height))"
$final.Dispose()
$src.Dispose()
