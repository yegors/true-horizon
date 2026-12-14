"""The panel's airspace store, built from the FAA's public airspace files.

    python -I tools/airspace.py build STORE [--effective 2026-10-29] [--tolerance 25] [--box S,W,N,E ...]
                                            [--airports .build/assets/ourairports/airports.csv]
    python -I tools/airspace.py seal FILE [FILE ...]      give airspace.bin files written before the checksum theirs
    python -I tools/airspace.py verify FILE [FILE ...]    check each file's checksum and layout

Inputs (not in the repository, download them first into .build/assets/airspace):
  Class_Airspace.geojson
      https://adds-faa.opendata.arcgis.com/datasets/c6a62360338e408cb1512366ad61559e_0  (Download, GeoJSON)
  Special_Use_Airspace.geojson
      https://adds-faa.opendata.arcgis.com/datasets/dd0d1b726e504137ab3c41b21835d05b_0  (Download, GeoJSON)
  Both are the FAA Aeronautical Information Services' open data, "provided for public use", reissued on the
  56-day chart cycle. The class file also carries the Canadian, Mexican and Caribbean airspace the FAA charts
  along its borders: for Canada that is the country south of about 50 N, so Vancouver, Victoria, Toronto,
  Ottawa, Montreal, Quebec and Halifax are in it and Calgary, Edmonton and the north are not.

  .build/assets/dah/dah-airspace.json, optional: Canada's airspace as tools/dah.py reads it out of the
  Designated Airspace Handbook (TP 1820E, © NAV CANADA). When it is there Canada comes from it, all of the
  country and current; the FAA's copy then gives only the frequencies of Canadian sectors, which the
  handbook does not print, and the few shapes the handbook describes by a border or a shore and dah.py
  leaves out. --canada faa builds Canada from the FAA's file alone.

  .build/assets/openaip/ca_asp.geojson, optional: openAIP's export of Canada's airspace (www.openaip.net,
  CC BY-NC 4.0; the Download link on its exports page). It is the handbook as it was in March 2023, so
  with the handbook read it only checks the reading: a full build prints how many of its Class B, C and D
  airspaces are in the store with the same limits. --canada openaip builds Canada from it alone; such a
  store says so in its info.txt, is for non-commercial use only and does not belong in the repository.

  .build/assets/ourairports/airports.csv, the file tools/navdata.py already uses (OurAirports, public
  domain), is read for the aerodrome inside a control zone: its elevation, for a limit the source gives
  above the surface or the aerodrome, and its ident, by which the panel finds its tower. Without the file
  such limits stay as given, above the ground.

`build` writes STORE/airspace, which goes on the panel's SD card as /airspace beside /terrain:

  airspace/info.txt       what it was made from, for people
  airspace/airspace.bin   everything the panel reads

What is kept is what a pilot flying by sight has to know about: Class B, C and D (control zones and terminal
areas); restricted, prohibited and danger areas; and, drawn but never called out, warning, alert and advisory
areas and military operations areas. Class A and E, transponder veils and the blanket Class B above 12,500 ft
in Canada are left out. There are no temporary restrictions and no NOTAMs in it: the store says where airspace
is published to be, not whether it is active.

airspace.bin, little-endian:

  header, 64 bytes
    "GNCA", u16 version 2, u16 record size 52
    u32 count
    u32 names offset, u32 names bytes
    u32 geometry offset, u32 geometry bytes     (the geometry starts on a 4 KB boundary)
    u32 effective, u32 expires                  (yyyymmdd of the chart cycle; expires 0 when not known)
    u32 vertices in all, u32 most vertices in one airspace
    u32 checksum                                the CRC-32 (zlib's) of the 44 bytes of the header before it, the
                                                records, the names and the geometry, in that order, without the
                                                padding before the geometry
    16 bytes of zero
  Version 1, written before the checksum, has zero there: the panel reads it and says it is not sealed.
  `seal` gives a version 1 file its checksum and makes it version 2, changing nothing else; `verify` checks
  one, and fails on a file that is damaged or was never sealed.
  count records of 52 bytes, sorted by the whole degree of their southern edge, then by their western edge,
  so the airspace of a region lies together in the file:
    i32 south, west, north, east                millionths of a degree
    i32 label latitude, longitude               a point well inside it, for its label
    u32 geometry                                bytes from the start of the geometry
    u32 names                                   bytes from the start of the names
    i32 floor, i32 ceiling                      feet; see the flags for what they are measured from
    u16 vertices, u16 rings
    u16 frequency                               kHz above 100 MHz, 0 when the source gives none
    u8 kind                                     0 Class B, 1 Class C, 2 Class D, 3 restricted, 4 prohibited,
                                                5 danger, 6 warning, 7 alert, 8 advisory, 9 MOA
    u8 flags                                    1 floor above ground, 2 ceiling above ground, 4 no ceiling,
                                                8 not continuous (by NOTAM or part time), 16 control zone,
                                                32 terminal area, 64 floor a flight level, 128 ceiling a
                                                flight level
    char airport[4]                             the aerodrome it belongs to, as in NavData.h, or zeros
  names: for each record four strings, each ended by a zero: what the map calls it, its name, a line of
  detail (its sector, the unit to call, or what goes on in it) and when it is in use.
  geometry: for each record its rings, each a u32 count and then that many i32 latitude, i32 longitude in
  millionths of a degree. A ring closes on its first point. A point is inside the airspace when it is inside
  an odd number of its rings, so a hole is simply another ring.

A Class B, C or D limit the source gives above the surface means above its aerodrome: it is stored as feet
above sea level, the aerodrome's elevation added, to the nearest hundred, as charts print it. Other
airspace keeps such limits above the ground, and the panel draws them over the terrain.

Outlines are thinned with Douglas-Peucker to --tolerance metres (25: a quarter of a wingspan-width line at
the map's closest range). The output depends only on the input files and the arguments.

--box keeps only the airspace touching the given boxes, for the small store the desktop checks use
(tests/data).
"""
import argparse
import csv
import heapq
import json
import math
import os
import re
import struct
import sys
import zlib
from datetime import date, timedelta

import numpy as np

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
ASSETS = os.path.join(ROOT, ".build", "assets", "airspace")
CLASS_B, CLASS_C, CLASS_D, RESTRICTED, PROHIBITED, DANGER, WARNING, ALERT, ADVISORY, MOA = range(10)
KIND_NAMES = ["Class B", "Class C", "Class D", "restricted", "prohibited", "danger", "warning", "alert",
              "advisory", "MOA"]
