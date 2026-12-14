// The heading from the gyro, the compass and the GPS track (firmware/panel/HeadingFusion.h), on the desktop:
// drives and flights with a compass that is right, wrong by a card, or wrong without pattern; a GPS that is
// right, jammed or spoofed. An optional argument replays a private blackbox heading export.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <functional>
#include <vector>
#include "../firmware/panel/HeadingFusion.h"

using namespace compass;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) failures++;
}
uint32_t seed = 4242;
float uniform() {
  seed = seed * 1664525u + 1013904223u;
  return (seed >> 8) * (1.f / 16777216.f);
}
float normal() {
  float u = uniform() + 1e-7f, v = uniform();
  return sqrtf(-2 * logf(u)) * cosf(6.2831853f * v);
}
float err(float a, float b) { return fabsf(wrap180(a - b)); }

// What the world is at a moment: the true magnetic heading of the nose, the vehicle's speed and the rest.
struct Truth {
  float heading = 0;     // Magnetic.
  float knots = 0;       // Over the ground on the wheels; true airspeed in the air.
  bool airborne = false;
  float windFromDeg = 0, windKt = 0;  // True.
  float bank = 0;
  bool onGround = true;  // Not airborne, and the air-ground state knows it (false: still being told).
};
struct World {
  float variation = -10.3f;  // Toronto.
  float gyroZero = 123, gyroBias = .004f;  // Degrees, degrees a second.
  float yawDrift = 0;  // What the bias has turned the yaw by so far: carried from one run to the next.
  std::function<float(float)> compassError = [](float) { return 0.f; };  // Of the true heading, degrees.
  std::function<bool(float)> compassFits = [](float) { return true; };
  std::function<bool(float)> compassThere = [](float) { return true; };  // False: no magnetic heading.
  float compassNoise = 2.5f;
  bool pod = true;
  // The GPS: fix, interference, and a spoofer's track in place of the truth (NAN: none).
  std::function<bool(float)> fix = [](float) { return true; };
  std::function<bool(float)> interference = [](float) { return false; };
  std::function<float(float, float)> spoofTrack = [](float, float) { return NAN; };
};
struct Stats {
  std::vector<float> errors;  // Shown against the truth, once settled.
  int compassOut = 0, gpsOut = 0, disagree = 0, samples = 0;
  // The GPS's own heading further from the truth than three times the error it claims, and 2 degrees:
  // samples, while it claims to be good enough to show (under 15 degrees).
  int gpsOverclaimed = 0;
  float gpsWorst = 0;  // Its worst error while it so claims.
  float percentile(float p) {
    if (errors.empty()) return NAN;
    std::vector<float> e = errors;
    std::sort(e.begin(), e.end());
    return e[size_t(p * (e.size() - 1))];
  }
};
// Runs `seconds` of `path` (the truth at a time) through the fusion at 50 Hz with the GPS at 5 Hz, from
// `from` seconds on counting the shown heading's error.
Stats run(HeadingFusion& f, World& w, const std::function<Truth(float)>& path, float seconds, float from,
          float startAt = 0) {
  Stats s;
  float& yawDrift = w.yawDrift;
  uint32_t epoch = 0;
  for (float t = startAt; t < startAt + seconds; t += .02f) {
    Truth tr = path(t);
    yawDrift += w.gyroBias * .02f;
    HeadingInputs in;
    in.now = uint32_t(t * 1000) + 1;
    in.gyroYaw = wrap360(tr.heading - w.gyroZero + yawDrift + .05f * normal());
    in.bank = tr.bank;
    bool fits = w.compassFits(t);
    in.compass = wrap360(tr.heading + w.compassError(tr.heading) + w.compassNoise * normal());
    if (!w.compassThere(t)) in.compass = NAN;
    in.compassSigma = 4;
    in.fieldFits = fits ? 1 : 0;
    in.variation = w.variation;
    in.airborne = tr.airborne;
    in.onGround = tr.onGround;
    in.tasKt = tr.airborne && w.pod ? tr.knots : NAN;
    // The GPS every 200 ms, its solution 120 ms late.
    if (int(t * 50 + .5f) % 10 == 0) epoch++;
    in.epoch = epoch;
    in.fixAt = uint32_t((floorf(t * 5) / 5) * 1000) + 1;
    in.fix = w.fix(t);
    in.interference = w.interference(t);
    float trueHeadingT = tr.heading + w.variation;
    float vn = tr.knots * cosf(trueHeadingT * .0174533f), ve = tr.knots * sinf(trueHeadingT * .0174533f);
    if (tr.airborne) {
      float to = (tr.windFromDeg + 180) * .0174533f;
      vn += tr.windKt * cosf(to);
      ve += tr.windKt * sinf(to);
    }
    in.knots = hypotf(vn, ve) + .2f * normal();
    in.track = wrap360(atan2f(ve, vn) * 57.29578f + .7f * normal());
    float spoof = w.spoofTrack(t, in.track);
    if (isfinite(spoof)) in.track = spoof;
    in.trackSigma = in.knots > 10 ? 1.2f : 20;
    in.speedSigmaKt = .5f;
    f.update(in);
    if (t >= from) {
      s.samples++;
      if (isfinite(f.degrees)) s.errors.push_back(err(f.degrees, tr.heading));
      s.compassOut += f.verdict == HeadingFusion::CompassOut;
      s.gpsOut += f.verdict == HeadingFusion::GpsOut;
      s.disagree += f.verdict == HeadingFusion::Disagree;
      if (f.gpsRef.valid() && f.gpsRef.sigma() < HeadingFusion::estimateDeg) {
        float e = err(in.gyroYaw + f.gpsRef.theta, tr.heading);
        s.gpsWorst = fmaxf(s.gpsWorst, e);
        s.gpsOverclaimed += e > 3 * f.gpsRef.sigma() + 2;
      }
    }
  }
  return s;
}
// A town drive: straight streets with right-angle corners every 40 s, at 25 to 40 kt, stopping now and then.
Truth townDrive(float t) {
  Truth tr;
  int leg = int(t / 40);
  float into = t - leg * 40;
  static const float turns[] = {90, -90, 90, 90, -90, 180, -90, 90, -90, -90, 90, 45, -135, 90};
  float heading = 30;
  for (int i = 0; i < leg; i++) heading += turns[i % 14];
  // The corner into this leg, in its first 6 s.
  if (into < 6 && leg > 0) heading += turns[(leg - 1) % 14] * (into / 6 - 1);
  tr.heading = wrap360(heading);
  tr.knots = into < 6 ? 10 : into > 36 ? 8 : 30 + 10 * sinf(t * .05f);
  return tr;
}
// A flight: climb out, legs and turns at 100 kt true, 25 kt of wind from 270 true.
Truth flight(float t) {
  Truth tr;
  tr.airborne = true;
  tr.knots = 100;
  tr.windFromDeg = 270;
  tr.windKt = 25;
  int leg = int(t / 60);
  float into = t - leg * 60;
  static const float turns[] = {90, 90, -120, 60, 180, -90, 45, -45, 90};
  float heading = 30;  // The town drive's heading at 120 s: the flight takes off on it.
  for (int i = 0; i < leg; i++) heading += turns[i % 9];
  if (leg > 0) {  // A standard-rate turn, 3 degrees a second, into the leg.
    float turn = turns[(leg - 1) % 9], takes = fabsf(turn) / 3;
    if (into < takes) {
      heading += turn * (into / takes - 1);
      tr.bank = copysignf(15, turn);
    }
  }
  tr.heading = wrap360(heading);
  return tr;
}
// A compass card: a constant, hard iron and soft iron.
float card(float h) {
  float a = h * .0174533f;
  return 6 + 14 * cosf(a) - 5 * sinf(a) + 4 * cosf(2 * a) + 3 * sinf(2 * a);
}

