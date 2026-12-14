"""Assembly of the v2 cabin case with every part it carries, for fit checks and renders.

Needs the panel maker's STEP model (see README.md):
  CROWPANEL_STEP  Elecrow ESP32-P4-5_0-inch-20251230.stp
  NEOF10N_STEP    SparkFun_NEO-F10N_3D_model.step, or "-"

python assembly.py <crowpanel.stp> <neo-f10n.step | -> <out_dir> [--check] [--cut=Y]
  writes one STL per coloured body plus parts.json, and prints the fit report.
  With "-" for the GPS model, the NEO-F10N breakout is drawn from its
  measured outline (board, holes, module, USB-C, SMA) instead of SparkFun's STEP.
  --cut=Y also writes every part cut at board y = Y, keeping the lower part,
  into <out_dir>/cut for the section render.
"""
import json
import math
import sys
from pathlib import Path

import cadquery as cq

import case_v2 as C

box, cyl = C.box, C.cyl
ZW = C.TRAY_Z1 + C.BAY_H + 1.4          # wiring layer: above the tallest cell the bay takes
J7X = lambda pin: 55.626 - 8.89 + (pin - 1) * 2.54   # J7 top row, pins from the 5 V end
J7Y = 6.6 + 1.27


def hexprism(x, y, z0, z1, af):
    return (cq.Workplane("XY").workplane(offset=z0).center(x, y)
            .polygon(6, af / math.cos(math.pi / 6)).extrude(z1 - z0))


def load_step_solids(path):
    """Leaf solids of a STEP file with their names."""
    from OCP.STEPCAFControl import STEPCAFControl_Reader
    from OCP.TDocStd import TDocStd_Document
    from OCP.TCollection import TCollection_ExtendedString
    from OCP.XCAFDoc import XCAFDoc_DocumentTool
    from OCP.TDF import TDF_LabelSequence, TDF_Label
    from OCP.TDataStd import TDataStd_Name
    from OCP.TopLoc import TopLoc_Location
    doc = TDocStd_Document(TCollection_ExtendedString("d"))
    r = STEPCAFControl_Reader()
    r.SetNameMode(True)
    r.ReadFile(str(path))
    r.Transfer(doc)
    st = XCAFDoc_DocumentTool.ShapeTool_s(doc.Main())
    out = []

    def name(l):
        n = TDataStd_Name()
        return n.Get().ToExtString() if l.FindAttribute(TDataStd_Name.GetID_s(), n) else "?"

    def walk(l, loc):
        nm = name(l)
        if st.IsReference_s(l):
            ref = TDF_Label()
            st.GetReferredShape_s(l, ref)
            loc = loc.Multiplied(st.GetLocation_s(l))
            l = ref
        if st.IsAssembly_s(l):
            ch = TDF_LabelSequence()
            st.GetComponents_s(l, ch)
            for i in range(1, ch.Length() + 1):
                walk(ch.Value(i), loc)
        else:
            sh = cq.Shape.cast(st.GetShape_s(l).Moved(loc))
            if sh.Solids():
                out.append((nm, sh))
    labs = TDF_LabelSequence()
    st.GetFreeShapes(labs)
    for i in range(1, labs.Length() + 1):
        walk(labs.Value(i), TopLoc_Location())
    return out


def wire(pts, d=1.3):
    """A lead as straight runs through the given points, with round joints."""
    segs = [cq.Solid.makeSphere(d / 2, cq.Vector(*pts[0]))]
    for a, b in zip(pts, pts[1:]):
        v = cq.Vector(*b) - cq.Vector(*a)
        if v.Length < 1e-6:
            continue
        segs.append(cq.Solid.makeCylinder(d / 2, v.Length, cq.Vector(*a), v))
        segs.append(cq.Solid.makeSphere(d / 2, cq.Vector(*b)))
    return cq.Workplane().add(cq.Compound.makeCompound(segs))


def dupont(x, y, z_top, length=14.0):
    """Female DuPont housing (2.54 square) standing on a header, top at z_top."""
    return box(x - 1.27, y - 1.27, x + 1.27, y + 1.27, z_top - length, z_top)


