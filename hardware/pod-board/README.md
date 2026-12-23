# Earlier flight pod board, revision B

This is the earlier board shown in the [MK3 fit study](../pod-mk3/revision-b/README.md#the-payload). The next design assumes the full [MK1-B sensor set](../breakout-build/README.md#pod) including the SHT41 and INA228. Revision B does not implement that set.

> **Waiting on the [breakout build](../breakout-build/README.md).** The proposed parts (ICM-45686, RM3100, MS5525DSO, SDP33) replace several of this board's. Its I²C on GPIO5 and 6 collides with the S3 board's sense circuits; revision C takes the breakout build's [pin map](../breakout-build/README.md#the-s3-boards-fixed-pins). Do not order revision B as drawn.

> **A design for review.** No board has been built, and no firmware runs on this board yet: the pod firmware in `firmware/pod` is for the MK0 breadboard pod and the MK1 box in [Build the hardware](../../docs/guides/build-the-hardware.md#sensor-pod). The board is routed, passes KiCad's design-rule check with no violations and no open connections, and has fabrication files in [fab/](fab). The copper was laid by a script and has not been reviewed by a person. The turbine's output is calculated, not measured.

One 60 × 38 mm four-layer board for a belly sensor pod. It measures static pressure, airspeed and height above ground like the breadboard pod, adds a backup gyro and magnetometer, and takes its power from a small air turbine that charges a cold-tolerant cell.

![Component side, rendered by KiCad](fab/render-top.png)

The ESP32 module, the two connectors, the USB-C receptacle, the slide switch and the airspeed sensor have no 3D model in KiCad's library, so the render shows their pads only. The six diodes in two columns are the turbine's rectifier.

| Function | Part |
|---|---|
| Controller | ESP32-S3-MINI-1-N8, native USB |
| Static pressure | BMP585 under a printed port cap, I2C 0x47 |
| Airspeed | MS4525DO (5 V, I2C 0x28), the sensor on the Matek ASPD-4525 |
| Height above ground | ERDI LR1200E2 on a soldered lead, supply switched by firmware |
| Backup attitude | ICM-42688-P on SPI |
| Backup heading | ST IIS2MDC, I2C 0x1E |
| Cell | Lithium-titanate 18650, 2.4 V 1300 mAh |
| Charging | BQ25173-Q1 from the turbine or USB, rated to −40 °C |

There is no GNSS receiver: under the belly it would see too little sky. The design places this board in the [archived belly pod](../pod-mk3/revision-b/README.md).

## Files

| File | What it is |
|---|---|
| [design.py](design.py) | The board: every part, pin, net and position. Everything below is generated from it |
| [board-top.svg](board-top.svg), [board-bottom.svg](board-bottom.svg) | Placement drawings from the description, with simplified footprints |
| [kicad/](kicad) | The KiCad 10 board (`sensor-pod.kicad_pcb`) and the scripts that make it: `make_board.py`, `route.py`, `export.py`, `view.py` |
| [fab/](fab) | What a board house needs: Gerbers and drill files (also zipped), assembly BOM, placement file, design-rule report, renders |
| `schematic-*.svg` | Five schematic sheets: [power](schematic-power.svg), [turbine input](schematic-gen.svg), [controller](schematic-mcu.svg), [sensors](schematic-sensors.svg), [laser](schematic-laser.svg) |
| [netlist.csv](netlist.csv) | Net, part, pad, pin name |
| [placement.csv](placement.csv) | Position, rotation and side of every part |
| [bom.csv](bom.csv) | Bill of materials with LCSC numbers and prices |

The schematic sheets show each part with its pins, and each pin with the name of its net. Two pins with the same name are connected.

## Power

| Net | Made by | Feeds |
|---|---|---|
| `PH_A`, `PH_B`, `PH_C` | The generator's three phases on J5 | Six B5819W Schottky diodes |
| `VGEN` | The rectifier, or USB through one more diode | Charger input. Two 22 µF capacitors, an SMF15A clamp, and an 11:1 divider to the controller |
| `VBAT` | BQ25173-Q1: 0.64 A, regulates to 2.72 V | Both converters. The cell joins it through a 2 A resettable fuse |
| `3V3` | TPS63001 buck-boost in power-save mode, enabled by the slide switch | Controller. Sensors through a ferrite bead |
| `5V` | TPS61023 boost, enabled by firmware | Airspeed sensor. Laser through a P-channel switch |

- **No power path.** The charger and the load share the cell's terminals, which TI allows for this part. There is no charge timer to trip.
- **The charger is linear.** It takes 3 to 18 V and burns the difference. From the turbine near its cut-in voltage that is little. From a 5 V USB supply into a flat cell it is about 1.7 W in a 3 mm package, and the part will throttle itself.
- **Overspeed is handled by matching, not by the board.** The clamp catches spikes only. The motor's KV and the rotor's pitch must keep the unloaded, rectified voltage under 15 V at the aircraft's never-exceed speed. A 1104 motor of about 7500 KV is the starting point. Not tested.
- **Standby.** With 5 V off and the controller in deep sleep the board should draw about 0.2 mA from the cell. `PGOOD_N` (turbine or USB power present) and `IMU_INT1` (motion) are on pins that can wake the controller. Calculated, and the firmware is not written.
- **Bring 5 V up before using I2C.** The level shifter and the airspeed sensor load the bus while their supply is off.

With everything running the board draws 1.3 to 1.5 W, so the 3 Wh cell alone lasts about 2 hours. Both figures are calculated.

## Copper

| Layer | Use |
|---|---|
| Top | All parts, most signals, ground fill |
| Inner 1 | Ground plane, unbroken |
| Inner 2 | 3.3 V plane |
| Bottom | Remaining signals, ground fill, eight test pads |

- 1008 track segments and 229 vias. Signals are 0.15 mm, the filtered sensor rails 0.25 mm, power 0.5 mm. Vias are 0.6 mm with a 0.3 mm hole.
- Spacing is 0.15 mm or more between copper, and 0.25 mm or more to the board edge. The rules in `kicad/sensor-pod.kicad_pro` were set looser than what JLCPCB advertises for four-layer boards. Check them against the board house's current capability page before ordering.
- Power tracks neck down to 0.25 mm in places: 31 mm of `VBUS`, 6 mm of `5V` and 4 mm of `VBAT`. `VBUS` carries at most the 0.64 A charge current.
- No copper on any layer under the Wi-Fi antenna. The USB-C shell is 5 mm from the antenna's end, where Espressif asks for 15 mm clear.
- The magnetometer is at the nose end of the board, away from both inductors. Use brass or nylon screws in the two mounting holes at that end.
- Footprints come from KiCad's library, except the BMP585, the MS4525DO and the laser's solder pads, which are in `kicad/pod.pretty`. The S3 module uses KiCad's `ESP32-S2-MINI-1` footprint, as KiCad's own symbol for the S3 does.

## Controller pins

| GPIO | Net | Use |
|---|---|---|
| 0 | `BOOT` | Boot button |
| 1 | `VBAT_SENSE` | Cell voltage through a 2:1 divider |
| 2 | `VGEN_SENSE` | Rectified turbine voltage through an 11:1 divider: 18 V reads 1.64 V |
| 4 | `PGOOD_N` | Low when the charger has input power. Wake source |
| 5, 6 | `I2C_SDA`, `I2C_SCL` | Barometer, magnetometer, airspeed (level-shifted to 5 V) |
| 7, 8 | `BARO_INT`, `MAG_INT` | Data-ready lines |
| 9 | `IMU_INT1` | IMU data ready and wake on motion. Wake source |
| 10, 11, 12, 13 | `IMU_CS`, `IMU_MOSI`, `IMU_SCK`, `IMU_MISO` | IMU on SPI |
| 14 | `LSR_EN` | Laser supply. Low at reset, so the laser starts off |
| 15, 16 | `LSR_RXD`, `LSR_TXD` | UART to and from the laser, 115200 |
| 17 | `EN_5V` | 5 V converter on. Pulled low, so it is off at reset and in sleep |
| 19, 20 | `USB_DN`, `USB_DP` | USB |
| 21 | `CHG_STAT` | Low while the charger is charging |
| 38 | `LED_STAT` | Status light |
| 47 | `LSR_SW` | Laser SW-SHOT, pulled high as on the breadboard pod |
| 43, 44 | `TP_TX0`, `TP_RX0` | Serial console on test pads |

GPIO 18 and 48 are free.

## Buying the parts

LCSC numbers, stock and prices were read from the JLCPCB parts pages in December 2026. Parts come to about $76 per board at single-unit prices, before the bare board and assembly.

- The airspeed sensor (U6) is through-hole and soldered by hand. The sensor on the Matek board is the same part.
- The laser's six-core lead solders to J3. ERDI does not publish the connector type.
- Off the board: one lithium-titanate 18650 with a JST PH lead, one 1104 brushless motor of about 7500 KV with a three-pin JST PH lead, the laser, the pitot-static tube and tubing. `design.py` lists them under `OFFBOARD`.
- Four magnetometers were checked. The MMC5983MA and QMC5883L had no stock and the LIS2MDL very little. The IIS2MDC had over 11 000. The MMC5983MA is the better part for heading if it comes back: [Better sensors](../../docs/design/sensor-hardware.md#magnetometers).

## Cold

| Part | Rated down to | At −30 °C |
|---|---|---|
| Controller, barometer, IMU, magnetometer, charger, converters | −40 °C | Inside rating |
| Lithium-titanate cell | −40 °C in sellers' listings, charging at half rate below 0 °C | No maker's datasheet found that covers charging at −30 °C |
| MS4525DO | −25 °C operating, −10 °C for its stated accuracy | Outside rating. The cold-rated MS5525DSO was out of stock; on 11 December 2026 LCSC had 207 (C3263541, $29.45). It runs on 3.3 V, so the level shift could go. [Better sensors](../../docs/design/sensor-hardware.md#airspeed) |
| JST PH connectors | −25 °C | 5 °C outside rating |
| Laser | Not checked | Unknown |

The charge current is set to half the cell's capacity per hour, the limit the listings give for cold charging.

## Not verified

- **The turbine.** Its output, its cut-in speed and its voltage at overspeed are calculated. See the [archived turbine study](../pod-mk3/revision-b/README.md#turbine) for the test to run first.
- **The routing, by eye.** A grid router in `kicad/route.py` laid every track. KiCad's check covers spacing, widths, holes, edges, shorts and open connections. It does not cover what a layout engineer looks at: the loop area around the two switching converters, where the decoupling capacitors' vias land, and the USB pair, which is routed as two separate tracks. Open `kicad/sensor-pod.kicad_pcb` and look before ordering.
- **Footprints.** The BMP585 land pattern and pad numbering, the MS4525DO pin order, the laser's pads, the IIS2MDC and the two top-entry JST PH connectors. Print the top layer 1:1 and lay the parts on it.
- **No schematic file.** The netlist lives in `design.py`. KiCad cannot cross-check the board against a schematic, so a wrong pin there goes through unnoticed.
- **Converter margins at 2.0 V.** A lithium-titanate cell runs from 2.8 V down to about 1.8 V. Both converters are specified to start and run there, but neither has been tried.
- **The laser interface.** ERDI's manual gives a 3.3 to 5 V supply and SW-SHOT high for on; it does not give the UART's logic level. The board copies the breadboard pod's wiring and adds 1 k in the receive line.
- **Magnetometer.** It is about 90 mm from an M16 steel bolt and the gear leg. It needs calibrating on the aircraft and may still be poor.
- **Cell polarity.** JST PH leads come wired both ways. The fuse does not protect against a reversed cell.
- **Firmware.** The pin map, sleep and wake, charger and turbine telemetry, the IMU and magnetometer drivers and the new reply fields have not been written. While the laser supply is off, firmware must leave `LSR_RXD` and `LSR_SW` low or floating so they do not feed the module through its inputs.

## Review files

Revision B is for design review only. The pin conflicts above remain unresolved. The assembly files omit U6 and J3. Verify rotations and polarity against the component drawings before preparing any later revision for fabrication.

## Rebuild

You need Python 3 and KiCad 10. Run the commands from this folder, `hardware/pod-board`; the scripts find their files from their own location, so other folders work too.

1. Check the description and rewrite the netlist, placement, BOM and drawings:

   ```
   python design.py
   ```

   It stops on parts over the edge, overlaps and nets with one connection.

2. Build the KiCad board from the description and route it. This needs KiCad's own Python, which carries the `pcbnew` module, with `numpy` installed in it. On Windows that is `bin\python.exe` in the KiCad folder, for example `%LOCALAPPDATA%\Programs\KiCad\10.0\bin\python.exe` for a per-user install. On Linux it is usually the system `python3`. It takes several minutes and prints any net it could not finish.

   ```
   "<KiCad Python>" kicad/make_board.py
   ```

   `kicad/make_board.py place` places the parts without copper.

3. Fill the planes, run KiCad's design-rule check and write `fab/`. It stops with an error if the check is not clean.

   ```
   python kicad/export.py
   ```

Step 3 calls `kicad-cli`. It looks for it in `KICAD_CLI`, then on your PATH, then at KiCad 10's default per-user place on Windows.

## Sources

- [TI BQ25173-Q1 datasheet](https://www.ti.com/lit/ds/symlink/bq25173-q1.pdf)
- [ST IIS2MDC datasheet](https://www.st.com/resource/en/datasheet/iis2mdc.pdf)
- [TE MS4525DO datasheet](https://www.mouser.com/datasheet/2/418/MS4525DO-710170.pdf)
- Lithium-titanate 18650 listings: [lifepo4-battery.com](https://www.lifepo4-battery.com/Products/Cylindrical-battery-cell/LTO-18650-1.3AH.html), [evlithium.com](https://evlithium.com/Lithium-Titanate-Battery-LTO/18650-lto-battery-cell.html), [batteryspace.com](https://www.batteryspace.com/LTO-1865-Rechargeable-Cell-2.4V-1300-mAh-39A-rated-3.12Wh.aspx)
- 1104 motor listings: [SunnySky R1104 7500 KV](https://www.readymaderc.com/products/details/85815-sunnysky-r1104-micro-drone-fpv-brushless-motors-7500kv), [DYS BE1104 7500 KV](https://www.getfpv.com/discontinued/dys-be1104-7500kv-brushless-motor.html)
