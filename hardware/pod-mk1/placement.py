"""Dimensioned placement drawing of the MK1 test box: where each module sits, from above and from the side.

    python placement.py       # writes preview/placement.png

Every size comes from the parameters in generate.py, so the drawing follows the model. CadQuery is not
needed: only generate.py's numbers are read.
"""
import math
import os
import sys
import types

try:
    import cadquery  # noqa: F401
except ImportError:                      # generate.py's parameters don't need it
    sys.modules["cadquery"] = types.ModuleType("cadquery")

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Circle, FancyBboxPatch, PathPatch, Rectangle
from matplotlib.path import Path

import generate as g

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "preview", "placement.png")
FONT = "DejaVu Sans"
INK, MUTED, BG, PANEL = "#1d2228", "#7b848d", "#f4f5f2", "#ffffff"
SHELL, SEAT, FLOOR_CUT = "#c9ccc8", "#9da19c", "#ffffff"
COL = {"esp": "#2f6690", "laser": "#9a5b2e", "bmp": "#2e7d4f", "matek": "#3f5fb0", "sht": "#7d4a9e"}
HOLDER_FC = "#f2b48c"


# ------------------------------------------------------------------ the numbers, from generate.py
E, CAN = g.ESP, g.CAN
ESP_X = (g.ESP_X0, g.ESP_X0 + E["l"])
CAN_X0 = ESP_X[1] - CAN["module_l"] + 0.7
PED = (CAN_X0 + 0.3, CAN_X0 + CAN["l"] - 0.3, CAN["w"] / 2 - 0.4)       # x0, x1, half width
END_STOP_X = ESP_X[1] + g.CL

LZ, LA, CR = g.LZ, g.LASER, g.CRADLE
CR_X = (LZ["xc"] - CR["ix"] / 2 - CR["wall"], LZ["xc"] + CR["ix"] / 2 + CR["wall"])
CR_HY = CR["iy"] / 2 + CR["wall"]

B = g.BMP
BMP_X = (B["x0"], B["x0"] + B["lx"])
BMP_SEAT = (g.BMP_PIN_X + 3.0, BMP_X[1] - 0.5, B["wy"] / 2 - 6.5)

M = g.MATEK
M_XC, M_PIN_Y, M_Y0, M_BODY_Y0, _, M_BARBS = g.matek_geom()
MATEK_X = (M["x0"], M["x0"] + M["l"])
MATEK_SEAT = (M["x0"] + 1.0, MATEK_X[1] - 1.0, -M["w"] + M["pin_y"] + 1.5, M["pin_y"] - 4.0)

IN = g.IN


# ------------------------------------------------------------------ drawing helpers
def outline(off):
    """The box's plan outline, grown by off: square-ish tail at x0, round nose at x1."""
    x0, x1 = IN["x0"] - off, IN["x1"] + off
    y0, y1 = IN["y0"] - off, IN["y1"] + off
    rt, rn = IN["r_tail"] + off, IN["r_nose"] + off
    pts = []

    def arc(cx, cy, r, a0, a1):
        for i in range(17):
            a = math.radians(a0 + (a1 - a0) * i / 16)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))

    arc(x1 - rn, y0 + rn, rn, -90, 0)
    arc(x1 - rn, y1 - rn, rn, 0, 90)
    arc(x0 + rt, y1 - rt, rt, 90, 180)
    arc(x0 + rt, y0 + rt, rt, 180, 270)
    return Path(pts + [pts[0]], closed=True)


def rect(ax, x0, y0, x1, y1, fc, ec=INK, lw=0.8, ls="-", alpha=1.0, z=2):
    ax.add_patch(Rectangle((min(x0, x1), min(y0, y1)), abs(x1 - x0), abs(y1 - y0),
                           fc=fc, ec=ec, lw=lw, ls=ls, alpha=alpha, zorder=z))


def board(ax, x0, y0, x1, y1, key, z=4):
    rect(ax, x0, y0, x1, y1, COL[key], ec=COL[key], lw=1.4, alpha=0.18, z=z)
    rect(ax, x0, y0, x1, y1, "none", ec=COL[key], lw=1.4, z=z + 0.1)