FLOOR_AGL, CEILING_AGL, UNLIMITED, PART_TIME, ZONE, TERMINAL, FLOOR_FL, CEILING_FL = (1 << i for i in range(8))
CYCLE_EPOCH = date(2026, 10, 29)  # A chart cycle's first day; the cycles are 56 days.
PROVINCES = "BC|AB|SK|MB|ON|QC|NB|NS|PE|NL|YT|NT|NU"
STATES = set("AL AK AZ AR CA CO CT DE FL GA HI ID IL IN IA KS KY LA ME MD MA MI MN MS MO MT NE NV NH NJ NM NY "
             "NC ND OH OK OR PA RI SC SD TN TX UT VT VA WA WV WI WY DC PR VI GU".split()) | set(PROVINCES.split("|"))
ACRONYMS = {"FAA", "ARTCC", "ATCT", "MOA", "AFB", "CERAP", "RAPCON", "USAF", "US", "USN", "USMC", "NAS", "MCAS",
            "ARAC", "TRACON", "NOTAM", "AAF", "ANGB", "ARB", "JRB", "NAF", "NOLF", "II", "III", "IV", "ATC",
            "CFB", "RCAF", "DND", "UTC", "MSL", "AGL", "SFC", "NM", "HRS", "PN"} | STATES
# What goes on in a Canadian advisory area, by the letters after its number.
ACTIVITY = {"A": "aerobatics", "F": "aircraft testing", "H": "hang gliding", "M": "military operations",
            "P": "parachuting", "S": "soaring", "T": "training"}
UNITS = {"TWR": "Tower", "APP": "Approach", "ARR": "Arrival", "DEP": "Departure", "TML": "Terminal",
         "TERMINAL": "Terminal", "CNTR": "Centre", "RDO": "Radio", "HARBOUR": "Harbour"}


def title(text):
    """Chart capitals into reading case, leaving the acronyms a pilot knows."""
    def word(match):
        w = match.group(0)
        if w in ACRONYMS or (any(c.isdigit() for c in w) and len(w) <= 8):
            return w
        if w.startswith("MC") and len(w) > 3:
            return "Mc" + w[2:].capitalize()
        return w.capitalize()
    return re.sub(r"[A-Z0-9][A-Z0-9']*", word, " ".join(text.split()))


def plain(text, limit):
    text = "".join(c if " " <= c <= "~" else " " for c in (text or ""))
    text = " ".join(text.replace('"', "").replace("\\", "").split())
    if len(text) > limit:
        cut = text[: limit + 1].rsplit(" ", 1)[0] if " " in text[: limit + 1] else text[:limit]
        text = cut.rstrip(" /-,;(")
    return text


def limit(value, unit, code):
    """A floor or ceiling as (feet, above ground, flight level, unlimited)."""
    try:
        v = int(float(value))
    except (TypeError, ValueError):
        v = -9998
    if code == "UNLTD" or code == "BYNOTAM" or v == -9998 or code is None:
        return 0, False, False, True
    if code == "STD" or unit == "FL":
        return (v * 100 if unit == "FL" or v < 1000 else v), False, True, False
    return v, code == "SFC", False, False


def frequency(text):
    """The first VHF voice frequency in "TWR {126.3M, 295.0M}", as kHz above 100 MHz, and the unit's name."""
    if not text:
        return 0, ""
    unit, _, rest = text.partition("{")
    khz = 0
    for f in re.findall(r"(\d{3}\.\d{1,3})M?", rest):
        if 118 <= float(f) < 137:
            khz = int(round((float(f) - 100) * 1000))
            break
    words = [UNITS.get(w, title(w)) for w in unit.replace(",", " ").split()]
    return khz, " ".join(words)


def times(text):
    text = " ".join((text or "").replace("%", " ").split())
    text = re.sub(r"\bO/T\b", "OTHER TIMES", text, flags=re.I)
    text = re.sub(r"\bOCSL\b|\bOCNL\b", "OCCASIONAL", text, flags=re.I)
    text = re.sub(r"\bINTMT\b", "INTERMITTENT", text, flags=re.I)
    text = re.sub(r"\bCONT\b", "CONTINUOUS", text, flags=re.I)
    text = re.sub(r"\bDAYLT\b", "DAYLIGHT", text, flags=re.I)
    text = re.sub(r"\bHRS?\b", "hours", text, flags=re.I)
    text = re.sub(r"\bPN\b|\bPRIOR NOTICE\b", "notice", text, flags=re.I)
    text = re.sub(r"\s+-\s+", "-", text)
    out = title(text.upper())
    for day in ("Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"):
        out = out.replace(day.upper(), day)
    out = out.replace("Notam", "NOTAM")
    return plain(out[:1].upper() + out[1:], 70) if out else ""


def continuous(text):
    t = (text or "").upper()
    return t.startswith("CONTINUOUS") or t.startswith("CONT ") and "NOTAM" not in t or t in ("H24",)


