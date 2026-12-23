"""MK2 Camera flight pod. Millimetres, +X forward, +Z up. Packaging study only.
Generate in a scratch folder, check the exported meshes, then copy the reviewed files.
"""
import json
import math
import sys
from pathlib import Path

import cadquery as cq

TAIL, NOSE = -156., 128.
WALL, ROOF, KEEL, HALF = 2., -3.5, -62., 41.
AXIS, PROBE, STATIC = -23., -46.5, 55.
# The SHT41 breathes only through the aft pocket. All pressure taps are forward.
VENT = (-60., -39.)
LID_POSTS = [(x,y) for x in (-70.8,-10.,36.,89.) for y in (-35.,35.)]
FEET = [(x,y) for x in (-81.,-48.,-22.,21.,62.) for y in (-28.5,28.5)]

def box(x0,x1,y0,y1,z0,z1):
    return cq.Workplane().box(x1-x0,y1-y0,z1-z0).translate(((x0+x1)/2,(y0+y1)/2,(z0+z1)/2))

def block(x,y,z,length,width,height,r=0):
    b = box(x-length/2,x+length/2,y-width/2,y+width/2,z,z+height)
    return b.edges("|Z").fillet(r) if r else b

def cyl_x(x0,x1,r,y=0.,z=0.):
    return cq.Workplane("YZ").circle(r).extrude(x1-x0).translate((x0,y,z))

def cyl_y(y0,y1,r,x=0.,z=0.):
    return cq.Workplane("XZ").circle(r).extrude(y0-y1).translate((x,y0,z))

def cyl_z(z0,z1,r,x=0.,y=0.):
    return cq.Workplane().circle(r).extrude(z1-z0).translate((x,y,z0))

def ring(x,inset):
    # Flat static-port lands between x=-72 and x=64. The tail contracts on three sides.
    aft = max(0,(-72-x)/84)**2
    nose = max(0,(x-64)/64)**3
    w = HALF-28*aft-20*nose-inset
    top,low = -inset,KEEL+28*aft+8*nose+inset
    rt,rb = 6-inset, 19-10*aft-4*nose-inset
    d = 1-2**-.5
    return (cq.Workplane("YZ",origin=(x,0,0))
            .moveTo(-w+rt,top).lineTo(w-rt,top)
            .threePointArc((w-rt*d,top-rt*d),(w,top-rt)).lineTo(w,low+rb)
            .threePointArc((w-rb*d,low+rb*d),(w-rb,low)).lineTo(-w+rb,low)
            .threePointArc((-w+rb*d,low+rb*d),(-w,low+rb)).lineTo(-w,top-rt)
            .threePointArc((-w+rt*d,top-rt*d),(-w+rt,top)).close().val())

def skin(inset=0):
    def span(a,b,n):
        return cq.Workplane().add(cq.Solid.makeLoft(
            [ring(a+(b-a)*i/n,inset) for i in range(n+1)]))
    return span(TAIL+inset,-72,5).union(span(-72,64,1)).union(span(64,NOSE-inset,6))