def dim(ax, a, b, at, text, horizontal=True, ext_from=None, size=7.5, side=1):
    """A dimension between a and b, drawn at 'at' (y for a horizontal dimension, x for a vertical one)."""
    kw = dict(arrowstyle="<|-|>", lw=0.7, color=INK, shrinkA=0, shrinkB=0, mutation_scale=7)
    if horizontal:
        ax.annotate("", (a, at), (b, at), arrowprops=kw, zorder=6)
        if ext_from is not None:
            for x, y0 in zip((a, b), ext_from):
                ax.plot([x, x], [y0, at + 1.2 * math.copysign(1, at - y0)], color=MUTED, lw=0.5, zorder=5)
        ax.text((a + b) / 2, at + 1.1 * side, text, ha="center", va="bottom" if side > 0 else "top",
                fontsize=size, color=INK, family=FONT, zorder=7,
                bbox=dict(fc=PANEL, ec="none", pad=0.6))
    else:
        ax.annotate("", (at, a), (at, b), arrowprops=kw, zorder=6)
        if ext_from is not None:
            for y, x0 in zip((a, b), ext_from):
                ax.plot([x0, at + 1.2 * math.copysign(1, at - x0)], [y, y], color=MUTED, lw=0.5, zorder=5)
        ax.text(at + 1.1 * side, (a + b) / 2, text, ha="left" if side > 0 else "right", va="center",
                fontsize=size, color=INK, family=FONT, zorder=7,
                bbox=dict(fc=PANEL, ec="none", pad=0.6))


def label(ax, xy, text, xytext, color=INK, size=8.5, bold=False):
    ax.annotate(text, xy, xytext, fontsize=size, color=color, family=FONT,
                fontweight="bold" if bold else "normal", ha="center", va="center", zorder=8,
                arrowprops=dict(arrowstyle="-", lw=0.6, color=color, shrinkA=2, shrinkB=0),
                bbox=dict(fc=PANEL, ec="none", pad=0.8))


def f(v):
    return f"{v:.1f}".rstrip("0").rstrip(".")


