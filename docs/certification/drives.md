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

Add `--no-pod` when the pod was left behind on purpose: the report then says so, and does not fail its link.

Keep all logs, exports and detailed reports private. Trimming the ends and rotating bearings still leaves a recognizable path. Publish only the setup, aggregate errors, failures, fixes and open questions. Omit locations, dates, session identifiers, trip length, speed history and device identifiers.

## Results from the drives

| Test | Observed result |
| --- | --- |
| First | The Global Positioning System (GPS) took 147 seconds to fix. Median heading error was 39°, median turn-rate error was 1.03°/s and attitude was unavailable 1.5% of the time. The pod was disconnected. The panel gave false attitude alerts. |
| Second | Fix, heading, turn rate, roll and attitude availability passed. The link dropped twice for about a minute or longer. Attitude and altimeter alerts fired on the road. Both static sources exceeded the altitude limit. |
| Third | The link held and there were no resets or attitude alerts. The altimeter alert sounded at rest with an incorrect setting and cleared after correction. Airspeed initially read about half of groundspeed with a window ajar. The pod still exceeded the static pressure limit. |
| Fourth | No resets. Median heading error was 0.1°, 95% of the roll shown in turns was within 3.3°, and attitude was unavailable 0.02% of the time. The pod, switched on late, was linked 97.4% of the time. Its static port read 50 ft high at 55 to 70 kt, over the 30 ft limit. |
| Fifth | The panel restarted five times in its first minutes: four times by the interrupt watchdog and once by a crash in the attitude sensor's serial interrupt. It then ran to the end. Attitude was lost once for 7 seconds and was unavailable 0.5% of the time in all, over the limit. 95% of the roll shown in turns was within 4.6°, median heading error was 0.1° and the pod was linked 99.9% of the time. Its static port read 57 ft high. After each restart the receiver reported interference for about half a minute, which kept the altimeter setting from being judged. |
| Sixth | The panel restarted three times in its first minute after power-on. Why the first time is not known: the next start crashed before the card was ready, and its record was lost. The second was the attitude sensor's serial-port crash again, 8 seconds in. The third was the task watchdog: as the car moved off, the terrain worker held one core for over 6 seconds. Then the panel ran to the end. The guard caught eight jumps of the chip's counters, and put each one back without a restart. Fix, heading (median 0.1°), turn rate and roll passed. Attitude was unavailable 0.11% of the time, all of it just after the last restart. The pod was linked 99.9% of the time. At 55 to 70 kt its static port read 70 ft high and the cabin's 38 ft, both over the limit. The attitude sensor's serial buffer filled about 14,000 times. CHECK ALTIMETER sounded once, with an old setting, and cleared after correction. |
| Seventh | The pod was left behind on purpose. No resets, and one 1 ms jump of the third clock, put back. Heading (median 0.2°), turn rate and roll passed. Once moving, the attitude was never missing. Before that it was aligning for 77 s while the unit was set in its place. With no pod there was no false alert, and the altitude came from the cabin's sensor throughout. The attitude sensor's link lost 1.1% of its frames, and its buffer filled about 207,000 times. CHECK ALTIMETER sounded four times. The first was with an old setting. The other three came after the setting was entered in steps of 0.10 inHg, which left it about 0.05 high. They were 54 to 87 ft over limits of 54 to 86 ft, since the car's cabin read up to 45 ft higher at speed. Two airspace callouts in driving mode stayed for 20 s each. |

## Follow-up

