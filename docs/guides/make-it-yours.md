# Make it yours

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

This page is for a pilot or builder who wants a True Horizon that is not exactly ours: another aircraft, another part of the world, a different threshold, a new sensor. It says what each kind of change takes and how to show that your version still does what the baseline does.

The baseline is the `main` branch. Run the desktop checks before you change anything so you can compare your results.

## Pick the smallest change that does the job

| You want | Change | Needs a build | Needs new proof |
| --- | --- | --- | --- |
| Your aircraft's speeds, arcs, glide and minimums | An aircraft profile on the SD card | No | Check the file against your flight manual |
| A figure adjusted on the day | **Settings → Aircraft** on the panel | No | No |
| Terrain, airspace and approaches for where you fly | The data on the SD card | No | Check what the panel found |
| A different threshold, alert or page | A rule, its code and its test | Yes | Yes |
| A different sensor or board | A driver, the wiring and the sensor's checks | Yes | Yes |

Stop at the first row that does the job. A profile on the card cannot break an alert. A code change can.

## Your aircraft, with no code

1. Copy the firmware's profile closest to your aircraft from [firmware/panel/aircraft](../../firmware/panel/aircraft).
2. Replace every figure with the one in your aircraft's flight manual and its supplements.
3. Put the file in `aircraft/` on the SD card and choose it in **Settings → Aircraft**.

The panel checks the file as it reads it. A file with a figure that cannot be right is listed in amber with the reason, and is not flown. [Aircraft profiles](aircraft-profiles.md) has the file format, line by line.

If your aircraft is a common type, send the profile back: a pull request with the file and the manual's document number and revision. The next pilot of that type starts from a checked file.

## Your data

The card's terrain, obstacles, navigation data, airspace and approaches are built by the tools in [tools](../../tools/README.md) from public sources. [The SD card](the-sd-card.md) has the command for each.

- **Build it for when you fly.** Airspace and approaches follow the FAA's cycles. The panel shows each set's date and age in **Settings → Nav data**, and says when the airspace is past its date.
- **Check what the panel found.** The same page lists each set with what it holds and where it is. [Check what the panel found](the-sd-card.md#check-what-the-panel-found)
- **Outside North America,** [the SD card](the-sd-card.md#outside-north-america) says what the tools can build and what they cannot.
- **Mind the licences.** Some sources may be used but not redistributed. [Attributions](../reference/attributions.md) says which. Data like that goes on your own card and stays out of anything you publish.

## Your rules

A rule is anything the pilot depends on: a threshold, an alert, what a page shows. Each one is written once, on its system's page in [docs/systems](../systems/README.md), with a number such as `ALR-031`. The test that proves it names that number.

To change one:

1. **Find the rule** on its system's page. Read its row in the **Decisions** table: it says why the rule is as it is, and what was tried before.
2. **Change the page, the code and the test together.** A rule that now asks something different is a new requirement: retire the old number and take the next free one (`python tools/trace.py --next`). [Requirements and their tests](../certification/requirements.md)
3. **Run the desktop checks:** `bash tests/run.sh`, or `.\tests\run.ps1` on Windows. They end with `All desktop checks passed.`
4. **Fly it.** `python web/build.py --serve` builds the panel from your checkout and serves it at `http://localhost:8000/`. Fly the case you changed, by hand.
5. **Read the behaviour diff.** `tools/flights.sh diff` flies every flight as the code was and as it is, and says what changed in a pilot's terms: an alert earlier or later, a call gained or lost. A change you did not mean is a bug you just found. [Testing](testing.md#repository-checks) shows how to compare flights with the included Seattle terrain.
6. **Look at the screens you changed** as pictures, before and after.

Passing is not the same as correct. The checks only know what they were told to expect. If you loosen a limit, allow an alert, or change an expectation to make a check pass, write down why the panel is right and the check was wrong.

### Rules to keep

These are what makes the baseline safe to start from. Your fork can change them, but then it is a different instrument, and nothing the baseline has proven about them carries over.

- A reading the panel cannot vouch for is marked or removed. It is never shown as good.
- One alert at a time, with one instruction.
- Guidance only. Nothing is connected to a control.
- Aircraft figures come from the profile, never from constants in code.
- The app, the web page and the simulator run the panel's code. None has a second copy of a rule.

## Your hardware

- **A different sensor:** [Sensors](../systems/sensors.md) says what the panel asks of each source and how a lost or doubted one is handled. Your driver must report a reading it cannot vouch for as missing, not as its last good value. [Better sensors](../design/sensor-hardware.md) has the parts already compared.
- **The link between the pod and the panel** is one format in [firmware/libraries/PodLink](../../firmware/libraries/PodLink). Change it on both sides and flash both boards together.
- **Your own Wi-Fi key.** Each builder makes their own: [Getting started](getting-started.md#make-the-private-wi-fi-key). The key is never committed, and the web build stops if any part of it would be published.
- **Speed.** The panel draws in bands to keep its frame time. [Performance](../design/performance.md) says how to measure a change before it costs frames in the air.
- **Cases and boards** are in [hardware](../../hardware/README.md), under the CERN-OHL-S-2.0 licence: change them, and share what you share under the same terms.

## Keep up with the baseline

- **Keep your changes small and separate.** One commit per rule changed. A fork that differs from `main` in ten clear commits can be brought up to date in an afternoon. One that differs everywhere cannot.
- **Bring in `main` often,** and run the checks and the behaviour diff each time. A fix to the baseline may meet your change in a way neither of us tested.
- **Know what you are flying.** Every build names itself with its version and commit: **Settings → Blackbox → This session**, and the first record of every log. [Versions and releases](releases.md)
- **Send back what others can use:** a profile for a new type, a fix with its test, a sensor driver. [Contributing](../../CONTRIBUTING.md)

## What the baseline does not give you

- An approval. Nothing here is certified, and changing it does not bring it closer. [The certification track](../certification/README.md) says what an approval asks.
- A flight test. The baseline has not flown. Yours has not either until you fly it, with a certified instrument as your reference.
- A check of your aircraft's figures, your data's dates or your installation. Those are yours.
