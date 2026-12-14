# Radio navigation and listening from the cabin

**Status: Exploring**, part of [Navigation](README.md). Not built: Nothing here is wired or in the firmware.

The panel is an emergency backup. It is free to use cheap modern parts and its own computation in place of a certified navigation radio. The idea: one or two receive-only software radios in the cabin, with the panel doing the signal processing, give it VOR bearings, ILS needles and the voice frequencies, with no antenna outside the aircraft.

Signal formats and minimum field strengths below follow ICAO Annex 10 but have not been checked against it here. The link margins are calculated, not measured.

## What it would give the panel

- **A position that does not come from GPS.** Bearings to every VOR in range at once, crossed into a fix. The station positions are known, so the bearing GPS predicts can be compared with the one received: disagreement means GPS is jammed or lying.
- **ILS needles.** Localizer and glideslope deviation, to lay beside the coded approach the panel already flies from GPS.
- **Listening.** Tower, ATIS and 121.5 MHz through the panel's speakers.
- **Marker beacons** on 75 MHz, for nothing extra.

A fifth UART or a certified radio is not needed for any of this.

## Why a cabin antenna and a cheap receiver are enough

**The information is in slow modulation.** Reflections off the aircraft's own airframe arrive nanoseconds late. The tones that carry the navigation information are so slow that such a delay changes nothing but the signal's strength.

| Signal | Band | What carries the information |
| --- | --- | --- |
| VOR | 108.00 to 117.95 MHz, horizontal polarization | The phase between two 30 Hz tones: one as AM on the carrier, one as FM on a 9,960 Hz subcarrier. One degree of bearing is 93 µs. Morse ident on 1,020 Hz. |
| Localizer | 108.10 to 111.95 MHz | The difference in depth between a 90 Hz and a 150 Hz AM tone, 20 % each on the centreline. |
| Glideslope | 329.15 to 335.00 MHz, paired with the localizer | The same two tones, 40 % each on the path. |
| Voice | 118 to 137 MHz, AM | 25 kHz and 8.33 kHz channels. |

**There is signal to spare.**

| | Minimum field in coverage (ICAO Annex 10) | Received with a 0 dBi antenna | Above the noise of a cheap dongle in 20 kHz |
| --- | --- | --- | --- |
| VOR, 113 MHz | 90 µV/m | -79 dBm | 46 dB |
| Localizer, 110 MHz | 40 µV/m | -86 dBm | 39 dB |
| Glideslope, 332 MHz | 400 µV/m | -76 dBm | 49 dB |

Noise floor taken as -125 dBm: thermal noise in 20 kHz plus a 6 dB noise figure. A poor antenna, 15 dB down, still leaves 24 dB or more.

**The panel's processor can run the radio.** RTL-SDR dongles already run straight off the ESP32-P4's USB host port in several public projects (OrcSDR, LakeShark, RF Scope, ADSBin and an ADS-B firmware), each with its own USB driver in place of the desktop library. The P4 has a high-speed and a full-speed USB port and both can be hosts.

Two of them, read in December 2026:

