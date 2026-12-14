"""Sensor pod board, revision B: parts, pins, nets and placement.

Run:  python design.py      (checks the description and writes the drawings, netlist, placement and BOM)

Board frame: origin at the rear right corner seen from the component side, +x toward the
aircraft nose, +y toward the aircraft's left. The component side faces up, toward the belly.
The y = 0 edge is toward the pod's right-hand wall: USB-C, power switch and status light are there.

Revision B: the pod hangs under the belly, so the GNSS receiver is gone. The cell is a lithium-titanate
18650 that may be charged far below freezing, charged from a small air turbine through a three-phase
rectifier (or from USB on the bench). The magnetometer is a part that is in stock, at the nose end.
"""
from __future__ import annotations

import dataclasses
import os

from podpcb import (Board, Footprint, Pad, Part, board_svg, chip, header_row, quad, schematic_svg, two_row)

HERE = os.path.dirname(os.path.abspath(__file__))

W, H = 60.0, 38.0
MOUNT = [(2.5, 2.5), (57.5, 2.5), (2.5, 35.5), (57.5, 35.5)]
BARO_XY = (47.0, 11.0)
CAP_SCREWS = [(41.0, 11.0), (53.0, 11.0)]

# LCSC numbers and prices confirmed on the JLCPCB / LCSC parts pages on 2026-12-06 and 2026-12-07.
# Generic passives are filled in from JELLY below.
JELLY = {
    # value: (package, lcsc, unit price, description)
    "100 nF": ("0402", "C1525", 0.0021, "16 V X7R"),
    "220 nF": ("0402", "C16772", 0.0045, "16 V X7R"),
    "10 nF": ("0402", "C15195", 0.0038, "50 V X7R"),
    "1 uF": ("0402", "C52923", 0.0056, "25 V X5R"),
    "2.2 uF": ("0402", "C107369", 0.0105, "10 V X5R"),
    "4.7 uF": ("0603", "C19666", 0.0138, "16 V X5R"),
    "10 uF": ("0603", "C19702", 0.0111, "10 V X5R"),
    "22 uF": ("0805", "C45783", 0.0926, "25 V X5R"),
    "100 R": ("0402", "C25076", 0.0011, "1 %"),
    "470 R": ("0402", "C25117", 0.0009, "1 %"),
    "1 k": ("0402", "C11702", 0.0010, "1 %"),
    "1.1 k": ("0402", "C25860", 0.0012, "1 %"),
    "1.2 k": ("0402", "C25862", 0.0012, "1 %"),
    "1.5 k": ("0402", "C25867", 0.0018, "1 %"),
    "2.2 k": ("0402", "C25879", 0.0011, "1 %"),
    "4.7 k": ("0402", "C25900", 0.0012, "1 %"),
    "5.1 k": ("0402", "C25905", 0.0008, "1 %"),
    "10 k": ("0402", "C25744", 0.0010, "1 %"),
    "56 k": ("0402", "C25796", 0.0012, "1 %"),
    "100 k": ("0402", "C25741", 0.0012, "1 %"),
    "240 k": ("0402", "C64043", 0.0012, "1 %"),
    "732 k": ("0402", "C27016", 0.0009, "1 %"),
    "1 M": ("0402", "C26083", 0.0010, "1 %"),
}


# ------------------------------------------------------------------ footprints
def named(fp, name):
    return dataclasses.replace(fp, name=name)


def fp_esp32_s3_mini():
    pads = []
    for i in range(15):
        pads.append(Pad(str(1 + i), -7.0, 3.45 - 0.85 * i, 0.8, 0.4))
    for i in range(15):
        pads.append(Pad(str(16 + i), -5.95 + 0.85 * i, -9.5, 0.4, 0.8))
    for i in range(15):
        pads.append(Pad(str(31 + i), 7.0, -8.45 + 0.85 * i, 0.8, 0.4))
    for i in range(15):
        pads.append(Pad(str(46 + i), 5.95 - 0.85 * i, 4.5, 0.4, 0.8))
    pads.append(Pad("61", 0, -2.5, 4.6, 4.6))
    for n, (x, y) in zip(("62", "63", "64", "65"), ((-7, 4.5), (-7, -9.5), (7, -9.5), (7, 4.5))):
        pads.append(Pad(n, x, y, 0.8, 0.8))
    return Footprint("ESP32-S3-MINI-1", pads, (15.4, 20.5), 2.4, pin1=(-6.2, 4.0),
                     extras=[("antenna", 0, 7.72, 15.4, 5.05, "antenna")])


def fp_bmp585():
    xy = [(-1.225, 1.1), (-1.225, 0.0), (-1.225, -1.1), (0.0, -1.225), (1.225, -1.1), (1.225, 0.0), (1.225, 1.1), (0.0, 1.225)]
    pads = [Pad(str(i + 1), x, y, 0.55 if abs(x) > 1 else 0.8, 0.8 if abs(x) > 1 else 0.55) for i, (x, y) in enumerate(xy)]
    pads.append(Pad("9", 0, 0, 1.07, 1.06))
    return Footprint("LGA-9 3.25x3.25", pads, (3.25, 3.25), 1.86, pin1=(-1.2, 1.45),
                     extras=[("port_round", 0, 0, 2.2, 2.2, "port")])


