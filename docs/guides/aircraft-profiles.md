# Aircraft profiles

An aircraft profile is a plain text file holding one aircraft's figures from its flight manual. The panel's speed tape, alerts, flight director, glide, runway choice and approach minimums all come from the profile you fly ([Aircraft profile](../systems/aircraft-profile.md)). The firmware carries profiles for common aircraft. To fly another aircraft, write its profile and put it on the SD card. You do not need new firmware.

## Choose an aircraft

**Settings → Aircraft.** The strip across the top lists the profiles: first the firmware's, then the card's, each with its call sign. Tap one to fly it. The panel keeps the profile you chose, and a profile from the card is kept whole on the panel. It is flown from power-on even with no card in.

A card file the panel will not fly is listed in amber with the reason, for example `No vs0` or `Vfe is not over vs0 and up to vno`. The panel's log has the same line (`PANEL AIRCRAFT card <file>: <why>`).

Changes made on the panel, in **Speeds** and **Performance**, are kept per profile, along with the call sign. The file itself is never changed. **Reset figures**, tapped twice, goes back to the file's figures.

| Firmware profile | From |
| --- | --- |
| Diamond DA40 NG (the first, flown until another is chosen) | [DA40NG.txt](../../firmware/panel/aircraft/DA40NG.txt): AFM Doc. 6.01.15-E, Rev. 3 |
| Cessna 172S Skyhawk SP | [C172S.txt](../../firmware/panel/aircraft/C172S.txt): the POH as in Information Manuals 172SPHUS and 172SIMAUS |
| Piper PA-28-181 Archer III | [PA28-181.txt](../../firmware/panel/aircraft/PA28-181.txt): POH Report VB-2266 (2013); its tables read from the POH's graphs |

## Add your own

1. Copy [C172S.txt](../../firmware/panel/aircraft/C172S.txt), [PA28-181.txt](../../firmware/panel/aircraft/PA28-181.txt) or [DA40NG.txt](../../firmware/panel/aircraft/DA40NG.txt). Start from whichever is closer to your aircraft.
2. Replace every figure with the one in **your aircraft's** flight manual and supplements. Leave out any optional figure your manual does not give.
3. Name the file with up to 16 letters, digits or dashes, then `.txt`, for example `C-GABC.txt`.
4. Put it in the `aircraft/` folder at the root of the card ([The SD card](the-sd-card.md)). The panel reads the folder when the card goes in and whenever the card is read again. A file that changes is read again, and if you are flying that profile it takes effect at once.

The panel reads up to 8 files of up to 8 KB, in name order. Other files in the folder, such as notes, are ignored.

## The format

- **The first line** that is not blank or a comment is `true-horizon-aircraft 1`, the format and its version.
- **Each other line** is a name, then its value, separated by spaces. `#` starts a comment, anywhere on a line. Blank lines are ignored. Lines are at most 159 characters.
- **Numbers** are plain decimals, with no thousands separators: `2550`, not `2,550`. A negative number takes a minus sign: `-1.52`.
- **Units** are named in the key: `mass-lb` or `mass-kg`, `power-hp` or `power-kw`. Speeds are knots indicated (KIAS) unless a key says otherwise.
- **Each name once.** If a name appears twice, the later line wins, except for table rows, which add up.

A file that breaks a rule is not flown. The strip and the log say which rule.

### Text

| Name | Required | Shown | Longest |
| --- | --- | --- | --- |
| `name` | Yes | The head of Settings → Aircraft; sent to the phone | 31 characters |
| `short` | Yes | The strip's key; the phone's name if `name` is over 19 | 11 |
| `type` | | Airframe: Type designator (ICAO Doc 8643, e.g. `C172`) | 7 |
| `manual` | | Airframe: FROM | 47 |
| `engine` | | Airframe | 31 |
| `fuel` | | Airframe: the grade | 23 |
| `propeller` | | Airframe, as `Fixed pitch` or `Constant speed` | 15 |
| `takeoff-flaps` | | The take-off flap setting in the manual's words, as `T/O` or `10`: named with VFE's take-off row and under the take-off table | 11 |
| `callsign` | | The call sign until one is set on the panel | 8 |

Longer text is cut to fit.

### Speeds, KIAS

| Name | Required | What the panel does with it |
| --- | --- | --- |
| `vs0` | Yes | Stall with landing flaps: the bottom of the white arc and of the tape's red. 90 % of it is the speed above which the aircraft counts as flying |
| `vs1` | Yes | Stall, flaps up: the bottom of the green arc; the low speed alert |
| `vfe` | Yes | Flaps extended, landing flaps: the top of the white arc |
| `vfe-takeoff` | | Flaps extended with take-off flaps, where the manual gives it apart: shown only. From `vfe` to `vno` |
| `vno` | Yes | The top of the green arc; the start of the yellow |
| `vne` | Yes | Never exceed: the red line; the overspeed alert |
| `vr` | Yes | Rotation: the tape's R |
| `vx` | | Best angle of climb at sea level: shown only |
| `vx-high` | | Two numbers, an altitude in ft and VX there, for a manual that gives VX changing with altitude: shown only. Needs `vx` |
| `vy` | Yes | Best rate of climb: the tape's Y |
| `vy-high` | | An altitude in ft and VY there, as `vx-high`: shown only |
| `vref` | Yes | Approach speed, at maximum landing mass: sets the approach category, hence the minimums shown |
| `vg` | Yes | Best glide: the tape's G, and the speed of the glide range and engine-out guidance |
| `va` or `vo` | | Manoeuvring speed, or the operating manoeuvring speed for a manual that gives VO: shown only |
| `flc-climb` | Yes | The flight director's FLC climb speed |
| `flc-descent` | Yes | Its FLC descent speed |

