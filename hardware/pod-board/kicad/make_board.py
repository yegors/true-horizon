"""Turn the board description in ../design.py into a KiCad board.

Run with KiCad's own Python, which carries the pcbnew module:

    "<KiCad>/bin/python.exe" make_board.py            place, route, pour, save
    "<KiCad>/bin/python.exe" make_board.py place      placement only, no copper

Footprints come from KiCad's libraries wherever one exists; three parts that have none are
written to pod.pretty. Each library footprint is laid over the pad positions of the description,
so a wrong rotation or a mirrored pin order shows up as a fit error and stops the run.
"""
from __future__ import annotations

import json
import math
import os
import sys

import pcbnew
from pcbnew import FromMM, ToMM, VECTOR2I

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import design  # noqa: E402

KICAD_FP = os.path.join(os.path.dirname(os.path.dirname(sys.executable)), "share", "kicad", "footprints")
POD_LIB = os.path.join(HERE, "pod.pretty")
NAME = "sensor-pod"
OX, OY = 100.0, 100.0  # where the board's top-left corner sits on the KiCad sheet
W, H = design.W, design.H

# description footprint name -> (library, footprint)
LIB = {
    "ESP32-S3-MINI-1": ("RF_Module", "ESP32-S2-MINI-1"),  # KiCad's own choice for the S3-MINI-1 symbol
    "USB-C 16P SMD": ("Connector_USB", "USB_C_Receptacle_HRO_TYPE-C-31-M-12"),
    "MSK12C02": ("Button_Switch_SMD", "SW_SPDT_Shouhan_MSK12C02"),
    "TS-1088 3.9x2.9": ("Button_Switch_SMD", "SW_SPST_TS-1088-xR020"),
    "SOT-23": ("Package_TO_SOT_SMD", "SOT-23"),
    "SOT-23-6": ("Package_TO_SOT_SMD", "SOT-23-6"),
    "SOT-563": ("Package_TO_SOT_SMD", "SOT-563"),
    "JST PH 2P top entry SMD": ("Connector_JST", "JST_PH_B2B-PH-SM4-TB_1x02-1MP_P2.00mm_Vertical"),
    "JST PH 3P top entry SMD": ("Connector_JST", "JST_PH_B3B-PH-SM4-TB_1x03-1MP_P2.00mm_Vertical"),
    "SOD-123": ("Diode_SMD", "D_SOD-123"),
    "SOD-123F": ("Diode_SMD", "D_SOD-123F"),
    "F 1206": ("Fuse", "Fuse_1206_3216Metric"),
    "L 2.5x2.0": ("Inductor_SMD", "L_Changjiang_FTC252012S"),
    "VSON-10 3x3": ("Package_SON", "Texas_DRC0010J_ThermalVias"),
    "LGA-14 2.5x3": ("Package_LGA", "Bosch_LGA-14_3x2.5mm_P0.5mm"),
    "LGA-12 2x2": ("Package_LGA", "LGA-12_2x2mm_P0.5mm"),
    "testpad": ("TestPoint", "TestPoint_Pad_D1.5mm"),
    "R 0402": ("Resistor_SMD", "R_0402_1005Metric"),
    "C 0402": ("Capacitor_SMD", "C_0402_1005Metric"),
    "C 0603": ("Capacitor_SMD", "C_0603_1608Metric"),
    "C 0805": ("Capacitor_SMD", "C_0805_2012Metric"),
    "LED 0603": ("LED_SMD", "LED_0603_1608Metric"),
    "FB 0603": ("Inductor_SMD", "L_0603_1608Metric"),
    "LGA-9 3.25x3.25": ("pod", "BMP585_LGA-9_3.25x3.25mm"),
    "MS4525DO DIP-8 12.7": ("pod", "MS4525DO_DIP-8_W12.7mm"),
    "wire pads 6 x 2.0": ("pod", "WirePads_1x06_P2.0mm"),
}
# description pad name -> library pad names, where they differ
PADMAP = {
    "USB-C 16P SMD": {"A1B12": ["A1", "B12"], "A4B9": ["A4", "B9"], "B4A9": ["B4", "A9"], "B1A12": ["B1", "A12"], "S": ["SH"]},
    "MSK12C02": {"MP": ["SH"]},
}
FIT_LIMIT = 0.3  # mm; a library footprint further than this from the description is an error
SILK_REF = ("U", "J", "SW", "D", "Q", "L")  # reference designators that stay on the silkscreen


