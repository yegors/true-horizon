"""Read text that a plate draws as outlines, by shape.

NAV CANADA's plates print the plan view and profile labels (fix names, tracks, distances, altitudes) as filled
outlines, one path per character, in Arial Narrow and Arial. Each outline is compared with the outlines of
those fonts' own characters, read from the font files with fontTools: both are rasterized on the same grid
and the best match wins only when it is clearly better than the next. A character that matches nothing well
is left unread ("?"), and a word with an unread character is not used.

The fonts are the ones Windows ships (C:/Windows/Fonts: ARIALN.TTF, ARIALNB.TTF, arial.ttf, arialbd.ttf).
"""
import math
import os
from functools import lru_cache

import numpy as np

GRID = 32
CHARS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,-/()°'\":+½¼¾"
FONT_FILES = ("ARIALN.TTF", "ARIALNB.TTF", "arial.ttf", "arialbd.ttf")
FONT_DIR = os.environ.get("TH_FONT_DIR", r"C:\Windows\Fonts")


def contours_from_items(items):
    """PyMuPDF drawing items to closed polygons (lists of (x, y)), curves flattened."""
    polys, cur = [], []
    for it in items:
        op = it[0]
        if op == "re":
            r = it[1]
            if cur:
                polys.append(cur)
                cur = []
            polys.append([(r.x0, r.y0), (r.x1, r.y0), (r.x1, r.y1), (r.x0, r.y1)])
            continue
        if op == "qu":
            q = it[1]
            if cur:
                polys.append(cur)
                cur = []
            polys.append([(q.ul.x, q.ul.y), (q.ur.x, q.ur.y), (q.lr.x, q.lr.y), (q.ll.x, q.ll.y)])
            continue
        p0 = it[1]
        if cur and (abs(cur[-1][0] - p0.x) > 1e-3 or abs(cur[-1][1] - p0.y) > 1e-3):
            polys.append(cur)
            cur = []
        if not cur:
            cur.append((p0.x, p0.y))
        if op == "l":
            cur.append((it[2].x, it[2].y))
        elif op == "c":
            a, b, c, d = it[1], it[2], it[3], it[4]
            for k in range(1, 7):
                t = k / 6
                u = 1 - t
                cur.append((u ** 3 * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t ** 3 * d.x,
                            u ** 3 * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t ** 3 * d.y))
    if cur:
        polys.append(cur)
    return [p for p in polys if len(p) >= 3]


def raster(polys, box=None):
    """Even-odd coverage of the polygons on a GRID x GRID grid spanning their box (or `box`)."""
    xs = [x for p in polys for x, _ in p]
    ys = [y for p in polys for _, y in p]
    x0, y0, x1, y1 = box or (min(xs), min(ys), max(xs), max(ys))
    w, h = max(x1 - x0, 1e-6), max(y1 - y0, 1e-6)
    c = (np.arange(GRID) + 0.5) / GRID
    px = x0 + c[None, :] * w
    py = y0 + c[:, None] * h
    inside = np.zeros((GRID, GRID), bool)
    for p in polys:
        a = np.array(p)
        b = np.roll(a, -1, axis=0)
        for (ax, ay), (bx, by) in zip(a, b):
            if ay == by:
                continue
            cond = (ay > py) != (by > py)
            xcross = ax + (py - ay) * (bx - ax) / (by - ay)
            inside ^= cond & (px < xcross)
    return inside


def dilate(r, n=1):
    out = r.copy()
    for _ in range(n):
        d = out.copy()
        d[1:, :] |= out[:-1, :]
        d[:-1, :] |= out[1:, :]
        d[:, 1:] |= out[:, :-1]
        d[:, :-1] |= out[:, 1:]
        out = d
    return out


def similarity(a, b, da=None, db=None):
    """How well two rasters match, 0 to 1, allowing a pixel of misplacement: each one's ink inside the other's
    ink grown by a pixel, the worse of the two ways."""
    da = dilate(a) if da is None else da
    db = dilate(b) if db is None else db
    precision = (a & db).sum() / max(a.sum(), 1)
    recall = (b & da).sum() / max(b.sum(), 1)
    return min(precision, recall)


