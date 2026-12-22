"""MK1-B window pod. Dimensions in mm, X forward, Y outboard (left), Z up.
Run from the repository root. See README for print orientation, assumptions and checks.
"""
import argparse
import math
from pathlib import Path
import json
import shutil
import subprocess
import tempfile

import cadquery as cq
from dock_fit import FITS, PLAY
import plate
import routes
import terminals as term

HERE = Path(__file__).resolve().parent
L, B, H = 214., 43., 46.
WALL, BASE, TOP = 1.8, 1.8, 2.
# Each change to a site updates the printed part and its reference hardware together.
POSTS = [(14,-37.5),(14,37.5),(76,-37.5),(85,37.5),(188,-37.5),(188,37.5)]
DOCK = 108
WELL = term.WELL_SHIFT
VENT_X = tuple(x+WELL[0] for x in (136,145,154,163))
VENT_Z = tuple(z+WELL[2] for z in (22.9,28,33.1,38.2))
VENT_W = 7
PIN_Y, PIN_Z = -48.5, 34.
PITCH, OPT = 10., (5, 16, 12.6)
PROBE_D = 5.
PORT = (110, 27.5)
assert max(VENT_X)+VENT_W <= PORT[0]-35  # the nose is +X, flow travels toward the tail
SW_Y, SW_Z = -16., 26.  # tail, centred over the two USB openings
SW_BORE = 4.8             # Nexxtech package, dimensions of the hardware below estimated
PACK = "Meshnology 1S 3000 mAh 3.7 V"
STRAPS = term.STRAPS
# x, y, contact pad length, width, top. 1 mm of mounting allowance above each.
PADS = {
    "U2": (76.5,10,8,6,5), "Q1": (89.5,10,7,10,5), "U1": (96.5,25,15,9,5),
    "S3": (28,-16,42,16,9), "INA228": (53,16,18,15,5),
    "Watchdog": (77,25,15,10,5), "ICM45686": (115,-10,32,28,6),
    "BMP585": (125,26.5,15,11,5), "MS5525": (151,-22,16,16,5),
    "SDP33": (160,9.5,19,28,4), "RM3100": (198,0,14,12,5)
}
INK, LID, ACCENT, BRIGHT = "#283842", "#ebeee5", "#fe762f", "#ffc75e"
STEEL, DARK, PCB, GOLD = "#b7c1c5", "#18242b", "#008574", "#dca44f"


def block(x0,x1,y0,y1,z0,z1):
    return (cq.Workplane().box(x1-x0,y1-y0,z1-z0,centered=False)
            .translate((x0,y0,z0)))


def pad(x,y,dx,dy,z0,z1,r=0):
    a = block(x-dx/2,x+dx/2,y-dy/2,y+dy/2,z0,z1)
    return a.edges("|Z").fillet(r) if r else a


def cylinder(pt, axis, length, r):
    return cq.Workplane(obj=cq.Solid.makeCylinder(r,length,pt,axis))


def cx(x0,x1,y,z,r):
    return cylinder((x0,y,z),(1,0,0),x1-x0,r)


def cy(x,y0,y1,z,r):
    return cylinder((x,y0,z),(0,1,0),y1-y0,r)


def cz(x,y,z0,z1,r):
    return cylinder((x,y,z0),(0,0,1),z1-z0,r)


def poly(points,z0,z1):
    return cq.Workplane("XY", origin=(0,0,z0)).polyline(points).close().extrude(z1-z0)


def yz(x0,x1,points):
    return cq.Workplane("YZ",origin=(x0,0,0)).polyline(points).close().extrude(x1-x0)


def section(d,z0,z1):
    return (block(d,L-d,-B+d,B-d,z0,z1).edges("|Z and <X").fillet(11-d)
            .edges("|Z and >X").fillet(23-d))


def rail(z0,z1):
    # All retaining flanks build straight up. Two open cores reduce weight.
    a = poly([(-18,-42),(18,-42),(26,-50),(26,-53),(-26,-53),(-26,-50)],z0,z1)
    for x in (-10,10):
        a = a.cut(pad(x,-48,16,4.6,z0-1,z1+1,1.5))
    return a.translate((DOCK,0,0)).cut(cx(DOCK-35,DOCK+35,PIN_Y,PIN_Z,2.3))