They must be in order. `vs0` ≤ `vs1` < `vno` < `vne` ≤ 400. `vfe` is above `vs0` and at most `vno`. `vr`, `vy`, `vref` are from `vs0` to `vno`. `vg` is from `vs1` to `vno`. `vx` is from `vs0` to `vy`. The FLC speeds are from `vs1` + 5 to `vno`.

### Performance

| Name | Required | Default | What it is |
| --- | --- | --- | --- |
| `glide-ratio` | Yes | | Still air, at `vg`, propeller as the manual has it. From 4 to 60 |
| `glide-arrival-ft` | | 1000 | The height to arrive over a field with on a glide. From 0 to 3,000 |
| `landing-distance-ft` | | The landing table's first row over 50 ft, rounded up to 50 | Sea level, over a 50 ft obstacle, paved, for the mass you fly. From 300 to 10,000 |
| `crosswind-kt` | | | Demonstrated crosswind: shown only |
| `ceiling-ft` | | | Service ceiling or maximum operating altitude: shown only |

### Airframe

The simulator and the bench fly the aircraft's mass, wing and engine. Nothing the panel decides depends on them.

| Name | Required | What it is |
| --- | --- | --- |
| `mass-kg` or `mass-lb` | Yes | Maximum take-off mass. 150 to 6,000 kg |
| `wing-area-m2` or `wing-area-sqft` | Yes | 3 to 60 m² |
| `power-kw` or `power-hp` | Yes | Maximum take-off power. 15 to 800 kW |
| `turbo-to-ft` | | The altitude to which a turbocharged engine holds full power. 0, the default, for a normally aspirated one |
| `landing-mass-kg` or `landing-mass-lb` | | Maximum landing mass, where it is under the take-off's: shown only. From half `mass` to `mass` |
| `max-rpm` | | The engine's red line, or the propeller's for a geared engine: shown only |
| `usable-fuel-gal` or `usable-fuel-l` | | US gallons or litres. With the cruise table it gives the endurance and range on **Cruise** |
| `fuel-total-gal` or `fuel-total-l` | | All the fuel the tanks hold, usable or not: shown only |
| `load-limits` | | Two numbers: the limit load factor, flaps up, positive then negative. Default `3.8 -1.52`, the least a normal-category aircraft has (CS 23.337, 14 CFR 23.337). The load pill turns amber at 80 % of either, red at the limit |
| `load-limit-flaps` | | The positive limit with flaps out: shown only |

### Tables

The tables are in standard air at the mass the manual gives, by pressure altitude. The climb, take-off and landing rows rise in altitude, with at least 2 and at most 16 rows. Between rows the panel interpolates; it never goes past the last row. The take-off and cruise tables may be left out.

| Name | Required | What it is |
| --- | --- | --- |
| `climb-kt` | Yes | The speed the climb table is for. From `vs0` to `vno` |
| `climb-row` | Yes | Pressure altitude ft, rate of climb ft/min. The flight director's terrain escape counts on it |
| `climb-power` | | The climb table's power, % of rated power, from 30 to 100. Default 100, full throttle: what a fixed-pitch propeller's table is flown at. The simulator's propeller is fitted to the climb and cruise tables at their powers |
| `landing-row-ft` or `landing-row-m` | Yes | Pressure altitude ft, then the ground roll and the distance over 50 ft, in feet or metres. Scaled by `landing-distance-ft`, it says which runways are long enough at each field's elevation |
| `unpaved-roll` | | The share of the landing ground roll an unpaved runway adds. Default 0.45 |
| `takeoff-row-ft` or `takeoff-row-m` | | Pressure altitude ft, then the ground roll and the distance to 50 ft, in feet or metres: shown on **Performance** |
| `unpaved-takeoff` | | The share of the take-off ground roll an unpaved runway adds: kept, not yet used |
| `cruise-row` or `cruise-row-l` | | Up to 16 rows: pressure altitude ft, % power, KTAS, then the fuel an hour in US gallons (`cruise-row`) or litres (`cruise-row-l`). In the manual's order: **Cruise** names an altitude once, on its first row |

## Check a file before you fly it

On the ground, put the card in and open **Settings → Aircraft**. Choose the profile. Then read each page against the manual:

- **Speeds**, against the tape beside them.
- **Performance**, with the climb, take-off and landing figures at 0 to 10,000 ft.
- **Cruise**, row by row against the manual's table.
- **Airframe**.

A figure you typed wrongly but within the rules will be flown as written.

## For developers

The firmware's own profiles are the files in [firmware/panel/aircraft/](../../firmware/panel/aircraft/). `python3 tools/aircraft.py` writes them into `AircraftBuiltin.h`, and `tests/run.sh` checks that the header matches them. To add a firmware profile, add its file and its name to `ORDER` in [tools/aircraft.py](../../tools/aircraft.py), then run the tool. The first name in `ORDER` is the profile flown until another is chosen. The reader is `aircraftfile::parse` in [AircraftData.h](../../firmware/panel/AircraftData.h); the list, the choice and the card are in [AircraftProfiles.h](../../firmware/panel/AircraftProfiles.h).
