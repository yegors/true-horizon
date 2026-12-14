"""The plan view of a NAV CANADA approach plate, read as geometry.

A CAP plan view is drawn north up and to scale, with a scale of nautical miles printed down its left edge.
Its tracks are thick lines (dashed for the missed approach), its fixes are triangles or waypoint stars where
the tracks meet, and its runways are black bars inside the aerodrome's circle. The labels are outlined
characters, read by glyphs.py.

This module finds those pieces and places them: the scale from the printed numbers, the drawing tied to the
earth by matching the drawn runways to their surveyed ends (OurAirports), and each named fix at its symbol.
It says nothing it has not measured, and returns how well each step fitted, so the caller can accept a
position only where an independent reading (a printed DME distance, track or distance) agrees.
"""
import math
import re
from dataclasses import dataclass, field

import glyphs

NM_PER_DEG = 60.0


@dataclass
class Segment:
    x1: float
    y1: float
    x2: float
    y2: float
    dashed: bool

    @property
    def length(self):
        return math.hypot(self.x2 - self.x1, self.y2 - self.y1)

    @property
    def bearing(self):
        """Page bearing, degrees clockwise from up, from end 1 to end 2."""
        return math.degrees(math.atan2(self.x2 - self.x1, -(self.y2 - self.y1))) % 360

    def distance_to(self, x, y):
        dx, dy = self.x2 - self.x1, self.y2 - self.y1
        t = max(0, min(1, ((x - self.x1) * dx + (y - self.y1) * dy) / max(dx * dx + dy * dy, 1e-9)))
        return math.hypot(self.x1 + t * dx - x, self.y1 + t * dy - y)


@dataclass
class Symbol:
    kind: str          # triangle, star, circle, other
    cx: float
    cy: float
    size: float


@dataclass
class Fix:
    name: str
    x: float           # page points
    y: float
    symbol: str
    label_distance: float
    roles: list = field(default_factory=list)
    dme: float = None          # Printed DME distance
    dme_from: str = None       # Its DME's ident
    lat: float = None
    lon: float = None


@dataclass
class Plan:
    scale: float = None        # Points per nautical mile
    scale_fit: float = None    # Worst miss of the scale's printed numbers, points
    box: tuple = None
    words: list = field(default_factory=list)
    segments: list = field(default_factory=list)
    arrows: list = field(default_factory=list)
    symbols: list = field(default_factory=list)
    bars: list = field(default_factory=list)
    leaders: list = field(default_factory=list)
    fixes: dict = field(default_factory=dict)
    labels: dict = field(default_factory=dict)  # Name -> (roles, dme, dme_from) printed by it, symbol found or not
    anchor: dict = None        # How the drawing was tied to the earth
    problems: list = field(default_factory=list)

    def to_nm(self, x, y):
        """Page point to NM east and north of the anchor's origin."""
        ox, oy = self.anchor["origin"]
        return (x - ox) / self.scale, (oy - y) / self.scale

    def to_latlon(self, x, y):
        e, n = self.to_nm(x, y)
        lat0, lon0 = self.anchor["latlon"]
        lat = lat0 + n / NM_PER_DEG
        lon = lon0 + e / (NM_PER_DEG * math.cos(math.radians(lat0)))
        return lat, lon


def dms(text):
    """'433739N' or '0792346W' as signed degrees."""
    m = re.match(r"^(\d{2,3})(\d{2})(\d{2}(?:\.\d+)?)([NSEW])$", text.strip())
    if not m:
        return None
    v = int(m.group(1)) + int(m.group(2)) / 60 + float(m.group(3)) / 3600
    return -v if m.group(4) in "SW" else v


def local_nm(lat, lon, lat0, lon0):
    return (lon - lon0) * NM_PER_DEG * math.cos(math.radians(lat0)), (lat - lat0) * NM_PER_DEG


# ---- Reading the page ---------------------------------------------------------------------------------------
def _spans(page):
    return [s for b in page.get_text("dict")["blocks"] if b["type"] == 0 for l in b["lines"] for s in l["spans"]]


