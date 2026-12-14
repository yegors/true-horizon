"""Build firmware/panel/NavData.h: the panel's airports, navaids and fixes.

Inputs (not in the repository, download them first):
  .build/assets/ourairports/airports.csv, runways.csv, navaids.csv, airport-frequencies.csv
      OurAirports, public domain: https://davidmegginson.github.io/ourairports-data/<name>.csv
  .build/assets/faa/FIX_BASE.csv
      FAA NASR 28-day subscription, unpacked from the "FIX" CSV zip of the current cycle:
      https://nfdc.faa.gov/webContent/28DaySub/extra/<DD_Mon_YYYY>_FIX_CSV.zip

Then, from the project root:
    python -I tools/navdata.py                                   the firmware's own set, North America
    python -I tools/navdata.py --card CARD [--region europe]     a set for the card: CARD/navdata/navdata.bin

The CSVs are only ever parsed with the csv module. The output depends on nothing but the input files (and the
modification date of airports.csv, which is recorded as airportsDate), so a second run writes the same bytes.

Coverage: the aerodromes of the region that have a usable code, the navaids of the countries those aerodromes are
in, and, where the region has any of the United States, the FAA's fixes other than computer navigation fixes and
radar fixes. No other country's fixes are public, so a set for Europe has none. Regions: na (North America and the
United States, the firmware's), europe (OurAirports' continent EU) and world; --box S,W,N,E keeps only the
aerodromes inside the boxes, for the small set the desktop checks use.

The card's set: navdata/navdata.bin is the firmware's tables as they lie in memory, after a 96-byte header, so the
panel uses them where they are read. All integers little-endian.
    char magic[8] "GNCNAVD\0"; u32 version 1; u32 airports, navaids, fixes; u32 bytes of the airport names, of the
    navaid names; char airportsDate[12], fixesCycle[12] ("" without fixes), region[24] (NUL-padded);
    u32 bytes after the header; u32 0, 0; u32 the CRC-32 (zlib's) of the header's first 92 bytes and all after it
  then, each section padded with zeros to 4 bytes: the airport names (NUL-separated, a NUL after the last), the
  airports (28 bytes each), the ident index (u16 each), the navaid names, the navaids (20 bytes each), the fixes
  (11 bytes each); layouts as in firmware/panel/NavData.h. navdata/info.txt beside it is for people.
The panel installs the set from the card into its own flash on the ground and uses it from then on; see
docs/systems/navigation/README.md.
"""
import argparse
import zlib
import csv
import math
import re
import struct
import unicodedata
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path

parser = argparse.ArgumentParser(description="The panel's airports, navaids and fixes")
parser.add_argument("--card", type=Path, help="write CARD/navdata/navdata.bin and info.txt instead of NavData.h")
parser.add_argument("--region", default="na", choices=("na", "europe", "world"))
parser.add_argument("--box", action="append", default=[], help="S,W,N,E: only the aerodromes inside (repeatable)")
args = parser.parse_args()
if args.region != "na" and not args.card:
    parser.error("the firmware's own set is North America's: --region goes with --card")
if args.box and not args.card:
    parser.error("--box goes with --card")
REGION_NAMES = {"na": "North America", "europe": "Europe", "world": "World"}
regionName = REGION_NAMES[args.region] + (" (part)" if args.box else "")
boxes = [tuple(float(v) for v in b.split(",")) for b in args.box]
assert all(len(b) == 4 and b[0] < b[2] and b[1] < b[3] for b in boxes), args.box


def inRegion(r):
    if args.region == "na":
        return r["continent"] == "NA" or r["iso_country"] == "US"
    if args.region == "europe":
        return r["continent"] == "EU"
    return True


def inBoxes(latitude, longitude):
    return not boxes or any(s <= latitude <= n and w <= longitude <= e for s, w, n, e in boxes)


