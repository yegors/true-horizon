# The routes to approval

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

What each route asks, who approves it and what it has cost others. Researched in December 2026 from the rules and policies themselves where they could be read, and from the trade press where they could not. This is not legal advice. **Inferred** marks a reading of the rules, not something a rule says. **Not verified** marks a claim with no primary source behind it yet. What True Horizon has against each route is in the [checklist](checklist.md).

Three approvals are often confused, and an installed instrument needs all three:

- **Design approval:** the authority agrees the design meets a standard.
- **Production approval:** the authority agrees each unit built is the approved design. This is a quality system, not a test of the product.
- **Installation approval:** the authority agrees the unit may go into a given aircraft model.

## The ladder

| Stage | What it allows | Who approves the equipment | The standard |
| --- | --- | --- | --- |
| 0. Flown, portable | Our own flying, the unit carried on board | No one | None: the pilot decides |
| 1. An uncertified product | Amateur-built aircraft and portable use by others | No one | None by law. The market's own |
| 2. A NORSEE letter | Installed in certified small aircraft as supplemental equipment | The FAA's Chicago office, on the maker's own statement | One the maker proposes |
| 3. Approved installation | Installed as a real instrument, without a TSO | The FAA or Transport Canada: an STC and a production approval | ASTM standards for small aircraft |
| 4. TSO | The same, to the full avionics standards | The FAA or Transport Canada | The TSOs, DO-178C, DO-160G, DO-254 |

Each stage needs the ones before it. Stage 3 is what pilots mean by "certified": it is how the Garmin G5 and the Dynon SkyView got into certified aircraft. Stage 4 is how airliners' instruments are approved, and it is not needed to reach stage 3.

## Stage 0: flown, portable

The cabin unit is a portable electronic device while it stays on a removable mount, on its own battery, with no wire to the aircraft. In Canada the operator may use it unless it could adversely affect the aircraft (CAR 602.08, AC 700-020). In the United States the pilot decides it causes no interference (14 CFR 91.21, AC 91.21-1D), and it may not replace anything Part 91 requires (AC 91-78A). Dynon sells its D3 Pocket Panel, a portable attitude display with synthetic vision, on exactly this footing: "no regulatory approval is required to use a D3 Pocket Panel in any aircraft".

The pod is the hard part, because it is outside the aircraft. [Approval to fly the pod in Canada](../guides/approval-in-canada.md) covers it: the [MK2-C pod](../../hardware/pod-mk2c/README.md) is drawn to Transport Canada's camera exception, which needs no approval if the maintenance engineer agrees the load has minimal effect.

Nothing here is a credential. Stage 0 matters because every later stage asks for evidence from flight, and there is none yet.

## Stage 1: an uncertified product

Most small avionics makers started here, and several still earn most of their living here.