def read_scale(page):
    """Points per NM from the scale printed down the left edge: its numbers (0, 5, 10...) are real text."""
    spans = _spans(page)
    if not any(s["text"].strip() == "(NM)" for s in spans):
        return None, None, None
    ticks = []
    for s in spans:
        t = s["text"].strip()
        if t.isdigit() and 4 <= s["size"] <= 5.5 and s["bbox"][0] < 15:
            ticks.append((int(t), (s["bbox"][1] + s["bbox"][3]) / 2))
    while True:
        if len(ticks) < 3 or len({v for v, _ in ticks}) < 3:
            return None, None, None
        n = len(ticks)
        mv = sum(v for v, _ in ticks) / n
        my = sum(y for _, y in ticks) / n
        b = sum((v - mv) * (y - my) for v, y in ticks) / sum((v - mv) ** 2 for v, _ in ticks)
        a = my - b * mv
        miss = [abs(a + b * v - y) for v, y in ticks]
        worst = max(miss)
        if worst < 1.0:
            break
        ticks.pop(miss.index(worst))  # A number that is not the scale's.
    top = min(y for _, y in ticks)
    bottom = max(y for _, y in ticks)
    return abs(b), worst, (top - 14, bottom + 14)


def read_page(page):
    plan = Plan()
    plan.scale, plan.scale_fit, yr = read_scale(page)
    if not plan.scale:
        plan.problems.append("no NM scale on the plan view")
        return plan
    plan.box = (22, yr[0], page.rect.x1 - 4, yr[1])
    x0, y0, x1, y1 = plan.box
    import fitz
    clip = fitz.Rect(x0, y0, x1, y1)
    plan.glyphs = glyphs.page_glyphs(page, clip)
    plan.words = [w for w in glyphs.read_words(plan.glyphs) if x0 <= w.cx <= x1 and y0 <= w.cy <= y1]
    for d in page.get_drawings():
        r = d["rect"]
        # Overlap by coordinates: a level or upright line has an empty rectangle, which Rect.intersects never
        # counts, and a leader drawn dead level (OTEPO's on CYYZ 15L) was lost with it.
        if not (r.x0 <= x1 and r.x1 >= x0 and r.y0 <= y1 and r.y1 >= y0):
            continue
        black_stroke = d.get("color") is not None and max(d["color"]) < 0.3
        black_fill = d.get("fill") is not None and max(d["fill"]) < 0.3
        white_fill = d.get("fill") is not None and min(d["fill"]) > 0.9
        items = d["items"]
        # Leader lines: thin single strokes from a label to its symbol.
        if d["type"] == "s" and black_stroke and 0.25 <= (d.get("width") or 0) <= 0.5 and len(items) == 1 and items[0][0] == "l":
            a, b = items[0][1], items[0][2]
            if 4 < math.dist((a.x, a.y), (b.x, b.y)) < 90:
                plan.leaders.append(((a.x, a.y), (b.x, b.y)))
            continue
        # Tracks: thick black strokes.
        if "s" in d["type"] and black_stroke and (d.get("width") or 0) >= 1.1:
            dashed = bool(d.get("dashes")) and d["dashes"] not in ("[] 0", "[] 0.0")
            for it in items:
                if it[0] == "l":
                    s = Segment(it[1].x, it[1].y, it[2].x, it[2].y, dashed)
                    if s.length > 1.5:
                        plan.segments.append(s)
            continue
        ops = "".join(it[0] for it in items)
        w, h = r.width, r.height
        pts = _vertices(items)
        # Arrowheads: small black triangles.
        if black_fill and ops == "lll" and 3 < max(w, h) < 10 and len(pts) >= 3:
            # The tip is the corner farthest from the middle (a notched head has four corners).
            mid = (sum(p[0] for p in pts) / len(pts), sum(p[1] for p in pts) / len(pts))
            tip = max(pts, key=lambda p: math.dist(p, mid))
            plan.arrows.append((mid, tip))
            continue
        # Runways: long black bars.
        if black_fill and max(w, h) > 2.5 and len(pts) in (4, 5) and ops in ("re", "llll", "lll", "llll"[:len(ops)]):
            bar = _bar(pts if ops != "re" else [(r.x0, r.y0), (r.x1, r.y0), (r.x1, r.y1), (r.x0, r.y1)])
            if bar and bar[2] > 3.2 * bar[3]:
                plan.bars.append(bar)
                continue
        # Fix symbols.
        size = max(w, h)
        # A fix's triangle is closed; an obstacle's is an open caret (two strokes, no base).
        closed = ops in ("lll", "llll") or d.get("closePath") or d["type"] in ("f", "fs")
        if 3.5 < size < 11 and len(pts) >= 3 and closed and _is_triangle(pts) and (white_fill or "s" in d["type"]):
            tri = _triangle(pts)
            plan.symbols.append(Symbol("triangle", sum(p[0] for p in tri) / 3, sum(p[1] for p in tri) / 3, size))
        elif 9 < size < 16 and ops.count("c") >= 8 and abs(w - h) < 1.5:
            plan.symbols.append(Symbol("star", r.x0 + w / 2, r.y0 + h / 2, size))
        elif 3.5 < size < 14 and ops.count("c") >= 4 and abs(w - h) < 1.0:
            plan.symbols.append(Symbol("circle", r.x0 + w / 2, r.y0 + h / 2, size))
    _dedupe_symbols(plan)
    _find_aerodromes(plan, page, clip)
    return plan


