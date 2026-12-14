"""MK1 sensor pod, the test box wired without a breadboard: parametric CadQuery model.

Writes the printable parts (STL and STEP), the reference parts used for fit checks
and renders (STL), and one assembly STEP, into this folder.

    python generate.py            # everything
    python generate.py check      # sizes and the interference check only

Coordinates, in millimetres:
  X  forward. x = 0 is the inside face of the tail wall, where the USB-C plug goes in.
  Y  to the left, seen from above with the nose ahead. y = 0 is the box's centre line.
  Z  up. z = 0 is the top of the floor inside the box.

Layout, tail to nose: ESP32 (upside down, pins up), laser (lens down), BMP585, Matek.
Outside, on the left wall by the nose: the optional SHT41 for the outside air, in its own holder.
"""
import math
import os
import sys

import cadquery as cq

HERE = os.path.dirname(os.path.abspath(__file__))
FONT = "/usr/share/fonts/opentype/inter/Inter-Bold.otf"
if not os.path.exists(FONT):
    FONT = None

P = 2.54

# ------------------------------------------------------------------ the box
WALL = 2.4
FLOOR = 2.4
LID_T = 3.0
H_IN = 36.0
IN = dict(x0=0.0, x1=124.0, y0=-23.0, y1=23.0, r_tail=6.0, r_nose=16.0)
CL = 0.3

# ------------------------------------------------------------------ ELEGOO ESP32, upside down
# Board 51 x 28 x 1.6, pin rows 25.4 apart, 15 pins a row, pin 1 3.0 mm from the USB end.
# Upside down, its WROOM-32 can sits on a 2 mm pedestal with 1 mm foam tape, so the pins point up.
ESP = dict(l=51.0, w=28.0, t=1.6, pin1=3.0, rows=25.4)
PED_H, TAPE = 2.0, 1.0
CAN = dict(l=17.6, w=16.8, h=2.3, module_t=0.8, module_l=25.5, module_w=18.0)
ESP_X0 = 0.5                                     # USB end of the board; the socket sticks out 0.5 to x = 0
ESP_FACE = PED_H + TAPE + CAN["h"] + CAN["module_t"]   # component side, facing down
ESP_BACK = ESP_FACE + ESP["t"]                   # bare side, facing up
USB_RX = dict(w=8.94, d=7.35, h=3.26)
USB_Z = ESP_FACE - USB_RX["h"] / 2               # socket centre
ROW_3V3_Y, ROW_VIN_Y = -ESP["rows"] / 2, ESP["rows"] / 2
HDR_SPACER, HDR_PIN = 2.5, 6.0                   # header plastic, and pin length beyond it


def esp_pin(row, n):
    """(x, y) of pin n (1 = at the USB end) in row '3V3' or 'VIN'."""
    return ESP_X0 + ESP["pin1"] + (n - 1) * P, ROW_3V3_Y if row == "3V3" else ROW_VIN_Y


ESP_PINS = {"3V3": ["3V3", "GND", "D15", "D2", "D4", "RX2", "TX2", "D5", "D18", "D19", "D21", "RX0", "TX0", "D22", "D23"],
            "VIN": ["VIN", "GND", "D13", "D12", "D14", "D27", "D26", "D25", "D33", "D32", "D35", "D34", "VN", "VP", "EN"]}

# USB-C port through the tail wall: a close slot for the plug's metal shell, and a pocket outside
# for the moulded body, leaving 0.8 mm of wall so the plug seats fully.
USB_PORT = dict(w=9.5, h=3.9, pocket_w=13.4, pocket_h=7.6, web=0.8)

# ------------------------------------------------------------------ ERDI LR1200E2 laser, lens down
LASER = dict(a=24.6, b=13.3, depth=25.7, lens_window=(21.6, 10.7), plug=(6.0, 8.0, 4.0))
CRADLE = dict(wall=2.0, h=14.0, ix=LASER["b"] + 0.6, iy=LASER["a"] + 0.6)
LZ = dict(xc=54.0 + CRADLE["wall"] + CRADLE["ix"] / 2, yc=0.0)
WINDOW = (LASER["lens_window"][1] + 1.0, LASER["lens_window"][0] + 1.0)

# ------------------------------------------------------------------ Adafruit BMP585 on a seat
# 25.40 x 17.78 x 1.57 (Adafruit's STEP), turned so its two STEMMA QT sockets face the sides of
# the box. Its header pins point down, unused, at the tail edge of the board.
BMP = dict(x0=76.0, lx=17.78, wy=25.4, t=1.57, z=10.0)
BMP_PIN_X = BMP["x0"] + 1.27

# ------------------------------------------------------------------ Matek ASPD-4525 on a tall seat
# Board about 22 x 16 (estimate), header along one long edge, barbs out the other side.
# It sits label up on a 22 mm seat; the jumper sockets hang from its pins beside the seat.
MATEK = dict(x0=97.0, l=22.0, w=16.0, t=1.6, z=22.0, pin_y=12.0, body=(12.0, 10.0, 7.2), barb_d=2.4, barb_l=6.5)

