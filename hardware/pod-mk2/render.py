"""General arrangement views of the MK2 Camera flight pod.

Blender -b -P render.py -- <parts_dir> <out_dir> [samples]      (parts_dir from `python mk2.py <dir>`: <dir>/parts)
or, with the `bpy` module from PyPI on Python 3.11: python render.py <parts_dir> <out_dir> [samples]
ONLY=hero,wing,... renders a subset; PCT=50 halves the size.
"""
import json
import math
import os
import sys
from pathlib import Path

import bpy
import bmesh
from mathutils import Vector

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
SRC, OUT = Path(ARGS[0]).resolve(), Path(ARGS[1]).resolve()
SAMPLES = int(ARGS[2]) if len(ARGS) > 2 else 96
OUT.mkdir(parents=True, exist_ok=True)
S = 0.001

COL = {
    "shell": ((0.036, 0.063, 0.093), 0.35, 0.08),     # white, like the aircraft
    "plate": ((0.54, 0.59, 0.62), 0.39, 0.23),
    "skin": ((0.86, 0.87, 0.88), 0.35, 0.0),
    "aileron": ((0.55, 0.58, 0.62), 0.35, 0.0),
    "mount": ((0.05, 0.06, 0.07), 0.4, 0.6),
    "pcb": ((0.02, 0.16, 0.07), 0.35, 0.0),
    "metal": ((0.62, 0.63, 0.65), 0.28, 1.0),
    "steel": ((0.72, 0.72, 0.74), 0.22, 1.0),
    "brass": ((0.80, 0.60, 0.25), 0.25, 1.0),
    "white": ((0.80, 0.78, 0.72), 0.45, 0.0),
    "black": ((0.02, 0.02, 0.022), 0.45, 0.0),
    "cell": ((0.76, 0.79, 0.81), 0.36, 0.5),
    "glassy": ((0.008, 0.034, 0.09), 0.05, 0.0),
    "green": ((0.15, 0.27, 0.08), 0.42, 0.1),
    "red": ((0.46, 0.015, 0.02), 0.45, 0.1),
    "orange": ((0.95, 0.13, 0.024), 0.32, 0.05),
    "frame": ((0.13, 0.19, 0.215), 0.43, 0.12),
    "chip": ((0.035, 0.05, 0.069), 0.41, 0.13),
    "blue": ((0.015, 0.39, 0.72), 0.31, 0.15),
    "glass": ((0.6, 0.7, 0.75), 0.02, 0.0),
}


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    prefs = bpy.context.preferences.addons["cycles"].preferences
    prefs.refresh_devices()
    if any(d.type == "OPTIX" for d in prefs.devices):
        prefs.compute_device_type = "OPTIX"
        for d in prefs.devices:
            d.use = d.type == "OPTIX"
        sc.cycles.device = "GPU"
    sc.view_settings.exposure = -.76
    sc.cycles.sample_clamp_indirect = 4
    sc.cycles.sample_clamp_direct = 12
    sc.cycles.samples = SAMPLES
    sc.cycles.use_denoising = True
    sc.render.resolution_x, sc.render.resolution_y = 2560, 1600
    sc.render.resolution_percentage = int(os.environ.get("PCT", "100"))
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.look = "AgX - Medium High Contrast"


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
        tree = m.node_tree
        mix = tree.nodes.new("ShaderNodeMixShader")
        mix.inputs[0].default_value = .94
        tree.links.new(b.outputs[0], mix.inputs[1])
        tree.links.new(tree.nodes.new("ShaderNodeBsdfTransparent").outputs[0], mix.inputs[2])
        tree.links.new(mix.outputs[0], tree.nodes.get("Material Output").inputs["Surface"])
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
        if name == "EV_ICM45686_body":
            # The checked solid includes the full component clearance. Show a small package.
            o.scale = (.24*S,.23*S,.35*S)
            o.location.z += -21.4*.65*S
        if name in ("shell","lid","camera_window","laser_window","lens"):
            bevel = o.modifiers.new("Edge reflections","BEVEL")
            bevel.width, bevel.segments = .25, 3
            bevel.harden_normals = True
            o.modifiers.new("Weighted normals","WEIGHTED_NORMAL")
        bm = bmesh.new()
        bm.from_mesh(o.data)
        for face in bm.faces: face.smooth = True
        for edge in bm.edges:
            edge.smooth = edge.calc_face_angle(0) < .45
        bm.to_mesh(o.data)
        bm.free()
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
    area((.1,-.3,-.36), .36, 4.1, (.95,.97,1))
    area((-.32,.23,.03), .28, 6.5, (.36,.69,1))
    area((.04,-.18,.43), .42, 6.5)
    area((.45,.13,-.09), .28, 5.0,(1,.68,.43))
    area((.12,.39,.23), .2, 4.5,(.64,.8,1))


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
    sc.render.image_settings.quality = 96
    sc.render.filepath = str(OUT / f"{name}.jpg")
    bpy.ops.render.render(write_still=True)
    print("wrote", name, flush=True)


