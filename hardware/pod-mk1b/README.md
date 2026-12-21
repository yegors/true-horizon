# MK1-B window pod

Experimental **dry, stationary fit prototype** for the [breakout build](../breakout-build/README.md#pod). **The full-length B rail and revised receiver fit together well.** Keep the 0.14 mm design clearance per side and at the back. The complete dock, locking pin and vehicle attachment still need separate checks. No speed rating.

[Closed in SolidCraft](MK1-B.sc) · [Battery installed](Battery.sc) · [Lid and battery removed](Open.sc) · [Assembly STEP](MK1-B.step) · [Print files](print)

**Already checked the revised B pair?** Skip the samples. Use the [grey plate](MK1-B-Grey.3mf) and [orange plate](MK1-B-Orange.3mf) for a two-colour build or [all six rigid parts](Overnight.3mf) for one colour. Keep the same filament type, orientation and slicer settings at 100% scale. Choose the angled dock after measuring the glass.

Use the matching tray and cover. The outboard middle lid screw moved 9 mm toward the nose to clear the relocated air well.

![Meshnology battery in its installed position with the lid hidden](battery.png)

[Battery circuit and modes](Battery-power.png) · [Pack close-up](cell.png) · [Rear switch](Rear-toggle.png) · [Power terminals](Power-pins.png) · [Assembly checks](#rear-toggle-and-power)

## Exploded view

[Watch the labelled assembly animation](../../web/site/img/pod-mk1b-exploded.mp4) · [Open case](../../web/site/img/pod-mk1b-internals.webp) · [Wiring diagram](../breakout-build/pod-diagram.svg)

The film separates the mount, lid, battery, harness and eight sensors for inspection. The movement illustrates where the parts sit. Use the terminal guide for connections and the bench checks below before applying power. Only the bare controller has run the [bench firmware](../../firmware/pod-mk1b/README.md).

![Lid and battery lifted above the tray with the window slide and lock pin alongside](../../web/site/img/pod-mk1b-lift.webp)

## Sensor and terminal guide

[Labelled SolidCraft view](Terminals.sc) · [Eleven-page bench guide](Terminals.pdf) · [RM3100 underside](RM3100.png) · [Olimex headers](Headers.png) · [Motion and laser](Motion-laser.png) · [Sensor bus](Sensor-bus.png) · [Hose sizes and tees](Hoses.png) · [Rear toggle and laser power](Rear-toggle.png) · [Airflow and fit](Flow-fit.png) · [Mounting the two chips](Watchdog.png)

![Sensor names and connection points on the open pod](Layout.png)

Open **Terminals.sc** from above, USB at left. Zoom in on a pad or select it by name. Hide model edges if they obscure small text. This inspection view lifts off the enclosure and cables and adds labels and a second, enlarged compass for reading the back. The actual assembly uses one compass. Keep these annotations out of the slicer.

**RM3100** uses solder pads. Match the outline to the [3DR M10073 Rev C.0 drawing](https://vddwxegfxugwzpfnrrlp.supabase.co/storage/v1/object/public/Website-CDN/mechanical-drawings/M10073C0_2D.pdf). Sheet 1 shows the bottom of the part. Sheet 2 shows the mating footprint and pin assignments. Looking straight at the solder side with clipped corners down, the left column reads 4, 3, 2, 1 from top to bottom. The right column reads 5, 6, 7, 8. For SPI, link 7 to ground at 5. Solder and test before mounting. Use the centre only for the insulating spacer. Check joint thickness and lead clearance. [Component side](compass.png).

**Check the connectors unpowered.** The drawing assumes the [Olimex Rev B](https://github.com/OLIMEX/ESP32-S3-DevKit-LiPo/blob/main/HARDWARE/ESP32-S3-DevKit-LiPo_Rev_B/ESP32-S3-DevKit-LiPo_Rev_B.pdf) header numbering. Check physical pin 1 on the TDK CN1 header and the supplied ERDI harness. Follow the pin identifiers in the guide. The positions of those plug faces, jumper banks, watchdog adapter and toggle contacts in the render are schematic. The board and plug views can mirror one another.

Use keyed [STEMMA QT cables](https://learn.adafruit.com/introducing-adafruit-stemma-qt/technical-specs) on the [INA228](https://learn.adafruit.com/adafruit-ina228-i2c-power-monitor/pinouts), [BMP585](https://learn.adafruit.com/adafruit-bmp580-bmp581-and-bmp585-temperature-and-pressure-sensor/pinouts) and [SHT41](https://learn.adafruit.com/adafruit-sht40-temperature-humidity-sensor/pinouts). Match the INA228 terminal markings. The supply goes to VIN+, the load goes to VIN− and the VBUS link closes to VIN+ for high-side measurement.

Grey airspeed leads end loose on purpose. The [Holybro kit](https://holybro.com/products/digital-air-speed-sensor-standard) and [EchoUAS kit](https://echounmanned.com/products/echouas-sensirion-airspeed-sensor-sdp33) need a cable continuity check, confirmed supply ratings and a pull-up voltage check before joining SDA and SCL. The Holybro product table lists 4.75–5.25 V for this family. Keep that power lead separate from 3.3 V QT power. The pod's airspeed power distribution still needs verification.

The [rear toggle](rear.png) opens the battery lead. Use battery power for operation. USB is for bench charging and debugging. **The old EXT1-21 to laser wire must be removed.** EXT1-21 now drives the two USB inhibit gates only. See [the circuit](Battery-power.png).

## Air lines and fittings

![Three equal tees and two reducers on the SDP33 hoses](Hoses.png)

Start with the supplied hoses. The sizes below are **fit samples**, quoted by inside diameter (ID). Use a smooth gauge on an unexpanded offcut to check the bore, then measure the outside diameter (OD) without squeezing it. Do this before ordering the fittings. Barb crest diameter alone cannot establish a hose ID.

| Connection | Trial hose | How to check |
| --- | --- | --- |
| Pitot total, water trap and Holybro MS5525DSO | 3/32 in ID (2.38 mm) | Try the [Holybro kit hose](https://holybro.com/products/digital-air-speed-sensor-standard) first. The [TE DB drawing, p. 17](https://cdn.shopify.com/s/files/1/0604/5905/7341/files/ENG_DS_MS5525DSO_D20.pdf?v=1712135249#page=17) gives a 3.0 mm barb crest. The [Holybro ports](https://cdn.shopify.com/s/files/1/0604/5905/7341/files/19009-1_Dimension.jpg?v=1774922936) face up. Check the pitot nipple separately. |
| EchoUAS SDP33, both legs | 1/16 in ID (1.59 mm) | Prefer the [two 200 mm kit tubes](https://echounmanned.com/products/echouas-sensirion-airspeed-sensor-sdp33). The [SDP33 drawing, p. 11](https://sensirion.com/media/documents/6B7302AA/6375F33C/DP_DS_SDP33_D1.pdf#page=11) gives 2.0 mm OD ports at 4.3 mm pitch. Check both tubes seat through the case without force. Use the kit interface on the assembled board. |
| Side static inlet | 3/32 in ID | The [15161](https://www.aircraftspruce.ca/catalog/inpages/staticports4.php) has a female 1/8 in NPT thread. Inspect the existing adapter's other end. An example for this trial hose is [BF-332V-2-WN](https://www.industrialspec.com/shop/medical-products/medical-fittings-connectors/plastic-threaded-fittings/bf-332v-2-wn.html). |
| BMP585 | 3/32 in ID to a separate cap | The bare board has no hose nipple. The sealed cap and barb are still required. Do not push a tube onto the chip. |

For those IDs use three [equal 3/32 in tees](https://www.coleparmer.ca/i/eldon-james-hose-barb-fitting-tee-union-natural-nylon-3-32-id-10-pk/5012609) and two [3/32 to 1/16 in straight reducers](https://www.coleparmer.ca/i/cole-parmer-hose-barb-fitting-straight-reducer-hdpe-3-32-id-x-1-16-id-10-pk/5974070). T1 supplies both total ports after the trap. T2 takes the barometer branch from the side static inlet. T3 divides static pressure between both low ports. Reduce only the two lines going to the SDP33, downstream of T1 and T3. Keep the spare pitot static outlet isolated when using the side static inlet. Only the two airspeed sensors and the barometer cap take pressure hoses. The SHT41 samples outside air through its own slots.

CAD routes reserve 4.4 mm OD for the main lines and 3.2 mm OD for the two short branches. The 16 × 5.4 mm reducer envelopes, tee junctions, the water trap and the cap are schematic. The fit of bought fittings, tube seating depth and bend radii are unverified. Dry-fit and check for leaks, kinks, zero shift and response with the final plumbing. The [Echo I²C drawing and pinout](https://echo-us.github.io/sdp3x-airspeed-sensor/technical-specifications/) show a 28.8 × 16.8 mm body, 34.8 mm across the ears and a 10.6 mm height. Pin 1 is VCC, 2 SCL, 3 SDA and 4 ground. Check the red pin-1 mark on the supplied plug and confirm the pressure signs on the physical kit.

![Pod from the glass side with the nose to the right](pod.png)

## What to print

**Grey and orange option.** The [grey plate](MK1-B-Grey.3mf) takes 214 × 128 × 46 mm before brim or supports. Load grey filament for the tray with its built-in rail and rear switch hole, lower probe holder, air well and temporary optical blank. Keep the laser off with the blank fitted. The grey window dock depends on the glass angle. The flexible USB cover also prints separately.

**[Original orange plate](MK1-B-Orange.3mf) · lettering down.** The lid lies flat against the bed with the strap mounts facing up. The upper probe cap prints with its V-shaped groove up. Both parts together take 214 × 116 × 6 mm.

**[Optional orange plate](MK1-B-Orange-Letters-Up.3mf) · lettering up.** Only the lid is flipped. **Enable normal supports from the build plate under the lid for this version.** The battery mounts raise the flat underside 4 mm above the bed. Check the layer preview for support across the underside and under the three locating tabs. Keep the strap openings clear. Remove the supports and check that the rim sits flat before fitting the battery.

[Grey plate preview](MK1-B-Grey-plate.jpg) · [Assembled, window side](grey-orange-hero.jpg) · [Assembled, outside](grey-orange-outboard.jpg)

1. **Optional fit check.** The [B receiver](Fit-B-0.14mm-receiver.3mf) takes 64 × 12 × 48 mm. If you have that receiver, print just the [matching rail](print/Fit-B-rail.stl). If you need both halves, [print the full B pair](Fit-B-slide.3mf). The pair includes the 45 mm slide, stop and locking holes without the angled window plate. Check the [rear switch sample](print/Fit-toggle.stl) with the nut, washer and seal separately.
2. **[Overnight.3mf](Overnight.3mf)** takes 214 × 214 × 46 mm before skirts, brim or support. It contains the tray, cover, nose saddle, cap, recessed air well and an opaque optical blank. Queue the [tray](print/Tray.stl) and [cover](print/Cover.stl) first if space is tight. Check the preview and time estimate at 100% scale. Print [the dual USB cap](USB-cover-TPU.3mf) separately in flexible thermoplastic polyurethane (TPU). The standard tray has the 4.8 mm toggle hole. For a spare shell without the battery switch, choose [Overnight-closed.3mf](Overnight-closed.3mf) or [Tray-closed.stl](print/Tray-closed.stl) instead.
3. **[Measure the glass](#measure-the-window), then print one B dock** from the first row below. Its filename ends in `deg.stl` with no extra letter. The 20° model is an example. The measured tilt selects the angle independently of the slide fit.

| Marks on slot | X allowance per side and clearance at back | Receiver files by angle |
| --- | --- | --- |
| **[B · two dots · revised](print/Fit-slot.stl)** | **0.14 mm** | [10°](print/Dock-10deg.stl) · [15°](print/Dock-15deg.stl) · [20°](print/Dock-20deg.stl) · [25°](print/Dock-25deg.stl) · [30°](print/Dock-30deg.stl) |
| [A · one dot](print/Fit-slot-A.stl) | 0.03 mm | [10°](print/Dock-10deg-A.stl) · [15°](print/Dock-15deg-A.stl) · [20°](print/Dock-20deg-A.stl) · [25°](print/Dock-25deg-A.stl) · [30°](print/Dock-30deg-A.stl) |
| [C · three dots](print/Fit-slot-C.stl) | 0.18 mm | [10°](print/Dock-10deg-C.stl) · [15°](print/Dock-15deg-C.stl) · [20°](print/Dock-20deg-C.stl) · [25°](print/Dock-25deg-C.stl) · [30°](print/Dock-30deg-C.stl) |

**Printed results.** The first sample was loose at 0.45 mm per side and 0.50 mm at the back. The 0.10 mm B felt right over 10 mm but seized over 45 mm. The 0.18 mm C sample wobbled slightly. The revised **0.14 mm B** fit well over the full 45 mm on the test printer. Its slot is 0.08 mm wider overall and 0.04 mm deeper than the previous B. These are design dimensions.

The [short B pair](Fit.3mf) and middle slot of the [three-slot plate](Fit-slots.3mf) also use the new gap. Both versions of the short B slot have two dots. Keep old samples separate. Use the full-length print to judge removal effort.

**Bench check.** Slide the rail down to the stop by hand. Check for binding over the full travel and rocking when seated. The 4 mm metal pin should pass through both sides and the rail without forcing. Fit its clip, check that the rail cannot lift free, then remove the clip and pin and slide the rail out. Repeat with the real tray and dock after several cycles and at the expected temperatures. The pin and clip retain the pod. The sample cannot test the window attachment.

Use PETG for the main fit sample or ASA with an appropriate printer. For a 0.4 mm nozzle start with 0.2 mm layers, four walls, five top and bottom layers and 15% infill. Add local perimeters at the rail roots and pin holes. Inspect the 20.3 mm optical bridge, 12.2 mm USB slots, the nose bore and strap bridges. Support the roofs locally if needed. Keep support out of strap tunnels, dovetails and insert bores. The tray and sensor well print open face up. The standalone cover STL and both Overnight plates keep the lettering down.

The case measures 214 × 86 × 48 mm before screw heads, dock, probe and rear covers. The revised cover has dedicated 65 × 36 mm pouch stops. The air well fits below the lid straps at the outboard wall. The nose saddle adds 20 mm. The six rigid parts enclose about 179 cm³ of material at full density. The 20° dock adds about 37 cm³. Use the slicer's actual filament estimate.

## Measure the window

Tesla's [left front glass adjustment procedure](https://service.tesla.com/docs/ModelS/ServiceManual/Palladium/en-us/GUID-47E738E4-FE4C-407F-AB30-CA3E17E0A22F.html) covers gap and flushness. It gives no verified local tilt for this design. Measure on level ground, door closed, glass fully up, at the intended contact patch.

- Put a phone inclinometer against a short straightedge spanning about 52 mm up the glass. Read the lean from vertical, across the car. A face reading 70° above horizontal needs a 20° dock. Check the front and rear ends of the proposed 94 mm footprint.
- Or use the [printed gauge](print/Glass-angle.stl) or [paper template](Glass-angle.svg). Print the paper at actual size, check the 52 mm contact edge, stiffen with card and cut the outline. Suspend a thread through the top hole with a small weight hanging below the scale. Hold the long straight left edge against the outside glass with the scale facing the front of the car. Keep the gauge in a vertical plane across the car. Let the thread settle, then read the short ticks in degrees. A vertical wall should read zero.
- This wedge corrects roll only. Check both axes of the lid and the probe's direction on the stationary vehicle. If the plate rocks, touches only along one edge or points the probe sideways, stop. Measure curvature and yaw before making a matching shoe. Keep the mirror, sight lines, door seals and all glass movement clear.

[Model S windows](https://www.tesla.com/ownersmanual/models/en_ca/Owners_Manual.pdf#page=33) move automatically with the door. **Even the empty dock can hit the belt seal if the glass lowers.** Do the first fit by hand with a helper, without adhesive. Do not leave a dock on moving glass unless full travel and door operation are safe. Never run a tether or power cord through the closing glass.

## Hardware and assembly

- Ten M3 heat-set inserts for approximately 4 mm holes, six M3 × 8 lid screws, two M3 × 10 saddle screws and two M3 × 12 cap screws for the illustrated 5 mm probe. Check actual insertion depth and engagement. Prefer nonmagnetic hardware near the compass.
- One **metal 4 mm clevis pin** with 64 mm clear grip across the dock and a positive retaining clip just beyond it. Example pin has a 71 mm shank, 8 mm head and a clip hole 68 mm from the underside of the head. Use a matched clip. A printed pin is unsuitable.
- Thin insulating mounting pads, soft ties up to 3 mm wide, two 8 mm soft straps and a 1 mm insulating liner for the cell, and a separate rated restraint around the whole unit. Verify board backs, connectors and wiring against the actual parts before fixing them.

![Open pod with the electronics and hose routes](inside.png)

The nose is at right. Red hoses carry total pressure and blue hoses carry static pressure. Use the [wiring view](wiring.png) to see the individual leads, the [bare boards](boards.png) to see what they cover, and the [electrical plan](../breakout-build/README.md#pod) for pin assignments. Rendered wires show approximate routes. They do not certify pin positions, polarity, connector styles, crossings, bend radii or cut lengths. The SolidCraft models use simpler cable bundles and component envelopes for checking space.

[Controller, laser and power](power.png) · [Motion board](motion.png) · [Pressure plumbing](pressure.png) · [Rear closures](rear.png) · [Air slots](vent.png) · [Sensor behind the slots](humidity.png)

1. **Empty tray.** Dry-fit the plate, lid, real plug mouldings and laser. Install the six lid inserts and four saddle inserts with all electronics removed. Fit the side port and its adapter first. The 6.7 mm hole locates the [15161 static port](https://www.aircraftspruce.ca/catalog/inpages/staticports4.php). Transfer the real flange fasteners and check the nipple sits flush. Use the side port or the pitot's static outlet as the test reference, isolating the other.
2. **Tail.** Install and wire the toggle before seating the controller. Line up the [Olimex S3](https://www.olimex.com/Products/IoT/ESP32-S3/ESP32-S3-DevKit-Lipo/open-source-hardware) and test your slim USB plug before fixing the board. Seat the laser on the inclined rails and thread a thin tie through the tunnel below its seat. Keep the lead clear of both lenses. The [INA228 QT](https://www.adafruit.com/product/5832) sits beside the laser. Its board envelope is 25.8 × 20.2 × 10.1 mm. Seat the MiniBoost at U1 beside the STWD100 watchdog and its removable RUN cap. Fit the U2 load switch next to the two USB inhibit transistors, below the boost in plan view. Pre-wire and insulate the small carriers. Allow space for the bypass capacitors beside U2.
3. **Centre.** The TDK board occupies roughly 50 × 50 mm including the right-angle pins. Mount it square and rigid, connector pointing aft. The model estimates the board at 41 × 45 mm with a 20 mm mating plug allowance. Test the plug first. Run the compass leads separately along the glass side to the [RM3100](https://docs.3dr.com/accessories/compasses/mag-rm3100-sob/) in the nose. Check the compass with the power supply and laser cycling and with the pod docked.
4. **Nose.** Screw the saddle to the nose from inside before installing the air boards. Feed the pitot outlets into the tray. Tighten the V cap evenly on a straight section, keeping all ports clear. Check the actual barrel and hub. The V pair assumes about 4–7 mm diameter and a 20 mm clear clamping length. Fit the [Holybro MS5525DSO](https://holybro.com/products/digital-air-speed-sensor-standard), SDP33 and BMP585. Route total pressure through a low water trap to the two high ports. Tee the selected static source to both low ports and a sealed BMP585 cap. Check tube fit, tee bodies, port polarity, leak rate and response before use. The SDP33 reference housing measures 16.8 × 28.8 mm with 34.8 mm across the ears. Both airspeed boards have upward-facing ports. Keep both hose runs clear of the static adapter and the service loop.
5. **Cover.** The [65 × 36 × 10 mm pack](cell.png) sits between the lid stops with the lead toward the rear. Two 8 mm soft straps pass through the four internal bridges and cradle the cell against a 1 mm insulating liner. The tray has no exposed strap holes. A 12.5 mm offset clears the antenna in plan view. Check radio performance with the lid on. Dry-fit a dummy pack first. Keep the fuse and wiring away from the pouch. Allow enough slack to lift the lid and unplug J1 before removing it. If the lid needs force or the pouch can move, correct the fit before installing the cell.
6. **Dock.** With the pin out, lower the tray onto the receiver until it reaches the stop. Insert the pin from the nose end, secure its clip and check by lifting. Remove the clip and pin and lift about 50 mm to free the pod. Recheck for binding, lash and cracks after repeated removals. The external keeper eye shares the printed structure. Use a separate restraint around the entire body, anchored independently to the vehicle.

The seals are designed to limit splashes. No physical leak test, ingress rating or speed rating exists. The attachment, material creep, vibration, pull-off, impact, wet and hot exposure, and fatigue have no test results. **Do not rely on tape, the print or this geometry check for high-speed retention.** The flat back is a mounting interface. Qualify the actual substrate, adhesive, full load path and backup restraint before any moving test. Glass and plastics can require [specific surface preparation](https://multimedia.3m.com/mws/media/2366399O/3m-vhb-structural-glazing-tape-b23f.pdf#page=2).

## Automatic restart

The [STWD100NYWY3F watchdog](https://www.st.com/resource/en/datasheet/stwd100.pdf) restarts the ESP32 if it stops sending a regular signal. It needs no separate sensor. Keep the black RUN cap off until the software sends a signal on IO2 and the reset wiring is tested. Remove USB and disconnect the battery before fitting or removing the cap.

![Where each leg of the watchdog and laser switch connects](Watchdog.png)

The watchdog has five small metal legs. Solder those to the matching strips on the [PA0086C board](https://www.chipquik.com/datasheets/PA0086C.pdf). The larger holes around the edge are for wires. The six-legged laser switch has its own board. The drawings show both chips from above and use a white dot to identify the corner with leg 1. Check the actual orientation marks and test each connection with a meter before supplying power.

| Watchdog leg | What to connect |
| --- | --- |
| 1 · WDO | ESP32 reset, EXT1-03 marked EN. Confirm the board has a resistor from reset to 3.3 V. Add 10 kΩ only if missing. |
| 2 · GND | Common ground. |
| 3 · EN | Connect through 4.7 kΩ to 3.3 V. Also connect to one of the two RUN pins. Connect the other RUN pin to ground. Keep this leg separate from the ESP32 pin also called EN. |
| 4 · WDI | Receive check-ins from EXT2-05 marked IO2. Fit 10 kΩ from this leg to ground. |
| 5 · VCC | Supply 3.3 V. Fit a 100 nF capacitor between legs 5 and 2 close to the chip. |

With the cap off, the resistor on leg 3 keeps the watchdog disabled. Fit the cap across both RUN pins to turn it on. The model shows where the chip, board, capacitor and cap go. The small resistors attach to the wires. Insulate their connections and verify room above the board. The drawing shows the chip leg numbers. Check how each hole on the actual board connects before soldering.

**Software and test plan.** With the laser unplugged and the cap off, verify the ESP32 starts sending a check-in well before 1.12 seconds and changes the signal every 250 ms while all required tasks are working. This software change is still pending. After testing, disconnect power, fit the cap and restart on the bench. Stop check-ins deliberately. The watchdog should pull reset low after 1.12 to 2.24 seconds, typically 1.6 seconds, and release it after 140 to 280 ms. Verify a clean restart. If it keeps restarting, disconnect power and remove the cap.

## Rear toggle and power

**Nexxtech miniature toggle.** The package specifies a 4.8 mm (3/16 inch) hole. The centre is 26 mm above the base and 27 mm from the glass-side wall, directly over the USB cover. Fit the lever for sideways travel. The reference body is 11 mm deep, 12 mm wide and 8 mm high, with another 3 mm for the lugs. These are estimates. Dry-fit with the strap, pack, both USB plugs and lid. Check full nut engagement, terminal insulation and clearance to the cell. Size the printed hole to the actual bushing if it sags.

**Find the contacts with power disconnected.** The [wiring example](Rear-toggle.png) places lug 1 toward the laser, lug 2 in the centre and lug 3 toward the dock. It illustrates a possible circuit through 1 and 2. Check continuity in each lever position against the numbered lugs on the part. Verify that it latches and that the contact rating covers the DC load and inrush. Use a pair that closes only in the intended ON position. Insulate all three lugs individually. Route cell positive through F1 and the toggle to INA228 VIN+, then branch from VIN− to the board battery positive, U1 VIN and U2 IN. Cell negative goes straight to battery negative. Opening the switch also disconnects the cell from the charger.

**Pack and shunt.** One Meshnology 3.7 V, 3000 mAh pouch provides a nominal 11.1 Wh. The supplied dimensions describe the pouch. Check the actual seams, protection board and lead exit. [Meshnology lists a 1.25 mm micro plug](https://meshnology.com/collections/frontpage/products/3-7v-3000mah-rechargeable-battery-for-arduino-esp32). Match the exact housing and polarity to a mating harness and a 2 mm Olimex battery pigtail. Do not infer pin order from colours or pitch. Verify protection, cell current rating, connector rating and the charger’s final voltage before plugging in. F1 sits near the pack connector. Select a DC fuse with insulated connections from measured startup current, normal current, fault current and the lowest-rated wire, switch or contact. The 5 × 9 × 5.2 mm fuse envelope is a sizing reference. Do not bypass protection to make it fit.

Solder the [INA228 VBUS jumper](https://learn.adafruit.com/adafruit-ina228-i2c-power-monitor/pinouts) to VIN+. The shunt sees total discharge and reverse charging current. Take both sensor feeds and returns at the harness splice, so the load current does not travel through the Olimex charger or a signal header.

| USB | SW1 | Expected state after electrical checks |
| --- | --- | --- |
| Out | OFF | Cell disconnected. Board and converter off |
| Out | ON | Battery operation. BAT runs the Olimex. U1 supplies the Holybro. IO4 may enable U2 after voltage checks |
| In | OFF | Bench debug. Cell disconnected, Q1 and Q2 hold both sensor supplies off |
| In | ON | Bench debug and charge via BAT. Q1 and Q2 hold both sensor supplies off |

**U1 feeds the Holybro only.** Fit one [Adafruit 4654 MiniBoost](https://www.adafruit.com/product/4654). Match VIN, GND, OUT and EN to the [board file](https://github.com/adafruit/Adafruit-TPS61023-PCB/blob/master/Adafruit%20TPS61023.brd). Adafruit lists 5.2 V. The [Holybro family](https://holybro.com/products/digital-air-speed-sensor-standard?variant=46520882397373) lists 4.75–5.25 V, leaving only 50 mV above nominal. Verify this variant. Scope startup and ripple under a representative light dummy load and radio bursts over the cell range. Check no-load peaks before attaching the module. If U1 exceeds the limits, leave it disconnected and revise the supply. Never route OUT to the laser or QT rail.

**U2 passes battery voltage to the laser.** Fit a [TPS22918DBVT](https://www.ti.com/lit/ds/symlink/tps22918.pdf) on a [PCB3007-1](https://www.digikey.ca/en/products/detail/chip-quik-inc/PCB3007-1/5978202). This switch provides on/off control without voltage conversion. See the [pin table](Power-pins.png). Connect pin 1 to the monitored cell, pin 2 to common ground, pin 3 to EXT1-04 (GPIO4) through R3, 1 kΩ. Pull pin 3 to ground through R2, 100 kΩ. Leave CT and QOD open. Pin 6 feeds LR1200E2 pin 2. Fit a 1 µF ceramic at IN and 100 nF at OUT to ground, close to the switch. Confirm pin 1, capacitor clearance, slew and inrush before mounting. Laser pin 1 is common ground. GPIO21 drives SW-SHOT separately.

**Low battery.** [ERDI](https://erdicn.com/products/lr1200e2-laser-distance-sensor-with-2-10hz-adaptive-frequency) specifies 3.3–5.0 V and about 350 mA at startup. Measure directly at the laser during that pulse with the radio active. The INA228 measures upstream of U2. Set a cutoff above 3.3 V by at least the worst measured path drop, startup sag and measurement margin. Keep IO4 low on boot, invalid readings, USB or low voltage. Latch off on undervoltage until recovery is verified. Implement and test this before running on battery. Use a protected pack and stop the entire pod before reaching the board or cell limit. U1 can run below a safe cell voltage. The laser may stop earlier than the other sensors.

**USB inhibit.** On [Olimex Rev B](https://github.com/OLIMEX/ESP32-S3-DevKit-LiPo/blob/main/HARDWARE/ESP32-S3-DevKit-LiPo_Rev_B/ESP32-S3-DevKit-LiPo_Rev_B.pdf), use EXT1-21 only as USB presence. Connect both [ZVNL110A](https://www.diodes.com/part/view/ZVNL110A) gates there with one shared 100 kΩ R1 to ground. Ground both sources. Q1 drain goes to U1 EN, Q2 drain to U2 ON. Keep the drains separate. USB should pull both controls low, overriding IO4. Without USB the MiniBoost enables through its own pull-up. Test both USB ports individually, including leakage and reset. Switch SW1 off before unplugging USB. The inhibit cannot replace physical disconnection.

**Holybro data.** No buffer is fitted. Keep the harness disconnected until SDA and SCL are verified for 3.3 V logic, combined pull-ups, low levels, rise time and backfeed with the Holybro off and USB powering the S3. Test the reverse power sequence too. If needed, add qualified voltage translation with powered-off isolation and recheck the layout. Never expose the S3 pins to 5 V. Keep the [SDP33 I²C board](https://echo-us.github.io/sdp3x-airspeed-sensor/technical-specifications/) on the 3.3 V side after confirming the version.

The [MK1-B bench sketch](../../firmware/pod-mk1b/README.md) holds the laser switch off and leaves the serial and trigger pins as inputs. Keep the laser disconnected. Verify no current feeds back through the signal pins during reset, USB insertion and removal. Add isolation or voltage translation as required. The original Mk1 firmware uses different pins.

**Bench order.** Check with a current-limited supply and dummy loads first. Confirm both outputs and USB lockout before installing a cell. For charging, verify the actual pack permits a 4.20 V termination and the fitted [BL4054B variant](https://www.belling.com.cn/media/file_object/bel_product/BL4054B/datasheet/BL4054B_V1.5_en.pdf) matches. The Rev B 10 kΩ program resistor implies about 100 mA. From empty, 3000 mAh divided by 100 mA is 30 hours before taper. Verify current direction and charge termination. There is no cell temperature input. Charge only within the pack’s allowed temperature range, under supervision on a nonflammable surface. Never use both chargers at once.

Start with SW1 off, connect USB, check both outputs are off, then turn SW1 on to charge. Turn SW1 off before removing USB. For a battery test, unplug USB, secure the cap, clear the laser path and then turn the toggle on. Measure runtime and rail droop under load. The radio, boost converter, switch, charger and firmware still require bench qualification.

## Outside air

![Outboard elevation with the probe at left, static port in the smooth panel and vent at right](flow.png)

The probe points forward, to the **left** in this elevation. Air approaches from the left. In the CAD coordinate system X increases toward the probe. The static pressure tap is at X = 110 mm. The vent openings occupy X = 40–74 mm. Their forward edge is 36 mm aft of the tap. The full side panel from the tap to the nose radius at X = 191 mm stays smooth. Keep print seams, proud rivets, tape edges, sealant beads and labels away from this surface. Set the actual tap flush. Measure the flange and transfer the countersunk fasteners before assembly.

This checks geometry only. The nose, probe support, vehicle, window and yaw can still bias pressure. The [FAA instrument handbook](https://www.faa.gov/sites/faa.gov/files/regulations_policies/handbooks_manuals/aviation/FAA-H-8083-15B.pdf#page=98) explains position error. Use a controlled airflow fixture and an independent reference to measure static offset versus flow and yaw. Repeat with the aft vents open and temporarily covered flush. Keep the two reference sources separate. Agreement between two sensors on the same static line cannot reveal shared bias.

**Keep the [SHT41](https://sensirion.com/products/catalog/SHT41) for outside temperature and relative humidity.** A [thermocouple and MCP9600](https://www.microchip.com/en-us/product/MCP9600) can check temperature independently but cannot measure humidity. The air well samples through 16 downward-facing slots. The sealed well is now beside the INA228 and below the cell. Check heating with the board running. Check response time and temperature bias against a shaded reference. Relative humidity is not direct detection of rain or liquid water. This mechanical revision does not enable sensor logging in the bring-up firmware.

## Close the enclosure

Print the [full-size seal patterns](Seals.svg) on paper, landscape, at 100%. Check the 50 mm reference before cutting. The gasket and bond films are separate materials. None is part of the rigid print plate.

- **Air well.** Bond the 43 × 24 mm cup to the aft slots with its rear edge at X = 36 mm and lower edge 9.8 mm above the floor datum. Point the sensing face outboard. Branch the four sensor wires at the INA228 QT feed. Keep the power splice inboard of the cup. Use the two small seats with thin insulating pads. Feed the four conductors through the 4.2 mm hole before terminating them. Seal the cable entry and bond the entire cup rim to the inside of the outboard wall. The model reserves a 0.4 mm bond line. Align the cup over every slot. Keep adhesive, uncured vapour and conformal coating away from the sensing film. Keep the low slots open to drain.
- **Lid.** Fit a continuous closed-cell gasket, 2.4 mm wide, compressed to 0.5 mm at the outer rim. The posts limit compression. Check contact all the way around and use sealing washers on the six blind fasteners as appropriate. Battery straps and tie channels stay inside. Secure the static fitting and fasteners with sealed interfaces without blocking the port. Fit a compliant bush for the actual probe in the 12.5 mm nose bore. The sample 5 mm probe leaves a 5 mm inner diameter in the bush.
- **Rear.** The optional 0.4 mm compressed ring seals only the toggle base. The lever has no verified weather seal. Use the closed tray if you omit the switch. The two 12.2 × 6.9 mm slots take the [flexible cover](print/USB-cover.stl) when disconnected. The loose-fit prototype needs a compliant face seal and positive retention before exposure. The enclosure is open while USB is plugged in. Use the [opaque blank](print/Optical-blank.stl) over the optical aperture with the laser off until the glass is available. For ranging, use a 26 × 16 × 2 mm 905 nm compatible, antireflection-coated pane with a continuous 0.4 mm perimeter bond. No printed plastic in the light path. Check for internal reflections and false readings with the pane installed.
- **Check before loading.** Use a spare, unpowered enclosure and dry witness paper. Check the seams, gland, blank or glass, fasteners and well with light spray. Inspect for moisture and repair leaks before installing electronics. An empty shell test does not establish an ingress protection rating.

## Laser test

The [ERDI LR1200E2](https://erdicn.com/products/lr1200e2-laser-distance-sensor-with-2-10hz-adaptive-frequency) has a 4 m minimum standard range. With the tray level, the cradle points backward and 10° down. On flat ground at 1 m lens height, the predicted slant range is 1/sin(10°) = 5.76 m, about 5.67 m behind the lens. Pitch, surface reflectivity, spray and vehicle trim can change or prevent a return. Check the line of sight with the laser off. Test stationary with a controlled clear path and a diffuse target. Keep it off around traffic or people. Treat the result as **slant range only**. Never feed it to a height display. The enclosure does not add sensor logging or drivers.

## Rebuild and check

From the repository root with Python 3.11, CadQuery 2.8, trimesh 5.2, manifold3d and optionally SolidCraft CLI on PATH, run the following. Change the angle in degrees for the local glass. Omit `--solidcraft` to skip the native files and previews.

```
python -B hardware/pod-mk1b/generate.py --angle 20 --solidcraft --render-parts --out .build/mk1b-window/my-fit
python -B hardware/pod-mk1b/check.py .build/mk1b-window/my-fit
python -B hardware/pod-mk1b/gauge.py
python -B hardware/pod-mk1b/seals.py
blender -b --factory-startup --python-exit-code 1 --python hardware/pod-mk1b/render.py -- .build/mk1b-window/my-fit inside wiring boards rear pod pressure motion power humidity vent compass battery cell flow
blender -b --factory-startup --python-exit-code 1 --python hardware/pod-mk1b/render.py -- .build/mk1b-window/my-fit --showcase --grey-orange hero outboard
python -B hardware/pod-mk1b/inspection.py .build/mk1b-window/my-fit
python -B hardware/pod-mk1b/guide.py .build/mk1b-window/my-fit
```

The [terminal map](terminals.py) drives the CAD pads, reference leads and guide. [Inspection geometry](inspection.py) needs SolidCraft CLI. The [guide generator](guide.py) uses ReportLab 4, Pillow, the project's Barlow fonts and Poppler's pdftoppm. The geometric check reads back pad locations from STEP. It cannot verify a physical harness.

The [generator](generate.py) defines print and clearance geometry. [Hose routes](routes.py), [print plates](plate.py) and the [angle gauge](gauge.py) have separate sources. [Blender 5.2 renders](render.py) use the same housing meshes with additional package details and [individual leads](looms.py). Chip markings, small components and PCB traces are illustrative. The TDK header is estimated from a photo. The SDP33 case follows the Echo drawing with approximate socket and recess geometry. Confirm actual plugs, heights, adapter, battery, tee and trap sizes before assembly.

The [check](check.py) verifies watertight meshes, compares volumes, tests STEP groups pairwise to 0.05 mm³, checks the forward wall, port face and 16 aft vents, tests all three clearances and samples each of 15 dock slides every 2 mm, tests the stop, flanks and pin and checks the two tray variants, simulated toggle travel from −25° to +25° in 5° steps, both optical paths and USB plug envelopes. It does not simulate water, temperature, vibration, electrical compatibility or the detailed render harness.
