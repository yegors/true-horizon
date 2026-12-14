# The certification track

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

Where True Horizon is going, what each step asks, what exists and how far along it is. Nothing on these pages is an approval or a claim of one.

- [Readiness](readiness.md): our own work, row by row, each with the test that says it is done
- [Requirements and their tests](requirements.md): how each rule is numbered and traced to its tests, and the count for each system
- [Requirements not yet proven](requirements-open.md): each rule with no test, or a test for a part of it, and what it needs
- [The checklist](checklist.md): the evidence each outside approval needs, with what exists and what is missing
- [The routes](routes.md): what each approval is, who gives it, what it asks and what it has cost others
- [Software written by an AI](software.md): what the rules say about it, and what the software standards ask
- [What DO-178C asks](objectives.md): the software standard's 71 objectives in our own words, the 62 that level C asks, and what the project has against each
- The safety assessment: [hazards](safety/hazards.md), every function lost or misleading, with its severity and what catches it; [failures](safety/failures.md), part by part, with the test that injects each; [common causes](safety/common-cause.md), what the cross-checks share
- [Validation drives](drives.md): the panel and the pod on the road, aggregate results and open issues
- [The log](log.md): what changed, by date

## The aim

A backup flight display that a pilot of a certified small aircraft can have fitted legally, at a price near that of an uncertified one. Two objectives, in this order:

1. **Readiness.** Everything that is ours to do, done to the highest standard this kind of aircraft ever asks: the software, the safety case, the hardware design, the data, the documents and our own run of every test a laboratory would run. No one outside is needed for any of it. It is finished when an outside test or review would find nothing.
2. **Proven to others.** The approvals, which then confirm what is already true:

| Stage | The goal | What it allows |
| --- | --- | --- |
| 0 | **Flown**, portable, in our own aircraft | Evidence from the air |
| 1 | **An uncertified product** | Amateur-built aircraft and portable use, as Dynon and Garmin began |
| 2 | **A NORSEE letter** from the FAA | Fitted to certified small aircraft as supplemental equipment |
| 3 | **Approved installation** | An instrument a pilot may rely on, in certified aircraft. This is what "certified" means in practice |
| 4 | TSO | The same by the full avionics standards. Optional, and not planned |

Readiness is built to stage 3's standard, not stage 2's. The difference in work is small when an AI writes the evidence, and it means nothing is redone later.

## Where it stands

Counted from [readiness](readiness.md) and [the checklist](checklist.md) by `tools/cert_progress.py`: the weight of the rows done, a partial row counting half, over the weight of all. The figures move only when a row's evidence does.

<!-- scoreboard:start -->
| Our own work | Done | Partial | Open | Complete |
| --- | --- | --- | --- | --- |
| **A.** What the standards ask | 0 | 2 | 3 | **25 %** |
| **B.** Software | 0 | 12 | 2 | **44 %** |
| **C.** Safety | 1 | 6 | 1 | **47 %** |
| **D.** Hardware design | 0 | 2 | 6 | **12 %** |
| **E.** Our own tests | 0 | 1 | 8 | **3 %** |
| **F.** Data | 0 | 3 | 1 | **44 %** |
| **G.** Documents | 0 | 2 | 4 | **14 %** |
| **Readiness, all of it** | 1 | 28 | 25 | **28 %** |

| Proven to others | Done | Partial | Open | Complete |
| --- | --- | --- | --- | --- |
| **Stage 0:** Flown, portable, in our own aircraft | 2 | 5 | 5 | **32 %** |
| **Stage 1:** An uncertified product | 0 | 6 | 5 | **22 %** |
| **Stage 2:** A NORSEE letter from the FAA | 2 | 3 | 9 | **23 %** |
| **Stage 3:** Approved installation | 0 | 2 | 13 | **4 %** |
| **Stage 4:** TSO | 0 | 1 | 6 | **7 %** |
| *The road to a NORSEE letter (stages 0 to 2)* | | | | *25 %* |
| *The road to approved installation (stages 0 to 3)* | | | | *18 %* |
<!-- scoreboard:end -->

Read them this way:

