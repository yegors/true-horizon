#pragma once
// Airspace: the store tools/airspace.py writes, <root>/airspace/airspace.bin, and what is asked of it.
// No drawing here and nothing of the panel's: the desktop checks use it as it is.
//
// The whole file is held in memory (PSRAM on the panel), read once by the card's task when the card
// is mounted: 1.3 MB for North America, less than the obstacle table beside it. So nothing here
// reads the card, and a question is a walk over memory.
//
//   header, 64 bytes: "GNCA", u16 version, u16 record size 52, u32 count, u32 names offset,
//     u32 names bytes, u32 geometry offset, u32 geometry bytes, u32 effective yyyymmdd,
//     u32 expires yyyymmdd, u32 vertices in all, u32 most vertices in one, u32 checksum, 16 zero bytes
//     Version 2 is sealed: the checksum is the CRC-32 (Crc32.h) of the header's first 44 bytes (all
//     of it before the checksum: the counts, the offsets and the dates), the records, the names and the
//     geometry, in that order, and a file whose bytes do not give it is refused whole. Version 1,
//     written before the seal, has no checksum: it is read, and the store says it is not sealed.
//   records, sorted by the whole degree of their south edge, then by their west edge
//   names: four strings for each record, each ended by a zero: its ident on the map, its name, a
//     detail (the unit and sector, what goes on in it, or who controls it), and its times of use
//   geometry: each record's rings, a u32 count and then that many (latitude, longitude) in millionths
//     of a degree. A point is inside when a line from it crosses the rings an odd number of times, so
//     a ring inside another is a hole. Rings are turned with the airspace on their left.
//
// Limits are feet above sea level unless a flag says above ground or a flight level. The data is
// the published boundaries only: no NOTAMs, no temporary restrictions, no hours of activity.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "Crc32.h"