# ------------------------------------------------------------------ lid hardware
BOSS_D = 7.5
INSERT_D, INSERT_DEPTH = 4.0, 6.0
BOSSES = [(4.5, -19.0), (4.5, 19.0), (53.0, -19.0), (53.0, 19.0), (96.0, -19.0), (96.0, 19.0)]
MOUNT = dict(x=81.0, y=0.0, boss_d=22.0, boss_h=6.5, nut_af=11.35, nut_t=5.8, hole=6.6)

PROBE = dict(y=-10.0, x0=102.0, x1=120.0, d=4.0)
SADDLE = dict(w=18.0, h=13.0, v=2.5, cap_h=6.0)
CAP_SCREWS = [(111.0, PROBE["y"] - 5.5), (111.0, PROBE["y"] + 5.5)]       # from the top, into the saddle
SADDLE_SCREWS = [(104.5, PROBE["y"] - 5.5), (117.5, PROBE["y"])]          # from under the lid, into the saddle
HOSE_PORT = dict(x=97.0, y=-9.0, l=8.0, w=7.0)
TEXT_X = 40.0

# ------------------------------------------------------------------ optional SHT41, outside the left wall
# Adafruit 5776: 25.5 x 17.6 board (Adafruit's page), STEMMA QT sockets at the two short ends, like
# the BMP585. It rides in grooved rails 10 mm off the wall, parts side (sensor and sockets) facing
# the wall, so it sits in a shaded channel the airflow runs through, under a roof, ahead of the
# louvres and far from the ESP32. The rails grip only the long edges, so no hole positions are
# assumed; the board must have no header pins soldered.
# Two STEMMA QT cables pass the wall through one slot: the BMP585's left socket out to the SHT41,
# and cable B from the SHT41 back in to the Matek.
SHT = dict(l=25.5, h=17.6, t=1.6, x0=92.0, z0=0.5)
WALL_OUT = IN["y1"] + WALL                      # outside face of the left wall
HOLDER = dict(x0=80.0, x1=121.0, z0=-1.5, z1=20.5, t=3.0, gap=10.0, lip=1.6, groove=1.0, roof=2.0,
              rail_x0=89.0, strut=3.0)
SHT_Y = WALL_OUT + HOLDER["t"] + HOLDER["gap"]  # the board's parts side
CABLE_SLOT = dict(x=104.0, z=12.0, l=7.6, h=4.6)  # a JST SH plug is about 6.0 x 4.3
HOLDER_SCREWS = [(85.0, 5.0), (104.0, 3.5)]     # M3 x 10 from outside, nuts inside the box


# ------------------------------------------------------------------ helpers
def plan(off, z0, z1):
    x0, x1 = IN["x0"] - off, IN["x1"] + off
    y0, y1 = IN["y0"] - off, IN["y1"] + off
    rt, rn = IN["r_tail"] + off, IN["r_nose"] + off
    c = math.cos(math.radians(45))
    w = (cq.Workplane("XY", origin=(0, 0, z0))
         .moveTo(x0 + rt, y0).lineTo(x1 - rn, y0)
         .threePointArc((x1 - rn + rn * c, y0 + rn - rn * c), (x1, y0 + rn))
         .lineTo(x1, y1 - rn)
         .threePointArc((x1 - rn + rn * c, y1 - rn + rn * c), (x1 - rn, y1))
         .lineTo(x0 + rt, y1)
         .threePointArc((x0 + rt - rt * c, y1 - rt + rt * c), (x0, y1 - rt))
         .lineTo(x0, y0 + rt)
         .threePointArc((x0 + rt - rt * c, y0 + rt - rt * c), (x0 + rt, y0))
         .close())
    return w.extrude(z1 - z0)


def box(x0, y0, z0, x1, y1, z1):
    return (cq.Workplane("XY").box(abs(x1 - x0), abs(y1 - y0), abs(z1 - z0), centered=False)
            .translate((min(x0, x1), min(y0, y1), min(z0, z1))))


def cyl(x, y, z0, z1, d):
    return cq.Workplane("XY", origin=(x, y, z0)).circle(d / 2).extrude(z1 - z0)


def xcyl(x0, x1, y, z, d):
    return cq.Workplane("YZ", origin=(x0, y, z)).circle(d / 2).extrude(x1 - x0)


def stadium_x(x0, x1, y, z, w, h):
    """A rounded slot in the YZ plane, extruded along X from x0 to x1."""
    return cq.Workplane("YZ", origin=(x0, y, z)).slot2D(w, h).extrude(x1 - x0)


def ycyl(x, y0, y1, z, d):
    """A cylinder along Y from y0 up to y1."""
    return cq.Workplane("XZ", origin=(x, y1, z)).circle(d / 2).extrude(y1 - y0)


