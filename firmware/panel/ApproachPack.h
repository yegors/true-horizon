#pragma once
// Reads the approach pack that tools/plates/pack.py writes to the card as <root>/approach/approaches.bin:
// the coded legs of every US approach (FAA CIFP), and what was read off the plates (briefing strip,
// minimums, missed approach in words, equipment) for the US plates that were synced and for the NAV CANADA
// CAP. The two files change together: a layout change here is a VERSION change there.
//
// The card is not trusted. Every count, offset and string is checked against the block it is in before it
// is used, and an airport whose block does not add up is not offered at all.
//
// Layout, little-endian, every record a multiple of 4 bytes:
//   Header (64), then one PackAirport (32) per airport sorted by ident, then the airport blocks.
//   A block: BlockHeader (28), then its runways, approaches, transitions, legs, minimums, frequencies, MSAs and
//   the airport's own frequencies, one array after another in that order, then its strings (NUL-separated,
//   offset 0 is "").
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace approachpack {
constexpr uint32_t version = 3;

struct Header {
  char magic[8];  // "GNCAPCH\0"
  uint32_t version, airportCount, indexOffset, fileSize;
  char faaCycle[8];    // CIFP cycle, "2612"; "" without US data.
  char capEdition[8];  // NAV CANADA CAP edition read, "2611"; "" without.
  char built[16];
  uint8_t spare[8];
};
static_assert(sizeof(Header) == 64, "Header layout");

enum AirportFlags : uint8_t { HasCoded = 1, HasBrief = 2, Canadian = 4 };
struct PackAirport {
  char ident[8];
  float latitude, longitude;
  int16_t elevationFt;
  uint8_t approachCount, flags;
  uint32_t offset, size;
  uint8_t runwayCount, msaCount;
  int16_t variation10;  // East positive, tenths of a degree: CIFP's, or the CAP plate's VAR. 0 when unknown.
};
static_assert(sizeof(PackAirport) == 32, "PackAirport layout");

struct BlockHeader {
  uint16_t runways, approaches, transitions, legs, minimums, frequencies, msas, comms;
  uint16_t name, spare;  // The airport's name, as a string of the block.
  uint32_t stringsOffset, stringsSize;
};
static_assert(sizeof(BlockHeader) == 28, "BlockHeader layout");

constexpr uint16_t noCourse = 0xFFFF;
struct Runway {
  char name[4];               // "16R", not terminated when 4 long.
  float latitude, longitude;  // Threshold; with EstimatedPosition, the aerodrome's reference point.
  int16_t thresholdFt;
  uint16_t trueCourse10, magneticCourse10;  // noCourse when unknown.
  uint16_t lengthFt, displacedFt;
  uint8_t tchFt;
  uint8_t flags;  // RunwayFlags
  // As the plates' airport sketch prints it, else the FAA's airport data (NASR), else OurAirports.
  uint16_t widthFt, landingFt;  // Landing distance available. 0 unknown.
  int16_t tdzeFt;               // -32768 unknown.
  uint16_t vgsi;                // "PAPI-4L": a string of the block, 0 none known.
  uint16_t vgsiAngle100;        // 300 = 3.00 degrees. 0 unknown.
  uint16_t approachLights;      // "MALSR": a string of the block.
  uint8_t vgsiTchFt, surface, lights, spare;  // Surface, RunwayLights.
};
static_assert(sizeof(Runway) == 40, "Runway layout");
enum RunwayFlags : uint8_t { EstimatedPosition = 1 };
enum Surface : uint8_t { UnknownSurface, Asphalt, Concrete, AsphaltConcrete, Turf, Gravel, Dirt, Water, Snow, OtherSurface };
// Edge lights in the low three bits: 1 high, 2 medium, 3 low intensity, 4 lit (intensity unknown).
enum RunwayLights : uint8_t { EdgeLights = 7, HighEdge = 1, MediumEdge = 2, LowEdge = 3, LitEdge = 4, Reil = 8,
                              TouchdownZone = 16, Centreline = 32, PilotControlled = 64 };

// Visual is never in the pack: the panel builds one from each runway (VisualApproach.h).
enum ApproachType : uint8_t { OtherType, Ils, Loc, LocBackCourse, Rnav, RnavRnp, Vor, VorDme, Ndb, NdbDme, Lda, Sdf, Gps,
                              Gls, Tacan, Visual };
enum ApproachKind : uint8_t { Instrument, Special };
enum ApproachFlags : uint8_t {
  Coded = 1,           // Legs: from CIFP, or read off the CAP plate with every fix of the final placed twice over.
  // 2 is free: it marked a final built from the course alone, which version 3 no longer packs.
  Briefed = 4,         // Briefing, minimums and missed approach read off the plate.
  CopterOnly = 8,
  NeedsAuthorization = 16,  // RNP AR, SA CAT and CAT II/III: not for this aircraft.
  VerticalPath = 32,   // A glidepath or descent angle is known.
  CirclingOnly = 64,   // No runway: circle to land.
  FromCap = 128,       // NAV CANADA plate.
};
struct Approach {
  char ident[8];           // CIFP ident ("I16RZ"), or the CAP chart number. Not terminated when 8 long.
  uint16_t name;           // "ILS Z OR LOC Z RWY 16R"
  uint8_t type, kind;
  int8_t runway;           // Into the runways, or -1.
  uint8_t flags;
  uint16_t finalCourse10;  // Magnetic, as printed. noCourse when unknown.
  uint16_t pathAngle100;   // 300 = 3.00 degrees. 0 none.
  uint8_t tchFt;
  int8_t coldTemperatureC;  // 127 none.
  int16_t tdzeFt, elevationFt;  // -32768 unknown.
  uint16_t finalFirst;     // Final legs, then the missed approach's, one after another.
  uint8_t finalCount, missedCount;
  uint16_t transitionFirst;
  uint8_t transitionCount, minimumCount;
  uint16_t minimumFirst, frequencyFirst;
  uint8_t frequencyCount, chartFlags;  // ChartFlags
  uint16_t missedText, notes, needs;
  uint16_t navFrequency;   // VHF: MHz x 100 (10930). NDB: kHz | 0x8000. 0 none.
  char navIdent[6];
  uint16_t approachId;     // WAAS approach id "W16A".
  uint16_t climbFtPerNm;   // Missed approach climb gradient, 0 standard.
  uint32_t waasChannel;
  uint32_t equipment;      // Needs bits, below.
  uint16_t finalFix;       // "JUGBA 3000": the fix where the final starts and its altitude.
  uint16_t landingFt, safeAltitudeFt;
  uint16_t missing;         // A CAP approach without legs: what was not read with certainty, in words. "" else.
  uint16_t amendment;       // "Amdt 1A 01FEB18"
  uint16_t approachLights;  // "MALSR", from the plate's strip.
  uint16_t chartNotes;      // Notes printed in the plan view and the profile, one string, " | " between them.
  uint16_t fafToMap10;      // NM x 10, the plate's timing table. 0 none printed.
};
static_assert(sizeof(Approach) == 80, "Approach layout");
enum ChartFlags : uint8_t { AlternateNa = 1, AlternateNonstandard = 2, TakeoffNonstandard = 4 };
// The top three bits of chartFlags: how many of the plate's fixes ahead of the final as flown are packed just
// before its legs, the last of them one the figures do not place. By name and altitude, a position only where
// placed: listed, never flown to.
constexpr unsigned unplacedShift = 5;
inline unsigned unplacedCount(const Approach& p) { return p.chartFlags >> unplacedShift; }
enum Needs : uint32_t { NeedsGps = 1, NeedsDme = 2, NeedsAdf = 4, NeedsRadar = 8, NeedsVor = 16, NeedsLocalizer = 32,
                        NeedsRnpAr = 64, NeedsRf = 128, NeedsBaroVnav = 256, NeedsTacan = 512, NeedsGbas = 1024,
                        NeedsHelicopter = 2048 };

struct Transition {
  char name[6];
  uint16_t legFirst, approach;
  uint8_t legCount, spare;
};
static_assert(sizeof(Transition) == 12, "Transition layout");

// ARINC 424 path terminators, in the order pack.py numbers them.
enum PathTerm : uint8_t { IF, TF, CF, DF, FA, FC, FD, FM, CA, CD, CI, CR, RF, AF, VA, VD, VI, VM, VR, PT, HA, HF, HM,  // PT is ARINC PI, the procedure turn: Arduino.h owns PI.
                          UnknownLeg = 255 };
enum LegRoles : uint8_t { InitialFix = 1, IntermediateFix = 2, FinalFix = 4, MissedPoint = 8, MissedStart = 16,
                          FlyOver = 32, TurnLeft = 64, TurnRight = 128 };
constexpr int16_t noAltitude = -32768;
struct Leg {
  float latitude, longitude;  // NAN when the leg ends at no fix (course to an altitude, heading to intercept).
  char fix[6];
  uint8_t pathTerm, roles;
  int16_t course10;           // Magnetic; -1 none.
  uint16_t length10;          // NM x 10, or minutes x 10 for a timed hold.
  int16_t altitude1, altitude2;  // Feet, noAltitude when none.
  uint8_t altitudeKind;       // '+' at or above, '-' at or below, '@' at, 'B' between (altitude2 lower), others.
  uint8_t speedKt;            // 0 none.
  int16_t pathAngle100;       // -300 on the leg into the runway: the descent angle. 0 none.
  uint16_t rnp1000;           // 300 = RNP 0.3. 0 none.
  uint16_t radius100;         // Arc legs: NM x 100. A hold: 1 when timed, its length10 then minutes.
  float centerLatitude, centerLongitude;  // RF: the arc's centre. AF: the DME's. NAN otherwise.
};
static_assert(sizeof(Leg) == 40, "Leg layout");

struct Minimum {
  uint16_t label;     // "S-ILS 16R", "LPV DA", "CIRCLING"
  uint8_t kind;       // 0 decision altitude, 1 minimum descent altitude.
  uint8_t spare;
  int16_t altitude[4];    // Category A..D: feet; 0 none, -1 not authorized.
  uint16_t visibility[4]; // Statute miles x 100; with 0x8000 set, RVR in hundreds of feet.
};
static_assert(sizeof(Minimum) == 20, "Minimum layout");

struct Frequency {
  uint16_t name;
  uint16_t khz;   // Above 100 MHz: 133.600 is 33600.
  uint8_t flags;  // 1 CTAF, 2 part-time.
  uint8_t kind;   // CommKind
  uint16_t khz2;  // A second frequency, 0 none.
};
enum CommKind : uint8_t { OtherComm, Atis, Clearance, Ground, Tower, ApproachControl, Departure, Ctaf, Unicom, Weather,
                          CentreControl, Radio };
static_assert(sizeof(Frequency) == 8, "Frequency layout");

struct Msa {
  char center[6];
  uint8_t radiusNm, sectorCount;
  float latitude, longitude;
  uint16_t from[4];      // Bearing each sector starts at, degrees (magnetic unless trueBearings).
  uint16_t altitudeFt[4];
  uint8_t trueBearings;
  uint8_t spare[3];
};
static_assert(sizeof(Msa) == 36, "Msa layout");

// ---- The open pack ------------------------------------------------------------------------------
struct Pack {
  Header header{};
  PackAirport* airports = nullptr;
  uint32_t count = 0;
  char path[256] = "";
  bool open = false;
};
inline Pack pack;

inline uint32_t closings = 0;  // Counts packs let go of: what was read from one is stale after.
inline void close() {
  free(pack.airports);
  pack = Pack{};
  closings++;
}
// Reads the header and the index. False when there is no pack under `root` or not one this firmware reads.
inline bool open(const char* root) {
  close();
  if (snprintf(pack.path, sizeof(pack.path), "%s/approach/approaches.bin", root) >= int(sizeof(pack.path))) return false;
  FILE* f = fopen(pack.path, "rb");
  if (!f) return false;
  bool ok = fread(&pack.header, sizeof(Header), 1, f) == 1 && !memcmp(pack.header.magic, "GNCAPCH", 8) &&
            pack.header.version == version && pack.header.airportCount > 0 && pack.header.airportCount < 100000 &&
            pack.header.indexOffset == sizeof(Header);
  if (ok) {
    pack.airports = static_cast<PackAirport*>(malloc(sizeof(PackAirport) * pack.header.airportCount));
    ok = pack.airports && fread(pack.airports, sizeof(PackAirport), pack.header.airportCount, f) == pack.header.airportCount;
  }
  fclose(f);
  if (!ok) {
    close();
    return false;
  }
  pack.count = pack.header.airportCount;
  uint32_t end = sizeof(Header) + sizeof(PackAirport) * pack.count;
  for (uint32_t i = 0; i < pack.count; i++) {
    PackAirport& a = pack.airports[i];
    a.ident[7] = 0;
    // A block outside the file, or too small to hold its own header, is never read.
    if (a.offset < end || a.size < sizeof(BlockHeader) || a.size > (1u << 22) || a.offset + a.size > pack.header.fileSize ||
        !(fabsf(a.latitude) <= 90) || !(fabsf(a.longitude) <= 180))
      a.approachCount = 0;
  }
  pack.header.faaCycle[7] = pack.header.capEdition[7] = pack.header.built[15] = 0;
  __atomic_store_n(&pack.open, true, __ATOMIC_RELEASE);  // Last: the display reads the pack from another task.
  return true;
}
// The airport's place in the index, or -1.
inline int find(const char* ident) {
  int lo = 0, hi = int(pack.count) - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    int order = strncmp(pack.airports[mid].ident, ident, 8);
    if (!order) return pack.airports[mid].approachCount ? mid : -1;
    if (order < 0)
      lo = mid + 1;
    else
      hi = mid - 1;
  }
  return -1;
}

