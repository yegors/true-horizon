"""Instrument approaches as coded legs: the FAA's CIFP, decoded and matched to the approach plates.

Input (fetched by this script; nothing here is in the repository):
  FAA CIFP, Coded Instrument Flight Procedures. US government work, public domain. 28-day AIRAC cycle.
    https://www.faa.gov/air_traffic/flight_info/aeronav/digital_products/cifp/download/
        names the zip of the current cycle and, about three weeks before it starts, of the next one
    https://aeronav.faa.gov/Upload_313-d/cifp/CIFP_<yymmdd>.zip
        about 9 MB; FAACIFP18 inside is every US procedure as ARINC 424-18 records, 132 columns a line
  The plates' manifests written by plates.py (faa/<cycle>/manifest.json, and the d-TPP metafile beside it),
  when they are here, to name each approach's plates and to check the names.

From the project root:
    python -I tools/plates/cifp.py sync
    python -I tools/plates/cifp.py sync --cycles next --airports KPAE,KBFI,KSEA
    python -I tools/plates/cifp.py sync --bbox 46.9,-123.2,48.3,-121.8 --dry-run
    python -I tools/plates/cifp.py show KPAE
    python -I tools/plates/cifp.py show KPAE I16RZ --cycle 2613

`sync` fetches the zip of each cycle asked for (current and next by default) unless the same file, by size,
is already here; a run with nothing new costs a page and a HEAD per cycle. It then decodes the records and
writes cifp.json. --airports and --bbox narrow what is written, not what is read: fixes come from the
whole file. --dry-run fetches nothing but the page and HEADs, and decodes a zip that is already here
without writing.

Output, under .build/assets/plates/cifp/ (git-ignored):
  <cycle>/CIFP_<yymmdd>.zip   the FAA's zip as fetched, kept so re-runs need not fetch it again
  <cycle>/cifp.json           {"format": "gnc-cifp 1", cycle, effective, expires, source, selection, summary,
                              "airports": {ident: {ident, icao, faa, name, lat, lon, elev, var, trans_alt,
                              runways: {"16R": {lat, lon, elev, tch, length, bearing_mag, displaced, width,
                              ils}}, navaids: {ident: the recommended navaids the legs name}, msa: [{center,
                              lat, lon, radius_nm, true_bearings, sectors: [{from, to, alt}], multiple_code}],
                              approaches: [{ident, type, route_type, variant, runway, name, qual, transitions:
                              {name: [legs]}, final: [legs], missed: [legs], plate_files: [...], plate_names,
                              plate_match, copter}]}}}
  Only airports with at least one approach are written (heliports are not). Each leg is a small dict with
  the fields its record fills (see leg()): fix with lat/lon, path terminator, desc (the four-letter waypoint
  description) and roles (IAF, IF, FACF, FAF, MAP, STEPDOWN, HOLD, FEP), flyover, turn, RNP, recommended navaid
  with theta/rho, course, distance or time, altitude description and altitudes, transition altitude, speed,
  vertical angle, and for RF legs the centre fix, its position, the radius and the course at the arc's start.
  final ends at the MAP; missed starts at the leg marked as the first of the missed approach.
  Courses and bearings are magnetic unless marked true; distances NM, altitudes and elevations feet MSL;
  var is magnetic variation, east positive.
  plate_files lists the plate manifest's charts on disk for the approach; plate_names and plate_match come
  from the cycle's d-TPP metafile, whether the charts are here or not (see PASSES); copter marks an approach
  whose only chart is a COPTER chart, which CIFP itself does not say.

The zip is data. Only FAACIFP18 is read, straight from the zip (nothing is extracted), as fixed-width ASCII
text; members with path separators or "..", and sizes over the caps, are refused. Requests go through
plates.py's client: one at a time, spaced, retried with backoff, with a User-Agent that names no one.

This is not a certified navigation database. It is for guidance on a non-certified panel, checked against
the plate.
"""
import argparse
import io
import re
import sys
import time
import zipfile
from datetime import datetime, timedelta, timezone
from pathlib import Path

# python -I leaves the script's folder off sys.path (3.11+), so it is put back for plates.py beside this file.
# Downloads never live in this folder.
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.dont_write_bytecode = True
import plates as dtpp  # noqa: E402

root = dtpp.root
folder_all = dtpp.plates / "cifp"
CIFP_PAGE = "https://www.faa.gov/air_traffic/flight_info/aeronav/digital_products/cifp/download/"
ZIP_LINK = re.compile(r"https://aeronav\.faa\.gov/[\w/\-]+/CIFP_(\d{6})\.zip", re.I)
ZIP_NAME = re.compile(r"CIFP_\d{6}\.zip")
MEMBER = "FAACIFP18"
MAX_ZIP = 200_000_000  # The zip is about 9 MB; anything near this is not the file we know.
MAX_MEMBER = 400_000_000  # FAACIFP18 is about 53 MB.
FORMAT = "gnc-cifp 1"

say, human = dtpp.say, dtpp.human

# Final approach route types (ARINC 424 5.7) -> the name the FAA prints on the plate.
TYPES = {"I": "ILS", "L": "LOC", "B": "LOC BC", "R": "RNAV (GPS)", "H": "RNAV (RNP)", "S": "VOR", "V": "VOR",
         "D": "VOR/DME", "N": "NDB", "Q": "NDB/DME", "X": "LDA", "U": "SDF", "P": "GPS", "T": "TACAN",
         "J": "GLS", "G": "IGS", "M": "MLS", "F": "FMS"}
# Looser classes, used only when no plate matches the exact type (a VOR plate for a VOR/DME coding).
FAMILY = {"S": "VOR", "V": "VOR", "D": "VOR", "T": "VOR", "N": "NDB", "Q": "NDB", "I": "LOC", "L": "LOC",
          "X": "LDA", "R": "RNAV", "P": "RNAV", "H": "RNAV"}