def hexagon(x, y, z0, z1, af):
    return cq.Workplane("XY", origin=(x, y, z0)).polygon(6, af / math.cos(math.radians(30))).extrude(z1 - z0)


# ------------------------------------------------------------------ printed parts
def make_body():
    shell = plan(WALL, -FLOOR, H_IN).cut(plan(0, 0, H_IN + 1))
    try:
        shell = shell.faces("<Z").edges().chamfer(0.8)
    except Exception:
        pass
    shell = shell.cut(plan(WALL + 1.0, 9.6, 10.4).cut(plan(WALL - 0.5, 9.0, 11.0)))   # styling groove

    # ESP32 pedestal under its can, and side stops so it sits square
    cx0 = ESP_X0 + ESP["l"] - CAN["module_l"] + 0.7
    shell = shell.union(box(cx0 + 0.3, -CAN["w"] / 2 + 0.4, 0, cx0 + CAN["l"] - 0.3, CAN["w"] / 2 - 0.4, PED_H))
    for s in (-1, 1):
        y_in = s * (ESP["w"] / 2 + CL)
        shell = shell.union(box(30.0, y_in, 0, 44.0, y_in + s * 1.6, ESP_BACK - 0.4))
    shell = shell.union(box(ESP_X0 + ESP["l"] + CL, -8.0, 0, ESP_X0 + ESP["l"] + CL + 1.6, 8.0, ESP_BACK - 0.4))

    # bosses for M3 heat-set inserts
    for (x, y) in BOSSES:
        shell = shell.union(cyl(x, y, 0, H_IN, BOSS_D))
        shell = shell.cut(cyl(x, y, H_IN - INSERT_DEPTH, H_IN + 1, INSERT_D))
        shell = shell.cut(cyl(x, y, H_IN - INSERT_DEPTH - 2.5, H_IN, 2.6))

    # laser cradle, window, cable-tie slots
    cw, ch, ix, iy = CRADLE["wall"], CRADLE["h"], CRADLE["ix"], CRADLE["iy"]
    xc, yc = LZ["xc"], LZ["yc"]
    cr = box(xc - ix / 2 - cw, yc - iy / 2 - cw, 0, xc + ix / 2 + cw, yc + iy / 2 + cw, ch)
    cr = cr.cut(box(xc - ix / 2, yc - iy / 2, 0, xc + ix / 2, yc + iy / 2, ch + 1))
    cr = cr.cut(box(xc - ix / 2 - cw - 1, yc - 4.5, 5.0, xc - ix / 2 + 0.1, yc + 4.5, ch + 1))
    shell = shell.union(cr)
    wx, wy = WINDOW
    shell = shell.cut(cq.Workplane("XY", origin=(xc, yc, -FLOOR - 0.01)).rect(wx + 2 * FLOOR, wy + 2 * FLOOR)
                      .workplane(offset=FLOOR + 0.02).rect(wx, wy).loft())
    for s in (-1, 1):
        ty = yc + s * (iy / 2 + cw + 1.6)
        shell = shell.cut(box(xc - 2.0, ty - 0.8, -FLOOR - 1, xc + 2.0, ty + 0.8, 1))

    # BMP585 seat, open on the side its header pins hang
    shell = shell.union(box(BMP_PIN_X + 3.0, -BMP["wy"] / 2 + 6.5, 0, BMP["x0"] + BMP["lx"] - 0.5, BMP["wy"] / 2 - 6.5, BMP["z"]))
    shell = shell.cut(cyl(BMP["x0"] + BMP["lx"] / 2, 0.0, BMP["z"] - 1.5, BMP["z"] + 1, 6.0))   # air under the sensor

    # Matek seat, open on the side its sockets hang
    m = MATEK
    shell = shell.union(box(m["x0"] + 1.0, -m["w"] + m["pin_y"] + 1.5, 0, m["x0"] + m["l"] - 1.0, m["pin_y"] - 4.0, m["z"]))

    # USB-C port: close slot for the plug shell, pocket for the moulded body
    up = USB_PORT
    shell = shell.cut(stadium_x(-WALL - 1, 0.5, 0.0, USB_Z, up["w"], up["h"]))
    shell = shell.cut(stadium_x(-WALL - 1, -up["web"], 0.0, USB_Z, up["pocket_w"], up["pocket_h"]))
    shell = shell.cut(cq.Workplane("YZ", origin=(-WALL - 0.01, 0.0, USB_Z)).slot2D(up["pocket_w"] + 1.6, up["pocket_h"] + 1.6)
                      .workplane(offset=0.8).slot2D(up["pocket_w"], up["pocket_h"]).loft())

    # louvres beside the BMP585, so the box breathes
    for z in (24.0, 28.0, 32.0):
        for y in (IN["y0"] - WALL / 2, IN["y1"] + WALL / 2):
            shell = shell.cut(cq.Workplane("XZ", origin=(BMP["x0"] + BMP["lx"] / 2, y + 3, z)).slot2D(16.0, 2.0).extrude(6))

    for (x, y) in ((14.0, -16.0), (14.0, 16.0), (106.0, -14.0), (106.0, 14.0)):
        shell = shell.cut(cyl(x, y, -FLOOR - 0.01, -FLOOR + 0.8, 10.5))

    # SHT41: a slot in the left wall for its two cables, and the holder's two screw holes
    cs = CABLE_SLOT
    shell = shell.cut(cq.Workplane("XZ", origin=(cs["x"], WALL_OUT + 1, cs["z"])).slot2D(cs["l"], cs["h"]).extrude(WALL + 2))
    for (x, z) in HOLDER_SCREWS:
        shell = shell.cut(ycyl(x, IN["y1"] - 1, WALL_OUT + 1, z, 3.4))
    return shell


