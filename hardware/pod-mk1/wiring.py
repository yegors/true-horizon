"""The pod's wiring without a breadboard: one list that the pictures and the renders both draw from.

Every connection is a socket pushed onto a pin. Nothing is soldered.
"""

# Parts that carry the wiring
PARTS = {
    "qtA": "STEMMA QT to female-socket cable, 150 mm (Adafruit 4397)",
    "qtB": "STEMMA QT to female-socket cable, 150 mm (Adafruit 4397)",
    "split": "1-to-2 female Dupont splitter",
    "j": "Female-to-female jumper wire, 20 cm",
}

# STEMMA QT cable colours are fixed by Adafruit: red 3.3 V, black ground, blue SDA, yellow SCL.
RED, BLACK, BLUE, YELLOW = "#d23b33", "#202224", "#2f6fd0", "#e8b21c"
ORANGE, GREEN, PURPLE, WHITE = "#ef7b1a", "#2a9a57", "#8a52c4", "#e9e9e4"

# step, cable, colour, from (part, pin), to (part, pin), what it carries
# ESP32 pins are named by row and number counted from the USB end: ("3V3", 1) is the 3V3 pin itself.
WIRES = [
    (1, "qtA", RED,    ("bmp", "QT right"), ("esp", ("3V3", 1)), "3.3 V to the BMP585"),
    (1, "qtA", BLACK,  ("bmp", "QT right"), ("esp", ("3V3", 2)), "Ground"),
    (1, "qtA", BLUE,   ("bmp", "QT right"), ("esp", ("3V3", 11)), "SDA, GPIO 21"),
    (1, "qtA", YELLOW, ("bmp", "QT right"), ("esp", ("3V3", 14)), "SCL, GPIO 22"),
    (2, "qtB", BLACK,  ("bmp", "QT left"), ("matek", 1), "Ground to the Matek"),
    (2, "qtB", BLUE,   ("bmp", "QT left"), ("matek", 4), "SDA to the Matek"),
    (2, "qtB", YELLOW, ("bmp", "QT left"), ("matek", 3), "SCL to the Matek"),
    (3, "split", ORANGE, ("esp", ("VIN", 1)), ("matek", 2), "5 V from USB to the Matek"),
    (3, "split", ORANGE, ("esp", ("VIN", 1)), ("laser", "L2 VCC"), "5 V from USB to the laser"),
    (4, "j", WHITE,    ("esp", ("VIN", 2)), ("laser", "L1 GND"), "Laser ground"),
    (4, "j", GREEN,    ("esp", ("3V3", 6)), ("laser", "L4 TXD"), "Laser talks, ESP32 listens (RX2, GPIO 16)"),
    (4, "j", PURPLE,   ("esp", ("3V3", 7)), ("laser", "L5 RXD"), "ESP32 talks, laser listens (TX2, GPIO 17)"),
    (4, "qtB", RED,    ("bmp", "QT left"), ("laser", "L6 SW-SHOT"), "3.3 V that switches the laser on"),
]

STEPS = {
    1: "Cable A: BMP585 to the ESP32",
    2: "Cable B: BMP585 to the Matek",
    3: "Splitter: 5 V to the Matek and the laser",
    4: "Laser leads",
}
