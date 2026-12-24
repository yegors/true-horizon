# Simulator

**Status: Built** · Code: [FlightModel.h](../../firmware/panel/FlightModel.h) · [SimSensors.h](../../firmware/panel/SimSensors.h) · [AirFeed.h](../../firmware/panel/AirFeed.h)<br>
Checks: `RenderScreens` taps every sensor fault's row; `Flights` flies each fault (`flt-`); `TerrainScenes` (by hand) flies it into terrain; `Flights` (by hand) flies it from runway to runway

The simulator flies a DA40 NG (or whatever **Settings → Aircraft** is set to) through the panel's own processing, so you can use every page without a sensor, a pod or an aircraft.

## Without any hardware

Build the panel for a web browser: the firmware's own screens compiled to WebAssembly, with sliders for every sensor and a set of preset situations. [Try the panel in a browser](../guides/getting-started.md#try-the-panel-in-a-browser) gives the steps, and [web/README.md](../../web/README.md) covers the build (`python web/build.py`) and the public showcase page.

On that page, **Source → Simulator** starts the simulator and **Put the aircraft in** offers the presets: level flight, a standard-rate turn, a steep 2 G turn, a climb, a descent, an overbank, nose high, nose low, a stall, a dive at the ground, and low and level. Several raise an alert, so they are a quick way to see and hear the alerts. The mouse is a finger on the touchscreen.

## On the panel

Open **MENU → Simulator**. The page shows only what can be done now, so it is one of two pages.