def make_lid():
    z0 = H_IN
    lid = plan(WALL, z0, z0 + LID_T)
    try:
        lid = lid.faces(">Z").edges().chamfer(2.2)
    except Exception:
        pass
    lip = plan(-0.25, z0 - 4.0, z0).cut(plan(-1.85, z0 - 5.0, z0 + 1))
    for (x, y) in BOSSES:
        lip = lip.cut(cyl(x, y, z0 - 6, z0 + 1, BOSS_D + 1.2))
    lid = lid.union(lip)
    for (x, y) in BOSSES:
        lid = lid.cut(cyl(x, y, z0 - 1, z0 + LID_T + 1, 3.4))
        lid = lid.cut(cyl(x, y, z0 + LID_T - 0.8, z0 + LID_T + 1, 6.6))

    m = MOUNT
    lid = lid.union(cyl(m["x"], m["y"], z0 - m["boss_h"], z0, m["boss_d"]))
    lid = lid.cut(hexagon(m["x"], m["y"], z0 - m["boss_h"] - 0.01, z0 - m["boss_h"] + m["nut_t"], m["nut_af"]))
    lid = lid.cut(cyl(m["x"], m["y"], z0 - 2, z0 + LID_T + 1, m["hole"]))
    lid = lid.cut(cyl(m["x"], m["y"], z0 + LID_T - 0.6, z0 + LID_T + 1, 16.0))

    for (x, y) in SADDLE_SCREWS:
        lid = lid.cut(cyl(x, y, z0 - 1, z0 + LID_T + 1, 3.4))

    hp = HOSE_PORT
    lid = lid.cut(cq.Workplane("XY", origin=(hp["x"], hp["y"], z0 - 1)).slot2D(hp["l"], hp["w"]).extrude(LID_T + 2))
    lid = lid.cut(cq.Workplane("XY", origin=(hp["x"], hp["y"], z0 + LID_T - 0.8)).slot2D(hp["l"], hp["w"])
                  .workplane(offset=0.81).slot2D(hp["l"] + 1.6, hp["w"] + 1.6).loft())

    zt = z0 + LID_T
    lid = lid.cut(cq.Workplane("XY", origin=(TEXT_X, 0.0, zt - 0.6)).rect(54.0, 21.0).extrude(1.0).edges("|Z").fillet(3.5))
    if FONT:
        lid = lid.cut(cq.Workplane("XY", origin=(TEXT_X, 3.2, zt - 0.6))
                      .text("TRUE HORIZON", 5.2, -0.6, fontPath=FONT, halign="center", valign="center"))
        lid = lid.cut(cq.Workplane("XY", origin=(TEXT_X, -4.8, zt - 0.6))
                      .text("SENSOR POD  /  TEST BOX", 2.6, -0.6, fontPath=FONT, halign="center", valign="center"))
    for dx in (0.0, 5.0, 10.0):
        cx = 104.0 + dx
        lid = lid.cut(cq.Workplane("XY", origin=(cx, 12.0, zt - 0.6))
                      .polyline([(-1.6, -4.5), (1.8, 0.0), (-1.6, 4.5), (-3.6, 4.5), (-0.2, 0.0), (-3.6, -4.5)]).close()
                      .extrude(1.0))
    return lid


def vgroove(x0, x1, y, z_face, depth, up):
    s = 1 if up else -1
    pts = [(y - depth - 0.01, z_face + s * 0.01), (y + depth + 0.01, z_face + s * 0.01), (y, z_face - s * depth)]
    return cq.Workplane("YZ", origin=(x0, 0, 0)).polyline(pts).close().extrude(x1 - x0)


def cap_gap(d):
    return d * math.sqrt(2) - 2 * SADDLE["v"]


def probe_z(d):
    return H_IN + LID_T + SADDLE["h"] - SADDLE["v"] + d / 2 * math.sqrt(2)


