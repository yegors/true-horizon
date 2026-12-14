#pragma once
// Engine-out glide: how far the aircraft glides from here, which fields it reaches and with
// how much height to spare.
//
// The one figure everything shows is feet to spare: the height the aircraft is expected to
// have over the field beyond the arrival height in the aircraft profile. Negative is short by
// that much, the meaning `leg.glideFt` has always had. It is the lower of two sums: height on
// arrival over the field, and the tightest clearance over the ground on the way there.
//
// What the model takes into account:
//  - The glide. Best-glide speed and ratio from the aircraft profile, held all the way down:
//    flaps up, propeller windmilling (the flight manual's figure). True airspeed is the
//    indicated speed corrected for the standard atmosphere at the aircraft's altitude, and is
//    taken to stay there, which gives away a little reach in a headwind and claims a little in
//    a tailwind.
//  - Wind. The wind the panel has learned, taken to blow the same all the way down. Flying a
//    track in a wind, the ground covered for each foot lost is the still-air figure times
//    (wind along the track + airspeed left after crabbing) / airspeed. No wind learned: still air.
//  - The turn. One turn from the present track onto the line to the point, at 30 degrees of
//    bank and the same angle of attack: radius V^2 / (g sin bank), sinking 1 / (ratio cos bank)
//    of the way flown, about 510 ft for a half turn at 88 kt. The glide is then taken to start
//    from the present position; the turn's own radius is not laid out. No track, no turn.
//  - Speed. Slower than best glide, the height it takes to gain the speed is taken off.
//    Faster, the extra is ignored: it is the pilot's seconds of surprise.
//  - Arrival height. The profile's height over the field, enough for a circuit or a straight
//    in. Closer than 2 NM it tapers to nothing, because the turn toward a field that close is
//    the circuit.
//  - Terrain. The straight line to the point over the stored ground: the path must stay 300 ft
//    over the highest ground along it (less in the first half mile, where the aircraft is
//    wherever it is). A ridge in the way ends the glide whatever lies beyond it.
// What it does not know: a stopped propeller (it glides farther), wind that changes with
// height, sinking and rising air, the runway's own wind, towers and wires (the terrain alerts
// know the towers), a route around a ridge, and the state of the field.
//
// The work is the terrain worker's, a few radials each request (Terrain.h hands it the store
// through `Ground`): every second the nearest fields, and when asked the area reached, as a
// distance along each of 96 bearings. Without a terrain store the fields are still judged, by
// wind, turn and arrival height alone, and no area is drawn.
//
// `Ground` is anything with:
//    bool known();                       there is stored ground to ask
//    float start(lat, lon, metres);      take a place to measure from and a spacing; returns
//                                        the spacing it will give, metres
//    float operator()(north, east);      feet of the highest ground around a point that many
//                                        metres north and east of the start
//    bool partial();                     some of it has not been read from the card yet
#include <math.h>
#include <stdint.h>
#include "Navigation.h"
#include "Psram.h"

