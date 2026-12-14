// Desktop checks of the approach pack reader and the approach engine. Reads tests/data/approach/
// approaches.bin, a pack of three Seattle-area airports made from public-domain FAA data:
//   python -I tools/plates/pack.py --airports KPAE,KBFI,KSEA --us-only --out tests/data/approach/approaches.bin
// and flies their approaches in a small closed loop: the flight director's intercept law, standard-rate
// turns, a climb and descent law. Given a folder holding a full pack (approach/approaches.bin), it also
// flies every approach in it and reports the ones that go wrong. Build from the project root:
//   g++ -std=c++17 -O1 -Wall -o .build/ApproachChecks tests/ApproachChecks.cpp
//   .build/ApproachChecks [.build/assets/plates/card]
#include "../firmware/panel/Approach.h"
#include "../firmware/panel/FlightDirector.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#define CHECK(condition)                                                                 \
  do {                                                                                   \
    if (!(condition)) {                                                                  \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
      std::exit(1);                                                                      \
    }                                                                                    \
  } while (0)

using namespace approach;

namespace {
int findApproach(const Airport& a, const char* ident) {
  for (unsigned i = 0; i < a.block->approaches; i++) {
    char name[9];
    approachpack::name<8>(name, a.approaches[i].ident);
    if (!strcmp(name, ident)) return int(i);
  }
  return -1;
}

struct Flight {
  double latitude, longitude;
  float track, altitudeFt, groundKt = 100;
  // Results.
  float worstFinalCrossTrack = 0, worstPathError = 0, lowest = 1e9f;
  bool reachedFinal = false, wentMissed = false, belowMinimums = false, held = false;
  int seconds = 0;
};

// One second of flight: turn toward what the director asks, climb or descend toward the target or the path.
void fly(Flight& f, Flyer& flyer, Guidance& g) {
  g = flyer.update(f.latitude, f.longitude, f.altitudeFt, f.groundKt);
  if (!g.valid) return;
  float intercept = FlightDirector::limit(g.crossTrackNm * FlightDirector::interceptPerNm, -45, 45);
  float wanted = FlightDirector::wrap(g.desiredTrack - intercept - f.track);
  f.track = wrap360(f.track + FlightDirector::limit(wanted, -3, 3));
  float vs = 0;
  if (g.pastMissedPoint)
    vs = 700;  // Nothing in sight at the missed approach point: the pilot climbs away, and the missed
               // approach begins.
  else if (g.onFinal && isfinite(g.pathAltitudeFt))
    vs = g.pathFpm + FlightDirector::limit((g.pathAltitudeFt - f.altitudeFt) * FlightDirector::pathGain, -600, 600);
  else if (isfinite(g.targetAltitudeFt))
    vs = FlightDirector::limit((g.targetAltitudeFt - f.altitudeFt) * 5, -1000, 700);
  f.altitudeFt += vs / 60;
  double nm = f.groundKt / 3600.0;
  f.latitude += nm * cos(f.track * .0174533) / 60;
  f.longitude += nm * sin(f.track * .0174533) / (60 * cos(f.latitude * .0174533));
  f.seconds++;
  if (g.onFinal) {
    f.reachedFinal = true;
    // Judge the final once established: inside the last 4 NM.
    if (isfinite(g.thresholdNm) && g.thresholdNm < 4 && g.thresholdNm > .2f) {
      f.worstFinalCrossTrack = fmaxf(f.worstFinalCrossTrack, fabsf(g.crossTrackNm));
      if (isfinite(g.pathAltitudeFt)) f.worstPathError = fmaxf(f.worstPathError, fabsf(g.pathAltitudeFt - f.altitudeFt));
    }
    f.lowest = fminf(f.lowest, f.altitudeFt);
  }
  f.belowMinimums |= g.belowMinimums;
  f.wentMissed |= g.missed;
  f.held |= g.holding;
}

// Starts 6 NM outside the procedure's first fix, heading for it, 500 ft above its altitude.
Flight startOf(Flyer& flyer) {
  const Procedure& p = flyer.procedure;
  const Step& first = p.steps[0];
  Flight f{};
  float away = isfinite(p.finalCourse) ? p.finalCourse : 0;
  if (p.count > 1 && isfinite(p.steps[1].x) && isfinite(first.x)) away = bearingOf(p.steps[1].x - first.x, p.steps[1].y - first.y);
  float x = (isfinite(first.x) ? first.x : 0) - 6 * sinDeg(away), y = (isfinite(first.y) ? first.y : 0) - 6 * cosDeg(away);
  p.toEarth(x, y, f.latitude, f.longitude);
  f.track = away;
  float floor = NAN;
  // The first altitude up to the final fix; the runway's crossing height or the missed approach's is no place to
  // start from.
  int last = p.finalFix >= 0 ? p.finalFix : int(p.count) - 1;
  for (unsigned i = 0; i < p.count && !isfinite(floor) && int(i) <= last; i++)
    floor = floorOf(p.steps[i]);
  f.altitudeFt = isfinite(floor) ? floor + 500 : 4000;
  flyer.start(f.latitude, f.longitude);
  return f;
}

void checkPaine() {
  std::string here = __FILE__, root = here.substr(0, here.find_last_of("/\\")) + "/data";  // Run from anywhere.
  CHECK(approachpack::open(root.c_str()));
  CHECK(approachpack::pack.count == 3 && !strcmp(approachpack::pack.header.faaCycle, "2612"));
  int index = approachpack::find("KPAE");
  CHECK(index >= 0 && approachpack::find("KXXX") < 0);
  Airport a;
  CHECK(approachpack::load(index, a));
  int ils = findApproach(a, "I16RZ");
  CHECK(ils >= 0);
  const Approach& ap = a.approaches[ils];
  // The plate charts the ILS and the localizer together; CIFP codes each, and each takes its half.
  CHECK(!strcmp(a.text(ap.name), "ILS Z RWY 16R"));
  int loc16 = findApproach(a, "L16RZ");
  CHECK(loc16 < 0 || !strcmp(a.text(a.approaches[loc16].name), "LOC Z RWY 16R"));
  CHECK(ap.type == Ils && (ap.flags & Coded) && (ap.flags & Briefed) && (ap.flags & VerticalPath));
  CHECK(ap.navFrequency == 10930 && !strncmp(ap.navIdent, "IPAE", 4));
  CHECK(strstr(a.text(ap.missedText), "ECEPO") && strstr(a.text(ap.needs), "ILS"));
  // The plate's minimums: S-ILS 770 and RVR 1800 for category A; the localizer 940.
  Minimums m = chooseMinimums(a, ap, 0, true);
  CHECK(m.decision && m.altitudeFt == 770 && m.visibility == (0x8000 | 18));
  Minimums loc = chooseMinimums(a, ap, 0, false);
  CHECK(!loc.decision && loc.altitudeFt == 940);
  char vis[16];
  approachpack::formatVisibility(vis, sizeof(vis), 0x8000 | 18);
  CHECK(!strcmp(vis, "RVR 1800"));
  approachpack::formatVisibility(vis, sizeof(vis), 175);
  CHECK(!strcmp(vis, "1 3/4"));

  // Through the CVV transition, down the glideslope, the missed approach, and into the hold at ECEPO.
  Flyer flyer;
  int cvv = -1;
  for (unsigned t = 0; t < ap.transitionCount; t++)
    if (!strncmp(a.transitions[ap.transitionFirst + t].name, "CVV", 3)) cvv = int(t);
  CHECK(cvv >= 0);
  CHECK(buildCoded(flyer.procedure, a, unsigned(ils), cvv, 15.5f));
  const Procedure& p = flyer.procedure;
  CHECK(p.finalFix > 0 && p.missedPoint > p.finalFix && p.missedFirst == p.missedPoint + 1);
  CHECK(!strcmp(p.steps[p.finalFix].fix, "JUGBA") && fabsf(p.pathAngle - 3) < .01f);
  CHECK(fabsf(remainderf(p.finalCourse - (163 + p.variation), 360)) < 1.5f);
  flyer.minimums = m;
  Flight f = startOf(flyer);
  Guidance g;
  bool sawPath = false, glidepath = false;
  float atMinimumsNm = NAN;
  PathCaution caution;  // A stabilized approach, down the path to the minimums: never GLIDEPATH.
  while (f.seconds < 3600 && !f.held) {
    float before = f.altitudeFt;
    fly(f, flyer, g);
    sawPath |= g.onFinal && isfinite(g.pathAltitudeFt);
    if (g.belowMinimums && !isfinite(atMinimumsNm)) atMinimumsNm = g.thresholdNm;
    glidepath |= caution.update(g, p, true, f.altitudeFt, (f.altitudeFt - before) * 60, uint32_t(f.seconds) * 1000);
  }
  CHECK(!glidepath);
  std::printf("KPAE ILS Z 16R from CVV: final within %.2f NM and %.0f ft, minimums %.2f NM out, step %d %s at %.0f ft "
              "after %d min\n", f.worstFinalCrossTrack, f.worstPathError, atMinimumsNm, flyer.step,
              p.steps[flyer.step].fix, f.altitudeFt, f.seconds / 60);
  CHECK(f.reachedFinal && sawPath && f.wentMissed && f.held);
  CHECK(f.worstFinalCrossTrack < .1f);
  CHECK(f.worstPathError < 60);
  // 770 ft on a 3 degree path from a 619 ft threshold crossing: about half a mile out.
  CHECK(atMinimumsNm > .3f && atMinimumsNm < .7f);
  CHECK(!strcmp(p.steps[flyer.step].fix, "ECEPO") && f.altitudeFt > 2900);

  // Go-around before the missed approach point: straight into the missed approach.
  f = startOf(flyer);
  for (int i = 0; i < 3600 && !(g.onFinal && g.thresholdNm < 2); i++) fly(f, flyer, g);
  CHECK(g.onFinal && flyer.goAround(f.latitude, f.longitude));
  fly(f, flyer, g);
  CHECK(g.missed && flyer.step >= p.missedFirst && g.targetAltitudeFt == 3000);

  a.release();
  approachpack::close();
}

// Joining from inside the final: an aircraft already going down it flies to the fix ahead, on the default
// join and on vectors to final, and is never turned back to the final fix behind it.
void checkJoin() {
  std::string here = __FILE__, root = here.substr(0, here.find_last_of("/\\")) + "/data";
  CHECK(approachpack::open(root.c_str()));
  Airport a;
  CHECK(approachpack::load(approachpack::find("KPAE"), a));
  int ils = findApproach(a, "I16RZ");
  CHECK(ils >= 0);
  {
    Flyer flyer;
    CHECK(buildCoded(flyer.procedure, a, unsigned(ils), -1, 15.5f));
    const Procedure& p = flyer.procedure;
    CHECK(p.finalFix > 0 && p.missedPoint > p.finalFix && isfinite(p.tx));
    unsigned faf = unsigned(p.finalFix);
    float course = p.finalCourse, ux = sinDeg(course), uy = cosDeg(course);
    auto at = [&](float outNm, float rightNm, double& latitude, double& longitude) {
      p.toEarth(p.tx - ux * outNm + uy * rightNm, p.ty - uy * outNm - ux * rightNm, latitude, longitude);
    };
    float fafNm = hypotf(p.steps[faf].x - p.tx, p.steps[faf].y - p.ty);
    CHECK(fafNm > 3);
    double latitude, longitude;
    // Two miles out, going down the final: past the final fix, to a fix that lies ahead.
    at(2, 0, latitude, longitude);
    unsigned to = joinStep(p, faf, latitude, longitude, course);
    CHECK(to > faf && int(to) <= p.missedPoint);
    CHECK(joinStep(p, 0, latitude, longitude, course) == to);
    // The same place with no track known, going the other way, or four miles to the side: as before.
    CHECK(joinStep(p, faf, latitude, longitude, NAN) == faf);
    CHECK(joinStep(p, faf, latitude, longitude, wrap360(course + 180)) == faf);
    at(2, 4, latitude, longitude);
    CHECK(joinStep(p, faf, latitude, longitude, course) == faf);
    // Outside the final fix the final fix is the one to join at, and the aircraft is on the final.
    at(fafNm + 1.5f, .3f, latitude, longitude);
    CHECK(joinStep(p, faf, latitude, longitude, course) == faf);
    CHECK(joinStep(p, 0, latitude, longitude, course) > 0);
    // Well outside the first fix, or past the runway: on none of it.
    at(fafNm + 30, 0, latitude, longitude);
    CHECK(joinStep(p, 0, latitude, longitude, course) == 0);
    at(-1.5f, 0, latitude, longitude);
    CHECK(joinStep(p, 0, latitude, longitude, course) == 0);

    // Flown: vectors to final chosen two miles out, on the path. Straight down to the runway and the missed.
    Flight f{};
    at(2, .1f, f.latitude, f.longitude);
    f.track = course;
    f.altitudeFt = p.thresholdCrossFt + 2 * 318;
    flyer.minimums = chooseMinimums(a, a.approaches[ils], 0, true);
    flyer.start(f.latitude, f.longitude);
    flyer.vectorsToFinal(f.latitude, f.longitude, f.track);
    CHECK(flyer.step > faf);
    Guidance g;
    fly(f, flyer, g);
    CHECK(g.onFinal && g.toGoNm > 0 && fabsf(remainderf(g.desiredTrack - course, 360)) < 2);
    CHECK(fabsf(remainderf(g.bearingToFix - course, 360)) < 10);
    float turned = 0;
    PathCaution caution;
    while (f.seconds < 600 && !f.wentMissed) {
      float before = f.altitudeFt;
      fly(f, flyer, g);
      turned = fmaxf(turned, fabsf(remainderf(f.track - course, 360)));
      CHECK(!caution.update(g, p, true, f.altitudeFt, (f.altitudeFt - before) * 60, uint32_t(f.seconds) * 1000));
    }
    std::printf("KPAE ILS Z 16R joined two miles out: missed after %d s, never more than %.0f degrees off the final\n",
                f.seconds, turned);
    CHECK(f.wentMissed && f.seconds < 200 && turned < 20);
  }
  for (float side : {0.f, 6.f}) {
    // Vectors to final chosen on the wrong side: 15 NM past the runway going away from the final fix, on the
    // centre line or 6 NM to its side. First to a point on the final's line 4 NM outside the final fix, at
    // the fix's altitude, then round onto the final: established on it, at that altitude, when the fix is
    // passed.
    Flyer flyer;
    CHECK(buildCoded(flyer.procedure, a, unsigned(ils), -1, 15.5f));
    const Procedure& p = flyer.procedure;
    unsigned faf = unsigned(p.finalFix);
    float course = p.finalCourse;
    Flight f{};
    p.toEarth(p.tx + sinDeg(course) * 15 + cosDeg(course) * side,
              p.ty + cosDeg(course) * 15 - sinDeg(course) * side, f.latitude, f.longitude);
    f.track = wrap360(course + 180);
    f.altitudeFt = 3000;
    flyer.minimums = chooseMinimums(a, a.approaches[ils], 0, true);
    flyer.start(f.latitude, f.longitude);
    flyer.vectorsToFinal(f.latitude, f.longitude, f.track);
    CHECK(flyer.step == faf && !strcmp(p.steps[faf].fix, "JOIN") && p.finalFix == int(faf) + 1 &&
          p.missedFirst == p.missedPoint + 1);
    CHECK(!strcmp(p.steps[faf + 1].fix, "JUGBA") && p.steps[faf].altitude1 == 3000);
    Guidance g;
    float lowestBefore = 1e9f;
    while (f.seconds < 3600 && !g.onFinal) {
      fly(f, flyer, g);
      lowestBefore = fminf(lowestBefore, f.altitudeFt);
    }
    std::printf(
        "KPAE ILS Z 16R vectors to final from 15 NM past the runway, %.0f NM aside: on the final after %d s, "
        "%.2f NM off it, %.0f degrees off its course, never under %.0f ft before it\n",
        side, f.seconds, g.crossTrackNm, fabsf(remainderf(f.track - course, 360)), lowestBefore);
    CHECK(g.onFinal && fabsf(g.crossTrackNm) < .3f && fabsf(remainderf(f.track - course, 360)) < 15 &&
          lowestBefore > 2950);
  }
  {
    // No missed approach coded, as on a Canadian plate whose missed approach fix is not placed: past the missed
    // approach point the aircraft is missed and keeps the final's course. It never turns back to the point.
    Flyer flyer;
    CHECK(buildCoded(flyer.procedure, a, unsigned(ils), -1, 15.5f));
    Procedure& p = flyer.procedure;
    p.count = uint8_t(p.missedPoint + 1);
    p.missedFirst = -1;
    float course = p.finalCourse;
    Flight f{};
    p.toEarth(p.tx - sinDeg(course) * 2, p.ty - cosDeg(course) * 2, f.latitude, f.longitude);
    f.track = course;
    f.altitudeFt = p.thresholdCrossFt + 2 * 318;
    flyer.start(f.latitude, f.longitude);
    flyer.vectorsToFinal(f.latitude, f.longitude, f.track);
    Guidance g;
    float turned = 0;
    int missedAt = -1;
    while (f.seconds < 600) {
      fly(f, flyer, g);
      turned = fmaxf(turned, fabsf(remainderf(f.track - course, 360)));
      if (f.wentMissed && missedAt < 0) missedAt = f.seconds;
    }
    std::printf("KPAE ILS Z 16R with no missed approach coded: missed after %d s, never more than %.0f degrees off\n",
                missedAt, turned);
    CHECK(missedAt > 0 && missedAt < 200 && turned < 5);
  }
  a.release();
  approachpack::close();
}

// GLIDEPATH (PathCaution): well below the path on the final, from 1,000 ft down to 150 ft over the touchdown
// zone, by 1.3 dots of a glideslope (never under 50 ft), held 2 s. KPAE's ILS 16R: a 3 degree path.
void checkGlidepath() {
  std::string here = __FILE__, root = here.substr(0, here.find_last_of("/\\")) + "/data";
  CHECK(approachpack::open(root.c_str()));
  Airport a;
  CHECK(approachpack::load(approachpack::find("KPAE"), a));
  int ils = findApproach(a, "I16RZ");
  CHECK(ils >= 0);
  Flyer flyer;
  CHECK(buildCoded(flyer.procedure, a, unsigned(ils), -1, 15.5f));
  flyer.minimums = chooseMinimums(a, a.approaches[ils], 0, true);
  CHECK(flyer.minimums.decision);
  const Procedure& p = flyer.procedure;
  CHECK(fabsf(p.pathAngle - 3) < .01f && isfinite(p.fieldFt));
  float course = p.finalCourse, slope = tanf(p.pathAngle * .0174533f);
  // On the final's centre line `outNm` from the threshold; the path's height over the touchdown zone there.
  auto place = [&](float outNm, double& latitude, double& longitude) {
    p.toEarth(p.tx - sinDeg(course) * outNm, p.ty - cosDeg(course) * outNm, latitude, longitude);
  };
  auto pathHeight = [&](float outNm) { return p.thresholdCrossFt + outNm * feetPerNm * slope - p.fieldFt; };
  auto outFor = [&](float heightFt) { return (heightFt + p.fieldFt - p.thresholdCrossFt) / (feetPerNm * slope); };
  double latitude, longitude;
  place(4, latitude, longitude);
  flyer.start(latitude, longitude);
  flyer.vectorsToFinal(latitude, longitude, course);
  // The guidance at `outNm`, `heightFt` over the touchdown zone, and the caution's answer.
  auto at = [&](PathCaution& c, float outNm, float heightFt, float vsFpm, uint32_t now, bool guided = true) {
    double la, lo;
    place(outNm, la, lo);
    Guidance g = flyer.update(la, lo, p.fieldFt + heightFt, 100);
    CHECK(g.onFinal && !g.missed && isfinite(g.pathAltitudeFt));
    return c.update(g, p, guided, p.fieldFt + heightFt, vsFpm, now);
  };
  // The margin: 1.3 dots is 15 % of the path's height on a 3 degree path, never under 50 ft.
  CHECK(fabsf(PathCaution::marginFt(1000, 3, 1.3f, 50) - 152) < 2 && PathCaution::marginFt(200, 3, 1.3f, 50) == 50);
  float out600 = outFor(750);  // Where the path is 750 ft over the runway: 150 ft low at 600 ft is past 114.
  CHECK(PathCaution::marginFt(pathHeight(out600), 3, 1.3f, 50) < 120);
  {
    // On the path, then 150 ft low at 600 ft: GLIDEPATH after 2 s, not before. Starts at 0 ms, the sentinel.
    PathCaution c;
    CHECK(!at(c, out600 + .2f, pathHeight(out600 + .2f), -530, 0));
    CHECK(!at(c, out600, 600, -530, 0));  // Stamped 1, not 0: one millisecond later.
    for (uint32_t t = 100; t <= 2000; t += 100) CHECK(!at(c, out600, 600, -530, t));
    CHECK(at(c, out600, 600, -530, 2001));
    // Back up to 1.1 dots low: still raised. Inside one dot: cleared.
    float h = pathHeight(out600);
    CHECK(at(c, out600, h - PathCaution::marginFt(h, 3, 1.1f, 0), -300, 2100));
    CHECK(!at(c, out600, h - PathCaution::marginFt(h, 3, .9f, 0), -300, 2200));
    // A bump below for 1.5 s: nothing.
    for (uint32_t t = 2300; t <= 3800; t += 100) CHECK(!at(c, out600, 600, -900, t));
    CHECK(!at(c, out600, h, -530, 3900));
    // The same 150 ft low on an approach flown to an MDA (its path is advisory): never.
    PathCaution m;
    CHECK(!at(m, out600 + .2f, pathHeight(out600 + .2f), -530, 0, false));
    for (uint32_t t = 0; t <= 5000; t += 100) CHECK(!at(m, out600, 600, -530, t, false));
    // No altitude: nothing.
    Guidance g = flyer.update(latitude, longitude, NAN, 100);
    CHECK(!c.update(g, p, true, NAN, NAN, 4000));
  }
  {
    // Level below the path before joining it from below, the path coming down to the aircraft: never. 900 ft
    // over the runway from 3.5 NM, 270 ft low at first, at 100 kt.
    PathCaution c;
    float outNm = 3.5f;
    CHECK(pathHeight(outNm) - 900 > PathCaution::marginFt(pathHeight(outNm), 3, 1.3f, 50) + 50);
    for (uint32_t t = 0; pathHeight(outNm) > 900; t += 100, outNm -= 100 / 36000.f) CHECK(!at(c, outNm, 900, 0, t));
    // Joined, it follows the path. Then it sinks below it: GLIDEPATH.
    uint32_t t = 100000;
    for (; pathHeight(outNm) > 600; t += 100, outNm -= 100 / 36000.f) CHECK(!at(c, outNm, pathHeight(outNm), -530, t));
    bool raised = false;
    for (int i = 0; i < 40; i++, t += 100, outNm -= 100 / 36000.f) raised = at(c, outNm, pathHeight(outNm) - 150, -530, t);
    CHECK(raised);
    // Below the floor, 150 ft over the runway, the pilot lands on what is seen: cleared, however low.
    CHECK(!at(c, outFor(300), 140, -530, t));
    // A jump along the final starts it again: low at once, then 2 s.
    PathCaution j;
    CHECK(!at(j, out600 + .2f, pathHeight(out600 + .2f), -530, 0));
    for (uint32_t s = 100; s <= 2100; s += 100) at(j, out600, 600, -530, s);
    CHECK(j.on);
    CHECK(!at(j, out600 + 1, pathHeight(out600 + 1) - 200, -530, 2200) && !j.captured);
  }
  {
    // Joined below the path and going down at the path's rate, never having reached it: armed by the descent.
    PathCaution c;
    bool raised = false;
    for (uint32_t t = 0; t <= 2500; t += 100) raised = at(c, out600, 600, -600, t);
    CHECK(raised);
    // Going down more slowly than the path, coming up to it: not armed.
    PathCaution d;
    for (uint32_t t = 0; t <= 5000; t += 100) CHECK(!at(d, out600, 600, -300, t));
  }
  {
    // The missed approach, wherever the path would have been: nothing, and a raised caution clears.
    PathCaution c;
    CHECK(!at(c, out600 + .2f, pathHeight(out600 + .2f), -530, 0));
    for (uint32_t t = 100; t <= 2100; t += 100) at(c, out600, 600, -530, t);
    CHECK(c.on);
    place(out600, latitude, longitude);
    CHECK(flyer.goAround(latitude, longitude));
    Guidance g = flyer.update(latitude, longitude, p.fieldFt + 600, 100);
    CHECK(g.missed && !c.update(g, p, true, p.fieldFt + 600, 500, 2200) && !c.on);
  }
  a.release();
  approachpack::close();
}

// A missed approach whose fix is not placed (a CAP plate's "Climb to 2400 track 167° to PETGI"): the pack
// codes the clause's own track and altitude, CA for a track and VA for a heading. Flown up to the altitude on
// the printed course, made true with the plate's variation, then level there on it: no climb past the
// altitude and no turn the plate does not print. KPAE's ILS stands in for the CAP final; still air, so the
// heading and the track are the same course.
void checkMissedToAltitude() {
  std::string here = __FILE__, root = here.substr(0, here.find_last_of("/\\")) + "/data";
  CHECK(approachpack::open(root.c_str()));
  Airport a;
  CHECK(approachpack::load(approachpack::find("KPAE"), a));
  int ils = findApproach(a, "I16RZ");
  CHECK(ils >= 0);
  for (uint8_t term : {uint8_t(CA), uint8_t(VA)}) {
    Flyer flyer;
    CHECK(buildCoded(flyer.procedure, a, unsigned(ils), -1, 15.5f));
    Procedure& p = flyer.procedure;
    CHECK(p.missedFirst > 0);
    Leg l{};
    l.latitude = l.longitude = NAN;
    l.centerLatitude = l.centerLongitude = NAN;
    l.pathTerm = term;
    l.roles = MissedStart;
    l.course10 = 1670;  // 167° magnetic, as printed.
    l.altitude1 = 2400;
    l.altitude2 = noAltitude;
    l.altitudeKind = '+';
    p.steps[p.missedFirst] = stepOf(p, l, true);
    p.count = uint8_t(p.missedFirst + 1);
    const Step& s = p.steps[p.missedFirst];
    // Made true with the variation packed for the airport (a CAP plate's VAR), not the panel's model.
    CHECK(a.entry().variation10 && fabsf(p.variation - a.entry().variation10 / 10.f) < .01f);
    CHECK(s.kind == CourseToAltitude && fabsf(remainderf(s.course - (167 + p.variation), 360)) < .01f);
    flyer.minimums = chooseMinimums(a, a.approaches[ils], 0, true);
    Flight f = startOf(flyer);
    Guidance g;
    int levelFor = 0;
    float highest = 0;
    while (f.seconds < 3600 && levelFor < 600) {
      fly(f, flyer, g);
      if (g.missed && f.altitudeFt > 2350) {
        levelFor++;
        highest = fmaxf(highest, f.altitudeFt);
      }
    }
    std::printf("Missed approach %s 167° to 2400: level for %d s, highest %.0f ft, track %.1f°, step %d of %d\n",
                term == CA ? "track" : "heading", levelFor, highest, f.track, flyer.step, p.count);
    CHECK(f.wentMissed && levelFor == 600);
    CHECK(flyer.step == p.missedFirst && g.targetAltitudeFt == 2400);
    CHECK(highest < 2450 && fabsf(remainderf(f.track - s.course, 360)) < 1);
    CHECK(fabsf(remainderf(g.desiredTrack - s.course, 360)) < .01f);
    // At the altitude the coded steps are done, and the panel shows the plate's words for the rest.
    CHECK(g.ended);
  }
  a.release();
  approachpack::close();
}

// The flight director's path mode: the path's rate, corrected toward it, and holding when it is lost.
void checkPathMode() {
  FlightDirector fd;
  FdInputs in;
  in.bank = 0;
  in.pitch = 0;
  in.heading = in.track = 180;
  in.tasKt = in.iasKt = 100;
  in.altitudeFt = 2000;
  in.vsFpm = -500;
  fd.engage(in);
  fd.selectedAltitude = 3000;  // The missed approach's, set ahead.
  in.pathFt = 2100;
  in.pathFpm = -530;
  CHECK(fd.selectPath(in));
  fd.update(in, .1f, 100);
  CHECK(fd.vertical == FlightDirector::Glidepath && fd.rateTarget == -530 + 400);  // 100 ft low: shallower.
  CHECK(!strcmp(fd.verticalName(), "PATH") && fd.selectedAltitude == 3000);     // The missed altitude, kept.
  in.pathFt = NAN;
  fd.update(in, .1f, 200);
  CHECK(fd.vertical == FlightDirector::Altitude && fd.selectedAltitude == 2000 && fd.verticalFlashing(300));
}

// Every approach of a full pack, flown once from its first fix: the ones that fail are listed. The Canadian
// ones, whose legs were read off the CAP plates (tools/plates/procedure.py), are counted apart: each must
// reach its final, hold it and the path, and go missed, and one that does not fails the check. The NAV
// CANADA data stays out of the test pack in tests/, so this runs on a full pack only.
void flyAll(const char* root) {
  if (!approachpack::open(root)) {
    std::printf("no pack under %s\n", root);
    return;
  }
  unsigned flown = 0, failed = 0, unbuilt = 0, skipped = 0, cap = 0, capFailed = 0, capNotFlown = 0, usNotFlown = 0;
  for (uint32_t i = 0; i < approachpack::pack.count; i++) {
    Airport a;
    if (!approachpack::load(int(i), a)) {
      std::printf("  %s: block does not check out\n", approachpack::pack.airports[i].ident);
      failed++;
      continue;
    }
    for (unsigned k = 0; k < a.block->approaches; k++) {
      const Approach& ap = a.approaches[k];
      // Every approach with a path is flown, whatever it needs (RNP AR, a helicopter, a special procedure): the
      // panel flies them all and leaves the authorization to the crew.
      if (!a.usable[k]) {
        skipped++;
        continue;
      }
      bool fromCap = ap.flags & FromCap;
      if (!(ap.flags & Coded)) {
        (fromCap ? capNotFlown : usNotFlown)++;
        CHECK(*a.text(ap.missing));  // An approach packed without a path says what is missing.
        continue;
      }
      Flyer flyer;
      bool built = (ap.flags & Coded) && buildCoded(flyer.procedure, a, k, ap.transitionCount ? 0 : -1, 0);
      if (!built) {
        if (!(ap.flags & CirclingOnly)) unbuilt++;
        CHECK(!fromCap);  // A coded Canadian approach always builds.
        continue;
      }
      flyer.minimums = chooseMinimums(a, ap, 1, ap.flags & VerticalPath);
      Flight f = startOf(flyer);
      Guidance g;
      while (f.seconds < 10800 && !f.wentMissed) fly(f, flyer, g);  // Some transitions start 170 NM out.
      flown++;
      cap += fromCap;
      bool straightIn = isfinite(flyer.procedure.tx) && !(ap.flags & CirclingOnly);
      bool bad = !f.reachedFinal || !f.wentMissed || (straightIn && f.worstFinalCrossTrack > .3f) ||
                 (straightIn && isfinite(flyer.procedure.thresholdCrossFt) && flyer.procedure.pathAngle > 0 &&
                  f.worstPathError > 150);
      if (bad) {
        failed++;
        capFailed += fromCap;
        if (failed <= 30)
          std::printf("  %s %-32s final %d missed %d xtk %.2f path %.0f step %d/%d after %d s\n", a.entry().ident,
                      a.text(ap.name), f.reachedFinal, f.wentMissed, f.worstFinalCrossTrack, f.worstPathError,
                      flyer.step, flyer.procedure.count, f.seconds);
      }
    }
    a.release();
  }
  std::printf("full pack: %u approaches flown (%u read off CAP plates), %u went wrong (%u from CAP), %u not built, "
              "%u unusable; packed without a path, each saying what is missing: %u CAP, %u US\n",
              flown, cap, failed, capFailed, unbuilt, skipped, capNotFlown, usNotFlown);
  approachpack::close();
  CHECK(!capFailed);
}
}  // namespace

int main(int argc, char** argv) {
  checkPaine();
  checkJoin();
  checkPathMode();
  checkGlidepath();
  checkMissedToAltitude();
  if (argc > 1) flyAll(argv[1]);
  std::puts("Approach checks passed.");
  return 0;
}