// ---- One airport's block, read into memory ------------------------------------------------------
struct Airport {
  int index = -1;
  uint8_t* data = nullptr;
  uint32_t size = 0;
  const BlockHeader* block = nullptr;
  const Runway* runways = nullptr;
  const Approach* approaches = nullptr;
  const Transition* transitions = nullptr;
  const Leg* legs = nullptr;
  const Minimum* minimums = nullptr;
  const Frequency* frequencies = nullptr;
  const Msa* msas = nullptr;
  const Frequency* comms = nullptr;  // The airport's own, beside each approach's from its plate.
  const char* strings = nullptr;
  uint32_t stringsSize = 0;
  bool usable[256] = {};  // Per approach: its legs, minimums and strings are all inside the block.

  const PackAirport& entry() const { return pack.airports[index]; }
  // A string of the block; "" for one that is not there.
  const char* text(uint16_t offset) const { return offset < stringsSize ? strings + offset : ""; }
  const char* name() const { return block ? text(block->name) : ""; }
  void release() {
    free(data);
    *this = Airport{};
  }
};

// Checks the block and points the arrays into it. False leaves `a` empty.
inline bool view(Airport& a) {
  const uint32_t size = a.size;
  if (size < sizeof(BlockHeader)) return false;
  a.block = reinterpret_cast<const BlockHeader*>(a.data);
  const BlockHeader& h = *a.block;
  uint64_t at = sizeof(BlockHeader);
  auto take = [&](uint32_t count, uint32_t each) -> const uint8_t* {
    const uint8_t* p = a.data + at;
    at += uint64_t(count) * each;
    return p;
  };
  a.runways = reinterpret_cast<const Runway*>(take(h.runways, sizeof(Runway)));
  a.approaches = reinterpret_cast<const Approach*>(take(h.approaches, sizeof(Approach)));
  a.transitions = reinterpret_cast<const Transition*>(take(h.transitions, sizeof(Transition)));
  a.legs = reinterpret_cast<const Leg*>(take(h.legs, sizeof(Leg)));
  a.minimums = reinterpret_cast<const Minimum*>(take(h.minimums, sizeof(Minimum)));
  a.frequencies = reinterpret_cast<const Frequency*>(take(h.frequencies, sizeof(Frequency)));
  a.msas = reinterpret_cast<const Msa*>(take(h.msas, sizeof(Msa)));
  a.comms = reinterpret_cast<const Frequency*>(take(h.comms, sizeof(Frequency)));
  if (at > h.stringsOffset || uint64_t(h.stringsOffset) + h.stringsSize > size || !h.stringsSize ||
      h.approaches > 255)
    return false;
  a.strings = reinterpret_cast<const char*>(a.data + h.stringsOffset);
  a.stringsSize = h.stringsSize;
  if (a.strings[a.stringsSize - 1]) return false;  // The last string must end inside the table.
  // Names are fixed-size and may fill their field: terminate a copy when shown, never trust them.
  bool any = false;
  for (unsigned i = 0; i < h.approaches; i++) {
    const Approach& p = a.approaches[i];
    bool ok = uint32_t(p.finalFirst) + p.finalCount + p.missedCount <= h.legs && unplacedCount(p) <= p.finalFirst &&
              uint32_t(p.transitionFirst) + p.transitionCount <= h.transitions &&
              uint32_t(p.minimumFirst) + p.minimumCount <= h.minimums &&
              uint32_t(p.frequencyFirst) + p.frequencyCount <= h.frequencies && (p.runway < int(h.runways));
    for (unsigned t = 0; ok && t < p.transitionCount; t++) {
      const Transition& tr = a.transitions[p.transitionFirst + t];
      ok = uint32_t(tr.legFirst) + tr.legCount <= h.legs;
    }
    a.usable[i] = ok;
    any |= ok;
  }
  return any;
}

