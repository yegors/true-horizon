# True Horizon for Android

The panel's flight display on a phone or tablet: larger, sharper, and with the outside view drawn in three dimensions. The panel stays the instrument. The app draws what the panel sends over its own Wi-Fi network and sends the pilot's taps back ([the phone link](../../docs/systems/phone-link.md)).

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

<table>
<tr>
<td width="50%" valign="top"><img src="../../docs/screens/app-flight-director.png" alt="The flight director over Puget Sound at dusk" width="100%"><br><sub>Joining the RNAV approach to Boeing Field at dusk: the flight director's path as gates</sub></td>
<td width="50%" valign="top"><img src="../../docs/screens/app-final.png" alt="Short final at Boeing Field" width="100%"><br><sub>Short final, runway 14R at Boeing Field: the laser's height above the ground beside the tape</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../../docs/screens/app-terrain.png" alt="A terrain caution near Aspen" width="100%"><br><sub>Toward the Maroon Bells: the ground the panel calls a caution is amber</sub></td>
<td width="50%" valign="top"><img src="../../docs/screens/app-escape.png" alt="The flight director's terrain escape" width="100%"><br><sub>The terrain escape, always armed: the box leads a turn away from the ground at 30° bank and full power</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../../docs/screens/app-unusual.png" alt="A bank past the limit" width="100%"><br><sub>Past the bank limit, 66° and 2.3 G: ROLL LEFT and the chevrons that point the way back</sub></td>
<td width="50%" valign="top"><img src="../../docs/screens/app-gps-jamming.png" alt="GPS jamming" width="100%"><br><sub>GPS jammed: dead reckoning with its uncertainty, TERRAIN N/A, and a plain horizon in place of ground the app cannot place</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../../docs/screens/app-no-attitude.png" alt="No attitude" width="100%"><br><sub>The attitude sensor silent: the panel has no attitude, and the app shows none</sub></td>
<td width="50%" valign="top"><img src="../../docs/screens/app-glide.png" alt="An engine-out glide" width="100%"><br><sub>Engine out: the glide to the field in reach, at the best glide speed</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../../docs/screens/app-night.png" alt="Night" width="100%"><br><sub>At night</sub></td>
<td width="50%" valign="top"><img src="../../docs/screens/app-menu.png" alt="The menu" width="100%"><br><sub>The menu: the small flight display every page carries, the approach being flown, and a tile for each page saying what it holds or is doing</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../../docs/screens/app-map.png" alt="The map page" width="100%"><br><sub>The map, pinched and dragged with the fingers: airspace with its ceiling over its floor in hundreds of feet, the 10 NM ring, the wind</sub></td>
<td width="50%" valign="top"><img src="../../docs/screens/app-map-card.png" alt="An airport's card on the map" width="100%"><br><sub>Touch an airport: its card, with Direct-to and its approaches one tap away</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../../docs/screens/app-map-profile.png" alt="The map with the ground profile" width="100%"><br><sub>Profile: the ground under the leg, against the height flown</sub></td>
<td width="50%" valign="top"><img src="../../docs/screens/app-direct.png" alt="Direct-to" width="100%"><br><sub>Direct-to: typed into a search field, with results that scroll and filter by kind</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../../docs/screens/app-approaches.png" alt="The approaches page" width="100%"><br><sub>Approaches: the list beside the brief: minimums, the final fix, the runway, and how to join</sub></td>
<td width="50%" valign="top"><img src="../../docs/screens/app-emergency.png" alt="The emergency page" width="100%"><br><sub>Emergency: best glide large, and the fields in reach with the height to spare</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../../docs/screens/app-settings.png" alt="Settings" width="100%"><br><sub>Settings, with the sections down the side</sub></td>
<td width="50%" valign="top"><img src="../../docs/screens/app-tablet.png" alt="A tablet" width="100%"><br><sub>A tablet: the flight display beside the map</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../../docs/screens/app-tablet-terrain.png" alt="A tablet with a terrain warning" width="100%"><br><sub>A tablet near Aspen, the moment the panel says PULL UP</sub></td>
</tr>
</table>

Every picture here is from an Android emulator linked to the panel's own code flying its simulator, the phone pictures at a Galaxy S25's size.

## Build

You need:

- JDK 21.
- The Android SDK with platform 37.2, NDK 29.0.14206865 and CMake 3.31.6. Say where it is in `local.properties` beside this file, as `sdk.dir=<path>`, or in `ANDROID_HOME`.

