"""Blender renders of the MK2-C pod.

Blender -b -P render.py -- <parts_dir> <out_dir> [samples]      (parts_dir from `python mk2c.py <dir>`: <dir>/parts)
or, with the `bpy` module from PyPI on Python 3.11: python render.py <parts_dir> <out_dir> [samples]
ONLY=hero,wing,... renders a subset; PCT=50 halves the size.
"""
import json
import math
import os
import sys
from pathlib import Path

import bpy
from mathutils import Vector

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
SRC, OUT = Path(ARGS[0]), Path(ARGS[1])
SAMPLES = int(ARGS[2]) if len(ARGS) > 2 else 96
OUT.mkdir(parents=True, exist_ok=True)
S = 0.001

COL = {
    "shell": ((0.78, 0.79, 0.80), 0.45, 0.0),     # white, like the aircraft
    "plate": ((0.70, 0.71, 0.72), 0.45, 0.0),
    "skin": ((0.86, 0.87, 0.88), 0.35, 0.0),
    "aileron": ((0.55, 0.58, 0.62), 0.35, 0.0),
    "mount": ((0.05, 0.06, 0.07), 0.4, 0.6),
    "pcb": ((0.02, 0.16, 0.07), 0.35, 0.0),
    "metal": ((0.62, 0.63, 0.65), 0.28, 1.0),
    "steel": ((0.72, 0.72, 0.74), 0.22, 1.0),
    "brass": ((0.80, 0.60, 0.25), 0.25, 1.0),
    "white": ((0.80, 0.78, 0.72), 0.45, 0.0),
    "black": ((0.02, 0.02, 0.022), 0.45, 0.0),
    "cell": ((0.02, 0.09, 0.30), 0.35, 0.0),
    "glassy": ((0.1, 0.12, 0.2), 0.05, 0.0),
    "glass": ((0.6, 0.7, 0.75), 0.02, 0.0),
}


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = SAMPLES
    sc.cycles.use_denoising = True
    sc.render.resolution_x, sc.render.resolution_y = 1800, 1000
    sc.render.resolution_percentage = int(os.environ.get("PCT", "100"))
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.look = "AgX - Base Contrast"


def material(key, alpha=1.0):
    name = f"m_{key}_{alpha}"
    if name in bpy.data.materials:
        return bpy.data.materials[name]
    c, rough, metal = COL[key]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*c, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    if key == "glass":
        b.inputs["Transmission Weight"].default_value = 1.0
    if alpha < 1.0:
        b.inputs["Alpha"].default_value = alpha
    return m


def load(keep=lambda n: True, offset=lambda n: (0, 0, 0), cut=lambda n: False):
    meta = json.loads((SRC / "parts.json").read_text())
    for name, col in meta.items():
        if not keep(name):
            continue
        bpy.ops.wm.stl_import(filepath=str(SRC / f"{name}.stl"))
        o = bpy.context.selected_objects[0]
        o.name = name
        o.scale = (S, S, S)
        dx, dy, dz = offset(name)
        o.location = (dx * S, dy * S, dz * S)
        o.data.materials.append(material(col))
        bpy.ops.object.select_all(action="DESELECT")
        o.select_set(True)
        bpy.context.view_layer.objects.active = o
        try:
            bpy.ops.object.shade_auto_smooth(angle=math.radians(32))
        except Exception:
            pass
        if cut(name):
            # cut away the right half (y < 0), the camera's side, to show the centre line
            bpy.ops.mesh.primitive_cube_add(size=1, location=(0, -0.25, 0))
            cutter = bpy.context.active_object
            cutter.scale = (1.0, 0.5, 1.0)
            cutter.hide_render = True
            mod = o.modifiers.new("cut", "BOOLEAN")
            mod.operation = "DIFFERENCE"
            mod.object = cutter
            mod.solver = "MANIFOLD" if "MANIFOLD" in [e.identifier for e in mod.bl_rna.properties["solver"].enum_items] else "EXACT"


