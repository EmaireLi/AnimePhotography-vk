$ErrorActionPreference = "Stop"

New-Item -ItemType Directory -Force -Path "assets" | Out-Null

function Write-U32LE([System.IO.BinaryWriter]$writer, [uint32]$value) {
    $writer.Write([byte]($value -band 0xff))
    $writer.Write([byte](($value -shr 8) -band 0xff))
    $writer.Write([byte](($value -shr 16) -band 0xff))
    $writer.Write([byte](($value -shr 24) -band 0xff))
}

function Write-KtxRgba8([string]$path, [byte[]]$rgba) {
    $stream = [System.IO.File]::Open($path, [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write)
    try {
        $writer = [System.IO.BinaryWriter]::new($stream)
        $writer.Write([byte[]](0xAB,0x4B,0x54,0x58,0x20,0x31,0x31,0xBB,0x0D,0x0A,0x1A,0x0A))
        Write-U32LE $writer 0x04030201
        Write-U32LE $writer 0x1401
        Write-U32LE $writer 1
        Write-U32LE $writer 0x1908
        Write-U32LE $writer 0x8058
        Write-U32LE $writer 0x1908
        Write-U32LE $writer 2
        Write-U32LE $writer 2
        Write-U32LE $writer 0
        Write-U32LE $writer 0
        Write-U32LE $writer 1
        Write-U32LE $writer 1
        Write-U32LE $writer 0
        Write-U32LE $writer 16
        $writer.Write($rgba)
    }
    finally {
        $stream.Dispose()
    }
}

Write-KtxRgba8 "assets/suzanne0.ktx" ([byte[]](
    220,  72,  72,255, 255, 170,  80,255,
    160,  30,  35,255, 255, 235, 150,255
))

Write-KtxRgba8 "assets/suzanne1.ktx" ([byte[]](
     70, 160, 235,255, 120, 225, 200,255,
     25,  90, 180,255, 190, 245, 255,255
))

Write-KtxRgba8 "assets/suzanne2.ktx" ([byte[]](
    120, 215,  95,255, 245, 230, 100,255,
     45, 150,  60,255, 240, 255, 190,255
))
