# Approval to fly the pod in Canada

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

This guide considers a privately owned DA40 NG and the [MK2 Camera flight pod](../../hardware/pod-mk2/README.md). MK2's approval path is unresolved. The detailed belly installation analysis below concerns the [archived revision B study](../../hardware/pod-mk3/revision-b/README.md). Its geometry and equipment are historical. The [MK3 Final flight pod](../../hardware/pod-mk3/README.md) is a wireframe without a settled mounting or power system.

The earlier review used the Canadian Aviation Regulations (CARs), their standards and Transport Canada's advisory circulars. This is not legal advice. Statements marked **inferred** are interpretations.

## The cabin unit: nothing, while it stays portable

A display on a removable mount, powered by its own power bank and taking no data from the aircraft, is a portable electronic device. The owner, as operator, may use it unless it "could adversely affect the operation of the aircraft" (CAR 602.08). AC 700-020 says such devices are not part of the aircraft's configuration, and draws the lines:

- A mount permanently attached to the structure needs certification approval, such as an STC. A suction or clamp mount does not.
- Aircraft power only through a certified power source, and any data connection to the aircraft needs Transport Canada's approval.
- Own-ship position on a portable device is for positional awareness only, not for navigation.

**Inferred:** neither AC 700-020 nor AC 700-005 mentions attitude or synthetic vision. Treat the panel as situational awareness, never as a required or primary instrument.

## Minor or major

Standard 571 Appendix A is a list of questions, and "a YES answer to any individual question" makes a modification major. For the archived belly design the questions were as follows.

| Appendix A asks whether it | Archived study |
| --- | --- |
| changes the mass distribution in a structural element (2)(b)(4) | Likely yes: it clamps into the belly skin at the main gear leg's access hole |
| significantly increases drag, or could induce flutter or vibration (2)(d) | Possibly: a 311 mm pod with a turbine, ahead of the tail |
| alters the electrical generating or distribution system (2)(e)(7) | No: its own turbine and cell |
| affects instruments in a required system (2)(e)(10) | No: its own probe and static ports |
| changes a placard or the approved flight manual | No, unless the approval adds a supplement |

**Inferred:** expect the AME to call the earlier design major, or to want engineering data before calling it minor. A pod made to fit the camera exception below may need neither.

## The camera exception

AC 500-004, Issue 02 (2024), on external loads, names a few loads that "are considered to have a 'minimal effect' on an aeroplane and do not require a design approval or acceptance" (4.1(1)):

- skis, snowshoes, hunting rifles and fishing rods, and "other items of the same size, shape, and weight", with care that "small pipes, small tubes, etc, are not open to the airstream"
- "miniature digital cameras mounted in areas of non-interference with flight controls, static ports, Pitot tubes or pilot's vision". Non-interference includes disturbing the flow, such as vortices shed onto a control surface or a flight instrument, and at high angles of attack.
- several of these at once, if their combined effect is still minimal

Such a load is not an installed part: "there is no need for an installation sign-off by an Aircraft Maintenance Engineer (AME) or a maintenance logbook entry" (4.1(4)). A note goes in the journey log whenever one is carried (4.1(5)). But a device permanently attached to carry a load, such as a rack or a bracket, is a modification under Subpart 571; it may be minor, signed off by an AME on technical data (4.1(6)).

The limits:

- The AC is guidance for small Normal-category aeroplanes, and "specifically applies to single engine floatplanes". It does not change any regulation.
- It names no one who decides. Loads are minimal effect "based on industry experience", "judgement must be exercised", and "if there is any doubt, it should be assumed by default that the load does not have a 'minimal effect'" (4.1(3)).
- It says nothing of batteries, transmitters, lasers or rotating parts. A GoPro has a lithium cell and Wi-Fi, so neither sets the pod apart from a camera.

The earlier design differed from a camera in these ways.

| | A camera | Archived study |
| --- | --- | --- |
| Size | Miniature | 311 × 62 mm. Its weight is not measured |
| Mount | Clamped to an existing outside fitting | Jaws reach inside the skin at the gear leg's access hole |
| Inspection | Hides nothing | Hides the gear leg's bolt, nut and cotter pin from the walk-around |
| Open to the airstream | Nothing | A pitot tube and a turbine scoop, the "small tubes" the AC warns about |
| Moving parts | None | A turbine |
| Emitter | None | A downward laser |

**Open question.** Have the proposed assembly, dimensions, measured load, mount and clearances reviewed together. The camera alone cannot settle the classification of the pod.

