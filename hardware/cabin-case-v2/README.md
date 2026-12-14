# Cabin case v2

A closed case for the Elecrow CrowPanel Advanced 5-inch (DHE04005D) that carries every cabin sensor inside it: the BNO085 attitude sensor, the BMP580 pressure sensor, the SparkFun NEO-F10N GPS and the ADSBee 1090U ADS-B receiver. It also carries a 10,000 mAh single-cell LiPo, so the panel runs without ship's power, and a power toggle on the outside. The VEML7700 light sensor is gone. The GPS SMA and the ADS-B antenna leave through the top edge, one near each end.

It replaces the printed v1 case, the open [cabin tray](../cabin-case-v1/README.md), which stays in the repository for the current build.

![Front three-quarter view](renders/01-hero-front.jpg)

[Front shell STL](Front-shell.stl) · [Back cover STL](Back-cover.stl) · [Battery tray STL](Battery-tray.stl) · [STEP: shell](Front-shell.step), [cover](Back-cover.step), [tray](Battery-tray.step) · [Drawings](drawings/) · [All renders](renders/)

| | |
| --- | --- |
| Outside | 138.0 × 86.1 × 44.8 mm, glass to back; 143.0 mm wide over the toggle boss |
| Parts | Three prints, about 130 g of PETG together |
| Fasteners | 4 + 4 M3 hex standoffs and 4 M3 screws hold the panel, the battery tray and the cover; the modules take M2 and M2.5 screws |
| Power | 1S LiPo up to 100 × 60 × 12 mm (a 1260100 cell is 10,000 mAh), plugged into the panel's BAT socket; toggle on the USB side, lever up = ON |

## What changed in this revision

1. **Battery layer.** A printed tray sits between the panel and the modules. It rests on four 6 mm standoffs over the panel's parts and holds the cell in a 102 × 60.6 × 12.5 mm bay. Two posts on the cover press the cell down through foam pads. The case grew 5 mm deeper (39.8 to 44.8 mm) to make room: 12 mm of cell, 5.2 mm above it for the leads to cross, then the modules as before.
2. **External power toggle.** The board's own slide switch (SW1) sits deep inside, by the USB sockets. A miniature toggle in the USB-side wall, wired across SW1, takes its place. Its 4.8 mm hole goes through a 1.2 mm web, because the switch's thread only takes a panel of 1.5 mm. A guard boss stands 5 mm out round the lever's base, so a knock from the side meets the boss first; the lever tip stands about 5 mm beyond it. ON and OFF are engraved beside it.
3. **microSD groove.** A card in the panel's socket stands out past the board edge (2.5 mm assumed; measure yours). The panel drops into the shell from the back, so the card has to pass the bottom wall on the way in. A 12.6 mm wide groove inside the wall lets it through, and a thin pad outside keeps 1.5 mm of wall behind the groove. You can leave the card in while assembling.
4. **Soldered module leads.** With the battery layer, the DuPont housings no longer fit between the modules and the cell. The leads are soldered to the module pads; only J7, UART1, I2C1 and BAT keep plugs.
5. **The old switch window is gone.** The toggle replaces it.

Carried over from the first v2: the IMU, barometer, GPS and ADS-B receiver hang from the cover, the glass is flush with the front, the USB-C openings are tight, the GPS SMA stands fully outside, the microSD slot has a thumb pocket, the walls have vent grilles, and the cover has a RAM AMPS hole pattern (30.2 × 38.1 mm) with M4 nut traps.

## How it goes together

From the glass back, the layers are: the panel, face down in the **front shell**; four 6 mm standoffs; the **battery tray** with the cell; four 25 mm standoffs; the **back cover** with every module and both antenna connectors.

![Section through the toggle](renders/10-section.jpg)

| Battery layer | Inside, cover off |
| --- | --- |
| ![Cell in its tray over the panel](renders/09-battery-layer.jpg) | ![All parts in place, cover removed](renders/12-inside-cover-off.jpg) |

| Toggle on the USB side | microSD on the bottom edge |
| --- | --- |
| ![Toggle in its guard boss](renders/07-usb-closeup.jpg) | ![microSD slot and groove pad](renders/11-microsd-edge.jpg) |

![Exploded view](renders/04-exploded.jpg)

## Drawings

