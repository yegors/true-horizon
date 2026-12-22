"""Print the MK1-B terminal guide from the same maps as the 3D model.
Use Python 3.11+, ReportLab 4, Pillow and Poppler. No browser is launched.
"""
from pathlib import Path
import sys
import subprocess
from reportlab.pdfbase import pdfmetrics as fm
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.pdfgen.canvas import Canvas
from reportlab.lib.colors import HexColor
from reportlab.lib.pagesizes import landscape, A4
from reportlab.lib.utils import ImageReader
import terminals as t
from dock_fit import FITS, RECEIVER_PLATE

HERE=Path(__file__).resolve().parent
OUT=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else HERE
FONT=HERE.parents[1]/"app/android/app/src/main/assets/fonts"
for f,weight in (("bold","SemiBold"),("normal","Medium")):
    fm.registerFont(TTFont(f,str(FONT/("Barlow-"+weight+".ttf"))))
ink="#102839"
dim="#425D69"
sea="#006F68"
cyan="#55E1CA"
snow="#F2F6F7"
rule="#CCD9DB"
white="#FFFFFF"
rust="#A04013"
sand="#FFF2E4"
gold="#F3B644"
colors=dict(black="#23313F",red="#D13737",teal="#179258",cyan="#10A7BF",yellow="#EEBA32",
            purple="#9559C4",orange="#F07631",white="#DAE3E8",blue="#375AD2")
pdf=OUT/"Terminals.pdf"
c=Canvas(str(pdf),pagesize=landscape(A4),invariant=True,pageCompression=1)
c.setTitle("MK1-B   /   Sensor and terminal guide")
c.setAuthor("True Horizon")
W,H=landscape(A4)
scale=W/900
Y=H/scale

def text(x,y,s,size=11,color=ink,align="left",font="normal",limit=860):
    length=fm.stringWidth(s,font,size)
    assert length<limit+.2, (s,length,limit)
    x-=length*{"left":0,"center":.5,"right":1}[align]
    assert 0<x<900-length,(s,x,length)
    c.setFillColor(HexColor(color))
    c.setFont(font,size)
    c.drawString(x,Y-y,s)

def rect(x,y,w,h,color,rad=0):
    c.setFillColor(HexColor(color))
    c.roundRect(x,Y-y-h,w,h,rad,stroke=0,fill=1)

def line(x,y,X,Z,color=rule,w=1):
    c.setLineWidth(w)
    c.setStrokeColor(HexColor(color))
    c.line(x,Y-y,X,Y-Z)

def dot(x,y,r,color):
    c.setFillColor(HexColor(color))
    c.circle(x,Y-y,r,fill=1,stroke=0)

def picture(file,x,y,w,h):
    p=OUT/(file+".png")
    if not p.exists(): p=HERE/(file+".png")
    image=ImageReader(str(p))
    iw,ih=image.getSize()
    k=min(w/iw,h/ih)
    c.drawImage(image,x+(w-k*iw)*.5,Y-y-(h+k*ih)*.5,iw*k,ih*k)

def label(x,y,s,color=sea):
    text(x,y,s,10,color,font="bold")

def heading(n,title,sub):
    c.scale(scale,scale)
    c.bookmarkPage("p"+str(n))
    c.addOutlineEntry(title,"p"+str(n))
    rect(0,0,900,5,sea)
    text(32,28,"TRUE HORIZON     /     MK1-B      +      ASSEMBLY REFERENCE",10,sea,font="bold")
    text(868,28,"WINDOW POD     /     %02d   OF   11"%n,10,dim,"right","bold")
    text(32,64,title,31,ink,font="bold")
    text(32,84,sub,12.4,dim)
    line(32,599,868,599)
    text(32,618,"BENCH ONLY     /     CHECK WIRING FIRST",9.6,dim,font="bold")
    for i,(x,s) in enumerate(zip((223,279,345,418,471,531,581,634,694,748,789),
        ("Layout","Compass","Controller","Range","Sensors","Hoses","Toggle","Battery","Power","Fit","Watchdog")),1):
        text(x,618,f"{i:02}   {s}",9.6,sea,font="bold")
        c.linkRect("", "p"+str(i),(x,Y-627,x+fm.stringWidth(f"{i:02}   {s}","bold",9.6),Y-602),relative=1,thickness=0)

def tip(x,y,w,title,body,warning=False):
    rect(x,y,w,53,sand if warning else snow,5)
    text(x+13,y+19,title,12,rust if warning else sea,font="bold",limit=w-25)
    text(x+13,y+38,body,11.4,ink,limit=w-25)

def route(row,n):
    return f"EXT{row}-{n:02}   /   {t.HEADER[row,n][0]}"