def build_parts(crow_step, gps_step):
    P = {}   # name -> (list of cq shapes, colour key)

    def add(name, shape, col):
        P.setdefault(name, ([], col))[0].append(shape)

    add("front_shell", C.front_shell(), "case")
    add("back_cover", C.back_cover(), "case_dark")
    add("battery_tray", C.battery_tray(), "case")

    # ---- CrowPanel ----
    for nm, sh in load_step_solids(crow_step):
        if nm.startswith("AS-AG638"):        # camera, not fitted on DHE04005D
            continue
        if nm == "5_0LCD":
            add("panel_glass", sh, "glass")
        elif nm == "5_0-PCB-V2":
            add("panel_pcb", sh, "pcb_green")
        else:
            add("panel_parts", sh, "metal")
    # J7: 2 x 8 SMD pin header, not in the vendor STEP.
    j7x, j7y = 55.626, 6.6
    add("panel_parts", box(j7x - 10.16, j7y - 2.54, j7x + 10.16, j7y + 2.54, 0, 2.5), "black")
    for i in range(8):
        for r in (-1, 1):
            add("j7_pins", box(j7x - 8.89 + i * 2.54 - 0.32, j7y + r * 1.27 - 0.32,
                               j7x - 8.89 + i * 2.54 + 0.32, j7y + r * 1.27 + 0.32, 0, 8.5), "gold")
    # Leads on J7: GPS on top 1, 3, 5, 8; ADS-B (1090U) on top 2, 4, 6, 7.
    for pin in range(1, 9):
        add("j7_dupont", dupont(J7X(pin), J7Y, 2.5 + 14.0), "black")

    # Grove (HY2.0) plugs in UART1 and I2C1; the cables rise from them.
    for gx in (20.98, 41.03):
        add("grove", box(gx - 4.0, 73.2, gx + 4.0, 76.2, 8.0, 10.5), "white_plug")
        for k, col in enumerate(["red", "black_w", "yellow", "white_w"]):
            add("grove_wire", cyl(gx - 3 + 2 * k, 74.7, 10.5, 15.0, 1.1), col)

    # microSD card in the TF socket, standing SD_OUT past its front.
    sd_y0 = C.SD_FRONT - C.SD_OUT
    card = box(C.SD_X - 5.5, sd_y0, C.SD_X + 5.5, sd_y0 + 15.0, C.SD_Z - 0.5, C.SD_Z + 0.5)
    add("sd_card", card.edges("|Z").fillet(0.6), "black_plug")

    # Panel standoffs: M3 hex, 5.5 AF, 6 mm under the tray and 25 mm above it, and the cover screws.
    for (x, y) in C.PANEL_HOLES:
        add("standoffs", hexprism(x, y, 0, C.TRAY_Z0, 5.5), "brass")
        add("standoffs", hexprism(x, y, C.TRAY_Z1, C.TRAY_Z1 + C.STANDOFF_B, 5.5), "brass")
        add("standoffs", cyl(x, y, C.Z_PCB_FRONT - 4.4, 0, 2.5), "brass")  # M3 male thread, minor dia.
        add("screws", cyl(x, y, C.Z_BACK - 1.0, C.Z_BACK + 0.65, 5.7), "steel")

    # ---- USB-C plugs ----
    for y in C.USB_Y:
        metal = cq.Workplane("YZ", origin=(126.6, 0, 0)).center(y, C.USB_Z).slot2D(8.25, 2.4).extrude(6.65)
        mold = (cq.Workplane("YZ", origin=(126.6 + 6.65, 0, 0)).center(y, C.USB_Z)
                .slot2D(12.0, 6.2).extrude(16).edges(">X").fillet(1.5))
        cable = cq.Workplane("YZ", origin=(126.6 + 6.65 + 15, 0, 0)).center(y, C.USB_Z).circle(1.9).extrude(18)
        add("usb_metal", metal, "steel")
        add("usb_plug", mold, "black_plug")
        add("usb_plug", cable, "black_plug")

    # ---- Battery layer ----
    bx0, by0 = C.BAY_X0 + 1.0, C.BAY_Y0 + 0.3
    zc0, zc1 = C.TRAY_Z1, C.TRAY_Z1 + C.BAT_T
    cell = C.rbox(bx0, by0, bx0 + C.BAT_L, by0 + C.BAT_W, zc0, zc1, 2.0).edges("not |Z").fillet(1.5)
    add("battery", cell, "pouch")
    add("battery_label", box(bx0 + 12, by0 + 9, bx0 + 76, by0 + C.BAT_W - 9, zc1 - 0.01, zc1 + 0.05), "label")
    # protection board folded on the lead end, under kapton
    add("battery_pcm", box(bx0 + C.BAT_L - 5.0, by0 + 3, bx0 + C.BAT_L - 0.4, by0 + C.BAT_W - 3,
                           zc0 + 2.5, zc1 - 2.0).edges("|Y").fillet(1.0), "kapton")
    for (x, y) in C.HOLD_PADS:   # 3 mm foam, squeezed 0.5 mm onto the cell
        add("foam", cyl(x, y, zc1, C.HOLD_Z, 10.0), "foam")
    # JST PH plug in the BAT socket (it opens toward +y), and the cell's lead,
    # twisted, from its lower corner down through the tray's opening.
    jx = (C.J3[0] + C.J3[1]) / 2
    add("bat_plug", box(jx - 3.0, C.J3[3] + 0.05, jx + 3.0, C.J3[3] + 3.2, 0.6, 5.0), "white_plug")  # the part outside the socket
    lx, ly = bx0 + C.BAT_L + 0.8, by0 + 4.5
    for dx, col in ((-1.0, "red"), (1.0, "black_w")):
        add("bat_lead_" + col, wire([(jx + dx, C.J3[3] + 3.2, 2.8), (jx + dx, C.J3[3] + 6.5, 3.4),
                              (jx + 9 + dx, C.J3[3] + 9.0, 4.0), (lx - 1.5, ly + dx, zc0 + 1.5),
                              (lx, ly + dx, zc0 + 5.0), (lx - 0.8, ly + dx, zc0 + 6.0)], 1.4), col)

    # ---- Power toggle: sub-miniature, 4.83 mm bushing, two nuts, lever up = ON ----
    ty, tz = C.TOG_Y, C.TOG_Z

    def x_cyl(x0, x1, d):
        return cq.Workplane("YZ", origin=(x0, 0, 0)).center(ty, tz).circle(d / 2).extrude(x1 - x0)

    def x_hex(x0, x1, af):
        return (cq.Workplane("YZ", origin=(x0, 0, 0)).center(ty, tz)
                .polygon(6, af / math.cos(math.pi / 6)).extrude(x1 - x0))
    web_out = C.IN_X1 + C.TOG_WEB
    face = C.IN_X1 - 1.5                                  # body face, against the inner nut
    add("toggle_nut", x_hex(face, C.IN_X1, 6.0), "steel")
    add("toggle_nut", x_cyl(web_out, web_out + 0.5, 7.8), "steel")      # washer
    add("toggle_nut", x_hex(web_out + 0.5, web_out + 2.0, 6.0), "steel")
    add("toggle_bushing", x_cyl(face, face + 5.0, 4.7), "metal")
    add("toggle_body", box(face - 9.5, ty - 3.5, face, ty + 3.5, tz - 3.2, tz + 3.2), "black_plug")
    lugs = {"off": ty - 2.54, "common": ty, "on": ty + 2.54}
    for nm, lgy in lugs.items():
        add("toggle_lugs", box(face - 13.0, lgy - 0.9, face - 9.5, lgy + 0.9, tz - 0.4, tz + 0.4), "brass")
    piv = cq.Vector(face + 5.0, ty, tz)
    a = math.radians(20)                                 # a sub-miniature toggle throws about 20° each way
    tipv = cq.Vector(math.cos(a), math.sin(a), 0)
    add("toggle_lever", cq.Workplane().add(cq.Solid.makeCone(1.3, 1.0, 9.5, piv, tipv)), "steel")
    add("toggle_lever", cq.Workplane().add(cq.Solid.makeSphere(1.15, piv + tipv * 9.5)), "steel")
    # Two wires to SW1: common to pad 5 (Q5 gate), the OFF-side lug to pad 6 (ground).
    # A toggle closes its common to the lug away from the lever, so lever up (ON) closes it.
    for (lug, pad, col) in (("common", "gate", "yellow"), ("off", "gnd", "black_w")):
        lgx, lgy = face - 13.0, lugs[lug]
        px, py = C.SW1_PADS[pad]
        add("sw_wire_" + col, wire([(lgx, lgy, tz), (lgx - 2.5, lgy, tz), (lgx - 2.5, py, 9.0), (px - 0.6, py, 3.0),
                             (px - 0.6, py, 0.6)], 1.1), col)

    # ---- GPS: SparkFun NEO-F10N ----
    if gps_step and gps_step != "-":
        loc = cq.Location(cq.Vector(C.GPS_X1, C.GPS_Y0, C.GPS_Z_BOT), cq.Vector(0, 0, 1), 90)
        for nm, sh in load_step_solids(gps_step):
            sh = sh.moved(loc)
            bb = sh.BoundingBox()
            if bb.xlen > 30 and bb.ylen > 30:
                add("gps_pcb", sh, "pcb_red")
            else:
                add("gps_parts", sh, "metal")
    else:
        # Measured outline: board 50.8 x 38.1, four holes 2.54 mm in, NEO module
        # 12.2 x 16.0 x 2.4 and USB-C on the component side, which faces the cover.
        zb, zt = C.GPS_Z_BOT, C.GPS_Z_BOT + 1.6
        pcb = box(C.GPS_X1 - C.GPS_W, C.GPS_Y0, C.GPS_X1, C.GPS_Y1, zb, zt).edges("|Z").fillet(1.0)
        for (hx_, hy_) in C.GPS_HOLES + C.GPS_EDGE_HOLES:
            pcb = pcb.cut(cyl(hx_, hy_, zb - 1, zt + 1, 3.3))
        add("gps_pcb", pcb, "pcb_red")
        mx, my = C.gps_case(27.0, 19.05)
        add("gps_parts", box(mx - 6.1, my - 8.0, mx + 6.1, my + 8.0, zt, zt + 2.4), "steel")
        ux, uy = C.gps_case(3.6, 19.05)
        add("gps_parts", box(ux - 4.5, uy - 3.6, ux + 4.5, uy + 3.6, zt, zt + 3.2), "steel")
        for (nx, ny, w, h) in ((14.0, 8.0, 3.0, 3.0), (14.0, 30.0, 6.8, 6.8), (40.0, 8.0, 2.0, 3.0), (38.0, 31.0, 3.0, 2.0)):
            px_, py_ = C.gps_case(nx, ny)
            add("gps_parts", box(px_ - w / 2, py_ - h / 2, px_ + w / 2, py_ + h / 2, zt, zt + 1.2), "black")

    # The edge SMA is open surfaces in the SparkFun STEP: built as solids from
    # its measured outline (native coordinates).
    def gps_box(nx0, nx1, ny0, ny1, z0, z1):
        (xa, ya), (xb, yb) = C.gps_case(nx0, ny0), C.gps_case(nx1, ny1)
        return box(min(xa, xb), min(ya, yb), max(xa, xb), max(ya, yb), C.GPS_Z_BOT + z0, C.GPS_Z_BOT + z1)
    add("gps_sma", gps_box(49.6, 50.8, 14.99, 23.37, -1.72, 6.21), "gold")
    add("gps_sma", gps_box(45.72, 49.6, 15.76, 23.70, -1.18, 2.89), "gold")
    tx, tyy = C.gps_case(50.8, 18.96)
    add("gps_sma", cq.Workplane("XZ", origin=(0, tyy, 0)).center(tx, C.SMA_Z).circle(3.15).extrude(-6.4), "gold")
    # Four soldered leads (GND, 5V, TX, RX): down to the wiring layer, round the
    # hold-down post, to J7 pins 8, 1, 3, 5.
    for k, pin, col in [(0, 8, "black_w"), (2, 1, "red"), (3, 3, "green"), (4, 5, "blue")]:
        x, y = C.gps_case(14.0 + 2.54 * k, 1.27)
        add("solder", cyl(x, y, C.GPS_Z_BOT - 0.8, C.GPS_Z_BOT, 1.6), "solder")
        add("route_gps_" + col, wire([(x, y, C.GPS_Z_BOT - 0.85), (x + 1.2, y, ZW + 1.0), (47.0 + k * 0.45, y - 6, ZW),
                               (47.0 + k * 0.45, 14.0, ZW), (J7X(pin), 11.5, ZW), (J7X(pin), J7Y, 21.0),
                               (J7X(pin), J7Y, 16.5)]), col)

    # ---- ADS-B: ADSBee 1090U (envelope model) ----
    ax0, ay0 = C.ADSB_X0, C.ADSB_Y0
    zb = C.Z_COVER - C.ADSB_STANDOFF - 1.6
    pcb = C.rbox(ax0, ay0, ax0 + C.ADSB_W, ay0 + C.ADSB_L, zb, zb + 1.6, 3.0)
    for (x, y) in C.ADSB_HOLES:
        pcb = pcb.cut(cyl(x, y, zb - 1, zb + 3, 2.7))
    add("adsb_pcb", pcb, "pcb_black")
    add("adsb_parts", box(ax0 + 6, ay0 + 16, ax0 + 25, ay0 + 33, zb + 1.6, zb + 1.6 + 3.2), "steel")   # RF can
    add("adsb_parts", box(ax0 + 8, ay0 + 4, ax0 + 24, ay0 + 22, zb - 3.2, zb), "steel")               # ESP32 module
    add("adsb_parts", box(ax0 + 11.4, ay0 - 1.3, ax0 + 20.4, ay0 + 6.0, zb + 1.6, zb + 1.6 + 3.2), "steel")  # USB-C
    # Pad row along the long edge; four soldered leads (5V, GND, TX, RX) to J7 pins 2, 7, 4, 6.
    hx = ax0 + 1.5
    for k, pin, col in [(0, 2, "orange"), (1, 7, "black_w"), (2, 4, "yellow"), (3, 6, "white_w")]:
        y = ay0 + 9.0 + 2.54 * k
        add("solder", cyl(hx, y, zb - 0.8, zb, 1.6), "solder")
        add("route_adsb_" + col, wire([(hx, y, zb - 0.85), (hx - 1.5, y, ZW + 0.8), (82.0, 24.0 + k * 0.5, ZW),
                                (76.0, 12.0 + k * 0.45, ZW), (J7X(pin), 11.5, ZW), (J7X(pin), J7Y, 21.0),
                                (J7X(pin), J7Y, 16.5)]), col)
    # U.FL pigtail to the bulkhead
    ufl = (ax0 + 19.0, ay0 + 44.0)
    add("coax", wire([(ufl[0], ufl[1], zb + 2.2), (ufl[0] - 1.5, ufl[1] + 5, zb + 3.8),
                      (C.ADSB_SMA_X, C.IN_Y1 - 13, C.SMA_Z - 2.0), (C.ADSB_SMA_X, C.IN_Y1 - 6.5, C.SMA_Z)], 1.3),
        "black_plug")

    # ---- SMA bulkhead (ADS-B) and antennas ----
    sx, sz = C.ADSB_SMA_X, C.SMA_Z

    def y_cyl(y0, y1, d, x=sx, z=sz):
        return cq.Workplane("XZ", origin=(0, y0, 0)).center(x, z).circle(d / 2).extrude(-(y1 - y0))

    def y_hex(y0, y1, af, x=sx, z=sz):
        return (cq.Workplane("XZ", origin=(0, y0, 0)).center(x, z)
                .polygon(6, af / math.cos(math.pi / 6)).extrude(-(y1 - y0)))
    add("sma", y_cyl(C.IN_Y1 - 6.5, C.OUT_Y1 + 6.5, 6.35), "brass")
    add("sma", y_hex(C.IN_Y1 - 2.4, C.IN_Y1, 8.0), "brass")          # inner nut
    add("sma", y_hex(C.OUT_Y1, C.OUT_Y1 + 2.4, 8.0), "brass")        # outer nut
    # ADS-B 1090 MHz sleeve dipole (representative: 10 mm x 130 mm)
    add("antenna_adsb", y_hex(C.OUT_Y1 + 2.6, C.OUT_Y1 + 9.0, 8.0), "steel")
    add("antenna_adsb", y_cyl(C.OUT_Y1 + 9.0, C.OUT_Y1 + 14.0, 9.0), "black_plug")
    add("antenna_adsb", y_cyl(C.OUT_Y1 + 14.0, C.OUT_Y1 + 140.0, 10.0).faces(">Y").fillet(4.0), "black_plug")
    # GPS SMA: knurled plug of the antenna lead (ANN-MB5 style), boot and cable
    gx, gz = C.GPS_SMA_X, C.SMA_Z
    add("antenna_gps", y_hex(C.OUT_Y1 + 0.4, C.OUT_Y1 + 6.4, 8.0, gx, gz), "steel")
    add("antenna_gps", y_cyl(C.OUT_Y1 + 6.4, C.OUT_Y1 + 16.0, 8.0, gx, gz), "black_plug")
    pts = [(gx, C.OUT_Y1 + 16.0, gz)]
    for i in range(1, 13):
        a = math.radians(7.5 * i)
        pts.append((gx, C.OUT_Y1 + 16.0 + 28.0 * math.sin(a), gz + 28.0 * (1 - math.cos(a))))
    pts.append((gx, pts[-1][1], pts[-1][2] + 60.0))
    add("antenna_gps", wire(pts, 3.2), "black_plug")

    # ---- IMU and barometer (Adafruit outlines and holes), leads soldered ----
    def breakout(x0, y0, w, h, holes, rows, chip, col):
        zt = C.Z_COVER - C.SENSOR_STANDOFF
        b = C.rbox(x0, y0, x0 + w, y0 + h, zt - 1.6, zt, 1.0)
        for (hx_, hy_) in holes:
            b = b.cut(cyl(hx_, hy_, zt - 3, zt + 1, 2.5))
        add("breakouts", b, col)
        add("breakout_parts", box(chip[0] - 2.6, chip[1] - 2.6, chip[0] + 2.6, chip[1] + 2.6, zt, zt + 1.0), "black")
        # STEMMA QT sockets on both ends (component side, toward the cover)
        add("breakout_parts", box(x0 + 0.6, y0 + h / 2 - 3, x0 + 4.8, y0 + h / 2 + 3, zt, zt + 2.9), "white_plug")
        add("breakout_parts", box(x0 + w - 4.8, y0 + h / 2 - 3, x0 + w - 0.6, y0 + h / 2 + 3, zt, zt + 2.9), "white_plug")
        pads = []
        for (ry, n, used) in rows:
            for k in range(n):
                px = x0 + w / 2 - 2.54 * (n - 1) / 2 + 2.54 * k
                if k in used:
                    add("solder", cyl(px, y0 + ry, zt - 1.6 - 0.8, zt - 1.6, 1.6), "solder")
                    pads.append((px, y0 + ry, zt - 1.6))
        return pads
    bno = breakout(C.BNO_X0, C.BNO_Y0, 25.4, 22.86, C.BNO_HOLES, [(2.54, 6, (0, 1, 2, 3)), (20.32, 6, (4,))],
                   (C.BNO_X0 + 12.7, C.BNO_Y0 + 12.26), "pcb_blue")
    bmp = breakout(C.BMP_X0, C.BMP_Y0, 25.4, 17.78, C.BMP_HOLES, [(2.54, 8, (0, 1, 2, 4))],
                   (C.BMP_X0 + 12.7, C.BMP_Y0 + 8.89), "pcb_blue")
    # The panel's HY2.0 cables, DuPont ends cut off, soldered to the breakouts:
    # UART1 (x 21) to the BNO085, I2C1 (x 41) to the BMP580.
    cols = ["red", "black_w", "yellow", "white_w"]
    for gxx, pads, via in ((20.98, bno[:4], [(24.0, 40.0), (22.0, 14.0)]),
                           (41.03, bmp, [(48.0, 54.0), (58.0, 38.5)])):
        for k, (px, py, pz) in enumerate(pads):
            gxk = gxx - 3 + 2 * k
            add("route_grove_" + col, wire([(gxk, 74.7, 15.0), (gxk, 73.5, ZW), (via[0][0] + k * 0.5, via[0][1], ZW),
                                     (via[1][0] + k * 0.5, via[1][1], ZW), (px, py + 1.5, ZW + 1.0),
                                     (px, py, pz - 0.75)], 1.1), cols[k])
    return P


