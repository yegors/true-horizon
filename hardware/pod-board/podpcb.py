"""Small board-description library for the sensor pod PCB review package.

One description (parts, pins, nets, placement) drives every output: the board
drawing, the schematic sheets, the netlist, the bill of materials and the
component envelopes handed to the enclosure model. Units are millimetres.
Board frame: origin at the lower-left corner seen from the top, +x toward the
aircraft nose, +y to the left wing side of the drawing (up on the page).
"""
from __future__ import annotations

import csv
import html
import math
from dataclasses import dataclass, field


# ---------------------------------------------------------------- footprints
@dataclass
class Pad:
    name: str
    x: float
    y: float
    w: float
    h: float
    shape: str = "rect"  # rect | round
    kind: str = "smd"  # smd | th | npth
    drill: float = 0.0


@dataclass
class Footprint:
    name: str
    pads: list
    body: tuple  # (w, h) of the package body
    height: float  # seated height above the board
    body_off: tuple = (0.0, 0.0)
    pin1: tuple | None = None  # marker position
    extras: list = field(default_factory=list)  # (kind, x, y, w, h, label)
    court: tuple | None = None  # explicit keep-clear (w, h) centred on body_off

    def extent(self):
        xs, ys = [], []
        bw, bh = self.body
        ox, oy = self.body_off
        xs += [ox - bw / 2, ox + bw / 2]
        ys += [oy - bh / 2, oy + bh / 2]
        for p in self.pads:
            xs += [p.x - p.w / 2, p.x + p.w / 2]
            ys += [p.y - p.h / 2, p.y + p.h / 2]
        for e in self.extras:
            _, x, y, w, h, _ = e
            xs += [x - w / 2, x + w / 2]
            ys += [y - h / 2, y + h / 2]
        return min(xs), min(ys), max(xs), max(ys)


def chip(size):
    """Two-terminal chip part. Pad 1 at -x."""
    dims = {
        "0402": (1.0, 0.5, 0.55, 0.6, 0.5, 0.5),
        "0603": (1.6, 0.8, 0.8, 0.9, 0.8, 0.8),
        "0805": (2.0, 1.25, 1.0, 1.3, 0.95, 1.0),
        "1206": (3.2, 1.6, 1.5, 1.7, 1.1, 1.2),
    }
    L, W, span, pw, pl, ht = dims[size]
    return Footprint(size, [Pad("1", -span / 2 - 0.02, 0, pl * 0.75, pw), Pad("2", span / 2 + 0.02, 0, pl * 0.75, pw)],
                     (L, W), ht)


def inductor(side, height, name):
    g = side * 0.36
    return Footprint(name, [Pad("1", -side / 2 + g / 2 - 0.1, 0, g, side * 0.9), Pad("2", side / 2 - g / 2 + 0.1, 0, g, side * 0.9)],
                     (side, side), height)


def two_row(name, n_per_side, pitch, row_span, pad_w, pad_l, body, height):
    """Gull-wing or no-lead part with pins on the -x and +x sides, pin 1 top-left,
    counted down the left side and up the right (seen from the top)."""
    pads = []
    y0 = (n_per_side - 1) * pitch / 2
    for i in range(n_per_side):
        pads.append(Pad(str(i + 1), -row_span / 2, y0 - i * pitch, pad_l, pad_w))
    for i in range(n_per_side):
        pads.append(Pad(str(n_per_side + i + 1), row_span / 2, -y0 + i * pitch, pad_l, pad_w))
    return Footprint(name, pads, body, height, pin1=(-body[0] / 2 + 0.35, body[1] / 2 - 0.35))


