#pragma once
// An instrument approach as the panel flies it: the coded legs of the pack turned into steps over the
// ground, the step being flown and its guidance, the vertical path on the final, the minimums for the
// aircraft's category, and the missed approach. Nothing here draws or reads a sensor.
//
// This is guidance for a pilot whose avionics have failed, from a GPS position and GPS or baro altitude:
// it is not a certified navigator. The panel says so.
//
// Geometry is flat: each procedure is worked in nautical miles east and north of its airport, which is
// good to a few metres over the 30 miles an approach spans. Courses are true inside; the pack's courses
// are magnetic as printed, turned true with the variation they were charted with (CIFP's, for the US) or
// the World Magnetic Model's (Canada, where the pack has none).
//
// A coded approach is flown leg by leg: fixes, courses to an altitude, headings to intercept, arcs and
// holds. Its legs come from CIFP (US) or were read off the CAP plate (Canada, tools/plates/procedure.py);
// a Canadian approach whose fixes could not all be placed has no legs and is not flown.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ApproachPack.h"

namespace approach {
using namespace approachpack;

constexpr unsigned maxSteps = 64;
constexpr float feetPerNm = 6076.12f;
enum StepKind : uint8_t {
  ToFix,             // To a fix, on the line from the previous one (or on a coded course through it).
  CourseToAltitude,  // A course until an altitude, then the next step.
  Intercept,         // A heading until the next step's course is met.
  CourseOnly,        // A course until the pilot says otherwise: "expect vectors", "fly heading".
  Arc,               // Around a centre to a fix: RF and DME arcs.
  Hold,              // A racetrack at a fix.
};
struct Step {
  StepKind kind = ToFix;
  uint8_t pathTerm = 0, roles = 0;
  char fix[7] = "";
  float x = NAN, y = NAN;     // The fix, NM east and north of the airport. NAN without one.
  float course = NAN;         // True degrees: the course into the fix, the course to fly, a hold's inbound.
  float cx = NAN, cy = NAN, radius = NAN;  // Arcs.
  bool right = true;          // An arc's or a hold's turns.
  int16_t altitude1 = noAltitude, altitude2 = noAltitude;
  char altitudeKind = 0;
  float holdLegNm = 0, holdMinutes = 0;
  bool missed = false;
  bool lineFromPrevious = false;  // TF: the line runs from the previous fix.
};

struct Procedure {
  double latitude = 0, longitude = 0;  // The airport: the origin of x and y.
  float cosLatitude = 1;
  float variation = 0;     // East positive: what was added to every magnetic course.
  Step steps[maxSteps];
  uint8_t count = 0;
  int8_t finalFix = -1, missedPoint = -1, missedFirst = -1;
  float pathAngle = 0;     // Degrees, 0 when the final has no vertical path.
  float tx = NAN, ty = NAN;      // The threshold. NAN when circling.
  float thresholdCrossFt = NAN;  // Altitude the path crosses the threshold at: its elevation plus TCH.
  float finalCourse = NAN;       // True.
  float fieldFt = NAN;           // Touchdown zone, else threshold, else aerodrome elevation.
  bool approximate = false, coded = false, advisoryPath = false;
  // A visual approach (VisualApproach.h): joined off the circuit, by a base leg to the final fix, not from
  // out along the final.
  bool circuitJoin = false;
  char name[48] = "", airport[8] = "", runway[5] = "";

