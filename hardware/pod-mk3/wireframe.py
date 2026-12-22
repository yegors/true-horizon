"""MK3 silhouette study. Unitless curves, with no fabrication dimensions."""
from math import cos, sin, pi, copysign
from pathlib import Path

out = ['''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1600 1000" width="1600" height="1000" role="img" aria-labelledby="title desc">
<title id="title">MK3 · Final flight pod</title>
<desc id="desc">Preliminary wireframe of a streamlined pod. The final shape, mount and internal layout are open.</desc>
<defs>
  <radialGradient id="back" cx=".53" cy=".46" r=".64">
    <stop stop-color="#143244"/><stop offset="1" stop-color="#040b14"/>
  </radialGradient>
  <pattern id="grid" width="50" height="50" patternUnits="userSpaceOnUse">
    <path d="M0 50V0H50" fill="none" stroke="#7bc8ef" stroke-width="1" opacity=".105"/>
  </pattern>
</defs>
<path fill="url(#back)" d="M0 0H1600V1000H0Z"/>
<path fill="url(#grid)" d="M0 0H1600V1000H0Z"/>
<g fill="none" stroke-linecap="round" stroke-linejoin="round">''']


def project(x,y,z):
    k = 1180/(1-.23*x+.18*y-.1*z)
    return 706+k*(.78*x+.626*y), 443+k*(.27*x-.34*y-.901*z)


def curve(pts,color,width,opacity=1):
    line = " ".join(f"{u:.1f},{v:.1f}" for u,v in pts)
    out.append(f'<polyline points="{line}" stroke="{color}" stroke-width="{width}" opacity="{opacity}"/>')


def surface(t,angle):
    # Rounded nose, shallow roof and long tail. Relative proportions only.
    width = .142*(1-.57*max(0,1-t/.55)**1.8-.8*max(0,(t-.64)/.36)**4.2)
    z = sin(angle)
    height = .055 if z>0 else .14
    y = cos(angle)
    return t*1.19-.59,width*copysign(abs(y)**.77,y),height*copysign(abs(z)**.81,z)*width/.142


def front(t,a):
    # Project the surface normal towards the observer for hidden-line contrast.
    v = surface(t,a)
    x = [b-c for b,c in zip(surface(t+.001,a),v)]
    y = [b-c for b,c in zip(surface(t,a+.001),v)]
    n = [y[i-2]*x[i-1]-y[i-1]*x[i-2] for i in range(3)]
    return sum(p*q for p,q in zip(n,(.57,-.71,.44)))>0


def grid(samples,major):
    points = []
    last = None
    for t,a in samples:
        visible = front(t,a)
        point = project(*surface(t,a))
        points.append(point)
        if (last is not None and visible != last):
            draw(points,last,major)
            points = [point]
        last = visible
    draw(points,last,major)


def draw(points,visible,major):
    if len(points)<2:
        return
    if visible:
        curve(points,"#a8e8ff" if major else "#77cdef",2.35 if major else 1.45,.95 if major else .78)
    else:
        curve(points,"#579dcc",1,.31)


for i in range(33):
    grid([(i/32,j*pi/72) for j in range(145)],i%8==0)
for j in range(24):
    grid([(i/96,j*pi/12) for i in range(97)],j%6==0)
for t in (0,1):
    curve([project(*surface(t,j*pi/72)) for j in range(145)],"#b2eaff",2.2)
# Fine amber datum and an indicative centreline probe.
curve([project(-.655,0,0),project(.68,0,0)],"#ff9954",1.3,.48)
for y in (-.006,.006):
    curve([project(.6,y,0),project(.675,y,0)],"#ffb06c",2.8)
curve([project(.675,.006*cos(i*pi/18),.006*sin(i*pi/18)) for i in range(37)],"#ffd8a2",2)
for x in (75,1525):
    for y in (75,925):
        curve([(x-11,y),(x+11,y)],"#84cbe7",1.4,.56)
        curve([(x,y-11),(x,y+11)],"#84cbe7",1.4,.56)
out.append('</g></svg>')
Path(__file__).with_name("wireframe.svg").write_bytes(("\n".join(out)+"\n").encode("utf8"))
