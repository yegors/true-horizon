"""OpenStreetMap runway ends: a source for runways the CAP aerodrome chart cannot measure and OurAirports does not
have, and a check on the others. © OpenStreetMap contributors, under the ODbL (docs/reference/attributions.md).

  python -I tools/plates/osm.py fetch     one Overpass query: Ontario's aeroway=runway ways and aeroway=threshold
                                          nodes, written to .build/assets/osm/<date>/ontario-runways.json
  python -I tools/plates/osm.py measure   OSM's ends against the ends measured off the CAP aerodrome charts

The extract is data only: it is parsed, never run, and stays out of the repository.

A way's end is the end of the pavement as mapped, not always the landing threshold. An end is used only when:
  - the way's ref names it (an end's number is its bearing less the plate's VAR, within 10 degrees of the ref's)
    or, with no ref, that bearing gives a number the plate's runway has;
  - the way's length agrees with the length the CAP aerodrome chart prints for the runway (the longest TORA of its
    declared distances) within the chart check's own tolerance, 60 ft;
  - its displacement is the declared distances' (TORA less LDA), laid along the runway from the pavement end. A
    threshold node OSM maps inside the runway where the chart gives no displacement withholds the end.
"""
import argparse, datetime, json, math, re, sys, urllib.parse, urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import aerodrome  # noqa: E402

assets = HERE.parent.parent / ".build" / "assets"
BASE = assets / "osm"
FILE = "ontario-runways.json"
QUERY = ('[out:json][timeout:240];area["ISO3166-2"="CA-ON"]["admin_level"="4"]->.on;'
         '(way["aeroway"="runway"](area.on);node["aeroway"="threshold"](area.on);'
         'way["aeroway"="aerodrome"](area.on););out tags geom;')
LENGTH_TOLERANCE_FT = 60    # The CAP chart check's own (aerodrome.LENGTH_TOLERANCE_FT).
NEAR_NM = 3.0               # How far from the aerodrome's reference point a runway may be.
THRESHOLD_NODE_FT = 50      # A threshold node further than this inside the pavement end is a displacement.
ATTRIBUTION = "© OpenStreetMap contributors"
FT_PER_NM = 6076.1


def latest():
    """The newest extract, and its date."""
    dated = sorted(p for p in BASE.iterdir() if (p / FILE).exists()) if BASE.exists() else []
    return (dated[-1] / FILE, dated[-1].name) if dated else (None, None)


def _ft(a, b):
    fn, fe = aerodrome.ft_per_deg(a[0])
    return math.hypot((b[0] - a[0]) * fn, (b[1] - a[1]) * fe)


def _true(a, b):
    p1, p2, dl = math.radians(a[0]), math.radians(b[0]), math.radians(b[1] - a[1])
    return math.degrees(math.atan2(math.sin(dl) * math.cos(p2),
                                   math.cos(p1) * math.sin(p2) - math.sin(p1) * math.cos(p2) * math.cos(dl))) % 360


def _number(ident):
    m = re.match(r"(\d{1,2})", ident or "")
    return int(m.group(1)) if m else None


def _ends(geometry):
    """The two pavement ends of a runway way: its first and last nodes, or, for one mapped as an area, the middles
    of the two short sides (the vertices furthest along its longest axis)."""
    pts = [(p["lat"], p["lon"]) for p in geometry]
    if len(pts) > 3 and pts[0] == pts[-1]:
        pts = pts[:-1]
        a, b = max(((p, q) for p in pts for q in pts), key=lambda pq: _ft(*pq))
        t = math.radians(_true(a, b))
        fn, fe = aerodrome.ft_per_deg(a[0])
        along = sorted(pts, key=lambda p: (p[0] - a[0]) * fn * math.cos(t) + (p[1] - a[1]) * fe * math.sin(t))
        mid = lambda two: (sum(p[0] for p in two) / 2, sum(p[1] for p in two) / 2)  # noqa: E731
        return mid(along[:2]), mid(along[-2:]), "area"
    return pts[0], pts[-1], "line"


def runways(path=None):
    """Every runway way in the extract: {id, ref, idents, ends: [(lat, lon), (lat, lon)], length_ft, mapped},
    with the threshold nodes beside them."""
    path = path or latest()[0]
    if not path:
        return [], []
    data = json.load(open(path, encoding="utf-8"))["elements"]
    out = []
    for e in data:
        t = e.get("tags", {})
        if e["type"] != "way" or t.get("aeroway") != "runway" or not e.get("geometry"):
            continue
        a, b, mapped = _ends(e["geometry"])
        out.append({"id": e["id"], "ref": t.get("ref"), "idents": [s.strip().upper() for s in re.split(r"[/-]", t.get("ref") or "") if s.strip()],
                    "ends": [a, b], "length_ft": _ft(a, b), "mapped": mapped,
                    "nodes": [(p["lat"], p["lon"]) for p in e["geometry"]], "surface": t.get("surface")})
    thresholds = [(e["lat"], e["lon"], e.get("tags", {}).get("ref")) for e in data
                  if e["type"] == "node" and e.get("tags", {}).get("aeroway") == "threshold"]
    return out, thresholds


