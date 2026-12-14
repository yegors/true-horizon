# Aircraft profile

**Status: Built: profiles for the DA40 NG and the Cessna 172S, and your own on the card** · Code: [AircraftData.h](../../firmware/panel/AircraftData.h) · [AircraftProfiles.h](../../firmware/panel/AircraftProfiles.h) · [PanelSettings.h](../../firmware/panel/PanelSettings.h) · [LandingDistance.h](../../firmware/panel/LandingDistance.h) · [ClimbPerformance.h](../../firmware/panel/ClimbPerformance.h)<br>
Checks: `RenderScreens` (the Aircraft page, choosing a profile, a card's profiles, the stored settings), `SimValidation` (the simulator flown from the DA40 NG's profile against its manual)

An aircraft profile holds the figures from the flight manual that the rest of the panel uses:

- The speed tape's arcs and marks, and the low speed and overspeed alerts.
- The flight director's FLC speeds, and the climb rate its terrain escape counts on.
- The approach category, which sets the minimums shown.
- The glide, and which runways are long enough at each field's elevation.
- The load limits, and the speed at which the aircraft counts as flying.
- The simulator's mass, wing and engine.

None of these are constants in the code. Every one comes from the profile flown.

Each profile is a text file. The firmware carries the common ones. Any other is a file on the SD card, in a format anyone can write ([Aircraft profiles](../guides/aircraft-profiles.md)): a new aircraft needs no new firmware.

## On the panel

**Settings → Aircraft.** The head names the profile flown. Under it are the strip of profiles, then four pages: **Speeds**, **Performance**, **Cruise** and **Airframe**. A figure you can change is a row: tap it and it opens, with what it does on the panel and its −, figure and + keys. Hold a key to run. The other rows are the file's, shown and not set.

| To | On the panel |
| --- | --- |
| Choose the aircraft | The strip: the firmware's profiles, then the card's, each with its call sign. Tap one. A card file the panel will not fly is listed in amber with its reason. A profile chosen from the card is kept whole on the panel, so it is flown from power-on without the card. [Aircraft profiles](../guides/aircraft-profiles.md) |
| Change a speed | **Speeds**. A tape down the left, coloured as the flight display's: the white arc from VS0 to VFE, the green from VS1 to VNO, the yellow to VNE and the red line at VNE. Beside it every speed is a row, fastest first, as the tape reads, each with a line to its place on the tape: VNE, VNO, VFE, VG, VY, VREF, VR, VS1, VS0. VREF's row gives the approach category it sets. The speeds stay in order: a change that would break it is refused. The file's own speeds are rows too, dimmer and not set: manoeuvring (VA, or VO where the manual gives that), VFE with take-off flaps, and VX with its value higher up |
| Change the glide, FLC or the runway needed | **Performance**: the glide ratio, the height to arrive over a field with, the FLC climb and descent speeds and the landing distance over 50 ft at sea level. The demonstrated crosswind, the ceiling and the unpaved allowance are shown, not set. Beside them, by altitude from sea level to 10,000 ft: the climb rate, the take-off distance to 50 ft and the landing distance over 50 ft, as the panel uses them |
| Read the cruise | **Cruise**: the manual's cruise table, a row a setting: altitude, power, true airspeed and fuel an hour, then the endurance and range of the usable fuel at each, to dry tanks with no reserve, no climb and no wind |
| Set the call sign | **Airframe → Call sign**: the whole row opens the keyboard. Each profile has its own call sign |
| Read the airframe | **Airframe**: type designator, engine, power, red line, propeller, fuel grade, take-off and landing mass, wing area, the load limits with flaps up and out, usable and total fuel, and the manual the figures are from |
| Go back to the file's figures | **Reset figures**, at the top right, tapped twice. It is dimmed when nothing has been changed |

Changes and the call sign are kept per profile, so switching aircraft and back keeps both. The file itself is never changed. A panel set up before profiles existed keeps its figures and call sign, as the DA40 NG's changes.

## The aircraft figures

None of the manuals the firmware's profiles come from is the current revision. Check every figure against the manual and supplements for your own aircraft. Each file gives the source of every figure, line by line: [DA40NG.txt](../../firmware/panel/aircraft/DA40NG.txt), [C172S.txt](../../firmware/panel/aircraft/C172S.txt), [PA28-181.txt](../../firmware/panel/aircraft/PA28-181.txt). Every figure was checked against its manual on 12 December 2026. Piper gives the Archer's performance as graphs, so its tables are readings of the graphs at the standard-temperature line, as good as a graph can be read.