# ------------------------------------------------------------------ plan, from above, nose right
def draw_plan(ax):
    ax.add_patch(PathPatch(outline(g.WALL), fc=SHELL, ec=INK, lw=1.0, zorder=1))
    ax.add_patch(PathPatch(outline(0), fc=PANEL, ec=INK, lw=0.8, zorder=1.1))

    # USB port through the tail wall
    rect(ax, -g.WALL - 0.3, -g.USB_PORT["w"] / 2, 0.2, g.USB_PORT["w"] / 2, PANEL, lw=0.6, z=1.2)

    # lid bosses
    for x, y in g.BOSSES:
        ax.add_patch(Circle((x, y), g.BOSS_D / 2, fc=SHELL, ec=INK, lw=0.7, zorder=1.5))
        ax.add_patch(Circle((x, y), g.INSERT_D / 2, fc=PANEL, ec=INK, lw=0.5, zorder=1.6))

    # printed seats
    rect(ax, PED[0], -PED[2], PED[1], PED[2], SEAT, z=1.8)
    for s in (-1, 1):
        y_in = s * (E["w"] / 2 + g.CL)
        rect(ax, 30.0, y_in, 44.0, y_in + s * 1.6, SEAT, z=1.8)
    rect(ax, END_STOP_X, -8.0, END_STOP_X + 1.6, 8.0, SEAT, z=1.8)
    rect(ax, CR_X[0], -CR_HY, CR_X[1], CR_HY, SEAT, z=1.8)
    rect(ax, LZ["xc"] - CR["ix"] / 2, -CR["iy"] / 2, LZ["xc"] + CR["ix"] / 2, CR["iy"] / 2, PANEL, z=1.85)
    wx, wy = g.WINDOW
    rect(ax, LZ["xc"] - wx / 2, -wy / 2, LZ["xc"] + wx / 2, wy / 2, "none", ec=MUTED, ls="--", lw=0.7, z=1.9)
    for s in (-1, 1):
        ty = s * (CR["iy"] / 2 + CR["wall"] + 1.6)
        rect(ax, LZ["xc"] - 2.0, ty - 0.8, LZ["xc"] + 2.0, ty + 0.8, INK, lw=0.4, z=1.9)
    rect(ax, BMP_SEAT[0], -BMP_SEAT[2], BMP_SEAT[1], BMP_SEAT[2], SEAT, z=1.8)
    rect(ax, MATEK_SEAT[0], MATEK_SEAT[2], MATEK_SEAT[1], MATEK_SEAT[3], SEAT, z=1.8)

    # ESP32, upside down: pins up, the WROOM can under the board
    board(ax, ESP_X[0], -E["w"] / 2, ESP_X[1], E["w"] / 2, "esp")
    rect(ax, CAN_X0, -CAN["w"] / 2, CAN_X0 + CAN["l"], CAN["w"] / 2, "none", ec=COL["esp"], ls=":", lw=1.0, z=4.2)
    rect(ax, 0.0, -g.USB_RX["w"] / 2, g.USB_RX["d"], g.USB_RX["w"] / 2, "none", ec=COL["esp"], lw=0.9, z=4.2)
    for row in ("3V3", "VIN"):
        for n in range(1, 16):
            x, y = g.esp_pin(row, n)
            ax.add_patch(Circle((x, y), 0.55, fc=COL["esp"], ec="none", zorder=4.3))
    x1, y1 = g.esp_pin("3V3", 1)
    ax.add_patch(Circle((x1, y1), 1.5, fc="none", ec="#c0392b", lw=1.1, zorder=4.4))
    ax.text(26.0, -9.4, "3V3 row", ha="center", fontsize=7, color=COL["esp"], family=FONT, zorder=5)
    ax.text(26.0, 9.4, "VIN row", ha="center", va="top", fontsize=7, color=COL["esp"], family=FONT, zorder=5)

    # laser, lens down in its cradle
    board(ax, LZ["xc"] - LA["b"] / 2, -LA["a"] / 2, LZ["xc"] + LA["b"] / 2, LA["a"] / 2, "laser")
    px, py, _ = LA["plug"]
    rect(ax, LZ["xc"] - px / 2, -py / 2, LZ["xc"] + px / 2, py / 2, PANEL, ec=COL["laser"], lw=0.9, z=4.3)

    # BMP585, label up; STEMMA QT sockets at the two side edges
    board(ax, BMP_X[0], -B["wy"] / 2, BMP_X[1], B["wy"] / 2, "bmp")
    xm = BMP_X[0] + B["lx"] / 2
    for s in (-1, 1):
        rect(ax, xm - 3.0, s * (B["wy"] / 2 - 0.7), xm + 3.0, s * (B["wy"] / 2 - 5.65), PANEL, ec=COL["bmp"], lw=0.9, z=4.3)
    ax.add_patch(Circle((xm, 0.0), 1.6, fc=COL["bmp"], ec="none", zorder=4.3))
    for k in range(-3, 5):
        ax.add_patch(Circle((g.BMP_PIN_X, k * g.P - 1.27), 0.45, fc=COL["bmp"], ec="none", zorder=4.3))

    # Matek, label up; header along the left edge, barbs to the right wall
    board(ax, MATEK_X[0], M_Y0, MATEK_X[1], M_Y0 + M["w"], "matek")
    bl, bw, _ = M["body"]
    rect(ax, M_XC - bl / 2, M_BODY_Y0, M_XC + bl / 2, M_BODY_Y0 + bw, PANEL, ec=COL["matek"], lw=0.9, z=4.3)
    for bx, _ in M_BARBS:
        rect(ax, bx - M["barb_d"] / 2, M_BODY_Y0, bx + M["barb_d"] / 2, M_BODY_Y0 - M["barb_l"], COL["matek"],
             ec=COL["matek"], lw=0.6, z=4.3)
    for n in range(1, 7):
        ax.add_patch(Circle((g.matek_pin_x(n), M_PIN_Y), 0.55, fc=COL["matek"], ec="none", zorder=4.3))

    # names
    label(ax, (14.0, 3.0), "ESP32\nupside down, pins up", (14.0, 33.0), COL["esp"], bold=True)
    label(ax, (LZ["xc"], 6.0), "Laser\nlens down", (LZ["xc"], 33.0), COL["laser"], bold=True)
    label(ax, (xm + 4.0, 5.0), "BMP585\nlabel up", (xm, 33.0), COL["bmp"], bold=True)
    label(ax, (MATEK_X[1] - 3.0, 8.0), "Matek ASPD-4525\nlabel up", (MATEK_X[1] - 4.0, 33.0), COL["matek"], bold=True)
    label(ax, (x1, y1 - 1.5), "pin 1 = 3V3\n(mark it)", (8.0, -31.5), "#c0392b", size=7)
    label(ax, (-1.2, 0.0), "USB-C port", (-12.0, -8.0), MUTED, size=7)
    label(ax, (36.0, -PED[2] + 2.0), "pedestal under the can\n(foam tape)", (30.0, -31.5), MUTED, size=7)
    label(ax, (LZ["xc"] - 1.5, -CR["iy"] / 2 - CR["wall"] - 1.6), "cable-tie slots,\nwindow in floor (dashed)",
          (LZ["xc"], -31.5), MUTED, size=7)
    label(ax, (xm, -B["wy"] / 2 + 3.0), "STEMMA QT\nsockets, both sides", (xm + 1.0, -31.5), COL["bmp"], size=7)
    label(ax, (M_BARBS[0][0], M_BODY_Y0 - M["barb_l"]), "hose barbs\n→ right wall", (MATEK_X[1] - 3.0, -31.5),
          COL["matek"], size=7)

    # dimensions along x (from the inside of the tail wall)
    y_d = -41.0
    edges = [0.0, ESP_X[0], ESP_X[1], CR_X[0], CR_X[1], BMP_X[0], BMP_X[1], MATEK_X[0], MATEK_X[1], IN["x1"]]
    for x in edges:
        ax.plot([x, x], [y_d - 1.0, y_d + 1.5], color=MUTED, lw=0.5, zorder=5)
    for (a, b, t) in [(ESP_X[0], ESP_X[1], f"ESP32 {f(ESP_X[0])}–{f(ESP_X[1])}"),
                      (CR_X[0], CR_X[1], f"cradle {f(CR_X[0])}–{f(CR_X[1])}"),
                      (BMP_X[0], BMP_X[1], f"{f(BMP_X[0])}–{f(BMP_X[1])}"),
                      (MATEK_X[0], MATEK_X[1], f"{f(MATEK_X[0])}–{f(MATEK_X[1])}")]:
        dim(ax, a, b, y_d, t, side=-1, size=7)
    dim(ax, 0.0, IN["x1"], y_d - 7.0, f"inside length {f(IN['x1'])}", side=-1)
    ax.plot([0, 0], [y_d - 8.0, IN["y0"]], color=MUTED, lw=0.5, zorder=5)
    ax.plot([IN["x1"], IN["x1"]], [y_d - 8.0, -6.0], color=MUTED, lw=0.5, zorder=5)

    # dimensions across (y from the centre line)
    x_d = IN["x1"] + 7.0
    dim(ax, IN["y0"], IN["y1"], x_d + 8.0, f"inside\n{f(IN['y1'] - IN['y0'])}", horizontal=False, size=7)
    dim(ax, M_Y0, M_Y0 + M["w"], x_d, f"Matek {f(M['w'])}\n{f(M_Y0)} to +{f(M_Y0 + M['w'])}",
        horizontal=False, ext_from=(MATEK_X[1], MATEK_X[1]), size=7)
    ax.axhline(0.0, color=MUTED, lw=0.5, ls=(0, (8, 3, 1, 3)), zorder=1.95)
    ax.text(IN["x1"] + 1.0, 0.6, "centre line", fontsize=6.5, color=MUTED, family=FONT, zorder=5)
    ax.text(ESP_X[1] - 1.0, -E["w"] / 2 + 1.0, f"{f(E['l'])} × {f(E['w'])}", fontsize=6.5, color=COL["esp"],
            family=FONT, ha="right", va="bottom", zorder=5)
    ax.text(LZ["xc"], -LA["a"] / 2 + 1.2, f"{f(LA['b'])} × {f(LA['a'])}", fontsize=6.5, color=COL["laser"],
            family=FONT, ha="center", va="bottom", zorder=5)
    ax.text(xm, -2.6, f"{f(B['lx'])} × {f(B['wy'])}", fontsize=6.5, color=COL["bmp"],
            family=FONT, ha="center", va="top", zorder=5)

    ax.annotate("NOSE", (IN["x1"] + 13.0, 22.0), (IN["x1"] + 1.0, 22.0), fontsize=8, color=MUTED, family=FONT,
                va="center", arrowprops=dict(arrowstyle="-|>", color=MUTED, lw=0.8))
    ax.text(-g.WALL - 1.0, 27.0, "TAIL", fontsize=8, color=MUTED, family=FONT, va="center")
    ax.text(IN["x1"] + 1.0, -25.5, "RIGHT WALL", fontsize=6.5, color=MUTED, family=FONT, va="center")
    ax.text(IN["x1"] + 1.0, 25.5, "LEFT WALL", fontsize=6.5, color=MUTED, family=FONT, va="center")

    ax.set_xlim(-22, IN["x1"] + 30)
    ax.set_ylim(-52, 40)
    ax.set_aspect("equal")
    ax.axis("off")
    ax.set_title("From above, lid off", loc="left", fontsize=10, color=INK, family=FONT, fontweight="bold")


