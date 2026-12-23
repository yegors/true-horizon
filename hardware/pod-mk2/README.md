# MK2 · Camera flight pod

**Unbuilt packaging study.** MK2 brings the [MK1-B sensor boards](../breakout-build/README.md#pod), existing flat battery and a forward camera together under a wing tie-down. It uses off-the-shelf modules and cables. The printed carriers are plastic. There is no custom circuit board or turbine.

[Open the complete STEP assembly](MK2.step) · [Air and power diagram](diagram.svg) · [Parts and checks](#the-plan) · [MK3 concept](../pod-mk3/README.md)

![MK2 with the camera in the nose, pressure probe below it and range window in the floor](renders/hero.jpg)

| Design envelope | Nominal dimensions in the model |
|---|---|
| Body | 284 × 82 × 62 mm, excluding the raised mount, tether loop, switch and probe |
| Overall length | 348 mm from the end of the rear switch to the probe tip |
| Pitot probe | 5 mm barrel allowance with 55 mm projecting ahead of the nose |
| Battery | Meshnology single-cell lithium polymer, 65 × 36 × 10 mm, 3.7 V, 3000 mAh, 11.1 Wh nominal |
| Motion board | 50 × 50 mm including pins, plus 20 mm for the mating plug |
| Camera | RunCam Thumb 2 body allowance of 55 × 27.5 × 26 mm, plus front lens clearance |
| Printed plastic | About 222 cm³ of modelled solids across five parts. Actual print weight, assembled mass, balance and runtime are unknown. |

## Where it goes

The illustration uses a generic wing and clamp to show the proposed position under the right wing. The mount seat, locator and tether loop are placeholders. The airfoil, tie-down position and control surface are estimates. Nothing here establishes aircraft clearance, retention or permission to fly. Review [the external load questions](../../docs/guides/approval-in-canada.md#the-camera-exception) with the aircraft maintenance engineer before any installation.

![Proposed position on a representative wing with a camera mount and tether](renders/wing.jpg)

## Inside

![Top view with the battery tray, motion board, pneumatic lines and camera](renders/inside.jpg)

| Zone | Parts and access |
|---|---|
| Nose | Forward camera behind a flat pane. The probe passes below its cradle. Beside the camera is a **28 × 14 × 10 mm allowance** for a separate supply. The converter is still to be chosen. |
| Pressure deck | Holybro MS5525DSO, EchoUAS SDP33 and capped Adafruit BMP585. Disconnect and label hoses before lifting the deck. |
| Centre | TDK EV_ICM-45686 on its own removable bridge. The plug faces the controller. The ERDI LR1200E2 looks through the floor below the bridge. |
| Aft | Meshnology pouch on a padded tray with strap slots. Lift it to reach the Olimex ESP32-S3-DevKit-LiPo, battery monitor and power modules. The USB sockets face the tail for bench access with the case open. |
| Tail | mRo RM3100 on a shelf away from the camera supply. Check its reading with the switch, wiring, camera and mount in place. |
| Side pocket | The SHT41 reads temperature and relative humidity through slots in the side. Seal its wire passage and pocket rim separately from the electronics. |

![Separate lid, battery tray and motion bridge above the shell](renders/exploded.jpg)

The motion board and battery lift independently once disconnected. Connect the downward laser and pressure boards before lowering either bridge. Leave enough slack to unplug the modules. Route camera power and return together along the side, clear of pressure fittings and compass leads. Bring the controller and sensor leads up beside the boards. Confirm the cable paths with the real connectors before making retainers.

![Lower deck with both upper modules removed](renders/deck.jpg)

## Air

The forward probe feeds the two airspeed boards. Opposing flush taps join into one static feed for those boards and the barometer. Allow for **one split on the probe line and three static junctions** including the left and right join. The two smaller branches run to the SDP33. See the [hose fit samples](../pod-mk1b/Hoses.png). Confirm barb sizes, reducer lengths, bend radii, drainage and leak rates with a physical mock-up.

The front edge of the temperature vents is 94 mm behind the tap centres. Leave the skin ahead of them smooth. This spacing is a geometric choice. Test for pressure error with an independent reference. Both airspeed sensors can agree while sharing the same error.

## Laser window

The rangefinder faces down through a recessed pane with a nominal 2.5 mm thickness. Check optical alignment, reflections, clear aperture and sealing with the actual module. The camera pane also needs a field-of-view check for clipping, reflections and the probe in shot.

![Cross section of the two electronics levels, camera and downward rangefinder](renders/section.jpg)

## Power and wiring

![Three columns show pressure routing, controller connections and battery power](diagram.svg)

- Retain the [MK1-B battery circuit](../pod-mk1b/Battery-power.png) as the starting point. The rear toggle and fuse are in the pack lead. The INA228 QT monitors the shared battery path. The Olimex board handles bench charging. USB is for bench work only.
- One Adafruit 4654 MiniBoost serves the Holybro alone. The TPS22918 switches battery voltage to the laser. Keep the USB cutoffs and STWD100 watchdog on their small carrier boards.
- [RunCam specifies](https://runcam.com/products/runcam-thumb-2) 5 V only and up to 700 mA for the Thumb 2. The new branch would use a separate regulated 5 V converter on the monitored battery side with a disconnect for bench charging. The camera records to its own card.
- The sensor wiring starts from the [Olimex pin map](../breakout-build/README.md#the-s3-boards-fixed-pins). The [bench sketch](../../firmware/pod-mk1b/README.md) keeps laser power off. Logging, watchdog operation and the panel link still need work.

## The plan

1. Measure the modules, probe and cable exits. Mock up the decks, battery leads, tie points, power converter, seals and cable bend space. The graphics simplify component bodies and omit wiring.
2. Check battery protection, connector polarity, switch and fuse ratings, peak current, startup voltage, heat and runtime with the camera recording. Do not infer endurance from battery capacity alone.
3. Check pressure bias, sensor timing, magnetic interference, optical paths, water ingress and thermal behaviour against independent references.
4. Weigh the complete assembly and locate its centre of gravity. The current shell, mount, fasteners and retention system are unqualified. Resolve structural loads, vibration, independent retention, aircraft clearance and approvals before any flight plan.

## Files

The [assembly](MK2.step) contains the pod and component allowances. The wing and clamp are separate illustration geometry. Each plastic part has a STEP and STL file for fit review.

| Part | STEP | STL |
|---|---|---|
| Shell | [Shell](Pod-shell.step) | [Shell](Pod-shell.stl) |
| Lid | [Lid](Pod-lid.step) | [Lid](Pod-lid.stl) |
| Lower deck | [Deck](Pod-deck.step) | [Deck](Pod-deck.stl) |
| Battery tray | [Tray](Pod-battery_tray.step) | [Tray](Pod-battery_tray.stl) |
| Motion bridge | [Bridge](Pod-motion_bridge.step) | [Bridge](Pod-motion_bridge.stl) |

Run from the project root with CadQuery, trimesh, manifold3d and Blender. Use the output under `.build` for review before replacing the assembly, individual parts or pictures here.

```sh
python -B hardware/pod-mk2/mk2.py .build/flight-pods/mk2
python -B hardware/pod-mk2/check.py .build/flight-pods/mk2/parts
python -B hardware/pod-mk2/diagram.py
blender -b --factory-startup --python-exit-code 1 --python hardware/pod-mk2/render.py -- .build/flight-pods/mk2/parts .build/flight-pods/renders 54
```

The check covers 67 meshes including the aircraft stand-ins. Only the eyelet in the wing and the tether ends have intended overlaps. No other intersection exceeded 0.05 mm³. The removal check samples vertical travel every millimetre with the cover, wiring and hoses removed. These checks do not establish tolerances, cable fit, printability or flight safety.

These designs are licensed under the [CERN Open Hardware Licence, strongly reciprocal, version 2](../LICENSE).
