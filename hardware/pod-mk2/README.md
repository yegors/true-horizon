# MK2 sensor pod: the flight pod

> **A design for review.** Nothing has been printed or fitted, and no firmware runs on the [revision B board](../pod-board/README.md) it carries. The turbine and drag figures are calculated, and four aircraft dimensions are estimates.

MK2 is the pod that flies: a sealed, streamlined belly pod for a Diamond DA40 NG that clamps into the belly access hole around the main landing gear leg bolt. It carries the whole air-data and height payload on one board, makes its own power from a ducted turbine in its tail, and talks to the cabin panel over Wi-Fi like MK0 and MK1.

![Under the belly, seen from ahead and below](renders/hero.jpg)

| | |
|---|---|
| Shell | 311 × 62 mm, 37 mm below the skin, 45.5 mm at the turbine scoop |
| Probe | Inside the nose. Its tip stands 6 mm out of a round opening, 24 mm below the skin |
| Printed parts | Shell 140 cm³, plate 47 cm³, collar 6 cm³, three jaws 2 cm³ each |
| Fit check | 25 parts, no unexpected overlaps (`check.py`) |

## The payload

| Measures | Part | Where |
|---|---|---|
| Static pressure: altitude and vertical speed | BMP585 under a printed port cap | Board, nose bay |
| Airspeed | MS4525DO differential sensor, 1 psi | Board, nose bay |
| Height above ground | ERDI LR1200E2 laser, looking down through a bonded window | Tail bay |
| Backup attitude and heading | ICM-42688-P gyro and accelerometer, IIS2MDC magnetometer | Board, at the nose end, away from the inductors |
| Power | Lithium-titanate 18650 (2.4 V, 1300 mAh), charged by the turbine | Tail bay; turbine in the tail |
| Controller and link | ESP32-S3-MINI-1, Wi-Fi to the cabin | Board |

![Air, power and data](diagram.svg)

Still missing from the payload: an angle-of-attack port (a second differential sensor would give it, and the stall warning with it), outside air temperature, and any heating, so the probe and the scoop will block in icing.

## The probe, now inside the nose

The nose drops to the probe's axis to protect the pitot tube.

- The tube lies in a 4.2 mm bore along the nose's axis, sealed in the bore, and only its last 6 mm stand out of the round tip. Its open end is the total-pressure inlet, at the nose's stagnation point.
- A 1.2 mm drain runs from the bottom of the bore out through the underside, 17 mm behind the tip, so rain that gets in runs out.
- Static pressure comes from two flush 1.6 mm ports, one in each flank, 87 mm behind the tip. Inside, each has a boss for a barb; the two are teed together so a sideslip raises one and lowers the other and they cancel.
- The rear of the tube ends in a barb in the nose bay, a short hose from the board's MS4525DO.

