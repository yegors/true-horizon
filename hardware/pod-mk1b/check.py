"""Verify the delivered meshes, the STEP assembly and the dock motion. Run after generate.py."""
import itertools
import math
from pathlib import Path
import sys

import cadquery as cq
import manifold3d as m
import numpy as np
import trimesh as tm

import generate as g
import terminals as term


def mesh(t):
    a = m.Manifold(m.Mesh(vert_properties=t.vertices.astype("float32"),
                          tri_verts=t.faces.astype("uint32")))
    assert a.status() == m.Error.NoError, a.status()
    return a


def solid(s):
    v,f = s.tessellate(.02, .09)
    return mesh(tm.Trimesh([p.toTuple() for p in v], f))


def overlap(a,b):
    ax = np.reshape(a.bounding_box(),(2,3))
    bx = np.reshape(b.bounding_box(),(2,3))
    if (ax[1] <= bx[0]+1e-5).any() or (bx[1] <= ax[0]+1e-5).any():
        return 0
    return (a ^ b).volume()


def check(out):
    stls = {}
    for path in sorted((out/"print").glob("*.stl")):
        t = tm.load(path)
        assert t.is_volume and t.body_count==1 and abs(t.bounds[0]).max()<.01, path
        stls[path.stem] = mesh(t)
    print(len(stls),"print files, each one watertight solid on the bed")
    a = cq.Assembly.load(str(out/"MK1-B.step"))
    parts = {name.split("/")[-1]:solid(s.moved(loc)) for s,name,loc,col in a}
    issues = []
    def clear(name,a,b):
        v = overlap(a,b)
        if v > .05:
            issues.append((name,round(v,3)))
            print("Interference",name,round(v,3),"mm3",flush=True)
    for k,j in itertools.combinations(parts,2):
        clear(k+" / "+j, parts[k],parts[j])
    print(len(parts),"STEP groups checked pairwise")
    for k in ("Tray","Cover","Probe-saddle","Probe-cap","Air-well","USB-cover"):
        assert abs(stls[k].volume()/parts[k].volume()-1)<.001,k
    # Halfway between the tight full-length 0.10 mm print and the loose 0.18 mm slot.
    assert g.PLAY == g.FITS["B"] == .14
    assert any(abs(s.volume()/parts["Window-dock"].volume()-1)<.001
               for k,s in stls.items() if k.startswith("Dock-") and k.endswith("deg"))
    key=stls["Fit-key"].translate((6,3,3))
    for tag,v in g.FITS.items():
        slot=stls["Fit-slot"+("" if tag=="B" else "-"+tag)]
        clear("coupon "+tag,key,slot)
        for dx,dy in ((1,0),(-1,0),(0,-1)):
            def shifted(d):
                return key.translate((dx*d,dy*d,0))
            assert overlap(shifted(v-.01),slot)<.01
            assert overlap(shifted(v+.02),slot)>.15
    print("Key, flank and back clearances checked for A, B and C")
    tray = parts["Tray"]
    # A continuous floor beneath every former tie slot and blind fastener.
    floor = solid(g.section(1.5,.2,1.65).val())
    assert (floor-tray).volume()<.05
    # The cover strap tunnels must stop short of the exterior even at the engraving.
    roof = solid(g.block(10,92,-29,29,47,47.8).val())
    assert (roof-parts["Cover"]).volume()<.05
    assert "INA228 QT" in parts and "INA260" not in parts
    term.check()
    def centre(key,x,y,z):
        bounds=np.reshape(parts[key].bounding_box(),(2,3))
        assert np.allclose(bounds.mean(axis=0),(x,y,z),atol=.002),key
    for n,(net,r,p,_) in term.MAG.items():
        target=f"EXT{r}-{p} {term.HEADER[r,p][0]}" if r else "to pad 5 GND"
        centre(f"RM3100 {n} {net} {target}",*term.compass(n),5.975)
    for (r,p),(net,role) in term.HEADER.items():
        centre(f"EXT{r}-{p:02} {net} {role.replace('/','')}",*term.host(r,p),11.825)
    for x,net in term.SHUNT.items():
        centre("INA228 screw "+net,x,22,16.165)
    for model in term.BREAKOUT:
        for net,x,y,z in term.breakout(model):
            d=.025 if model=="SHT41" else 0
            centre(f"{model} header {net}",x,y+d,z+.025-d)
    print("Compass, controller, screw terminal and sensor header locations checked")
    assert not {"Switch allowance","Laser regulator envelope","Boost input","Switched supply"} & parts.keys()
    centre("Rear battery switch body",g.WALL+5.5,g.SW_Y,g.SW_Z)
    closed = stls["Tray-closed"].translate(tray.bounding_box()[:3])
    bore = solid(g.cx(-.2,1.95,g.SW_Y,g.SW_Z,2.38).val())
    rim = solid(g.cx(.1,1.7,g.SW_Y,g.SW_Z,5.2).cut(g.cx(-1,2,g.SW_Y,g.SW_Z,2.42)).val())
    for shell in (tray,stls["Tray"].translate(tray.bounding_box()[:3])):
        assert overlap(bore,shell)<.002 and (rim-shell).volume()<.005
    assert (solid(g.cx(.1,1.7,g.SW_Y,g.SW_Z,5.2).val())-closed).volume()<.005
    # X increases toward the pitot. Check actual wall material, not just slot origins.
    x,z=g.PORT
    assert max(g.VENT_X)+g.VENT_W <= x-35
    land=solid(g.block(x-35,g.L-23.05,41.25,42.99,1.3,45.45)
               .cut(g.cy(x,41,44,z,3.37)).val())
    hole=solid(g.cy(x,41.25,43.2,z,3.31).val())
    for shell in (tray,closed,stls["Tray"].translate(tray.bounding_box()[:3])):
        assert (land-shell).volume()<.02, "Opening in the static pressure approach"
        assert overlap(hole,shell)<.01
        for a,b in itertools.product(g.VENT_X,g.VENT_Z):
            gap=solid(g.yz(a+.1,a+g.VENT_W-.1,[(40,b+1.6),(44,b-.4),(44,b+1.3),(40,b+3.3)]).val())
            assert overlap(gap,shell)<.01
    outside=solid(g.block(x-35,g.L,43.01,60,1.3,45.45).val())
    for label,obj in parts.items():
        clear("External step near static port / "+label,outside,obj)
    assert parts["Air-well"].bounding_box()[3]<x-30
    assert abs(parts["Static button"].bounding_box()[4]-g.B)<.005
    print("16 aft slots, flush static port, continuous flank to nose radius checked")
    assert abs(closed.volume()-stls["Tray"].volume()-math.pi*2.4**2*g.WALL)<.2
    sample = stls["Fit-toggle"].translate((0,g.SW_Y-11,g.SW_Z-11))
    assert overlap(bore,sample)<.002 and (rim-sample).volume()<.005
    for number,side,dy in ((1,"outer",3),(2,"centre",0),(3,"outer",-3)):
        centre(f"Rear switch lug {number} {side}",g.WALL+12.5,g.SW_Y+dy,g.SW_Z)
    throws = [solid(g.toggle_lever(angle).val()) for angle in range(-25,26,5)]
    for lever in throws:
        for k in ("Tray","USB-cover","905 nm pane","Rear switch nut","Rear switch washer"):
            clear("Toggle sweep / "+k,lever,parts[k])
    for key,i in (("USB gates EXT1-21",21),("Laser GND EXT1-22",22),("Laser enable IO4 via 1k",4)):
        x,y=term.host(1,i)
        assert overlap(parts[key],solid(g.cz(x,y,12.1,12.9,.31).val()))>.225
    centre(g.PACK,49,term.CELL_Y,40)
    a,b=np.reshape(parts[g.PACK].bounding_box(),(2,3))
    assert np.allclose(b-a,(65,36,10),atol=.002)
    assert a[1]>parts["Antenna"].bounding_box()[4]+1.9
    for x in term.STRAPS:
        assert parts["Cell strap "+str(x)].bounding_box()[2]>34
    for name in ("F1 inline fuse allowance","S3 BAT PH2","Cell plug J1 verify mate",
                 "U1 Adafruit 4654 MiniBoost Holybro","Q1 Q2 USB inhibit","U2 PCB3007-1 laser switch",
                 "U2 TPS22918","Q1 ZVNL110A","Q2 ZVNL110A"):
        assert name in parts
    centre("WD PA0086C",74.25,25,6.8)
    centre("WD run link",82.6,25,11.75)
    for n,(net,x,y) in term.WATCH.items():
        centre(f"WD chip leg {n} {net}",x,y,7.715)
    assert "WD STWD100NYWY3F" in parts and "WD C3 allowance" in parts
    print("Watchdog chip, five contacts, adapter and removable link checked")
    for net,(x,y) in term.BOOST.items():
        centre("U1 pad "+net,x,y,7.65)
    for i,(net,x,y) in term.SWITCH.items():
        centre(f"U2 pad {i} {net}",x,y,7.65)
    for key,(x,y) in [("Laser VCC from U2",term.SWITCH[6][1:]),("U2 feed from INA minus",term.SWITCH[1][1:]),
                      ("U2 ON to Q2",term.SWITCH[3][1:]),("U2 ground",term.SWITCH[2][1:]),
                      ("U1 OUT to Holybro only",term.BOOST["OUT"]),("U1 feed from INA minus",term.BOOST["VIN"]),
                      ("U1 EN to Q1",term.BOOST["EN"]),("U1 ground",term.BOOST["GND"])]:
        assert overlap(parts[key],solid(g.cz(x,y,7.8,8.8,.3).val()))>.26,key
    assert not any(("TCA9517" in n or "S9V11" in n or "Laser VCC from U1" in n) for n in parts)
    print("MiniBoost to Holybro only, separate laser switch and USB clamps checked")
    assert not any("Laser VCC USB" in k or "Soft pack allowance" in k for k in parts)
    print("65 x 36 x 10 cell, straps, monitor branch and switch endpoints checked")
    print("Rear toggle sweep, 4.8 mm bore, closed alternative and laser supply endpoints checked")
    assert "Air well seal" in parts and "USB-cover" in parts
    print("Continuous floor and roof under the straps checked")
    pin = parts["4 mm locking pin"]
    sample_key = stls["Fit-B-rail"].translate((g.DOCK-26,-53,0))
    sample_slot = stls["Fit-B-receiver"].translate((g.DOCK-32,-56,-3))
    # An old rail must still fit. Check both flanks and the backing over the full slide.
    for dx,dy in ((1,0),(-1,0),(0,-1)):
        assert overlap(sample_key.translate((dx*.13,dy*.13,0)),sample_slot)<.01
        assert overlap(sample_key.translate((dx*.15,dy*.15,0)),sample_slot)>1
    clear("B pin through rail",pin,sample_key)
    clear("B pin through receiver",pin,sample_slot)
    assert overlap(sample_key.translate((0,0,3)),pin)>20
    assert overlap(sample_key.translate((0,0,-1)),sample_slot)>10
    for lift in range(0,48,2):
        clear("B sample travel "+str(lift),sample_key.translate((0,0,lift)),sample_slot)
    clear("Full tray in B sample",tray,sample_slot)
    # The bench receiver must reproduce the entire sliding portion of every B dock.
    clip = solid(g.block(g.DOCK-33,g.DOCK+33,-56,-43,-4,g.H).val())
    def matches_sample(dock,reference):
        cut = dock ^ clip
        delta = (cut-reference).volume() + (reference-cut).volume()
        assert delta < .05, delta
    # Compare like resolutions. STEP uses finer triangles around the pin hole than STL.
    matches_sample(parts["Window-dock"],solid(g.receiver(0).val()) ^ clip)
    for k,s in stls.items():
        if k.startswith("Dock-"):
            # X centre and furthest outboard plane are invariant across the angle series.
            dock = s.translate((g.DOCK-47,-44-s.bounding_box()[4],-3))
            tag=k[-1] if k.endswith(("-A","-C")) else "B"
            if tag=="B":
                matches_sample(dock,sample_slot)
            v=g.FITS[tag]
            assert overlap(tray.translate((v-.01,0,0)),dock)<.01
            assert overlap(tray.translate((v+.02,0,0)),dock)>1
            assert overlap(tray.translate((0,-v-.01,0)),dock)>1
            clear(k+" pin",pin,dock)
            for lift in range(0,48,2):
                clear(k+" travel "+str(lift),tray,dock.translate((0,0,-lift)))
    assert overlap(tray.translate((0,0,3)),pin)>20  # cross-pin physically prevents lifting
    assert overlap(tray.translate((0,0,-1)),parts["Window-dock"])>10
    assert overlap(tray.translate((0,3,0)),parts["Window-dock"])>10
    print("Full B sample, matching docks, slide, lower stop, outward capture and pin engagement checked")
    # Check BOTH apertures including a 0.5 mm radial margin over 45 mm of travel.
    for y,r in ((-5.6,3.5),(4.4,4.75)):
        beam = solid(g.optical(g.cx(-46,-.5,y,0,r+.5)).val())
        for k,s in parts.items():
            if k!="905 nm pane":
                clear(k+" laser path",beam,s)
    for y in (-23,-9):
        moulding = solid(g.block(-8,1.49,y-5.8,y+5.8,10.1,16.4).edges("|X").fillet(1.6).val())
        clear("USB plug",moulding,tray)
        for lever in throws:
            clear("USB plug / lever sweep",moulding,lever)
        for k,s in parts.items():
            if k.startswith("Rear "):
                clear("USB plug / "+k,moulding,s)
    print("Optical and plug paths checked")
    for h in (.8,1.,1.2):
        print(f"At {h} m, predicted slant {h/math.sin(math.radians(g.PITCH)):.2f} m")
    assert not issues, issues


if __name__=="__main__":
    check(Path(sys.argv[1]) if len(sys.argv)>1 else g.HERE)
