#pragma once
// A visual approach to every runway of an airport in the pack, built on the panel from the runway itself: a
// path down to the threshold at the runway's own lights' angle where the pack knows it (the FAA's airport
// data), else 3 degrees, joined at the circuit's height. It flies as any coded approach does, so a field
// whose instrument approaches cannot be flown (Billy Bishop's: the plates' fixes are not placed twice over,
// tools/plates/network.py) still has a path to its runways, with the same calls.
//
// It is not a published procedure, and says so. No minimums: the approach is flown with the runway in sight.
// The path is checked against the obstacle file (the FAA's, 200 ft and taller) under a surface 1 degree below
// it, splayed 10 degrees either side of the centreline, as the FAA's surface for a runway's lights is: where
// an obstacle stands in it, the path is steepened a quarter of a degree at a time to 4.5 degrees, and the
// brief names the obstacle; where none clears it, the approach is listed and not flown. With the lights'
// angle known it is kept, which the lights were sited for, and an obstacle in the surface is only named.
// Ground, and anything under 200 ft (ships in a harbour), is not checked: the terrain alerts look ahead
// along the path as on any approach.
//
// The approach (ApproachType Visual, kind Special) and its legs are added to the airport's block as it is
// read, after the pack's own, so the pack's indices hold.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ApproachPack.h"

namespace visual {
using namespace approachpack;

constexpr float circuitFt = 1000;    // The final is joined at the circuit's height over the threshold.
constexpr float intermediateNm = 3;  // The intermediate fix, this far out from the final's.
constexpr float steepestDeg = 4.5f, stepDeg = .25f, standardDeg = 3;
constexpr float surfaceBelowDeg = 1, splay = .176f, surfaceHalfNm = .07f;  // tan 10 degrees; 400 ft.
constexpr float levelClearFt = 250;  // Under the level part, ahead of the final fix.
constexpr float feetPerNm = 6076.12f;

// The highest obstacle standing in the surface under a path of `angle` from a threshold (`thresholdFt`) out
// along `outbound` true for `finalNm` (descending) and on to `outerNm` (level at `levelFt`): how far it
// reaches above the surface, its top and distance. False when nothing does, or there is no obstacle file.
struct Penetration {
  float overFt = 0, topFt = 0, nm = 0;
};
inline bool obstacleIn(double latitude, double longitude, float outbound, float thresholdFt, float angle,
                       float finalNm, float outerNm, float levelFt, Penetration& worst, bool& checked) {
  const terrain::Obstacles* set = __atomic_load_n(&terrain::obstacleSet, __ATOMIC_ACQUIRE);
  checked = set && set->count;
  if (!checked) return false;
  const terrain::Obstacle* data = set->data;
  float band = (outerNm + 1) / 60;
  unsigned lo = 0, hi = set->count;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    if (data[mid].latitude < latitude - band)
      lo = mid + 1;
    else
      hi = mid;
  }
  float cosLat = cosf(float(latitude) * .0174533f), se = sinf(outbound * .0174533f),
        ce = cosf(outbound * .0174533f);
  float slope = tanf((angle - surfaceBelowDeg) * .0174533f) * feetPerNm;
  bool any = false;
  for (unsigned i = lo; i < set->count && data[i].latitude <= latitude + band; i++) {
    const terrain::Obstacle& o = data[i];
    float y = float(o.latitude - latitude) * 60,
          x = float(remainder(o.longitude - longitude, 360.0)) * 60 * cosLat;
    float along = x * se + y * ce, across = fabsf(x * ce - y * se);
    if (along <= 0 || along > outerNm || across > surfaceHalfNm + splay * along) continue;
    float topFt = float(o.top & 0x7fff);
    float surfaceFt = along <= finalNm ? thresholdFt + along * slope : levelFt - levelClearFt;
    float over = topFt - surfaceFt;
    if (over > 0 && (!any || over > worst.overFt)) {
      worst = {over, topFt, along};
      any = true;
    }
  }
  return any;
}

inline void put(char* out, size_t size, const char* text) {
  snprintf(out, size, "%s", text);
}

