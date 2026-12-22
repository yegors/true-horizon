# Testing

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference. Nothing on this page changes that: tests on a computer find bugs, they do not make an instrument trustworthy on their own.

This page is the test framework as a whole: what each layer checks, how to run it, how to read what it says, and how to run a test round, as the three rounds of end-to-end flying in December 2026 were run. Each layer's own page has the detail; this one says how they fit.

## The layers

The manual continuous integration (CI) workflow runs the automated checks. The table also lists tests you can run locally.

| Layer | Asks | Where | Runs |
| --- | --- | --- | --- |
| Unit checks | Does each rule do what its page says? | `tests/GuidanceChecks.cpp`, `tests/InstrumentChecks.cpp`, and the other `tests/*Checks.cpp` | `tests/run.sh`, in CI |
| Screens | Does every page draw, in every state, inside its bounds? | `tests/RenderScreens.cpp` | `tests/run.sh`, in CI |
| Terrain scenes | Do the synthetic vision, the map and the terrain alerts see real terrain right? | `tests/TerrainScenes.cpp` | By hand: needs the full terrain store |
| Conformance | Do the terrain alerts meet the published envelopes? | `tests/TawsConformance.cpp`: 254 boundary rows from TSO-C151c, Class C | `tests/run.sh`, in CI |
| Simulator validation | Does the simulator fly like the aircraft's manual? | `tests/SimValidation.cpp`: 15 figures from the DA40 NG manual | `tests/run.sh`, in CI |
| Flights | Does the whole panel do the right thing, flown from runway to runway? | `tests/Flights.cpp`, `tests/flights/*.h`, `tests/scenarios/*.txt` | Seattle cases in CI and the full set locally with the full terrain store |
| Monitors | Does any flight, at any frame, show what no flight may? | `tests/Flights.cpp` | In every flight |
| Truth monitors | Does the panel ever show something wrong without saying so? | `tests/Truth.h` | In every flight |
| Random conditions | Do the normal flights stay quiet, and the abnormal ones alert in time, in rough air and with real sensors? | `tests/flights/Realism.h` | Locally or in extended CI |
| Behaviour diff | What did a change do to the flying, in the pilot's terms? | `tools/flightdiff.py`, `tools/flights.sh diff` | Locally or against the previous commit in CI |
| Coverage | What code do the tests never run? | `tools/coverage.sh` | By hand |
| Traceability | Which alerts, phrases, actions, pages, approach legs and modes does no flight reach? | `tools/traceability.py` | `tests/run.sh` prints it, and fails if an alert stops being raised |
| Mutation | Which bugs would every check miss? | `tools/mutate.py` | By hand |
| Replay | What does the firmware do now with what real hardware recorded? | `tools/replay.sh`, `tests/flights/Replay.h` | By hand |

## Rules every test follows

These came out of the rounds below. Each was learned by breaking it.

- **The pilot flies by the panel.** The simulated pilot does only what the panel shows or says, a second and a half after it says it. A flight never steers the simulator to the outcome it wants to see.
- **A changed expectation needs a reason.** Loosening a limit, allowing an alert, or changing the test pilot to avoid a behaviour is a claim that the panel is right and the test was wrong. Say why in the commit message. Include changed expectations in the pull request summary. In round two the pattern flights' pilot was kept under 20° of bank to avoid AIRSPEED LOW; that hid a nuisance alert on every turning departure from Billy Bishop until round three found it.
- **A flight goes the same way alone or among others.** Each flight runs in a process of its own, nothing reads the real clock, and each simulated sensor draws from a random stream of its own, so adding a sensor moves no other sensor's noise. `tests/run.sh` flies three flights twice and compares their timelines to the byte.
- **Check the rule, not the number.** A check that pins an incidental figure fails on every harmless change and teaches people to update it without reading it. Check what the page says the rule is.
- **Passing is not correct.** In round three all 136 flights passed while OVERSPEED came 8 s late in a dive. The behaviour diff found it. Read the diff of every change that touches what the pilot sees or hears.
- **Our simulator can be wrong the same way as our firmware.** The simulated pitot felt only level airflow and the panel compared the airspeed with level GPS speed only: together they hid that OVERSPEED. Prefer checks against references we did not write: the simulator's truth, published envelopes, the aircraft's manual, real recordings.

## Run the tests

Run commands from the folder containing `firmware/`. The default suite uses the included Seattle terrain. For the full set of flights, [build the terrain store](the-sd-card.md) at `.build/terrain-na` or set `TERRAIN` to its location.

