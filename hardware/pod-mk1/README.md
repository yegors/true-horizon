# MK1 sensor pod: the test box

MK1 is the second sensor pod: the [MK0](../../docs/guides/build-the-hardware.md#sensor-pod) breadboard pod's modules in a small printed box, carried as one unit, so the pod can be tested on a car or in the cabin before the [MK2 Camera flight pod](../pod-mk2/README.md) and [MK3 Final flight pod](../pod-mk3/README.md) are built. The breadboard is gone. The four modules sit on their own seats and are joined with plug-in cables, so nothing needs soldering. USB powers it through a close-fitting USB-C port in the tail. The pitot probe clamps to the lid, the laser looks down through a window in the floor, and a 1/4"-20 nut in the lid takes any camera mount, suction cup or tripod.

> **Printed.** The box, lid, probe saddle and cap have been printed and the probe fitted to the lid ([photo](../photos/pod-mk1.jpg)). Two of the parts it holds have estimated sizes. See [Measure before you print](#measure-before-you-print).

![Assembled](preview/hero.png)

![Lid off, wired](preview/open.png)

| | |
|---|---|
| Outside | 129 × 51 × 41 mm, 61 mm to the top of the probe clamp. 67 mm wide with the SHT41 holder |
| Inside | 124 × 46 × 36 mm |
| Printed parts | About 105 g at full density, less at normal infill. The SHT41 holder adds 5 g |

## What's inside

![From above, lid off. Nose to the right](preview/plan.png)

From the tail to the nose:

| Part | How it sits |
|---|---|
| ESP32 | Upside down, pins up, with its metal can stuck to a pedestal with foam tape. Its USB-C socket touches the tail wall, behind the port. |
| Laser | Lens down in a cradle over a window in the floor. A cable tie holds it. |
| BMP585 | Label up on a seat. Its two STEMMA QT sockets face the side walls. Its header pins aren't used and hang down beside the seat. |
| Matek | Label up on a tall seat. Its pins point down beside the seat, with the jumper sockets on them. The hose barbs face the right-hand wall, under the hose port in the lid. |
| SHT41 (optional) | Outside, in a holder screwed to the left wall by the nose. Its two cables come in through a slot in the wall. See [Outside air temperature](#optional-outside-air-temperature-sht41). |

The drawing below gives each seat's position and height, in millimetres from the inside of the tail wall, the centre line and the inside floor. [placement.py](placement.py) draws it from the model's parameters.

![Where each module sits, with dimensions](preview/placement.png)

## Shopping list

For the wiring:

| Qty | Part | Notes |
|---|---|---|
| 2 | [STEMMA QT to female-socket cable, 150 mm](https://www.adafruit.com/products/4397) (Adafruit 4397) | Plugs into the BMP585. STEMMA QT is a 4-pin JST SH plug (1.0 mm pitch), the same as SparkFun Qwiic. Red 3.3 V, black ground, blue SDA, yellow SCL |
| 1 | [1-to-2 female Dupont splitter](https://www.moddiy.com/products/6474/Dupont-Terminal-Wire-1-Pin-1-to-2-Female-Splitter-Cable-Adapter.html) | Shares the ESP32's one 5 V pin between the Matek and the laser |
| 3 | Female-to-female jumper wires, 20 cm | Any pack |
| 1 | Electrical tape | For the laser's unused lead |
| 1 | Double-sided foam tape, about 1 mm thick | ESP32, BMP585 and Matek to their seats |

For the box:

| Qty | Part | Where |
|---|---|---|
| 10 | M3 heat-set insert, about 4 mm long, for a 4.0 mm hole | Six in the body for the lid, four in the probe saddle |
| 10 | M3 × 8 socket head screw | Six for the lid, two for the saddle (from inside the lid), two for the probe cap |
| 1 | 1/4"-20 hex nut (7/16" across flats) | Pressed into the pocket under the lid, for a camera mount |
| 1 | 2.5 mm cable tie | Holds the laser |
| 4 | 10 mm stick-on bumpers | Optional, under the floor |

For the optional outside air temperature sensor:

| Qty | Part | Notes |
|---|---|---|
| 1 | [Adafruit SHT41](https://www.adafruit.com/product/5776) (Adafruit 5776) | Temperature and humidity, STEMMA QT. Leave its header pins off: the holder grips the board's edges |
| 1 | [STEMMA QT to STEMMA QT cable, 100 mm](https://www.adafruit.com/product/4210) (Adafruit 4210) | Or the [200 mm one](https://www.adafruit.com/product/4401) (4401), or any Qwiic cable |
| 2 | M3 × 10 socket head screw and M3 nut | Hold the holder to the left wall, nuts inside |

## Print

| Part | Print it | Notes |
|---|---|---|
| [Test-box-body](Test-box-body.stl) ([STEP](Test-box-body.step)) | Open side up | No supports. The USB port is a 9.5 × 3.9 mm slot behind a pocket for the plug's moulding |
| [Test-box-lid](Test-box-lid.stl) ([STEP](Test-box-lid.step)) | Top face down | No supports. The lettering prints into the first layers |
| [Probe-saddle](Probe-saddle.stl) ([STEP](Probe-saddle.step)) | Flat base down | |
| [Probe-cap](Probe-cap.stl) ([STEP](Probe-cap.step)) | Flat top down | |
| [SHT41-holder](SHT41-holder.stl) ([STEP](SHT41-holder.step)) | Flat plate down | Optional. No supports: the grooves bridge 1.9 mm. Holds the SHT41 10 mm off the left wall |

PETG or ASA is a better choice than PLA if the box will sit in the sun. Avoid carbon-filled filament, because the ESP32's Wi-Fi antenna is inside.

[Pod-test-box-assembly.step](Pod-test-box-assembly.step) holds the printed parts with the modules and probe in place, for checking the fit in your own CAD. The `reference/` folder has those parts as separate STLs.

## Wire it

Every connection is a socket pushed onto a pin. Work with USB unplugged, and push each socket all the way down until it stops. The pictures show the boards as they lie in the box, seen from above, with the nose to the right.

### Step 0: Find your pins

![The eight ESP32 pins used](wiring/step-0-pins.png)

The ESP32 goes in upside down, so its pin labels end up underneath. **Before you turn it over, put a dot of nail polish or marker next to the pin labelled 3V3.** Pins are counted from the USB end: the one next to the USB socket is pin 1. The row with 3V3 at its end is the "3V3 row". The other row, with VIN at its end, is the "VIN row".

### Step 1: Cable A, BMP585 to ESP32

![Step 1](wiring/step-1.png)

Plug the small 4-pin end into either STEMMA QT socket on the BMP585 (the two sockets are the same). Then push the four sockets onto the ESP32's 3V3 row:

| Wire | ESP32 pin |
|---|---|
| Red | 3V3 row, pin 1 (3V3) |
| Black | 3V3 row, pin 2 (GND) |
| Blue | 3V3 row, pin 11 (D21) |
| Yellow | 3V3 row, pin 14 (D22) |

### Step 2: Cable B, BMP585 to Matek

![Step 2](wiring/step-2.png)

Plug the second cable into the BMP585's other socket. Push its sockets onto the Matek's pins, reading the labels on the Matek:

| Wire | Matek pin |
|---|---|
| Black | G |
| Blue | SDA |
| Yellow | SCL |
| Red | Leave it loose for now. It goes to the laser in step 4 |

> **Check first:** the Matek runs on 5 V. If your MK0 breadboard pod worked with jumpers 7 and 8 fitted straight across (no level shifter), this is fine. If it needed the level shifter, stop here: blue and yellow can't go straight onto the Matek. The [breadboard guide](../../docs/guides/build-the-hardware.md#check-the-mateks-data-lines-then-fit-jumpers-7-and-8) explains the measurement.

### Step 3: Splitter, 5 V to the Matek and the laser

![Step 3](wiring/step-3.png)

| Splitter end | Goes to |
|---|---|
| The single end | ESP32 VIN row, pin 1 (VIN) |
| One of the pair | Matek 5V |
| The other of the pair | Laser lead L2 (VCC) |

### Step 4: Laser leads

![Step 4](wiring/step-4.png)

Each laser lead ends in a pin. Join it to a jumper by pushing the jumper's socket over the pin. The lead colours vary, so identify L1 to L6 by their position in the laser's plug, as the ERDI manual numbers them.

| Laser lead | Goes to |
|---|---|
| L1 GND | Jumper to ESP32 VIN row, pin 2 (GND) |
| L2 VCC | Splitter (step 3) |
| L3 NC | Nothing. Wrap the end in tape |
| L4 TXD | Jumper to ESP32 3V3 row, pin 6 (RX2) |
| L5 RXD | Jumper to ESP32 3V3 row, pin 7 (TX2) |
| L6 SW-SHOT | Cable B's red wire |

### Check, then power it

![All thirteen connections](wiring/complete.png)

Check every connection against this picture. Then plug in USB. The ESP32's power light comes on, and within a few seconds a Wi-Fi network whose name starts with `TH-Pod-` appears. If anything gets warm, unplug at once and check steps 3 and 4: 5 V on a 3.3 V pin is the usual mistake. Then pair it with the panel under **Settings → Sensor pod**.

The firmware doesn't change: the pins are the same ones the breadboard used.

### Optional: outside air temperature (SHT41)

The BMP585's temperature is its own chip's, inside the box beside the ESP32, so it reads high. An [Adafruit SHT41](https://www.adafruit.com/product/5776) (Adafruit 5776, about $6) out in the air gives the real outside air temperature, and the humidity with it. The panel then works out true airspeed from that temperature instead of the standard day's, taking off the warming the moving air adds to the sensor. It needs pod and panel firmware with protocol v6. [Outside air temperature](../../docs/systems/sensors.md#outside-air-temperature)

It joins the BMP585's I²C chain with one more cable, a STEMMA QT to STEMMA QT cable, 100 or 200 mm (Adafruit 4210 or 4401, or any Qwiic cable). No Dupont socket moves:

1. Unplug cable B's small plug from the BMP585 and plug it into either socket on the SHT41.
2. Join the BMP585's free socket to the SHT41's other socket with the new cable.

The chain is then ESP32 → cable A → BMP585 → new cable → SHT41 → cable B → Matek and laser. The SHT41 answers at 0x44, clear of the others.

It goes outside the box, because inside it reads as high as the BMP585. The holder screws to the left wall by the nose, ahead of the louvres and away from the ESP32. It holds the board 10 mm off the wall, sensor side facing the wall, under a roof: the sensor sits in a shaded channel that the airflow runs through. Both cables pass through a 7.6 × 4.6 mm slot in the wall behind the holder.

![The SHT41 holder on the left wall](preview/sht41.png)

1. **Cables out.** With the lid off, push the new cable's free plug out through the slot in the left wall, then cable B's small plug. Leave about 4 cm of each outside.
2. **Holder.** Thread both plugs through the window in the holder's plate. Hold the plate flat on the wall and fit the two M3 × 10 screws from outside, with the nuts inside the box.
3. **SHT41.** Plug a cable into each of its sockets. Then slide the board into the holder's grooves from the nose end, sensor side toward the wall, until it stops. A dab of hot glue at the open end keeps it there.
4. **Seal.** Inside the box, run a bead of hot glue or silicone round the cables in the slot.

Check the holder on your own board before you rely on it: the model takes the board as 25.5 × 17.6 mm, from Adafruit's page, with nothing within 1 mm of its long edges.

## Put it in the box

![The empty body](preview/empty-body.png)

1. **Inserts.** Press the six M3 inserts into the body's bosses with a soldering iron, and four into the probe saddle (two from the top, two from the bottom). Press the 1/4"-20 nut into the hex pocket under the lid. A drop of superglue holds it.
2. **ESP32.** Stick foam tape on the pedestal. Lay the ESP32 on it upside down, pins up, with the 3V3 row (your marked pin) along the right-hand wall and the USB socket against the tail wall. Before you press it down, push the USB cable in from outside to line the socket up with the port. Then press the board onto the tape and take the cable out again.
3. **Laser.** Seat it lens down in the cradle, with its plug up. Thread the cable tie down through one slot in the floor, under the box, up through the other slot, and over the laser. Pull it snug.
4. **BMP585.** Tape it to its seat label up, with its header pins hanging over the tail edge of the seat and the STEMMA QT sockets facing the side walls.
5. **Wire it** as above. The Matek is still loose at this point, so plug its four sockets on while you hold it in your hand.
6. **Matek.** Tape it to the tall seat in the nose, label up, with its pins and their sockets hanging over the left-hand side of the seat and the hose barbs facing the right-hand wall.

![The modules in place, before wiring](preview/modules-in.png)

7. **Hoses.** Push the two hoses up through the lid's hose port from below and fit them to the Matek's barbs: the probe's angled (static) outlet to one barb and its straight (total) outlet to the other, as the [pitot hose diagram](../../docs/wiring/Matek-pitot-hoses.png) shows. Leave enough slack to lift the lid to one side.
8. **Lid.** Tuck the spare wire into the space above the ESP32. Lower the lid and fit six M3 × 8 screws.
9. **Probe.** Screw the saddle to the lid with two M3 × 8 screws from inside. Lay the probe in its groove, tip forward, and clamp it with the cap and two more M3 × 8 screws. Fit the hoses to the probe.

![Exploded](preview/exploded.png)

The USB-C cable plugs in from outside, so you can flash the ESP32 with the lid on.

## Using it

- **The laser reads from 4 m.** It can't measure the road from a car. Point it at a wall more than 4 m away to check it.
- **The BMP585 reads the air inside the box.** Louvres in both sides let the box breathe, so it sees roughly the outside pressure. On a moving car that isn't a clean static reference, and the airspeed from the probe is the number to trust.
- **Mounting.** The 1/4"-20 nut is in the lid, so the box hangs under a suction cup or clamp with the laser pointing down. Keep the probe tip well clear of anything ahead of it. Add a strap as a backup, because the nut is held by printed plastic only.
- **Outside air.** With an SHT41 fitted, **Settings → Sensor pod** shows the outside air beside the other three sensors, what the SHT41 itself reads and the humidity. Unplug it and the column turns amber with **BOX**: the pod's own chip stands in, and **OAT POD BOX** shows under the airspeed tape while there is an airspeed. On a car the warming from the air it slows is small, about 0.3 °C at 100 km/h, and the panel takes it off.
- **Wi-Fi.** The ESP32's antenna is at its nose end, in the middle of the box. Keep metal mounts off that part of the lid.

![From below: laser window and bumpers](preview/below.png)

## Measure before you print

The model takes its sizes from the parameters at the top of [generate.py](generate.py). Change one and run it again.

| Part | In the model | Source | Check |
|---|---|---|---|
| ELEGOO ESP32 | 51 × 28 board, rows 25.4 apart, USB-C sticking out 0.5 mm, can 17.6 × 16.8 | ELEGOO's listing; the breadboard guide's B-to-J spacing | That the socket's centre sits 4.5 mm above the floor when the can is on the pedestal with your tape |
| USB-C plug | Shell 8.3 × 2.5, moulding up to 13.4 × 7.6 | Common cables | That your cable's moulding fits the pocket. A short, slim plug is best |
| Adafruit BMP585 | 25.40 × 17.78 × 1.57 | Adafruit's own STEP model | — |
| ERDI LR1200E2 | 24.6 × 13.3 face, 25.7 deep | ERDI's manual v1.2 | That the cradle (0.3 mm play) fits, and that the plug and lead clear the lid |
| Matek ASPD-4525 | Board about 22 × 16, sensor 12 × 10 × 7.2 | **Estimated.** Matek doesn't publish the size | The seat is only a ledge, so a slightly different board still sits on it |
| Adafruit SHT41 | 25.5 × 17.6 × 1.6, STEMMA QT sockets at the short ends | Adafruit's product page | That the board slides into the holder's grooves (0.15 mm play each side) |
| Pitot probe | 4 mm tube | **Estimated** | The V-grooves clamp any round tube from 3.6 to 7 mm |

Print the probe saddle and cap first and try them on your probe. They take ten minutes.

## Rebuild

You need Python 3 with CadQuery (`pip install cadquery`). The renders also need Blender: run them in Blender itself, or with Blender's Python module (`pip install bpy`). The wiring pictures and the placement drawing need matplotlib, but not CadQuery.

The lid's lettering uses the Inter font. Without it, `generate.py` keeps the lid already in `Test-box-lid.step` instead of writing a lid with no lettering.

```
python generate.py           # the parts, the reference STLs and the assembly STEP
python generate.py check     # sizes and a clash check, without writing files
python render.py             # the pictures in preview/
blender -b --python render.py -- sht41    # the same, in Blender; views after the --
python diagrams.py           # the wiring pictures in wiring/
python placement.py          # the dimensioned placement drawing, preview/placement.png
```

The wiring is listed once, in [wiring.py](wiring.py). Both the renders and the wiring pictures draw from it.

Sources: [Adafruit CAD parts, BMP585](https://github.com/adafruit/Adafruit_CAD_Parts) · [Adafruit SHT41](https://www.adafruit.com/product/5776) · [Adafruit 4397 cable](https://www.adafruit.com/products/4397) · [ERDI LR1200E2](https://www.laserfocusworld.com/directory/applied-optical-systems/instrumentation-lidar-systems/product/55405592/erdi-tech-ltd-lr1200e2-905-nm-laser-ranging-module) · [ESP32 30-pin USB-C board size](https://www.nznelectronics.co.nz/products/esp32-wroom-32-dev-board-usb-c-30-pin) · [Matek ASPD-4525](https://www.mateksys.com/?p=7212)
