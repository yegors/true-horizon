# Hazard assessment

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

Every function the panel has, and what happens to the aircraft and the pilot when that function is lost or wrong. This is [readiness](../readiness.md) row C-1. Its two companions are the [failure table](failures.md), which goes part by part, and [common causes](common-cause.md), which lists what the cross-checks share.

A rule or a threshold is written on its system's page and not here: each row links to it. **Inferred** marks this page's own reading where no standard gives an answer. **Not verified** marks a claim with no source behind it yet.

## How to read it

**Three ways to fail.** Each function is judged three times:

- **Lost, told.** The reading goes, and the panel says so with a flag, dashes or an alert, or the screen is plainly dark.
- **Lost, not told.** The reading stops but still looks live: a frozen figure, a stale picture.
- **Misleading.** The reading moves and looks right, and is wrong.

For an instrument, the second is a kind of the third: a frozen horizon misleads. They are kept apart here because different things catch them.

**Two assessments.** The same failure is judged twice, because the answer depends on what the pilot has beside the panel.

- **Supplemental.** The aircraft's own instruments work and the pilot flies by them. True Horizon is a second opinion. This is the footing of a [NORSEE letter](../routes.md#stage-2-a-norsee-letter), whose policy asks that every failure be no worse than minor, counting both "loss of function or misleading information".
- **Relied on.** The pilot flies by True Horizon: the aircraft's own display has failed, which is what a backup is for, or the panel is installed as an instrument ([stage 3](../routes.md#stage-3-approved-installation-without-a-tso)). Severity follows the FAA's guide for small aeroplanes, AC 23.1309-1E, whose Appendix 1 lists the usual severities for a single piston aeroplane under instrument flight. The guide calls a standby display a secondary system.

**Severity**, in the guide's five steps (its Figure 2):

| Severity | What it means |
| --- | --- |
| No effect | Nothing changes for the aircraft or the pilot. |
| Minor | A slight loss of safety margin, or a little more work for the pilot. |
| Major | A significant loss of margin, or a significant rise in the pilot's workload. |
| Hazardous | A large loss of margin; the pilot is so loaded that tasks are missed; serious injury is possible. |
| Catastrophic | The aircraft is normally lost. |

For this class of aeroplane the guide asks that a catastrophic failure be less likely than once in a million flight hours, and that no single failure cause one (Figure 2, note 3).

**Phase of flight.** A row gives one severity unless the answer changes with the phase: by sight or in cloud, en route, on an approach, near the ground.

**Enough?** For the supplemental case, enough means the result is no worse than minor while the aircraft's own instruments work. For the relied-on case, a major hazard needs a flag or a check that catches it, and a hazardous or catastrophic one needs a check that does not share the failed part, proven by a test. A check that runs in the simulator only is said to be so.

