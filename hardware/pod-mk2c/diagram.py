"""The MK2-C pod's block diagram: air, power, data and the connections. Writes diagram.svg beside this script.

python diagram.py
"""
from pathlib import Path

HERE = Path(__file__).resolve().parent
W, H = 1600, 980
INK, DIM, FAINT, BG, CARD = "#16191c", "#4a535b", "#8a939b", "#f4f4f2", "#ffffff"
AIR, PWR, DATA, LIGHT, CAM = "#1f6fd1", "#d1495b", "#2a9d5c", "#c07a00", "#7b4bb7"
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
    f'<path d="M0 0 L10 5 L0 10 z" fill="{c}"/></marker>' for c in (AIR, PWR, DATA, LIGHT, CAM))

text(48, 64, "MK2-C sensor pod: air, power and data", 34, 600)
text(48, 98, "MK1's modules and pins, so the pod firmware runs unchanged. No turbine, no tie to the aircraft but a camera mount.", 19, 400, DIM)

# ---- air
block(48, 150, 320, 118, "Pitot tube", ["4 mm tube under the camera window,", "its tip 40 mm ahead of the nose"], AIR)
block(48, 300, 320, 118, "Static ports, left and right", ["Flush 1.6 mm holes in both flanks,", "teed inside so sideslip cancels"], AIR)
block(470, 150, 300, 118, "Matek ASPD-4525", ["MS4525DO, 1 psi differential", "Airspeed. I²C 0x28, 5 V", "SDA, SCL, G, 5V"], INK)
block(470, 300, 300, 118, "BMP585 breakout", ["Static pressure: altitude, V/S", "Printed cap over the sensor, fed", "from the static tee. I²C 0x47"], INK)
wire([(368, 200), (470, 200)], AIR)
label(376, 190, "total", AIR)
wire([(368, 345), (415, 345), (415, 240), (470, 240)], AIR)
wire([(415, 345), (470, 345)], AIR)
label(376, 335, "static", AIR)

# ---- laser
block(48, 470, 320, 140, "ERDI LR1200E2 laser", ["IEC Class 1, 905 nm, about 1 W", "Looks down through a 2.5 mm glass", "pane, under 0.5 mm from it", "L4 TXD, L5 RXD, L6 SW-SHOT"], LIGHT)
wire([(368, 520), (890, 520)], LIGHT)
label(380, 510, "L4 TXD → RX2 (GPIO16) · L5 RXD ← TX2 (GPIO17) · 115200", LIGHT)
wire([(368, 562), (890, 562)], DATA, width=3)
label(380, 552, "L6 SW-SHOT → 3V3, held high as on MK1", DATA)

# ---- controller
block(890, 150, 300, 440, "ESP32 (ELEGOO board)", ["MK1's board, headers off,", "every lead soldered.", "I²C: SDA D21, SCL D22", "", "Reads the sensors at 10 Hz and", "answers the cabin over Wi-Fi,", "as MK0 and MK1 do.", "", "Firmware: firmware/pod,", "unchanged.", "", "Its USB socket is for flashing,", "with the lid off."], DATA)
wire([(770, 210), (890, 210)], DATA)
wire([(770, 345), (830, 345), (830, 210)], DATA, arrow=False)
label(780, 198, "I²C", DATA)

# ---- cabin
block(1300, 150, 252, 200, "Cabin panel", ["Airspeed, altitude, V/S and", "height above the ground", "from the pod, as today.", "Settings → Sensor pod"], DATA, "#eef7f1")
wire([(1190, 240), (1300, 240)], DATA)
wire([(1300, 275), (1190, 275)], DATA, dash="8 6")
label(1196, 228, "replies, 10 Hz", DATA)
label(1196, 298, "requests", DATA)
text(1300, 380, "Wi-Fi from under the right wing:", 15, 600, DIM)
text(1300, 400, "the lower skin has carbon in it.", 15, 400, DIM)
text(1300, 420, "Test the link on the ground first.", 15, 400, DIM)

# ---- camera
block(1300, 470, 252, 140, "RunCam Thumb 2", ["Looks forward through the nose", "window. 5 V, 700 mA at most.", "Records to its own card."], CAM, "#f4effa")

# ---- power
block(48, 700, 320, 140, "Li-ion 18650", ["3.6 V, about 3.5 Ah: 12.6 Wh", "Protected cell, on saddles", "in the tail"], PWR)
block(470, 700, 300, 140, "Charge-and-boost module", ["1S charger from USB-C", "5 V, 2 A out, cell protection", "Must stay on at light load"], PWR)
block(890, 700, 300, 140, "Latching switch", ["Sealed, 8 mm, left flank of", "the tail. Switches the 5 V", "out; charging still works"], PWR)
block(1300, 700, 252, 140, "Sealed USB-C port", ["In the tail's end, with a cap.", "Charging only"], PWR, "#fbf0f1")
wire([(368, 770), (470, 770)], PWR)
wire([(890, 770), (770, 770)], PWR, arrow=False)
wire([(1300, 790), (1250, 790), (1250, 880), (620, 880), (620, 840)], PWR)
label(1240, 900, "5 V in, charging", PWR, "end")
wire([(1040, 700), (1040, 590)], PWR)
label(1050, 640, "5 V: VIN", PWR)
wire([(1190, 740), (1250, 740), (1250, 610)], PWR)
label(1260, 660, "5 V", PWR)
wire([(1040, 655), (800, 655), (800, 250), (770, 250)], PWR, width=3)
wire([(800, 655), (300, 655), (300, 610)], PWR, width=3)
label(480, 645, "5 V: Matek 5V, laser L2 VCC", PWR)

# legend
for i, (c, s) in enumerate(((AIR, "Air"), (PWR, "Power"), (DATA, "Data"), (LIGHT, "Laser serial"), (CAM, "Camera"))):
    x = 48 + i * 150
    y = 940
    out.append(f'<rect x="{x}" y="{y - 12}" width="26" height="6" rx="3" fill="{c}"/>')
    text(x + 36, y - 2, s, 17, 500, DIM)
text(820, 938, "Grounds not drawn: every module's GND to the module's 5 V return.", 15, 400, FAINT)

svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" '
       f'font-family="Barlow, \'Segoe UI\', Helvetica, Arial, sans-serif"><defs>{markers}</defs>'
       f'<rect width="{W}" height="{H}" fill="{BG}"/>' + "".join(out) + "</svg>\n")
(HERE / "diagram.svg").write_text(svg, encoding="utf-8")
print("wrote diagram.svg")