# Plate wording -> route types it can be coded as. Longest first.
PLATE_TYPES = (("RNAV (GPS)", "R"), ("RNAV (RNP)", "H"), ("LOC/DME BC", "B"), ("LOC BC", "B"),
               ("LOC/DME", "L"), ("LOC", "L"), ("ILS/DME", "I"), ("ILS", "I"), ("LDA/DME", "X"), ("LDA", "X"),
               ("SDF", "U"), ("VOR/DME", "D"), ("VOR", "SV"), ("TACAN", "T"), ("NDB/DME", "Q"), ("NDB", "N"),
               ("GPS", "P"), ("GLS", "J"), ("IGS", "G"))
RUNWAY_IDENT = re.compile(r"[A-Z](\d{2})([LCR]?)(?:-?([A-Z]))?")  # R16RY, R16-Y, I16R, L08
CIRCLING_IDENT = re.compile(r"(?:RNV|VOR|VDM|NDB|LDA|LOC|LBC|GPS|TCN|SDF|ILS)-?([A-Z])")  # VOR-A, RNVA
COURSE_IDENT = re.compile(r"[A-Z](\d{3})")  # R027: COPTER RNAV (GPS) 027
# Waypoint description code, 4th column (ARINC 424 5.17).
ROLE4 = {"A": ["IAF"], "B": ["IF"], "C": ["IAF", "HOLD"], "D": ["IAF", "FACF"], "E": ["FEP"], "F": ["FAF"],
         "H": ["HOLD"], "I": ["FACF"], "M": ["MAP"]}
ROLE3 = {"S": ["STEPDOWN"], "A": ["STEPDOWN"], "B": ["STEPDOWN"]}


# ---- Fields ------------------------------------------------------------------------------------
def col(line, first, last):
    """Columns first..last, counted from 1 as in the ARINC 424 spec, without surrounding blanks."""
    return line[first - 1:last].strip()


def latlon(lat, lon):
    """'N47551681', 'W122170906' -> (47.921336, -122.285850), or None."""
    m1 = re.fullmatch(r"([NS])(\d{2})(\d{2})(\d{4})", lat)
    m2 = re.fullmatch(r"([EW])(\d{3})(\d{2})(\d{4})", lon)
    if not (m1 and m2):
        return None
    a = int(m1[2]) + int(m1[3]) / 60 + int(m1[4]) / 360000
    b = int(m2[2]) + int(m2[3]) / 60 + int(m2[4]) / 360000
    return round(-a if m1[1] == "S" else a, 6), round(-b if m2[1] == "W" else b, 6)


def number(text, scale=1):
    text = text.strip()
    if not re.fullmatch(r"[+-]?\d+", text):
        return None
    value = int(text) / scale
    return int(value) if scale == 1 else round(value, 4)


def variation(text):
    """'E0160' -> 16.0, 'W0045' -> -4.5; 'T' (true-referenced) -> 0.0."""
    m = re.fullmatch(r"([EWT])(\d{4})", text.strip())
    if not m:
        return None
    value = int(m[2]) / 10
    return -value if m[1] == "W" else value


def altitude(text):
    """'03000' -> 3000, 'FL180' -> 18000, '-0128' -> -128; other words (UNKNN, NESTB) -> None."""
    text = text.strip()
    if text.startswith("FL") and text[2:].isdigit():
        return int(text[2:]) * 100
    return number(text)


def course(text):
    """'1630' -> (163.0, False); '163T' -> (163.0, True)."""
    text = text.strip()
    if re.fullmatch(r"\d{4}", text):
        return int(text) / 10, False
    if re.fullmatch(r"\d{3}T", text):
        return float(text[:3]), True
    return None, False


def rnp(text):
    """'010' -> 1.0, '031' -> 0.3: two digits and a negative power of ten (ARINC 424 5.211)."""
    if not re.fullmatch(r"\d{3}", text.strip()):
        return None
    return round(int(text[:2]) / 10 ** int(text[2]), 3)


# ---- Records -----------------------------------------------------------------------------------
class Data:
    """Everything read from FAACIFP18 that the approaches need."""

    def __init__(self):
        self.airports = {}  # ident -> airport dict
        self.runways = {}  # (airport, 'RW16R') -> runway dict
        self.runway_idents = {}  # airport -> ['RW16R', ...]
        self.terminal = {}  # (airport, ident, region) -> (lat, lon)        PC
        self.terminal_any = {}  # (ident, region) -> (lat, lon), first seen  PC of any airport
        self.enroute = {}  # (ident, region) -> (lat, lon)                    EA
        self.vhf = {}  # (ident, region) -> navaid dict                       D
        self.ndb = {}  # (ident, region) -> navaid dict                       DB
        self.terminal_ndb = {}  # (airport, ident, region) -> navaid dict     PN
        self.localizers = {}  # (airport, ident) -> navaid dict               PI
        self.approach_lines = {}  # (airport, ident) -> [lines], file order
        self.msa_lines = {}  # airport -> [lines]
        self.header = {}
        self.records = 0
        self.bad_lines = 0
        self.heliport_approach_lines = 0


