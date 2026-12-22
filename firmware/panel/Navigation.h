#pragma once
// Waypoints, the built-in database, the flight plan and the guidance along its active leg.
// Nothing here draws or reads a sensor, so the desktop checks exercise all of it.
#include <ctype.h>
#include <initializer_list>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "NavDataSet.h"
#include "MagVar.h"
#include "DirectTo.h"

constexpr int16_t unknownElevation = -32768;
enum WaypointKind : uint8_t { UserPoint, AirportPoint, NavaidPoint, FixPoint };
// A waypoint carries everything needed to fly to it, so a stored plan or recent waypoint
// stays good when the database is replaced.
struct Waypoint {
  char ident[8], name[28];
  double latitude, longitude;
  int16_t elevationFt;
  uint8_t kind;
};
inline bool sameWaypoint(const Waypoint& a, const Waypoint& b) {
  return !strcmp(a.ident, b.ident) && fabs(a.latitude - b.latitude) < 1e-4 &&
         fabs(a.longitude - b.longitude) < 1e-4;
}
// Stored text is not trusted to be terminated or in range.
inline bool sanitizeWaypoint(Waypoint& w) {
  w.ident[sizeof(w.ident) - 1] = 0;
  w.name[sizeof(w.name) - 1] = 0;
  if (w.kind > FixPoint) w.kind = UserPoint;
  return *w.ident && fabs(w.latitude) <= 90 && fabs(w.longitude) <= 180;
}

// ---- Database -------------------------------------------------------------------------------
inline double fixLatitude(const navdata::Fix& f) {
  return (f.latitude[0] | f.latitude[1] << 8 | f.latitude[2] << 16) * (180.0 / 16777215) - 90;
}
inline double fixLongitude(const navdata::Fix& f) {
  return (f.longitude[0] | f.longitude[1] << 8 | f.longitude[2] << 16) * (360.0 / 16777215) - 180;
}
inline const char* navaidKindName(unsigned kind) {
  static const char* const names[] = {"NDB", "VOR", "VOR-DME", "VORTAC", "DME", "TACAN"};
  return kind < 6 ? names[kind] : "NAVAID";
}
inline Waypoint airportWaypoint(unsigned index) {
  const navdata::Airport& a = navdata::airports[index];
  Waypoint w{};
  strncpy(w.ident, a.ident, sizeof(w.ident) - 1);
  strncpy(w.name, navdata::airportNames + a.name, sizeof(w.name) - 1);
  w.latitude = a.latitude;
  w.longitude = a.longitude;
  w.elevationFt = a.elevationFt;
  w.kind = AirportPoint;
  return w;
}
inline Waypoint navaidWaypoint(unsigned index) {
  const navdata::Navaid& n = navdata::navaids[index];
  Waypoint w{};
  strncpy(w.ident, n.ident, sizeof(w.ident) - 1);
  snprintf(w.name, sizeof(w.name), "%.18s %s", navdata::navaidNames + n.name, navaidKindName(n.kind));
  w.latitude = n.latitude;
  w.longitude = n.longitude;
  w.elevationFt = unknownElevation;
  w.kind = NavaidPoint;
  return w;
}
inline Waypoint fixWaypoint(unsigned index) {
  const navdata::Fix& f = navdata::fixes[index];
  Waypoint w{};
  memcpy(w.ident, f.ident, 5);
  strcpy(w.name, "Waypoint");
  w.latitude = fixLatitude(f);
  w.longitude = fixLongitude(f);
  w.elevationFt = unknownElevation;
  w.kind = FixPoint;
  return w;
}
// A waypoint typed as coordinates is named by its position.
inline Waypoint coordinateWaypoint(double latitude, double longitude) {
  Waypoint w{};
  strcpy(w.ident, "USER");
  snprintf(w.name, sizeof(w.name), "%.3f%c %.3f%c", fabs(latitude), latitude < 0 ? 'S' : 'N', fabs(longitude),
           longitude < 0 ? 'W' : 'E');
  w.latitude = latitude;
  w.longitude = longitude;
  w.elevationFt = unknownElevation;
  w.kind = UserPoint;
  return w;
}
// The database record behind an airport waypoint, or -1 (not an airport, or an airport that
// a newer database no longer has).
inline int findAirport(const Waypoint& w) {
  if (w.kind != AirportPoint) return -1;
  int lo = 0, hi = int(navdata::airportCount) - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    const navdata::Airport& a = navdata::airports[navdata::airportsByIdent[mid]];
    int order = strcmp(a.ident, w.ident);
    if (!order)
      return fabs(a.latitude - w.latitude) < .05 && fabs(a.longitude - w.longitude) < .05
                 ? int(navdata::airportsByIdent[mid])
                 : -1;
    if (order < 0)
      lo = mid + 1;
    else
      hi = mid - 1;
  }
  return -1;
}
// Flat-earth distance in nautical miles: within 1 % out to a few hundred miles, and cheap
// enough to rank the whole database.
inline float roughNm(double latitude, double longitude, double toLatitude, double toLongitude) {
  float dy = float(toLatitude - latitude) * 60;
  float dx = float(remainder(toLongitude - longitude, 360.0)) * 60 * cosf(float(latitude + toLatitude) * .008726646f);
  return sqrtf(dx * dx + dy * dy);
}