def solids_of(P):
    """Solids by part name; the leads, stored one name per colour, also by their group name."""
    S = {k: [x.val() if isinstance(x, cq.Workplane) else x for x in v[0]] for k, v in P.items()}
    for g in ("route_gps", "route_adsb", "route_grove", "bat_lead", "sw_wire"):
        S[g] = sum((v for k, v in S.items() if k.startswith(g + "_")), [])
    return S


def overlap(A, B):
    vol = 0.0
    for s in A:
        sb = s.BoundingBox()
        for t in B:
            tb = t.BoundingBox()
            if (sb.xmax < tb.xmin or sb.xmin > tb.xmax or sb.ymax < tb.ymin or sb.ymin > tb.ymax
                    or sb.zmax < tb.zmin or sb.zmin > tb.zmax):
                continue
            try:
                vol += s.intersect(t).Volume()
            except Exception:
                pass
    return vol


def gap(A, B):
    return min(s.distance(t) for s in A for t in B)


PANEL = ["panel_parts", "panel_pcb", "panel_glass", "j7_pins"]
MODULES = ["gps_pcb", "gps_parts", "gps_sma", "adsb_pcb", "adsb_parts", "breakouts", "breakout_parts", "sma", "solder"]
BATTERY = ["battery", "battery_pcm", "bat_plug"]
TOGGLE = ["toggle_body", "toggle_bushing", "toggle_lugs", "toggle_nut", "toggle_lever"]
LEADS = ["route_gps", "route_adsb", "route_grove", "bat_lead", "sw_wire", "coax", "j7_dupont", "grove", "grove_wire"]