def quad(name, counts, pitch, body, pad_w, pad_l, height, ep=None, inset=0.0):
    """Quad no-lead part. counts = (left, bottom, right, top); pin 1 top-left,
    counted counter-clockwise seen from the top."""
    bw, bh = body
    pads, n = [], 1
    nl, nb, nr, nt = counts
    xl, xr = -bw / 2 + pad_l / 2 - inset, bw / 2 - pad_l / 2 + inset
    yb, yt = -bh / 2 + pad_l / 2 - inset, bh / 2 - pad_l / 2 + inset
    for i in range(nl):
        pads.append(Pad(str(n), xl, (nl - 1) * pitch / 2 - i * pitch, pad_l, pad_w)); n += 1
    for i in range(nb):
        pads.append(Pad(str(n), -(nb - 1) * pitch / 2 + i * pitch, yb, pad_w, pad_l)); n += 1
    for i in range(nr):
        pads.append(Pad(str(n), xr, -(nr - 1) * pitch / 2 + i * pitch, pad_l, pad_w)); n += 1
    for i in range(nt):
        pads.append(Pad(str(n), (nt - 1) * pitch / 2 - i * pitch, yt, pad_w, pad_l)); n += 1
    if ep:
        pads.append(Pad(str(n), 0, 0, ep[0], ep[1]))
    return Footprint(name, pads, body, height, pin1=(-bw / 2 + 0.3, bh / 2 - 0.3))


def header_row(name, n, pitch, pad, body, height, th=False, drill=0.0, mp=None):
    pads = [Pad(str(i + 1), -(n - 1) * pitch / 2 + i * pitch, 0, pad[0], pad[1], kind="th" if th else "smd",
                shape="round" if th else "rect", drill=drill) for i in range(n)]
    fp = Footprint(name, pads, body, height)
    if mp:
        for sx in (-1, 1):
            fp.pads.append(Pad("MP", sx * mp[0], mp[1], mp[2], mp[3]))
    return fp


# ---------------------------------------------------------------- parts
@dataclass
class Part:
    ref: str
    value: str
    fp: Footprint
    pins: dict  # pad number -> (pin name, net or None)
    x: float = 0.0
    y: float = 0.0
    rot: float = 0.0
    side: str = "top"
    mpn: str = ""
    maker: str = ""
    lcsc: str = ""
    desc: str = ""
    sheet: str = ""
    price: float = 0.0
    fit: str = "smt"  # smt | hand | dnp
    note: str = ""

    def pad_xy(self, pad):
        a = math.radians(self.rot)
        px, py = pad.x, pad.y
        if self.side == "bottom":
            px = -px
        return self.x + px * math.cos(a) - py * math.sin(a), self.y + px * math.sin(a) + py * math.cos(a)

    def bbox(self):
        x0, y0, x1, y1 = self.fp.extent()
        if self.side == "bottom":
            x0, x1 = -x1, -x0
        a = math.radians(self.rot)
        pts = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
        r = [(self.x + px * math.cos(a) - py * math.sin(a), self.y + px * math.sin(a) + py * math.cos(a)) for px, py in pts]
        return min(p[0] for p in r), min(p[1] for p in r), max(p[0] for p in r), max(p[1] for p in r)


