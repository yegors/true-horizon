# System name

**Status: Built | Partial | Planned | Exploring** · Code: [File.h](../../firmware/panel/PanelState.h) · [tool.py](../../tools/README.md)<br>
Checks: the desktop checks or bench steps that prove it, such as `GuidanceChecks`

One paragraph: what the system does for the pilot, and which other systems it feeds or reads from, with links.

<!--
Copy this file to start a system's page, and list the page in README.md's catalogue.

The sections between the summary and "Against the standard" are the system's own: name them for
what the pilot sees and does, how it works, and the data it needs. Then keep the sections below,
in this order, and drop any that do not apply. A page for a system being explored is mostly its
parts, open questions and risks: use the headings that fit.

Write in the present tense, about what the code does now. A threshold or a rule is written here
and nowhere else; a guide links to it.

Once the system's rules are numbered, each rule ends in its mark, <sup>XXX-001</sup>, and the test
that proves it names the number. docs/certification/requirements.md says how.
-->

## What it does

What the pilot sees and does, with each rule and threshold.

## On the panel

| To | On the panel |
| --- | --- |
| Do something | Where it is and what to tap. |

## How it works

What the code does, and the data it reads.

## Against the standard

Where there is one to compare with: the standard, what it asks, where this system matches it and where it falls short. Cite each figure's source.

## Gaps and ideas

What is missing, and how it could be closed: the system's roadmap. Say what each idea needs (hardware, data, code) and what would prove it.

## Decisions

The choices that shape this system, why, and the check that would catch a regression. [How to add one](../design/decisions.md).

| Decision | Reason | What to check |
| --- | --- | --- |
| The choice, as it stands in the code. | Why, in a sentence or two. | The test, log line or bench step that proves it still holds. |

## Limits

- What it cannot know or do.
