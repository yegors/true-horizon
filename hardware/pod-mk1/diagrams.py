"""Step-by-step wiring pictures for the pod, drawn from wiring.py.

    python diagrams.py        # writes wiring/step-0-pins.png ... wiring/complete.png

The boards are drawn as they lie in the box, seen from above with the nose to the right.
"""
import os

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, PathPatch, Circle
from matplotlib.path import Path

import wiring as w

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "wiring")
FONT = "DejaVu Sans"
INK, MUTED, BG, PANEL = "#1d2228", "#7b848d", "#f4f5f2", "#ffffff"

ESP_ROWS = {"3V3": ["3V3", "GND", "D15", "D2", "D4", "RX2", "TX2", "D5", "D18", "D19", "D21", "RX0", "TX0", "D22", "D23"],
            "VIN": ["VIN", "GND", "D13", "D12", "D14", "D27", "D26", "D25", "D33", "D32", "D35", "D34", "VN", "VP", "EN"]}
MATEK = ["G", "5V", "SCL", "SDA", "G", "3V3"]
LEADS = ["L1 GND", "L2 VCC", "L3 NC", "L4 TXD", "L5 RXD", "L6 SW-SHOT"]


# ------------------------------------------------------------------ where things are on the page
def esp_pin(row, n):
    return 14.0 + (n - 1) * 3.25, (69.0 if row == "VIN" else 33.0)


def matek_pin(n):
    return 123.5 + (n - 1) * 3.6, 75.0


def lead_end(lead):
    i = LEADS.index(lead)
    return 65.0, 61.5 - i * 4.2


QT = {"QT left": (103.0, 65.0), "QT right": (103.0, 35.0)}


def endpoint(end):
    part, pin = end
    if part == "esp":
        return esp_pin(*pin)
    if part == "matek":
        return matek_pin(pin)
    if part == "laser":
        return lead_end(pin)
    return QT[pin]


def bezier(ax, pts, color, lw, alpha=1.0, z=3):
    verts = [pts[0]]
    codes = [Path.MOVETO]
    for i in range(1, len(pts) - 2, 3):
        verts += pts[i:i + 3]
        codes += [Path.CURVE4] * 3
    ax.add_patch(PathPatch(Path(verts, codes), fill=False, ec="#00000033" if color in (w.WHITE,) else "none", lw=lw + 1.6, alpha=alpha, zorder=z - 0.1, capstyle="round"))
    ax.add_patch(PathPatch(Path(verts, codes), fill=False, ec=color, lw=lw, alpha=alpha, zorder=z, capstyle="round"))


def wire_path(wire, k):
    step, cable, col, a, b, _ = wire
    ax_, ay = endpoint(a)
    bx, by = endpoint(b)
    o = k * 1.6
    if cable == "qtA":
        return [(ax_, ay), (ax_, ay - 8 - o), (ax_ - 6, 22 - o), (80, 22 - o), (bx + 30, 22 - o), (bx, 22 - o), (bx, by - 2.5)] + [(bx, by)]
    if cable == "qtB" and b[0] == "matek":
        return [(ax_, ay), (ax_, ay + 8 + o), (ax_ + 4, 84 + o), (bx - 6, 84 + o), (bx, 84 + o), (bx, by + 6), (bx, by)]
    if cable == "qtB":
        return [(ax_, ay), (ax_ - 1, ay + 6), (96, 79), (86, 79), (74, 79), (61, 79), (60.5, 66), (60.5, 50), (60.5, by), (bx, by)]
    if cable == "split" and b[0] == "matek":
        return [(ax_, ay), (ax_, 86), (ax_ + 10, 90), (60, 90), (bx - 20, 90), (bx, 92), (bx, by)]
    if cable == "split":
        return [(ax_, ay), (ax_, 86), (ax_ + 10, 90), (40, 90), (56, 90), (61.4, 88), (61.4, 74),
                (61.4, by + 5), (61.9, by), (bx, by)]
    # Laser jumpers: out past the board's edge, then along the gap between the ESP32 and the laser leads,
    # so they never cross the ESP32's pin labels.
    if ay > 50:
        yt, xr = ay + 9, 62.4
        return [(ax_, ay), (ax_, ay + 6), (ax_ + 8, yt), (50, yt), (58, yt), (xr, yt - 1), (xr, ay + 2),
                (xr, by + 5), (xr + 0.5, by), (bx, by)]
    yb, xr = 26.2 - 0.9 * (k - 1), 61.6 + 0.8 * (k - 1)
    return [(ax_, ay), (ax_, ay - 3), (ax_ + 3, yb), (ax_ + 8, yb), (56, yb), (xr, yb + 0.5), (xr, ay - 2),
            (xr, by - 5), (xr + 0.5, by), (bx, by)]


