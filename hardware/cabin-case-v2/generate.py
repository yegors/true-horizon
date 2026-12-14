"""The v2 cabin case as SolidCraft designs.

Builds the same two parts as case_v2.py (the CadQuery model) with SolidCraft
command scripts, through the sc.py wrapper beside it.

Run on the machine with SolidCraft:
    python generate.py              writes Front-shell.sc, Back-cover.sc and their STLs here
    python generate.py --mcp        the same through SolidCraft's MCP server (headless; --connect=127.0.0.1:PORT
                                    builds it in the running app instead), with screenshots in build/
    python generate.py --script     only writes the command scripts to build/ (no SolidCraft needed)

Differences from the CadQuery model: rounded corners are drawn as polylines
(16 segments a quarter) and the wordmark is in Arial (an installed font: SolidCraft's built-in one has no bold).
"""
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from sc import Script  # noqa: E402
from params import *  # noqa: E402,F401,F403
import params as P  # noqa: E402

SEG = 16


def rrect_pts(x0, y0, x1, y1, r, n=SEG):
    if r <= 0:
        return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    pts = []
    for cx, cy, a0 in ((x1 - r, y0 + r, -90), (x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180)):
        for i in range(n + 1):
            a = math.radians(a0 + 90 * i / n)
            pts.append((round(cx + r * math.cos(a), 4), round(cy + r * math.sin(a), 4)))
    return pts


def stadium_pts(cx, cy, length, width, along_y=True, n=SEG):
    """Slot outline in the XY plane: `length` overall, `width` across, ends fully round."""
    r = width / 2
    h = length / 2 - r
    pts = []
    if along_y:
        for i in range(2 * n + 1):
            a = math.radians(180 * i / (2 * n))
            pts.append((cx + r * math.cos(a), cy + h + r * math.sin(a)))
        for i in range(2 * n + 1):
            a = math.radians(180 + 180 * i / (2 * n))
            pts.append((cx + r * math.cos(a), cy - h + r * math.sin(a)))
    else:
        for i in range(2 * n + 1):
            a = math.radians(-90 + 180 * i / (2 * n))
            pts.append((cx + h + r * math.cos(a), cy + r * math.sin(a)))
        for i in range(2 * n + 1):
            a = math.radians(90 + 180 * i / (2 * n))
            pts.append((cx - h + r * math.cos(a), cy + r * math.sin(a)))
    return [(round(x, 4), round(y, 4)) for x, y in pts]


