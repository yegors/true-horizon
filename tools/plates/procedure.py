"""One NAV CANADA approach, read from its CAP plate into a procedure record.

    python -I tools/plates/procedure.py [--edition 2611] [--only CYTZ] [--out <dir>]

Joins what each reader gives:
  approaches.json   the plate's text layer and OCR (approaches.py, capocr.py): name, final course, navaid,
                    minimums, MSA, missed approach text, notes, elevations
  planview.py       the plan view: fixes at their symbols, legs with their printed track, distance, altitude
  profile.py        the profile: the fixes in order along the final, their roles, the distances between them
                    and to the threshold, segment altitudes, glidepath angle, TCH
  network.py        where the fixes are: a least-squares fit of the printed figures, tied to surveyed DME
                    stations and the runway threshold (NAV CANADA's aerodrome chart where it checks out,
                    else OurAirports, else OpenStreetMap where its runway passes the chart's length check),
                    with the drawing as a check
and writes one record per approach, .build/assets/plates/procedures/nav-canada/<edition>/<ICAO>/<id>.json, and an
index, procedures.json. The schema is in docs/systems/guidance/plate-reader.md. Every figure says where it came from; a fix or leg
that is not read with certainty is withheld and the record says why. pack.py packs from these records.

Downloaded charts are untrusted data: this only parses them.
"""
import argparse
import csv
import json
import math
import re
import sys
import time
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.dont_write_bytecode = True

import aerodrome  # noqa: E402
import network  # noqa: E402
import osm  # noqa: E402
import planview  # noqa: E402
import profile as profile_reader  # noqa: E402

root = HERE.parent.parent
assets = root / ".build" / "assets"
SCHEMA = "gnc-procedure/1"
FT_PER_NM = 6076.1
PATH_TOLERANCE_FT = 150  # How far a final fix's altitude may be from the descent angle through it.
ALIGNED_DEG = 1.0  # How close the final course must be to the runway's bearing to count as a course to its threshold.
ROLE_OF = {"IAF": "IAF", "IAWP": "IAF", "IF": "IF", "IWP": "IF", "FAF": "FAF", "FAWP": "FAF", "FAP": "FAF",
           "SDF": "SDF", "SDWP": "SDF", "MAP": "MAP", "MAWP": "MAP"}


# ---- Surveyed points ----------------------------------------------------------------------------------------
class Survey:
    """Canadian DME stations from OurAirports; runway thresholds from the CAP aerodrome charts where their
    drawn runway checks out (aerodrome.py), else OurAirports."""

    def __init__(self):
        self.navaids = {}
        with open(assets / "ourairports" / "navaids.csv", encoding="utf-8") as f:
            for r in csv.DictReader(f):
                if r["iso_country"] != "CA":
                    continue
                lat = r["dme_latitude_deg"] or r["latitude_deg"]
                lon = r["dme_longitude_deg"] or r["longitude_deg"]
                if not lat or not lon:
                    continue
                elev = r["dme_elevation_ft"] or r["elevation_ft"]
                self.navaids.setdefault(r["ident"], []).append({
                    "lat": float(lat), "lon": float(lon), "elev": float(elev) if elev else None, "type": r["type"],
                    "own_lat": float(r["latitude_deg"] or lat), "own_lon": float(r["longitude_deg"] or lon),
                    "name": r["name"], "dme": bool(r["dme_frequency_khz"] or r["dme_channel"] or "DME" in r["type"]),
                    "slaved": float(r["slaved_variation_deg"]) if r.get("slaved_variation_deg") else None,
                    "airport": r["associated_airport"]})
        self.ends = {}
        with open(assets / "ourairports" / "runways.csv", encoding="utf-8") as f:
            for r in csv.DictReader(f):
                ident = r["airport_ident"]
                if r.get("closed") == "1":
                    continue
                for near, far in (("le", "he"), ("he", "le")):
                    try:
                        lat, lon = float(r[f"{near}_latitude_deg"]), float(r[f"{near}_longitude_deg"])
                        lat2, lon2 = float(r[f"{far}_latitude_deg"]), float(r[f"{far}_longitude_deg"])
                    except ValueError:
                        continue
                    true = bearing(lat, lon, lat2, lon2)
                    shift = float(r[f"{near}_displaced_threshold_ft"] or 0) / FT_PER_NM
                    tlat, tlon = destination(lat, lon, true, shift) if shift else (lat, lon)
                    elev = r[f"{near}_elevation_ft"]
                    self.ends.setdefault(ident, {})[r[f"{near}_ident"].strip().upper()] = {
                        "lat": tlat, "lon": tlon, "true": true, "end_lat": lat, "end_lon": lon,
                        "displaced_ft": round(shift * FT_PER_NM), "elev": float(elev) if elev else None,
                        "source": "OurAirports runway end"}
        # NAV CANADA's own aerodrome chart, where it measures a runway whose drawn length agrees with its declared
        # one, comes first; OurAirports is kept as its second reading.
        for icao, chart in aerodrome.chart_ends().items():
            for ident, c in chart.items():
                oa = self.ends.get(icao, {}).get(ident)
                self.ends.setdefault(icao, {})[ident] = {
                    "lat": c["lat"], "lon": c["lon"], "true": c["true"], "end_lat": c["end_lat"], "end_lon": c["end_lon"],
                    "displaced_ft": c["displaced_ft"], "elev": (oa or {}).get("elev"),
                    "source": f"NAV CANADA aerodrome chart (CAP page {c['page']})",
                    "second_reading": ({"source": "OurAirports runway end", "miss_ft": c["ourairports_ft"]}
                                       if oa and c.get("ourairports_ft") is not None else None)}
        # OpenStreetMap (osm.py): the threshold of a runway neither of those gives, where its way passes the chart's
        # length check; for the others, a further reading kept in the record.
        for icao, got in osm.ends(references=osm.references()).items():
            for ident, o in got.items():
                have = self.ends.get(icao, {}).get(ident)
                if have:
                    have["osm_reading"] = {"source": o["source"], "miss_ft": round(distance_nm(
                        have["lat"], have["lon"], o["lat"], o["lon"]) * FT_PER_NM), "passes": o["used"],
                        **({"why_not": o["why"]} if o.get("why") else {})}
                elif o["used"]:
                    self.ends.setdefault(icao, {})[ident] = {
                        "lat": o["lat"], "lon": o["lon"], "true": o["true"], "end_lat": o["end_lat"],
                        "end_lon": o["end_lon"], "displaced_ft": o["displaced_ft"], "elev": None,
                        "source": o["source"], "osm": {"length_ft": o["length_ft"], "printed_ft": o["printed_ft"],
                                                       "ident_from": o["ident_from"]}}

    def station(self, ident, near_lat, near_lon):
        """The DME of that ident nearest the aerodrome (idents repeat across the country)."""
        best = None
        for s in self.navaids.get(ident, []):
            d = distance_nm(near_lat, near_lon, s["lat"], s["lon"])
            if d < 80 and (best is None or d < best[0]):
                best = (d, s)
        return best[1] if best else None


