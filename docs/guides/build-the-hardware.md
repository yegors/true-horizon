# Build the hardware

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

The system has two units: the **cabin unit**, a 5-inch touch panel with its own attitude, pressure, light and GPS sensors, and the **sensor pod**, a breadboard ESP32 with static pressure, pitot airspeed and a laser for height above ground, linked to the panel over Wi-Fi. The panel runs without the pod, and without any sensors at all in its simulator. [The simulator](../systems/simulator.md)

**MK0** is the breadboard pod below. **MK1** puts the same modules in a printed test box. [MK1-B](../../hardware/pod-mk1b/README.md) is the removable window prototype. The [MK2 Camera flight pod](../../hardware/pod-mk2/README.md) adds a camera to MK1-B’s separate sensor boards and keeps the same LiPo. The [MK3 Final flight pod](../../hardware/pod-mk3/README.md) is a wireframe pending MK2 tests. Both flight pods are unbuilt.

The cabin unit goes by version. **v0** was the bare panel, **v1** is the printed open tray this guide uses, and **v2** is a closed case with every cabin sensor inside, designed and not yet printed. [Hardware designs](../../hardware/README.md)

## Parts

Items marked *not confirmed* are what the wiring and firmware imply; check them before you buy. What the project itself has and has ordered, beyond these, is in [Parts](../../hardware/parts.md).

### Cabin unit

