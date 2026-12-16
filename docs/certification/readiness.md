# Readiness: our own work

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

The first objective of the [certification track](README.md): everything that is ours to do, done so well that an outside test or review finds nothing. No laboratory, delegate or authority appears on this page. They come afterwards, in [the checklist](checklist.md), to confirm what is already true.

## The bar

These are design targets. Meeting them does not guarantee approval as non-required safety enhancing equipment (NORSEE) or for installation. People remain responsible for checking evidence generated with artificial intelligence (AI).

| Area | Built to | Why this one |
| --- | --- | --- |
| Software | The objectives of DO-178C level C | The most a single piston aeroplane ever needs ([the table](routes.md#what-changes-from-stage-2)) |
| Safety | A hazard assessment by AC 23.1309-1E, with misleading attitude treated as catastrophic | It is, in cloud. A design that survives this assessment survives NORSEE's |
| Hardware | The DO-160G tests for a cockpit unit and for an outside unit | What a laboratory will run |
| Data | The process of DO-200B | What a letter of acceptance asks |
| Production and paper | The 15 elements of 14 CFR 21.137 | They cover NORSEE's 14 |

## How a row is scored

As in [the checklist](checklist.md#how-a-row-is-scored): **Done**, **Partial** (half) or **Open**, by weight. Here a row is **Done** only when its *Done when* is met and linked, and wherever it can be, *Done when* is something the desktop checks enforce, so it cannot quietly stop being true.

## The standards, from free sources

The standards are sold because the bodies that write them, RTCA and ASTM, are private non-profits that pay for the work from sales. The FAA accepts them without owning them. This track buys none and uses no unlicensed copy. What each one asks is set out in free, official documents, and our own work is built from those. Every link below was opened on 10 December 2026.

| Sold standard | What it covers | Free sources that carry what it asks |
| --- | --- | --- |
| RTCA DO-178C | Software | The FAA's [differences tool](https://www.faa.gov/sites/faa.gov/files/aircraft/air_cert/design_approvals/air_software/differences_tool.pdf) (2014): every section of DO-178C by number and title, its ten tables of objectives, what each section asks and what the FAA's reviewer checks. [AC 20-115D](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-115D.pdf): how the FAA accepts it. [Order 8110.49A](https://www.faa.gov/documentLibrary/media/Order/FAA_Order_8110.49A.pdf): how the FAA reviews software. The FAA's report [DOT/FAA/TC-17/67](https://www.faa.gov/sites/faa.gov/files/aircraft/air_cert/design_approvals/air_software/TC-17-67.pdf) (2018): every objective in short form, with its table, its section, the level that first asks for it and whether it needs independence; the main source of [our list](objectives.md). NASA's [Making the implicit explicit](https://ntrs.nasa.gov/api/citations/20140002745/downloads/20140002745.pdf) and [Explicate '78](https://ntrs.nasa.gov/citations/20150009473): the earlier papers of the same work. AdaCore's free [booklet on DO-178C](https://www.adacore.com/books/do-178c-tech): a second listing of six of the ten tables, used as a cross-check. For how each activity is done well, NASA's free [software engineering handbook](https://swehb.nasa.gov/) |
| RTCA DO-160G | Environmental tests | [AC 21-16G](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_21-16G.pdf): how the FAA accepts it, and what changed section by section. The U.S. military's free test methods of the same kinds: [MIL-STD-810](https://quicksearch.dla.mil/qsDocDetails.aspx?ident_number=35978) for temperature, altitude, humidity, vibration and shock, and [MIL-STD-461](https://quicksearch.dla.mil/qsDocDetails.aspx?ident_number=35789) for radio emissions and immunity. Their levels are not DO-160G's levels |
| ASTM F3153, F3061, F3230, F3309 | Verifying a whole system, and its safety assessment | The scope of each on [ASTM's own page](https://store.astm.org/f3153-22.html). [AC 23.1309-1E](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_23_1309-1E.pdf): the safety assessment and the software levels for small aeroplanes. [AC 20-174](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-174.pdf) on developing aircraft systems. [MIL-STD-882](https://quicksearch.dla.mil/qsDocDetails.aspx?ident_number=36027), the free standard for system safety. The FAA's policy on F3153, in [the routes](routes.md) |
| RTCA DO-200B | Data | [AC 20-153B](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-153B.pdf) |
| RTCA DO-254 | Electronics | [AC 20-152A](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-152A.pdf), and [AC 20-193](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-193.pdf) for processors with several cores |

Free in full already: [14 CFR part 21](https://www.ecfr.gov/current/title-14/chapter-I/subchapter-C/part-21) with the quality system of 21.137, [every TSO](https://drs.faa.gov/browse/TSO/doctypeDetails), and the FAA's [software page](https://www.faa.gov/aircraft/air_cert/design_approvals/air_software) with its papers and research reports.

Two things the free sources do not give: the exact wording of each sold text, and DO-160G's exact level for each test in each category. Both are checked once, before any claim is made to an authority (A-5), and that can be done by reading, not buying:

- A university or reference library with a standards subscription. Most serve their own members first; ask before going. **Not verified** for any one library.
- ASTM's [participating membership](https://astm.org/get-involved/membership/membership-types.html): $115 a year as listed, with one volume of its standards and a vote on the committee that writes them. Which volume holds the four above is **not verified**.
- The laboratory that quotes the tests works from its own licensed copy and names the levels in its quote. **Inferred.**

The sold texts, if ever wanted: DO-178C from $630 and DO-160G from $1,019 at [RTCA's store](https://my.rtca.org/nc__store) or [Accuris](https://store.accuristech.com/publishers/491), as listed. The same two standards are EUROCAE ED-12C and ED-14G at [EUROCAE's shop](https://eshop.eurocae.net/eurocae-documents-and-reports), listed at about €250 to €380 each.

## A. What the standards ask

Nothing passes a test it has not read. So far this track knows the sold standards from summaries; these rows turn the free sources into our own lists, written in our own words.

| ID | The work | Done when | What exists | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| A-1 | Write out what ASTM F3153, F3061, F3230 and F3309 ask, from the FAA's policy and circulars and ASTM's free pages | Rows on this page cite a free source for each demand, and every **not verified** about them in [the routes](routes.md) is closed or marked as needing the sold text | The free sources, found and opened | 1 | Open |
| A-2 | Set the environmental targets from AC 21-16G, MIL-STD-810 and MIL-STD-461, and from the categories other makers publish for units of this kind | D-1's targets name a test and a level for each condition, each with its source | The free sources, found and opened | 1 | Open |
| A-3 | Write our own list of DO-178C's level C objectives from the FAA's differences tool, Order 8110.49A and NASA's reports | The list has all 62, each with its free source, and B-13's plan maps each to its evidence | [The list](objectives.md): all 71 objectives in our own words, 62 of them at level C and 26 at level D, each with its free source and what the project has against it. No plan maps each to its evidence yet (B-13). The wording, and the activities the standard lists under each objective, are not checked against the sold text (A-5) | 1 | Partial |
| A-4 | Read the free ones in full: the TSOs for each function, AC 23.1309-1E, AC 20-185A, AC 20-153B | Each system's **Against the standard** section cites them, as [terrain awareness](../systems/terrain-awareness.md#against-the-standard) does | Terrain awareness compared with TSO-C151 | 2 | Partial |
| A-5 | Check our lists against the sold texts once, by reading and not buying | Someone has read each sold text and the lists are corrected; needed before a claim to an authority, not before our own work | | 1 | Open |

## B. Software

| ID | The work | Done when | What exists | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| B-1 | Give each requirement a unique number | Automatically detect missing or duplicate numbers | `tools/trace.py` checks [sensors, alerting and airspace](requirements.md#where-it-stands). The [terrain list](../systems/terrain-requirements.md) uses TR-1 to TR-35 and still needs integration. Other systems still need numbering. | 3 | Partial |
| B-2 | Link every requirement to its tests and each test to its requirements | Report uncovered rules and fail on gaps | The checks generate [coverage counts](requirements.md#where-it-stands) and fail on undocumented gaps. [Known gaps](requirements-open.md) include checks that need hardware. Some tests and systems still lack links. | 3 | Partial |
| B-3 | A design description under the requirements: what each module does, its inputs, outputs and timing | Every module has one, and the checks fail on a module without | Notes at the head of each header; **How it works** on each page | 2 | Partial |
| B-4 | A written coding standard that tools enforce | The standard is a page; the format check, a static analyser and warnings-as-errors run in the checks | `.clang-format`; `-Wall` | 2 | Partial |
| B-5 | Every statement of hand-written code run by a test | Coverage is measured in the checks at 100 %, each exception listed with its reason | [Line coverage measured](software.md#what-the-project-has) on request, not on every run: 90.6 % of the lines in the files the checks compile, in one run on 10 December 2026. Ten firmware files are never compiled by the checks | 4 | Partial |
| B-6 | Bad input: every sensor message, link packet and card file tested at its limits, corrupted and cut short | Each parser has limit tests and a fuzz run in the checks; each reads as a requirement in B-2 | Sensor faults flown in the simulator; checksum tests on some parsers | 3 | Partial |
| B-7 | Memory and undefined-behaviour checkers on every test | The desktop checks pass under the address and undefined-behaviour sanitizers in continuous integration | | 2 | Open |
| B-8 | Time and memory margins on the real panel | Worst frame time, each task's stack and the heap's low mark are measured on the panel flying its simulator, with limits the checks hold | Frame times and heap [measured as examples](../design/performance.md); about 26 KB of internal memory spare | 3 | Partial |
| B-9 | The same tests on the real hardware | The panel runs the end-to-end flights itself and reports pass or fail over USB | The simulator runs on the panel; bench scripts | 3 | Partial |
| B-10 | Every build named and repeatable | A version on the panel and in the blackbox; the same source gives the same program, byte for byte | [A version and the commit in every build](../guides/releases.md), held by the desktop checks and not yet read on the panel itself; the compiler and libraries [pinned by version](../../firmware/panel/sketch.yaml). Byte-for-byte repeatability not tested | 2 | Partial |
| B-11 | Problems recorded by version | A list of known problems for each release, each fix tied to a requirement and a test | GitHub issues | 1 | Partial |
| B-12 | Reviews on the record | Every change to what the pilot sees carries a named person's review against a written checklist | | 2 | Open |
| B-13 | The plan and the summary an authority reads first | A software plan (the level, the methods, how the AI is used and checked), an index of what is in each release, and a summary of how each objective is met | [Software written by an AI](software.md) | 2 | Partial |
| B-14 | Loading in the field: the program and the data | As the FAA's [AC 20-115D](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-115D.pdf) asks of software loaded in the field: a load is whole and unaltered or it is refused; the unit shows what is loaded; loading cannot begin in flight. Each proven by a test | The version on the panel (B-10); stores checked when read (F-2). How a new program is checked when loaded is not written down or tested | 2 | Partial |

## C. Safety

| ID | The work | Done when | What exists | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| C-1 | The hazard assessment: every function, lost and misleading, in each phase of flight, with its severity | The assessment is a page, and every hazard worse than minor names what detects or prevents it | [The hazard assessment](safety/hazards.md): every function, three ways, assessed as supplemental and as relied on. Seventeen groups of hazards worse than minor [have no adequate detection or prevention yet](safety/hazards.md#hazards-not-yet-covered) | 3 | Partial |
| C-2 | Failure by failure: each sensor, link, processor, memory, card and power source, with how it is caught and what the pilot sees | Every failure in the table has a test that injects it | [The failure table](safety/failures.md), read from the firmware. Faults flown in the simulator: GPS, pitot, static, link, laser. [The work order for new fault-injection tests](safety/failures.md#failures-with-no-test) has 39 items | 3 | Partial |
| C-3 | A second attitude source that shares nothing with the first, and a comparison between them | The pod's gyro feeds a second solution; a disagreement is flagged within a stated time, proven by a test | The GPS-velocity cross-check; a backup gyro on the [pod board](../../hardware/pod-board/README.md), with no firmware | 3 | Partial |
| C-4 | A frozen or restarted processor never leaves a stale picture | A watchdog on every task; a test that halts each and sees the restart; attitude back within a stated time | Resets recorded with their cause, told on the flight display and counted; a clock that jumps or stops put right (bench); attitude 1.6 s after a watchdog restart or a crash (bench) | 2 | Partial |
| C-5 | What the two attitude sources still share (one screen, one processor, one battery), and what covers each | A common-cause page, each shared part with its cover | [Common causes](safety/common-cause.md): twenty shared parts, each with what covers it today and what would. Most covers are not built: they are C-3, C-4 and D-2 | 1 | Done |
| C-6 | No one can feed the panel false data | The pod link and the phone link reject anything unsigned or replayed, proven by tests | Signed commands on the phone link; a private pod key | 1 | Partial |
| C-7 | Start-up self-test | The panel checks its program, its stores and its sensors at power-on and shows what failed | Stores checked when loaded; each instrument lights as its source arrives | 1 | Partial |
| C-8 | Every way in, assessed for deliberate misuse: the pod's radio link, the phone link, USB, the card | A page lists each way in, what could be done through it, and what refuses it, with a test for each. The standard is the practice the FAA accepts for small aircraft: ASTM F3532 is written for them and RTCA DO-326A for larger ones, and which the FAA will ask for is **not verified** ([its security page](https://www.faa.gov/aircraft/air_cert/design_approvals/dah/cybersecurity)) | The two links' own protections (C-6); no assessment of the whole | 2 | Open |

## D. Hardware design

| ID | The work | Done when | What exists | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| D-1 | The environment each unit must survive, written down: heat, cold, altitude, vibration, humidity, water, radio emissions and immunity, static discharge, power | A page of targets, each tied to a DO-160G test and level | | 1 | Open |
| D-2 | The panel on hardware designed for those targets: a screen readable in sun and dimmable at night, every part rated for the temperatures | A design with its bill of materials, every part's rating beside the target, and no part outside | A development board, unrated | 5 | Open |
| D-3 | The pod's board and shell reviewed against the same targets, with a wired link as an option | The review, and the board's changes made | [Board revision B](../../hardware/pod-board/README.md), routed; parts chosen for cold | 3 | Partial |
| D-4 | The sums: heat in the worst case, every part's stress against its rating, power and battery life, each sensor's error across temperature against the altimeter and airspeed standards, expected time between failures | One page for each, with its figures and their sources | | 3 | Open |
| D-5 | Radio quietness by design: layout, filtering and shielding reviewed against the aircraft's radio bands | A review against a written checklist, its findings closed | | 2 | Open |
| D-6 | Batteries with their safety certificates, protection and charging limits | Every cell's certificate on file; protection and limits in the design | [The pod's cell against the standards](../guides/approval-in-canada.md#design-choices-that-make-it-easier) | 2 | Open |
| D-7 | Materials and mounting: plastics that pass the cabin flammability rule, a mount that holds under crash loads, no glare or sharp edges | Material certificates, and the mount's sums | Printed cases in hobby plastics | 2 | Open |
| D-8 | A number for every part, assembly and program, and drawings made from the repository | A parts tree the tools generate; the checks fail on a part without a number | Cases and the pod board generated from code | 2 | Partial |

## E. Our own tests

The laboratory's tests, run first on our own bench, so its report holds no surprises.

| ID | The work | Done when | What exists | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| E-1 | Heat and cold: running and starting across the target range | Blackbox logs of each run, inside D-1's limits | | 2 | Open |
| E-2 | Vibration to the standard's curve, with a search for resonances | A run on a shaker with the logs kept, and nothing loose | | 2 | Open |
| E-3 | Radio emissions measured in the aircraft's bands: voice, navigation, GPS, transponder, emergency beacon | A scan against the standard's limits, with margin | | 2 | Open |
| E-4 | Immunity: a radio transmitting beside it, static discharge to the standard's level, power dips | Each applied with the unit running; no reset and no wrong reading | | 1 | Open |
| E-5 | Sensor accuracy on rigs: airspeed and altitude against a reference across temperature, attitude on a turntable, laser against a tape | Error tables inside D-4's budgets | A still-air pitot zero | 3 | Open |
| E-6 | The screen in sun and at night, measured | Brightness and contrast figures against D-1 | | 1 | Open |
| E-7 | The pod: water, cold soak, a pull on the mount, a leak check | Each passed and logged | | 2 | Open |
| E-8 | Endurance: 100 hours on the bench flying the simulator | No reset, and memory flat, from the blackbox | Long bench sessions, not recorded as a test | 1 | Partial |
| E-9 | Flight: the hours flown and the logs compared with the aircraft's instruments | Error tables from flight inside D-4's budgets | | 4 | Open |

## F. Data

| ID | The work | Done when | What exists | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| F-1 | What each data set must be: its source, accuracy, resolution, age and completeness | A page of requirements for terrain, obstacles, airports, navaids, fixes, airspace and approaches | A [register of sources](../reference/attributions.md); terrain compared with the standard | 2 | Partial |
| F-2 | Every file checked from the builder to the screen, and dated | Each store carries a checksum and a cycle; the panel refuses a damaged one and flags an expired one, proven by tests | Terrain and [airspace](../systems/navigation/airspace.md#the-stores-own-checks) carry a checksum and are refused when damaged, each proven by tests; airspace carries its cycle and flags its expiry on the strip and the map, proven by tests. Obstacles, runways, navigation data and approaches have no checksum, and none but airspace is judged against the date | 2 | Partial |
| F-3 | Every builder tested, and data from unofficial sources validated against official ones | Each builder has tests on known samples; airports from a community database and approach figures read from plates are checked against the authorities' own files | Doubtful plate readings are withheld; approach data matched to the FAA's coded procedures | 3 | Partial |
| F-4 | A release statement with each data build | The builder writes what went in, from which cycle, and which checks passed | | 1 | Open |

## G. Documents

| ID | The work | Done when | What exists | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| G-1 | A pilot's guide, by version | Every screen, alert and limit, generated where it can be from the same tables the checks hold | The [flight display](../systems/flight-display.md) and [alerting](../systems/alerting.md) pages | 2 | Partial |
| G-2 | An installation manual and maintenance instructions | An installer who has never seen the unit could fit, check and maintain it | [Build the hardware](../guides/build-the-hardware.md), for a builder | 2 | Open |
| G-3 | Operating limitations and the placard | The text, agreed with the hazard assessment | The warning at the head of every page | 1 | Partial |
| G-4 | A quality manual covering the 15 elements | The manual, and each element in use on this repository | Design data under version control | 3 | Open |
| G-5 | The NORSEE package, complete and unsent: the proposed design requirements, the table showing each is met, the statement to sign | A folder that could go to the FAA the day a manufacturer exists | | 2 | Open |
| G-6 | How the AI is used, in one page | What it writes, what checks its work, who answers for it | | 1 | Open |

## The order

1. **A** first: nothing to buy, a week of reading the free sources and writing out what they ask, and every other row gets its target.
2. **B-1, B-2, B-5 and B-7** next. They turn the tests that exist into evidence, and they find the bugs that are still there.
3. **C-1 and C-2** beside them. The hazard assessment decides what the hardware must have, C-3 above all.
4. **D-1, then D-2**: the targets, then the panel's own hardware. D-2 is the largest single piece of work on this page.
5. **E** as the hardware arrives, **F** and **G** throughout.