struct NearAirport {
  uint16_t index;
  float nauticalMiles;
};
// The closest aerodromes, nearest first. The table is sorted by latitude, so only a band
// around the aircraft is read. The band doubles until the list is full of aerodromes that
// are closer than the band's own edge. `minRunwayHundredsFt` leaves out shorter fields and
// those of unknown length; `landOnly` leaves out seaplane bases and water runways; `suits`
// leaves out whatever it refuses.
inline bool onLand(const navdata::Airport& a) {
  return (a.flags & 3) != 3 && ((a.flags >> 2) & 3) != 3;
}
inline unsigned nearestAirports(double latitude, double longitude, NearAirport* out, unsigned capacity,
                                unsigned minRunwayHundredsFt = 0, bool landOnly = false,
                                bool (*suits)(const navdata::Airport&) = nullptr) {
  auto firstAtOrAbove = [](float lat) {
    unsigned lo = 0, hi = navdata::airportCount;
    while (lo < hi) {
      unsigned mid = (lo + hi) / 2;
      if (navdata::airports[mid].latitude < lat)
        lo = mid + 1;
      else
        hi = mid;
    }
    return lo;
  };
  unsigned count = 0;
  for (float band = 1;; band *= 2) {
    unsigned from = firstAtOrAbove(float(latitude) - band), to = firstAtOrAbove(float(latitude) + band);
    count = 0;
    for (unsigned i = from; i < to; i++) {
      const navdata::Airport& a = navdata::airports[i];
      if (a.runwayHundredsFt < minRunwayHundredsFt || (landOnly && !onLand(a)) || (suits && !suits(a))) continue;
      float nm = roughNm(latitude, longitude, a.latitude, a.longitude);
      if (count == capacity && nm >= out[count - 1].nauticalMiles) continue;
      unsigned at = count < capacity ? count++ : capacity - 1;
      for (; at > 0 && out[at - 1].nauticalMiles > nm; at--) out[at] = out[at - 1];
      out[at] = {uint16_t(i), nm};
    }
    bool everything = from == 0 && to == navdata::airportCount;
    if (everything || (count == capacity && out[count - 1].nauticalMiles <= band * 60)) break;
  }
  return count;
}

