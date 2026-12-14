# Engine-out glide

**Status: Built** · Code: [Glide.h](../../firmware/panel/Glide.h) · [GlideMap.h](../../firmware/panel/GlideMap.h) · [GlideScreen.h](../../firmware/panel/GlideScreen.h)<br>
Checks: `RenderScreens` (the Emergency page and a declared glide); `TerrainScenes` (by hand) renders the glide map over the store

The panel always knows where the aircraft could glide to, and one page steers it there. It is worked out from the figures in **Settings → Aircraft**, the wind the panel has learned and the ground on the terrain card, once a second.

**The Emergency page**, from the menu, puts everything for an engine failure on one screen, with nothing behind it. **Close** returns to the page you came from. Along the top it says what the figures took into account: the wind or **STILL AIR**, and **TERRAIN CHECKED**, or amber **TERRAIN NOT CHECKED** without the terrain card. Three parts, in the order they are flown:

- **A · Airspeed.** Best-glide speed, large, with the indicated speed under it: **on speed**, or how many knots **slow** or **fast**, in amber when slow. Then the glide ratio.
- **B · Fields.** Up to four fields the glide reaches, best first. Each has its distance and bearing, an arrow pointing to it from the present track, the turn to it (**Ahead** or **Turn 40° left**), its longest runway and surface, its tower or CTAF frequency, and the height to spare. The best is the one with height in hand, then a hard runway, then a long one: more than 1,500 ft to spare or 3,000 ft of runway counts no further, so a field with 1,600 ft to spare and a paved 5,000 ft runway is listed before a grass strip with 4,000 ft to spare. Only land aerodromes with a runway of 1,500 ft or more are offered. With no field in reach the page says so in amber and offers the one that is short by least, as somewhere to glide toward. Without a position or an altitude it says which is missing.
- **C · Call.** Squawk **7700**, guard **121.5**, and the chosen field's tower or CTAF frequency.

The list settles when the page opens and does not reshuffle under your finger.

**Tap a field** and the glide is declared, and the page returns to the one you came from:

- The panel goes direct to the field. The leg and anything the flight director was doing are remembered.
- The flight director comes on, follows the leg, and holds best-glide speed with pitch. The right-hand card reads **BEST GLIDE 88 kt** and **On speed**, **6 kt slow** or **12 kt fast**. Faster than best glide, the box first asks for the nose up and turns the extra speed into height. Without an airspeed they hold the present attitude and say **No airspeed**.
- The bar shows the one figure that matters, **1,400 FT TO SPARE** in green or **250 FT SHORT** in amber, with best-glide speed and the time to the field under it.
- A chime says it has begun. Nothing more is written: the bar already names the field and the height to spare, and a line repeating them for eight seconds was the same figure twice.
- On the map, the view turns track up around the aircraft at a range that holds the field, the map shown rather than the profile, and a chip at its foot says the field and the height to spare. Tap it, or **PROFILE**, for the glide seen from the side.

**While gliding** the panel keeps answering one question: is the field still made. The figure moves in steps of 50 or 100 ft, not every foot. It speaks only when the answer changes, once each, as a line on the display with a chime. The first two are amber:

- **Margin shrinking** when the height to spare has been falling for eight seconds at a rate that would use it up before the field. It is said again only after the margin has recovered for twenty seconds and then begun to fall again.
- **CYPK out of reach**, with **· CYNJ is in reach** when another field is, once the glide has been short for three seconds.
- **CYNJ is the better field · 900 ft to spare** when the margin is under 300 ft, or shrinking, and another field has had 500 ft more for five seconds. Each field is offered once.

- **Holding height · end the glide?** once, when for 20 s the aircraft has held its height or climbed at best-glide speed or faster, which a glide cannot do: the engine is giving power again. The glide goes on until **End glide** is tapped.

While a glide is declared, a tap on any of these lines opens **Emergency**, where another field and **End glide** are. Ending the glide takes its last line away with it.

To change field, open **Emergency** and tap another, or fly direct to anywhere: a direct-to chosen while gliding is the new field. While gliding, the page shows the field being flown to first, the time to it in the head, and up to two others. **End glide**, in the head beside **Close**, puts back the leg that was being flown. If the flight director was off before, it goes off. If it was on, it is left on the present heading and the present attitude with the altitude bug at the present altitude. It never holds an altitude by itself after a glide: the panel cannot know the engine is running again. The glide also ends by itself once the aircraft has been below 30 kt within 1.5 NM of the field for five seconds.

**On the map** a thin green line is the edge of where the glide reaches the ground with the arrival height in hand. It is shaped by the terrain and the wind: longer downwind, shorter into wind and behind the aircraft, and cut where a ridge stands in the way. It is a line, not a tint, so the ground's colours and the amber of ground near your altitude read as they always do. Aerodromes inside it are green, and the best one has a ring. While a glide is declared, the map outside the line is dimmed. The line moves gently toward each new answer and never jumps.

**In the profile**, while gliding, the magenta line is the glide path from the aircraft to the field over the ground between them. The tick over the field is the arrival height, and the gap between it and the path is the height to spare, green or amber. If ground along the way is the limit and not the arrival, a ring marks it and the words say **over the ground in 3.2 NM**.

What the model does:

