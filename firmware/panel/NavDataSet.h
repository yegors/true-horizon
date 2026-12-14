#pragma once
// The airports, navaids and fixes in use: the firmware's own (NavData.h, North America), or a set
// built for the card (tools/navdata.py --card) that the panel installed into its own flash
// (NavDataInstall.h). Chosen once at power-up, before anything reads it, and never changed while
// the panel runs: the glide, the map, the terrain alerting and direct-to hold places in it by their
// number in its tables, and another set's numbers are other places.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "NavData.h"

namespace navdata {
inline const Airport* airports = builtin::airports;
inline const char* airportNames = builtin::airportNames;
inline const uint16_t* airportsByIdent = builtin::airportsByIdent;
inline const Navaid* navaids = builtin::navaids;
inline const char* navaidNames = builtin::navaidNames;
inline const Fix* fixes = builtin::fixes;
inline unsigned airportCount = builtin::airportCount, navaidCount = builtin::navaidCount, fixCount = builtin::fixCount;
inline const char* airportsDate = builtin::airportsDate;
inline const char* fixesCycle = builtin::fixesCycle;  // "" for a set without fixes.
inline const char* region = builtin::region;
// The tables' bytes, for Settings: the names, the tables and the index.
inline uint32_t airportBytes = sizeof(builtin::airports) + sizeof(builtin::airportNames) + sizeof(builtin::airportsByIdent);
inline uint32_t navaidBytes = sizeof(builtin::navaids) + sizeof(builtin::navaidNames) + sizeof(builtin::fixes);
enum Source : uint8_t { Firmware, Installed };
inline Source source = Firmware;

// The card's file, navdata/navdata.bin (tools/navdata.py): this header, then the tables.
struct PackHeader {
  char magic[8];  // "GNCNAVD\0"
  uint32_t version, airports, navaids, fixes, airportNameBytes, navaidNameBytes;
  char airportsDate[12], fixesCycle[12], region[24];
  uint32_t bodyBytes, spare[2], crc;  // The CRC-32 of the header before it and of the body.
};
static_assert(sizeof(PackHeader) == 96, "the card's header");
// The most a set may hold: a world set is 2.7 MB. The flash keeps 3 MB for it (partitions.csv).
constexpr uint32_t mostPackBytes = 0x2F0000;

inline uint32_t crc32(uint32_t crc, const void* data, size_t size) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  crc = ~crc;
  while (size--) {
    crc ^= *p++;
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
  }
  return ~crc;
}
inline size_t roundUp4(size_t n) {
  return (n + 3) & ~size_t(3);
}
// The bytes the body of a set with these counts takes, as tools/navdata.py lays it out.
inline size_t bodyBytesOf(const PackHeader& h) {
  return roundUp4(h.airportNameBytes) + size_t(h.airports) * sizeof(Airport) + roundUp4(size_t(h.airports) * 2) +
         roundUp4(h.navaidNameBytes) + size_t(h.navaids) * sizeof(Navaid) + size_t(h.fixes) * sizeof(Fix);
}
// A header that could start a set: its magic, version, counts and sizes, and its text terminated.
// Says nothing of the body, whose CRC `check` takes.
inline bool plausible(const PackHeader& h) {
  return !memcmp(h.magic, "GNCNAVD", 8) && h.version == 1 && h.airports && h.airports < 65536 && h.navaids < 65536 &&
         h.fixes < 1000000 && h.airportNameBytes >= 2 && h.airportNameBytes < (1u << 24) && h.navaidNameBytes <= 65536 &&
         h.bodyBytes == bodyBytesOf(h) && sizeof(PackHeader) + h.bodyBytes <= mostPackBytes &&
         memchr(h.airportsDate, 0, sizeof(h.airportsDate)) && memchr(h.fixesCycle, 0, sizeof(h.fixesCycle)) &&
         memchr(h.region, 0, sizeof(h.region)) && h.region[0];
}
// A whole set, `size` bytes from `data`: plausible, and every byte as its CRC says.
inline bool check(const uint8_t* data, size_t size) {
  if (size < sizeof(PackHeader)) return false;
  PackHeader h;
  memcpy(&h, data, sizeof(h));
  if (!plausible(h) || size < sizeof(PackHeader) + h.bodyBytes) return false;
  uint32_t crc = crc32(0, data, offsetof(PackHeader, crc));
  crc = crc32(crc, data + sizeof(PackHeader), h.bodyBytes);
  return crc == h.crc;
}
// Makes the set at `data` (4-byte aligned, and kept for as long as the panel runs) the one in use.
// False, and the set in use unchanged, when it is not a whole set; `check` it first.
inline bool use(const uint8_t* data, size_t size) {
  if ((uintptr_t(data) & 3) || !check(data, size)) return false;
  const PackHeader& h = *reinterpret_cast<const PackHeader*>(data);
  const uint8_t* at = data + sizeof(PackHeader);
  airportNames = reinterpret_cast<const char*>(at);
  at += roundUp4(h.airportNameBytes);
  airports = reinterpret_cast<const Airport*>(at);
  at += size_t(h.airports) * sizeof(Airport);
  airportsByIdent = reinterpret_cast<const uint16_t*>(at);
  at += roundUp4(size_t(h.airports) * 2);
  navaidNames = reinterpret_cast<const char*>(at);
  at += roundUp4(h.navaidNameBytes);
  navaids = reinterpret_cast<const Navaid*>(at);
  at += size_t(h.navaids) * sizeof(Navaid);
  fixes = reinterpret_cast<const Fix*>(at);
  airportCount = h.airports, navaidCount = h.navaids, fixCount = h.fixes;
  airportsDate = h.airportsDate, fixesCycle = h.fixesCycle, region = h.region;
  airportBytes = uint32_t(h.airportNameBytes + size_t(h.airports) * (sizeof(Airport) + 2));
  navaidBytes = uint32_t(h.navaidNameBytes + size_t(h.navaids) * sizeof(Navaid) + size_t(h.fixes) * sizeof(Fix));
  source = Installed;
  return true;
}
// Back to the firmware's own set (for the desktop checks, which try both).
inline void useBuiltin() {
  airports = builtin::airports, airportNames = builtin::airportNames, airportsByIdent = builtin::airportsByIdent;
  navaids = builtin::navaids, navaidNames = builtin::navaidNames, fixes = builtin::fixes;
  airportCount = builtin::airportCount, navaidCount = builtin::navaidCount, fixCount = builtin::fixCount;
  airportsDate = builtin::airportsDate, fixesCycle = builtin::fixesCycle, region = builtin::region;
  airportBytes = sizeof(builtin::airports) + sizeof(builtin::airportNames) + sizeof(builtin::airportsByIdent);
  navaidBytes = sizeof(builtin::navaids) + sizeof(builtin::navaidNames) + sizeof(builtin::fixes);
  source = Firmware;
}
// Whether the installed set should give way to the firmware's: the same region, and the firmware's
// newer (a firmware update brings its own set up to date; an older card set should not hide it).
inline bool builtinNewer(const PackHeader& installed) {
  return !strcmp(installed.region, builtin::region) && strcmp(builtin::airportsDate, installed.airportsDate) > 0;
}
}  // namespace navdata

