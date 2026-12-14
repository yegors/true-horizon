"""Approach data mined from the plates: the briefing, the minimums, the missed approach and the equipment.

The panel never shows a plate. It shows what a pilot reads a plate for, as data drawn in the panel's own
style: the frequencies and courses of the briefing strip, the minimums for the aircraft's category, the
missed approach in words, and what equipment the approach needs. This script reads those out of the
plates that plates.py keeps, and later joins them to the coded legs from cifp.py.

Inputs (all on this computer, under .build/assets/plates/, made by plates.py):
  faa/<cycle>/manifest.json and charts/*.PDF          FAA d-TPP approach plates, public domain
  nav-canada/<cycle>/manifest.json and charts/*.PDF   NAV CANADA Canada Air Pilot (eCAP) volumes, (c) NAV CANADA

From the project root:
    python -I tools/plates/approaches.py extract --source faa --cycle 2612
    python -I tools/plates/approaches.py extract --source nav-canada --airports CYTZ,CYYZ
    python -I tools/plates/approaches.py show KPAE

Output: .build/assets/plates/approaches/<source>/<cycle>/approaches.json, one entry per approach plate.

How a plate is read:
  FAA plates carry their text as text. Each piece is placed by its position on the page: the briefing
  strip, notes and missed approach at the top, frequencies under it, the minimums table at the foot.
  NAV CANADA plates carry the header strip and the minimums as text, but draw the notes, the profile and
  the missed approach as outlines. Those parts are rendered and read with the Windows OCR engine
  (Windows.Media.Ocr, part of Windows 10 and 11; nothing is installed). OCR can misread, so every OCR'd
  field is marked as such and checked against what it must look like.

The PDFs are opened with PyMuPDF for text with positions, and rendered with it for OCR. Nothing in a PDF
is run. Plates are data: what is read from them is checked for form (frequencies in band, courses 0-360,
altitudes in range) before it is kept.
"""
import argparse
import json
import re
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import capocr  # noqa: E402  (beside this file)

root = Path(__file__).resolve().parent.parent.parent
plates = root / ".build" / "assets" / "plates"
FORMAT = "gnc-approaches 1"


def say(*parts):
    print(*parts, flush=True)


# ---------------------------------------------------------------------------------------------- page text


class Word:
    """A word on the page, with its box in points from the top left."""
    __slots__ = ("x0", "y0", "x1", "y1", "size", "text", "bold")

    def __init__(self, x0, y0, x1, y1, size, text, bold=False):
        self.x0, self.y0, self.x1, self.y1, self.size, self.text, self.bold = x0, y0, x1, y1, size, text, bold

    @property
    def xc(self):
        return (self.x0 + self.x1) / 2

    @property
    def yc(self):
        return (self.y0 + self.y1) / 2

    def __repr__(self):
        return f"<{self.text!r} {self.x0:.0f},{self.y0:.0f} {self.size:.1f}>"


FRACTION = re.compile(r"[1357][248]")  # the stacked fractions of FAA minimums: 1/2, 3/4, 5/8, 1/4, 3/8, 7/8


def page_words(page):
    """Words with boxes. A span is split into words at spaces, so "(200-   )" with a fraction drawn in its gap
    becomes "(200-" and ")" with the fraction between them. Small two-digit spans are stacked fractions."""
    words = []
    for block in page.get_text("rawdict")["blocks"]:
        for line in block.get("lines", []):
            if abs(line["dir"][1]) > 0.2:  # rotated text (runway numbers, courses along a line) is not wanted
                continue
            for span in line["spans"]:
                size = span["size"]
                bold = bool(span["flags"] & 16) or "Bold" in span["font"]
                chars, current = span["chars"], []

                def flush():
                    if current:
                        text = "".join(c["c"] for c in current)
                        words.append(Word(current[0]["bbox"][0], min(c["bbox"][1] for c in current),
                                          current[-1]["bbox"][2], max(c["bbox"][3] for c in current),
                                          size, text, bold))
                        current.clear()

                for ch in chars:
                    if ch["c"].isspace() or ch["c"] == " ":
                        flush()
                    else:
                        current.append(ch)
                flush()
    return words


def mark_fractions(words):
    """Stacked fractions are two small digits ("12" for 1/2), drawn smaller than the text around them."""
    sizes = [w.size for w in words if len(w.text) > 2]
    if not sizes:
        return words
    normal = statistics.median(sizes)
    for w in words:
        if FRACTION.fullmatch(w.text) and w.size < 0.8 * normal:
            w.text = f"{w.text[0]}/{w.text[1]}"
            w.size = -1  # a fraction joins the number before it
    return words


def lines_of(words, tolerance=2.5):
    """Words grouped into lines by their vertical centre, each line left to right."""
    rows = []
    for w in sorted(words, key=lambda w: w.yc):
        if rows and abs(rows[-1][0] - w.yc) <= tolerance:
            rows[-1][1].append(w)
            rows[-1][0] = statistics.mean(x.yc for x in rows[-1][1])
        else:
            rows.append([w.yc, [w]])
    out = []
    for _, line in rows:
        line.sort(key=lambda w: w.x0)
        for i in range(len(line) - 1):  # "1 3/8" drawn with the fraction a hair left of its whole number
            a, b = line[i], line[i + 1]
            if a.size == -1 and b.text.isdigit() and b.size != -1 and b.x0 - a.x0 < 3:
                line[i], line[i + 1] = b, a
        out.append(line)
    return out


def join(words):
    """Words as one string, a fraction attached to its number: "1120-1 1/2", "(200-1/2)"."""
    out = ""
    for w in words:
        t = w.text
        if not out:
            out = t
        elif w.size == -1 and out.endswith("-"):
            out += t
        elif t.startswith(")") and re.search(r"\d/\d$", out):
            out += t
        else:
            out += " " + t
    return out


def within(words, x0=-1e9, y0=-1e9, x1=1e9, y1=1e9):
    return [w for w in words if x0 <= w.xc <= x1 and y0 <= w.yc <= y1]


def dedupe(words):
    """Some plates draw a word twice at the same place (a fraction, a bold effect)."""
    seen, out = set(), []
    for w in words:
        key = (w.text, round(w.x0), round(w.y0))
        if key not in seen:
            seen.add(key)
            out.append(w)
    return out


def stack_fractions(words):
    """A fraction drawn as two separate small digits, numerator above or beside the denominator: "1" "4"."""
    small = [w for w in words if w.size > 0 and len(w.text) == 1 and w.text.isdigit()]
    if len(small) < 2:
        return words
    sizes = [w.size for w in words if len(w.text) > 2 and w.size > 0]
    normal = statistics.median(sizes) if sizes else 0
    drop = set()
    for a in small:
        if id(a) in drop or a.size >= 0.8 * normal or a.text not in "1357":
            continue
        for b in small:
            if b is a or id(b) in drop or b.size >= 0.8 * normal or b.text not in "248":
                continue
            if 0 < b.x0 - a.x0 < 6 and -1 < b.yc - a.yc < 6:
                a.text, a.size, a.x1, a.y1 = f"{a.text}/{b.text}", -1, max(a.x1, b.x1), max(a.y1, b.y1)
                drop.add(id(b))
                break
    return [w for w in words if id(w) not in drop]


def read_page(page):
    return stack_fractions(mark_fractions(dedupe(page_words(page))))


def groups(line, gap):
    """A line split where the space between words is wider than `gap` points: the cells of a table row."""
    out = []
    for w in line:
        if out and w.x0 - out[-1][-1].x1 <= gap:
            out[-1].append(w)
        else:
            out.append([w])
    return out


def first(words, pattern, flags=0):
    """The first word, top to bottom, that matches."""
    rx = re.compile(pattern, flags)
    for w in sorted(words, key=lambda w: (round(w.yc), w.x0)):
        if rx.fullmatch(w.text):
            return w
    return None


def phrase(words, *parts):
    """Where a phrase starts: consecutive words on one line, e.g. phrase(words, "MISSED", "APPROACH:")."""
    for line in lines_of(words):
        for i in range(len(line) - len(parts) + 1):
            if all(re.fullmatch(p, line[i + k].text) for k, p in enumerate(parts)):
                return line[i]
    return None


# ------------------------------------------------------------------------------------------- shared fields

DEGREES = "°"
COURSE = re.compile(r"(\d{3})" + DEGREES + "?")
VHF = re.compile(r"1[0-3]\d\.\d{1,3}")
LIGHTING = re.compile(r"MALSR|MALSF|MALS|ALSF-?[12I]*|SSALR|SSALS|SSALF|ODALS|SALS|SALSF|LDIN|RAIL")
CATEGORIES = "ABCDE"


def frequency(text):
    if VHF.fullmatch(text):
        value = float(text)
        if 108.0 <= value < 137.0:
            return text
    return None


def number(text):
    text = text.replace(",", "")
    return int(text) if re.fullmatch(r"\d{1,5}", text) else None


def visibility(text):
    """"1 1/2" -> 1.5, "3/4" -> 0.75, "2" -> 2.0 (statute miles)."""
    total = 0.0
    for part in text.split():
        if "/" in part:
            n, d = part.split("/")
            total += int(n) / int(d)
        else:
            total += int(part)
    return round(total, 3)


# FAA minimums: "770/18 200 (200-1/2)", "1120-1 1/2 512 (600-1 1/2)", "500/24 437 (500-1/2)", "NA"
FAA_MINIMUM = re.compile(
    r"(?P<alt>\d{3,5})\s*(?:/\s*(?P<rvr>\d{2})|-\s*(?P<vis>\d/\d|\d+(?:\s+\d/\d)?))"
    r"(?:\s+(?P<height>\d{2,4})\s*(?:\(\s*\d{2,5}\s*-\s*(?:\d+(?:\s+\d/\d)?|\d/\d)\s*\))?)?")


def fraction_context(text):
    """Fractions the page did not draw small enough to be recognised by size, recognised by place: right after
    a visibility ("1120-1 12" -> "1120-1 1/2", "780-2 1 4" -> "780-2 1/4")."""
    tokens, out = text.split(), []
    i = 0
    while i < len(tokens):
        t = tokens[i]
        after_vis = bool(out) and re.search(r"-\d+$", out[-1])
        if out and out[-1].endswith("-") and FRACTION.fullmatch(t):
            out[-1] += f"{t[0]}/{t[1]}"
        elif after_vis and FRACTION.fullmatch(t):
            out.append(f"{t[0]}/{t[1]}")
        elif after_vis and t in ("1", "3", "5", "7") and i + 1 < len(tokens) and tokens[i + 1] in ("2", "4", "8"):
            out.append(f"{t}/{tokens[i + 1]}")
            i += 1
        else:
            out.append(t)
        i += 1
    return " ".join(out)


def minimum(text):
    """One cell of a minimums table -> {"alt", "height", "vis" (SM) or "rvr" (ft)} or {"na": True} or None."""
    clean = fraction_context(re.sub(r"[*#†‡]+", " ", text).strip())
    clean = re.sub(r"(?:^|\s)\)(?=\s|$)", " ", clean).strip()  # the closing bracket of the line above's cell
    if re.match(r"(?:NA|N/A|NOT AUTHORI[ZS]ED)\b", clean):
        return {"na": True}
    m = FAA_MINIMUM.search(clean)
    if not m:
        return None
    out = {"alt": int(m["alt"])}
    if m["rvr"]:
        out["rvr"] = int(m["rvr"]) * 100
    else:
        out["vis"] = visibility(m["vis"])
    if m["height"]:
        out["height"] = int(m["height"])
    return out


def assign_categories(cells, columns):
    """Cells of one row -> the categories each covers. Cells cover the categories in order, each a run of
    neighbours; the split chosen is the one whose runs are centred nearest the cells (FAA centres a merged
    cell's text across it)."""
    names = [c for c, _ in columns]
    centres = [x for _, x in columns]
    k, n = len(cells), len(columns)
    if k == 0 or k > n:
        return None
    best = None

    def walk(start, i, cuts):
        nonlocal best
        if i == k - 1:
            runs = cuts + [(start, n)]
            cost = sum(abs(cells[j][0] - statistics.mean(centres[a:b])) for j, (a, b) in enumerate(runs))
            if best is None or cost < best[0]:
                best = (cost, runs)
            return
        for end in range(start + 1, n - (k - 1 - i) + 1):
            walk(end, i + 1, cuts + [(start, end)])

    walk(0, 0, [])
    return [names[a:b] for a, b in best[1]]


# ------------------------------------------------------------------------------------------------- FAA


FAA_COMMS = re.compile(r"ATIS|AWOS(?:-\d)?|ASOS|APP|CON|DEP|TOWER|TWR|GND|CLNC|DEL|UNICOM|CTAF|RADIO|FSS|CENTER|"
                       r"CTR|ARRIVAL|APCH|AFIS|RCO|MULTICOM|ADVISORY|ARR|D-ATIS|PRE-TAXI")
FAA_NAV_KINDS = re.compile(r"LOC|LOC/DME|ILS|LDA|LDA/DME|SDF|VOR|VORTAC|VOR/DME|TACAN|NDB|NDB/DME|WAAS|GBAS|GLS|"
                           r"DME|BC")


def faa_footer_top(words, height):
    """Where the bottom margin starts: the lowest line that repeats the top margin's city and state."""
    top = lines_of(within(words, y1=40))
    if not top:
        return height - 40
    city = top[0][0].text
    for line in reversed(lines_of(within(words, y0=height * 0.75))):
        if line[0].text == city and line[0].x0 < 40:
            return line[0].y0 - 1
    return height - 40


