"""Blender renders of the v2 cabin case.

python render.py <assembly_stl_dir> <screen.png> <out_dir> [samples]
(uses the `bpy` module from PyPI; Python 3.11). The section view reads
<assembly_stl_dir>/cut, written by `assembly.py ... --cut=61`.
ONLY=01,09 renders some views; PCT=50 renders at half size.
"""
import json
import os
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

SRC, SCREEN, OUT = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
SAMPLES = int(sys.argv[4]) if len(sys.argv) > 4 else 128
OUT.mkdir(parents=True, exist_ok=True)

# Board coordinates (mm) to world (m): device upright, glass facing -Y.
B2W = Matrix(((-1, 0, 0, 0), (0, 0, 1, 0), (0, 1, 0, 0), (0, 0, 0, 1))) * 0.001
B2W[3][3] = 1.0
CENTER_B = Vector((66.0, 40.0, 15.1))


def b2w(p):
    v = B2W @ Vector((p[0], p[1], p[2], 1.0))
    return Vector((v[0], v[1], v[2]))


COL = {
    "case": ((0.016, 0.017, 0.019), 0.45, 0.0),        # graphite PETG
    "case_dark": ((0.80, 0.16, 0.025), 0.38, 0.0),    # signal orange PETG
    "glass": ((0.004, 0.004, 0.005), 0.05, 0.0),
    "pcb_green": ((0.02, 0.18, 0.06), 0.35, 0.0),
    "pcb_red": ((0.45, 0.02, 0.02), 0.35, 0.0),
    "pcb_blue": ((0.01, 0.012, 0.02), 0.35, 0.0),
    "pcb_black": ((0.02, 0.02, 0.012), 0.35, 0.0),
    "metal": ((0.55, 0.56, 0.58), 0.3, 1.0),
    "steel": ((0.70, 0.70, 0.72), 0.25, 1.0),
    "brass": ((0.80, 0.60, 0.25), 0.25, 1.0),
    "gold": ((0.90, 0.70, 0.30), 0.2, 1.0),
    "black": ((0.02, 0.02, 0.02), 0.5, 0.0),
    "black_plug": ((0.012, 0.012, 0.012), 0.55, 0.0),
    "white_plug": ((0.85, 0.83, 0.78), 0.5, 0.0),
    "red": ((0.6, 0.02, 0.02), 0.5, 0.0),
    "green": ((0.02, 0.4, 0.05), 0.5, 0.0),
    "blue": ((0.03, 0.1, 0.6), 0.5, 0.0),
    "orange": ((0.8, 0.25, 0.02), 0.5, 0.0),
    "yellow": ((0.8, 0.65, 0.02), 0.5, 0.0),
    "white_w": ((0.8, 0.8, 0.8), 0.5, 0.0),
    "black_w": ((0.03, 0.03, 0.03), 0.5, 0.0),
    "pouch": ((0.62, 0.63, 0.64), 0.42, 0.6),          # aluminium-laminate cell
    "label": ((0.03, 0.045, 0.09), 0.5, 0.0),
    "kapton": ((0.75, 0.42, 0.04), 0.3, 0.0),
    "foam": ((0.03, 0.03, 0.03), 0.95, 0.0),
    "solder": ((0.75, 0.76, 0.78), 0.2, 1.0),
}

# Groups for exploded views (offsets along board z, mm).
PANEL = ["panel_glass", "panel_pcb", "panel_parts", "j7_pins", "j7_dupont", "grove", "grove_wire",
         "standoffs", "usb_metal", "usb_plug", "sd_card", "bat_plug"]
SHELL = ["front_shell", "toggle_body", "toggle_bushing", "toggle_lugs", "toggle_nut", "toggle_lever"]
BATTERY = ["battery_tray", "battery", "battery_label", "battery_pcm"]


def is_panel(n):
    return n in PANEL or n.startswith("sw_wire")


def is_lead(n):
    return n.startswith("route_")


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = SAMPLES
    sc.cycles.use_denoising = True
    sc.render.resolution_x, sc.render.resolution_y = 1920, 1200
    sc.render.resolution_percentage = int(os.environ.get("PCT", "100"))
    sc.render.film_transparent = False
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.look = "AgX - Base Contrast"
    return sc


def material(key):
    name = "m_" + key
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    c, rough, metal = COL[key]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*c, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    if key in ("case", "case_dark"):
        # fine print texture: layer lines as a subtle bump along board z (world Y)
        nt = m.node_tree
        tc = nt.nodes.new("ShaderNodeTexCoord")
        wave = nt.nodes.new("ShaderNodeTexWave")
        wave.wave_type = "BANDS"
        wave.bands_direction = "Y"
        wave.inputs["Scale"].default_value = 2500.0
        bump = nt.nodes.new("ShaderNodeBump")
        bump.inputs["Strength"].default_value = 0.04
        nt.links.new(tc.outputs["Object"], wave.inputs["Vector"])
        nt.links.new(wave.outputs["Fac"], bump.inputs["Height"])
        nt.links.new(bump.outputs["Normal"], b.inputs["Normal"])
        b.inputs["Coat Weight"].default_value = 0.08
    if key == "glass":
        b.inputs["Coat Weight"].default_value = 1.0
        b.inputs["Coat Roughness"].default_value = 0.02
    return m


