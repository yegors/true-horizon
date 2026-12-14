"""MK1 sensor pod (the test box) with Blender's Python module (pip install bpy).

    python render.py              # every view into preview/
    python render.py hero open    # only the named views
    python render.py --fast ...   # low samples, for checking framing
    blender -b --python render.py -- sht41    # or inside Blender itself; views after the --

Run generate.py first: this reads the STLs it writes.
"""
import math
import os
import sys
import types

try:
    import cadquery  # noqa: F401
except ImportError:                      # only generate.py's numbers are needed here
    sys.modules["cadquery"] = types.ModuleType("cadquery")

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import generate as g
import wiring as w

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "preview")
MM = 0.001
FAST = "--fast" in sys.argv


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = 24 if FAST else 96
    sc.cycles.use_denoising = True
    sc.render.resolution_x, sc.render.resolution_y = 1800, 1100
    sc.render.resolution_percentage = 50 if FAST else 100
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.look = "AgX - Medium High Contrast"
    wd = bpy.data.worlds.new("world")
    sc.world = wd
    wd.use_nodes = True
    nt = wd.node_tree
    bg = nt.nodes["Background"]
    grad = nt.nodes.new("ShaderNodeTexGradient")
    tc = nt.nodes.new("ShaderNodeTexCoord")
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Rotation"].default_value = (0, math.radians(-90), 0)
    nt.links.new(tc.outputs["Generated"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], grad.inputs["Vector"])
    nt.links.new(grad.outputs["Fac"], ramp.inputs["Fac"])
    ramp.color_ramp.elements[0].color = (0.30, 0.33, 0.37, 1)
    ramp.color_ramp.elements[1].color = (0.06, 0.07, 0.08, 1)
    nt.links.new(ramp.outputs["Color"], bg.inputs["Color"])
    bg.inputs["Strength"].default_value = 0.25
    MATS.clear()
    return sc


MATS = {}


def srgb(h):
    h = h.lstrip("#")
    c = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return tuple(((x + 0.055) / 1.055) ** 2.4 if x > 0.04045 else x / 12.92 for x in c)


def mat(name, color, rough=0.5, metal=0.0, transmission=0.0, coat=0.0, ior=1.45):
    if name in MATS:
        return MATS[name]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*(srgb(color) if isinstance(color, str) else color), 1)
    p.inputs["Roughness"].default_value = rough
    p.inputs["Metallic"].default_value = metal
    p.inputs["Transmission Weight"].default_value = transmission
    p.inputs["Coat Weight"].default_value = coat
    p.inputs["IOR"].default_value = ior
    MATS[name] = m
    return m


def palette():
    return {
        "shell": mat("shell", "#2b2f34", rough=0.55), "lid": mat("lid", "#2b2f34", rough=0.55),
        "accent": mat("accent", "#ff6a13", rough=0.42), "pcb_black": mat("pcb_black", "#15171a", rough=0.35, coat=0.3),
        "pcb_blue": mat("pcb_blue", "#123a6b", rough=0.35, coat=0.3), "metal": mat("metal", "#c9ced3", rough=0.25, metal=1.0),
        "gold": mat("gold", "#d4b25c", rough=0.3, metal=1.0), "plastic_black": mat("plastic_black", "#101112", rough=0.5),
        "white_part": mat("white_part", "#e8e2d4", rough=0.5), "chip": mat("chip", "#1c1c1e", rough=0.4),
        "laser": mat("laser", "#16181b", rough=0.35, metal=0.3), "lens": mat("lens", "#1b2a38", rough=0.02, coat=1.0),
        "alu": mat("alu", "#b8bec4", rough=0.3, metal=1.0), "foam": mat("foam", "#e2e2dc", rough=0.9),
        "hose": mat("hose", "#f3f6f6", rough=0.12, transmission=0.85, ior=1.4), "cable": mat("cable", "#0d0d0e", rough=0.6),
        "floor": mat("floor", "#3a3d41", rough=0.65),
    }


