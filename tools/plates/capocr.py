"""Reading the parts of a Canada Air Pilot plate that are drawn as outlines: the notes and the missed approach.

One OCR reading of a chart is not good enough to show a pilot. A word on a busy map is misread in one
rendering and read right in another, and a line can be missed outright. So each page is read three times,
at 300, 450 and 600 dpi, and the readings are merged word by word:

1. Lines from the three readings that sit at the same place are one line. The reading of it with the most
   words that check out is the anchor.
2. Each word of the anchor is voted on by the words the other readings put at the same place on the page.
   A word that checks out gets a bonus, so a known word beats a misreading of it.
3. A line that still has a word that does not check out is cut out of the page, rendered at 900 dpi on its
   own and read again. That reading votes too.
4. What still does not check out is corrected where the correction is certain: the usual OCR confusions
   (l for I, O for 0, rn for m), one letter off a known word with no other word as close, and a fix name
   one letter off a fix printed on the same plate.

A word checks out if it is in the vocabulary (every word of the CAP's own text layer and of the FAA plates'
notes and missed approaches, which are text, plus common English), if it has the form of a number,
course, radial, runway or measure, or if it is a fix or navaid printed on the same plate. A plain word that
three or more readings agree on letter for letter is kept even if it is in no list: place names.

What is left is a doubt. approaches.py records the doubts of each field, and pack.py leaves out any
sentence that has one. The audit command lists them.
"""
import re
import statistics
from collections import Counter

PASSES = (300, 450, 600)
ZOOM_DPI = 900
WEIGHTS = {300: 1.0, 450: 1.1, 600: 1.0, ZOOM_DPI: 1.6}

# Common English the plates' own text might not hold: short words and the words of sentences.
BASE_WORDS = """
a an the and or of to in on at by for from with within without into onto over under above below between
not no nor if then than when while until unless except only also as be is are was were been being it its
this that these those there their which who whom whose what where any all each both either neither some
one two three four five six seven eight nine ten twelve fifteen twenty thirty forty fifty hundred thousand
first second third may must shall should will would can could do does done use used using via per
after before during prior following follow further other others same such very more most less least
north south east west northeast northwest southeast southwest left right straight ahead again back up
down out off near far around along across through toward towards beyond outside inside
angle angles overlap overlaps overlapping extensive appearance similar reliable eye wheel bi directional
blasting stack stacks strobe lighted glider gliders soaring parachute hospital hosp district centre center
""".split()

# Shapes that check out without a vocabulary.
SHAPES = [re.compile(p) for p in (
    r"\d{1,5}",                       # altitudes, distances, counts
    r"\d{1,3}(?:\.\d{1,3})?",         # 3.0, 110.5
    r"\d{1,5}(?:,\d{3})+",            # 1,500
    r"\d{3}°",                        # courses
    r"\d{1,2}(?:\.\d{1,2})?°",        # angles: 3.00°, within 25° either side
    r"-?\d{1,2}°C",                   # temperatures
    r"R-\d{3}°?",                     # radials
    r"\d{1,2}[LRC]",                  # runway 15L
    r"\d+(?:\.\d+)?(?:ft|NM|nm|kt|KT|DME|SM|M|m|%|')",  # 22ft, 3.0NM, 1495'
    r"\d{1,2}(?:st|nd|rd|th)",
    r"\d{1,2}[A-Z]{1,2}\d{1,2}",      # station names such as 3G7
    r"W\d{2}[A-Z]",                   # WAAS approach ids
    r"\d{5}",                         # WAAS channels
    r"\d{3,4}Z", r"\d{3,4}-\d{3,4}Z?",  # times
    r"\d{3}-\d{3}-\d{4}",             # telephone numbers
    r"\d{2}[LRC]?/\d{2}[LRC]?",       # a runway by both ends, 05/23
    r"[A-Z]{2,5}\((?:IF|IAF|FAF|MAP|FAWP|MAWP)\)?",  # IWP(IF)
    r"CY[ARD]\d{3}[A-Z]?",            # Canadian class F airspace, CYA529
)]
PUNCT_TOKENS = {"-", "–", "—", "/", "&", "+", "=", "%"}
# Aerodrome codes ("Procedure overlaps Edenvale (CNV8) procedures"): load_aerodromes() fills it.
AERODROMES = set()


def load_aerodromes(airports_csv):
    """Every ICAO and Canadian aerodrome code in OurAirports' airports.csv."""
    import csv

    with open(airports_csv, encoding="utf-8", newline="") as f:
        for row in csv.DictReader(f):
            for key in ("ident", "gps_code", "icao_code", "local_code"):
                code = (row.get(key) or "").strip()
                if len(code) == 4 and code.isalnum() and code.isupper():
                    AERODROMES.add(code)


