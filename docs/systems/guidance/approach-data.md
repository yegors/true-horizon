# Approaches

The panel never shows a plate. Charts are a format for paper. The panel reads off each plate what a pilot uses it for and shows that in its own style: the approaches an airport has, the minimums for the aircraft's category, the missed approach, the equipment needed and the frequencies. It flies the approach on the flight director from the FAA's coded procedures (CIFP) in the United States, and from legs read off the plate in Canada.

All of it comes from one file on the SD card, `approach/approaches.bin`, the approach pack. This page is how to build it. How approaches are chosen, briefed and flown on the panel is in [Guidance](README.md#approaches). How the plates are read, and how far the reading can be trusted, is in [The plate reader](plate-reader.md).

> [!WARNING]
> True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference. Fly approaches on certified equipment and the current official charts. The approach guidance is for when that equipment is gone.

## Sources

| Source | What it gives | Licence | How you get it |
| --- | --- | --- | --- |
| FAA CIFP, Coded Instrument Flight Procedures (ARINC 424) | The coded legs of every US approach: transitions, final, missed approach, holds; runways, navaids, minimum safe altitudes | US government work, public domain | `tools/plates/cifp.py sync` downloads it |
| FAA d-TPP, the Digital Terminal Procedures Publication | The US plates: briefing strip, minimums, missed approach in words, notes | US government work, public domain | `tools/plates/plates.py faa` downloads it |
| FAA NASR airport data, optional | Runway lights, VGSI, landing distance and every frequency of a US airport | US government work, public domain | By hand |
| OurAirports | Aerodromes, runway ends, navaids and frequencies, mostly for Canada | Public domain | By hand |
| NAV CANADA Canada Air Pilot (CAP), as eCAP PDFs, optional | The Canadian plates, from which briefs and legs are read | © NAV CANADA | Bought and downloaded by hand |
| OpenStreetMap runways, optional | Runway ends for Canadian aerodromes that no other source surveys | ODbL 1.0 | `tools/plates/osm.py fetch` downloads it |

Everything downloaded and everything made from it lives under `.build/assets/`, which is git-ignored. Credits are in [Data, licences and attributions](../../reference/attributions.md).

**NAV CANADA's plates are for your own use.** Never share or publish the plates, or a pack built with them. `pack.py --us-only` builds a pack from FAA data alone, which you may share.

## What you need

| Part | Disk | Time | Runs on |
| --- | --- | --- | --- |
| FAA plates, approaches only, one cycle | 2.8 GB; 3.75 GB of zips while downloading | The download | Any |
| FAA plates, every chart, one cycle | 3.8 GB | The download | Any |
| CIFP, one cycle | 9 MB zip, 47 MB decoded | Not measured | Any |
| Reading the FAA plates (`approaches.py extract --source faa`) | About 55 MB for the FAA and CAP 4 together, OCR cache included | Not measured | Any |
| Indexing one eCAP volume (`plates.py nav-canada`) | Its PDFs, 121 MB for CAP 4 | About 3 minutes for CAP 4's 763 pages | Any; needs `pypdf` |
| Reading the CAP plates (`approaches.py extract --source nav-canada`) | Cached renders under `approaches/ocr/` | Not measured | **Windows only**: OCR and spell check |
| Canadian runway ends and procedures (`aerodrome.py`, `procedure.py`) | A few MB | A few minutes and about 30 minutes for CAP 4 | Any, with the Arial fonts (below) |
| The pack (`pack.py`) | About 13 MB | Not measured | Any |

Keeping the current cycle and the next one doubles the plate space.

**Windows-only steps.** Canadian plates draw their notes, profile and missed approach as outlines, which are read with the OCR engine built into Windows 10 and 11 (`tools/plates/ocr.ps1`) and checked with the Windows spell checker (`tools/plates/spell.ps1`). There is no equivalent on Linux or macOS, so Canadian approaches are built on Windows. The Canadian readers also match characters against Arial and Arial Narrow (`ARIALN.TTF`, `ARIALNB.TTF`, `arial.ttf`, `arialbd.ttf`). They are read from `C:\Windows\Fonts`; elsewhere set `TH_FONT_DIR` to a folder holding them. The FAA side runs anywhere.

## Step 0: get the inputs

Run every command from the project root, after `python -m pip install -r requirements.txt`.

1. **OurAirports.** Download `airports.csv`, `runways.csv`, `navaids.csv` and `airport-frequencies.csv` from `https://davidmegginson.github.io/ourairports-data/` into `.build/assets/ourairports/`. No tool fetches them for you.
2. **FAA NASR, optional.** From the FAA's 28-day NASR subscription, download the airport and frequency CSV zips of the current cycle, `https://nfdc.faa.gov/webContent/28DaySub/extra/<DD_Mon_YYYY>_APT_CSV.zip` and `..._FRQ_CSV.zip`, and unzip both into `.build/assets/faa/nasr-<yyyy-mm-dd>/`, named for the cycle's first day. `pack.py` reads `APT_BASE.csv`, `APT_RWY.csv`, `APT_RWY_END.csv` and `FRQ.csv` from the newest such folder. Without them, US runways carry CIFP's figures only.
3. **FAA plates.** `python -I tools/plates/plates.py faa --charts approaches,diagrams` downloads the current cycle and, once it is published, the next ([below](#the-faa-plates)).
4. **CIFP.** `python -I tools/plates/cifp.py sync` downloads and decodes the current and next cycle ([below](#cifp)).
5. **NAV CANADA, optional.** Buy and download the eCAP volumes, then index them ([below](#nav-canada-plates)).
6. **OpenStreetMap, optional.** `python -I tools/plates/osm.py fetch` runs one Overpass query for Ontario's runways into `.build/assets/osm/<date>/`. Only Ontario is fetched.

### The FAA plates

The d-TPP holds every US terminal chart as one PDF per page. The FAA republishes it every 28 days, at 0901Z on an AIRAC date. A cycle is named YYNN: 2612 is the twelfth cycle of 2026. The next cycle appears 20 days before it takes effect. The script finds the cycles on the FAA's [d-TPP page](https://www.faa.gov/air_traffic/flight_info/aeronav/digital_products/dtpp/) and checks each against its metafile.

```
python -I tools/plates/plates.py cycles
python -I tools/plates/plates.py faa --airports KPAE,KBFI,KSEA --dry-run
python -I tools/plates/plates.py faa --charts approaches,diagrams --bbox 46,-124,49.5,-120
python -I tools/plates/plates.py faa --charts all --max-gb 5 --prune
python -I tools/plates/plates.py status
```

| Option | Effect |
| --- | --- |
| `--charts` | `all` (the default), or a comma list of `approaches`, `diagrams`, `departures`, `arrivals`, `minimums`, `hotspots`, `lahso`, `other`. The pack uses approaches. |
| `--airports` | ICAO idents or FAA identifiers, e.g. `KPAE,BFI`. |
| `--bbox` | `south,west,north,east` in degrees. Needs OurAirports' `airports.csv`. |
| `--cycles` | `current,next` (the default), or a cycle number such as `2612`. |
| `--max-gb` | Stop before downloading more than this per cycle. 1 by default. |
| `--dry-run` | Report what would be downloaded. Only the metafiles are fetched. |
| `--no-zips` | Fetch every chart singly, never a whole zip. |
| `--prune` | Remove ended cycles, and their staged zips, once the cycle in effect is complete for this selection. |
| `--verify` | Re-hash every chart here and re-read the zip directories. |
| `--keep-zips` | Keep whole zips in `.staging` after unpacking. |
| `--delay` | Seconds between requests, 0.25 by default and at least 0.1. Goes before the command: `plates.py --delay 1 faa ...`. |

Before downloading, each cycle prints what is selected, what is already here and the download plan. When the missing charts make up at least half of one of the FAA's four 1 GB zips, the script fetches the zip and unpacks the wanted charts. Otherwise it fetches them one by one.

| Selection, cycle 2612 | Charts | Size | Download |
| --- | --- | --- | --- |
| All charts | 24,013 | 3.8 GB | zips A–D, 3.75 GB |
| Approaches | 11,049 | 2.8 GB | zips A–D, 3.75 GB; or 2.8 GB singly with `--no-zips` |
| Approaches and diagrams | 11,974 | 2.9 GB | zips A–D, 3.75 GB |
| KPAE, KBFI and KSEA, all charts | 105 | 24.2 MB | singly, about 30 s |

How a run behaves:

- **Re-runs.** A run with nothing new makes three requests and downloads nothing. Charts already here are kept. A zip download stopped half way resumes. The manifest is rewritten every 30 s, so an interrupted run loses little. A chart whose size changes mid-cycle is fetched again.
- **Old cycles.** The previous cycle stays until `--prune` is given and the cycle in effect is complete for the selection.
- **Two runs.** A lock file stops a second run from starting while one is going. A lock older than 12 hours is taken over.
- **Politeness.** One request at a time, at least 0.25 s apart, with backoff on errors and `Retry-After` honoured.
- **Safety.** Downloads are treated as data and never run. File names and zip members are checked before they become paths, and each chart is checked for its size, CRC and PDF header.

On Windows, `tools/plates/sync-plates.ps1` wraps the same commands and appends what they print to `.build/assets/plates/sync.log`: `.\tools\plates\sync-plates.ps1 -Charts approaches,diagrams -Airports KPAE,KBFI,KSEA`. Its options are the same, as `-Charts`, `-Airports`, `-Bbox`, `-Cycles`, `-MaxGB`, `-DryRun`, `-NoZips` and `-Prune`, plus `-Source`, `-From` and `-Edition` for NAV CANADA.

### CIFP

`cifp.py sync` fetches the FAA's CIFP zip for the current and the next cycle, about 9 MB each, from the [CIFP page](https://www.faa.gov/air_traffic/flight_info/aeronav/digital_products/cifp/download/), and decodes it into `.build/assets/plates/cifp/<cycle>/cifp.json`, about 47 MB. A run with nothing new costs a page and a HEAD request per cycle.

- `--cycles` takes `current`, `next`, `both` (the default) or a cycle number.
- `--airports` and `--bbox` narrow what is written, not what is read.
- `--dry-run` fetches nothing but the page.
- `cifp.py show KPAE` lists an airport's approaches; `cifp.py show KPAE I16RZ` prints one.

CIFP covers the United States only. NAV CANADA publishes no coded procedures.

### NAV CANADA plates

The CAP is sold as electronic PDFs (eCAP), one volume at a time, on NAV CANADA's online store, products.navcanada.ca, under **Shop Electronic Products → PDFs for Download → Electronic Download – Canada Air Pilot (eCAP)**. You need your own store account. Nothing here logs in to the store. The CAP follows the 56-day AIRAC cycle.

| Volume | Covers |
| --- | --- |
| eCAP 1 | Yukon, Northwest Territories, Nunavut |
| eCAP 2 | British Columbia |
| eCAP 3 | Alberta, Saskatchewan, Manitoba |
| eCAP 4 | Ontario |
| eCAP 5 | Quebec, in English |
| eCAP 6 | Quebec, in French, with its own general pages |
| eCAP 7 | Atlantic: New Brunswick, Nova Scotia, Prince Edward Island, Newfoundland and Labrador |
| eCAP GEN | General pages for every volume but 6, free with a volume |

NAV CANADA also publishes Canadian Airport Charts free of charge; nothing here uses them.

1. Buy the volumes for the areas you fly, plus eCAP GEN, and download them.
2. Put one edition's PDFs in one folder. Zips of PDFs are read too.
3. Index them, first with `--dry-run` to see what is found:

```
python -I tools/plates/plates.py nav-canada --from <folder> --dry-run
python -I tools/plates/plates.py nav-canada --from <folder>
```

The PDFs are copied unchanged to `.build/assets/plates/nav-canada/<cycle>/`, and each page is indexed by NAV CANADA's page identifier. The edition comes from the pages' "Effective" line; if they do not say, give it with `--edition 2611` or `--edition 2026-10-29`. Files are recognised by SHA-256, so a second run on the same folder parses nothing twice, and a volume added later joins the same edition. Pages it cannot place, such as the cover and the index, go to `unindexed.json` for checking by eye.

Only CAP 4 (Ontario) has been read so far. The other volumes are expected to share its layout. After importing one, look through `unindexed.json` and a sample of the manifest.

## Approach data for the panel

With the inputs in place, build the pack:

```
python -I tools/plates/approaches.py extract --source all
python -I tools/plates/aerodrome.py
python -I tools/plates/procedure.py
python -I tools/plates/pack.py
```

1. `approaches.py extract` reads every approach plate on disk into `approaches/<source>/<cycle>/approaches.json`: briefing strip, frequencies, minimums, missed approach, notes and equipment. `--source faa`, `nav-canada` or `all`; `--cycle` and `--airports` narrow it. The Canadian part is **Windows only**. On Linux or macOS, use `--source faa`. `approaches.py show CYTZ` prints what was read for an airport, and `approaches.py audit` lists every OCR'd text withheld and why.
2. `aerodrome.py`, Canada only, measures the runways off each CAP aerodrome chart. Optional: without it, Canadian thresholds come from OurAirports.
3. `procedure.py`, Canada only, reads each CAP plate's plan view and profile into a procedure record with its legs. Without it, Canadian approaches are packed as briefs with no path to fly. `--only CYTZ,CYYZ` reads only those aerodromes.
4. `pack.py` joins everything and writes `.build/assets/plates/card/approach/approaches.bin`.

`pack.py` takes:

| Option | Effect |
| --- | --- |
| `--airports KPAE,KBFI` | Only these airports. |
| `--bbox S,W,N,E` | Only the airports inside. |
| `--us-only` | Leave out NAV CANADA's data. Use it for any pack you share. |
| `--out <file>` | Write elsewhere. |
| `--cifp-cycle`, `--faa-cycle`, `--cap-edition` | Choose the cycles; by default the CIFP cycle in force today, the plates of the same cycle and the newest CAP edition on disk. |

Beside the pack, `not-flown.json` lists every approach packed without a path to fly, with the reason, and `crosscheck.json` lists every plate figure that disagrees with CIFP or NASR.

The desktop checks use a pack built this way from FAA data alone, committed in `tests/data/approach/`:

```
python -I tools/plates/pack.py --airports KPAE,KBFI,KSEA --us-only --out tests/data/approach/approaches.bin
```

### What the pack holds

- **Every approach.** Every approach charted in the d-TPP or the CAP volumes on disk is packed, whatever its type, and briefed with everything read off its plate. One with no path to fly carries the reason instead. Only pages that are instructions rather than approaches are left out.
- **US approaches** have their CIFP legs. Where the plate is on disk they also get its briefing, minimums, missed approach and notes. Without the plate, the briefing comes from CIFP and the missed approach is written out from its legs, but there are no minimums. Plates CIFP does not code (military charts, charted visual, helicopter, CAT II/III and PRM charts) are packed with their brief and no legs.
- **Canadian approaches** have the plate's data and, where every fix of the final was placed with two readings that agree, legs read off the plate. One whose final could not be placed is briefed in full, carries no legs, and says what is missing. Nothing is built from the course alone.

Built from FAA cycle 2612 and CAP 4 edition 2611, the pack was 12.6 MB for 3,284 airports: 11,824 US approaches, 10,171 of them coded in CIFP, and 330 Canadian ones, 264 of them with legs.

## Putting it on the card

Copy `.build/assets/plates/card/approach` to the root of the card, so that `/approach/approaches.bin` is on it. Or send it over the panel's own USB while the panel runs (Windows only), measured at about 50 s for a 12 MB pack:

```powershell
.\tools\card-upload.ps1 -File .build/assets/plates/card/approach/approaches.bin -Path approach/approaches.bin
```

Then restart the panel: it reads the pack's index at start-up. The approach pack works without the terrain store. At start-up the panel reports `PANEL APPROACH ok airports=<count> cifp=<cycle> cap=<edition>`, or `PANEL APPROACH none`. Every way of getting files onto the card is in [The SD card](../../guides/the-sd-card.md#get-files-onto-the-card).

## Keeping it current

The FAA cycle is 28 days and the CAP's 56. Rebuild the pack each cycle. A weekly plate sync picks up each FAA cycle at least 13 days before it takes effect. The first run fetches two full cycles, about 7.5 GB with every chart, then one cycle every four weeks. Check it with `python -I tools/plates/plates.py status`.

On Windows, to sync every Sunday at 03:00, run this once in PowerShell from the project root. It is not registered for you:

```powershell
$action = New-ScheduledTaskAction -Execute 'powershell.exe' -WorkingDirectory $PWD -Argument "-NoProfile -File `"$PWD\tools\plates\sync-plates.ps1`" -Charts all -MaxGB 5 -Prune"
$trigger = New-ScheduledTaskTrigger -Weekly -DaysOfWeek Sunday -At 3am
$settings = New-ScheduledTaskSettingsSet -StartWhenAvailable -RunOnlyIfNetworkAvailable -ExecutionTimeLimit (New-TimeSpan -Hours 4)
Register-ScheduledTask -TaskName 'True Horizon plates sync' -Action $action -Trigger $trigger -Settings $settings
```

The task syncs the plates only; `cifp.py sync` fetches CIFP when you build. It runs as you, and `python` must be on your PATH; if it is not, add `-Python C:\path\to\python.exe` to the argument string. Remove it with `Unregister-ScheduledTask -TaskName 'True Horizon plates sync'`.

On Linux or macOS, a crontab line does the same:

```
0 3 * * 0 cd /path/to/true-horizon && python3 -I tools/plates/plates.py faa --charts all --max-gb 5 --prune && python3 -I tools/plates/cifp.py sync
```

## What the panel gives, and what is still on the chart

For each detail a pilot takes from a plate: where the panel gets it, and what is not carried.

| Detail | US (CIFP and the plate) | Canada (the plate) |
| --- | --- | --- |
| Step-down fixes | Coded legs with their altitudes, on Legs and Profile | Profile columns with their segment altitudes, in the legs when every fix from the final approach fix in is placed |
| DME and along-track distances | Each leg's distance on Legs and Profile, and DME arcs. A fix's DME is not shown | The same, from the placed fixes. The DME figures are used to place fixes; the panel does not show them |
| Circling restrictions | The plate's notes on Brief and Minimums, and circling minimums by category | The same, where the OCR'd notes passed the checks |
| Alternate and inoperative-component notes | *Alternate NA* or non-standard on Minimums. The TPP's inoperative-components table is not carried: raise the minimums by hand when lights are out | The plate's notes only. CAP GEN's tables are not carried |
| Cold-temperature limits | The cold-temperature airport flag and limit on Minimums. The correction table is not carried | Not carried. The corrections are in CAP GEN |
| Procedure-turn side and limits | Coded PI and holding legs: turn direction, outbound course and distance limit on Legs | Not read. An approach that needs a procedure turn is flown from a transition or vectors |
| Timing table | FAF-to-MAP distance, from the plate's table or else the legs, with times for 70 to 130 kt on Profile | The same, from the legs |
| Navaid frequency, ident and course | Brief: frequency, Morse ident, final course (CIFP's ident wins where the plate's strip was misread) | Brief, from the plate's navaid box and heading, which are real text |
| Required equipment | Brief: ILS, DME, ADF, radar, RNP AR, authorization, from the name and notes | The same, from the name and notes |

## Limits

- **Canadian plates are downloaded by hand,** and read on Windows only. The d-TPP covers the United States, Puerto Rico and the US Virgin Islands. Pacific charts are in the Chart Supplement, not the d-TPP.
- **Change Notices.** The d-TPP published on a Change Notice date already includes it, so a 28-day sync is enough.
- **Bounding boxes.** `--bbox` knows only the airports that OurAirports can place by ICAO ident or FAA identifier. A chart whose airport it cannot place is left out.
- **Changed charts.** Only a change of size is noticed between full checks. `--verify` re-hashes everything.
- **US minimums need the plates.** Only the airports whose plates are synced have minimums, missed-approach words and notes; the rest carry CIFP's briefing only. Military charts are not read for minimums.
- **Canadian legs are read, not coded.** A Canadian fix is in the legs only when two readings of the plate agree. Holds are not read, so a Canadian missed approach ends where its hold begins, and the panel says so. Each new volume needs its own run of `procedure.py`, and a look through what it withheld, before it is trusted. Check any Canadian brief against the plate. [How far the reading can be trusted](plate-reader.md)
- **The engine has known edge cases.** `ApproachChecks <card root>` flies every approach in a pack on the desktop. Of 10,434 approaches with a path, six did not reach the runway and the missed approach: four step-down finals that cross the final fix high (KHWV VOR 6, KIAG NDB 28, KSFM VOR 25, PAWM RNAV 15), a circling approach never counted as on its final (KSAV VOR/DME-A), and a helicopter's steep final flown at the checks' 100 kt (KAST COPTER LOC 26). Positions are worked out on a flat plane around the airport, which is close enough within 30 NM and drifts beyond.
- **Billy Bishop (CYTZ).** None of its five approaches is placed: each final fix has one reading only. The offset RNAV finals are tied laterally only by the distance to the threshold, and LOC 26's fixes are placed along the course by ITZ DME with 0.76 NM across it. No second source gives those waypoints (NASR, CIFP and the AIP do not; the Chart Supplement has VIPRI only, years old). NAV CANADA's coded data, or the localizer antenna's surveyed position for LOC 26, would place them. The panel's visual approaches fly its runways meanwhile ([Guidance](README.md#approaches)).
- **GPS only.** An ILS is flown on its course and glidepath as GPS draws them, not on the localizer and glideslope.