![The simulator's page while it flies: controls at the left, sensor faults at the right](../screens/simulator.png)

**While the cabin's sensors fly the display** it offers two ways to start, each one touch: **650 ft above the ground** or **5,000 ft above the ground**, over the terrain where the panel is. Either starts the simulator and shows the flight display. The panel always powers on with the cabin sensors.

**While the simulator flies the display** it has the controls at the left and the sensors' faults at the right:

- **Stop simulator**, in the head, gives the display back to the cabin's sensors.
- **Motion**: **Pause** and **Resume**. After it has met the ground this key is **Restart at 650 ft above the ground**.
- **Power**: **Idle**, **Cruise** (holds 100 KIAS level) or **Full**. Idle also brakes once it is on its wheels.
- **Start again**: over the terrain where it is, at **650 ft AGL** or **5,000 ft AGL**. **Move to** opens direct-to, where **Jump** moves it to a place.
- **Steering**: **Wings level** levels it. On the flight display, drag the outside view to bank and pitch; a tap there is the flight director's, as in the air. Where the cabin attitude sensor is working, **Finger** and **Tilt** are offered beside it: Tilt flies the simulator by tilting the panel, and the attitude the panel has when Tilt is chosen, or when **Wings level** is tapped, is wings level.
- **Sensor faults**: six tabs, by the sensor (**Attitude**, **GPS**, **Air**, **Speed**, **Laser**, **Pod**), and under the chosen tab one row a fault, the whole row its switch, amber while set. A tab is amber while any fault under it is set. **Clear all** is there while anything is changed and puts them back as the simulator starts. **Link holes**, the gaps of a real radio link, are on from the start. [What each does](#faults).

It starts at Toronto Pearson. To move it, open the direct-to page, select a place or typed coordinates and tap **Jump**, at the top of its card, marked **SIM** beneath and drawn in ice on dark glass as the **SIM** chip is, as only the simulator has it: the simulator moves there at the same height above the ground, wings level, on the same heading. **Near**, beside it, starts 1.5 to 4.8 NM from an airport, 1,500 ft above the field at the trim speed and headed for it, or, where the ground within 1 NM of the spot rises higher than that, 1,000 ft above its highest point. Each tap picks a new spot. A start in the air is given a take-off for the clock's **T/O** row, as the panel did not see one ([Flight display](flight-display.md#reading-the-instruments)). Either is a new start: an approach being flown and a declared glide end and the flight director goes off. After **Near** the panel flies direct to the airport from the spot started at; after **Jump** there is no leg. Away from an airport it holds still for a moment while the terrain under it is read. Over USB serial, `M` selects the simulator, `L` the cabin sensors, and `O<latitude>,<longitude>,<feet>,<true heading>` starts it anywhere.

## How it flies

The simulator flies over the terrain on the card, so its altitude and its height above the ground are both true. In the standard atmosphere the altimeter reads true with 29.92 set. Its sea-level pressure (`seaLevelPa` in [FlightModel.h](../../firmware/panel/FlightModel.h)) is standard; the desktop scenes change it to fly a wrong altimeter setting. Its wing comes from the aircraft profile: it stalls at the profile's stall speed and glides at its best-glide speed and ratio. The angle of attack is taken in the wing's own plane: banked, the nose sits over the path along the tilted lift, so only cos(bank) of the angle shows as pitch over the path, and upside down the nose over the path is a negative angle. A steep turn stalls at the pitch a real one does, and a spiral pulled tight stalls. Flaps (`flaps`: half for take-off, full for landing) lower the stall to the profile's V<sub>S0</sub> with full flap, lower the nose for a speed and add drag; the flights' pilot sets them as the manual does. It flies in a 10 kt wind from 250° with light turbulence: gusts along the path and up and down, so the airspeed wanders and the ride bumps. Gusts can also blow across the path, so the track wanders, and rock the wings and the nose (`roughness`, off by default: about 1.4° of bank in light turbulence, 4° in moderate), and the air mass can rise or sink over an area (`rise`: a thermal, a downdraft, a wave). A change of wind (`shiftWind`) is a shear: the speed over the ground holds for that moment and the airspeed takes the change.

Touch down gently, with the wings level and the nose up, and it lands and rolls. On the ground the wheels ride the terrain's steps, so a roll over a store's uneven runway is not a touchdown each time the ground falls away. At idle it brakes, and with power it takes off again. Anything harder, or flying into the ground, stops it with **GROUND CONTACT**. The way on is under the banner: **RESTART AT 650 FT** puts it back in the air where it was. The menu still opens under it, for the **Simulator** page's other starts, unlike under any other warning, as there is nothing left to fly.

Its sensors report as the real ones do, with their noise, biases, GPS latency and the pod link's dropouts, and go through the same processing as the cabin's: the attitude is worked out from the simulated gyro and accelerometer, the altitude from the simulated static ports, the position from simulated GPS fixes. What the display does in the simulator is what it would do in the air. Changing between the cabin sensors and the simulator starts the wind, the position and the altitude again, as at power-on.

## Faults

**Sensor faults**, on the simulator's page, sets a fault on a simulated sensor in flight. The fault is the sensor's: what it sends is wrong, late or missing, and the panel's own processing makes of it what it would in the air. Nothing is set on the display. The same list is the [showcase](../../web/README.md)'s **Faults** tab, read from the panel itself. Under the list, **On the panel** opens the panel's own page for the chosen group: the flight display, the group's sensor in **Settings → Systems** (the Sensor pod page for the pod's), or the simulator's page with that group's tab open, where a touch on the panel sets the same fault. While the simulator flies, **Settings → Systems** and **Sensor pod** show its pod, so a fault is seen there as it is set. The phone can set any fault by its number; its status has a bit for the first 16 only, and the app has no list of them, so the field is left as it is until it has: widening it changes the phone link's version for nothing that reads it.

The faults are under six tabs, by the sensor each is set on. A tab is amber while one of its faults is set. The three that restart a sensor or the pod switch themselves off when it is back. Each fault but the link's holes, which every flight flies with, has a flight of its own in the desktop checks (`flt-`, [Faults.h](../../tests/flights/Faults.h)): level at 100 kt, a 90° turn, a climb of 1,000 ft at 84 kt, then the fault taken away, flown by the truth so a wrong display cannot fly the aircraft. The flight asks for the alert or the flag within a time, that nothing false is said, and that the display is right again after; the [truth monitors](#truth-monitors) run throughout. The times below are those the flights ask for.

**The pod is an [MK1-B](../../hardware/breakout-build/README.md#pod).** MK1 is retired. MK1-B has one pitot and one static line: the pitot's goes through a water trap to both airspeed sensors (an MS5525DSO and an SDP33), the static line's to their low ports and to the BMP585. It runs from a cell, with a power monitor and a switch for the laser. MK1-B's firmware reads none of its sensors yet, so its part of this is the simulator's pod running the pod's own rules ([PodAir.h](../../firmware/libraries/PodLink/src/PodAir.h), [Sensors](sensors.md#airspeed)): a design checked on the desktop, not a measurement. The panel does not read MK1-B's motion sensor or its compass, so no fault is offered for them. The first airspeed sensor's steps and noise are still the MK1 sensor's as measured on the bench.

| Fault | What the sensor does | What the panel does |
| --- | --- | --- |
| **Attitude** | | The pod's attitude is the one drawn, so a fault of the panel's sensor shows as its backup gone. What it does as the only source, on a pod with no gyro, is in the second line |
| Panel attitude sensor: goes silent | No reports | **NO ATT BACKUP** within 7 s, the horizon untouched. Alone: amber **ATTITUDE** in 0.5 s, **ATTITUDE FAIL** within 3 s. Back within 4 s of the sensor |
| Panel attitude sensor: repeats itself | The same figures in every report | **NO ATT BACKUP** within 8 s. Alone: found in 1 s and treated as silent, **ATTITUDE FAIL** within 4 s |
| Panel gyro: reads zero | No rotation reported | **NO ATT BACKUP** in the next turn. Alone: right while level. **ATT DISAGREE** within 15 s of a turn (6 s as flown). The pitch lags a climb by 8 s, unflagged |
| Panel gyro roll axis: sticks | One axis holds its last rate | As above |
| Panel gyro: pitch drifts | A pitch rate that grows to 4° a second | **NO ATT BACKUP** within 20 s. Alone: the horizon is withdrawn within 14 s and **ATTITUDE FAIL** said within 15, the pitch up to 13° out before that. No **PITCH DOWN** or **STALL** |
| Panel attitude sensor: restarts | Silent for 0.3 s | No alert; the attitude found afresh |
| Panel compass: turned 20 degrees | A steady error, reported as good | Nothing, while the pod's is in use. Alone: unflagged until a turn; then the **HDG DISAGREE** chip, within 100 s here |
| **GPS** | | |
| GPS receiver: goes silent | No messages | **GPS LOST** within 4 s; dead reckoning; **TERRAIN N/A** |
| GPS jamming | No fix, interference reported | **GPS INTERFERENCE** within 4 s |
| GPS spoofing | Interference reported, the position led away at 40 kt | **GPS INTERFERENCE** within 4 s. The position is still used |
| GPS receiver: restarts | Silent 1 s, no fix for 8 s | **GPS LOST**; the fix used when it is back |
| GPS fix: 2D | Four satellites, no height | **TERRAIN N/A** within 12 s; the position kept |
| GPS position: led away | 40 kt off, its velocity with it, no flag | Nothing: one receiver cannot tell. When it ends, the step back is a jump: **GPS LOST** for 5 s |
| GPS position: jumps 2 NM | A step, then steady there | **GPS LOST** at the jump, for 5 s; then the new place is taken. Again at the jump back |
| GPS position: repeats itself | One position, new times | **GPS LOST** within 3 s; dead reckoning until it moves |
| GPS height: reads 400 ft high | Stated as good | **TERRAIN N/A** within 12 s, by the altimeter |
| **Air** | | |
| Cabin static: sensor fails | Silent | Nothing shown: it is the pod's check, and the check is gone |
| Cabin static: repeats itself | One pressure | **ALT DISAGREE** in the climb; the tape stays on the pod |
| Cabin static: drifts | 4 Pa a second, to 500 Pa | **ALT DISAGREE** within 80 s |
| Static line: blocks | The BMP585 and both airspeed sensors' low ports keep its pressure | **ALT DISAGREE**, the cabin sensor on the tape; the airspeed falls away in the climb and **IAS DISAGREE** says so, then **AIRSPEED FAIL** when the tape has none |
| BMP585 static: goes silent | No pressure, the pod alive | The cabin sensor stands in within 4 s, **CABIN STATIC** |
| BMP585 static: drifts | 5 Pa a second, to 300 Pa | The tape up to 90 ft out, then **ALT DISAGREE** within 60 s |
| SHT41 outside air: goes silent | No temperature | A stand-in temperature within 5 s, marked |
| SHT41 outside air: reads 20 °C warm | At once, as a wet or failed sensor | Doubted after 3 s against the pod's box, which stands in, corrected: **OAT POD BOX**. Wrong for those 3 s, right from then. A change of a degree a minute is learned instead, and not found |
| **Speed** | | |
| Pitot: ices over | The pressure decays to nothing | **IAS DISAGREE** within 30 s |
| Pitot: leaks | A fifth of the pressure lost, at both sensors | Nothing: 10 kt is within what the wind could be |
| Pitot: blocked with its drain | The pressure kept, read against the static of the climb | **IAS DISAGREE** in the climb |
| MS5525 airspeed: repeats itself | One reading | The pod takes it for silent after 5 s: **INOP** on the tape within 8 s past 93 kt and **AIRSPEED FAIL** within 10; the SDP33's airspeed under 93 kt |
| MS5525 airspeed: goes silent | No answer (the part, or its 5 V supply) | As above: **INOP** within 3 s, **AIRSPEED FAIL** within 5, "No airspeed · no stall warning" |
| MS5525 airspeed: zero 100 Pa out | Reads 25 kt at rest, 3 kt high at 100 | Nothing at 100 kt or in the climb. Slowed under 73 kt the two sensors are apart: **INOP** on the tape and **AIRSPEED FAIL**, "Airspeed sensors disagree · no stall warning", until they agree for 5 s. At rest the pod finds the zero against the SDP33 |
| SDP33 airspeed: goes silent | No answer | Nothing shown: the first sensor alone |
| SDP33 airspeed: reads a quarter low | A leak in its own leg | In its range the two are apart: **INOP** on the tape and **AIRSPEED FAIL**, until they agree for 5 s |
| **Laser** | | |
| Laser: stops sending | Silent | GPS height in the AGL box, amber, within 5 s |
| Laser: no echo | Sends, nothing back | As above |
| Laser: repeats one range | One range in new shots | Level, it is the height, and nothing can tell. Once the pressure altitude has been 60 ft away for a second it is taken for failed: GPS height, amber |
| Laser: false close return | Every shot back from 0.4 m | Not believed: GPS height, amber, within 2 s; never on the ground |
| **Pod** | | |
| Pod link: no replies | The radio link down | **POD LOST** within 5 s; cabin static stands in |
| Link holes | A weak link's dropouts. On by default, and in every flight | Nothing shown |
| Pod: restarts | A brownout: back after 3 s as a new session | Airspeed gone within 4 s and back with the pod; **POD LOST** if it is slow |
| Pod sensor bus: sticks | Every sensor on it silent; the laser switched off with no cell voltage read | **INOP** on the tape, cabin static and a stand-in temperature within 5 s; **AIRSPEED FAIL** within 7 |
| Pod gyro: goes silent | No attitude in the pod's frames | The panel's sensor at once, with never a moment without a horizon; **PANEL ATT** within 7 s. The pod's again within 10 s of its return |
| Pod gyro: repeats itself | The same reading | As above, within 8 s |
| Pod gyro: roll drifts | A roll rate that is not there | Apart from the panel's; GPS says which; the panel's within 20 s, **PANEL ATT**. The bank wrong until then |
| Pod compass: goes silent | No field | The panel's, **PANEL COMPASS** within 7 s |
| Pod compass: turned 20 degrees | A steady error | Unflagged until a turn, then the panel's, **PANEL COMPASS** |
| Pod cell monitor: goes silent | No voltage read | The pod switches its laser off, as its rule is with no reading: GPS height, amber, within 5 s. **Pod battery** in Systems says **No data** |
| Pod cell: runs down | 0.02 V a second | **POD BATTERY** under 3.6 V, within 18 s; the laser goes out at 3.5 V; **POD LOST** at 3.3 V |

**What the flights found.** Six faults had the panel show or say something wrong, and each is fixed with its rule on the [sensors](sensors.md) page: a sensor repeating itself kept a still horizon; a drifting gyro tumbled the horizon and said **PITCH DOWN** and **STALL** of level flight; an attitude carried across a silence came back 7° out; a position that jumped or stood still was followed without a word; a false laser return put the aircraft on the ground at 100 kt; and an iced pitot had **HDG DISAGREE** blame a good compass. Four more had nothing wrong shown and nothing said where something should be, and each now has its rule too: an airspeed lost with the pod alive (**AIRSPEED FAIL**), a pod's cell running down (**POD BATTERY**, with the cell's voltage sent over version 7 of the pod's link), a laser repeating one range through a climb, and an outside air sensor reading 20 °C warm.

**What nothing finds**, and why, with what would:

| Fault | Why not | What would find it |
| --- | --- | --- |
| A GPS position led away smoothly, its velocity with it | One receiver's reports are consistent with themselves | A second position source. The receiver's own spoofing report is said when it comes (**GPS INTERFERENCE**); the position is still used |
| A pitot 10 kt low | The check is against GPS and a wind that is itself learned from the airspeed: 10 kt is a wind | A second pitot. MK1-B's two sensors share one, so they agree on it |
| A compass 20° out with good quality reported | Against the GPS track it is a crosswind until a turn | A turn: **HDG DISAGREE** within 100 s of flying one |
| The only gyro reading zero, or one axis stuck, in level flight | The accelerometer alone gives a level attitude right; nothing is wrong to see | A turn: **ATT DISAGREE** within 15 s. In a climb the pitch lags by 8 s, unflagged. A check of the gyro for reports that do not change needs the real sensor's noise measured first: a quiet gyro in smooth air must not be taken for a dead one |
| A stuck laser in level flight | Its range is the height | A climb or descent of 60 ft at flying speed, however slow |
| A false laser return that GPS cannot tell from the ground: within 600 ft and twice its own height of what GPS gives, as low on final; or one steadily wrong, from a fouled window or a tilted mount | GPS height over the terrain is rough by tens of feet and blind to what stands on the ground | A second height source. One close return is shown in amber and needs a second shot to stand |
| A drift of the outside air sensor of a degree a minute, or of a static sensor slower than the two static sensors' difference is learned | Each offset is learned over a minute so that a real difference is not an alarm. The faster drifts in the table above are found | Nothing short of a reference that does not drift |
| The first airspeed sensor's zero moving in flight | It is found against the second only at rest | Under 73 kt, with the two 100 Pa apart: **INOP** and **AIRSPEED FAIL**. Following the zero in flight is for the parts' measured drift to decide |
| A check gone silent: the cabin's pressure sensor, or the SDP33 | Each is the check, not the source: the tape is right | **Settings → Systems** shows it amber. The flight display does not say a check is gone |
| A pitot fault with no GPS fix, or before the wind is known | **IAS DISAGREE** is judged against GPS and the wind | A fix and a turn or two |

**Two at once.** Any faults can be set together. Both attitude sources silent: **ATTITUDE FAIL** and the **GPS TURN** bar, back to a horizon with the first of them. The panel's gyro found to be reading zero and then the pod's gone: no horizon, not the one that was doubted. Both and the GPS: no bar either. The pod's gyro drifting with no GPS: **ATT DISAGREE**, "Pod and panel differ". Each has a flight (`flt-att-both`, `flt-att-doubted`, `flt-att-gps`, `flt-att-differ`).

The simulated pod runs the real pod's own filter on a simulated ICM-45686 and RM3100. Their noise and drift are ours, not measured: no MK1-B sensor has been wired.

With two airspeed sensors apart the pod answers with neither, and the stall alerts have no airspeed (`flt-ms5525-zero` flies 40 s at the stall speed so). That is now said. Whether the pod should instead follow the first sensor's zero in flight is for the parts to say once they are measured.

Four of them, the panel before its fix at the left and after it at the right, in the fault's own flight. All are simulated.

![The attitude sensor repeating itself in a climb: a level horizon before, the amber ATTITUDE banner after](../screens/faults/attitude-repeats.png)

*The attitude sensor repeats itself, 130 s in, climbing at 600 ft a minute: a horizon that says level, and the banner that replaces it.*

![A gyro whose pitch drifts: STALL over a horizon 56 degrees nose up before, ATTITUDE FAIL after](../screens/faults/gyro-drift.png)

*The gyro's pitch drifts. Before, the pitch reads 56° nose up and **STALL** is said in a steady climb at 85 kt; after, the attitude is withdrawn while the error is still small.*

![The GPS repeating one position: the map position followed with a false HDG DISAGREE before, dead reckoning marked DR after](../screens/faults/gps-position-repeats.png)

*The GPS repeats one position for 130 s. Before, it is followed as a fix and the compass is blamed; after, the position is dead reckoned and marked so.*

![A false laser return at 1,050 ft: AGL 1 ft from the laser before, GPS height in amber after](../screens/faults/laser-false-return.png)

*The laser answers from 0.4 m at 1,050 ft above the ground: **1 FT** from the laser, and the GPS height that stands in for it.*

![The simulator's faults, the GPS tab chosen and one fault set](../screens/simulator-faults.png)

![The showcase's panel on its own Simulator page, opened from the Faults tab, with a laser fault set by a touch on the panel](../screens/faults/showcase-on-the-panel.png)

*The showcase, the app's pane left out. **Simulator page**, under **On the panel**, opened the panel's own page at the Laser tab; the fault was set by a touch on the panel, and the key in the list beside it lit with it.*

![The showcase's panel on Settings, Systems, showing the simulated MK1-B pod's airspeed sensors with a fault set](../screens/faults/showcase-systems.png)

*The same, on **Systems**: the simulator's MK1-B pod, with the SDP33 reading a quarter low. At 119 kt that is past its range, and the first sensor answers alone.*

| | |
| --- | --- |
| ![AIRSPEED FAIL, with its line: no airspeed, no stall warning](../screens/faults/alert-airspeed-fail.png) | ![POD BATTERY, with its line: pod cell low, the laser stops before the pod](../screens/faults/alert-pod-battery.png) |
| `flt-ms5525-silent`: the pod answers and has no airspeed. | `flt-pod-cell`: the pod's cell under 3.6 V, said before the laser goes. |

## Real air and real sensors

Beyond the default, `SimRealism` (`simSensors.real`, all off by default) gives an installation's sensors as the hardware gives them. Over water the laser answers only within a few degrees of straight down, always, by the terrain store's water bit. The values are ours, guessed from the parts' datasheets and from what light aircraft are known to do, not measured in this aircraft. Each one goes through the panel's own path: the BNO085's reports, the UBX frames and the pod's replies.

| Knob | What it does | Fuzz range |
| --- | --- | --- |
| `vibration`, `gyroVibration` | Engine shake on the accelerometer (m/s²) and the gyro (rad/s), a third at idle and all at full power. | 0.3–1, 0.003–0.012 |
| `gyroWander` | The gyro's bias walks beyond the BNO085's own calibration (rad/s per root second). | 0–1e-4 |
| `deviation`, `deviationFixed` | Magnetic deviation once round the compass, and a fixed part (degrees). | 0–5, ±3 |
| `gpsDropped`, `gpsJitterMs` | GPS frames that never arrive; up to this much later than the usual 70 ms. | 0–3 %, 0–80 ms |
| `noSbas` | Without SBAS: the position wanders twice as far, the height three times. | 30 % of days |
| `staticShare`, `staticPerAlpha` | The pod's static port reads low by a share of the dynamic pressure, more with angle of attack. | −0.01–0.02, 0–0.6 |

**Measured.** The panel's blackbox, recorded on the bench (four sessions, 2026-12-06, the panel still or turned by hand, the pod beside it), gives what the parts do at rest. The simulator takes the compass's and the pitot's from it, where it had guessed; the rest it already matched or exceeded.

| Sensor | At rest on the bench | The simulator |
| --- | --- | --- |
| Accelerometer | 0.016–0.019 m/s² RMS each axis | 0.04 m/s², and the engine's shake on top |
| Gyro (calibrated) | 0: the BNO085 reports none at rest | 0.002 rad/s |
| Compass | 0.55–0.71 µT RMS each axis | 0.65 µT (was 0.3) |
| Pitot counts | steps of 6 counts (6.3 Pa), 3.6 counts RMS: only 8070, 8076, 8082 and 8088 were ever read | the same (was 1 count, 0.8 RMS) |
| Cabin static (BMP580) | 0.011–0.03 hPa RMS, one record a second | 0.006 hPa at 10 Hz |
| Pod static (BMP585) | 1.1–3 Pa RMS, one record a second | 2 Pa at 10 Hz |
| GPS | 5 Hz, 190–250 ms apart; indoors 3 to 11 satellites, 1.7–16 m | 5 Hz; `gpsJitterMs` in the fuzz |
| Pod link | replies 0–1 s apart, two floors from a weak link: the airspeed then lost 36 times in 157 s | `Link holes`, on by default |
| Display | 16–20 frames a second recorded (ATT and IMU are written once a frame, not at 25 Hz) | 42 |

`tests/flights/Realism.h` flies the panel in such days. `ENV=<seed>` flies any flight in one day, seeded and the same each time: a wind of 0 to 25 kt from anywhere, light to moderate turbulence (at least what the wind stirs, more below 500 ft), a day −15 to +25 °C off standard, an altimeter 30 ft out, thermals on 30 % of days, and the sensors above. `FUZZ=<days>` flies a set of normal flights (or `FUZZSET=abnormal`) in that many days, in parallel, against each in the default air, and prints a row for each flight and day that differs: a new caution or warning, one that came back within 5 s, a landing not made, an own check failed, bars and tapes shaking, the attitude off the truth. The `rl-` flights fly the cases one at a time: the worst sensors on a departure (`rl-vibration`), the lake under the laser (`rl-water`), and a shear in the climb (`rl-shear`). Two are open, flown only with `REALISM=1`: thermals in a circuit (`rl-thermals`) and a gusty crosswind final with the worst sensors (`rl-gusty-final`), where the attitude shown is 3 to 4° off and gives an unexplained **PITCH LOW** or **STALL**. The fuzz counts such onsets: each speed or attitude alert's condition is checked against the truth as it starts, and one the truth does not bear out is printed as unexplained.

```
FUZZ=12 [FUZZFROM=<first day>] [FUZZSET=normal|abnormal] [FUZZONLY=<flight>,...] [FUZZJOBS=16] [FUZZDIR=.build/fuzz] .build/Flights <store> - - only=fuzz
ENV=<seed> [ENV_GUST=<m/s>] [ENV_THERMALS=0] [ENV_SENSORS=0] [ENV_ROUGH=<share>] .build/Flights <store> <pictures> - only=<flight>
```

## Flown end to end

`tests/Flights.cpp` flies the simulator through the panel's whole loop, over the full terrain store, with a pilot who flies by what the panel shows: the flight director's bars when it is on, the heading and altitude by hand when it is off, a warning answered as the manual says after a second and a half, and, below the minimums, the runway by eye to a flare and a landing. Each flight is a situation a pilot meets around a change of phase: take-offs at sea level and from mountain fields, go-arounds, approaches from every way in and the missed approach, a plan of legs, ridges and a pass, airspace, sensors failing on a final, a wrong altimeter setting, an engine failure in the mountains, upsets, and the pages beside the flight display used by touch as a pilot uses them in the air: a warning with each page open, the map and its profile from line-up to roll-out, an engine-out glide declared and ended, the altimeter setting from a page's alert, the volume turned off, a jump mid-approach and the blackbox read back. The flights are in `tests/flights/`: `Departures.h`, `Arrivals.h`, `Enroute.h`, `Abnormal.h`, `Systems.h`, `Standards.h`, which flies each caution met in the open sky (bank, pitch, an altitude drift, GPS lost in cruise) to its banner, line and voice, and `Cytz.h`, the first flights from Billy Bishop: both departures, circuits, a crosswind landing, a go-around, the lakeshore under Pearson's terminal area, a trip to Oshawa, the CN Tower too low and an engine lost mid-lake. Toronto's airspace for them is in `tests/data/toronto`, built by `tools/airspace.py` from the FAA's Class and Special Use Airspace for 42.6° to 44.6° N, 81.5° to 77.5° W, which covers southern Ontario. `TRACE=<s>` prints a line every so many seconds: the director, the leg, the speeds and the look-ahead's seconds to its caution, warning and climb-out, its least clearance and its phase. Every flight holds each alert it shows to its row of the alert table: a caution or an advisory up half a second without its line fails the flight ([Alerting](alerting.md#the-rules-every-alert-follows)).

The upsets (`tests/flights/Upsets.h`, `ups-` flights) put the aircraft into an unusual attitude or the edge of the envelope in each phase: nose high in cruise and after take-off, a spiral, inverted, knife-edge, a vertical dive, stalls power on and off, a stalled base-to-final turn, a secondary stall, a steep turn bleeding speed, an overspeed, a spiral over the mountains, and a spiral with the director on. Then a second pilot recovers, who does only what the panel says, a second after it says it: a warning's instruction, a caution's meaning, wings level and the nose on the horizon when nothing is said. That pilot moves the controls at a pilot's rates and pulls to the buffet, never through it (the nose no more than 9° over the path, in the wing's plane). Each flight prints what was told, in order, and the worst of the upset: bank, pitch, speed, g, height lost, stalls in the recovery.

Every change the pilot would notice is written to a timeline as it happens, with the truth beside it: each alert and its explanation line, each phrase said, the director's modes and escapes, the approach's calls, the air-ground state and the terrain phase. It is printed, and written as a table for each flight (`<picture folder>/timeline/<flight>.tsv`), so two runs can be set side by side. The first frame of each alert and the moments each flight names are saved as pictures. Each flight checks what a right panel does, and fails otherwise.

On top of each flight's own checks, monitors look at every frame of every flight for what no flight may show: a number gone wrong drawn anywhere (`nan`, `inf`, an integer's end), an alert gone and back within 3 s, a warning while stopped on the ground, the alert's banner over the flight path marker, a phrase said with no alert up, the director's bars out of their limits, **HDG DISAGREE** with the simulator's compass and GPS both right. A flight that means one, as the secondary stall means **STALL** twice, says so with `allow("flicker STALL")`; the list is at the head of the monitors in `tests/Flights.cpp`.

```
tools/flights.sh [only=<name>,<name>]          # fly them all: .build/flights (log, timelines, pictures), PNGs in .build/flights-png
tools/flights.sh diff [<rev>] [only=...]       # and as they were at <rev> (HEAD by default): what a change did
tools/flights.sh summary                       # the last run's alerts, short alerts and failures
```

or by hand:

```
g++ -std=c++17 -O1 -I tests/host -I firmware/libraries/PodLink/src -o .build/Flights tests/Flights.cpp
.build/Flights <folder holding terrain/ | region file> [<picture folder> | -] [<folder holding approach/> | -]
               [only=<name>,<name>] [jobs=<n>] [timeline=<folder>] [list]
python tools/screens.py <picture folder> <png folder>
python tools/flightdiff.py <run before> <run after>     # a run: a picture folder with timelines, or a log
```

The flights fly at once, one for each core (`jobs=` for fewer), each in a process of its own, as after a power-on, so a flight passes or fails the same alone or in the set; each one's output is held and printed whole, in order, with a line of what it cost (`PROFILE`: seconds flown, seconds taken, frames). The costliest start first, by what each took last time (`costs=<file>`, which `tools/flights.sh` keeps). On 32 cores the 108 flights take 31 s; one after another, 290 s.

`tools/flightdiff.py` shows what a change does to the flying, flight by flight: alerts raised or gone, phrases said or not, the director's modes, the terrain phase, the approach's calls, the wheels, crashes and failed checks, and each that moved by more than 2 s (`--moved`); `--detail` compares the explanation lines too, their figures left out. Then the totals: alerts by level, phrases, failures, and short alerts, each one gone within a second with nothing higher taking over, the nuisance a pilot learns to ignore. Given one run, it lists those.

A flight can be written as a few lines of text instead of C++, to try a situation or keep one a pilot met: where it starts, the wind, the take-off, a heading and altitude by hand, a direct-to, the director, an approach and the landing, a sensor or the engine failed, how long to fly or until what, pictures, and what to expect. `tests/flights/Scenarios.h` lists the commands; `tests/scenarios/` holds examples, which `tests/run.sh` flies.

```
start runway KBFI 14R
wind 200 12
takeoff
direct KPAE
director 3000
approach KPAE "ILS Z RWY 16R" "Vectors to final"
fly 1500 until final
fail gps
fly 30
expect alert GPS LOST
expect no warning
```

`.build/Flights <store or region> <picture folder> - scenario=<file>,<file>` flies them, all at once and with the monitors, as the others.

CI has no full terrain store. `tests/run.sh` flies the 56 flights the showcase's Seattle region holds, over that region (`web/data/terrain.bin`, 2 MB, as `web/refresh/region.py` cuts it; `web/Region.h` reads it for both): from every group, in about 30 s on four cores. Three of them are flown again one after another, and their timelines must be the pool's to the byte: a flight that read the real clock, or anything another flight left, would go otherwise alone than beside the others.

**Continuous integration (CI).** The [GitHub Actions workflow](../guides/testing.md#repository-checks) compares the Seattle flights with the first parent of the tested commit. Extended checks fly repeatable random conditions. Repeat a day with `ENV=<day>`. For private recordings see [replay](blackbox.md#replay).

Some of what the flights showed, each now checked by the flight that found it:

| | |
| --- | --- |
| ![Lined up on Boeing Field 14R](../screens/flights/dep-bfi-lined-up.png) | ![DON'T SINK after a go-around, under the flight path marker](../screens/flights/dep-goaround-dont-sink.png) |
| `dep-bfi`: lined up, the runway ahead is drawn. The eye was below its surveyed height. | `dep-goaround`: **DON'T SINK** after a go-around, below the flight path marker it is flown by, not over it. |
| ![GLIDEPATH low on the Paine ILS](../screens/flights/pae-low-slow-glidepath.png) | ![The flare at Paine, no missed approach](../screens/flights/pae-ils-cvv-flare.png) |
| `pae-low-slow`: **GLIDEPATH**, and the director levels to meet the path rather than following the minimums down under it. | `pae-ils-cvv`: the flare. The missed approach is the pilot's call: it used to be called over the threshold. |
| ![IAS DISAGREE with an iced pitot](../screens/flights/abn-pitot-climb-alert-ias-disagree.png) | ![GPS lost on the final](../screens/flights/abn-gps-final-lost-8s.png) |
| `abn-pitot-climb`: an iced pitot is **IAS DISAGREE**, not sixteen **STALL**s. | `abn-gps-final`: GPS lost on the final, the path withdrawn rather than flown by dead reckoning. |
| ![Past the last waypoint](../screens/flights/direct-past-past.png) | ![An engine-out glide over its field in the mountains](../screens/flights/abn-engine-mtn-field-made.png) |
| `direct-past`: past the last waypoint, **PASSED** and no time to it. | `abn-engine-mtn`: the glide's field made in the mountains; its escape ends when the ground ahead does. |

A whole flight, `bfi-pae`, from Boeing Field to the ILS at Paine:

![bfi-pae, frame by frame](../screens/flights/film-bfi-pae.png)

Out of Billy Bishop (CYTZ), the visual approach to 26 that the panel builds from the runway:

![cytz, frame by frame](../screens/flights/film-cytz.png)

Run it from the project folder. Without an approach pack it uses the Seattle-area one in `tests/data`; a full pack adds the mountain approaches (Juneau, Hailey).

## Coverage and traceability

Two measures of what the tests reach, for each round of flights to start from what is known rather than from a feeling:

```
tools/coverage.sh [jobs=8] [only=a,b]     # line and branch coverage of firmware/panel: .build/coverage/report.txt
tools/coverage.sh report                  # the report again from the counters already written
python tools/traceability.py <timeline folder> [--full]   # what the flights met of what the panel can do
```

**Coverage.** `tools/coverage.sh` builds the desktop checks and the flights with `gcc --coverage`, runs the checks as `tests/run.sh` does and every flight over the full terrain store (`$TERRAIN`, else `.build/terrain-na`, else the Seattle region), and has gcovr (through `uv`) read the counters. Each flight is a forked process: built with `FLIGHTS_COVERAGE`, it zeroes the counters it was forked with and writes its own before `_exit` (`tests/Flights.cpp`), and libgcov adds them up under a lock. `$PACK` names a full approach pack: the flights and `ApproachChecks` then fly every approach in it too. The report gives each file's lines and branches, a column for the flights alone (what the end-to-end flying reaches without a check written for it), and the largest runs of lines no test runs in the safety files (`PanelAlerts.h`, `Terrain.h`, `TerrainClearance.h`, `FlightDirector.h`, `Position.h`, `Ahrs.h`, `ImuProcessing.h`, `Approach.h`, `ApproachScreen.h`, `VisualApproach.h`, `Glide.h`, `PanelActions.h`, `FlightScreen.h`, `PanelAudio.h`), largest first, with the function each is in.

**Traceability.** Each timeline line is an event the pilot would notice. Besides the alerts, phrases, modes and phases, the flights write `ACTION` for every action taken, a finger on the screen or a flight calling `act()` itself (`PanelActions.h`'s `PANEL_ACTION_SEEN`, defined only by the flights), `PAGE` for each page (Settings with its tab, Approaches with its view), `STEP` for each approach step (its kind, its ARINC leg, its fix, a hold's phase) and `MINIMUMS` for the line flown to. `tools/traceability.py` reads the universe from the firmware itself (`alertSpecs`, `VoiceClips.h`, `PanelUi.h`'s actions, the pages, the step kinds and legs, the director's modes and escapes, the look-ahead's phases) and prints what was met, one line; with `--full` what never was, the alerts nothing raises yet (the 200 to 10 ft calls, which nothing finer than GPS feeds, **APPROACHING STALL** with no stall sensor, **GROUND CONTACT** which a flight fails on), and the cautions and warnings raised in a flight whose source never names them, to read for a nuisance. `tests/run.sh` prints the line for its flights and fails if an alert in `tests/traceability-alerts.txt` is no longer raised (`--update` rewrites the file) or if the harness's action names have drifted from `PanelUi.h` (`--check`).

The baseline, at the start of the fourth round, over `.build/terrain-na` and `tests/data`'s approaches:

| | Lines | Branches | Lines, flights alone |
| --- | --- | --- | --- |
| Before the round's coverage flights | 93.5% | 78.2% | 67.9% |
| With `tests/flights/Coverage.h` | 93.6% | 78.5% | 68.4% |

Every flight with the full pack: alerts 34 of the 34 a flight can raise, phrases 34 of 44, actions 22 of 121, pages 9 of 17, approach types 6 of 9, step kinds 5 of 6, ARINC legs 11 of 23, the director's modes and escapes 12 of 12, the terrain phases 4 of 4. The CI flights raise 33 of the 34. What is left, ranked, is in [the targets for the next round](../../tests/coverage-targets.md).

## Truth monitors

A flight's own checks look for what it was written to find. The truth monitors (`tests/Truth.h`) look at every frame of every flight for one thing: a figure the panel shows wrong without saying so. Each figure is set against the simulator's truth (`FlightModel`), the nearest of it over the last `lag` seconds, since a display lags its sensors. Past its bound for `hold` seconds, with nothing on the display flagging that figure, the flight fails with `[monitor truth <figure>]`. The bound is the fixed part plus the share of the truth (an error of 3° at 30° of pitch is not the same as at 0°).

| Figure | Bound | Hold, lag | Why that bound | Flagged by (exempt) |
| --- | --- | --- | --- | --- |
| bank | 5° + 5 %, of the error times cos(pitch) | 2 s, 0.5 s | A wings-level horizon 5° off is a turn flown by mistake; steep, a tilt error shows in the bank over cos(pitch) | **ATT DISAGREE**, no horizon; within 10° of vertical, where bank is not defined |
| pitch | 3° + 10 % | 2 s, 0.5 s | 3° is 500 fpm at 100 kt; the share is the filter's lag out of an upset's pull | **ATT DISAGREE**, no horizon |
| alt | 60 ft | 2 s, 2 s | Half the 125 ft a transponder check allows (14 CFR 91.217) | **ALT DISAGREE**, **CABIN STATIC**, the tape's label |
| ias | 6 kt | 2 s, 2 s | A third of the margin between V<sub>S</sub> and 1.3 V<sub>S</sub> | **IAS DISAGREE**; on the wheels under 40 kt; a deep stall (angle of attack over 20°) and its `lag` after |
| hdg | 8° | 5 s, 1.5 s | A compass card is placarded within 10° (CS 23.1327) | **EST** or **REL**, a true heading |
| trk, gs | 6°, 5 kt | 3 s, 3 s | The GPS's own, little filtered | No position flag; under 20 kt over the ground |
| agl | 50 ft + 5 % | 2 s, 2 s | 75 ft at the 500 ft call | No source, **TILT LIM**, the laser's white lamp |
| pos | 0.05 NM | 3 s, 2 s | A fix's error and a second's lag | **DR**, **NO POSITION**, **GPS INTERFERENCE** |
| dr | 0.25 NM past its ring | 5 s, 2 s | A dead-reckoned position is held to what it claims | — |
| vs | 300 fpm the wrong way | 2 s, 3 s | The needle's sign, while the truth has gone one way by 300 fpm or more | — |

The bounds are the monitors', chosen so that a pilot would act wrongly on the figure; none is a certification figure, and how much lag is too much is left to the flights' own checks. A flight whose fault is meant to show (a stuck roll sensor before **ATT DISAGREE**'s 5 s, an iced pitot before **IAS DISAGREE**) says so with `allow("truth <figure>")` and a reason.

Each flight ends with a `TRUTH` line, in the log and its timeline: its worst error for each figure, held over the figure's hold, so a single frame's spike is not the figure (`-` for a figure never compared). `tools/flightdiff.py` prints the worst flight for each figure, and between two runs each flight whose worst grew by more than a quarter of its bound: drift a change brought before any monitor fails. `TRUTH_DEBUG=<figure>` prints every frame past its bound, with the shown, the truth and the held error. The fuzz's days fly the same monitors; a replay (`replay=`) flies a recorded log's sensors, with no truth to hold it to, and is not judged.

What they found in their first round, all fixed: the horizon 8° nose high for 15 s with an iced pitot, and 4° before rotation in gusts, both from the attitude filter taking its acceleration from the pitot (`ImuProcessing.h`); a blocked static port 137 ft off before its caution (**ALT DISAGREE**'s label now comes at 2 s); the laser height over sloping ground 50 to 150 ft off, unmarked (the laser's lamp now turns white for a beam that meets the ground more than 150 ft aside).

## Conformance

`tests/TawsConformance.cpp` checks the terrain alerting against TSO-C151c (FAA, 2012) Class C, the class the panel is built to ([Terrain awareness](terrain-awareness.md#against-the-standard)), which takes DO-161A's envelopes for its basic modes. Each row cites its source: `TSO` for a figure printed in the TSO (Appendices 1 to 3), `FIG` for one read off its Figure 1 (to about ±100 fpm and ±50 ft), `OURS` for the panel's own where the standard's is not public (Mode 3's envelope is DO-161A's, a paid document). Each boundary is checked just inside and just outside, and a failure prints `NONCONFORMING [source]`. It runs in `tests/run.sh`.

| What | Source | Checked |
| --- | --- | --- |
| Required terrain clearance by phase | App. 3 alternate Table 3.1.1 and Note 1, Table B | Cruise 250 ft, landing 150, take-off 100; level in cruise, 240 ft over a cell alerts and 290 ft does not |
| Phase | App. 3 §1.1 | Landing inside the traffic area, closing, under 1,000 ft; cruise outside it, above it or opening; the panel's own 5 NM, and its start at 900 ft |
| Reduced clearance | App. 3 Tables A and E | The warning by column E, no caution above column F, at each descent rate listed |
| No nuisance | App. 1 §3.2b–d | A circuit at 800 ft within 5 NM; 1,000 ft over the ground 10 to 15 NM out; circling at 300 ft within 2 NM: neither the look-ahead's clearance nor the premature descent's floor reaches them |
| Excessive descent (Mode 1) | App. 2 Figure 1 | 100 fpm past the sink-rate line alerts; the pull-up region |
| Altitude loss after take-off (Mode 3) | OURS (DO-161A) | Its envelope at 80 to 690 ft, ±2 ft |
| "Five hundred" | App. 2 §9.1–9.2 | Said once, within 1 s at 1,500 fpm, over a runway and over terrain |
| Priority | App. 1 Table 4-3 | Pull-up before **TERRAIN** before **TOO LOW** before sink rate before don't sink; **500 FT** under them |

It found the Mode 1 sink-rate line 150 to 300 fpm late near the ground: 1,340 fpm at 200 ft and 1,420 at 250 were silent, inside Figure 1's caution. Its foot is now 1,150 fpm at 50 ft. The deliberate deviations (**500 FT** below the cautions, Mode 3 provisional, the warning timed for a quarter-g pull) are in [terrain awareness](terrain-awareness.md#decisions).

## Simulator validation

What the flights find is only as true as the aircraft they fly. `tests/SimValidation.cpp` fits each built-in profile as the panel does, flies `FlightModel` alone in still standard air at the manual's mass until steady, and checks it against that profile's own figures and tables. It runs in `tests/run.sh`.

Each profile makes its aircraft (`fit`, then `fitPerformance`):
- **Wing.** Its stall speeds and best glide make the wing and its drag.
- **Propeller.** The climb table, flown at `climb-power`, and the cruise table make the propeller. Its efficiency is a line through the climb table's speeds and another through the cruise table's.
- **Windmilling drag.** The cruise table fixes how much of the glide's drag is the windmilling propeller's, which power takes away.
- **Brakes.** The landing table makes the brakes.

| Figure | Tolerance | DA40 NG | C172S | PA-28-181 |
| --- | --- | --- | --- | --- |
| Stall, flaps up / landing, power off | 2 kt | 65.5 / 59.8 (66 / 60) | 47.7 / 39.9 (48 / 40) | 49.7 / 44.8 (50 / 45) |
| Stall recovery: stalled 3 s, nose 10° down, full power | flying within 5 s; under 500 ft lost to climbing (ours) | 4.1 s, 170 ft | 2.6 s, 108 ft | 2.8 s, 115 ft |
| Best glide | ratio 0.3, speed 3 kt | 9.75 at 88 (9.7 at 88) | 9.15 at 68 (9.1 at 68) | 11.34 at 76 (11.3 at 76) |
| Climb table, every row | 5 % or 25 fpm | 660 at sea level (651) to 556 at 16,400 ft (546) | 758 (728) to 233 at 12,000 ft (221) | 701 (690) to 182 at 12,000 ft (178) |
| Cruise table, every row: the power its speed needs | 5 points | within 2 at 75 %; see below | within 2 | within 3 |
| Landing ground roll, sea level, from 1.1 V<sub>S0</sub> (ours) | 25 % | 318 m (318) | 175 m (175) | 280 m (280) |
| Take-off ground roll, sea level, nothing fitted to it | 20 % | 351 m (397) | 281 m (293) | 351 m (347) |

The manual's figure is in brackets. The DA40 NG's own figures beyond its tables are checked as well: the climb at 40 °C (620 fpm, 5 %), 154 KTAS at 92 % and 16,000 ft (Diamond's published figure, 5 kt), and the take-off climb at V<sub>Y</sub> 72 (not in the repository: 0.8 to 1.25 times the cruise climb, an estimate).

Two of the DA40 NG's 60 % cruise rows are shown and not checked: holding their speed would take more than all of the engine's power, whatever the propeller. Diamond's load figure is not brake power at every setting. A row is excused only when it misses and no propeller could reach it.

It found the DA40 NG's climb 20 % better than the manual's (781 fpm at sea level, 615 at 12,000 ft for the manual's 581), so that every escape and go-around climbed out of what the aircraft could not. It found the braking stopping in two thirds of the manual's roll. With the honest climb two flights crashed: the stall after take-off at 500 ft (now pulled at 800, as the recovery takes 450), and the pilot of the Golden Ears pages climbing at 600 fpm into a valley that rose faster, who now turns back after a minute of **TERRAIN** as a pilot would. The landing pilot now descends at no more than 1,000 fpm, a stabilised approach's limit: asked for 1,200, a high final overshot to 1,450 at 450 ft. And one panel fault came out: the laser's held **TERRAIN** went while foothills still closed faster than the climb, and came back 6 s on ([terrain awareness](terrain-awareness.md#decisions)).

Checked across all three, the DA40 NG's propeller and brakes flew the others badly. The C172S and PA-28-181 climbed 57 to 220 % better than their manuals, and stopped 25 to 40 % short of their landing rolls. Each profile now makes its own.

The stall did not recover at all. The pitch asked for was flown whatever the airflow, so a nose held up flew the wing at 40 to 170 degrees and the aircraft fell tail first; lowered only to 5 degrees below the horizon it never flew again, and lowered to 20 it took 12 to 27 s and up to 2,700 ft. The nose now drops onto the flight path once the wing is 2 degrees past its stall, as a light single's does.

A profile from the card is fitted the same way. To validate it here, add it to `firmware/panel/aircraft/`: every built-in profile is checked against its own tables.

## Mutation testing

Every check passing says the checks found nothing, not that they would. `tools/mutate.py` asks whether they would: it makes the slips a pen makes in the panel's decisions, one at a time (a comparison turned round, `&&` for `||`, a condition negated, a guard's early return taken out, a constant 20 % out or a small one off by one, `fminf` for `fmaxf`, a minus dropped, `true` for `false`), and puts each through the checks that include the file, cheapest first: the desktop checks `tests/run.sh` builds, then `RenderScreens`, then the CI flights over `web/data/terrain.bin`, and with `--full-store` every flight over the full store. A mutant any of them fails is killed. One that all of them let through survived: the checks would not have noticed that change to what the pilot is told.

```
python3 tools/mutate.py run firmware/panel/PanelAlerts.h --functions decide,updateLowSpeed --sample 150 [--seed 1] [--jobs 12]
python3 tools/mutate.py report [<file>]              score per file, each survivor with its line and code
python3 tools/mutate.py run <file> ... --survivors   after adding checks: the survivors again
python3 tools/mutate.py run <file> ... --survivors --stages unit    a quick look, the desktop checks only
python3 tools/mutate.py equivalent <id> <why>        nothing could tell it from the code as it is
python3 tools/mutate.py accept <id> <why>            a figure no rule names, by too little to matter
```

Each mutant is built in a copy of the project of its own (`.build/mutation/slots`); the working tree is never changed. The sample is drawn by the seed, so a run is the same each time, and the results (`.build/mutation/results.tsv`) are kept: a run stopped takes up where it stopped. A mutant's id comes from its file, function, line's text and change, not its line number, so it holds while the code around it moves. A mutant that survives the desktop checks goes on to the flights, about two minutes on one core; most of a run's time is its survivors.

The score is killed over killed and survived. It is not a grade: a survivor is either a hole in the checks or a change nothing could see. Each is judged. A survivor that changes what a pilot is told is killed with a check of the rule it breaks, from [Alerting](alerting.md)'s table or a Decisions row, never one that pins the number the code happens to give. `equivalent` marks one that changes nothing (left out of the score) and `accept` one that moves a figure no rule names by too little to matter (still counted against the score); both go with the reason into `tests/mutation/equivalent.tsv`, so no later round judges them again.

The first round, on `PanelAlerts.h`'s decisions (`decide`, `updateLowSpeed`, `keepUp`, the airspeed check, the terrain decision, Mode 1's envelope and the laser's closure), 160 mutants: 80 killed, 80 survived, a score of 50 %. Half of the survivors came from inputs no desktop check fed at all, the laser's closure, the airspeed against GPS, the accelerometer along the nose and the take-off flap, which only the flights reached, and only some of the time. `alertRuleEdges` in `tests/GuidanceChecks.cpp` now meets each of those rules, and each documented threshold, hold and hysteresis, from both sides, and kills 22 of the 80: 64 %. Of the 58 left, 24 are in `updateLowSpeed` (mostly the speed filter's own figures and the ground-clearance heights), 14 in `laserClosure` (its holds, limits and smoothing) and 10 in `decide` (the attitude holds and the step-down timing): the next round's first targets, with `report`. The other files were not yet run: `TerrainClearance.h`, the alert parts of `Terrain.h` (`lookAhead`, `terrainAhead`), `FlightDirector.h`'s escape, `Position.h`'s airspeed check (`learnWind`) and `ApproachScreen.h`'s callouts are the next round's.

## Random conditions

Each seeded day draws wind, gusts, thermals, temperature, the altimeter setting, the engine's vibration, the compass's deviation, lost and late GPS frames and SBAS ([Realism.h](../../tests/flights/Realism.h)). The fuzz flies chosen flights in many days against the same flight in the default air. A normal flight must stay as quiet as it was there and land as it did. An abnormal one must still raise what it raised, no more than a second later.

```
FUZZ=30 FUZZFROM=1000 FUZZSET=normal FUZZJOBS=16 .build/Flights web/data/terrain.bin - - only=fuzz
ENV=1002 .build/Flights web/data/terrain.bin .build/day - only=pae-touch-go    # one run, with its pictures and timeline
```

Each run that was not as in the default air is a line of the table, with what came that did not there. Decide which of four it is:

- **The panel** shows or says what a pilot should not get: fix it, as for any flight. Day 1002 found the director asking for 10° nose down, **PITCH LOW**'s own line.
- **The test pilot** flies worse than a careful pilot would: fix the pilot in `tests/Flights.cpp`, never by steering it away from an alert the panel should give.
- **The day** asks what the aircraft cannot do: bound the generator, and say why here.
- **The day earned it:** an alert a pilot should get in that air. Mark it explained, with the reason.

**Baseline, December 2026:** 30 days from 1000 over the showcase's region, 22 normal flights: 209 of 660 runs (32%) not as in the default air, 28 of them crashes. Most are the test pilot's. This is the first work of the next round, before the table can be trusted:

1. **Landing by eye.** Below 60 ft the pilot dives at up to 1,000 fpm with the power off to regain the aim point; most crashes are this. Ease the return near the ground, as `backFpm` (150 + 2 × height) did in a trial.
2. **STALL and AIRSPEED LOW are never answered.** Following a VS bar the aircraft cannot hold, `bfi-pae` on day 1002 heard **STALL** for 24 s to the ground. Answer them: nose down for 5 kt over the climb speed, full power, and FLC rather than VS.
3. **Vertical speed flown on a 2 s-late display.** In gusts the pilot swings from +600 to −1,760 fpm (`class-b`, day 1007), and **PITCH LOW** follows. Fly attitude first and trim once settled, at most 3° a second, except in the upset flights.
4. **A TERRAIN caution flown by hand** gets 500 fpm and levels the moment it clears, so it comes back every 4 s (`sys-blackbox` from 106 s). Climb at VY until the ground has been quiet 5 s; the page-over-warning flights then need a pilot looking down.
5. **The throttle chases each gust** from idle to full. Fly a fixed power setting.
6. **The airspeed margins.** VY exactly in rough air raises **AIRSPEED LOW**; 125 kt, 5 kt under VNO, raises **CAUTION SPEED**.
7. **A step in the wind.** Flights that set their own wind after a 20 s start in the day's (`cruise-kawo` and eight others) give a 24 kt step and an **IAS DISAGREE** 3 s later: all 18 early ones.
8. **What is told of airspace in rough air** (the panel's): anything under 300 fpm is level, and a gust's climb got through the smoothing, so "Climbing into Seattle Class B" flashed for a second. Since the baseline the climb is smoothed over 4 s, a climb the director was not asked for has to hold 4 s, and what was told of and taken back is quiet for a minute ([Airspace](navigation/airspace.md#what-is-told)). The 30 days have not been flown again to see whether it still flashes.
9. **The CYTZ flights and `dep-cypk` fail in calm air over the showcase's region.** Report them as not judged there.

These changes interact: tried together, items 1–4 and 7 failed 11 of the normal flights (`pass-4500`, the `sys-warn-*` flights, `cytz-circuit`). Make them one at a time, with a full `tools/flights.sh diff` after each. The trial is on branch `flight4/fuzz`, commits `0fe4b51` and `d7f3fe2`.

## Gaps and ideas

### Adaptive stress testing

**Desktop experiment.** Use the [truth monitors](#truth-monitors) to steer the next simulated flight toward cases where the display is confidently wrong. Start with wind changes during a developing pitot blockage, GPS drift with a pressure error, and competing alerts as a glide margin shrinks. Keep variations within plausible bounds. Change timing as well as magnitude.

Compare against [random conditions](#random-conditions) for the same number of runs. Count distinct reproducible failures, reduce each to the smallest synthetic scenario that still fails and check whether the fault lies in the simulated pilot, aircraft model or panel. Keep a regression test for each confirmed panel fault. Compare a proposed correction on and off with identical inputs. The fraction of failures found by a directed search cannot estimate their frequency in flight. [Research on flight management trajectory predictions](https://arxiv.org/abs/2011.02559) describes the method.

## Decisions

The choices that shape this system, why, and the check that would catch a regression. [How to add one](../design/decisions.md).

| Decision | Reason | What to check |
| --- | --- | --- |
| Set every fault on the simulated sensor, never on the display, and give each a flight that asks for the alert, its time and the recovery. | A fault set on the display shows what the display was told. Set on the sensor it goes through the panel's own processing, and six of the first 37 flown found the panel showing or saying something wrong. | `Flights` `flt-`: each fails with its fix taken out. |
| Show the faults under tabs by sensor, and let the showcase read the list from the panel. | Forty-seven rows do not fit a page, and a second list in the page's own script would drift from the panel's. | `RenderScreens`: every fault has a row under exactly one tab. `web/smoke.js`. |
| Model the pod as an MK1-B: two airspeed sensors and a static sensor on shared lines, a cell, a switched laser. | MK1 is retired. On shared lines a blocked static line moves the airspeed as well as the altitude, and a fault of one airspeed sensor is found by the other: neither was so on MK1. | `Flights` `flt-static-blocked`, `abn-static-desc`, `flt-ms5525-stuck`. |
| Keep each sensor's random draws in the order they had, the new sensors drawing from streams of their own. | With no fault set, every flight flies as it did: 65 of the 66 standard flights are the same frame for frame, and the one that changed is the blocked static line. | `tools/flights.sh diff` against the change before. |
| A jump, **Jump** or **Near**, ends the approach, the glide and the bars; **Near** goes direct to its airport from the spot started at. | On Paine's ILS, a start near another field kept the approach and its leg, and the director, on **NAV**/**VS**, banked back for the old final and descended to its 770 ft decision altitude. | `Flights` `sys-jump`: after **Near**, no approach, the director off, the leg to the chosen field and under 0.5 NM off it. |
| Fly the simulator through the live sensor path, and give it nothing the air would not. | The simulator is for what cannot be flown for real: rising terrain, a failed sensor, a dive. An earlier simulator handed the display its true attitude, altitude, airspeed and position, so the attitude filter, the static-port hand-over, the pitot filter and the GPS keeper were never in the loop. Flown through them, it found two bugs that only real flying would have shown (the next two rows). `SimSensors.h` turns the simulated aircraft into gyro and accelerometer samples, static and pitot pressures, laser shots and GPS fixes, each with its sensor's noise, bias and timing, and pod replies built exactly as the pod builds them. `takeReadings` in `AirFeed.h` puts either these or the cabin's into the same processing. The screens and the alerts have no simulator-only branches: the stall warning and the 200 to 10 ft calls have no source in the simulator, as in the air. A simulator jump restarts the sensors' integration and the vertical speed, since no aircraft gets anywhere in a frame. | `RenderScreens` flies the simulator through every sensor fault, and through a 15° zoom climb and a 20° dive with the pitch within 2.5°. `TerrainScenes` (run by hand with the full terrain store) flies into rising terrain near Golden Ears from 400 s out: **TERRAIN** must come 30 s and **PULL UP** 15 s before impact, and a pull-up at the warning must clear the ridge. |
| Give the simulator its ground at its own place, read from the store's finest samples, never from where the panel believes it is. | The terrain is asked for at the panel's position, which in the simulator is the simulated receiver's: up to 270 ms late, and dead reckoning once jammed. A start near Golden took its ground from the place it had left and met the slope in its first second, and with the receiver jammed the simulator kept a frozen ground and flew through mountains. The air's truth must not depend on what the panel knows. The worker now reads the ground under the simulator, its rise for the laser, and for a start near an airport the highest ground within 1 NM, from level-0 samples at the simulator's true position. | `TerrainScenes` starts 24 times near Golden (CYGE) from a flight under way: each start clears the highest ground within 1 NM by 1,000 ft. It then jams the receiver at Pitt Meadows and starts near Golden three times, with the panel 250 NM off: each start clears the slopes, and over a minute the simulator's ground is within 30 ft of the truth. The old code fails this check by up to 2,227 ft. |
| Take the model's angle of attack in the wing's plane: pitch over the path divided by cos(bank), its sign turned upside down. | Taken as in level flight, a 50° turn held level stalled 1.4 s after its pitch over the path said a real wing would, and the panel's stall rule, which works in the wing's plane, called **STALL** before the model's wing let go. Inverted, the nose over the path was taken for a positive angle of attack, so the model pulled toward the sky upside down. Within 15° of the knife edge the share is held at a quarter, where pitch says little about the wing. | `ups-steep-turn` (**AIRSPEED LOW** 1.5 s or more before the wing lets go), `ups-base-final` (**STALL** within 2.5 s of the wing letting go), `ups-inverted`. |
| Let the simulated pitot feel the airflow along the nose, not the horizontal part of it. | The pitot faces along the nose, and a few degrees of attack take a fraction of a percent off its reading. Fed the horizontal airflow only, it read 49 kt in a dive at 6,000 fpm that was flying at 85 kt: the dives' flights heard **AIRSPEED LOW** and **STALL** from it, and the attitude filter, which takes the airspeed to remove the turn's acceleration, could not trust its accelerometer for 15 s after a pull and push. That was most of the 2° of bank left for half a minute after an aileron roll. | `Flights` `ups-roll`: the attitude within 1.5° 9 s after the pull and push (25 s before). |
| Count the simulated pod link's 6 s of silence from its association as well as from its last answer. | Counted from the last answer alone, a link joined again after an outage of over 6 s was left in the same step: the pod never came back, and no flight could fly a pod's recovery. | `Flights` `gnd-pod-lost`: the airspeed live again within 15 s of the link's return. |
| The flights fly in a pool of processes, one for each core, each one's output held and printed whole in order. | Flown one after another, 108 flights took five minutes, longer while anything else ran, and a change was flown against a few of them before it was committed. In half a minute every change can be flown against all of them. Each flight already ran in a process of its own, so nothing is shared to go wrong. | `tools/flights.sh`; the log reads as before, flight by flight, with a `PROFILE` line each. |
| Monitors look at every frame of every flight for what no flight may show, beside each flight's own checks. | A flight checks what it was written to look for. The flicker monitor found **AIRSPEED LOW** going and coming back pushing over from a nose-high upset, and the banner monitor found the banner held where a stalled aircraft's marker sank into it, in flights that passed. | Each monitor fails the flight it fires in, with the time and its key; `allow()` in a flight says why it is meant. |
| The timeline is written as data, and `tools/flightdiff.py` sets two runs side by side. | What a change did to the flying was found by reading two logs of 30,000 lines. The diff says it flight by flight in the pilot's terms, and counts the short alerts a pilot learns to ignore. It reads the logs of runs from before the tables too. | `tools/flights.sh diff` against the commit before a change. |
| CI flies the flights the showcase's Seattle region holds, over that region, not a terrain cut of its own. | The full store is 16 GB. The region is in the repository already, 2 MB with every level, and the page and the flights read it with one reader (`web/Region.h`). Beyond its finest box each level is built from the coarser one, as the page does: Paine Field, north of the box, is flown over coarser ground. | `tests/run.sh` lists the cases. A flight that needs ground the region lacks (the mountains, Vancouver) is left to `tools/flights.sh`. |
| A flight must go the same way alone as in the pool, to the byte of its timeline. | A flight that failed among two dozen and passed alone would make every failure a question of luck. `pass-4500` was reported so; its timeline was the same in six runs side by side and alone, and the failure came from a commit, not from the load. The simulated clock is the only one the panel reads on the desktop. | `tests/run.sh`: three flights flown again alone, their timelines compared. |
| Give the simulator flaps, set by its pilot as the manual does. | Without them a climb at the take-off flap's V<sub>Y</sub> flew 6 kt over the stall, and a moderate gust stalled it, where the aircraft has 10. | `fit` in FlightModel.h; every flight that takes off or lands. |
| Carry the aircraft across with the sideways gust over 3 s, not at once. | Followed at once, the gust's steps were sideways jolts of 0.4 g that no aircraft feels, and the accelerometer felt every one: the load read 0.4 to 1.6 g in light air, and the attitude filter distrusted it. | `rl-probe` (PROBE=1): the load read against the truth. |
| Leave the gusts across the path and their rocking of the wings and the nose off by default, in a random stream of their own; on in every seeded day. | The flights were tuned in air that left the attitude and the track alone, and some of what they time (an upset's recovery to within 1.5°, a stall told before the wing lets go, the wind learned to within 5 kt, a turn abeam a fix) is not the panel's to keep in rougher air. Default on, 8 flights failed for that, and drawn from the same stream the new gusts changed every other gust in every flight. | `ENV=<seed>`; the fuzz. |
| Take water for the laser from the terrain store's water bit, and let it answer only near vertical. | The docs said the laser loses its return over water, and the simulator returned it from the lake as from a field. | `rl-water`: 97 % of shots back level over Lake Ontario, 3 % in a 25° turn, and nothing said. |
| Take the simulator's compass and pitot noise from the panel's blackbox at rest, not the datasheets. | The pitot was simulated as a clean 14-bit sensor, 0.8 counts of noise; the pod's reads in steps of 6 counts and wanders 3.6, so near zero its airspeed jumps by 6 Pa at a time, and the flights never met that. The compass was half as noisy as the bench's. Where the bench showed the simulator as noisy or noisier (the accelerometer, the static ports) it is left. | The "Measured" table above; `tools/blackbox.py csv` of a bench log gives the figures again. |
| Compare flights after changes and sample different weather. | A change can pass the checks and still move an alert. Record what changed and why. | [Repository checks](../guides/testing.md#repository-checks) and the job summary. |
| Measure the tests: line and branch coverage over the checks and every flight, and the trace of what the flights met of what the panel can show, say and do; fail CI only when an alert the flights raised is raised no longer. | Three rounds of flying found flaws by what was looked at. Measured, the flights had never raised **UNUSUAL ATTITUDE**, **ATT DISAGREE** or **TERRAIN FAIL**, flown an RF arc, a DME arc or a procedure turn, or seen the director revert, and two flights meant to fly **NAV** had flown **HDG** all along: `directorOnNav` asked for **NAV** before the leg was worked out. A threshold on percentages would fail on harmless changes; an alert gone from the flights is a lost check. | `tests/run.sh`: `tools/traceability.py --check --baseline tests/traceability-alerts.txt`; `directorOnNav` fails a flight whose **NAV** is refused. |
| Hold every flight to the truth, not only to its own checks: what the panel shows within a bound of the simulator's truth, or flagged. | A flight checks what it was written to look for. The pitot-icing flight passed with the horizon 8° nose high for 15 s, and a gusty take-off showed 4° nose up before rotation; nothing looked. The bounds are where a pilot would act wrongly on the figure, the hold and lag what a display may take. | Every flight and fuzzed day: `[monitor truth <figure>]`; the `TRUTH` line in `tools/flightdiff.py`. |
| Check the simulated aircraft against its flight manual, within stated tolerances, before trusting what the flights find. | The model climbed 20 % better than the manual and braked in two thirds of its roll. Escapes, go-arounds and climb-outs that passed did so in an aircraft that does not exist. | `tests/SimValidation.cpp` in `tests/run.sh`. |
| Check the terrain alerting against TSO-C151c's printed figures, and mark what is our own. | The alerting was built to the TSO's intent, and the comparison in the docs was prose. Table-driven, a boundary just inside and just outside each figure, it found Mode 1 silent at 1,340 fpm and 200 ft. Only figures printed in the TSO are claimed; DO-161A's envelopes are not public. | `tests/TawsConformance.cpp` in `tests/run.sh`: no `NONCONFORMING` line. |
