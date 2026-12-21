#pragma once
// Which of MK1-B's parts answer on their bus, and what they say they are: one line each, `POD PROBE <part>`,
// "found" with what it read, "answers but" with what was wrong, or "no answer". The checks stop the SDP33
// and reset the MS5525DSO. No continuous measurements are started.
#include <SPI.h>
#include <Wire.h>
#include "PodBoard.h"
#include "PodIds.h"

namespace probe {

// One register over SPI, mode 0, at 1 MHz (the RM3100's limit; the ICM-45686 takes 24). A read sets the
// address's top bit. Both parts send something during the address byte: the RM3100 its status.
inline uint8_t spiRead(SPIClass& bus, int cs, uint8_t reg) {
  bus.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(cs, LOW);
  bus.transfer(reg | 0x80);
  uint8_t value = bus.transfer(0);
  digitalWrite(cs, HIGH);
  bus.endTransaction();
  return value;
}

inline bool i2cWrite(uint8_t address, const uint8_t* bytes, size_t count) {
  Wire.beginTransmission(address);
  Wire.write(bytes, count);
  return Wire.endTransmission() == 0;
}
inline bool i2cRead(uint8_t address, uint8_t* out, size_t count) {
  if (Wire.requestFrom(address, uint8_t(count)) != count) return false;
  for (size_t i = 0; i < count; i++) out[i] = Wire.read();
  return true;
}
// A register: its address written, then `count` bytes read with a repeated start.
inline bool i2cRegister(uint8_t address, uint8_t reg, uint8_t* out, size_t count) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  return i2cRead(address, out, count);
}
inline bool command(uint8_t address, uint16_t code) {
  uint8_t bytes[] = {uint8_t(code >> 8), uint8_t(code)};
  return i2cWrite(address, bytes, 2);
}

inline void imu(SPIClass& bus) {
  uint8_t who = spiRead(bus, board::imuCs, podids::imuWhoAmI);
  if (who == podids::imuIs)
    Serial.printf("POD PROBE imu ICM-45686 found: WHO_AM_I 0x%02x\n", who);
  else if (who == 0x00 || who == 0xff)
    Serial.printf("POD PROBE imu ICM-45686 no answer (0x%02x)\n", who);
  else
    Serial.printf("POD PROBE imu ICM-45686 answers but WHO_AM_I is 0x%02x, not 0x%02x\n", who, podids::imuIs);
}

inline void magnetometer(SPIClass& bus) {
  uint8_t revision = spiRead(bus, board::magCs, podids::magRevision);
  if (revision == podids::magIs)
    Serial.printf("POD PROBE mag RM3100 found: REVID 0x%02x\n", revision);
  else if (revision == 0x00 || revision == 0xff)
    Serial.printf("POD PROBE mag RM3100 no answer (0x%02x)\n", revision);
  else
    Serial.printf("POD PROBE mag RM3100 answers: REVID 0x%02x (PNI's sample code says 0x%02x)\n", revision,
                  podids::magIs);
}

inline void barometer() {
  uint8_t id = 0;
  if (!i2cRegister(board::bmp585, podids::bmpChipId, &id, 1))
    Serial.printf("POD PROBE baro BMP585 no answer at 0x%02x\n", board::bmp585);
  else
    Serial.printf("POD PROBE baro BMP585 %s: CHIP_ID 0x%02x\n", podids::bmpIs(id) ? "found" : "answers but",
                  id);
}

inline void powerMonitor() {
  uint8_t maker[2], device[2];
  if (!i2cRegister(board::ina228, podids::inaMaker, maker, 2) ||
      !i2cRegister(board::ina228, podids::inaDevice, device, 2)) {
    Serial.printf("POD PROBE power INA228 no answer at 0x%02x\n", board::ina228);
    return;
  }
  uint16_t m = uint16_t(maker[0] << 8 | maker[1]), d = uint16_t(device[0] << 8 | device[1]);
  Serial.printf("POD PROBE power INA228 %s: maker 0x%04x, device 0x%04x\n",
                podids::inaIs(m, d) ? "found" : "answers but", m, d);
}

// SHT41: its serial number, two words with their CRCs, 10 ms after it is asked.
inline void airTemperature() {
  uint8_t ask = 0x89, reply[6];
  uint16_t words[2];
  if (!i2cWrite(board::sht41, &ask, 1)) {
    Serial.printf("POD PROBE air SHT41 no answer at 0x%02x\n", board::sht41);
    return;
  }
  delay(10);
  if (!i2cRead(board::sht41, reply, 6) || !podids::sensirionWords(reply, 2, words))
    Serial.println("POD PROBE air SHT41 answers but its serial number failed its CRC");
  else
    Serial.printf("POD PROBE air SHT41 found: serial %04x%04x\n", words[0], words[1]);
}

// SDP33: continuous measurement stopped first (it takes no other command while measuring), then its product
// number and serial: six words with their CRCs.
inline void airspeedZero() {
  if (!command(board::sdp33, 0x3ff9)) {
    Serial.printf("POD PROBE zero SDP33 no answer at 0x%02x\n", board::sdp33);
    return;
  }
  delay(1);
  uint8_t reply[18];
  uint16_t words[6];
  if (!command(board::sdp33, 0x367c) || !command(board::sdp33, 0xe102) || !i2cRead(board::sdp33, reply, 18) ||
      !podids::sensirionWords(reply, 6, words)) {
    Serial.println("POD PROBE zero SDP33 answers but its product number did not read with good CRCs");
    return;
  }
  uint32_t product = uint32_t(words[0]) << 16 | words[1];
  Serial.printf("POD PROBE zero SDP33 %s: product 0x%08lx, serial %04x%04x%04x%04x\n",
                podids::sdp33Is(product) ? "found" : "answers but", (unsigned long)product, words[2],
                words[3], words[4], words[5]);
}

// MS5525DSO: reset, then its eight PROM words and their CRC.
inline void airspeed() {
  const uint8_t reset = 0x1e;
  if (!i2cWrite(board::ms5525, &reset, 1)) {
    Serial.printf("POD PROBE pitot MS5525DSO no answer at 0x%02x\n", board::ms5525);
    return;
  }
  delay(10);
  uint16_t prom[8];
  for (int i = 0; i < 8; i++) {
    // Each read is its own command, then a stop, then the two bytes.
    uint8_t read = uint8_t(0xa0 + 2 * i), bytes[2];
    if (!i2cWrite(board::ms5525, &read, 1) || !i2cRead(board::ms5525, bytes, 2)) {
      Serial.println("POD PROBE pitot MS5525DSO answers but its PROM did not read");
      return;
    }
    prom[i] = uint16_t(bytes[0] << 8 | bytes[1]);
  }
  Serial.printf("POD PROBE pitot MS5525DSO %s: PROM",
                podids::msPromGood(prom) ? "found" : "answers but its CRC fails,");
  for (uint16_t w : prom) Serial.printf(" %04x", w);
  Serial.println();
}

}  // namespace probe

inline void probeAll(SPIClass& imuBus, SPIClass& magBus) {
  probe::imu(imuBus);
  probe::magnetometer(magBus);
  probe::airspeed();
  probe::airspeedZero();
  probe::barometer();
  probe::airTemperature();
  probe::powerMonitor();
}