def fit_report(P):
    S = solids_of(P)
    rows = []
    case = ["front_shell", "back_cover", "battery_tray"]
    groups_ = ("route_gps", "route_adsb", "route_grove", "bat_lead", "sw_wire")
    others = [k for k in S if k not in case and not any(k.startswith(g + "_") for g in groups_)]
    for c in case:
        for k in others:
            rows.append((c, k, overlap(S[c], S[k])))
    rows.append(("front_shell", "back_cover", overlap(S["front_shell"], S["back_cover"])))
    rows.append(("front_shell", "battery_tray", overlap(S["front_shell"], S["battery_tray"])))
    rows.append(("back_cover", "battery_tray", overlap(S["back_cover"], S["battery_tray"])))
    panel = sum((S[k] for k in PANEL), [])
    # (USB plugs, the BAT plug's nose and the card sit inside their sockets: not checked here.)
    for k in MODULES + BATTERY + TOGGLE + LEADS + ["standoffs", "foam"]:
        if k in ("j7_dupont", "grove", "grove_wire"):
            rows.append(("panel", k, overlap(S["panel_parts"][:-1], S[k])))  # their own header excluded
        else:
            rows.append(("panel", k, overlap(panel, S[k])))
    boards = sum((S[k] for k in MODULES if k != "solder"), [])   # leads end in their solder joints
    groups = {"modules": sum((S[k] for k in MODULES), []), "battery": sum((S[k] for k in BATTERY + ["foam"]), []),
              "toggle": sum((S[k] for k in TOGGLE), []), "usb": S["usb_metal"] + S["usb_plug"],
              "standoffs": S["standoffs"], "sd_card": S["sd_card"]}
    names = list(groups)
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            rows.append((a, b, overlap(groups[a], groups[b])))
    for k in ["route_gps", "route_adsb", "route_grove", "bat_lead", "sw_wire"]:
        rows.append(("modules", k, overlap(boards, S[k])))
        for g in ("battery", "toggle", "standoffs"):
            if (g, k) in (("battery", "bat_lead"), ("toggle", "sw_wire")):
                continue
            rows.append((g, k, overlap(groups[g], S[k])))

    # The card's path: the panel drops into the shell from the back with the card in.
    sd = S["sd_card"][0]
    sweep = cq.Workplane().add(sd).val()
    path = [sweep.translate(cq.Vector(0, 0, dz)) for dz in [i * 2.0 for i in range(1, int(C.Z_COVER / 2) + 1)]]
    rows.append(("front_shell", "sd_card path", overlap(S["front_shell"], path)))

    gaps = [
        ("cell top to the lowest module part", gap(S["battery"], groups["modules"])),
        ("cell top to the cover", gap(S["battery"], S["back_cover"])),
        ("tray underside to the panel's parts", gap(S["battery_tray"], panel)),
        ("tray to the J7 leads", gap(S["battery_tray"], S["j7_dupont"])),
        ("tray to the Grove plugs", gap(S["battery_tray"], S["grove"])),
        ("tray to the BAT plug", gap(S["battery_tray"], S["bat_plug"])),
        ("toggle to the panel's parts", gap(groups["toggle"], panel)),
        ("toggle to the cell", gap(groups["toggle"], S["battery"])),
        ("toggle to the ADS-B board", gap(groups["toggle"], S["adsb_pcb"] + S["adsb_parts"])),
        ("microSD card to the shell", gap(S["sd_card"], S["front_shell"])),
        ("microSD card path to the shell", gap(path, S["front_shell"])),
    ]
    return rows, gaps


