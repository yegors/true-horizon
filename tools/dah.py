"""Canada's Class B, C, D and F airspace as polygons, read out of the Designated Airspace Handbook.

    python -I tools/dah.py parse HANDBOOK.pdf OUT.json [--quiet]

Input: the Designated Airspace Handbook, TP 1820E, as the PDF NAV CANADA publishes every 56 days (Transport
Canada TP 1820E, published by NAV CANADA; © NAV CANADA). The handbook describes airspace in prose with a
fixed vocabulary ("the area bounded by a line beginning at ... thence clockwise along the arc of a circle of
3 miles radius centred on ... to point of beginning"); this turns those descriptions into rings of points.

Needs installed: PyMuPDF (`fitz`), which reads the PDF as positioned text so that the paragraph numbers in the
margin, the page furniture and the sideways print can be told from the descriptions; and `shapely`, which
checks every outline and cuts the stated exclusions out of it. Nothing else, and no other file: the output
depends only on the PDF.

What is taken:
  Part 3, every part that is Class B, C or D: control zones (kind "CZ"), terminal control areas ("TCA"),
      military terminal control areas ("MTCA", cut into the altitude bands the handbook gives a class to: the
      Class B and Class D "equivalent" bands are kept) and whatever else is printed under one of those classes
      (a control area extension is "CAE", a transition area "TA").
  Part 5, all of it: danger areas ("CYD"), restricted areas ("CYR") and advisory areas ("CYA"), Class F.
What is left out: Class A, E and G; airways and RNAV routes; transponder airspace; the flight information
  regions; Part 6 (remotely piloted aircraft); and the blanket rule, repeated at the head of the transition
  area and control area extension sections, that controlled airspace above 12,500 ft is Class B.
The handbook's general rules are not applied to the outlines: a control zone is not cut out of the terminal
area above it, nor an active Class F area out of anything (handbook 1.1).

OUT.json:
  {"issue": "2026-10-29", "expires": "2026-12-24",
   "source": "Designated Airspace Handbook TP 1820E, issue 324, © NAV CANADA",
   "airspaces": [{
     "section":  "3.1.4-12",    the handbook's paragraph number; for Part 5, which has none, "5.2"
     "page":     41,             the page number printed at the foot of the page it starts on
     "kind":     "CZ" | "TCA" | "MTCA" | "CAE" | "TA" | "CYR" | "CYD" | "CYA",
     "class":    "B" | "C" | "D" | "F",
     "name":     "Pitt Meadows",  "province": "BC",
     "ident":    "CYA113(A)" for Class F, with an advisory area's activity letters; else "",
     "part":     "a", the lettered part of the entry, or the number of an "AREA 2:"; else "",
     "floor":    {"value": 0, "ref": "SFC" | "ASL" | "AGL" | "AAE" | "FL"},
     "ceiling":  {"value": 2500, "ref": "ASL" | "AGL" | "AAE" | "FL" | "UNL"},   a flight level as 230
     "limits":   the vertical limits as printed, e.g. "above 1200´ to 2500´", which keeps what the two numbers
                 cannot: "above", "below", the height above the aerodrome, "Ocsl higher by NOTAM",
     "times":    the time of designation as printed, or "" when continuous (the handbook gives none in Part 3),
     "activity": Class F: what the activity letters of an advisory area stand for, or the caption printed over a
                 restricted area's description ("AIR WEAPONS RANGE"); else "",
     "note":     "" or what was assumed or done to build it (see below),
     "rings":    [[[lat, lon], ...], ...]  degrees, WGS 84; the first ring is the outline, any more are holes;
                 each ring ends on its first point}],
   "skipped": [{"section", "page", "kind", "class", "name", "province", "ident", "part", "why"}]}

Several records can share a section: a Class F area designated in two layers (surface to 1500 ft continuously,
above that by NOTAM) is one record a layer; a military terminal area's part is one record a class band; an
outline that an exclusion cuts in two is one record a piece.

How an outline is built. Points are joined by geodesics on the WGS 84 ellipsoid (handbook 1.1: great circles),
with a point added every 30 NM so that a long side stays true on a flat map. An arc is stepped so that its
chords stay within 0.01 NM of it, about the centre and between the two points the handbook states; its
radius runs from the first point's distance from the centre to the second's, which are the stated radius to
within the handbook's rounding. An entry whose arc ends are more than 0.5 NM off the stated radius is
skipped. "Along latitude" follows the parallel. Miles are nautical; "statute miles" are converted.

Nothing is guessed. An entry goes to "skipped", with the reason, when its boundary follows the Canada/USA
border, a shoreline, a flight information region's boundary or another entry's, when it excludes something
that is not itself described, when its wording is not understood, or when the outline built does not close
or crosses itself. The border is followed in two cases only, and the record's "note" says so. Where it is the
49th parallel (Lake of the Woods to the Strait of Georgia) two stated points on it are joined along the
parallel, which is within a few hundred feet of the surveyed line. And where it is one straight line over
water (BORDER_LEGS: in the Strait of Georgia, Boundary Pass and Lake Ontario) two stated points on that line
are joined straight; each of those lines is shown by the handbook itself, three or four of whose border points
lie along it to within 0.001 NM. Limits that are not printed are filled from the handbook's own definitions,
and the note says so: a control zone with no stated top goes to 3000 ft above the aerodrome (glossary,
"Control Zones").

`parse` prints a summary: what was taken, by kind and class, and what was skipped and why.
"""
import argparse
import json
import math
import re
import sys
from collections import Counter
from datetime import datetime

SOURCE = "Designated Airspace Handbook TP 1820E, issue %s, © NAV CANADA"
PROVINCES = ("BC", "AB", "SK", "MB", "ON", "QC", "NB", "NS", "PE", "NL", "YT", "NT", "NU")
SECTION_KINDS = {"TRANSITION AREAS": "TA", "CONTROL AREA EXTENSIONS": "CAE", "TERMINAL CONTROL AREAS": "TCA",
                 "CONTROL ZONES": "CZ"}
CLASS_F = {"5.1": "CYD", "5.2": "CYR", "5.3": "CYA"}
# What the letters after an advisory area's number stand for, should the handbook's own table (Part 5,
# "Part d)") not be found.
ACTIVITY = {"A": "Acrobatic", "F": "Aircraft Test Area", "H": "Hang Gliding", "M": "Military Operations",
            "P": "Parachuting", "S": "Soaring", "T": "Training"}
FIELDS = ("Designated Altitude", "Time of Designation", "User/Controlling Agency", "User / Controlling Agency",
          "User Agency", "Controlling Agency", "Operating Procedures")