// Reads airport `index` of the pack. False (and `a` empty) when it cannot be read or does not check out.
inline bool load(int index, Airport& a) {
  a.release();
  if (!pack.open || index < 0 || uint32_t(index) >= pack.count || !pack.airports[index].approachCount) return false;
  const PackAirport& e = pack.airports[index];
  FILE* f = fopen(pack.path, "rb");
  if (!f) return false;
  a.data = static_cast<uint8_t*>(malloc(e.size));
  // In 4 KB pieces: the card's host is shared with the pod radio, and one long read would hold it.
  bool ok = a.data && !fseek(f, long(e.offset), SEEK_SET);
  for (uint32_t at = 0; ok && at < e.size; at += 4096) {
    uint32_t n = e.size - at < 4096 ? e.size - at : 4096;
    ok = fread(a.data + at, 1, n, f) == n;
  }
  fclose(f);
  a.index = index;
  a.size = e.size;
  if (!ok || !view(a)) {
    a.release();
    return false;
  }
  return true;
}

// The pack's airports nearest a position, nearest first. Flat-earth distances, as Navigation.h ranks them.
struct Near {
  uint16_t index;
  float nauticalMiles;
};
inline unsigned nearest(double latitude, double longitude, Near* out, unsigned capacity, float withinNm = 400) {
  unsigned n = 0;
  float cosLat = cosf(float(latitude) * .0174533f);
  for (uint32_t i = 0; i < pack.count && capacity; i++) {
    const PackAirport& a = pack.airports[i];
    if (!a.approachCount) continue;
    float dy = float(a.latitude - latitude) * 60;
    if (fabsf(dy) > withinNm) continue;
    float dx = float(remainder(a.longitude - longitude, 360.0)) * 60 * cosLat;
    float nm = sqrtf(dx * dx + dy * dy);
    if (nm > withinNm || (n == capacity && nm >= out[n - 1].nauticalMiles)) continue;
    unsigned at = n < capacity ? n++ : n - 1;
    while (at > 0 && out[at - 1].nauticalMiles > nm) {
      out[at] = out[at - 1];
      at--;
    }
    out[at] = Near{uint16_t(i), nm};
  }
  return n;
}

