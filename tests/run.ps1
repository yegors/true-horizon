# Build and run the desktop checks. Uses g++/clang++ if present, else zig from PyPI
# (python -m pip install ziglang). Run from anywhere.
# RenderScreens draws every panel screen with sample inputs and presses its controls. Pass
# -Screens <folder> to keep the frames as PNG (needs Pillow: python -m pip install pillow).
param([string]$Screens = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$out = Join-Path $root '.build'
New-Item -ItemType Directory -Force $out | Out-Null
$compiler = @('g++', 'clang++') | Where-Object { Get-Command $_ -ErrorAction SilentlyContinue } | Select-Object -First 1
$include = @('-I', (Join-Path $root 'tests/host'), '-I', (Join-Path $root 'firmware/libraries/PodLink/src'))
foreach ($name in 'InstrumentChecks', 'AhrsChecks', 'MagChecks', 'CompassChecks', 'HeadingChecks', 'NavDataChecks', 'GuidanceChecks', 'TawsConformance', 'SimValidation', 'ApproachChecks', 'AirspaceChecks', 'RenderScreens', 'PhoneLinkChecks', 'QrChecks', 'GroundChecks', 'PodChecks') {
    $source = Join-Path $root "tests/$name.cpp"
    $exe = Join-Path $out "$name.exe"
    # -UNDEBUG keeps assert() active in optimized builds.
    $flags = @('-std=c++17', '-D_USE_MATH_DEFINES', '-O1', '-UNDEBUG', '-o', $exe)
    $flags += $include
    $flags += $source
    if ($compiler) { & $compiler @flags } else { & python -m ziglang c++ @flags }
    if ($LASTEXITCODE) { throw "$name failed to build" }
    if ($name -eq 'RenderScreens' -and $Screens) {
        $dumps = Join-Path $out 'screens'
        New-Item -ItemType Directory -Force $dumps | Out-Null
        Remove-Item (Join-Path $dumps '*.rgb565') -ErrorAction SilentlyContinue
        Push-Location $root
        try { & $exe $dumps } finally { Pop-Location }
        if ($LASTEXITCODE) { throw "$name failed" }
        & python (Join-Path $root 'tools/screens.py') $dumps $Screens
        if ($LASTEXITCODE) { throw 'Could not convert the frames to PNG' }
    } elseif ($name -eq 'AirspaceChecks') {
        # Relative paths: the store reader, like the panel's, takes a path of under 128 characters.
        Push-Location $root
        try { & $exe '.build/airspace-checks' 'tests/data' } finally { Pop-Location }
        if ($LASTEXITCODE) { throw "$name failed" }
    } elseif ($name -eq 'GroundChecks') {
        Push-Location $root
        try { & $exe '.build/ground-checks' } finally { Pop-Location }
        if ($LASTEXITCODE) { throw "$name failed" }
    } elseif ($name -eq 'PhoneLinkChecks') {
        # The example packets the app's own checks read too (app/android: WireTest).
        Push-Location $root
        try { & $exe 'tests/data/phone' } finally { Pop-Location }
        if ($LASTEXITCODE) { throw "$name failed" }
    } else {
        Push-Location $root
        try { & $exe } finally { Pop-Location }
        if ($LASTEXITCODE) { throw "$name failed" }
    }
}
# The terrain store's checksums, between the tool that writes them and the reader the panel has: a small
# store written as before the sums and read; sealed by tools/terrain.py and read again, every sum checked and
# every kind of damage found; and the damage that leaves, which the tool's own `verify` must refuse.
$flags = @('-std=c++17', '-D_USE_MATH_DEFINES', '-O1', '-UNDEBUG', '-o', (Join-Path $out 'TerrainStoreChecks.exe'), (Join-Path $root 'tests/TerrainStoreChecks.cpp'))
if ($compiler) { & $compiler @flags } else { & python -m ziglang c++ @flags }
if ($LASTEXITCODE) { throw 'TerrainStoreChecks failed to build' }
Push-Location $root
try {
    Remove-Item '.build/terrain-checks' -Recurse -Force -ErrorAction SilentlyContinue
    & (Join-Path $out 'TerrainStoreChecks.exe') write '.build/terrain-checks'
    if ($LASTEXITCODE) { throw 'TerrainStoreChecks failed' }
    & python 'tools/terrain.py' seal '.build/terrain-checks' --jobs 1
    if ($LASTEXITCODE) { throw 'tools/terrain.py could not seal the store' }
    & python 'tools/terrain.py' verify '.build/terrain-checks' --jobs 1
    if ($LASTEXITCODE) { throw 'The sealed store did not verify' }
    Rename-Item '.build/terrain-checks/terrain/1/50.pk' '50.gone'
    & python 'tools/terrain.py' verify '.build/terrain-checks' --jobs 1 *> $null
    if (-not $LASTEXITCODE) { throw 'tools/terrain.py verify passed a store with a file lost' }
    Rename-Item '.build/terrain-checks/terrain/1/50.gone' '50.pk'
    & (Join-Path $out 'TerrainStoreChecks.exe') read '.build/terrain-checks'
    if ($LASTEXITCODE) { throw 'TerrainStoreChecks failed' }
    & python 'tools/terrain.py' verify '.build/terrain-checks' --jobs 1 *> $null
    if (-not $LASTEXITCODE) { throw 'tools/terrain.py verify passed a store with a changed height' }
    # The airspace store's checksum, between the tool that writes it and the reader the panel has: the stores in
    # the repository hold theirs, the file AirspaceChecks wrote and sealed in C++ is one the tool accepts, and the
    # tool refuses, as the panel does, that file with one point moved and the one written before the seal.
    & python 'tools/airspace.py' verify 'tests/data/airspace/airspace.bin' 'tests/data/toronto/airspace/airspace.bin' 'web/data/airspace.bin' '.build/airspace-checks/made/airspace/airspace.bin'
    if ($LASTEXITCODE) { throw 'An airspace store did not verify' }
    foreach ($damaged in 'nudged', 'limit', 'name', 'sum', 'dated', 'old') {
        & python 'tools/airspace.py' verify ".build/airspace-checks/$damaged/airspace/airspace.bin" *> $null
        if (-not $LASTEXITCODE) { throw "tools/airspace.py verify passed the airspace store AirspaceChecks calls $damaged" }
    }
} finally { Pop-Location }
# The simulated panel on UDP, for the app without a panel (tools/phone/README.md). Built, not run.
# It uses POSIX sockets (tools/phone/PanelServer.h), so it is built on Linux and macOS only.
if ($IsLinux -or $IsMacOS) {
    $flags = @('-std=c++17', '-D_USE_MATH_DEFINES', '-O1', '-UNDEBUG', '-o', (Join-Path $out 'replay')) + $include + (Join-Path $root 'tools/phone/replay.cpp')
    if ($compiler) { & $compiler @flags } else { & python -m ziglang c++ @flags }
    if ($LASTEXITCODE) { throw 'replay failed to build' }
}
# RenderScreens recorded a simulated flight beside itself; the decoder must read every record.
& python (Join-Path $root 'tools/blackbox.py') check (Join-Path $out 'blackbox-sim.BIN') --expect ATT,AIR,GPS,IMU,MAG,ENV,POD,NAV,ALRT,MSG,EV,PERF,HLTH,PANL,BOOT
if ($LASTEXITCODE) { throw 'The blackbox log did not decode' }
# And that recording names its firmware: the version in FirmwareVersion.h, in the BOOT record and the start-up report.
& python (Join-Path $root 'tools/version.py') --check (Join-Path $out 'blackbox-sim.BIN')
if ($LASTEXITCODE) { throw 'The blackbox log does not carry the firmware version' }
# The drive report runs on a log, with the pod and without it.
& python (Join-Path $root 'tools/blackbox.py') drive (Join-Path $out 'blackbox-sim.BIN') --trim 0 | Out-Null
if ($LASTEXITCODE) { throw 'The drive report did not run' }
& python (Join-Path $root 'tools/blackbox.py') drive (Join-Path $out 'blackbox-sim.BIN') --trim 0 --no-pod | Out-Null
if ($LASTEXITCODE) { throw 'The drive report did not run without the pod' }
# The phone link's messages, as the panel and the app have them, are what tools/phonelink.py writes.
& python (Join-Path $root 'tools/phonelink.py') --check
if ($LASTEXITCODE) { throw 'PhoneWire.h or Wire.kt is not what tools/phonelink.py writes: run it' }
# Every link in the Markdown resolves, and every docs/ path the code names exists.
& python (Join-Path $root 'tools/check_docs.py')
if ($LASTEXITCODE) { throw 'A documentation link is broken' }
& python (Join-Path $root 'tools/trace.py') --check; if ($LASTEXITCODE) { throw 'The requirements trace has a problem: run python tools/trace.py' }
# The certification scoreboard is what the rows of its two lists add up to.
& python (Join-Path $root 'tools/cert_progress.py') --check
if ($LASTEXITCODE) { throw 'The certification scoreboard is stale: run python tools/cert_progress.py --write' }
# The terrain page's readiness scoreboard is what its rows give.
& python (Join-Path $root 'tools/terrain_readiness.py') --check
if ($LASTEXITCODE) { throw 'The terrain readiness scoreboard is stale: run tools/terrain_readiness.py' }
& python (Join-Path $root 'tests/test_privacy.py')
if ($LASTEXITCODE) { throw 'Privacy regression tests failed' }
& python (Join-Path $root 'tools/check_private.py')
if ($LASTEXITCODE) { throw 'Privacy check failed' }
'All desktop checks passed.'