def ends_near(rws, thresholds, lat, lon, variation, declared, wanted):
    """The OSM runway ends near an aerodrome, by ident: {ident: {lat, lon, end_lat, end_lon, true, displaced_ft,
    length_ft, printed_ft, used, why, way}}. `variation` is the plate's VAR (west negative); `declared` the CAP
    chart's declared distances; `wanted` the idents the plates use."""
    out = {}
    for rw in rws:
        if min(_ft((lat, lon), e) for e in rw["ends"]) > NEAR_NM * FT_PER_NM:
            continue
        for i in (0, 1):
            a, b = rw["ends"][i], rw["ends"][1 - i]
            true = _true(a, b)
            mag = (true - (variation or 0)) % 360
            number = round(mag / 10) % 36 or 36
            # OSM's ref may be a designator the runway has since been renumbered from (CFR5's "09/27" is 10/28 on
            # the plates): the plate's ident is taken when the bearing gives its number within one, and the ref's
            # L, C or R, where it has one, must agree.
            near = lambda n: n is not None and abs((n * 10 - mag + 180) % 360 - 180) <= 10  # noqa: E731
            mine = next((r for r in rw["idents"] if near(_number(r))), None)
            side = re.search(r"[LCR]$", mine or "")
            pool = set(wanted) | set(declared)
            ident = next((w for w in sorted(pool) if near(_number(w)) and
                          (re.search(r"[LCR]$", w) or None) and side and w[-1] == side.group(0)), None) if side else \
                next((w for w in sorted(pool) if near(_number(w)) and not re.search(r"[LCR]$", w)), None)
            how = "ref" if mine and mine == ident else "ref, renumbered" if mine else "bearing"
            if ident is None or (rw["idents"] and not mine):
                continue
            e = {"end_lat": a[0], "end_lon": a[1], "true": round(true, 2), "length_ft": round(rw["length_ft"]),
                 "way": rw["id"], "ident_from": how, "mapped": rw["mapped"], "used": False}
            # The length the chart prints: the longest take-off run of the two directions.
            other = next((r for r in rw["idents"] if r != ident), None)
            toras = [declared.get(x, {}).get("TORA") for x in (ident, other) if x]
            toras = [t for t in toras if t]
            e["printed_ft"] = max(toras) if toras else None
            d = declared.get(ident, {})
            disp = max(0, d["TORA"] - d["LDA"]) if d.get("TORA") and d.get("LDA") else None
            # OSM's own threshold node on this runway, if it maps one inside the end.
            inside = [t for t in thresholds if _ft(a, t[:2]) < 1500 and _on_way(rw, t[:2])
                      and _ft(a, t[:2]) < _ft(b, t[:2]) and _ft(a, t[:2]) > THRESHOLD_NODE_FT]
            e["osm_threshold_ft"] = round(min(_ft(a, t[:2]) for t in inside)) if inside else None
            if e["printed_ft"] is None:
                e["why"] = "the CAP chart prints no length to check it against"
            elif abs(rw["length_ft"] - e["printed_ft"]) > LENGTH_TOLERANCE_FT:
                e["why"] = f"its length, {e['length_ft']} ft, misses the chart's {e['printed_ft']} ft"
            elif disp is None:
                e["why"] = "the chart's declared distances do not give its displacement"
            elif inside and not disp:
                e["why"] = f"OSM maps a threshold {e['osm_threshold_ft']} ft inside the end, the chart none"
            else:
                e["used"] = True
            disp = disp or 0
            fn, fe = aerodrome.ft_per_deg(a[0])
            e["lat"] = a[0] + disp * math.cos(math.radians(true)) / fn
            e["lon"] = a[1] + disp * math.sin(math.radians(true)) / fe
            e["displaced_ft"] = disp
            best = out.get(ident)
            if best is None or (e["used"], -abs(e["length_ft"] - (e["printed_ft"] or 0))) > \
                    (best["used"], -abs(best["length_ft"] - (best["printed_ft"] or 0))):
                out[ident] = e
    return out


def _on_way(rw, p):
    """Within 60 ft of the runway's line."""
    a, b = rw["ends"]
    fn, fe = aerodrome.ft_per_deg(a[0])
    bx, by = (b[1] - a[1]) * fe, (b[0] - a[0]) * fn
    px, py = (p[1] - a[1]) * fe, (p[0] - a[0]) * fn
    n = math.hypot(bx, by) or 1
    return abs(px * by - py * bx) / n < 60


def ends(edition=None, references=None):
    """OSM ends for every CAP aerodrome: {ICAO: {ident: end}}, with the extract's date in each end. `references`
    is {ICAO: (lat, lon, variation, idents)}, from the plates."""
    path, date = latest()
    if not path or not references:
        return {}
    rws, thr = runways(path)
    charts = _charts(edition)
    out = {}
    for icao, (lat, lon, var, idents) in references.items():
        got = ends_near(rws, thr, lat, lon, var, (charts.get(icao) or {}).get("declared") or {}, idents)
        for e in got.values():
            e["source"] = f"OpenStreetMap runway way {e['way']} ({ATTRIBUTION}, extract {date})"
        if got:
            out[icao] = got
    return out


