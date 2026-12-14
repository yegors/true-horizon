"""True Horizon cabin case, version 2, with the battery layer.

Three printed parts:
  * Front shell: bezel and walls. The CrowPanel sits in it face down, its glass
    flush with the front face, held by four M3 hex standoffs that thread into
    the bezel.
  * Battery tray: sits on the first 6 mm of the standoffs, above the panel's
    parts, and holds a 10,000 mAh pouch cell between the panel and the modules.
  * Back cover: carries every module (GPS, ADS-B, IMU, barometer) and both
    antenna connectors, and screws onto the standoffs.

The power switch is a sub-miniature toggle in a guard boss on the USB-side
wall. It is wired across the board's own switch SW1, which stays at OFF.

Coordinates are the CrowPanel's own board coordinates (Elecrow STEP and Eagle
board): x along the long edge with the USB-C sockets at x = 132, y up with the
Grove sockets near y = 80, z out of the back of the board. The board's back
face is z = 0, its front face z = -1.6 and the cover glass z = -7.3. Seen from
the back, x runs to the right and y up.

Run with CadQuery 2.x:  python case_v2.py  [out_dir]
"""
import math
import sys
from pathlib import Path

import cadquery as cq

from params import *  # noqa: F401,F403  (measured parts and design choices)


def rrect(x0, y0, x1, y1, r):
    return (cq.Workplane("XY").center((x0 + x1) / 2, (y0 + y1) / 2)
            .rect(x1 - x0, y1 - y0))


def rbox(x0, y0, x1, y1, z0, z1, r):
    w = cq.Workplane("XY").workplane(offset=z0).center((x0 + x1) / 2, (y0 + y1) / 2)
    s = w.rect(x1 - x0, y1 - y0).extrude(z1 - z0)
    if r > 0:
        s = s.edges("|Z").fillet(r)
    return s


def box(x0, y0, x1, y1, z0, z1):
    return rbox(x0, y0, x1, y1, z0, z1, 0)


def cyl(x, y, z0, z1, d):
    return cq.Workplane("XY").workplane(offset=z0).center(x, y).circle(d / 2).extrude(z1 - z0)


def stadium_x(xc_from, xc_to, yc, zc, w, h):
    """Stadium (rounded slot) in a YZ plane, extruded along +x."""
    r = min(w, h) / 2
    wp = cq.Workplane("YZ", origin=(xc_from, 0, 0)).center(yc, zc)
    return wp.slot2D(max(w, h), min(w, h), 0 if w >= h else 90).extrude(xc_to - xc_from)


def stadium_y(y_from, y_to, xc, zc, w, h):
    wp = cq.Workplane("XZ", origin=(0, y_from, 0)).center(xc, zc)
    return wp.slot2D(max(w, h), min(w, h), 0 if w >= h else 90).extrude(-(y_to - y_from))