def enclosure():
    outer = skin()
    sh = outer.intersect(box(-160,130,-45,45,-65,ROOF)).cut(skin(WALL))
    lid = outer.intersect(box(-160,130,-45,45,ROOF,1))
    for x,y in LID_POSTS:
        boss = cyl_z(-41,ROOF,4.3,x,y).union(block(x,math.copysign(38,y),-41,8.6,6,37.5))
        sh = sh.union(boss.intersect(outer)).cut(cyl_z(-15,-3,1.95,x,y))
        lid = lid.cut(cyl_z(-4,1,1.65,x,y)).cut(cyl_z(-1.4,1,3,x,y))
    # Leave a 1.8 mm roof between transverse ribs, solid under the socket and tether.
    for x0,x1,w in ((-122,-91,23),(-69,-42,29),(-39,-21,29),(36,62,29),(65,97,27),(100,117,17)):
        lid = lid.cut(block((x0+x1)/2,0,-4,x1-x0,2*w,2.2,4))
    # Top socket and separate anti-rotation locator. The mount is a fit reference.
    rim = cyl_z(-.2,2,18).union(box(0,28,-6,6,-.2,2)).union(cyl_z(-.2,2,6,28))
    lid = lid.union(rim).union(cyl_z(-8,-3,7)).cut(cyl_z(-9,3,4.1)).cut(cyl_z(-2,3,2.6,28))
    lid = lid.union(box(-88,-72,-5,5,-.1,7).edges("|Y and >Z").fillet(3)).cut(box(-84,-76,-6,6,1.5,4.5))
    # Camera rebate: leave an actual shoulder behind the pane.
    sh = sh.union(cyl_x(124,127,17,z=AXIS)).cut(cyl_x(123,130,12.8,z=AXIS))
    sh = sh.cut(cyl_x(126,130,15.3,z=AXIS))
    sh = sh.union(cyl_x(110,127,4.7,z=PROBE)).cut(cyl_x(100,130,2.7,z=PROBE))
    # Open-top saddle over the pitot and guides for the forward camera.
    for x in (71,110):
        for y in (-12,12):
            sh = sh.union(block(x,y,-62,5,7,25.5).intersect(outer))
            sh = sh.union(block(x,math.copysign(15,y),-38,5,1.8,20))
    # Support the independent camera supply on a shelf alongside the camera.
    sh = sh.union(box(70,100,17,40,-36,-34).intersect(outer))
    # Downward range window, with an internal shoulder and a step for glass.
    sh = sh.union(block(0,-8,-61,34,23,5,2))
    sh = sh.cut(block(0,-8,-64,28,17,4.6)).cut(block(0,-8,-61,22,11,7))
    # Paired static taps and a rear bushing for the existing 4.8 mm toggle.
    for side in (-1,1):
        sh = sh.union(cyl_y(*sorted([33*side,40*side]),3.7,STATIC,-15))
    sh = sh.cut(cyl_y(-43,43,.8,STATIC,-15)).cut(cyl_x(-160,-151,2.4,z=-16))
    # Air well vents aft of both taps. The small feed must be sealed around the lead.
    cup = box(-66,-33,-40,-31.9,-32,ROOF).cut(box(-64,-35,-41,-33.5,-30,0))
    sh = sh.union(cup).cut(cyl_y(-35,-31,1.8,-61,-26))
    for a in (-60,-52,-44):
        for z in (-23,-17,-11):
            sh = sh.cut(box(a,a+5,-42,-38,z,z+1.8))
    # Blind mounting pillars. Top bridges share the deck's fastener centres.
    for x,y in FEET:
        sh = sh.union(cyl_z(-62,-46,3.2,x,y).intersect(outer)).cut(cyl_z(-54,-45,1.4,x,y))
    # Tail shelf for the compass, away from the converters.
    sh = sh.union(box(-139,-119,-6,11,-50,-34).intersect(outer))
    return sh,lid

def carriers():
    deck = block(-12.5,0,-46,157,62,2,3)
    deck = deck.cut(block(0,-8,-47,27,16,4,1))
    # Weight relief and accessible lacing slots. No copper on any carrier.
    for x,y,l,w in ((-60,-13,44,17),(-70,16,13,9),(0,18,16,9),
                    (36,16,12,9),(44,-13,10,14),(-20,1,6,33)):
        deck = deck.cut(block(x,y,-47,l,w,4,2))
    for x in (-75,-44):
        for y in (-24,-3):
            deck = deck.cut(block(x,y,-47,3,7,4,1))
    # Holes for the SDP33 ears and paired cable tie routes alongside the small boards.
    for x in (31.2,56.8):
        deck = deck.cut(cyl_z(-47,-43,1.65,x,-13))
    for x,y in ((-86,14),(-57,14),(-42,16),(-24,14),(-14,18),(15,18),(24,15),(50,15)):
        deck = deck.cut(block(x,y,-47,1.8,6,4,.6))
    motion = block(0,0,-25,53,62,2,3).cut(block(-11,0,-26,10,32,4,3)).cut(block(7.8,0,-26,10,32,4,3))
    for y in (-35,35):
        motion = motion.cut(cyl_z(-27,-21,5.5,-10,y))
    for x,y in LID_POSTS:
        deck = deck.cut(cyl_z(-47,-43,5.5,x,y))
    # Body holes in the measured evaluation board pattern. Plug space extends aft.
    for x in (-1.5,17.55):
        for y in (-9.525,9.525):
            motion = motion.cut(cyl_z(-26,-22,1.65,x,y))
    # Battery is removable independently of the motion board, with two strap slots per band.
    tray = block(-81,0,-23,71,43,2,3).cut(block(-81,0,-24,50,28,4,3))
    tray = tray.union(block(-81,0,-21,71,43,3,3).cut(block(-81,0,-22,68,40,5,2)))
    for x in (-102,-61):
        for y in (-19,19):
            tray = tray.cut(block(x,y,-24,8,1.8,4,.6))
    for x,y in FEET:
        deck = deck.cut(cyl_z(-47,-43,1.65,x,y))
        if x == 62:
            continue
        battery = x < -30
        bridge,height = (tray,-23) if battery else (motion,-25)
        if battery:
            bridge = bridge.union(block(x,math.copysign(25,y),height,8,13,2,1.5))
        bridge = bridge.union(cyl_z(-44,height+.3,3.0,x,y)).cut(cyl_z(-46,-18,1.6,x,y))
        if battery:
            tray = bridge
        else:
            motion = bridge
    return deck,tray,motion