- **[RF Scope](https://github.com/thefatmoop/rf-scope-p4-c5)** puts a Nooelec NESDR SMArt v5 on a Waveshare ESP32-P4 5-inch touchscreen: spectrum, waterfall, AM, FM and sideband audio through the P4's speaker, and decoders. GPL-3.0, like this project, with the RTL-SDR driver from Osmocom's librtlsdr (GPL-2.0 or later) and LakeShark's USB host adapter. Its driver and AM demodulator are the nearest starting point for step 3 below and for listening.
- **[ADSBin](https://github.com/Kemerd/ADSBin)** is a stand-alone ADS-B receiver: a $23 Waveshare ESP32-P4 board and one or two Nooelec NESDR Nano 3 dongles, about $81 to $128. Its README sets out the RTL2832U's bring-up order register by register. It gives the 1090 MHz demodulator a whole core, and two demodulators saturate one. Its licence, PolyForm Noncommercial, does not allow its code here; what it documents may be read and done again. [Traffic](../traffic.md#decoding-on-the-panel)

The VOR and localizer tones need far less than ADS-B: a 2 MHz slice, filtered down to channels 25 kHz wide, against ADS-B's 2.4 million samples a second examined in full. Whether that fits beside the synthetic vision is not measured.

## What computation cannot fix

- **Overload from FM broadcast.** The localizer band starts at 108 MHz, directly above the broadcast band, and an 8-bit dongle is easily swamped. This takes a band-stop filter in the antenna lead, not software.
- **The aircraft's own transmitter.** The COM radio, a metre away, will blank the receiver while it transmits. The panel should hold the last good value and say so.
- **Dead directions.** A cabin antenna has nulls that move with heading. A second dongle on a second antenna, with the stronger of the two used, covers them.
- **The propeller.** Blades chop the signal at 3 × rpm ÷ 60. With three blades, 1,800 rpm is exactly 90 Hz, one of the two ILS tones. Knowing rpm lets the panel detect this and reject it or flag the needle. The rpm range on approach comes from the flight manual.
- **Reflections from terrain and buildings.** These carry a wrong bearing. Every receiver sees them.
- **DME.** Distance needs a transmitter to interrogate the station. Receive-only cannot do it.
- **Fewer VORs every year.** Both the United States and Canada are retiring stations. Check which remain where the aircraft flies before counting on a fix from several.

## Sketch of the build

**Front end**

- Dongle A: VOR and localizer, 108 to 118 MHz. It hears about 2 MHz at a time, so several stations at once; it can also retune to a voice frequency.
- Dongle B: glideslope, 329 to 335 MHz. Needed only for ILS.
- An FM broadcast band-stop filter ahead of dongle A.
- Antennas inside the cabin, horizontal: a half-wave dipole about 1.3 m long for VOR and localizer, about 0.45 m for glideslope. Copper tape along the glareshield or the canopy frame would do for a trial.

**Processing**

- **VOR.** Select the channel, take the AM envelope, filter the 30 Hz tone. Separately demodulate the 9,960 Hz subcarrier's FM to get the other 30 Hz tone. The phase between them is the bearing, tracked through a loop about 1 Hz wide. A Doppler VOR swaps which tone is which and reads the same.
- **Localizer and glideslope.** Measure the 90 Hz and 150 Hz amplitudes against the carrier over 100 to 200 ms. The difference in depth is the deviation.
- **Self-checks before a needle is shown.** The Morse ident matches the station expected. The two depths sum to the published value. Carrier strength is above a floor. The deviation agrees with the GPS position on the coded approach, when GPS is good.
- **Fix.** Station positions and each station's declination come from the navaid database. Bearings to two or more stations, with heading, airspeed and wind between updates, give a position. One degree at 30 NM is about half a mile across.

**In the panel**

- A new position source beside GPS, LAST and DR, and a GPS disagreement flag.
- Needles on the approach page.
- A listen key that tunes the frequency the panel already shows, such as the tower frequency on the Emergency page.

## First steps

1. **Bench, with a computer.** One dongle and an existing decoder (vortrack, voracious or SDRangel) against the nearest VOR, bearing compared with the true bearing from a known spot. VOR is line of sight: from the ground this may need a hill, or a drive toward the station or an airport with a localizer.
2. **Record raw samples** there and near a localizer, to develop against at the desk.
3. **Dongle on the panel's USB host port**, using one of the public ESP32-P4 drivers as the starting point: RF Scope's, whose licence fits.
4. **Port the VOR chain**, then localizer and glideslope.
5. **Cabin trial on the ground**, engine running, against the aircraft's own navigation indications, at several headings and rpm.

## Open questions

- **The port is there; its power is not known.** The CrowPanel's USB socket beside UART0 is wired to the P4's high-speed PHY ([UsbDisk.h](../../../firmware/panel/UsbDisk.h)). It is the port the card uploads and USB disk use today, as a device, so a dongle there takes it over. Whether the board supplies 5 V on it as a host, for a dongle's 300 to 500 mA, is not checked.
- How much processor is left beside the synthetic vision (about 17 fps with terrain, measured on one panel). If not enough, the radio work moves to a small companion computer that sends the panel bearings and deviations. ADSBin is that shape already: a $23 ESP32-P4 board with its own dongles. A radio box keeps the dongles' heat and noise off the panel too. The link is the harder part: J7 has one pin left once the [ADS-B receiver](../traffic.md) is wired, and an SPI gyro would want the same pins ([Better sensors](../../design/sensor-hardware.md#the-cabins-pins-decide-where-the-murata-goes)). Wi-Fi, as the pod uses, needs none.
- How much of the DA40's skin passes these frequencies. Glass fibre is largely transparent; where the airframe has carbon or lightning mesh, and where Diamond puts its own navigation antenna, are not confirmed.
- Whether an 8-bit dongle with a filter survives near strong FM stations, or a 12-bit receiver such as an Airspy is needed. An Airspy also hears the whole VOR band at once.
- Which navaid database to load, and whether it carries each station's declination.
- Whether one dongle can hop between localizer and glideslope fast enough to drop dongle B.

## Parts

| Item | Notes |
| --- | --- |
| RTL-SDR Blog V4 dongle, one or two | The one OrcSDR and LakeShark use. |
| Or Nooelec NESDR SMArt v5 or Nano 3 | The ones RF Scope and ADSBin use, with a 0.5 ppm TCXO; about $40 to $45 each in December 2026. |
| FM broadcast band-stop filter | Inline, SMA. |
| SMA leads and copper tape for dipoles | |

For step 1 and recording, any desktop SDR that covers 108 to 335 MHz will do; it need not be the one that goes in the cabin.

## Ready-made radios, for reference

Set aside: the build above does more for less. Kept in case a boxed receiver or a transmitter is ever wanted.

| Radio | What it is | Control |
| --- | --- | --- |
| MGL N16 | VOR, localizer and glideslope receiver, remote mount | Public interface document, CAN bus |
| MGL V16 | COM transceiver, remote mount | Public interface document, CAN bus |
| Val NAV 2KR, COM 2KR | Remote navigation receiver and COM | RS-232; no protocol document found |
| Garmin GTR 205, GNC 215 | COM, and NAV/COM | RS-232, messages in the installation manual |
| Trig TY91 | Remote COM | Driven by flight displays; no protocol found |
| TQ KRT2 | Panel COM with remote control | RS-232; an open-source implementation exists |
| Yaesu FTA-850L | Handheld COM with VOR, localizer and glideslope | None to the panel |

**Transmitting.** A home-built transmitter on aviation frequencies can block other aircraft. For talking, carry a handheld.

If a boxed radio is ever wired in: the panel has five UARTs, with one left after GPS, the cabin IMU and the [ADS-B receiver](../traffic.md). RS-232 needs a level shifter and CAN needs a transceiver chip. A transmitter cannot be powered from the panel.

## Sources

- [RF Scope](https://github.com/thefatmoop/rf-scope-p4-c5) and [ADSBin](https://github.com/Kemerd/ADSBin)
- [OrcSDR: RTL-SDR directly on an ESP32-P4](https://www.rtl-sdr.com/orcsdr-running-rtl-sdr-directly-on-an-esp32-p4/), [LakeShark](https://www.rtl-sdr.com/?p=66989) and the [ADS-B firmware for an ESP32-P4 board](https://www.rtl-sdr.com/portable-ads-b-receiver-firmware-for-the-esp32-p4-based-lilygo-t-display-p4-with-rtl-sdr/)
- [Espressif USB host notes for the ESP32-P4](https://docs.espressif.com/projects/esp-usb/en/latest/esp32p4/usb_host/usb_host_notes_index.html)
- [Open-source VOR receiver for Airspy and RTL-SDR (vortrack)](https://www.rtl-sdr.com/an-open-source-vor-receiver-for-airspy-and-rtl-sdr/) and [voracious](https://docs.rs/crate/voracious/0.4.1), which also covers the localizer
- [MGL N16](https://www.mglavionics.co.za/N16.html)
- [Garmin GTR 205 and GNC 215 pilot's guide](https://static.garmin.com/pumac/190-02766-02_c.pdf) and the [Dynon third-party device reference](https://www.dynonavionics.com/includes/guides/Third_Party_Device_Connection_and_Configuration_Reference-Rev_D.pdf)
- [TQ KRT2](https://www.tq-group.com/en/products/tq-aviation/krt2-radios/) and [KRT2Mngr](https://github.com/pwsimon/KRT2Mngr)
- [Handheld radio comparison](https://www.pilotmall.com/pages/handheld-aviation-radio-comparison-chart)
- [ISED licensing exemptions](https://ised-isde.canada.ca/site/spectrum-management-telecommunications/en/node/232) and [certification questions and answers](https://ised-isde.canada.ca/site/certification-engineering-bureau/en/common-questions-and-answers)