# --------------------------------------------------------------------------
# Front shell
# --------------------------------------------------------------------------
def front_shell():
    s = rbox(OUT_X0, OUT_Y0, OUT_X1, OUT_Y1, Z_GLASS, Z_COVER, R_OUT)
    s = s.faces("<Z").edges().chamfer(1.0)

    # Board pocket, open to the back.
    s = s.cut(rbox(IN_X0, IN_Y0, IN_X1, IN_Y1, Z_PCB_FRONT, Z_COVER + 1, PCB_R + 0.4))
    # Glass window.
    g = LCD_GAP
    win = rbox(LCD[0] - g, LCD[1] - g, LCD[2] + g, LCD[3] + g, Z_GLASS - 1, Z_PCB_FRONT + 0.01, 0.6)
    s = s.cut(win)
    s = s.cut(rbox(LCD[0] - g - 0.4, LCD[1] - g - 0.4, LCD[2] + g + 0.4, LCD[3] + g + 0.4,
                   Z_GLASS - 1, Z_GLASS + 0.4, 1.0))  # 0.4 mm lead-in chamfer look

    # Standoff pilots: M3 male thread, 1.0 mm front skin.
    for (x, y) in PANEL_HOLES:
        s = s.cut(cyl(x, y, Z_GLASS + 1.0, Z_PCB_FRONT + 0.01, 2.55))

    # USB-C: outside pocket, then the tight hole through the web.
    for y in USB_Y:
        s = s.cut(stadium_x(IN_X1 + USB_WEB, OUT_X1 + 1, y, USB_Z, *USB_POCKET))
        s = s.cut(stadium_x(IN_X1 - 0.5, OUT_X1 + 1, y, USB_Z, *USB_HOLE))
        # Soft outer chamfer on the pocket edge.
    # The board's own switch window is closed: the toggle below replaces it.

    # microSD: thumb pocket and card slot in the bottom wall.
    s = s.cut(stadium_y(OUT_Y0 - 1, IN_Y0 - 0.7, SD_X, SD_Z, 18.0, 7.0))
    s = s.cut(box(SD_X - 6.1, OUT_Y0 - 1, SD_X + 6.1, IN_Y0 + 0.5, SD_Z - 1.0, SD_Z + 1.0)
              .edges("|Y").fillet(0.45))

    # microSD groove: the card rides down it as the panel goes in. The pad
    # outside backs the thin wall; its lower end is chamfered for printing.
    pad_z0 = SD_Z + 4.0
    pad = box(SD_X - 8.5, OUT_Y0 - SD_PAD_T, SD_X + 8.5, OUT_Y0 + 0.5, pad_z0, Z_COVER - 1.5)
    pad = pad.edges("|Y").fillet(2.0).faces("<Y").edges().chamfer(0.6)
    pad = pad.cut(cq.Workplane("YZ", origin=(SD_X - 9, 0, 0))
                  .polyline([(OUT_Y0 - SD_PAD_T - 0.01, pad_z0 - 0.01), (OUT_Y0 - SD_PAD_T - 0.01, pad_z0 + SD_PAD_T),
                             (OUT_Y0, pad_z0 - 0.01)]).close().extrude(18))
    s = s.union(pad)
    s = s.cut(box(SD_X - SD_GROOVE_W / 2, SD_GROOVE_Y, SD_X + SD_GROOVE_W / 2, IN_Y0 + 0.5,
                  SD_Z - 1.0, Z_COVER + 1).edges("|Z").fillet(0.8))

    # Antenna notches in the top wall, open to the back.
    s = s.cut(box(L_NOTCH[0], IN_Y1 - 0.5, L_NOTCH[1], OUT_Y1 + 1, L_NOTCH_Z, Z_COVER + 1))
    # pocket for the lower half of the GPS SMA flange
    s = s.cut(box(GPS_SMA_X - 4.9, IN_Y1 - 0.5, GPS_SMA_X + 4.9, OUT_Y1 + 1,
                  GPS_Z_BOT - 1.72 - 0.35, L_NOTCH_Z + 0.1))
    s = s.cut(box(R_NOTCH[0], IN_Y1 - 0.5, R_NOTCH[1], OUT_Y1 + 1, R_NOTCH_Z, Z_COVER + 1))

    # Vent grilles, bottom and top walls, so the board breathes bottom to top.
    for i in range(VENT_N):
        x = 66.0 + (i - (VENT_N - 1) / 2) * VENT_PITCH
        for (y0, y1) in ((OUT_Y0 - 1, IN_Y0 + 0.5), (IN_Y1 - 0.5, OUT_Y1 + 1)):
            v = box(x - 0.9, y0, x + 0.9, y1, VENT_Z[0], VENT_Z[1]).edges("|Y").fillet(0.85)
            s = s.cut(v)

    # Accent groove round the sides, between the ports and the vents.
    groove = (rbox(OUT_X0 - 1, OUT_Y0 - 1, OUT_X1 + 1, OUT_Y1 + 1, 6.0, 7.0, 0)
              .cut(rbox(OUT_X0 + 0.5, OUT_Y0 + 0.5, OUT_X1 - 0.5, OUT_Y1 - 0.5, 5.9, 7.1, R_OUT - 0.5)))
    s = s.cut(groove)

    # Power toggle: a guard boss on the USB-side wall. Its profile is a
    # teardrop pointing toward the glass, so it prints without support.
    s = s.union(toggle_boss())
    # Pocket: round, with a flat-topped teardrop roof so its ceiling prints without support
    # (shell prints face down, so +z is up). The roof stops 2 mm under the boss top.
    pk_len = OUT_X1 + TOG_BOSS_OUT + 1 - IN_X1 - TOG_WEB
    pr = TOG_POCKET_D / 2
    c45 = pr * math.cos(math.radians(45))
    roof = min(TOG_Z + pr * math.sqrt(2), TOG_Z + TOG_BOSS_R - 2.0)
    half = TOG_Z + pr * math.sqrt(2) - roof
    s = s.cut(cq.Workplane("YZ", origin=(IN_X1 + TOG_WEB, 0, 0)).center(TOG_Y, TOG_Z)
              .circle(pr).extrude(pk_len))
    s = s.cut(cq.Workplane("YZ", origin=(IN_X1 + TOG_WEB, 0, 0))
              .polyline([(TOG_Y, TOG_Z), (TOG_Y - c45, TOG_Z + c45), (TOG_Y - half, roof),
                         (TOG_Y + half, roof), (TOG_Y + c45, TOG_Z + c45)]).close().extrude(pk_len))
    s = s.cut(cq.Workplane("YZ", origin=(IN_X1 - 1, 0, 0)).center(TOG_Y, TOG_Z)
              .circle(TOG_HOLE / 2).extrude(4))
    # ON (up) and OFF (down), engraved beside the boss.
    pl = cq.Plane(origin=(OUT_X1 + 0.01, 0, 0), xDir=(0, 0, -1), normal=(1, 0, 0))
    for txt, y in (("ON", TOG_Y + TOG_BOSS_R + 3.6), ("OFF", TOG_Y - TOG_BOSS_R - 3.6)):
        t = (cq.Workplane(pl).center(-TOG_Z, y)
             .text(txt, 3.0, -0.5, kind="bold", font="DejaVu Sans", halign="center", valign="center",
                   combine=False))
        s = s.cut(t)
    return s


