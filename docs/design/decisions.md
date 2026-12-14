# Decision log

Each system's decisions are in its own page, under **Decisions**: [Systems](../systems/README.md). This log keeps only the choices that span systems.

A decision is a choice that changes wiring, signal meaning, display behaviour or bench procedure, with the reason for it and the check that would catch a regression. To add one, append a row to the table of the system it belongs to, or to the table below when it belongs to none. State the decision as it stands in the code, in the present tense. Give the reason in a sentence or two, and name the test, log line or bench step that proves it still holds. If a new decision replaces an old one, edit or remove the old row rather than leaving both. Figures from a bench session belong in the row only as labelled examples ("measured on one panel"), never as specifications.

| Decision | Reason | What to check |
| --- | --- | --- |

| Give the panel its own partition table with 8 MB program slots. | The navigation database takes the program to about 2.9 MB, against the stock layout's 3 MB slot. The settings partition keeps its place and size. | The build reports about 2.9 MB. After flashing, the paired pod, calibrations and altimeter setting are still there. |
| Name every build: one version for the panel and the pod, kept by hand in `FirmwareVersion.h`, and the commit from a stamp that `tools/version.py --stamp` writes before a build and the firmware believes for ten minutes. | A flight log or a problem report has to say which code produced it. The commit cannot be in a committed file, and Arduino CLI runs nothing before a build, so a tool writes it. A stamp left from an earlier build would name the wrong commit, so an old one reads `unknown`: no name is better than a wrong one. | `tools/version.py --check` finds the version in the desktop checks' blackbox log, in its `BOOT` record and its start-up report line. On the panel, **Settings → Blackbox → This session** and USB `b` show the stamped commit; built without a stamp they show `unknown`. [Versions and releases](../guides/releases.md) |
