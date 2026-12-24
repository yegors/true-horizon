# The certification checklist

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

Every piece of evidence each outside approval needs, what exists and what is missing. The work behind the evidence, which is ours alone, is in [readiness](readiness.md), and comes first. [The routes](routes.md) say where each need comes from. The [scoreboard](README.md#where-it-stands) is counted from this page by `tools/cert_progress.py`.

## How a row is scored

| Status | Means |
| --- | --- |
| **Done** | The evidence exists, and the row links to it |
| **Partial** | Some of it exists. The row says what is missing. Counts half |
| **Open** | Nothing yet that an approver would count |

- **Weight** is the size of the work, 1 to 5. A stage's score is the weight done over the weight in all.
- A row is **Done** only with a link to the evidence. A plan, a design not built or a test not run is **Partial** at most.
- Each stage's score counts its own rows. A later stage cannot be finished before the ones under it.
- To change a status: edit the row, run `python tools/cert_progress.py --write`, and add a line to the [log](log.md). The desktop checks fail if the scoreboard does not match this page.
- Rows marked *ours* are this project's reading of what an approver will want, where the rule leaves it to the applicant.

## Stage 0: Flown, portable, in our own aircraft

No approval is needed for the cabin unit. The stage is finished when the system has flown and its logs show it reads true.

| ID | What is needed | What exists | What is missing | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| S0-1 | The panel running on live sensors | [Runs on the bench](../../README.md#where-it-stands) with the cabin and pod sensors | | 2 | Done |
| S0-2 | Checks that run on every change | [Desktop checks and simulated flights](../guides/getting-started.md#run-the-desktop-checks) can run locally or through a [GitHub Actions workflow](../guides/testing.md#repository-checks) | Confirm automatic runs on the public repository | 2 | Partial |
| S0-3 | A recording of every flight | [The blackbox](../systems/blackbox.md), bench-verified | | 1 | Done |
| S0-4 | A pod that can be flown | [MK2 Camera flight pod](../../hardware/pod-mk2/README.md), fit checked in CAD | Build, weight, attachment review and approval | 2 | Partial |
| S0-5 | A cabin case holding every sensor and its battery | [Case v2](../../hardware/cabin-case-v2/README.md), designed; v1 in use | Printed and fitted | 1 | Partial |
| S0-6 | Airspeed checked against a known pressure | A still-air zero | A manometer check across the speed range | 2 | Open |
| S0-7 | Laser height checked against a measured height | | A measured reference, still and moving | 1 | Open |
| S0-8 | GPS and attitude checked outdoors in motion | [Results from nine drives](drives.md), none with every figure within its limit. On the last three the heading against the track, the turn rate and the roll in turns were within their limits, the attitude was never missing once moving and nothing restarted the panel; on the eighth the pod was linked 99.9% of the time | A drive with every figure within its limit: the pod's static port, the initial airspeed error, the receiver's lost reports, the false altimeter alert and the resets' cause are open. A heading checked against something other than the track | 1 | Partial |
| S0-9 | The maintenance engineer's written agreement on the pod, and the insurer told | [The case to take to them](../guides/approval-in-canada.md#first-steps) | Both answers | 2 | Open |
| S0-10 | A ground check for interference with the radios, GPS and transponder | | The check, written up (AC 500-002) | 1 | Open |
| S0-11 | A flight test plan | [MK2 bench and installation checks](../../hardware/pod-mk2/README.md#the-plan) | Flight and calibration test cards, including comparisons with aircraft instruments | 1 | Partial |
| S0-12 | Flights flown, with the logs compared against the aircraft's instruments | | Everything | 4 | Open |

## Stage 1: An uncertified product

No authority approves the equipment. The stage is finished when a stranger could buy a unit, fit it to an amateur-built aircraft and know what it runs.

| ID | What is needed | What exists | What is missing | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| S1-1 | The functions of a backup display, complete | [Most systems built, three partial](../systems/README.md#catalogue) | The gaps on the alerting and terrain pages; the phone link flashed | 2 | Partial |
| S1-2 | The panel on hardware of our own, not a development kit: a screen readable in sun, parts rated for a cockpit's heat and cold | The Elecrow CrowPanel | A design, or a chosen industrial panel, with its ratings known | 4 | Open |
| S1-3 | The pod on its own board | [Pod board revision B](../../hardware/pod-board/README.md), routed | Ordered, built, firmware written for it | 2 | Partial |
| S1-4 | Every build named: a version number, tagged releases, the version on the panel and in the blackbox | [A version and the commit in every build](../guides/releases.md): on the panel under **Settings → Blackbox**, in the start-up report and in each session's [`BOOT` record](../systems/blackbox.md), held to the version header by the desktop checks | A tagged release. The stamped build read on the panel itself: it is compiled, not yet flashed | 1 | Partial |
| S1-5 | A pilot's guide and an installation manual | The [flight display](../systems/flight-display.md) page and [build the hardware](../guides/build-the-hardware.md) | Written for a pilot and an installer, by version | 2 | Partial |
| S1-6 | Fifty flight hours in two aircraft, the logs read | | Everything | 3 | Open |
| S1-7 | First tests of heat, cold, vibration, sunlight and radio emissions | | Everything | 3 | Open |
| S1-8 | Radio approval of the finished product in Canada and the United States | Certified radio modules | The finished product's own testing and labels | 1 | Open |
| S1-9 | Data that says how old it is and refuses to load if damaged | The stores are checked when loaded; terrain and airspace by checksum. Airspace shows its cycle, [amber once expired](../systems/navigation/airspace.md#the-stores-own-checks), on the strip, the map and in Settings | A cycle for terrain; a checksum and a cycle for obstacles, navigation and approaches; an update routine | 2 | Partial |
| S1-10 | Problems recorded against versions | GitHub issues and [how to report](../../CONTRIBUTING.md#reporting-a-problem) | A list of known problems by version | 1 | Partial |
| S1-11 | A company, and a lawyer's answer on product liability | | Both | 2 | Open |

## Stage 2: A NORSEE letter from the FAA

Supplemental equipment for certified small aircraft, approved on the maker's own statement ([the route](routes.md#stage-2-a-norsee-letter)).

| ID | What is needed | What exists | What is missing | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| S2-1 | A manufacturer in the United States to hold the approval | | A company, and where the units are built | 3 | Open |
| S2-2 | The functions applied for, each stated as supplemental, and the ones left out | [What would fit](routes.md#what-of-true-horizon-would-fit), as a reading | The list, agreed with the Chicago office | 2 | Open |
| S2-3 | A safety evaluation: each function assumed lost and assumed misleading, and shown minor | The design already watches itself: [attitude against GPS, the two static ports, airspeed against GPS and wind](../systems/sensors.md) | The written evaluation | 3 | Partial |
| S2-4 | Separate from the aircraft's systems: nothing taken from them, its own power | [Its own sensors, battery and pod](../guides/approval-in-canada.md#the-cabin-unit-nothing-while-it-stays-portable) | | 1 | Done |
| S2-5 | The pilot told whether it is working | [A flag or a notice for every failed source](../systems/alerting.md), held to the code by the checks | | 2 | Done |
| S2-6 | The minimum design requirements: the standard proposed, and the product's requirements numbered (*ours*: ASTM F3153, with chosen DO-160G tests) | Rules and thresholds on each system's page | What the standard asks written out from [free sources](readiness.md#the-standards-from-free-sources), and its sold text read once; the rules numbered | 3 | Open |
| S2-7 | The verification record: each requirement traced to a test, the results kept for each release | [Checks named beside each decision](software.md#what-the-project-has) and local checks | The trace by number; results kept by release | 3 | Partial |
| S2-8 | Environmental and radio test reports on the hardware that will be sold | | Everything, after S1-2 | 3 | Open |
| S2-9 | A quality manual covering the policy's 14 elements | | Everything | 3 | Open |
| S2-10 | Drawings and part numbers, with the software revision part of the approved configuration | Cases and the pod board are generated from code in the repository | Part numbers; S1-4 | 2 | Partial |
| S2-11 | Installation instructions, maintenance information, operating limitations and the placard | | Everything | 2 | Open |
| S2-12 | Batteries to a recognised standard | [The pod's cell against the standards](../guides/approval-in-canada.md#design-choices-that-make-it-easier) | Cells chosen to a standard, for the pod and the cabin unit | 1 | Open |
| S2-13 | The talk with the Chicago office, then the application | | Both | 1 | Open |
| S2-14 | Installation in Canada: the exemption still in force | NCR-024-2022, to 17 July 2027 | Its full text; its renewal | 1 | Open |

## Stage 3: Approved installation

An instrument a pilot may rely on, in certified aircraft, by a supplemental type certificate and a production approval ([the route](routes.md#stage-3-approved-installation-without-a-tso)).

| ID | What is needed | What exists | What is missing | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| S3-1 | An applicant, an authority and a certification plan | | Everything | 2 | Open |
| S3-2 | A hazard assessment, and a design that meets it: misleading attitude is catastrophic in cloud, so one sensor is not enough | Monitors that catch gross failures | The assessment; a second, independent attitude source | 3 | Open |
| S3-3 | Software plans and a requirements baseline | | Everything | 3 | Open |
| S3-4 | Tests from the requirements, bad input included | The desktop checks and the simulator's flights | Tied to the baseline; run on the real hardware | 2 | Partial |
| S3-5 | Every statement of the code shown to run under test | [Line coverage measured](software.md#what-the-project-has): the desktop checks run 90.6 % of the code lines in the files of the panel's firmware they compile, in one run on 10 December 2026 | The lines not run, and the ten files the checks never compile. Statements counted on the build for the panel | 1 | Partial |
| S3-6 | Reviews by someone other than the author, on the record | | Everything | 2 | Open |
| S3-7 | The software under the application: the real-time system and the maker's libraries, to the same standard | | A certifiable replacement, or their testing | 3 | Open |
| S3-8 | Hardware of approved design, through the full environmental tests | | Everything | 5 | Open |
| S3-9 | Air data to the altimeter and airspeed standards, by wire | Pressure sensors and a pitot zero | Accuracy shown across temperature; the pod wired | 3 | Open |
| S3-10 | A position source approved for navigation and terrain alerting | A u-blox receiver using WAAS | An approved receiver | 2 | Open |
| S3-11 | A data process with its letter of acceptance | Scripted, reproducible builders and a [register of sources](../reference/attributions.md) | The written process, the checks and the audits | 3 | Open |
| S3-12 | Flight test and human factors for each aircraft model on the list | | Everything | 3 | Open |
| S3-13 | Production approval: the 15 elements of a quality system | | Everything | 4 | Open |
| S3-14 | A flight manual supplement and instructions for continued airworthiness | | Everything | 2 | Open |
| S3-15 | The money and the people: delegates, a test laboratory, flight test | | Everything | 3 | Open |

## Stage 4: TSO

Optional: stage 3 reaches the same aircraft ([why](routes.md#stage-4-tso)).

| ID | What is needed | What exists | What is missing | Weight | Status |
| --- | --- | --- | --- | --- | --- |
| S4-1 | Display: TSO-C113b or C209 | | Everything | 3 | Open |
| S4-2 | Attitude and heading: TSO-C4c or C201 | | Everything | 3 | Open |
| S4-3 | Air data: TSO-C2d, C10c, C8e or C106a | | Everything | 3 | Open |
| S4-4 | Terrain awareness: TSO-C151d | [The comparison with Class B](../systems/terrain-awareness.md#against-the-standard), function by function | The functions it lists as missing; the standard itself | 3 | Partial |
| S4-5 | Software to DO-178C, hardware to DO-254, as each TSO sets | | Everything | 5 | Open |
| S4-6 | Each TSO's environmental tests, to DO-160G | | Everything | 4 | Open |
| S4-7 | The application, through Transport Canada, with a production approval | | Everything | 2 | Open |
