"""Connector maps for CAD, Blender and the bench guide. See README for sources.
Coordinates in installed views. Looking down on the S3, USB at left, antenna right.
M10073 is flipped left/right for the solder-side view, keeping chamfers at the bottom.
"""
WELL_SHIFT = (-96,0,-11)  # x, y, z relative to the original well
CELL_Y = 12.5
STRAPS = (30,64)
# EXT1 and EXT2 are both numbered from the antenna end. Entries are net, destination.
EXT1 = (
    ("3V3","3.3 V rail"), ("3V3","3.3 V rail"), ("EN","Watchdog /RESET"),
    ("IO4","Laser rail enable"), ("IO5","USB sense"), ("IO6","Cell sense"),
    ("IO7","BMP585 INT"), ("IO15","Laser RXD"), ("IO16","Laser TXD via 1k"),
    ("IO17","Spare"), ("IO18","Spare"), ("IO8","RM3100 DRDY"),
    ("IO3","Strap"), ("IO46","Strap"), ("IO9","TDK INT1"),
    ("IO10","TDK CS"), ("IO11","TDK MOSI"), ("IO12","TDK SCK"),
    ("IO13","TDK MISO"), ("IO14","Reserved"), ("5V","USB Q1 + Q2"), ("GND","Common GND"))
EXT2 = (
    ("GND","Ground"), ("IO43","USB serial"), ("IO44","USB serial"), ("IO1","Spare"),
    ("IO2","Watchdog WDI"), ("IO42","RM3100 /CS"), ("IO41","RM3100 SCK"),
    ("IO40","RM3100 MOSI"), ("IO39","RM3100 MISO"), ("IO38","LED"),
    ("IO37","PSRAM"), ("IO36","PSRAM"), ("IO35","PSRAM"),
    ("IO0","Boot"), ("IO45","Strap"), ("IO48","I2C SDA"), ("IO47","I2C SCL"),
    ("IO21","Laser SW-SHOT"), ("IO20","USB D+"), ("IO19","USB D-"),
    ("GND","Ground"), ("GND","Ground"))
HEADER = {(row,i):data for row,pins in enumerate((EXT1,EXT2),1)
          for i,data in enumerate(pins,1)}


def host(row,i):
    assert (row,i) in HEADER
    return 31 + (11.5-i)*2.54, (-3.3 if row==1 else -28.7)


# 3DR M10073 Rev C.0 sheets 1 and 2. Pin 7 has a short local wire to 5.
# Signal, Olimex row and pad, jacket shown in the illustration.
MAG = {1:("nCS",2,6,"yellow"), 2:("SCK",2,7,"orange"),
       3:("MISO",2,9,"teal"), 4:("MOSI",2,8,"cyan"),
       5:("GND",2,1,"black"), 6:("VCC",1,1,"red"),
       7:("MODE_I2C",None,5,"black"), 8:("DRDY",1,12,"purple")}


def compass(i):
    assert i in MAG
    return 198+(5.75 if i<=4 else -5.75), 4.475-2*abs(i-(4 if i<=4 else 5))


def solder_view(i):
    x,y=compass(i)
    return 198-x, y


# TDK AN-000484 table 2. Host SPI only. Supply feeds go to JP1 and JP2.
TDK = {3:("INT1",15,"purple"),4:("CS",16,"yellow"),11:("GND",22,"black"),
       16:("SCK",18,"cyan"),18:("MOSI",17,"orange"),20:("MISO",19,"teal")}
QT = (("GND",2,21,"black"), ("3V3",1,2,"red"), ("SDA",2,16,"blue"), ("SCL",2,17,"yellow"))
# Adafruit front views, screw block at top of INA228. The SHT board faces +Y.
SHUNT = {49.5:"VIN-",53:"VBUS",56.5:"VIN+"}
BREAKOUT = {
    "INA228":("VIN","GND","SCL","SDA","VBUS","VIN-","VIN+","ALRT"),
    "BMP585":("VIN","3Vo","GND","SCL","SDO","SDA","CS","INT"),
    "SHT41":("VIN","3Vo","GND","SCL","SDA")}


def breakout(name):
    nets=BREAKOUT[name]
    for i,net in enumerate(nets):
        s=(i-(len(nets)-1)/2)*2.54
        if name=="SHT41":
            yield net,154.75-s+WELL_SHIFT[0],36.2,26.6+WELL_SHIFT[2]
        else:
            yield net,(53 if name=="INA228" else 125)+s,(7.95 if name=="INA228" else 19.55),7.6


# Component side in the installed orientation. U1 is rotated clockwise.
# Watchdog chip viewed from the top, three legs at left. Numbers refer to the chip.
WATCH = {1:("WDO",73.05,25.95),2:("GND",73.05,25),3:("EN",73.05,24.05),
         4:("WDI",75.45,24.05),5:("VCC",75.45,25.95)}
BOOST = {"VIN":(90.1,28.81),"GND":(90.1,26.27),"OUT":(90.1,23.73),"EN":(90.1,21.19)}
SWITCH = {1:("IN",80.31,7.46),2:("GND",80.31,10),3:("ON",80.31,12.54),
          4:("CT",72.69,12.54),5:("QOD",72.69,10),6:("OUT",72.69,7.46)}
# VCC is the switched cell. Never assign it an S3 header position.
LASER = {1:("GND",1,22,"black"),2:("VCC",None,None,"red"),3:("Reserved",None,None,None),
         4:("TXD",1,9,"white"),5:("RXD",1,8,"yellow"),6:("SW-SHOT",2,18,"purple")}


def check():
    assert list(SHUNT.values())==["VIN-","VBUS","VIN+"]
    assert list(breakout("BMP585"))[-1][:2]==("INT",133.89)
    assert len(HEADER)==44 and len({host(*p) for p in HEADER})==44
    assert host(1,1)[0]>host(1,22)[0] and host(1,1)[1]>host(2,1)[1]
    assert [HEADER[r,p][0] if r else 'pad 5' for _,r,p,_ in MAG.values()]==[
        'IO42','IO41','IO39','IO40','GND','3V3','pad 5','IO8']
    assert [HEADER[1,p][0] for _,p,_ in TDK.values()]==['IO9','IO10','GND','IO12','IO11','IO13']
    assert [HEADER[r,p][0] for _,r,p,_ in QT]==['GND','3V3','IO48','IO47']
    assert [HEADER[r,p][0] for _,r,p,_ in LASER.values() if r]==['GND','IO16','IO15','IO21']
    assert LASER[2]==("VCC",None,None,"red") and HEADER[1,21]==("5V","USB Q1 + Q2")
    assert [WATCH[i][0] for i in range(1,6)] == ["WDO","GND","EN","WDI","VCC"]
    assert HEADER[2,5][0]=="IO2" and HEADER[1,3][0]=="EN"
    assert HEADER[1,4]==("IO4","Laser rail enable")
    assert list(BOOST)==["VIN","GND","OUT","EN"]
    assert [SWITCH[i][0] for i in range(1,7)]==["IN","GND","ON","CT","QOD","OUT"]
    assert HEADER[1,10]==('IO17','Spare') and LASER[3][1] is None
    assert sorted(MAG,key=lambda i:(solder_view(i)[0],-solder_view(i)[1]))==[4,3,2,1,5,6,7,8]
    assert all(abs(solder_view(i)[0])==5.75 for i in MAG)
    assert all(abs(solder_view(i)[1]-(5.525-y))<1e-6
               for i,y in zip((4,3,2,1),(1.05,3.05,5.05,7.05)))


if __name__=="__main__":
    check()
    print("M10073 bottom view, EXT1/2, TDK, QT and laser routing checked")
