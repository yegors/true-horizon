# What DO-178C asks: the objectives, in our own words

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

RTCA DO-178C, the software standard, is a list of objectives: things that must be shown true of the software and of how it was made. It has 71. How many apply depends on the software's level, which is set by what its failure could cause. [Readiness](readiness.md#the-bar) builds to level C. This page lists every objective in our own words, says which apply at levels C and D, names the free document each was taken from, and says what the project has against it today. It is row A-3 of [readiness](readiness.md#a-what-the-standards-ask).

The standard itself is sold and was not read, and no copy of it was used. Every row comes from the free documents under [Sources](#sources). The wording is ours, written from the short form of each objective that the FAA's own report quotes, so a row may miss a condition that only the full text carries. That is checked once, by reading, in readiness row A-5.

## The count

| Table of the standard | What it covers | Objectives | At level C | At level D | Started here | Nothing yet |
| --- | --- | --- | --- | --- | --- | --- |
| [A-1](#table-a-1-planning) | Planning | 7 | 7 | 2 | 4 | 3 |
| [A-2](#table-a-2-development) | Development | 7 | 7 | 4 | 3 | 4 |
| [A-3](#table-a-3-checking-the-requirements) | Checking the requirements | 7 | 6 | 3 | 1 | 5 |
| [A-4](#table-a-4-checking-the-design) | Checking the design | 13 | 9 | 1 | 0 | 9 |
| [A-5](#table-a-5-checking-the-code-and-the-build) | Checking the code and the build | 9 | 8 | 1 | 4 | 4 |
| [A-6](#table-a-6-testing) | Testing | 5 | 5 | 3 | 3 | 2 |
| [A-7](#table-a-7-checking-the-tests) | Checking the tests | 9 | 6 | 1 | 3 | 3 |
| [A-8](#table-a-8-configuration-management) | Configuration management | 6 | 6 | 6 | 6 | 0 |
| [A-9](#table-a-9-quality-assurance) | Quality assurance | 5 | 5 | 2 | 0 | 5 |
| [A-10](#table-a-10-liaison-with-the-authority) | Liaison with the authority | 3 | 3 | 3 | 0 | 3 |
| **All** | | **71** | **62** | **26** | **24** | **38** |

The last two columns count the level C rows only. **Started** means something in the repository answers part of the objective; no objective is met in full, because none is yet done under a plan, with its record kept. Level B has 69 and level A all 71.

The totals 62 and 26 match the figures commonly published. One free source disagrees: NASA's first paper on the subject gives level C as 63 ([NASA-13](#sources), where it sums up its first sorting of the objectives). The FAA's later and complete report, drawn by the same author, adds up to 62, and that is the figure used here. **Not verified** against the sold text.

**Independence** means the check is done by someone other than the person who made the thing checked. At level C it is asked of five objectives, all in quality assurance (table A-9); two of those apply at level D as well. The reviews and tests of tables A-3 to A-7 need independence only from level B up ([FAA-TC](#sources), section 3.4, figures 24 and 25).

## How to read the tables

- **ID** is ours: `SO-4.13` is row 13 of the standard's table A-4, so a row here can be matched to the standard's own table later. `SO` is for software objective, and keeps these apart from readiness rows such as A-3.
- **C** and **D** say whether the objective applies at that level.
- **Free source** gives the document, its figure or section, and after the semicolon the section of DO-178C that the document cites for the objective.
- **Today** is what the project has, and what is missing. A code such as B-2 is a [readiness](readiness.md) row.

Words the rows use:

| Word | Meaning |
| --- | --- |
| System requirements | What the whole instrument must do, written before any software. Some are given to the software |
| High-level requirements | What the software must do, seen from outside: here, the rules and thresholds on each [system's page](../systems/README.md) |
| Low-level requirements | The design detail under them, complete enough that code can be written from it with nothing else |
| Derived requirement | One that comes from a design choice and not from a requirement above it. The safety assessment must see each, because it may add a way to fail |
| Architecture | The software's parts, and the data and control that pass between them |
| Executable | The program as it runs on the panel. The standard's term is Executable Object Code |
| Target computer | The real processor and board, not a desktop |
| Parameter data file | A file the program reads that changes what it does without the program being rebuilt. The standard's term is Parameter Data Item File |
| Standards | Here, the project's own written rules for requirements, design and code |
| Transition criteria | The conditions for moving from one process to the next, such as "requirements reviewed" before design starts |
| Robust | Responds correctly to abnormal inputs and conditions |
| Partitioning | Keeping one part of the software from disturbing another, so that parts of different levels can share a processor |

## Table A-1: planning

All seven apply at level C, two at level D. AdaCore's booklet lists the same seven ([AdaCore](#sources), section 5.2.1).

| ID | What it asks | C | D | Free source | State | Today |
| --- | --- | --- | --- | --- | --- | --- |
| SO-1.1 | The activities of every process in the software's life are defined: development, and the processes beside it (verification, configuration management, quality assurance, liaison) | Yes | Yes | FAA-TC fig. A-5; 4.1.a | Started | [Contributing](../../CONTRIBUTING.md) says what a change must pass, and [readiness](readiness.md) lists the work. No software plan (B-13) |
| SO-1.2 | The life cycle is defined: how the processes relate, their order, how feedback flows back, and the transition criteria | Yes | No | FAA-TC fig. A-13; 4.1.b | Nothing | Nothing yet |
| SO-1.3 | The environment is chosen and defined: the methods and tools each process uses | Yes | No | FAA-TC fig. A-13; 4.1.c | Started | The panel's compiler and libraries are [pinned by version](../../firmware/panel/sketch.yaml), and the tools are [listed](../../tools/README.md). The desktop compiler is not pinned, and no plan names the methods |
| SO-1.4 | The special cases are addressed where they apply: software developed earlier, tools that need qualifying, alternative methods, and the others of the standard's section 12 | Yes | Yes | FAA-TC fig. A-5; 4.1.d | Started | [Software written by an AI](software.md) names ours: an AI as the tool that writes the code, code written before its requirements, and a [platform](software.md#the-platform) with no certification evidence. No plan settles them |
| SO-1.5 | Standards for requirements, design and code are defined, and fit the safety aims for the software | Yes | No | FAA-TC fig. A-13; 4.1.e. Robustness belongs in them: FAA-DT 4.5 | Started | [`.clang-format`](../../.clang-format), the style in [Contributing](../../CONTRIBUTING.md), and [the template](../systems/_template.md) every system's page follows. No written standard for requirements, design or code (B-4) |
| SO-1.6 | Plans are produced that comply with the standard's own sections on plans and on life cycle data | Yes | No | FAA-TC fig. A-13; 4.1.f | Nothing | Nothing yet (B-13) |
| SO-1.7 | The writing and revising of the plans is coordinated, so they agree with one another | Yes | No | FAA-TC fig. A-13; 4.1.g | Nothing | Nothing yet |

## Table A-2: development

All seven apply at level C, four at level D. Level D lost three of them in DO-178C: low-level requirements, their derived ones and the source code are no longer asked for there ([FAA-DT](#sources), section 2.7). AdaCore's booklet lists the same seven (section 5.2.2).

| ID | What it asks | C | D | Free source | State | Today |
| --- | --- | --- | --- | --- | --- | --- |
| SO-2.1 | High-level requirements are developed | Yes | Yes | FAA-TC fig. A-1; 5.1.1.a | Started | Each [system's page](../systems/README.md) states its rules and thresholds once. They have no identifiers (B-1) and were written beside the code, not before it |
| SO-2.2 | Derived high-level requirements are defined and given to the system processes, the safety assessment among them | Yes | Yes | FAA-TC fig. A-1; 5.1.1.b. The handing over is new in DO-178C: FAA-DT table A-2 | Nothing | Nothing yet: no rule is marked as derived, and no safety assessment exists to receive one (C-1) |
| SO-2.3 | The architecture is developed from the high-level requirements | Yes | Yes | FAA-TC fig. A-3; 5.2.1.a | Started | **How it works** on each system's page, the notes at the head of each header, and [cores and tasks](../design/performance.md#cores-and-tasks). No design description a reviewer could audit (B-3) |
| SO-2.4 | Low-level requirements are developed | Yes | No | FAA-TC fig. A-17; 5.2.1.a | Nothing | Nothing yet. The notes at the head of each header are the nearest thing (B-3) |
| SO-2.5 | Derived low-level requirements are defined and given to the system processes, the safety assessment among them | Yes | No | FAA-TC fig. A-17; 5.2.1.b | Nothing | Nothing yet |
| SO-2.6 | Source code is developed from the low-level requirements | Yes | No | FAA-TC fig. A-17; 5.3.1.a | Nothing | The code exists, but it was not developed from low-level requirements: it came first |
| SO-2.7 | The executable, and any parameter data files, are produced and loaded into the target computer | Yes | Yes | FAA-TC fig. A-3; 5.4.1.a. The data files are new in DO-178C: FAA-DT 5.4.1 | Started | The GitHub Actions workflow compiles both sketches, and the [card's files](../guides/the-sd-card.md#build-the-data) are built by scripts. Which card files are parameter data files is not decided. **Inferred:** the [aircraft profile](../systems/aircraft-profile.md) is one; terrain and navigation data fall under the data standard instead ([readiness F](readiness.md#f-data)) |

## Table A-3: checking the requirements

Reviews and analyses of the high-level requirements. Six apply at level C, three at level D. AdaCore's booklet leaves this table out, so it rests on the FAA's report alone.

| ID | What it asks | C | D | Free source | State | Today |
| --- | --- | --- | --- | --- | --- | --- |
| SO-3.1 | The high-level requirements comply with the system requirements: the software's functions are defined, the system's functional, performance and safety requirements are met by them, and each derived requirement is correctly defined with its reason | Yes | Yes | FAA-TC fig. A-2; 6.3.1.a | Nothing | Nothing yet: no system requirements are written to compare with |
| SO-3.2 | They are accurate and consistent: each is exact, unambiguous and detailed enough, and none conflicts with another | Yes | Yes | FAA-TC fig. A-2; 6.3.1.b | Nothing | Nothing yet: no review is on record (B-12). The FAA's report notes the standard does not define "accurate" |
| SO-3.3 | They are compatible with the target computer: no conflict with its hardware and software features, response times and inputs and outputs above all | No | No | FAA-TC fig. A-27; 6.3.1.c | Not asked | Levels A and B only |
| SO-3.4 | They are verifiable | Yes | No | FAA-TC fig. A-11; 6.3.1.d | Started | Each page's **Decisions** table names the check that would catch a regression. Not every rule has one, and no tool lists those without (B-2) |
| SO-3.5 | They conform to the requirements standard, and any deviation is justified | Yes | No | FAA-TC fig. A-11; 6.3.1.e | Nothing | Nothing yet: there is no requirements standard (B-4) |
| SO-3.6 | They are traceable to the system requirements: each system requirement given to software was developed into them | Yes | Yes | FAA-TC fig. A-2; 6.3.1.f | Nothing | Nothing yet |
| SO-3.7 | The algorithms are accurate, above all where they are discontinuous | Yes | No | FAA-TC fig. A-11; 6.3.1.g | Nothing | Nothing yet as a review of the requirements. The checks test the computed values instead ([attitude](../../tests/AhrsChecks.cpp), [magnetic variation](../../tests/MagChecks.cpp), [instruments](../../tests/InstrumentChecks.cpp)), which counts under table A-6 |

## Table A-4: checking the design

Reviews and analyses of the low-level requirements and the architecture. Nine apply at level C, one at level D. AdaCore's booklet lists the same thirteen (section 5.2.3).

| ID | What it asks | C | D | Free source | State | Today |
| --- | --- | --- | --- | --- | --- | --- |
| SO-4.1 | The low-level requirements comply with the high-level ones, and each derived one is correctly defined with the design reason for it | Yes | No | FAA-TC fig. A-19; 6.3.2.a | Nothing | Nothing yet: there are no low-level requirements to review (SO-2.4) |
| SO-4.2 | They are accurate and consistent | Yes | No | FAA-TC fig. A-19; 6.3.2.b | Nothing | Nothing yet |
| SO-4.3 | They are compatible with the target computer: its resources, response times and inputs and outputs | No | No | FAA-TC fig. A-27; 6.3.2.c | Not asked | Levels A and B only |
| SO-4.4 | They are verifiable | No | No | FAA-TC fig. A-27; 6.3.2.d | Not asked | Levels A and B only |
| SO-4.5 | They conform to the design standard, and any deviation is justified | Yes | No | FAA-TC fig. A-19; 6.3.2.e | Nothing | Nothing yet |
| SO-4.6 | They are traceable to the high-level requirements | Yes | No | FAA-TC fig. A-19; 6.3.2.f | Nothing | Nothing yet |
| SO-4.7 | The algorithms are accurate, above all where they are discontinuous | Yes | No | FAA-TC fig. A-19; 6.3.2.g | Nothing | Nothing yet |
| SO-4.8 | The architecture is compatible with the high-level requirements, above all the functions that protect the system's integrity | Yes | No | FAA-TC fig. A-20; 6.3.3.a | Nothing | Nothing yet |
| SO-4.9 | The architecture is consistent: its parts relate correctly through data and control, and a part is protected from a part of a lower level that feeds it | Yes | No | FAA-TC fig. A-20; 6.3.3.b. The protection is new in DO-178C: FAA-DT 6.3.3 | Nothing | Nothing yet |
| SO-4.10 | The architecture is compatible with the target computer: start-up, things that happen out of step, synchronisation and interrupts | No | No | FAA-TC fig. A-27; 6.3.3.c | Not asked | Levels A and B only. The multi-core rule asks much the same of two cores at level C ([the platform](software.md#the-platform)) |
| SO-4.11 | The architecture is verifiable: for example, no recursion without a bound | No | No | FAA-TC fig. A-27; 6.3.3.d | Not asked | Levels A and B only |
| SO-4.12 | The architecture conforms to the design standard, and any deviation is justified | Yes | No | FAA-TC fig. A-20; 6.3.3.e | Nothing | Nothing yet |
| SO-4.13 | Partitioning holds: one part cannot breach another | Yes | Yes | FAA-TC fig. A-3; 6.3.3.f | Nothing | Nothing yet, and nothing to confirm while no partitioning is claimed: the panel's firmware is one program at one level. **Inferred:** the objective has work only when the design relies on partitioning |

## Table A-5: checking the code and the build

Reviews and analyses of the source code, of what the build produced, and of the parameter data files. Eight apply at level C, one at level D. The last two are new in DO-178C ([FAA-DT](#sources), table A-5). AdaCore's booklet lists the same nine (section 5.2.4).

| ID | What it asks | C | D | Free source | State | Today |
| --- | --- | --- | --- | --- | --- | --- |
| SO-5.1 | The source code complies with the low-level requirements: it is accurate and complete against them, and no code does something undocumented | Yes | No | FAA-TC fig. A-22; 6.3.4.a | Nothing | Nothing yet: there are no low-level requirements to compare with |
| SO-5.2 | It complies with the architecture: its data flow and control flow match | Yes | No | FAA-TC fig. A-22; 6.3.4.b | Nothing | Nothing yet |
| SO-5.3 | It is verifiable: nothing in it that cannot be checked, and no need to alter it to test it | No | No | FAA-TC fig. A-27; 6.3.4.c | Not asked | Levels A and B only |
| SO-5.4 | It conforms to the code standard, and any deviation is justified | Yes | No | FAA-TC fig. A-23; 6.3.4.d | Started | [`.clang-format`](../../.clang-format) and `-Wall` in the [desktop checks](../../tests/run.sh). The format is not checked, and there is no written standard to conform to (B-4) |
| SO-5.5 | It is traceable to the low-level requirements | Yes | No | FAA-TC fig. A-22; 6.3.4.e | Nothing | Nothing yet |
| SO-5.6 | It is accurate and consistent: stack and memory use, arithmetic overflow and resolution, floating point, contention for resources, worst-case timing, exceptions, variables never set or never used, and data spoiled by a task or an interrupt | Yes | No | FAA-TC fig. A-23; 6.3.4.f. The effect of the compiler, linker and hardware on worst-case timing, and floating point, are new in DO-178C: FAA-DT 6.3.4 | Started | Frame times and memory [measured as examples](../design/performance.md), and the rules for cores and tasks. No memory or undefined-behaviour checkers (B-7), no static analyser (B-4), no stack or timing limits held (B-8) |
| SO-5.7 | What the build produced is complete and correct: for example no compiler warning left unexamined, no wrong hardware address, no memory overlap, no missing part | Yes | No | FAA-TC fig. A-21; 6.3.5.a. Compiler warnings are new in DO-178C: FAA-DT 6.3.5 | Started | The GitHub Actions workflow builds both sketches. The firmware build's warnings are not examined, and its memory map is not reviewed |
| SO-5.8 | Each parameter data file is correct and complete: it has the structure the high-level requirements define and nothing beyond it, and every value in it is right and agrees with the others | Yes | Yes | FAA-TC fig. A-3; 6.6.a | Started | The panel checks each store when it loads it and [reports what it found](../guides/the-sd-card.md#check-what-the-panel-found). No numbered requirement defines a file's structure, and which files count is not decided (SO-2.7) |
| SO-5.9 | The checking of each parameter data file is complete: every element in it was covered | Yes | No | FAA-TC fig. A-24; 6.6.b | Nothing | Nothing yet |

## Table A-6: testing

Tests of the executable. All five apply at level C, three at level D. AdaCore's booklet lists the same five (section 5.2.5).

| ID | What it asks | C | D | Free source | State | Today |
| --- | --- | --- | --- | --- | --- | --- |
| SO-6.1 | The executable complies with the high-level requirements | Yes | Yes | FAA-TC fig. A-3; 6.4.a | Started | The [desktop checks](../../tests/run.sh) and the [flights flown end to end](../systems/simulator.md#flown-end-to-end) test the rules. They test a desktop build, not the panel's executable (B-9), and are not organised by requirement (B-2) |
| SO-6.2 | The executable is robust with the high-level requirements | Yes | Yes | FAA-TC fig. A-3; 6.4.b. A robustness test needs a requirement that states the right response to the bad input: FAA-DT 6.4.2 | Started | [Sensor faults](../systems/simulator.md#faults) are flown in the simulator. Most parsers have no limit, corruption or cut-short tests (B-6) |
| SO-6.3 | The executable complies with the low-level requirements | Yes | No | FAA-TC fig. A-25; 6.4.c | Nothing | Nothing yet: the module checks in `tests/` trace to no low-level requirement |
| SO-6.4 | The executable is robust with the low-level requirements | Yes | No | FAA-TC fig. A-25; 6.4.d | Nothing | Nothing yet |
| SO-6.5 | The executable is compatible with the target computer | Yes | Yes | FAA-TC fig. A-3; 6.4.e | Started | The simulator [runs on the panel](../systems/simulator.md#on-the-panel), and [repeated starts are measured](../../tools/Bench-Boots.ps1). The checks themselves do not run there (B-9), and no time or memory limit is held (B-8) |

The standard gives credit for a test only when it is run against a requirement, high-level or low-level ([FAA-TC](#sources), figures A-3 and A-25).

## Table A-7: checking the tests

The standard's name for this table is "verification of verification": showing that the tests themselves are right and reach far enough. Six apply at level C, one at level D. AdaCore's booklet lists the same nine (section 5.2.6).

| ID | What it asks | C | D | Free source | State | Today |
| --- | --- | --- | --- | --- | --- | --- |
| SO-7.1 | The test procedures are correct: each test case, with its expected result, was turned into a procedure correctly | Yes | No | FAA-TC fig. A-14; 6.4.5.b | Nothing | Nothing yet: no review of the tests is on record |
| SO-7.2 | The test results are correct, and every difference between an actual and an expected result is explained | Yes | No | FAA-TC fig. A-14; 6.4.5.c | Started | Contributors run the checks locally. The repository does not enforce a passing run on each change. Results are not kept for each release |
| SO-7.3 | The tests cover the high-level requirements | Yes | Yes | FAA-TC fig. A-6; 6.4.4.a | Started | Each page's **Decisions** table names its check, in prose. No tool lists the rules with no test (B-2) |
| SO-7.4 | The tests cover the low-level requirements | Yes | No | FAA-TC fig. A-14; 6.4.4.b | Nothing | Nothing yet |
| SO-7.5 | Every condition in every decision of the code is shown to matter on its own | No | No | FAA-TC fig. A-37; 6.4.4.c | Not asked | Level A only |
| SO-7.6 | Every decision in the code is taken both ways by the tests | No | No | FAA-TC fig. A-31; 6.4.4.c | Not asked | Levels A and B only |
| SO-7.7 | Every statement of the code is run by the tests | Yes | No | FAA-TC fig. A-14; 6.4.4.c. Only tests that trace to a requirement count, and each line not run must be settled as a missing test, a missing requirement, dead code or code switched off on purpose: FAA-DT 6.4.4 | Started | [Line coverage measured](software.md#what-the-project-has) on request: 90.6 % of the lines in the files the checks compile, in one run. Ten firmware files are never compiled by the checks, lines are counted and not statements, and the lines not run are not settled (B-5) |
| SO-7.8 | The tests exercise the links between the parts: the data and the control that pass between them | Yes | No | FAA-TC fig. A-14; 6.4.4.d | Nothing | Nothing yet as an analysis. The end-to-end flights run the parts together, but nothing shows which links they exercise |
| SO-7.9 | Code the compiler adds that cannot be traced to the source is checked | No | No | FAA-TC fig. A-37; 6.4.4.c. New in DO-178C: FAA-DT table A-7 | Not asked | Level A only |

## Table A-8: configuration management

Knowing exactly what each version is made of. All six apply at every level from D up. What changes with the level is how strictly each document is controlled: at level C the index of the build environment moves to the stricter of the standard's two control categories ([FAA-TC](#sources), figure A-15). AdaCore's booklet leaves this table out.

| ID | What it asks | C | D | Free source | State | Today |
| --- | --- | --- | --- | --- | --- | --- |
| SO-8.1 | Each item, and each version of it, is labelled without ambiguity | Yes | Yes | FAA-TC fig. A-7; 7.1.a | Started | One Git repository holds everything, and every build names its [version and commit](../guides/releases.md). Parts and data files have no numbers (D-8) |
| SO-8.2 | Baselines are defined, with traceability between them | Yes | Yes | FAA-TC fig. A-7; 7.1.b | Started | Git history. No release is tagged, so there is no baseline yet |
| SO-8.3 | Problem reporting, change control, change review and status accounting are in place | Yes | Yes | FAA-TC fig. A-7; 7.1.c to 7.1.f | Started | Pull requests on GitHub with contributor-reported checks. No list of known problems by version (B-11) and no review on record (B-12) |
| SO-8.4 | Archive, retrieval and release are in place | Yes | Yes | FAA-TC fig. A-7; 7.1.g | Started | The steps to [cut a release](../guides/releases.md#cut-a-release) are written. None has been cut, and the only archive is the repository |
| SO-8.5 | Loading is controlled: the executable and any parameter data files go into the equipment with safeguards | Yes | Yes | FAA-TC fig. A-7; 7.1.h | Started | The loaded version [shows on the panel](../guides/releases.md#where-to-read-it) and in every blackbox session, and each store is checked when loaded. The panel does not check its own program at start-up (C-7) |
| SO-8.6 | The environment is controlled: the tools that produce the software are identified, controlled and retrievable | Yes | Yes | FAA-TC fig. A-7; 7.1.j as printed there, though FAA-DT 7.1 says the section's objectives run from a to i. The letter is **not verified** | Started | The panel's platform and libraries are [pinned by version](../../firmware/panel/sketch.yaml), and the build recipe is in the workflow for True Horizon. The desktop compiler and the Python tools are not pinned, and a build is not shown to repeat byte for byte (B-10) |

## Table A-9: quality assurance

Someone checking that the process was followed. All five apply at level C and two at level D, and every one of them must be done **with independence**: by someone who did not do the work being checked. The FAA's report writes "Independent" on each of the five. Two of the five are new in DO-178C: the first, and the third, which was split from the second ([FAA-DT](#sources), table A-9). AdaCore's booklet leaves this table out.

| ID | What it asks | C | D | Free source | State | Today |
| --- | --- | --- | --- | --- | --- | --- |
| SO-9.1 | Assurance that the plans and standards are developed, and reviewed for compliance with the standard and for consistency with one another | Yes, with independence | No | FAA-TC fig. A-16; 8.1.a | Nothing | Nothing yet |
| SO-9.2 | Assurance that the processes comply with the approved plans | Yes, with independence | Yes, with independence | FAA-TC fig. A-8; 8.1.b | Nothing | Nothing yet: there are no approved plans to comply with |
| SO-9.3 | Assurance that the processes comply with the approved standards | Yes, with independence | No | FAA-TC fig. A-16; 8.1.b | Nothing | Nothing yet |
| SO-9.4 | Assurance that the transition criteria are satisfied | Yes, with independence | No | FAA-TC fig. A-16; 8.1.c | Nothing | Nothing yet |
| SO-9.5 | Assurance that the conformity review is done: the review before a release that finds the work complete and its records in order. It includes showing that the executable and any parameter data files can be built again from the archived source | Yes, with independence | Yes, with independence | FAA-TC fig. A-8; 8.1.d. Rebuilding from the archive: FAA-DT 8.3 | Nothing | Nothing yet. The steps to [cut a release](../guides/releases.md#cut-a-release) are a start on what such a review checks |

## Table A-10: liaison with the authority

All three apply at every level from D up. When the FAA chooses not to be involved, it counts them as met once the documents of this table exist ([AC 20-115D](#sources), paragraph 6.a). AdaCore's booklet leaves this table out.

| ID | What it asks | C | D | Free source | State | Today |
| --- | --- | --- | --- | --- | --- | --- |
| SO-10.1 | Communication and understanding between the applicant and the authority are established | Yes | Yes | FAA-TC fig. A-9; 9.a | Nothing | Nothing yet: there is no application ([the checklist](checklist.md)) |
| SO-10.2 | The way of showing compliance is proposed, and the authority agrees to the plan that states it, the Plan for Software Aspects of Certification | Yes | Yes | FAA-TC fig. A-9; 9.b | Nothing | Nothing yet. The plan is B-13 |
| SO-10.3 | The evidence of compliance is provided: the summary of what was done and the index of what each release contains | Yes | Yes | FAA-TC fig. A-9; 9.c | Nothing | Nothing yet (B-13) |

## What the list shows

- **The gap is the middle of the design, not the tests.** Of the 38 level C rows with nothing, 17 wait on one thing: low-level requirements and a design description (B-3). Three are in table A-2, eight in A-4 and three in A-5, and three more test against them (SO-6.3, SO-6.4 and SO-7.4). The checks that exist cannot count for those rows until then.
- **Requirements before everything.** Tests earn credit only against a requirement. Numbering the rules (B-1) and tracing them (B-2) turn the checks that exist into evidence for SO-6.1, SO-6.2, SO-7.3 and, through them, SO-7.7.
- **System requirements are missing above the software.** SO-3.1 and SO-3.6 compare the software's rules with the instrument's. Nothing states what the instrument as a whole must do; the hazard assessment (C-1) is where that starts.
- **Independence is narrower than this track assumed.** At level C it is asked of quality assurance only: five checks on the process, by someone who did not do the work. **Inferred:** a named person who audits the plans, the records and each release would answer it; the reviews of requirements, design and code may be done by their author's side until level B.
- **Configuration management is the nearest to met.** All six rows have something, because the work lives in Git and every build names itself.
- **Nothing is met.** Every started row lacks the same three things: a plan that says how it is done, a record that it was done, and someone independent who looked.

## What the free sources do not give

Each of these stays open until the sold text is read once (A-5).

| Not known | Why it matters |
| --- | --- |
| The full wording of each objective. The rows are written from the short form the FAA's report quotes, with the fragment of the full text it adds | A row may miss a condition |
| The activities the standard lists for each objective. DO-178C added them to its tables, and the FAA's reviewer checks them ([FAA-DT](#sources), tables A-1 to A-10). The FAA's report leaves them out on purpose, and AdaCore's booklet gives their section numbers for some tables only | **Not verified.** The plan (B-13) must name an activity for each objective, and ask the authority when ours differs |
| The document each objective must produce, and how strictly each is controlled at level C | Shapes B-13's index. The FAA's report names the document beside each objective in its figures, and that is where to start |
| The section letter for SO-8.6 | The two free sources differ |
| Why NASA's first paper counts 63 at level C | A row may be missing here, or the paper's count was provisional. The FAA's complete report gives 62 |
| Which objectives need independence at levels A and B, row by row | Not needed for level C. The FAA's report lists them (sections 3.4 and 3.5) |
| Whether the standard's supplement on object-oriented code (DO-332) applies to the panel's C++, and what it adds. AdaCore's booklet shows it adding two objectives to table A-7, on type consistency and on dynamic memory | **Not verified.** The firmware is C++ and takes memory at run time, so it may. It is an [open question](log.md#open-questions) |

## Sources

All free, all opened on 10 December 2026. None is the standard, and none was copied: each row is our own wording.

| Key | Document | What it gave |
| --- | --- | --- |
| FAA-TC | [DOT/FAA/TC-17/67](https://www.faa.gov/sites/faa.gov/files/aircraft/air_cert/design_approvals/air_software/TC-17-67.pdf), *Explicate '78: Assurance Case Applicability to Digital Systems*, C. M. Holloway and P. J. Graydon, NASA Langley for the FAA, January 2018 | The main source. Appendix A draws the reasoning of DO-178C level by level in figures A-1 to A-38. Each figure quotes the objectives it uses, with the table row and section of the standard, and says which level first asks for each and which need independence. All 71 appear |
| FAA-DT | The FAA's [DO-178B/C differences tool](https://www.faa.gov/sites/faa.gov/files/aircraft/air_cert/design_approvals/air_software/differences_tool.pdf), revision 010, March 2014 | The title of every section and table, what DO-178C added to each, and what the FAA's reviewer checks. It does not list the objectives one by one |
| AC 20-115D | [FAA Advisory Circular 20-115D](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-115D.pdf), July 2017 | That the FAA accepts DO-178C, that every objective of the assigned level must be met, and how liaison is counted |
| Order 8110.49A | [FAA Order 8110.49A](https://www.faa.gov/documentLibrary/media/Order/FAA_Order_8110.49A.pdf), March 2018 | How the FAA decides how closely to review a project. It names no objective |
| NASA-13 | [Making the implicit explicit](https://ntrs.nasa.gov/api/citations/20140002745/downloads/20140002745.pdf), C. M. Holloway, NASA, 2013 | The first paper of the same work: the counts by level, and the level D objectives in prose |
| NASA-15 | [Explicate '78](https://ntrs.nasa.gov/citations/20150009473), C. M. Holloway, NASA, 2015 | A short account of the same work. Its diagrams are those of FAA-TC |
| AdaCore | AdaCore's free booklet, [AdaCore Technologies for Airborne Software](https://learn-latest.adacore.com/pdf_books/booklets/adacore-technologies-for-airborne-software.pdf), version 2.1, 2025. A company's document, not an authority's | A second listing of tables A-1, A-2 and A-4 to A-7, used as a cross-check. It agrees with FAA-TC on every row of those six tables |

Tables A-3, A-8, A-9 and A-10 rest on FAA-TC alone, with FAA-DT confirming their titles and what changed in them.
