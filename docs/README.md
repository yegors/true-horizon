# Documentation

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

**Guides** take you through a task that spans systems. **Systems** has one page per system, built, planned or explored: what it does, how it works, its gaps and the decisions behind it. **Certification** is the track toward an approval. **Design** and **reference** hold what belongs to no one system.

## Guides

- [Getting started](guides/getting-started.md): prerequisites, the desktop checks, the panel in a browser, building and flashing the boards
- [Build the hardware](guides/build-the-hardware.md): parts, wiring and assembly of the cabin unit and the sensor pod
- [The SD card](guides/the-sd-card.md): what goes on the card, building each data set, and getting files onto it
- [Aircraft profiles](guides/aircraft-profiles.md): choosing an aircraft, and the file format for adding your own on the card
- [Make it yours](guides/make-it-yours.md): changing the aircraft, the data, a rule or the hardware, and showing your version still does what the baseline does
- [Testing](guides/testing.md): every layer of tests, how to run and read them, and how to run a test round
- [Diagnostics](guides/diagnostics.md): the USB commands and report lines, frame captures and bench scripts
- [Versions and releases](guides/releases.md): how a build names itself, where to read the name, and how to cut a release
- [Approval to fly the pod in Canada](guides/approval-in-canada.md): minor or major, the two routes, the paperwork, and the design choices that keep it simple

## Systems

[The catalogue](systems/README.md) lists every system with its status. The [research roadmap](systems/README.md#research-roadmap) connects the proposed experiments and the [Android and iOS companion](systems/companion.md).

| Built | Partial | Exploring |
| --- | --- | --- |
| [Sensors](systems/sensors.md) · [Flight display](systems/flight-display.md) · [Navigation](systems/navigation/README.md) · [Guidance](systems/guidance/README.md) · [Engine-out glide](systems/engine-out.md) · [Aircraft profile](systems/aircraft-profile.md) · [Blackbox](systems/blackbox.md) · [Simulator](systems/simulator.md) | [Alerting](systems/alerting.md) · [Terrain awareness](systems/terrain-awareness.md) · [Phone link](systems/phone-link.md) | [Radio navigation](systems/navigation/radio-navigation.md) · [Traffic](systems/traffic.md) · [Companion](systems/companion.md) |

## Certification

[The certification track](certification/README.md): where the project is going, from a first flight to an approved installation, what each step asks and how far along it is.

- [Readiness](certification/readiness.md): our own work, to the standard, each row with the test that says it is done
- [The routes](certification/routes.md): portable use, the uncertified market, the FAA's NORSEE letter, approval without a TSO, TSO, and Canada's side of each
- [The checklist](certification/checklist.md): the evidence each stage needs, what exists and what is missing; the scoreboard is counted from it
- [Software written by an AI](certification/software.md): what the rules say, and what the software standards ask
- [What DO-178C asks](certification/objectives.md): the software standard's objectives in our own words, from free official documents, each with what the project has against it
- The safety assessment: [hazards](certification/safety/hazards.md), [failures](certification/safety/failures.md) and [common causes](certification/safety/common-cause.md): what each function's loss or wrong reading could cause, what catches it, and what is not yet caught
- [The log](certification/log.md): what changed, and the questions still open

## Design

- [Look and feel](design/look-and-feel.md): avionics reimagined for this century, the direction every screen on the panel and in the apps is drawn to
- [Decision log](design/decisions.md): the decisions that span systems. Each system's own are on its page.
- [Speed and memory on the ESP32-P4](design/performance.md): what the panel's hardware rewards and punishes, and the speed-ups not tried yet
- [Graphics hardware beyond the ESP32-P4](design/graphics-hardware.md): add-on graphics chips, an RK3576 as a second computer for 3D and image recognition, and the screen chosen for the panel's own hardware
- [Better sensors, and sensors that fail differently](design/sensor-hardware.md): IMUs, magnetometers and pressure sensors from different makers for the cabin and the pod, how to compare them, and the bench tests first

## Reference

- [Data, licences and attributions](reference/attributions.md)
- [Sources](reference/sources.md): the DA40 NG's air data, installing anything on an aircraft, and the hardware manuals
- The pictures in [screens/](screens/) and [wiring/](wiring/) are the ones these pages use. Pictures of every screen, alert and piece of hardware are on [the showcase](https://true.aero/), redrawn from the firmware; the project's README keeps none.