REF_MAT = {
    "esp_pcb": "pcb_black", "esp_module": "pcb_black", "esp_can": "metal", "esp_tape": "foam", "esp_usb": "metal",
    "esp_chips": "chip", "esp_headers": "plastic_black", "esp_pins": "gold",
    "bmp_pcb": "pcb_black", "bmp_qt": "white_part", "bmp_sensor": "metal", "bmp_header": "gold",
    "matek_pcb": "pcb_blue", "matek_sensor": "white_part", "matek_barbs": "metal", "matek_jst": "white_part",
    "matek_header": "gold", "laser_body": "laser", "laser_lens": "lens", "laser_plug": "white_part",
    "probe_tube": "alu", "probe_hub": "plastic_black", "probe_outlets": "alu",
    "sht_pcb": "pcb_black", "sht_qt": "white_part", "sht_sensor": "chip",
}


def load_stl(path, name, material, dz=0.0):
    bpy.ops.wm.stl_import(filepath=path, global_scale=MM)
    o = bpy.context.selected_objects[0]
    o.name = name
    o.data.materials.append(material)
    o.location.z += dz * MM
    bpy.ops.object.shade_auto_smooth(angle=math.radians(35))
    return o


def tube(name, pts, d, material, order=4):
    cu = bpy.data.curves.new(name, "CURVE")
    cu.dimensions = "3D"
    cu.bevel_depth = d / 2 * MM
    cu.bevel_resolution = 5
    cu.use_fill_caps = True
    sp = cu.splines.new("NURBS")
    sp.points.add(len(pts) - 1)
    for i, p in enumerate(pts):
        sp.points[i].co = (p[0] * MM, p[1] * MM, p[2] * MM, 1)
    sp.order_u = min(order, len(pts))
    sp.use_endpoint_u = True
    sp.resolution_u = 20
    o = bpy.data.objects.new(name, cu)
    o.data.materials.append(material)
    bpy.context.collection.objects.link(o)
    return o


def block(name, c, size, material, bevel=0.3):
    bpy.ops.mesh.primitive_cube_add(size=1)
    o = bpy.context.object
    o.name = name
    o.scale = tuple(s * MM for s in size)
    o.location = tuple(v * MM for v in c)
    if bevel:
        m = o.modifiers.new("bev", "BEVEL")
        m.width = bevel * MM
        m.segments = 2
    o.data.materials.append(material)
    return o


# ------------------------------------------------------------------ wiring geometry
ESP_SOCK_TOP = g.ESP_BACK + g.HDR_SPACER + 14.0
MATEK_SOCK_BOT = g.MATEK["z"] - g.HDR_SPACER - 14.0
LASER_TOP = g.LASER["depth"] + g.LASER["plug"][2]
LX = g.LZ["xc"]
LEAD_Y = {"L1 GND": -3.0, "L2 VCC": -1.8, "L3 NC": -0.6, "L4 TXD": 0.6, "L5 RXD": 1.8, "L6 SW-SHOT": 3.0}


def esp_top(row, n):
    x, y = g.esp_pin(row, n)
    return (x, y, ESP_SOCK_TOP)


def matek_bot(n):
    return (g.matek_pin_x(n), g.MATEK["pin_y"], MATEK_SOCK_BOT)


def qt_exit(side):
    x, y, z = g.bmp_qt_socket(side)
    return (x, y + side * 4.5, z)


def coupler_point(lead):
    """Where a laser lead's pin meets a jumper's socket, in the free space above the laser."""
    return (LX - 13.0, LEAD_Y[lead] * 2.2, 31.0)