def fp_ms4525():
    """Through-hole dual side port body, ports toward +x. Pins 1 to 4 on the +y row, 1 nearest the ports."""
    pads = []
    for i, x in enumerate((3.81, 1.27, -1.27, -3.81)):
        pads.append(Pad(str(1 + i), x, 6.35, 1.6, 1.6, shape="round", kind="th", drill=0.8))
    for i, x in enumerate((-3.81, -1.27, 1.27, 3.81)):
        pads.append(Pad(str(5 + i), x, -6.35, 1.6, 1.6, shape="round", kind="th", drill=0.8))
    return Footprint("MS4525DO DIP-8 12.7", pads, (9.9, 12.4), 7.2, pin1=(4.3, 5.4),
                     extras=[("port", 8.7, 2.15, 7.5, 2.6, "P1"), ("port", 8.7, -2.15, 7.5, 2.6, "P2")])


def fp_usb_c():
    xs = {"A1B12": -3.25, "A4B9": -2.45, "B8": -1.75, "A5": -1.25, "B7": -0.75, "A6": -0.25, "A7": 0.25, "B6": 0.75,
          "A8": 1.25, "B5": 1.75, "B4A9": 2.45, "B1A12": 3.25}
    pads = [Pad(n, x, 7.2, 0.6 if len(n) > 2 else 0.3, 1.3) for n, x in xs.items()]
    for (x, y) in ((-4.32, 6.6), (4.32, 6.6), (-4.32, 2.6), (4.32, 2.6)):
        pads.append(Pad("S", x, y, 1.0, 1.8, kind="th", shape="rect"))
    return Footprint("USB-C 16P SMD", pads, (8.94, 7.3), 3.26, body_off=(0, 3.65))


def fp_slide():
    pads = [Pad("1", -2.25, 2.2, 0.7, 1.4), Pad("2", 0.75, 2.2, 0.7, 1.4), Pad("3", 2.25, 2.2, 0.7, 1.4)]
    for x in (-3.65, 3.65):
        pads.append(Pad("MP", x, 0.9, 0.9, 1.0))
    return Footprint("MSK12C02", pads, (6.7, 2.8), 1.4, body_off=(0, 1.4), extras=[("metal", -0.75, -0.4, 1.3, 1.0, "knob")])


def fp_tact():
    return Footprint("TS-1088 3.9x2.9", [Pad("1", -2.1, 0, 1.0, 1.7), Pad("2", 2.1, 0, 1.0, 1.7)], (3.9, 2.93), 2.0)


def fp_sot23():
    return Footprint("SOT-23", [Pad("1", -0.95, -1.1, 0.6, 0.8), Pad("2", 0.95, -1.1, 0.6, 0.8), Pad("3", 0, 1.1, 0.6, 0.8)],
                     (2.9, 1.3), 1.1)


def fp_ph_top(n):
    """JST PH top-entry SMD header (BnB-PH-SM4-TB), in the KiCad library footprint's own frame."""
    w = (n - 1) * 2.0
    pads = [Pad(str(i + 1), -w / 2 + 2.0 * i, -0.5, 1.0, 5.5) for i in range(n)]
    pads += [Pad("MP", -w / 2 - 2.4, 1.75, 1.6, 3.0), Pad("MP", w / 2 + 2.4, 1.75, 1.6, 3.0)]
    return Footprint(f"JST PH {n}P top entry SMD", pads, (w + 5.95, 5.0), 6.0, body_off=(0, 1.75))


def fp_sod123():
    """Pad 1 is the cathode."""
    return Footprint("SOD-123", [Pad("1", -1.65, 0, 0.9, 1.2), Pad("2", 1.65, 0, 0.9, 1.2)], (2.7, 1.6), 1.1)


def fp_sod123f():
    """Pad 1 is the cathode."""
    return Footprint("SOD-123F", [Pad("1", -1.4, 0, 1.1, 1.1), Pad("2", 1.4, 0, 1.1, 1.1)], (2.7, 1.7), 1.0)


def fp_fuse1206():
    return Footprint("F 1206", [Pad("1", -1.4, 0, 1.25, 1.75), Pad("2", 1.4, 0, 1.25, 1.75)], (3.2, 1.6), 0.9)


def fp_wirepads(n):
    fp = header_row(f"wire pads {n} x 2.0", n, 2.0, (1.3, 2.5), ((n - 1) * 2.0 + 1.3, 2.5), 0.05)
    return fp


def fp_testpad():
    return Footprint("testpad", [Pad("1", 0, 0, 1.5, 1.5, shape="round")], (1.5, 1.5), 0.05)


