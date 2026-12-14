param([Parameter(Mandatory)][string]$Port, [string[]]$Steps = @(), [string]$Match = '')
# Steps: "text|seconds" pairs. Sends the text, listens for the seconds, prints matching lines
# under a heading for the step. "\n" in the text is a newline.
$serial = [IO.Ports.SerialPort]::new($Port, 115200)
$serial.DtrEnable = $false
$serial.RtsEnable = $false
$serial.ReadTimeout = 500
$serial.Open()
try {
    foreach ($step in $Steps) {
        $parts = $step -split '\|'
        $send = $parts[0] -replace '\\n', "`n"
        $seconds = [double]$parts[1]
        if ($send) { $serial.Write($send) }
        $until = (Get-Date).AddSeconds($seconds)
        $text = ''
        while ((Get-Date) -lt $until) { Start-Sleep -Milliseconds 100; $text += $serial.ReadExisting() }
        $lines = $text -split "`r?`n"
        if ($Match) { $lines = $lines | Where-Object { $_ -match $Match } }
        "== [$($parts[0])]"
        $lines
    }
} finally { $serial.Close() }