def K(x, y):
    """Board frame (y up, origin lower left) to KiCad sheet millimetres (y down)."""
    return OX + x, OY + (H - y)


def V(x, y):
    return VECTOR2I(FromMM(x), FromMM(y))


# ------------------------------------------------------------------ the three footprints KiCad does not have
def write_pod_library():
    os.makedirs(POD_LIB, exist_ok=True)

    def mod(name, descr, attr, body, court, pads, extra=""):
        bw, bh = body
        cw, ch = court
        lines = [f'(footprint "{name}"', '  (version 20221018) (generator "sensor-pod")', '  (layer "F.Cu")',
                 f'  (descr "{descr}")', f'  (attr {attr})',
                 f'  (fp_text reference "REF**" (at 0 {-ch / 2 - 0.8:.2f}) (layer "F.SilkS") (effects (font (size 0.8 0.8) (thickness 0.12))))',
                 f'  (fp_text value "{name}" (at 0 {ch / 2 + 0.8:.2f}) (layer "F.Fab") (effects (font (size 0.8 0.8) (thickness 0.12))))',
                 f'  (fp_rect (start {-bw / 2:.3f} {-bh / 2:.3f}) (end {bw / 2:.3f} {bh / 2:.3f}) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
                 f'  (fp_rect (start {-cw / 2:.3f} {-ch / 2:.3f}) (end {cw / 2:.3f} {ch / 2:.3f}) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))']
        if extra:
            lines.append(extra)
        lines += pads
        lines.append(")")
        with open(os.path.join(POD_LIB, name + ".kicad_mod"), "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")

    def smd(n, x, y, w, h, paste=True):
        layers = '"F.Cu" "F.Paste" "F.Mask"' if paste else '"F.Cu" "F.Mask"'
        return f'  (pad "{n}" smd rect (at {x:.3f} {-y:.3f}) (size {w:.3f} {h:.3f}) (layers {layers}))'

    def tht(n, x, y, d, drill, square=False):
        return (f'  (pad "{n}" thru_hole {"rect" if square else "circle"} (at {x:.3f} {-y:.3f}) (size {d:.3f} {d:.3f}) '
                f'(drill {drill:.3f}) (layers "*.Cu" "*.Mask"))')

    fp = design.fp_bmp585()
    dot = '  (fp_circle (center -2.1 -1.45) (end -1.98 -1.45) (stroke (width 0.12) (type solid)) (fill solid) (layer "F.SilkS"))'
    mod("BMP585_LGA-9_3.25x3.25mm", "Bosch BMP585, 9 pad LGA with a metal lid and port, 3.25 x 3.25 mm", "smd", (3.25, 3.25), (3.75, 3.75),
        [smd(p.name, p.x, p.y, p.w, p.h) for p in fp.pads], dot)

    fp = design.fp_ms4525()
    port = ('  (fp_rect (start 4.95 -3.45) (end 12.45 -0.85) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))\n'
            '  (fp_rect (start 4.95 0.85) (end 12.45 3.45) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))\n'
            '  (fp_rect (start -5.1 -5.4) (end 5.1 5.4) (stroke (width 0.12) (type solid)) (fill none) (layer "F.SilkS"))')
    mod("MS4525DO_DIP-8_W12.7mm", "TE MS4525DO, dual side port, 8 pins on two rows 12.7 mm apart, 2.54 mm pitch", "through_hole",
        (9.9, 12.4), (11.0, 14.8), [tht(p.name, p.x, p.y, p.w, p.drill, square=(p.name == "1")) for p in fp.pads], port)

    fp = design.fp_wirepads(6)
    mod("WirePads_1x06_P2.0mm", "Six bare pads at 2 mm pitch for a soldered lead", "exclude_from_pos_files", (11.3, 2.5), (11.8, 3.0),
        [smd(p.name, p.x, p.y, p.w, p.h, paste=False) for p in fp.pads])


# ------------------------------------------------------------------ board, outline, parts
def new_board():
    path = os.path.join(HERE, NAME + ".kicad_pcb")
    board = pcbnew.NewBoard(path)
    board.SetCopperLayerCount(4)
    return board, path