def toggle_boss():
    """Teardrop prism round the toggle, from the wall face out by TOG_BOSS_OUT."""
    r = TOG_BOSS_R
    tip = TOG_Z - r * math.sqrt(2)                 # point toward the glass (print bed)
    a = math.radians(45)
    pts = [(TOG_Y - r * math.cos(a), TOG_Z - r * math.sin(a)), (TOG_Y, tip),
           (TOG_Y + r * math.cos(a), TOG_Z - r * math.sin(a))]
    wp = cq.Workplane("YZ", origin=(OUT_X1 - 0.5, 0, 0))
    prof = (wp.moveTo(*pts[0]).lineTo(*pts[1]).lineTo(*pts[2])
            .threePointArc((TOG_Y + r, TOG_Z), (TOG_Y, TOG_Z + r))
            .threePointArc((TOG_Y - r, TOG_Z), pts[0]).close())
    boss = prof.extrude(TOG_BOSS_OUT + 0.5)
    return boss.faces(">X").edges().fillet(1.2)


# --------------------------------------------------------------------------
# Back cover
# --------------------------------------------------------------------------
def back_cover():
    c = rbox(OUT_X0, OUT_Y0, OUT_X1, OUT_Y1, Z_COVER, Z_BACK, R_OUT)
    c = c.faces(">Z").edges().chamfer(1.0)

    # Alignment lip inside the walls, interrupted at the corners and tongues.
    lip = (rbox(IN_X0 + 0.2, IN_Y0 + 0.2, IN_X1 - 0.2, IN_Y1 - 0.2, Z_COVER - 2.5, Z_COVER, PCB_R + 0.2)
           .cut(rbox(IN_X0 + 1.4, IN_Y0 + 1.4, IN_X1 - 1.4, IN_Y1 - 1.4, Z_COVER - 3, Z_COVER + 1, PCB_R)))
    for (x, y) in PANEL_HOLES:
        lip = lip.cut(cyl(x, y, Z_COVER - 3, Z_COVER + 1, 14.0))
    lip = lip.cut(box(L_NOTCH[0] - 2, IN_Y1 - 3, L_NOTCH[1] + 2, OUT_Y1, Z_COVER - 3, Z_COVER + 1))
    lip = lip.cut(box(R_NOTCH[0] - 2, IN_Y1 - 3, R_NOTCH[1] + 2, OUT_Y1, Z_COVER - 3, Z_COVER + 1))
    # clear the USB plugs' path and the microSD card behind the wall
    c = c.union(lip)

    # Left tongue: clamps the GPS board edge, windows the SMA flange.
    t = box(L_NOTCH[0] + TONGUE_CLR, IN_Y1, L_NOTCH[1] - TONGUE_CLR, OUT_Y1, GPS_Z_TOP, Z_COVER + 0.01)
    for (x, y) in GPS_EDGE_HOLES:
        t = t.union(cyl(x, y, GPS_Z_TOP, Z_COVER + 0.01, 5.0).intersect(
            box(x - 3, IN_Y1 - 3, x + 3, OUT_Y1, GPS_Z_TOP, Z_COVER + 0.01)))
        t = t.cut(cyl(x, y, GPS_Z_TOP - 0.1, GPS_Z_TOP + 5.0, 2.1))
    t = t.cut(box(GPS_SMA_X - 4.9, IN_Y1 - 3, GPS_SMA_X + 4.9, OUT_Y1 + 1, GPS_Z_TOP - 0.1,
                  GPS_Z_BOT + 6.21 + 0.4))
    # Q1 on the GPS board reaches 1 mm into the wall strip.
    q1x = gps_case(0, 6.37)[0], gps_case(0, 8.87)[0]
    t = t.cut(box(min(q1x) - 0.4, IN_Y1 - 3, max(q1x) + 0.4, gps_case(49.6, 0)[1],
                  GPS_Z_TOP - 0.1, GPS_Z_TOP + 1.6))
    c = c.union(t)

    # Right tongue: carries the ADS-B SMA bulkhead.
    t = box(R_NOTCH[0] + TONGUE_CLR, IN_Y1, R_NOTCH[1] - TONGUE_CLR, OUT_Y1, R_NOTCH_Z + TONGUE_CLR,
            Z_COVER + 0.01)
    t = t.union(box(R_NOTCH[0] + TONGUE_CLR, IN_Y1 - 2.0, R_NOTCH[0] + 2.2, IN_Y1 + 0.01,
                    R_NOTCH_Z + 2, Z_COVER + 0.01))
    t = t.union(box(R_NOTCH[1] - 2.2, IN_Y1 - 2.0, R_NOTCH[1] - TONGUE_CLR, IN_Y1 + 0.01,
                    R_NOTCH_Z + 2, Z_COVER + 0.01))
    t = t.cut(cq.Workplane("XZ", origin=(0, OUT_Y1 + 1, 0)).center(ADSB_SMA_X, SMA_Z)
              .circle(BULKHEAD_D / 2).extrude(10))
    c = c.union(t)

    # Corner bosses down to the 25 mm standoffs, then M3 x 8 button heads, counterbored.
    inner = rbox(IN_X0 + 0.3, IN_Y0 + 0.3, IN_X1 - 0.3, IN_Y1 - 0.3, Z_COVER - COVER_BOSS - 1, Z_COVER + 1, PCB_R)
    for (x, y) in PANEL_HOLES:
        c = c.union(cyl(x, y, Z_COVER - COVER_BOSS, Z_COVER + 0.01, 8.5).intersect(inner))
    for (x, y) in PANEL_HOLES:
        c = c.cut(cyl(x, y, Z_COVER - COVER_BOSS - 1, Z_BACK + 1, 3.4))
        c = c.cut(cyl(x, y, Z_BACK - 1.0, Z_BACK + 1, 6.6))

    # Two posts hold the cell down through 3 mm foam pads.
    for (x, y) in HOLD_PADS:
        c = c.union(cyl(x, y, HOLD_Z, Z_COVER + 0.01, 10.0).faces("<Z").edges().chamfer(0.6))

    # Module standoffs.
    def standoffs(c, pts, h, d, pilot, depth):
        for (x, y) in pts:
            c = c.union(cyl(x, y, Z_COVER - h, Z_COVER + 0.01, d))
            c = c.cut(cyl(x, y, Z_COVER - h - 0.1, Z_COVER - h + depth, pilot))
        return c
    c = standoffs(c, GPS_HOLES, GPS_STANDOFF, 5.6, 2.1, 5.0)
    c = standoffs(c, ADSB_HOLES, ADSB_STANDOFF, 5.6, 2.1, 4.8)
    c = standoffs(c, BNO_HOLES, SENSOR_STANDOFF, 4.4, 1.7, 3.8)
    c = standoffs(c, BMP_HOLES, SENSOR_STANDOFF, 4.4, 1.7, 3.8)

    # AMPS bosses with M4 nut traps on the inside.
    for (x, y) in AMPS:
        c = c.union(cyl(x, y, Z_COVER - 4.0, Z_COVER + 0.01, 10.0))
        c = c.cut(cyl(x, y, Z_COVER - 5, Z_BACK + 1, 4.4))
        nut = (cq.Workplane("XY").workplane(offset=Z_COVER - 4.1).center(x, y)
               .polygon(6, 7.3 / math.cos(math.pi / 6)).extrude(3.4))
        c = c.cut(nut)

    # Barometer vents: chevron slots over the BMP580 port.
    for i in range(-2, 3):
        v = (cq.Workplane("XY").workplane(offset=Z_COVER - 1).center(BMP_PORT[0] + i * 3.6, BMP_PORT[1])
             .slot2D(14.0, 1.6, 90).extrude(COVER_T + 2))
        c = c.cut(v)

    # Wordmark.
    txt = (cq.Workplane("XY").workplane(offset=Z_BACK - 0.6)
           .center(66.0, 8.5).text("TRUE HORIZON", 6.0, 1.0, kind="bold",
                                   font="DejaVu Sans", halign="center", valign="center"))
    c = c.cut(txt)
    sub = (cq.Workplane("XY").workplane(offset=Z_BACK - 0.6).center(66.0, 72.5)
           .text("CABIN UNIT  V2", 3.2, 1.0, font="DejaVu Sans", halign="center", valign="center"))
    c = c.cut(sub)
    return c