// Proves SNS-135.
void groundGoodCompass() {
  HeadingFusion f;
  World w;
  Stats s = run(f, w, townDrive, 600, 60);
  printf("  good compass, town: p95 %.1f max %.1f, out %d/%d\n", s.percentile(.95f), s.percentile(1), s.compassOut,
         s.gpsOut);
  check(s.percentile(.95f) < 3, "a good compass and GPS in town: within 3 deg (95 %)");
  check(s.compassOut == 0 && s.gpsOut == 0 && s.disagree == 0, "a good compass and GPS: nothing left out");
  check(f.source == HeadingFusion::Both && f.tag() == nullptr && f.chip() == nullptr, "both shown, no tag, no chip");
}

// Proves SNS-136.
void groundCardLearned() {
  HeadingFusion f;
  World w;
  w.compassError = card;
  Stats s = run(f, w, townDrive, 1500, 900);
  printf("  card, town, after 15 min: p95 %.1f; learned %d sectors; card at 0: %.1f (true %.1f), at 90: %.1f (%.1f)\n",
         s.percentile(.95f), f.deviation.sectorsLearned(), f.deviation.at(0), card(0), f.deviation.at(90), card(90));
  check(s.percentile(.95f) < 3, "a compass 24 deg off at worst, learned from the track: within 3 deg (95 %)");
  check(fabsf(f.deviation.at(0) - card(0)) < 3 && fabsf(f.deviation.at(90) - card(90)) < 3 &&
            fabsf(f.deviation.at(225) - card(225)) < 3,
        "the compass card learned within 3 deg at 0, 90 and 225");
  check(f.verdict == HeadingFusion::Agree, "the compass back in once its card is learned");
  // Then the GPS goes for 10 minutes: the compass, with its card, alone.
  w.fix = [](float t) { return t < 1500; };
  Stats lost = run(f, w, townDrive, 600, 1510, 1500);
  printf("  card learned, GPS gone 10 min: p95 %.1f max %.1f, source %d\n", lost.percentile(.95f), lost.percentile(1),
         f.source);
  check(lost.percentile(.95f) < 5, "GPS gone: the compass and its learned card within 5 deg (95 %)");
  check(f.source == HeadingFusion::Compass && f.tag() == nullptr, "GPS gone: the compass's heading, untagged");
  // Kept across a power-off.
  float stored[Deviation::storedFloats];
  f.deviation.store(stored);
  Deviation back;
  check(back.load(stored) && fabsf(back.at(90) - f.deviation.at(90)) < 1.5f, "the card kept across a power-off");
}

