# Parts and alternatives

**In use** means the part runs on the current prototype. **Candidate** means the part still needs integration or testing. Check the relevant build guide before choosing a substitute.

How to build with the parts in use is in [Build the hardware](../docs/guides/build-the-hardware.md#parts). Why each sensor was chosen, and what was passed over, is in [Better sensors](../docs/design/sensor-hardware.md). The [revision B bill of materials](pod-board/bom.csv) describes the earlier MK3 board. The [new sensor plan](pod-mk3/README.md) follows MK1-B.

## Cabin unit

| Part | For | State | Notes |
| --- | --- | --- | --- |
| Elecrow CrowPanel Advanced 5-inch ESP32-P4, DHE04005D | The panel | In use | Its JTAG pins (GPIO2 to 5) drive the display, so no debug probe can be attached. The board controller at I²C 0x2F runs the backlight and the amplifiers and does not tolerate frequent reads. |
| Adafruit BNO085 breakout | Attitude and compass | In use | UART at 3 Mbaud. Becomes the backup once the pod carries the primary IMU and magnetometer. Its compass is unusable in a car. Retired from the [breakout build](breakout-build/README.md#cabin): no pins left for it, and the MMC5983MA is the cabin's compass there. |
| Adafruit BMP580 breakout | Cabin static pressure | In use | I²C 0x47 or 0x46. Read 36 ft high at 55 to 70 kt on the road test: the cabin's pressure moves with speed. |
| Adafruit VEML7700 breakout | Cabin light, automatic brightness | In use | I²C 0x10. |
| SparkFun GNSS L1/L5 breakout, NEO-F10N, with u-blox ANN-MB5 antenna | GPS | In use | UART at 115200. |
| Speaker, 4 Ω, 3 W | Spoken alerts | In use | |
| ST STEVAL-MKI224V1 (LPS22DF) | A barometer from a second maker, cabin or pod | Candidate | DIL24 adapter with pin headers: bulky in a pod, fine on a breadboard. I²C 0x5C or 0x5D. |
| Murata SCH16T-K01-PCB | The best affordable gyro, on the bench against the ICM-45686 and the ISM330DHCX: their drift over hours and in the cold decides whether it goes in the cabin or the pod | Candidate | SPI only, 3.0 to 3.6 V, 36 to 47 mA. PX4 has a public driver ([sch16t](https://github.com/PX4/PX4-Autopilot/tree/main/src/drivers/imu/murata/sch16t)); the full datasheet comes from Murata on request. The CrowPanel has no free SPI port while the BNO085 holds UART1; in the [breakout build](breakout-build/README.md) it sits on the monitor processor's SPI. [Better sensors](../docs/design/sensor-hardware.md#imus) |
| Riverdi RVT50HQTNWC00-B | The screen for the panel's own hardware: 5 in, 800 × 480, IPS, 850 cd/m², optically bonded capacitive touch, RGB | Candidate | Plain panel with no microcontroller. Not the RVT50HQ**S**NWC01-B: the S is Riverdi's STM32U5 version, a whole computer behind the glass. Backlight 12 V at 140 mA with no driver of its own. [The screen](breakout-build/README.md#the-screen) |
| Adafruit 40-pin TFT Friend (1932), two | Breaks the screen's 40-pin tail out to pins, with the backlight's boost driver | Candidate | Ships at 25 mA: raise it to about 125 mA, never past the screen's 140. |
| 40-pin 0.5 mm flex cables: Samtec FJH-40-D 8 in and 12 in, Parlex 050R40 2 in and 4 in, Adafruit 4933 25 cm | Moving the screen away from the boards | Candidate | Through the Adafruit 4523 extender, which joins pin 1 to pin 40, only cables with contacts on the same side work: the Samtec D and the Parlex 050R40-xxB (top contacts both ends) are. The 4933 is A-B: never in the screen's chain. |
| Adafruit 40-pin FFC extender (4523) | Joins the screen's tail to a cable | Candidate | DigiKey 1528-4523-ND. |
| Crystalfontz CFA-BB-CS050Z10G-A0, 10-pin 0.5 mm flex breakout | The screen's touch tail to the P4 | Candidate | Contacts on both faces, so the tail fits either way up. The tail's 0.5 mm pitch is read from Riverdi's drawing: check with calipers. |
| Espressif ESP32-C6-DevKitC-1-N8 | Wi-Fi for the Olimex P4, which has none: ESP-Hosted over SDIO, as on the CrowPanel | Candidate | Out of stock when looked for. DFRobot DFR1054 is the stocked alternative; whether it brings out the C6's SDIO pins is not checked. |
| Waveshare Serial Expansion HAT (NXP SC16IS752) | Two UARTs on I²C for the GPS and the ADSBee, and four slow lines: the P4 has no pins left | Candidate | I²C 0x48. Its crystal and pull-ups are to be read off the board. |
| Adafruit MAX98357A I²S amplifier (3006) | The speaker on the Olimex P4, which has no amplifier | Candidate | About 3.2 W into 4 Ω at 5 V. |
| SparkFun MMC5983MA Qwiic (SEN-19921) | The cabin's compass in the breakout build, in place of the BNO085's: no maker shared with the pod's PNI RM3100 | Candidate | I²C 0x30. Cut its pull-up jumper: the Olimex has its own. |
| ADSBee 1421 developer kit | Traffic, for the breakout build | Candidate | 3.3 V only. Starts at 1 Mbaud: set it once to 115200 for the SC16IS752. Antenna included. |
| 5 V supply, 3 A or more (Raspberry Pi SC0445 on the bench; a USB-C power bank in the car) | The breakout build's cabin | Candidate | Peaks of 2 to 2.6 A with speech and the backlight. |
| ST NUCLEO-G431KB | The monitor processor: the SCH16T on its SPI, watching what the P4 draws | Candidate | STM32G431, Cortex-M4F. ST-LINK debugger and USB serial on the board. [A monitor processor](../docs/certification/safety/common-cause.md#a-monitor-processor) |

## Sensor pod

| Part | For | State | Notes |
| --- | --- | --- | --- |
| ELEGOO ESP32 development board (ESP32-WROOM-32) | Pod controller | In use | I²C on GPIO21 and 22 at 100 kHz, UART2 on GPIO16 and 17 for the laser. The default SPI pins (GPIO18, 19, 23, 5) are free; GPIO5 is a strapping pin. |
| Adafruit BMP585 breakout | Pod static pressure | In use | I²C 0x46 or 0x47. On the road test it read 76 ft high at 55 to 70 kt against standing, about 37 ft more than the cabin's: the port's place on the pod is to be reworked. |
| Matek ASPD-4525 (TE MS4525DO) with its pitot-static probe | Airspeed | In use | I²C 0x28, a 5 V part. Operates to −25 °C only, accurate from −10 °C. Zeroed in still air; not yet checked against a known pressure. |
| ERDI LR1200E2 laser rangefinder | Height above ground | In use | MK1 points down. The MK1-B window design points back for a slant distance test beyond the 4 m minimum. The [bench firmware](../firmware/pod-mk1b/README.md) leaves it off. |
| Sensirion SHT41 | Outside air temperature and humidity | In use | I²C 0x44. |
| mRo RM3100 external compass, I²C/SPI solderable (M10073) | The first source of heading; the panel's BNO085 is its backup | On hand, unwired | A genuine PNI sensor. I²C 0x20 to 0x23 by its address pins, or SPI. |
| RM3100 module, third-party (Amazon.ca B0D9VCGBRZ, sold as “PNI RM3100 Geomagnetic”) | To compare against the mRo board | Candidate | Unbranded board claiming the PNI parts. Supply voltage and how SPI or I²C is chosen are not stated on the listing: treat it as 3.3 V and check before wiring. |
| RM3100 module, third-party (Amazon.ca B0HSX2TX3L) | A second board from another seller: for the cabin, or a spare | Candidate | Its listing says ±800 µT, SPI and I²C, 3 V. The same cautions. |
| TDK EV_ICM-45686 evaluation board | The first source of attitude; the panel's BNO085 is its backup | On hand, unwired | Wire it on SPI, off the 100 kHz bus the airspeed sensor shares. One only: no spare. |
| Adafruit ISM330DHCX breakout (4502) | An IMU from a second maker | Candidate | STEMMA QT, I²C 0x6A or 0x6B. |
| Holybro MS5525DSO airspeed kit, with pitot tube | MK1-B primary airspeed | Selected | One MiniBoost powers the Holybro kit. Verify the harness, supply and data voltages against the [power plan](pod-mk1b/README.md#rear-toggle-and-power) before connection. |
| Aircraft Spruce static port 15161, aluminium | Static port trials | Candidate | 1/4 in hole, flush rivets. Sold for experimental aircraft. |
| Aircraft Spruce static port 15160, aluminium | Static port trials | Candidate | 1/8 in NPT female base. A second geometry to compare with the 15161. |
| Olimex ESP32-S3-DevKit-LiPo, two | MK1-B controller | Bare controller tested | ESP32-S3-WROOM-1-N8R8, native USB with its own debugger. Its LiPo charger (BL4054B, 100 mA) has no temperature input, so nothing stops it charging a cold cell: charge indoors. Its sense circuits sit on GPIO5 and 6, where pod board rev B put I²C. [The breakout build](breakout-build/README.md#pod) |
| EchoUAS Sensirion SDP3x airspeed sensor kit (SDP33), I²C version | MK1-B airspeed comparison near zero | On hand, unwired | ±1500 Pa. The DroneCAN version reads the sensor with its own microcontroller and sends it on a CAN bus, which the pod does not have. The I²C version's default address is 0x21; four addresses are selectable by solder jumpers. It clashes with the RM3100 only if that is strapped to 0x21, and in the breakout build the RM3100 is on SPI. Flow passes through it, so it needs a calibration through the real probe and a water trap. [Better sensors](../docs/design/sensor-hardware.md#airspeed) |
| [Meshnology 3000 mAh 3.7 V](https://meshnology.com/collections/frontpage/products/3-7v-3000mah-rechargeable-battery-for-arduino-esp32) | MK1-B, 65 × 36 × 10 mm | Selected for fit | Match the exact plug to the 2 mm BAT harness. Check polarity, pack rating and charger compatibility first. |
| [TPS22918DBVT](https://www.ti.com/product/TPS22918) and PCB3007-1 | U2 switches monitored cell voltage directly to the laser | Proposed | 1 µF at IN and 100 nF at OUT. 100 kΩ ON pull-down. GPIO4 via 1 kΩ. Verify laser startup and implement low-voltage cutoff. [Circuit](pod-mk1b/Battery-power.png) |
| Two [ZVNL110A](https://www.diodes.com/part/view/ZVNL110A) and a 100 kΩ resistor | USB inhibits both sensor supplies | Proposed | Q1 sinks U1 EN, Q2 sinks U2 ON. Check pinout and shutdown. |
| Holybro I²C harness | Separate power from the 3.3 V bus | Test first | Fit a translator with powered-off isolation only if required. Check levels and leakage before connection. |
| [Adafruit MiniBoost 4654](https://www.adafruit.com/product/4654) | U1 supplies the Holybro alone | Proposed | 5.2 V nominal. Check 4.75–5.25 V including transients under light load. Keep it off the [LR1200E2](https://erdicn.com/products/lr1200e2-laser-distance-sensor-with-2-10hz-adaptive-frequency). |
| [STWD100NYWY3F](https://www.st.com/resource/en/datasheet/stwd100.pdf) with [PA0086C mounting board](https://www.chipquik.com/datasheets/PA0086C.pdf) | Restarts the MK1-B computer if it stops checking in | Selected for bench tests | Usually takes 1.6 seconds. Leave the small RUN cap off until the software is ready. See [connections](pod-mk1b/Watchdog.png). |

## Calibration and test equipment

| Part | For | State | Notes |
| --- | --- | --- | --- |
| HT-1890 digital manometer, ±13.79 kPa, two of them | Leak checks and quick pressure readings; two, so one can be read against the other | Candidate | Claims ±0.3 % of full scale, which is ±41 Pa: about ±2 kt at 60 kt. No calibration certificate, so it is to be checked against a water column before anything is calibrated with it. |
| Water U-tube manometer covering 4.3 kPa (Dwyer 1221-24-W/M, or 2 m of clear tube on a steel rule) | The reference pressure for the airspeed check, 0 to 160 kt | Candidate | The HT-1890 has no calibration certificate. |
| Two 60 mL Luer-lock syringes with tubes, 3-way Luer stopcocks, ten Luer-to-barb adapters, three 1/8 in brass barbed tees, 3 m of 3 mm bore silicone tube | Setting and holding a pressure on the pitot line | Candidate | A closed stopcock holds the pressure for the leak check. |
| Bosch GLM100-23 laser distance meter, 30 m, ±1.5 mm | A measured height for the laser check, beyond its 4 m minimum | Candidate | |
| Rosonway RSH-A37S 7-port powered USB hub | Switching the panel's power from a script, for the reset soak | Candidate | On uhubctl's list of hubs that switch a port's power; makers change chips without notice, so try it on arrival. |
| FNIRSI FNB58 USB power meter | The panel's supply voltage and current around a reset | Candidate | |
| SparkFun TOL-18627 logic analyser, 8 channels, 24 MHz | The serial and I²C lines around a reset | Candidate | Use it with sigrok or PulseView. |
| Adafruit MCP9600 thermocouple amplifier (4101), two | The air temperature beside the sensors in the cold soak, logged with their readings | Candidate | I²C, STEMMA QT. A sensor's own temperature is its die's. |
| Type-K thermocouple probes, two | One for each MCP9600, which only reads a probe screwed into it | Candidate | Fibreglass, rated −40 to +480 °C: past −40 the reading holds, the rating is the insulation's. Yellow is +, red is −. Equivalents: SparkFun SEN-00251 (Mouser 474-SEN-00251), Adafruit 270. Not a stainless probe with a plug: those are often rated from 0 °C and do not fit the screw terminals. |
| Adafruit INA228 STEMMA QT power monitor (5832) | Primary battery monitor for the [MK1-B pod](pod-mk1b/README.md) | On hand, unwired | I²C at 0x40. Measures the cell lead. The FNB58 sees only the USB side. |
| Olimex ESP32-P4-DevKit | The breakout build's cabin processor: a P4 that takes a debugger | Candidate | USB JTAG, about €16, one per customer from Olimex. No Wi-Fi and no audio on the board. Its revision F lists the ESP32-P4NRW32X, a revision 3 chip, and the panel's firmware runs only on revision 1.x: read the chip's revision before flashing. [The breakout build](breakout-build/README.md#check-the-p4s-chip-revision-first) |
| Adafruit INA219 (904) or INA260 | The pod's power draw as an alternative to the INA228 | Candidate | |
| Two more Adafruit MCP9600 (4101), with two type-K probes | Four channels for the cold soak: two are too few | Candidate | |
| STEMMA QT cables and jumper leads | Wiring the breakouts | Candidate | |

## Alternatives considered

| Part | Why not |
| --- | --- |
| A second Matek ASPD-4525 | The pod already has one. |
| Sensirion SDP810-500PA | Reads to 500 Pa, about 55 kt: a reference for the low end only. |
| A JTAG probe for the panel | Its JTAG pins drive the display. |
| Dwyer 477B-1 digital manometer | ±5 Pa, about $790: only if a traceable instrument is asked for. |
| Xsens MTi-3 development kit, as a reference attitude | About $420 to $550. It has no speed or GPS input, so in a long steady turn it drifts toward level as any unaided unit does: a reference on the bench and in short car turns, not in flight. One that is good in the air needs GPS aiding and costs more. |
| A second EV_ICM-45686, or the Mikroe 6DOF IMU 27 Click | A spare for the pod's IMU. Waiting for a replacement is acceptable. |
| TDK DK-45686 | TDK's development kit: the ICM-45686 with TDK's own microcontroller, for TDK's PC software, at three times the EV board's price. |
| Sensirion SEK-SDP31 | The SDP31 reads to 500 Pa, about 55 kt. |
| ThunderFly TFPITOT01 | An SDP33 built into a whole pitot tube, about $450. The pod has its pitot. |
| Waveshare ESP32-P4-NANO | Its C6 and audio are on the board, but its schematic leaves 16 GPIO free (Waveshare's 28 counts pins wired to them): too few for the screen, the C6 and the serial ports. Revision 3 chip. |
| Espressif ESP32-P4X-Function-EV-Board | Out of stock, and $60 to $94 against the Olimex board's €16. |
| Espressif ESP32-S3-DevKitC-1-N8R8 | Out of stock; the Olimex S3 board does the same job. Any S3 board but the "V" modules would, whose GPIO 47 and 48 run at 1.8 V. |
| Riverdi RVT50HQSNWC01-B (STM32U5 embedded display) | The same glass with Riverdi's own STM32 driving it and a 6 to 48 V input, $184. The P4 cannot reach the screen through it. |
| A second ESP32 in each unit | Two of the same chip and code fail together, and switching between them is itself a hazard: [A monitor processor](../docs/certification/safety/common-cause.md#a-monitor-processor). |
| TI LAUNCHXL2-TMS57012 (Hercules, lockstep cores) and NXP S32K144EVB-Q100 | Safety microcontrollers for the monitor: worth it only if the monitor must meet a higher level than the main channel. The S32K is the choice if ST should not appear on both sides of the comparison. |
| Seeed reComputer RK3576 | Parked. A second computer for 3D and a larger screen: [Graphics hardware](../docs/design/graphics-hardware.md#the-rk3576-as-a-second-computer). |