def read_records(stream):
    data = Data()
    for raw in stream:
        line = raw.rstrip("\r\n")
        if len(line) != 132:
            data.bad_lines += 1
            continue
        data.records += 1
        kind = line[0]
        if line.startswith("HDR"):
            m = re.search(r"VOLUME\s+(\d{4})\s+EFFECTIVE\s+(\d{1,2} [A-Z]{3} \d{4})", line)
            if m:
                data.header = {"cycle": m[1], "effective": datetime.strptime(m[2], "%d %b %Y").date()}
            continue
        if kind != "S":
            continue
        section = line[4]
        if section == "P":
            # Airport records carry their subsection in column 13, except terminal NDBs (PN), in column 6.
            airport, sub = col(line, 7, 10), line[5] if line[5] != " " else line[12]
            if sub == "F":
                if line[38] in "01":  # Primary records; continuations (2..) hold minima classes, not legs.
                    data.approach_lines.setdefault((airport, col(line, 14, 19)), []).append(line)
            elif sub == "C" and line[21] in "01":
                where = latlon(col(line, 33, 41), col(line, 42, 51))
                if where:
                    key = (col(line, 14, 18), col(line, 20, 21))
                    data.terminal[(airport,) + key] = where
                    data.terminal_any.setdefault(key, where)
            elif sub == "G" and line[21] in "01":
                where = latlon(col(line, 33, 41), col(line, 42, 51))
                bearing, true = course(line[27:31])
                data.runway_idents.setdefault(airport, []).append(col(line, 14, 18))
                data.runways[(airport, col(line, 14, 18))] = {
                    "lat": where[0] if where else None, "lon": where[1] if where else None,
                    "elev": number(line[66:71]), "tch": number(line[75:77]), "length": number(line[22:27]),
                    "bearing_mag": None if true else bearing, "bearing_true": bearing if true else None,
                    "displaced": number(line[71:75]), "width": number(line[77:80]),
                    "gradient": number(line[51:56], 1000), "ils": col(line, 82, 85) or None,
                }
            elif sub == "A" and line[21] in "01":
                where = latlon(col(line, 33, 41), col(line, 42, 51))
                ident = col(line, 7, 10)
                data.airports[ident] = {
                    "ident": ident, "region": col(line, 11, 12), "area": line[1:4],
                    "icao": ident if re.fullmatch(r"[A-Z]{4}", ident) else None,
                    "faa": col(line, 14, 16) or ident, "name": col(line, 94, 123),
                    "lat": where[0] if where else None, "lon": where[1] if where else None,
                    "elev": number(line[56:61]), "var": variation(line[51:56]),
                    "trans_alt": number(line[70:75]),
                }
            elif sub == "N" and line[21] in "01":
                navaid = ndb_record(line)
                if navaid:
                    data.terminal_ndb[(airport, col(line, 14, 17), col(line, 20, 21))] = navaid
            elif sub == "I" and line[21] in "01":
                data.localizers[(airport, col(line, 14, 17))] = localizer_record(line)
            elif sub == "S" and line[38] in "01":
                data.msa_lines.setdefault(airport, []).append(line)
        elif section == "D" and line[21] in "01":
            if line[5] == " ":
                navaid = vhf_record(line)
                if navaid:
                    data.vhf[(col(line, 14, 17), col(line, 20, 21))] = navaid
            elif line[5] == "B":
                navaid = ndb_record(line)
                if navaid:
                    data.ndb[(col(line, 14, 17), col(line, 20, 21))] = navaid
        elif section == "E" and line[5] == "A" and line[21] in "01":
            where = latlon(col(line, 33, 41), col(line, 42, 51))
            if where:
                data.enroute[(col(line, 14, 18), col(line, 20, 21))] = where
        elif section == "H" and line[12] == "F":
            data.heliport_approach_lines += 1
    return data


def vhf_record(line):
    """VOR, VOR/DME, VORTAC, TACAN or DME (ARINC 424 4.1.2)."""
    vor = latlon(col(line, 33, 41), col(line, 42, 51))
    dme = latlon(col(line, 56, 64), col(line, 65, 74))
    where = vor or dme
    if not where:
        return None
    kind = col(line, 28, 32)
    out = {"type": vhf_type(kind), "class": kind, "freq": number(line[22:27], 100), "lat": where[0],
           "lon": where[1], "var": variation(line[74:79]), "elev": number(line[79:84]), "name": col(line, 94, 123)}
    if vor and dme and dme != vor:
        out["dme_lat"], out["dme_lon"] = dme
    return out


def vhf_type(kind):
    a, b = (kind + "  ")[0], (kind + "  ")[1]
    if a == "V":
        return {"D": "VOR/DME", "T": "VORTAC", "M": "VORTAC"}.get(b, "VOR")
    return {"T": "TACAN", "M": "TACAN", "D": "DME", "I": "ILS/DME"}.get(b, kind or "VHF")


def ndb_record(line):
    where = latlon(col(line, 33, 41), col(line, 42, 51))
    if not where:
        return None
    return {"type": "NDB", "class": col(line, 28, 32), "freq": number(line[22:27], 10), "lat": where[0],
            "lon": where[1], "var": variation(line[74:79]), "name": col(line, 94, 123)}


def localizer_record(line):
    """Localizer and glide slope (ARINC 424 4.1.11)."""
    loc = latlon(col(line, 33, 41), col(line, 42, 51))
    gs = latlon(col(line, 56, 64), col(line, 65, 74))
    bearing, true = course(line[51:55])
    out = {"type": "ILS" if gs else "LOC", "freq": number(line[22:27], 100), "runway": col(line, 28, 32)[2:],
           "category": col(line, 18, 18) or None, "lat": loc[0] if loc else None, "lon": loc[1] if loc else None,
           "course_mag": None if true else bearing, "course_true": bearing if true else None,
           "width": number(line[83:87], 100), "var": variation(line[90:95])}
    if gs:
        out.update({"gs_angle": number(line[87:90], 100), "gs_lat": gs[0], "gs_lon": gs[1],
                    "gs_elev": number(line[97:102]), "tch": number(line[95:97])})
    return {k: v for k, v in out.items() if v is not None}