| To | Run | Takes |
| --- | --- | --- |
| Check a change, as CI does | `bash tests/run.sh` | 2–3 min |
| Fly every flight | `tools/flights.sh [jobs=N] [only=a,b]` | about 1 min on 32 cores |
| See what a change did to the flying | `tools/flights.sh diff [<rev>] [only=a,b]` | twice the above |
| Fly the CYTZ and visual approaches | `PACK=<pack root> tools/flights.sh only=cytz,pass,vis,cov` | under a minute |
| See real terrain | build and run `tests/TerrainScenes.cpp` (its header has the command) | a minute |
| Fly one flight in one day of rough air | `ENV=<day> .build/Flights .build/terrain-na <pictures> - only=<flight>` | seconds |
| Fly many days | `FUZZ=<days> [FUZZFROM=<day>] [FUZZSET=normal\|abnormal] .build/Flights <store> - - only=fuzz` | minutes |
| Measure coverage | `tools/coverage.sh [jobs=N]`, then `.build/coverage/report.txt` | 10 min |
| List what no flight reaches | `python3 tools/traceability.py .build/flights/timeline --full` | seconds |
| Find bugs the checks miss | `python3 tools/mutate.py --help` | hours, resumable |
| Replay a recording | `tools/replay.sh <log.BIN>...`, then `.build/replays/diff.txt` | seconds each |

Each layer's page has the detail: [Flown end to end](../systems/simulator.md#flown-end-to-end), [Coverage and traceability](../systems/simulator.md#coverage-and-traceability), [Truth monitors](../systems/simulator.md#truth-monitors), [Conformance](../systems/simulator.md#conformance), [Simulator validation](../systems/simulator.md#simulator-validation), [Mutation testing](../systems/simulator.md#mutation-testing), [Random conditions](../systems/simulator.md#random-conditions), [Replay](../systems/blackbox.md#replay).

## Repository checks

Run `bash tests/run.sh` on Linux or `.\tests\run.ps1` on Windows. Before sharing a change, run `python tools/check_private.py --staged`. The Windows suite covers the desktop checks. The Linux suite also flies the Seattle scenarios.

To compare a branch with `main` on Linux, fetch the current main branch and run

~~~sh
TERRAIN=web/data/terrain.bin bash tools/flights.sh diff "$(git merge-base origin/main HEAD)" only=ci
~~~

Summarize the differences in your pull request. Explain changes to `expect`, `allow` and `CHECK`. Never post real flight records.

### GitHub Actions

[True Horizon checks](../../.github/workflows/true-horizon.yml) uses standard GitHub-hosted Ubuntu machines. The jobs stay off while the repository is private.

| Event in the public repository | Checks |
| --- | --- |
| Push to `main`, including a merged pull request | Extended |
| Repository owner pushes another branch | Standard |
| Pull request from a fork targets `main` | Standard |
| **Actions → True Horizon checks → Run workflow** on `main` | Standard unless you select **extended** |

A newer run of the same event on the same branch or pull request cancels the older run. Branch checks use the account that pushed. A pull request from an owner branch already has its push checks. Tags and branch deletions do not start jobs.

Standard checks scan committed files for private data. Then four jobs run in parallel. They test the desktop simulation, compile the panel, pod and MK1-B pod firmware, test and build the Android debug app, and build and smoke-test the website and simulator. The workflow has read-only repository access. It never flashes hardware or publishes a build.

The desktop job compares Seattle flights with the first parent of the tested commit when one exists. On a fork pull request, GitHub tests a temporary merge, so its first parent is the target branch. To use the same compiler locally, install the pinned `ziglang` from `requirements.txt` and set `export CXX="$PWD/tools/zig-cxx"` from the project root before running the Linux commands above.

