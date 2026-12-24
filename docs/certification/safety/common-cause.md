# Common causes

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

A cross-check is worth only what it does not share with the thing it checks. This page lists what True Horizon's checks share, what would cover each shared part, and three proposals: a second attitude source from the pod's gyro, what a frozen display needs, and a monitor processor beside the panel's. It is [readiness](../readiness.md) row C-5, and the proposals are the designs for rows C-3 and C-4. Nothing proposed here is built.

The hazards are in the [hazard assessment](hazards.md) and each part's failures in the [failure table](failures.md). **Inferred** marks this page's own reading.

## The checks

Four checks compare one source with another, and each rule is on its system's page:

- **Attitude** against a bank worked out from GPS velocity: **ATT DISAGREE**. [What the instruments read](../../systems/sensors.md#what-the-instruments-read)
- **The pod's static port** against the cabin's pressure sensor, with GPS altitude's change to say which is stuck: **ALT DISAGREE**. [Where each alert comes from](../../systems/alerting.md#where-each-comes-from)
- **The altimeter** against GPS altitude: **CHECK ALTIMETER**, or **TERRAIN N/A** when it is GPS that is doubted. [GPS altitude against the altimeter](../../systems/terrain-awareness.md#gps-altitude-against-the-altimeter)
- **Airspeed** against GPS groundspeed and the learned wind: **IAS DISAGREE**. [Where each alert comes from](../../systems/alerting.md#where-each-comes-from)

## What the checks share

| Shared part | What rides on it | What one failure takes | Covered today by | What would cover it |
| --- | --- | --- | --- | --- |
| **The panel's processor and its program** | Every instrument, every check, every alert | The instrument and its check together | A restart after a crash, with the attitude back in seconds | A second attitude worked out on another processor ([below](#a-second-attitude-source-from-the-pods-gyro)); a monitor outside the drawing loop ([below](#a-frozen-display)) |
| **The drawing loop** | It draws, works out the alerts, and judges every value's age | A stalled loop leaves the last picture up and silences every check at once | Nothing | A watchdog on every task; a monitor on the other core that follows each frame to the screen |
| **The screen** | Every instrument and every visual alert | All of them | The voice, which does not need the screen | A check that the screen is being refreshed and lit, on the panel's own hardware ([readiness](../readiness.md) D-2) |
| **The speaker** | Every spoken alert | The pilot who is looking outside hears nothing | The screen | A speaker check at power-on |
| **The panel's battery and power path** | Everything in the cabin | Everything in the cabin | USB power beside the cell, so two sources while both are connected. No warning as the cell runs down | A battery level on the flight display with a spoken warning; the endurance measured |
| **The panel's one bus** | The cabin pressure sensor, the touch, the backlight, the battery report, the speaker's amplifiers, the light sensor | A stuck bus can take all six, and may stall the drawing loop that reads them | Nothing | A time limit on the bus and a reset when it sticks; the pressure sensor on a bus of its own in the panel's own hardware |
| **The one GPS receiver** | Position, track, the map, synthetic vision, the terrain alerts, the approach path, the time and date. And it is the referee for attitude, for the static vote, for the altimeter and for airspeed. It also tells the panel that it is flying, and steadies the attitude filter at low speed | The position and all four checks' referee together. A receiver that is wrong with no flag misleads the position and can turn the votes | The receiver's own flags for no fix, jamming and spoofing. The attitude check stands down on them; the other three do not look | A second attitude source, so attitude no longer needs GPS. The receiver's own accuracy and integrity figures as a gate. A second opinion on position from the phone's own receiver, compared and never shown. The interference flags read by all four checks |
| **The cabin pressure sensor** | The stand-in altitude, the static comparison, and the pressure for true airspeed, so also the learned wind, the airspeed check and the glide | The stand-in and the check of the primary together; quietly, the airspeed check | Its age limit, which blanks nothing while the pod's static is on the tape | A notice when the static comparison has no partner; a second static sensor on the pod's board; true airspeed from the pod's own static pressure |
| **The attitude sensor chip** | Attitude, turn rate, slip, load and the compass heading. The heading feeds the learned wind and dead reckoning | Attitude and heading together | **ATT DISAGREE** for bank; the heading's tags | The pod's gyro and its magnetometer, on another chip in another place: built in the panel and the simulator, not run on a real pod |
| **The pod: one bus, one processor, one battery** | Static, airspeed, outside air on the bus; the laser beside them | All of the pod's readings | Their ages; the cabin sensor stands in for static | The pod's battery level and restart cause in its reply; a watchdog in the pod; nothing stands in for airspeed |
| **The pod link** | Every reading from the pod | Airspeed, the laser and the primary static together | **POD LOST**; the cabin sensor for altitude | Nothing replaces the link. A wired link is an option under [readiness](../readiness.md) D-3 |
| **The terrain store** | Synthetic vision, the terrain alerts, the height above ground when the laser has no return, the glide's reach, the map's profile | A wrong store is wrong in all five, and they agree with each other | The store's description is checked when loaded. The laser is an independent height when it measures | A checksum on every block, checked as it is read; the laser's height compared with the store's when both are good, as a check on the store and on the position at once |
| **The SD card** | Terrain, obstacles, airspace, approaches, the blackbox | All five | **NO CARD**, **TERRAIN N/A** | The stores that matter most near the ground kept in the panel's own memory. **Inferred:** not needed for a supplemental display |
| **The altimeter setting** | The altitude, the approach minimums, the glide, the height over the field. One number, typed by the pilot or sent from the phone | Every altitude on the panel | **CHECK ALTIMETER** against GPS | A notice when the setting is changed from the phone ([H-PHN-3](hazards.md#phone-link)) |
| **The air or ground state** | It arms and disarms the stall alerts, sets the terrain look-ahead's clearance, and gates **TERRAIN N/A** | One wrong answer weakens several alerts at once ([H-AGL-3](hazards.md#height-above-ground)) | Nothing | Two sources agreeing before the state may change at flying speed |
| **The aircraft's figures** | Every speed alert, the glide, the landing distance | A wrong profile is wrong everywhere | A nonsense profile is refused when loaded | The figures checked against the flight manual by a second person |
| **The simulator** | Every flown test of every check uses one model of the aircraft and of each sensor | A model that is wrong where the aircraft is not hides a fault from every test | The realism flights, two of which fail today | Flight data ([readiness](../readiness.md) E-9) |
| **One author and one toolchain** | All the code, the tests and these pages were written by one AI working with one person, and built by one compiler | A misunderstanding repeated in the code and in its test | Tests that fly the whole panel, not its parts | A named person's review of every change ([readiness](../readiness.md) B-12); every requirement traced to its tests (B-2) |
| **The cabin** | Heat, cold, vibration and the cabin's magnetism reach the attitude sensor, the pressure sensor and the processor together | Several parts degraded at once | Nothing measured | Heat, cold and vibration tests ([readiness](../readiness.md) E-1, E-2); the pod's sensors sit elsewhere |
| **The pilot's eyes** | An alert is drawn on the same screen as the instrument it doubts | A pilot who is not looking at the panel sees neither | The voice | The speaker check above |

The pattern in the table: the checks are real, and nearly all of them end at the same three places. They need **GPS**, they run in **one loop**, and they report on **one screen**.

## A second attitude source from the pod's gyro

**Built in late December 2026, with the order turned round: the pod's attitude is the first source and the panel's the backup.** The rules are in [Sensors](../../systems/sensors.md#the-attitudes-sources). It runs in the simulator and the desktop checks. MK1-B's firmware for it is written and compiles; no MK1-B sensor has been wired. What is not built: the turn rates compared axis by axis (5), the pod's swing about the vertical (4), and the horizon flagged across its face with no referee (6), where **ATT DISAGREE** is said instead.

The pod carries a second gyro and accelerometer, an ICM-45686, and a magnetometer. This is how it is used so that it shares as little as possible with the cabin's attitude. Which parts, from which makers, and what the comparison should allow for: [Better sensors](../../design/sensor-hardware.md). It is the design for [readiness](../readiness.md) row C-3.

**1. The pod works out its own attitude.** The gyro and accelerometer are read on the pod's processor, and a filter there turns them into bank and pitch. The pod sends an answer, not raw samples, so the cabin's filter never touches them. What that buys:

| | Cabin attitude | Pod attitude |
| --- | --- | --- |
| Sensor | BNO085 | ICM-45686, another maker's part |
| Processor | The panel's ESP32-P4 | The pod's ESP32-S3 |
| Power | The panel's cell or USB | The pod's own cell and turbine |
| Place | The cabin: its heat, its vibration, its magnetism | Outside, on the airframe |
| Filter | `Ahrs.h` | New code, written from the requirement and not from `Ahrs.h` |
| Help in turns | Airspeed from the pod, or GPS groundspeed at low speed | The pod's own airspeed only. No GPS |

**2. The filter needs no GPS.** In a turn an accelerometer feels the turn as well as gravity. The pod removes that with its own airspeed and its own turn rate, both of which it already has. With the pitot failed it runs on the gyro alone and says so in its health word; a gyro alone holds for a minute or two, which is enough to compare with.

**3. The link carries it.** The pod sends, 50 times a second and without being asked (version 8): the attitude, the three turn rates, the time the solution was made, and a health word (the sensor answered its self-test, no reading at its limit, the filter settled, the airspeed in use or not). The panel ages it like every other reading. The same reply should gain the pod's battery level and the cause of its last restart, which [the failure table](failures.md#the-pods-processor-and-power) finds missing.

**4. The panel turns it to the aircraft's axes.** The pod is not mounted square to the cabin. Two steps find the angle between them:

- On the ground, at the level setting the panel already has, both sensors feel gravity alone. That gives the pod's tilt against the cabin's.
- In the first turns of a flight, both gyros feel the same rotation. Matching their turn rates gives the remaining angle, the pod's swing about the vertical. Until that is learned, the panel compares only the total tilt from level, which does not need it.

The mounting angles are then kept, and a change in them between flights is a notice in itself: the pod has moved.

**5. The comparison.** Three things are compared while both sources are fresh:

- **Turn rates**, axis by axis. Two gyros on one airframe must agree within their noise at every instant, in straight flight as much as in a turn. This catches a frozen sensor, a stuck axis and a filter that has stopped within a second or two, which the GPS check cannot do at all in straight flight.
- **Bank and pitch.** A limit of about 5° held for 2 s is the proposal: tight enough to matter, loose enough for two filters in rough air. The real figures come from the realism flights and then from flight data, and are written on [the sensors page](../../systems/sensors.md) when they exist.
- **Pitch**, which the GPS check only bounds, is compared as closely as bank.

**6. Three votes on bank.** A disagreement between two sources says one is wrong and not which. The bank from GPS velocity is the third vote when GPS is good:

| Cabin and pod | GPS bank | The panel shows |
| --- | --- | --- |
| Agree | Any | The pod's horizon |
| Disagree | Agrees with the pod | The pod's horizon, marked **NO ATT BACKUP** |
| Disagree | Agrees with the cabin | The cabin's horizon, marked **PANEL ATT** |
| Disagree | None, or agrees with neither | The horizon it had, with **ATT DISAGREE**. Flagging it across its face is not built |

**7. A stand-in when one is lost.** With the pod's attitude gone the panel's own is drawn in the same frame, and the other way round. With both gone there is no horizon, and the turn is shown from GPS, as a turn indicator.

**8. What it still shares.**

- **The link.** The first source of attitude is lost with the pod, its radio or its cell, which is when airspeed is lost too. The panel's own then flies alone, with no comparison but the one against GPS, and **PANEL ATT** says so. This is the price of putting the pod first: a common, harmless failure now changes the source of the horizon.
- **The panel's processor and screen**, which compare and draw both. The frozen display below is the cover.
- **The pitot**, which helps the pod's filter in turns. An iced pitot weakens the second source; the health word says when.
- **The level setting** made on the ground, used by both.
- **The author, the compiler and the simulator** that test both.
- **Violent air and aerobatics**, which trouble any gyro.

**9. The tests that prove it** ([readiness](../readiness.md) C-3 asks for a disagreement flagged within a stated time):

- The cabin's attitude frozen: flagged, the pod's horizon untouched. `flt-backup-frozen`, within 8 s.
- A cabin gyro dead, an axis stuck, a pitch drift: flagged, where the check against GPS alone saw them late or not at all. `flt-backup-zero`, `flt-backup-axis` (in the next turn), `flt-backup-drift` (within 20 s).
- The pod's gyro silent, frozen, drifting: the cabin's horizon. `flt-pod-gyro`, `flt-pod-frozen`, `flt-pod-drift`.
- The two apart with GPS lost: said. `flt-att-differ`.
- The link's holes: nothing flickers. `flt-pod-holes`.
- Both lost, and both with GPS. `flt-att-both`, `flt-att-gps`.
- **Not tested:** the pod remounted at another angle between flights, noticed on the ground. Nothing on the panel looks for it.
- **Not flown yet:** the realism days' rough air for false flags with both sources.

**What is left.** The MK1-B sensors wired and its axes checked, its airspeed read, the swing about the vertical, the rates compared, and all of it in the air.

## A frozen display

A display that freezes is worse than one that goes dark, because it looks alive. Today nothing detects it ([failure table](failures.md#processors-and-tasks)): no watchdog watches the drawing loop, three of its waits have no time limit, and the loop itself is the only judge of whether each value is fresh. This is the design for [readiness](../readiness.md) row C-4.

What it needs, in order:

**1. A watchdog on every task.** Each task reports in at its own pace, and one that stops is restarted with the panel. Every wait gets a time limit. This catches a task that hangs outright. It does not catch a loop that still runs and draws old data, so it is not enough alone.

**2. A monitor that follows a frame to the screen.** A small task on the other core checks, several times a second, a chain of four counters: a new sensor sample arrived, a frame was drawn from it, the frame was handed to the screen, the screen's own frame signal ticked. If any link stops for longer than a stated time, about half a second, the monitor acts. It shares the processor with the drawing loop and nothing else: not its core, not its code path.

**3. Dark before frozen.** When the monitor acts it does three things, in this order: it has the voice say that the display has failed, since the voice does not need the screen; it turns the backlight down, so a stale picture cannot be read as a live one; and it restarts the panel. After a restart the attitude is back in about a second in level flight and a few seconds in a turn ([the failure table](failures.md#processors-and-tasks)), with the cause recorded.

**4. A restart that is told.** Today a restart in flight is told in the bar at the foot of the flight display, with its count, and leaves an amber dot on the MENU key. It should be an alert, said once, that names what was lost with it: the leg, the approach and the flight director's targets. Better, those are saved as they change and restored.

**5. Something the pilot can see.** A mark on the flight display that moves only when a frame is drawn from new sensor data: the seconds of GPS time in the bar would do. It must be quiet, since the panel changes only for what needs the pilot's attention, and it is a last resort: a pilot notices a stopped clock only by looking at it. Steps 2 and 3 do not depend on the pilot noticing.

**6. A witness outside the loop.** The phone app already draws its horizon from a stream that the radio task sends, not the drawing loop. If the stream carries the panel's frame count, the app can say that the panel's display has stopped while its own horizon lives on. It is a second opinion on other hardware, at no cost in parts.

**7. The screen itself.** Whether the screen is lit and showing what it was sent cannot be read back on this development board. The panel's own hardware ([readiness](../readiness.md) D-2) should have a watchdog chip outside the processor that resets it and cuts the backlight unless it is fed by the monitor, and a current sense on the backlight.

**The tests that prove it:** each task halted in turn on the bench and in the desktop build, with the restart seen and timed to the attitude's return; a drawing loop made to draw old data, caught by the monitor and not by the watchdog; a crash in a turn.

**Size.** Medium in software for steps 1 to 6. Step 7 is part of the panel's own hardware.

## A monitor processor

The hardware answer to step 7 above, and more than a watchdog chip: a second, small processor in the cabin whose only job is to check the first. The usual avionics arrangement, one channel commanding and one monitoring. Proposed; being tried in the [breakout build](../../../hardware/breakout-build/README.md).

- **The P4 commands.** It draws everything, as now, and sends the monitor what it drew: bank, pitch and the frame counter, with a CRC, over a UART.
- **The monitor checks.** It has its own gyro, the Murata SCH16T, and works out its own attitude. It compares that with what the P4 says it drew, against bank-scaled limits as in [Better sensors](../../design/sensor-hardware.md#compare-select-and-fuse-only-where-one-fixes-another), and watches the frame counter move.
- **It acts in hardware.** On disagreement or a stopped counter it darkens the screen (the panel's DISP line or the backlight's enable), shows its own warning, and resets the P4. A wrong picture becomes a lost one, Major instead of Catastrophic.
- **It answers back.** The P4 takes the monitor's attitude into its own ATT DISAGREE, so the comparison runs both ways.
- **It proves itself.** At each power-on it darkens the screen and resets the P4 once, and sees both happen, so a monitor that has failed cannot stay hidden.

**Why a different processor and not a second ESP32.** Two of the same chip, compiler and code give the same wrong answer at the same moment, and a comparison between them sees nothing; most faults found so far are software. Failing over from one to the other is complex code of its own. The monitor is an ST STM32G431: an Arm Cortex-M4F against the P4's RISC-V, another maker and another compiler, with ECC on its flash, parity on part of its RAM, an independent watchdog, and ST's self-test library for IEC 61508. Its program is a few hundred lines, against the panel's tens of thousands. It also gives the SCH16T a home: the CrowPanel has no free SPI port for it.

**What it costs.** A second program to verify; a chip of about $5 and its board space; and a monitor that trips without cause blanks a good display, so its limits are tuned on flights as the disagree checks are.

**Not in the pod.** The cabin already monitors the pod through every reading's age, the link's silence and the comparisons, and a second pod processor would still share the pod's one bus, one cell and one link. The pod needs an external watchdog chip, a check that its values change and not only their format, and a sequence number on each report.

## What stays shared after both

With a second attitude source and a watched display, three single parts still carry everything: the panel's processor, its screen and its power. For supplemental equipment that is acceptable, because the aircraft's own instruments are the other channel. For an instrument relied on in cloud it is not, since no single failure may be catastrophic ([hazards](hazards.md#how-to-read-it)): that display needs either a second, separate indicator or the aircraft's own standby beside it. **Inferred:** this is the plainest reason the realistic route is the supplemental one, with [stage 3](../routes.md#stage-3-approved-installation-without-a-tso) as a later step on hardware designed for it.