# ---- Fixes -------------------------------------------------------------------------------------
class Resolver:
    def __init__(self, data):
        self.data = data
        self.unresolved = {}  # (airport, ident, section) -> count
        self.misfiled = {}  # (airport, ident, section) -> count: found only in another section than named

    def fix(self, airport, ident, region, section):
        """(lat, lon) of a fix a record names, by its section code (ARINC 424 5.4/5.5), or None."""
        d = self.data
        where = None
        if section == "PC":
            where = d.terminal.get((airport, ident, region)) or d.terminal_any.get((ident, region))
        elif section == "EA":
            where = d.enroute.get((ident, region)) or d.terminal_any.get((ident, region))
        elif section == "PG":
            r = d.runways.get((airport, ident))
            where = (r["lat"], r["lon"]) if r and r["lat"] is not None else None
        elif section == "PA":
            a = d.airports.get(ident)
            where = (a["lat"], a["lon"]) if a and a["lat"] is not None else None
        else:
            navaid = self.navaid(airport, ident, region, section)
            where = (navaid["lat"], navaid["lon"]) if navaid and navaid.get("lat") is not None else None
        if where is None:  # A few records name the wrong section, or none: look in the others.
            navaid = self.navaid(airport, ident, region, "*")
            where = (navaid["lat"], navaid["lon"]) if navaid and navaid.get("lat") is not None else None
            where = where or d.terminal.get((airport, ident, region)) or d.enroute.get((ident, region))
            key = (airport, ident, section)
            book = self.misfiled if where else self.unresolved
            book[key] = book.get(key, 0) + 1
        return where

    def navaid(self, airport, ident, region, section, note=False):
        """A navaid by the section its reference names; section '*' tries them all."""
        d = self.data
        found = None
        if section in ("D", "*"):
            found = d.vhf.get((ident, region))
        if section in ("DB", "PN", "*") and not found:
            found = d.terminal_ndb.get((airport, ident, region)) or d.ndb.get((ident, region))
        if section in ("PI", "*") and not found:
            found = d.localizers.get((airport, ident))
        if found is None and note and section != "*":
            found = self.navaid(airport, ident, region, "*")
            key = (airport, ident, section)
            book = self.misfiled if found else self.unresolved
            book[key] = book.get(key, 0) + 1
        return found


# ---- Approaches --------------------------------------------------------------------------------
def leg(line, airport, resolver, navaids):
    """One approach record (ARINC 424 4.1.9, columns as in the spec) -> a dict without empty fields."""
    out = {}
    ident = col(line, 30, 34)
    if ident:
        out["fix"] = ident
        where = resolver.fix(airport, ident, col(line, 35, 36), line[36:38].strip())
        if where:
            out["lat"], out["lon"] = where
    out["pt"] = col(line, 48, 49)
    desc = line[39:43]
    if desc.strip():
        out["desc"] = desc
        roles = ROLE3.get(desc[2], []) + ROLE4.get(desc[3], [])
        if roles:
            out["roles"] = roles
        if desc[1] == "Y":
            out["flyover"] = True
    if line[43] in "LR":
        out["turn"] = line[43]
    if line[49] == "Y":
        out["turn_valid"] = True
    value = rnp(line[44:47])
    if value is not None:
        out["rnp"] = value
    navaid = col(line, 51, 54)
    if navaid:
        out["navaid"] = navaid
        section = line[78:80].strip()
        found = resolver.navaid(airport, navaid, col(line, 55, 56), section, note=True)
        if found and navaid not in navaids:
            navaids[navaid] = found
    theta, rho = number(line[62:66], 10), number(line[66:70], 10)
    if theta is not None:  # On RF legs the FAA puts the magnetic course at the start of the arc here.
        out["start_course" if out["pt"] == "RF" else "theta"] = theta
    if rho is not None:
        out["rho"] = rho
    value, true = course(line[70:74])
    if value is not None:
        out["course"] = value
        if true:
            out["course_true"] = True
    text = line[74:78]
    if text.startswith("T") and text[1:].isdigit():
        out["time"] = int(text[1:]) / 10  # Minutes, for holds.
    elif text.strip().isdigit():
        out["dist"] = int(text) / 10
    alt1, alt2 = altitude(line[84:89]), altitude(line[89:94])
    if alt1 is not None or alt2 is not None:
        out["alt_desc"] = line[82] if line[82] != " " else "@"
        if alt1 is not None:
            out["alt1"] = alt1
        if alt2 is not None:
            out["alt2"] = alt2
    value = number(line[94:99])
    if value is not None:
        out["trans_alt"] = value
    value = number(line[99:102])
    if value is not None:
        out["speed"] = value
        out["speed_desc"] = line[117] if line[117] in "+-" else "@"
    value = number(line[102:106], 100)
    if value:  # 000 on some non-precision MAPs means no angle.
        out["vpa"] = value
    if out["pt"] == "RF":
        centre = col(line, 107, 111)
        if centre:
            out["center"] = centre
            where = resolver.fix(airport, centre, col(line, 113, 114), line[114:116].strip())
            if where:
                out["center_lat"], out["center_lon"] = where
        value = number(line[56:62], 1000)
        if value is not None:
            out["radius"] = value
    return out


def parse_ident(ident):
    """CIFP approach ident -> (runway '16R' or None, variant letter or None, course '027' or None)."""
    m = RUNWAY_IDENT.fullmatch(ident)
    if m:
        return m[1] + m[2], m[3], None
    m = CIRCLING_IDENT.fullmatch(ident)
    if m:
        return None, m[1], None
    m = COURSE_IDENT.fullmatch(ident)
    if m:
        return None, None, m[1]
    return None, None, None


def approach_name(kind, runway, variant, heading):
    name = TYPES.get(kind, kind)
    if heading:
        return f"COPTER {name} {heading}"
    if runway:
        return f"{name}{' ' + variant if variant else ''} RWY {runway.lstrip('0') or runway}"
    return f"{name}-{variant}" if variant else name


def approach(airport, ident, lines, resolver, navaids):
    transitions, final_lines, kinds = {}, [], set()
    for line in lines:
        if line[19] == "A":
            transitions.setdefault(col(line, 21, 25) or "-", []).append(line)
        else:
            final_lines.append(line)
            kinds.add(line[19])
    kind = sorted(kinds)[0] if kinds else ""
    runway, variant, heading = parse_ident(ident)
    first_missed = next((i for i, line in enumerate(final_lines) if line[41] == "M"), None)
    if first_missed is None:
        at_map = next((i for i, line in enumerate(final_lines) if line[42] == "M"), None)
        first_missed = at_map + 1 if at_map is not None else len(final_lines)
    qual = (final_lines[0][118:120] if final_lines else "").strip()
    out = {"ident": ident, "type": TYPES.get(kind, kind), "route_type": kind, "variant": variant,
           "runway": runway, "name": approach_name(kind, runway, variant, heading), "qual": qual or None,
           "transitions": {name: [leg(x, airport, resolver, navaids) for x in rows]
                           for name, rows in transitions.items()},
           "final": [leg(x, airport, resolver, navaids) for x in final_lines[:first_missed]],
           "missed": [leg(x, airport, resolver, navaids) for x in final_lines[first_missed:]],
           "plate_files": []}
    if heading:
        out["course"] = heading
    if len(kinds) > 1:
        out["route_types"] = sorted(kinds)
    return out