def make_saddle():
    z0 = H_IN + LID_T
    w, h, v = SADDLE["w"], SADDLE["h"], SADDLE["v"]
    x0, x1, y = PROBE["x0"], PROBE["x1"], PROBE["y"]
    s = box(x0, y - w / 2, z0, x1, y + w / 2, z0 + h).edges("|Z").fillet(3.0)
    s = s.cut(cq.Workplane("XZ", origin=(0, y + w, 0))
              .polyline([(x1 - 3.5, z0 + h + 1), (x1 + 1, z0 + h + 1), (x1 + 1, z0 + 4.0)]).close().extrude(2 * w))
    s = s.cut(vgroove(x0 - 1, x1 + 1, y, z0 + h, v, up=True))
    for (x, yy) in CAP_SCREWS:          # inserts from the top for the cap screws
        s = s.cut(cyl(x, yy, z0 + h - INSERT_DEPTH, z0 + h + 1, INSERT_D))
    for (x, yy) in SADDLE_SCREWS:       # inserts from below for the screws through the lid
        s = s.cut(cyl(x, yy, z0 - 1, z0 + 6.5, INSERT_D))
    return s


def make_cap():
    zs = H_IN + LID_T + SADDLE["h"]
    z0 = zs + cap_gap(PROBE["d"])
    w, v, hc = SADDLE["w"], SADDLE["v"], SADDLE["cap_h"]
    x0, x1, y = CAP_SCREWS[0][0] - 6.0, CAP_SCREWS[0][0] + 6.0, PROBE["y"]
    c = box(x0, y - w / 2, z0, x1, y + w / 2, z0 + hc).edges("|Z").fillet(3.0)
    c = c.faces(">Z").edges().fillet(1.5)
    c = c.cut(vgroove(x0 - 1, x1 + 1, y, z0, v, up=False))
    for (x, yy) in CAP_SCREWS:
        c = c.cut(cyl(x, yy, z0 - 1, z0 + hc + 1, 3.4))
        c = c.cut(cyl(x, yy, z0 + hc - 3.0, z0 + hc + 1, 6.0))
    return c


def make_sht_holder():
    """Plate on the wall, roof over the board, and two rails whose grooves hold the board's long edges."""
    h, b = HOLDER, SHT
    y0, y1 = WALL_OUT, WALL_OUT + h["t"]                    # the plate
    gy0, gy1 = SHT_Y - 0.15, SHT_Y + b["t"] + 0.15          # the groove, across the board's thickness
    ry0, ry1 = gy0 - h["lip"], gy1 + h["lip"]               # the rails
    zb, zt = b["z0"], b["z0"] + b["h"]                      # the board's bottom and top edges
    rb1 = zb + h["groove"]                                  # top of the bottom rail
    rt0 = zt - h["groove"]                                  # bottom of the top rail
    roof0 = h["z1"] - h["roof"]
    stop = b["x0"] - 0.2                                    # the board slides in from the nose to here

    p = box(h["x0"], y0, h["z0"], h["x1"], y1, h["z1"])
    p = p.union(box(h["rail_x0"], y1, roof0, h["x1"], ry1, h["z1"]))                  # roof
    p = p.union(box(h["rail_x0"], ry0, rt0, h["x1"], ry1, roof0))                     # top rail
    p = p.union(box(h["rail_x0"], ry0, h["z0"], h["x1"], ry1, rb1))                   # bottom rail
    for xs in (h["rail_x0"], h["x1"] - h["strut"]):                                   # struts under it
        p = p.union(box(xs, y1, h["z0"], xs + h["strut"], ry0, rb1))
    p = p.cut(box(stop, gy0, zb, h["x1"] + 1, gy1, rb1 + 0.01))                       # bottom groove
    p = p.cut(box(stop, gy0, rt0 - 0.01, h["x1"] + 1, gy1, zt + 0.4))                 # top groove
    cs = CABLE_SLOT
    p = p.cut(cq.Workplane("XZ", origin=(cs["x"], y1 + 1, cs["z"])).slot2D(cs["l"] + 1.4, cs["h"] + 1.4).extrude(h["t"] + 2))
    for (x, z) in HOLDER_SCREWS:
        p = p.cut(ycyl(x, y0 - 1, y1 + 1, z, 3.4))
        p = p.cut(ycyl(x, y1 - 1.6, y1 + 1, z, 6.2))                                  # head counterbore
    return p


