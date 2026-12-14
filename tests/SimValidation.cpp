// The simulator's aircraft against their flight manuals: the figures the flights' realism rests on. Each built-in
// profile is fitted as the panel fits it (fit, fitPropeller) and flown: FlightModel alone, in still standard air
// (or the manual's hot day), at the manual's mass and configuration, until it is steady, and compared with the
// profile's own figures and tables within a tolerance stated here. A figure the repository does not hold from
// the manual is marked ESTIMATE and its source given.
// docs/systems/simulator.md, "Simulator validation", lists them.
// Build from the project root:
//   g++ -std=c++17 -O1 -Wall -I tests/host -o .build/SimValidation tests/SimValidation.cpp
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <utility>
#define PI 3.14159265358979f
template <class T>
T constrain(T v, T lo, T hi) {
  return v < lo ? lo : v > hi ? hi : v;
}
inline float sq(float v) {
  return v * v;
}
#include "../firmware/panel/FlightModel.h"
#include "../firmware/panel/ClimbPerformance.h"

namespace {
int failures = 0, cases = 0;
void check(bool ok, const char* fmt, ...) {
  cases++;
  char line[300];
  va_list args;
  va_start(args, fmt);
  vsnprintf(line, sizeof(line), fmt, args);
  va_end(args);
  printf("%s %s\n", ok ? "  ok " : "  OFF", line);
  failures += !ok;
}

// The aircraft flownAircraft is, as the panel flies it (PanelState.h fitSimulator).
FlightModel aircraft(float altitudeFt, float isaDeviation = 0) {
  FlightModel f;
  const AircraftData& a = *flownAircraft;
  f.airframe(a.massKg, a.wingAreaM2, a.powerKw, a.turboToFt);
  f.fit(a.figures.stallKt, a.figures.glideKt, a.figures.glideRatio, a.figures.flapsStallKt);
  f.fitPerformance(a);
  f.gustiness = 0;
  f.windEast = f.windNorth = 0;
  f.isaDeviation = isaDeviation;
  f.ground = -1000;
  f.reset(altitudeFt + 1000 / FlightModel::foot);
  f.altitude = altitudeFt * FlightModel::foot;
  f.height = f.altitude - f.ground;
  f.groundPending = false;
  return f;
}
// Held at `kt` indicated with the pitch at `throttle` and `flaps` until steady: the climb (fpm, down
// negative) and the true airspeed (kt), averaged over the last 20 s, the altitude held where it began.
struct Steady {
  float fpm, tasKt;
};
// `throttle` is a share of the power available there; a negative one is that share of the rated power instead.
Steady hold(float altitudeFt, float kt, float throttle, float flaps, float isaDeviation = 0) {
  FlightModel f = aircraft(altitudeFt, isaDeviation);
  if (throttle < 0) throttle = fminf(1, -throttle * f.shaftPower / f.available());
  f.flaps = flaps;
  f.throttle = throttle;
  float pitch = 0, sumV = 0, sumT = 0;
  int n = 0;
  const float dt = .02f;
  for (int i = 0; i < 6000; i++) {  // 120 s.
    float error = f.ias - kt;
    pitch = constrain(pitch + error * .05f * dt, -30.f, 30.f);
    f.commandPitch = pitch + error * .3f;
    f.commandBank = 0;
    f.throttle = throttle;
    f.step(dt);
    f.altitude = altitudeFt * FlightModel::foot;  // Held: the figure is at this altitude.
    f.height = f.altitude - f.ground;
    if (i >= 5000) sumV += f.vertical, sumT += f.trueAirspeed(), n++;
  }
  return {sumV / n * 60 / FlightModel::foot, sumT / n / FlightModel::knot};
}
// Slowed at 1 kt a second, wings level, the power off, until the wing stalls: the indicated speed then.
float stallKt(float flaps) {
  FlightModel f = aircraft(5000);
  f.flaps = flaps;
  f.throttle = 0;
  const float dt = .02f;
  float target = 90;
  for (int i = 0; i < 20000 && !f.stalled; i++) {
    target -= dt;  // 1 kt/s.
    // Level, the pitch raised as the speed falls, as a stall is entered for the manual's figure.
    f.commandPitch = constrain(f.commandPitch + (f.ias - target) * .05f * dt * 50 * .1f - f.vertical * .02f, -10.f, 30.f);
    f.step(dt);
  }
  return f.ias;
}
// On the runway at `kt` indicated, flaps LDG, power idle, braking: metres to a stop.
float landingRollM(float kt) {
  FlightModel f = aircraft(0);
  f.ground = 0;
  f.altitude = f.height = 0;
  f.wheels = true;
  f.flaps = 1;
  f.throttle = 0;
  f.pitch = f.commandPitch = 0;
  f.forward = kt * FlightModel::knot;
  f.vertical = 0;
  float metres = 0;
  const float dt = .02f;
  for (int i = 0; i < 10000 && f.forward > .1f; i++) {
    f.step(dt);
    metres += f.forward * dt;
  }
  return metres;
}
// From standing, flaps T/O, full power, rotated at VR: metres rolled until the wheels leave.
float takeoffRollM() {
  FlightModel f = aircraft(0);
  f.ground = 0;
  f.altitude = f.height = 0;
  f.wheels = true;
  f.flaps = .5f;
  f.throttle = 1;
  f.pitch = f.commandPitch = 0;
  f.forward = 0;
  f.vertical = 0;
  float metres = 0;
  const float dt = .02f;
  for (int i = 0; i < 10000 && f.wheels; i++) {
    f.commandPitch = f.ias >= flownAircraft->figures.rotateKt ? 9 : 0;  // VR, the profile's.
    f.step(dt);
    metres += f.forward * dt;
  }
  return metres;
}
// The fastest true airspeed `pct` % of rated power holds level at `ft`: kt. 0 if it holds none.
float cruiseKtas(float ft, float pct) {
  FlightModel f = aircraft(ft);
  float throttle = pct / 100 * f.shaftPower / f.available();
  for (float kt = 220; kt > 40; kt -= .25f)
    if (f.throttleFor(kt * FlightModel::knot) <= throttle) return kt;
  return 0;
}
// The power, % of rated, the aircraft needs to hold a cruise row's speed level, and whether a propeller giving
// all of the power could: a row that asks more is no physics' (the DA40 NG's "load" is not brake power at every
// setting), and is shown, not checked.
float cruisePowerPct(const CruiseRow& r) {
  FlightModel f = aircraft(r.pressureAltitudeFt);
  return f.throttleFor(r.ktas * FlightModel::knot) * f.available() / f.shaftPower * 100;
}
bool reachable(const CruiseRow& r) {
  FlightModel f = aircraft(r.pressureAltitudeFt);
  float v = r.ktas * FlightModel::knot, q = .5f * f.density() * v * v, cl = f.mass * f.g / (q * f.area);
  float shaft = r.powerPct / 100 * f.shaftPower, throttle = shaft / f.available();
  return q * f.area * (f.parasite + f.induced * cl * cl + f.windmill * (1 - throttle)) * v <= shaft;
}
// A stall and its recovery, as it is taught: power off, the nose raised and held until the wing has been
// stalled for 3 s, then the nose lowered to 10 below the horizon with full power, and eased up to 5 above once
// flying. Seconds from the nose lowered to the wing flying (over 1.2 VS1, unstalled), and the feet lost from
// the stall until the aircraft climbs again. Before the nose weathervaned (FlightModel's heldAlpha) a held stall
// fell tail first and never flew again.
struct Recovery {
  float seconds, feetLost;
};
Recovery stallRecovery() {
  FlightModel f = aircraft(5000);
  f.throttle = 0;
  f.commandPitch = 20;
  const float dt = .02f;
  float held = 0, t = 0;
  while (held < 3 && t < 120) f.step(dt), t += dt, held += f.stalled ? dt : 0;
  float stalledAt = f.altitude, lowest = f.altitude, flying = -1;
  f.commandPitch = -10;
  f.throttle = 1;
  for (float s = 0; s < 40; s += dt) {
    f.step(dt);
    lowest = fminf(lowest, f.altitude);
    if (flying < 0 && !f.stalled && f.ias > 1.2f * flownAircraft->figures.stallKt) flying = s, f.commandPitch = 5;
    if (flying >= 0 && f.vertical > 0) break;
  }
  return {flying, (stalledAt - lowest) / FlightModel::foot};
}

void validate(const AircraftData& a) {
  const AircraftProfile& p = a.figures;
  printf("\n%s, %.0f kg (%s)\n", a.name, a.massKg, a.manual);
  printf("Stall, power off:\n");
  float up = stallKt(0), landing = stallKt(1);
  check(fabsf(up - p.stallKt) <= 2, "flaps up %.1f KIAS, VS1 %.0f (2 kt)", up, p.stallKt);
  check(fabsf(landing - p.flapsStallKt) <= 2, "flaps landing %.1f KIAS, VS0 %.0f (2 kt)", landing, p.flapsStallKt);
  Recovery r = stallRecovery();
  check(r.seconds >= 0 && r.seconds <= 5, "stalled 3 s, nose 10 down and full power: flying after %.1f s (5 s)", r.seconds);
  check(r.feetLost <= 500, "%.0f ft lost from the stall to climbing (500 ft, ours: a light single's few hundred)", r.feetLost);

  printf("Glide, power off, flaps up, still air:\n");
  float bestRatio = 0, bestKt = 0;
  for (float kt = p.glideKt - 20; kt <= p.glideKt + 20; kt += 1) {
    Steady s = hold(5000, kt, 0, 0);
    float ratio = s.tasKt * 101.27f / -s.fpm;
    if (ratio > bestRatio) bestRatio = ratio, bestKt = kt;
  }
  check(fabsf(bestRatio - p.glideRatio) <= .3f, "best glide ratio %.2f, profile %.1f (0.3)", bestRatio, p.glideRatio);
  check(fabsf(bestKt - p.glideKt) <= 3, "best glide at %.0f KIAS, profile %.0f (3 kt)", bestKt, p.glideKt);

  printf("Climb table, %.0f KIAS, flaps up, %.0f %% power:\n", a.climbKt, a.climbPowerPct);
  for (unsigned i = 0; i < a.climbRows; i++) {
    float ft = a.climb[i].pressureAltitudeFt, manual = a.climb[i].rateFpm;
    Steady s = hold(ft, a.climbKt, a.climbPowerPct >= 100 ? 1 : -a.climbPowerPct / 100, 0);
    check(fabsf(s.fpm - manual) <= fmaxf(25, .05f * manual), "%5.0f ft: %4.0f fpm, manual %3.0f (5 %% or 25 fpm)", ft, s.fpm, manual);
  }
  // Checked by the power each row's speed needs: near the foot of the power curve a few per cent of power is
  // many knots, so the speed the row's power holds is shown beside it.
  printf("Cruise table, level: the power the manual's speed needs, and the speed its power holds:\n");
  for (unsigned i = 0; i < a.cruiseRows; i++) {
    const CruiseRow& c = a.cruise[i];
    float kt = cruiseKtas(c.pressureAltitudeFt, c.powerPct), pct = cruisePowerPct(c);
    if (fabsf(pct - c.powerPct) > 5 && !reachable(c))
      printf("  --  %5.0f ft, %3.0f KTAS: %3.0f %%, manual %2.0f (%3.0f KTAS): more than all the power could give, shown only\n",
             c.pressureAltitudeFt, c.ktas, pct, c.powerPct, kt);
    else
      check(fabsf(pct - c.powerPct) <= 5, "%5.0f ft, %3.0f KTAS: %3.0f %%, manual %2.0f (5 points; its power holds %3.0f KTAS)",
            c.pressureAltitudeFt, c.ktas, pct, c.powerPct, kt);
  }
  if (a.landingRows) {
    printf("Landing ground roll, flaps landing, idle, braking, sea level (the touchdown at 1.1 VS0 is ours, ESTIMATE):\n");
    float roll = landingRollM(1.1f * p.flapsStallKt), manual = a.landing[0].groundRollFt * FlightModel::foot;
    check(fabsf(roll - manual) <= .25f * manual, "%.0f m, manual %.0f at %.0f ft (25 %%)", roll, manual, a.landing[0].pressureAltitudeFt);
  }
  if (a.takeoffRows) {
    printf("Take-off ground roll, take-off flaps, full power, rotated at VR (nothing is fitted to it):\n");
    float roll = takeoffRollM(), manual = a.takeoff[0].groundRollFt * FlightModel::foot;
    check(fabsf(roll - manual) <= .2f * manual, "%.0f m, manual %.0f at %.0f ft (20 %%)", roll, manual, a.takeoff[0].pressureAltitudeFt);
  }
}
}  // namespace

