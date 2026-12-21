"""Cable bundles indicate routing space, not individual conductors. Mitre joins are schematic."""
import terminals as term

MS_PORTS = (("total",156.5,-22.85),("static",150,-20.15))
SDP_Y = (7.35,11.65)

def tube(points, radius, facets=None):
    import cadquery as cq
    p = [cq.Vector(*a) for a in points]
    path = cq.Wire.makePolygon(p)
    plane = cq.Workplane(cq.Plane(origin=p[0],normal=(p[1]-p[0])))
    profile = plane.polygon(facets,2*radius) if facets else plane.circle(radius)
    return profile.sweep(path,transition="right")


def plumbing(axis):
    red, blue = "#f6532f", "#299afa"
    # Split at the branch stations. The connecting tees are represented by their paths.
    return {
        "Pitot to trap": (tube([(199,-2,axis),(195,-2,axis),(195,-9,26),(201,-15,20),(201,-24,13),(197,-24,13)],2.2),red),
        "Trap to tee": (tube([(186,-24,13),(180,-24,13)],2.2),red),
        "Total to Holybro": (tube([(180,-24,13),(173,-24,13),(166,-22.85,26),(156.5,-22.85,26),(156.5,-22.85,17.4)],2.2),red),
        "T1 stub": (tube([(180,-21.8,13),(180,-17,13)],2.2),red),
        "R total reducer": (tube([(180,-17,13),(180,-1,13)],2.7),"#d7b68d"),
        "Total to SDP": (tube([(180,-1,13),(180,2,13),(175,7.35,26),(160,7.35,26),(160,7.35,15.4)],1.6),red),
        "Static feed": (tube([(110,13,27.5),(110,4,27.5),(121,4,35),(125,4,35)],2.2),blue),
        "Static to cap": (tube([(125,6.4,35),(125,26.5,35),(125,26.5,16)],2.2),blue),
        "Static to tee": (tube([(125,4,35),(177,4,35),(190,4,29)],2.2),blue),
        "T3 stub": (tube([(190,6.5,29),(190,15,29),(185,15,29)],2.2),blue),
        "R static reducer": (tube([(185,15,29),(169,15,29)],2.7),"#d7b68d"),
        "Static to SDP": (tube([(169,15,29),(165,15,29),(160,11.65,29),(160,11.65,15.4)],1.6),blue),
        "Static to Holybro": (tube([(190,1.1,29),(188,-14,31),(166,-14,31),(150,-20.15,31),(150,-20.15,17.4)],2.2),blue)
    }


def power():
    # Common to the STEP envelopes and the individual leads in the rendering.
    return {
        "Cell lead POS": ([(16.5,25,39),(11,25,39),(11,29,34),(22,32,32),(30.4,36,31),(30.4,36,26),(30.4,34,26)],.55,"red"),
        "Cell lead NEG": ([(16.5,27,41),(9,27,41),(9,30,37),(21,32,36),(27.6,37,31),(27.6,37,26),(27.6,34,26)],.55,"black"),
        "J1 to fuse": ([(29,28,27),(29,26.5,27)],.55,"red"),
        "Cell return": ([(26.1,28,26),(26.1,27.2,26),(24,27.2,27),(23,17,29),(22,-5,30),(27,-17,23),(26,-24,15.85)],.55,"black"),
        "U1 feed from INA minus": ([(55.95,30.4,19),(68,29.6,17),(83,30,18),(90.1,28.81,14),(90.1,28.81,7.7)],.4,"red"),
        "U2 feed from INA minus": ([(50.12,30,17.25),(55,29.1,19),(65,27,18),(78,16,23),(80.31,7.46,16),(80.31,7.46,7.7)],.49,"red"),
        "U1 ground": ([(90.1,26.27,7.7),(90.1,26.27,14),(86,21,16),(80.6,10.5,14.35)],.39,"black"),
        "U2 ground": ([(80.31,10,7.7),(80.31,10,14),(72,4,16),(63,-4,25),(43,-10,29.5),(30,-20,25),(26,-24,18)],.49,"black"),
        "U1 EN to Q1": ([(90.1,21.19,7.7),(90.1,21.19,14),(86.5,16,16),(86.5,13,8)],.33,"white"),
        "U2 ON to Q2": ([(80.31,12.54,7.7),(80.31,12.54,13),(84,11,14),(86.5,8,14),(86.5,8,8)],.33,"white"),
        "USB gates EXT1-21": ([(*term.host(1,21),12.05),(*term.host(1,21),20),
             (7,1,20),(31,1,20),(42,1,21.5),(55,2,19),(65,2,21),(85,2,28),(92.6,6.5,16),(92.6,6.5,8)],.34,"purple"),
        "Laser VCC from U2": ([(72.69,7.46,7.7),(72.69,7.46,13),(59,6,17),(47,7,20),
             (39,7,20),(39,14.5,17.85),(35.1,14.5,17.85)],.42,"orange"),
        "Laser enable IO4 via 1k": ([(*term.host(1,4),12.05),(*term.host(1,4),17),(54,1,19),
             (64,2,16),(78,11,16),(84,11,19),(84,11,14.45)],.32,"teal"),
        "U1 OUT to Holybro only": ([(90.1,23.73,7.7),(90.1,23.73,14),(99,20.4,14),(107,15,21),(130,15,22),
             (141,8,22),(141,-16,21),(141,-19,13)],.38,"orange")
    }


