// Desktop checks of the navigation database that tools/navdata.py generates: the firmware's own set,
// and a set for the card (tests/data/navdata, a small one built with --box) as the panel takes it.
// Build and run from the project root:
//   python -m ziglang c++ -std=c++17 -O1 -UNDEBUG -Wall -o .build/NavDataChecks.exe tests/NavDataChecks.cpp
//   ./.build/NavDataChecks.exe
#undef NDEBUG
#include "../firmware/panel/NavDataSet.h"

#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace navdata;

static bool identCharacter(char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }

// An ident in a field of `size` bytes: 1 to `limit` characters of A-Z0-9, then nothing but NUL.
static bool identOk(const char* field, unsigned size, unsigned limit) {
  unsigned length = 0;
  while (length < size && field[length]) {
    if (!identCharacter(field[length])) return false;
    ++length;
  }
  if (length == 0 || length > limit) return false;
  for (unsigned i = length; i < size; ++i)
    if (field[i]) return false;
  return true;
}

// Length of the name at `offset`, or 0 unless it starts a non-empty, terminated, printable name inside the pool.
static unsigned nameLength(const char* pool, size_t size, size_t offset) {
  if (offset >= size || (offset && pool[offset - 1])) return 0;
  size_t end = offset;
  while (end < size && pool[end]) {
    const char c = pool[end];
    if (c < ' ' || c > '~' || c == '"' || c == '\\' || c == '?') return 0;
    ++end;
  }
  return end < size ? unsigned(end - offset) : 0;
}

static bool dateOk(const char* text) {
  if (strlen(text) != 10) return false;
  for (unsigned i = 0; i < 10; ++i)
    if (i == 4 || i == 7 ? text[i] != '-' : text[i] < '0' || text[i] > '9') return false;
  return true;
}

static bool voiceKhz(unsigned khz) { return khz == 0 || (khz >= 18000 && khz < 37000); }  // 118.000 to 136.999 MHz.

static double decode(const uint8_t bytes[3], double span) {
  const uint32_t value = uint32_t(bytes[0]) | uint32_t(bytes[1]) << 8 | uint32_t(bytes[2]) << 16;
  return value / 16777215.0 * span - span / 2;
}

static const Airport* findAirport(const char* ident) {
  unsigned low = 0, high = airportCount;
  while (low < high) {
    const unsigned middle = low + (high - low) / 2;
    const Airport& airport = airports[airportsByIdent[middle]];
    const int order = strcmp(airport.ident, ident);
    if (order == 0) return &airport;
    if (order < 0) low = middle + 1; else high = middle;
  }
  return nullptr;
}

static const Navaid* findNavaid(const char* ident) {  // The first of those that share the ident.
  unsigned low = 0, high = navaidCount;
  while (low < high) {
    const unsigned middle = low + (high - low) / 2;
    if (strcmp(navaids[middle].ident, ident) < 0) low = middle + 1; else high = middle;
  }
  return low < navaidCount && strcmp(navaids[low].ident, ident) == 0 ? &navaids[low] : nullptr;
}

static const Fix* findFix(const char* ident) {
  char key[5] = {0, 0, 0, 0, 0};
  memcpy(key, ident, strlen(ident) < 5 ? strlen(ident) : 5);
  unsigned low = 0, high = fixCount;
  while (low < high) {
    const unsigned middle = low + (high - low) / 2;
    const int order = memcmp(fixes[middle].ident, key, 5);
    if (order == 0) return &fixes[middle];
    if (order < 0) low = middle + 1; else high = middle;
  }
  return nullptr;
}

static bool near(double value, double wanted, double tolerance) { return fabs(value - wanted) <= tolerance; }

static const Airport& airportNear(const char* ident, double latitude, double longitude) {
  const Airport* airport = findAirport(ident);
  assert(airport);
  assert(near(airport->latitude, latitude, 0.05) && near(airport->longitude, longitude, 0.05));
  return *airport;
}

