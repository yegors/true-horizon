# Terrain awareness

**Status: Partial: every function of a Class C TAWS is built, to TSO-C151c Appendix 3 (the look-ahead, the premature descent, Mode 1, Mode 3, the height call, the inhibit, the self-test, a store checked as it is read); two envelopes are provisional, and nothing is certified ([Readiness](#readiness))** · Code: [Terrain.h](../../firmware/panel/Terrain.h) · [TerrainClearance.h](../../firmware/panel/TerrainClearance.h) · [TerrainCard.h](../../firmware/panel/TerrainCard.h) · [TerrainPack.h](../../firmware/panel/TerrainPack.h) · [PanelAlerts.h](../../firmware/panel/PanelAlerts.h) · [terrain.py](../../tools/terrain.py)<br>
Checks: `TerrainScenes`, run by hand with the full store, with the [accident cases](#accident-cases); `Flights` for the [published approaches](#published-approaches); `GuidanceChecks` for the alert rules, Table G and Table H; `TerrainStoreChecks` for the store's checksums; `RenderScreens` for the height alerts' feed, and flies the simulator through **TERRAIN N/A**, **CHECK ALTIMETER**, the test and the inhibit

The panel looks along the path for the next minute against a terrain store on the SD card and the FAA's obstacle file, and says **TERRAIN**, **OBSTACLE** or **PULL UP** before the path comes too near either. On the way in to a runway it says **TOO LOW** when the aircraft is too low for the distance still to go. The figures are those of a Class C TAWS, the class TSO-C151c defines for small aircraft flown by sight ([Against the standard](#against-the-standard)). The same store draws the [synthetic vision](flight-display.md#synthetic-vision), the [moving map and its profile](navigation/README.md#the-moving-map) and the [engine-out glide](engine-out.md).

> [!WARNING]
> True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference. The terrain alerts are not a TAWS.

| Terrain warning | Towers ahead, on the panel | Obstacle caution, on the panel |
| --- | --- | --- |
| [![PULL UP with the ground ahead in red](../screens/terrain-warning.png)](../screens/terrain-warning.png) | [![Amber masts at Cedar Hill, Texas, ahead of the simulator](../screens/obstacles.png)](../screens/obstacles.png) | [![OBSTACLE with the masts taller than the aircraft in red](../screens/obstacle-alert.png)](../screens/obstacle-alert.png) |

## On the display

| Element | Rule |
| --- | --- |
| Amber ground | Ground within 100 ft of the aircraft's altitude or above it, which level flight would not clear. The mark fades out between 500 and 300 ft above the ground, where everything is near. |
| Red ground | The same ground while **PULL UP** is up, then at any height. |
| Obstacles | The 24 nearest masts and towers within 6 NM ahead whose tops reach within 1,000 ft below the aircraft, as slender wedges from foot to top. Amber, or red when the top is within 100 ft below the aircraft or above it. A cluster within a few pixels is drawn as its nearest mast, red if any of it is. Obstacles hidden by terrain are left out. |
| **GSL** | On the map and the profile, under the range keys: the GPS altitude the terrain is judged against, to 10 ft. GSL is GPS height above sea level, the label TSO-C151c asks for where a terrain display goes by GPS altitude (Appendix 3 §1.2, AC 20-163). Amber while the check against the altimeter doubts it, dashes without a 3D fix. It is not the altimeter's reading and is not flown by. |

The map and the profile colour the ground the same way, amber where level flight would not clear it by 100 ft. [The moving map](navigation/README.md#the-moving-map)

## Terrain alerts

The panel checks the path for the next 60 s every frame. The path follows the present turn and climb. A descent is followed for a few seconds and then levels off, as a pilot would. It is checked at three points across a corridor that widens ahead, and faster in a turn.

How close the path may come to the ground depends on the phase of flight, worked out from the nearest runway threshold. The phases and the figures are TSO-C151c's for a Class C TAWS: §1.1 and the alternate Table 3.1.1 of its Appendix 3 ([Required terrain clearance](#required-terrain-clearance)). A descent is one of more than 300 fpm; within 200 fpm either way is level flight.

| Phase | When | Clearance, level | Clearance, descending |
| --- | --- | --- | --- |
| Cruise | Any time neither of the others applies | 250 ft | 200 ft |
| Landing | Within 5 NM of the nearest threshold ahead, closing on it (or flying an approach, not its missed approach), and under 1,000 ft above it: it begins at 900 ft and is kept up to 1,000 | 150 ft | 100 ft |
| Take-off | From the take-off roll at flying speed until 1,000 ft above the runway, or 5 NM from where it lifted off; or a go-around: a climb from the landing phase, after its descent, held 3 s; or, with no lift-off seen since power-on, climbing within 5 NM of a runway and under 1,000 ft above it | 100 ft | 100 ft |

| Alert | When |
| --- | --- |
| **TERRAIN**, amber | Within 40 s, the path comes within the phase's clearance of the ground. A descent counts as levelling off after 6 s at a quarter g. It stays until that point is more than 45 s away. Also within 60 s, when the climb-out of **PULL UP** below would no longer clear the ground ahead: a ridge or a tower too high to climb over is a caution 20 s before it is a warning, with time to turn. That stays until the point is more than 65 s away. |
| **OBSTACLE**, amber | As **TERRAIN**, when a mast or tower in the corridor, not the ground, is what the path first comes too near. Spoken "Caution, obstacle. Caution, obstacle."; **TERRAIN** is "Caution, terrain. Caution, terrain." |
| **PULL UP**, red | Within 20 s, levelling off would no longer keep the phase's descending clearance from the ground or an obstacle's top. The level-off is a pull of a quarter g after 4 s in cruise and 2 s in the other phases. Level or climbing, it is the path itself coming within 49 ft of the ground or an obstacle's top. Also within 40 s, when a climb-out begun after the same delay, a quarter-g pull to a 6° climb (or the present climb, if steeper), would no longer clear the ground ahead by that margin: a ridge too high to climb over. It stays until that point is more than 25 s away and the climb-out clears it by 49 ft more. Spoken "Terrain, terrain. Pull up, pull up.", or "Obstacle, obstacle. Pull up, pull up." for a mast ([Alerts, words and order](#alerts-words-and-order)). |

Once up, each is held by distance, not by time: the seconds to the point are counted at the groundspeed the alert was raised at, so an aircraft that slows (a zoom, an escape climbing at the climb speed from cruise) does not carry the ridge or tower out of the hold while still flying at it.

**TERRAIN**, **OBSTACLE** or **PULL UP** from the path ahead also brings the flight director's box, in the alert's colour, off what was selected: a climb straight on when the flight manual's climb clears, else a half turn. [Escaping the ground ahead](guidance/README.md#escaping-the-ground-ahead) The escape climbs on past the alert, to where level flight keeps the clearance, so the caution is carried on screen with it, silent, until it ends; the look-ahead's own rules above are unchanged, and the ground ahead again is called again ([The escape and its alert](alerting.md#the-escape-and-its-alert)).

Several conditions keep a landing from raising alerts:

- **Speed.** Nothing is checked unless the groundspeed or the airspeed is at the flying speed, 90 % of the [aircraft profile](aircraft-profile.md)'s stall speed with landing flap (54 kt in the factory profile), and the groundspeed is at least 20 kt.
- **Airport keep-outs.** The three nearest aerodromes within 5 NM are kept out. The keep-out radius is the longest runway or 1 NM, whichever is greater. Ground within 150 ft of the aerodrome's elevation is ignored there.
- **Take-off and landing.** Within 1.5 times that radius and below 400 ft above the aerodrome, the panel checks nothing.

Laser height plays no part while the look-ahead works. When it is blind in flight (no fix, no track, no card), the laser's closure on the ground stands in: **TERRAIN** when the ground under it closes at 1,500 fpm with under 35 s to go, **PULL UP** at 2,000 fpm with under 20 s, between 50 and 2,500 ft, held 1 s and then for at least 5 s; once the closure falls under the alert's rate, **TERRAIN** stays until the altimeter has gained 300 ft over where the ground last closed by 500 fpm or more, or for 45 s from there; its line reads "Laser · ground closing 2,500 fpm". It sees only the ground below, so it is a backstop, not the look-ahead. The DEM's ground is the surface of trees and buildings, smoothed to 90 m. Towers and masts come from the obstacle file instead, at their surveyed tops. Wires and anything not in that file are in neither.

The rules are checked on the desktop by `tests/TerrainScenes.cpp`. It needs the full store, so it is run by hand: `TerrainScenes <folder holding terrain/> [<output folder> [<folder holding airspace/>]]`, or `TerrainScenes <folder holding terrain/> accidents` for the accident cases alone. Its terrain scenes:

- Level and climbing toward Denali.
- Cruise over Toronto, and a descent over Lake Ontario.
- The Pitt Meadows foothills.
- A low final into Pitt Meadows with and without its keep-out.
- A take-off roll at 40 kt.
- Lift-off from Billy Bishop at 100 kt.
- Level 200 ft, 100 ft and 300 ft above the tallest Cedar Hill mast near Dallas, below it, and turned away from it.
- A standard-rate turn past the same mast, standing 175 m outside the path 20 s on: within the corridor only because it widens in a turn (147 m in straight flight there, 203 m at 3° a second), so only the widening can raise the caution. 235 m outside, nothing.
- TSO-C151c Appendix 3, over Lake Ontario and at the Grand Canyon's south rim. Level flight must alert just inside 250 ft in cruise and 150 ft landing, and must not alert just above those figures or at the altitudes Tables B and F mark "no alert". Descending at each rate of Tables A and E, the warning must be up by the table's height. A level-off begun 10 % of the vertical speed above the level must raise nothing. A take-off alerts within 100 ft and not at 150 or 260 ft. The phase follows the height over a runway at 6,609 ft, not over the sea.
- Seven accidents from the NTSB's records, flown again ([Accident cases](#accident-cases)).

A scene beside Golden Ears must say **PULL UP**. The same place 5,300 ft higher must say nothing. `GuidanceChecks` checks the phase and clearance sums in [TerrainClearance.h](../../firmware/panel/TerrainClearance.h) against the same tables without a store.

## Premature descent

A steady descent that would meet flat ground a mile short of the runway looks, to the look-ahead, like a final until its last seconds: near a field its clearances fall and the field's own ground is kept out. So on the way in the height itself is watched against the distance still to go, as TSO-C151c asks of a Class B TAWS (§3.2) and, unchanged, of a Class C one. The TSO sets no figures for it and asks the maker for them. These are the panel's own ([TerrainClearance.h](../../firmware/panel/TerrainClearance.h)).

| Alert | When |
| --- | --- |
| **TOO LOW**, amber | On the way in to a runway, the height is under the floor for the distance to the nearest one: 0 ft at 0.5 NM, 150 ft at 2 NM, 300 ft at 5 NM, 400 ft at 12 NM and 500 ft at 15 NM, in straight lines between. Descending, it comes earlier by the height the descent takes to stop, 2 s and a quarter-g level-off: 51 ft at 1,000 fpm. It has to hold a quarter second, and it stays until the height is 50 ft over the floor. Spoken "Too low. Too low.", Class C's words for it. |

- **The height.** GPS altitude over the store's ground under the fix, as Mode 1's ([Height alerts](#height-alerts)). Within 5 NM it is the lower of that and GPS altitude over the runway's elevation: short of a runway on a plateau the ground is far below, and the runway is where the descent is going.
- **On the way in** is the landing phase, or within 15 NM of the nearest threshold ahead, closing on it (or flying an approach), and under a line from 3,500 ft above it at 15 NM to 1,900 ft at 5 NM: Class B's terminal area (§10.2), kept for this alert alone. Class C has no such phase for the look-ahead's clearances, and without it the alert would begin only 5 NM out.
- **The distance.** To the nearest point of the nearest runway on land in `runways.bin`, whichever way it lies, and 0 over it. It is looked up every 2 s. An aerodrome in the navigation data half a mile nearer than any runway of the store has none in it, so its reference point stands in, less half its longest runway. This is not the threshold the phase is judged from, which is the nearest one *ahead*: over a runway just landed on, that one is another runway's.
- **Quiet** inside half a mile and beyond 15 NM; flying away from the field, above that line, and in the take-off phase, where a take-off or a go-around is Mode 3's; on the ground; with a glide declared or **LANDING HERE**; [inhibited](#the-inhibit); and whenever the look-ahead has no answer or GPS altitude is doubted. It does not begin in a climb of more than 300 fpm.
- **LANDING HERE** is offered under it, as under the other ground alerts ([Alerting](alerting.md#on-the-panel)): a landing on a field the stores do not know is too low for every runway they do.
- **Its line** gives the height it was judged by and the distance: "180 ft over the runway · 3.2 NM out", or "250 ft above ground · 8.0 NM from the runway".

`GuidanceChecks` works Appendix 2's Table H, and the 3,000 fpm its §3.0 lists, on the alert's own sums: at each distance, the height at which it comes and the height at which a pilot who takes 3 s and then pulls a quarter g is level again, in feet over a runway at sea level.

| Descent | 15 NM out | 12 NM | 4 NM | 2 NM |
| --- | --- | --- | --- | --- |
| The floor | 500 | 400 | 250 | 150 |
| 750 fpm | 530, level by 483 | 430, level by 383 | 280, level by 233 | 180, level by 133 |
| 1,500 fpm | 580, level by 466 | 480, level by 366 | 330, level by 216 | 230, level by 116 |
| 2,000 fpm | 623, level by 454 | | | |
| 3,000 fpm | 740, level by 435 | 640, level by 335 | 490, level by 185 | 390, level by 85 |

The criteria the checks hold it to are the panel's proposal, as the TSO asks of the applicant (Appendix 2 §3.0): the alert comes no lower than the floor, and the recovery ends above the runway's elevation. The same checks keep it quiet where §3.2 says it must be: at 800 ft over the field within 5 NM, level and coming down to it; at 1,000 ft over the ground 10 to 15 NM out; circling 300 ft clear within 2 NM; down a 3° path from 15 NM, on it and 100 ft low, at 80 to 160 kt; and from a final fix 5 NM out at 1,000 fpm to a minimum altitude 400 ft over the runway, and to 50 ft under that, then level to the missed approach point (§5.1). A 3° descent aimed 3 NM short of the runway is told with 150 ft or more still under the aircraft and 10 s or more to go.

One end-to-end flight meets it in the air, `std-too-low`: down to 850 ft over Possession Sound on the way in to Paine Field from the north, whose runways are 600 ft up on a bluff. The look-ahead is content with 850 ft over the water; **TOO LOW** comes 5.0 NM out at 290 ft over the runway, alone and said once. The other flights, landings, circuits, a circling approach and touch-and-goes among them, fly without it, over the full store as over the small one.

## Height alerts

Three functions from TAWS Class B's height modes, which Class C takes as written but for the call, which its pilot chooses. Mode 1 and the "500" take GPS altitude only from a 3D fix with a vertical accuracy estimate under 150 ft ([CabinGps.h](../../firmware/panel/CabinGps.h)) that the check against the altimeter does not doubt ([below](#gps-altitude-against-the-altimeter)), never dead reckoning and never the laser; without such a fix they are quiet. Mode 3 takes the altimeter.

| Alert | When |
| --- | --- |
| **SINK RATE**, amber | Mode 1. The barometric descent rate on the tape reaches the caution line for the height over the terrain store's ground under the fix: 1,150 fpm at 50 ft, 2,400 fpm at 1,500 ft, 4,900 fpm at 3,070 ft, 12,000 fpm at 5,500 ft. |
| **PULL UP**, red | Mode 1, at the warning line: 1,400 fpm at 50 ft, 2,400 fpm at 1,200 ft, 4,900 fpm at 2,450 ft, 12,000 fpm at 4,400 ft. |
| **DON'T SINK**, amber | Mode 3. After a lift-off, a missed approach or a go-around, the altitude lost since the highest point is more than 10 ft at 50 ft above the field, rising in a straight line to 70 ft at 700 ft. Spoken "Don't sink. Don't sink." |
| **500 FT**, advisory | Descending through the height chosen for the call, 500 ft unless changed, above the runway being landed on, else above the ground. Spoken "Five hundred", once. **400 FT** and **300 FT**, "Four hundred" and "Three hundred", when one of those is chosen. |

- **Mode 1.** Straight lines between the points, nothing below 50 ft and nothing above each line's top. An alert has to hold for a quarter second, as the terrain alerts do. Once up it holds down to 90 % of the rate, to 30 ft, and to 100 ft above the top. The points began as Garmin's envelope read off a graph; `TawsConformance` now checks them against TSO-C151c Appendix 2 Figure 1, itself read off its picture to about 100 fpm and 50 ft: 100 fpm past the figure's sink-rate line must alert. The caution line's foot was 1,300 fpm, and 1,340 fpm at 200 ft and 1,420 at 250, inside the figure's caution, were silent; it is 1,150.
- **The call's height.** Over the approach's runway (its touchdown zone elevation) while an approach is flown and within 5 NM of the threshold. Else over the nearest runway end within 5 NM in `runways.bin`, at its surveyed elevation. Elsewhere over the store's ground under the fix. It is armed again only 200 ft above its height, 700 ft for the 500, so GPS height wandering by tens of feet near it says it once. Passed in a climb of more than 200 fpm, as when the ground rises under a climb-out, it is not said. Nor when what the height is over changes, a runway left behind 5 NM out or a nearer one at another elevation: that is a jump in the height, not a descent. The 200 to 10 ft calls stay unfed: GPS height is not good enough for them.
- **The pilot's choice.** **Settings → Flight → Height call** chooses 500 ft, 400 ft, 300 ft or Off, and the choice is kept across a power-off. TSO-C151c asks that a Class C call be the pilot's to choose, in its height and in whether it is made (Appendix 3 §3.3c). Off stops the call alone.
- **Mode 3.** Armed when the airborne state ([Alerting](alerting.md)) changes from the ground to the air within 1 NM and 200 ft of where the aircraft last stood. The field is the altimeter's reading there, up to a few tens of feet above the runway as the state takes a second to change. A field missing from the stores, or a high one, is the same as any. Disarmed above 700 ft over the field, beyond 5 NM of it, 110° off the track it left on, and on the ground. A touch and go arms it again. So does a missed approach begun within 700 ft of the approach's runway, from its touchdown zone elevation (TSO-C151c §3.4b), and a go-around with no approach flown: down to under 200 ft above a runway within 5 NM, then climbing at more than 300 fpm, from the runway the lowest point was over. A new altimeter setting moves the field and the highest point with the altimeter, so setting it in the climb is not height lost. Without the airborne state, which needs a height in the AGL box, it never arms.

## When terrain alerting cannot work

In the air the panel says when the look-ahead cannot answer, as the TSO asks of a TAWS (§5.6), and the terrain alerts stay quiet until it can.

| Alert | When | Said |
| --- | --- | --- |
| **TERRAIN N/A**, amber | The look-ahead has had no answer for 5 s: no card or store, no GPS fix (dead reckoning), no 3D fix with a vertical accuracy under 150 ft, no GPS track, GPS altitude the check against the altimeter doubts ([below](#gps-altitude-against-the-altimeter)), or terrain not yet read along the path. | "Terrain not available" |
| **TERRAIN FAIL**, amber | The card holds a terrain store that fails its checks: a `terrain/info.txt` that is not a store this panel reads, or, in a sealed store, a table, an index or heights that fail their checksum, or a file its list names that is not on the card ([The store's checksums](#the-stores-checksums)). Or the terrain alerting failed its own test ([The self-test](#the-self-test)). | "Terrain system failed" |
| **TERRAIN AVAILABLE**, advisory | The look-ahead has answered again for 5 s. | "Terrain available" |

- **Once.** Each is shown, and so said, once. A higher alert makes it wait, not lapse: when the fix goes, **GPS LOST** has the first 8 s, then **TERRAIN N/A** shows for its 8 s. **TERRAIN AVAILABLE** shows for 20 s, as the other advisories that are not calls of the moment, or until the pilot puts it away with two taps ([Alerting](alerting.md)).
- **Kept in sight.** While terrain alerting cannot work, an amber **TERRAIN N/A** or **TERRAIN FAIL** row stays in the alert list at the top left of the outside view, under the rows there when there are any (**ATT DISAGREE**, the heading's, then **DR**, **NO POSITION** or **GPS INTERFERENCE**).
- **Not a loss.** Below the flying speed, and taking off or landing near an aerodrome, the look-ahead does not look, on purpose. When it could otherwise look (a store, a fix and a GPS altitude not doubted), that is not **TERRAIN N/A** and changes nothing.
- **Why.** The line under the banner gives the cause, as "No GPS position or track", and **Settings → Systems → Terrain** shows what the look-ahead is doing: its phase, its clearance and the runway it is judged from.
- **On the ground** nothing is said or shown of **TERRAIN N/A**, and landing clears its chip. In the air is the airborne state of [Alerting](alerting.md), or flying speed while that is not yet known, as at a power-on in flight. **TERRAIN FAIL** is not a loss that comes and goes: a store that failed its checks or a failed test keeps its chip on the ground too, and a failed test is said there.
- **Inhibited** by the pilot, it does not look, and that is told by its own chip, not as **TERRAIN N/A** ([The inhibit](#the-inhibit)).

### GPS altitude against the altimeter

Driving, the static port is in a car's airflow and not where an aircraft's would be surveyed: half the dynamic pressure's height at the groundspeed (V² / 2g: 20 ft at 30 kt, 81 ft at 60 kt) is added to every limit below, so the port's suction at speed is not taken for the setting or for a GPS fault. An aircraft's port is allowed nothing. <!-- not numbered: ALR-195 -->

The look-ahead trusts GPS altitude and the pilot flies the altimeter, so the panel checks one against the other, as the TSO recommends (§5.5). What it does about a difference depends on which of the two is likely wrong. The altimeter is wrong far more often: a setting not updated since the last field, or one turned a few hundredths off, makes a difference that holds still. A GPS fault makes one that moves, or one so large that no setting the weather gives would explain it.

**CHECK ALTIMETER**, an advisory, says the setting is off: GPS altitude, corrected for the outside air's temperature, and the altimeter apart by more than their error budget over 30 s, with the fix, both static sources and the rate of climb fit to judge it. Its rule, its budget, the setting it suggests and when it is silent are in [The altimeter setting check](sensors.md#the-altimeter-setting-check). <!-- not numbered: numbered there, SNS-149 to SNS-160 -->

- **The terrain alerts carry on.** A steady difference is the setting's, and GPS altitude, which the terrain alerts use, is not affected by it.
- **A doubted GPS silences it.** The setting is not judged while GPS altitude is doubted, as below, nor for 30 s after it is trusted again ([Sensors](sensors.md#the-altimeter-setting-check)).

GPS altitude is doubted, and terrain alerting is not available (**TERRAIN N/A**, no height alerts), while any of these holds:

- **Implausible.** Even with twice the receiver's vertical accuracy and 15 % of the height taken off the difference, the setting that would put the altimeter on GPS altitude is outside 28.00 to 31.00 inHg, which no ordinary weather sets. The setting the pilot has made plays no part: what GPS implies is the weather's own, however far the knob is off. With 29.92 set near sea level, it takes GPS about 1,000 ft above the altimeter or 1,800 ft below it.
- **Growing.** The difference has moved by more than 150 ft, plus the receiver's vertical accuracy, plus 15 % of the climb or descent, over 30 s.
- **Moved.** It grew, and has not come back within the doubt's limit of where it was before, nor to within 50 ft (or twice the receiver's accuracy) of the altimeter. The doubt's limit is 50 ft (or twice the receiver's vertical accuracy, if more) plus 15 % of the height above the field, by the lower of the two altitudes. Between two settings an altimeter does not jump, so a difference that jumped and then holds still is GPS's or the static port's, and is never blamed on the setting, after 30 s or after a new setting.

While the receiver's stated vertical accuracy is worse than 50 ft it is still settling, and neither a growth nor a move is judged on it, nor the setting; the 30 s begin when it is better. Implausible still holds. In the road test, at about 60 ft of stated accuracy, a settling fix swung 280 ft and back in a minute. That swing was taken for a move, and what it reached for where the difference had been before. The good fix after held 100 ft below an altimeter left on an old setting, never came back to the swing, and so was doubted for the rest of the drive, with no CHECK ALTIMETER. Replayed with this rule, the advisory comes 7 minutes in and stands to the end, with GPS trusted.

The field is the nearest aerodrome or the ground below, whichever is lower. On a day 20 °C below standard at 10,000 ft over a sea-level field, GPS reads about 720 ft below the altimeter: the temperature's, which the setting check corrects for, and well inside what the doubt allows.

The limits are provisional: no public figure gives one. The blackbox's GPS and AIR records keep both altitudes and the receiver's vertical accuracy, and the log notes each advisory and each doubt with the difference and the limit, so the limits can be set from flights. **Settings → Systems → Cabin pressure** shows GPS less the altimeter now and what is made of it.

Two flights with the flight director on and a simulated pilot who follows its box must not meet the ground: level at 1,200 ft from Pitt Meadows toward Golden Ears, where the director climbs and later turns, and low in the valley toward its wall, where the climb becomes a half turn to the side with room. Each saves a picture of its first escape, and of its first turn. A third flight, in the valley with a pilot who holds the wings level for the first 3.5 s of the turn, saves the pictures of the red box calling for it.

## The inhibit

A landing where the stores have no runway, or a store or a GPS seen to be wrong, would have the terrain alerts call all the way down. TSO-C151c asks for a way to stop them by hand that leaves the other alerts alone and shows that it is on (§9.1).

| To | On the panel |
| --- | --- |
| Inhibit the terrain store's alerts | **Settings → Flight → Terrain inhibit**, then **Confirm inhibit**. A touch anywhere else between the two forgets the first. |
| End it | **End inhibit** on the same page, or a tap on the **TERRAIN INHIBIT** chip on the flight display. |

- **What stops:** the path ahead (**TERRAIN**, **OBSTACLE** and their **PULL UP**), the laser's closure that stands in for it, and **TOO LOW**.
- **The flight director's escape** is not begun, and one being flown ends at once with its alert.
- **What goes on:** **SINK RATE** and its **PULL UP**, **DON'T SINK** and the height call, which has its own Off ([Height alerts](#height-alerts)). The speed, stall and attitude alerts are not the terrain alerting's and never stop.
- **Shown** as a **TERRAIN INHIBIT** row in the alert list at the top left of the outside view, in ice blue as a mode the pilot chose is, for as long as it lasts. Nothing is said of it, and it is not **TERRAIN N/A**.
- **It lasts** until it is ended or the panel is switched off: it is never kept across a power-off. A failed store or a failed test is still **TERRAIN FAIL** while it is on.
- For one landing off any runway, **LANDING HERE** under the alert is the better key ([Alerting](alerting.md#on-the-panel)): it ends itself in the climb.

## The self-test

The terrain alerting checks itself, as TSO-C151c asks (§7, §8).

| When | What is checked | What the pilot gets |
| --- | --- | --- |
| At power-on | The alert rules against known answers, the spoken phrases against their checksum, and what of the terrain store is in memory by then | Nothing when it passes. **TERRAIN FAIL**, said and kept as a chip, when it does not. |
| On **Settings → Systems → Terrain → Test**, on the ground | The same again, with the store read: its runway and obstacle tables as they are in memory now against their checksums, and anything of the store that has failed a checksum since the card was read | **TERRAIN TEST OK**, "Terrain system test OK", or **TERRAIN FAIL** with what failed: "Self-test failed · the spoken phrases". |
| Whenever the store is read | Every table, index and chunk of heights against its checksum ([The store's checksums](#the-stores-checksums)) | **TERRAIN FAIL** for one that fails twice. |

- **The alert rules.** `terrainRulesCheck` ([PanelAlerts.h](../../firmware/panel/PanelAlerts.h)) feeds a copy of the rules that no flight touches one case of each function, through the code the flight uses: the clearance sums, Mode 1's caution and warning, the path ahead's **TERRAIN**, **OBSTACLE** and **PULL UP** with the phrase each is said in, the inhibit, the premature descent's floor, Mode 3 and the "500". A wrong answer, from a damaged program or a processor that no longer adds up, is named.
- **The display and the speaker** are the two outputs nothing in the panel can check for itself. The pilot's test shows its result and says it, so the pilot checks both: the TSO's own note to §8 allows that.
- **A failed test is the terrain alerting failed.** The look-ahead's answer is not taken, in the air or on the ground, until a test passes. On the ground the failure is said, where **TERRAIN N/A** never is: before the flight is when to hear of it.
- **Test is not run in the air**, where "Terrain system test OK" would be one more voice, and needs a store on the card.
- The row on **Settings → Systems → Terrain** shows the store, whether it carries checksums, the obstacles loaded, what the look-ahead is doing (its phase, its clearance and the runway it is judged from) and the last test's result.

## Preparing the card

The store is built on a computer once and copied to the card. You need about 29 GB free on the computer (12 GB of tiles and the 16.9 GB store) and a card of 32 GB or more formatted FAT32 ([The SD card](../guides/the-sd-card.md)). The largest file in the store is 74 MB. Run every command from the project root, after `python -m pip install -r requirements.txt`.

0. **Get the inputs.**
   - The Copernicus DEM tiles: step 1 downloads them from the public AWS bucket. No account is needed.
   - OurAirports' `runways.csv`, for step 3: download `https://davidmegginson.github.io/ourairports-data/runways.csv` into `.build/assets/ourairports/`. No tool fetches it for you.
   - The FAA's Daily Digital Obstacle File, for step 4: step 4 downloads `https://aeronav.faa.gov/Obst_Data/DAILY_DOF_DAT.ZIP` into `.build/assets/dof/` when it is not already there.
1. `python tools/terrain.py download .build/dem --region na` fetches the 4,230 Copernicus GLO-90 tiles into `.build/dem`, about 12 GB. A second run skips the tiles already there.
2. `python tools/terrain.py build .build/terrain-na .build/dem` writes `.build/terrain-na/terrain`: 128,711 chunks, 16.9 GB.
3. `python tools/terrain.py runways .build/terrain-na --region na` writes `navdata/runways.bin`: every open runway with both ends surveyed. From the OurAirports file of December 2026 that is 10,577 runways, 330 KB.
4. `python tools/terrain.py obstacles .build/terrain-na --region na` writes `obstacles/obstacles.bin`, and `obstacles/info.txt` with the file's date: every obstacle at least 200 ft tall. From the obstacle file of December 2026 that is 201,411 obstacles, 2.4 MB. `--min-agl` changes the cut-off.
5. A store built before 10 December 2026 carries no checksums. `python tools/terrain.py seal .build/terrain-na` adds them in place without changing a height, and writes the list of the store's files, `terrain/files.bin`; it reads the whole store once, 16 GB for North America. A store built since has both already. A store sealed before the list existed is sealed again the same way: a sealed store without its list is failed.
6. Copy the `terrain`, `navdata` and `obstacles` folders to the root of the card, so that `/terrain/info.txt` is on it. A card of before 12 December 2026 has the runways and obstacles in `terrain/`; the panel reads them there while the new folders do not hold them.
7. `python tools/terrain.py verify <the card's root>` reads the copy on the card against every checksum, as the panel will. A card that fails is not flown.

The obstacle file changes daily, and step 4 reuses the copy already in `.build/assets/dof/`. To refresh the obstacles, delete `DAILY_DOF_DAT.ZIP` there, run step 4 again and send the new `obstacles.bin` to the card.

For a small store to test with, `build` takes `--only` and a comma-separated list of tile names, such as `N49_00_W123_00`.

The file format is described at the top of [tools/terrain.py](../../tools/terrain.py).

### The store's checksums

A wrong height in a store that reads without error is the one fault the look-ahead cannot notice by itself: the ground it draws and judges is simply somewhere else. So a store is sealed. Every row file carries a CRC-32 of its header and index and one of each chunk of heights, and each table one of its records; `info.txt` says so with `sums crc32`. `terrain/files.bin` lists every row file of the store, with a checksum of its own.

- **As it is read.** The panel checks every table, index and chunk against its checksum when it reads it ([TerrainPack.h](../../firmware/panel/TerrainPack.h)). A chunk that fails is read once more, as a transfer can go wrong on a sound card. What fails twice is never used as terrain: the store is failed, **TERRAIN FAIL**, with what failed in its line ("The store failed its checks · terrain heights").
- **A sealed store's file without checksums** has lost them, or came from an older build: it fails as a damaged one does. So after sealing, send an `obstacles.bin` or a `runways.bin` made by the present tool, which writes theirs.
- **In memory.** The pilot's test checks the runway and obstacle tables again as they are in memory ([The self-test](#the-self-test)).
- **A store that was never sealed** reads as it always did, and **Settings → Systems → Terrain** says "None · seal the store".
- **A file that is gone.** A row file that is not on the card is open water, as most of the sea's rows are. A sealed store knows which rows it has: one its list names and the card does not hold is a file lost, **TERRAIN FAIL**, "The store failed its checks · a terrain file is missing", and its ground is never drawn as sea. A sealed store whose list is missing or fails its checksum is failed too ("the store's list of files").
- **What it cannot tell:** a height that was wrong when the store was built has a checksum that agrees with it. In a store that was never sealed, a missing file still reads as open water.

`TerrainStoreChecks`, in the desktop checks, writes a small store, has `terrain.py` seal it, reads it through the panel's reader, and then changes one bit of a height, an index, a header and a table in turn, takes a listed file away, and changes and removes the list: each is found and named, none is handed over, and `terrain.py verify` refuses the store.

### What the data must be

What the alerts need of each file on the card, and how far each requirement is met. TSO-C151c asks that the database be processed so that it stays fit for its use, with DO-200A as a guide (§6.2). This is the requirements half of that; no audited process stands behind it.

| ID | The data must | Met by | Short of it |
| --- | --- | --- | --- |
| D-1 | Cover the area flown, and say what it covers | The store's tiles: Alaska, Canada, the United States with Hawaii, Mexico, Central America and the Caribbean. A row with no file is open water, and a file that should be there and is not fails a sealed store | An unsealed store reads a lost file as sea. Outside the area covered, everything is sea |
| D-2 | Be at least as fine as 30 arc-seconds, and 15 or 6 near runways in mountains (§6.3) | 3 arc-seconds everywhere | Nothing |
| D-3 | Give heights above mean sea level, the reference of the altitude they are compared with | Heights in whole metres above the EGM2008 geoid, as Copernicus gives them. GPS altitude is the receiver's height above its own geoid model | The two geoid models are not compared: the receiver's is coarser |
| D-4 | Be high enough: a height that is wrong must be wrong upward | A surface model, which holds roofs and tree tops, not bare ground. Near the aircraft the look-ahead reads the 3 arc-second heights themselves | Its maker's accuracy, 4 m at 90 % in height and 6 m in position as the EEA's catalogue gives it, is not checked against survey here. A radar surface model can miss a thin mast or a lone stand of trees. Farther ahead than the finest window in memory, 32 samples a side, the look-ahead reads the store's coarser levels, each a smoothing of the one below, so a sharp peak reads lower until it comes near |
| D-5 | Hold the obstacles that stand above the clearance asked | The FAA's Digital Obstacle File, every obstacle of 200 ft or more above the ground, with the height of its top | Obstacles under 200 ft, wires, and whatever the FAA's file does not list. The FAA's accuracy code for each obstacle is not kept |
| D-6 | Hold the runways, since the phase, the keep-outs, the premature descent and the height call are measured from them | Every open runway of OurAirports with both ends surveyed, 10,577 of them; an aerodrome of the navigation data stands in where a field has none | A volunteer source, with no statement of accuracy. A field in neither is not known |
| D-7 | Reach the panel as it was built | [The store's checksums](#the-stores-checksums), from the tool that builds it to every read; `terrain.py verify` for the card | A store that was never sealed |
| D-8 | Say where it came from and when | `info.txt` names the source, the tile count and the day it was built, and the panel reports them at start-up ([What the panel reports](#what-the-panel-reports)). `obstacles/info.txt` gives the obstacle file's date | The runway file's own date is not kept |
| D-9 | Be kept current | The obstacles and runways are rebuilt and sent to the card ([Keeping it fit](#keeping-it-fit)). The ground itself has no cycle. **Settings → Nav data** gives each set's date and age | Nothing turns amber for an old obstacle file |

### Updating a file without taking the card out

A new `obstacles/obstacles.bin` can go onto the card over USB while the panel runs, and is loaded at once, without a restart. Over the UART bridge it takes about 90 s:

```powershell
.\tools\card-upload.ps1 -File .build/terrain-na/obstacles/obstacles.bin -Path obstacles/obstacles.bin -Port <panel port>
```

The script is Windows-only. The terrain chunks, 16.9 GB, go on through a card reader. Every way of getting files onto the card is in [The SD card](../guides/the-sd-card.md#get-files-onto-the-card).

### What the panel reports

At start-up the panel reports on USB:

- `PANEL TERRAIN card=ok khz=20000 store=3s levels=8 tiles=4230 built=... sums=crc32 runways=10577 obstacles=201411 airspace=... at=...` when the store is found; `sums=none` for one that was never sealed.
- `PANEL TERRAIN card=none` when there is no card.
- `PANEL TERRAIN card=ok store=none` when there is no store on the card.
- `PANEL TERRAIN card=ok store=bad` when `terrain/info.txt` is not a store this panel reads: **TERRAIN FAIL**.
- `PANEL TERRAIN store=bad sum="terrain heights"` when something of a sealed store fails its checksum, with what failed.
- `PANEL TERRAIN test=pass by=power-on`, or `test=fail of=... by=pilot`, for each self-test, and `PANEL TERRAIN inhibit=1` or `0` when the inhibit changes.

Every 10 s while terrain is drawn, a `PANEL TERRAIN` line reports chunk reads and failures, the chunks that passed their checksum and those that passed only at a second reading, megabytes read, the triangles, runways and obstacles drawn, and the milliseconds spent building, placing and filling the view.

### A finer model, tried and set aside

On 12 December 2026 the same scenes were drawn from GLO-30 (1 arc-second, about 30 m) and from GLO-90, built over the same 39 tiles: southern Ontario (N42 to N45, W77 to W82) and the Rockies around Banff (N50 to N52, W114 to W118). Both were drawn by `TerrainScenes`'s code: the map at 1, 2 and 5 NM, and the outside view from 1,100 to 8,000 ft over the Niagara gorge, the Scarborough Bluffs, the escarpment at Milton, Blue Mountain, Lake Minnewanka and the Bow Valley.

| | GLO-90, the card's | GLO-30 |
|---|---|---|
| The 39 tiles to download | 0.14 GB | 1.18 GB (one tile, Vancouver's: 5.4 MB against 44 MB) |
| The store built from them | 1,306 chunks, 0.17 GB | 10,766 chunks, 1.41 GB: 8.3 times as much |
| North America | 16.9 GB | about 140 GB, estimated: it fits the panel's 512 GB card |
| Pixels that change on the moving map | | 1 to 3 % at 1 and 2 NM; none from 5 NM out |
| Pixels that change in the outside view | | 0 to 2 % in the Rockies, 8 % low over Lake Minnewanka; at most 1 % in Ontario, where nothing can be told apart |

It was set aside: the pictures hardly change, for nine times the data. The reasons are in the panel, not the model:

- The outside view takes the level whose cells are about a 24th of the height above the ground, in windows of 32 cells (`Terrain.h`). A finer base lets it go one level finer only near the aircraft and low down; higher, both stores give the same mesh.
- The map takes one height every 4 pixels (`mapStep`): about 60 m apart at the 1 NM range and 120 m at 2 NM. Only there do 30 m heights show: water in the Niagara gorge, the lagoons of the Toronto Islands, the spurs around Lake Minnewanka.
- Relief under 300 m, as in southern Ontario, is a flat band in the outside view at either resolution.

What a 30 m store would need first, if a use is found (the look-ahead near steep ground, or the map at 1 NM):

1. **Ten levels, not eight.** With a base of 1 arc-second the coarsest of eight is 128 arc-seconds, and the outside view ends where it does, about 40 km out at Banff's latitude instead of 120. `LEVELS` in `tools/terrain.py` and `levels` in `Terrain.h` together.
2. **The app** draws the terrain the panel streams at 3 arc-seconds whatever the store's base (`BASE_ARCSEC` in `MapGeometry.kt`).
3. **The water mask** takes 5 x 5 blocks on GLO-30, as 3 x 3 flat blocks happen on farmland at 30 m. `load_tile` does this for any base under 3.
4. **Its cost on the panel**, not measured: the chunks read for a mile flown, and the worker's time on core 0. Near the aircraft a 1 arc-second store reads more chunks for the same ground.
5. **Getting it onto the card.** Through the panel's USB disk the card took 0.65 MB/s, about three days for 140 GB. A card reader is the way.

To try it again: `python tools/terrain.py download <tiles> --source glo30` fetches the whole region (about 100 GB). For a part of it, fetch the tiles by name from the bucket (`Copernicus_DSM_COG_10_<N49_00_W123_00>_DEM`), then `python tools/terrain.py build <store> <tiles> --base 1 --only <names>`, and `runways` and `obstacles` as for any store.

## How the look-ahead works

The figures in [Terrain alerts](#terrain-alerts) come from `lookAhead` in [Terrain.h](../../firmware/panel/Terrain.h), run on the second core every frame. In more detail:

- **Altitude.** GPS altitude above the geoid, from a 3D fix with a vertical accuracy estimate under 150 ft ([CabinGps.h](../../firmware/panel/CabinGps.h)). Never barometric altitude, never dead reckoning, never the last position. It is checked against the altimeter: [GPS altitude against the altimeter](#gps-altitude-against-the-altimeter).
- **The path.** One point a second for 60 s, along the GPS track, turning at the present rate of turn (at most 3° a second, and a quarter turn at most). Coming down at 300 fpm or more within 4 NM of a runway's threshold and 1,500 ft above it, a track that crosses its extended centreline within 2 NM ahead, between 0.1 and 4 NM short of the threshold and at 20° to 130° to it, is a base leg: the path turns down the final there instead of flying on across it. A climb goes on at the present vertical speed up to the flight manual's climb at that altitude ([ClimbPerformance.h](../../firmware/panel/ClimbPerformance.h)). Above it, the climb is a zoom: its excess fades as the speed above the climb speed's groundspeed is spent, over as long as that kinetic height lasts at the excess rate, 2 to 20 s. While a terrain alert is up the path is followed for 80 s, not 60. A descent goes on at the present rate for a lead time, then levels off at 0.25 g and stays level. Nothing assumes a pull-up into a climb.
- **The corridor.** Each point is checked at its middle and at each side. The half-width is 60 m plus 5 % of the distance flown, so about 210 m a minute out at 100 kt. In a turn it widens faster, by up to 10 % of the distance at 3° a second: the turn's radius is the present bank's, and a degree or two of bank either way moves the far end of the path by more than the straight corridor is wide. Not while the path joins a final.
- **The phase.** Worked out on the second core from the nearest end of a runway on land, within 16 NM, in the card's `runways.bin`. Its surveyed elevation is used, or the stored ground there when it has none. Every 2 s, with the keep-outs, it is looked up again. An aerodrome in the navigation data more than a mile nearer than any surveyed threshold, such as a strip the runway store lacks, stands in for one at its reference point and elevation. So does any aerodrome when there is no runway store. Water runways are left out. A threshold behind the aircraft counts as 5 NM farther, so a strip passed under a final does not take the phase from the runway ahead. Closing means the track is within 90° of the bearing to the threshold. While an approach is flown, and not its missed approach, closing is not asked: its downwind, base, procedure turn or hold opens the range by design. The height is GPS altitude minus the threshold's elevation, so a field at 6,600 ft is judged by the height over it. The landing phase begins under 900 ft above the threshold and is kept up to 1,000 ft: the usual circuit is flown at 1,000 ft, and begun there the phase went landing, cruise and landing again along the downwind. It is held against its other edges by 0.2 NM and 10°, so flying along an edge, or past a field, does not flip the clearance back and forth. The take-off phase begins when the airborne state ([Alerting](alerting.md)) turns from the ground to the air within 1 NM and 200 ft of where the aircraft last stood, so a simulator's jump into the air is not one. The take-off roll is the take-off's too, from the flying speed on the ground. It ends 1,000 ft above the runway left, 5 NM from the lift-off, or on the ground. A go-around or a missed approach is a climb of more than 300 fpm within 5 NM of the threshold and under 1,000 ft above it, begun from the landing phase within 2 minutes of its descent and held for 3 s: it then becomes a full take-off from where it began, ended only as a take-off's is, so a level-off at 200 ft is not held to cruise's 250 ft over flat ground before **DON'T SINK** can speak. A climb with no lift-off seen since power-on, a take-off before the fix or the card, is flown as a take-off while it climbs, once it is of more than 500 fpm, or of more than 300 fpm 100 ft up since it began. A gust in level flight is not one: held level by hand near Dallas, a 300 fpm threshold alone made it a take-off, with its 100 ft clearance, for seconds at a time. A climb past another field after the take-off has ended is cruise. Within 1 NM of the threshold, and under 1,000 ft, the landing phase is kept over and past the runway, so a landing, a low pass or a go-around does not drop to cruise as the threshold falls behind. The premature descent has a wider way in of its own, from 15 NM ([Premature descent](#premature-descent)).
- **Clearance.** The caution is the first point where the levelled path, with a 6 s lead, is within the phase's clearance of the highest of the three samples. The figure is the descending one below -300 fpm, and the level one again above -200 fpm: level flight is within 200 fpm either way (Appendix 3, 1.3). The warning is the first point where the path levelling off after the pilot's reaction comes within the phase's descending figure. That reaction is 4 s in cruise and 2 s elsewhere: the TSO's 3 s and 1 s plus 1 s for the panel's own lag. Level or climbing there is no descent to recover from, and the TSO's level-flight tables ask only for the caution, so the warning is the path itself coming within 15 m (49 ft) of the ground: rising ground or a mast ahead.
- **Imminent impact.** The path is checked a second time, as the TSO's recovery from level flight: the pilot's reaction at the present climb, a quarter-g pull to a 6° climb at the present groundspeed (or the present climb, if steeper and no more than the manual's climb), then that climb held. Where, within 40 s, it would no longer clear the ground or a mast's top by the warning's margin, **PULL UP** comes. Within 60 s, the caution comes. While **PULL UP** is up the margin is 15 m more, so the warning lasts until the climb has made it.
- **Obstacles.** Up to 32 masts and towers whose tops come within the caution's clearance of the lowest the path could be in the minute, or of an escape's glide. Those ahead come first; those behind the aircraft fill any room left, as the escape's half turn can come back past them. A mast counts as ground at its top where it stands near a point of the path. While a terrain alert is up, each mast is also looked for straight along the track, as well as along the turn: a tower is a point, and a small heading correction bends a 40 s path off it.
- **No answer.** When any point of the path falls where no terrain is loaded, or there is no card, fix, GPS altitude or track, the look-ahead gives no answer: the alerts stay quiet and, in the air, **TERRAIN N/A** says so ([When terrain alerting cannot work](#when-terrain-alerting-cannot-work)). Under the flying speed it does not look, and that is not a loss.
- **The ways out.** Once **TERRAIN**, **OBSTACLE** or **PULL UP** is due, or while the flight director escapes, the same pass also flies the ways out for its escape, each for the whole minute (the climb, flown slower, as far as the path the alert looked along reaches, up to 2 minutes), for the least height over the ground along it: straight on climbing at the flight manual's rate, a half turn each way at the present height, and straight on level. They are only used from an answer the alerts take: never from a GPS altitude the check against the altimeter doubts.

## Against the standard

The standard for a terrain awareness and warning system (TAWS) is the FAA's TSO-C151d (2017). It defers every requirement to RTCA DO-367, which is not public. The revision before it, TSO-C151c (2012), carries the whole standard in its appendices, so the figures here are from TSO-C151c unless another source is named. [Sources](#sources-for-this-comparison)

**Class C** is the class the panel is built to, since 10 December 2026. Appendix 3 of the TSO defines it for "small GA airplanes that are not required to install Class B equipment": Class B with the modifications it lists, and everything of Class B that it does not modify. Class B is what 14 CFR 91.223 asks of turbine aeroplanes with six or more passenger seats; no rule asks a TAWS of anything smaller. Neither class needs a radio altimeter: the height above the ground is GPS altitude minus the terrain database, which is what this panel has. What Appendix 3 changes:

- **Three phases for four:** take-off, cruise and landing, with clearances for "small aircraft flying visually". Level in cruise, 250 ft where Class B asks 700 ft en route.
- **GPS altitude**, "immune to temperature errors and manual correction mis-sets", and shown on a terrain display labelled GSL.
- **The height call** is the pilot's to choose and to switch off, and is an advisory.
- **Words:** "Too low; too low" for the premature descent, and "Terrain; terrain" as the least a warning says.
- **Tests** at the speeds of small aircraft: no terminal tables, Table G from 100 to 250 kt, four of Table I's nine approaches, and accident cases the applicant chooses from the NTSB's.

Until that date the panel used Class B's four phases and clearances. They are set for instrument flight in turbine aeroplanes: below 700 ft over the ground en route they caution, which is much of a flight by sight in a small aeroplane.

Figures marked *read off a graph* come from manufacturers' published envelopes, read to about ±50 ft. Check them against the source before coding them. What is printed in the TSO as a number, or drawn in its Figure 1, is also checked row by row, just inside and just outside each boundary, by `tests/TawsConformance.cpp` in the desktop checks ([Simulator, Conformance](simulator.md#conformance)).

### Functions

| Function | Class A | Class B | Class C | Here |
| --- | --- | --- | --- | --- |
| Forward-looking terrain avoidance (FLTA) | Required | Required | Required, with its own clearances | **Built**, with the clearance of each phase. See [Required terrain clearance](#required-terrain-clearance). |
| Premature descent alert (PDA) | Required | Required | Required, as Class B's | **Built**, as **TOO LOW**, with the panel's own floor. See [Premature descent](#premature-descent). |
| Mode 1, excessive descent rate | Required | Required | Required, as Class B's | **Built**, from GPS height over the store and the barometric descent rate, checked against TSO-C151c's Figure 1 (`TawsConformance`). See [Height alerts](#height-alerts). |
| Mode 3, altitude loss after take-off | Required | Required | Required, as Class B's | **Built** after a take-off, a missed approach or a go-around, by the altimeter. |
| Height callout | "Five hundred" | "Five hundred" | "Five hundred" or a height the pilot chooses, and the pilot's to switch off | **Built**: 500, 400 or 300 ft, or Off, over the runway near one, else over the store's ground. |
| Modes 2 and 4: closure rate, too low with gear or flaps up | Required | Not required | Not required | None. Each needs a radio altimeter or gear and flap positions. |
| Mode 5: below the glideslope | Required | Not required | Not required | **Built** for the panel's own path, as **GLIDEPATH**, on a final flown to a decision altitude; no ILS receiver. [Its rule](guidance/README.md#approaches) |
| Terrain display | Required | Not required; must be able to drive one | Not required; one that goes by GPS altitude shows it, labelled GSL | **Built**, and more than any class asks: synthetic vision, the moving map and the profile, with **GSL** on the last two. |
| Obstacles | Not required | Not required | Not required | **Built**, from the FAA's obstacle file. |
| Failure and loss-of-function annunciation, self-test | Required | Required | Required | **Built**: **TERRAIN N/A** and **TERRAIN FAIL**, and a test at power-on and on a key. See [When terrain alerting cannot work](#when-terrain-alerting-cannot-work) and [The self-test](#the-self-test). |
| Manual inhibit of FLTA and PDA, annunciated | Required | Required | Required | **Built**, with **TERRAIN INHIBIT** shown. See [The inhibit](#the-inhibit). |
| Bank angle | Not required | Not required | Not required | **Built**, in [Alerting](alerting.md). |

### Required terrain clearance

Appendix 3's alternate Table 3.1.1 sets how close the projected path may come to the ground before the look-ahead must alert, by phase of flight, and its paragraph 1.1 names the phases. The panel uses both ([TerrainClearance.h](../../firmware/panel/TerrainClearance.h)).

| Phase | When (Appendix 3, 1.1) | Level flight | Descending | Here |
| --- | --- | --- | --- | --- |
| Cruise | "Anytime the airplane is outside the airport traffic control area" | 250 ft | 200 ft | The same: whenever the other two do not apply |
| Landing | "Inside traffic area and distance to nearest runway threshold is decreasing, and airplane is below 1,000 feet" | 150 ft | 100 ft | The same, with the traffic area taken as 5 NM from the nearest threshold ahead and the 1,000 ft as above it. It begins at 900 ft and is kept to 1,000. Nothing is checked within 1.5 keep-out radii and 400 ft of the field. |
| Take-off | "Positive ROC, inside traffic area, distance to nearest runway threshold is increasing, and airplane is below 1,000 feet" | 100 ft | 100 ft | The same, from the take-off roll at flying speed to 1,000 ft above the runway or 5 NM from the lift-off. A go-around from the landing phase is one too, and so is a climb near a runway with no lift-off seen. |

The TSO gives the traffic area no radius. Its note to the cruise test allows the nearest-runway logic "provided suitable logic is incorporated to ensure that the transitions ... will typically occur only when the airplane is in terminal airspace", and says the distance may reach 10 NM for instrument flight. The panel's 5 NM is Class B's approach distance and its own choice. In take-off the look-ahead must alert within 100 ft and should not alert above 250 ft (Note 1). Class B asks more everywhere but the last mile: 700 and 500 ft en route, 350 and 300 ft in a terminal phase from 15 NM, the landing's figures from 1,900 ft down, and the take-off's up to 1,500 ft. The panel no longer has those figures.

Appendix 3 tests its figures at the speeds of small aircraft. Level in cruise at 100, 150 and 200 kt, 240 ft over a terrain cell must alert, and 340 ft, or 50 ft under that, must not (Table B). Descending, each vertical speed has the lowest height at which the warning may come (column E) and the highest at which any alert may (column F): in cruise for a level-off 500 ft above the ground, landing for one at 250 ft (Tables A and E). `GuidanceChecks` works each row on the alert's own sums, and `TerrainScenes` flies them over Lake Ontario and the Grand Canyon.

| Table | Descent | The warning no lower than | **PULL UP** comes by | No alert above | **TERRAIN** comes by |
| --- | --- | --- | --- | --- | --- |
| A, cruise | 500 fpm | 226 ft | 238 ft | 550 ft | 254 ft |
| A, cruise | 1,000 fpm | 254 ft | 284 ft | 600 ft | 317 ft |
| A, cruise | 2,000 fpm | 317 ft | 402 ft | 800 ft | 469 ft |
| E, landing | 500 fpm | 109 ft | 121 ft | 300 ft | 154 ft |
| E, landing | 750 fpm | 114 ft | 135 ft | 325 ft | 185 ft |
| E, landing | 1,000 fpm | 121 ft | 151 ft | 350 ft | 217 ft |

The panel warns higher than column E because the tables take a pull of 1 g and the panel a quarter g, with 1 s of its own lag on top of the pilot's 3 s in cruise and 1 s landing: a pilot who pulls less than 1 g still levels off above the figure. Every height is under column F. The caution is the same sum with a 6 s lead.

**Timing.** The TSO sets clearances, not seconds. Its Class C tests assume the pilot reacts in 3 s in cruise and 1 s landing, then pulls 1 g, and require the recovery to clear the ground by 200 ft in cruise and 100 ft landing. The panel's **PULL UP** is that test with a quarter g: it comes when such a level-off would no longer keep those figures. Honeywell's KGP 560 cautions about 60 s ahead and warns about 30 s ahead. The panel cautions at 40 s and warns at 20 s. Its own check is that a full-power pull-up at **PULL UP** clears the ridge near Golden Ears, with no margin required.

**Imminent impact.** Table G's cases put the aircraft level 100 to 1,000 ft below a terrain cell, 4 to 30 NM from the runway, and require an alert in time for the pilot's delay and a pull to a 6° climb to clear the cell (§3.1.2, Appendix 2 §2.0), and again with the altitude 200 ft in error. Class C takes its rows from 100 to 250 kt and lets the pull be 1 g. A warning only when the level path comes within 49 ft of the cell came too late for half of them, so the panel's warning also comes when that climb-out would no longer clear the cell. `GuidanceChecks` flies all 16 rows on the look-ahead's own sums, Class B's 300 to 500 kt among them, with a quarter g: every row clears the cell from the caution, by 234 to 2,048 ft, and from **PULL UP**, by 24 to 332 ft; from the caution with 200 ft of error, by at least 234 ft.

**Turns.** The look-ahead must work in turns and its search area should widen in them (§3.1, §3.1.3). The panel follows the present turn, and its corridor widens with distance and with the turn's rate. `TerrainScenes` passes a mast in a standard-rate turn that only the widening can find.

**Nuisance alerts.** A level-off begun ahead of the level by 10 % of the vertical speed must not alert: 2,000 fpm levelling at 500 ft above the ground, and 1,000 fpm on a final levelling at 250 ft (Appendix 3, 4.2 and 4.3). 10 % of a rate in feet a minute is 6 s of it, the caution's lead. A level-off begun that far above the level at a quarter g raises nothing as long as the descending figure plus the level-off's own loss stays under the level-off's height. That holds up to about 4,100 fpm in cruise and 2,900 fpm landing, past every rate in Tables A and E.

### Published approaches

The standard asks that published instrument approaches raise no alert, flown as charted and flown with flight technical errors: 0.3 NM to one side and 100 ft low to the final fix, 50 ft low from it, down at 1,000 fpm to the minimum descent altitude and level to the missed approach point (Appendix 2 §5). Class C keeps four of Table I's nine. `Flights` flies each three times over the full store with the full approach pack, by hand along the lines between its fixes: as charted, and with the errors to the left and to the right ([Tso.h](../../tests/flights/Tso.h)).

| Table I | Flown as | Runs | Lowest over the ground | Terrain alerts |
| --- | --- | --- | --- | --- |
| 3, Windsor Locks, VOR runway 15 | KBDL RNAV (GPS) RWY 15 from DOCEB, to the LNAV minimum of 1,040 ft. The pack, from the FAA's current data, has no VOR approach to that runway. | 3 | 394 ft | None |
| 6, Eagle, LOC DME-C | KEGE LDA RWY 25 from WEHAL, to 8,620 ft. The pack has no LOC DME-C; this is the localizer-type approach published there now. | 3 | 889 ft | None |
| 7, Monterey, LOC DME runway 28L | KMRY LOC RWY 28L from CHRLE, to 1,860 ft | 3 | 600 ft | None |
| 8, Juneau, LDA-1 runway 8 | PAJN RNAV (GPS) Z RWY 08 from SSR, to the LNAV minimum of 1,880 ft: a stand-in. The pack holds the LDA as a plate, with no legs coded. | 3 | 1,434 ft | None |

The only alerts on the twelve runs are the approaches' own advisories (**APPROACHING MINIMUMS**, **MINIMUMS**, **MISSED APPROACH**). What keeps this short of the letter: two procedures have been replaced since 2012 and are flown as published now, and Juneau's LDA itself is not flown. The flights need the full approach pack and are skipped without it: `PACK=<folder holding approach/> tools/flights.sh only=tso-i`.

### Accident cases

Class B's test flies eight airline and corporate accidents whose trajectories the FAA supplies. Class C has the applicant choose its own from the NTSB's general aviation accidents and construct each flight from what is known, and allows the recovery a pull of up to 1 g (Appendix 3, 6.0). Seven are flown, every figure from the NTSB's final report or its public docket: five from the aircraft's own GPS record or the radar's returns, two as straight lines built from the report's speed, track and altitude ([TerrainAccidents.h](../../tests/TerrainAccidents.h)).

Each is flown again over the store, the look-ahead asked once a second as the panel asks it. From the first **PULL UP** the recovery of Appendix 2 §6.2 is worked out, with the quarter g of Class B and not the 1 g Class C allows: a second's delay, a pull of a quarter g more to a 6° climb, straight ahead at the speed then. It must clear what the aircraft hit.

| NTSB | Accident | Flown from | **TERRAIN** before the impact | **PULL UP** before it | The recovery clears what was hit by |
| --- | --- | --- | --- | --- | --- |
| WPR12MA046 | Rockwell 690A, Superstition Mountain, Arizona, 2011: level at 4,500 ft at night, 190 kt | A straight line to the site at the performance study's speed and altitude, on the 105° true read off the NTSB's route figure, and on 100° and 110° | 40 s, 2.1 NM | 20 s, 1.0 NM | 557 ft |
| SEA08FA023 | Cessna T182T, Mount Potosi, Nevada, 2007: a night climb into rising ground | A straight line to the site at the report's averages, 100 kt and a climb of 406 fpm | 70 s, 1.9 NM | 46 s, 1.3 NM | 458 ft, and not the higher ground 0.3 NM past it |
| WPR16FA111 | Cessna R182, Brown Mountain, California, 2016: level at 4,050 ft in cloud on a vector | The radar's returns | 42 s, 1.7 NM | 21 s, 0.9 NM | 466 ft |
| WPR20FA063 | Cessna TR182, Billings, Montana, 2020: level at night into the guy wire of a 185 ft tower on a hill | The aircraft's own GPS record | 57 s, 1.9 NM | 28 s, 0.9 NM | 403 ft, over the tower's top |
| CEN22FA069 | Piper PA-46, Emerald Mountain, Colorado, 2021: below the steps of an approach at night, then a turn into the mountain | The aircraft's own GPS record, then its last ADS-B reports | 52 s, 1.2 NM | 13 s, 0.3 NM | 247 ft |
| IAD05MA006 | Beech King Air 200, Bull Mountain, Virginia, 2004: a missed approach begun late, straight ahead | The radar's returns | 105 s, 3.3 NM | 20 s, 0.6 NM | 88 ft |
| ERA20FA014 | Piper PA-32, Raleigh, North Carolina, 2019: a night descent into 100 ft trees about a mile short of the runway | The radar's returns | None | None | Not told |

What they show:

- **Six of the seven are told**, and the recovery from **PULL UP** clears what was hit in each, with a quarter g.
- **Mount Potosi** is cleared at the site and not past it: the mountain goes on rising behind, and a 6° climb straight ahead meets it 0.3 NM on. The standard's test is the terrain of the accident. A pilot there needs the turn.
- **Billings.** The tower is 185 ft tall, under the 200 ft the obstacle file is cut at, so it is not in the store. The alerts came from the hill it stands on, 46 ft below the flight.
- **Bull Mountain** is the thinnest, 88 ft. The climb was in the take-off phase, a go-around from a landing phase, where the clearance asked is 100 ft.
- **Emerald Mountain**'s warning is the latest, 13 s: the mountain came into the path only as the turn brought it there.
- **Raleigh is not told at all**, and is outside what this function covers. The trees are not in the store, and 150 ft over the ground a mile from the threshold is above the premature descent's line there, 53 ft over the runway.

How far to trust it:

- The flights are positions and altitudes once a second, given to the look-ahead's rules. The panel's sensors, filters, banner and voice are not in them.
- Radar altitudes are to the nearest 100 ft, and a radar's position can be a few tenths of a mile out.
- The Brown Mountain report's coordinates lie 0.4 NM off the radar's track, where the store's ground is 3,373 ft. Its words put the site at about 4,000 ft near the last radar return, and that is where the radar's track meets the store's ground: the track is what is flown.
- At Billings the NTSB gives the wreckage, not the tower. The tower's place is worked out from it, 1,450 ft back along the 295° the report gives.
- An eighth accident, LAX04FA205 near Julian, California, was left out: its report gives no speed and no track.

### Alerts, words and order

| | TSO-C151c, Class C (Appendix 3, Table 4-1) | Here |
| --- | --- | --- |
| FLTA caution | At least "Caution, terrain; caution, terrain", amber. Class B adds "Terrain ahead; terrain ahead", both selectable | **TERRAIN**, "Caution, terrain. Caution, terrain.", or **OBSTACLE**, "Caution, obstacle. Caution, obstacle." Class B's other set is not offered: one set of words to learn, and Class C does not ask for it |
| FLTA warning | At least "Terrain; terrain", red. Class B: "Terrain, terrain; pull up, pull up" or "Terrain ahead, pull up; terrain ahead, pull up" | **PULL UP**, "Terrain, terrain. Pull up, pull up."; "Obstacle" in place of "Terrain" for a mast |
| PDA | "Too low; too low", amber. Class B: "Too low terrain" | **TOO LOW**, "Too low. Too low." |
| Inhibit | Its status shown (§9.1) | The **TERRAIN INHIBIT** chip |
| Self-test | Its failure shown (§8) | **TERRAIN FAIL**; passed on the pilot's key, **TERRAIN TEST OK**, "Terrain system test OK" |
| Altitude cross-check | Recommended (§5.5); no alert set | **CHECK ALTIMETER**, "Check altimeter setting", an advisory with the setting GPS suggests where it is good to 0.10 inHg, when the setting is the likely fault; **TERRAIN N/A** when GPS is |
| Loss of function | Shown (§5.6); Garmin says **TAWS N/A**, "TAWS not available", then "TAWS available", and **TAWS FAIL** | **TERRAIN N/A**, "Terrain not available"; "Terrain available"; **TERRAIN FAIL**, "Terrain system failed" |
| Mode 1 | "Sink rate", amber; "Pull up", red | **SINK RATE**, "Sink rate. Sink rate."; **PULL UP**, "Pull up" |
| Mode 3 | "Don't sink", amber | **DON'T SINK**, "Don't sink. Don't sink." |
| Callout | "Five hundred" or the selected altitude, an advisory (Note 1); the height and whether it is said are the pilot's to choose (3.3c) | **500 FT**, "Five hundred", an advisory; **400 FT** or **300 FT** when chosen; or Off |
| Repeat | At least once a second while it lasts; Honeywell repeats the caution about every 7 s | A warning 0.6 s after each phrase; a caution every 10 s |

Appendix 3 leaves Class B's priority as it is, highest first (Table 4-3): sink rate pull-up, terrain pull-up, terrain caution, PDA, "500", sink rate, don't sink. The panel puts **PULL UP**, from FLTA or Mode 1, below **GROUND CONTACT** and **STALL** and above everything else, then **TERRAIN** or **OBSTACLE**, **TOO LOW**, **SINK RATE** and **DON'T SINK** first among the cautions. One banner serves both pull-ups; when both are due it is said as the sink rate's, "Pull up", the first in the table. That is the table's order, except that the height call is an advisory under every caution, which is what Note 1 of Appendix 3's Table 4-1 calls it (see [Decisions](#decisions)).

With the alert volume Off, the warnings, these cautions and the height call are still said, at Low: the TSO gives no way to silence the terrain alerts but the inhibit, and the call has an Off of its own ([Alerting](alerting.md#spoken-alerts)).

### Altitude, position and data

- **Position.** The TSO wants GNSS equipment approved to its own TSOs (C129a, C145, C146, C196), and Appendix 3 does not relax that. The panel's receiver is a u-blox module.
- **Altitude.** Class C must work from an altitude "immune to temperature errors and manual correction mis-sets", which is GPS's, and a terrain display should show that altitude, labelled GSL (Appendix 3, 1.2). The panel takes GPS altitude with a vertical accuracy estimate under 150 ft, checks it against the altimeter with a provisional limit ([GPS altitude against the altimeter](#gps-altitude-against-the-altimeter)), and shows it as **GSL** on the map and the profile. No public figure was found for the accuracy a TAWS requires.
- **Invalid position.** FLTA and PDA must be inhibited and the loss of function shown (§5.6). Garmin's units say **TAWS N/A** and "TAWS not available", then "TAWS available" when it returns, and **TAWS FAIL** for a bad database. The panel goes quiet and says **TERRAIN N/A**, "Terrain not available", then "Terrain available" when it returns, and **TERRAIN FAIL** for a store that fails its checks.
- **The data's integrity.** The TSO points to DO-200A as a guide for processing the database (§6.2). The panel's store is checked from the tool that builds it to every read on the panel ([The store's checksums](#the-stores-checksums)), against requirements written down ([What the data must be](#what-the-data-must-be)). There is no audited process behind it, and the runway file comes from a volunteer source.
- **The database.** 30 arc-seconds within 30 NM of airports with a runway of 3,500 ft or more, and 15 or 6 arc-seconds within 6 NM of a runway where the terrain needs it (§6.3). The panel's store is 3 arc-seconds (about 90 m) everywhere, finer than required. It is a surface model: tree tops and roofs, which errs on the side of alerting early over forest.

### Display colours

Class A's display must show terrain relative to the aircraft's altitude and set alerting terrain apart; terrain more than 2,000 ft below may be left out (§3.5). AC 23-18 gives red for terrain well above the aircraft, amber about level with it and green well below. Garmin's Class B units colour terrain red from 100 ft below the aircraft upward and yellow from 100 to 1,000 ft below. The panel's synthetic vision, map and profile colour ground amber from 100 ft below the aircraft upward and red only while **PULL UP** is up. Nothing marks the band from 100 to 1,000 ft below.

## If it fails

What happens when the terrain alerting is lost or wrong, taken one failure at a time and assuming each does happen. This is the evaluation the FAA's NORSEE policy asks of equipment no rule requires (§1.4: it "assumes the equipment will fail", and covers misleading information as well as loss), for the terrain alerting alone. The whole unit's, with its attitude and its flight director, is the certification track's subject and is not on this page.

**How bad.** TSO-C151d classes a false warning, a loss that is not told and misleading information from a Class C TAWS as a minor failure condition. The reasoning is the installation's: an aeroplane no rule asks a TAWS of, flown by a pilot who can see the ground, with the aircraft's own instruments untouched. That holds only while the alerts are an aid. A pilot who descends in cloud or on a dark night because the panel is quiet has made them the only thing between the aircraft and the ground, and nothing below is good enough for that ([Operating limitations](#operating-limitations)).

| Failure | What the pilot has | What catches it | Left open |
| --- | --- | --- | --- |
| **Lost, and told.** No card, no store, no fix, a doubted GPS altitude, ground not yet read, a store that fails its checks, the rules' test failed | **TERRAIN N/A** or **TERRAIN FAIL**, said once in flight, and a chip for as long as it lasts. No terrain alerts. The laser's closure on the ground stands in, late | [When terrain alerting cannot work](#when-terrain-alerting-cannot-work); `GuidanceChecks`, `RenderScreens`, `Flights` `abn-jam-valley` | Nothing: the pilot is as without the panel, and knows it |
| **Lost, not told: the look-ahead stops answering** | **TERRAIN N/A** after 5 s without an answer | The answer's age is watched, not the task | A panel that freezes whole says nothing: the unit's, not this page's |
| **Lost, not told: part of the store is gone** | In a sealed store, **TERRAIN FAIL**. In one never sealed, sea where there is land, and no alert there | The list of the store's files; `TerrainStoreChecks` | An unsealed store. The panel reports `sums=none` at start-up and nowhere a pilot looks |
| **Lost, not told: the obstacle file is missing or old** | Terrain alerts without the masts, or without the new ones | Nothing | Open. [Keeping it fit](#keeping-it-fit) is by the calendar |
| **Lost, not told: the speaker** | The banner and its colour, with no voice | The pilot's test before flight, heard | Nothing watches the amplifier in flight |
| **Lost, not told: the inhibit left on** | The **TERRAIN INHIBIT** chip | Two taps to set it; never kept across a power-off | The chip is all there is |
| **Misleading: no alert where one is due, from a wrong position** | Nothing: the display shows all well | The receiver's own flags and accuracy; **GPS INTERFERENCE** | A position wrong with no flag. An approved receiver's integrity monitoring is what answers it (F-15) |
| **Misleading: no alert, from a wrong GPS altitude** | **TERRAIN N/A** when the altimeter disagrees in a way no setting explains; **CHECK ALTIMETER** otherwise | [GPS altitude against the altimeter](#gps-altitude-against-the-altimeter) | An error that creeps in slowly and holds; the check's limits are provisional |
| **Misleading: no alert, from a store damaged since it was built** | **TERRAIN FAIL** at the read | A checksum on every table, index and chunk of heights | An unsealed store |
| **Misleading: no alert, from data that was wrong or absent when built** | Nothing | Nothing on the panel | A height the source has wrong, trees and thin masts the radar missed, obstacles under 200 ft, wires, a field in no store ([What the data must be](#what-the-data-must-be)) |
| **Misleading: no alert, because the rules are broken** | **TERRAIN FAIL** at the next power-on | The rules' test against known answers at every power-on; the desktop checks | A fault that appears in flight is not found until then |
| **Misleading: a false TERRAIN or PULL UP** | A caution or a warning for ground that is clear. The pilot climbs or turns; the flight director's escape, if engaged, turns the aircraft | The keep-outs, the phase's clearance, the holds; the standard's no-alert cases, Table I's approaches and the end-to-end flights, none with a false terrain alert | A climb into an airspace or toward cloud, by sight a nuisance. Repeated, it teaches the pilot to ignore the alert, or to fly with the inhibit on |
| **Misleading: a false TOO LOW, SINK RATE, DON'T SINK or height call** | A caution or an advisory near the ground | The quiet cases of §3.2; the envelopes' checks | Mode 1's and Mode 3's envelopes are provisional |

What it comes to: every loss the panel can see, it tells. The failures that stay hidden are a position wrong without a flag, data that was wrong or absent when the store was built, and an old obstacle file. None of them touches an instrument the aircraft needs, and each leaves the pilot where a pilot without the panel is, provided the pilot has not handed the looking-out to it. No rate is worked out for any of them.

## Operating limitations

What a pilot's guide would carry for the terrain alerting, written as its limitations. The first two are the statements the NORSEE policy requires word for word (§1.6.2.5); none of this is approved by anyone.

1. The True Horizon terrain alerting is not a required system and may not be used as a substitution for the certificated aircraft system.
2. No operational credit may be taken for installation of the True Horizon terrain alerting.
3. It is an aid to a pilot who is looking outside. It is not to be used to descend, to fly lower, or to continue into cloud, darkness or reduced visibility.
4. The terrain shown on synthetic vision, the map and the profile is for awareness. It is not to be navigated by, nor used to pass between or over terrain or obstacles.
5. Its clearances are those of TSO-C151c's Class C, for flight by sight: in cruise it is silent until the path comes within 250 ft of the ground. It does not give an instrument flight's clearance.
6. It does not know trees, wires, or obstacles under 200 ft, nor a runway or an obstacle that is not in its files. It covers North and Central America and the Caribbean only.
7. **TERRAIN N/A**, **TERRAIN FAIL** or **TERRAIN INHIBIT** on the display means there are no terrain alerts.
8. **PULL UP** and **TERRAIN** are acted on first and questioned afterwards, unless the ground is in sight and clear.
9. The inhibit is for a landing the alerts would cry out through, at a field or a strip the store does not know. It is taken off afterwards.

### Keeping it fit

What keeps the terrain alerting and its data fit, as maintenance information would give it. The unit's own upkeep, its cell, its mount and its connectors, is not on this page.

| When | What |
| --- | --- |
| At every power-on | The panel tests the alert rules and the phrases itself. **TERRAIN FAIL** means it is not flown as a terrain aid until the cause is found ([The self-test](#the-self-test)). |
| Before each flight | **Settings → Systems → Terrain → Test**, heard: the phrase from the speaker is the only check of the speaker. |
| After every copy to a card | `python tools/terrain.py verify <the card's root>`. A card that fails is copied again, and replaced if it fails twice. |
| Every 56 days, the cycle of the FAA's obstacle file, or sooner | Rebuild `obstacles.bin` from the day's file and send it to the card ([Preparing the card](#preparing-the-card)). The runways with it: OurAirports changes daily. |
| When the store is rebuilt, or was sealed before 10 December 2026 | `python tools/terrain.py seal`, then verify. An unsealed store is not checked at all. |
| After any change to the firmware | The desktop checks (`tests/run.sh`) before it is flashed; `TerrainScenes` and `Flights` over the full store when the alert rules or the store's reader changed. |
| After **TERRAIN FAIL** in flight | Read the cause on USB ([What the panel reports](#what-the-panel-reports)); verify the card. |

## Readiness

How far the terrain alerting is from each standard, row by row. A row is **Done** when the test named for it passes, **Partial** when part of it exists, **Open** when nothing does. The figures count the weight of the rows done, a partial row counting half, over the weight of all: [terrain_readiness.py](../../tools/terrain_readiness.py) counts them from the tables below, and the desktop checks fail if the scoreboard is not what the rows give. They are a count of rows, not of cost or of time: the open rows are the dear ones.

<!-- readiness:start -->
| Against | Done | Partial | Open | Ready |
| --- | --- | --- | --- | --- |
| **Class C, the functions** (TSO-C151c Appendix 3) | 10 | 8 | 1 | **73 %** |
| **Class C, the approval** (TSO-C151d: what an authorization asks besides) | 1 | 6 | 6 | **29 %** |
| **NORSEE** (PS-AIR-21.8-1602, section 1) | 3 | 6 | 7 | **40 %** |
| *A Class C TSO authorization: the functions and the approval together* | | | | *53 %* |
<!-- readiness:end -->

Read them this way:

- **The standard is Class C**, TSO-C151c's class for small aircraft that no rule asks a TAWS of, since 10 December 2026. The same day, against Class B and before the work that followed, the functions stood at 65 %, the approval at 17 % and NORSEE at 33 %.
- **The functions are nearly all there, and the approval is mostly ahead.** What a Class C TAWS does, the panel does, and the standard's public tests are flown on the desktop. What an authorization asks besides is evidence in a form an auditor accepts, a laboratory's tests and an approved GPS, and little of it exists.
- **What keeps the functions short of 100 %** is not software that could be written today: an approved GPS receiver, two documents that are not public (DO-367, DO-161A), a person listening to the new phrases, and one approach the data does not code.
- **Nothing here is an approval or a claim of one.** The panel is not a TAWS, has not been flown, and no authority has seen it.
- **The whole unit is weighed elsewhere.** These rows are the terrain alerting's alone. The box also shows an attitude and flies a flight director, and an approval is of the article, not of one function of it.

### Class C, the functions

What TSO-C151c asks a Class C TAWS to do and to pass: Appendix 3, and everything of Appendices 1 and 2 that it leaves as written. Each row's requirements are numbered and traced in [Terrain requirements](terrain-requirements.md).

| ID | What the standard asks | What exists | What is missing | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| F-1 | Forward-looking alerting to the required terrain clearance of each phase (Appendix 3 §1.1 and alternate Table 3.1.1; its Tables A, B and E) | The look-ahead with each phase's figures; `TerrainScenes` flies Tables A, B and E over the full store and `GuidanceChecks` checks the same sums | Nothing | 3 | Done |
| F-2 | Imminent terrain impact (§3.1.2; Appendix 2 Table G, for Class C from 100 to 250 kt) | The climb-out test; `GuidanceChecks` flies all 16 rows of Table G with a quarter g, and again with 200 ft of error | Nothing | 2 | Done |
| F-3 | Alerts in turning flight, the search widened for the turn (§3.1, §3.1.3) | The path follows the present turn, and its corridor widens with the turn's rate; `TerrainScenes` passes a mast that only the widening finds | Nothing | 1 | Done |
| F-4 | Premature descent alert, quiet in the pattern, at 1,000 ft and on the circle (§3.2; Appendix 2 §3.0, Table H: for Class C as written) | [**TOO LOW**](#premature-descent); `GuidanceChecks` works Table H and every case of §3.2; `std-too-low` flies into it; the other end-to-end flights land without it | Nothing. The floor and the criteria are the panel's proposal, as the TSO asks | 3 | Done |
| F-5 | Excessive descent rate, Mode 1 (§3.4a; the envelope of DO-161A) | **SINK RATE** and **PULL UP** by GPS height over the store; `TawsConformance` holds both 100 fpm inside the lines of TSO-C151c's Figure 1 | The figure is a picture, read to about 100 fpm and 50 ft. DO-161A, which has the envelope as numbers, is not in hand | 2 | Partial |
| F-6 | Altitude loss after take-off and after a missed approach, Mode 3 (§3.4b; DO-161A) | **DON'T SINK** after a lift-off, a missed approach and a go-around; `TawsConformance` holds the panel's own envelope | The envelope is not DO-161A's | 2 | Partial |
| F-7 | A height call, "Five hundred" or a height the pilot chooses, that the pilot can switch off (§3.4c; Appendix 3 §3.3c) | **500 FT**, **400 FT** or **300 FT**, or Off, by a setting that is kept | Nothing | 1 | Done |
| F-8 | Each alert in its colour and its words (Appendix 3 Table 4-1) | Amber and red banners; "Caution, terrain", "Terrain, terrain. Pull up, pull up.", "Too low. Too low."; `InstrumentChecks` ties banner, phrase and page together | The nine phrases new on 10 December 2026 have not been listened to by a person | 2 | Partial |
| F-9 | The alerts in the order of Table 4-3 | The same order, with the sink rate's phrase first when both pull-ups are due | The height call is an advisory under every caution, by [decision](#decisions): the table puts it above sink rate | 1 | Partial |
| F-10 | With no valid position or altitude: the path ahead and the premature descent inhibited, and the loss shown (§5.6) | **TERRAIN N/A**, said once and kept as a chip, then **TERRAIN AVAILABLE** | Nothing | 2 | Done |
| F-11 | A failure monitor of the equipment, its power, its inputs and its outputs, and a self-test (§7, §8) | [The self-test](#the-self-test) at power-on and on a key; the inputs watched (fix, altitude, the store); **TERRAIN FAIL** | Nothing watches the speaker's amplifier, the display's output or the supply; the pilot's test is how those are seen | 2 | Partial |
| F-12 | An inhibit of the path ahead and the premature descent that leaves the other alerts, shown while on (§9.1) | [The inhibit](#the-inhibit), with **TERRAIN INHIBIT** shown | Nothing | 1 | Done |
| F-13 | A terrain and airport database fine enough near airports (§6.3) | 3 arc-seconds everywhere, finer than the 6 to 30 asked | Nothing | 1 | Done |
| F-14 | The database processed so that it stays what it was made as (§6.2, with DO-200A as a guide), and able to be updated (§6.4) | [What the data must be](#what-the-data-must-be), written down; checksums from the builder to every read on the panel; a sealed store knows a file that is gone; `terrain.py verify` for the card; obstacles updated over USB | The sources' accuracies are their makers' figures and not checked against survey; the runway file is from a volunteer source; obstacles under 200 ft are left out | 2 | Partial |
| F-15 | A position source approved to a GNSS TSO (§5.3; Appendix 3 does not relax it) | A u-blox receiver with WAAS | An approved receiver: hardware | 2 | Open |
| F-16 | Altitude to the accuracy of DO-229D, checked against a second source (§5.5) | GPS altitude with the receiver's own accuracy under 150 ft, [checked against the altimeter](#gps-altitude-against-the-altimeter) | The accuracy shown to DO-229D; the check's limits are provisional | 1 | Partial |
| F-17 | GPS altitude, immune to temperature and to a wrong setting, shown on the terrain display and labelled GSL (Appendix 3 §1.2) | The alerts work from GPS altitude; **GSL** on the map and the profile; `RenderScreens` draws both | Nothing | 1 | Done |
| F-18 | No nuisance alerts: the level-offs of Appendix 3 §4.2 and §4.3, and Table I's approaches 3, 6, 7 and 8 flown with flight technical errors (§5.1) | The level-offs in `TerrainScenes` and `GuidanceChecks`; [the four approaches](#published-approaches), each flown three times in `Flights` with no terrain alert | Juneau's LDA is flown as an RNAV approach to the same runway: the data has no legs for it. Two procedures are their present-day successors | 2 | Partial |
| F-19 | Accident cases chosen from the NTSB's, each recovery clearing the terrain (Appendix 3 §6.0; Appendix 2 §6.1 to §6.3) | [Seven cases](#accident-cases) in `TerrainScenes`: six told, each recovery clear of what was hit with a quarter g; one outside the function, and said so | Nothing the standard asks. The cases give positions to the look-ahead's rules, not flights to the whole panel | 2 | Done |

### Class C, the approval

What a TSO-C151d authorization asks besides the functions. TSO-C151d classes a false warning, a loss that is not told and misleading information from a Class C TAWS as a **minor** failure condition, where Class B's are major. That sets the software's level at DO-178C Level D: requirements, tests from them and control of the configuration, with no measure of the code's coverage and no review of its structure. It asks the same environmental tests to DO-160G and the same quality system (14 CFR 21.608) of every class. The plans, the whole unit's safety assessment and the software's records are the subject of the project's certification track, which is another branch's work; the rows here are the terrain alerting's.

| ID | What an authorization asks | What exists | What is missing | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| A-1 | The standards in hand: RTCA DO-367, which TSO-C151d defers to, and DO-161A | The public TSO-C151c, which carries the standard before it | Both documents | 2 | Open |
| A-2 | Requirements written down, each traced to the test that shows it (for Level D, the high-level requirements) | [Terrain requirements](terrain-requirements.md): each numbered, with its source in the TSO, its code and its check | Nothing | 2 | Done |
| A-3 | The software plans of DO-178C | Nothing in that form on this page | The plans | 2 | Open |
| A-4 | Tests from the requirements, run on the target, with their results kept | The desktop checks, `TerrainScenes` and the end-to-end flights; the rules' own test at each power-on of the panel | The tests on the target's processor; results kept as records | 2 | Partial |
| A-5 | Configuration management and problem reports; a software part number the unit shows | Git and the desktop checks | A version the panel shows; problem reports as records | 1 | Partial |
| A-6 | The compiler, the real-time kernel and the libraries the software is built on, accounted for | Nothing | Evidence for ESP-IDF, FreeRTOS and the Arduino core, or other ones | 2 | Open |
| A-7 | The hardware's design assurance | Development boards on a breadboard | A designed board | 2 | Open |
| A-8 | Environmental qualification to DO-160G | Nothing | Every test, in a laboratory | 3 | Open |
| A-9 | A safety assessment that shows the failure conditions and their rates | [If it fails](#if-it-fails): each way the terrain alerting can be lost or mislead, and what catches it | The rates; the whole unit's assessment | 2 | Partial |
| A-10 | The data's process: DO-200A or B, with requirements on each supplier | [What the data must be](#what-the-data-must-be); the builder's checks and seal | The process as records; an agreement with any supplier | 2 | Partial |
| A-11 | A quality system, and the article marked (14 CFR 21.608, 45.15), for Class C as Class C | Nothing | Both | 2 | Open |
| A-12 | The standard's tests shown on the bench, and the installed system in flight (DO-367 §2.4; AC 23-18) | The public tables, the approaches and the accident cases flown on the desktop | Bench and flight tests: the panel has not flown | 3 | Partial |
| A-13 | Operating instructions, limitations and installation instructions | The system pages; [Operating limitations](#operating-limitations) | A pilot's guide and an installation manual | 1 | Partial |

### NORSEE

NORSEE is the FAA's name for non-required safety enhancing equipment: its policy PS-AIR-21.8-1602 of 31 March 2016 gives a letter of approval, under 14 CFR 21.8(d), for equipment that no rule requires and whose failure is minor. It names "terrain advisory (such as a terrain awareness and warning system (TAWS))" among the kinds it is for. It prescribes no standard: the maker proposes the minimum design requirements, usually an industry standard, and certifies that the article meets them. The letter approves the design and its production; it is not an approval to install. The policy was read whole on 10 December 2026, and what follows is section 1 of it against the terrain alerting.

Where the panel exceeds what the policy asks:

- **What it does.** The policy sets no functions for a terrain advisory. Held to TSO-C151c's Class C, which no rule asks of any aircraft, the panel has every function of the class, with obstacles, a terrain display and a glidepath alert besides, and a recovery worked at a quarter of the pull the class allows.
- **Saying whether it works** (§1.5: "the system status (that is, operation or failure) should be conveyed"). **TERRAIN N/A**, **TERRAIN FAIL**, **TERRAIN AVAILABLE** and **TERRAIN INHIBIT**, a test at power-on and one on a key.
- **Standing apart from the aircraft's own systems** (§1.4). Its own GPS, its own pitot-static probe and its own sensors: nothing is taken from, or given to, a system the aircraft needs.

Where it meets it: the kind of equipment; a description of what it does, how well and within what limits (§1.6.2.2), which is this page; the two statements its operating limitations must carry ([Operating limitations](#operating-limitations)); and a failure condition its standard calls minor. TSO-C151d rates a Class C TAWS's false warning, untold loss and misleading information minor, which is what section 1 of the policy is for. Class B's are major, and would have put the application under section 2, with 14 CFR 23.1309 and a full assessment.

Where it falls short:

- **The safety evaluation is written for the terrain alerting only.** [If it fails](#if-it-fails) assumes it fails and covers loss and misleading information, as §1.4 asks. The policy's evaluation is of the equipment, and the rest of the unit's is not on this page.
- **No package.** No configuration with part numbers and a software revision, no installation instructions, certifying statement or marking, and no notice on the display that it is not a primary instrument.
- **No quality system** (§1.9's fourteen elements), and no way yet of hearing from the field.
- **Its effect on the aircraft is untested** (§1.4, item 3): two radios in the cabin, a lithium cell, and a mount in the pilot's view.
- **A U.S. manufacturer.** The approval is given "to a U.S. manufacturer" and passes only to another.

| ID | What the policy asks | What exists | What is missing | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| N-1 | Equipment no rule requires, of a kind that enhances safety (Mission objective) | A terrain advisory, which the policy names | Nothing | 1 | Done |
| N-2 | Minimum design requirements proposed, an industry standard for choice, and shown to be met (§1.1, §1.2) | TSO-C151c's Class C, compared row by row [above](#class-c-the-functions) and traced in [Terrain requirements](terrain-requirements.md) | The standard itself (DO-367), the rows above that are not done, and a report of compliance | 2 | Partial |
| N-3 | A safety evaluation that assumes the equipment fails, covers loss and misleading information, and shows nothing worse than minor (§1.4) | [If it fails](#if-it-fails), for the terrain alerting; TSO-C151d's own rating of a Class C TAWS, minor | The evaluation for the whole unit | 3 | Partial |
| N-4 | Separate from the primary systems, needing nothing from them, and without adverse effect on them (§1.4, items 1 to 3) | Its own sensors, GPS, probe and cell; no wire to the aircraft but power | Its radios, its cell and its mount tested for their effect on the aircraft | 2 | Partial |
| N-5 | Whether it is working or has failed is conveyed to the pilot (§1.5) | **TERRAIN N/A**, **TERRAIN FAIL**, **TERRAIN INHIBIT**, the power-on test and the pilot's | Nothing | 2 | Done |
| N-6 | No exceptional skill, workload or training; the pilot understands its limits (§1.5) | One alert at a time, each with its line; the limits on this page | A pilot's guide; a pilot's judgement of it in flight | 1 | Partial |
| N-7 | The configuration: drawings, specifications, part numbers, the software revision (§1.6.2.1) | Wiring drawings and a parts list for a breadboard; Git | A designed article with part numbers; a software revision the unit shows | 2 | Partial |
| N-8 | What it does: functions, performance, limits, accuracy (§1.6.2.2) | This page and [Alerting](alerting.md) | Nothing | 1 | Done |
| N-9 | Installation instructions, with the notice that the installation is supplemental only (§1.6.2.3) | [Build the hardware](../guides/build-the-hardware.md), for a bench | Instructions for an aircraft, with the notice | 1 | Open |
| N-10 | Maintenance information, and operating limitations with the policy's two statements (§1.6.2.4, §1.6.2.5) | [Operating limitations](#operating-limitations), with both statements; [Keeping it fit](#keeping-it-fit), for the terrain alerting and its data | The unit's own: its cell, its mount, its connectors | 1 | Partial |
| N-11 | A placard or a notice on the display, if the evaluation asks one: not for use as a primary instrument (§1.6.2.7) | The warning at the head of every page of these documents | A notice on the panel | 1 | Open |
| N-12 | Failures, malfunctions and defects reported (14 CFR 21.3), and a record from the field (§1.6.2.6, §1.13) | The blackbox, which keeps each alert and each fault | A way for a report to reach the maker and the FAA | 1 | Open |
| N-13 | The request for the letter, with the certifying statement (§1.6, §1.6.2.8, §1.10) | Nothing | Both | 1 | Open |
| N-14 | A quality system of fourteen elements, declared (§1.9) | Design data and documents under Git with local checks | The other twelve, and the declaration | 3 | Open |
| N-15 | Each major component marked with the holder's name, the part number and "21.8(d)" (Appendix 1) | Nothing | The marking | 1 | Open |
| N-16 | A U.S. manufacturer (Summary; §1) | Nothing | One | 1 | Open |

## Gaps and ideas

Every function of Class C is built. What is left, most useful first; the rows of [Readiness](#readiness) say what each would move.

1. **Listen to the new phrases.** The nine phrases spoken on 10 December 2026 ("Caution, terrain", the pull-ups, "Too low. Too low.", "Four hundred", "Three hundred", "Terrain system test OK") have not been heard by a person; the ten of the first round were read back correctly by a speech recogniser. `python tools/voice_wav.py <folder>` writes them as .wav files (F-8).
2. **Reseal the card's store.** A store sealed before the list of files existed is failed by this firmware: `python tools/terrain.py seal <store>` writes the list ([Preparing the card](#preparing-the-card)).
3. **The envelopes from the standard.** Mode 1's is checked against a figure read off a picture, and Mode 3's is the panel's own. DO-161A has both as numbers (F-5, F-6).
4. **Juneau's LDA.** The approach pack holds it as a plate with no legs. Coded, it would be Table I's case 8 itself (F-18).
5. **A notice on the panel** that it is not a primary instrument, and the software's revision shown (N-11, N-7, A-5). Both are in hand on other branches, the certification track's and the interface's, and were left to them.
6. **The inhibit on the phone.** The app shows **TERRAIN FAIL** and **TERRAIN N/A**; the link has no chip for **TERRAIN INHIBIT** yet.
7. **Obstacles under 200 ft.** The builder leaves them out, and the tower at Billings was one ([Accident cases](#accident-cases)). The FAA's file has them. Whether they can be added without alerts on every landing has not been tried.
8. **The accident near Julian** (LAX04FA205), with a track from its docket if one can be had, and the accident cases flown through the whole panel as the end-to-end flights are.
9. **The tests on the panel's own processor**, their results kept (A-4), and a monitor of the speaker's amplifier (F-11).
10. **A band from 100 to 1,000 ft below** on the map and the profile, as Garmin's yellow.

Done from this list: the clearance by phase of flight ([How the look-ahead works](#how-the-look-ahead-works)); saying when terrain alerting cannot work and checking GPS altitude against the altimeter ([When terrain alerting cannot work](#when-terrain-alerting-cannot-work)); Modes 1 and 3 and the height call, and Mode 3 after a missed approach or a go-around ([Height alerts](#height-alerts)); imminent impact, checked against Table G ([Against the standard](#against-the-standard)); the premature descent ([Premature descent](#premature-descent)); [the inhibit](#the-inhibit); [the self-test](#the-self-test); the TSO's words ([Alerts, words and order](#alerts-words-and-order)); the store's checksums and its list of files ([Preparing the card](#the-stores-checksums)); Table I's approaches ([Published approaches](#published-approaches)); the accident cases ([Accident cases](#accident-cases)); a scene for the turn; the standard's Class C figures in place of Class B's.

Beyond Class C, Class A's Mode 5 is built for the path the panel flies, as **GLIDEPATH**: [its rule](guidance/README.md#approaches).

### Sources for this comparison

- FAA, [TSO-C151d](https://skybrary.aero/sites/default/files/bookshelf/32933.pdf) (2017) and [TSO-C151c](https://skybrary.aero/sites/default/files/bookshelf/4189.pdf) (2012), Appendices 1 to 3. The Mode 1 figure of TSO-C151c Appendix 2 is a picture in the public copy, blank as text; `TawsConformance` takes its lines from the picture.
- FAA, [AC 23-18](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_23-18.pdf), installation of TAWS in Part 23 aeroplanes.
- FAA, policy statement [PS-AIR-21.8-1602](https://www.gajsc.org/wordpress/wp-content/uploads/2016/08/PS-AIR-21.8-1602.pdf), approval of non-required safety enhancing equipment (NORSEE), 31 March 2016: a copy of the FAA's text, read whole.
- [14 CFR 91.223](https://www.law.cornell.edu/cfr/text/14/91.223) and [14 CFR 135.154](https://www.law.cornell.edu/cfr/text/14/135.154).
- Garmin TAWS-B pilot's guide pages: [FLTA](https://www8.garmin.com/manuals/webhelp/GUID-7317DC85-4516-4684-BBAF-FD7BE84D5E86/EN-US/GUID-DF252D12-2383-401E-BF3C-F16E29FE567E.html), [PDA](https://www8.garmin.com/manuals/webhelp/GUID-7317DC85-4516-4684-BBAF-FD7BE84D5E86/EN-US/GUID-A3019B09-685C-4B8E-B1D6-8C9D421C55E4.html), [excessive descent rate](https://www8.garmin.com/manuals/webhelp/GUID-7317DC85-4516-4684-BBAF-FD7BE84D5E86/EN-US/GUID-5B9C4BCF-D5EB-4777-A957-21C6D6AB29F7.html), [negative climb rate](https://www8.garmin.com/manuals/webhelp/GUID-7317DC85-4516-4684-BBAF-FD7BE84D5E86/EN-US/GUID-9CBE746D-0FDF-460C-A07D-E8E1EB365713.html).
- Honeywell [KGP 560 pilot's guide](https://www.seaerospace.com/product_resources/KGP560_PG.pdf).
- NTSB final reports and public dockets, through [CAROL](https://data.ntsb.gov/carol-main-public/basic-search), for WPR12MA046, SEA08FA023, WPR16FA111, WPR20FA063, CEN22FA069, IAD05MA006 and ERA20FA014. The tracks are the dockets' own: the GTN 750 records of WPR20FA063 and CEN22FA069, and the radar data of the others.
- Not public, and not read: RTCA DO-367, DO-161A and DO-229D.

## Decisions

The choices that shape this system, why, and the check that would catch a regression. [How to add one](../design/decisions.md).

| Decision | Reason | What to check |
| --- | --- | --- |
| Judge a premature descent by the height against a floor that rises with the distance to the nearest runway: 0 ft at 0.5 NM, 150 at 2, 300 at 5, 400 at 12, 500 at 15, earlier by the height a descent takes to stop. | The TSO asks for the alert and leaves the figures to the maker. The floor has to pass under every case the TSO says must stay quiet (800 ft in the pattern, 1,000 ft at 10 to 15 NM, a circle 300 ft clear within 2 NM, a minimum altitude 350 ft over the runway from 5 NM) and still leave a recovery above the runway from Table H's descents. | `GuidanceChecks` `prematureChecks`: the floor's points, Table H, every quiet case of §3.2 and §5.1. |
| Measure that distance to the nearest point of the nearest runway, whichever way it lies, not to the threshold the phase is judged from. | The phase's threshold is the nearest one *ahead*. Over the runway being landed on, that is another runway's, half a mile or a mile off: a touch-and-go and a circling approach at Paine Field raised the alert at 35 to 46 ft over the runway they were landing on. | `Flights` `pae-touch-go` and `pae-circle` land without it; `std-too-low` raises it 5 NM out. |
| Within 5 NM, judge by the lower of the height over the ground and the height over the runway. | A field on a bluff or a plateau: the ground short of it is far below, the look-ahead is content, and the descent is going to the runway's elevation, not the valley's. | `Flights` `std-too-low`: 850 ft over the water, 290 ft over Paine Field's runway, told at 5.0 NM. `GuidanceChecks`: the valley and the hill within 5 NM. |
| The inhibit takes two taps, shows a chip for as long as it lasts, and is never kept across a power-off. It stops the terrain store's alerts and leaves **SINK RATE**, **DON'T SINK** and the height call. | TSO-C151c §9.1 asks exactly that split, and AC 23-18 that it be guarded against a reflex. An inhibit that outlived the flight it was set for would be a terrain system that is off and looks on. | `RenderScreens` `terrainNoticeChecks`: one tap does nothing, two inhibit, the chip is shown and ends it. `GuidanceChecks`: inhibited, **PULL UP** from the sink rate still comes. |
| Test the alert rules at every power-on against known answers, and the phrases against a checksum; a failed test is **TERRAIN FAIL**, on the ground too. | A terrain system that is silent because it is broken looks like one that is silent because the ground is far. Before the flight is when to hear of it. | `GuidanceChecks`: `terrainRulesCheck` passes, and a failed test is the notice's Failed state. `RenderScreens`: failed phrases give **TERRAIN FAIL** on the ground, with its line and chip. |
| The pilot's test is not run in the air. | "Terrain system test OK" in flight is one more voice, and for its length the speaker is not free for an alert. | `RenderScreens`: the key does nothing airborne. |
| Seal the store: a CRC-32 on every table, index and chunk of heights, checked at every read, and a list of its files with a checksum of its own; what fails twice fails the store, and so does a listed file that is gone. | A wrong height that reads without error moves the ground the look-ahead judges, and nothing else can notice. One re-read, because a transfer can go wrong on a sound card. Failing the whole store, not the chunk, because a card that damaged one chunk is not to be trusted with the next. A missing row file is how the sea is stored, so only a list can tell a row that was lost from one that was never land. | `TerrainStoreChecks`: a changed height, index, header, checksum table and runway table, a listed file taken away, and a changed and a missing list are each found and named, and `terrain.py verify` refuses the store. |
| Say the TSO's words: "Caution, terrain", "Terrain, terrain. Pull up, pull up.", "Too low. Too low.", and no other set to choose. The banners stay one or two words: **TERRAIN**, **PULL UP**, **TOO LOW**. | Appendix 3's Table 4-1 gives Class C its phrases, and a pilot trained on any TAWS knows them. Its least warning is "Terrain; terrain"; Class B's longer one is kept because it also says what to do. | `InstrumentChecks`: each phrase's clip exists, runs under 3 s and has these words; `GuidanceChecks`: `spoken()` gives each cause its phrase. |
| Widen the corridor faster in a turn, by up to 10 % of the distance at 3° a second. | §3.1.3 asks that the search be widened for a turn. The turn's radius is the present bank's, and a degree or two of bank moves the far end of the path by more than the straight corridor is wide. | `TerrainScenes`: a mast 175 m outside a standard-rate turn's path 20 s on is cautioned, where the straight corridor reaches 147 m; 235 m outside, nothing. |
| Look along a base leg's turn onto final: coming down at 300 fpm or more within 4 NM of a runway's threshold, a track crossing its extended centreline within 2 NM ahead and up to 4 NM out is flown down the final from there. Level, it is not a base. | The left base for Billy Bishop's 26 points at downtown Toronto 1 NM on. Straight on, the 1,000 ft towers past the centreline raised **OBSTACLE** on every circuit, with the turn to final seconds away, and the pilot who climbed for it never landed. Level at 1,000 ft north toward the CN Tower, across the same final, a path turned down the final hid the tower for 20 s, so a descent is asked for. Once a final is joined, any descent keeps it: the vertical speed is a baro's, and on the base at 400 to 800 fpm down it read 265 fpm for 0.7 s in the roll onto final, the path went straight into the towers for those frames, and **OBSTACLE**, **PULL UP** and a go-around followed. | `TerrainScenes`: the left base for 26 at 700 ft and 550 fpm down raises nothing, nor half a second on at 260 fpm; level there, or at 260 fpm from the first look, the towers are met. Flights: `cytz-circuit` lands twice with only the 500 calls. |
| Caution 60 s out when the climb-out of imminent impact would no longer clear the ground, 20 s before it is **PULL UP**. | Level at 1,000 ft toward the CN Tower, 2,055 ft at its top, the caution's path, the warning's and the climb-out met it in the same second, so **PULL UP** came with nothing before it, too close to turn and too low to climb over. The minute's look gives the caution first, with room for the escape turn. | `TerrainScenes`: level toward the CN Tower from 0.8, 0.5 and 0.3 NM. Flights: `cytz-tower`, one **OBSTACLE** 1.5 NM out, the director's escape turn, no **PULL UP**. |
| Keep **OBSTACLE** or **TERRAIN** as first raised while the caution is held after its cause. | Read afresh each frame, the banner turned from **OBSTACLE** to **TERRAIN** as the escape turn took the tower out of the path and the caution held its second: two calls for one tower. | Flights: `cytz-tower` tells the tower once. |
| Fly the take-off roll in the take-off phase, latch a go-around into a full take-off, and keep the landing phase within 1 NM of the threshold. | Flown end to end in `Flights`, the roll at Boeing Field read as a landing and then cruise, the clearance of the climb after a go-around ended with the climb and gave **TERRAIN** and **PULL UP** over flat ground before **DON'T SINK**, and a climb past a second strip near Aspen flipped cruise back to take-off. The roll is the take-off's in the TSO's sense, and a go-around is one from the moment it is flown, not only while it climbs. The go-around needs the landing's descent before it and 3 s of climb, so a simulator's jump or a bump on final is not one. | `Flights` (`dep-bfi`, `dep-kase`, `dep-goaround`): only the take-off phase on the roll and to 800 ft over the ground, and **DON'T SINK** with no **TERRAIN** after a go-around at 50 ft. `RenderScreens` jumps into the air near a field and gets no take-off. |
| Never feed laser AGL to sink-rate or height callouts, and to terrain alerts only when the look-ahead is blind. | A downward beam sees only the ground beneath, not rising terrain ahead, and loses the return over water. But jammed in a valley, the aircraft flew into the mountain 30 s after **TERRAIN N/A** with nothing more said; the ground closing under the belly is late, and better than nothing. | The heights `PanelAlerts::update` receives come from GPS altitude with a 3D fix (`stepPanel` in PanelActions.h). `Flights` `abn-jam-valley`: **TERRAIN** then **PULL UP** from the laser, and the pilot climbs clear. |
| Take the phase from the nearest threshold ahead: one behind counts 5 NM farther. Within a mile of it, under 1,000 ft, keep the landing phase. | The standard asks for the nearest runway, which over a strip under a final is behind the aircraft, so the phase left the landing 4 NM from Hailey and the clearance asked rose in the middle of the final. Over the threshold the same flip turned the landing phase to cruise at the moment of landing. 5 NM is the landing phase's own reach. | `GuidanceChecks` holds the landing phase over the runway. `Flights` (`ksun-visual`: one phase from 5 NM to the landing). |
| Mode 1 compares the barometric descent rate with GPS height over the store, against Garmin's TSO-C151d envelope read off a graph. | Class B allows the database's ground under GNSS altitude for the height (TSO-C151c §3.4a). The figure in the public TSO-C151c is blank, so Garmin's graph is the best public source; its points are good to about 50 ft and are provisional. The rate is the one on the tape: smooth, and blind to the terrain, so ground rising under level flight raises nothing here and is left to FLTA. | `GuidanceChecks` steps through every corner of both lines, 20 fpm either side, below 50 ft and above the tops; `RenderScreens` dives the simulator at the ground and gets **SINK RATE** or **PULL UP** first. |
| The height call is measured from the approach's runway within 5 NM, else the nearest runway end within 5 NM, else the store's ground; armed again only 200 ft above its height, and not said in a climb of more than 200 fpm. Its height is the pilot's: 500, 400 or 300 ft, or Off, kept across a power-off. | TSO-C151c §3.4c asks for the call over the threshold of the runway of intended landing and over the terrain when not landing, and Appendix 3 that the pilot choose its height and whether it is made. Away from a field the ground is what can be hit. GPS height wanders by tens of feet, so a re-arm 200 ft up keeps it to one call. Rising ground under a climb-out is not a descent, and the call is never made at ascent (§3.3c, for Class A). Three heights and Off, because a height typed in needs a keypad and those three are the ones a circuit and a non-precision approach use. | `GuidanceChecks` flies a final, a go-around, a low pass with GPS height wandering 40 ft, and a climb-out over rising ground: one call each where due, none in the climb; and the call at 400 and 300 ft, and none with it Off. `RenderScreens` steps the setting and gets one call descending in the simulator. |
| The height call stays an advisory under every caution, where TSO-C151c Table 4-3 puts "500" above sink rate and don't sink. | The table is an example scheme (§4.10b), and Appendix 3 calls the call an advisory (Table 4-1, Note 1). The panel shows one alert at a time, and a caution already up tells the pilot more than a height. The call is not held back to be said late. | `GuidanceChecks` shows **500 FT** at advisory level only when nothing else is up. |
| Mode 3 measures from the altimeter's reading where the aircraft last stood, and disarms 110° off the take-off track. | Barometric altitude is good for a loss over seconds and needs neither store, so a field missing from the runway store, or a high one, works as any. Garmin's TAWS-B disarms its negative climb rate alert past 110° of heading change; without it a circuit flown below 700 ft would say **DON'T SINK** on every descent to land. | `GuidanceChecks` takes off from a 5,000 ft field, climbs to 400 ft and sinks 40 ft (one **DON'T SINK**), levels at 400 ft (none), and checks the 700 ft, 5 NM, 110° and landing disarms, a touch and go, and a climb not from the ground. |
| Draw the outside view and judge terrain from the Copernicus DEM on the SD card, with GPS altitude. | A beam straight down cannot see ground ahead. Barometric altitude moves with the altimeter setting. At 90 m the North America store is 16.9 GB. GLO-30, at about 140 GB, would fit the panel's 512 GB card, but drawn side by side it changed little ([A finer model, tried and set aside](#a-finer-model-tried-and-set-aside)). | `TerrainScenes` renders the scenes from the store and must say **PULL UP** beside Golden Ears and nothing 5,300 ft above it. On the panel, `PANEL TERRAIN card=ok` reports the store at start-up. |
| Keep the nearest aerodromes out of the terrain look-ahead and check nothing near one below 400 ft. | A landing meets the ground on purpose. Without keep-outs every final would say **TERRAIN**, and alerts that cry wolf get ignored. | `TerrainScenes` flies a low final into Pitt Meadows with and without its keep-out, a take-off roll and a lift-off from Billy Bishop. |
| Say **TERRAIN N/A** in the air once the look-ahead has had no answer for 5 s, keep it owed until it has been on screen for 8 s, and keep an amber chip while it lasts. Silent on the ground; under the flying speed and near an aerodrome is not a loss. **TERRAIN FAIL** for a store that fails its checks. | A look-ahead that cannot answer looked the same as clear ground, and the TSO asks for the loss to be shown (§5.6). The 5 s keep a late chunk or a fix that flickers from chattering. Losing the fix raises **GPS LOST** at the same moment, which would hide a phrase of 8 s or less, so the phrase waits rather than lapses. Not looking below the flying speed or at a field is by design: calling it a loss would say so on every landing. | `GuidanceChecks` holds each cause short of 5 s, flies a fix lost under **GPS LOST** and gets **TERRAIN N/A** on screen for 8 s right after it, then **TERRAIN AVAILABLE**, and nothing on the ground or slow. `RenderScreens` jams GPS in the simulator: "GPS lost", "GPS interference", then "Terrain not available" once, the chip kept; cleared, "Terrain available" once; parked, slow into wind: nothing; a failed store: **TERRAIN FAIL**. |
| Check GPS altitude against the altimeter, and blame the setting for a difference that holds still: **CHECK ALTIMETER**, an advisory, from 50 ft (or twice the receiver's accuracy) plus 15 % of the height, held 30 s, with the setting GPS suggests, and the terrain alerts working on. Doubt GPS, with **TERRAIN N/A**, only for a difference no setting from 28.00 to 31.00 inHg explains, or one that grows or has jumped. Provisional. Since 13 December 2026 the setting is judged by the error budget of [The altimeter setting check](sensors.md#the-altimeter-setting-check), corrected for the temperature, and a setting is offered only when it is good to 0.10 inHg; the doubt keeps the limit here. | An altimeter setting is wrong far more often than GPS altitude, and shutting off terrain alerting for it took away the alerts for a fault that does not touch them, while saying nothing of the fault that does matter, to the altimeter the pilot flies. A setting is fixed between two settings, so its error holds still; GPS faults move. 50 ft is the smallest a receiver's altitude and a setting's hundredths can tell apart near the ground, where a setting matters most. A fixed limit would trip on a cold day at altitude, where the altimeter is out by about 4 % of the height per 10 °C; 15 % covers 37 °C. An advisory is said once and cleared by looking at the setting, so it informs and does not nag; the suggested setting saves turning a knob through the numbers, and is never applied without a tap. | `GuidanceChecks`: 20 °C below standard at 10,000 ft over fields at sea level and 5,000 ft, 40 °C below at 3,000 ft and 30 °C above at 12,000 ft: no advisory; 0.06 inHg high on the ramp: the advisory at 30 s with 29.92 suggested, said once, cleared by the altimeter card and raised again when the difference moves; 45 ft: none; 900 ft off: told, with no setting offered; 28.92 for 29.92 on the ramp: 29.92 suggested; 2,500 ft off: doubted; a drift of 400 ft a minute and a 900 ft step: doubted, never an advisory, across a new setting too. `RenderScreens` sets the simulator 0.40 inHg off: "Check altimeter setting" once, terrain still available, no setting offered aloft, the setting made by hand and the advisory gone; GPS 900 ft high: **TERRAIN N/A**. |
| Warn of imminent impact as the TSO's recovery: a quarter-g pull after the pilot's delay to a 6° climb at the groundspeed, which must clear the ground ahead by the warning's margin within 40 s, besides the level path's 49 ft. | Table G asks that the recovery clear a cell up to 1,000 ft above level flight. Waiting until the level path itself came within 49 ft of it, 20 s out, cleared only 8 of its 16 rows. The climb-out test gives the warning where the recovery still works, and only where the ground is higher than such a climb can manage, so cruising level past hills a climb would clear raises nothing new. | `GuidanceChecks` flies Table G's 16 rows on the look-ahead's sums: each clears from **PULL UP**, and from **TERRAIN** with 200 ft of altitude error; and checks `climbOutGain` against its closed form. |
| Arm Mode 3 after a missed approach begun within 700 ft of the runway, and after a go-around from under 200 ft above a runway with no approach flown. | TSO-C151c §3.4b asks for altitude loss after a missed approach as after a take-off. A go-around flown visually is the same climb near the ground, and the panel sees it as a descent to near a runway followed by a climb. | `GuidanceChecks` goes around from an approach at 300 ft above the runway and sinks 40 ft: one **DON'T SINK**; climbing past 700 ft ends it; a missed approach begun above 700 ft arms nothing; a go-around from 80 ft with no approach arms it; a landing does not. |
| Read terrain heights for signs, runways and the look-ahead only from the windows already in memory. | Reading chunks for them evicted the chunks being drawn and doubled the time spent preparing the view. | The `PANEL TERRAIN` line's `reads` stays near zero in level cruise. |
| Give the look-ahead TSO-C151c's Class C clearance for the phase of flight (Appendix 3: alternate Table 3.1.1, phases from §1.1). Follow a descent as levelling off at 0.25 g after a 6 s lead for the caution, and after the pilot's delay plus 1 s for the warning, which must keep the descending figure. Level or climbing, the warning is the path itself coming within 15 m of the ground. | Class C is the class for an aeroplane no rule asks a TAWS of, flown by sight: Class B's 700 ft en route cautions through much of such a flight, and an alert that is always on is not heard. One clearance in every phase, as before either, failed the level-flight tests of both. A path that never levels off cautions at a height that grows with the descent rate, 40 s of it: Tables A and E count most of those as nuisances. The levelled path places both alerts where the tables do. The warning is the TSO's own recovery, not "the path meets the ground", and a quarter g where Class C allows 1 g, because a warning sized for a 1 g pull leaves nothing for a pilot who pulls less. Level flight has no recovery to test: Table B asks only for an alert there, and a warning at the descending figure would tell a pilot cruising at 240 ft over flat ground to pull up. | `TerrainScenes` flies Table B level and Tables A and E descending over Lake Ontario and the Grand Canyon's rim, with a level-off led by 10 % and a take-off from Billy Bishop. `GuidanceChecks` checks the phase edges and every row's heights in `TerrainClearance.h` without a store. |
| While an approach is flown, not its missed approach, the phase does not need the range to the threshold to be closing. | A circuit's downwind opens the range by design. Judged as cruise there, a 1,000 ft circuit was asked more clearance than the port's cranes beside Boeing Field leave, and **TERRAIN** took the director into its escape and threw away the visual approach being flown. The standard asks for closing; flying a procedure to the runway is taken as the same intent. | `GuidanceChecks`: on an approach, a downwind 3 NM out at 800 ft is the landing phase, and the premature descent is armed 10 NM out. Flights: `bfi-vis-14r` joins from the downwind and lands with only the height call. |
| A climb above the flight manual's at that altitude is followed as a zoom: its excess fades as the spare speed is spent. The climb-out of imminent impact keeps a climb steeper than 6° only as far as the manual's allows. | Followed for the minute, a 2,500 fpm pull at the CN Tower cleared the caution in 3 s with the tower still 1,000 ft over the path. During pass-4500's escape a +961 fpm climb at cruise speed cleared **TERRAIN**, which came back at +594 fpm 4 s later: two calls for one ridge. | Flights: `pass-4500` has three cautions, none a return; `cytz-tower-zoom` keeps **PULL UP** through 20 s of a 15° zoom from 1.2 NM. |
| Hold a raised terrain caution or warning by distance, at the groundspeed it was raised at, and each 5 s further out than it is raised at, imminent impact's warning too (40 s, held to 45). While one is up, look 80 s, and look for masts straight along the track as well as along the turn. | The hold was in seconds at the present speed: a zoom from 100 to 70 kt took the CN Tower from 40 s to 44 s away, out of **PULL UP**'s window, and it went for 1.6 s and came back. A heading correction of 0.3° a second bent the 40 s path 150 m off the tower, past the 166 m within which a mast counts, and did the same. Imminent impact's warning was held only to its 40 s: an escape turn off the CN Tower took it to 41 s and back within half a second, and **PULL UP** went and came back. Raising is unchanged, as the TSO has it. | Flights: `cytz-tower-zoom`, `cytz-tower-chevrons`. Every flight fails if a ground alert clears and is raised again within 15 s while the aircraft climbs throughout (`climbs::toggles`, Climbs.h). |
| With a glide declared, **PULL UP** from terrain is **TERRAIN**, and on the glide's last 2 NM to its field (under 1,000 ft over it), or under 1,000 ft once no field is in reach, the terrain alerts stand down. | Pulled up without power, the aircraft stalls: the commonest way a forced landing is lost, and what the harness pilot did when told **PULL UP**. The ground ahead is still told and the director still turns away from it. On the last of the glide the ground is where the aircraft is meant to be. | `Flights` `abn-engine-mtn`, `abn-engine-flat`: no **PULL UP**, no crash. |
| On a final, lined up within 20° and 0.3 NM of a runway's centreline, look straight down it, without the turn rate. | A pilot's corrections on a gusty final are turns of a degree or two a second; carried on for 45 s, the one at 1.4 NM on Billy Bishop's 26 final in a northerly and moderate turbulence curved the path into the towers north of the runway: **OBSTACLE** on 8 of 12 such days in the fuzz, and on none in still air. | `terrainAhead` in Terrain.h; `ENV=2 Flights only=cytz-visual-26`; the fuzz's `cytz-` rows. |
| Begin the landing phase under 900 ft above the threshold and keep it up to 1,000 ft. | Appendix 3 puts the landing phase "below 1,000 feet", and 1,000 ft is the height circuits are flown at: GPS height a few feet either side of it turned the phase from landing to cruise and back along the downwind of the circuit flown end to end, each a change of 100 ft in the clearance asked. | `GuidanceChecks` and `TerrainScenes`: cruise at 950 ft from above, landing at 850 ft, kept at 980 ft, cruise at 1,050 ft. `Flights` `pattern-kawo`: a circuit with no more than nine phases in all. |
| Arm the premature descent from Class B's terminal area, 15 NM out under a line from 3,500 ft, though the clearances have no such phase. | Appendix 3 takes the premature descent "as written", and what is written has Table H's descents begin up to 15 NM out. Armed only in Class C's landing phase, the alert would begin 5 NM out and under 1,000 ft: too late for a descent begun early, which is what it is for. | `GuidanceChecks`: `arriving` at 10 and 15 NM and at the line; Table H's rows. `Flights` `std-too-low`. |
| Fly the standard's accident cases as positions given to the look-ahead once a second, and work the recovery at a quarter g. | The NTSB's records are positions and altitudes, a few seconds apart; the panel's sensors cannot be fed from them without inventing an attitude and an air mass. The look-ahead's rules are what the test is of. A quarter g, because that is what the panel's warning is timed for, and the 1 g Class C allows would pass cases a real pull does not. | `TerrainScenes`: each case not marked outside the function must be told at least 10 s before the impact and its recovery clear what was hit. |
| Claim conformance only to figures printed in TSO-C151c, each checked just inside and just outside (`tests/TawsConformance.cpp`), and mark the rest as ours. | DO-161A, which the TSO refers to for Mode 1 and Mode 3, is a paid document not in the repository; a figure remembered or read from a manufacturer's guide is not the standard. Rows are tagged `TSO`, `FIG` (read off Figure 1) or `OURS`. | `TawsConformance` in `tests/run.sh`: no `NONCONFORMING` line. |
| Mode 3's envelope (10 ft lost at 50 ft to about 70 ft at 700 ft) is ours until DO-161A's can be had. | The TSO gives only "Don't sink" and its place in the order. | `TawsConformance` `altitudeLoss` (`OURS` rows): a change to the envelope is seen. |

## Limits

- Not certified, and not a TAWS. The alerts are an aid to a pilot who is looking outside.
- GPS altitude errs by tens of feet and the DEM by several metres. Either error shifts the alerts and the drawn ground by as much.
- The Mode 1 envelope is checked against a figure read off a picture, to about 100 fpm and 50 ft. Mode 3's envelope is ours: DO-161A's, which TSO-C151c refers to, is not public. Changing the altimeter setting in the climb-out shifts the altitude Mode 3 watches by about 30 ft a hectopascal.
- The check of GPS altitude against the altimeter cannot know which of the two is wrong; it judges by how the difference behaves, and its limits are provisional. Weather outside 28.00 to 31.00 inHg, as in the eye of a deep hurricane, would be taken for a GPS fault and make terrain alerting not available. A GPS error that creeps in slower than 150 ft in 30 s and then holds, larger than the receiver states and with the fix's satellites and geometry good, would be told as **CHECK ALTIMETER**, and any setting offered would be wrong: the setting is for the pilot to confirm, never set without a tap ([The altimeter setting check](sensors.md#the-altimeter-setting-check)).
- The zoom's fade is a sum from the groundspeeds, not the airspeeds: in a strong wind it misjudges how long the zoom lasts by the wind's share.
- Imminent impact is judged with a 6° climb, the TSO's, at the groundspeed. An aircraft that cannot climb at 6° there, heavy, high or hot, needs more room than the warning leaves.
- A store's checksums say it is what the tool built, not that the tool built it right. A store that was never sealed is not checked at all, and a file missing from it reads as open water.
- The premature descent's floor is the panel's own, not a standard's. It knows only the runways in `runways.bin` and the aerodromes in the navigation data: on the way in to a field in neither, it measures from the nearest one it knows, and is told **TOO LOW** for it. A minimum altitude under 300 ft over the runway, held level from more than about 3.5 NM out, is under the floor and is told too.
- The self-test checks the rules, the phrases and the store. It cannot hear the speaker or see the display: the pilot's test is how those are checked. The nine phrases new on 10 December 2026 have not yet been listened to by a person.
- The inhibit is the pilot's to remember. Its chip is all that says the terrain store's alerts are off.
- The clearances are Class C's, set for small aircraft flown by sight. In cruise nothing is said until the level path comes within 250 ft of the ground, or a descent could not level off 200 ft above it: far less room than the 700 and 500 ft a Class B unit gives, and less than an instrument procedure's 1,000 ft. It is not a way of keeping an instrument flight's clearance.
- Trees, wires, and masts and towers under 200 ft are not in the stores. The surface model holds the tops of forest where its radar saw them, and a single tall stand, or the 185 ft tower of the Billings accident, it does not hold. A descent into trees a mile short of a runway is above the premature descent's line there and is not told ([Accident cases](#accident-cases)).
- The phase knows only the runways in `runways.bin` and the aerodromes in the navigation data. Near a field in neither, the phase is cruise and the field has no keep-out, so a landing there is warned about. The phase looks at the nearest threshold ahead, not the runway being flown to.
- The take-off phase from a lift-off needs the airborne state to have seen the ground first. A panel switched on in the air has it only while climbing near a runway, and a level-off below 1,000 ft there is the landing phase or cruise.
- The store covers Alaska, Canada, the United States with Hawaii, Mexico, Central America and the Caribbean. Greenland is not included.
- The obstacle file holds what the FAA publishes: the United States in full, and the obstacles it lists in Canada, Mexico and the Caribbean. It is a snapshot, and the FAA updates it daily. Rebuild and upload it from time to time.
| Follow the climb escape as far along as the path that raised the alert looked, at the climb's slower pace (60 to 120 s). | A minute at the climb speed fell short of what the alert had seen at the speed before it. Toward the CN Tower at 1,000 ft, **OBSTACLE** came 53 s out; the climb, followed 60 s at 90 kt, did not reach the tower and was chosen; 7 s later it did, the caution went, and 28 s on the same tower raised **OBSTACLE** again with a turn. One tower should be one caution and one escape. | `Flights` `cov-escape-right`: **OBSTACLE** once, the escape the right turn at once. |
| Hold the laser's **TERRAIN**, once the closure falls under its rate, until the altimeter has gained 300 ft over where the ground last closed by 500 fpm or more, or 45 s, through shots with no return. Run no look-ahead on dead reckoning. | The laser sees no further than the slope under it, and a crest is no sign of the next. Into the Cascade foothills at 3,000 ft without GPS, **TERRAIN** and **PULL UP** went as each crest passed and came back on the next slope 1 to 11 s later, the pilot levelling a few hundred feet over each. Counted from where the rate fell under 1,500 fpm, a climb at the manual's 650 fpm up foothills rising faster made its 300 ft while the ground still closed, and **TERRAIN** came back 6 s on. Forgotten on one shot with no return, it went 32 ft into the 300, the escape ended 5 s later, and the next slope raised it again 6 s on. Class A's Mode 2 holds its alert for an altitude gain of 300 ft or 45 s in the same way (Honeywell's EGPWS; the TSO's own figure not checked). A reckoned position is a mile or more off within minutes, where the ground differs by thousands of feet: a look-ahead there would alert on a guessed place or reassure on one. **TERRAIN N/A** says so instead. | `GuidanceChecks`: a slope closing at 2,400 fpm is **TERRAIN**, held over the crest until 300 ft gained, and 45 s level. `Flights` `cov-laser-foothills`: no alert back within seconds of going, never under 300 ft over the ground. |

## Attribution

Terrain: Copernicus DEM GLO-90 © DLR e.V. 2010–2014 and © Airbus Defence and Space GmbH 2014–2018, provided under COPERNICUS by the European Union and ESA. Runways: OurAirports, public domain. Obstacles: FAA Digital Obstacle File, public domain.

Every source the project uses, with its licence, is in [Data, licences and attributions](../reference/attributions.md).