def route(wire, k):
    """Control points for one wire. k spreads parallel wires apart."""
    step, cable, col, a, b, _ = wire
    o = (k - 1.5) * 1.6
    if cable == "qtA":
        x, y, z = esp_top(*b[1])
        s = qt_exit(-1)
        return [s, (s[0], s[1] - 2.0, s[2] + 1.0), (s[0] - 6, -17.0 + o * 0.3, 24.0), (72.0, -13.6 + o * 0.3, 31.0 + o * 0.5),
                (46.0, -13.6 + o * 0.3, 31.0 + o * 0.5), (x + 4.0, y - 1.0, 30.0), (x, y, z + 4.0), (x, y, z)]
    if cable == "qtB" and b[0] == "matek":
        x, y, z = matek_bot(b[1])
        s = qt_exit(1)
        return [s, (s[0] + 0.5, s[1] + 2.0, s[2] - 0.5), (s[0] + 4.0, 15.0 + o * 0.3, 8.0), (93.0, 14.2 + o * 0.3, 3.0),
                (x - 1.0, y + 1.6, 1.4), (x, y, z - 2.5), (x, y, z)]
    if cable == "qtB":
        s = qt_exit(1)
        c = coupler_point(b[1])
        return [s, (s[0] - 1.0, s[1] + 2.0, s[2] + 1.0), (80.0, 17.5, 22.0), (72.0, 13.0, 31.5), (c[0] + 6.0, c[1] + 2.0, c[2]), c]
    if cable == "split" and b[0] == "matek":
        x0, y0, z0 = esp_top("VIN", 1)
        x, y, z = matek_bot(b[1])
        return [(x0, y0, z0), (x0, y0, z0 + 4.0), (14.0, 15.2, 31.0), (45.0, 14.6, 31.5), (72.0, 15.6, 31.0), (82.0, 17.8, 22.0),
                (90.0, 15.0, 8.0), (x - 1.0, y + 2.4, 1.4), (x, y, z - 2.5), (x, y, z)]
    if b[0] == "laser":
        x0, y0, z0 = esp_top(*a[1])
        c = coupler_point(b[1])
        side = 1 if y0 > 0 else -1
        return [(x0, y0, z0), (x0, y0, z0 + 4.0), (x0 + 8.0, y0 - side * 4.0, 31.5), (c[0] - 12.0, c[1] + side * 1.5, 32.0), c]
    raise ValueError(wire)


def lead_route(lead):
    c = coupler_point(lead)
    y = LEAD_Y[lead]
    return [(LX, y, LASER_TOP - 1.0), (LX, y, LASER_TOP + 1.5), (LX - 2.0, y * 1.3, LASER_TOP + 2.5), (c[0] + 4.0, c[1], c[2]), (c[0] + 1.0, c[1], c[2])]


def draw_wiring(P, upto=99):
    used_esp, used_matek, done_leads = set(), set(), set()
    count = {}
    for wire in w.WIRES:
        step, cable, col, a, b, _ = wire
        if step > upto:
            continue
        key = cable + str(b[0] == "laser")
        k = count.get(key, 0)
        count[key] = k + 1
        tube(f"w_{cable}_{k}", route(wire, k), 1.25, mat("wire" + col, col, rough=0.45))
        for end in (a, b):
            if end[0] == "esp":
                used_esp.add(end[1])
            if end[0] == "matek":
                used_matek.add(end[1])
            if end[0] == "laser":
                done_leads.add(end[1])
    for (row, n) in used_esp:
        x, y, z = esp_top(row, n)
        block(f"sock_esp_{row}{n}", (x, y, z - 7.0), (2.5, 2.5, 14.0), P["plastic_black"])
    for n in used_matek:
        x, y, z = matek_bot(n)
        block(f"sock_matek{n}", (x, y, z + 7.0), (2.5, 2.5, 14.0), P["plastic_black"])
    for side, first in ((-1, 1), (1, 2)):
        if upto >= first:
            x, y, z = g.bmp_qt_socket(side)
            block(f"qtplug{side}", (x, y + side * 2.2, z), (4.2, 4.6, 2.6), P["white_part"], bevel=0.4)
    for lead in LEAD_Y:
        tube("lead_" + lead, lead_route(lead), 1.1, mat("lead", "#3a3a3a", rough=0.5))
        c = coupler_point(lead)
        if lead in done_leads:
            block("coupler_" + lead, (c[0] - 1.5, c[1], c[2]), (8.0, 2.5, 2.5), P["plastic_black"])
        elif lead == "L3 NC":
            block("tape_" + lead, (c[0] + 1.5, c[1], c[2]), (6.0, 2.6, 2.6), mat("tape", "#c9b53a", rough=0.6))