def load(names, offsets=None, rot=None, src=None):
    src = src or SRC
    meta = json.loads((src / "parts.json").read_text())
    objs = {}
    for name, col in meta.items():
        if names is not None and not names(name):
            continue
        bpy.ops.wm.stl_import(filepath=str(src / f"{name}.stl"))
        o = bpy.context.selected_objects[0]
        o.name = name
        off = (offsets or (lambda n: 0.0))(name)
        M = Matrix.Translation((0, 0, off))
        if rot is not None:
            M = rot(name) @ M
        o.matrix_world = B2W @ M
        o.data.materials.append(material(col))
        bpy.ops.object.select_all(action="DESELECT")
        o.select_set(True)
        bpy.context.view_layer.objects.active = o
        try:   # Blender 4.1+: sharp edges by angle, no asset library needed
            bpy.ops.object.shade_smooth_by_angle(angle=math.radians(35))
        except Exception:
            try:
                bpy.ops.object.shade_auto_smooth(angle=math.radians(35))
            except Exception:
                pass
        objs[name] = o
    return objs


def screen_plane(offset=0.0):
    """The PFD image on the glass, 108 x 64.8 mm active area."""
    img = bpy.data.images.load(str(SCREEN))
    m = bpy.data.materials.new("screen")
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = img
    nt.links.new(tex.outputs["Color"], b.inputs["Emission Color"])
    b.inputs["Emission Strength"].default_value = 2.2
    b.inputs["Base Color"].default_value = (0, 0, 0, 1)
    b.inputs["Roughness"].default_value = 0.05
    b.inputs["Coat Weight"].default_value = 1.0
    bpy.ops.mesh.primitive_plane_add(size=1)
    p = bpy.context.active_object
    p.name = "screen"
    cx = (5.91 + 126.61) / 2
    cy = (2.0 + 78.3) / 2
    p.scale = (0.108, 0.0648, 1)
    p.rotation_euler = (math.radians(90), 0, 0)
    p.location = b2w((cx, cy, -7.32 + offset))
    p.data.materials.append(m)
    return p


def studio(floor=True, floor_z=None):
    w = bpy.data.worlds.new("w")
    bpy.context.scene.world = w
    w.use_nodes = True
    bg = w.node_tree.nodes["Background"]
    bg.inputs["Color"].default_value = (0.012, 0.014, 0.018, 1)
    bg.inputs["Strength"].default_value = 1.0

    def area(name, loc, size, energy, color=(1, 1, 1)):
        bpy.ops.object.light_add(type="AREA", location=loc)
        l = bpy.context.active_object
        l.name = name
        l.data.size = size
        l.data.energy = energy
        l.data.color = color
        d = Vector((0, 0, 0.02)) - Vector(loc)
        l.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()
        return l
    area("key", (-0.35, -0.45, 0.45), 0.35, 14)
    area("fill", (0.45, -0.25, 0.15), 0.5, 4, (0.85, 0.9, 1.0))
    area("rim", (0.15, 0.55, 0.35), 0.3, 14, (1.0, 0.9, 0.8))
    area("top", (0.0, 0.0, 0.7), 0.6, 6)
    if floor:
        bpy.ops.mesh.primitive_plane_add(size=6, location=(0, 0, floor_z if floor_z is not None else -0.0062))
        f = bpy.context.active_object
        m = bpy.data.materials.new("floor")
        m.use_nodes = True
        b = m.node_tree.nodes["Principled BSDF"]
        b.inputs["Base Color"].default_value = (0.02, 0.022, 0.026, 1)
        b.inputs["Roughness"].default_value = 0.32
        f.data.materials.append(m)


def camera(loc, target, lens=70):
    bpy.ops.object.camera_add(location=loc)
    c = bpy.context.active_object
    c.data.lens = lens
    c.data.dof.use_dof = True
    c.data.dof.focus_distance = (Vector(loc) - Vector(target)).length
    c.data.dof.aperture_fstop = 11
    d = Vector(target) - Vector(loc)
    c.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.camera = c
    return c


ONLY = os.environ.get("ONLY")


def wanted(name):
    return ONLY is None or any(name.startswith(k) for k in ONLY.split(","))


def render(name):
    bpy.context.scene.render.filepath = str(OUT / f"{name}.png")
    bpy.ops.render.render(write_still=True)
    print("wrote", name)


C = b2w(CENTER_B)
FLOOR = b2w((0, -3.0 - 1.3, 0))[2] - 0.0002   # bottom of the case, on the microSD pad

# 1. Hero, front three-quarter
if wanted("01"):
    reset(); studio(floor_z=FLOOR); load(None); screen_plane()
    camera((C.x - 0.24, C.y - 0.36, C.z + 0.12), (C.x + 0.004, C.y, C.z + 0.012), lens=75)
    render("01-hero-front")