# ------------------------------------------------------------------ reference parts
def make_esp32():
    x0, zf, zb = ESP_X0, ESP_FACE, ESP_BACK
    r = {}
    r["esp_pcb"] = box(x0, -ESP["w"] / 2, zf, x0 + ESP["l"], ESP["w"] / 2, zb)
    mx1 = x0 + ESP["l"]
    r["esp_module"] = box(mx1 - CAN["module_l"], -CAN["module_w"] / 2, zf - CAN["module_t"], mx1, CAN["module_w"] / 2, zf)
    cx0 = mx1 - CAN["module_l"] + 0.7
    r["esp_can"] = box(cx0, -CAN["w"] / 2, PED_H + TAPE, cx0 + CAN["l"], CAN["w"] / 2, zf - CAN["module_t"])
    r["esp_tape"] = box(cx0 + 0.5, -CAN["w"] / 2 + 0.5, PED_H, cx0 + CAN["l"] - 0.5, CAN["w"] / 2 - 0.5, PED_H + TAPE)
    r["esp_usb"] = box(0.0, -USB_RX["w"] / 2, zf - USB_RX["h"], USB_RX["d"], USB_RX["w"] / 2, zf)
    r["esp_chips"] = (box(x0 + 11, -2.5, zf - 0.9, x0 + 16, 2.5, zf)
                      .union(box(x0 + 18, -8, zf - 1.6, x0 + 22, -5, zf))
                      .union(box(x0 + 3, 9.5, zf - 1.8, x0 + 7, 12.5, zf))
                      .union(box(x0 + 3, -12.5, zf - 1.8, x0 + 7, -9.5, zf)))
    hdr, pins = None, None
    for row in ("3V3", "VIN"):
        for n in range(1, 16):
            x, y = esp_pin(row, n)
            h = box(x - 1.27, y - 1.27, zb, x + 1.27, y + 1.27, zb + HDR_SPACER)
            p = box(x - 0.32, y - 0.32, zb + HDR_SPACER, x + 0.32, y + 0.32, zb + HDR_SPACER + HDR_PIN)
            hdr = h if hdr is None else hdr.union(h)
            pins = p if pins is None else pins.union(p)
    r["esp_headers"] = hdr
    r["esp_pins"] = pins
    return r


def make_bmp585():
    x0, z = BMP["x0"], BMP["z"]
    x1 = x0 + BMP["lx"]
    b = box(x0, -BMP["wy"] / 2, z, x1, BMP["wy"] / 2, z + BMP["t"])
    zt = z + BMP["t"]
    xm = x0 + BMP["lx"] / 2
    qt = (box(xm - 3.0, -BMP["wy"] / 2 + 0.7, zt, xm + 3.0, -BMP["wy"] / 2 + 5.65, zt + 2.96)
          .union(box(xm - 3.0, BMP["wy"] / 2 - 5.65, zt, xm + 3.0, BMP["wy"] / 2 - 0.7, zt + 2.96)))
    sensor = cyl(xm, 0.0, zt, zt + 1.8, 3.25)
    hdr = box(BMP_PIN_X - 1.27, -10.16, z - HDR_SPACER, BMP_PIN_X + 1.27, 10.16, z)
    pins = box(BMP_PIN_X - 0.32, -9.5, z - HDR_SPACER - HDR_PIN, BMP_PIN_X + 0.32, 9.5, z - HDR_SPACER)
    return {"bmp_pcb": b, "bmp_qt": qt, "bmp_sensor": sensor, "bmp_header": hdr.union(pins)}


def bmp_qt_socket(side):
    """(x, y, z) of the mouth of the STEMMA QT socket on side -1 (right) or +1 (left)."""
    return BMP["x0"] + BMP["lx"] / 2, side * (BMP["wy"] / 2 - 0.7), BMP["z"] + BMP["t"] + 1.5


def matek_geom():
    m = MATEK
    xc = m["x0"] + m["l"] / 2
    y_pins = m["pin_y"]
    y_out = y_pins - m["w"] + 1.5          # outer edge, away from the pins
    bl, bw, bh = m["body"]
    body_y0 = y_out + 2.0
    bz = m["z"] + m["t"] + bh / 2
    barbs = [(xc - 2.5, "static"), (xc + 2.5, "total")]
    return xc, y_pins, y_out, body_y0, bz, barbs


def matek_pin_x(n):
    """Matek header, 6 pins from the tail end: G, 5V, SCL, SDA, G, 3V3."""
    xc = MATEK["x0"] + MATEK["l"] / 2
    return xc - 2.5 * P + (n - 1) * P


MATEK_PINS = ["G", "5V", "SCL", "SDA", "G", "3V3"]


def make_matek():
    m = MATEK
    xc, yp, yo, by0, bz, barbs = matek_geom()
    z = m["z"]
    b = box(m["x0"], yo, z, m["x0"] + m["l"], yo + m["w"], z + m["t"])
    bl, bw, bh = m["body"]
    body = box(xc - bl / 2, by0, z + m["t"], xc + bl / 2, by0 + bw, z + m["t"] + bh)
    barb = None
    for (bx, _) in barbs:
        c = (cq.Workplane("XZ", origin=(bx, by0, bz)).circle(m["barb_d"] / 2).extrude(m["barb_l"])
             .union(cq.Workplane("XZ", origin=(bx, by0 - m["barb_l"] + 2.0, bz)).circle(1.6).extrude(1.2)))
        barb = c if barb is None else barb.union(c)
    jst = box(m["x0"] + 1.0, yp - 4.5, z + m["t"], m["x0"] + 5.5, yp - 0.5, z + m["t"] + 4.2)
    hdr = box(matek_pin_x(1) - 1.27, yp - 1.27, z - HDR_SPACER, matek_pin_x(6) + 1.27, yp + 1.27, z)
    pins = box(matek_pin_x(1) - 0.32, yp - 0.32, z - HDR_SPACER - HDR_PIN, matek_pin_x(6) + 0.32, yp + 0.32, z - HDR_SPACER)
    return {"matek_pcb": b, "matek_sensor": body, "matek_barbs": barb, "matek_jst": jst, "matek_header": hdr.union(pins)}


