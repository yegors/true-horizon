#pragma once
// A region of the terrain store in one file, as web/refresh/region.py cuts it: the showcase page's terrain
// (WebPanel.cpp, handed over by the page) and the flights' in CI (tests/Flights.cpp, which has no SD card's
// store there). Needs the panel's Terrain.h first. The file's layout and its decoder are TerrainRegion.h's,
// which the G1000 NXi simulator (sim-nxi) reads the same region with: this is the panel's side of it.
#include <math.h>
#include <string.h>
#include "TerrainRegion.h"

// The layout is web/refresh/region.py's. Each level covers a box of chunks; beyond it, a
// level is built from the one above, so the outside view never ends at the box's edge, it only
// grows coarser.
namespace region {
static_assert(levels == terrain::levels, "TerrainRegion.h and Terrain.h agree on the levels");
bool impact = false;  // The simulator met the region's ground.

void fetch(terrain::Chunk* c) {
  const Level& l = level[c->level];
  long r = c->row - l.row, col = c->col - l.col;
  if (r >= 0 && col >= 0 && r < l.rows && col < l.cols) {
    int32_t i = l.index[r * l.cols + col];
    if (i >= 0) memcpy(c->heights, chunks + size_t(i) * 65536, 65536 * sizeof(int16_t));
    terrain::settle(c, i >= 0);
    return;
  }
  bool land = false;
  for (int y = 0; y < 256; y++)
    for (int x = 0; x < 256; x++) {
      int16_t h = at(c->level, c->row * 256 + y, c->col * 256 + x);
      c->heights[y * 256 + x] = h;
      land |= h != 1;
    }
  terrain::settle(c, land);
}
// No region: the flat grid, no runways or obstacles, and nothing kept of the last one. The bench
// changes regions; every chunk the cache holds is let go, so none of the old region is drawn.
void clear() {
  terrain::fetch = nullptr;
  terrain::runways = nullptr;
  terrain::runwayCount = 0;
  delete __atomic_exchange_n(&terrain::obstacleSet, nullptr, __ATOMIC_ACQ_REL);
  for (terrain::Chunk& c : terrain::cache) {
    c.level = -1;
    c.state = terrain::Empty;
  }
  for (terrain::Chunk*& c : terrain::lastChunk) c = nullptr;
  chunkCount = 0;
  impact = false;
}
// Reads the region the page copied into `blob` (TerrainRegion.h). False when it is not one.
bool open() {
  if (!decode()) return false;
  terrain::runways = reinterpret_cast<const terrain::Runway*>(runwayBytes);
  terrain::runwayCount = runwayCount;
  terrain::obstacleSet = new terrain::Obstacles{reinterpret_cast<const terrain::Obstacle*>(obstacleBytes), obstacleCount};
  terrain::base = base;
  terrain::fetch = fetch;
  return true;
}
}  // namespace region
