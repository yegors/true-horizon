#pragma once
// CRC-32 as zlib, PNG and Ethernet have it (reflected, polynomial 0xEDB88320): what tools/terrain.py and
// tools/voice_clips.py write with Python's zlib.crc32, checked here by the panel and the desktop alike.
// Pass the last result as `crc` to go on over more bytes. A table of 256 words, made at the first call.
#include <stddef.h>
#include <stdint.h>

inline uint32_t checksum32(const void* data, size_t bytes, uint32_t crc = 0) {
  static uint32_t table[256];
  static bool made = false;
  if (!made) {
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
    made = true;
  }
  const uint8_t* p = static_cast<const uint8_t*>(data);
  crc = ~crc;
  while (bytes--) crc = table[(crc ^ *p++) & 0xff] ^ (crc >> 8);
  return ~crc;
}