// Proves SNS-137.
void groundCompassUseless() {
  // The drive's compass: off by tens of degrees that change with nothing the heading explains.
  HeadingFusion f;
  World w;
  w.compassError = [](float h) { return 60 * sinf(h * .05f) + 50 * sinf(h * .013f + 1); };
  w.compassNoise = 8;
  Stats s = run(f, w, townDrive, 900, 120);
  printf("  useless compass, town: p95 %.1f, compass out %d of %d, chip %s\n", s.percentile(.95f), s.compassOut,
         s.samples, f.chip() ? f.chip() : "-");
  check(s.percentile(.95f) < 4, "a useless compass: the heading from the track within 4 deg (95 %)");
  check(s.compassOut > s.samples * 9 / 10, "a useless compass: left out");
  check(f.source == HeadingFusion::Gps && f.tag() && !strcmp(f.tag(), "GPS"), "a useless compass: tagged GPS");
  check(f.chip() && !strcmp(f.chip(), "HDG GPS"), "a useless compass: HDG GPS on the outside view");
  char why[96];
  printf("  explained: %s\n", f.explain(why, sizeof(why)));
}

// Proves SNS-137.
void groundSpoofed() {
  // A spoofer takes the track and turns it 1 degree a second while the car drives straight on.
  HeadingFusion f;
  World w;
  w.spoofTrack = [](float t, float) { return t > 300 ? wrap360(200 + (t - 300) * 1.f) : NAN; };
  Stats before = run(f, w, townDrive, 300, 60);
  Stats s = run(f, w, townDrive, 300, 360, 300);
  printf("  spoofed track from 300 s: p95 %.1f max %.1f, gps out %d of %d\n", s.percentile(.95f), s.percentile(1),
         s.gpsOut, s.samples);
  check(before.percentile(.95f) < 3, "before the spoofer: within 3 deg");
  check(s.percentile(.95f) < 5, "a spoofed track: the compass holds the heading within 5 deg (95 %)");
  check(s.gpsOut > s.samples * 8 / 10, "a spoofed track: the GPS left out");
  check(f.chip() && !strcmp(f.chip(), "HDG COMPASS"), "a spoofed track: HDG COMPASS on the outside view");
}

// Proves SNS-137.
void groundJammed() {
  HeadingFusion f;
  World w;
  w.interference = [](float t) { return t > 200; };
  w.fix = [](float t) { return t < 200 || t > 210; };  // Jamming that still leaves a fix.
  run(f, w, townDrive, 200, 60);
  Stats s = run(f, w, townDrive, 200, 210, 200);
  check(s.gpsOut > s.samples * 9 / 10 && s.percentile(.95f) < 4, "interference reported: the GPS left out at once");
}