// ---- Search ---------------------------------------------------------------------------------
struct SearchHit {
  uint8_t kind;  // WaypointKind
  uint8_t rank;  // 0 the ident itself, 1 the ident begins with the text, 2 a word of the name does.
  uint32_t index;
  float nauticalMiles;  // From the reference position, or 0 without one.
};
inline Waypoint hitWaypoint(const SearchHit& h) {
  return h.kind == AirportPoint  ? airportWaypoint(h.index)
         : h.kind == NavaidPoint ? navaidWaypoint(h.index)
                                 : fixWaypoint(h.index);
}
// True when a word of `name` begins with `query` (upper case), ignoring case.
inline bool nameHasWord(const char* name, const char* query, size_t length) {
  for (const char* p = name; *p; p++) {
    if (p != name && p[-1] != ' ' && p[-1] != '-' && p[-1] != '/' && p[-1] != '(') continue;
    size_t k = 0;
    while (k < length && p[k] && toupper((unsigned char)p[k]) == query[k]) k++;
    if (k == length) return true;
  }
  return false;
}
// Waypoints for typed text: idents first, then names; within each, aerodromes before navaids
// before fixes, and the nearest first. `query` is
// upper-case letters, digits and spaces. Returns the number written to `out`.
inline unsigned searchWaypoints(const char* query, SearchHit* out, unsigned capacity, bool havePosition,
                                double latitude, double longitude) {
  size_t length = strlen(query);
  unsigned count = 0;
  if (!length || !capacity) return 0;
  auto offer = [&](uint8_t kind, uint8_t rank, uint32_t index, double lat, double lon) {
    for (unsigned i = 0; i < count; i++)
      if (out[i].kind == kind && out[i].index == index) return;
    SearchHit hit{kind, rank, index, havePosition ? roughNm(latitude, longitude, lat, lon) : 0};
    auto before = [](const SearchHit& a, const SearchHit& b) {
      return a.rank != b.rank ? a.rank < b.rank : a.kind != b.kind ? a.kind < b.kind : a.nauticalMiles < b.nauticalMiles;
    };
    if (count == capacity && !before(hit, out[count - 1])) return;
    unsigned at = count < capacity ? count++ : capacity - 1;
    for (; at > 0 && before(hit, out[at - 1]); at--) out[at] = out[at - 1];
    out[at] = hit;
  };
  // One letter matches thousands. The nearest of the first few hundred will do until more is typed.
  constexpr unsigned mostPerTable = 600;
  // "OSH" finds KOSH, "YYZ" finds CYYZ and "ANC" finds PANC: the national prefix is optional.
  auto airportsFrom = [&](const char* text, size_t n, bool prefixed) {
    unsigned lo = 0, hi = navdata::airportCount;
    while (lo < hi) {
      unsigned mid = (lo + hi) / 2;
      if (strncmp(navdata::airports[navdata::airportsByIdent[mid]].ident, text, n) < 0)
        lo = mid + 1;
      else
        hi = mid;
    }
    for (unsigned i = lo, seen = 0; i < navdata::airportCount && seen < mostPerTable; i++, seen++) {
      unsigned index = navdata::airportsByIdent[i];
      const navdata::Airport& a = navdata::airports[index];
      if (strncmp(a.ident, text, n)) break;
      if (prefixed && strlen(a.ident) != 4) continue;
      offer(AirportPoint, strlen(a.ident) == n ? 0 : 1, index, a.latitude, a.longitude);
    }
  };
  if (length <= 5 && !strchr(query, ' ')) {
    airportsFrom(query, length, false);
    if (length >= 2 && length <= 3)
      for (char prefix : {'K', 'C', 'P'}) {
        char with[6] = {prefix};
        memcpy(with + 1, query, length);
        airportsFrom(with, length + 1, true);
      }
    if (length <= 4) {
      unsigned lo = 0, hi = navdata::navaidCount;
      while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (strncmp(navdata::navaids[mid].ident, query, length) < 0)
          lo = mid + 1;
        else
          hi = mid;
      }
      for (unsigned i = lo, seen = 0; i < navdata::navaidCount && seen < mostPerTable; i++, seen++) {
        const navdata::Navaid& n = navdata::navaids[i];
        if (strncmp(n.ident, query, length)) break;
        offer(NavaidPoint, strlen(n.ident) == length ? 0 : 1, i, n.latitude, n.longitude);
      }
    }
    char padded[5] = {};
    memcpy(padded, query, length);
    unsigned lo = 0, hi = navdata::fixCount;
    while (lo < hi) {
      unsigned mid = (lo + hi) / 2;
      if (memcmp(navdata::fixes[mid].ident, padded, 5) < 0)
        lo = mid + 1;
      else
        hi = mid;
    }
    for (unsigned i = lo, seen = 0; i < navdata::fixCount && seen < mostPerTable; i++, seen++) {
      const navdata::Fix& f = navdata::fixes[i];
      if (memcmp(f.ident, query, length)) break;
      offer(FixPoint, length == 5 || !f.ident[length] ? 0 : 1, i, fixLatitude(f), fixLongitude(f));
    }
  }
  // Names, once there is enough text to mean something.
  if (length >= 3) {
    for (unsigned i = 0; i < navdata::airportCount; i++) {
      const navdata::Airport& a = navdata::airports[i];
      if (nameHasWord(navdata::airportNames + a.name, query, length)) offer(AirportPoint, 2, i, a.latitude, a.longitude);
    }
    for (unsigned i = 0; i < navdata::navaidCount; i++) {
      const navdata::Navaid& n = navdata::navaids[i];
      if (nameHasWord(navdata::navaidNames + n.name, query, length)) offer(NavaidPoint, 2, i, n.latitude, n.longitude);
    }
  }
  return count;
}

