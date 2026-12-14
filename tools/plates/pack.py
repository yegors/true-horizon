"""Pack the approaches for the panel's SD card: the coded legs from CIFP, joined to what was mined from the plates.

    python -I tools/plates/pack.py [--cifp-cycle 2612] [--faa-cycle 2612] [--cap-edition 2611] [--bbox S,W,N,E]

Reads, under .build/assets/plates/:
  cifp/<cycle>/cifp.json                    cifp.py: legs, runways, MSA of every US approach (public domain)
  approaches/faa/<cycle>/approaches.json    approaches.py: briefing, minimums, missed approach of FAA plates on disk
  approaches/nav-canada/<ed>/approaches.json approaches.py: the same from the NAV CANADA CAP plates
and, for what an approach's runway and airport are (width, lights, glide-slope lights, frequencies), what the
plates' airport sketch prints first, then the FAA's airport data (NASR, .build/assets/faa/nasr-<date>/APT_*.csv
and FRQ.csv) and OurAirports (.build/assets/ourairports: Canadian runways and frequencies, AWOS and ASOS).
Where two sources give the same figure the plate's is packed, and the disagreements are counted in the log and
listed in card/approach/crosscheck.json.

Writes .build/assets/plates/card/approach/approaches.bin, copied to the card as approach/approaches.bin. It is
rebuilt each cycle, like the other card data, and is not committed. The format is
firmware/panel/ApproachPack.h; the two change together.

A US approach has coded legs from CIFP and, where its plate was synced, the brief. A Canadian approach has the
brief and, where procedure.py placed every fix of its final with two readings that agree, coded legs read off
the plate (procedures/nav-canada/<edition>/): final, transitions and as much of the missed approach as is
placed. Where it did not, the approach is packed without legs and with what is missing, in words, for the
panel to show. Visual approaches are not packed.
"""
import argparse
import csv
import json
import math
import re
import struct
import sys
import time
from pathlib import Path

root = Path(__file__).resolve().parent.parent.parent
plates = root / ".build" / "assets" / "plates"
ourairports = root / ".build" / "assets" / "ourairports"
out_path = plates / "card" / "approach" / "approaches.bin"

MAGIC = b"GNCAPCH\0"
VERSION = 3
HEADER = struct.Struct("<8sIIII8s8s16s8x")          # 64
AIRPORT = struct.Struct("<8sffhBBIIBBh")             # 32
BLOCK = struct.Struct("<10HII")                      # 28
RUNWAY = struct.Struct("<4sffhHHHHBBHHhHHHBBBB")     # 40
APPROACH = struct.Struct("<8sHBBbBHHBbhhHBBHBBHHBBHHHH6sHHIIHHHHHHHH")  # 80
TRANSITION = struct.Struct("<6sHHBB")                # 12
LEG = struct.Struct("<ff6sBBhHhhBBhHHff")            # 40
MINIMUM = struct.Struct("<HBB4h4H")                  # 20
FREQUENCY = struct.Struct("<HHBBH")                  # 8
MSA = struct.Struct("<6sBBff4H4HB3x")                # 36
SIZES = {"header": 64, "airport": 32, "block": 28, "runway": 40, "approach": 80, "transition": 12, "leg": 40,
         "minimum": 20, "frequency": 8, "msa": 36}
for name, s in (("header", HEADER), ("airport", AIRPORT), ("block", BLOCK), ("runway", RUNWAY),
                ("approach", APPROACH), ("transition", TRANSITION), ("leg", LEG), ("minimum", MINIMUM),
                ("frequency", FREQUENCY), ("msa", MSA)):
    assert s.size == SIZES[name], (name, s.size)

PATH_TERMS = ("IF", "TF", "CF", "DF", "FA", "FC", "FD", "FM", "CA", "CD", "CI", "CR", "RF", "AF", "VA", "VD",
              "VI", "VM", "VR", "PI", "HA", "HF", "HM")
TYPES = {"ILS": 1, "LOC": 2, "LOC BC": 3, "RNAV (GPS)": 4, "RNAV (RNP)": 5, "VOR": 6, "VOR/DME": 7, "NDB": 8,
         "NDB/DME": 9, "LDA": 10, "SDF": 11, "GPS": 12, "GLS": 13, "TACAN": 14, "RNAV (GNSS)": 4}
KINDS = {"instrument": 0, "special": 1}
# Approach flags.
# Bit 1 was SYNTHETIC (pack version 2): a final the panel built from the course alone. Not packed since version 3.
CODED, _UNUSED, BRIEF, COPTER, AUTHORIZATION, VERTICAL, CIRCLING, CANADA = (1 << i for i in range(8))
# Leg roles.
IAF, IF_, FAF, MAP, MISSED_START, FLYOVER, TURN_LEFT, TURN_RIGHT = (1 << i for i in range(8))
NO_ALT = -32768
# Runway surfaces and lights (ApproachPack.h).
SURFACES = {"ASPH": 1, "ASP": 1, "BIT": 1, "CONC": 2, "CON": 2, "ASPH-CONC": 3, "CONC-ASPH": 3, "TURF": 4, "GRS": 4,
            "GRASS": 4, "GRVL": 5, "GRV": 5, "GRAVEL": 5, "DIRT": 6, "WATER": 7, "WAT": 7, "SNOW": 8, "ICE": 8}
EDGE = {"HIRL": 1, "MIRL": 2, "LIRL": 3, "HIGH": 1, "MED": 2, "LOW": 3}
REIL, TDZL, RCLS, PCL = 8, 16, 32, 64
# Kinds of frequency (CommKind).
OTHER_COMM, ATIS, CLEARANCE, GROUND, TOWER, APPROACH_CONTROL, DEPARTURE, CTAF, UNICOM, WEATHER, CENTRE, RADIO = range(12)
ALTERNATE_NA, ALTERNATE_NONSTANDARD, TAKEOFF_NONSTANDARD = 1, 2, 4
# chartFlags' top three bits: how many fixes before the final, not placed, are packed ahead of its legs.
UNPLACED_SHIFT, UNPLACED_MAX = 5, 7
NEEDS_BITS = {"GPS": 1, "GNSS": 1, "WAAS": 1, "LPV": 1, "RNP APCH": 1, "RNP APCH-GPS": 1, "RNAV 1-GPS": 1,
              "DME": 2, "VOR and DME": 2 | 16, "ADF": 4, "Dual ADF": 4, "RADAR": 8, "VOR": 16, "ILS": 32,
              "Localizer": 32, "LDA": 32, "SDF": 32, "RNP AR": 64, "RF": 128, "Baro-VNAV": 256, "TACAN": 512,
              "GBAS": 1024, "Helicopter only": 2048}


def say(*parts):
    print(*parts, flush=True)