class Case(Script):
    """Script with the few shapes this case needs, built from SolidCraft primitives."""

    def prism(self, name, pts, z0, z1, op="new_body", targets=None):
        """Polygon in XY at height z1, extruded down to z0."""
        self.extrude(self.poly_sketch(z1, pts), name, round(z1 - z0, 4), op=op, targets=targets)

    def rbox(self, name, x0, y0, x1, y1, z0, z1, r, op="new_body", targets=None):
        self.prism(name, rrect_pts(x0, y0, x1, y1, r), z0, z1, op=op, targets=targets)

    def chamfer_band(self, name, x0, y0, x1, y1, r, z_small, z_big, c):
        """Loft from the outline inset by c (at z_small) to the full outline (at z_big): a 45-degree chamfer."""
        a = self.poly_sketch(z_small, rrect_pts(x0 + c, y0 + c, x1 - c, y1 - c, r - c))
        b = self.poly_sketch(z_big, rrect_pts(x0, y0, x1, y1, r))
        self.loftn([a, b], name, op="join")

    def slot_x(self, name, x0, x1, yc, zc, w, h, op="cut"):
        """Stadium hole along X: w across (Y), h high (Z), ends round in Y."""
        r = min(w, h) / 2
        if w >= h:
            self.box(name, x0, yc - w / 2 + r, zc - h / 2, x1, yc + w / 2 - r, zc + h / 2, op=op)
            for s in (-1, 1):
                self.cyl(name, yc + s * (w / 2 - r), zc, x0, x1, 2 * r, op=op, axis="X")
        else:
            self.box(name, x0, yc - w / 2, zc - h / 2 + r, x1, yc + w / 2, zc + h / 2 - r, op=op)
            for s in (-1, 1):
                self.cyl(name, yc, zc + s * (h / 2 - r), x0, x1, 2 * r, op=op, axis="X")

    def slot_y(self, name, y0, y1, xc, zc, w, h, op="cut"):
        """Stadium hole along Y: w across (X), h high (Z)."""
        r = min(w, h) / 2
        if w >= h:
            self.box(name, xc - w / 2 + r, y0, zc - h / 2, xc + w / 2 - r, y1, zc + h / 2, op=op)
            for s in (-1, 1):
                self.cyl(name, xc + s * (w / 2 - r), zc, y0, y1, 2 * r, op=op, axis="Y")
        else:
            self.box(name, xc - w / 2, y0, zc - h / 2 + r, xc + w / 2, y1, zc + h / 2 - r, op=op)
            for s in (-1, 1):
                self.cyl(name, xc, zc + s * (h / 2 - r), y0, y1, 2 * r, op=op, axis="Y")

    def rounded_box_x(self, name, x0, x1, y0, y1, z0, z1, r, op="cut"):
        """Box through a wall along X with its four edges along X rounded."""
        self.box(name, x0, y0 + r, z0, x1, y1 - r, z1, op=op)
        self.box(name, x0, y0, z0 + r, x1, y1, z1 - r, op=op)
        for yy in (y0 + r, y1 - r):
            for zz in (z0 + r, z1 - r):
                self.cyl(name, yy, zz, x0, x1, 2 * r, op=op, axis="X")

    def rounded_box_y(self, name, y0, y1, x0, x1, z0, z1, r, op="cut"):
        self.box(name, x0 + r, y0, z0, x1 - r, y1, z1, op=op)
        self.box(name, x0, y0, z0 + r, x1, y1, z1 - r, op=op)
        for xx in (x0 + r, x1 - r):
            for zz in (z0 + r, z1 - r):
                self.cyl(name, xx, zz, y0, y1, 2 * r, op=op, axis="Y")


# --------------------------------------------------------------------------
def front_shell(s: Case, name="Shell"):
    c = 1.0
    s.rbox(name, OUT_X0, OUT_Y0, OUT_X1, OUT_Y1, Z_GLASS + c, Z_COVER, R_OUT)
    s.chamfer_band(name, OUT_X0, OUT_Y0, OUT_X1, OUT_Y1, R_OUT, Z_GLASS, Z_GLASS + c, c)

    # board pocket and glass window
    s.rbox(name, IN_X0, IN_Y0, IN_X1, IN_Y1, Z_PCB_FRONT, Z_COVER + 1, PCB_R + 0.4, op="cut")
    g = LCD_GAP
    s.rbox(name, LCD[0] - g, LCD[1] - g, LCD[2] + g, LCD[3] + g, Z_GLASS - 1, Z_PCB_FRONT + 0.01, 0.6, op="cut")
    s.rbox(name, LCD[0] - g - 0.4, LCD[1] - g - 0.4, LCD[2] + g + 0.4, LCD[3] + g + 0.4,
           Z_GLASS - 1, Z_GLASS + 0.4, 1.0, op="cut")

    for (x, y) in PANEL_HOLES:
        s.cyl(name, x, y, Z_GLASS + 1.0, Z_PCB_FRONT + 0.01, 2.55, op="cut")

    for y in USB_Y:
        s.slot_x(name, IN_X1 + USB_WEB, OUT_X1 + 1, y, USB_Z, *USB_POCKET)
        s.slot_x(name, IN_X1 - 0.5, OUT_X1 + 1, y, USB_Z, *USB_HOLE)
    s.rounded_box_x(name, IN_X1 - 0.5, OUT_X1 + 1, SWITCH_Y[0], SWITCH_Y[1], SWITCH_Z[0], SWITCH_Z[1], 1.2)

    s.slot_y(name, OUT_Y0 - 1, IN_Y0 - 0.7, SD_X, SD_Z, 18.0, 7.0)
    s.rounded_box_y(name, OUT_Y0 - 1, IN_Y0 + 0.5, SD_X - 6.1, SD_X + 6.1, SD_Z - 1.0, SD_Z + 1.0, 0.45)

    s.box(name, L_NOTCH[0], IN_Y1 - 0.5, L_NOTCH_Z, L_NOTCH[1], OUT_Y1 + 1, Z_COVER + 1, op="cut")
    s.box(name, GPS_SMA_X - 4.9, IN_Y1 - 0.5, GPS_Z_BOT - 1.72 - 0.35, GPS_SMA_X + 4.9, OUT_Y1 + 1,
          L_NOTCH_Z + 0.1, op="cut")
    s.box(name, R_NOTCH[0], IN_Y1 - 0.5, R_NOTCH_Z, R_NOTCH[1], OUT_Y1 + 1, Z_COVER + 1, op="cut")

    for i in range(VENT_N):
        x = 66.0 + (i - (VENT_N - 1) / 2) * VENT_PITCH
        for (y0, y1) in ((OUT_Y0 - 1, IN_Y0 + 0.5), (IN_Y1 - 0.5, OUT_Y1 + 1)):
            s.rounded_box_y(name, y0, y1, x - 0.9, x + 0.9, VENT_Z[0], VENT_Z[1], 0.85)

    # accent groove: a 0.5 mm deep ring round the sides
    s.rbox("Groove", OUT_X0 - 1, OUT_Y0 - 1, OUT_X1 + 1, OUT_Y1 + 1, 6.0, 7.0, R_OUT + 1)
    s.rbox("Groove", OUT_X0 + 0.5, OUT_Y0 + 0.5, OUT_X1 - 0.5, OUT_Y1 - 0.5, 5.9, 7.1, R_OUT - 0.5, op="cut")
    s.combine(name, ["Groove"], "cut")
    return name


