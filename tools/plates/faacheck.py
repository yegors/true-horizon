"""How far the plate reader can be trusted: its method run on FAA plates and scored against CIFP.

NAV CANADA publishes no coded procedures, so the Canadian legs the panel flies are read off the CAP plates
(procedure.py): fixes placed from the printed distances, tracks and DME figures around a surveyed runway
threshold, and kept only when two independent readings agree (network.py). Whether that rule is safe cannot
be shown on Canadian plates alone: there is nothing to compare with. FAA plates print the same kinds of
figures, and the FAA codes every approach in CIFP. So this script reads each FAA plate's profile the same
way, places its fixes with the same solver and the same acceptance rule, and measures the result against
CIFP's coded fixes, altitudes and distances.

What is read off each FAA plate (its text is text, so no glyph matching is needed):
  the profile's fix columns: the thin verticals that reach the distance row at the profile's foot;
  each column's name, DME label ("PAE 4.4") and altitude, and the altitude's under- and overline;
  the distances printed between columns ("6.8 NM");
  the glidepath angle ("GS 3.00°", "GP 3.00°", "VGSI 3.00°" is not the path) and TCH.
What comes from elsewhere, as for a Canadian plate: the runway threshold (CIFP's runway record, a surveyed
point, standing in for OurAirports), the DME stations' positions (CIFP's navaid records) and the magnetic
variation (CIFP's airport record). The final approach course is the plate's (approaches.py).
Two lessons from the first full run, both now rules here and in procedure.py:
  a column named with a navaid's ident is that navaid, at its surveyed position, and the printed figures are
  checked against it (left free, a VOR whose label sat over the wrong column was "placed" 9 NM off);
  a DME distance counts only from where the DME is: an ILS DME whose own position CIFP does not give is not
  measured from the localizer antenna (that moved a whole final 0.46 NM, with every reading agreeing).

From the project root:
    python -I tools/plates/faacheck.py [--cycle 2612] [--airports KPAE,KBFI] [--workers 8] [--limit N]

Output: .build/assets/plates/faacheck-<cycle>.json, every comparison made, and a summary printed and
written to its "summary". docs/systems/guidance/plate-reader.md quotes the summary.

The PDFs are opened with PyMuPDF for text and vector drawings only; nothing in a PDF is run.
"""
import argparse
import json
import math
import multiprocessing as mp
import re
import statistics
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.dont_write_bytecode = True
import network  # noqa: E402
from procedure import ALIGNED_DEG, Frame, bearing, distance_nm  # noqa: E402

root = Path(__file__).resolve().parents[2]
plates = root / ".build" / "assets" / "plates"

STOP = {"NM", "TCH", "GS", "GP", "VGSI", "ILS", "LOC", "LNAV", "VNAV", "LPV", "LP", "MDA", "DA", "NA", "INT", "IAF",
        "IF", "FAF", "MAP", "VDP", "RWY", "HDG", "ELEV", "TDZE", "APT", "DME", "NOT", "AND", "LDA", "SDF", "VOR",
        "NDB", "ADF", "RNAV", "GPS", "WAAS", "CH", "CHAN", "TO", "AT", "OR", "MIN", "MAX", "NOPT", "FROM", "THE",
        "MSA", "RNP", "RW", "LOM", "LMM", "MM", "OM", "IM", "TDZ", "IAS", "KT", "KTS", "ALS", "MALSR", "REIL",
        "HIRL", "MIRL", "CAT", "TWR", "RADAR", "ATC", "ASR", "PAR", "VASI", "PAPI", "HOLD", "CROSS", "CLIMB",
        "PT", "BC", "FAC", "MAHP", "SM", "NOTE", "SEE", "VGSI", "ONE", "TWO", "FT", "DEG", "TAA", "MOCA"}
NAME = re.compile(r"^[A-Z]{2,5}$")
DME_FIG = re.compile(r"^\d{1,2}\.\d$")
NM_FIG = re.compile(r"^(\d{1,2}(?:\.\d{1,2})?)(NM)?$")
ALT = re.compile(r"^\d{3,5}$")
RUNWAY = re.compile(r"^RW\d{2}[LRC]?$")