def msa(airport, lines, resolver):
    """Minimum sector altitudes (ARINC 424 4.1.20): up to seven sectors of 11 columns from column 43.
    Bearings are as the record gives them, clockwise from `from` to `to`; the radius is per sector."""
    out = []
    for line in lines:
        centre = col(line, 14, 18)
        where = resolver.fix(airport, centre, col(line, 19, 20), line[20:22].strip())
        sectors, radius = [], None
        for start in range(42, 119, 11):
            block = line[start:start + 11]
            if not block.strip():
                continue
            a, b, alt, r = number(block[0:3]), number(block[3:6]), number(block[6:9]), number(block[9:11])
            if a is None or b is None or alt is None:
                continue
            sectors.append({"from": a, "to": b, "alt": alt * 100})
            radius = r if r is not None else radius
        entry = {"center": centre, "center_type": line[20:22].strip() or None,
                 "lat": where[0] if where else None, "lon": where[1] if where else None, "radius_nm": radius,
                 "true_bearings": line[119] == "T", "sectors": sectors, "multiple_code": line[22].strip() or None}
        out.append({k: v for k, v in entry.items() if v is not None})
    return out


def build(data, wanted):
    """Airports with approaches, as the output dict. `wanted(airport)` selects them."""
    resolver = Resolver(data)
    by_airport = {}
    for (airport, ident), lines in data.approach_lines.items():
        by_airport.setdefault(airport, []).append((ident, lines))
    out = {}
    for airport in sorted(by_airport):
        info = data.airports.get(airport) or {"ident": airport, "icao": None, "faa": airport}
        if not wanted(info):
            continue
        navaids = {}
        approaches = [approach(airport, ident, lines, resolver, navaids) for ident, lines in by_airport[airport]]
        runways = {}
        for rw in sorted(data.runway_idents.get(airport, [])):
            r = data.runways[(airport, rw)]
            runways[rw[2:] if rw.startswith("RW") else rw] = {k: v for k, v in r.items() if v is not None}
        entry = {k: v for k, v in info.items() if k not in ("region", "area") and v is not None}
        entry["icao"] = info.get("icao")
        entry.update({"runways": runways, "navaids": navaids,
                      "msa": msa(airport, data.msa_lines.get(airport, []), resolver), "approaches": approaches})
        out[airport] = entry
    return out, resolver


# ---- Plates ------------------------------------------------------------------------------------
# How an approach was matched to a chart, in the order tried; the first pass that finds any chart wins.
#   exact    route type, runway and variant letter as the chart names them
#   family   a related type: a VOR chart for a VOR/DME coding, an RNAV (RNP) chart for an R coding, an ILS
#            chart for a LOC coding when no LOC chart exists
#   variant  type (or family) and runway agree and one side has no variant letter (CIFP I01L, chart
#            ILS Z OR LOC Z RWY 01L)
# Each pass is tried with airplane charts first and COPTER charts only after: CIFP does not mark copter
# procedures, so an approach whose only chart is a COPTER chart is flagged "copter".
PASSES = ("exact", "family", "variant")


def plate_keys(name):
    """A plate's procedure name -> [(route types, runway or None, variant or None, course or None)].
    'ILS Z OR LOC Z RWY 16R' -> [('I', '16R', 'Z', None), ('L', '16R', 'Z', None)]."""
    n = " ".join(name.upper().split())
    if "VISUAL" in n or n.startswith("HI-") or " HI-" in n:
        return []
    heading = None
    if n.startswith("COPTER "):
        n = n[7:]
        m = re.search(r"\s(\d{3})$", n)
        if m:
            heading, n = m[1], n[:m.start()]
    n = re.sub(r"\((?!GPS\)|RNP\))[^)]*\)", " ", n).strip()  # (SA CAT I), (CAT II - III); not (GPS)/(RNP)
    rwys = dtpp.runways(n) or [None]
    head = re.split(r"\bRWYS?\b", n)[0].strip()
    letter = None
    m = re.search(r"-([A-Z])$", head)
    if m:
        letter, head = m[1], head[:m.start()].strip()
    keys = []
    for part in re.split(r"\s+OR\s+", head):
        part = " ".join(w for w in part.split() if w != "PRM")  # PRM charts fly the same coded legs.
        for text, kinds in PLATE_TYPES:
            if part == text or part.startswith(text + " "):
                rest = part[len(text):].split()
                variant = rest[0] if rest and re.fullmatch(r"[A-Z]", rest[0]) else letter
                for rwy in rwys:
                    keys.append((kinds, None if letter or heading else rwy, variant, heading))
                break
    return keys


def matches(apch, key, how):
    kinds, rwy, variant, heading = key
    kind = apch["route_type"]
    if rwy != apch["runway"] or heading != apch.get("course"):
        return False
    family = FAMILY.get(kind) is not None and FAMILY.get(kind) in {FAMILY.get(k) for k in kinds}
    if how == "exact":
        return kind in kinds and variant == apch["variant"]
    if how == "family":
        return family and variant == apch["variant"]
    return (kind in kinds or family) and (variant is None or apch["variant"] is None)


def match_plates(approaches, charts):
    """approaches: [approach dict]; charts: [(keys, chart)] at one airport.
    Returns ({approach index: (charts, how, copter)}, [charts no approach took])."""
    found, used = {}, set()
    for how in PASSES:
        for copter in (False, True):
            pool = [(keys, c) for keys, c in charts
                    if (c.get("procedure") or c.get("chart_name") or "").upper().startswith("COPTER") == copter]
            for i, apch in enumerate(approaches):
                if i in found:
                    continue
                hits = [c for keys, c in pool if any(matches(apch, k, how) for k in keys)]
                if hits:
                    found[i] = (hits, how, copter)
                    used.update(id(c) for c in hits)
    return found, [c for keys, c in charts if keys and id(c) not in used]