def fp_ftc2520():
    """Molded power inductor, 2.5 x 2.0 x 1.2 mm."""
    return Footprint("L 2.5x2.0", [Pad("1", -0.82, 0, 0.95, 2.5), Pad("2", 0.82, 0, 0.95, 2.5)], (2.6, 2.1), 1.2)


def fp_vson10():
    fp = two_row("VSON-10 3x3", 5, 0.5, 2.8, 0.24, 0.6, (3.0, 3.0), 1.0)
    fp.pads.append(Pad("11", 0, 0, 1.65, 2.4))
    return fp


def fp_sot563():
    return two_row("SOT-563", 3, 0.5, 1.48, 0.3, 0.67, (1.2, 1.6), 0.6)


def fp_sot23_6():
    return two_row("SOT-23-6", 3, 0.95, 2.6, 0.6, 1.1, (1.6, 2.9), 1.25)


def fp_lga14():
    return quad("LGA-14 2.5x3", (4, 3, 4, 3), 0.5, (2.5, 3.0), 0.25, 0.475, 0.91)


def fp_lga12():
    return quad("LGA-12 2x2", (4, 2, 4, 2), 0.5, (2.0, 2.0), 0.35, 0.375, 0.7, inset=-0.05)


R0402, C0402, C0603, C0805 = chip("0402"), chip("0402"), chip("0603"), chip("0805")