- **Speed.** Best-glide indicated speed, turned into true airspeed for the altitude in the standard atmosphere.
- **Wind.** The learned wind, the same at every height. Each direction has its own groundspeed and so its own distance per foot lost. A direction the wind makes impossible reaches nowhere.
- **Turn.** A turn from the present track onto the bearing at 30° of bank costs height first: about 500 ft for a half turn at 88 kt near sea level, more higher up. Stopped or without a track, no turn is counted.
- **Speed in hand.** Slower than best glide, the height it takes to gain the speed is taken off. Faster, nothing is added.
- **Arrival.** The figure in **Settings → Aircraft**, 1,000 ft as delivered, over the field's elevation. Inside 2 NM it tapers to nothing, so a field underneath is not refused for want of a circuit.
- **Terrain.** The straight line to each field, and 96 lines round the compass for the map, are walked over the terrain card's ground at 90 m steps near the ground and coarser from high up, always taking the highest ground nearby. The glide must clear it by 300 ft, except in the last quarter mile before a field. The height to spare is the smaller of what is left over the field and what is left over the worst ground on the way.
- **Altitude.** GPS altitude, because that is what compares with the stored ground. Without one, the altimeter's.

What it does not know:

- **The propeller.** The flight manual's 9.7 is for a windmilling propeller and it calls the figure for a stopped one conservative. Without wheel fairings the manual gives 9.4. Ice, an open canopy or anything hanging in the wind is worse than either.
- **Wind aloft.** One wind, learned at the present height, used all the way down. Wind usually falls off and backs near the ground, and a headwind glide flown at best-glide speed, not faster, is what is worked out.
- **The runway's own wind**, its slope, what is on it, and whether it is open. The longest runway is the one named. Circuit direction and the way to land are yours.
- **Sink and lift.** Still air vertically. Downwind of a ridge the real glide is shorter.
- **Towers and wires.** The area and the margins are checked against terrain only. The obstacle alerts still work as they always do.
- **Anything but a straight line.** A field behind a ridge that could be flown round is shown as out of reach.
- **Water and built-up ground** inside the green line are not landing places. The line is where the height runs out, not where to land.
- **Without the terrain card** there is no area on the map and the margins are height, wind and turn only: **TERRAIN NOT CHECKED**.
- **Without a position** (no fix, or dead reckoning more than a mile uncertain) or an altitude there is no glide to offer and the Emergency page says which is missing.

## On the panel

| To | On the panel |
| --- | --- |
| Glide to a field | Open the menu and tap **Emergency**. The page lists the fields the glide reaches, best first, with the height to spare over each. Tap one: the panel goes direct to it, the box steers there and holds best-glide speed, and the bar shows the field and the height to spare, with a chime. **End glide**, on the same page, ends it. |
| Land ahead, too low to declare a glide | Tap **LANDING HERE** under the ground alert: the terrain and height alerts keep quiet for the forced landing, the speed alerts do not ([Alerting](alerting.md#on-the-panel)). |

## Gaps and ideas

### Glide coverage along a route

**Preflight experiment.** At each point along a proposed route, what altitude would keep at least one runway approach within glide reach? Work backwards from each candidate approach over terrain. Compare the last reachable option along the direct route, a higher profile and a detour. Report the longest gap and total time without a modelled option. Mark missing terrain or runway data as unknown.

Start on the desktop with a ridge, a pass and two runways facing different ways. Compare today's straight paths with paths around the ridge. Fly the proposed turns and final alignment in the simulator, accounting for height lost in turns, arrival margin, obstacles and uncertainty in [winds at different heights](traffic.md#wind-at-different-heights). Count cases where the model promises a runway the simulated aircraft cannot reach. The [minimum return altitude study](https://arxiv.org/abs/2407.18056) includes terrain and wind but neglects turns. Reaching the airport does not establish that a runway is usable.

### Other ideas

- **Off-airport fields** ranked from terrain slope and land-use data on the card. Software only.
- **A runway found by camera** on final, for a glidepath to any strip.
- **Calling for help when no one can hear:** a satellite short-message modem that sends the position and the chosen field with one tap, or an LTE modem for a breadcrumb trail at low altitude.
- **Towers and wires** are not in the glide's margins, only the terrain.

## Decisions

The choices that shape this system, why, and the check that would catch a regression. [How to add one](../design/decisions.md).

| Decision | Reason | What to check |
| --- | --- | --- |
| Ask once, **Holding height · end the glide?**, after 20 s at best glide or faster with the vertical speed over 8 s above −200 fpm; never end the glide by itself. A glide's line opens **Emergency**, and goes when the glide ends. | With the engine back and the aircraft level, the panel went on flying a glide: **BEST GLIDE**, **11 kt fast**, the nose asked up, the height to spare growing, until the pilot thought to end it. A glide cannot hold its height, so holding it is the engine; but a running engine can stop again, so the pilot decides. The vertical speed is smoothed: a hand-flown level swings ±500 fpm. **End glide** left the question on the screen. | `Flights` `sys-glide`: asked within 45 s of the engine coming back and never in the glide before it; the line opens **Emergency**; nothing of the glide left after **End glide**. `abn-engine-*`: never asked. |
| Show only the page's own controls on **Emergency**. | It never cleared its list of controls, so its rows stayed where the first frame put them, and a tap on bare card hit what the flight display had there: the map key, the director. | `Flights` `sys-glide`: taps on the page where the map key and the director are on the flight display do nothing. |
| Over the field with height to lose, start the leg again from where the aircraft is, once it is going away from the field more than 0.6 NM past it; after an escape turn, go back to the field. | The glide's leg carried the aircraft over its field and on into the mountains: from 1.7 NM out with 1,900 ft to spare it ended 3 NM beyond, out of reach. Turned back each time, it comes down in passes over the field. | `Flights` `abn-engine-mtn`: Bandera made, under 1,000 ft over it within 1.5 NM. |
| Say **TERRAIN CHECKED** along the page's top when the glide's figures took the terrain into account. | It said **OVER TERRAIN**, which reads as where the aircraft is: mid-lake off Toronto, the page said "over terrain". | Flights: `cytz-lake-engine`'s picture of the page. |