def add_outline(board, b):
    """Rounded rectangle with the antenna notch taken out of the y = 0 edge."""
    r = b.corner
    (nx0, _, nx1, ny1, nr) = b.cutouts[0]
    items = []

    def line(p, q):
        items.append(("line", p, q))

    def arc(c, a0, a1):  # angles in degrees, board frame (y up), drawn from a0 to a1
        pts = [(c[0] + abs_r * math.cos(math.radians(a)), c[1] + abs_r * math.sin(math.radians(a))) for a in (a0, (a0 + a1) / 2, a1)]
        items.append(("arc",) + tuple(pts))

    abs_r = r
    line((r, 0), (nx0, 0))
    line((nx0, 0), (nx0, ny1 - nr))
    abs_r = nr
    arc((nx0 + nr, ny1 - nr), 180, 90)
    line((nx0 + nr, ny1), (nx1 - nr, ny1))
    arc((nx1 - nr, ny1 - nr), 90, 0)
    line((nx1, ny1 - nr), (nx1, 0))
    line((nx1, 0), (W - r, 0))
    abs_r = r
    arc((W - r, r), 270, 360)
    line((W, r), (W, H - r))
    arc((W - r, H - r), 0, 90)
    line((W - r, H), (r, H))
    arc((r, H - r), 90, 180)
    line((0, H - r), (0, r))
    arc((r, r), 180, 270)
    for it in items:
        s = pcbnew.PCB_SHAPE(board)
        s.SetLayer(pcbnew.Edge_Cuts)
        s.SetWidth(FromMM(0.1))
        if it[0] == "line":
            s.SetShape(pcbnew.SHAPE_T_SEGMENT)
            s.SetStart(V(*K(*it[1])))
            s.SetEnd(V(*K(*it[2])))
        else:
            s.SetShape(pcbnew.SHAPE_T_ARC)
            s.SetArcGeometry(V(*K(*it[1])), V(*K(*it[2])), V(*K(*it[3])))
        board.Add(s)


def load_fp(lib, name):
    path = POD_LIB if lib == "pod" else os.path.join(KICAD_FP, lib + ".pretty")
    fp = pcbnew.FootprintLoad(path, name)
    if fp is None:
        raise SystemExit(f"footprint {lib}:{name} not found")
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    return fp


def copper_pads(fp):
    return [p for p in fp.Pads() if p.IsOnLayer(pcbnew.F_Cu) or p.IsOnLayer(pcbnew.B_Cu)]


