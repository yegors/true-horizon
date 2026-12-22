"""Cycles studio views of the MK1-B CAD, with illustrative board details and dress wires.
Run in a clean background Blender 5.x process. See README. No images or external assets.
"""
import json
from math import pi, sin, cos, radians
from pathlib import Path
import sys
import struct
import bpy
import bmesh
from mathutils import Vector
sys.path.insert(0,str(Path(__file__).resolve().parent))
import terminals as term
import routes

args = sys.argv[sys.argv.index("--")+1:]
ROOT = Path(args[0]).resolve()
DRAFT = "--draft" in args
SC = bpy.context.scene
SC.unit_settings.system = "METRIC"
SC.unit_settings.scale_length = .001
SC.render.engine = "CYCLES"
SC.cycles.samples = 6 if DRAFT else 40
SC.cycles.use_denoising = True
SC.cycles.max_bounces = 7
SC.cycles.transparent_max_bounces = 8
SC.cycles.use_adaptive_sampling = True
SC.cycles.adaptive_threshold = .015
SC.render.resolution_percentage = 34 if DRAFT else 100
SC.render.image_settings.file_format = "PNG"
SC.view_settings.view_transform = "AgX"
SC.view_settings.look = "AgX - Medium High Contrast"
SC.render.film_transparent = False
prefs = bpy.context.preferences.addons['cycles'].preferences
prefs.refresh_devices()
if any(d.type=="OPTIX" for d in prefs.devices):
    prefs.compute_device_type = "OPTIX"
    for d in prefs.devices:
        d.use = d.type=="OPTIX"
    SC.cycles.device = "GPU"