// Every rule of a set, whichever is in use: sorted, indexed, in range. The names' pools are
// `airportNameBytes` and `navaidNameBytes` long.
static void checkSet(size_t airportNameBytes, size_t navaidNameBytes) {
  assert(airportCount > 0 && airportCount < 65536);
  assert(dateOk(airportsDate) && (fixCount ? dateOk(fixesCycle) : !*fixesCycle));
  assert(airportNameBytes >= 3 && airportNames[airportNameBytes - 2] == 0 && airportNames[airportNameBytes - 1] == 0);
  assert(!navaidCount || (navaidNameBytes >= 3 && navaidNameBytes <= 65536 && navaidNames[navaidNameBytes - 2] == 0));

  // Airports: sorted by latitude, then longitude, then ident.
  for (unsigned i = 0; i < airportCount; ++i) {
    const Airport& a = airports[i];
    assert(identOk(a.ident, sizeof(a.ident), 5));
    assert(a.latitude >= -90 && a.latitude <= 90 && a.longitude >= -180 && a.longitude <= 180);
    const unsigned length = nameLength(airportNames, airportNameBytes, a.name);
    assert(length >= 1 && length <= 27);
    assert(a.elevationFt == -32768 || (a.elevationFt > -1500 && a.elevationFt < 20000));
    assert(voiceKhz(a.commKhz) && voiceKhz(a.weatherKhz));
    assert((a.runway & 63) <= 36 && ((a.runway & 63) != 0 || a.runway == 0));
    assert((a.flags & 0xC0) == 0 && a.spare == 0);
    assert(!(a.flags & 32) || a.commKhz != 0);  // A tower has a frequency.
    if (i) {
      const Airport& b = airports[i - 1];
      assert(b.latitude <= a.latitude);
      if (b.latitude == a.latitude) {
        assert(b.longitude <= a.longitude);
        if (b.longitude == a.longitude) assert(strcmp(b.ident, a.ident) < 0);
      }
    }
  }

  // The ident index: a permutation, strictly ascending, so idents are unique too.
  std::vector<bool> seen(airportCount, false);
  for (unsigned i = 0; i < airportCount; ++i) {
    const unsigned index = airportsByIdent[i];
    assert(index < airportCount && !seen[index]);
    seen[index] = true;
    if (i) assert(strcmp(airports[airportsByIdent[i - 1]].ident, airports[index].ident) < 0);
  }

  // Navaids: sorted by ident, the same ident again by latitude.
  for (unsigned i = 0; i < navaidCount; ++i) {
    const Navaid& n = navaids[i];
    assert(identOk(n.ident, sizeof(n.ident), 4));
    assert(n.latitude >= -90 && n.latitude <= 90 && n.longitude >= -180 && n.longitude <= 180);
    const unsigned length = nameLength(navaidNames, navaidNameBytes, n.name);
    assert(length >= 1 && length <= 27);
    assert(n.kind <= 5 && n.spare[0] == 0 && n.spare[1] == 0);
    if (n.kind == 0) assert(n.frequency == 0 || (n.frequency >= 100 && n.frequency <= 2000));        // kHz.
    else assert(n.frequency == 0 || (n.frequency >= 10800 && n.frequency <= 13600));                 // MHz x 100.
    if (i) {
      const int order = strcmp(navaids[i - 1].ident, n.ident);
      assert(order <= 0);
      if (order == 0) assert(navaids[i - 1].latitude <= n.latitude);
    }
  }

  // Fixes: sorted by the five padded bytes and unique; the FAA's area reaches from American Samoa to the pole.
  for (unsigned i = 0; i < fixCount; ++i) {
    const Fix& f = fixes[i];
    assert(identOk(f.ident, sizeof(f.ident), 5));
    const double latitude = decode(f.latitude, 180), longitude = decode(f.longitude, 360);
    assert(latitude >= -15 && latitude <= 90 && longitude >= -180 && longitude <= 180);
    if (i) assert(memcmp(fixes[i - 1].ident, f.ident, 5) < 0);
  }
}