~~~text
cd app/android
./gradlew :app:assembleDebug      # app/build/outputs/apk/debug/app-debug.apk
./gradlew :app:installDebug       # onto a connected phone or a running emulator
~~~

The app runs on Android 13 and later, on arm64 phones and x86-64 emulators.

One part of the build comes from outside this folder:

- **The native library.** CMake builds `libth.so` from `app/src/main/cpp/th_jni.cpp`, which is the panel's own firmware code from `firmware/panel`, compiled as it is for the desktop checks. The app uses only its readers: terrain regions, the navigation database and the approach pack. Nothing of the panel's is copied into the app.

**Materials.** The shaders are the `.mat` files in `materials/`. Filament's material compiler, `matc`, of the same version as the Filament the app links (1.81.1), compiles them into `app/src/main/assets/materials/*.filamat`. The compiled files are committed, so building the app needs no `matc`. After changing a material:

~~~text
MATC=/path/to/matc materials/build.sh
~~~

## What is where

Under `app/src/main/kotlin/org/truehorizon/app`:

| Path | What it is |
| --- | --- |
| `MainActivity.kt` | The app's one screen: the flight display, and the pages over it |
| `Session.kt` | The app's shared state: the link, the newest messages, the pilot's choices, and the panel it is linked to, if any |
| `FlightDisplay.kt`, `Instruments.kt` | The flight display: the outside view, and the instruments and their controls over it |
| `link/` | The phone link's end on the phone. `Wire.kt` is the messages, written by `tools/phonelink.py`; never edit it by hand. `PanelLink.kt` is the socket: hello, pings, the newest message of each type, signed commands. `Pairing.kt` reads the panel's pairing text. |
| `gpu/` | Drawing with Filament: the drawing loop (`Stage.kt`), everything flat as one list of triangles (`Batch.kt`), and the lettering (`Glyphs.kt`) |
| `world/` | The outside view: the ground from the terrain store (`Terrain.kt`), runways, lights and obstacles (`Airfield.kt`), airspace as walls of light (`AirWalls.kt`), the sky (`Sky.kt`), and where things are on a round Earth (`Geo.kt`) |
| `ui/` | The pages over the flight display: menu, direct-to, map, approaches, emergency, settings, pairing. `Kit.kt` and `Parts.kt` are the one set of parts they are made of. |
| `net/` | `PanelWifi.kt`: joining the panel's Wi-Fi network, and joining it again when the panel comes back |
| `scan/` | Reading the pairing code from the camera's picture |
| `data/` | Bringing the owner's terrain, airspace and approach packs into the app from a file or a folder, and fetching the two small ones from the paired panel |
| `service/` | The foreground service that keeps the link up while the app is off the screen |
| `device/` | The phone's heat and battery, and screen pinning |
| `nat/` | `Native.kt`: the calls into the native library |
| `diag/` | How the app last ended when it was not asked to: Android's record of each run (a crash, a native crash with its tombstone, not responding, short of memory) and the stack of a crash in the app's own code, the last five kept on the phone. **Settings → About** shows the last one, and **Share** hands them to the phone's share sheet. Nothing is sent by itself. |

`app/src/main/cpp` is the native library, `app/src/main/assets` the fonts and the compiled materials, and `app/src/test` the unit tests.

## How it looks, and why