  // Position to the procedure's plane and back.
  void toPlane(double lat, double lon, float& x, float& y) const {
    y = float(lat - latitude) * 60;
    x = float(remainder(lon - longitude, 360.0)) * 60 * cosLatitude;
  }
  void toEarth(float x, float y, double& lat, double& lon) const {
    lat = latitude + y / 60.0;
    lon = longitude + x / (60.0 * cosLatitude);
  }
};

inline float wrap360(float degrees) {
  float d = fmodf(degrees, 360);
  return d < 0 ? d + 360 : d;
}
inline float bearingOf(float dx, float dy) { return wrap360(atan2f(dx, dy) * 57.29578f); }
inline float sinDeg(float d) { return sinf(d * .0174533f); }
inline float cosDeg(float d) { return cosf(d * .0174533f); }

// The lowest altitude a constraint allows, which is the one to descend to: "at or above 3000" is 3000,
// "between 4000 and 3000" is 3000. NAN when the step has none.
inline float floorOf(const Step& s) {
  if (s.altitude1 == noAltitude) return NAN;
  if (s.altitudeKind == 'B' && s.altitude2 != noAltitude) return fminf(s.altitude1, s.altitude2);
  if ((s.altitudeKind == 'J' || s.altitudeKind == 'H' || s.altitudeKind == 'I') && s.altitude2 != noAltitude)
    return s.altitude2;  // Glideslope intercept and final fix codes: altitude2 is the one at the fix.
  return s.altitude1;
}

// ---- Minimums -----------------------------------------------------------------------------------
struct Minimums {
  float altitudeFt = NAN;
  bool decision = false;  // DA: decide there. MDA: level there until the missed approach point.
  uint16_t visibility = 0;
  char label[24] = "";
};
// The minimums for a category (0..3 for A..D). With a vertical path flown the first decision-altitude
// line is used (S-ILS, LPV); otherwise the first straight-in descent altitude, else circling.
inline Minimums chooseMinimums(const Airport& a, const Approach& p, unsigned category, bool vertical) {
  Minimums m;
  if (category > 3) category = 3;
  for (int pass = 0; pass < 3 && !isfinite(m.altitudeFt); pass++) {
    for (unsigned i = 0; i < p.minimumCount; i++) {
      const Minimum& row = a.minimums[p.minimumFirst + i];
      int16_t alt = row.altitude[category];
      if (alt <= 0) continue;
      const char* label = a.text(row.label);
      bool circling = strstr(label, "CIRCL") != nullptr;
      bool take = pass == 0 ? vertical && row.kind == 0 : pass == 1 ? row.kind == 1 && !circling : true;
      if (!take) continue;
      m.altitudeFt = alt;
      m.decision = row.kind == 0;
      m.visibility = row.visibility[category];
      snprintf(m.label, sizeof(m.label), "%s", label);
      break;
    }
  }
  return m;
}

// ---- Building -----------------------------------------------------------------------------------
inline bool addStep(Procedure& p, const Step& s) {
  if (p.count >= maxSteps) return false;
  // The transition ends at the fix the final starts at: one step, not two.
  if (p.count && s.kind == ToFix && s.pathTerm == IF) {
    const Step& last = p.steps[p.count - 1];
    if (last.kind == ToFix && !strcmp(last.fix, s.fix)) {
      p.steps[p.count - 1].roles |= s.roles;
      if (s.altitude1 != noAltitude) {
        p.steps[p.count - 1].altitude1 = s.altitude1;
        p.steps[p.count - 1].altitude2 = s.altitude2;
        p.steps[p.count - 1].altitudeKind = s.altitudeKind;
      }
      return true;
    }
  }
  p.steps[p.count++] = s;
  return true;
}

inline Step stepOf(const Procedure& p, const Leg& l, bool missed) {
  Step s;
  s.pathTerm = l.pathTerm;
  s.roles = l.roles;
  memcpy(s.fix, l.fix, 6);
  s.fix[6] = 0;
  if (isfinite(l.latitude) && isfinite(l.longitude)) p.toPlane(l.latitude, l.longitude, s.x, s.y);
  s.course = l.course10 >= 0 ? wrap360(l.course10 / 10.f + p.variation) : NAN;
  s.altitude1 = l.altitude1;
  s.altitude2 = l.altitude2;
  s.altitudeKind = char(l.altitudeKind);
  s.right = !(l.roles & TurnLeft);
  s.missed = missed;
  switch (l.pathTerm) {
    case IF: case DF:
      s.kind = ToFix;
      s.course = NAN;  // Direct, from wherever the aircraft is.
      break;
    case TF:
      s.kind = ToFix;
      s.course = NAN;
      s.lineFromPrevious = true;
      break;
    case CF:
      s.kind = ToFix;
      break;
    case FC: case FD:
      // A track from a fix until the next leg's course is met: flown as an intercept, so that the end the
      // distance gives (measured from wherever the coder meant) cannot leave the aircraft off the next course.
      // addLeg puts a step to the fix itself before it.
      s.kind = isfinite(s.course) ? Intercept : ToFix;
      break;
    case PT:
      // A procedure turn: out from the fix, turn, and back in to it on the final course, once. Flown as one
      // lap of a racetrack, which reverses the course with room to descend on the way back in.
      s.kind = Hold;
      s.holdMinutes = 2.5f;  // Room to settle on the final course before the fix.
      if (isfinite(s.course)) s.course = wrap360(s.course + 180);  // CIFP codes the outbound course.
      break;
    case CA: case FA: case VA:
      s.kind = CourseToAltitude;
      break;
    case CI: case VI:
      s.kind = Intercept;
      break;
    case RF: case AF:
      s.kind = Arc;
      if (isfinite(l.centerLatitude) && isfinite(l.centerLongitude)) p.toPlane(l.centerLatitude, l.centerLongitude, s.cx, s.cy);
      s.radius = l.radius100 / 100.f;
      if (!(s.radius > 0) || !isfinite(s.cx)) s.kind = ToFix;  // An arc without its centre: fly to its end.
      break;
    case HA: case HF: case HM:
      s.kind = Hold;
      if (l.length10) {
        // CIFP gives a hold's leg as minutes or miles: a minute or a minute and a half is time.
        float v = l.length10 / 10.f;
        if (v <= 1.5f) s.holdMinutes = v; else s.holdLegNm = v;
      } else
        s.holdMinutes = 1;
      break;
    default:  // CD, CR, VD, VM, VR, FM: a course the pilot ends.
      s.kind = CourseOnly;
      if (!isfinite(s.course)) s.kind = ToFix;
      break;
  }
  if ((s.kind == ToFix || s.kind == Hold) && !isfinite(s.x)) s.kind = isfinite(s.course) ? CourseOnly : ToFix;
  return s;
}

// A leg as the steps that fly it: one, or for a track from a fix (FC, FD), the fix and then the track.
inline void addLeg(Procedure& p, const Leg& l, bool missed) {
  Step s = stepOf(p, l, missed);
  if (s.kind == Intercept && (l.pathTerm == FC || l.pathTerm == FD) && isfinite(s.x)) {
    Step to = s;
    to.kind = ToFix;
    to.pathTerm = IF;  // Merged with the step before when that is the same fix.
    to.course = NAN;
    to.altitude1 = noAltitude;
    addStep(p, to);
    s.roles = 0;
    s.x = s.y = NAN;
    s.fix[0] = 0;
  }
  addStep(p, s);
}

inline void finish(Procedure& p) {
  // A course to a fix from a fix: CIFP codes a VOR's courses with the station's own declination, which can
  // be degrees from today's, so the coded course misses the fix before. The line between the two fixes is
  // what the course means; take it where the two agree within 20 degrees.
  for (unsigned i = 1; i < p.count; i++) {
    Step& s = p.steps[i];
    const Step& before = p.steps[i - 1];
    if (s.kind != ToFix || s.pathTerm != CF || !isfinite(s.course) || !isfinite(s.x) || !isfinite(before.x) ||
        before.kind != ToFix || s.missed != before.missed)
      continue;
    float d = hypotf(s.x - before.x, s.y - before.y);
    float between = bearingOf(s.x - before.x, s.y - before.y);
    if (d > .5f && fabsf(remainderf(between - s.course, 360)) < 20) {
      s.course = between;
      s.lineFromPrevious = true;
    }
  }
  for (unsigned i = 0; i < p.count; i++) {
    const Step& s = p.steps[i];
    if (!s.missed && (s.roles & FinalFix) && p.finalFix < 0) p.finalFix = int8_t(i);
    if (!s.missed && (s.roles & MissedPoint)) p.missedPoint = int8_t(i);
    if (s.missed && p.missedFirst < 0) p.missedFirst = int8_t(i);
  }
  // A procedure turn comes back in on the course of the leg after it, the final's.
  for (unsigned i = 0; i + 1 < p.count; i++) {
    Step& s = p.steps[i];
    if (s.kind == Hold && s.pathTerm == PT) {
      const Step& n = p.steps[i + 1];
      if (isfinite(n.course))
        s.course = n.course;
      else if (isfinite(n.x) && isfinite(s.x) && hypotf(n.x - s.x, n.y - s.y) > .3f)
        s.course = bearingOf(n.x - s.x, n.y - s.y);
    }
  }
}

// Fills the procedure's origin, threshold and field from the pack.
inline void place(Procedure& p, const Airport& a, const Approach& ap, float variation) {
  const PackAirport& e = a.entry();
  p = Procedure{};
  p.latitude = e.latitude;
  p.longitude = e.longitude;
  p.cosLatitude = cosf(float(e.latitude) * .0174533f);
  p.variation = e.variation10 ? e.variation10 / 10.f : variation;
  memcpy(p.airport, e.ident, 7);
  snprintf(p.name, sizeof(p.name), "%s", a.text(ap.name));
  p.fieldFt = ap.tdzeFt != noAltitude ? ap.tdzeFt : e.elevationFt != noAltitude ? e.elevationFt : NAN;
  p.finalCourse = ap.finalCourse10 != noCourse ? wrap360(ap.finalCourse10 / 10.f + p.variation) : NAN;
  p.pathAngle = ap.pathAngle100 / 100.f;
  if (ap.runway >= 0) {
    const Runway& r = a.runways[ap.runway];
    memcpy(p.runway, r.name, 4);
    p.runway[4] = 0;
    p.toPlane(r.latitude, r.longitude, p.tx, p.ty);
    if (r.flags & EstimatedPosition) {
      // Only the aerodrome's reference point is known: take the threshold as half a runway short of it,
      // along the final course.
      p.approximate = true;
      float back = r.lengthFt > 0 ? r.lengthFt / 2 / feetPerNm : .3f;
      if (isfinite(p.finalCourse)) {
        p.tx -= back * sinDeg(p.finalCourse);
        p.ty -= back * cosDeg(p.finalCourse);
      }
    }
    float threshold = r.thresholdFt ? r.thresholdFt : p.fieldFt;
    float tch = ap.tchFt ? ap.tchFt : r.tchFt ? r.tchFt : 50;
    if (!isfinite(p.fieldFt)) p.fieldFt = threshold;
    p.thresholdCrossFt = threshold + tch;
  }
}

// A coded approach, through a transition (-1: none, the final is joined directly or by vectors).
inline bool buildCoded(Procedure& p, const Airport& a, unsigned approachIndex, int transition, float variation) {
  if (approachIndex >= a.block->approaches || !a.usable[approachIndex]) return false;
  const Approach& ap = a.approaches[approachIndex];
  place(p, a, ap, variation);
  p.coded = true;
  if (transition >= 0 && transition < ap.transitionCount) {
    const Transition& t = a.transitions[ap.transitionFirst + transition];
    for (unsigned i = 0; i < t.legCount; i++) addLeg(p, a.legs[t.legFirst + i], false);
  }
  for (unsigned i = 0; i < ap.finalCount; i++) {
    const Leg& l = a.legs[ap.finalFirst + i];
    if (l.pathAngle100) p.pathAngle = fabsf(l.pathAngle100 / 100.f);
    addLeg(p, l, false);
  }
  for (unsigned i = 0; i < ap.missedCount; i++) addLeg(p, a.legs[ap.finalFirst + ap.finalCount + i], true);
  finish(p);
  // The final course, where the plate gave none: the course into the missed approach point.
  if (!isfinite(p.finalCourse) && p.missedPoint > 0) {
    const Step& m = p.steps[p.missedPoint];
    const Step& before = p.steps[p.missedPoint - 1];
    p.finalCourse = isfinite(m.course) ? m.course : (isfinite(before.x) && isfinite(m.x)) ?
                    bearingOf(m.x - before.x, m.y - before.y) : NAN;
  }
  return p.count > 0 && p.missedPoint >= 0;
}

// ---- Flying -------------------------------------------------------------------------------------
struct Guidance {
  bool valid = false;
  uint8_t step = 0;
  float desiredTrack = NAN;  // True.
  float crossTrackNm = NAN;  // Right of the course is positive.
  float toGoNm = NAN;        // Along the step to its fix. NAN for a step that ends otherwise.
  float bearingToFix = NAN, distanceToFix = NAN;
  float targetAltitudeFt = NAN;  // What to descend or climb to now: a constraint, the minimums, the missed's.
  float pathAltitudeFt = NAN;    // On the final: where the path is here. NAN off it.
  float pathFpm = NAN;           // The path's descent at this groundspeed, negative.
  float thresholdNm = NAN;       // Along the final course to the threshold.
  bool onFinal = false, belowMinimums = false, missed = false, holding = false;
  bool pastMissedPoint = false;  // Past it on the final, the missed approach not begun.
  // The missed approach's last coded step is done: the bars hold its course and altitude, and what follows
  // is the plate's words.
  bool ended = false;
};

// The step to join at when the aircraft is already inside the procedure: from `first`, the fix ahead on the
// leg it is alongside and going along (within 2.5 NM of it, the distance a fix counts as reached within, and
// within 90 degrees of its course). An aircraft on a two-mile final is sent on to the runway, not back to
// the final fix behind it. `first` when it is on no leg, or its track is not known.
inline unsigned joinStep(const Procedure& p, unsigned first, double latitude, double longitude, float track) {
  unsigned to = first;
  if (!isfinite(track) || p.missedPoint < 0) return to;
  float px, py;
  p.toPlane(latitude, longitude, px, py);
  for (int i = int(first); i < p.missedPoint; i++) {
    const Step& a = p.steps[i];
    const Step& b = p.steps[i + 1];
    if (a.kind != ToFix || b.kind != ToFix || !isfinite(a.x) || !isfinite(b.x)) continue;
    float lx = b.x - a.x, ly = b.y - a.y, length = hypotf(lx, ly);
    if (length < .05f) continue;
    float along = ((px - a.x) * lx + (py - a.y) * ly) / length;
    float off = ((px - a.x) * ly - (py - a.y) * lx) / length;
    float turn = remainderf(track - bearingOf(lx, ly), 360);
    if (along > 0 && along <= length && fabsf(off) <= 2.5f && fabsf(turn) < 90) to = unsigned(i + 1);
  }
  return to;
}

struct Flyer {
  Procedure procedure;
  Minimums minimums;
  bool active = false;
  uint8_t step = 0;
  float startX = NAN, startY = NAN;  // Where the current step began.
  uint8_t holdPhase = 0;             // 0 to the fix, 1 outbound, 2 inbound.
  uint8_t holdLaps = 0;
  float holdOutX = NAN, holdOutY = NAN;
  float lastTarget = NAN;
  bool missed = false;
  bool ended = false;  // The missed approach's last step done (Guidance::ended); kept until another step.
  // Past the missed approach point, not yet missed: the lowest altitude since. A climb of `climbAwayFt` from
  // it is a go-around flown without the key; passing the point more than `highPastFt` above the minimums is
  // one too.
  static constexpr float climbAwayFt = 150, highPastFt = 100;
  float lowestPastFt = NAN;