def channel(slack):
    return [(-16-slack,-40), (16+slack,-40), (26+slack,-50),
            (26+slack,-53-slack),(-26-slack,-53-slack),(-26-slack,-50)]


def receiver(degrees, coupon=False, slack=PLAY):
    # Closed stop at Z=0. At positive rake the top of the glass is further inboard.
    k = math.tan(math.radians(degrees))
    def back(z):
        return -60 - (z+3)*k
    h = 10 if coupon else 45
    a = block(-32,32,-56,-44,-3,h).cut(poly(channel(slack),0,h+1))
    if coupon:
        # The one, two or three dots identify the clearance after removing the coupons.
        for i in range(list(FITS.values()).index(slack)+1):
            a = a.cut(cz(-29,-53+3.3*i,h-.8,h+1,1))
        return a
    # The five diagonal webs thicken the upper edge without a solid block of plastic.
    p = yz(-47,47,[(back(-3),-3),(-56,-3),(-56,h),(back(h),h)])
    p = p.edges("|Y").fillet(4)
    for x0,x1 in ((-48,-31),(-28,-16),(-13,-1.6),(1.6,13),(16,28),(31,48)):
        p = p.cut(yz(x0,x1,[(back(-4)+3,-4),(-55.8,-4),(-55.8,h+1),(back(h+1)+3,h+1)]))
    a = a.union(p).translate((DOCK,0,0))
    return a.cut(cx(DOCK-34,DOCK+34,PIN_Y,PIN_Z,2.3))


def fit_slide(folder):
    """Full travel and pin check without printing a shell or choosing a glass angle."""
    # Trim the window wedge away at the back of the actual receiver.
    slot = receiver(0).intersect(block(DOCK-33,DOCK+33,-56,-43,-4,H))
    # A slim handle replaces the tray wall. It stays outside the sliding surfaces.
    key = rail(0,H).union(pad(DOCK,-38.5,12,8,0,H,1.5))
    export_stl("Fit-B-rail",key,folder)
    export_stl("Fit-B-receiver",slot,folder)


def optical(s):
    return s.rotate((0,0,0),(0,1,0),-PITCH).translate(OPT)


def cradle():
    # Seat is tangent to the base of the module. The ledges only touch its margins.
    a = block(3,30,2.7,29.3,1,12).cut(optical(block(-8,36,-19,19,-6.65,20)))
    a = a.cut(block(6,27,8,24,0,16))
    for y in (2.4,29.6):
        a = a.union(pad(16.5,y,23,1.8,1,12.5))
    for x,top in ((2.9,8.8),(32.3,13.5)):
        for y in (5.3,26.7):
            a = a.union(pad(x,y,1.8,3,1,top))
    return a.cut(optical(block(-.45,26.15,-12.7,12.7,-6.65,20)))


def air_well():
    # Bond the open face to the inside of the vented flank. A single potted feedthrough.
    a = block(132,175,31,40.8,20.8,44.8).edges("|Y").fillet(2)
    a = a.cut(block(133.8,173.2,32.8,42,22.6,43).edges("|Y").fillet(1))
    for x in (145,166):
        a = a.union(block(x-1.5,x+1.5,32,34,24,41))
    return a.cut(cy(138,30,34,32,2.1)).translate(WELL)


def tail_pad(y,z,w,h):
    return block(-2,0,y-w/2,y+w/2,z-h/2,z+h/2).edges("|X").fillet(2)


def usb_cover():
    a = tail_pad(-16,13.25,31,11.6)
    for y in (-23,-9):
        a = a.union(block(-.5,1.2,y-6.05,y+6.05,9.85,16.65).edges("|X").fillet(1.65))
    return a


def glass_mask():
    # Outline to cut from a continuous compliant sheet. Compressed thickness 0.5 mm.
    return section(0,H-.5,H).cut(section(2.4,H-1,H+1))


def toggle_lever(angle):
    pivot = (-3.2,SW_Y,SW_Z)
    return (cx(-12.7,-2.7,SW_Y,SW_Z,1).edges("<X").fillet(.42)
            .rotate(pivot,(-3.2,SW_Y,SW_Z+1),angle)
            .intersect(block(-18,-3.2,-30,0,20,32)))