def payload():
    p = {}
    def add(name,solid,mat):
        p[name] = (solid,mat)
    def module(name,x,y,l,w,h,mat="pcb",z=-44):
        add(name,block(x,y,z,l,w,1.6,.7),mat)
        add(name+"_body",block(x,y,z+1.6,l*.72,w*.64,h-1.6,1),"chip")
    # Footprints follow the MK1-B bench layout. Blocks above boards reserve component height.
    module("Olimex_S3",-59,-11,55.88,27.94,9,"red")
    add("S3_USB",block(-90,-11,-42.4,6,21,4),"metal")
    module("INA228_QT",-72,15,25.8,20.2,11)
    add("shunt_terminal",block(-72,23.7,-42.4,11,4,9),"green")
    module("STWD100",-50,19,11,11,10)
    module("MiniBoost_4654",-34,18,17.8,11.3,7)
    module("TPS22918",-50,7,10.16,7.62,5,"blue")
    module("USB_inhibit",-34,7.65,12,8,8)
    add("fuse",block(-101,9,-36,15,7,7,1),"orange")
    add("toggle",block(-148,0,-20,11,12,8,1),"black")
    add("toggle_stem",cyl_x(-157,-153.5,2.3,z=-16).union(cyl_x(-165,-157,1.2,z=-16)),"steel")
    add("insert",cyl_z(-7.9,1.9,4).cut(cyl_z(-9,3,3.1)),"brass")
    add("Meshnology_3000",block(-81,0,-20,65,36,10,1.4),"cell")
    add("pack_pad",block(-81,0,-21,64,35,1,1),"black")
    # Reserve the entire 50 x 50 including pins, plus the mating plug and lead exit.
    module("EV_ICM45686",0,0,50,50,12,"green",-23)
    add("CN1",block(-35,0,-21,20,26,6,1),"black")
    add("jumper_A",block(0,-20,-21.4,20,5,10),"black")
    add("jumper_B",block(0,20,-21.4,20,5,10),"black")
    module("RM3100",-129,3,13,11.05,8,"pcb",-34)
    add("SHT41",box(-62.25,-36.75,-36,-34.4,-26,-8.4),"pcb")
    add("humidity_element",block(-49,-36.6,-18,3,1.2,3),"metal")
    module("BMP585",0,18,25.4,17.78,5)
    add("baro_cap",block(0,18,-39,12,11,6,1),"black")
    module("MS5525DSO",37,16,22,20,6)
    for x,y in ((42.5,15.15),(36,17.85)):
        add(f"barb_{x}",cyl_z(-38,-32.6,1.5,x,y),"black")
    sdp = block(44,-13,-44,16.8,28.8,10.6,2).union(block(44,-13,-44,34.8,10,3,2))
    for x in (31.2,56.8):
        sdp = sdp.cut(cyl_z(-45,-40,1.6,x,-13))
    add("SDP33",sdp,"chip")
    add("camera_foam",block(94.5,0,-36.5,54,26,.5,1),"black")
    # Downward laser and both windows. The camera box is the full device allowance.
    add("LR1200E2",block(0,-8,-54.8,24.6,13.3,25.7,1),"black")
    add("laser_pad",block(0,-8,-56,25,14,1.2).cut(block(0,-8,-57,22,11,4)),"black")
    add("laser_lenses",cyl_z(-55.8,-54.8,3.5,-5,-8).union(cyl_z(-55.8,-54.8,3.5,5,-8)),"glassy")
    add("laser_window",block(0,-8,-62,27.6,16.6,2.5),"glass")
    add("RunCam_Thumb_2",box(67,122,-13.75,13.75,-36,-10).edges("|X").fillet(3),"black")
    add("lens",cyl_x(122,125.2,10,z=AXIS),"glassy")
    add("camera_window",cyl_x(126.1,128,15,z=AXIS),"glass")
    module("camera_5V_space",85,23.25,28,14,10,"blue",-34)
    add("probe",cyl_x(98,175,2.5,z=PROBE).union(cyl_x(175,183,1.5,z=PROBE))
        .cut(cyl_x(97,184,.85,z=PROBE)),"steel")
    add("probe_hub",cyl_x(91,98,5,z=PROBE),"brass")


    # Simplified centreline corridors. Tees and reducers still need a hose mock-up.
    def run(name,points,r,mat):
        # Fillet the centreline before sweeping to avoid folded or open elbow meshes.
        pts = list(map(lambda v: cq.Vector(*v),points))
        start = pts[0]
        edges = []
        for a,b,c in zip(pts,pts[1:],pts[2:]):
            u,v = (a-b).normalized(), (c-b).normalized()
            dist = min(5., (a-b).Length*(.84 if a==pts[0] else .46), (c-b).Length*(.84 if c==pts[-1] else .46))
            p0,p1 = b+u*dist,b+v*dist
            centre = b+(u+v)*(dist/(1+u.dot(v)))
            mid = centre+(b-centre).normalized()*(p0-centre).Length
            edges.extend((cq.Edge.makeLine(start,p0),cq.Edge.makeThreePointArc(p0,mid,p1)))
            start = p1
        edges.append(cq.Edge.makeLine(start,pts[-1]))
        rail = cq.Wire.assembleEdges(edges)
        plane = cq.Plane(origin=pts[0],normal=(pts[1]-pts[0]).normalized())
        add(name,cq.Workplane(plane).circle(r).sweep(rail,isFrenet=True),mat)
    run("total",[(91,0,PROBE),(72,0,PROBE),(65,3,-39),(60,3,-24),(49,3,-24),
                 (49,12,-24),(42.5,15.15,-24),(42.5,15.15,-32.6)],2.2,"orange")
    run("total_small",[(49,.8,-24),(49,-15.15,-24),(44,-15.15,-24),(44,-15.15,-33.4)],1.6,"orange")
    run("static_balance",[(55,-33,-15),(55,33,-15)],2.2,"blue")
    run("static_small",[(52.8,-10.85,-15),(44,-10.85,-15),(44,-10.85,-33.4)],1.6,"blue")
    run("static_main",[(52.8,17.85,-15),(36,17.85,-15),(36,17.85,-32.6)],2.2,"blue")
    run("static_cap",[(33.8,17.85,-28.5),(0,18,-28.5),(0,18,-33)],2.2,"blue")
    return p