def make_laser():
    xc, yc = LZ["xc"], LZ["yc"]
    a, b, d = LASER["a"], LASER["b"], LASER["depth"]
    body = box(xc - b / 2, yc - a / 2, 0.0, xc + b / 2, yc + a / 2, d).edges("|Z").fillet(1.0)
    lenses = cyl(xc, yc - 5.6, -0.01, 0.4, 7.0).union(cyl(xc, yc + 4.4, -0.01, 0.4, 9.5))
    px, py, pz = LASER["plug"]
    plug = box(xc - px / 2, yc - py / 2, d, xc + px / 2, yc + py / 2, d + pz)
    return {"laser_body": body.cut(lenses), "laser_lens": lenses.translate((0, 0, -0.02)), "laser_plug": plug}


def sht_qt_socket(end):
    """(x, z) of the mouth of the SHT41's STEMMA QT socket at its tail (-1) or nose (+1) end."""
    x = SHT["x0"] if end < 0 else SHT["x0"] + SHT["l"]
    return x, SHT["z0"] + SHT["h"] / 2


def make_sht41():
    b = SHT
    x0, x1, z0, z1 = b["x0"], b["x0"] + b["l"], b["z0"], b["z0"] + b["h"]
    pcb = box(x0, SHT_Y, z0, x1, SHT_Y + b["t"], z1)
    zc = (z0 + z1) / 2
    qt = (box(x0, SHT_Y - 2.96, zc - 3.0, x0 + 4.95, SHT_Y, zc + 3.0)
          .union(box(x1 - 4.95, SHT_Y - 2.96, zc - 3.0, x1, SHT_Y, zc + 3.0)))
    xm = (x0 + x1) / 2
    sensor = box(xm - 0.75, SHT_Y - 0.5, zc - 0.75, xm + 0.75, SHT_Y, zc + 0.75)
    return {"sht_pcb": pcb, "sht_qt": qt, "sht_sensor": sensor}


def make_probe():
    d = PROBE["d"]
    z, y = probe_z(d), PROBE["y"]
    tube = xcyl(PROBE["x0"] - 4.0, PROBE["x1"] + 62.0, y, z, d)
    tip = cq.Workplane("YZ", origin=(PROBE["x1"] + 62.0, y, z)).circle(d / 2).workplane(offset=6.0).circle(0.6).loft()
    hub = box(PROBE["x0"] - 14.0, y - 4.5, z - 4.5, PROBE["x0"] - 4.0, y + 4.5, z + 4.5).edges().fillet(1.2)
    straight = xcyl(PROBE["x0"] - 21.0, PROBE["x0"] - 14.0, y, z, 2.6)
    angled = (cq.Workplane("XY").cylinder(6.0, 1.3).rotate((0, 0, 0), (0, 1, 0), -45)
              .translate((PROBE["x0"] - 12.8, y, z - 6.3)))
    return {"probe_tube": tube.union(tip), "probe_hub": hub, "probe_outlets": straight.union(angled)}


# ------------------------------------------------------------------ build
def export(name, wp, step=False):
    cq.exporters.export(wp, os.path.join(HERE, f"{name}.stl"), tolerance=0.02, angularTolerance=0.15)
    if step:
        cq.exporters.export(wp, os.path.join(HERE, f"{name}.step"))


def build(write=True):
    # Without the Inter font the lid would lose its lettering: keep the lid already built, then.
    lid_step = os.path.join(HERE, "Test-box-lid.step")
    keep_lid = FONT is None and os.path.exists(lid_step)
    if keep_lid:
        print("Inter font not found: keeping the lid in Test-box-lid.step as it is")
    lid = cq.importers.importStep(lid_step) if keep_lid else make_lid()
    printed = {"Test-box-body": make_body(), "Test-box-lid": lid,
               "Probe-saddle": make_saddle(), "Probe-cap": make_cap(), "SHT41-holder": make_sht_holder()}
    ref = {}
    for fn in (make_esp32, make_bmp585, make_matek, make_laser, make_probe, make_sht41):
        ref.update(fn())
    if write:
        for n, wp in printed.items():
            if not (keep_lid and n == "Test-box-lid"):
                export(n, wp, step=True)
        os.makedirs(os.path.join(HERE, "reference"), exist_ok=True)
        for n, wp in ref.items():
            cq.exporters.export(wp, os.path.join(HERE, "reference", f"{n}.stl"), tolerance=0.03, angularTolerance=0.2)
        asm = cq.Assembly(name="Pod-test-box")
        colors = {"Test-box-body": (0.17, 0.18, 0.2), "Test-box-lid": (0.17, 0.18, 0.2),
                  "Probe-saddle": (0.93, 0.36, 0.08), "Probe-cap": (0.93, 0.36, 0.08),
                  "SHT41-holder": (0.93, 0.36, 0.08)}
        for n, wp in printed.items():
            asm.add(wp, name=n, color=cq.Color(*colors[n]))
        for n, wp in ref.items():
            asm.add(wp, name=n, color=cq.Color(0.5, 0.55, 0.5))
        asm.save(os.path.join(HERE, "Pod-test-box-assembly.step"))
    return printed, ref