  void start(double latitude, double longitude, unsigned firstStep = 0) {
    active = procedure.count > 0;
    missed = false;
    lastTarget = NAN;
    enter(firstStep < procedure.count ? firstStep : 0, latitude, longitude);
  }
  void stop() { active = false; }
  // Go around: straight to the missed approach's first step, from here.
  bool goAround(double latitude, double longitude) {
    if (!active || procedure.missedFirst < 0) return false;
    missed = true;
    enter(uint8_t(procedure.missedFirst), latitude, longitude);
    return true;
  }
  // Join the final: the step after the intermediate fix nearest the final fix, from here. Used when ATC
  // vectors the aircraft onto the final course. Already inside the final fix and going down the final, the
  // fix ahead is the one to fly to. Anywhere else that would mean a turn of more than 45 degrees at the final
  // fix: inside it, past the runway, abeam it or close to it. There a pilot without vectors turns onto the
  // final outside the fix, so the panel adds a point to fly to first (joinPoint), on the final's line
  // `joinOutNm` outside the fix at its altitude, and the final fix is flown to from there.
  static constexpr float joinOutNm = 4, joinTurnMost = 45;
  void vectorsToFinal(double latitude, double longitude, float track = NAN) {
    if (procedure.finalFix <= 0) return;
    unsigned to = joinStep(procedure, unsigned(procedure.finalFix), latitude, longitude, track);
    if (to == unsigned(procedure.finalFix) && needsJoinPoint(latitude, longitude))
      to = addJoinPoint(latitude, longitude);
    enter(to, latitude, longitude);
  }
  // The final's course into the final fix and beyond it.
  float finalFixCourse() const {
    const Procedure& p = procedure;
    float c = p.steps[p.finalFix].course;
    if (!isfinite(c)) c = nextCourse(unsigned(p.finalFix));
    return isfinite(c) ? c : p.finalCourse;
  }
  bool needsJoinPoint(double latitude, double longitude) const {
    const Procedure& p = procedure;
    const Step& f = p.steps[p.finalFix];
    float course = finalFixCourse();
    if (!isfinite(f.x) || !isfinite(course) || p.count >= maxSteps) return false;
    float px, py;
    p.toPlane(latitude, longitude, px, py);
    float dx = f.x - px, dy = f.y - py;
    if (hypotf(dx, dy) < .5f) return true;
    return fabsf(remainderf(course - bearingOf(dx, dy), 360)) > joinTurnMost;
  }
  // Puts the join point before the final fix; returns its step. Off a circuit (a visual approach) it is where
  // the base leg starts, on the aircraft's side of the final, `baseOutNm` outside the final fix and as far
  // across: from the downwind the base is turned there and the final met at the fix, as a circuit is flown,
  // where a point out along the final sent the aircraft 7 NM out to turn back.
  static constexpr float baseOutNm = 1, baseAcrossNm = 1;
  unsigned addJoinPoint(double latitude = NAN, double longitude = NAN) {
    Procedure& p = procedure;
    unsigned at = unsigned(p.finalFix);
    const Step& f = p.steps[at];
    float course = finalFixCourse();
    Step j;
    j.kind = ToFix;
    j.pathTerm = TF;
    j.roles = FlyOver;  // The turn back onto the final starts there, not before: the final is then met
                        // outside the fix.
    snprintf(j.fix, sizeof(j.fix), "%s", "JOIN");
    j.x = f.x - joinOutNm * sinDeg(course);
    j.y = f.y - joinOutNm * cosDeg(course);
    if (p.circuitJoin && isfinite(latitude)) {
      float px, py;
      p.toPlane(latitude, longitude, px, py);
      float side = (px - f.x) * cosDeg(course) - (py - f.y) * sinDeg(course) >= 0 ? 1 : -1;  // Right of it +.
      snprintf(j.fix, sizeof(j.fix), "%s", "BASE");
      j.x = f.x - baseOutNm * sinDeg(course) + side * baseAcrossNm * cosDeg(course);
      j.y = f.y - baseOutNm * cosDeg(course) - side * baseAcrossNm * sinDeg(course);
    }
    float floor = floorOf(f);
    if (isfinite(floor)) j.altitude1 = int16_t(lroundf(floor)), j.altitudeKind = '+';
    for (unsigned i = p.count; i > at; i--) p.steps[i] = p.steps[i - 1];
    p.steps[at] = j;
    p.count++;
    p.steps[at + 1].course = course;  // From the join point the final fix is flown to on the final's course.
    p.steps[at + 1].lineFromPrevious = false;
    p.finalFix++;
    if (p.missedPoint >= int(at)) p.missedPoint++;
    if (p.missedFirst >= int(at)) p.missedFirst++;
    return at;
  }