# ------------------------------------------------------------------ elevation, seen from the right wall
def draw_side(ax):
    zt = g.H_IN
    rect(ax, -g.WALL, -g.FLOOR, IN["x1"] + g.WALL, 0.0, SHELL, lw=0.8, z=1)
    rect(ax, -g.WALL, -g.FLOOR, 0.0, zt, SHELL, lw=0.8, z=1)
    rect(ax, IN["x1"], -g.FLOOR, IN["x1"] + g.WALL, zt, SHELL, lw=0.8, z=1)
    rect(ax, -g.WALL, zt, IN["x1"] + g.WALL, zt + g.LID_T, "none", ec=MUTED, ls="--", lw=0.7, z=1)
    ax.text(IN["x1"] / 2, zt + g.LID_T / 2, "lid", fontsize=7, color=MUTED, family=FONT, ha="center", va="center")
    # USB port in the tail wall
    rect(ax, -g.WALL - 0.2, g.USB_Z - g.USB_PORT["h"] / 2, 0.1, g.USB_Z + g.USB_PORT["h"] / 2, PANEL, lw=0.5, z=1.2)
    # window under the laser
    rect(ax, LZ["xc"] - g.WINDOW[0] / 2, -g.FLOOR - 0.05, LZ["xc"] + g.WINDOW[0] / 2, 0.05, PANEL, ec="none", z=1.2)

    # seats
    rect(ax, PED[0], 0, PED[1], g.PED_H, SEAT, z=1.8)
    rect(ax, 30.0, 0, 44.0, g.ESP_BACK - 0.4, SEAT, lw=0.5, alpha=0.45, z=1.7)
    rect(ax, END_STOP_X, 0, END_STOP_X + 1.6, g.ESP_BACK - 0.4, SEAT, z=1.8)
    rect(ax, CR_X[0], 0, CR_X[1], CR["h"], SEAT, alpha=0.6, z=1.8)
    rect(ax, BMP_SEAT[0], 0, BMP_SEAT[1], B["z"], SEAT, z=1.8)
    rect(ax, MATEK_SEAT[0], 0, MATEK_SEAT[1], M["z"], SEAT, z=1.8)

    # ESP32 stack: tape, can, module, board, headers
    rect(ax, CAN_X0 + 0.5, g.PED_H, CAN_X0 + CAN["l"] - 0.5, g.PED_H + g.TAPE, "#e8d9a8", lw=0.5, z=3)
    board(ax, CAN_X0, g.PED_H + g.TAPE, CAN_X0 + CAN["l"], g.ESP_FACE - CAN["module_t"], "esp")
    board(ax, ESP_X[1] - CAN["module_l"], g.ESP_FACE - CAN["module_t"], ESP_X[1], g.ESP_FACE, "esp")
    board(ax, ESP_X[0], g.ESP_FACE, ESP_X[1], g.ESP_BACK, "esp")
    rect(ax, 0.0, g.ESP_FACE - g.USB_RX["h"], g.USB_RX["d"], g.ESP_FACE, "none", ec=COL["esp"], lw=0.9, z=4.2)
    hz = g.ESP_BACK + g.HDR_SPACER
    rect(ax, g.esp_pin("3V3", 1)[0] - 1.27, g.ESP_BACK, g.esp_pin("3V3", 15)[0] + 1.27, hz, INK, lw=0.4, z=4)
    for n in range(1, 16):
        x, _ = g.esp_pin("3V3", n)
        ax.plot([x, x], [hz, hz + g.HDR_PIN], color="#b8962e", lw=1.0, zorder=4)

    # laser and its plug
    board(ax, LZ["xc"] - LA["b"] / 2, 0.0, LZ["xc"] + LA["b"] / 2, LA["depth"], "laser")
    px, _, pz = LA["plug"]
    rect(ax, LZ["xc"] - px / 2, LA["depth"], LZ["xc"] + px / 2, LA["depth"] + pz, PANEL, ec=COL["laser"], z=4.3)

    # BMP585: board, QT socket, unused header pins hanging at the tail edge
    board(ax, BMP_X[0], B["z"], BMP_X[1], B["z"] + B["t"], "bmp")
    xm = BMP_X[0] + B["lx"] / 2
    rect(ax, xm - 3.0, B["z"] + B["t"], xm + 3.0, B["z"] + B["t"] + 2.96, PANEL, ec=COL["bmp"], z=4.3)
    rect(ax, g.BMP_PIN_X - 1.27, B["z"] - g.HDR_SPACER, g.BMP_PIN_X + 1.27, B["z"], INK, lw=0.4, z=4)
    ax.plot([g.BMP_PIN_X] * 2, [B["z"] - g.HDR_SPACER - g.HDR_PIN, B["z"] - g.HDR_SPACER], color="#b8962e",
            lw=1.0, zorder=4)

    # Matek: board, sensor, barbs, pins hanging beside the seat
    board(ax, MATEK_X[0], M["z"], MATEK_X[1], M["z"] + M["t"], "matek")
    bl, _, bh = M["body"]
    rect(ax, M_XC - bl / 2, M["z"] + M["t"], M_XC + bl / 2, M["z"] + M["t"] + bh, PANEL, ec=COL["matek"], z=4.3)
    for bx, _ in M_BARBS:
        ax.add_patch(Circle((bx, M["z"] + M["t"] + bh / 2), M["barb_d"] / 2, fc=COL["matek"], ec="none", zorder=4.4))
    hz = M["z"] - g.HDR_SPACER
    rect(ax, g.matek_pin_x(1) - 1.27, hz, g.matek_pin_x(6) + 1.27, M["z"], INK, lw=0.4, alpha=0.5, z=1.75)
    for n in range(1, 7):
        x = g.matek_pin_x(n)
        ax.plot([x, x], [hz - g.HDR_PIN, hz], color="#b8962e", lw=1.0, alpha=0.6, zorder=1.75)

    # heights
    for (x, h, t) in [(PED[1] + 0.5, g.PED_H, f"{f(g.PED_H)}"),
                      (CR_X[1] + 0.5, CR["h"], f"{f(CR['h'])}"),
                      (BMP_SEAT[1] + 0.5, B["z"], f"{f(B['z'])}"),
                      (MATEK_SEAT[1] + 0.5, M["z"], f"{f(M['z'])}")]:
        dim(ax, 0.0, h, x + 1.5, t, horizontal=False, size=7)
    dim(ax, 0.0, zt, IN["x1"] + g.WALL + 6.0, f"inside {f(zt)}", horizontal=False, size=7)
    ax.text(g.USB_RX["d"] + 1.5, 3.2, f"board {f(g.ESP_FACE)}–{f(g.ESP_BACK)}", fontsize=6.5,
            color=COL["esp"], family=FONT, va="center", zorder=7)
    ax.text(ESP_X[0] + 9.0, g.ESP_BACK + g.HDR_SPACER + g.HDR_PIN + 0.8,
            f"pin tips {f(g.ESP_BACK + g.HDR_SPACER + g.HDR_PIN)}", fontsize=6.5, color=COL["esp"], family=FONT,
            va="bottom", zorder=7)
    ax.text(LZ["xc"], LA["depth"] + pz + 0.8, f"plug top {f(LA['depth'] + pz)}", fontsize=6.5, color=COL["laser"],
            family=FONT, ha="center", va="bottom", zorder=7)
    ax.text(M_XC, M["z"] + M["t"] + bh + 0.8, f"sensor top {f(M['z'] + M['t'] + bh)}", fontsize=6.5,
            color=COL["matek"], family=FONT, ha="center", va="bottom", zorder=7)
    ax.text(xm, B["z"] + B["t"] + 3.6, "QT socket", fontsize=6.5, color=COL["bmp"], family=FONT, ha="center",
            va="bottom", zorder=7)

    ax.set_xlim(-22, IN["x1"] + 30)
    ax.set_ylim(-6, zt + g.LID_T + 4)
    ax.set_aspect("equal")
    ax.axis("off")
    ax.set_title("From the right wall, heights above the inside floor", loc="left", fontsize=10, color=INK,
                 family=FONT, fontweight="bold")


