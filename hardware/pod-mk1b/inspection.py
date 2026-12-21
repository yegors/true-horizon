"""SolidCraft inspection plate. Text and leaders belong only to the guide."""
from pathlib import Path
import json
import subprocess
import sys
import cadquery as cq
import generate as g
import terminals as t


def inspection(out):
    # Strip the case, bundles and plugs that obscure connection points.
    a=cq.Assembly.load(str(out/"MK1-B.step"))
    items={}
    for s,key,loc,col in a:
        name=key.split("/")[-1]
        if name in ("Rear switch to INA228","INA228 to battery socket"):
            continue
        if name.startswith(("EXT","S3 socket","S3 BAT","INA","Rear battery","Rear switch","WD ","EV ICM",
                            "U1 Adafruit","U1 inductor","U1 pad","U2 pad","U2 PCB","U2 TPS",
                            "Q1 Q2","Q1 ZV","Q2 ZV","Cell plug","F1 inline",
                            "ICM","IMU right","IMU jumper","mRo","RM3100","BMP","MS5525",
                            "Holybro I2C","SDP33","SHT","LR1200","Laser plug","Olimex","USB C",
                            "WROOM","Antenna","Power terminals","Hose barb","Optic")):
            clr="#"+"".join(f"{round(x*255):02x}" for x in col.toTuple()[:3])
            items[name]=(s.moved(loc),clr)
    assert "mRo RM3100" in items
    gold="#ffbb48"
    blue="#77e8ef"
    ink="#f2f6fb"
    navy="#172934"
    def add(name,shape,color):
        items[name]=shape,color

    font=Path(__file__).resolve().parents[2]/"app/android/app/src/main/assets/fonts/Barlow-SemiBold.ttf"
    def word(x,y,z,txt,size=2.5,color=ink,rot=0):
        letters=(cq.Workplane("XY").text(txt,size,.12,fontPath=str(font),combine=False)
                .rotate((0,0,0),(0,0,1),rot).translate((x,y,z)))
        add(f"Label {len(items)} {txt.replace('/','-')}",cq.Compound.makeCompound(letters.vals()),color)

    # Terminals are named individually in the body list and on the inspection face.
    add("Legend base",g.pad(102.5,9,241,114,-1,0,4),navy)
    for i,(x,y,label,sub) in enumerate([
        (11,39,"LR1200E2","1 GND   2 VCC   3 NC   4 TX   5 RX   6 SHOT"),
        (77,40,"STWD100","WATCHDOG    +    LINK"),
        (76,3,"U2   22918","CELL TO LASER"),
        (97,40,"U1   4654","HOLYBRO ONLY"),
        (123,42,"BMP585","QT      INT"),
        (58,46,"SHT41","QT    AIR WELL"),
        (160,33,"SDP33","1 VCC   2 SCL   3 SDA   4 GND"),
        (150,-37,"MS5525DSO","I2C    CHECK PLUG"),
        (113,-37,"EV ICM-45686","CN1    INT1  3     CS  4     GND  11     SCK  16     MOSI  18     MISO  20"),
        (198,-12,"RM3100","PADS BELOW"),
        (31,-40,"OLIMEX ESP32-S3","USB LEFT     EXT1 ABOVE     EXT2 BELOW")]):
        word(x,y,11,label,2.65)
        word(x,y-3,11,sub,1.55,blue)
    word(108,59,.2,"MK1-B     /     TERMINALS     +     SIGNALS",3.4)
    word(28,46,11,"1S   3000 mAh",1.9,gold)
    word(29,31,28.5,"J1",1.8,navy)
    word(28,22,29.7,"F1",1.8,navy)
    word(89.5,12.6,13.15,"Q1",1.6)
    word(89.5,7.4,13.15,"Q2",1.6)
    for n,(net,x,y) in t.WATCH.items():
        word(x+(-1.62 if n<4 else 1.62),y,7.85,str(n)+" "+net,.65,gold)
    word(82.6,25,16,"J",1.4)
    word(96.4,27,11.7,"U1",1.75)
    word(76.5,10,9,"U2",1.3)
    word(25,-24,15.7,"BAT",1.5,navy)
    for name,(x,y) in t.BOOST.items():
        word(x+2.4,y,7.74,name,1.04,gold)
    for n,(net,x,y) in t.SWITCH.items():
        word(x+(1.6 if n>3 else -1.6),y,7.74,net,.8,gold)
    word(108,53,.2,"TOP VIEW      |      FIT REFERENCE      |      VERIFY CABLE ORDER BEFORE POWER",1.94,gold)
    for (row,i),(net,role) in t.HEADER.items():
        x,y=t.host(row,i)
        sign=1 if row==1 else -1
        word(x,y+sign*1.65,12.15,str(i),1.25,gold)
        word(x,y+sign*4.5,12.15,net,1.36,ink,90)
    for name,x,y,z in (("INA",42,16,11),("BMP",114,26.5,11.1),("SHT",48,37.5,30.9)):
        word(x+1,y,z,"QT",1.3,navy if name=="BMP" else gold)
    for j in range(10):
        for side in (0,1):
            n=1+2*j+side
            add("CN1 "+str(n)+" "+t.TDK.get(n,("verify",))[0],
                g.cx(89.8,92.75,-10+(j-4.5)*2.54,11.32+side*2.54,.31),gold)
    for x,net in t.SHUNT.items():
        word(x,22,16.25,net,1.06,navy)
    for model in t.BREAKOUT:
        if model=="SHT41": continue
        for net,x,y,z in t.breakout(model):
            word(x,y-2.55,z+.2,net,1.04,gold,90)
    word(143,-20,12.6,"GH",1.15,navy)
    word(160,24.65,12.6,"I2C",1.15,navy)
    word(7.1,-14.6,30.06,"BATTERY",1.55)
    word(7.1,-17.4,30.06,"TOGGLE",1.55,blue)
    for y,tag in ((-13,"1"),(-16,"2"),(-19,"3")):
        word(11.6,y,30.06,tag,1.2,blue)
    word(53,16,12.5,"INA228 QT",2)
    # Solder-face enlargement at 2x. Keep chamfers below pad 1 and pad 8.
    x0,y0=198,30
    board=items["mRo RM3100"][0].scale(2)
    board=board.translate((-396,0,-12)).rotate((0,0,0),(0,1,0),180)
    add("RM3100 solder view",board.translate((x0,y0,3.2)),"#135446")
    word(x0,47,.3,"M10073   BACK",2.7,gold)
    for n,(net,r,j,_) in t.MAG.items():
        u,v=t.solder_view(n)
        x,y=x0+2*u,y0+2*v
        add(f"Solder pad {n} {net}",g.pad(x,y,3,3,3.2,3.36,.15),gold)
        word(x,y,3.37,str(n),2,navy)
        word(x0+(-5.3 if u<0 else 5.3),y,3.3,"MODE" if n==7 else net,1.8)
        tag=t.HEADER[r,j][0] if r else "GND"
        word(x0+(-17.6 if u<0 else 17.6),y,.3,tag,2,blue)
    word(x0,14,.3,"7 TO 5   /   SPI",2)
    g.assembly(items,out/"Terminals.step")
    subprocess.run(["solidcraft-cli","run","Terminals.step","--save","Terminals.sc","--quiet"],cwd=out,check=True)
    camera=dict(target=[102.5,9,4],yaw=0,pitch=1.569,distance=300,fov=.43)
    subprocess.run(["solidcraft-cli","snapshot","Terminals.sc","--out","terminals-check.png",
                    "--camera",json.dumps(camera),"--width","1740","--height","880",
                    "--no-axes","--no-grid"],cwd=out,check=True)


if __name__=="__main__":
    inspection(Path(sys.argv[1]).resolve())
