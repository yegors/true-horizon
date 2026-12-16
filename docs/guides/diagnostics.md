# Diagnostics

**Keep diagnostics private.** Save recordings and exports under `.private/`. Summarize what failed without sharing log files, identifiers, screen codes or routes.

Both boards talk over USB serial at 115200 baud: the panel on its **USB-C UART0** socket, the pod on the ESP32 board's USB socket. The panel prints report lines that start with `PANEL ` (the pod status lines start with `POD `) and answers single-letter commands. The pod prints CSV rows and lines that start with `# `.

Any serial terminal works. Raising DTR or RTS resets the panel, so keep both low; the project's scripts do. With pyserial:

~~~text
python -m serial.tools.miniterm --dtr 0 --rts 0 <panel port> 115200
~~~

`<panel port>` and `<pod port>` are your ports, for example `COM5` on Windows or `/dev/ttyUSB0` on Linux. [Find your ports](getting-started.md#find-your-ports)

## Panel commands

Lower-case letters report, upper-case letters and digits drive the screens. Commands marked "and a newline" read the rest of the line.

**Reports**

| Send | Prints |
| --- | --- |
| `p` | Pod status: what the display shows for IAS and AGL, the altitude source, pairing, the feed, pressure, `IAS_kt`, raw pitot counts and status, the number of losses of usable IAS since start-up, and the pitot-zero state. The pod's part ends with the [`POD link` line](../systems/sensors.md#the-pod-link). One `PANEL PHONE` line follows: whether the phone's network is up (`ap`), how many phones have joined it, whether one is being streamed to, flight messages and pings a second, the longest gap between pings in the last 10 s, commands done and refused, pieces of packs sent (`pieces`), the version of a hello in the last 10 s that was not this firmware's (`other_version`), datagrams sent, received and not taken by the radio, the least stack its task has had to spare, and free internal memory. |
| `g` | Laser height: shot sequence, observed period, timing probe, round trip, sample age, raw metres, filtered feet and the tilt, star and closer flags. |
| `n` | GPS reception: baud, bytes, fix, satellites, groundspeed and course, accuracy, SBAS, jamming and spoofing flags, then the position source (`GPS`, `LAST`, `DR` or `NONE`) with its uncertainty and learned wind. |
| `a` | The compensated attitude beside the BNO085's own fusion. |
| `i` | A scan of the cabin I²C bus. |
| `b` | The [start-up report](#start-up-report). |
| `l` | The blackbox recorder's status, this session and the summaries of the last eight. |
| `w` | Turns a `PANEL WIFI` line for every radio event and join on or off, for timing a reconnection. |
| `Q` | `PANEL HEAP` (internal memory free, its largest block, the least it has been, and PSRAM free), then `PANEL CACHE` (cache misses a frame since the last `Q`). Send `Q` twice, some seconds apart on one page, and read the second. |
| `S` | Says the Settings test phrase at the set volume. |
| `?` | A 200 × 120 RGB565 thumbnail of the screen. |
| `!` | The full 800 × 480 frame. [Capture it as a PNG](#capturing-frames). |

**Screens and touch**

| Send | Does |
| --- | --- |
| `F` | Flight display |
| `1` to `6`, `8`, `9`, `0` | Settings groups: Flight, Aircraft, Systems, Calibrate, Sensor pod, Blackbox, then Phone, Storage and Nav data |
| `7` | The simulator's page |
| `X`, `x` | The picture a pixel to the left on the glass, or to the right; prints `PANEL PICTURE lead=` ([Flight display](../systems/flight-display.md#on-the-panel)) |
| `D`, `P`, `N`, `A` | Direct-to, the flight plan, the moving map, the altimeter setting |
| `L`, `M` | Live sensors, simulator |
| `B` | Replays the start-up checks |
| `T<x>,<y>` and a newline | A tap at that pixel |
| `H<x>,<y>,<ms>` and a newline | A finger held there that long (up to 20000 ms), for keys that repeat |

A tap does what a finger would, so do not tap **Zero pitot** unless you mean it. Taps sent over USB print no `PANEL TOUCH` lines.

**Bench**

| Send | Does |
| --- | --- |
| `X<ms>` and a newline | The instruments see no new pod reply for that long (1 to 60000 ms), as on a weak link. The altitude tape must hold and hand over to the cabin sensor without a step or a blank, and the airspeed must hold for 1.5 s. |
| `O<latitude>,<longitude>,<feet>,<heading>` and a newline | Moves the simulator there, flying at that altitude above sea level (at least 50 ft over the terrain once it is read) on that true heading. Use it to check synthetic vision over any terrain on the card. `O32.598,-96.947,2350,225` flies at the Cedar Hill masts near Dallas and raises **OBSTACLE**; `O49.380,-122.535,1200,90` flies at Golden Ears and raises **PULL UP**. Go to a new area at a safe altitude first so its terrain loads. |
| `jbench` and a letter | Makes a fault of the chip's clocks, or of the attitude sensor's serial port, on purpose, to see the panel recover ([Blackbox, the clocks](../systems/blackbox.md)). `b`, `k`, `g`: the tick's counter, the time's and the third clock jump; `n`: 500 jumps in a row. `c`, `a`, `i`, `r`: the tick stops. `s`, `q`, `d`: the port. `u`: the GPS port's speed set 4,000 times. `p`: the cabin barometer's correction of its pressure switched off; the reading must not change. `w`, `x`: a restart by the interrupt watchdog, and by a crash. On the bench only: refused in the air and when moving |
| `K` | A mark in the blackbox, the same as **Mark** on the screen |
| `R`, `Y`, `U` | The [blackbox stream](../systems/blackbox.md), a [session download](../systems/blackbox.md) and a [card upload](#card-uploads-and-usb-disk) |
| `u` | Starts the panel's own USB port (the USB 2.0 socket) for a card upload over it |

## Report lines

Every 3 s the panel prints `PANEL DRAW`, the lines for the page on screen, and then a line of live sensor state (`PANEL SIM` in the simulator).

| Line | When | Says |
| --- | --- | --- |
| `PANEL DRAW` | Every 3 s | Frames a second, mean and worst frame time, the part of it that is not drawing, the page, then four counts below |
| `PANEL PARTS` | After `DRAW`, on the flight display and the altimeter | Each part of the frame in milliseconds |
| `PANEL MAP`, `PANEL MAPX` | After `DRAW`, on the moving map | The map frame's parts (preparing, the ground picture, the marks over it, the profile, the rest) in milliseconds, how long the last ground picture took, and a finer split |
| `PANEL AIR` | After `PANEL MAP` or `PANEL PARTS`, with an airspace store | Airspace's share: the path ahead, the layout and the drawing in milliseconds a frame, and the outline segments drawn; on the flight display, the search for what is told and its strip, the pieces of wall in the outside view (`walls=`, and `of=` how many could have stood: more than 224 and the farthest were left out), what a build of them takes the worker (`wall_build_ms=`) and what a frame takes to draw them (`wall_draw_ms=`) |
| `PANEL TERRAIN` | At start-up, then every 10 s while terrain is drawn | The card and store at start-up (`card=ok store=... runways=...`), then card reads and the time spent preparing and filling the view |
| `PANEL TOUCH` | Every real finger | `down`, `up` and `bounce`, with the place, the page and whether the menu is open |

The four counts at the end of `PANEL DRAW` should stay at zero or small:

| Count | Meaning |
| --- | --- |
| `copy_fallbacks` | Pieces of a frame copied by the processor because the DMA was refused memory |
| `dma_largest_kb` | Not a count: the largest free block of internal DMA memory. Under 1 means trouble. |
| `touch_dropped` | Frames abandoned part-drawn because a touch arrived, so the frame that answers it starts at once |
| `touch_bounces` | A finger that left the glass and came back within 60 ms and 24 pixels, taken as one touch |

The `PANEL CACHE` figures are the chip's own counters and far too large to be single misses. Compare one build with another; do not read them as counts. [Performance notes](../design/performance.md)

### Start-up report

The panel prints its start-up report once when start-up ends, and again on `b`. The first line names the firmware: its version, the commit it was built from and when it was compiled ([Versions and releases](releases.md#the-name)). This example uses an invented commit and build date. Times are milliseconds from power-on.

~~~text
PANEL BUILD version=0.1.0-dev commit=a1b2c3d4 built=2025-01-01 12:00
PANEL BOOT setup_done=235 first_frame=291 attitude=387 cabin_static=363 pod_link=3698 airspeed=3698 laser=3698 pod_static=5720 gps_talking=531 gps_fix=- checks_settled=5720 radio_ready=2638 pod_associated=3617 pod_first_reply=3657 pod_attempts=2
~~~

The radio's own processor needs about 2.6 s before it can join anything, and the first join after it starts is always dropped half a second in, so two attempts is normal. Pod static is used once it has been healthy for 2 s.

A `PANEL IMU start` line follows: when the attitude sensor was first heard, when its session opened, when it reported its reset complete, when the reports were requested, and the first accelerometer, gyro and attitude samples. `sessions=1` and `wakes=0` is a clean start. `wakes=1` means the sensor powered up ignoring the panel and had to be woken, which costs about a second. More than that means the wake did not take; each retry also prints a `PANEL IMU ... restarting` line with the reason.

Opening the USB port straight after plugging in resets the panel and clears this record. If the attitude ever fails to come up, note what the screen shows before you connect.

## Pod commands

| Send | Does |
| --- | --- |
| `i` | Scans I²C on D21 and D22. The BMP585 answers at 0x46 or 0x47 and the Matek at 0x28. The `# Matek` line gives the bytes read; a full four-byte sample adds the raw bytes, status bits, pressure counts and temperature counts. |
| `z` | Starts a still-air pitot zero. Wait for `# Pitot zero saved`. [Zeroing the pitot](getting-started.md#zero-the-pitot-in-still-air) |
| `m1` to `m9` | A link fade: the pod leaves requests unanswered for that many seconds while it keeps its beacons and the association |
| `h` | The pod's account of itself, as it tells the panel in every reply: what started it, how many starts since power came on no one asked for and the step its loop was at then, and how often it has started its sensors' bus again ([Sensors](../systems/sensors.md#the-pod-link)) |
| `w!` | Stops the pod's loop on purpose. Its watchdog must restart it within 8 s: the pod then prints `# start: task watchdog`, and the panel's log says `Pod restarted` and `started by task watchdog` |
| `b!` | Disturbs the sensor bus on purpose for 20 s, as a bad connector or interference would: one line or both pulled low in the middle of transfers. The readings may drop out meanwhile. The pod must not restart, and they must come back by themselves after |

When it starts, the pod prints `# True Horizon pod` and its firmware's name ([Versions and releases](releases.md#the-name)), then `# start:` and what started it. Between commands, it prints one CSV row per loop: `cycle_ms,laser_status,slant_range_m,bmp_status,pressure_hpa,temp_c,air_c,rh_pct`. The last two are the SHT41 outside-air sensor's latest reading, empty when none is fitted. Rows are loop snapshots and can repeat a laser shot; use the panel's `g` for per-shot timing.

## Capturing frames

`!` sends the frame on screen as a `PANEL ROWS565LE 800 480` line, then for each row a 16-bit count followed by that many 16-bit run-length and colour pairs, or a count of 0 followed by the row's 800 pixels as they are. [tools/Capture-Panel.ps1](../../tools/Capture-Panel.ps1) (Windows) saves it as a PNG, and can send commands first:

~~~powershell
.\tools\Capture-Panel.ps1 -Port <panel port> -OutputPath .build/panel.png -Before '3'
~~~

`-Wait` is the pause after each `-Before` command, 500 ms by default. A capture over the UART link takes 20 to 60 s; let it finish, or the rest of the frame arrives in front of the next one.

## Bench scripts

These are PowerShell scripts for Windows.

| Script | Use |
| --- | --- |
| [Bench-Panel.ps1](../../tools/Bench-Panel.ps1) | Sends commands and prints the report lines after each, for timing a change. Each step is the text to send, a bar and the seconds to listen; `\n` in the text is a newline, and a tap needs one. |
| [Bench-Boots.ps1](../../tools/Bench-Boots.ps1) | Resets the panel a number of times and prints each start's simulator frame time, `setup_done` and `PANEL CACHE` counters. `-Out <folder>` keeps each start's log. |
| [Record-Pod.ps1](../../tools/Record-Pod.ps1) | Saves the pod's CSV rows (raw range, pressure, temperature) to a file. It refuses to overwrite one, so choose a new name each time. |
| [card-upload.ps1](../../tools/card-upload.ps1) | Puts a file on the panel's SD card while it runs. [Card uploads](#card-uploads-and-usb-disk) |

~~~powershell
.\tools\Bench-Panel.ps1 -Port <panel port> -Match 'PANEL (DRAW|PARTS|MAPX|HEAP)' -Steps 'M\nF\n|12', 'Q|1', 'N|12', 'D|7'
.\tools\Bench-Boots.ps1 -Port <panel port> -Boots 5
.\tools\Record-Pod.ps1 -Port <pod port> -Samples 60 -OutputPath .build/pod-check.csv
~~~

On Linux or macOS, the pod's CSV rows can be captured with any serial terminal that logs to a file.

## Card uploads and USB disk

`U` starts a file transfer onto the SD card while the panel runs. [tools/card-upload.ps1](../../tools/card-upload.ps1) (Windows) speaks that protocol over either of the panel's USB sockets: UART0 with `-Port <panel port>`, at about 27 KB/s, or the panel's own USB 2.0 socket, much faster, once `u` has started it. That port is off until asked for because it takes 46 KB of internal memory while it runs; it then shows up as a new Espressif serial port (USB vendor ID `303A`), which the script finds by itself. The panel answers `PANEL UPLOAD done path=... bytes=... ms=...` or `PANEL UPLOAD failed ...`. [Using it](the-sd-card.md#card-uploadps1)

**Open as USB disk** in **Settings → Storage** hands the whole card to a computer on the USB 2.0 socket as a removable drive. The log shows `PANEL USBDISK closing the card`, then `serving ... sectors`, and on the way out `PANEL USBDISK leaving:` with the reason (`Ejected`, `Unplugged` or `Cancelled`) before the panel restarts and opens a new blackbox session. If the panel stays on the USB DISK page after the computer has let go of the drive, pull the cable: the panel restarts a second later. [Using it](the-sd-card.md#usb-disk)
