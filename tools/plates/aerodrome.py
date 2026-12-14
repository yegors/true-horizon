"""Runway ends measured off NAV CANADA's aerodrome charts (the CAP's APD pages).

    python -I tools/plates/aerodrome.py [--edition 2611] [--only CYAM,CDT9]

An aerodrome chart is a drawing to scale with a latitude and longitude graticule. This reads:
  graticule   the labelled grid lines ("46 29.5", "84 31"), each label paired with the line it names, fitted as
              an affine map from the page to latitude and longitude (some grids are turned a fraction of a
              degree), with the fit's residual and two checks that the chart really is to scale: aspect (east and
              north feet per point agree on the WGS 84 ellipsoid within 0.5 %) and skew (under 0.3 degrees)
  runways     paved runways are solid black shapes; gravel and turf ones are stippled with dots. Pieces cut by a
              taxiway are joined. Each is taken along its long axis: the two ends are the middles of its short
              sides, and its length and width come out in feet
  designators from each end's magnetic heading (the drawn true bearing and the plate's variation), matched to
              the runway idents the aerodrome is known by; L, C and R by their place across the runways
  length      the drawn length checked against what the chart prints: the declared distances (longest TORA less
              any displacement, TORA - LDA) or else the "LLLL x WW" label along the runway, within 60 ft or 2.5
              points of the chart, whichever is more. Only a runway that passes, on a chart to scale, with known
              idents, is `checked`; pack.py and procedure.py use only checked ends
and writes .build/assets/plates/aerodromes/nav-canada/<edition>/aerodromes.json. The charts draw a runway solid
from threshold to threshold, its displaced parts hollow, so a drawn end is a threshold; the physical end is that
moved back along the runway by the displacement (TORA - LDA, else OurAirports'). A chart that draws a displaced
part solid fails the length check, and OurAirports stays the source there.

Downloaded charts are untrusted data: this only parses them.
"""
import argparse
import csv
import json
import math
import re
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.dont_write_bytecode = True

import glyphs  # noqa: E402

root = HERE.parent.parent
assets = root / ".build" / "assets"
FT_PER_NM = 6076.1
WGS84_A_FT = 6378137.0 / 0.3048
WGS84_E2 = 0.00669437999014
ASPECT_TOLERANCE = 0.005  # A grid whose east and north scales differ by more than this is not drawn to scale.
SKEW_TOLERANCE_DEG = 0.3


def ft_per_deg(lat):
    """Feet in a degree of latitude and of longitude at a latitude, on the WGS 84 ellipsoid (a chart drawn on it
    shows a minute of longitude 0.3 % longer than a sphere would)."""
    s2 = math.sin(math.radians(lat)) ** 2
    m = WGS84_A_FT * (1 - WGS84_E2) / (1 - WGS84_E2 * s2) ** 1.5
    n = WGS84_A_FT / math.sqrt(1 - WGS84_E2 * s2)
    return math.radians(m), math.radians(n * math.cos(math.radians(lat)))
STIPPLE_PT = 0.7       # A stipple dot is a filled circle about half a point across.
STIPPLE_JOIN_PT = 3.0  # Dots of one runway sit closer than this.
LENGTH_TOLERANCE_FT = 60   # How far a drawn runway's length may be from the printed one for its ends to be used,
LENGTH_TOLERANCE_PT = 2.5  # or this many points of the chart, where its scale is coarser.


def _points(d):
    pts = []
    for it in d["items"]:
        if it[0] == "l":
            pts += [it[1], it[2]]
        elif it[0] == "re":
            r = it[1]
            pts += [r.tl, r.tr, r.br, r.bl]
        elif it[0] == "qu":
            pts += list(it[1])
        elif it[0] == "c":
            pts += [it[1], it[4]]
    return np.array([(p.x, p.y) for p in pts], float) if pts else np.zeros((0, 2))