namespace airspace {
enum Kind : uint8_t { ClassB, ClassC, ClassD, Restricted, Prohibited, Danger, Warning, Alert, Advisory, Moa, kindCount };
enum Flag : uint8_t {
  FloorAgl = 1,
  CeilingAgl = 2,
  NoCeiling = 4,
  PartTime = 8,
  ControlZone = 16,
  TerminalArea = 32,
  FloorLevel = 64,  // The floor is a flight level, given in feet.
  CeilingLevel = 128,
};
enum Words : uint8_t { Ident, Name, Detail, Times };
struct Record {
  int32_t south, west, north, east;  // Millionths of a degree.
  int32_t labelLatitude, labelLongitude;  // A point well inside it.
  uint32_t geometry, names;  // Offsets into the store's geometry and names.
  int32_t floorFt, ceilingFt;
  uint16_t vertices, rings;
  uint16_t khz;  // Its frequency above 100 MHz, in kHz. 0: none given.
  uint8_t kind, flags;
  char airport[4];  // The ICAO ident of its airport, when it has one: not ended by a zero.
};
static_assert(sizeof(Record) == 52, "A record of airspace.bin");

struct Store {
  const Record* records = nullptr;
  const char* names = nullptr;
  const int32_t* geometry = nullptr;
  uint32_t count = 0, namesBytes = 0, geometryWords = 0;
  uint32_t effective = 0, expires = 0;  // yyyymmdd.
  uint32_t vertices = 0;
  bool sealed = false;  // Its bytes gave the checksum its header carries. False for a version 1 file, which has none.
  int32_t tallest = 0;  // The most latitude any one of them spans.
  uint32_t rowStart[182];  // For each degree from 90 S, the first record whose south edge is in it or north of it.
};
// The store in use. Null without one. Published by the card's task; one loaded before is left
// where it is, as whoever is drawing may still be reading it.
const Store* current = nullptr;
inline const Store* store() {
  return __atomic_load_n(&current, __ATOMIC_ACQUIRE);
}
// Where the store in use came from, whole: the card's file, or bytes a host holds in memory. The
// phone link sends it on to the paired phone from here (PhoneLink.h). `bytes` is written last.
struct Image {
  const char* path = nullptr;  // Kept with the store, in the memory it was given.
  const uint8_t* memory = nullptr;
  uint32_t bytes = 0;
};
inline Image image;
inline int rowOf(int32_t latitude) {
  int row = (latitude >= 0 ? latitude / 1000000 : -((999999 - latitude) / 1000000)) + 90;  // Rounded down.
  return row < 0 ? 0 : row > 180 ? 180 : row;
}

// One of a record's four strings.
inline const char* words(const Store& s, const Record& r, Words which) {
  const char* p = s.names + r.names;
  for (int i = 0; i < int(which); i++) p += strlen(p) + 1;
  return p;
}
inline bool controlled(uint8_t kind) {
  return kind <= ClassD;
}
// Somewhere to stay out of, whatever the radio says.
inline bool keepOut(uint8_t kind) {
  return kind == Restricted || kind == Prohibited || kind == Danger;
}
inline const char* kindName(uint8_t kind) {
  static const char* const names[] = {"CLASS B", "CLASS C", "CLASS D", "RESTRICTED", "PROHIBITED",
                                      "DANGER", "WARNING", "ALERT", "ADVISORY", "MOA"};
  return kind < kindCount ? names[kind] : "";
}
// As it is said in a sentence: "Vancouver Class C", "Restricted area R-6714A".
inline void spoken(const Store& s, const Record& r, char* out, size_t size) {
  static const char* const area[] = {"", "", "", "Restricted area", "Prohibited area", "Danger area", "Warning area",
                                     "Alert area", "Advisory area", "MOA"};
  if (controlled(r.kind))
    snprintf(out, size, "%s Class %c", words(s, r, Name), "BCD"[r.kind]);
  else
    snprintf(out, size, "%s %s", r.kind < kindCount ? area[r.kind] : "", words(s, r, Ident));
}

// ---- Loading --------------------------------------------------------------------------------
constexpr size_t sealedHead = 44;  // The header's bytes the checksum covers: all before the checksum itself.
// `sum`, when given, is carried on over the bytes read (Crc32.h).
inline size_t readAll(FILE* f, void* to, size_t n, void (*between)(), uint32_t* sum = nullptr) {
  int fd = fileno(f);
  size_t got = 0;
  while (got < n) {
    size_t want = n - got < 16384 ? n - got : 16384;
    long r = long(::read(fd, static_cast<char*>(to) + got, unsigned(want)));
    if (r <= 0) break;
    if (sum) *sum = checksum32(static_cast<char*>(to) + got, size_t(r), *sum);
    got += size_t(r);
    if (between) between();
  }
  return got;
}
inline bool calendarDay(uint32_t yyyymmdd) {
  uint32_t year = yyyymmdd / 10000, month = yyyymmdd / 100 % 100, day = yyyymmdd % 100;
  return year >= 2000 && year < 2200 && month >= 1 && month <= 12 && day >= 1 && day <= 31;
}
// A file's first 64 bytes, checked against themselves: nothing after them is read before this holds.
struct Header {
  uint32_t count = 0, namesAt = 0, namesBytes = 0, geometryAt = 0, geometryBytes = 0, effective = 0, expires = 0, vertices = 0, sum = 0;
  uint8_t version = 0;
  uint64_t recordBytes() const { return uint64_t(count) * sizeof(Record); }
  uint64_t fileBytes() const { return uint64_t(geometryAt) + geometryBytes; }
};
inline bool readHeader(const uint8_t* head, Header& h) {
  if (memcmp(head, "GNCA", 4) || (head[4] != 1 && head[4] != 2) || head[5] || head[6] != sizeof(Record) || head[7]) return false;
  uint32_t w[10];
  memcpy(w, head + 8, sizeof(w));
  h.version = head[4];
  h.count = w[0];
  h.namesAt = w[1];
  h.namesBytes = w[2];
  h.geometryAt = w[3];
  h.geometryBytes = w[4];
  h.effective = w[5];
  h.expires = w[6];
  h.vertices = w[7];
  h.sum = w[9];
  // A cycle's first day, and its last when that is known: a store with no date cannot be said to be in date.
  if (!calendarDay(h.effective) || (h.expires && (!calendarDay(h.expires) || h.expires <= h.effective))) return false;
  return h.count > 0 && h.count < 200000 && h.namesBytes < (8u << 20) && h.geometryBytes < (32u << 20) && !(h.geometryBytes & 3) &&
         h.namesAt == 64 + h.recordBytes() && h.geometryAt >= h.namesAt + uint64_t(h.namesBytes);
}
// Every offset and count in the file is checked before anything is believed: a file cut short or
// from some other program is refused whole. What is drawn later trusts the store.
inline bool sound(Store& s) {
  if (s.geometryWords == 0 || s.namesBytes == 0 || s.names[s.namesBytes - 1] != 0) return false;
  uint32_t vertices = 0;
  int row = 0;
  s.tallest = 0;
  for (int i = 0; i <= 181; i++) s.rowStart[i] = s.count;
  for (uint32_t i = 0; i < s.count; i++) {
    const Record& r = s.records[i];
    if (r.south > r.north || r.west > r.east || r.south < -90000000 || r.north > 90000000 || r.west < -180000000 ||
        r.east > 180000000 || r.kind >= kindCount || !r.rings || r.vertices < 3)
      return false;
    int at = rowOf(r.south);
    if (at < row) return false;  // Not in order.
    row = at;
    if (s.rowStart[at] == s.count) s.rowStart[at] = i;
    if (r.north - r.south > s.tallest) s.tallest = r.north - r.south;
    // Its four strings.
    if (r.names >= s.namesBytes) return false;
    const char* p = s.names + r.names;
    const char* end = s.names + s.namesBytes;
    for (int k = 0; k < 4; k++) {
      p = static_cast<const char*>(memchr(p, 0, size_t(end - p)));
      if (!p) return false;
      if (++p == end && k < 3) return false;
    }
    // Its rings, every point of them inside its box: the box is what finds it, so a point outside
    // it would be an airspace drawn where no question looks for it.
    if (r.geometry & 3) return false;
    uint32_t word = r.geometry / 4, seen = 0;
    for (unsigned k = 0; k < r.rings; k++) {
      if (word >= s.geometryWords) return false;
      uint32_t n = uint32_t(s.geometry[word]);
      if (n < 3 || n > 65535 || word + 1 + 2 * uint64_t(n) > s.geometryWords) return false;
      for (uint32_t v = 0; v < n; v++) {
        int32_t latitude = s.geometry[word + 1 + 2 * v], longitude = s.geometry[word + 2 + 2 * v];
        if (latitude < r.south || latitude > r.north || longitude < r.west || longitude > r.east) return false;
      }
      word += 1 + 2 * n;
      seen += n;
    }
    if (seen != r.vertices) return false;
    vertices += seen;
  }
  // A degree with none starts where the next one does.
  for (int i = 180; i >= 0; i--)
    if (s.rowStart[i] > s.rowStart[i + 1]) s.rowStart[i] = s.rowStart[i + 1];
  return vertices == s.vertices;
}
// The store over its three parts in memory, believed only once its checksum (a sealed file's) and
// every offset in it hold. Null otherwise.
inline Store* believe(const Header& h, const char* records, const char* names, const int32_t* geometry, uint32_t sum) {
  if (h.version >= 2 && sum != h.sum) return nullptr;
  Store* s = new Store();
  s->records = reinterpret_cast<const Record*>(records);
  s->names = names;
  s->geometry = geometry;
  s->count = h.count;
  s->namesBytes = h.namesBytes;
  s->geometryWords = h.geometryBytes / 4;
  s->effective = h.effective;
  s->expires = h.expires;
  s->vertices = h.vertices;
  s->sealed = h.version >= 2;
  if (sound(*s)) return s;
  delete s;
  return nullptr;
}
// Reads <root>/airspace/airspace.bin into memory from `allocate`. Null when there is none, or it
// is not one this reader understands. `between` is called between pieces, to let others at the card.
inline const Store* load(const char* root, void* (*allocate)(size_t) = malloc, void (*between)() = nullptr) {
  char path[128];
  snprintf(path, sizeof(path), "%s/airspace/airspace.bin", root);
  FILE* f = fopen(path, "rb");
  if (!f) return nullptr;
  uint8_t head[64];
  Header h;
  void* block = nullptr;
  Store* s = nullptr;
  if (readAll(f, head, sizeof(head), nullptr) == sizeof(head) && readHeader(head, h)) {
    // One block: the records, the names rounded up to a word, the geometry.
    size_t recordBytes = size_t(h.recordBytes()), namesRoom = (size_t(h.namesBytes) + 3) & ~size_t(3);
    block = allocate(recordBytes + namesRoom + h.geometryBytes);
    if (block) {
      char* base = static_cast<char*>(block);
      uint32_t sum = checksum32(head, sealedHead);
      if (readAll(f, base, recordBytes + h.namesBytes, between, &sum) == recordBytes + h.namesBytes &&
          lseek(fileno(f), long(h.geometryAt), SEEK_SET) == long(h.geometryAt) &&
          readAll(f, base + recordBytes + namesRoom, h.geometryBytes, between, &sum) == h.geometryBytes)
        s = believe(h, base, base + recordBytes, reinterpret_cast<const int32_t*>(base + recordBytes + namesRoom), sum);
    }
  }
  long length = s && !fseek(f, 0, SEEK_END) ? ftell(f) : -1;
  fclose(f);
  if (!s) {
    free(block);
    return nullptr;
  }
  __atomic_store_n(&image.bytes, uint32_t(0), __ATOMIC_RELEASE);
  image.memory = nullptr;
  char* kept = static_cast<char*>(allocate(strlen(path) + 1));
  if (kept) strcpy(kept, path);
  image.path = kept;
  __atomic_store_n(&image.bytes, kept && length > 0 ? uint32_t(length) : uint32_t(0), __ATOMIC_RELEASE);
  return s;
}
// The same from a whole file a host holds in memory (the page, the phone): checked as the card's
// is. The records and names are read where they lie, so the bytes must be kept; the geometry is
// copied onto a word. Null when it is not a store.
inline const Store* adopt(const uint8_t* file, size_t bytes, void* (*allocate)(size_t) = malloc) {
  Header h;
  if (bytes < 64 || !readHeader(file, h) || h.fileBytes() > bytes) return nullptr;
  int32_t* rings = static_cast<int32_t*>(allocate(h.geometryBytes));
  if (!rings) return nullptr;
  memcpy(rings, file + h.geometryAt, h.geometryBytes);
  uint32_t sum = checksum32(file, sealedHead);
  sum = checksum32(file + 64, size_t(h.recordBytes()) + h.namesBytes, sum);
  sum = checksum32(rings, h.geometryBytes, sum);
  Store* s = believe(h, reinterpret_cast<const char*>(file + 64), reinterpret_cast<const char*>(file + h.namesAt), rings, sum);
  if (!s) free(rings);
  return s;
}
inline void publish(const Store* s) {
  __atomic_store_n(&current, s, __ATOMIC_RELEASE);
}

// ---- Questions ------------------------------------------------------------------------------
// Every record whose box touches the given one, through `each(index, record)`.
template <class F>
void within(const Store& s, int32_t south, int32_t west, int32_t north, int32_t east, F each) {
  int64_t from = int64_t(south) - s.tallest;
  uint32_t first = s.rowStart[rowOf(from < -90000000 ? -90000000 : int32_t(from))], last = s.rowStart[rowOf(north) + 1];
  for (uint32_t i = first; i < last; i++) {
    const Record& r = s.records[i];
    if (r.north >= south && r.south <= north && r.east >= west && r.west <= east) each(i, r);
  }
}
// Each side of each ring, as (latitude, longitude) pairs: `each(a, b)` with pointers to two ints.
template <class F>
void sides(const Store& s, const Record& r, F each) {
  const int32_t* p = s.geometry + r.geometry / 4;
  for (unsigned k = 0; k < r.rings; k++) {
    uint32_t n = uint32_t(*p++);
    for (uint32_t i = 0; i < n; i++) each(p + 2 * i, p + 2 * ((i + 1) % n));
    p += 2 * n;
  }
}
// In single precision on differences from the point: exact over the few degrees an airspace spans.
inline bool contains(const Store& s, const Record& r, int32_t latitude, int32_t longitude) {
  if (latitude < r.south || latitude > r.north || longitude < r.west || longitude > r.east) return false;
  bool inside = false;
  sides(s, r, [&](const int32_t* a, const int32_t* b) {
    float ay = float(a[0] - latitude), by = float(b[0] - latitude);
    if ((ay > 0) == (by > 0)) return;
    float ax = float(a[1] - longitude), bx = float(b[1] - longitude);
    if (ax + (bx - ax) * (ay / (ay - by)) > 0) inside = !inside;
  });
  return inside;
}
// Miles from a point to the nearest of its sides. 0 is not "inside": ask contains for that.
inline float edgeNm(const Store& s, const Record& r, int32_t latitude, int32_t longitude) {
  float kx = 6e-5f * cosf(latitude * 1e-6f * 0.0174532925f), ky = 6e-5f, best = 1e18f;
  sides(s, r, [&](const int32_t* a, const int32_t* b) {
    float ax = float(a[1] - longitude) * kx, ay = float(a[0] - latitude) * ky;
    float dx = float(b[1] - longitude) * kx - ax, dy = float(b[0] - latitude) * ky - ay;
    float l2 = dx * dx + dy * dy, t = l2 > 0 ? -(ax * dx + ay * dy) / l2 : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float x = ax + dx * t, y = ay + dy * t, d = x * x + y * y;
    if (d < best) best = d;
  });
  return sqrtf(best);
}

// ---- The way ahead --------------------------------------------------------------------------
// A straight line over the ground from a point, on a plane of miles east and north of it: good
// to the few tens of miles this looks ahead.
struct Path {
  int32_t latitude = 0, longitude = 0;
  float sinB = 0, cosB = 1, kx = 6e-5f, length = 0;  // Miles.
  Path() {}
  Path(double fromLatitude, double fromLongitude, float trueBearing, float nm)
      : latitude(int32_t(lround(fromLatitude * 1e6))), longitude(int32_t(lround(fromLongitude * 1e6))),
        sinB(sinf(trueBearing * 0.0174532925f)), cosB(cosf(trueBearing * 0.0174532925f)),
        kx(6e-5f * fmaxf(.05f, cosf(float(fromLatitude) * 0.0174532925f))), length(nm) {}
  // The box around it, to ask the store with.
  void box(int32_t& south, int32_t& west, int32_t& north, int32_t& east) const {
    float dy = cosB * length / 6e-5f, dx = sinB * length / kx;
    south = latitude + int32_t(fminf(0, dy)) - 1000;
    north = latitude + int32_t(fmaxf(0, dy)) + 1000;
    west = longitude + int32_t(fminf(0, dx)) - 1000;
    east = longitude + int32_t(fmaxf(0, dx)) + 1000;
  }
};
// Where a path is over one airspace, whatever the height: up to four stretches of it, in miles
// from its start. Past the fourth the rest is taken as one.
struct Passage {
  uint32_t record = 0;
  uint8_t count = 0;
  float from[4], to[4];
  bool over(float nm) const {
    for (int i = 0; i < count; i++)
      if (nm >= from[i] && nm <= to[i]) return true;
    return false;
  }
};
inline bool passage(const Store& s, uint32_t index, const Path& path, Passage& out) {
  const Record& r = s.records[index];
  constexpr int most = 8;
  float cut[most];
  int cuts = 0, ahead = 0;
  sides(s, r, [&](const int32_t* a, const int32_t* b) {
    float ax = float(a[1] - path.longitude) * path.kx, ay = float(a[0] - path.latitude) * 6e-5f;
    float bx = float(b[1] - path.longitude) * path.kx, by = float(b[0] - path.latitude) * 6e-5f;
    float ac = ax * path.cosB - ay * path.sinB, bc = bx * path.cosB - by * path.sinB;  // To the right of the path.
    if ((ac > 0) == (bc > 0)) return;
    float aa = ax * path.sinB + ay * path.cosB, ba = bx * path.sinB + by * path.cosB;  // Along it.
    float along = aa + (ba - aa) * (ac / (ac - bc));
    if (along <= 0) return;
    ahead++;  // However far: an odd number of them and the path starts inside.
    if (along > path.length) return;
    if (cuts == most) {  // Full: the farthest goes.
      if (along >= cut[most - 1]) return;
      cuts--;
    }
    int at = cuts++;
    for (; at > 0 && cut[at - 1] > along; at--) cut[at] = cut[at - 1];
    cut[at] = along;
  });
  out.record = index;
  out.count = 0;
  bool inside = ahead & 1;
  float from = 0;
  for (int i = 0; i < cuts; i++) {
    if (inside && out.count < 4) {
      out.from[out.count] = from;
      out.to[out.count++] = cut[i];
    }
    from = cut[i];
    inside = !inside;
  }
  if (inside && out.count < 4) {
    out.from[out.count] = from;
    out.to[out.count++] = path.length;
  }
  return out.count > 0;
}

// Its floor and ceiling in feet above sea level, over ground at `groundFt`.
inline float floorAt(const Record& r, float groundFt) {
  return r.flags & FloorAgl ? (r.floorFt <= 0 ? -1e6f : groundFt + r.floorFt) : float(r.floorFt);
}
inline float ceilingAt(const Record& r, float groundFt) {
  return r.flags & NoCeiling ? 1e6f : r.flags & CeilingAgl ? groundFt + r.ceilingFt : float(r.ceilingFt);
}
inline bool fromSurface(const Record& r) {
  return (r.flags & FloorAgl) && r.floorFt <= 0;
}

// Going into an airspace: where along the path, and how.
enum How : uint8_t { Across, ClimbingInto, DescendingInto };
struct Entry {
  bool found = false;
  uint32_t record = 0;
  float nm = 0, floorFt = 0, ceilingFt = 0, atFt = 0;  // The limits there, and the path's height.
  How how = Across;
};
// Where the path first goes into the airspace of a passage: over it and between its floor and its
// ceiling, having been outside. `altitude(nm)` is the path's height, `ground(nm)` the ground's for
// limits given above it. Not found when the path starts inside, or never enters. `margin` feet
// widens the airspace ahead, for one already being shown; never the one the aircraft is under or over.
template <class A, class G>
Entry entering(const Store& s, const Passage& p, float length, A altitude, G ground, float margin = 0) {
  const Record& r = s.records[p.record];
  Entry e;
  e.record = p.record;
  float step = fmaxf(.05f, length / 160);
  float m = margin;
  auto inside = [&](float nm, float& lo, float& hi, float& at) {
    float g = ground(nm);
    lo = floorAt(r, g);
    hi = ceilingAt(r, g);
    at = altitude(nm);
    return at >= lo - m && at <= hi + m;
  };
  for (int i = 0; i < p.count; i++) {
    float from = p.from[i], to = fminf(p.to[i], length), lo, hi, at;
    if (from > length) break;
    m = margin;
    bool start = inside(from, lo, hi, at);
    if (start && from <= 0) {
      // Under or over the aircraft now. In it: nothing to enter. Within the margin of it and not in it,
      // as in the last hundred feet of a climb to its floor: where the path goes in is still ahead, and
      // is looked for as it is, or the telling would be taken back just before it comes true.
      m = 0;
      start = inside(from, lo, hi, at);
      if (start) return e;
    }
    if (start) {
      e.found = true;
      e.nm = from;
      e.how = Across;
    } else {
      bool under = at < lo;
      float last = from;
      for (float nm = fminf(from + step, to);; nm = fminf(nm + step, to)) {
        if (inside(nm, lo, hi, at)) {
          // Between the last step and this one: halved a few times to find where.
          float a = last, b = nm;
          for (int k = 0; k < 6; k++) {
            float mid = (a + b) / 2;
            if (inside(mid, lo, hi, at))
              b = mid;
            else
              a = mid;
          }
          inside(b, lo, hi, at);
          e.found = true;
          e.nm = b;
          e.how = under ? ClimbingInto : DescendingInto;
          break;
        }
        under = at < lo;
        last = nm;
        if (nm >= to) break;
      }
    }
    if (e.found) {
      e.floorFt = lo;
      e.ceilingFt = hi;
      e.atFt = at;
      return e;
    }
  }
  return e;
}

// ---- One airspace, or several ---------------------------------------------------------------
// What takes a clearance or a call, or is to be kept out of: the airspace that is told of. The
// rest is drawn and never told.
inline bool matters(uint8_t kind) {
  return controlled(kind) || keepOut(kind);
}
// The sectors of a terminal area, a zone and the area over it, the lettered parts of a restricted
// area (R-6714A, R-6714B): to the pilot one airspace, told of once. Controlled airspace by its
// class and name; a restricted, prohibited or danger area by its number without its last letter.
inline size_t stemLength(const char* ident) {
  size_t n = strlen(ident);
  if (n >= 2 && ident[n - 1] >= 'A' && ident[n - 1] <= 'Z' && ident[n - 2] >= '0' && ident[n - 2] <= '9') n--;
  return n;
}
inline bool related(const Store& s, uint32_t a, uint32_t b) {
  if (a == b) return true;
  const Record &p = s.records[a], &q = s.records[b];
  if (controlled(p.kind)) {
    // Two aerodromes' zones can share a town's name, as Tacoma Narrows' and McChord's do: one airspace
    // only when the store gives them the same ident too, or gives one of them none.
    const char *x = words(s, p, Ident), *y = words(s, q, Ident);
    return p.kind == q.kind && !strcmp(words(s, p, Name), words(s, q, Name)) && (!x[0] || !y[0] || !strcmp(x, y));
  }
  if (!keepOut(p.kind) || !keepOut(q.kind)) return false;
  const char *x = words(s, p, Ident), *y = words(s, q, Ident);
  size_t n = stemLength(x);
  return n == stemLength(y) && !strncmp(x, y, n);
}

// ---- Where the aircraft is ------------------------------------------------------------------
// The airspace that matters which the aircraft is in now: over its ground and between its floor
// and its ceiling. One it was in a moment ago is held 100 ft past its limits, so an altitude on a
// limit does not come and go. Those to be kept out of first.
struct Occupied {
  uint8_t count = 0;
  uint32_t record[6];
  bool holds(const Store& s, uint32_t r) const {
    for (unsigned i = 0; i < count; i++)
      if (related(s, record[i], r)) return true;
    return false;
  }
  bool has(uint32_t r) const {
    for (unsigned i = 0; i < count; i++)
      if (record[i] == r) return true;
    return false;
  }
};
inline Occupied occupied(const Store& s, int32_t latitude, int32_t longitude, float altitudeFt, float groundFt, const Occupied& was) {
  Occupied in;
  for (int pass = 0; pass < 2; pass++)
    within(s, latitude, longitude, latitude, longitude, [&](uint32_t i, const Record& r) {
      if (!matters(r.kind) || keepOut(r.kind) != (pass == 0) || in.count >= 6) return;
      float margin = was.has(i) ? 100.f : 0.f;
      if (altitudeFt < floorAt(r, groundFt) - margin || altitudeFt > ceilingAt(r, groundFt) + margin) return;
      if (contains(s, r, latitude, longitude)) in.record[in.count++] = i;
    });
  return in;
}
// Miles to the nearest of its sides, and the true bearing of that point: the shortest way out of
// one the aircraft is in.
inline float edgeNm(const Store& s, const Record& r, int32_t latitude, int32_t longitude, float& bearing) {
  float kx = 6e-5f * cosf(latitude * 1e-6f * 0.0174532925f), ky = 6e-5f, best = 1e18f, bx = 0, by = 1;
  sides(s, r, [&](const int32_t* a, const int32_t* b) {
    float ax = float(a[1] - longitude) * kx, ay = float(a[0] - latitude) * ky;
    float dx = float(b[1] - longitude) * kx - ax, dy = float(b[0] - latitude) * ky - ay;
    float l2 = dx * dx + dy * dy, t = l2 > 0 ? -(ax * dx + ay * dy) / l2 : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float x = ax + dx * t, y = ay + dy * t, d = x * x + y * y;
    if (d < best) best = d, bx = x, by = y;
  });
  bearing = fmodf(atan2f(bx, by) * 57.2957795f + 360, 360);
  return sqrtf(best);
}

// Whether the cycle a store was made for is over on a day (yyyymmdd; 0 when the date is not
// known). The day it gives is the next cycle's first. A store that gives none is never called
// expired, and nothing is without the date: the panel does not guess.
inline bool expired(const Store& s, uint32_t today) {
  return s.expires && today && today >= s.expires;
}

// ---- What is told ---------------------------------------------------------------------------
// One airspace at a time is told of, in one of three ways. Ahead: the path as it is flown goes into
// it within the horizon. Close: within the minute. In: the aircraft has just gone into it, said for
// 20 s for airspace that takes a call, and for as long as it lasts for one to keep out of.
//
// So that it is said once and not over and over: it has to be there for a moment before it is
// said, and gone for a few before it is taken back; the sectors of one airspace are one airspace;
// and one that was said and taken back is not said again for a minute, unless it has come within
// the minute or the pilot has just asked the director for something else.
//
// So that it is read: once told it stays until it has been on screen for 20 s (toldMs), with the words
// it had, though the path has turned away from it. On the road test a zone 4 NM on was told for 8 s
// and one gone into for 6, each read by no one. Under an alert, or on a page that does not show it, it
// waits for its time, but not past a minute (toldLimitMs): older than that it is no longer news. One
// nearer takes its place as before, and the pilot puts it away with two taps (dismiss).
enum Stage : uint8_t { Ahead, Close, In };
struct Watch {
  // Gone for holdMs, it is taken back, once it has been on screen for toldMs or told for toldLimitMs. In
  // airspace that takes a call is said until it has been on screen that long too, or is left. One taken
  // back is not told again for quietMs; one that was gone into, or put away by the pilot, for quietInMs:
  // its other sectors, met again a few miles on, are not news. Within closeS it is close, and told
  // whatever was told before; and only what is within soonS takes the place of one just gone into.
  static constexpr uint32_t holdMs = 3000, toldMs = 20000, toldLimitMs = 60000, quietMs = 60000, quietInMs = 180000;
  static constexpr float closeS = 60, closeOffS = 75, soonS = 20;
  bool on = false;
  Stage stage = Ahead;
  Entry entry;        // What is told of, kept while it fades. In: `record` is the one the aircraft is in.
  float seconds = 0;  // To where the path goes in.
  float fade = 0;
  bool wished = false;
  uint32_t wish = 0, wishSince = 0, seenAt = 0, enteredAt = 0;
  uint32_t toldAt = 0;  // When what is told now began to be.
  float shownMs = 0;    // How long it has been on screen since.
  // What the pilot put away (dismiss), and when; `in`: one to keep out of, put away while in it, which
  // is not told again until it has been left.
  struct Away {
    uint32_t record = 0, at = 0;
    bool used = false, in = false;
  } away;
  Occupied in;
  bool inKnown = false;  // `in` is from a look, not from before the first.
  bool owed = false;     // Airspace that takes a call was gone into while in one to keep out of,
  uint32_t owedRecord = 0;
  // What was told and taken back, and when: not told again at once.
  struct Past {
    uint32_t record = 0, at = 0, quietFor = 0;
    bool used = false;
  } past[6];
  uint8_t pastNext = 0;

