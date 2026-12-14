# Validation drives

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

Road tests check how the panel and pod behave together outdoors. A car cannot validate flight behaviour. These results support item S0-8 in the [checklist](checklist.md).

## Collect evidence privately

1. Turn on **Settings → Flight → Driving mode**. Mount and level the cabin unit, set the altimeter and secure the pod outside. Shut the windows.
2. Have a passenger operate the equipment. Include stops, turns and steady motion. Never try to reach a test speed on a public road. Leave any untested band marked as such.
3. Pull the log to an ignored folder and analyse it locally.

~~~text
python tools/blackbox.py list <port>
python tools/blackbox.py pull <port> <session> --out .private/
python tools/blackbox.py drive <file>
~~~

Keep all logs, exports and detailed reports private. Trimming the ends and rotating bearings still leaves a recognizable path. Publish only the setup, aggregate errors, failures, fixes and open questions. Omit locations, dates, session identifiers, trip length, speed history and device identifiers.

## Results from three drives

| Test | Observed result |
| --- | --- |
| First | The Global Positioning System (GPS) took 147 seconds to fix. Median heading error was 39°, median turn-rate error was 1.03°/s and attitude was unavailable 1.5% of the time. The pod was disconnected. The panel gave false attitude alerts. |
| Second | Fix, heading, turn rate, roll and attitude availability passed. The link dropped twice for about a minute or longer. Attitude and altimeter alerts fired on the road. Both static sources exceeded the altitude limit. |
| Third | The link held and there were no resets or attitude alerts. The altimeter alert sounded at rest with an incorrect setting and cleared after correction. Airspeed initially read about half of groundspeed with a window ajar. The pod still exceeded the static pressure limit. |

## Follow-up

- **Open.** Five early resets occurred near touches in Settings. The bench could not reproduce them. The latest drive had none. The next boot now records the previous loop state.
- **Open.** Airflow along the vehicle raised indicated altitude by up to 84 ft at the pod and 36 ft inside. Recheck both installations independently. An allowance for driving suppresses false alerts at speed.
- **Open.** The cabin compass was unreliable in the car. The gyro and GPS track supplied heading. Comparing the result to that same track cannot establish absolute accuracy.
- **Open.** The cause of the link gaps remains unknown. The panel now logs radio signal and pod restarts. In a separate failure the pod answered for 275 seconds without sensor data. Recovery changes still need a hardware test.
- **Changed, awaiting repeat tests.** The airspeed tape now starts at 20 knots and returns to zero below 15 knots to avoid low-speed noise. Serial transfers corrupted later output until a restart. The serial driver fix passed bench checks and needs a field check.
- **Improved.** Driving mode suppressed false attitude alerts on the last drive. No drive passed every limit.

## What a drive must show

The limits the report judges by (`LIMITS` in `tools/blackbox.py`). They are this project's own, set to tell a working system from a broken one on the road, not an approval's.

| Figure | Must be | Why |
| --- | --- | --- |
| GPS: first 3D fix | Within 60 s of the receiver's first report, or of the first satellite it hears when the drive starts under a roof | The first drive took 147 s, on four satellites, from a receiver left on its airborne model at a standstill. Time under cover is excluded. |
| Heading against the GPS track, on straights above 10 kt | Median within 3°, 95 % within 8° | On a straight road a car's nose is on its track. On the road the track is also what corrects the heading, so this shows the heading following its reference, not an independent truth: that needs a surveyed line or a second heading source. |
| Turn rate, the gyro's against the track's | Median within 1° a second | The gyro carries the heading between corrections. |
| Roll shown in turns a wing would bank over 5° for | 95 % within 5° | A car stays level in a turn. An attitude that took the turn's side force for gravity would lean. |
| Time with no attitude | Under 0.1 % | The display's first duty. |
| Each static source against GPS altitude, by groundspeed | Within 30 ft of its standing figure in every band | The airflow over a port must not move the altitude. The cabin's and the pod's are told apart, as the next pod's port is placed by what this shows. The report also fits each against the pitot's pressure: a port's place gives it a share of that pressure, and what is left with the share taken off is what the place does not explain. The fit is told, not judged. |
| Pod linked | 99 % of the time, no gap over 2 s | Its air data is shown as live for that long. By time: the pod's records come at the rate of its samples. |
| Pod restarts | None | A pod that starts again is a fault of its own, not the link's. The log says each, with how long the pod had been up. |
| Airspeed: the lowest figure read | None under 15 kt | The tape comes alive at 20 kt and goes back to zero under 15 kt ([Sensors](../systems/sensors.md#airspeed)), so a figure under 15 kt is never read. One that is says the pod's firmware is from before the floor: the pod makes the airspeed, and is flashed with the panel. |
| Alerts | None on the road | Nothing a car does is an upset. |
| Resets | None | |

Airspeed against groundspeed, the satellites and the display's frame times are written without a limit: the wind is in the first, and the others are for comparing one drive with the next. So are the airspeed's steadiness and the pod's signal. The steadiness is taken over each ten seconds in which the groundspeed, above 40 kt, stayed within 1.5 kt: how far the airspeed spread and how often its whole-knot figure changed, as the pod sent it and as the tape reads it, eased over half a second ([Flight display](../systems/flight-display.md)). In the last test, with the window shut, that was 2.1 kt and 5.2 changes a second as sent, and would have been 1.4 kt and 2.5 as read; a whole second of easing would have left 1.2 kt and 1.4.

The laser's height cannot be checked from a car: it reads from 4 m up, and the pod is under that. It waits for a measured height (S0-7).
