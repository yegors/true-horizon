"""MK3 sensor pod: the final flight pod, revision B fit study, modelled in CadQuery.

python mk3.py [out_dir]      writes the printed parts here as STL and STEP, and every part
                             (printed, bought and aircraft) to out_dir/parts/*.stl with
                             out_dir/parts/parts.json for render.py

Frame: X forward, Y to the aircraft's left, Z up, in millimetres. The origin is on the axis of
the main landing gear leg bolt, on the top face of the mount plate. A 2 mm foam gasket sits
between that face and the belly skin, so the skin's outer surface is at Z = +2.

The nose drops to the probe's axis, so the tube lies inside it in a bore and only its tip,
6 mm, stands out of a round opening at the stagnation point. A drain under the bore lets water
out. The static ports are flush holes in both flanks, joined inside, so sideslip cancels. The
three bays, the clamp around the leg bolt, the laser window and the tail turbine carry over.
"""
import json
import math
import sys
from pathlib import Path

import cadquery as cq

HERE = Path(__file__).resolve().parent
OUT = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE / "build"
PARTS = OUT / "parts"
sys.path.insert(0, str(HERE.parents[1] / "pod-board"))

# ------------------------------------------------------------------ aircraft (DA40 NG, see README)
HOLE_D = 50.0          # access hole in the belly skin: ESTIMATE, measure
SKIN_T = 4.0           # skin at the hole's edge: ESTIMATE
STUD_BELOW_SKIN = 20.0  # bolt end and cotter pin below the skin: ESTIMATE
NUT_TOP_ABOVE_SKIN = 4.0  # nut's washer face inside the hole: ESTIMATE
NUT_AF, NUT_H, BOLT_D = 24.0, 19.0, 16.0
G = 2.0                # gasket
SKIN = G               # skin outer surface
TP = 4.0               # mount plate

# ------------------------------------------------------------------ hull
T = 2.0                # wall
ZTOP = -TP             # the shell's top face, against the plate
ZBOT = -35.0           # the keel
B = 31.0               # half width
XN0 = 38.0             # the nose starts here
XTIP = 146.0           # the nose's rounded tip (centre of its end sphere)
RT = 5.0               # radius of the tip, round the probe
ZC = -22.0             # the probe's axis: 24 mm below the skin, as low as the keel allows
XT0 = -25.0            # the tail taper starts here
XB = -160.0            # flat base, where the turbine exhausts
HB = 16.0              # half width at the base
XPN = 92.0             # the plate ends here; forward of it the nose drops away from the skin
XW = 28.5              # wet bay: -XW to +XW
BULK = 5.0
Z_WET = -21.0          # wet bay floor, 3 mm under the bolt end
XCAV = -104.0          # the tail bay ends here; aft of it the tail is solid round the duct
XNC = 128.0            # the nose bay ends here; forward of it the nose is solid round the probe

# ------------------------------------------------------------------ payload
PCB_L, PCB_W, PCB_T = 60.0, 38.0, 1.6
PX0, PY0 = 35.0, -19.0     # board corner (board x forward)
PCB_TOP = -21.0
PCB_HOLES = [(2.5, 2.5), (57.5, 2.5), (2.5, 35.5), (57.5, 35.5)]
CELL_D, CELL_L = 18.6, 65.0
CELL_X1, CELL_Y = -36.0, 11.0
LASER = dict(x=-50.0, y=-8.0, body=(24.6, 13.3, 25.7), window=(21.6, 10.7), pane=(26.6, 15.6, 1.0))
PITOT_D, PITOT_BORE = 4.0, 4.2
PITOT_OUT = 6.0            # how far the tube's tip stands out of the nose
PITOT_X0 = 104.0           # rear end of the tube, inside the nose bay
STATIC_X, STATIC_Z = 64.0, -26.0   # flush static ports, both flanks
ZD, DUCT_D = -19.5, 23.0   # turbine duct
DUCT_X0 = -138.0
CART_L = 18.0