# ------------------------------------------------------------------ the optional SHT41 outside the left wall
H, S, CS = g.HOLDER, g.SHT, g.CABLE_SLOT
PLATE_Y = (g.WALL_OUT, g.WALL_OUT + H["t"])
GROOVE_Y = (g.SHT_Y - 0.15, g.SHT_Y + S["t"] + 0.15)
RAIL_Y = (GROOVE_Y[0] - H["lip"], GROOVE_Y[1] + H["lip"])
SHT_Z = (S["z0"], S["z0"] + S["h"])
ROOF_Z0 = H["z1"] - H["roof"]


def slot(ax, xc, zc, length, height, fc, ec=INK, lw=0.7, ls="-", z=3):
    r = height / 2
    ax.add_patch(FancyBboxPatch((xc - length / 2 + r, zc - r), length - 2 * r, height,
                                boxstyle=f"round,pad=0,rounding_size={r}", fc=fc, ec=ec, lw=lw, ls=ls, zorder=z))


def draw_sht_side(ax):
    """The left wall from outside: the nose is on the left, as you see it standing there."""
    zt = g.H_IN
    rect(ax, 70.0, -g.FLOOR, IN["x1"] + g.WALL, zt, SHELL, lw=0.8, z=1)
    rect(ax, 70.0, zt, IN["x1"] + g.WALL, zt + g.LID_T, "none", ec=MUTED, ls="--", lw=0.7, z=1)
    ax.text(97.0, zt + g.LID_T / 2, "lid", fontsize=7, color=MUTED, family=FONT, ha="center", va="center")
    for zz in (24.0, 28.0, 32.0):
        slot(ax, B["x0"] + B["lx"] / 2, zz, 16.0, 2.0, PANEL, lw=0.6, z=1.5)
    ax.text(B["x0"] + B["lx"] / 2, 34.2, "louvres", fontsize=6.5, color=MUTED, family=FONT, ha="center", va="bottom")
    ax.plot([IN["x1"] - IN["r_nose"]] * 2, [-g.FLOOR, zt], color=MUTED, lw=0.5, ls=":", zorder=1.2)
    ax.text(IN["x1"] - IN["r_nose"], zt + g.LID_T + 0.8, "nose curve begins", fontsize=6.5, color=MUTED,
            family=FONT, ha="center", va="bottom")
    rect(ax, H["x0"], H["z0"], H["x1"], H["z1"], HOLDER_FC, lw=0.9, z=2)
    slot(ax, CS["x"], CS["z"], CS["l"] + 1.4, CS["h"] + 1.4, PANEL, lw=0.6, z=2.2)
    slot(ax, CS["x"], CS["z"], CS["l"], CS["h"], SHELL, lw=0.6, z=2.3)
    for x, zz in g.HOLDER_SCREWS:
        ax.add_patch(Circle((x, zz), 3.0, fc=PANEL, ec=INK, lw=0.6, zorder=2.4))
        ax.add_patch(Circle((x, zz), 1.7, fc=SHELL, ec=INK, lw=0.5, zorder=2.5))
    rect(ax, S["x0"], SHT_Z[0], S["x0"] + S["l"], SHT_Z[1], COL["sht"], ec=COL["sht"], lw=1.3, ls="--", alpha=0.12, z=3)
    rect(ax, S["x0"], SHT_Z[0], S["x0"] + S["l"], SHT_Z[1], "none", ec=COL["sht"], lw=1.3, ls="--", z=3.1)
    ax.text(S["x0"] + S["l"] / 2, SHT_Z[1] - 2.0, "SHT41, in the rails", fontsize=7, color=COL["sht"], family=FONT,
            ha="center", va="top", zorder=7, bbox=dict(fc=PANEL, ec="none", pad=0.6, alpha=0.8))

    dim(ax, H["x0"], H["x1"], -7.0, f"holder {f(H['x0'])}–{f(H['x1'])}", side=-1, size=7)
    dim(ax, S["x0"], S["x0"] + S["l"], H["z1"] + 3.5, f"board {f(S['x0'])}–{f(S['x0'] + S['l'])}", size=7)
    dim(ax, SHT_Z[0], SHT_Z[1], H["x1"] + 3.0, f"board\nz {f(SHT_Z[0])}–{f(SHT_Z[1])}", horizontal=False,
        side=-1, size=7)
    label(ax, (CS["x"], CS["z"] - CS["h"] / 2), f"cable slot {f(CS['l'])} × {f(CS['h'])}\nat x {f(CS['x'])}, z {f(CS['z'])}",
          (CS["x"] - 6.0, -15.0), INK, size=7)
    sx = ", ".join(f"({f(x)}, {f(zz)})" for x, zz in g.HOLDER_SCREWS)
    label(ax, g.HOLDER_SCREWS[0], f"M3 × 10, nuts inside\nat x, z {sx}", (H["x0"] - 2.0, -15.0), INK, size=7)
    ax.annotate("NOSE", (IN["x1"] + 12.0, 30.0), (IN["x1"] + 1.0, 30.0), fontsize=8, color=MUTED, family=FONT,
                va="center", ha="right", arrowprops=dict(arrowstyle="-|>", color=MUTED, lw=0.8))
    ax.set_xlim(66, IN["x1"] + 16)
    ax.invert_xaxis()
    ax.set_ylim(-21, zt + g.LID_T + 5)
    ax.set_aspect("equal")
    ax.axis("off")
    ax.set_title("Optional SHT41 holder: the left wall from outside", loc="left", fontsize=10, color=INK,
                 family=FONT, fontweight="bold")