root = Path(__file__).resolve().parent.parent
ourairports = root / ".build" / "assets" / "ourairports"
fixSource = root / ".build" / "assets" / "faa" / "FIX_BASE.csv"
out = root / "firmware" / "panel" / "NavData.h"

KINDS = {"small_airport": 0, "medium_airport": 1, "large_airport": 2, "seaplane_base": 3}
RANK = {"seaplane_base": 0, "small_airport": 1, "medium_airport": 2, "large_airport": 3}  # Which duplicate to keep.
NAVAIDS = {"NDB": 0, "NDB-DME": 0, "VOR": 1, "VOR-DME": 2, "VORTAC": 3, "DME": 4, "TACAN": 5}
SKIPPED_FIX_USES = {"CN", "RADAR"}

# Frequency types by the words in OurAirports' free-text type column, most wanted first.
COMM = (("TWR", {"TWR", "TOWER"}), ("CTAF", {"CTAF"}), ("MF", {"MF"}), ("ATF", {"ATF"}), ("UNIC", {"UNIC", "UNICOM"}),
        ("AFIS", {"AFIS"}), ("RDO", {"RDO", "RADIO"}), ("FSS", {"FSS"}))
WEATHER = (("ATIS", {"ATIS"}), ("AWOS", {"AWOS"}), ("ASOS", {"ASOS"}))

# Runway surfaces by the first word that names a material. Words that only grade it (G, F, P, TRTD...) are passed over.
HARD = {"ASP", "ASPH", "ASPHALT", "ASHPHALT", "CON", "CONC", "CONCRETE", "BIT", "BITUMEN", "BITUMINOUS", "PAVED",
        "PAVEMENT", "TARMAC", "MAC", "MACADAM", "PEM", "PER", "COP", "BRI", "BRICK", "CHIPSEAL", "SEALED", "HARD"}
WATER = {"WATER", "WAT"}
SOFT = {"TURF", "TORF", "TUEF", "GRASS", "GRAS", "GRS", "SOD", "GRE", "EARTH", "SOIL", "DIRT", "GROUND", "UNPAVED",
        "GRAVEL", "GRVL", "GRAV", "GVL", "GRV", "ROCK", "STONE", "AGGREGATE", "CINDERS", "SLAG", "SHELLS", "CALICHE",
        "SAND", "SAN", "CLAY", "CLA", "LAT", "LATERITE", "CORAL", "COR", "SALT", "LAKEBED", "SNOW", "SNO", "ICE",
        "TRTD", "TREATED", "COM", "PSP", "MATS", "WOOD"}
SUFFIX = {"": 0, "L": 1, "R": 2, "C": 3}


def table(path, encoding="utf-8-sig"):
    with path.open(encoding=encoding, newline="") as f:
        yield from csv.DictReader(f)


# Typographic dashes and quotes, which folding to ASCII would drop ("Seattle\u2013Tacoma" read "SeattleTacoma"),
# and the words a name shortened at a word must not end on ("Seaplane Scenics at").
DASHES = dict.fromkeys(map(ord, "\u2010\u2011\u2012\u2013\u2014\u2015\u2212\ufe58\ufe63\uff0d"), "-")
QUOTES = dict.fromkeys(map(ord, "\u2018\u2019\u201a\u201b\u2032"), "'")
DANGLING = {"at", "of", "the", "and", "on", "in", "by", "for", "to", "near", "de", "del", "la", "le", "du", "des", "&", "-", "/"}