**Checks.** `Flights` are the [end-to-end flights](../../systems/simulator.md#flown-end-to-end); a flight marked *by hand* is not in the desktop checks. The other names are check programs in `tests/`.

## The whole panel

One processor draws every function on one screen from one battery, so all of them can go together.

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-ALL-1 | Lost, told: the screen is dark, or the panel restarts | Every function goes at once. After a restart the flight display is back in about a second, and the horizon is withheld while it aligns in a turn. | No effect by sight. Minor in cloud. | By sight: minor. In cloud, as the last attitude left: **catastrophic**. | A dark screen tells itself. A restart is recorded with its cause ([Blackbox](../../systems/blackbox.md)) and marked by an amber dot on the MENU key; the attitude returns under [the restart rules](../../systems/sensors.md#decisions). The leg, the approach, the glide and the flight director's targets are not restored. `Flights` `gnd-reboot` (by hand). Nothing says the battery is running low ([failure table](failures.md#power)). | Supplemental: yes. Relied on: **no**. One battery with no warning, and one processor, each end everything. |
| H-ALL-2 | Lost, not told: the picture freezes | The last frame stays on the glass. Horizon, tapes and alerts all look live and none moves. No new alert is worked out, so none is shown or said. | Minor: the aircraft's instruments move and the panel does not. **Inferred.** | By sight: minor. In cloud: **catastrophic**. It is a misleading attitude. | Nothing. The chip's watchdogs cover a stuck interrupt and a task spinning on the other core; no watchdog watches the drawing loop, and three of its waits have no time limit ([failure table](failures.md#processors-and-tasks)). Every age limit is judged by the drawing loop itself, so none of them sees it stop. No test. | **No.** [What a frozen display needs](common-cause.md#a-frozen-display) |
| H-ALL-3 | Misleading: one value stays on screen after its source has stopped | The pilot reads an old figure as a new one. | Minor. | As the function it belongs to: up to **catastrophic** for attitude and altitude. | Each source has its own age limit, after which its figure is dashed or flagged ([failure table](failures.md#stale-values)). There is no one rule and no one test for all of them. | **Partly.** The limits exist; a single test that stops each source and watches its figure go does not. The learned wind has no age limit. |
| H-ALL-4 | Misleading: the simulator is selected in flight | The whole display shows a simulated flight. Only a small **SIM** chip, in the calm colour, says so. | Minor. | By sight: minor. In cloud: **catastrophic**, as a wrong attitude. | The chip. The phone's command to start the simulator is refused in flight. The panel's own key in Settings and the USB commands are not ([Simulator](../../systems/simulator.md)). It takes three deliberate taps, and the panel always powers on with its sensors. No test. | **No.** A key that can replace every instrument should be dead in flight. |

## Attitude

Bank and pitch from the pod's attitude, with the panel's own sensor and filter as the backup, or from the panel's alone on a pod with no gyro. [What the instruments read](../../systems/sensors.md#what-the-instruments-read)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-ATT-1 | Lost, told: the horizon goes and the view reads **ATTITUDE** | The pilot must fly by another attitude source. The flight director's box goes with it. | No effect by sight. Minor in cloud. | By sight: minor. In cloud with another attitude working: minor. In cloud as the last one left: **catastrophic**. | **ATTITUDE FAIL**, said once in flight ([alert table](../../systems/alerting.md#the-rules-every-alert-follows)). `Flights` `gnd-attitude-fail` (by hand); `RenderScreens` sees the horizon go. | Supplemental: yes. Relied on: **no**, until it has run on a real pod. In the simulator either source stands in for the other within 0.2 to 0.5 s, and with both gone the turn is shown from GPS (`flt-att-both`). |
| H-ATT-2 | Lost, not told: the horizon stops moving but stays up | The pilot follows a horizon that no longer answers the controls. | Minor in cloud, as the aircraft's own attitude disagrees with it. **Inferred.** | By sight: minor. In cloud: **catastrophic**. | A silent sensor becomes H-ATT-1 within two seconds ([failure table](failures.md#attitude-sensor)). A sensor that repeats itself is found within a second and becomes H-ATT-1 too ([sensors](../../systems/sensors.md#what-the-instruments-read)): `Flights` `flt-att-frozen`. A filter that repeats itself is caught only by the cross-check below, once the aircraft turns. | **No.** |
| H-ATT-3 | Misleading: a wrong bank or pitch, drawn as good | The pilot flies the aircraft into the attitude the error hides. In cloud that ends in a spiral or a stall. The attitude alerts read the same wrong attitude. | Minor in cloud by NORSEE's precedent, which approved an attitude display on this footing. **Inferred:** a reviewer could call it major, since a large picture with terrain on it draws the eye from a small standby. | By sight: minor. In cloud: **catastrophic**. | The pod's attitude and the panel's compared, with GPS as the referee ([the attitude's sources](../../systems/sensors.md#the-attitudes-sources)): in the simulator only. And [the attitude cross-check](../../systems/sensors.md#what-the-instruments-read): a bank worked out from GPS velocity alone, compared with the one shown. **ATT DISAGREE** when they stay apart, and the attitude alerts are then held back. `AhrsChecks` (a bank frozen level or 15° short: 7 to 9 s; inverted; nose 25° low); `RenderScreens` (frozen level, drifting 1° a second, the filter without its speed: 6, 19 and 85 s in). A gyro error beyond what the filter can learn withdraws the attitude, which is then H-ATT-1 ([sensors](../../systems/sensors.md#what-the-instruments-read)): `Flights` `flt-gyro-drift`, where the pitch is up to 13° out before it goes. | **No**, for six reasons, below. |

Why the cross-check is not enough for a display that is relied on:

1. **It is coarse.** A bank error under its limit passes, and that limit is several times what a pilot would accept on a horizon. Pitch is only bounded within a wide band about the flight path.
2. **It is slow.** It takes from 6 s to over a minute, depending on how the error grows.
3. **It needs GPS.** It stands down without a good 3D fix, on dead reckoning, when jamming or spoofing is reported, and at low speed. A wrong attitude and a lost fix together are told by nothing.
4. **It cannot say which is wrong**, so the doubted horizon stays on the screen with a chip beside it.
5. **It shares the processor and the screen** with what it checks ([common causes](common-cause.md)).
6. **It has not been flown.**

**Severity.** AC 23.1309-1E, Appendix 1, "Display of attitude information to control roll and pitch": total loss catastrophic, loss of the primary means major, misleading catastrophic. Its sample assessment (Appendix 2) says of misleading attitude under instrument flight that "the crew would unknowingly follow incorrect attitude information". For the supplemental case, the precedent is the FAA's NORSEE letter for the AeroVonics AV-20-S ([the routes](../routes.md#the-precedents-that-matter)).

## Heading

Magnetic heading from the cabin sensor's compass, with the gyro between. **EST** and **REL** mark a heading that is not a qualified magnetic one.

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-HDG-1 | Lost, told: the heading is tagged **EST** or **REL**, or dashed | The pilot steers by the GPS track, which the panel's steering cues already use ([Navigation](../../systems/navigation/README.md)). | No effect. | Minor with a GPS track. **Major** without one. | The tags ([What the instruments read](../../systems/sensors.md#what-the-instruments-read)). `InstrumentChecks` covers the heading sources missing or disagreeing. | Yes. |
| H-HDG-2 | Lost, not told: the heading stops | As H-HDG-3. | Minor. | **Major**. | The heading shares the attitude sensor's age limit, so a silent sensor is H-ATT-1. A compass that repeats itself is not caught. | Partly: see H-HDG-3. |
| H-HDG-3 | Misleading: a heading more than 10° out with no tag | A wrong heading flown on a vector or a departure. The wind the panel learns is wrong by the same angle, and with it the glide's reach and the airspeed check. | Minor. | **Major**. | Every steering cue is measured from the GPS track, not the heading, so the route and the approach are not bent by it. The compass's own quality figure sets the tag. Nothing compares the heading with the track. | **Partly.** A check of heading against track and wind in steady flight is missing. |

**Severity.** Appendix 1, "Display of directional heading information": total loss major, loss of the primary means minor, misleading major. It calls a heading hazardously misleading when it is more than 10° out and undetected, and assumes navigation is working.

## Altitude

Barometric altitude from the pod's static port, with the cabin's pressure sensor as the stand-in. [What the instruments read](../../systems/sensors.md#what-the-instruments-read)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-ALT-1 | Lost, told: the tape is dashed, or reads **CABIN STATIC** | With one sensor gone the other stands in without a step. With both gone there is no barometric altitude; GPS altitude is on the GPS page only. | No effect. | One sensor gone: minor. Both gone in cloud: **hazardous**. | **CABIN STATIC** once the pod's static has gone; dashes and **INOP** when both are gone. Nothing is said aloud when the tape goes. `InstrumentChecks` (holes of 0.7 to 3 s, the pod gone for good, both gone). | Yes for one sensor. Both gone takes two failures, or the one battery. |
| H-ALT-2 | Lost, not told: a blocked port holds its last pressure | The tape stops while the aircraft climbs or descends. With the flight director on, the box chases the stuck tape. | Minor. | **Catastrophic** in cloud, as H-ALT-3. | **ALT DISAGREE** when the two static sensors part; then GPS altitude's change says which is stuck and the other takes the tape ([the rule](../../systems/alerting.md#where-each-comes-from)). `Flights` `abn-static-desc`; `InstrumentChecks`; `RenderScreens` (under 20 s). | **Partly.** It needs both sensors and, to choose between them, GPS. The cabin sensor is not on a static line. A drift slow enough is learned as the offset between the two. With the pod lost, the cabin sensor is the only source and a frozen one is shown as live. |
| H-ALT-3 | Misleading: a wrong altimeter setting, a drifting sensor, or an error both sensors share | The aircraft is higher or lower than shown: into terrain on a descent or an approach, or into another aircraft's level. | Minor: the aircraft's altimeter disagrees. | **Catastrophic** in cloud. Minor by sight, clear of terrain. | A wrong setting: **CHECK ALTIMETER** when GPS altitude, corrected for the outside air's temperature, and the altimeter are apart by more than their error budget over 30 s ([The altimeter setting check](../../systems/sensors.md#the-altimeter-setting-check)); its own failures are H-ALT-4 and H-ALT-5. One sensor drifting: found against the other through their learned difference, which silences the setting check (SNS-155), but not told; fast, as H-ALT-2. | **No.** The setting check cannot see an error under its budget, which grows with the height above the field. A slow drift is found but not told. No sensor's accuracy has been measured ([readiness](../readiness.md) E-5). Without GPS there is no referee. |
| H-ALT-4 | Misleading: **CHECK ALTIMETER** with the setting right, or a setting offered that is wrong | The pilot turns a right setting wrong, and the panel has made H-ALT-3. | Minor: the aircraft's altimeter and the setting from the ground disagree with it. | **Catastrophic** in cloud, if the offered setting is taken without a setting from the ground. | An error budget written part by part: with the setting right the difference stays within it while its parts hold (SNS-150, SNS-151). Not judged on jamming or spoofing, fewer than 6 satellites, a PDOP over 3 or a receiver still settling (SNS-153); with the static sources apart (SNS-154, SNS-155); at or above 18,000 ft (SNS-156); not decided climbing or descending over 1,000 fpm (SNS-157). A setting offered only where it is good to 0.10 inHg and a second static source agrees (SNS-158), and never set without a tap and **Set**. `GuidanceChecks` `altimeterSettingChecks`; `Flights` `abn-baro-cold`, `abn-baro-hot` (the right setting on a day 25 °C off, not told), `abn-baro-drift`, `abn-baro-gps`, `abn-baro-100`. | **Partly.** The budget's parts are not measured: a receiver's vertical error beyond what it states, with good geometry, is taken for the setting, and so is the column's air departing from the SHT41's reading by more than 15 °C. With the pod gone the cabin sensor has no second source, and its drift is taken for the setting. |
| H-ALT-5 | Lost, not told: a wrong setting and no **CHECK ALTIMETER** | As H-ALT-3. | Minor. | **Catastrophic** in cloud. | Told whenever it puts the altimeter out by more than twice the budget (SNS-151): 0.30 inHg up to about 1,600 ft above the field on a standard day, 800 ft on a day 20 °C below. `GuidanceChecks` `altimeterSettingChecks` (5 days, 6 heights, 13 settings, the errors at the budget's edge); `Flights` `abn-baro-300`, `abn-baro-1000`, `abn-baro-cold`, `abn-baro-hot`, `abn-baro-app-100`, `abn-baro-app-300`, `dep-baro`, `sys-baro`. | **Partly.** Higher above the field the budget is wider than a setting's error, and the check is silent while GPS, the static sources or the transition altitude stop it ([what it does not promise](../../systems/sensors.md#the-altimeter-setting-check)). |

**Severity.** Appendix 1, "Display of altitude information": total loss hazardous, loss of the primary means minor, misleading catastrophic.

## Vertical speed

The rate of change of the same static pressure.

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-VS-1 | Lost, told | The pilot reads the altitude tape's movement. | No effect. | Minor. | Dashed with the altitude. | Yes. |
| H-VS-2 | Lost, not told, or misleading | A wrong rate on the tape. The flight director's climbs and descents, and **SINK RATE**, use it. | No effect. | Minor by itself; through the flight director, H-FD-3. | It fails with the altitude, so H-ALT-2's checks catch it. A long hole in the samples starts it again. `InstrumentChecks` (across a 1.2 s hole). | Yes, with H-ALT-2. |

**Severity.** Appendix 1, "Display of vertical speed information": total loss minor, misleading minor or major; not required for most private flying.

## Airspeed

Indicated airspeed from the pod's pitot. [Airspeed](../../systems/sensors.md#airspeed)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-IAS-1 | Lost, told: the tape is dashed, with **POD LOST**, **INOP** or **WAIT** | No airspeed, and with it no **AIRSPEED LOW**, **STALL** or overspeed alert. The pilot flies pitch and power. | No effect. | **Major**. | Dashes when the reading ages out; **POD LOST** said in flight, with "No airspeed or laser height"; **AIRSPEED FAIL** when the pod answers with no airspeed, with "No airspeed · no stall warning". `Flights` `gnd-pod-lost` (by hand), `abn-link-final`, `flt-ms5525-silent`, `flt-ms5525-zero`; `InstrumentChecks`. | Yes. **POD LOST**'s line still does not say that the speed alerts have gone with it; **AIRSPEED FAIL**'s does. |
| H-IAS-2 | Lost, not told: the figure stops | As H-IAS-3. | Minor. | **Major**. | A reading is shown only briefly after it was taken ([stale values](failures.md#stale-values)). A sensor that repeats one pressure is caught only as H-IAS-3. | With H-IAS-3. |
| H-IAS-3 | Misleading: an iced or blocked pitot, a leak, a wrong zero | A pilot flying the number stalls or overspeeds. The speed alerts read the same wrong speed. | Minor. | **Major**. | **IAS DISAGREE** when the airspeed is far from what GPS and the learned wind give; the speed alerts are then held back ([the rule](../../systems/alerting.md#where-each-comes-from)). `Flights` `abn-pitot-climb` (under 12 s). | **Partly.** An error under the check's limit passes, and the limit is wider than the margin between an approach speed and the stall. The airspeed has never been checked against a known pressure. The check needs GPS, a learned wind, a compass heading and the cabin's pressure sensor, and stands silent without any of them. |

**Severity.** Appendix 1, "Display of airspeed information": total loss major, loss of the primary means minor, misleading major, for this class. It adds that misleading airspeed may be catastrophic when the stall warning is lost with it. The DA40 NG has a stall warning of its own, which True Horizon does not touch.

## Height above ground

The laser's height, or GPS altitude over the terrain store when the laser has no return. [Laser height](../../systems/sensors.md#laser-height)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-AGL-1 | Lost, told: **INOP**, **NO ECHO**, **TILT LIM**, or amber **GPS** standing in | The box shows GPS height, or a state word. | No effect. | Minor. | The state words; GPS height after a second. `Flights` `abn-laser-final`; `InstrumentChecks`; `RenderScreens`. | Yes. |
| H-AGL-2 | Lost, not told: the laser repeats one range | A height that does not change. | No effect. | Minor. | A shot is used once and soon expires. A laser that sends the same range in new shots is taken for failed once the pressure altitude has been 60 ft away for a second, at flying speed (`Flights` `flt-laser-stuck`); level, its range is the height. | Yes: nothing is flown by this figure. |
| H-AGL-3 | Misleading: a false close return | The box reads a low height in amber. A height of a few feet, held for a second, makes the panel take the aircraft to be on the ground whatever its speed: **AIRSPEED LOW** and **STALL** are disarmed, the terrain look-ahead uses its smaller departure clearance, and **TERRAIN N/A** is not told. | Minor. | **Major**: the stall and terrain alerts are weakened with nothing said. | One close return is shown in amber and dropped if the next shot does not confirm it. A return that GPS puts over 600 ft and twice its own height above the ground is not believed, and GPS height stands in, amber ([sensors](../../systems/sensors.md#what-the-instruments-read)): `InstrumentChecks`; `Flights` `flt-laser-false`. A false return inside that budget, as low on final, is still a height. | **Partly.** Read from [the alert rules](../../../firmware/panel/PanelAlerts.h). **Not verified:** whether this laser returns short ranges in cloud, rain or with a fouled window. |

**Severity.** Appendix 1, "Display of radio altitude information": total loss minor, misleading minor. H-AGL-3 is rated by what it silences: the guide rates an unannounced loss of stall warning major where there is no other, and misleading terrain alerting major.

## Position and the map

The GPS fix, carried on by dead reckoning, and the moving map drawn from it. [Position](../../systems/sensors.md#position) · [The moving map](../../systems/navigation/README.md#the-moving-map)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-POS-1 | Lost, told: **GPS LOST**, then **DR** with its growing uncertainty, then **NO POSITION** | Legs keep working by dead reckoning for a limited time. Synthetic vision, the terrain alerts and the approach path are withdrawn. | No effect. | Minor by sight. **Major** in cloud, as the only navigation. | **GPS LOST** said once in flight; the **DR** chip; the bar's source. `Flights` `std-gps-cruise`, `abn-gps-final`; `GuidanceChecks` (dead reckoning held, then given up). | Yes. |
| H-POS-2 | Lost, not told: a position that stops while the receiver keeps talking | The map and the legs stand still. | Minor. | **Major**. | Silence soon reads as no fix. A repeated or older solution is not taken as new. A receiver that sends new solutions with one position, its velocity 10 kt or more, is not a fix after 1.6 s ([position](../../systems/sensors.md#position)): `Flights` `flt-gps-frozen`. | Partly: see H-POS-3. |
| H-POS-3 | Misleading: a position or GPS altitude that is wrong with no flag from the receiver | Everything drawn from the position is in the wrong place: the map, the legs, the terrain, the approach path, the glide. | Minor: the aircraft's navigator disagrees. | **Major** en route. On an approach in cloud: **hazardous**, as H-APP-3. | **GPS INTERFERENCE** when the receiver itself reports jamming or spoofing; the position stays in use while it is up. GPS altitude is checked against the altimeter ([the rule](../../systems/terrain-awareness.md#gps-altitude-against-the-altimeter)): `RenderScreens` (900 ft high), `GuidanceChecks`. The horizontal position is checked against the receiver's own velocity only: a jump is not a fix (`Flights` `flt-gps-jump`), and a position led away smoothly, its velocity with it, is followed (`flt-gps-walk`). | **No.** One receiver, and nothing else on the panel knows where it is. The spoofing alert is flown (`flt-gps-spoof`), with the position led away still in use. |

**Severity.** Appendix 1, "Display of navigation information on MFD": minor, with the pilot cross-checking other navigation, which fits the supplemental case. "Display of primary navigation information": total loss major, misleading major for a Category I ILS and hazardous or major for WAAS approaches. "Electronic chart on the MFD": misleading major when it shows the aircraft's own position.

## Synthetic vision

The terrain picture behind the horizon. [Synthetic vision](../../systems/flight-display.md#synthetic-vision)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-SVS-1 | Lost, told: the flat grid takes its place | The horizon and tapes stand; the ground picture goes. | No effect. | Minor. | By design it is dropped on dead reckoning, without a fix, an altitude or a card. | Yes. |
| H-SVS-2 | Lost, not told: old terrain stays drawn | The picture shows ground from where the aircraft was. | Minor. | **Major** in cloud or at night, low. | The picture is redrawn from the position each frame, so it goes wrong only with H-POS-2 or H-ALL-2. A window whose data has not been read yet is filled from the coarser one. | With H-POS-3. |
| H-SVS-3 | Misleading: ground drawn in the wrong place or at the wrong height | A pilot who steers by the picture between hills meets one. | Minor: it is a picture beside the aircraft's instruments. **Inferred.** | **Major** in cloud or at night, low: the picture invites use it is not good enough for. **Inferred.** | It is never drawn from barometric altitude or dead reckoning. The store's header is checked when loaded. A damaged block read later is not checked, and a missing file of the store reads as open water at sea level ([failure table](failures.md#the-sd-card-and-the-data-stores)). `TerrainScenes` (by hand). | **No**, with H-POS-3 and the store's checks. |

**Severity.** The guide's Appendix 1 has no row for synthetic vision. Its own guidance is reported to be AC 20-185A, which has not been read: **Not verified**. The ratings are this page's reading.

## Terrain and obstacle alerts

**TERRAIN**, **OBSTACLE**, **PULL UP**, **SINK RATE**, **DON'T SINK** and the "500" call. [Terrain awareness](../../systems/terrain-awareness.md)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-TER-1 | Lost, told: **TERRAIN N/A** or **TERRAIN FAIL** | No terrain alerts until **TERRAIN AVAILABLE**. The laser's closure on the ground stands in as a backstop. | No effect. | Minor. | [When terrain alerting cannot work](../../systems/terrain-awareness.md#when-terrain-alerting-cannot-work). `GuidanceChecks` (its timing); `RenderScreens` (jammed, GPS altitude 900 ft out, a failed store); `Flights` `abn-jam-valley` (by hand). | Yes. |
| H-TER-2 | Lost, not told: the look-ahead is silent and nothing says so | The pilot believes the ground is watched. | Minor. | **Major** in cloud or at night. | The same notice covers no card, no fix, a doubted GPS altitude and terrain not yet read. A look-ahead that stops answering raises it too. Not covered: a missing or old obstacle file, a missing file of the terrain store, a field the stores do not know, and H-AGL-3. | **Partly.** |
| H-TER-3 | Misleading: no alert when there should be one, from a wrong position, a wrong store or an obstacle not in the file | As H-TER-2, with the display showing all well. | Minor. | **Major**. | GPS altitude against the altimeter; the store's header check. Wires, and anything the FAA's file does not list, are in neither store ([limits](../../systems/terrain-awareness.md#limits)). | **No**, with H-POS-3. |
| H-TER-4 | Misleading: a false **PULL UP** | The pilot pulls up, or the flight director's escape turns the aircraft, for ground that is not there: a climb into an airspace or a stall, a turn off an approach. | Minor by sight. **Major** in cloud. **Inferred.** | **Major**. | The alert's conditions (airport keep-outs, the phase's clearance, a short hold); **LANDING HERE**; an escape is flown only from an answer the alerts trust ([Escaping the ground ahead](../../systems/guidance/README.md#escaping-the-ground-ahead)). `TerrainScenes` (by hand) flies the standard's no-alert cases. | **Partly.** The no-alert cases need the full store and are not in the desktop checks. |

**Severity.** Appendix 1, "Terrain Awareness and Warning System": total loss minor, misleading major. It adds that the loss should be less likely than once in 1,000 flight hours and misleading information less likely than once in 10,000.

## Airspace warnings

What is told before the path enters controlled or restricted airspace and when the aircraft goes in, and the airspace standing in the outside view. [Airspace](../../systems/navigation/airspace.md#what-is-told)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-ASP-1 | Lost, told: no airspace on the map | The pilot uses the chart. | No effect. | Minor. | **NO AIRSPACE DATA** in amber on the map (ASP-009); the airspace row in Settings. | Yes. |
| H-ASP-2 | Lost, not told: no store on the card, and nothing is told of airspace ahead | The pilot who waits for it enters airspace unannounced. | Minor. | Minor. **Inferred.** | The map says **NO AIRSPACE DATA** in amber: `RenderScreens` (ASP-009). The flight display says nothing of a missing store: the strip is simply never there. | **Partly**: the map says so, the flight display does not. |
| H-ASP-3 | Misleading: a boundary in the wrong place, an expired store, an area that is active by NOTAM | As H-ASP-2. | Minor. | Minor. **Inferred.** | A damaged store is refused, by its layout and by its checksum: `AirspaceChecks` moves one corner, one limit and one letter (ASP-040, ASP-041). An expired store says **DATA EXPIRED** on the strip and **AIRSPACE DATA EXPIRED** on the map: `AirspaceChecks` and `RenderScreens` (ASP-043, ASP-025, ASP-009); without a date from GPS it is never judged expired. A file from before the checksum is read and flagged, not refused (ASP-042). No NOTAMs, by design ([limits](../../systems/navigation/airspace.md#limits)). | Yes, as an aid beside current charts. |
| H-ASP-4 | Misleading: told of in the wrong place or at the wrong height, from a position that has drifted or an altimeter set wrongly | The pilot believes the aircraft is clear of airspace it is in, or the reverse. | Minor. | Major: a wall in the outside view is easier to believe than a line of words. **Inferred.** | Nothing is told from a position with no source or reckoned more than a mile (ASP-021, proven in part). The walls and the limits stand by the altimeter, which **CHECK ALTIMETER** compares with GPS altitude. Nothing compares the airspace with a second source. | **Partly**: the gate on position is not proven end to end. |
| H-ASP-5 | Too much: told of over and over, or walls that hide the ground or the director's path | The pilot stops reading it, or misses what is behind it. | Minor. | Minor. **Inferred.** | One airspace told of once, with a minute's quiet (ASP-013, ASP-016): `AirspaceChecks`, and `Flights` `class-b` counts the tellings. The walls are lines with nothing filled, under the director's path and the ladder (ASP-036, ASP-039; pictures only), and one behind a ridge is cut at the ridge (ASP-037). Not flown. | **Partly**: to be judged in flight. |

**Severity.** No row in Appendix 1. Rated minor by this page as supplemental equipment: what is told is advice, there is no sound, and the page says to use current charts. H-ASP-4 is rated major when relied on, because airspace drawn in the outside view reads as where it is.

## Flight director

The box the pilot flies the path marker into, in its heading, leg, altitude, rate and speed modes. It moves no control. [Flight director](../../systems/guidance/README.md#flight-director)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-FD-1 | Lost, told: the box goes, or a card flashes amber with what was lost | The pilot flies by the instruments. | No effect. | Minor. | A mode that loses its source falls back and says so: **No heading**, **Leg lost**, **No air data**, **No airspeed · by rate**. `GuidanceChecks` (heading or airspeed lost in an escape). | Yes. |
| H-FD-2 | Lost, not told: the box stays where it was | The pilot holds an attitude the box no longer steers. | Minor. | **Major** in pitch, minor in roll. | Only with H-ALL-2: the box is worked out afresh each frame. | With H-ALL-2. |
| H-FD-3 | Misleading: the box leads the wrong way | It follows whatever its sources say. On a frozen altimeter it once led the simulator 3,000 ft below the height shown. Near the ground in cloud a pitch error is flown into the ground. | **Major** in cloud: a pilot follows guidance, and the aircraft's own instruments do not show that the guidance is wrong until the aircraft has moved. | **Major**; on an approach, H-APP-3. | The sensor checks above (H-ALT-2, H-IAS-3, H-ATT-3). The box is hidden while a warning asks for a recovery from the attitude or the speed. `Flights` `abn-static-desc`, `ups-director`. | **Partly.** As good as the checks on its sources. |

**Severity.** Appendix 1, "Display of flight guidance commands": loss minor, misleading major; and "Autopilot guidance or flight director cue on display": misleading major for pitch, minor for roll. For the supplemental case, [the routes](../routes.md#what-of-true-horizon-would-fit) already read guidance in cloud as hard to call minor.

## Approach guidance and callouts

An instrument approach flown on the box, from GPS and the approach pack, with **APPROACHING MINIMUMS**, **MINIMUMS**, **GLIDEPATH** and the step-down caution. [Approaches](../../systems/guidance/README.md#approaches)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-APP-1 | Lost, told: the path is withdrawn and the box holds the altitude | The pilot goes around or flies the aircraft's own approach. | No effect. | **Major** in cloud: a missed approach by hand with less to fly it by. | GPS lost on the final withdraws the path, not flown by dead reckoning. `Flights` `abn-gps-final`; scenario `bfi-gps-final`. | Yes. |
| H-APP-2 | Lost, not told: a callout that never comes | The pilot waiting for "Minimums" descends through them. | Minor. | **Hazardous** near the ground in cloud. **Inferred.** | The callouts are armed by the altimeter and the pack's minimums. The voice has no check of its own (H-VOX-2); the bar shows **MINIMUMS** as well. | **Partly.** |
| H-APP-3 | Misleading: a path in the wrong place, or wrong minimums | The aircraft descends on a path that does not lead to the runway, or below the real minimums. | **Major** in cloud, as H-FD-3. | **Hazardous** in cloud; no worse than major by sight. | A wrong position: H-POS-3. A wrong altimeter: **CHECK ALTIMETER**, `Flights` `abn-baro-app-100` and `-300` (by hand) are told before the minimums. Wrong data: doubtful plate readings are withheld, and coded approaches come from the FAA's file ([the plate reader](../../systems/guidance/plate-reader.md)). **GLIDEPATH** and the step-down caution catch a descent below the path. | **No.** The position has no integrity check. The pack carries no checksum or expiry that the panel tests ([failure table](failures.md#the-sd-card-and-the-data-stores)). The path is flown on the altimeter, with no correction for a cold day. |

**Severity.** Appendix 1, "Display of primary navigation information": misleading major for a Category I ILS, hazardous or major for WAAS approaches. H-APP-2 is this page's reading.

## Engine-out glide

Where the glide reaches, the Emergency page, and the steering to a field. [Engine-out glide](../../systems/engine-out.md)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-GLD-1 | Lost, told: the page says which of position or altitude is missing, or **TERRAIN NOT CHECKED** | The pilot picks a field by eye. | No effect. | Minor. | The page's own words. `RenderScreens` (a glide with no terrain card). | Yes. |
| H-GLD-2 | Lost, not told | Only with H-ALL-2. | Minor. | Minor. | | Yes. |
| H-GLD-3 | Misleading: a field shown in reach that is not | The pilot commits to a field and arrives short, with the fields that were in reach left behind. | **Major**, in both cases: the aircraft's own instruments give no second opinion on a glide. **Inferred.** | **Major**. **Inferred.** | The answer is worked out again each second and says **Margin shrinking** and **out of reach** as it changes. The page says what it took into account: the wind or **STILL AIR**, the terrain or not. The margins are the flight manual's, with height in hand over the field. `Flights` `abn-engine-flat`, `sys-glide`. | **Partly.** One wind for the whole way down, and a windmilling propeller's glide ratio. A wrong learned wind (H-HDG-3, H-IAS-3) moves the answer. Not flown. |

**Severity.** No row in Appendix 1. The engine has already failed, so the glide's advice can only make a bad day better or worse; rated major by this page because a wrong answer takes away the alternatives.

## Spoken alerts

The voice that says the alert on the screen. [Spoken alerts](../../systems/alerting.md#spoken-alerts)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-VOX-1 | Lost, told: the volume is Off, shown in amber | Cautions are seen and not heard. Warnings are still said. | No effect. | Minor. | A warning is said at Low whatever the setting. `Flights` `sys-mute`. | Yes. |
| H-VOX-2 | Lost, not told: the speaker, its amplifier or its wire has failed | The alert is on the screen and nothing is heard. A pilot looking outside, or at a chart, meets it late. | Minor. | **Major**. | The **TEST** key in Settings says "Audio check". Nothing checks the speaker at power-on or in flight. No test. | **No.** |
| H-VOX-3 | Misleading: the wrong phrase, or a phrase with no alert up | The pilot acts on words the screen does not bear out. | Minor. | **Major**. | One table holds each alert's banner and phrase, and the checks hold the code to it: `InstrumentChecks`. Every flight fails on a phrase said with no alert up. | Yes. |

**Severity.** Appendix 1, "Aural warnings": total loss major, misleading major, depending on what the warned system is worth.

## Phone link

The Android app as a second, larger display, and its signed commands. [Phone link](../../systems/phone-link.md)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-PHN-1 | Lost, told: the app says "No data from the panel" | The pilot looks at the panel. | No effect. | No effect: the phone is never the instrument. | [Old data and silence](../../systems/phone-link.md#old-data-and-silence). `PhoneLinkChecks`; the app's own tests. | Yes. |
| H-PHN-2 | Lost, not told, or misleading: the app draws an old or wrong picture | A pilot flying by the phone is misled as in H-ATT-3. | Minor, while the phone is a second display. | Not allowed: the phone runs on hardware and an operating system nobody has assessed. A relied-on installation leaves the app out or marks it as not an instrument. | The app carries no logic of its own and ages every message. Every message it shows is signed by the panel under the session's key and dropped when it is not, so another device on the panel's network cannot put a picture of its own on the phone ([Signing](../../systems/phone-link.md#signing)); `PhoneLinkChecks`, and the app's `WireTest` and `LinkLivenessTest`. It has run on emulators only. | Supplemental: yes, with a limitation in the pilot's guide. |
| H-PHN-3 | Misleading: a command the pilot did not give, such as a new altimeter setting or a new destination | The panel itself now shows a wrong altitude, or steers somewhere else: H-ALT-3 or H-FD-3, caused from outside. | Minor. | **Catastrophic** in cloud for the altimeter setting, as H-ALT-3. | Every command is signed with the pairing secret, tied to a session and a counter, and refused when unsigned, replayed or stale ([Commands](../../systems/phone-link.md#commands)). `PhoneLinkChecks`. The app asks for a second touch on a separate key before it sends an altimeter setting in flight (its sheet and its Settings page); seen on the emulator, no automated check. That is the app's own care: the panel still takes the command from a paired phone, and a new destination, in flight. | **Partly.** Signing keeps strangers out. Nothing on the panel shows that a setting was just changed from the phone. |

**Severity.** No row in Appendix 1; rated by the panel function a command reaches.

## Blackbox

The flight recorder. [Blackbox](../../systems/blackbox.md)

| ID | Failure | What happens | Supplemental | Relied on | Caught or prevented today | Enough? |
| --- | --- | --- | --- | --- | --- | --- |
| H-BBX-1 | Lost, told or not: nothing is recorded | No effect on the flight. The evidence of the flight, and of any fault in it, is lost. | No effect. | No effect. | Records wait in memory until the card takes them; a failed write is retried. `RenderScreens` (no card, the writer behind); `Flights` `sys-blackbox` (by hand). | Yes. |
| H-BBX-2 | Misleading: a record that does not match what was shown | No effect on the flight. A later review is misled. | No effect. | No effect. | `tools/blackbox.py check` decodes every byte; `sys-blackbox` finds every alert shown in the log. | Yes. |

The recorder's real hazard is not its own loss: it shares the processor, the memory and the card with the display. [Common causes](common-cause.md)

## Hazards not yet covered

Every hazard above that is worse than minor in either assessment and whose **Enough?** is **No** or **Partly**, most severe first.

| Rank | Hazard | Worst case | What is missing |
| --- | --- | --- | --- |
| 1 | H-ATT-3, H-ATT-2: a wrong or frozen horizon | Catastrophic, relied on in cloud | A second attitude source that shares nothing with the first, and a comparison that covers pitch |
| 2 | H-ALL-2, H-FD-2: the whole picture frozen | Catastrophic, relied on in cloud | A watchdog on every task, and a check that the screen is being refreshed |
| 3 | H-ALT-3, H-ALT-2, H-ALT-4, H-ALT-5: a wrong altitude | Catastrophic, relied on in cloud | A second static source on a static line, each sensor's accuracy measured, a referee that is not GPS alone, the setting check's budget measured in flight, a slow drift told |
| 4 | H-PHN-3: a setting changed from the phone | Catastrophic, relied on in cloud | A notice on the panel for every change made from the phone |
| 5 | H-ALL-4: the simulator selected in flight | Catastrophic, relied on in cloud | The Simulator key and its USB commands refused in flight |
| 6 | H-ATT-1, H-ALL-1: the last attitude lost | Catastrophic, relied on in cloud | A second attitude source; a battery gauge with a warning |
| 7 | H-APP-3: an approach path in the wrong place | Hazardous, relied on; major, supplemental | A position integrity check, a checked and dated approach pack, a cold-day correction |
| 8 | H-APP-2: a callout that never comes | Hazardous, relied on. **Inferred** | A speaker check |
| 9 | H-FD-3: guidance that leads the wrong way | Major, in both cases | The checks on its sources; for a NORSEE build, guidance by sight only |
| 10 | H-GLD-3: a field in reach that is not | Major, in both cases. **Inferred** | The glide flown and measured; a margin for the wind's change with height |
| 11 | H-POS-3, H-POS-2, H-TER-3, H-SVS-3, H-SVS-2: a wrong or frozen position with no flag | Major, relied on | A second position source, or a check of the fix against dead reckoning |
| 12 | H-IAS-3, H-IAS-2: a wrong airspeed inside the check's limit | Major, relied on | The airspeed calibrated; a tighter check near the stall |
| 13 | H-AGL-3: a false low height silences the stall and terrain alerts | Major, relied on | Done in part: the laser is checked against GPS height. Left: a false return within 600 ft and twice the height of what GPS gives |
| 14 | H-VOX-2: a dead speaker | Major, relied on | A speaker check at power-on |
| 15 | H-TER-2, H-TER-4: terrain alerts silent or false | Major, relied on; a false **PULL UP** in cloud is major in both cases. **Inferred** | A notice for a missing obstacle file or terrain file; the standard's cases in the desktop checks |
| 16 | H-HDG-3, H-HDG-2: a wrong heading with no tag | Major, relied on | A check of heading against track and wind |
| 17 | H-ALL-3: one stale value | As its function | One test that stops each source in turn |

**As supplemental equipment**, four hazards are worse than minor: H-FD-3 and H-APP-3, guidance followed in cloud; H-TER-4, a false **PULL UP** obeyed in cloud; and H-GLD-3, the glide. Everything else is minor because the aircraft's own instruments stand beside the panel. So a NORSEE build needs approach guidance limited to flight by sight, as [the routes](../routes.md#what-of-true-horizon-would-fit) already propose, and the same limit on the flight director in cloud; the glide needs either flight evidence or a line saying what it does not know. **Inferred:** whether the FAA would call misleading attitude on a large display minor is its call ([open questions](../log.md#open-questions)).

**As an instrument relied on**, the first six rows are each a single failure that could be catastrophic, which the guide does not allow. They are the work that stands between this design and stage 3.

## What the design must change

Design changes and new tests the assessment calls for, in order. Sizes are this project's guess for one person with an AI: **small** is a day or two, **medium** about a week, **large** several weeks or new hardware. Nothing here is built.

| # | Change | For | Size |
| --- | --- | --- | --- |
| 1 | A second attitude solution from the pod's gyro, compared with the cabin's in bank and pitch, with GPS velocity as the third vote. [The proposal](common-cause.md#a-second-attitude-source-from-the-pods-gyro) | H-ATT-1, 2, 3 | Large: pod board revision B built, pod firmware, the link's message, the comparison, tests |
| 2 | A watchdog on every task, a restart that returns the attitude within a stated time, and a check that the screen is being refreshed. [The proposal](common-cause.md#a-frozen-display) | H-ALL-2, H-ALL-3 | Medium in software; the screen check needs the panel's own hardware ([readiness](../readiness.md) D-2) |
| 3 | A battery gauge on the flight display with a spoken warning at a stated time remaining | H-ALL-1 | Small: the gauge is read already |
| 4 | Say on the flight display, and aloud, when a setting is changed from the phone; refuse an altimeter change from the phone in flight unless confirmed on the panel | H-PHN-3 | Small |
| 5 | Do not let the laser alone say "on the ground": at flying speed, hold the airborne state unless GPS height or the altimeter agrees | H-AGL-3 | Small |
| 6 | A second static sensor on the static line (a second chip on the pod's board), each compared with the other and with the cabin's | H-ALT-2, H-ALT-3 | Medium: a board change and a message field |
| 7 | Position integrity: use the receiver's own accuracy and integrity figures to withdraw an approach path, and compare each fix with dead reckoning from the last | H-POS-3, H-APP-3 | Medium |
| 8 | A checksum and a cycle date in every store, checked when loaded and block by block when read; a missing terrain file told apart from open water; **TERRAIN N/A** for a missing obstacle file | H-SVS-3, H-TER-2, H-APP-3 | Medium ([readiness](../readiness.md) F-2) |
| 9 | A speaker check at power-on: play a tone and measure the amplifier's current, or listen with a microphone | H-VOX-2, H-APP-2 | Medium: needs a sense line or a microphone on the panel's own hardware |
| 10 | Calibrate the airspeed against a known pressure, then narrow **IAS DISAGREE** near the stall | H-IAS-3 | Medium: a rig ([readiness](../readiness.md) E-5) |
| 11 | A check of heading against track and wind in steady flight | H-HDG-3 | Small |
| 12 | The flight director limited by a setting to flight by sight, for a NORSEE build | H-FD-3, H-APP-3 | Small |
| 13 | Refuse the Simulator key and the USB simulator commands in flight, as the phone's command already is | H-ALL-4 | Small |
| 14 | The new fault-injection tests the failure table lists. [The work order](failures.md#failures-with-no-test) | [Readiness](../readiness.md) C-2 | Medium |
| 15 | Move the by-hand fault flights into the desktop checks: `gnd-attitude-fail`, `gnd-pod-lost`, `gnd-reboot`, `abn-jam-final`, `abn-baro-app-100` | Every row that cites them | Small: they need terrain the checks' region does not hold, or a second region |

## Sources

- [AC 23.1309-1E](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_23_1309-1E.pdf), *System Safety Analysis and Assessment for Part 23 Airplanes*, FAA, 17 November 2011: Figure 2 (severities, probabilities and software levels by class of aeroplane), Appendix 1 (the partial list of functional hazards for instrument flight in Class I aeroplanes), Appendix 2 (a sample assessment of the attitude display). Read in full for this page on 10 December 2026. Appendix 1 says of itself that it is a guide and not a checklist.
- The NORSEE policy, PS-AIR-21.8-1602, as quoted in [the routes](../routes.md#stage-2-a-norsee-letter).
- Not read: ASTM F3230 and F3309, the safety assessment standards a stage 3 approval would use, which are sold and not published; AC 20-185A on synthetic vision; AC 23-18 on terrain awareness.