CONFUSIONS = (("l", "I"), ("I", "l"), ("1", "l"), ("l", "1"), ("1", "I"), ("I", "1"), ("0", "O"), ("O", "0"),
              ("o", "0"), ("0", "o"), ("rn", "m"), ("m", "rn"), ("vv", "w"), ("cl", "d"), ("5", "S"), ("S", "5"),
              ("8", "B"), ("B", "8"), ("2", "Z"), ("Z", "2"), ("6", "G"), ("G", "6"), ("i", "l"), ("l", "i"),
              ("|", "l"), ("|", "I"), ("!", "l"), ("}", "3"), ("]", "J"), ("u", "v"), ("v", "u"), ("ii", "u"),
              ("li", "h"), ("lt", "h"), ("°", "o"), ("Ii", "h"), ("fl", "f"), ("tl", "d"), ("CJ", "U"), ("IJ", "U"), ("{", "("), ("q", "g"),
              ("ff", "tr"), ("_", ""))
STRIP = re.compile(r"^([(\[\"'‘’“”]*)(.*?)([)\]\"'‘’“”.,;:!?]*)$")


def split_token(token):
    """(leading punctuation, core, trailing punctuation)."""
    m = STRIP.match(token)
    return m[1], m[2], m[3]


class Vocabulary:
    """Words known to be spelled right, from text that is text: the CAP's text layer, the FAA plates'.
    Words set in capitals are counted apart: a short word in capitals on a plate is an ident or an acronym,
    and checks out only as one the text has in capitals too (VOR, LNAV, ATC), not because a roman page
    number or a word in lower case has the same letters."""

    def __init__(self):
        self.counts = Counter(BASE_WORDS)
        self.upper = Counter()
        self._by_length = None

    def add_text(self, text, weight=1):
        for w in re.findall(r"[A-Za-z]+", text or ""):
            self.counts[w.lower()] += weight
            if len(w) >= 2 and w.isupper():
                self.upper[w] += weight
        self._by_length = None

    def __contains__(self, word):
        return word.lower() in self.counts

    def knows(self, word):
        """A word as written: a short one in capitals must be known in capitals."""
        if word.isupper() and len(word) <= 3:
            return self.upper[word] >= 2
        if len(word) == 1:
            return word in ("a", "A")
        return word.lower() in self.counts

    def near(self, word):
        """Known words one edit from `word` (substitution, insertion or deletion), most common first."""
        if self._by_length is None:
            self._by_length = {}
            for w, n in self.counts.items():
                if n >= 2 and len(w) >= 3:
                    self._by_length.setdefault(len(w), []).append(w)
        w = word.lower()
        out = []
        for length in (len(w) - 1, len(w), len(w) + 1):
            for cand in self._by_length.get(length, ()):
                if one_edit(w, cand):
                    out.append(cand)
        return sorted(out, key=lambda c: -self.counts[c])


def one_edit(a, b):
    if a == b:
        return False
    if len(a) == len(b):
        return sum(x != y for x, y in zip(a, b)) == 1
    if len(a) > len(b):
        a, b = b, a
    if len(b) - len(a) != 1:
        return False
    i = 0
    while i < len(a) and a[i] == b[i]:
        i += 1
    return a[i:] == b[i + 1:]


def status(token, vocab, idents=()):
    """'ok' if the token checks out, 'junk' if it is a speck, else 'unknown'."""
    if token in PUNCT_TOKENS:
        return "ok"
    lead, core, trail = split_token(token)
    if not core:
        return "junk"
    if any(s.fullmatch(core) for s in SHAPES):
        return "ok"
    if core in idents or ("(" in lead and core in AERODROMES):
        return "ok"
    if re.fullmatch(r"[A-Za-z]+(?:[-/'][A-Za-z]+)*", core):
        parts = re.split(r"[-/']", core)
        if all(vocab.knows(p) or p in idents for p in parts):
            return "ok"
        return "unknown"
    if re.fullmatch(r"[A-Za-z]{2,}-\d+[A-Za-z]?|\d+[A-Za-z]?-[A-Za-z]{2,}", core):  # Eye-to-Wheel style, RNP-1
        return "ok" if all(p.isdigit() or vocab.knows(p) for p in re.split(r"-", core)) else "unknown"
    if re.fullmatch(r"[\W_]+", core):
        return "junk"
    return "unknown"


def ok(token, vocab, idents=()):
    return status(token, vocab, idents) == "ok"


# Words of a missed approach or note in capitals that are not idents.
PROSE_CAPS = {"LEFT", "RIGHT", "OBD", "INBD", "VOR", "NDB", "DME", "RWY", "MAP", "RADAR", "GNSS", "GPS", "NOT",
              "AUTH", "AUTHORIZED", "CAUTION", "HOLD", "TURN", "CLIMB", "AND", "TO", "OR", "VORTAC", "TACAN", "LOC",
              "ILS", "RNAV", "RNP", "LNAV", "VNAV", "LPV", "ATC", "ATF", "MF", "ASL", "AGL", "CFS", "NM", "AD",
              "NOTAM", "ATIS", "IFR", "VFR", "MDA", "DA", "DH", "THLD", "TCH", "VGSI", "PAPI", "HUD", "IAF", "IF",
              "FAF", "FAWP", "MAWP", "IWP", "EOR", "UNABLE", "REQUEST", "DO", "NE", "NW", "SE", "SW", "N", "S", "E",
              "W", "ARR", "DEP", "TWR", "GND", "CTAF", "PCL", "ARCAL", "RCO", "FSS", "FIC", "DND", "WAAS", "SBAS"}
