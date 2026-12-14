# Systems

Every system the panel has, is planned to have, or is being explored has one page here. That page is where its rules, thresholds, decisions and gaps are written, and nowhere else. A guide may say how to do something and link here.

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

## Catalogue

| System | Status | What it is |
| --- | --- | --- |
| [Sensors](sensors.md) | Built | Attitude, heading, air data, laser height, GPS and dead reckoning, the sensor pod and its link |
| [Flight display](flight-display.md) | Built | The instruments on glass, synthetic vision, start-up, the menu |
| [Alerting](alerting.md) | Partial | One alert at a time, its order and its voice; the attitude, speed and sensor alerts |
| [Terrain awareness](terrain-awareness.md) | Partial | The look-ahead for terrain and obstacles, the premature descent alert, the terrain store and its checks, and how far it is from TAWS Class C and from a NORSEE letter |
| [Terrain requirements](terrain-requirements.md) | Partial | The terrain alerting's requirements, numbered, each with its source in TSO-C151c, its code and its check |
| [Navigation](navigation/README.md) | Built | Direct-to, the flight plan, the moving map and profile, the navigation database |
| [Navigation: airspace](navigation/airspace.md) | Built | Airspace on the map, the profile and in the outside view, what is told before entering it and inside it, the airspace store |
| [Navigation: radio](navigation/radio-navigation.md) | Exploring | VOR bearings and ILS needles from receive-only software radios |
| [Guidance](guidance/README.md) | Built | The flight director, its box and tunnel, and instrument approaches |
| [Guidance: approach data](guidance/approach-data.md) | Built | Building the approach pack from the FAA's CIFP and plates, and NAV CANADA's plates |
| [Guidance: the plate reader](guidance/plate-reader.md) | Built | How the plates are read, and how far the reading can be trusted |
| [Engine-out glide](engine-out.md) | Built | Where the glide reaches, the Emergency page, and steering to a field |
| [Aircraft profile](aircraft-profile.md) | Built | The flight manual's figures every other system uses |
| [Blackbox](blackbox.md) | Built | The flight recorder: sessions on the card, crashes, the computer side |
| [Simulator](simulator.md) | Built | A DA40 NG flown through the panel's own sensor path, with faults |
| [Phone link](phone-link.md) | Partial | The panel's own Wi-Fi network for the Android app: the stream, signed commands, pairing |
| [Traffic](traffic.md) | Exploring | ADS-B IN in the cabin |

**Status** is one of:

- **Built**: in the firmware and checked. Its page may still list gaps.
- **Partial**: built, with parts of what it is meant to do still missing. Its page says which.
- **Planned**: decided, not built.
- **Exploring**: an idea being researched. Nothing is wired or in the firmware.

## A page for each system

A new page starts from [the template](_template.md). A system gets a folder only when it has more than one page, as Navigation and Guidance do; the folder's `README.md` is the system's main page.

What goes on a system's page, and nowhere else:

- What the pilot sees and does, and what each rule and threshold is.
- How it works, and the data it needs.
- **Against the standard**, where there is one to compare with: where it matches and where it falls short.
- **Gaps and ideas**: what is missing and how it could be closed. This is the system's roadmap.
- **Decisions**: the choices that shape it, why, and the check that would catch a regression.
- **Limits**: what it cannot know or do.

Decisions that belong to no one system stay in the [decision log](../design/decisions.md).

The small raised numbers on some pages, such as <sup>ALR-031</sup>, are requirement numbers: each rule has one, and the tests name the numbers they prove. [Requirements and their tests](../certification/requirements.md) says how they work and which systems have them.

## Backlog

Ideas with no system yet, none designed. When one is explored it gets a page, or a section in the system it belongs to.

- **A lightning-detector chip** for a crude storm bearing.
- **A companion computer.** If the camera and radio work grows, it belongs on a computer feeding the panel, so the panel stays a fast, simple instrument.
- **Set aside:** forward-looking automotive radar, whose range is a few seconds of flight at light-aircraft speeds.