namespace glide {
constexpr float feetPerNm = 6076.12f, metresPerNm = 1852, kt = .514444f, gravity = 9.80665f;
constexpr float degree = 0.0174532925f;
constexpr float bankDeg = 30;       // The turn toward the field.
constexpr float enRouteFt = 300;    // Least height over the ground on the way.
constexpr float taperNm = 2;        // Closer than this a field needs less than the arrival height.
constexpr float runwayNm = .25f;    // The ground this close to the field is the field's own.
constexpr float floorFt = -400;     // No ground on the continent is lower.
constexpr float farShortFt = 1500;  // A field shorter than this by wind alone is not worth its terrain.
constexpr int radials = 96, fieldCapacity = 12;
constexpr unsigned minRunwayHundredsFt = 15;  // Shorter fields, and those of unknown length, are left out.
constexpr uint16_t noAirport = 0xffff;

// True airspeed for an indicated one, standard atmosphere.
inline float trueKt(float indicatedKt, float altitudeFt) {
  float h = fmaxf(0, fminf(30000, altitudeFt));
  return indicatedKt / sqrtf(powf(1 - 6.8756e-6f * h, 4.2559f));
}
// The height to arrive with over a field this far away.
inline float arriveFor(float nm, float arriveFt) {
  return arriveFt * fminf(1, nm / taperNm);
}

// What a glide is worked out from: where the aircraft is and how it is moving, the wind, and
// the aircraft profile's figures. The drawing core fills one each frame.
struct Ask {
  bool want = false;   // There is a position and an altitude: judge the fields.
  bool reach = false;  // And work out the area reached.
  uint32_t at = 0;     // millis().
  double latitude = 0, longitude = 0;
  float altitudeFt = 0;        // Above the geoid where it is known, so it compares with the stored ground.
  float trackDeg = NAN;        // True. NAN: not moving over the ground, so no turn is charged.
  float indicatedKt = NAN;     // NAN: unknown, taken to be at best glide.
  float windNorthKt = 0, windEastKt = 0;  // Where the air is going. Zero when no wind is learned.
  float glideKt = 88, ratio = 9.7f, arriveFt = 1000;
  bool to = false;  // A place being flown to, judged with the fields whatever it is.
  double toLatitude = 0, toLongitude = 0;
  int16_t toElevationFt = unknownElevation;

