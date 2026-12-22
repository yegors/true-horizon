# Requirements and their tests

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

Each rule the panel keeps gets a number, and each number names the tests that prove it. This page says how that is done and how far it has got. [Requirements not yet proven](requirements-open.md) lists each rule with no test, or with a test for only a part of it, and what it needs. `tools/trace.py` holds all of it in the desktop checks. It is the evidence for rows B-1 and B-2 of [readiness](readiness.md#b-software).

## What a requirement is

A requirement is a rule, a threshold or a behaviour that the pilot or another system depends on, written so that one test can find it true or false. "BANK ANGLE past 45°" is one. So is "a reading older than 2 s is treated as missing".

These are not requirements and get no number:

- Why a rule is as it is, what it is compared with, what is missing and what the system cannot know. A system's page keeps these under **Against the standard**, **Gaps and ideas**, **Decisions** and **Limits**.
- A sentence that introduces rules, or repeats one written in full elsewhere. The rule is numbered once, where it is written in full.
- How to build, wire or test something.

How finely a page is cut into requirements is a judgement. The guide: if two parts of a sentence could fail apart, and a pilot would care which, they are two requirements.

## The number

A number is a system's three letters and three digits: `ALR-075`. The letters are in [the table of systems](#the-systems).

- **A number is never used again.** A requirement that is withdrawn goes under [Retired numbers](#retired-numbers), and its number stays there.
- **A number follows its meaning.** Rewording a rule keeps its number. A rule that changes what it asks is a new requirement: retire the old number and take the next free one, so no old test is left claiming a rule it no longer proves.
- The next free number for each system is in [the counts](#where-it-stands), and `python tools/trace.py --next` prints it.

## Marking a system's page

The number goes after the requirement's text, as a small raised mark:

```
A warning flashes twice as it appears. <sup>ALR-006</sup>
```

A page reads as it did before, with a small number after each rule. The requirement's text is everything from the mark before it, or from the start of the paragraph, list item or table row.

Text that holds no requirement says so in a comment after it, with the reason. The comment does not show on the page:

```
The look-ahead is described under Terrain awareness. <!-- not numbered: its rule is in Terrain awareness -->
```

A section that holds none, such as the steps to build a data file, says so once on the line under its heading:

```
## Preparing the card
<!-- not numbered, this section: how to build the store on a computer -->
```

On a numbered system's page, every paragraph, list item and table row ends in a mark or a "not numbered". A new sentence with neither fails the checks, so a rule cannot be added without a number. The four sections named above are left out of this, though a rule found only in a **Decisions** row is marked there.

## Naming the requirements in a test

A test names what it proves in a comment, inside the test or directly above it:

```cpp
// Proves ALR-075.
CHECK(is(a.text, "BANK ANGLE"));
```

A comment costs nothing when the test runs. A test is one of:

- a function in a check program, `tests/*.cpp`;
- a flight in `tests/flights/*.h`, by the name it is registered under;
- a scenario in `tests/scenarios/`, where the comment starts with `#`.

**A test proves a requirement only if it would fail were the rule broken.** A test that happens to pass through the rule's code does not count. A picture saved for a person to look at does not count either.

Several tests may prove one requirement between them. While they still leave a part of it unproven, each says so, and the part left is written in [Requirements not yet proven](requirements-open.md):

```cpp
// Proves part of ALR-015.
```

When the last part gets its test, "part of" comes off all of them and the row comes off that page.

A flight's comment sits in the flight's own function, or in a helper several flights call, where it stands for each of them.

Some tests need the full terrain store, which is too large for the repository, and are run by hand. The trace shows them apart from the desktop suite.

## What the checks hold

`python tools/trace.py --check` runs in the desktop checks and fails on:

- a number used twice, or on the wrong system's page;
- a number that has gone from its page without being retired;
- a test naming a requirement that does not exist or is retired;
- on a numbered system's page, text with no mark;
- a requirement not proven in full that [Requirements not yet proven](requirements-open.md) does not list, one it lists as "No test" that has a part proven or the other way round, and one it lists that is now proven;
- a requirement tagged both whole and "part of";
- the counts below not matching the pages and the tests.

So the checks pass with rules still unproven, as long as each is on the list with what it needs. A new rule cannot join them without someone writing that row.

It also writes the whole trace table to `.build/trace.md`: each requirement with its text and its tests, each test with its requirements, and the tests that claim none. The table is not kept in the repository, since every line of it comes from the pages and the tests. `python tools/trace.py --table` prints it.

The tool cannot check:

- **Whether a test really proves what it claims.** That is a reviewer's job, and it is row B-12 of [readiness](readiness.md#b-software).
- **A sentence added in front of a mark.** It becomes part of that requirement, and nothing says its test still covers it.
- **Whether a page is cut finely enough.** A row that says "In part" is often a rule that should be two.

## The systems

| Prefix | System | Requirements |
| --- | --- | --- |
| SNS | [Sensors](../systems/sensors.md) | Numbered |
| FLT | [Flight display](../systems/flight-display.md) | Not yet |
| ALR | [Alerting](../systems/alerting.md) | Numbered |
| TER | [Terrain awareness](../systems/terrain-awareness.md) | Not yet: its requirements are listed as TR-1 to TR-35 in [Terrain requirements](../systems/terrain-requirements.md), each with its source in the TSO, its code and its check |
| TRQ | [Terrain requirements](../systems/terrain-requirements.md) | Not yet in this scheme: numbered TR-1 to TR-35 in its own, which this tool does not read yet |
| NAV | [Navigation](../systems/navigation/README.md) | Not yet |
| ASP | [Navigation: airspace](../systems/navigation/airspace.md) | Numbered |
| RAD | [Navigation: radio](../systems/navigation/radio-navigation.md) | Not yet |
| GDN | [Guidance](../systems/guidance/README.md) | Not yet |
| APD | [Guidance: approach data](../systems/guidance/approach-data.md) | Not yet |
| PLT | [Guidance: the plate reader](../systems/guidance/plate-reader.md) | Not yet |
| GLD | [Engine-out glide](../systems/engine-out.md) | Not yet |
| ACP | [Aircraft profile](../systems/aircraft-profile.md) | Not yet |
| BBX | [Blackbox](../systems/blackbox.md) | Not yet |
| SIM | [Simulator](../systems/simulator.md) | Not yet |
| PHN | [Phone link](../systems/phone-link.md) | Not yet |
| CMP | [Phone companion](../systems/companion.md) | Not yet |
| TFC | [Traffic](../systems/traffic.md) | Not yet |

To number a system: mark its page, tag its tests, list what is not proven in [Requirements not yet proven](requirements-open.md), change its row here to "Numbered", and run `python tools/trace.py --write`.

## Where it stands

Counted by `python tools/trace.py --write`. The checks fail when these figures and the pages disagree.

- **Proven by the desktop checks**: tests in the desktop suite cover the whole rule.
- **Proven only by a test run by hand**: the same, by a flight or a terrain scene that needs the full terrain store.
- **Proven in part** and **No test**: listed, with what each needs, in [Requirements not yet proven](requirements-open.md).

The tests were matched to the rules on 2026-12-10. About 200 small tests were written that day, and each was seen to fail with its rule's figure or its expected answer changed. The older tests were matched by reading each one: no rule was broken on purpose to see them fail.

<!-- trace:start -->
| System | Requirements | Proven by the desktop checks | Proven only by a test run by hand | Proven in part | No test | Next number |
| --- | --- | --- | --- | --- | --- | --- |
| [Sensors](../systems/sensors.md) | 181 | 100 | 0 | 61 | 20 | SNS-185 |
| [Alerting](../systems/alerting.md) | 193 | 140 | 2 | 40 | 11 | ALR-205 |
| [Navigation: airspace](../systems/navigation/airspace.md) | 51 | 33 | 1 | 8 | 9 | ASP-052 |
| **All of them** | **425** | **273** | **3** | **109** | **40** | |

Sensors, proven only by a test run by hand: none.

Sensors, proven in part: SNS- 001, 002, 003, 004, 010, 011, 012, 017, 018, 019, 022, 025, 028, 030, 031, 034, 037, 038, 042, 043, 046, 050, 051, 052, 053, 054, 132, 133, 169, 055, 056, 057, 058, 060, 062, 064, 067, 068, 069, 070, 121, 122, 078, 080, 083, 084, 091, 095, 096, 164, 148, 102, 103, 104, 105, 165, 108, 109, 110, 111, 112.

Sensors, no test: SNS- 134, 061, 071, 072, 113, 118, 119, 077, 092, 093, 094, 097, 098, 099, 145, 146, 147, 101, 106, 107.

Alerting, proven only by a test run by hand: ALR- 060, 068.

Alerting, proven in part: ALR- 001, 002, 003, 005, 007, 009, 019, 020, 021, 022, 024, 025, 027, 047, 171, 172, 061, 066, 069, 081, 083, 088, 176, 115, 116, 123, 128, 134, 138, 146, 148, 149, 150, 183, 184, 157, 159, 182, 162, 167.

Alerting, no test: ALR- 006, 026, 049, 177, 114, 118, 121, 144, 152, 154, 158.

Navigation: airspace, proven only by a test run by hand: ASP- 031.

Navigation: airspace, proven in part: ASP- 006, 015, 021, 028, 049, 034, 036, 046.

Navigation: airspace, no test: ASP- 001, 002, 007, 008, 024, 030, 039, 044, 045.

Not yet numbered: Flight display (FLT), Terrain awareness (TER), Terrain requirements (TRQ), Navigation (NAV), Navigation: radio (RAD), Guidance (GDN), Guidance: approach data (APD), Guidance: the plate reader (PLT), Engine-out glide (GLD), Aircraft profile (ACP), Blackbox (BBX), Simulator (SIM), Phone link (PHN), Phone companion (CMP), Traffic (TFC).
<!-- trace:end -->

## Retired numbers

A retired number is listed here with the date and what replaced it.

| Number | Retired | Why |
| --- | --- | --- |
| ALR-013 | 2026-12-10 | Said twice in a phrase: **TOO LOW** too, and **TERRAIN** and **OBSTACLE** after "Caution". Replaced by ALR-185. |
| ALR-033 | 2026-12-10 | **PULL UP**'s phrase is now its cause's: "Pull up" from the sink rate, "Terrain, terrain. Pull up, pull up." or the obstacle's from the path ahead. Replaced by ALR-178 and ALR-179. |
| ALR-043 | 2026-12-10 | **UNUSUAL ATTITUDE** within 10° of vertical, held to 15°, where it was past 85° of pitch. Replaced by ALR-168. |
| ALR-046 | 2026-12-10 | **TERRAIN**'s phrase is "Caution, terrain", twice (TSO-C151c Table 4-1). Replaced by ALR-169. |
| ALR-048 | 2026-12-10 | **OBSTACLE**'s phrase is "Caution, obstacle", twice. Replaced by ALR-170. |
| ALR-092 | 2026-12-10 | **TERRAIN FAIL**'s causes now include a failed self-test. Replaced by ALR-173. |
| ALR-111 | 2026-12-13 | **CHECK ALTIMETER**'s line always gave GPS's setting; it now offers one only when the setting is good to 0.10 inHg and a second static source agrees, and otherwise says how far off alone. Replaced by SNS-158 and SNS-159. |
| ALR-155 | 2026-12-10 | **LANDING HERE** is offered under **TOO LOW** too. Replaced by ALR-183. |
| ALR-156 | 2026-12-10 | **LANDING HERE** quiets **TOO LOW** too: six alerts, not five. Replaced by ALR-184. |
| ALR-161 | 2026-12-10 | With the volume Off, the terrain cautions and the "Five hundred" are said at Low as well as the warnings. Replaced by ALR-181 and ALR-182. |
| ALR-180 | 2026-12-12 | The choice of "Terrain ahead" in place of "Caution, terrain" is gone: one set of words, Class C's. Not replaced. |
| SNS-075 | 2026-12-10 | "Without an SHT41, true airspeed still uses the standard day": the outside air now has stand-ins before the standard day. Replaced by SNS-114 to SNS-117. |
| SNS-076 | 2026-12-10 | What **Pod static** and the ENV record show of the outside air: now with a stand-in's figure and source, and never a stand-in's in the log. Replaced by SNS-121 and SNS-122. |
| SNS-140 | 2026-12-13 | The measured drive replay stays private. SNS-161 tests the same bounds with synthetic inputs. It cannot confirm the original measurement. |
| TER-001 to TER-114 | 2026-12-10 | The terrain alerting was rewritten to TSO-C151c Class C (cruise, landing and take-off phases, new clearances, premature descent, the inhibit, the self-test) while these numbers were on its page. Its requirements are now TR-1 to TR-35 in [Terrain requirements](../systems/terrain-requirements.md), each with its source in the TSO, its code and its check. Reading that list into this tool is the next step. |