  void enter(unsigned index, double latitude, double longitude) {
    step = uint8_t(index);
    ended = false;
    lowestPastFt = NAN;
    holdPhase = 0;
    holdLaps = 0;
    procedure.toPlane(latitude, longitude, startX, startY);
    const Step& s = procedure.steps[step];
    // A TF leg runs from the previous fix, wherever the aircraft is.
    if (s.lineFromPrevious && step > 0 && isfinite(procedure.steps[step - 1].x)) {
      startX = procedure.steps[step - 1].x;
      startY = procedure.steps[step - 1].y;
    }
    if (s.missed) missed = true;
  }

  // Turn anticipation: the radius of a standard-rate turn, times tan of half the course change.
  static float lead(float groundKt, float change) {
    float radius = fmaxf(groundKt, 60) / 188.5f;
    float half = fminf(fabsf(change), 120) * .5f * .0174533f;
    return radius * tanf(half);
  }
  float nextCourse(unsigned index) const {
    if (index + 1 >= procedure.count) return NAN;
    const Step& here = procedure.steps[index];
    const Step& next = procedure.steps[index + 1];
    if (isfinite(next.course)) return next.course;
    if (isfinite(here.x) && isfinite(next.x)) return bearingOf(next.x - here.x, next.y - here.y);
    return NAN;
  }

