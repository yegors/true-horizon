# Safety and security reports

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

Two kinds of problem matter more than any other here. They are reported in different ways.

## The display was wrong: report it in the open

A wrong or misleading indication is a safety problem, and every pilot using the project should be able to see it. Open a public issue with the **Wrong or misleading indication** form. Examples:

- A reading shown as good when it was wrong, stale or missing.
- An alert that came late, did not come, or came when nothing was wrong.
- Guidance that led the wrong way.
- An aircraft figure in a firmware profile that does not match the flight manual.

Say what the panel showed, what was true, and how you know. Use a simulator scenario or an aggregate measurement. [Diagnostics](docs/guides/diagnostics.md) explains how to inspect a recording locally. Never attach logs, tracks, crash dumps, pairing codes or raw reports. Check screenshots for locations, identifiers and metadata.

It does not matter whether it happened in the browser, the simulator, on the bench or on the road. If the panel's code did it, it counts.

## Someone could exploit it: report it privately

A weakness that lets someone else affect a panel is reported in private, so that it can be fixed before it is public. Use **Security → Report a vulnerability** when available. Otherwise ask a maintainer privately for a reporting channel using their GitHub profile. Never post details in an issue or pull request. Examples:

- The radio link between the pod and the panel: forged, replayed or jammed readings that the panel accepts as good.
- The phone link: pairing without the code on the panel's screen, or a command the panel accepts without a valid signature.
- A file on the SD card (terrain, navigation data, airspace, approaches, an aircraft profile) that crashes the panel or makes it show wrong data without saying so.
- Anything in the build or the published page that leaks a builder's private Wi-Fi key.

Include what an attacker needs (range, a paired phone, a card in the slot), what they can make the panel do, and the steps to show it.

## What to expect

This is a small project. There is no bounty and no promised response time. Every report is read. A confirmed problem gets a fix on `main`, a test that would have caught it, and a line in [the log](docs/certification/log.md). You are credited unless you ask not to be.

## Versions

No release has been tagged yet. Fixes go to `main` only. A build names its version and commit in **Settings → Blackbox → This session**: give that name in any report. [Versions and releases](docs/guides/releases.md)
