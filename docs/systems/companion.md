# Phone companion

**Status: Exploring.** The [Android app](../../app/android/README.md) already draws the panel's messages. The [phone link](phone-link.md) is partial. An iOS app, direct connections to other instruments and the experiments below are requests. None has been demonstrated on a phone here.

The goal is to keep the True Horizon display familiar whether the pilot owns our panel or already has an attitude and heading reference system (AHRS).

## Where the work runs

| Part | Proposed responsibility | Check the boundary |
| --- | --- | --- |
| Panel and pod | The panel keeps the flight instruments, alerts, navigation and guidance. The pod supplies its measurements. | Disconnect the phone during a simulated approach. Compare panel timing, indications and alerts with a run without a phone. |
| Phone or tablet | Draw the display, use the camera and microphone when enabled, and run heavier estimates locally. A [separate computer](../design/graphics-hardware.md) remains an option if the phone overheats. | Stop a camera job, revoke a permission or suspend the app. An old estimate must never look current. |
| Desktop | Replay the same inputs, train experimental models and [search for failures](simulator.md#adaptive-stress-testing). | Withhold reference answers from the estimator. Score it against the reference and the existing method on unseen scenarios. |

Keep early estimates in replay or run them alongside the instrument for comparison only. They cannot drive steering, change a selected value or suppress a panel alert. No change to the panel protocol is implied.

## Two ways to use the display

- **Paired panel.** Keep the [signed session](phone-link.md#signing) and the panel's answers. Both Android and iOS should render the same meanings, missing data and alerts. Keep pilot commands in this mode.
- **External AHRS, without a True Horizon panel.** Start with a read-only attitude display. Decode each supported device into a common set of readings for the same instruments. Show which source is selected. An attitude-only feed leaves airspeed, altitude, guidance and alerts unavailable unless independently supplied and validated. Never substitute GPS track for heading or groundspeed for airspeed.

For every reading keep its source, units, reference, measurement time if known, arrival time and validity. Distinguish true from magnetic heading. Treat a stale attitude separately from a fresh position. Clear old values on a source change and require an explicit choice to switch. Start with one connection at a time so a phone need not join two Wi-Fi networks.

### Candidate receivers

| Source | What to establish |
| --- | --- |
| [Sentry](https://foreflight.com/support/sentry/) and [Sentry Plus](https://foreflight.com/support/sentry-plus/) | Requested. ForeFlight documents attitude in its own app. Its [GDL 90 extension](https://foreflight.com/connect/spec/) describes devices sending data **to ForeFlight**. Confirm a supported way for our app to receive attitude for each model and firmware before promising compatibility. |
| [Stratux](https://github.com/stratux/stratux/blob/master/docs/integration/gdl90.md) | Candidate for the first prototype. Generate synthetic samples of its documented attitude extension. Verify message variant, axes, units, calibration status and invalid values on a receiver with attitude hardware. |
| Other receivers | Record capabilities per model, firmware and connection type. A GDL 90 traffic feed alone establishes no attitude support. |

## First tests

1. On iOS, start with a read-only horizon from the [same synthetic messages as Android](../../tests/data/phone/). Compare pitch and roll signs, heading wrap, unavailable fields and [loss of data](phone-link.md#old-data-and-silence). Reuse the [wire definitions](../../tools/phonelink.py). Leave the choice of rendering framework open.
2. Exercise pairing and reconnects against the [simulated panel](phone-link.md#without-a-panel). Separately replay the same manoeuvres through an external decoder. Check that selecting the receiver clears panel data and disables commands.
3. On physical devices, test a network without internet, permission denial, sleep and resume, packet loss, heat, battery use and display delay with camera and audio running. Record what actually works on each platform.

## Gaps and ideas

### Visual runway identification

Compare observed runway edges, threshold and markings with the projected [approach geometry](guidance/approach-data.md). Test a parallel runway and a taxiway as competing explanations. A useful first test is whether the camera can **reject the selected runway** when it clearly sees a different one. Leave the answer unknown when markings, visibility or camera alignment are inadequate. Count confident mistakes and missed mismatches separately on airports withheld from training. [LARD](https://github.com/deel-ai/LARD/blob/LARD_V2/README.md) describes synthetic scenarios. [FAA arrival notices](https://www.faa.gov/newsroom/arrival-alert-notices-facts) illustrate the problem.

### Clearance and readback

Use simulated radio audio first. Compare the controller's words, the pilot's readback and the selections on the panel for call sign, altitude, runway, approach and frequency. Preserve doubtful words for replay. Test similar call signs, changed clearances, clipping and a wrong runway suffix. Measure false discrepancies as well as misses. A scratchpad offers no authority to tune, steer or accept a clearance. [SESAR's HAAWAII project](https://sesar.eu/projects/haawaii) tested readback detection with controllers. Cockpit performance remains open.

### Engine sound and vibration

Compare propeller blade-passage frequencies and vibration with a reference tachometer, then match them to [take-off performance](aircraft-profile.md#take-off-performance). Check blade count, gearbox ratio, mounting, sample rate and changing cabin noise. A constant-speed propeller can hold its speed as power changes. Test whether a trend repeats across comparable runs before inferring a change. [Glider recorder specifications](https://www.fai.org/sites/default/files/igc_specification_2024_with_al9.pdf) describe using engine noise to detect operation.

## Limits

Keep processing local. For engine trends retain spectral measurements without speech. Keep any private recordings in `.private/` and use synthetic examples in shared tests. Check [data rights](../reference/attributions.md) before bringing in imagery or training data. A phone reading the panel's GPS shares its failures. Count that observation once in [sensor comparisons](sensors.md#comparing-sensor-faults).