# ---- Geometry -------------------------------------------------------------------------------
def thin(ring, tolerance, hole=False):
    """Douglas-Peucker on a closed ring of (lon, lat), to `tolerance` metres. The ring comes back as
    (latitude, longitude) in millionths of a degree, turned so the airspace is on its left: anticlockwise
    seen from above, and a hole clockwise."""
    pts = np.asarray(ring, dtype=np.float64)[:, :2]  # Some rings carry a height as well.
    if len(pts) > 1 and np.allclose(pts[0], pts[-1]):
        pts = pts[:-1]
    if len(pts) < 3:
        return None
    lat0 = math.radians(float(pts[:, 1].mean()))
    lon = pts[:, 0] - pts[0, 0]
    lon = np.where(lon > 180, lon - 360, np.where(lon < -180, lon + 360, lon))
    xy = np.column_stack((lon * 111320.0 * math.cos(lat0), (pts[:, 1] - pts[0, 1]) * 110540.0))
    far = int(np.argmax(((xy - xy[0]) ** 2).sum(axis=1)))
    if far == 0:
        return None
    keep = np.zeros(len(xy) + 1, dtype=bool)
    closed = np.vstack((xy, xy[:1]))
    keep[[0, far, len(xy)]] = True
    stack = [(0, far), (far, len(xy))]
    while stack:
        a, b = stack.pop()
        if b - a < 2:
            continue
        p, q = closed[a], closed[b]
        d = q - p
        length = math.hypot(d[0], d[1])
        seg = closed[a + 1:b] - p
        if length < 1e-9:
            dist = np.hypot(seg[:, 0], seg[:, 1])
        else:
            t = np.clip((seg @ d) / (length * length), 0, 1)
            dist = np.hypot(seg[:, 0] - t * d[0], seg[:, 1] - t * d[1])
        i = int(np.argmax(dist))
        if dist[i] > tolerance:
            m = a + 1 + i
            keep[m] = True
            stack.append((a, m))
            stack.append((m, b))
    kept = pts[keep[:-1]]
    out = []
    for lon_, lat_ in kept:
        point = (int(round(lat_ * 1e6)), int(round(lon_ * 1e6)))
        if not out or out[-1] != point:
            out.append(point)
    if len(out) > 1 and out[0] == out[-1]:
        out.pop()
    if len(out) < 3:
        return None
    area = sum(out[i - 1][1] * out[i][0] - out[i][1] * out[i - 1][0] for i in range(len(out)))  # Twice, x east y north.
    if area == 0:
        return None
    if (area > 0) == hole:
        out.reverse()
    return out


def inside(rings, lat, lon):
    odd = False
    for ring in rings:
        j = len(ring) - 1
        for i in range(len(ring)):
            (yi, xi), (yj, xj) = ring[i], ring[j]
            if (yi > lat) != (yj > lat) and lon < (xj - xi) * (lat - yi) / (yj - yi) + xi:
                odd = not odd
            j = i
    return odd


def edge_distance(rings, lat, lon, kx):
    """Distance from a point to the nearest edge, in millionths of a degree of latitude; negative outside."""
    best = float("inf")
    for ring in rings:
        j = len(ring) - 1
        for i in range(len(ring)):
            (yi, xi), (yj, xj) = ring[i], ring[j]
            dx, dy = (xj - xi) * kx, yj - yi
            px, py = (lon - xi) * kx, lat - yi
            length = dx * dx + dy * dy
            t = 0 if length == 0 else max(0.0, min(1.0, (px * dx + py * dy) / length))
            best = min(best, math.hypot(px - t * dx, py - t * dy))
            j = i
    return best if inside(rings, lat, lon) else -best


def label_point(rings, box):
    """The point farthest inside (polylabel), to a fiftieth of the shape's smaller side."""
    south, west, north, east = box
    kx = math.cos(math.radians((south + north) / 2e6))
    w, h = (east - west) * kx, north - south
    size = min(w, h)
    if size <= 0:
        return (south + north) // 2, (west + east) // 2
    precision = max(size / 50, 200)
    half = size / 2
    heap, n = [], 0

    def cell(cy, cx, hh):
        nonlocal n
        d = edge_distance(rings, cy, cx, kx)
        n += 1
        return (-(d + hh * math.sqrt(2)), n, d, cy, cx, hh)

    y = south
    while y < north:
        x = west
        while x < east:
            heapq.heappush(heap, cell(y + half, x + half / kx, half))
            x += size / kx
        y += size
    best = cell((south + north) / 2, (west + east) / 2, 0)
    while heap:
        c = heapq.heappop(heap)
        if c[2] > best[2]:
            best = c
        if -c[0] - best[2] <= precision:
            continue
        hh = c[5] / 2
        for dy in (-hh, hh):
            for dx in (-hh, hh):
                heapq.heappush(heap, cell(c[3] + dy, c[4] + dx / kx, hh))
    return int(round(best[3])), int(round(best[4]))


# ---- Aerodromes, for limits given above them ------------------------------------------------
def load_airports(path):
    """(latitude, longitude, elevation, rank, ident) in millionths of a degree and feet, of the aerodromes on land."""
    rank = {"large_airport": 0, "medium_airport": 1, "small_airport": 2, "seaplane_base": 3}
    out = []
    if not path or not os.path.exists(path):
        return None
    with open(path, encoding="utf-8", newline="") as f:
        for row in csv.DictReader(f):
            if row["type"] not in rank or not row["elevation_ft"]:
                continue
            try:
                out.append((int(round(float(row["latitude_deg"]) * 1e6)), int(round(float(row["longitude_deg"]) * 1e6)),
                            int(round(float(row["elevation_ft"]))), rank[row["type"]], row["ident"]))
            except ValueError:
                continue
    out.sort()
    return out


def inside(rings, lat, lon):
    hit = False
    for ring in rings:
        for i in range(len(ring)):
            (ay, ax), (by, bx) = ring[i - 1], ring[i]
            if (ay > lat) != (by > lat) and ax + (bx - ax) * (lat - ay) / (by - ay) > lon:
                hit = not hit
    return hit


def aerodrome(airports, rings, box):
    """(elevation, ident) of the biggest aerodrome inside the airspace, the one nearest its middle among
    equals; with none inside, of the nearest within 6 NM of its middle."""
    import bisect
    best = near = None
    middle = ((box[0] + box[2]) / 2, (box[1] + box[3]) / 2)
    kx = math.cos(math.radians(middle[0] / 1e6))
    reach = 100_000  # A tenth of a degree, 6 NM.
    lo = bisect.bisect_left(airports, (min(box[0], middle[0] - reach),))
    hi = bisect.bisect_right(airports, (max(box[2], middle[0] + reach) + 1,))
    for lat, lon, feet, rank, ident in airports[lo:hi]:
        away = math.hypot(lat - middle[0], (lon - middle[1]) * kx)
        if box[0] <= lat <= box[2] and box[1] <= lon <= box[3] and inside(rings, lat, lon):
            if best is None or (rank, away) < best[0]:
                best = ((rank, away), (feet, ident))
        elif away <= reach and (near is None or away < near[0]):
            near = (away, (feet, ident))
    return best[1] if best else near[1] if near else None


def above_sea(feet, elevation):
    return int(round((feet + elevation) / 100.0)) * 100  # Charts print such a limit to the hundred.