  float tasKt() const { return trueKt(glideKt, altitudeFt); }
  // Ground covered for each unit of air flown through, along a true bearing. Zero when the
  // wind is too strong to hold the bearing or to make any way along it.
  float groundFactor(float bearing) const {
    float v = tasKt(), s = sinf(bearing * degree), c = cosf(bearing * degree);
    float along = windNorthKt * c + windEastKt * s, across = windEastKt * c - windNorthKt * s;
    if (fabsf(across) >= v) return 0;
    return fmaxf(0, (along + sqrtf(v * v - across * across)) / v);
  }
  // Feet lost for each nautical mile over the ground along a bearing. Infinite when no way is made.
  float lossPerNm(float bearing) const {
    float f = groundFactor(bearing);
    return f > .02f ? feetPerNm / (ratio * f) : INFINITY;
  }
  // Feet lost in a turn of so many degrees.
  float turnFt(float degrees) const {
    float v = tasKt() * kt, b = bankDeg * degree;
    return fabsf(degrees) * degree * v * v / (gravity * sinf(b) * cosf(b) * ratio) / .3048f;
  }
  // Feet it takes to speed up to best glide.
  float speedFt() const {
    if (!isfinite(indicatedKt) || indicatedKt >= glideKt) return 0;
    float v = tasKt() * kt, slow = trueKt(fmaxf(0, indicatedKt), altitudeFt) * kt;
    return (v * v - slow * slow) / (2 * gravity) / .3048f;
  }
  // The altitude the straight glide along a bearing starts from.
  float startFt(float bearing) const {
    return altitudeFt - speedFt() - (isfinite(trackDeg) ? turnFt(turnTo(bearing, trackDeg)) : 0);
  }
  // Knots made over the ground along a bearing.
  float groundKt(float bearing) const { return tasKt() * groundFactor(bearing); }
  // Feet to spare over a field by wind, turn and arrival height alone: no terrain.
  float spareFt(float bearing, float nm, float fieldFt) const {
    float loss = lossPerNm(bearing);
    if (!isfinite(loss)) return -99999;
    return startFt(bearing) - nm * loss - fieldFt - arriveFor(nm, arriveFt);
  }
  // Metres north and east of the aircraft, flat earth: within a few metres over a glide.
  void offset(double toLat, double toLon, float& north, float& east) const {
    north = float(toLat - latitude) * 111194.9f;
    east = float(remainder(toLon - longitude, 360.0)) * 111194.9f * cosf(float(latitude + toLat) * .5f * degree);
  }
};

// No terrain store: the fields are judged without the ground between.
struct NoGround {
  bool known() const { return false; }
  float start(double, double, float metres) { return metres; }
  float operator()(float, float) const { return NAN; }
  bool partial() const { return false; }
};

// How far the glide gets along a bearing, miles: the farthest point reached with the arrival
// height over the ground there, before the first place the path is too close to the ground.
template <class Ground>
float reachAlong(const Ask& a, Ground& ground, float bearing, float stepNm) {
  float loss = a.lossPerNm(bearing);
  if (!isfinite(loss)) return 0;
  float start = a.startFt(bearing);
  float north = cosf(bearing * degree) * metresPerNm, east = sinf(bearing * degree) * metresPerNm;
  float reach = 0;
  for (float d = stepNm; d < 80; d += stepNm) {
    float h = start - d * loss;
    if (h < floorFt) break;
    float g = ground(d * north, d * east);
    if (!isfinite(g)) g = 0;
    float clear = h - g, need = arriveFor(d, a.arriveFt);
    if (clear < fminf(enRouteFt, need)) break;
    if (clear >= need) reach = d;
  }
  return reach;
}

struct Spare {
  float ft = -99999;    // Feet to spare; negative is short by that much.
  float atNm = 0;       // Where the ground comes closest, when it is what limits the glide.
  bool ground = false;  // The ground on the way, not the height on arrival, sets the figure.
};
// Feet to spare gliding to a field so many metres north and east, over the ground between
// when there is some.
template <class Ground>
Spare spareTo(const Ask& a, Ground* ground, float north, float east, float fieldFt, float stepNm) {
  float nm = sqrtf(north * north + east * east) / metresPerNm;
  float bearing = nm > .001f ? atan2f(east, north) / degree : 0;
  Spare out;
  float loss = a.lossPerNm(bearing);
  if (!isfinite(loss)) return out;
  float start = a.startFt(bearing);
  out.ft = start - nm * loss - fieldFt - arriveFor(nm, a.arriveFt);
  if (!ground || out.ft < -farShortFt) return out;
  float n = north / fmaxf(nm, .001f), e = east / fmaxf(nm, .001f);
  for (float d = stepNm; d < nm - runwayNm; d += stepNm) {
    float g = (*ground)(d * n, d * e);
    if (!isfinite(g)) continue;
    float room = start - d * loss - g - fminf(enRouteFt, arriveFor(d, a.arriveFt));
    if (room < out.ft) {
      out.ft = room;
      out.atNm = d;
      out.ground = true;
    }
  }
  return out;
}

// One field as the worker judged it.
struct Field {
  uint16_t airport = noAirport;  // In navdata::airports; noAirport for the place being flown to when it is not one.
  float nm = 0, bearing = 0;     // True.
  Spare spare;
  float secondsToGo = 0;         // At best glide over the ground. Infinite when no way is made.
};
// What the worker hands the drawing core.
struct Result {
  bool valid = false;
  bool reach = false;    // `reachNm` was worked out.
  bool terrain = false;  // Over the stored ground. Otherwise by wind, turn and arrival height alone.
  bool partial = false;  // Some of the ground was not read yet: the next will be better.
  uint32_t at = 0;       // The ask's.
  double latitude = 0, longitude = 0;
  float altitudeFt = 0;
  float reachNm[radials] = {};  // Along true bearings, 0 first, every 360 / radials degrees.
  int fieldCount = 0;
  Field field[fieldCapacity];  // Nearest first.
  bool to = false;
  double toLatitude = 0, toLongitude = 0;
  Field toField;  // The place being flown to.
  bool toIs(double latitude, double longitude) const {
    return to && fabs(toLatitude - latitude) < 1e-4 && fabs(toLongitude - longitude) < 1e-4;
  }
};

// The worker's side: a sweep every second, a few radials each request.
struct Sweep {
  static constexpr uint32_t periodMs = 1000;
  Ask job;
  Result out;
  bool running = false, begun = false;
  uint32_t startedAt = 0;
  int next = 0;
  float stepNm = .05f;
  float raw[radials];

