"""MK2-C sensor pod: the camera-exception pod, modelled in CadQuery.

python mk2c.py [out_dir]     writes the printed parts here as STL and STEP, and every part
                             (printed, bought and aircraft) to out_dir/parts/*.stl with
                             out_dir/parts/parts.json for render.py. Prints the mass estimate.

Frame: X forward, Y to the pod's left, Z up, in millimetres. The origin is on the 1/4"-20 mount
socket, on the top face of the lid. The pod hangs below whatever the mount clamps to.

MK2-C carries MK1's modules (the ESP32 board, BMP585, Matek airspeed sensor and LR1200E2), so the
pod firmware runs on it unchanged, plus a RunCam Thumb 2 looking forward through a flat window in
the nose, an 18650 cell with a 5 V charge-and-boost module, a sealed USB-C port and a switch. It has
no turbine and touches the aircraft only through a camera mount. See README.md.
"""
import json
import math
import sys
from pathlib import Path

import cadquery as cq

HERE = Path(__file__).resolve().parent
OUT = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE / "build"
PARTS = OUT / "parts"

# ------------------------------------------------------------------ hull
TP = 4.0               # lid
T = 2.0                # shell wall
ZTOP = -TP             # the shell's top face, under the lid
ZROOF = 0.0            # the lid's top face: the hull is lofted whole and split at ZTOP
ZBOT = -48.0           # the keel
B = 27.0               # half width
XTIP = 112.0           # the nose's flat face, where the camera window is
RT = 19.0              # radius of the nose's face
ZC = -19.0             # the camera's axis: the nose's face just meets the roof
XN0 = 50.0             # the nose starts curving here
XT0 = -10.0            # the tail taper starts here
XTAIL = -108.0         # the tail's flat end
HB, ZBT = 9.0, -26.0   # half width and keel height at the tail's end

# ------------------------------------------------------------------ payload (sizes from the makers' pages; see README)
CAM = dict(x1=XTIP - 4.0, l=55.0, w=26.0, h=27.5)                 # RunCam Thumb 2, lens forward
LASER = dict(x=11.5, y=0.0, body=(24.6, 13.3, 25.7), window=(21.6, 10.7))  # lens down, long side fore and aft; manual: 25.7 x 13.3 x 24.6
PANE = dict(t=2.5, margin=3.0)                                    # the manual asks for 2-4 mm glass
ESP = dict(x0=-8.0, l=51.0, w=28.0, h=5.0)                        # ELEGOO ESP32, no headers, leads soldered
MATEK = dict(x0=28.0, l=22.0, w=16.0, h=9.0, z0=-45.0)
BMP = dict(x0=30.0, l=17.8, w=25.4, h=4.0, z0=-31.0)            # above the Matek
CELL = dict(x0=-75.0, l=65.0, d=18.6, z=-21.2)
BOOST = dict(x0=-62.0, l=28.0, w=17.0, h=6.0, y=-4.0)
PITOT = dict(d=4.0, x0=70.0, x1=152.0, z=-40.5)                   # the tube: 40 mm ahead of the nose
STATIC = dict(x=40.0, z=-27.0)                                    # flush ports, both flanks
MOUNT = dict(x=0.0, insert_d=8.0, insert_l=10.0, pin_x=28.0, pin_d=5.0, pad_r=19.0)
SWITCH_X, SWITCH_Z = -86.0, -14.0                                 # latching push switch, left flank
VENT_X = -92.0                                                    # breather vent, under the tail
SCREWS = [(-66.0, 13.0), (-66.0, -13.0), (-22.0, 21.0), (-22.0, -21.0), (52.0, 21.5), (52.0, -21.5), (93.0, 19.0), (93.0, -19.0)]