# 2. Rear three-quarter
if wanted("02"):
    reset(); studio(floor_z=FLOOR); load(None); screen_plane()
    camera((C.x + 0.30, C.y + 0.34, C.z + 0.16), (C.x, C.y, C.z + 0.01), lens=75)
    render("02-rear")

# 3. Straight-on front
if wanted("03"):
    reset(); studio(floor_z=FLOOR); load(None); screen_plane()
    camera((C.x, C.y - 0.52, C.z + 0.035), (C.x, C.y, C.z + 0.02), lens=85)
    render("03-front")

# 4. Exploded: shell and toggle, panel (+45 mm), battery layer (+95 mm),
#    cover and modules (+150 mm) along board z; the loose leads are left out
if wanted("04"):
    reset(); studio(floor_z=FLOOR)
    off = lambda n: (0.0 if n in SHELL else 45.0 if is_panel(n) else 95.0 if n in BATTERY else 150.0)
    load(lambda n: not is_lead(n) and n != "foam" and not n.startswith("bat_lead"), offsets=off); screen_plane(offset=45.0)
    camera((C.x + 0.48, C.y - 0.14, C.z + 0.36), (C.x, C.y + 0.075, C.z + 0.01), lens=58)
    render("04-exploded")

# 5. Inside the cover: all modules, both antenna exits, from the panel side
if wanted("05"):
    reset(); studio(floor=False)
    load(lambda n: not (n in SHELL or is_panel(n) or n in BATTERY or is_lead(n) or n.startswith("bat_lead")))
    camera((C.x - 0.10, C.y - 0.30, C.z + 0.16), (C.x, C.y + 0.03, C.z), lens=70)
    render("05-cover-inside")

# 6. Inside the shell from the back, panel, toggle and leads fitted, tray and cover off
if wanted("06"):
    reset(); studio(floor=False)
    load(lambda n: n in SHELL or is_panel(n))
    camera((C.x + 0.06, C.y + 0.34, C.z + 0.20), (C.x, C.y, C.z - 0.005), lens=70)
    render("06-shell-inside")

# 7. Close-up of the USB-C side: the power toggle above the two sockets
if wanted("07"):
    reset(); studio(floor_z=FLOOR)
    load(lambda n: n not in ("usb_plug", "usb_metal")); screen_plane()
    p = b2w((136.0, 52.0, 12.0))
    camera((p.x - 0.16, p.y - 0.09, p.z + 0.06), (p.x, p.y, p.z), lens=80)
    render("07-usb-closeup")

# 8. Close-up of the top edge: GPS SMA and ADS-B bulkhead
if wanted("08"):
    reset(); studio(floor_z=FLOOR)
    load(lambda n: not n.startswith("antenna")); screen_plane()
    p = b2w((66.0, 83.0, 21.0))
    camera((p.x - 0.07, p.y - 0.13, p.z + 0.19), (p.x, p.y + 0.004, p.z), lens=62)
    render("08-top-edge")

# 9. The battery layer: shell, panel, tray and cell, wired, cover and modules off
if wanted("09"):
    reset(); studio(floor=False)
    load(lambda n: n in SHELL or is_panel(n) or n in BATTERY or n == "foam" or n.startswith("bat_lead"))
    camera((C.x + 0.05, C.y + 0.36, C.z + 0.19), (C.x, C.y, C.z - 0.005), lens=70)
    render("09-battery-layer")

# 10. Section through the toggle (board y = 61): glass, panel, tray, cell,
#     wiring layer, modules and cover in one cut
if wanted("10") and (SRC / "cut" / "parts.json").exists():
    reset(); studio(floor=False)
    load(None, src=SRC / "cut")
    bpy.ops.object.light_add(type="AREA", location=b2w((66.0, 140.0, 15.0)))
    l = bpy.context.active_object; l.data.size = 0.3; l.data.energy = 10
    p = b2w((68.0, 61.0, 15.0))
    camera((p.x, p.y - 0.11, p.z + 0.26), (p.x, p.y, p.z), lens=58)
    render("10-section")

# 11. The bottom edge: microSD thumb pocket and the pad over the card groove
if wanted("11"):
    reset(); studio(floor=False)
    load(lambda n: not n.startswith("antenna")); screen_plane()
    bpy.ops.object.light_add(type="AREA", location=b2w((30.0, -150.0, -40.0)))
    l = bpy.context.active_object; l.data.size = 0.4; l.data.energy = 3
    l.rotation_euler = (Vector((0, 0, 0)) - l.location).to_track_quat("-Z", "Y").to_euler()
    p = b2w((18.0, -3.0, 14.0))
    camera((p.x + 0.02, p.y - 0.13, p.z - 0.12), (p.x, p.y, p.z), lens=75)
    render("11-microsd-edge")

# 12. Everything inside with the cover hidden: modules, cell and every lead in place
if wanted("12"):
    reset(); studio(floor=False)
    load(lambda n: n not in ("back_cover", "screws") and not n.startswith("antenna"))
    camera((C.x + 0.10, C.y + 0.34, C.z + 0.22), (C.x, C.y, C.z + 0.004), lens=68)
    render("12-inside-cover-off")
