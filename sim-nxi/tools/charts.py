"""Terminal charts for the G1000 NXi simulator: renders the FAA d-TPP plates that tools/plates/plates.py has
cached (.build/assets/plates/faa/<cycle>/) into .build/nxi-charts/, which build.py copies to charts/.

    python3 sim-nxi/tools/charts.py [--plates DIR] [--out DIR] [--zoom 2.0] [--quality 50]

For each airport in the simulator's navigation data that has plates it writes <ident>/<chart>.webp and an entry in
charts/index.json:

  {"cycle", "effective", "expires", "airports": {"KBFI": {"name", "charts": [
      {"id", "code", "name", "file", "w", "h", "procedure"?, "gx"?, "gy"?, "plan"?}]}}}

Geo-reference (gx, gy: image x and y as affine functions of lon and lat), only where it is measured:
  airport diagrams  the runways are the long solid black shapes; each is matched to a runway of the navigation
                    data by its drawn bearing and its length at a common scale, its ends to the runway's ends
                    (thresholds moved back by their displacement), and a similarity transform is fitted
  approach plates   the plan view is north up and to scale: the fix names printed in it are matched to the
                    navigation data, each placed at the fix symbol nearest its label, and a north-up scale and
                    offset is fitted to the pairs that agree (at least three)
A chart whose fit fails (or that is not drawn to scale, like most departure and arrival charts) has no
geo-reference: the simulator then shows it without the aircraft.

Shared multi-page files (takeoff and alternate minimums, hot spots) keep only the pages that name the airport.
Downloaded charts are untrusted data: this only parses and renders them. Needs PyMuPDF and Pillow.
"""
import argparse
import gzip
import io
import json
import math
import os
import re
import sys
from pathlib import Path

import pymupdf as fitz
from PIL import Image

HERE = Path(__file__).resolve().parent
SIM = HERE.parent
ROOT = SIM.parent
FT_PER_NM = 6076.1


def latest_plates():
    base = ROOT / ".build" / "assets" / "plates" / "faa"
    cycles = sorted(p for p in base.glob("*") if (p / "manifest.json").exists()) if base.exists() else []
    return cycles[-1] if cycles else None


def ft_per_deg(lat):
    return 364000.0, 364000.0 * math.cos(math.radians(lat))  # [EST] spherical, ample at an airport's size


def bearing(a, b):
    la1, lo1, la2, lo2 = map(math.radians, (a[0], a[1], b[0], b[1]))
    y = math.sin(lo2 - lo1) * math.cos(la2)
    x = math.cos(la1) * math.sin(la2) - math.sin(la1) * math.cos(la2) * math.cos(lo2 - lo1)
    return math.degrees(math.atan2(y, x)) % 360


def move(p, brg, ft):
    fn, fe = ft_per_deg(p[0])
    return (p[0] + ft * math.cos(math.radians(brg)) / fn, p[1] + ft * math.sin(math.radians(brg)) / fe)


# ---- drawing helpers ------------------------------------------------------------------------------------------
def path_points(d):
    pts = []
    for it in d["items"]:
        for p in it[1:]:
            if isinstance(p, fitz.Point):
                pts.append((p.x, p.y))
            elif isinstance(p, fitz.Rect):
                pts += [(p.x0, p.y0), (p.x1, p.y0), (p.x1, p.y1), (p.x0, p.y1)]
            elif hasattr(p, "ul"):
                pts += [(p.ul.x, p.ul.y), (p.ur.x, p.ur.y), (p.lr.x, p.lr.y), (p.ll.x, p.ll.y)]
    return pts


def long_axis(pts):
    """Centre line of a long thin shape: (end1, end2, length, width) or None."""
    n = len(pts)
    if n < 4:
        return None
    cx = sum(p[0] for p in pts) / n
    cy = sum(p[1] for p in pts) / n
    sxx = sum((p[0] - cx) ** 2 for p in pts)
    syy = sum((p[1] - cy) ** 2 for p in pts)
    sxy = sum((p[0] - cx) * (p[1] - cy) for p in pts)
    ang = 0.5 * math.atan2(2 * sxy, sxx - syy)
    ux, uy = math.cos(ang), math.sin(ang)
    along = [(p[0] - cx) * ux + (p[1] - cy) * uy for p in pts]
    across = [-(p[0] - cx) * uy + (p[1] - cy) * ux for p in pts]
    a0, a1 = min(along), max(along)
    w = max(across) - min(across)
    mid = (max(across) + min(across)) / 2
    ox, oy = cx - uy * mid, cy + ux * mid
    return (ox + ux * a0, oy + uy * a0), (ox + ux * a1, oy + uy * a1), a1 - a0, w


def fit_similarity(pairs):
    """pairs: [((E_ft, N_ft), (x_pt, y_pt))] -> complex c, t with x - i*y = c*(E + iN) + t (least squares)."""
    n = len(pairs)
    zs = [complex(e, nn) for (e, nn), _ in pairs]
    ws = [complex(x, -y) for _, (x, y) in pairs]
    mz = sum(zs) / n
    mw = sum(ws) / n
    num = sum((w - mw) * (z - mz).conjugate() for z, w in zip(zs, ws))
    den = sum(abs(z - mz) ** 2 for z in zs)
    if den == 0:
        return None
    c = num / den
    return c, mw - c * mz