def _find_aerodromes(plan, page, clip):
    """Aerodrome symbols: a circle with black runway bars inside it. The runway pattern is a symbol, not to
    scale, so only its centre is used, and only as a rough guide to where the aerodrome is."""
    blacks = []
    for d in page.get_drawings():
        r = d["rect"]
        if r.intersects(clip) and d.get("fill") is not None and max(d["fill"]) < 0.3 and 3 < max(r.width, r.height) < 16:
            pts = _vertices(d["items"])
            if len(pts) < 3 or any(it[0] == "c" for it in d["items"]):
                continue  # Round: a waypoint's dot, not a runway.
            # A runway bar: long and thin. Its long axis is its longest side.
            sides = [(pts[i], pts[(i + 1) % len(pts)]) for i in range(len(pts))]
            a, b = max(sides, key=lambda e: math.dist(*e))
            length = math.dist(a, b)
            area = abs(sum(p[0] * q[1] - q[0] * p[1] for p, q in sides)) / 2
            if length < 3 or area / length > length / 2.5:
                continue
            axis = math.degrees(math.atan2(b[0] - a[0], -(b[1] - a[1]))) % 180
            blacks.append((r.x0 + r.width / 2, r.y0 + r.height / 2, axis))
    plan.aerodromes = []
    keep = []
    x0, y0, x1, y1 = plan.box
    for s in plan.symbols:
        if s.kind in ("circle", "star") and s.size > 7:
            axes = [ax for x, y, ax in blacks if math.dist((x, y), (s.cx, s.cy)) < s.size / 2]
            if axes:
                # The minimum safe altitude boxes in the corners draw a navaid or aerodrome too: not this one.
                corner = (s.cx - x0 < 75 or x1 - s.cx < 75) and (s.cy - y0 < 55 or y1 - s.cy < 55)
                if not corner:
                    plan.aerodromes.append({"x": s.cx, "y": s.cy, "size": s.size, "axes": [a for a in axes if a is not None]})
                continue
        keep.append(s)
    plan.symbols = keep


def pick_aerodrome(plan, runway_bearings):
    """The aerodrome symbol whose runway pattern points the way this aerodrome's runways do (true bearings,
    0-180), or None."""
    best = None
    for a in getattr(plan, "aerodromes", []):
        matched = sum(1 for rb in runway_bearings if any(abs((ax - rb + 90) % 180 - 90) < 7 for ax in a["axes"]))
        if matched and (best is None or matched > best[0]):
            best = (matched, a)
    return best[1] if best else None


def _vertices(items):
    pts = []
    for it in items:
        if it[0] == "l":
            for p in (it[1], it[2]):
                q = (p.x, p.y)
                if not pts or math.dist(pts[-1], q) > 0.05:
                    pts.append(q)
    if len(pts) > 1 and math.dist(pts[0], pts[-1]) < 0.05:
        pts.pop()
    return pts


def _is_triangle(pts):
    u = []
    for p in pts:
        if all(math.dist(p, q) > 0.4 for q in u):
            u.append(p)
    return len(u) == 3


def _triangle(pts):
    u = []
    for p in pts:
        if all(math.dist(p, q) > 0.4 for q in u):
            u.append(p)
    return u


def _bar(pts):
    """(cx, cy, length, width, page bearing 0-180) of a four-cornered bar."""
    u = []
    for p in pts:
        if all(math.dist(p, q) > 0.05 for q in u):
            u.append(p)
    if len(u) != 4:
        return None
    sides = [(u[i], u[(i + 1) % 4]) for i in range(4)]
    lens = [math.dist(a, b) for a, b in sides]
    k = max(range(4), key=lambda i: lens[i])
    a, b = sides[k]
    length = lens[k]
    width = min(lens)
    cx = sum(p[0] for p in u) / 4
    cy = sum(p[1] for p in u) / 4
    bearing = math.degrees(math.atan2(b[0] - a[0], -(b[1] - a[1]))) % 180
    return (cx, cy, length, width, bearing)