The app leans further into the [look and feel](../../docs/design/look-and-feel.md#the-apps) than the panel can, with richer graphics, animation and effects, over the same instrument.

The flight display is the panel's, drawn at a phone's resolution with the phone's GPU: the same instruments in the same places, so a pilot who knows one knows the other. The outside view runs from edge to edge, and the instruments lie over it on the panel's glass, which here blurs what is behind it:

- **The panel's layout.** The speed column down the left, with the selected speed in its head (**SPD**), true airspeed and groundspeed at its foot and the outside air's temperature in a cell under it (**OAT**). The altitude column down the right, the selected altitude in its head (**ALT**), the altimeter setting at its foot and the height above the ground in a cell under it. The heading strip across the top between them, with the selected heading in a head of its own at its left (**HDG**) and the track over the ground in its twin at the right (**TRK**, after a small satellite); the alert list at the top left of the view and what the whole panel is fed by at the top right (**SIM**, **SIM PAUSED**, **DRIVING**); and the shelf between the outside air and the height, over the bar at the foot, with the GPS chip at its right. The nose sits where the panel's does, about a third of the way down.
- **The three heads are the panel's words.** Each says what is set for its axis in the panel's own label and colour (**SPD 105**, **HDG 270°**, **NAV**, **ALT 4,500**), ice turning green as the target is reached, faint dashes when nothing is set. A label the panel flashes, as when the director loses a mode, flashes here.
- **The load factor is a pill beside the speed**, under the trend's, and only while it says something: from 1.30 G (gone again under 1.25) and at 0.50 G or less (gone over 0.55). The figure is amber from 80 % of the aircraft's limit load (3.0 G, −1.2 G for the DA40 NG), white on a red plate at the limit (3.8 G, −1.52 G); the panel decides which.
- **The shelf over the bar** carries, when the panel's **Telemetry** setting is on, the data line as on the panel: roll, pitch and slip. The link does not carry the panel's AHRS yaw, attitude source or frame rate, so those are left out.
- **The readings are the panel's.** Whole knots and altitude to ten feet in a sharp dark box that points at its scale, the last two figures of the altitude smaller. Nothing rolls. Vertical speed floats beside the altitude's box in a small dark pill: the rate in feet a minute, **+** up and **−** down, with an arrowhead the way it goes, none in level flight (under 50 fpm). Climbing or descending to a selected altitude, the pill opens on its outer side for the time to reach it, in ice, as on the panel. The speed's trend floats the same way beside its box, where the speed will be in six seconds, once that is 5 kt away. A bar on the tape's edge shows where the altitude will be in six seconds.
- **The wind is where the eyes are.** In flight, and not in a car, from a learned wind of 3 kt until it is under 2 kt, the headwind or the tailwind is a quiet figure in the groove under the left wing, its arrow down for a headwind and up for a tailwind, and the crosswind under the right wing, its arrow the way the air goes across: whole knots, each moved only once it is three quarters of a knot from what is written. The whole wind's speed stands on the heading strip at the bearing it comes from, in the bugs' row, sliding with the scale; from further round it is held at the scale's end with an arrow beyond it. They fade in and out, never blink, and the pitch ladder leaves out a rung the figures would cut. As on the panel; the wind has no cell of its own any more.
- **The outside air** is in the cell under the speed column, in whole degrees: dashes with no temperature measured, and amber when it is a stand-in's, which the foot of the tape names. The panel decides both.
- **The track is the GPS's.** The TRK head at the strip's right end has the track over the ground, after a small satellite, and a small twin of the flight path marker stands on the scale where the aircraft is going, so the gap between it and the pointer is the drift. Neither while the heading box is itself the GPS track.
- **The aircraft symbol has a nose.** Two wings and a dot between them: the point to put on the horizon, on a pitch line or in the director's box when there is no flight path marker (on the ground, under 20 kt, without GPS). The marker is a ring with a whisker each side and a tick on top, in a dark surround, so it still reads when it lies on the white horizon line in still air and level flight. The dot is drawn over it and fits inside its ring when the two agree. Shapes and order are the panel's.
- **A page is glass over the flight.** The outside view goes on behind it, out of focus and dimmed. Every page keeps a small flight display at its top left: speed, attitude, heading and altitude as the panel sends them, with a red cross when there is no attitude. Under the menu the horizon line and the aircraft symbol stay drawn full size.
- **Airspace is the panel's.** The map, its profile and the small map on the flight display draw the airspace store through the panel's own reader, in the panel's one colour, told apart by line (Class B heavy, C plain, D dashed, keep-out areas ticked inward). What the aircraft's altitude puts in play has a soft band inside its edge. A touch inside one, clear of any airport, opens its card: name, class, floor, ceiling, and where the aircraft is by it; several are listed lowest first. The profile shows them as slabs between floor and ceiling. With no store the map says "No airspace in the app".
- **What the panel tells of airspace is its strip.** Before the path goes into airspace that takes a clearance or is to be kept out of, and while the aircraft is in it, the flight display and the map show the panel's own strip over the bar, cell for cell as the panel sends it: what it is over its name, where and when the path goes in, its ceiling over its floor, and whom to call or when it is in use. The colour of airspace, amber for an area to keep out of, a firmer edge and a bar at its left within the minute, **DATA EXPIRED** after a store's cycle is over. A touch on the flight display's strip opens the map with that airspace's card.
- **Airspace stands in the outside view** as on the panel (`world/AirWalls.kt`, by the rules of the panel's `terrain::addAirspace`): what is told of and its sectors within 20 NM, the nearest other airspace near the aircraft's height within 10 NM at half strength, twelve at most, at the altimeter's heights. A rail along a ceiling and a floor in the air, a line on the ground, ribs about every mile, a diamond where the path goes in, and a little light shed by the rails of what is told of; nothing is filled. Each line lies on a wider, darker one, so it is read against a day sky as against a night one, and is as wide as its own distance from the eye asks; a rib is faintest at the eye's height, where it crosses the horizon. The panel's setting for its own view turns the phone's on and off. The walls are drawn with the runways' material, which draws everything a quarter nearer the eye along its line of sight, so a wall behind a ridge can show through it: the app does not cut walls at the ground's skyline as the panel does.
- **The altimeter setting is the panel's card.** A tap on the altimeter setting opens a card against the altitude column, so the nose and the left wing stay in sight: the indicated and the GPS altitudes side by side, and how far apart they read, in amber past 300 ft; the setting being dialled, large, in ice until it is set, with the indicated altitude moving as it is dialled; **−0.10**, **−0.01**, **+0.01**, **+0.10**; **STD** and **GPS**, which dial in standard pressure and the setting GPS altitude gives, with how far that may be out or why it is doubted; and **Cancel** and **Set**. Nothing is sent until **Set**, on the ground as in the air, and leaving the card drops what was not sent. In **Settings** the steps act at once on the ground; in the air they only move an amber figure, and a separate **Set** key sends it.
- **The path needs no ground on the phone.** Where the panel's place is good and the phone has no ground for it, the director's path stands over the plain horizon.
- **The escape's rings are the panel's.** A ring leaves the box as the way out appears and every 1.3 s while the marker is outside it, and a green one as a target is taken or the escape ends: at the moments the panel says, with a soft light of the app's own.
- **The flight director has no switch.** It shows whatever is set: setting a target brings the box, the marks and the path, and clearing the last one takes them away. The outside view takes no touch. A terrain escape is always armed, and while the panel flies one its box and path are drawn whatever is set.
- **The moving map slides out at the right.** A slim handle sits on the screen's right edge; tap it, or drag it left, and a square map slides out between the altitude column and the edge, from the top of the screen to the bar. The flight display narrows with it, every instrument where it was, so it stays one display; tap or drag the handle, now on the map's edge, to put it away. The map is track up with the aircraft low in the square and a ring at the range (2.5 to 40 NM, − and +). Under it the ground from the terrain store, lit from the north-west, with what is at or above the aircraft in amber (red while the panel warns) and the last 500 ft below it faintly so; over it the runways, the leg and the plan in magenta, and the nearest aerodromes the panel sends, green when a glide reaches them. A tablet keeps its own map beside the display instead. (`MapInset.kt`)
- **Targets are set as on the panel.** A tap on a head, or on its tape or strip, opens its sheet beside it: the speed's to the right of the speed column, the altitude's to the left of the altitude column, both standing as tall as the tapes with their value level with the tape's reading, and the heading's across the foot of the view. − and + step a knot, a degree or 100 ft and repeat while held; the ribbon between them is dragged to slide its scale under the value (the gold mark is where the aircraft is now); and picks each say what they do and the figure they set: **Current** and the aircraft's own speeds, fastest first (**Descent**, **Cruise climb**, **Best glide**, **Best rate**, **Approach**); **Left 90°**, **Right 90°**, **Reverse**, **Direct** to the waypoint, **Hold** the heading; **+500**, **+1,000**, **Level**, **VFR cruise**, and under **CLIMB / DESCENT** how to get there: the mode, **VS** or **FLC**, and under it the rate in FPM with − and +, or the speed FLC holds. The gold mark is on the picks that take what the aircraft is doing now. **Clear** at each sheet's foot takes that target away; with nothing set it is not a key, only **Not set**. A sheet that is not touched for five seconds closes. A drag on the heading strip or a tape puts the bug under the finger without a sheet. In a glide a tap on the altitude head opens the emergency page instead.
- **The GPS is a chip.** On the shelf against the height's cell, whatever the bar shows: a satellite and the satellites used, and **SBAS** while its corrections are applied, in ink and no colour while all is well; **2D**, **DR** with how far out the position may be, **NO POSITION**, **NO RECEIVER**, **NO DATA**, **JAMMING** or **SPOOFING** in amber when not, and **SEARCHING** dim on the ground. The panel composes the words. A tap opens **Settings → GPS**: the panel's words for the position, the fix and its satellites, where the position is from, latitude and longitude, track, groundspeed, GPS altitude, the age of the last message, the time and the variation. The bar opens Direct-to.
- **What is wrong, and for how long.** The faults and the pilot's modes are the alert list at the top left of the view, one row each with how long it has been up, timed from when the panel says it came: **ATT DISAGREE**, the heading's (**HDG DISAGREE**, **HDG GPS**, **HDG COMPASS**), the position's (**DR**, **NO POSITION**, **GPS INTERFERENCE**) and the terrain's (**TERRAIN FAIL**, **TERRAIN N/A**) in amber; **TERRAIN INHIBIT** and **LANDING HERE** in ice. A row the banner is saying waits until the banner goes, still timed from when it came. A tap on a row opens the alert log; on the panel a mode's row also ends the mode, which no command of the link does. A small clock key at the list's head opens it whatever is up, faint while nothing is. **DRIVING** at the top right is ended on the panel, as the simulator is.
- **The alert log holds what this app saw.** Each alert that was on the banner and each row of the list, newest first: **ALERT**, **ON**, **OFF** and **FOR**, on the panel's UTC clock, carried on from its last reading through a lost fix, or before the clock has read as the time after the panel started (+0:12:05). One still up reads **NOW** and its time runs; one gone is fainter. **Newer** and **Older** page through it; **Close**, or a touch off it, shuts it. It is the app's own, kept in memory: only what the app saw since it started, the last 64. What came and went while the app was closed or not connected is not in it, what was up when the link was lost is closed where it was last seen, and the panel's own log, from its power-on, is on the panel. What was up when the app connected is timed from when the panel says it came.
- **The phone's own state stays off the instruments.** A hot phone is not written over the display: the picture steps down by itself and **Settings** says so. A phone battery under 15 % is a chip at the top right, over the panel's **SIM**.
- **The bar at the foot is the panel's own**, three glass sheets floating over the view with a gutter between them: Menu at its left, Direct-to at its right (a D with an arrow through it, in magenta, and nothing else), and between them the nearest aerodrome and where the position comes from; a leg with its distance, bearing, arrival time and a line that shows how much of it is flown; in a glide, the feet to spare and the best-glide speed; on an approach, the step flown, the path and the minimums; and while the panel starts, what it is waiting for and its nine checks. The app composes none of these words: the panel sends them with their colours and the app lays them out. The panel's bar has a fourth sheet, its clock, beside Menu; the app has none yet ([Flight display](../../docs/systems/flight-display.md#gaps-and-ideas)).
- **Old is never shown as new.** With no Flight message for 1.5 s every reading goes and the display says so. The panel's radio keeps sending the attitude while its drawing loop is held up, so past a second without a new frame every reading but the attitude goes too, under "The panel has stopped updating". Each slower message has its own limit, and everything held is forgotten when the link is lost or the panel starts again. A target the panel refused is not left on a tape as if it were set. The pages follow the same limit as the flight display.
- **An alert is never hidden by a page.** A caution shows in the page's top line, in the panel's own words. A warning closes the page and puts the flight display back, each new warning again, and so does the flight director's terrain escape the moment it begins: the box that flies the way out is on the flight display only. Whatever sheet was open closes with the page, and on the flight display an alert is drawn over a sheet, never under it. A notice from the app (a command the panel refused) shows under a page's title line, clear of the keys.
- **The ground is the panel's own.** Dark earth, stone and snow from the terrain store, thin lines every 500 ft of height and every minute of arc, haze that thins with height, and water that shows the sky. Shores are drawn smooth at any distance. The ground throws its own shadows: every sample knows how high the ground stands toward the sun, so a valley goes dark when the sun drops behind its ridge. Runways carry their painted names, and the lamps across each end show green to land over and red beyond.
- **The sky is worked out, not painted.** The sun and the Moon are where the date, the time and the place put them, the Moon lit from the sun's side. The sky is one pass of sunlight through air: deep overhead, pale at the horizon, gold on the sun's side when it is low, twilight after, and the light on the ground takes the same colour. There are no clouds and no city lights, because there is no data for them.
- **Night is quiet.** The ground is dark but its shape still reads, snow is held back so it does not glare, and runway and obstacle lights glow. The panel's amber and red are laid over the ground last and at nearly full strength, so they are the same amber and red as everywhere else.
- **Colours keep one meaning each**, as on the panel: white is a reading, grey a label, ice blue what the pilot selected, magenta what is being flown, green what is reached or in reach, amber a caution, red a warning.
- **The pages are made for a phone held landscape**, about 830 by 380 dp, and grow on a tablet. Each has a title line 50 dp tall with its own keys and an X that closes it; the phone's back gesture does the same. Both go back to where the page was opened from: the menu for a page opened from the menu, the flight display for Direct-to, Emergency or the GPS opened from it. Long lists scroll with a fling, their edges fading where there is more.
- **A page is one grid.** Nothing sits in a box of its own and no corner is rounded: rows are divided by 1 dp hairlines, keys side by side share their edges, and the sections of Settings are a rail of rows down the left. What the pilot chose is ice blue, with a line along its foot and a soft glow above it; what is flown is magenta in the same way; the one key that starts flying something is solid magenta, and one that asks to be confirmed solid amber. The panel's pages are laid out the same way.
- **A key shows the finger at once and acts when it lifts.** It lights and buzzes as the finger lands, so it is felt; a finger that moves is a scroll, not a touch. Delete and the altimeter setting's steps repeat while held. A page takes no touch in its first quarter second, so the second tap of a double tap that opened it does nothing.
- **Direct-to has its own keyboard**, not the phone's. Held landscape, a phone's keyboard covers the page with its full-screen entry (Samsung's does) or leaves a strip of list; its keys are small for a gloved finger in turbulence, and it offers corrections and lower case an identifier has no use for. The page's keys are the digits, the letters and a space, as large as the page allows, always in the same place. A key shows its letter above the finger and types when the finger lifts, even if it slid a little.

### Flying it right

The panel decides when the aircraft is on the flight director, on the selected heading or at the selected altitude, and sends that. The app only draws it, and draws it quietly:

- **The heads** are the panel's own words: what is set, and whether it is held. The bugs on the tapes and the strip turn from ice to green as their targets are reached, and so does the edge of each held target's reading box, with a soft ring of light the moment it is won (worked out here from the heads' greens, by the panel's rule). All three held, the panel says so: the three boxes and heads bloom once together, and the three labels stay green while it lasts.
- **On the director:** the box draws in around the flight path marker and a thin green ring closes round it once, then stays as a faint ring for as long as the panel says the aircraft is on it. Over the nose, as on the panel, is how long it has been held: in one place, fading out wherever the box, the marker or the horizon would touch it. The tunnel's frames are whole thin rectangles, and the tunnel is drawn under the heading strip only.
- **The director's turn:** a small magenta notch on the heading scale marks the rate of turn the director asks for. Fly the turn bar's end into it and it fills.
- **The path is a lit corridor, fixed in the sky.** The gates are the panel's own, in the same places, out to the end of the path's reach: each is a window with a faintly lit pane and bright corners, joined to the next by rails along its corners over a faint floor, and a slow light runs down them away from the aircraft. Far gates are dimmer and the farthest come in softly; each stays until it is flown through. The path is placed each frame from where the aircraft is then, the panel's position carried on between its fixes as the attitude is between messages, so it moves with the ground at the display's own rate. Close by the rails thin out, so they never draw an X across the attitude. The panel says which shape the path takes from what is set: with a heading or a leg and an altitude, the corridor; with only the way to go, a curtain, two walls of light standing on the ground either side of it (the terrain store's ground under each frame), bright at the foot and fading out well above the aircraft, with a light line up each wall at each frame; with only an altitude, a level line, the climb or descent to it thin and then a luminous line at the altitude with a tick across it at each frame. Magenta while it is not being followed; all of it green while the aircraft is inside, in every shape alike, the curtain's posts too, with no fade by distance. The level line is ice, the altitude asked for, and green all along once the aircraft is in its lane.
- **Through a gate:** as the aircraft passes each gate of the path, one soft wave of light runs down the gates ahead.
- **Reaching what was selected:** the altitude or heading reading's outline shows green for a moment and settles.
- **A standard-rate turn:** the heading scale's own line carries a bar from the nose to where it will be in six seconds, and a small gate on each side at standard rate. Hold the bar's end in the gate and the gate lights green, with the rate written on the side away from the turn. Turning toward a selected heading, the time to reach it stands beyond the rate, in ice. Both times are worked out on the phone from what the panel sends, by the panel's own rules: only while closing at a held rate, gone at the capture or the roll-out, and stepping back while anything is wrong. The bar and the rate are in ink however fast the turn: a rate of turn is not a limit, and the load factor has its own pill.

There are no sounds, points or scores, and no reward flashes. The only things that beat are the panel's own calls for attention, at the panel's own pace: a director mode that was just lost and the marks round the aircraft symbol in a warning. Nothing is shown for flying it wrong that the panel does not already say.

### The start

The first thing on the screen is the night colour the display itself uses, then the name and one line that says what is being waited for (the panel, its attitude, or the ground). The display lifts when it has an attitude to show, so the start is never a black screen, a bare frame or a red cross that goes away again. The waits are short and bounded: a panel that sends no attitude within a few seconds gets the display with its red cross, which is then the truth, and a panel with no GPS position yet is not waited for at all: its attitude is shown at once over a plain horizon.

### Leaving and coming back

Back on the flight display puts the app away without closing it, so a stray swipe from the screen's edge costs nothing: the display is there the moment the app is opened again. On a page, Back goes back a page. There is only ever one flight display, however the app is opened. When Android takes the screen away while the app runs on (the link is kept by its own service), the display is rebuilt on return, still linked to the panel.

### How it is drawn

Each frame's drawing is one list of triangles. The list is kept until the GPU has taken it, so a busy GPU can never draw one frame's shapes with another frame's clip areas. When the GPU is behind, a frame is left out whole.

The picture has three steps, chosen in Settings (Low, Balanced, Sharp). The app also takes a step down by itself in two cases, and Settings says when it has: when the phone reports it is getting hot, and when fewer pictures are drawn than the screen asks for, five seconds on end. A smooth display matters more than a sharp outside view. After a minute of keeping up it goes back up, once; if it falls behind again it stays down until the app is started again, so the picture never hunts up and down (`gpu/Pace.kt`, with its own tests). The instruments are never drawn lighter: only the outside view and the glass behind pages.

## The map

The map is moved by hand, as any map on a phone: drag it, and it slides on when flung; pinch it, and the place under the fingers stays there; double tap to come twice as close, tap with two fingers to go out, or double tap and hold, then drag down or up, to zoom with one thumb. While the map follows the aircraft a pinch grows it round the aircraft, so it keeps following. Dragged away, it stays where it was put, and **Re-centre** brings it back. The compass at the top right shows north and turns the map track up or north up. The ring round the aircraft and the scale at the foot are round figures that follow the zoom, and the lettering grows as the map comes closer; farther out only the longer runways are named.

Touch an airport, a waypoint of the plan or a fix of the approach for its card: how far and which way it is, its elevation and longest runway, and **Direct-to**, which sends the panel the same command as the Direct-to page. An airport with approaches in the app has **Approaches**, which opens them for it. While a glide is declared, an airport's card offers **Glide to** first. A long press anywhere offers **Direct to this point**: the panel takes a plain point as given. The phone's back gesture closes a card.

On the map, as the panel sends them: the plan, the leg and the approach in magenta with a soft glow, how far the glide reaches in green, the learned wind under the compass, and the next minute of the flight as a white line with ticks at 30 and 60 s, turning at the present rate as the panel's terrain look-ahead flies it. **Profile** at the top shows the ground along the track, or to the waypoint, under the map, amber where level flight would not clear it by 100 ft, as on the panel's own profile.

The terrain is painted in tiles of the region's own 256-sample chunks, each from the finest of the region's levels that holds it, and kept. A pinch stretches the tiles already painted while those of the new zoom are painted behind them, so the map never waits.

## The panel's simulator

The app has no simulator of its own and cannot fly anything: it is used linked to a panel, and shows what that panel sends. When the panel flies its own simulator, the app shows that too, marked **SIM** as the panel marks it, with the panel's own chips (**SIM PAUSED** and the rest). The simulator is started, flown and stopped on the panel; nothing in the app sends it a command.

A build made for testing (a debug build) takes a few start options, for pictures and tests. `--ei words 1` to `7` shows the bar at the foot, and the heads as they are in states the panel's simulator cannot be put in, with example sentences in place of the panel's: the panel starting, started with something to look at, the plate's words after a missed approach, at the minimums, all three targets set, a leg followed with a mode lost, and nothing set. `--ez latency true` puts the link's timing figures on the flight display, and `--ef pace 0.1` runs the display's easings at a tenth of their speed. The released app ignores these, because any other app on the phone could send them too.

To work on the app without a panel, run the panel's own code on a computer instead, for an emulator or a phone on the same network: see [tools/phone](../../tools/phone/README.md).

## Unit tests

~~~text
cd app/android
./gradlew :app:testDebugUnitTest
~~~

`WireTest` reads every example packet in `tests/data/phone`, which the panel's code wrote, with the app's generated readers, and holds each to the text beside it, byte for byte. It also checks that the app signs the example hello, command, fetch and want to the same 8 bytes the panel's code did, that the panel's signed offer of a file and its signed chunk of ground pass the app's checks and fail them with a byte changed, and that only the panel's own address is heard. `PackFetchTest` holds the phone's side of a pack fetched from the panel to its checks: a spoiled piece is not kept, a whole file that does not match the panel's hash is thrown away, a fetch broken off goes on where it stopped, nothing is written to disk on the thread the pieces arrive on, and the piece and the hash the panel's own code wrote pass the app's checks. `MapGeometryTest` holds the map's arithmetic: a place goes to the screen and back at any turn of the map, a pinch keeps the place under the fingers, and the terrain's tiles hold the view. The desktop checks hold the panel's side to the same files ([getting started](../../docs/guides/getting-started.md#run-the-desktop-checks)).

## Pairing with a panel

On the panel, **Settings → Phone** shows a QR code, and the same pairing as text: the network's name, its password and the pairing key. The app keeps the pairing between runs, talks to the panel at 192.168.5.1, UDP port 42086, on the panel's own Wi-Fi network, and signs its commands with the pairing key. **Forget phone** on the panel ends the pairing: the phone must pair again. [How pairing works](../../docs/systems/phone-link.md#pairing)

The first start opens the pairing page. The camera reads the code, or the three lines are typed by hand, and the phone asks once whether the app may join the panel's network. After that the app joins by itself at each start. [In the app](../../docs/systems/phone-link.md#in-the-app)

A real phone paired with a panel and took its stream on the bench on 2026-12-10. Nothing more is measured there: everything else here is from emulators, against the panel's own code flying its simulator: the copy that was once built into the app, and [the replay tool](../../tools/phone/README.md).

## Your own data

**Settings → Data** takes a terrain region, the airspace store, the approach pack and the terrain store's runways and obstacles from a file or a folder: a cable, a card, or anything the phone's file chooser can open. The app keeps them in its own private storage and uses them when a panel is the source. It downloads nothing from the internet, and there is no server to download from: packs built from NAV CANADA or openAIP data are for their builder's own use ([attributions](../../docs/reference/attributions.md)).

With a panel connected, the same page shows what the panel's card has, and the app fetches each pack from it over the panel's own network by itself, on the ground, when the panel's differs from the one it last fetched: the runways, the airspace store, the obstacles and the approach pack, one at a time. **Fetch** does it by hand, and the line above the rows says how far it has come and what became of it. The panel refuses while flying; a fetch the app started by itself is then tried again later, without a word. The panel signs for the file it offers, and the app fetches nothing on an offer the panel did not sign. Every piece is checked as it arrives and the whole file is checked against the signed SHA-256 before it replaces the one the app had; a fetch that is broken off keeps what came, and **Go on** fetches the rest. The packs go from the owner's panel to the owner's paired phone and nowhere else ([how](../../docs/systems/phone-link.md#packs)).

### The ground

The outside view, the moving map and the Map page draw the panel's own terrain store, which the phone keeps a copy of as it needs it ([how](../../docs/systems/phone-link.md#ground)). At each start the ground kept from before is drawn at once. With the panel connected the app asks for what it lacks, nearest first: what the outside view is waiting for, then the ground around the aircraft, coarse far and fine near, until it holds what it may keep; after that only ground nearer than what it last let go, so it never fetches what it would throw away. The panel sends each chunk packed about four times smaller and signed, and the app checks every chunk before it keeps it. Until a chunk comes, the level above stands in, and the tile is built again when it comes. In flight the panel's own ground comes first and the phone's comes slowly. **Settings → Data → Ground on this phone** says how much is here and whether more is coming; **Keep** sets how much it may keep (2 GB unless told; all of the store is about 4 GB), and **Clear** lets go of it.

The cache is [tools/phone/GroundCache.h](../../tools/phone/GroundCache.h), compiled into the app's native library; the stream that fills it is `link/GroundStream.kt`.

## Tablets

On a tablet the flight display keeps the left of the screen and the moving map the right, moved by hand as on the map page. On a phone the map is a page of the menu.

## A release build

`./gradlew :app:assembleRelease` signs the app when `keystore.properties` is beside this file (`storeFile`, `storePassword`, `keyAlias`, `keyPassword`). The file and the key are never committed.
