# Cabin case v1: the open tray

A rear tray for the Elecrow CrowPanel Advanced 5-inch (DHE04005D, the camera-free version). It holds the display on its four corner seats and carries the cabin sensors on a deck behind it: the BNO085 attitude sensor, the BMP580 pressure sensor and the VEML7700 light sensor. Both USB-C sockets reach an open side cutout, and the power bank stays outside.

[SolidCraft model](Cabin-tray.sc) · [Printable tray](Cabin-tray.stl) · [GPS slide fit sample](GPS-slide-fit-sample.stl)

> **The GPS slide does not fit the current receiver.** It is sized for a 15 × 15 mm GEPRC M10 Nano. The SparkFun NEO-F10N breakout the panel uses now is larger and mounts outside the tray for the time being.

![Entry and seated positions of the GPS slide, with a cross-section of its two grooves](GPS-entry.png)

## Print

Print the tray back down, at 100%, in millimetres. PETG, 0.2 mm layers and four perimeters are a good start. Keep supports out of the screw pilots and the GPS grooves. The model and its STL are each one closed solid.

Before the long print, print the small GPS slide sample in its supplied orientation and check it against your module and cable.

## Assemble

1. **Breakouts.** Connect the jumpers first. Then screw the BNO085, BMP580 and VEML7700 to the flush mounting ears around their cable openings with ten **M2 × 5 mm** screws (four, two and four). Brass or nylon screws near the attitude sensor keep its magnetometer undisturbed. Leave the light sensor and the pressure port uncovered.
2. **GPS (M10 Nano only).** Face the touchscreen. The slide opens through the right-hand outer edge. With the antenna up, feed the lead into the opening, line the module's two edges up on the short ledges, and push it straight left, cable end first, until it meets the inner stops. Pull it straight right to remove it. The entry is open, so keep slack in the harness.
3. **Display.** Lower the panel onto its four seats with the USB sockets toward the side cutout. Fix it with four **M2.5 × 8 mm** socket-head screws whose heads are at most 4.5 mm across, from the display face. A common M3 head overlaps the LCD.
4. Check attitude and heading after mounting, with the power bank and its magnets away from the sensor deck.

The pilots are 2.05 mm for M2.5 and 1.70 mm for M2. Printed holes vary: if a screw binds, take the electronics out and clear or tap the pilot.

## What was checked, and what was not

In CAD: the display's 126.00 × 74.30 mm mounting pattern; the 152 modelled parts of the panel against the tray; the USB plug bodies; every breakout header with a 3 mm DuPont housing reaching 16 mm below the board; and the GPS module, antenna and an 8 mm connector swept from outside the case to its seat. Each groove is 4.21 mm high for a 3.81 mm module edge.

Not yet checked: the fit with printed plastic, real cable bends and the thread in the printed pilots.

Dimensions come from the manufacturers' design files: [Elecrow PCB and STEP model](https://github.com/Elecrow-RD/-CrowPanel-Advanced-5inch-ESP32-P4-HMI-AI-Display-800x480-IPS-Touch-Screen) · [Adafruit BNO08x](https://github.com/adafruit/Adafruit-BNO08x-PCB) · [Adafruit BMP580](https://github.com/adafruit/Adafruit-BMP5xx-Temperature-and-Pressure-Sensor-PCB) · [Adafruit VEML7700](https://github.com/adafruit/Adafruit-VEML7700-PCB) · [GEPRC M10 Nano](https://geprc.com/product/gep-m10-series-gps-module/)