NAMES_BEFORE_LETTER = {"RNAV", "ILS", "LOC", "VOR", "NDB", "RNP", "(RNP)", "(GNSS)", "Taxiway", "TWY", "GLS", "LPV",
                       "LNAV", "VOR/DME", "NDB/DME", "Rwy", "RWY", "CAT"}


def text_doubts(text, vocab, idents=(), missed=False, whole=True):
    """The words of an OCR'd text that do not check out, by themselves or where they stand.

    Beyond each word checking out: a single letter only names an approach ("RNAV Y", "Taxiway C"); a word
    in capitals is a known one or a fix or navaid of the plate; a VOR or NDB has its ident before it. In
    a missed approach an altitude is three to five figures, and a fix it goes to is a fix of the plate."""
    words = (text or "").split()
    out = []
    for i, w in enumerate(words):
        lead, core, trail = split_token(w)
        prev = words[i - 1] if i else ""
        nxt = split_token(words[i + 1])[1] if i + 1 < len(words) else ""
        if re.fullmatch(r"[A-Z]", core) and core != "A" and core not in idents:
            if split_token(prev)[1] not in NAMES_BEFORE_LETTER and nxt not in ("RWY",):
                out.append(w)
            continue  # a letter naming an approach or a taxiway: "RNAV Y", "Taxiway C"
        st = status(w, vocab, idents)
        if re.fullmatch(r"I[A-Z]{2}", core) and nxt in ("localizer", "LOC", "DME", "ILS"):
            continue  # an ILS's ident, named as one
        if st == "unknown" or re.fullmatch(r"[a-z]+[A-Z]\w*", core):  # "iF": no word is set that way
            out.append(w)
            continue
        if re.fullmatch(r"[A-Z]{2,6}", core) and core not in idents and core not in PROSE_CAPS \
                and not ("(" in lead and core in AERODROMES) and vocab.upper[core] < 2 \
                and not (len(core) >= 4 and core.lower() in vocab.counts) \
                and not (re.fullmatch(r"I[A-Z]{2}", core) and nxt in ("localizer", "LOC", "DME", "ILS")):
            out.append(w)
            continue
        if core in ("VOR", "NDB") and not trail:
            before = split_token(prev)[1]
            if not (before in idents or re.fullmatch(r"[A-Z]{2,3}", before) and before not in PROSE_CAPS):
                out.append(f"[ident] {w}")
                continue
        if split_token(prev)[1] == "DME" and "(" in lead and re.fullmatch(r"[A-Z]{2,4}", core) and core not in idents:
            out.append(w)  # the DME a distance is from is a navaid of the plate
            continue
        if missed and split_token(prev)[1].lower() == "to" and re.fullmatch(r"\d{1,5}", core) and \
                nxt not in ("NM", "DME") and not 300 <= int(core) <= 18000:
            out.append(w)
            continue
        if missed and re.fullmatch(r"[A-Z]{4,6}", core) and core not in idents and core not in PROSE_CAPS:
            out.append(w)
    # Figures: a bare number stands next to words, never next to another figure ("2000 210 kt", "1 16'"),
    # and a figure is not the tail of the one before it ("116' 16'").
    for i, w in enumerate(words):
        lead, core, _ = split_token(w)
        if not re.fullmatch(r"\d{1,5}", core) or re.search(r"\d['°]", w):  # 1600', a height, is a measure
            continue
        prev = split_token(words[i - 1])[1] if i else ""
        nxt_lead, nxt, _ = split_token(words[i + 1]) if i + 1 < len(words) else ("", "", "")
        if (re.fullmatch(r"[\d.,'°]+", prev) and not re.search(r"\d{3}°$", prev) and "(" not in lead) or \
                (re.fullmatch(r"\d[\d.,'°]*", nxt) and "(" not in nxt_lead):
            if f"[figure] {w}" not in out:
                out.append(f"[figure] {w}")
        # In a note, a short figure that ends a sentence has its unit after it ("less than 79'."): the thin
        # foot mark is the first thing the engine drops. Runways and altitudes stand on their own.
        if not missed and len(core) <= 3 and (i + 1 == len(words) or w.endswith(".")) and \
                prev.lower() not in ("rwy", "rwys", "runway", "runways", "to", "at", "and", "channel", "ch"):
            out.append(f"[unit] {w}")
    for i in range(1, len(words)):
        a, b = split_token(words[i - 1])[1], split_token(words[i])[1]
        if re.search(r"\d", b) and len(b) >= 2 and a != b and a.endswith(b) and re.fullmatch(r"[\d.,'°]+", a):
            out.append(f"[figure] {words[i]}")
        # A heading or track is a course, and an altitude is not followed by a fix: "hdg DELVA" and
        # "Climb to 3000 DELVA" have lost what stood between.
        if a.lower() in ("hdg", "heading", "track", "trk") and not re.fullmatch(r"\d{3}°?", b):
            out.append(f"[course] {words[i - 1]} {words[i]}")
        if re.fullmatch(r"\d{3,5}", a) and re.fullmatch(r"[A-Z]{5}", b):
            out.append(f"[figure] {words[i - 1]} {words[i]}")
    # A glidepath angle is printed with its decimals (3.00°): "Angle 3 /" may have lost ".50".
    m = re.search(r"\b[Aa]ngle\s+(\d)(?![.\d])", text or "")
    if m:
        out.append(f"[figure] angle {m[1]}")
    if not whole:  # one line of a text: what follows is about the text as a whole
        return out
    # A map label read into the text: the profile's "NOT TO SCALE".
    if re.search(r"\bSCALE\b", text or ""):
        out.append("[label] SCALE")
    # A missed approach says what to do: climb, turn, a heading, a track, a fix to go to.
    if missed and not re.search(r"\b(climb|climbing|direct|hdg|heading|track|turn|intercept|hold|maintain|proceed)\b",
                                text or "", re.I):
        out.append("[form] no instruction")
    # A text that stops on a word that needs another after it has lost its end: "within 10 NM of."
    if words and split_token(words[-1])[1].lower() in DANGLING:
        out.append(f"[end] {words[-1]}")
    return out