| Figure | DA40 NG | Cessna 172S | Piper PA-28-181 Archer III |
| --- | --- | --- | --- |
| Source | AFM Doc. 6.01.15-E, Rev. 3 (1 July 2014) | POH as copied in Information Manuals 172SPHUS (Rev. 5, 2004) and 172SIMAUS (Rev. 3, 2006) | POH Report VB-2266 (2013), G1000 aircraft from serial 2843701 |
| Stall, landing flaps (VS0) | 60 kt, flaps LDG, 1,310 kg (5.3.5) | 40 kt, flaps FULL (fig. 5-3) | 45 kt, flaps 40° (3.3) |
| Stall, flaps up (VS1) | 66 kt | 48 kt | 50 kt |
| Flaps extended (VFE) | 98 kt, flaps LDG (2.2); 110 kt flaps T/O | 85 kt, flaps 10° to FULL (fig. 2-1); 110 kt with 10° | 102 kt, any flaps (2.3) |
| Top of the green (VNO) | 130 kt | 129 kt | 125 kt |
| Never exceed (VNE) | 172 kt | 163 kt | 154 kt |
| Manoeuvring | VO 113 kt at 1,310 kg; the manual gives no VA | VA 105 kt at 2,550 lb | VO 113 kt at 2,550 lb |
| Rotation (VR) | 67 kt, flaps T/O, 1,280 kg and above (4A.5.7) | 55 kt (section 4) | 60 kt, flaps up (4.5) |
| Best angle (VX) | Not in the manual | 62 kt; 67 kt at 10,000 ft | 64 kt (4.3) |
| Best rate (VY) | 72 kt, flaps T/O (4A.5.8) | 74 kt; 72 kt at 10,000 ft | 76 kt (4.3) |
| Approach (VREF) | 77 kt, flaps LDG, 1,280 kg (4A.5.12): category A | 65 kt, the middle of the manual's 60 to 70 with flaps FULL: category A | 66 kt, flaps 40° (4.3): category A |
| Best glide (VG) | 88 kt (3.1.2) | 68 kt (section 3) | 76 kt (3.3) |
| Glide ratio | 9.7 (3.6, 5.3.15) | 9.1, read from the glide chart (fig. 3-1) | 11.3, the glide chart's example (fig. 5-33), drawn at 2,250 lb |
| FLC climb, descent | 88 kt (cruise climb), 120 kt (ours) | 74 kt (VY, the climb table's speed), 110 kt (ours) | 87 kt (en-route climb), 110 kt (ours) |
| Landing distance over 50 ft, sea level | 2,150 ft: 650 m at 1,310 kg (5.3.12), rounded up | 1,350 ft: 1,335 ft short-field at 2,550 lb (fig. 5-11), rounded up | 1,450 ft: 1,410 ft read from fig. 5-35, rounded up |
| Take-off to 50 ft, sea level | 590 m (1,936 ft), flaps T/O, 1,310 kg (5.3.7) | 1,633 ft short-field, flaps 10° (fig. 5-5) | 1,610 ft short-field, flaps 25° (figs. 5-7, 5-11) |
| Climb table | 651 to 546 fpm, 0 to 16,400 ft, 88 kt, 92 % (5.3.9) | 728 to 221 fpm, 0 to 12,000 ft, 74 kt, full throttle (fig. 5-6) | 690 to 178 fpm, 0 to 12,000 ft, 76 kt, full throttle (fig. 5-15) |
| Cruise table | 8 rows, 60 and 75 %, 2,000 to 12,000 ft (5.3.11) | 8 rows, 51 to 73 %, 2,000 to 10,000 ft (fig. 5-8) | 8 rows, 55 to 75 %, 2,000 to 10,000 ft (figs. 5-20 to 5-20b) |
| Crosswind, demonstrated | 25 kt | 15 kt | 17 kt |
| Ceiling | 16,400 ft, maximum operating altitude | 14,000 ft, service ceiling | 14,085 ft, service ceiling |
| Load limits | +3.8 / −1.52 g; +2.0 g flaps out | +3.8 / −1.52 g; +3.0 g flaps out | +3.8 / −1.5 g |
| Take-off, landing mass | 1,310 kg (with MÄM 40-662), 1,216 kg | 2,550 lb, 2,550 lb | 2,550 lb, 2,550 lb |
| Fuel, usable of total | 28 of 30 US gal, Jet A | 53 of 56 US gal, 100LL | 48 of 50 US gal, 100LL |
| Engine red line, propeller | 2,300 rpm, constant speed | 2,700 rpm, fixed pitch | 2,700 rpm, fixed pitch |

Three figures come from no manual: the 1,000 ft glide arrival height (enough for a circuit or a straight-in), the FLC descent speeds, and the Archer's 45 % unpaved allowance, the panel's own when a file gives none. The Archer's wing area, 170 sq ft, is from the Archer II POH (VB-790): VB-2266 gives only the wing loading.

The DA40 NG's landing figures are the manual's at 1,310 kg. That is above its maximum landing mass of 1,216 kg (1,280 kg with MÄM 40-574), so the figures are on the long side.

**The limit load factors** colour the [load's pill](flight-display.md#reading-the-instruments): amber from 80 % of either, red at the limit. A profile that gives none takes +3.8 g and −1.52 g, the least CS 23.337 and 14 CFR 23.337 allow a normal-category aircraft. The panel does not know the flaps, so the limit with flaps out is shown, not used.

**The flying speed** is 90 % of the stall speed with landing flaps: 54 kt for the DA40 NG, 36 kt for the 172S, 40.5 kt for the Archer. Above it, with height under the aircraft, the panel takes the aircraft to be airborne ([Alerting](alerting.md)), and the terrain look-ahead looks ([Terrain awareness](terrain-awareness.md#terrain-alerts)). It is the slowest the aircraft flies, so a short-field lift-off is seen, and the 10 % allows for an airspeed that reads low near the stall.

**The climb the [flight director's terrain escape](guidance/README.md#escaping-the-ground-ahead) counts on** is the profile's climb table, in standard air, between its rows. A hot day climbs less. The escape turn's 30° of bank and the 150 ft it must clear by are ours, not from a manual.

**The simulator** flies the profile's mass, wing area, power and turbocharged altitude, with a polar fitted to its stall speeds and glide. The propeller is ours: it was fitted so that the DA40 NG's profile meets Diamond's published cruise and climb (`SimValidation`). A different aircraft flies with the same propeller, so its simulated climb and cruise are only approximate. Nothing the panel decides comes from the simulator.

## Landing distance

The panel never chooses a runway length of its own. Every figure is the flight manual's, and the manual's rule is that the runway must at least equal the landing distance over a 50 ft obstacle.

- **The distance** is **Landing distance** on **Settings → Aircraft → Performance**: the sea-level figure on a dry, paved, level runway with no wind, for the mass you fly.
- **Elevation.** The distance grows with the field's elevation as the profile's landing table does, row by row, to its last row. For the DA40 NG, the 2,150 ft at sea level becomes 2,330 ft at 5,000 ft. The page shows the figure every 2,000 ft.
- **Unpaved.** The DA40 NG's manual adds 30 % to the ground roll on short dry grass and at least 45 % on longer grass. The database says only paved or unpaved, so an unpaved runway, or one of unknown surface, takes the profile's share (`unpaved-roll`, 45 % unless the file says otherwise).
- **No figure, no offer.** The panel never picks a runway of unknown length, a field of unknown elevation, or a field above the table's last row.
- **Not applied.** The air is taken as standard and the field's elevation as its pressure altitude, so a hot day or a low altimeter setting needs more. Wind, a wet runway and slope are not known to the panel. The manual's factors for those are yours to add.
- **Changing Landing distance** scales the whole table, which holds for another mass of the same aircraft. Another aircraft has its own table in its profile.

## Approach category

The minimums shown are for the aircraft's approach category. The panel sets it from the approach speed (VREF) by the ICAO and FAA bands: A below 91 kt, B 91 to 120, C 121 to 140, D 141 to 165, E above. **Speeds** shows the category beside VREF. Set VREF from your own flight manual, at the maximum landing mass.

## On the phone

The phone receives the 14 figures in their fixed layout and the profile's name: its `name`, or its `short` if the name is over 19 characters ([Phone link](phone-link.md)). The app shows only the name.

## Gaps and ideas

- **Shown, not yet used.** The take-off table, VX and VY by altitude and the cruise table are in every profile now and shown, and nothing flies by them yet. They are there for what could: a take-off roll checked against the table as it happens, VX and VY on the tape for the altitude flown, endurance from the fuel on board and the burn measured.
- **No mass and balance.** The panel does not know the mass flown. The figures are the manual's at the mass each file says.
- **The flaps.** The panel cannot tell whether the flaps are out, so VFE and the limit load with flaps out are shown but never alerted on.

### Take-off performance

**Post-flight experiment.** Compare speed and acceleration against distance from the actual start of the roll, including intersection departures. Align GPS, longitudinal acceleration and airspeed with runway geometry. Match runs by mass, configuration, density altitude, wind, slope and surface where known. A distance to 50 ft in the manual cannot supply an acceleration curve.

Simulate a late start on the runway, reduced power, added rolling resistance and a biased airspeed reading. Compare with [engine sound and vibration](companion.md#engine-sound-and-vibration) and see which cases remain indistinguishable. Measure missed changes and false flags across comparable departures. [Airbus monitors acceleration](https://safetyfirst.airbus.com/takeoff-surveillance-monitoring-functions/?airbus-iframe=true&airbus-post=2108) on transport aircraft. Its thresholds do not transfer here. No take-off decision or live alert is proposed for this trial.

## Decisions

None recorded yet. [How to add one](../design/decisions.md)