  // Line guidance from (ax, ay) along `course` degrees, toward the fix (bx, by) if it has one.
  static void line(Guidance& g, float px, float py, float ax, float ay, float course, float bx, float by) {
    float ux = sinDeg(course), uy = cosDeg(course);
    float ox = isfinite(bx) ? bx : ax, oy = isfinite(by) ? by : ay;
    g.desiredTrack = course;
    g.crossTrackNm = (px - ox) * uy - (py - oy) * ux;
    g.toGoNm = isfinite(bx) ? (bx - px) * ux + (by - py) * uy : NAN;
  }

  Guidance update(double latitude, double longitude, float altitudeFt, float groundKt) {
    Guidance g;
    if (!active || !procedure.count) return g;
    const Procedure& p = procedure;
    float px, py;
    p.toPlane(latitude, longitude, px, py);
    for (int guard = 0; guard < 4; guard++) {  // A step can end at once: a fix already passed, an altitude held.
      g = Guidance{};
      g.valid = true;
      g.step = step;
      g.missed = missed;
      const Step& s = p.steps[step];
      bool done = false;
      if (isfinite(s.x)) {
        g.bearingToFix = bearingOf(s.x - px, s.y - py);
        g.distanceToFix = hypotf(s.x - px, s.y - py);
      }
      switch (s.kind) {
        case ToFix: {
          float course = s.course;
          float ax = startX, ay = startY;
          if (!isfinite(course)) course = bearingOf(s.x - ax, s.y - ay);
          if (!isfinite(course) || hypotf(s.x - ax, s.y - ay) < .05f) course = g.bearingToFix;
          line(g, px, py, ax, ay, course, s.x, s.y);
          float change = isfinite(nextCourse(step)) ? nextCourse(step) - course : 0;
          change = fabsf(remainderf(change, 360));
          bool flyOver = s.roles & (FlyOver | MissedPoint);
          done = g.toGoNm <= (flyOver ? 0 : lead(groundKt, change)) && g.distanceToFix < 2.5f;
          if ((s.roles & MissedPoint) && g.toGoNm <= 0 && (!missed || p.missedFirst < 0)) {
            // Past the missed approach point: on along the final's course, never back to the point behind.
            // The missed approach is the pilot's call, made with the Go around key (goAround) or by climbing
            // away from here: a pilot landing with the runway in sight is never sent around. Only an aircraft
            // still well above the minimums is. With no missed approach coded (a Canadian one whose first
            // fix was not placed) the plate's words say the rest.
            done = false;
            g.pastMissedPoint = true;
            if (isfinite(altitudeFt))
              lowestPastFt = isfinite(lowestPastFt) ? fminf(lowestPastFt, altitudeFt) : altitudeFt;
            // Reached well above the minimums the approach cannot end in a landing: missed at once.
            bool high = isfinite(altitudeFt) && isfinite(minimums.altitudeFt) &&
                        altitudeFt > minimums.altitudeFt + highPastFt;
            if (!missed && isfinite(altitudeFt) && (altitudeFt >= lowestPastFt + climbAwayFt || high)) {
              missed = true;
              if (p.missedFirst >= 0) {
                enter(uint8_t(p.missedFirst), latitude, longitude);
                continue;
              }
            }
            break;
          }
          if (g.toGoNm < .5f && g.distanceToFix > 2.5f) {
            // Abeam or past a fix that is miles to the side: never count it as passed. Go to it.
            done = false;
            g.desiredTrack = g.bearingToFix;
            g.crossTrackNm = 0;
          }
          if ((s.roles & MissedPoint) && !missed) done = false;  // Left only as above.
          break;
        }
        case CourseToAltitude:
          line(g, px, py, startX, startY, s.course, NAN, NAN);
          g.crossTrackNm = 0;  // A course flown from wherever the climb began: no line to be off.
          done = isfinite(altitudeFt) && s.altitude1 != noAltitude && altitudeFt >= s.altitude1 - 50;
          if (s.altitude1 == noAltitude) done = hypotf(px - startX, py - startY) > 2;
          break;
        case Intercept: {
          line(g, px, py, startX, startY, s.course, NAN, NAN);
          g.crossTrackNm = 0;
          // Done when the next step's course is met, or nearly.
          if (step + 1 < p.count) {
            const Step& n = p.steps[step + 1];
            float nc = nextCourse(step);
            if (isfinite(n.x) && isfinite(nc)) {
              float off = (px - n.x) * cosDeg(nc) - (py - n.y) * sinDeg(nc);
              float closing = fabsf(remainderf(nc - s.course, 360));
              // Nearly parallel courses never meet: hand over, and the next step's own intercept joins it.
              done = closing < 15 || fabsf(off) <= fmaxf(.2f, lead(groundKt, closing));
            } else
              done = true;
          }
          break;
        }
        case CourseOnly:
          line(g, px, py, startX, startY, s.course, NAN, NAN);
          g.crossTrackNm = 0;
          break;
        case Arc: {
          float rx = px - s.cx, ry = py - s.cy, r = hypotf(rx, ry);
          float around = bearingOf(rx, ry);
          g.desiredTrack = wrap360(around + (s.right ? 90 : -90));
          g.crossTrackNm = s.right ? s.radius - r : r - s.radius;
          float end = bearingOf(s.x - s.cx, s.y - s.cy);
          float left = s.right ? wrap360(end - around) : wrap360(around - end);
          if (left > 300) left -= 360;  // Just past the end.
          g.toGoNm = left * .0174533f * s.radius;
          float change = isfinite(nextCourse(step)) ? fabsf(remainderf(nextCourse(step) - wrap360(end + (s.right ? 90 : -90)), 360)) : 0;
          done = g.toGoNm <= lead(groundKt, change);
          break;
        }
        case Hold: {
          g.holding = holdPhase > 0;
          float inbound = isfinite(s.course) ? s.course : wrap360(bearingOf(s.x - startX, s.y - startY));
          float leg = s.holdLegNm > 0 ? s.holdLegNm : s.holdMinutes * fmaxf(groundKt, 60) / 60;
          float width = 2 * fmaxf(groundKt, 60) / 188.5f;
          float side = s.right ? 1 : -1;  // Right turns: the outbound leg lies right of the inbound one.
          // Begun at its own fix, the leg before ending there: the fix is crossed and the entry begins. A fix
          // flown over is behind before the hold begins, and sent back to it the aircraft flew a full circle
          // to cross it again, then the entry: five minutes for a one-minute hold in lieu of a procedure
          // turn.
          if (holdPhase == 0 && hypotf(s.x - startX, s.y - startY) < .3f) holdPhase = 1;
          if (holdPhase == 1) {
            // Outbound: parallel to the inbound course, a turn's width to the side, for the leg's length.
            float ox = s.x + side * width * cosDeg(inbound), oy = s.y - side * width * sinDeg(inbound);
            holdOutX = ox - leg * sinDeg(inbound);
            holdOutY = oy - leg * cosDeg(inbound);
            line(g, px, py, ox, oy, wrap360(inbound + 180), holdOutX, holdOutY);
            if (g.toGoNm <= lead(groundKt, 180) * .5f) holdPhase = 2;
          } else {
            float ax = holdPhase == 2 ? s.x - (leg + 1) * sinDeg(inbound) : startX;
            float ay = holdPhase == 2 ? s.y - (leg + 1) * cosDeg(inbound) : startY;
            line(g, px, py, ax, ay, holdPhase == 2 ? inbound : bearingOf(s.x - ax, s.y - ay), s.x, s.y);
            if (holdPhase == 0) g.desiredTrack = g.bearingToFix, g.crossTrackNm = 0;
            if (g.toGoNm <= 0 && g.distanceToFix < 2) {
              holdLaps += holdPhase == 2;
              holdPhase = 1;
              // Leave the hold: HA once at its altitude, HF after the entry and one lap.
              if (s.pathTerm == HA && isfinite(altitudeFt) && s.altitude1 != noAltitude && altitudeFt >= s.altitude1 - 100)
                done = true;
              // A hold in lieu of a procedure turn (HM outside the missed approach) is flown once too; the
              // missed approach's hold is held until the pilot leaves it.
              if ((s.pathTerm == HF || s.pathTerm == PT || (s.pathTerm == HM && !s.missed)) && holdLaps >= 1) done = true;
            }
          }
          break;
        }
      }
      if (done && step + 1 < p.count) {
        double lat, lon;
        p.toEarth(px, py, lat, lon);
        enter(step + 1, lat, lon);
        continue;
      }
      if (done && missed) ended = true;
      break;
    }
    g.ended = ended;
    vertical(g, px, py, altitudeFt, groundKt);
    return g;
  }