- **Readiness is the number to move.** Every row of it is ours, and most can be started today.
- **No row is done, and nearly half are partial.** The project already does many of these things as a habit: rules written once, a check named for each decision, faults flown in the simulator. What is missing is the form a reviewer can audit: numbers, traces, measurements, pages.
- **Hardware is the furthest behind.** The software has a year of work in it. The panel's own hardware has not been started.
- **The second table follows the first.** A stage's rows turn green when a readiness row is shown to someone else.

## How feasible it is

**Stages 0 to 2 are well within reach, in about a year. Stage 3 is possible in about three, for a small fraction of what it cost others, because the part an AI removes was most of their cost. Stage 4 is not worth doing.** The reasons, with the doubts answered first.

### "It was written by an AI"

No rule cares. The standards ask for evidence that the software does what its requirements say: requirements, tests, a trace between them, reviews, a record of every version. They have never asked who typed the code. The one authority that has written about AI coding tools says a tool whose output is fully and independently checked may need no qualification of its own ([the detail](software.md#what-the-rules-say-about-who-writes-the-code)).

What an authority will ask is whether a person understands the system and whether its tests would catch it being wrong. This project's answer is stronger than its critics assume: each rule is written down once, each design decision names the check that would catch its regression, and the simulator flies whole flights through the real sensor path with faults injected, in the desktop suite. That is the raw material the standards ask for. It is not yet in the form they ask for it ([the gaps](software.md#what-the-project-has)).

The doubt worth keeping is a different one: **it has not flown.** Until it has, nobody knows whether it reads true in the air, including us.

### What stands in the way, in order

1. **Flight evidence.** None yet. Months of work, little money.
2. **Hardware.** The panel is a hobby development board. No one will approve one, and it has not been tested for heat, cold, vibration or sunlight. A product needs hardware chosen for a cockpit, and that is a design and test effort of its own.
3. **A company in the United States.** A NORSEE letter goes "to a U.S. manufacturer", and Transport Canada has no NORSEE of its own. Canada accepts FAA NORSEE articles by an exemption that ends on 17 July 2027 unless renewed.
4. **Paper.** A quality manual, numbered requirements with their tests, installation instructions, a safety evaluation. An AI makes this fast. It still has to be true, and a person has to answer for it.
5. **Scope.** NORSEE is for equipment whose failure does not matter. Attitude, air data and terrain advisory fit: the policy names them, and a wireless under-wing air data pod was approved in 2017. Approach guidance does not fit, and waits for stage 3.
6. **For stage 3, the work that runs in real time.** A second attitude source, software shown to level C or its accepted equivalent, full environmental testing, flight test, and a production system the authority audits. Garmin put an instrument to this standard at "a couple million" in 2017, most of it engineers' salaries. That share is what an AI removes. The rest is below.

### Time and money

The published figures are from companies paying engineers to write every line and every document by hand. This project does not work that way, so its estimate starts from a different question: what is left when the writing is nearly free?

| The work | With an AI | What sets the pace |
| --- | --- | --- |
| Software, tests, simulated flights | Days to weeks | Already the project's daily work |
| Requirements, traces, the safety evaluation, the quality manual, manuals, application packages | Days to weeks | A person reading and answering for each. This is the part that cost others millions |
| Board and case design | Weeks | Both are already generated from code here. Each spin of a board is 2 to 3 weeks at the factory, and there will be two or three |
| Flight hours | No faster | One aircraft, the weather, the season. Fifty hours is three or four months of flying most weeks |
| Laboratory tests | No faster | A vibration table and a temperature chamber run in real time, booked by the day and paid by the day |
| The authority | No faster | NORSEE letters have taken from six days to five months. Transport Canada aims to set an STC's basis within 120 days of the application |
| People who must sign | No faster | A maintenance engineer, a delegate engineer, a test pilot, each by the hour. An authority will want a person's review on the record, not a model's |
| Production | No faster | Units have to be built, and the quality system has to run for real before anyone audits it |

So the schedule is set by flying, factory lead times, laboratories and the authority's queue, and the money goes to laboratories, delegates, hardware and insurance. These are this project's estimates, with no source behind them, for one person with an AI, working steadily, with nothing found in flight that forces a redesign.

| Stage | From today | Money | What sets it |
| --- | --- | --- | --- |
| 0. Flown | 1 to 2 months | Hundreds of dollars | Printing the pod, the maintenance engineer's answer, the weather |
| 1. An uncertified product | 6 to 9 months | $5,000 to $15,000 | Two or three hardware spins, fifty flight hours, a few laboratory days, a lawyer |
| 2. A NORSEE letter | 9 to 15 months | $15,000 to $40,000 in all | The same hardware and hours, a U.S. company, then the FAA's reply. The talk with the Chicago office can start now and costs nothing |
| 3a. An STC for our own aircraft | 18 to 24 months | $30,000 to $80,000 | A delegate engineer's hours and test flights. **Inferred:** with nothing sold, no production approval is needed |
| 3. Approved installation, sold | 2.5 to 3.5 years | $200,000 to $500,000 | The full environmental tests, delegates, a production system in use, liability insurance. Not the software |
| 4. TSO | | Not estimated | Not planned. Others' figure is "$8 or $10 million" |

Three cautions, so the table is not read as a promise:

- **The first applicant with AI-written software gets more questions, not fewer.** EASA's proposed guidance would hold general-purpose AI tools to the lowest software level. The answer is evidence a person stands behind, and time to give it.
- **The dollar figures for laboratories, delegates and insurance are the weakest numbers here.** No published figure was found for any of them. One quotation from a test laboratory and one from a delegate replace this table.
- **Stage 3 at this cost means the system-level route** that Dynon and Garmin took, with the FAA or Transport Canada agreeing to it for this product. If an authority asks for the full software standard on the chip maker's own code, the software platform has to change first.

### The verdict

The critics are wrong about the reason and right about the state. Nothing about how this was written bars it from approval, and the way it is checked is far closer to what the standards ask than "vibe coded" suggests. But today it is a bench prototype on a development board, and an approval is evidence, not a claim: a quarter of the evidence for a NORSEE letter exists, and the missing three quarters are flying, hardware and paperwork.

A NORSEE letter is a realistic goal inside about a year, and it is the one that proves the point: an FAA approval on the register beside uAvionix and Levil. An STC for our own aircraft is the next proof after it, and its work carries into stage 3. Selling an approved instrument should be decided then, with flight hours and users in hand, as Dynon and Garmin did.

## What to do next

[Readiness](readiness.md#the-order) gives the order. In short:

1. **Write out what the standards ask** (A), from [free official sources](readiness.md#the-standards-from-free-sources). Nothing is bought, and every other row gets its target.
2. **Turn the tests into evidence** (B-1, B-2, B-5, B-7): number the rules, trace them to their tests, measure coverage, run the memory checkers. This also finds the bugs that are still there.
3. **Write the hazard assessment** (C-1, C-2). It decides what the hardware must have.
4. **Set the hardware's targets and design the panel's own hardware** (D-1, D-2), the largest piece of work on the track.
5. **Run our own tests** as the hardware arrives (E), with the data and the documents alongside (F, G).

For one person with an AI, working steadily, this project's estimate is four to eight weeks for the software, safety, data and documents, and two to three months more for the hardware, set by the factory's lead time for each board. No source stands behind those figures.

Two things outside cost nothing and can start today: the letter to the FAA's Chicago office asking whether a Canadian maker may apply and which functions it would call minor, and the request to Transport Canada for the text of exemption NCR-024-2022.

## Keeping this track

- A status changes only with evidence: a file in the repository, a test report, a log from a flight, a letter. The row links to it.
- After changing a row of [readiness](readiness.md) or [the checklist](checklist.md), run `python tools/cert_progress.py --write` and add a line to [the log](log.md). The desktop checks fail if the scoreboard and the two lists disagree.
- Wherever a readiness row can be held by the desktop checks, it is. A row that only a person can confirm says who did, and when.
- When a rule or policy changes, correct [the routes](routes.md) and say so in the log. The dates to watch: Canada's exemption ends 17 July 2027; EASA's guidance on AI tools is still a proposal.
- Anything marked **not verified** on these pages is a question to close, not a fact to build on.