// ---- Places near a point, of any kind --------------------------------------------------------
// Which kinds a list shows: a bit for each WaypointKind. A typed position (UserPoint) is in no database, so only
// the recent places and the plan can hold one.
enum PlaceShow : uint8_t {
  ShowUser = 1 << UserPoint,
  ShowAirports = 1 << AirportPoint,
  ShowNavaids = 1 << NavaidPoint,
  ShowFixes = 1 << FixPoint,
  ShowEverything = ShowUser | ShowAirports | ShowNavaids | ShowFixes
};
inline bool kindShown(uint8_t show, uint8_t kind) {
  return kind <= FixPoint && (show >> kind & 1);
}
// The nearest places of the kinds `show` asks for, nearest first, as search hits (rank 0). Aerodromes are the
// land ones, as the Nearest list has always given (nearestAirports). Navaids are read whole, a few thousand; the
// fixes are tens of thousands in order of ident, so each is first judged by its latitude alone, an integer
// compare, and measured only when that leaves it in reach of the list. Returns the number written.
inline unsigned nearestPlaces(double latitude, double longitude, uint8_t show, SearchHit* out, unsigned capacity) {
  unsigned count = 0;
  if (!capacity) return 0;
  auto offer = [&](uint8_t kind, uint32_t index, float nm) {
    if (count == capacity && nm >= out[count - 1].nauticalMiles) return;
    unsigned at = count < capacity ? count++ : capacity - 1;
    for (; at > 0 && out[at - 1].nauticalMiles > nm; at--) out[at] = out[at - 1];
    out[at] = SearchHit{kind, 0, index, nm};
  };
  if (show & ShowAirports) {
    constexpr unsigned most = 40;
    NearAirport near[most];
    unsigned n = nearestAirports(latitude, longitude, near, capacity < most ? capacity : most, 0, true);
    for (unsigned i = 0; i < n; i++) offer(AirportPoint, near[i].index, near[i].nauticalMiles);
  }
  if (show & ShowNavaids)
    for (unsigned i = 0; i < navdata::navaidCount; i++) {
      const navdata::Navaid& n = navdata::navaids[i];
      offer(NavaidPoint, i, roughNm(latitude, longitude, n.latitude, n.longitude));
    }
  if (show & ShowFixes) {
    // A degree of latitude is 60 NM; the 24-bit latitude has 16777215 steps over 180 degrees.
    constexpr double stepsPerNm = 16777215.0 / 180 / 60;
    const int32_t here = int32_t(lround((latitude + 90) / 180 * 16777215));
    for (unsigned i = 0; i < navdata::fixCount; i++) {
      const navdata::Fix& f = navdata::fixes[i];
      int32_t lat = f.latitude[0] | f.latitude[1] << 8 | f.latitude[2] << 16;
      if (count == capacity && fabs(double(lat - here)) > out[count - 1].nauticalMiles * stepsPerNm) continue;
      offer(FixPoint, i, roughNm(latitude, longitude, fixLatitude(f), fixLongitude(f)));
    }
  }
  return count;
}
// The database record behind a navaid waypoint, or -1. The table is in order of ident; a stored waypoint keeps
// only its name, so its frequency and kind are found again here.
inline int findNavaid(const Waypoint& w) {
  if (w.kind != NavaidPoint) return -1;
  unsigned lo = 0, hi = navdata::navaidCount;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    if (strcmp(navdata::navaids[mid].ident, w.ident) < 0)
      lo = mid + 1;
    else
      hi = mid;
  }
  for (unsigned i = lo; i < navdata::navaidCount && !strcmp(navdata::navaids[i].ident, w.ident); i++)
    if (fabs(navdata::navaids[i].latitude - w.latitude) < .05 && fabs(navdata::navaids[i].longitude - w.longitude) < .05)
      return int(i);
  return -1;
}
// A navaid's name without its kind: navaidWaypoint writes "TORONTO VOR-DME", the list puts the kind beside it.
inline const char* navaidPlaceName(unsigned index) {
  return navdata::navaidNames + navdata::navaids[index].name;
}
// Where a place is from the nearest VOR a pilot can tune (VOR, VOR-DME or VORTAC; not an NDB, a DME alone or a
// military TACAN), as a fix is charted: the station, the true bearing from it and the distance. Within 100 NM,
// else index -1.
struct VorReference {
  int index = -1;
  float trueBearing = NAN, nauticalMiles = NAN;
};
inline VorReference vorReference(double latitude, double longitude) {
  VorReference r;
  float best = 100;
  for (unsigned i = 0; i < navdata::navaidCount; i++) {
    const navdata::Navaid& n = navdata::navaids[i];
    if (n.kind < 1 || n.kind > 3) continue;
    float nm = roughNm(latitude, longitude, n.latitude, n.longitude);
    if (nm < best) best = nm, r.index = int(i);
  }
  if (r.index < 0) return r;
  const navdata::Navaid& n = navdata::navaids[r.index];
  DirectLeg d = directLeg(n.latitude, n.longitude, latitude, longitude);
  r.trueBearing = float(d.trueBearing);
  r.nauticalMiles = float(d.nauticalMiles);
  return r;
}
// "N43°40.6' W079°37.8'": degrees and decimal minutes, as a GPS and a chart give a position. `deg` is the
// degree sign in the panel's fonts.
inline void formatPosition(char* out, size_t size, double latitude, double longitude, const char* deg) {
  auto part = [](double v, int& degrees, double& minutes) {
    double a = fabs(v);
    degrees = int(a);
    minutes = (a - degrees) * 60;
    if (minutes >= 59.95) degrees++, minutes = 0;  // So that 59.97' is never written 60.0'.
  };
  int latD, lonD;
  double latM, lonM;
  part(latitude, latD, latM);
  part(longitude, lonD, lonM);
  snprintf(out, size, "%c%02d%s%04.1f' %c%03d%s%04.1f'", latitude < 0 ? 'S' : 'N', latD, deg, latM, longitude < 0 ? 'W' : 'E',
           lonD, deg, lonM);
}

