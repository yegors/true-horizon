param([Parameter(Mandatory)][string]$Port, [int]$Boots = 5, [string]$Out = '')
# Reset the panel a number of times and report each start: the simulator flight display's frame time
# and the cache counters a frame. One start can differ from the next (docs/design/performance.md, Speed and
# memory), so a speed is only measured when several starts agree. With -Out, each start's whole log
# is kept in that folder.
$ErrorActionPreference = 'Stop'
if ($Out) { New-Item -ItemType Directory -Force $Out | Out-Null }
for ($b = 1; $b -le $Boots; $b++) {
  $p = New-Object System.IO.Ports.SerialPort $Port, 115200
  $p.DtrEnable = $false; $p.RtsEnable = $false; $p.ReadTimeout = 200; $p.Open()
  $p.RtsEnable = $true; Start-Sleep -Milliseconds 120; $p.RtsEnable = $false
  $clock = [Diagnostics.Stopwatch]::StartNew(); $text = New-Object System.Text.StringBuilder
  $sent = @{}
  # The start-up report, the heap, then the simulator's flight display with two cache readings.
  $plan = @(@(14000, "b"), @(17000, "Q"), @(18000, "M`nF`n"), @(27000, "Q"), @(34000, "Q"))
  while ($clock.ElapsedMilliseconds -lt 36000) {
    foreach ($s in $plan) { if (-not $sent[$s[0]] -and $clock.ElapsedMilliseconds -ge $s[0]) { $p.Write($s[1]); $sent[$s[0]] = $true } }
    Start-Sleep -Milliseconds 50
    $got = $p.ReadExisting(); if ($got) { [void]$text.Append($got) }
  }
  $p.Write("L`nF`n"); Start-Sleep -Milliseconds 200; $p.Close()
  $lines = $text.ToString() -split "`n"
  if ($Out) { Set-Content -Path (Join-Path $Out ("boot-{0:HHmmss}.log" -f (Get-Date))) -Value $text.ToString() -Encoding utf8 }
  $draw = ($lines | Where-Object { $_ -match 'PANEL DRAW' } | Select-Object -Last 2 | ForEach-Object { ($_ -replace '.*(mean_ms=\S+).*', '$1').Trim() }) -join ' '
  $setup = ($lines | Where-Object { $_ -match 'PANEL BOOT' } | Select-Object -Last 1 | ForEach-Object { ($_ -replace '.*(setup_done=\S+).*', '$1').Trim() })
  $cache = ($lines | Where-Object { $_ -match 'PANEL CACHE' } | Select-Object -Last 1 | ForEach-Object { ($_ -replace 'PANEL CACHE ', '').Trim() })
  "start $b  $draw  $setup  $cache"
}