def row(x,y,width,title,net,dest,at=86,bt=181,mark=None):
    line(x,y+6,x+width,y+6)
    if mark:
        dot(x+4,y-4,4,colors[mark])
    text(x+(14 if mark else 0),y,title,12,sea,font="bold",limit=at-4-(14 if mark else 0))
    text(x+at,y,net,12,ink,font="bold",limit=bt-at-6)
    text(x+bt,y,dest,11.7,dim,limit=width-bt)

def overview():
    heading(1,"Where each sensor connects","Looking down with the wiring, probe and pressure cap lifted away. The USB sockets are at left. The nose points right.")
    # Pick points on the orthographic Blender view at the connector or sensor.
    w=836
    h=w*1864/4000
    cy=317
    picture("boards",32,cy-h/2,w,h)
    def tag(x,y,s,sub,u,v,top=True):
        px=450+(u-98.5)*w/230
        py=cy-v*w/230
        y0=y+18 if top else y-16
        elbow=cy+(-h/2+12 if top else h/2-12)
        for col,thick in [(white,3.3),(ink,1.22)]:
            line(x,y0,x,elbow,col,thick)
            line(x,elbow,px,py,col,thick)
        dot(px,py,5.4,white)
        dot(px,py,3.7,sea)
        text(x,y,s,12.4,ink,"center","bold")
        text(x,y+13,sub,10,sea,"center")
    for x,s,sub,u,v in [
        (91,"LR1200E2","Range   /   6 positions",34.8,16),
        (205,"INA228 QT","Battery monitor",47,22),
        (305,"SHT41","Air well   /   QT",58.75,36.5),
        (402,"STWD100","Watchdog",74.25,25),
        (508,"Static port","Hose to low ports",110,30),
        (621,"BMP585","Pressure   /   QT + INT",125,26.5),
        (796,"SDP33","Reference   /   I²C",160,24.7)]:
        tag(x,103,s,sub,u,v)
    for x,s,sub,u,v in [
        (92,"Rear switch","Battery only",2,-16),
        (248,"Olimex ESP32-S3","Controller   /   EXT1 + EXT2",31,-28.7),
        (464,"EV_ICM-45686","Motion   /   CN1",94,-10),
        (633,"MS5525DSO","Airspeed   /   4-pin GH",142.7,-20),
        (801,"RM3100","Compass   /   pads below",198,-3.5)]:
        tag(x,533,s,sub,u,v,False)
    text(32,576,"Pack removed. U1 boosts only the Holybro supply. U2 switches cell voltage to the laser. See pages 7–9 for wiring.",12,dim)
    c.showPage()


def compass():
    heading(2,"RM3100    /    Eight solder pads","mRo M10073  •  3DR Rev C.0 drawing  •  SPI wiring to the Olimex ESP32-S3  •  13 × 11.05 mm board, 2 mm pad pitch")
    rect(32,104,836,304,ink,10)
    text(450,129,"SOLDER SIDE FACING YOU     /     BOTH CLIPPED CORNERS DOWN",12.4,cyan,"center","bold")
    x0,y0=450,261
    k=19.3
    a=c.beginPath()
    for j,(u,v) in enumerate(((-6.5,5.525),(6.5,5.525),(6.5,-2.425),(3.9,-5.525),(-3.9,-5.525),(-6.5,-2.425))):
        (a.lineTo if j else a.moveTo)(x0+u*k,Y-y0+v*k)
    a.close()
    c.setFillColor(HexColor("#15534B"))
    c.setStrokeColor(HexColor("#60AC97"))
    c.setLineWidth(1.2)
    c.drawPath(a,fill=1,stroke=1)
    text(450,225,"M10073",19,white,"center","bold")
    text(450,244,"UNDERSIDE",10,cyan,"center","bold")
    text(450,264,"1.5 mm square pads",10,white,"center")
    text(450,343,"CLIPPED EDGE",10,cyan,"center","bold")
    for n,(net,r,p,color) in t.MAG.items():
        u,v=t.solder_view(n)
        x,y=x0+u*k,y0-v*k
        left=u<0
        s=-1 if left else 1
        rect(x-.75*k,y-.75*k,k*1.5,k*1.5,gold,2.2)
        text(x,y+5.5,str(n),16,ink,"center","bold")
        line(x+s*15,y,x+s*44,y,"#7D9BA5",1.4)
        dot(x+s*44,y,4.9,colors[color] if color!="black" else "#A8BCC4")
        desc=net if n!=1 else "nCS"
        text(275 if left else 625,y+4.5,desc,14,white,"right" if left else "left","bold")
        text(59 if left else 841,y+4.5,route(r,p) if r else "Link to pad 5",13.5,cyan,"left" if left else "right","bold")
    text(450,392,"PIN 1  =  LOWER LEFT, JUST ABOVE THE CUT     •     READ UPWARD ON THE LEFT, THEN DOWN ON THE RIGHT",11.4,white,"center","bold")
    picture("compass",32,423,215,162)
    text(266,443,"Before mounting the board",18,ink,font="bold")
    for j,s in enumerate([
        "Flip the component side at left over like a book. Keep the clipped edge down.",
        "Solder seven insulated leads. Use a short link from MODE_I2C (7) to GND (5) for SPI.",
        "Check for bridges. Verify 7 to 5 continuity and check 6 to 5 for a short before power.",
        "Use 3.3 V on pad 6. Leave space under the pads for the solder joints and strain relief."]):
        text(266,466+21*j,str(j+1).zfill(2),11,sea,font="bold")
        text(296,466+21*j,s,12.5,ink,limit=570)
    text(266,566,"The names are guide labels. The physical module can have a blank back.",11.7,dim)
    text(266,583,"If the shape or board revision differs, stop and check its own drawing.",11.7,rust,font="bold")
    c.showPage()