def back_cover(s: Case, name="Cover"):
    c = 1.0
    s.rbox(name, OUT_X0, OUT_Y0, OUT_X1, OUT_Y1, Z_COVER, Z_BACK - c, R_OUT)
    s.chamfer_band(name, OUT_X0, OUT_Y0, OUT_X1, OUT_Y1, R_OUT, Z_BACK, Z_BACK - c, c)

    # alignment lip
    s.rbox("Lip", IN_X0 + 0.2, IN_Y0 + 0.2, IN_X1 - 0.2, IN_Y1 - 0.2, Z_COVER - 2.5, Z_COVER, PCB_R + 0.2)
    s.rbox("Lip", IN_X0 + 1.4, IN_Y0 + 1.4, IN_X1 - 1.4, IN_Y1 - 1.4, Z_COVER - 3, Z_COVER + 1, PCB_R, op="cut")
    for (x, y) in PANEL_HOLES:
        s.cyl("Lip", x, y, Z_COVER - 3, Z_COVER + 1, 14.0, op="cut")
    s.box("Lip", L_NOTCH[0] - 2, IN_Y1 - 3, Z_COVER - 3, L_NOTCH[1] + 2, OUT_Y1, Z_COVER + 1, op="cut")
    s.box("Lip", R_NOTCH[0] - 2, IN_Y1 - 3, Z_COVER - 3, R_NOTCH[1] + 2, OUT_Y1, Z_COVER + 1, op="cut")
    # the 14 mm clearance cuts split the ring into three pieces, which SolidCraft names Lip, Lip (1), Lip (2)
    s.combine(name, ["Lip", "Lip (1)", "Lip (2)"], "join")

    # left tongue: clamps the GPS board edge
    t = "TongueL"
    s.box(t, L_NOTCH[0] + TONGUE_CLR, IN_Y1, GPS_Z_TOP, L_NOTCH[1] - TONGUE_CLR, OUT_Y1, Z_COVER + 0.01)
    for (x, y) in GPS_EDGE_HOLES:
        s.cyl(t, x, y, GPS_Z_TOP, Z_COVER + 0.01, 5.0, op="join")
        s.cyl(t, x, y, GPS_Z_TOP - 0.1, GPS_Z_TOP + 5.0, 2.1, op="cut")
    s.box(t, GPS_SMA_X - 4.9, IN_Y1 - 3, GPS_Z_TOP - 0.1, GPS_SMA_X + 4.9, OUT_Y1 + 1,
          GPS_Z_BOT + 6.21 + 0.4, op="cut")
    q1 = sorted((P.gps_case(0, 6.37)[0], P.gps_case(0, 8.87)[0]))
    s.box(t, q1[0] - 0.4, IN_Y1 - 3, GPS_Z_TOP - 0.1, q1[1] + 0.4, P.gps_case(49.6, 0)[1],
          GPS_Z_TOP + 1.6, op="cut")
    s.combine(name, [t], "join")

    # right tongue: the ADS-B SMA bulkhead
    t = "TongueR"
    s.box(t, R_NOTCH[0] + TONGUE_CLR, IN_Y1, R_NOTCH_Z + TONGUE_CLR, R_NOTCH[1] - TONGUE_CLR, OUT_Y1, Z_COVER + 0.01)
    s.box(t, R_NOTCH[0] + TONGUE_CLR, IN_Y1 - 2.0, R_NOTCH_Z + 2, R_NOTCH[0] + 2.2, IN_Y1 + 0.01, Z_COVER + 0.01,
          op="join")
    s.box(t, R_NOTCH[1] - 2.2, IN_Y1 - 2.0, R_NOTCH_Z + 2, R_NOTCH[1] - TONGUE_CLR, IN_Y1 + 0.01, Z_COVER + 0.01,
          op="join")
    s.cyl(t, ADSB_SMA_X, SMA_Z, OUT_Y1 - 9, OUT_Y1 + 1, BULKHEAD_D, op="cut", axis="Y")
    s.combine(name, [t], "join")

    for (x, y) in PANEL_HOLES:
        s.cyl(name, x, y, Z_COVER - 1, Z_BACK + 1, 3.4, op="cut")
        s.cyl(name, x, y, Z_BACK - 1.0, Z_BACK + 1, 6.6, op="cut")

    def standoffs(pts, h, d, pilot, depth):
        for (x, y) in pts:
            s.cyl(name, x, y, Z_COVER - h, Z_COVER + 0.01, d, op="join")
            s.cyl(name, x, y, Z_COVER - h - 0.1, Z_COVER - h + depth, pilot, op="cut")
    standoffs(GPS_HOLES, GPS_STANDOFF, 5.6, 2.1, 5.0)
    standoffs(ADSB_HOLES, ADSB_STANDOFF, 5.6, 2.1, 4.8)
    standoffs(BNO_HOLES, SENSOR_STANDOFF, 4.4, 1.7, 3.8)
    standoffs(BMP_HOLES, SENSOR_STANDOFF, 4.4, 1.7, 3.8)

    af = 7.3
    rc = af / math.sqrt(3)  # hexagon corner radius for 7.3 mm across flats
    for (x, y) in AMPS:
        s.cyl(name, x, y, Z_COVER - 4.0, Z_COVER + 0.01, 10.0, op="join")
        s.cyl(name, x, y, Z_COVER - 5, Z_BACK + 1, 4.4, op="cut")
        hexagon = [(round(x + rc * math.cos(math.radians(60 * k)), 4), round(y + rc * math.sin(math.radians(60 * k)), 4))
                   for k in range(6)]
        s.prism(name, hexagon, Z_COVER - 4.1, Z_COVER - 0.7, op="cut")

    for i in range(-2, 3):
        s.prism(name, stadium_pts(BMP_PORT[0] + i * 3.6, BMP_PORT[1], 14.0, 1.6), Z_COVER - 1, Z_BACK + 1, op="cut")

    # wordmark, 0.6 mm deep in the outer face, reading from +Z
    for text, y, h, bold in (("TRUE HORIZON", 8.5, 6.0, True), ("CABIN UNIT  V2", 72.5, 3.2, False)):
        sk = s.uid("txt")
        s.c("sketch.create", plane="XY", offset=str(Z_BACK), name=sk)
        s.c("sketch.text", text=text, at=[66.0, y], height=h, font="Arial", bold=bold, align="center", vertical_align="middle")
        s.c("sketch.finish")
        s.extrude(sk, name, 0.6, op="cut")
    return name