def graticule(page, words):
    """The grid lines and their labels, fitted as latitude = a0 + a1.x + a2.y and longitude (east positive)
    = o0 + o1.x + o2.y: an affine fit, since a chart's grid can be turned a little off the page's axes."""
    segs = []
    for d in page.get_drawings():
        if d["type"] != "s":
            continue
        for it in d["items"]:
            if it[0] != "l":
                continue
            p, q = it[1], it[2]
            if math.dist(p, q) < 40:
                continue
            ang = math.degrees(math.atan2(q.y - p.y, q.x - p.x)) % 180
            if min(ang, 180 - ang) < 3:
                segs.append(("h", (p.x, p.y), (q.x, q.y)))
            elif abs(ang - 90) < 3:
                segs.append(("v", (p.x, p.y), (q.x, q.y)))
    labels = []
    ws = sorted(words, key=lambda w: (round(w.cy), w.cx))
    for w in ws:
        if abs(w.angle) > 2 or not re.fullmatch(r"\d{2}", w.text):
            continue
        nxt = [v for v in ws if v is not w and abs(v.cy - w.cy) < 1.5 and 0 < v.cx - w.cx < 16
               and re.fullmatch(r"\d{1,2}(\.\d+)?", v.text)]
        if not nxt:
            continue
        v = min(nxt, key=lambda v: v.cx - w.cx)
        if float(v.text) >= 60:
            continue
        labels.append((int(w.text) + float(v.text) / 60, (w.cx + v.cx) / 2, (w.cy + v.cy) / 2))
    # A label sits in a break at the end of its grid line, centred on it. Its line is the nearest segment of the
    # right direction whose extension passes within 8 points of the label and which reaches to within 40 points of
    # it. The segment's two ends are then points of known value; a label with no line found is a point itself
    # (good across its line, less so along it).
    pts = {"lat": [], "lon": []}
    used = {"lat": set(), "lon": set()}
    for value, x, y in labels:
        if 40 < value < 62:
            kind, want = "lat", "h"
        elif 70 < value < 100:
            kind, want = "lon", "v"
            value = -value  # West longitude.
        else:
            continue
        best = None
        for s in segs:
            if s[0] != want:
                continue
            (x0, y0), (x1, y1) = s[1], s[2]
            ux, uy = x1 - x0, y1 - y0
            n = math.hypot(ux, uy)
            ux, uy = ux / n, uy / n
            t = (x - x0) * ux + (y - y0) * uy
            off = abs(-(x - x0) * uy + (y - y0) * ux)
            reach = max(-t, t - n, 0)
            if off < 8 and reach < 40 and (best is None or off < best[0]):
                best = (off, s)
        if best:
            pts[kind] += [(value, *best[1][1]), (value, *best[1][2])]
        else:
            pts[kind].append((value, x, y))
        used[kind].add(round(value, 6))
    if len(used["lat"]) < 2 or len(used["lon"]) < 2:
        return None
    fit = {}
    for kind, main in (("lat", 2), ("lon", 1)):
        arr = np.array(pts[kind])
        A = np.c_[np.ones(len(arr)), arr[:, 1], arr[:, 2]]
        if np.linalg.matrix_rank(A, tol=1e-3) < 3:
            # Points on too few places to show a turn: the grid is taken square to the page.
            A2 = A[:, [0, main]]
            c2, *_ = np.linalg.lstsq(A2, arr[:, 0], rcond=None)
            coef = np.zeros(3)
            coef[0], coef[main] = c2
        else:
            coef, *_ = np.linalg.lstsq(A, arr[:, 0], rcond=None)
        fit[kind] = (coef, float(np.max(np.abs(A @ coef - arr[:, 0]))))
    la, lo = fit["lat"][0], fit["lon"][0]
    lat_mid = float(np.mean([p[0] for p in pts["lat"]]))
    fn, fe = ft_per_deg(lat_mid)
    # Gradients in feet per point: north is grad(lat), east is grad(lon) times cos(lat). On a chart to scale they
    # are the same length and square to each other.
    gn = np.array([la[1], la[2]]) * fn
    ge = np.array([lo[1], lo[2]]) * fe
    aspect = float(np.linalg.norm(ge) / np.linalg.norm(gn))
    skew = math.degrees(math.asin(min(1.0, abs(float(gn @ ge)) / (np.linalg.norm(gn) * np.linalg.norm(ge)))))
    turn = math.degrees(math.atan2(la[1], -la[2]))
    res_ft = max(fit["lat"][1] * fn, fit["lon"][1] * fe)
    return {"lat": la, "lon": lo, "lat_lines": len(used["lat"]), "lon_lines": len(used["lon"]),
            "residual_ft": round(res_ft, 1), "aspect": round(aspect, 4), "skew_deg": round(skew, 2),
            "turn_deg": round(turn, 2), "ft_per_pt": float(np.linalg.norm(gn))}