def label_text(words):
    """A label set over several lines in columns: each column top to bottom, columns left to right
    ("LNAV/" over "VNAV" beside "DA" -> "LNAV/VNAV DA")."""
    columns = []
    for w in sorted(words, key=lambda w: w.x0):
        if columns and w.x0 - columns[-1][0].x0 < 6:
            columns[-1].append(w)
        else:
            columns.append([w])
    text = " ".join(" ".join(x.text for x in sorted(c, key=lambda w: w.yc)) for c in columns)
    return text.replace("/ ", "/")


MARKER = re.compile(r"[*#†‡]+")
ROW_START = re.compile(r"(?:S-|LPV|LNAV|LP\b|RNP|CIRCLING|SIDESTEP|GLS|LDA|VOR|NDB|ILS|LOC|PAR|ASR|SA\b|CAT\b|"
                       r"[A-Z]{5}\s+FIX|DME|ADF)")
CELL_WORD = re.compile(r"[\d()/\-]+|NA|N/A")
ANCHOR = re.compile(r"\d{3,5}(?:/\d{2}|-\d*)|NA")


def faa_cells(values):
    """One row's cells. Each cell starts at a minimum altitude ("770/18", "1120-1", "6690-") or NA; the words
    after it on its line, and the words on the row's other lines that sit under or over it, belong to it.
    Words near no cell (runway numbers of the airport sketch, the timing table) are left out."""
    vlines = lines_of(values)
    anchors = [w for line in vlines for w in line if ANCHOR.fullmatch(w.text)]
    if not anchors:
        return []
    cells = {id(a): {"anchor": a, "words": [a]} for a in anchors}
    for line in vlines:
        here = [w for w in line if id(w) in cells]
        for w in line:
            if id(w) in cells:
                continue
            if here:
                left = [a for a in here if a.x0 < w.x0]
                if left and w.x0 - max(left, key=lambda a: a.x0).x1 < 60:
                    target = max(left, key=lambda a: a.x0)
                    nxt = [a for a in here if a.x0 > target.x0]
                    if not nxt or w.x0 < min(a.x0 for a in nxt):
                        cells[id(target)]["words"].append(w)
                        continue
            near = min(anchors, key=lambda a: abs(a.xc - w.xc))
            if abs(near.xc - w.xc) < 30 and abs(near.yc - w.yc) < 12:
                cells[id(near)]["words"].append(w)
    out = []
    for c in cells.values():
        ws = c["words"]
        text = " ".join(join(l) for l in lines_of(ws))
        anchor_line = [w for w in ws if abs(w.yc - c["anchor"].yc) < 2.5]
        x0, x1 = min(w.x0 for w in anchor_line), max(w.x1 for w in anchor_line)
        out.append({"text": text, "xc": (x0 + x1) / 2, "x0": x0})
    return sorted(out, key=lambda c: c["x0"])


def faa_minimums(words, footer):
    """The minimums table: rows of label and cells, each cell assigned to the aircraft categories."""
    header = phrase(words, "CATEGORY")
    if not header:
        return [], None
    line = [w for w in lines_of(words) if header in w][0]
    columns = []  # A, B, C, D (and E), in order, evenly spaced; any other letter on the line is not a column
    for w in sorted((w for w in line if w.x0 > header.x1), key=lambda w: w.x0):
        if len(columns) < len(CATEGORIES) and w.text == CATEGORIES[len(columns)]:
            if len(columns) >= 2 and abs((w.xc - columns[-1][1]) - (columns[1][1] - columns[0][1])) > 12:
                break
            columns.append((w.text, w.xc))
    if len(columns) < 2:
        return [], None
    pitch = (columns[-1][1] - columns[0][1]) / (len(columns) - 1)
    left, right = header.x0 - 3, columns[-1][1] + pitch / 2 + 4
    first_cell = columns[0][1] - pitch / 2 - 2
    table = within(words, x0=left, x1=right, y0=header.y1 + 1, y1=footer)
    labels = [w for w in table if w.x0 < first_cell and w.size != -1 and not MARKER.fullmatch(w.text)]
    values = [w for w in table if (w.x0 >= first_cell - 2 or w.size == -1) and not MARKER.fullmatch(w.text)
              and CELL_WORD.fullmatch(w.text)]
    # A label may run over several lines ("LNAV/" "VNAV" "DA"); a line that starts a known label starts a row.
    rows = []
    for line in lines_of(labels):
        text = " ".join(w.text for w in line)
        starts = ROW_START.match(text) and not (rows and rows[-1]["text"].rstrip().endswith("/"))
        if rows and not starts and line[0].y0 - rows[-1]["y1"] < 5:
            rows[-1]["words"] += line
        else:
            rows.append({"words": list(line), "y0": line[0].y0})
        rows[-1]["y1"] = max(w.y1 for w in rows[-1]["words"])
        rows[-1]["y0"] = min(w.y0 for w in rows[-1]["words"])
        rows[-1]["text"] = text
    if not rows:
        return [], None
    for row in rows:
        row["label"] = label_text(row["words"])
        row["yc"] = (row["y0"] + row["y1"]) / 2
        row["values"] = []
    for w in values:  # each value goes to the nearest label
        row = min(rows, key=lambda r: 0 if r["y0"] - 2 <= w.yc <= r["y1"] + 2 else abs(r["yc"] - w.yc))
        if abs(row["yc"] - w.yc) < 14:
            row["values"].append(w)
    out = []
    for row in rows:
        entry = {"label": row["label"], "by_category": {}}
        cells = faa_cells(row["values"])
        texts = [c["text"] for c in cells]
        entry["text"] = texts
        if not cells:  # a row of words only: a condition or an authorization, kept as it reads
            words_only = faa_lines_text(row["values"])
            entry["condition"] = (row["label"] + " " + words_only).strip()
            out.append(entry)
            continue
        cats = assign_categories([(c["xc"], c["text"]) for c in cells], columns)
        if cats:
            for names, c in zip(cats, cells):
                for name in names:
                    entry["by_category"][name] = minimum(c["text"])
        out.append(entry)
    return out, [c for c, _ in columns]


def faa_lines_text(words):
    return " ".join(join(l) for l in lines_of(words))


# The heading as printed, the chart's own misspellings with it ("APROACH", "APPPROACH").
FAA_APPROACH = r"AP{1,3}ROACH:?"


def faa_unglue(words):
    """Some plates set the heading and the first word of the missed approach with no space between them
    ("APPROACH:Climb"): split them, the box shared out by letters."""
    out = []
    for w in words:
        m = re.fullmatch(r"(AP{1,3}ROACH:)(\S+)", w.text)
        if not m:
            out.append(w)
            continue
        cut = w.x0 + (w.x1 - w.x0) * len(m[1]) / len(w.text)
        out += [Word(w.x0, w.y0, cut, w.y1, w.size, m[1], w.bold), Word(cut, w.y0, w.x1, w.y1, w.size, m[2], w.bold)]
    return out


def faa_stacked_heading(band):
    """A missed approach heading set on two lines, MISSED over APPROACH:, where the notes leave the band
    narrow. Returns the MISSED word, as phrase() would."""
    for w in band:
        if w.text != "MISSED":
            continue
        if any(re.fullmatch(FAA_APPROACH, a.text) and abs(a.x0 - w.x0) < 4 and 0 < a.y0 - w.y0 <= 12 for a in band):
            return w
    return None


def faa_plate(page):
    """Everything the panel shows about one FAA approach plate, read from its text."""
    words = read_page(page)
    height = page.rect.height
    footer = faa_footer_top(words, height)
    out = {"source_quality": "text"}
    elev = phrase(words, "Apt", "Elev")
    title_line = lines_of(within(words, y0=36, y1=70))
    strip_bottom = (elev.y1 + 3) if elev else 62
    strip = within(words, y0=36, y1=strip_bottom)
    # The briefing strip: nav facility, final approach course, landing distance and elevations.
    crs = phrase(words, "APP", "CRS")
    if crs and crs.yc < strip_bottom:
        below = [w for w in strip if w.y0 > crs.y0 - 1 and abs(w.x0 - crs.x0) < 25 and COURSE.fullmatch(w.text)]
        # A TACAN channel ("Chan 123") can sit just under the course box: the course is the one with its
        # degree sign, nearest the label.
        below.sort(key=lambda w: (not w.text.endswith(DEGREES[-1]), abs(w.x0 - crs.x0) + abs(w.y0 - crs.y1)))
        if below:
            out["final_course"] = int(COURSE.fullmatch(below[0].text)[1])
        nav = [w for w in strip if w.x1 < crs.x0 - 1]
    else:
        nav = []
    for label, key in (("Ldg", "landing_distance"), ("TDZE", "tdze"), ("Elev", "airport_elevation"),
                       ("THRE", "threshold_elevation")):
        w = first(strip, label)
        if w:
            right = [v for v in strip if abs(v.yc - w.yc) < 3 and v.x0 > w.x1 and v.x0 - w.x1 < 40]
            if right and number(right[0].text) is not None:
                out[key] = number(right[0].text)
    if nav:
        nav_text = faa_lines_text(nav)
        out["nav_text"] = nav_text
        f = next((frequency(w.text) for w in nav if frequency(w.text)), None)
        if f:
            out["nav_frequency"] = f
        idents = [m[1] for m in re.finditer(r"\b(I-[A-Z]{3}|[A-Z]{3})\b", nav_text)
                  if m[1] not in ("DME", "ILS", "LOC", "VOR", "NDB", "GPS", "RWY", "CRS", "TAC", "ADF", "LDA", "SDF")]
        idents.sort(key=lambda i: not i.startswith("I-"))  # A localizer's "I-SNQ" before a DME's "SEA".
        if idents and not nav_text.startswith("WAAS"):
            out["nav_ident"] = idents[0]
        m = re.search(r"WAAS\s+CH\s+(\d{5})\s+(W\d{2}[A-Z])", nav_text)
        if m:
            out["waas_channel"], out["approach_id"] = int(m[1]), m[2]
        m = re.search(r"GBAS\s+CH\s+(\d{5})\s+(G\d{2}[A-Z])", nav_text)
        if m:
            out["gbas_channel"], out["approach_id"] = int(m[1]), m[2]
    # Notes and the missed approach share the band under the strip, notes on the left.
    comms_label = None
    for line in lines_of(within(words, y0=strip_bottom, y1=height * 0.3)):
        if sum(1 for w in line if FAA_COMMS.fullmatch(w.text)) >= 2:
            comms_label = line
            break
    band_bottom = (min(w.y0 for w in comms_label) - 1) if comms_label else strip_bottom + 60
    band = faa_unglue(within(words, y0=strip_bottom, y1=band_bottom))
    missed = phrase(band, "MISSED", FAA_APPROACH) or faa_stacked_heading(band)
    if missed:
        mw = [w for w in band if w.x0 >= missed.x0 - 2 and w.y0 >= missed.y0 - 2]
        text = faa_lines_text(mw)
        out["missed_approach"] = re.sub(r"^MISSED AP{1,3}ROACH:?\s*", "", text)
        notes_right = missed.x0 - 2
    else:
        notes_right = 1e9
    notes = [w for w in band if w.x1 <= notes_right + 1]
    # Approach lighting symbols stand alone in the band: a lighting name, or "A" and its number.
    alone = []
    for line in lines_of(notes):
        for g in groups(line, 8):
            t = join(g)
            if LIGHTING.fullmatch(t) or re.fullmatch(r"A ?\d", t) or re.fullmatch(r"[A-Z]", t) and g[0].x0 > 60:
                alone.append(g)
        # The symbol can also sit close beside a note's words: a small "A" with its number touching it.
        for a, n in zip(line, line[1:]):
            if a.text == "A" and 0 < a.size < 4.8 and re.fullmatch(r"\d", n.text) and n.x0 - a.x1 < 1:
                alone.append([a, n])
        # Or a lighting name at the end of a note's line, set in another size than the note.
        if len(line) > 1 and LIGHTING.fullmatch(line[-1].text) and line[-2].size > 0 and \
                abs(line[-1].size - line[-2].size) > .2:
            alone.append([line[-1]])
    lighting = [join(g) for g in alone if LIGHTING.fullmatch(join(g))]
    if lighting:
        out["approach_lighting"] = lighting[0]
    dropped = {id(w) for g in alone for w in g}
    notes = [w for w in notes if id(w) not in dropped]
    # The icons in the left margin: T (takeoff minimums), A (alternate minimums, "A NA" when not allowed), and
    # a cold-temperature airport's limit ("-21°C"). Each stands apart from the note beside it.
    icons = []
    for line in lines_of(notes):
        for i, w in enumerate(line):
            if w.x0 > 32:
                break
            nxt = line[i + 1] if i + 1 < len(line) else None
            # Apart: a clear gap, or a narrower one with the icon set in another size than the note.
            apart = nxt is None or nxt.x0 - w.x1 > 3 or nxt.x0 - w.x1 > 2 and nxt.size > 0 and abs(w.size - nxt.size) > .3
            if w.text in ("T", "A", "▼") and apart or w.text == "NA" and icons and icons[-1].text == "A":
                icons.append(w)
            elif re.fullmatch(r"-\d{1,2}°C", w.text) and apart:
                icons.append(w)
                out["cold_temperature_limit_c"] = int(w.text[:-2])
    flags = {w.text for w in icons}
    if "T" in flags or "▼" in flags:
        out["takeoff_minimums_nonstandard"] = True
    if "A" in flags:
        out["alternate_minimums"] = "NA" if "NA" in flags else "nonstandard"
    notes = [w for w in notes if w not in icons]
    if notes:
        out["notes"] = re.sub(r" ([.,;])", r"\1", faa_lines_text(notes))
    # Frequencies: the labels' line and the numbers under each label.
    if comms_label:
        label_groups = groups(comms_label, 7)
        under = lines_of(within(words, y0=comms_label[0].y1, y1=comms_label[0].y1 + 12))
        values = [w for l in under for w in l]
        comms = []
        for g in label_groups:
            comms.append({"name": join(g), "x0": g[0].x0, "x1": g[-1].x1, "freqs": [], "ctaf": False,
                          "part_time": False})
        bounds = [((comms[i - 1]["x1"] + c["x0"]) / 2 if i else -1e9) for i, c in enumerate(comms)]
        for w in sorted(values, key=lambda w: w.x0):
            i = max(j for j, b in enumerate(bounds) if w.x0 >= b - 6) if comms else None
            if i is None:
                continue
            c = comms[i]
            if frequency(w.text):
                c["freqs"].append(w.text)
            elif w.text == "(CTAF)":
                c["ctaf"] = True
            elif w.text == "L":
                c["part_time"] = True
        out["frequencies"] = [{k: v for k, v in c.items() if k not in ("x0", "x1") and v not in (False, [])}
                              for c in comms if c["freqs"]]
    out["minimums"], out["categories"] = faa_minimums(words, footer)
    # Profile: glideslope or glidepath angle, threshold crossing height, visual descent angle.
    whole = faa_lines_text(within(words, y0=band_bottom, y1=footer))
    m = re.search(r"\b(GS|GP)\s+(\d\.\d{1,2})" + DEGREES, whole)
    if m:
        out["glidepath_angle"] = float(m[2])
    m = re.search(r"\bTCH\s+(\d{2,3})\b", whole)
    if m:
        out["tch"] = int(m[1])
    angles = re.findall(r"(?<![\d.])(\d\.\d{2})" + DEGREES, whole)
    if "glidepath_angle" not in out and len(set(angles)) == 1 and 2.0 <= float(angles[0]) <= 8.0:
        out["descent_angle"] = float(angles[0])  # the visual or vertical descent angle of a non-precision final
    foot = faa_lines_text(within(words, y0=footer))
    m = re.search(r"\b(Amdt\s+\S+|Orig(?:-[A-Z])?)\s+(\d{2}[A-Z]{3}\d{2})", foot)
    if m:
        out["amendment"], out["amendment_date"] = m[1], m[2]
    below = (max(w.y1 for w in comms_label) + 12) if comms_label else band_bottom
    out.update({k: v for k, v in faa_chart_text(words, below, footer, out.get("notes") or "").items() if v})
    return out