- **United States, experimental amateur-built.** Equipment needs no FAA approval. The limits are few: the transponder, ADS-B Out and an IFR GPS must meet their TSOs' performance, and the aircraft's operating limitations bring in 14 CFR 91.205 for night and IFR flight (AC 20-27G, AC 90-114C, EAA's guidance).
- **Canada, amateur-built.** The exemption from CAR 549.01 sets a short equipment list and no avionics approvals. A staff instruction (SI 500-024, 2013) says IFR equipment "does not need to be certified in accordance with TSO standards"; the transponder and altitude encoder must be. **Not verified:** that the instruction is still current.
- **Factory-built light-sport aircraft (United States, MOSAIC).** Since 24 July 2026 the aircraft's maker signs a statement that the aircraft meets the accepted ASTM standards (F3815 and those it names, F3834 for systems and equipment). The avionics maker needs no FAA approval, only the aircraft maker's acceptance. **Not verified:** what F3834 asks of a flight display; the standard is sold, not published. Canada has no light-sport category; an advanced ultralight's owner needs its maker's written approval for a modification.

The pattern others followed, which is the pattern proposed here:

| Maker | Uncertified first | Then |
| --- | --- | --- |
| Dynon | EFIS-D10A, SkyView, for amateur-built aircraft | EAA's STC for the D10A in April 2016, with no TSO and no parts approval; SkyView HDX by STC in 2018 |
| Garmin | G3X Touch for amateur-built aircraft, 2014 | G5 by STC in 2016, non-TSO; G3X Touch by STC in 2019, about 500 models |
| uAvionix (AeroVonics) | AV-20, AV-30 for amateur-built aircraft | AV-20-S by NORSEE letter, 2018; AV-30-C by STC, 2020 |

Stage 1 asks nothing of the authority and a great deal of the maker: hardware that survives a cockpit, a way to say exactly which software a unit runs, manuals, and flight hours. A product that kills someone in an amateur-built aircraft ends the project whatever the rules allowed. **Not researched:** product liability and insurance. They are the first question for a lawyer before the first unit is sold.

## Stage 2: a NORSEE letter

NORSEE is the FAA's name for non-required safety enhancing equipment: equipment no rule asks for, fitted to make flying safer. The policy is PS-AIR-21.8-1602 of 31 March 2016, under 14 CFR 21.8(d). The FAA's register shows it current and unrevised, with 151 approvals, the latest dated 4 December 2026.

### What qualifies

- Equipment for Part 23, 27 and 29 aircraft that is "not required by any Federal regulation with the intent to measurably increase aircraft safety".
- The policy's own examples include an **attitude indicator**, a **terrain advisory** system "such as a terrain awareness and warning system (TAWS)", traffic and weather advisory systems, and supplemental indication. The list is "not limited to" these. Moving maps, synthetic vision and flight directors are not named, and no approval on the register names one.
- The failure condition must be **minor**: "a faulty condition ... that has no safety effect on the certificated aircraft ... and is within the pilot's capability and control". The safety evaluation "assumes the equipment will fail" and covers both "loss of function or misleading information".
- The equipment "is supplemental only; it is not intended as a replacement for" a required system, and "no operational credit may be taken". A placard may be required: "Not for use as a primary ... for flight."
- The design should be separate from the primary systems, take no input from them, protect the aircraft from its own faults, and tell the pilot whether it is working.

### What the FAA asks for

- **No standard is prescribed.** The maker proposes the "minimum design requirements", usually an industry standard from RTCA, SAE or ASTM, and the FAA accepts them, accepts part, or adds its own. The policy's 14 pages name no software standard, no environmental standard, and say nothing of batteries or radios. **Not verified:** what the Chicago office expects in practice. Ask it early; the policy tells applicants to.
- **The maker certifies its own compliance.** The FAA "may accept the applicant's certifying statement", and its letters say the "FAA has not verified the functionality of this device".
- **The package:** the company and its factory address, drawings and part numbers with the software revision as part of the approved configuration, the functions and their limits, installation instructions, maintenance information, operating limitations, any placard, and the signed statement.
- **Production is in the same letter.** A maker with no production approval declares a quality system covering 14 listed elements (control of design data, suppliers, nonconforming product, internal audits and the rest). There is no audit first; the FAA may inspect later. Letters from 2025 add: "The FAA requires you have a quality manual". Each major part is marked with the maker's name, the part number and "14 CFR 21.8(d)". Failures are reported under 14 CFR 21.3.
- **Time:** from the application letter to the approval, six days for one 2025 approval and five months for Levil's pod in 2017; the maker of the FlightBox said "about four months" for the whole project. The talks before the letter are not in the record. **Not verified:** any maker's cost.

### What the letter does not do

"NORSEE approval under this policy is not an approval for installation on the aircraft." The letters make the article eligible to be installed as a minor alteration, which in the United States is a mechanic's logbook entry, provided it meets the definition of one and does not get in the way of required instruments. Otherwise the installer needs a field approval or an STC. The letter is not a parts approval or a TSO authorisation.

### The precedents that matter

| Approval | What it is | Why it matters here |
| --- | --- | --- |
| AeroVonics AV-20-S, 2018 | A panel display: angle of attack, **attitude**, slip, true airspeed, with an internal battery. "Advisory and situational awareness purposes only" | An attitude display with its own battery has been through this door |
| Levil Broadcasting Outer Module, 2017 | An **under-wing pod**, "completely wireless, self-powered", with attitude, **air data**, angle of attack and outside air temperature, sending to a display the user provides | This is the sensor pod, approved nine years ago |
| Levil iLevil3 AW, 2018 | The same functions inside the cabin | |
| FlightBox Pro, Skyhound | ADS-B traffic and weather receivers | The [traffic](../systems/traffic.md) idea has a route too |

### The two catches

1. **A U.S. manufacturer.** The policy issues the approval "to a U.S. manufacturer" and lets it pass only "to another U.S. manufacturer". No approval held by a company outside the United States was found. The agreement between Canada and the United States sends a Canadian applicant's design approvals through Transport Canada, which has no NORSEE of its own. **Inferred:** a NORSEE letter needs a company in the United States that builds or finishes the units there, since the FAA oversees the production. Whether a Canadian maker could apply is a question for the Chicago office.
2. **Canada, by exemption.** Transport Canada's exemption NCR-024-2022 lets FAA NORSEE articles be fitted to Canadian small aircraft by a maintenance engineer, on the maker's installation instructions when the work is not a major modification. It runs from 18 July 2022 to **17 July 2027**, and no renewal has been found. **Not verified:** its full text, which Transport Canada sends only on request.

### What of True Horizon would fit

**Inferred**, to be settled with the Chicago office:

- **Fits the examples:** supplemental attitude, air data from the pod, terrain and obstacle advisory. Each has a named example or a precedent.
- **Arguable:** synthetic vision and the moving map. They are supplemental indication, with no precedent on the register.
- **Hard to call minor:** the flight director on an instrument approach. A pilot follows guidance, and wrong guidance near the ground is not "within the pilot's capability and control" in cloud. A NORSEE build would leave approach guidance out, or limit it to flight by sight, until stage 3.

Above minor, the policy offers no short cut: the full rules for systems apply, with redundancy or annunciation for each hazard (section 2 of the policy).

## Stage 3: approved installation without a TSO

This is how low-cost glass reached certified aircraft after 2016. The FAA changed no rule: it began to accept, case by case, a box-level industry standard in place of a TSO for aircraft under 6,000 lb.

- **Design and installation:** a supplemental type certificate (STC) with an approved model list, one approval covering many aircraft models. The EAA's STC for the Dynon EFIS-D10A (April 2016) came "without the traditional technical standard order (TSO) or parts manufacturer approval (PMA) requirement", verified against ASTM F3153, the standard for verifying avionics by testing the whole system. Garmin's G5 followed: "With the G5 we're using ASTM as a box-level standard."
- **Production:** a parts manufacturer approval (PMA), which needs the quality system of 14 CFR 21.137: fifteen elements, from control of design data and suppliers to internal audits and reports from service. No rule sets a minimum company size. Dynon builds its certified units under a PMA and says they are "not interchangeable" with the experimental ones.
- **Software:** FAA policy PS-AIR-23-09 accepts system-level verification in place of DO-178C for the simplest two classes of Part 23 aeroplanes. **Not verified:** its text; this is from the FAA's index and a manufacturer's comments.
- **The current standards:** the FAA's accepted means of compliance for Part 23 is ASTM F3264-25 (notice of 18 November 2026), which names F3061 for systems and equipment, F3230 for the safety assessment and F3309 for a simplified one.

### What changes from stage 2

At stage 2 the equipment is assumed to fail and must not matter. At stage 3 the pilot may rely on it, so its failures are judged by what they could cause. The FAA's guide for small aeroplanes (AC 23.1309-1E) gives the software level by aircraft class and severity. For a single piston aeroplane of 6,000 lb or less:

| Worst result of the failure | Software level, primary system | Secondary system |
| --- | --- | --- |
| Minor | D | D |
| Major | C | D |
| Hazardous | C | D |
| Catastrophic | C | C |

The same guide's examples for instrument flight in that class: an attitude display that misleads is **catastrophic**; losing all attitude is catastrophic and losing the primary one is major; misleading altitude is catastrophic; misleading airspeed is major; a terrain system that misleads is major. So an attitude display a pilot may rely on in cloud needs level C or the system-level verification that stands in for it, and this class never needs levels A or B. [What the levels ask](software.md#what-each-level-asks).

### For a Canadian maker

Transport Canada issues its own STCs (CAR 521, Division V) and part design approvals (Division VII), directly or through a delegate. Under the two countries' agreement each accepts much of the other's work: the FAA accepts a Canadian part design approval, and Transport Canada accepts an FAA STC for a Part 23 aeroplane of 12,500 lb or less with no further validation. **Not verified:** how the FAA validates a Canadian STC for an approved model list.

### What it has cost others

- Garmin's Bill Stone, to AOPA in 2017: a product to the ASTM standard costs "a couple million to develop"; the same with TSOs for aircraft under 6,000 lb, "$8 or $10 million".
- The same article: the parts approvals meant "millions of dollars of investment" for TruTrak and Trio, two small autopilot makers.
- These are 2017 figures from companies paying engineers to write every line and every document. **Inferred:** most of those sums was engineering time, and that share nearly disappears when the software and its evidence are written with an AI. The rest does not: test laboratories, flight test, the authority's delegates and a production system cost what they cost. [This project's own estimate](README.md#time-and-money)

## Stage 4: TSO

A technical standard order is the FAA's minimum performance standard for one kind of article. Transport Canada adopts the same ones as CAN-TSOs (AWM 537), and the FAA accepts a CAN-TSO approval as its own. A Canadian maker applies to Transport Canada (CAR 521, Division III); the FAA will not take the application.

| Function | TSO | Function | TSO |
| --- | --- | --- | --- |
| Electronic display | C113b | GPS with WAAS | C145e, C146e |
| Flight instrument display | C209 | Terrain awareness | C151d |
| Bank and pitch | C4c | Moving map | C165b |
| Attitude and heading system | C201 | Flight guidance | C198 |
| Airspeed | C2d | Rechargeable lithium battery | C179b |
| Altimeter | C10c | GPS-aided inertial | C220 |
| Vertical speed | C8e | | |
| Air data computer | C106a | | |

Each brings its performance standard and, through it, DO-178C for software, DO-254 for complex hardware and DO-160G for the environment. There is no TSO for synthetic vision; its guidance is reported to be in AC 20-185A. **Not verified:** that circular's content.

A TSO is still not an installation approval: an STC follows it. For a display in small piston aircraft, stage 3 reaches the same panel for a fraction of the cost, which is why Garmin and Dynon took it.

## What applies at every stage past 1

- **Environment.** DO-160G is a menu: the maker picks the sections and the severity by where the unit sits. For a panel display: temperature and altitude, vibration, power input if it ever takes aircraft power, radio emissions and susceptibility, electrostatic discharge, magnetic effect on the compass. For a pod outside: those, and waterproofness, icing and fluids. **Not verified:** the cost of a small campaign; the only published figure found is $20,000 to $50,000 for one cycle of retesting.
- **Navigation, terrain and obstacle data.** Past stage 2, the data process needs a letter of acceptance to DO-200B (AC 20-153B, Type 2 for an avionics maker): written quality requirements for the data, checks on all of it, validation of anything not from an official source, and qualified tools. Avidyne's letter for its terrain data asks for a quality system, yearly audits and a release statement with each database.
- **Batteries.** [The pod's cell and the standards for it](../guides/approval-in-canada.md#design-choices-that-make-it-easier).
- **Radio.** The pod's link is Wi-Fi. NORSEE has approved a wireless pod. **Not verified:** the FAA's policy on Wi-Fi inside Part 23 aircraft, which exists and was not read. **Inferred:** air data a pilot may rely on will not be accepted over a radio link, so stage 3 means a wire.

## Sources

- NORSEE: [PS-AIR-21.8-1602](https://www.gajsc.org/wordpress/wp-content/uploads/2016/08/PS-AIR-21.8-1602.pdf) (a copy of the FAA's text) and [the FAA's record of it](https://drs.faa.gov/browse/excelExternalWindow/1790B02F1833357486257F9200592110.0001); [the register of approvals](https://drs.faa.gov/browse/NORSEE/doctypeDetails); letters: [uAvionix, 2025](https://drs.faa.gov/browse/excelExternalWindow/DRSDOCID105133624120250916141521.0001), [AeroVonics AV-20-S](https://drs.faa.gov/browse/excelExternalWindow/DRSDOCID146905943620240320150542.0001), [Levil outer module](https://drs.faa.gov/browse/excelExternalWindow/DRSDOCID175083085720241003194907.0001), [Levil iLevil3 AW](https://drs.faa.gov/browse/excelExternalWindow/FAA0000000000000000000NORSEE9PDF.0001), [Lite Enterprises](https://drs.faa.gov/browse/excelExternalWindow/DRSDOCID123722942420250715152505.0001), [Send Aero](https://sendaero.com/wp-content/uploads/2024/09/Send-NORSEE-approval-ltr.pdf); [EAA on the FlightBox approval](https://www.eaa.org/eaa/news-and-publications/eaa-news-and-aviation-news/news/03-09-2017-affordable-ads-b-in-system-gains-faa-approval); [14 CFR 21.8](https://www.ecfr.gov/current/title-14/chapter-I/subchapter-C/part-21/subpart-A/section-21.8)
- Canada: [the exemptions list, NCR-024-2022](https://tc.canada.ca/en/aviation/reference-centre/exemptions-canadian-aviation-regulations-cars?page=9); [uAvionix on installing under it](https://uavionix.com/press/av-20-s-now-approved-for-canadian-aircraft/); [the Canada–United States implementation procedures, revision 3](https://www.faa.gov/aircraft/air_cert/international/bilateral_agreements/baa_basa_listing/media/canada_IPA_rev3.pdf); [CAR 521](https://laws-lois.justice.gc.ca/eng/regulations/SOR-96-433/page-44.html); [AWM 537](https://tc.canada.ca/en/corporate-services/acts-regulations/list-regulations/canadian-aviation-regulations-sor-96-433/standards/airworthiness-chapter-537-standards-appliances-parts-canadian-aviation-regulations-cars); [the exemption from CAR 549.01](https://tc.canada.ca/en/aviation/reference-centre/exemptions-canadian-aviation-regulations-cars/exemption-section-54901-canadian-aviation-regulations-chapter-549-airworthiness-manual-airworthiness-standards-amateur-built-aircraft-1); [SI 500-024](https://www.md-ra.com/docs/SI_500-024.pdf); [modifying an advanced ultralight](https://tc.canada.ca/en/aviation/general-operating-flight-rules/ultra-light-aeroplanes/modifications-advanced-ultra-light-aeroplane-owner)
- Uncertified and portable: [AC 20-27G](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-27G.pdf), [AC 90-114C](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_90-114C.pdf), [EAA on equipping a homebuilt for IFR](https://www.eaa.org/eaa/aircraft-building/intro-to-aircraft-building/frequently-asked-questions/equipping-a-homebuilt-for-ifr-operations), [the FAA on MOSAIC](https://www.faa.gov/aircraft/MOSAIC) and [its accepted standards for light-sport aeroplanes](https://www.faa.gov/aircraft/gen_av/light_sport/airplane_moc), [14 CFR 91.21](https://www.ecfr.gov/current/title-14/section-91.21), [AC 91.21-1D](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_91.21-1D.pdf), [AC 91-78A](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_91-78A.pdf), [Dynon's D3](https://dynonavionics.com/pocket-panel.php)
- Approved without a TSO: [EAA on the D10A STC](https://www.eaa.org/eaa/news-and-publications/eaa-news-and-aviation-news/news/04-06-2016-stc), [Dynon Certified](https://www.dynoncertified.com/faq.php), [AOPA, "Cheaper, safer, better", December 2017](https://www.aopa.org/news-and-media/all-news/2017/december/pilot/cheaper-safer-better), [AOPA on the G3X Touch](https://www.aopa.org/news-and-media/all-news/2019/march/25/garmin-g3x-touch-approved-for-500-certified-singles), [uAvionix on the AV-30-C](https://uavionix.com/press/av-30-c-is-faa-approved/), [AOPA on TruTrak](https://www.aopa.org/News-and-Media/All-News/2017/April/04/Certification-simplification-bears-fruit), [AC 23.1309-1E](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_23_1309-1E.pdf), [the Part 23 means of compliance, 2026](https://public-inspection.federalregister.gov/2026-23525.pdf), [14 CFR 21.137](https://www.law.cornell.edu/cfr/text/14/21.137)
- TSO and what applies throughout: [the FAA's current TSOs](https://drs.faa.gov/browse/TSO/doctypeDetails), [the FAA on TSO authorisation](https://www.faa.gov/aircraft/air_cert/design_approvals/tso), [AC 20-153B](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-153B.pdf), [Avidyne's terrain data letter](https://www.avidyne.com/wp-content/uploads/flight-database/LOA-pdfs/AC20-153B-Type-2-LOA-Terrain.pdf), [AC 20-185A](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-185A.pdf), [AC 21-16G](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_21-16G.pdf), [Keysight on DO-160 retesting](https://www.keysight.com/used/us/en/knowledge/guides/do-160-pre-compliance-guide)
- Not public, and not read: RTCA DO-178C, DO-160G, DO-200B, DO-254; ASTM F3153, F3061, F3230, F3309, F3834. What is said of them here comes from the authorities' documents and from others' summaries.
