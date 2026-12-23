# The breakout build: the boards' parts, before the boards

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

The step between the development boards in use now and circuit boards of our own. Each part chosen for the cabin and pod boards sits on its own breakout, wired to a development board with the same processor the board will carry. Use this build to verify the buses, addresses and pin choices before laying out a board. It has not been wired. Every part's state is in [Parts](../parts.md).

The pin maps below are read from the boards' own KiCad files and netlists: the Olimex ESP32-P4-DevKit revisions B to F, and the Olimex ESP32-S3-DevKit-LiPo revision B. Anything not proven that way is marked.

## Check the P4's chip revision first

The panel's firmware is built for ESP32-P4 revision 1.x only (`CONFIG_ESP32P4_SELECTS_REV_LESS_V3`, highest revision 1.99, in the Arduino core 3.3.4 libraries). Revision 3.x chips cannot run the same image ([Espressif](https://documentation.espressif.com/esp32-p4-chip-revision-v3.x_user_guide_en.html)). Olimex's revision F board lists the ESP32-P4NRW32X, a revision 3 chip, so the board may well carry one. Read the revision letter on the board and the chip revision (`esptool chip_id`, or the boot log) before flashing anything.

The move to a core built for revision 3 is the next firmware task whatever the Olimex reads: the cabin board's own chip, the P4NRW32X, is revision 3, and Espressif is ending revision 1.3 ([PCN202600801](https://documentation.espressif.com/en/PCN202600801_ESP32-P4_Chip_Revision_v3.2_Upgrade_Chip_Revision_v1.3_Demand_Collection_and_EOL_Plan_Description.html)). It needs ESP-IDF 5.5.3 or later, a recheck of the code that reads P4 registers directly (the AXI-DMA underflow flags, the cache counters, the UART0 FIFO), and a C6 image matching the new ESP-Hosted.

## Cabin

| Role | Part |
| --- | --- |
| Processor | Olimex ESP32-P4-DevKit |
| Wi-Fi | Espressif ESP32-C6-DevKitC-1-N8, running ESP-Hosted's own `esp32c6-v2.6.4.bin` over SDIO |
| Screen | Riverdi RVT50HQTNWC00-B V2.0A, two (one spare), through an Adafruit 40-pin TFT Friend (1932) |
| Screen cables | Adafruit 4523 extender; Samtec FJH-40-D 8 and 12 in; Parlex 050R40-51B and -102B |
| Touch | Crystalfontz CFA-BB-CS050Z10G-A0, a 10-pin 0.5 mm breakout with contacts on both faces |
| Serial ports and slow lines | Waveshare Serial Expansion HAT (NXP SC16IS752, two UARTs) at I²C 0x48 |
| Monitor | ST NUCLEO-G431KB, with the Murata SCH16T-K01-PCB on its SPI |
| IMU | Adafruit ISM330DHCX (4502) |
| Static pressure | ST LPS22DF (STEVAL-MKI224V1) and the Adafruit BMP580 |
| Magnetometer | SparkFun MMC5983MA (SEN-19921) |
| Light | Adafruit VEML7700 |
| GPS | SparkFun NEO-F10N with the u-blox ANN-MB5 |
| Traffic | ADSBee 1421 developer kit, set to 115200 baud |
| Audio | Adafruit MAX98357A I²S amplifier (3006) and the 4 Ω 3 W speaker |
| Power | 5 V, 3 A at least: Raspberry Pi SC0445 on the bench, a USB-C power bank in the car |
| Storage | microSD, 32 GB or more | |

The **BNO085 is retired** from the build. Its compass is unusable in a car, it is deaf on about one power-up in three, and it is the only part that would need two more of the P4's pins. Its I²C mode is not an option on the ESP32: its clock stretching is a known problem there. The cabin's compass is the MMC5983MA: no maker is shared with the pod's PNI RM3100.

**Not the Waveshare ESP32-P4-NANO.** Its schematic leaves 16 GPIO free, 18 without its USB JTAG; Waveshare's 28 counts header pins already wired to its codec, its C6, its serial chip and its card's power. The Espressif Function EV board brings out about 22 and the DFRobot FireBeetle 2 P4 24. The Olimex has the most: 33.

### Fitting the cabin on 31 pins