NM = 1852.0
STATUTE = 1609.344 / NM
ARC_SAG = 0.01          # NM a chord of an arc may lie inside it
SIDE = 30.0             # NM: longer straight sides get points along the geodesic
ARC_SLACK = 0.5         # NM an arc's stated ends may be off its stated radius before the entry is refused
CLOSE = 0.02            # NM the "point of beginning" may be from the first point
# The stretch of the Canada/USA border that is the 49th parallel: from Lake of the Woods west to where it
# turns south-east in the Strait of Georgia. The surveyed line wanders a few seconds of latitude about 49 N.
PARALLEL_49 = (48.9965, 49.0045, -123.3225, -95.16)
# Stretches of the border that are one straight line across open water, between two of the handbook's own
# border points. Each was found from the handbook: the other border points it states between the two ends
# lie on the geodesic joining them to within 0.001 NM (N48°53'54.46" W123°07'53.50"; N48°43'41.69"
# W123°08'48.26"; N43°37'59.32" W077°04'54.66" and N43°38'05.35" W077°58'39.38"), and the transition area
# "Strait of Georgia" draws the first two as plain lines.
BORDER_LEGS = (
    ("in the Strait of Georgia", "N49°00'07.50\" W123°19'20.10\"", "N48°49'52.40\" W123°00'30.60\""),
    ("in Boundary Pass", "N48°46'01.60\" W123°00'30.60\"", "N48°41'41.16\" W123°15'54.64\""),
    ("in Lake Ontario", "N43°37'52.06\" W076°47'47.98\"", "N43°37'52.06\" W078°41'26.00\""),
)
ON_LEG = 0.01           # NM a stated point may be off one of those lines and still be taken as on it

LAT =r"[NS]\s?\d{1,2}°\d{2}'\d{2}(?:\.\d+)?\""
LON = r"[EW]\s?\d{1,3}°\d{2}'\d{2}(?:\.\d+)?\""
COORD = re.compile(r"([NS])\s?(\d{1,2})°(\d{2})'(\d{2}(?:\.\d+)?)\"\s*([EW])\s?(\d{1,3})°(\d{2})'(\d{2}(?:\.\d+)?)\"")
COORD_ROW = re.compile(r"^(?:((?:i{1,3}|iv|v|vi{0,3})\))\s*)?(" + LAT + r"\s*" + LON + r")\s*(.*)$")
RADIUS_ROW = re.compile(r"^(\d+(?:\.\d+)?)\s+(statute\s+)?miles?\s+radius centred on\s*(.*)$")
MARGIN = re.compile(r"^\d\.(?:\d+(?:\.\d+)?(?:-\d+)?)?$")
ALT = r"(?:FL\s?\d{2,3}|\d[\d,]*\s?´?(?:\s?(?:ASL|AGL|AAE)\b)?(?:\s*\(\d[\d,]*\s?´?\s?AAE\))?)"
DESCRIPTION = re.compile(
    r"^(?:The |That |A )?(?:(?:[Cc]lass ([A-G]))\s+(equivalent\s+)?)?(?:controlled |military operations )?airspace\b"
    r"(.*?)\s*,?\s*(?:within|bounded)\b(.*)$")
BAND = re.compile(r"^Class ([A-G])\s+(?:equivalent|airspace)\s*[–-]\s*(.+)$")
IDENT = re.compile(r"^(CY[ADR])\s?(\d{3})((?:\s?\([A-Z]\))*)\s+(.+)$")


# ---- The ellipsoid ---------------------------------------------------------------------------
A_AXIS = 6378137.0
FLAT = 1 / 298.257223563
B_AXIS = A_AXIS * (1 - FLAT)


def inverse(lat1, lon1, lat2, lon2):
    """Distance in NM and the bearing at the first point, in degrees, of the geodesic to the second (Vincenty)."""
    if abs(lat1 - lat2) < 1e-12 and abs(lon1 - lon2) < 1e-12:
        return 0.0, 0.0
    u1 = math.atan((1 - FLAT) * math.tan(math.radians(lat1)))
    u2 = math.atan((1 - FLAT) * math.tan(math.radians(lat2)))
    width = math.radians(lon2 - lon1)
    su1, cu1, su2, cu2 = math.sin(u1), math.cos(u1), math.sin(u2), math.cos(u2)
    lam = width
    for _ in range(200):
        sl, cl = math.sin(lam), math.cos(lam)
        ss = math.hypot(cu2 * sl, cu1 * su2 - su1 * cu2 * cl)
        if ss == 0:
            return 0.0, 0.0
        cs = su1 * su2 + cu1 * cu2 * cl
        sigma = math.atan2(ss, cs)
        sa = cu1 * cu2 * sl / ss
        c2a = 1 - sa * sa
        c2m = cs - 2 * su1 * su2 / c2a if c2a else 0.0
        c = FLAT / 16 * c2a * (4 + FLAT * (4 - 3 * c2a))
        was, lam = lam, width + (1 - c) * FLAT * sa * (sigma + c * ss * (c2m + c * cs * (-1 + 2 * c2m * c2m)))
        if abs(lam - was) < 1e-13:
            break
    sl, cl = math.sin(lam), math.cos(lam)
    uu = c2a * (A_AXIS * A_AXIS - B_AXIS * B_AXIS) / (B_AXIS * B_AXIS)
    ka = 1 + uu / 16384 * (4096 + uu * (-768 + uu * (320 - 175 * uu)))
    kb = uu / 1024 * (256 + uu * (-128 + uu * (74 - 47 * uu)))
    ds = kb * ss * (c2m + kb / 4 * (cs * (-1 + 2 * c2m * c2m) - kb / 6 * c2m * (-3 + 4 * ss * ss) * (-3 + 4 * c2m * c2m)))
    bearing = math.degrees(math.atan2(cu2 * sl, cu1 * su2 - su1 * cu2 * cl)) % 360
    return B_AXIS * ka * (sigma - ds) / NM, bearing


def direct(lat, lon, bearing, miles):
    """The point so many NM along the geodesic leaving a point on a bearing (Vincenty)."""
    if miles == 0:
        return lat, lon
    az = math.radians(bearing)
    sa1, ca1 = math.sin(az), math.cos(az)
    tu1 = (1 - FLAT) * math.tan(math.radians(lat))
    cu1 = 1 / math.sqrt(1 + tu1 * tu1)
    su1 = tu1 * cu1
    sigma1 = math.atan2(tu1, ca1)
    sa = cu1 * sa1
    c2a = 1 - sa * sa
    uu = c2a * (A_AXIS * A_AXIS - B_AXIS * B_AXIS) / (B_AXIS * B_AXIS)
    ka = 1 + uu / 16384 * (4096 + uu * (-768 + uu * (320 - 175 * uu)))
    kb = uu / 1024 * (256 + uu * (-128 + uu * (74 - 47 * uu)))
    base = miles * NM / (B_AXIS * ka)
    sigma = base
    for _ in range(200):
        c2m = math.cos(2 * sigma1 + sigma)
        ss, cs = math.sin(sigma), math.cos(sigma)
        ds = kb * ss * (c2m + kb / 4 * (cs * (-1 + 2 * c2m * c2m) - kb / 6 * c2m * (-3 + 4 * ss * ss) * (-3 + 4 * c2m * c2m)))
        was, sigma = sigma, base + ds
        if abs(sigma - was) < 1e-13:
            break
    c2m = math.cos(2 * sigma1 + sigma)
    ss, cs = math.sin(sigma), math.cos(sigma)
    lat2 = math.atan2(su1 * cs + cu1 * ss * ca1, (1 - FLAT) * math.hypot(sa, su1 * ss - cu1 * cs * ca1))
    lam = math.atan2(ss * sa1, cu1 * cs - su1 * ss * ca1)
    c = FLAT / 16 * c2a * (4 + FLAT * (4 - 3 * c2a))
    width = lam - (1 - c) * FLAT * sa * (sigma + c * ss * (c2m + c * cs * (-1 + 2 * c2m * c2m)))
    return math.degrees(lat2), lon + math.degrees(width)