def controller():
    heading(3,"Olimex ESP32-S3    /    Header map","Rev B, component side up. USB at left and antenna at right. Both rows begin with pin 1 at the antenna end.")
    rect(32,195,836,212,ink,14)
    rect(54,210,792,182,"#A5343A",6)
    rect(515,252,208,98,"#D5DDE1",7)
    rect(725,252,100,98,"#252D40")
    for y in (240,315):
        rect(38,y,74,48,"#BBCAD3",5)
        rect(38,y+8,12,32,ink,2)
        text(82,y+28,"USB",12,ink,"center","bold")
    for x,y,s,size,col in [(296,287,"OLIMEX",18,white),(296,317,"ESP32-S3-DevKit-LiPo",15,white),
                           (619,306,"WROOM-1",16,ink),(775,305,"ANTENNA",12,white)]:
        text(x,y,s,size,col,"center","bold")
    for r in (1,2):
        upper=r==1
        y=223 if upper else 379
        sign=-1 if upper else 1
        for i in range(1,23):
            x=450+(t.host(r,i)[0]-31)*780/(21*2.54)
            net,dest=t.HEADER[r,i]
            used=dest.split()[0] in ("Watchdog","TDK","Laser","RM3100","I2C","BMP585","Supply","Ground","3.3") or dest.startswith("USB Q1")
            dot(x,y,11,gold if used else "#A6B7C2")
            text(x,y+3.9,str(i),11.6,ink,"center","bold")
            text(x,y+sign*20+3.4,net,10.6,white,"center","bold")
            line(x,y+sign*33,x,y+sign*40,sea if used else rule)
            c.saveState()
            c.translate(x,Y-(y+sign*46))
            c.rotate(90)
            text_offset=0 if upper else -fm.stringWidth(dest,"bold",10.7)
            c.setFillColor(HexColor(sea if used else dim))
            c.setFont("bold",10.7)
            c.drawString(text_offset,-3.5,dest)
            c.restoreState()
    label(32,504,"TOP ROW    /    J1   •   EXT1")
    label(462,504,"BOTTOM ROW    /    J3   •   EXT2")
    text(32,523,"Use EXT1-1 or EXT1-2 for 3.3 V. EXT1-22 is ground.",12)
    text(462,523,"Use EXT2-1, EXT2-21 or EXT2-22 for ground.",12)
    tip(32,537,836,"Gold contacts are in the proposed harness. Grey contacts stay free.",
        "Split the power and ground wires where needed. Leave pUEXT unplugged. IO numbers are the labels on the ESP32 board.")
    c.showPage()