def cut_parts(P, y_cut):
    """Every part cut at board y = y_cut, keeping the side toward y = 0."""
    keep = cq.Workplane("XY").box(400, 400, 600, centered=(True, False, True)).translate((66, y_cut - 400, 0)).val()
    out = {}
    for name, (shapes, col) in P.items():
        res = []
        for s in shapes:
            v = s.val() if isinstance(s, cq.Workplane) else s
            bb = v.BoundingBox()
            if bb.ymin >= y_cut:
                continue
            if bb.ymax <= y_cut:
                res.append(v)
                continue
            try:
                r = v.intersect(keep)
                if r.Volume() > 1e-6:
                    res.append(r)
            except Exception:
                pass
        if res:
            out[name] = (res, col)
    return out


def export(P, out, meta_name="parts.json"):
    out.mkdir(parents=True, exist_ok=True)
    meta = {}
    for name, (shapes, col) in P.items():
        comp = cq.Compound.makeCompound([s.val() if isinstance(s, cq.Workplane) else s for s in shapes])
        tol = 0.02 if name in ("front_shell", "back_cover", "battery_tray") else 0.05
        cq.exporters.export(cq.Workplane().add(comp), str(out / f"{name}.stl"), tolerance=tol, angularTolerance=0.1)
        meta[name] = col
    (out / meta_name).write_text(json.dumps(meta, indent=1))


if __name__ == "__main__":
    crow, gps, out = sys.argv[1], sys.argv[2], Path(sys.argv[3])
    P = build_parts(crow, gps)
    export(P, out)
    for a in sys.argv[4:]:
        if a.startswith("--cut="):
            export(cut_parts(P, float(a.split("=")[1])), out / "cut")
    if "--check" in sys.argv:
        rows, gaps = fit_report(P)
        bad = 0
        for a, b, v in rows:
            flag = "CLASH" if v > 0.01 else "ok"
            bad += flag == "CLASH"
            if flag == "CLASH" or "-v" in sys.argv:
                print(f"{flag:5s} {a:14s} x {b:18s} {v:9.3f} mm3")
        print(f"{len(rows)} pairs checked, {bad} clash{'es' if bad != 1 else ''}")
        for what, g in gaps:
            print(f"  {what:40s} {g:6.2f} mm")