# ---- The PDF as rows of text -----------------------------------------------------------------
class Row:
    """One printed line: its page, its paragraph number from the margin, and its text."""
    __slots__ = ("page", "printed", "y", "x", "margin", "text", "bold", "cells")

    def __init__(self, page, y, cells):
        self.page, self.y, self.printed = page, y, None
        self.margin = ""
        if cells[0][0] < 100 and MARGIN.match(cells[0][1]):
            self.margin = cells[0][1]
            cells = cells[1:]
        self.cells = cells
        self.x = cells[0][0] if cells else 0
        self.text = " ".join(" ".join(c[1] for c in cells).split())
        self.bold = bool(cells) and all(c[2] for c in cells)


def read_rows(path):
    """The handbook's upright text as rows, without the running heads and feet; and its first page's text."""
    import fitz  # PyMuPDF

    doc = fitz.open(path)
    rows, cover = [], ""
    for index in range(len(doc)):
        cells, printed = [], None
        for block in doc[index].get_text("dict")["blocks"]:
            if block.get("type") != 0:
                continue
            for line in block["lines"]:
                if abs(line["dir"][0] - 1) > 0.01 or abs(line["dir"][1]) > 0.01:
                    continue  # The print that runs up the page's edges.
                spans = [s for s in line["spans"] if s["text"].strip()]
                if not spans:
                    continue
                text = "".join(s["text"] for s in line["spans"]).strip()
                x, y = line["bbox"][0], line["bbox"][1]
                if index == 0:
                    cover += text + "\n"
                if y > 715:
                    if y < 731 and text.isdigit():
                        printed = int(text)
                    continue
                if y < 60:
                    continue
                cells.append((round(y, 1), round(x, 1), text, "Bold" in spans[0]["font"]))
        cells.sort()
        lines = []
        for y, x, text, bold in cells:
            if lines and abs(lines[-1][0] - y) < 3.0:
                lines[-1][1].append((x, text, bold))
            else:
                lines.append((y, [(x, text, bold)]))
        for y, line in lines:
            row = Row(index + 1, y, sorted(line))
            row.printed = printed
            if row.cells or row.margin:
                rows.append(row)
        for row in rows[::-1]:
            if row.page != index + 1:
                break
            row.printed = printed
    return rows, cover


def issue_of(cover):
    """The issue number and its two dates, from the title page."""
    number = re.search(r"ISSUE\s+NO\.?\s*(\d+)", cover)
    effective = re.search(r"EFFECTIVE\s+\d{4}Z\s+(\d{1,2}\s+[A-Z]+\s+\d{4})", cover)
    following = re.search(r"Next Issue:\s*(\d{1,2}\s+[A-Za-z]+\s+\d{4})", cover)

    def iso(found):
        if not found:
            return ""
        try:
            return datetime.strptime(" ".join(found.group(1).title().split()), "%d %B %Y").strftime("%Y-%m-%d")
        except ValueError:
            return ""

    return (number.group(1) if number else "?"), iso(effective), iso(following)


# ---- What a description is made of -----------------------------------------------------------
class Unbuildable(Exception):
    pass


class Item:
    """A row of a description's table: a point with what follows it, or a radius."""
    __slots__ = ("kind", "lat", "lon", "said", "labels", "then", "miles", "mark")

    def __repr__(self):
        return self.said


def degrees(hemi, d, m, s):
    value = int(d) + int(m) / 60 + float(s) / 3600
    return -value if hemi in "SW" else value


def item_of(text):
    """A table row as an Item, or None when the row is prose."""
    m = COORD_ROW.match(text)
    if m:
        c = COORD.match(m.group(2))
        it = Item()
        it.kind, it.mark, it.said = "point", m.group(1) or "", " ".join(m.group(2).split())
        it.lat, it.lon = degrees(*c.group(1, 2, 3, 4)), degrees(*c.group(5, 6, 7, 8))
        it.labels, it.then, it.miles = [], [], 0.0
        for piece in (p.strip() for p in m.group(3).split("\\")):
            if it.then or re.match(r"^(thence\b|then\b|to\b|(the )?point of beginning|and$)", piece):
                it.then.append(piece)
            elif piece:
                it.labels.append(piece)
        it.then = " ".join(" ".join(it.then).split())
        return it
    m = RADIUS_ROW.match(text)
    if m:
        it = Item()
        it.kind, it.mark, it.said, it.labels, it.then = "radius", "", text, [], m.group(3).strip()
        it.lat = it.lon = 0.0
        it.miles = float(m.group(1)) * (STATUTE if m.group(2) else 1.0)
        return it
    return None


def step_of(said):
    """What the words after a point say about the way to the next one."""
    if not said:
        return ("none",)
    if re.fullmatch(r"(the )?point of beginnings?\.?", said):
        return ("end",)
    if said == "to":
        return ("line",)
    m = re.fullmatch(r"thence (counter-? ?clockwise|clockwise) (?:along|around) (?:the |an? )?arc(?: of)?(?: an?| the)?"
                     r"(?: circle)?(?: of)?", said)
    if m:
        return ("arc", m.group(1) == "clockwise")
    if re.fullmatch(r"thence [\w-]+ along (?:the )?(?:latitude " + LAT + "|" + LAT + r" (?:parallel of )?latitude) ?to", said):
        return ("parallel",)
    if re.fullmatch(r"thence [\w-]+ along (?:the )?(?:longitude " + LON + "|" + LON + r" meridian(?: of longitude)?) ?to", said):
        return ("line",)  # A meridian is a geodesic.
    if re.fullmatch(r"thence(?: [\w-]+(?: and [\w-]+)?)? along the Can/USA (?:bdry|border|boundary) ?to", said):
        return ("border",)
    m = re.fullmatch(r"then(?:ce)? (.+?) ?to", said)
    if m:
        return ("follow", m.group(1))
    return ("unknown", said)


def side(p, q):
    """The points of the geodesic from p up to, not including, q."""
    miles, bearing = inverse(p[0], p[1], q[0], q[1])
    pieces = max(1, int(math.ceil(miles / SIDE)))
    return [p] + [direct(p[0], p[1], bearing, miles * k / pieces) for k in range(1, pieces)]


def along(p, q):
    """The points from p up to, not including, q, holding latitude (running evenly from p's to q's)."""
    miles = abs(q[1] - p[1]) * 60 * math.cos(math.radians((p[0] + q[0]) / 2))
    pieces = max(1, int(math.ceil(miles / 5.0)))
    return [(p[0] + (q[0] - p[0]) * k / pieces, p[1] + (q[1] - p[1]) * k / pieces) for k in range(pieces)]


def arc_step(miles):
    """Degrees between an arc's points for its chords to stay within ARC_SAG of it."""
    return min(10.0, math.degrees(2 * math.acos(max(0.0, 1 - ARC_SAG / max(miles, 2 * ARC_SAG)))))