class W:
    __slots__ = ("x0", "y0", "x1", "y1", "t", "line")

    def __init__(self, w):
        self.x0, self.y0, self.x1, self.y1 = w[0], w[1], w[2], w[3]
        self.t = w[4].replace("�", "°").strip()
        self.line = (w[5], w[6])

    @property
    def cx(self):
        return (self.x0 + self.x1) / 2

    @property
    def cy(self):
        return (self.y0 + self.y1) / 2


# ---- The profile ------------------------------------------------------------------------------------------------
def read_profile(page):
    """The profile's columns, spans and figures, from the page's text and strokes. None without a profile."""
    words = [W(w) for w in page.get_text("words")]
    cat = [w for w in words if w.t == "CATEGORY"]
    if not cat:
        return None
    bottom = min(w.y0 for w in cat)
    width = page.rect.width
    hs, vs, bars = [], [], []
    for d in page.get_drawings():
        if d.get("type") == "f" and d.get("fill") and max(d["fill"]) < 0.1 and d.get("items"):
            r = d["rect"]
            ops = "".join(it[0] for it in d["items"])
            if ops in ("lll", "llll", "re") and 1.5 <= r.height <= 4.5 and r.width >= 10:
                bars.append((r.x0, r.x1, (r.y0 + r.y1) / 2))
        if d.get("type") != "s" or not d.get("items"):
            continue
        thin = (d.get("width") or 0) < 0.6
        for it in d["items"]:
            if it[0] != "l":
                continue
            a, b = it[1], it[2]
            if abs(a.y - b.y) < 0.3 and abs(a.x - b.x) > 1:
                hs.append((min(a.x, b.x), max(a.x, b.x), (a.y + b.y) / 2, thin))
            elif abs(a.x - b.x) < 0.3 and abs(a.y - b.y) > 1 and thin:
                vs.append(((a.x + b.x) / 2, min(a.y, b.y), max(a.y, b.y)))
    rules = [h for h in hs if h[1] - h[0] > 0.55 * width and 200 < h[2] < bottom - 20]
    if not rules:
        return None
    top = max(h[2] for h in rules)
    # The airport sketch's divider, when the sketch sits beside the profile.
    right = width
    for x, y0, y1 in vs:
        if x > 0.5 * width and y0 <= top + 3 and y1 >= bottom - 3:
            right = min(right, x)
    left = min(h[0] for h in rules)
    for x, y0, y1 in vs:
        if x < 0.5 * width and y0 <= top + 3 and y1 >= bottom - 3:
            left = max(left, x)
    box = (left + 2, top, right - 2, bottom)
    inside = [w for w in words if box[0] <= w.cx <= box[2] and box[1] < w.cy < box[3]]
    nm_words = [w for w in inside if w.t in ("NM",) or w.t.endswith("NM") and NM_FIG.match(w.t)]
    if not nm_words:
        return {"box": box, "columns": [], "spans": [], "gp": None, "tch": None, "problem": "no distance row"}
    row = statistics.median(w.cy for w in nm_words)
    # Columns: thin verticals reaching the distance row. A column's line is broken where labels cross it, so
    # pieces at one x join across gaps of a label's height; the run that reaches the row is the column.
    by_x = {}
    for x, y0, y1 in vs:
        if not (box[0] + 1 < x < box[2] - 1) or y0 < top - 1 or y0 > bottom - 1:
            continue
        by_x.setdefault(round(x * 2) / 2, []).append((y0, min(y1, bottom)))
    merged = []
    for x in sorted(by_x):
        runs = []
        for y0, y1 in sorted(by_x[x]):
            if runs and y0 - runs[-1][1] < 14:
                runs[-1][1] = max(runs[-1][1], y1)
            else:
                runs.append([y0, y1])
        for lo, hi in runs:
            if hi >= row - 3 and lo <= row - 8:
                if merged and x - merged[-1][0] < 1.0:
                    p = merged[-1]
                    merged[-1] = (p[0], min(p[1], lo), max(p[2], hi))
                else:
                    merged.append((x, lo, hi))
    columns = [{"x": x, "top": lo, "name": None, "dme": None, "altitude": None} for x, lo, hi in merged]
    # DME labels: an ident with a distance beside it, on one line.
    by_line = {}
    for w in inside:
        by_line.setdefault(w.line, []).append(w)
    dme_words = set()
    dmes = []
    # The figure may sit in a box of its own beside the ident, so on a line of its own.
    idents = [w for w in inside if NAME.match(w.t) and w.t not in STOP]
    figs = [w for w in inside if DME_FIG.match(w.t)]
    for a in idents:
        near = [b for b in figs if 0 <= b.x0 - a.x1 < 8 and abs(b.cy - a.cy) < 2.5 and id(b) not in dme_words]
        if near:
            b = min(near, key=lambda b: b.x0 - a.x1)
            dmes.append((a, b))
            dme_words.update((id(a), id(b)))
    names = [w for w in inside if NAME.match(w.t) and w.t not in STOP and id(w) not in dme_words and w.cy < row - 4]
    for c in columns:
        best = None
        for w in names:
            dy = c["top"] - w.cy
            dx = abs(w.cx - c["x"])
            if -3 < dy < 40 and dx < 28:
                score = dx + 0.25 * dy
                if best is None or score < best[0]:
                    best = (score, w)
        if best:
            c["name"] = best[1].t
            c["name_y"] = best[1].cy
        rws = [w for w in inside if RUNWAY.match(w.t) and -3 < c["top"] - w.cy < 40 and abs(w.cx - c["x"]) < 28]
        if rws and (not best or abs(min(rws, key=lambda w: abs(w.cx - c["x"])).cx - c["x"]) < abs(best[1].cx - c["x"])):
            c["name"] = None
            c["runway"] = min(rws, key=lambda w: abs(w.cx - c["x"])).t[2:]
        bd = None
        for a, b in dmes:
            cx = (a.x0 + b.x1) / 2
            dy = c["top"] - a.cy
            dx = abs(cx - c["x"])
            if -3 < dy < 40 and dx < 28:
                score = dx + 0.25 * dy
                if bd is None or score < bd[0]:
                    bd = (score, a, b)
        if bd:
            c["dme"] = {"from": bd[1].t, "nm": float(bd[2].t)}
    # Two columns may not share one name: the nearer keeps it.
    seen = {}
    for c in columns:
        if c["name"]:
            seen.setdefault(c["name"], []).append(c)
    for n, cs in seen.items():
        if len(cs) > 1:
            keep = min(cs, key=lambda c: abs(c["x"] - next(w.cx for w in names if w.t == n)))
            for c in cs:
                if c is not keep:
                    c["name"] = None
    # Distances between columns.
    spans = []
    xs = [c["x"] for c in columns]
    for ws in by_line.values():
        ws.sort(key=lambda w: w.x0)
        for i, w in enumerate(ws):
            m = NM_FIG.match(w.t)
            if not m or abs(w.cy - row) > 4:
                continue
            if m.group(2):
                cx = w.cx
            elif i + 1 < len(ws) and ws[i + 1].t == "NM" and ws[i + 1].x0 - w.x1 < 5:
                cx = (w.x0 + ws[i + 1].x1) / 2
            else:
                continue
            lx = [x for x in xs if x < cx]
            rx = [x for x in xs if x > cx]
            if lx and rx:
                spans.append({"a": max(lx), "b": min(rx), "nm": float(m.group(1))})
    # The runway: a black bar on the distance row. Its end toward the fixes is the threshold.
    threshold_x = None
    near_row = [b for b in bars if abs(b[2] - row) < 20 and box[0] <= b[0] and b[1] <= box[2]]
    named_x = [c["x"] for c in columns if c["name"]]
    if len(near_row) == 1 and named_x:
        b = near_row[0]
        mid = sum(named_x) / len(named_x)
        end = b[0] if abs(b[0] - mid) < abs(b[1] - mid) else b[1]
        at = [c for c in columns if abs(c["x"] - end) < 3]
        if at:
            threshold_x = at[0]["x"]
    # Altitudes. The chart prints a fix's altitude under its name, or a segment's minimum altitude between two
    # fixes, on the side the aircraft comes from: that figure belongs to the fix the segment ends at, as a CAP
    # segment block does. Without the threshold the direction is unknown, and the nearest figure is taken.
    alts = [w for w in inside if ALT.match(w.t) and id(w) not in dme_words and 300 <= int(w.t) <= 18000
            and w.cy < row - 5]
    toward = None
    if threshold_x is not None and named_x:
        toward = 1 if threshold_x > sum(named_x) / len(named_x) else -1
    xs_sorted = sorted(c["x"] for c in columns)
    for c in columns:
        cand = [w for w in alts if c.get("name_y", c["top"] - 30) < w.cy]
        at = [w for w in cand if abs(w.cx - c["x"]) < 9]
        pick = None
        if at:
            pick = min(at, key=lambda w: abs(w.cx - c["x"]))
        elif toward is not None:
            behind = [x for x in xs_sorted if (x - c["x"]) * toward < 0]
            far = (max(behind) if toward > 0 else min(behind)) if behind else c["x"] - toward * 60
            seg = [w for w in cand if min(far, c["x"]) < w.cx < max(far, c["x"])]
            if seg:
                pick = min(seg, key=lambda w: abs(w.cx - c["x"]))
        else:
            near = [w for w in cand if abs(w.cx - c["x"]) < 22
                    and not any(abs(w.cx - o["x"]) < abs(w.cx - c["x"]) for o in columns if o is not c)]
            if near:
                pick = min(near, key=lambda w: abs(w.cx - c["x"]))
        if pick:
            w = pick
            under = any(h[3] and h[0] < w.cx < h[1] and 0 < h[2] - w.y1 < 2.5 for h in hs)
            over = any(h[3] and h[0] < w.cx < h[1] and 0 < w.y0 - h[2] < 2.5 for h in hs)
            c["altitude"] = {"ft": int(w.t), "limit": "at" if under and over else "at_or_above" if under
                             else "at_or_below" if over else "none"}
    text = " ".join(w.t for w in sorted(inside, key=lambda w: (w.line, w.x0)))
    gp = re.search(r"\b(?:GS|GP)\s+(\d\.\d{1,2})°", text)
    # The path's TCH is printed under its angle; a VGSI note ("VGSI Angle 3.00/TCH 70") gives the lights'.
    tch = None
    angle_w = [w for w in inside if w.t in ("GS", "GP")]
    marks = [w for w in inside if w.t == "TCH"]
    if marks:
        figs = {}
        for m_ in marks:
            after = [w for w in inside if re.fullmatch(r"\d{2,3}", w.t) and 0 <= w.x0 - m_.x1 < 6 and abs(w.cy - m_.cy) < 2]
            if after:
                figs[id(m_)] = int(after[0].t)
        usable = [m_ for m_ in marks if id(m_) in figs]
        if usable:
            ref = angle_w[0] if angle_w else None
            best = min(usable, key=lambda m_: abs(m_.cx - ref.cx) + abs(m_.cy - ref.cy) if ref else m_.cy)
            if ref is not None or len(usable) == 1:
                tch = figs[id(best)]
    return {"box": box, "row": row, "columns": columns, "spans": spans, "threshold_x": threshold_x,
            "gp": float(gp.group(1)) if gp else None, "tch": tch,
            "tracks": [int(m.group(1)) for w in inside for m in [re.fullmatch(r"(\d{3})°", w.t)] if m]}