def hoses(P, dz_lid=0.0):
    pz = g.probe_z(g.PROBE["d"]) + dz_lid
    py, x0 = g.PROBE["y"], g.PROBE["x0"]
    hp = g.HOSE_PORT
    xc, yp, yo, by0, bz, barbs = g.matek_geom()
    tip_y = by0 - g.MATEK["barb_l"]
    zl = g.H_IN + dz_lid
    s_pts = [(x0 - 15.5, py, pz - 8.0), (x0 - 18.0, py, pz - 11.0), (hp["x"] + 1.5, hp["y"] - 1.0, zl + 4.0),
             (hp["x"] + 1.5, hp["y"] - 1.0, zl - 4.0), (barbs[0][0] - 1.0, tip_y - 6.0, bz + 4.0), (barbs[0][0], tip_y - 2.5, bz),
             (barbs[0][0], tip_y + 2.0, bz)]
    t_pts = [(x0 - 19.0, py, pz), (x0 - 26.0, py, pz - 2.0), (hp["x"] - 1.5, hp["y"] + 1.0, zl + 6.0),
             (hp["x"] - 1.5, hp["y"] + 1.0, zl - 4.0), (barbs[1][0] - 2.0, tip_y - 8.0, bz + 5.0), (barbs[1][0], tip_y - 2.5, bz),
             (barbs[1][0], tip_y + 2.0, bz)]
    tube("hose_static", s_pts, 4.3, P["hose"])
    tube("hose_total", t_pts, 4.3, P["hose"])


def loose_hoses(P):
    xc, yp, yo, by0, bz, barbs = g.matek_geom()
    tip_y = by0 - g.MATEK["barb_l"]
    for (bx, n), lean in zip(barbs, (-1, 1)):
        tube("hose_" + n, [(bx, tip_y + 2.0, bz), (bx, tip_y - 4.0, bz), (bx - 3, tip_y - 8.0, bz + 8),
                           (bx - 6 + 3 * lean, tip_y - 7, g.H_IN + 18)], 4.3, P["hose"], order=3)


def modules(P):
    for n, mname in REF_MAT.items():
        if not n.startswith(("probe", "sht")):          # the SHT41 is optional: only its own view shows it
            load_stl(os.path.join(HERE, "reference", n + ".stl"), n, P[mname])


def probe(P, dz=0.0):
    for n in ("probe_tube", "probe_hub", "probe_outlets"):
        load_stl(os.path.join(HERE, "reference", n + ".stl"), n, P[REF_MAT[n]], dz)


def printed(P, lid=True, dz_lid=0.0, dz_saddle=0.0, dz_cap=0.0):
    load_stl(os.path.join(HERE, "Test-box-body.stl"), "body", P["shell"])
    if not lid:
        return
    load_stl(os.path.join(HERE, "Test-box-lid.stl"), "lid", P["lid"], dz_lid)
    load_stl(os.path.join(HERE, "Probe-saddle.stl"), "saddle", P["accent"], dz_lid + dz_saddle)
    load_stl(os.path.join(HERE, "Probe-cap.stl"), "cap", P["accent"], dz_lid + dz_saddle + dz_cap)