# ------------------------------------------------------------------ board
def build():
    b = Board("Sensor pod, revision B", W, H, corner=1.5, layers=4, thickness=1.6)
    for i, (x, y) in enumerate(MOUNT):
        b.holes.append((x, y, 2.2, 5.0, f"M2 mount {i + 1}"))
    for i, (x, y) in enumerate(CAP_SCREWS):
        b.holes.append((x, y, 2.2, 3.6, f"static cap screw {i + 1}"))
    # the board is cut away under the module's antenna
    b.cutouts.append((6.6, -0.5, 24.8, 5.0, 0.6))
    b.zones.append(("static port cap, bare land", BARO_XY[0] - 8, BARO_XY[1] - 4, BARO_XY[0] + 8, BARO_XY[1] + 4,
                    dict(side="top", color="#e0a23c")))

    def add(ref, value, fp, pins, x, y, rot=0, sheet="", **kw):
        extra = {k: kw.pop(k) for k in ("label", "cad", "fill", "overhang", "exact") if k in kw}
        p = Part(ref, value, fp, pins, x, y, rot, sheet=sheet, **kw)
        for k, v in extra.items():
            setattr(p, k, v)
        return b.add(p)

    def two(ref, value, fp, n1, n2, x, y, rot=0, sheet="", **kw):
        if value in JELLY and "lcsc" not in kw:
            pkg, lcsc, price, desc = JELLY[value]
            kw.update(lcsc=lcsc, price=price)
            kw["desc"] = kw.get("desc") or desc
        return add(ref, value, fp, {"1": ("1", n1), "2": ("2", n2)}, x, y, rot, sheet, **kw)

    def R(ref, value, n1, n2, x, y, rot=0, sheet="", **kw):
        return two(ref, value, named(R0402, "R 0402"), n1, n2, x, y, rot, sheet, **kw)

    def C(ref, value, n1, n2, x, y, rot=0, sheet="", size="0402", **kw):
        fp = {"0402": C0402, "0603": C0603, "0805": C0805}[size]
        return two(ref, value, named(fp, "C " + size), n1, n2, x, y, rot, sheet, **kw)

    G = "GND"

    # ---------------------------------------------------------------- MCU
    esp = {"1": ("GND", G), "2": ("GND", G), "3": ("3V3", "3V3"), "4": ("IO0 / BOOT", "BOOT"), "5": ("IO1 / ADC1_0", "VBAT_SENSE"),
           "6": ("IO2 / ADC1_1", "VGEN_SENSE"), "7": ("IO3 (strap)", None), "8": ("IO4", "PGOOD_N"), "9": ("IO5", "I2C_SDA"), "10": ("IO6", "I2C_SCL"),
           "11": ("IO7", "BARO_INT"), "12": ("IO8", "MAG_INT"), "13": ("IO9", "IMU_INT1"), "14": ("IO10", "IMU_CS"),
           "15": ("IO11", "IMU_MOSI"), "16": ("IO12", "IMU_SCK"), "17": ("IO13", "IMU_MISO"), "18": ("IO14", "LSR_EN"),
           "19": ("IO15", "LSR_RXD"), "20": ("IO16", "LSR_TXD"), "21": ("IO17", "EN_5V"), "22": ("IO18", None),
           "23": ("IO19 / USB D-", "USB_DN"), "24": ("IO20 / USB D+", "USB_DP"), "25": ("IO21", "CHG_STAT"), "26": ("IO26", None),
           "27": ("IO47", "LSR_SW"), "28": ("IO33", None), "29": ("IO34", None), "30": ("IO48", None),
           "31": ("IO35", None), "32": ("IO36", None), "33": ("IO37", None), "34": ("IO38", "LED_STAT"),
           "35": ("IO39", None), "36": ("IO40", None), "37": ("IO41", None), "38": ("IO42", None),
           "39": ("TXD0", "TP_TX0"), "40": ("RXD0", "TP_RX0"), "41": ("IO45 (strap)", None), "42": ("GND", G), "43": ("GND", G),
           "44": ("IO46 (strap)", None), "45": ("EN", "EN_MCU")}
    for n in range(46, 66):
        esp[str(n)] = ("GND", G)
    add("U1", "ESP32-S3-MINI-1-N8", fp_esp32_s3_mini(), esp, 15.7, 10.25, 180, "mcu", mpn="ESP32-S3-MINI-1-N8", maker="Espressif",
        lcsc="C2913206", price=4.71, desc="Wi-Fi MCU module, 8 MB flash, PCB antenna, native USB", label="ESP32-S3", cad="Module", fill="#2a2f35")
    C("C13", "22 uF", "3V3", G, 26.2, 7.6, 90, "mcu", size="0805")
    C("C14", "100 nF", "3V3", G, 24.6, 8.9, 90, "mcu")
    R("R23", "10 k", "3V3", "EN_MCU", 5.7, 18.4, 0, "mcu")
    C("C15", "1 uF", "EN_MCU", G, 5.7, 19.5, 0, "mcu")
    tact = dict(mpn="TS-1088R-02026", maker="XUNPU", lcsc="C455280", price=0.054, desc="Tactile switch 3.9 x 2.9 mm")
    add("SW2", "BOOT", fp_tact(), {"1": ("1", "BOOT"), "2": ("2", G)}, 5.7, 8.6, 90, "mcu", **tact)
    add("SW3", "RESET", fp_tact(), {"1": ("1", "EN_MCU"), "2": ("2", G)}, 5.7, 14.7, 90, "mcu", **tact)
    R("R24", "1 k", "LED_STAT", "LED_STAT_A", 50.6, 3.9, 0, "mcu")
    add("D1", "green", named(C0603, "LED 0603"), {"1": ("A", "LED_STAT_A"), "2": ("K", G)}, 50.6, 0.95, 0, "mcu", mpn="XL-1608UGC-04", maker="XINGLIGHT", lcsc="C965804", price=0.005, desc="Status light")
    R("R25", "1 M", "VGEN", "VGEN_SENSE", 29.8, 10.4, 180, "mcu", note="Charger input, 11:1: 18 V reads 1.64 V")
    R("R26", "100 k", "VGEN_SENSE", G, 26.0, 10.4, 0, "mcu")
    C("C28", "100 nF", "VGEN_SENSE", G, 27.9, 10.4, 0, "mcu")
    R("R21", "100 k", "VBAT", "VBAT_SENSE", 11.2, 23.6, 0, "mcu")
    R("R22", "100 k", "VBAT_SENSE", G, 13.2, 23.6, 0, "mcu")
    C("C30", "100 nF", "VBAT_SENSE", G, 15.2, 23.6, 0, "mcu")

    # ---------------------------------------------------------------- USB, charger, rails
    usb = {"A1B12": ("GND", G), "B1A12": ("GND", G), "A4B9": ("VBUS", "VBUS"), "B4A9": ("VBUS", "VBUS"), "A5": ("CC1", "CC1"),
           "B5": ("CC2", "CC2"), "A6": ("D+", "USB_DP"), "B6": ("D+", "USB_DP"), "A7": ("D-", "USB_DN"), "B7": ("D-", "USB_DN"),
           "A8": ("SBU1", None), "B8": ("SBU2", None), "S": ("SHIELD", G)}
    add("J1", "USB-C", fp_usb_c(), usb, 33.0, 0.0, 0, "power", mpn="TYPE-C-31-M-12", maker="Korean Hroparts", lcsc="C165948",
        price=0.19, desc="USB-C receptacle, 16 pin: charging, flashing, serial log", label="USB-C", fill="#8f9aa3")
    R("R1", "5.1 k", "CC1", G, 29.9, 9, 0, "power")
    R("R2", "5.1 k", "CC2", G, 36.1, 9, 0, "power")
    add("U11", "USBLC6-2SC6", fp_sot23_6(), {"1": ("I/O1", "USB_DN"), "2": ("GND", G), "3": ("I/O2", "USB_DP"), "4": ("I/O2", "USB_DP"),
                                             "5": ("VBUS", "VBUS"), "6": ("I/O1", "USB_DN")}, 33, 10.3, 0, "power",
        mpn="USBLC6-2SC6", maker="STMicroelectronics", lcsc="C7519", price=0.18, desc="USB ESD protection")
    C("C1", "4.7 uF", "VBUS", G, 29.3, 13.4, 90, "power", size="0603")
    sch = dict(mpn="B5819W", maker="Changjing", lcsc="C8598", price=0.0236)
    add("D9", "B5819W", fp_sod123(), {"1": ("K", "VGEN"), "2": ("A", "VBUS")}, 29.0, 18.5, 270, "power",
        desc="Schottky 40 V 1 A: USB into the charger, and keeps turbine voltage off the USB port", **sch)
    chg = {"1": ("IN", "VGEN"), "2": ("ISET", "CHG_ISET"), "3": ("CE (active low)", G), "4": ("NC", None), "5": ("GND", G),
           "6": ("NC", None), "7": ("STAT", "CHG_STAT"), "8": ("PG", "PGOOD_N"), "9": ("FB", "CHG_FB"), "10": ("OUT", "VBAT"),
           "11": ("EP", G)}
    add("U2", "BQ25173-Q1", fp_vson10(), chg, 26.15, 14, 90, "power", mpn="BQ25173QWDRCRQ1", maker="Texas Instruments",
        lcsc="C20345235", price=2.83, desc="Linear charger, 3 to 18 V in, adjustable end voltage, charges from 0 V, -40 C",
        note="Sold for supercapacitors: constant current, then constant voltage, with no timer and no cold cut-off")
    C("C2", "1 uF", "VGEN", G, 24.55, 10.9, 270, "power")
    R("R4", "470 R", "CHG_ISET", G, 26.0, 11.5, 0, "power", note="Charge current 0.64 A, half the cell's capacity per hour")
    R("R5", "240 k", "VBAT", "CHG_FB", 24.9, 19.8, 0, "power", note="End of charge 2.72 V")
    R("R3", "100 k", "CHG_FB", G, 26.8, 19.8, 0, "power")
    R("R7", "100 k", "3V3", "PGOOD_N", 24.9, 18.7, 0, "power", note="Low while the turbine or USB is supplying: wakes the controller")
    R("R6", "100 k", "3V3", "CHG_STAT", 26.8, 18.7, 0, "power", note="Low when the cell is within 2 % of full")
    C("C3", "10 uF", "VBAT", G, 26, 17, 0, "power", size="0603")
    add("F1", "2 A PTC", fp_fuse1206(), {"1": ("1", "VCELL"), "2": ("2", "VBAT")}, 9.0, 33.6, 0, "power", mpn="BSMD1206-200-6V",
        maker="BHFUSE", lcsc="C883134", price=0.05, desc="Resettable fuse, 2 A hold: a shorted lead cannot dump the cell")
    add("J2", "cell", fp_ph_top(2), {"1": ("+", "VCELL"), "2": ("-", G), "MP": ("tab", None)}, 4.0, 27.0, 270, "power",
        mpn="B2B-PH-SM4-TB(LF)(SN)", maker="JST", lcsc="C160352", price=0.21, desc="Cell connector, JST PH 2 pin, plugs in from above",
        label="cell", fill="#c9c3b4", exact=True)
    add("SW1", "power", fp_slide(), {"1": ("off", G), "2": ("common", "EN_3V3"), "3": ("on", "VBAT"), "MP": ("tab", None)},
        44.5, 1.75, 0, "power", mpn="MSK12C02", maker="SHOU HAN", lcsc="C431540", price=0.05,
        desc="Master switch, inside the pod: off for storage and shipping", fill="#8f9aa3", overhang=1.0, exact=True)
    R("R9", "100 k", "EN_3V3", G, 39.2, 4.6, 90, "power")
    bb = {"1": ("VOUT", "3V3"), "2": ("L2", "BB_L2"), "3": ("PGND", G), "4": ("L1", "BB_L1"), "5": ("VIN", "VBAT"), "6": ("EN", "EN_3V3"),
          "7": ("PS/SYNC (low: power save)", G), "8": ("VINA", "VINA"), "9": ("GND", G), "10": ("FB", "3V3"), "11": ("EP", G)}
    add("U3", "TPS63001", fp_vson10(), bb, 35.5, 15.65, 0, "power", mpn="TPS63001DRCR", maker="Texas Instruments", lcsc="C28060",
        price=1.63, desc="Buck-boost, fixed 3.3 V, from the 1.8 to 2.8 V cell", note="Power save on: about 50 uA when the pod sleeps")
    add("L1", "2.2 uH", fp_ftc2520(), {"1": ("1", "BB_L1"), "2": ("2", "BB_L2")}, 31.8, 15.65, 90, "power",
        mpn="FTC252012S2R2MBCA", maker="cjiang", lcsc="C5832372", price=0.06, desc="Molded inductor 2.5 x 2.0 mm, 3.8 A saturation")
    C("C4", "10 uF", "VBAT", G, 33.1, 12.9, 180, "power", size="0603")
    R("R8", "100 R", "VBAT", "VINA", 38.05, 15.2, 90, "power")
    C("C5", "100 nF", "VINA", G, 38.05, 17.1, 90, "power")
    C("C6", "10 uF", "3V3", G, 32.9, 18.55, 180, "power", size="0603")
    C("C7", "10 uF", "3V3", G, 35.95, 18.55, 0, "power", size="0603")
    bst = {"1": ("FB", "FB5"), "2": ("EN", "EN_5V"), "3": ("VIN", "VBAT"), "4": ("GND", G), "5": ("SW", "SW5"), "6": ("VOUT", "5V")}
    add("U4", "TPS61023", fp_sot563(), bst, 14.1, 28.6, 0, "power", mpn="TPS61023DRLR", maker="Texas Instruments", lcsc="C919459",
        price=0.28, desc="Boost to 5 V for the laser and the airspeed sensor, switched by the controller")
    add("L2", "1 uH", fp_ftc2520(), {"1": ("1", "VBAT"), "2": ("2", "SW5")}, 17.1, 28.6, 180, "power",
        mpn="FTC252012S1R0MBCA", maker="cjiang", lcsc="C5832370", price=0.06, desc="Molded inductor 2.5 x 2.0 mm, 5.6 A saturation")
    C("C8", "10 uF", "VBAT", G, 12.8, 26.6, 180, "power", size="0603")
    C("C9", "22 uF", "5V", G, 14.7, 31.1, 180, "power", size="0805")
    C("C10", "22 uF", "5V", G, 18.1, 31.1, 0, "power", size="0805")
    R("R10", "732 k", "5V", "FB5", 11.7, 29, 90, "power")
    R("R11", "100 k", "FB5", G, 10.6, 29, 90, "power")
    R("R27", "100 k", "EN_5V", G, 15.6, 25.5, 0, "power", note="5 V stays off until the controller asks for it")

    # ---------------------------------------------------------------- turbine generator input
    add("J5", "turbine", fp_ph_top(3), {"1": ("phase A", "PH_A"), "2": ("phase B", "PH_B"), "3": ("phase C", "PH_C"), "MP": ("tab", None)},
        34.0, 33.5, 0, "gen", mpn="B3B-PH-SM4-TB(LF)(SN)", maker="JST", lcsc="C160353", price=0.25,
        desc="Three phase leads of the turbine's brushless motor, any order", label="turbine", fill="#c9c3b4", exact=True)
    for k, (ph, y) in enumerate((("PH_B", 28.2), ("PH_A", 25.8), ("PH_C", 23.4))):
        add(f"D{3 + 2 * k}", "B5819W", fp_sod123(), {"1": ("K", ph), "2": ("A", G)}, 30.5, y, 180, "gen",
            desc="Three-phase bridge, low side", **sch)
        add(f"D{4 + 2 * k}", "B5819W", fp_sod123(), {"1": ("K", "VGEN"), "2": ("A", ph)}, 35.5, y, 180, "gen",
            desc="Three-phase bridge, high side", **sch)
    add("D10", "SMF15A", fp_sod123f(), {"1": ("K", "VGEN"), "2": ("A", G)}, 33.0, 21.0, 180, "gen", mpn="SMF15A", maker="MDD",
        lcsc="C123802", price=0.0325, desc="Clamp, 15 V stand-off: a backstop if the turbine overspeeds unloaded")
    C("C26", "22 uF", "VGEN", G, 39.4, 27.4, 90, "gen", size="0805")
    C("C27", "22 uF", "VGEN", G, 39.4, 23.8, 90, "gen", size="0805")

    # ---------------------------------------------------------------- laser
    fet_p = dict(mpn="AO3401A", maker="Alpha and Omega", lcsc="C15127", price=0.0793, desc="P-channel MOSFET, laser supply switch")
    fet_n = dict(mpn="BSS138", maker="onsemi", lcsc="C52895", price=0.0715, desc="N-channel MOSFET")
    add("Q1", "AO3401A", fp_sot23(), {"1": ("G", "LSR_GATE"), "2": ("S", "5V"), "3": ("D", "V_LSR")}, 21.9, 27.6, 90, "laser", **fet_p)
    add("Q2", "BSS138", fp_sot23(), {"1": ("G", "LSR_EN"), "2": ("S", G), "3": ("D", "LSR_GD")}, 21.9, 31.2, 90, "laser", **fet_n)
    R("R12", "100 k", "5V", "LSR_GATE", 20.5, 34.7, 0, "laser")
    R("R13", "10 k", "LSR_GATE", "LSR_GD", 20.5, 33.6, 0, "laser")
    R("R14", "100 k", "LSR_EN", G, 22.6, 33.6, 0, "laser")
    C("C11", "100 nF", "5V", "LSR_GATE", 22.6, 34.7, 0, "laser", note="Slows the switch-on edge")
    C("C12", "10 uF", "V_LSR", G, 21.5, 36, 0, "laser", size="0603")
    lsr = {"1": ("GND", G), "2": ("VCC", "V_LSR"), "3": ("I/O (reserved)", None), "4": ("TXD (module out)", "LSR_TXD_RAW"),
           "5": ("RXD (module in)", "LSR_RXD"), "6": ("SW-SHOT", "LSR_SW")}
    add("J3", "laser", fp_wirepads(6), lsr, 1.75, 13.0, 90, "laser", fit="hand", desc="Solder pads for the LR1200E2's six-core lead",
        label="laser")
    R("R15", "1 k", "LSR_TXD_RAW", "LSR_TXD", 5.7, 20.6, 0, "laser", note="Limits current if the module drives 5 V logic")
    R("R16", "10 k", "3V3", "LSR_SW", 2, 20.1, 0, "laser")

    # ---------------------------------------------------------------- sensors
    add("FB1", "600 R bead", named(C0603, "FB 0603"), {"1": ("1", "3V3"), "2": ("2", "3V3_A")}, 25.85, 25.5, 90, "sensors",
        mpn="BLM18KG601SN1D", maker="Murata", lcsc="C85833", price=0.0157, desc="Ferrite bead 600 R, 1.3 A, 0.15 R")
    C("C16", "10 uF", "3V3_A", G, 25.85, 22.5, 90, "sensors", size="0603")
    baro = {"1": ("SCX", "I2C_SCL"), "2": ("SDX", "I2C_SDA"), "3": ("SDO (address 0x47)", "3V3_A"), "4": ("VDDIO", "3V3_A"),
            "5": ("INT", "BARO_INT"), "6": ("VSS", G), "7": ("CSB", "3V3_A"), "8": ("VDD", "3V3_A"), "9": ("pad, no connection", None)}
    add("U5", "BMP585", fp_bmp585(), baro, BARO_XY[0], BARO_XY[1], 0, "sensors", mpn="BMP585", maker="Bosch Sensortec", lcsc="C18184976",
        price=3.59, desc="Barometer, static pressure", cad="Sensor")
    C("C17", "100 nF", "3V3_A", G, 44, 16.6, 0, "sensors")
    C("C18", "100 nF", "3V3_A", G, 46, 16.6, 0, "sensors")
    R("R17", "2.2 k", "3V3", "I2C_SDA", 48, 16.6, 0, "sensors")
    R("R18", "2.2 k", "3V3", "I2C_SCL", 50, 16.6, 0, "sensors")
    asp = {"1": ("GND", G), "2": ("SUPPLY", "5V"), "3": ("SDA", "ASPD_SDA"), "4": ("SCL", "ASPD_SCL"), "5": ("INT/SS", None),
           "6": ("NC", None), "7": ("NC", None), "8": ("NC", None)}
    add("U6", "MS4525DO", fp_ms4525(), asp, 48.5, 25.5, 0, "sensors", mpn="4525DO-DS5AI001DP", maker="TE Connectivity", lcsc="C6688944",
        price=32.20, fit="hand", desc="Differential pressure, 1 psi, I2C 0x28, 5 V: airspeed", label="airspeed", cad="Sensor",
        overhang=1.2, fill="#30363b", note="Same part as on the Matek ASPD-4525 now on the bench")
    C("C19", "100 nF", "5V", G, 52.6, 35.8, 0, "sensors")
    add("Q3", "BSS138", fp_sot23(), {"1": ("G", "3V3"), "2": ("S", "I2C_SDA"), "3": ("D", "ASPD_SDA")}, 45.3, 34.8, 90, "sensors", **fet_n)
    add("Q4", "BSS138", fp_sot23(), {"1": ("G", "3V3"), "2": ("S", "I2C_SCL"), "3": ("D", "ASPD_SCL")}, 49.4, 34.8, 90, "sensors", **fet_n)
    R("R19", "4.7 k", "5V", "ASPD_SDA", 52.6, 33.6, 0, "sensors")
    R("R20", "4.7 k", "5V", "ASPD_SCL", 52.6, 34.7, 0, "sensors")
    imu = {"1": ("SDO", "IMU_MISO"), "2": ("RESV", G), "3": ("RESV", G), "4": ("INT1", "IMU_INT1"), "5": ("VDDIO", "3V3_A"),
           "6": ("GND", G), "7": ("RESV", G), "8": ("VDD", "3V3_A"), "9": ("INT2/FSYNC", G), "10": ("RESV", G), "11": ("RESV", G),
           "12": ("CS", "IMU_CS"), "13": ("SCLK", "IMU_SCK"), "14": ("SDI", "IMU_MOSI")}
    add("U7", "ICM-42688-P", fp_lga14(), imu, 21.8, 23, 0, "sensors", mpn="ICM-42688-P", maker="TDK InvenSense", lcsc="C1850418",
        price=24.80, desc="Backup IMU: 3-axis gyro and accelerometer, SPI")
    C("C20", "100 nF", "3V3_A", G, 19.2, 22.4, 90, "sensors")
    C("C21", "2.2 uF", "3V3_A", G, 24.45, 22.4, 90, "sensors")
    C("C22", "10 nF", "3V3_A", G, 19.2, 24.5, 90, "sensors")
    mag = {"1": ("SCL", "I2C_SCL"), "2": ("NC", G), "3": ("CS (high: I2C)", "3V3_A"), "4": ("SDA", "I2C_SDA"), "5": ("C1", "MAG_C1"),
           "6": ("GND", G), "7": ("INT/DRDY", "MAG_INT"), "8": ("GND", G), "9": ("VDD", "3V3_A"), "10": ("VDD_IO", "3V3_A"),
           "11": ("NC", None), "12": ("NC", None)}
    add("U8", "IIS2MDC", fp_lga12(), mag, 57.4, 15.5, 0, "sensors", mpn="IIS2MDCTR", maker="STMicroelectronics", lcsc="C2655002",
        price=3.82, desc="Magnetometer, +-50 gauss, I2C 0x1E: heading for the backup attitude solution",
        note="At the nose end, as far as the board allows from the gear bolt, the cell and the turbine")
    C("C23", "1 uF", "3V3_A", G, 56.3, 17.6, 0, "sensors")
    C("C25", "100 nF", "3V3_A", G, 58.4, 17.6, 0, "sensors")
    C("C24", "220 nF", "MAG_C1", G, 57.4, 13.5, 0, "sensors")

    # ---------------------------------------------------------------- test pads (bottom)
    for i, (net, x, y) in enumerate((("TP_TX0", 40.0, 4.0), ("TP_RX0", 43.0, 4.0), ("3V3", 46.0, 4.0), ("GND", 49.0, 4.0),
                                     ("5V", 52.0, 4.0), ("VBAT", 12.0, 35.0), ("VGEN", 41.5, 26.0), ("BOOT", 56.6, 12.5))):
        add(f"TP{i + 1}", "TP " + net.replace("TP_", ""), fp_testpad(), {"1": ("1", net)}, x, y, 0, "mcu", side="bottom", fit="dnp")
    return b