ONLY = os.environ.get("ONLY")


def wanted(n):
    return not ONLY or n in ONLY.split(",")


AIRCRAFT = ("wing", "aileron", "eyelet", "tether")
MOUNT = ("mount_clamp", "mount_arm", "mount_plate")
POD_ONLY = lambda n: n not in AIRCRAFT + MOUNT

LID = ("lid","insert")
PACK = ("battery_tray","Meshnology_3000","pack_pad")
MOTION = ("motion_bridge","EV_ICM45686","EV_ICM45686_body","jumper_A","jumper_B","CN1")

def dressing(off):
    # Contrasting battery tape and generic lens detail in the renders only.
    z = off("Meshnology_3000")[2]
    for x in (() if name=="deck" else (-105,-58)):
        bpy.ops.mesh.primitive_cube_add(size=1,location=(x*S,0,(z-9.91)*S))
        o = bpy.context.object
        o.dimensions = (.007,.035,.00015)
        o.data.materials.append(material("orange"))
    bpy.ops.mesh.primitive_torus_add(major_radius=.008,minor_radius=.00064,
        location=(.1253,0,-.023),rotation=(0,math.pi/2,0))
    bpy.context.object.data.materials.append(material("steel"))
    bpy.ops.mesh.primitive_uv_sphere_add(segments=48,ring_count=24,
        location=(.12525,0,-.023),radius=.0068)
    front = bpy.context.object
    front.scale.x = .09
    front.data.materials.append(material("glassy"))
    bpy.ops.mesh.primitive_torus_add(major_radius=.0104,minor_radius=.00044,
        location=(.1248,0,-.023),rotation=(0,math.pi/2,0))
    bpy.context.object.data.materials.append(material("orange"))
    # Dark mask around the downward window and the twin optical paths.
    for x in (-.005,.005):
        bpy.ops.mesh.primitive_cylinder_add(vertices=40,radius=.0035,depth=.00025,location=(x,-.008,-.058))
        bpy.context.object.data.materials.append(material("glassy"))
    if name in ("inside","exploded"):
        z = off("EV_ICM45686")[2]
        for x in (-1.5,17.55):
            for y in (-9.525,9.525):
                bpy.ops.mesh.primitive_cylinder_add(vertices=32,radius=.00155,depth=.00025,location=(x*S,y*S,(z-21.29)*S))
                bpy.context.object.data.materials.append(material("brass"))


VIEWS = {
    "hero": ((.57,-.591,-.286),(.029,0,-.025),87),
    "wing": ((.51,-.70,-.305),(-.026,.015,.018),54),
    "side": ((.0,-1.54,-.16),(-.04,0,.04),64),
    "inside": ((.09,-.27,.56),(.012,0,-.026),63),
    "below": ((.01,-.09,-.67),(.012,0,-.025),58),
    "deck": ((-.085,-.16,.635),(.014,0,-.029),63),
    "nose": ((.36,-.129,-.065),(.107,0,-.027),73),
    "section": ((.105,-.70,.127),(.012,0,-.034),67),
    "exploded": ((.27,-.73,.50),(.008,0,.022),76),
}
for name,(pos,aim,lens) in VIEWS.items():
    if not wanted(name):
        continue
    reset()
    wing = name in ("wing","side")
    studio((.10,.18,.28) if wing else (.011,.021,.038),1.8 if wing else 1.0)
    def off(n):
        if name != "exploded":
            return (0,0,0)
        if n in LID:
            return (0,0,102)
        if n in PACK + MOTION:
            return (0,0,56)
        return (0,0,0)
    def show(n):
        if name == "section" and n in ("SHT41","humidity_element"):
            return False
        if name == "deck" and n in LID + PACK + MOTION:
            return False
        if name == "inside" and n in LID:
            return False
        return wing or POD_ONLY(n)
    load(keep=show,offset=off,cut=lambda n: name=="section" and n in ("shell","lid"))
    dressing(off)
    camera(pos,aim,lens)
    render(name)