def _dedupe_symbols(plan):
    out = []
    for s in plan.symbols:
        if any(o.kind == s.kind and math.dist((o.cx, o.cy), (s.cx, s.cy)) < 1.0 for o in out):
            continue
        out.append(s)
    plan.symbols = out


# ---- Fixes --------------------------------------------------------------------------------------------------
FIX_NAME = re.compile(r"^[A-Z]{5}$")
ROLE = {"IAF", "IF", "FAF", "MAP"}


def _label_block(plan, w):
    """The name's label: roles before it on its line, "10.5 DME" and "(ITZ)" under or beside it, a speed box under it."""
    roles, dme, dme_from, members = [], None, None, [w]
    for o in plan.words:
        if o is w or abs(o.angle) > 3:
            continue
        if abs(o.cy - w.cy) < 1.5 and 0 < w.glyphs[0].x0 - o.cx < 16 and o.text in ROLE:
            roles.append(o.text)
            members.append(o)
        elif 3 < o.cy - w.cy < 11 and abs(o.cx - w.cx) < 22 and re.match(r"^\d{1,2}\.\d(DME)?$", o.text):
            dme = float(re.match(r"^(\d{1,2}\.\d)", o.text).group(1))
            members.append(o)
        elif 3 < o.cy - w.cy < 11 and abs(o.cx - w.cx) < 22 and o.text == "DME":
            members.append(o)
        elif 3 < o.cy - w.cy < 20 and abs(o.cx - w.cx) < 22 and re.match(r"^\(([A-Z]{2,4})\)$", o.text):
            # Under the DME figure, or beside it on its line ("3.5 DME (YTS)").
            dme_from = o.text[1:-1]
            members.append(o)
        elif 5 < o.cy - w.cy < 16 and abs(o.cx - w.cx) < 22 and re.match(r"^\d{3}$", o.text):
            # The speed limit boxed under an RNAV waypoint's name ("180 kt"): the leader runs from its foot.
            members.append(o)
    gl = [g for m in members for g in m.glyphs]
    box = (min(g.x0 for g in gl), min(g.y0 for g in gl), max(g.x1 for g in gl), max(g.y1 for g in gl))
    return roles, dme, dme_from, box


def _point_box(x, y, box):
    return math.hypot(max(0, box[0] - x, x - box[2]), max(0, box[1] - y, y - box[3]))


def place_fixes(plan, known_navaids=(), known_names=()):
    """Each five-letter name at its symbol: the one its leader line runs to, else the nearest within 20
    points of the label's edge to the symbol's. Closest pairs first, each name and each symbol once.

    known_names: names the plate prints elsewhere and that were read for sure there (the profile, the text
    layer). A label in the drawing read less surely (terrain hatching through a letter) is taken when it spells
    one of them and every letter's best match is still that letter, a looser one: two readings of one name."""
    def readable(w):
        if w.sure:
            return True
        return w.text in known_names and all(c[0][0] < 0.45 for c in w.chars)
    names = [w for w in plan.words if FIX_NAME.match(w.text) and readable(w) and abs(w.angle) < 3]
    symbols = [s for s in plan.symbols if s.kind in ("triangle", "star")]
    # A waypoint star's centre ring with no star around it: the star's points hidden under another symbol (an
    # obstacle drawn over it). Taken only where a label's leader runs to it.
    rings = [s for s in plan.symbols if s.kind == "circle" and 4.4 <= s.size <= 5.6
             and not any(math.dist((s.cx, s.cy), (t.cx, t.cy)) < 1.5 for t in symbols)]
    pairs = []
    for w in names:
        roles, dme, dme_from, box = _label_block(plan, w)
        if dme is not None or w.text not in plan.labels:
            plan.labels[w.text] = (roles, dme, dme_from)
        for a, b in plan.leaders:
            for near, far in ((a, b), (b, a)):
                # A leader starts at the label, or at the frame of the speed box under it, which stands a little
                # off the box's figures. Closest start first; any leader before any label merely near a symbol.
                gap = _point_box(near[0], near[1], box)
                if gap <= 4.0:
                    for s in symbols + rings:
                        if math.dist(far, (s.cx, s.cy)) <= max(4.0, s.size * 0.7):
                            pairs.append((gap / 100.0 - 1.0, "leader", w, s, (roles, dme, dme_from)))
        for s in symbols:
            # From the label to the symbol's edge: a big triangle's centre sits half its size further off.
            d = max(0.0, _point_box(s.cx, s.cy, box) - 0.5 * s.size)
            if d < 20:
                pairs.append((d, "near", w, s, (roles, dme, dme_from)))
    pairs.sort(key=lambda p: p[0])
    taken_w, taken_s = set(), set()
    for d, how, w, s, (roles, dme, dme_from) in pairs:
        if id(w) in taken_w or id(s) in taken_s or w.text in plan.fixes:
            continue
        taken_w.add(id(w))
        taken_s.add(id(s))
        plan.fixes[w.text] = Fix(w.text, s.cx, s.cy, "star" if s.kind == "circle" else s.kind, round(max(0.0, d), 1), roles, dme,
                                 dme_from)
        plan.fixes[w.text].found_by = how
    for fx in plan.fixes.values():
        if plan.anchor:
            fx.lat, fx.lon = plan.to_latlon(fx.x, fx.y)