| Sheet | Shows |
| --- | --- |
| [1 · Outside](drawings/1-case.png) ([SVG](drawings/1-case.svg)) | Front, USB side, top and bottom edges and back, every opening dimensioned |
| [2 · Section](drawings/2-section.png) ([SVG](drawings/2-section.svg)) | Cut through the toggle: every layer's height, glass to back |
| [3 · Details](drawings/3-details.png) ([SVG](drawings/3-details.svg)) | Toggle boss and microSD groove at 2:1; battery tray plan |
| [4 · Wiring](drawings/4-wiring.png) ([SVG](drawings/4-wiring.svg)) | Every lead, from the panel's connectors to each module, the toggle and the cell |

![Wiring](drawings/4-wiring.png)

## Parts and hardware

| Qty | Item | Notes |
| --- | --- | --- |
| 1 | Printed front shell | |
| 1 | Printed battery tray | |
| 1 | Printed back cover | |
| 1 | 1S LiPo, 10,000 mAh, with a protection board and a JST PH 2.0 plug | 100 × 60 × 12 mm at most (a 1260100 cell). The 60 mm width is a hard limit: the J7 leads and the Grove plugs sit either side of the bay. |
| 1 | Miniature toggle switch, SPDT or SPST, 4.8 mm bushing | The one you have. Its thread must take a 1.2 mm panel. |
| 4 | M3 male-female hex standoff, 6 mm body, 5.5 mm across flats | Panel to shell. |
| 4 | M3 male-female hex standoff, 25 mm body, 5.5 mm across flats | Tray to cover. Brass or nylon. 20 + 5 mm stacked works too. |
| 4 | M3 × 8 button-head screws | Cover to standoffs, in counterbores. |
| 4 | M2.5 × 6 screws | ADSBee 1090U. |
| 4 | M2.5 × 6 screws | NEO-F10N: two into cover standoffs, two up into the tongue bosses. |
| 6 | M2 × 5 screws, brass or nylon | BNO085 (4) and BMP580 (2). Keep steel away from the BNO085. |
| 1 | SMA female bulkhead to U.FL pigtail, 10 cm | For the sleeve dipole. Needs a 6.5 mm hole and an 8 mm nut; the tongue is 2.6 mm thick. |
| 2 m | 26 AWG silicone wire, several colours | Module leads, toggle leads. |
| 1 | 2 × 8 DuPont housing and female crimps | For the J7 end of the GPS and 1090U leads. |
| 2 | The panel's own HY2.0 to DuPont cables | UART1 to the BNO085, I2C1 to the BMP580; DuPont ends cut off. |
| 2 | Foam pads, 10 mm round, 3 mm thick | Under the cover's hold-down posts. |
| 1 | Double-sided foam tape | Two strips, cell to tray. |
| 4 | M4 nuts and screws | Only for an AMPS mount. |

## Print

All three parts print without supports in the orientation the STLs are saved in: the shell glass-side down, the cover outside-face down, the tray flat. PETG, 0.2 mm layers, four perimeters, 25 % infill.

- The toggle boss is a teardrop pointing at the bed, and the pocket inside it has a flat-topped teardrop roof, so neither needs support.
- The toggle hole is drawn 5.0 mm for the 4.8 mm bushing, because small printed holes come out undersize. Check the switch goes through before assembling; ream with a 5 mm drill if not.
- The microSD pad is chamfered underneath. The bridges over the USB and microSD openings are short.
- The engraved wordmark prints in the first layers of the cover. Print slowly at the first layer of the shell: that layer is the visible front bezel.

## Assemble

Work with USB unplugged and the cell unplugged. The wiring sheet has every lead.