def airport_charts(entries):
    """IAP charts by airport ident (ICAO and FAA LID both): {code: [(keys, chart)]}."""
    by = {}
    for e in entries:
        if e.get("chart_code") != "IAP":
            continue
        keyed = (plate_keys(e.get("procedure") or e.get("chart_name") or ""), e)
        for code in {e.get("icao"), e.get("faa")} - {None}:
            by.setdefault(code, []).append(keyed)
    return by


def charts_at(by, airport):
    return by.get(airport.get("icao")) or by.get(airport.get("faa")) or []


def attach_plates(airports, cycle):
    """plate_files from the cycle's plate manifest (charts on disk). Returns a summary, or None without one."""
    manifest = dtpp.read_json(dtpp.plates / "faa" / cycle / "manifest.json")
    if not manifest:
        return None
    by = airport_charts(manifest.get("plates", []))
    summary = {"airports_with_plates": 0, "approaches_there": 0, "matched": 0, "by_pass": {},
               "unmatched_by_type": {}, "unmatched": [], "plates_unmatched": []}
    for ident, airport in airports.items():
        charts = charts_at(by, airport)
        if not charts:
            continue
        summary["airports_with_plates"] += 1
        found, unused = match_plates(airport["approaches"], charts)
        for i, apch in enumerate(airport["approaches"]):
            summary["approaches_there"] += 1
            if i not in found:
                summary["unmatched_by_type"][apch["type"]] = summary["unmatched_by_type"].get(apch["type"], 0) + 1
                summary["unmatched"].append(f"{ident} {apch['ident']}")
                continue
            hits, how, _ = found[i]
            apch["plate_files"] = list(dict.fromkeys(c["file"] for c in hits))
            summary["matched"] += 1
            summary["by_pass"][how] = summary["by_pass"].get(how, 0) + 1
        summary["plates_unmatched"] += [f"{ident} {c['chart_name']}" for c in unused if not c.get("continuation")]
    return summary


def attach_names(airports, cycle):
    """Chart names from the cycle's d-TPP metafile, for every approach whether its plate is here or not:
    plate_names, plate_match, copter. Returns a summary, or None when the metafile is not here."""
    path = dtpp.plates / "faa" / cycle / dtpp.METAFILE
    if not path.exists():
        return None
    _, charts = dtpp.parse_metafile(path)
    by = airport_charts([c for c in charts if c["continuation"] == 0])
    total, matched, by_pass, missing, examples, extra, extra_examples = 0, 0, {}, {}, {}, {}, {}
    for ident, airport in airports.items():
        found, unused = match_plates(airport["approaches"], charts_at(by, airport))
        for i, apch in enumerate(airport["approaches"]):
            total += 1
            if i not in found:
                missing[apch["type"]] = missing.get(apch["type"], 0) + 1
                examples.setdefault(apch["type"], []).append(f"{ident} {apch['ident']} ({apch['name']})")
                continue
            hits, how, copter = found[i]
            matched += 1
            by_pass[how] = by_pass.get(how, 0) + 1
            apch["plate_names"] = list(dict.fromkeys(c["procedure"] for c in hits))
            apch["plate_match"] = how
            if copter:
                apch["copter"] = True
        for c in unused:
            word = c["procedure"].split()[0]
            extra[word] = extra.get(word, 0) + 1
            extra_examples.setdefault(word, []).append(f"{ident} {c['procedure']}")
    return {"approaches": total, "matched": matched, "by_pass": by_pass,
            "copter": sum(1 for v in airports.values() for a in v["approaches"] if a.get("copter")),
            "unmatched_by_type": missing, "unmatched_examples": {k: v[:6] for k, v in examples.items()},
            "charts_without_coding": extra,
            "charts_without_coding_examples": {k: v[:4] for k, v in extra_examples.items()}}


# ---- Files -------------------------------------------------------------------------------------
def published_cycles(client):
    """[(cycle, start date, zip url)] from the FAA's CIFP page, oldest first."""
    status, _, body = client.get(CIFP_PAGE)
    if status != 200:
        raise SystemExit(f"the CIFP page answered HTTP {status}")
    found = {}
    for m in ZIP_LINK.finditer(body.decode("utf-8", "replace")):
        found[datetime.strptime(m[1], "%y%m%d").date()] = m[0]
    out = []
    for day in sorted(found):
        cycle = dtpp.airac(day)
        if cycle:
            out.append((cycle, day, found[day]))
        else:
            say(f"  ignoring {found[day]}: no AIRAC cycle starts {day}")
    if not out:
        raise SystemExit("the CIFP page lists no CIFP_<yymmdd>.zip; has it moved?")
    return out


def open_member(path):
    """FAACIFP18 from the zip, as a text stream. Nothing is extracted."""
    archive = zipfile.ZipFile(path)
    for member in archive.infolist():
        if "/" in member.filename or "\\" in member.filename or ".." in member.filename:
            archive.close()
            raise RuntimeError(f"{path.name}: refusing member {member.filename!r}")
    try:
        member = archive.getinfo(MEMBER)
    except KeyError:
        archive.close()
        raise RuntimeError(f"{path.name}: no {MEMBER} inside")
    if member.file_size > MAX_MEMBER:
        archive.close()
        raise RuntimeError(f"{path.name}: {MEMBER} is {member.file_size} bytes, more than {MAX_MEMBER}")
    return archive, io.TextIOWrapper(archive.open(member), encoding="ascii", errors="replace", newline="")


def selection(args):
    airports = {a.strip().upper() for a in (args.airports or "").split(",") if a.strip()}
    box = None
    if args.bbox:
        try:
            box = [float(v) for v in args.bbox.split(",")]
        except ValueError:
            box = []
        if len(box) != 4 or not (box[0] < box[2] and box[1] < box[3]):
            raise SystemExit("--bbox wants south,west,north,east in degrees, e.g. 46.9,-123.2,48.3,-121.8")

    def wanted(info):
        if airports and not ({info.get("ident"), info.get("icao"), info.get("faa")} & airports):
            return False
        if box:
            lat, lon = info.get("lat"), info.get("lon")
            return lat is not None and box[0] <= lat <= box[2] and box[1] <= lon <= box[3]
        return True

    return airports, box, wanted