# ---- Legs ---------------------------------------------------------------------------------------------------
@dataclass
class Leg:
    start: str
    end: str
    dashed: bool
    page_bearing: float          # Drawn, from start to end, degrees from page up
    drawn_nm: float
    track: float = None          # Printed, magnetic
    distance: float = None       # Printed, NM
    altitude: int = None         # Printed minimum altitude on the leg
    arrow_to: str = None         # Which end an arrowhead points at
    words: list = field(default_factory=list)


def _near_symbol(plan, x, y, reach=9.0):
    best = None
    for name, f in plan.fixes.items():
        d = math.dist((x, y), (f.x, f.y))
        if d <= reach and (best is None or d < best[0]):
            best = (d, name)
    return best[1] if best else None


def _end_symbol(plan, sg, end):
    """The named fix a track ends at: one within 9 points of its end, or one straight ahead of the end (within
    2.5 points of the line carried on, and 18 points of the end), where the line stops at the symbol's edge."""
    ex, ey = (sg.x1, sg.y1) if end == 1 else (sg.x2, sg.y2)
    near = _near_symbol(plan, ex, ey)
    if near:
        return near
    fx, fy = (sg.x2, sg.y2) if end == 1 else (sg.x1, sg.y1)
    ux, uy = (ex - fx) / max(sg.length, 1e-9), (ey - fy) / max(sg.length, 1e-9)
    best = None
    for name, f in plan.fixes.items():
        ahead = (f.x - ex) * ux + (f.y - ey) * uy
        off = abs((f.x - ex) * uy - (f.y - ey) * ux)
        if 0 < ahead < 18 and off < 2.5 and (best is None or ahead < best[0]):
            best = (ahead, name)
    return best[1] if best else None


