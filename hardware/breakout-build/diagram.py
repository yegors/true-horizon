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

text(48, 92, "MK1-B sensor pod    /    Air, power and data", 34, 600)
text(48, 124, "Battery operation with common ground. USB is for bench debugging and charging only. Proposed wiring, untested.", 19, 400, DIM)

# ---- air
block(48, 150, 290, 92, "Pitot, total line", ["Water trap, then T1"], TOTAL)
block(48, 284, 290, 92, "Static line", ["T2 and T3 to three sensors"], STATIC)
block(440, 150, 330, 92, "Holybro MS5525DSO", ["U1 OUT • check I²C levels at 0x76"])
block(440, 258, 330, 92, "EchoUAS SDP33", ["Two reduced hoses • 0x21"])
block(440, 366, 330, 92, "Adafruit BMP585", ["Static pressure: altitude. 0x47"])
block(440, 474, 330, 92, "Sensirion SHT41", ["Temperature and humidity, 0x44"])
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
    "", "Bench USB with toggle ON charges", "via BAT at about 100 mA on Rev B.", "Turn OFF before unplugging USB."])
wire([(770, 196), (822, 196)], DATA, 3, False)
wire([(770, 304), (822, 304)], DATA, 3, False)
wire([(770, 412), (822, 412)], DATA, 3, False)
wire([(770, 520), (822, 520)], DATA, 3, False)
wire([(822, 196), (822, 850)], DATA, 3, False)
wire([(822, 358), (880, 358)], DATA, 3)
label(832, 348, "I²C", DATA)

# ---- attitude, heading, watchdog
block(1300, 150, 252, 92, "TDK ICM-45686", ["Gyro and accelerometer"])
block(1300, 258, 252, 92, "PNI RM3100", ["Magnetometer: heading"])
block(1300, 366, 252, 114, "STWD100 watchdog", ["IO2 sends a check-in", "Restarts a frozen ESP32"])
wire([(1300, 196), (1220, 196)], DATA, 3)
label(1260, 186, "SPI", DATA, "middle")
wire([(1300, 304), (1220, 304)], DATA, 3)
label(1260, 294, "SPI", DATA, "middle")
wire([(1220, 395), (1300, 395)], DATA, 3)
label(1260, 386, "IO2", DATA, "middle")
wire([(1300, 454), (1220, 454)], PWR, 3)
label(1260, 444, "Reset", PWR, "middle")

# ---- laser
block(48, 640, 340, 114, "ERDI LR1200E2 laser", ["Slant range from 4 m", "SW-SHOT signal on GPIO21"], LIGHT)
wire([(388, 672), (1010, 672), (1010, 566)], LIGHT)
label(400, 662, "UART at 115200, on GPIO16 and 15", LIGHT)

# ---- power
block(48, 803, 242, 132, "Meshnology   /   1S", ["3000 mAh   •   3.7 V", "11.1 Wh   •   65 × 36 × 10 mm", "Verify plug and polarity"], PWR)
block(328, 820, 170, 114, "F1 + SW1", ["Fuse at pack", "Rear toggle"], PWR)
block(540, 820, 230, 114, "INA228 QT", ["VIN+ to VIN−   •   0x40", "VBUS linked to VIN+"])
block(1300, 640, 252, 114, "U1   /   MiniBoost 4654", ["OUT to Holybro only", "Verify 4.75–5.25 V"], PWR)
block(1300, 504, 252, 92, "Q1 + Q2  /  USB inhibit", ["EXT1-21 to both gates"], LIGHT)
wire([(290, 877), (328, 877)], PWR)
wire([(498, 877), (540, 877)], PWR)
wire([(770, 900), (1420, 900), (1420, 754)], PWR)
wire([(1100, 900), (1100, 566)], PWR, 4, False)
out.append(f'<circle cx="1100" cy="900" r="7" fill="{PWR}"/>')
label(890, 924, "Cell bus   /   BAT+ supplies the board and returns charge", PWR)
label(1112, 594, "BAT+", PWR)
wire([(1220, 539), (1300, 539)], LIGHT)
wire([(1420, 596), (1420, 640)], LIGHT)
label(1432, 622, "Q1 to EN", LIGHT)
block(474, 697, 296, 99, "U2   /   TPS22918", ["Cell voltage to laser pin 2", "IO4 via 1 kΩ, Q2 pulls ON low"], PWR)
wire([(886, 900), (886, 744), (770, 744)], PWR)
out.append(f'<circle cx="886" cy="900" r="7" fill="{PWR}"/>')
wire([(474, 722), (388, 722)], PWR)
wire([(958, 566), (958, 611), (724, 611), (724, 697)], LIGHT, 3)
label(834, 603, "IO4 to ON", LIGHT)
wire([(1350, 596), (1350, 614), (1175, 614), (1175, 785), (770, 785)], LIGHT, 3)
label(984, 775, "Q2 to ON", LIGHT)
label(430, 712, "OUT", PWR, "middle")
wire([(770, 850), (822, 850)], DATA, 3, False)

svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" '
       f'font-family="Barlow, \'Segoe UI\', system-ui, sans-serif"><defs>{markers}</defs>'
       f'<rect width="{W}" height="{H}" fill="{BG}"/>' + "".join(out) + "</svg>\n")
(HERE / "pod-diagram.svg").write_bytes(svg.encode("utf-8"))
print("wrote pod-diagram.svg")