def plain(text, limit):
    """Printable ASCII without characters that are awkward in a C string, shortened at a word."""
    text = unicodedata.normalize("NFKD", text.translate(DASHES).translate(QUOTES)).encode("ascii", "ignore").decode()
    text = "".join(c if " " <= c <= "~" else " " for c in text)
    text = text.replace('"', "").replace("\\", "").replace("?", "")
    for word in (" International Airport", " Regional Airport", " Municipal Airport", " Airport", " Aerodrome"):
        if text.endswith(word):
            text = text[: -len(word)] + {" International Airport": " Intl", " Regional Airport": " Regl",
                                         " Municipal Airport": " Muni"}.get(word, "")
    text = " ".join(text.replace("Seaplane Base", "SPB").split())
    if len(text) > limit:  # Cut at a word, not through one, nor after one that leads on to what was cut.
        cut = text[: limit + 1].rsplit(" ", 1)[0] if " " in text[: limit + 1] else text[:limit]
        words = cut.rstrip(" /-,(").split(" ")
        while len(words) > 1 and words[-1].lower().rstrip(",") in DANGLING:
            words.pop()
        text = " ".join(words).rstrip(" /-,(")
    return text.strip()


def code(text):
    text = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode().upper()
    return re.sub("[^A-Z0-9]", "", text)


def words(text):
    return re.findall("[A-Z]+", text.upper())


def number(text):
    try:
        value = float(text)
    except ValueError:
        return None
    return value if math.isfinite(value) else None


def position(latitude, longitude):
    latitude, longitude = number(latitude), number(longitude)
    if latitude is None or longitude is None or not (-90 <= latitude <= 90 and -180 <= longitude <= 180):
        return None
    return latitude, longitude


def degrees(value):
    text = f"{value:.5f}"
    return "0.00000f" if text == "-0.00000" else text + "f"


def single(value):
    """The float the compiler will make of an emitted coordinate, so that sorting here matches sorting there."""
    return struct.unpack("<f", struct.pack("<f", float(degrees(value)[:-1])))[0]


def fileDate(path):
    return datetime.fromtimestamp(path.stat().st_mtime, timezone.utc).strftime("%Y-%m-%d")


def surfaceOf(text):
    for word in words(text):
        if word in HARD:
            return 1
        if word in SOFT:
            return 2
        if word in WATER:
            return 3
    return 0


class Pool:
    """NUL-separated names; identical names share one copy."""

    def __init__(self, names):
        self.names = sorted(set(names))
        self.offset, self.size = {}, 0
        for name in self.names:
            assert name and all(" " <= c <= "~" and c not in '"\\?' for c in name), name
            self.offset[name] = self.size
            self.size += len(name) + 1
        self.size += 1  # The terminator the compiler adds after the last literal.

    def lines(self):
        # One literal per name, closed straight after its \0 so the escape can never run into the next character.
        return packed([f'"{name}\\0"' for name in self.names], " ")


def packed(items, separator, width=190):
    lines, line = [], ""
    for item in items:
        if line and len(line) + len(separator) + len(item) > width - 2:
            lines.append("  " + line)
            line = ""
        line += (separator if line else "") + item
    if line:
        lines.append("  " + line)
    return [line.rstrip() for line in lines]


report = []


def say(text=""):
    report.append(text)


def tally(title, counter):
    say(title)
    for key, count in sorted(counter.items(), key=lambda item: (-item[1], item[0])):
        say(f"  {count:7d}  {key}")


# --- Airports -------------------------------------------------------------------------------------------------------
airportRows = list(table(ourairports / "airports.csv"))
knownIds = {r["id"] for r in airportRows}
idOfIdent = {r["ident"]: r["id"] for r in airportRows}
skipped, excluded, chosen = Counter(), Counter(), {}
for order, r in enumerate(airportRows):
    if not inRegion(r):
        continue
    if r["type"] not in KINDS:
        excluded[r["type"]] += 1
        continue
    raw = next((c.strip() for c in (r["icao_code"], r["gps_code"], r["local_code"]) if c.strip()), "")
    if not raw:
        if r["type"] not in ("medium_airport", "large_airport"):
            skipped["no ICAO, GPS or local code (small airport or seaplane base)"] += 1
            continue
        raw = r["ident"].strip()
    ident = code(raw)
    if not ident or len(ident) > 5:
        skipped["code longer than 5 characters or empty: " + ascii(raw)] += 1
        continue
    where = position(r["latitude_deg"], r["longitude_deg"])
    if not where:
        skipped["no usable position"] += 1
        continue
    if not inBoxes(*where):
        continue
    elevation = number(r["elevation_ft"])
    entry = {
        "id": r["id"], "ident": ident, "type": r["type"], "country": r["iso_country"],
        "name": plain(r["name"], 27), "latitude": where[0], "longitude": where[1],
        "elevation": -32768 if elevation is None else max(-32767, min(32767, round(elevation))),
        "rank": (RANK[r["type"]], elevation is not None),
    }
    previous = chosen.get(ident)
    if previous:
        skipped["duplicate code (kept the larger, then the one with an elevation, then the first)"] += 1
        if entry["rank"] <= previous["rank"]:
            continue
    chosen[ident] = entry