  // How far there is to go to the threshold: along the final's legs while on them (a final can bend), else
  // along the final course.
  float toThreshold(float px, float py) const { return toThreshold(step, px, py); }
  // The same from a point on the leg to step `from`.
  float toThreshold(int from, float px, float py) const {
    const Procedure& p = procedure;
    if (!isfinite(p.tx)) return NAN;
    if (!missed && p.missedPoint >= 0 && from <= p.missedPoint && p.finalFix >= 0 && from > p.finalFix) {
      float nm = 0, x = px, y = py;
      bool ok = true;
      for (int i = from; i <= p.missedPoint && ok; i++) {
        const Step& s = p.steps[i];
        ok = isfinite(s.x);
        if (!ok) break;
        if (s.kind == Arc && isfinite(s.cx) && s.radius > 0) {
          // An RF leg is flown around its centre: what is left is the arc to its end, not the chord. (The chord
          // and a course projected on a curve made the path jump by hundreds of feet along RNP AR finals.)
          float at = bearingOf(x - s.cx, y - s.cy), end = bearingOf(s.x - s.cx, s.y - s.cy);
          float sweep = fmodf((s.right ? end - at : at - end) + 720, 360);
          if (i == from && sweep > 350) sweep = 0;  // Just past the end.
          nm += s.radius * sweep * .0174533f;
        } else {
          // The first leg counts only what is left along it, so a wide intercept does not add miles.
          nm += i == from && isfinite(s.course) ? fmaxf(0, (s.x - x) * sinDeg(s.course) + (s.y - y) * cosDeg(s.course))
                                                : hypotf(s.x - x, s.y - y);
        }
        x = s.x;
        y = s.y;
      }
      if (ok) return nm + hypotf(p.tx - x, p.ty - y) * (((p.tx - x) * sinDeg(p.finalCourse) + (p.ty - y) * cosDeg(p.finalCourse)) < 0 ? -1 : 1);
    }
    if (!isfinite(p.finalCourse)) return NAN;
    return (p.tx - px) * sinDeg(p.finalCourse) + (p.ty - py) * cosDeg(p.finalCourse);
  }

