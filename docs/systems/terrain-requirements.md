# Terrain requirements

**Status: Partial: every requirement has its code and its check; none has been reviewed by anyone but its author, and nothing here is certified**
Checks: the check named in each row. `GuidanceChecks`, `TawsConformance`, `InstrumentChecks`, `TerrainStoreChecks` and `RenderScreens` run in `tests/run.sh`; `TerrainScenes` and the `Flights` named are run by hand over the full store

What the terrain alerting must do, one numbered requirement at a time: where each comes from, the code that does it and the check that shows it. [Terrain awareness](terrain-awareness.md) describes the system and gives the reasons; this page is the list a reviewer follows.

The standard is the FAA's TSO-C151c for a Class C TAWS: its Appendix 3, and whatever of Appendices 1 and 2 that appendix leaves as written. "§" is a paragraph of Appendix 1, "A2" of Appendix 2 and "A3" of Appendix 3. A requirement marked *own* is the panel's, beyond the standard. For software whose failure is minor, DO-178C's Level D, these are the high-level requirements and the checks are the tests from them.

## How to read a row

- **The panel shall** is the requirement. It is met only when the check named passes.
- **Code** is where the rule is. Every file is in `firmware/panel/` unless a path is given.
- **Check** names the desktop check, the scene or the flight. A flight is a name `tools/flights.sh only=<name>` flies.
- A requirement is changed here first, then in the code and the check, in one change.

## Phases and clearances

| ID | The panel shall | From | Code | Check |
| --- | --- | --- | --- | --- |
| TR-1 | Take the phase of flight as take-off, cruise or landing: landing within 5 NM of the nearest threshold ahead, closing, under 1,000 ft above it; take-off from the roll to 1,000 ft or 5 NM; cruise otherwise | A3 §1.1 | [TerrainClearance.h](../../firmware/panel/TerrainClearance.h) `phaseOf` | `TawsConformance` `phases`; `GuidanceChecks` `terrainClearanceChecks`; `TerrainScenes` `clearanceChecks`; `Flights` `dep-bfi`, `pattern-kawo` |
| TR-2 | In level flight, within 200 fpm, alert when the path ahead comes within 250 ft of the ground in cruise and 150 ft landing, and not at the altitudes Table B marks no alert | A3 Table 3.1.1, §1.3, Table B | `requiredFt`; [Terrain.h](../../firmware/panel/Terrain.h) `terrainAhead` | `TawsConformance` `requiredClearance`; `TerrainScenes` `clearanceChecks`; `Flights` `ridges` |
| TR-3 | Descending in cruise, warn no lower than Table A's column E and raise nothing above its column F | A3 §1.2, Table A | `margins`, `levelOffLoss`, `reactionS` | `TawsConformance` `descents`; `GuidanceChecks` `terrainClearanceChecks`; `TerrainScenes` `clearanceChecks` |
| TR-4 | Descending in the landing phase, warn no lower than Table E's column E and raise nothing above its column F | A3 §1.6, Table E | The same | The same |
| TR-5 | In take-off, alert when the path comes within 100 ft of the ground, and not when it stays more than 250 ft above it | A3 Table 3.1.1, Note 1 | `requiredFt` | `TerrainScenes` `clearanceChecks`; `Flights` `dep-bfi`, `dep-kase` |
| TR-6 | Raise nothing in a level-off begun 10 % of the vertical speed above the level: from 2,000 fpm to 500 ft over the ground in cruise, and from 1,000 fpm to 250 ft on a final | A3 §4.2, §4.3 | `margins` | `GuidanceChecks` `terrainClearanceChecks`; `TerrainScenes` `clearanceChecks` |
| TR-7 | Warn of ground above the flight path in time for a recovery to clear it: the pilot's delay, a pull to a 6° climb. Table G's rows, and again with the altitude 200 ft in error | §3.1.2; A2 §2.0, Table G; A3 §2.0 | `climbOutGain`; `terrainAhead` | `GuidanceChecks` `terrainClearanceChecks` (all 16 rows, with a quarter g) |
| TR-8 | Follow the present turn, and search wider in it | §3.1, §3.1.3 | `terrainAhead` | `TerrainScenes` `lookAheadChecks`: the mast only the widening finds |
| TR-9 | Alert for an obstacle in the store as for terrain, and name it **OBSTACLE** | *own* | `terrainAhead` | `TerrainScenes` `lookAheadChecks`; `Flights` `cytz-tower` |
| TR-10 | Raise no terrain alert in a normal take-off or landing at a runway the stores know | §3.1; A2 §4 | `terrainAhead`: the keep-outs | `TerrainScenes` `lookAheadChecks`; every `Flights` landing |
| TR-11 | With a glide declared, say **TERRAIN** where **PULL UP** is due, and stand the terrain alerts down on the glide's last 2 NM | *own* | [PanelAlerts.h](../../firmware/panel/PanelAlerts.h) `updateTerrain` | `Flights` `abn-engine-mtn` |