  template <class Ground>
  Field judge(Ground& ground, uint16_t airport, double latitude, double longitude, int16_t elevationFt) {
    Field f;
    f.airport = airport;
    float north, east;
    job.offset(latitude, longitude, north, east);
    f.nm = sqrtf(north * north + east * east) / metresPerNm;
    f.bearing = fmodf(atan2f(east, north) / degree + 360, 360);
    float fieldFt = elevationFt != unknownElevation ? float(elevationFt) : ground.known() ? ground(north, east) : NAN;
    if (isfinite(fieldFt)) f.spare = spareTo(job, ground.known() ? &ground : nullptr, north, east, fieldFt, stepNm);
    float knots = job.groundKt(f.bearing);
    f.secondsToGo = knots > 1 ? f.nm / knots * 3600 : INFINITY;
    return f;
  }
  // One request's share. True when `out` is a finished result to hand over.
  template <class Ground>
  bool step(const Ask& ask, Ground& ground, int budget) {
    if (!running) {
      if (!ask.want || (begun && ask.at - startedAt < periodMs)) return false;
      job = ask;
      begun = running = true;
      startedAt = ask.at;
      next = 0;
      // Spacing: as fine as the store has near the ground, coarser from high up, so a sweep
      // is never more than a couple of hundred samples a radial.
      float farNm = fmaxf(1, job.altitudeFt) * job.ratio / feetPerNm * 1.3f;
      stepNm = ground.start(job.latitude, job.longitude, fmaxf(90, fminf(370, farNm * metresPerNm / 160))) / metresPerNm;
      out = Result();
      out.valid = true;
      out.terrain = ground.known();
      out.at = job.at;
      out.latitude = job.latitude;
      out.longitude = job.longitude;
      out.altitudeFt = job.altitudeFt;
      NearAirport near[fieldCapacity];
      unsigned n = nearestAirports(job.latitude, job.longitude, near, fieldCapacity, minRunwayHundredsFt, true);
      for (unsigned k = 0; k < n; k++) {
        const navdata::Airport& a = navdata::airports[near[k].index];
        out.field[out.fieldCount++] = judge(ground, near[k].index, a.latitude, a.longitude, a.elevationFt);
      }
      if (job.to) {
        out.to = true;
        out.toLatitude = job.toLatitude;
        out.toLongitude = job.toLongitude;
        out.toField = judge(ground, noAirport, job.toLatitude, job.toLongitude, job.toElevationFt);
      }
      out.partial = ground.partial();
      if (!job.reach || !ground.known()) {
        running = false;
        return true;
      }
      return false;  // The area starts with the next request: the fields were this one's share.
    }
    ground.start(job.latitude, job.longitude, stepNm * metresPerNm);
    for (int n = 0; n < budget && next < radials; n++, next++)
      raw[next] = reachAlong(job, ground, next * (360.f / radials), stepNm);
    out.partial = out.partial || ground.partial();
    if (next < radials) return false;
    // Along the edge a spike into a gap between two ridges is smoothed away; nothing is ever
    // smoothed outward.
    for (int i = 0; i < radials; i++) {
      float before = raw[(i + radials - 1) % radials], after = raw[(i + 1) % radials];
      out.reachNm[i] = fminf(raw[i], (before + 2 * raw[i] + after) / 4);
    }
    out.reach = true;
    running = false;
    return true;
  }
};

// ---- Which field ----------------------------------------------------------------------------
// The better of two fields to glide to. Height to spare first, in steps of 500 ft and no more
// than 1,500 (beyond that more height is not what matters); then a hard runway over grass or
// gravel over unknown; then the longer runway, in steps of 1,000 ft to 3,000 (more than that
// is no more use to an aircraft that lands in 2,000); then the height.
// Out of reach of both, the one that is short by less.
inline int surfaceRank(uint16_t airport) {
  if (airport == noAirport) return 0;
  unsigned s = (navdata::airports[airport].flags >> 2) & 3;
  return s == 1 ? 2 : s == 2 ? 1 : 0;
}
inline int lengthRank(uint16_t airport) {
  if (airport == noAirport) return 0;
  unsigned h = navdata::airports[airport].runwayHundredsFt;
  return int(h > 30 ? 30 : h) / 10;
}
inline bool better(uint16_t a, float spareA, uint16_t b, float spareB) {
  if ((spareA >= 0) != (spareB >= 0)) return spareA >= 0;
  if (spareA < 0) return spareA > spareB;
  int stepA = int(fminf(spareA, 1500) / 500), stepB = int(fminf(spareB, 1500) / 500);
  if (stepA != stepB) return stepA > stepB;
  if (surfaceRank(a) != surfaceRank(b)) return surfaceRank(a) > surfaceRank(b);
  if (lengthRank(a) != lengthRank(b)) return lengthRank(a) > lengthRank(b);
  return spareA > spareB;
}
// The best field of a result, steadied: the one chosen keeps 250 ft in hand, and another must
// stay the better for 3 s to take its place. A choice that drops out of reach while another
// is in reach gives way at once.
struct Chooser {
  static constexpr uint32_t dwellMs = 3000;
  static constexpr float favourFt = 250;
  uint16_t airport = noAirport, rival = noAirport;
  uint32_t rivalSince = 0;
  // The index of the chosen field in `r.field`, or -1 when there is none. `except` is left out.
  int update(const Result& r, uint32_t now, uint16_t except = noAirport) {
    int top = -1, mine = -1;
    for (int i = 0; i < r.fieldCount; i++) {
      const Field& f = r.field[i];
      if (f.airport == except) continue;
      if (f.airport == airport) mine = i;
      if (top < 0) {
        top = i;
        continue;
      }
      const Field& t = r.field[top];
      if (better(f.airport, f.spare.ft + (f.airport == airport ? favourFt : 0), t.airport,
                 t.spare.ft + (t.airport == airport ? favourFt : 0)))
        top = i;
    }
    if (top < 0) {
      airport = rival = noAirport;
      return -1;
    }
    if (mine < 0 || top == mine || (r.field[mine].spare.ft < 0 && r.field[top].spare.ft >= 0)) {
      airport = r.field[top].airport;
      rival = noAirport;
      return top;
    }
    if (rival != r.field[top].airport) {
      rival = r.field[top].airport;
      rivalSince = now;
    } else if (now - rivalSince >= dwellMs) {
      airport = rival;
      rival = noAirport;
      return top;
    }
    return mine;
  }
};

// ---- While gliding --------------------------------------------------------------------------
// Something that has to stay true for a while before it counts, and stay untrue for a while
// before it stops counting. `update` is true once, when it starts to count.
struct Held {
  bool on = false, timing = false;
  uint32_t since = 0;
  bool update(bool set, bool clear, uint32_t onMs, uint32_t offMs, uint32_t now) {
    bool want = on ? clear : set;
    if (!want) {
      timing = false;
      return false;
    }
    if (!timing) {
      timing = true;
      since = now;
    }
    if (now - since < (on ? offMs : onMs)) return false;
    timing = false;
    on = !on;
    return on;
  }
};
// A figure shown in round numbers that does not flicker between two of them: hundreds of feet
// from 1,000 up and fifties below, rounded down, and it moves only when the true figure is
// well inside another step.
struct Rounded {
  float shown = NAN;
  float update(float value) {
    if (!isfinite(value)) return shown = NAN;
    float step = fabsf(value) >= 1000 ? 100 : 50;
    if (!isfinite(shown) || value < shown - step * .3f || value > shown + step * 1.3f) shown = floorf(value / step) * step;
    return shown;
  }
};
// The one question while gliding to a field: is it still made. Fed each of the worker's
// results, it says three things, each once:
//  - OutOfReach: the height to spare has been below zero for 3 s. Said again only after it
//    has been 200 ft or more for 10 s.
//  - Shrinking: the height to spare is falling, and at the rate it is falling there will be
//    none on arrival; for 8 s. The model says the figure holds all the way down, so a fall is
//    the air or the flying being worse than the model: more headwind, sink, off the speed.
//    Said again only after the projection has been 300 ft or more for 20 s.
//  - Better: the field is tight (under 300 ft, shrinking or out of reach) and another has 500 ft
//    more, for 5 s. Once for each other field.
enum Event : uint8_t { Quiet, Shrinking, OutOfReach, Better };
struct Watch {
  float spareFt = NAN;  // Smoothed over a few seconds.
  float trendFps = 0;   // Its rate, smoothed over a quarter of a minute.
  float last = NAN;
  uint32_t at = 0;
  Held isShort, shrinking, other;
  uint16_t offered = noAirport;
  void begin() { *this = Watch(); }
  float projectedFt(float secondsToGo) const { return spareFt + trendFps * fminf(secondsToGo, 240); }
  bool tight() const { return isShort.on || shrinking.on || spareFt < 300; }
  Event update(float spare, float secondsToGo, uint16_t otherAirport, float otherSpareFt, uint32_t now) {
    if (!isfinite(spare)) return Quiet;
    if (!isfinite(last)) {
      spareFt = last = spare;
      trendFps = 0;
      at = now;
    } else {
      float dt = fmaxf(.2f, fminf(5, (now - at) * .001f));
      at = now;
      trendFps += ((spare - last) / dt - trendFps) * fminf(1, dt / 15);
      spareFt += (spare - spareFt) * fminf(1, dt / 3);
      last = spare;
    }
    float projected = projectedFt(secondsToGo);
    bool nowShort = isShort.update(spareFt < 0, spareFt >= 200, 3000, 10000, now);
    // Shrinking is the warning while the field is still made: once short, the word is out of reach.
    bool nowShrinking = shrinking.update(!isShort.on && spareFt >= 0 && trendFps < -1 && projected < 0, projected >= 300, 8000, 20000, now);
    bool otherBetter = otherAirport != noAirport && otherSpareFt >= 0 && tight() && otherSpareFt >= spareFt + 500;
    bool nowOther = other.update(otherBetter && otherAirport != offered, !otherBetter || otherAirport == offered, 5000, 0, now);
    if (nowShort) {
      // Said together with the field that is in reach, when there is one.
      if (otherBetter) offered = otherAirport;
      return OutOfReach;
    }
    if (nowOther) {
      offered = otherAirport;
      return Better;
    }
    return nowShrinking ? Shrinking : Quiet;
  }
};

// ---- Between the cores ----------------------------------------------------------------------
// Three results, as for the terrain's meshes: the worker fills one, the drawing core reads
// another, and the third is the newest finished.
Ask ask;  // The drawing core's, sent with each terrain request.
Sweep* sweep = psram::make<Sweep>();
Result* results = psram::makeArray<Result>(3);
int resultBack = 0, resultFront = 1, resultMiddle = 2;
constexpr int freshResult = 4;
const Result* result = &results[1];
uint32_t sweepMicros = 0, sweepWorstMicros = 0, sweeps = 0, sweepSamples = 0;  // What it costs, for the reports.

// The worker's share of one request. True when it handed over a result.
template <class Ground>
bool work(const Ask& a, Ground& ground, int budget) {
  if (!sweep->step(a, ground, budget)) return false;
  results[resultBack] = sweep->out;
  resultBack = __atomic_exchange_n(&resultMiddle, resultBack | freshResult, __ATOMIC_ACQ_REL) & 3;
  return true;
}
// The drawing core takes the newest result, if there is one it has not had. True when it did.
inline bool acquire() {
  if (!(__atomic_load_n(&resultMiddle, __ATOMIC_ACQUIRE) & freshResult)) return false;
  resultFront = __atomic_exchange_n(&resultMiddle, resultFront, __ATOMIC_ACQ_REL) & 3;
  result = &results[resultFront];
  return true;
}

// ---- What the screens read ------------------------------------------------------------------
// Kept by GlideScreen.h once a frame; FlightScreen.h and MapScreen.h draw from it.
struct Panel {
  // The newest result, steadied.
  bool known = false;     // There is a result, and it is of now.
  bool anyField = false;  // `best` is a field.
  bool inReach = false;   // ...and the glide reaches it.
  Field best;             // The best field in reach, or the one that is least short.
  Chooser chooser;
  // The area as it is drawn: each bearing eased toward the newest result, so the edge moves
  // and never jumps.
  bool area = false;
  float shownNm[radials] = {};
  float areaLit = 0;  // 0..1, fading in and out.
  uint32_t easedAt = 0;
  // A glide that has been declared.
  bool active = false;
  Waypoint to{};
  uint16_t airport = noAirport;
  bool judged = false;  // `now` is a judgement of `to`.
  Field now;
  Watch watch;
  Rounded spare;
  float spareFt = NAN;  // As shown: steady, in round numbers.
  Chooser others;       // The best field that is not `to`.
  bool another = false;
  Field other;
  uint32_t declaredAt = 0, slowSince = 0;
  uint32_t holdingSince = 0;  // Level or climbing at best glide or faster: the engine is giving power.
  uint32_t holdingAt = 0;
  float holdingFpm = NAN;  // The vertical speed over the last several seconds, not its bumps.
  bool holdingSaid = false;
  uint32_t turnedBackAt = 0;  // When the leg last started again from over the field (GlideScreen.h).
  bool escaping = false;      // The director was escaping the ground ahead last frame.