- **Guarded, cause seen on the road.** Five early resets occurred near touches in Settings, and five more on the fifth drive, with no touch near them. In the watchdog's four, the operating system's clock tick stopped on both cores in the same millisecond while the chip's other timer ran on. A fault known in this chip does exactly this: a counter of its system timer loses part of its count ([Blackbox, the clocks](../systems/blackbox.md)). On the bench the guard built since took about 1,000 such jumps with no restart and no loss of attitude. On the sixth drive the log named eight jumps. The tick's counter fell back by 50 to 277 seconds at a time. The guard put each back and none restarted the panel. The seventh drive had one jump, of 1 ms.
- **Open.** The fifth drive's crash was a fault at the attitude sensor's serial port, in its interrupt. On the bench, turning that port's clock off gives the same fault at the same address. What turned it off on the road is not known. The panel watches the port's clocks and puts them back within about 10 milliseconds. On the sixth drive a write to the port faulted at the same address, 8 seconds after power-on, and crashed the panel. On the bench a write did not fault with the port's three clocks off, nor with the port held in reset as well. So what made that write fault is not known. The panel now looks at the clocks, and puts them back, before each byte it writes to the port. That costs little, but it is not shown to prevent this crash.
- **Open, guarded.** On the sixth drive one request of the terrain worker held a core for over 6 seconds as the car moved off. The core's idle task never ran, and the task watchdog restarted the panel. The dump shows only that the worker was checking whether obstacles were hidden by the ground. Why that request ran so long is not known. The worker now pauses for the idle task between the parts of a request once it has run 100 ms. A request that runs 2 seconds says which part it is in, in the lines a restart keeps. One that takes over a second logs how long each part took.
- **Changed, awaiting a drive.** The attitude sensor's serial buffer filled 14,000 times on the sixth drive and 207,000 on the seventh, with 1.1% of its frames lost on the seventh. The task that reads the sensor took one frame each time it ran, and it runs once a millisecond at most. The sensor sends 340 to 380 frames a second, and the task shares its core with the radios and the terrain worker. Whenever it missed enough turns, it fell behind for good. It now takes every frame waiting each time it runs.
- **Changed.** A start that crashed before the card was ready lost the account of the restart before it. Up to three restarts that no session has recorded are now kept, and told by the first session that does record.
- **Changed, awaiting a drive.** The attitude took 7 seconds to come back when its sensor's stream stopped. On the bench it now takes 2.5 seconds, with the sensor taken away three times. The sensor's serial port is emptied sooner, and what goes wrong on it is counted in the log.
- **Changed, awaiting a drive.** The interference reported after each restart is put down to the panel setting up the receiver's interference monitor again. It is now set only when it differs. The log records the receiver's jamming and spoofing levels, which it did not before.
- **Changed, awaiting a drive.** A restart nobody asked for is shown on the flight display with its count, and the log's last seconds before it are kept.
- **Open.** Airflow along the vehicle raised indicated altitude by up to 84 ft at the pod and 36 ft inside. Recheck both installations independently. An allowance for driving suppresses false alerts at speed.
- **Open.** The cabin compass was unreliable in the car. On the last two drives it had never been calibrated there and stated an error of about 100°, so it gave no heading and its card had nothing to learn from. Calibrate it in the car before the next drive. The gyro and GPS track supplied heading. Comparing the result to that same track cannot establish absolute accuracy.
- **Open.** The cause of the link gaps remains unknown. The panel now logs radio signal and pod restarts. In a separate failure the pod answered for 275 seconds without sensor data.
- **Open, cause found.** On the bench the pod's sampling stopped twice in an afternoon while its radio went on answering, and its watchdog restarted it after 8 seconds. The pod's memory dump shows its loop held in the ESP32's I²C driver, at the step where it gives the pins back to a bus controller that is stuck: [a known fault of that driver](https://github.com/espressif/esp-idf/issues/18438), corrected in ESP-IDF 5.5.5 (Arduino core 3.3.12). The pod is now built with core 3.3.13, which has the correction. It has not been shown to cure this: pulling the bus lines low in the middle of transfers, 20 seconds at a time, did not bring the stop back in 51 rounds on the old core, nor in 18 on the new one. The 275 seconds without sensor data look the same, but left no dump to prove it. What disturbed the bus in the first place is not known.
- **Fixed on the bench.** The same rounds found another fault. A disturbed write switched off the pod barometer's correction of its own pressure, and the barometer stayed lost until it was reset. Both barometers are now reset before they are set up, and their settings are checked with every sample. The pod's readings then came back within a few samples in each of the 57 rounds run since. The panel's barometer, with the same correction switched off ten times on purpose, found it each time and its pressure did not move.
- **Changed, awaiting repeat tests.** The airspeed tape now starts at 20 knots and returns to zero below 15 knots to avoid low-speed noise. Serial transfers corrupted later output until a restart. The serial driver fix passed bench checks and needs a field check.
- **Improved.** Driving mode suppressed false attitude alerts on the last drive. No drive passed every limit.