class _Pen:
    """fontTools pen collecting flattened contours."""
    def __init__(self):
        self.polys, self.cur = [], []

    def moveTo(self, p):
        self.cur = [p]

    def lineTo(self, p):
        self.cur.append(p)

    def qCurveTo(self, *pts):
        start = self.cur[-1]
        # Implied on-curve points between consecutive off-curve points.
        offs, end = list(pts[:-1]), pts[-1]
        seq = []
        for i, o in enumerate(offs):
            nxt = end if i == len(offs) - 1 else ((o[0] + offs[i + 1][0]) / 2, (o[1] + offs[i + 1][1]) / 2)
            seq.append((o, nxt))
        for o, e in seq:
            for k in range(1, 7):
                t = k / 6
                u = 1 - t
                self.cur.append((u * u * start[0] + 2 * u * t * o[0] + t * t * e[0], u * u * start[1] + 2 * u * t * o[1] + t * t * e[1]))
            start = e

    def curveTo(self, a, b, d):
        s = self.cur[-1]
        for k in range(1, 7):
            t = k / 6
            u = 1 - t
            self.cur.append((u ** 3 * s[0] + 3 * u * u * t * a[0] + 3 * u * t * t * b[0] + t ** 3 * d[0],
                             u ** 3 * s[1] + 3 * u * u * t * a[1] + 3 * u * t * t * b[1] + t ** 3 * d[1]))

    def closePath(self):
        if len(self.cur) >= 3:
            self.polys.append(self.cur)
        self.cur = []

    endPath = closePath

    def addComponent(self, *a):
        pass


@lru_cache(None)
def templates():
    """(char, font, aspect, height/cap, raster) for each character of each font."""
    from fontTools.ttLib import TTFont
    out = []
    for name in FONT_FILES:
        path = os.path.join(FONT_DIR, name)
        if not os.path.exists(path):
            continue
        font = TTFont(path)
        cmap = font.getBestCmap()
        gs = font.getGlyphSet()
        cap = getattr(font["OS/2"], "sCapHeight", 0) or 1467  # Arial: 1467 of 2048.
        for ch in CHARS:
            g = cmap.get(ord(ch))
            if not g:
                continue
            pen = _Pen()
            gs[g].draw(pen)
            if not pen.polys:
                continue
            polys = [[(x, -y) for x, y in p] for p in pen.polys]  # y down, as on the page
            xs = [x for p in polys for x, _ in p]
            ys = [y for p in polys for _, y in p]
            w, h = max(xs) - min(xs), max(ys) - min(ys)
            t = raster(polys)
            out.append((ch, name, w / max(h, 1), h / cap, len(polys), t, dilate(t)))
    return out


# Pairs whose outlines differ in one place, told apart by looking there: (a, b, test that is true for a).
def _leg(r):      # R's leg: ink low on the right.
    h, w = r.shape
    return r[int(h * 0.7):, int(w * 0.62):].sum() > 0.04 * r.sum()


def _foot(r):     # E's foot: a bar along the bottom on the right.
    h, w = r.shape
    return r[int(h * 0.85):, int(w * 0.55):].sum() > 0.04 * r.sum()