def read_json(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def newest(folder, want=None):
    if want:
        return want if (folder / want).exists() else None
    cycles = sorted(p.name for p in folder.iterdir() if p.is_dir() and re.fullmatch(r"\d{4}", p.name)) \
        if folder.exists() else []
    return cycles[-1] if cycles else None


def current_cifp_cycle():
    """The cycle in force today, if its CIFP is on disk; else the newest on disk."""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    sys.dont_write_bytecode = True
    import datetime
    import plates as p  # noqa: E402 - beside this script
    today = datetime.datetime.now(datetime.timezone.utc).date()
    on_disk = sorted(c.name for c in (plates / "cifp").iterdir() if (c / "cifp.json").exists()) \
        if (plates / "cifp").exists() else []
    in_force = [c for c in on_disk if p.airac_start(c) <= today]
    return in_force[-1] if in_force else (on_disk[-1] if on_disk else None)


class Strings:
    """A block's string table: NUL-separated, offset 0 is the empty string, each text kept once."""

    def __init__(self):
        self.data = bytearray(b"\0")
        self.seen = {"": 0}

    def add(self, text):
        if not text:
            return 0
        text = re.sub(r"\s+", " ", str(text)).strip()
        if text in self.seen:
            return self.seen[text]
        encoded = text.encode("utf-8")[:1000]
        if len(self.data) + len(encoded) + 1 > 0xFFFF:
            return 0  # the table is full: the text is left out rather than the block broken
        offset = len(self.data)
        self.data += encoded + b"\0"
        self.seen[text] = offset
        return offset


def fixed(text, size):
    return (text or "").encode("ascii", "replace")[:size].ljust(size, b"\0")


def clamp(value, lo, hi):
    return max(lo, min(hi, value))


def i16(value, missing=NO_ALT):
    return missing if value is None else int(clamp(round(value), -32767, 32767))


def u16(value, scale=1, missing=0):
    return missing if value is None else int(clamp(round(value * scale), 0, 0xFFFF))


def course10(value):
    return -1 if value is None else int(round((value % 360) * 10)) % 3600


def frequency_khz(text):
    """Comm frequency as kHz above 100 MHz."""
    try:
        mhz = float(str(text).rstrip("*"))
    except ValueError:
        return 0
    return int(round((mhz - 100) * 1000)) if 108 <= mhz <= 137 else 0


def vis_code(entry):
    if entry.get("rvr"):
        return 0x8000 | int(clamp(round(entry["rvr"] / 100), 0, 0x7FFF))
    vis = entry.get("vis")
    return int(clamp(round(vis * 100), 0, 0x7FFF)) if isinstance(vis, (int, float)) else 0


def own_half(name, cifp_type):
    """One plate often charts two procedures: "ILS Z OR LOC Z RWY 16R". CIFP codes each on its own, so
    each takes its own half of the name: "ILS Z RWY 16R", "LOC Z RWY 16R". Unchanged when neither half
    starts with the coded type."""
    m = re.match(r"^(.+?) OR (.+?) (RWY \S+.*)$", name or "")
    if not m or not cifp_type:
        return name
    first = cifp_type.split()[0].upper().split("/")[0]
    for half in (m.group(1), m.group(2)):
        if half.split()[0].upper().split("/")[0] == first:
            return f"{half} {m.group(3)}"
    return name


def comm_kind(name):
    """What a frequency is for, from the plate's or the database's label."""
    n = (name or "").upper()
    for pattern, kind in ((r"\bD?-?ATIS\b", ATIS), (r"\bAWOS|\bASOS|\bAWIS", WEATHER), (r"\bCLNC|\bDEL\b|\bCLD\b|\bCD\b", CLEARANCE),
                          (r"\bGND\b|\bGROUND", GROUND), (r"\bTOWER|\bTWR\b|\bLCL\b", TOWER),
                          (r"\bAPP\b|\bAPCH|\bAPPROACH|\bARR\b|\bTERMINAL|\bTRML", APPROACH_CONTROL), (r"\bDEP\b", DEPARTURE),
                          (r"\bCTAF|\bATF\b|\bMF\b", CTAF), (r"\bUNICOM|\bUNIC\b", UNICOM),
                          (r"\bCENTER|\bCNTR\b|\bCTR\b", CENTRE), (r"\bRADIO|\bRDO\b|\bFSS\b|\bRCO\b|\bA/G\b", RADIO)):
        if re.search(pattern, n):
            return kind
    return OTHER_COMM


def needs_bits(needs):
    bits = 0
    for n in needs or []:
        bits |= NEEDS_BITS.get(n, 0)
        if re.match(r"RNP \d", n):
            bits |= 1
    return bits


# -------------------------------------------------------------------------------------- legs and text


# Words of a plate's navaid box that are not an ident.
NOT_IDENTS = {"DME", "ILS", "LOC", "VOR", "NDB", "GPS", "RWY", "CRS", "TAC", "ADF", "LDA", "SDF", "APP", "CAT", "MAP"}


def leg_record(leg, navaids):
    roles = 0
    for role in leg.get("roles") or []:
        roles |= {"IAF": IAF, "IF": IF_, "FACF": 0, "FAF": FAF, "MAP": MAP}.get(role, 0)
    desc = leg.get("desc") or ""
    if len(desc) > 2 and desc[2] == "M":
        roles |= MISSED_START
    if leg.get("flyover"):
        roles |= FLYOVER
    if leg.get("turn") == "L":
        roles |= TURN_LEFT
    elif leg.get("turn") == "R":
        roles |= TURN_RIGHT
    pt = PATH_TERMS.index(leg["pt"]) if leg.get("pt") in PATH_TERMS else 255
    length = leg.get("dist") if leg.get("dist") is not None else leg.get("time")
    center_lat = center_lon = float("nan")
    radius = 0
    if leg.get("pt") == "RF" and leg.get("center_lat") is not None:
        center_lat, center_lon, radius = leg["center_lat"], leg["center_lon"], leg.get("radius") or 0
    elif leg.get("pt") == "AF" and leg.get("navaid") in navaids:
        center_lat, center_lon = navaids[leg["navaid"]]["lat"], navaids[leg["navaid"]]["lon"]
        radius = leg.get("rho") or 0
    elif leg.get("pt") in ("HA", "HF", "HM") and leg.get("dist") is None and leg.get("time") is not None:
        radius = .01  # A timed hold: its length is minutes. The firmware reads radius100 == 1.
    course = leg.get("course")
    if course is None and leg.get("pt") == "RF":
        course = leg.get("start_course")
    return LEG.pack(
        leg["lat"] if leg.get("lat") is not None else float("nan"),
        leg["lon"] if leg.get("lon") is not None else float("nan"),
        fixed(leg.get("fix"), 6), pt, roles, course10(course), u16(length, 10),
        i16(leg.get("alt1")), i16(leg.get("alt2")), ord((leg.get("alt_desc") or "@")[0]),
        int(clamp(leg.get("speed") or 0, 0, 255)), int(round((leg.get("vpa") or 0) * 100)),
        u16(leg.get("rnp"), 1000), u16(radius, 100), center_lat, center_lon)


def altitude_words(leg):
    a1, a2, d = leg.get("alt1"), leg.get("alt2"), leg.get("alt_desc") or "@"
    if a1 is None:
        return ""
    if d == "+":
        return f"at or above {a1}"
    if d == "-":
        return f"at or below {a1}"
    if d == "B" and a2 is not None:
        return f"between {a2} and {a1}"
    return f"{a1}"


def coded_missed_text(missed):
    """The missed approach in words, from its coded legs, for a plate that was not synced."""
    parts = []
    for leg in missed:
        pt, fix, alt = leg.get("pt"), leg.get("fix"), altitude_words(leg)
        crs = f"{leg['course']:03.0f}°" if leg.get("course") is not None else ""
        turn = {"L": "left turn ", "R": "right turn "}.get(leg.get("turn") or "", "")
        if pt in ("CA", "VA", "FA"):
            parts.append(f"climb {('heading ' if pt == 'VA' else 'track ') + crs} to {alt}".strip())
        elif pt in ("VI", "CI"):
            parts.append(f"{turn}{'heading' if pt == 'VI' else 'track'} {crs} to intercept")
        elif pt == "DF":
            parts.append(f"{turn}direct {fix}" + (f", {alt}" if alt else ""))
        elif pt in ("CF", "TF"):
            parts.append(f"{turn}to {fix}" + (f" on {crs}" if crs and pt == "CF" else "") + (f", {alt}" if alt else ""))
        elif pt in ("HM", "HA", "HF"):
            parts.append(f"hold at {fix}" + (f", {turn.strip()}s" if turn else "") + (f", {alt}" if alt else ""))
        elif pt == "RF":
            parts.append(f"{turn}arc to {fix}")
        elif pt in ("VM", "FM", "VR", "CR", "VD", "CD"):
            parts.append(f"{turn}{'heading' if pt[0] == 'V' else 'track'} {crs}".strip())
    text = ", then ".join(p for p in parts if p)
    return (text[:1].upper() + text[1:] + ".") if text else ""


# -------------------------------------------------------------------------------------- plate briefs


def plate_index(records):
    """FAA plate records by chart file name."""
    by_file = {}
    for r in records:
        for f in r.get("files") or []:
            by_file[Path(f).name.upper()] = r
    return by_file


def plate_texts(record):
    """The missed approach and notes a pilot may be shown: (missed, notes). Text OCR read off a chart's
    outlines goes on the panel only when every word and figure of it checked out; the extractor lists the
    rest under ocr_doubts. A missed approach in doubt is withheld whole, never shown in part: half a
    procedure reads like a whole one. Notes are a list (NAV CANADA) or one text (FAA)."""
    doubts = record.get("ocr_doubts") or {}
    missed = None if "missed_approach" in doubts else record.get("missed_approach")
    notes = record.get("notes")
    if isinstance(notes, list):
        notes = " ".join(n for i, n in enumerate(notes) if f"notes.{i}" not in doubts) or None
    return missed, notes


def brief_fields(record):
    """What a plate adds to an approach, as packed values."""
    eq = record.get("equipment") or {}
    climb = (eq.get("climb_gradients") or [{}])[0]
    missed, notes = plate_texts(record)
    return {
        "missed": missed, "notes": notes,
        "needs": ", ".join(eq.get("needs") or []), "needs_bits": needs_bits(eq.get("needs")),
        "authorization": bool(eq.get("authorization_required")),
        "nav_ident": (record.get("nav_ident") or "").replace("-", ""),
        "nav_frequency": record.get("nav_frequency"), "waas": record.get("waas_channel"),
        "approach_id": record.get("approach_id"), "climb": climb.get("ft_per_nm"),
        "final_course": record.get("final_course"), "landing": record.get("landing_distance"),
        "tdze": record.get("tdze"), "elev": record.get("airport_elevation"),
        "gp": record.get("glidepath_angle") or record.get("descent_angle"), "tch": record.get("tch"),
        "cold": record.get("cold_temperature_limit_c"), "msa": record.get("safe_altitude_100nm"),
        "minimums": [m for m in record.get("minimums") or [] if m.get("by_category")],
        "frequencies": record.get("frequencies") or [],
        "fix": record.get("glidepath_fix") or record.get("minimum_altitude_fix"),
        "amendment": " ".join(v for v in (record.get("amendment"), record.get("amendment_date")) if v),
        "approach_lights": record.get("approach_lighting"),
        "chart_notes": " | ".join(record.get("chart_notes") or []),
        "faf_to_map": record.get("faf_to_map_nm"),
        "chart_flags": (ALTERNATE_NA if record.get("alternate_minimums") == "NA" else
                        ALTERNATE_NONSTANDARD if record.get("alternate_minimums") else 0) |
                       (TAKEOFF_NONSTANDARD if record.get("takeoff_minimums_nonstandard") else 0),
    }


def type_of(name):
    upper = name.upper()
    for label in ("RNAV (RNP)", "RNAV (GPS)", "RNAV (GNSS)", "LOC BC", "VOR/DME", "NDB/DME", "ILS", "LOC", "LDA",
                  "SDF", "VOR", "NDB", "GLS", "TACAN", "GPS"):
        if re.search(r"(?<![A-Z])" + re.escape(label) + r"(?![A-Z])", upper):
            return TYPES[label]
    return 0


# ---------------------------------------------------------------------------------------- blocks


class Block:
    def __init__(self):
        self.strings = Strings()
        self.runways, self.approaches, self.transitions, self.legs = [], [], [], []
        self.minimums, self.frequencies, self.msas, self.comms = [], [], [], []
        self.runway_index = {}
        self.name = 0

    def runway(self, name, lat, lon, elev, true10, mag10, length, displaced, tch, flags=0, extra=None):
        """flags bit 0: the position is the aerodrome's reference point, not the threshold (no survey on file).
        `extra`: what is known of the runway beside its geometry (width, landing distance, TDZE, lights)."""
        e = extra or {}
        self.runway_index[name] = len(self.runways)
        self.runways.append(RUNWAY.pack(
            fixed(name, 4), lat, lon, i16(elev, 0), true10 & 0xFFFF, mag10 & 0xFFFF, u16(length), u16(displaced),
            int(clamp(tch or 0, 0, 255)), flags, u16(e.get("width")), u16(e.get("landing")), i16(e.get("tdze")),
            self.strings.add(e.get("vgsi")), u16(e.get("vgsi_angle"), 100), self.strings.add(e.get("als")),
            int(clamp(e.get("vgsi_tch") or 0, 0, 255)), e.get("surface", 0), e.get("lights", 0), 0))

    def set_runway_tch(self, index, tch):
        raw = bytearray(self.runways[index])
        raw[22] = int(clamp(tch, 0, 255))
        self.runways[index] = bytes(raw)

    def add_comms(self, rows):
        """The airport's own frequencies: (kind, name, [MHz], part_time). One record per name, two frequencies."""
        for kind, name, freqs, part_time in rows[:24]:
            khz = [frequency_khz(f) for f in freqs]
            khz = [k for k in khz if k] + [0, 0]
            if khz[0]:
                self.comms.append(FREQUENCY.pack(self.strings.add(name), khz[0], 2 if part_time else 0, kind, khz[1]))

    def add_minimums(self, rows):
        first = len(self.minimums)
        for row in rows[:12]:
            alts, viss = [], []
            for cat in "ABCD":
                v = (row.get("by_category") or {}).get(cat)
                if not v:
                    alts.append(0); viss.append(0)
                elif v.get("na"):
                    alts.append(-1); viss.append(0)
                else:
                    alts.append(i16(v.get("alt"), 0)); viss.append(vis_code(v))
            kind = 0 if row.get("kind") == "DA" else 1
            self.minimums.append(MINIMUM.pack(self.strings.add(row.get("label")), kind, 0, *alts, *viss))
        return first, len(self.minimums) - first

    def add_frequencies(self, rows):
        first = len(self.frequencies)
        for row in rows[:12]:
            freqs = [frequency_khz(f) for f in row.get("freqs") or []]
            freqs = [f for f in freqs if f] + [0, 0]
            if not freqs[0]:
                continue
            flags = (1 if row.get("ctaf") else 0) | (2 if row.get("part_time") else 0)
            self.frequencies.append(FREQUENCY.pack(self.strings.add(row.get("name")), freqs[0], flags,
                                                   comm_kind(row.get("name")), freqs[1]))
        return first, len(self.frequencies) - first

    def add_legs(self, legs, navaids):
        first = len(self.legs)
        for leg in legs[:255]:
            self.legs.append(leg_record(leg, navaids))
        return first, len(self.legs) - first

    def approach(self, ident, name, type_, kind, runway, flags, brief, final=(), missed=(), transitions=None,
                 navaids=None, missed_text=None, unplaced=()):
        navaids = navaids or {}
        b = brief or {}
        # Fixes before the final that are not placed go just ahead of the final's legs, their count in the
        # top bits of chartFlags: a pack the firmware reads without them stays valid.
        unplaced = list(unplaced)[:UNPLACED_MAX] if final else []
        self.add_legs(unplaced, navaids)
        final_first, final_count = self.add_legs(list(final), navaids)
        _, missed_count = self.add_legs(list(missed), navaids)
        t_first = len(self.transitions)
        for t_name, t_legs in list((transitions or {}).items())[:20]:
            l_first, l_count = self.add_legs(t_legs, navaids)
            self.transitions.append(TRANSITION.pack(fixed(t_name, 6), l_first, len(self.approaches), l_count, 0))
        m_first, m_count = self.add_minimums(b.get("minimums") or [])
        f_first, f_count = self.add_frequencies(b.get("frequencies") or [])
        nav_freq = b.get("nav_frequency")
        try:
            nav_freq = float(nav_freq)
            nav_code = int(round(nav_freq * 100)) if 108 <= nav_freq <= 118 else int(round(nav_freq)) | 0x8000 \
                if 190 <= nav_freq <= 1750 else 0
        except (TypeError, ValueError):
            nav_code = 0
        cold = b.get("cold")
        chart_flags = (b.get("chart_flags") or 0) | len(unplaced) << UNPLACED_SHIFT
        if b.get("authorization"):
            flags |= AUTHORIZATION
        if b.get("gp"):
            flags |= VERTICAL
        self.approaches.append(APPROACH.pack(
            fixed(ident, 8), self.strings.add(name), type_, kind, runway, flags,
            u16(b.get("final_course"), 10, 0xFFFF) if b.get("final_course") is not None else 0xFFFF,
            u16(b.get("gp"), 100), int(clamp(b.get("tch") or 0, 0, 255)),
            int(clamp(cold, -100, 100)) if isinstance(cold, (int, float)) else 127,
            i16(b.get("tdze")), i16(b.get("elev")),
            final_first, final_count, missed_count, t_first, len(self.transitions) - t_first, m_count, m_first,
            f_first, f_count, chart_flags, self.strings.add(missed_text or b.get("missed")), self.strings.add(b.get("notes")),
            self.strings.add(b.get("needs")), nav_code, fixed(b.get("nav_ident"), 6),
            self.strings.add(b.get("approach_id")), u16(b.get("climb")),
            int(b.get("waas") or 0) if str(b.get("waas") or "").isdigit() else 0, b.get("needs_bits", 0),
            self.strings.add(f"{b['fix']['fix']} {b['fix']['alt']}" if b.get("fix") else ""),
            u16(b.get("landing")), u16(b.get("msa")), self.strings.add(b.get("missing")), self.strings.add(b.get("amendment")),
            self.strings.add(b.get("approach_lights")), self.strings.add(b.get("chart_notes")),
            u16(b.get("faf_to_map"), 10)))

    def pack(self):
        parts = [self.runways, self.approaches, self.transitions, self.legs, self.minimums, self.frequencies, self.msas,
                 self.comms]
        body = b"".join(b"".join(p) for p in parts)
        strings = bytes(self.strings.data)
        strings += b"\0" * (-len(strings) % 4)
        header = BLOCK.pack(len(self.runways), len(self.approaches), len(self.transitions), len(self.legs),
                            len(self.minimums), len(self.frequencies), len(self.msas), len(self.comms), self.name, 0,
                            BLOCK.size + len(body), len(self.strings.data))
        return header + body + strings


# ------------------------------------------------------------------------------- airports and runways

nasr_root = root / ".build" / "assets" / "faa"


def table(path, encoding="utf-8-sig"):
    with open(path, encoding=encoding, newline="") as f:
        yield from csv.DictReader(f)


def vgsi_name(code):
    """NASR's visual glide slope indicator code as pilots say it: P4L is "PAPI-4L"."""
    c = (code or "").strip().upper()
    if not c or c in ("N", "NONE"):
        return None
    m = re.fullmatch(r"P([24])([LR])", c)
    if m:
        return f"PAPI-{m[1]}{m[2]}"
    m = re.fullmatch(r"V(\d{1,2})([LR]?)", c)
    if m:
        return f"VASI-{m[1]}{m[2]}"
    m = re.fullmatch(r"S2([LR])", c)
    if m:
        return f"SAVASI-2{m[1]}"
    named = {"TRIL": "Tri-colour VASI L", "TRIR": "Tri-colour VASI R", "PSIL": "Pulsating VASI L",
             "PSIR": "Pulsating VASI R", "PNIL": "Pulsating VASI L", "PNIR": "Pulsating VASI R", "NSTD": "Non-standard",
             "PVT": "Private"}
    return named.get(c, c)


def als_name(code):
    c = (code or "").strip().upper().replace("ALSF-", "ALSF")
    return None if c in ("", "NONE", "N") else c


def number_or_none(text):
    try:
        return float(text)
    except (TypeError, ValueError):
        return None


def nasr(log):
    """The FAA's airport data (NASR 28-day subscription): runway ends with their lights and glide-slope lights, and
    each airport's frequencies, by FAA identifier."""
    folders = sorted(d for d in nasr_root.glob("nasr-*") if (d / "APT_RWY_END.csv").exists())
    if not folders:
        log("  no NASR on disk (.build/assets/faa/nasr-<date>): US runways get CIFP's figures only")
        return {"icao": {}, "names": {}, "runways": {}, "comms": {}, "folder": ""}
    folder = folders[-1]
    out = {"icao": {}, "names": {}, "runways": {}, "comms": {}, "folder": folder.name, "airports": {}}
    for r in table(folder / "APT_BASE.csv", "latin-1"):
        if r.get("ICAO_ID"):
            out["icao"][r["ICAO_ID"]] = r["ARPT_ID"]
        out["names"][r["ARPT_ID"]] = r["ARPT_NAME"]
        lat, lon = number_or_none(r.get("LAT_DECIMAL")), number_or_none(r.get("LONG_DECIMAL"))
        if lat is not None and lon is not None:
            var = number_or_none(r.get("MAG_VARN"))
            out["airports"][r["ARPT_ID"]] = {
                "lat": lat, "lon": lon, "elev": number_or_none(r.get("ELEV")), "icao": r.get("ICAO_ID") or None,
                "var": (-var if r.get("MAG_HEMIS") == "W" else var) if var is not None else None}
    sides = {(r["ARPT_ID"], r["RWY_ID"]): r for r in table(folder / "APT_RWY.csv", "latin-1")}
    for r in table(folder / "APT_RWY_END.csv", "latin-1"):
        side = sides.get((r["ARPT_ID"], r["RWY_ID"]), {})
        surface = (side.get("SURFACE_TYPE_CODE") or "").upper()
        lights = EDGE.get((side.get("RWY_LGT_CODE") or "").upper(), 0)
        lights |= REIL if r.get("RWY_END_LGTS_FLAG") == "Y" else 0
        lights |= TDZL if r.get("TDZ_LGT_AVBL_FLAG") == "Y" else 0
        lights |= RCLS if r.get("CNTRLN_LGTS_AVBL_FLAG") == "Y" else 0
        vgsi = vgsi_name(r.get("VGSI_CODE"))
        out["runways"].setdefault(r["ARPT_ID"], {})[r["RWY_END_ID"]] = {
            "width": number_or_none(side.get("RWY_WIDTH")), "length": number_or_none(side.get("RWY_LEN")),
            "surface": SURFACES.get(surface, SURFACES.get(surface.split("-")[0], 9 if surface else 0)),
            "lights": lights, "vgsi": vgsi,
            "vgsi_angle": number_or_none(r.get("VISUAL_GLIDE_PATH_ANGLE")) if vgsi else None,
            "vgsi_tch": number_or_none(r.get("THR_CROSSING_HGT")) if vgsi else None,
            "tdze": number_or_none(r.get("TDZ_ELEV")), "landing": number_or_none(r.get("LNDG_DIST_AVBL")),
            "als": als_name(r.get("APCH_LGT_SYSTEM_CODE")),
            # The surveyed end, for an airport CIFP does not code.
            "lat": number_or_none(r.get("LAT_DECIMAL")), "lon": number_or_none(r.get("LONG_DECIMAL")),
            "true": number_or_none(r.get("TRUE_ALIGNMENT")), "elev": number_or_none(r.get("RWY_END_ELEV")),
            "displaced": number_or_none(r.get("DISPLACED_THR_LEN")), "tch": number_or_none(r.get("THR_CROSSING_HGT"))}
    uses = ((r"D?-?ATIS", ATIS), (r"CD/[PS]", CLEARANCE), (r"GND/[PS]", GROUND), (r"LCL/[PS]", TOWER),
            (r"APCH/[PS]", APPROACH_CONTROL), (r"DEP/[PS]", DEPARTURE), (r"CTAF", CTAF), (r"UNICOM", UNICOM))
    for r in table(folder / "FRQ.csv", "latin-1"):
        if r.get("SERVICED_SITE_TYPE") != "AIRPORT" or not frequency_khz(r.get("FREQ")):
            continue
        use = (r.get("FREQ_USE") or "").upper()
        kind = next((k for pattern, k in uses if re.match(pattern + r"\b", use)), None)
        if kind is None:
            continue
        call = (r.get("TOWER_OR_COMM_CALL") or "").strip()
        approach_call = (r.get("PRIMARY_APPROACH_RADIO_CALL") or "").strip()
        name = {ATIS: "ATIS", CLEARANCE: "CLNC DEL", GROUND: "GND", TOWER: f"{call} TWR".strip(),
                APPROACH_CONTROL: f"{approach_call} APP".strip(), DEPARTURE: f"{approach_call} DEP".strip(),
                CTAF: "CTAF", UNICOM: "UNICOM"}[kind]
        sector = (r.get("SECTORIZATION") or "").strip()
        if sector and len(sector) <= 22 and kind in (TOWER, APPROACH_CONTROL, DEPARTURE):
            name += f" {sector}"
        hours = (r.get("TOWER_HRS") or "").strip()
        part_time = kind in (TOWER, GROUND, CLEARANCE) and bool(hours) and hours not in ("24", "0000-2359")
        out["comms"].setdefault(r["SERVICED_FACILITY"], []).append((kind, name, r["FREQ"], part_time))
    log(f"  NASR {folder.name}: {len(out['runways'])} airports with runways, {len(out['comms'])} with frequencies")
    return out


OURAIRPORTS_COMMS = {"ATIS": ATIS, "CLD": CLEARANCE, "CLNC": CLEARANCE, "GND": GROUND, "TWR": TOWER,
                     "ARR": APPROACH_CONTROL, "APP": APPROACH_CONTROL, "DEP": DEPARTURE, "ATF": CTAF, "CTAF": CTAF,
                     "MF": CTAF, "UNIC": UNICOM, "UNICOM": UNICOM, "AWOS": WEATHER, "ASOS": WEATHER, "AWIS": WEATHER,
                     "RDO": RADIO, "FSS": RADIO, "RCO": RADIO, "A/G": RADIO, "CNTR": CENTRE}


def ourairports_data():
    """OurAirports' names, runways and frequencies, by ICAO-style identifier."""
    out = {"names": {}, "comms": {}, "runways": {}}
    if (ourairports / "airports.csv").exists():
        for r in table(ourairports / "airports.csv"):
            out["names"][r["ident"]] = r["name"]
    if (ourairports / "airport-frequencies.csv").exists():
        for r in table(ourairports / "airport-frequencies.csv"):
            kind = OURAIRPORTS_COMMS.get(r["type"].upper())
            if kind is None or not frequency_khz(r["frequency_mhz"]):
                continue
            words = re.sub(r"\s+", " ", r["description"] or "").strip()
            # The description is a call sign ("Waterloo Tower, primary") or the type again; hours make it part-time.
            part_time = bool(re.search(r"\d{4}\s*-\s*\d{4}Z?|\d{2}Z to \d{2}Z", words))
            name = r["type"].upper() if not words or words.upper() == r["type"].upper() or part_time else words
            out["comms"].setdefault(r["airport_ident"], []).append((kind, name[:34], r["frequency_mhz"], part_time))
    if (ourairports / "runways.csv").exists():
        for r in table(ourairports / "runways.csv"):
            if r.get("closed") == "1":
                continue
            surface = (r.get("surface") or "").upper()
            for end in ("le", "he"):
                ident = (r.get(f"{end}_ident") or "").strip().upper()
                if ident:
                    out["runways"].setdefault(r["airport_ident"], {})[ident] = {
                        "width": number_or_none(r.get("width_ft")),
                        "surface": SURFACES.get(surface[:4], SURFACES.get(surface[:3], 9 if surface else 0)),
                        "lights": 4 if r.get("lighted") == "1" else 0}
    return out


COMM_ORDER = (ATIS, WEATHER, CLEARANCE, GROUND, TOWER, CTAF, APPROACH_CONTROL, DEPARTURE, UNICOM, RADIO, CENTRE,
              OTHER_COMM)


def merged_comms(rows):
    """Frequencies by kind and name, two to a record, in the order a pilot uses them on arrival: ATIS first."""
    grouped = {}
    for kind, name, freq, part_time in rows:
        key = (kind, name)
        if key not in grouped:
            grouped[key] = [kind, name, [], part_time]
        if freq not in grouped[key][2]:
            grouped[key][2].append(freq)
    out = []
    for kind, name, freqs, part_time in sorted(grouped.values(), key=lambda g: COMM_ORDER.index(g[0])):
        for i in range(0, len(freqs), 2):
            out.append((kind, name, freqs[i:i + 2], part_time))
    return out


def title_name(name):
    """NASR's capitals as a name: "SEATTLE PAINE FLD INTL" is "Seattle Paine Fld Intl"."""
    return " ".join(w if w in ("INTL", "RGNL", "MUNI") else w.capitalize() for w in (name or "").split()).replace(
        "INTL", "Intl").replace("RGNL", "Rgnl").replace("MUNI", "Muni")


class CrossCheck:
    """Where the plate and a database give the same figure: how often they agree, and each disagreement."""

    def __init__(self):
        self.compared, self.disagreed, self.rows = {}, {}, []

    def __call__(self, field, airport, what, plate, other, agree):
        if plate is None or other is None:
            return
        self.compared[field] = self.compared.get(field, 0) + 1
        if not agree:
            self.disagreed[field] = self.disagreed.get(field, 0) + 1
            self.rows.append({"field": field, "airport": airport, "what": what, "plate": plate, "other": other})

    def summary(self):
        return ", ".join(f"{f} {self.compared[f] - self.disagreed.get(f, 0)}/{self.compared[f]}"
                         for f in sorted(self.compared))


crosscheck = CrossCheck()


def plate_runway_facts(plates_by_runway, airport_plates, ident):
    """What the plates print about each runway end: lights from the airport sketch (the same on every plate of
    the airport), and from each approach's strip its landing distance, TDZE, approach lights and the VGSI angle
    a "not coincident" note gives."""
    facts = {}
    for plate in airport_plates:
        for row in plate.get("runway_lights") or []:
            bits = {"HIRL": 1, "MIRL": 2, "LIRL": 3, "REIL": REIL, "TDZL": TDZL, "RCLS": RCLS}[row["lights"]]
            for end in row["runways"]:
                f = facts.setdefault(end, {})
                if bits < 8:
                    f["edge"] = bits
                else:
                    f["bits"] = f.get("bits", 0) | bits
                if row.get("pilot_controlled"):
                    f["bits"] = f.get("bits", 0) | PCL
    for end, plate in plates_by_runway.items():
        f = facts.setdefault(end, {})
        for key, field in (("landing", "landing_distance"), ("tdze", "tdze"), ("als", "approach_lighting")):
            if plate.get(field) is not None and key not in f:
                f[key] = plate[field]
        for note in plate.get("chart_notes") or []:
            m = re.search(r"VGSI\s+Angle\s+([\d.]+)/TCH\s+(\d+)", note)
            if m and "vgsi_angle" not in f:
                f["vgsi_angle"], f["vgsi_tch"] = float(m[1]), int(m[2])
    if "all" in facts:  # "HIRL all Rwys"
        every = facts.pop("all")
        for end in set(facts) | set(plates_by_runway):
            f = facts.setdefault(end, {})
            f.setdefault("edge", every.get("edge", 0))
            f["bits"] = f.get("bits", 0) | every.get("bits", 0)
    return facts


def runway_extra(ident, end, plate, nasr_end, cifp_end, other=None):
    """One runway end's facts, the plate's first. Disagreements with NASR are counted."""
    p, n, c, o = plate or {}, nasr_end or {}, cifp_end or {}, other or {}
    edge = p.get("edge") or n.get("lights", 0) & 7 or o.get("lights", 0)
    bits = (p.get("bits", 0) if p else 0) | (n.get("lights", 0) & ~7 & ~PCL if not p.get("bits") else 0)
    where = f"{ident} {end}"
    crosscheck("tdze", ident, where, p.get("tdze"), n.get("tdze"),
               p.get("tdze") is None or n.get("tdze") is None or abs(p["tdze"] - n["tdze"]) <= 2)
    crosscheck("landing distance", ident, where, p.get("landing"), n.get("landing"),
               p.get("landing") is None or n.get("landing") is None or abs(p["landing"] - n["landing"]) <= 10)
    crosscheck("approach lights", ident, where, als_name(p.get("als")), n.get("als"),
               als_name(p.get("als")) == n.get("als"))
    if p.get("edge") and n.get("lights", 0) & 7:
        crosscheck("edge lights", ident, where, p["edge"], n["lights"] & 7, p["edge"] == n["lights"] & 7)
    return {"width": c.get("width") or n.get("width") or o.get("width"),
            "landing": p.get("landing") or n.get("landing"),
            "tdze": p.get("tdze") if p.get("tdze") is not None else n.get("tdze"),
            "vgsi": n.get("vgsi"), "vgsi_angle": p.get("vgsi_angle") or n.get("vgsi_angle"),
            "vgsi_tch": p.get("vgsi_tch") or n.get("vgsi_tch"),
            "als": als_name(p.get("als")) or n.get("als"),
            "surface": n.get("surface") or o.get("surface", 0),
            "lights": (edge or 0) | bits}


def final_distance(final):
    """The coded distance from the final approach fix to the missed approach point, NM."""
    total, counting = 0.0, False
    for leg in final:
        roles = leg.get("roles") or []
        if counting and leg.get("dist") is not None:
            total += leg["dist"]
        if "FAF" in roles:
            counting = True
        if "MAP" in roles:
            return total if counting else None
    return None


# --------------------------------------------------------------------------------------------- US


def plate_of(ap, by_file):
    """The plate an approach was charted on: the ordinary one before an SA CAT or CAT II/III plate."""
    candidates = [by_file.get(Path(f).name.upper()) for f in ap.get("plate_files") or []]
    candidates = [c for c in candidates if c]
    return sorted(candidates, key=lambda c: c["kind"] != "instrument")[0] if candidates else None


def us_airports(cifp, faa_records, box, log, only=None):
    by_file = plate_index(faa_records)
    out, briefed = [], 0
    faa_data, open_data = nasr(log), ourairports_data()
    for ident, a in sorted(cifp["airports"].items()):
        if box and not (box[0] <= a["lat"] <= box[2] and box[1] <= a["lon"] <= box[3]):
            continue
        if only and ident not in only and (a.get("icao") or "") not in only:
            continue
        if not a.get("approaches"):
            continue
        block = Block()
        faa_id = a.get("faa") or faa_data["icao"].get(ident) or ident
        plates_of = {ap["ident"]: plate_of(ap, by_file) for ap in a["approaches"]}
        airport_plates = [pl for pl in plates_of.values() if pl]
        # Per runway end, the plate of its approach that says most: the ordinary instrument plate, ILS first.
        by_runway = {}
        for ap in a["approaches"]:
            pl = plates_of[ap["ident"]]
            if pl and ap.get("runway") and (ap["runway"] not in by_runway or ap.get("type") == "ILS"):
                by_runway[ap["runway"]] = pl
        facts = plate_runway_facts(by_runway, airport_plates, ident)
        nasr_ends = faa_data["runways"].get(faa_id, {})
        open_ends = open_data["runways"].get(ident, {})
        block.name = block.strings.add(open_data["names"].get(ident) or title_name(faa_data["names"].get(faa_id))
                                       or title_name(a.get("name")))
        for name, r in sorted(a.get("runways", {}).items()):
            var = a.get("var") or 0
            mag = r.get("bearing_mag")
            extra = runway_extra(ident, name, facts.get(name), nasr_ends.get(name), r, open_ends.get(name))
            block.runway(name, r["lat"], r["lon"], r.get("elev"), course10((mag or 0) + var) if mag is not None else -1,
                         course10(mag), r.get("length"), r.get("displaced"), r.get("tch"), extra=extra)
        comms = list(faa_data["comms"].get(faa_id, []))
        if not comms:
            comms = [c for c in open_data["comms"].get(ident, []) if c[0] != CENTRE]
        comms += [c for c in open_data["comms"].get(ident, []) if c[0] == WEATHER]
        block.add_comms(merged_comms(comms))
        for m in a.get("msa") or []:
            sectors = (m.get("sectors") or [])[:4]
            bounds = [int(s["from"]) for s in sectors] + [0] * (4 - len(sectors))
            alts = [int(s["alt"]) for s in sectors] + [0] * (4 - len(sectors))
            block.msas.append(MSA.pack(fixed(m.get("center"), 6), int(clamp(m.get("radius_nm") or 25, 0, 255)),
                                       len(sectors), m.get("lat") or float("nan"), m.get("lon") or float("nan"),
                                       *bounds, *alts, 1 if m.get("true_bearings") else 0))
        for ap in a["approaches"]:
            plate = plates_of[ap["ident"]]
            name = (plate or {}).get("name") or ap.get("name") or ap["ident"]  # the plate's: "ILS Z OR LOC Z RWY 16R"
            name = own_half(name, ap.get("type"))
            kind = (plate or {}).get("kind", "instrument")
            if kind == "visual":
                continue
            flags = CODED | (BRIEF if plate else 0) | (COPTER if ap.get("copter") else 0)
            if ap.get("type") == "RNAV (RNP)" or ap.get("route_type") == "H":
                flags |= AUTHORIZATION
            runway = block.runway_index.get(ap.get("runway"), -1)
            if runway < 0:
                flags |= CIRCLING
            # What CIFP itself knows. It briefs an approach whose plate is not on disk, and fills in what a
            # plate did not give (a military chart's layout is not read for its missed approach or minimums).
            rw = a.get("runways", {}).get(ap.get("runway")) or {}
            faf = next((l for l in ap["final"] if "FAF" in (l.get("roles") or [])), None)
            vpa = next((l.get("vpa") for l in ap["final"] if l.get("vpa")), None)
            ils = a.get("navaids", {}).get(rw.get("ils") or "", {})
            coded = {"final_course": next((l.get("course") for l in ap["final"] if l.get("course") is not None), None),
                     # CIFP's runway elevation is the threshold's: the touchdown zone's comes from NASR first.
                     "tdze": (nasr_ends.get(ap.get("runway")) or {}).get("tdze") or rw.get("elev"), "elev": a.get("elev"),
                     "gp": abs(vpa) if vpa else ils.get("gs_angle"), "tch": rw.get("tch") or ils.get("tch"),
                     "nav_ident": rw.get("ils") if ap.get("type") in ("ILS", "LOC", "LOC BC") else None,
                     "nav_frequency": ils.get("freq"),
                     "fix": {"fix": faf["fix"], "alt": faf["alt1"]} if faf and faf.get("alt1") else None}
            brief = brief_fields(plate) if plate else {}
            if plate:
                briefed += 1
                where = f"{ident} {name}"
                coded_map = final_distance(ap["final"])
                crosscheck("FAF to MAP", ident, where, brief.get("faf_to_map"), coded_map and round(coded_map, 1),
                           brief.get("faf_to_map") is None or coded_map is None or
                           abs(brief["faf_to_map"] - coded_map) <= .15)
                crosscheck("final course", ident, where, plate.get("final_course"), coded["final_course"],
                           plate.get("final_course") is None or coded["final_course"] is None or
                           abs((plate["final_course"] - coded["final_course"] + 180) % 360 - 180) <= 1.5)

            if brief.get("nav_ident") in NOT_IDENTS:  # A word of the strip read as an ident: "LOC/DME" as "DME".
                brief["nav_ident"] = None
            if coded["nav_ident"]:  # The localizer's ident as CIFP codes it, over the plate's reading.
                if plate:
                    crosscheck("navaid ident", ident, where, brief.get("nav_ident"), coded["nav_ident"],
                               brief.get("nav_ident") in (None, coded["nav_ident"].replace("-", "")))
                brief["nav_ident"] = coded["nav_ident"].replace("-", "")
            for key, value in coded.items():
                if brief.get(key) is None:
                    brief[key] = value
            # The path the panel flies comes from the coded procedure: its final course, and a vertical path
            # only where CIFP codes one (or the ILS glideslope). A plate's "descent angle" can be a visual
            # segment's, steeper than any path to fly.
            if coded["final_course"] is not None:
                brief["final_course"] = coded["final_course"]
            brief["gp"] = coded["gp"]
            block.approach(ap["ident"], name, TYPES.get(ap.get("type"), type_of(name)), KINDS.get(kind, 1), runway,
                           flags, brief, ap["final"], ap["missed"], ap.get("transitions"), a.get("navaids"),
                           None if brief.get("missed") else coded_missed_text(ap["missed"]))
        if not block.approaches:
            continue
        out.append((ident, a["lat"], a["lon"], a.get("elev"), round((a.get("var") or 0) * 10), 1 | (2 if any(
            True for _ in block.approaches) else 0), block))
    log(f"  US: {len(out)} airports, {sum(len(b.approaches) for *_, b in out)} approaches, {briefed} with a plate brief")
    out += plates_not_coded(cifp, faa_records, out, faa_data, open_data, box, log, only)
    return out


# The plates CIFP does not code, and why: each is packed with its brief, without legs.
NOT_CODED = ((r"^HI-", "a high-altitude (HI) chart, not coded in CIFP"),
             (r"COPTER", "a helicopter procedure, not coded in CIFP"),
             (r"VISUAL", "a charted visual procedure: no instrument legs to code"),
             (r"\bCAT II|\bSA CAT", "a CAT II/III or SA CAT chart, not coded in CIFP"),
             (r"\bPRM\b", "a PRM procedure, not coded in CIFP"),
             (r"\bTACAN\b", "a TACAN (military) procedure, not coded in CIFP"))
# Pages in the d-TPP that are instructions, not approaches: PRM's attention-all-users pages.
INSTRUCTIONS = re.compile(r"\bAAUP\b|ATTENTION ALL USERS")
not_flown = []  # (country, airport, approach, reason): every approach packed without a path, for the report.


def plates_not_coded(cifp, faa_records, out, faa_data, open_data, box, log, only=None):
    """Every plate of the d-TPP with no CIFP approach to it, as a brief without legs: at its airport's block where
    CIFP has the airport, else in a block of its own from NASR's airport and runway ends."""
    used = {Path(f).name.upper() for a in cifp["airports"].values() for ap in a["approaches"]
            for f in ap.get("plate_files") or []}
    blocks = {o[0]: o[6] for o in out}
    faa_of = {}
    for ident, a in cifp["airports"].items():
        faa_of[a.get("faa") or faa_data["icao"].get(ident) or ident] = ident
    new, added, pages, nowhere = [], 0, 0, []
    for r in faa_records:
        files = [Path(f).name.upper() for f in r.get("files") or []]
        if not files or set(files) & used:
            continue
        name, kind = r["name"], r.get("kind") or "instrument"
        if INSTRUCTIONS.search(name.upper()):
            pages += 1  # A page of instructions (PRM attention-all-users), not an approach.
            continue
        # A chart in the Department of Defense layout (military fields, HI- procedures) is not read for its
        # minimums, course or missed approach; it is still an approach, and goes in with what is known of it.
        unread = kind != "visual" and not (r.get("minimums") or r.get("final_course") is not None
                                           or r.get("missed_approach"))
        faa_id = r.get("faa") or faa_data["icao"].get(r.get("icao") or "") or r.get("icao")
        ident = faa_of.get(faa_id) or r.get("icao") or (faa_data["airports"].get(faa_id) or {}).get("icao") or faa_id
        if only and ident not in only and faa_id not in only:
            continue
        upper = name.upper()
        why = next((w for pattern, w in NOT_CODED if re.search(pattern, upper)), None)
        if ident not in blocks:
            ap = faa_data["airports"].get(faa_id)
            if not ap:
                nowhere.append((ident, name))
                continue
            if box and not (box[0] <= ap["lat"] <= box[2] and box[1] <= ap["lon"] <= box[3]):
                continue
            block = Block()
            block.name = block.strings.add(open_data["names"].get(ident) or title_name(faa_data["names"].get(faa_id)))
            for rw_name, e in sorted(faa_data["runways"].get(faa_id, {}).items()):
                if e.get("lat") is None or e.get("lon") is None:
                    continue
                true = e.get("true")
                block.runway(rw_name[:4], e["lat"], e["lon"], e.get("tdze") or e.get("elev") or ap["elev"],
                             course10(true) if true is not None else -1, -1, e.get("length"), e.get("displaced") or 0,
                             e.get("tch") or 0, extra=runway_extra(ident, rw_name, None, e, None,
                                                                   open_data["runways"].get(ident, {}).get(rw_name)))
            comms = list(faa_data["comms"].get(faa_id, [])) or [c for c in open_data["comms"].get(ident, []) if c[0] != CENTRE]
            block.add_comms(merged_comms(comms))
            blocks[ident] = block
            new.append((ident, ap["lat"], ap["lon"], ap["elev"], round((ap.get("var") or 0) * 10), 1, block))
        block = blocks[ident]
        why = why or ("its airport is not in CIFP" if ident not in cifp["airports"] else f"not coded in CIFP")
        if unread:
            why = f"{why}; a military-layout chart whose minimums, course and missed approach are not read"
        flags = BRIEF | (COPTER if "COPTER" in upper else 0)
        if re.search(r"\bCAT II|\bSA CAT|RNAV \(RNP\)", upper):
            flags |= AUTHORIZATION
        runway = -1
        for rw in r.get("runways") or []:
            runway = block.runway_index.get(rw.upper(), runway)
        if runway < 0:
            flags |= CIRCLING
        brief = brief_fields(r)
        if brief.get("nav_ident") in NOT_IDENTS:
            brief["nav_ident"] = None
        brief["missing"] = why
        block.approach(Path(files[0]).stem[:8], name, type_of(name), KINDS.get(kind, 1), runway, flags, brief)
        not_flown.append(("US", ident, name, why))
        added += 1
    log(f"  US plates CIFP does not code: {added} packed with their brief and no legs ({len(new)} airports CIFP does "
        f"not have); {pages} instruction pages left out; {len(nowhere)} at airports NASR does not place"
        + (f": {', '.join(f'{a} {n}' for a, n in nowhere[:12])}" if nowhere else ""))
    for a, n in nowhere:
        not_flown.append(("US", a, n, "not packed: NASR has no position for the airport"))
    return new


# ----------------------------------------------------------------------------------------- Canada


def canadian_runways():
    """OurAirports runway ends of Canadian aerodromes, by ICAO ident and runway ident."""
    ends = {}
    path = ourairports / "runways.csv"
    if not path.exists():
        return ends
    with open(path, encoding="utf-8-sig", newline="") as f:
        for r in csv.DictReader(f):
            ident = r["airport_ident"]
            if not re.fullmatch(r"C[A-Z0-9]{3}", ident) or r.get("closed") == "1":
                continue
            for near, far in (("le", "he"), ("he", "le")):
                end = r[f"{near}_ident"].strip().upper()
                if end and not r[f"{near}_latitude_deg"]:  # surveyed ends unknown: length and elevation only
                    elev = r.get(f"{near}_elevation_ft")
                    ends.setdefault(ident, {}).setdefault(end, {
                        "lat": None, "lon": None, "true": None, "elev": int(float(elev)) if elev else None,
                        "length": int(float(r["length_ft"])) if r.get("length_ft") else None, "displaced": 0})
                    continue
                try:
                    lat, lon = float(r[f"{near}_latitude_deg"]), float(r[f"{near}_longitude_deg"])
                    lat2, lon2 = float(r[f"{far}_latitude_deg"]), float(r[f"{far}_longitude_deg"])
                except ValueError:
                    continue
                y = math.sin(math.radians(lon2 - lon)) * math.cos(math.radians(lat2))
                x = (math.cos(math.radians(lat)) * math.sin(math.radians(lat2)) -
                     math.sin(math.radians(lat)) * math.cos(math.radians(lat2)) * math.cos(math.radians(lon2 - lon)))
                true = math.degrees(math.atan2(y, x)) % 360
                elev = r.get(f"{near}_elevation_ft")
                ends.setdefault(ident, {})[r[f"{near}_ident"].strip().upper()] = {
                    "lat": lat, "lon": lon, "true": true, "elev": int(float(elev)) if elev else None,
                    "length": int(float(r["length_ft"])) if r.get("length_ft") else None,
                    "displaced": int(float(r[f"{near}_displaced_threshold_ft"] or 0))}
    # Runway ends measured off NAV CANADA's aerodrome charts (aerodrome.py) come first, where they passed the
    # chart's own length check: the panel's runway and the procedure's threshold are then one and the same.
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import aerodrome  # noqa: E402 - beside this script
    for ident, chart in aerodrome.chart_ends().items():
        for name, c in chart.items():
            oa = ends.get(ident, {}).get(name) or {}
            ends.setdefault(ident, {})[name] = {
                "lat": c["end_lat"], "lon": c["end_lon"], "true": c["true"], "elev": oa.get("elev"),
                "length": c.get("runway_length_ft") or oa.get("length"), "displaced": int(round(c["displaced_ft"]))}
    # OpenStreetMap's (osm.py), for a runway neither gives, where its way passes the chart's length check: the
    # same end procedure.py takes as the threshold. © OpenStreetMap contributors, ODbL.
    import osm  # noqa: E402 - beside this script
    for ident, got in osm.ends(references=osm.references()).items():
        for name, o in got.items():
            have = ends.get(ident, {}).get(name) or {}
            if o["used"] and have.get("lat") is None:
                ends.setdefault(ident, {})[name] = {
                    "lat": o["end_lat"], "lon": o["end_lon"], "true": o["true"], "elev": have.get("elev"),
                    "length": o["printed_ft"], "displaced": int(round(o["displaced_ft"]))}
    return ends


def procedure_records(edition):
    """The CAP procedure records procedure.py wrote, by (ICAO, approach name)."""
    folder = plates / "procedures" / "nav-canada" / edition
    index = folder / "procedures.json"
    if not index.exists():
        return None
    out = {}
    for item in read_json(index)["procedures"]:
        out[(item["icao"], item["name"])] = read_json(folder / item["file"])
    return out


def canada_airports(cap_records, box, log, only=None, procedures=None):
    ends = canadian_runways()
    open_data = ourairports_data()
    positions = {}
    path = ourairports / "airports.csv"
    if path.exists():
        with open(path, encoding="utf-8-sig", newline="") as f:
            for r in csv.DictReader(f):
                if r["ident"].startswith("C"):
                    positions[r["ident"]] = (float(r["latitude_deg"]), float(r["longitude_deg"]),
                                             int(float(r["elevation_ft"])) if r.get("elevation_ft") else None)
    by_airport = {}
    for r in cap_records:
        if only and r["icao"] not in only:
            continue
        if r["kind"] == "visual":
            continue
        if not (r.get("minimums") or r.get("final_course") is not None or r.get("missed_approach")):
            continue  # a page of instructions ("EoR user instructions"), not an approach to fly
        by_airport.setdefault(r["icao"], []).append(r)
    out, coded_count, no_runway, estimated_total = [], 0, 0, 0
    withheld_count = 0
    for ident, records in sorted(by_airport.items()):
        if ident not in positions:
            # Not in OurAirports: the aerodrome reference point and elevation its own plates print.
            arp = next((r["reference_point"] for r in records if r.get("reference_point")), None)
            if not arp:
                log(f"  {ident}: no position in airports.csv or on its plates, left out")
                continue
            sys.path.insert(0, str(Path(__file__).resolve().parent))
            import planview  # noqa: E402 - beside this script
            positions[ident] = (planview.dms(arp[0]), planview.dms(arp[1]),
                                next((r["airport_elevation"] for r in records if r.get("airport_elevation")), None))
            open_data["names"].setdefault(ident, next((r.get("airport") for r in records if r.get("airport")), None))
            log(f"  {ident}: not in airports.csv, placed at the reference point its plates print")
        lat, lon, elev = positions[ident]
        if box and not (box[0] <= lat <= box[2] and box[1] <= lon <= box[3]):
            continue
        block = Block()
        block.name = block.strings.add(open_data["names"].get(ident))
        estimated = 0
        by_runway = {}
        for r in records:
            for rw in r.get("runways") or []:
                by_runway.setdefault(rw.upper(), r)
        facts = plate_runway_facts(by_runway, [], ident)
        for name, e in sorted(ends.get(ident, {}).items()):
            extra = runway_extra(ident, name, facts.get(name), None, None, open_data["runways"].get(ident, {}).get(name))
            if e["lat"] is None:
                estimated += 1
                block.runway(name[:4], lat, lon, e["elev"] if e["elev"] is not None else elev, -1, -1, e["length"],
                             0, 0, flags=1, extra=extra)
            else:
                block.runway(name[:4], e["lat"], e["lon"], e["elev"], course10(e["true"]), -1, e["length"],
                             e["displaced"], 0, extra=extra)
        block.add_comms(merged_comms(open_data["comms"].get(ident, [])))
        estimated_total += estimated
        for r in records:
            brief = brief_fields(r)
            name = r["name"]
            runway = -1
            for rw in r.get("runways") or []:
                runway = block.runway_index.get(rw.upper(), runway)
            flags = BRIEF | CANADA | (COPTER if "COPTER" in name.upper() else 0)
            if "RNAV (RNP)" in name.upper():  # Canada's RNAV (RNP) plates are RNP AR: flown, and said so.
                flags |= AUTHORIZATION
            if runway < 0:
                flags |= CIRCLING
                no_runway += 1
            if runway >= 0 and brief.get("tch"):
                block.set_runway_tch(runway, brief["tch"])
            # The procedure read off the plate (procedure.py): coded legs where every fix of the final is
            # placed, else none, and what is missing in words.
            proc = (procedures or {}).get((ident, name))
            final, missed, transitions, missing, unplaced = cap_coded(proc) if proc else \
                ([], [], {}, ["the plate was not read"], [])
            if final:
                flags |= CODED
                coded_count += 1
                if proc.get("glidepath", {}).get("tch") and runway >= 0:
                    block.set_runway_tch(runway, proc["glidepath"]["tch"])
            else:
                withheld_count += 1
                not_flown.append(("CA", ident, name, "; ".join(missing) if missing else "no final read"))
            if proc and (proc.get("glidepath") or {}).get("unused_angle"):
                # The descent angle disagrees with the final fix's altitude (procedure.py): no path is flown or
                # shown from it, and the final goes to its MDA.
                brief["gp"] = None
            brief["missing"] = "; ".join(missing[:6]) if missing else None
            block.approach((r.get("chart_id") or name)[:8], name, type_of(name), KINDS.get(r["kind"], 1), runway,
                           flags, brief, final, missed, transitions, {}, unplaced=unplaced)
        # The plate's VAR, east positive: what its magnetic courses are measured from. None printed: 0, and
        # the panel takes the model's.
        var = next((r["variation"] for r in records if r.get("variation") is not None), None)
        out.append((ident, lat, lon, elev, round(var * 10) if var is not None else 0, 4, block))
    log(f"  Canada: {len(out)} airports, {sum(len(b.approaches) for *_, b in out)} approaches, {coded_count} with "
        f"legs read off the plate, {withheld_count} without (what is missing is packed), {no_runway} circling or "
        f"without a runway; {estimated_total} runway ends placed from the aerodrome reference point")
    return out


# ------------------------------------------------------------------- Canadian procedures as coded legs


def _limit_desc(limit):
    return {"at_or_above": "+", "at_or_below": "-", "at": "@"}.get(limit, "+")


def _course_between(a, b, var):
    """Magnetic track from fix a to fix b, as CIFP codes a course."""
    p1, p2, dl = math.radians(a["lat"]), math.radians(b["lat"]), math.radians(b["lon"] - a["lon"])
    y = math.sin(dl) * math.cos(p2)
    x = math.cos(p1) * math.sin(p2) - math.sin(p1) * math.cos(p2) * math.cos(dl)
    return round((math.degrees(math.atan2(y, x)) - (var or 0)) % 360, 1)


def _distance_between(a, b):
    p1, p2 = math.radians(a["lat"]), math.radians(b["lat"])
    h = math.sin((p2 - p1) / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(math.radians(b["lon"] - a["lon"]) / 2) ** 2
    return round(2 * 3440.065 * math.asin(math.sqrt(h)), 1)


def cap_coded(proc):
    """The final, missed approach and transitions of a CAP procedure record (procedure.py) as coded legs, and
    what keeps any of them from being flown. Only fixes the record accepts are used; where one is missing
    the legs stop there and the reason is returned instead."""
    fixes = proc.get("fixes") or {}
    var = proc.get("variation") or 0
    missing = [f"{w['what']}: {w['why']}" for w in proc.get("withheld") or []]
    final_names = [f["fix"] for f in proc.get("final") or []]
    if not final_names:
        return [], [], {}, missing or ["the profile's fixes were not read"], []
    if "flown_from" in proc:
        # procedure.py says where the final is flown from: its first fix, or the final approach fix when only
        # fixes before it are not placed.
        if proc["flown_from"] not in final_names:
            return [], [], {}, missing, []
        start = final_names.index(proc["flown_from"])
    elif all(fixes.get(n, {}).get("accepted") for n in final_names):
        start = 0
    else:
        return [], [], {}, missing, []
    if not all(fixes.get(n, {}).get("accepted") for n in final_names[start:]):
        return [], [], {}, missing, []
    if ((proc.get("threshold") or {}).get("check") or {}).get("status") == "disagrees":
        return [], [], {}, missing, []  # The anchor itself is in doubt: procedure.py says by how much.
    # The fixes ahead of where the final is flown from, the last of them one the figures do not place: packed by
    # name with the altitude printed for them, and a position only where one is placed, so the Legs tab lists
    # them and nothing flies to them.
    unplaced = []
    for f in proc["final"][:start]:
        leg = {"fix": f["fix"][:6], "pt": "IF", "roles": [r for r in f.get("roles") or [] if r in ("IAF", "IF")]}
        if fixes.get(f["fix"], {}).get("accepted"):
            leg["lat"], leg["lon"] = fixes[f["fix"]]["lat"], fixes[f["fix"]]["lon"]
        alt = f.get("altitude") or {}
        if alt.get("value") and alt.get("sure", True):
            leg["alt1"], leg["alt_desc"] = alt["value"], _limit_desc(alt.get("limit"))
        unplaced.append(leg)
    gp = (proc.get("glidepath") or {}).get("angle")
    final = []
    for k, f in enumerate(proc["final"][start:]):
        fx = fixes[f["fix"]]
        leg = {"fix": f["fix"][:6], "lat": fx["lat"], "lon": fx["lon"], "pt": "IF" if k == 0 else "TF",
               "roles": [r for r in f.get("roles") or [] if r in ("IAF", "IF", "FAF", "MAP")]}
        alt = f.get("altitude") or {}
        if f.get("glidepath_altitude"):
            leg["alt1"], leg["alt_desc"] = f["glidepath_altitude"], "@"
        elif alt.get("value") and alt.get("sure", True):
            leg["alt1"], leg["alt_desc"] = alt["value"], _limit_desc(alt.get("limit"))
        elif alt.get("value"):
            # A final flown without one of its altitudes would descend past it: the whole final is withheld.
            return [], [], {}, missing + [f"{f['fix']}: its altitude was not read with certainty"], []
        if k:
            prev = final[-1]
            leg["course"] = _course_between(prev, leg, var)
            leg["dist"] = _distance_between(prev, leg)
        final.append(leg)
    thr = proc.get("threshold")
    has_map = any("MAP" in l["roles"] for l in final)
    if thr and proc["final"][-1].get("to_threshold") is not None and not has_map:
        # A precision final ends at the threshold, the missed approach point of the coded path.
        rw = {"fix": ("RW" + (proc.get("runway") or ""))[:6], "lat": thr["lat"], "lon": thr["lon"], "pt": "TF",
              "roles": ["MAP"], "flyover": True}
        rw["course"] = _course_between(final[-1], rw, var)
        rw["dist"] = _distance_between(final[-1], rw)
        tdze = (proc.get("elevations") or {}).get("tdze")
        tch = (proc.get("glidepath") or {}).get("tch")
        if tdze is not None and tch:
            rw["alt1"], rw["alt_desc"] = tdze + tch, "@"
        final.append(rw)
    elif final and not has_map:
        final[-1]["roles"].append("MAP")
    if gp:
        seen_faf = False
        for leg in final:
            if seen_faf:
                leg["vpa"] = -gp
            seen_faf = seen_faf or "FAF" in leg["roles"]
    # Transitions: from each initial approach fix to the first fix of the final.
    transitions = {}
    for start, path in (proc.get("transitions") or {}).items():
        if not all(fixes.get(n, {}).get("accepted") for n in path):
            missing.append(f"transition {start}: a fix of it is not placed")
            continue
        legs = []
        for k, n in enumerate(path):
            fx = fixes[n]
            leg = {"fix": n[:6], "lat": fx["lat"], "lon": fx["lon"], "pt": "IF" if k == 0 else "TF",
                   "roles": ["IAF"] if k == 0 else []}
            plan = next((l for l in proc.get("plan_legs") or [] if l["from"] == path[k - 1] and l["to"] == n), None) if k else None
            if plan and plan.get("altitude"):
                leg["alt1"], leg["alt_desc"] = plan["altitude"], "+"
            if k:
                leg["course"] = _course_between(legs[-1], leg, var)
                leg["dist"] = _distance_between(legs[-1], leg)
            legs.append(leg)
        transitions[start[:6]] = legs
    # The missed approach: its steps, as far as each can be flown.
    missed = []
    for step in (proc.get("missed") or {}).get("steps") or []:
        leg = {"pt": step["pt"], "desc": "  M " if not missed else "    "}
        if step.get("alt"):
            leg["alt1"], leg["alt_desc"] = step["alt"], _limit_desc(step.get("alt_limit"))
        if step.get("turn"):
            leg["turn"] = step["turn"]
        if step.get("course") is not None:
            leg["course"] = step["course"]
        name = step.get("fix")
        if step["pt"] in ("DF", "CF", "TF", "HM"):
            fx = fixes.get(name or "", {})
            if not fx.get("accepted"):
                if step["pt"] == "CF" and step.get("course") is not None and step.get("alt") and not step.get("turn") \
                        and step.get("radial") is None and re.search(rf"\b{step['alt']}\b", step.get("text") or ""):
                    # The plate's track and altitude, in the one clause ("Climb to 2400 track 167° to PETGI"),
                    # flown as printed up to the altitude: the fix it leads to is not placed, so the guidance
                    # levels there on the track and the rest is the words. A track is a course over the ground
                    # (CA); a heading is packed as one (VA) by its own clause. Not a turn: a turn to a fix
                    # not placed has no course to fly.
                    leg["pt"] = "CA"
                    missed.append(leg)
                    missing.append(f"missed approach: {name} is not placed, so the panel flies the printed track "
                                   f"and climb, then the words")
                    break
                missing.append(f"missed approach: {name or 'its fix'} is not placed, so the panel flies the missed "
                               f"approach only to \"{step['text']}\"")
                break
            leg.update({"fix": name[:6], "lat": fx["lat"], "lon": fx["lon"]})
            if step["pt"] == "CF" and step.get("course") is None:
                if step.get("radial") is not None:
                    missing.append(f"missed approach: the course along {step.get('radial_from')} R-{step['radial']:03d} "
                                   f"to {name} is not coded")
                    break
            if step["pt"] == "HM":
                hold = step.get("hold")
                if not hold:
                    missing.append(f"missed approach: the hold at {name} is not read from the plan view")
                    break
                leg.update({"course": hold["inbound"], "turn": hold["turn"], "dist": hold.get("leg_nm"),
                            "time": hold.get("minutes")})
        missed.append(leg)
    if missed and missed[0].get("pt") in ("VA", "CA", "VM") and missed[0].get("course") is None:
        missed = []
    return final, missed, transitions, missing, unplaced


# ------------------------------------------------------------------------------------------- file


def write_pack(airports, faa_cycle, cap_edition, path):
    airports = sorted(airports, key=lambda a: a[0])
    index_size = AIRPORT.size * len(airports)
    offset = HEADER.size + index_size
    index, blocks = [], []
    for ident, lat, lon, elev, var10, flags, block in airports:
        data = block.pack()
        data += b"\0" * (-len(data) % 4)
        index.append(AIRPORT.pack(fixed(ident, 8), lat, lon, i16(elev), min(len(block.approaches), 255), flags,
                                  offset, len(data), min(len(block.runways), 255), min(len(block.msas), 255),
                                  int(clamp(var10, -1800, 1800))))
        blocks.append(data)
        offset += len(data)
    header = HEADER.pack(MAGIC, VERSION, len(airports), HEADER.size, offset, fixed(faa_cycle, 8),
                         fixed(cap_edition, 8), fixed(time.strftime("%Y-%m-%d", time.gmtime()), 16))
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    with open(temporary, "wb") as f:
        f.write(header)
        f.write(b"".join(index))
        for b in blocks:
            f.write(b)
    temporary.replace(path)
    return offset


def main(argv=None):
    parser = argparse.ArgumentParser(description="Pack approaches for the panel's SD card.")
    parser.add_argument("--cifp-cycle", help="default: the cycle in force today")
    parser.add_argument("--faa-cycle", help="plates to brief from; default the CIFP cycle")
    parser.add_argument("--cap-edition", help="default: the newest CAP extraction on disk")
    parser.add_argument("--bbox", help="S,W,N,E: only airports inside")
    parser.add_argument("--airports", help="comma-separated idents: only these")
    parser.add_argument("--us-only", action="store_true", help="leave out the NAV CANADA data (for a public test file)")
    parser.add_argument("--out", type=Path, default=out_path)
    args = parser.parse_args(argv)
    box = [float(v) for v in args.bbox.split(",")] if args.bbox else None
    only = {a.strip().upper() for a in args.airports.split(",")} if args.airports else None
    started = time.time()
    airports, cycle, cap = [], args.cifp_cycle or current_cifp_cycle(), None
    if cycle:
        cifp = read_json(plates / "cifp" / cycle / "cifp.json")
        faa_cycle = args.faa_cycle or cycle
        # Link each coded approach to its plates again, from the plates on disk now: a CIFP decoded before
        # the plate sync finished would otherwise brief only the few plates that were there then.
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        sys.dont_write_bytecode = True
        import cifp as coded  # noqa: E402 - beside this script
        linked = coded.attach_plates(cifp["airports"], faa_cycle)
        if linked:
            say(f"  plates linked: {linked['matched']}/{linked['approaches_there']} approaches at "
                f"{linked['airports_with_plates']} airports with plates")
        faa_file = plates / "approaches" / "faa" / faa_cycle / "approaches.json"
        records = read_json(faa_file)["approaches"] if faa_file.exists() else []
        if not records:
            say(f"  no FAA plate extraction for {faa_cycle}: US approaches get no plate brief")
        airports += us_airports(cifp, records, box, say, only)
    else:
        say("  no CIFP on disk: run tools/plates/cifp.py sync for US approaches")
    cap = None if args.us_only else newest(plates / "approaches" / "nav-canada", args.cap_edition)
    if cap:
        procedures = procedure_records(cap)
        if procedures is None:
            say(f"  no CAP procedure records for {cap}: run tools/plates/procedure.py; Canadian approaches get no legs")
        airports += canada_airports(read_json(plates / "approaches" / "nav-canada" / cap / "approaches.json")
                                    ["approaches"], box, say, only, procedures)
    size = write_pack(airports, cycle or "", cap or "", args.out)
    # Every approach packed without a path to fly, by airport, with what keeps it from being flown.
    if args.out.resolve().is_relative_to(plates.resolve()):  # Not beside a test pack.
        with open(args.out.with_name("not-flown.json"), "w", encoding="utf-8") as f:
            json.dump({"cifp": cycle, "cap": cap, "approaches": [
                {"country": c, "airport": a, "approach": n, "why": w} for c, a, n, w in sorted(not_flown)]},
                f, indent=1, ensure_ascii=False)
    say(f"  packed without a path to fly: {sum(1 for c, *_ in not_flown if c == 'US')} US, "
        f"{sum(1 for c, *_ in not_flown if c == 'CA')} Canadian (not-flown.json beside the pack)")
    if crosscheck.compared:
        say(f"  plate against CIFP and NASR, agreeing: {crosscheck.summary()}")
        with open(args.out.with_name("crosscheck.json"), "w", encoding="utf-8") as f:
            json.dump({"agreeing": crosscheck.summary(), "disagreements": crosscheck.rows}, f, indent=1, ensure_ascii=False)
    say(f"{len(airports)} airports, {size / 1e6:.1f} MB in {time.time() - started:.1f} s -> "
        f"{args.out.relative_to(root).as_posix() if args.out.is_relative_to(root) else args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