def georef_from(c, t, lat0, lon0, zoom):
    kn, ke = ft_per_deg(lat0)
    gx0 = c.real * ke
    gx1 = -c.imag * kn
    gx2 = t.real - gx0 * lon0 - gx1 * lat0
    gy0 = -c.imag * ke
    gy1 = -c.real * kn
    gy2 = -t.imag - gy0 * lon0 - gy1 * lat0
    return [v * zoom for v in (gx0, gx1, gx2)], [v * zoom for v in (gy0, gy1, gy2)]


def frame_rect(drawings, page):
    best = None
    for d in drawings:
        r = d["rect"]
        if r.width > page.rect.width * 0.8 and r.height > page.rect.height * 0.6 and not d.get("fill"):
            if best is None or r.width * r.height > best.width * best.height:
                best = r
    return best or fitz.Rect(15, 40, page.rect.width - 15, page.rect.height - 40)


# ---- airport diagrams ----------------------------------------------------------------------------------------
def runway_pairs(apt):
    ends = {r["id"]: r for r in apt.get("runways", []) if r.get("lat") is not None}
    out, seen = [], set()
    for rid, r in ends.items():
        m = re.match(r"(\d+)([LCR]?)", rid)
        if not m:
            continue
        num = (int(m.group(1)) + 18 - 1) % 36 + 1
        side = {"L": "R", "R": "L", "C": "C", "": ""}[m.group(2)]
        oid = f"{num:02d}{side}"
        o = ends.get(oid)
        if not o or (oid, rid) in seen:
            continue
        seen.add((rid, oid))
        a, b = (r["lat"], r["lon"]), (o["lat"], o["lon"])
        brg = bearing(a, b)
        a_end = move(a, brg + 180, r.get("displaced") or 0)
        b_end = move(b, brg, o.get("displaced") or 0)
        fn, fe = ft_per_deg(a[0])
        length = math.hypot((b_end[0] - a_end[0]) * fn, (b_end[1] - a_end[1]) * fe)
        out.append({"a": a_end, "b": b_end, "brg": brg, "len": length, "hard": r.get("surface") == "HARD"})
    return out


def georef_apd(page, apt, zoom):
    drawings = page.get_drawings()
    shapes = []
    for d in drawings:
        f = d.get("fill")
        if not f or max(f) > 0.15:  # solid black
            continue
        ax = long_axis(path_points(d))
        if not ax:
            continue
        p1, p2, L, w = ax
        if L < 30 or w <= 0 or w > L / 6:
            continue
        shapes.append((p1, p2, L))
    rws = runway_pairs(apt)
    if not shapes or not rws:
        return None
    cands = []
    for p1, p2, L in shapes:
        pb = math.degrees(math.atan2(p2[0] - p1[0], -(p2[1] - p1[1]))) % 360  # page bearing, up = 0
        for r in rws:
            d = (pb - r["brg"]) % 180
            if min(d, 180 - d) < 4:
                cands.append((L / r["len"], p1, p2, pb, r))
    if not cands:
        return None
    # The scale most matches agree on (within 4 %).
    best = max(cands, key=lambda c: sum(1 for o in cands if abs(o[0] / c[0] - 1) < 0.04))
    used, pairs, taken = set(), [], set()
    lat0, lon0 = apt["lat"], apt["lon"]
    kn, ke = ft_per_deg(lat0)
    for s, p1, p2, pb, r in sorted(cands, key=lambda c: abs(c[0] / best[0] - 1)):
        if abs(s / best[0] - 1) >= 0.04 or id(r) in used or (p1, p2) in taken:
            continue
        used.add(id(r))
        taken.add((p1, p2))
        # The drawn end the runway's bearing runs from is end a.
        same = min((pb - r["brg"]) % 360, (r["brg"] - pb) % 360) < 90
        pa, pbb = (p1, p2) if same else (p2, p1)
        for ll, pp in ((r["a"], pa), (r["b"], pbb)):
            pairs.append((((ll[1] - lon0) * ke, (ll[0] - lat0) * kn), pp))
    if len(pairs) < 2:
        return None
    fit = fit_similarity(pairs)
    if not fit:
        return None
    c, t = fit
    if abs(math.degrees(math.atan2(c.imag, c.real))) > 5:
        return None
    resid = max(abs(complex(x, -y) - (c * complex(e, n) + t)) for (e, n), (x, y) in pairs)
    if resid > 8 * (1 if len(pairs) > 2 else 0.5):
        return None
    gx, gy = georef_from(c, t, lat0, lon0, zoom)
    fr = frame_rect(drawings, page)
    return gx, gy, [fr.x0 * zoom, fr.y0 * zoom, fr.x1 * zoom, fr.y1 * zoom], len(pairs), resid


# ---- approach plan views -------------------------------------------------------------------------------------
# The plan view is north up and to scale, apart from boxed insets marked "not to scale" (or "missed approach
# fix") and whatever lies past a scale break on a feeder route. It is tied to the earth by its fixes: every fix
# name printed in it (the approach's own coded fixes first, from the navigation data) is a candidate at each
# fix-like symbol near its label, and the airport's runway ends are candidates at the ends of the drawn bars that
# lie along each runway's true bearing. Pairs of candidates whose drawn direction is their true bearing propose a
# scale and offset; each distinct proposal is refined by least squares, and the one the most points agree with
# tightly is kept only if it passes every check in georef_plan. Fixes past a scale break simply do not agree.
PLAN_TOL = 3.0      # pt: a fix's symbol is this close to where the fit puts it
PLAN_RTOL = 1.5     # pt: a runway end is this close to a drawn bar's end
PLAN_TIGHT = 1.2    # pt: a match this close is evidence when proposals are compared
PLAN_RW_OK = 2.0    # pt: the cross-check's runway end is on a drawn bar
PLAN_LABEL = 40     # pt: a fix's symbol is within this of its printed name
NOT_FIX = {"IAF", "IF", "FAF", "MAP", "NM", "DME", "RWY", "HOLD", "NOPT", "VOR", "NDB", "ILS", "LOC", "MSA", "TDZE",
           "ELEV", "APT", "GPS", "RNAV", "RNP", "TWR", "ATIS", "NA", "LNAV", "VNAV", "LPV", "DA", "MDA", "AND", "THE",
           "FOR", "NOT", "TO", "AT", "OR", "SCALE", "ROUTE", "CHAN"}