  bool quieted(const Store& s, uint32_t record, uint32_t now) const {
    for (const Past& p : past)
      if (p.used && now - p.at < p.quietFor && related(s, p.record, record)) return true;
    return false;
  }
  void takeBack(uint32_t now, uint32_t quietFor = quietMs) {
    if (!on) return;
    on = false;
    past[pastNext] = {entry.record, now, quietFor, true};
    pastNext = uint8_t((pastNext + 1) % 6);
  }
  // Whether what is told has had its time: on screen for toldMs, or told for toldLimitMs.
  bool read(uint32_t now) const { return shownMs >= toldMs || now - toldAt >= toldLimitMs; }
  // What is told now begins to be: its time on screen starts again.
  void begin(uint32_t now) {
    toldAt = now;
    shownMs = 0;
  }
  // The pilot has put what is told away. It is not told of again for quietInMs, within the minute or gone
  // into. One to keep out of, put away while in it, stays away until it has been left.
  void dismiss(const Store& s, uint32_t now) {
    if (!on) return;
    away = {entry.record, now, true, stage == In && keepOut(s.records[entry.record].kind)};
    takeBack(now, quietInMs);
  }
  bool putAway(const Store& s, uint32_t record, uint32_t now) const {
    return away.used && (away.in || now - away.at < quietInMs) && related(s, away.record, record);
  }
  // `found`: this moment's answer for the path ahead, `seconds` away. `inNow`: where the aircraft
  // is, null when that is not known. `dwellMs`: how long a new one must hold. `atOnce`: the pilot has just changed what is asked.
  // `shown`: what is told was on screen since the last step.
  void step(const Store& s, uint32_t now, float dt, const Entry& found, float foundSeconds, const Occupied* inNow, bool atOnce,
            uint32_t dwellMs = 1500, bool shown = true) {
    if (on && shown) shownMs += dt * 1000;
    // Gone into: an airspace it is in now and was in none of a moment ago. At the first look
    // nothing has been gone into: the aircraft is where it started. With no look (no position),
    // it is where it last was.
    bool entered = false, kept = false;
    uint32_t enteredRecord = 0, keptRecord = 0;
    if (inNow) {
      for (unsigned i = 0; i < inNow->count && !kept; i++)
        if (keepOut(s.records[inNow->record[i]].kind)) kept = true, keptRecord = inNow->record[i];
      // One to keep out of that the pilot put away while in it: away until it is left, and what is gone
      // into meanwhile is told as if it were not there.
      if (away.used && away.in) {
        if (kept && related(s, away.record, keptRecord))
          kept = false;
        else
          away.used = false;
      }
      for (unsigned i = 0; i < inNow->count; i++) {
        uint32_t r = inNow->record[i];
        if (!inKnown || in.holds(s, r) || keepOut(s.records[r].kind)) continue;
        // Airspace that takes a call, gone into while in one to keep out of: that one has the place,
        // and this is owed its telling when the aircraft is out of it.
        if (kept)
          owed = true, owedRecord = r;
        else if (!entered)
          entered = true, enteredRecord = r;
      }
      in = *inNow;
      inKnown = true;
    } else if (on && stage == In && keepOut(s.records[entry.record].kind))
      kept = true, keptRecord = entry.record;
    bool telling = on && stage != In;
    if (kept) {
      // In somewhere to keep out of: said at once, whatever was being said, and until it is left.
      if (!on || stage != In || !related(s, entry.record, keptRecord)) enteredAt = now, begin(now);
      on = true;
      stage = In;
      entry = Entry{};
      entry.found = true;
      entry.record = keptRecord;
      seenAt = now;
      wished = false;
    } else {
      if (on && stage == In && keepOut(s.records[entry.record].kind)) {
        // Out of it. No quiet: turned back toward it, it is told of again after the usual moment.
        takeBack(now, 0);
        if (owed && !entered && in.holds(s, owedRecord)) entered = true, enteredRecord = owedRecord;
      }
      owed = false;
      if (entered && (atOnce || !quieted(s, enteredRecord, now) || (telling && related(s, entry.record, enteredRecord)))) {
        on = true;
        stage = In;
        entry = Entry{};
        entry.found = true;
        entry.record = enteredRecord;
        enteredAt = seenAt = now;
        begin(now);
        wished = false;
      }
    }
    if (on && stage == In) {
      // Airspace that takes a call: said until it has been read, or until it is left, or until the
      // path goes into another that has held its moment.
      const Record& r = s.records[entry.record];
      if (!keepOut(r.kind) && (read(now) || !in.holds(s, entry.record))) takeBack(now, quietInMs);
    }
    telling = on && stage != In;
    // One to keep out of that the aircraft is in keeps the place; one just gone into keeps it for
    // its few seconds, unless what is ahead is almost here.
    bool keptIn = on && stage == In && (keepOut(s.records[entry.record].kind) || !(found.found && foundSeconds <= soonS));
    bool same = telling && found.found && related(s, entry.record, found.record);
    // What is ahead has its moment counted whatever is being said, so it follows on without a gap.
    if (found.found && (!wished || !related(s, wish, found.record))) {
      wished = true;
      wish = found.record;
      wishSince = now;
    }
    if (found.found && !keptIn && !putAway(s, found.record, now)) {
      bool close = foundSeconds <= (same && stage == Close ? closeOffS : closeS);
      if (same) {
        entry = found;
        seconds = foundSeconds;
        stage = close ? Close : Ahead;
        seenAt = now;
      } else if ((atOnce || now - wishSince >= (on ? dwellMs * 2 / 3 : dwellMs)) && (atOnce || close || !quieted(s, found.record, now))) {
        if (on) takeBack(now, stage == In ? quietInMs : quietMs);
        on = true;
        entry = found;
        seconds = foundSeconds;
        stage = close ? Close : Ahead;
        seenAt = now;
        begin(now);
      }
    } else if (!found.found)
      wished = false;
    // Gone from the path: taken back once it has been read, or at once when the pilot asked for another path.
    if (on && stage != In && !same && seenAt != now && (atOnce || (now - seenAt >= holdMs && read(now)))) takeBack(now);
    fade = fmaxf(0, fminf(1, fade + (on ? dt : -dt) / .4f));
  }
  void clear() {
    *this = Watch{};
  }
};
// The first airspace the path goes into within `horizon` miles that takes a clearance or is to be
// kept out of. Going from one sector of an airspace into the next, or from its zone up into its
// terminal area, is not news: the pilot is in it already. The one being told of holds on a little
// past the horizon and 100 ft past its limits, and gives way only to one clearly nearer.
template <class A, class G>
Entry firstEntry(const Store& s, const Passage* passages, unsigned count, float horizon, A altitude, G ground, const Watch& telling) {
  Entry best;
  float bestRank = 0;
  for (unsigned i = 0; i < count; i++) {
    const Record& r = s.records[passages[i].record];
    if (!matters(r.kind)) continue;
    bool told = telling.on && telling.stage != In && related(s, telling.entry.record, passages[i].record);
    Entry e = entering(s, passages[i], told ? horizon * 1.1f : horizon, altitude, ground, told ? 100.f : 0.f);
    if (!e.found) continue;
    float before = fmaxf(0, e.nm - .05f), at = altitude(before), under = ground(before);
    bool sector = false;
    for (unsigned j = 0; j < count && !sector; j++) {
      const Record& o = s.records[passages[j].record];
      sector = j != i && passages[j].over(before) && at >= floorAt(o, under) && at <= ceilingAt(o, under) &&
               related(s, passages[j].record, passages[i].record);
    }
    if (sector) continue;
    float rank = e.nm - (told ? .3f : 0);
    if (!best.found || rank < bestRank) {
      best = e;
      bestRank = rank;
    }
  }
  return best;
}
}  // namespace airspace