def housing():
    a = section(0,0,H).edges("<Z").chamfer(1.2).cut(section(WALL,BASE,H+1))
    # The keeper loop now passes solely through an external ear.
    a = a.union(block(78,138,-42,-39.5,1,H)).union(rail(0,H))
    a = a.union(pad(49,-47,18,12,0,15,3)).cut(pad(49,-47.8,10,4.6,-1,17,2))
    for y in (-23,-9):
        a = a.cut(block(-1,3,y-6.1,y+6.1,9.8,16.7).edges("|X").fillet(1.6))
    a = a.cut(block(-1,2,5.8,26.1,6.1,17.5).edges("|X").fillet(4.8))
    a = a.union(cradle())
    a = a.cut(block(14.8,19.2,-.2,33,2,3.8))
    for x,y in POSTS:
        a = a.union(cz(x,y,1,H,4.6))
        a = a.cut(cz(x,y,H-7,H+1,2.02))
    # Flat contact frames for tape or nylon retainers.
    for name,(x,y,l,w,h) in PADS.items():
        seat = pad(x,y,l,w,1,h,1.2)
        if name in ("S3","ICM45686","BMP585"):
            seat = seat.cut(pad(x,y,l-6,w-6,0,h+1,1))
        a = a.union(seat)
    # Strap tunnels stay above the solid skin. Use thin, insulating retainers.
    for x,y0,y1 in ((24,-32,0),(110,-36,18),(154,-33,27)):
        a = a.cut(block(x-2.2,x+2.2,y0,y1,2,3.5))
    a = a.cut(cx(-1,WALL+1,SW_Y,SW_Z,SW_BORE/2))
    # Port is drilled for the nipple only. Transfer the rivet pattern from the real flange.
    a = a.cut(cy(PORT[0],39,45,PORT[1],3.35))
    # Thin, down-facing slots serve the separate air well only.
    for z in VENT_Z:
        for x in VENT_X:
            a = a.cut(yz(x,x+VENT_W,[(40,z+1.5),(44,z-.5),(44,z+1.4),(40,z+3.4)]))
    # Nose hard point, straight through for probe tails and soft hoses.
    a = a.union(block(210,L,-18,18,1,H))
    a = a.cut(cx(209,215,0,29+(math.sqrt(2)*PROBE_D-4.7)/2,6.25))
    for y in (-13.5,13.5):
        a = a.cut(cx(209,215,y,22,1.75))
    # Leave the posts as hard stops. The ring has no breaks at the mounting points.
    return a.cut(glass_mask())


def lid():
    a = section(0,H,H+TOP).edges(">Z").chamfer(1.1)
    for x,y in POSTS:
        a = a.cut(cz(x,y,H-1,H+4,1.75))
    # Interrupted registration tabs avoid the flange, switch and connector bay.
    for x,y in [(37,39.5),(41,-39.5),(164,-39.5)]:
        a = a.union(pad(x,y,19,1.6,H-2.5,H+.5,.6))
    # Strap bridges on the inner face only. Print the cover face down.
    for x in STRAPS:
        for y in (term.CELL_Y-21.5,term.CELL_Y+21.5):
            tab = pad(x,y,14,3.4,H-4,H+1,.7)
            a = a.union(tab).cut(block(x-5.3,x+5.3,y-3,y+3,H-2.4,H-.4))
    for x in (14,84):
        a = a.union(pad(x,term.CELL_Y,2,23,H-4,H+.5,.7))
    # A shallow, tactile forward arrow and the pod mark cut into the cover.
    a = a.cut(poly([(178,-8),(191,0),(178,8),(178,5),(186,0),(178,-5)],H+TOP-.6,H+3))
    for x in (113,119,125):
        a = a.cut(poly([(x,-6),(x+2.6,-6),(x+7,6),(x+4.4,6)],H+TOP-.6,H+3))
    # Closed strokes keep the recessed legend independent of installed fonts.
    for x0,y0,x1,y1 in ((136,-4,137,4),(142,-4,143,4),(146,-4,147,4),(160,-.6,164,.6),
                        (154.5,-4,155.6,4),(167,-4,168,4),(168,3,172,4),
                        (168,-4,172,-3),(168,-.5,172,.5),(171.8,-3.5,173,3.5)):
        a = a.cut(block(x0,x1,y0,y1,H+TOP-.6,H+3))
    for pts in ([(137,4),(139.5,0),(142,4),(142,2),(139.5,-2),(137,2)],
                [(146.5,0),(150,4),(151.4,4),(148.2,0),(151.4,-4),(150,-4)],
                [(152.5,2),(154.5,4),(154.5,2.6),(152.5,.6)]):
        a = a.cut(poly(pts,H+TOP-.6,H+3))
    return a