def _stem(r):     # D's and B's square left corners; a condensed O has straight sides but round corners.
    h, w = r.shape
    ch, cw = max(1, h // 12), max(1, w // 10)
    return bool(r[:ch, :cw].any() and r[-ch:, :cw].any())


DISTINCT = [("R", "P", _leg), ("E", "F", _foot), ("D", "O", _stem), ("B", "8", _stem)]


def ranked(polys, cap_height=None, keep=3):
    """The best few (score, char) for an outline; lower is better."""
    xs = [x for p in polys for x, _ in p]
    ys = [y for p in polys for _, y in p]
    w, h = max(xs) - min(xs), max(ys) - min(ys)
    r = raster(polys)
    dr = dilate(r)
    aspect = w / max(h, 1e-6)
    best = {}
    for ch, font, ta, th, holes, tr, dtr in templates():
        score = (1 - similarity(r, tr, dr, dtr)) + 0.6 * abs(math.log(max(aspect, 0.02) / max(ta, 0.02)))
        if holes != len(polys):
            score += 0.35
        if cap_height:
            score += 0.8 * abs(math.log(max(h / cap_height, 0.02) / max(th, 0.02)))
        if ch not in best or score < best[ch]:
            best[ch] = score
    out = sorted((s, ch) for ch, s in best.items())[:keep]
    if len(out) > 1:
        for a, b, test in DISTINCT:
            if {out[0][1], out[1][1]} == {a, b} and out[1][0] - out[0][0] < 0.15:
                want = a if test(r) else b
                lo, hi = sorted([out[0], out[1]])
                # The pair's answer takes first place, a clear margin ahead.
                out = [(lo[0], want), (lo[0] + 0.2, b if want == a else a)] + out[2:]
                break
    return out


class Glyph:
    __slots__ = ("polys", "x0", "y0", "x1", "y1", "cx", "cy")

    def __init__(self, polys):
        self.polys = polys
        xs = [x for p in polys for x, _ in p]
        ys = [y for p in polys for _, y in p]
        self.x0, self.y0, self.x1, self.y1 = min(xs), min(ys), max(xs), max(ys)
        self.cx, self.cy = (self.x0 + self.x1) / 2, (self.y0 + self.y1) / 2

    @property
    def size(self):
        return max(self.x1 - self.x0, self.y1 - self.y0)


class Word:
    """A run of outlined characters: its text, where it is, which way it reads and how sure each character is."""

    def __init__(self, text, chars, cx, cy, angle, height, glyphs):
        self.text, self.chars, self.cx, self.cy, self.angle, self.height, self.glyphs = text, chars, cx, cy, angle, height, glyphs

    @property
    def figures_sure(self):
        """Every figure and point in the word is sure (a trailing ' or ° may not be)."""
        return all(c[0][0] < (0.45 if c[0][1] in "I1" else 0.3) and (len(c) < 2 or c[1][0] - c[0][0] > 0.04)
                   for c in self.chars if c[0][1] in "0123456789.")

    @property
    def sure(self):
        """Every character matched well and clearly better than the next choice. An I is a plain bar, whose
        width varies with the weight, so it is allowed a looser match."""
        return all(c[0][0] < (0.45 if c[0][1] in "I1" else 0.3) and (len(c) < 2 or c[1][0] - c[0][0] > 0.04) for c in self.chars)

    def __repr__(self):
        return f"Word({self.text!r} @{self.cx:.1f},{self.cy:.1f} {self.angle:.0f}° h{self.height:.1f}{'' if self.sure else ' ?'})"


def page_glyphs(page, clip=None):
    """The outlined characters of a page: small black filled paths."""
    out = []
    for d in page.get_drawings():
        r = d["rect"]
        if "f" not in d["type"] or d.get("fill") is None or max(d["fill"]) > 0.3:
            continue
        if r.width > 9 or r.height > 9 or max(r.width, r.height) < 0.4:
            continue
        if clip and not r.intersects(clip):
            continue
        ops = "".join(it[0] for it in d["items"])
        if ops in ("ll", "lll") and max(r.width, r.height) > 1.5:
            continue  # An arrowhead, not a character.
        polys = contours_from_items(d["items"])
        if polys:
            out.append(Glyph(polys))
    return out


def _rotate(polys, angle, cx, cy):
    a = math.radians(-angle)
    c, s = math.cos(a), math.sin(a)
    return [[(cx + (x - cx) * c - (y - cy) * s, cy + (x - cx) * s + (y - cy) * c) for x, y in p] for p in polys]


def read_words(glyph_list):
    """Group characters into words, at any angle, and read them.

    Characters closer than about one character size are joined; a group's reading direction is the line
    through their centres. Each group is turned level, split into lines and at wide gaps into words, and each
    character read with the word's cap height known."""
    n = len(glyph_list)
    parent = list(range(n))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    order = sorted(range(n), key=lambda i: glyph_list[i].cx)
    for a_i, i in enumerate(order):
        gi = glyph_list[i]
        for j in order[a_i + 1:]:
            gj = glyph_list[j]
            if gj.cx - gi.cx > 9:
                break
            big = max(gi.size, gj.size)
            # Edge to edge, not centre to centre: wide letters (M, W) sit far apart by their centres.
            gap = math.hypot(max(0, max(gi.x0, gj.x0) - min(gi.x1, gj.x1)), max(0, max(gi.y0, gj.y0) - min(gi.y1, gj.y1)))
            small = gi if gi.size < gj.size else gj
            # Text of another size beside it (a label over a distance) is another word, unless they share a line.
            overlap = min(gi.y1, gj.y1) - max(gi.y0, gj.y0)
            # Marks well under the letters' size (°, ', a point) belong with the letters beside them.
            alike = small.size > 0.72 * big or small.size < 0.45 * big or overlap > 0.5 * min(gi.y1 - gi.y0, gj.y1 - gj.y0)
            if gap < 0.5 * big and small.size > 0.12 * big and alike or _is_dot(small, big) and gap < 0.6 * big:
                parent[find(i)] = find(j)
    groups = {}
    for i in range(n):
        groups.setdefault(find(i), []).append(glyph_list[i])
    words = []
    for g in groups.values():
        words.extend(_read_group(g))
    return words


def _angle_of(group):
    big = max(g.size for g in group)
    group = [g for g in group if g.size > 0.6 * big]  # Points and commas sit low: they would tilt the line.
    if len(group) < 2:
        return 0.0
    # Level lines stacked into one group ("DUPUB" over a wider "3.5 DME (YTS)"): bands of centres apart by most
    # of a line, each flat. Their spread would read as a slant and split the lines across each other.
    h = sorted(g.y1 - g.y0 for g in group)[len(group) // 2]
    bands = [[]]
    for g in sorted(group, key=lambda g: g.cy):
        if bands[-1] and g.cy - bands[-1][-1].cy > 0.6 * h:
            bands.append([])
        bands[-1].append(g)
    if len(bands) > 1 and all(b[-1].cy - b[0].cy < 0.35 * h for b in bands):
        return 0.0
    xs = np.array([g.cx for g in group])
    ys = np.array([g.cy for g in group])
    xs, ys = xs - xs.mean(), ys - ys.mean()
    cov = np.array([[np.dot(xs, xs), np.dot(xs, ys)], [np.dot(xs, ys), np.dot(ys, ys)]])
    vals, vecs = np.linalg.eigh(cov)
    vx, vy = vecs[:, 1]
    if vals[1] < 1e-6 or vals[0] > 0.35 * vals[1]:
        return 0.0  # A block of lines, or a lone character: level.
    angle = math.degrees(math.atan2(vy, vx))
    if angle > 90:
        angle -= 180
    if angle <= -90:
        angle += 180
    return 0.0 if abs(angle) < 3 else angle


def _read_group(group):
    angle = _angle_of(group)
    cx = sum(g.cx for g in group) / len(group)
    cy = sum(g.cy for g in group) / len(group)
    level = [Glyph(_rotate(g.polys, angle, cx, cy)) if angle else g for g in group]
    # Lines: by the centre's height once level.
    level_sorted = sorted(zip(level, group), key=lambda p: p[0].cy)
    lines, cur = [], []
    for lv, og in level_sorted:
        if cur and lv.cy - cur[-1][0].cy > 0.6 * max(lv.y1 - lv.y0, cur[-1][0].y1 - cur[-1][0].y0, 1):
            lines.append(cur)
            cur = []
        cur.append((lv, og))
    if cur:
        lines.append(cur)
    words = []
    for line in lines:
        line.sort(key=lambda p: p[0].x0)
        heights = sorted(lv.y1 - lv.y0 for lv, _ in line)
        cap = heights[len(heights) * 3 // 4] if heights else None
        heights = sorted(h for h in heights if h > 0.3 * cap) or heights
        cap = heights[len(heights) * 3 // 4]
        run = []
        for k, (lv, og) in enumerate(line):
            # A space is about 0.4 of the cap height. Figures are set on equal widths (0.78 of the cap height),
            # so between two of them the centres say more than the ink: a narrow 1 leaves a wide gap.
            prev = run[-1][0] if run else None
            if prev is not None and _breaks(prev, lv, cap):
                words.append(_word(run, angle, cap))
                run = []
            run.append((lv, og))
        if run:
            words.append(_word(run, angle, cap))
    return words


def _is_dot(g, cap):
    """A full stop: a small, nearly square mark, well under the size of the characters beside it."""
    w, h = g.x1 - g.x0, g.y1 - g.y0
    return g.size < 0.3 * cap and 0.5 < w / max(h, 1e-6) < 2.0


def _breaks(prev, lv, cap):
    """Whether a space separates two characters on a level line. A space is about 0.4 of the cap height.
    Figures are set on equal widths (0.78 of the cap height), so between two of them the centres say more
    than the ink: a narrow 1 leaves a wide gap. A point beside a narrow 1 sits as far off."""
    if _is_dot(prev, cap) or _is_dot(lv, cap):
        return lv.x0 - prev.x1 > 0.6 * cap
    if _numeral(prev) and _numeral(lv):
        return lv.cx - prev.cx > 1.05 * cap
    return lv.x0 - prev.x1 > 0.42 * cap


def _numeral(g):
    return ranked(g.polys)[0][1] in "0123456789"


NUMERAL_FOR = {"O": "0", "I": "1", "S": "5", "B": "8", "Z": "2", "G": "6"}


def _word(run, angle, cap):
    chars = [[(0.0, "."), (0.5, ",")] if _is_dot(lv, cap) else ranked(lv.polys, cap) for lv, _ in run]
    # In a word that is mostly figures, a letter shaped like a figure is that figure when the figure was one
    # of its close choices.
    tops = [c[0][1] for c in chars]
    if sum(t.isdigit() for t in tops) >= max(1, len(tops) // 2):
        for k, c in enumerate(chars):
            want = NUMERAL_FOR.get(c[0][1])
            if want:
                for score, ch in c[1:]:
                    if ch == want and score - c[0][0] < 0.12:
                        chars[k] = [(c[0][0], want)] + [x for x in c if x[1] != want]
                        break
    text = "".join(c[0][1] for c in chars)
    gs = [og for _, og in run]
    cx = sum(g.cx for g in gs) / len(gs)
    cy = sum(g.cy for g in gs) / len(gs)
    return Word(text, chars, cx, cy, angle, cap, gs)


def read_along(glyph_list, angle, cx, cy, keep):
    """Read the characters `keep` selects as text running at `angle` (page degrees, y down) through (cx, cy):
    each is turned level about that point, then they are split into lines and words as level text is."""
    chosen = [g for g in glyph_list if keep(g)]
    if not chosen:
        return []
    level = [(Glyph(_rotate(g.polys, angle, cx, cy)), g) for g in chosen]
    level.sort(key=lambda p: p[0].cy)
    lines, cur = [], []
    for lv, og in level:
        if cur and lv.cy - cur[-1][0].cy > 0.6 * max(lv.y1 - lv.y0, cur[-1][0].y1 - cur[-1][0].y0, 1):
            lines.append(cur)
            cur = []
        cur.append((lv, og))
    if cur:
        lines.append(cur)
    words = []
    for line in lines:
        line.sort(key=lambda p: p[0].x0)
        heights = sorted(lv.y1 - lv.y0 for lv, _ in line)
        cap = heights[len(heights) * 3 // 4]
        run = []
        for lv, og in line:
            prev = run[-1][0] if run else None
            if prev is not None and _breaks(prev, lv, cap):
                words.append(_word(run, angle, cap))
                run = []
            run.append((lv, og))
        if run:
            words.append(_word(run, angle, cap))
    for w in words:
        # Where the word sits across the line: negative above it (to the left of its direction).
        w.across = sum(lv.cy for lv, og in zip([Glyph(_rotate(g.polys, angle, cx, cy)) for g in w.glyphs], w.glyphs)) / len(w.glyphs) - cy
    return words
