# Targets for the next round of flights

What `tools/coverage.sh` and `tools/traceability.py` left unreached or unexplained at the end of the fourth round,
most important first. Each is a flight to write, a check to add, or a behaviour to decide. How the two tools work:
[Coverage and traceability](../docs/systems/simulator.md#coverage-and-traceability). Strike an item through, or
remove it, when a flight or a check covers it.

## Behaviour found, fixed in the fourth round

1. ~~**OBSTACLE told twice on one tower.**~~ The climb escape is followed as far as the alert's path looked
   (`cov-escape-right`: one caution, the turn at once).
2. ~~**The laser alone over rising ground.**~~ TERRAIN held until 300 ft gained or 45 s; no look-ahead on dead
   reckoning (`cov-laser-foothills`).
3. ~~**Warnings changed faster than they are read in compound upsets.**~~ Kept a second against one that asks the
   same of the hands; UNUSUAL ATTITUDE within 10 degrees of vertical. Open: how the simulated pilot answers
   UNUSUAL ATTITUDE near vertical (it unloads and rolls; `cov-vertical` bottoms 1,500 ft lower than when the
   flicker left it flying nothing).
4. ~~**Height calls under 500 ft are fed by nothing.**~~ Decided: fed nothing until the laser is measured over
   water and short finals ([Alerting](../docs/systems/alerting.md#decisions)).

## Never flown

5. **Approach legs**: course only (vectors, "fly heading"), and the ARINC legs FA, FC, FD, FM, CD, CI, CR, VA, VD, VM,
   VR, HA. Approach types LOC BC, NDB, LDA/SDF; LNAV/VNAV minimums. The closed loop of `ApproachChecks` flies them with a
   full pack (`PACK=... tools/coverage.sh`), the panel never has. Find each in the pack and fly one (`coverage::flyLegs`).
6. **The director by touch**: `DirectorSheet`, `DirectorStep`, `DirectorPick`, `DirectorClear`, `DirectorRateSet`,
   `DirectorRibbon`, `StripTouch`, `TapeTouch`, `SpeedTouch`. Flights set the director's targets in code; fly them with `press()` as
   a finger does, through `act()`.
7. **The altimeter by touch**: `BaroStep`, `BaroNudge`, `BaroStandard`, `BaroQuickStandard`, `BaroCancel`; a flight
   that sets QNH by the page and climbs through the transition altitude to standard.
8. **The approach page**: `ApproachAirport`, `ApproachRow`, `ApproachJoin`, `ApproachFly`, `ApproachFlyBest`,
   `ApproachStop`, `ApproachBriefBest`, the detail tabs and the search keys; pages *approaches airport*, *detail*,
   *search*. Flights start approaches with `flyApproach()`; choose them as a pilot does.
9. **Leaving the emergency and ground alerts**: `CloseEmergency`, `GlideEnd` after a restart, `NotLandingHere`,
   `ShowFlight` (a page's alert strip).
10. **Night**: `followAmbientLight` (`PanelActions.h:94`, auto-brightness), `Dimmer`, `Brighter`,
    `ToggleAutoBrightness`. A dusk departure with the light falling.
11. **Settings in flight**: tabs *aircraft*, *systems*, *calibrate*, *pod*, *blackbox*, *simulator*, *phone*; `LevelMount`,
    `ZeroPitot`, `SetSound` (each level heard as it is chosen: the **AUDIO CHECK** phrase). What each does while airborne, and that none hides an alert.
12. **OBSTACLE in CI.** The Seattle region holds no masts (`cedar-hill` fails over it): no CI flight raises **OBSTACLE**.
    Add the masts to the region, or a CI flight near one.

## Code no test runs (safety files)

13. `Terrain.h` `allocate`, `allocateMap`: the out-of-memory paths. A host hook to fail PSRAM allocation once.
14. `FlightDirector.h:412` `update`: a vertical revert with the vertical speed but no altitude.
15. `Approach.h` `place` (an approximate fix), `finish`, `buildCoded`'s missed point; `ApproachScreen.h`
    `noApproachData`, `onlyHelicopters`, `approachName` by runway.
16. `VisualApproach.h:130` `addVisuals`: a visual whose obstacles step the path up more than once.

## To read, not yet a target

`tools/traceability.py --full` lists the cautions and warnings raised in a flight whose source never names them. At the
end of this round: **IAS DISAGREE** in `wind-shear` (meant: the shear is doubted), **TERRAIN N/A** in
`std-gps-cruise`, **SINK RATE** in `dep-engine` and `abn-nose-high`, **PITCH LOW** in `pae-sink-rate`, **BANK ANGLE**
in `sys-mute` and `abn-spiral`, **DON'T SINK** in `abn-stall-turn`. Each is either expected (then name it in the
flight) or a nuisance (then a target).

Nine flights need the full approach pack or the full terrain store and print `skipped` over the CI data, passing.
`tools/flights.sh` flies them; a run's summary does not count them yet.