// Appends a visual approach for each runway end of `a` with a surveyed threshold and a course to the block, a
// new copy of it; `variation` (east positive) turns the runway's true course magnetic where the pack has no
// magnetic course. Leaves `a` as it was when there is nothing to add or no memory.
inline void addVisuals(Airport& a, float variation) {
  if (!a.data || !a.block) return;
  const BlockHeader& h = *a.block;
  struct Built {
    Approach approach;
    Leg legs[4];
    char name[24], fix[3][7], finalFix[16], missed[64], notes[200], missing[96], chart[96];
    uint16_t length;
  };
  constexpr unsigned most = 8;
  static Built built[most];
  unsigned n = 0;
  const PackAirport& e = a.entry();
  float airportVariation = e.variation10 ? e.variation10 / 10.f : variation;
  for (unsigned r = 0; r < h.runways && n < most && h.approaches + n < 255; r++) {
    const Runway& rw = a.runways[r];
    if ((rw.flags & EstimatedPosition) || rw.trueCourse10 == noCourse || rw.surface == Water ||
        (rw.lengthFt && rw.lengthFt < 1000))
      continue;
    char ident[5];
    name<4>(ident, rw.name);
    if (!*ident) continue;
    Built& b = built[n];
    b = Built{};
    float course = rw.trueCourse10 / 10.f, outbound = fmodf(course + 180, 360);
    float magnetic = rw.magneticCourse10 != noCourse ? rw.magneticCourse10 / 10.f
                                                     : fmodf(course - airportVariation + 720, 360);
    float thresholdFt = rw.thresholdFt ? rw.thresholdFt : e.elevationFt;
    bool lights = rw.vgsiAngle100 > 0;
    float angle = lights ? rw.vgsiAngle100 / 100.f : standardDeg;
    float tch = lights && rw.vgsiTchFt ? rw.vgsiTchFt : rw.tchFt ? rw.tchFt : 50;
    float levelFt = roundf((thresholdFt + circuitFt) / 10) * 10;
    float finalNm = 0, outerNm = 0;
    auto shape = [&] {
      finalNm = (levelFt - thresholdFt - tch) / (feetPerNm * tanf(angle * .0174533f));
      outerNm = finalNm + intermediateNm;
    };
    shape();
    Penetration worst, first;
    bool checked = false, blocked = false;
    bool hit = obstacleIn(rw.latitude, rw.longitude, outbound, thresholdFt, angle, finalNm, outerNm, levelFt,
                          worst, checked);
    first = worst;
    float wasAngle = angle;
    if (hit && !lights) {
      while (hit && angle + stepDeg <= steepestDeg + .001f) {
        angle += stepDeg;
        shape();
        worst = Penetration{};
        hit = obstacleIn(rw.latitude, rw.longitude, outbound, thresholdFt, angle, finalNm, outerNm, levelFt,
                         worst, checked);
      }
      blocked = hit;
    }
    // Where each point is: out along the runway's line from the threshold.
    auto at = [&](float nm, float& lat, float& lon) {
      lat = rw.latitude + nm * cosf(outbound * .0174533f) / 60;
      lon = rw.longitude + nm * sinf(outbound * .0174533f) / (60 * cosf(rw.latitude * .0174533f));
    };
    snprintf(b.name, sizeof(b.name), "VISUAL RWY %s", ident);
    snprintf(b.fix[0], 7, "IF%s", ident);
    snprintf(b.fix[1], 7, "FIN%s", ident);
    snprintf(b.fix[2], 7, "RW%s", ident);
    long missedFt = lroundf(ceilf((thresholdFt + circuitFt) / 100) * 100);
    snprintf(b.finalFix, sizeof(b.finalFix), "%s %ld", b.fix[1], lroundf(levelFt));
    snprintf(b.missed, sizeof(b.missed), "Climb on runway heading to %ld,%03ld.", missedFt / 1000,
             missedFt % 1000);
    if (missedFt < 1000) snprintf(b.missed, sizeof(b.missed), "Climb on runway heading to %ld.", missedFt);
    int16_t magnetic10 = int16_t(lroundf(magnetic * 10)) % 3600;
    const char* angleFrom = lights ? "the runway's lights' angle" : "a standard 3" DEG;
    char obstacle[96] = "";
    if (first.overFt > 0)
      snprintf(obstacle, sizeof(obstacle), " An obstacle %ld ft high stands %.1f NM out.",
               lroundf(first.topFt), first.nm);
    if (!checked)
      snprintf(b.notes, sizeof(b.notes),
               "Built from the runway, not a published procedure: %.2f" DEG
               " path, from %s, "
               "to %ld ft over the threshold. No obstacle file to check it against.",
               angle, angleFrom, lroundf(tch));
    else if (angle > wasAngle + .001f)
      snprintf(b.notes, sizeof(b.notes),
               "Built from the runway, not a published procedure: steepened to %.2f" DEG
               " "
               "over an obstacle %ld ft high %.1f NM out. Fly the runway's lights where they differ.",
               angle, lroundf(first.topFt), first.nm);
    else
      snprintf(b.notes, sizeof(b.notes),
               "Built from the runway, not a published procedure: %.2f" DEG
               " path, from %s, "
               "to %ld ft over the threshold.%s Fly the runway's lights where they differ.",
               angle, angleFrom, lroundf(tch), obstacle);
    // The profile's line: why the path is as steep as it is.
    if (angle > wasAngle + .001f || blocked)
      snprintf(b.chart, sizeof(b.chart), "Steeper than %.2f" DEG " for an obstacle %ld ft MSL %.1f NM out",
               wasAngle, lroundf(first.topFt), first.nm);
    else if (first.overFt > 0)
      snprintf(b.chart, sizeof(b.chart), "Obstacle %ld ft MSL %.1f NM out: the lights' path is kept",
               lroundf(first.topFt), first.nm);
    if (blocked)
      snprintf(b.missing, sizeof(b.missing),
               "No path to fly: an obstacle %ld ft high %.1f NM out stands under even %.1f" DEG,
               lroundf(first.topFt), first.nm, steepestDeg);
    Approach& p = b.approach;
    snprintf(p.ident, sizeof(p.ident), "VIS%s", ident);
    p.type = Visual;
    p.kind = Special;
    p.runway = int8_t(r);
    p.flags = blocked ? 0 : Coded | VerticalPath;
    p.finalCourse10 = uint16_t(magnetic10);
    p.pathAngle100 = uint16_t(lroundf(angle * 100));
    p.tchFt = uint8_t(tch);
    p.coldTemperatureC = 127;
    p.tdzeFt = rw.tdzeFt != -32768 ? rw.tdzeFt : int16_t(lroundf(thresholdFt));
    p.elevationFt = e.elevationFt;
    p.finalCount = blocked ? 0 : 3;
    p.missedCount = blocked ? 0 : 1;
    p.landingFt = rw.landingFt ? rw.landingFt : rw.lengthFt;
    p.approachLights = rw.approachLights;
    b.length = rw.lengthFt;
    float lat, lon;
    float distances[3] = {outerNm, finalNm, 0};
    for (int k = 0; k < 3; k++) {
      Leg& l = b.legs[k];
      at(distances[k], lat, lon);
      l.latitude = lat;
      l.longitude = lon;
      memcpy(l.fix, b.fix[k], 6);
      l.pathTerm = k ? TF : IF;
      l.roles = k == 0 ? IntermediateFix : k == 1 ? FinalFix : MissedPoint;
      l.course10 = k ? magnetic10 : -1;
      l.length10 = uint16_t(lroundf((k ? distances[k - 1] - distances[k] : 0) * 10));
      l.altitude1 = int16_t(k < 2 ? lroundf(levelFt) : lroundf(thresholdFt + tch));
      l.altitude2 = noAltitude;
      l.altitudeKind = k < 2 ? '+' : '@';
      l.pathAngle100 = k == 2 ? -int16_t(lroundf(angle * 100)) : 0;
      l.centerLatitude = l.centerLongitude = NAN;
    }
    Leg& m = b.legs[3];
    m.latitude = m.longitude = m.centerLatitude = m.centerLongitude = NAN;
    m.pathTerm = CA;
    m.roles = MissedStart;
    m.course10 = magnetic10;
    m.altitude1 = int16_t(missedFt);
    m.altitude2 = noAltitude;
    m.altitudeKind = '+';
    n++;
  }
  if (!n) return;
  // Longest runway first: the one a pilot would pick with the wind calm.
  for (unsigned i = 1; i < n; i++)
    for (unsigned j = i; j > 0 && built[j].length > built[j - 1].length; j--) {
      Built t = built[j];
      built[j] = built[j - 1];
      built[j - 1] = t;
    }
  // The new block: the arrays in their order, each with the visuals' after the pack's, then the strings.
  unsigned legs = 0;
  for (unsigned i = 0; i < n; i++) legs += built[i].approach.finalCount + built[i].approach.missedCount;
  size_t extraStrings = 0;
  for (unsigned i = 0; i < n; i++) {
    const Built& b = built[i];
    extraStrings += strlen(b.name) + strlen(b.finalFix) + strlen(b.missed) + strlen(b.notes) +
                    strlen(b.missing) + strlen(b.chart) + 6;
  }
  BlockHeader nh = h;
  nh.approaches = uint16_t(h.approaches + n);
  nh.legs = uint16_t(h.legs + legs);
  uint32_t arrays = sizeof(BlockHeader) + h.runways * sizeof(Runway) + nh.approaches * sizeof(Approach) +
                    h.transitions * sizeof(Transition) + nh.legs * sizeof(Leg) +
                    h.minimums * sizeof(Minimum) + h.frequencies * sizeof(Frequency) + h.msas * sizeof(Msa) +
                    h.comms * sizeof(Frequency);
  arrays = (arrays + 3) & ~3u;
  uint32_t stringsSize = uint32_t(a.stringsSize + extraStrings);
  uint32_t size = arrays + stringsSize;
  uint8_t* data = static_cast<uint8_t*>(malloc(size));  // As load() reads a block: release() frees it.
  if (!data) return;
  memset(data, 0, size);
  uint8_t* w = data + sizeof(BlockHeader);
  auto copy = [&](const void* from, size_t bytes) {
    memcpy(w, from, bytes);
    w += bytes;
  };
  copy(a.runways, h.runways * sizeof(Runway));
  copy(a.approaches, h.approaches * sizeof(Approach));
  Approach* added = reinterpret_cast<Approach*>(w);
  w += n * sizeof(Approach);
  copy(a.transitions, h.transitions * sizeof(Transition));
  copy(a.legs, h.legs * sizeof(Leg));
  Leg* addedLegs = reinterpret_cast<Leg*>(w);
  w += legs * sizeof(Leg);
  copy(a.minimums, h.minimums * sizeof(Minimum));
  copy(a.frequencies, h.frequencies * sizeof(Frequency));
  copy(a.msas, h.msas * sizeof(Msa));
  copy(a.comms, h.comms * sizeof(Frequency));
  char* strings = reinterpret_cast<char*>(data + arrays);
  memcpy(strings, a.strings, a.stringsSize);
  uint32_t at = a.stringsSize;
  auto string = [&](const char* text) -> uint16_t {
    if (!*text || at > 0xFFFF) return 0;
    uint16_t offset = uint16_t(at);
    size_t length = strlen(text) + 1;
    memcpy(strings + at, text, length);
    at += uint32_t(length);
    return offset;
  };
  unsigned legAt = h.legs;
  for (unsigned i = 0; i < n; i++) {
    Built& b = built[i];
    Approach p = b.approach;
    p.name = string(b.name);
    p.finalFix = string(b.finalFix);
    p.missedText = string(b.missed);
    p.notes = string(b.notes);
    p.missing = string(b.missing);
    p.chartNotes = string(b.chart);
    p.finalFirst = uint16_t(legAt);
    p.transitionFirst = 0;
    p.minimumFirst = 0;
    p.frequencyFirst = 0;
    added[i] = p;
    for (unsigned k = 0; k < unsigned(p.finalCount + p.missedCount); k++)
      addedLegs[legAt - h.legs + k] = b.legs[k];
    legAt += p.finalCount + p.missedCount;
  }
  nh.stringsOffset = arrays;
  nh.stringsSize = at;
  memcpy(data, &nh, sizeof(nh));
  int index = a.index;
  a.release();
  a.index = index;
  a.data = data;
  a.size = arrays + at;
  if (!view(a)) a.release();
}
}  // namespace visual