  // What to fly vertically: before the final, the step's constraint (the lowest it allows); on the final,
  // the path down to the minimums, or the minimum descent altitude; in the missed, its altitudes.
  void vertical(Guidance& g, float px, float py, float altitudeFt, float groundKt) {
    const Procedure& p = procedure;
    const Step& s = p.steps[step];
    float floor = floorOf(s);
    // On the way back in from a procedure turn: down to what the next fix allows.
    if (s.kind == Hold && s.pathTerm == PT && holdPhase == 2 && step + 1 < p.count && isfinite(floorOf(p.steps[step + 1])))
      floor = floorOf(p.steps[step + 1]);
    bool final = !missed && p.finalFix >= 0 && step > p.finalFix && step <= p.missedPoint;
    g.onFinal = final;
    g.thresholdNm = toThreshold(px, py);
    if (missed) {
      // The highest altitude the missed approach asks for, from here on: climb to it, not by steps.
      float most = NAN;
      for (unsigned i = step; i < p.count; i++) {
        float f = floorOf(p.steps[i]);
        if (isfinite(f)) most = isfinite(most) ? fmaxf(most, f) : f;
      }
      g.targetAltitudeFt = isfinite(most) ? most : lastTarget;
    } else if (final) {
      float minimum = minimums.altitudeFt;
      if (p.pathAngle > 0 && isfinite(g.thresholdNm) && isfinite(p.thresholdCrossFt)) {
        float slope = tanf(p.pathAngle * .0174533f);
        g.pathAltitudeFt = p.thresholdCrossFt + fmaxf(g.thresholdNm, 0) * feetPerNm * slope;
        g.pathFpm = -fmaxf(groundKt, 40) * 101.269f * slope;
      }
      // Step-down fixes still bind a descent without a path.
      float stepDown = isfinite(floor) ? floor : NAN;
      g.targetAltitudeFt = isfinite(minimum) ? (isfinite(stepDown) ? fmaxf(stepDown, minimum) : minimum) : stepDown;
      if (isfinite(minimum) && isfinite(altitudeFt)) g.belowMinimums = altitudeFt <= minimum + (minimums.decision ? 0 : 20);
    } else {
      // Before the final fix: the lowest altitude of the step being flown, else the last one given.
      g.targetAltitudeFt = isfinite(floor) ? floor : lastTarget;
      if (p.finalFix >= 0 && step == p.finalFix && isfinite(floor)) g.targetAltitudeFt = floor;
      // A final fix with no altitude of its own (a CAP RNP AR plate prints it only on the plan view): where the
      // printed path crosses it, from the threshold crossing height up the angle, so the path is met at the fix.
      if (p.finalFix >= 0 && step == p.finalFix && !isfinite(floor) && p.pathAngle > 0 && isfinite(p.thresholdCrossFt)) {
        float nm = toThreshold(step + 1, s.x, s.y);
        if (isfinite(nm) && nm > 0) g.targetAltitudeFt = p.thresholdCrossFt + nm * feetPerNm * tanf(p.pathAngle * .0174533f);
      }
    }
    if (isfinite(g.targetAltitudeFt)) lastTarget = g.targetAltitudeFt;
  }
};

// GLIDEPATH, the caution for being well below the path on a final: TAWS Mode 5's "Glideslope" for the path
// the panel draws. Mode 5's caution is 1.3 dots below the glideslope under 1,000 ft. A dot of an ILS
// glideslope is 0.35 degrees (0.7 is full scale), so 1.3 dots is an angle below the path seen from where it
// meets the ground. On a 3 degree path that is 15 % of the path's height over the runway: 150 ft at 1,000 ft,
// 90 ft at 600 ft, and never under 50 ft, the PATH card's "On path". It clears inside one dot (12 %, 40 ft
// at least).
//  - Only on a final flown to a decision altitude: the path is the approach's own vertical guidance (ILS,
//    LPV, LNAV/VNAV). A step-down final flown to an MDA may be below its advisory angle by design.
//  - From 1,000 ft above the touchdown zone down to 150 ft. Below that the pilot is landing on what is seen,
//    and 1.3 dots (23 ft at 150 ft) is less than the error in the panel's height over the runway.
//  - Armed once the aircraft has been on the path or above it on this final, or while it is below it and
//    going down at least as steeply as the path. Level below the path, or coming down to it more slowly,
//    is the way a path is joined from below.
//  - Raised after 2 s, so a bump does not raise it. Never in the missed approach. A jump along the final
//    (half a mile in a step: the simulator moved, or the position did) starts it again.
struct PathCaution {
  static constexpr float dotDeg = .35f, raiseDots = 1.3f, clearDots = 1;
  static constexpr float raiseFloorFt = 50, clearFloorFt = 40;
  static constexpr float topFt = 1000, bottomFt = 150;
  static constexpr float jumpNm = .5f;
  static constexpr uint32_t holdMs = 2000;
  bool on = false, captured = false;
  uint32_t since = 0;  // When it was first below the margin, armed; 0 when it is not.
  float lastNm = NAN;