def jaws():
    # Symmetric 90 degree Vs keep the tube centred as the barrel diameter changes.
    x, v, split = L+10, 2.35, 29.
    gap = math.sqrt(2)*PROBE_D - 2*v
    cap = split+gap
    base = block(L,L+20,-17,17,15,split).edges("|Z and >X").fillet(4)
    upper = pad(x,0,20,22,cap,cap+5,3)
    def vee(face,d):
        return yz(L-1,L+21,[(-6,face+d*6),(6,face+d*6),(0,face)])
    base = base.cut(vee(split-v,1))
    upper = upper.cut(vee(cap+v,-1))
    for y in (-13.5,13.5):
        base = base.cut(cx(L-1,L+8,y,22,2.02))
    for y in (-7.4,7.4):
        base = base.cut(cz(x,y,split-8,split+1,2.02))
        upper = upper.cut(cz(x,y,cap-1,cap+7,1.75))
    return base, upper, split+gap/2


def print_pose(name,a):
    if name in ("Cover","Probe-cap"):
        a = a.rotate((0,0,0),(1,0,0),180)
    if name == "Air-well":
        a = a.rotate((0,0,0),(1,0,0),90)
    if name in ("USB-cover","Optical-blank"):
        a = a.rotate((0,0,0),(0,1,0),-90)
    bb = a.val().BoundingBox()
    return a.translate((-bb.xmin,-bb.ymin,-bb.zmin))


def components(angle):
    lower, upper, axis = jaws()
    return {"Tray": (housing(), INK), "Cover": (lid(), LID),
            "Window-dock": (receiver(angle), "#475861"),
            "Probe-saddle": (lower, ACCENT), "Probe-cap": (upper, ACCENT),
            "USB-cover": (usb_cover(),DARK),
            "Air-well": (air_well(), INK)}, axis


