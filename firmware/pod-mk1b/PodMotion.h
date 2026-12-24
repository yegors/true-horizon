#pragma once
// MK1-B's gyro, accelerometer and magnetometer: their registers, how each is set up and read, and what is taken
// for a reading. No Arduino in here: the desktop checks run it against a pretend part (tests/PodChecks.cpp). None
// of it has met the real parts yet.
//
// `Bus` reads and writes registers and waits: read(reg, out, count), write(reg, in, count), waitUs(us).
//
// Sources. ICM-45686: TDK's own driver (tdk-invn-oss/motion.mcu.icm45686.driver, inv_imu_regmap_le.h,
// inv_imu_defs.h, inv_imu_driver.c) and Linux's (drivers/iio/imu/inv_icm45600). RM3100: PNI's user manual and
// Linux's rm3100-core.c.
#include <math.h>
#include <initializer_list>
#include <stddef.h>
#include <stdint.h>
#include "PodIds.h"

namespace motion {

template <class Bus>
uint8_t readOne(Bus& bus, uint8_t reg) {
  uint8_t v = 0;
  bus.read(reg, &v, 1);
  return v;
}
template <class Bus>
void writeOne(Bus& bus, uint8_t reg, uint8_t value) {
  bus.write(reg, &value, 1);
}

// TDK ICM-45686. +-16 g, +-1000 degrees a second, 400 readings a second through its own 50 Hz filter: an engine
// shakes at 40 Hz and up, which at a slower rate or with no filter folds into what looks like a slow turn.
struct Imu {
  static constexpr uint8_t accelData = 0x00, powerMode = 0x10, accelConfig = 0x1b, gyroConfig = 0x1c,
                           innerAddress = 0x7c, innerData = 0x7e, misc2 = 0x7f;
  static constexpr uint16_t dataOrder = 0xa267, gyroFilter = 0xa4ac, accelFilter = 0xa583;
  static constexpr uint8_t accelSet = 1 << 4 | 7, gyroSet = 2 << 4 | 7, bothOn = 0x0f, eighth = 2;
  static constexpr float perForce = 16 * 9.80665f / 32768, perRate = 1000 / 57.29578f / 32768;
  static constexpr int16_t noReading = -32768;
  static constexpr uint32_t silentUs = 100000;  // Nothing new for this long: it is not measuring.

  float force[3] = {0, 0, 0}, rate[3] = {0, 0, 0};  // m/s^2 and rad/s, in the part's own axes.
  bool up = false;

  // Reset, set up, and read back: false if it is not there or did not take what it was told.
  template <class Bus>
  bool begin(Bus& bus) {
    up = false;
    if (readOne(bus, podids::imuWhoAmI) != podids::imuIs) return false;
    writeOne(bus, misc2, 2);
    bus.waitUs(2000);  // A millisecond, by TDK's driver.
    if (readOne(bus, podids::imuWhoAmI) != podids::imuIs) return false;
    highFirst = readInner(bus, dataOrder) & 2;
    writeOne(bus, accelConfig, accelSet);
    writeOne(bus, gyroConfig, gyroSet);
    for (uint16_t reg : {gyroFilter, accelFilter}) {
      writeInner(bus, reg, uint8_t((readInner(bus, reg) & ~7) | eighth));
      if ((readInner(bus, reg) & 7) != eighth) return false;
    }
    writeOne(bus, powerMode, bothOn);
    bus.waitUs(80000);  // The gyro takes 70 ms to start.
    haveLast = false;
    return up = asSet(bus);
  }
  // Still set as it was: one that lost its power for a moment answers as before, and measures nothing.
  template <class Bus>
  bool asSet(Bus& bus) {
    return readOne(bus, podids::imuWhoAmI) == podids::imuIs && readOne(bus, powerMode) == bothOn &&
           readOne(bus, accelConfig) == accelSet && readOne(bus, gyroConfig) == gyroSet;
  }
  // True with a new reading in `force` and `rate`. Asked more often than it measures: the same twelve bytes as
  // last time are not a new one, as its noise is several steps.
  template <class Bus>
  bool read(Bus& bus, uint32_t nowUs) {
    uint8_t b[12];
    bus.read(accelData, b, 12);
    bool fresh = !haveLast, ones = true, zeros = true;
    for (int i = 0; i < 12; i++) fresh |= b[i] != last[i], ones &= b[i] == 0xff, zeros &= b[i] == 0;
    if (!fresh || ones || zeros) return false;
    int16_t v[6];
    for (int i = 0; i < 6; i++) {
      v[i] = int16_t(highFirst ? b[2 * i] << 8 | b[2 * i + 1] : b[2 * i + 1] << 8 | b[2 * i]);
      if (v[i] == noReading) return false;
    }
    for (int i = 0; i < 12; i++) last[i] = b[i];
    haveLast = true;
    readAtUs = nowUs;
    for (int i = 0; i < 3; i++) force[i] = v[i] * perForce, rate[i] = v[i + 3] * perRate;
    return true;
  }
  bool silent(uint32_t nowUs) const { return !haveLast || nowUs - readAtUs > silentUs; }