def place_parts(board, b, report):
    nets = {}

    def net(name):
        if name not in nets:
            n = pcbnew.NETINFO_ITEM(board, name)
            board.Add(n)
            nets[name] = n
        return nets[name]

    worst = 0.0
    for part in b.parts:
        lib, name = LIB[part.fp.name]
        fp = load_fp(lib, name)
        padmap = PADMAP.get(part.fp.name, {})
        # where the description puts each pad, by library pad name
        want = {}
        for pd in part.fp.pads:
            for ln in padmap.get(pd.name, [pd.name]):
                want.setdefault(ln, []).append(K(*part.pad_xy(pd)))
        counts = {}
        for p in copper_pads(fp):
            counts[p.GetNumber()] = counts.get(p.GetNumber(), 0) + 1
        keys = [n for n, c in counts.items() if c == 1 and len(want.get(n, [])) == 1]
        cx, cy = K(part.x, part.y)
        if len(keys) >= 2:
            best = None
            for ang in (0, 90, 180, 270):
                fp.SetPosition(V(0, 0))
                fp.SetOrientationDegrees(ang)
                pos = {p.GetNumber(): (ToMM(p.GetPosition().x), ToMM(p.GetPosition().y)) for p in copper_pads(fp) if p.GetNumber() in keys}
                tx = sum(want[n][0][0] - pos[n][0] for n in keys) / len(keys)
                ty = sum(want[n][0][1] - pos[n][1] for n in keys) / len(keys)
                err = max(math.hypot(want[n][0][0] - pos[n][0] - tx, want[n][0][1] - pos[n][1] - ty) for n in keys)
                if best is None or err < best[0]:
                    best = (err, ang, tx, ty)
            err, ang, tx, ty = best
            if getattr(part, "exact", False):  # the description gives the library footprint's own origin and rotation
                ang, tx, ty, err = part.rot % 360, cx, cy, 0.0
            fp.SetOrientationDegrees(ang)
            fp.SetPosition(V(tx, ty))
            if len(keys) == 2:  # two-pad parts: only the direction matters, the library sets the pad spacing
                err = 0.0
            worst = max(worst, err)
            if err > 0.05:
                report.append(f"  fit {part.ref:5s} {name}: {err:.2f} mm from the description, rotation {ang}")
            if err > FIT_LIMIT:
                raise SystemExit(f"{part.ref}: library footprint {name} does not fit the description ({err:.2f} mm)")
        else:
            fp.SetOrientationDegrees(part.rot)
            fp.SetPosition(V(cx, cy))
        if part.ref == "U1":  # the library courtyard takes in the whole antenna clearance; keep it to the module
            for g in list(fp.GraphicalItems()):
                if g.GetLayer() == pcbnew.F_CrtYd:
                    fp.Remove(g)
            fp.SetPosition(V(0, 0))
            fp.SetOrientationDegrees(0)
            c = pcbnew.PCB_SHAPE(fp)
            c.SetShape(pcbnew.SHAPE_T_RECT)
            c.SetStart(V(-8.0, -10.05))
            c.SetEnd(V(8.0, 10.55))
            c.SetLayer(pcbnew.F_CrtYd)
            c.SetWidth(FromMM(0.05))
            fp.Add(c)
            fp.SetOrientationDegrees(ang)
            fp.SetPosition(V(tx, ty))
        board.Add(fp)
        if part.side == "bottom":
            fp.SetLayerAndFlip(pcbnew.B_Cu)
        fp.SetReference(part.ref)
        fp.SetValue(part.value)
        back = {ln: k for k, v in padmap.items() for ln in v}
        for p in fp.Pads():
            num = p.GetNumber()
            key = back.get(num, num)
            if key in part.pins and part.pins[key][1]:
                p.SetNet(net(part.pins[key][1]))
            elif num and key not in part.pins and (p.IsOnLayer(pcbnew.F_Cu) or p.IsOnLayer(pcbnew.B_Cu)):
                report.append(f"  {part.ref}: library pad {num} has no pin in the description")
            # thermal vias inside an exposed pad: 0.3 mm holes, which every board house drills at no extra cost
            if p.GetAttribute() == pcbnew.PAD_ATTRIB_PTH and ToMM(p.GetDrillSize().x) < 0.25:
                p.SetDrillSize(V(0.3, 0.3))
        ref = fp.Reference()
        ref.SetTextSize(V(0.8, 0.8))
        ref.SetTextThickness(FromMM(0.13))
        if not part.ref.startswith(SILK_REF):
            ref.SetVisible(False)
        if part.fit == "dnp":
            fp.SetDNP(True)
        if part.fit != "smt":
            fp.SetExcludedFromPosFiles(True)
        if part.value.startswith("TP "):
            fp.SetExcludedFromBOM(True)
        for fld, val in (("MPN", part.mpn), ("LCSC", part.lcsc)):
            if val:
                fp.SetField(fld, val)
                fld_ = fp.GetField(fld)
                fld_.SetVisible(False)  # for the BOM only: not on the silkscreen
                fld_.SetLayer(pcbnew.F_Fab)
    for i, (hx, hy, drill, keep, label) in enumerate(b.holes):
        fp = load_fp("MountingHole", "MountingHole_2.2mm_M2")
        fp.SetPosition(V(*K(hx, hy)))
        fp.SetReference(f"H{i + 1}")
        fp.SetValue(label)
        fp.Reference().SetVisible(False)
        fp.SetExcludedFromBOM(True)
        fp.SetExcludedFromPosFiles(True)
        board.Add(fp)
    return nets, worst


def trim_antenna_keepout(board, limit_x):
    """The module's footprint keeps copper out for 22 mm either side of the antenna. On this board the
    USB-C receptacle is inside that distance by choice, so the rule area stops short of it."""
    for fp in board.GetFootprints():
        if fp.GetReference() != "U1":
            continue
        for z in fp.Zones():
            bb = z.GetBoundingBox()
            x0, y0 = OX - 2.0, ToMM(bb.GetTop())
            x1, y1 = OX + limit_x, ToMM(bb.GetBottom())
            outline = z.Outline()
            outline.RemoveAllContours()
            outline.NewOutline()
            for (x, y) in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
                outline.Append(FromMM(x), FromMM(y))
            z.SetDoNotAllowFootprints(False)  # the corner mounting hole is in this strip; it carries no copper
            z.SetDoNotAllowPads(False)
            z.UnHatchBorder()
            z.HatchBorder()
            return (x0 - OX, y0 - OY, x1 - OX, y1 - OY)
    return None