// ---- Lists ----------------------------------------------------------------------------------
// Most recent first, without duplicates. Returns the new count.
inline unsigned rememberWaypoint(Waypoint* list, unsigned count, unsigned capacity, const Waypoint& w) {
  unsigned at = 0;
  while (at < count && !sameWaypoint(list[at], w)) at++;
  if (at == count && count < capacity) count++;
  if (at >= capacity) at = capacity - 1;
  for (; at > 0; at--) list[at] = list[at - 1];
  list[0] = w;
  return count;
}
constexpr unsigned planCapacity = 12;
struct FlightPlan {
  Waypoint points[planCapacity];
  uint8_t count;
  bool add(const Waypoint& w) {
    if (count >= planCapacity || (count && sameWaypoint(points[count - 1], w))) return false;
    points[count++] = w;
    return true;
  }
  // Puts a waypoint in at `index`, the ones from there on moving down. Not when full, nor beside itself.
  bool insert(unsigned index, const Waypoint& w) {
    if (count >= planCapacity || index > count) return false;
    if ((index && sameWaypoint(points[index - 1], w)) || (index < count && sameWaypoint(points[index], w))) return false;
    for (unsigned i = count; i > index; i--) points[i] = points[i - 1];
    points[index] = w;
    count++;
    return true;
  }
  // The way home: the same waypoints, last first.
  void reverse() {
    for (unsigned i = 0, j = count ? count - 1u : 0; i < j; i++, j--) {
      Waypoint held = points[i];
      points[i] = points[j];
      points[j] = held;
    }
  }
  void remove(unsigned index) {
    if (index >= count) return;
    for (unsigned i = index; i + 1 < count; i++) points[i] = points[i + 1];
    count--;
  }
  // Moves a waypoint one place earlier (-1) or later (+1). Returns where it is now.
  unsigned move(unsigned index, int direction) {
    unsigned other = index + direction;
    if (index >= count || other >= count) return index;
    Waypoint held = points[index];
    points[index] = points[other];
    points[other] = held;
    return other;
  }
  float legNm(unsigned index) const {  // The leg that ends at this waypoint.
    if (!index || index >= count) return 0;
    return float(directLeg(points[index - 1].latitude, points[index - 1].longitude, points[index].latitude,
                           points[index].longitude)
                     .nauticalMiles);
  }
  float totalNm() const {
    float sum = 0;
    for (unsigned i = 1; i < count; i++) sum += legNm(i);
    return sum;
  }
};