  // Registers behind a 16-bit address: the address, then the data, 4 us between.
  template <class Bus>
  uint8_t readInner(Bus& bus, uint16_t reg) {
    const uint8_t address[2] = {uint8_t(reg >> 8), uint8_t(reg)};
    bus.write(innerAddress, address, 2);
    bus.waitUs(4);
    uint8_t v = readOne(bus, innerData);
    bus.waitUs(4);
    return v;
  }
  template <class Bus>
  void writeInner(Bus& bus, uint16_t reg, uint8_t value) {
    const uint8_t all[3] = {uint8_t(reg >> 8), uint8_t(reg), value};
    bus.write(innerAddress, all, 3);
    bus.waitUs(4);
  }

 private:
  bool highFirst = false, haveLast = false;
  uint8_t last[12] = {};
  uint32_t readAtUs = 0;
};

// PNI RM3100: all three axes over and over, 75 times a second at its usual 200 cycles.
struct Magnetometer {
  static constexpr uint8_t mode = 0x01, cycles = 0x05, period = 0x0b, results = 0x24, status = 0x34;
  static constexpr uint8_t allAxes = 0x71, at75Hz = 0x95;
  static constexpr float perUt = 75;                // Counts a microtesla, at 200 cycles.
  static constexpr float leastUt = 5, mostUt = 400;  // The Earth's is 22 to 67: outside these it is not a field.
  static constexpr uint32_t silentUs = 200000;

  float field[3] = {0, 0, 0};  // uT, in the part's own axes.
  bool up = false;

  template <class Bus>
  bool begin(Bus& bus) {
    up = haveOne = false;
    const uint8_t two[6] = {0, 200, 0, 200, 0, 200};
    bus.write(cycles, two, 6);
    writeOne(bus, period, at75Hz);
    writeOne(bus, mode, allAxes);
    uint8_t back[6];
    bus.read(cycles, back, 6);
    for (int i = 0; i < 6; i++)
      if (back[i] != two[i]) return false;
    return up = readOne(bus, period) == at75Hz;
  }
  template <class Bus>
  bool read(Bus& bus, uint32_t nowUs) {
    uint8_t ready = readOne(bus, status);
    if (!(ready & 0x80) || ready == 0xff) return false;
    uint8_t b[9];
    bus.read(results, b, 9);
    float f[3], size = 0;
    for (int i = 0; i < 3; i++) {
      int32_t v = int32_t(uint32_t(b[3 * i]) << 24 | uint32_t(b[3 * i + 1]) << 16 | uint32_t(b[3 * i + 2]) << 8) >> 8;
      f[i] = v / perUt;
      size += f[i] * f[i];
    }
    if (!(size > leastUt * leastUt && size < mostUt * mostUt)) return false;
    for (int i = 0; i < 3; i++) field[i] = f[i];
    readAtUs = nowUs, haveOne = true;
    return true;
  }
  bool silent(uint32_t nowUs) const { return !haveOne || nowUs - readAtUs > silentUs; }

 private:
  bool haveOne = false;
  uint32_t readAtUs = 0;
};

// How a board sits in the pod: for each of the pod's axes (x ahead along the probe, y left, z up), the part's axis
// that points along it, 1 to 3, negative if it points the other way.
struct Axes {
  int8_t of[3];
  void turn(const float in[3], float out[3]) const {
    for (int i = 0; i < 3; i++) out[i] = of[i] < 0 ? -in[-of[i] - 1] : in[of[i] - 1];
  }
  // A turn, and not a mirror image, which would turn every bank into the other one.
  bool proper() const {
    int m[3][3] = {};
    for (int i = 0; i < 3; i++) {
      int a = of[i] < 0 ? -of[i] : of[i];
      if (a < 1 || a > 3) return false;
      m[i][a - 1] = of[i] < 0 ? -1 : 1;
    }
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
               m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]) == 1;
  }
};

}  // namespace motion