def scripts():
    a, b = Case(), Case()
    front_shell(a)
    a.color(["Shell"], "#26292d")
    back_cover(b)
    b.color(["Cover"], "#d9531e")
    return a, b


def main():
    a, b = scripts()
    if "--script" in sys.argv:
        import json
        os.makedirs(os.path.join(HERE, "build"), exist_ok=True)
        for s, stem in ((a, "Front-shell"), (b, "Back-cover")):
            with open(os.path.join(HERE, "build", stem + ".script.json"), "w", encoding="utf-8") as f:
                json.dump({"commands": s.cmds}, f, indent=0)
        return
    if "--mcp" in sys.argv:
        build_mcp(a, b, connect=next((x.split("=", 1)[1] for x in sys.argv if x.startswith("--connect=")), None))
        return
    a.run(HERE, "Front-shell", outs=[os.path.join(HERE, "build", "Front-shell.sc.stl")])
    b.run(HERE, "Back-cover", outs=[os.path.join(HERE, "build", "Back-cover.sc.stl")])


# Measured from the CadQuery-matched scripts; the cover's figure is with the wordmark engraved.
EXPECT = {
    "Front-shell": dict(volume_mm3=46373.1, bodies=1, bbox={"min": [-3.1, -3.0, -7.3], "max": [134.9, 83.12, 30.0]}),
    "Back-cover": dict(volume_mm3=32161.2, bodies=1, bbox={"min": [-3.1, -3.0, 19.25], "max": [134.9, 83.12, 32.5]}),
}