// Proves SNS-135.
void airGood() {
  HeadingFusion f;
  World w;
  // Taxi out, then fly: the offset carried from the ground into the air, the wind found there.
  auto path = [](float t) {
    if (t < 120) return townDrive(t);
    Truth tr = flight(t - 120);
    return tr;
  };
  Stats s = run(f, w, path, 1200, 180);
  float windFrom = wrap360(atan2f(-f.windE, -f.windN) * 57.29578f);
  printf("  flight: p95 %.1f, wind %.0f kt from %.0f (25 from 270), out %d/%d, disagree %d\n", s.percentile(.95f),
         hypotf(f.windN, f.windE), windFrom, s.compassOut, s.gpsOut, s.disagree);
  check(s.percentile(.95f) < 3, "a flight with the pod: within 3 deg (95 %)");
  check(fabsf(hypotf(f.windN, f.windE) - 25) < 4 && err(windFrom, 270) < 10, "the wind found within 4 kt and 10 deg");
  check(s.compassOut == 0 && s.gpsOut == 0 && s.disagree == 0, "a good flight: nothing left out");
}

// Proves SNS-137.
void airCompassFails() {
  HeadingFusion f;
  World w;
  w.compassError = [](float) { return 0.f; };
  auto path = [](float t) { return t < 120 ? townDrive(t) : flight(t - 120); };
  run(f, w, path, 600, 600);
  // A magnet in the cockpit: the compass 40 degrees off, its field off the model.
  w.compassError = [](float) { return 40.f; };
  w.compassFits = [](float) { return false; };
  Stats s = run(f, w, path, 600, 620, 600);
  printf("  compass bent in flight: p95 %.1f, compass out %d of %d\n", s.percentile(.95f), s.compassOut, s.samples);
  check(s.percentile(.95f) < 4, "a compass bent in flight: within 4 deg from the GPS and the wind (95 %)");
  check(s.compassOut > s.samples * 9 / 10, "a compass bent in flight: left out");
}

// Proves SNS-138.
void airCompassBiasedFitting() {
  // A compass 25 degrees off with a field that still fits the model, in the air: which is wrong cannot be
  // told, and the pilot is told they disagree.
  HeadingFusion f;
  World w;
  w.gyroBias = 0;
  auto path = [](float t) { return flight(t); };
  w.compassError = [](float) { return 0.f; };
  run(f, w, path, 400, 400);
  w.compassError = [](float) { return 25.f; };
  Stats s = run(f, w, path, 300, 450, 400);
  printf("  compass 25 deg off in the air, field fitting: disagree %d, compass out %d, gps out %d of %d; chip %s\n",
         s.disagree, s.compassOut, s.gpsOut, s.samples, f.chip() ? f.chip() : "-");
  check(s.disagree + s.compassOut > s.samples * 8 / 10, "a compass off in the air: told, as a disagreement or left out");
}

// Proves SNS-135.
void airNoPod() {
  HeadingFusion f;
  World w;
  w.pod = false;
  auto path = [](float t) { return t < 120 ? townDrive(t) : flight(t - 120); };
  Stats s = run(f, w, path, 1200, 180);
  printf("  flight without the pod: p95 %.1f, out %d/%d, disagree %d, source %d\n", s.percentile(.95f), s.compassOut,
         s.gpsOut, s.disagree, f.source);
  check(s.percentile(.95f) < 3, "a flight without the pod: the compass within 3 deg (95 %)");
  check(s.compassOut == 0 && s.gpsOut == 0 && s.disagree == 0, "no pod: the GPS falls quiet, nothing raised");
}