CHORD = 850.0          # ESTIMATE: the chord at the tie-down station is not published
TIE_T = 0.35           # ESTIMATE: the eyelet's place along the chord
HINGE_T = 0.75         # ESTIMATE: the aileron's hinge line
WING_ZL = 78.0         # the wing's lower surface above the eyelet, in the pod's frame
EYE = dict(r=11.0, wire=3.2, drop=14.0)


def naca(t, m=0.04, p=0.4, th=0.15):
    yt = 5 * th * (0.2969 * math.sqrt(t) - 0.126 * t - 0.3516 * t ** 2 + 0.2843 * t ** 3 - 0.1015 * t ** 4)
    yc = m / p ** 2 * (2 * p * t - t * t) if t < p else m / (1 - p) ** 2 * (1 - 2 * p + 2 * p * t - t * t)
    return yc + yt, yc - yt


def aircraft():
    """A stand-in wing (NACA 4415, not the DA40's own section), split at the hinge, and the mount."""
    x_le = TIE_T * CHORD
    zc = WING_ZL - naca(TIE_T)[1] * CHORD
    ts = [0.5 * (1 - math.cos(math.pi * i / 60)) for i in range(61)]
    up = [(x_le - t * CHORD, zc + naca(t)[0] * CHORD) for t in ts]
    lo = [(x_le - t * CHORD, zc + naca(t)[1] * CHORD) for t in reversed(ts[1:-1])]
    span = (-260.0, 700.0)
    wing = cq.Workplane("XZ").polyline(up + lo).close().extrude(-(span[1] - span[0])).translate((0, span[0], 0))
    hinge_x = x_le - HINGE_T * CHORD
    main = wing.intersect(box(hinge_x + 2, x_le + 5, span[0] - 1, span[1] + 1, -100, 400))
    ail = wing.intersect(box(x_le - CHORD - 5, hinge_x - 2, span[0] + 25, span[1] + 1, -100, 400))
    zr = WING_ZL - EYE["drop"]
    ring = cq.Solid.makeTorus(EYE["r"], EYE["wire"], pnt=cq.Vector(0, 0, zr), dir=cq.Vector(0, 1, 0))
    eye = cq.Workplane().add(ring).union(cyl_z(zr + EYE["r"], WING_ZL + 12, 4.0)).union(cyl_z(WING_ZL - 1, WING_ZL, 7.0))
    zb = zr - EYE["r"]
    clamp = box(-17, 17, -10, 10, zb - 9, zb + 6).cut(cq.Workplane().add(cq.Solid.makeTorus(EYE["r"], EYE["wire"] + 0.4, pnt=cq.Vector(0, 0, zr), dir=cq.Vector(0, 1, 0))))
    clamp = clamp.union(cyl_x(-6, 6, 2.0, y=-11.5, z=zb - 2).union(box(-4, 4, -16, -10, zb - 6, zb + 2)))  # cam lever
    arm = cyl_z(5.0, zb - 9, 6.0).union(cq.Workplane().sphere(8.0).translate((0, 0, (5.0 + zb - 9) / 2)))
    plate = cyl_z(2.0, 5.0, 16.0)
    a = cq.Vector(-80.0, 0, 4.5)                                     # the lid's tether eyelet
    b = cq.Vector(-EYE["r"] * 0.707, 0, zr + EYE["r"] * 0.707)       # the ring, high on its aft side
    tether = cq.Workplane().add(cq.Solid.makeCylinder(0.8, (b - a).Length, a, (b - a).normalized()))
    return dict(wing=(main, "skin"), aileron=(ail, "aileron"), eyelet=(eye, "steel"),
                mount_clamp=(clamp, "mount"), mount_arm=(arm, "mount"), mount_plate=(plate, "mount"), tether=(tether, "steel"))