SC.world = bpy.data.worlds.new("Softbox")
SC.world.use_nodes = True
bg = SC.world.node_tree.nodes["Background"]
bg.inputs[0].default_value = (.78,.87,1,1)
bg.inputs[1].default_value = .3
SC.render.image_settings.color_mode = 'RGB'
M = {}
def material(name,color,rough=.42,metal=0,grain=0,trans=0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    p = nt.nodes.get('Principled BSDF')
    p.inputs["Base Color"].default_value = (*[(int(color[i:i+2],16)/255)**2.2 for i in (0,2,4)],1)
    p.inputs["Roughness"].default_value = rough
    p.inputs["Metallic"].default_value = metal
    p.inputs["Transmission Weight"].default_value = trans
    if grain:
        n = nt.nodes.new("ShaderNodeTexNoise")
        n.inputs["Scale"].default_value = grain
        n.inputs["Detail"].default_value = 2
        tc = nt.nodes.new("ShaderNodeTexCoord")
        b = nt.nodes.new("ShaderNodeBump")
        b.inputs["Strength"].default_value = .17
        b.inputs["Distance"].default_value = .042
        nt.links.new(tc.outputs["Object"],n.inputs["Vector"])
        nt.links.new(n.outputs[0],b.inputs["Height"])
        nt.links.new(b.outputs[0],p.inputs["Normal"])
    M[name]=m

material("shell","2c3945",.39,.03,6)
material("cover","e5e9e5",.4,0,6)
material("clamp","ff651c",.32,0,7)
material("rail","43535c",.43,0,7)
TWO_TONE = "--grey-orange" in args
if TWO_TONE:
    material("graphite","71747a",.46,0,7)
    material("signal","ff6109",.43,0,7)
material("satin","b7c0c4",.29,.86)
material("tin","dde1e1",.19,.88)
material("brass","efba55",.23,.82)
material("socket","171c22",.4)
material("black","0a0f15",.53)
material("rubber","232629",.65,0,8)
material("chip","272a30",.46,.08,22)
material("ink","f2f4ee")
material("etch","adb3b6")
material("pcb","183a32",.33)
material("ada","17212e",.36)
material("redpcb","a32024",.34)
material("imu","425827",.35)
material("trace","808848",.34,.28)
material("cream","d7b68d",.34)
material("film","e6a337",.33,.24)
material("mint","55e898",.4)
material("reg","1253a1",.33)
material("terminal","0c944d",.31)
material("glass","638b95",.11,.06,0,.9)
material("lens","155895",.08,.64)
nt=M["glass"].node_tree
mix=nt.nodes.new("ShaderNodeMixShader")
mix.inputs[0].default_value=.78
nt.links.new(nt.nodes.get("Principled BSDF").outputs[0],mix.inputs[1])
nt.links.new(nt.nodes.new("ShaderNodeBsdfTransparent").outputs[0],mix.inputs[2])
nt.links.new(mix.outputs[0],nt.nodes.get("Material Output").inputs["Surface"])
material("ground","b5c2ce",.62)
material("pipe","e75429",.27,.06,0,.14)
material("static","238cba",.26,.05,0,.16)
for key,c in {"red":"d92220","grey":"454b54","white":"efede2","purple":"ae65dc","yellow":"fed438",
              "cyan":"40d5cd","teal":"28bf64","blue":"315ce5","orange":"ff811d","brown":"8e5638"}.items():
    material(key,c,.31)
GROUP = "Body"
coll = {}
def group(key):
    global GROUP
    GROUP = key
    if key not in coll:
        coll[key] = bpy.data.collections.new(key)
        SC.collection.children.link(coll[key])
group("Body")


def obj(name,data,mat,loc=(0,0,0),bev=0):
    o=bpy.data.objects.new(name,data)
    coll[GROUP].objects.link(o)
    o.location=loc
    if mat and not data.materials:
        data.materials.append(M[mat])
    if bev:
        b=o.modifiers.new("Tool radius","BEVEL")
        b.width=bev
        b.segments=3
        b.limit_method='ANGLE'
        b.harden_normals=True
        b.angle_limit=.46
        o.modifiers.new("Surface normals","WEIGHTED_NORMAL")
    return o


def mesh(name,verts,faces):
    m=bpy.data.meshes.new(name)
    m.from_pydata(verts,[],faces)
    m.update()
    return m


def stl(name,index,mat,bev):
    raw=(ROOT/f"meshes/{index}.stl").read_bytes()
    points,faces={},[]
    for t in struct.iter_unpack('<12fH',raw[84:]):
        f=tuple(points.setdefault(t[i:i+3],len(points)) for i in (3,6,9))
        if len(set(f))==3:
            faces.append(f)
    m=mesh(name,list(points),faces)
    bm=bmesh.new()
    bm.from_mesh(m)
    for e in bm.edges:
        e.smooth = e.calc_face_angle(0)<.44
    for f in bm.faces:
        f.smooth=True
    bm.to_mesh(m)
    bm.free()
    return obj(name,m,mat,bev=bev)


cache={}
def box(name,x,y,z,w,d,h,mat,bev=0,angle=0):
    key=(w,d,h,mat)
    if key not in cache:
        v=[(a*w*.5,b*d*.5,c*h*.5) for c in (-1,1) for a,b in ((-1,-1),(1,-1),(1,1),(-1,1))]
        cache[key]=mesh(name,v,[(3,2,1,0),(4,5,6,7)]+[(i,(i+1)%4,(i+1)%4+4,i+4) for i in range(4)])
    o=obj(name,cache[key],mat,(x,y,z),bev)
    o.rotation_euler.z=radians(angle)
    return o


def cyl(name,x,y,z,r,h,mat,axis='Z',n=36,bev=0):
    key=('c',r,h,mat,n)
    if key not in cache:
        v=[(cos(2*pi*i/n)*r,sin(2*pi*i/n)*r,k*h/2) for k in (-1,1) for i in range(n)]
        f=[tuple(reversed(range(n))),tuple(range(n,2*n))]+[(i,(i+1)%n,(i+1)%n+n,i+n) for i in range(n)]
        m=mesh(name,v,f)
        if n>12:
            for face in list(m.polygons)[2:]:
                face.use_smooth=True
        cache[key]=m
    o=obj(name,cache[key],mat,(x,y,z),bev)
    if axis=='X': o.rotation_euler.y=pi/2
    if axis=='Y': o.rotation_euler.x=pi/2
    return o


def label(body,x,y,z,size,mat='ink',angle=0):
    c=bpy.data.curves.new('Marking','FONT')
    c.body=body
    c.align_x=c.align_y="CENTER"
    c.size=size
    c.space_character=1.1
    c.resolution_u=5
    o=obj(body,c,mat,(x,y,z))
    o.rotation_euler.z=radians(angle)
    return o


def line(name,points,mat,r=.34,bend=2.8):
    # Quadratic bends at the control points, straight tails entering each connector.
    p=[Vector(v) for v in points]
    verts=[p[0]]
    for a,b,c in zip(p,p[1:],p[2:]):
        d=min((a-b).length*.45,(c-b).length*.45,bend)
        u=b+(a-b).normalized()*d
        v=b+(c-b).normalized()*d
        for i in range(9):
            t=i/8
            verts.append((1-t)**2*u+2*t*(1-t)*b+t*t*v)
    verts.append(p[-1])
    cr=bpy.data.curves.new(name,"CURVE")
    cr.dimensions="3D"
    cr.bevel_depth=r
    cr.bevel_resolution=3
    cr.use_fill_caps=True
    s=cr.splines.new("POLY")
    s.points.add(len(verts)-1)
    for cp,v in zip(s.points,verts):
        cp.co=(*v,1.)
    return obj(name,cr,mat)


parts=json.loads((ROOT/"meshes/parts.json").read_text())
materials={"Tray":"shell","Cover":"cover","Window-dock":"rail","Probe-saddle":"clamp","Probe-cap":"clamp",
    "USB-cover":"rubber","Air-well":"shell","Olimex S3":"redpcb","INA228 QT":"ada",
    "WD PA0086C":"pcb","WD link base":"pcb","WD C3 allowance":"cream","EV ICM45686":"imu","mRo RM3100":"pcb",
    "BMP585":"ada","MS5525DSO":"pcb","SDP33 housing":"chip","SHT41 board":"ada","SHT41":"chip",
    "Static cap allowance":"rubber","Lid gasket":"rubber","Air well seal":"rubber","905 nm pane":"glass",
    "Window bond":"black","Probe seal":"rubber","Static port flange":"satin","Static tap":"satin",
    "Fitting":"brass","Static button":"satin","LR1200E2":"chip","Laser plug":"ink",
    "Pitot barrel":"satin","Pitot tip":"satin","Pitot hub":"brass","Spare static outlet":"rubber",
    "Meshnology 1S 3000 mAh 3.7 V":"satin","Cell plug J1 verify mate":"ink",
    "F1 inline fuse allowance":"clamp","U1 Adafruit 4654 MiniBoost Holybro":"ada",
    "Q1 Q2 USB inhibit":"pcb","U2 PCB3007-1 laser switch":"reg",
    "Rear battery switch body":"socket","Rear switch face seal":"rubber",
    "Rear switch bushing":"socket","Rear switch washer":"satin","Rear switch nut":"satin",
    "Rear switch lever":"tin","4 mm locking pin":"brass","Trap allowance":"cream"}
if TWO_TONE:
    for key in ("Tray", "Probe-saddle", "Air-well", "Window-dock"):
        materials[key] = "graphite"
    materials["Cover"] = materials["Probe-cap"] = "signal"
for name,(i,col) in parts.items():
    mat=materials.get(name)
    if name.startswith("Rear switch lug"): mat="brass"
    for k,m in [('Optic','lens'),('USB C','satin'),('SHT socket','ink'),('INA QT','ink'),
                ('RM3100 centre','rubber'),('LR1200E2 ','brass'),
                ('Hose barb','satin'),('SDP33 tube','socket'),('S3 socket','socket')]:
        if name.startswith(k): mat=m
    if not mat: continue
    layer='Body'
    if name in ('Cover','Lid gasket'): layer='Lid'
    if name.startswith("Meshnology"): layer="Cell"
    if name in ('Window-dock','4 mm locking pin'): layer='Dock'
    if name in ('Tray','USB-cover','905 nm pane','Window bond'):
        layer='Enclosure'
    if name.startswith('SHT') or name in ('Air-well','Air well seal'): layer='Air sampler'
    if name=='Static cap allowance': layer='Barometer cap'
    if name.startswith(('Pitot ','Spare static','Probe seal')): layer='Probe'
    if name.startswith(('mRo RM3100','RM3100 centre')): layer='Compass'
    group(layer)
    part=stl(name,i,mat,.15 if name in ('Tray','Cover','USB-cover','Probe-saddle','Probe-cap','Window-dock') else .06)
    if name=="Cover" and not TWO_TONE:
        part.data.materials.append(M["shell"])
        for f in part.data.polygons:
            if f.center.x>108 and abs(f.center.y)<9 and abs(f.center.z-47.4)<.02:
                f.material_index=1


def bolt(x,y,z):
    cyl("Socket screw",x,y,z+1,2.84,2,'satin',bev=.35)
    cyl("Broach",x,y,z+2.01,1.22,.03,'black',n=6)
    cyl("Seat",x,y,z+2.03,.88,.02,'chip',n=6)


group("Cell")
for name,(pts,r,col) in routes.power().items():
    if name.startswith("Cell lead"): line(name,pts,col,r,4)
for y in (-17.25,17.25):
    box("Pack edge tape",49,y,40,62,1.55,9.8,"film",.6)
box("Protection end wrap",18.85,0,40,4.9,34,10.03,"pcb",.94)
for i in range(18):
    box("Fold",18.8,-15+i*1.75,45.045,4.3,.17,.1,"etch",.03)
box("Pack sleeve",50.6,0,44.98,58.8,32,.15,"ink",.07)
box("Pack band",50.6,10.3,45.08,58.8,10,.1,"mint",.04)
label("Meshnology",42,10.2,45.2,5.8,"black")
label("1S   LiPo",69.6,10,45.2,2.5,"black")
label("3000",38.7,-1.4,45.2,10.9,"black")
label("mAh",56.4,-3,45.2,4.1,"black")
box("Ratings",70,0,45.1,16.4,8.6,.09,"mint",.04)
label("3.7 V",70,1.65,45.2,4,"black")
label("11.1 Wh",70,-2.1,45.2,2.5,"black")
label("Lithium Rechargeable Battery",50,-8.1,45.2,2.74,"black")
label("Do not crush, bend or puncture",49,-12.3,45.2,2.45,"red")
for x in term.STRAPS:
    box("Soft retainer",x,0,34.66,8,38,.63,"rubber",.21)
    for y in (-18.75,18.75):
        box("Side strap",x,y,39.55,8,.64,10,"rubber",.23)
for item in coll["Cell"].objects:
    if not item.name.startswith(("Cell lead","Meshnology 1S")):
        item.location.y+=term.CELL_Y
group("Lid")
posts = [(14,-37.5),(14,37.5),(76,-37.5),(85,37.5),(188,-37.5),(188,37.5)]
for x,y in posts:
    bolt(x,y,48)
group("Enclosure")
for x,y in posts:
    cyl("Heat set insert",x,y,45.35,2.01,1.12,"brass",bev=.06)
    cyl("M3",x,y,45.92,1.36,.04,"black")
group("Body")
for y in (-7.4,7.4): bolt(224,y,36.371)
cyl("Bore",291.01,0,30.186,.82,.02,"black",'X')
for x in (240,241,242): cyl("Static ports",x,0,32.68,.32,.025,'black')
for y,r in [(10.4,3.5),(20.4,4.75)]:
    cyl("Matte baffle",4.2,y,12.46,r+.31,2.12,'black','X',bev=.14).rotation_euler.y=pi/2-radians(10)
    cyl("Lens",3,y,12.24,r-.35,.38,'lens','X',bev=.14).rotation_euler.y=pi/2-radians(10)

group("Components")
def cap(x,y,z,w=1.45,mat="cream",angle=0):
    box("Ceramic",x,y,z+.28,w*.7,w*.49,.48,mat,.055,angle)
    for a in (-1,1):
        box("Fillet",x+a*w*.42*cos(radians(angle)),y+a*w*.42*sin(radians(angle)),z+.24,w*.21,w*.51,.47,'tin',.035,angle)


def ic(x,y,z,w,d,n,legend=""):
    box("IC "+legend,x,y,z+.56,w,d,1.1,'chip',.12)
    cyl("Index",x-w*.34,y+d*.32,z+1.12,.145,.022,"black")
    for a in (-1,1):
        for j in range(n):
            py=y+(j-(n-1)*.5)*d/(n+.25)
            box("Lead",x+a*(w/2+.18),py,z+.23,.75,d/(n+.25)*.47,.34,"tin",.05)
    if legend: label(legend,x,y,z+1.122,min(d*.4,w*1.35/len(legend)),"etch")


def header(x,y,z,n,m,h=5):
    box("Header",x,y,z+1.19,2.54*n,2.54*m,2.39,"socket",.12)
    for i in range(n):
        for j in range(m):
            px,py=x+2.54*(i-(n-1)/2),y+2.54*(j-(m-1)/2)
            box("Pin",px,py,z+h/2,.63,.63,h,"brass",.09)


def hole(x,y,z,r):
    cyl("Annulus",x,y,z+.021,r,.036,'brass')
    cyl("Plating",x,y,z+.05,r*.7,.024,'black')


def row(x,y,z,count,pitch=2.54):
    for i in range(count): hole(x+pitch*i,y,z,.87)


# S3, USB bridge, RF shield, antenna and header breakouts.
box("Module",43,-16,12,25,18,.8,"ada",.2)
box("RF shield",41,-16,13.6,19.5,16.5,2.4,"satin",.48)
label("ESP32-S3",41,-14.5,14.81,1.88,"chip")
label("WROOM-1   N8R8",41,-17.1,14.82,1,"chip")
for (row_no,i),(net,_) in term.HEADER.items():
    x,y=term.host(row_no,i)
    hole(x,y,11.6,.87)
    cyl("Solder",x,y,11.77,.54,.26,"tin",bev=.09)
    box("Pin",x,y,12.25,.54,.54,1.1,"brass",.07)
    if i in (1,22):
        label(str(i),x,y+(-1.4 if row_no==1 else 1.4),11.65,.84)
for i in range(16):
    box("Castellation",31+i*1.32,-25,12.08,.58,1.3,.54,"satin")
    box("Castellation",31+i*1.32,-7,12.08,.58,1.3,.54,"satin")
for i in range(6):
    box("RF meander",53.4,-22+2.35*i,12.41,3.3,.57,.032,"brass")
    if i<5: box("RF meander",51.98+2.84*(i%2),-20.825+2.35*i,12.41,.46,2.39,.032,"brass")
ic(16.4,-21,11.6,5,7,8,"CH340")
ic(24,-12.5,11.6,3.1,3.4,4,"LDO")
for i in range(8): cap(11+i*2.4,-6.5,11.6,1.35,"cream" if i%3 else "black",90)
for i in range(4): cap(22+i*2,-20,11.6,1.2,"black",90)
for y in (-10,-22):
    box("USB insert",1.47,y+(-1 if y<-15 else 1),13.22,.08,7.8,2.35,"socket",.035)
    box("Button",11,y,12.28,3.05,4,1.3,"satin",.2)
    cyl("Switch top",11,y,13.48,1.24,1.34,"black",bev=.14)
box("JST battery",25,-24.2,13.6,6.9,4.4,4,"ink",.35)
label("OLIMEX",18.9,-14.85,11.63,1.4)
label("S3",28,-16,11.63,1.7)

# 4654 JP1 viewed from the component side, with the pads at left.
for s,(x,y) in term.BOOST.items():
    hole(x,y,7.6,.87)
    label(s,x+2.25,y,7.66,.83)
box("1 uH",96.4,27,9.6,5,5,4,"grey",.32)
label("1R0",96.4,27,11.65,1.55)
ic(96.4,22.6,7.6,2,1.65,3,"23")
for x,y in [(94,21.3),(94,23.5),(100.3,27.2),(100.3,25.1),(100.3,22.9)]:
    cap(x,y,7.6,1.45)
label("MiniBoost",103,25,7.66,1.43,angle=90)
label("4654",96.5,20.2,7.65,1.04)
ic(76.5,10,7.6,2.8,3.1,3,"U2")
for n,(s,x,y) in term.SWITCH.items():
    hole(x,y,7.6,.8)
    label(str(n),x+(.97 if n>3 else -.97),y+.82,7.66,.74)
label("22918",76.5,12.68,7.66,1.01)
cap(76.5,7.55,7.6,1.7)
for i,y in enumerate((12.6,7.4),1):
    box("ZVNL110A",89.5,y,10.3,4.7,3.8,5.4,"socket",.46)
    label("Q"+str(i),89.5,y,13.04,1.53)
    for x in (86.5,92.5): hole(x,y,7.6,.71)
    cap(86.75,y+1.65,7.6,1.1)
label("F1",28,22,29.66,1.8)
label("J1",29,31,28.43,1.7,"black")
# INA228 and watchdog carrier.
group("Current")
ic(53,12,7.6,3,3.3,5,"228")
box("Shunt",53,16.6,8.1,6,2.6,.97,"socket",.2)
for x in (50.35,55.65): box("Shunt pad",x,16.6,8.11,1.32,2.68,1,"satin",.06)
label("R015",53,16.6,8.62,1)
label("INA228",46.25,22.4,7.65,1.33)
box("Screw terminal",53,22,11.9,10.75,6.8,8.58,"terminal",.3)
for x,net in term.SHUNT.items():
    cyl("Socket",x,22,16.21,1.44,.04,"black")
    cyl("Terminal",x,22,16.26,1.16,.15,"tin",bev=.04)
    box("Driver slot",x,22,16.35,2.2,.32,.025,"black",angle=25)
    label(net,x,19.72,16.21,.89)
for x in (42.7,63.3):
    hole(x,23,7.6,1.8)
    for y in (14.5,15.5,16.5,17.5): box("QT contact",x, y,10.62,2,.31,.023,"satin")
for x in (47,49,57,59): cap(x,12,7.6,1.16,"black",90)
for name in ("INA228","BMP585"):
    group("Current" if name=="INA228" else "Static")
    for net,x,y,z in term.breakout(name):
        hole(x,y,z,.84)
        label(net,x,y+1.64,z+.06,.78)
group("Components")
label("BATTERY",7.1,-14.7,30.04,1.62)
label("TOGGLE",7.1,-17.25,30.04,1.62)
for y,tag in ((-13,"1"),(-16,"2"),(-19,"3")):
    label(tag,11.6,y,30.04,1.16)
box("STWD100NYWY3F",74.25,25,8.22,1.66,2.95,1.24,"chip",.08)
for n,(net,x,y) in term.WATCH.items():
    box("WD "+net,x,y,7.715,.74,.40,.23,"tin",.04)
    hole(70.44 if n<4 else 78.06,25+(y-25)*2.54/.95,7.6,.80)
    label(str(n),72.02 if n<4 else 76.48,25+(y-25)*2.54/.95,7.69,.77)
cyl("Mark 1",73.8,25.98,8.85,.13,.026,"etch")
label("WNY",74.25,25,8.86,.74,"etch",angle=90)
label("STWD100",74.25,27.7,7.64,.87)
label("C3",74.25,19.45,12.04,1.05,"black")
header(82.6,25,7.6,1,2,7.8)
box("Run jumper",82.6,25,13.0,2.7,5.15,5.8,"socket",.18)
label("RUN",82.6,25,15.95,1.01,angle=90)

# TDK board. Four holes, trace fan, right-angle connector, dual jumper banks.
group("Motion")
for x in (113.5,132.55):
    for y in (-19.525,-.475):
        hole(x,y,8.6,2.15)
for j in range(10):
    y=-10+(j-4.5)*2.54
    for x in (97.4,100):
        hole(x,y,8.6,.94)
        h=11.32 if x==97.4 else 13.86
        box("Bent pin",x,y,(h+8.6)/2,.61,.61,h-8.6,"brass",.085)
        box("Bent pin",(x+90)/2,y,h,x-90+.58,.61,.61,"brass",.08)
    line("TDK trace",[(100,y,8.625),(102,y,8.625),(105,-10+(j-4.5)*.66,8.625),(107,-10+(j-4.5)*.66,8.625)],"trace",.092,.3)
box("TDK 2x10",94,-10,12.4,2.4,25.4,5.2,"socket",.17)
for i in range(7):
    y=-10+(i-3)*1.15
    line("Breakout trace",[(109,-10+(i-3)*.55,8.64),(112,y,8.64),(120,y,8.64),
                            (123+abs(i-3)*1.4,-10+(i-3)*1.86,8.64)],"trace",.098,.32)
    hole(123+abs(i-3)*1.4,-10+(i-3)*1.86,8.6,.59)
for y in (-28,8):
    header(118,y,8.6,5,2,8.4)
    for i in (0,3):
        box("Jumper shunt",112.92+i*2.54,y,14.5,2.43,4.94,5.7,"black",.17)
        for j in (-1,1): box("Jumper contact",112.92+i*2.54,y+j*1.27,17.36,.9,.94,.028,"brass")
    for i in range(5): cap(110+i*2.4,y+(4 if y<0 else -4),8.6,1.4,"cream",90)
header(131,6.3,8.6,2,3,7.7)
ic(107.4,-10,8.6,2.5,3,0)
ic(119,1,8.6,3,3,4)
ic(125,1,8.6,3,3,4)
for i in range(5):
    cap(106+i*2,-15,8.6,1.1,"black" if i%2 else "cream")
    cap(104+i*1.5,-6,8.6,1.1,"cream",90)
for y in (6,-26):
    box("Selector",102,y,9.8,5,3.8,2.3,"tin",.2)
    box("Slider",101.2,y,11.7,2,2.5,2,"black",.15)
label("TDK   /   EV  ICM-45686",121,-22.5,8.65,1.34)
label("CN1",103,-.55,8.65,1.16)
label("VDD   VDDIO",106,1,8.65,1.1)
group("Wires")
for j in range(10):
    for h in (11.32,13.86):
        box("CN1 plug",83.1,-10+(j-4.5)*2.54,h,18.9,2.48,2.48,"socket",.19)
group("Components")

# Pressure instruments, static fitting and magnetometer.
group("Static")
for x in (114.8,135.2):
    box("QT",x,26.5,9.16,5,6,3.1,"ink",.21)
    hole(x,32.2,7.6,1.56)
ic(125,26.5,7.6,3.25,3.25,0)
cyl("Pressure inlet",125,26.5,8.76,.34,.1,"black")
label("BMP585",125,33,7.65,1.52)
for x in (119,131): cap(x,29.4,7.6)
group("Primary")
box("Sensor base",153.25,-21.5,8.24,12.5,7.9,1.28,"black",.28)
box("Transducer",153.25,-21.5,10.14,12.4,7.85,2.52,"chip",.32)
label("MS5525DSO",152,-27.3,7.67,1.57)
for x,y in ((156.5,-22.85),(150,-20.15)):
    cyl("MS5525 channel",x,y,13.2,1.25,3.6,"socket","Z",bev=.1)
    cyl("MS5525 barb",x,y,16.2,1.5,2.4,"chip","Z",bev=.23)
    cyl("MS5525 opening",x,y,17.42,.4,.04,"black")
for i in range(5): cap(145+i*2.6,-29.5,7.6,1.5,"cream" if i%2 else "black")
box("GH socket",142.7,-20,9.6,3.4,7,4,"ink",.26)
for x in (143,159):
    hole(x,-29.9,7.6,1.09)
group("Secondary")
label("SDP33",160,18.8,15.63,1.84,"etch")
for x in (147.2,172.8):
    cyl("Rubber bush",x,9.5,8.13,2.46,.27,"rubber")
    cyl("Bushing bore",x,9.5,8.3,1.35,.1,"black")
for y in (7.35,11.65): cyl("Opening",160,y,15.42,.4,.04,"black")
box("SDP connector",160,24.65,10.7,7,1.5,3.2,"ink",.16)
for j in range(4):
    box("Cable contact",160+(j-1.5)*1.25,24.65,12.34,.38,1.3,.06,"brass")
    group("Primary")
    box("Cable contact",142.7,-20+(j-1.5)*1.25,11.62,1.72,.38,.06,"brass")
    group("Secondary")
group("Compass")
ic(199.3,.7,7.35,3,3,0,"PNI")
for x,y,w,d,h in ((198.1,-3.5,6,2.1,2.15),(202.9,1,2.1,6,2.15),(194.35,.6,3.5,3.5,6.7)):
    box("RM3100 coil",x,y,7.35+h/2,w,d,h,"chip",.22)
    for a in (-1,1):
        box("Coil end",x+a*(w-.67)/2 if w>d else x,y+a*(d-.67)/2 if d>=w else y,
            7.35+h/2,.67 if w>d else w,d if w>d else .67,h+.025,"satin",.1)
label("RM3100",198.1,-3.5,9.52,1.12)
for i,(net,_,_,_) in term.MAG.items():
    box("RM3100 "+net,*term.compass(i),5.97,1.5,1.5,.06,"brass",.03)
group("Components")
for i in range(4): cyl("NPT",110,28.5+1.55*i,27.5,8.9,.75,"satin","Y",bev=.11)
cyl("Hex",110,23,27.5,6.55,5,"brass","Y",6,.23)
cyl("Static bore",110,42.98,27.5,.82,.03,"black","Y")
group("Range")
for x in (6.3,27.7):
    for y in (6.2,25.8):
        z=19.37+(x-5)*.1763
        cyl("Laser screw",x,y,z,.84,.17,"satin").rotation_euler.y=radians(-10)
label("LR1200E2",16,17,21.41,2.17,"etch").rotation_euler.y=radians(-10)
label("905 nm",16,13.45,21.41,1.21,"etch").rotation_euler.y=radians(-10)

group("Hoses")
# Read the same pressure branch layout as the mechanical model, smoothing its junctions.
import types
sys.path.insert(0,str(Path(__file__).resolve().parent))
sys.modules.setdefault("cadquery",types.ModuleType("cadquery"))
import routes
routes.tube=lambda pts,r:(pts,r)
for name,((pts,r),rgb) in routes.plumbing(30.1855).items():
    line(name,pts,{"#f6532f":"pipe","#299afa":"static","#d7b68d":"cream"}[rgb],r,7)
    if name.startswith("R "):
        mid=(Vector(pts[0])+Vector(pts[-1]))*.5
        cyl("Reducer collar",*mid,3.05,2,"cream","Y" if name=="R total reducer" else "X",bev=.23)
for x,y,z in ((180,-24,13),(125,4,35),(190,4,29)):
    cyl("Tee",x,y,z,2.55,6.5,"cream",'X',bev=.32)
    cyl("Branch",x,y,z,2.38,6.5,"cream",'Y',bev=.32)
group("Wires")
import looms
looms.dress(line,box)
group("Air sampler")
first_detail = len(coll["Air sampler"].objects)
for i,(net,x,y,z) in enumerate(term.breakout("SHT41")):
    x,z=x-term.WELL_SHIFT[0],z-term.WELL_SHIFT[2]
    cyl("QT plated pad",x,36.21,z,.89,.05,"brass","Y")
    cyl("QT drill",x,36.25,z,.59,.04,"black","Y")
    label(net,x,36.27,25,.79).rotation_euler=(pi/2,0,pi)
    if i<4:
        box("Bus passive",150+i*2.2,36.53,29.25,1.36,.59,.68,"satin",.1)
        box("Bus passive",150+i*2.2,36.64,29.25,.86,.59,.7,"chip",.08)
for x in (144.5,165):
    for z in (26.7,38.9):
        cyl("Plated edge",x,36.21,z,1.68,.045,"brass","Y")
        cyl("SHT mounting bore",x,36.26,z,1.27,.046,"black","Y")
    for i in range(4):
        box("Socket pin",x,39.23,31.3+i,2,.09,.31,"satin")
for x in (150,159):
    for j in range(3):
        line("I2C track",[(x,36.245,26.6),(x,36.245,30.5-j*.55),
                          (154.7,36.245,33.3-j*.45)],"trace",.08,.12)
        x+=.42
cyl("Sensing film",154.75,36.91,32.75,.39,.09,"grey","Y")
label("SHT41",154.8,36.27,39.4,1.72).rotation_euler=(pi/2,0,pi)
for detail in list(coll["Air sampler"].objects)[first_detail:]:
    detail.location += Vector(term.WELL_SHIFT)
# Keep the original still-view visibility controls. The film moves these
# details as rigid units with the respective imported sensor meshes.
for sensor in ("Current","Motion","Static","Primary","Secondary","Range"):
    for detail in list(coll[sensor].objects):
        detail["sensor"] = sensor
        coll["Components"].objects.link(detail)
        coll[sensor].objects.unlink(detail)
group("Studio")
box("Sweep",110,0,-5,4000,4000,3.98,"ground")
def point(o,to):
    o.rotation_euler=(Vector(to)-o.location).to_track_quat('-Z','Y').to_euler()
for i,(loc,sz,pow,col) in enumerate([
    ((40,-165,315),250,1500000,(1,.94,.87)),
    ((238,245,220),170,1310000,(.82,.9,1)),
    ((-120,80,125),145,720000,(.9,.94,1)),
    ((350,-80,95),125,360000,(1,.88,.74))]):
    light=bpy.data.lights.new("Panel","AREA")
    light.shape='DISK'
    light.size=sz
    light.energy=pow
    light.color=col
    o=obj("Panel",light,None,loc)
    point(o,(110,0,12))
cam=bpy.data.cameras.new("Inspection")
cam.type='ORTHO'
cam.clip_end=3000
SC.camera=obj("Camera",cam,None)
views={
    "battery":((103,0,18),(-.13,-.47,1),248,3400,1930,("Lid",)),
    "cell":((49,9,33),(-.14,-.31,1),109,2600,1740,("Lid","Dock","Enclosure")),
    "pod":((136,-7,22),(.53,-1,.77),330,3200,1890,()),
    "inside":((133,-7,20),(.04,-.24,1),345,3600,1880,("Lid",)),
    "wiring":((98.5,0,14),(0,-.002,1),230,4000,1824,("Lid","Enclosure","Dock")),
    "motion":((107,-6,11),(.12,-.54,1),88,2600,1820,("Lid","Enclosure","Dock")),
    "power":((45,1,15),(-.13,-.39,1),129,2700,2030,("Lid","Enclosure","Dock")),
    "pressure":((167,0,13),(.2,-.31,1),128,2700,2030,("Lid","Enclosure","Dock")),
    "rear":((30,0,21),(-1,.47,.36),147,2500,1690,()),
    "vent":((96,41,23),(.025,1,.12),209,3100,1340,()),
    "flow":((148,20,25),(0,1,.025),333,3320,990,()),
    "humidity":((57,36,21),(-.22,1,.22),59,2400,1480,("Body","Components","Lid","Enclosure","Dock","Hoses","Barometer cap","Wires")),
    "boards":((98.5,0,12),(0,-.001,1),230,4000,1864,("Lid","Enclosure","Dock","Wires","Hoses","Barometer cap","Probe")),
    "compass":((198,0,9),(.28,-.4,1),23,2280,1640,("Lid","Enclosure","Dock","Hoses","Barometer cap","Probe","Body","Components","Air sampler")),
}
for col in list(SC.collection.children):
    if col.name not in coll: col.hide_render=True
if "--showcase" in args:
    import showcase
    showcase.render(SC, coll, M, ROOT, DRAFT, args[1:])
for name in args[1:]:
    if "--showcase" in args: break
    if name not in views: continue
    target,angle,width,x,y,hidden=views[name]
    for key,c in coll.items():
        c.hide_render=key in hidden
    coll["Cell"].hide_render=name not in ("battery","cell","pod","rear","vent","flow")
    cam.ortho_scale=width
    SC.camera.location=Vector(target)+Vector(angle).normalized()*570
    point(SC.camera,target)
    SC.render.resolution_x=x
    SC.render.resolution_y=y
    SC.render.filepath=str(ROOT/(name+("-draft" if DRAFT else "")+".png"))
    bpy.ops.render.render(write_still=True)