# Things that are not on the board but belong to the pod.
OFFBOARD = [
    ("Laser rangefinder", "ERDI LR1200E2", 1, "Already on the bench. Its six-core lead solders to J3"),
    ("Cell", "Lithium-titanate 18650, 2.4 V 1300 mAh, with leads", 1,
     "JST PH 2 pin plug. Sellers list charging down to -40 C at up to half the capacity per hour. A 3.7 V Li-ion cell "
     "does not work here: this charger stops at 2.72 V"),
    ("Turbine generator", "1104 brushless motor, about 7500 KV, 1.5 mm shaft", 1,
     "Used as a three-phase generator. Its three leads go to J5 in any order"),
    ("Pitot-static tube", "4 mm tube with total and static outlets", 1, "The common PX4 / ArduPilot airspeed tube"),
    ("Tubing", "Silicone, 3/32 in (2.4 mm) bore", 0.3, "Metres. Plus one barbed tee"),
    ("Board screws", "M2 x 6 brass or nylon, pan head", 6,
     "Not steel: four hold the board and two the static cap, all near the magnetometer"),
]


def main():
    b = build()
    problems = b.check()  # outline and overlap tests here use simplified footprints; KiCad's check is the authority
    print(f"{len(b.parts)} parts, {len(b.nets())} nets")
    for p in problems:
        print("  !", p)
    if not problems:
        print("  no problems found")
    out = lambda n: os.path.join(HERE, n)
    b.write_netlist(out("netlist.csv"))
    b.write_placement(out("placement.csv"))
    b.write_bom(out("bom.csv"))
    with open(out("board-top.svg"), "w", encoding="utf-8") as f:
        f.write(board_svg(b, "top", title="SENSOR POD REV B  ·  COMPONENT SIDE"))
    with open(out("board-bottom.svg"), "w", encoding="utf-8") as f:
        f.write(board_svg(b, "bottom", title="SENSOR POD REV B  ·  UNDERSIDE"))
    sheets = [("power", "1  Power: USB-C, charger, cell, 3.3 V and 5 V rails", ["J1", "U11", "U2", "J2", "U3", "U4", "SW1"]),
              ("gen", "2  Turbine generator: three-phase rectifier and clamp", ["J5", "D10"]),
              ("mcu", "3  Controller", ["U1"]),
              ("sensors", "4  Sensors: barometer, airspeed, IMU, magnetometer", ["U5", "U6", "U7", "U8"]),
              ("laser", "5  Laser rangefinder", ["J3"])]
    for key, title, order in sheets:
        with open(out(f"schematic-{key}.svg"), "w", encoding="utf-8") as f:
            f.write(schematic_svg(b, key, title, order=order, columns=2 if key != "mcu" else 2))
    rows = b.bom_rows()
    total = sum(r["ext"] for r in rows if r["fit"] != "dnp")
    print(f"{len(rows)} BOM lines, priced parts total ${total:.2f}")
    return b


if __name__ == "__main__":
    main()
