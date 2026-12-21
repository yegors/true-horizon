"""A plumb gauge for the local dock angle. Its two contact points span 52 mm."""
import math
from pathlib import Path
import cadquery as cq
import trimesh as tm

ORIGIN = (65,98)
OUTLINE = [(0,25),(5,25),(9,12),(32,3),(56,0),(72,0),(72,20),
           (69,99),(67,102),(63,102),(0,77)]
WINDOW = [(6,31),(13,30),(32,23),(55,20),(65,20),(62,92),(6,70)]


def polar(deg,r):
    a = math.radians(deg)
    return (65-r*math.sin(a),98-r*math.cos(a))


def marks():
    # Each degree, longer every five degrees. Numbers read with the plumb hole at top.
    for deg in range(36):
        yield [polar(deg+d,r) for d,r in ((-.24,81),(.24,81),
              (.24,89 if deg%5==0 else 85),(-.24,89 if deg%5==0 else 85))]
    segments = [(0,2,True),(1,1,False),(1,-1,False),(0,-2,True),
                (-1,-1,False),(-1,1,False),(0,0,True)]
    for deg in range(0,36,5):
        x,y = polar(deg,93)
        for i,d in enumerate(str(deg)):
            for index in {"0":"012345","1":"12","2":"01643","3":"01623","5":"05623"}[d]:
                dx,dy,hor = segments[int(index)]
                u,v = (.99,.34) if hor else (.34,.98)
                yield [(x+dx+3.5*(i-(len(str(deg))-1)/2)+sx*u,y+dy+sy*v)
                       for sx,sy in [(-1,-1),(1,-1),(1,1),(-1,1)]]


def prism(points,z):
    return cq.Workplane("XY",origin=(0,0,z)).polyline(points).close().extrude(2)


def make(out):
    part = prism(OUTLINE,0).cut(prism(WINDOW,0)).cut(cq.Workplane().center(*ORIGIN).circle(1.2).extrude(3))
    # Recessed marks keep the thread free even when it rests on the scale.
    mark = [prism(q,1.4).val() for q in marks()]
    part = part.cut(cq.Workplane(obj=cq.Compound.makeCompound(mark[:36])))
    for seg in mark[36:]:
        part = part.cut(cq.Workplane(obj=seg))
    assert part.val().isValid()
    path = out/"print"/"Glass-angle.stl"
    part.val().exportStl(str(path),.02,.12)
    m = tm.load(path)
    assert m.is_volume and m.body_count==1
    print("Gauge", m.extents, m.volume,flush=True)
    def svg(q):
        return '<polygon points="'+' '.join(f"{x:.3f},{102-y:.3f}" for x,y in q)+'"/>'
    drawing = ['<svg xmlns="http://www.w3.org/2000/svg" width="82mm" height="112mm" viewBox="-5 -5 82 112">',
               '<g stroke="#20333c" fill="#fff" stroke-width=".3">',svg(OUTLINE),
               '<circle cx="65" cy="4" r="1.2"/><path d="M63 4h4 M65 2v4"/>',
               '</g><g fill="#16323e">',*(svg(q) for q in marks()),'</g>',
               '<path d="M0 25v52" stroke="#ee552a" stroke-width="1"/>',
               '<g fill="#16323e" font-family="sans-serif" font-size="3">',
               '<text x="37" y="18">THREAD HERE</text><path d="M58 15L64 7" stroke="#16323e" stroke-width=".35"/><text x="4" y="50" transform="rotate(-90 4 50)" text-anchor="middle">GLASS</text>',
               '<text x="9" y="38" font-weight="bold">MK1-B</text><text x="9" y="43">Window tilt</text>',
               '<text x="9" y="48">Degrees from vertical</text></g></svg>']
    (out/"Glass-angle.svg").write_text("\n".join(drawing),encoding="utf-8")


if __name__=="__main__":
    make(Path(__file__).resolve().parent)