def arc(p, centre, miles, q, clockwise, slack):
    """The points of the arc about centre from p up to, not including, q."""
    d1, b1 = inverse(centre[0], centre[1], p[0], p[1])
    d2, b2 = inverse(centre[0], centre[1], q[0], q[1])
    off = max(abs(d1 - miles), abs(d2 - miles))
    slack.append(off)
    if off > ARC_SLACK:
        raise Unbuildable("an arc's ends are %.1f and %.1f NM from its centre, not the %g NM stated" % (d1, d2, miles))
    sweep = (b2 - b1) % 360 if clockwise else (b1 - b2) % 360
    if sweep < 1e-9 and inverse(p[0], p[1], q[0], q[1])[0] < CLOSE:
        sweep = 360.0
    pieces = max(1, int(math.ceil(sweep / arc_step(miles))))
    out = [p]
    for k in range(1, pieces):
        t = k / pieces
        bearing = b1 + sweep * t if clockwise else b1 - sweep * t
        out.append(direct(centre[0], centre[1], bearing % 360, d1 + (d2 - d1) * t))
    return out


def circle(centre, miles):
    pieces = int(math.ceil(360 / arc_step(miles)))
    ring = [direct(centre[0], centre[1], 360.0 * k / pieces, miles) for k in range(pieces)]
    return ring + ring[:1]


def on_49(p):
    return PARALLEL_49[0] <= p[0] <= PARALLEL_49[1] and PARALLEL_49[2] <= p[1] <= PARALLEL_49[3]


def off_line(p, a, b):
    """How far p lies to the side of the geodesic from a to b, and how far along it from a, in NM."""
    radius = 6371008.8 / NM
    out, toward = inverse(a[0], a[1], p[0], p[1])
    if out == 0:
        return 0.0, 0.0
    turn = math.radians(toward - inverse(a[0], a[1], b[0], b[1])[1])
    across = math.asin(math.sin(out / radius) * math.sin(turn)) * radius
    run = math.acos(max(-1.0, min(1.0, math.cos(out / radius) / math.cos(across / radius)))) * radius
    return abs(across), run if math.cos(turn) >= 0 else -run


def border_leg(p, q):
    """Where the border is one straight line that p and q both lie on (BORDER_LEGS), or ""."""
    for where, first, last in BORDER_LEGS:
        a, b = item_of(first), item_of(last)
        a, b = (a.lat, a.lon), (b.lat, b.lon)
        length = inverse(a[0], a[1], b[0], b[1])[0]
        for point in (p, q):
            across, run = off_line(point, a, b)
            if across > ON_LEG or not -ON_LEG <= run <= length + ON_LEG:
                break
        else:
            return where
    return ""


def outline(items, notes, slack):
    """The closed ring a "line beginning at" table describes."""
    if not items or items[0].kind != "point":
        raise Unbuildable("no points were found under its description")
    first = (items[0].lat, items[0].lon)
    ring, i = [], 0
    while True:
        it = items[i]
        if it.kind != "point":
            raise Unbuildable("a radius stands where a point was expected (%s)" % it.said)
        p = (it.lat, it.lon)
        step = step_of(it.then)
        if step[0] == "end" or (step[0] == "none" and i == len(items) - 1 and i > 0):
            gap = inverse(p[0], p[1], first[0], first[1])[0]
            if step[0] == "none" and gap > CLOSE:
                raise Unbuildable("its outline is not said to return to its beginning (it stops at %s)" % it.said)
            if gap > CLOSE:
                raise Unbuildable("its point of beginning, %s, is %.2f NM from its first point" % (it.said, gap))
            if i != len(items) - 1:
                raise Unbuildable("more points follow its point of beginning")
            break
        if i == len(items) - 1:
            raise Unbuildable("its description ends after %s without closing" % it.said)
        if step[0] == "arc":
            if i + 3 >= len(items) or items[i + 1].kind != "radius" or items[i + 2].kind != "point" or items[i + 3].kind != "point":
                raise Unbuildable("an arc after %s is not followed by a radius, a centre and an end" % it.said)
            centre, end = items[i + 2], items[i + 3]
            if step_of(centre.then)[0] != "line":
                raise Unbuildable("an arc's centre %s is followed by \"%s\"" % (centre.said, centre.then))
            ring += arc(p, (centre.lat, centre.lon), items[i + 1].miles, (end.lat, end.lon), step[1], slack)
            i += 3
            continue
        nxt = items[i + 1]
        if nxt.kind != "point":
            raise Unbuildable("a radius follows %s without an arc" % it.said)
        q = (nxt.lat, nxt.lon)
        if step[0] == "line":
            ring += side(p, q)
        elif step[0] == "parallel":
            if abs(p[0] - q[0]) > 1e-4:
                raise Unbuildable("\"%s\" joins points of different latitude" % it.then)
            ring += along(p, q)
        elif step[0] == "border":
            where = border_leg(p, q)
            if on_49(p) and on_49(q):
                ring += along(p, q)
                note = "The Canada/USA border, here the 49th parallel, is joined along the parallel between the points stated"
            elif where:
                ring += side(p, q)
                note = "The Canada/USA border %s, one straight line there, is joined straight between the points stated" % where
            else:
                raise Unbuildable("it follows the Canada/USA border from %s to %s" % (it.said, nxt.said))
            if note not in notes:
                notes.append(note)
        elif step[0] == "follow":
            raise Unbuildable("its boundary runs %s from %s to %s" % (step[1], it.said, nxt.said))
        else:
            raise Unbuildable("the words after %s are not understood: \"%s\"" % (it.said, it.then))
        i += 1
    if len(ring) < 3:
        raise Unbuildable("its outline has fewer than three points")
    return ring + ring[:1]


def stadium(items, slack):
    """The area "bounded by lines tangent to circles of" one radius about two centres."""
    if len(items) != 3 or [it.kind for it in items] != ["radius", "point", "point"] or items[1].then != "and":
        raise Unbuildable("its tangent circles are not a radius and two centres")
    miles, a, b = items[0].miles, (items[1].lat, items[1].lon), (items[2].lat, items[2].lon)
    apart, out = inverse(a[0], a[1], b[0], b[1])
    back = (inverse(b[0], b[1], a[0], a[1])[1] + 180) % 360
    pieces = max(2, int(math.ceil(180 / arc_step(miles))))
    ring = [direct(a[0], a[1], (out + 90 + 180 * k / pieces) % 360, miles) for k in range(pieces + 1)]
    ring += [direct(b[0], b[1], (back - 90 + 180 * k / pieces) % 360, miles) for k in range(pieces + 1)]
    return ring + ring[:1]


def shape_of(desc, items, notes, slack):
    """The ring of one description: a circle, tangent circles, or a line through its points."""
    if any(it.mark for it in items):
        raise Unbuildable("it is described as several outlines (i, ii ...)")
    said = desc.lower()
    if "tangent to circles" in said:
        return stadium(items, slack)
    m = re.search(r"circle of(?:\s+(\d+(?:\.\d+)?)\s+(statute\s+)?miles?)?", desc)
    if m:
        miles = float(m.group(1)) * (STATUTE if m.group(2) else 1.0) if m.group(1) else None
        rest = list(items)
        if rest and rest[0].kind == "radius":
            if miles is not None:
                raise Unbuildable("its circle is given two radii")
            miles = rest.pop(0).miles
        if miles is None or len(rest) != 1 or rest[0].kind != "point":
            raise Unbuildable("its circle is not a radius and one centre")
        if rest[0].then == "to":
            notes.append("A \"to\" with nothing after it follows the circle's centre in the handbook")
        elif rest[0].then not in ("", "and"):
            raise Unbuildable("the words after its circle's centre are not understood: \"%s\"" % rest[0].then)
        return circle((rest[0].lat, rest[0].lon), miles)
    if "line beginning at" in said:
        return outline(items, notes, slack)
    raise Unbuildable("its description is not a line or a circle: \"%s\"" % desc)