def tidy_references(board):
    """A designator that lands on a pad, on another part or on another designator is no use: leave it off."""
    hulls = {}
    for fp in board.GetFootprints():
        boxes = [p.GetBoundingBox() for p in fp.Pads() if p.IsOnLayer(pcbnew.F_Cu)]
        if boxes:
            hull = pcbnew.BOX2I(boxes[0].GetPosition(), boxes[0].GetSize())
            for bb in boxes[1:]:
                hull.Merge(bb)
            hull.Inflate(FromMM(0.1))
            hulls[fp.GetReference()] = hull
    hidden, kept = 0, []
    for fp in board.GetFootprints():
        ref = fp.Reference()
        if ref.IsVisible() and ref.GetLayer() == pcbnew.F_SilkS:
            rb = ref.GetBoundingBox()
            if any(rb.Intersects(h) for name, h in hulls.items() if name != fp.GetReference() or len(fp.Pads()) < 9)                     or any(rb.Intersects(k) for k in kept):
                ref.SetVisible(False)
                hidden += 1
            else:
                kept.append(rb)
    return hidden


def add_silk(board, text, x, y, size=0.9, layer=None, angle=0):
    t = pcbnew.PCB_TEXT(board)
    t.SetText(text)
    t.SetLayer(layer if layer is not None else pcbnew.F_SilkS)
    t.SetPosition(V(*K(x, y)))
    t.SetTextSize(V(size, size))
    t.SetTextThickness(FromMM(size * 0.15))
    t.SetTextAngleDegrees(angle)
    if layer == pcbnew.B_SilkS:
        t.SetMirrored(True)
    board.Add(t)


# ------------------------------------------------------------------ geometry handed to the router
def export_geometry(board, keepout):
    """Everything the router has to know, in board millimetres with y down from the top-left corner."""
    pads, holes = [], []
    for fp in board.GetFootprints():
        for p in fp.Pads():
            pos = p.GetPosition()
            x, y = ToMM(pos.x) - OX, ToMM(pos.y) - OY
            drill = p.GetDrillSize()
            att = p.GetAttribute()
            if att == pcbnew.PAD_ATTRIB_NPTH:
                holes.append(dict(x=x, y=y, d=max(ToMM(drill.x), ToMM(drill.y))))
                continue
            layers = [i for i, l in enumerate((pcbnew.F_Cu, pcbnew.B_Cu)) if p.IsOnLayer(l)]
            if not layers:
                continue  # paste-only apertures
            layer = pcbnew.F_Cu if p.IsOnLayer(pcbnew.F_Cu) else pcbnew.B_Cu
            sz = p.GetSize(layer)
            w, h = ToMM(sz.x), ToMM(sz.y)
            ang = p.GetOrientation().AsDegrees()
            if p.GetShape(layer) == pcbnew.PAD_SHAPE_CUSTOM:  # thermal pads with tongues: take the whole outline
                bb = p.GetBoundingBox()
                x, y = ToMM(bb.GetCenter().x) - OX, ToMM(bb.GetCenter().y) - OY
                w, h, ang = ToMM(bb.GetWidth()), ToMM(bb.GetHeight()), 0.0
            pads.append(dict(ref=fp.GetReference(), num=p.GetNumber(), net=p.GetNetname(), x=x, y=y, w=w, h=h, ang=ang,
                             layers=layers, th=(att == pcbnew.PAD_ATTRIB_PTH), drill=max(ToMM(drill.x), ToMM(drill.y)),
                             round=(p.GetShape(layer) in (pcbnew.PAD_SHAPE_CIRCLE, pcbnew.PAD_SHAPE_OVAL))))
    b = design.build()
    (nx0, ny0, nx1, ny1, nr) = b.cutouts[0]
    return dict(w=W, h=H, corner=b.corner, notch=[nx0, H - ny1, nx1, H + 1.0], holes=holes, pads=pads,
                keepouts=[list(keepout)] if keepout else [], top_keepouts=[])