# ---- One approach ---------------------------------------------------------------------------------------------
def fixes_of(apch):
    """CIFP's fixes of the approach: the final's and the transitions', with their altitudes."""
    out = {}
    for legs in [apch.get("final") or []] + list((apch.get("transitions") or {}).values()):
        for lg in legs:
            if lg.get("fix") and lg.get("lat") is not None:
                f = out.setdefault(lg["fix"], {"lat": lg["lat"], "lon": lg["lon"], "alts": set(), "final": False, "faf": False})
                for k in ("alt1", "alt2"):
                    if lg.get(k):
                        f["alts"].add(lg[k])
    for lg in apch.get("final") or []:
        if lg.get("fix") in out:
            out[lg["fix"]]["final"] = True
            out[lg["fix"]]["faf"] |= "FAF" in (lg.get("roles") or [])
    return out


def check(job):
    """Reads one plate and scores it against its CIFP approach. Returns a dict of comparisons."""
    import fitz
    ident, apch, airport, rec, path = job
    res = {"airport": ident, "approach": apch["ident"], "plate": path, "distances": [], "altitudes": [],
           "names": [], "positions": [], "gp": None, "tch": None}
    try:
        page = fitz.open(plates / "faa" / CYCLE / path)[0]
        prof = read_profile(page)
    except Exception as e:  # A plate the reader cannot take is counted, not fatal.
        res["problem"] = f"reader failed: {e!r}"
        return res
    if not prof:
        res["problem"] = "no profile found"
        return res
    if prof.get("problem"):
        res["problem"] = prof["problem"]
    coded = fixes_of(apch)
    rw = airport["runways"].get((apch.get("runway") or "").lstrip("RW")) if apch.get("runway") else None
    cols = prof["columns"]
    # The threshold's column: where the runway bar starts, or the one labelled with the approach's runway.
    thr_x = None
    if rw and cols:
        marked = [c for c in cols if c.get("runway") == apch.get("runway")]
        if prof.get("threshold_x") is not None:
            thr_x = prof["threshold_x"]
        elif len(marked) == 1:
            thr_x = marked[0]["x"]
    for c in cols:
        if c["x"] == thr_x:
            c["name"] = None  # A DME ident printed over the threshold is not a fix.
    named = [c for c in cols if c["name"]]
    for c in named:
        res["names"].append({"name": c["name"], "coded": c["name"] in coded})
    res["threshold_found"] = thr_x is not None
    # Distances against CIFP's: between two named fixes, or a fix and the threshold.
    by_x = {c["x"]: c for c in cols}
    # Two distances printed for one pair of columns: one of them belongs elsewhere, and which is not known.
    pairs = {}
    for s in prof["spans"]:
        pairs.setdefault(frozenset((s["a"], s["b"])), set()).add(s["nm"])
    prof["spans"] = [s for s in prof["spans"] if len(pairs[frozenset((s["a"], s["b"]))]) == 1]
    for s in prof["spans"]:
        a, b = by_x[s["a"]], by_x[s["b"]]
        ends = []
        for c in (a, b):
            if c["name"] in coded:
                ends.append((c["name"], coded[c["name"]]["lat"], coded[c["name"]]["lon"]))
            elif c["x"] == thr_x and rw:
                ends.append(("threshold", rw["lat"], rw["lon"]))
            else:
                ends.append(None)
        if None in ends:
            continue
        true_nm = distance_nm(ends[0][1], ends[0][2], ends[1][1], ends[1][2])
        res["distances"].append({"from": ends[0][0], "to": ends[1][0], "printed": s["nm"], "coded": round(true_nm, 3),
                                 "miss": round(s["nm"] - true_nm, 3)})
    for c in named:
        if c["altitude"] and c["name"] in coded and coded[c["name"]]["alts"]:
            alts = coded[c["name"]]["alts"]
            res["altitudes"].append({"fix": c["name"], "printed": c["altitude"]["ft"], "limit": c["altitude"]["limit"],
                                     "coded": sorted(alts), "agree": c["altitude"]["ft"] in alts})
    vpa = next((abs(lg["vpa"]) for lg in apch.get("final") or [] if lg.get("vpa")), None)
    if prof["gp"] is not None:
        res["gp"] = {"printed": prof["gp"], "coded": vpa}
    if prof["tch"] is not None and rw:
        # An RNAV path's crossing height is coded as the altitude at the runway fix; an ILS's on the runway.
        last = (apch.get("final") or [{}])[-1]
        coded_tch = rw.get("tch")
        if (last.get("fix") or "").startswith("RW") and last.get("alt_desc") == "@" and last.get("alt1")                 and rw.get("elev") is not None and apch.get("type") not in ("ILS", "GLS"):
            coded_tch = last["alt1"] - rw["elev"]
        res["tch"] = {"printed": prof["tch"], "coded": coded_tch}
    # Positions, the CAP way: threshold, final course, printed distances, DME, and the same acceptance rule.
    course = rec.get("final_course") if rec else None
    var = airport.get("var")
    if not (rw and named and course is not None and var is not None):
        return res
    frame = Frame(rw["lat"], rw["lon"])
    thr = (0.0, 0.0)
    final_true = (course + var) % 360
    rw_true = (rw["bearing_mag"] + var) % 360 if rw.get("bearing_mag") is not None else None
    aligned = rw_true is not None and abs((final_true - rw_true + 180) % 360 - 180) <= ALIGNED_DEG
    net = network.Network()
    order = sorted(cols, key=lambda c: c["x"])
    if thr_x is not None and thr_x == order[0]["x"]:
        order = order[::-1]  # Flying order: toward the threshold.
    to_thr = {}
    for s in prof["spans"]:
        a, b = by_x[s["a"]], by_x[s["b"]]
        for c, o in ((a, b), (b, a)):
            if c["name"] and o["x"] == thr_x:
                to_thr[c["name"]] = s["nm"]
    # How far out each column is, summed along the printed distances from the threshold: only to start the
    # solver and to tell a fix close in, where the final course says little. Never a figure of its own.
    out_nm = {thr_x: 0.0} if thr_x is not None else {}
    for _ in range(len(cols)):
        for s in prof["spans"]:
            for p, q in ((s["a"], s["b"]), (s["b"], s["a"])):
                if p in out_nm and q not in out_nm:
                    out_nm[q] = out_nm[p] + s["nm"]
    surveyed = set()
    for c in named:  # Each fix starts along the final, at its distance out, as procedure.py starts profile fixes.
        d = out_nm.get(c["x"]) or (c["dme"] or {}).get("nm") or 5.0
        net.point(c["name"], start=(-d * math.sin(math.radians(final_true)), -d * math.cos(math.radians(final_true))))
        st = airport["navaids"].get(c["name"])
        if st and st.get("lat") is not None and c["name"] not in surveyed:
            surveyed.add(c["name"])  # A navaid is where it is surveyed; the plate's figures are checked against it.
            net.at(c["name"], frame.en(st["lat"], st["lon"]), f"surveyed position of {c['name']}")
    for s in prof["spans"]:
        a, b = by_x[s["a"]], by_x[s["b"]]
        if a["name"] and b["name"]:
            net.distance(a["name"], b["name"], s["nm"], f"profile distance {s['nm']}")
        for c, o in ((a, b), (b, a)):
            if c["name"] and o["x"] == thr_x:
                net.known_distance(c["name"], thr, s["nm"], f"profile distance to threshold {s['nm']}")
    # As on a CAP plate: the course counts twice only when the profile prints it too.
    twice = any(abs((t - course + 180) % 360 - 180) <= 1 for t in prof.get("tracks", []))
    # As on a CAP plate: an offset RNAV final leads to the threshold when the last fix's distance is printed
    # straight to it (the missed approach waypoint is the threshold).
    leads = {c["name"] for c in named} if aligned else set()
    if not aligned and apch.get("route_type") in ("R", "H") and thr_x is not None:
        last = min(named, key=lambda c: abs(c["x"] - thr_x))
        if last["name"] in to_thr:
            leads = {last["name"]}
    for c in named:
        near = out_nm.get(c["x"])
        if c["name"] in leads and near is not None and near >= 1.0:
            net.bearing_to(c["name"], thr, final_true, f"final course {course:03d}° to the threshold")
            if twice:
                net.bearing_to(c["name"], thr, final_true, f"final course {course:03d}° to the threshold, as read in the profile")
        if c["dme"]:
            st = airport["navaids"].get(c["dme"]["from"]) or airport["navaids"].get("I" + c["dme"]["from"].lstrip("I-"))
            # Where the DME is: its own position, or the station's when the DME is the station (a VOR/DME). A
            # localizer's record is the antenna at the far end; its DME stands elsewhere, so without the DME's
            # own position the figure is not used.
            if st and st.get("lat") is not None and (st.get("dme_lat") is not None or "ILS" not in (st.get("type") or "")):
                lat = st["dme_lat"] if st.get("dme_lat") is not None else st["lat"]
                lon = st["dme_lon"] if st.get("dme_lon") is not None else st["lon"]
                alt = (c["altitude"] or {}).get("ft")
                h = max(0.0, (alt - (st.get("elev") or 0)) / network.FT_PER_NM) if alt else 0.0
                net.dme(c["name"], frame.en(lat, lon), c["dme"]["nm"], h, f"{c['dme']['nm']} DME {c['dme']['from']}")
    if not (net.names and net.obs):
        return res
    try:
        net.solve()
        rep = net.report()
    except Exception as e:
        res["problem"] = f"solver failed: {e!r}"
        return res
    for name, r in rep.items():
        if name not in coded or name in surveyed:  # A surveyed navaid is not a reading to score.
            continue
        lat, lon = frame.latlon(r["e"], r["n"])
        miss = distance_nm(lat, lon, coded[name]["lat"], coded[name]["lon"])
        res["positions"].append({"fix": name, "accepted": r["accepted"], "withheld": r["withheld"],
                                 "sigma_nm": r["sigma_nm"], "spare": r["spare"],
                                 "sigma_without_any_one_nm": r["sigma_without_any_one_nm"], "miss_nm": round(miss, 3),
                                 "final": coded[name]["final"], "faf": coded[name]["faf"]})
    return res