class Board:
    def __init__(self, name, width, height, corner=2.0, layers=4, thickness=1.6):
        self.name, self.w, self.h, self.corner = name, width, height, corner
        self.layers, self.thickness = layers, thickness
        self.parts: list[Part] = []
        self.holes = []  # (x, y, drill, keepout dia, label)
        self.zones = []  # (label, x0, y0, x1, y1, style)
        self.notes = []
        self.cutouts = []  # (x0, y0, x1, y1, r)

    def add(self, part):
        if any(p.ref == part.ref for p in self.parts):
            raise ValueError(f"duplicate reference {part.ref}")
        self.parts.append(part)
        return part

    def part(self, ref):
        return next(p for p in self.parts if p.ref == ref)

    # ---- connectivity
    def nets(self):
        out = {}
        for p in self.parts:
            for pad, (name, net) in p.pins.items():
                if net:
                    out.setdefault(net, []).append((p.ref, pad, name))
        return out

    def check(self):
        """Design-rule style checks that do not need a layout tool."""
        problems = []
        nets = self.nets()
        for net, nodes in sorted(nets.items()):
            if len(nodes) < 2 and not net.startswith("TP_"):
                problems.append(f"net {net} has a single connection: {nodes[0][0]}.{nodes[0][1]}")
        for p in self.parts:
            names = {pd.name for pd in p.fp.pads}
            for pad in p.pins:
                if pad not in names:
                    problems.append(f"{p.ref}: pin {pad} is not on footprint {p.fp.name}")
            for pd in p.fp.pads:
                if pd.name not in p.pins and pd.kind != "npth":
                    problems.append(f"{p.ref}: footprint pad {pd.name} has no pin entry")
        # outline and overlap
        for p in self.parts:
            if p.fit == "dnp" and p.value.startswith("TP"):
                continue
            x0, y0, x1, y1 = p.bbox()
            over = getattr(p, "overhang", 0.0)
            if x0 < -over - 1e-6 or y0 < -over - 1e-6 or x1 > self.w + over + 1e-6 or y1 > self.h + over + 1e-6:
                problems.append(f"{p.ref} extends past the board edge: {x0:.2f},{y0:.2f} to {x1:.2f},{y1:.2f}")
        for i, a in enumerate(self.parts):
            for b in self.parts[i + 1:]:
                if a.side != b.side:
                    continue
                ax0, ay0, ax1, ay1 = a.bbox()
                bx0, by0, bx1, by1 = b.bbox()
                gap = 0.05
                if ax0 < bx1 - gap and bx0 < ax1 - gap and ay0 < by1 - gap and by0 < ay1 - gap:
                    problems.append(f"{a.ref} overlaps {b.ref}")
        for (hx, hy, drill, keep, label) in self.holes:
            for p in self.parts:
                x0, y0, x1, y1 = p.bbox()
                cx, cy = min(max(hx, x0), x1), min(max(hy, y0), y1)
                if math.hypot(cx - hx, cy - hy) < keep / 2 - 1e-6:
                    problems.append(f"{p.ref} is inside the keep-clear of hole {label}")
        return problems

    # ---- text outputs
    def write_netlist(self, path):
        with open(path, "w", newline="", encoding="utf-8") as f:
            w = csv.writer(f)
            w.writerow(["net", "ref", "pad", "pin"])
            for net, nodes in sorted(self.nets().items()):
                for ref, pad, name in sorted(nodes, key=lambda n: (n[0], n[1])):
                    w.writerow([net, ref, pad, name])

    def write_placement(self, path):
        with open(path, "w", newline="", encoding="utf-8") as f:
            w = csv.writer(f)
            w.writerow(["ref", "value", "package", "x_mm", "y_mm", "rotation_deg", "side", "fit"])
            for p in sorted(self.parts, key=lambda p: _refkey(p.ref)):
                w.writerow([p.ref, p.value, p.fp.name, f"{p.x:.2f}", f"{p.y:.2f}", f"{p.rot:g}", p.side, p.fit])

    def bom_rows(self):
        groups = {}
        for p in self.parts:
            if p.value.startswith("TP") and p.fp.name == "testpad":
                continue
            key = (p.value, p.fp.name, p.mpn, p.fit)
            g = groups.setdefault(key, {"refs": [], "part": p})
            g["refs"].append(p.ref)
        rows = []
        for (value, fpn, mpn, fit), g in groups.items():
            p = g["part"]
            refs = sorted(g["refs"], key=_refkey)
            rows.append({
                "refs": refs, "qty": len(refs), "value": value, "package": fpn, "maker": p.maker, "mpn": mpn,
                "lcsc": p.lcsc, "desc": p.desc, "unit": p.price, "ext": p.price * len(refs), "fit": fit, "note": p.note,
            })
        order = {"smt": 0, "hand": 1, "dnp": 2}
        rows.sort(key=lambda r: (order[r["fit"]], _refkey(r["refs"][0])))
        return rows

    def write_bom(self, path):
        with open(path, "w", newline="", encoding="utf-8") as f:
            w = csv.writer(f)
            w.writerow(["Designators", "Qty", "Value", "Package", "Manufacturer", "MPN", "LCSC", "Description",
                        "Unit USD", "Ext USD", "Assembly", "Note"])
            for r in self.bom_rows():
                w.writerow([" ".join(r["refs"]), r["qty"], r["value"], r["package"], r["maker"], r["mpn"], r["lcsc"],
                            r["desc"], f"{r['unit']:.2f}", f"{r['ext']:.2f}", r["fit"], r["note"]])