def decode(path, cycle, start, url, args):
    """Reads one cycle's zip and returns (output dict, resolver, seconds)."""
    began = time.monotonic()
    archive, stream = open_member(path)
    try:
        data = read_records(stream)
    finally:
        stream.close()
        archive.close()
    if data.header.get("cycle") != cycle or data.header.get("effective") != start:
        raise RuntimeError(f"{path.name}: the header says cycle {data.header.get('cycle')} from "
                           f"{data.header.get('effective')}, not {cycle} from {start}")
    airports_wanted, box, wanted = selection(args)
    airports, resolver = build(data, wanted)
    for code in sorted(airports_wanted - {a for v in airports.values() for a in (v["ident"], v.get("faa"))}):
        say(f"  {code}: no approaches in this cycle")
    effective = datetime(start.year, start.month, start.day, 9, 1, tzinfo=timezone.utc)
    plates_summary = attach_plates(airports, cycle)
    names = attach_names(airports, cycle)
    legs = sum(len(a["final"]) + len(a["missed"]) + sum(len(t) for t in a["transitions"].values())
               for v in airports.values() for a in v["approaches"])
    unresolved = {k: n for k, n in resolver.unresolved.items() if k[0] in airports}
    out = {
        "format": FORMAT, "cycle": cycle, "effective": dtpp.stamp(effective),
        "expires": dtpp.stamp(effective + timedelta(days=28)), "source": url, "zip": path.name,
        "written": dtpp.stamp(dtpp.now()),
        "selection": {"airports": sorted(airports_wanted) or None, "bbox": box} if airports_wanted or box else None,
        "summary": {"airports": len(airports), "approaches": sum(len(v["approaches"]) for v in airports.values()),
                    "legs": legs, "unresolved": len(unresolved),
                    "unresolved_refs": [" ".join(k) for k in unresolved],
                    "misfiled_refs": [" ".join(k) for k in resolver.misfiled if k[0] in airports],
                    "records": data.records,
                    "bad_lines": data.bad_lines, "heliport_approach_records_skipped": data.heliport_approach_lines,
                    "plates": plates_summary, "names_vs_metafile": names},
        "airports": airports,
    }
    return out, unresolved, time.monotonic() - began


def sync(args):
    words = {"both": ["current", "next"]}.get(args.cycles, args.cycles.split(","))
    client = dtpp.Http(args.delay)
    with dtpp.Lock(folder_all / ".lock"):
        published = published_cycles(client)
        say("FAA CIFP cycles on the FAA's page: " + ", ".join(f"{c} from {d}" for c, d, _ in published))
        for cycle, start, url in dtpp.pick_cycles(published, words):
            if not isinstance(url, str):
                say(f"CIFP {cycle}: not on the FAA's page")
                continue
            name = url.rsplit("/", 1)[-1]
            if not ZIP_NAME.fullmatch(name):
                raise RuntimeError(f"unexpected zip name {name!r}")
            folder = folder_all / cycle
            path = folder / name
            status, answer, _ = client.get(url, method="HEAD")
            size = int(answer["content-length"]) if status == 200 and answer.get("content-length", "").isdigit() else None
            say(f"CIFP {cycle}, from {start}: {name}, {human(size) if size else f'size unknown (HTTP {status})'}")
            if size and size > MAX_ZIP:
                raise SystemExit(f"  {human(size)} is more than the {human(MAX_ZIP)} expected; stopping. "
                                 "Check the FAA's page before raising MAX_ZIP.")
            have = path.exists() and size is not None and path.stat().st_size == size
            if not have:
                if args.dry_run:
                    say(f"  would download {human(size) if size else name}")
                    continue
                folder.mkdir(parents=True, exist_ok=True)
                began = time.monotonic()
                got = client.download(url, path, size, MAX_ZIP, validator=answer.get("etag"))
                say(f"  downloaded {human(got)} in {time.monotonic() - began:.1f} s")
            else:
                say("  zip already here")
            out, unresolved, seconds = decode(path, cycle, start, url, args)
            report(out, unresolved, seconds)
            if args.dry_run:
                say("  dry run: nothing written")
                continue
            target = folder / "cifp.json"
            dtpp.write_json(target, out)
            s = out["summary"]
            say(f"  wrote {target.relative_to(root)}, {human(target.stat().st_size)}")
            say(f"status {cycle}: {s['approaches']:,} approaches at {s['airports']:,} airports, {s['legs']:,} legs, "
                f"{s['unresolved']} unresolved fixes"
                + (" (" + ", ".join(f"{a} {i} {sec}" for a, i, sec in list(unresolved)[:8]) + ")" if unresolved else ""))
    say(f"{client.requests} requests, {human(client.received)} received")
    return 0


def report(out, unresolved, seconds):
    s = out["summary"]
    say(f"  decoded {s['records']:,} records in {seconds:.1f} s: {s['approaches']:,} approaches at "
        f"{s['airports']:,} airports, {s['legs']:,} legs"
        + (f"; {s['bad_lines']} lines not 132 columns" if s["bad_lines"] else ""))
    if unresolved:
        say(f"  {len(unresolved)} unresolved fixes, e.g. " + ", ".join(f"{a} {i} ({sec or 'blank'})"
                                                                     for a, i, sec in list(unresolved)[:10]))
    if s["misfiled_refs"]:
        say(f"  {len(s['misfiled_refs'])} references found only under another section than the record names: "
            + ", ".join(s["misfiled_refs"][:10]))
    p = s["plates"]
    if p:
        say(f"  plates on disk: {p['matched']}/{p['approaches_there']} approaches at {p['airports_with_plates']} "
            f"airports have a plate {p['by_pass']}; unmatched {', '.join(p['unmatched']) or 'none'}")
        if p["plates_unmatched"]:
            say("  approach plates with no CIFP approach: " + "; ".join(p["plates_unmatched"]))
    n = s["names_vs_metafile"]
    if n:
        say(f"  names vs the d-TPP metafile: {n['matched']:,}/{n['approaches']:,} approaches named by a chart "
            f"{n['by_pass']}, {n['copter']} only by a COPTER chart; unmatched by type {n['unmatched_by_type']}")
        for kind, examples in n["unmatched_examples"].items():
            say(f"    {kind}: " + "; ".join(examples))
        say(f"  charts with no CIFP approach, by first word: {n['charts_without_coding']}")


