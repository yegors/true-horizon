<p align="center"><a href="https://true.aero/#fly"><img src="docs/screens/hero.jpg" alt="True Horizon showing flight guidance over terrain, with six examples of the panel in use." width="100%"></a></p>

<h1 align="center">True Horizon</h1>

<p align="center"><b>An open-source standby flight display for light aircraft.</b><br>
A five-inch panel, a wireless sensor pod and an Android companion.</p>

<h3 align="center"><a href="https://true.aero/#fly">Fly the simulator at true.aero</a></h3>

<p align="center">The browser runs the panel firmware through WebAssembly.<br>
Explore seven scenarios around Seattle, from an engine failure to an approach at Boeing Field.</p>

<p align="center">
<a href="#get-started">Get started</a> ·
<a href="#what-it-does">What it does</a> ·
<a href="#how-it-behaves">How it behaves</a> ·
<a href="#what-stands-behind-it">What stands behind it</a> ·
<a href="#where-it-stands">Where it stands</a> ·
<a href="#make-it-yours">Make it yours</a> ·
<a href="#documentation">Documentation</a>
</p>

> [!WARNING]
> **Experimental. Not certified. Not flown.** Never use it as a primary reference. Check installation requirements with a qualified maintenance professional and your aviation authority.

## Get started

- **Try the panel.** [Fly in your browser](https://true.aero/#fly) or [simulate sensor failures on the bench](https://true.aero/bench/). No hardware required.
- **Build the hardware.** Check [which designs have been built](#where-it-stands), then follow the [assembly guide](docs/guides/build-the-hardware.md) and [board setup](docs/guides/getting-started.md#build-and-flash-the-boards).
- **Contribute.** Read [the local data rules](AGENTS.md) and [the contribution guide](CONTRIBUTING.md). Keep real recordings, diagnostic exports and keys out of Git.

### Run locally

Use Git and Python 3.11 or later. The desktop checks use a C++17 compiler or the Zig package used by the browser build. Run the following commands in a Python virtual environment.

~~~sh
git clone https://github.com/yegors/true-horizon.git
cd true-horizon
python -m pip install ziglang==0.17.1
~~~

Run `bash tests/run.sh` on Linux or macOS, or `.\tests\run.ps1` in Windows PowerShell. A passing run ends with `All desktop checks passed.`

Run `python web/build.py --serve` and open [the local showcase](http://localhost:8000/) or [the bench](http://localhost:8000/bench/). The [setup guide](docs/guides/getting-started.md) covers optional tools, the companion display and separate research simulator.

## Why it exists

If the primary instruments go dark in cloud, what terrain lies ahead? Which airfields are within gliding distance? True Horizon explores how a backup display could answer those questions alongside attitude, airspeed and altitude.

The cabin unit has its own attitude sensor, Global Positioning System (GPS) receiver and pressure sensor. A separate pod sends pitot and static pressure and laser height by radio. The next pod adds a gyro and a compass of its own, used first, with the cabin's as their backup; so far they run in the simulator only. [Common failures](docs/certification/safety/common-cause.md) can still affect both displays.

## What it does

| Feature | What the panel shows or records |
| --- | --- |
| **Flight display** | Attitude, airspeed, altitude, vertical speed and heading. Each instrument appears when its sensor starts reporting. |
| **Synthetic vision** | The terrain ahead from 90 m Copernicus data, with runways and obstacles from the US Federal Aviation Administration (FAA) standing on it. The full North American store fits on a Secure Digital (SD) memory card. |
| **Air data** | The pod measures pressure for altitude, vertical speed and airspeed. A laser measures height above the ground. The display identifies missing readings and fallback sources. |
| **Terrain and obstacles** | Highlights predicted conflicts in red and announces warnings such as TERRAIN, OBSTACLE and PULL UP. |
| **Airspace** | Shows boundaries on the map and in the terrain view. An entry alert includes distance, altitude limits and contact information when available. |
| **Navigation** | Direct routes and flight plans, a moving map and a terrain profile. The database includes more than 18,000 North American aerodromes. |
| **Flight director** | Set speed (SPD), heading (HDG) or altitude (ALT). Follow the guidance box and the tunnel along the route. Climb or descend at a selected vertical speed or hold airspeed in flight level change (FLC) mode. The pilot moves the controls. |
| **Approaches** | Selected FAA procedures, minimums by aircraft category, lateral and vertical guidance, callouts and missed approach instructions. |
| **Engine out** | See best glide speed, fields in range, estimated arrival height and radio contacts. Tap a field for glide guidance. |
| **Upsets and sensor faults** | One instruction at a time, shown and spoken: ROLL LEFT, PITCH DOWN. A sensor that fails or disagrees is named. |
| **Aircraft profiles** | Speeds, arcs, glide and approach category come from a text file of your flight manual's figures. Three are in the firmware: DA40 NG, Cessna 172S, PA-28-181. |
| **Blackbox** | Records sessions on the memory card in ArduPilot's DataFlash format. [Keep recordings private](docs/guides/diagnostics.md). They can contain precise locations. |
| **Simulator** | Simulated aircraft, wind and sensor faults exercise the same sensor processing used by the physical panel. |
| **Android app** | The same display on a phone or tablet, over the panel's own Wi-Fi. The app draws the instruments from panel data. |

[The showcase](https://true.aero/) has screen examples, hardware photos and renders.

## How it behaves

The display follows these design principles.

- **Mark missing or uncertain readings.** Examples include `INOP` (inoperative), `POD LOST`, `IAS DISAGREE` (indicated airspeed disagrees with the estimate), `GPS LOST` and `EST` (estimated heading).
- **One alert at a time, with one instruction.** The most urgent alert is shown and spoken. Never a list of what is wrong.
- **Limit distractions.** Reserve motion and colour for information that needs attention.
- **Guidance only.** Nothing is connected to a control.
- **Use the aircraft profile.** Check its speeds and limits against the applicable flight manual.
- **The panel supplies the flight data.** The Android app draws what it receives. The web panel runs the firmware in the browser. The [NXi simulator](sim-nxi/README.md) is a separate research project.

[The flight display](docs/systems/flight-display.md) and [alerting](docs/systems/alerting.md) have the rules in full.

## What stands behind it

You can run the checks and review the gaps.

| Evidence | What it is |
| --- | --- |
| **Numbered requirements** | [Requirement coverage](docs/certification/requirements.md#where-it-stands) links rules to tests. [Open requirements](docs/certification/requirements-open.md) lists missing and partial checks. |
| **Desktop checks** | The panel's own code, built on your computer and run against simulated sensors: every instrument, every screen, guidance, approaches, airspace and the recorder. One command, no hardware. [Testing](docs/guides/testing.md) |
| **Flights** | Simulated departures, approaches, upsets and failures exercise the panel's sensor processing. [The Linux test script](tests/run.sh) uses the included Seattle terrain. The full suite needs the North American terrain store. |
| **Truth monitors** | Compare instrument readings with simulated conditions at each frame and flag discrepancies beyond the tested limits. |
| **Terrain alert envelopes** | 254 boundary rows from Technical Standard Order (TSO) C151c, Class C, checked against the terrain alerts. [Terrain awareness](docs/systems/terrain-awareness.md) |
| **Flight comparison** | [Compare two revisions](docs/guides/testing.md#repository-checks) to see which alerts, callouts and guidance modes changed. |
| **Mutation testing** | Bugs put into the code on purpose, to find the ones every check would miss. |
| **Safety assessment** | Review [hazards](docs/certification/safety/hazards.md), [failures](docs/certification/safety/failures.md) and [common causes](docs/certification/safety/common-cause.md). |
| **Road tests** | [Aggregate results from nine drives](docs/certification/drives.md) include failures and unresolved questions. No drive passed every limit. |

The project has no flight trials, approvals or demonstrated compliance with the DO-178C airborne software standard. [Certification progress](docs/certification/README.md) tracks the outstanding work.

A pilot directs the work and uses artificial intelligence to write software. [How the work is checked](docs/certification/software.md).

## Where it stands

| Part | State |
| --- | --- |
| Panel firmware (ESP32-P4, 5-inch CrowPanel) | Runs on the bench and on the road with live cabin and pod sensors. |
| Sensor pod MK0 (breadboard) and MK1 (printed box) | Built. Static pressure, airspeed and laser height over Wi-Fi. |
| [MK1-B window pod](hardware/pod-mk1b/README.md) and [breakout build](hardware/breakout-build/README.md) | Revised full-length slide fits. [Bench firmware](firmware/pod-mk1b/README.md) tested on the bare controller. Sensors still unwired. |
| [MK2 Camera flight pod](hardware/pod-mk2/README.md) | Wing tie-down concept using MK1-B’s separate boards and 3000 mAh battery, plus a forward camera. CAD fit checked. Unbuilt. |
| [MK3 Final flight pod](hardware/pod-mk3/README.md) | Wireframe only. The circuit board and body will follow MK2 testing. |
| Cabin case v1 (open tray) | Printed and in use. |
| Cabin case v2 (closed) | Fit checked in a computer-aided design model. Not printed. |
| Android app ([app/android](app/android/README.md)) | Builds and runs. A real phone paired with a panel and took its stream on the bench. Everything else is measured on emulators. |
| Traffic reception, radio navigation and landing aids | Not built. [Traffic](docs/systems/traffic.md) · [radio navigation](docs/systems/navigation/radio-navigation.md) |
| In the air | **Not flown.** |

The [plan](docs/certification/README.md) covers portable flight trials, an uncertified product and a possible FAA application for non-required safety enhancing equipment (NORSEE). Approval for installation is a separate goal.

### Known limitations

- **It has not flown.** The flight director, approaches, leg sequencing, glide and alerts are checked in desktop models, on the simulator and on the road only.
- **Check the aircraft figures.** The firmware's three profiles come from manuals that may not be your aircraft's revision. Check every figure against your own flight manual, or [write a profile](docs/guides/aircraft-profiles.md). [Where each figure comes from](docs/systems/aircraft-profile.md#the-aircraft-figures)
- **Speed warnings can be unavailable.** After a simulated wind shift the panel doubted airspeed for several minutes. See [alert limitations](docs/systems/alerting.md#gaps-and-ideas).
- **The data is a snapshot.** It excludes current aviation notices and temporary restrictions. Do not assume the obstacle data includes wires.
- **Terrain alerts use GPS altitude over a 90 m elevation model.** [Terrain awareness](docs/systems/terrain-awareness.md) says what that can miss.
- **Two sensors are not yet checked against a reference.** Airspeed has a still-air zero but no check against a known pressure. Laser height has not been compared with a measured height in motion.

## Make it yours

The [customization guide](docs/guides/make-it-yours.md) covers three kinds of change.

1. **Your aircraft, with no code.** Copy a profile, replace every figure with your flight manual's, put the file in `aircraft/` on the SD card and choose it on the panel. The panel refuses a file with a figure that cannot be right and says which.
2. **Your data.** [Build the memory card](docs/guides/the-sd-card.md) for the region and data cycle you need. Check the [data licences](docs/reference/attributions.md) before sharing anything.
3. **Your rules.** Change the system page, code and tests together. Preserve the links between numbered rules and their tests. Run the checks and review any changes in simulated flights.

## Hardware

Two units, built from parts you can buy, in printed cases.

- **Cabin unit:** the 5-inch touchscreen and its ESP32-P4, with the attitude sensor, cabin barometer, GPS, light sensor and speaker.
- **Sensor pod:** an ESP32 with a static-pressure sensor, a pitot airspeed sensor and a laser rangefinder, linked to the panel by radio and powered on its own.

[Hardware](hardware/README.md) lists every pod mark and cabin version with its state. [Parts](hardware/parts.md) lists working components and candidates. [Build the hardware](docs/guides/build-the-hardware.md) is the wiring and assembly. The showcase has [the photographs and renders](https://true.aero/#hardware).

## Repository

| Folder | What is in it |
| --- | --- |
| [firmware/panel](firmware/panel) | The flight display: an Arduino sketch for the Elecrow CrowPanel Advanced 5-inch (ESP32-P4) |
| [firmware/pod](firmware/pod) | The sensor pod (ESP32) |
| [firmware/libraries/PodLink](firmware/libraries/PodLink) | The link format the two share, and the version both carry |
| [app/android](app/android/README.md) | The Android app, over [the phone link](docs/systems/phone-link.md) |
| [tests](tests) | The desktop checks and the flights: `tests/run.sh`, or `tests/run.ps1` on Windows |
| [web](web/README.md) | The panel compiled to WebAssembly, the showcase page and the bench page |
| [sim-nxi](sim-nxi/README.md) | Independent G1000 NXi research simulator for comparing instrument layouts |
| [tools](tools/README.md) | Data builders (navigation, terrain, airspace, approaches), test tools and bench tools |
| [hardware](hardware/README.md) | Cabin cases, sensor pods, the pod board and the parts list |
| [docs](docs/README.md) | Guides, one page per system, the certification track, design notes and references |

## Documentation

[The documentation index](docs/README.md) has everything. The pages most people want:

- **Do something:** [get started](docs/guides/getting-started.md) · [build the hardware](docs/guides/build-the-hardware.md) · [fill the SD card](docs/guides/the-sd-card.md) · [add your aircraft](docs/guides/aircraft-profiles.md) · [make it yours](docs/guides/make-it-yours.md) · [test a change](docs/guides/testing.md) · [diagnose a problem](docs/guides/diagnostics.md)
- **Understand a system:** [the catalogue](docs/systems/README.md) has one page per system, with its rules, its limits, its gaps and the decisions behind it.
- **Judge it:** [the certification track](docs/certification/README.md) · [requirements and their tests](docs/certification/requirements.md) · [the safety assessment](docs/certification/safety/hazards.md) · [validation drives](docs/certification/drives.md)
- **Check a source:** [data, licences and attributions](docs/reference/attributions.md) · [sources](docs/reference/sources.md)

## Contributing

Read [the working rules for people and coding agents](AGENTS.md) before sharing changes. Contributions are welcome, from a corrected figure to a new system. [CONTRIBUTING.md](CONTRIBUTING.md) says what a change needs before it is merged. Everyone taking part follows the [code of conduct](CODE_OF_CONDUCT.md).

- **The display showed something wrong, or stayed quiet when it should have spoken:** open an issue. That is the most useful report there is.
- **A weakness someone could exploit** (the pod link, the phone link, a data file): report it privately. [SECURITY.md](SECURITY.md) says how.

## Licence

The software is licensed under the [GPL-3.0](LICENSE) and the hardware designs in `hardware/` under the [CERN-OHL-S-2.0](hardware/LICENSE). Both let you use, change and share the work, and both ask that what you share stays open under the same terms. Outside data keeps its own licence and credits: [attributions](docs/reference/attributions.md).

There is no warranty. You are the pilot in command of anything you build from this.

## The name

In 1929 Jimmy Doolittle flew the first flight made entirely on instruments, with an *artificial* horizon: a line on a gyro dial standing in for the real one. True Horizon draws the true one again: the terrain ahead, the runways and the towers, with the instruments on glass over it.
