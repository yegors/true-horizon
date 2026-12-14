"""Drawings of the v2 cabin case, made from the CadQuery model.

python drawings.py <crowpanel.stp> [out_dir]
  writes, into out_dir (default: drawings/ next to this file):
  1-case.svg/.png         outside views, every opening dimensioned
  2-section.svg/.png      section through the toggle: the stack from glass to cover
  3-details.svg/.png      toggle boss, microSD groove, battery tray plan
  4-wiring.svg/.png       every lead, from the panel's connectors to the modules

Views are third-angle: the USB side sits left of the front view, the top
edge above it, the bottom edge below it. Sizes in millimetres.
"""
import math
import sys
from pathlib import Path

import cadquery as cq
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import PathPatch, FancyBboxPatch
from matplotlib.path import Path as MPath

import case_v2 as C

INK, MUTED, FAINT, BG = "#1d2228", "#6f7882", "#b9c0c7", "#fbfbf8"
ACCENT = "#d9531e"
FONT = "DejaVu Sans"
plt.rcParams.update({"font.family": FONT, "font.size": 7.5, "svg.fonttype": "none"})

HERE = Path(__file__).parent


# --------------------------------------------------------------------------
# Projection and sections
# --------------------------------------------------------------------------
def hlr(shape, view_dir, x_dir):
    """Visible and hidden edges of a shape seen along -view_dir, as 2D polylines."""
    from OCP.HLRBRep import HLRBRep_Algo, HLRBRep_HLRToShape
    from OCP.HLRAlgo import HLRAlgo_Projector
    from OCP.gp import gp_Ax2, gp_Pnt, gp_Dir
    algo = HLRBRep_Algo()
    algo.Add(shape.wrapped)
    algo.Projector(HLRAlgo_Projector(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(*view_dir), gp_Dir(*x_dir))))
    algo.Update()
    algo.Hide()
    h = HLRBRep_HLRToShape(algo)

    def lines(comp):
        if comp is None or comp.IsNull():
            return []
        out = []
        for e in cq.Shape.cast(comp).Edges():
            n = 2 if e.geomType() == "LINE" else max(6, int(e.Length() / 0.4))
            pts = [e.positionAt(i / (n - 1)) for i in range(n)]
            out.append([(p.x, p.y) for p in pts])
        return out
    vis = lines(h.VCompound()) + lines(h.OutLineVCompound()) + lines(h.Rg1LineVCompound())
    hid = lines(h.HCompound()) + lines(h.OutLineHCompound())
    return vis, hid


def section(shape, axis, value, to2d, clip=None):
    """Filled section of a shape cut by the plane axis = value, as matplotlib paths.
    clip = (x0, x1, y0, y1, z0, z1) keeps only that box of the shape, for close-up details."""
    v = shape.val() if isinstance(shape, cq.Workplane) else shape
    if clip is not None:
        x0, x1, y0, y1, z0, z1 = clip
        try:
            v = v.intersect(cq.Solid.makeBox(x1 - x0, y1 - y0, z1 - z0, pnt=cq.Vector(x0, y0, z0)))
        except Exception:
            return []
    bb = v.BoundingBox()
    lo = {"x": bb.xmin, "y": bb.ymin, "z": bb.zmin}[axis]
    hi = {"x": bb.xmax, "y": bb.ymax, "z": bb.zmax}[axis]
    if not (lo < value < hi):
        return []
    big = 1000.0
    dims = {"x": (big, 2 * big, 2 * big), "y": (2 * big, big, 2 * big), "z": (2 * big, 2 * big, big)}[axis]
    ctr = {"x": (value - big / 2, 0, 0), "y": (0, value - big / 2, 0), "z": (0, 0, value - big / 2)}[axis]
    half = cq.Solid.makeBox(*dims, pnt=cq.Vector(ctr[0] - dims[0] / 2, ctr[1] - dims[1] / 2, ctr[2] - dims[2] / 2))
    paths = []
    for s in (v.Solids() or [v]):
        try:
            cut = s.intersect(half)
        except Exception:
            continue
        for f in cut.Faces():
            c = f.Center()
            if abs({"x": c.x, "y": c.y, "z": c.z}[axis] - value) > 1e-4 or f.geomType() != "PLANE":
                continue
            verts, codes = [], []
            for w in [f.outerWire()] + f.innerWires():
                pts = []
                for e in w.Edges():
                    n = 2 if e.geomType() == "LINE" else max(6, int(e.Length() / 0.3))
                    ep = [e.positionAt(i / (n - 1)) for i in range(n)]
                    if pts and (ep[0] - pts[-1]).Length > (ep[-1] - pts[-1]).Length:
                        ep = ep[::-1]
                    pts.extend(ep)
                p2 = [to2d(p) for p in pts]
                verts += p2 + [p2[0]]
                codes += [MPath.MOVETO] + [MPath.LINETO] * (len(p2) - 1) + [MPath.CLOSEPOLY]
            paths.append(MPath(verts, codes))
    return paths