# ---- Vertical limits -------------------------------------------------------------------------
def altitude(text):
    """One printed altitude as (value, ref, the height above the aerodrome if given)."""
    text = text.strip()
    m = re.fullmatch(r"FL\s?(\d{2,3})", text)
    if m:
        return int(m.group(1)), "FL", None
    m = re.fullmatch(r"(\d[\d,]*)\s?´?(?:\s?(ASL|AGL|AAE))?(?:\s*\((\d[\d,]*)\s?´?\s?AAE\))?", text)
    return int(m.group(1).replace(",", "")), m.group(2) or "ASL", int(m.group(3).replace(",", "")) if m.group(3) else None


def feet(limit):
    """A limit as feet above sea level for comparing, or None when it is measured from the ground."""
    if limit is None:
        return None
    value, ref = limit[0], limit[1]
    return value * 100 if ref == "FL" else value if ref == "ASL" else None


PART3_LIMITS = re.compile(
    r"^(?:(from|above|extending upwards from|extending above)\s+)?(" + ALT + r")?\s*(?:to\s+(below\s+)?(" + ALT + r"))?$")
PART5_LIMITS = re.compile(
    r"^(?:(Surface)|(?:(above|from)\s+)?(" + ALT + r"))\s*(?:to\s+(below\s+)?(?:(unlimited)|(as specified by NOTAM)|(" + ALT
    + r"))|(and above))\s*(.*)$", re.I)
BAND_LIMITS = re.compile(
    r"^(?:(above|below|at and below)\s+)?(" + ALT + r")\s*(?:to\s+(below\s+)?(" + ALT + r")|(and below))?"
    r"(?:\s+inclusive|\s+and unless otherwise specified)?$", re.I)


def part3_limits(said):
    """A Part 3 description's limits as (floor, ceiling), each (value, ref, exclusive) or None when not printed."""
    said = " ".join(said.split()).strip(" ,")
    if not said:
        return None, None
    m = PART3_LIMITS.match(said)
    if not m or not (m.group(2) or m.group(4)):
        raise Unbuildable("its limits are not understood: \"%s\"" % said)
    floor = ceiling = None
    if m.group(2):
        value, ref, _ = altitude(m.group(2))
        floor = (value, ref, (m.group(1) or "").endswith("above"))
    elif m.group(1):
        raise Unbuildable("its limits are not understood: \"%s\"" % said)
    if m.group(4):
        value, ref, _ = altitude(m.group(4))
        ceiling = (value, ref, bool(m.group(3)))
        if floor is None:
            floor = (0, "SFC", False)
    return floor, ceiling


def part5_limits(said):
    """A "Designated Altitude" as (floor, ceiling, note)."""
    said = " ".join(said.split())
    m = PART5_LIMITS.match(said)
    if not m:
        raise Unbuildable("its designated altitude is not understood: \"%s\"" % said)
    if m.group(1):
        floor = (0, "SFC", False)
    else:
        value, ref, _ = altitude(m.group(3))
        floor = (value, ref, (m.group(2) or "").lower() == "above")
    note = ""
    if m.group(5) or m.group(8):
        ceiling = (0, "UNL", False)
    elif m.group(6):
        ceiling = (0, "UNL", False)
        note = "Its ceiling is \"as specified by NOTAM\": given here as unlimited"
    else:
        value, ref, _ = altitude(m.group(7))
        ceiling = (value, ref, bool(m.group(4)))
    rest = m.group(9).strip(" ,;")
    if rest and not re.match(r"^(Ocsl|or as specified)\b", rest):
        raise Unbuildable("its designated altitude is not understood: \"%s\"" % said)
    return floor, ceiling, note


def band_of(cls, said):
    """A "Class B equivalent – Above 12,500´ to below 18,000´" line as (class, floor, ceiling, text)."""
    m = BAND_LIMITS.match(" ".join(said.split()))
    if not m:
        return cls, None, None, said
    word = (m.group(1) or "").lower()
    value, ref, _ = altitude(m.group(2))
    first = (value, ref, word in ("above", "below"))
    if word in ("below", "at and below") or m.group(5):
        return cls, None, (first[0], first[1], word == "below"), said
    if m.group(4):
        value, ref, _ = altitude(m.group(4))
        return cls, first, (value, ref, bool(m.group(3))), said
    return cls, first, None, said


def limit_json(limit):
    return {"value": limit[0], "ref": limit[1]}


def limit_words(floor, ceiling):
    def one(limit, word):
        if limit[1] == "SFC":
            return "surface"
        if limit[1] == "UNL":
            return "unlimited"
        text = "FL%d" % limit[0] if limit[1] == "FL" else "%s´%s" % (format(limit[0], ","), "" if limit[1] == "ASL" else " " + limit[1])
        return (word + " " if limit[2] else "") + text
    return "%s to %s" % (one(floor, "above"), one(ceiling, "below"))


# ---- Part 3 ----------------------------------------------------------------------------------
class Part:
    """One description with its table, its exclusions, and whatever else was printed under it."""

    def __init__(self, row, letter, desc):
        self.section, self.page = row.margin, row.printed
        self.letter, self.desc = letter, desc
        self.items, self.exclusions, self.fields, self.stray = [], [], [], []
        self.open = not desc.rstrip().endswith(":")   # Its sentence runs on to the next line.
        self.caption = ""


class Entry:
    def __init__(self, row, kind, name, province):
        self.section, self.page = row.margin, row.printed
        self.kind, self.name, self.province = kind, name, province
        self.cls, self.bands, self.parts = "", [], []
        self.ident, self.letters = "", ""


def name_of(title):
    """An entry's title as (name, province, its type if the title says, its class if the title says)."""
    title = " ".join(title.rstrip(":").split())
    kind = ""
    m = re.search(r"\s(MTCA|TCA|CAE)\b", title)
    if m:
        kind = m.group(1)
        title = (title[:m.start()] + title[m.end():]).strip()
    cls = ""
    m = re.search(r"\(Class ([A-G]) equivalent\)", title)
    if m:
        cls = m.group(1)
        title = (title[:m.start()] + title[m.end():]).strip()
    province = ""
    found = re.findall(r",\s*([A-Z]{2})\b", title)
    for p in found:
        if p in PROVINCES:
            province = p
            break
    else:
        province = found[0] if found else ""
    name = re.sub(r",\s*[A-Z]{2}\b", "", title)
    return " ".join(name.split()).strip(" ,"), province, kind, cls


def letter_of(text):
    m = re.match(r"^([a-z])\)\s*(.*)$", text)
    return (m.group(1), m.group(2)) if m else ("", text)