## The next drive

1. Calibrate the compass in the car first.
2. Tap twice on an advisory's banner and twice on the airspace strip: each should go. The sixth and seventh drives told of airspace in driving mode, but neither was put away.
3. Set the altimeter with the 0.01 steps, not only the 0.10 ones.
4. Start the panel cold, as after a night off, and leave it running. The resets came in the first minutes.
5. Keep the log of any start that says **PANEL RESTARTED**.

## What a drive must show

The limits the report judges by (`LIMITS` in `tools/blackbox.py`). They are this project's own, set to tell a working system from a broken one on the road, not an approval's.

| Figure | Must be | Why |
| --- | --- | --- |
| GPS: first 3D fix | Within 60 s of the receiver's first report, or of the first satellite it hears when the drive starts under a roof | The first drive took 147 s, on four satellites, from a receiver left on its airborne model at a standstill. Time under cover is excluded. |
| Heading against the GPS track, on straights above 10 kt | Median within 3°, 95 % within 8° | On a straight road a car's nose is on its track. On the road the track is also what corrects the heading, so this shows the heading following its reference, not an independent truth: that needs a surveyed line or a second heading source. |
| Turn rate, the gyro's against the track's | Median within 1° a second | The gyro carries the heading between corrections. |
| Roll shown in turns a wing would bank over 5° for | 95 % within 5° | A car stays level in a turn. An attitude that took the turn's side force for gravity would lean. |
| Time with no attitude | Under 0.1 %, from moving off, or from the start of a session a restart began | The display's first duty. Before moving off the unit is being set in its place and turned about, and the attitude waits until it is still: that time is told apart. |
| Each static source against GPS altitude, by groundspeed | Within 30 ft of its standing figure in every band | The airflow over a port must not move the altitude. The cabin's and the pod's are told apart, as the next pod's port is placed by what this shows. The report also fits each against the pitot's pressure: a port's place gives it a share of that pressure, and what is left with the share taken off is what the place does not explain. The fit is told, not judged. |
| Pod linked | 99 % of the time, no gap over 2 s | Its air data is shown as live for that long. By time: the pod's records come at the rate of its samples. |
| Pod restarts | None | A pod that starts again is a fault of its own, not the link's. The log says each, with how long the pod had been up. |
| Airspeed: the lowest figure read | None under 15 kt | The tape comes alive at 20 kt and goes back to zero under 15 kt ([Sensors](../systems/sensors.md#airspeed)), so a figure under 15 kt is never read. One that is says the pod's firmware is from before the floor: the pod makes the airspeed, and is flashed with the panel. |
| Alerts | None on the road | Nothing a car does is an upset. |
| Frame rate | Over 14 a second, all but the slowest 5 % of the time | A floor to catch a slower display by, not a requirement: the last two drives gave 15.8 and 14.6. With a direct-to and the flight director on, the part of a frame that is not drawing takes 2 to 3 ms more. |
| Resets | None | |

Airspeed against groundspeed, the satellites, the display's single frame times, the attitude sensor's link, the receiver's interference levels and the chip's temperature are written without a limit: the wind is in the first, and the others are for comparing one drive with the next. So are the airspeed's steadiness and the pod's signal. The steadiness is taken over each ten seconds in which the groundspeed, above 40 kt, stayed within 1.5 kt: how far the airspeed spread and how often its whole-knot figure changed, as the pod sent it and as the tape reads it, eased over half a second ([Flight display](../systems/flight-display.md)). In the last test, with the window shut, that was 2.1 kt and 5.2 changes a second as sent, and would have been 1.4 kt and 2.5 as read; a whole second of easing would have left 1.2 kt and 1.4.

The laser's height cannot be checked from a car: it reads from 4 m up, and the pod is under that. It waits for a measured height (S0-7).