# ---- Reading the FAA's files ----------------------------------------------------------------
def features(path):
    """Each feature of a GeoJSON file. The class file is half a gigabyte, written a feature to a line."""
    with open(path, encoding="utf-8") as f:
        lined = False
        for line in f:
            line = line.strip().rstrip(",")
            if line.startswith('{"type":"Feature"') or line.startswith('{ "type": "Feature"'):
                lined = True
                yield json.loads(line)
        if lined:
            return
    with open(path, encoding="utf-8") as f:
        yield from json.load(f)["features"]


def rings_of(geometry):
    if not geometry:
        return []
    polygons = geometry["coordinates"] if geometry["type"] == "MultiPolygon" else [geometry["coordinates"]]
    return [(ring, i > 0) for polygon in polygons for i, ring in enumerate(polygon)]  # After the first, holes.


def class_record(p):
    """A feature of Class_Airspace as (kind, flags, ident, name, detail, hours, airport, khz), or None."""
    name, local, code, cls = p.get("NAME") or "", p.get("LOCAL_TYPE") or "", p.get("TYPE_CODE") or "", p.get("CLASS")
    hours = p.get("WKHR_RMK") or ""
    if hours.upper().startswith("LEGAL DESCRIPTION"):
        hours = "Part time: see the Chart Supplement"
    part = 0 if not hours or continuous(hours) or p.get("WKHR_CODE") == "H24" else PART_TIME
    if local.startswith("CLASS_"):
        kind = {"CLASS_B": CLASS_B, "CLASS_C": CLASS_C, "CLASS_D": CLASS_D}.get(local)
        if kind is None:
            return None
        base = re.sub(r"\s+CLASS\s+[BCD]\d*\s*$", "", name)
        base = re.sub(r"\b(INTERNATIONAL|INTL|INT\.|REGIONAL|MUNICIPAL|AIRPORT)\b\.?", "", base)
        base = re.sub(r"[\s,/-]+$", "", " ".join(base.split()))
        # "SEATTLE, BOEING FIELD/KING COUNTY": the field's own name is what it is called on the radio.
        if ", " in base:
            base = base.split(", ", 1)[1]
        if "/" in base and len(base) > 20:
            base = base.split("/", 1)[0].strip()
        airport = (p.get("ICAO_ID") or p.get("IDENT") or "")[:4]
        sector = title(p.get("SECTOR") or "")
        return kind, part, p.get("IDENT") or "", title(base), sector, times(hours if part else ""), airport, 0
    if local:  # Transponder veils and the like.
        return None
    khz, unit = frequency(p.get("COMM_NAME"))
    if code in ("R", "P", "D", "A", "MOA"):
        kind = {"R": RESTRICTED, "P": PROHIBITED, "D": DANGER, "A": ADVISORY, "MOA": MOA}[code]
        m = re.match(r"^\(?([A-Z]{2})\)?\s*([A-Z]?)\s*(\d+[A-Z]?)(.*)$", name)
        ident, rest = (m.group(1) + m.group(2) + m.group(3), m.group(4)) if m else (name, "")
        detail = unit
        letters = re.findall(r"[A-Z]", rest)
        if kind == ADVISORY and letters:
            detail = ", ".join(ACTIVITY[c] for c in letters if c in ACTIVITY).capitalize()
        elif kind == MOA:
            ident = title(name)
        return kind, part, ident, ident, detail, times(hours), "", khz
    if cls not in ("B", "C", "D") or code not in ("CTR", "TMA", "TMA-P", "OTHER"):
        return None
    zone = "CTLZ" in name or "CLTZ" in name
    terminal = bool(re.search(r"\bM?TCA\b", name))
    if cls == "B" and not terminal:  # Control area extensions: the blanket Class B above 12,500 ft.
        return None
    base = re.sub(r"^A[A-Z]{2} [A-Z]{2} [A-E]\d? ", "", name)
    base = re.sub(r"\((?:[A-Z])\)|\)$", "", base) if not re.search(r"\([A-Z ]{3,}\)", base) else base
    base = re.sub(r",\s*(%s|ME|MN)\b" % PROVINCES, "", base)
    base = re.sub(r"\b(CTLZ|CLTZ|M?TCA|CAE|TA|HELI|EXT|INTL|INTERNATIONAL)\b", "", base)
    base = re.sub(r"[\s,/-]+$", "", " ".join(base.split()))
    sector = (p.get("SECTOR") or "").replace("SCTR", "").strip()
    detail = unit + (", sector " + sector if unit and sector else "Sector " + sector if sector else "")
    kind = {"B": CLASS_B, "C": CLASS_C, "D": CLASS_D}[cls]
    return kind, part | (ZONE if zone else TERMINAL if terminal else 0), "", title(base), detail, times(hours if part else ""), "", khz


def special_record(p):
    code, name = p.get("TYPE_CODE"), p.get("NAME") or ""
    kind = {"R": RESTRICTED, "P": PROHIBITED, "D": DANGER, "W": WARNING, "A": ALERT, "MOA": MOA}.get(code)
    if kind is None:
        return None
    hours = p.get("TIMESOFUSE") or ""
    part = 0 if continuous(hours) else PART_TIME
    if kind == MOA:
        ident = title(name)
        where = p.get("STATE") or ""
    else:
        ident = re.sub(r"[()\s]", "", name)
        where = ", ".join(x for x in (title(p.get("CITY") or ""), p.get("STATE") or "") if x)
    return kind, part, ident, where or ident, title((p.get("CONT_AGENT") or "").rstrip(".")), times(hours), "", 0


# ---- Reading the handbook's airspace, as tools/dah.py leaves it ------------------------------
def dah_limit(given):
    """A handbook limit as (feet, above ground, flight level, unlimited)."""
    ref, value = (given or {}).get("ref"), int(round((given or {}).get("value") or 0))
    if ref == "UNL" or ref is None:
        return 0, False, False, True
    if ref == "FL":
        return (value * 100 if value < 1000 else value), False, True, False
    if ref == "SFC":
        return 0, True, False, False
    return value, ref in ("AGL", "AAE"), False, False


