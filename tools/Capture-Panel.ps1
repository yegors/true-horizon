# Save the frame on the panel's screen as a PNG, over USB.
#   .\tools\Capture-Panel.ps1 -Port <panel port> -OutputPath .build/panel.png
#   .\tools\Capture-Panel.ps1 -Port <panel port> -OutputPath .build/pod.png -Before '4'
# -Before sends bench commands first (docs/guides/diagnostics.md): F flight display, 1 to 7 the settings
# groups, D direct-to, P the flight plan, A altimeter, L live sensors, M simulator, B replay
# start-up, T<x>,<y> tap, H<x>,<y>,<ms> hold.
# -Wait is the pause after each command, in milliseconds. A dithered horizon takes about a minute.
param(
    [Parameter(Mandatory)][string]$Port,
    [Parameter(Mandatory)][string]$OutputPath,
    [string[]]$Before = @(),
    [int]$Wait = 500
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$serial = [IO.Ports.SerialPort]::new($Port, 115200)
$serial.ReadTimeout = 8000
$serial.ReadBufferSize = 4MB
# Leave DTR and RTS low: on this board they reset the processor.
$serial.DtrEnable = $false
$serial.RtsEnable = $false
function Read-Exactly([int]$count) {
    $bytes = [byte[]]::new($count)
    for ($got = 0; $got -lt $count;) { $got += $serial.Read($bytes, $got, $count - $got) }
    , $bytes
}
try {
    $serial.Open()
    foreach ($command in $Before) {
        $serial.Write($(if ($command -cmatch '^[TH]') { "$command`n" } else { $command }))
        Start-Sleep -Milliseconds $Wait
    }
    $null = $serial.ReadExisting()
    $serial.Write('!')
    $line = ''
    $deadline = (Get-Date).AddSeconds(8)
    while ($true) {
        if ((Get-Date) -gt $deadline) { throw "No frame header from $Port." }
        $byte = $serial.ReadByte()
        if ($byte -ne 10) { $line += [char]$byte; continue }
        if ($line -match 'PANEL ROWS565LE (\d+) (\d+)') { break }
        $line = ''
    }
    $width = [int]$Matches[1]
    $height = [int]$Matches[2]
    $pixels = [byte[]]::new($width * $height * 3)
    for ($y = 0; $y -lt $height; $y++) {
        $pairs = [BitConverter]::ToUInt16((Read-Exactly 2), 0)
        $row = [uint16[]]::new($width)
        if ($pairs -eq 0) {
            [Buffer]::BlockCopy((Read-Exactly ($width * 2)), 0, $row, 0, $width * 2)
        } else {
            $runs = Read-Exactly ($pairs * 4)
            $x = 0
            for ($i = 0; $i -lt $pairs; $i++) {
                $length = [BitConverter]::ToUInt16($runs, 4 * $i)
                $colour = [BitConverter]::ToUInt16($runs, 4 * $i + 2)
                if ($x + $length -gt $width) { throw "Row $y is longer than the frame." }
                for ($k = 0; $k -lt $length; $k++) { $row[$x++] = $colour }
            }
            if ($x -ne $width) { throw "Row $y is shorter than the frame." }
        }
        $at = $y * $width * 3
        foreach ($colour in $row) {
            $r = $colour -shr 11; $g = ($colour -shr 5) -band 63; $b = $colour -band 31
            $pixels[$at++] = ($b -shl 3) -bor ($b -shr 2)   # 24-bit bitmaps store blue first.
            $pixels[$at++] = ($g -shl 2) -bor ($g -shr 4)
            $pixels[$at++] = ($r -shl 3) -bor ($r -shr 2)
        }
    }
} finally {
    if ($serial.IsOpen) { $serial.Close() }
}
$bitmap = [Drawing.Bitmap]::new($width, $height, [Drawing.Imaging.PixelFormat]::Format24bppRgb)
$area = [Drawing.Rectangle]::new(0, 0, $width, $height)
$data = $bitmap.LockBits($area, [Drawing.Imaging.ImageLockMode]::WriteOnly, $bitmap.PixelFormat)
for ($y = 0; $y -lt $height; $y++) {
    [Runtime.InteropServices.Marshal]::Copy($pixels, $y * $width * 3, [IntPtr]::Add($data.Scan0, $y * $data.Stride), $width * 3)
}
$bitmap.UnlockBits($data)
$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath)
$bitmap.Save($path, [Drawing.Imaging.ImageFormat]::Png)
"Saved $path"
