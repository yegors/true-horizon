# Graphics hardware beyond the ESP32-P4

What was looked at, in December 2026, for drawing true 3D terrain, a bigger screen and image recognition, and the screen chosen for the panel's own hardware. Nothing here is built. For speed-ups on the panel as it is, see [Speed and memory](performance.md#not-tried-yet).

## No add-on GPU for a microcontroller

A microcontroller reaches an add-on chip over SPI or QSPI, a few tens of MB/s at best. One 800 × 480 frame in RGB565 is 768 KB, so a chip cannot draw a frame and hand it back to the ESP32 to show: it must drive the LCD itself, with the ESP32 sending it drawing commands. The CrowPanel's screen is wired to the P4 on its own board, so any graphics chip means a new display.

| Option | What it does | For True Horizon |
| --- | --- | --- |
| Bridgetek EVE: BT817/818, BT820. Sold as whole displays by Riverdi and Matrix Orbital | Takes a display list over QSPI and draws widgets, text, anti-aliased lines and transformed bitmaps. The BT820 drives up to 1920 × 1200 over LVDS from its own DDR memory. | Tapes, text and the map, yes. Synthetic vision, no: it is 2D, so the terrain would still be filled by the ESP32 and sent over QSPI. Starts in milliseconds and is deterministic. |
| RAiO RA8876, RA8889 | 2D block copies and fills over SPI | Weaker than EVE. |
| A graphics microcontroller beside the P4: STM32N6 (2.5D GPU, NPU, camera input), NXP i.MX RT1170 (2D vector GPU) | A second computer that owns the display and takes data from the P4 | Not true 3D. The STM32N6 is the one to look at if image recognition matters more than the picture. |
| An application processor: Seeed reComputer RK3576 module, Raspberry Pi CM5 | OpenGL ES and Vulkan, Linux, an NPU | The only route to true 3D. See below. |

## The RK3576 as a second computer

The Seeed reComputer RK3576 module, as its listings describe it: four Cortex-A72 cores at 2.2 GHz and four Cortex-A53 at 2.0 GHz, a Mali-G52 MC3 GPU, a 6 TOPS INT8 NPU, Wi-Fi 6 and Bluetooth 5.4. It sits on two 100-pin board-to-board connectors and fits Seeed's own IO board or the Raspberry Pi CM4 IO board. The dev kit comes with a 12 V, 3 A supply.

**Not confirmed:** its display outputs (MIPI DSI lanes, eDP, HDMI), its operating temperature and its power draw. Read Seeed's datasheet and schematics before designing around it.

It cannot go on the CrowPanel. It would be a second computer, with the work split this way:

| ESP32-P4 (the CrowPanel) keeps | The RK3576 takes |
| --- | --- |
| The sensors and attitude, the alerts and the spoken instructions, the blackbox. It becomes the standby display. | A larger main display (7 to 10 inches), fed by the P4 over UART, USB or Ethernet. 3D terrain, and a camera if one is added. |

Why the split:

