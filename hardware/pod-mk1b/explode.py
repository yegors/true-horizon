"""The window pod, in three passes. Positions are in CAD millimetres."""
import json
from math import pi
import bpy
from bpy_extras.object_utils import world_to_camera_view
from mathutils import Matrix, Vector


# Installed centres and the two ranks of the final instrument view.
SENSORS = {
    "Range":     ((16,16,14),     (12,23,72)),
    "Climate":   ((58.75,36,22),  (74,23,72)),
    "Static":    ((125,26.5,7),   (136,23,72)),
    "Secondary": ((160,9.5,11),   (198,23,72)),
    "Current":   ((53,16,7),      (12,-22,72)),
    "Motion":    ((115,-10,8),    (74,-22,72)),
    "Primary":   ((153,-21,9),    (136,-22,72)),
    "Compass":   ((198,0,7),      (198,-22,72)),
}
MARKS = {
    "pack": (28,12,45), "pin": (90,-48.5,34), "probe": (248,0,30),
    "controller": (41,-16,15), "watchdog": (74,25,9),
    "boost": (96,27,12), "switch": (76.5,10,9),
    "static": (110,36,28), "hose": (175,4,35)
}
END = 228


def group_of(key, obj):
    if "sensor" in obj:
        return obj["sensor"]
    if key == "Air sampler" and obj.name not in ("Air-well","Air well seal"):
        return "Climate"
    for prefix, unit in (
        (("INA228","INA QT"), "Current"), ("EV ICM", "Motion"),
        ("BMP585", "Static"), (("MS5525","Hose barb"), "Primary"),
        ("SDP33", "Secondary"), (("Lens","Matte baffle","LR1200","Optic","Laser plug"),"Range"),
        (("Trap allowance","Static tap","Static port flange","Static button","Fitting",
          "Static bore","Hex","NPT"),"Hoses"),
        ("4 mm locking pin","Pin")):
        if obj.name.startswith(prefix):
            return unit
    return key


def render(scene, groups, folder, draft, args):
    path = folder / ("proof" if draft else "film")
    path.mkdir(exist_ok=True)
    scene.render.resolution_percentage = 25 if draft else 50
    scene.cycles.samples = 4 if draft else 14
    scene.cycles.max_bounces = 4
    scene.cycles.adaptive_threshold = .026
    scene.render.image_settings.compression = 12
    scene.render.fps = 24
    camera = scene.camera
    camera.data.lens = 92
    camera.data.dof.use_dof = False
    bpy.context.view_layer.update()
    parts = [(o, group_of(key,o), o.matrix_world.copy())
             for key,c in groups.items() if key != "Studio" for o in c.objects]
    for frame in [int(a) for a in args if a.isnumeric()] or range(END+1):
        def ease(a,b):
            t = max(0.,min(1.,(frame-a)/(b-a)))
            return t*t*t*(10+t*(-15+6*t))

        a,b,c,d = ease(0,72),ease(72,125),ease(125,160),ease(160,END)
        def track(p,q,r,s,t):
            return Vector(p).lerp(Vector(q),a).lerp(Vector(r),b).lerp(Vector(s),c).lerp(Vector(t),d)
        target = track((137,-6,21),(126,-17,70),(108,-3,21),(99,1,15),(105,0,72))
        view = track((.78,-1,.65),(.36,-1,.58),(-.18,-.46,1),(.03,-.21,1),(0,-.18,1))
        width = track((343,0),(402,0),(284,0),(254,0),(265,0)).x
        camera.location = target + view.normalized()*width*camera.data.lens/36
        camera.rotation_euler = (-view).to_track_quat('-Z','Y').to_euler()
        # Explode the shell, then clear the service layers before lifting boards.
        lid,cell,dock = ease(9,63),ease(23,72),ease(21,63)
        leave = ease(72,113)
        wiring = ease(125,160)
        extract = ease(164,200)
        base = Vector((0,-215*ease(188,226),0))
        offsets = {
            "Lid": (0,192*leave,101*lid+190*leave),
            "Cell": (0,-14*cell+177*ease(79,122),51*cell+161*ease(79,122)),
            "Dock": (0,-40*dock-185*leave,0),
            "Pin": (-85*ease(1,25),-40*dock-185*leave,0),
            "Wires": (0,218*wiring**2,95*wiring),
            "Hoses": (0,218*wiring**2,105*wiring),
            "Barometer cap": (0,218*wiring**2,105*wiring)
        }
        trans = {k: Matrix.Translation(v) for k,v in offsets.items()}
        centres = {}
        for n,(key,(start,finish)) in enumerate(SENSORS.items()):
            # Lift out of the tray vertically before spreading laterally.
            spread = ease(188+n,221+n)
            start = Vector(start)
            p = start.lerp(Vector(finish),spread)
            p.z = start.z + (finish[2]-start.z)*extract
            rotation = Matrix.Identity(4)
            if key == "Climate":
                rotation = Matrix.Rotation(ease(185,220)*pi,4,(0,1,1))
            centres[key] = p
            trans[key] = Matrix.Translation(p) @ rotation @ Matrix.Translation(-start)
        slide = Matrix.Translation(base)
        for obj,key,initial in parts:
            obj.matrix_world = trans.get(key,slide) @ initial
        bpy.context.view_layer.update()
        def project(p):
            v = world_to_camera_view(scene,camera,p)
            return [round(1600*v.x,1), round(1000*(1-v.y),1)]
        points = {key:project(p) for key,p in centres.items()}
        for key, pos in MARKS.items():
            unit = {"pack":"Cell","pin":"Pin","hose":"Hoses"}.get(key)
            points[key] = project(trans.get(unit,slide) @ Vector(pos))
        (path/f"{frame:03}.json").write_text(json.dumps(points))
        dest = path/f"{frame:03}.png"
        if "--marks" not in args and (not dest.exists() or draft or "--redo" in args):
            scene.render.filepath = str(dest)
            bpy.ops.render.render(write_still=True)
