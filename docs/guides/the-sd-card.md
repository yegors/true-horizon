# The SD card

The panel reads its terrain, obstacles, airspace and approaches from a microSD card in its TF slot, installs airports, navaids and fixes from it, and writes its blackbox logs there. Everything on the card is built on a computer from public data with the tools in [tools/](../../tools). None of it is in the repository.

> [!WARNING]
> True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference. The data on the card is only as current as the day it was built.

## The card

- **Size:** 32 GB or larger. The terrain store alone is 16.9 GB.
- **Format:** FAT32. The firmware does not read exFAT, which most cards of 64 GB and more come formatted with, so reformat those. The Windows Format dialog offers FAT32 only up to 32 GB; for a larger card use a FAT32 formatting tool, `mkfs.vfat -F 32` on Linux, or Disk Utility's **MS-DOS (FAT)** on macOS.
- **When:** put the card in before power-on. The panel mounts it once at start-up.
- **Space for logs:** at start-up the blackbox deletes its oldest sessions until 2 GB of the card is free. It never touches anything outside `LOGS`.

The slot's wiring is in [Build the hardware](build-the-hardware.md#sd-card).

## What goes where

Everything sits under the root of the card, one folder for each set of data. Each folder comes from one tool and one source, on that source's own cycle, so a set is brought up to date by replacing its folder and nothing else. Folder and file names are exactly as shown.

```
navdata/navdata.bin         airports, navaids and fixes, installed into the panel (tools/navdata.py --card)
navdata/runways.bin         runways drawn on the outside view and the map (tools/terrain.py runways)
navdata/info.txt            the set's region, sources and dates, for people
obstacles/obstacles.bin     masts, towers and turbines (tools/terrain.py obstacles)
obstacles/info.txt          the obstacle file's date, which Settings shows
aircraft/*.txt              your own aircraft profiles, written by hand (aircraft-profiles.md)
terrain/info.txt            the terrain store (tools/terrain.py build)
terrain/<level>/<row>.pk    16.9 GB of terrain chunks
terrain/files.bin           the list of a sealed store's files (tools/terrain.py build or seal)
airspace/airspace.bin       the airspace store (tools/airspace.py build)
airspace/info.txt           its sources and dates, for people; the panel does not read it
approach/approaches.bin     the approach pack (tools/plates/pack.py)
LOGS/2025-01-01_1200Z_123.BIN   a blackbox session, written by the panel: its start in UTC, and its number
LOGS/00000123.BIN           the same before the GPS has given the date, and for good if it never does
LOGS/<the session's name>.CORE   a crash's core dump, beside the session it ended
LOGS/INDEX.DAT              a summary of each session, for Settings -> Blackbox
```

