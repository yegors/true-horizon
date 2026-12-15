// Desktop checks of the airspace store and of what is asked of it: Airspace.h alone, no panel.
// The requirements they prove are on docs/systems/navigation/airspace.md.
// A small store is written here, in the format tools/airspace.py writes, with boxes whose answers
// can be worked out by hand; the store the scenes use is read as well.
// Build and run from the project root:
//   python -m ziglang c++ -std=c++17 -O1 -UNDEBUG -Wall -o .build/AirspaceChecks.exe tests/AirspaceChecks.cpp
//   ./.build/AirspaceChecks.exe [made-store folder] [test store root]
#undef NDEBUG
#include <unistd.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "../firmware/panel/Airspace.h"

using namespace airspace;

static int failures = 0, checks = 0;
static void check(bool ok, const char* what) {
  checks++;
  if (ok) return;
  failures++;
  printf("FAIL %s\n", what);
}
static bool about(float value, float wanted, float within) {
  return fabsf(value - wanted) <= within;
}

// ---- A store made by hand -------------------------------------------------------------------
// Everything is in miles east and north of 49 N 123 W.
constexpr double originLatitude = 49, originLongitude = -123;
static const double milesPerDegreeEast = 60 * cos(originLatitude * 3.14159265358979 / 180);
static int32_t latitudeOf(double north) {
  return int32_t(lround((originLatitude + north / 60) * 1e6));
}
static int32_t longitudeOf(double east) {
  return int32_t(lround((originLongitude + east / milesPerDegreeEast) * 1e6));
}
struct Box {
  double west, south, east, north;
};
struct Made {
  std::vector<Record> records;
  std::string names;
  std::vector<int32_t> geometry;
  uint32_t vertices = 0, most = 0;
};
// The first box is the outline, the airspace on the left of the way round; any more are holes.
static uint32_t add(Made& m, uint8_t kind, uint8_t flags, int32_t floorFt, int32_t ceilingFt, const char* ident, const char* name,
                    std::initializer_list<Box> boxes) {
  Record r{};
  const Box& outer = *boxes.begin();
  r.south = latitudeOf(outer.south);
  r.north = latitudeOf(outer.north);
  r.west = longitudeOf(outer.west);
  r.east = longitudeOf(outer.east);
  r.labelLatitude = r.south / 2 + r.north / 2;
  r.labelLongitude = r.west / 2 + r.east / 2;
  r.geometry = uint32_t(m.geometry.size() * 4);
  r.names = uint32_t(m.names.size());
  r.floorFt = floorFt;
  r.ceilingFt = ceilingFt;
  r.kind = kind;
  r.flags = flags;
  bool hole = false;
  for (const Box& b : boxes) {
    const double x[4] = {b.west, b.east, b.east, b.west}, y[4] = {b.south, b.south, b.north, b.north};
    m.geometry.push_back(4);
    for (int i = 0; i < 4; i++) {
      int k = hole ? 3 - i : i;
      m.geometry.push_back(latitudeOf(y[k]));
      m.geometry.push_back(longitudeOf(x[k]));
    }
    r.vertices += 4;
    r.rings++;
    hole = true;
  }
  m.vertices += r.vertices;
  if (r.vertices > m.most) m.most = r.vertices;
  for (const char* word : {ident, name, "", ""}) m.names.append(word).push_back('\0');
  m.records.push_back(r);
  return uint32_t(m.records.size() - 1);
}
// As tools/airspace.py writes it: version 2, sealed with the checksum of its three parts. Version 1,
// as it was written before the seal, has none.
static std::vector<uint8_t> bytesOf(const Made& m, int version = 2, uint32_t effective = 20261029, uint32_t expires = 20261224) {
  uint32_t count = uint32_t(m.records.size()), namesAt = 64 + count * 52, namesBytes = uint32_t(m.names.size());
  uint32_t geometryAt = (namesAt + namesBytes + 4095) & ~4095u, geometryBytes = uint32_t(m.geometry.size() * 4);
  std::vector<uint8_t> out(geometryAt + geometryBytes, 0);
  memcpy(out.data(), "GNCA", 4);
  const uint16_t versionAndSize[2] = {uint16_t(version), 52};
  memcpy(out.data() + 4, versionAndSize, 4);
  const uint32_t h[9] = {count, namesAt, namesBytes, geometryAt, geometryBytes, effective, expires, m.vertices, m.most};
  memcpy(out.data() + 8, h, sizeof(h));
  memcpy(out.data() + 64, m.records.data(), count * 52);
  memcpy(out.data() + namesAt, m.names.data(), namesBytes);
  memcpy(out.data() + geometryAt, m.geometry.data(), geometryBytes);
  if (version >= 2) {
    uint32_t sum = checksum32(out.data(), 44);
    sum = checksum32(out.data() + 64, count * 52 + namesBytes, sum);
    sum = checksum32(out.data() + geometryAt, geometryBytes, sum);
    memcpy(out.data() + 44, &sum, 4);
  }
  return out;
}
// The seal of a file changed on purpose, put right: what is left wrong with it is what was changed.
static void reseal(std::vector<uint8_t>& bytes) {
  uint32_t w[5];
  memcpy(w, bytes.data() + 8, sizeof(w));
  uint32_t sum = checksum32(bytes.data(), 44);
  sum = checksum32(bytes.data() + 64, w[0] * 52 + w[2], sum);
  sum = checksum32(bytes.data() + w[3], w[4], sum);
  memcpy(bytes.data() + 44, &sum, 4);
}
static void write(const std::string& root, const std::vector<uint8_t>& bytes) {
  std::filesystem::create_directories(root + "/airspace");
  FILE* f = fopen((root + "/airspace/airspace.bin").c_str(), "wb");
  if (!f || fwrite(bytes.data(), 1, bytes.size(), f) != bytes.size()) {
    printf("FAIL could not write under %s\n", root.c_str());
    exit(2);
  }
  fclose(f);
}

