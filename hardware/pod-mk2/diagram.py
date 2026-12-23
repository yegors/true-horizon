"""The MK2 pod's block diagram: air, power, data and the connections. Writes diagram.svg beside this script.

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

text(48,65,"MK2  /  Camera flight pod",36,600)
text(48,102,"Separate sensor boards  ·  Battery operation  ·  Planned connections for bench review",20,400,DIM)
text(48,167,"01   /   Air paths",24,600,AIR)
text(570,167,"02   /   Sensor connections",24,600,DATA)
text(1092,167,"03   /   Battery power",24,600,PWR)

block(48,202,211,119,"Nose probe",["Forward pressure","One line splits in two"],AIR)
block(285,202,211,119,"Side ports",["Static pressure","Left and right joined"],AIR)
block(48,398,448,116,"Holybro MS5525DSO",["Primary airspeed board","Probe and static hoses"],AIR)
block(48,557,448,116,"EchoUAS SDP33",["Comparison near zero","Smaller hoses on both ports"],AIR)
block(48,715,448,116,"Adafruit BMP585",["Static pressure only","Capped inlet on the lower deck"],AIR)
wire([(152,321),(152,360),(100,360),(100,398)],LIGHT)
wire([(100,360),(23,360),(23,613),(48,613)],LIGHT)
wire([(390,321),(390,398)],AIR)
wire([(390,356),(521,356),(521,777),(496,777)],AIR)
wire([(521,613),(496,613)],AIR)

block(570,202,448,119,"Olimex ESP32-S3-DevKit-LiPo",["Proposed MK1-B pin assignments","Check each module before combining them"],DATA)
block(570,364,448,118,"Shared two-wire bus  /  I²C",["Three pressure boards, SHT41 and INA228","Temperature and humidity pocket aft of ports"],DATA)
block(570,523,448,118,"Separate SPI connections",["TDK EV_ICM-45686 for motion","mRo RM3100 for magnetic heading"],DATA)
block(570,682,448,144,"Laser and watchdog",["LR1200E2 looks down through the floor","Serial data and switched power","STWD100 monitors the controller"],DATA)
wire([(793,321),(793,364)],DATA)
wire([(1018,265),(1055,265),(1055,754),(1018,754)],DATA)
wire([(1055,576),(1018,576)],DATA)

block(1092,202,453,119,"Meshnology 3000 mAh",["One 3.7 V cell, fuse and rear switch","INA228 measures current in the cell lead"],PWR)
block(1092,364,453,118,"Controller and laser",["Cell to the Olimex battery socket","TPS22918 switches cell voltage to laser"],PWR)
block(1092,523,453,118,"MiniBoost 4654",["For the Holybro board alone","Verify startup voltage under load"],PWR)
block(1092,682,453,144,"RunCam Thumb 2",["Separate 5 V converter still to select","Camera rated up to 700 mA at 5 V","Records to its own card"],CAM)
wire([(1545,261),(1575,261),(1575,754),(1545,754)],PWR)
for y in (422,582):
    wire([(1575,y),(1545,y)],PWR)

text(48,897,"Bench use only for USB charging and debugging. Isolate camera power during charging.",21,600)
text(48,936,"Functional overview. Confirm wiring, common ground, current limits, protection and hose fit on the bench.",18,400,DIM)

svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" '
       f'font-family="Barlow, \'Segoe UI\', Helvetica, Arial, sans-serif"><defs>{markers}</defs>'
       f'<rect width="{W}" height="{H}" fill="{BG}"/>' + "".join(out) + "</svg>\n")
(HERE / "diagram.svg").write_bytes(svg.encode("utf-8"))
print("wrote diagram.svg")