// What became of the card's set at this start (NavDataInstall.h), for Settings -> Nav data and the
// page shown while it installs.
namespace navinstall {
enum Phase : uint8_t {
  Unread,      // The card has not been read yet.
  NoCard,      // No card, or it did not mount.
  NoFile,      // No navdata/navdata.bin on the card.
  BadFile,     // One that is not a whole set: it failed its checks.
  Same,        // The set installed already.
  Older,       // Older than the set in use, of the same region: not installed.
  Waiting,     // To be installed once airspeed or GPS shows the panel stopped.
  Late,        // The ground was not seen in the first minutes: installs at the next start.
  Installing,  // Being written into the panel's flash.
  Restarting,  // Written and read back: the panel restarts to use it.
  Failed,      // The flash would not take it, or installs of it ended the panel twice; the set in use is unchanged.
};
inline volatile Phase phase = Unread;
inline navdata::PackHeader cardSet{};               // The card's file's header, once read.
inline volatile uint32_t written = 0, toWrite = 0;  // Progress, in bytes.
inline bool installedBad = false;       // The installed set failed its checks at power-up: the firmware's is in use.
inline bool installedShadowed = false;  // The installed set is older than the firmware's own: the firmware's is in use.
// While the page shows it: the flight display gives way to it.
inline bool showing() {
  return phase == Installing || phase == Restarting;
}
// Which set from the card to install, if any: the header of the card's set, and of the set installed
// in the flash (nullptr when there is none). Neither the set in use nor an older one of its region is
// written again.
inline Phase choose(const navdata::PackHeader& onCard, const navdata::PackHeader* installed) {
  if (!navdata::plausible(onCard)) return BadFile;
  if (installed && installed->crc == onCard.crc && installed->bodyBytes == onCard.bodyBytes) return Same;
  if (navdata::builtinNewer(onCard)) return Older;
  if (installed && !strcmp(installed->region, onCard.region) && strcmp(onCard.airportsDate, installed->airportsDate) < 0)
    return Older;
  return Waiting;
}
}  // namespace navinstall