  // How far below a path of `angle` degrees, `pathHeightFt` over the runway, `dots` is.
  static float marginFt(float pathHeightFt, float angle, float dots, float floorFt) {
    float below = angle - dots * dotDeg;
    float ft = below > 0 ? pathHeightFt * (1 - tanf(below * .0174533f) / tanf(angle * .0174533f)) : pathHeightFt;
    return fmaxf(floorFt, ft);
  }
  void reset() {
    on = captured = false;
    since = 0;
    lastNm = NAN;
  }
  // `guided`: the final is flown to a decision altitude. The height is over the procedure's touchdown zone.
  // The altitude and the vertical speed are NAN when not known.
  bool update(const Guidance& g, const Procedure& p, bool guided, float altitudeFt, float vsFpm, uint32_t now) {
    if (!g.valid || !g.onFinal || g.missed || !guided || !(p.pathAngle > 0) || !isfinite(g.pathAltitudeFt) ||
        !isfinite(p.fieldFt)) {
      reset();
      return false;
    }
    if (isfinite(lastNm) && isfinite(g.thresholdNm) && fabsf(g.thresholdNm - lastNm) > jumpNm) reset();
    lastNm = g.thresholdNm;
    float height = altitudeFt - p.fieldFt, pathHeight = g.pathAltitudeFt - p.fieldFt, low = g.pathAltitudeFt - altitudeFt;
    if (!isfinite(altitudeFt) || height > topFt || height < bottomFt) {
      on = false;
      since = 0;
      return false;
    }
    float clear = marginFt(pathHeight, p.pathAngle, clearDots, clearFloorFt);
    if (low < clear) captured = true;
    if (on) {
      on = low >= clear;
      if (!on) since = 0;
      return on;
    }
    bool away = isfinite(vsFpm) && isfinite(g.pathFpm) && vsFpm <= g.pathFpm;  // Not closing on it from below.
    if (low > marginFt(pathHeight, p.pathAngle, raiseDots, raiseFloorFt) && (captured || away)) {
      if (!since) since = now ? now : 1;
      on = int32_t(now - since) >= int32_t(holdMs);  // Signed: a start stamped 1 at 0 ms is not long past.
    } else
      since = 0;
    return on;
  }
};

// The words for a step, for the panel: "JUGBA", "Climb to 1,100", "Hold at ECEPO". An altitude in words
// has its thousands marked, as everywhere on the panel but the tapes.
inline void describe(char* out, size_t size, const Step& s) {
  int course = isfinite(s.course) ? int(lroundf(s.course)) % 360 : -1;
  switch (s.kind) {
    case CourseToAltitude: {
      int ft = int(s.altitude1);
      if (ft >= 1000)
        snprintf(out, size, "Climb to %d,%03d", ft / 1000, ft % 1000);
      else
        snprintf(out, size, "Climb to %d", ft);
      break;
    }
    case Intercept:
      snprintf(out, size, "Turn to intercept");
      break;
    case CourseOnly:
      snprintf(out, size, course >= 0 ? "Fly course, expect vectors" : "Expect vectors");
      break;
    case Hold:
      snprintf(out, size, "Hold at %s", s.fix);
      break;
    default:
      snprintf(out, size, "%s", *s.fix ? s.fix : "Point");
  }
}
}  // namespace approach