airports = sorted(chosen.values(), key=lambda a: (single(a["latitude"]), single(a["longitude"]), a["ident"]))
assert 0 < len(airports) < 65536, len(airports)
unnamed = 0
keptIds = {a["id"] for a in airports}
countries = sorted({a["country"] for a in airports})


def airportOf(r):
    """The airport a runway or frequency row belongs to: by id, else by the OurAirports ident."""
    return r["airport_ref"] if r["airport_ref"] in knownIds else idOfIdent.get(r["airport_ident"], "")


# Frequencies: the first row in file order of the most wanted type that is in the VHF voice band.
frequencies, frequencyUse, unmapped, outOfBand = {}, Counter(), Counter(), Counter()
for r in table(ourairports / "airport-frequencies.csv"):
    owner = airportOf(r)
    if owner not in keptIds:
        continue
    mhz = number(r["frequency_mhz"])
    kinds = [name for name, spellings in COMM + WEATHER if spellings & set(words(r["type"]))]
    if not kinds:
        unmapped[ascii(r["type"].strip())] += 1
        continue
    for kind in kinds:
        frequencyUse[f"{kind} <- {ascii(r['type'].strip())}"] += 1
    if mhz is None or not 118.0 <= mhz < 137.0:
        outOfBand[kinds[0]] += 1
        continue
    for kind in kinds:
        frequencies.setdefault(owner, {}).setdefault(kind, math.floor(mhz * 1000 + 0.5) - 100000)

# Runways: the longest open one of each airport, the first in file order when several are as long.
runways, surfaceUse, endUse = {}, Counter(), Counter()
for r in table(ourairports / "runways.csv"):
    owner = airportOf(r)
    if owner not in keptIds or r["closed"].strip() == "1":
        continue
    length = number(r["length_ft"])
    if length is None or length < 1:
        continue
    surfaceUse[f"{('unknown', 'hard', 'soft', 'water')[surfaceOf(r['surface'])]} <- {ascii(r['surface'])}"] += 1
    if owner not in runways or length > runways[owner]["length"]:
        end = re.fullmatch("0?([1-9]|[12][0-9]|3[0-6])([LRC]?)", r["le_ident"].strip().upper())
        runways[owner] = {"length": length, "surface": surfaceOf(r["surface"]), "lighted": r["lighted"].strip() == "1",
                          "end": int(end[1]) | SUFFIX[end[2]] << 6 if end else 0, "le": r["le_ident"].strip()}

for a in airports:
    if not a["name"]:  # Nothing left of the name in ASCII.
        a["name"], unnamed = a["ident"], unnamed + 1