int main(int argc, char** argv) {
  std::string folder = argc > 1 ? argv[1] : ".build/airspace-checks";
  const char* testRoot = argc > 2 ? argv[2] : "tests/data";

  // A control zone from the surface to 2,500 ft with its terminal area's shelf over and around
  // it, a second sector of that terminal area to the north, another city's beyond it, a
  // restricted area off to the east, an advisory area with a hole in it, and a zone whose
  // ceiling is given above the ground.
  Made m;
  uint32_t zone = add(m, ClassC, FloorAgl | ControlZone, 0, 2500, "", "Alpha", {{-2, 10, 2, 14}});
  uint32_t shelf = add(m, ClassC, TerminalArea, 2500, 6500, "", "Alpha", {{-6, 6, 6, 18}});
  uint32_t sector = add(m, ClassC, TerminalArea, 2500, 6500, "", "Alpha", {{-6, 18, 6, 24}});
  uint32_t other = add(m, ClassC, TerminalArea | PartTime, 2500, 6500, "", "Gamma", {{-6, 24, 6, 28}});  // Part time.
  uint32_t restricted = add(m, Restricted, FloorAgl, 0, 5000, "R-1", "R-1", {{8, 30, 12, 34}});
  uint32_t ring = add(m, Advisory, FloorAgl, 0, 3000, "CYA 1", "CYA 1", {{20, 0, 30, 10}, {23, 3, 27, 7}});
  uint32_t above = add(m, ClassD, FloorAgl | CeilingAgl, 0, 3000, "", "Beta", {{40, 0, 44, 4}});
  // Two parts of one restricted area side by side, and one with a number that only begins the same.
  uint32_t partA = add(m, Restricted, FloorAgl, 0, 5000, "R-2A", "R-2A", {{50, 0, 54, 4}});
  uint32_t partB = add(m, Restricted, FloorAgl, 0, 5000, "R-2B", "R-2B", {{54, 0, 58, 4}});
  uint32_t twenty = add(m, Restricted, FloorAgl, 0, 5000, "R-20", "R-20", {{58, 0, 62, 4}});
  std::vector<uint8_t> bytes = bytesOf(m);
  write(folder + "/made", bytes);
  const Store* loaded = load((folder + "/made").c_str());
  check(loaded != nullptr, "the store made here loads");
  if (!loaded) return 1;
  const Store& s = *loaded;
  check(s.count == 10 && s.effective == 20261029 && s.expires == 20261224 && s.vertices == m.vertices, "its header is read");
  check(s.sealed, "and it is sealed: its bytes gave the checksum in its header");

  // ---- What is refused ----------------------------------------------------------------------
  // Proves ASP-040.
  check(load((folder + "/none").c_str()) == nullptr, "no file is no store");
  {
    std::vector<uint8_t> cut(bytes.begin(), bytes.end() - 16);
    write(folder + "/cut", cut);
    check(load((folder + "/cut").c_str()) == nullptr, "a file cut short is refused");
    std::vector<uint8_t> magic = bytes;
    magic[0] = 'X';
    write(folder + "/magic", magic);
    check(load((folder + "/magic").c_str()) == nullptr, "another file's first bytes are refused");
    std::vector<uint8_t> offset = bytes;  // The second record's geometry, moved past the end.
    uint32_t far = uint32_t(m.geometry.size() * 4);
    memcpy(offset.data() + 64 + 52 + offsetof(Record, geometry), &far, 4);
    reseal(offset);  // Sealed again each time: it is the layout that is refused here, not the checksum.
    write(folder + "/offset", offset);
    check(load((folder + "/offset").c_str()) == nullptr, "geometry outside the file is refused");
    std::vector<uint8_t> count = bytes;  // A ring said to hold more points than there are.
    uint32_t geometryAt;
    memcpy(&geometryAt, count.data() + 8 + 12, 4);
    int32_t many = 60000;
    memcpy(count.data() + geometryAt, &many, 4);
    reseal(count);
    write(folder + "/count", count);
    check(load((folder + "/count").c_str()) == nullptr, "a ring longer than the file is refused");
    std::vector<uint8_t> order = bytes;  // The first record moved a degree north: out of order.
    Record first;
    memcpy(&first, order.data() + 64, 52);
    first.south += 1000000;
    first.north += 1000000;
    memcpy(order.data() + 64, &first, 52);
    reseal(order);
    write(folder + "/order", order);
    check(load((folder + "/order").c_str()) == nullptr, "records out of order are refused");
    std::vector<uint8_t> newer = bytes;  // A version this panel does not know.
    newer[4] = 3;
    write(folder + "/newer", newer);
    check(load((folder + "/newer").c_str()) == nullptr, "a version it does not know is refused");
    std::vector<uint8_t> outside = bytes;  // A point of the zone's outline, moved out of the zone's box.
    int32_t moved = latitudeOf(40);
    memcpy(outside.data() + geometryAt + 4, &moved, 4);
    reseal(outside);
    write(folder + "/outside", outside);
    check(load((folder + "/outside").c_str()) == nullptr, "a point outside its airspace's box is refused");
  }

  // ---- Damage, and the seal -----------------------------------------------------------------
  // Proves ASP-041, ASP-042.
  {
    uint32_t geometryAt;
    memcpy(&geometryAt, bytes.data() + 8 + 12, 4);
    // One corner of the zone moved a tenth of a mile inward: every offset and count still holds, the point
    // is still in its box, and nothing but the checksum can tell.
    std::vector<uint8_t> nudged = bytes;
    int32_t corner;
    memcpy(&corner, nudged.data() + geometryAt + 4, 4);
    corner += 1667;
    memcpy(nudged.data() + geometryAt + 4, &corner, 4);
    write(folder + "/nudged", nudged);
    check(load((folder + "/nudged").c_str()) == nullptr, "a sealed file with one point moved is refused");
    check(adopt(nudged.data(), nudged.size()) == nullptr, "and refused from memory, as the page and the phone hold it");
    std::vector<uint8_t> limit = bytes;  // The zone's ceiling, 2,500 ft made 2,756 ft: one bit.
    limit[64 + offsetof(Record, ceilingFt) + 1] ^= 1;
    write(folder + "/limit", limit);
    check(load((folder + "/limit").c_str()) == nullptr, "a sealed file with one limit changed is refused");
    std::vector<uint8_t> name = bytes;  // A letter of a name.
    uint32_t namesAt;
    memcpy(&namesAt, name.data() + 8 + 4, 4);
    name[namesAt + 2] ^= 0x20;
    write(folder + "/name", name);
    check(load((folder + "/name").c_str()) == nullptr, "a sealed file with one letter changed is refused");
    std::vector<uint8_t> sum = bytes;  // The checksum itself.
    sum[44] ^= 1;
    write(folder + "/sum", sum);
    check(load((folder + "/sum").c_str()) == nullptr, "a sealed file whose checksum is wrong is refused");
    std::vector<uint8_t> dated = bytes;  // The day it runs out, a year on: still a date, and after its first day.
    uint32_t runsOut;
    memcpy(&runsOut, dated.data() + 8 + 6 * 4, 4);
    runsOut += 10000;
    memcpy(dated.data() + 8 + 6 * 4, &runsOut, 4);
    write(folder + "/dated", dated);
    check(load((folder + "/dated").c_str()) == nullptr, "a sealed file whose last day is changed is refused");
    check(adopt(dated.data(), dated.size()) == nullptr, "and refused from memory");
    const Store* whole = adopt(bytes.data(), bytes.size());
    check(whole && whole->sealed && whole->count == s.count, "the same file is read whole from memory");
    check(adopt(bytes.data(), bytes.size() - 16) == nullptr, "and refused from memory when cut short");
    // A file from before the seal is read, and says it is not sealed: the same moved point is then believed,
    // which is what the seal is for.
    std::vector<uint8_t> old = bytesOf(m, 1);
    write(folder + "/old", old);
    const Store* unsealed = load((folder + "/old").c_str());
    check(unsealed && !unsealed->sealed && unsealed->count == s.count, "a version 1 file is read, and is not sealed");
    memcpy(old.data() + geometryAt + 4, &corner, 4);
    write(folder + "/old-nudged", old);
    unsealed = load((folder + "/old-nudged").c_str());
    check(unsealed && !unsealed->sealed, "and one with a point moved is read too: without a seal nothing can tell");
  }

  // ---- Its dates ----------------------------------------------------------------------------
  // Proves ASP-043.
  {
    check(!expired(s, 20261223), "the day before its cycle ends it is not expired");
    check(expired(s, 20261224) && expired(s, 20270301), "on the day the next cycle begins it is, and after");
    check(!expired(s, 0), "without the date nothing is called expired");
    write(folder + "/open", bytesOf(m, 2, 20261029, 0));
    const Store* open = load((folder + "/open").c_str());
    check(open && !expired(*open, 20991231), "a store that gives no last day is read, and is never called expired");
    write(folder + "/undated", bytesOf(m, 2, 0, 0));
    check(load((folder + "/undated").c_str()) == nullptr, "a store with no first day is refused");
    write(folder + "/misdated", bytesOf(m, 2, 20261340, 20261224));
    check(load((folder + "/misdated").c_str()) == nullptr, "a first day that is no date is refused");
    write(folder + "/backward", bytesOf(m, 2, 20261029, 20261001));
    check(load((folder + "/backward").c_str()) == nullptr, "a last day before the first is refused");
  }

  // ---- Inside, and how far from the edge ----------------------------------------------------
  // Proves ASP-048, ASP-020.
  auto inside = [&](uint32_t record, double east, double north) {
    return contains(s, s.records[record], latitudeOf(north), longitudeOf(east));
  };
  check(inside(zone, 0, 12) && !inside(zone, 3, 12) && !inside(zone, 0, 9.5), "a point is in the zone, or is not");
  check(inside(ring, 21, 5) && inside(ring, 25, 8.5), "a point is in the ring");
  check(!inside(ring, 25, 5), "a point in the hole is not in the ring");
  check(!inside(ring, 31, 5) && !inside(ring, 25, -1), "a point outside the ring is not in it");
  check(about(edgeNm(s, s.records[zone], latitudeOf(12), longitudeOf(0)), 2, .05f), "the middle of the zone is 2 NM from its edge");
  check(about(edgeNm(s, s.records[ring], latitudeOf(5), longitudeOf(25)), 2, .05f), "the middle of the hole is 2 NM from the ring");
  {
    bool sawZone = false, sawShelf = false, sawFar = false;
    within(s, latitudeOf(11), longitudeOf(-1), latitudeOf(13), longitudeOf(1), [&](uint32_t i, const Record&) {
      sawZone |= i == zone;
      sawShelf |= i == shelf;
      sawFar |= i == restricted || i == above || i == ring;
    });
    check(sawZone && sawShelf && !sawFar, "a box over the zone finds it and its shelf, and nothing far away");
  }
  {
    char words[64];
    spoken(s, s.records[zone], words, sizeof(words));
    check(!strcmp(words, "Alpha Class C"), "the zone is spoken of by name and class");
    spoken(s, s.records[restricted], words, sizeof(words));
    check(!strcmp(words, "Restricted area R-1"), "the restricted area is spoken of by its number");
  }

  // The nearest way out, with its bearing: from a mile inside the restricted area's east side, east.
  {
    float bearing = NAN;
    float nm = edgeNm(s, s.records[restricted], latitudeOf(32), longitudeOf(11), bearing);
    check(about(nm, 1, .05f) && about(bearing, 90, 2), "a mile inside its east side, the nearest edge is a mile east");
    nm = edgeNm(s, s.records[restricted], latitudeOf(30.5), longitudeOf(10), bearing);
    check(about(nm, .5f, .05f) && about(bearing, 180, 2), "half a mile inside its south side, half a mile south");
  }
  // Where the aircraft is: in what takes a call or is to be kept out of, between its limits.
  {
    Occupied none;
    Occupied in = occupied(s, latitudeOf(12), longitudeOf(0), 1000, 0, none);
    check(in.count == 1 && in.has(zone), "at 1,000 ft over the zone's middle: in the zone, under its shelf");
    in = occupied(s, latitudeOf(12), longitudeOf(0), 3000, 0, none);
    check(in.count == 1 && in.has(shelf), "at 3,000 ft there: in the shelf, over the zone");
    in = occupied(s, latitudeOf(12), longitudeOf(0), 7000, 0, none);
    check(in.count == 0, "at 7,000 ft: in neither");
    in = occupied(s, latitudeOf(5), longitudeOf(21), 1000, 0, none);
    check(in.count == 0, "in an advisory area: in nothing that is told of");
    // 60 ft over the zone's top: out of it, unless it was in it a moment ago.
    in = occupied(s, latitudeOf(12), longitudeOf(0), 2560, 0, none);
    check(!in.has(zone), "60 ft over the zone's ceiling is out of it");
    Occupied was;
    was.count = 1;
    was.record[0] = zone;
    in = occupied(s, latitudeOf(12), longitudeOf(0), 2560, 0, was);
    check(in.has(zone), "but still in it for one that was in it: it is not left and gone into with each bump");
    check(was.holds(s, shelf) && !was.holds(s, other), "one in the zone holds its own shelf, and not another city's");
  }
  // The sectors of one airspace are one airspace.
  check(related(s, zone, shelf) && related(s, shelf, sector) && !related(s, shelf, other), "a zone, its shelf and its sector are one; another city's is not");
  check(related(s, partA, partB) && !related(s, partA, twenty) && !related(s, partA, restricted), "R-2A and R-2B are one; R-20 and R-1 are others");
  check(matters(ClassB) && matters(ClassC) && matters(ClassD) && matters(Restricted) && matters(Prohibited) && matters(Danger) &&
            !matters(Advisory) && !matters(Warning) && !matters(Alert) && !matters(Moa),
        "what is told of: what takes a clearance, and what is to be kept out of");

  // ---- Where a path is over one -------------------------------------------------------------
  // Proves ASP-012.
  Path north(originLatitude, originLongitude, 0, 40);
  Passage overZone, overShelf, overSector, overOther, p;
  check(passage(s, zone, north, overZone) && overZone.count == 1 && about(overZone.from[0], 10, .03f) && about(overZone.to[0], 14, .03f),
        "north from the origin is over the zone from 10 to 14 NM");
  check(passage(s, shelf, north, overShelf) && overShelf.count == 1 && about(overShelf.from[0], 6, .03f) && about(overShelf.to[0], 18, .03f),
        "and over its shelf from 6 to 18 NM");
  check(passage(s, sector, north, overSector) && passage(s, other, north, overOther), "and over both of the areas beyond");
  check(!passage(s, restricted, north, p) && !passage(s, ring, north, p), "and never over what lies to the east");
  check(overZone.over(12) && !overZone.over(9) && !overZone.over(15), "a passage knows which miles it covers");
  {
    Path fromInside(originLatitude + 12.0 / 60, originLongitude, 0, 10);
    check(passage(s, zone, fromInside, p) && p.count == 1 && p.from[0] == 0 && about(p.to[0], 2, .03f), "a path that starts inside is over it from the start");
    Path short5(originLatitude, originLongitude, 0, 5);
    check(!passage(s, zone, short5, p), "a path that stops short is not over it");
    Path away(originLatitude, originLongitude, 180, 40);
    check(!passage(s, zone, away, p), "a path the other way is not over it");
    Path east(originLatitude + 5.0 / 60, originLongitude + 18 / milesPerDegreeEast, 90, 14);
    check(passage(s, ring, east, p) && p.count == 2 && about(p.from[0], 2, .05f) && about(p.to[0], 5, .05f) && about(p.from[1], 9, .05f) &&
              about(p.to[1], 12, .05f),
          "a path across the ring's hole is over the ring twice");
    Path slant(originLatitude, originLongitude, 30, 40);  // In through the shelf's south side, out through its east.
    check(passage(s, shelf, slant, p) && p.count == 1 && about(p.from[0], 6.928f, .06f) && about(p.to[0], 12, .06f), "a slanting path meets the shelf where it should");
  }

  // ---- Going into one -----------------------------------------------------------------------
  auto sea = [](float) { return 0.f; };
  auto level = [](float feet) { return [feet](float) { return feet; }; };
  {
    Entry e = entering(s, overZone, 40, level(2000), sea);
    check(e.found && e.how == Across && about(e.nm, 10, .03f) && e.ceilingFt == 2500, "level at 2,000 ft: into the zone at its edge");
    e = entering(s, overShelf, 40, level(2000), sea);
    check(!e.found, "level at 2,000 ft: under the shelf, and never in it");
    e = entering(s, overShelf, 40, level(7000), sea);
    check(!e.found, "level at 7,000 ft: over the shelf, and never in it");
    e = entering(s, overZone, 40, level(3000), sea);
    check(!e.found, "level at 3,000 ft: over the zone, and never in it");
    e = entering(s, overShelf, 40, level(3000), sea);
    check(e.found && e.how == Across && about(e.nm, 6, .03f) && e.floorFt == 2500, "level at 3,000 ft: into the shelf at its edge");
    // Climbing 150 ft a mile from 1,000 ft: under the shelf's edge at 1,900 ft, through its floor at 10 NM.
    e = entering(s, overShelf, 40, [](float nm) { return 1000 + 150 * nm; }, sea);
    check(e.found && e.how == ClimbingInto && about(e.nm, 10, .1f) && about(e.atFt, 2500, 20), "climbing: through the shelf's floor from below");
    // Under the shelf already and 50 ft below its floor, climbing: with the margin one already told of
    // is given, the aircraft is not taken to be in it, and its floor is still found ahead. Without this
    // the telling was taken back in the last hundred feet of every climb into a shelf.
    {
      Path under(originLatitude + 8.0 / 60, originLongitude, 0, 20);
      Passage q;
      check(passage(s, shelf, under, q) && q.from[0] == 0, "a path that starts under the shelf is over it from the start");
      Entry nearly = entering(s, q, 20, [](float nm) { return 2450 + 150 * nm; }, sea, 100);
      check(nearly.found && nearly.how == ClimbingInto && about(nearly.nm, .33f, .06f), "50 ft under its floor and climbing: its floor is still ahead");
      nearly = entering(s, q, 20, level(2450), sea, 100);
      check(!nearly.found, "50 ft under its floor and level: never in it");
      nearly = entering(s, q, 20, level(2550), sea, 100);
      check(!nearly.found, "50 ft over its floor: in it now, with nothing ahead to enter");
    }
    // Descending 200 ft a mile from 8,000 ft: over the shelf's edge at 6,800 ft, through its top at 7.5 NM.
    e = entering(s, overShelf, 40, [](float nm) { return 8000 - 200 * nm; }, sea);
    check(e.found && e.how == DescendingInto && about(e.nm, 7.5f, .1f) && about(e.atFt, 6500, 25), "descending: through the shelf's top from above");
    // A climb that tops out under the floor never goes in.
    e = entering(s, overShelf, 40, [](float nm) { return fminf(2300, 1000 + 150 * nm); }, sea);
    check(!e.found, "a climb that levels under the floor stays under");
    e = entering(s, overZone, 5, level(2000), sea);
    check(!e.found, "nothing past the horizon is entered");
    Path fromInside(originLatitude + 12.0 / 60, originLongitude, 0, 10);
    passage(s, zone, fromInside, p);
    e = entering(s, p, 10, level(2000), sea);
    check(!e.found, "a path that starts in the zone does not enter it");
    // Under the zone's ceiling by 100 ft with a margin of 100 ft more: still in; over it by 200 ft: not.
    e = entering(s, overZone, 40, level(2590), sea, 100);
    check(e.found, "a margin widens what is already spoken of");
    e = entering(s, overZone, 40, level(2700), sea, 100);
    check(!e.found, "but not without end");
  }
  {
    // The zone whose ceiling is 3,000 ft above the ground: at 3,500 ft, in it over ground at
    // 1,000 ft and above it over the sea.
    Path east(originLatitude + 2.0 / 60, originLongitude + 36 / milesPerDegreeEast, 90, 10);
    check(passage(s, above, east, p) && about(p.from[0], 4, .05f), "the path meets the zone with a ceiling above ground");
    // Proves part of ASP-046.
    Entry e = entering(s, p, 10, level(3500), [](float) { return 1000.f; });
    check(e.found && e.ceilingFt == 4000, "over ground at 1,000 ft its ceiling is 4,000 ft, and 3,500 ft is in it");
    e = entering(s, p, 10, level(3500), sea);
    check(!e.found, "over the sea its ceiling is 3,000 ft, and 3,500 ft is over it");
  }

  // ---- Which one is spoken of ---------------------------------------------------------------
  // Proves ASP-010, ASP-013.
  {
    const Passage ahead[4] = {overOther, overSector, overShelf, overZone};
    Watch quiet;
    Entry e = firstEntry(s, ahead, 4, 40, level(2000), sea, quiet);
    check(e.found && e.record == zone && about(e.nm, 10, .03f), "at 2,000 ft the zone is the first entered, the shelves passed under");
    e = firstEntry(s, ahead, 4, 40, level(3000), sea, quiet);
    check(e.found && e.record == shelf && about(e.nm, 6, .03f), "at 3,000 ft the shelf is, and its next sector is not spoken of");
    e = firstEntry(s, ahead, 4, 5, level(3000), sea, quiet);
    check(!e.found, "with five miles of horizon nothing is");
    e = firstEntry(s, ahead, 4, 40, level(7000), sea, quiet);
    check(!e.found, "at 7,000 ft nothing is");
    // From inside the shelf: its own next sector is no news, another city's area is.
    Path fromShelf(originLatitude + 8.0 / 60, originLongitude, 0, 30);
    Passage inside4[4];
    unsigned count = 0;
    for (uint32_t i : {shelf, sector, other, zone})
      if (passage(s, i, fromShelf, inside4[count])) count++;
    check(count == 4, "from inside the shelf all four are ahead");
    // Proves ASP-047.
    // That area is part time: the store does not know the hour, so it is told of like any other.
    e = firstEntry(s, inside4, count, 30, level(3000), sea, quiet);
    check(e.found && e.record == other && about(e.nm, 16, .05f) && (s.records[other].flags & PartTime),
          "a sector change is passed over for the next city's area, part time though it is");
    // An advisory area is drawn, and never spoken of.
    Path east(originLatitude + 5.0 / 60, originLongitude + 18 / milesPerDegreeEast, 90, 14);
    passage(s, ring, east, p);
    check(entering(s, p, 14, level(1000), sea).found, "the path does go into the advisory area");
    e = firstEntry(s, &p, 1, 14, level(1000), sea, quiet);
    check(!e.found, "and nothing is said of it");
    // A restricted area is.
    Path toRestricted(originLatitude + 20.0 / 60, originLongitude + 10 / milesPerDegreeEast, 0, 20);
    check(passage(s, restricted, toRestricted, p), "the path meets the restricted area");
    e = firstEntry(s, &p, 1, 20, level(4000), sea, quiet);
    check(e.found && e.record == restricted && about(e.nm, 10, .05f), "a restricted area ahead is spoken of");
    e = firstEntry(s, &p, 1, 20, level(5500), sea, quiet);
    check(!e.found, "and not from over its top");
  }

  // ---- When it is said, and taken back ------------------------------------------------------
  // Proves ASP-014.
  // Proves part of ASP-015.
  Occupied nowhere;
  auto entryOf = [](uint32_t record, float nm = 10) {
    Entry e;
    e.found = true;
    e.record = record;
    e.nm = nm;
    return e;
  };
  const Entry none;
  {
    Entry found = entryOf(zone);
    Watch h;
    h.step(s, 1000, .1f, found, 300, &nowhere, false);
    check(!h.on, "a new one is not said at once");
    h.step(s, 2000, .1f, found, 300, &nowhere, false);
    check(!h.on, "nor after a second");
    h.step(s, 2600, .1f, found, 300, &nowhere, false);
    check(h.on && h.entry.record == zone && h.stage == Ahead, "but after a second and a half");
    h.step(s, 3000, .1f, none, 0, &nowhere, false);
    h.step(s, 5500, .1f, none, 0, &nowhere, false);
    check(h.on, "gone for two seconds, it is still said");
    // Gone for three it was taken back, until 15 December 2026. Now it stays until it has been on screen
    // for 20 s: one told for a few seconds was read by no one (the road test).
    h.step(s, 6200, .1f, none, 0, &nowhere, false);
    check(h.on, "gone for three, it is still told: not yet on screen 20 s");
    // The steps to here were sparse, and time on screen is counted by the step: 15 s of it by 21 s.
    for (uint32_t t = 6300; t <= 21000; t += 100) h.step(s, t, .1f, none, 0, &nowhere, false);
    check(h.on && h.shownMs < 16000, "and with 15 s on screen");
    for (uint32_t t = 21100; t <= 27000; t += 100) h.step(s, t, .1f, none, 0, &nowhere, false);
    check(!h.on, "on screen for 20 s, and gone from the path: taken back");
    for (int i = 0; i < 10; i++) h.step(s, 27100 + 100 * i, .1f, none, 0, &nowhere, false);
    check(h.fade == 0, "and has faded out");
    // Proves ASP-050.
    // Under an alert, or on a page that does not show it, it waits for its time on screen, but not past a
    // minute from when it was told.
    Watch hidden;
    hidden.step(s, 0, .1f, found, 300, &nowhere, true);
    for (uint32_t t = 100; t <= 40000; t += 100) hidden.step(s, t, .1f, none, 0, &nowhere, false, 1500, false);
    check(hidden.on && hidden.shownMs < 200, "not on screen, it waits past 20 s");
    for (uint32_t t = 40100; t <= 50000; t += 100) hidden.step(s, t, .1f, none, 0, &nowhere, false, 1500, true);
    check(hidden.on, "shown for 10 s of its 20, it is still told");
    for (uint32_t t = 50100; t <= 60200; t += 100) hidden.step(s, t, .1f, none, 0, &nowhere, false, 1500, false);
    check(!hidden.on, "a minute after it was told it is taken back, read or not");
    // Proves ASP-051.
    // Put away by the pilot: gone at once, and not told of ahead again, even within the minute; another is.
    Watch away;
    away.step(s, 0, .1f, found, 300, &nowhere, true);
    away.dismiss(s, 2000);
    check(!away.on, "put away, it is not told");
    for (uint32_t t = 2100; t <= 30000; t += 100) away.step(s, t, .1f, found, t < 15000 ? 300 : 40, &nowhere, false);
    check(!away.on, "nor told again while the path still goes into it, close or not");
    Watch awayOther = away;
    for (uint32_t t = 30100; t <= 32000; t += 100) awayOther.step(s, t, .1f, entryOf(other), 300, &nowhere, false);
    check(awayOther.on && awayOther.entry.record == other, "another airspace is told as ever");
    for (uint32_t t = 30100; t <= 183000; t += 100) away.step(s, t, .1f, found, 300, &nowhere, false);
    check(away.on && away.entry.record == zone, "three minutes after it was put away it is told again");
    // One that flickers never gets said.
    Watch flicker;
    for (uint32_t t = 0; t < 10000; t += 500) flicker.step(s, t, .5f, (t / 500) % 3 == 2 ? none : found, 300, &nowhere, false);
    check(!flicker.on, "one that keeps going away is never said");
    // A climb the director is not flying has to hold longer: the caller's dwell.
    Watch slow;
    slow.step(s, 0, .1f, found, 300, &nowhere, false, 4000);
    slow.step(s, 3000, .1f, found, 300, &nowhere, false, 4000);
    check(!slow.on, "with a 4 s dwell it is not said after 3");
    slow.step(s, 4100, .1f, found, 300, &nowhere, false, 4000);
    check(slow.on, "but is after 4");
    // What the pilot just changed is answered at once, both ways.
    Watch asked;
    asked.step(s, 100, .1f, found, 300, &nowhere, true);
    check(asked.on, "what the pilot just asked for is answered at once");
    asked.step(s, 200, .1f, none, 0, &nowhere, true);
    check(!asked.on, "and taken back at once");
    // Another takes over after its own dwell, shorter than the first.
    Entry next = entryOf(other);
    Watch two;
    two.step(s, 0, .1f, found, 300, &nowhere, true);
    two.step(s, 100, .1f, next, 300, &nowhere, false);
    check(two.on && two.entry.record == zone, "another does not take over at once");
    two.step(s, 1200, .1f, next, 300, &nowhere, false);
    check(two.on && two.entry.record == other, "but does after a second");
  }
  // Proves ASP-013.
  {
    // The path swings from the shelf to its next sector: the same airspace, told on without a pause.
    Watch w;
    w.step(s, 0, .1f, entryOf(shelf, 6), 300, &nowhere, true);
    w.step(s, 100, .1f, entryOf(sector, 8), 280, &nowhere, false);
    check(w.on && w.entry.record == sector && about(w.entry.nm, 8, .01f), "a sector of what is told of is told on, with its own distance");
  }
  // Proves ASP-016.
  {
    // Told, then the path swings off it and it is taken back. Swung back on ten seconds later, it is not
    // told again: that is the repeating. After a minute it is.
    Entry found = entryOf(zone);
    Watch w;
    // Taken back once it has been on screen 20 s (after 3 s off the path, until 15 December 2026): at 13 s it
    // went, and the times below are as they were.
    w.step(s, 0, .1f, found, 300, &nowhere, true);
    w.shownMs = 10000;  // As if told 10 s before this began.
    for (uint32_t t = 100; t <= 12900; t += 100) w.step(s, t, .1f, none, 0, &nowhere, false);
    check(!w.on, "told, and taken back");
    for (uint32_t t = 13000; t <= 30000; t += 100) w.step(s, t, .1f, found, 300, &nowhere, false);
    check(!w.on, "ahead again a moment later, and for seventeen seconds more: not told again");
    Watch sectorAgain = w;
    for (uint32_t t = 30100; t <= 40000; t += 100) sectorAgain.step(s, t, .1f, entryOf(shelf), 300, &nowhere, false);
    check(!sectorAgain.on, "nor is another sector of it");
    Watch another = w;
    for (uint32_t t = 30100; t <= 32000; t += 100) another.step(s, t, .1f, entryOf(other), 300, &nowhere, false);
    check(another.on && another.entry.record == other, "another airspace is, after its moment");
    Watch near = w;
    for (uint32_t t = 30100; t <= 32000; t += 100) near.step(s, t, .1f, found, 55, &nowhere, false);
    check(near.on && near.stage == Close, "within the minute it is told whatever was told before");
    Watch chosen = w;
    chosen.step(s, 30100, .1f, found, 300, &nowhere, true);
    check(chosen.on, "and when the pilot has just asked the director for something else");
    for (uint32_t t = 30100; t <= 75000; t += 100) w.step(s, t, .1f, found, 300, &nowhere, false);
    check(w.on, "a minute after it was taken back it is told again");
  }
  // Proves ASP-017.
  {
    Entry found = entryOf(zone);
    Watch w;
    w.step(s, 0, .1f, found, 200, &nowhere, true);
    check(w.on && w.stage == Ahead && about(w.seconds, 200, .1f), "200 s away: ahead");
    w.step(s, 100, .1f, found, 61, &nowhere, false);
    check(w.stage == Ahead, "61 s away: ahead still");
    w.step(s, 200, .1f, found, 59, &nowhere, false);
    check(w.stage == Close, "59 s away: close");
    w.step(s, 300, .1f, found, 70, &nowhere, false);
    check(w.stage == Close, "70 s away again, as the speed wanders: close still");
    w.step(s, 400, .1f, found, 80, &nowhere, false);
    check(w.stage == Ahead, "80 s away: ahead again");
  }
  // Proves ASP-018, ASP-019.
  {
    Occupied inZone, inRestricted, inA, inB;
    inZone.count = inRestricted.count = inA.count = inB.count = 1;
    inZone.record[0] = zone;
    inRestricted.record[0] = restricted;
    inA.record[0] = partA;
    inB.record[0] = partB;
    // Told of ahead, then gone into: said as being in it until that has been on screen for 20 s (six
    // seconds, until 15 December 2026: gone before it was read on the road).
    Watch w;
    w.step(s, 0, .1f, entryOf(zone, 1), 30, &nowhere, true);
    check(w.on && w.stage == Close, "the zone is close ahead");
    w.step(s, 1000, .1f, none, 0, &inZone, false);
    check(w.on && w.stage == In && w.entry.record == zone, "gone into: told as being in it");
    for (uint32_t t = 1100; t <= 20500; t += 100) w.step(s, t, .1f, none, 0, &inZone, false);
    check(w.on && w.stage == In, "for nineteen seconds and a half, still");
    for (uint32_t t = 20600; t <= 21200; t += 100) w.step(s, t, .1f, none, 0, &inZone, false);
    check(!w.on, "after twenty it is taken back, though the aircraft is still in it");
    for (uint32_t t = 21300; t <= 34000; t += 100) w.step(s, t, .1f, none, 0, &inZone, false);
    check(!w.on, "and is not told again while it stays in");
    // Left, and met again two minutes on from another side: not news. After three minutes it is.
    for (uint32_t t = 34100; t <= 141000; t += 100) w.step(s, t, .1f, t > 114000 ? entryOf(shelf) : none, 300, &nowhere, false);
    check(!w.on, "another sector of it, ahead two minutes after it was gone into, is not told of");
    for (uint32_t t = 141100; t <= 204000; t += 100) w.step(s, t, .1f, entryOf(shelf), 300, &nowhere, false);
    check(w.on && w.entry.record == shelf, "three minutes after, it is");
    // Proves ASP-051.
    // Put away ahead, it is not said as it is gone into either. An area to keep out of, put away while in
    // it, stays away until it is left, however long; gone into again, it is told at once.
    Watch put;
    put.step(s, 0, .1f, entryOf(zone, 1), 300, &nowhere, true);
    put.dismiss(s, 1000);
    put.step(s, 1100, .1f, none, 0, &nowhere, false);
    for (uint32_t t = 2000; t <= 8000; t += 500) put.step(s, t, .5f, none, 0, &inZone, false);
    check(!put.on, "put away ahead, it is not said when gone into");
    Watch hush;
    hush.step(s, 0, .1f, none, 0, &inRestricted, false);
    check(hush.on && hush.stage == In, "in a restricted area: told");
    hush.dismiss(s, 1000);
    bool stayed = true;
    for (uint32_t t = 1500; t <= 240000; t += 500) hush.step(s, t, .5f, none, 0, &inRestricted, false), stayed &= !hush.on;
    check(stayed, "put away while in it, it stays away for as long as the aircraft is in it");
    hush.step(s, 240500, .5f, none, 0, &nowhere, false);
    hush.step(s, 241000, .5f, none, 0, &inRestricted, false);
    check(hush.on && hush.stage == In && hush.entry.record == restricted, "left and gone into again, it is told at once");
    // Left before its 20 s: taken back as it is left.
    Watch left;
    left.step(s, 0, .1f, none, 0, &nowhere, false);
    left.step(s, 1000, .1f, none, 0, &inZone, false);
    check(left.on && left.stage == In, "gone into");
    left.step(s, 3000, .1f, none, 0, &nowhere, false);
    check(!left.on, "left after two seconds: no longer told as being in it");
    // What is ahead waits for the few seconds of what was just gone into, unless it is almost here.
    Watch next;
    next.step(s, 0, .1f, none, 0, &nowhere, false);
    next.step(s, 1000, .1f, entryOf(other), 60, &inZone, false);
    next.step(s, 4000, .1f, entryOf(other), 57, &inZone, false);
    check(next.on && next.stage == In && next.entry.record == zone, "another airspace a minute ahead waits while the one gone into is told");
    // Until it has been on screen 20 s, or what is ahead is within 20 s (six seconds, until 15 December 2026).
    for (uint32_t t = 4100; t <= 19000; t += 100) next.step(s, t, .1f, entryOf(other), 57 - (t - 4000) * .001f, &inZone, false);
    check(next.on && next.stage == In && next.entry.record == zone, "for fifteen seconds on screen");
    for (uint32_t t = 19100; t <= 24500; t += 100) next.step(s, t, .1f, entryOf(other), 57 - (t - 4000) * .001f, &inZone, false);
    check(next.on && next.stage == Close && next.entry.record == other, "and follows it at once, with no gap");
    Watch soon;
    soon.step(s, 0, .1f, none, 0, &nowhere, false);
    soon.step(s, 1000, .1f, entryOf(other), 19, &inZone, false);
    soon.step(s, 2600, .1f, entryOf(other), 18, &inZone, false);
    check(soon.on && soon.stage == Close && soon.entry.record == other, "one 20 s ahead takes the place after its moment");
    // At the first look the aircraft is where it started: a start inside a zone is not an entry.
    Watch parked;
    parked.step(s, 0, .1f, none, 0, &inZone, false);
    parked.step(s, 2000, .1f, none, 0, &inZone, false);
    check(!parked.on, "a flight that starts in a zone has not gone into it");
    // In somewhere to keep out of: told at once, even at the first look, and for as long as it lasts.
    Watch kept;
    kept.step(s, 0, .1f, none, 0, &inRestricted, false);
    check(kept.on && kept.stage == In && kept.entry.record == restricted, "in a restricted area at the first look: told at once");
    for (uint32_t t = 100; t <= 120000; t += 500) kept.step(s, t, .5f, none, 0, &inRestricted, false);
    check(kept.on && kept.stage == In, "and still told two minutes on");
    // The path ahead goes into the zone meanwhile: the restricted area the aircraft is in keeps the place.
    kept.step(s, 121000, .1f, entryOf(zone), 300, &inRestricted, false);
    kept.step(s, 124000, .1f, entryOf(zone), 300, &inRestricted, false);
    check(kept.on && kept.stage == In && kept.entry.record == restricted, "what is ahead does not take its place");
    // The fix lost: the aircraft is where it last was, and is still told so.
    kept.step(s, 125000, .1f, none, 0, nullptr, false);
    check(kept.on && kept.stage == In, "with the position lost it is still told");
    kept.step(s, 126000, .1f, none, 0, &nowhere, false);
    check(!kept.on, "out of it, it is taken back at once");
    // Into the zone while in the restricted area, then out of the area: the zone is owed its telling.
    Occupied inBoth;
    inBoth.count = 2;
    inBoth.record[0] = zone;
    inBoth.record[1] = restricted;
    Watch owed;
    owed.step(s, 0, .1f, none, 0, &inRestricted, false);
    owed.step(s, 1000, .1f, none, 0, &inBoth, false);
    check(owed.on && owed.stage == In && owed.entry.record == restricted, "into a zone while in a restricted area: the area keeps the place");
    owed.step(s, 2000, .1f, none, 0, &inZone, false);
    check(owed.on && owed.stage == In && owed.entry.record == zone, "out of the area and still in the zone: the zone is told");
    Watch straight;
    straight.step(s, 0, .1f, none, 0, &inRestricted, false);
    straight.step(s, 1000, .1f, none, 0, &inZone, false);
    check(straight.on && straight.stage == In && straight.entry.record == zone, "from the area straight into a zone: the zone is told");
    Watch gone;
    gone.step(s, 0, .1f, none, 0, &inRestricted, false);
    gone.step(s, 1000, .1f, none, 0, &inBoth, false);
    gone.step(s, 2000, .1f, none, 0, &inRestricted, false);
    gone.step(s, 3000, .1f, none, 0, &nowhere, false);
    check(!gone.on, "a zone gone into and left again while in the area is not told on leaving the area");
    // From one part of a restricted area into the next: the same telling, not a new one.
    Watch parts;
    parts.step(s, 0, .1f, none, 0, &nowhere, false);
    parts.step(s, 1000, .1f, none, 0, &inA, false);
    check(parts.on && parts.entry.record == partA && parts.enteredAt == 1000, "into R-2A: told");
    parts.step(s, 9000, .1f, none, 0, &inB, false);
    check(parts.on && parts.stage == In && parts.entry.record == partB && parts.enteredAt == 1000, "on into R-2B: the same telling, of the part it is in");
  }

  // ---- The store the scenes use -------------------------------------------------------------
  if (const Store* t = load(testRoot)) {
    check(t->count > 20 && t->effective > 20250000 && t->expires > t->effective, "the scenes' store loads, with its dates");
    check(t->sealed, "and is sealed");
    int32_t latitude = 49216000, longitude = -122710000;  // Pitt Meadows aerodrome.
    bool zoneThere = false;
    within(*t, latitude, longitude, latitude, longitude, [&](uint32_t, const Record& r) {
      if (!contains(*t, r, latitude, longitude) || !fromSurface(r)) return;
      zoneThere |= !strcmp(words(*t, r, Name), "Pitt Meadows") && controlled(r.kind) && !(r.flags & CeilingAgl) && r.ceilingFt == 2500;
    });
    check(zoneThere, "Pitt Meadows' zone is over its aerodrome, surface to 2,500 ft above sea level");
    uint32_t seattle = 0;
    within(*t, 47449000, -122309000, 47449000, -122309000, [&](uint32_t, const Record& r) {
      if (r.kind == ClassB && contains(*t, r, 47449000, -122309000) && fromSurface(r)) seattle++;
    });
    check(seattle == 1, "Seattle-Tacoma is in one Class B surface area");
    // Proves ASP-013.
    // Tacoma Narrows' zone and McChord's are both Class D "Tacoma", and abut: two airspaces. The Seattle
    // Class B's areas are one.
    uint32_t narrows = t->count, mcchord = t->count, areaA = t->count, areaD = t->count;
    for (uint32_t i = 0; i < t->count; i++) {
      const Record& r = t->records[i];
      const char *ident = words(*t, r, Ident), *sector = words(*t, r, Detail);
      if (r.kind == ClassD && !strcmp(ident, "TIW")) narrows = i;
      if (r.kind == ClassD && !strcmp(ident, "TCM") && fromSurface(r)) mcchord = i;
      if (r.kind == ClassB && !strcmp(sector, "Area A")) areaA = i;
      if (r.kind == ClassB && !strcmp(sector, "Area D")) areaD = i;
    }
    check(narrows < t->count && mcchord < t->count && !strcmp(words(*t, t->records[narrows], Name), words(*t, t->records[mcchord], Name)),
          "Tacoma Narrows' zone and McChord's have one name");
    check(!related(*t, narrows, mcchord) && !related(*t, mcchord, narrows), "and are two airspaces");
    check(areaA < t->count && areaD < t->count && related(*t, areaA, areaD), "two areas of the Seattle Class B are one");
  } else
    check(false, "the scenes' store loads");

  printf("%d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
