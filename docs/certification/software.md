# Software written by an AI

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

Nearly all of True Horizon's code was written by an AI coding assistant, directed by a person. This page says what the rules make of that, what each software level asks, and what the project has against it. Researched in December 2026. **Inferred** marks a reading, **not verified** a claim with no primary source behind it yet. The standards themselves (RTCA DO-178C and DO-330) are sold, not published, and were not read: what is said of them comes from the authorities' documents and others' summaries.

## What the rules say about who writes the code

**Nothing.** No rule of the FAA, EASA or Transport Canada that was found says who or what may write airborne software. The software standard, DO-178C, is a list of objectives about evidence: requirements, a trace from each requirement to the code and to a test, reviews, tests, a record of every version and every problem. It does not ask who typed the code, and it never has: compilers and code generators have written certified software for decades.

Two different things are called "AI in aviation", and only one is ours:

| | AI inside the product | AI as a tool that writes the product |
| --- | --- | --- |
| What it is | A trained model flying, seeing or deciding at run time | A person's assistant that writes code, tests and documents |
| The worry | Its behaviour cannot be fully specified or tested | Its output may be wrong |
| The work under way | SAE G-34 and EUROCAE WG-114's standard for machine learning; EASA's proposed rules of November 2025 | The tool rules that already exist |
| True Horizon | **None.** The panel runs ordinary C++ that does the same thing every time | All of it |