def local_nm(lat, lon, lat0, lon0):
    return (lon - lon0) * 60.0 * math.cos(math.radians(lat0)), (lat - lat0) * 60.0


def inside(p, r, m=0.0):
    return r[0] - m <= p[0] <= r[2] + m and r[1] - m <= p[1] <= r[3] + m


def opposite(rid):
    m = re.match(r"(\d+)([LCR]?)", rid)
    return f"{(int(m.group(1)) + 18 - 1) % 36 + 1:02d}" + {"L": "R", "R": "L", "C": "C", "": ""}[m.group(2)] if m else None


def runway_ends(apt):
    """Each runway end's pavement end (its threshold moved back by its displacement): {id: (lat, lon)}."""
    ends = {r["id"]: r for r in apt.get("runways", []) if r.get("lat") is not None}
    out = {}
    for rid, r in ends.items():
        o = ends.get(opposite(rid) or "")
        if o:
            out[rid] = move((r["lat"], r["lon"]), bearing((r["lat"], r["lon"]), (o["lat"], o["lon"])) + 180, r.get("displaced") or 0)
    return out


def procedure_fixes(approach):
    """{fix: (lat, lon)} of every coded leg of the approach: transitions, final and missed approach."""
    out = {}
    if approach:
        legs = list(approach.get("final", [])) + list(approach.get("missed", []))
        for t in (approach.get("transitions") or {}).values():
            legs += t
        for leg in legs:
            if leg.get("fix") and leg.get("lat") is not None:
                out.setdefault(leg["fix"], (leg["lat"], leg["lon"]))
    return out


def plan_band(drawings, fr):
    """The plan view's top and bottom: the widest gap between the frame's full-width rules."""
    W = fr.x1 - fr.x0
    ys = {fr.y0, fr.y1}
    for d in drawings:
        if "s" not in d["type"] or (d.get("width") or 0) > 1.0:  # a rule is a thin stroke, not a track or a fill's edge
            continue
        for it in d["items"]:
            if it[0] == "l" and abs(it[1].y - it[2].y) < 0.5 and abs(it[1].x - it[2].x) > W * 0.45:
                ys.add(round(it[1].y, 1))
            elif it[0] == "re" and it[1].width > W * 0.45:
                ys |= {round(it[1].y0, 1), round(it[1].y1, 1)}
    ys = sorted(y for y in ys if fr.y0 - 1 <= y <= fr.y1 + 1)
    _, top, bot = max((ys[i + 1] - ys[i], ys[i], ys[i + 1]) for i in range(len(ys) - 1))
    return top, bot


def plan_insets(drawings, words, box):
    """Boxes in the plan view that are not of it, (x0, y0, x1, y1, not to scale): "(not to scale)" insets and
    missed approach fix boxes (True), and the airport sketch's box where it rises into a lower corner (False)."""
    hs, vs = [], []  # level and upright strokes: (x0, x1, y, width), (x, y0, y1, width)
    for d in drawings:
        if "s" not in d["type"]:
            continue
        lw = d.get("width") or 0
        for it in d["items"]:
            segs = []
            if it[0] == "l":
                segs = [(it[1], it[2])]
            elif it[0] == "re":
                r = it[1]
                segs = [(r.tl, r.tr), (r.bl, r.br), (r.tl, r.bl), (r.tr, r.br)]
            elif it[0] == "qu":
                q = it[1]
                segs = [(q.ul, q.ur), (q.ll, q.lr), (q.ul, q.ll), (q.ur, q.lr)]
            for a, b in segs:
                (ax, ay), (bx, by) = sorted([(a.x, a.y), (b.x, b.y)])
                if abs(ay - by) < 0.5 and bx - ax >= 10:
                    hs.append((ax, bx, ay, lw))
                elif abs(ax - bx) < 0.5 and abs(by - ay) >= 10:
                    vs.append((ax, min(ay, by), max(ay, by), lw))

    def near(w, texts, dx, dy):  # a word of texts after w on its line, or on the next line or two
        return any(x[4].strip("()").upper() in texts and -60 < x[0] - w[0] < dx and -2 < x[1] - w[1] < dy for x in words)

    area = (box[2] - box[0]) * (box[3] - box[1])
    out = []
    for w in words:
        t = w[4].strip("()").upper()
        if not ((t == "NOT" and near(w, {"SCALE"}, 60, 16)) or (t == "MISSED" and near(w, {"APCH", "APPROACH"}, 70, 10) and near(w, {"FIX"}, 90, 20))):
            continue
        mx, my = (w[0] + w[2]) / 2, (w[1] + w[3]) / 2
        if not inside((mx, my), box):
            continue
        # The box around the words: the smallest drawn box, or else the nearest thin rules above and below and
        # the nearest that close it on each side (the plan view's edge at the most).
        best = None
        for d in drawings:
            q = d["rect"]
            if "s" in d["type"] and q.width >= 40 and q.height >= 30 and q.width * q.height <= 0.5 * area and inside((mx, my), (q.x0, q.y0, q.x1, q.y1), 1):
                if best is None or q.width * q.height < best.width * best.height:
                    best = q
        if best is not None:
            r = (best.x0, best.y0, best.x1, best.y1, True)
        else:
            y0 = max([y for a, b, y, lw in hs if lw <= 0.6 and y < my and a - 1 <= mx <= b + 1] + [box[1]])
            y1 = min([y for a, b, y, lw in hs if lw <= 0.6 and y > my and a - 1 <= mx <= b + 1] + [box[3]])
            sides = [x for x, v0, v1, lw in vs if lw <= 0.6 and v0 - 2 <= y0 + 0.2 * (y1 - y0) and v1 + 2 >= y1 - 0.2 * (y1 - y0)]
            x0 = max([x for x in sides if x < mx] + [box[0]])
            x1 = min([x for x in sides if x > mx] + [box[2]])
            r = (max(x0, box[0]), max(y0, box[1]), min(x1, box[2]), min(y1, box[3]), True)
        if r[2] - r[0] >= 40 and r[3] - r[1] >= 30 and (r[2] - r[0]) * (r[3] - r[1]) <= 0.5 * area and r not in out:
            out.append(r)
    # The boxes that rise into the plan view's lower corners from below it (the airport sketch's).
    for ax, bx, y, _ in hs:
        if not (box[1] + 0.4 * (box[3] - box[1]) < y < box[3] - 1 and bx - ax >= 40):
            continue
        for edge, inner in ((ax, bx), (bx, ax)):
            if abs(edge - box[0]) < 1.5 or abs(edge - box[2]) < 1.5:
                if any(abs(vx - inner) < 1 and abs(v0 - y) < 1 and v1 >= box[3] - 1 for vx, v0, v1, _ in vs):
                    r = (min(ax, bx), y, max(ax, bx), box[3], False)
                    if r not in out:
                        out.append(r)
    return out


