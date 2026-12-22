# Look and feel

How every screen should look and feel, on the panel and in the apps. Every design choice starts from this page. Each system's page says what is shown and when. The [flight display](../systems/flight-display.md) puts this page into rules: [one grid for every page](../systems/flight-display.md#the-same-on-every-page) and [one meaning for each colour, word and figure](../systems/flight-display.md#one-language-on-the-flight-display).

## The idea

True Horizon reimagines the electronic flight instrument system (EFIS) for the 21st century. Interfaces on the web and on phones have changed a great deal in twenty years. Glass cockpits have mostly not. This project brings what those interfaces learned to an instrument.

- **Familiar first.** A pilot who has flown any glass cockpit can read it straight away. Speed is on the left, altitude on the right, heading across the top and the horizon in the middle. The words and abbreviations are the ones pilots already use. Nothing has to be learned before it can be read.
- **Then modern and fresh.** It should be the most modern panel a pilot has seen. The feel is a subtle spaceship: dark glass, fine lines of light and a lit world behind them. "Subtle" means the feel comes from craft, not costume. There are no fake readouts, scan lines, hexagons or glow for its own sake.
- **Everything accounted for.** Every word, pixel, line and divider has a reason someone could name. Anything without one goes. Spacing, alignment and line weights are consistent from page to page.
- **Style and beauty count.** A screen that works but looks careless is not finished. Beauty is part of the work, not something added at the end.

## Beauty and honesty together

The display stays honest first. It shows what it knows, says when it does not know, and spends colour and motion only on what needs the pilot ([Contributing](../../CONTRIBUTING.md)). Beauty works within that and rarely costs anything. Care with spacing, type, line and light makes a screen clearer and better looking at once.

A colour or a movement that means something keeps its one meaning everywhere. Style never borrows one. Magenta does not decorate, a glow is never amber, and nothing moves in a way that could be read as a change in the flight.

## The panel

The panel carries the idea within its means. An ESP32-P4 draws the flight display at about 17 frames a second with terrain ([Speed and memory](performance.md)). The panel's polish is precision, not effects:

- crisp anti-aliased lines
- figures that line up
- type set with care
- dark glass over a well-drawn world.

Motion is kept to what tells the pilot something: the display building itself at start-up, a warning's flash, the ring when a target is captured.

## The apps

The Android app, and an iOS app if one is made, go further into the science-fiction side. A phone or tablet has a graphics processor and far more computing power than the panel, so the apps use it:

- richer graphics: light, the sky, depth, glass that blurs what is behind it
- smoother animation and transitions
- effects, and a touch feel with haptics, that make the instrument feel alive.

The instrument underneath stays the same. The layout, the words, the meaning of each colour, the alerts and their order all match the panel. The panel decides what is shown, and the app draws it ([How it looks, and why](../../app/android/README.md#how-it-looks-and-why)). An effect never hides, delays or competes with an alert, and never makes old data look live. A pilot who knows the panel knows the app: it is the same instrument, drawn with more.

## Judging a change

- Would a pilot who has never seen it read it straight away?
- Can every element on it be explained?
- Does it look finished: aligned, evenly spaced and like the other pages?
- Does any colour or movement suggest a meaning it does not have?
- On the panel, does it keep the frame rate?

## Where it stands

Pictures from 17 December 2026, all from the simulator. The panel's come from the desktop checks (`RenderScreens`). The app's come from its web build beside the panel in the showcase, drawn in software without a graphics processor, so the light is flatter than on a phone.

<table>
<tr>
<td width="50%" valign="top"><img src="../screens/look-and-feel/panel-wind-oat-gps.png" alt="The panel flying into a light wind" width="100%"><br><sub>Into the wind: the headwind and the crosswind under the wings, the whole wind's speed on the heading strip where it comes from, the outside air under the speed column, and the GPS chip, a satellite and the count with no colour while all is well.</sub></td>
<td width="50%" valign="top"><img src="../screens/look-and-feel/panel-dead-reckoning.png" alt="The panel on dead reckoning" width="100%"><br><sub>Three minutes after the fix went: the alert list says DR and for how long, the GPS chip how far out the position may be. Each said once.</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../screens/look-and-feel/panel-alert-log.png" alt="The panel's alert log" width="100%"><br><sub>The alert log: every alert and list entry since power-on, with when it came, when it went and for how long.</sub></td>
<td width="50%" valign="top"><img src="../screens/look-and-feel/panel-altimeter-card.png" alt="The altimeter card" width="100%"><br><sub>The altimeter card against the altitude column: the two altitudes side by side, the setting being dialled in ice, STD and GPS presets, Cancel and Set.</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../screens/look-and-feel/panel-curtain-followed.png" alt="The curtain being followed" width="100%"><br><sub>A heading flown with no altitude set: the curtain is green all along while it is followed, as the tunnel is.</sub></td>
<td width="50%" valign="top"><img src="../screens/look-and-feel/app-cruise.png" alt="The app in cruise" width="100%"><br><sub>The app, the same instrument drawn with more: the wind, the outside air, the GPS chip and the track as on the panel.</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../screens/look-and-feel/app-gps-lost.png" alt="The app as the GPS is lost" width="100%"><br><sub>The app as the GPS goes: the caution in the middle, DR in the alert list with its time, and the chip's words, all composed by the panel.</sub></td>
<td width="50%" valign="top"><img src="../screens/look-and-feel/app-alert-log.png" alt="The app's alert log" width="100%"><br><sub>The app's alert log, of what the app saw: an approach, its minimums and missed approach, and a terrain warning.</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../screens/look-and-feel/panel-clock.png" alt="The clock in the bar beside the Menu key" width="100%"><br><sub>22 December: the clock, a sheet of the bar beside MENU, out of the picture. The timer, UTC, the take-off and how long ago, and the arrival at the plan's end with the time to go; the leg's own ETA stays on the navigation panel.</sub></td>
<td width="50%" valign="top"><img src="../screens/look-and-feel/panel-sim-keys.png" alt="The simulator's keys on direct-to" width="100%"><br><sub>22 December: Near and Jump, the simulator's alone, in its ice and marked SIM beneath, as its chip is, apart from the page's own keys.</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../screens/look-and-feel/panel-plan-map.png" alt="The flight plan drawn as a map on direct-to" width="100%"><br><sub>22 December: the plan as a map, north up, beside the selected waypoint's card: grey legs with an arrowhead for the way they run and their course and length, the leg flown in magenta, the selected waypoint ringed in ice, + Fit − in the page keys' column.</sub></td>
<td width="50%" valign="top"><img src="../screens/look-and-feel/panel-nearest-map.png" alt="The nearest places of every kind as a map" width="100%"><br><sub>22 December: Nearest with All, as a map: each kind of place by the moving map's own mark, aerodromes in ink, names on plates of the map's dark and never over a mark.</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="../screens/look-and-feel/panel-search-kinds.png" alt="A search finding an airport and a VOR" width="100%"><br><sub>22 December: YYZ finds the airport and the VOR, told apart at a glance by their marks and the kind under each name with its figure.</sub></td>
<td width="50%" valign="top"><img src="../screens/look-and-feel/panel-nearest-navaids.png" alt="The nearest navaids" width="100%"><br><sub>22 December: the kinds over the list, quieter than keys, Navaids lit: each with its frequency, kHz for an NDB and MHz for the rest, over its kind.</sub></td>
</tr>
</table>