def write_project():
    """Design rules live in the project file. These are JLCPCB's limits for a four layer board, with margin."""
    rules = dict(min_clearance=0.127, min_track_width=0.127, min_via_diameter=0.45, min_via_annular_width=0.1,
                 min_through_hole_diameter=0.3, min_hole_clearance=0.2, min_hole_to_hole=0.25, min_copper_edge_clearance=0.25,
                 min_connection=0.0, min_microvia_diameter=0.2, min_microvia_drill=0.1, min_silk_clearance=0.0,
                 min_text_height=0.6, min_text_thickness=0.08, solder_mask_to_copper_clearance=0.0,
                 min_resolved_spokes=1, allow_blind_buried_vias=False, allow_microvias=False, use_height_for_length_calcs=True,
                 max_error=0.005)
    quiet = ["silk_overlap", "silk_over_copper", "silk_edge_clearance", "lib_footprint_issues", "lib_footprint_mismatch",
             "text_height", "text_thickness", "footprint_symbol_mismatch", "missing_footprint", "extra_footprint",
             "unresolved_variable", "footprint_type_mismatch", "solder_mask_bridge"]
    pro = {
        "board": {"design_settings": {
            "defaults": {"zones": {"min_clearance": 0.2}},
            "rules": rules,
            "rule_severities": {k: "ignore" for k in quiet},
            "track_widths": [0.0, 0.15, 0.25, 0.4, 0.6], "via_dimensions": [{"diameter": 0.0, "drill": 0.0}, {"diameter": 0.6, "drill": 0.3}],
            "zones_allow_external_fillets": False}},
        "meta": {"filename": NAME + ".kicad_pro", "version": 3},
        "net_settings": {"classes": [{"name": "Default", "clearance": 0.15, "track_width": 0.15, "via_diameter": 0.6, "via_drill": 0.3,
                                      "diff_pair_width": 0.2, "diff_pair_gap": 0.25, "diff_pair_via_gap": 0.25,
                                      "microvia_diameter": 0.3, "microvia_drill": 0.1, "wire_width": 6, "bus_width": 12,
                                      "line_style": 0, "pcb_color": "rgba(0, 0, 0, 0.000)", "schematic_color": "rgba(0, 0, 0, 0.000)",
                                      "priority": 2147483647}],
                         "meta": {"version": 4}},
        "pcbnew": {"page_layout_descr_file": ""},
    }
    with open(os.path.join(HERE, NAME + ".kicad_pro"), "w", encoding="utf-8") as f:
        json.dump(pro, f, indent=2)


def build(stage="all"):
    write_pod_library()
    b = design.build()
    board, path = new_board()
    report = []
    add_outline(board, b)
    nets, worst = place_parts(board, b, report)
    keep = trim_antenna_keepout(board, 27.6)
    add_silk(board, "SENSOR POD  REV B", 30.0, 36.3, 1.0, pcbnew.B_SilkS)
    add_silk(board, "TRUE HORIZON  2026-12", 30.0, 34.6, 0.8, pcbnew.B_SilkS)
    for fp in board.GetFootprints():
        if fp.GetReference().startswith("TP"):
            add_silk(board, fp.GetValue().replace("TP ", ""), ToMM(fp.GetPosition().x) - OX, H - (ToMM(fp.GetPosition().y) - OY) - 1.7, 0.7,
                     pcbnew.B_SilkS)
    hidden = tidy_references(board)
    print(f"placed {len(b.parts)} parts, worst fit {worst:.2f} mm, {hidden} designators hidden because they would print over pads")
    for line in report:
        print(line)
    geo = export_geometry(board, keep)
    with open(os.path.join(HERE, "build", "geometry.json"), "w", encoding="utf-8") as f:
        json.dump(geo, f)
    if stage != "place":
        import route
        route.run(board, geo, nets, K, V)
    board.GetDesignSettings().SetAuxOrigin(V(*K(0, 0)))  # fabrication files count from the board's lower-left corner
    pcbnew.SaveBoard(path, board)
    write_project()
    print("wrote", path)
    return board


if __name__ == "__main__":
    os.makedirs(os.path.join(HERE, "build"), exist_ok=True)
    build(sys.argv[1] if len(sys.argv) > 1 else "all")