def dah_record(a):
    """One airspace of the handbook as (what class_record gives, its floor, its ceiling), or None."""
    code, cls = (a.get("kind") or "").upper(), a.get("class")
    said = a.get("times") or ""
    part = 0 if not said or continuous(said) else PART_TIME
    place = ", ".join(x for x in (title((a.get("name") or "").upper()), a.get("province") or "") if x)
    m = re.match(r"^(CY)\s*([RDA])\s*(\d+)", (a.get("ident") or "").upper())
    if m:
        kind = {"R": RESTRICTED, "D": DANGER, "A": ADVISORY}[m.group(2)]
        ident = m.group(1) + m.group(2) + m.group(3)
        letters = re.findall(r"\(([A-Z])\)", (a.get("ident") or "").upper())
        detail = ", ".join(ACTIVITY[c] for c in letters if c in ACTIVITY).capitalize() if kind == ADVISORY else ""
        if not detail:
            detail = " ".join((a.get("activity") or "").split()).capitalize()
        described = (kind, part, ident, place or ident, detail, times(said), "", 0)
    else:
        kind = {"B": CLASS_B, "C": CLASS_C, "D": CLASS_D}.get(cls)
        if kind is None:
            return None
        where = ZONE if code in ("CZ", "CTR") else TERMINAL if "TCA" in code else 0
        described = (kind, part | where, "", title((a.get("name") or "").upper()), "", times(said if part else ""), "", 0)
    return described, dah_limit(a.get("floor")), dah_limit(a.get("ceiling"))


# ---- Reading openAIP's export of Canada ------------------------------------------------------
def openaip_limit(given):
    """An openAIP limit as (feet, above ground, flight level, unlimited)."""
    value, unit, datum = (given or {}).get("value"), (given or {}).get("unit"), (given or {}).get("referenceDatum")
    if value is None:
        return 0, False, False, True
    if unit == 6 or datum == 2:  # A flight level.
        return int(round(value * 100 if unit == 6 else value)), False, True, False
    feet = int(round(value * 3.28084 if unit == 0 else value))
    return feet, datum == 0, False, False


def canada_name(text):
    """"CALGARY INTL CZ" or "CALGARY, AB TCA" as (CALGARY, zone or terminal area or neither)."""
    where = ZONE if re.search(r"\b(CZ|CTLZ|CTR)\b", text) else TERMINAL if re.search(r"\bM?TCA\b", text) else 0
    base = re.sub(r",\s*(%s)\b.*$" % PROVINCES, "", text)
    base = re.sub(r"\b(CZ|CTLZ|CTR|M?TCA|CAE|INTL|INTERNATIONAL|REGIONAL|MUNICIPAL|AIRPORT|HELI)\b\.?", "", base)
    return re.sub(r"[\s,/-]+$", "", " ".join(base.split())), where


def openaip_record(p):
    """One airspace of openAIP's Canada as (what class_record gives, its floor, its ceiling), or None."""
    name = " ".join((p.get("name") or "").upper().split())
    notam = bool(p.get("byNotam")) or "NOTAM" in name
    m = re.match(r"^(CY)\s*([RDA])\s*(\d+)((?:\s*\([A-Z]\))*)\s*(.*)$", name)
    if m:
        kind = {"R": RESTRICTED, "D": DANGER, "A": ADVISORY}[m.group(2)]
        ident = m.group(1) + m.group(2) + m.group(3)
        letters = re.findall(r"[A-Z]", m.group(4))
        rest = m.group(5)
        said = ""
        cut = re.search(r"\b(OCSL|OCNL|INTMT|CONT|BY NOTAM|DAYLT|\d{4}Z?-\d{4}Z?|MON|TUE|WED|THU|FRI|SAT|SUN)\b", rest)
        if cut:
            rest, said = rest[:cut.start()], rest[cut.start():]
        place = title(re.sub(r"[\s,/-]+$", "", rest))
        detail = ", ".join(ACTIVITY[c] for c in letters if c in ACTIVITY).capitalize() if kind == ADVISORY else ""
        part = PART_TIME if said and not continuous(said) or notam else 0
        described = (kind, part, ident, place or ident, detail, times(said or ("By NOTAM" if notam else "")), "", 0)
    else:
        kind = {1: CLASS_B, 2: CLASS_C, 3: CLASS_D}.get(p.get("icaoClass"))
        if kind is None:
            return None
        base, where = canada_name(name)
        described = (kind, where | (PART_TIME if notam else 0), "", title(base), "", "By NOTAM" if notam else "", "", 0)
    return described, openaip_limit(p.get("lowerLimit")), openaip_limit(p.get("upperLimit"))


def name_words(text):
    """The words of a name that tell one place from another: "Detroit (Windsor)" is DETROIT and WINDSOR."""
    import unicodedata
    text = unicodedata.normalize("NFKD", text or "").encode("ascii", "ignore").decode("ascii").upper()
    return set(re.findall(r"[A-Z]{3,}", text)) - {"INTL", "INTERNATIONAL", "REGIONAL", "THE"}


def canadian(p):
    """A feature of the FAA's class file that is Canada's: not the FAA's own, and north of 41 N."""
    if p.get("LOCAL_TYPE"):
        return False
    return bool(p["_rings"]) and min(point[1] for point in p["_rings"][0][0]) > 41