## Premature descent

| ID | The panel shall | From | Code | Check |
| --- | --- | --- | --- | --- |
| TR-12 | On the way in to a runway, say **TOO LOW** when the height is under a floor that rises with the distance to the nearest runway, in time to level off above the runway from Table H's descents | §3.2; A2 §3.0, Table H | `prematureFloorFt`, `prematureLossFt`, `arriving`; `PanelAlerts` `updatePremature` | `GuidanceChecks` `prematureChecks`; `Flights` `std-too-low` |
| TR-13 | Stay quiet in a circuit at 800 ft, at 1,000 ft from 10 to 15 NM, on a circle 300 ft clear within 2 NM, and at a minimum altitude 350 ft over the runway from 5 NM | §3.2; A2 §5.1 | The same | `TawsConformance` `airportArea`; `GuidanceChecks` `prematureChecks`; `Flights` `pae-circle`, `pae-touch-go` |

## Height alerts

| ID | The panel shall | From | Code | Check |
| --- | --- | --- | --- | --- |
| TR-14 | Say **SINK RATE**, then **PULL UP**, for a descent rate too great for the height over the ground | §3.4a | `PanelAlerts` | `TawsConformance` `excessiveDescent`; `GuidanceChecks` `alertChecks`; `RenderScreens` `heightScenes` |
| TR-15 | Say **DON'T SINK** for height lost after a take-off, a missed approach or a go-around | §3.4b | `PanelAlerts` `updateDontSink` | `TawsConformance` `altitudeLoss`; `GuidanceChecks` `alertChecks`; `Flights` `dep-goaround` |
| TR-16 | Call the height once, descending through it over the runway being landed on, else over the ground; not in a climb; again only after climbing 200 ft above it | §3.4c | `PanelAlerts` `updateCalls` | `TawsConformance` `fiveHundred`; `GuidanceChecks` `alertChecks`, `prematureChecks` |
| TR-17 | Let the pilot choose the call's height, 500, 400 or 300 ft, and switch it off, and keep the choice across a power-off | A3 §3.3c | [PanelSettings.h](../../firmware/panel/PanelSettings.h); [PanelActions.h](../../firmware/panel/PanelActions.h) | `GuidanceChecks` `prematureChecks`; `RenderScreens`: the setting stepped |

## What the pilot sees and hears

| ID | The panel shall | From | Code | Check |
| --- | --- | --- | --- | --- |
| TR-18 | Show each caution in amber and each warning in red, in words that agree with what is said | A3 Table 4-1 | `PanelAlerts`: the alert table | `InstrumentChecks`; `RenderScreens` |
| TR-19 | Say the standard's words: "Caution, terrain", "Terrain, terrain. Pull up, pull up.", "Too low. Too low.", "Sink rate", "Pull up", "Don't sink", and the height | A3 Table 4-1 | [VoiceClips.h](../../firmware/panel/VoiceClips.h); [PanelAudio.h](../../firmware/panel/PanelAudio.h) | `InstrumentChecks`; `GuidanceChecks` `prematureChecks` |
| TR-20 | Put the alerts in the standard's order, the pull-ups first, with the height call an advisory | Table 4-3; A3 Table 4-1 Note 1 | `PanelAlerts` `rankOf` | `TawsConformance` `order`; `GuidanceChecks` `alertChecks` |
| TR-21 | Say the terrain alerts with the alert volume Off | §9: only the inhibit silences them | `spokenLevel` | `GuidanceChecks` `prematureChecks` |
| TR-22 | Show the GPS altitude the alerts work from on the map and the profile, labelled GSL | A3 §1.2 | [MapScreen.h](../../firmware/panel/MapScreen.h) | `RenderScreens`: its pictures of the map and the profile, looked at; nothing asserts the label |

## When it cannot work