# --------------------------------------------------------------------------
# Drawing helpers
# --------------------------------------------------------------------------
def draw_view(ax, vis, hid, ox, oy, sx=1.0, lw=0.55):
    for pl in hid:
        ax.plot([ox + sx * x for x, _ in pl], [oy + y for _, y in pl], color=FAINT, lw=0.35, ls=(0, (2.2, 1.6)))
    for pl in vis:
        ax.plot([ox + sx * x for x, _ in pl], [oy + y for _, y in pl], color=INK, lw=lw, solid_capstyle="round")


def fill(ax, paths, color, hatch=None, ec=INK, lw=0.5, alpha=1.0, z=2):
    for p in paths:
        ax.add_patch(PathPatch(p, fc=color, ec=ec, lw=lw, hatch=hatch, alpha=alpha, zorder=z))


def dim(ax, p0, p1, off, text=None, side=1, fs=6.8, ext=True):
    """Linear dimension between p0 and p1, offset perpendicular by off."""
    (x0, y0), (x1, y1) = p0, p1
    dx, dy = x1 - x0, y1 - y0
    L = math.hypot(dx, dy)
    nx, ny = -dy / L * off, dx / L * off
    a, b = (x0 + nx, y0 + ny), (x1 + nx, y1 + ny)
    if ext:
        for (px, py), (qx, qy) in ((p0, a), (p1, b)):
            ux, uy = (qx - px), (qy - py)
            ul = math.hypot(ux, uy) or 1
            ax.plot([px + ux / ul * 0.8, qx + ux / ul * 1.2], [py + uy / ul * 0.8, qy + uy / ul * 1.2],
                    color=MUTED, lw=0.3)
    ax.annotate("", a, b, arrowprops=dict(arrowstyle="<|-|>", color=MUTED, lw=0.45, shrinkA=0, shrinkB=0,
                                         mutation_scale=5))
    t = text if text is not None else f"{L:.1f}".rstrip("0").rstrip(".")
    ang = math.degrees(math.atan2(dy, dx))
    if ang > 90 or ang < -90:
        ang += 180
    mx, my = (a[0] + b[0]) / 2, (a[1] + b[1]) / 2
    ax.text(mx + nx / abs(off) * 1.6 * side if off else mx, my + ny / abs(off) * 1.6 * side if off else my, t,
            ha="center", va="center", rotation=ang, fontsize=fs, color=INK,
            bbox=dict(fc=BG, ec="none", pad=0.4))


def note(ax, xy, xytext, text, fs=6.6, ha="left"):
    ax.annotate(text, xy, xytext, fontsize=fs, color=INK, ha=ha, va="center",
                arrowprops=dict(arrowstyle="-", color=MUTED, lw=0.4, shrinkA=1, shrinkB=0))


def label(ax, x, y, text, fs=8.5, weight="bold", color=INK, ha="left"):
    ax.text(x, y, text, fontsize=fs, fontweight=weight, color=color, ha=ha, va="bottom")


def sheet(w_mm, h_mm, title, sub):
    fig = plt.figure(figsize=(w_mm / 25.4 * 0.42, h_mm / 25.4 * 0.42), facecolor=BG)
    ax = fig.add_axes([0, 0, 1, 1])
    ax.set_xlim(0, w_mm)
    ax.set_ylim(0, h_mm)
    ax.set_aspect("equal")
    ax.axis("off")
    ax.text(8, h_mm - 9, title, fontsize=13, fontweight="bold", color=INK, va="top")
    ax.text(8, h_mm - 18, sub, fontsize=7.5, color=MUTED, va="top", linespacing=1.5)
    ax.text(w_mm - 8, 6, "True Horizon · cabin case v2 · battery layer · mm · CERN-OHL-S-2.0",
            fontsize=6.2, color=MUTED, ha="right")
    return fig, ax


def save(fig, out, name):
    fig.savefig(out / f"{name}.svg", facecolor=BG)
    fig.savefig(out / f"{name}.png", dpi=220, facecolor=BG)
    plt.close(fig)
    print("wrote", name)