  bool onSpeed = false;  // Within 3 kt of best glide; lost again at 5.
  // The Emergency page's list: the fields its rows glide to, worked out as it opens.
  static constexpr int offers = 4;
  bool listing = false, offeredActive = false;  // The page was open last frame; what its rows were worked out for.
  uint16_t offer[offers] = {noAirport, noAirport, noAirport, noAirport};
  // What was said last, shown for a few seconds.
  char notice[56] = "";
  bool noticeCaution = false;
  uint32_t noticeAt = 0;
  // The fields the glide reaches, for the marks and tags. One joins with 100 ft in hand and
  // leaves at none, so a field on the edge does not blink.
  uint16_t reached[fieldCapacity] = {};
  int reachedCount = 0;
  bool reaches(uint16_t airport) const {
    for (int i = 0; i < reachedCount; i++)
      if (reached[i] == airport) return true;
    return false;
  }
  void noteReached(const Result& r) {
    uint16_t next[fieldCapacity];
    int count = 0;
    for (int i = 0; i < r.fieldCount; i++)
      if (r.field[i].spare.ft >= (reaches(r.field[i].airport) ? 0 : 100)) next[count++] = r.field[i].airport;
    for (int i = 0; i < count; i++) reached[i] = next[i];
    reachedCount = count;
  }
};
Panel* panel = psram::make<Panel>();

inline const Field* fieldOf(const Result& r, uint16_t airport) {
  for (int i = 0; i < r.fieldCount; i++)
    if (r.field[i].airport == airport) return &r.field[i];
  return nullptr;
}
// Feet to spare gliding to a waypoint from where the aircraft is now, for any page that lists
// places: NAN when there is no position, altitude or elevation to work it out from. Over the
// stored ground when the worker has judged that field (the nearest dozen and the one being
// flown to; `checked` says so), else by wind, turn and arrival height alone.
inline float spareFor(const Waypoint& w, bool* checked = nullptr) {
  if (checked) *checked = false;
  if (!ask.want) return NAN;
  if (panel->known) {
    int index = w.kind == AirportPoint ? findAirport(w) : -1;
    const Field* f = index >= 0 ? fieldOf(*result, uint16_t(index)) : nullptr;
    if (!f && result->toIs(w.latitude, w.longitude)) f = &result->toField;
    if (f && f->spare.ft > -90000) {
      if (checked) *checked = result->terrain;
      return f->spare.ft;
    }
  }
  if (w.elevationFt == unknownElevation) return NAN;
  float north, east;
  ask.offset(w.latitude, w.longitude, north, east);
  float nm = sqrtf(north * north + east * east) / metresPerNm;
  return ask.spareFt(nm > .001f ? atan2f(east, north) / degree : 0, nm, w.elevationFt);
}
}  // namespace glide
