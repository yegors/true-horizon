# Failure table

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

Part by part: how each part can fail, how the failure shows, what catches it, how long that takes, what the pilot sees, and the test that injects it. This is [readiness](../readiness.md) row C-2. What each failure means for the flight is in the [hazard assessment](hazards.md); what the checks share is in [common causes](common-cause.md).

## How to read it

Every answer was read from the firmware in `firmware/panel`, `firmware/pod` and `libraries/PodLink` on 10 December 2026. Nothing here was measured on hardware. A time is the limit written in the code, and the page that owns the rule is linked from each heading: that page, not this one, is where the rule lives.

**Caught by** says what notices the failure. **Nothing** means the wrong or old value is used as good.

**Test** names the check that injects the failure. `Flights` are the [end-to-end flights](../../systems/simulator.md#flown-end-to-end); *by hand* means the flight is not in the desktop checks. The other names are check programs in `tests/`. **None** means no test injects it: those rows are gathered in [Failures with no test](#failures-with-no-test).

**Could not tell** marks what the code in this repository does not answer. They are gathered [at the end](#what-could-not-be-told-from-the-code).

## The pod's attitude and compass

MK1-B's ICM-45686 and RM3100, the first source of attitude and heading ([Sensors](../../systems/sensors.md#the-attitudes-sources)). Tested in the simulator, whose pod runs the real pod's filter. The parts themselves have not been wired.

| Failure | How it shows | Caught by | How long | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| The gyro silent, or the pod, its cell or its link lost | No attitude comes | Its age | 0.2 s | The panel's horizon, with no moment without one; **PANEL ATT** after 5 s. **POD LOST** if it is the pod | `Flights` `flt-pod-gyro`, `flt-pod-link` |
| The gyro repeats itself | The same six figures | The pod's filter after 0.5 s; the panel after a second of the same frames | Under 1.5 s | As above | `Flights` `flt-pod-frozen`; `PodChecks` |
| The gyro drifts | Its horizon leaves the panel's | Over 8° apart for 2 s, GPS's bank says which; or the pod's filter finds it beyond correction | Within 20 s | The bank wrong until then, then the panel's and **PANEL ATT** | `Flights` `flt-pod-drift` |
| As above with no GPS | As above | Over 8° apart for 4 s, no referee | Within 30 s | **ATT DISAGREE**, "Pod and panel differ · fly the standby". The horizon it had stays | `Flights` `flt-att-differ` |
| Both sources gone | No attitude | Both ages | 0.5 s | **ATTITUDE FAIL**, and the turn from GPS | `Flights` `flt-att-both` |
| The panel's found wrong, then the pod's gone | Only a doubted source is left | The doubt is kept | At once | **ATTITUDE FAIL**: the doubted one is not drawn | `Flights` `flt-att-doubted` |
| The magnetometer silent | No field | Its age | 0.5 s | The panel's compass, **PANEL COMPASS** after 5 s | `Flights` `flt-pod-compass` |
| The magnetometer wrong | The heading turned | GPS's heading in a turn, borne out by the panel's compass | The next turn | A wrong heading until then; then **PANEL COMPASS** | `Flights` `flt-pod-compass-turned` |
| The pod moved on its mount after **Set wings level** | A steady lean, the same in every attitude | The two apart, past 8° | At once if so far, else not at all | **PANEL ATT**, or nothing under 8° | None |
| A board fitted another way round than its firmware says | A bank or pitch the wrong way | Only the bench check before it is marked as checked | | Nothing, once so marked, until the two are 8° apart | `PodChecks` (never a mirror image; not sent until marked) |

## Cabin sensors

### Attitude sensor

The BNO085, read by its own task on the panel. The panel takes its raw gyro and accelerometer and works out the attitude in its own filter. [What the instruments read](../../systems/sensors.md#what-the-instruments-read)

**This table is for a pod with no gyro (MK1), where it is the only source.** With an MK1-B it is the backup: each failure here leaves the pod's horizon as it was and is marked **NO ATT BACKUP** (`Flights` `flt-backup-silent`, `flt-backup-frozen`, `flt-backup-zero`, `flt-backup-axis`, `flt-backup-drift`). [The attitude's sources](../../systems/sensors.md#the-attitudes-sources)

| Failure | How it shows | Caught by | How long | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| Silent or unplugged | No reports arrive | The attitude's age limit; the sensor's task reopens the link and wakes the sensor | Horizon gone 0.5 s after the last report; the alert 1.5 s later | Amber **ATTITUDE** over the view; **ATTITUDE FAIL** said once in flight | `RenderScreens` (horizon gone); `Flights` `gnd-attitude-fail` (by hand); `abn-att-climb` (by hand) flies it but checks only that the flight ends safely; `Flights` `flt-att-silent` (the alert within 3 s, the horizon back within 4 s of the sensor) |
| Silent, and the alert is not said | As above, but on the ground, while the start-up checks run (up to 25 s), or after a restart in the air with no airspeed and no fix, when the panel does not know it is flying | The banner only | 0.5 s | Amber **ATTITUDE**, no voice | `Flights` `gnd-attitude-parked` (by hand) for the ground. None for a restart in the air |
| Repeats itself: the link is alive and the numbers do not change | The horizon stops | Both its accelerometer and its gyro the same 100 reports running: its reports are dropped from then, and it is the silent case ([sensors](../../systems/sensors.md#what-the-instruments-read)) | 1 s to be found, the horizon gone 0.5 s later, the alert 1.5 s after that | Amber **ATTITUDE**; **ATTITUDE FAIL** said once in flight | `AhrsChecks` (the sensor's own reports repeated); `Flights` `flt-att-frozen` |
| The gyro reads zero, or one axis sticks | The attitude follows the accelerometer alone and leans in every turn; the turn rate reads zero | **ATT DISAGREE** only | As above | As above | `Flights` `flt-gyro-zero`, `flt-gyro-axis`: **ATT DISAGREE** within 15 s of the turn (6 s as flown). The pitch lags a climb by the filter's 8 s with nothing said |
| A gyro error larger than the filter can learn | The bank or pitch drifts, and with a large error runs away | The gyro beyond correction: the accelerometer refused for 4 s in all while it reads one g, report by report and on a 2 s average, with a speed GPS bears out; or the learned bias held at its limit for 3 s. The attitude is withdrawn. **ATT DISAGREE** for a bank error under that | 5 s from a pitch rate error the turn's push shows (over 1.3° a second at 100 kt); 19 s at 1° a second of bank in the test | Amber **ATTITUDE** and **ATTITUDE FAIL**; or the **ATT DISAGREE** chip | `RenderScreens` (a 1° a second drift); `AhrsChecks` (a 0.3° a second bias is learned; 4° a second is beyond correction in 4.8 s; a turn flown, a turn with a wrong speed, and a nose nodding or swinging with a good gyro are not); `Flights` `flt-gyro-drift` (a pitch rate growing to 4° a second: no **PITCH DOWN** or **STALL**, the horizon gone within 14 s of the start, the pitch up to 13° out before it) |
| No airspeed in a steep dive, and its pull out | The pitch reads low in the zoom | The filter is given the GPS's whole speed for the missing airspeed, and keeps the speed's rate through a sample over 8 m/s². The rate still reads short of a real 7 m/s² | A few seconds | A pitch up to 6° low, unflagged. It was 11° | `RenderScreens` (the speed given); `Flights` `cov-vertical` (under 7°) |
| Bad bytes on the wire | A report of the wrong shape is dropped and counted; a value that is not a number is refused | The parser | At once | Nothing, or the silent case if it goes on | None. This link carries no checksum |
| The sensor restarts in flight | Everything it had is cleared | The reset message | Banner at once; the filter settles in 2 s | **ATTITUDE**, then **ATTITUDE ALIGNING** if the aircraft is turning. That notice has no time limit when no speed arrives | `Flights` `flt-att-restart` (0.3 s without it, no alert); `AhrsChecks` (after a gap of 0.5 to 2 s the attitude is kept and settled fast, in a 45° turn too; after a longer one it is found afresh) |

### Compass

The same chip's magnetometer. The heading is tagged by how good its source is.

| Failure | How it shows | Caught by | How long | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| Reports stop | No magnetic source | The age limit | 0.5 s | The heading tagged **REL**, or amber dashes with the gyro gone too | `InstrumentChecks` (heading sources missing) |
| The cabin's own magnetism: a field too strong or too weak | Both magnetic sources are dropped | The field's size | At once | **REL** | `InstrumentChecks` (sources disagreeing) |
| The chip's heading and the raw field's bearing far apart | The heading is not trusted | The comparison between them | At once | **REL** | `InstrumentChecks` |
| Wrong by less than that, with good quality reported | A wrong heading with no tag; the learned wind is wrong with it | **HDG DISAGREE** against the GPS track, once a turn has told the heading from the wind ([the compass and the track apart](../../systems/sensors.md#on-the-panel)) | Up to 100 s in the test: only a turn tells it | A heading that looks good, then the **HDG DISAGREE** chip | `Flights` `flt-compass` (20°) |

There is no heading alert: the tag is the only notice.

### Cabin pressure sensor

The BMP580 on the panel's own bus, read by the drawing loop. It stands in for the pod's static port, is compared with it, and gives the pressure for true airspeed.

| Failure | How it shows | Caught by | How long | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| Silent while the pod's static is on the tape | The static comparison stops. True airspeed goes, and with it the learned wind and the airspeed check | The age limit. The sensor is found and set up again | 1.2 s | Nothing on the flight display. **ALT DISAGREE** and **IAS DISAGREE** can no longer come | `Flights` `flt-cabin-silent`: nothing shown changes, and nothing says the check is gone |
| Silent while it is the tape's source | No altitude | The age limit | 1.2 s | The tape dashed with amber **INOP**, the vertical speed dashed. Nothing is said | `InstrumentChecks` (both sources gone) |
| Frozen or drifting, with the pod's static healthy | The two sources part | The static comparison, then GPS altitude's change to say which is stuck ([the rule](../../systems/alerting.md#where-each-comes-from)) | 5 s after they part; the choice once GPS altitude has moved | **ALT DISAGREE** on the tape and as a caution | `InstrumentChecks` blocks one source. None in a flight for this sensor. `Flights` `flt-cabin-frozen` (**ALT DISAGREE** in the climb), `flt-cabin-drift` (within 80 s at 4 Pa a second) |
| A drift slow enough to be learned as the offset between the two | Nothing | Nothing | Never | Nothing | None |
| Frozen while it is the only source | The tape stops | Nothing at the sensor. **CHECK ALTIMETER** later, which blames the setting | 30 s or more | A live-looking tape that does not move | None |
| A pressure outside what the air can be | The sample is dropped and the sensor set up again | The range check | At once | Nothing | None found |
| The shared bus sticks | The drawing loop waits on each read. The touch, the backlight, the battery reading and the speaker's amplifiers are on the same bus | Nothing in this code sets a time limit on the bus | **Could not tell** | **Could not tell**: a slow or frozen display | None |

### Light sensor

Used for automatic brightness only, which is off unless chosen.

| Failure | How it shows | Caught by | How long | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| Silent | The brightness holds | The age limit | 1 s | Nothing | None |
| Reads dark when it is not | The screen dims to its floor, 15 % | Nothing | Never | A dim screen in daylight | None |

### GPS receiver

One u-blox receiver. It gives position, track, groundspeed, GPS altitude, the time and date, and its own report of jamming and spoofing. [Position](../../systems/sensors.md#position)

| Failure | How it shows | Caught by | How long | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| Silent | No solutions | The fix's age limit; the panel then searches the receiver's speeds again | 2.5 s | In flight: the **DR** chip, the bar's "DR ± NM", **GPS LOST** said once. Groundspeed and track dashed. An approach path withdrawn after 5 s | `GuidanceChecks` (silence is no fix); `Flights` `std-gps-cruise`, `abn-gps-final`, `flt-gps-silent` |
| No fix, or a 2D fix | The receiver says so | Its own flags | At once | As above; GPS altitude and everything that needs it withdrawn | `GuidanceChecks`; `RenderScreens`; `Flights` `flt-gps-2d` (**TERRAIN N/A** within 12 s) |
| A damaged, cut short or oversize message | Dropped | The message's checksum and length | At once | Nothing, or the silent case if it goes on | `GuidanceChecks` |
| Repeats one solution | Not taken as new | The solution's own time must advance | 2.5 s | As silent | `GuidanceChecks` |
| New times, one frozen position and velocity | Taken as live. The attitude check sees the velocity repeat and stops judging, with nothing said | The position check: the same position eight fixes running while the velocity is 10 kt or more is not a fix ([position](../../systems/sensors.md#position)) | 1.6 s | **GPS LOST**; the position dead reckoned and marked so | `GuidanceChecks`; `Flights` `flt-gps-frozen`; `AhrsChecks` (the attitude check stops) |
| Jammed, and the receiver says so | The flag | The receiver's report, held | 3 s | **GPS INTERFERENCE**, a chip, **TERRAIN N/A**. The position stays in use | `RenderScreens`; `Flights` `abn-jam-final`, `abn-jam-valley` (both by hand) |
| Spoofed, and the receiver says so | The same flag | The same path | 3 s | **GPS INTERFERENCE** | `GuidanceChecks` reads the flag; `Flights` `flt-gps-spoof` (**GPS INTERFERENCE** within 4 s; the position led away is still used) |
| Wrong altitude with no flag | GPS altitude and the altimeter part | [GPS altitude against the altimeter](../../systems/terrain-awareness.md#gps-altitude-against-the-altimeter) | 30 s | **TERRAIN N/A**, or **CHECK ALTIMETER** | `RenderScreens` (900 ft high); `GuidanceChecks`; `Flights` `flt-gps-high` (400 ft: **TERRAIN N/A** within 12 s) |
| Wrong position with no flag | Everything drawn from the position moves with it | A jump of over 100 m and twice the receiver's accuracy between two fixes, beyond what its velocity explains: not a fix until fixes have agreed for 5 s. Nothing for a position led away smoothly with its velocity | At the jump | **GPS LOST** at the jump; the place it then stays at is taken after 5 s. Nothing for a slow walk-off | `GuidanceChecks`; `Flights` `flt-gps-jump` (2 NM), `flt-gps-walk` (40 kt, not found) |
| The receiver restarts | No fix while it searches | Its flags | At once | **NO FIX**, then the satellites it is searching with; dead reckoning in flight | `Flights` `flt-gps-restart` (**GPS LOST** within 4 s, the fix back used). **Could not tell** whether a restarted receiver keeps its settings, and so whether its interference reports go on |
| A wrong date, marked good | Accepted when the year is 2024 or later | Nothing | Never | A wrong airspace expiry and a wrong year for the magnetic model | None |

GPS is also the referee for three other checks. The static vote, the altimeter check and the airspeed check do not look at the jamming or spoofing flag; the attitude check does. [Common causes](common-cause.md#what-the-checks-share)

## The pod

### Static port

The pod's pressure sensor, a BMP585.

| Failure | How it shows | Caught by | How long | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| Silent, with the link alive | The pod marks its pressure old | The pressure's age, on the pod and again on the panel | 1 s | The cabin sensor takes the tape without a step; **CABIN STATIC** 3 s after. The pod must be good for 2 s to take it back | `InstrumentChecks`; `Flights` `flt-static-silent` (the cabin sensor on the tape within 4 s) |
| A blocked port, or a sensor that repeats itself | The two static sources part | As the cabin sensor's frozen row | 5 s after they part | **ALT DISAGREE**; the good source takes the tape | `Flights` `abn-static-desc` (no time checked); `RenderScreens` (under 20 s); `InstrumentChecks`; `Flights` `flt-static-blocked`, `flt-static-drift` (**ALT DISAGREE** within 60 s at 5 Pa a second) |
| A pressure outside what the air can be | Refused on the pod and again on the panel | The range checks | At once | As silent | `InstrumentChecks` |

### Pitot

The pod's differential pressure sensors. MK1 carried one, an MS4525DO, and its firmware is what runs on a pod today. MK1-B carries two on the one pitot and static line, an MS5525DSO and an SDP33: its firmware reads neither yet, and the rows that name MK1-B are as the simulator's pod and `PodAir.h` have them. [Airspeed](../../systems/sensors.md#airspeed)

| Failure | How it shows | Caught by | How long | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| A read fails, or the sensor says its reading is old | The last reading is held, then dropped | The reading's age, on the pod and on the panel | Held 0.65 s on the pod; gone from the tape at 1.5 s | The airspeed dashed. The speed alerts stand down 2 s later | `InstrumentChecks` |
| The sensor reports a fault | Marked failed | Its status | At once | **INOP** | `Flights` `flt-ms5525-silent` for one that stops answering |
| Iced or blocked | The airspeed stops following the aircraft | [The airspeed check](../../systems/alerting.md#where-each-comes-from) against GPS and the learned wind | Under 12 s in the test, iced. Blocked with its drain, only once the aircraft climbs | **IAS DISAGREE**; the speed alerts held back | `Flights` `abn-pitot-climb`; `RenderScreens`; `Flights` `flt-pitot-iced` (within 30 s), `flt-pitot-blocked` (in the climb) |
| Wrong by less than the check's limit: a leak, a bad zero | A wrong airspeed | Nothing | Never | An airspeed that looks good | `Flights` `flt-pitot-leak` (10 kt low, not found), `flt-ms5525-zero` (a zero 100 Pa out: 3 kt at 100 kt and not found; under 73 kt the pod's two sensors are apart and the tape says **INOP**, with no stall alert meanwhile; `PodChecks` for the zero found at rest) |
| Repeats one pressure with a good status | The airspeed stops | On an MK1-B, the pod: a first sensor the same for 5 s is taken for silent, and its second sensor answers in its range (to 93 kt). Not run on the pod yet ([airspeed](../../systems/sensors.md#airspeed)) | 5 s | **INOP** on the tape past the second sensor's range; its airspeed inside it | `PodChecks`; `Flights` `flt-ms5525-stuck` |
| Zeroed in moving air | A wrong zero, kept across power cycles | Refused with a GPS fix that shows movement, and by the pod when the samples are unsteady or far from the factory zero. **Allowed with no GPS fix** | At once | The zero refused, or a wrong airspeed | `InstrumentChecks` (the zero's states). None for a zero in wind without GPS |
| Past the top of its range, 206 kt | No airspeed, in a dive | An MK1-B pod says its sensor is over its range, and how much that is ([sensors](../../systems/sensors.md#the-pod-link)), believed only with GPS speed within 60 kt of it: a sensor stuck at its top would otherwise be a standing **OVERSPEED**. An MK1 pod says nothing | At once | **INOP** on the tape; **OVERSPEED** stays, as the aircraft is at least that fast; **AIRSPEED FAIL** with "Past the airspeed sensor's range · over 206 kt" when nothing more urgent is up | `InstrumentChecks`, `GuidanceChecks`; `Flights` `cov-vertical`, `cov-inverted` |

The panel has no limit on how large an airspeed it will show.

### Laser

The pod's range finder, an LR1200E2. [Laser height](../../systems/sensors.md#laser-height)

| Failure | How it shows | Caught by | How long | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| Silent | No shots | The pod clears the range and starts the laser again | 1.7 s | **INOP**; GPS height in amber after 1 s | `RenderScreens` (no height within 3 s); `Flights` `abn-laser-final`, which checks the landing only |
| No return: water, height, a steep bank | The laser says so | Its own answer; the bank limit | At once | **NO ECHO** or **TILT LIM**; GPS height | `InstrumentChecks`; `Flights` `rl-water` (by hand) |
| A damaged message from the laser | Dropped | The message's checksum, on the pod | At once | As silent if it goes on | None found |
| Repeats one range in new shots | The height stops changing | The same range in 20 shots while the pressure altitude has been 60 ft away for a second: taken for failed ([sensors](../../systems/sensors.md#what-the-instruments-read)). Level, nothing: the range is the height | 60 ft of climb or descent at flying speed | GPS height in the box, amber | `InstrumentChecks` (parked, level, climbing); `Flights` `flt-laser-stuck` |
| A false close return | A low height | One close return is shown in amber and needs a second to stand. A return GPS puts over 600 ft and twice its height above the ground is not believed: GPS height stands in, amber | One shot | An amber height. If it stands: [H-AGL-3](hazards.md#height-above-ground) | `InstrumentChecks` (the amber flag; the return not believed); `Flights` `flt-laser-false` (never on the ground in flight) |
| Wrong but steady: a fouled window, a tilted mount | A wrong height | Nothing: the laser is not compared with GPS height, and wins whenever it measures | Never | A height that looks good | None |

### Outside air sensor

The pod's SHT41. [Outside air temperature](../../systems/sensors.md#outside-air-temperature)

| Failure | How it shows | Caught by | How long | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| Absent, silent, a failed checksum, or out of range | No temperature | The checksum, the range and the age | 3 s | Nothing: true airspeed falls back to a standard day with no flag | `AhrsChecks` (standard-day airspeed); `InstrumentChecks` (checksum, 90 °C, humidity over 100 %); `Flights` `flt-oat-silent` |
| Wrong but in range | A wrong true airspeed, and so a wrong wind | Against the pod's box beside it: 8 °C from the offset learned, for 3 s, is doubted, and the box stands in. A drift of a degree a minute is learned and not found | 4 s in the test | **OAT POD BOX**, amber | `AhrsChecks`; `Flights` `flt-oat-warm` (20 °C at once) |

### The pod's processor and power

An ESP32 module in today's pod. Three tasks: one reads the sensors, one reads the laser, one answers the panel.

| Failure | How it shows | Caught by | How long | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| The sensor bus sticks | Static, airspeed and outside air stop together: they share one bus | Their ages | 1 s | The cabin sensor takes the tape; the airspeed dashed | By hand: `b!` on the pod's USB port; `Flights` `flt-pod-bus` |
| A disturbed write changes a setting of the barometer | Its pressure reads wrong, or not at all. On the bench it read 225 hPa | Its settings, read back with every sample; the sensor is then reset | One sample | Nothing, or the cabin sensor takes the tape if it goes on | `InstrumentChecks` (the comparison). By hand: `b!` |
| A task hangs | Its readings stop, or the pod stops answering | The readings' ages, or the link's silence. The sampling loop and the radio task are watched: one that does not come round in 8 s restarts the pod. The laser's task is not watched; its serial port is opened again when it stays silent | 1 to 3.5 s; the restart within 8 s | As the failed readings, or as the link lost | By hand: `w!` on the pod's USB port |
| The pod restarts | A new session begins | The reply's start-up number changes | **Could not tell** how long the pod takes to answer again; then up to 3 s of **WAIT** | The link lost, then back. The flight display does not tell a restart from a rejoin. The log does: each reply says what started the pod and how many starts nobody asked for | `InstrumentChecks` (the pitot zero is not sent again). None for a restart in flight. `Flights` `flt-pod-restart` |
| Power lost, or the battery runs down | The pod goes silent | An MK1-B says its cell is low under 3.6 V, switches its laser off under 3.5 V and stops at 3.3 V; then the link's silence. An MK1 pod sends no voltage | 1.5 s from the pod's word | **POD BATTERY**, then the laser's height gone, then **POD LOST**. Power lost at once is **POD LOST** alone | `PodChecks` (the switch and the low flag); `InstrumentChecks` (the reply); `Flights` `flt-pod-cell` |

### The pod link

A private Wi-Fi network between panel and pod: the panel asks, the pod answers. [The pod link](../../systems/sensors.md#the-pod-link)

| Failure | How it shows | Caught by | How long | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| A fade of a second | No new replies | Each reading's age | Under 1.5 s | The airspeed held; the altitude from the cabin sensor without a label; the laser's height expires | `InstrumentChecks` (holes of 0.7, 1.5 and 3 s never blank the tape). Every flight flies with holes in the link |
| Lost | No replies | The link's silence | Airspeed dashed at 1.5 s; **POD LOST** about 3 s; **CABIN STATIC** about 4 s | **POD LOST**, said once in flight, "No airspeed or laser height". The panel tries to rejoin for ever | `Flights` `gnd-pod-lost` (by hand); `abn-link-final`, which does not check the alert; `RenderScreens`; `flt-pod-link` (**POD LOST** within 5 s) |
| A reply of the wrong version, with a value out of range or an unknown flag | Refused whole | The reply's checks | At once | **LINK ERR**, then as lost | `InstrumentChecks` |
| A reply of the wrong size | Refused | The size check | At once | **LINK ERR** | None |
| An old reply sent again | Refused: each request carries a random number the reply must echo | That number | At once | Nothing | None |
| A forged reply from a device that holds the network key and takes the pod's address | Believed. The reply carries no signature of its own | Nothing | Never | Whatever the forger sends | None |
| The clock match between pod and panel is lost | The pod's static and laser cannot be timed; the airspeed still can | The match's age, 10 s | 10 s | **Could not tell** from the code read | None |

## Processors and tasks

The panel is one ESP32-P4 with two cores. The drawing loop has one core; everything else shares the other.

| Task | What it does | If it stops | Caught by | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| The drawing loop | Draws every frame; reads GPS, the cabin pressure sensor, the touch and the battery; works out every alert; carries out the phone's commands | The last frame stays on the screen. No alert is worked out. Every age limit stops being judged, because this loop judges them | Nothing | A frozen picture. The phone app keeps a live horizon, which comes from the radio task | None |
| Attitude | Reads the attitude sensor, runs the filter | The attitude goes stale | The age limit | **ATTITUDE**, then **ATTITUDE FAIL**, 0.5 and 2 s | None |
| Pod radio | Asks the pod and takes its replies | The readings go stale | Their ages | **POD LOST** and its consequences | None |
| Terrain worker | The terrain picture, the look-ahead, the map picture, the glide sweep | The picture and the look-ahead go stale | Their ages: 1 s and 1.5 s | The flat grid; **TERRAIN N/A** after its hold | None |
| Card reader | Mounts the card, reads terrain as it is needed, loads the other stores | Terrain already read stays; new ground is not read | The look-ahead's "not read" answer | **TERRAIN N/A** over new ground. Stuck while mounting, the blackbox never starts | None |
| Terrain strip helper | Fills half of each terrain frame for the drawing loop | The drawing loop waits for it with no time limit | Nothing | A frozen picture | None |
| Blackbox writer | Writes the log to the card | Records wait in memory, then the oldest are dropped | Nothing while it hangs | Settings still says **Recording** | None |
| Sound | Feeds the speaker | No further speech: the next phrase waits for ever | Nothing | Alerts on the screen with no voice | None |
| Phone radio | The phone's network and its messages | The app loses the panel | The app's own age limits | "No data from the panel" on the phone | `PhoneLinkChecks` (silence) |
| USB upload | Card uploads over USB, on the ground | The upload stops | The sender | Nothing in flight | None |

**The clocks.** On a drive the operating system's tick stopped on both cores at once, four times, and the interrupt watchdog restarted the panel. The probable cause is a fault known in this chip: a counter of its system timer loses part of its count, so that the tick stops or the panel's time runs backwards. The panel now compares both counters with a third clock and puts back what one lost within about a millisecond, tried on the bench with about 1,000 jumps made on purpose ([Blackbox](../../systems/blackbox.md)). Not seen yet with the fault itself. A jump during a long write to flash may still restart the panel.

**Watchdogs.** The firmware sets none. The chip's standing ones, as the installed build tools configure them, are a 5 s watchdog on the shared core's idle time and a 300 ms watchdog on interrupts. So a task that spins without sleeping on the shared core restarts the panel after 5 s. A task that waits for ever, and anything at all on the drawing loop's core, is seen by neither. Three waits in the drawing loop have no time limit: for the screen's frame signal, for a band of the picture to be copied, and for the terrain strip helper. This is [readiness](../readiness.md) row C-4.

**A crash.** The chip prints the fault, saves a memory dump and restarts. The cause of the last restart, the last six log lines and counts of crashes and brownouts are kept, and shown as an amber dot on the MENU key and lines on the Blackbox tab. The bar at the foot of the flight display says **PANEL RESTARTED**, with how the session ended and the count since power-on, for the start-up checks and 8 s more. It is not an alert and is not said aloud.

**After a restart in flight:**

| Kept | Lost |
| --- | --- |
| The altimeter setting, once it has stood 1.5 s with the finger up | The leg or direct-to being flown |
| Brightness, volume, the aircraft, the mount, the flight plan, recent places | The approach being flown, and a declared glide |
| The last position, saved at most once a minute | The flight director's mode and targets |
| The pairing with the pod and the phone | The learned wind, which takes 20 s to learn again, and the learned offset between the two static sources |

**How long it takes**, measured on the bench from the reset, after a watchdog restart and after a crash: the attitude in 1.6 s, the cabin's static in 1.7 s, the pod's airspeed and laser in 4.7 s, the pod's static in 6.7 s and the start-up checks settled in 7.6 s. GPS data comes in 1.6 s; on the last drive the receiver then reported interference for 27 to 35 s, which a change not yet driven is meant to end. A watchdog restart first waits 0.3 s for the watchdog and about 0.7 s for the memory dump.

The panel always comes back on its own sensors, on the flight display. The screen draws within about half a second on the bench; the filter takes 2 s to settle; in a turn the horizon is withheld as **ATTITUDE ALIGNING** until it has settled and a speed has arrived. `Flights` `gnd-reboot` (by hand) darkens the panel for 2 s in a 25° turn: the attitude is back within 3 s of the airspeed and never more than 3° wrong in bank.

## Memory

| Failure | How it shows | Caught by | The pilot sees | Test |
| --- | --- | --- | --- | --- |
| The large memory is missing or fails at power-on | The picture's buffers cannot be made; the panel stops and restarts, again and again (**Inferred** from the code, not tried) | Nothing | A dark screen | None |
| No room for the terrain's memory | Terrain is switched off | The check where it is asked for | The flat grid; **TERRAIN N/A** in flight | None |
| No room for the blackbox, the phone link or a sound clip | That function is left out and the panel runs on | The check where it is asked for | Nothing on the flight display | `RenderScreens` (the blackbox without a card, not without memory) |
| Memory runs low in flight | A later request fails | Free memory is logged every 3 s. There is no limit and no notice | Nothing until something fails | None |
| A task runs past its stack | The chip's guard stops the panel and restarts it | The guard | A restart | None |

## The SD card and the data stores

The card is mounted once at power-on and never again.

| Part | Failure | How it shows | Caught by | The pilot sees | Test |
| --- | --- | --- | --- | --- | --- |
| The card | Absent, or unreadable at power-on | No stores | The mount | **NO CARD** in Settings; the flat grid; **TERRAIN N/A** in flight; the blackbox in memory only | `RenderScreens` (no card) |
| The card | Pulled out or failed in flight | Reads fail and are asked for again, for ever. Terrain already read stays | Nothing notices the card has gone | **TERRAIN N/A** over ground not yet read; after 30 s of failed writes, the blackbox's **Card error** and the amber dot | None |
| The card | Slow | A read over 0.4 s is logged. The drawing loop never waits for the card | The log | A coarser picture for a moment | None |
| Terrain store | Its description file is wrong or damaged | Refused | The file's fields | **TERRAIN FAIL**, said once in flight | `RenderScreens` sets the failed flag. None feeds a damaged file to the reader |
| Terrain store | A damaged block that still reads | Used as terrain. Each file's first four bytes are checked and nothing else: no checksum | Nothing | Ground drawn, and watched for, where it is not | None |
| Terrain store | A file of the store missing | Read as open water at sea level | Nothing | Sea where there is land, and no terrain alert there | None |
| Obstacles and runways | Missing | No obstacle alerts, no runways | Nothing. No date in the file is checked | Nothing | None |
| Obstacles and runways | Damaged | Refused when its header or count is wrong; no checksum | The header | Nothing | None |
| Airspace | Damaged or cut short | Refused | Its header and structure, and the CRC-32 of its counts, dates, records, names and outlines | **NO AIRSPACE DATA** on the map, and no airspace | `AirspaceChecks` (ASP-040, ASP-041); `RenderScreens` for the map's words (ASP-009) |
| Airspace | Written before the checksum (version 1) | Read; said to be not sealed | Its header and structure only | **No checksum** in amber, in Settings | `AirspaceChecks` (ASP-042). None reads the Settings row |
| Airspace | Missing | None loaded | Nothing | **NO AIRSPACE DATA** on the map. Nothing on the flight display | `RenderScreens` (ASP-009) |
| Airspace | Expired | Flagged, when GPS has given a date | The date | **DATA EXPIRED** on the strip, **AIRSPACE DATA EXPIRED** on the map, the date in amber in Settings | `AirspaceChecks` (ASP-043); `RenderScreens` (ASP-025, ASP-009). None reads the Settings row |
| Approach pack | Damaged | An airport or an approach that fails its bounds is refused; no checksum | The bounds | The approach is not offered | `ApproachChecks` reads a good pack. None reads a damaged one |
| Approach pack | Out of date | Its cycle is shown. Nothing compares it with the date | Nothing | A cycle label | None |
| Navigation database | Out of date | Built into the firmware; its date is shown. Nothing compares it with the date | Nothing | A date in Settings | `NavDataChecks` checks the built-in tables. None for age |
| Magnetic model | Out of date | Flagged | The date | "Model expired" in Settings | `MagChecks` |
| Blackbox files | A write fails, or the card is full | Tried again for 30 s, then given up | The writer | **Card error** on the Blackbox tab; the amber dot | None. `RenderScreens` covers the writer falling behind |
| USB disk mode | Chosen in flight | Refused when the airspeed or the groundspeed shows flight. With neither known it is allowed, and then the whole screen is the USB page until a restart | The speed gate | The USB page in place of the flight display | None |
| A card upload | Damaged on the way | Refused: the whole file is checked before it replaces the old one | A checksum | The old file stays | `PhoneLinkChecks` (packs unsigned, from a stranger, replayed, in flight) |

## Display and touch

| Failure | How it shows | Caught by | The pilot sees | Test |
| --- | --- | --- | --- | --- |
| The screen fails to start | The panel stops and restarts | The start-up call | A dark screen, restarting | None |
| The screen stops being refreshed | The drawing loop waits for a frame signal that never comes | Nothing | A frozen or blank picture | None |
| The picture freezes with the screen alive | See the drawing loop, above | Nothing | A frozen picture. Nothing on the flight display moves by itself except what the sensors move | None |
| The backlight fails | Dark | Nothing: the brightness is a command on the shared bus with no reading back | A dark screen, with the voice still working | None |
| The touch controller is absent at power-on | A failed start-up check | The start-up check | "Touch controller not found". **Inferred:** the backlight may then stay dark, because the code that raises it is skipped; not tried on hardware | None |
| The touch dies in flight | No key answers | Nothing | Every control is lost: there are no keys. The altimeter setting can no longer be changed, except from a paired phone | None |
| A touch that sticks | A key held: a plus or minus key repeats with no limit | Nothing | A setting or a target running away | None |
| A touch nobody made: water, a sleeve | A key pressed | A lift needs 50 ms of quiet; a second finger is ignored | A page or a setting changed | `Flights` `sys-warn-*` (by hand) press keys under a warning. None for a touch nobody made |

## Audio

| Failure | How it shows | Caught by | The pilot sees | Test |
| --- | --- | --- | --- | --- |
| The sound output fails to start | Speech is switched off | Logged. It is not one of the start-up checks | Nothing | None |
| An amplifier does not switch on | Silence | Tried again while a phrase plays; no reading back | Alerts with no voice | None |
| The speaker or its wire fails | Silence | Nothing. Choosing an **Alert volume** in Settings, Flight says "Audio check" for the pilot to hear | Alerts with no voice | None |
| The sound task stops | Silence after the phrase in hand | Nothing | Alerts with no voice | None |
| The volume is Off | Cautions are not said | By design: warnings are still said at Low | The volume shown in amber | `Flights` `sys-mute` |

## Power

The panel runs from USB power, or from one lithium cell on its battery socket, charged from USB by the board's own charger. A small controller on the board reports the battery.

| Failure | How it shows | Caught by | The pilot sees | Test |
| --- | --- | --- | --- | --- |
| USB power is lost | The cell carries on | The controller's report, read every 2 s | A change of words on the Systems row in Settings. Nothing on the flight display | `InstrumentChecks` (the report's states) |
| The cell runs low | The controller says so | Its report | **Low** on the Systems row in Settings. No alert, no voice, nothing on the flight display, and the firmware does not dim or shed anything to last longer | `InstrumentChecks` (the low state). None for a notice, since there is none |
| The battery report goes stale | No reading | Its age, 5 s | "No reading" in Settings | `InstrumentChecks` |
| The voltage sags | The chip's own detector restarts it | The detector | A restart, recorded as a brownout; the amber dot | None |
| Power is lost | Dark | A dark screen tells itself | Nothing. After power returns: see the restart, above | `Flights` `gnd-reboot` (by hand) |

How long the panel runs on its cell has not been measured: **Not verified**. The pod's power is in [its own table](#the-pods-processor-and-power).

## Clock

There is no clock chip and no kept time. The time and date come from GPS alone, and count only while the fix is fresh. Everything else is timed from the seconds since power-on.

| Failure | How it shows | Caught by | The pilot sees | Test |
| --- | --- | --- | --- | --- |
| No time from GPS | No arrival times; the airspace expiry is not judged; the magnetic model takes its year from the last saved fix or the database | The time's validity flags | A turn cue in place of the arrival time; an expired airspace store not flagged | `GuidanceChecks` (a fix with no clock) |
| A wrong date marked good | Accepted when the year is 2024 or later | Nothing | A wrong expiry | None |
| The blackbox's session time | Set once from the first good time and never corrected | Nothing | Nothing in flight | None |

## Software faults

**A frozen task** is in [Processors and tasks](#processors-and-tasks): the attitude task, the pod radio and the terrain worker are caught by the ages of what they produce, and the drawing loop, the strip helper, the blackbox writer and the sound task are caught by nothing.

**A crash and restart in flight** is in the same section.

### Stale values

The third software fault is an old value shown as live. There is no single guard. Each value carries the time it arrived, and the drawing loop drops it past its limit:

| Value | Dropped after |
| --- | --- |
| Turn rate | 0.2 s |
| Attitude, heading, load | 0.5 s |
| Pod static | 1 s |
| Terrain picture | 1 s |
| Cabin static | 1.2 s |
| Airspeed, vertical speed, the look-ahead's answer | 1.5 s |
| GPS fix, groundspeed, track, time | 2.5 s |
| Outside air temperature, the map's profile | 3 s |
| Jamming and spoofing flags | 3.5 s, after which they read as clear |
| The glide's answer, the battery | 5 s |

Three limits on this:

- **Each limit checks when the value arrived, not whether it changed.** A source that keeps sending the same number passes every one of them.
- **The drawing loop judges them all.** When it stops, nothing does.
- **Some values have no limit:** the learned wind, the Blackbox tab's **Recording**, the phone radio's state on the Phone page. The dates of the navigation database, the obstacles and the approach pack are shown and never judged.

`InstrumentChecks`, `GuidanceChecks` and `RenderScreens` test most limits one by one. No test stops each source in turn and watches its figure leave the screen.

## Failures with no test

The work order for new fault-injection tests, most serious first within each group. Each needs either a new switch in the simulator's [fault list](../../systems/simulator.md#faults) or a damaged file fed to a reader.

Since December 2026 each simulator fault has a flight of its own (`flt-`, [the faults](../../systems/simulator.md#faults)), so the list is shorter by the attitude sensor repeating itself, a stuck and a silent gyro, a pitch drift, the sensor restarting, a heading 20° out, the cabin and pod static sensors silent, frozen and drifting, a pitot 10 kt out, the laser's false and repeated returns, the outside air wrong, a position jumping, walking off and standing still, the spoofing flag, and the pod restarting and its bus stuck. Several of those flights record that nothing finds the fault: they are the limits in the tables above, not tests passed.

**Attitude and heading**

1. A panel restart in the air with no airspeed and no fix: **ATTITUDE FAIL** is never said

**Air data**

2. A pitot zeroed in wind with no GPS fix
3. What a laser return that GPS cannot tell from the ground (within 600 ft and half the height) does to the stall and terrain alerts

**GPS**

4. A jammed receiver while the static vote, the altimeter check and the airspeed check are deciding
5. A wrong date marked good

**The pod and its link**

6. A reply of the wrong size, a replayed reply, a forged reply
7. MK1-B's own firmware: its two airspeed sensors and its cell guard run only in the simulator's pod and `PodChecks`

**The panel**

8. Each task halted in turn, the drawing loop first ([readiness](../readiness.md) C-4)
9. A crash in flight on the bench, timed to the attitude's return; `gnd-reboot` moved into the desktop checks
10. Memory refused at each place it is asked for, and memory running low in flight
11. The card pulled in flight
12. A damaged terrain block, a missing terrain file, a missing obstacle file
13. A damaged approach pack and an out-of-date one; an expired airspace store
14. The screen not refreshed; the backlight failed; the touch controller absent at power-on
15. A stuck touch and a touch nobody made
16. The sound output failed at power-on, and the sound task halted
17. The cell running low in flight; the voltage sagging
18. The shared bus stuck
19. The simulator and USB disk mode chosen in flight
20. Every source stopped in turn with its figure watched off the screen

**Flights that inject a fault and check too little**

21. `abn-att-climb`: checks only that the flight ends safely (`flt-att-silent` checks the alert)
22. `abn-laser-final`: checks only the landing
23. `abn-link-final`: does not check **POD LOST** (`flt-pod-link` does)
24. `abn-static-desc`: no time limit on **ALT DISAGREE**
25. By hand only, so not run on every change: `gnd-attitude-fail`, `gnd-pod-lost`, `gnd-reboot`, `abn-jam-final`, `abn-jam-valley`, `abn-baro-app-100`, `abn-baro-app-300`, `abn-engine-mtn`

## What could not be told from the code

- **The chip's watchdog, crash and brownout settings for the build tools the sketch names.** They are set by the tools, not by this repository. The settings read were version 3.3.12's; the panel's sketch names 3.3.4 and the pod's 3.3.13.
- **Whether a stuck bus stalls the drawing loop**, and for how long. The firmware sets no time limit on the bus; the tools' default was read as 50 ms a transaction.
- **Whether the attitude sensor's library can block its task, or passes on a repeated time stamp.** The library is not in the repository.
- **Whether the screen can stop producing its frame signal**, and what it shows when it does.
- **Whether the backlight is fully dark at its zero**, and so whether a missing touch controller leaves a dark screen.
- **Whether a hung card command blocks the pod's radio.** The two share one interface inside the chip's driver.
- **Whether the board's power controller cuts anything off by itself**, whether the cell protects itself, and how long the cell lasts.
- **How long a crash takes** from the fault to the restart, with its memory dump, and so the true time to the attitude's return in flight.
- **How long the pod takes to answer after a restart**, and how its sensors behave as its supply falls.
- **Whether a flight pod has its own network key.** Without one it uses the bench key that is public in this repository.
- **Whether the GPS receiver has backup power**, and so what it remembers after a restart.
- **What the pilot sees when the clock match with the pod is lost** while the link stays up.
- **How each sensor chip itself fails.** That is in their data sheets, not in the code.