# ------------------------------------------------------------------ shape
def section(x):
    """(half width, top z, widest z, keel z, top squareness, bottom squareness) at station x."""
    if x >= XN0:
        u = min(1.0, (x - XN0) / (XTIP - XN0))
        e = math.sqrt(max(0.0, 1 - u ** 4))
        g = math.sqrt(max(0.0, 1 - u ** 6))
        w = RT + (B - RT) * e
        zt = (ZC + RT) + (ZROOF - (ZC + RT)) * g
        zb = (ZC - RT) + (ZBOT - (ZC - RT)) * e
        zm = ZC + (ZROOF - 6.0 - ZC) * g * 0.6
        return w, zt, zm, zb, 2.0 + 8.0 * (1 - u) ** 2, 2.0 + 1.0 * (1 - u)
    if x >= XT0:
        return B, ZROOF, ZROOF - 6.0, ZBOT, 10.0, 3.0
    v = min(1.0, (XT0 - x) / (XT0 - XTAIL))
    f = v ** 1.6
    return B - (B - HB) * f, ZROOF, ZROOF - 6.0, ZBOT + (ZBT - ZBOT) * f, 10.0, 3.0 - 0.6 * v


def ring(x, inset=0.0, n=64):
    w, zt, zm, zb, nt, nb = section(x)
    w -= inset
    zb += inset
    zt -= inset
    zm = min(max(zm, zb + 1.0), zt - 1.0)
    pts = []
    for i in range(n):
        a = 2 * math.pi * i / n - math.pi / 2
        c, s = math.cos(a), math.sin(a)
        y = w * math.copysign(abs(c) ** (2 / (nb if s < 0 else nt)), c)
        z = zm - (zm - zb) * abs(s) ** (2 / nb) if s < 0 else zm + (zt - zm) * abs(s) ** (2 / nt)
        pts.append(cq.Vector(x, y, z))
    return cq.Wire.makePolygon(pts, close=True)


def flank(x, z):
    """The hull's left flank (largest y) at station x and height z."""
    w, zt, zm, zb, nt, nb = section(x)
    s = (z - zm) / ((zt - zm) if z >= zm else (zm - zb))
    s = min(1.0, abs(s))
    return w * (1 - s ** (2 / (nt if z >= zm else nb))) ** ((nt if z >= zm else nb) / 2)


def stations(a, b, n, ease=False):
    return [a + (b - a) * ((1 - math.cos(i / n * math.pi / 2)) if ease else i / n) for i in range(n + 1)]


def loft(xs, inset=0.0):
    return cq.Workplane().add(cq.Solid.makeLoft([ring(x, inset) for x in xs], ruled=False))


XS = stations(XTAIL, XT0, 10) + stations(XT0, XN0, 3)[1:] + stations(XN0, XTIP, 16, ease=True)[1:]