Extended checks also run the simulator in [Linux Chromium](../../sim-nxi/README.md#tests) and fly 30 normal and eight abnormal days with repeatable random conditions.

## Read the results

- **A failure** names the flight, the time and what was wrong: `FAIL cytz-circuit: ... at 944 s`, with `[monitor <key>]` when a monitor caught it, and `[monitor truth <figure>]` for the truth monitors. Fly that flight alone with `only=` and look at its pictures and timeline (`.build/flights/timeline/<flight>.tsv`: one line for each event a pilot would notice).
- **The behaviour diff** lists, flight by flight, alerts and phrases that came, went or moved, the director's modes and the short alerts (shown under 2 s, too short to read). A warning that moved later, a new caution in a normal flight, or a new short alert needs a reason before it merges. The truth table under it shows the worst error of each figure and which flights grew.
- **The random-conditions table** lists each run that was not as in calm air, most serious first, with the command that flies it again. Each is a panel bug, a test-pilot flaw, a day the aircraft could not fly, or an alert that day deserved: decide which, fix the first two, and mark the others so they stop counting. Until the test pilot's flaws listed in [Random conditions](../systems/simulator.md#random-conditions) are fixed, about a third of runs are the pilot's, not the panel's.
- **Coverage and traceability** say what was never tried. A safety file's untested block, or an alert no flight raises, is the next flight to write. The open list is [tests/coverage-targets.md](../../tests/coverage-targets.md).
- **A mutant that survives** is a change to the safety code that no check notices. Either a check is missing (write one that checks the documented rule), or the code does nothing (remove it), or the change is equivalent (mark it so).
- **A replay's diff** sets what the panel did then beside what it does now with the same sensors. A difference is a change in behaviour on real data: read it as a flight's diff.

## A test round

A round is a few hours of flying the simulator through situations, finding what a pilot would find wrong, fixing it, and showing it. Three rounds in December 2026 found and fixed over a hundred flaws this way. They worked like this.

1. **Start from what is known.** Merge `main`, run every layer, and read the open lists: the last round's pull request, [tests/coverage-targets.md](../../tests/coverage-targets.md), the mutation survivors, the last random flight results.
2. **Pick the areas.** Four or five, each with its own files where possible, so the people or agents working on them seldom edit the same code: for example departures, arrivals, en route, abnormal; or standards, upsets, procedures, the pages; or a home field, rough air, tooling, leftovers.
3. **Brief each area.** What to fly, what good looks like (quiet in normal flight, every alert explained, every TSO call where it belongs), the rules on this page, and what to hand back: each finding as what the pilot saw, the evidence, the cause and the fix; what was left and why; the best pictures; what the merge must take care of.
4. **Work on branches.** One branch and one worktree each. In WSL, lock the worktree (`git worktree lock`): Git for Windows cannot see `/home` paths and may prune them.
5. **Merge as each finishes.** Run every layer after each merge, not only at the end: in round three a pitot fix from one area broke a terrain flight from another, and a merge of `main` shifted two flights through the simulator's random stream. Tell the areas still working what changed, and have them merge before their last run.
6. **Read the behaviour diff of the whole round** against where it started, flight by flight. Look at every warning that moved later.
7. **Look at the pictures.** Every finding a pilot would see needs a picture of it fixed. Judge them as a pilot and as a designer: overlap, clutter, wording, colour.
8. **Write it down.** Decisions rows on each system's page for every behaviour change; this page for anything about testing; the pull request for the findings, the pictures and the open list.

## Lessons

- Flying whole trips finds what unit checks cannot: most of the flaws the rounds fixed lived between systems, around a change of phase, or on a page over the flight display.
- Rough air finds a different set: a smooth simulator hid most of the nuisance alerts.
- A home field finds a third: Billy Bishop's base leg points at downtown Toronto, and no flight elsewhere had a base leg at a city.
- Two areas fixing one rule differently costs more than either fix. Own each set of rules in one place (the alert table in `PanelAlerts.h` is one).
- Checks against references we did not write found what our own could not: the truth monitors found the horizon 8° wrong with an iced pitot and the altitude 137 ft wrong with a blocked static port, both unflagged; the TSO envelopes found the descent-rate caution silent at 1,340 fpm at 200 ft; the manual found the simulator climbing 20% too well and stopping in two-thirds of the distance.
- Rough air at scale is noisy until it is triaged: a first nightly-sized run had 31% of runs not as in calm air. Each class of deviation has its own fix, and only the panel's are panel bugs.
- The test harness has bugs too: a re-flown flight wrote into another's timeline, a helper asked for NAV before the leg existed so two flights never flew it, and a simulated session's log left the pod out. Check the tools when a result looks odd.
- Speed decides how much gets tested. At five minutes for the set, changes were tried against a few flights; at forty seconds, against all of them.

## What these tests cannot tell you

- The ESP32 itself: timing, memory, the SD card, the watchdog, brown-outs and the touch screen. The flights run the panel's code on a computer.
- The real sensors beyond what is recorded: the simulator's sensor numbers come from data sheets, recordings where there are any, and estimates, each marked in [Simulator](../systems/simulator.md).
- Real pilots: the simulated pilot answers every alert perfectly.
- Data errors: the obstacle file, the approach data and the airspace are checked against other sources, not by flying.

Close those gaps in order: replay recordings of the real hardware on the bench and in a car, then in the air with certified instruments primary and a safety pilot, and feed every recording back into the replay.