def _shape(pts):
    """Long axis, the two ends (middles of the short sides), length and width of a set of points, in points."""
    mid = pts.mean(axis=0)
    u, s, vt = np.linalg.svd(pts - mid, full_matrices=False)
    ax = vt[0]
    perp = np.array([-ax[1], ax[0]])
    t = (pts - mid) @ ax
    w = (pts - mid) @ perp
    width = float(w.max() - w.min())
    ends = []
    for sign in (-1, 1):
        edge = t.max() if sign > 0 else t.min()
        near = np.abs(t - edge) < max(width * 0.6, 1.0)
        cross = (w[near].max() + w[near].min()) / 2  # The middle of the short side, not the mean of its points.
        ends.append(mid + ax * edge + perp * cross)
    return ends, float(t.max() - t.min()), width


def runways(page, frame):
    """Solid black runway shapes and stippled ones, each as its two ends and its size in points."""
    found, dots = [], []
    for d in page.get_drawings():
        r = d["rect"]
        if not frame.contains(r):
            continue
        fill = d.get("fill")
        if fill is None or max(fill) > 0.05:
            continue
        if r.width < STIPPLE_PT and r.height < STIPPLE_PT and all(it[0] == "c" for it in d["items"]):
            dots.append(((r.x0 + r.x1) / 2, (r.y0 + r.y1) / 2))
            continue
        pts = _points(d)
        if len(pts) < 4 or any(it[0] == "c" for it in d["items"]):
            continue
        ends, length, width = _shape(pts)
        if width >= 1.5 and length >= 6 and length / width >= 1.5:
            found.append({"ends": ends, "length_pt": length, "width_pt": width, "drawn": "solid",
                          "pts": pts})
    # Stipple: dots joined into clusters, each an unpaved runway if long and thin enough.
    if dots:
        pts = np.array(dots)
        cell = {}
        for i, (x, y) in enumerate(pts):
            cell.setdefault((int(x // STIPPLE_JOIN_PT), int(y // STIPPLE_JOIN_PT)), []).append(i)
        parent = list(range(len(pts)))

        def find(i):
            while parent[i] != i:
                parent[i] = parent[parent[i]]
                i = parent[i]
            return i
        for (cx, cy), idx in cell.items():
            for dx in (-1, 0, 1):
                for dy in (-1, 0, 1):
                    for j in cell.get((cx + dx, cy + dy), []):
                        for i in idx:
                            if i < j and math.dist(pts[i], pts[j]) < STIPPLE_JOIN_PT:
                                parent[find(i)] = find(j)
        groups = {}
        for i in range(len(pts)):
            groups.setdefault(find(i), []).append(i)
        for idx in groups.values():
            if len(idx) < 30:
                continue
            g = pts[idx]
            ends, length, width = _shape(g)
            if width >= 1.5 and length >= 6 and length / width >= 1.5:
                # The dots stop about half a spacing short of the edge they fill to.
                gaps = []
                for i in idx:
                    cx, cy = int(pts[i][0] // STIPPLE_JOIN_PT), int(pts[i][1] // STIPPLE_JOIN_PT)
                    near = [math.dist(pts[i], pts[j]) for dx in (-1, 0, 1) for dy in (-1, 0, 1)
                            for j in cell.get((cx + dx, cy + dy), []) if j != i]
                    if near:
                        gaps.append(min(near))
                found.append({"ends": ends, "length_pt": length, "width_pt": width, "drawn": "stippled",
                              "pts": g, "inset_pt": float(np.median(gaps)) / 2 if gaps else 0.0})
    return [r for r in _join(found) if r["length_pt"] >= 40 and r["length_pt"] / r["width_pt"] >= 5]


def _axis(rw):
    (x0, y0), (x1, y1) = rw["ends"]
    return math.degrees(math.atan2(y1 - y0, x1 - x0)) % 180


def _join(found):
    """A runway drawn in pieces (cut where another crosses it, or by its markings) is one runway: pieces of the
    same kind and width on one line, with a gap no longer than a crossing runway, are joined."""
    joined = True
    while joined:
        joined = False
        for i, a in enumerate(found):
            for b in found[i + 1:]:
                if a["drawn"] != b["drawn"]:
                    continue
                turn = abs(((_axis(a) - _axis(b)) + 90) % 180 - 90)
                if turn > 1.5 or max(a["width_pt"], b["width_pt"]) > 1.4 * min(a["width_pt"], b["width_pt"]):
                    continue
                p0, p1 = np.array(a["ends"][0]), np.array(a["ends"][1])
                ax = (p1 - p0) / np.linalg.norm(p1 - p0)
                perp = np.array([-ax[1], ax[0]])
                off = [abs((np.array(e) - p0) @ perp) for e in b["ends"]]
                if max(off) > max(a["width_pt"], b["width_pt"]) / 2:
                    continue
                ta = sorted([0.0, float((p1 - p0) @ ax)])
                tb = sorted(float((np.array(e) - p0) @ ax) for e in b["ends"])
                gap = max(tb[0] - ta[1], ta[0] - tb[1])
                if gap > 40:
                    continue
                pts = np.vstack([a["pts"], b["pts"]])
                ends, length, width = _shape(pts)
                found[:] = [f for f in found if f is not a and f is not b]
                found.append({"ends": ends, "length_pt": length, "width_pt": max(a["width_pt"], b["width_pt"]),
                              "drawn": a["drawn"], "pts": pts, "pieces": a.get("pieces", 1) + b.get("pieces", 1),
                              "inset_pt": max(a.get("inset_pt", 0.0), b.get("inset_pt", 0.0))})
                joined = True
                break
            if joined:
                break
    return found


def declared(page):
    """The DECL DISTS table: {runway: {TORA, TODA, ASDA, LDA}} in feet, from the page's text."""
    words = page.get_text("words")
    rows = {}
    for w in words:
        rows.setdefault(round(w[1]), []).append(w)
    head = None
    for y, ws in sorted(rows.items()):
        texts = [w[4] for w in sorted(ws, key=lambda w: w[0])]
        if "DECL" in texts and "DISTS" in texts:
            head = [(w[0], w[2], w[4]) for w in sorted(ws, key=lambda w: w[0]) if w[4] not in ("DECL", "DISTS")]
            continue
        if head and texts and texts[0] in ("TORA", "TODA", "ASDA", "LDA"):
            for w in ws:
                for x0, x1, rwy in head:
                    if w[0] < x1 + 4 and w[2] > x0 - 4 and re.fullmatch(r"\d{3,5}", w[4]):
                        rows_rwy = declared.out.setdefault(rwy, {})
                        rows_rwy[texts[0]] = int(w[4])
    out, declared.out = declared.out, {}
    return out


declared.out = {}


def known_idents():
    """Runway idents by aerodrome, from OurAirports, with ends where it has them."""
    idents, ends = {}, {}
    with open(assets / "ourairports" / "runways.csv", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            if r.get("closed") == "1":
                continue
            for near in ("le", "he"):
                ident = r[f"{near}_ident"].strip().upper()
                if not ident:
                    continue
                idents.setdefault(r["airport_ident"], set()).add(ident)
                try:
                    lat, lon = float(r[f"{near}_latitude_deg"]), float(r[f"{near}_longitude_deg"])
                except ValueError:
                    continue
                ends.setdefault(r["airport_ident"], {})[ident] = {
                    "lat": lat, "lon": lon, "displaced_ft": float(r[f"{near}_displaced_threshold_ft"] or 0)}
    return idents, ends


def _number(ident):
    m = re.match(r"(\d{1,2})([LCR]?)$", ident)
    return (int(m[1]), m[2]) if m else (None, "")


def designate(rwys, variation, idents):
    """Each drawn end's runway ident: its landing direction's magnetic heading, matched to the idents known."""
    out = []
    for rw in rwys:
        for i in (0, 1):
            e = rw["ends_ll"][i]
            f = rw["ends_ll"][1 - i]
            true = _bearing(e[0], e[1], f[0], f[1])
            mag = (true - (variation or 0)) % 360
            num = round(mag / 10) % 36 or 36
            out.append({"rw": rw, "i": i, "true": true, "mag": mag, "num": num})
    # Parallel runways: L, C, R by position across the landing direction.
    for o in out:
        same = [p for p in out if abs(((p["true"] - o["true"] + 180) % 360) - 180) < 10]
        if len(same) > 1:
            t = math.radians(o["true"])
            right = (math.cos(t), -math.sin(t))  # In (east, north), the right of the landing direction.

            def across(p):
                lat, lon = p["rw"]["ends_ll"][p["i"]]
                return (lon * math.cos(math.radians(lat)) * right[0] + lat * right[1])
            order = [id(p) for p in sorted(same, key=across)]
            o["side"] = {2: "LR", 3: "LCR"}[len(order)][order.index(id(o))] if len(order) in (2, 3) else ""
        else:
            o["side"] = ""
    for o in out:
        cands = []
        for ident in idents:
            n, s = _number(ident)
            if n is None:
                continue
            dn = min((n - o["num"]) % 36, (o["num"] - n) % 36)
            if dn <= 1 and (s == o["side"] or not o["side"]):
                cands.append((dn, ident))
        o["ident"] = min(cands)[1] if cands else f"{o['num']:02d}{o['side']}"
        o["ident_known"] = bool(cands)
    return out


def _bearing(lat1, lon1, lat2, lon2):
    p1, p2, dl = math.radians(lat1), math.radians(lat2), math.radians(lon2 - lon1)
    y = math.sin(dl) * math.cos(p2)
    x = math.cos(p1) * math.sin(p2) - math.sin(p1) * math.cos(p2) * math.cos(dl)
    return math.degrees(math.atan2(y, x)) % 360


def _distance_ft(lat1, lon1, lat2, lon2):
    """Short distances on the ellipsoid: plenty for the length of a runway."""
    fn, fe = ft_per_deg((lat1 + lat2) / 2)
    return math.hypot((lat2 - lat1) * fn, (lon2 - lon1) * fe)


def read(page, variation, idents):
    words = glyphs.read_words(glyphs.page_glyphs(page))
    g = graticule(page, words)
    if not g:
        # The declared distances are text: kept, so another source's runway can still be checked against them.
        return {"why": "the graticule labels were not read", "declared": declared(page)}
    rwys = runways(page, page.rect)
    for rw in rwys:
        if rw.get("inset_pt"):
            p0, p1 = np.array(rw["ends"][0]), np.array(rw["ends"][1])
            ax = (p1 - p0) / np.linalg.norm(p1 - p0)
            rw["ends"] = [p0 - ax * rw["inset_pt"], p1 + ax * rw["inset_pt"]]
            rw["length_pt"] += 2 * rw["inset_pt"]

    def ll(p):
        return (g["lat"][0] + g["lat"][1] * p[0] + g["lat"][2] * p[1],
                g["lon"][0] + g["lon"][1] * p[0] + g["lon"][2] * p[1])
    for rw in rwys:
        rw["ends_ll"] = [ll(p) for p in rw["ends"]]
        rw["length_ft"] = _distance_ft(*rw["ends_ll"][0], *rw["ends_ll"][1])
        rw["width_ft"] = rw["width_pt"] * g["ft_per_pt"]
    # Small shapes that pass the runway test (a solid arrow, a building) are not runways: keep those at least 75 ft
    # wide and 1000 ft long.
    rwys = [r for r in rwys if r["width_ft"] >= 40 and r["length_ft"] >= 1000]
    ends = designate(rwys, variation, idents)
    decl = declared(page)
    out = {"graticule": {k: g[k] for k in ("lat_lines", "lon_lines", "residual_ft", "aspect", "skew_deg", "turn_deg")},
           "ft_per_pt": round(g["ft_per_pt"], 2), "declared": decl, "runways": []}
    tolerance = max(LENGTH_TOLERANCE_FT, LENGTH_TOLERANCE_PT * g["ft_per_pt"])
    out["length_tolerance_ft"] = round(tolerance)
    # A chart whose grid is not square and to scale is not used: the runways may be drawn true and the grid not.
    out["to_scale"] = abs(g["aspect"] - 1) <= ASPECT_TOLERANCE and g["skew_deg"] <= SKEW_TOLERANCE_DEG
    for rw in rwys:
        mine = [o for o in ends if o["rw"] is rw]
        names = [o["ident"] for o in mine]
        tora = [decl.get(n, {}).get("TORA") for n in names]
        # What the drawn shape should measure. The chart draws a runway solid from threshold to threshold and a
        # displaced part of it hollow, so the shape is the take-off run less each end's displacement, which is
        # that direction's TORA less its LDA. Without the table, the length printed along the runway.
        expect, against, displaced = None, None, {}
        if all(decl.get(n, {}).get("TORA") and decl.get(n, {}).get("LDA") for n in names) and len(names) == 2:
            run = max(decl[n]["TORA"] for n in names)
            displaced = {n: max(0, decl[n]["TORA"] - decl[n]["LDA"]) for n in names}
            expect, against = run - sum(displaced.values()), "declared distances"
        else:
            printed = _printed_length(words, rw)
            if printed:
                expect, against = printed, "length printed along it"
        miss = None if expect is None else round(rw["length_ft"] - expect)
        out["runways"].append({
            "idents": names, "drawn": rw["drawn"], "length_ft": round(rw["length_ft"]), "width_ft": round(rw["width_ft"]),
            "tora_ft": [t for t in tora if t], "expected_ft": expect, "checked_against": against,
            "length_miss_ft": miss, "checked": (miss is not None and abs(miss) <= tolerance and out["to_scale"]
                        and all(o["ident_known"] for o in mine)),
            "ends": [{"ident": o["ident"], "known": o["ident_known"], "lat": round(rw["ends_ll"][o["i"]][0], 7),
                      "lon": round(rw["ends_ll"][o["i"]][1], 7), "true": round(o["true"], 2),
                      "mag": round(o["mag"], 1), "displaced_ft": displaced.get(o["ident"])} for o in mine]})
    return out


def _printed_length(words, rw):
    """The "5002 x 148" label drawn along a runway: the length figure nearest the runway, turned with it."""
    p0, p1 = np.array(rw["ends"][0]), np.array(rw["ends"][1])
    n = np.linalg.norm(p1 - p0)
    ax = (p1 - p0) / n
    axis = math.degrees(math.atan2(ax[1], ax[0])) % 180
    best = None
    for w in words:
        if not re.fullmatch(r"\d{4,5}", w.text):
            continue
        turn = min(abs((w.angle - axis + 90) % 180 - 90), abs((-w.angle - axis + 90) % 180 - 90))
        if turn > 4:
            continue
        q = np.array([w.cx, w.cy]) - p0
        t = float(q @ ax)
        off = abs(float(q @ np.array([-ax[1], ax[0]])))
        if 0 < t < n and off < 25 and (best is None or off < best[0]):
            best = (off, int(w.text))
    return best[1] if best else None


def chart_ends(edition=None):
    """The runway thresholds measured off the aerodrome charts, where the chart is to scale, the runway's drawn
    length agrees with its printed one and both ends' idents are known: {ICAO: {ident: {lat, lon, true,
    displaced_ft, end_lat, end_lon, ...}}}. The threshold is the end of the solid shape; the physical end is
    behind it by the displacement the declared distances give."""
    base = assets / "plates" / "aerodromes" / "nav-canada"
    if not base.exists():
        return {}
    editions = sorted(p.name for p in base.iterdir() if (p / "aerodromes.json").exists())
    if not editions:
        return {}
    edition = edition if edition in editions else editions[-1]
    data = json.load(open(base / edition / "aerodromes.json", encoding="utf-8"))["aerodromes"]
    out = {}
    for icao, a in data.items():
        for rw in a.get("runways", []):
            if not rw.get("checked"):
                continue
            for e in rw["ends"]:
                d = e.get("displaced_ft") or 0
                back = (e["true"] + 180) % 360
                fn, fe = ft_per_deg(e["lat"])
                elat = e["lat"] + d * math.cos(math.radians(back)) / fn
                elon = e["lon"] + d * math.sin(math.radians(back)) / fe
                out.setdefault(icao, {})[e["ident"]] = {
                    "lat": e["lat"], "lon": e["lon"], "true": e["true"], "displaced_ft": d,
                    "end_lat": elat, "end_lon": elon, "length_ft": rw["length_ft"], "drawn": rw["drawn"],
                    "runway_length_ft": max(rw["tora_ft"]) if rw.get("tora_ft") else rw.get("expected_ft"),
                    "length_miss_ft": rw["length_miss_ft"], "checked_against": rw["checked_against"],
                    "ourairports_ft": e.get("ourairports_ft"), "page": a.get("page"), "edition": edition}
    return out


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--edition")
    ap.add_argument("--only")
    args = ap.parse_args(argv)
    import fitz
    base = assets / "plates" / "nav-canada"
    edition = args.edition or sorted(p.name for p in base.iterdir() if p.is_dir() and p.name.isdigit())[-1]
    manifest = json.load(open(base / edition / "manifest.json", encoding="utf-8"))
    recs = json.load(open(assets / "plates" / "approaches" / "nav-canada" / edition / "approaches.json",
                          encoding="utf-8"))["approaches"]
    variation = {}
    for r in recs:
        if r.get("variation") is not None:
            variation.setdefault(r["icao"], r["variation"])
    idents, oa_ends = known_idents()
    for r in recs:
        for rw in re.findall(r"RWY (\d{1,2}[LCR]?)", r.get("name", "")):
            idents.setdefault(r["icao"], set()).add(rw)
    only = set(args.only.split(",")) if args.only else None
    docs, result = {}, {}
    for p in manifest["plates"]:
        if p["chart_code"] != "APD" or (only and p["icao"] not in only) or p["icao"] in result:
            continue
        if p["file"] not in docs:
            docs[p["file"]] = fitz.open(base / edition / p["file"])
        page = docs[p["file"]][p["page"] - 1]
        try:
            got = read(page, variation.get(p["icao"]), idents.get(p["icao"], set()))
        except Exception as e:  # A chart this cannot read is recorded, not fatal.
            got = {"why": f"the reader failed: {e!r}"}
        got["page"] = p["page"]
        got["variation"] = variation.get(p["icao"])
        # The check: every end OurAirports also has, the distance between the two.
        for rw in got.get("runways", []):
            for e in rw["ends"]:
                o = oa_ends.get(p["icao"], {}).get(e["ident"])
                if o:
                    # OurAirports' threshold: its runway end moved down the runway by its displacement.
                    fn, fe = ft_per_deg(o["lat"])
                    t = math.radians(e["true"])
                    olat = o["lat"] + o["displaced_ft"] * math.cos(t) / fn
                    olon = o["lon"] + o["displaced_ft"] * math.sin(t) / fe
                    e["ourairports_ft"] = round(_distance_ft(e["lat"], e["lon"], olat, olon))
                    e["ourairports_along_ft"] = round(((olat - e["lat"]) * fn * math.cos(t)
                                                       + (olon - e["lon"]) * fe * math.sin(t)))
        result[p["icao"]] = got
        print(p["icao"], json.dumps({k: v for k, v in got.items() if k not in ("runways", "declared")}),
              [(rw["idents"], rw["drawn"], rw["length_ft"], rw["tora_ft"], [e.get("ourairports_ft") for e in rw["ends"]])
               for rw in got.get("runways", [])], flush=True)
    out = assets / "plates" / "aerodromes" / "nav-canada" / edition
    out.mkdir(parents=True, exist_ok=True)
    if only and (out / "aerodromes.json").exists():  # A partial run updates those aerodromes only.
        kept = json.load(open(out / "aerodromes.json", encoding="utf-8"))["aerodromes"]
        kept.update(result)
        result = dict(sorted(kept.items()))
    (out / "aerodromes.json").write_text(json.dumps({"edition": edition, "aerodromes": result}, indent=1),
                                         encoding="utf-8")


if __name__ == "__main__":
    main()
