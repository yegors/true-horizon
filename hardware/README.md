# Hardware designs

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

Pods go by mark and the cabin unit by version. Circuit boards keep their own revisions.

| | What it is | State | Folder |
| --- | --- | --- | --- |
| **Pod MK0** | ESP32 and the pod's modules on a breadboard | Built. The pod firmware runs on it | [Build the hardware](../docs/guides/build-the-hardware.md#sensor-pod) |
| **Pod MK1** | The same modules in a small printed box, plug-in wiring, USB powered, for testing as one unit | Printed. Same firmware as MK0 | [pod-mk1](pod-mk1/README.md) |
| **Pod MK2** | The flight pod: sealed belly pod with the probe inside its nose, a laser window and a tail turbine | Designed for review. Not printed, no firmware | [pod-mk2](pod-mk2/README.md) |
| **Pod MK2-C** | MK1's modules in a streamlined, self-powered pod with a forward camera, on a tie-down camera mount under the right wing: built to the camera exception, to fly air data before MK2 | Designed, with a plan. Not printed | [pod-mk2c](pod-mk2c/README.md) |
| **Pod MK1-B** | Removable window pod for the [breakout build](breakout-build/README.md) | Revised 0.14 mm B slide fits at full length. Mount and road tests pending | [pod-mk1b](pod-mk1b/README.md) |
| **Breakout build** | The parts chosen for the cabin and pod boards, each on its breakout, wired to development boards with the boards' own processors, a monitor processor and the chosen screen. Its pod half is MK1-B | Proposed, unwired | [breakout-build](breakout-build/README.md) |
| Pod board, revision B | MK2's board: controller, air data, backup IMU and magnetometer, charger (KiCad) | Routed, design-rule check clean. Unbuilt | [pod-board](pod-board/README.md) |
| **Cabin v0** | The bare CrowPanel with the sensors on leads | Retired | |
| **Cabin v1** | Printed open tray: the panel on corner seats, sensors on a deck behind it | Printed and in use. Its GPS slide does not fit the NEO-F10N, which mounts outside | [cabin-case-v1](cabin-case-v1/README.md) |
| **Cabin v2** | Closed case with the IMU, barometer, GPS and ADS-B receiver inside, glass flush with the front | Designed, fit-checked in CAD against the vendors' models. Not printed | [cabin-case-v2](cabin-case-v2/README.md) |

[Parts](parts.md) separates working components from candidates.

MK0, MK1 and MK2-C run the same pod firmware. MK2's board needs new pod firmware that is not written. The separate [MK1-B bench firmware](../firmware/pod-mk1b/README.md) has run on the bare controller. Logging and the panel link are pending.

## Tools

| Folder | To print or order | To change the design |
| --- | --- | --- |
| cabin-case-v1 | The STL. | SolidCraft opens the `.sc` model. |
| cabin-case-v2 | The two STLs (STEP files too). | Edit `params.py`; CadQuery runs `case_v2.py`, SolidCraft's command line runs `generate.py`. |
| pod-mk1 | The STLs (STEP files too). | Python 3 and CadQuery: edit and run `generate.py`. `render.py` redraws the pictures with Blender's Python module. |
| pod-mk1b | Three fit samples, overnight 3MF and dock variants by tilt and clearance. | Python 3 and CadQuery. [Rebuild and check](pod-mk1b/README.md#rebuild-and-check) |
| pod-mk2 | The STLs (STEP files too). | Python 3 and CadQuery: edit and run `mk2.py`, then `check.py`. `render.py` redraws the pictures. |
| pod-mk2c | The STLs (STEP files too). | Python 3 and CadQuery: edit and run `mk2c.py`, then `check.py`. `render.py` redraws the pictures through Blender. |
| pod-board | The Gerbers, BOM and placement files in `pod-board/fab`. | Python 3 and KiCad 10. The board is generated from `design.py`, so edit that, not the KiCad file. |

The pod-board scripts that call `kicad-cli` look for it in this order: the `KICAD_CLI` environment variable, then `kicad-cli` on your PATH, then KiCad 10's default per-user place on Windows (`%LOCALAPPDATA%\Programs\KiCad\10.0\bin\kicad-cli.exe`). The SolidCraft scripts find its command line through `SOLIDCRAFT_CLI`, or at `C:\Program Files\SolidCraft\solidcraft-cli.exe` without it.

## Fitting anything to an aircraft

A pod, probe or anything else attached to a type-certificated aircraft, or connected to its pitot-static system, is a modification. It needs your aircraft maintenance engineer and the right approval before it is fitted, covering structure, retention, airflow interference and the applicable approval path. The MK2 pod also covers the main gear's castle nut and cotter pin, which can then only be inspected with the shell off, and it has a spinning part in it. [References](../docs/reference/sources.md) · [Approval to fly the pod in Canada](../docs/guides/approval-in-canada.md)

These designs are licensed under the [CERN Open Hardware Licence, strongly reciprocal, version 2](LICENSE).