def collect(args):
    records, seen, left = [], {}, {}
    handbook = openaip = None
    if args.canada in ("auto", "dah") and os.path.exists(args.dah):
        with open(args.dah, encoding="utf-8") as f:
            handbook = json.load(f)
    elif args.canada == "dah":
        sys.exit(f"{args.dah} is not there: python -I tools/dah.py parse <the handbook's PDF> {args.dah}")
    if args.canada in ("auto", "openaip") and os.path.exists(args.openaip):
        with open(args.openaip, encoding="utf-8") as f:
            openaip = json.load(f)["features"]
    elif args.canada == "openaip":
        sys.exit(f"{args.openaip} is not there: see the top of tools/airspace.py for where to get it")
    args.handbook = handbook
    # Canada's own sources first; the FAA's copy of Canada only when there is neither.
    canada = "dah" if handbook else "openaip" if openaip else "faa"
    donors = []  # Canadian sectors of the FAA's file that name a frequency, which the handbook does not.
    spare = []  # And all of them, for what the handbook describes by a border or a shore and tools/dah.py leaves out.
    # What it left out: by ident for Class F, by the words of its name and whether it is a zone otherwise.
    wanted = []
    for missing in (handbook or {}).get("skipped", []):
        code = (missing.get("kind") or "").upper()
        wanted.append((re.sub(r"\s", "", (missing.get("ident") or "").upper()), name_words(missing.get("name")),
                       ZONE if code in ("CZ", "CTR") else TERMINAL if "TCA" in code else 0))

    def asked_for(described):
        kind, flags, ident, name = described[0], described[1], described[2], described[3]
        for ident_wanted, words, where in wanted:
            if ident_wanted:
                if ident and ident == ident_wanted:
                    return True
            elif kind <= CLASS_D and words and words & name_words(name) and where == flags & (ZONE | TERMINAL):
                return True
        return False

    def covered(p, kind, low, high):
        """Whether Canada's airspace gathered so far already has this one: the same floor and ceiling (for a
        zone, the surface) around a point well inside it."""
        rings = [r for r in (thin(ring, args.tolerance, hole) for ring, hole in p["_rings"]) if r]
        if not rings:
            return True
        lats, lons = [y for r in rings for y, _ in r], [x for r in rings for _, x in r]
        lat, lon = label_point(rings, (min(lats), min(lons), max(lats), max(lons)))
        for r in records:
            if r["source"] == "FAA" or (r["kind"] <= CLASS_D) != (kind <= CLASS_D):
                continue
            if not (r["box"][0] <= lat <= r["box"][2] and r["box"][1] <= lon <= r["box"][3]):
                continue
            surface = (r["flags"] & FLOOR_AGL) and r["floor"] <= 0
            same = (surface and low[1] and low[0] <= 0) or (abs(r["floor"] - low[0]) <= 50 and abs(r["ceiling"] - high[0]) <= 50
                                                              and bool(r["flags"] & UNLIMITED) == high[3])
            if same and inside(r["rings"], lat, lon):
                return True
        return False
    airports = load_airports(args.airports)
    if airports is None:
        print(f"  no aerodromes at {args.airports}: limits above the surface are left above the ground")

    def skip(why):
        left[why] = left.get(why, 0) + 1

    def add(p, described, source="FAA", limits=None):
        if described is None:
            return skip("not a kind the panel shows")
        kind, flags, ident, name, detail, hours, airport, khz = described
        if limits:
            (floor, floor_agl, floor_fl, _), (ceiling, ceiling_agl, ceiling_fl, unlimited) = limits
        else:
            floor, floor_agl, floor_fl, _ = limit(p.get("LOWER_VAL"), p.get("LOWER_UOM"), p.get("LOWER_CODE"))
            ceiling, ceiling_agl, ceiling_fl, unlimited = limit(p.get("UPPER_VAL"), p.get("UPPER_UOM"), p.get("UPPER_CODE"))
        if not unlimited and floor_agl == ceiling_agl and ceiling <= floor:
            unlimited, ceiling = True, 0  # "Surface to surface": the source has no ceiling for it.
        if kind == CLASS_B and not p.get("LOCAL_TYPE") and not floor_agl and floor >= 12500:
            return skip("Class B above 12,500 ft")
        flags |= (FLOOR_AGL if floor_agl else 0) | (CEILING_AGL if ceiling_agl else 0) | (UNLIMITED if unlimited else 0)
        flags |= (FLOOR_FL if floor_fl else 0) | (CEILING_FL if ceiling_fl else 0)
        rings = [r for r in (thin(ring, args.tolerance, hole) for ring, hole in p["_rings"]) if r]
        if not rings:
            return skip("no outline")
        lats = [y for r in rings for y, _ in r]
        lons = [x for r in rings for _, x in r]
        box = (min(lats), min(lons), max(lats), max(lons))
        if box[3] - box[1] > 180_000_000:
            return skip("across the date line")
        if not (5_000_000 <= box[0] and box[2] <= 85_000_000 and -180_000_000 <= box[1] and box[3] <= -50_000_000):
            return skip("outside North America")
        if args.box and not any(box[0] <= n and box[2] >= s and box[1] <= e and box[3] >= w for s, w, n, e in args.box):
            return skip("outside the boxes asked for")
        vertices = sum(len(r) for r in rings)
        if vertices > 65535 or len(rings) > 65535:
            return skip("too many points")
        if kind <= CLASS_D and airports and ((flags & CEILING_AGL) or ((flags & FLOOR_AGL) and floor > 0)):
            found = aerodrome(airports, rings, box)
            if found is not None:
                elevation = found[0]
                if flags & CEILING_AGL:
                    ceiling, flags = above_sea(ceiling, elevation), flags & ~CEILING_AGL
                if (flags & FLOOR_AGL) and floor > 0:
                    floor, flags = above_sea(floor, elevation), flags & ~FLOOR_AGL
                args.raised = getattr(args, "raised", 0) + 1
        if kind <= CLASS_D and (flags & ZONE) and not airport and airports:
            found = aerodrome(airports, rings, box)  # The handbook names no ident: the tower comes by it.
            if found is not None and len(found[1]) == 4:
                airport = found[1]
        record = {
            "source": source,
            "kind": kind, "flags": flags, "floor": floor, "ceiling": ceiling, "rings": rings, "box": box,
            "vertices": vertices, "khz": khz, "airport": airport,
            "strings": [plain(ident, 20), plain(name, 36), plain(detail, 44), hours],
        }
        # The same airspace is sometimes given twice, by both countries or as two outlines a few metres apart:
        # one is kept, the one that names a frequency if only one does.
        alike = seen.setdefault((kind, floor, ceiling, floor_agl, ceiling_agl, unlimited), [])
        for other in alike:
            if all(abs(a - b) <= 3000 for a, b in zip(box, other["box"])):
                if khz and not other["khz"]:
                    other.update(record)
                return skip("a duplicate")
        alike.append(record)
        records.append(record)
        return record

    for path, describe in ((os.path.join(args.assets, "Class_Airspace.geojson"), class_record),
                           (os.path.join(args.assets, "Special_Use_Airspace.geojson"), special_record)):
        if not os.path.exists(path):
            sys.exit(f"{path} is not there: see the top of tools/airspace.py for where to get it")
        for feature in features(path):
            p = feature["properties"]
            p["_rings"] = rings_of(feature.get("geometry"))
            described = describe(p)
            if canada != "faa" and describe is class_record and canadian(p):
                if described and described[7] and described[0] <= CLASS_D:
                    rings = [r for r in (thin(ring, args.tolerance, hole) for ring, hole in p["_rings"]) if r]
                    if rings:
                        lats, lons = [y for r in rings for y, _ in r], [x for r in rings for _, x in r]
                        at = label_point(rings, (min(lats), min(lons), max(lats), max(lons)))
                        low = limit(p.get("LOWER_VAL"), p.get("LOWER_UOM"), p.get("LOWER_CODE"))
                        donors.append((at, low[0], described[7], described[4].split(",")[0]))
                if described:
                    spare.append((p, described))
                skip("Canada's, taken from its own source instead")
                continue
            add(p, described)

    def tune(record):
        """Its frequency, from the FAA's sector that lies in it with the same floor."""
        if not record or record["kind"] > CLASS_D:
            return
        for (lat, lon), low, khz, unit in donors:
            if (record["box"][0] <= lat <= record["box"][2] and record["box"][1] <= lon <= record["box"][3]
                    and abs(low - (0 if record["flags"] & FLOOR_AGL else record["floor"])) <= 100
                    and inside(record["rings"], lat, lon)):
                record["khz"] = khz
                record["strings"][2] = plain(unit, 44)
                return

    for a in (handbook or {}).get("airspaces", []):
        made = dah_record(a)
        if made is None:
            skip("not a kind the panel shows")
            continue
        described, floor, ceiling = made
        p = {"_rings": [([(lon, lat) for lat, lon in ring], i > 0) for i, ring in enumerate(a.get("rings") or [])]}
        tune(add(p, described, "DAH", (floor, ceiling)))
    # What the handbook left out, from the FAA's copy of Canada. openAIP's Canada is the handbook as it was
    # in March 2023, so with the handbook read it adds nothing: it is the whole of Canada only when there is
    # no handbook, and otherwise a second opinion on what tools/dah.py made of it.
    args.filled = []
    if canada == "dah":
        for p, described in spare:
            low = limit(p.get("LOWER_VAL"), p.get("LOWER_UOM"), p.get("LOWER_CODE"))
            high = limit(p.get("UPPER_VAL"), p.get("UPPER_UOM"), p.get("UPPER_CODE"))
            if asked_for(described) and not covered(p, described[0], low, high):
                record = add(p, described, "FAA for Canada")
                if record:
                    args.filled.append(("FAA", record))
    args.second = None
    if openaip and canada == "openaip":
        for feature in openaip:
            made = openaip_record(feature["properties"])
            if made is None:
                skip("not a kind the panel shows")
                continue
            described, floor, ceiling = made
            p = {"_rings": rings_of(feature.get("geometry"))}
            tune(add(p, described, "openAIP", (floor, ceiling)))
    elif openaip and canada == "dah" and not args.box:
        agree, differ = 0, []
        for feature in openaip:
            made = openaip_record(feature["properties"])
            if made is None or made[0][0] > CLASS_D:
                continue
            described, floor, ceiling = made
            if described[0] == CLASS_B and not floor[1] and floor[0] >= 12500:
                continue
            p = {"_rings": rings_of(feature.get("geometry"))}
            if covered(p, described[0], floor, ceiling):
                agree += 1
            else:
                differ.append(f"{described[3]} {KIND_NAMES[described[0]]} {floor[0]} to {ceiling[0]}")
        args.second = (agree, differ)
    return records, left


