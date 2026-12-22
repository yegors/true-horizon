"""Routing study. Confirm keyed plugs and jumper orientation at the bench."""
import terminals as term
import routes


def dress(line, box):
    def wire(n,points,c,r=.34,bend=3):
        line(n,points,c,r,bend)

    # CN1 pin IDs from AN-000484. Column orientation remains schematic.
    for i,(n,(net,p,c)) in enumerate(term.TDK.items()):
        x,y=term.host(1,p)
        lane=-16+i*1.3
        v=-10+((n-1)//2-4.5)*2.54
        h=11.32 if n%2 else 13.86
        wire("CN1 "+str(n)+" "+net,[(x,y,12),(x,y,17+i*.54),(max(41,x),-6-i,21+i*.52),
              (62,lane,22+i*.36),(66,v,h),(75,v,h)],c,.37,4)
    # Independent feeds to the two voltage selectors with their shunts removed.
    for i,(name,y) in enumerate((("VDD",-28),("VDDIO",8))):
        x0,y0=term.host(1,2)
        wire("IMU "+name,[(x0,y0,12),(x0,y0,20),(65,y,23),(99,y,22),
                       (115.46,y-1.27,22),(115.46,y-1.27,16.8)],"red",.35)
    for i,(n,(net,row,j,c)) in enumerate((a for a in term.MAG.items() if a[0]!=7)):
        x,y=term.host(row,j)
        u,v=term.compass(n)
        a=207.3 if n<=4 else 189.2
        lane=-36.2+i*.95
        wire("MAG "+str(n)+" "+net,[(x,y,12),(x,y,19+i*.72),(x+2,-27,24+i*.5),
              (64,lane,24+i*.55),(100,lane,25+i*.53),(139,lane,20+i*.5),(167,lane,8+i*.65),
              (185,-24,6+i*.74),(a,-10,5.65+i*.5),(a,v,5.64),(u,v,5.74)],c,.214,1.1)
    wire("MAG 7 mode to 5",[(192.25,.475,5.81),(190.1,.475,5.77),(190.1,4.475,5.77),
                             (192.25,4.475,5.81)],"black",.145,.44)

    # Shared QT trunk. Untested airspeed cable ends remain loose.
    for i,(net,row,p,c) in enumerate(term.QT):
        x,y=term.host(row,p)
        a=1.5-i
        wire("QT feed "+net,[(x,y,12),(x,y,20+i*.65),(x,2+a,22+i*.68),
             (39,5+a,24+i*.68),(36,16+a,13),(36,16+a,9.3),(40,16+a,9.3)],c,.34)
        wire("QT trunk "+net,[(65.8,16-a,9.3),(67,16-a,9.3),(71,16-a,17+i*.7),
             (91,16.6-a,19+i*.65),(99,26.5+a,14),(104,26.5+a,9.6),(112.12,26.5+a,9.3)],c,.34)
        wire("QT to SHT41 "+net,[(36,16+a,9.3),(36+a*.7,21,14),(42+a*.7,26,17),
             (42+a*.7,29,21),(42+a*.7,32,21),(42+a*.7,37.6,21.8+a),
             (45.82,37.6,21.8+a)],c,.295)
        wire("SDP33 check "+str(i+1),[(148,30+a,11),(160+a,30+a,11),(160+a,26.5,10.7)],"grey",.31)
        wire("Holybro check "+str(i+1),[(134,-20+a,12.6),(136,-20+a,9.6),(138,-20+a,9.6)],"grey",.31)
    x,y=term.host(1,7)
    _,ix,iy,iz=list(term.breakout("BMP585"))[-1]
    wire("BMP interrupt",[(x,y,12),(x,y,26),(52,6,26),(82,14,21),(97,21,18),
         (112,15,17),(ix,15,14),(ix,iy,13),(ix,iy,iz+.12)],"white",.32,5)

    for i,(net,row,j,c) in enumerate((("WDI",2,5,"teal"),("RESET",1,3,"white"),
                                     ("VCC",1,1,"red"),("GND",2,22,"black"))):
        x,y=term.host(row,j)
        wx,wy=((78.06,22.46),(70.44,27.54),(78.06,27.54),(70.44,25))[i]
        wire("Watchdog "+net,[(x,y,12),(x,y,16+i*.72),(x+2,y+5,20+i*.73),
              (46+i,0,24+i*.62),(58,i,24+i*.7),(65+i,19+i*1.25,22),
              (wx,wy,14+i*.7),(wx,wy,7.8)],c,.332,4)
    wire("Watchdog enable",[(70.44,22.46,7.8),(70.44,22.46,10),(77,21.3,10),(82.6,23.73,8)],"yellow",.28)
    wire("Watchdog link ground",[(70.44,25,8),(70.44,25,10.8),(78.9,26.7,10.6),(82.6,26.27,8)],"black",.29)
    for n,(net,row,p,c) in term.LASER.items():
        if not row: continue
        v=16+n-3.5
        x,y=term.host(row,p)
        if n==1:
            pts=[(x,y,12),(x,y,17),(x,1,19+n),(30,1,20+n),(36.7+n,5,21),
                 (37+n,11,18.6)]
        else:
            pts=[(x,y,12),(x,y,19+(n-4)*1.2),(x+1,3,22+n*.4),(38,6,22+n*.4)]
        wire("LR "+str(n)+" "+net,pts+[(38,v,17.86),(34.84,v,17.86)],c,.42 if n<3 else .31)

    # Battery disconnect, panel switch and in-line shunt. In lid-off views the pack is unplugged.
    for tag,(path,r,col) in routes.power().items():
        if not tag.startswith("Cell lead"):
            wire(tag,path,col,r)
    wire("Battery plus",[(28,17.5,27),(28,16,27),(26,-13,28),(15,-13,26)],"red",.59)
    wire("Switch return",[(15,-16,26),(31,-19,28),(36,21,28),(56.5,27,22),
                          (56.5,27,13),(56.5,24,13)],"red",.58)
    wire("Battery via INA228",[(49.5,24,13),(49.5,30,17),(42,30,23),
                              (37,12,22),(33,3,15),(25,-7,17),(24,-24,15.6)],"red",.57,2)
    box("Insulated branch",49.5,29.7,17,2.25,2.25,2.25,"red",.42)
    box("Power branch",55.25,29.6,19,2.24,2.2,2.2,"red",.32)
    for k,net in enumerate(("cyan","teal","black")):
        wire("Holybro direct bus check",[(86,16+k,19),(104,18+k,16),(128,16+k,20),(140+k,7,20),
                          (140+k,-17,17),(139,-20+k,13)],net,.29)
    wire("Common sources",[(86.5,10,8),(84,10,14),(80.31,10,14)],"black",.35)
    wire("Common gates",[(92.5,7.4,8),(92.5,12.6,8)],"purple",.31)
    box("R3 series",84,11,16.45,1.35,1.35,3.65,"cream",.2)
    for k in (0,1,2):
        box("Harness comb",84+30*k,-33.33,26.2,1.75,7,.85,"rubber",.3)