# Use the render material names in CAD so the two pressure circuits stay legible.
STEP_COLORS = dict(
    shell="304556", plate="e1e8ec", pcb="285b45", chip="243545", red="b32530",
    green="6e923d", blue="139acf", orange="ff681e", black="141b24", cell="dfdfde",
    brass="db9a3e", frame="687c89", metal="b4c4cd", steel="b8c3c9",
    glass="91b9d6", glassy="174574",
)


def step_color(material):
    rgb = bytes.fromhex(STEP_COLORS[material])
    return cq.Color(*(c / 255 for c in rgb), .36 if material == "glass" else 1.)


def main():
    out = Path(sys.argv[1])
    parts = out/"parts"
    parts.mkdir(parents=True,exist_ok=True)
    sh,ld = enclosure()
    deck,tray,imu = carriers()
    prints = dict(shell=sh,lid=ld,deck=deck,battery_tray=tray,motion_bridge=imu)
    solids = {k:(v,"shell" if k=="shell" else "plate" if k=="lid" else "frame") for k,v in prints.items()}
    solids.update(payload())
    reference = aircraft()
    colors = {}
    assembly = cq.Assembly(name="Camera-flight-pod")
    for k,(part,mat) in {**solids,**reference}.items():
        if not part.val().isValid():
            raise ValueError(f"Invalid solid: {k}")
        colors[k] = mat
        cq.exporters.export(part,str(parts/(k+".stl")),tolerance=.035,angularTolerance=.10)
        if k in solids:
            assembly.add(part, name=k, color=step_color(mat))
        if k in prints:
            assert part.solids().size() == 1, k
            print(k, round(part.val().Volume()/1000,2), "cm3",flush=True)
            cq.exporters.export(part,str(out/("Pod-"+k+".step")))
    assembly.export(str(out/"MK2.step"))
    (parts/"parts.json").write_text(json.dumps(colors,indent=2))
    print("Nominal housing",NOSE-TAIL,2*HALF,-KEEL,"mm. Probe overhang",183-NOSE,"mm.")

if __name__=="__main__":
    main()