- **Start-up.** On the panel, attitude is valid within half a second of power-on and the outside view is open by about 1.7 s ([Start-up](../systems/flight-display.md#start-up)). Linux usually takes tens of seconds to start as shipped, and only a few seconds after serious work.
- **Independent failure.** If the Linux computer hangs, overheats or browns out, attitude, alerts and terrain warnings stay on the P4.
- **The blackbox.** A Linux filesystem cut off mid-write can be damaged. The recorder stays on the microcontroller, which already handles that.

What carries over: the panel's code already builds on a desktop and in WebAssembly ([Getting started](../guides/getting-started.md)), and draws by its own software into an RGB565 frame buffer, so it should build on ARM Linux with little change. The A72 cores should be faster than the P4 with no GPU at all, though no one has measured it. True 3D means a new drawing layer in OpenGL ES or Vulkan; the guidance, alerting and navigation stay.

What it costs:

- **Power.** 12 V and several watts, against the USB power bank the panel runs on now. From the aircraft's bus it needs proper power conditioning, and wiring to the bus is an installation ([Installing anything on an aircraft](../reference/sources.md#installing-anything-on-an-aircraft)).
- **Heat** in a closed case in a hot cockpit.
- **Software.** Mainline Linux support for the RK3576 is still maturing, so expect Rockchip's own kernel, and check the GPU drivers early.
- **A carrier board** of four to six layers, with high-speed display and memory lines. Far more than the pod board.

**First step,** before any board design: the dev kit (or the module on a CM4 IO board) and a 7-inch touchscreen, the panel's code built for Linux and fed from the simulator, and its frame rate measured. Then the link from the P4, then whether GPU 3D, a camera or a carrier board is worth it.

## The screen for the panel's own hardware

Chosen in December 2026 for the [breakout build](../../hardware/breakout-build/README.md#the-screen) and the panel's own board ([readiness](../certification/readiness.md) D-2): the **Riverdi RVT50HQTNWC00-B**, about $73 from Riverdi.

What a cockpit asks, and how it meets it:

- **Readable in sun:** an IPS panel at 850 cd/m², optically bonded to its cover glass, which cuts glare and condensation and stiffens it. 1000 cd/m² is the aim for the product; Riverdi offers brightness and bonding to order.
- **Touch through the glass:** projected capacitive, the same kind as the CrowPanel's. "Capacitive" is the touch layer; the display under it is a TFT, as nearly every colour LCD is. OLED is the alternative to a TFT, and is ruled out: dimmer in sun, burn-in from tapes and scales that never move, and weaker in the cold.
- **The same picture:** 5 in at 800 × 480, the CrowPanel's size and resolution, so the layout and the frame rate are kept. A 7 in panel at 1024 × 600 has 1.6 times the pixels on a processor already short of time: terrain takes 24 ms of a 58 ms frame and the screen's reads from PSRAM already fall behind at times ([Blackbox](../systems/blackbox.md)).
- **The same interface:** parallel RGB, as the CrowPanel's screen, so `esp_lcd_new_rgb_panel` in `panel.ino` carries over. MIPI DSI would take about 20 fewer pins and radiate less from its cable, which helps DO-160 radio emissions, but Riverdi has no 5 in DSI panel and the P4 would need a new driver.
- **Temperature:** −20 to +70 °C, which a winter ramp undercuts.

Passed over: Riverdi's STM32U5 version of the same glass (an STM32 drives it, so the P4 cannot), its LVDS version (the P4 has no LVDS), DFRobot's 5 in DSI (550 cd/m²), Waveshare's 5 in DSI (portrait, brightness not stated), and Riverdi's and Focus LCDs' 7 in 1000 cd/m² DSI panels (the pixel count). In Riverdi's part numbers the letter after the resolution is the interface: T for RGB, L for LVDS, M for MIPI DSI, S for STM32.

**One screen for two computers was considered and not chosen.** The P4 could send its picture out as HDMI (Olimex sells an LT8912B adapter; Espressif has its driver) beside an RK3576's HDMI, through a switch the P4 holds, so the P4 shows attitude at power-on and takes the screen back when the other stops. Against it: the shared screen, its power and the switch become one part whose failure takes out both computers; a hung computer can leave a believable horizon that only the switch's judgement removes; and an HDMI screen usually goes dark for a second or more on each switch. Each computer gets its own screen, as the G5 standby and the G1000's reversion do: the RK3576, if it comes, drives a larger one and the P4 keeps its own. The RK3576 itself is parked; Seeed rates the module 0 to 70 °C.

## Image recognition

Spotting other aircraft or finding the runway in a camera picture are research projects, not features. The hard parts are where the camera goes, the short reach of a MIPI camera cable, and what the display does with a detection it cannot check. The P4 has a MIPI camera input and runs small models through ESP-DL, but slowly, and its processor is busy drawing. An STM32N6 or the RK3576 is the place for it.

## Sources

- Seeed reComputer RK3576 module: [Openelab listing, 4 GB](https://openelab.io/de/products/seeed-studio-recomputer-rk3576-module-4gb-ram-32gb-emmc), [Openelab listing, dev kit](https://openelab.io/de/products/seeed-studio-recomputer-rk3576-dev-kit-8gb-ram-64gb-emmc), [Notebookcheck](https://notebookcheck.net/reComputer-New-Raspberry-Pi-alternative-features-integrated-NPU-and-extensive-connectivity.1466866.0.html), [CNX Software](https://www.cnx-software.com/2026/05/21/recomputer-rk3576-rk3588-edge-ai-computers-are-supported-by-recomputer-ai-lab-one-click-deployment-platform/)
- Bridgetek BT820: [Mouser](https://www.mouser.co.uk/new/bridgetek/bridgetek-bt820-video-engine/), [datasheet](https://cdn.soselectronic.com/productdata/64/77/c63c9478/bt820b.pdf), [Riverdi BT820B displays](https://riverdi.com/product-category/intelligent-displays/bt820b)
- Riverdi RVT50HQTNWC00-B: [product page](https://riverdi.com/product/high-brightness-ips-display-rvt50hqtnwc00-b-5-inch-projected-capacitive-touch-panel-optical-bonding-uxtouch-rgb), [datasheet V2.0A rev. 1.1](https://download.riverdi.com/RVT50HQTNWC00-B/DS_RVT50HQTNWC00-B%20V2.0A_Rev.1.1.pdf), [uxTouch and aTouch](https://riverdi.com/knowledge-base/atouch-vs-uxtouch)
- [Olimex LT8912B MIPI-HDMI adapter (CNX Software)](https://www.cnx-software.com/2025/12/04/olimex-lt8912b-based-mipi-hdmi-adapter-board-adds-hdmi-output-to-the-esp32-p4-devkit-board/), [Espressif esp_lcd_lt8912b](https://components.espressif.com/components/espressif/esp_lcd_lt8912b), [Seeed reComputer RK3576 module](https://www.seeedstudio.com/reComputer-RK3576-Module-D5-0464-p-7045.html)
- [ESP-IDF: ESP32-P4 pixel-processing accelerator](https://docs.espressif.com/projects/esp-idf/en/stable/esp32p4/api-reference/peripherals/ppa.html)
