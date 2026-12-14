"""The profile view of a NAV CANADA approach plate, read as a diagram.

The profile is not to scale. It is a row of columns, one per fix (a dashed line down from the fix's label),
with the distances between them printed along the bottom between arrowheads, the runway as a black bar at
one end, the minimum altitude of each segment as a number in a grey block, the final track along the drawn
path, and for a precision or vertically guided approach the glidepath angle ("GP 3.00°") and the threshold
crossing height ("TCH 50'"). The final approach fix carries a Maltese cross. Labels are outlined
characters, read by glyphs.py.

read_profile returns what it read and where, and lists what it could not read. Nothing is inferred: a
distance that is not printed is not made up from the drawing.
"""
import math
import re
from dataclasses import dataclass, field

import glyphs

FIX_NAME = re.compile(r"^[A-Z]{5}$")
ROLES = {"IAF", "IF", "FAF", "MAP", "IWP", "IAWP", "FAWP", "SDWP", "MAWP", "SDF", "FAP"}
NUMBER = re.compile(r"^\d{1,2}\.\d$")
ALTITUDE = re.compile(r"^\d{3,5}$")
LEVEL_DEG = 5  # A level label: the glyph reader can make a short word lean a few degrees.
TRACK = re.compile(r"^(\d{3})°$")


@dataclass
class Column:
    x: float
    top: float                       # Where the column's line starts (just under its label).
    name: str = None
    roles: list = field(default_factory=list)
    dme: float = None
    dme_from: str = None
    faf: bool = False
    to_threshold: float = None       # NM along the final, from the printed distances.
    altitude: int = None             # A figure printed at the fix itself ("GP 1480", a crossing altitude).


@dataclass
class Profile:
    box: tuple = None
    columns: list = field(default_factory=list)
    spans: list = field(default_factory=list)          # (x0, x1, nm) as printed
    threshold_x: float = None
    toward: int = 0                                    # +1 the approach is drawn left to right, -1 right to left
    segments: list = field(default_factory=list)       # {"x0", "x1", "altitude", "limit"}
    tracks: list = field(default_factory=list)         # (x, degrees magnetic)
    gp_angle: float = None
    tch: int = None
    elev: int = None
    tdze: int = None
    minimum_x: float = None                            # Where "MDA" or "DA" is written.
    words: list = field(default_factory=list)
    problems: list = field(default_factory=list)


def _text_spans(page):
    return [s for b in page.get_text("dict")["blocks"] if b["type"] == 0 for l in b["lines"] for s in l["spans"]]


def region(page, plan_bottom=None):
    """Between the full-width rule under the plan view (and under the table of altitudes by distance, where
    there is one) and the top of the minima table."""
    spans = _text_spans(page)
    cat = [s for s in spans if s["text"].strip() == "CATEGORY"]
    if not cat:
        return _cat2_region(page, spans)
    bottom = cat[0]["bbox"][1] - 0.5
    rules = []
    for d in page.get_drawings():
        c = d.get("color")
        if c is None or max(c) > 0.3:
            continue
        for it in d["items"]:
            if it[0] == "l" and abs(it[1].y - it[2].y) < 0.2 and abs(it[1].x - it[2].x) > 250 and 250 < it[1].y < bottom - 20:
                rules.append(it[1].y)
    top = max(rules) if rules else plan_bottom
    if top is None:
        return None
    return (17.0, top, page.rect.x1 - 17.0, bottom)


def _cat2_region(page, spans):
    """A CAT II/III plate: no minima table across the page, but a box of CAT II and CAT III rows to the right of
    the profile, and a second drawing (the decision height over the runway) under it. The profile lies between
    the full-width rules under the plan view and under its row of distances, left of the box."""
    rows = [s for s in spans if re.match(r"^(SA )?CAT II", s["text"].strip())]
    if not rows:
        return None
    box_y = min(s["bbox"][1] for s in rows)
    box_x = min(s["bbox"][0] for s in rows) - 6
    flat = []
    for d in page.get_drawings():
        c = d.get("color")
        if c is not None and max(c) > 0.3:
            continue
        for it in d["items"]:
            if it[0] == "l" and abs(it[1].y - it[2].y) < 0.2:
                flat.append((min(it[1].x, it[2].x), max(it[1].x, it[2].x), it[1].y))
            elif it[0] == "re" and it[1].height < 1.0:
                flat.append((it[1].x0, it[1].x1, (it[1].y0 + it[1].y1) / 2))
    tops = [y for a, b, y in flat if b - a > 250 and 250 < y < box_y]
    if not tops:
        return None
    top = max(tops)
    bottoms = [y for a, b, y in flat if a < 30 and b - a > 300 and y > top + 40]
    if not bottoms:
        return None
    return (17.0, top, box_x, min(bottoms))