For tools, the existing rule (DO-330, recognised by the FAA's AC 20-115D) is about trust in the output. A tool whose output goes into the aircraft needs qualifying only if that output is not checked. A compiler is not qualified: its output is tested. The same holds for an AI that writes code which is then reviewed and tested like anyone's.

What the authorities have said so far:

- **EASA, to ICAO in September 2026:** for AI-based tools, "tools whose outputs are fully and independently verified may not require qualification"; a tool whose unverified output is relied on for safety does.
- **EASA's proposed guidance (concept paper, proposed issue 3, June 2026):** covers "AI-based development and verification tools used to develop approved products" for the first time, and would limit large general-purpose models used as tools to the lowest software level, D. It is a proposal that was open to comment until August 2026, not a rule. **Not verified:** exactly which uses of a tool that limit covers; it reads as aimed at tools whose output is trusted, and it needs a close reading when the final text is out.
- **The FAA's roadmap for AI safety assurance (2024):** mainly about AI in the aircraft. It announced a policy asking applicants who use AI in their systems "or in the development of documents" to say so early. **Not verified:** whether that policy was issued.

So the direction is plain: say that an AI was used, and show that everything it wrote was checked by something other than itself. That is what DO-178C already asks of a human.

## What each level asks

DO-178C sets the effort by what the software's failure could cause.

| Level | When | Objectives | In plain terms |
| --- | --- | --- | --- |
| E | No effect on safety | 0 | Nothing |
| D | Minor | 26 | Plans. Written requirements for what the software does. A test for every requirement, and a trace from one to the other. Every version identified and reproducible. Every problem recorded. Someone checking the process was followed. A summary for the authority. The code itself is not examined. |
| C | Major | 62 | Level D, and: a written design under the requirements; tests of the design, not only of the requirements; proof that the tests run **every statement** of the code; reviews of the requirements, design and code against written standards; tests of bad input; the process checked at more points, by someone who did not do the work. |
| B | Hazardous | 69 | Level C with every decision in the code tested both ways, and many of the reviews and tests done by someone other than the author |
| A | Catastrophic | 71 | Level B with every condition in every decision shown to matter |

The counts for levels C and D are confirmed by [our own list of the objectives](objectives.md), written from the FAA's free documents. RTCA's text itself was not read. One certification consultant puts level D at about 15 % more work than good commercial software and level C at about 35 % more than D. Vendors quote $25 to $100 a line for the evidence alone, in a world where people write it by hand.

Which level each stage needs:

| Stage | What is asked of the software |
| --- | --- |
| 0 and 1 | Nothing by law |
| 2, NORSEE | Whatever standard the maker proposes and the FAA accepts. The policy names none. **Inferred:** proposing ASTM F3153, verification by testing the whole system, with the habits of level D |
| 3, approved installation | For a single piston aeroplane, level C for anything whose failure is worse than minor in a primary system, or the system-level verification the FAA accepts in its place ([the table](routes.md#what-changes-from-stage-2)). Never A or B |
| 4, TSO | The level each TSO's standard sets, by DO-178C |

## What the project has

In brief. [The list of objectives](objectives.md) has the same answer row by row, for all 62 that level C asks.

| DO-178C asks for | Here | Gap |
| --- | --- | --- |
| Requirements | Each [system's page](../systems/README.md) states its rules and thresholds, written once. [Alerting](../systems/alerting.md)'s table is held to the code by the checks: an alert in the code and missing from the page fails them | Three of the sixteen systems' rules are [numbered](requirements.md); the rest are not. All were written beside the code, not before it |
| What the whole instrument must do, written above the software | Nothing | The software's rules are checked against these, and each derived rule goes to the safety assessment. Neither exists |
| A test for every requirement | Each page's **Decisions** table names the check that would catch a regression. About 18,000 lines of desktop checks against 34,000 of hand-written panel code, with [the simulator's flights](../systems/simulator.md#flown-end-to-end) flown end to end through the real sensor path | For the three numbered systems a tool traces each rule to its tests, and [lists the rules not yet proven](requirements-open.md): under half of them, when first counted. For the other thirteen the trace is still by name in prose |
| A written design under the requirements (level C) | **How it works** on each system's page, and the notes at the head of each header | No design a reviewer could audit, and no low-level requirements. 17 of the 62 objectives wait on this one thing ([what the list shows](objectives.md#what-the-list-shows)) |
| Tests of bad input | Sensor faults flown in the simulator; every frame of every flight watched for a number gone wrong, an alert that flickers, a warning on the ground | Not organised by requirement |
| Every statement run (level C) | Measured by `bash tests/run.sh --coverage`: the desktop checks run 90.6 % of the code lines (15,750 of 17,385) in the 57 hand-written files of the panel's firmware they compile. An example from one run, on 10 December 2026. A function no check calls counts as lines not run. The least run: `TerrainPack.h` 0 %, `AirspaceMap.h` 66 %, `VisualApproach.h` 82 %, `Blackbox.h` 83 %, `PhoneLink.h` 85 % | The lines not run. Ten files the checks never compile have no figure: the sketch itself, the card and USB code, and the sensor and radio drivers, about 3,800 lines of text. Nor has the pod's firmware. Lines are counted, not statements, and on a desktop build, not the panel's |
| Identified versions | Every build of the panel and the pod names its [version and commit](../guides/releases.md): on the panel, in the start-up report and in each blackbox session. Git history; the data builders are scripted and reproducible; generated files name their tool | No tagged release yet. A build names its commit only when it was stamped; one that was not says `unknown` |
| Problem records | The blackbox records every session and every crash, with the last lines before it | No list of known problems by version |
| Reviews of the requirements, design and code (level C) | Local checks and a manual repository workflow | No record of who reviewed what, and no written standards to review against |
| Someone independent checking that the process was followed: the one place level C asks for independence | Nothing | No one is named. The author and the reviewer are often the same AI |
| Files the program reads that change what it does | The panel checks each store when it loads it | Which files count is not decided, and no requirement defines a file's structure |
| Plans and a summary for the authority | [This track](README.md) | None written |
| No AI at run time | True of the panel and the pod | Keep it so, or keep any learned function in a separate box ([the backlog](../systems/README.md#backlog) already puts a camera on a companion computer) |

## What an AI changes, and what it does not

**It makes the evidence cheap.** The cost of certified software is mostly documents and tests, not code: the cost figures above are for people writing requirements, traces and test procedures by hand. That is the work an AI does fastest, and the work this project already produces as a habit.

**It does not make the evidence true.** Three things stay as they were:

- **Someone must understand it.** The applicant signs that the product meets its requirements, and the authority asks questions of a person. "The AI wrote it" answers none of them.
- **Independence.** Level C asks for it in one place: [quality assurance](objectives.md#table-a-9-quality-assurance), five checks that the plans were followed, done by someone who did not do the work. Reviews by someone other than the author start at level B. **Inferred:** an authority will not count a model checking its own output, and may not count a second model. A named person's check, on the record, will count. Tests count whoever wrote the code, which is why the weight here is on tests.
- **Requirements first.** DO-178C expects requirements to drive the code. Writing them afterwards from code that exists is allowed for software developed earlier, and looked at closely. **Inferred:** the sooner each system's rules get numbers and each test names the rule it proves, the less there is to reconstruct.

## The platform

| Part | The rule | For True Horizon |
| --- | --- | --- |
| The microcontroller (ESP32-P4, ESP32-S3) | AC 20-152A's objectives for bought-in chips apply at hardware levels A to C, not D. A chip with several cores, graphics or networking counts as complex. The maker needs a process for choosing parts and following their errata and changes | Nothing at stage 2. At stage 3, an errata and change watch on Espressif's parts. Espressif commits to supply the ESP32-S3 to 2033 and the ESP32-P4 to 2037 |
| Two cores | The multi-core guidance (AC 20-193) "does not apply when the IDALs are all Level D or E" | Nothing at stage 2. At level C it applies: either show the cores do not disturb each other, or run the instrument on one |
| FreeRTOS and Espressif's libraries | No certification evidence exists for either. SAFERTOS is a certifiable relative of FreeRTOS, sold with its evidence | At level D the code is not examined, so they are tested as part of the whole. At level C they are the largest gap in the software: replace them, or test them to the standard |
| The compiler | Not qualified as a rule: its output is tested | Fix the compiler version for each release |
| The link to the pod | [Radio](routes.md#what-applies-at-every-stage-past-1) | A wire at stage 3 |

## Habits to start now

Each costs little today and is expensive to reconstruct later. They are rows of the [checklist](checklist.md).

1. **Number the rules.** Give each rule on a system's page an identifier, and have the check that proves it name that identifier. A tool then lists the rules with no check.
2. **Name every build.** A version number, a tagged release, and the version on the panel's start-up report and in the blackbox. Started: [every build names itself](../guides/releases.md). No release is tagged yet.
3. **Measure coverage.** Build the desktop checks with coverage and publish the figure. It is not needed until level C, and it shows where the tests are thin now. Started: `bash tests/run.sh --coverage` prints it, and [the first figure](#what-the-project-has) is in the table above.
4. **Record reviews.** Each change that touches what the pilot sees is read by a named person, and the pull request says so.
5. **Keep a list of known problems** against each version.
6. **Say how the AI is used,** in one page: what it writes, what checks its work, and who answers for it. The authorities will ask.

## Sources

- [EASA's paper to ICAO on its approach to AI, September 2026](https://www.icao.int/sites/default/files/APAC/Meetings/2026/2026%20DGCA61/Agenda%20Item03-Aviation%20Safety/61-DP-03-06_EASA_EASA-APPROACH-TO-ARTIFICIAL-INTELLIGENCE-IN-AVIATION.pdf); [EASA's concept paper, proposed issue 3](https://www.easa.europa.eu/sites/default/files/dfu/easa_concept_paper_guidance_for_artificial_intelligence_applications_proposed_issue_03.pdf); [EASA's first regulatory proposal on AI, November 2025](https://www.easa.europa.eu/en/newsroom-and-events/news/easas-first-regulatory-proposal-artificial-intelligence-aviation-now-open); [EUROCAE WG-114](https://www.eurocae.net/working-group/wg-114); [a report of the FAA's AI roadmap](https://www.urbanairmobilitynews.com/emerging-regulations/faas-initial-roadmap-for-ai-safety-assurance-opens-door-to-collaboration-on-autonomy/)
- [AC 20-115D](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-115D.pdf); summaries of DO-178C's levels: [Wikipedia](https://en.wikipedia.org/wiki/DO-178C), [Rapita](https://www.rapitasystems.com/do178c-testing), [Hilderman on the cost of levels D and C](https://www.militaryaerospace.com/commercial-aerospace/article/14229623/do-178-and-do-254-compliance-for-unmanned-aircraft-avionics-neednt-be-expensive-with-gap-analysis-reuse); tool qualification: [LDRA](https://ldra.com/do-330/), [Rapita](https://rapitasystems.com/do-330); cost per line: [a vendor's paper](https://www.blackduck.com/content/dam/black-duck/en-us/whitepapers/coverity-risk-mitigation-for-do178c.pdf)
- Hardware: [AMC 20-152A](https://patmos-eng.com/wp-content/uploads/2020/08/AMC20-152A.pdf), which the FAA's [AC 20-152A](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-152A.pdf) matches; [AC 20-193](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-193.pdf); [SAFERTOS](https://www.highintegritysystems.com/wp-content/uploads/2026/06/SAFERTOS-for-DO-178C-datasheet-1.pdf); [Espressif's longevity commitment](https://www.espressif.com/en/products/longevity-commitment)
