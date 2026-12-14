"""The MK2 pod's block diagram: air, power and data. Writes diagram.svg beside this script.

python diagram.py
"""
from pathlib import Path

HERE = Path(__file__).resolve().parent
W, H = 1600, 900
INK, DIM, FAINT, BG, CARD = "#16191c", "#4a535b", "#8a939b", "#f4f4f2", "#ffffff"
AIR, PWR, DATA, LIGHT = "#1f6fd1", "#d1495b", "#2a9d5c", "#c07a00"
out = []


def text(x, y, s, size=20, weight=400, fill=INK, anchor="start"):
    out.append(f'<text x="{x}" y="{y}" font-size="{size}" font-weight="{weight}" fill="{fill}" text-anchor="{anchor}">{s}</text>')


def block(x, y, w, h, title, lines=(), edge=INK, fill=CARD):
    out.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="10" fill="{fill}" stroke="{edge}" stroke-width="2"/>')
    text(x + 16, y + 32, title, 21, 600)
    for i, line in enumerate(lines):
        text(x + 16, y + 58 + 22 * i, line, 16, 400, DIM)


def wire(points, color, width=4, dash=None, arrow=True):
    d = "M" + " L".join(f"{x} {y}" for x, y in points)
    extra = f' stroke-dasharray="{dash}"' if dash else ""
    end = f' marker-end="url(#a-{color[1:]})"' if arrow else ""
    out.append(f'<path d="{d}" fill="none" stroke="{color}" stroke-width="{width}" stroke-linejoin="round"{extra}{end}/>')


def label(x, y, s, color, anchor="start"):
    text(x, y, s, 15, 600, color, anchor)


markers = "".join(
    f'<marker id="a-{c[1:]}" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="5" markerHeight="5" orient="auto-start-reverse">'
    f'<path d="M0 0 L10 5 L0 10 z" fill="{c}"/></marker>' for c in (AIR, PWR, DATA, LIGHT))

text(48, 64, "MK2 sensor pod: air, power and data", 34, 600)
text(48, 98, "Board revision B, 60 × 38 mm. Everything below lives in the sealed nose and tail bays.", 19, 400, DIM)

# ---- air
block(48, 150, 320, 118, "Pitot probe", ["4 mm tube in a bore on the nose axis,", "its tip 6 mm out of a round opening.", "A drain hole under it."], AIR)
block(48, 300, 300, 96, "Static ports, left and right", ["Flush 1.6 mm holes in both flanks,", "teed inside so sideslip cancels"], AIR)
block(470, 150, 300, 118, "MS4525DO", ["Differential pressure, 1 psi", "Airspeed (pitot minus static)", "I²C 0x28, 5 V"], INK)
block(470, 300, 300, 96, "BMP585", ["Static pressure: altitude, V/S", "Under a printed port cap, I²C 0x47"], INK)
wire([(368, 200), (470, 200)], AIR)
label(376, 190, "total", AIR)
wire([(348, 345), (410, 345), (410, 236), (470, 236)], AIR)
wire([(410, 345), (470, 345)], AIR)
label(355, 335, "static", AIR)

# ---- motion
block(470, 428, 300, 96, "ICM-42688-P + IIS2MDC", ["Backup attitude (SPI) and", "heading (I²C), at the nose end"], INK)
# ---- laser
block(48, 560, 300, 118, "ERDI LR1200E2 laser", ["Looks down through a bonded", "window in the tail bay's floor:", "height above ground to 1,200 m"], LIGHT)
wire([(348, 618), (420, 618), (420, 590), (890, 590)], LIGHT)
label(355, 608, "UART", LIGHT)

# ---- controller
block(890, 150, 300, 440, "ESP32-S3-MINI-1", ["Reads every sensor at 10 Hz,", "stamps each sample with its", "own time, and answers the", "cabin over Wi-Fi.", "", "Wi-Fi access point, channel 6,", "one client: the cabin panel.", "", "Wakes on turbine power or on", "motion; sleeps at 0.2 mA."], DATA)
for y in (200, 345, 476):
    wire([(770, y), (890, y)], DATA)
label(780, 190, "I²C", DATA)
label(780, 335, "I²C", DATA)
label(780, 466, "SPI + I²C", DATA)

# ---- cabin
block(1300, 150, 252, 200, "Cabin panel v2", ["ESP32-P4, 5-inch display", "Draws airspeed, altitude,", "V/S and height above", "ground from these"], DATA, "#eef7f1")
wire([(1190, 250), (1300, 250)], DATA)
wire([(1300, 278), (1190, 278)], DATA, dash="8 6")
label(1196, 236, "replies, 10 Hz", DATA)
label(1196, 302, "requests", DATA)

# ---- power
block(890, 640, 300, 200, "Power", ["BQ25173-Q1 linear charger,", "rated to −40 °C", "TPS63001: 3.3 V for the controller", "and sensors. TPS61023: 5 V for", "airspeed and laser, switched"], PWR)
block(48, 730, 300, 110, "Air turbine", ["1104 motor, 8-blade rotor in the", "tail duct, fed by a belly scoop"], PWR)
block(470, 730, 300, 110, "Lithium-titanate 18650", ["2.4 V, 1300 mAh, in the tail bay", "About 2 h with no airflow"], PWR)
wire([(348, 785), (420, 785), (420, 700), (890, 700)], PWR)
label(430, 690, "3 phases, rectified on the board", PWR)
wire([(890, 800), (770, 800)], PWR, arrow=False)
label(780, 790, "charge, supply", PWR)
wire([(1040, 640), (1040, 590)], PWR)
label(1050, 625, "3.3 V, 5 V", PWR)
block(1300, 640, 252, 200, "USB-C", ["Inside the nose bay:", "flashing, charging on the", "bench. Shell off to reach it."], PWR, "#fbf0f1")
wire([(1300, 740), (1190, 740)], PWR)

# legend
for i, (c, s) in enumerate(((AIR, "Air"), (PWR, "Power"), (DATA, "Data"), (LIGHT, "Laser serial"))):
    x = 1300 + (i % 2) * 130
    y = 420 + (i // 2) * 34
    out.append(f'<rect x="{x}" y="{y - 12}" width="26" height="6" rx="3" fill="{c}"/>')
    text(x + 36, y - 2, s, 17, 500, DIM)
text(1300, 520, "Not shown: the 15 V clamp on the", 15, 400, FAINT)
text(1300, 540, "rectified rail, the fuse and the", 15, 400, FAINT)
text(1300, 560, "eight test pads. Full sheets:", 15, 400, FAINT)
text(1300, 580, "hardware/pod-board/schematic-*.svg", 15, 400, FAINT)

svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" '
       f'font-family="Barlow, \'Segoe UI\', Helvetica, Arial, sans-serif"><defs>{markers}</defs>'
       f'<rect width="{W}" height="{H}" fill="{BG}"/>' + "".join(out) + "</svg>\n")
(HERE / "diagram.svg").write_text(svg, encoding="utf-8")
print("wrote diagram.svg")