def packet(parts,axis):
    # These are packaging envelopes, not fabrication models.
    refs = {}
    def put(name, a, color):
        refs[name] = (a,color)

    def board(name,x,y,z,w,d,chip_h,colour=PCB):
        put(name,pad(x,y,w,d,z,z+1.6,1),colour)
        if chip_h:
            put(name+" package",pad(x,y,w*.51,d*.58,z+1.6,z+chip_h,.6),DARK)
    board("Olimex S3",31,-16,10,55.88,27.94,0,"#bb423c")
    for y in (-28.7,-3.3):
        put("S3 socket "+str(y),pad(31,y,55.88,2.5,2.6,10),DARK)
    for (row,i),(net,role) in term.HEADER.items():
        x,y=term.host(row,i)
        put(f"EXT{row}-{i:02} {net} {role.replace('/','')}",cz(x,y,11.6,12.05,.72),GOLD)
    for y in (-23,-9):
        put("USB C "+str(y),pad(5,y,7,9,11.6,14.9,.8),STEEL)
    put("WROOM",pad(43,-16,18,17,11.6,15,.6),STEEL)
    put("Antenna",pad(55.5,-16,6,17,11.6,12.5),DARK)
    board("INA228 QT",53,16,6,25.8,20.2,0,"#253144")
    put("INA228 package",pad(53,12,3,3,7.6,9,.3),DARK)
    for x in (42.7,63.3):
        put("INA QT "+str(x),pad(x,16,5,6,7.6,10.6),DARK)
    put("Power terminals",pad(53,22,10.75,7,7.6,16.1),"#329252")
    for x,net in term.SHUNT.items():
        put("INA228 screw "+net,cz(x,22,16.1,16.23,1.24),STEEL)
    for model in term.BREAKOUT:
        for net,x,y,z in term.breakout(model):
            a=cy(x,y,y+.05,z,.83) if model=="SHT41" else cz(x,y,z,z+.05,.83)
            put(f"{model} header {net}",a,GOLD)
    # The adapter and two-pin link share the existing seat, with insulated leads.
    board("WD PA0086C",74.25,25,6,10.16,7.62,0,"#245a87")
    put("WD STWD100NYWY3F",pad(74.25,25,1.66,2.95,7.6,8.84,.1),DARK)
    for i,(net,x,y) in term.WATCH.items():
        put(f"WD chip leg {i} {net}",pad(x,y,.74,.4,7.6,7.83,.04),GOLD)
    put("WD link base",pad(82.6,25,4.5,6.6,6,7.6,.4),PCB)
    put("WD run link",pad(82.6,25,2.7,5.15,7.6,15.9,.22),DARK)
    put("WD C3 allowance",pad(74.25,19.45,5,2.6,6,12,.4),"#ce6d26")
    # MiniBoost powers only the Holybro. U2 passes the monitored cell to LR pin 2.
    board("U1 Adafruit 4654 MiniBoost Holybro",96.5,25,6,17.8,11.3,0,"#1d2b39")
    put("U1 inductor",pad(96.4,27,5,5,7.6,11.6,.4),DARK)
    for net,(x,y) in term.BOOST.items():
        put("U1 pad "+net,cz(x,y,7.6,7.7,.88),GOLD)
    board("Q1 Q2 USB inhibit",89.5,10,6,8,12,0)
    for n,y in enumerate((12.6,7.4),1):
        put("Q"+str(n)+" ZVNL110A",pad(89.5,y,4.7,3.8,7.6,13,.4),DARK)
    board("U2 PCB3007-1 laser switch",76.5,10,6,10.16,7.62,0,"#1765ac")
    put("U2 TPS22918",pad(76.5,10,2.8,3.1,7.6,8.95,.18),DARK)
    for n,(net,x,y) in term.SWITCH.items():
        put(f"U2 pad {n} {net}",cz(x,y,7.6,7.7,.8),GOLD)
    # Right-angle header faces the controller. The 50 mm estimate includes the pins.
    imu = pad(115,-10,41,45,7,8.6,.55)
    for x in (113.5,132.55):
        for y in (-19.525,-.475):
            imu = imu.cut(cz(x,y,6,9,1.7))
    put("EV ICM45686",imu,"#42642c")
    put("ICM45686",pad(107.4,-10,2.5,3,8.6,9.5),DARK)
    put("IMU right angle",pad(94,-10,2.5,25.4,8.6,13.6),DARK)
    put("IMU plug allowance",pad(82.75,-10,20,25.6,8.4,14.2),DARK)
    for y in (-28,8):
        put("IMU jumper "+str(y),pad(118,y,13,5,8.6,18),DARK)
    # M10073C.0 bottom view mirrored about the fore-aft centre of the board.
    # The centre spacer leaves the underside pads accessible from both sides.
    put("mRo RM3100",poly([(191.5,5.525),(191.5,-2.425),(194.1,-5.525),
                          (201.9,-5.525),(204.5,-2.425),(204.5,5.525)],6,7.35),PCB)
    put("RM3100 centre insulating pad",pad(198,0,7,8,5,5.91,.3),DARK)
    for i,(name,r,p,c) in term.MAG.items():
        x,y=term.compass(i)
        dest=f"EXT{r}-{p} {term.HEADER[r,p][0]}" if r else "to pad 5 GND"
        put(f"RM3100 {i} {name} {dest}",pad(x,y,1.5,1.5,5.95,6,.07),GOLD)
    put("RM3100 ASIC",pad(199.3,.7,3,3,7.35,8.3,.14),DARK)
    for n,(x,y,w,d,top) in enumerate(((194.35,.6,3.5,3.5,14.05),
                                      (198.1,-3.5,6,2.1,9.5),(202.9,1,2.1,6,9.5))):
        put("RM3100 coil "+str(n+1),pad(x,y,w,d,7.35,top,.17),DARK)
    board("BMP585",125,26.5,6,25.4,17.78,4)
    put("Static cap allowance",pad(125,26.5,12,11,10,16,2),STEEL)
    board("MS5525DSO",151,-22,6,22,20,0)
    put("MS5525DSO package",pad(153.25,-21.5,12.5,7.9,7.6,11.4,.5),DARK)
    # Holybro 19009 and TE DB package, viewed with the cable exiting left.
    for tag,x,y in routes.MS_PORTS:
        put("Hose barb "+tag,cz(x,y,11.4,15,1.25).union(cz(x,y,15,17.4,1.5)),DARK)
    # Echo I2C case. Recess depth and plug clearance still need a physical check.
    case = pad(160,9.5,16.8,28.8,5,15.6,2).union(pad(160,9.5,34.8,10,5,8,2))
    for x in (147.2,172.8):
        case = case.cut(cz(x,9.5,4,9,1.6))
    for i,y in enumerate(routes.SDP_Y):
        case=case.cut(cz(160,y,13.2,16,1.75))
        put("SDP33 tube "+str(i+1),cz(160,y,13.2,15.4,1),DARK)
    put("SDP33 housing",case,DARK)
    put("SHT41 board", block(142,167.5,34.6,36.2,24,41.6).translate(WELL),PCB)
    put("Air well seal",block(132,175,40.8,41.2,20.8,44.8).edges("|Y").fillet(2)
        .cut(block(133.8,173.2,40,42,22.6,43).edges("|Y").fillet(1)).translate(WELL),DARK)
    put("SHT41", block(154,155.5,36.2,36.9,32,33.5).translate(WELL),DARK)
    for x in (142,162.55):
        put("SHT socket "+str(x),block(x,x+4.95,36.2,39.2,29.8,35.8).translate(WELL),DARK)
    put("Lid gasket",glass_mask(),DARK)
    put("905 nm pane",block(-2.4,-.4,3,29,3.8,19.8),"#337181")
    put("Window bond",block(-.4,0,3.2,28.8,4,19.6).cut(block(-1,1,5.4,26.5,5.8,17.8).edges("|X").fillet(4.8)),DARK)
    put("Probe seal",cx(210,214,0,axis,6.25).cut(cx(209,215,0,axis,PROBE_D/2)),DARK)
    put("Static port flange",cy(PORT[0],38.8,41.2,PORT[1],15.88),STEEL)
    put("Static tap",cy(PORT[0],27,38.8,PORT[1],8.5),STEEL)
    put("Fitting",cy(PORT[0],13,27,PORT[1],5.3),GOLD)
    put("Static button",cy(PORT[0],41.2,B,PORT[1],3.17).cut(cy(PORT[0],41,44,PORT[1],.8)),STEEL)
    put("LR1200E2",optical(block(0,25.7,-12.3,12.3,-6.65,6.65).edges("|X").fillet(1)),DARK)
    put("Laser plug",optical(block(25.7,30,-4,4,-3,3)),LID)
    for n,(name,_,_,_) in term.LASER.items():
        put(f"LR1200E2 {n} {name}",optical(cx(30,30.3,n-3.5,0,.27)),GOLD)
    for name,x,y,z in (("INA228",40.16,16,9.3),("BMP585",112.3,26.5,9.3)):
        if name=="BMP585":
            put("BMP585 STEMMA QT",block(x,x+4.85,y-3,y+3,7.6,10.7),LID)
        for i,(net,_,_,_) in enumerate(term.QT):
            put(f"{name} QT {i+1} {net}",cx(x-.18,x,y+1.5-i,z,.20),GOLD)
    for i,(net,_,_,_) in enumerate(term.QT):
        put(f"SHT41 QT {i+1} {net}",cx(141.82,142,37.6,32.8+1.5-i,.20).translate(WELL),GOLD)
    put("Holybro I2C verify cable",block(140.4,144,-23,-17,7.6,11.6),LID)
    put("SDP33 I2C verify cable",block(156.5,163.5,23.9,25.4,8.3,12),LID)
    for y,r in ((-5.6,3.5),(4.4,4.75)):
        put("Optic "+str(y),optical(cx(-.5,0,y,0,r)),"#3f90ab")
    put("Pitot barrel",cx(206,283,0,axis,PROBE_D/2),STEEL)
    put("Pitot tip",cx(283,291,0,axis,1.5).cut(cx(282,292,0,axis,.85)),DARK)
    put("Pitot hub",cx(199,206,0,axis,5),GOLD)
    put("Spare static outlet",cx(193,199,2,axis,1.4),DARK)
    put(PACK,pad(49,term.CELL_Y,65,36,35,45,2).edges("not |Z").fillet(.8),STEEL)
    put("Cell liner",pad(49,term.CELL_Y,65,36,45,46,2),DARK)
    for x in STRAPS:
        strap = block(x-4,x+4,-19.1,19.1,34.35,35)
        for sign in (-1,1):
            p = [(18.35,34.35),(19.1,34.35),(19.1,43.95),(24,43.95),
                 (24,44.65),(18.35,44.65)]
            strap = strap.union(yz(x-4,x+4,[(sign*y,z) for y,z in p]))
        put("Cell strap "+str(x),strap.translate((0,term.CELL_Y,0)),DARK)
    put("Cell plug J1 verify mate",pad(29,31,8,6,23.6,28.4,.6),LID)
    put("F1 inline fuse allowance",pad(28,22,5,9,24.4,29.6,.55),"#ce6d26")
    put("S3 BAT PH2",pad(25,-24.2,6.9,4.4,11.6,15.6,.3),LID)
    # Sideways throw keeps the lugs clear of the cell and both USB plugs.
    put("Rear battery switch body",pad(WALL+5.5,SW_Y,11,12,SW_Z-4,SW_Z+4,.65),DARK)
    put("Rear switch bushing",cx(-3.2,WALL,SW_Y,SW_Z,2.31),DARK)
    bore = cx(-3.1,.2,SW_Y,SW_Z,2.45)
    put("Rear switch face seal",cx(-.4,0,SW_Y,SW_Z,5.2).cut(bore),DARK)
    put("Rear switch washer",cx(-.9,-.4,SW_Y,SW_Z,5).cut(bore),STEEL)
    nut = cq.Workplane("YZ",origin=(-2.8,SW_Y,SW_Z)).polygon(6,8.1).extrude(1.9)
    put("Rear switch nut",nut.edges("|X").fillet(.12).cut(bore),STEEL)
    put("Rear switch lever",toggle_lever(15),STEEL)
    for dy,name in ((3,"1 outer"),(0,"2 centre"),(-3,"3 outer")):
        lug = pad(WALL+12.5,SW_Y+dy,3,1.65,SW_Z-.28,SW_Z+.28,.25)
        put("Rear switch lug "+name,lug.cut(cz(WALL+13,SW_Y+dy,25,27,.42)),GOLD)
    pin = cx(69,140,PIN_Y,PIN_Z,2).union(cx(140,143,PIN_Y,PIN_Z,4))
    put("4 mm locking pin",pin.cut(cz(72,PIN_Y,30,38,.85)),BRIGHT)
    put("Trap allowance",cx(186,197,-24,13,4.7),BRIGHT)
    # The retaining R-clip is a bought part. Its hole is beyond the receiver cheek.
    for i,(x,y) in enumerate(POSTS):
        put("Lid bolt "+str(i+1),cz(x,y,H+TOP-8,H+TOP,1.5).union(cz(x,y,H+TOP,H+TOP+2,2.9)),DARK)
    for i,y in enumerate((-13.5,13.5)):
        put("Saddle bolt "+str(i+1),cx(210,220,y,22,1.5).union(cx(207,210,y,22,2.85)),DARK)
    for i,y in enumerate((-7.4,7.4)):
        top = parts["Probe-cap"][0].val().BoundingBox().zmax
        put("Clamp bolt "+str(i+1),cz(L+10,y,top-12,top,1.5).union(cz(L+10,y,top,top+2,2.9)),DARK)
    return {**refs,**routes.plumbing(axis),**routes.harness()}