static std::vector<uint8_t> readFile(const char* path) {
  std::vector<uint8_t> bytes;
  if (FILE* f = fopen(path, "rb")) {
    uint8_t piece[4096];
    for (size_t n; (n = fread(piece, 1, sizeof(piece), f));) bytes.insert(bytes.end(), piece, piece + n);
    fclose(f);
  }
  return bytes;
}

static PackHeader headerOf(const char* region, const char* date, uint32_t crc) {
  PackHeader h{};
  memcpy(h.magic, "GNCNAVD", 8);
  h.version = 1, h.airports = 1, h.airportNameBytes = 4, h.bodyBytes = uint32_t(bodyBytesOf(h)), h.crc = crc;
  snprintf(h.region, sizeof(h.region), "%s", region);
  snprintf(h.airportsDate, sizeof(h.airportsDate), "%s", date);
  return h;
}

int main() {
  // The firmware's own set, as compiled.
  assert(sizeof(builtin::airports) == builtin::airportCount * 28 && sizeof(builtin::navaids) == builtin::navaidCount * 20);
  assert(sizeof(builtin::fixes) == builtin::fixCount * 11 && sizeof(builtin::airportsByIdent) == builtin::airportCount * 2);
  assert(builtin::fixCount > 0 && !strcmp(builtin::region, "North America"));
  assert(source == Firmware && airports == builtin::airports && airportCount == builtin::airportCount);
  checkSet(sizeof(builtin::airportNames), sizeof(builtin::navaidNames));

  // Spot checks through the indexes.
  const Airport& pearson = airportNear("CYYZ", 43.677, -79.631);
  assert(near(pearson.latitude, 43.677, 0.01) && near(pearson.longitude, -79.631, 0.01));
  assert(near(pearson.elevationFt, 569, 5));
  assert((pearson.flags & 3) == 2);                                    // Large.
  assert((pearson.flags & 32) && pearson.commKhz >= 18000 && pearson.commKhz < 37000);  // Tower.
  assert(pearson.runwayHundredsFt >= 110);
  assert((pearson.flags >> 2 & 3) == 1 && (pearson.flags & 16));       // Hard and lighted.
  assert((pearson.runway & 63) >= 1 && (pearson.runway & 63) <= 36);
  assert(strlen(airportNames + pearson.name) > 0);
  airportNear("KOSH", 43.984, -88.557);
  airportNear("KJFK", 40.640, -73.779);
  airportNear("PANC", 61.174, -149.998);
  airportNear("MMMX", 19.436, -99.072);
  assert(!findAirport("ZZZZZ") && !findAirport("") && !findAirport("CYY"));

  const Navaid* toronto = findNavaid("YYZ");
  assert(toronto && toronto->kind >= 1);
  assert(near(toronto->latitude, 43.66, 0.1) && near(toronto->longitude, -79.63, 0.1));
  assert(!findNavaid("ZZZZ"));

  const Fix* fix = findFix("AAALL");
  assert(fix);
  assert(near(decode(fix->latitude, 180), 42.120, 0.001) && near(decode(fix->longitude, 360), -71.142, 0.001));
  assert(!findFix("00000"));

  const size_t total = airportBytes + navaidBytes;
  assert(total == sizeof(builtin::airports) + sizeof(builtin::airportNames) + sizeof(builtin::airportsByIdent) +
                      sizeof(builtin::navaids) + sizeof(builtin::navaidNames) + sizeof(builtin::fixes));
  printf("NavData %s, fixes %s: %u airports, %u navaids, %u fixes; %zu bytes\n", airportsDate, fixesCycle, airportCount,
         navaidCount, fixCount, total);

  // A set for the card, as tools/navdata.py writes it and the panel takes it from its flash: aligned,
  // whole by its CRC, then in use in place of the firmware's.
  std::vector<uint8_t> file = readFile("tests/data/navdata/navdata.bin");
  assert(file.size() > sizeof(PackHeader));
  std::vector<uint32_t> aligned((file.size() + 3) / 4);
  uint8_t* pack = reinterpret_cast<uint8_t*>(aligned.data());
  memcpy(pack, file.data(), file.size());
  PackHeader h;
  memcpy(&h, pack, sizeof(h));
  assert(plausible(h) && check(pack, file.size()) && sizeof(h) + h.bodyBytes == file.size());
  assert(!use(pack + 1, file.size() - 1));  // Not aligned: refused, the firmware's still in use.
  assert(source == Firmware);
  // Any byte changed, the header's or the tables', fails the set; so does one missing at the end.
  for (size_t at : {size_t(9), size_t(40), sizeof(PackHeader) + 3, file.size() / 2, file.size() - 1}) {
    pack[at] ^= 0x10;
    assert(!check(pack, file.size()) && !use(pack, file.size()));
    pack[at] ^= 0x10;
  }
  assert(!check(pack, file.size() - 1));
  assert(source == Firmware && airportCount == builtin::airportCount);
  assert(use(pack, file.size()) && source == Installed);
  assert(!strcmp(region, "North America (part)") && airportCount == h.airports && fixCount == h.fixes && fixCount > 0);
  assert(!strcmp(airportsDate, builtin::airportsDate) && !strcmp(fixesCycle, builtin::fixesCycle));
  checkSet(h.airportNameBytes, h.navaidNameBytes);
  assert(airportBytes + navaidBytes == h.airportNameBytes + h.airports * 30 + h.navaidNameBytes + h.navaids * 20 + h.fixes * 11);
  // The same places as the firmware's, by the same idents, from the same files.
  for (const char* ident : {"CYYZ", "CYTZ", "KBOS"}) {
    const Airport* a = findAirport(ident);
    assert(a);
    const Airport* b = nullptr;
    for (unsigned i = 0; i < builtin::airportCount; i++)
      if (!strcmp(builtin::airports[i].ident, ident)) b = &builtin::airports[i];
    assert(b && !memcmp(a, b, offsetof(Airport, name)) && !strcmp(airportNames + a->name, builtin::airportNames + b->name));
  }
  assert(findFix("AAALL") && !findAirport("KJFK") && findNavaid("YYZ"));
  useBuiltin();
  assert(source == Firmware && airportCount == builtin::airportCount && !strcmp(region, builtin::region));

  // Which set from the card is installed: not the one in the flash already, not an older one of its
  // region, not one the firmware's own is newer than; a set of another region is, whatever its date.
  using navinstall::choose;
  PackHeader europe = headerOf("Europe", "2026-01-01", 1), na = headerOf("North America", "2099-01-01", 2);
  PackHeader naOld = headerOf("North America", "2001-01-01", 3), naOlder = headerOf("North America", "2000-01-01", 4);
  assert(choose(europe, nullptr) == navinstall::Waiting && choose(na, nullptr) == navinstall::Waiting);
  assert(choose(naOld, nullptr) == navinstall::Older);  // The firmware's North America is newer.
  assert(choose(europe, &europe) == navinstall::Same && choose(na, &europe) == navinstall::Waiting);
  assert(choose(europe, &na) == navinstall::Waiting);
  PackHeader europeOlder = headerOf("Europe", "2025-01-01", 5);
  assert(choose(europeOlder, &europe) == navinstall::Older && choose(europe, &europeOlder) == navinstall::Waiting);
  assert(choose(naOlder, &naOld) == navinstall::Older);
  PackHeader bad = europe;
  bad.version = 2;
  assert(choose(bad, nullptr) == navinstall::BadFile);
  assert(builtinNewer(naOld) && !builtinNewer(na) && !builtinNewer(europeOlder));
  printf("NavData for the card: %u airports, %u navaids, %u fixes of %s in %zu bytes, taken and refused as it should be\n",
         h.airports, h.navaids, h.fixes, h.region, file.size());
  return 0;
}