COLLAR_OD, COLLAR_ID, COLLAR_T = 55.0, 38.0, 5.0
SCREWS = [(24.0, 23.5), (24.0, -23.5), (-24.0, 23.5), (-24.0, -23.5),
          (86.0, 23.5), (86.0, -23.5), (-118.0, 10.0), (-118.0, -10.0)]


# ------------------------------------------------------------------ shape
def section(x):
    """(half width, top z, widest z, keel z, top squareness, bottom squareness) at station x."""
    if x >= XN0:
        u = min(1.0, (x - XN0) / (XTIP - XN0))
        e = math.sqrt(max(0.0, 1 - u * u))
        w = RT + (B - RT) * e
        g = math.sqrt(max(0.0, 1 - u ** 3))
        zt = (ZC + RT) + (ZTOP - (ZC + RT)) * g
        zm = ZC + (ZTOP - 2.0 - ZC) * g
        zb = (ZC - RT) + (ZBOT - (ZC - RT)) * e
        nt = 2.0 + 8.0 * (1 - u) ** 3
        return w, zt, zm, zb, nt, 3.0 - 1.0 * u
    if x >= XT0:
        return B, ZTOP, ZTOP - 2.0, ZBOT, 10.0, 3.0
    v = (XT0 - x) / (XT0 - XB)
    w = B - (B - HB) * v ** 1.5
    return w, ZTOP, ZTOP - 2.0, ZBOT, 10.0, 3.0 + 1.5 * v


def ring(x, inset=0.0, open_top=False, n=56):
    w, zt, zm, zb, nt, nb = section(x)
    w -= inset
    zb += inset
    zt = zt + 1.5 if open_top else zt - inset
    zm = min(zm, zt - 0.6)
    pts = []
    for i in range(n):
        a = 2 * math.pi * i / n - math.pi / 2       # start at the keel, go round
        c, s = math.cos(a), math.sin(a)
        y = w * math.copysign(abs(c) ** (2 / (nb if s < 0 else nt)), c)
        if s < 0:
            z = zm - (zm - zb) * abs(s) ** (2 / nb)
        else:
            z = zm + (zt - zm) * abs(s) ** (2 / nt)
        pts.append(cq.Vector(x, y, z))
    return cq.Wire.makePolygon(pts, close=True)


def stations(a, b, n, cos=False):
    out = []
    for i in range(n + 1):
        f = i / n
        if cos:
            f = 1 - math.cos(f * math.pi / 2)
        out.append(a + (b - a) * f)
    return out


def loft(xs, **kw):
    return cq.Solid.makeLoft([ring(x, **kw) for x in xs], ruled=False)


def hull():
    xs = stations(XB, XT0, 8) + stations(XT0, XN0, 3)[1:] + stations(XN0, XTIP, 18, cos=True)[1:]
    xs[-1] = XTIP - 0.01
    body = cq.Workplane().add(loft(xs))
    tip = cq.Workplane().sphere(RT).translate((XTIP - 0.01, 0, ZC))
    return body.union(tip)


def bays():
    """The hollow: nose bay and tail bay, open at the top where the plate closes them, with a
    tunnel under the wet bay's floor between them."""
    xs = stations(XCAV, XT0, 5) + stations(XT0, XN0, 3)[1:] + [x for x in stations(XN0, XNC, 10) if x > XN0]
    inner = []
    for x in xs:
        _, zt, *_ = section(x)
        inner.append(ring(x, inset=T, open_top=zt >= ZTOP - 0.05))
    return cq.Workplane().add(cq.Solid.makeLoft(inner, ruled=False))