The Olimex brings out 33 GPIO: GPIO2 to 19 on EXT1, GPIO20 to 23, 26, 27, 32, 33, 46 to 48, 53 and 54 on EXT2, and GPIO37 and 38 on the small pUEXT socket. The I²C bus takes GPIO7 and 8. Ethernet keeps GPIO28 to 31, 34, 35 and 49 to 52, none on a header. The P4's reset (CHIP_PU) is on EXT2.14 and its high-speed USB on EXT2.19 and 20. EXT1 and EXT2 probably come without pins: Olimex's parts list marks them "NA".

The screen in 16 bits, the C6 on SDIO and the audio do not fit beside the serial ports. Five choices make them fit, and keep Wi-Fi as it runs today:

1. **The screen in DE mode.** The ST7262 is put in DE mode by tying HSYNC and VSYNC to ground; it has no mode pin ([ST7262E43](https://dl.espressif.com/dl/schematics/ST7262E43_V0.1_201905.pdf)). ESP-IDF takes −1 for both. Two pins. The Riverdi's driver is the ST7262-G4, so the first picture is the proof.
2. **GPS and traffic through the SC16IS752.** Its two UARTs take the GPS and the ADSBee; its RTS and CTS lines are two outputs and two inputs: touch reset, touch interrupt and the amplifier's shutdown. Seven pins.
3. **The monitor owns DISP**, the screen's on line, and the P4's reset.
4. **The BNO085 retired.** Two pins.
5. **R16 off the Olimex**, a 22 Ω 0402 between GPIO3 and the card socket's detect contact. GPIO3 then drives the backlight, with the board's 4.7 kΩ to ground holding it off at reset. Card detect is given up; the firmware never used it.

The C6's reset has to stay on a P4 pin: the Arduino core refuses a reset pin below zero, and ESP-Hosted pulses it itself at every start.

| Signal | GPIO | Olimex pin | To |
| --- | --- | --- | --- |
| PCLK | 4 | EXT1.5 | TFT Friend CLK. Shortest wire, ground beside it on EXT1.2 |
| DE | 5 | EXT1.6 | TFT Friend DE |
| Blue 0 to 4 | 6, 9, 10, 11, 12 | EXT1.7, 10 to 13 | DB3 to DB7 |
| Green 0 to 5 | 13 to 18 | EXT1.14 to 19 | DG2 to DG7 |
| Red 0 to 4 | 19, 54, 53, 27, 26 | EXT1.20, EXT2.3, 4, 16, 17 | DR3 to DR7. GPIO26 and 27 at 25 MHz are unproven: swap them with the I²S lines if red shows errors |
| HSYNC, VSYNC, the colours' low bits | — | — | Ground, at the TFT Friend |
| Backlight | 3 | EXT1.4 | Gate of an N-MOSFET pulling the TFT Friend's backlight control low; inverted PWM at 20 to 50 kHz. After R16 is off |
| C6 reset | 2 | EXT1.3 | C6 EN (J1.2). The board's user LED lights while the C6 is held |
| SDIO CLK, CMD, D0 to D3 | 20, 21, 22, 23, 32, 33 | EXT2.13 to 8 | C6 IO19, IO18, IO20 to IO23. Pull-ups of 10 to 51 kΩ on CMD and D0 to D3 at the C6; wires under 10 cm |
| I²S BCLK, WS, DOUT | 46, 47, 48 | EXT2.7, 6, 5 | MAX98357A. These pins are powered by the P4's LDO 4: firmware turns it on at 3.3 V first |
| Monitor UART | 37 out, 38 in | pUEXT 3 and 4 | NUCLEO D0 and D1 |
| I²C | 7, 8 | EXT1.8, 9 | Every cabin I²C part. 2.2 kΩ pull-ups on the board, 400 kHz |
| Reset | CHIP_PU | EXT2.14 | NUCLEO A3, open drain |
| USB high speed | — | EXT2.19, 20 | A USB breakout, for the card as a USB disk. Twisted, under 5 cm |
| Flashing and console | 24, 25 | The board's USB-C | The P4's own USB serial and JTAG, no bridge chip |
| microSD | 39 to 44, power 45 | On the board | |

That is 31 of 31. pUEXT also carries GPIO4, 5, 53 and 54, which are screen lines here: wire only its pins 1 to 6. The prebuilt libraries send the boot log and console on UART0, which comes out on GPIO37 and 38, so the monitor's messages carry a CRC and resynchronise; the console moves to the USB-C.

If DE mode fails, two moves each free a pin: the backlight PWM made by the NUCLEO (D3, TIM3) from a brightness the P4 sends it, which also spares R16; and the C6's EN on the SC16IS752 with a dummy reset pin for ESP-Hosted, which is untested.

| SC16IS752 | To |
| --- | --- |
| TXA, RXA | GPS, at 115200 or lower, UBX only |
| RTSA | Touch reset (tail pin 7), 10 kΩ up to 3.3 V |
| CTSA | Touch interrupt (tail pin 9), optional |
| TXB, RXB | ADSBee, at 115200 |
| RTSB | MAX98357A SD: high on, low off |

Its interrupt is not connected: the firmware polls it every 2 to 4 ms, since a 64-byte FIFO fills in 5.6 ms at 115200. The ADSBee starts at 1 Mbaud, which the chip's 14.7456 MHz crystal cannot make: set it once through its own programmer with `AT+BAUD_RATE=CONSOLE,115200` and `AT+SETTINGS=SAVE`. The Waveshare board has a Raspberry Pi header; take 3.3 V, SDA, SCL and ground from pins 1, 3, 5 and 6, after checking its power entry and crystal.

### The monitor

The SCH16T board has no regulator and no pull-ups; both its supplies must be fed. It plugs straight onto the NUCLEO's 3.3 V and SPI.

| NUCLEO | To |
| --- | --- |
| D13, D12, D11, D10 (SPI1) | SCH16T J2-6 SCK, J2-4 MISO, J2-5 MOSI, J2-3 CS. Mode 0 at 1 to 2 MHz to start |
| 3V3, GND | SCH16T J2-2 and J1-8; ground on J1-6, J1-7, J2-1 |
| D9 | SCH16T J1-2 reset |
| D6 | SCH16T J3-3 DRY_SYNC, optional |
| D0, D1 (USART1) | P4 GPIO37, GPIO38 |
| D2 | DISP (TFT Friend), 10 kΩ to ground: a dead monitor leaves the screen dark |
| D3 | Gate of a second N-MOSFET on the backlight control: either processor can darken it |
| A3, open drain, 100 to 330 Ω | P4 reset, EXT2.14 |
| A0, A1 | A red LED; a piezo through a transistor |

Leave A4, A5, D4 and D5 alone (bridges SB2 and SB3 join them in pairs), D7 and D8 (not connected), and A2 and A7 (the ST-LINK's serial port). SB4 puts the trace output on D13: do not enable it. In the rig the NUCLEO takes 5 V on its 5V pin through its own 0.5 A fuse, with USB plugged in after. PX4 has a public SCH16T driver to start from ([PX4](https://github.com/PX4/PX4-Autopilot/tree/main/src/drivers/imu/murata/sch16t)); its SPI mode, clock limit and reset polarity wait on Murata's datasheet, which is to be asked for now.

Since the monitor drives DISP, it keeps the screen's power order: DISP up at least 10 ms after power, backlight at least 250 ms after the picture starts, and only once the P4 reports frames running.

### The cabin's I²C bus

| Address | Part |
| --- | --- |
| 0x10 | VEML7700 |
| 0x30 | MMC5983MA |
| 0x40 | INA228, when fitted for a test |
| 0x41 | ILI2132A touch |
| 0x47 | BMP580 |
| 0x48 | SC16IS752 |
| 0x5C | LPS22DF, SDO to ground |
| 0x60 to 0x67 | MCP9600s, in the cold soak |
| 0x6A | ISM330DHCX |

No clash. The pull-ups need watching: the Olimex's 2.2 kΩ beside three Adafruit boards' 10 kΩ is about 1.3 kΩ, and the SparkFun board's own pull-ups would take it past the bus's 3 mA. Cut the SparkFun's jumper, and measure SDA and SCL to 3.3 V with the power off once everything is on. One bus carries the flight sensors and the touch alike, a common cause the cabin board splits in two. The LPS22DF's board needs CS tied to 3.3 V and SDO to ground for I²C, and has no pull-ups.

### Power

About 1.0 to 1.4 A at 5 V, peaks of 2 to 2.6 A when speech and the backlight coincide with Wi-Fi sending; estimates, to be measured with the FNB58. The backlight is the largest steady load, about 0.35 A. 5 V comes in once, through a 3 to 4 A polyfuse and 470 to 1000 µF, and goes out to the TFT Friend, the amplifier (with 220 to 470 µF of its own), the GPS and the NUCLEO. 3.3 V parts take the P4 board's or the NUCLEO's regulator; the touch's 107 mA comes from the P4 board, not the TFT Friend's small regulator. Whether the Olimex's +5V pin is a safe input while its USB-C is plugged in is not checked.

## Pod

The pod half of this build is **MK1-B**, with the next board's parts. What feeds what is drawn in [pod-diagram.svg](pod-diagram.svg) (`python diagram.py` redraws it). The [window pod](../pod-mk1b/README.md) is a fit prototype for this rig. Its power monitor seat fits the INA228 QT envelope.

| Role | Part |
| --- | --- |
| Processor | Olimex ESP32-S3-DevKit-LiPo (ESP32-S3-WROOM-1-N8R8), two |
| IMU | TDK EV_ICM-45686, on SPI |
| Magnetometer | mRo RM3100 (M10073), on its own SPI |
| Airspeed | Holybro MS5525DSO kit with its pitot, 0x76 |
| Airspeed zero | EchoUAS SDP33 kit, I²C, 0x21 |
| Static pressure | Adafruit BMP585, 0x47 |
| Outside temperature and relative humidity | Sensirion SHT41, 0x44, isolated from the electronics |
| Slant range on the window rig | ERDI LR1200E2 |
| Power draw | Adafruit INA228 QT, 0x40, in the cell's lead |
| Cell | Meshnology 1S, 3000 mAh, 3.7 V, 65 × 36 × 10 mm. Check connector, protection and polarity |
| Laser | Monitored cell through U2, a TPS22918 switch. Keep 3.3–5.0 V at the module under load |
| Holybro | U1, one Adafruit 4654 MiniBoost. Confirm 4.75–5.25 V at the airspeed board including startup |
| Watchdog | STWD100NYWY3F on a PA0086C mounting board. Leave its RUN cap off during setup |

### The S3 board's fixed pins

See the [illustrated MK1-B terminal guide](../pod-mk1b/Terminals.pdf) and [Olimex header map](../pod-mk1b/Headers.png). With USB at left and the components facing you, EXT1 runs along the top and EXT2 along the bottom. Both start at the antenna end.

The board has no solder jumpers: its sense circuits are wired to the pins. GPIO5 senses USB power through 220 k and 470 k; GPIO6 senses the cell through 470 k and 150 k with 100 nF, a ratio of 4.133; GPIO38 is the green LED, lit low; GPIO0 is the button; GPIO47 and 48 carry 2.2 kΩ pull-ups and the pUEXT socket's I²C; GPIO43 and 44 go to the CH340X serial chip; GPIO19 and 20 are the native USB; GPIO35 to 37 belong to the PSRAM. GPIO3's pull-up selects USB JTAG, which leaves the JTAG pins 39 to 42 free.

Revision B of the [pod board](../pod-board/README.md) put I²C on GPIO5 and 6, where a 100 nF capacitor would stop the bus. The rig moves it, and revision C should take this map as it stands:

| Signal | Rev B | Rig | Header |
| --- | --- | --- | --- |
| I²C SDA, SCL | 5, 6 | 48, 47 | EXT2-16, 17. 100 kHz for the SDP33 |
| Cell voltage | 1 | 6 (board divider) | EXT1-6 |
| Power present | 4 | 5 (board divider) | EXT1-5. The first board has 220 kΩ on top. With USB connected the reading reached the converter limit of 3.1 V. Use it only to detect USB presence. |
| BMP585 interrupt | 7 | 7 | EXT1-7 |
| RM3100 data ready | 8 | 8 | EXT1-12 |
| IMU interrupt 1 | 9 | 9 | EXT1-15 |
| IMU CS, MOSI, SCK, MISO | 10 to 13 | 10 to 13 | EXT1-16 to 19 |
| RM3100 CS, SCK, MOSI, MISO | — | 42, 41, 40, 39 (second SPI) | EXT2-6 to 9 |
| Laser receive (ESP transmit) | 15 | 15 | EXT1-8 |
| Laser transmit, 1 kΩ in series | 16 | 16 | EXT1-9 |
| USB inhibit | 17 | USB | EXT1-21 drives Q1 and Q2 gates. Drains go separately to U1 EN and U2 ON |
| Laser power enable | — | 4 | EXT1-4 to U2 ON via 1 kΩ. Default low. Firmware cutoff required |
| Camera enable reserved | 14 | 14 | EXT1-20. Unused on MK1-B |
| Laser SW-SHOT | 47 | 21 | EXT2-18. Check function-enable polarity on the delivered laser |
| Heartbeat to watchdog | — | 2 | EXT2-5 |
| Watchdog output | — | EN | EXT1-3 |
| LED | 38 | 38, lit low | EXT2-10 |

GPIO1, 17 and 18 stay spare. Each magnetometer has its own SPI bus so a stalled bus cannot take out both attitude and heading.

- **EV_ICM-45686** uses CN1 pins 4 CS, 16 SCK, 18 MOSI, 20 MISO, 3 INT1 and 11 ground. Pin 13 is another ground. Leave 19 (5 V) open for external power. [TDK AN-000484, tables 2 and 3](https://invensense.tdk.com/wp-content/uploads/2024/11/AN-000484-TDK-InvenSense-EV_ICM-45686-EVB-User-Guide-v1.1.pdf#page=7) identifies JP1-2 as VDD and JP2-2 as VDDIO. Remove the factory 1.8 V shunts before using external feeds. Verify the board and proposed 3.3 V rail before energizing.
- **RM3100** uses eight underside solder pads on the mRo M10073. See the [solder-side diagram](../pod-mk1b/RM3100.png). Pin 1 selects the chip, 2 is SCK, 3 MISO, 4 MOSI, 5 ground, 6 3.3 V, 7 linked to 5 for SPI and 8 data ready. The mapping applies to the [3DR Rev C.0 module](https://docs.3dr.com/accessories/compasses/mag-rm3100-sob/). Check the actual module before soldering.
- **Laser** uses ground on EXT1-22, U2 switched cell voltage on laser pin 2, transmit through 1 kΩ to GPIO16, receive from GPIO15 and SW-SHOT from GPIO21. [ERDI](https://erdicn.com/products/lr1200e2-laser-distance-sensor-with-2-10hz-adaptive-frequency) gives 3.3 to 5 V and about 350 mA at switch-on. Check the transmit level before connecting it. A series resistor alone cannot translate 5 V logic.
- **[STWD100 watchdog](../pod-mk1b/Watchdog.png)** restarts the ESP32 if it stops checking in. Send the check-in signal on GPIO2. Connect the watchdog output to the ESP32 reset pin. Use [the five-leg wiring diagram and test procedure](../pod-mk1b/README.md#automatic-restart). Remove the RUN cap with power disconnected before loading software.

| Address | Part |
| --- | --- |
| 0x21 | SDP33 |
| 0x40 | INA228 |
| 0x44 | SHT41 |
| 0x47 | BMP585 |
| 0x76 | MS5525DSO |

The RM3100 runs on SPI. [Holybro](https://holybro.com/products/digital-air-speed-sensor-standard) lists 4.75–5.25 V for the airspeed family. Verify the supplied module and cable before powering it separately. Meter SDA and SCL before joining the 3.3 V bus. Keep power separate and use level translation if required. Check the SDP33 cable and pull-ups independently. Reassess the combined pull-up resistance with every board attached.

### Power

[Battery installation and schematic](../pod-mk1b/Battery-power.png) · [Rear switch](../pod-mk1b/Rear-toggle.png) · [U1 and U2 terminals](../pod-mk1b/Power-pins.png) · [Checks and charging procedure](../pod-mk1b/README.md#rear-toggle-and-power)

The positive cell lead passes through a fuse, rear toggle and INA228. Branch at VIN− to the Olimex BAT socket, the [4654](https://www.adafruit.com/product/4654) input and the [TPS22918](https://www.ti.com/lit/ds/symlink/tps22918.pdf) input. Use common ground. The INA228 reads total battery current and reverse charge current. U1 serves the Holybro alone. Scope its output at light load. Adafruit lists 5.2 V, just 50 mV below the listed upper limit. U2 switches cell voltage to the laser without conversion.

On [Olimex Rev B](https://github.com/OLIMEX/ESP32-S3-DevKit-LiPo/blob/main/HARDWARE/ESP32-S3-DevKit-LiPo_Rev_B/ESP32-S3-DevKit-LiPo_Rev_B.pdf), EXT1-21 drives both gates through a shared detection net with a 100 kΩ pull-down. Ground both sources. Q1 sinks U1 EN. Q2 sinks U2 ON. Check both USB connectors separately. Only join the Holybro data wires after confirming 3.3 V compatibility and no backfeed when one side is off. Add isolation if required.

Test under load with the radio active, and verify shutdown, current, voltage and thermal limits before fitting a pack. Measure runtime from the assembled load. Keep the optical and airspeed buses isolated until backfeed and logic-level checks pass.

Connect bench USB with the rear toggle off. After verifying charger compatibility and shutdown of both outputs, turn the toggle on to charge. Turn it off before unplugging USB. At 100 mA a full charge from empty takes over 30 h. The board cannot monitor cell temperature. Keep the pack out of cold tests and leave the laser off outside its operating range.

### Plumbing

Use [three equal tees and two reducers](../pod-mk1b/Hoses.png). T1 divides the pitot total line after a water trap. T2 branches to the sealed BMP585 cap. T3 divides the remaining static line between the two low ports. Put a straight reducer in each SDP33 leg only. Check the [trial hose sizes and adapter](../pod-mk1b/README.md#air-lines-and-fittings) against the kit hoses before ordering. Use the final probe and hoses for calibration.

### MK2 Camera flight pod

The [camera flight pod](../pod-mk2/README.md) uses these separate boards, the same LiPo and a downward-facing laser. Its printed carriers are mechanical supports. The forward RunCam has a separate 5 V converter allowance. Select the converter and verify the total load before connecting it. The MiniBoost stays on the Holybro. The mount and tether remain unverified. The [MK3 Final flight pod](../pod-mk3/README.md) is an outline pending MK2 tests.

## How it is wired

A two-layer adapter board, not a breadboard: sockets for the breakouts and the development board, the bus and pin plan in copper, nothing else. Breadboard contacts work loose with vibration and in the cold, and those faults look exactly like sensor faults. Until it exists, perma-proto boards with female sockets and soldered leads as short as the parts allow, and the adapter board drawn once each part has worked alone.

## The screen

From Riverdi's datasheet, V2.0A rev. 1.1 (30 June 2026):

| | |
| --- | --- |
| Glass | 5.0 in, 800 × 480, IPS, 850 cd/m², contrast 1000:1, 80° each way. Optically bonded uxTouch cover glass, stuck into the case with the supplied tape. No frame. |
| Video | 40-pin 0.5 mm flex tail: LED cathode and anode on 1 and 2, 24-bit RGB on 5 to 28, PCLK 30, DISP 31, HSYNC 32, VSYNC 33, DE 34. Driver ST7262-G4 at 3.3 V, about 50 mA. |
| Backlight | 14 white LEDs, seven strings of two: 12 V at 140 mA, 1.68 W. 140 mA is also the absolute maximum. No driver on the panel. |
| Touch | ILITEK ILI2132A on its own 10-pin 0.5 mm flex: I²C at 0x41, reset and interrupt (both active low), 3.3 V, about 107 mA while touched. Also a USB touchscreen through a 4-pin JST SH socket. |
| Temperature | Operates −20 to +70 °C, stored −30 to +80 °C. |

Riverdi sells it direct from Poland. DigiKey has only the earlier V1.0A, at about three times the price.

How it connects:

- **Video.** The tail plugs into the TFT Friend, which breaks every line out to 0.1 in pins in the same order as the Riverdi's. Its colour headers run from bit 7: wire each line by its label. 16 bits (RGB565): the top five red, six green and five blue lines to the P4, the low bits to ground. Pins 37 to 40 go only to the TFT Friend's resistive-touch header, so the Riverdi's unconnected pins there meet nothing.
- **Backlight.** The TFT Friend's TPS61169 makes 12 V at 125 mA easily from 5 V. Its current is 0.204 V over the sense resistance, and the chip's spread is 188 to 220 mV: set about 120 to 125 mA, a sense resistance of 1.6 to 1.7 Ω, never 140. Adafruit has not published this revision's schematic. If it keeps the old jumpers (+25, +50, +100 mA), close only +100; measure the sense resistance before power either way. If it cannot reach 120 mA, the Adafruit 6354 TPS61169 board in place of its own sense resistor. The control pin has a 10 kΩ pull-up to 5 V, so the P4 and the NUCLEO each drive it through an N-MOSFET (2N7002 or BSS138), never directly.
- **Cables.** First light with the tail straight in the TFT Friend. To move the screen away, the Adafruit 4523 extender joins the tail to a cable, and it joins pin 1 to pin 40: only cables with their contacts on the same side at both ends work. The Samtec FJH-40-D and the Parlex 050R40-xxB are; the Adafruit 4933 is A-B and must never be in the screen's chain. Prefer the 2 and 4 in Parlex: the tail has only three grounds. A reversed chain puts the backlight's 12 V on the colour lines. Before power, with the tail straight in: TFT Friend pin 5 to ground not shorted, pin 4 to ground not open. On a chain, also that pin 1 reaches LED-K.
- **Touch.** Through the Crystalfontz breakout: pin 6 to 3.3 V, 5 ground, 8 SCL, 10 SDA, 7 reset, 9 interrupt, 1 to 4 open. Prove the tail is not flipped by continuity between pins 1 and 5, both grounds, and power it the first time through 100 Ω. No ESP-IDF or Arduino driver exists; Zephyr's shows the protocol: read 8 bytes at 0x41, touched if byte 1 has 0x40, X and Y little-endian at bytes 2 and 4 ([Zephyr](https://github.com/zephyrproject-rtos/zephyr/blob/main/drivers/input/input_ili2132a.c)). The coordinate range is found at the corners.
- **Timing.** The ST7262's clock is 23 to 27 MHz, 25 typical; horizontal pulse 4, back and front porch 8; vertical pulse 4, porches 4 to 12, 8 typical. Start at 25 MHz with 4, 8, 8 both ways (61.8 Hz), the clock's falling edge as on the CrowPanel. The CrowPanel's 18 MHz is below the range and its 16-line vertical porches above it; down to 23 MHz if the PSRAM cannot keep up.

Two limits to know. A cockpit cold-soaked on a winter ramp is below the screen's −20 °C, so the cold soak includes it. And Riverdi's legal notice excludes aircraft navigation and other high-risk use, as most commercial parts' notices do: showing that the screen survives a cockpit is our test, on the finished unit.

## Firmware the build needs

| Part | Change |
| --- | --- |
| Cabin core | A core for revision 3 if the Olimex has one; in any case before the cabin board |
| Wi-Fi | `WiFi.setPins(20, 21, 22, 23, 32, 33, 2)` before Wi-Fi starts; the C6 flashed through its own USB |
| Screen | Data on 6, 9 to 19, 54, 53, 27, 26; PCLK 4, DE 5, no HSYNC, VSYNC or DISP; 25 MHz, porches 4, 8, 8 |
| Backlight | PWM on GPIO3, inverted, in place of the 0x2F board controller |
| Touch | An ILI2132A driver, polled, reset through the SC16IS752 |
| Serial ports | A polled SC16IS752 driver at 0x48; the GPS behind it; an ADS-B reader at 115200 |
| Audio | I²S on 46 to 48; the amplifier switched through the SC16IS752; the mono sample in both slots |
| Card | LDO 4 on at 3.3 V and GPIO45 low before the card starts |
| Sensors | I²C on 7 and 8; MMC5983MA, ISM330DHCX and LPS22DF drivers; the BNO085's code off |
| Console | On the USB-C; the card upload's UART0 code no longer applies; the monitor's link with a CRC |
| Board | The CrowPanel's battery reading and names go |
| Monitor | New: the SCH16T, the P4's frames and their counter, DISP's order, the reset, a self-test at power-up |
| Pod | The [bench firmware](../../firmware/pod-mk1b/README.md) reads power and checks sensor identities. It holds GPIO4 low and leaves the laser signal pins as inputs. Drivers and the panel link are pending. Before enabling U2, check voltage under load. Keep it off on USB, invalid readings or low battery. Feed the watchdog only once every task has reported. |

## Order of work

1. Read both boards' revisions. The first S3 reported revision 0.2 with 8 MB of octal PSRAM and 8 MB of flash. Read the P4's chip revision before flashing it.
2. Each part alone on its development board: a driver, its readings logged, its address and bus confirmed.
3. The screen on the Olimex P4, with the panel's firmware drawing to it, its frame rate measured against the CrowPanel's. DE mode is the first thing it proves.
4. The P4 sends the NUCLEO what it draws: bank, pitch and the frame counter, with a CRC. The NUCLEO darkens the screen when the counter stops, then holds the P4's reset.
5. The SCH16T on the NUCLEO, its attitude compared with what the P4 drew.
6. Every part together, then the [bench tests](../../docs/design/sensor-hardware.md#bench-tests-before-the-next-board): Allan variance, the cold soak, the barometer sweep, the SDP through the probe.
7. Review the wing tie-down camera design and its approval path before planning any MK2 flight tests.

## The bench

What is on hand and ordered is in [Parts](../parts.md#calibration-and-test-equipment). Still wanted:

- **To start:** a current-limited bench supply (Korad KA3005P), a multimeter with fine probes, a microscope or loupe for the 0.5 mm flex, the water U-tube manometer, perma-proto boards and sockets (a 24-pin 0.6 in socket for the LPS22DF), STEMMA QT and JST-GH leads, 30 and 26 AWG silicone wire, nylon standoffs, solder, flux and Kapton.
- **Cold soak:** two more MCP9600 boards and probes (two channels are too few); a foam box with dry ice in its own compartment, a 12 V fan switched by an Inkbird ITC-308, which holds about −40 °C; a heat mat on the same controller for +60 °C; a CO₂ monitor, cryo gloves and glasses. A household freezer only reaches −18 to −25 °C. Dry ice pools CO₂ low: never sealed, never in a closed room or a car.
- **Barometer sweep:** a vacuum chamber and pump (a 3-gallon degassing kit) with two needle valves, one for the climb and one for the descent: 1000 ft/min is about 0.6 hPa/s. An acrylic lid takes a cable gland; tempered glass cannot be drilled. The HT-1890s read only to −13.8 kPa, about 875 hPa: leak checks only. The reference for now is the three makers' barometers in one jar, tied to the local METAR.
- **Later:** a faster logic analyser for the screen's bus (the SparkFun one is 24 MHz), an RTL-SDR for the backlight and processor near the VHF band, and, for evidence, a certified barometer (Vaisala PTB110 class) and differential manometer (Dwyer 477B-1).

## What it proves, and what it cannot

It proves: the addresses and buses, the pin plans, the dissimilar cross-checks running on the real parts, the cold soak of every chosen part, interference between parts (backlight and radio against the magnetometer, Wi-Fi against the gyro), the pod's real power draw, and the screen in sun, with gloves and in turbulence.

It cannot prove: the final layout's noise, the processor's heat reaching the IMU, the connectors, a soldered board's vibration, or the power circuits we design. Breakouts also carry regulators and pull-ups the boards will not.

## After it

- **Pod:** revision C of the [pod board](../pod-board/README.md) with the parts proven here and this build's pin map. Revision B carries the ICM-42688-P and IIS2MDC, chosen for stock, and is not ordered.
- **Cabin:** a board of our own. The way there is a P4 core board soldered to a carrier of ours (M5Stack Stamp-P4, or Waveshare's ESP32-P4-Core with 32 MB), then the bare ESP32-P4NRW32X (JLCPCB C54540373: 32 MB PSRAM in the package, −40 to +85 °C, in production). Every P4 has the same 768 KB of internal SRAM, and 32 MB is the most PSRAM any P4 carries; the limit met so far is the PSRAM's bandwidth, not its size. It keeps what this build settles: slow lines on I²C and DISP owned by the monitor. It adds what this build could not: a second I²C bus, so the flight sensors and the touch no longer share one.
