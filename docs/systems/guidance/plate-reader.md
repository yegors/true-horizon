# The plate reader

How `tools/plates/` turns approach plates into the data the panel shows and flies, and how far that reading can be trusted. Building the approach pack is in [Approaches](approach-data.md); flying it is in [Guidance](README.md#approaches).

The US side flies coded legs from the FAA's CIFP and only briefs from the plates. NAV CANADA publishes no coded procedures, so a Canadian approach's legs are read off its CAP plate. That reading is held to one rule: a fix goes into the legs only when two independent readings of the plate agree, and anything in doubt is withheld and named, never guessed.

## The pipeline

| Script | Reads | Writes, under `.build/assets/plates/` |
| --- | --- | --- |
| `plates.py` | The FAA d-TPP; the eCAP PDFs you downloaded | `faa/<cycle>/`, `nav-canada/<cycle>/`: charts and manifests |
| `cifp.py` | The FAA's CIFP zip | `cifp/<cycle>/cifp.json`: coded legs, runways, navaids, MSAs, each approach matched to its plate by the d-TPP metafile |
| `approaches.py` | The plates' text layer; OCR of CAP plates (`capocr.py`, `ocr.ps1`, `spell.ps1`) | `approaches/<source>/<cycle>/approaches.json` |
| `aerodrome.py` | CAP aerodrome charts | `aerodromes/nav-canada/<edition>/aerodromes.json`: measured runway ends |
| `osm.py` | One Overpass extract of Ontario's runways | `.build/assets/osm/<date>/ontario-runways.json` |
| `procedure.py` | The above, with `glyphs.py`, `planview.py`, `profile.py` and `network.py` | `procedures/nav-canada/<edition>/<ICAO>/<chart id>.json` and `procedures.json` |
| `faacheck.py` | FAA plates and CIFP | `faacheck-<cycle>.json`: the reader scored against CIFP |
| `pack.py` | All of it, with NASR and OurAirports | `card/approach/approaches.bin`, `not-flown.json`, `crosscheck.json` |

Downloads are treated as data and never run. The scripts stay in `tools/plates/` and run from the project root, never from a download folder.

## Reading the plates

For each approach plate, `approaches.py extract` reads:

- **The briefing strip.** Final course, localizer or WAAS channel, landing distance, touchdown zone and aerodrome elevations, glidepath angle and threshold crossing height, minimum safe altitude.
- **Frequencies.** ATIS, approach, tower, ground and unicom, with CTAF and part-time marks.
- **Minimums.** Every line (S-ILS, LPV DA, LNAV MDA, circling), each with its altitude, visibility or RVR and height above touchdown for categories A to D.
- **The missed approach,** in the plate's own words, and the **notes.**
- **Equipment.** What the approach needs: ILS, DME, ADF, radar, RNP AR, authorization.
- **The plan view and profile's printed text.** Runway lights (HIRL, MIRL, REIL, TDZL/RCLS, and whether they are pilot controlled), the notes printed beside the drawing (*Procedure NA for arrivals on ...*, *VGSI and ILS glidepath not coincident*, *Visual segment: obstacles*, a final course offset, speed limits), the FAF-to-MAP distance of the timing table, and the amendment.

**FAA plates** carry their text as text, so each piece is found by where it sits on the page. A missed-approach heading set on two lines, run into its first word ("APPROACH:Climb") or misspelt on the chart ("APROACH", "APPPROACH") is still found. Approach-lighting symbols and margin icons that sit inside the notes are taken out of them. Military charts in the Department of Defense layout and high-altitude (HI-) procedures are not read for minimums; where CIFP codes them, the missed approach is written out from the coded legs.

**CAP plates** carry the header and the minimums as text but draw the notes, profile and missed approach as outlines. Those parts are rendered and read with the OCR engine built into Windows. One read is not trusted:

1. **Three renderings** (300, 450 and 600 dpi) are read and merged word by word. The reading of a line with the most words that check out is the anchor; the others vote on each word.
2. **Doubtful lines** are rendered again at 900 dpi on their own and merged in.
3. **Each line of prose with a figure in it**, and each line that starts or ends oddly, is cropped with white space around it and read alone. The isolated read replaces the merged one when it is one clean line.
4. **A navaid whose ident went missing** (OCR drops idents set in quotes) has the area to its left cropped, the quote marks rubbed out, and read again. The ident is accepted only if the plate prints it elsewhere.
5. **Words OCR often confuses** (I/l/1, O/0, rn/m, "IJ"/"U") are repaired, but only to a word the plate itself prints or a word in the checker's vocabulary.

Then every OCR'd text is checked:

- each word against the Windows spell checker plus the plate's own idents and fixes;
- capitals must be idents the plate prints, and a VOR or NDB must have its ident;
- an ident one letter off one the aerodrome's other plates print at least twice as often (KDOT where the rest say IKDOT, IYZ for YYZ) is taken as a misread;
- altitudes, courses, headings and angles must have their form, and a figure may not stand bare beside another or end a note without its unit;
- a missed approach must have an instruction and may not end mid-sentence.

**Any text with a doubt left is withheld from the panel**, and a missed approach in doubt is withheld whole: half a procedure reads like a whole one. The brief then says the missed approach was not read with certainty and to brief it from the chart. `approaches.py audit` lists every withheld text and why. Rendered pages and crops are cached under `approaches/ocr/`.

**The eCAP index.** `plates.py nav-canada` reads every page's text with `pypdf`. Every chart page carries NAV CANADA's identifier near its top (`CYYZ-IAP-12`, `CYTZ-SID-7A`, `CYTZ-AD`), which gives the aerodrome and the kind of chart. The title is the line that ends in the aerodrome's ident, less the reference point and variation approach titles print. The letter after a number is not a continuation: `CKB6-IAP-3A` and `3B` are different runways. A page is a continuation only when the page before it has the same aerodrome, kind and procedure. A file without identifiers falls back to the Canadian ident the page names most often, checked against OurAirports, and the first line in capitals that reads as a chart title.

## Canadian procedures: read off the drawings

`procedure.py` writes one record per approach. `pack.py` packs Canadian legs from these records only; CIFP stays the source of every US leg.

**What reads what.** The plan view and profile are drawn with outlined characters, so they are read as geometry:

- `glyphs.py` reads the outlined labels by matching each character's shape against Arial and Arial Narrow at the size it is drawn, along any angle. A figure is kept only when every digit and point in it is matched without doubt. Level lines are kept level when a group of words splits into flat bands, so a name stacked over a wider line ("DUPUB" over "3.5 DME (YTS)") reads as two lines.
- `planview.py` reads the plan view: its scale from the printed NM figures, the drawn tracks (dashed for the missed approach), the fix symbols and their names, each leg's printed track, distance and altitude, and the runways, which tie the drawing to the ground.
- `profile.py` reads the profile: the fix columns in flying order with their roles (IAF, IF, FAF, SDF, MAP, from the IAWP, FAWP and similar labels and the Maltese cross), each column's DME label, the distances between columns and to the threshold, each segment's minimum altitude from its grey block (underline for at or above, overline for at or below), the glidepath angle, TCH, ELEV and TDZE, the glidepath intercept altitude, and RF labels. On CAT II/III pages the profile is found above the minima table.
- The heading, navaid box, minimums and frequencies are real text. The missed approach and the notes are read by OCR, with the checks above.

**Pairing labels with symbols.** A label goes with the nearest symbol within 20 points of the symbol's edge. A boxed speed limit under an RNAV waypoint's name counts as part of its label, since the leader runs from the box. A leader may end up to 4 points short of its label's box. A fix star drawn under an obstacle or a navaid shows only its ring, and rings of a fix's size count as symbols. A label crossed by hatching or a track reads with doubt; it is taken when the same name is printed in the profile or as text on the page and every character still matches well. A track drawn straight through a fix is two legs, each with its own figures. A plan-view label's DME distance ("KERPU 4.2 DME (YTP)") is a reading for the profile's fix of that name, even when its symbol is not found.

**Placing the fixes.** `network.py` places them from the printed figures: leg tracks and distances, the profile's distances, the final course to the threshold, and DME distances from stations surveyed in OurAirports, corrected for the fix's height above the station. A least-squares fit in a flat frame about the aerodrome reference point gives each fix's position and how well the figures alone place it. The drawing is used only to start the fit and as a check. Three rules guard against every reading agreeing on one wrong premise:

- The final course counts as a course *to the threshold* only when it is the runway's own bearing within 1°. A straight-in course further off is a radial that crosses the extended centreline short of the runway or passes beside it. The one exception is an offset RNAV final whose last fix has its distance printed straight to the threshold, with no missed approach point of its own between: there the missed approach waypoint is the threshold.
- A fix named with a navaid's ident is that navaid, at its surveyed position, and the printed figures are checked against it.
- A DME distance counts only from where the DME stands. An ILS DME is not measured from the localizer antenna.

Without these three rules, the FAA cross-check below accepted fixes 0.2 to 15.6 NM off.

### When a fix is accepted

A fix goes into the legs only when all of these hold:

1. The printed figures alone place it within 0.15 NM (one standard deviation).
2. It is placed twice over. Take away any one printed figure, anywhere in the procedure, and the rest still place it within 0.15 NM. Or else the drawing, read at its own scale, puts it within 0.5 NM.
3. Every figure about it agrees with the answer within 0.1 NM or 1.5°.
4. The drawing is within 1.5 NM. This checks that the right name went with the right symbol.

The final course is printed twice: as text in the heading, and as a track label along the final. It counts as two figures only when both are read and agree. A fix placed on one plate is a reading for the airport's other plates that show it.

A fix whose distance or track ties it to a fix withheld for a figure that misses or a drawing that is far off is withheld too, and so on down the chain. Without that, one misread figure can move a fix several miles and carry the fixes placed from it with it, each with its own figures agreeing.

**The drawing as the second reading.** The plan view is vector, north up and to scale, so `planview.py` reads every fix symbol's position at the drawing's own scale, and the network lays the whole drawing on its answer. Against fixes the printed figures place by themselves, the drawing agrees to about 0.1 NM, so it is taken as the second reading within 0.5 NM. Most accepted Canadian fixes rest on it; the rest on spare printed figures.

### When an approach is withheld

An approach is flown only when every fix of its final, from the final approach fix down to the missed approach point, is accepted. The final segment is the profile's: the final course, and each fix's printed distance to the threshold or its DME, laid from the surveyed threshold.

- **Fixes before the final.** A fix before the final approach fix that the figures cannot place does not withhold the approach. The final is flown from the fix after the last one not placed, and that fix is offered as the join. The fixes ahead of it are packed by name with their printed altitudes and no position.
- **Transitions.** A transition is packed only when all its fixes are accepted.
- **The missed approach** is packed step by step, up to the first step that cannot be flown: a fix that is not placed, a radial not coded, or a hold not read. A first step printed as a track and an altitude to a fix that is not placed ("Climb to 2400 track 167° to PETGI") is packed as that track to that altitude (CA), magnetic turned to true with the plate's VAR. A heading ("hdg 167°") is packed as a heading to an altitude (VA), which the panel flies as that course over the ground. A first step that turns is not packed this way. With no step packed, the panel goes missed at the missed approach point and holds the final's course.
- **CAT II/III plates.** A CAT II/III plate whose profile prints the same fixes at the same distances as the airport's CAT I ILS to that runway, on the same final course, takes the CAT I plate's placed fixes and threshold (`shared_from`).

Anything withheld is listed in the record with its reason. The pack carries the reasons in words, and the panel shows them in place of the legs.

### The threshold, checked against the plate

Every Canadian fix hangs on the runway threshold, so the threshold is checked like a fix. Where the plate measures something from it, `procedure.py` solves a second time with the threshold unknown, held only loosely (5 NM) where the survey puts it. Something else must still tie the figures to the ground: a DME station, a navaid, or a fix another plate places. The plate then places the threshold along each direction its figures fix within 0.15 NM, and along each such direction the surveyed threshold must be within 0.15 NM of the plate's. The record's `threshold.check` gives the outcome:

- `agrees` (both directions) or `agrees along one line`;
- `disagrees`: the approach is withheld, saying how far apart they are;
- `not placed by the plate's figures`: the plate measures from the threshold, but nothing else ties it down;
- `not used`: no printed figure is measured from it.

A threshold the plate cannot place is not withheld: the plate gives no reason to doubt it.

### Runway ends from the aerodrome chart

Each CAP aerodrome has an aerodrome chart in the same volume, drawn to scale in vector with a latitude and longitude grid. `aerodrome.py` measures the runways off it:

- **The grid.** Each grid label ("43 37.5", "79 23") is paired with the line it names and fitted as an affine map from the page to latitude and longitude; a few grids are turned a fraction of a degree. The chart counts as drawn to scale when its east and north scales agree within 0.5 % on the WGS 84 ellipsoid and its axes are square within 0.3°.
- **The runways.** Paved runways are solid black shapes, gravel and turf ones stippled with dots. Pieces cut by a taxiway are joined. Each end is the middle of a short side. The designators come from the drawn bearing less the plate's variation, matched to the idents the aerodrome is known by.
- **The check.** The drawn length must match what the chart prints within 60 ft, or 2.5 points of the chart where its scale is coarser: the declared distances (the longest TORA less any displacement), or else the "LLLL x WW" label beside the runway. The charts draw a runway solid from threshold to threshold with its displaced parts hollow, so a drawn end is a threshold.

Only a runway that passes, on a chart drawn to scale, with known idents, is used. Its threshold replaces OurAirports' in `procedure.py` and its physical ends replace OurAirports' in the pack, with OurAirports kept as the second reading. A chart that draws a displaced or closed part solid fails the length check, and OurAirports stays the source there.

### Runway ends from OpenStreetMap

Where neither the aerodrome chart nor OurAirports gives a runway end, `osm.py` offers OpenStreetMap's. A mapped way's end is the end of the pavement, so it is held to the same rules as the chart:

- **Its ident.** The end's number is its bearing less the plate's VAR. It must be within one of the way's `ref` and of the plate's designator. A ref that disagrees with its own geometry is not used.
- **Its length.** The way must measure the chart's printed length, the longest TORA, within the chart check's 60 ft. Many northern gravel strips are mapped hundreds of feet longer than printed, and fail.
- **Its displacement.** The chart's declared distances give the displacement, TORA less LDA, laid along the runway from the pavement end. An OSM threshold node inside the end where the chart gives no displacement withholds it.
- **The plate.** It then goes through the plate's threshold check like any other end.

Elsewhere OpenStreetMap is a further reading, recorded but not used. The record's `threshold.osm` (when it is the source) and `threshold.osm_reading` (otherwise) name the way, the extract's date and the gap.

### VOR and NDB finals

A VOR or NDB final is flown on a radial or bearing of its station, so every fix on it lies on the line through the station's surveyed position along the final course. `procedure.py` adds that line as a reading for each fix of the final. It decides whether the fix is before the station or past it from the plate: the station among the final's own fixes, the DME counting down or up, or the station on the aerodrome ahead of the final. A VOR's radials are laid out on the station's own declination where OurAirports has it, an NDB's bearings on the plate's VAR. The record's `final_station` names the station and the true course used.

### The descent angle

Go down the printed angle from the threshold crossing height (50 ft where none is printed): the path should cross the final approach fix at its printed altitude. Where it misses by more than 150 ft, the angle was read from the plate's text rather than from a glidepath drawn in the profile, and it is withheld (`glidepath.unused_angle`, with `faf_check`); the final is flown to its MDA.

On a CAP plate the glidepath angle is printed along the profile's slope, where the page's reading often misses it. Those profiles are turned through a range of slopes and read again, and an angle is taken only when two readings agree and none disagrees. An ILS whose angle is still not read is flown on its course to the LOC minimums, and the panel says so. A CAP RNP AR plate prints its final approach fix's altitude only on the plan view, which is not read; the panel descends to where the printed path crosses that fix.

### No published coordinates for Canadian approach fixes

NAV CANADA prints no coordinates for its approach waypoints outside the plates, so every Canadian fix is placed from the plate's own figures. Sources checked:

- AIP Canada ENR 4.4 and ENR 4.1: these refer to the Canada Flight Supplement for coordinates.
- The Designated Airspace Handbook: low-level airway and RNAV route fixes only.
- FAA NASR and CIFP: none of the CAP names; CIFP's Canadian waypoints are all en route.
- The Canada Flight Supplement's list of intersection and reporting point co-ordinates (the public 2021 edition, volume 4): almost none of the CAP's approach fix names, and one of those few names a different point.

Aerodromes without a surveyed threshold could be placed from the reference point each plate prints, but at one-runway aerodromes that point can sit hundreds of feet from the runway, so it is not used.

## Cross-checks in the pack

The plates are the first source for everything they print. Two others fill what a plate does not and check what it does:

- **The FAA's airport data (NASR):** each runway end's VGSI and its angle and crossing height, width, surface, landing distance, touchdown zone elevation, approach and runway lights, and every frequency an airport has, with its use.
- **OurAirports,** for Canada and anything NASR lacks: runway width, surface and lights, airport names and frequencies, and the AWOS or ASOS frequency.

`pack.py` compares each plate figure with what CIFP and NASR say: final course (within 1.5°), touchdown zone elevation (2 ft), landing distance (10 ft), FAF to MAP (0.15 NM), approach lights, edge lights and the localizer ident. Disagreements are listed in `crosscheck.json`. The plate's figure is kept, except for the localizer ident, where CIFP's is used: a plate's strip can be misread, "LOC/DME" read as the ident "DME". A plate that charts two procedures ("ILS Z OR LOC Z RWY 16R") names each CIFP procedure by its own half. Approaches are linked to their plates again each time the pack is built, so a CIFP decoded before a plate sync loses nothing.

## How far the reading can be trusted

CAP plates cannot show how accurate the reader is: there is nothing to compare them with. FAA plates print the same kinds of figures, and the FAA codes every approach in CIFP. `faacheck.py` reads each FAA plate's profile, places its fixes with `network.py` and the same acceptance rule, and compares the result with CIFP's coded fixes. The FAA text is real text, so this tests the figures, the geometry and the acceptance rule, not the glyph matching or the plan view reader. The CAP readers are checked instead by keeping a figure only when every character in it is matched without doubt.

Measured on FAA cycle 2612 and CAP 4 (Ontario) edition 2611:

| Check | Result |
| --- | --- |
| FAA distances between fixes, against CIFP | 97.5% of 14,835 within 0.1 NM; median miss 0.019 NM |
| FAA distances to the threshold | 96% of 2,191 within 0.1 NM |
| FAA fix altitudes | 95.6% of 18,489 agree; most others are a missed approach point coded at its crossing height |
| FAA glidepath angles | 5,792 of 5,792 agree |
| FAA fixes accepted from the profile alone | 94, all within 0.09 NM of CIFP (median 0.035 NM); 19,943 withheld for want of a second reading |
| FAA fixes placed by one reading only | Median miss 0.043 NM, but 0.57 NM at the 95th percentile: why a second reading is required |
| FAA final approach fixes placed as a CAP final is | 2,204 kept; median miss 0.038 NM, 95th percentile 0.084 NM; the tail is curved RNP AR finals, which the drawing's second reading stops on a CAP plate |
| CAP 4 drawing against the figures | 712 fixes: median 0.025 NM, 90% within 0.062 NM |
| CAP 4 approaches | 330 at 104 aerodromes; 264 flyable; every flyable one flown in the desktop checks held the final within 0.3 NM and the path within 150 ft |
| CAP 4 aerodrome charts | 94 of 127 runways measured; checked lengths miss the printed ones by 3 ft at the median, 35 ft at most |
| CAP 4 missed approaches | 319 shown, 11 withheld by the OCR checks |

The commonest reasons a CAP 4 approach is not flown: a fix of the final that the printed figures do not fix, most at aerodromes with no surveyed threshold or on offset finals; a profile label not read; and on-aerodrome VOR and NDB approaches with no final approach fix.

## Limits

- **OCR is checked, not proven.** A misread that forms a real word or a well-formed figure (a 6 read as an 8) would pass. The minimums and frequencies, which carry the figures that matter most, are read from the plate's text, not by OCR.
- **Altitudes on a Canadian final are read once,** from the profile's segment blocks, with each digit matched without doubt; nothing else on the plate states them. A final with any altitude in doubt is withheld whole.
- **Holds are not read** from the plan view, so a Canadian missed approach ends where its hold begins.
- **Every Canadian fix hangs on the runway threshold,** and the plate's own figures place only a few of them. The rest rest on the aerodrome chart, OurAirports or OpenStreetMap.
- **One volume has been read.** Each other CAP volume needs its own run of `procedure.py`, and a look through what it withheld, before it is trusted.

## Files

```
.build/assets/plates/
  sync.log                        what sync-plates.ps1 printed, appended each run
  faa/
    index.json                    the cycles here: dates, chart and file counts, bytes, complete or not
    <cycle>/
      manifest.json               the charts selected so far
      d-tpp_Metafile.xml          the FAA's metafile the manifest was made from
      source.json                 URLs, ETags and the zip directories, for cheap re-runs
      charts/<FILE>.PDF           the charts, under the FAA's own file names
    .staging/                     whole zips while they download and unpack; removed after
  nav-canada/
    index.json                    the editions here
    <cycle>/                      the edition, named by its AIRAC cycle: 2611 is the edition of 29 October 2026
      manifest.json               the charts found in your PDFs, one entry per page
      unindexed.json              pages where no aerodrome or chart title was found, for checking by eye
      charts/<name>.pdf           your eCAP PDFs, byte for byte, under their own names made safe
  cifp/<cycle>/cifp.json
  approaches/<source>/<cycle>/approaches.json, approaches/ocr/
  aerodromes/nav-canada/<edition>/aerodromes.json
  procedures/nav-canada/<edition>/<ICAO>/<chart id>.json, procedures.json
  card/approach/approaches.bin, not-flown.json, crosscheck.json
```

Pages shared by many airports (a volume's takeoff minimums, alternate minimums and hot spots) are stored once and listed under every airport that uses them.

### The manifest

`manifest.json` has one entry for each selected chart of each airport whose file is present. A later, narrower run keeps the entries of earlier runs of the same cycle. Its format tag is `gnc-plates 1`.

```json
{
  "format": "gnc-plates 1", "source": "faa", "product": "d-TPP", "cycle": "2612",
  "effective": "2026-11-26T09:01:00Z", "expires": "2026-12-24T09:01:00Z",
  "complete": false, "charts_in_cycle": 24013, "files_in_cycle": 16407,
  "charts": 105, "files": 86, "bytes": 24173168,
  "plates": [
    {"icao": "KSEA", "faa": "SEA", "airport": "SEATTLE-TACOMA INTL", "city": "SEATTLE", "state": "WA",
     "military": false, "chart_type": "approach", "chart_code": "IAP",
     "chart_name": "ILS OR LOC RWY 16C", "procedure": "ILS OR LOC RWY 16C", "continuation": 0,
     "runways": ["16C"], "amendment": "17", "amendment_date": "02/28/2019", "procuid": "2728",
     "faanfd18": null, "chartseq": "50750", "changed": null,
     "file": "charts/00582IL16C.PDF", "size": 478283, "sha256": "8f5ec8a5…"}
  ]
}
```

| Field | Meaning |
| --- | --- |
| `icao`, `faa` | ICAO ident and FAA location identifier. `icao` is null for airports without an ICAO ident. |
| `chart_type` | `approach`, `airport_diagram`, `departure`, `obstacle_departure`, `departure_notes`, `arrival`, `minimums`, `hot_spot`, `lahso` or `other`. `chart_code` is the FAA's own code (IAP, APD, DP, ODP, DAU, STR, MIN, HOT, LAH). |
| `procedure`, `continuation` | The chart name without ", CONT.n", and n. A procedure that runs over several pages has one entry per page. |
| `runways` | Runways named by an approach or LAHSO chart, two-digit as in ARINC 424: "RWY 9L/R" becomes `["09L", "09R"]`. Empty for circling approaches such as "VOR-A". |
| `faanfd18` | The NASR computer code of a departure or arrival, e.g. `PAINE6.PAINE`. |
| `changed` | The FAA's mark for a chart added (A) or changed (C) this cycle. |
| `file`, `size`, `sha256` | Relative to the cycle folder. |
| `complete` | Whether every chart of the cycle is here, not just the selected ones. |

A NAV CANADA manifest has the same layout, with these differences:

- **One entry per page,** with `page` counted from 1.
- **Idents.** `icao` is the Canadian ident (CYTZ, or CNC3 for aerodromes without an ICAO ident) and `faa` is null. `airport` and `state` (the province) come from OurAirports. `city` and `military` are null.
- **Chart types.** Besides `approach`, `airport_diagram`, `departure` and `arrival`, the CAP has `ground_movement`, `parking`, `noise_abatement` and `visual_approach` charts, coded GM, PARK, NOISE and VIS. NAV CANADA's own `APD` page code means an apron and parking chart, so it becomes `parking`; its aerodrome chart (`AD`) is the `airport_diagram`.
- **Runways.** Titles in French say PISTE rather than RWY; `runways` reads both. Titles keep NAV CANADA's own wording.
- **Extra fields.** `chart_id` is NAV CANADA's page identifier (`CYYZ-SID-1A`, `CYTZ-AD`). `computer_code` is the code in brackets after a SID or STAR (`ANCOL5.`, `BOXUM.BOXUM7`). `volume` is the eCAP volume, 1 to 7, when the file name or the pages say. `amendment`, `procuid`, `faanfd18` and `changed` are left out.
- **At the top.** `credit` is "© NAV CANADA". `complete` is null, because the importer cannot know whether you downloaded every volume. `unindexed_pages` counts the pages listed in `unindexed.json`.

### The procedure record

Each record carries `"schema": "gnc-procedure/1"`.

| Field | What it holds |
| --- | --- |
| `airport`, `name`, `type`, `runway`, `kind` | The aerodrome, the approach as printed, its type (ILS, LOC, RNAV (GNSS), RNAV (RNP), VOR, NDB...), runway and kind |
| `source` | Publisher, document, edition, file, page, chart id and amendment |
| `reference_point`, `variation` | The aerodrome reference point and VAR, from the plate's text |
| `threshold` | The runway end used: position, displacement and source (`NAV CANADA aerodrome chart (CAP page N)`, `OurAirports runway end` or `OpenStreetMap runway way N (© OpenStreetMap contributors, extract <date>)`). For a chart end, OurAirports' distance from it as `second_reading`. For an OSM end, `osm` gives its way's length against the printed length; for any other end, `osm_reading` gives OSM's distance from it and whether its way passes. Also its true bearing, the final course's miss from it, whether the final is aligned with it, and `check` (above) with the distances along and across the runway, each direction's miss and sigma, and the figures used |
| `fixes` | Each fix by name: its roles, symbol, DME label and station, distance to the threshold, altitude with its limit and source. If accepted, its position, `sigma_nm` and `sigma_without_any_one_nm`, each printed figure with its source and miss, the drawing's miss, and what the second reading was. If not, `withheld` gives the reason |
| `final_station` | For a VOR or NDB final: the station, its type, and the true course of the radial or bearing the final's fixes are tied to |
| `plan_legs` | Each leg as drawn: from, to, printed track, distance and altitude, dashed or not, length as drawn |
| `final` | The final's fixes in flying order, each with its roles, distance to the threshold, segment altitude and glidepath altitude |
| `glidepath`, `elevations` | Angle, TCH and where they were read; aerodrome elevation and TDZE |
| `transitions` | Each IAF's way to the final, as fix names |
| `missed` | The missed approach in the plate's words, its steps (`VA`, `VM`, `VI`, `CF`, `DF`, `CA`, `HM`) with course, turn, altitude and fix, notes (speed limits, climb gradient, expect vectors), and any clause not understood |
| `minimums`, `frequencies`, `notes`, `equipment`, `categories`, `final_course`, `nav_frequency`, `nav_ident`, `landing_distance`, `minimum_altitude_fix`, `safe_altitude_100nm` | As `approaches.py` read them |
| `problems` | What the readers noticed and did not use: a printed track that disagrees with the drawing, a DME station not in the list |
| `withheld`, `flyable`, `flown_from` | What is withheld and why; whether the final can be flown, and the fix it is flown from |
| `shared_from` | On a CAT II/III plate: the CAT I ILS whose placed fixes, roles and threshold it takes; each shared fix names it too |

The pack's format is in [ApproachPack.h](../../../firmware/panel/ApproachPack.h); it and `pack.py` change together.
