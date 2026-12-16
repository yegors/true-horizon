# Tools

Data builders and bench tools. Run them from the project root. Python tools need the packages in `requirements.txt` (`python -m pip install -r requirements.txt`); the data builders are run with `python -I` so that nothing in the working folder is imported by accident. Downloads and outputs go under `.build`, which Git ignores. Each script's first lines give its full usage.

"Windows" means the tool uses PowerShell or a part of Windows (its OCR engine, spell checker or device list) and does not run elsewhere.

## tools

| Tool | What it does | Platform | Covered in |
| --- | --- | --- | --- |
| `navdata.py` | Builds `firmware/panel/NavData.h`, the aerodromes, navaids and fixes, from OurAirports and the FAA's NASR fixes; with `--card`, a set for the card, of North America, Europe or the world | Any | [Below](#fonts-and-navigation-data) |
| `wmm.py` | Builds `firmware/panel/WmmCoefficients.h` from the World Magnetic Model coefficient file | Any | [Below](#fonts-and-navigation-data) |
| `fonts.py` | Rasterises Barlow into `firmware/panel/GlassFonts.h` | Any | [Below](#fonts-and-navigation-data) |
| `terrain.py` | Downloads the Copernicus elevation model and builds the terrain store, its runways and its obstacles; `seal` adds checksums and the list of files to a store and `verify` reads one against them | Any | [Terrain](../docs/systems/terrain-awareness.md) |
| `terrain_readiness.py` | Counts the terrain page's readiness scoreboard (Class C, its approval, NORSEE) from its rows; `--check` in the desktop checks | Any | [Readiness](../docs/systems/terrain-awareness.md#readiness) |
| `airspace.py` | Builds the airspace store from the FAA's airspace files, and NAV CANADA's handbook when present, and seals it with a checksum; `seal` and `verify` for a file already built | Any | [Airspace](../docs/systems/navigation/airspace.md) |
| `dah.py` | Reads Canada's airspace out of NAV CANADA's Designated Airspace Handbook PDF, for `airspace.py` | Any | [Airspace](../docs/systems/navigation/airspace.md) |
| `make_voice.py` | Speaks each new or reworded alert with Piper's Joe voice, keeps the other clips (`--all` for every one), and writes `firmware/panel/VoiceClips.h`, through `voice_clips.py` | Any | [Spoken alerts](../docs/systems/alerting.md#spoken-alerts) |
| `voice_clips.py` | Trims and levels the spoken clips and stores them as 16 kHz mu-law in `VoiceClips.h`, with their checksum | Any | [Spoken alerts](../docs/systems/alerting.md#spoken-alerts) |
| `voice_wav.py` | Writes the clips of `VoiceClips.h` as .wav files, to listen to | Any | [Spoken alerts](../docs/systems/alerting.md#spoken-alerts) |
| `screens.py` | Turns the RGB565 frames from `RenderScreens` into PNG files; `tests/run.ps1 -Screens` calls it | Any | [Getting started](../docs/guides/getting-started.md#run-the-desktop-checks) |
| `flights.sh` | Flies the end-to-end flights over the full terrain store, all at once, and turns their pictures into PNG files; `diff` flies them as they were at a commit too and says what changed | Linux, macOS | [Simulator](../docs/systems/simulator.md#flown-end-to-end) |
| `flightdiff.py` | Sets two runs of the flights side by side, flight by flight: alerts, phrases, the director, the phases, failures; or sums up one run's alerts and short alerts | Any | [Simulator](../docs/systems/simulator.md#flown-end-to-end) |
| `line_coverage.py` | Prints how many of the code lines in each hand-written file of `firmware/panel` the desktop checks run; `tests/run.sh --coverage` builds the checks for it and calls it | Linux, macOS with g++ | [Getting started](../docs/guides/getting-started.md#run-the-desktop-checks) |
| `cert_progress.py` | Counts the certification scoreboard from the rows of the readiness list and the checklist and writes it into the track's front page; the desktop checks run it with `--check` | Any | [The certification track](../docs/certification/README.md#keeping-this-track) |
| `mutate.py` | Mutation testing: makes one small slip at a time in a firmware file, puts each through the checks and flights, and reports the ones nothing noticed | Linux, macOS | [Simulator](../docs/systems/simulator.md#mutation-testing) |
| `version.py` | Prints the firmware's version and commit, stamps a build with its commit, and checks that a checkout is a release; the desktop checks run it with `--check` | Any | [Versions and releases](../docs/guides/releases.md) |
| `blackbox.py` | Reads blackbox logs (info, CSV, GPX, crash location, check) and streams, lists, pulls or marks them over USB | Any | [Blackbox](../docs/systems/blackbox.md) |
| `logview.py` | The log viewer: serves `tools/logview/` to this computer and opens it. One log at a time out of a folder: its figures, an optional online map (`--online-map`), and all it recorded on one timeline, a view of a few lanes at a time | Any, with a browser | [Blackbox](../docs/systems/blackbox.md#the-viewer) |
| `Capture-Panel.ps1` | Saves the frame on the panel's screen as a PNG, after optional commands | Windows | [Capturing frames](../docs/guides/diagnostics.md#capturing-frames) |
| `Bench-Panel.ps1` | Sends commands to the panel and prints the report lines after each | Windows | [Bench scripts](../docs/guides/diagnostics.md#bench-scripts) |
| `Bench-Boots.ps1` | Resets the panel several times and prints each start's frame time and cache counters | Windows | [Bench scripts](../docs/guides/diagnostics.md#bench-scripts), [performance](../docs/design/performance.md) |
| `soak.py` | Restarts the panel over and over, listens to each start, and counts those that restarted by themselves or had their clock tick stopped and brought back. `--rest` keeps it in reset before each, to cool. Its logs stay in `.private/soak` | Any, with `pyserial` | [Blackbox, the tick](../docs/systems/blackbox.md) |
| `Record-Pod.ps1` | Saves the pod's CSV rows (laser range, pressure, temperature) to a file | Windows | [Bench scripts](../docs/guides/diagnostics.md#bench-scripts) |
| `card-upload.ps1` | Puts a file on the panel's SD card over USB while it runs | Windows | [Card uploads](../docs/guides/diagnostics.md#card-uploads-and-usb-disk) |

## tools/plates

The approach pipeline: plates and coded procedures in, the approach pack for the SD card out. [Approaches](../docs/systems/guidance/approach-data.md) gives the order to run them in; [the plate reader](../docs/systems/guidance/plate-reader.md) explains how the NAV CANADA plates are read.

Reading NAV CANADA's outlined labels needs the Arial and Arial Narrow font files (`ARIALN.TTF`, `ARIALNB.TTF`, `arial.ttf`, `arialbd.ttf`). They are read from `C:\Windows\Fonts`, or from the folder named by the `TH_FONT_DIR` environment variable.

| Tool | What it does | Platform |
| --- | --- | --- |
| `plates.py` | Downloads the FAA's d-TPP plates and keeps them current; indexes the NAV CANADA CAP volumes you bought | Any |
| `sync-plates.ps1` | A wrapper for `plates.py` with download limits, pruning and a log, for a scheduled task | Windows |
| `cifp.py` | Downloads and decodes the FAA's CIFP coded procedures and matches them to the plates | Any |
| `approaches.py` | Reads each plate's briefing, minimums, missed approach and notes | Any for FAA plates; Windows for NAV CANADA plates (OCR) |
| `capocr.py` | Merges three OCR readings of a CAP plate word by word and corrects what is certain; used by `approaches.py` | Windows (part of the NAV CANADA OCR) |
| `ocr.ps1` | Reads text from page images with the Windows OCR engine; called by `approaches.py` | Windows |
| `spell.ps1` | Asks the Windows spell checker which words it knows; called by `approaches.py` | Windows |
| `glyphs.py` | Reads characters drawn as outlines by matching their shapes against Arial | Any, with the Arial fonts |
| `planview.py` | Reads a CAP plate's plan view as geometry: scale, tracks, fixes and runways | Any, with the Arial fonts |
| `profile.py` | Reads a CAP plate's profile: fixes in order, distances, altitudes, glidepath | Any, with the Arial fonts |
| `network.py` | Places a procedure's fixes by least squares from the printed figures | Any |
| `aerodrome.py` | Measures runway ends off the CAP aerodrome charts | Any, with the Arial fonts |
| `osm.py` | Fetches OpenStreetMap runway ends for Ontario and checks them against the aerodrome charts | Any |
| `procedure.py` | Joins the readers into one procedure record per NAV CANADA approach | Any, with the Arial fonts |
| `faacheck.py` | Runs the same reader on FAA plates and scores it against CIFP | Any |
| `pack.py` | Packs the approaches into `approaches.bin` for the SD card | Any |

NAV CANADA's plates are sold, not free. Packs built from them are for your own use and must not be redistributed. [Data, licences and attributions](../docs/reference/attributions.md)

## Fonts and navigation data

Three generated headers are committed, so a normal build needs none of the steps below. Put the downloads in `.build/assets`.

- **Type.** `GlassFonts.h` holds Barlow rasterised as 4-bit glyphs. To change sizes or characters, put the Barlow and Barlow Semi Condensed TTF files from the Google Fonts repository in `.build/assets` and run `python tools/fonts.py` (needs Pillow). Barlow is under the SIL Open Font License, kept beside the header as `firmware/panel/BARLOW-OFL.txt`.
- **Navigation data.** `NavData.h` holds 18,282 aerodromes, 3,954 navaids and 67,559 fixes in 1.66 MB. Aerodromes, runways, frequencies and navaids come from the public-domain OurAirports CSV files, and fixes from `FIX_BASE.csv` in the FAA's 28-day NASR subscription. Put them where the first lines of `tools/navdata.py` say, run `python -I tools/navdata.py`, then the desktop checks (`NavDataChecks`). The same inputs always give the same header. `python -I tools/navdata.py --card <folder> [--region na|europe|world]` writes the same tables for the card instead, `<folder>/navdata/navdata.bin`, which the panel installs into its flash ([The SD card](../docs/guides/the-sd-card.md#airports-navaids-and-fixes)); the North America file is the firmware's tables byte for byte. `tests/data/navdata` is a small one, `--box 43,-80,44.5,-78.5 --box 42,-71.5,42.5,-71`, for `NavDataChecks`. FAA fixes are reissued every 28 days, so rebuild before relying on them.
- **Magnetic variation.** `WmmCoefficients.h` comes from the World Magnetic Model 2025 coefficient file, which is public domain and valid to the end of 2029. `python -I tools/wmm.py` rebuilds it, and `MagChecks` holds the official test values.

The navigation database makes the panel program 2.9 MB, so the panel uses its own partition table, `firmware/panel/partitions.csv`, with two 8 MB program slots and the settings where they have always been.