def plan_features(drawings, box):
    """Fix-like symbols [(x, y, size)] and runway bars [(end, end, length)] in the plan view. A symbol may be
    drawn in pieces: an RNAV waypoint's star is two like halves, and overlapping small pieces are one symbol."""
    pieces, bars = [], []
    for d in drawings:
        r = d["rect"]
        cx, cy = (r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2
        if not inside((cx, cy), box):
            continue
        items = d["items"]
        ops = "".join(it[0] for it in items)
        blackf = d.get("fill") is not None and max(d["fill"]) < 0.2
        blackc = d.get("color") is not None and max(d["color"]) < 0.2
        w, h = r.width, r.height
        # Runway bars: a single black stroke, or a long thin black fill.
        if d["type"] == "s" and blackc and 0.7 <= (d.get("width") or 0) <= 3.5 and ops == "l":
            a, b = items[0][1], items[0][2]
            if 2.5 <= math.dist((a.x, a.y), (b.x, b.y)) <= 80:
                bars.append(((a.x, a.y), (b.x, b.y), math.dist((a.x, a.y), (b.x, b.y))))
            continue
        if blackf and 3 <= max(w, h) <= 80 and len(items) <= 8:
            ax = long_axis(path_points(d))
            if ax and ax[2] >= 3 and 0 < ax[3] <= min(3.5, ax[2] / 4):
                bars.append((ax[0], ax[1], ax[2]))
                continue
        if max(w, h) <= 18 and (blackf or (blackc and (d.get("width") or 0) < 1.2)):
            c = (cx, cy)
            if ops in ("lll", "llll") and min(w, h) >= 3:  # a triangle: its centroid, not its box's centre
                pts = path_points(d)
                vs = [p for i, p in enumerate(pts[:-1]) if math.dist(p, pts[i + 1]) > 0.05] or pts
                if len(vs) >= 3:
                    c = (sum(p[0] for p in vs[:3]) / 3, sum(p[1] for p in vs[:3]) / 3)
            pieces.append([r.x0, r.y0, r.x1, r.y1, c])
    # A star's halves: like sizes, the second offset half their size down and right. (Two stars drawn close
    # together overlap each other just as much, so overlap alone cannot pair them.)
    pieces.sort(key=lambda p: (p[0], p[1]))
    paired = set()
    for i, a in enumerate(pieces):
        wa, ha = a[2] - a[0], a[3] - a[1]
        if i in paired or not (4 <= wa <= 14 and 4 <= ha <= 14):
            continue
        for j in range(i + 1, len(pieces)):
            b = pieces[j]
            if b[0] - a[0] > wa:
                break
            if j not in paired and abs(b[2] - b[0] - wa) <= 0.5 and abs(b[3] - b[1] - ha) <= 0.5 \
                    and abs(b[0] - a[0] - wa / 2) < 1 and abs(b[1] - a[1] - ha / 2) < 1:
                paired |= {i, j}
                a[:] = b[:] = [a[0], a[1], b[2], b[3], ((a[0] + b[2]) / 2, (a[1] + b[3]) / 2)]
                break
    # Overlapping pieces are one symbol; a track's arrowhead that only touches a symbol is not part of it.
    n = len(pieces)
    parent = list(range(n))

    def root(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    for i in range(n):
        a = pieces[i]
        for j in range(i + 1, n):
            b = pieces[j]
            if b[0] > a[2] + 0.2:
                break
            ox = min(a[2], b[2]) - max(a[0], b[0])
            oy = min(a[3], b[3]) - max(a[1], b[1])
            if ox < -0.05 or oy < -0.05:
                continue
            small = min(max(a[2] - a[0], 0.1) * max(a[3] - a[1], 0.1), max(b[2] - b[0], 0.1) * max(b[3] - b[1], 0.1))
            if max(ox, 0.1) * max(oy, 0.1) >= 0.15 * small:
                parent[root(i)] = root(j)
    groups = {}
    for i in range(n):
        groups.setdefault(root(i), []).append(pieces[i])
    syms = []

    def add(x0, y0, x1, y1, c):
        w, h = x1 - x0, y1 - y0
        if 3 <= max(w, h) <= 20 and min(w, h) >= 0.55 * max(w, h) and not any(abs(c[0] - s[0]) < 0.3 and abs(c[1] - s[1]) < 0.3 for s in syms):
            syms.append((c[0], c[1], max(w, h)))

    for g in groups.values():
        x0, y0 = min(p[0] for p in g), min(p[1] for p in g)
        x1, y1 = max(p[2] for p in g), max(p[3] for p in g)
        if max(x1 - x0, y1 - y0) <= 20:
            add(x0, y0, x1, y1, g[0][4] if len(g) == 1 else ((x0 + x1) / 2, (y0 + y1) / 2))
        else:
            for p in g:
                add(*p)
    return syms, bars


def clusters(pts, d=12.0):
    """The points more than d apart: matches that are independent evidence."""
    out = []
    for p in pts:
        if all(math.dist(p, q) > d for q in out):
            out.append(p)
    return out


def fit_north_up(m):
    """Least-squares scale s (pt/NM) and offset: x = tx + s*E, y = ty - s*N, over matches [(known, point, miss)]."""
    pts = [(k["en"], c) for k, c, _ in m]
    n = len(pts)
    if n < 2:
        return None
    mE = sum(e[0] for e, _ in pts) / n
    mN = sum(e[1] for e, _ in pts) / n
    mx = sum(p[0] for _, p in pts) / n
    my = sum(p[1] for _, p in pts) / n
    den = sum((e[0] - mE) ** 2 + (e[1] - mN) ** 2 for e, _ in pts)
    if den == 0:
        return None
    s = sum((e[0] - mE) * (p[0] - mx) - (e[1] - mN) * (p[1] - my) for e, p in pts) / den
    return s, mx - s * mE, my + s * mN


def georef_plan(page, apt, fixes, zoom, approach=None, debug=None):
    """(gx, gy, plan, points, worst miss) of an approach plate's plan view, or None. debug, a dict, gets why."""
    dbg = debug if debug is not None else {}
    drawings = page.get_drawings()
    fr = frame_rect(drawings, page)
    top, bot = plan_band(drawings, fr)
    box = (fr.x0, top, fr.x1, bot)
    words = page.get_text("words")
    insets = plan_insets(drawings, words, box)
    lat0, lon0 = apt["lat"], apt["lon"]
    syms, bars = plan_features(drawings, box)
    syms = [s for s in syms if not any(inside(s, r, 1) for r in insets)]
    bars = [b for b in bars if not any(inside(b[0], r, 1) or inside(b[1], r, 1) for r in insets)]
    pf = procedure_fixes(approach)
    labels = {}
    for w in words:
        name = re.sub(r"^\(|[),.*]+$", "", w[4])
        c = ((w[0] + w[2]) / 2, (w[1] + w[3]) / 2)
        if inside(c, box) and not any(inside(c, r) for r in insets) and re.fullmatch(r"[A-Z]{2,5}|RW\d\d[LCR]?", name) and name not in NOT_FIX:
            labels.setdefault(name, []).append(c)
    knowns = []  # {name, en (NM east, north of the airport), cands [(x, y, size)], rwy?}
    for name, labs in labels.items():
        ll = pf.get(name) or (min(fixes[name], key=lambda p: (p[0] - lat0) ** 2 + (p[1] - lon0) ** 2) if name in fixes else None)
        if not ll:
            continue
        en = local_nm(ll[0], ll[1], lat0, lon0)
        cands = [s for s in syms if any(math.dist(s[:2], lab) < PLAN_LABEL for lab in labs)]
        if cands and math.hypot(*en) <= 60:
            knowns.append({"name": name, "en": en, "cands": cands})
    named = len(knowns)
    rends = runway_ends(apt)
    for rid, ll in rends.items():
        brg = math.radians(bearing(ll, rends[opposite(rid)]))
        cands = []
        for a, b, L in bars:
            for p0, p1 in ((a, b), (b, a)):  # p0 at this end, p1 towards the far one
                d = math.atan2(p1[0] - p0[0], -(p1[1] - p0[1])) - brg
                if L >= 3 and abs(math.atan2(math.sin(d), math.cos(d))) < math.radians(3):
                    cands.append((p0[0], p0[1], 0.0))
        if cands:
            knowns.append({"name": "RWY" + rid, "en": local_nm(ll[0], ll[1], lat0, lon0), "cands": cands, "rwy": True})
    dbg.update(labels=sorted(labels), knowns=[k["name"] for k in knowns])
    if not named or len(knowns) < 3:
        dbg["why"] = "no fix names by symbols" if not syms or not labels else "too few fix names by symbols"
        return None

    def score(s, tx, ty):
        """[(known, point, miss)]: each known at the one candidate close to where (s, tx, ty) puts it."""
        got = {}
        for k in knowns:
            px, py = tx + s * k["en"][0], ty - s * k["en"][1]
            near = sorted((math.hypot(c[0] - px, c[1] - py), c) for c in k["cands"] if abs(c[0] - px) < 2 * PLAN_TOL and abs(c[1] - py) < 2 * PLAN_TOL)
            if not near or near[0][0] > (PLAN_RTOL if k.get("rwy") else PLAN_TOL):
                continue
            d, c = near[0]
            # A row of like shapes (a localizer's feathers, a hatched border) proves nothing: another shape of
            # about the same size about as close makes the match ambiguous.
            if not k.get("rwy") and any(math.dist(o[:2], c[:2]) > 1.5 and abs(o[2] / c[2] - 1) < 0.3 for dd, o in near[1:] if dd < 2 * PLAN_TOL):
                continue
            key = (round(c[0], 1), round(c[1], 1))
            if key not in got or got[key][2] > d:
                got[key] = (k, c, d)
        return list(got.values())

    proposals = []
    for i, ki in enumerate(knowns[:named]):  # a pair needs a named fix
        for kj in knowns[i + 1:]:
            ge, gn = kj["en"][0] - ki["en"][0], kj["en"][1] - ki["en"][1]
            gl = math.hypot(ge, gn)
            if gl < 0.8:
                continue
            gang = math.atan2(ge, gn)
            for a in ki["cands"]:
                for b in kj["cands"]:
                    vx, vy = b[0] - a[0], b[1] - a[1]
                    vl = math.hypot(vx, vy)
                    if vl < 20 or not (3 <= vl / gl <= 60):
                        continue
                    dang = (math.atan2(vx, -vy) - gang + math.pi) % (2 * math.pi) - math.pi
                    if abs(dang) * vl > 2.5:  # north up: the pair's drawn direction is its true bearing
                        continue
                    s = vl / gl
                    m = score(s, a[0] - s * ki["en"][0], a[1] + s * ki["en"][1])
                    proposals.append((len(m), -sum(x[2] for x in m), m))
    if not proposals:
        dbg["why"] = "no two fixes agree in direction"
        return None
    proposals.sort(key=lambda p: (p[0], p[1]), reverse=True)
    ends = [e for b in bars for e in b[:2]]
    rw_en = {rid: local_nm(ll[0], ll[1], lat0, lon0) for rid, ll in rends.items()}

    def runways(f):
        """How far each runway end the fit puts in the plan view is from a drawn bar's end, and the verdict:
        "on" all on bars, "none" none, "bad" some (the fit is wrong where the runways are drawn)."""
        rw = []
        for rid, en in rw_en.items():
            p = (f[1] + f[0] * en[0], f[2] - f[0] * en[1])
            if inside(p, box) and not any(inside(p, r) for r in insets):
                rw.append((rid, min([math.dist(p, e) for e in ends] or [99])))
        on = sum(1 for _, d in rw if d <= PLAN_RW_OK)
        return rw, "bad" if 0 < on < len(rw) else "on" if on else "none"

    def refine(m):
        """Least squares on the matches, matched again: (fit, matches, evidence), evidence being the named
        fixes (one per place) and runway ends that agree to within PLAN_TIGHT."""
        f = fit_north_up(m)
        for _ in range(3):
            if not f:
                return None
            m2 = score(*f)
            if len(m2) < len(m):
                break
            m, f = m2, fit_north_up(m2)
        if not f:
            return None
        close = [(k, c) for k, c, _ in m if math.dist((f[1] + f[0] * k["en"][0], f[2] - f[0] * k["en"][1]), c[:2]) <= PLAN_TIGHT]
        return f, m, len(clusters([c[:2] for k, c in close if not k.get("rwy")])) + sum(1 for k, _ in close if k.get("rwy"))

    # Each distinct solution (proposals that share two pairs are one), refined; one that puts the runways partly
    # off the drawn ones is out.
    sols = []
    for n, _, pm in proposals:
        if len(sols) >= 80 or (sols and len(clusters([c[:2] for _, c, _ in pm])) < max(x[2] for x in sols) - 2):
            break
        pairs = {(k["name"], c[:2]) for k, c, _ in pm}
        if any(len(pairs & x[3]) >= 2 for x in sols):
            continue
        r = refine(pm)
        if r and runways(r[0])[1] != "bad":
            sols.append((r[0], r[1], r[2], pairs | {(k["name"], c[:2]) for k, c, _ in r[1]}))
    if not sols:
        dbg["why"] = "the runways are not where any fit puts them"
        return None
    sols.sort(key=lambda x: (x[2], len(x[1])), reverse=True)
    (s, tx, ty), m, evidence, _ = sols[0]
    mine = {(k["name"], c[:2]) for k, c, _ in m}
    alt = max([x[2] for x in sols[1:] if len(x[3] & mine) <= 1], default=0)  # the best other solution
    pred = lambda en, f=(s, tx, ty): (f[1] + f[0] * en[0], f[2] - f[0] * en[1])  # noqa: E731
    res = [math.dist(pred(k["en"]), c[:2]) for k, c, _ in m]
    loo = []  # each point as the others place it
    for i, (k, c, _) in enumerate(m):
        f = fit_north_up(m[:i] + m[i + 1:])
        loo.append(math.dist(pred(k["en"], f), c[:2]) if f else 99)
    pts = [c[:2] for _, c, _ in m]
    mx, my = sum(p[0] for p in pts) / len(pts), sum(p[1] for p in pts) / len(pts)
    sxx = sum((p[0] - mx) ** 2 for p in pts) / len(pts)
    syy = sum((p[1] - my) ** 2 for p in pts) / len(pts)
    sxy = sum((p[0] - mx) * (p[1] - my) for p in pts) / len(pts)
    thin = math.sqrt(max(0.0, (sxx + syy) / 2 - math.sqrt(((sxx - syy) / 2) ** 2 + sxy ** 2)))  # spread across
    ext = max(math.dist(a, b) for a in pts for b in pts)
    rw, rw_state = runways((s, tx, ty))
    nnamed = len(clusters([c[:2] for k, c, _ in m if not k.get("rwy")]))
    nrw = sum(1 for k, _, _ in m if k.get("rwy"))
    apt_xy = pred((0.0, 0.0))
    dbg.update(scale=s, tx=tx, ty=ty, named=nnamed, runway_ends=nrw, runways=rw_state, evidence=evidence, alt=alt,
               resid=max(res), loo=max(loo), thin=thin, extent=ext, matches=[(k["name"], round(d, 2)) for k, _, d in m])
    why = None
    if rw_state == "on" and not ((nnamed >= 2 and nnamed + nrw >= 4) or (nnamed == 1 and nrw >= 4 and max(res) <= 1.0 and max(loo) <= 2.0)):
        why = "too few points agree"
    elif rw_state == "none" and (nnamed < 4 or thin < 8):
        why = "no drawn runway to check by: needs four fixes, not in a line"
    elif not (3 <= s <= 30):
        why = "implausible scale"
    elif max(res) > 3.0 or max(loo) > 4.0:
        why = "residual"
    elif ext < 60:
        why = "points too close together"
    elif thin < 8 and max(res) > 2.0:
        why = "points in a line: needs all within 2 pt"
    elif alt > evidence - 2:
        why = "ambiguous: another fit agrees nearly as well"
    elif not inside(apt_xy, box) or any(inside(apt_xy, r) for r in insets):
        why = "airport outside the plan view"
    dbg["why"] = why
    if why:
        return None
    # The aircraft is drawn inside the plan view. A not-to-scale inset is cut off if that keeps every matched
    # point and the airport and three quarters of the plan view; one that is not, and the airport sketch's box,
    # stay listed in "insets" (image px; the aircraft drawn there is where it is, over a box that is not).
    plan = list(box)
    keep = pts + [apt_xy]
    left = []
    for r in insets:
        cuts = []
        if not r[4]:
            left.append(r)
            continue
        for side, v in ((0, r[2]), (2, r[0]), (1, r[3]), (3, r[1])):
            c = list(plan)
            c[side] = v
            if c[0] < c[2] and c[1] < c[3] and all(inside(p, c) for p in keep) and not (c[0] < r[2] and r[0] < c[2] and c[1] < r[3] and r[1] < c[3]):
                cuts.append(c)
        best = max(cuts, key=lambda c: (c[2] - c[0]) * (c[3] - c[1]), default=None)
        if best and (best[2] - best[0]) * (best[3] - best[1]) >= 0.75 * (plan[2] - plan[0]) * (plan[3] - plan[1]):
            plan = best
        else:  # cutting it off would lose too much of the plan view, or a fix
            left.append(r)
    dbg["insets"] = []
    for r in left:
        q = [round(v * zoom) for v in r[:4]]
        if r[0] < plan[2] and plan[0] < r[2] and r[1] < plan[3] and plan[1] < r[3] and q not in dbg["insets"]:
            dbg["insets"].append(q)
    k = 60.0 * s * zoom
    kx = k * math.cos(math.radians(lat0))
    gx = [kx, 0.0, tx * zoom - kx * lon0]
    gy = [0.0, -k, ty * zoom + k * lat0]
    return gx, gy, [v * zoom for v in plan], len(m), max(res)


# ---- procedure idents ------------------------------------------------------------------------------------------
NUM = {"ONE": 1, "TWO": 2, "THREE": 3, "FOUR": 4, "FIVE": 5, "SIX": 6, "SEVEN": 7, "EIGHT": 8, "NINE": 9}


def match_approach(name, apt):
    m = re.search(r"RWY\s+(\d+[LCR]?)", name)
    rwy = m.group(1) if m else None
    vm = re.search(r"\)\s*([W-Z])\s+RWY|\b([W-Z])\s+RWY|-([A-H])$", name)
    var = next((g for g in (vm.groups() if vm else ()) if g), None)
    fam = "ILS" if name.startswith("ILS") else "LOC" if name.startswith(("LOC", "LDA", "SDF")) else "RNAV (RNP)" if "RNP" in name else "RNAV (GPS)" if name.startswith(("RNAV", "GPS")) else "VOR" if name.startswith("VOR") else "NDB" if name.startswith("NDB") else None
    if not fam:
        return None
    best = None
    for a in apt.get("approaches", []):
        t = a.get("type", "")
        tfam = "RNAV (RNP)" if "RNP" in t else "RNAV (GPS)" if "RNAV" in t or t == "GPS" else "VOR" if t.startswith("VOR") or t == "TACAN" else t
        if tfam != fam and not (fam == "ILS" and tfam == "LOC"):
            continue
        if (a.get("runway") or None) != rwy and not (rwy is None and not a.get("runway")):
            continue
        if (a.get("variant") or None) != var:
            continue
        if best is None or (fam == "ILS" and tfam == "ILS"):
            best = a["ident"]
    return best


def match_proc(name, procs):
    words = re.sub(r"\(.*?\)|,.*$", "", name).split()
    if len(words) < 2 or words[-1] not in NUM:
        return None
    n = NUM[words[-1]]
    base = "".join(words[:-1])
    for p in procs:
        pid = p["id"]
        if not pid[-1:].isdigit() or int(pid[-1]) != n:
            continue
        stem = pid[:-1]
        if base.startswith(stem) or stem.startswith(base[:3]):
            return pid
    return None


# ---- main ------------------------------------------------------------------------------------------------------------
def render(page, zoom, quality):
    pix = page.get_pixmap(matrix=fitz.Matrix(zoom, zoom), colorspace=fitz.csGRAY, alpha=False)
    im = Image.frombytes("L", (pix.width, pix.height), pix.samples)
    buf = io.BytesIO()
    im.save(buf, "WEBP", quality=quality, method=6)
    return buf.getvalue(), pix.width, pix.height


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--plates", type=Path, default=None)
    ap.add_argument("--navdb", type=Path, default=SIM / "data" / "navdb-pnw.json.gz")
    ap.add_argument("--out", type=Path, default=ROOT / ".build" / "nxi-charts")
    ap.add_argument("--zoom", type=float, default=2.0)
    ap.add_argument("--quality", type=int, default=55)
    ap.add_argument("-v", "--verbose", action="store_true", help="say why each approach plate is or is not geo-referenced")
    a = ap.parse_args(argv)
    plates = a.plates or latest_plates()
    if not plates or not (plates / "manifest.json").exists():
        print("charts: no cached FAA plates (run tools/plates/plates.py faa first)")
        return 1
    man = json.loads((plates / "manifest.json").read_text())
    db = json.load(gzip.open(a.navdb))
    by_ident = {x["ident"]: x for x in db["airports"]}
    fixes = {}
    for k in ("waypoints", "vors", "ndbs"):
        for w in db.get(k, []):
            fixes.setdefault(w["id"], []).append((w["lat"], w["lon"]))
    a.out.mkdir(parents=True, exist_ok=True)
    index = {"cycle": man.get("cycle", ""), "effective": man.get("effective", ""), "expires": man.get("expires", ""), "airports": {}}
    total = 0
    geo = 0
    iap = [0, 0]
    docs = {}
    for p in man["plates"]:
        faa = p.get("faa") or ""
        ident = p.get("icao") or ("K" + faa if "K" + faa in by_ident else faa)
        apt = by_ident.get(ident) or by_ident.get(faa)
        if not apt:
            continue
        ident = apt["ident"]
        src = plates / p["file"]
        if not src.exists():
            continue
        doc = docs.get(src) or fitz.open(src)
        docs[src] = doc
        pages = list(range(doc.page_count))
        if doc.page_count > 1 or p["chart_code"] in ("MIN", "HOT", "LAH"):
            key = re.sub(r"\s+", " ", p.get("airport", "")).upper()
            pages = [i for i in pages if key and key in re.sub(r"\s+", " ", doc[i].get_text()).upper()]
            if not pages:
                continue
        entry_list = index["airports"].setdefault(ident, {"name": apt.get("name", ""), "charts": []})["charts"]
        for k, pi in enumerate(pages):
            page = doc[pi]
            stem = Path(p["file"]).stem + (f"-{pi + 1}" if len(pages) > 1 or doc.page_count > 1 else "")
            rel = f"{ident}/{stem}.webp"
            dst = a.out / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            data, w, h = render(page, a.zoom, a.quality)
            dst.write_bytes(data)
            total += len(data)
            name = p["chart_name"] + (f" ({k + 1})" if len(pages) > 1 else "")
            e = {"id": stem, "code": p["chart_code"], "name": name, "file": rel, "w": w, "h": h}
            g = None
            why = {}
            if p["chart_code"] == "IAP":
                e["procedure"] = match_approach(p["chart_name"], apt)
            try:
                if p["chart_code"] == "APD":
                    g = georef_apd(page, apt, a.zoom)
                elif p["chart_code"] == "IAP" and not p.get("continuation"):
                    approach = next((x for x in apt.get("approaches", []) if x["ident"] == e.get("procedure")), None)
                    g = georef_plan(page, apt, fixes, a.zoom, approach, why)
                    iap[0] += 1
                    iap[1] += bool(g)
                    if a.verbose:
                        print(f"  {rel}: {'geo-referenced' if g else why.get('why')}" + (f" ({why['named']} fixes, {why['runway_ends']} runway ends, worst {why['resid']:.2f} pt)" if 'resid' in why else ""))
            except Exception as ex:  # a chart that confuses the reader is shown without the aircraft
                print(f"  {rel}: georef failed: {ex}", file=sys.stderr)
            if g:
                e["gx"], e["gy"], e["plan"] = [round(v, 3) for v in g[0]], [round(v, 3) for v in g[1]], [round(v) for v in g[2]]
                if why.get("insets"):
                    e["insets"] = why["insets"]
                geo += 1
            elif p["chart_code"] in ("DP", "ODP"):
                e["procedure"] = match_proc(p["chart_name"], apt.get("sids", []))
            elif p["chart_code"] == "STR":
                e["procedure"] = match_proc(p["chart_name"], apt.get("stars", []))
            if not e.get("procedure"):
                e.pop("procedure", None)
            entry_list.append(e)
    (a.out / "index.json").write_text(json.dumps(index, separators=(",", ":")))
    n = sum(len(v["charts"]) for v in index["airports"].values())
    print(f"charts: {n} charts for {len(index['airports'])} airports, {geo} geo-referenced ({iap[1]} of {iap[0]} approach plates), {total / 1e6:.1f} MB -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