def sht41(P):
    """The optional SHT41 in its holder on the left wall, with its two cables going in through the slot."""
    load_stl(os.path.join(HERE, "SHT41-holder.stl"), "sht_holder", P["accent"])
    for n in ("sht_pcb", "sht_qt", "sht_sensor"):
        load_stl(os.path.join(HERE, "reference", n + ".stl"), n, P[REF_MAT[n]])
    y_head = g.WALL_OUT + g.HOLDER["t"] - 0.1
    for (x, z) in g.HOLDER_SCREWS:
        bpy.ops.mesh.primitive_cylinder_add(radius=2.75 * MM, depth=3.0 * MM, location=(x * MM, y_head * MM, z * MM),
                                            rotation=(math.pi / 2, 0, 0))
        bpy.context.object.data.materials.append(P["metal"])
        bpy.ops.object.shade_smooth()
    yp = g.SHT_Y - 1.48
    cs = g.CABLE_SLOT
    for e in (-1, 1):
        x, zc = g.sht_qt_socket(e)
        block(f"sht_plug_{e}", (x + e * 2.2, yp, zc), (4.4, 2.9, 6.0), P["white_part"], bevel=0.4)
        x2 = x + e * 4.4
        tube(f"sht_cable_{e}", [(x2, yp, zc), (x2 + e * 4.0, yp - 0.4, zc), (x2 + e * 5.5, yp - 4.0, zc + 1.2),
                                (cs["x"] - e * 9.0, g.WALL_OUT + g.HOLDER["t"] + 2.2, cs["z"] + 0.2 * e),
                                (cs["x"] + e * 0.7, g.WALL_OUT + g.HOLDER["t"] + 1.0, cs["z"]),
                                (cs["x"] + e * 0.7, g.IN["y1"] - 6.0, cs["z"])], 2.2, P["cable"], order=4)


def screws(P, dz=0.0):
    for (x, y) in g.BOSSES:
        bpy.ops.mesh.primitive_cylinder_add(radius=2.75 * MM, depth=3.0 * MM, location=(x * MM, y * MM, (g.H_IN + g.LID_T + 0.7 + dz) * MM))
        o = bpy.context.object
        o.data.materials.append(P["metal"])
        bpy.ops.object.shade_smooth()


def usb_cable(P, plugged=True):
    z = g.USB_Z
    x = -g.USB_PORT["web"] - (0.0 if plugged else 25.0)
    block("usb_plug", (x - 11.0 - 0.2, 0.0, z), (22.0, 12.2, 6.4), P["cable"], bevel=1.8)
    block("usb_shell", (x + 3.0, 0.0, z), (6.6, 8.2, 2.4), P["metal"], bevel=0.8)
    tube("usb_cable", [(x - 21.0, 0, z), (x - 32.0, 0, z), (x - 48.0, -3, z - 2), (x - 60.0, -9, -g.FLOOR + 2.1)], 4.0, P["cable"], order=3)


def stage(P):
    bpy.ops.mesh.primitive_plane_add(size=2.0, location=(0.06, 0.0, (-g.FLOOR - 0.01) * MM))
    bpy.context.object.data.materials.append(P["floor"])


def lights(target, below=False):
    def area(name, off, power, size, color=(1, 1, 1)):
        ld = bpy.data.lights.new(name, "AREA")
        ld.energy, ld.size, ld.color = power, size, color
        o = bpy.data.objects.new(name, ld)
        if below:
            off = Vector((off.x, off.y, -off.z))
        o.location = Vector(target) + off
        bpy.context.collection.objects.link(o)
        o.rotation_euler = (Vector(target) - o.location).to_track_quat("-Z", "Y").to_euler()
    area("key", Vector((0.05, 0.3, 0.4)), 6, 0.3, (1.0, 0.96, 0.9))
    area("fill", Vector((0.3, -0.3, 0.22)), 2, 0.45, (0.85, 0.9, 1.0))
    area("rim", Vector((-0.4, -0.05, 0.22)), 5, 0.22)
    area("top", Vector((0, 0, 0.5)), 1.8, 0.6)


def camera(loc, target, lens=50, ortho=None):
    cd = bpy.data.cameras.new("cam")
    cd.lens, cd.sensor_width = lens, 36
    if ortho:
        cd.type, cd.ortho_scale = "ORTHO", ortho
    o = bpy.data.objects.new("cam", cd)
    o.location = loc
    bpy.context.collection.objects.link(o)
    o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.camera = o