airportNames = Pool(a["name"] for a in airports)
airportLines, airportRecords, stats = [], [], Counter()
for a in airports:
    f, runway = frequencies.get(a["id"], {}), runways.get(a["id"])
    comm = next((f[name] for name, _ in COMM if name in f), 0)
    weather = next((f[name] for name, _ in WEATHER if name in f), 0)
    flags = KINDS[a["type"]] | (32 if "TWR" in f else 0)
    hundreds = end = 0
    if runway:
        hundreds, end = min(255, int(runway["length"]) // 100), runway["end"]
        flags |= runway["surface"] << 2 | (16 if runway["lighted"] else 0)
        stats["with a runway"] += 1
        stats["runway surface " + ("unknown", "hard", "soft", "water")[runway["surface"]]] += 1
        stats["runway lighted"] += runway["lighted"]
        if not end:
            stats["runway end not a number"] += 1
            endUse[ascii(runway["le"])] += 1
    stats["with a tower frequency"] += "TWR" in f
    stats["with an advisory frequency only"] += bool(comm) and "TWR" not in f
    stats["with a weather frequency"] += bool(weather)
    stats["without an elevation"] += a["elevation"] == -32768
    stats["kind " + a["type"]] += 1
    stats["longest runway under 100 ft, length stored as 0"] += bool(runway) and hundreds == 0
    airportRecords.append(struct.pack("<ffIhHH6sBBBB", float(degrees(a["latitude"])[:-1]), float(degrees(a["longitude"])[:-1]),
                                      airportNames.offset[a["name"]], a["elevation"], comm, weather, a["ident"].encode(),
                                      hundreds, end, flags, 0))
    airportLines.append(f'  {{{degrees(a["latitude"])},{degrees(a["longitude"])},{airportNames.offset[a["name"]]},'
                        f'{a["elevation"]},{comm},{weather},"{a["ident"]}",{hundreds},{end},{flags},0}},')
byIdent = sorted(range(len(airports)), key=lambda i: airports[i]["ident"].encode())

# --- Navaids --------------------------------------------------------------------------------------------------------
navaidSkipped, navaidRows = Counter(), []
for r in table(ourairports / "navaids.csv"):
    if r["iso_country"] not in countries:
        navaidSkipped["in a country without a kept airport"] += 1
        continue
    kind = NAVAIDS.get(r["type"].strip().upper())
    if kind is None:
        navaidSkipped["type " + ascii(r["type"])] += 1
        continue
    ident = code(r["ident"])
    if not ident or len(ident) > 4:
        navaidSkipped["ident empty or longer than 4 characters"] += 1
        continue
    where = position(r["latitude_deg"], r["longitude_deg"])
    if not where:
        navaidSkipped["no usable position"] += 1
        continue
    if not inBoxes(*where):
        continue
    khz = number(r["frequency_khz"]) or 0
    frequency = round(khz) if kind == 0 else round(khz / 10)
    if not 0 <= frequency <= 65535:
        navaidSkipped["frequency does not fit, stored as 0"] += 1
        frequency = 0
    navaidRows.append({"ident": ident, "kind": kind, "frequency": frequency, "raw": r["name"],
                       "latitude": where[0], "longitude": where[1]})
for limit in (27, 20, 14, 10):  # Offsets are 16 bits: shorten the names when the full ones do not fit.
    for n in navaidRows:
        n["name"] = plain(n["raw"], limit) or n["ident"]
    navaidNames = Pool(n["name"] for n in navaidRows)
    if navaidNames.size < 65536:
        break
assert navaidNames.size < 65536, navaidNames.size
navaids = sorted(navaidRows, key=lambda n: (n["ident"].encode(), single(n["latitude"]), single(n["longitude"]),
                                            n["kind"], n["frequency"], n["name"]))
assert navaids or args.box
navaidRecords = [struct.pack("<ffHH5sB2x", float(degrees(n["latitude"])[:-1]), float(degrees(n["longitude"])[:-1]),
                             n["frequency"], navaidNames.offset[n["name"]], n["ident"].encode(), n["kind"]) for n in navaids]
navaidLines = [f'  {{{degrees(n["latitude"])},{degrees(n["longitude"])},{n["frequency"]},{navaidNames.offset[n["name"]]},'
               f'"{n["ident"]}",{n["kind"]},{{0,0}}}},' for n in navaids]

# --- Fixes ----------------------------------------------------------------------------------------------------------
fixUses, fixSkipped, cycles, fixes = Counter(), Counter(), Counter(), {}
withFixes = "US" in countries
for r in table(fixSource, "latin-1") if withFixes else ():
    use = r["FIX_USE_CODE"].strip()
    fixUses[use] += 1
    if use in SKIPPED_FIX_USES:
        fixSkipped["use code " + use] += 1
        continue
    ident = r["FIX_ID"]
    if not re.fullmatch("[A-Z0-9]{1,5}", ident):
        fixSkipped["ident is not 1 to 5 characters of A-Z0-9"] += 1
        continue
    where = position(r["LAT_DECIMAL"], r["LONG_DECIMAL"])
    if not where:
        fixSkipped["no usable position"] += 1
        continue
    if not inBoxes(*where):
        continue
    if ident in fixes:
        fixSkipped["ident repeats (kept the first)"] += 1
        continue
    cycles[r["EFF_DATE"].strip()] += 1
    fixes[ident] = (math.floor((where[0] + 90) / 180 * 16777215 + 0.5), math.floor((where[1] + 180) / 360 * 16777215 + 0.5),
                    where[0], where[1])
assert (fixes and len(cycles) == 1) or not withFixes, cycles
fixesCycle = next(iter(cycles)).replace("/", "-") if fixes else ""
assert re.fullmatch(r"\d{4}-\d{2}-\d{2}", fixesCycle) or not fixes, fixesCycle
fixItems, fixRecords = [], []
for ident in sorted(fixes, key=lambda i: i.encode().ljust(5, b"\0")):
    latitude, longitude = fixes[ident][:2]
    fixRecords.append(ident.encode().ljust(5, b"\0") + latitude.to_bytes(3, "little") + longitude.to_bytes(3, "little"))
    letters = ",".join(f"'{c}'" for c in ident)
    triple = lambda v: f"{{{v & 255},{v >> 8 & 255},{v >> 16 & 255}}}"
    fixItems.append(f"{{{{{letters}}},{triple(latitude)},{triple(longitude)}}},")

# --- Header ---------------------------------------------------------------------------------------------------------
airportsDate = fileDate(ourairports / "airports.csv")
lines = [
    "#pragma once",
    "// Generated by tools/navdata.py. Do not edit.",
    f"// OurAirports airports.csv: {len(airports)} aerodromes of North America and the United States, file of {airportsDate}.",
    f"// OurAirports runways.csv: the longest open runway of {stats['with a runway']} of them, "
    f"file of {fileDate(ourairports / 'runways.csv')}.",
    f"// OurAirports airport-frequencies.csv: a tower or advisory frequency for "
    f"{stats['with a tower frequency'] + stats['with an advisory frequency only']} of them, weather for "
    f"{stats['with a weather frequency']}, file of {fileDate(ourairports / 'airport-frequencies.csv')}.",
    f"// OurAirports navaids.csv: {len(navaids)} navaids of the same {len(countries)} countries, "
    f"file of {fileDate(ourairports / 'navaids.csv')}.",
    f"// FAA NASR FIX_BASE.csv: {len(fixItems)} fixes, effective {fixesCycle}.",
    "// The types are navdata's; the tables are the firmware's own set, navdata::builtin. The set in use, this one or",
    "// one installed from the card, is NavDataSet.h's.",
    "#include <stdint.h>",
    "#ifndef PROGMEM",
    "#define PROGMEM",
    "#endif",
    "namespace navdata {",
    "struct Airport {            // 28 bytes",
    "  float latitude, longitude;",
    "  uint32_t name;            // Offset into airportNames.",
    "  int16_t elevationFt;      // -32768 when unknown.",
    "  uint16_t commKhz;         // Tower, else the advisory frequency: kHz above 100 MHz. 0 when none.",
    "  uint16_t weatherKhz;      // ATIS, else AWOS/ASOS: kHz above 100 MHz. 0 when none.",
    "  char ident[6];            // NUL-terminated.",
    "  uint8_t runwayHundredsFt; // Longest open runway, hundreds of feet (rounded down, capped at 255). 0 unknown.",
    "  uint8_t runway;           // Its low end: number 1..36 in bits 0-5; bits 6-7: 0 none, 1 L, 2 R, 3 C. 0 unknown.",
    "  uint8_t flags;            // Bits 0-1 kind (0 small, 1 medium, 2 large, 3 seaplane base); bits 2-3 surface of the",
    "                            // longest runway (0 unknown, 1 hard, 2 soft, 3 water); bit 4 lighted; bit 5 commKhz is a tower.",
    "  uint8_t spare;",
    "};",
    'static_assert(sizeof(Airport) == 28, "Airport layout");',
    "struct Navaid {             // 20 bytes",
    "  float latitude, longitude;",
    "  uint16_t frequency;       // NDB: kHz. Others: MHz x 100 (11340 = 113.40).",
    "  uint16_t name;            // Offset into navaidNames.",
    "  char ident[5];            // NUL-terminated (at most 4 characters).",
    "  uint8_t kind;             // 0 NDB, 1 VOR, 2 VOR-DME, 3 VORTAC, 4 DME, 5 TACAN.",
    "  uint8_t spare[2];",
    "};",
    'static_assert(sizeof(Navaid) == 20, "Navaid layout");',
    "struct Fix {                // 11 bytes",
    "  char ident[5];            // Padded with NUL, not terminated when 5 long.",
    "  uint8_t latitude[3], longitude[3];  // 24-bit little-endian: round((lat + 90) / 180 * 16777215), "
    "round((lon + 180) / 360 * 16777215).",
    "};",
    'static_assert(sizeof(Fix) == 11, "Fix layout");',
    "",
    "namespace builtin {",
    f'constexpr char region[] = "{regionName}";',
    f'constexpr char airportsDate[] = "{airportsDate}";  // Modification date of airports.csv on disk (UTC).',
    f'constexpr char fixesCycle[] = "{fixesCycle}";    // FAA effective date of the fix file.',
    f"constexpr unsigned airportCount = {len(airports)}, navaidCount = {len(navaids)}, fixCount = {len(fixItems)};",
    "const char airportNames[] PROGMEM =  // NUL-separated names.",
    *airportNames.lines()[:-1], airportNames.lines()[-1] + ";",
    "const Airport airports[airportCount] PROGMEM = {  // Sorted by latitude ascending (ties by longitude, then ident).",
    *airportLines,
    "};",
    "const uint16_t airportsByIdent[airportCount] PROGMEM = {  // Indices into airports, sorted by ident (plain byte order, strcmp).",
    *packed([f"{i}," for i in byIdent], ""),
    "};",
    "const char navaidNames[] PROGMEM =  // NUL-separated names.",
    *navaidNames.lines()[:-1], navaidNames.lines()[-1] + ";",
    "const Navaid navaids[navaidCount] PROGMEM = {  // Sorted by ident (strcmp), ties by latitude.",
    *navaidLines,
    "};",
    "const Fix fixes[fixCount] PROGMEM = {  // Sorted by ident (byte order of the 5 padded bytes).",
    *packed(fixItems, "", 160),
    "};",
    "}  // namespace builtin",
    "}  // namespace navdata",
]
text = "\n".join(lines) + "\n"
assert all(len(line) < 200 and line == line.rstrip() for line in lines), max(len(line) for line in lines)


def pool(names):
    return b"".join(name.encode() + b"\0" for name in names.names) + b"\0"


def padded(data):
    return data + bytes(-len(data) % 4)


if args.card:
    namesA, namesN = pool(airportNames), pool(navaidNames)
    assert len(namesA) == airportNames.size and len(namesN) == navaidNames.size
    body = (padded(namesA) + b"".join(airportRecords) + padded(struct.pack(f"<{len(byIdent)}H", *byIdent)) + padded(namesN) +
            b"".join(navaidRecords) + b"".join(fixRecords))
    head = struct.pack("<8s6I12s12s24sIII", b"GNCNAVD\0", 1, len(airports), len(navaids), len(fixRecords), len(namesA),
                       len(namesN), airportsDate.encode(), fixesCycle.encode(), regionName.encode(), len(body), 0, 0)
    assert len(head) == 92
    data = head + struct.pack("<I", zlib.crc32(head + body)) + body
    folder = args.card / "navdata"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "navdata.bin").write_bytes(data)
    info = [
        "True Horizon nav data, for the panel's card (tools/navdata.py). The panel reads navdata.bin, not this file.",
        f"region {regionName}",
        f"airports {len(airports)} (OurAirports, file of {airportsDate})",
        f"navaids {len(navaids)} (OurAirports, file of {fileDate(ourairports / 'navaids.csv')})",
        f"fixes {len(fixRecords)}" + (f" (FAA NASR, effective {fixesCycle})" if fixRecords else " (none are public outside the United States)"),
        f"bytes {len(data)}",
        f"crc32 {zlib.crc32(head + body):08x}",
    ]
    (folder / "info.txt").write_text("\n".join(info) + "\n", encoding="ascii", newline="\n")
    out = folder / "navdata.bin"
    text = data