def studio(bg=(0.010, 0.013, 0.018), scale=1.0):
    w = bpy.data.worlds.new("w")
    bpy.context.scene.world = w
    w.use_nodes = True
    n = w.node_tree.nodes["Background"]
    n.inputs["Color"].default_value = (*bg, 1)
    n.inputs["Strength"].default_value = 1.0

    def area(loc, size, energy, color=(1, 1, 1)):
        loc = tuple(v * scale for v in loc)
        bpy.ops.object.light_add(type="AREA", location=loc)
        l = bpy.context.active_object
        l.data.size = size * scale
        l.data.energy = energy * scale * scale
        l.data.color = color
        l.rotation_euler = (Vector((0, 0, -0.02)) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    area((0.35, -0.45, -0.35), 0.5, 14)
    area((-0.45, 0.3, -0.25), 0.6, 6, (0.85, 0.9, 1.0))
    area((0.1, 0.0, 0.6), 0.8, 8)
    area((-0.2, -0.5, 0.1), 0.4, 5, (1.0, 0.92, 0.85))
    area((0.3, -0.1, -0.6), 0.6, 6)


def camera(loc, target, lens=60):
    bpy.ops.object.camera_add(location=loc)
    c = bpy.context.active_object
    c.data.lens = lens
    c.data.clip_start = 0.005
    c.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.camera = c


def render(name):
    sc = bpy.context.scene
    sc.render.image_settings.file_format = "JPEG"
    sc.render.image_settings.quality = 90
    sc.render.filepath = str(OUT / f"{name}.jpg")
    bpy.ops.render.render(write_still=True)
    print("wrote", name, flush=True)


ONLY = os.environ.get("ONLY")


def wanted(n):
    return ONLY is None or n in ONLY.split(",")


AIRCRAFT = ("wing", "aileron", "eyelet", "tether")
MOUNT = ("mount_clamp", "mount_arm", "mount_plate")
POD_ONLY = lambda n: n not in AIRCRAFT + MOUNT

if wanted("hero"):
    reset(); studio(); load(keep=POD_ONLY)
    camera((0.40, -0.33, -0.22), (0.01, 0.0, -0.022), lens=62)
    render("hero")

if wanted("wing"):
    reset(); studio(bg=(0.30, 0.38, 0.48), scale=2.5); load()
    camera((0.46, -0.50, -0.30), (-0.13, 0.06, 0.03), lens=30)
    render("wing")

if wanted("side"):
    reset(); studio(bg=(0.30, 0.38, 0.48), scale=2.5); load()
    camera((-0.12, -1.9, -0.02), (-0.12, 0.0, 0.03), lens=55)
    render("side")

if wanted("nose"):
    reset(); studio(); load(keep=POD_ONLY)
    camera((0.30, -0.12, -0.10), (0.10, 0.0, -0.025), lens=60)
    render("nose")

if wanted("below"):
    reset(); studio(); load(keep=POD_ONLY)
    camera((0.0, -0.06, -0.55), (0.0, 0.0, -0.02), lens=50)
    render("below")

if wanted("inside"):
    reset(); studio(); load(keep=lambda n: POD_ONLY(n) and n not in ("lid", "insert"))
    camera((0.12, -0.28, 0.32), (0.0, 0.0, -0.025), lens=48)
    render("inside")

if wanted("section"):
    reset(); studio(); load(keep=POD_ONLY, cut=lambda n: n in ("shell", "lid"))
    camera((0.0, -0.62, -0.03), (0.0, 0.0, -0.022), lens=55)
    render("section")

if wanted("exploded"):
    reset(); studio()
    def off(n):
        if n in AIRCRAFT:
            return (0, 0, 0)
        if n in MOUNT:
            return (0, 0, 25)
        if n in ("lid", "insert"):
            return (0, 0, 0)
        if n == "shell":
            return (0, 0, -75)
        return (0, 0, -40)
    load(keep=lambda n: n not in ("wing", "aileron", "tether"), offset=off)
    camera((0.42, -0.46, -0.06), (0.0, 0.0, -0.02), lens=44)
    render("exploded")