def draw_boards(ax, used):
    def board(x, y, wd, ht, fc, label, sub=None, ec="#00000000"):
        ax.add_patch(FancyBboxPatch((x, y), wd, ht, boxstyle="round,pad=0,rounding_size=1.6", fc=fc, ec=ec, lw=1.2, zorder=1))
        ax.text(x + wd / 2, y + ht / 2 + (2.2 if sub else 0), label, ha="center", va="center", color="white", fontsize=15, fontweight="bold", zorder=2)
        if sub:
            ax.text(x + wd / 2, y + ht / 2 - 3.0, sub, ha="center", va="center", color="#d7dde2", fontsize=9.5, zorder=2)

    # ESP32, upside down
    board(8.0, 29.0, 52.0, 44.0, "#20252b", "ESP32", "upside down, pins up")
    ax.add_patch(FancyBboxPatch((2.5, 45.0), 7.0, 10.0, boxstyle="round,pad=0,rounding_size=1.2", fc="#b9c0c6", ec="none", zorder=2))
    ax.text(1.0, 50.0, "USB-C\n(tail)", ha="right", va="center", fontsize=9, color=MUTED)
    for row in ("VIN", "3V3"):
        for n in range(1, 16):
            x, y = esp_pin(row, n)
            on = ("esp", (row, n)) in used
            ax.add_patch(Circle((x, y), 1.05 if on else 0.75, fc="#e2b84a" if on else "#6a6f74", ec="white" if on else "none", lw=1.2, zorder=4))
            name = ESP_ROWS[row][n - 1]
            ty = y + (-2.0 if row == "VIN" else 2.0)
            ax.text(x, ty, name, ha="center", va="top" if row == "VIN" else "bottom", rotation=90, fontsize=8.6 if on else 7.0,
                    color="#ffd76a" if on else "#8d959c", fontweight="bold" if on else "normal", zorder=4)
    ax.text(-4.0, 69.0, "VIN row\n(left wall)", ha="left", va="center", fontsize=9, color=MUTED)
    ax.text(-4.0, 33.0, "3V3 row\n(right wall)", ha="left", va="center", fontsize=9, color=MUTED)
    ax.text(10.0, 50.0, "1", fontsize=8, color="#d7dde2", ha="left", va="center", zorder=3)

    # laser
    ax.add_patch(FancyBboxPatch((72.0, 36.0), 17.0, 30.0, boxstyle="round,pad=0,rounding_size=1.6", fc="#2c3238", ec="none", zorder=1))
    ax.text(80.5, 31.5, "laser, lens down", ha="center", va="center", fontsize=10, color=INK, fontweight="bold")
    for lead in LEADS:
        x, y = lead_end(lead)
        ax.plot([x + 0.6, 72.0], [y, y], color="#4d5359", lw=1.8, zorder=2)
        on = ("laser", lead) in used
        ax.add_patch(FancyBboxPatch((x - 1.8, y - 0.9), 2.6, 1.8, boxstyle="round,pad=0,rounding_size=0.4",
                                    fc="#e2b84a" if on else ("#d9c24a" if lead == "L3 NC" else "#8a9096"), ec="none", zorder=4))
        ax.text(73.0, y, lead, fontsize=8.2, color="#ffd76a" if on else "#aab1b7", ha="left", va="center", zorder=4,
                fontweight="bold" if on else "normal")

    # BMP585
    board(95.5, 38.0, 15.0, 24.0, "#20252b", "BMP585")
    for k, (x, y) in QT.items():
        on = any(e == ("bmp", k) for e in used)
        ax.add_patch(FancyBboxPatch((x - 3.0, y - 2.0), 6.0, 4.0, boxstyle="round,pad=0,rounding_size=0.6",
                                    fc="#efe8d8", ec="#e2b84a" if on else "none", lw=1.6, zorder=4))
    ax.text(114.0, 64.0, "STEMMA QT\nsocket", fontsize=8, color=MUTED, ha="left", va="center")
    ax.text(114.0, 36.0, "STEMMA QT\nsocket", fontsize=8, color=MUTED, ha="left", va="center")

    # Matek
    board(119.0, 44.0, 26.0, 28.0, "#173f6e", "Matek", "airspeed")
    for n in range(1, 7):
        x, y = matek_pin(n)
        on = ("matek", n) in used
        ax.add_patch(Circle((x, y - 3.0), 1.0 if on else 0.75, fc="#e2b84a" if on else "#6a6f74", ec="white" if on else "none", lw=1.2, zorder=4))
        ax.text(x, y - 6.5, MATEK[n - 1], ha="center", va="top", fontsize=8.6 if on else 7.2, rotation=90, color="white",
                fontweight="bold" if on else "normal", zorder=4)
    ax.text(132.0, 41.5, "hose barbs", fontsize=8, color=MUTED, ha="center", va="top")
    ax.text(147.0, 72.0, "pins are\nunderneath", fontsize=8, color=MUTED, ha="left", va="center")