int main() {
  for (unsigned i = 0; i < builtinaircraft::count; i++) {
    if (!builtinAircraft(i, *flownAircraft)) {
      check(false, "built-in profile %u does not read", i);
      continue;
    }
    validate(*flownAircraft);
    if (strcmp(flownAircraft->shortName, "DA40 NG")) continue;
    // The DA40 NG's figures beyond its tables.
    printf("DA40 NG: the climb table's hot day, its published cruise, its take-off climb:\n");
    {
      Steady s = hold(0, 88, .92f, 0, 25);  // 40 C at sea level.
      check(fabsf(s.fpm - 620) <= .05f * 620, "sea level, 40 C: %4.0f fpm, manual 620 (5 %%)", s.fpm);
    }
    {
      FlightModel f = aircraft(16000);
      float lo = 80, hi = 200;
      for (int k = 0; k < 40; k++) {
        float mid = (lo + hi) / 2;
        (f.throttleFor(mid * FlightModel::knot) < .92f ? lo : hi) = mid;
      }
      check(fabsf(lo - 154) <= 5, "92 %%, 16,000 ft: %.0f KTAS, published 154 (5 kt)", lo);
    }
    // ESTIMATE: the manual's 5.3.8 table is not in the repository; within a quarter over the cruise climb's.
    for (float ft : {0.f, 8000.f, 13000.f}) {
      Steady s = hold(ft, 72, 1, .5f);
      float cruise = climbRateFpm(ft);
      check(s.fpm >= cruise * .8f && s.fpm <= cruise * 1.25f, "take-off climb, VY 72, flaps T/O, full power, %5.0f ft: %4.0f fpm, cruise climb %3.0f (ESTIMATE)", ft, s.fpm, cruise);
    }
  }
  printf("%d of %d within tolerance\n", cases - failures, cases);
  return failures ? 1 : 0;
}
