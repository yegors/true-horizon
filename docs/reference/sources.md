# References

## DA40 NG air data

Diamond quotes a maximum cruise of 154 KTAS at 16,000 ft and maximum continuous power. The AFM instrument markings and limitations use indicated airspeed; in the default aircraft profile the upper reference is V<sub>NE</sub>, 172 KIAS. [Diamond specifications](https://www.diamondaircraft.com/en/private-owners/aircraft/da40/tech-specs/)

The Airplane Flight Manual (Doc. 6.01.15-E) is copyrighted by Diamond Aircraft and is not reproduced or linked here. Owners get it from [Diamond Aircraft](https://www.diamondaircraft.com/) or from their aircraft's documents. The profile's default figures and the AFM revision they were read from are listed in [Aircraft profile](../systems/aircraft-profile.md#the-aircraft-figures). Confirm every aircraft-specific figure against the manual, supplements and revisions that apply to your aircraft before using it operationally.

The pod uses a separate pitot-static probe and a two-port differential-pressure sensor. The high port sees total pressure and the low port sees static pressure. The BMP585 measures absolute static pressure for barometric altitude once the local altimeter setting is known. An independent probe must sample representative air. Propeller slipstream, pod surface pressure, yaw, blockage, water and icing can all distort the indication. [FAA flight instruments, chapter 8](https://www.faa.gov/sites/faa.gov/files/regulations_policies/handbooks_manuals/aviation/phak/10_phak_ch8.pdf) · [Bosch BMP585](https://www.bosch-sensortec.com/en/products/environmental-sensors/pressure-sensors/bmp585)

For range sizing, the low-speed approximation `q = 0.5 × 1.225 × V²` with standard sea-level density and V in m/s gives about 0.58 kPa at 60 kt and 4.80 kPa at 172 kt. These estimates precede compressibility and installation corrections. TE's 3.3 V I²C MS4525DO part **4525DO-DS3AI001DP** offers a 1 psi differential range (about 6.9 kPa). A ±1.5 kPa SDP33 would reach full scale near 96 kt. Compare the sensor to a calibrated differential-pressure reference across the range and verify zero, leaks and fault reporting before treating the number as airspeed. [TE pressure sensor](https://www.te.com/en/product-4525DO-DS3AI001DP.html) · [Sensirion SDP33 range](https://sensirion.com/products/catalog/SDP33)

## Installing anything on an aircraft

An external laser or pressure pod changes the installation on a type-certificated aircraft. Before attaching hardware, altering the skin, or connecting anything to the certified pitot-static system, involve your aviation authority and a licensed maintenance engineer, and an appropriately authorised design organisation where the change needs one. Their review should cover structure, retention, airflow interference and the applicable approval path. As one example, Transport Canada publishes [guidance on external loads](https://tc.canada.ca/en/aviation/reference-centre/advisory-circulars/advisory-circular-ac-no-500-004). For a privately owned aircraft in Canada, the whole path is in [Approval to fly the pod in Canada](../guides/approval-in-canada.md).

## Hardware manuals

| Hardware | Source |
| --- | --- |
| Elecrow 5-inch ESP32-P4 CrowPanel Advanced DHE04005D | [Model and pinout](https://www.elecrow.com/wiki/CrowPanel_Advanced_5inch_ESP32-P4_HMI_AI_Display_800x480_IPS_Touch_Screen_with_WiFi_6.html), [Vendor source and examples](https://github.com/Elecrow-RD/-CrowPanel-Advanced-5inch-ESP32-P4-HMI-AI-Display-800x480-IPS-Touch-Screen) |
| Adafruit BNO085 (SH-2 over UART) | [Breakout guide, pinouts and mode selection](https://learn.adafruit.com/adafruit-9-dof-orientation-imu-fusion-breakout-bno085/pinouts), [Adafruit BNO08x library source](https://github.com/adafruit/Adafruit_BNO08x) |
| BMP580, BMP581 and BMP585 | [Adafruit breakout wiring and BMP5xx library guide](https://learn.adafruit.com/adafruit-bmp580-bmp581-and-bmp585-temperature-and-pressure-sensor/overview) |
| VEML7700 light sensor | [Adafruit VEML7700 breakout](https://www.adafruit.com/product/4162) |
| Matek ASPD-4525 airspeed sensor | [Model page](https://www.mateksys.com/?portfolio=aspd-4525) |
| ERDI LR1200E2 rangefinder | [Model page and current downloads](https://erdicn.com/products/lr1200e2-laser-distance-sensor-with-2-10hz-adaptive-frequency), [LR1200E2 user manual v1.2](https://erdicn.com/documents/products/lr1200e2-laser-distance-sensor-with-2-10hz-adaptive-frequency/20260906/LR1200E2_User_Manual_EN.pdf) |
| ELEGOO ESP32 board (MK0 and MK1 pods) | [Espressif ESP32-WROOM-32 datasheet](https://documentation.espressif.com/esp32-wroom-32_datasheet_en.html), [Arduino-ESP32 installation and board package](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html) |