# The airport sketch's lighting lines: "HIRL Rwy 16R-34L", "REIL Rwys 4, 15 and 22", "TDZL/RCLS Rwy 18", "HIRL all
# Rwys"; a lone "L" after them is the pilot-controlled lighting symbol.
FAA_RUNWAY_LIGHTS = re.compile(r"(TDZL/RCLS|TDZL|RCLS|HIRL|MIRL|LIRL|REIL)\s+(all Rwys|Rwys?\s+[0-9LRC ,/and-]+?)(\s+L)?$")
RUNWAY_END = re.compile(r"\d{1,2}[LRC]?")
# Notes printed in the plan view and the profile, where the strip's notes are not: each pattern is a note as the FAA
# prints it. What is beside it on the chart (a fix, an altitude) is not part of the match.
FAA_CHART_NOTES = [re.compile(p) for p in (
    r"VGSI and (?:ILS|RNAV|LPV|LDA|descent)\s+(?:glide ?path|angles?)\s+(?:and \w+ )?not\s+coincident"
    r"(?:\s*\(VGSI\s+Angle\s+[\d.]+/TCH\s+\d+\))?\.?",
    r"\*+\s?(?:LNAV|LOC|LP|VOR|NDB|LDA|SDF|DME|RADAR|GPS|LNAV/VNAV|LOC/DME|VOR/DME)(?: or \w+)? only\.?",
    r"Visual Segment\s?-\s?Obstacles\.?",
    r"Use [A-Z0-9-]{3,6} DME when on the localizer course\.?",
    r"Final approach course offset [\d.]+" + DEGREES + r"?\.?",
    r"Procedure NA [^.]{5,140}\.",
    r"Do not exceed \d{2,3} ?K(?:IAS)? [^.]{3,80}\.",
    r"Turns required in the Visual Segment\.?",
    r"Limit all segments airspeed to \d{2,3} KIAS\.?",
    r"(?:Glide ?slope|GS|Glidepath|GP) unusable [^.]{3,100}\.",
    r"(?:LOC|Localizer) unusable [^.]{3,100}\.",
    r"Remain within \d{1,2} NM\.?",
    r"Circling (?:NA|not authorized) [^.]{3,100}\.",
    r"Straight-in (?:minimums )?NA [^.]{3,100}\.",
)]
# A sentence that is a note of its own: words, a full stop, few figures. "See planview ..." points at a picture the
# panel does not show.
NOTE_SENTENCE = re.compile(r"[A-Z][a-z][A-Za-z ,'/()-]*[a-z)]\s(?:[A-Za-z0-9 ,'/()°-]+)\.")
# How the FAA opens such a note. A sentence that starts otherwise is the tail of one wrapped beside it, or two notes
# run together, and is left out rather than shown half.
NOTE_OPENING = re.compile(r"(?:NoPT|Procedures?|Limit|Use|When|Turns?|Radar|RADAR|Holding|Cat|Clearance|Proceed|Descend|"
                          r"Descending|Fly|Strong|Disregard|Runway|Rwy|All|Wildlife|Final|Hand|Uncontrolled|Visual|Min|"
                          r"Missed|Do|Remain|Circling|Straight-in|Glide ?slope|Localizer|LOC|DME|GPS|Simultaneous|"
                          r"Arrivals?|Initial|Intermediate|Maintain|Cross|Expect|Obtain|Contact|Monitor|Caution|"
                          r"Inoperative|Intercept|Climb|Continue|Aircraft|Pilots?|Military|Parachute|Glider|Helicopter|"
                          r"Terrain|Obstacles?|Mountainous|Severe|Moderate|Approach|Timing|Speed|VDP|DA|MDA|Advise|After|"
                          r"At(?:/above)?|Autopilot|Avoid|Baro-VNAV NA|Close adherence|Commencing|Course reversal|During|"
                          r"Enter|Follow|For LNAV|For uncompensated Baro-VNAV|From|Helicopters|If|Increase|Intense|"
                          r"Maint[ai]{2}n|Max(?:imum)?|Navigate|Only|Pro[cd]edure|Rapidly|Report|Review|Taxiway|"
                          r"Terminal route|Transitions?|Unlit|Visibility)\b")


def faa_chart_text(words, top, bottom, strip_notes):
    """What the plan view, the profile and the airport sketch print as words: runway lighting, notes, and the
    distance from the final approach fix to the missed approach point of the timing table."""
    out = {}
    body = within(words, y0=top, y1=bottom)
    # Segments: words of one size close together on a line. A note set in the chart's small capitals and the fix
    # name beside it have the same size, so the patterns, not the segments, decide where a note ends.
    segments = []
    for line in lines_of(body):
        run = []
        for w in line:
            if run and (w.x0 - run[-1].x1 > 4 or (w.size > 0 and run[-1].size > 0 and abs(w.size - run[-1].size) > .3)):
                segments.append(run)
                run = []
            run.append(w)
        if run:
            segments.append(run)
    # Blocks: a segment and those under it at the same left edge, as a wrapped note is printed.
    blocks = []
    for seg in sorted(segments, key=lambda s: (s[0].y0, s[0].x0)):
        text = join(seg)
        for b in blocks:
            if abs(b["x0"] - seg[0].x0) < 3 and 0 <= seg[0].y0 - b["y1"] < 4.5 and not b["text"].endswith("."):
                b["text"] += " " + text
                b["y1"] = max(w.y1 for w in seg)
                break
        else:
            blocks.append({"x0": seg[0].x0, "y1": max(w.y1 for w in seg), "text": text})
    lights = []
    ordered = sorted(segments, key=lambda s: (s[0].y0, s[0].x0))
    for i, seg in enumerate(ordered):
        text = join(seg)
        if not re.match(r"(TDZL/RCLS|TDZL|RCLS|HIRL|MIRL|LIRL|REIL)\s+(all|Rwy)", text):
            continue
        # The list can wrap ("TDZL/RCLS Rwys 8L," then "9R and 27L"), and the "L" symbol is set smaller beside it.
        for nxt in ordered[i + 1:i + 6]:
            if abs(nxt[0].x0 - seg[0].x0) < 40 and 0 <= nxt[0].y0 - seg[-1].y1 < 4.5 and \
                    re.search(r"(,|and)$", text) and re.fullmatch(r"[0-9LRC ,and-]+", join(nxt)):
                text += " " + join(nxt)
        # The symbol sits a little high on its line, so it can come before the line in reading order.
        if not text.endswith(" L") and any(join(o) == "L" and abs(o[0].yc - seg[0].yc) < 2.5 and
                                           0 <= o[0].x0 - seg[-1].x1 < 16 for o in segments):
            text += " L"
        m = FAA_RUNWAY_LIGHTS.fullmatch(text.strip().rstrip(","))
        if not m:
            continue
        ends = ["all"] if m[2].startswith("all") else []
        for token in re.findall(r"\d{1,2}[LRC]?(?:-\d{1,2}[LRC]?)?", m[2]):
            ends += token.split("-")
        for kind in m[1].split("/"):
            lights.append({"lights": kind, "runways": ends, "pilot_controlled": bool(m[3])})
    if lights:
        out["runway_lights"] = lights
    notes, seen = [], strip_notes.lower()
    for b in blocks:
        t = b["text"]
        found = [m[0] for p in FAA_CHART_NOTES for m in p.finditer(t)]
        if not found and NOTE_SENTENCE.fullmatch(t) and NOTE_OPENING.match(t) and len(t.split()) >= 4 and \
                sum(c.isdigit() for c in t) <= len(t) / 6:
            found = [t]
        for note in found:
            note = re.sub(r"\s+", " ", note).strip()
            if note.lower().rstrip(".") not in seen and note not in notes:
                notes.append(note)
    if notes:
        out["chart_notes"] = notes
    m = re.search(r"FAF to MAP (\d{1,2}(?:\.\d)?) NM", " ".join(b["text"] for b in blocks))
    if m:
        out["faf_to_map_nm"] = float(m[1])
    return out



# ------------------------------------------------------------------------------------------- equipment

# What an approach needs, from its name and its notes. Each is (pattern over the name, what to call it).
NEEDS_BY_NAME = (
    (r"\bILS\b", "ILS"), (r"\bLOC\b", "Localizer"), (r"\bLDA\b", "LDA"), (r"\bSDF\b", "SDF"),
    (r"\bVOR/DME\b", "VOR and DME"), (r"\bVOR\b(?!/)", "VOR"), (r"\bTACAN\b", "TACAN"),
    (r"\bNDB\b", "ADF"), (r"\bGLS\b", "GBAS"), (r"\bRNAV \(GPS\)|\bGPS\b", "GPS"),
    (r"\bRNAV \(GNSS\)", "GNSS"), (r"\bRNAV \(RNP\)", "RNP AR"), (r"\bCOPTER\b", "Helicopter only"),
    (r"\bDME\b", "DME"),
)
NEEDS_BY_NOTE = re.compile(
    r"(?P<what>(?:Dual VOR receivers or DME|DME or RADAR|ADF or RADAR|DME/DME|RADAR|DME|ADF|GPS|RNAV 1-GPS|"
    r"RNP APCH-GPS|RNP APCH|RNP AR APCH|RNP \d\.\d+|RF|VGSI|Baro-VNAV|WAAS|GNSS|LPV|Dual ADF)"
    r"(?: or (?:DME|RADAR|ADF|GPS))?)\s+(?:is\s+)?required", re.I)
CLIMB = re.compile(r"requires (?:a )?minimum climb (?:gradient )?of (\d{3,4}) ?(?:feet per NM|ft/NM)"
                   r"(?: to (\d{3,5}))?", re.I)
SPECIAL = re.compile(r"\bRNAV \(RNP\)|AUTHORIZATION REQUIRED|SPECIAL AIRCREW|RNP AR APCH|\(SA CAT|\(CAT I", re.I)


def equipment(name, notes, missed, minimums):
    """What the approach needs: navigation equipment, authorizations and climb gradients."""
    text = " ".join(t for t in (notes, missed) if t)
    needs = []
    for pattern, what in NEEDS_BY_NAME:
        if re.search(pattern, name) and what not in needs:
            if what == "Localizer" and "ILS" in needs:
                continue
            needs.append(what)
    if "VOR and DME" in needs:
        needs = [n for n in needs if n not in ("VOR", "DME")]
    for m in NEEDS_BY_NOTE.finditer(text):
        what = m["what"]
        if what.upper() not in (n.upper() for n in needs):
            needs.append(what)
    for row in minimums or []:
        m = re.search(r"\(([^)]*REQUIRED)\)", row.get("condition") or "")
        if m:
            needs.append(f"{m[1].capitalize()} for {row['label']} minimums")
    out = {"needs": needs}
    conditions = " ".join(r.get("condition") or "" for r in minimums or [])
    if SPECIAL.search(f"{name} {text} {conditions}"):
        out["authorization_required"] = True
    m = re.search(r"\b(RNP APCH-GPS|RNP AR APCH|RNP APCH|RNAV 1-GPS)\b", text)
    if m:
        out["pbn"] = m[1]
    climbs = []
    for segment, source in (("missed", missed), ("note", notes)):
        for m in CLIMB.finditer(source or ""):
            climbs.append({"segment": segment, "ft_per_nm": int(m[1]), **({"to": int(m[2])} if m[2] else {})})
    if climbs:
        out["climb_gradients"] = climbs
    return out