def box(x0, x1, y0, y1, z0, z1):
    return cq.Workplane().box(x1 - x0, y1 - y0, z1 - z0).translate(((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2))


def cyl_x(x0, x1, r, y=0.0, z=0.0):
    return cq.Workplane("YZ").circle(r).extrude(x1 - x0).translate((x0, y, z))


def cyl_z(z0, z1, r, x=0.0, y=0.0):
    return cq.Workplane().circle(r).extrude(z1 - z0).translate((x, y, z0))


def cyl_y(y0, y1, r, x=0.0, z=0.0):
    return cq.Workplane("XZ").circle(r).extrude(-(y1 - y0)).translate((x, y0, z))


def shell():
    outer = hull()
    cav = bays()
    s = outer.cut(cav)
    walls = box(-XW - BULK, -XW, -B, B, Z_WET - 2, ZTOP).union(box(XW, XW + BULK, -B, B, Z_WET - 2, ZTOP))
    floor = box(-XW - BULK, XW + BULK, -B, B, Z_WET - 2, Z_WET)
    s = s.union(walls.union(floor).intersect(outer))
    # the wet bay: everything above its floor between the bulkheads, open to the hole above
    s = s.cut(box(-XW, XW, -B + T, B - T, Z_WET, ZTOP + 1))
    for sx in (8.0, -8.0):     # drains at floor level, both flanks
        s = s.cut(cyl_y(-B - 1, B + 1, 2.25, x=sx, z=Z_WET + 2.25))
    # board posts
    for hx, hy in PCB_HOLES:
        x, y = PX0 + hx, PY0 + hy
        s = s.union(cyl_z(ZBOT + 1, PCB_TOP - PCB_T, 2.6, x, y).intersect(outer)).cut(cyl_z(ZBOT + 3, PCB_TOP, 0.9, x, y))
    # screw bosses: M3 from below into the plate
    for sx, sy in SCREWS:
        boss = cyl_z(ZBOT, ZTOP, 3.6, sx, sy).intersect(outer)
        s = s.union(boss).cut(cyl_z(ZBOT - 1, ZTOP + 1, 1.7, sx, sy)).cut(cyl_z(ZBOT - 1, ZBOT + 14, 2.9, sx, sy))
    # the probe: a bore along the nose's axis, a drain under it, and a boss for its grub screw
    s = s.union(cyl_x(XNC - 6, XNC + 1, 4.5, z=ZC).intersect(outer))
    s = s.cut(cyl_x(XNC - 8, XTIP + RT + 1, PITOT_BORE / 2, z=ZC))
    s = s.cut(cyl_z(ZBOT - 10, ZC, 0.6, x=XTIP - 12, y=0))
    # flush static ports with a boss inside each flank for a barb
    w = section(STATIC_X)[0]
    for y0, y1 in ((w - 6, w - 0.5), (-w + 0.5, -w + 6)):
        s = s.union(cyl_y(y0, y1, 3.0, x=STATIC_X, z=STATIC_Z).intersect(outer))
    s = s.cut(cyl_y(-w - 1, w + 1, 0.8, x=STATIC_X, z=STATIC_Z))
    # laser window: an opening with a rebate for the pane from outside
    lx, ly = LASER["x"], LASER["y"]
    wx, wy = LASER["window"]
    px, py, pt = LASER["pane"]
    s = s.cut(box(lx - wx / 2, lx + wx / 2, ly - wy / 2, ly + wy / 2, ZBOT - 1, ZBOT + T + 1))
    s = s.cut(box(lx - px / 2, lx + px / 2, ly - py / 2, ly + py / 2, ZBOT - 1, ZBOT + pt))
    # cell saddles
    for cx in (CELL_X1 - 8, CELL_X1 - CELL_L + 8):
        sad = box(cx - 3, cx + 3, CELL_Y - 9, CELL_Y + 9, ZBOT + 1, ZBOT + T + 0.8 + 6).cut(
            cyl_x(cx - 4, cx + 4, CELL_D / 2 + 0.2, y=CELL_Y, z=ZBOT + T + 0.8 + CELL_D / 2))
        s = s.union(sad.intersect(outer))
    # turbine duct through the solid tail, fed by a scoop under it
    s = s.cut(cyl_x(DUCT_X0, XB - 1, DUCT_D / 2, z=ZD))
    scoop = (cq.Workplane().box(46, 22, 14).edges("|X").fillet(6.5).edges("|Y").fillet(5)
             .translate((-122, 0, ZBOT - 1.5)))
    scoop = scoop.cut(box(-160, -80, -20, 20, ZBOT + 0.5, 0))
    s = s.union(scoop)
    s = s.cut(cyl_x(-112, -128, 4.6, z=ZBOT - 4.0).union(cyl_x(-128, -150, 4.6, z=ZBOT - 4.0)))
    s = s.cut(cq.Workplane().add(cq.Solid.makeLoft([
        cq.Wire.makeCircle(4.6, cq.Vector(-126, 0, ZBOT - 4.0), cq.Vector(1, 0, 0)),
        cq.Wire.makeCircle(5.5, cq.Vector(-136, 0, ZD - 4), cq.Vector(1, 0, 0.9))])))
    return s.cut(box(XB - 20, XB, -50, 50, -60, 20))


def plate():
    pts = []
    xs = stations(XB, XPN, 60)
    for x in xs:
        pts.append((x, section(x)[0]))
    outline = pts + [(x, -y) for x, y in reversed(pts)]
    p = cq.Workplane().polyline(outline).close().extrude(-TP)
    p = p.cut(cyl_z(-TP - 1, 1, HOLE_D / 2 + 0.5))
    for sx, sy in SCREWS:
        p = p.cut(cyl_z(-TP - 1, -0.8, 2.0, sx, sy))
    # the nose bay's lid edge is chamfered so the step to the dropping nose is faired
    p = p.cut(cq.Workplane("XZ").polyline([(XPN - 10, -TP - 0.01), (XPN + 1, -TP - 0.01), (XPN + 1, 0.01)]).close()
              .extrude(-80).translate((0, 40, 0)))
    return p


def collar():
    c = cyl_z(-TP - COLLAR_T, -TP, COLLAR_OD / 2).cut(cyl_z(-TP - COLLAR_T - 1, 0, COLLAR_ID / 2))
    for a in (90, 210, 330):
        x, y = 23.0 * math.cos(math.radians(a)), 23.0 * math.sin(math.radians(a))
        c = c.cut(cyl_z(-TP - COLLAR_T - 1, 0, 1.4, x, y))
    return c


def jaws():
    out = []
    zskin_in = SKIN + SKIN_T
    for a in (90, 210, 330):
        r0, r1 = COLLAR_ID / 2 + 0.5, HOLE_D / 2 - 0.6
        arc = cq.Workplane().circle(r1).circle(r0).extrude(zskin_in + 3 + TP).translate((0, 0, -TP))
        lip = (cq.Workplane().circle(HOLE_D / 2 + 2.5).circle(r0).extrude(2.5).translate((0, 0, zskin_in + 0.5)))
        j = arc.union(lip)
        sector = cq.Workplane().polyline([(0, 0), (60 * math.cos(math.radians(-38)), 60 * math.sin(math.radians(-38))),
                                          (60 * math.cos(math.radians(38)), 60 * math.sin(math.radians(38)))]).close().extrude(80).translate((0, 0, -40))
        j = j.intersect(sector).rotate((0, 0, 0), (0, 0, 1), a)
        out.append(j)
    return out


def pcb_parts():
    """The revision B board and the bodies of its parts, from pod-board/design.py."""
    import design
    b = design.build()
    pcb = box(PX0, PX0 + PCB_L, PY0, PY0 + PCB_W, PCB_TOP - PCB_T, PCB_TOP)
    for hx, hy in PCB_HOLES:
        pcb = pcb.cut(cyl_z(PCB_TOP - 3, PCB_TOP + 1, 1.1, PX0 + hx, PY0 + hy))
    groups = {"ics": None, "chips": None, "module": None, "connectors": None, "sensor": None}
    for p in b.parts:
        if p.side != "top" or p.fp.height < 0.3:
            continue
        bw, bh = p.fp.body
        ox, oy = p.fp.body_off
        a = math.radians(p.rot)
        cx = p.x + ox * math.cos(a) - oy * math.sin(a)
        cy = p.y + ox * math.sin(a) + oy * math.cos(a)
        # board y runs down the drawing; the board lies with its x forward and its y to the right
        wx, wy = PX0 + cx, PY0 + (PCB_W - cy)
        body = (cq.Workplane().box(bw, bh, p.fp.height).rotate((0, 0, 0), (0, 0, 1), -p.rot)
                .translate((wx, wy, PCB_TOP + p.fp.height / 2)))
        name = p.fp.name
        key = ("module" if "ESP32" in name else "sensor" if "MS4525" in name else
               "connectors" if any(k in name for k in ("JST", "USB", "MSK", "TS-")) else
               "ics" if any(k in name for k in ("VSON", "LGA", "SOT", "SOD")) else "chips")
        if key == "sensor":
            for dy in (-2.6, 2.6):   # the MS4525DO's two barbs, pointing up
                body = body.union(cyl_z(PCB_TOP + p.fp.height, PCB_TOP + p.fp.height + 5.5, 1.0, wx, wy + dy))
        groups[key] = body if groups[key] is None else groups[key].union(body)
    return pcb, {k: v for k, v in groups.items() if v is not None}


def aircraft():
    skin = box(-230, 200, -110, 110, SKIN, SKIN + SKIN_T).cut(cyl_z(0, 20, HOLE_D / 2))
    nut_z0 = SKIN + NUT_TOP_ABOVE_SKIN - NUT_H
    nut = cq.Workplane().polygon(6, NUT_AF / math.cos(math.pi / 6)).extrude(NUT_H).translate((0, 0, nut_z0))
    for a in (0, 60, 120):
        nut = nut.cut(box(-2, 2, -20, 20, nut_z0 - 1, nut_z0 + 5).rotate((0, 0, 0), (0, 0, 1), a))
    bolt = cyl_z(SKIN - STUD_BELOW_SKIN, SKIN + 40, BOLT_D / 2)
    pin = cyl_x(-14, 14, 1.8, z=nut_z0 + 2.5)
    return skin, nut.union(bolt), pin


def payload():
    cz = ZBOT + T + 0.8 + CELL_D / 2
    cell = cyl_x(CELL_X1 - CELL_L, CELL_X1, CELL_D / 2, y=CELL_Y, z=cz)
    lx, ly = LASER["x"], LASER["y"]
    bx, by, bz = LASER["body"]
    laser = box(lx - bx / 2, lx + bx / 2, ly - by / 2, ly + by / 2, ZBOT + T + 1.5, ZBOT + T + 1.5 + bz)
    lens = cyl_z(ZBOT + 1.2, ZBOT + T + 1.5, 4.0, lx - 5, ly).union(cyl_z(ZBOT + 1.2, ZBOT + T + 1.5, 4.0, lx + 5, ly))
    px, py, pt = LASER["pane"]
    pane = box(lx - px / 2 + 0.2, lx + px / 2 - 0.2, ly - py / 2 + 0.2, ly + py / 2 - 0.2, ZBOT, ZBOT + pt)
    tube = cyl_x(PITOT_X0, XTIP + RT + PITOT_OUT, PITOT_D / 2, z=ZC).cut(cyl_x(PITOT_X0 - 1, XTIP + 20, 1.0, z=ZC))
    barb = cyl_x(PITOT_X0 - 6, PITOT_X0, 1.3, z=ZC)
    w = section(STATIC_X)[0]
    statics = cyl_y(w - 10.5, w - 6.5, 1.2, x=STATIC_X, z=STATIC_Z).union(cyl_y(-w + 6.5, -w + 10.5, 1.2, x=STATIC_X, z=STATIC_Z))
    cart = cyl_x(XB, XB + CART_L, DUCT_D / 2 - 0.1, z=ZD).cut(cyl_x(XB - 1, XB + CART_L + 1, DUCT_D / 2 - 1.6, z=ZD))
    for a in (0, 120, 240):
        cart = cart.union(box(XB + 2, XB + 5, -0.8, 0.8, 0, DUCT_D / 2 - 1).rotate((0, 0, 0), (1, 0, 0), a).translate((0, 0, ZD)))
    motor = cyl_x(XB + 5.5, XB + 13, 7.0, z=ZD)
    rotor = cyl_x(XB + 13, XB + 21, 5.0, z=ZD)
    for i in range(8):
        blade = (box(XB + 14, XB + 20, -0.5, 0.5, 4.5, DUCT_D / 2 - 2.0).rotate((XB + 17, 0, 0), (XB + 17, 0, 1), 40)
                 .rotate((0, 0, 0), (1, 0, 0), i * 45).translate((0, 0, ZD)))
        rotor = rotor.union(blade)
    return dict(cell=cell, laser=laser, laser_lens=lens, window=pane, pitot=tube, pitot_barb=barb,
                static_barbs=statics, cartridge=cart, motor=motor, rotor=rotor)


def export(name, wp, mat, meta, tol=0.05):
    cq.exporters.export(wp, str(PARTS / f"{name}.stl"), tolerance=tol, angularTolerance=0.15)
    meta[name] = mat


def main():
    PARTS.mkdir(parents=True, exist_ok=True)
    meta = {}
    sh = shell()
    pl = plate()
    co = collar()
    js = jaws()
    printed = {"Pod-shell": sh, "Mount-plate": pl, "Clamp-collar": co, "Clamp-jaw": js[0]}
    for name, wp in printed.items():
        cq.exporters.export(wp, str(HERE / f"{name}.stl"), tolerance=0.03, angularTolerance=0.1)
        cq.exporters.export(wp, str(HERE / f"{name}.step"))
    export("shell", sh, "shell", meta, 0.03)
    export("plate", pl, "plate", meta)
    export("collar", co, "plate", meta)
    for i, j in enumerate(js):
        export(f"jaw{i}", j, "plate", meta)
    pcb, groups = pcb_parts()
    export("pcb", pcb, "pcb", meta)
    for k, v in groups.items():
        export(f"board_{k}", v, {"module": "metal", "sensor": "white", "connectors": "white",
                                 "ics": "black", "chips": "brown"}[k], meta)
    mats = dict(cell="cell", laser="black", laser_lens="glassy", window="glass", pitot="steel", pitot_barb="brass",
                static_barbs="brass", cartridge="plate", motor="metal", rotor="rotor")
    for k, v in payload().items():
        export(k, v, mats[k], meta)
    skin, bolt, pin = aircraft()
    export("skin", skin, "skin", meta, 0.2)
    export("bolt", bolt, "steel", meta)
    export("pin", pin, "steel", meta)
    (PARTS / "parts.json").write_text(json.dumps(meta, indent=1))
    bb = sh.val().BoundingBox()
    print(f"shell {bb.xlen:.1f} x {bb.ylen:.1f} x {bb.zlen:.1f} mm, from x {bb.xmin:.1f} to {bb.xmax:.1f}, "
          f"z {bb.zmin:.1f} to {bb.zmax:.1f}; volume {sh.val().Volume() / 1000:.1f} cm3, valid {sh.val().isValid()}")
    for name, wp in printed.items():
        print(f"{name}: {wp.val().Volume() / 1000:.1f} cm3")
    tip = XTIP + RT + PITOT_OUT
    print(f"probe tip at x {tip:.1f}; it stands {PITOT_OUT:.1f} mm out of the nose")


if __name__ == "__main__":
    main()