| ID | The panel shall | From | Code | Check |
| --- | --- | --- | --- | --- |
| TR-23 | Judge terrain by GPS altitude from a 3D fix, never by the altimeter; by the laser only while the look-ahead is blind | A3 §1.2 | `PanelActions.h` `stepPanel` | `GuidanceChecks`; `Flights` `abn-jam-valley` |
| TR-24 | Check GPS altitude against the altimeter: **CHECK ALTIMETER** when a setting explains the difference, and no terrain alerts when none does | §5.5 | `PanelAlerts` | `GuidanceChecks` `terrainNoticeChecks`; `RenderScreens` `terrainNoticeChecks` |
| TR-25 | Without a position, an altitude or the ground ahead for 5 s in flight: stop the look-ahead and the premature descent, say **TERRAIN N/A** and show it for as long as it lasts, and say when it is back | §5.6 | `PanelAlerts` | `GuidanceChecks` `terrainNoticeTiming`, `terrainNoticeChecks`; `RenderScreens` `terrainNoticeChecks` |
| TR-26 | Give an inhibit of the look-ahead and the premature descent that leaves the other alerts, takes two taps, is shown while on and is not kept across a power-off | §9.1 | `PanelAlerts`; `PanelSettings.h` | `RenderScreens` `terrainNoticeChecks`; `GuidanceChecks` `terrainClearanceChecks` |
| TR-27 | Test the alert rules against known answers and the phrases against their checksum at every power-on, and say **TERRAIN FAIL** when either fails | §7, §8 | `PanelAlerts` `terrainRulesCheck`; `PanelActions.h` | `GuidanceChecks` `prematureChecks`; `RenderScreens` `terrainNoticeChecks` |
| TR-28 | Run the same test on the pilot's key, on the ground only, and say its result | §8 | `PanelSettings.h`; `PanelActions.h` | `RenderScreens` `terrainNoticeChecks` |

## The data

| ID | The panel shall | From | Code | Check |
| --- | --- | --- | --- | --- |
| TR-29 | Read terrain at 3 arc-seconds, finer than the standard asks | §6.3 | [tools/terrain.py](../../tools/terrain.py); [TerrainPack.h](../../firmware/panel/TerrainPack.h) | The start-up report, `store=3s` ([TerrainCard.h](../../firmware/panel/TerrainCard.h)) |
| TR-30 | Check every table, index and chunk of heights of a sealed store against its checksum as it is read, read once more on a failure, and fail the store on a second: **TERRAIN FAIL**, with nothing of the bad read used | §6.2 | `TerrainPack.h` | `TerrainStoreChecks` |
| TR-31 | Fail a sealed store when a file its list names is not on the card, or the list is missing or damaged | §6.2 | `TerrainPack.h` | `TerrainStoreChecks` |
| TR-32 | Refuse a card's copy that fails any checksum, before it is flown | §6.2 | `tools/terrain.py` `verify` | `TerrainStoreChecks` |
| TR-33 | Take a new obstacle file without the store being rebuilt | §6.4 | `tools/terrain.py` `obstacles` | By hand: [Preparing the card](terrain-awareness.md#preparing-the-card) |

## The standard's own tests

| ID | The panel shall | From | Code | Check |
| --- | --- | --- | --- | --- |
| TR-34 | Raise no terrain alert on Table I's approaches 3, 6, 7 and 8, flown as charted and with 0.3 NM and 100 ft, then 50 ft, of error | A2 §5; A3 §5.1 | The whole of the above | `Flights` `tso-i3-kbdl`, `tso-i6-kege`, `tso-i7-kmry`, `tso-i8-pajn`, each with `-left` and `-right`, with the full approach pack |
| TR-35 | Warn in each accident case in time for the standard's recovery to clear the terrain | A2 §6; A3 §6.0 | The look-ahead | `TerrainScenes` `accidentCases` ([TerrainAccidents.h](../../tests/TerrainAccidents.h)) |

## Not met as written

Where the panel does something other than the standard's words, and where that is decided:

- **TR-1.** The standard's traffic area has no radius; 5 NM is the panel's. The landing phase begins at 900 ft and is kept to 1,000 ft.
- **TR-7.** The recovery is worked with a quarter g, where Class C allows 1 g.
- **TR-12.** The premature descent is armed from 15 NM, Class B's terminal area, which Class C's phases do not have.
- **TR-20.** The height call is under every caution, where Table 4-3 puts it above sink rate.
- **TR-34.** Two approaches are flown as published today, and Juneau's on a stand-in.

Each has its row in [Terrain awareness, Decisions](terrain-awareness.md#decisions).