// In the air, on legs with the wind changing, the gyro drifting as a calibrated MEMS part's does (a tenth of
// a degree a second and more about the vertical, which the attitude filter cannot see): the heading stays the
// compass's, the GPS never passes a wind off as a heading, and nothing is raised. The flights harness's
// xwind-hdg-build had the heading shown 34 degrees off after a wind built across a straight leg.
constexpr float drift = .15f;  // Degrees a second.
// Straight and level at 100 kt true on `heading` (magnetic), started in the air, the wind as `wind` has it at
// t.
std::function<Truth(float)> leg(float heading, std::function<void(float, Truth&)> wind) {
  return [heading, wind](float t) {
    Truth tr;
    tr.airborne = true;
    tr.knots = 100;
    tr.heading = heading;
    wind(t, tr);
    return tr;
  };
}
// From `from` to `to` (true, knots) over `seconds` beginning at `at`, by its north and east parts.
void blend(Truth& tr, float t, float at, float seconds, float fromDeg, float fromKt, float toDeg,
           float toKt) {
  float u = fminf(1, fmaxf(0, (t - at) / seconds)), k = .0174533f;
  float n = (1 - u) * fromKt * cosf(fromDeg * k) + u * toKt * cosf(toDeg * k);
  float e = (1 - u) * fromKt * sinf(fromDeg * k) + u * toKt * sinf(toDeg * k);
  tr.windKt = hypotf(n, e);
  tr.windFromDeg = wrap360(atan2f(e, n) * 57.29578f);
}
bool windCase(const char* what, const std::function<Truth(float)>& path, float seconds, float from,
              bool fromGround = false) {
  HeadingFusion f;
  World w;
  w.gyroBias = drift;
  Stats s = run(f, w, path, seconds, from);
  printf(
      "  %s: p95 %.1f max %.1f; out %d/%d, disagree %d; GPS worst %.1f while claiming, %d samples beyond 3 "
      "sigma\n",
      what, s.percentile(.95f), s.percentile(1), s.compassOut, s.gpsOut, s.disagree, s.gpsWorst,
      s.gpsOverclaimed);
  (void)fromGround;
  return s.percentile(.95f) < 2 && s.percentile(1) < 3 && !s.compassOut && !s.gpsOut && !s.disagree &&
         !s.gpsOverclaimed;
}

// Proves SNS-141.
void airWindBuilds() {
  // 3 kt to 30 kt straight across from the right over 150 s, on 120 magnetic (110 true): started in the air,
  // and after a taxi, on the leg the take-off gives.
  auto across = leg(120, [](float t, Truth& tr) { blend(tr, t, 100, 150, 200, 3, 200, 30); });
  bool air = windCase("wind building across, started in the air", across, 500, 30);
  auto taxied = [](float t) {
    if (t < 120) return townDrive(t);
    Truth tr = leg(30, [](float t, Truth& tr) { blend(tr, t, 220, 150, 110, 3, 110, 30); })(t);
    return tr;
  };
  bool ground = windCase("wind building across, after a taxi", taxied, 600, 150);
  check(air && ground,
        "a wind building across a straight leg: within 2 deg (95 %), 3 at worst, nothing raised, the GPS "
        "honest");
}

// Proves SNS-141.
void airWindVeers() {
  // 10 kt from behind veering to 25 kt across from the right over a minute.
  auto veer = leg(120, [](float t, Truth& tr) { blend(tr, t, 100, 60, 290, 10, 200, 25); });
  check(windCase("wind veering", veer, 500, 30),
        "a wind veering from behind to across: within 2 deg (95 %), 3 at worst, nothing raised");
}

// Proves SNS-141.
void airSteadyCrosswind() {
  // Started in the air on 60, turned onto 120 at 3 degrees a second, then 30 kt straight across for ten
  // minutes.
  auto path = [](float t) {
    Truth tr;
    tr.airborne = true;
    tr.knots = 100;
    tr.windFromDeg = 200;
    tr.windKt = 30;
    tr.heading = t < 40 ? 60 : t < 60 ? 60 + 3 * (t - 40) : 120;
    tr.bank = t >= 40 && t < 60 ? 15 : 0;
    return tr;
  };
  check(windCase("30 kt across, steady", path, 700, 60),
        "a steady 30 kt crosswind: within 2 deg (95 %), 3 at worst, nothing raised");
}

// Proves SNS-141.
void airTurnsInWind() {
  // The flight's legs and turns in 30 kt from 200, from the ground and started in the air.
  auto windy = [](float t) {
    Truth tr = flight(t);
    tr.windFromDeg = 200;
    tr.windKt = 30;
    return tr;
  };
  auto taxied = [&](float t) { return t < 120 ? townDrive(t) : windy(t - 120); };
  bool air = windCase("turns in 30 kt, started in the air", windy, 1200, 60);
  bool ground = windCase("turns in 30 kt, after a taxi", taxied, 1320, 180);
  check(air && ground,
        "turns in a 30 kt wind: within 2 deg (95 %), 3 at worst, nothing raised, the GPS honest");
}