def read_part3(rows):
    """The entries of Part 3's transition area, control area extension, terminal area and control zone sections."""
    entries = []
    kind = None             # Of the section being read, or None for one that is not taken.
    heading = ""            # The bold "Class C" the entries stand under.
    section_bands = []
    entry = part = target = None
    excluding = None        # The exclusion being read: {"said", "items"}.
    noting = False
    inside = False
    for row in rows:
        text = row.text
        if row.bold and re.match(r"^\d\.$", row.margin):
            inside = row.margin == "3."
            if not inside and entries:
                break
            continue
        if not inside:
            continue
        if row.bold and re.match(r"^3\.\d(\.\d+)?$", row.margin):
            kind = SECTION_KINDS.get(text)
            heading, section_bands, entry, part, target, excluding, noting = "", [], None, None, None, None, False
            continue
        if kind is None:
            continue
        if row.bold:
            m = re.fullmatch(r"Class ([A-G])", text)
            if m:
                heading, entry, part, target, excluding, noting = m.group(1), None, None, None, None, False
            continue
        it = item_of(text)
        if it is not None:
            if target is not None:
                target.append(it)
            noting = False
            continue
        letter, body = letter_of(text)
        m = BAND.match(body)
        if m:
            band = band_of(m.group(1), m.group(2))
            (entry.bands if entry is not None and (letter or entry.kind == "MTCA") else section_bands).append(band)
            part = target = excluding = None
            noting = False
            continue
        if part is not None and part.open and not row.margin and not letter:
            part.desc = part.desc + " " + text
            part.open = not text.rstrip().endswith(":")
            continue
        if excluding is not None and excluding["open"] and not row.margin:
            excluding["said"] += " " + text
            excluding["open"] = not text.rstrip().endswith((":", "."))
            continue
        if re.match(r"^Excluding\b", text) and part is not None:
            excluding = {"said": text, "items": [], "open": False}
            excluding["open"] = bool(re.search(r"\b(bounded by|circle of)\b", text)) and not text.rstrip().endswith(":")
            part.exclusions.append(excluding)
            target, noting = excluding["items"], False
            continue
        if excluding is not None and re.match(r"^(i{1,3}|iv|v)\)\s", text) and not row.margin:
            excluding = {"said": "Excluding " + text, "items": [], "open": False}
            part.exclusions.append(excluding)
            target = excluding["items"]
            continue
        if re.match(r"^Note\b", text):
            noting = True
            if part is not None:
                part.stray.append(text)
            continue
        if noting and not row.margin:
            if part is not None:
                part.stray[-1] += " " + text
            continue
        noting = False
        if re.search(r"\bairspace\b", body, re.I):
            if entry is None:
                entry = Entry(row, kind, "", "")
                entries.append(entry)
            part = Part(row, letter, body)
            part.heading, part.section_bands = heading, list(section_bands)
            entry.parts.append(part)
            target, excluding = part.items, None
            continue
        if text.endswith(":") and row.margin:
            name, province, said_kind, said_class = name_of(text)
            entry = Entry(row, said_kind or kind, name, province)
            entry.cls = said_class
            entries.append(entry)
            part = target = excluding = None
            continue
        if part is not None:
            part.stray.append(text)
    return entries


def compare(a, b):
    """-1, 0 or 1 as limit a lies below, at or above b; None when one is measured from the ground and it matters."""
    fa, fb = feet(a), feet(b)
    if fa is not None and fb is not None:
        return (fa > fb) - (fa < fb)
    if a[1] in ("SFC", "AGL", "AAE") and fb is not None and a[0] + 5000 <= fb:
        return -1  # So low above the ground that it is below the other wherever the handbook uses it.
    if b[1] in ("SFC", "AGL", "AAE") and fa is not None and b[0] + 5000 <= fa:
        return 1
    return None


def slices(floor, ceiling, bands, wanted):
    """The pieces of a part's height that fall in each wanted class band: (class, floor, ceiling, band text)."""
    out = []
    for cls, low, high, said in bands:
        if cls not in wanted:
            continue
        f, c = floor, ceiling
        if low is not None:
            order = compare(f, low) if f is not None else -1
            if order is None:
                raise Unbuildable("its floor cannot be set against the Class %s band (%s)" % (cls, said))
            if order <= 0:
                f = low
        if high is not None:
            order = compare(c, high) if c is not None else 1
            if order is None:
                raise Unbuildable("its ceiling cannot be set against the Class %s band (%s)" % (cls, said))
            if order >= 0:
                c = high
        if f is None or c is None:
            raise Unbuildable("the Class %s band (%s) leaves it without a floor or a ceiling" % (cls, said))
        order = compare(f, c)
        if order is None:
            raise Unbuildable("its floor and ceiling cannot be compared in the Class %s band" % cls)
        if order < 0:
            out.append((cls, f, c, said))
    return out


def part3_layers(entry, part):
    """What a Part 3 part is to be written as: a list of (class, floor, ceiling, limits text, note).

    Empty when the part is not Class B, C or D. Raises Unbuildable when it is but cannot be given limits."""
    m = DESCRIPTION.match(part.desc)
    if not m:
        if entry.cls in "BCD" and entry.cls or part.heading in ("B", "C", "D"):
            raise Unbuildable("its description is not understood: \"%s\"" % part.desc)
        return []
    said_class, said = m.group(1), m.group(3)
    if re.search(r"\b(lying below|radar coverage)\b", part.desc):
        return []
    if said_class and said_class not in "BCD":
        return []
    cls = said_class or ""
    if not cls and entry.bands:
        if not any(b[0] in "BCD" for b in entry.bands):
            return []
        floor, ceiling = part3_limits(said)
        out = []
        for band_class, f, c, band in slices(floor, ceiling, entry.bands, "BCD"):
            note = "Class %s is the band \"%s\" of the entry; the part is printed as \"%s\"" % (
                band_class, " ".join(band.split()), " ".join(said.split()) or "no limits")
            out.append((band_class, f, c, limit_words(f, c), note))
        return out
    if not cls:
        cls = entry.cls or part.heading
    if cls not in ("B", "C", "D"):
        return []   # Class E, or only the blanket Class B above 12,500 ft of the section's heading.
    floor, ceiling = part3_limits(said)
    notes = []
    if entry.kind == "CZ":
        if floor is None:
            floor = (0, "SFC", False)
        if ceiling is None:
            ceiling = (3000, "AAE", False)
            notes.append("No ceiling is printed: 3000 ft above the aerodrome, the handbook's rule for a control zone")
    else:
        bands = [b for b in part.section_bands if b[0] == "B" and b[1] is not None]
        if cls == "B" and floor is None and bands:
            floor = bands[0][1]
            notes.append("No floor is printed: Class B begins above 12,500 ft (the section's heading)")
        if cls == "B" and ceiling is None:
            ceiling = (18000, "ASL", True)
            notes.append("No ceiling is printed: Class B ends below 18,000 ft (glossary, Class B)")
        if cls in "CD" and ceiling is None and bands and floor is not None and compare(floor, bands[0][1]) == -1:
            ceiling = (bands[0][1][0], bands[0][1][1], False)
            notes.append("No ceiling is printed: Class B begins above 12,500 ft (the section's heading)")
        if floor is None or ceiling is None:
            raise Unbuildable("its %s is not printed" % ("floor" if floor is None else "ceiling"))
    return [(cls, floor, ceiling, " ".join(said.split()).strip(" ,"), "; ".join(notes))]