def clearance_zones():
    """Space that must stay empty: plug bodies, jumper sockets, the laser's lead, hoses leaving the barbs."""
    z = {}
    z["usb_plug_path"] = stadium_x(-WALL - 1, 0.0, 0.0, USB_Z, USB_RX["w"], USB_RX["h"])
    soc = None
    for row in ("3V3", "VIN"):
        for n in range(1, 16):
            x, y = esp_pin(row, n)
            s = box(x - 1.25, y - 1.25, ESP_BACK + HDR_SPACER, x + 1.25, y + 1.25, ESP_BACK + HDR_SPACER + 14.0)
            soc = s if soc is None else soc.union(s)
    z["esp_sockets"] = soc
    yp = MATEK["pin_y"]
    z["matek_sockets"] = box(matek_pin_x(1) - 1.25, yp - 1.25, MATEK["z"] - HDR_SPACER - 14.0, matek_pin_x(6) + 1.25, yp + 1.25, MATEK["z"] - HDR_SPACER)
    xc = LZ["xc"]
    z["laser_lead"] = box(xc - 3.0, -4.0, LASER["depth"] + LASER["plug"][2], xc + 3.0, 4.0, LASER["depth"] + LASER["plug"][2] + 4.0)
    for side, s in (("bmp_qt_right", -1), ("bmp_qt_left", 1)):
        x, y, zz = bmp_qt_socket(s)
        z[side] = box(x - 3.0, y, zz - 1.5, x + 3.0, y + s * 8.0, zz + 1.5)
    for side, e in (("sht_plug_tail", -1), ("sht_plug_nose", 1)):         # plug and cable bend at each end
        x, zz = sht_qt_socket(e)
        z[side] = box(x, SHT_Y - 2.96, zz - 3.0, x + e * 6.0, SHT_Y, zz + 3.0)
    cs = CABLE_SLOT
    z["sht_cable_slot"] = cq.Workplane("XZ", origin=(cs["x"], WALL_OUT + 0.5, cs["z"])).slot2D(6.2, 4.4).extrude(WALL + 1.0)
    z["sht_nuts"] = None
    for (x, zz) in HOLDER_SCREWS:
        n = cq.Workplane("XZ", origin=(x, IN["y1"], zz)).polygon(6, 5.5 / math.cos(math.radians(30))).extrude(2.6)
        z["sht_nuts"] = n if z["sht_nuts"] is None else z["sht_nuts"].union(n)
    xcm, yp, yo, by0, bz, barbs = matek_geom()
    z["hose_ends"] = box(xcm - 5.0, by0 - MATEK["barb_l"] - 8.0, bz - 2.5, xcm + 5.0, by0 - MATEK["barb_l"], bz + 2.5)
    return z


def check(printed, ref):
    print("part volumes (cm3) and sizes (mm):")
    for n, wp in printed.items():
        bb = wp.val().BoundingBox()
        print(f"  {n:16s} {wp.val().Volume() / 1000:6.1f}   {bb.xlen:6.1f} x {bb.ylen:5.1f} x {bb.zlen:5.1f}  valid={wp.val().isValid()}")
    zones = clearance_zones()
    allp = {**printed, **ref, **{"zone:" + k: v for k, v in zones.items()}}
    names = list(allp)
    bad = 0
    print("interferences (mm3):")
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            if a not in printed and b not in printed:
                if not (a.startswith("zone:") ^ b.startswith("zone:")):
                    continue
                if a.split(":")[-1].split("_")[0] == b.split(":")[-1].split("_")[0]:
                    continue
            try:
                v = allp[a].intersect(allp[b]).val().Volume()
            except Exception:
                v = 0.0
            if v > 0.01:
                bad += 1
                print(f"  {a} x {b}: {v:.2f}")
    print("  none" if not bad else f"  {bad} pairs")
    print(f"USB socket centre z={USB_Z:.2f}; probe centre z={probe_z(PROBE['d']):.2f}; cap gap {cap_gap(PROBE['d']):.2f}")


if __name__ == "__main__":
    only_check = len(sys.argv) > 1 and sys.argv[1] == "check"
    pr, rf = build(write=not only_check)
    check(pr, rf)
