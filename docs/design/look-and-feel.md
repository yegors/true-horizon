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