The [MK2 Camera flight pod](../../hardware/pod-mk2/README.md) combines the camera with MK1-B's sensor boards, lithium polymer battery, probe and laser. [Transport Canada's AC 500-004](https://tc.canada.ca/en/aviation/reference-centre/advisory-circulars/advisory-circular-ac-no-500-004) discusses miniature cameras in section 4.1 and identifies single-engine floatplanes in its scope. Whether that example applies to this combined load on a DA40 NG remains unresolved.

## The two routes

### Minor, with a delegate's data

A minor modification needs acceptable data (Standard 571.06). Acceptable data includes FAA AC 43.13-1B and -2B, and "drawings and methods found appropriate by a delegate". So a Design Approval Representative (DAR), a Transport Canada delegate, can write the data, and the AME installs to it on their own signature. **Inferred:** this is the cheapest legitimate route, if a DAR agrees the effect is negligible. No chapter of AC 43.13-2B clearly covers a pod like this one.

A DAR is a private engineer, usually a consultant, to whom Transport Canada has delegated authority in named disciplines, such as structures or flight test (AWM 505, AC 505-001, AC 505-005). The owner hires and pays them. Transport Canada lists delegates under "Find a delegated Design Approval Organization or Design Approval Representative".

| Who | Signs | Answers for |
| --- | --- | --- |
| DAR | The engineering data: drawings, the installation method, loads and inspection instructions | That the data is sound for this aircraft |
| AME | The maintenance release in the aircraft's records (CAR 571.10) | That the work was done to the data and meets the airworthiness requirements |
| Owner | Nothing for the modification itself | Keeping the records, the weight and balance, and the aircraft airworthy |

Transport Canada signs nothing on this route and is not told of it. **Inferred:** the release also stands behind calling the work minor, since no other signature does. That is why a careful AME may still ask for an STC.

### Major: an STC for one aircraft

A major modification needs approved data (Standard 571.06(2)(a)), here a supplemental type certificate (CAR 521, Divisions IV and V). An STC can cover one aircraft by serial number (AC 521-005, 2.3(6)); the Limited STC no longer exists as a separate approval. Apply on form 26-0469, to Transport Canada or through a DAR or a design approval organisation. The application carries:

- a description of the change and a proposed certification basis (Transport Canada sets the final one)
- a certification plan, and the tests and analyses that show compliance: "comparative analysis alone is not sufficient"
- a conformity inspection of the pod as built
- a flight manual supplement and instructions for continued airworthiness, if the STC needs them

Test flights before approval fly under a flight permit: specific purpose, for a test flight after a modification, or experimental, for showing compliance (CAR 507.04). Both last no more than 12 months.

## After installation, on either route

1. The AME signs the maintenance release (CAR 571.10). If ground checks cannot prove the work, the release is conditional, "subject to satisfactory test flight".
2. A weight and balance amendment and a journey log entry before the next flight, with each item's weight and arm (Standard 571 Appendix C).
3. A major modification is reported to Transport Canada within 30 days, in the format of Standard 571 Appendix L. Transport Canada no longer has a form for it.
4. Tell the aircraft's insurer in writing before the first flight. **Inferred:** no Canadian rule requires it, but insurers can contest a claim involving an unreported change.

## Not open to a DA40 NG

- **Owner-maintenance.** Standard 507.03(6)(e) requires a normally aspirated piston engine, fixed gear and a fixed-pitch propeller, on a type not built in the last 60 months. The DA40 NG has a turbo-diesel and a constant-speed propeller.
- **A Canadian NORSEE.** No Transport Canada equivalent of the FAA's policy for non-required safety-enhancing equipment was found. Exemption NCR-024-2022, in force to 17 July 2027, lets FAA NORSEE-approved products be installed; it does not cover a home-built pod. [The NORSEE route](../certification/routes.md#stage-2-a-norsee-letter)

## Design choices that make it easier

| Aspect | The rule | Archived study | To keep it easy |
| --- | --- | --- | --- |
| Pitot-static | A tee into the aircraft's static line affects required instruments (Standard 571 Appendix A (2)(e)(10)) and brings a leak check (Appendix B) and the transponder correlation check (Appendix F) | Its own probe and ports | Keep it so. MK0's static tee is for the bench only |
| Power | Aircraft power only through a certified source (AC 700-020) | Its own turbine and cell | Never wire the pod or the panel to the bus |
| Battery | FAA AC 20-184A, which a Canadian approver would likely use (**inferred**), accepts a rechargeable cell under 2 Wh built to UL 1642, UL 2054 or IEC 62133. Larger cells go to RTCA DO-311A or TSO-C179b | Lithium-titanate 18650, 3.12 Wh | A cell under 2 Wh to one of those standards, or a supercapacitor |
| Laser | No one may project a directed bright light into navigable airspace so as to create a hazard (CAR 601.20); doing so needs the Minister's written authorisation (601.21). Health Canada regulates laser products by IEC 60825-1 class | LR1200E2; its class is not recorded here | Confirm Class 1 from its manual. **Inferred:** Class 1 does not engage 601.20; 3R or higher would need a hazard analysis |
| Radio | Licence-exempt under the Radiocommunication Regulations, s. 15; a host built around a certified module "does not usually require certification", if the module is used as its maker says (RSS-Gen 3.4.2, 4.5) | ESP32-S3-MINI-1 | Keep the module's own antenna and certification. Check on the ground for interference with the VHF radios, the GPS and the transponder (AC 500-002) |
| Turbine | Drag, vibration, and a rotor that could come loose (Standard 571 Appendix A (2)(d)) | Ducted, in the tail | Show that the duct contains a failed rotor, or fly on the cell alone |
| Inspection | The gear leg's bolt, nut and cotter pin must stay inspectable | The shell covers them | Instructions for continued airworthiness that take the pod off at each inspection |

## Cost and time

Transport Canada's fees (SOR/2023-99, indexed each 1 April, and under review in 2026): $550 for a new STC issued by a delegate, $1,323 for one issued by Transport Canada for a single serial number, and $105 an hour beyond the first 300 hours. Transport Canada aims to acknowledge an application it handles within 30 business days, and to set the certification basis for a delegate's within 120.

**Not verified:** the DAR's hours are the real cost. A rough estimate, not from any source, is a few thousand dollars for a minor modification's data, and tens of thousands over six to eighteen months for an STC with test flights. No first-hand Canadian figures were found.

## First steps

1. Take the [MK2 design](../../hardware/pod-mk2/README.md), the mount details and the measured weight to the maintenance engineer for review. Repeat this assessment when MK3 has a design.
2. Find a DAR with structures delegation (and flight test, for an STC). Ask for the minor-modification data and for a single-aircraft STC as two quotes.
3. Make the design changes above before the flight pod is printed: they are cheaper now than as findings later.
4. Tell the insurer.

## Sources

- CARs: [507.03](https://laws-lois.justice.gc.ca/eng/regulations/SOR-96-433/section-507.03.html), [521.152](https://laws-lois.justice.gc.ca/eng/regulations/SOR-96-433/section-521.152.html), [571.06](https://laws-lois.justice.gc.ca/eng/regulations/SOR-96-433/section-571.06.html), [571.10](https://laws-lois.justice.gc.ca/eng/regulations/SOR-96-433/section-571.10.html), [601.20](https://laws-lois.justice.gc.ca/eng/regulations/SOR-96-433/section-601.20.html), [601.21](https://laws-lois.justice.gc.ca/eng/regulations/SOR-96-433/section-601.21.html), [602.08](https://laws-lois.justice.gc.ca/eng/regulations/SOR-96-433/section-602.08.html)
- Standards: [Standard 571](https://tc.canada.ca/en/corporate-services/acts-regulations/list-regulations/canadian-aviation-regulations-sor-96-433/standards/standard-571-maintenance-canadian-aviation-regulations-cars), [Standard 571 appendices](https://tc.canada.ca/en/corporate-services/acts-regulations/list-regulations/canadian-aviation-regulations-sor-96-433/standards/standard-571-maintenance/standard-571-appendixes-m-canadian-aviation-regulations-cars), [Standard 507](https://tc.canada.ca/en/corporate-services/acts-regulations/list-regulations/canadian-aviation-regulations-sor-96-433/standards/standard-507-flight-authority-certificate-noise-compliance-canadian-aviation-regulations-cars), [Standard 625 Appendix C](https://tc.canada.ca/en/corporate-services/acts-regulations/list-regulations/canadian-aviation-regulations-sor-96-433/standards/standard-625-aircraft-equipment-maintenance-standard/standard-625-appendix-c-out-phase-tasks-equipment-maintenance-requirements-canadian-aviation)
- Advisory circulars: [AC 500-002](https://tc.canada.ca/en/aviation/reference-centre/advisory-circulars/advisory-circular-ac-no-500-002), [AC 500-004](https://tc.canada.ca/en/aviation/reference-centre/advisory-circulars/advisory-circular-ac-no-500-004), [AC 521-005](https://tc.canada.ca/en/aviation/reference-centre/advisory-circulars/advisory-circular-ac-no-521-005), [AC 700-005](https://tc.canada.ca/en/aviation/reference-centre/advisory-circulars/advisory-circular-ac-no-700-005), [AC 700-020](https://tc.canada.ca/en/aviation/reference-centre/advisory-circulars/advisory-circular-ac-no-700-020), [FAA AC 20-184A](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC-20-184A.pdf)
- Reporting and fees: [Reporting major modifications (ASL 4/2021)](https://tc.canada.ca/en/aviation/publications/aviation-safety-letter/issue-4-2021/reporting-major-modifications-major-repairs), [STC fees and service standards](https://tc.canada.ca/en/aviation/aircraft-airworthiness/aircraft-certification/request-supplemental-type-certificate-aeronautical-product/fees-service-standards), [SOR/2023-99](https://gazette.gc.ca/rp-pr/p2/2023/2023-06-07/html/sor-dors99-eng.html)
- Radio and lasers: [Radiocommunication Regulations s. 15](https://laws-lois.justice.gc.ca/eng/regulations/SOR-96-484/section-15.html), [RSS-Gen](https://ised-isde.canada.ca/site/spectrum-management-telecommunications/en/node/538), [Health Canada: laser products](https://www.canada.ca/en/health-canada/services/health-risks-safety/radiation/everyday-things-emit-radiation/laser-products/guidance/scope-regulations.html)
- NORSEE exemption, trade press: [Flying, 2 August 2022](https://www.flyingmag.com/uavionix-multi-function-display-approved-for-canadian-aircraft/)