1. **Cut the pilots.** Without the panel in, thread each 6 mm standoff into its bezel pilot with pliers, all the way, then back it out. The PETG takes the thread once and the standoffs go in by hand later.
2. **Board switch.** Slide the panel's own switch, SW1, to OFF and leave it there. Solder two 26 AWG leads, about 10 cm, to its pads 5 (Q5's gate) and 6 (GND). The toggle, wired across them, now switches the panel: closed is on.
3. **Panel.** Lay the panel face down in the shell, USB-C sockets toward the side with the two oval pockets. The glass drops into the window and a microSD card, if fitted, slides down the groove. Thread the four 6 mm standoffs through the corner holes into the bezel, finger tight plus a quarter turn.
4. **Toggle.** Run one nut to the bottom of the bushing, push the bushing out through the wall from inside, lever up, and fit the washer and outer nut in the pocket. It has to go in after the panel, because the panel passes the switch body on its way in. Solder the SW1 leads to the middle lug and the lug on the OFF side. With a meter, check SW1's pads are joined with the lever up (ON) and open with it down.
5. **Panel leads.** Plug the HY2.0 cables into UART1 and I2C1, and the J7 housing onto J7.
6. **Tray.** Lay the tray on the four standoffs, its square opening over the BAT socket. Thread the four 25 mm standoffs through it into the 6 mm ones; they clamp it.
7. **Cell.** Check the cell's plug with a meter: pin 1, the pin marked + on the board, must be positive. Nothing on the board protects against a reversed cell. Put two strips of foam tape on the tray, lay the cell in its bay with its lead toward the BAT opening, press it down and plug it in.
8. **Cover modules.** Lay the cover inside up. Screw on, in this order:
   - the BNO085 near the microSD corner and the BMP580 in the middle, on their short standoffs, components toward the cover;
   - the SMA bulkhead through the narrow tongue, nut inside, washer and nut outside;
   - the 1090U on its four standoffs, then click the pigtail's U.FL onto its 1090 MHz input;
   - the NEO-F10N, component side toward the cover, its SMA edge against the wide tongue. Two screws into the cover standoffs, two up through the board's SMA-edge holes into the tongue bosses.
   Stick a foam pad on each hold-down post.
9. **Connect.** With the cover lying above the shell, top edges together, solder the leads to the modules. Lay them over the cell and tie them to the hold-down posts.
10. **Close.** Fold the cover over. The tongues drop into the two notches in the top wall and the GPS SMA comes out through its window. Nothing should resist. Fit the four M3 × 8 screws.
11. **Antennas.** Screw the GPS antenna lead onto its SMA and the sleeve dipole onto the bulkhead.
12. In **Settings → Calibrate**, set wings level and the nose direction again, and calibrate the compass. The cell's leads carry current near the BNO085: keep them twisted together and along the bottom edge.

### J7 leads

All eight are on the top row of J7, the row nearer the middle of the screen. Pins count from the 5 V end.

| J7 top pin | Goes to |
| --- | --- |
| 1 (5 V) | GPS 5V |
| 2 (5 V) | 1090U 5V IN |
| 3 (IO29) | GPS TX |
| 4 (IO30) | 1090U TX |
| 5 (IO31) | GPS RX |
| 6 (IO32) | 1090U RX |
| 7 (GND) | 1090U GND |
| 8 (GND) | GPS GND |

The 1090U wiring is the plan from [ADS-B IN](../../docs/systems/traffic.md); the firmware for it is not written yet.

## Fit check

[`assembly.py`](assembly.py) places every part in the case and intersects each pair that must not touch: the shell, tray and cover against the panel's 150 modelled parts, the cell, its protection board and plug, the toggle with its nuts and lugs, the microSD card, the NEO-F10N, the 1090U, both breakouts, the J7 header and its leads, the HY2.0 plugs, the standoffs and screw heads, both USB-C plugs, the bulkhead with its nuts and the pigtail. All 182 pairs come out clear. It also slides the microSD card through the whole drop into the shell and checks the path.

Room left, from the model:

| Where | Clearance |
| --- | --- |
| Cell top to the lowest module part (the wiring layer) | 5.2 mm |
| Tray underside to the panel's parts | 0.4 mm |
| Tray to the J7 leads | 0.46 mm |
| Tray to the Grove plugs | 2.7 mm |
| Tray to the BAT plug | 4.1 mm |
| Toggle to the panel's parts | 6.9 mm |
| microSD card to the shell, in place / on its way in | 0.5 mm / 0.35 mm |
| GPS SMA flange to the cover | 0.8 mm |
| Panel edge to the walls | 0.5 mm left, 0.3 mm on the USB side, 0.4 mm top and bottom |

## Where the dimensions come from

