# MK2-C sensor pod: the camera-exception pod

> **A design and a plan for review.** Nothing has been printed, fitted or flown. The aircraft's dimensions in the model are estimates, and the mass and run time are calculated. Whether this pod counts as a minimal-effect load is the AME's judgement, not this page's.

MK2-C is the pod that could fly first. It is built to the case in [the camera exception](../../docs/guides/approval-in-canada.md#the-camera-exception): a small load on a camera mount, which Transport Canada's AC 500-004 counts as minimal effect, with no design approval and no AME sign-off. It gets air data into the air while [MK2](../pod-mk2/README.md) and its [board](../pod-board/README.md) wait for their own approval.

It carries [MK1](../pod-mk1/README.md)'s modules on MK1's pins, so the pod firmware runs on it unchanged. It adds a forward camera, a cell and a charger, and drops MK2's turbine. It hangs from the right wing's tie-down point on a tie-down camera mount and touches nothing else on the aircraft.

![Under the belly of the pod: the camera window in the nose, the pitot tube under it](renders/hero.jpg)

![Under the right wing near its tip, on a tie-down camera mount, ahead of the aileron](renders/wing.jpg)

| | |
|---|---|
| Outside | 222 × 55 × 55 mm. The pitot tube stands 40 mm ahead of the nose |
| Mass | About 250 g: the printed parts from their volume in sintered PA12, the rest from the makers' figures and estimates. Weigh it |
| Centre of mass | About 8 mm ahead of the mount socket |
| Run time | About 2.5 hours on one 18650, calculated |
| Printed parts | Shell 57 cm³, lid 40 cm³ |
| Fit check | 29 parts, no unexpected overlaps (`check.py`) |

## The case for minimal effect

What AC 500-004 asks of a minimal-effect load, and how MK2-C answers it. The AME weighs this, not the page.

| AC 500-004 | MK2-C |
|---|---|
| A miniature camera (4.1(1)(e)), or an item the size, shape and weight of skis, a rifle or a fishing rod (4.1(1)(d)) | A camera pod, 222 × 55 × 55 mm and about 250 g. A GoPro HERO is about 72 × 51 × 34 mm and 155 g: MK2-C is three times as long and heavier, with about the same frontal area and a streamlined shape |
| Clear of flight controls, static ports, pitot tubes and the pilot's view, including the flow it disturbs, also at high angles of attack (4.1(1)(e)) | On the right wing: the DA40 NG's pitot and stall warning are on the left wing and its static ports on the rear fuselage. Below the wing, out of the pilot's view. **But it is ahead of the aileron**, and its wake reaches the aileron's lower surface. The first flight films wool tufts there |
| No small tubes open to the airstream (4.1(1)(d)) | The pitot tube and the static ports are open: measuring the air is the pod's purpose. Say so plainly |
| Combined effect still minimal (4.1(1)(f)) | One pod, nothing else outside |
| Positioned and secured (4.1(2), 6.2, 6.3) | A commercial tie-down camera mount, and a stainless lanyard from the lid to the eyelet in case the mount lets go |
| A permanently attached bracket is a modification (4.1(6)) | None. The mount clamps to the existing tie-down eyelet and comes off after the flight |
| A note in the journey log whenever it is carried (4.1(5)) | Every flight |

Beyond the AC: no turbine and no moving parts; the laser is IEC Class 1 (its manual, item 22); the radio is the ESP32's certified module with its own antenna; the cell is a 12.6 Wh Li-ion, about twice a GoPro battery's 6.6 Wh.

## Where it goes

From the DA40 NG flight manual and owners' reports, in order:

1. **The right wing's tie-down point.** The manual: "on each wing near the wing tip, an eyelet with a metric M8 thread can be installed." The right wing has no pitot, stall warning or intake. It is far outside the propeller's 1.9 m disc and away from the exhaust, and DA40 owners already hang cameras there on tie-down mounts. Against it: the aileron is behind it, the wing flexes and shakes most near its tip, and the 5° dihedral needs a mount that pivots.
2. **A main gear leg or wheel fairing.** Ahead of the flap, not an aileron. But it is in or near the slipstream, takes spray, stones and landing loads, and no one documents a clamp for the DA40's spring-steel leg.
3. **The tail tie-down.** Owners report exhaust oil on the lens, and it is near the rudder and behind the static ports.
4. **The belly.** No fitting to clamp to, antennas, the slipstream and the exhaust. MK2's mount needs approval for this reason.

**Measure on the aircraft first:** where the tie-down point is along the span and the chord, the chord there, the distance to the aileron's hinge, the eyelet's thread and how it sits, and the pod's clearance to the ground and to snowbanks with the wing down. The model takes an 850 mm chord, the eyelet at 35 % of it and the hinge at 75 %, on a stand-in wing section, not the DA40's. With those figures the pod's tail is about 230 mm ahead of the hinge.

**Wi-Fi:** the DA40's lower wing skin has carbon in it, and the spar and the fuel tank lie between the pod and the cabin. The link has to go round the wing's edge. Test it on the ground before anything else; if it fails, an ESP32-WROOM-32U board with an external antenna on the pod's flank is the first change.

## Inside

![Lid off: cell and charger in the tail, the ESP32 under the lid, the laser under it, the camera in the nose](renders/inside.jpg)

![Cut along the centre line, nose to the right](renders/section.jpg)

| Part | Where |
|---|---|
| RunCam Thumb 2 (55 × 27.5 × 26 mm, 27 g, 5 V, 700 mA at most) | In the nose, looking forward through a 2 mm window in the nose's flat face. Records to its own card |
| Pitot tube, 4 mm | Under the camera window, its tip in the bottom of the camera's picture, so bugs and ice show |
| Matek ASPD-4525 | Behind the camera, low down, barbs forward to the tube and the static tee |
| BMP585 | Above the Matek, with a printed cap over the sensor fed from the static tee |
| LR1200E2 laser | Lens down on a 2.5 mm glass pane in the floor, long side fore and aft |
| ESP32 (MK1's ELEGOO board) | Under the lid, headers off |
| 18650 cell and charge-and-boost module | In the tail, the cell on two saddles |
| Sealed USB-C port, breather vent, latching switch | The port in the tail's end, the vent under the tail, the switch in the tail's left flank |

The lid carries the camera mount: a 1/4"-20 brass insert with a raised pad and a pin hole 28 mm ahead of it to stop the pod turning, and an eyelet for the lanyard at the tail. Eight M3 screws hold the shell to the lid from below, into heat-set inserts, with a sponge cord seal between them (not modelled).

## Air

- **Total pressure** from the pitot tube to the Matek's high port.
- **Static pressure** from flush 1.6 mm ports in both flanks, teed inside so sideslip cancels, to the Matek's low port and the BMP585's cap.
- **The pod breathes** through a membrane vent under the tail, so its sealed shell does not swell with height and water stays out. The BMP585 reads the static line, not the air inside the pod.
- **Not free stream.** Under a wing the air runs faster or slower than the aircraft's speed and the pressure differs, by angle of attack. The pod's airspeed and altitude are only numbers until the calibration flights below.

## Laser window

The LR1200E2's manual (section 7) asks for H-K9L optical glass or fused silica, 2 to 4 mm thick, anti-reflection coated to 99.5 % or better, the laser's axis square to the pane, and under 0.5 mm of air between pane and module. The model uses a 2.5 mm pane with the laser 0.3 mm above it. MK2's model has a 1 mm pane, under the manual's minimum.

## Power and wiring

![Air, power, data and the connections](diagram.svg)

| Load | At 5 V | Basis |
|---|---|---|
| ESP32 with Wi-Fi | About 0.6 W | Estimate |
| Laser | About 1 W | The manual |
| Matek and BMP585 | Under 0.1 W | Estimate |
| Camera | Up to 3.5 W | The maker: 700 mA at most |
| **All** | **1.7 W without the camera, 5.2 W with it at its maximum** | |

A 3.5 Ah 18650 holds 12.6 Wh. Through a boost converter of about 88 %, that is about 2.1 hours with the camera at its maximum and 6.5 hours with it off. Plan on 2.5 hours with the camera recording. Measure it on the bench. Charge only above 0 °C, in the hangar.

The wiring is MK1's, on the same pins ([Wire it](../pod-mk1/README.md#wire-it)), with these changes:

1. **Solder every lead.** Dupont sockets shake loose in flight.
2. **5 V comes from the module, through the switch,** to the ESP32's VIN, the Matek's 5V, the laser's L2 and the camera. The ESP32's USB socket is for flashing, with the lid off.
3. **The sealed USB-C port** feeds the module's charging input only.
4. The module must stay on at a light load: some power-bank chips switch off below about 50 mA. The camera's draw keeps it on, but check with the camera unplugged.

## The plan

1. **Measure on the aircraft:** the figures under [Where it goes](#where-it-goes). Put them in `mk2c.py` and print a test fit of the lid and a mount.
2. **Build and bench-test.** Print the shell and lid in sintered PA12 or ASA (not carbon-filled: the antenna is inside). Fit, solder and pair with the panel under **Settings → Sensor pod**. Run the cell flat with the camera recording and time it. Check the camera starts recording when powered. Suck gently on a static port: the BMP585's altitude rises and holds. Spray the closed pod with a hose and look inside.
3. **Car test,** as for MK1: on a roof camera mount at 100 to 110 km/h, airspeed against the GPS speed in still air, and the mount and lanyard after an hour of road vibration.
4. **The AME and the insurer.** Show the AME the pod, the mount, this page and [the camera exception](../../docs/guides/approval-in-canada.md#the-camera-exception). Ask whether it is minimal effect, and for the answer in writing. Tell the insurer.
5. **On the aircraft, on the ground.** Fit it; pull on it; move the aileron through its full travel. Pair the panel in the cabin and check the link with the engine running. Watch the radios, the GPS and the transponder for anything new.
6. **First flight.** Day, smooth air, a camera inside on the canopy filming the pod and wool tufts taped to the aileron's lower surface. Climb to a safe height before slowing down; then from near the stall to cruise. Land at once for any buzz, vibration or change in the aileron's feel. Look at the mount and the eyelet after landing.
7. **Calibration flights.** Airspeed: four headings at each speed against GPS ground speed, to take out the wind, and against the aircraft's airspeed indicator. Altitude: against the altimeter at several heights. Laser height: on final, against GPS altitude less the runway's elevation.
8. **Every flight:** a note in the journey log; a remove-before-flight cover on the pitot tube until the walk-round; the mount, the lanyard and both windows checked.

## Files

| File | What it is |
|---|---|
| [Pod-shell](Pod-shell.stl), [Pod-lid](Pod-lid.stl) | Printed parts, STL and STEP |
| [mk2c.py](mk2c.py) | The model, in CadQuery: the pod, the stand-in wing, the eyelet and a stand-in mount. Prints the size and the mass estimate |
| [check.py](check.py) | Fit check between every pair of parts |
| [render.py](render.py) | The pictures in `renders/`, through Blender |
| [diagram.py](diagram.py) | [diagram.svg](diagram.svg), the block diagram above |

```
pip install cadquery trimesh manifold3d
python mk2c.py build                                         # STL and STEP here, every part in build/parts
python check.py build/parts
blender -b -P render.py -- build/parts renders               # or Python 3.11 with pip install bpy
python diagram.py
```

## Not verified

- The aircraft's figures: the tie-down's place, the chord, the hinge line and the wing's section.
- The mount: no commercial tie-down mount has been chosen or load-checked for a 250 g pod. One seller would not say whether its mount is legal in Canada.
- The Wi-Fi link from under the wing to the cabin.
- The mass, the power figures and the run time: calculated.
- Whether the RunCam Thumb 2 starts recording on power, and its working temperature.
- Watertightness, strength under vibration, and the flow from the pod onto the aileron.
- Whether it counts as minimal effect. That is the AME's call.

## Sources

- DA40 NG Airplane Flight Manual, Doc. 6.01.15-E: the tie-down eyelets (8.4.4), the pitot, static ports and stall warning (7.11), wing construction (7.2), dimensions (1.4)
- [Transport Canada AC 500-004](https://tc.canada.ca/en/aviation/reference-centre/advisory-circulars/advisory-circular-ac-no-500-004)
- [ERDI LR1200E2 manual](https://erdicn.com/documents/products/lr1200e2-laser-distance-sensor-with-2-10hz-adaptive-frequency/20260906/LR1200E2_User_Manual_EN.pdf)
- [RunCam Thumb 2](https://shop.runcam.com/runcam-thumb-2)
- DA40 owners on tie-down camera mounts: [Diamond Aviators forum](https://diamondaviators.net/forum/viewtopic.php?p=73808)

These designs are licensed under the [CERN Open Hardware Licence, strongly reciprocal, version 2](../LICENSE).