# ---- All of them ----------------------------------------------------------------------------------------------
def pct(values, p):
    if not values:
        return None
    v = sorted(values)
    return round(v[min(len(v) - 1, int(p / 100 * len(v)))], 3)


def summarize(results):
    s = {"approaches": len(results)}
    s["profiles_read"] = sum(1 for r in results if not r.get("problem") or r["problem"] == "no distance row")
    s["problems"] = {}
    for r in results:
        if r.get("problem"):
            key = re.sub(r":.*", "", r["problem"])
            s["problems"][key] = s["problems"].get(key, 0) + 1
    names = [n for r in results for n in r["names"]]
    s["names"] = {"read": len(names), "coded": sum(n["coded"] for n in names)}
    s["threshold_found"] = sum(1 for r in results if r.get("threshold_found"))
    d = [x for r in results for x in r["distances"]]
    miss = [abs(x["miss"]) for x in d]
    s["distances"] = {"compared": len(d), "within_0.05": sum(m <= 0.05 for m in miss),
                      "within_0.1": sum(m <= 0.1 for m in miss), "within_0.2": sum(m <= 0.2 for m in miss),
                      "p50": pct(miss, 50), "p95": pct(miss, 95), "max": max(miss) if miss else None}
    for kind in ("threshold",):
        sub = [abs(x["miss"]) for x in d if kind in (x["from"], x["to"])]
        s["distances"]["to_threshold"] = {"compared": len(sub), "within_0.1": sum(m <= 0.1 for m in sub),
                                         "p95": pct(sub, 95)}
    a = [x for r in results for x in r["altitudes"]]
    s["altitudes"] = {"compared": len(a), "agree": sum(x["agree"] for x in a)}
    # A LOC approach's coded descent angle need not be the glideslope printed on its ILS-or-LOC plate.
    g = [r["gp"] for r in results if r["gp"] and r["gp"]["coded"] and r["approach"][0] in "IRHJ"]
    s["glidepath"] = {"compared": len(g), "agree": sum(abs(x["printed"] - x["coded"]) < 0.005 for x in g)}
    t = [r["tch"] for r in results if r["tch"] and r["tch"]["coded"]]
    s["tch"] = {"compared": len(t), "agree": sum(x["printed"] == x["coded"] for x in t)}
    p = [x for r in results for x in r["positions"]]
    acc = [x["miss_nm"] for x in p if x["accepted"]]
    wh = [x for x in p if not x["accepted"]]
    s["positions"] = {
        "solved": len(p), "accepted": len(acc), "withheld": len(wh),
        "accepted_miss_p50": pct(acc, 50), "accepted_miss_p95": pct(acc, 95), "accepted_miss_p99": pct(acc, 99),
        "accepted_miss_max": max(acc) if acc else None,
        "accepted_over_0.2": sum(m > 0.2 for m in acc), "accepted_over_0.5": sum(m > 0.5 for m in acc),
        "withheld_miss_p50": pct([x["miss_nm"] for x in wh], 50),
        "placed_by_figures": len([x for x in p if x["sigma_nm"] <= network.ACCEPT_SIGMA_NM]),
        "placed_miss_p50": pct([x["miss_nm"] for x in p if x["sigma_nm"] <= network.ACCEPT_SIGMA_NM], 50),
        "placed_miss_p95": pct([x["miss_nm"] for x in p if x["sigma_nm"] <= network.ACCEPT_SIGMA_NM], 95),
        "withheld_why": {}}
    for x in wh:
        key = re.sub(r"[\d.]+", "N", x["withheld"] or "?")
        key = re.sub(r"\(.*\)", "(...)", key)
        s["positions"]["withheld_why"][key] = s["positions"]["withheld_why"].get(key, 0) + 1
    final = [x["miss_nm"] for x in p if x["accepted"] and x["final"]]
    s["positions"]["final_fixes_accepted"] = len(final)
    s["positions"]["final_fixes_miss_p95"] = pct(final, 95)
    # The final approach fix alone, as the CAP plates now fly from it: placed by the profile's figures (the
    # threshold, the final course, its distance to the threshold or its DME), and of those, the ones the checks
    # keep (FAA plates' plan views are not read, so the drawing's second reading is not asked for here).
    faf = [x for x in p if x.get("faf") and x["sigma_nm"] <= network.ACCEPT_SIGMA_NM]
    kept = [x for x in faf if x["accepted"] or (x["withheld"] or "").startswith("only one reading")]
    s["positions"]["faf"] = {
        "placed_by_figures": len(faf), "miss_p50": pct([x["miss_nm"] for x in faf], 50),
        "miss_p95": pct([x["miss_nm"] for x in faf], 95), "miss_max": max((x["miss_nm"] for x in faf), default=None),
        "kept_by_checks": len(kept), "kept_miss_p50": pct([x["miss_nm"] for x in kept], 50),
        "kept_miss_p95": pct([x["miss_nm"] for x in kept], 95),
        "kept_miss_max": max((x["miss_nm"] for x in kept), default=None),
        "kept_over_0.25": sum(x["miss_nm"] > 0.25 for x in kept)}
    return s