// Proves SNS-137.
void compassFieldGlitch() {
  // The field's own noise takes it a fifth off the model for one sample now and then: that is not a field
  // bent.
  HeadingFusion f;
  World w;
  w.gyroBias = drift;
  w.compassFits = [](float t) { return fmodf(t, 50) > .03f; };
  auto path = leg(120, [](float, Truth& tr) { tr.windFromDeg = 200, tr.windKt = 20; });
  Stats s = run(f, w, path, 400, 30);
  printf("  field off the model for one sample in 50 s: compass out %d of %d, p95 %.1f\n", s.compassOut,
         s.samples, s.percentile(.95f));
  check(s.compassOut == 0 && s.percentile(.95f) < 2, "a field off the model for a moment: the compass kept");
}

// Proves SNS-142.
void airStartUnknown() {
  // Switched on in the air in 30 kt across, the compass not yet magnetic, the air-ground state not yet told
  // for 10 s: the track is not the nose's, and the crab it hides (17 degrees) is never shown as a heading.
  HeadingFusion f;
  World w;
  w.gyroBias = drift;
  w.compassThere = [](float t) { return t > 120; };
  auto path = [](float t) {
    Truth tr = leg(120, [](float, Truth& tr) { tr.windFromDeg = 200, tr.windKt = 30; })(t);
    tr.airborne = t > 10;
    tr.onGround = false;
    return tr;
  };
  int claimed = 0, samples = 0;
  float worst = 0;
  for (int second = 0; second < 180; second++) {
    run(f, w, path, 1, 1e9f, float(second));
    samples++;
    if (isfinite(f.degrees) && f.sigma < HeadingFusion::estimateDeg && f.source != HeadingFusion::Relative) {
      float e = err(f.degrees, path(float(second)).heading);
      worst = fmaxf(worst, e);
      claimed += e > 3 * f.sigma + 2;
    }
  }
  printf(
      "  switched on in the air: shown beyond 3 sigma %d of %d seconds, worst %.1f while claimed; at 180 s "
      "%s %.1f\n",
      claimed, samples, worst, f.tag() ? f.tag() : "-", err(f.degrees, 120));
  check(claimed == 0, "switched on in the air in a crosswind: the crab never shown as the heading");
  check(err(f.degrees, 120) < 3 && f.tag() == nullptr, "and the compass's heading once it is magnetic");
}

// Proves SNS-139.
void attitudeLost() {
  HeadingFusion f;
  World w;
  run(f, w, townDrive, 200, 200);
  HeadingInputs gone;
  gone.now = 200001;
  f.update(gone);
  check(!isfinite(f.degrees) && f.source == HeadingFusion::NoHeading, "no attitude: no heading");
  w.gyroZero = 17;  // A new zero when it comes back.
  Stats s = run(f, w, townDrive, 60, 202, 202);
  check(s.percentile(.95f) < 4, "the attitude back with a new zero: the heading again within 4 deg");
  // The yaw's zero moved without a gap (the mount set again): the heading does not move with it.
  w.gyroZero = 107;
  Stats z = run(f, w, townDrive, 30, 262, 262);
  check(z.percentile(1) < 4, "the yaw's zero moved: the heading held within 4 deg throughout");
}

// Deterministic replay in the same format as tools/blackbox.py heading.
// Alternate left and right turns, stops, a lost fix, compass distortion and gyro drift.
// Proves SNS-161.
void syntheticDrive(FILE* fp) {
  fprintf(fp, "t_s,yaw_deg,compass_deg,epoch,track_deg,knots,track_sigma,fix\n");
  float track = 350;
  for (int i = 0; i < 4800; ++i) {
    float t = i / 10.f;
    int phase = i % 400;
    if (phase < 100) track = wrap360(track + (i / 400 % 3 == 2 ? -0.9f : 0.9f));
    float speed = phase > 315 && phase < 360 ? 0 : 32 + 6 * sinf(t);
    float heading = wrap360(track + 10.3f);
    float compass = wrap360(heading + 22 * sinf(heading * 0.0174533f) + 4 * sinf(t));
    fprintf(fp, "%.1f,%.2f,%.2f,%d,%.1f,%.1f,%.1f,%d\n", t, wrap360(track + t * .025f),
            compass, i / 2 + 1, track, speed, speed > 10 ? 2.f : 30.f, t < 185 || t > 191);
  }
  rewind(fp);
}