# ---- Part 5 ----------------------------------------------------------------------------------
def read_part5(rows):
    """Part 5's entries, and the meaning of the advisory areas' activity letters."""
    entries, letters = [], {}
    section = None
    entry = part = target = excluding = None
    field = None
    caption = area = ""
    for row in rows:
        text = row.text
        if row.bold and re.match(r"^\d\.$", row.margin):
            if row.margin != "5." and (entries or section):
                break
            continue
        if row.bold and row.margin in CLASS_F:
            section = row.margin
            continue
        if section is None:
            m = re.fullmatch(r"([A-Z]) - ([A-Z][A-Za-z ]+)", text)
            if m:
                letters[m.group(1)] = m.group(2).strip()
            continue
        m = IDENT.match(text) if row.bold and row.x < 120 else None
        if m:
            name, province, _, _ = name_of(m.group(4))
            entry = Entry(row, CLASS_F[section], name, province)
            entry.section = section
            entry.ident = m.group(1) + m.group(2) + m.group(3).replace(" ", "")
            entry.letters = re.findall(r"\(([A-Z])\)", m.group(3))
            entries.append(entry)
            part = target = excluding = field = None
            caption = area = ""
            continue
        if entry is None:
            continue
        if row.bold and row.x < 120 and part is None and not entry.parts:
            entry.name = (entry.name + " " + name_of(text)[0]).strip()   # A title in two lines.
            entry.province = entry.province or name_of(text)[1]
            continue
        it = item_of(text)
        if it is not None:
            if target is not None:
                target.append(it)
            field = None
            continue
        label = next((f for f in FIELDS if row.cells and row.cells[0][1] == f), None)
        if label:
            value = " ".join(" ".join(c[1] for c in row.cells[1:]).split())
            field = [label.replace(" / ", "/"), re.sub(r"^[–-]\s*", "", value)]
            if part is not None:
                part.fields.append(field)
            target = excluding = None
            continue
        if field is not None and row.x > 200:
            field[1] = (field[1] + " " + text).strip()
            continue
        field = None
        if part is not None and part.open and not part.fields:
            part.desc += " " + text
            part.open = not text.rstrip().endswith(":")
            continue
        if re.match(r"^Excluding\b", text) and part is not None:
            excluding = {"said": text, "items": [], "open": False}
            part.exclusions.append(excluding)
            target = excluding["items"]
            continue
        if excluding is not None and re.match(r"^(i{1,3}|iv|v)\)\s", text):
            if excluding["said"].rstrip() == "Excluding:" and not excluding["items"]:
                excluding["said"] = "Excluding " + text
            else:
                excluding = {"said": "Excluding " + text, "items": [], "open": False}
                part.exclusions.append(excluding)
                target = excluding["items"]
            continue
        if re.search(r"\bairspace\b", text, re.I) and re.search(r"\bbounded\b", text):
            part = Part(row, area, text)
            part.caption = caption
            part.section = section
            entry.parts.append(part)
            target, excluding = part.items, None
            continue
        m = re.fullmatch(r"AREA (\w+):", text)
        if m:
            area = m.group(1)
            part = target = excluding = None
            continue
        if text.endswith(":") and row.x < 120:
            caption = text.rstrip(":").strip()
            part = target = excluding = None
            continue
        if part is not None:
            part.stray.append(text)
    return entries, letters


def part5_layers(part):
    """A Part 5 part's layers: (floor, ceiling, limits text, times, note, the latitude it lies south or north of)."""
    pairs, pending = [], None
    for label, value in part.fields:
        if label == "Designated Altitude":
            if pending is not None:
                pairs.append((pending, None))
            pending = value
        elif label == "Time of Designation":
            if pending is None and pairs and pairs[-1][1] is None:
                pairs[-1] = (pairs[-1][0], value)
            else:
                pairs.append((pending, value))
                pending = None
    if pending is not None:
        pairs.append((pending, None))
    if not pairs:
        raise Unbuildable("no designated altitude is printed for it")
    # An altitude with no time of its own shares the one that follows it.
    for i in range(len(pairs) - 2, -1, -1):
        if pairs[i][1] is None:
            pairs[i] = (pairs[i][0], pairs[i + 1][1])
    out = []
    for said, when in pairs:
        if said is None:
            raise Unbuildable("a time of designation is printed without an altitude")
        cut = None
        m = re.match(r"^(South|North) of latitude ([NS])(\d{1,2})°(\d{2})'(?:(\d{2}(?:\.\d+)?)\")?,\s*(.*)$", said)
        text = said
        if m:
            cut = (m.group(1), degrees(m.group(2), m.group(3), m.group(4), m.group(5) or 0))
            text = m.group(6)
        floor, ceiling, note = part5_limits(text)
        when = " ".join((when or "").split())
        out.append((floor, ceiling, said, "" if re.fullmatch(r"Cont\.?", when) else when, note, cut))
    return out


# ---- Putting it together ---------------------------------------------------------------------
def planar(ring):
    """A ring as shapely wants it: x east, y north, in degrees."""
    return [(lon, lat) for lat, lon in ring]


def area_nm2(polygon):
    """A lon/lat polygon's area in square NM, roughly: enough to tell a sliver from a piece."""
    lat = polygon.centroid.y if not polygon.is_empty else 0.0
    return polygon.area * 3600 * math.cos(math.radians(lat))


def rings_of(polygon):
    def ring(coords):
        points = [[round(y, 6), round(x, 6)] for x, y in coords]
        tidy = [points[0]]
        for p in points[1:]:
            if p != tidy[-1]:
                tidy.append(p)
        if tidy[-1] != tidy[0]:
            tidy.append(tidy[0])
        return tidy
    return [ring(polygon.exterior.coords)] + [ring(hole.coords) for hole in polygon.interiors]


def checked(ring):
    """A ring as a shapely polygon; Unbuildable when it crosses itself."""
    from shapely.geometry import Polygon
    from shapely.validation import explain_validity

    polygon = Polygon(planar(ring))
    if not polygon.is_valid:
        raise Unbuildable("the outline built crosses itself (%s)" % explain_validity(polygon).lower())
    if polygon.area <= 0:
        raise Unbuildable("the outline built encloses nothing")
    return polygon


