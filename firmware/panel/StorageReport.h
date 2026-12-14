#pragma once
// What is on the card, for Settings, Storage. The card's task (TerrainCard.h) goes through the card's
// folders once it is mounted, and again each time the group is opened, and leaves the account here.
// Directory entries carry each file's size, so the whole card is a few dozen sector reads.
#include <stdint.h>

namespace storage {
// The card's folders, each a set of data replaced whole: terrain/, approach/, airspace/, LOGS/,
// navdata/ (airports, navaids, fixes and runways), obstacles/ and aircraft/ (profiles, AircraftProfiles.h);
// anything else is Other.
enum Part { Terrain, ApproachPack, Airspace, Recordings, NavFolder, ObstacleFolder, AircraftFolder, Other, parts };
struct Report {
  bool card = false;      // A card is mounted.
  bool measured = false;  // Its folders have been gone through.
  uint64_t totalBytes = 0, freeBytes = 0;
  uint64_t bytes[parts] = {};
  uint32_t files[parts] = {};
  // The terrain store's account of itself (terrain/info.txt), and the two tables read with it.
  bool terrain = false;
  float baseArcsec = 0;
  int levels = 0;
  unsigned tiles = 0;
  char built[16] = "";
  unsigned obstacles = 0, runways = 0;
  uint32_t obstacleBytes = 0, runwayBytes = 0;  // Their files, obstacles/obstacles.bin and navdata/runways.bin.
  bool tablesInTerrain[2] = {};  // Obstacles, runways: in terrain/, as on cards of before 12 December 2026.
  char obstaclesDate[12] = "";   // The FAA file's currency date (obstacles/info.txt); "" when not given.
  // The approach pack's (approach/approaches.bin).
  unsigned approachAirports = 0;
  char faaCycle[8] = "", capEdition[8] = "", approachBuilt[16] = "";
};
inline Report report;                  // Written whole by the card's task.
inline volatile bool refresh = false;  // The group was opened: go through the folders again.
inline unsigned voicePhrases = 0;      // The phrases the voice has (VoiceClips.h), where the build carries it.
inline uint32_t voiceBytes = 0;        // Their samples, a byte each.

// "16.1 GB", "412 MB", "88 KB": decimal, as a card's capacity is sold.
inline const char* sizeWords(uint64_t bytes, char* out, unsigned room) {
  double b = double(bytes);
  if (b >= 99.5e9) snprintf(out, room, "%.0f GB", b / 1e9);
  else if (b >= .995e9) snprintf(out, room, "%.1f GB", b / 1e9);
  else if (b >= 9.95e6) snprintf(out, room, "%.0f MB", b / 1e6);
  else if (b >= .995e6) snprintf(out, room, "%.1f MB", b / 1e6);
  else snprintf(out, room, "%.0f KB", b / 1e3);
  return out;
}
}  // namespace storage
