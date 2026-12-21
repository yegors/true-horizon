"""Print-scale cutting templates. Values are compressed stack heights, in mm."""
from pathlib import Path

def write(out):
    svg = ['<svg xmlns="http://www.w3.org/2000/svg" width="270mm" height="183mm" viewBox="0 0 270 183">',
           '<rect width="270" height="183" fill="white"/>',
           '<g font-family="Arial, sans-serif" font-size="3.4" fill="#24333e">']
    def text(x,y,s,bold=False):
        weight = 700 if bold else 400
        svg.append(f'<text x="{x}" y="{y}" font-weight="{weight}">{s}</text>')
    def rect(x,y,w,h,r):
        svg.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="none" stroke="#141f2d" stroke-width=".18"/>')
    def perimeter(i):
        t,n = 11-i,23-i
        svg.append(f'<path d="M11 {i}H191a{n} {n} 0 0 1 {n} {n}v40a{n} {n} 0 0 1 -{n} {n}H11a{t} {t} 0 0 1 -{t} -{t}V11a{t} {t} 0 0 1 {t} -{t}z" fill="none" stroke="#141f2d" stroke-width=".18"/>')
    text(9,9,"MK1-B    /    SEAL PATTERNS     •     MILLIMETRES",True)
    text(9,15,"Print landscape at actual size. Check the 50 mm bar. Cut along both outlines and keep each ring intact.")
    svg.append('<path d="M207 6v4m50 -4v4m-50 -2h50" fill="none" stroke="#141f2d" stroke-width=".27"/>')
    text(227,15,"50 mm")
    svg.append('<g transform="translate(10 23)">')
    perimeter(0)
    perimeter(2.4)
    svg.append('</g>')
    text(21,63,"01     Lid    /    214 × 86",True)
    text(21,70,"2.4 mm wide. Aim for 0.5 mm after compression. Dry-fit the ring before applying adhesive.")
    text(229,67,"Nose  →",True)
    # Cup, optical pane and removable USB cap. The cap bond clears both locating ribs.
    rect(10,124,43,24,2)
    rect(11.8,125.8,39.4,20.4,1)
    rect(87,125,25.6,15.6,0)
    rect(89.2,126.8,21.1,12,4.8)
    rect(168,126,31,11.6,2)
    rect(170.1,127.95,26.8,7.7,1.45)
    text(10,119,"02     Air well",True)
    text(10,155,"0.4 mm bond line")
    text(87,119,"03     Optical pane",True)
    text(87,155,"0.4 mm bond line")
    text(168,119,"04     USB cover",True)
    text(168,155,"Thin removable sealing film")
    text(222,119,"05     Rear toggle",True)
    for r in (5.2,2.45):
        svg.append(f'<circle cx="236" cy="132" r="{r}" fill="none" stroke="#141f2d" stroke-width=".18"/>')
    text(222,149,"0.4 mm compressed")
    text(222,155,"Check nut engagement")
    text(10,167,"Check the actual material, printed edges and clearance at each aperture. Do not cover the sensor vents or static port.")
    text(10,174,"The probe needs a separate flexible bush sized to its barrel. These templates do not establish water resistance.")
    svg.append('</g></svg>')
    (out/"Seals.svg").write_text("\n".join(svg),encoding="utf8")

if __name__=="__main__":
    write(Path(__file__).resolve().parent)