def bearing(lat1, lon1, lat2, lon2):
    p1, p2, dl = math.radians(lat1), math.radians(lat2), math.radians(lon2 - lon1)
    y = math.sin(dl) * math.cos(p2)
    x = math.cos(p1) * math.sin(p2) - math.sin(p1) * math.cos(p2) * math.cos(dl)
    return math.degrees(math.atan2(y, x)) % 360


def distance_nm(lat1, lon1, lat2, lon2):
    p1, p2 = math.radians(lat1), math.radians(lat2)
    a = math.sin((p2 - p1) / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(math.radians(lon2 - lon1) / 2) ** 2
    return 2 * 3440.065 * math.asin(math.sqrt(a))


def destination(lat, lon, true_deg, nm):
    d = nm / 3440.065
    p1, l1, t = math.radians(lat), math.radians(lon), math.radians(true_deg)
    p2 = math.asin(math.sin(p1) * math.cos(d) + math.cos(p1) * math.sin(d) * math.cos(t))
    l2 = l1 + math.atan2(math.sin(t) * math.sin(d) * math.cos(p1), math.cos(d) - math.sin(p1) * math.sin(p2))
    return math.degrees(p2), math.degrees(l2)


class Frame:
    """A flat frame in NM east and north of the aerodrome reference point: small enough for a plate."""

    def __init__(self, lat0, lon0):
        self.lat0, self.lon0 = lat0, lon0
        self.k = math.cos(math.radians(lat0))

    def en(self, lat, lon):
        return (lon - self.lon0) * 60 * self.k, (lat - self.lat0) * 60

    def latlon(self, e, n):
        return self.lat0 + n / 60, self.lon0 + e / (60 * self.k)


# ---- Missed approach text -------------------------------------------------------------------------------------
def missed_steps(text, fixes, navaid_idents):
    """The missed approach as steps a panel can fly, from its printed text. A clause not understood stops the
    reading: the steps before it are kept and the rest is returned unread."""
    steps, notes = [], []
    if not text:
        return steps, notes, None
    t = re.sub(r"\s+", " ", text.replace("°", "°")).strip()
    m = re.search(r"Do not exceed (\d{3}) ?kts? until ([A-Z]{3,5})\.?", t)
    if m:
        notes.append({"kind": "speed", "max_kt": int(m.group(1)), "until": fix_name(m.group(2), fixes)})
        t = (t[:m.start()] + t[m.end():]).strip()
    m = re.search(r"Requires a minimum climb gradient of (\d{3,4}) ft/NM to (\d{3,5})\.?", t)
    if m:
        notes.append({"kind": "climb_gradient", "ft_per_nm": int(m.group(1)), "to": int(m.group(2))})
        t = (t[:m.start()] + t[m.end():]).strip()
    m = re.search(r"As required,? shuttle climb\.?", t, re.I)
    if m:
        notes.append({"kind": "shuttle_climb"})
        t = (t[:m.start()] + t[m.end():]).strip()
    m = re.search(r"Expect vectors\.?", t, re.I)
    if m:
        notes.append({"kind": "expect_vectors"})
        t = (t[:m.start()] + t[m.end():]).strip()
    m = re.search(r"Hold as published(?: at (\d{3,5}))?\.?", t, re.I)
    hold_alt = None
    if m:
        hold_alt = int(m.group(1)) if m.group(1) else None
        notes.append({"kind": "hold_as_published", "altitude": hold_alt})
        t = (t[:m.start()] + t[m.end():]).strip()
    clauses = [c.strip(" .,") for c in re.split(r"(?i)\.\s*then\b|\bthen\b|\.\s+(?=[A-Z])", t) if c.strip(" .,")]
    alt = None
    for c in clauses:
        turn = None
        mt = re.search(r"\b(LEFT|RIGHT)\b", c)
        if mt:
            turn = mt.group(1)[0]
        ma = re.search(r"(?:[Cc]limb(?:ing)?(?: \w+)*? to|^To|continue climb to) (\d{3,5})\b", c)
        if ma:
            alt = int(ma.group(1))
        mh = re.search(r"(?:hdg|heading) (\d{3})°", c)
        md = re.search(r"direct(?: to)? ([A-Z]{2,5})(?: (VOR|NDB))?", c)
        mtrk = re.search(r"track (\d{3})°(?: to (\d{3,5}|[A-Z]{3,5}))?", c)
        mi = re.search(r"[Ii]ntercept (?:OBD |IBD )?\"?([A-Z]{2,3})\"? R-?(\d{3})°? to ([A-Z]{3,5})", c)
        # "Climb to 3400 on R-036": out along the approach's VOR radial, the final course carried on past the
        # station (or another station's, when named). Flown as the radial's course to the altitude.
        mr = None if mi else re.search(r"\bon (?:\"?([A-Z]{2,3})\"? )?R-?(\d{3})°?", c)
        if mr and not mh and not md:
            steps.append({"pt": "CA", "course": int(mr.group(2)), "radial": int(mr.group(2)),
                          "radial_from": mr.group(1), "turn": turn, "alt": alt,
                          "alt_limit": "at_or_above" if alt else None, "text": c})
            continue
        if mh and not mi:
            steps.append({"pt": "VA" if alt else "VM", "course": int(mh.group(1)), "turn": turn, "alt": alt,
                          "alt_limit": "at_or_above" if alt else None, "text": c})
        if mi:
            if mh:
                steps.append({"pt": "VI", "course": int(mh.group(1)), "turn": turn, "alt": alt,
                              "alt_limit": "at_or_above" if alt else None, "text": c})
            steps.append({"pt": "CF", "fix": fix_name(mi.group(3), fixes), "radial": int(mi.group(2)),
                          "radial_from": mi.group(1), "turn": None if mh else turn, "alt": alt,
                          "alt_limit": "at_or_above" if alt else None, "text": c})
        elif md:
            name = md.group(1)
            fx = name if md.group(2) or name in navaid_idents else fix_name(name, fixes)
            steps.append({"pt": "DF", "fix": fx, "turn": turn, "alt": alt, "alt_limit": "at_or_above" if alt else None,
                          "text": c, "navaid": md.group(2)})
        elif mtrk:
            target = mtrk.group(2)
            if target and target.isdigit():
                # "Climb track 100° to 140°" is read as a track; "track 075° to 4000" as a climb on it.
                steps.append({"pt": "CA", "course": int(mtrk.group(1)), "turn": turn, "alt": int(target),
                              "alt_limit": "at_or_above", "text": c})
            elif target:
                steps.append({"pt": "CF", "fix": fix_name(target, fixes), "course": int(mtrk.group(1)), "turn": turn,
                              "alt": alt, "alt_limit": "at_or_above" if alt else None, "text": c})
            else:
                steps.append({"pt": "CA", "course": int(mtrk.group(1)), "turn": turn, "alt": alt,
                              "alt_limit": "at_or_above" if alt else None, "text": c})
        elif not mh:
            if ma and steps and steps[-1].get("alt") is None:
                steps[-1]["alt"] = alt
                continue
            return steps, notes, c
    if hold_alt and steps:
        steps.append({"pt": "HM", "fix": steps[-1].get("fix"), "alt": hold_alt, "alt_limit": "at",
                      "text": "Hold as published", "hold": None})
    return steps, notes, None


def fix_name(name, fixes):
    """A fix named in OCR text, matched to the plate's own labels: the same name, or the one label a letter
    away. Returns the name as printed, or None when no label matches with certainty."""
    if name in fixes:
        return name
    near = [f for f in fixes if len(f) == len(name) and sum(a != b for a, b in zip(f, name)) == 1]
    return near[0] if len(near) == 1 else name


# ---- One approach -----------------------------------------------------------------------------------------------
def radial_tie(rec, out, net, survey, frame, fixes, on_final, final_true, lat0, lon0):
    """A VOR or NDB final is flown on a radial or bearing of the station, so every fix of it is on the line through
    the station's surveyed position along the final course: before the station (flying toward it) or past it.
    Which side is read from the plate: the station among the final's own fixes, the DME counting down or up
    along the final, or the station on the aerodrome ahead of the final. A VOR's radials are laid out on the
    station's own declination, where OurAirports has it; an NDB's bearings on the plate's variation."""
    kind = out.get("type") or ""
    ident = rec.get("nav_ident")
    if not ident or final_true is None or not (kind.startswith("VOR") or kind.startswith("NDB")):
        return
    st = survey.station(ident, lat0, lon0)
    if not st or not (("VOR" in st["type"]) if kind.startswith("VOR") else ("NDB" in st["type"])):
        return
    course = rec["final_course"]
    true = final_true
    if kind.startswith("VOR") and st.get("slaved") is not None:
        true = (course + st["slaved"]) % 360
    se, sn = frame.en(st["own_lat"], st["own_lon"])
    finals = [n for n in on_final if n != ident]
    if ident in on_final:
        at = on_final.index(ident)
        side = {n: ("before" if on_final.index(n) < at else "past") for n in finals}
    else:
        dmes = [fixes[n].get("dme") for n in finals if fixes[n].get("dme_from") == ident and fixes[n].get("dme") is not None]
        u = (math.sin(math.radians(true)), math.cos(math.radians(true)))
        ahead = se * u[0] + sn * u[1]  # The station's place along the final, from the aerodrome reference point.
        if len(dmes) >= 2 and all(a > b for a, b in zip(dmes, dmes[1:])):
            way = "before"
        elif len(dmes) >= 2 and all(a < b for a, b in zip(dmes, dmes[1:])):
            way = "past"
        elif ahead > -2.0:
            way = "before"
        else:
            return
        side = {n: way for n in finals}
    out["final_station"] = {"ident": ident, "type": st["type"], "radial_true": round(true, 2),
                            "declination": st.get("slaved") if kind.startswith("VOR") else None}
    for n, way in side.items():
        if way == "before":
            net.bearing_to(n, (se, sn), true, f"on the final course {course:03d}° to {ident}")
        else:
            net.bearing_to(n, (se, sn), (true + 180) % 360, f"on the final course {course:03d}° from {ident}")


def approach_type(name):
    n = name.upper()
    for key, val in (("RNAV (RNP)", "RNAV (RNP)"), ("RNAV (GNSS)", "RNAV (GNSS)"), ("ILS", "ILS"), ("LOC/DME BC", "LOC BC"),
                     ("LOC BC", "LOC BC"), ("LOC", "LOC"), ("VOR/DME", "VOR/DME"), ("VOR", "VOR"), ("NDB/DME", "NDB/DME"),
                     ("NDB", "NDB"), ("LDA", "LDA"), ("GNSS", "RNAV (GNSS)")):
        if key in n:
            return val
    return None


def build(rec, page, survey, edition, elsewhere=None):
    """The procedure record of one approach. `elsewhere`: fixes placed and accepted on the airport's other
    plates, {name: (lat, lon, plate name)}, each a reading of its own for the same fix here."""
    t0 = time.time()
    icao = rec["icao"]
    out = {"schema": SCHEMA, "airport": icao, "name": rec["name"], "type": approach_type(rec["name"]),
           "source": {"publisher": "NAV CANADA", "document": "Canada Air Pilot", "edition": edition,
                      "file": (rec.get("files") or [None])[0], "page": rec["pages"][0], "chart_id": rec.get("chart_id"),
                      "amendment": rec.get("amendment_date")},
           "withheld": [], "problems": []}
    arp = rec.get("reference_point")
    if not arp:
        out["withheld"].append({"what": "every fix", "why": "the aerodrome reference point is not printed"})
        return out
    lat0, lon0 = planview.dms(arp[0]), planview.dms(arp[1])
    frame = Frame(lat0, lon0)
    var = rec.get("variation")
    out["reference_point"] = {"lat": round(lat0, 6), "lon": round(lon0, 6), "source": "plate text"}
    out["variation"] = var
    runways = rec.get("runways") or []
    rw = runways[0] if len(runways) == 1 else None
    out["runway"] = rw
    end = survey.ends.get(icao, {}).get(rw) if rw else None
    # --- Read the drawing.
    plan = planview.read_page(page)
    prof = profile_reader.read_profile(page)
    # Names read for sure elsewhere on the plate: the profile's, and the text layer's (the header's MIN ALT fix).
    printed = {c.name for c in prof.columns if c.name} | {
        w[4] for w in page.get_text("words") if planview.FIX_NAME.match(w[4])}
    planview.place_fixes(plan, known_names=printed)
    planview.find_legs(plan)
    out["problems"] += plan.problems + prof.problems
    # --- The network.
    net = network.Network()
    fixes = {}
    for name, f in plan.fixes.items():
        if plan.scale:
            net.point(name, (f.x / plan.scale, -f.y / plan.scale))
        else:
            net.point(name)
        fixes[name] = {"roles": [ROLE_OF[r] for r in f.roles if r in ROLE_OF], "symbol": f.symbol,
                       "dme": f.dme, "dme_from": f.dme_from}
    final_true = (rec["final_course"] + var) % 360 if rec.get("final_course") is not None and var is not None else None
    # Profile columns, in flying order (away from the runway first).
    cols = sorted(prof.columns, key=lambda c: c.x * prof.toward) if prof.toward else list(prof.columns)
    col_names = []
    for c in cols:
        name = c.name
        if not name and c.dme is not None and rw:
            name = f"MA{rw}"[:6]
        if not name:
            col_names.append(None)
            continue
        col_names.append(name)
        net.point(name)
        fx = fixes.setdefault(name, {"roles": [], "symbol": None, "dme": None, "dme_from": None})
        for r in c.roles:
            if r in ROLE_OF and ROLE_OF[r] not in fx["roles"]:
                fx["roles"].append(ROLE_OF[r])
        if c.faf and "FAF" not in fx["roles"]:
            fx["roles"].append("FAF")
        if c.dme is not None:
            fx["dme"], fx["dme_from"] = c.dme, c.dme_from or fx["dme_from"]
        # The plan view's label prints a DME distance the profile may not ("KERPU 4.2 DME (YTP)" over a column
        # that shows the glidepath altitude), even where the reader does not find the label's symbol.
        lab = plan.labels.get(name)
        if fx["dme"] is None and lab and lab[1] is not None and lab[2]:
            fx["dme"], fx["dme_from"] = lab[1], lab[2]
        if c.altitude:
            fx["profile_altitude"] = c.altitude
        fx["to_threshold"] = c.to_threshold
    # Without a Maltese cross (a precision approach), the final approach fix is where the glidepath is
    # intercepted: the fix with "GP 1480" under it.
    if not any("FAF" in fixes[n]["roles"] for n in col_names if n):
        for name, c in zip(col_names, cols):
            if name and c.altitude:
                fixes[name]["roles"].append("FAF")
                break
    # A MAP named only by its DME is the missed approach point.
    for name, c in zip(col_names, cols):
        if name and name.startswith("MA") and c.dme is not None and "MAP" not in fixes[name]["roles"]:
            fixes[name]["roles"].append("MAP")
    # Segment altitudes: each fix is crossed at or above the altitude of the segment that ends at it.
    for s in prof.segments:
        downstream = s["x1"] if prof.toward > 0 else s["x0"]
        for name, c in zip(col_names, cols):
            if name and abs(c.x - downstream) < 1.5:
                fixes[name]["altitude"] = {"value": s["altitude"], "limit": "at_or_above" if s["limit"] in ("minimum", "at_or_above") else s["limit"],
                                           "source": "profile", "sure": s["sure"]}
    # A first guess for fixes the plan view does not show: back along the final from the threshold, by their
    # printed distance to it or their DME distance.
    if end and final_true is not None:
        te, tn = frame.en(end["lat"], end["lon"])
        back = math.radians(final_true + 180)
        for name, c in zip(col_names, cols):
            if name and name not in plan.fixes:
                d = c.to_threshold if c.to_threshold is not None else (c.dme or 1.0)
                net.point(name, start=(te + d * math.sin(back), tn + d * math.cos(back)))
    # Plan view legs: printed track and distance, in the direction flown.
    legs = []
    for lg in plan.legs:
        a, b = lg.start, lg.end
        if lg.track is not None and var is not None:
            t_true = (lg.track + var) % 360
            if abs((t_true - lg.page_bearing + 180) % 360 - 180) > 90:
                a, b = b, a
            if abs(((t_true - (lg.page_bearing if a == lg.start else lg.page_bearing + 180)) + 180) % 360 - 180) > 10:
                out["problems"].append(f"{a}-{b}: printed track {lg.track:03d} is {lg.page_bearing:.0f} true as drawn")
                continue
            net.track(a, b, t_true, f"plan view track {lg.track:03d}°")
        elif lg.arrow_to:
            a, b = (lg.start, lg.end) if lg.arrow_to == lg.end else (lg.end, lg.start)
        if lg.distance:
            net.distance(a, b, lg.distance, f"plan view distance {lg.distance}")
        legs.append({"from": a, "to": b, "track": lg.track, "distance": lg.distance, "altitude": lg.altitude,
                     "dashed": lg.dashed, "drawn_nm": round(lg.drawn_nm, 2)})
    # The final approach course, printed in the plate's heading, is the track from the final approach fix on.
    on_final = []
    seen_faf = False
    for name in col_names:
        if name:
            seen_faf = seen_faf or "FAF" in fixes[name]["roles"]
            if seen_faf:
                on_final.append(name)
    # The final course is printed more than once: in the heading as text, and as a track label along the
    # final in the plan view or the profile, read as outlines. Two readings that agree are two figures for the
    # acceptance rule (network.py takes away one figure at a time); the heading alone is one.
    course_twice = None
    if rec.get("final_course") is not None and final_true is not None:
        fc = rec["final_course"]
        along = [lg for lg in plan.legs if lg.track is not None and abs((lg.track - fc + 180) % 360 - 180) <= 1
                 and abs((lg.page_bearing - final_true + 90) % 180 - 90) <= 10]
        if along:
            course_twice = "plan view"
        elif any(abs((deg - fc + 180) % 360 - 180) <= 1 for _, deg in prof.tracks):
            course_twice = "profile"
    # A VOR or NDB final course leads to the threshold only when it is the runway's own (to the degree printed):
    # a straight-in course a degree or more off the runway is a radial that crosses the extended centreline
    # somewhere short of it, or passes beside it (the FAA cross-check: a 2° offset VOR final, 0.25 NM out).
    aligned = bool(end and final_true is not None and abs((final_true - end["true"] + 180) % 360 - 180) <= ALIGNED_DEG)
    # An RNAV final is a track from the final approach fix to the missed approach waypoint, so where that waypoint
    # is the threshold (the profile prints the last fix's distance straight to it, with nothing between), the
    # course leads to the threshold even offset from the runway. Measured on CIFP: the 62 offset RNAV finals that
    # end at the runway fix put their FAF within 0.27 NM of the course drawn back from the threshold (median
    # 0.02 NM), against 0.12 NM at most for the 6,330 aligned ones.
    leads = aligned
    rnav = (out.get("type") or "").startswith("RNAV")
    if not aligned and end and final_true is not None and rnav and on_final and prof.threshold_x is not None:
        # A missed approach point of its own short of the threshold is where the course leads instead (on the FAA
        # cross-check, two misread profiles whose MAP stood 1.0 and 0.5 NM out put the FAF 1.6 and 0.85 NM off).
        c = cols[col_names.index(on_final[-1])]
        leads = "MAP" not in fixes[on_final[-1]]["roles"] and c.to_threshold is not None and any(
            {round(a_x, 1), round(b_x, 1)} == {round(c.x, 1), round(prof.threshold_x, 1)} for a_x, b_x, _, _ in prof.spans)
    rf = any(w.text == "RF" for w in prof.words)
    if final_true is not None and not rf:
        for a, b in zip(on_final, on_final[1:]):
            # Aligned with the runway, the course to the threshold carries this figure, except close in.
            c = cols[col_names.index(b)]
            close = c.to_threshold if c.to_threshold is not None else fixes[b].get("dme")
            if not leads or close is None or close < 1.0:
                net.track(a, b, final_true, f"final approach course {rec['final_course']:03d}°")
                if course_twice:
                    net.track(a, b, final_true, f"final approach course {rec['final_course']:03d}°, as read in the {course_twice}")
    # Tracks printed along the profile's path: each belongs to the stretch between the two columns around it.
    named = [(c.x, n) for n, c in zip(col_names, cols) if n]
    for x, deg in prof.tracks:
        for (xa, a), (xb, b) in zip(named, named[1:]):
            if min(xa, xb) < x < max(xa, xb) and var is not None:
                net.track(a, b, (deg + var) % 360, f"profile track {deg:03d}°")
    # Profile distances between neighbouring fixes, and to the threshold.
    xs = {round(c.x, 1): n for n, c in zip(col_names, cols) if n}
    for a_x, b_x, nm, sure in prof.spans:
        a, b = xs.get(round(a_x, 1)), xs.get(round(b_x, 1))
        if a and b and sure:
            net.distance(a, b, nm, f"profile distance {nm}")
    thr = None
    if end:
        thr = frame.en(end["lat"], end["lon"])
        out["threshold"] = {"runway": rw, "lat": round(end["lat"], 6), "lon": round(end["lon"], 6),
                            "displaced_ft": end["displaced_ft"], "source": end["source"]}
        if end.get("second_reading"):
            out["threshold"]["second_reading"] = end["second_reading"]
        for k in ("osm", "osm_reading"):
            if end.get(k):
                out["threshold"][k] = end[k]
        out["threshold"]["final_aligned"] = aligned
        if leads and not aligned:
            out["threshold"]["final_to_threshold"] = "offset RNAV final ending at the threshold"
        faf_seen = False
        for name, c in zip(col_names, cols):
            if not name:
                continue
            faf_seen = faf_seen or "FAF" in fixes[name]["roles"]
            # Only the distance printed to the threshold itself: the others are sums of printed distances,
            # not figures of their own.
            last = prof.threshold_x is not None and any(
                {round(a_x, 1), round(b_x, 1)} == {round(c.x, 1), round(prof.threshold_x, 1)} for a_x, b_x, _, _ in prof.spans)
            if c.to_threshold is not None and last:
                net.known_distance(name, thr, c.to_threshold, f"profile distance to threshold {c.to_threshold}")
            # The final course pins a fix sideways, unless it is close to the threshold, where the bearing
            # says little and the solution could slide round it.
            near = c.to_threshold if c.to_threshold is not None else (fixes[name].get("dme") if fixes[name].get("dme") is not None else None)
            if leads and faf_seen and not rf and near is not None and near >= 1.0:
                net.bearing_to(name, thr, final_true, f"final course {rec['final_course']:03d}° to the threshold")
                if course_twice:
                    net.bearing_to(name, thr, final_true,
                                   f"final course {rec['final_course']:03d}° to the threshold, as read in the {course_twice}")
    # DME distances.
    for name, fx in fixes.items():
        if fx.get("dme") is not None and fx.get("dme_from"):
            st = survey.station(fx["dme_from"], lat0, lon0)
            if not st:
                out["problems"].append(f"{name}: DME station {fx['dme_from']} is not in the navaid list")
                continue
            alt = (fx.get("altitude") or {}).get("value") or fx.get("profile_altitude")
            h = max(0.0, (alt - (st["elev"] or 0)) / FT_PER_NM) if alt else 0.0
            net.dme(name, frame.en(st["lat"], st["lon"]), fx["dme"], h, f"{fx['dme']} DME {fx['dme_from']}")
    # A fix named with a navaid's ident is that navaid: it is where it is surveyed, and the plate's figures are
    # checked against it. (Left free, the FAA cross-check found a VOR label over the wrong column "placed" 9 NM
    # off, with its readings agreeing among themselves.)
    for name, fx in fixes.items():
        st = survey.station(name, lat0, lon0) if name in survey.navaids else None
        if st:
            fx["surveyed"] = f"OurAirports navaid {name} ({st['type']})"
            net.at(name, frame.en(st["own_lat"], st["own_lon"]), f"surveyed position of {name}")
    radial_tie(rec, out, net, survey, frame, fixes, on_final, final_true, lat0, lon0)
    for name, (elat, elon, other) in (elsewhere or {}).items():
        if name in fixes:
            net.at(name, frame.en(elat, elon), f"placed on {other}")
    # The drawing's aerodrome symbol, where the plan view has one.
    if plan.scale and end:
        brg = [e["true"] % 180 for e in survey.ends.get(icao, {}).values()]
        home = planview.pick_aerodrome(plan, brg)
        if home:
            net.anchor = ((home["x"] / plan.scale, -home["y"] / plan.scale), (0.0, 0.0))
    if net.names and net.obs:
        net.solve()
        rep = net.report()
    else:
        rep = {}
    # The threshold is the survey's (the aerodrome chart, or OurAirports), not the plate's. Where the plate's own
    # figures place it too (a distance to it and a DME distance to a fix, say), solve again with it free and see
    # how far apart the two are.
    if thr is not None and out.get("threshold"):
        t = out["threshold"]
        t["bearing_true"] = round(end["true"], 2)
        if final_true is not None:
            t["final_course_true"] = round(final_true, 2)
            t["bearing_miss_deg"] = round((final_true - end["true"] + 180) % 360 - 180, 2)
        uses = sum(1 for kind, data, _, _ in net.obs if kind in ("known", "bearing") and data[1] == tuple(thr))
        check = {"figures_to_it": uses}
        free = net.freed(thr, "THR") if uses and net.names else None
        # With the threshold free, something else must hold the figures to the ground (a DME station, a navaid,
        # a fix another plate places): distances and tracks alone only shape the procedure, and it can then sit
        # anywhere. Without such a tie the plate cannot say where the threshold is.
        tied = free is not None and any(kind in ("known", "at_e", "at_n", "bearing") for kind, *_ in free.obs)
        r = None
        if tied:
            try:
                free.solve()
                r = free.report().get("THR")
            except Exception as e:  # noqa: BLE001 - recorded, and the threshold left unchecked
                check["problem"] = repr(e)
        elif free is not None:
            check["problem"] = "no surveyed point but the threshold ties the figures down"
        if r:
            # The figures may place it in one direction only: a DME on the final places the threshold along
            # the final and says nothing about where it is across it. So the miss is checked along each
            # direction the figures do place (the covariance's axes), and the answer given along and across
            # the runway as well.
            de, dn = r["e"] - thr[0], r["n"] - thr[1]
            lams, vecs = np.linalg.eigh(np.array(r["cov_en"]))  # Stable where one axis is free and one placed.
            axes = [(math.sqrt(float(lam)), (float(vecs[0, i]), float(vecs[1, i])))
                    for i, lam in enumerate(lams) if lam > 1e-6]  # A zero or negative variance is no placing.
            u = (math.sin(math.radians(end["true"])), math.cos(math.radians(end["true"])))
            check["along_runway_nm"] = round(de * u[0] + dn * u[1], 3)
            check["across_runway_nm"] = round(de * u[1] - dn * u[0], 3)
            placed = []
            for sig, w in axes:
                if sig <= network.ACCEPT_SIGMA_NM:
                    brg = math.degrees(math.atan2(w[0], w[1])) % 180
                    placed.append({"bearing_true": round(brg, 1), "sigma_nm": round(sig, 3),
                                   "miss_nm": round(abs(de * w[0] + dn * w[1]), 3)})
            check["placed"] = placed
            check["sources"] = sorted({f["source"] for f in r["figures"]})
        placed = check.get("placed") or []
        if not uses:
            check["status"] = "not used: no printed figure is measured from it"
        elif not placed:
            check["status"] = "not placed by the plate's figures"
        elif any(p_["miss_nm"] > network.THRESHOLD_TOLERANCE_NM for p_ in placed):
            check["status"] = "disagrees"
        else:
            check["status"] = "agrees" if len(placed) == 2 else "agrees along one line"
        t["check"] = check
        if check["status"] == "disagrees":
            worst = max(check["placed"], key=lambda p_: p_["miss_nm"])
            out["withheld"].append({"what": "the runway threshold",
                                    "why": f"the {end.get('source') or 'survey'} puts it {worst['miss_nm']:.2f} NM from where the plate's figures do"})
    for name, fx in fixes.items():
        r = rep.get(name)
        if not r:
            fx.update({"accepted": False, "withheld": "no printed figure places it"})
            continue
        lat, lon = frame.latlon(r["e"], r["n"])
        fx.update({"lat": round(lat, 6), "lon": round(lon, 6), "sigma_nm": r["sigma_nm"], "figures": r["figures"],
                   "drawn_miss_nm": r["drawn_miss_nm"], "second_reading": r["second_reading"],
                   "accepted": r["accepted"], "withheld": r["withheld"]})
        if not r["accepted"]:
            fx.pop("lat")
            fx.pop("lon")
    out["fixes"] = fixes
    out["plan_legs"] = legs
    # --- The procedure.
    final = []
    for name, c in zip(col_names, cols):
        if not name:
            out["withheld"].append({"what": "a profile fix", "why": "its label was not read"})
            continue
        fx = fixes[name]
        final.append({"fix": name, "roles": fx["roles"], "to_threshold": fx.get("to_threshold"),
                      "altitude": fx.get("altitude"), "glidepath_altitude": fx.get("profile_altitude")})
    out["final"] = final
    gp = prof.gp_angle or rec.get("glidepath_angle")
    out["glidepath"] = {"angle": gp, "tch": prof.tch or rec.get("tch"),
                        "source": "profile" if prof.gp_angle else "plate text" if gp else None}
    out["elevations"] = {"airport": prof.elev or rec.get("airport_elevation"), "tdze": prof.tdze or rec.get("tdze")}
    # The angle against the final approach fix's altitude: down the angle from the threshold crossing height
    # (50 ft where it is not printed), the path should cross the fix at its altitude. On CAP 4, 214 of 243
    # finals agree within 50 ft. Where they are more than PATH_TOLERANCE_FT apart, a figure is misread or the
    # path is not flown from the fix: the angle is withheld and the final flown to its MDA.
    tdze = out["elevations"]["tdze"]
    for f in final:
        alt = f.get("glidepath_altitude") or (f.get("altitude") or {}).get("value")
        if gp and tdze is not None and "FAF" in f["roles"] and alt and f.get("to_threshold"):
            on_path = tdze + (out["glidepath"]["tch"] or 50) + f["to_threshold"] * FT_PER_NM * math.tan(math.radians(gp))
            off = round(alt - on_path)
            out["glidepath"]["faf_check"] = {"fix": f["fix"], "altitude": alt, "on_path": round(on_path), "off_ft": off}
            if abs(off) > PATH_TOLERANCE_FT:
                out["glidepath"].update({"angle": None, "unused_angle": gp})
                out["withheld"].append({"what": "the descent angle",
                                        "why": f"{gp:.1f}° from the threshold crosses {f['fix']} {abs(off)} ft "
                                               f"{'below' if off > 0 else 'above'} its {alt} ft: flown to the MDA"})
            break
    # Transitions: chains of plan legs into the first fix of the final.
    first = final[0]["fix"] if final else None
    out["transitions"] = transitions(legs, first, fixes) if first else {}
    steps, notes, unread = missed_steps(rec.get("missed_approach"), set(fixes), set(survey.navaids))
    out["missed"] = {"text": rec.get("missed_approach"), "steps": steps, "notes": notes, "unread": unread}
    if unread:
        out["withheld"].append({"what": "missed approach steps", "why": f"not understood: \"{unread}\""})
    for s in steps:
        if s.get("fix") and s["fix"] not in fixes and s.get("navaid") is None and s["fix"] not in survey.navaids:
            out["withheld"].append({"what": f"missed approach fix {s['fix']}", "why": "not on the plan view"})
    for key in ("minimums", "frequencies", "notes", "safe_altitude_100nm", "msa", "final_course", "nav_frequency",
                "nav_ident", "landing_distance", "minimum_altitude_fix", "equipment", "waas_channel", "approach_id",
                "categories", "kind"):
        if rec.get(key) is not None:
            out[key] = rec[key]
    for name, fx in fixes.items():
        if not fx.get("accepted") and (any(f["fix"] == name for f in final) or any(name in t for t in out["transitions"].values())):
            out["withheld"].append({"what": f"fix {name}", "why": fx.get("withheld")})
    for f in final:
        if f.get("altitude") and not f["altitude"].get("sure", True):
            out["withheld"].append({"what": f"the altitude at {f['fix']}", "why": "its figure was not read with certainty"})
    out["flyable"] = flyable(out)
    start = flown_from(out)
    out["flown_from"] = out["final"][start]["fix"] if start is not None else None
    out["seconds"] = round(time.time() - t0, 1)
    return out


def transitions(legs, first, fixes):
    """Each initial approach fix's way to the first fix of the final, as the plan view draws it."""
    into = {}
    for lg in legs:
        if not lg["dashed"]:
            into.setdefault(lg["to"], []).append(lg)
    out = {}
    starts = [n for n, f in fixes.items() if "IAF" in f["roles"]]
    for s in starts:
        path, at, seen = [], s, {s}
        while at != first:
            nxt = [lg for lg in legs if lg["from"] == at and not lg["dashed"] and lg["to"] not in seen]
            if len(nxt) != 1:
                break
            path.append(nxt[0])
            at = nxt[0]["to"]
            seen.add(at)
        if at == first and path:
            out[s] = [l["from"] for l in path] + [first]
    return out


def flown_from(rec):
    """Where the final is flown from: the index into rec["final"] of its first fix when every fix of it is
    placed; when only fixes before the final approach fix are not, of the fix after the last of those (an early
    fix the figures cannot place does not withhold the final segment, which the profile alone defines, nor a
    placed fix between it and the final approach fix). None when the final cannot be flown: a fix from the
    final approach fix inbound is not placed, an altitude flown was not read with certainty, or the threshold
    disagrees with the plate."""
    fx = rec.get("fixes", {})
    final = rec.get("final") or []
    if not final or ((rec.get("threshold") or {}).get("check") or {}).get("status") == "disagrees":
        return None
    placed = [bool(fx.get(f["fix"], {}).get("accepted")) for f in final]
    faf = next((i for i, f in enumerate(final) if "FAF" in (f.get("roles") or [])), None)
    if all(placed):
        start = 0
    elif faf is not None and all(placed[faf:]):
        start = max(i for i in range(faf) if not placed[i]) + 1
    else:
        start = None
    if start is None or not all((f.get("altitude") or {}).get("sure", True) for f in final[start:]):
        return None
    return start


def flyable(rec):
    """The final can be flown when every fix of it from the final approach fix down to the missed approach point
    is placed, and every altitude printed there was read with certainty."""
    return flown_from(rec) is not None


def share_cat1(procs):
    """A CAT II/III plate's fixes are its CAT I ILS's: where the CAT II/III profile prints the same fixes at the
    same distances to the same runway's threshold, it takes the CAT I plate's placed fixes, their roles and its
    threshold, each fix saying where it came from. The plate's own altitudes, missed approach and minimums stay."""
    def runway_of(p):
        return (p["airport"], p.get("runway"))
    cat1 = {}
    for p in procs:
        name = p.get("name") or ""
        if name.startswith("ILS") and "CAT" not in name and p.get("final"):
            cat1.setdefault(runway_of(p), []).append(p)
    for p in procs:
        if not re.search(r"\bCAT II", p.get("name") or "") or not p.get("final") or not p.get("runway"):
            continue
        mine = [(f["fix"], f.get("to_threshold")) for f in p["final"]]
        for c in cat1.get(runway_of(p), []):
            theirs = {f["fix"]: f for f in c["final"]}
            order = [f["fix"] for f in c["final"]]
            names = [n for n, _ in mine]
            same = (len(mine) >= 2 and all(n in theirs for n in names)
                    and [order.index(n) for n in names] == sorted(order.index(n) for n in names)
                    and all(d is not None and theirs[n].get("to_threshold") is not None
                            and abs(d - theirs[n]["to_threshold"]) <= 0.05 for n, d in mine)
                    and p.get("final_course") == c.get("final_course"))
            if not same:
                continue
            for f in p["final"]:
                f["roles"] = list(theirs[f["fix"]].get("roles") or [])
            for n, fx in (c.get("fixes") or {}).items():
                if fx.get("accepted") and (n in names or n in (p.get("fixes") or {})):
                    shared = json.loads(json.dumps(fx))
                    shared["shared_from"] = (f"{c['name']}: its profile prints {', '.join(names)} at the same "
                                             f"distances to the threshold")
                    p.setdefault("fixes", {})[n] = shared
            p["threshold"] = json.loads(json.dumps(c.get("threshold")))
            p["withheld"] = [w for w in p.get("withheld") or []
                             if not (w["what"].startswith("fix ") and p["fixes"].get(w["what"][4:], {}).get("accepted"))]
            p["shared_from"] = c["name"]
            p["flyable"] = flyable(p)
            start = flown_from(p)
            p["flown_from"] = p["final"][start]["fix"] if start is not None else None
            break


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--edition")
    ap.add_argument("--only", help="ICAO idents, comma separated")
    ap.add_argument("--out")
    args = ap.parse_args(argv)
    import fitz
    base = assets / "plates" / "approaches" / "nav-canada"
    edition = args.edition or sorted(p.name for p in base.iterdir() if p.is_dir())[-1]
    records = json.load(open(base / edition / "approaches.json", encoding="utf-8"))["approaches"]
    only = set(args.only.split(",")) if args.only else None
    out_dir = Path(args.out) if args.out else assets / "plates" / "procedures" / "nav-canada" / edition
    survey = Survey()
    docs = {}
    index = []
    by_airport = {}
    for rec in records:
        if only and rec["icao"] not in only:
            continue
        if rec.get("kind") == "visual" or not rec.get("pages"):
            continue
        by_airport.setdefault(rec["icao"], []).append(rec)

    def run(rec, elsewhere=None):
        f = rec["files"][0]
        if f not in docs:
            docs[f] = fitz.open(assets / "plates" / "nav-canada" / edition / f)
        page = docs[f][rec["pages"][0] - 1]
        try:
            return build(rec, page, survey, edition, elsewhere)
        except Exception as e:  # A page the readers cannot take is recorded, not fatal.
            return {"schema": SCHEMA, "airport": rec["icao"], "name": rec["name"], "flyable": False,
                    "withheld": [{"what": "the whole procedure", "why": f"the reader failed: {e!r}"}]}

    done = []
    for icao, recs in sorted(by_airport.items()):
        first = [run(r) for r in recs]
        # A fix placed on one plate is a reading of its own for every other plate of the airport that shows it.
        placed = {}
        for proc in first:
            for name, fx in (proc.get("fixes") or {}).items():
                if fx.get("accepted") and fx.get("lat") is not None and fx.get("second_reading") == "spare figures":
                    placed.setdefault(name, (fx["lat"], fx["lon"], proc["name"]))
        for rec, proc in zip(recs, first):
            want = {n: v for n, v in placed.items() if n in (proc.get("fixes") or {}) and v[2] != proc["name"]
                    and not proc["fixes"][n].get("accepted")}
            done.append((rec, run(rec, want) if want else proc))
    share_cat1([proc for _, proc in done])
    for rec, proc in done:
        ident = re.sub(r"[^A-Za-z0-9]+", "-", rec.get("chart_id") or rec["name"]).strip("-")
        path = out_dir / rec["icao"] / f"{ident}.json"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(proc, indent=1, ensure_ascii=False), encoding="utf-8")
        index.append({"icao": rec["icao"], "name": rec["name"], "file": str(path.relative_to(out_dir)).replace("\\", "/"),
                      "flyable": proc.get("flyable"), "withheld": [w["what"] for w in proc.get("withheld", [])]})
        print(f"{rec['icao']} {rec['name']:32} {'flyable' if proc.get('flyable') else 'withheld':8} "
              f"{'; '.join(w['what'] + ': ' + str(w['why']) for w in proc.get('withheld', []))[:150]}", flush=True)
    (out_dir / "procedures.json").write_text(json.dumps({"schema": SCHEMA, "edition": edition, "procedures": index},
                                                        indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()
