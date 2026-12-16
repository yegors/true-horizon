# Getting started

This page takes you from a fresh checkout to a panel and a pod talking to each other on the bench. The first two steps need only a computer.

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

Clone the project and run the remaining commands from its root folder.

~~~sh
git clone https://github.com/yegors/true-horizon.git
cd true-horizon
~~~

Read [the local data rules](../../AGENTS.md) before using a coding agent.

## What you need

| For | You need |
| --- | --- |
| Basic setup | Git and Python 3.11 or later. Use a virtual environment for Python tools. |
| Desktop checks and the browser panel | A C++17 compiler (g++ or clang++). Without one, the `ziglang` package from `requirements.txt` stands in. The browser panel always uses `ziglang`. |
| Flashing the boards | [Arduino command-line interface (CLI)](https://arduino.github.io/arduino-cli/), also included in the Arduino development environment (Arduino IDE 2) |
| The `.ps1` scripts | PowerShell. They are written for and used on Windows. |
| Showcase stills and simulator | Node.js 22 and npm. See [simulator setup](../../sim-nxi/README.md). |
| Opening the pod board | KiCad 10. Nothing else needs it. |

Install only what you need from `requirements.txt`, or use `python -m pip install -r requirements.txt` for all tools. PyMuPDF is only for reading approach plates, and `pyserial` only for the tools that talk to the panel over USB.

## Run the desktop checks

The desktop checks build the panel's own code on your computer and run it against simulated flights. They need no board.

| Windows | Linux and macOS |
| --- | --- |
| `.\tests\run.ps1` | `bash tests/run.sh` |

Each runner uses g++ or clang++ when one is installed, otherwise `python -m ziglang c++`. `run.sh` also takes a compiler from `$CXX`. Both end with `All desktop checks passed.` Builds go to `.build`, which Git ignores. The public [repository checks](testing.md#repository-checks) also run on owner pushes and pull requests from forks.

On Windows, `.\tests\run.ps1 -Screens <folder>` also saves every screen `RenderScreens` draws as a PNG (needs Pillow).

`bash tests/run.sh --coverage` runs the same checks built to count the lines they run, and ends with a table: for each hand-written file of `firmware/panel`, the lines that hold code and how many ran. It needs g++ with its gcov, builds into `.build/line-coverage` and leaves the usual run as it is. A function no check calls counts as lines not run; a file the checks never compile is listed apart. [tools/line_coverage.py](../../tools/line_coverage.py) says how each line is counted.

| Check | Covers |
| --- | --- |
| `InstrumentChecks` | Pitot, altitude source, laser height, mount and the pod protocol layout. |
| `AhrsChecks` | The attitude filter through simulated turns, with and without a speed, and the attitude cross-check from GPS velocity. |
| `MagChecks` | Magnetic variation against all 100 official test values of the World Magnetic Model 2025. |
| `NavDataChecks` | Every record of the navigation database: order, ranges, identifiers and known places. |
| `GuidanceChecks` | One alert, instruction or description for every attitude, never two. The flight director flown in a closed-loop model: a 150° turn, an intercept in a 20 kt crosswind, a climb to an altitude and a vertical-speed capture with no step in the bars. Leg guidance, turn anticipation and sequencing. The GPS parser fed a moving track, damaged frames and fixes the receiver does not vouch for. The position keeper through a parked start, a lost fix and dead reckoning running out. |
| `ApproachChecks` | The approach pack reader and the approach engine, flying the approaches of three Seattle-area airports from `tests/data/approach` in a closed loop. |
| `AirspaceChecks` | The airspace store in `tests/data/airspace`: loading and refusing damaged files, by layout and by checksum, its dates and expiry, points inside outlines with holes, paths over airspace, crossing an edge, a floor and a shelf, sector changes, and what is told and when: once, close, inside, and the quiet after. |
| `RenderScreens` | Draws every screen with sample inputs, presses its controls, power-cycles the saved plan, aircraft figures and last position, flies a leg through a lost fix and interference, tells of airspace in its strip on the flight display with the map shut, stands it in the outside view, and checks that a frame drawn in bands equals the frame drawn whole. It also records a simulated flight, which the runner then decodes with `tools/blackbox.py check`. |

`tests/TerrainScenes.cpp` draws synthetic vision scenes and needs the full terrain store, so the runners leave it out; its first lines say how to build and run it. `tests/Flights.cpp` flies the simulator from runway to runway ([Simulator](../systems/simulator.md#flown-end-to-end)): `tests/run.sh` runs the flight cases covered by the included Seattle terrain, and `tools/flights.sh` flies all of them over the full store, or says what a change did to them (`tools/flights.sh diff`).

## Try the panel in a browser

`web` compiles the panel's firmware to WebAssembly and serves it in two pages: the bench, with a control for every sensor, and the public showcase. The screens, alerts and logic are the firmware's own; only the sensors are simulated.

1. Build and serve the pages. This needs Python and the `ziglang` package from `requirements.txt`, on any system.

   ~~~text
   python web/build.py --serve
   ~~~

   The build stops if any part of your private Wi-Fi key (below) ended up in the program.
2. Open `http://localhost:8000/bench/` for the bench, or `http://localhost:8000/` for the showcase. The pages load the program with `fetch`, so they must be served, not opened from disk.

The page shows the 800 × 480 display. Use the mouse as a finger. Beside it:

| Group | What it does |
| --- | --- |
| Source | Bench sensors, which the controls set, or the panel's own simulator |
| Screen | Jumps to the flight display, direct-to, the plan, the altimeter, the flight director or a settings group |
| Power | Switches the panel on again, starts the attitude 4 s late, and sets the voice |
| Put the aircraft in | Level flight, turns, climb, descent, overbank, nose high or low, stall, a dive at the ground, low and level |
| Bench | Parked, cruise, or pod and GPS fix lost |
| Sensors and Readings | Each sensor's state, and the values the panel receives |

Drag the outside view to roll and pitch; tap the aircraft symbol to level. The bench has no SD card, so the outside view keeps its flat grid, and settings last until the page is reloaded. The showcase adds a terrain region, airspace and approaches. [web/README.md](../../web/README.md)

## Build and flash the boards

You need the cabin panel and the sensor pod wired as in [Hardware](build-the-hardware.md).

| Device | Sketch | Profile | Build folder | USB connection |
| --- | --- | --- | --- | --- |
| Cabin panel, Elecrow CrowPanel Advanced 5-inch (ESP32-P4) | `firmware/panel` | `panel` | `.build/panel` | The panel's **USB-C UART0** socket |
| Sensor pod, ELEGOO ESP32 | `firmware/pod` | `pod` | `.build/pod` | The ESP32 board's USB socket |

Each sketch's `sketch.yaml` pins the board core (esp32 3.3.4 for the panel, 3.3.13 for the pod) and the library versions. Arduino CLI installs them on the first build, which downloads a large toolchain.

### Set up Arduino CLI

The lines below find Arduino CLI and keep its downloads in `.arduino-cli` inside the project, which Git ignores. Keeping the cache local is optional; without the `ARDUINO_*` variables Arduino CLI uses its usual folders.

Windows (PowerShell). If `arduino-cli` is not on your PATH, this uses the copy inside Arduino IDE 2:

~~~powershell
$cli = (Get-Command arduino-cli -ErrorAction SilentlyContinue).Source
if (!$cli) {
    $cli = Join-Path $env:LOCALAPPDATA 'Programs/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe'
}
$cache = Join-Path (Get-Location) '.arduino-cli'
$env:ARDUINO_DIRECTORIES_DATA = Join-Path $cache 'data'
$env:ARDUINO_DIRECTORIES_DOWNLOADS = Join-Path $cache 'downloads'
$env:ARDUINO_DIRECTORIES_USER = Join-Path $cache 'user'
$env:ARDUINO_BUILD_CACHE_PATH = Join-Path $cache 'build-cache'
~~~

Linux and macOS (bash):

~~~bash
cli=arduino-cli
cache="$PWD/.arduino-cli"
export ARDUINO_DIRECTORIES_DATA="$cache/data" ARDUINO_DIRECTORIES_DOWNLOADS="$cache/downloads"
export ARDUINO_DIRECTORIES_USER="$cache/user" ARDUINO_BUILD_CACHE_PATH="$cache/build-cache"
~~~

### Make the private Wi-Fi key

The pod runs a Wi-Fi access point named `TH-Pod-` and a suffix; the panel joins it. Both take the network key from `firmware/libraries/PodLink/src/PodLinkSecret.h`, which Git ignores. Without that file both sketches build with the public bench key from `PodLink.h` and print a compiler warning. Anyone with the source knows the public key, so make your own before flashing.

Run this once with Python. It creates a random key locally without printing it. If a key already exists, the command stops without changing it.

~~~text
python tools/pod_key.py
~~~

Keep the file. Every board you flash from this checkout gets the same key, and a panel and pod with different keys never pair.

### Find your ports

Connect one board at a time and list the ports:

~~~text
arduino-cli board list
~~~

The new entry is that board's port: `COM5` or similar on Windows, `/dev/ttyUSB0` or `/dev/ttyACM0` on Linux, `/dev/cu.usbserial-...` on macOS. On Linux, add yourself to the `dialout` group (or your distribution's equivalent) if the port refuses you. Close the IDE's Serial Monitor and anything else holding a port before you flash.

### Flash both together

The two boards must run the same link protocol and the same key, so always flash them together. Replace `<pod port>` and `<panel port>` with your ports. The first line stamps the build with its commit, so the boards can say which build they run; without it they say `unknown`. [Versions and releases](releases.md#stamp-a-build)

Windows (PowerShell, in the same window as the setup above):

~~~powershell
python tools/version.py --stamp
& $cli compile --profile pod --build-path .build/pod --upload --port <pod port> firmware/pod
if ($LASTEXITCODE) { throw 'Pod build or upload failed' }
& $cli compile --profile panel --build-path .build/panel --upload --port <panel port> firmware/panel
if ($LASTEXITCODE) { throw 'Panel build or upload failed' }
~~~

Linux and macOS (bash):

~~~bash
python3 tools/version.py --stamp &&
"$cli" compile --profile pod --build-path .build/pod --upload --port <pod port> firmware/pod &&
"$cli" compile --profile panel --build-path .build/panel --upload --port <panel port> firmware/panel
~~~

Leave out `--upload --port ...` for a compile-only check. The panel uses its own partition table (`firmware/panel/partitions.csv`, two 8 MB program slots); calibrations, pairing and the saved plan survive a new flash.

## First live check

1. **Start-up.** The navigation bar counts nine checks (display, attitude, cabin static, compass, GPS, pod link, laser, pitot, pod static) and then reads **READY**, or **CHECK SYSTEMS** with what is missing.
2. **Attitude.** In **Settings → Calibrate**, set the cabin's level and nose references. At rest, roll and pitch on the data line read near zero, the bottom left of the outside view reads 1.0 G, and the heading strip shows no turn rate.
3. **Pod.** Pair the powered pod in **Settings → Sensor pod**. In **Settings → Systems**, check cabin pressure and ambient light, then **Pod static** pressure and temperature. About 2 s after pod pressure arrives, the amber **CABIN STATIC** at the foot of the altitude tape goes out: the altitude tape and vertical speed now use the pod's static line.
4. **Laser.** Aim the pod squarely at a solid target at least 6 m away, at a measured distance. **Settings → Systems → Laser** shows the raw range in metres. With the cabin level, the main AGL in feet is about metres × 3.28. Remove the target to see the loss of return. [How laser height works](../systems/sensors.md#laser-height)
5. **Losing the pod.** Power-cycle only the pod. The panel flags the missing pod data, keeps the cabin attitude, falls back to **CABIN STATIC** altitude, and joins the saved pod again when it returns.

### Zero the pitot in still air

The airspeed sensor needs a still-air zero before its first use, and again before each flight and after changing the sensor or the hose routing: its zero drifts with temperature.

1. Put both pitot ports at the same pressure, with the probe in still air.
2. Open **Settings → Calibrate** and tap **Zero pitot**, then **Confirm still air**. The panel refuses while GPS reports a groundspeed of 2 kt or more.
3. The pod averages 16 samples over about 3 s. The card shows that it is collecting, then **Zero saved**, or why it failed. An unstable zero is rejected and the previous one kept.

On the bench you can instead send `z` to the pod's USB port at 115200 baud and wait for `# Pitot zero saved`. The zero is stored on the pod and survives power cycles. **Settings → Systems → Pitot** shows it in counts.

If something does not come up, [Diagnostics](diagnostics.md) lists the USB commands and what each report line means.

## Where to go next

- [The SD card](the-sd-card.md): terrain for synthetic vision, airspace and approaches. The panel runs without a card, with a flat grid in the outside view.
- [Hardware](build-the-hardware.md): parts, wiring and the v1 cabin tray.
- [Systems](../systems/README.md): one page for each system: the display, alerts, terrain, navigation, the flight director, approaches, the simulator.
- [Diagnostics](diagnostics.md): USB commands, the blackbox, frame captures and bench scripts.
- [Tools](../../tools/README.md): every script in `tools`, and the data each builds.