DANGLING = {"of", "to", "from", "at", "the", "a", "an", "and", "or", "with", "via", "on", "for", "by", "in",
            "until", "when", "if", "than", "direct", "intercept", "track", "hdg", "heading", "see", "may", "must",
            "be", "is", "are", "will", "shall", "can", "should", "within", "between"}


# ------------------------------------------------------------------------------------------ merging


class Token:
    __slots__ = ("x0", "x1", "y0", "y1", "text", "weight", "source")

    def __init__(self, x0, x1, y0, y1, text, weight, source):
        self.x0, self.x1, self.y0, self.y1, self.text, self.weight, self.source = x0, x1, y0, y1, text, weight, source

    @property
    def xc(self):
        return (self.x0 + self.x1) / 2

    @property
    def yc(self):
        return (self.y0 + self.y1) / 2

    def __repr__(self):
        return f"<{self.text!r} {self.x0:.0f},{self.y0:.0f} {self.source}>"


def _height(row):
    return statistics.median(w.y1 - w.y0 for w in row)


SPECK = re.compile(r"[-–—_.,:;'`|!IJl1\[\]{}()\\/�]+")


def speck(w):
    """Map hatching and coastlines read as words: specks about 2 pt high, or runs of I, J, l and dashes."""
    if w.y1 - w.y0 < 3.0:
        return True
    return len(w.text) >= 2 and bool(SPECK.fullmatch(w.text))


def usable(row):
    return _height(row) >= 3.2 and any(c.isalnum() for w in row for c in w.text)


class Row(list):
    """A merged line, with the box every reading of it covered: a closer look cuts out all of that."""
    box = None


def _same_line(a, b):
    ha, hb = _height(a), _height(b)
    ya = statistics.median((w.y0 + w.y1) / 2 for w in a)
    yb = statistics.median((w.y0 + w.y1) / 2 for w in b)
    if abs(ya - yb) > 0.45 * min(ha, hb):
        return False
    ax0, ax1 = a[0].x0, a[-1].x1
    bx0, bx1 = b[0].x0, b[-1].x1
    overlap = min(ax1, bx1) - max(ax0, bx0)
    return overlap > 0.3 * min(ax1 - ax0, bx1 - bx0)


def _overlap(a, b):
    inter = min(a.x1, b.x1) - max(a.x0, b.x0)
    if inter <= 0:
        return 0.0
    return inter / max(1e-6, min(a.x1 - a.x0, b.x1 - b.x0))