| Qty | Part | Notes |
| --- | --- | --- |
| 1 | Elecrow CrowPanel Advanced 5-inch ESP32-P4, DHE04005D (800 × 480) | The camera-free version fits the tray. [Model and pinout](https://www.elecrow.com/wiki/CrowPanel_Advanced_5inch_ESP32-P4_HMI_AI_Display_800x480_IPS_Touch_Screen_with_WiFi_6.html) |
| 1 | Adafruit 9-DOF Orientation IMU Fusion Breakout, BNO085 | Attitude. Runs in UART mode. [Pinouts](https://learn.adafruit.com/adafruit-9-dof-orientation-imu-fusion-breakout-bno085/pinouts) |
| 1 | Adafruit BMP580 breakout | Cabin pressure, I²C address 0x47 or 0x46. [Guide](https://learn.adafruit.com/adafruit-bmp580-bmp581-and-bmp585-temperature-and-pressure-sensor/overview) |
| 1 | Adafruit VEML7700 breakout | Cabin light, I²C address 0x10, for automatic brightness. [Product](https://www.adafruit.com/product/4162) |
| 1 | SparkFun GNSS L1/L5 breakout, NEO-F10N, SMA | GPS. |
| 1 | u-blox ANN-MB5 active L1/L5 antenna | SMA. |
| 2 | Four-pin keyed cables | One for UART1, one for I2C1. The panel's own breakout cables fit. |
| 1 | STEMMA QT cable | BMP580 to VEML7700. |
| 4 | Female jumper leads | GPS breakout to the panel's J7 header. |
| 1 | Short jumper | BNO085 3Vo to P1. |
| 1 | Speaker, 4 Ω, 3 W, two-pin plug | Spoken alerts. The plug must fit the panel's white speaker socket: connector type *not confirmed*. |
| 1 | microSD card, 32 GB or larger, FAT32 | Terrain, obstacles, airspace, approaches and the blackbox. |
| 1 | USB-C power bank and USB-C cable | Powers the panel. The tray leaves it outside. |
| 1 | 1S LiPo, 4000 to 5000 mAh, protected, JST PH 2.0 lead | Optional, and not yet working: meant to keep the panel running when USB power is lost. See [Battery](#battery). |
| 1 | Printed v1 [tray](../../hardware/cabin-case-v1/README.md) | With 10 × M2 × 5 mm screws (brass or nylon near the BNO085) and 4 × M2.5 × 8 mm socket-head screws, heads at most 4.5 mm across. |

### Sensor pod MK0 (breadboard)

| Qty | Part | Notes |
| --- | --- | --- |
| 1 | ELEGOO ESP32 development board (ESP32-WROOM-32) | 15 pins a side, 3V3 and VIN at the USB end (*not confirmed* for every ELEGOO variant: check the silkscreen). [Datasheet](https://documentation.espressif.com/esp32-wroom-32_datasheet_en.html) |
| 1 | Adafruit BMP585 breakout | Static pressure. [Pinouts](https://learn.adafruit.com/adafruit-bmp580-bmp581-and-bmp585-temperature-and-pressure-sensor/pinouts) |
| 1 | Matek ASPD-4525 airspeed sensor | Differential pressure, I²C address 0x28. [Specifications](https://www.mateksys.com/?portfolio=aspd-4525) |
| 1 | Pitot-static probe with a straight (total) and an angled (static) outlet, and silicone tubing | Supplied with the Matek sensor (*not confirmed*). |
| 1 | Barbed tee for the static line | Only to share the static source with the BMP585. |
| 1 | ERDI LR1200E2 laser rangefinder with its six-lead keyed harness | Height above ground. [Model page and manual](https://erdicn.com/products/lr1200e2-laser-distance-sensor-with-2-10hz-adaptive-frequency) |
| 1 | Solderless breadboard, 64 rows, columns A–J | A–E and F–J are separate strips in each row. |
| 8 | Jumper wires | Numbered 1–8 below. |
| 1 | SparkFun BOB-12009 logic level converter | Only if the Matek's data lines idle at 5 V. |
| 2 | Cable ties | Hold the laser to the board. |
| 1 | USB cable and power source for the ESP32 | Powers the whole pod. |

### Tools

A multimeter, a soldering iron for the breakout headers, a computer with the Arduino command line (see [Getting started](getting-started.md#set-up-arduino-cli)), and a 3D printer for the tray.

## Cabin unit

Unplug USB and disconnect any battery before you move a sensor cable. Power and program the panel at its **USB-C UART0** socket.

[Cabin wiring guide](../wiring/CrowPanel5-cabin-sensor-wiring.png) · [Scalable diagram](../wiring/CrowPanel5-cabin-sensor-wiring.svg)

### Sensors

| Panel connector | Connections |
| --- | --- |
| UART1, with the selector beside it slid to UART1 | RX1 → BNO085 SDA, TX1 → BNO085 SCL, 3V3 → VIN, GND → GND. Jumper the BNO085's own 3Vo to P1 and leave P0 open: this selects UART mode. |
| I2C1 | 3V3 → BMP580 VIN, GND → GND, SDA → SDA, SCL → SCL. A STEMMA QT cable from the BMP580 daisy-chains the VEML7700. |

The firmware runs UART1 at 3 Mbit/s on IO48 (RX) and IO47 (TX), and I2C1 on IO45 and IO46. The cabin chain needs no separate hub.

Mount the BNO085 with +X forward and +Z up to start. Set the real mounting in **Settings → Calibrate**: **Set wings level** and **Identify nose**, then calibrate the compass on the same tab. [Calibrate](../systems/sensors.md#on-the-panel)

### GPS

The NEO-F10N breakout has no mount in the tray yet. The tray's GPS slide is sized for a smaller module and the breakout (50.8 × 38.1 mm plus its SMA socket) does not fit it, so mount the breakout outside the tray.

[NEO-F10N wiring photo](../wiring/CrowPanel5-NEO-F10N-wiring.png)

1. On the back of the breakout, cut the **USB-TX** and **USB-RX** jumpers. Otherwise its own USB-serial chip fights the panel on both lines. After the cut, its USB-C supplies power only.
2. Wire four leads to the top row of J7, the row nearer the middle of the screen:

   | Breakout | J7 pin | Panel |
   | --- | --- | --- |
   | 5V | 1 | 5 V |
   | TX | 3 | IO29 (panel receive) |
   | RX | 5 | IO31 (panel transmit) |
   | GND | 8 | Ground |

3. Fit the antenna where it sees open sky. Indoors the receiver may not fix, and its jamming monitor may report interference on and off.

No receiver setup is needed. The module ships at 38400 baud. At start-up the panel tries 115200, 38400 and 9600 until a UBX frame or NMEA sentence checks out, then moves the receiver to 115200 and turns on NAV-PVT at 5 Hz, in RAM and in battery-backed memory, so the breakout's backup cell keeps the setting. It also sets the airborne (<2 g) dynamic model, which expects climbs and turns and gives no 2D fixes; turns on the jamming monitor for an active antenna; and asks for the sky (NAV-SAT), the signals (NAV-SIG) and the security verdict (SEC-SIG) once a second. SBAS (WAAS) stays on, with ranging and corrections. The **WAAS integrity** switch, on by default, is on the GPS page. [Navigation](../systems/navigation/README.md)

To check the link, send `n` over the panel's USB serial. A working link shows `baud=115200`, `acks=9` (10 with **Driving mode** on), `naks=0` and a `receiver_sw=` line naming the firmware (for example `EXT SPGL1L5 6.00`), then accuracy, SBAS and OSNMA (Galileo authentication), the satellites heard and used on L1 and L5, the jamming and spoofing states (1 is none), what the receiver has been told (`waas_applied`, in the air only; `driving_model`; `aided_ms_ago`, -1 when it was not given the last known position), and a `PANEL POS` line with the position source.

On the panel, **Settings → Systems → GPS** names the receiver and draws a sky plot: each satellite at its bearing and elevation, filled when used, ringed when used on L1 and L5, hollow when heard but not used. Beside it are the satellites in use, accuracy and DOP, integrity, and the position the panel is using with its source. Before a fix it reads **Searching**.

The backup cell is rechargeable and takes hours to charge. As an example, on one receiver the first fix from the box took 126 s outdoors; with the cell charged it fixed 0.45 s after power-on.

### Speaker

The bottom edge of the board has three white two-pin sockets: **SPK-R** next to the TF card slot, **BAT** in the middle and **SPK-L** next to UART3-IN. A speaker plug fits BAT as well, so read the label first. [Battery](#battery) Each speaker socket has its own NS4168 amplifier on 5 V, made for a 4 Ω, 3 W speaker. Both play the same sound, so one speaker in either socket is enough. Never connect a speaker lead to ground or a header pin: the amplifier drives both leads.

The amplifiers take I²S from the ESP32-P4 on BCLK IO22, WS IO21 and data IO23, with no MCLK. The board controller at I²C 0x2F switches them (register 0x1A: 0 on, 1 off). The firmware turns them on to speak and off 2 s after. [Spoken alerts](../systems/alerting.md#spoken-alerts)

### Battery

The **BAT** socket takes one lithium cell, 3.7 V nominal and 4.2 V full, on a JST PH 2.0 mm two-pin plug. Pin 1, marked **+** on the silkscreen, is the positive. PH leads are sold wired both ways, so check the lead with a meter first: nothing on the board protects against a reversed cell. Use a cell with its own protection board.

The board charges the cell from USB through a TP4059 at about 0.5 A, so 4000 mAh takes about 8 hours from empty. With USB present the panel runs from USB; without it the board switches to the cell by itself, with no boost converter: the board's 5 V rail becomes the cell's voltage. The charge light is red while charging, green when charged and blinking red when the cell is low.

**Not yet working:** on the bench (2026-12-09) a charged, protected 4000 mAh LiPo did not keep the panel running. It switched off the moment USB was unplugged, even with the screen dimmed, tried to start once and switched off again. The cause is not found yet. Until it is, power the panel from a USB-C power bank.

**Settings → Systems → Battery** shows the state (charging, charged, on battery, no battery), the cell voltage, the charge, where the power comes from and the charge light. The panel reads it only while Settings → Systems is open: read every 2 s all the time, the board controller, which also runs the backlight, went with the screen flashing dark and slipping sideways every few seconds. Every change of state seen is logged in the blackbox, and USB `v` prints the last reading. With no cell the board controller still reports charged and green. The panel tells the two apart by voltage: with nothing in the socket the battery line floats to about 4.4 V, above anything the charger leaves in a cell. The controller measures against its own 3.3 V supply, so voltages read about 0.1 V high: a charged cell shows 4.30 V. An empty socket reads from about 4.36 to 4.43 V, so the panel calls it empty from 4.37 V and a cell again only below 4.34 V, and changes the state only when two readings 2 s apart agree. [BoardPower.h](../../firmware/panel/BoardPower.h)

### SD card

Use a microSD card of 32 GB or larger, formatted FAT32, in the TF slot. The slot is SDMMC slot 0 in 1-bit mode: CLK IO43, CMD IO44, D0 IO39. [Preparing the card](the-sd-card.md)

### Enclosure

Print the v1 case, the [open tray](../../hardware/cabin-case-v1/README.md), and follow its assembly steps. The closed [v2 case](../../hardware/cabin-case-v2/README.md) is designed and not yet printed. It holds the panel on four corner seats and the BNO085, BMP580 and VEML7700 on a deck behind it, with both USB-C sockets reachable from the side. Keep the power bank and its magnets away from the sensor deck.

### If nothing comes up

If the panel does not appear on USB and every sensor is dark, check the OFF/ON slide switch beside the USB sockets first. It is easy to knock when the board is out of the tray, and the green LED stays lit when it is off.

## Sensor pod

[USB-up wiring diagram](../wiring/SensorPod-64-row-final.svg) · [PNG](../wiring/SensorPod-64-row-final.png) · [Matek with a level shifter](../wiring/SensorPod-64-row-data.png)

The electronics sit in rows 20–44 of a 64-row breadboard. The laser is zip-tied across the bottom, below row 49. Work with USB unplugged.

This is MK0. For testing as one unit, the [MK1 box](../../hardware/pod-mk1/README.md) replaces the breadboard: the same modules and pins, joined with plug-in cables in a small printed box.

### Place the modules

Seat the flat end of jumper 1 at I20 before you fit the ESP32: the board covers that hole.

| Module | Holes |
| --- | --- |
| ESP32 | B20–B34 and J20–J34, USB at row 20, toward row 1. Check that B20 is 3V3 and J20 is VIN before you power it. |
| BMP585 | A37–A44: INT, CS, SDA, SDO, SCL, GND, 3Vo, VIN. |
| Matek ASPD-4525 | J39–J44: G, 5V, SCL, SDA, G, 3V3. Hose barbs to the right. |
| LR1200E2 | Zip-tied across rows 50–64. Its harness plugs in as below. |

### Plug in the laser

Harness pin numbers are schematic: identify each lead at its keyed plug.

| Laser pin | Lead | Hole | Connection |
| --- | --- | --- | --- |
| 1 | GND | F39 | Common ground |
| 2 | VCC | F40 | USB-fed VIN |
| 3 | NC | — | Insulate the loose lead |
| 4 | TXD | A25 | ESP32 RX2, GPIO16 |
| 5 | RXD | A26 | ESP32 TX2, GPIO17 |
| 6 | SW-SHOT | D44 | 3.3 V, which enables it |

The pod talks to the laser at 115200 baud.

### Fit jumpers 1–6

| Jumper | Holes | Connection |
| --- | --- | --- |
| 1 | I20–G40 | VIN to Matek 5V |
| 2 | A21–G39 | ESP32 GND to Matek G |
| 3 | A20–E44 | ESP32 3V3 to BMP585 VIN |
| 4 | E42–F43 | BMP585 GND to the second Matek G |
| 5 | A33–E41 | GPIO22 (SCL) to BMP585 SCL |
| 6 | A30–E39 | GPIO21 (SDA) to BMP585 SDA |

### Check the Matek's data lines, then fit jumpers 7 and 8

The Matek runs on 5 V. Before its data lines join the 3.3 V bus, measure them.

1. Leave jumpers 7 and 8 out and power the ESP32 over USB.
2. Set the multimeter to DC volts and put the black probe at G43.
3. Check the supply at H40: 4 to 5.5 V.
4. Measure G41 (SCL) and G42 (SDA). Unplug USB.
5. Act on what you read:

   | Both data lines idle | Do this |
   | --- | --- |
   | Steady near 3.3 V | Fit jumper 7, D41–F41 (BMP585 SCL to Matek SCL), and jumper 8, D39–F42 (BMP585 SDA to Matek SDA). |
   | Near 5 V | Fit a BOB-12009 level shifter on the free upper rows, as in the [level-shifter diagram](../wiring/SensorPod-64-row-data.png). |
   | Low, drifting or mixed | Leave the data lines unconnected and check the pull-ups. |

### Pitot-static hoses

[Pitot hose hookup](../wiring/Matek-pitot-hoses.png)

The Matek measures differential pressure, so it needs both lines. With the component side facing you and its white socket at the bottom:

| Probe outlet | Pressure | Matek port |
| --- | --- | --- |
| Straight | Total | Right |
| Angled | Static | Left |

The BMP585 measures absolute pressure, and on the breadboard it reads the air around it. To give it the probe's static pressure instead, tee the angled outlet to both the Matek's left port and the BMP585, which needs a sealed cover over its sensor for the hose. The breadboard pod has no such cover; the revision B board has a printed one.

### Flash and pair

1. Flash the pod with the `pod` profile and the panel with the `panel` profile. [Build and flash the boards](getting-started.md#build-and-flash-the-boards)
2. Power the pod. It opens a Wi-Fi network whose name starts `TH-Pod-`.
3. On the panel, open **Settings → Sensor pod**, match the pod's address suffix and tap **Pair**. A paired pod reconnects by itself after that.

Then make the [first live check](getting-started.md#first-live-check). [Diagnostics](diagnostics.md) covers the pod link, airspeed and laser height in depth.
