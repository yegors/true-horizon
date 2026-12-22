"""Photographic views of the same assembly used by render.py and the bench guide."""
from mathutils import Vector
import bpy


# Target, direction toward camera, field width at focus (mm), lens (mm), hidden groups.
OPEN = ("Lid", "Cell")
VIEWS = {
    "hero": ((137,-6,21), (.78,-1,.65), 333, 79, ()),
    "lift": ((126,-17,69), (.36,-1,.58), 392, 108, ()),
    "internals": ((108,-3,20), (-.18,-.46,1), 284, 85, OPEN),
    "tail": ((34,0,24), (-1,.71,.34), 166, 89, ()),
    "pitot": ((171,-1,26), (.33,-.39,1), 122, 86, OPEN),
    "pack": ((100,0,25), (.22,-.53,1), 248, 87, ("Lid",)),
    "silicon": ((59,0,15), (-.18,-.52,1), 134, 88, OPEN+("Enclosure","Dock")),
    "dock": ((106,-41,20), (-.66,-1,.62), 167, 83, ("Lid","Cell")),
}


def render(scene, groups, materials, folder, draft, args):
    studio = groups["Studio"]
    for item in studio.objects:
        if item.type == "LIGHT":
            item.hide_render = True
    # Keep the ground just under the base of the angled shoe.
    bpy.data.objects["Sweep"].location.z = -5.02
    floor = materials["ground"].node_tree.nodes.get("Principled BSDF")
    floor.inputs["Base Color"].default_value = (.013,.022,.039,1)
    floor.inputs["Roughness"].default_value = .37
    world = scene.world.node_tree.nodes["Background"]
    world.inputs[0].default_value = (.23,.33,.48,1)
    world.inputs[1].default_value = .18
    scene.render.use_persistent_data = True
    scene.render.resolution_x = 3200
    scene.render.resolution_y = 2000
    scene.render.resolution_percentage = 25 if draft else 100
    scene.cycles.samples = 6 if draft else 96
    scene.cycles.adaptive_threshold = .009
    scene.cycles.sample_clamp_indirect = 5
    scene.view_settings.exposure = -.42
    # Long strip lights trace the moulded edge, brushed metal and probe.
    def strip(name, at, target, width, height, watts, tint):
        lamp = bpy.data.lights.new(name, "AREA")
        lamp.shape = 'RECTANGLE'
        lamp.size, lamp.size_y = width, height
        lamp.energy, lamp.color = watts, tint
        panel = bpy.data.objects.new(name, lamp)
        studio.objects.link(panel)
        panel.location = at
        panel.rotation_euler = (Vector(target)-Vector(at)).to_track_quat('-Z','Y').to_euler()

    strip("Porcelain", (44,-115,262), (85,0,12), 238,108,1130000,(1,.92,.84))
    strip("Cold rim", (133,132,120), (125,0,33), 310,32,1190000,(.42,.72,1))
    strip("Copper", (336,-4,70), (219,0,26), 60,115,400000,(1,.51,.22))
    strip("Edge", (-67,51,96), (25,0,15), 56,98,390000,(.58,.78,1))
    strip("Dock fill", (175,-194,42), (104,-42,16), 202,32,321000,(.65,.81,1))
    camera = scene.camera
    cam = camera.data
    cam.type = "PERSP"
    cam.sensor_width = 36
    cam.clip_start, cam.clip_end = .1, 5000
    if "--film" in args:
        import explode
        return explode.render(scene, groups, folder, draft, args)
    views = VIEWS
    if "--grey-orange" in args:
        # Preserve the filament colours under the strip lights.
        scene.view_settings.look = "None"
        scene.view_settings.view_transform = "Khronos PBR Neutral"
        scene.view_settings.exposure = -1.05
        materials["signal"].node_tree.nodes["Principled BSDF"].inputs["Specular IOR Level"].default_value = .19
        bpy.data.lights["Cold rim"].energy *= .66
        bpy.data.lights["Cold rim"].color = (.77,.87,1)
        bpy.data.lights["Copper"].energy *= .62
        bpy.data.lights["Edge"].energy *= .7
        views = dict(VIEWS, outboard=((134,3,22), (.83,1,.59), 338, 86, ()))
    chosen = [a for a in args if a in views] or list(VIEWS)
    for name in chosen:
        target, direction, width, lens, hidden = views[name]
        for key, group in groups.items():
            group.hide_render = key in hidden
        # Displace only the removable subassemblies in the exploded view.
        offsets = {}
        if name == "lift":
            for key, shift in (("Lid",(0,0,101)), ("Cell",(0,-14,51)), ("Dock",(0,-40,0))):
                for part in groups[key].objects:
                    offsets[part] = part.location.copy()
                    part.location += Vector(shift)
                    if part.name == "4 mm locking pin":
                        part.location.x -= 72
        distance = width*lens/cam.sensor_width
        cam.lens = lens
        camera.location = Vector(target) + Vector(direction).normalized()*distance
        camera.rotation_euler = (-Vector(direction)).to_track_quat('-Z','Y').to_euler()
        cam.dof.use_dof = name not in ("lift","internals","pack")
        cam.dof.focus_distance = distance
        cam.dof.aperture_fstop = .08
        prefix = "grey-orange-" if "--grey-orange" in args else ""
        scene.render.filepath = str(folder/(prefix+name+("-draft" if draft else "")+".png"))
        bpy.ops.render.render(write_still=True)
        for part, loc in offsets.items():
            part.location = loc
