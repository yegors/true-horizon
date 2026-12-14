#pragma once
// A region cut from the terrain store (web/refresh/region.py), read from memory. The browser
// pages have no SD card: the page hands over one region, and every program that flies over it
// reads its ground here, so the True Horizon page (WebPanel.cpp) and the G1000 NXi simulator
// (sim-nxi/core/SimCore.cpp) fly the same FlightModel over the same ground.
//
// Layout, little-endian (region.py):
//     "GNCW" u32 version 1, u32 levels
//     per level: i32 firstRow, firstCol, rows, cols          (chunk units)
//     per level: rows*cols i32, the chunk's index, or -1 where the store has none (water)
//     u32 chunks, then each chunk: 256*256 i16, less the planar prediction
//     u32 runways, 32-byte runways; u32 obstacles, 12-byte obstacles
// Each height is in metres, rounded to even; the low bit is set over water. Level k samples every
// 3 * 2^k arc-seconds. Outside a level's box, its samples are built from the level above.
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace region {
constexpr int levels = 8;
constexpr float base = 3;  // Arc-seconds between level 0 samples.
struct Level {
  int32_t row = 0, col = 0, rows = 0, cols = 0;
  const int32_t* index = nullptr;
};
inline Level level[levels];
inline int16_t* chunks = nullptr;
inline uint32_t chunkCount = 0;
inline uint8_t* blob = nullptr;
inline size_t blobSize = 0;
// Where the runways and obstacles start in the blob, and how many, once decoded.
inline const uint8_t* runwayBytes = nullptr;
inline uint32_t runwayCount = 0;
inline const uint8_t* obstacleBytes = nullptr;
inline uint32_t obstacleCount = 0;

inline float metres(int16_t v) {
  return float(v & ~1);
}
inline int16_t at(int k, long row, long col) {
  const Level& l = level[k];
  long r = (row >> 8) - l.row, c = (col >> 8) - l.col;
  if (r >= 0 && c >= 0 && r < l.rows && c < l.cols) {
    int32_t i = l.index[r * l.cols + c];
    return i < 0 ? int16_t(1) : chunks[size_t(i) * 65536 + (row & 255) * 256 + (col & 255)];
  }
  if (k + 1 >= levels) return 1;
  // Between the samples of the level above, as the renderer joins its windows.
  long r2 = row >> 1, c2 = col >> 1;
  int16_t a = at(k + 1, r2, c2);
  if (!(row & 1) && !(col & 1)) return a;
  float sum = metres(a), n = 1;
  if (row & 1) sum += metres(at(k + 1, r2 + 1, c2)), n++;
  if (col & 1) sum += metres(at(k + 1, r2, c2 + 1)), n++;
  if ((row & 1) && (col & 1)) sum += metres(at(k + 1, r2 + 1, c2 + 1)), n++;
  int16_t mean = int16_t(lroundf(sum / n / 2) * 2);
  return int16_t(mean | (a & 1));
}
// Metres above the geoid at a point, between level 0's samples.
inline float height(double latitude, double longitude) {
  double per = 3600 / base, r = (90 - latitude) * per, c = (longitude + 180) * per;
  long i = long(floor(r)), j = long(floor(c));
  float fr = float(r - i), fc = float(c - j);
  float top = metres(at(0, i, j)) * (1 - fc) + metres(at(0, i, j + 1)) * fc;
  float bottom = metres(at(0, i + 1, j)) * (1 - fc) + metres(at(0, i + 1, j + 1)) * fc;
  return top * (1 - fr) + bottom * fr;
}
// Reads the region in `blob`, undoing the chunks' prediction in place. False when it is not one.
inline bool decode() {
  const uint8_t* p = blob;
  auto u32 = [&](size_t at) {
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
  };
  chunkCount = 0;
  if (!p || blobSize < 12 + 16 * levels || memcmp(p, "GNCW", 4) || u32(4) != 1 || u32(8) != levels) return false;
  size_t at = 12;
  for (Level& l : level) {
    memcpy(&l.row, p + at, 16);
    at += 16;
  }
  for (Level& l : level) {
    l.index = reinterpret_cast<const int32_t*>(p + at);
    at += size_t(l.rows) * l.cols * 4;
  }
  uint32_t count = u32(at);
  at += 4;
  chunks = reinterpret_cast<int16_t*>(blob + at);
  at += size_t(count) * 65536 * 2;
  if (at + 8 > blobSize) return false;
  for (uint32_t k = 0; k < count; k++) {
    int16_t* h = chunks + size_t(k) * 65536;
    for (int y = 0; y < 256; y++)
      for (int x = 0; x < 256; x++) {
        int32_t pred = y == 0   ? (x ? h[x - 1] : 0)
                       : x == 0 ? h[(y - 1) * 256]
                                : h[y * 256 + x - 1] + h[(y - 1) * 256 + x] - h[(y - 1) * 256 + x - 1];
        h[y * 256 + x] = int16_t(h[y * 256 + x] + pred);
      }
  }
  runwayCount = u32(at);
  at += 4;
  runwayBytes = p + at;
  at += size_t(runwayCount) * 32;
  obstacleCount = u32(at);
  at += 4;
  obstacleBytes = p + at;
  chunkCount = count;
  return true;
}
}  // namespace region