def merge(readings, vocab, idents=()):
    """Rows from several readings of one page, merged into one reading.

    readings: [(source, weight, rows)] where rows are lists of words with x0, y0, x1, y1, text, in points.
    Returns rows of Token, top to bottom, and for each row whether it still has a word that does not check
    out (so it is worth a closer look)."""
    rows = []
    for source, weight, rs in readings:
        for r in rs:
            r = [w for w in r if w.text.strip() and not speck(w)]
            for w in r:  # a navaid's quotes read as letters: IYTLI, "YTLII, CJ for U
                lead, core, trail = split_token(w.text)
                if core.isupper() and core not in idents and len(core) >= 4:
                    for c in (core, core.replace("CJ", "U")):
                        stripped = c.strip("IJl|'\"")
                        if stripped != core and stripped in idents and len(stripped) in (2, 3, 5):
                            w.text = lead + stripped + trail
                            break
            if r and usable(r):
                rows.append((source, weight, sorted(r, key=lambda w: w.x0)))
    parent = list(range(len(rows)))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    for i in range(len(rows)):
        for j in range(i + 1, len(rows)):
            if rows[i][0] != rows[j][0] and _same_line(rows[i][2], rows[j][2]):
                parent[find(i)] = find(j)
    clusters = {}
    for i in range(len(rows)):
        clusters.setdefault(find(i), []).append(rows[i])
    out = []
    for members in clusters.values():
        merged = _merge_cluster(members, vocab, idents)
        if merged:
            row = Row(merged)
            words = [w for m in members for w in m[2]]
            row.box = (min(w.x0 for w in words), min(w.y0 for w in words),
                       max(w.x1 for w in words), max(w.y1 for w in words))
            out.append(row)
    out.sort(key=lambda r: (round(statistics.median((t.y0 + t.y1) / 2 for t in r)), r[0].x0))
    return out


def _score(row, vocab, idents):
    s = 0.0
    for w in row:
        st = status(w.text, vocab, idents)
        s += 1.0 if st == "ok" else -0.5 if st == "junk" else -1.5
    # A decimal that lost its point: "4 8 NM" for "4.8 NM".
    text = " ".join(w.text for w in row)
    s -= 2.5 * len(re.findall(r"(?<![\d.])\d \d(?= ?(?:NM|DME|SM)\b)", text))
    return s


def _merge_cluster(members, vocab, idents):
    anchor = max(members, key=lambda m: (_score(m[2], vocab, idents), m[1]))
    slots = [Token(w.x0, w.x1, w.y0, w.y1, w.text, anchor[1], anchor[0]) for w in anchor[2]]
    votes = [Counter({w.text: anchor[1]}) for w in anchor[2]]
    readers = [Counter({anchor[0]}) for _ in anchor[2]]
    orphans = []
    for m in members:
        if m is anchor:
            continue
        for w in m[2]:
            best, best_overlap = None, 0.3
            for k, s in enumerate(slots):
                o = _overlap(s, w)
                if o > best_overlap:
                    best, best_overlap = k, o
            if best is None:
                orphans.append(Token(w.x0, w.x1, w.y0, w.y1, w.text, m[1], m[0]))
            elif m[0] not in readers[best]:
                votes[best][w.text] += m[1]
                readers[best][m[0]] += 1
    # A word the anchor missed and at least two other readings found.
    groups = []
    for o in sorted(orphans, key=lambda t: t.x0):
        for g in groups:
            if _overlap(g[0], o) > 0.5 and o.source not in {t.source for t in g}:
                g.append(o)
                break
        else:
            groups.append([o])
    for g in groups:
        texts = Counter()
        for t in g:
            texts[t.text] += t.weight
        text, _ = texts.most_common(1)[0]
        single_word = re.fullmatch(r"[A-Za-z]{2,}[.,]?", text) and status(text, vocab, idents) == "ok"
        if (len({t.source for t in g}) >= 2 or single_word) and status(text, vocab, idents) != "junk":
            t = g[0]
            slots.append(Token(t.x0, t.x1, t.y0, t.y1, text, t.weight, t.source))
            votes.append(Counter({text: sum(x.weight for x in g)}))
            readers.append(Counter({t.source for t in g}))
    result = []
    for slot, vote, reader in sorted(zip(slots, votes, readers), key=lambda z: z[0].x0):
        def rank(text):
            st = status(text, vocab, idents)
            # A point is easy to lose and hard to invent: "4.8" over "48".
            dotted = 0.6 if "." in text.strip(".") and text.replace(".", "") in vote else 0.0
            return vote[text] + dotted + (1.2 if st == "ok" else -1.0 if st == "junk" else 0.0)
        text = max(vote, key=rank)
        if status(text, vocab, idents) == "junk":
            continue
        if status(text, vocab, idents) == "unknown":
            # A plain word every reading of it agrees on, three or more: a name the lists do not have.
            agree = sum(n for t, n in vote.items() if t.lower() == text.lower())
            if re.fullmatch(r"[A-Za-z]{3,}[.,]?", text) and len(reader) >= 3 and agree >= sum(vote.values()) - 1e-6:
                slot.source = "agreed"
        slot.text = text
        result.append(slot)
    return result


def needs_zoom(row, vocab, idents):
    """A row worth reading again on its own: it has a word of letters, or a figure inside words, that does
    not check out. Rows of numbers alone (the profile's altitudes, the descent table) are read as text."""
    if not any(re.search(r"[a-z]{2}", t.text) or re.fullmatch(r"[A-Z]{3,}[.,]?", t.text) for t in row):
        return False
    return any(status(t.text, vocab, idents) == "unknown" and t.source != "agreed" for t in row)


