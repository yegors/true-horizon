"""Measured part positions and design choices for the v2 cabin case.

Shared by the CadQuery model (case_v2.py) and the SolidCraft generator
(generate.py). Coordinates are the CrowPanel's board coordinates: see case_v2.py.
"""

# --------------------------------------------------------------------------
# Measured parts (sources in README.md)
# --------------------------------------------------------------------------
PCB_W, PCB_H, PCB_T, PCB_R = 132.0, 80.12, 1.6, 3.0
PANEL_HOLES = [(3.0, 3.0), (129.0, 3.0), (3.0, 77.3), (129.0, 77.3)]  # 3.2 mm, M3
LCD = (5.91, 2.00, 126.61, 78.30)        # cover glass outline, z -7.3 .. -1.6
Z_GLASS, Z_PCB_FRONT = -7.3, -1.6
USB_Y = (31.49, 48.50)                    # receptacle centres (J16, J1)
USB_Z = 1.605                             # receptacle centre height
SWITCH_Y, SWITCH_Z = (57.6, 65.4), (0.6, 5.8)   # the board's own slide switch SW1
SW1_PADS = {"gate": (124.3, 61.5), "gnd": (124.3, 64.0)}  # SW1 pads 5 and 6, inner row
J3 = (88.0, 96.0, 2.7, 11.2, 5.6)          # BAT socket body x0 x1 y0 y1 height; opens toward +y
SD_X, SD_Z = 15.36, 1.43                  # microSD card centre at the y = 0 edge
SD_FRONT = 0.07                           # front of the TF socket (Elecrow STEP)
SD_OUT = 2.5                              # a seated card stands this far out of the socket: measure yours

# --------------------------------------------------------------------------
# Design choices
# --------------------------------------------------------------------------
GAP_XL, GAP_XR, GAP_Y = 0.5, 0.3, 0.4     # board to wall
WALL = 2.6
R_OUT = 6.0
Z_COVER = 35.0                            # cover inner face (v2 without battery: 30)
COVER_T = 2.5
LCD_GAP = 0.3

IN_X0, IN_X1 = -GAP_XL, PCB_W + GAP_XR
IN_Y0, IN_Y1 = -GAP_Y, PCB_H + GAP_Y
OUT_X0, OUT_X1 = IN_X0 - WALL, IN_X1 + WALL
OUT_Y0, OUT_Y1 = IN_Y0 - WALL, IN_Y1 + WALL
Z_BACK = Z_COVER + COVER_T

# USB-C: hole hugs the plug's metal shell (8.25 x 2.4 nominal); the overmould
# sits in an outside pocket that leaves a thin web so the plug seats fully.
USB_HOLE = (9.0, 3.4)
USB_POCKET = (12.8, 6.8)
USB_WEB = 0.7

# GPS: SparkFun NEO-F10N, 50.8 x 38.1, hangs from the cover component side up
# (toward the cover), its SMA edge flush with the outside of the top wall.
GPS_L, GPS_W = 50.8, 38.1
GPS_X1 = 45.1                              # case x of the board's native y = 0 edge
GPS_Y1 = OUT_Y1                            # SMA edge at the outer face
GPS_Y0 = GPS_Y1 - GPS_L
GPS_STANDOFF = 5.4                         # cover to component face
GPS_Z_TOP = Z_COVER - GPS_STANDOFF         # component face
GPS_Z_BOT = GPS_Z_TOP - 1.6
GPS_SMA_NY = 19.05                         # native y of the SMA axis
GPS_SMA_X = GPS_X1 - GPS_SMA_NY
SMA_Z = GPS_Z_BOT + 2.10                   # SMA axis height

def gps_case(nx, ny):
    """Native SparkFun coordinates to case coordinates."""
    return (GPS_X1 - ny, GPS_Y0 + nx)

GPS_HOLES = [gps_case(2.54, 2.54), gps_case(2.54, 35.56)]
GPS_EDGE_HOLES = [gps_case(48.26, 2.54), gps_case(48.26, 35.56)]

# ADS-B: ADSBee 1090U. Mounting holes 40.5 x 23.0 (vendor enclosure CAD);
# outline 48.3 x 30.8 is estimated from vendor photos. Rotated 90 degrees.
ADSB_X0, ADSB_Y0 = 90.0, 20.0
ADSB_W, ADSB_L = 30.8, 48.3
ADSB_STANDOFF = 5.0
ADSB_HOLES = [(ADSB_X0 + 3.9 + dx, ADSB_Y0 + 3.9 + dy) for dx in (0, 23.0) for dy in (0, 40.5)]
ADSB_SMA_X = PCB_W - GPS_SMA_X             # mirror of the GPS SMA about x = 66