def render(name):
    os.makedirs(OUT, exist_ok=True)
    bpy.context.scene.render.filepath = os.path.join(OUT, name + ".png")
    bpy.ops.render.render(write_still=True)
    print("wrote", name)


CENTER = Vector((0.064, 0.0, 0.02))


def look_from(az, el, dist, target=CENTER):
    a, e = math.radians(az), math.radians(el)
    return Vector(target) + Vector((math.cos(e) * math.cos(a), math.cos(e) * math.sin(a), math.sin(e))) * dist


def plan_camera(h=900):
    camera((CENTER.x + 0.012, CENTER.y, 0.5), (CENTER.x + 0.012, CENTER.y, 0.0), ortho=0.2)
    bpy.context.scene.render.resolution_x, bpy.context.scene.render.resolution_y = 1800, h


# ------------------------------------------------------------------ views
def view_hero():
    P = palette(); printed(P); screws(P); probe(P); hoses(P); usb_cable(P); stage(P); lights(CENTER)
    camera(look_from(-38, 24, 0.42), CENTER + Vector((0.012, 0, -0.002)), lens=60)
    render("hero")


def view_rear():
    P = palette(); printed(P); screws(P); probe(P); hoses(P); usb_cable(P, plugged=False); stage(P); lights(CENTER)
    camera(look_from(200, 16, 0.4), CENTER + Vector((-0.01, 0, 0.0)), lens=60)
    render("rear")


def view_open():
    P = palette(); printed(P, lid=False); modules(P); draw_wiring(P); loose_hoses(P); usb_cable(P); stage(P); lights(CENTER)
    camera(look_from(-55, 55, 0.34), CENTER, lens=55)
    render("open")


def view_modules():
    P = palette(); printed(P, lid=False); modules(P); stage(P); lights(CENTER)
    camera(look_from(-55, 55, 0.34), CENTER, lens=55)
    render("modules-in")


def view_empty():
    P = palette(); printed(P, lid=False); stage(P); lights(CENTER)
    camera(look_from(-55, 55, 0.34), CENTER, lens=55)
    render("empty-body")


def view_plan():
    P = palette(); printed(P, lid=False); modules(P); draw_wiring(P); loose_hoses(P); usb_cable(P); stage(P); lights(CENTER)
    plan_camera()
    render("plan")


def view_exploded():
    P = palette(); dz = 55.0
    printed(P, dz_lid=dz, dz_saddle=16, dz_cap=14); screws(P, dz=dz + 10); modules(P); draw_wiring(P)
    probe(P, dz + 16); hoses(P, dz_lid=dz + 16); usb_cable(P, plugged=False); stage(P); lights(CENTER + Vector((0, 0, 0.03)))
    camera(look_from(-35, 30, 0.5), CENTER + Vector((0.0, 0.0, 0.03)), lens=55)
    render("exploded")


def view_sht41():
    P = palette(); printed(P); screws(P); probe(P); hoses(P); usb_cable(P); sht41(P); stage(P)
    t = Vector((0.098, 0.03, 0.016))
    lights(t)
    camera(look_from(58, 16, 0.3, t), t, lens=60)
    render("sht41")


def view_below():
    P = palette(); printed(P); screws(P); probe(P); hoses(P); modules(P); usb_cable(P)
    lights(CENTER, below=True)
    camera(look_from(140, -38, 0.4), CENTER, lens=60)
    render("below")


VIEWS = {"hero": view_hero, "rear": view_rear, "open": view_open, "modules-in": view_modules, "empty-body": view_empty,
         "plan": view_plan, "exploded": view_exploded, "below": view_below, "sht41": view_sht41}

if __name__ == "__main__":
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    names = [a for a in args if not a.startswith("--")] or list(VIEWS)
    for n in names:
        reset()
        VIEWS[n]()