// ---- The active leg -------------------------------------------------------------------------
// The leg being flown: a line over the ground from where it began to its waypoint.
struct ActiveLeg {
  bool active = false;
  bool originPending = false;  // Activated without a position: the leg starts at the first fix.
  bool direct = false;         // A direct-to: from where the aircraft was, not from the plan's last waypoint.
  Waypoint to{};
  double fromLatitude = 0, fromLongitude = 0;
  int8_t planIndex = -1;  // The plan waypoint this is, or -1 for a direct-to outside the plan.
  float lengthNm = 0;
};
struct LegGuidance {
  float nm = NAN;            // Straight to the waypoint.
  float bearing = NAN;       // True, to the waypoint.
  float desiredTrack = NAN;  // True course of the leg where the aircraft is abeam it.
  float crossTrackNm = NAN;  // Right of the leg is positive.
  float alongNm = NAN;       // Left to run along the leg. Negative once past the waypoint.
};
inline LegGuidance guideAlong(const ActiveLeg& leg, double latitude, double longitude) {
  LegGuidance g;
  DirectLeg to = directLeg(latitude, longitude, leg.to.latitude, leg.to.longitude);
  g.nm = float(to.nauticalMiles);
  g.bearing = float(to.trueBearing);
  DirectLeg course = directLeg(leg.fromLatitude, leg.fromLongitude, leg.to.latitude, leg.to.longitude);
  if (!(course.nauticalMiles > .05) || !isfinite(course.trueBearing)) {
    // No line to be off: the leg is the bearing to the waypoint.
    g.desiredTrack = g.bearing;
    g.crossTrackNm = 0;
    g.alongNm = g.nm;
    return g;
  }
  constexpr double rad = 0.017453292519943295, nmPerRadian = 6371008.8 / 1852.0;
  DirectLeg flown = directLeg(leg.fromLatitude, leg.fromLongitude, latitude, longitude);
  double d13 = flown.nauticalMiles / nmPerRadian;
  double off = isfinite(flown.trueBearing) ? (flown.trueBearing - course.trueBearing) * rad : 0;
  double cross = asin(fmax(-1, fmin(1, sin(d13) * sin(off))));
  double along = atan2(sin(d13) * cos(off), cos(d13));  // Along the leg from its start.
  g.crossTrackNm = float(cross * nmPerRadian);
  g.alongNm = float(course.nauticalMiles - along * nmPerRadian);
  // A great circle's course changes along it. Abeam the aircraft it is the bearing to the
  // waypoint, turned by the angle the cross-track error subtends there. Close to or past
  // the waypoint that angle is meaningless, and the course is the one the leg arrives on.
  if (g.alongNm > .3f && isfinite(g.bearing) && fabsf(g.crossTrackNm) < g.nm)
    g.desiredTrack = fmodf(g.bearing + asinf(g.crossTrackNm / g.nm) * 57.29578f + 360, 360);
  else
    g.desiredTrack = fmodf(
        float(directLeg(leg.to.latitude, leg.to.longitude, leg.fromLatitude, leg.fromLongitude).trueBearing) + 180, 360);
  return g;
}
// Distance before a waypoint at which to start the turn onto the next leg, so the turn ends
// on it: the radius of the turn the flight director flies, at standard rate within 12 to 25
// degrees of bank (FlightDirector::bankLimit), times tan(half the turn), and the second or so
// the bank takes to build. A 20 degree radius here put a 125 degree turn at 100 kt, flown at
// 16 degrees, 0.4 NM past the next leg. Turns up to 150 degrees are led in full, within 2 NM.
inline float turnLeadNm(float groundKt, float courseChange) {
  float v = groundKt * .514444f;
  float bank = fminf(fmaxf(atanf(v * .0523599f / 9.80665f), 12 * .0174533f), 25 * .0174533f);
  float radiusNm = v * v / (9.80665f * tanf(bank)) / 1852;
  float half = fminf(fabsf(remainderf(courseChange, 360)), 150) * .008726646f;
  float lead = radiusNm * tanf(half) + v * 1.5f / 1852 * (half > .05f);
  return lead < .15f ? .15f : lead > 2 ? 2 : lead;
}
// True when the active leg's waypoint has been reached and the plan has a next one.
inline bool legComplete(const ActiveLeg& leg, const LegGuidance& g, const FlightPlan& plan, float groundKt) {
  if (!leg.active || leg.planIndex < 0 || leg.planIndex + 1 >= plan.count || !isfinite(g.alongNm)) return false;
  const Waypoint& next = plan.points[leg.planIndex + 1];
  float nextCourse = float(directLeg(leg.to.latitude, leg.to.longitude, next.latitude, next.longitude).trueBearing);
  float change = isfinite(nextCourse) && isfinite(g.desiredTrack) ? nextCourse - g.desiredTrack : 0;
  return g.alongNm <= turnLeadNm(isfinite(groundKt) ? groundKt : 0, change);
}