def cycle(args):
    if args.effective:
        effective = date.fromisoformat(args.effective)
    else:  # The chart cycle the class file was fetched in.
        fetched = date.fromtimestamp(os.path.getmtime(os.path.join(args.assets, "Class_Airspace.geojson")))
        effective = CYCLE_EPOCH + timedelta(days=56 * ((fetched - CYCLE_EPOCH).days // 56))
    return effective, effective + timedelta(days=56)


def parts(data):
    """The parts of an airspace.bin the checksum covers after its header, after checking they are all there."""
    if len(data) < 64 or data[:4] != b"GNCA":
        raise ValueError("not an airspace store")
    version, size = struct.unpack_from("<HH", data, 4)
    count, names_at, names_bytes, geometry_at, geometry_bytes = struct.unpack_from("<5I", data, 8)
    if version not in (1, 2) or size != 52:
        raise ValueError(f"version {version} with records of {size} bytes: not one this tool knows")
    if names_at != 64 + count * size or geometry_at < names_at + names_bytes or geometry_at + geometry_bytes > len(data):
        raise ValueError("its header does not fit its length")
    return version, data[64:names_at + names_bytes], data[geometry_at:geometry_at + geometry_bytes]


def checksum(data):
    """What a sealed file's header carries: of all of the header before it (the counts and the dates too), then the parts."""
    _, front, geometry = parts(data)
    return zlib.crc32(geometry, zlib.crc32(front, zlib.crc32(bytes(data[:44]))))


def sealed(data):
    """The file as version 2, with its checksum in the header. Nothing else of it changes."""
    data = bytearray(data)
    struct.pack_into("<H", data, 4, 2)
    struct.pack_into("<I", data, 44, checksum(data))
    return bytes(data)


def seal(args):
    for path in args.files:
        with open(path, "rb") as f:
            data = f.read()
        # Only a file from before the seal is given one. A sealed file whose bytes do not give its checksum
        # is damaged, and sealing it again would bless the damage.
        if parts(data)[0] >= 2 and struct.unpack_from("<I", data, 44)[0] != checksum(data):
            sys.exit(f"{path}: sealed, and its bytes do not give its checksum: damaged, not sealed again. Build it again.")
        after = sealed(data)
        if after != data:
            with open(path, "wb") as f:
                f.write(after)
        print(f"{path}: {'sealed' if after != data else 'already sealed'}, checksum {struct.unpack_from('<I', after, 44)[0]:08x}")


def verify(args):
    bad = 0
    for path in args.files:
        try:
            with open(path, "rb") as f:
                data = f.read()
            version = parts(data)[0]
            if version < 2:
                raise ValueError("version 1: never sealed (tools/airspace.py seal)")
            want, has = struct.unpack_from("<I", data, 44)[0], checksum(data)
            if want != has:
                raise ValueError(f"checksum {has:08x}, its header says {want:08x}: damaged")
            print(f"{path}: {struct.unpack_from('<I', data, 8)[0]} airspaces, checksum {has:08x}")
        except (OSError, ValueError, struct.error) as e:
            print(f"FAIL {path}: {e}")
            bad += 1
    if bad:
        sys.exit(1)


def build(args):
    effective, expires = cycle(args)
    records, left = collect(args)
    for r in records:
        r["label"] = label_point(r["rings"], r["box"])
    records.sort(key=lambda r: (r["box"][0] // 1_000_000, r["box"][1], r["box"][0], r["kind"], r["floor"], r["ceiling"],
                                r["strings"], r["rings"]))
    names, geometry = bytearray(), bytearray()
    body = bytearray()
    for r in records:
        at_names, at_geometry = len(names), len(geometry)
        for s in r["strings"]:
            names += s.encode("latin-1", "replace") + b"\0"
        for ring in r["rings"]:
            geometry += struct.pack("<I", len(ring))
            geometry += np.asarray(ring, dtype="<i4").tobytes()
        body += struct.pack("<4i2i2I2i3H2B4s", *r["box"], *r["label"], at_geometry, at_names, r["floor"], r["ceiling"],
                            r["vertices"], len(r["rings"]), r["khz"], r["kind"], r["flags"],
                            r["airport"].encode("ascii", "replace")[:4])
    names_at = 64 + len(body)
    geometry_at = (names_at + len(names) + 4095) // 4096 * 4096
    total = sum(r["vertices"] for r in records)
    most = max((r["vertices"] for r in records), default=0)
    ymd = lambda d: d.year * 10000 + d.month * 100 + d.day
    header = b"GNCA" + struct.pack("<HH9I", 1, 52, len(records), names_at, len(names), geometry_at, len(geometry),
                                   ymd(effective), ymd(expires), total, most) + bytes(20)
    assert len(header) == 64 and len(body) == 52 * len(records)
    whole = sealed(header + body + names + bytes(geometry_at - names_at - len(names)) + geometry)
    folder = os.path.join(args.store, "airspace")
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, "airspace.bin")
    with open(path, "wb") as f:
        f.write(whole)
    counts = [sum(1 for r in records if r["kind"] == k) for k in range(len(KIND_NAMES))]
    with open(os.path.join(folder, "info.txt"), "w", newline="\n", encoding="utf-8") as f:
        f.write("gnc-airspace 2\n")
        f.write(f"checksum {struct.unpack_from('<I', whole, 44)[0]:08x}\n")
        f.write(f"effective {effective.isoformat()}\nexpires {expires.isoformat()}\n")
        f.write(f"airspaces {len(records)}\nvertices {total}\ntolerance {args.tolerance:g} m\n")
        for k, n in enumerate(counts):
            f.write(f"{KIND_NAMES[k].replace(' ', '-')} {n}\n")
        f.write("source FAA Aeronautical Information Services open data (Class_Airspace, Special_Use_Airspace), "
                "provided for public use\n")
        if os.path.exists(args.airports):
            f.write("elevations OurAirports airports.csv (public domain), for limits given above an aerodrome\n")
        if args.handbook:
            f.write(f"canada {args.handbook.get('source', 'Designated Airspace Handbook TP 1820E')}: "
                    f"{sum(r['source'] == 'DAH' for r in records)} airspaces\n")
        used = sum(r["source"] == "openAIP" for r in records)
        if used:
            f.write(f"canada Airspace data from openAIP (www.openaip.net), CC BY-NC 4.0: {used} airspaces. "
                    "Non-commercial use only; keep this credit with every copy.\n")
        f.write("note Published boundaries only: no NOTAMs, no temporary restrictions. Not for navigation.\n")
    print(f"{len(records)} airspaces, {total} points, effective {effective} to {expires}, in {path}, "
          f"{geometry_at + len(geometry)} bytes")
    by = {}
    for r in records:
        by[r["source"]] = by.get(r["source"], 0) + 1
    print("  from " + ", ".join(f"{source}: {n}" for source, n in sorted(by.items())))
    if getattr(args, "second", None):
        agree, differ = args.second
        print(f"  openAIP's Canada (March 2023) as a second opinion: {agree} of {agree + len(differ)} Class B, C and D "
              f"airspaces are here with the same limits; not so: {'; '.join(sorted(differ)[:60])}")
    for source, r in getattr(args, "filled", []):
        print(f"  the handbook leaves out, taken from {source}: {r['strings'][0] or r['strings'][1]} "
              f"{KIND_NAMES[r['kind']]} {r['floor']} to {r['ceiling']}")
    print("  " + ", ".join(f"{n} {KIND_NAMES[k]}" for k, n in enumerate(counts) if n))
    if getattr(args, "raised", 0):
        print(f"  limits above an aerodrome made feet above sea level: {args.raised}")
    for why, n in sorted(left.items()):
        print(f"  left out, {why}: {n}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = parser.add_subparsers(dest="command", required=True)
    b = sub.add_parser("build")
    b.add_argument("store")
    b.add_argument("--assets", default=ASSETS, help="the folder holding the two GeoJSON files")
    b.add_argument("--airports", default=os.path.join(os.path.dirname(ASSETS), "ourairports", "airports.csv"),
                   help="OurAirports' airports.csv, for the elevation of a control zone's aerodrome")
    b.add_argument("--dah", default=os.path.join(os.path.dirname(ASSETS), "dah", "dah-airspace.json"),
                   help="Canada's airspace as tools/dah.py reads it from the Designated Airspace Handbook")
    b.add_argument("--openaip", default=os.path.join(os.path.dirname(ASSETS), "openaip", "ca_asp.geojson"),
                   help="openAIP's export of Canada's airspace (CC BY-NC 4.0)")
    b.add_argument("--canada", choices=("auto", "dah", "openaip", "faa"), default="auto",
                   help="where Canada's airspace comes from: the handbook when it has been parsed, else openAIP's "
                        "export when it is there, else the FAA's file (auto); or one of them by name")
    b.add_argument("--effective", help="the chart cycle's first day, yyyy-mm-dd (default: from the file's date)")
    b.add_argument("--tolerance", type=float, default=25, help="metres an outline may be thinned by")
    b.add_argument("--box", action="append", default=[], type=lambda s: tuple(int(round(float(v) * 1e6)) for v in s.split(",")),
                   help="south,west,north,east in degrees; may be given more than once")
    b.set_defaults(run=build)
    for name, run in (("seal", seal), ("verify", verify)):
        c = sub.add_parser(name)
        c.add_argument("files", nargs="+", help="airspace.bin files")
        c.set_defaults(run=run)
    args = parser.parse_args()
    args.run(args)


if __name__ == "__main__":
    main()
