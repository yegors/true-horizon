# Contributing

Thank you for helping. True Horizon is safety-adjacent software that has not been flown, so a change is judged first on whether it keeps the display honest: it shows what it knows, says when it does not know, and never adds motion or colour for anything that does not need the pilot.

By taking part you agree to the [code of conduct](CODE_OF_CONDUCT.md).

## What helps most

| Contribution | What it needs |
| --- | --- |
| **A report that the display was wrong** | What it showed, what was true, the build's name and a synthetic reproduction. [SECURITY.md](SECURITY.md) |
| **An aircraft profile** for a type the firmware lacks | The file, and the flight manual's document number and revision for its figures. [Aircraft profiles](docs/guides/aircraft-profiles.md) |
| **A fix** | The fix, and a test that fails without it |
| **A test for a rule that has none** | [Requirements not yet proven](docs/certification/requirements-open.md) lists them |
| **A correction to a page** | The source that shows the page is wrong |
| **A result from real hardware** | A bench measurement, a drive, a sensor compared with a reference, written up as [the drives](docs/certification/drives.md) are |

Open an issue before you start on any of these, so the work is not done twice or in a direction that will not be merged:

- A new system, or a new page of the display.
- A change to an alert, a threshold or what the pilot is told.
- A new outside data source.
- A change to the link between the pod and the panel, or to the phone link.
- New hardware.

## Set up

[Getting started](docs/guides/getting-started.md) takes you from a fresh checkout to the desktop checks and the panel in a browser. Neither needs hardware. Run commands from the folder containing `firmware/`. Follow [the working rules](AGENTS.md), including when using a coding agent.

## Before you open a pull request

1. **Run the desktop checks.** `tests/run.ps1` on Windows or `tests/run.sh` elsewhere. They must end with `All desktop checks passed.` The [GitHub Actions workflow](docs/guides/testing.md#repository-checks) also compiles both sketches.
2. **Compile both sketches** if you touched `firmware/`: `arduino-cli compile --profile panel firmware/panel` and `--profile pod firmware/pod`. Flash the pod and the panel together when the link changes.
3. **Read the behaviour diff** if you touched anything the pilot sees or hears: Use the [Seattle comparison](docs/guides/testing.md#repository-checks) with the included data. Put what it found in the pull request. [Testing](docs/guides/testing.md)
4. **Look at the screens you changed.** `tests/run.ps1 -Screens <folder>` writes every screen as a PNG. Include before and after pictures in the pull request.
5. **Keep the frame rate.** The panel draws in bands to keep its frame time; [docs/design/performance.md](docs/design/performance.md) says how to measure a change on the panel's simulator.
6. **Update the showcase's pictures** if a screen on [the showcase](https://true.aero/) changed: `python web/build.py --refresh`. Refresh the README image if its source pictures changed. [web/README.md](web/README.md)

## What a reviewer looks for

- **One change, said plainly.** What it does, why, and how it was checked. A pull request that does three things is three pull requests.
- **A changed expectation has a reason.** Loosening a limit, allowing an alert or changing a test to make it pass is a claim that the panel is right and the test was wrong. Say why.
- **Nothing shown as good that is not known to be good.** A new reading needs an answer for when its source is lost, stale or doubted.
- **No second copy.** A rule, a figure or a datum lives in one place. The web panel runs the firmware. The Android app renders the data it receives from the panel.
- **The tests fail without the change.** A test that passes either way proves nothing.

Changes written with artificial intelligence (AI) are welcome and are held to the same checks as any other. Say what you checked yourself.

## What goes where

- **A design choice** that a later reader would question: add a row to the **Decisions** table on its system's page in [docs/systems](docs/systems/README.md), with the decision, the reason and how it is checked. A choice that spans systems goes in [docs/design/decisions.md](docs/design/decisions.md).
- **A system's behaviour** (a rule, a threshold, what the pilot sees) is written on that system's page and nowhere else; guides link to it. A new system, built or only explored, gets a page from [the template](docs/systems/_template.md) and a row in the catalogue. What it lacks goes under **Gaps and ideas** on its page.
- **A rule on a numbered system's page** carries a number, and the test that proves it names that number: `// Proves ALR-031.` A new rule takes the next free number (`python tools/trace.py --next`); a number is never used again. [Requirements and their tests](docs/certification/requirements.md) says how, and lists the systems numbered so far.
- **An outside data source**: add it to [docs/reference/attributions.md](docs/reference/attributions.md) with its publisher, licence and the credit it asks for, before the data reaches the repository or a card. Data that may not be redistributed stays out of the repository: the tools fetch it onto the user's card.
- **Aircraft figures** (speeds, glide ratio, performance) belong in the aircraft profile, taken from the flight manual, never as constants in code.
- **Generated files** (`NavData.h`, `WmmCoefficients.h`, `GlassFonts.h`, `VoiceClips.h`, the board's fab files) are rebuilt with their tool, never edited by hand. Each file's header names its tool.
- **Nothing private.** No log, track or position of your own, and no part of your Wi-Fi key. The desktop checks refuse a tracked log or track.

## Style

- C++17 in the firmware, formatted with the repository's `.clang-format`. Headers carry the code; keep a module's notes at its top.
- Documentation is plain and short, in the present tense. Instructions say what to do and what you should see. Measurements are labelled as examples from one panel.
- Words on the display are the ones a pilot already uses. No new terms.

## Reporting a problem

Report incorrect indications publicly. Give the expected behaviour, what you observed and a way to reproduce it with synthetic data. Never attach a raw recording or start-up report. Report security weaknesses [privately](SECURITY.md).

## Licence

By contributing you agree that your contribution is licensed under the project's licences: GPL-3.0 for software and CERN-OHL-S-2.0 for hardware designs.