// ---- North ----------------------------------------------------------------------------------
// Courses are shown the way the compass reads. Variation comes from the World Magnetic Model
// at the last known position. Until a position has ever been known, they are true and say so.
struct NorthReference {
  bool magnetic = false;
  float variation = 0;  // East positive.
  // The model's field at the position, uT: horizontal and down (FieldCheck). NAN without a position.
  float fieldHorizontalUt = NAN, fieldDownUt = NAN;
  float shown(float trueDegrees) const { return magnetic ? fmodf(trueDegrees - variation + 720, 360) : trueDegrees; }
  const char* suffix() const { return magnetic ? "" : " T"; }
};

// ---- Figures --------------------------------------------------------------------------------
// Height left over the field after a still-air glide, feet. Negative when out of reach.
inline float glideMarginFt(float altitudeFt, float fieldFt, float nauticalMiles, float glideRatio) {
  return altitudeFt - fieldFt - nauticalMiles * 6076.12f / glideRatio;
}
// Signed turn from the current track onto a bearing, degrees, right positive.
inline float turnTo(float bearing, float track) {
  return remainderf(bearing - track, 360);
}
// "4:51" under an hour, "1h12" beyond, "--" when unknown.
inline void formatDuration(char* out, size_t size, float minutes) {
  if (!isfinite(minutes) || minutes < 0 || minutes >= 6000) {
    snprintf(out, size, "--");
    return;
  }
  long seconds = lroundf(minutes * 60);
  if (seconds < 3600)
    snprintf(out, size, "%ld:%02ld", seconds / 60, seconds % 60);
  else
    snprintf(out, size, "%ldh%02ld", seconds / 3600, seconds / 60 % 60);
}
// Clock time after a delay, "14:52".
inline void formatArrival(char* out, size_t size, int hour, int minute, int second, float minutes) {
  long total = (hour * 3600L + minute * 60L + second + lroundf(minutes * 60)) % 86400;
  snprintf(out, size, "%02ld:%02ld", total / 3600, total / 60 % 60);
}