def minimum_kind(label):
    """DA for a line with vertical guidance, MDA otherwise."""
    upper = label.upper()
    if re.search(r"\bMDA\b", upper):
        return "MDA"
    if re.search(r"\bDA\b|\bDH\b", upper) or re.match(r"S-(ILS|GLS|LDA/GS)|LPV|PAR|RNP", upper):
        return "DA"
    return "MDA"


def tidy_minimums(rows):
    """The table as the panel uses it: each line with its kind and per-category figures."""
    out = []
    for row in rows or []:
        entry = {"label": row["label"]}
        if row.get("condition"):
            entry["condition"] = row["condition"]
        elif row["by_category"]:
            entry["kind"] = minimum_kind(row["label"])
            entry["by_category"] = row["by_category"]
        else:
            entry["unread"] = row.get("text")
        out.append(entry)
    return out


# ------------------------------------------------------------------------------------------- FAA records


def read_json(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    with open(temporary, "w", encoding="utf-8", newline="\n") as f:
        json.dump(value, f, ensure_ascii=False, indent=1)
        f.write("\n")
    temporary.replace(path)


def approach_kind(name):
    upper = name.upper()
    if "VISUAL" in upper:
        return "visual"
    if (re.search(r"(?:SA )?CAT II|USER INSTRUCTIONS", upper) or "COPTER" in upper
            or "PRM" in upper and "AAUP" in upper):
        return "special"
    return "instrument"


def faa_records(cycle, airports, log):
    """One record per FAA approach plate of the cycle, continuation pages folded into the plate they continue."""
    import fitz  # PyMuPDF: text with positions, and rendering

    folder = plates / "faa" / cycle
    manifest = read_json(folder / "manifest.json")
    charts = [c for c in manifest["plates"] if c["chart_type"] == "approach"
              and (not airports or (c.get("icao") or "") in airports or (c.get("faa") or "") in airports)]
    records, by_key = [], {}
    for chart in sorted(charts, key=lambda c: (c.get("icao") or c.get("faa") or "", c["procedure"],
                                               c.get("continuation", 0))):
        path = folder / chart["file"]
        if not path.exists():
            continue
        try:
            with fitz.open(path) as document:
                read = faa_plate(document[0])
        except Exception as error:  # noqa: BLE001 - one unreadable plate is reported, not fatal
            log(f"  {chart['file']}: unreadable ({error})")
            continue
        key = (chart.get("icao"), chart.get("faa"), chart["procedure"])
        if chart.get("continuation") and key in by_key:
            base = by_key[key]
            base["files"].append(chart["file"])
            for field, value in read.items():  # a continuation page fills what the first page left out
                if value and not base.get(field) and field not in ("source_quality",):
                    base[field] = value
            continue
        record = {"source": "faa", "icao": chart.get("icao"), "faa": chart.get("faa"), "airport": chart.get("airport"),
                  "name": chart["procedure"], "kind": approach_kind(chart["procedure"]),
                  "runways": chart.get("runways") or [], "files": [chart["file"]],
                  "procuid": chart.get("procuid"), **read}
        by_key[key] = record
        records.append(record)
    for r in records:
        r["minimums"] = tidy_minimums(r.get("minimums"))
        r["equipment"] = equipment(r["name"], r.get("notes"), r.get("missed_approach"), r.get("minimums"))
        if r["kind"] == "instrument" and r["equipment"].get("authorization_required"):
            r["kind"] = "special"
    return records, manifest


# ------------------------------------------------------------------------------------------- OCR

OCR_SCRIPT = Path(__file__).resolve().parent / "ocr.ps1"
OCR_VERSION = 1  # bump when rendering or OCR settings change, so cached results are redone


def ocr_cache_dir(sha, dpi):
    return plates / "approaches" / "ocr" / f"{sha[:16]}-{dpi}-{OCR_VERSION}"


def run_ocr(images, log):
    """OCR a batch of rendered images: {name: render(path)} -> {name: lines of [text, x, y, w, h]}."""
    if not images:
        return {}
    with tempfile.TemporaryDirectory(prefix="plates-ocr-") as work:
        work = Path(work)
        for name, render in images.items():
            render(work / f"{name}.png")
        started = time.time()
        command = ["powershell", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File",
                   str(OCR_SCRIPT), "-Folder", str(work)]
        done = subprocess.run(command, capture_output=True, text=True, timeout=120 + 5 * len(images))
        if done.returncode != 0:
            raise RuntimeError(f"Windows OCR failed: {done.stderr.strip()[:400]}")
        out = {}
        for name in images:
            result = work / f"{name}.json"
            out[name] = json.loads(result.read_text(encoding="utf-8-sig") or "[]") if result.exists() else []
        log(f"  OCR read {len(images)} images in {time.time() - started:.1f} s")
        return out


def ocr_lines(raw, scale, dx=0.0, dy=0.0):
    """OCR lines as rows of Word in page points."""
    lines = []
    for line in raw:
        words = [Word(dx + x * scale, dy + y * scale, dx + (x + w) * scale, dy + (y + h) * scale, h * scale, t)
                 for t, x, y, w, h in line["words"]]
        if words:
            lines.append(words)
    return ocr_rows(lines)


def ocr_pages(pdf_path, sha, pages, dpi, log):
    """OCR rows for the given pages (counted from 1) of one PDF at one resolution: {page: rows}. Cached under
    approaches/ocr/, so a page is rendered and read once per edition and resolution."""
    import fitz

    cache = ocr_cache_dir(sha, dpi)
    cache.mkdir(parents=True, exist_ok=True)
    todo = [p for p in pages if not (cache / f"p{p:04d}.json").exists()]
    if todo:
        with fitz.open(pdf_path) as document:
            images = {f"p{p:04d}": (lambda path, p=p: document[p - 1].get_pixmap(dpi=dpi).save(path)) for p in todo}
            for name, raw in run_ocr(images, log).items():
                write_json(cache / f"{name}.json", raw)
    out = {}
    for p in pages:
        path = cache / f"p{p:04d}.json"
        out[p] = ocr_lines(read_json(path) if path.exists() else [], 72 / dpi)
    return out


def ocr_crops(pdf_path, sha, crops, log):
    """Lines cut out of their pages and read again on their own at capocr.ZOOM_DPI: {page: [rows]}."""
    import fitz

    dpi = capocr.ZOOM_DPI
    cache = ocr_cache_dir(sha, f"zoom{dpi}")
    cache.mkdir(parents=True, exist_ok=True)

    def name(p, box):
        return f"p{p:04d}-" + "_".join(f"{v:.0f}" for v in box)

    todo = {(p, box) for p, boxes in crops.items() for box in boxes if not (cache / f"{name(p, box)}.json").exists()}
    if todo:
        with fitz.open(pdf_path) as document:
            images = {name(p, box): (lambda path, p=p, box=box: document[p - 1].get_pixmap(
                dpi=dpi, clip=fitz.Rect(*box)).save(path)) for p, box in sorted(todo)}
            for key, raw in run_ocr(images, log).items():
                write_json(cache / f"{key}.json", raw)
    out = {}
    for p, boxes in crops.items():
        rows = []
        for box in boxes:
            path = cache / f"{name(p, box)}.json"
            rows += ocr_lines(read_json(path) if path.exists() else [], 72 / dpi, box[0], box[1])
        out[p] = rows
    return out


SLOPES = (-23, -20, -17, -14, -11, -8, 8, 11, 14, 17, 20, 23)  # degrees the profile band is turned to level its label
SLOPE_ANGLE = re.compile(r"\bG ?[PSp?]\s*(\d)[.,](\d{1,2})")  # "G? 3.00": the P read as a question mark


def ocr_slope_angles(pdf_path, sha, pages, log, dpi=600):
    """The glidepath angle printed along the profile's slope ("GP 3.00°"), which the page's reading misses: the
    band above the minimums table turned through SLOPES and read at each. {page: angle}, only where two readings
    or more give the same angle and none gives another."""
    import fitz
    from PIL import Image

    cache = ocr_cache_dir(sha, f"slope{dpi}")
    cache.mkdir(parents=True, exist_ok=True)

    def name(p, deg):
        return f"p{p:04d}-r{deg:+d}"

    todo = [(p, d) for p in pages for d in SLOPES if not (cache / f"{name(p, d)}.json").exists()]
    if todo:
        with fitz.open(pdf_path) as document:
            def render(path, p, deg):
                page = document[p - 1]
                header = phrase(page_words(page), "CATEGORY")
                bottom = header.y0 - 1 if header else page.rect.height * 0.8
                clip = fitz.Rect(page.rect.x0, max(0, bottom - 135), page.rect.x1, bottom)
                pm = page.get_pixmap(dpi=dpi, clip=clip, colorspace=fitz.csGRAY)
                img = Image.frombytes("L", (pm.width, pm.height), pm.samples)
                img.rotate(deg, resample=Image.BICUBIC, expand=True, fillcolor=255).save(path)
            images = {name(p, d): (lambda path, p=p, d=d: render(path, p, d)) for p, d in todo}
            for key, raw in run_ocr(images, log).items():
                write_json(cache / f"{key}.json", raw)
    out = {}
    for p in pages:
        seen = []
        for d in SLOPES:
            path = cache / f"{name(p, d)}.json"
            text = " ".join(w[0] for line in (read_json(path) if path.exists() else []) for w in line["words"])
            seen += sorted({a for a in (float(f"{m[1]}.{m[2]}") for m in SLOPE_ANGLE.finditer(text)) if 2.0 <= a <= 6.0})
        if len(seen) >= 2 and len(set(seen)) == 1:
            out[p] = seen[0]
    return out


def render_isolated(document, page, box, dpi, path, unquote):
    """A piece cut from a page with white space around it, the way the OCR engine reads best; with unquote,
    its quote marks rubbed out too. The engine returns nothing for '"INL"' as printed, and reads the word
    once the quotes are gone. A quote mark is a run of ink columns that stays in the top 45% of the line."""
    import fitz
    import numpy as np

    pm = document[page - 1].get_pixmap(dpi=dpi, clip=fitz.Rect(*box), colorspace=fitz.csGRAY)
    img = np.frombuffer(pm.samples, dtype=np.uint8).reshape(pm.height, pm.width).copy()
    ink = img < 128
    lines = np.where(ink.any(axis=1))[0]
    if unquote and len(lines):
        top, height = lines.min(), lines.max() - lines.min() + 1
        cols = ink.any(axis=0)
        x = 0
        while x < len(cols):
            if cols[x]:
                start = x
                while x < len(cols) and cols[x]:
                    x += 1
                if np.where(ink[:, start:x].any(axis=1))[0].max() < top + 0.45 * height:
                    img[:, start:x] = 255
            x += 1
    pad = int(14 * dpi / 72)
    canvas = np.full((img.shape[0] + 2 * pad, img.shape[1] + 2 * pad), 255, np.uint8)
    canvas[pad:pad + img.shape[0], pad:pad + img.shape[1]] = img
    fitz.Pixmap(fitz.csGRAY, canvas.shape[1], canvas.shape[0], canvas.tobytes(), False).save(path)
    return pad


def ocr_isolated(pdf_path, sha, crops, log, kind):
    """Pieces cut out of their pages and read on their own, in white space: {page: [rows]}. kind "ident":
    a navaid's ident, read without its quotes; kind "line": a whole line of a note or missed approach."""
    import fitz

    dpi = capocr.ZOOM_DPI
    unquote = kind == "ident"
    cache = ocr_cache_dir(sha, f"{kind}{dpi}")
    cache.mkdir(parents=True, exist_ok=True)
    pad = int(14 * dpi / 72)

    def name(p, box):
        return f"p{p:04d}-" + "_".join(f"{v:.1f}" for v in box)

    todo = {(p, box) for p, boxes in crops.items() for box in boxes if not (cache / f"{name(p, box)}.json").exists()}
    if todo:
        with fitz.open(pdf_path) as document:
            images = {name(p, box): (lambda path, p=p, box=box: render_isolated(document, p, box, dpi, path, unquote))
                      for p, box in sorted(todo)}
            for key, raw in run_ocr(images, log).items():
                write_json(cache / f"{key}.json", raw)
    out = {}
    for p, boxes in crops.items():
        rows = []
        for box in boxes:
            path = cache / f"{name(p, box)}.json"
            rows += ocr_lines(read_json(path) if path.exists() else [], 72 / dpi,
                              box[0] - pad * 72 / dpi, box[1] - pad * 72 / dpi)
        out[p] = rows
    return out


SPELL_SCRIPT = Path(__file__).resolve().parent / "spell.ps1"


def spell_check(vocab, readings, log):
    """Add to the vocabulary the words of these readings that the Windows spell checker knows. Each word is
    asked about once: the answers are kept in approaches/ocr/spell.json. A word only OCR read is checked
    here, never trusted for being read: "remte" and "sffobe" are not words."""
    cache_path = plates / "approaches" / "ocr" / "spell.json"
    cache = read_json(cache_path) if cache_path.exists() else {}
    words = set()
    for rows in readings:
        for r in rows:
            for w in r:
                words.update(x for x in re.findall(r"[A-Za-z]{3,}", w.text) if not x.isupper())
    todo = sorted(w for w in words if w not in cache)
    if todo:
        with tempfile.TemporaryDirectory(prefix="plates-spell-") as work:
            work = Path(work)
            (work / "words.txt").write_text("\n".join(todo), encoding="utf-8")
            command = ["powershell", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File",
                       str(SPELL_SCRIPT), "-In", str(work / "words.txt"), "-Out", str(work / "known.txt")]
            done = subprocess.run(command, capture_output=True, text=True, timeout=600)
            if done.returncode != 0:
                raise RuntimeError(f"Windows spell checker failed: {done.stderr.strip()[:400]}")
            known = set((work / "known.txt").read_text(encoding="utf-8-sig").split())
        for w in todo:
            cache[w] = w in known
        write_json(cache_path, cache)
        log(f"  spell checker: {len(todo):,} new words, {sum(w in known for w in todo):,} known")
    for w in words:
        if cache.get(w):
            vocab.add_text(w, 2)


def ocr_read(pdf_path, sha, pages, vocab, text_layers, log):
    """Each page read three times and merged; its doubtful lines read again on their own and merged again:
    {page: (rows, idents)}."""
    passes = {dpi: ocr_pages(pdf_path, sha, pages, dpi, log) for dpi in capocr.PASSES}
    spell_check(vocab, [rows for by_page in passes.values() for rows in by_page.values()], log)
    readings, idents, crops, line_crops = {}, {}, {}, {}
    for p in pages:
        readings[p] = [(dpi, capocr.WEIGHTS[dpi], passes[dpi][p]) for dpi in capocr.PASSES]
        navaids = set()
        m = re.search(r"(\d{2})(\d{2})(\d{2})([NS])\s+(\d{3})(\d{2})(\d{2})([EW])", text_layers.get(p, ""))
        if m:  # the aerodrome's reference point, printed under the title
            lat = (int(m[1]) + int(m[2]) / 60 + int(m[3]) / 3600) * (1 if m[4] == "N" else -1)
            lon = (int(m[5]) + int(m[6]) / 60 + int(m[7]) / 3600) * (1 if m[8] == "E" else -1)
            navaids = capocr.navaids_near(lat, lon)
        idents[p] = capocr.plate_idents(text_layers.get(p, ""), readings[p], navaids)
        first = capocr.merge(readings[p], vocab, idents[p])
        doubtful = [r for r in first if capocr.needs_zoom(r, vocab, idents[p])]
        boxes = sorted({tuple(round(v) for v in capocr.row_box(r)) for r in doubtful})
        if boxes:
            crops[p] = boxes
        # A doubtful line that is the end of a longer line ("eter." of "using remote altimeter." over
        # hatching): the whole line, from the paragraph's left edge, in white space.
        fragments = doubtful + [r for r in first if not r[0].text[:1].isalnum() and r[0].text[:1] not in "(\"'"
                                or ocr_text(r).count(")") > ocr_text(r).count("(")]
        wide = {tuple(round(v, 1) for v in b) for b in (capocr.line_box(r, first) for r in fragments) if b}
        # A line of prose with figures in it: figures have no vocabulary to check them by, and a lost point
        # or degree sign ("5.0 NM" read "50 NM") reads as another figure. Each such line is read once more
        # on its own, in white space, where the engine keeps them.
        wide |= {tuple(round(v, 1) for v in capocr.row_box(r)) for r in first
                 if re.search(r"\d", ocr_text(r)) and re.search(r"\b[a-z]{3,}\b", ocr_text(r))}
        wide = sorted(wide)
        if wide:
            line_crops[p] = wide
    zoom = ocr_crops(pdf_path, sha, crops, log)
    lines_read = ocr_isolated(pdf_path, sha, line_crops, log, "line")
    spell_check(vocab, list(zoom.values()) + list(lines_read.values()), log)
    merged, lost = {}, {}
    for p in pages:
        extra = [(capocr.ZOOM_DPI, capocr.WEIGHTS[capocr.ZOOM_DPI], zoom.get(p, []))]
        merged[p] = capocr.merge(readings[p] + extra, vocab, idents[p])
        for box in line_crops.get(p, []):
            inside = [r for r in lines_read.get(p, []) if r and all(box[0] - 1 <= w.x0 and w.x1 <= box[2] + 1 for w in r)]
            merged[p] = capocr.prefer_line(merged[p], box, inside, vocab, idents[p])
        for i, r in enumerate(merged[p]):
            box = capocr.lost_ident_box(r, merged[p])
            if box:
                lost.setdefault(p, []).append((i, tuple(round(v, 1) for v in box)))
    # A navaid's quoted ident swallowed into the word after it: the ident's part of the line read on its own.
    idents_read = ocr_isolated(pdf_path, sha, {p: [b for _, b in v] for p, v in lost.items()}, log, "ident")
    out = {}
    for p in pages:
        rows = merged[p]
        for i, box in lost.get(p, []):
            inside = [r for r in idents_read.get(p, []) if all(box[0] - 1 <= w.x0 and w.x1 <= box[2] + 1 for w in r)]
            rows[i] = capocr.restore_ident(rows[i], inside, idents[p])
        agreed = set()
        for r in rows:
            for t in r:
                t.text = capocr.correct_token(t.text, vocab, idents[p])
                if t.source == "agreed":  # a plain word every reading agreed on: kept, and not a doubt
                    agreed.add(capocr.split_token(t.text)[1])
        out[p] = (rows, idents[p] | agreed, agreed)
    return out


def ocr_rows(lines):
    """OCR words regrouped: lines by baseline, then split where a wide gap separates two columns."""
    words = [w for line in lines for w in line]
    rows = []
    for line in lines_of(words, tolerance=3):
        rows += groups(line, 7)  # wider than any space between words of a sentence, even beside bold figures
    return sorted(rows, key=lambda r: (round(r[0].yc), r[0].x0))


NOISE = re.compile(r"[-_'.,:;|!~`^´‘’JIl1i�]+")


def ocr_text(words):
    """An OCR line as text, without the specks that map hatching and coastlines turn into."""
    kept = [w.text for w in words if not (NOISE.fullmatch(w.text) and len(w.text) > 0 and not w.text.isdigit())]
    return " ".join(kept).strip()


def ocr_fix(text):
    """Corrections for what OCR gets wrong on charts, by context: a degree sign read as 0 or o ("hdg 0850"),
    and a few words."""
    text = re.sub(r"\b(hdg|heading|track|trk|crs|course|R)(\s+|-)(\d{3})[0oº]\b", r"\1\2\3°", text,
                  flags=re.I)
    text = re.sub(r"\b(\d{3})[0o](?=\.\s|\s+(?:to|then|and|until)\b)", r"\1°", text)
    for wrong, right in (("Requred", "Required"), ("Requlred", "Required"), ("rys.", "rwys."), ("rws.", "rwys."),
                         ("COC ", "LOC "), ("dlrect", "direct"), ("dIrect", "direct"), ("RlGHT", "RIGHT"),
                         ("RIGI-IT", "RIGHT"), ("LEF T", "LEFT"), ("cllmb", "climb"), ("Cllmb", "Climb")):
        text = text.replace(wrong, right)
    text = re.sub(r"\b[EI]FT(?= turn)", "LEFT", text)
    text = re.sub(r"\b(\d{1,2})[0oº](?= either side\b)", r"\1°", text)  # "within 25° either side"
    text = re.sub(r"\bi([A-Z]{2})\b(?=\s+(?:localizer|LOC|DME|ILS)\b)", r"I\1", text)  # an ILS ident's I
    text = re.sub(r"\bkts\b", "kt", text)
    text = re.sub(r"\bT HLD\b", "THLD", text)
    # "(VGSI Angle 3.00° / TCH 20 ft)": the degree sign is read as a 0 or an O, and the slash runs into it.
    def vgsi(m):
        angle = float(f"{m[1]}.{m[2][:2]}")
        if not 2.0 <= angle <= 5.0:
            return m[0]
        return f"(VGSI angle {angle:.2f}°, TCH {m[3]} ft)"
    text = re.sub(r"(?<=Angle)\s*[}\]](?=\s*\.\s*[0-9Oo])", "3", text)  # a 3 read as a brace
    text = re.sub(r"(?<=Angle)(\s*\d\s*\.\s*)([0-9Oo]{1,3})", lambda m: m[1] + m[2].replace("O", "0").replace("o", "0"), text)
    text = re.sub(r"(?<=Angle )(\d) ?(\d\d)0?(?= ?/| ?\))", r"\1.\2", text)  # "3 00 /", "3000 /": the point lost
    text = re.sub(r"\(?VGSI\s+Angle\s*(\d)\s*\.\s*(\d{1,3})\s*[0Oo°]?\s*/?\s*(?:_?\w?\s+)?TCH\s*(\d{1,3})\s*ft\s*\)*",
                  vgsi, text)
    text = re.sub(r"\(?VGSI\s+Angle\s*(\d)\s*\.\s*(\d{2})\d?\s*[0Oo°]?\s*\)",  # no TCH printed
                  lambda m: f"(VGSI angle {float(m[1] + '.' + m[2]):.2f}°)" if 2 <= float(m[1] + '.' + m[2]) <= 5 else m[0], text)
    text = re.sub(r"\b(Squawk\s+)760[°o0]", r"\g<1>7600", text)  # the degree rule above must not eat a code
    text = re.sub(r"\b0BD\b", "OBD", text)
    text = re.sub(r"\b(track|hdg|heading)\s+(\d{3})(?=[\s.,]|$)", r"\1 \2°", text)
    return re.sub(r"\s+", " ", text).strip()


# ------------------------------------------------------------------------------------------- NAV CANADA

VULGAR = {"¼": 0.25, "½": 0.5, "¾": 0.75, "⅛": 0.125, "⅜": 0.375, "⅝": 0.625,
          "⅞": 0.875}
CAP_VIS = r"(?:\d+\s*[¼½¾⅛-⅞]?|[¼½¾⅛-⅞])"
CAP_MINIMUM = re.compile(r"(?P<alt>\d{3,5})\s*\(\s*(?P<height>\d{2,4})\s*\)\s*(?P<vis>" + CAP_VIS + r")?"
                         r"(?:\s*RVR\s*(?P<rvr>\d{1,2}))?")


def cap_visibility(text):
    text = text.replace(" ", "")
    whole = re.match(r"\d*", text)[0]
    value = float(whole) if whole else 0.0
    for ch in text[len(whole):]:
        value += VULGAR.get(ch, 0)
    return round(value, 3)


def cap_minimum(text):
    clean = text.replace("*", " ")
    if re.search(r"NOT\s+AUTHORI[ZS]ED|\bNA\b", clean):
        return {"na": True}
    m = CAP_MINIMUM.search(clean)
    if not m:
        return None
    out = {"alt": int(m["alt"]), "height": int(m["height"])}
    if m["vis"]:
        out["vis"] = cap_visibility(m["vis"])
    if m["rvr"]:
        out["rvr"] = int(m["rvr"]) * 100
    return out


def cap_minimums(words):
    """The CAP minimums table. Each cell reads altitude, (height) and visibility, spread across the cell; a
    cell is centred across the categories it covers, as on FAA plates."""
    header = phrase(words, "CATEGORY")
    if not header:
        return [], None
    line = [l for l in lines_of(words) if header in l][0]
    columns = []
    for w in sorted((w for w in line if w.x0 > header.x1), key=lambda w: w.x0):
        if len(columns) < len(CATEGORIES) and w.text == CATEGORIES[len(columns)]:
            columns.append((w.text, w.xc))
    if len(columns) < 2:
        return [], None
    pitch = (columns[-1][1] - columns[0][1]) / (len(columns) - 1)
    first_cell = columns[0][1] - pitch / 2 - 2
    bottom = max(w.y1 for w in words if w.text in ("150",) and w.x0 < header.x0) if any(
        w.text == "150" and w.x0 < header.x0 for w in words) else header.y1 + 80
    table = within(words, x0=header.x0 - 12, x1=columns[-1][1] + pitch / 2 + 4, y0=header.y1 + 1, y1=bottom + 4)
    labels = [w for w in table if w.x1 <= first_cell + 2]
    values = [w for w in table if w.x0 > first_cell - 2]
    rows = []
    for line in lines_of(labels):
        text = join(line)
        if rows and (text.startswith("(") or line[0].y0 - rows[-1]["y1"] < 2):
            rows[-1]["extra"].append(text)  # "(min. -26°C, max. 54°C)" under LNAV/VNAV
            rows[-1]["y1"] = max(w.y1 for w in line)
            continue
        rows.append({"label": text, "extra": [], "y0": min(w.y0 for w in line), "y1": max(w.y1 for w in line)})
    out = []
    for row in rows:
        mid = (row["y0"] + row["y1"]) / 2
        mine = [w for w in values if abs(w.yc - mid) < 9]
        cells, current = [], None
        for w in sorted(mine, key=lambda w: w.x0):
            t = w.text.rstrip("*")
            if re.fullmatch(r"\d{3,5}", t) or t == "NOT":
                current = {"words": [w]}
                cells.append(current)
            elif current is not None:
                current["words"].append(w)
        label = re.sub(r"^[A-Z]\s+(?=CIRCLING)", "", row["label"]).strip()  # the boxed "C" before CIRCLING
        entry = {"label": label}
        for extra in row["extra"]:
            m = re.search(r"min\.?\s*(-?\d+)\s*°C.*max\.?\s*(-?\d+)\s*°C", extra)
            if m:
                entry["temperature_limits_c"] = [int(m[1]), int(m[2])]
        if not cells:
            entry["condition"] = " ".join([label] + row["extra"])
            out.append(entry)
            continue
        texts = [" ".join(w.text for w in c["words"]) for c in cells]
        centres = [((c["words"][0].x0 + c["words"][-1].x1) / 2, t) for c, t in zip(cells, texts)]
        cats = assign_categories(centres, columns)
        entry["by_category"] = {}
        if cats:
            for names, t in zip(cats, texts):
                for name in names:
                    entry["by_category"][name] = cap_minimum(t)
        entry["text"] = texts
        out.append(entry)
    return out, [c for c, _ in columns]


def cap_frequencies(words, top, bottom):
    """The frequency boxes under the title: "TWR Waterloo – 126.0 118.55", names before a dash, numbers after."""
    box = [w for w in within(words, y0=top, y1=bottom)]
    dashes = [w for w in box if w.text in ("–", "-", "—")]
    out = []
    for d in sorted(dashes, key=lambda w: (round(w.yc), w.x0)):
        line = [w for w in box if abs(w.yc - d.yc) < 2.5]
        before = [w for w in line if w.x1 <= d.x0 + 1]
        name_words = []
        for w in sorted(before, key=lambda w: -w.x0):
            if frequency(w.text.rstrip("*")) or w.text in ("–", "-"):
                break
            name_words.insert(0, w)
        out.append({"name": " ".join(w.text for w in name_words), "dash": d, "x0": name_words[0].x0 if name_words
                    else d.x0, "freqs": []})
    for w in box:
        f = frequency(w.text.rstrip("*"))
        if not f:
            continue
        same = [c for c in out if abs(c["dash"].yc - w.yc) < 2.5 and c["dash"].x0 < w.x0]
        if same:
            owner = max(same, key=lambda c: c["dash"].x0)
        else:
            above = [c for c in out if c["dash"].yc < w.yc and c["x0"] - 10 <= w.x0]
            if not above:
                continue
            owner = min(above, key=lambda c: (w.yc - c["dash"].yc) + abs(c["dash"].x0 - w.x0) * 0.5)
        owner["freqs"].append(f)
    result = []
    for c in out:
        if not c["freqs"]:
            continue
        entry = {"name": c["name"], "freqs": c["freqs"]}
        if re.search(r"\bATF\b|UNICOM|\bTFC\b", c["name"]):
            entry["ctaf"] = True
        result.append(entry)
    return result


def cap_strip(words):
    """The second strip: safe altitude within 100 NM, the navaid, the final course, the glidepath or minimum
    altitude fix, and the landing distance."""
    safe = phrase(words, "SAFE", "ALT")
    if not safe:
        return {}
    line = [l for l in lines_of(words) if safe in l][0]
    labels = groups(line, 14)
    values = within(words, y0=safe.y1, y1=safe.y1 + 16)
    boxes = []
    for i, g in enumerate(labels):
        right = labels[i + 1][0].x0 - 6 if i + 1 < len(labels) else 1e9
        boxes.append((join(g), [w for w in values if g[0].x0 - 8 <= w.x0 < right]))
    out = {}
    for label, ws in boxes:
        texts = [w.text.rstrip("*") for w in sorted(ws, key=lambda w: (round(w.yc), w.x0))]
        joined = " ".join(texts)
        if label.startswith("SAFE"):
            m = re.search(r"\b(\d{3,5})\b", joined)
            if m:
                out["safe_altitude_100nm"] = int(m[1])
        elif label.startswith("APCH"):
            m = re.search(r"\b(\d{3})°", joined)
            if m:
                out["final_course"] = int(m[1])
        elif label.startswith("LDA"):
            m = re.search(r"\b(\d{3,5})\b", joined)
            if m:
                out["landing_distance"] = int(m[1])
        elif label.startswith(("GP", "MIN ALT", "FAF")):
            m = re.search(r"\b([A-Z]{5})\b\s*(\d{3,5})", joined) or re.search(r"\b([A-Z]{2,3})\b\s*(\d{3,5})", joined)
            if m:
                key = "glidepath_fix" if label.startswith("GP") else "minimum_altitude_fix"
                out[key] = {"fix": m[1], "alt": int(m[2])}
        else:  # the navaid box: "LOC ITX 109.7", "VOR YYZ 112.15", "WAAS Ch 80049 W08A", "NDB ..."
            out["nav_text"] = f"{label} {joined}".strip()
            f = next((frequency(t) for t in texts if frequency(t)), None)
            if f:
                out["nav_frequency"] = f
            m = re.search(r"WAAS\s+Ch\s+(\d{5})\s+(W\d{2}[A-Z])", out["nav_text"], re.I)
            if m:
                out["waas_channel"], out["approach_id"] = int(m[1]), m[2]
            elif re.match(r"(LOC|ILS|VOR|NDB|LDA|TACAN)", label):
                m = re.search(r"\b([A-Z]{2,3})\b", joined)
                if m:
                    out["nav_ident"] = m[1]
    return out


def cap_descent_angle(words):
    """The final's angle from the descent table beside the minimums: ft/min = knots x 101.27 x tan(angle)."""
    import math

    knots = phrase(words, "Knots")
    if not knots:
        return None
    pairs = []
    for line in lines_of(within(words, y0=knots.y1, y1=knots.y1 + 50, x1=knots.x0 + 45)):
        nums = [number(w.text) for w in line]
        if len(nums) >= 2 and nums[0] in (70, 80, 90, 100, 110, 120, 130, 140, 150, 160) and nums[1]:
            pairs.append((nums[0], nums[1]))
    if len(pairs) < 2:
        return None
    angles = [math.degrees(math.atan(fpm / (kt * 101.27))) for kt, fpm in pairs]
    return round(statistics.median(angles), 1)


NOTE_REQUIRED = re.compile(r"\b(GNSS|RADAR|DME|ADF|GPS|RNP|VOR|ILS|LOC|NDB)\b.*\bRequired\b", re.I)


def row_height(r):
    return statistics.median(w.y1 - w.y0 for w in r)


def cap_note_blocks(texts, used, top, bottom, vocab):
    """The notes: paragraphs set anywhere on the plan view and profile. A paragraph is lines that start at
    the same place, one under the other. It is a note when it reads as a sentence: three or more words, one
    of them a plain lower-case word, nearly all of them known. Map labels (names in capitals or Title Case)
    and the profile's altitudes and distances are not."""
    lines = []
    for r, t in texts:
        if id(r) in used or not t or not top < r[0].yc < bottom:
            continue
        for k in range(1, len(r)):  # a map label beside the line, past a gap no sentence has
            if r[k].x0 - r[k - 1].x1 > 7:
                r, t = r[:k], ocr_text(r[:k])
                break
        if not t:
            continue
        toks = t.split()
        alpha = [x for x in toks if re.search(r"[A-Za-z]{2}", x)]
        nums = [x for x in toks if re.fullmatch(r"[\d.,()°'/:-]+", x)]
        if not alpha or (len(nums) >= 3 and len(nums) > len(alpha)):
            continue
        lines.append((r, t))
    blocks = []
    for r, t in sorted(lines, key=lambda rt: (rt[0][0].yc, rt[0][0].x0)):
        h = row_height(r)
        for b in blocks:
            last = b[-1][0]
            if abs(r[0].x0 - b[0][0][0].x0) <= 6 and 0 < r[0].yc - last[0].yc <= 1.75 * max(h, row_height(last)):
                b.append((r, t))
                break
        else:
            blocks.append([(r, t)])
    notes = []
    for b in blocks:
        text = " ".join(t for _, t in b)
        alpha = [x for x in text.split() if re.search(r"[A-Za-z]{2}", x)]
        plain = [x for x in alpha if re.fullmatch(r"[a-z]{3,}[.,;:)]*", x) and capocr.ok(x, vocab)]
        known = [x for x in alpha if capocr.ok(x, vocab) or re.fullmatch(r"[A-Z]{2,5}[.,;:)]*", x)]
        bare = re.sub(r"\([^)]*\)?|\S*\d\S*", " ", text)  # a label such as "1860 (LNAV only) MDA" leaves nothing
        content = [x for x in re.findall(r"[a-z]{2,}", bare) if x not in ("and", "of", "the", "de", "du", "la")]
        sentence = len(alpha) >= 3 and plain and len(known) >= 0.6 * len(alpha) and \
            len(re.findall(r"[A-Za-z]{2,}", bare)) >= 2 and content
        if text.lstrip("({ ").upper().startswith("VGSI ANGLE"):  # the second half of the VGSI note, set apart
            sentence = True
        if sentence or NOTE_REQUIRED.search(text):
            title = box_title(b, texts)
            if title:  # a boxed procedure under its title: the title says when it applies
                b = [(b[0][0], f"{title}: {b[0][1]}")] + b[1:]
            notes.append((b[0][0][0].yc, b[0][0][0].x0, b))
    return [b for _, _, b in sorted(notes, key=lambda n: (n[0], n[1]))]


BOX_TITLE = re.compile(r"(MISSED\s+APCH|MISSED\s+APPROACH|COMM(?:UNICATIONS?)?\s+FAILURE|RADAR\s+FAILURE|"
                       r"LOST\s+COMM)[A-Z\s/]*")


def box_title(block, texts):
    """The capitals title set in the border of a box over this paragraph ("MISSED APCH DURING COMM
    FAILURE"), in plain case, or None."""
    first = block[0][0]
    h = row_height(first)
    for r, t in texts:
        yc = statistics.median((w.y0 + w.y1) / 2 for w in r)
        if not 0.5 * h < first[0].yc - yc < 2.6 * h:
            continue
        if r[-1].x1 < first[0].x0 or r[0].x0 > first[-1].x1:
            continue
        m = BOX_TITLE.search(t.replace("—", " ").replace("-", " "))
        if m and t.upper() == t:
            words = m[0].split()
            words = ["approach" if w == "APCH" else w.lower() for w in words]
            return " ".join(words).capitalize()
    return None


def cap_ocr_fields(rows, out, top, bottom, vocab):
    """What the CAP draws as outlines, from the merged OCR lines: missed approach, notes, TCH, elevations."""
    texts = [(r, ocr_text(r)) for r in rows]
    # The heading can share an OCR line with a navaid's label beside it ("IYM MISSED APPROACH"), so the
    # anchor is the word MISSED itself, and words left of its column are not the missed approach's.
    # A plate can print the words twice (a speed box "MISSED APPROACH SPEED"): the heading is the one whose
    # text under it says what to do.
    starts = [(r, t, r[i]) for r, t in texts for i in range(len(r) - 1)
              if r[i].text.upper() == "MISSED" and r[i + 1].text.upper().startswith("APPROACH")]
    best = None
    for start in starts:
        body, used_here = cap_missed_body(texts, start[2])
        joined = " ".join(body)
        score = (bool(re.search(r"\b(climb|climbing|direct|hdg|track|turn|intercept)\b", joined, re.I)), len(joined))
        if best is None or score > best[0]:
            best = (score, start, body, used_here)
    used = set()
    if best:
        _, start, body, used_here = best
        used |= used_here
        if body:
            text = ocr_fix(" ".join(body))
            text = re.sub(r"^\S\s+(?=[A-Z])", "", text)  # a symbol at the box's edge
            text = re.sub(r"(?<=[A-Za-z.,°]) \d (?=[A-Za-z])", " ", text)  # a holding symbol's digit
            out["missed_approach"] = text
        used.add(id(start[0]))
    _cap_ocr_rest(texts, used, out, top, bottom, vocab)


def cap_missed_body(texts, anchor):
    """The lines of the missed approach under its heading (anchor: the word MISSED): (lines, ids used)."""
    used = set()
    # The text is set flush left under its heading; fix names and altitudes of the profile around it are
    # not, so a line belongs to it only if it starts where the heading starts.
    body, last = [], anchor.y1
    for whole, _ in sorted(texts, key=lambda rt: rt[0][0].yc):
        r = [w for w in whole if w.x0 >= anchor.x0 - 6]
        for k in range(1, len(r)):  # a label of the profile beside the line, past a gap no sentence has
            if r[k].x0 - r[k - 1].x1 > 7:
                r = r[:k]
                break
        # The profile's station label ("YMO" over VOR) can sit closer than that gap. In the text a navaid's
        # kind always follows its ident, so one at the end of a line after anything else is the label.
        while (len(r) >= 2 and re.fullmatch(r"(VOR|NDB)[.,]?", r[-1].text)
               and not re.fullmatch(r"[\"“”'(]*[A-Z]{2,3}[\"“”')]*", r[-2].text)):
            r = r[:-1]
        t = ocr_text(r)
        if not r or r[0].yc <= anchor.yc + 1 or not -5 <= r[0].x0 - anchor.x0 <= (18 if body else 5) or not t:
            continue
        if r[0].y0 - last > 10 or re.match(r"(ELEV|TDZE|TCH)\b", t):
            break
        same = [s for s, st in texts if s is not whole and abs(s[0].yc - r[0].yc) < 3 and 0 < s[0].x0 - r[-1].x1 < 7]
        body.append(" ".join([t] + [ocr_text(s) for s in same]))
        used.add(id(whole))
        used.update(id(s) for s in same)
        last = r[-1].y1
    return body, used


def _cap_ocr_rest(texts, used, out, top, bottom, vocab):
    """cap_ocr_fields after the missed approach: elevations, TCH, the glidepath angle and the notes."""
    joined = " \n ".join(t for _, t in texts)
    for key, pattern in (("tch", r"\bTCH\s+(\d{2,3})"), ("airport_elevation", r"\bELEV\s+(\d{1,5})"),
                         ("tdze", r"\bT\s?DZE\s+(\d{1,5})")):
        m = re.search(pattern, joined)
        if m:
            out[key] = int(m[1])
    m = re.search(r"\((\d\.\d{1,2})[0o°]?\s*APCH PATH\)|\bGP\s+(\d\.\d{1,2})[0o°]?", joined)
    if m:
        angle = float(m[1] or m[2])
        if 2.0 <= angle <= 6.0:
            out["glidepath_angle"] = angle  # printed on the chart: better than the angle the descent table gives
    blocks = cap_note_blocks(texts, used, top, bottom, vocab)
    joined_blocks = []
    for b in blocks:
        # A map label caught inside a note: Title-case words only, and not set flush with the note's lines.
        # A line of names that is flush ("Falls Intl-Einarson Field (KINL)") is the note's own.
        b = [(r, t) for k, (r, t) in enumerate(b)
             if not (0 < k < len(b) - 1 and re.search(r"\b[A-Z][a-z]+\b", t) and not re.search(r"\b[a-z]{2,}\b", t)
                     and abs(r[0].x0 - b[0][0][0].x0) > 2)]
        if joined_blocks:
            last = joined_blocks[-1]
            lr = last[-1][0]
            if not last[-1][1].rstrip().endswith((".", ")")) and re.match(r"[a-z]", b[0][1]) and \
                    abs(b[0][0][0].x0 - last[0][0][0].x0) <= 8 and 0 < b[0][0][0].yc - lr[0].yc <= 3.2 * row_height(lr):
                joined_blocks[-1] = last + b
                continue
        joined_blocks.append(b)
    note_texts = []
    for b in joined_blocks:
        text = ocr_fix(" ".join(t for _, t in b))
        if text.startswith("(VGSI") and note_texts and "coincident" in note_texts[-1] and "VGSI angle" not in note_texts[-1]:
            note_texts[-1] = note_texts[-1].rstrip(".") + " " + text
        else:
            note_texts.append(text)
    if note_texts:
        out["notes"] = [n if n.endswith(".") else n + "." for n in note_texts]
    found = [t for _, t in texts if re.search(r"\b(GNSS|DME|ADF|RADAR|GPS)\s+Requi?r?e?d\b", ocr_fix(t), re.I)]
    if found:
        out["ocr_requirements"] = sorted({ocr_fix(t) for t in found})


def cap_plate(page, ocr_read_of_page, vocab):
    """Everything the panel shows about one NAV CANADA approach page."""
    words = [w for w in read_page(page) if w.text != "*"]
    for w in words:
        w.text = w.text.rstrip("*") or w.text
    out = {"source_quality": "text+ocr"}
    title = phrase(words, "SAFE", "ALT")
    top = 46
    out.update(cap_strip(words))
    if title:
        out["frequencies"] = cap_frequencies(words, top, title.y0 - 2)
    # "VAR 0°" has no side: the pattern must take it without one, or the reference point goes unread too.
    m = re.search(r"(\d{6}[NS])\s+(\d{7}[EW])\s+VAR\s+(\d{1,2})°([EW]?)", " ".join(w.text for w in words))
    if m and (m[4] or int(m[3]) == 0):
        out["reference_point"] = [m[1], m[2]]
        out["variation"] = int(m[3]) * (-1 if m[4] == "W" else 1)
    out["minimums"], out["categories"] = cap_minimums(words)
    angle = cap_descent_angle(words)
    if angle:
        out["glidepath_angle"] = angle
    header = phrase(words, "CATEGORY")
    rows = ocr_read_of_page[0] if ocr_read_of_page else []
    cap_ocr_fields(rows, out, (title.y1 + 14) if title else 105, header.y0 if header else 470, vocab)
    m = re.search(r"\bEFF\s+(\d{1,2}\s+[A-Z]{3}\s+\d{2})\b", " ".join(w.text for w in words))
    if m:
        out["amendment_date"] = m[1]
    return out


def cap_vocabulary(folder, manifest, log):
    """Words known to be spelled right: the CAP's own text layer (every page of every volume on disk) and the
    FAA plates' notes and missed approaches, which are text."""
    import fitz

    vocab = capocr.Vocabulary()
    for file in sorted({c["file"] for c in manifest["plates"]}):
        if (folder / file).exists():
            with fitz.open(folder / file) as document:
                for page in document:
                    vocab.add_text(page.get_text())
    for cycle in cycles_on_disk("faa"):
        if not output_path("faa", cycle).exists():
            continue
        for r in read_json(output_path("faa", cycle))["approaches"]:
            vocab.add_text(r.get("missed_approach"))
            notes = r.get("notes")
            for n in [notes] if isinstance(notes, str) else notes or []:
                vocab.add_text(n)
    log(f"  vocabulary: {len(vocab.counts):,} words")
    return vocab


def cap_records(cycle, airports, log):
    """One record per NAV CANADA approach chart of the edition."""
    import fitz

    folder = plates / "nav-canada" / cycle
    manifest = read_json(folder / "manifest.json")
    charts = [c for c in manifest["plates"] if c["chart_type"] == "approach"
              and (not airports or c["icao"] in airports)]
    vocab = cap_vocabulary(folder, manifest, log)
    capocr.load_aerodromes(root / ".build" / "assets" / "ourairports" / "airports.csv")
    if not capocr.NAVAIDS:
        capocr.load_navaids(root / ".build" / "assets" / "ourairports" / "navaids.csv")
    agreed_pages = {}
    by_file = {}
    for c in charts:
        by_file.setdefault(c["file"], []).append(c)
    records, by_key = [], {}
    for file, entries in by_file.items():
        path = folder / file
        if not path.exists():
            log(f"  {file}: missing")
            continue
        sha = entries[0]["sha256"]
        pages = sorted({c["page"] for c in entries})
        with fitz.open(path) as document:
            layers = {p: document[p - 1].get_text() for p in pages}
        ocr = ocr_read(path, sha, pages, vocab, layers, log)
        for p, (_rows, _known, agreed) in ocr.items():
            for w in agreed:
                agreed_pages.setdefault(w.lower(), set()).add((file, p))
        with fitz.open(path) as document:
            for chart in sorted(entries, key=lambda c: c["page"]):
                try:
                    read = cap_plate(document[chart["page"] - 1], ocr.get(chart["page"]), vocab)
                except Exception as error:  # noqa: BLE001 - one unreadable page is reported, not fatal
                    log(f"  {chart['chart_id']} page {chart['page']}: unreadable ({error})")
                    continue
                idents = ocr[chart["page"]][1] if chart["page"] in ocr else set()
                key = (chart["icao"], chart["procedure"])
                if chart.get("continuation") and key in by_key:
                    base = by_key[key]
                    base["pages"].append(chart["page"])
                    base["_idents"] |= idents
                    for field, value in read.items():
                        if value and not base.get(field):
                            base[field] = value
                    continue
                record = {"source": "nav-canada", "icao": chart["icao"], "faa": None, "airport": chart.get("airport"),
                          "name": chart["procedure"], "kind": approach_kind(chart["procedure"]),
                          "runways": chart.get("runways") or [], "files": [file], "pages": [chart["page"]],
                          "chart_id": chart.get("chart_id"), "_idents": set(idents), **read}
                by_key[key] = record
                records.append(record)
        # The glidepath angle along the profile's slope, where the page's reading missed it.
        unread = sorted({r["pages"][0] for r in records if r["files"] == [file] and not r.get("glidepath_angle")
                         and r["kind"] == "instrument" and r.get("glidepath_fix")})
        if unread:
            for p, angle in ocr_slope_angles(path, sha, unread, log).items():
                for r in records:
                    if r["files"] == [file] and r["pages"][0] == p:
                        r["glidepath_angle"] = angle
    # A word every reading agreed on, on two pages or more, is a word: "shuttle", "Edenvale". Not when it is
    # one letter off a word the vocabulary has: that is the same misreading made twice ("remte").
    def new_word(w):
        return len(w) >= 4 and re.fullmatch(r"[A-Za-z][a-z]+", w) and w not in vocab and not vocab.near(w)
    agreed_words = {w for w, where in agreed_pages.items() if len(where) >= 2 and new_word(w)}
    known = {}
    for r in records:
        idents = {i for i in r.pop("_idents") if not re.fullmatch(r"[A-Za-z][a-z]+", i) or new_word(i)} | \
            {w for w in agreed_words} | {w.capitalize() for w in agreed_words}
        known[id(r)] = idents
        for key in ("missed_approach",):
            if r.get(key):
                r[key] = " ".join(capocr.correct_token(w, vocab, idents) for w in r[key].split())
        if r.get("notes"):
            r["notes"] = [" ".join(capocr.correct_token(w, vocab, idents) for w in n.split()) for n in r["notes"]]
        r["minimums"] = tidy_minimums_cap(r.get("minimums"))
        if r.get("missed_approach"):
            r["missed_approach"] = capocr.trim_tail(cap_idents(r["missed_approach"], r.get("nav_ident")), vocab, idents)
        if r.get("notes"):
            r["notes"] = [capocr.trim_tail(cap_idents(n, r.get("nav_ident")), vocab, idents) for n in r["notes"]]
    # The same note on an aerodrome's other plates votes on a word in doubt.
    by_airport = {}
    for r in records:
        for i, n in enumerate(r.get("notes") or []):
            by_airport.setdefault(r["icao"], []).append(((id(r), i), n))
    owners = {id(r): r for r in records}
    for texts in by_airport.values():
        idents_of = {key: known[key[0]] for key, _ in texts}
        for (rid, i), text in capocr.vote_across(texts, vocab, idents_of).items():
            owners[rid]["notes"][i] = text
    # A word read the same, letter for letter, in the notes of three or more plates read apart is a word:
    # "Pioneer", "Intl-Einarson". Figures are not taken this way.
    pages_of = {}
    for r in records:
        for n in r.get("notes") or []:
            for w in set(n.split()):
                core = capocr.split_token(w)[1]
                if re.fullmatch(r"[A-Za-z][A-Za-z./-]*[A-Za-z.]", core) and not core.isupper() and \
                        not (core.isalpha() and (core in vocab or vocab.near(core))):
                    pages_of.setdefault(core, set()).add(r["pages"][0])
    for core, where in pages_of.items():
        if len(where) >= 2:
            for k in known:
                known[k] = known[k] | {core}
    # How many plates of each aerodrome print each ident in their missed approach or notes.
    ident_counts = {}
    for r in records:
        seen = set()
        for text in [r.get("missed_approach") or ""] + list(r.get("notes") or []):
            seen |= set(IDENT_TOKEN.findall(text))
        for t in seen:
            ident_counts.setdefault(r["icao"], {}).setdefault(t, 0)
            ident_counts[r["icao"]][t] += 1
    for r in records:
        idents = known[id(r)]
        doubts = {}
        if r.get("missed_approach"):
            d = capocr.text_doubts(r["missed_approach"], vocab, idents, missed=True)
            if d:
                doubts["missed_approach"] = d
        for i, n in enumerate(r.get("notes") or []):
            d = capocr.text_doubts(n, vocab, idents)
            if d:
                doubts[f"notes.{i}"] = d
        for field, words in near_idents(r, ident_counts.get(r["icao"], {})).items():
            doubts[field] = (doubts.get(field) or []) + words
        if doubts:
            r["ocr_doubts"] = doubts
        notes_text = " ".join(r.get("notes") or [])
        r["equipment"] = equipment(r["name"], notes_text, r.get("missed_approach"), r.get("minimums"))
        if r.get("ocr_requirements"):  # printed beside a segment in the plan view, such as a transition
            r["equipment"]["segment_needs"] = r.pop("ocr_requirements")
        if r["kind"] == "instrument" and r["equipment"].get("authorization_required"):
            r["kind"] = "special"
    return records, manifest


IDENT_TOKEN = re.compile(r"\b[A-Z]{3,5}\b")
# Capitals on the plates that are words, not idents: "RNAV" is not "LNAV" misread.
NOT_IDENT_WORDS = {"AGL", "ASL", "MSL", "VFR", "IFR", "VOR", "NDB", "DME", "ILS", "LOC", "RNAV", "VNAV", "LNAV", "LPV",
                   "RNP", "GNSS", "GPS", "RWY", "ATC", "AWOS", "ATIS", "STAR", "STARS", "SID", "CAT", "MAP", "FAF",
                   "IAF", "RADAR", "LEFT", "RIGHT", "EOR", "TCH", "VGSI", "MDA", "NOTAM", "CTAF", "ARCAL", "HAT",
                   "ONLY", "NOT", "AND", "THEN", "CCW", "TACAN", "PAPI", "APAPI", "VASIS", "LDA", "SDF", "UNICOM"}


def one_edit(a, b):
    """Whether b is a with one letter dropped, added or changed."""
    if a == b or abs(len(a) - len(b)) > 1:
        return False
    if len(a) == len(b):
        return sum(x != y for x, y in zip(a, b)) == 1
    short, long_ = (a, b) if len(a) < len(b) else (b, a)
    return any(long_[:i] + long_[i + 1:] == short for i in range(len(long_)))


def near_idents(record, counts):
    """Idents one letter off an ident the aerodrome's other plates print more often: "direct to KDOT" where
    four plates say IKDOT. A misread that the plate's own plan view repeats passes every other check."""
    out = {}
    fields = [("missed_approach", record.get("missed_approach") or "")] + \
        [(f"notes.{i}", n) for i, n in enumerate(record.get("notes") or [])]
    for field, text in fields:
        for t in set(IDENT_TOKEN.findall(text)) - NOT_IDENT_WORDS:
            mine = counts.get(t, 0)
            # An airport's ICAO code beside its navaid's ident ("KINL", "INL") is no misreading.
            if any(n >= 3 and n >= 2 * mine and one_edit(t, u) and u not in NOT_IDENT_WORDS and
                   not (len(u) == 4 and u[0] in "CKP" and u[1:] == t) for u, n in counts.items()):
                out.setdefault(field, []).append(f"[ident] {t}")
    return out


IDENT_NEAR_NAVAID = re.compile(r"""["'|]*\b([A-Z]{2,8})\b["'|]*(?=\s+(?:VOR|NDB|DME|LOC|R-\d|\())""")
OCR_JUNK = set("IJl|'\"")


def ident_like(core, known):
    """Whether an OCR'd token is the known ident with quote marks read as letters: at most one wrong letter,
    and anything else in it of the shapes quotes take (I, J, l)."""
    from difflib import SequenceMatcher
    blocks = SequenceMatcher(None, core, known).get_matching_blocks()
    matched = sum(b.size for b in blocks)
    if matched < len(known) - 1:
        return False
    kept = {i for b in blocks for i in range(b.a, b.a + b.size)}
    extra = [c for i, c in enumerate(core) if i not in kept]
    return sum(c not in OCR_JUNK for c in extra) <= (1 if matched == len(known) - 1 else 0) and len(core) <= len(known) + 5


def cap_idents(text, known):
    """The CAP prints a navaid's ident in quotes beside its symbol; OCR reads the quotes as I, J, ' or ".
    An ident next to VOR/NDB/DME or a radial is cleaned, and matched to the plate's own navaid where it is
    that ident with a letter misread."""
    def clean(m):
        core = m[1]
        if known and core != known and ident_like(core, known):
            return known
        if len(core) > 3 and re.match(r"I+Y", core):
            core = core.lstrip("I")
        if len(core) > 3 and core.endswith("I") and m[0].startswith(("'", '"')):
            core = core.rstrip("I")
        return core
    text = IDENT_NEAR_NAVAID.sub(clean, text)
    text = re.sub(r"(?<=[A-Z])'(?=[A-Z])", "", text)  # a speck inside a fix name
    text = re.sub(r"\b(track|trk|hdg|heading)\s+(\d{3})\s+0\b", r"\1 \2°", text)  # degree sign read as " 0"
    text = re.sub(r"\b(R-\d{3})\s+0\b", r"\1", text)  # a degree sign after a radial
    text = re.sub(r"\b(OBD|INBD|intercept)\s+([\"']?[A-Z]{3}[\"']?)\s+A-(\d{3})\b", r"\1 \2 R-\3", text)  # R read as A
    text = re.sub(r"[\"'](Y[A-Z]{2})[\"']", r"\1", text)
    text = re.sub(r"\s+(?:ELEV|TDZE)\s+\d+.*$", "", text)  # the profile's elevation box beside the last line
    text = re.sub(r"\s[a-z](?=\s[A-Z]{3,})", "", text)  # a speck before a fix name
    text = text.replace("d rect", "direct").replace("VGSI Angle 3.000 TCH", "VGSI Angle 3.00°/TCH")
    text = re.sub(r"\s*,\s*\.", ".", text)
    # Specks after the last word: a lone letter or digit, a quoted ident from a symbol beside the text.
    return re.sub(r"(?:\s+(?:[A-Za-z]|\d{1,2}|['\"][A-Z]{2,4}))+$", "", text)


def tidy_minimums_cap(rows):
    out = []
    for row in rows or []:
        entry = {k: v for k, v in row.items() if k not in ("text",)}
        if row.get("by_category"):
            label = row["label"].upper()
            entry["kind"] = "DA" if re.match(r"(ILS|LPV|LNAV/VNAV|RNP|GLS|PAR)", label) else "MDA"
        elif not row.get("condition"):
            entry["unread"] = row.get("text")
        out.append(entry)
    return out


# -------------------------------------------------------------------------------------------- commands


def cycles_on_disk(source):
    folder = plates / source
    if not folder.exists():
        return []
    return sorted(p.name for p in folder.iterdir() if p.is_dir() and re.fullmatch(r"\d{4}", p.name)
                  and (p / "manifest.json").exists())


def latest_cycle(source):
    folder = plates / source
    if not folder.exists():
        return None
    cycles = sorted(p.name for p in folder.iterdir() if p.is_dir() and re.fullmatch(r"\d{4}", p.name)
                    and (p / "manifest.json").exists())
    return cycles[-1] if cycles else None


def output_path(source, cycle):
    return plates / "approaches" / source / cycle / "approaches.json"


def coverage(records):
    """How much of each field was read, over the instrument approaches: the number to watch when the reader changes."""
    instrument = [r for r in records if r["kind"] == "instrument"]
    fields = ("final_course", "missed_approach", "minimums", "frequencies", "tdze", "airport_elevation",
              "nav_frequency", "glidepath_angle", "notes")
    counts = {f: sum(1 for r in instrument if r.get(f)) for f in fields}
    unread = sum(1 for r in instrument for m in r.get("minimums") or [] if m.get("unread"))
    return {"plates": len(records), "instrument": len(instrument), "with": counts, "unread_minimum_rows": unread,
            "kinds": {k: sum(1 for r in records if r["kind"] == k) for k in ("instrument", "special", "visual")}}


def airport_of(record):
    return {record.get("icao"), record.get("faa")} - {None}


def extract(source, cycle, airports, log):
    cycle = cycle or latest_cycle(source)
    if not cycle:
        log(f"{source}: no cycle on disk; run plates.py first")
        return None
    started = time.time()
    build = faa_records if source == "faa" else cap_records
    records, manifest = build(cycle, airports, log)
    selection = sorted(airports) if airports else "all on disk"
    path = output_path(source, cycle)
    if airports and path.exists():  # a partial run replaces its airports and keeps the rest
        old = read_json(path)
        if old.get("format") == FORMAT:
            records = [r for r in old["approaches"] if not airport_of(r) & airports] + records
            selection = "all on disk" if old.get("selection") == "all on disk" else \
                sorted(set(old.get("selection") or []) | airports)
    result = {"format": FORMAT, "source": source, "cycle": cycle,
              "edition": manifest.get("edition") or manifest.get("cycle"),
              "effective": manifest.get("effective"), "expires": manifest.get("expires"),
              "written": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
              "selection": selection, "summary": coverage(records), "approaches": records}
    write_json(path, result)
    s = result["summary"]
    log(f"{source} {cycle}: {s['plates']} plates ({s['instrument']} instrument) in {time.time() - started:.1f} s"
        f" -> {path.relative_to(root).as_posix()}")
    log("  read: " + ", ".join(f"{k} {v}/{s['instrument']}" for k, v in s["with"].items())
        + f"; unread minimum rows {s['unread_minimum_rows']}")
    return result


def fmt_minimum(value):
    if not value:
        return "-"
    if value.get("na"):
        return "NA"
    if value.get("rvr"):
        vis = f"RVR{value['rvr']}"
    else:
        vis = value.get("vis")
        vis = f"{vis:g}" if isinstance(vis, (int, float)) else (vis or "")
    return f"{value.get('alt')}/{vis}" + (f"({value['height']})" if value.get("height") else "")


def describe(record):
    """A plate as the panel would brief it, in plain text: for checking what was read."""
    lines = [f"{record.get('icao') or record.get('faa')}  {record['name']}  [{record['kind']}]"]
    strip = []
    nav = " ".join(str(record.get(k)) for k in ("nav_text", "nav_frequency", "nav_ident") if record.get(k))
    if nav:
        strip.append(nav)
    if record.get("waas_channel"):
        strip.append(f"WAAS ch {record['waas_channel']} {record.get('approach_id') or ''}".strip())
    for label, key in (("CRS", "final_course"), ("LDG", "landing_distance"), ("TDZE", "tdze"),
                       ("ELEV", "airport_elevation"), ("MSA", "safe_altitude_100nm"),
                       ("GP", "glidepath_angle"), ("TCH", "tch")):
        if record.get(key) is not None:
            strip.append(f"{label} {record[key]}")
    for key in ("glidepath_fix", "minimum_altitude_fix"):
        if record.get(key):
            strip.append(f"{key.split('_')[0].upper()} {record[key]['fix']} {record[key]['alt']}")
    lines.append("  " + " | ".join(strip))
    for f in record.get("frequencies") or []:
        lines.append(f"  {f['name']:<24} {' '.join(str(x) for x in f['freqs'])}"
                     + ("  CTAF" if f.get("ctaf") else "") + ("  part-time" if f.get("part_time") else ""))
    for m in record.get("minimums") or []:
        if m.get("unread"):
            lines.append(f"  MIN ?   {m['unread']}")
        elif m.get("condition"):
            lines.append(f"  MIN     {m['condition']}")
        else:
            cats = "  ".join(f"{c}:{fmt_minimum(v)}" for c, v in (m.get("by_category") or {}).items())
            lines.append(f"  MIN {m.get('kind', ''):<3} {m.get('label', ''):<20} {cats}")
    if record.get("missed_approach"):
        lines.append(f"  MISSED  {record['missed_approach']}")
    eq = record.get("equipment") or {}
    extra = []
    if eq.get("climb_gradients"):
        extra.append(f"climb {eq['climb_gradients']}")
    if eq.get("authorization_required"):
        extra.append("AUTHORIZATION REQUIRED")
    if eq.get("segment_needs"):
        extra.append(f"segments {eq['segment_needs']}")
    if eq.get("needs") or extra:
        lines.append(f"  NEEDS   {', '.join(eq.get('needs') or []) or '-'}" + "".join(f"; {x}" for x in extra))
    for icon in ("takeoff_minimums_nonstandard", "alternate_minimums", "cold_temperature_limit_c"):
        if record.get(icon):
            lines.append(f"  {icon}: {record[icon]}")
    notes = record.get("notes")
    for note in [notes] if isinstance(notes, str) else notes or []:
        lines.append(f"  NOTES   {note}")
    return "\n".join(lines)


def audit(cycle=None):
    """Every NAV CANADA field that still has a word in doubt, and the count. pack.py leaves those sentences
    out, so this is the list of what the panel does not show."""
    cycle = cycle or next((c for c in reversed(cycles_on_disk("nav-canada"))
                           if output_path("nav-canada", c).exists()), None)
    if not cycle:
        say("no NAV CANADA approaches.json; run extract first")
        return 1
    records = read_json(output_path("nav-canada", cycle))["approaches"]
    fields = 0
    for r in records:
        for field, words in (r.get("ocr_doubts") or {}).items():
            fields += 1
            text = r.get(field) if "." not in field else r["notes"][int(field.split(".")[1])]
            say(f"{r['icao']} {r['name']} p{r['pages'][0]} {field}: {words}\n    {text}")
    texts = sum(1 for r in records if r.get("missed_approach")) + sum(len(r.get("notes") or []) for r in records)
    say(f"{fields} of {texts} OCR'd texts have a word in doubt, over {len(records)} plates")
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(description="Mine approach data from the plates on disk.")
    sub = parser.add_subparsers(dest="command", required=True)
    e = sub.add_parser("extract", help="read the plates and write approaches.json")
    e.add_argument("--source", choices=("faa", "nav-canada", "all"), default="all")
    e.add_argument("--cycle", help="cycle folder, such as 2612; default the newest on disk for each source")
    e.add_argument("--airports", help="comma-separated identifiers, ICAO or FAA")
    s = sub.add_parser("show", help="brief one airport's approaches from approaches.json")
    s.add_argument("airport")
    s.add_argument("match", nargs="?", help="only plates whose name contains this")
    s.add_argument("--source", choices=("faa", "nav-canada", "all"), default="all")
    s.add_argument("--json", action="store_true", help="print the records as they are stored")
    a = sub.add_parser("audit", help="list every OCR'd field with a word that does not check out")
    a.add_argument("--cycle", help="cycle folder; default the newest with an approaches.json")
    args = parser.parse_args(argv)
    source = getattr(args, "source", "all")
    sources = ("faa", "nav-canada") if source == "all" else (source,)

    if args.command == "extract":
        airports = {a.strip().upper() for a in args.airports.split(",")} if args.airports else None
        for source in sources:
            for cycle in [args.cycle] if args.cycle else cycles_on_disk(source) or [None]:
                extract(source, cycle, airports, say)
        return 0

    if args.command == "audit":
        return audit(args.cycle)

    found = 0
    for source in sources:
        # The newest cycle that has this airport: a next-cycle sync may hold only a few airports.
        records = []
        for cycle in reversed(cycles_on_disk(source)):
            path = output_path(source, cycle)
            if path.exists():
                records = [r for r in read_json(path)["approaches"] if args.airport.upper() in airport_of(r)]
                if records:
                    break
        for r in records:
            if args.airport.upper() not in airport_of(r):
                continue
            if args.match and args.match.upper() not in r["name"].upper():
                continue
            found += 1
            print(json.dumps(r, ensure_ascii=False, indent=1) if args.json else describe(r) + "\n")
    if not found:
        say(f"nothing for {args.airport}; run extract first")
    return 0 if found else 1


if __name__ == "__main__":
    sys.exit(main())