# --------------------------------------------------------------------------
# Battery tray
# --------------------------------------------------------------------------
def battery_tray():
    z0, z1 = TRAY_Z0, TRAY_Z1
    # Plate under the cell, stopping short of the J7 leads (below) and the
    # Grove plugs (above). Ribs stand round the cell where there is room.
    t = box(BAY_X0 - RIB_T, BAY_Y0 - 0.15, BAY_X1 + RIB_T, BAY_Y1 + 0.15, z0, z1)
    rib = lambda x0, y0, x1, y1: box(x0, y0, x1, y1, z1 - 0.01, z1 + RIB_H)
    t = t.union(rib(BAY_X0 - RIB_T, BAY_Y0 - 0.15, BAY_X0, BAY_Y1 + 0.15))      # left end
    t = t.union(rib(BAY_X1, BAY_Y0 - 0.15, BAY_X1 + RIB_T, BAY_Y1 + 0.15))      # right end
    ylo, yhi = BAY_Y0 - RIB_T, BAY_Y1 + RIB_T
    for (xa, xb) in ((BAY_X0 - RIB_T, 43.0), (68.5, J3_CUT[0])):              # bottom side, not over J7
        t = t.union(box(xa, ylo, xb, BAY_Y0, z0, z1)).union(rib(xa, ylo, xb, BAY_Y0))
    for (xa, xb) in ((BAY_X0 - RIB_T, 13.0), (29.0, 33.0), (49.0, BAY_X1 + RIB_T)):  # top side, not over Grove
        t = t.union(box(xa, BAY_Y1, xb, yhi, z0, z1)).union(rib(xa, BAY_Y1, xb, yhi))

    # Arms to the four standoffs. The two on the right run along the board
    # edges, 3 mm thick, clear of the header beside the USB sockets.
    t = t.union(box(0.0, 3.0, 6.0, BAY_Y0 + 1, z0, z1))
    t = t.union(box(0.0, BAY_Y1 - 1, 6.0, 77.3, z0, z1))
    t = t.union(box(80.0, 0.3, 131.5, 5.9, z0, z1 + 1.0))
    t = t.union(box(80.0, 0.3, 85.0, BAY_Y0 + 1, z0, z1))
    t = t.union(box(100.0, 72.0, 131.5, 80.0, z0, z1 + 1.0))
    t = t.union(box(100.0, BAY_Y1 - 1, BAY_X1 + RIB_T, 73.0, z0, z1))
    for (x, y) in PANEL_HOLES:
        t = t.cut(cyl(x, y, z1, z1 + 2, 7.0))           # the upper standoff sits here
        t = t.union(cyl(x, y, z0, z1, 8.5))
    # Opening over the BAT socket: the plug and the cell's lead pass here.
    t = t.cut(box(J3_CUT[0], J3_CUT[2], J3_CUT[1], J3_CUT[3], z0 - 1, z1 + RIB_H + 1))
    for (x, y) in PANEL_HOLES:
        t = t.cut(cyl(x, y, z0 - 1, z1 + 2, 3.3))
    t = t.intersect(rbox(IN_X0 + 0.3, IN_Y0 + 0.3, IN_X1 - 0.3, IN_Y1 - 0.3, z0 - 1, z1 + RIB_H + 1, PCB_R))
    return t


def build(out):
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    shell = front_shell()
    cover = back_cover()
    tray = battery_tray()
    cq.exporters.export(shell, str(out / "Front-shell.step"))
    cq.exporters.export(cover, str(out / "Back-cover.step"))
    cq.exporters.export(tray, str(out / "Battery-tray.step"))
    cq.exporters.export(tray.translate((0, 0, -TRAY_Z0)), str(out / "Battery-tray.stl"),
                        tolerance=0.02, angularTolerance=0.1)
    # STLs in print orientation: shell face down, cover outside face down.
    cq.exporters.export(shell.translate((0, 0, -Z_GLASS)), str(out / "Front-shell.stl"),
                        tolerance=0.02, angularTolerance=0.1)
    cq.exporters.export(cover.rotate((0, 0, 0), (1, 0, 0), 180).translate((0, 0, Z_BACK)), str(out / "Back-cover.stl"),
                        tolerance=0.02, angularTolerance=0.1)
    return shell, cover, tray


if __name__ == "__main__":
    build(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).parent)
