# Requirements not yet proven

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

Every numbered requirement that the tests do not prove in full, with what is missing. [Requirements and their tests](requirements.md) says what the numbers and the words mean, and holds the counts. This page is the work list for row B-2 of [readiness](readiness.md#b-software).

- **In part**: tests prove a part of the rule. The row says which part is left.
- **No test**: nothing would fail if the rule were broken.
- **A test:** in a row is a small test that would prove it. "Needs the real pod" or "the real panel" means the code is in a file the desktop checks do not build, so the proof is a bench test.

The desktop checks hold this list to the tests: a requirement that is not proven in full and is missing here fails them, and so does a row whose requirement has since been proven. When a test is written, tag it, take the row out, and run `python tools/trace.py --write`.

The rows were written on 2026-12-10 by reading each test against its rule. The tests written that day were each seen to fail with their rule broken; the older ones were not, so a row can be wrong in either direction. [The last section](#where-the-firmware-and-its-page-disagree) holds the one place left where the firmware does not do what its page says.

## Sensors

The rules are on [Sensors](../systems/sensors.md).

| Requirement | Stands | What is missing |
| --- | --- | --- |
| SNS-001 | In part | That the real BNO085's reports feed it: firmware/panel/CabinSensors.cpp is not built by the desktop checks. Needs the real panel. |
| SNS-002 | In part | Which speed is given: true airspeed from the pod, GPS groundspeed without it (firmware/panel/AirFeed.h). |
| SNS-003 | In part | The drawing: that the pointer stays under the zenith and the bar is beneath it. Pictures only. |
| SNS-004 | In part | That the circle sits on the flight path. The test holds only that it is there above 20 kt over the ground and gone below. |
| SNS-010 | In part | Said once, shown 8 s, and waiting behind a higher alert (firmware/panel/PanelActions.h). |
| SNS-011 | In part | The chip (drawing). |
| SNS-012 | In part | The 2 kt of speed accuracy, a 3D fix against a 2D one, and jamming (firmware/panel/PanelActions.h). |
| SNS-017 | In part | The drawn pixels are not read. The checks hold the bar's length as it is worked out: six seconds of turn up to 3° a second, a third as much for each degree past it, never off the strip. |
| SNS-018 | In part | Where the two marks are drawn. Pictures only. |
| SNS-019 | In part | Which side of the mark it is written on is a picture. |
| SNS-022 | In part | The amber words CABIN STATIC at the foot of the tape are drawn from this flag and not asserted. |
| SNS-025 | In part | The 50 ft, the 5 s and the 3 s, and the amber words on the tape. |
| SNS-028 | In part | LASER in green: the word and its colour are drawn, not asserted. |
| SNS-030 | In part | That not expected is drawn grey and expected amber (FlightScreen.h's AGL box). Pictures only. |
| SNS-031 | In part | That it is never taken from dead reckoning or the last position with terrain there: FlightScreen.h's `if (s.gpsAlt)` has no check. That the laser's state word shows instead is drawn only. |
| SNS-034 | In part | That the store is the top of trees and buildings smoothed to 90 m: that is the terrain data's making, not checked here. |
| SNS-037 | In part | That it is not shown on the ground, and that after landing it is kept for the glide: no check lands and looks. |
| SNS-038 | In part | That the headwind's figure is under the left wing and the crosswind's under the right (drawing). |
| SNS-042 | In part | Once each time it stops for 10 s: by reading, tests/RenderScreens.cpp passes whether or not the stop stores anything (see odd). |
| SNS-043 | In part | Synthetic vision from it, and Direct to: pictures only. Until the fix arrives: nothing asserts the label goes. |
| SNS-046 | In part | The outside view: that synthetic vision gives way to the plain grid and the DR chip shows (flightChips, FlightScreen.h) is not asserted. |
| SNS-050 | In part | The 3 s from below (that 1 or 2 s does not raise it), that it sounds once, and spoofing: only jamming is flown. |
| SNS-051 | In part | The amber chip, and GPS INTERFERENCE's 8 s. |
| SNS-052 | In part | That the GPS page shows the warning: a saved picture only. |
| SNS-053 | In part | What the receiver then does with it, and that without WAAS the fix carries on. Needs the real receiver. |
| SNS-054 | In part | That firmware/panel/CabinGps.cpp, not built by the desktop checks, tells the receiver what `ReceiverPlan` decides, in RAM only, and clears it from the battery-backed memory at start-up. Needs the real panel. |
| SNS-055 | In part | The live values and raw readings in the panes: pictures only. The USB CSV stream is in panel.ino, not built here. |
| SNS-056 | In part | The 15 degrees closer than between 10 and 23. That the mount is saved and relative yaw zeroed, and that Reset returns to the sensor's own axes: the reset's second tap is never made. |
| SNS-057 | In part | The save itself, which needs the real panel, and the card's other states. |
| SNS-058 | In part | The 2 kt: nothing tries 1 or 3 kt. The confirm tap: no check makes it. |
| SNS-060 | In part | That a saved pod reconnects on its own (PodRadio.cpp), and Forget with the pod offline: the pod is linked in the scene. |
| SNS-061 | No test | The hose's sense is in the pod's reading of the ASPD-4525 (pod.ino), not built by the desktop checks. Needs the real pod. |
| SNS-062 | In part | The 10 Hz (pod.ino), the median of three (no test fails without it) and the 140 ms from below. |
| SNS-064 | In part | That the pressure shown is the one before filtering: the pod's side, which the desktop checks do not build. |
| SNS-067 | In part | That a device fault, an out-of-range count and a zero in progress are each reported as that: pod.ino. Needs the real pod. |
| SNS-068 | In part | The 450 ms: nothing holds -13 Pa for 400 or 500 ms. The -10 Pa line itself. |
| SNS-069 | In part | That two are not: no assert between the second and third. |
| SNS-070 | In part | The address 0x44 and the bus: pod.ino. That the BMP585's temperature is not used for the outside air has no check. Needs the real pod. |
| SNS-071 | No test | The once-a-second request and the read on a later loop are in pod.ino. Needs the real pod. |
| SNS-072 | No test | That a pod with no SHT41 never sets the flag is in pod.ino. The panel's side (no reading, the standard day) is SNS-075's check. Needs the real pod. |
| SNS-077 | No test | A rule about what is not done; nothing checks that humidity feeds no alert. **A test:** A source check like InstrumentChecks' alert-table one: outsideHumidity is read only in AirFeed.h, PanelSettings.h and BlackboxFeed.h. |
| SNS-078 | In part | The pod's side: continuous mode, and a sequence number and UART time for each complete reply (pod.ino). Needs the real pod. |
| SNS-080 | In part | The period shorter than the turnaround, and the probe timed out (probeMs 0): half the period. |
| SNS-083 | In part | The 0.32 s: a time constant from about 0.1 s up passes. Filtering over the actual sample interval: every shot is 100 ms apart. |
| SNS-084 | In part | The 8 ft (only between about 1 and 35). Amber: the flag's colour is drawn. |
| SNS-091 | In part | 2.5 intervals plus 100 ms between the limits: rangeLifetime(100) is 350 by the formula and by the limit alike, and no other period is tried. |
| SNS-092 | No test | The USB g report is in panel.ino, not built by the desktop checks. Needs the real panel. |
| SNS-093 | No test | The access point is made in pod.ino. PodLink.h's channel and name are used as given; RenderScreens only writes TH-Pod- names into a list. Needs the real pod. A static_assert(PodLink::channel == 6) in InstrumentChecks would pin the shared constant only. |
| SNS-094 | No test | Saving the address is in PodRadio.cpp; the desktop's selectPod is a stub that keeps the name. Needs the real panel. |
| SNS-095 | In part | The wrong size, the words LINK ERR and SEEK POD, and that an older pod does not answer: PodRadio.cpp and pod.ino. Needs the real pod and panel. |
| SNS-096 | In part | That the reply echoes the request's challenge and the panel checks it: PodRadio.cpp and pod.ino. |
| SNS-097 | No test | The radio's handling of silence is in PodRadio.cpp and pod.ino. Needs the real pod and panel. |
| SNS-098 | No test | The pod's deauthentication and the rejoin are in pod.ino and PodRadio.cpp. Needs the real pod and panel. |
| SNS-099 | No test | abandonMs (PodRadio.cpp) and the power-save setting are in PodRadio.cpp. Needs the real panel. |
| SNS-101 | No test | The USB p report is in panel.ino. Needs the real pod and panel. |
| SNS-102 | In part | The 15 ft (between 3 and 30), and the 200 ft fault limit: nothing puts the sensors that far apart. |
| SNS-103 | In part | That nothing is sent before the confirm tap: the checks never look at the request. |
| SNS-104 | In part | The 250 ms, the 0.6 s and the 8 m/s^2: no check of ImuProcessor's speed rate. |
| SNS-105 | In part | The 50 ft and the minute of learning. |
| SNS-106 | No test | The pulse burst is in CabinSensors.cpp. Needs the real panel, and a BNO085 that starts deaf. |
| SNS-107 | No test | The single channel is set in PodRadio.cpp and the 2 s release in pod.ino. Needs the real pod and panel. |
| SNS-108 | In part | The figures: 150 ft moved, a third and 60 ft, 150 ft out, 3 s. A stuck cabin sensor. The return to the pod once they agree. StaticVote has no desktop check, and RenderScreens.cpp passes whichever sensor is on the tape. |
| SNS-109 | In part | That the hold is what keeps IAS DISAGREE told in the flight: abn-pitot-climb's iced airspeed falls under the 40 kt floor within seconds, so the flight would pass without it. |
| SNS-110 | In part | The minute: the speed comes a few seconds after alignment, nothing tries later than 60 s. |
| SNS-111 | In part | The words ATTITUDE ALIGNING and the line under them, in ice; that it is not said and ATTITUDE FAIL is not raised (not in the flight's list of alerts); that the tapes, heading and track stand. The flight only prints how long it said aligning. |
| SNS-112 | In part | The 2 degrees a second and the fifth of a second. That still or straight the horizon shows at once: no check times it. |
| SNS-113 | No test | No test flies with the pod's static port lost and checks true airspeed then takes the cabin's pressure. |
| SNS-118 | No test | `RenderScreens` saves `live-oat-pod-box` with the stand-in set by hand; nothing reads the word drawn, its colour, or where the scale stops. |
| SNS-119 | No test | No scene draws the airspeed tape for a pod that never had an SHT41 and checks nothing is written at its foot. |
| SNS-121 | In part | The SHT41's figures and a stand-in's source, in Systems, Outside air, are read back; the stand-in's figure is not. |
| SNS-122 | In part | The ENV record is checked with the SHT41 reading; no test logs while a stand-in serves to see its figure kept out. |
| SNS-132 | In part | `GuidanceChecks` holds which model is wanted; that CabinGps.cpp sends the airborne one to both memories at start-up and a car's to RAM only is not built by the desktop checks. Needs the real panel. |
| SNS-133 | In part | `GuidanceChecks` holds when the position is wanted and the frame built; that CabinGps.cpp sends it once, on the first report after start-up, and what the receiver makes of it, need the real panel and receiver. |
| SNS-134 | No test | Set by CabinGps.cpp, not built by the desktop checks. A test: read CFG-ANA-USE_ANA back with UBX-CFG-VALGET after start-up, on the real panel. |
| SNS-145 | No test | The watchdog is set and fed in pod.ino. Needs the real pod: `w!` over its USB stops the loop, and the pod must start again within 8 s and say `task watchdog`. |
| SNS-146 | No test | The bus is cleared and watched in pod.ino. Needs the real pod, with its data line held low and let go. |
| SNS-147 | No test | The laser's port is opened again in pod.ino. Needs the real pod, with the laser's line taken off and put back. |
| SNS-148 | In part | That the pod fills in its start, its unasked starts, its loop's step and its bus's count: pod.ino. Needs the real pod. `RenderScreens` holds that the panel's log says each as the reply gives it. |
| SNS-164 | In part | The comparison is tested; that pod.ino and CabinSensors.cpp reset the sensor and refuse the reading is not built by the desktop checks. Needs the real pod: `b!` over its USB, and the pressure must come back by itself. |
| SNS-165 | In part | `AhrsChecks` holds that the helper takes every frame waiting up to its cap; that CabinSensors.cpp's task calls it is not built by the desktop checks. Needs the real panel: over a drive with the terrain shown, the log's `HLTH` buffer count (`Full`) should stay near zero. |
| SNS-169 | In part | `GuidanceChecks` holds the request and the reading of the receiver's report, the spoiled frames counted and the minute's line; that CabinGps.cpp turns NMEA off and asks once a second is not built by the desktop checks. Needs the real panel: `n` over USB, the NMEA count standing still and the report's age under 2 s; then, on a drive, the receiver's reports reaching the panel over 99 % of the time. |

## Alerting

The rules are on [Alerting](../systems/alerting.md).

| Requirement | Stands | What is missing |
| --- | --- | --- |
| ALR-001 | In part | That it is drawn in one place under the aircraft symbol; across the other alerts 'one at a time' rests on the code having a single alerts.text, which no check states. |
| ALR-002 | In part | That it goes below first and above only with no room, that its line moves with it, and that it glides rather than jumps. |
| ALR-003 | In part | The colours (red, amber, ice blue): no check reads the banner's colour. |
| ALR-005 | In part | For the cautions outside the attitude set, that no banner gives an instruction in words: nothing checks the wording. |
| ALR-006 | No test | The flash is drawing only (FlightScreen.h drawAlerts: `warning && age < 440 && (age / 110) % 2 == 0`). tests/RenderScreens.cpp sits under a comment about the flash but asserts only `alerts.since == millis()`. Searched RenderScreens.cpp, Flights.cpp and tests/flights for 'flash', 'since' and pixel reads of the banner: none. |
| ALR-007 | In part | That the cue is drawn as three red chevrons on each side, lit in turn: no check reads the drawing. |
| ALR-009 | In part | The case with the director's own escape on, end to end. |
| ALR-019 | In part | The 8 s of GPS INTERFERENCE, ATTITUDE FAIL and ATT DISAGREE: no flight the checks fly raises them. |
| ALR-020 | In part | That the mark is drawn, and where (a row of the alert list at the top left, a flag at the foot of a tape): the checks read state variables, not the display. |
| ALR-021 | In part | That every caution and advisory has a line is held for the ones a saved scene or a flight shows, not for each by name; and that each line gives the figures the panel judged by. |
| ALR-022 | In part | Only the lines that come up in a saved scene or a flight are read. |
| ALR-024 | In part | An open director card (a target sheet): no sys-warn flight opens one before the warning. |
| ALR-025 | In part | That the strip shows the banner and its line on a dark plate as wide as they are (drawing), and that the ShowFlight target, found, takes the pilot back when pressed. |
| ALR-026 | No test | No check looks at the map's own alert or the altimeter card's. sys-warn-map and sys-warn-baro (tests/flights/Systems.h pageOverWarning) only assert the strip on the four full pages, which leaves these two out. Searched TerrainScenes.cpp and RenderScreens.cpp for the map's alert placement: the scenes only record `sceneAlert`. |
| ALR-027 | In part | That the code chooses in the table's order: PanelAlerts::decide is not compared with it. The step-down ALTITUDE is chosen above ATTITUDE FAIL, the disagreements, POD LOST and the attitude cautions, which is not its place in the table: a choice for the owner ([below](#where-the-firmware-and-its-page-disagree)). |
| ALR-047 | In part | The laser's line and "Ground ahead": no flight the checks fly shows either. |
| ALR-049 | No test | No check reads OBSTACLE's line. Searched tests for 'Obstacle ahead' and 'clearance': none. **A test:** In zoomAtTower (tests/flights/Climbs.h), where OBSTACLE is raised by the CN Tower: one expect that a DETAIL event holds "ft clearance". |
| ALR-061 | In part | The 1.5 s, the exceptions for power-on's alignment and for aligning in a turn after a restart, and the ATTITUDE flag afterwards (gnd-attitude-fail takes a picture named `flag` and asserts nothing about it). |
| ALR-066 | In part | "In flight", and the marks under the speed tape (drawing). |
| ALR-069 | In part | The 1.5 s, 'once it has answered', and POD LOST drawn on the speed tape and the height box. |
| ALR-081 | In part | That it is drawn as one steady amber chevron each side: drawing, read by no check. |
| ALR-083 | In part | The line when GPS sides with the pod's port. No test sets that up, so a line that always said "cabin" would pass. |
| ALR-088 | In part | The spoofing line on a final, "Spoofing indicated · approach path withdrawn". |
| ALR-114 | No test | The fade and the pill's colour are drawing only (FlightScreen.h drawAlertDetail). The checks call alertDetail() for the words and wait 500 to 800 ms 'for the fade' without reading it. Searched tests for the pill, its colour and its fade: none. |
| ALR-115 | In part | The 0.15 s, the app's fade (only what the panel sends it, `boxUpset`, is checked), and the other five warnings by name (OVERSPEED, PITCH UP, PITCH DOWN, ROLL RIGHT, UNUSUAL ATTITUDE). |
| ALR-116 | In part | That the modes are the ones set before, and the 0.6 s of the fade back. |
| ALR-118 | No test | Drawing only (FlightScreen.h: the sky pointer is drawn after the banner when the bank is past 110 degrees). ups-inverted and attitudeSweep draw it and assert nothing about it. Searched tests for the sky pointer and the banner's place when inverted: none. |
| ALR-121 | No test | BlackboxFeed.h writes "Airborne" and "On the ground"; no check reads them. blackboxThroughFlight (tests/flights/Systems.h) reads the log back for alerts only. Searched tests for "Airborne" and "On the ground" as log notes: none. |
| ALR-123 | In part | That the speed given is the profile's stall speed with landing flap: the wiring in PanelActions.h is not asserted. |
| ALR-128 | In part | The 3 s, and that the state reads 'not known' meanwhile. |
| ALR-134 | In part | That the speed fed as the one flown is V<sub>Y</sub> in the climb and V<sub>REF</sub> on an approach (firmware/panel/PanelActions.h). The figures themselves are held. |
| ALR-138 | In part | That the path is GPS's climb against the true airspeed (nothing asserts the figure fed as pathDeg), and the fall back to the vertical speed without GPS. That the flight fails on the vertical speed's path was taken from the page's Decisions, not run. |
| ALR-144 | No test | PanelActions.h (`atMinimums`) has no check of its own. flyArrival's 'a stable approach raised …' (tests/flights/Arrivals.h) would catch an ALTITUDE on a landing only if the director were holding the minimums when the landing began, which no flight sets up or asserts. stepDownEarly ends at the minimums without landing. |
| ALR-146 | In part | The tape's amber value and the words under it (drawing). |
| ALR-148 | In part | That nothing feeds APPROACHING STALL on the live sensor path: a statement about the code that no check holds. |
| ALR-149 | In part | The conditions that stand the terrain alerts down: the glide's last 2 NM to its field, and under 1,000 ft with no field in reach (firmware/panel/PanelActions.h). |
| ALR-150 | In part | That it raises nothing else of its own: a statement about the code (PanelActions.h is the one place) that no check holds. |
| ALR-152 | No test | The chime is in PanelSound.cpp, which the desktop checks do not build (RenderScreens.cpp stubs `playChime() {}`). The page's own Decisions say it is checked on the bench only. |
| ALR-154 | No test | The serial command and the PANEL SOUND lines are in panel.ino, which no desktop check builds. Searched tests for 'PANEL SOUND' and the S command: none. |
| ALR-183 | In part | The limits of the offer: only under those five alerts, below 1,000 ft, at 300 fpm down or more, and not otherwise (the flight uses the firmware's own offersLandingHere() to decide when to tap). |
| ALR-184 | In part | The tap that sets it, end to end. |
| ALR-157 | In part | That a chip is drawn at the top right, and that a tap on it ends it. |
| ALR-158 | No test | PanelActions.h end it three ways; no check takes any of them. gnd-engine-here stops 60 ft up with it still on. Searched tests for landingHere: that one expect. |
| ALR-159 | In part | The four levels, one tap each, and "Audio check" said at the level chosen (the desktop stubs for the chime and the phrase count nothing). |
| ALR-182 | In part | 'At Low' (the harness asks only whether spokenLevel is not zero), the amber Off with 'Warnings still at Low' under it, and the chimes and ticks. The harness repeats panel.ino's serviceSound rather than running it. |
| ALR-162 | In part | The 18 px, the 10 px before it changes side, below before above, and the 150 ms glide. |
| ALR-167 | In part | The slow part's 3 s as a figure. |
| ALR-171 | In part | That the clip says "Too low" twice is the clip's: the checks show the banner is given TOO LOW's clip, not what it says. |
| ALR-172 | In part | `std-too-low` (by hand) flies into it and reads the distance and height it came up at; nothing reads the line's words, "over the runway" against "above ground", or its figures' steps. |
| ALR-176 | In part | The result is shown until it has been up 4 s; that it is said once is not checked. |
| ALR-177 | No test | No scene runs the pilot's test and reads the line under **TERRAIN TEST OK**. |

## Terrain awareness

None in this scheme: TER-001 to TER-114 were retired on 2026-12-10, when the terrain alerting was rewritten to TSO-C151c Class C. Its requirements are TR-1 to TR-35 in [Terrain requirements](../systems/terrain-requirements.md), each with the check that shows it.

## Airspace

The rules are on [Navigation: airspace](../systems/navigation/airspace.md). They were numbered on 2026-12-12 with the airspace overhaul, and each test written that day was seen to fail with its rule broken.

| Requirement | Stands | What is missing |
| --- | --- | --- |
| ASP-001 | No test | The drawing: the colour and the band on the inside. Pictures only (`TerrainScenes` `airspace-*`). |
| ASP-002 | No test | The line of each class. Pictures only. |
| ASP-006 | In part | The tap on the map that picks an airspace clear of a place, and the sheet's fields. The test holds only that the strip's tap opens the sheet of what is told of. **A test:** tap inside Pitt Meadows' zone on the map and read the selection. |
| ASP-007 | No test | **A test:** tap twice where the zone lies under Vancouver's shelf, and read the count and the second selection. |
| ASP-008 | No test | The profile's slabs. Pictures only (`airspace-pitt-meadows-profile`). |
| ASP-015 | In part | That the four seconds are asked for a climb or descent the director was not given (firmware/panel/AirspaceMap.h, `airStep`). The test holds the wait itself. |
| ASP-021 | In part | That nothing is told from such a position, or without the altimeter: the test holds which positions count. **A test:** toward the zone with the fix lost, until dead reckoning has drifted a mile. |
| ASP-024 | No test | The colours. Pictures only (`flight-airspace`, `flight-airspace-restricted`). |
| ASP-028 | In part | The header's line and its mark on the profile, the way up beside the strip, and that a terrain caution takes the place. The test holds that the map tells the same at once. |
| ASP-030 | No test | **A test:** nothing is queued for the speaker while an airspace is told of. |
| ASP-034 | In part | The reaches of 20 and 10 NM, the 3,500 and 6,000 ft, the twelve, and that the farthest pieces are the ones left out: the test store never has more than can be drawn. The test holds that what is told of and another airspace both stand. **A test:** a store made with more wall in reach than 224 pieces. |
| ASP-036 | In part | The drawing. Pictures only (`flight-airspace-view`, `airspace-flight`). The tests hold that no rib of an outline is drawn twice, at eight headings under a terminal area, and that a wall that goes behind a ridge part way keeps its line on the ground along what is seen. |
| ASP-039 | No test | The clip and the order of drawing. Pictures only. |
| ASP-044 | No test | The sheet's **Expired** and the row in Settings. The strip's and the map's words are held by ASP-025 and ASP-009. |
| ASP-045 | No test | The card's task (firmware/panel/TerrainCard.h) is not built by the desktop checks. Needs the real panel. |
| ASP-046 | In part | Which ground is taken where: the test holds a limit over a ground it is given. |
| ASP-049 | In part | The app's side: its strip, its walls, and that it believes the record's number only with the name and the limits. The test holds what the panel sends. The app's own tests (`MapAirspaceTest`, `PackFormatTest`) are not run by the desktop checks. The app's strip, walls and the card a touch on the strip opens were seen on an emulator against the panel's own code on 2026-12-13, by day; nothing holds them. |

## Where the firmware and its page disagree

Eighteen were found on 2026-12-10 while the tests were matched to the rules. Seventeen were settled the same day ([log](log.md)): where the firmware was wrong it was fixed, with a check that failed before the fix; where the page was wrong or loose it was corrected, and the rule kept its number. One is left, because it changes what the pilot sees and hears, and that is the owner's choice.

**Alerting**

- ALR-027, priority. The page says the table's order is the priority, and the table lists **ALTITUDE** once, after **PITCH LOW**. The firmware has it at two places: off an altitude the director holds, there; below a step-down fix's altitude on a final, straight after **GLIDEPATH**, above **ATTITUDE FAIL**, the disagreements, **POD LOST** and the attitude cautions (`PanelAlerts::decide`, `firmware/panel/PanelAlerts.h`).
  - **A. Keep the firmware and correct the page.** The table gains the second place: below a step-down altitude ranks with **GLIDEPATH**. The 2 s keep (`keepUp`) ranks every **ALTITUDE** by the table's one place, so it has to learn which of the two is up: today a **BANK ANGLE** kept its 2 s holds a step-down **ALTITUDE** back for the rest of them. A check then compares `decide` with the table, and the row above closes.
  - **B. Keep the page and move the firmware.** The step-down **ALTITUDE** goes to the table's place. On a final below a step-down altitude, a notice that has its 8 s (**ATTITUDE FAIL**, **ATT DISAGREE**, **IAS DISAGREE**, **POD LOST**) or an attitude caution then stands in front of it for as long as it lasts.
  - **Recommended: A.** Below a step-down altitude is the one caution about the ground on a final without a glidepath, as **GLIDEPATH** is on one with it, and the two belong together. The cost is one banner at two places in the order, said plainly in the table.

**The tests**

- Some older test comments, and some rows of the pages' Decisions tables, claim more than the test holds. Their requirements stand "In part" above, with what is not held.
- The end-to-end flights that need the full terrain store (`tools/flights.sh`) were not flown after the flicker monitor learned to see a caution that goes to a lower caution and comes back: only the flights of the desktop checks were, and they pass. Fly the rest before relying on it.