def signals():
    heading(4,"Motion, range and watchdog","Look for the number 1 on each connector. The order can look reversed when you turn the plug around.")
    text(32,125,"EV_ICM-45686",19,ink,font="bold")
    text(32,145,"TDK   /   CN1   •   SPI",11.4,sea,font="bold")
    text(462,125,"LR1200E2",19,ink,font="bold")
    text(462,145,"ERDI   /   6 positions   •   serial",11.4,sea,font="bold")
    for i,(n,(name,p,col)) in enumerate(t.TDK.items()):
        row(32,172+26*i,405,"CN1-"+str(n),name,route(1,p),94,177,col)
    for n,(name,r,p,col) in t.LASER.items():
        dest=route(r,p) if r else ("U2 OUT   /   cell voltage" if n==2 else "Leave open")
        row(462,172+26*(n-1),405,"Pin "+str(n),name,dest,83,173,col)
    for x,y,s in [(32,335,"JP1-2  /  VDD      +      JP2-2  /  VDDIO"),(462,335,"TXD to IO16 through 1 kΩ after level checks")]:
        text(x,y,s,13.3,sea,font="bold")
    for x,lines in [(32,[
        "Pull the two factory voltage shunts before using external",
        "supplies. Verify the proposed 3.3 V feeds to both pin 2s.",
        "Leave CN1-19 (5 V) open. CN1-13 is also ground.",
        "CN1-6 is INT2 and CN1-17 is FSYNC. Leave both free."]),
        (462,["Verify the supplied harness and SW-SHOT polarity first.",
              "A series resistor cannot make 5 V logic safe for the S3.",
              "Use a suitable level translator if required. Keep the laser",
              "off until its rail, signal levels and enable state are verified."])]:
        for i,s in enumerate(lines): text(x,357+i*16,s,12,dim,limit=405)
    line(32,422,868,422)
    text(32,450,"STWD100    /    Automatic restart",17,ink,font="bold")
    text(462,450,"Laser power    /    Battery operation",17,ink,font="bold")
    for x,lines in [(32,["The ESP32 sends a regular signal on IO2.",
        "If it stops, the watchdog restarts the ESP32.",
        "Leave the RUN cap off until the software is ready. See page 11."]),
        (462,["U2 pin 6 supplies cell voltage. USB inhibits U2.",
              "Allow about 350 mA at startup plus the other loads.",
              "IO4 enables U2. IO21 controls SW-SHOT."])]:
        for i,s in enumerate(lines): text(x,474+i*18,s,12.4,dim,limit=406)
    tip(32,537,836,"Check 3.3–5.0 V at the laser during startup and ranging. Never feed it from the 5.2 V MiniBoost.",
        "Keep TX and SW-SHOT high impedance while U2 is off. Check for leakage on all signals with USB present before attaching the laser.",True)
    c.showPage()


def bus():
    heading(5,"Pressure, humidity and power","The three Adafruit boards use STEMMA QT. The two airspeed cables require independent checks before joining the bus.")
    text(32,122,"STEMMA QT    /    Keyed 4-pin",18,ink,font="bold")
    text(32,142,"I²C at 100 kHz   •   standard Adafruit lead colours",11.7,sea,font="bold")
    for i,(net,r,n,col) in enumerate(t.QT):
        row(32,169+26*i,404,"QT "+str(i+1),net,route(r,n),87,170,col)
    text(32,284,"INA228 QT    /    0x40",15,ink,font="bold")
    for i,s in enumerate(["Screws at top, left to right     VIN−   /   VBUS   /   VIN+",
            "VIN+ to switched cell positive. VIN− to the load positive.",
            "For high-side sensing, connect VBUS to VIN+ using the",
            "rear jumper. Keep cell negative on the common ground."]):
        text(32,305+i*17,s,12,dim,limit=398)
    text(32,394,"BMP585    /    0x47",15,ink,font="bold")
    text(32,414,"QT for power and data. Far-right INT to EXT1-07 / IO7.",12,dim)
    text(32,432,"The sealed pressure cap goes to the static tee.",12,dim)
    text(32,471,"SHT41    /    0x44",15,ink,font="bold")
    text(32,491,"Either QT socket serves temperature and humidity.",12,dim)
    text(32,509,"Splice at the INA228 QT feed. Seal the aft well entry.",12,dim)
    text(462,122,"Airspeed connectors",18,ink,font="bold")
    text(462,142,"Check both harnesses   •   grey tails in the wiring study",11.7,rust,font="bold")
    picture("pressure",462,153,405,176)
    for j,(title,lines) in enumerate([
            ("Holybro MS5525DSO   /   0x76",["4-pin GH. Holybro lists 4.75–5.25 V for this board family.",
                 "U1 OUT to VCC. Verify 3.3 V data and off-state leakage."]),
            ("EchoUAS SDP33   /   0x21",["I²C plug, red dot at pin 1. Match the actual harness.",
                  "1 VCC (3.3 V selected)     2 SCL     3 SDA     4 GND"])]):
        y=357+81*j
        text(462,y,title,15,ink,font="bold")
        for i,s in enumerate(lines): text(462,y+20+i*17,s,12,dim,limit=402)
    text(462,505,"Hoses    +  total pressure via trap       −  static reference",11.8,sea,font="bold")
    text(462,521,"Match the actual port signs. Tube colours show intent only.",11.4,dim)
    tip(32,537,836,"The two plugs look similar. Check what each wire does before connecting them.",
        "After verifying pin order and logic levels, SDA goes to IO48 and SCL to IO47. Isolate or translate any 5 V pull-ups.",True)
    c.showPage()