def draw_sht_section(ax):
    """A cut across the holder at the cable slot, seen from the nose: the wall on the left."""
    zt = g.H_IN
    rect(ax, IN["y1"], -g.FLOOR, g.WALL_OUT, zt, SHELL, lw=0.8, z=1)
    rect(ax, 14.0, -g.FLOOR, IN["y1"], 0.0, SHELL, lw=0.8, z=1)
    ax.text(18.0, 30.0, "inside", fontsize=7, color=MUTED, family=FONT, ha="center")
    rect(ax, IN["y1"] - 0.05, CS["z"] - CS["h"] / 2, g.WALL_OUT + 0.05, CS["z"] + CS["h"] / 2, PANEL, ec="none", z=1.1)
    hz = H["t"]
    rect(ax, PLATE_Y[0], H["z0"], PLATE_Y[1], H["z1"], HOLDER_FC, lw=0.9, z=2)
    rect(ax, PLATE_Y[0] - 0.05, CS["z"] - CS["h"] / 2 - 0.7, PLATE_Y[1] + 0.05, CS["z"] + CS["h"] / 2 + 0.7, PANEL,
         ec="none", z=2.05)
    rect(ax, PLATE_Y[1], ROOF_Z0, RAIL_Y[1], H["z1"], HOLDER_FC, lw=0.9, z=2)                       # roof
    rb1 = SHT_Z[0] + H["groove"]
    rt0 = SHT_Z[1] - H["groove"]
    for (a, b) in ((RAIL_Y[0], GROOVE_Y[0]), (GROOVE_Y[1], RAIL_Y[1])):
        rect(ax, a, rt0, b, ROOF_Z0, HOLDER_FC, lw=0.9, z=2)                                      # top rail lips
        rect(ax, a, SHT_Z[0], b, rb1, HOLDER_FC, lw=0.9, z=2)                                     # bottom rail lips
    rect(ax, RAIL_Y[0], H["z0"], RAIL_Y[1], SHT_Z[0], HOLDER_FC, lw=0.9, z=2)
    board(ax, g.SHT_Y, SHT_Z[0], g.SHT_Y + S["t"], SHT_Z[1], "sht")
    zc = (SHT_Z[0] + SHT_Z[1]) / 2
    rect(ax, g.SHT_Y - 0.5, zc - 0.75, g.SHT_Y, zc + 0.75, COL["sht"], ec=COL["sht"], lw=0.8, z=4.2)
    xs, zs = g.HOLDER_SCREWS[1]
    rect(ax, IN["y1"] - 2.4, zs - 2.75, IN["y1"], zs + 2.75, "#b9bec4", lw=0.6, z=2.6)                 # nut
    rect(ax, IN["y1"] - 2.6, zs - 1.5, PLATE_Y[1], zs + 1.5, "#d7dbdf", lw=0.5, z=2.5)         # screw
    rect(ax, PLATE_Y[1] - 1.6, zs - 2.75, PLATE_Y[1] + 1.4, zs + 2.75, "#d7dbdf", lw=0.6, z=2.6)       # head

    dim(ax, IN["y1"], g.WALL_OUT, H["z1"] + 4.0, f"wall {f(g.WALL)}", size=6.5)
    dim(ax, PLATE_Y[0], PLATE_Y[1], H["z1"] + 9.0, f"plate {f(H['t'])}", size=6.5)
    dim(ax, PLATE_Y[1], g.SHT_Y, H["z1"] + 4.0, f"air gap {f(H['gap'])}", size=6.5)
    dim(ax, H["z0"], H["z1"], RAIL_Y[1] + 3.0, f"z {f(H['z0'])}\nto {f(H['z1'])}", horizontal=False, size=6.5)
    label(ax, (g.SHT_Y - 0.4, zc), "sensor faces\nthe wall", (g.SHT_Y - 3.5, zc + 6.0), COL["sht"], size=6.5)
    label(ax, (g.WALL_OUT, CS["z"]), "cables\nthrough", (17.5, CS["z"] + 5.0), INK, size=6.5)
    label(ax, (RAIL_Y[1] - 1.0, rb1 - 0.5), "grooves hold\nthe long edges", (RAIL_Y[1] - 2.0, -8.0), INK, size=6.5)
    ax.set_xlim(12.0, RAIL_Y[1] + 12.0)
    ax.set_ylim(-13, zt + g.LID_T + 3)
    ax.set_aspect("equal")
    ax.axis("off")
    ax.set_title(f"Cut at x {f(CS['x'])}, seen from the nose", loc="left", fontsize=10, color=INK, family=FONT,
                 fontweight="bold")