def _refkey(ref):
    head = ref.rstrip("0123456789")
    tail = ref[len(head):]
    order = ["U", "J", "SW", "L", "FB", "D", "Q", "Y", "RT", "R", "C", "TP", "H"]
    return (order.index(head) if head in order else 99, int(tail) if tail else 0)


# ---------------------------------------------------------------- board drawing
PALETTE = {
    "bg": "#0e1113", "board": "#10352b", "board_edge": "#6fd6a8", "pad": "#d7b56a", "body": "#1b1f23",
    "body_edge": "#5b6770", "silk": "#e9eef0", "dim": "#8a959c", "keep": "#e2725b", "hole": "#0e1113",
    "accent": "#6fd6a8", "module": "#2a2f35", "metal": "#8f9aa3", "conn": "#c9c3b4",
}


def _esc(s):
    return html.escape(str(s), quote=True)


def board_svg(board: Board, side="top", scale=14.0, margin=9.0, dims=True, labels=True, title=None):
    """Top or bottom view. The bottom view is mirrored left-to-right, as the board looks when turned over
    about its fore-aft... about its y axis, so +x runs to the left."""
    P = PALETTE
    W, H = board.w, board.h
    vw, vh = W + 2 * margin, H + 2 * margin + (4 if title else 0)

    def X(x):
        return (margin + (W - x if side == "bottom" else x))

    def Y(y):
        return margin + (H - y) + (4 if title else 0)

    o = []
    o.append(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {vw:.2f} {vh:.2f}" width="{vw*scale:.0f}" '
             f'height="{vh*scale:.0f}" font-family="Barlow, \'Segoe UI\', Helvetica, Arial, sans-serif">')
    o.append(f'<rect width="{vw:.2f}" height="{vh:.2f}" fill="{P["bg"]}"/>')
    if title:
        o.append(f'<text x="{margin:.2f}" y="{margin*0.62:.2f}" fill="{P["silk"]}" font-size="2.3" font-weight="600" '
                 f'letter-spacing="0.12">{_esc(title)}</text>')
    r = board.corner
    o.append(f'<rect x="{X(0) if side=="top" else X(W):.2f}" y="{Y(H):.2f}" width="{W:.2f}" height="{H:.2f}" rx="{r}" '
             f'fill="{P["board"]}" stroke="{P["board_edge"]}" stroke-width="0.12"/>')
    for (x0, y0, x1, y1, cr) in board.cutouts:
        xa, xb = sorted((X(x0), X(x1)))
        if y0 <= 0:  # a notch in the edge: open toward the outside
            yb, yt = Y(0), Y(y1)
            o.append(f'<path d="M{xa:.2f} {yb+0.2:.2f} V{yt+cr:.2f} Q{xa:.2f} {yt:.2f} {xa+cr:.2f} {yt:.2f} H{xb-cr:.2f} '
                     f'Q{xb:.2f} {yt:.2f} {xb:.2f} {yt+cr:.2f} V{yb+0.2:.2f} Z" fill="{P["bg"]}"/>')
            o.append(f'<path d="M{xa:.2f} {yb:.2f} V{yt+cr:.2f} Q{xa:.2f} {yt:.2f} {xa+cr:.2f} {yt:.2f} H{xb-cr:.2f} '
                     f'Q{xb:.2f} {yt:.2f} {xb:.2f} {yt+cr:.2f} V{yb:.2f}" fill="none" stroke="{P["board_edge"]}" stroke-width="0.12"/>')
            continue
        o.append(f'<rect x="{xa:.2f}" y="{Y(y1):.2f}" width="{xb-xa:.2f}" height="{y1-y0:.2f}" rx="{cr}" fill="{P["bg"]}" '
                 f'stroke="{P["board_edge"]}" stroke-width="0.12"/>')
    # zones (keep-outs, areas)
    for (label, x0, y0, x1, y1, style) in board.zones:
        if style.get("side", "top") not in (side, "both"):
            continue
        xa, xb = sorted((X(x0), X(x1)))
        col = style.get("color", P["keep"])
        o.append(f'<rect x="{xa:.2f}" y="{Y(y1):.2f}" width="{xb-xa:.2f}" height="{y1-y0:.2f}" fill="{col}" '
                 f'fill-opacity="0.10" stroke="{col}" stroke-width="0.1" stroke-dasharray="0.5 0.35"/>')
        if labels and label:
            o.append(f'<text x="{(xa+xb)/2:.2f}" y="{Y(y1)+1.5:.2f}" fill="{col}" font-size="1.05" text-anchor="middle" '
                     f'letter-spacing="0.08">{_esc(label.upper())}</text>')
    # holes
    for (hx, hy, drill, keep, label) in board.holes:
        o.append(f'<circle cx="{X(hx):.2f}" cy="{Y(hy):.2f}" r="{keep/2:.2f}" fill="none" stroke="{P["pad"]}" '
                 f'stroke-width="0.35" stroke-opacity="0.75"/>')
        o.append(f'<circle cx="{X(hx):.2f}" cy="{Y(hy):.2f}" r="{drill/2:.2f}" fill="{P["hole"]}"/>')
    # parts
    for p in board.parts:
        if p.side != side:
            # through-hole parts show their pads on both sides
            if not any(pd.kind == "th" for pd in p.fp.pads):
                continue
        a = math.radians(p.rot)
        ca, sa = math.cos(a), math.sin(a)

        def tr(px, py):
            if p.side == "bottom":
                px = -px
            return X(p.x + px * ca - py * sa), Y(p.y + px * sa + py * ca)

        def rect(cx, cy, w, h, **kw):
            pts = [tr(cx - w / 2, cy - h / 2), tr(cx + w / 2, cy - h / 2), tr(cx + w / 2, cy + h / 2), tr(cx - w / 2, cy + h / 2)]
            attrs = " ".join(f'{k.replace("_", "-")}="{v}"' for k, v in kw.items())
            return '<polygon points="' + " ".join(f"{x:.3f},{y:.3f}" for x, y in pts) + f'" {attrs}/>'

        ghost = p.side != side
        dnp = p.fit == "dnp"
        for pd in p.fp.pads:
            if ghost and pd.kind != "th":
                continue
            if pd.shape == "round":
                cx, cy = tr(pd.x, pd.y)
                o.append(f'<circle cx="{cx:.3f}" cy="{cy:.3f}" r="{pd.w/2:.3f}" fill="{P["pad"]}"/>')
                if pd.drill:
                    o.append(f'<circle cx="{cx:.3f}" cy="{cy:.3f}" r="{pd.drill/2:.3f}" fill="{P["hole"]}"/>')
            else:
                o.append(rect(pd.x, pd.y, pd.w, pd.h, fill=P["pad"], fill_opacity=0.45 if dnp else 1))
        if ghost:
            continue
        bw, bh = p.fp.body
        ox, oy = p.fp.body_off
        fill = getattr(p, "fill", None) or P["body"]
        o.append(rect(ox, oy, bw, bh, fill=fill, fill_opacity=0.25 if dnp else 0.96, stroke=P["body_edge"], stroke_width=0.07,
                      stroke_dasharray="0.3 0.25" if dnp else "none"))
        for (kind, ex, ey, ew, eh, lab) in p.fp.extras:
            col = {"antenna": P["keep"], "metal": P["metal"], "port": P["metal"], "patch": "#b9b3a4", "mark": P["silk"]}.get(kind, P["metal"])
            op = 0.22 if kind == "antenna" else 0.9
            if kind == "port_round":
                cx, cy = tr(ex, ey)
                o.append(f'<circle cx="{cx:.3f}" cy="{cy:.3f}" r="{ew/2:.3f}" fill="{P["metal"]}" fill-opacity="0.9"/>')
                o.append(f'<circle cx="{cx:.3f}" cy="{cy:.3f}" r="{ew/5:.3f}" fill="{P["hole"]}"/>')
            else:
                o.append(rect(ex, ey, ew, eh, fill=col, fill_opacity=op, stroke=col, stroke_width=0.05))
        if p.fp.pin1 and not dnp:
            cx, cy = tr(*p.fp.pin1)
            o.append(f'<circle cx="{cx:.3f}" cy="{cy:.3f}" r="0.16" fill="{P["silk"]}"/>')
        if labels:
            x0, y0, x1, y1 = p.bbox()
            big = min(bw, bh) >= 2.2
            cx, cy = tr(ox, oy)
            if big:
                fs = max(0.75, min(1.5, min(bw, bh) * 0.24))
                o.append(f'<text x="{cx:.2f}" y="{cy+fs*0.36:.2f}" fill="{P["silk"]}" font-size="{fs:.2f}" text-anchor="middle" '
                         f'font-weight="600">{_esc(p.ref)}</text>')
                lab = getattr(p, "label", None)
                if lab and min(bw, bh) >= 4.5:
                    o.append(f'<text x="{cx:.2f}" y="{cy+fs*0.36+fs*0.95:.2f}" fill="{P["dim"]}" font-size="{fs*0.62:.2f}" '
                             f'text-anchor="middle">{_esc(lab)}</text>')
    # dimensions
    if dims:
        dcol = P["dim"]
        y = Y(0) + 4.2
        xa, xb = sorted((X(0), X(W)))
        o.append(f'<path d="M{xa:.2f} {y:.2f} H{xb:.2f} M{xa:.2f} {y-0.8:.2f} V{y+0.8:.2f} M{xb:.2f} {y-0.8:.2f} V{y+0.8:.2f}" '
                 f'stroke="{dcol}" stroke-width="0.08" fill="none"/>')
        o.append(f'<text x="{(xa+xb)/2:.2f}" y="{y-0.7:.2f}" fill="{dcol}" font-size="1.5" text-anchor="middle">{W:g} mm</text>')
        x = xb + 4.2
        o.append(f'<path d="M{x:.2f} {Y(0):.2f} V{Y(H):.2f} M{x-0.8:.2f} {Y(0):.2f} H{x+0.8:.2f} M{x-0.8:.2f} {Y(H):.2f} H{x+0.8:.2f}" '
                 f'stroke="{dcol}" stroke-width="0.08" fill="none"/>')
        o.append(f'<text x="{x+0.9:.2f}" y="{(Y(0)+Y(H))/2:.2f}" fill="{dcol}" font-size="1.5" '
                 f'transform="rotate(-90 {x+0.9:.2f} {(Y(0)+Y(H))/2:.2f})" text-anchor="middle" dy="1.6">{H:g} mm</text>')
        fwd = "FORWARD" if side == "top" else "FORWARD"
        ax = xb - 1 if side == "top" else xa + 1
        dirn = 1 if side == "top" else -1
        yy = Y(H) - 2.6
        o.append(f'<path d="M{ax-dirn*7:.2f} {yy:.2f} H{ax:.2f} m{-dirn*1.2:.2f} -0.7 l{dirn*1.2:.2f} 0.7 l{-dirn*1.2:.2f} 0.7" '
                 f'stroke="{P["accent"]}" stroke-width="0.14" fill="none"/>')
        o.append(f'<text x="{ax-dirn*8:.2f}" y="{yy+0.5:.2f}" fill="{P["accent"]}" font-size="1.3" '
                 f'text-anchor="{"end" if side=="top" else "start"}" letter-spacing="0.14">{fwd}</text>')
    o.append("</svg>")
    return "\n".join(o)