# --------------------------------------------------------------------------
# Sheet 1: outside views
# --------------------------------------------------------------------------
def sheet_case(out, shell, cover):
    body = shell.union(cover).val()
    lx0, ly0, lx1, ly1 = C.LCD
    glass = C.box(lx0, ly0, lx1, ly1, C.Z_GLASS, C.Z_PCB_FRONT)
    front = shell.union(glass).val()
    fig, ax = sheet(560, 330, "Cabin case v2: outside",
                    "Third-angle views of the front shell and back cover, assembled. The power toggle is on the USB side,\n"
                    "the microSD pocket on the bottom edge, both antennas on the top edge.")
    X0, X1, Y0, Y1 = C.OUT_X0, C.OUT_X1, C.OUT_Y0, C.OUT_Y1
    ZG, ZB = C.Z_GLASS, C.Z_BACK
    # front view: 2D x = -board x, y = board y
    FX, FY = 370.0, 125.0
    vis, _ = hlr(front, (0, 0, -1), (-1, 0, 0))
    draw_view(ax, vis, [], FX, FY)
    ax.add_patch(plt.Rectangle((FX - lx1, FY + ly0), lx1 - lx0, ly1 - ly0, fc="#1d2228", ec="none", alpha=0.08))
    label(ax, FX - X1, FY + Y1 + 5, "FRONT")
    dim(ax, (FX - X1, FY + Y0), (FX - X0, FY + Y0), -8, f"{X1 - X0:.1f}")
    dim(ax, (FX - X1 - C.TOG_BOSS_OUT, FY + Y0), (FX - X0, FY + Y0), -16,
        f"{X1 - X0 + C.TOG_BOSS_OUT:.1f} over the toggle boss")
    dim(ax, (FX - X0, FY + Y0), (FX - X0, FY + Y1), -8, f"{Y1 - Y0:.1f}")
    g = C.LCD_GAP
    dim(ax, (FX - lx1 - g, FY + ly1 - 6), (FX - lx0 + g, FY + ly1 - 6), 0.01, f"glass window {lx1 - lx0 + 2 * g:.1f}",
        ext=False)
    ax.text(FX - (lx0 + lx1) / 2, FY + (ly0 + ly1) / 2, "glass flush with the front, 0.3 mm gap round it",
            fontsize=6.2, color=MUTED, ha="center", va="center")

    # USB side (+x), left of the front view: 2D x = -z, y = board y
    SX = FX - X1 - 75.0
    vis, _ = hlr(body, (1, 0, 0), (0, 0, -1))
    draw_view(ax, vis, [], SX, FY)
    label(ax, SX - ZB, FY + Y1 + 5, "USB SIDE")
    dim(ax, (SX - ZB, FY + Y0), (SX - ZG, FY + Y0), -8, f"{ZB - ZG:.1f} glass to back")
    tx = 14.0
    for i, y in enumerate(sorted(C.USB_Y)):
        note(ax, (SX - C.USB_Z, FY + y), (tx, FY + 14 + i * 9),
             f"USB-C: {C.USB_HOLE[0]:.1f} × {C.USB_HOLE[1]:.1f} hole, {C.USB_POCKET[0]:.1f} × {C.USB_POCKET[1]:.1f} pocket",
             fs=6)
    note(ax, (SX - C.TOG_Z, FY + C.TOG_Y), (tx, FY + C.TOG_Y + 12),
         "toggle, 5 mm guard boss; lever up = ON", fs=6)
    dim(ax, (SX - C.TOG_Z, FY + Y0), (SX - C.TOG_Z, FY + C.TOG_Y), 0.01, f"{C.TOG_Y - Y0:.1f}", ext=False)
    dim(ax, (SX - C.TOG_Z, FY + Y1), (SX - ZG, FY + Y1), -6, f"{C.TOG_Z - ZG:.1f}")

    # top edge (+y), above the front view: 2D x = -board x, y = z
    TY = FY + Y1 + 26.0 - ZG
    vis, _ = hlr(body, (0, 1, 0), (-1, 0, 0))
    draw_view(ax, vis, [], FX, TY)
    label(ax, FX - X1 - 45, TY + 12, "TOP EDGE")
    note(ax, (FX - C.GPS_SMA_X, TY + C.SMA_Z), (FX - C.GPS_SMA_X + 14, TY + ZB + 7), "GPS SMA, board edge flush", fs=6)
    note(ax, (FX - C.ADSB_SMA_X, TY + C.SMA_Z), (FX - C.ADSB_SMA_X - 8, TY + ZB + 7),
         f"ADS-B bulkhead, Ø{C.BULKHEAD_D} hole", fs=6, ha="right")
    dim(ax, (FX - C.ADSB_SMA_X, TY + ZG), (FX - C.GPS_SMA_X, TY + ZG), -6, f"{C.ADSB_SMA_X - C.GPS_SMA_X:.1f} between antennas")
    dim(ax, (FX - X0, TY + ZG), (FX - X0, TY + C.SMA_Z), -8, f"{C.SMA_Z - ZG:.1f}")

    # bottom edge (-y), below the front view: 2D x = -board x, y = -z
    BY = FY + Y0 - 30.0 + ZG
    vis, _ = hlr(body, (0, -1, 0), (-1, 0, 0))
    draw_view(ax, vis, [], FX, BY)
    label(ax, FX - X1 - 38, BY - ZB + 2, "BOTTOM EDGE")
    note(ax, (FX - C.SD_X, BY - C.SD_Z), (FX + 14, BY - 4), "microSD slot and thumb pocket", fs=6)
    note(ax, (FX - C.SD_X, BY - 22), (FX + 14, BY - 14), "pad over the inside card groove", fs=6)
    dim(ax, (FX - C.SD_X, BY - ZB), (FX - X0, BY - ZB), -6, f"{C.SD_X - X0:.1f}")

    # rear (+z), right of the front view: 2D x = board x, y = board y
    RX = FX + 30.0 - X0
    vis, _ = hlr(cover.val(), (0, 0, 1), (1, 0, 0))
    draw_view(ax, vis, [], RX, FY)
    label(ax, RX + X0, FY + Y1 + 5, "BACK")
    (ax_, ay_), (bx_, by_) = C.AMPS[0], C.AMPS[3]
    dim(ax, (RX + ax_, FY + ay_), (RX + bx_, FY + ay_), -4.5, f"AMPS {bx_ - ax_:.1f}")
    dim(ax, (RX + bx_, FY + ay_), (RX + bx_, FY + by_), -7, f"{by_ - ay_:.1f}")
    dim(ax, (RX + C.PANEL_HOLES[0][0], FY + Y0), (RX + C.PANEL_HOLES[1][0], FY + Y0), -8,
        f"cover screws, M3 × 8, on {C.PANEL_HOLES[1][0] - C.PANEL_HOLES[0][0]:.1f}")
    dim(ax, (RX + C.PANEL_HOLES[1][0], FY + C.PANEL_HOLES[1][1]), (RX + C.PANEL_HOLES[3][0], FY + C.PANEL_HOLES[3][1]),
        -10, f"{C.PANEL_HOLES[2][1] - C.PANEL_HOLES[0][1]:.1f}")
    for (x, y) in C.HOLD_PADS:
        ax.add_patch(plt.Circle((RX + x, FY + y), 5.0, fc="none", ec=MUTED, lw=0.4, ls=(0, (2, 1.5))))
    note(ax, (RX + C.HOLD_PADS[0][0] - 4, FY + C.HOLD_PADS[0][1] - 3), (RX + 10, FY + Y0 - 26),
         "dashed: battery hold-down posts, inside", fs=6)
    note(ax, (RX + C.BMP_PORT[0], FY + C.BMP_PORT[1] - 7), (RX + 10, FY + Y0 - 33), "barometer vents", fs=6)
    save(fig, out, "1-case")


