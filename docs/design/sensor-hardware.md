# Better sensors, and sensors that fail differently

What was looked at in December 2026 to replace the hobby IMUs, magnetometers and pressure sensors with better ones that are still cheap and easy to buy, and to put a pair of unrelated sensors in both the cabin and the pod. See the candidate parts ([Parts](../../hardware/parts.md)) for the [breakout build](../../hardware/breakout-build/README.md); nothing is fitted yet. Prices and stock are as found on 11 December 2026 and change quickly: check them before ordering. Figures marked **not verified** come from listings, snippets or driver constants rather than a datasheet that was read.

## The goal: errors that never move together

The certification track treats a wrong attitude as catastrophic. AC 23.1309-1E's sample table makes the difference plain: wrong attitude on one display **without** a warning is Catastrophic, with a warning that makes it clear the information is wrong it is Major, and "dual independent attitude systems generally meet requirements" ([AC 23.1309-1E](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_23_1309-1E.pdf)). So the parts are there to make the comparisons trustworthy ([Common causes](../certification/safety/common-cause.md)), not to make one instrument more accurate.

A comparison sees a fault only if the two sides fail differently. Hence the rule this page applies:

- **No maker shared between the cabin and the pod** for the same kind of sensor.
- **A different sensing principle** wherever an affordable one exists.
- **A second, different part inside each box** as well, to catch a stuck, saturated or stepping sensor within a second, before the slower cabin-against-pod comparison does.