void drive(const char* path) {
  FILE* fp = path ? fopen(path, "r") : tmpfile();
  if (!fp) {
    check(false, "could not open heading replay");
    return;
  }
  if (!path) syntheticDrive(fp);
  char line[256];
  if (!fgets(line, sizeof(line), fp)) {
    check(false, "empty heading replay");
    fclose(fp);
    return;
  }
  HeadingFusion f;
  std::vector<float> errors, compassErrors, usedErrors;
  int samples = 0, gpsShown = 0, compassOut = 0, disagree = 0;
  float worstRun = 0, runStart = NAN;
  while (fgets(line, sizeof(line), fp)) {
    float t, yaw, compassDeg, track, knots, sigma;
    unsigned epoch;
    int fix;
    if (sscanf(line, "%f,%f,%f,%u,%f,%f,%f,%d", &t, &yaw, &compassDeg, &epoch, &track, &knots, &sigma, &fix) != 8) {
      check(false, "invalid heading record");
      break;
    }
    HeadingInputs in;
    in.now = uint32_t(t * 1000) + 1;
    in.gyroYaw = yaw;
    in.compass = compassDeg;
    in.compassSigma = 8;  // The sensor's own fusion, as qualified as it was.
    in.fieldFits = -1;    // Not logged by that build.
    in.variation = -10.3f;
    in.fix = fix;
    in.epoch = epoch;
    in.fixAt = in.now;
    in.track = track;
    in.knots = knots;
    in.trackSigma = sigma;
    f.update(in);
    // Against the track while it is the nose's: moving above 10 kt, after the first two minutes.
    if (fix && knots > 10 && t > 120 && isfinite(f.degrees)) {
      float truth = wrap360(track + 10.3f);
      float e = err(f.degrees, truth);
      samples++;
      errors.push_back(e);
      if (isfinite(compassDeg)) compassErrors.push_back(err(compassDeg, truth));
      // The compass as used: corrected by its card, while it was let in.
      // Against the error it was taken with: its own and its card's there.
      if (isfinite(f.compassCorrected) && f.verdict == HeadingFusion::Agree) {
        float card = f.deviation.solved ? fminf(f.deviation.sigmaAt(truth), 30.f) : 0;
        usedErrors.push_back(err(f.compassCorrected, truth) / sqrtf(in.compassSigma * in.compassSigma + card * card));
      }
      gpsShown += f.source == HeadingFusion::Gps;
      compassOut += f.verdict == HeadingFusion::CompassOut;
      disagree += f.verdict == HeadingFusion::Disagree;
      if (e > 10 && !isfinite(runStart)) runStart = t;
      if (e <= 10) runStart = NAN;
      if (isfinite(runStart)) worstRun = fmaxf(worstRun, t - runStart);
    }
  }
  fclose(fp);
  std::sort(errors.begin(), errors.end());
  std::sort(compassErrors.begin(), compassErrors.end());
  std::sort(usedErrors.begin(), usedErrors.end());
  auto at = [](std::vector<float>& v, float p) { return v.empty() ? NAN : v[size_t(p * (v.size() - 1))]; };
  printf("  drive: %d samples moving; shown error median %.1f p95 %.1f; the compass alone median %.1f p95 %.1f; "
         "compass out %d, disagree %d, GPS shown %d; longest over 10 deg %.0f s; the compass as let in: p95 %.1f of its error\n",
         samples, at(errors, .5f), at(errors, .95f), at(compassErrors, .5f), at(compassErrors, .95f), compassOut,
         disagree, gpsShown, worstRun, at(usedErrors, .95f));
  check(at(errors, .95f) < 6, "heading replay: within 6 deg of the track (95 %)");
  check(at(usedErrors, .95f) < 3, "the drive: the compass let in only within 3 times its stated error (95 %)");
  check(worstRun < 15, "the drive: never more than 15 s over 10 deg off");
}
}  // namespace

int main(int argc, char** argv) {
  groundGoodCompass();
  groundCardLearned();
  groundCompassUseless();
  groundSpoofed();
  groundJammed();
  airGood();
  airCompassFails();
  airCompassBiasedFitting();
  airNoPod();
  airWindBuilds();
  airWindVeers();
  airSteadyCrosswind();
  airTurnsInWind();
  compassFieldGlitch();
  airStartUnknown();
  attitudeLost();
  drive(nullptr);
  if (argc > 1) drive(argv[1]);
  printf("%s\n", failures ? "HeadingChecks FAILED" : "HeadingChecks passed");
  return failures ? 1 : 0;
}