def harness():
    yellow, green, orange, white = "#efba46", "#4cc795", "#ff7946", "#cfd7e3"
    return {
        "Laser signal leads": (tube([(35.6,17.5,18),(42,17.5,18),(42,1,19),(29,-4,13)],1.05),white),
        # Use a fine polygon on the multi-bend gate lead to avoid a SolidCraft
        # spline seam at the elbow. Preserve its 0.68 mm maximum diameter.
        **{k:(tube(pts,r,24 if k.startswith(("USB gates","Laser enable")) else None),dict(red="#df3224",orange="#fd7b25",black="#131c22",
               white="#e4e4e1",purple="#af63de",teal="#23b289")[col]) for k,(pts,r,col) in power().items()},
        "Laser GND EXT1-22": (tube([(*term.host(1,22),12.05),(*term.host(1,22),17),
             (4.3,1,18),(30,1,18),(37.5,5,18),(37.5,13.5,17.85),(35.1,13.5,17.85)],.42),"#131c22"),
        "Motion SPI": (tube([(72.75,-10,11),(64,-10,11),(60,-10,23),(46,-5,18),(46,-5,12)],1.7),yellow),
        "Compass SPI": (tube([(41,-28,12),(41,-28,20),(63,-30,26),(139,-30,26),
                              (169,-32,7),(188,-18,7),(190,0,7)],1.4),yellow),
        "Watchdog": (tube([(25,-4,13),(25,-1,22),(45,-2,26),(60,4,26),(68,17,22),(71,22.5,13),(71,22.5,7.6)],1),white),
        "Sensor trunk": (tube([(18.3,-28.7,12.1),(18.3,-28.7,24),(22,-3,25),(46,2,27),(83,20,26),
                               (99,24,18),(111,26,9)],1.3),green),
        "Airspeed branch": (tube([(138,26,10),(144,30,12),(160,30,12),(160,26.5,10)],1.1),green),
        "Holybro lead": (tube([(141,0,18),(138,-18,19),(139,-18,9)],1.1),green),
        "OAT jumper": (tube([(36,16,9.3),(36,21,14),(42,26,17),(42,29,21),(42,37.5,21),
                             (45.8,37.5,21)],1),green),
        "Battery to rear switch": (tube([(28,17.5,27),(28,16.5,27),(26,-13,28),(16,-13,26)],.6),orange),
        "Rear switch to INA228": (tube([(16,-16,26),(31,-19,28),(36,21,28),(56.5,27,22),
                                        (56.5,26,13)],.6),orange),
        "INA228 to battery socket": (tube([(49.5,26,13),(49.5,30,17),(42,30,23),
                                           (37,12,22),(33,3,15),(25,-7,17),(24,-24,16.3)],.58),orange)
    }