def figure(title, subtitle, step, notes, out):
    fig = plt.figure(figsize=(16, 10.4), dpi=110)
    fig.patch.set_facecolor(BG)
    ax = fig.add_axes([0.02, 0.30, 0.96, 0.58])
    ax.set_xlim(-6, 160)
    ax.set_ylim(14, 96)
    ax.set_aspect("equal")
    ax.axis("off")
    fig.text(0.03, 0.955, title, fontsize=26, fontweight="bold", color=INK, va="top", family=FONT)
    fig.text(0.03, 0.905, subtitle, fontsize=13.5, color=MUTED, va="top", family=FONT)
    fig.text(0.97, 0.955, "nose  →", fontsize=13, color=MUTED, va="top", ha="right")

    if step == "all":
        shown = list(w.WIRES)
    elif step is None:
        shown = []
    else:
        shown = [x for x in w.WIRES if x[0] <= step]
    used = set()
    if step is None:
        used = {("esp", p) for x in w.WIRES for p in [x[3][1], x[4][1]] if isinstance(p, tuple)}
    for x in shown:
        used.add(x[3])
        used.add(x[4])
    draw_boards(ax, used)
    count = {}
    for wire in shown:
        key = wire[1] + str(wire[4][0] == "laser")
        k = count.get(key, 0)
        count[key] = k + 1
        now = step == "all" or wire[0] == step
        bezier(ax, wire_path(wire, k), wire[2], 3.2 if now else 2.0, alpha=1.0 if now else 0.28, z=5 if now else 3)

    # instructions panel
    pax = fig.add_axes([0.03, 0.03, 0.94, 0.25])
    pax.axis("off")
    pax.add_patch(FancyBboxPatch((0, 0), 1, 1, boxstyle="round,pad=0,rounding_size=0.03", fc=PANEL, ec="#e1e3df", transform=pax.transAxes))
    y = 0.86
    for i, (col, text) in enumerate(notes):
        if col:
            pax.add_patch(FancyBboxPatch((0.02, y - 0.055), 0.03, 0.1, boxstyle="round,pad=0,rounding_size=0.02", fc=col,
                                         ec="#00000033", transform=pax.transAxes))
            pax.text(0.065, y, text, fontsize=13, color=INK, va="center", transform=pax.transAxes)
        else:
            pax.text(0.02, y, text, fontsize=12.5, color=INK if not text.startswith("!") else "#b3261e", va="center",
                     transform=pax.transAxes, fontweight="bold" if text.startswith("!") else "normal")
        y -= 0.15
    os.makedirs(OUT, exist_ok=True)
    fig.savefig(os.path.join(OUT, out), facecolor=BG)
    plt.close(fig)
    print("wrote", out)


