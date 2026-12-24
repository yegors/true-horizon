# MK1-B pod: bring-up firmware

True Horizon is an experimental, uncertified prototype that has not been flown. Never use it as a primary reference.

This bench sketch runs on the Olimex ESP32-S3-DevKit-LiPo in the [MK1-B window pod](../../hardware/pod-mk1b/README.md). Use it to check one sensor at a time against the [wiring table](../../hardware/breakout-build/README.md#the-s3-boards-fixed-pins). Only the bare board has been tested. It now also reads the gyro and the compass, works out the attitude and answers the panel, **written and compiled, not yet run on a wired sensor**. The airspeed, the pressure, the outside air, the laser and the cell are not read yet. [MK1's firmware](../pod) still runs the original pod.

## What it does

- Holds the laser power switch off on GPIO4. Pins 15, 16 and 21 stay as inputs. Leave the laser unplugged and the STWD100 watchdog's RUN cap off. There is no automatic battery cutoff or watchdog check-in yet.
- Reads the board's USB and cell sense pins every 10 s. The USB reading is the voltage at the sense pin only.
- Starts the I²C bus on 48 and 47 at 100 kHz, the IMU's SPI bus on 10 to 13 and the RM3100's on 39 to 42, as [PodBoard.h](PodBoard.h) maps them.
- Prints one `POD PROBE` line per sensor. **Found** means its identification check passed. **Answers but** indicates a failed check. **No answer** means the probe got no usable response. Probing stops continuous measurement on the SDP33 and resets the MS5525DSO.

- Reads the ICM-45686 (400 a second) and the RM3100 (75 a second) in a task of their own, works out the attitude 200 times a second ([PodAttitude.h](../libraries/PodLink/src/PodAttitude.h)), and learns the gyro's bias while the pod is still.
- Opens the pod's access point, answers the panel's requests and sends the attitude 50 times a second (link version 8). Every sensor it does not read is marked as not there.

**The attitude is not sent until its axes are checked.** Nobody has seen which way round either board sits in the pod. With the parts wired, press `m` and turn the pod by hand:

| Do | `m` must read |
| --- | --- |
| Level and still | Force about 0, 0, +9.8 |
| Nose up | Pitch positive |
| Right side down | Bank positive |
| Turn to the right, level | The third rate negative |
| Point north | The first field figure positive, the third negative (in Canada) |

Set `imuAxes` and `magAxes` in [PodBoard.h](PodBoard.h) until all of it does, then `imuAxesChecked` and `magAxesChecked`. A pair of axes that would make a mirror image fails `tests/PodChecks.cpp`. Then **Set wings level** on the panel, which levels the pod too.

With no airspeed read yet, a long turn is flown on the gyro alone, good for a minute or two: enough for the bench and a car, not for more ([Sensors](../../docs/systems/sensors.md#the-attitudes-sources)).

The single MiniBoost powers only the Holybro. The USB circuit disables it while debugging, so the Holybro can be silent on USB. Check supply and data voltages and leakage [before connecting its data wires](../../hardware/pod-mk1b/README.md#rear-toggle-and-power).

| Part | Bus | Proof |
| --- | --- | --- |
| ICM-45686 | First SPI | WHO_AM_I reads 0xE9 |
| RM3100 | Second SPI | REVID; 0x22 by PNI's sample code, so any answer but all zeros or all ones is reported |
| MS5525DSO | I²C 0x76 | Its PROM's CRC |
| SDP33 | I²C 0x21 | Its product number, with Sensirion's CRCs |
| BMP585 | I²C 0x47 | CHIP_ID 0x51 (or 0x50) |
| SHT41 | I²C 0x44 | Its serial number, with Sensirion's CRCs |
| INA228 | I²C 0x40 | Maker 0x5449, device 0x228 |

## What its drivers are to do

Two rules for the drivers to come are written and checked ahead of them, in [PodAir.h](../libraries/PodLink/src/PodAir.h): which of the two airspeed sensors answers the panel, and when the laser's switch may be on by the cell's voltage ([Sensors](../../docs/systems/sensors.md#airspeed)). Nothing on this board runs them yet. Their outcome goes to the panel in the reply's `Board` block ([PodLink.h](../libraries/PodLink/src/PodLink.h), version 8 of the link): which sensor answers, what each reads, the cell's voltage, whether it is low, and the laser's switch. The panel's **AIRSPEED FAIL** and **POD BATTERY**, and its Systems rows for this pod, are read from that block, and this sketch sends it with the sensors marked as not there. The simulator's pod does, so each fault of these sensors has a [flight](../../docs/systems/simulator.md#faults) through the panel. Their limits are first figures, to be set again from the parts once they are read.

The checksums and identities are checked on the desktop by `tests/PodChecks.cpp`. The MS5525DSO's CRC is TE's routine for the MS5611, which PX4 uses for this part: it is to be confirmed on the real one.

## Build and flash

```
python tools/version.py --stamp
arduino-cli compile --profile pod-mk1b --build-path .build/pod-mk1b firmware/pod-mk1b
arduino-cli upload --profile pod-mk1b -p <port> --input-dir .build/pod-mk1b firmware/pod-mk1b
```

The port is the board's CH340X. Several boards here show up as a CH340, so read the chip first (`esptool flash-id`): this one is an ESP32-S3 with 8 MB of PSRAM and 8 MB of flash.

## Console

115200 baud. Opening the port must leave DTR and RTS low: either one resets the board.

| Key | Does |
| --- | --- |
| `s` | The chip and the power readings |
| `i` | An I²C scan |
| `p` | Every part probed again; the attitude stops meanwhile |
| `m` | The attitude, the accelerometer, the rates and the field, in the pod's axes |
| `h` | The commands |

## Measured on the first board

- ESP32-S3 revision 0.2, 8 MB of PSRAM (octal) and 8 MB of flash.
- The USB sense pin read 3.1 V with USB in: 220 k is on top, and 5 V is past the ADC's range, so it says only that USB is present.
- With no part wired, the I²C scan finds nothing and every probe reports no answer.