def plate_idents(text_layer, readings, navaids=()):
    """The fixes and navaids printed on one plate.

    Fix names in the CAP's text layer are certain, and so are the navaids within reach of the aerodrome
    (OurAirports' list, passed in). Labels on the plan view are outlines, so a five-letter name counts when
    two readings agree on it, or when one reading finds it in two places (the plan view's label and the
    missed approach that names it); and not when it is one letter off a certain one. A navaid ident in
    parentheses or quotes, or after a frequency, counts the same way."""
    certain = set(re.findall(r"\b[A-Z]{5}\b", text_layer)) | set(re.findall(
        r"\b(?:LOC|ILS|VOR|NDB|DME|LDA|TACAN|VORTAC)\s+([A-Z]{2,3})\b", text_layer)) | set(navaids)
    readers, places = Counter(), {}
    for _source, _weight, rows in readings:
        found = set()
        for r in rows:
            line = " ".join(w.text.replace("CJ", "U") for w in r)
            here = set(re.findall(r"(?<![A-Za-z])([A-Z]{5})(?![A-Za-z])", line))
            here |= set(re.findall(r"[(\"“']([A-Z]{2,3})[)\"”']", line))
            here |= set(re.findall(r"\b1[01]\d\.\d{1,2}\s+([A-Z]{2,3})\b", line))
            y = round(statistics.median((w.y0 + w.y1) / 2 for w in r) / 6)
            for i in here:
                places.setdefault(i, set()).add(y)
            found |= here
        readers.update(found)
    # A navaid in quotes read with the quotes as letters ("IICRL", "YXUII") is not a fix.
    quoted = {i for i in readers if len(i) == 5 and (i[:2] in ("II", "IJ", "JI") or i[-2:] in ("II", "IJ", "JI"))}
    agreed = {i for i in readers if i not in quoted and (readers[i] >= 2 or len(places[i]) >= 2)
              and not any(one_edit(i, c) for c in certain)}
    return certain | agreed


def row_box(row, pad=2.5):
    box = getattr(row, "box", None) or (min(t.x0 for t in row), min(t.y0 for t in row),
                                         max(t.x1 for t in row), max(t.y1 for t in row))
    return box[0] - pad, box[1] - pad, box[2] + pad, box[3] + pad


def line_box(row, rows):
    """The box of the whole line a doubtful row may be the end of: a line above or below it starts further
    left and runs past where this row starts, so this row's start went unread. None when there is none."""
    x0, y0, x1, y1 = row_box(row)
    h = _height(row)
    yc = (y0 + y1) / 2
    left = None
    for r in rows:
        if r is row:
            continue
        ryc = statistics.median(w.yc for w in r)
        if 0.6 * h < abs(ryc - yc) < 1.9 * h and r[0].x0 < row[0].x0 - 3 and r[-1].x1 > row[0].x0 - 3 \
                and row[0].x0 - r[0].x0 < 120:
            left = r[0].x0 if left is None else min(left, r[0].x0)
    if left is None:
        return None
    return left - 2.5, y0, x1, y1


def prefer_line(rows, box, line_rows, vocab, idents):
    """The page's merged rows with one line replaced by its reading on its own (line_rows, from a crop of
    box), when that reading is one line and every word and figure of it checks out. A line read on its own
    in white space is the engine's best reading: it keeps the points and degree signs the page readings
    lose ("5.0 NM" for "50 NM", "25°" for "250"), and it does not pick up the hatching around it."""
    if len(line_rows) != 1:
        return rows
    words = [w for w in line_rows[0] if w.text.strip() and not speck(w)]
    while words and re.fullmatch(r"[b-zB-HJ-Z]|[^\w(\"']", words[-1].text):  # a speck at either end of the crop
        words.pop()
    while words and re.fullmatch(r"[b-zB-HJ-Z]|[^\w(\"']", words[0].text):
        words.pop(0)
    text = " ".join(w.text for w in words)
    if not words or text_doubts(text, vocab, idents, whole=False):
        return rows
    x0, y0, x1, y1 = box
    yc = statistics.median((w.y0 + w.y1) / 2 for w in words)
    h = _height(words)

    def covered(t):
        return abs(t.yc - yc) < 0.5 * h and t.x1 > x0 + 0.5 and t.x0 < x1 - 0.5

    hit = [i for i, r in enumerate(rows) if any(covered(t) for t in r)]
    if not hit:
        return rows
    new = Row(sorted([t for i in hit for t in rows[i] if not covered(t)] +
                     [Token(w.x0, w.x1, w.y0, w.y1, w.text, WEIGHTS[ZOOM_DPI], "line") for w in words],
                     key=lambda t: t.x0))
    boxes = [getattr(rows[i], "box", None) for i in hit]
    boxes = [b for b in boxes if b]
    new.box = (min(b[0] for b in boxes), min(b[1] for b in boxes), max(b[2] for b in boxes),
               max(b[3] for b in boxes)) if boxes else None
    out = [r for i, r in enumerate(rows) if i not in hit]
    out.insert(hit[0], new)
    return out