CYCLE = "2612"


def main(argv=None):
    global CYCLE
    ap = argparse.ArgumentParser()
    ap.add_argument("--cycle", default="2612")
    ap.add_argument("--airports")
    ap.add_argument("--workers", type=int, default=max(1, (mp.cpu_count() or 2) - 2))
    ap.add_argument("--limit", type=int)
    args = ap.parse_args(argv)
    CYCLE = args.cycle
    import cifp as coded
    data = json.load(open(plates / "cifp" / CYCLE / "cifp.json", encoding="utf-8"))
    coded.attach_plates(data["airports"], CYCLE)
    records = json.load(open(plates / "approaches" / "faa" / CYCLE / "approaches.json", encoding="utf-8"))["approaches"]
    by_file = {r["files"][0]: r for r in records if r.get("files")}
    only = set(args.airports.split(",")) if args.airports else None
    jobs = []
    for ident, airport in sorted(data["airports"].items()):
        if only and ident not in only:
            continue
        slim = {"runways": airport.get("runways") or {}, "navaids": airport.get("navaids") or {}, "var": airport.get("var")}
        for apch in airport["approaches"]:
            files = apch.get("plate_files") or []
            if not files or apch.get("copter"):
                continue
            jobs.append((ident, apch, slim, by_file.get(files[0]), files[0]))
    if args.limit:
        jobs = jobs[:args.limit]
    started = time.time()
    print(f"{len(jobs)} approaches with a plate on disk, {args.workers} workers", flush=True)
    results = []
    with mp.Pool(args.workers, initializer=_init, initargs=(CYCLE,)) as pool:
        for i, r in enumerate(pool.imap_unordered(check, jobs, chunksize=8)):
            results.append(r)
            if (i + 1) % 1000 == 0:
                print(f"  {i + 1} in {time.time() - started:.0f} s", flush=True)
    summary = summarize(results)
    summary["cycle"] = CYCLE
    summary["seconds"] = round(time.time() - started)
    out = plates / f"faacheck-{CYCLE}.json"
    out.write_text(json.dumps({"summary": summary, "results": results}, indent=1), encoding="utf-8")
    print(json.dumps(summary, indent=1))
    print(f"-> {out}")


def _init(cycle):
    global CYCLE
    CYCLE = cycle


if __name__ == "__main__":
    main()