def assembly(items,path):
    asm = cq.Assembly(name="MK1-B")
    for name,(a,col) in items.items():
        rgb = [int(col[n:n+2],16)/255 for n in (1,3,5)]
        asm.add(a,name=name,color=cq.Color(*rgb))
    asm.export(str(path))


def export_stl(name,a,folder):
    part = print_pose(name,a)
    assert len(part.val().Solids())==1 and part.val().isValid(),name
    part.val().exportStl(str(folder/(name+".stl")), tolerance=.025, angularTolerance=.13, relative=False)
    print(f"{name:<22} {a.val().Volume()*.001:6.2f} cc",flush=True)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--angle", type=float, default=20)
    p.add_argument("--out", type=Path, default=HERE)
    p.add_argument("--solidcraft",action="store_true")
    p.add_argument("--render-parts",action="store_true")
    args = p.parse_args()
    assert 0 <= args.angle <= 35
    out = args.out.resolve()
    stl = out/"print"
    stl.mkdir(parents=True,exist_ok=True)
    parts,axis = components(args.angle)
    for k,(a,col) in parts.items():
        if k!="Window-dock":
            export_stl(k,a,stl)
    closed = parts["Tray"][0].union(cx(0,WALL,SW_Y,SW_Z,SW_BORE/2+.2))
    export_stl("Tray-closed",closed,stl)
    # Same print direction, washer seat and wall thickness as the tail.
    sample = block(0,WALL,-11,11,0,20).union(block(0,12,-11,11,0,BASE))
    export_stl("Fit-toggle",sample.cut(cx(-1,3,0,11,SW_BORE/2)),stl)
    export_stl("Fit-key",rail(0,10),stl)
    export_stl("Fit-slot",receiver(0,True),stl)
    fit_slide(stl)
    for tag,play in FITS.items():
        if play!=PLAY:
            export_stl("Fit-slot-"+tag,receiver(0,True,play),stl)
    export_stl("Optical-blank",tail_pad(16,11.8,26,16),stl)
    for angle in sorted({10,15,20,25,30,args.angle}):
        dock = parts["Window-dock"][0] if angle==args.angle else receiver(angle)
        export_stl(f"Dock-{angle:g}deg",dock,stl)
        for tag,play in FITS.items():
            if play!=PLAY:
                export_stl(f"Dock-{angle:g}deg-{tag}",receiver(angle,slack=play),stl)
    plate.pack(out)
    refs = packet(parts,axis)
    all_parts = {**parts,**refs}
    assembly(all_parts,out/"MK1-B.step")
    if args.render_parts:
        folder = out/"meshes"
        folder.mkdir(exist_ok=True)
        catalog = {}
        for i,(name,(obj,col)) in enumerate(all_parts.items()):
            obj.val().exportStl(str(folder/f"{i}.stl"),tolerance=.01,angularTolerance=.09,relative=False)
            catalog[name] = (i,col)
        (folder/"parts.json").write_text(json.dumps(catalog),encoding="utf8")
    if args.solidcraft:
        opened = {n:a for n,a in all_parts.items() if n not in ("Cover",PACK,"Lid gasket","Cell liner")
                  and not n.startswith(("Lid bolt","Cell strap","Cell lead"))}
        installed = {n:a for n,a in all_parts.items() if n not in ("Cover","Lid gasket")
                     and not n.startswith("Lid bolt")}
        cli = shutil.which("solidcraft-cli")
        subprocess.run([cli,"run","MK1-B.step","--save","MK1-B.sc","--quiet"],cwd=out,check=True)
        with tempfile.TemporaryDirectory() as temp:
            assembly(opened,Path(temp)/"Open.step")
            subprocess.run([cli,"run","Open.step","--save",str(out/"Open.sc"),
                            "--quiet"],cwd=temp,check=True)
            assembly(installed,Path(temp)/"Battery.step")
            subprocess.run([cli,"run","Battery.step","--save",str(out/"Battery.sc"),
                            "--quiet"],cwd=temp,check=True)
        for stem,png,yaw,pitch,z,dist,fov,w,h in [
                ("MK1-B","cad-closed",.48,.55,[126,-2,20],395,.52,1450,890),
                ("Open","cad-open",-.12,1.19,[133,0,16],396,.45,1480,816)]:
            camera = dict(target=z,yaw=yaw,pitch=pitch,distance=dist,fov=fov)
            subprocess.run([cli,"snapshot",stem+".sc","--out",png+".png","--camera",
                            json.dumps(camera),"--width",str(w),"--height",str(h),"--no-axes",
                            "--no-grid"],cwd=out,check=True)


if __name__=="__main__":
    main()