def lost_ident_box(row, rows=()):
    """A line read as only a navaid's kind ("VOR"): the quoted ident before it ('"INL" VOR.') can be lost
    by every reading, the quotes making the engine give up on the word. The crop is where that ident would
    be, just left of the kind and right of any word before it on the same line (rows: the page's lines),
    so that it can be read on its own. None for any other line."""
    if len(row) != 1 or not re.fullmatch(r"(VOR|NDB|DME)[.,]?", row[0].text):
        return None
    t = row[0]
    h = t.y1 - t.y0
    x0 = max(0.0, t.x0 - 3.6 * h)
    for r in rows:
        for w in r:
            if w is not t and abs(w.yc - t.yc) < 0.5 * h and x0 - 0.5 < w.x1 < t.x0:
                x0 = w.x1 + 0.6
    if t.x0 - 0.2 * h - x0 < 1.2 * h:
        return None
    return x0, t.y0 - 2, t.x0 - 0.2 * h, t.y1 + 2


def restore_ident(row, crop_rows, idents):
    """The line lost_ident_box cut from, with the ident its crop's reading found put back before the kind:
    only when that reading is one word, and that word, without its quotes, is a navaid of this plate."""
    words = [w for r in crop_rows for w in r if w.text.strip()]
    if len(words) != 1:
        return row
    core = re.sub(r"[\"“”'|]", "", words[0].text).replace("CJ", "U")
    found = {core} if re.fullmatch(r"[A-Z]{2,3}", core) and core in idents else \
        {c for c in (core[1:], core[:-1], core[1:-1])  # a quote can read as I, J or l
         if re.fullmatch(r"[A-Z]{2,3}", c) and c in idents}
    if len(found) != 1:
        return row
    core = found.pop()
    t, w = row[0], words[0]
    out = Row([Token(w.x0, min(w.x1, t.x0 - 0.5), t.y0, t.y1, f'"{core}"', t.weight, "zoom"), t])
    box = getattr(row, "box", None)
    out.box = (min(box[0], w.x0), box[1], box[2], box[3]) if box else None
    return out


NAVAIDS = []  # (ident, latitude, longitude) from OurAirports' navaids.csv: load_navaids() fills it


def load_navaids(navaids_csv):
    import csv

    with open(navaids_csv, encoding="utf-8", newline="") as f:
        for row in csv.DictReader(f):
            try:
                NAVAIDS.append((row["ident"].strip().upper(), float(row["latitude_deg"]), float(row["longitude_deg"])))
            except (KeyError, ValueError):
                continue


def navaids_near(lat, lon, nm=60):
    """Navaid idents within `nm` of a point: the ones a plate at that aerodrome can name."""
    import math

    out = set()
    for ident, a, b in NAVAIDS:
        dlat = (a - lat) * 60
        dlon = (b - lon) * 60 * math.cos(math.radians(lat))
        if dlat * dlat + dlon * dlon <= nm * nm and re.fullmatch(r"[A-Z]{2,3}", ident):
            out.add(ident)
    return out


# ------------------------------------------------------------------------------------------ correcting


def correct_token(token, vocab, idents):
    """The token corrected where the correction is certain, or the token as it was."""
    lead, core, trail = split_token(token)
    # A navaid in parentheses with a letter lost, even when the two letters left spell something: "(DP)"
    # for the plate's "(IDP)".
    if lead.startswith("(") and trail.startswith(")") and re.fullmatch(r"[A-Z]{2}", core) and core not in idents:
        near = sorted({i for i in idents if len(i) == 3 and core in (i[1:], i[:2], i[0] + i[2])})
        if len(near) == 1:
            return lead + near[0] + trail
    if ok(token, vocab, idents):
        return token
    if not core:
        return token
    if core.startswith(("*", "{")):  # a reference mark, a brace for a parenthesis
        fixed = ("(" if core[0] == "{" else "") + core[1:]
        if ok(lead + fixed + trail, vocab, idents):
            return lead + fixed + trail
    # Quote marks around a navaid ident read as I, J, l or ', and U read as CJ inside it.
    for c in (core, core.replace("CJ", "U")):
        stripped = c.strip("IJl|'\"")
        if stripped != core and stripped in idents:
            return lead + stripped + trail
    # A navaid in parentheses with a letter lost: "(NV)" for "(INV)".
    if lead.startswith("(") and core.isupper() and 2 <= len(core) <= 4:
        near = sorted({i for i in idents if len(i) == 3 and one_edit(core, i)})
        if len(near) == 1:
            return lead + near[0] + trail
    # A fix one letter off a fix printed on the plate, or with a speck letter added.
    if core.isupper() and 4 <= len(core) <= 7:
        near = sorted({i for i in idents if len(i) >= 4 and (one_edit(core, i) or core.startswith(i) and len(core) - len(i) == 1)})
        if len(near) == 1:
            return lead + near[0] + trail
    # The usual confusions, one at a time and then two.
    seen = {core}
    frontier = [core]
    for _ in range(2):
        nxt = []
        for c in frontier:
            for a, b in CONFUSIONS:
                start = 0
                while True:
                    i = c.find(a, start)
                    if i < 0:
                        break
                    v = c[:i] + b + c[i + len(a):]
                    start = i + 1
                    if v in seen or re.fullmatch(r"[a-z]+[A-Z]\w*", v):  # nothing is set "iCR"
                        continue
                    seen.add(v)
                    nxt.append(v)
                    if ok(lead + v + trail, vocab, idents):
                        return lead + v + trail
        frontier = nxt
    # One letter off exactly one known word, for words long enough that one letter does not change the word.
    if re.fullmatch(r"[A-Za-z]{5,}", core):
        near = vocab.near(core)
        if len(near) == 1 or (len(near) > 1 and vocab.counts[near[0]] >= 5 * vocab.counts[near[1]]):
            word = near[0]
            if core.isupper():
                word = word.upper()
            elif core[0].isupper():
                word = word[0].upper() + word[1:]
            return lead + word + trail
    return token