def _charts(edition=None):
    base = assets / "plates" / "aerodromes" / "nav-canada"
    eds = sorted(p.name for p in base.iterdir() if (p / "aerodromes.json").exists()) if base.exists() else []
    if not eds:
        return {}
    ed = edition if edition in eds else eds[-1]
    return json.load(open(base / ed / "aerodromes.json", encoding="utf-8"))["aerodromes"]


def references(edition=None):
    """Each CAP aerodrome's reference point, VAR and runway idents, from the approach records' source."""
    base = assets / "plates" / "approaches" / "nav-canada"
    eds = sorted(p.name for p in base.iterdir() if p.is_dir()) if base.exists() else []
    if not eds:
        return {}
    recs = json.load(open(base / (edition if edition in eds else eds[-1]) / "approaches.json", encoding="utf-8"))["approaches"]
    out = {}
    for r in recs:
        rp = _dms(r.get("reference_point"))
        if rp is None:
            continue
        o = out.setdefault(r["icao"], [rp[0], rp[1], r.get("variation"), set()])
        o[3].update(re.findall(r"RWY (\d{1,2}[LCR]?)", r.get("name", "")))
    return {k: tuple(v) for k, v in out.items()}


def _dms(rp):
    """["535057N", "0893446W"] as degrees."""
    if not rp or len(rp) != 2:
        return None
    m1 = re.fullmatch(r"(\d{2})(\d{2})(\d{2})([NS])", rp[0] or "")
    m2 = re.fullmatch(r"(\d{3})(\d{2})(\d{2})([EW])", rp[1] or "")
    if not m1 or not m2:
        return None
    lat = int(m1[1]) + int(m1[2]) / 60 + int(m1[3]) / 3600
    lon = int(m2[1]) + int(m2[2]) / 60 + int(m2[3]) / 3600
    return (-lat if m1[4] == "S" else lat, -lon if m2[4] == "W" else lon)


def fetch():
    date = datetime.date.today().isoformat()
    out = BASE / date
    out.mkdir(parents=True, exist_ok=True)
    req = urllib.request.Request("https://overpass-api.de/api/interpreter",
                                 data=urllib.parse.urlencode({"data": QUERY}).encode(),
                                 headers={"User-Agent": "true-horizon-plates/1.0"})
    with urllib.request.urlopen(req, timeout=300) as r:
        (out / FILE).write_bytes(r.read())
    print(out / FILE)


def measure():
    """OSM's pavement ends against the physical ends measured off the CAP charts (aerodrome.chart_ends)."""
    chart = aerodrome.chart_ends()
    refs = references()
    osm = ends(references=refs)
    gaps, lens, rows = [], [], []
    for icao, ce in chart.items():
        for ident, c in ce.items():
            o = (osm.get(icao) or {}).get(ident)
            if not o:
                rows.append((icao, ident, "no OSM end"))
                continue
            g = _ft((c["end_lat"], c["end_lon"]), (o["end_lat"], o["end_lon"]))
            gaps.append((g, icao, ident, o["used"], o.get("why")))
            if o["printed_ft"]:
                lens.append(o["length_ft"] - o["printed_ft"])
    gaps.sort()
    q = lambda xs, f: xs[min(len(xs) - 1, int(f * len(xs)))]  # noqa: E731
    print(f"chart ends {sum(len(v) for v in chart.values())}, with an OSM end {len(gaps)}")
    if gaps:
        print("gap to the chart's end, ft: median %.0f, p90 %.0f, max %.0f" % (q(gaps, .5)[0], q(gaps, .9)[0], gaps[-1][0]))
        used = sorted(g for g in gaps if g[3])
        if used:
            print("  of the %d OSM would use: median %.0f, p90 %.0f, max %.0f" % (len(used), q(used, .5)[0], q(used, .9)[0], used[-1][0]))
        for g in gaps[-8:]:
            print("   %5.0f ft %s %s used=%s %s" % g)
    if lens:
        al = sorted(abs(x) for x in lens)
        print("OSM way length less the printed: |miss| median %.0f, p90 %.0f, max %.0f ft; within 60 ft: %d of %d" % (
            q(al, .5), q(al, .9), al[-1], sum(x <= LENGTH_TOLERANCE_FT for x in al), len(al)))
    for r in rows:
        print("   ", *r)


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("what", choices=["fetch", "measure", "show"])
    ap.add_argument("--only")
    a = ap.parse_args(argv)
    if a.what == "fetch":
        fetch()
    elif a.what == "measure":
        measure()
    else:
        refs = references()
        only = set(a.only.split(",")) if a.only else None
        for icao, got in sorted(ends(references={k: v for k, v in refs.items() if not only or k in only}).items()):
            for ident, e in sorted(got.items()):
                print(icao, ident, "used" if e["used"] else "not used", e.get("why") or "", e["length_ft"], e["printed_ft"],
                      e["displaced_ft"], e["ident_from"], e["mapped"])


if __name__ == "__main__":
    main()