Two limits. Every affordable gyro is a silicon MEMS part, so "different" means a different die, drive frequency and maker, not different physics; one study upset 7 of 15 MEMS gyro types with sound ([Son et al., USENIX 2015](https://www.usenix.org/conference/usenixsecurity15/technical-sessions/presentation/son)). And software written twice still fails together more often than chance ([Knight and Leveson](https://www.kth.se/social/files/564df871f2765419e306178d/KnightLeveson.pdf)). The cheapest real difference is in the aiding: GPS in the cabin, the pod's own airspeed and no GPS in the pod, as the pod attitude design already has it.

## What to fit

The table is the recommendation if the BNO085 is retired (option A below). See [Parts](../../hardware/parts.md).

| Where | Kind | First | Second, from another maker | Price and source, 11 Dec 2026 |
| --- | --- | --- | --- | --- |
| Cabin | IMU | Murata SCH16T-K01, SPI | ST ISM330DHCX, I²C1 | SCH16T-K01-10 $86.41 at DigiKey. ISM330DHCX breakout: Adafruit 4502 $19.95, SparkFun SEN-19764 $25.50 |
| Cabin | Magnetometer | PNI RM3100, I²C1 | None needed: it watches the pod's | Sensor board about £65 at RS; LCSC C464558, stock not read |
| Cabin | Static pressure | ST LPS22DF (or ILPS22QS) | Bosch BMP580, already fitted | LPS22DF: Pololu 2898 breakout; LCSC C3253714 out of stock in one snapshot |
| Pod | IMU | TDK IIM-42652 (or the ICM-42688-P if it passes the cold test) | Bosch BMI088 | LCSC C2988404 and C194919, stock not read. No hobby breakout for either |
| Pod | Magnetometer | MEMSIC MMC5983MA | ST IIS2MDC, already on the rev B board | SparkFun Qwiic board $18.50. LCSC had none when rev B was drawn |
| Pod | Static pressure | Bosch BMP585, kept | Optional | LCSC C18184976, $2.17 to $3.51 |
| Pod | Airspeed | TE MS5525DSO-DB001DS | Sensirion SDP33 (or SDP31) | MS5525DSO $29.45, 207 in stock; SDP31-500PA $28.59, 88 in stock (LCSC C3263541 and C7075281, read live) |

The set costs roughly $250 to $350, a sum of the prices found with several missing. The [MK2 Camera flight pod](../../hardware/pod-mk2/README.md) uses the same TDK EV_ICM-45686 evaluation board and separate compass as the [MK1-B test rig](../../hardware/breakout-build/README.md#pod). A custom board for [MK3](../../hardware/pod-mk3/README.md) depends on those tests.

### Candidate sensors

The proposed set includes the SCH16T, ISM330DHCX, ICM-45686, LPS22DF, mRo RM3100 and two unbranded RM3100 boards, MS5525DSO and SDP33.

- **The RM3100 went to the pod**, as its heading source: a better choice than the MMC5983MA, with no offset to drift. By the maker rule the cabin's compass then cannot be PNI: it stays the BNO085's, or an MMC5983MA if the BNO085 is retired. The second unbranded RM3100 is a spare, not the cabin's.
- **"The pod's primary" means the horizon too, since late December 2026.** This page first kept the horizon on the cabin's IMU, as the link ran at about 10 Hz with gaps, too slow to draw from. Version 8 of the link has the pod send its attitude 50 times a second without being asked, and the panel's own sensor takes over within 0.2 s of a gap. So the pod's ICM-45686 and RM3100 are the first source of attitude and heading and the panel's BNO085 the backup of both ([Sensors](../systems/sensors.md#the-attitudes-sources)). It runs in the simulator; no MK1-B sensor has been wired.
- **The unbranded RM3100s** may not carry genuine PNI parts. The mRo board is the known-genuine one to compare them with.
- **The airspeed zero:** a table of the bridge's zero against temperature, built in a freezer, is the cheaper first step. The SDP33 then checks it in flight.

### IMUs

Only one affordable IMU is a real step up from the consumer parts. The **Murata SCH16T-K01** has 0.5 °/h bias instability, 0.6 mdps/√Hz noise and ±0.2 °/s offset drift from −40 to +110 °C after a three-point factory calibration. It is AEC-Q100 and sends a status field, a common-cause error bit and a CRC in every SPI frame ([SCH16T-K01 datasheet](https://sensorsandpower.angst-pfister.com/fileadmin/images/news/Datasheet-SCH16T-K01_JAN2024.pdf)). Its costs: 36 to 47 mA and SPI only. PX4 has a public driver ([sch16t](https://github.com/PX4/PX4-Autopilot/tree/main/src/drivers/imu/murata/sch16t)); Murata gives the full datasheet through a contact form. Its two gyro channels share one sensing element, so they do not count as two sensors in the safety assessment.

The ST and TDK chips are all one class: 2.8 to 5 mdps/√Hz and about ±0.005 °/s/°C. The difference that matters is the cold. The **ICM-42688-P** specifies its drift only from 0 to +70 °C, so its behaviour at −40 °C is unknown until tested. The **ISM330DHCX** guarantees ±0.015 °/s/°C over −40 to +105 °C. The automotive **ASM330LHH** is the best pod part on paper (AEC-Q100, 1.3 mA) but cannot go in the pod if the cabin is already ST. The **BMI088** adds a third maker, ±24 g and Bosch's vibration-resistant design, at the highest noise of the list (14 mdps/√Hz).

Modules are poor value here: the ADIS16500 is $371 for 8.1 °/h, the Xsens MTi-1 about $169, and Epson's quartz M-G parts, the only truly different technology, had no price found.

**The BNO085's cold-start fault** (deaf on about one power-on in three) matches widely reported BNO08x behaviour: non-standard clock stretching, reset sensitivity and trouble on ESP32 hosts. No CEVA errata were found, and nothing says the BNO086 fixes it.

### The cabin's pins decide where the Murata goes

The CrowPanel has no free SPI port. I²C1 carries the BMP580, UART1 on IO47 and IO48 carries the BNO085, J7's IO29 and IO31 carry the GPS and IO30 and IO32 are kept for the [ADS-B receiver](../systems/traffic.md), which leaves IO26. UART3-IN brings out IO27 and IO28 (its supply pin is 5 V, wrong for a 3.3 V sensor; the GPIOs are usable).

- **Option A: retire the BNO085.** IO47, IO48, IO26, IO27 and IO28 are then five pins: enough for the SCH16T's clock, data in, data out, select and reset, on its own bus. The ISM330DHCX and the RM3100 go on I²C1. The cabin loses the BNO085's magnetometer, so the RM3100 is then needed, not optional. **Not verified:** that the P4 routes an SPI host cleanly to those pins. It generally can; it needs a bring-up test first.
- **Option B: keep the cabin as it is.** Cabin: ISM330DHCX and ICM-45686 on I²C. Pod: SCH16T and BMI088. The SCH16T then costs 135 to 155 mW, 9 to 12 % of the archived revision B board's budget. In return the pod's gyro-only fallback, which holds "a minute or two" with a pitot failed, would last far longer.

- **Option C: the monitor processor.** With a [monitor processor](../certification/safety/common-cause.md#a-monitor-processor) beside the P4, the SCH16T sits on its SPI: the best gyro on hardware independent of the processor that draws the horizon. The BNO085 stays. This is the leaning, to be settled by the bench comparison of the three IMUs. On the Olimex P4 of the breakout build, or any board of our own, the pins are not short at all.

Every board is short of pins in the same place: a [radio-navigation](../systems/navigation/radio-navigation.md) box would want the same J7 pins.

### Magnetometers

Heading is limited by the sensor's offset stability and by the iron around it, not by noise: 1° of heading is 260 to 440 nT of a 15 to 25 µT horizontal field.

- **PNI RM3100**: magneto-inductive, 13 to 15 nT noise, no DC offset to drift, ±800 µT, −40 to +85 °C ([datasheet](https://www.digimax.it/media_import/COMPONENTI/PNI/SENSORI%20MAGNETICI/90053/90053_DS_001.pdf)). Drone users report it beating built-in compasses over temperature.
- **MEMSIC MMC5983MA**: AMR, AEC-Q100, −40 to +105 °C, 40 nT noise, with a set/reset that removes its offset to about 1 mG and clears magnetisation after a strong field ([datasheet](https://mpython-docs-en.readthedocs.io/en/latest/_downloads/904b626be755c6b67b1cbb23966aeee9/MMC5983MA.pdf)).
- **ST IIS2MDC**, on the rev B board: offset temperature coefficient up to ±0.3 mG/°C, so an 80 K swing can move it 2.4 µT, several degrees of heading, unless the offset is estimated again in flight. Keep it as a second vote with offset cancellation on.
- Ruled out: Bosch BMM350 (±200 nT/K offset drift, reported cold-offset trouble), every Hall sensor (the TLV493D's noise is larger than the Earth's field), the AK09940A (end of life), TI DRV425 fluxgates (excellent, but one axis and analog each).

**Where it goes matters more than which part.** Garmin asks for 2.5 m from more than 1 kg of steel, 1 m from anything carrying over 100 mA and non-magnetic fasteners within 0.5 m, and prefers the wing ([G3X installation manual](https://www.manualslib.com/manual/881833/Garmin-G3x.html?page=36)); uAvionix calls the cockpit unsuitable ([AV-30-C installation manual](https://aircraftspruce.ca/catalog/pdf/av-30-c_install.pdf)). So the wing pod's magnetometer should become the heading source and the cabin's the gross-error monitor, with the World Magnetic Model check run on each separately. In the archived belly design the compass sat 90 mm from the M16 gear bolt. The wing is not clean either: the tie-down eyelet and camera mount may be steel, the wingtip light wiring is near, and the pod's own camera draws up to 700 mA a few centimetres away. Survey before placing it.

A dual-antenna Unicore UM982 kit (about $250 to $325) would give a heading free of magnetism, but needs a 1 to 2 m antenna baseline, and GPS track less the learned wind already does that job. Deferred.

### Static pressure

Nothing affordable clearly beats the **BMP585**: gel-filled, ported for a tube, ±85 Pa after soldering over −40 to +85 °C (±23 ft at sea level), 0.08 Pa noise ([BMP585 datasheet](https://www1.futureelectronics.com/doc/Bosch%20Sensortec/bst-bmp585-ds003.pdf)). Bosch's datasheet and product page disagree on its accuracy and yearly drift. It stays in the pod.

What is wrong is the pair. The cabin's BMP580 is the same Bosch family, and capacitive like it. ALT DISAGREE compares the two against the difference learned while they agreed ([Sensors](../systems/sensors.md), SNS-025), so an error both share cancels in that difference and is never seen. A piezoresistive ST part in the cabin makes the errors independent: the **LPS22DF** (±20 Pa from −20 to +65 °C) or the industrial **ILPS22QS** (−40 to +105 °C, no hobby breakout). With the BMP580 kept, a failing cabin sensor is outvoted two to one. A second pod sensor on the same port adds little: it freezes with the port, which the GPS altitude check already catches.

Mixing principles risks a little drift in the learned difference. Worst case, a pod cooling 40 K while the cabin warms 10 K moves it about 36 Pa, about 14 ft at 10,000 ft, against the 50 ft threshold (arithmetic from the datasheets' temperature coefficients). The pressure sweep below checks it.

Not usable: the automotive pressure sensors (±1 to 2 kPa, hundreds of feet), Honeywell's MPR and ABP2 absolute parts (about ±700 ft) and the TE MS5837 (−20 °C). Infineon's DPS368 is capacitive and less accurate.

### Airspeed

Every cheap bridge sensor that reaches the DA40's 178 KIAS needs a zero, and the zero moves with temperature. The MS4525DO is accurate only from −10 °C and operates to −25 °C (TE's datasheet; Matek's page claims −40 °C).

- **TE MS5525DSO-DB001DS**: ±1 psi (206 kt full scale), runs on 3.3 V, so the rev B board's 5 V level shift goes, and operates to −40 °C, though accurate only from 0 °C. Drivers exist in ArduPilot and PX4. Back in stock at LCSC.
- **Sensirion SDP3x**: measures flow through itself, not a diaphragm, so it fails differently. Its zero is within 0.1 Pa and drifts under 0.01 Pa a year, calibrated from −40 to +85 °C ([SDP3x datasheet](https://cdn.sparkfun.com/assets/0/e/9/e/9/SDP31_datasheet.pdf)). Its range is short: 55 kt for the SDP31, about 96 to 100 kt for the SDP33 (**not verified**: from ArduPilot's scale factor, not the datasheet).

The pair works because of that. While the speed is within the SDP's range (taxi, take-off roll, approach, slow flight), the bridge's reading less the SDP's is the bridge's zero at its present temperature. That could retire the still-air zero before flight. Above it, the check becomes "SDP at its limit, so the bridge must read above about 96 kt". The SDP needs a density correction, a calibration through the real 4 mm probe (ArduPilot's constants are for one particular tube) and a water trap, since it must stay dry. Both share the pitot, so icing still fools both; IAS DISAGREE against GPS and the wind stays the cover.

Avoid ±20 inH₂O parts, which stop at 175 kt, and the Matek ASPD-DLVR (124 kt, −25 °C). The Superior ND, Amphenol DLHR and Honeywell HSC are accurate but stop at −20 or −25 °C. For angle of attack near the stall, a second SDP33 fits.

## Compare, select, and fuse only where one fixes another

Certified and drone practice agree: separate channels, compared, not one filter fed by everything. ArduPilot runs one filter per IMU and switches between them ([EKF3 lanes](https://ardupilot.org/plane/docs/common-ek3-affinity-lane-switching.html)); PX4 runs one per IMU and magnetometer. Two units detect a fault and three are needed to say which ([Zanetti et al.](https://sites.utexas.edu/near/files/2022/05/imufdi.pdf)). A single filter fed by every sensor can explain a slow fault away by adjusting its own states.

- **Cabin channel.** `Ahrs.h` runs once per IMU. The display takes the better IMU's; the other is a hot spare and an in-box monitor, its raw rates compared after turning both into one frame.
- **Pod channel.** The planned GPS-free filter on the pod's first IMU, with the second as its in-box monitor. Its health word carries each IMU's self-test, clipping counts and the in-box difference.
- **The panel's monitor** compares bank and pitch, with GPS bank as a third vote; rates per axis are designed and not built. This research adds four things:
  1. An allowance for the link's timing skew: 20 ms at 100 °/s is already 2°.
  2. An allowance for the wing bending and twisting at the tip, where MK2 would hang.
  3. Thresholds that grow with the manoeuvre, as AC 23.1311-1C's heading comparator does: 6° level, 6° plus half the bank, 12° beyond 6° of bank ([AC 23.1311-1C](https://www.faa.gov/sites/faa.gov/files/2022-11/AC23.1311-1C.pdf)).
  4. A **no comparison** state separate from a disagreement, so a stale pod reply never reads as agreement. Garmin keeps the two apart the same way.
- **Selected, not blended.** A blended horizon hides which channel failed and pulls a good one toward a bad one before the monitor trips, which turns a Major condition back into a misleading one. Garmin's G3X does not decide between sources either.
- **Fusion where one sensor fixes another's known weakness**, without feeding the channel that checks it: the SDP zeroing the bridge, GPS track steadying the compass, the pair of cabin barometers isolating a failed one.

For reference, Garmin's G1000 comparators trip at 5° pitch, 6° roll, 6 to 10° heading, 200 ft and 10 to 15 kt ([G1000 reference](https://www.manualslib.com/manual/1449658/Garmin-G1000.html?page=85)). Ours must still come from flight data.

## Bench tests before the next board

| Test | What to run | What it decides |
| --- | --- | --- |
| Allan variance | Each candidate IMU still, for 6 to 12 hours, at two or three temperatures | Bias instability and noise on our boards; few chip IMUs publish them |
| Cold soak | Every pod part to −40 °C and up to +60 °C: gyro and accelerometer bias, magnetometer offset, barometers against a reference, the bridge zero against the SDP, the cell | Temperature tables; whether the ICM-42688-P can stay; cold starts |
| Magnetic survey | On the aircraft: field against distance from the eyelet and mount, with wingtip lights, strobes and the pod camera on and off; the same at the belly; then a compass swing both ways | Wing or belly, and where in the pod |
| Barometer pressure sweep | Pod and cabin sensors in one jar, 1013 to about 700 hPa at climb rates, with a temperature step on one | That the learned difference stays well inside 50 ft |
| SDP through the probe | SDP33 and bridge behind the real 4 mm pitot, filter and tubing, against a manometer | The probe's correction and the zero estimator's limits |
| Cabin SPI bring-up | SCH16T on IO47, IO48, IO26, IO27 and IO28; 100 cold power cycles of each IMU | Option A, and whether the BNO085's cold start retires it anyway |
| Run-up vibration | Clipping counts on every IMU through an engine run-up | Accelerometer range and mounting |

## What an approval asks of a part

No sensor is approved on its own. NORSEE, an STC and a TSO each approve the whole unit; DO-160G tests the finished unit, and DO-254 covers complex custom hardware, not bought-in sensors ([Routes](../certification/routes.md)). What a part needs is to be usable in a unit that is approved:

- The chip itself on our own board, not a breakout.
- Bought from an authorised distributor with a traceable lot: never the unbranded RM3100 boards in a unit.
- A published reliability or qualification report, for the failure rates the safety assessment needs.
- A temperature rating that covers the job: −40 °C for the pod.
- A long production life, such as ST's ten-year programme.
- No closed software in the attitude path. The BNO085's raw readings still pass through its own processor's firmware, which counts against it as the main attitude source.

Test instruments used for evidence need calibration certificates: the HT-1890s and the thermocouples are for development, the Dwyer 477B-1 or a water column for anything submitted.

## Open questions

- Whether the P4 routes SPI to the five cabin pins (option A depends on it).
- The SCH16T's driver, and its evaluation board's lead time (6 to 42 weeks quoted).
- Live LCSC stock for the IIM-42652, BMI088, MMC5983MA, LPS22DF and ILPS22QS; no LCSC number found for the ILPS22QS or SDP33. One seller says the ICM-42688-P is not for new designs: **not verified**.
- The SDP33's range and figures from its own datasheet.
- On the aircraft: how far the wing tip flexes against the fuselage, whether the camera mount stays put, whether the eyelet is steel, and the link's delay from under the wing.
- What DO-334 and TSO-C201 ask of an AHRS, and when DO-178C lets dissimilar channels lower a software level: not found in free sources.

## Sources

The notes behind this page cite datasheets and listings in full. The main ones are linked above; also:

- [PX4 EKF2](https://docs.px4.io/main/en/advanced_config/tuning_the_ecl_ekf.html), [PX4 Pixhawk 6X](https://docs.px4.io/main/en/flight_controller/pixhawk6x.html) (each IMU on its own bus and supply) and [ArduPilot IMU temperature calibration](https://ardupilot.org/copter/docs/common-imutempcal.html)
- [FAA AC 20-181](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-181.pdf): an attitude unit's behaviour on loss of aiding must be defined
- [ISM330DHCX datasheet](https://cdn.sparkfun.com/assets/d/4/6/d/f/ism330dhcx_Datasheet.pdf), [BMI088 datasheet](https://cdn.sparkfun.com/assets/c/c/e/4/7/BMI088_Datasheet.pdf), [LPS22DF datasheet](https://www.st.com/resource/en/datasheet/lps22df.pdf), [ILPS22QS datasheet](https://www.st.com/resource/en/datasheet/ilps22qs.pdf)
- [ArduPilot SDP3x driver](https://github.com/ArduPilot/ardupilot/blob/master/libraries/AP_Airspeed/AP_Airspeed_SDP3X.cpp), [Matek ASPD-4525](https://www.mateksys.com/?portfolio=aspd-4525)
- [Holybro UM982](https://holybro.com/products/h-rtk-unicore-um982)