def doubts(text, vocab, idents=()):
    """The words of a text that do not check out."""
    return [t for t in (text or "").split() if status(t, vocab, idents) == "unknown"]


# Labels of the profile that sit beside the end of the missed approach: waypoint roles, runway waypoints,
# a fix with its altitude, a lone letter.
PROFILE_LABEL = re.compile(r"(?:F?A?WP|MAWP|IWP|FAF|MAP|RW\d{2}[LRC]?|[A-Z]|\d|\.\.\.\S*|[A-Z]{3,6}(?:-[A-Z]{1,3})?\s+\d{3,5})$")


def trim_tail(text, vocab, idents=()):
    """A missed approach or note without what follows its last sentence when that is not a sentence: labels
    of the profile set beside the text, such as "RWI M AWP" or "FEHEV 629"."""
    text = text.strip()
    # A closing bracket nothing opened is the edge of a box, and what follows it is outside the note; unless
    # the sentence goes on after it in plain words ("coincident with] the glidepath"): then it is a speck.
    depth, i = 0, 0
    while i < len(text):
        ch = text[i]
        if ch in "([":
            depth += 1
        elif ch in ")]":
            depth -= 1
            if depth < 0:
                after = text[i + 1:].split()
                if after and re.fullmatch(r"[a-z]{2,}[.,]?", after[0]) and ok(after[0], vocab, idents):
                    text = text[:i] + text[i + 1:]
                    depth = 0
                    continue
                text = text[:i].rstrip() + ("." if not text[:i].rstrip().endswith(".") else "")
                break
        i += 1
    text = re.sub(r"\.[\s'\"`.,]+$", ".", text)
    while True:
        m = re.search(r"^(.*[.)])\s+(\S.*)$", text)
        if not m:
            break
        tail = m[2]
        words = tail.split()
        plain = [w for w in words if re.fullmatch(r"[a-z]{3,}[.,]?", w) and ok(w, vocab, idents)]
        if plain:
            break
        text = m[1]
    # Specks and labels after the last word, sentence or not.
    words = text.split()
    while len(words) > 3 and (PROFILE_LABEL.fullmatch(words[-1]) or status(words[-1], vocab, idents) == "junk") \
            and not re.fullmatch(r"\d{3,5}|[A-Z]{3,5}\.?", words[-1]):
        words.pop()
    return " ".join(words)


def vote_across(texts, vocab, known):
    """The same note printed on several plates of one aerodrome, each read separately: a word in doubt in one
    is replaced by what the others read there, where that checks out. A word that checks out is never
    changed, so notes that differ (TCH 20 ft, TCH 22 ft) stay as they are.

    texts: [(key, text)]; known: {key: idents}. Returns {key: text} for the texts that changed."""
    from difflib import SequenceMatcher

    changed = {}
    for key, text in texts:
        words = text.split()
        mine = known.get(key, ())
        if not any(status(w, vocab, mine) == "unknown" for w in words):
            continue
        offers = {}
        for other_key, other in texts:
            if other_key == key or SequenceMatcher(None, text.lower(), other.lower()).ratio() < 0.75:
                continue
            theirs = other.split()
            sm = SequenceMatcher(None, [w.lower() for w in words], [w.lower() for w in theirs], autojunk=False)
            for op, i1, i2, j1, j2 in sm.get_opcodes():
                if op != "replace":
                    continue
                span = words[i1:i2]
                if not any(status(w, vocab, mine) == "unknown" for w in span):
                    continue
                offer = theirs[j1:j2]
                if all(status(w, vocab, mine) == "ok" or status(w, vocab, known.get(other_key, ())) == "ok"
                       for w in offer):
                    offers.setdefault((i1, i2), Counter())[" ".join(offer)] += 1
        if not offers:
            continue
        out, i = [], 0
        for (i1, i2), votes in sorted(offers.items()):
            if i1 < i:
                continue
            out += words[i:i1] + votes.most_common(1)[0][0].split()
            i = i2
        out += words[i:]
        changed[key] = " ".join(out)
    return changed