![The nose: the probe's tip in its opening, a static port in the flank](renders/nose.jpg)

**Not verified:** the probe's inlet is 24 mm below the skin, in the belly's boundary layer, and the nose and gear leg disturb the static ports. Both need a calibration flight against the aircraft's own airspeed and altitude, like any pod.

## Three bays

![Cut along the centre line, nose to the right](renders/section.jpg)

| Bay | State | Holds |
|---|---|---|
| Nose | Sealed | The board on four posts, parts up, the probe's bore and hoses, the static ports |
| Middle | Open | The clamp and the bolt end. Water from the belly hole runs across its floor and out through four 4.5 mm drains in the side walls |
| Tail | Sealed | The laser, standing over its window, and the cell on two saddles |
| Tail block | Solid | The 23 mm turbine duct, fed by the scoop under it and exhausting through the flat base |

The space under the middle bay's floor joins the two sealed bays for the cell, laser and turbine leads. It never opens to the wet side. USB-C and the power switch are on the board, inside the nose bay: the shell comes off to reach them.

![Inside, plate removed](renders/inside.jpg)

## Turbine

Air enters the scoop under the tail, climbs into the duct, turns an eight-blade rotor on the bell of a 1104 brushless motor, and leaves through the base. The motor sits in a cartridge that slides in from behind.

| Figure | Value | Basis |
|---|---|---|
| Load, everything running | 1.3 to 1.5 W | Calculated from datasheets |
| Output at 130 kt | about 3 W | A guess at 15 % of the air's energy through the mouth |
| Break-even speed | 100 to 110 kt | From the two lines above |
| Run time on the cell alone | about 2 h | 3 Wh cell |

**Test this first.** Print the tail, fit the motor and rotor, and run it on a car from 100 km/h up while logging the rectified voltage. The unloaded voltage at the aircraft's never-exceed speed must stay under the board's 15 V clamp.

## Measure these on the aircraft first

No Diamond document gives these. They are the first four parameters in [mk2.py](mk2.py), estimated from photographs against the M16 thread of the leg bolt.

| Dimension | In the model | How to measure |
|---|---|---|
| Access hole diameter | 50 mm | Across the hole in the skin |
| Skin thickness at the hole edge | 4 mm | Also check that 2.5 mm of the inside face is clear all round |
| Bolt end below the skin | 20 mm | Skin outer surface to the lowest point of thread or cotter pin. The middle bay's floor is 3 mm below this |
| Nut face above the skin's outer surface | 4 mm | Skin outer surface up to the washer face of the nut |

Also check the belly for curvature over the pod's footprint and what lies behind the hole for 160 mm.

## How it mounts

1. Fit the three jaws to the collar with their M2.5 screws loose.
2. Hold the plate and its 2 mm foam gasket against the skin. Pass the jaws up through the plate and the hole so each lip hooks over the inside edge of the skin.
3. Tighten the three screws. Each pulls its jaw down and the plate up, with the skin between them.
4. Screw the loaded shell to the plate from below with eight M3 screws into heat-set inserts in blind pockets. The seal between shell and plate (sponge cord in a groove round each sealed bay, as in the first draft) is not modelled yet.

![In order of assembly](renders/exploded.jpg)

The pod holds on to the skin and never touches the bolt, the nut or the cotter pin. It does cover them, so they can only be inspected with the shell off, and it has a spinning part in it. A pod on a type-certificated aircraft is a modification: it needs your maintenance engineer and the right approval before it is fitted.

## Files

| File | What it is |
|---|---|
| [Pod-shell](Pod-shell.stl), [Mount-plate](Mount-plate.stl), [Clamp-collar](Clamp-collar.stl), [Clamp-jaw](Clamp-jaw.stl) (print 3) | Printed parts, STL and STEP. Print the shell in sintered nylon, or coat a filament print inside: printed plastic leaks through its layers |
| [mk2.py](mk2.py) | The model, in CadQuery. Everything else here is made from it |
| [check.py](check.py) | Fit check between every pair of parts |
| [render.py](render.py) | The pictures in `renders/`, with Blender's Python module |
| [diagram.py](diagram.py) | [diagram.svg](diagram.svg), the block diagram above |

```
pip install cadquery trimesh manifold3d
python mk2.py build                      # STL and STEP here, every part in build/parts
python check.py build/parts
python render.py build/parts renders     # Python 3.11 with pip install bpy
python diagram.py
```

## Not verified

- The turbine: output, cut-in speed, overspeed voltage, noise and vibration.
- Airspeed and altitude from the probe and ports in the belly's flow. Calibrate in flight.
- Watertightness. The bay seals are not modelled yet, and nothing has been printed or soaked.
- The four dimensions above, and with them the fit of the plate, collar and jaws.
- Strength under vibration and landing loads.
- The laser's window. The LR1200E2's manual (section 7) asks for coated optical glass 2 to 4 mm thick within 0.5 mm of the module; the model's pane is 1 mm. The laser itself is IEC Class 1 (its manual, item 22).
- The cell: 3.12 Wh, above the 2 Wh under which an approver is likely to accept an ordinary cell to a commercial standard. A smaller cell or a supercapacitor would avoid it. [Approval to fly the pod in Canada](../../docs/guides/approval-in-canada.md#design-choices-that-make-it-easier)

These designs are licensed under the [CERN Open Hardware Licence, strongly reciprocal, version 2](../LICENSE).