| On the card | What it gives | Changes | Needs |
| --- | --- | --- | --- |
| `navdata/` | Airports, navaids and fixes for direct-to, the map, the glide and the terrain alerting, in place of the firmware's own; the runways on the outside view | Every 28 days (fixes), OurAirports any day | Nothing else for the airports; the terrain store for the runways |
| `obstacles/` | **OBSTACLE**, and the masts on the outside view and the map | Daily (the FAA's file) | The terrain store |
| `terrain/` | The outside view, **TERRAIN** and **PULL UP**, the map's ground and the terrain profile | Never: the ground has no cycle | Nothing else |
| `airspace/` | Airspace on the map, the profile and in the outside view, and what is told before entering it | Every 56 days | The terrain store: the panel loads airspace only once the terrain store has opened |
| `approach/` | The approach pages and the flight director's approach guidance | Every 28 days | Nothing else |
| `aircraft/` | Aircraft profiles beside the firmware's, chosen in **Settings → Aircraft**. [Aircraft profiles](aircraft-profiles.md) | When you write one | Nothing else; a profile chosen is kept on the panel |
| `LOGS/` | Blackbox sessions that outlast a power-off | Written by the panel | Only a card |

A card written before 12 December 2026 has `runways.bin` and `obstacles.bin` in `terrain/`. The panel still reads them there when the new folders do not hold them, and **Settings → Nav data** names the folder each came from.

**With no card** the panel still runs everything in its own memory: the flight display over a flat grid, the instruments, the flight director, the magnetic model, the voice, and the airports, navaids and fixes, either the firmware's own or the set last installed from a card. There is no outside view, no terrain or obstacle alert (in flight the panel says **TERRAIN N/A** once), no airspace and no approach, and the blackbox keeps only the last few minutes in memory.

### Airports, navaids and fixes

These are the one set the panel keeps in its own memory as well as reading from the card, because direct-to, the nearest aerodromes and the glide to one after an engine failure must work with a dead card. The firmware carries North America's set as it was when the firmware was built. A set on the card, `navdata/navdata.bin`, is installed into the panel's flash and used in its place from then on, card or no card:

1. Copy the `navdata` folder that `tools/navdata.py --card` wrote to the card, and power the panel on.
2. On the ground (airspeed under 30 kt or GPS groundspeed under 20 kt, and neither faster), in the first two minutes after power-on, the panel reads the set, checks it, and shows the **NAV DATA** page while it writes it into its flash, about half a minute for North America. Then it restarts and uses it. Before the restart nothing has been read from the new set: the glide, the map and direct-to hold places by their number in the set, and another set's numbers are other places, so a set is never changed while the panel runs.
3. **Settings → Nav data** then says **Installed** for the airports and the navaids and fixes, with the region and the date.

The panel installs a set only when it is not the one installed already, not older than the one in use of the same region, and not older than the firmware's own North America. A set found in the air, or after the first two minutes, waits for the next start, and **Settings → Nav data** says so. An install cut short (power lost) leaves no set in the flash, and the panel uses the firmware's own until a start completes it. A set installed and later found damaged, or a firmware whose own set is newer, also gives way to the firmware's, and Settings says which.

`PANEL NAVDATA` lines on USB report each step: the set installed at start-up, the card's set and what became of it, and how long the install took.

## Build the data

Each dataset has its own guide. They share two first steps:

1. Install the Python packages, from the project root: `python -m pip install -r requirements.txt`.
2. Download OurAirports' `airports.csv` and `runways.csv` from `https://davidmegginson.github.io/ourairports-data/` into `.build/assets/ourairports/`. The terrain runways, the airspace store and the approach pack all read them. Nothing fetches them for you.

Then build what you want on the card:

0. **Airports, navaids and fixes**, optional: the firmware's own are North America's. `python -I tools/navdata.py --card .build/card` writes `.build/card/navdata/` for North America (1.7 MB); add `--region europe` (0.3 MB) or `--region world` (2.7 MB). Fixes come from the FAA's NASR file, so only sets with the United States have them. [Rebuilding the navigation data](../../tools/README.md#fonts-and-navigation-data)
1. **Terrain.** Download about 12 GB of Copernicus DEM tiles, build the 16.9 GB store, then the runway file (into `navdata/`) and the obstacle file (into `obstacles/`). [Terrain awareness](../systems/terrain-awareness.md#preparing-the-card)
2. **Airspace.** Download the FAA's two airspace files and, for all of Canada, NAV CANADA's Designated Airspace Handbook, then build the 1.4 MB store. [Airspace](../systems/navigation/airspace.md#building-the-store)
3. **Approaches.** Download the FAA's CIFP and approach plates and, if you want Canada, buy NAV CANADA's plates, then build the pack, about 13 MB. Reading Canadian plates runs on Windows only. [Approaches](../systems/guidance/approach-data.md)

A store or pack you build with NAV CANADA or openAIP data is for your own use. Do not share or publish it. [Data, licences and attributions](../reference/attributions.md)

## Outside North America

The card's layout is the same everywhere, and each set is built for a region on its own. What a pilot in Europe can load today, and what is missing:

| Set | Europe | How |
| --- | --- | --- |
| Terrain | Yes: Copernicus covers the world at 3 arc-seconds | `terrain.py download .build/dem-eu --region europe`, then `build` as for North America. One store holds one build: to fly both, build one store from both regions' tiles |
| Airports and navaids | Yes, from OurAirports | `navdata.py --card .build/card --region europe`: 3,791 aerodromes and 2,703 navaids. An aerodrome without a code of five letters or fewer is left out, as in North America: about 3,700 farm and microlight strips, which the nearest list and the glide then do not know |
| Runways on the outside view | Yes, from OurAirports | `terrain.py runways .build/card --region europe` |
| Fixes | No | No country but the United States publishes its fixes freely. Direct-to by a fix's name does not find European fixes |
| Obstacles | No | The FAA's file covers the United States. European states publish theirs separately, if at all. With no obstacle file there are no **OBSTACLE** alerts, and **Settings → Nav data** says so |
| Airspace | No | `tools/airspace.py` reads the FAA's files and Canada's. openAIP publishes Europe's under a non-commercial licence; reading it is not written |
| Approaches | No | The approach pack is built from the FAA's CIFP and NAV CANADA's plates. Europe's procedures are not public in a form the tools read |

Two things in the firmware are North American as well: the altimeter setting is entered in inches of mercury only, and the airspace map leaves out airspace whose floor is 18,000 ft or more, where the United States' flight levels begin. Neither has been changed for Europe.

## Get files onto the card

| Way | Use it for | Speed (measured on one panel) | Runs on |
| --- | --- | --- | --- |
| Card reader | Everything; the only practical way for the terrain store | The card's own | Any computer |
| [tools/card-upload.ps1](../../tools/card-upload.ps1) | One file at a time while the panel runs: obstacles, airspace, the approach pack | 239 KB/s over the panel's own USB; 27 KB/s over the UART bridge | Windows (PowerShell) |
| USB disk | Copying files to and from the card without taking it out, on the ground | 1.5 MB/s read, 0.9 MB/s write | Any computer that mounts a USB drive |

### Card reader

Copy the folders the tools wrote (`navdata`, `obstacles`, `terrain`, `airspace`, `approach`) to the root of the card, so that `/terrain/info.txt`, `/obstacles/obstacles.bin`, `/airspace/airspace.bin` and the others are on it. To update one set, replace its folder; the others are untouched.

Then `python tools/terrain.py verify <the card's root>` reads the terrain store on the card against its checksums and its list of files, as the panel will ([Preparing the card](../systems/terrain-awareness.md#preparing-the-card)). A store sealed before 10 December 2026 has no list and is failed by the panel as **TERRAIN FAIL**: run `python tools/terrain.py seal` on the copy it was built as, and copy `terrain/files.bin` and `terrain/info.txt` to the card.

### card-upload.ps1

The script sends one file and the panel writes it beside its place as `<path>.part`. Only when the whole file has arrived and its CRC matches is it moved into place, so an interrupted upload leaves the old file as it was. Five seconds without a byte ends the transfer.

Over the panel's own USB, the USB 2.0 socket:

1. Connect a cable to the panel's USB 2.0 socket as well as the UART socket.
2. Start the panel's own USB port: send `u` on the UART link, or open **USB disk** once. It then runs until the panel restarts.
3. Run, from the project root:

```powershell
.\tools\card-upload.ps1 -File .build/assets/plates/card/approach/approaches.bin -Path approach/approaches.bin
```

The script finds the panel's port by itself (Espressif's USB ID `303A`, but not `1001`). If it finds more than one, name it with `-Port`.

Over the UART bridge, the socket the panel is flashed through, name the port:

```powershell
.\tools\card-upload.ps1 -File .build/airspace-na/airspace/airspace.bin -Path airspace/airspace.bin -Port <panel port>
```

`-Baud` is 460800 by default; 115200 also works. At 921,600 baud the bridge garbles bytes and the CRC rejects the file. At 460,800 the obstacle file takes about 90 s and the airspace store about 52 s.

- `-Path` is the file's place under the card's root: letters, digits, `.`, `_`, `-` and `/` only, no leading `/` and no `..`. Missing folders are made.
- A new `obstacles/obstacles.bin` or `airspace/airspace.bin` is loaded at once. A new `approach/approaches.bin` is read at the next start, and a new `navdata/navdata.bin` is installed at the next start on the ground: restart the panel after sending one.
- The panel refuses an upload when there is no card or while USB disk is open. It answers with `PANEL UPLOAD failed ...` and logs `PANEL UPLOAD done path=... bytes=... ms=...` on success.

There is no bash version of the script. On Linux or macOS, use a card reader or USB disk.

### USB disk

USB disk hands the card to a computer as a removable drive.

1. Connect a cable to the panel's USB 2.0 socket.
2. Open **Settings → Storage** and tap **Open as USB disk**, at its foot. It is offered on the ground only, with a card in the panel: airspeed, where there is any, under 30 kt and GPS groundspeed, where there is a fix, under 20 kt.
3. The panel closes the blackbox session and stops reading terrain, then shows the **USB DISK** page. The computer sees a removable drive, listed as `TRUEHRZN Panel SD card`.
4. Copy the files, then eject the drive on the computer. Ejecting, pulling the cable, or **Cancel** before the computer has read the card restarts the panel, which mounts the card afresh and reads every file again.

The panel and the computer never use the card at the same time. The panel does not draw the flight display while USB disk is open.

## Check what the panel found

At start-up the panel reports the card on USB:

| Line | Meaning |
| --- | --- |
| `PANEL TERRAIN card=none` | No card, or it did not mount. Check that it is FAT32. |
| `PANEL NAVDATA installed region="Europe" airports=3791 ...` | At start-up: the set installed from a card, in use. `PANEL NAVDATA firmware: none installed` when the firmware's own is. |
| `PANEL NAVDATA card region="Europe" date=...: to install on the ground` | The card's set, and what becomes of it: `installed` (the one in use), `older than the set in use`, `installs at the next start`, or `not a whole set`. Then `installing`, `installed in ... ms: restarting`, or `install failed`. |
| `PANEL APPROACH ok airports=3284 cifp=2612 cap=2611` | The approach pack, its airports, its FAA cycle and its NAV CANADA edition. `PANEL APPROACH none` when there is none or the firmware cannot read its version. |
| `PANEL TERRAIN card=ok store=none` | A card without a terrain store. Approaches and logs still work; airspace does not. |
| `PANEL TERRAIN card=ok store=bad` | A `terrain/info.txt` the panel cannot read: build the store again. It says **TERRAIN FAIL**. |
| `PANEL TERRAIN store=bad sum="terrain heights"` | Something of a sealed store failed its checksum, named in `sum=`: copy the store to the card again and run `python tools/terrain.py verify` on the card. It says **TERRAIN FAIL**. [The store's checksums](../systems/terrain-awareness.md#the-stores-checksums) |
| `PANEL TERRAIN card=ok khz=20000 store=3s levels=8 tiles=4230 built=... runways=10577 obstacles=201411 airspace=3242 at=...` | The terrain store, with the runway, obstacle and airspace counts. `airspace=0` when there is no airspace store or it failed its checks. |

The counts above are from a card built for FAA cycle 2612, CAP edition 2611 and airspace effective 2026-10-29.

![Settings, Storage: the card's free space, and how much of it is nav data, recordings and other files](../screens/storage.png)

![Settings, Nav data: each set in the firmware and on the card, with what it holds, where it is, its date and age, and its size](../screens/navdata.png)

**Settings → Storage** shows the card: its size, what is free, and how much of it is nav data, recordings, aircraft profiles and other files, and at its foot the key that opens it as a USB disk. **Settings → Nav data** lists each set, in the firmware, installed in the panel, or on the card: what it holds and where it came from, its folder, its date and age, and its size. A store the panel did not find is amber there, and so are airspace whose cycle is over or whose file has no checksum, a card with no obstacle file (there are no obstacle alerts without one), and a set on the card that was not installed. **Settings → Blackbox** lists the sessions on the card. More USB checks are in [Diagnostics](diagnostics.md).