# ---- Show --------------------------------------------------------------------------------------
def fmt_leg(x):
    parts = [f"{x['pt']:2}", f"{x.get('fix', ''):5}"]
    parts.append(f"{x['lat']:10.6f} {x['lon']:11.6f}" if "lat" in x else " " * 22)
    parts.append(f"{'/'.join(x.get('roles', [])):13}")
    bits = []
    if x.get("flyover"):
        bits.append("flyover")
    if "turn" in x:
        bits.append(f"turn {x['turn']}" + ("!" if x.get("turn_valid") else ""))
    if "course" in x:
        bits.append(f"crs {x['course']:05.1f}{'T' if x.get('course_true') else ''}")
    if "dist" in x:
        bits.append(f"{x['dist']:g} NM")
    if "time" in x:
        bits.append(f"{x['time']:g} min")
    if "alt_desc" in x:
        alts = "/".join(str(x[k]) for k in ("alt1", "alt2") if k in x)
        bits.append(f"alt {x['alt_desc']}{alts}")
    if "speed" in x:
        bits.append(f"spd {x['speed_desc']}{x['speed']}")
    if "vpa" in x:
        bits.append(f"vpa {x['vpa']:.2f}")
    if "navaid" in x:
        bits.append(f"nav {x['navaid']}" + (f" {x['theta']:05.1f}" if "theta" in x else "")
                    + (f"/{x['rho']:g}" if "rho" in x else ""))
    if "center" in x:
        bits.append(f"arc {x['center']} r {x.get('radius', 0):g}"
                    + (f" ({x['center_lat']:.6f} {x['center_lon']:.6f})" if "center_lat" in x else " (unresolved)"))
    if "rnp" in x:
        bits.append(f"rnp {x['rnp']:g}")
    if "trans_alt" in x:
        bits.append(f"TA {x['trans_alt']}")
    return "  ".join(parts) + "  " + ", ".join(bits)


def show(args):
    folder = folder_all
    cycles = sorted(p.name for p in folder.iterdir() if p.is_dir() and dtpp.CYCLE_NAME.fullmatch(p.name)) \
        if folder.exists() else []
    if args.cycle:
        cycle = args.cycle
    else:
        live = [c for c in cycles if dtpp.airac_start(c) <= dtpp.now().date()]
        cycle = (live or cycles or [None])[-1]
    data = dtpp.read_json(folder / cycle / "cifp.json") if cycle else None
    if not data:
        raise SystemExit(f"no cifp.json for cycle {cycle}; run cifp.py sync")
    code = args.airport.upper()
    airport = data["airports"].get(code) or next(
        (a for a in data["airports"].values() if code in (a.get("faa"), a.get("icao"))), None)
    if not airport:
        raise SystemExit(f"{code}: no approaches in cycle {cycle}")
    say(f"CIFP {cycle} ({data['effective']} to {data['expires']})")
    say(f"{airport['ident']} {airport.get('name', '')}  {airport['lat']:.6f} {airport['lon']:.6f}  elev "
        f"{airport.get('elev')} ft  var {airport.get('var')}  TA {airport.get('trans_alt')}")
    for rw, r in airport["runways"].items():
        say(f"  RWY {rw:4} {r.get('lat', 0):.6f} {r.get('lon', 0):.6f}  thr elev {r.get('elev')}  TCH {r.get('tch')}  "
            f"length {r.get('length')}  brg {r.get('bearing_mag')}M  displaced {r.get('displaced')}"
            + (f"  {r['ils']}" if r.get("ils") else ""))
    for m in airport.get("msa", []):
        say(f"  MSA {m['center']}{' ' + m['multiple_code'] if m.get('multiple_code') else ''} "
            f"{m.get('radius_nm')} NM ({'true' if m['true_bearings'] else 'magnetic'}): "
            + ", ".join(f"{s['from']:03d}-{s['to']:03d} {s['alt']}" for s in m["sectors"]))
    for ident, n in airport.get("navaids", {}).items():
        say(f"  navaid {ident}: " + ", ".join(f"{k} {v}" for k, v in n.items()))
    for a in airport["approaches"]:
        if args.ident and a["ident"] != args.ident.upper():
            continue
        say(f"\n{a['ident']}  {a['name']}  ({a['type']}, route {a['route_type']}, qual {a.get('qual')})")
        say("  plates: " + (", ".join(a["plate_files"]) or "none here"))
        for name, legs in a["transitions"].items():
            say(f"  transition {name}:")
            for x in legs:
                say("    " + fmt_leg(x))
        say("  final:")
        for x in a["final"]:
            say("    " + fmt_leg(x))
        say("  missed:")
        for x in a["missed"]:
            say("    " + fmt_leg(x))
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--delay", type=float, default=0.25, help="seconds between requests (0.25)")
    commands = parser.add_subparsers(dest="command", required=True)
    s = commands.add_parser("sync", help="fetch and decode CIFP cycles")
    s.add_argument("--cycles", default="both", help="current, next, both, or cycles such as 2612 (both)")
    s.add_argument("--airports", help="comma list of ICAO idents or FAA LIDs, e.g. KPAE,BFI")
    s.add_argument("--bbox", help="south,west,north,east in degrees")
    s.add_argument("--dry-run", action="store_true", help="fetch nothing but the page; decode a zip already here")
    w = commands.add_parser("show", help="print an airport's decoded approaches")
    w.add_argument("airport")
    w.add_argument("ident", nargs="?", help="one approach, e.g. I16RZ")
    w.add_argument("--cycle", help="cycle such as 2613 (the one in effect)")
    args = parser.parse_args()
    if args.delay < 0.1:
        parser.error("--delay below 0.1 s is not polite to the FAA's servers")
    return {"sync": sync, "show": show}[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
