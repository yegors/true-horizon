"""Blender renders of the MK2 sensor pod.

python render.py <parts_dir> <out_dir> [samples]      (parts_dir from `python mk2.py <dir>`: <dir>/parts)
Uses the `bpy` module from PyPI on Python 3.11. ONLY=hero,nose,... renders a subset; PCT=50 halves the size.
"""
import json
import math
import os
import sys
from pathlib import Path

import bpy
from mathutils import Vector

SRC, OUT = Path(sys.argv[1]), Path(sys.argv[2])
SAMPLES = int(sys.argv[3]) if len(sys.argv) > 3 else 96
OUT.mkdir(parents=True, exist_ok=True)
S = 0.001

COL = {
    "shell": ((0.075, 0.08, 0.088), 0.5, 0.0),
    "plate": ((0.025, 0.027, 0.03), 0.5, 0.0),
    "skin": ((0.16, 0.17, 0.18), 0.35, 0.0),
    "pcb": ((0.02, 0.16, 0.07), 0.35, 0.0),
    "metal": ((0.62, 0.63, 0.65), 0.28, 1.0),
    "steel": ((0.72, 0.72, 0.74), 0.22, 1.0),
    "brass": ((0.80, 0.60, 0.25), 0.25, 1.0),
    "white": ((0.80, 0.78, 0.72), 0.45, 0.0),
    "black": ((0.02, 0.02, 0.022), 0.45, 0.0),
    "brown": ((0.25, 0.16, 0.08), 0.5, 0.0),
    "cell": ((0.02, 0.09, 0.30), 0.35, 0.0),
    "rotor": ((0.85, 0.42, 0.05), 0.4, 0.0),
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


def load(keep=lambda n: True, offset=lambda n: (0, 0, 0), alpha=lambda n: 1.0, cut=lambda n: False):
    meta = json.loads((SRC / "parts.json").read_text())
    objs = {}
    for name, col in meta.items():
        if not keep(name):
            continue
        bpy.ops.wm.stl_import(filepath=str(SRC / f"{name}.stl"))
        o = bpy.context.selected_objects[0]
        o.name = name
        o.scale = (S, S, S)
        dx, dy, dz = offset(name)
        o.location = (dx * S, dy * S, dz * S)
        o.data.materials.append(material(col, alpha(name)))
        bpy.ops.object.select_all(action="DESELECT")
        o.select_set(True)
        bpy.context.view_layer.objects.active = o
        try:
            bpy.ops.object.shade_auto_smooth(angle=math.radians(32))
        except Exception:
            pass
        if cut(name):
            # cut away the right half (y < 0), the camera's side to show the centre line
            bpy.ops.mesh.primitive_cube_add(size=1, location=(0, -0.25, 0))
            cutter = bpy.context.active_object
            cutter.scale = (1.0, 0.5, 1.0)
            cutter.hide_render = True
            mod = o.modifiers.new("cut", "BOOLEAN")
            mod.operation = "DIFFERENCE"
            mod.object = cutter
            mod.solver = "MANIFOLD" if "MANIFOLD" in [e.identifier for e in mod.bl_rna.properties["solver"].enum_items] else "EXACT"
        objs[name] = o
    return objs


def studio(bg=(0.010, 0.013, 0.018)):
    w = bpy.data.worlds.new("w")
    bpy.context.scene.world = w
    w.use_nodes = True
    n = w.node_tree.nodes["Background"]
    n.inputs["Color"].default_value = (*bg, 1)
    n.inputs["Strength"].default_value = 1.0

    def area(loc, size, energy, color=(1, 1, 1)):
        bpy.ops.object.light_add(type="AREA", location=loc)
        l = bpy.context.active_object
        l.data.size = size
        l.data.energy = energy
        l.data.color = color
        l.rotation_euler = (Vector((0, 0, -0.02)) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    area((0.35, -0.45, -0.35), 0.5, 16)
    area((-0.45, 0.3, -0.25), 0.6, 7, (0.85, 0.9, 1.0))
    area((0.1, 0.0, 0.6), 0.8, 8)
    area((-0.2, -0.5, 0.1), 0.4, 6, (1.0, 0.92, 0.85))


def camera(loc, target, lens=60, up="Z"):
    bpy.ops.object.camera_add(location=loc)
    c = bpy.context.active_object
    c.data.lens = lens
    c.data.clip_start = 0.005
    c.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y" if up == "Z" else up).to_euler()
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


C = (0.0, 0.0, -0.02)
AIRCRAFT = ("skin", "bolt", "pin")
FIXED = ("plate", "collar", "jaw0", "jaw1", "jaw2")

if wanted("hero"):
    reset(); studio(); load()
    camera((0.42, -0.36, -0.24), (0.0, 0.0, -0.012), lens=68)
    render("hero")

if wanted("nose"):
    reset(); studio(); load()
    camera((0.30, -0.13, -0.10), (0.13, 0.0, -0.022), lens=70)
    render("nose")

if wanted("below"):
    reset(); studio(); load()
    camera((-0.02, -0.08, -0.55), (-0.005, 0.0, -0.02), lens=50)
    render("below")

if wanted("rear"):
    reset(); studio(); load()
    camera((-0.42, 0.28, -0.20), (-0.03, 0.0, -0.015), lens=55)
    render("rear")

if wanted("inside"):
    reset(); studio(); load(keep=lambda n: n not in AIRCRAFT + FIXED)
    camera((0.20, -0.30, 0.30), (0.0, 0.0, -0.025), lens=50)
    render("inside")

if wanted("section"):
    reset(); studio(); load(keep=lambda n: n not in ("skin",), cut=lambda n: n in ("shell", "plate", "collar"))
    camera((0.0, -0.62, -0.03), (-0.005, 0.0, -0.02), lens=55)
    render("section")

if wanted("exploded"):
    reset(); studio()
    def off(n):
        if n in AIRCRAFT:
            return (0, 0, 0)
        if n in FIXED:
            return (0, 0, -15)
        if n == "shell":
            return (0, 0, -70)
        return (0, 0, -45)
    load(keep=lambda n: n != "skin", offset=off)
    camera((0.40, -0.42, -0.10), (0.0, 0.0, -0.06), lens=48)
    render("exploded")