def main():
    fig = plt.figure(figsize=(12.5, 16.5), facecolor=BG)
    ax1 = fig.add_axes([0.03, 0.56, 0.94, 0.37], facecolor=PANEL)
    ax2 = fig.add_axes([0.03, 0.315, 0.94, 0.218], facecolor=PANEL)
    ax3 = fig.add_axes([0.03, 0.04, 0.58, 0.245], facecolor=PANEL)
    ax4 = fig.add_axes([0.64, 0.04, 0.33, 0.245], facecolor=PANEL)
    draw_plan(ax1)
    draw_side(ax2)
    draw_sht_side(ax3)
    draw_sht_section(ax4)
    fig.text(0.03, 0.978, "Pod MK1: where each module sits", fontsize=15, color=INK, family=FONT,
             fontweight="bold")
    fig.text(0.03, 0.962, "mm. x from the inside of the tail wall, y from the centre line, z from the inside "
             "floor. Grey: printed seats. Colour: the modules. Orange: the SHT41 holder.", fontsize=9, color=MUTED,
             family=FONT)
    fig.text(0.03, 0.018, "Drawn from generate.py's parameters by placement.py. The Matek's board size is "
             "estimated.", fontsize=8, color=MUTED, family=FONT)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    fig.savefig(OUT, dpi=150, facecolor=BG)
    print(OUT)


if __name__ == "__main__":
    main()