// ---- Words for the panel -------------------------------------------------------------------------
// A fixed-size name as a terminated string.
template <size_t N>
inline void name(char (&out)[N + 1], const char (&field)[N]) {
  memcpy(out, field, N);
  out[N] = 0;
}
inline const char* typeName(uint8_t type) {
  static const char* const names[] = {"",    "ILS",     "LOC", "LOC BC", "RNAV", "RNP", "VOR",   "VOR/DME",
                                      "NDB", "NDB/DME", "LDA", "SDF",    "GPS",  "GLS", "TACAN", "VISUAL"};
  return type < sizeof(names) / sizeof(*names) ? names[type] : "";
}
// "1 3/4", "1/2", "RVR 1800" or "" for a visibility code.
inline void formatVisibility(char* out, size_t size, uint16_t code) {
  if (!code) {
    snprintf(out, size, "%s", "");
  } else if (code & 0x8000) {
    snprintf(out, size, "RVR %u", unsigned(code & 0x7FFF) * 100);
  } else {
    unsigned whole = code / 100, part = code % 100;
    const char* fraction = part == 25 ? "1/4" : part == 50 ? "1/2" : part == 75 ? "3/4" : part == 13 ? "1/8" :
                           part == 38 ? "3/8" : part == 63 ? "5/8" : part == 88 ? "7/8" : nullptr;
    if (!part)
      snprintf(out, size, "%u", whole);
    else if (fraction && whole)
      snprintf(out, size, "%u %s", whole, fraction);
    else if (fraction)
      snprintf(out, size, "%s", fraction);
    else
      snprintf(out, size, "%.2f", code / 100.0);
  }
}
}  // namespace approachpack