# Adafruit BNO085 (25.4 x 22.86, four holes) and BMP580 (25.4 x 17.78, two).
BNO_X0, BNO_Y0 = 8.0, 4.0
BNO_HOLES = [(BNO_X0 + x, BNO_Y0 + y) for x in (2.54, 22.86) for y in (2.54, 20.32)]
BMP_X0, BMP_Y0 = 53.3, 31.0
BMP_HOLES = [(BMP_X0 + 2.54, BMP_Y0 + 15.24), (BMP_X0 + 22.86, BMP_Y0 + 15.24)]
BMP_PORT = (BMP_X0 + 12.7, BMP_Y0 + 8.89)
SENSOR_STANDOFF = 4.0

# --------------------------------------------------------------------------
# Battery layer: a printed tray on the corner standoffs, between the panel
# and the modules. Stack per corner: 6 mm standoff, tray, 25 mm standoff,
# 2 mm boss on the cover.
# --------------------------------------------------------------------------
STANDOFF_A, STANDOFF_B = 6.0, 25.0         # M3 male-female hex, 5.5 mm across flats
TRAY_Z0 = STANDOFF_A                       # tray underside; the panel's parts below are <= 5.6
TRAY_T = 2.0
TRAY_Z1 = TRAY_Z0 + TRAY_T
COVER_BOSS = Z_COVER - (TRAY_Z1 + STANDOFF_B)   # 2.0 mm
# Cell: 1S LiPo pouch, 10,000 mAh, "1260100" class: 100 x 60 x 12 mm nominal.
BAT_L, BAT_W, BAT_T = 100.0, 60.0, 12.0    # modelled cell
BAY_L, BAY_W, BAY_H = 102.0, 60.6, 12.5    # largest cell the bay takes
BAY_X0 = 4.0
BAY_Y0 = 9.75                              # J7 leads below, Grove plugs above: 60.6 mm is all there is
BAY_X1, BAY_Y1 = BAY_X0 + BAY_L, BAY_Y0 + BAY_W
RIB_T, RIB_H = 1.6, 5.0                    # stops round the cell, above the tray
J3_CUT = (85.0, 109.0, BAY_Y0 - 0.2, 24.0) # opening over the BAT plug and the lead
HOLD_PADS = [(66.0, 22.0), (66.0, 62.0)]   # cover posts with 3 mm foam onto the cell
HOLD_Z = TRAY_Z1 + BAT_T + 2.5               # post bottom: 3 mm foam squeezes 0.5 mm on a 12 mm cell

# External power switch: sub-miniature toggle, 4.8 mm hole, panel 1.5 mm max.
# It stands in for SW1: two wires, SW1 pad 5 (Q5 gate) and pad 6 (ground).
TOG_Y, TOG_Z = 63.0, 15.5                  # on the USB-side wall, above SW1
TOG_HOLE = 5.0                             # 4.8 mm drawn 0.2 mm large: printed holes shrink
TOG_WEB = 1.2                              # wall left under the switch
TOG_BOSS_R, TOG_BOSS_OUT = 8.5, 5.0        # guard boss round the lever, standing out 5 mm
TOG_POCKET_D = 11.0                        # room for the outer nut and a nut driver

# microSD: a groove in the inside of the bottom wall lets the seated card pass
# as the panel drops in; a pad outside keeps the wall 1.6 mm thick behind it.
SD_GROOVE_W = 12.6                        # card 11.0 wide
SD_GROOVE_Y = SD_FRONT - SD_OUT - 0.35    # groove floor
SD_PAD_T = 1.3

# RAM AMPS pattern, 30.2 x 38.1 mm, for M4 or #8 screws with captive nuts.
AMPS_C = (66.0, 40.0)
AMPS = [(AMPS_C[0] + sx * 15.1, AMPS_C[1] + sy * 19.05) for sx in (-1, 1) for sy in (-1, 1)]

# Antenna tongues in the top wall (part of the cover).
TONGUE_CLR = 0.15
L_NOTCH = (6.7, 45.4)                       # x range, GPS
L_NOTCH_Z = GPS_Z_BOT - 0.2
R_NOTCH = (ADSB_SMA_X - 7.0, ADSB_SMA_X + 7.0)
R_NOTCH_Z = SMA_Z - 6.0
BULKHEAD_D = 6.5                            # 1/4-36 SMA bulkhead

VENT_N, VENT_PITCH, VENT_Z = 7, 4.5, (9.0, 27.0)