def build_part(entry, part, shapes, slack):
    """A part's polygons with its exclusions cut out: (list of shapely polygons, notes)."""
    from shapely.ops import unary_union

    notes = []
    for text in part.stray:
        if not re.match(r"^Note\b", text):
            raise Unbuildable("a line under it is not understood: \"%s\"" % text)
    if part.open:
        raise Unbuildable("its description is not understood: \"%s\"" % part.desc)
    polygon = checked(shape_of(part.desc, part.items, notes, slack))
    holes = []
    for ex in part.exclusions:
        said = " ".join(ex["said"].split())
        idents = re.findall(r"CY[ADR]\s?\d{3}", said)
        if ex["items"]:
            if re.search(r"\d\s?´|\bFL\s?\d|\bAGL\b|\bbelow\b|\babove\b", said):
                raise Unbuildable("it excludes airspace between heights only: \"%s\"" % said)
            holes.append(checked(shape_of(said, ex["items"], notes, slack)))
        if idents:
            for ident in idents:
                ident = ident.replace(" ", "")
                if not shapes.get(ident):
                    raise Unbuildable("it excludes %s, which could not be built" % ident)
                holes += shapes[ident]
        if not ex["items"] and not idents:
            raise Unbuildable("its exclusion is not described by points: \"%s\"" % said)
    pieces = [polygon]
    if holes:
        cut = polygon.difference(unary_union(holes))
        pieces = [g for g in getattr(cut, "geoms", [cut]) if g.geom_type == "Polygon" and area_nm2(g) > 0.02]
        if not pieces:
            raise Unbuildable("nothing is left of it after its exclusions")
        pieces.sort(key=lambda g: (-g.area, g.bounds))
        notes.append("Cut out of it: " + "; ".join(" ".join(ex["said"].split()).rstrip(".:") for ex in part.exclusions))
        if len(pieces) > 1:
            notes.append("The exclusions leave it in %d pieces, each a record" % len(pieces))
    return pieces, notes


def raw_shape(part, slack):
    """A part's outline before its exclusions, or None."""
    try:
        return checked(shape_of(part.desc, part.items, [], slack))
    except Unbuildable:
        return None


def parse(path):
    """The handbook as (document for OUT.json, what to print about it)."""
    from shapely.geometry import box

    rows, cover = read_rows(path)
    number, effective, expires = issue_of(cover)
    airspaces, skipped, slack = [], [], []
    left = Counter()

    def record(entry, part, cls, floor, ceiling, limits, times, activity, notes, polygon):
        airspaces.append({
            "section": part.section or entry.section, "page": part.page, "kind": entry.kind, "class": cls,
            "name": entry.name, "province": entry.province, "ident": entry.ident, "part": part.letter,
            "floor": limit_json(floor), "ceiling": limit_json(ceiling), "limits": limits,
            "times": times, "activity": activity, "note": "; ".join(n for n in notes if n),
            "rings": rings_of(polygon)})

    def skip(entry, part, cls, why):
        skipped.append({"section": part.section or entry.section, "page": part.page, "kind": entry.kind, "class": cls,
                        "name": entry.name, "province": entry.province, "ident": entry.ident, "part": part.letter,
                        "why": why[0].upper() + why[1:]})

    for entry in read_part3(rows):
        for part in entry.parts:
            try:
                layers = part3_layers(entry, part)
            except Unbuildable as e:
                skip(entry, part, entry.cls or part.heading, str(e))
                continue
            if not layers:
                left[entry.kind] += 1
                continue
            try:
                pieces, notes = build_part(entry, part, {}, slack)
            except Unbuildable as e:
                for cls in sorted(set(layer[0] for layer in layers)):
                    skip(entry, part, cls, str(e))
                continue
            for cls, floor, ceiling, limits, note in layers:
                for polygon in pieces:
                    record(entry, part, cls, floor, ceiling, limits, "", "", notes + [note], polygon)

    class_f, letters = read_part5(rows)
    letters = letters or ACTIVITY
    shapes = {}
    for entry in class_f:
        built = [raw_shape(part, []) for part in entry.parts]
        if built and all(b is not None for b in built):
            shapes.setdefault(entry.ident[:6], []).extend(built)
    for entry in class_f:
        activity = ", ".join(letters.get(c, c) for c in entry.letters)
        if not entry.parts:
            skipped.append({"section": entry.section, "page": entry.page, "kind": entry.kind, "class": "F",
                            "name": entry.name, "province": entry.province, "ident": entry.ident, "part": "",
                            "why": "No description of its area was found"})
        # A part printed without its own altitude shares the one printed after the parts that follow it.
        for i in range(len(entry.parts) - 2, -1, -1):
            if not any(f[0] == "Designated Altitude" for f in entry.parts[i].fields):
                entry.parts[i].fields = entry.parts[i].fields + entry.parts[i + 1].fields
        for part in entry.parts:
            what = activity or part.caption
            if not what and re.match(r"^A military operations airspace\b", part.desc):
                what = "Military operations"
            try:
                layers = part5_layers(part)
                pieces, notes = build_part(entry, part, shapes, slack)
                for floor, ceiling, limits, times, note, cut in layers:
                    here = pieces
                    if cut:
                        south, west, north, east = -90.0, -180.0, 90.0, 180.0
                        half = box(west, south, east, cut[1]) if cut[0] == "South" else box(west, cut[1], east, north)
                        here = []
                        for polygon in pieces:
                            clipped = polygon.intersection(half)
                            here += [g for g in getattr(clipped, "geoms", [clipped]) if g.geom_type == "Polygon" and area_nm2(g) > 0.02]
                        if not here:
                            raise Unbuildable("nothing of it lies %s of the latitude its altitude names" % cut[0].lower())
                    for polygon in here:
                        record(entry, part, "F", floor, ceiling, limits, times, what, notes + [note], polygon)
            except Unbuildable as e:
                skip(entry, part, "F", str(e))

    document = {"issue": effective, "expires": expires, "source": SOURCE % number,
                "airspaces": airspaces, "skipped": skipped}
    return document, {"left": left, "slack": slack}


def summary(document, extra):
    lines = ["%s, in effect %s to %s" % (document["source"], document["issue"], document["expires"])]
    taken = Counter((a["kind"], a["class"]) for a in document["airspaces"])
    lines.append("taken: %d records" % len(document["airspaces"]))
    for (kind, cls), n in sorted(taken.items()):
        lines.append("  %-5s Class %s  %4d" % (kind, cls, n))
    left = extra["left"]
    if left:
        lines.append("left out of Part 3 as not Class B, C or D: " + ", ".join("%d %s" % (left[k], k) for k in sorted(left)))
    lines.append("skipped: %d" % len(document["skipped"]))
    why = Counter()
    for s in document["skipped"]:
        reason = s["why"]
        reason = re.sub(r" from [NS]\d.*$| \(.*\)$|: \".*$|, [NS]\d.*$", "", reason)
        reason = re.sub(r"\bCY[ADR]\d{3}\b", "another area", reason)
        reason = re.sub(r"[\d.]+ and [\d.]+ NM from its centre, not the [\d.]+ NM stated", "off the stated radius", reason)
        why[reason] += 1
    for reason, n in sorted(why.items(), key=lambda kv: (-kv[1], kv[0])):
        lines.append("  %4d  %s" % (n, reason))
    slack = extra["slack"]
    if slack:
        lines.append("arcs: %d, their stated ends off the stated radius by at most %.3f NM" % (len(slack), max(slack)))
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("parse", help="read the handbook's PDF and write its airspace as JSON")
    p.add_argument("pdf")
    p.add_argument("out")
    p.add_argument("--quiet", action="store_true", help="do not print the summary")
    args = parser.parse_args()
    document, extra = parse(args.pdf)
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(document, f, ensure_ascii=False, separators=(",", ":"))
        f.write("\n")
    if not args.quiet:
        text = summary(document, extra)
        try:
            print(text)
        except UnicodeEncodeError:
            print(text.encode("ascii", "replace").decode("ascii"))


if __name__ == "__main__":
    main()
