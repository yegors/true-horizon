#pragma once
// MK1-B's pins on the Olimex ESP32-S3-DevKit-LiPo, board revision B: the rig's column of the table in
// hardware/breakout-build/README.md ("The S3 board's fixed pins"). Change them there first.
#include <stdint.h>

namespace board {

// Fixed on the board: its sense dividers, LED and button.
// The first board's USB divider has 220 k on top. The reading saturates with USB connected.
constexpr int usbSense = 5;
constexpr int cellSense = 6;                          // The cell through 470 k over 150 k, with 100 nF.
constexpr float cellRatio = (470.f + 150.f) / 150.f;  // 4.133.
constexpr int led = 38;  // Green, lit low.
constexpr int button = 0;

// The shared I2C bus, on the pUEXT socket's pins with the board's 2.2 k pull-ups: 100 kHz for the SDP33.
constexpr int sda = 48, scl = 47;
constexpr uint32_t i2cHz = 100000;
constexpr uint8_t sdp33 = 0x21, ina228 = 0x40, sht41 = 0x44, bmp585 = 0x47, ms5525 = 0x76;

// The IMU on the first SPI bus, the magnetometer alone on the second: a stuck line on one bus takes out
// only one of the attitude and the heading.
constexpr int imuCs = 10, imuMosi = 11, imuSck = 12, imuMiso = 13, imuInterrupt = 9;
constexpr int magCs = 42, magSck = 41, magMosi = 40, magMiso = 39, magReady = 8;
constexpr int bmpInterrupt = 7;
// How each sits in the pod: the part's axis along the pod's x (ahead), y (left) and z (up), 1 to 3, negative the
// other way round (motion::Axes). NOT CHECKED: no board has been wired. Until each is, on the bench, by tilting the
// pod with `m` on the console, the pod sends neither an attitude nor a field, and the panel flies on its own.
constexpr int8_t imuAxes[3] = {1, 2, 3}, magAxes[3] = {1, 2, 3};
constexpr bool imuAxesChecked = false, magAxesChecked = false;

// The laser's serial port, named from the ESP's side: it receives on 16 (the laser's transmit, through 1 k)
// and transmits on 15 (to the laser's receive).
constexpr int laserRx = 16, laserTx = 15;
// U2 switches battery power to the laser. The Holybro's MiniBoost is controlled by the USB circuit.
constexpr int laserEnable = 4;
constexpr int laserShot = 21;
constexpr int watchdogKick = 2;  // Leave the STWD100 RUN cap off during bring-up.

}  // namespace board
