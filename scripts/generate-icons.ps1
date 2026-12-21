# Generates resources/shrike.ico and resources/shrike.png from
# resources/shrike_orig.png.
# Requires Windows PowerShell with System.Drawing (runs on Windows only).
# Usage: pwsh -File scripts/generate-icons.ps1

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Definition
$resourcesDir = Resolve-Path (Join-Path $scriptDir "..\resources")
$sourcePath = Join-Path $resourcesDir "shrike_orig.png"

if (-not (Test-Path $sourcePath)) {
  throw "Source icon not found: $sourcePath"
}

$sourceImage = [System.Drawing.Image]::FromFile($sourcePath)

function New-IconPng([int]$size) {
  $bmp = New-Object System.Drawing.Bitmap $size, $size, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.Clear([System.Drawing.Color]::Transparent)
  $g.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceOver
  $g.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
  $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
  $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
  $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality

  $attributes = New-Object System.Drawing.Imaging.ImageAttributes
  $attributes.SetWrapMode([System.Drawing.Drawing2D.WrapMode]::TileFlipXY)

  $destRect = New-Object System.Drawing.Rectangle(0, 0, $size, $size)
  $g.DrawImage(
    $sourceImage,
    $destRect,
    0, 0, $sourceImage.Width, $sourceImage.Height,
    [System.Drawing.GraphicsUnit]::Pixel,
    $attributes)

  $ms = New-Object System.IO.MemoryStream
  $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
  $bytes = $ms.ToArray()

  $ms.Dispose()
  $attributes.Dispose()
  $g.Dispose()
  $bmp.Dispose()
  return $bytes
}

# 256x256 PNG for Linux / desktop environments.
$pngBytes = New-IconPng 256
$pngPath = Join-Path $resourcesDir "shrike.png"
[System.IO.File]::WriteAllBytes($pngPath, $pngBytes)
Write-Host "Wrote $pngPath"

# Multi-resolution ICO (PNG-compressed entries, supported on Windows Vista+).
$sizes = @(16, 24, 32, 48, 64, 128, 256)
$images = @()
foreach ($s in $sizes) {
  $images += [pscustomobject]@{ Size = $s; Data = [byte[]](New-IconPng $s) }
}

$icoPath = Join-Path $resourcesDir "shrike.ico"
$fs = [System.IO.File]::Create($icoPath)
$bw = New-Object System.IO.BinaryWriter($fs)

$bw.Write([uint16]0)               # reserved
$bw.Write([uint16]1)               # type: icon
$bw.Write([uint16]$sizes.Count)    # image count

$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $images.Count; $i++) {
  $size = $images[$i].Size
  $data = $images[$i].Data
  $bw.Write([byte]($(if ($size -ge 256) { 0 } else { $size })))
  $bw.Write([byte]($(if ($size -ge 256) { 0 } else { $size })))
  $bw.Write([byte]0)               # color count
  $bw.Write([byte]0)               # reserved
  $bw.Write([uint16]1)             # planes
  $bw.Write([uint16]32)            # bit count
  $bw.Write([uint32]$data.Length)  # bytes in resource
  $bw.Write([uint32]$offset)       # image offset
  $offset += $data.Length
}
for ($i = 0; $i -lt $images.Count; $i++) {
  $data = $images[$i].Data
  $bw.Write($data, 0, $data.Length)
}
$bw.Flush()
$bw.Dispose()
$fs.Dispose()
$sourceImage.Dispose()
Write-Host "Wrote $icoPath"