def hoses():
    heading(6,"Air lines    /    Three miniature tees","Measure the hole inside each hose. The sizes shown are the ones to try, pending a check against the hoses in the kits.")
    red,blue="#C24B24","#1565A1"
    def tag(x,y,w,s,col):
        rect(x,y-15,w,30,col,5)
        text(x+w/2,y+4,s,12,white,"center","bold",w-9)
    def tee(x,y,n,col):
        dot(x,y,15,col)
        dot(x,y,12,white)
        text(x,y+4,n,11.5,col,"center","bold")
    def small(x,y,cap,col):
        line(x,y,x,y+27,col,4.4)
        line(x,y+27,x,y+52,col,2.3)
        rect(x-9,y+19,18,16,col,3)
        text(x,y+31,"R",10,white,"center","bold")
        line(x,y+52,685,y+52,col,2.3)
        text(x+13,y+43,cap,11.6,col,font="bold")
    rect(32,103,836,121,snow,7)
    rect(32,234,836,124,snow,7)
    line(182,142,685,142,red,4.4)
    line(182,273,685,273,blue,4.4)
    tag(48,142,146,"Pitot   /   total",red)
    tag(48,273,146,"15161   /   static",blue)
    tag(238,142,108,"Water trap",red)
    tag(238,273,108,"NPT adapter",blue)
    tag(685,142,166,"MS5525DSO   +",red)
    tag(685,273,166,"MS5525DSO   −",blue)
    small(517,142,"1/16 in   ·   1.6 mm",red)
    small(517,273,"1/16 in   ·   1.6 mm",blue)
    tag(685,194,166,"SDP33   +",red)
    tag(685,325,166,"SDP33   −",blue)
    line(410,273,410,325,blue,4.4)
    line(410,325,346,325,blue,4.4)
    tag(166,325,180,"BMP585   /   sealed cap",blue)
    for y,col in ((142,red),(273,blue)):
        text(545,y-11,"3/32 in   ·   2.4 mm",11.6,col,font="bold")
    tee(517,142,"T1",red)
    tee(410,273,"T2",blue)
    tee(517,273,"T3",blue)
    text(32,388,"Check the kit hoses first",18,ink,font="bold")
    text(464,388,"Which connectors go where",18,ink,font="bold")
    for x,rows in [(32,[
       "Holybro / pitot    •    Try 2.4 mm ID. The MS5525DSO barb",
       "crest is 3.0 mm. Test the actual pitot nipple separately.",
       "SDP33    •    Use the two Echo kit tubes. Try 1.6 mm ID if",
       "replacing them. Both must seat in the recessed openings.",
       "BMP585    •    The chip has no hose barb. A sealed cap",
       "with a 3/32 in fitting is a separate part."]),
       (464,[
       "T1, T2 and T3    •    Three equal 3/32 in tees. Route",
       "the side branch of T2 to the pressure cap.",
       "R    •    Fit a 3/32 to 1/16 in straight reducer in each",
       "SDP33 line after the tee. Keep the runs short.",
       "Static adapter    •    1/8 in male NPT to 3/32 in hose",
       "barb. Check the hose end of the existing fitting."])]:
        for i,s in enumerate(rows):
            text(x,410+17*i+6*(i//2),s,12.2,ink,limit=400)
    tip(32,535,836,"Use the side pressure port or the spare pressure outlet on the probe. Never join them together.",
        "This is a routing plan. Verify fit, seals, port signs, bend clearance, zero and response on the bench with the final tubing.",True)
    c.showPage()


def power():
    heading(7,"Battery wiring and USB lockout","Use a protected cell. Three feeds share one current shunt. Remove USB and disconnect the pack before wiring.")
    picture("rear",32,102,300,203)
    text(358,123,"Nexxtech   /   4.8 mm panel hole",18,ink,font="bold")
    text(358,144,"Top view inside the tray     •     lug 1 toward the laser in this example",12,sea,font="bold")
    rect(358,155,510,114,snow,6)
    rect(401,162,6,100,dim)
    rect(384,195,17,34,dim,3)
    line(367,201,388,212,ink,5)
    rect(407,167,73,90,ink,6)
    text(444,208,"BATTERY",10,white,"center","bold")
    text(444,223,"TOGGLE",10,white,"center","bold")
    for n,dest in enumerate(("Cell positive through F1","INA228   /   VIN+","Insulate unused lug"),1):
        y=152+n*30
        rect(480,y-5,26,10,gold,2)
        dot(497,y,3,ink)
        text(470,y+4,str(n),12,white,"center","bold")
        if n<3:
            line(497,y,557,y,colors["red"],3)
            dot(557,y,3.4,colors["red"])
        text(569,y+4,dest,12,ink,font="bold")
    text(358,287,"Example only. With power removed, meter all three pairs in both positions.",12,ink)
    text(358,303,"Use a pair that closes only in ON. Check latching, DC rating and nut engagement.",12,ink)
    line(32,318,868,318)
    text(32,349,"Monitored cell voltage",18,ink,font="bold")
    text(462,349,"USB inhibit    /    Q1 and Q2   ZVNL110A",18,ink,font="bold")
    for x,data in [(32,[("VIN−","BAT+, U1 VIN and U2 IN"),("Cell −","Common GND including BAT−"),("U1 OUT","Holybro VCC only")]),
                   (462,[("EXT1-21","Both gates, R1 100 kΩ to GND"),("Both sources","Common GND"),("Drains","Q1 to U1 EN, Q2 to U2 ON")])]:
        for i,(a,b) in enumerate(data):
            row(x,377+28*i,405,a,"to",b,110,150)
    for x,notes in [(32,["Solder the INA228 VBUS link to VIN+ for high-side use.",
                         "Put F1 near the cell plug. Size it for the verified harness.",
                         "U2 OUT feeds only laser pin 2 at cell voltage.",
                         "See page 9 for the control circuit and test limits."]),
                     (462,["Verify each transistor pinout. Keep drains separate.",
                           "USB pulls both enables low through the two switches.",
                           "With USB absent, U1 has an onboard enable pull-up.",
                           "Keep U2 off by default using R2 on its ON input."])]:
        for i,s in enumerate(notes):
            text(x,462+i*17,s,12,dim,limit=405)
    tip(32,535,836,"EXT1-21 is the USB detection lead only. Never join it to the cell, U1 output or laser supply.",
        "Prove both outputs stay off on USB. Check for backfeed through I²C, the laser serial lines and SW-SHOT before connecting loads.",True)
    c.showPage()


def battery():
    heading(8,"Meshnology    /    3.7 V    3000 mAh","One removable cell under the lid. The battery view hides the lid and liner to show the pack in its installed position.")
    picture("battery",32,101,440,250)
    text(494,123,"65 × 36 × 10 mm    /    11.1 Wh",18,ink,font="bold")
    for i,s in enumerate(["The two 8 mm straps cradle the pack from below.",
                          "Fit a 1 mm insulating liner against the cover.",
                          "Leave slack at J1. Never compress the pouch.",
                          "Measure the actual plug and confirm polarity.",
                          "Meshnology lists a 1.25 mm two-pin plug.",
                          "Match its mate to the 2 mm Olimex battery lead.",
                          "Confirm pack protection, discharge rating and",
                          "4.20 V charge compatibility before connecting.",
                          "Expect over 30 h from empty at a verified 100 mA."]):
        text(494,150+18*i+9*(i//3),s,12.2,dim,limit=374)
    def node(x,y,w,title,sub,col=ink):
        rect(x,y,w,40,col,5)
        text(x+w/2,y+16,title,12.3,white,"center","bold",w-8)
        text(x+w/2,y+31,sub,10.6,white,"center","normal",w-7)
    for a,b in ((161,186),(285,310),(409,434),(556,585)):
        line(a,398,b,398,colors["red"],2.3)
    line(585,351,585,445,colors["red"],2.3)
    dot(585,398,3.5,colors["red"])
    for y in (351,398,445):
        line(585,y,607,y,colors["red"],2.3)
        line(737,y,756,y,sea if y==351 else rust,2)
    node(32,378,129,"Meshnology   +","1S    /    J1")
    node(186,378,99,"F1","Pack fuse")
    node(310,378,99,"SW1","Rear toggle")
    node(434,378,122,"INA228","VIN+      to      VIN−",sea)
    node(607,331,130,"Olimex BAT+","Bidirectional",sea)
    node(607,378,130,"U1 MiniBoost","USB inhibits EN",rust)
    node(607,425,130,"U2 TPS22918","USB inhibits ON",rust)
    node(756,331,112,"USB bench","Debug + charge",sea)
    node(756,378,112,"Holybro","4.75–5.25 V",rust)
    node(756,425,112,"Laser pin 2","Cell voltage",rust)
    text(32,446,"Cell negative and all returns join common ground. Never switch ground.",11.8,dim)
    text(32,484,"RUN",12,sea,font="bold")
    text(122,484,"USB absent, toggle ON. U1 powers only the Holybro. IO4 enables the laser after checking battery voltage.",12,ink)
    text(32,506,"BENCH",12,sea,font="bold")
    text(122,506,"Connect USB with SW1 off. Confirm both outputs are off. Turn SW1 on for charging. Turn it off before unplugging USB.",12,ink)
    tip(32,535,836,"Only charge a compatible, undamaged pack under supervision. Verify the board revision, cell limit and charger first.",
        "USB with the toggle off powers the board without charging the cell. Never use the supplied charge cable and board charger together.",True)
    c.showPage()


def rails():
    heading(9,"Two separate power supplies","Power both boards from the terminal marked VIN− on the INA228. Unplug USB and the battery before wiring.")
    text(32,122,"U1    /    Adafruit 4654 MiniBoost",17,ink,font="bold")
    text(462,122,"U2    /    TPS22918DBVT on PCB3007-1",17,ink,font="bold")
    text(32,143,"Holybro only    •    pads in the assembly view",12,sea,font="bold")
    text(462,143,"Laser only    •    see page 11 for the chip orientation",12,sea,font="bold")
    for i,(net,to) in enumerate(zip(t.BOOST,["Monitored cell positive","Common ground","Holybro VCC","Q1 drain, onboard pull-up"])):
        row(32,172+i*27,405,net,"to",to,74,112)
    for i,(n,to) in enumerate(zip(t.SWITCH,["Monitored cell positive","Common ground","R3, R2 and Q2 drain","Open","Open","LR1200E2 pin 2"])):
        row(462,172+i*27,405,"Pin "+str(n),t.SWITCH[n][0],to,78,145)
    text(32,296,"U1 is listed at 5.2 V. Allow only 50 mV above that.",12,rust,font="bold")
    text(32,315,"Measure ripple and overshoot at the small sensor load.",12,dim)
    line(32,331,868,331)
    for x,title,notes in [(32,"Test the Holybro before joining I²C",[
        "Use a dummy load first. Confirm 4.75–5.25 V during",
        "startup and steady operation across the cell range.",
        "Check SDA and SCL pull-ups separately. Connect to",
        "IO48 and IO47 only after verifying 3.3 V logic levels",
        "and no backfeed with U1 disabled. Otherwise unplug",
        "the branch with power off and provide isolation.",
        "Never connect the MiniBoost output to laser VCC."]),
        (462,"Keep the laser off by default",[
        "R2    100 kΩ from ON to ground. R3    1 kΩ from",
        "EXT1-04 / IO4 to ON. Q2 overrides IO4 on USB.",
        "C1    1 µF IN to GND. C2    100 nF OUT to GND.",
        "Fit close to U2. Check startup with the radio active.",
        "Firmware must disable U2 on USB, invalid telemetry",
        "or low battery. Set the limit from measured sag.",
        "The cutoff is proposed. It is absent from Mk1 code."])]:
        text(x,359,title,16,ink,font="bold")
        for i,s in enumerate(notes): text(x,383+19*i,s,12.1,dim,limit=405)
    tip(32,535,836,"Ensure 3.3–5.0 V at the laser, including its roughly 350 mA startup pulse. U2 cannot raise a low cell voltage.",
        "Verify both switches, the off state and the firmware cutoff under load. A battery protection circuit alone can trip too late for the laser.",True)
    c.showPage()


def fit():
    heading(10,"Static pressure and dock fit","Outboard view   •   The pitot points left. Approach flow travels from the probe toward the rear toggle.")
    picture("flow",32,100,836,249)
    text(65,138,"AIRFLOW",12,white,font="bold")
    line(65,152,268,152,white,2)
    line(257,145,268,152,white,2)
    line(257,159,268,152,white,2)
    # Orthographic projection from +Y, X=148 at centre, width 333 mm.
    a,b=[450+(148-x)*836/333 for x in (110,74)]
    for x in (a,b): line(x,181,x,207,white,1.2)
    line(a,185,b,185,white,1.2)
    rect((a+b)/2-32,157,64,23,ink,4)
    text((a+b)/2,173,"36 mm",13,white,"center","bold")
    text(a-16,224,"Flush static port",12,white,"right","bold")
    text(b+43,277,"SHT41 vents",12,white,"center","bold")
    text(32,379,"Check the side panel",17,ink,font="bold")
    text(462,379,"Revised B  /  reuse the full rail",17,ink,font="bold")
    for i,s in enumerate(["Use the matching tray and cover. The middle outboard",
                           "lid screw moved 9 mm forward to clear the air well.",
                           "Keep seams, adhesive edges and fasteners flush.",
                           "Compare static pressure to an independent reference",
                           "across flow speeds and yaw. Cover and uncover the",
                           "aft vents to check their effect. Geometry alone cannot",
                           "establish pressure accuracy."]):
        text(32,403+17*i,s,12,dim,limit=401)
    notes = {"A":"Tighter", "B":"New midpoint, awaiting print test", "C":"Slight wobble on the sample"}
    for i,(name,gap) in enumerate(FITS.items()):
        y=405+26*i
        if name=="B": rect(458,y-17,410,23,"#DCF4EC",4)
        for j in range(i+1): dot(468+j*12,y-4,3.7,sea)
        row(510,y,357,name,f"{gap:.2f} mm",notes[name],47,143)
    for i,s in enumerate(["Gaps apply per side and behind the rail. The old 0.10 mm",
                          "slot gripped over 45 mm. Print only the new receiver at",
                          f"100% using {RECEIVER_PLATE}. Check pin fit."]):
        text(462,481+17*i,s,12,dim,limit=400)
    tip(32,535,836,"Use the metal cross-pin and its retaining clip every time. Check the pin can only be removed deliberately.",
        "Stationary prototype. Vehicle attachment, independent restraint, window travel and retention under load still require physical validation.",True)
    c.showPage()


def watchdog():
    heading(11,"How to mount the two small chips","Each green board gives you bigger holes for wires. The tiny chip still has to be soldered to the metal strips in the middle.")
    def part(x,title,board,labels):
        text(x,119,title,17,ink,font="bold")
        text(x,140,board,12,sea,font="bold")
        rect(x,153,403,168,snow,8)
        cx=x+202
        rect(cx-78,165,156,141,sea,7)
        rect(cx-29,178,58,114,ink,5)
        dot(cx-16,193,5,white)
        for n,tag in labels.items():
            sign=-1 if n<4 else 1
            y=235+(tag[2]-25)*(-42/.95) if len(labels)==5 else 235+42*((n-2) if n<4 else (5-n))
            rect(cx+(29 if sign>0 else -51),y-6,22,12,"#DBE1E6",2)
            dot(cx+sign*64,y,8,gold)
            dot(cx+sign*64,y,4,ink)
            text(cx+sign*87,y+4,str(n)+"   "+tag[0],11.8,ink,"left" if sign>0 else "right","bold",110)
        text(cx,240,"TOP",12,white,"center","bold")
    part(32,"Watchdog    /    STWD100NYWY3F","Use the PA0086C board with five small contact strips.",t.WATCH)
    part(464,"Laser switch    /    TPS22918DBVT","Use the PCB3007-1 board with six small contact strips.",t.SWITCH)
    text(32,342,"View from above. Match the marked corner of each chip to the board’s 1. Stop if the markings are unclear.",12,ink,font="bold")
    text(32,360,"These numbers identify the chip legs. Check which larger hole connects to each leg with a meter before attaching wires.",11.7,dim)
    text(32,390,"Watchdog connections",16,ink,font="bold")
    text(464,390,"What the small black RUN cap does",16,ink,font="bold")
    for x,notes in [(32,[
        "1   WDO goes to the ESP32 reset pin, EXT1-03 (EN).",
        "2   GND goes to ground. 5   VCC goes to 3.3 V.",
        "3   EN goes to 3.3 V through 4.7 kΩ and to one RUN pin.",
        "      Connect the other RUN pin to ground.",
        "4   WDI goes to EXT2-05 (IO2) and through 10 kΩ to ground.",
        "Fit the 100 nF capacitor between legs 5 and 2."]),
        (464,[
        "Off the pins, the cap leaves the watchdog disabled.",
        "Use this setting when loading or testing software.",
        "On both pins, it turns the watchdog on. The ESP32",
        "must signal regularly or it will keep restarting.",
        "Only fit the cap after testing the new software.",
        "Disconnect USB and the battery before moving it."])]:
        for i,s in enumerate(notes): text(x,413+i*19,s,12,dim,limit=404)
    tip(32,535,836,"The watchdog’s EN pin and the ESP32’s EN pin do different jobs. Do not connect them together.",
        "Verify the ESP32 reset pin already has a resistor to 3.3 V. If missing, add 10 kΩ there. The laser switch wiring is on page 9.",True)
    c.showPage()


t.check()
for page in (overview,compass,controller,signals,bus,hoses,power,battery,rails,fit,watchdog):
    page()
c.save()
for n,file in enumerate(("Layout","RM3100","Headers","Motion-laser","Sensor-bus","Hoses","Rear-toggle","Battery-power","Power-pins","Flow-fit","Watchdog"),1):
    subprocess.run(["pdftoppm","-f",str(n),"-l",str(n),"-singlefile","-scale-to","2900","-png",str(pdf),str(OUT/file)],check=True)