def step_notes(step):
    rows = []
    for wire in w.WIRES:
        if wire[0] != step:
            continue
        s, cable, col, a, b, what = wire
        def name(e):
            part, pin = e
            if part == "esp":
                return f"ESP32 {pin[0]} row, pin {pin[1]} ({ESP_ROWS[pin[0]][pin[1] - 1]})"
            if part == "matek":
                return f"Matek {MATEK[pin - 1]}" + (" (either G pin)" if pin == 1 else "")
            if part == "laser":
                return f"laser lead {pin}"
            return "BMP585 socket"
        cname = {"qtA": "cable A", "qtB": "cable B", "split": "splitter", "j": "jumper"}[cable]
        colour = {w.RED: "red", w.BLACK: "black", w.BLUE: "blue", w.YELLOW: "yellow", w.ORANGE: "", w.GREEN: "", w.PURPLE: "", w.WHITE: ""}[col]
        label = f"{cname} {colour}".strip()
        rows.append((col, f"{label}:  {name(a)}  →  {name(b)}   ({what})"))
    return rows


def main():
    figure("Step 0 · Find your pins", "Only eight ESP32 pins are used. Count from the USB end: the pin next to the USB socket is pin 1.",
           None, [(None, "Before you turn the ESP32 over, put a dot of nail polish or marker next to the 3V3 pin. The labels are on the other side."),
                  (None, "Upside down in the box, with the USB socket against the tail wall, the 3V3 row runs along the RIGHT wall."),
                  (None, "Every connection is a socket pushed onto a pin. Push each one fully down until it stops. Nothing is soldered."),
                  (None, "Unplug USB while you wire. Nothing needs power until every step is done.")], "step-0-pins.png")
    sub = {1: "Plug the 4-pin end into either STEMMA QT socket on the BMP585. The other end splits into four sockets.",
           2: "Plug the second cable into the BMP585's other socket. Leave its red lead loose for step 4.",
           3: "One socket goes on VIN. The two other ends go to the Matek's 5V pin and to laser lead L2 (VCC).",
           4: "Each laser lead ends in a pin: push a jumper's socket over it. Wrap L3 (not used) in tape."}
    extra = {2: [(None, "! Matek check first: if your breadboard pod needed a level shifter, stop and read the README.")],
             3: [], 4: [(None, "Laser lead colours vary. Find L1 to L6 by their position in the laser's plug, as in the ERDI manual.")], 1: []}
    for s in (1, 2, 3, 4):
        figure(f"Step {s} · {w.STEPS[s]}", sub[s], s, step_notes(s) + extra[s], f"step-{s}.png")
    figure("All connections", "Thirteen connections. Check each one against this before you plug in USB.", "all",
           [(None, "Power test: plug in USB. The ESP32's power light comes on, and within a few seconds a Wi-Fi network named TH-Pod-... appears."),
            (None, "If anything gets warm, unplug USB at once and check steps 3 and 4: 5 V on a 3.3 V pin is the usual mistake."),
            (None, "Then pair with the panel: Settings → Sensor pod → Pair.")], "complete.png")


if __name__ == "__main__":
    main()