else:
    out.write_text(text, encoding="ascii", newline="\n")

# --- Report ---------------------------------------------------------------------------------------------------------
sizes = {"airports": len(airports) * 28, "airportNames": airportNames.size, "airportsByIdent": len(airports) * 2,
         "navaids": len(navaids) * 20, "navaidNames": navaidNames.size, "fixes": len(fixItems) * 11}
say(f"{out}: {regionName}: {len(airports)} airports, {len(navaids)} navaids, {len(fixItems)} fixes; {len(text)} bytes")
say("Bytes in flash: " + ", ".join(f"{name} {size}" for name, size in sizes.items()) + f"; total {sum(sizes.values())}")
say(f"airportsDate {airportsDate}, fixesCycle {fixesCycle}")
say(f"Countries ({len(countries)}): " + " ".join(ascii(c)[1:-1] for c in countries))
tally("Airports kept:", stats)
say(f"Airports named by their ident because nothing was left of the name: {unnamed}")
tally("Rows of the region left out by type:", excluded)
tally("Airports skipped:", skipped)
tally("Frequency types used (category <- spelling in the file, rows):", frequencyUse)
tally("Frequency rows of a used type outside 118-137 MHz, ignored:", outOfBand)
tally("Frequency types not used:", unmapped)
tally("Runway surfaces (class <- spelling in the file, open runways):", surfaceUse)
tally("Low ends of longest runways stored as 0:", endUse)
tally("Navaids kept by kind (0 NDB, 1 VOR, 2 VOR-DME, 3 VORTAC, 4 DME, 5 TACAN):", Counter(str(n["kind"]) for n in navaids))
say(f"Navaid idents used more than once: {sum(1 for c in Counter(n['ident'] for n in navaids).values() if c > 1)}; "
    f"names cut at {limit} characters")
tally("Navaids skipped or altered:", navaidSkipped)
tally("Fix rows by FIX_USE_CODE (all kept except " + ", ".join(sorted(SKIPPED_FIX_USES)) + "):", fixUses)
tally("Fix rows skipped:", fixSkipped)
if fixes:
    say(f"Fix latitude {min(f[2] for f in fixes.values()):.3f} to {max(f[2] for f in fixes.values()):.3f}, "
        f"longitude {min(f[3] for f in fixes.values()):.3f} to {max(f[3] for f in fixes.values()):.3f}")
print("\n".join(report))
