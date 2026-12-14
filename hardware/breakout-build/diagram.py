"""The MK1-B pod's block diagram: the breakout build's pod half, its air, power and data. Writes
pod-diagram.svg beside this script. The parts, pins and addresses are README.md's.

python diagram.py
"""
from pathlib import Path

HERE = Path(__file__).resolve().parent
W, H = 1600, 980
INK, DIM, BG, CARD = "#16191c", "#4a535b", "#f4f4f2", "#ffffff"
TOTAL, STATIC, PWR, DATA, LIGHT = "#1f6fd1", "#1a9a93", "#d1495b", "#2a9d5c", "#c07a00"
out = []


def text(x, y, s, size=20, weight=400, fill=INK, anchor="start"):
    out.append(f'<text x="{x}" y="{y}" font-size="{size}" font-weight="{weight}" fill="{fill}" text-anchor="{anchor}">{s}</text>')


def block(x, y, w, h, title, lines=(), edge=INK):
    out.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="10" fill="{CARD}" stroke="{edge}" stroke-width="2"/>')
    text(x + 16, y + 32, title, 21, 600)
    for i, line in enumerate(lines):
        text(x + 16, y + 58 + 22 * i, line, 16, 400, DIM)


def wire(points, color, width=4, arrow=True):
    d = "M" + " L".join(f"{x} {y}" for x, y in points)
    end = f' marker-end="url(#a-{color[1:]})"' if arrow else ""
    out.append(f'<path d="{d}" fill="none" stroke="{color}" stroke-width="{width}" stroke-linejoin="round"{end}/>')


def label(x, y, s, color, anchor="start"):
    text(x, y, s, 15, 600, color, anchor)


markers = "".join(
    f'<marker id="a-{c[1:]}" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="5" markerHeight="5" orient="auto-start-reverse">'
    f'<path d="M0 0 L10 5 L0 10 z" fill="{c}"/></marker>' for c in (TOTAL, STATIC, PWR, DATA, LIGHT))

text(48, 92, "MK1-B sensor pod: air, power and data", 34, 600)
text(48, 124, "The parts chosen for the next pod board, each on its breakout, on an ESP32-S3 board. Being bought: nothing is wired yet.", 19, 400, DIM)

# ---- air
block(48, 150, 290, 92, "Pitot, total line", ["Through a water trap to a tee"], TOTAL)
block(48, 284, 290, 92, "Static line", ["A tee to three sensors"], STATIC)
block(440, 150, 330, 92, "Holybro MS5525DSO", ["Airspeed. I²C 0x76, to −40 °C"])
block(440, 258, 330, 92, "EchoUAS SDP33", ["Airspeed zero under 96 kt. 0x21"])
block(440, 366, 330, 92, "Adafruit BMP585", ["Static pressure: altitude. 0x47"])
block(440, 474, 330, 92, "Sensirion SHT41", ["Outside air temperature. 0x44"])
wire([(338, 180), (440, 180)], TOTAL)
wire([(412, 180), (412, 286), (440, 286)], TOTAL)
label(346, 170, "total", TOTAL)
wire([(338, 330), (440, 330)], STATIC)
wire([(384, 330), (384, 222), (440, 222)], STATIC)
wire([(384, 330), (384, 412), (440, 412)], STATIC)
label(346, 320, "static", STATIC)

# ---- the board
block(880, 150, 340, 416, "Olimex ESP32-S3 board", [
    "ESP32-S3-DevKit-LiPo, N8R8 module", "Wi-Fi to the panel", "", "I²C on GPIO48 and 47, 100 kHz", "IMU on SPI: GPIO10 to 13",
    "Magnetometer on a second SPI:", "GPIO42, 41, 40, 39", "Laser on a UART: GPIO15, 16", "Cell and USB sensed on GPIO6, 5",
    "", "Its charger gives 100 mA and has", "no temperature input: charge", "the cell indoors"])
wire([(770, 196), (822, 196)], DATA, 3, False)
wire([(770, 304), (822, 304)], DATA, 3, False)
wire([(770, 412), (822, 412)], DATA, 3, False)
wire([(770, 520), (822, 520)], DATA, 3, False)
wire([(822, 196), (822, 880)], DATA, 3, False)
wire([(822, 358), (880, 358)], DATA, 3)
label(832, 348, "I²C", DATA)

# ---- attitude, heading, watchdog
block(1300, 150, 252, 92, "TDK ICM-45686", ["Gyro and accelerometer"])
block(1300, 258, 252, 92, "PNI RM3100", ["Magnetometer: heading"])
block(1300, 366, 252, 114, "TPS3431 watchdog", ["Kicked from GPIO2. Holds", "EN after 1.6 s without"])
wire([(1300, 196), (1220, 196)], DATA, 3)
label(1260, 186, "SPI", DATA, "middle")
wire([(1300, 304), (1220, 304)], DATA, 3)
label(1260, 294, "SPI", DATA, "middle")
wire([(1300, 423), (1220, 423)], PWR, 3)
label(1260, 413, "EN", PWR, "middle")

# ---- laser
block(48, 640, 340, 114, "ERDI LR1200E2 laser", ["Height above ground, from 4 m", "Switched on from GPIO21"], LIGHT)
wire([(388, 672), (1010, 672), (1010, 566)], LIGHT)
label(400, 662, "UART at 115200, on GPIO16 and 15", LIGHT)

# ---- power
block(48, 820, 290, 114, "LiPo cell, 3000 mAh", ["About 4.5 h without a camera"], PWR)
block(440, 820, 330, 114, "Adafruit INA228", ["In the cell's lead: the real", "power draw. 0x40"])
block(1300, 640, 252, 114, "Two 5 V boosts", ["For the laser and a camera,", "each switched off by a pin"], PWR)
wire([(338, 877), (440, 877)], PWR)
wire([(770, 900), (1100, 900), (1100, 566)], PWR)
label(782, 924, "The cell, to the board and both boosts", PWR)
wire([(1100, 900), (1420, 900), (1420, 754)], PWR)
wire([(1300, 722), (388, 722)], PWR)
label(1288, 744, "5 V to the laser", PWR, "end")
wire([(770, 850), (822, 850)], DATA, 3, False)

svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" '
       f'font-family="Barlow, \'Segoe UI\', system-ui, sans-serif"><defs>{markers}</defs>'
       f'<rect width="{W}" height="{H}" fill="{BG}"/>' + "".join(out) + "</svg>\n")
(HERE / "pod-diagram.svg").write_text(svg, encoding="utf-8")
print("wrote pod-diagram.svg")