def find_legs(plan):
    """Tracks between named fixes, with what is printed along them.

    A track is one or more thick lines, broken where a label or symbol sits on it. Collinear pieces are joined;
    a track whose ends reach two named fixes (within 9 points of their symbols) is a leg. Its printed track
    ("042°"), distance ("5.0") and altitude ("1500") are the words beside it, turned to run along it."""
    segs = list(plan.segments)
    # Join collinear pieces end to end.
    joined = True
    while joined:
        joined = False
        for i in range(len(segs)):
            for j in range(i + 1, len(segs)):
                a, b = segs[i], segs[j]
                if a.dashed != b.dashed:
                    continue
                turn = abs((a.bearing - b.bearing + 90) % 180 - 90)
                if turn > 3:
                    continue
                ends = [((a.x2, a.y2), (b.x1, b.y1), (a.x1, a.y1), (b.x2, b.y2)), ((a.x2, a.y2), (b.x2, b.y2), (a.x1, a.y1), (b.x1, b.y1)),
                        ((a.x1, a.y1), (b.x1, b.y1), (a.x2, a.y2), (b.x2, b.y2)), ((a.x1, a.y1), (b.x2, b.y2), (a.x2, a.y2), (b.x1, b.y1))]
                for p, q, far_a, far_b in ends:
                    gap = math.dist(p, q)
                    # A gap with a fix in it is two legs, not one.
                    mid = ((p[0] + q[0]) / 2, (p[1] + q[1]) / 2)
                    if gap < 26 and _near_symbol(plan, *mid, reach=max(4, gap / 2)) is None and \
                            Segment(*far_a, *far_b, a.dashed).distance_to(*p) < 1.5 and Segment(*far_a, *far_b, a.dashed).distance_to(*q) < 1.5:
                        segs[i] = Segment(*far_a, *far_b, a.dashed)
                        segs.pop(j)
                        joined = True
                        break
                if joined:
                    break
            if joined:
                break
    # A track drawn straight through a fix's symbol is two legs, each with its own figures (CNK4: KIROT to TABDU
    # through VIBKO read as one leg of "2.0", the second leg's distance, 7 NM long as drawn).
    split = True
    while split:
        split = False
        for k, sg in enumerate(segs):
            for f in plan.fixes.values():
                if sg.distance_to(f.x, f.y) < 2.5 and 0.05 < _along(sg, f.x, f.y) < 0.95 and \
                        min(math.dist((f.x, f.y), (sg.x1, sg.y1)), math.dist((f.x, f.y), (sg.x2, sg.y2))) > 9:
                    segs[k:k + 1] = [Segment(sg.x1, sg.y1, f.x, f.y, sg.dashed), Segment(f.x, f.y, sg.x2, sg.y2, sg.dashed)]
                    split = True
                    break
            if split:
                break
    legs = []
    for sg in segs:
        for centre, tip in plan.arrows:
            for end in (1, 2):
                ex, ey = (sg.x1, sg.y1) if end == 1 else (sg.x2, sg.y2)
                if math.dist(centre, (ex, ey)) < 6 and Segment(sg.x1, sg.y1, sg.x2, sg.y2, sg.dashed).distance_to(*tip) > 0 and                         abs(((math.degrees(math.atan2(tip[0] - ex, -(tip[1] - ey))) - sg.bearing) + 90) % 180 - 90) < 12:
                    if end == 1:
                        sg = Segment(tip[0], tip[1], sg.x2, sg.y2, sg.dashed)
                    else:
                        sg = Segment(sg.x1, sg.y1, tip[0], tip[1], sg.dashed)
        a = _end_symbol(plan, sg, 1)
        b = _end_symbol(plan, sg, 2)
        if not a or not b or a == b:
            continue
        fa, fb = plan.fixes[a], plan.fixes[b]
        leg = Leg(a, b, sg.dashed, math.degrees(math.atan2(fb.x - fa.x, -(fb.y - fa.y))) % 360,
                  math.dist((fa.x, fa.y), (fb.x, fb.y)) / plan.scale)
        # Arrowheads pointing along the line at one end.
        for centre, tip in plan.arrows:
            if sg.distance_to(*tip) < 2.0:
                da, db = math.dist(tip, (fa.x, fa.y)), math.dist(tip, (fb.x, fb.y))
                if min(da, db) < 14:
                    leg.arrow_to = a if da < db else b
        # Words along it: the characters within 12 points of the line, away from its ends, read turned to run
        # along it (left to right, so a leg drawn leftwards is read the other way).
        text_angle = math.degrees(math.atan2(sg.y2 - sg.y1, sg.x2 - sg.x1))
        if text_angle > 90:
            text_angle -= 180
        elif text_angle <= -90:
            text_angle += 180
        mx, my = (sg.x1 + sg.x2) / 2, (sg.y1 + sg.y2) / 2

        def keep(g, sg=sg):
            return sg.distance_to(g.cx, g.cy) < 12 and 0.04 < _along(sg, g.cx, g.cy) < 0.96 and g.size > 1.2 or                 (sg.distance_to(g.cx, g.cy) < 12 and 0.04 < _along(sg, g.cx, g.cy) < 0.96 and g.size > 0.6)
        for w in glyphs.read_along(plan.glyphs, text_angle, mx, my, keep):
            if not w.sure:
                continue
            leg.words.append(w.text)
            m = re.match(r"^(\d{3})°$", w.text)
            if m and int(m.group(1)) <= 360:
                leg.track = int(m.group(1)) % 360
                continue
            m = re.match(r"^(\d{1,2}\.\d)$", w.text)
            if m:
                leg.distance = float(m.group(1))
                continue
            m = re.match(r"^(\d{3,5})$", w.text)
            if m and 500 <= int(m.group(1)) <= 18000:
                leg.altitude = int(m.group(1))
        legs.append(leg)
    plan.legs = legs
    return legs


def _along(sg, x, y):
    dx, dy = sg.x2 - sg.x1, sg.y2 - sg.y1
    return ((x - sg.x1) * dx + (y - sg.y1) * dy) / max(dx * dx + dy * dy, 1e-9)