# ---------------------------------------------------------------- schematic sheets
def schematic_svg(board: Board, sheet, title, order=None, columns=3, col_w=96.0, scale=8.0):
    """Label-style schematic: every part is a symbol with its pins, every pin
    carries the name of its net. No wires to trace, nothing implied."""
    INK, MUTE, RAIL, GND_C, PAPER, BOX = "#16191c", "#6b757c", "#b3261e", "#1c5d99", "#fbfaf7", "#ffffff"
    parts = [p for p in board.parts if p.sheet == sheet]
    if order:
        key = {r: i for i, r in enumerate(order)}
        parts.sort(key=lambda p: (key.get(p.ref, 999), _refkey(p.ref)))
    else:
        parts.sort(key=lambda p: _refkey(p.ref))
    big = [p for p in parts if len(p.pins) > 3]
    small = [p for p in parts if len(p.pins) <= 3]
    row = 3.4

    def rail(net):
        return net in RAILS or net.startswith("V") and net[1:2].isalpha() and net.isupper() and len(net) <= 6

    def colour(net):
        if net is None:
            return MUTE
        if net == "GND":
            return GND_C
        return RAIL if rail(net) else INK

    blocks = []  # (height, render function)
    for p in big:
        pins = [(pad, nm, net) for pad, (nm, net) in p.pins.items()]
        # collapse repeated identical ground / no-connect pins into one line
        merged, seen = [], {}
        for pad, nm, net in pins:
            k = (nm, net)
            if k in seen and (net in ("GND", None) or nm in ("GND", "NC", "EP")):
                merged[seen[k]][0].append(pad)
            else:
                seen[k] = len(merged)
                merged.append([[pad], nm, net])
        left = [m for m in merged if _is_left(m[1], m[2])]
        right = [m for m in merged if not _is_left(m[1], m[2])]
        # balance
        while len(left) > len(right) + 1 and left:
            right.append(left.pop())
        n = max(len(left), len(right))
        h = 9.5 + n * row + 2
        blocks.append((h, p, left, right))

    # passive table
    pas_h = 8 + len(small) * row + 2 if small else 0

    # column packing: fill the shortest column first, keeping order
    cols = [[] for _ in range(columns)]
    heights = [0.0] * columns
    for b in blocks:
        i = heights.index(min(heights))
        cols[i].append(b)
        heights[i] += b[0] + 5
    if small:
        i = heights.index(min(heights))
        cols[i].append((pas_h, None, small, None))
        heights[i] += pas_h + 5
    top = 15.0
    W = columns * col_w + 10
    H = top + max(heights) + 4
    o = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W:.1f} {H:.1f}" width="{W*scale:.0f}" height="{H*scale:.0f}" '
         f'font-family="Barlow, \'Segoe UI\', Helvetica, Arial, sans-serif">',
         f'<rect width="{W:.1f}" height="{H:.1f}" fill="{PAPER}"/>',
         f'<text x="6" y="8.6" font-size="4.2" font-weight="600" fill="{INK}">{_esc(title)}</text>',
         f'<path d="M6 11.2 H{W-6:.1f}" stroke="{INK}" stroke-width="0.25"/>']
    mono = "font-family=\"'JetBrains Mono', Consolas, 'Courier New', monospace\""
    for ci, col in enumerate(cols):
        x0 = 6 + ci * col_w
        y = top
        for b in col:
            h, p, left, right = b
            if p is None:  # passives
                o.append(f'<text x="{x0:.1f}" y="{y+3.6:.1f}" font-size="2.5" font-weight="600" fill="{INK}" '
                         f'letter-spacing="0.2">PASSIVES AND SMALL PARTS</text>')
                yy = y + 8.2
                for q in left:
                    pads = list(q.pins.items())
                    a = pads[0][1][1] if pads else None
                    bnet = pads[1][1][1] if len(pads) > 1 else None
                    cnet = pads[2][1][1] if len(pads) > 2 else None
                    dn = ' fill-opacity="0.45"' if q.fit == "dnp" else ""
                    o.append(f'<text x="{x0:.1f}" y="{yy:.1f}" font-size="2.3" font-weight="600" fill="{INK}"{dn}>{_esc(q.ref)}</text>')
                    o.append(f'<text x="{x0+9.5:.1f}" y="{yy:.1f}" font-size="2.2" fill="{INK}"{dn}>{_esc(q.value)}</text>')
                    xn = x0 + 31
                    if len(pads) == 3:
                        for k, (pad, (nm, net)) in enumerate(pads):
                            xx = xn + k * 19.5
                            o.append(f'<text x="{xx:.1f}" y="{yy:.1f}" font-size="1.8" fill="{MUTE}"{dn}>{_esc(nm)}</text>')
                            o.append(f'<text x="{xx+2.0+1.0*len(nm):.1f}" y="{yy:.1f}" font-size="2.0" {mono} fill="{colour(net)}"{dn}>{_esc(net or "n/c")}</text>')
                    else:
                        o.append(f'<text x="{xn:.1f}" y="{yy:.1f}" font-size="2.1" {mono} fill="{colour(a)}"{dn}>{_esc(a or "n/c")}</text>')
                        if len(pads) > 1:
                            o.append(f'<text x="{xn+25:.1f}" y="{yy:.1f}" font-size="2.1" fill="{MUTE}"{dn}>to</text>')
                            o.append(f'<text x="{xn+29.5:.1f}" y="{yy:.1f}" font-size="2.1" {mono} fill="{colour(bnet)}"{dn}>{_esc(bnet or "n/c")}</text>')
                    if q.fit == "dnp":
                        o.append(f'<text x="{x0+col_w-8:.1f}" y="{yy:.1f}" font-size="1.8" fill="{MUTE}" text-anchor="end">{"bare pad" if q.fp.name == "testpad" else "not fitted"}</text>')
                    yy += row
                y += h + 5
                continue
            bx, bw_ = x0 + 26, col_w - 62
            n = max(len(left), len(right))
            by, bh_ = y + 8.5, n * row + 2
            o.append(f'<text x="{x0:.1f}" y="{y+3.6:.1f}" font-size="2.9" font-weight="600" fill="{INK}">{_esc(p.ref)}</text>')
            o.append(f'<text x="{x0+9:.1f}" y="{y+3.6:.1f}" font-size="2.5" fill="{INK}">{_esc(p.value)}</text>')
            if p.desc:
                o.append(f'<text x="{x0:.1f}" y="{y+6.7:.1f}" font-size="1.9" fill="{MUTE}">{_esc(p.desc)}</text>')
            o.append(f'<rect x="{bx:.1f}" y="{by:.1f}" width="{bw_:.1f}" height="{bh_:.1f}" fill="{BOX}" stroke="{INK}" stroke-width="0.25"/>')
            for sidei, group in ((0, left), (1, right)):
                for i, (pads, nm, net) in enumerate(group):
                    py = by + 1 + row * i + row * 0.62
                    padtxt = ",".join(pads) if len(",".join(pads)) <= 5 else f"x{len(pads)}"
                    c = colour(net)
                    if sidei == 0:
                        o.append(f'<path d="M{bx-4:.1f} {py-0.8:.1f} H{bx:.1f}" stroke="{INK}" stroke-width="0.2"/>')
                        o.append(f'<text x="{bx+1:.1f}" y="{py:.1f}" font-size="2.0" fill="{INK}">{_esc(nm)}</text>')
                        o.append(f'<text x="{bx-0.6:.1f}" y="{py-1.2:.1f}" font-size="1.35" fill="{MUTE}" text-anchor="end">{_esc(padtxt)}</text>')
                        o.append(f'<text x="{bx-5:.1f}" y="{py:.1f}" font-size="2.05" {mono} fill="{c}" text-anchor="end">{_esc(net or "n/c")}</text>')
                    else:
                        o.append(f'<path d="M{bx+bw_:.1f} {py-0.8:.1f} H{bx+bw_+4:.1f}" stroke="{INK}" stroke-width="0.2"/>')
                        o.append(f'<text x="{bx+bw_-1:.1f}" y="{py:.1f}" font-size="2.0" fill="{INK}" text-anchor="end">{_esc(nm)}</text>')
                        o.append(f'<text x="{bx+bw_+0.6:.1f}" y="{py-1.2:.1f}" font-size="1.35" fill="{MUTE}">{_esc(padtxt)}</text>')
                        o.append(f'<text x="{bx+bw_+5:.1f}" y="{py:.1f}" font-size="2.05" {mono} fill="{c}">{_esc(net or "n/c")}</text>')
            y += h + 5
    o.append("</svg>")
    return "\n".join(o)


RAILS = {"VBUS", "VSYS", "VBAT", "3V3", "3V3_A", "3V3_G", "5V", "V_BCKP", "V_LSR", "VINA"}
_LEFT_HINT = ("VIN", "VDD", "VCC", "IN", "VBUS", "EN", "GND", "VSS", "BAT", "V_", "VBAT", "3V3", "AVDD", "PVDD", "VINA",
              "RESV", "NC", "CE", "TS", "ISET", "ILIM", "TMR", "ITERM", "PS", "EP", "SHLD", "SHIELD", "CC")


def _is_left(name, net):
    n = name.upper()
    return any(n.startswith(h) for h in _LEFT_HINT)
