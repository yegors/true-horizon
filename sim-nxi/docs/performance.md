# DA40 NG performance: the simulator against the AFM

The simulator's DA40 NG is flown against the numbers in its flight manual (DA 40 NG AFM, Doc. #
6.01.15-E, section 5). This page has the figures: what the manual gives, what the simulator did
before this model (Before), and what it does now (Sim). `tests/performance.mjs` measures them on
the simulator core itself, without the page, and fails if a held figure leaves its tolerance:

    python sim-nxi/build.py                      # compiles .build/simcore.wasm
    node sim-nxi/tests/performance.mjs           # the tables below; exit 1 if a held figure is out
    node sim-nxi/tests/performance.mjs new.wasm --before old.wasm

Every case is ISA, calm air, 1310 kg (the mass the manual's tables use; the simulator flies at that
mass). A small pitch autopilot of the harness's own flies it through the servo inputs: altitude
hold for level flight, speed on the elevator for climbs and glides. So the numbers are the
aircraft's, not the GFC 700's.

`tests/takeoff.mjs` flies the aircraft in the page instead, over the real terrain and through the
pilot's yoke and power lever. It takes off from KBFI 14R: rotation at 59 KIAS, lift-off near 70,
then a climb at 72 KIAS. It checks for nose and tail strikes, the stall warning, the climb speed
and the climb rate. It then lands from a 3 degree path at 70 KIAS with flaps LDG, flaring by
hand, and checks for no crash, the touchdown sink rate and the attitude:

    node sim-nxi/tests/takeoff.mjs http://127.0.0.1:8001/g1000nxi-sim/

Tolerances held: cruise within 3 KTAS, climb within 10 %, stall within 2 KIAS, best glide speed
within 3 KIAS and glide ratio within 10 %.

## The model

The point mass is True Horizon's `FlightModel` (`firmware/panel/FlightModel.h`). The panel still
flies it on the profile fit (stall speed, best glide speed and ratio). The NXi simulator now gives
it the DA40 NG's own aerodynamics instead (`fitPolar` and the propeller's figures, set in
`core/SimCore.cpp` from `core/Airframe.h`):

- **A parabolic polar** for the clean aircraft: CD = 0.0292 + 0.0328 CL². The induced factor
  0.0328 is 1 / (pi e AR) with AR 10.2 and e = 0.95. The old fit had to make it 0.067 so that the
  windmilling best glide fell at 88 KIAS, which flattened the power-required curve. That is why
  the aircraft was slow at low power and could not hold 45 %.
- **A propeller of real size** (1.90 m, the MTV-6). Its thrust follows momentum theory: the
  slipstream's losses grow at low speed and high power. On top of that, the blades keep 77.6 % of
  the power, and up to 14.5 % less of it near a standstill, where they run stalled. The efficiency
  this gives is no longer a constant 0.9. At 92 %, sea level, it is 0.60 at 58 KTAS, 0.70 at 88 KTAS
  and 0.75 in cruise. Static thrust is about 3.4 kN. On its fine-pitch stop, slow on the ground,
  the RPM caps the thrust (a static thrust coefficient of 0.16). So the aircraft stands still at
  ground idle (710 RPM), creeps at 10 % load and taxis briskly at 20 %. [EST]
- **The windmilling propeller as its own drag.** With the engine stopped, the propeller takes
  about 21 kW from the air to turn the dead engine and gearbox. That power changes little across
  the gliding speeds, so the drag it makes falls as the speed rises. Its blades add a small drag of
  their own (0.0048 on the wing area). The engine's power takes this drag away as the load rises
  (none left above about 17 % load). This term puts the best glide at 88 KIAS with a ratio of 9.7,
  as the AFM says, without bending the polar the cruise figures need. [EST: the shape. The manual
  gives only the speed and the ratio, so the windmilling RPM shown, about 1000 at 88 KIAS, is our
  estimate.]
- **Flaps** add parasite drag: 50 % of the clean figure at T/O, from the take-off climb table, and
  187 % at LDG, from the go-around table. They also raise the maximum lift to the stall speeds.
- **The airspeed indicator's error** (AFM 5.3.1, and 5.3.5 at the stall) is now modelled. The
  aircraft flies on calibrated airspeed and the indicator reads that plus the error, which is up to
  3 kt near the stall. So 66 KIAS flaps-up is the AFM's 63 KCAS. Scenarios still start at the
  indicated speed they name.
