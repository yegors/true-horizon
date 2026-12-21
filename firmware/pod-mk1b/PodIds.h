#pragma once
// What each of MK1-B's parts says it is, and the checksums its replies carry. No Arduino in here: the desktop
// checks build it (tests/PodChecks.cpp).
#include <stdint.h>
#include <stddef.h>

namespace podids {

// TDK ICM-45686: WHO_AM_I, 0x72, reads 0xE9 (DS-000577 rev 1.0; TDK's driver, INV_IMU_WHOAMI).
constexpr uint8_t imuWhoAmI = 0x72, imuIs = 0xe9;
// PNI RM3100: REVID, 0x36. 0x22 comes only from PNI's Arduino sample code, not its manual: a part that
// answers anything but all zeros or all ones is reported as answering.
constexpr uint8_t magRevision = 0x36, magIs = 0x22;
// Bosch BMP585: CHIP_ID, 0x01, reads 0x51 (datasheet 8.1); Bosch's own driver takes 0x50 as well.
constexpr uint8_t bmpChipId = 0x01;
inline bool bmpIs(uint8_t id) {
  return id == 0x51 || id == 0x50;
}
// TI INA228: MANUFACTURER_ID 0x3E reads 0x5449 ("TI"); DEVICE_ID 0x3F holds the die 0x228 over a 4-bit
// revision (SLYS021A, 7-23 and 7-24).
constexpr uint8_t inaMaker = 0x3e, inaDevice = 0x3f;
inline bool inaIs(uint16_t maker, uint16_t device) {
  return maker == 0x5449 && (device >> 4) == 0x228;
}
// Sensirion SDP33: its product number, whose last byte is a revision that may change (datasheet 6.3.6).
inline bool sdp33Is(uint32_t product) {
  return (product & 0xffffff00u) == 0x03010300u;
}

// Sensirion's CRC-8: polynomial 0x31, starting at 0xFF, over each two data bytes (SHT4x datasheet 4.4;
// SDP3x 6.3.2). CRC(0xBE, 0xEF) is 0x92.
inline uint8_t sensirionCrc(const uint8_t* data, size_t count) {
  uint8_t crc = 0xff;
  for (size_t i = 0; i < count; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++) crc = crc & 0x80 ? uint8_t((crc << 1) ^ 0x31) : uint8_t(crc << 1);
  }
  return crc;
}
// A Sensirion reply of `words` two-byte words, each followed by its CRC: true if every CRC checks, with the
// words in `out`.
inline bool sensirionWords(const uint8_t* reply, size_t words, uint16_t* out) {
  for (size_t i = 0; i < words; i++) {
    const uint8_t* w = reply + 3 * i;
    if (sensirionCrc(w, 2) != w[2]) return false;
    out[i] = uint16_t(w[0] << 8 | w[1]);
  }
  return true;
}

// TE MS5525DSO: the 4-bit CRC of its eight PROM words, kept in the low 4 bits of the last. The routine is
// TE's for the MS5611 (AN520, which the MS5525DSO's datasheet points to; PX4's MS5525DSO driver does the
// same): the eighth word's low byte cleared, the 16 bytes high byte first, polynomial 0x3000 on the top bits.
inline uint8_t msPromCrc(const uint16_t prom[8]) {
  uint16_t remainder = 0;
  for (int i = 0; i < 16; i++) {
    uint16_t word = i / 2 == 7 ? uint16_t(prom[7] & 0xff00) : prom[i / 2];
    remainder ^= i % 2 ? (word & 0x00ff) : (word >> 8);
    for (int bit = 0; bit < 8; bit++)
      remainder = remainder & 0x8000 ? uint16_t((remainder << 1) ^ 0x3000) : uint16_t(remainder << 1);
  }
  return (remainder >> 12) & 0xf;
}
// A PROM that read as the part's, not as an empty bus: its CRC checks and its words are not all one value.
inline bool msPromGood(const uint16_t prom[8]) {
  bool same = true;
  for (int i = 1; i < 8; i++) same &= prom[i] == prom[0];
  return !same && msPromCrc(prom) == (prom[7] & 0xf);
}

}  // namespace podids