def build_mcp(a, b, connect=None):
    """Build both parts through SolidCraft's MCP server: headless, or in the running app with --connect=HOST:PORT."""
    from sc_mcp import Mcp
    out = os.path.join(HERE, "build")
    os.makedirs(out, exist_ok=True)
    m = Mcp(connect=connect, allow=[HERE])
    try:
        for s, stem, body in ((a, "Front-shell", "Shell"), (b, "Back-cover", "Cover")):
            m.call("new_design", name=stem)
            cmds = list(s.cmds) + [{"command": "browser.visibility", "params": {"visible": False, "items": list(s.sketches)}}]
            r = m.call("batch", commands=cmds, expect=EXPECT[stem])  # SolidCraft checks volume, bodies and bbox
            steps = r.get("results", r.get("steps", [])) if isinstance(r, dict) else []
            for i, x in enumerate(steps):
                if isinstance(x, dict) and (x.get("error") or x.get("warning")):
                    print("  !", i, cmds[i]["command"], x.get("error") or x.get("warning"))
            meas = m.call("measure", summary=True)
            print(stem, json.dumps(meas))
            e = EXPECT[stem]
            bodies = meas["bodies"]
            v = bodies[0]["volume_mm3"]
            ok = len(bodies) == e["bodies"] and abs(v - e["volume_mm3"]) / e["volume_mm3"] < 0.002 and bodies[0].get("closed", True)
            print(f"  {stem}: {len(bodies)} body, {v:.1f} mm3 (expected {e['volume_mm3']}) -> {'OK' if ok else 'MISMATCH'}")
            m.call("save", path=os.path.join(HERE, stem + ".sc"))
            m.call("export", format="stl", bodies=[body], path=os.path.join(out, stem + ".sc.stl"))
            for view in ("iso", "top", "bottom"):
                png = m.call("screenshot", view=view, grid=False, axes=False, width=1600, height=1000)
                png = png[1] if isinstance(png, tuple) else png
                with open(os.path.join(out, f"{stem}-mcp-{view}.png"), "wb") as f:
                    f.write(png)
    finally:
        m.close()


if __name__ == "__main__":
    main()