# --------------------------------------------------------------------------
# Sheet 2: section through the toggle
# --------------------------------------------------------------------------
STACK_COLOURS = {
    "front_shell": ("#3a4048", "////"), "back_cover": ("#e07a3f", "\\\\\\\\"), "battery_tray": ("#59616b", "xxxx"),
    "battery": ("#c9ccd0", None), "battery_pcm": ("#d39a3b", None), "foam": ("#2b2b2b", None),
    "panel_glass": ("#111418", None), "panel_pcb": ("#2f8a4c", None), "panel_parts": ("#9aa0a6", None),
    "gps_pcb": ("#c0392b", None), "gps_parts": ("#9aa0a6", None), "gps_sma": ("#d4a63a", None),
    "adsb_pcb": ("#30302a", None), "adsb_parts": ("#9aa0a6", None), "breakouts": ("#26304a", None),
    "toggle_body": ("#202020", None), "toggle_bushing": ("#9aa0a6", None), "toggle_nut": ("#b8bcc0", None),
    "toggle_lever": ("#b8bcc0", None), "toggle_lugs": ("#c9a24a", None), "standoffs": ("#c9a24a", None),
    "sd_card": ("#202020", None), "coax": ("#202020", None),
}


def sheet_section(out, P):
    y_cut = 61.0
    fig, ax = sheet(420, 185, "Section A–A, through the power toggle (board y = 61)",
                    "Looking down from the top edge: glass at the bottom, back cover at the top.\n"
                    "Every layer is the model's own geometry, cut.")
    OX, OY = 330.0, 72.0                       # 2D x = OX - board x, y = OY + z
    to2d = lambda p: (OX - p.x, OY + p.z)
    for name, (shapes, _) in P.items():
        if name not in STACK_COLOURS:
            continue
        col, hatch = STACK_COLOURS[name]
        for s in shapes:
            ps = section(s, "y", y_cut, to2d)
            fill(ax, ps, col, hatch=hatch, ec=INK if hatch else "#00000055", lw=0.4 if hatch else 0.25,
                 z=3 if hatch else 2)
    # level ladder on the left
    lv = [(C.Z_GLASS, "glass, flush with the front"), (0.0, "back of the panel board"),
          (C.TRAY_Z0, f"tray underside ({C.STANDOFF_A:.0f} mm standoff)"), (C.TRAY_Z1, f"tray top, cell rests here"),
          (C.TRAY_Z1 + C.BAT_T, f"top of a {C.BAT_T:.0f} mm cell (bay takes {C.BAY_H})"),
          (C.Z_COVER - C.ADSB_STANDOFF - 1.6 - 3.2, "lowest module part"),
          (C.Z_COVER, "cover inside face"), (C.Z_BACK, "back face")]
    xl = OX - C.OUT_X1 - 24
    yt = -1e9
    for i, (z, t) in enumerate(sorted(lv)):
        yt = max(z, yt + 5.6)                      # keep labels apart where levels are close
        ax.plot([xl + 6, OX - C.OUT_X1 - C.TOG_BOSS_OUT - 2], [OY + z, OY + z], color=FAINT, lw=0.35,
                ls=(0, (1.5, 1.2)))
        ax.plot([xl, xl + 6], [OY + yt, OY + z], color=FAINT, lw=0.35)
        ax.text(xl - 1.5, OY + yt, f"{z:+.1f}  {t}", fontsize=6.2, ha="right", va="center", color=INK)
    dim(ax, (OX - C.OUT_X0 + 8, OY + C.Z_GLASS), (OX - C.OUT_X0 + 8, OY + C.Z_BACK), -4, f"{C.Z_BACK - C.Z_GLASS:.1f}")
    zb0 = C.TRAY_Z1 + C.BAT_T
    zm = C.Z_COVER - C.ADSB_STANDOFF - 1.6 - 3.2
    dim(ax, (OX - 70, OY + zb0), (OX - 70, OY + zm), 0.01, "", ext=False)
    note(ax, (OX - 70, OY + (zb0 + zm) / 2), (OX - 60, OY + C.Z_BACK + 13),
         f"wiring layer, {zm - zb0:.1f} mm: the leads cross the cell here", fs=6.2)
    note(ax, (OX - 66, OY + C.HOLD_Z + 1), (OX - 84, OY + C.Z_BACK + 13), "hold-down post and 3 mm foam", fs=6.2, ha="right")
    note(ax, (OX - C.OUT_X1 - 2, OY + C.TOG_Z), (OX - C.OUT_X1 - 2, OY - 18),
         "toggle in its guard boss", fs=6.2)
    # legend
    lx, ly = 12, 26
    for i, (nm, t) in enumerate([("front_shell", "front shell, printed"), ("battery_tray", "battery tray, printed"),
                                 ("back_cover", "back cover, printed"), ("battery", "10,000 mAh cell"),
                                 ("panel_pcb", "CrowPanel board"), ("gps_pcb", "GPS (NEO-F10N)"),
                                 ("adsb_pcb", "ADS-B (1090U)")]):
        col, hatch = STACK_COLOURS[nm]
        x = lx + (i % 4) * 84
        y = ly - (i // 4) * 8
        ax.add_patch(plt.Rectangle((x, y), 7, 4.5, fc=col, ec=INK, lw=0.3, hatch=hatch))
        ax.text(x + 9, y + 2.2, t, fontsize=6.2, va="center", color=INK)
    save(fig, out, "2-section")


# --------------------------------------------------------------------------
# Sheet 3: details
# --------------------------------------------------------------------------
def sheet_details(out, P, tray):
    fig, ax = sheet(420, 330, "Details: toggle boss, microSD groove, battery tray",
                    "Toggle and microSD close-ups at 2:1, cut through the part. Tray plan at 1:1, seen from the back.")
    S = 2.0
    # --- toggle: section at y = TOG_Y, x-z plane, 2:1. 2D x = board z, y = board x (wall vertical)
    TX, TY = 62.0, 216.0
    x_ref, z_ref = C.IN_X1, C.TOG_Z
    to2d = lambda p: (TX + S * (p.z - z_ref), TY + S * (p.x - x_ref))
    clip = (C.IN_X1 - 20, C.OUT_X1 + C.TOG_BOSS_OUT + 1, -50, 150, C.TOG_Z - 11, C.TOG_Z + 11)
    for s_ in P["front_shell"][0]:
        fill(ax, section(s_, "y", C.TOG_Y + 0.001, to2d, clip), STACK_COLOURS["front_shell"][0], hatch="////",
             ec=INK, lw=0.35)
    for name in ("toggle_body", "toggle_bushing", "toggle_nut", "toggle_lever", "toggle_lugs"):
        col, hatch = STACK_COLOURS[name]
        for s_ in P[name][0]:
            fill(ax, section(s_, "y", C.TOG_Y + 0.001, to2d), col, hatch=hatch, ec=INK, lw=0.35)
    label(ax, 14, TY + 62, "TOGGLE, SECTION AT ITS AXIS (2:1)")
    zr = lambda z: TX + S * (z - z_ref)
    xr = lambda x: TY + S * (x - x_ref)
    dim(ax, (zr(C.TOG_Z + 11), xr(C.IN_X1)), (zr(C.TOG_Z + 11), xr(C.IN_X1 + C.TOG_WEB)), -5,
        f"web {C.TOG_WEB}", fs=6)
    dim(ax, (zr(C.TOG_Z - C.TOG_POCKET_D / 2), xr(C.OUT_X1 + C.TOG_BOSS_OUT)),
        (zr(C.TOG_Z + C.TOG_POCKET_D / 2), xr(C.OUT_X1 + C.TOG_BOSS_OUT)), 6, f"pocket Ø{C.TOG_POCKET_D}", fs=6)
    dim(ax, (zr(C.TOG_Z - 11), xr(C.OUT_X1)), (zr(C.TOG_Z - 11), xr(C.OUT_X1 + C.TOG_BOSS_OUT)), 5,
        f"boss {C.TOG_BOSS_OUT:.0f}", fs=6)
    dim(ax, (zr(C.TOG_Z - 11), xr(C.IN_X1 + C.TOG_WEB)), (zr(C.TOG_Z - 11), xr(C.OUT_X1 + C.TOG_BOSS_OUT)), 14,
        f"depth {C.OUT_X1 + C.TOG_BOSS_OUT - C.IN_X1 - C.TOG_WEB:.1f}", fs=6)
    nx = zr(C.TOG_Z) + 44
    note(ax, (zr(C.TOG_Z + 2.5), xr(C.IN_X1 + 2.4)), (nx, xr(C.IN_X1 + 6)), "washer and outer nut", fs=6)
    note(ax, (zr(C.TOG_Z + 1.2), xr(C.IN_X1 + 0.6)), (nx, xr(C.IN_X1 + 1)),
         f"hole Ø{C.TOG_HOLE}: Ø4.8 + 0.2 for print shrink", fs=6)
    note(ax, (zr(C.TOG_Z + 2), xr(C.IN_X1 - 0.8)), (nx, xr(C.IN_X1 - 5)), "inner nut, then the body", fs=6)
    ax.text(zr(C.TOG_Z), xr(C.IN_X1 - 19), "inside", fontsize=6, color=MUTED, ha="center", va="top")
    ax.text(zr(C.TOG_Z), xr(C.OUT_X1 + 18), "outside", fontsize=6, color=MUTED, ha="center")
    ax.text(14, TY - 50, f"The switch's thread takes a panel of 1.5 mm at most, so the wall\n"
            f"is thinned to a {C.TOG_WEB} mm web here. The boss round it shields the\n"
            "lever's base from knocks and prints without support (teardrop).",
            fontsize=6, color=MUTED, va="top", linespacing=1.45)

    # --- microSD: section at x = SD_X, y-z plane, 2:1. 2D x = board y (outside left), y = board z
    MX, MY = 268.0, 212.0
    y_ref = C.IN_Y0
    to2d = lambda p: (MX + S * (p.y - y_ref), MY + S * p.z)
    clip = (-100, 300, C.OUT_Y0 - C.SD_PAD_T - 1, C.IN_Y0 + 18, C.Z_GLASS - 0.5, C.SD_Z + 27)
    for s_ in P["front_shell"][0]:
        fill(ax, section(s_, "x", C.SD_X + 0.001, to2d, clip), STACK_COLOURS["front_shell"][0], hatch="////",
             ec=INK, lw=0.35)
    for s_ in P["panel_pcb"][0]:
        fill(ax, section(s_, "x", C.SD_X + 0.001, to2d, clip), STACK_COLOURS["panel_pcb"][0], ec=INK, lw=0.25)
    for s_ in P["panel_glass"][0]:
        fill(ax, section(s_, "x", C.SD_X + 0.001, to2d, clip), STACK_COLOURS["panel_glass"][0], ec=INK, lw=0.25)
    for s_ in P["sd_card"][0]:
        fill(ax, section(s_, "x", C.SD_X + 0.001, to2d), "#202020", ec=INK, lw=0.25)
        for dz in (10.0, 20.0):
            fill(ax, section(s_.translate(cq.Vector(0, 0, dz)), "x", C.SD_X + 0.001, to2d), "none", ec=ACCENT,
                 lw=0.45, z=4)
    label(ax, 214, TY + 62, "microSD, SECTION AT THE CARD (2:1)")
    yr = lambda y: MX + S * (y - y_ref)
    zr2 = lambda z: MY + S * z
    dim(ax, (yr(C.SD_GROOVE_Y), zr2(C.SD_Z + 27)), (yr(C.IN_Y0), zr2(C.SD_Z + 27)), 5,
        f"groove {C.IN_Y0 - C.SD_GROOVE_Y:.2f}", fs=6)
    note(ax, (yr((C.OUT_Y0 - C.SD_PAD_T + C.SD_GROOVE_Y) / 2), zr2(C.SD_Z + 8)), (yr(C.OUT_Y0) - 14, zr2(C.SD_Z + 8)),
         f"wall {C.SD_GROOVE_Y - C.OUT_Y0 + C.SD_PAD_T:.2f} behind the groove", fs=6, ha="right")
    nx = yr(C.IN_Y0 + 18) + 10
    note(ax, (yr(C.SD_FRONT - C.SD_OUT + 4), zr2(C.SD_Z + 20.5)), (nx, zr2(C.SD_Z + 22)),
         "card on its way in, as the panel drops in:", fs=6)
    ax.text(nx, zr2(C.SD_Z + 22) - 5, "its end rides the groove, never the wall", fontsize=6, color=INK, va="center")
    note(ax, (yr(C.SD_FRONT - C.SD_OUT + 4), zr2(C.SD_Z + 0.3)), (nx, zr2(C.SD_Z + 4)),
         f"card home, {C.SD_OUT} mm out of its socket", fs=6)
    note(ax, (yr(C.IN_Y0 + 10), zr2(0.8)), (nx, zr2(-3)), "panel board", fs=6)
    note(ax, (yr(C.OUT_Y0 - C.SD_PAD_T / 2), zr2(C.SD_Z + 14)), (yr(C.OUT_Y0) - 14, zr2(C.SD_Z + 20)),
         "pad outside", fs=6, ha="right")
    ax.text(214, TY - 50, f"SD_OUT = {C.SD_OUT} mm is assumed: measure your card in its socket and\n"
            "set it in params.py before printing.", fontsize=6, color=MUTED, va="top", linespacing=1.45)

    # --- tray plan, 1:1, seen from the back (2D x = board x, y = board y)
    PX, PY = 150.0, 30.0
    vis, hid = hlr(tray.val(), (0, 0, 1), (1, 0, 0))
    draw_view(ax, vis, [], PX, PY)
    label(ax, 14, PY + 100, "BATTERY TRAY, FROM THE BACK (1:1)")
    dim(ax, (PX + C.BAY_X0, PY + C.BAY_Y1 + C.RIB_T), (PX + C.BAY_X1, PY + C.BAY_Y1 + C.RIB_T), 7,
        f"bay {C.BAY_L:.0f}", fs=6)
    dim(ax, (PX + C.BAY_X0 + 30, PY + C.BAY_Y0), (PX + C.BAY_X0 + 30, PY + C.BAY_Y1), 0.01, f"{C.BAY_W}", fs=6, ext=False)
    dim(ax, (PX + C.PANEL_HOLES[0][0], PY + C.IN_Y0), (PX + C.PANEL_HOLES[1][0], PY + C.IN_Y0), -7,
        f"holes Ø3.3 on {C.PANEL_HOLES[1][0] - C.PANEL_HOLES[0][0]:.1f}", fs=6)
    dim(ax, (PX + C.IN_X1, PY + C.PANEL_HOLES[0][1]), (PX + C.IN_X1, PY + C.PANEL_HOLES[2][1]), -7,
        f"{C.PANEL_HOLES[2][1] - C.PANEL_HOLES[0][1]:.1f}", fs=6)
    note(ax, (PX + (C.J3_CUT[0] + C.J3_CUT[1]) / 2, PY + 16), (PX + 148, PY + 40),
         "opening over the BAT socket:", fs=6)
    ax.text(PX + 148, PY + 35, "room for the plug and the cell lead", fontsize=6, color=INK, va="center")
    note(ax, (PX + 55, PY + 8.5), (PX - 8, PY + 14), "gap for the J7 leads", fs=6, ha="right")
    note(ax, (PX + 21, PY + 71), (PX - 8, PY + 76), "gaps for the UART1 and I2C1 plugs", fs=6, ha="right")
    ax.text(14, PY + 64, f"2.0 mm plate with {C.RIB_H:.0f} mm stops round the cell.\n"
            "It sits on the four 6 mm standoffs; the\n25 mm standoffs screw on top of it.\n"
            "Bond the cell to it with two strips of\nfoam tape; the cover's posts hold it down.",
            fontsize=6, color=MUTED, va="top", linespacing=1.45)
    save(fig, out, "3-details")


# --------------------------------------------------------------------------
# Sheet 4: wiring
# --------------------------------------------------------------------------
WIRE = {"red": "#c0392b", "black": "#1d2228", "green": "#2e8b3d", "blue": "#2457c5", "orange": "#e67e22",
        "yellow": "#d4ac0d", "white": "#9aa3ad"}


def sheet_wiring(out):
    fig, ax = sheet(400, 350, "Wiring",
                    "Every lead in the case; wire colours match the model. Solder the leads to the module pads:\n"
                    "only J7, UART1, I2C1 and BAT keep plugs.")

    def block(x, y0, y1, title, sub=None):
        ax.add_patch(FancyBboxPatch((x, y0), 110, y1 - y0, boxstyle="round,pad=0,rounding_size=2.5",
                                    fc="#ffffff", ec=INK, lw=0.7))
        ax.text(x + 3, y1 - 3, title, fontsize=7.6, fontweight="bold", va="top", color=INK)
        if sub:
            ax.text(x + 3, y1 - 9.5, sub, fontsize=5.9, va="top", color=MUTED)

    def pin(x, y, text, side):
        ax.add_patch(plt.Circle((x, y), 0.9, fc=BG, ec=INK, lw=0.5, zorder=5))
        ax.text(x + (2.6 if side == "r" else -2.6), y, text, fontsize=6.2, va="center",
                ha="left" if side == "r" else "right", color=INK, zorder=5)

    def run(p0, p1, col, xm):
        (x0, y0), (x1, y1) = p0, p1
        ax.plot([x0, xm, xm, x1], [y0, y0, y1, y1], color=WIRE[col], lw=1.25, solid_capstyle="round",
                solid_joinstyle="round", zorder=4)

    # Panel, its connectors down the right edge
    PX = 135.0
    ax.add_patch(FancyBboxPatch((20, 100), PX - 20, 200, boxstyle="round,pad=0,rounding_size=2.5",
                                fc="#ffffff", ec=INK, lw=0.7))
    ax.text(23, 297, "CrowPanel Advanced 5-inch", fontsize=7.6, fontweight="bold", va="top", color=INK)
    ax.text(23, 290.5, "seen from the back, connectors by name", fontsize=5.9, va="top", color=MUTED)

    def group(title, y, pins):
        ax.text(PX - 3, y, title, fontsize=6.2, color=MUTED, ha="right", va="center", style="italic")
        out_ = {}
        for i, (k, t) in enumerate(pins):
            out_[k] = y - 6.0 - 6.0 * i
            pin(PX, out_[k], t, "l")
        return out_
    j7 = group("J7, top row (nearer the screen's middle)", 280,
               [(1, "1  5 V"), (2, "2  5 V"), (3, "3  IO29, panel RX"), (4, "4  IO30, panel RX"),
                (5, "5  IO31, panel TX"), (6, "6  IO32, panel TX"), (7, "7  GND"), (8, "8  GND")])
    u1 = group("UART1, its selector slid to UART1", 223, [("3V3", "3V3"), ("GND", "GND"), ("TX1", "TX1"), ("RX1", "RX1")])
    i2 = group("I2C1", 190, [("3V3", "3V3"), ("GND", "GND"), ("SDA", "SDA"), ("SCL", "SCL")])
    sw = group("SW1, the board's own switch: slide it to OFF", 157, [("g", "pad 5, Q5 gate"), ("0", "pad 6, GND")])
    bt = group("BAT, JST PH 2.0, pin 1 is +", 136, [("+", "+"), ("-", "−")])

    # Modules, their pins down the left edge
    MX = 270.0

    def module(top, title, sub, pins):
        y0 = top - 15 - 6.0 * len(pins)
        block(MX, y0, top, title, sub)
        out_ = {}
        for i, (k, t) in enumerate(pins):
            out_[k] = top - 17 - 6.0 * i
            pin(MX, out_[k], t, "r")
        return out_
    gps = module(300, "SparkFun NEO-F10N, GPS", "cut its USB-TX and USB-RX jumpers first",
                 [("5V", "5V"), ("TX", "TX"), ("RX", "RX"), ("GND", "GND")])
    ads = module(253, "ADSBee 1090U, ADS-B", "firmware for it not written yet",
                 [("5V", "5V IN"), ("TX", "TX"), ("RX", "RX"), ("GND", "GND")])
    bno = module(206, "Adafruit BNO085, attitude", "UART mode: jumper 3Vo to P1, leave P0 open",
                 [("VIN", "VIN"), ("GND", "GND"), ("SDA", "SDA, its UART TX"), ("SCL", "SCL, its UART RX")])
    bmp = module(159, "Adafruit BMP580, cabin pressure", "I²C address 0x47 or 0x46",
                 [("VIN", "VIN"), ("GND", "GND"), ("SDA", "SDA"), ("SCL", "SCL")])
    tog = module(112, "Power toggle", "4.8 mm hole; lever up = ON",
                 [("c", "middle lug"), ("off", "lug on the OFF side (lower)")])
    cel = module(77, "1S LiPo, 10,000 mAh, protected", "100 × 60 × 12 mm at most; PH 2.0 plug",
                 [("+", "+  red"), ("-", "−  black")])

    R = [(j7[1], gps["5V"], "red", 150), (j7[3], gps["TX"], "green", 156), (j7[5], gps["RX"], "blue", 162),
         (j7[8], gps["GND"], "black", 168),
         (j7[2], ads["5V"], "orange", 186), (j7[4], ads["TX"], "yellow", 192), (j7[6], ads["RX"], "white", 198),
         (j7[7], ads["GND"], "black", 204),
         (u1["3V3"], bno["VIN"], "red", 220), (u1["GND"], bno["GND"], "black", 226),
         (u1["RX1"], bno["SDA"], "yellow", 238), (u1["TX1"], bno["SCL"], "white", 232),
         (i2["3V3"], bmp["VIN"], "red", 150), (i2["GND"], bmp["GND"], "black", 156),
         (i2["SDA"], bmp["SDA"], "yellow", 162), (i2["SCL"], bmp["SCL"], "white", 168),
         (sw["g"], tog["c"], "yellow", 186), (sw["0"], tog["off"], "black", 192),
         (bt["+"], cel["+"], "red", 220), (bt["-"], cel["-"], "black", 226)]
    for p0, p1, col, xm in R:
        run((PX, p0), (MX, p1), col, xm)

    notes = [
        "Leads: 26 AWG silicone, about 15 cm, laid over the cell in the wiring layer and tied to the two hold-down posts.",
        "J7: one 2 × 8 DuPont housing grips better than eight singles; a dab of hot glue keeps it seated in vibration.",
        "UART1 and I2C1: the panel's own HY2.0 cables, DuPont ends cut off, soldered to the breakouts.",
        "Toggle: it closes the middle lug to the lug away from the lever. Check with a meter that it is closed at ON.",
        "Battery: check the plug's polarity with a meter before it goes in. Nothing on the board protects against a reversed cell.",
        "Twist the cell's two leads together and keep them along the bottom edge, away from the BNO085's compass.",
    ]
    for i, t in enumerate(notes):
        ax.text(20, 42 - i * 5.6, "•  " + t, fontsize=6.4, color=INK, va="center")
    save(fig, out, "4-wiring")


if __name__ == "__main__":
    import assembly as A
    crow = sys.argv[1]
    out = Path(sys.argv[2]) if len(sys.argv) > 2 else HERE / "drawings"
    out.mkdir(parents=True, exist_ok=True)
    only = set(sys.argv[3].split(",")) if len(sys.argv) > 3 else {"1", "2", "3", "4"}
    shell, cover, tray = C.front_shell(), C.back_cover(), C.battery_tray()
    if "4" in only:
        sheet_wiring(out)
    if "1" in only:
        sheet_case(out, shell, cover)
    if only & {"2", "3"}:
        P = A.build_parts(crow, "-")
        if "2" in only:
            sheet_section(out, P)
        if "3" in only:
            sheet_details(out, P, tray)