def box(x0, x1, y0, y1, z0, z1):
    return cq.Workplane().box(x1 - x0, y1 - y0, z1 - z0).translate(((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2))


def cyl_x(x0, x1, r, y=0.0, z=0.0):
    return cq.Workplane("YZ").circle(r).extrude(x1 - x0).translate((x0, y, z))


def cyl_y(y0, y1, r, x=0.0, z=0.0):
    return cq.Workplane("XZ").circle(r).extrude(-(y1 - y0)).translate((x, y0, z))


def cyl_z(z0, z1, r, x=0.0, y=0.0):
    return cq.Workplane().circle(r).extrude(z1 - z0).translate((x, y, z0))


def hull():
    return loft(XS)


def cavity():
    xs = [XTAIL + T] + [x for x in XS if XTAIL + T + 0.5 < x < XTIP - T - 0.5] + [XTIP - T]
    return loft(xs, T)


BELOW = box(XTAIL - 10, XTIP + 60, -B - 10, B + 10, ZBOT - 20, ZTOP)
ABOVE = box(XTAIL - 10, XTIP + 60, -B - 10, B + 10, ZTOP, ZROOF + 20)


def shell():
    outer = hull()
    s = outer.cut(cavity()).intersect(BELOW)
    # lid screw bosses: M3 from below into heat-set inserts in the lid
    for sx, sy in SCREWS:
        boss = cyl_z(ZBOT, ZTOP, 3.6, sx, sy).intersect(outer)
        s = s.union(boss).cut(cyl_z(ZBOT - 1, ZTOP + 1, 1.7, sx, sy)).cut(cyl_z(ZBOT - 1, ZBOT + 16, 3.0, sx, sy))
    # camera window: a rebate in the nose's face for a 2 mm pane, and the opening behind it
    s = s.cut(cyl_x(XTIP - 2.2, XTIP + 1, RT - 4.2, z=ZC)).cut(cyl_x(XTIP - T - 1, XTIP, RT - 6.0, z=ZC))
    # laser window: an opening with a rebate for the pane from outside
    lx, ly = LASER["x"], LASER["y"]
    wx, wy = LASER["window"]
    px, py = wx + 2 * PANE["margin"], wy + 2 * PANE["margin"]
    s = s.cut(box(lx - wx / 2, lx + wx / 2, ly - wy / 2, ly + wy / 2, ZBOT - 1, ZBOT + T + 2))
    s = s.cut(box(lx - px / 2, lx + px / 2, ly - py / 2, ly + py / 2, ZBOT - 1, ZBOT + PANE["t"]))
    bx, by, _ = LASER["body"]   # a pocket in the curved floor so the laser sits on the pane
    s = s.cut(box(lx - bx / 2 - 0.5, lx + bx / 2 + 0.5, ly - by / 2 - 0.5, ly + by / 2 + 0.5, ZBOT + PANE["t"], ZBOT + T + 4))
    # the pitot tube passes through the nose's lower face, in a boss
    s = s.union(cyl_x(XTIP - 14, XTIP - 1, 3.4, z=PITOT["z"]).intersect(outer))
    s = s.cut(cyl_x(PITOT["x0"], PITOT["x1"], PITOT["d"] / 2 + 0.1, z=PITOT["z"]))
    # flush static ports with a boss inside each flank for a barb
    w = section(STATIC["x"])[0]
    for y0, y1 in ((w - 6, w - 0.5), (-w + 0.5, -w + 6)):
        s = s.union(cyl_y(y0, y1, 3.0, x=STATIC["x"], z=STATIC["z"]).intersect(outer))
    s = s.cut(cyl_y(-w - 1, w + 1, 0.8, x=STATIC["x"], z=STATIC["z"]))
    # cell saddles
    for cx in (CELL["x0"] + 10, CELL["x0"] + CELL["l"] - 10):
        zb = section(cx)[3] + T
        sad = box(cx - 3, cx + 3, -10, 10, zb - 0.5, CELL["z"] - 3).cut(cyl_x(cx - 4, cx + 4, CELL["d"] / 2 + 0.2, z=CELL["z"]))
        s = s.union(sad.intersect(outer))
    # sealed USB-C port and breather vent in the tail's end, latching switch in its left flank
    s = s.cut(cyl_x(XTAIL - 1, XTAIL + T + 1, 6.0, z=-13.0))
    s = s.cut(cyl_z(ZBOT - 10, ZBOT + 30, 2.6, x=VENT_X))
    s = s.cut(cyl_y(0, B + 5, 4.1, x=SWITCH_X, z=SWITCH_Z))
    return s


def lid():
    p = hull().intersect(ABOVE)
    for sx, sy in SCREWS:
        p = p.cut(cyl_z(-TP - 1, -0.8, 2.0, sx, sy))
    # the camera mount: a raised round pad with a 1/4"-20 brass insert and an anti-rotation pin hole
    pad = cyl_z(-0.01, 1.5, MOUNT["pad_r"], MOUNT["x"]).union(cyl_z(-0.01, 1.5, 6.0, MOUNT["pin_x"]))
    pad = pad.union(box(MOUNT["x"], MOUNT["pin_x"], -6, 6, -0.01, 1.5))
    p = p.union(pad)
    p = p.cut(cyl_z(-TP - 1, 2, MOUNT["insert_d"] / 2, MOUNT["x"]))
    p = p.cut(cyl_z(-2.5, 2, MOUNT["pin_d"] / 2, MOUNT["pin_x"]))
    # tether eyelet: a slot for a stainless lanyard loop, aft of the mount
    p = p.union(box(-88, -72, -5, 5, -0.01, 7).edges("|Y and >Z").fillet(3.5)).cut(box(-84, -76, -6, 6, 1.5, 4.5))
    return p


def payload():
    out = {}
    c = CAM
    cam = box(c["x1"] - c["l"], c["x1"], -c["w"] / 2, c["w"] / 2, ZC - c["h"] / 2, ZC + c["h"] / 2).edges("|X").fillet(3)
    out["camera"] = (cam, "black")
    out["camera_lens"] = (cyl_x(c["x1"], c["x1"] + 1.5, 6.5, z=ZC + 3), "glassy")
    out["camera_window"] = (cyl_x(XTIP - 2.0, XTIP, RT - 4.3, z=ZC), "glass")
    lx, ly = LASER["x"], LASER["y"]
    bx, by, bz = LASER["body"]
    z0 = ZBOT + PANE["t"] + 0.3
    out["laser"] = (box(lx - bx / 2, lx + bx / 2, ly - by / 2, ly + by / 2, z0 + 0.6, z0 + bz), "black")
    out["laser_lens"] = (cyl_z(z0, z0 + 0.6, 3.6, lx - 5, ly).union(cyl_z(z0, z0 + 0.6, 3.6, lx + 5, ly)), "glassy")
    wx, wy = LASER["window"]
    m = PANE["margin"] - 0.2
    out["laser_window"] = (box(lx - wx / 2 - m, lx + wx / 2 + m, ly - wy / 2 - m, ly + wy / 2 + m, ZBOT, ZBOT + PANE["t"]), "glass")
    e = ESP
    out["esp32"] = (box(e["x0"], e["x0"] + e["l"], -e["w"] / 2, e["w"] / 2, ZTOP - 2 - 1.6, ZTOP - 2), "pcb")
    out["esp32_module"] = (box(e["x0"], e["x0"] + 25.5, -9, 9, ZTOP - 2 - e["h"], ZTOP - 2 - 1.6), "metal")
    mk = MATEK
    out["matek"] = (box(mk["x0"], mk["x0"] + mk["l"], -mk["w"] / 2, mk["w"] / 2, mk["z0"], mk["z0"] + 1.6)
                    .union(box(mk["x0"] + 5, mk["x0"] + 17, -5, 5, mk["z0"] + 1.6, mk["z0"] + mk["h"])), "pcb")
    out["matek_barbs"] = (cyl_x(mk["x0"] + mk["l"] - 5, mk["x0"] + mk["l"] + 6, 1.2, y=-2.6, z=mk["z0"] + 5)
                          .union(cyl_x(mk["x0"] + mk["l"] - 5, mk["x0"] + mk["l"] + 6, 1.2, y=2.6, z=mk["z0"] + 5)), "brass")
    bp = BMP
    out["bmp585"] = (box(bp["x0"], bp["x0"] + bp["l"], -bp["w"] / 2, bp["w"] / 2, bp["z0"], bp["z0"] + 1.6), "pcb")
    out["bmp585_cap"] = (cyl_z(bp["z0"] + 1.6, bp["z0"] + bp["h"] + 2, 4.0, bp["x0"] + 9).cut(cyl_z(bp["z0"] + 1.6, bp["z0"] + bp["h"], 3.0, bp["x0"] + 9))
                         .union(cyl_z(bp["z0"] + bp["h"] + 2, bp["z0"] + bp["h"] + 7, 1.2, bp["x0"] + 9)), "white")
    cl = CELL
    out["cell"] = (cyl_x(cl["x0"], cl["x0"] + cl["l"], cl["d"] / 2, z=cl["z"]), "cell")
    bo = BOOST
    out["boost"] = (box(bo["x0"], bo["x0"] + bo["l"], bo["y"] - bo["w"] / 2, bo["y"] + bo["w"] / 2, ZTOP - 1 - bo["h"], ZTOP - 1), "pcb")
    out["usb_port"] = (cyl_x(XTAIL - 3.5, XTAIL + 10, 5.9, z=-13.0).cut(cyl_x(XTAIL - 4, XTAIL - 1, 4.0, z=-13.0)), "metal")
    zk = section(VENT_X)[3]
    out["vent"] = (cyl_z(zk - 1.5, zk + 6, 2.5, x=VENT_X), "white")
    ws = flank(SWITCH_X, SWITCH_Z)
    out["switch"] = (cyl_y(ws - 9, ws - 0.2, 4.0, x=SWITCH_X, z=SWITCH_Z).union(cyl_y(ws - 0.4, ws + 1.4, 5.5, x=SWITCH_X, z=SWITCH_Z)), "metal")
    p = PITOT
    tube = cyl_x(p["x0"], p["x1"], p["d"] / 2, z=p["z"]).cut(cyl_x(p["x0"] - 1, p["x1"] + 1, 1.0, z=p["z"]))
    out["pitot"] = (tube, "steel")
    w = section(STATIC["x"])[0]
    out["static_barbs"] = (cyl_y(w - 10.5, w - 6.5, 1.2, x=STATIC["x"], z=STATIC["z"]).union(
        cyl_y(-w + 6.5, -w + 10.5, 1.2, x=STATIC["x"], z=STATIC["z"])), "brass")
    out["insert"] = (cyl_z(-TP - 0.5, 1.4, MOUNT["insert_d"] / 2 - 0.05, MOUNT["x"]).cut(cyl_z(-TP - 1, 2, 3.2, MOUNT["x"])), "brass")
    return out


# ------------------------------------------------------------------ aircraft (DA40 NG right wing near the tip: see README)
CHORD = 850.0          # ESTIMATE: the chord at the tie-down station is not published
TIE_T = 0.35           # ESTIMATE: the eyelet's place along the chord
HINGE_T = 0.75         # ESTIMATE: the aileron's hinge line
WING_ZL = 78.0         # the wing's lower surface above the eyelet, in the pod's frame
EYE = dict(r=11.0, wire=3.2, drop=14.0)


def naca(t, m=0.04, p=0.4, th=0.15):
    yt = 5 * th * (0.2969 * math.sqrt(t) - 0.126 * t - 0.3516 * t ** 2 + 0.2843 * t ** 3 - 0.1015 * t ** 4)
    yc = m / p ** 2 * (2 * p * t - t * t) if t < p else m / (1 - p) ** 2 * (1 - 2 * p + 2 * p * t - t * t)
    return yc + yt, yc - yt


def aircraft():
    """A stand-in wing (NACA 4415, not the DA40's own section), split at the hinge, and the mount."""
    x_le = TIE_T * CHORD
    zc = WING_ZL - naca(TIE_T)[1] * CHORD
    ts = [0.5 * (1 - math.cos(math.pi * i / 60)) for i in range(61)]
    up = [(x_le - t * CHORD, zc + naca(t)[0] * CHORD) for t in ts]
    lo = [(x_le - t * CHORD, zc + naca(t)[1] * CHORD) for t in reversed(ts[1:-1])]
    prof = cq.Workplane("XZ").polyline(up + lo).close().extrude(-1.0)
    span = (-260.0, 700.0)
    wing = cq.Workplane("XZ").polyline(up + lo).close().extrude(-(span[1] - span[0])).translate((0, span[0], 0))
    hinge_x = x_le - HINGE_T * CHORD
    main = wing.intersect(box(hinge_x + 2, x_le + 5, span[0] - 1, span[1] + 1, -100, 400))
    ail = wing.intersect(box(x_le - CHORD - 5, hinge_x - 2, span[0] + 25, span[1] + 1, -100, 400))
    zr = WING_ZL - EYE["drop"]
    ring = cq.Solid.makeTorus(EYE["r"], EYE["wire"], pnt=cq.Vector(0, 0, zr), dir=cq.Vector(0, 1, 0))
    eye = cq.Workplane().add(ring).union(cyl_z(zr + EYE["r"], WING_ZL + 12, 4.0)).union(cyl_z(WING_ZL - 1, WING_ZL, 7.0))
    zb = zr - EYE["r"]
    clamp = box(-17, 17, -10, 10, zb - 9, zb + 6).cut(cq.Workplane().add(cq.Solid.makeTorus(EYE["r"], EYE["wire"] + 0.4, pnt=cq.Vector(0, 0, zr), dir=cq.Vector(0, 1, 0))))
    clamp = clamp.union(cyl_x(-6, 6, 2.0, y=-11.5, z=zb - 2).union(box(-4, 4, -16, -10, zb - 6, zb + 2)))  # cam lever
    arm = cyl_z(5.0, zb - 9, 6.0).union(cq.Workplane().sphere(8.0).translate((0, 0, (5.0 + zb - 9) / 2)))
    plate = cyl_z(1.5, 5.0, 16.0)
    a = cq.Vector(-80.0, 0, 4.5)                                     # the lid's tether eyelet
    b = cq.Vector(-EYE["r"] * 0.707, 0, zr + EYE["r"] * 0.707)       # the ring, high on its aft side
    tether = cq.Workplane().add(cq.Solid.makeCylinder(0.8, (b - a).Length, a, (b - a).normalized()))
    return dict(wing=(main, "skin"), aileron=(ail, "aileron"), eyelet=(eye, "steel"),
                mount_clamp=(clamp, "mount"), mount_arm=(arm, "mount"), mount_plate=(plate, "mount"), tether=(tether, "steel"))


# ------------------------------------------------------------------ mass: printed parts from their volume, the rest from the makers' figures
DENSITY = 1.01          # g/cm3: sintered PA12, or PETG/ASA at about 100 % infill is 1.05-1.27
BOUGHT = {              # grams, centre of mass x in mm
    "RunCam Thumb 2 (maker: 27 g)": (27.0, CAM["x1"] - CAM["l"] / 2),
    "LR1200E2 laser (manual: 10 g or less)": (10.0, LASER["x"]),
    "18650 cell (typical Li-ion)": (47.0, CELL["x0"] + CELL["l"] / 2),
    "ESP32 board, no headers (estimate)": (8.0, ESP["x0"] + ESP["l"] / 2),
    "Matek ASPD-4525 (estimate)": (4.0, MATEK["x0"] + 11),
    "BMP585 breakout (estimate)": (2.0, BMP["x0"] + 9),
    "Charge-and-boost module (estimate)": (6.0, BOOST["x0"] + 14),
    "Pitot tube, barbs, hoses (estimate)": (8.0, 95.0),
    "Glass panes (estimate)": (6.0, 60.0),
    "Insert, screws, port, switch, vent, wiring, seal (estimate)": (30.0, -10.0),
}


def export(name, wp, mat, meta, tol=0.05):
    cq.exporters.export(wp, str(PARTS / f"{name}.stl"), tolerance=tol, angularTolerance=0.15)
    meta[name] = mat


def main():
    PARTS.mkdir(parents=True, exist_ok=True)
    meta = {}
    sh, ld = shell(), lid()
    for name, wp in {"Pod-shell": sh, "Pod-lid": ld}.items():
        cq.exporters.export(wp, str(HERE / f"{name}.stl"), tolerance=0.03, angularTolerance=0.1)
        cq.exporters.export(wp, str(HERE / f"{name}.step"))
    export("shell", sh, "shell", meta, 0.03)
    export("lid", ld, "plate", meta, 0.03)
    for k, (wp, mat) in payload().items():
        export(k, wp, mat, meta)
    for k, (wp, mat) in aircraft().items():
        export(k, wp, mat, meta, 0.2 if k in ("wing", "aileron") else 0.05)
    (PARTS / "parts.json").write_text(json.dumps(meta, indent=1))

    bb = sh.union(ld).val().BoundingBox()
    print(f"pod {bb.xlen:.0f} x {bb.ylen:.0f} x {bb.zlen:.0f} mm without the probe; probe tip {PITOT['x1'] - XTIP:.0f} mm ahead of the nose")
    printed = {"shell": sh.val(), "lid": ld.val()}
    total, moment = 0.0, 0.0
    for n, v in printed.items():
        g = v.Volume() / 1000 * DENSITY
        cx = v.Center().x
        print(f"  {n:58s} {g:5.0f} g  ({v.Volume() / 1000:.0f} cm3, valid {v.isValid()})")
        total += g
        moment += g * cx
    for n, (g, cx) in BOUGHT.items():
        print(f"  {n:58s} {g:5.0f} g")
        total += g
        moment += g * cx
    print(f"  {'total':58s} {total:5.0f} g, centre of mass {moment / total:+.0f} mm from the mount socket")


if __name__ == "__main__":
    main()