- **On the wheels** the aircraft now follows a runway that falls away beneath it. Before, the
  FlightModel held its altitude while rolling. KBFI 14R drops about 2 ft in its first third, so
  the aircraft was left half a metre above the runway and taken to be airborne at about 60 KIAS,
  below flying speed. The nose then dropped and it struck the runway. The old model accelerated
  faster (a 303 m ground roll against the AFM's 397) and reached that point at a higher speed.
- **The stall warning** comes on about 6 KIAS above the stall in each configuration. [EST]

The fit was made to every figure at once: the cruise table (32 points), both climb tables at every
altitude, the go-around climb at sea level and the take-off ground roll. Shaft power is 125 kW at
100 % load, the FlightModel's figure; the AFM gives 123.5 kW, and the blade efficiency absorbs the
difference.

## Figures

The tables below are the output of `tests/performance.mjs`, unchanged.

### Level flight, KTAS (AFM 5.3.11)

| Condition | AFM | Before | Sim | Error, kt |
|---|---|---|---|---|
| 92 %, 2000 ft | 136 | 137 | 136 | -0.4 |
| 45 %, 2000 ft | 96 | cannot hold level | 97 | +0.6 |
| 92 %, 4000 ft | 138 | 140 | 138 | +0.0 |
| 75 %, 4000 ft | 127 | 124 | 127 | -0.2 |
| 60 %, 4000 ft | 114 | 106 | 115 | +0.6 |
| 45 %, 4000 ft | 97 | cannot hold level | 98 | +0.5 |
| 75 %, 8000 ft | 131 | 127 | 131 | +0.2 |
| 60 %, 8000 ft | 118 | 107 | 118 | +0.2 |
| 92 %, 12000 ft | 149 | 149 | 148 | -0.5 |
| 45 %, 12000 ft | 100 | cannot hold level | 100 | +0.3 |
| 92 %, 16000 ft | 154 | 154 | 154 | +0.1 |
| 60 %, 16000 ft | 126 | 105 | 125 | -0.5 |
| 50 %, 16000 ft | 111 | cannot hold level | 111 | -0.4 |

### Climb, ft/min (AFM 5.3.8, 5.3.9, 5.3.14)

| Condition | AFM | Before | Sim | Error |
|---|---|---|---|---|
| 88 KIAS cruise climb, flaps UP, 1000 ft | 648 | 763 | 662 | +2.2 % |
| 88 KIAS cruise climb, flaps UP, 4000 ft | 633 | 722 | 640 | +1.1 % |
| 88 KIAS cruise climb, flaps UP, 8000 ft | 609 | 667 | 608 | -0.1 % |
| 88 KIAS cruise climb, flaps UP, 12000 ft | 581 | 606 | 573 | -1.4 % |
| 88 KIAS cruise climb, flaps UP, 16000 ft | 561 | 540 | 533 | -5.0 % |
| 72 KIAS take-off climb, flaps T/O, 1000 ft | 621 | 802 | 602 | -3.0 % |
| 72 KIAS take-off climb, flaps T/O, 4000 ft | 597 | 761 | 582 | -2.5 % |
| 72 KIAS take-off climb, flaps T/O, 10000 ft | 533 | 678 | 537 | +0.8 % |
| 77 KIAS go-around, flaps LDG, MAX, 1000 ft | 382 | 785 | 383 | +0.4 % |
| 77 KIAS go-around, flaps LDG, MAX, 4000 ft (not held) | 364 | 724 | 339 | -6.8 % |
| 77 KIAS go-around, flaps LDG, MAX, 10000 ft (not held) | 315 | 530 | 201 | -36.2 % |

### Glide, engine stopped, propeller windmilling, flaps UP (AFM 3.1.2, 5.3.15)

| Condition | AFM | Before | Sim | Error |
|---|---|---|---|---|
| Best glide speed, KIAS (6000 ft) | 88 | 89 | 89 | +0.6 |
| Glide ratio at 88 KIAS, 2000 ft | 9.7 | 9.8 | 9.7 | -0.1 % |
| Glide ratio at 88 KIAS, 4000 ft | 9.7 | 9.8 | 9.8 | +1.0 % |
| Glide ratio at 88 KIAS, 8000 ft | 9.7 | 9.8 | 10.0 | +3.2 % |
| Glide ratio at 88 KIAS, 12000 ft | 9.7 | 9.9 | 10.2 | +5.5 % |

Glide ratio against speed at 6000 ft (before / sim): 75 KIAS 9.33 / 9.54, 80 KIAS 9.64 / 9.76, 85 KIAS 9.80 / 9.88, 88 KIAS 9.83 / 9.90, 92 KIAS 9.80 / 9.88, 96 KIAS 9.70 / 9.82, 100 KIAS 9.55 / 9.71, 110 KIAS 8.99 / 9.28.

At idle with the engine running: 80 KIAS 10.6, 88 KIAS 10.7, 96 KIAS 10.6. Windmilling RPM at 88 KIAS: 989.

### Stall, KIAS, power off (AFM 5.3.5)

| Condition | AFM | Before | Sim | Error, kt |
|---|---|---|---|---|
| Flaps UP, 0 deg bank | 66 | 65.7 | 66.0 | -0.0 |
| Flaps T/O, 0 deg bank | 62 | 62.7 | 61.7 | -0.3 |
| Flaps LDG, 0 deg bank | 60 | 59.6 | 59.9 | -0.1 |
| Flaps UP, 30 deg bank | 68 | 70.5 | 69.1 | +1.1 |
| Flaps UP, 45 deg bank | 74 | 77.9 | 75.2 | +1.2 |

Stall warning on at: flaps UP 0 deg 72, flaps T/O 0 deg 68, flaps LDG 0 deg 67, flaps UP 30 deg 78, flaps UP 45 deg 83 KIAS.

### Take-off and landing, m (AFM 5.3.7, 5.3.12; not held: they depend on the pilot)

| Condition | AFM | Before | Sim | Error |
|---|---|---|---|---|
| Take-off ground roll, 0 ft | 397 | 303 | 406 | +2.2 % |
| Take-off over 50 ft, 0 ft | 590 | 514 | 649 | +10.0 % |
| Take-off ground roll, 5000 ft | 519 | 360 | 505 | -2.7 % |
| Take-off over 50 ft, 5000 ft | 745 | 604 | 784 | +5.3 % |
| Take-off ground roll, 10000 ft | 729 | 436 | 645 | -11.5 % |
| Take-off over 50 ft, 10000 ft | 1000 | 723 | 969 | -3.1 % |
| Landing, 50 ft to touchdown (touching down at 64 KIAS), sea level | 332 | 234 | 197 | -40.6 % |
| Landing ground roll, full braking, sea level | 318 | 142 | 127 | -60.0 % |

### Fuel flow, US gal/h (AFM 5.3.2)

| Power | AFM | Sim |
|---|---|---|
| 92 % | 8.3 | 8.3 |
| 45 % | 4 | 4.0 |
| 75 % | 6.6 | 6.6 |
| 60 % | 5.1 | 5.1 |
| 50 % | 4.4 | 4.4 |

Every held figure is within its tolerance.

## Where it still differs, and why

- **Go-around at altitude.** The AFM's go-around rate falls only 19 % from sea level to 10,000 ft,
  while its take-off climb falls 15 %. Any fixed flap drag costs more climb as the true airspeed
  rises with altitude. So the manual's go-around table implies flap drag that shrinks with
  altitude, or more than 100 % power at 10,000 ft. The simulator matches the table at sea level and
  is 7 % low at 4,000 ft and 36 % low at 10,000 ft. These two rows are reported, not held.
- **Take-off and landing distances** depend on the pilot. The harness rotates at 67 KIAS and
  climbs at 72. It lands from 50 ft at 77 KIAS at idle, flares by its own law, touches down near
  64 KIAS and brakes fully. The manual's landing roll assumes ordinary braking, which takes about
  twice the distance. The take-off rows at 5,000 and 10,000 ft are flown from sea-level ground in
  thinner, colder air, so the engine gives its sea-level 100 %.
- **Glide ratio with altitude.** The windmilling drag is power over true airspeed, so it shrinks
  a little as the air thins. The ratio is 9.7 at 2,000 ft and 10.2 at 12,000 ft.
- **Idle power.** With the engine running at flight idle (2 % load), the propeller is driven, not
  driving, so the glide is flatter than with the engine stopped: about 10.7 at 88 KIAS. [EST]
- **Banked stalls** are 1 to 1.5 kt above the AFM's indicated figures. The AFM's own KCAS figures
  scale exactly as load factor predicts, and the simulator follows that scaling.
- **Fuel flow** is the AFM's table against load, as before. It is listed only to show it is
  unchanged.