def _items_lines(d):
    for it in d["items"]:
        if it[0] == "l":
            yield it[1].x, it[1].y, it[2].x, it[2].y


def read_profile(page, plan_bottom=None):
    import fitz
    prof = Profile()
    box = region(page, plan_bottom)
    if not box:
        prof.problems.append("no profile: the minima table was not found")
        return prof
    prof.box = box
    x0, y0, x1, y1 = box
    clip = fitz.Rect(x0, y0, x1, y1)
    prof.words = [w for w in glyphs.read_words(glyphs.page_glyphs(page, clip)) if x0 <= w.cx <= x1 and y0 <= w.cy <= y1]
    arrows, verticals, bars, greys, rules, crosses = [], [], [], [], [], []
    for d in page.get_drawings():
        r = d["rect"]
        if not r.intersects(clip):
            continue
        fill, color = d.get("fill"), d.get("color")
        black_fill = fill is not None and max(fill) < 0.3
        black_stroke = color is not None and max(color) < 0.3
        ops = "".join(it[0] for it in d["items"])
        if black_fill and ops in ("ll", "lll") and 3.5 < r.width < 6 and 2 < r.height < 4:
            # A horizontal arrowhead: the tip is the corner alone at its x.
            pts = [(it[1].x, it[1].y) for it in d["items"]] + [(d["items"][-1][2].x, d["items"][-1][2].y)]
            xs = [round(p[0], 1) for p in pts]
            lone = [x for x in set(xs) if xs.count(x) == 1]
            if lone:
                tip = lone[0]
                arrows.append((tip, (r.y0 + r.y1) / 2, 1 if tip > (r.x0 + r.x1) / 2 else -1))
            continue
        if black_fill and ops == "re" and r.width > 3 * r.height and r.width > 6 and r.height > 1.5:
            bars.append((r.x0, r.x1, r.y0, r.y1))
            continue
        if fill is not None and ops == "re" and 0.6 < min(fill) and max(fill) < 0.85 and r.width > 4:
            greys.append((r.x0, r.x1, r.y0, r.y1))
            continue
        if fill is not None and min(fill) > 0.9 and ops.count("c") >= 8 and 6 < r.width < 10 and abs(r.width - r.height) < 1:
            crosses.append(((r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2))
            continue
        if black_stroke and "s" in d["type"] and (d.get("width") or 0) < 1.0:
            for ax, ay, bx, by in _items_lines(d):
                if abs(ax - bx) < 0.3 and abs(ay - by) > 3:
                    verticals.append((ax, min(ay, by), max(ay, by)))
                elif abs(ay - by) < 0.3 and abs(ax - bx) > 2:
                    rules.append((min(ax, bx), max(ax, bx), ay))
        if black_fill and ops == "re" and r.height < 0.8 and r.width > 2:
            rules.append((r.x0, r.x1, (r.y0 + r.y1) / 2))
    if not arrows:
        prof.problems.append("no distance arrows along the bottom of the profile")
        return prof
    row_y = sorted(a[1] for a in arrows)[len(arrows) // 2]
    arrows = [a for a in arrows if abs(a[1] - row_y) < 2]
    # The runway: a black bar on the distance row's level, at one end.
    runway = [b for b in bars if b[2] - 6 < row_y < b[3] + 8]
    numbers = [w for w in prof.words if NUMBER.match(w.text) and abs(w.cy - row_y) < 3 and abs(w.angle) < LEVEL_DEG]
    # Column lines run down to just above the distance row.
    verticals = [v for v in verticals if v[2] > row_y - 6 and v[2] - v[1] > 8]
    bounds = sorted({round(a[0], 1) for a in arrows} | {round(v[0], 1) for v in verticals})
    if runway:
        rb = min(runway, key=lambda b: b[3] - row_y)
        bounds = sorted(set(bounds) | {round(rb[0], 1), round(rb[1], 1)})
    merged = []
    for b in bounds:
        if merged and b - merged[-1] < 1.2:
            continue
        merged.append(b)
    for w in numbers:
        left = [b for b in merged if b < w.cx - 1]
        right = [b for b in merged if b > w.cx + 1]
        if not left or not right:
            prof.problems.append(f"distance {w.text} has no end")
            continue
        prof.spans.append((left[-1], right[0], float(w.text), w.sure))
    # Columns: the dashed or solid lines that run down to the distance row, and the arrows' ends.
    col_x = sorted({s[0] for s in prof.spans} | {s[1] for s in prof.spans})
    if runway:
        prof.toward = 1 if rb[0] > max(col_x or [0]) - 1 else -1
        prof.threshold_x = rb[0] if prof.toward > 0 else rb[1]
        labelled = _labelled_at(prof, prof.threshold_x, verticals, row_y)
        if labelled:
            # A fix drawn at the runway's end ("0.5 DME"): the printed distances stop there, short of the
            # threshold, whose distance is then not printed.
            prof.problems.append("no printed distance to the threshold")
            prof.threshold_x = None
        else:
            col_x = [x for x in col_x if abs(x - prof.threshold_x) > 1.2 and not (rb[0] - 1 < x < rb[1] + 1)]
    for x in col_x:
        tops = [v[1] for v in verticals if abs(v[0] - x) < 1.2 and v[2] > row_y - 14]
        prof.columns.append(Column(x=x, top=min(tops) if tops else row_y - 6))
    _label_columns(prof)
    _faf(prof, crosses)
    _chain(prof)
    _segments(prof, greys, rules)
    _figures(prof)
    return prof


def _labelled_at(prof, x, verticals, row_y):
    """Whether a column line with a label above it stands at x."""
    tops = [v[1] for v in verticals if abs(v[0] - x) < 1.2 and v[2] > row_y - 14]
    if not tops:
        return False
    top = min(tops)
    # Only a fix named by its distance from a DME stands short of the threshold; a waypoint or a runway
    # label (RW08, MAWP) at the runway's end is at the threshold.
    return any(abs(w.angle) < LEVEL_DEG and abs(w.cx - x) < 14 and top - 42 < w.cy < top + 2 and w.text.endswith("DME")
               for w in prof.words)


def _label_columns(prof):
    """Each column's label sits just above its line: the fix's name, its role, or "0.5 DME" and "(ITZ)"."""
    used = set()
    for c in prof.columns:
        near = [w for w in prof.words if abs(w.angle) < LEVEL_DEG and abs(w.cx - c.x) < 14 and w.cy < c.top + 2 and id(w) not in used]
        names = [w for w in near if FIX_NAME.match(w.text) and w.text not in ROLES and w.text not in ("ELEV", "TDZE")]
        if names:
            w = min(names, key=lambda w: abs(w.cx - c.x) + 0.15 * abs(c.top - w.cy))
            c.name = w.text
            used.add(id(w))
            # A figure under the name is the altitude to cross the fix at ("NOROR / 1183").
            for o in near:
                if ALTITUDE.match(o.text) and 2 < o.cy - w.cy < 9 and abs(o.cx - w.cx) < 6 and o.figures_sure:
                    c.altitude = int(o.text)
                    used.add(id(o))
        for w in near:
            if w.text in ROLES:
                c.roles.append(w.text)
                used.add(id(w))
        # "0.5 DME (ITZ)": a fix named by its distance.
        for w in near:
            m = re.match(r"^(\d{1,2}\.\d)(DME)?$", w.text)
            if m and any(o.text in ("DME",) or o.text.endswith("DME") for o in near):
                c.dme = float(m.group(1))
                used.add(id(w))
            m = re.match(r"^\(([A-Z]{2,4})\)$", w.text)
            if m:
                c.dme_from = m.group(1)
                used.add(id(w))


def _faf(prof, crosses):
    for cx, cy in crosses:
        if prof.columns:
            c = min(prof.columns, key=lambda c: abs(c.x - cx))
            if abs(c.x - cx) < 6:
                c.faf = True


def _chain(prof):
    """Distances along the final from the threshold, where the printed distances reach it."""
    if prof.threshold_x is None:
        return
    at = {round(prof.threshold_x, 1): 0.0}
    changed = True
    while changed:
        changed = False
        for a, b, nm, _ in prof.spans:
            for p, q in ((a, b), (b, a)):
                kp = next((k for k in at if abs(k - p) < 1.2), None)
                kq = next((k for k in at if abs(k - q) < 1.2), None)
                if kp is not None and kq is None:
                    at[round(q, 1)] = at[kp] + nm
                    changed = True
    for c in prof.columns:
        k = next((k for k in at if abs(k - c.x) < 1.2), None)
        if k is not None:
            c.to_threshold = round(at[k], 2)


def _segments(prof, greys, rules):
    """The minimum altitude over each stretch: the figure in its grey block, underlined when it is a
    minimum, overlined when a maximum."""
    alts = [w for w in prof.words if ALTITUDE.match(w.text) and abs(w.angle) < LEVEL_DEG and 100 <= int(w.text) <= 18000]
    for gx0, gx1, gy0, gy1 in sorted(greys):
        inside = [w for w in alts if gx0 - 1 < w.cx < gx1 + 1 and gy0 - 9 < w.cy < gy1 + 1]
        if not inside:
            continue
        w = min(inside, key=lambda w: abs(w.cx - (gx0 + gx1) / 2))
        wx0 = min(g.x0 for g in w.glyphs)
        wx1 = max(g.x1 for g in w.glyphs)
        wy0 = min(g.y0 for g in w.glyphs)
        wy1 = max(g.y1 for g in w.glyphs)
        under = any(a < wx0 + 1 and b > wx1 - 1 and wy1 < y < wy1 + 2.5 for a, b, y in rules)
        over = any(a < wx0 + 1 and b > wx1 - 1 and wy0 - 2.5 < y < wy0 for a, b, y in rules)
        limit = "at" if under and over else "at_or_above" if under else "at_or_below" if over else "minimum"
        prof.segments.append({"x0": gx0, "x1": gx1, "altitude": int(w.text), "limit": limit, "sure": w.sure})


def _figures(prof):
    ws = sorted(prof.words, key=lambda w: (round(w.cy), w.cx))
    for i, w in enumerate(ws):
        m = TRACK.match(w.text)
        if m and w.sure and w.height > 5.5:  # Tracks are set large along the path; the missed text is smaller.
            prof.tracks.append((w.cx, int(m.group(1))))
        if w.text in ("ELEV", "TDZE", "GP", "TCH"):
            after = [o for o in prof.words if o is not w and abs(o.angle - w.angle) < 3
                     and 0 < _along(w, o) < 6 * w.height and abs(_across(w, o)) < 0.6 * w.height]
            if not after:
                continue
            o = min(after, key=lambda o: _along(w, o))
            t = o.text.rstrip("'°\",")
            if w.text == "GP" and re.match(r"^\d\.\d{1,2}$", t) and o.figures_sure:
                prof.gp_angle = float(t)
            elif w.text == "GP" and ALTITUDE.match(t) and o.figures_sure and prof.columns:
                c = min(prof.columns, key=lambda c: abs(c.x - w.cx))
                c.altitude = int(t)
            elif w.text == "TCH" and re.match(r"^\d{2,3}$", t) and o.figures_sure:
                prof.tch = int(t)
            elif w.text in ("ELEV", "TDZE") and re.match(r"^-?\d{1,5}$", t) and o.figures_sure:
                setattr(prof, w.text.lower(), int(t))
        if re.match(r"^\d\.\d{2}°$", w.text) and w.figures_sure and prof.gp_angle is None:
            prof.gp_angle = float(w.text[:-1])  # An RNP or LNAV/VNAV path angle, printed by itself.
        if w.text in ("MDA", "DA") and w.sure:
            prof.minimum_x = w.cx


def _along(a, b):
    t = math.radians(a.angle)
    return (b.cx - a.cx) * math.cos(t) + (b.cy - a.cy) * math.sin(t)


def _across(a, b):
    t = math.radians(a.angle)
    return -(b.cx - a.cx) * math.sin(t) + (b.cy - a.cy) * math.cos(t)