| Part | Source |
| --- | --- |
| CrowPanel Advanced 5-inch | Elecrow's STEP model `ESP32-P4-5_0-inch-20251230.stp` and the V1.1 Eagle board in [their repository](https://github.com/Elecrow-RD/-CrowPanel-Advanced-5inch-ESP32-P4-HMI-AI-Display-800x480-IPS-Touch-Screen): board 132.0 × 80.12 mm, glass 120.7 × 76.3 × 5.7 mm, M3 holes on 126.0 × 74.3 mm, USB-C receptacles at y 31.49 and 48.50 mm. J7, the BAT socket (J3) and SW1's pads are not in the STEP; they are placed from the Eagle board. SW1 grounds Q5's gate to turn the board on, which is why a switch across pads 5 and 6 does the same job. |
| SparkFun NEO-F10N | [SparkFun's KiCad board and STEP model](https://github.com/sparkfun/SparkFun_u-blox_NEO-F10N): 50.8 × 38.1 mm, holes 2.54 mm in, SMA thread 6.4 mm past the edge. |
| Adafruit BNO085, BMP580 | Adafruit's Eagle boards ([BNO08x](https://github.com/adafruit/Adafruit-BNO08x-PCB), [BMP5xx](https://github.com/adafruit/Adafruit-BMP5xx-Temperature-and-Pressure-Sensor-PCB)): 25.4 × 22.86 mm with four holes, and 25.4 × 17.78 mm with two. |
| ADSBee 1090U | Hole pattern 40.5 × 23.0 mm from the bosses in [Pants for Birds' own enclosure CAD](https://github.com/PantsForBirds/adsbee/tree/main/3d/adsbee_1090u_enclosure). |
| Toggle | A typical miniature toggle with a 4.8 mm bushing: body about 13 × 8 × 10 mm, thread 6 mm, lever 10 mm. |

### Not yet checked

- **How far the microSD card stands out.** 2.5 mm is assumed. Measure a card in the socket and set `SD_OUT` in `params.py` before printing.
- **The cell.** It is drawn as 100 × 60 × 12 mm with a protection board at one end and its lead toward the BAT socket. A cell with its lead on a long side, or wider than 60 mm, will not fit.
- **Running on the cell.** The panel stopping on battery power is still an open bench fault; the case does not fix that. The board charges at about 0.5 A, so a flat 10,000 mAh cell takes about 20 hours on USB.
- **Heat.** A LiPo in a closed case behind the glass, in a parked cockpit in the sun, can pass 60 °C. Take the unit out of the aircraft when parked in summer.
- **The toggle.** Its body is drawn from typical sizes. Check yours fits inside 13 mm of the wall and that the lever clears the boss.
- **The 1090U outline** (48.3 × 30.8 mm) and its component heights are estimated from the vendor's photos; only the hole pattern is from CAD. Measure the board when it arrives (shipping by 17 December) before printing.
- **The sleeve dipole and the GPS antenna lead** are drawn as representative shapes.
- **USB-C mouldings larger than 12.8 × 6.8 mm** will not enter the pockets. Most cables are 12.0–12.4 × 6.0–6.5 mm.
- Nothing has been printed. The thread cut into the bezel by the standoffs, the slide fit of the tongues and the real lead bends are untested.

## Change the design

Measured part positions and design choices live in [`params.py`](params.py): wall thickness, gaps, the USB hole and pocket sizes, the module positions, the battery bay, the toggle and the microSD groove.

- [`case_v2.py`](case_v2.py), in CadQuery, makes the STLs and STEP files here and feeds the fit check, renders and drawings.
- [`assembly.py`](assembly.py) places every part and runs the fit check. Pass `-` for the GPS STEP to draw the NEO-F10N from its outline; `--cut=61` also writes the parts cut at board y = 61 mm, for the section render.
- [`render.py`](render.py) makes the renders with Blender's `bpy` module (Python 3.11). `ONLY=07,10` renders only some views.
- [`drawings.py`](drawings.py) makes the four drawing sheets from the model.
- [`generate.py`](generate.py) builds the parts in SolidCraft through [`sc.py`](sc.py) and [`sc_mcp.py`](sc_mcp.py). **It has not been updated for the battery layer:** the `.sc` files here are the previous revision, without the tray, the toggle or the microSD groove. Use the STL and STEP files.

```
pip install cadquery trimesh manifold3d matplotlib
python case_v2.py                                   # writes the STLs and STEP files here
python assembly.py <crowpanel.stp> <SparkFun_NEO-F10N_3D_model.step | -> <out_dir> --check [--cut=61]
python render.py <out_dir> ../../web/site/img/display.webp renders [samples]
python drawings.py <crowpanel.stp> [drawings]       # the four sheets, SVG and PNG
```

These designs are licensed under the [CERN Open Hardware Licence, strongly reciprocal, version 2](../LICENSE).
