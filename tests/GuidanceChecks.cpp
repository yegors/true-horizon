// Desktop checks of the parts a pilot acts on: the one-at-a-time alerts, the flight director
// laws flown in a small closed-loop model, leg guidance and sequencing, and the GPS parser fed
// a made-up moving track. Build from the project root with any C++17 compiler:
//   g++ -std=c++17 -O1 -Wall -I tests/host -o .build/GuidanceChecks tests/GuidanceChecks.cpp
#include "../firmware/panel/PanelAlerts.h"
#include "../firmware/panel/FlightTimes.h"
#include "../firmware/panel/PanelAudio.h"
#include "../firmware/panel/FlightDirector.h"
#include "../firmware/panel/GuidanceCue.h"
#include "../firmware/panel/Navigation.h"
#include "../firmware/panel/UbxPvt.h"
#include "../firmware/panel/Position.h"
#include "../firmware/panel/Glide.h"
#include "../firmware/panel/TerrainClearance.h"
#include "../firmware/panel/ClimbPerformance.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

uint32_t hostMillis = 0;

// Unlike assert(), active in optimized builds.
#define CHECK(condition)                                                                 \
  do {                                                                                   \
    if (!(condition)) {                                                                  \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
      std::exit(1);                                                                      \
    }                                                                                    \
  } while (0)

namespace {
bool is(const char* text, const char* expected) {
  return text && !strcmp(text, expected);
}
bool near(double value, double expected, double tolerance) {
  return fabs(value - expected) <= tolerance;
}

// ---- Alerts ---------------------------------------------------------------------------------
const char* const actions[] = {"PITCH DOWN", "ROLL LEFT", "ROLL RIGHT", "PITCH UP", "PULL UP"};
const char* const hints[] = {"PITCH HIGH", "PITCH LOW", "BANK ANGLE"};
bool among(const char* text, const char* const* list, unsigned count) {
  for (unsigned i = 0; i < count; i++)
    if (!strcmp(text, list[i])) return true;
  return false;
}
// ---- Terrain alerting that cannot work -------------------------------------------------------
// TERRAIN N/A's timing as the panel steps it, with the alert on screen whenever it is owed: five seconds
// without the check raise it, said until it has been shown for eight, the chip kept; five seconds of the
// check working take it away with TERRAIN AVAILABLE; too slow to check changes nothing either way and
// starts the count again; a check that comes and goes inside those times neither raises it nor takes it
// away; on the ground nothing is said, and landing clears it.
void terrainNoticeTiming() {
  using N = TerrainNotice;
  N n;
  bool airborne = true;
  uint32_t t = 100000;
  auto after = [&](uint32_t ms, N::Cause cause) {
    t += ms;
    n.update(airborne, cause, n.owed, t);
  };
  auto want = [&](const char* when, bool chip, bool caution) {
    if ((n.state == N::Unavailable) != chip || n.owes("TERRAIN N/A") != caution) {
      std::printf("TERRAIN N/A %s: chip %d, caution %d\n", when, n.state == N::Unavailable, n.owes("TERRAIN N/A"));
      CHECK(false);
    }
  };
  after(0, N::NoPosition);
  after(4900, N::NoPosition);
  want("after 4.9 s without the check", false, false);
  after(200, N::NoPosition);
  want("after 5.1 s without it", true, true);
  after(7700, N::NoPosition);
  want("7.7 s on", true, true);
  // Proves part of ALR-020.
  after(400, N::NoPosition);
  want("8.1 s on: said, the chip stays", true, false);
  after(60000, N::NotLooking);
  want("too slow to check", true, false);
  after(0, N::Working);
  after(4900, N::Working);
  want("working for 4.9 s", true, false);
  after(100, N::NoPosition);
  after(100, N::Working);
  after(4900, N::Working);
  want("a failure in between, then 4.9 s", true, false);
  after(200, N::Working);
  want("working for 5.1 s", false, false);
  CHECK(n.owes("TERRAIN AVAILABLE"));
  // Failing for four seconds at a time, with the check working in between: nothing.
  for (int i = 0; i < 5; i++) {
    after(100, N::NoPosition);
    after(4000, N::NoPosition);
    after(100, N::Working);
  }
  want("a check that comes and goes", false, false);
  // Under way but too slow to check, in the middle of a failure: its five seconds start again.
  after(100, N::NoPosition);
  after(3000, N::NotLooking);
  after(3000, N::NoPosition);
  want("3 s without it after a slow stretch", false, false);
  // On the ground: nothing, however long.
  airborne = false;
  after(100, N::NoPosition);
  after(20000, N::NoPosition);
  want("on the ground", false, false);
  // Raised in flight, then landed: gone with the flight.
  airborne = true;
  after(100, N::NoPosition);
  after(5100, N::NoPosition);
  want("in flight again", true, true);
  airborne = false;
  after(100, N::NoPosition);
  want("landed", false, false);
}
// The altimeter setting check (GpsAltitudeCheck, docs/systems/sensors.md, "The altimeter setting check"),
// against an atmosphere worked out apart from the check: the day's air hydrostatic from a sea-level station,
// the standard lapse and `devC` warmer all the way up, as the simulator's (FlightModel::pressure). The
// station is the field, at sea level.
namespace setting {
// What an altimeter set to `set` reads at `trueFt` above sea level on a day whose sea-level setting is `day`.
float altimeterAt(float trueFt, float devC, int set, int day) {
  double p0 = 101325.0 * day / 2992.0;  // A setting is the sea-level pressure, in inches of mercury.
  double p = p0 * pow(1 - .0065 * trueFt * .3048 / (288.15 + devC), 5.25588);
  double pressureFt = 145442.2 * (1 - pow(p / 101325.0, .190263));
  return float(pressureFt + GpsAltitudeCheck::offsetFt(float(set)));
}
// The still air's temperature at `trueFt` on that day, C.
float airC(float trueFt, float devC) {
  return 15 + devC - .0065f * trueFt * .3048f;
}
// The check held for a minute at a steady state, with these figures.
GpsAltitudeCheck held(float gpsFt, float accuracyFt, float altimeterFt, float fieldFt, int set, const SettingEvidence& e,
                      uint32_t ms = 60000) {
  GpsAltitudeCheck c;
  for (uint32_t t = 0; t <= ms; t += 100) c.update(gpsFt, accuracyFt, altimeterFt, fieldFt, set, nullptr, t, 0, e);
  return c;
}
SettingEvidence withAir(float outsideC) {
  SettingEvidence e;
  e.outsideC = outsideC;
  e.satellites = 12, e.pdop = 1.2f, e.verticalFpm = 0;
  return e;
}
}  // namespace setting
void altimeterSettingChecks() {
  using namespace setting;
  // Proves SNS-149.
  // The temperature: on a day 25 C below standard, with the setting right, an altimeter at 3,000 ft over a
  // sea-level field reads about 270 ft over GPS. With the SHT41's reading the check expects it, to within
  // 10 ft; with none it takes GPS as the altimeter's figure. A probe reading 60 C off standard is a fault of
  // its own, and is not taken.
  {
    float z = 3000, alt = altimeterAt(z, -25, 2992, 2992);
    CHECK(alt - z > 240 && alt - z < 300);
    GpsAltitudeCheck c = held(z, 10, alt, 0, 2992, withAir(airC(z, -25)));
    CHECK(near(c.deviationC, -25, 1.5) && fabsf(c.correctedFt) < 10 && near(c.differenceFt, z - alt, .1));
    GpsAltitudeCheck none = held(z, 10, alt, 0, 2992, withAir(NAN));
    CHECK(!isfinite(none.deviationC) && near(none.correctedFt, z - alt, .1));
    GpsAltitudeCheck wild = held(z, 10, alt, 0, 2992, withAir(airC(z, -25) + 85));
    CHECK(!isfinite(wild.deviationC) && near(wild.correctedFt, z - alt, .1));
    // Hot, 25 C above: the altimeter reads low, and the check expects that too.
    float hot = altimeterAt(z, 25, 2992, 2992);
    CHECK(z - hot > 200 && fabsf(held(z, 10, hot, 0, 2992, withAir(airC(z, 25))).correctedFt) < 10);
  }
  // Proves SNS-150.
  // The budget: 35 ft, twice the receiver's accuracy (over the column's ratio), 15 C of the column's mean
  // temperature over the height above the field (15 % without a temperature), the station up to 500 ft away
  // as far as the aircraft is above the field, and the car's static error driving.
  {
    CHECK(near(held(500, 10, 500, 500, 2992, withAir(15)).limitFt, 55, .5));  // On the ramp: 35 + 20.
    GpsAltitudeCheck none = held(1500, 10, 1500, 0, 2992, withAir(NAN));
    CHECK(near(none.limitFt, 55 + .15 * 1500, .5));
    // Standard day at 1,500 ft: 15 C of a 287 K column is 5.2 %, and the station costs nothing.
    float a = altimeterAt(1500, 0, 2992, 2992);
    GpsAltitudeCheck std0 = held(1500, 10, a, 0, 2992, withAir(airC(1500, 0)));
    CHECK(near(std0.limitFt, 55 + 1500 * 15 / 286.7, 3));
    // 25 C below at 3,000 ft (the altimeter 3,270): 15 C of 260 K (5.8 %) over the height the altimeter
    // shows, as the column's error is that height's, and 9.6 % of the 500 ft the station may be away.
    float z = 3000, cold = altimeterAt(z, -25, 2992, 2992);
    GpsAltitudeCheck c = held(z, 10, cold, 0, 2992, withAir(airC(z, -25)));
    float meanK = 288.15f - .0019812f * cold / 2, ratio = (meanK - 25) / meanK;
    CHECK(near(c.limitFt, 35 + 20 / ratio + 15 / (meanK - 25) * cold + (1 / ratio - 1) * 500, 3));
    // Driving at 60 kt: 81 ft more.
    GpsAltitudeCheck car;
    for (uint32_t t = 0; t <= 40000; t += 100) car.update(500, 10, 500, 500, 2992, nullptr, t, carStaticErrorFt(60), withAir(15));
    CHECK(near(car.limitFt, 55 + carStaticErrorFt(60), .5));
  }
  // Proves SNS-151.
  // What it promises, over the days and heights a light aircraft flies, with every error the budget allows
  // put in at its worst: GPS out by 95 % of twice its accuracy either way, and the column's air up to 14 C
  // from what the SHT41 says (an inversion, the probe's own error). A right setting is never told, and a
  // setting that puts the altimeter out by more than twice the budget always is. Whatever setting is offered
  // is within 0.10 inHg of the day's.
  {
    const float accuracy = 10;
    int cases = 0, told = 0;
    for (float dev : {-35.f, -20.f, 0.f, 20.f, 35.f})
      for (float z : {0.f, 500.f, 1500.f, 3000.f, 6000.f, 10000.f})
        for (int miss : {0, 5, -5, 10, -10, 20, -20, 30, -30, 50, -50, 100, -100})
          for (float gpsErr : {-1.9f * accuracy, 0.f, 1.9f * accuracy})
            for (float airErr : {-14.f, 0.f, 14.f}) {
              int day = 2992, set = day + miss;
              float alt = altimeterAt(z, dev, set, day);
              GpsAltitudeCheck c = held(z + gpsErr, accuracy, alt, 0, set, withAir(airC(z, dev) + airErr));
              float offFt = GpsAltitudeCheck::offsetFt(float(set)) - GpsAltitudeCheck::offsetFt(float(day));
              bool falseAlert = miss == 0 && c.settingOff;
              bool missed = fabsf(offFt) > 2 * c.limitFt && !c.settingOff;
              bool badOffer = c.suggested && abs(c.suggested - day) > GpsAltitudeCheck::suggestHundredths;
              if (falseAlert || missed || badOffer || c.failing())
                fprintf(stderr, "ISA %+.0f, %.0f ft, %+d set, GPS %+.0f, air %+.0f: told %d, off %.0f, limit %.0f, "
                                "suggested %d, failing %d\n", dev, z, miss, gpsErr, airErr, c.settingOff, c.steadyFt,
                        c.limitFt, c.suggested, c.failing());
              CHECK(!falseAlert && !missed && !badOffer && !c.failing());
              cases++, told += c.settingOff;
            }
    CHECK(cases == 5 * 6 * 13 * 9 && told > cases / 3);
  }
  // Proves SNS-151.
  // A setting 0.30 inHg off, where the old check (15 % of the height, no temperature) said nothing or the
  // wrong thing. A hot day, 25 C over standard, at 3,000 ft: the setting reads 280 ft high and the heat 260 ft
  // low, so GPS and the altimeter all but agree; the temperature taken out, it is told. A cold day, 25 C
  // under, at 2,500 ft with the setting 0.30 low: the same, the other way.
  {
    float z = 3000, alt = altimeterAt(z, 25, 3022, 2992);
    CHECK(fabsf(z - alt) < 60);
    GpsAltitudeCheck c = held(z, 10, alt, 0, 3022, withAir(airC(z, 25)));
    CHECK(c.settingOff && c.advising() && c.owed && near(c.steadyFt, -GpsAltitudeCheck::offsetFt(3022), 15));
    CHECK(!held(z, 10, alt, 0, 3022, withAir(NAN)).settingOff);  // What the old check made of it.
    z = 2500, alt = altimeterAt(z, -25, 2962, 2992);
    CHECK(fabsf(z - alt) < 60);
    c = held(z, 10, alt, 0, 2962, withAir(airC(z, -25)));
    CHECK(c.settingOff && near(c.steadyFt, -GpsAltitudeCheck::offsetFt(2962), 15));
  }
  // Proves SNS-158.
  // The setting is offered only when it is good to 0.10 inHg. On the ramp, 0.30 off on a day 30 C under
  // standard: 29.92 offered. At 2,000 ft on that day, 0.30 off: told, with no setting, as the budget there
  // is worth 0.26 inHg. The old check offered the setting GPS gave there, the cold's error and all.
  {
    GpsAltitudeCheck ramp = held(0, 10, altimeterAt(0, -30, 3022, 2992), 0, 3022, withAir(airC(0, -30)));
    CHECK(ramp.settingOff && near(ramp.suggested, 2992, 1) && ramp.suggestBound <= 10);
    float z = 2000, alt = altimeterAt(z, -30, 3022, 2992);
    GpsAltitudeCheck cruise = held(z, 10, alt, 0, 3022, withAir(airC(z, -30)));
    CHECK(cruise.settingOff && !cruise.suggested && cruise.suggestBound > 10);
    GpsAltitudeCheck old = held(z, 10, alt, 0, 3022, withAir(NAN));
    CHECK(old.settingOff && !old.suggested);  // Neither is offered on 15 % of the height.
    // With no second static source compared, nothing is offered even on the ramp; the advisory stands.
    SettingEvidence one = withAir(15);
    one.secondStatic = false;
    GpsAltitudeCheck alone = held(500, 10, 500 + 280, 500, 3022, one);
    CHECK(alone.settingOff && alone.advising() && !alone.suggested);
  }
  // Proves SNS-153.
  // Not judged on a fix that cannot be trusted to its accuracy: jamming or spoofing, under 6 satellites, a
  // PDOP over 3 or none at all. The altimeter 280 ft high on the ramp is told on a good fix only, and once the
  // fix is good again the 30 s start again.
  {
    auto told = [](SettingEvidence e) { return held(500, 10, 780, 500, 3022, e).settingOff; };
    SettingEvidence good = withAir(15), jam = good, five = good, wide = good, none = good;
    jam.interference = true, five.satellites = 5, wide.pdop = 3.5f, none.pdop = 0;
    CHECK(told(good) && !told(jam) && !told(five) && !told(wide) && !told(none));
    SettingEvidence six = good;
    six.satellites = 6, six.pdop = 3;
    CHECK(told(six));
    CHECK(held(500, 10, 780, 500, 3022, five).why == GpsAltitudeCheck::FewSatellites);
    CHECK(held(500, 10, 780, 500, 3022, wide).why == GpsAltitudeCheck::Geometry);
    // Told, then the satellites go: silent at once, and 30 s of good fix before it is told again.
    GpsAltitudeCheck c;
    uint32_t t = 0;
    for (; t <= 40000; t += 100) c.update(500, 10, 780, 500, 3022, nullptr, t, 0, good);
    CHECK(c.settingOff);
    c.update(500, 10, 780, 500, 3022, nullptr, t += 100, 0, jam);
    CHECK(!c.settingOff && !c.advising() && !c.suggested && c.why == GpsAltitudeCheck::Interference);
    for (int i = 0; i < 100; i++) c.update(500, 10, 780, 500, 3022, nullptr, t += 100, 0, jam);
    uint32_t back = t;
    for (; t - back < 28000; t += 100) c.update(500, 10, 780, 500, 3022, nullptr, t, 0, good);
    CHECK(!c.settingOff);
    for (; t - back < 40000; t += 100) c.update(500, 10, 780, 500, 3022, nullptr, t, 0, good);
    CHECK(c.settingOff && c.owed);
    // A settling receiver, worse than 50 ft, is not judged either.
    CHECK(held(500, 55, 780, 500, 3022, good).why == GpsAltitudeCheck::Settling);
  }
  // Proves SNS-154.
  // Not judged while the two static sources are apart: one of them may be what GPS disagrees with.
  {
    SettingEvidence apart = withAir(15);
    apart.staticsAgree = false;
    GpsAltitudeCheck c = held(500, 10, 780, 500, 3022, apart);
    CHECK(!c.settingOff && !c.suggested && c.why == GpsAltitudeCheck::StaticsApart);
  }
  // Proves SNS-156.
  // At or above 18,000 ft by the altimeter the setting is 29.92 by rule and GPS is expected to differ: not
  // judged. Under it, judged (the budget there, 1,000 ft, is wider than 29.92 left set on a 30.42 day).
  {
    float hi = altimeterAt(18700, 0, 2992, 3042), lo = altimeterAt(17000, 0, 2992, 3042);
    CHECK(hi >= 18000 && lo < 18000);
    GpsAltitudeCheck above = held(18700, 10, hi, 0, 2992, withAir(airC(18700, 0)));
    CHECK(!above.settingOff && above.why == GpsAltitudeCheck::AboveTransition);
    GpsAltitudeCheck below = held(17000, 10, lo, 0, 2992, withAir(airC(17000, 0)));
    CHECK(below.why == GpsAltitudeCheck::Judging && below.limitFt > 900 && near(below.steadyFt, -(GpsAltitudeCheck::offsetFt(2992) - GpsAltitudeCheck::offsetFt(3042)), 30));
  }
  // Proves SNS-157.
  // Climbing or descending faster than 1,000 ft a minute holds what was decided: nothing new is told on it,
  // and an advisory standing stays. 30 s at 900 fpm decides.
  {
    auto climbing = [](float fpm, bool startOff) {
      GpsAltitudeCheck c;
      uint32_t t = 0;
      int set = startOff ? 3022 : 2992;  // From the start, or 0.30 off from the climb's start.
      for (; t <= 40000; t += 100)
        c.update(3000, 10, altimeterAt(3000, 0, set, 2992), 0, set, nullptr, t, 0, withAir(airC(3000, 0)));
      for (uint32_t s = 0; s <= 60000; s += 100) {
        float z = 3000 + fpm * s / 60000.f;
        SettingEvidence e = withAir(airC(z, 0));
        e.verticalFpm = fpm;
        c.update(z, 10, altimeterAt(z, 0, 3022, 2992), 0, 3022, nullptr, t + s, 0, e);
      }
      return c;
    };
    CHECK(!climbing(1200, false).settingOff);  // Not told during it.
    CHECK(climbing(900, false).settingOff);    // Told under the rate.
    CHECK(climbing(-1500, true).settingOff);   // A standing one stays through a descent.
  }
}
void terrainNoticeChecks() {
  terrainNoticeTiming();
  // GPS altitude against the altimeter, held for a minute.
  auto held = [](float gpsFt, float accuracyFt, float altimeterFt, float fieldFt, int setting = 2992) {
    GpsAltitudeCheck c;
    for (uint32_t t = 0; t <= 60000; t += 100)
      c.update(gpsFt, accuracyFt, altimeterFt, fieldFt, setting, nullptr, t);
    return c;
  };
  // An altimeter in air off standard: true height above the field is the indicated height times the
  // air's mean temperature over standard's, over the column below.
  auto trueFt = [](float indicatedFt, float fieldFt, float offC) {
    float standardK = 288.15f - .0019812f * (indicatedFt + fieldFt) / 2;
    return fieldFt + (indicatedFt - fieldFt) * (standardK + offC) / standardK;
  };
  // Temperature is not a setting: a cold day, 20 degrees C below standard, at 10,000 ft over a sea-level
  // field puts GPS 720 ft below the altimeter, and neither doubts GPS nor says CHECK ALTIMETER. Also over a
  // 5,000 ft field, at 37 degrees below at 3,000 ft, and hot. Without a field, the height is above sea
  // level: more allowed, never less.
  CHECK(trueFt(10000, 0, -20) < 9300);
  for (GpsAltitudeCheck c :
       {held(trueFt(10000, 0, -20), 15, 10000, 0), held(trueFt(10000, 5000, -20), 15, 10000, 5000),
        held(trueFt(3000, 0, -37), 15, 3000, 0), held(trueFt(12000, 0, 30), 15, 12000, 0),
        held(trueFt(10000, 0, -20), 15, 10000, NAN)})
    CHECK(!c.failing() && !c.settingOff && !c.advising());
  // Proves SNS-152, ALR-196.
  // The setting: on the ramp at a 500 ft field, set 0.06 inHg high, the altimeter reads 56 ft high. 30 s
  // of it is CHECK ALTIMETER, owed once, with the setting that agrees with GPS; GPS stays trusted.
  {
    GpsAltitudeCheck c;
    uint32_t t = 0;
    for (; t < 29000; t += 100) c.update(500, 10, 556, 500, 2998, nullptr, t);
    CHECK(!c.settingOff && !c.owed);  // Not before 30 s.
    for (; t <= 31000; t += 100) c.update(500, 10, 556, 500, 2998, nullptr, t);
    CHECK(c.settingOff && c.advising() && c.owed && !c.failing());
    CHECK(near(c.limitFt, 55, .1) && near(c.steadyFt, -56, .1) && c.suggested == 2992);
    // Owed until it has been on screen for 20 s, however long something else keeps it waiting. (4 s until
    // 15 December 2026: on the road it was gone before it was read.)
    for (; t <= 60000; t += 100) c.update(500, 10, 556, 500, 2998, "GPS LOST", t);
    CHECK(c.owed);
    for (int i = 0; i < 199; i++, t += 100) c.update(500, 10, 556, 500, 2998, "CHECK ALTIMETER", t);
    CHECK(c.owed);
    for (int i = 0; i < 2; i++, t += 100) c.update(500, 10, 556, 500, 2998, "CHECK ALTIMETER", t);
    CHECK(!c.owed && c.advising());  // Said; the hint on the altimeter stays.
    // Put away with two taps before its time: no longer owed, and still advised on the altimeter; not
    // acknowledged, so it is not held back as one seen on the card is.
    {
      GpsAltitudeCheck d;
      uint32_t at = 0;
      for (; at <= 31000; at += 100) d.update(500, 10, 556, 500, 2998, nullptr, at);
      for (int i = 0; i < 30; i++, at += 100) d.update(500, 10, 556, 500, 2998, "CHECK ALTIMETER", at);
      CHECK(d.owed);
      d.dismiss();
      d.update(500, 10, 556, 500, 2998, nullptr, at);
      CHECK(!d.owed && d.advising() && d.suggested == 2992 && !isfinite(d.acknowledgedFt));
    }
    // The pilot opens the altimeter card and looks: no longer advised for this difference.
    c.acknowledge();
    for (int i = 0; i < 600; i++, t += 100) c.update(500, 10, 556, 500, 2998, nullptr, t);
    CHECK(c.settingOff && !c.advising() && !c.owed);
    // The difference moves by the limit again (now 120 ft): advised again, and owed again.
    for (int i = 0; i < 600; i++, t += 100) c.update(500, 10, 620, 500, 2998, nullptr, t);
    CHECK(c.advising() && c.owed);
    // The pilot sets it right: at once nothing is advised, and nothing comes back with agreement.
    for (int i = 0; i < 600; i++, t += 100) c.update(500, 10, 501, 500, 2992, nullptr, t);
    CHECK(!c.settingOff && !c.advising() && !c.owed);
  }
  // 35 ft and twice the receiver's accuracy: 45 ft off with 10 ft of accuracy is nothing; with 40 ft of
  // accuracy, 110 ft off is nothing and 120 ft is the setting.
  CHECK(!held(500, 10, 545, 500).settingOff);
  CHECK(!held(500, 40, 610, 500).settingOff && held(500, 40, 620, 500).settingOff);
  // Height above the field widens it by 15 % with no temperature measured: 205 ft at 1,000 ft above it.
  CHECK(!held(1490 + 190, 10, 1490, 490).settingOff && held(1490 + 210, 10, 1490, 490).settingOff);
  // The altimeter the higher of the two, as a setting that is off makes it: still 200 ft, by GPS's 1,000 ft
  // above the field. By the altimeter's own 1,210 ft the limit would be 236 ft, and 210 ft off nothing.
  CHECK(!held(1490, 10, 1490 + 190, 490).settingOff && held(1490, 10, 1490 + 210, 490).settingOff);
  // Hysteresis: once advised it clears only inside 70 % of the limit.
  {
    GpsAltitudeCheck c;
    uint32_t t = 0;
    for (; t <= 40000; t += 100) c.update(500, 10, 570, 500, 2992, nullptr, t);
    CHECK(c.settingOff);
    for (; t <= 80000; t += 100) c.update(500, 10, 540, 500, 2992, nullptr, t);
    CHECK(c.settingOff);
    for (; t <= 120000; t += 100) c.update(500, 10, 530, 500, 2992, nullptr, t);
    CHECK(!c.settingOff);
  }
  // Proves ALR-195.
  // Driving, the pod's static port in a car's airflow (the road test, the pod outside): the
  // altimeter 14 ft under GPS standing and 59 ft over it at 60 kt is not the setting, and 110 ft at 60 kt still
  // is. An aircraft's port is allowed nothing.
  {
    CHECK(carStaticErrorFt(0) == 0 && carStaticErrorFt(NAN) == 0);
    CHECK(fabsf(carStaticErrorFt(60) - 81) < 2 && fabsf(carStaticErrorFt(30) - 20) < 1);
    auto drive = [](float overFt, float kt, bool driving) {
      GpsAltitudeCheck c;
      for (uint32_t t = 0; t <= 40000; t += 100)
        c.update(300, 8, 300 + overFt, 280, 2972, nullptr, t, driving ? carStaticErrorFt(kt) : 0);
      return c;
    };
    CHECK(!drive(-14, 0, true).settingOff && !drive(59, 60, true).settingOff && !drive(59, 60, true).failing());
    CHECK(drive(140, 60, true).settingOff && drive(59, 0, true).settingOff && drive(59, 60, false).settingOff);
  }
  // A receiver still settling, at 60 ft of stated accuracy, swings 280 ft and back (the road test,
  // from its log): not a jump, and nothing from it is where the difference was. Once it knows its height,
  // the altimeter reading 100 ft high on an old setting is CHECK ALTIMETER in 30 s, with 29.71 for 29.81,
  // and GPS is not doubted.
  {
    GpsAltitudeCheck c;
    uint32_t t = 0;
    for (; t <= 60000; t += 100) {  // -150 ft rising to +125 and back, over a minute.
      float swing = -150 + 275 * sinf(float(M_PI) * t / 60000);
      c.update(360 + swing, 60, 360, 250, 2981, nullptr, t);
    }
    for (; t <= 64000; t += 100) c.update(360 - 40 - 15 * (t - 60000) / 1000.f, 40, 360, 250, 2981, nullptr, t);
    CHECK(!c.failing() && !c.settingOff);
    for (; t <= 100000; t += 100) c.update(260, 15, 360, 250, 2981, nullptr, t);
    CHECK(!c.moved && !c.failing() && c.settingOff && c.advising() && near(c.suggested, 2971, 1));
    for (; t <= 1800000; t += 100) c.update(260 + 10 * sinf(t / 30000.f), 15, 360, 250, 2981, nullptr, t);
    CHECK(!c.failing() && c.advising());
  }
  // GPS 900 ft above the altimeter at 3,000 ft over a sea-level field: a setting 0.99 inHg low explains it,
  // which the weather can give. So it is the setting's and GPS is kept. With no temperature the budget
  // there is 0.54 inHg: told, with no setting offered (30.91 would be the setting).
  {
    GpsAltitudeCheck c = held(3900, 15, 3000, 0);
    CHECK(!c.failing() && c.settingOff && !c.suggested && c.suggestBound > 50);
    CHECK(near(GpsAltitudeCheck::offsetFt(3091) - GpsAltitudeCheck::offsetFt(2992), 900, 5));
  }
  // A setting turned a whole inch off, 28.92 for 29.92: the altimeter reads about 1,000 ft low. Still the
  // setting's; and on the ramp GPS suggests 29.92 back.
  {
    GpsAltitudeCheck c = held(3000, 15, 3000 + GpsAltitudeCheck::offsetFt(2892), 0, 2892);
    CHECK(!c.failing() && c.settingOff && !c.suggested);
    c = held(0, 15, GpsAltitudeCheck::offsetFt(2892), 0, 2892);
    CHECK(!c.failing() && c.settingOff && near(c.suggested, 2992, 1));
  }
  // GPS 2,500 ft off at 3,000 ft: even with its accuracy and the temperature taken off, the setting it
  // implies is past 31.00 or under 28.00, which no ordinary weather gives. GPS is doubted, and the setting
  // is not blamed. Once doubted it clears 0.05 inHg inside the range.
  for (float off : {2500.f, -2500.f}) {
    GpsAltitudeCheck c = held(3000 + off, 15, 3000, 0);
    CHECK(c.implausible && c.failing() && !c.settingOff && !c.advising());
  }
  {
    GpsAltitudeCheck c;
    c.update(3000 + 1700, 15, 3000, 0, 2992, nullptr, 0);  // Implies about 31.21.
    CHECK(c.implausible);
    c.update(3000 + 1450, 15, 3000, 0, 2992, nullptr, 100);  // About 30.97: inside, by less than 0.05.
    CHECK(c.implausible);
    c.update(3000 + 1380, 15, 3000, 0, 2992, nullptr, 200);  // About 30.90.
    CHECK(!c.implausible);
    // Nothing to compare: not failing, nothing advised.
    c.update(3900, 15, NAN, 0, 2992, nullptr, 300);
    CHECK(!c.failing() && !c.settingOff && !isfinite(c.differenceFt));
  }
  // Growing: GPS drifting up 400 ft a minute in level flight is caught in 30 s and doubted; it is never
  // taken for the setting. A climb of 1,000 ft a minute on a cold day is not growing; nor is a new
  // altimeter setting, which starts the check again. Across the clock's wrap.
  {
    GpsAltitudeCheck c;
    uint32_t t = 0xFFFFF000u;
    for (int i = 0; i <= 300; i++, t += 100)
      c.update(3000 + i * .1f * 400 / 60, 15, 3000, 0, 2992, nullptr, t);
    CHECK(c.growing && !c.implausible && c.failing() && !c.settingOff);
    // A step of 900 ft that then holds still is still GPS's, not the setting's: doubted for as long as it
    // stays, and trusted again once it is back within the setting's limit of where it was.
    GpsAltitudeCheck step;
    uint32_t s = 0;
    for (; s <= 40000; s += 100) step.update(3000, 15, 3000, 0, 2992, nullptr, s);
    for (; s <= 400000; s += 100) step.update(3900, 15, 3000, 0, 2992, nullptr, s);
    CHECK(step.moved && step.failing() && !step.settingOff && !step.advising());
    for (; s <= 460000; s += 100) step.update(3000 + 30, 15, 3000, 0, 2992, nullptr, s);
    CHECK(!step.failing() && !step.settingOff);
    // Nor does a new setting make it the setting's: the pilot sets 29.90 from the ATIS, the altimeter reads
    // 19 ft lower, and GPS is still 900 ft out, and still doubted, never suggested.
    for (; s <= 470000; s += 100) step.update(3900, 15, 3000, 0, 2992, nullptr, s);
    CHECK(step.failing());
    float lower = 3000 + GpsAltitudeCheck::offsetFt(2990) - GpsAltitudeCheck::offsetFt(2992);
    for (; s <= 540000; s += 100) step.update(3900, 15, lower, 0, 2990, nullptr, s);
    CHECK(step.moved && step.failing() && !step.settingOff);
    // GPS comes back: trusted again, and the 19 ft the setting moved are not a jump.
    for (; s <= 600000; s += 100) step.update(lower + 30, 15, lower, 0, 2990, nullptr, s);
    CHECK(!step.failing());
    // A jump that ends in agreement is not held against GPS, whatever it jumped from: GPS 2,500 ft below
    // the altimeter (doubted), then within 6 ft of it. Trusted once the jump has left the 30 s window.
    GpsAltitudeCheck back;
    for (s = 0; s <= 40000; s += 100) back.update(1200 - 2500, 15, 1200, 0, 2992, nullptr, s);
    CHECK(back.failing());
    for (; s <= 80000; s += 100) back.update(1206, 15, 1200, 0, 2992, nullptr, s);
    CHECK(!back.failing() && !back.settingOff);
    // But a jump of 400 ft at 1,000 ft, twice the setting's 200 ft there, from agreement, stays GPS's.
    GpsAltitudeCheck small;
    for (s = 0; s <= 40000; s += 100) small.update(1000, 15, 1000, 0, 2992, nullptr, s);
    for (; s <= 100000; s += 100) small.update(1400, 15, 1000, 0, 2992, nullptr, s);
    CHECK(small.moved && small.failing());
    // Proves SNS-167.
    // A swing shaped like one on a drive (simulated): GPS steady 34 ft under the altimeter, then 280 ft up
    // and back over 30 s, its stated accuracy 25 ft throughout, ending 12 ft over it. Doubted on the way, and
    // trusted again on agreeing; the setting is not judged on a window that still holds the swing, so nothing
    // is told. Judged at once, as before, the swing's mean said the altimeter read about 100 ft low.
    auto swing = [](float baseFt, float t) {
      float rise = baseFt + (250 - baseFt) * (t - 60) / 15, fall = 250 + (12 - 250) * (t - 75) / 15;
      return t < 60 ? baseFt : t < 75 ? rise : t < 90 ? fall : 12.f;
    };
    GpsAltitudeCheck swung;
    bool told = false, doubted = false;
    for (s = 0; s <= 200000; s += 100) {
      swung.update(300 + swing(-34, s / 1000.f), 25, 300, 300, 3014, nullptr, s);
      told |= swung.settingOff || swung.advising();
      doubted |= swung.failing();
    }
    CHECK(doubted && !told && !swung.failing() && swung.why == GpsAltitudeCheck::Judging);
    // A setting truly off by 150 ft, told before a swing of 300 ft further off and back, is told again only
    // after 30 s of GPS trusted.
    GpsAltitudeCheck off;
    uint32_t trustedAt = 0, toldAt = 0;
    for (s = 0; s <= 200000; s += 100) {
      float d = s < 60000   ? -150
                : s < 75000 ? -150 - 300 * (s - 60000) / 15000.f
                : s < 90000 ? -450 + 300 * (s - 75000) / 15000.f
                            : -150;
      off.update(300 + d, 25, 300, 300, 3014, nullptr, s);
      if (s == 55000) CHECK(off.settingOff);
      if (s > 75000 && !trustedAt && !off.failing()) trustedAt = s;
      if (s > 75000 && off.settingOff && !toldAt) toldAt = s;
    }
    CHECK(trustedAt && toldAt && toldAt - trustedAt >= 30000 && toldAt - trustedAt <= 36000);
    // A setting changed while the gap was steady and trusted is a new start: a real setting error left
    // by the old one is advised after 30 s of the new.
    GpsAltitudeCheck set;
    for (s = 0; s <= 40000; s += 100) set.update(500, 15, 500, 500, 2992, nullptr, s);       // On the ramp.
    float high = 500 + GpsAltitudeCheck::offsetFt(3022) - GpsAltitudeCheck::offsetFt(2992);  // 0.30 too high.
    for (; s <= 80000; s += 100) set.update(500, 15, high, 500, 3022, nullptr, s);
    CHECK(!set.failing() && set.settingOff && set.suggested == 2992);
    GpsAltitudeCheck climb;
    for (int i = 0; i <= 1200; i++) {
      float altimeter = 2000 + i * .1f * 1000 / 60;
      climb.update(trueFt(altimeter, 0, -20), 15, altimeter, 0, 2992, nullptr, uint32_t(i * 100));
      CHECK(!climb.failing());
    }
    GpsAltitudeCheck reset;
    for (int i = 0; i <= 600; i++) {
      bool set = i > 200;  // The pilot sets 29.62 for 29.92: the altimeter reads 300 ft lower.
      reset.update(3000, 15, set ? 2700 : 3000, 0, set ? 2962 : 2992, nullptr, uint32_t(i * 100));
      CHECK(!reset.failing());
    }
  }
  // The advisory's place: an advisory under every caution and the calls, over TERRAIN AVAILABLE.
  {
    PanelAlerts a;
    AlertInputs in;
    in.checkAltimeter = in.terrainAvailable = true;
    a.update(in, 0);
    CHECK(is(a.text, "CHECK ALTIMETER") && a.level == PanelAlerts::Advisory);
    in.approachCall = "MINIMUMS";
    a.update(in, 100);
    CHECK(is(a.text, "MINIMUMS"));
    in.approachCall = nullptr, in.gpsLost = true;
    a.update(in, 200);
    CHECK(is(a.text, "GPS LOST"));
  }

  // The notice: `cause` for `ms`, frames 50 ms apart, through the one-alert rules, with GPS LOST up
  // until `gpsLostUntil`. Counts the frames each terrain alert was on screen.
  using N = TerrainNotice;
  N n;
  PanelAlerts alerts;
  uint32_t now = 1000;
  struct Seen {
    uint32_t na = 0, fail = 0, back = 0, firstNa = 0;
  };
  auto run = [&](bool airborne, N::Cause cause, uint32_t ms, uint32_t gpsLostUntil = 0) {
    Seen seen;
    for (uint32_t t = 0; t < ms; t += 50, now += 50) {
      n.update(airborne, cause, alerts.text, now);
      AlertInputs in;
      in.gpsLost = int32_t(gpsLostUntil - now) > 0;
      in.terrainUnavailable = n.owes("TERRAIN N/A");
      in.terrainFailed = n.owes("TERRAIN FAIL");
      in.terrainAvailable = n.owes("TERRAIN AVAILABLE");
      alerts.update(in, now);
      if (is(alerts.text, "TERRAIN N/A") && !seen.na++) seen.firstNa = t;
      seen.fail += is(alerts.text, "TERRAIN FAIL");
      seen.back += is(alerts.text, "TERRAIN AVAILABLE");
    }
    return seen;
  };
  // On the ground, nothing: no store, no fix, for a minute.
  Seen seen = run(false, N::NoStore, 60000);
  CHECK(n.state == N::Available && !n.owed && !seen.na);
  // In the air, a fix that flickers, 3 s gone and 1 s back, never makes it: it must hold 5 s.
  for (int i = 0; i < 10; i++) {
    run(true, N::NoPosition, 3000);
    run(true, N::Working, 1000);
  }
  CHECK(n.state == N::Available && !n.owed);
  // Slow over the ground, the look-ahead does not look, on purpose: no change, for minutes.
  run(true, N::NotLooking, 300000);
  CHECK(n.state == N::Available && !n.owed);
  // Proves part of ALR-019.
  // The fix goes, and GPS LOST is up for 8 s from the same moment. TERRAIN N/A is owed after 5 s,
  // waits for GPS LOST, then is on screen for its 8 s, once; the tag stays.
  seen = run(true, N::NoPosition, 60000, now + 8000);
  CHECK(n.state == N::Unavailable && n.why == N::NoPosition && !n.owed);
  CHECK(seen.firstNa >= 8000 && seen.firstNa < 8200 && near(seen.na * 50.0, 8000, 100));
  // Proves ALR-196.
  // It comes back: 4 s is not enough, 5 s is. TERRAIN AVAILABLE for 20 s, once (4 s until 15 December 2026,
  // as CHECK ALTIMETER's), or until the pilot puts it away.
  seen = run(true, N::Working, 4000);
  CHECK(n.state == N::Unavailable && !seen.back);
  seen = run(true, N::Working, 30000);
  CHECK(n.state == N::Available && !n.owed && near(seen.back * 50.0, 20000, 100));
  {
    N away = n;
    away.owed = "TERRAIN AVAILABLE";
    away.dismiss();
    CHECK(!away.owed);
    away.owed = "TERRAIN N/A";  // A caution is not put away.
    away.dismiss();
    CHECK(away.owes("TERRAIN N/A"));
  }
  // GPS altitude doubted, then landing before it is back: cleared on the ground without a word.
  run(true, N::GpsAltitudeDoubted, 10000);
  CHECK(n.state == N::Unavailable && n.why == N::GpsAltitudeDoubted);
  seen = run(false, N::GpsAltitudeDoubted, 10000);
  CHECK(n.state == N::Available && !n.owed && !seen.na && !seen.back);
  // A store that failed its checks: TERRAIN FAIL.
  seen = run(true, N::StoreFailed, 30000);
  CHECK(n.state == N::Failed && near(seen.fail * 50.0, 8000, 100));
  std::puts("Terrain notice and GPS altitude checks passed.");
}

void alertChecks() {
  // Proves ALR-029, ALR-119.
  // The case that used to show three messages: nose well down in a steep bank. One instruction
  // at a time, in the order the recovery is flown.
  {
    PanelAlerts a;
    AlertInputs in;
    // Proves ALR-039.
    in.roll = 50, in.pitch = -25;
    a.update(in, 0);
    CHECK(is(a.text, "ROLL LEFT") && a.level == PanelAlerts::Warning);
    // Proves ALR-041.
    in.roll = -50;
    a.update(in, 100);
    CHECK(is(a.text, "ROLL RIGHT"));
    // Proves ALR-045.
    // Proves ALR-044.
    in.roll = 8;  // Wings level, nose still low.
    a.update(in, 200);
    CHECK(is(a.text, "PITCH UP") && a.level == PanelAlerts::Warning);
    // Proves ALR-017.
    in.pitch = -4;
    a.update(in, 300);
    CHECK(!a.text && a.level == PanelAlerts::None);
  }
  // Proves ALR-029.
  // Nose high comes before the bank: unloading first.
  {
    PanelAlerts a;
    AlertInputs in;
    // Proves ALR-037.
    in.roll = 50, in.pitch = 35;
    a.update(in, 0);
    CHECK(is(a.text, "PITCH DOWN"));
    // Proves ALR-039.
    in.roll = 70, in.pitch = 5;
    a.update(in, 100);
    CHECK(is(a.text, "ROLL LEFT"));
    // Proves ALR-042.
    // Proves ALR-168.
    // Rolled on to inverted and past it: either way is about as short, and the way already said is kept
    // until the wings are within 150 degrees of level on the other side, never flicked to UNUSUAL ATTITUDE
    // and back (cov-inverted).
    in.roll = 180, in.pitch = 0;
    a.update(in, 200);
    CHECK(is(a.text, "ROLL LEFT"));
    in.roll = -165;
    a.update(in, 300);
    CHECK(is(a.text, "ROLL LEFT"));
    in.roll = -140;  // Now the short way is plainly right.
    a.update(in, 400);
    CHECK(is(a.text, "ROLL RIGHT"));
  }
  // Found inverted with no roll said: neither direction is the short way. Nor with the nose straight down.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = 180, in.pitch = 0;
    a.update(in, 0);
    CHECK(is(a.text, "UNUSUAL ATTITUDE") && a.level == PanelAlerts::Warning);
    // Proves ALR-168.
    // Within 10 degrees of vertical, nose down in a 40 degree bank where the roll would be told: 79 degrees
    // down is still a roll to level, once UNUSUAL ATTITUDE has had its second (the same of the hands); 86 is not.
    in.roll = 40, in.pitch = -79;
    a.update(in, 1300);
    CHECK(is(a.text, "ROLL LEFT"));
    in.pitch = -86;
    a.update(in, 2400);
    CHECK(is(a.text, "UNUSUAL ATTITUDE"));
    in.roll = 70, in.pitch = -88;
    a.update(in, 2450);
    CHECK(is(a.text, "UNUSUAL ATTITUDE"));
  }
  // Proves ALR-168.
  // And with the wings level, straight up or straight down: within 10 degrees of vertical the bank and the
  // heading mean nothing, so neither PITCH DOWN nor PITCH UP is the way out. At 79 degrees up PITCH DOWN still
  // is. The nose 88 degrees up read PITCH DOWN, and 88 down PITCH UP. Each step a second after the last: a
  // recovery shown is kept that long before another for the same hands.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = 0, in.pitch = 79;
    a.update(in, 0);
    CHECK(is(a.text, "PITCH DOWN"));
    in.pitch = 88;
    a.update(in, 1100);
    CHECK(is(a.text, "UNUSUAL ATTITUDE") && a.level == PanelAlerts::Warning);
    in.pitch = -88;
    a.update(in, 2200);
    CHECK(is(a.text, "UNUSUAL ATTITUDE") && a.level == PanelAlerts::Warning);
    // Inverted with the nose high: still no one direction, not PITCH DOWN.
    in.roll = 180, in.pitch = 35;
    a.update(in, 3300);
    CHECK(is(a.text, "UNUSUAL ATTITUDE"));
    in.roll = -180, in.pitch = -30;
    a.update(in, 4400);
    CHECK(is(a.text, "UNUSUAL ATTITUDE"));
    // Level again: nothing.
    in.roll = 0, in.pitch = 0;
    a.update(in, 5500);
    CHECK(!a.text);
  }
  // Within 10 degrees of vertical the roll is no direction, whatever the wings read: UNUSUAL ATTITUDE, held
  // until the nose is 15 degrees off vertical (cov-vertical).
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = 10, in.pitch = -82;
    a.update(in, 0);
    CHECK(is(a.text, "UNUSUAL ATTITUDE"));
    in.pitch = -78;
    a.update(in, 100);
    CHECK(is(a.text, "UNUSUAL ATTITUDE"));
    in.pitch = -74;
    a.update(in, 200);
    CHECK(is(a.text, "PITCH UP"));
  }
  // A recovery given way to one that asks the same of the hands is kept a second, read and said once; one
  // that asks something else, STALL and PULL UP take its place at once, and it goes at once when it is over.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = 10, in.pitch = -25, in.ias = 160, in.cautionKt = 130, in.neverExceedKt = 172;
    a.update(in, 0);
    CHECK(is(a.text, "PITCH UP"));
    in.ias = 180;  // Past VNE: the nose up and the power off, as PITCH UP asked.
    a.update(in, 300);
    CHECK(is(a.text, "PITCH UP"));
    a.update(in, 900);
    CHECK(is(a.text, "PITCH UP"));
    a.update(in, 1000);
    CHECK(is(a.text, "OVERSPEED"));
    in.ias = 160, in.roll = 70;  // The wings past the limit: a roll, not the nose, so at once.
    a.update(in, 1100);
    CHECK(is(a.text, "ROLL LEFT"));
    in.roll = 10;
    a.update(in, 1200);
    CHECK(is(a.text, "PITCH UP"));
    in.pitch = -4;  // Over: gone at once, never a stale instruction.
    a.update(in, 1300);
    CHECK(is(a.text, "CAUTION SPEED") || !a.text);
  }
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = 0, in.pitch = 35;
    a.update(in, 0);
    CHECK(is(a.text, "PITCH DOWN"));
    in.stall = true;  // STALL is never held back.
    a.update(in, 100);
    CHECK(is(a.text, "STALL"));
    in.stall = false;  // The wing flies again, the nose still high: STALL kept its second, then PITCH DOWN.
    a.update(in, 700);
    CHECK(is(a.text, "STALL"));
    a.update(in, 1100);
    CHECK(is(a.text, "PITCH DOWN"));
    in.height = 80, in.sinkFpm = 1500, in.pitch = -25;  // PULL UP is never held back.
    a.update(in, 1200);
    a.update(in, 1450);
    CHECK(is(a.text, "PULL UP"));
  }
  // The laser alone (no look-ahead): a slope closing at 2,400 fpm is TERRAIN; once it stops closing, held
  // until the altimeter has gained 300 ft over where it last closed by 500 fpm or more (the smoothed rate
  // falls through it a second past the crest), or for 45 s level, never ended at the crest
  // (cov-laser-foothills).
  for (bool climb : {true, false}) {
    PanelAlerts a;
    AlertInputs in;
    in.roll = 0, in.pitch = 2, in.lookAheadBlind = true, in.altitudeFt = 3000, in.laserFt = 1500;
    uint32_t t = 0;
    for (; t < 10000; t += 100) {
      in.laserFt -= 4;  // 2,400 fpm.
      a.update(in, t);
    }
    CHECK(is(a.text, "TERRAIN") || is(a.text, "PULL UP"));
    uint32_t closed = t;
    for (; t < closed + 60000; t += 100) {  // Over the crest: the ground no longer closes.
      if (climb) in.altitudeFt = fminf(3450, in.altitudeFt + 1.5f), in.laserFt += 1.5f;  // 900 fpm.
      a.update(in, t);
      bool up = is(a.text, "TERRAIN") || is(a.text, "PULL UP");
      if (t < closed + 5000) CHECK(up);
      if (climb && in.altitudeFt < 3000 + 290) CHECK(up);
      if (climb && in.altitudeFt > 3000 + 380) CHECK(!up);  // Gained, and its 2 s kept up (keepUp) gone.
      if (!climb && t < closed + 44000) CHECK(is(a.text, "TERRAIN"));
      if (!climb && t > closed + 49000) CHECK(!up);  // 45 s from the rate falling under 500, 2.4 s on.
    }
  }
  // Short of an upset the panel names what is wrong, once, and gives no instruction.
  {
    PanelAlerts a;
    AlertInputs in;
    // Proves ALR-075.
    in.roll = 47, in.pitch = -12;
    a.update(in, 0);
    CHECK(!a.text);  // Held a second before it is told: a gust takes the wings there for a moment.
    // Proves ALR-073.
    a.update(in, 1100);
    CHECK(is(a.text, "BANK ANGLE") && a.level == PanelAlerts::Caution);
    // Proves ALR-018.
    in.roll = 10;
    a.update(in, 1200);
    CHECK(is(a.text, "BANK ANGLE"));  // Kept up 2 s (keepUp): the banner is read, not flicked past.
    // Proves ALR-076.
    a.update(in, 3100);
    CHECK(is(a.text, "PITCH LOW") && a.level == PanelAlerts::Caution);
    // Proves ALR-072.
    in.pitch = 27;
    a.update(in, 3200);
    a.update(in, 4300);
    CHECK(is(a.text, "PITCH HIGH"));  // Above PITCH LOW: takes its place at once.
    in.roll = in.pitch = NAN;         // No attitude: nothing to say about it, once its 2 s are up.
    a.update(in, 4400);
    a.update(in, 6300);
    CHECK(!a.text);
  }
  // PITCH HIGH's own figures: over 25 degrees for a second, or 30 at once. 24 degrees is never told, 26 not
  // before its second, and 29 not at once.
  {
    // Proves ALR-072.
    PanelAlerts a;
    AlertInputs in;
    in.roll = 0, in.pitch = 24;
    for (uint32_t t = 0; t <= 3000; t += 100) a.update(in, t);
    CHECK(!a.text);
    in.pitch = 26;
    a.update(in, 3100);
    a.update(in, 4000);
    CHECK(!a.text);
    a.update(in, 4100);
    CHECK(is(a.text, "PITCH HIGH") && a.level == PanelAlerts::Caution);
    PanelAlerts under, at;
    in.pitch = 29;
    under.update(in, 0);
    CHECK(!under.text);
    in.pitch = 30;
    at.update(in, 0);
    CHECK(is(at.text, "PITCH HIGH"));
  }
  // Proves ALR-120.
  // The attitude alerts are not fed on the ground and stopped, and only then: the ground known and GPS under
  // 5 kt, or driving. Nothing unknown quiets them: no fix, or a state not yet told.
  {
    CHECK(parkedForAttitude(false, AirGround::Ground, 0) && parkedForAttitude(false, AirGround::Ground, 4.9f));
    CHECK(!parkedForAttitude(false, AirGround::Ground, 5) && !parkedForAttitude(false, AirGround::Ground, NAN));
    CHECK(!parkedForAttitude(false, AirGround::Unknown, 0) && !parkedForAttitude(false, AirGround::Airborne, 0));
    CHECK(parkedForAttitude(true, AirGround::Ground, 60) && parkedForAttitude(true, AirGround::Unknown, NAN));
  }
  // Proves ALR-045.
  // Fed an attitude, the alerts say what they see whatever the speed reads: with no airspeed at all too.
  {
    PanelAlerts a;
    AlertInputs in;
    in.ias = 0;
    in.roll = 10, in.pitch = -25;
    for (uint32_t t = 0; t < 30000; t += 100) {
      a.update(in, t);
      CHECK(is(a.text, "PITCH UP"));
    }
    // Proves ALR-075.
    in.ias = NAN;  // With the pod gone too.
    in.roll = 50, in.pitch = 0;
    a.update(in, 30100);
    CHECK(is(a.text, "BANK ANGLE"));
  }
  // Proves ALR-122.
  // Airborne or on the ground. Airborne is flying speed and height together, held for a second.
  {
    AirGround g;
    CHECK(g.state == AirGround::Unknown);
    uint32_t t = 0;
    auto run = [&](float ias, float gs, float agl, uint32_t ms) {
      for (uint32_t end = t + ms; t < end; t += 50) g.update(ias, gs, agl, t);
    };
    run(NAN, NAN, NAN, 500);  // Nothing to go by.
    CHECK(g.state == AirGround::Unknown);
    run(0, NAN, 3, 100);  // Standing on the ramp: known at once.
    CHECK(g.state == AirGround::Ground);
    // Proves ALR-124.
    run(70, 68, 3, 5000);  // The take-off roll: speed without height.
    CHECK(g.state == AirGround::Ground);
    run(0, 0, 400, 5000);  // Carried up a tower: height without speed.
    CHECK(g.state == AirGround::Ground);
    // Proves ALR-122.
    run(72, 70, 12, 900);  // Off the runway, but not yet for a second.
    CHECK(g.state == AirGround::Ground);
    run(72, 70, 14, 200);
    CHECK(g.state == AirGround::Airborne);
    // Either speed will do: a headwind that holds the groundspeed under 50, or a tailwind the airspeed.
    run(60, 35, 500, 3000);
    CHECK(g.state == AirGround::Airborne);
    run(48, 75, 500, 3000);
    CHECK(g.state == AirGround::Airborne);
    // Proves ALR-127.
    // What cannot be told keeps the last answer: the pod gone and no fix, or no height from either source.
    run(NAN, NAN, 500, 5000);
    CHECK(g.state == AirGround::Airborne);
    run(90, 88, NAN, 5000);
    CHECK(g.state == AirGround::Airborne);
    // One speed left, and it is flying speed: still airborne.
    run(NAN, 80, 500, 3000);
    CHECK(g.state == AirGround::Airborne);
    // Proves ALR-126.
    // The flare: floating between 6 and 12 ft does not flip it, and a moment under 5 ft does not either.
    for (int i = 0; i < 40; i++) run(62, 60, i % 2 ? 6 : 12, 300);
    CHECK(g.state == AirGround::Airborne);
    run(60, 58, 4, 600);
    run(60, 58, 8, 600);
    CHECK(g.state == AirGround::Airborne);
    // Proves ALR-126.
    run(58, 56, 2, 900);  // Down, for under a second.
    CHECK(g.state == AirGround::Airborne);
    run(58, 56, 2, 200);
    CHECK(g.state == AirGround::Ground);
    // A bounce to 8 ft is not airborne again: leaving the ground takes more than 10 ft.
    run(55, 53, 8, 3000);
    CHECK(g.state == AirGround::Ground);
    // Proves ALR-125.
    // Slowing in the air to under 45 kt on both is a stall, not a landing, 300 ft up or 2,500: still
    // airborne, so its recovery is not a lift-off from there, and the approach, the director and the terrain
    // look-ahead are not ended while the aircraft falls. Slow near the ground, with a height that reads 60 ft
    // on the runway (GPS over a store's ground that far out), or with no height, is the ground.
    run(80, 78, 300, 2000);
    CHECK(g.state == AirGround::Airborne);
    run(47, 46, 300, 3000);
    CHECK(g.state == AirGround::Airborne);
    run(44, 43, 2500, 3000);
    CHECK(g.state == AirGround::Airborne);
    run(44, 43, 300, 3000);
    CHECK(g.state == AirGround::Airborne);
    run(44, 43, 60, 1100);
    CHECK(g.state == AirGround::Ground);
    run(80, 78, 300, 2000);
    run(30, 28, NAN, 1100);
    CHECK(g.state == AirGround::Ground);
    // The clock wrapping does not disturb the second it waits.
    AirGround w;
    uint32_t wt = 0xFFFFFC00u;
    w.update(0, 0, 0, wt);
    for (int i = 0; i < 19; i++) w.update(80, 80, 100, wt += 50);
    CHECK(w.state == AirGround::Ground);
    for (int i = 0; i < 3; i++) w.update(80, 80, 100, wt += 50);
    CHECK(w.state == AirGround::Airborne);
    // Proves part of ALR-123.
    // The flying speed is the aircraft's: 10 % under its stall speed with landing flap. The factory DA40's
    // 60 kt gives 54 to leave the ground and 49 to be back on it; a 40 kt stall, 36 and 31.
    for (float stall : {60.f, 40.f}) {
      AirGround p;
      p.flyingKt = AirGround::flyingSpeedKt(stall);
      CHECK(near(p.flyingKt, stall * .9f, .001));
      uint32_t pt = 0;
      auto fly = [&](float kt, float agl, uint32_t ms) {
        for (uint32_t end = pt + ms; pt < end; pt += 50) p.update(kt, kt, agl, pt);
      };
      fly(0, 0, 100);
      fly(p.flyingKt - 1, 20, 3000);  // Height, but a knot short of flying speed: the ground.
      CHECK(p.state == AirGround::Ground);
      fly(p.flyingKt + 1, 20, 1100);
      CHECK(p.state == AirGround::Airborne);
      // Proves ALR-126.
      fly(p.flyingKt - 4, 20, 3000);  // Slower, but not 5 kt under: still flying.
      CHECK(p.state == AirGround::Airborne);
      fly(p.flyingKt - 6, 20, 1100);
      CHECK(p.state == AirGround::Ground);
    }
  }
  // Proves ALR-119.
  // Proves part of ALR-001.
  // Every attitude there is: one message, and it is either an instruction at warning level
  // or a description at caution level. Never both, never joined.
  for (int pitch = -90; pitch <= 90; pitch += 1)
    for (int roll = -180; roll <= 180; roll += 1) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = float(roll), in.pitch = float(pitch);
      a.update(in, 0);
      if (!a.text) {
        CHECK(a.level == PanelAlerts::None);
        continue;
      }
      CHECK(!strchr(a.text, '/') && !strchr(a.text, ',') && !strchr(a.text, '\n') && strlen(a.text) <= 17);
      // Proves part of ALR-005.
      bool action = among(a.text, actions, 5) || is(a.text, "UNUSUAL ATTITUDE");
      bool hint = among(a.text, hints, 3);
      CHECK(action != hint);
      // Proves ALR-070.
      // Proves ALR-036, ALR-040.
      CHECK(a.level == (action ? PanelAlerts::Warning : PanelAlerts::Caution));
      // Proves part of ALR-007.
      // An instruction always reduces the upset it is about.
      if (is(a.text, "ROLL LEFT")) CHECK(roll > 0);
      if (is(a.text, "ROLL RIGHT")) CHECK(roll < 0);
      if (is(a.text, "PITCH UP")) CHECK(pitch < 0);
      if (is(a.text, "PITCH DOWN")) CHECK(pitch > 0);
    }
  // Proves part of ALR-027.
  // Terrain outranks the attitude, and the attitude outranks a speed caution.
  {
    PanelAlerts a;
    AlertInputs in;
    // Proves ALR-028.
    in.roll = 50, in.pitch = -25, in.ias = 150, in.cautionKt = 130, in.neverExceedKt = 172;
    in.height = 80, in.sinkFpm = 1500;
    a.update(in, 0);
    a.update(in, 300);  // A terrain state has to last a quarter second.
    CHECK(is(a.text, "PULL UP") && a.level == PanelAlerts::Warning);
    in.height = in.sinkFpm = NAN;
    a.update(in, 400);
    CHECK(is(a.text, "ROLL LEFT"));
    // Proves ALR-084.
    // Proves ALR-086.
    in.roll = 0, in.pitch = 0;
    a.update(in, 500);
    CHECK(is(a.text, "CAUTION SPEED") && a.level == PanelAlerts::Caution);
    // Proves ALR-035.
    in.ias = 173;
    a.update(in, 600);
    // Proves ALR-034.
    CHECK(is(a.text, "OVERSPEED") && a.level == PanelAlerts::Warning);
    in.ias = 171;  // Two knots of hysteresis.
    a.update(in, 700);
    CHECK(is(a.text, "OVERSPEED"));
    // Proves ALR-204.
    // No airspeed, because the sensor is past the top of its range at 206 kt: at least that fast, and the
    // warning stays. Not for a range that ends under VNE, nor with no airspeed for any other reason.
    in.ias = NAN, in.iasAtLeast = 206;
    a.update(in, 750);
    CHECK(is(a.text, "OVERSPEED") && a.level == PanelAlerts::Warning);
    in.iasAtLeast = 150;
    a.update(in, 760);
    CHECK(!is(a.text, "OVERSPEED"));
    in.iasAtLeast = NAN;
    a.update(in, 770);
    CHECK(!is(a.text, "OVERSPEED"));
    in.ias = 173;
    a.update(in, 780);
    CHECK(is(a.text, "OVERSPEED"));
    in.ias = 171;
    a.update(in, 790);
    in.ias = 120;
    a.update(in, 800);
    CHECK(!a.text);
  }
  // The warnings' order, each pair standing together: overspeed over the attitude recovery, terrain over
  // overspeed, stall over terrain.
  {
    // Proves ALR-028.
    PanelAlerts a;
    AlertInputs in;
    in.roll = 50, in.pitch = -25, in.ias = 173, in.neverExceedKt = 172;
    a.update(in, 0);
    CHECK(is(a.text, "OVERSPEED"));
    in.height = 80, in.sinkFpm = 1500;
    a.update(in, 100);
    a.update(in, 400);
    CHECK(is(a.text, "PULL UP"));
    in.stall = true;
    a.update(in, 500);
    CHECK(is(a.text, "STALL"));
  }
  // VNE and VNO from both sides: OVERSPEED at VNE itself and not a knot under, CAUTION SPEED a knot over VNO
  // and not a knot under.
  {
    // Proves ALR-035, ALR-086.
    auto at = [](float ias) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0, in.ias = ias, in.cautionKt = 130, in.neverExceedKt = 172;
      a.update(in, 0);
      return a.text;
    };
    CHECK(!at(129) && is(at(131), "CAUTION SPEED") && is(at(171), "CAUTION SPEED") && is(at(172), "OVERSPEED"));
  }
  // IAS DISAGREE, and what it does to the alerts told from the airspeed.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0;
    in.stallKt = 66, in.flapsStallKt = 60, in.cautionKt = 130, in.neverExceedKt = 172;
    in.altitudeFt = 5000, in.aglFt = 4000;
    uint32_t t = 0;
    int told = 0;  // Updates, 100 ms apart, with IAS DISAGREE on screen.
    auto run = [&](float ias, float gapKt, uint32_t ms) {
      in.ias = ias, in.airspeedGapKt = gapKt;
      for (uint32_t end = t + ms; t < end; t += 100) {
        a.update(in, t);
        told += is(a.text, "IAS DISAGREE");
      }
    };
    // Proves ALR-064.
    // Proves part of ALR-066.
    // A caution. The airspeed 25 kt from what GPS and the wind give, for 3 s: 24 kt out is never told, 26 kt not before
    // its 3 s.
    run(90, -24, 10000);
    CHECK(a.flying && !a.text && !a.iasDisagree);
    run(90, -26, 3000);
    CHECK(!a.text);
    run(90, -26, 100);
    CHECK(is(a.text, "IAS DISAGREE") && a.level == PanelAlerts::Caution);
    // Proves part of ALR-019.
    // A notice: on screen 8 s in all, however long a higher alert keeps it waiting. GLIDEPATH takes its place
    // for 5 s; it then has the rest of its 8 s, and the airspeed stays doubted after it.
    in.belowPath = true;
    run(90, -26, 5000);
    CHECK(is(a.text, "GLIDEPATH"));
    in.belowPath = false;
    run(90, -26, 7000);
    CHECK(is(a.text, "IAS DISAGREE"));
    run(90, -26, 2000);
    CHECK(!a.text && a.iasDisagree && near(told * 100, 8000, 100));
    // Proves ALR-035, ALR-086.
    // Proves part of ALR-146.
    // While it stands nothing is told from that airspeed: not OVERSPEED over VNE, CAUTION SPEED over VNO, nor
    // AIRSPEED LOW or STALL under the stall speeds. Agreeing again, the same slow speed is told.
    run(173, 60, 1000);
    CHECK(!a.text);
    run(150, 40, 1000);
    CHECK(!a.text);
    run(50, -60, 3000);
    CHECK(!a.text && a.iasDisagree);
    // Nor in the seconds it still stands with the two close again: 4 s on, the slow speed is not yet told.
    run(50, 0, 4000);
    CHECK(!a.text && a.iasDisagree);
    run(90, 0, 6000);
    CHECK(!a.iasDisagree);
    run(50, 0, 1200);
    CHECK(is(a.text, "STALL"));
    // CAUTION SPEED already up when the disagreement comes goes with it: the notice takes its place, and
    // after the notice there is nothing, at the same 140 kt.
    PanelAlerts over;
    in.ias = 140, in.airspeedGapKt = 0;
    for (t = 0; t < 2000; t += 100) over.update(in, t);
    CHECK(is(over.text, "CAUTION SPEED"));
    in.airspeedGapKt = 30;
    for (; t < 5200; t += 100) over.update(in, t);
    CHECK(is(over.text, "IAS DISAGREE"));
    for (; t < 15000; t += 100) over.update(in, t);
    CHECK(!over.text && over.iasDisagree);
  }
  // An airspeed 15 kt out from what GPS and the wind give, short of IAS DISAGREE: nothing is raised from it.
  {
    // Proves ALR-140.
    // Armed at 90 kt, then 2 s at `ias` with the airspeed `gapKt` out: what is shown. The flaps-up stall is 66 kt
    // and VS0 60.
    auto shown = [](float ias, float gapKt) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0, in.stallKt = 66, in.flapsStallKt = 60, in.altitudeFt = 5000, in.aglFt = 4000;
      in.ias = 90;
      uint32_t t = 0;
      for (; t < 6000; t += 100) a.update(in, t);
      in.ias = ias, in.airspeedGapKt = gapKt;
      for (; t < 8000; t += 100) a.update(in, t);
      return a.text;
    };
    CHECK(is(shown(64, -14), "AIRSPEED LOW") && is(shown(64, 14), "AIRSPEED LOW"));
    CHECK(!shown(64, -16) && !shown(64, 16));
    CHECK(is(shown(55, -14), "STALL") && is(shown(55, 14), "STALL"));
    // Proves ALR-164.
    // Nor is a STALL raised from a pitot reading low against GPS, or high.
    CHECK(!shown(55, -16) && !shown(55, 16));
    // A STALL already told is kept when the pitot reads under what GPS and the wind give, as it does at the
    // stall's angle; reading over, it is doubted still, and goes.
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0, in.stallKt = 66, in.flapsStallKt = 60, in.altitudeFt = 5000, in.aglFt = 4000;
    uint32_t t = 0;
    auto run = [&](float ias, float gapKt, uint32_t ms) {
      in.ias = ias, in.airspeedGapKt = gapKt;
      for (uint32_t end = t + ms; t < end; t += 100) a.update(in, t);
    };
    run(90, 0, 6000);
    run(55, 0, 1500);
    CHECK(is(a.text, "STALL"));
    run(55, -20, 3000);
    CHECK(is(a.text, "STALL"));
    run(55, 20, 100);
    CHECK(!a.text);
    // Proves ALR-163.
    // AIRSPEED LOW with the speed back before its 3 s are up: kept to 3 s; gone at once when the airspeed is
    // doubted, or with the ground near.
    for (int why = 0; why < 3; why++) {
      PanelAlerts s;
      AlertInputs low;
      low.roll = low.pitch = 0, low.stallKt = 66, low.altitudeFt = 5000, low.aglFt = 4000, low.ias = 90;
      uint32_t at = 0;
      for (; at < 6000; at += 100) s.update(low, at);
      low.ias = 64;
      for (; at < 8200; at += 100) s.update(low, at);  // Raised at 6.0 s, and past its 2 s on screen.
      CHECK(is(s.text, "AIRSPEED LOW"));
      low.ias = 80;
      if (why == 1) low.airspeedGapKt = 16;
      if (why == 2) low.aglFt = 60;
      for (; at < 9000; at += 100) s.update(low, at);  // To 2.9 s after it came.
      CHECK(why ? !s.text : is(s.text, "AIRSPEED LOW"));
      for (; at < 9200; at += 100) s.update(low, at);
      CHECK(!s.text);
    }
  }
  // Mode 1: the descent rate against GPS height over the terrain store, each envelope's corners either side
  // of its line. Garmin's TSO-C151d envelope, read off a graph: provisional figures.
  {
    auto after = [](float height, float sinkFpm) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0;
      in.height = height, in.sinkFpm = sinkFpm;
      a.update(in, 1000);
      CHECK(!a.text);  // Not yet a quarter second.
      a.update(in, 1300);
      return a.text;
    };
    const float sinkRate[][2] = {{50, 1150}, {1500, 2400}, {3070, 4900}, {5500, 12000}, {775, 1775}};
    for (auto& p : sinkRate) {
      CHECK(is(after(p[0], p[1] + 20), "SINK RATE"));
      CHECK(!after(p[0], p[1] - 20));
    }
    const float pullUp[][2] = {{50, 1400}, {1200, 2400}, {2450, 4900}, {4400, 12000}};
    for (auto& p : pullUp) {
      CHECK(is(after(p[0], p[1] + 20), "PULL UP"));
      CHECK(!is(after(p[0], p[1] - 20), "PULL UP"));
    }
    CHECK(is(after(1200, 2380), "SINK RATE"));  // Under the warning, over the caution.
    CHECK(is(after(5490, 12100), "SINK RATE") && !after(5510, 20000));  // Above the envelope's top.
    CHECK(is(after(4390, 12100), "PULL UP") && is(after(4410, 12100), "SINK RATE"));
    CHECK(!after(49, 5000) && !after(0, 5000));  // Nothing below 50 ft.
    CHECK(!after(NAN, 5000) && !after(1000, NAN) && !after(1000, -5000));  // No 3D fix; no rate; a climb.
    CHECK(is(after(80, 1500), "PULL UP"));
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0;
    in.height = 1500, in.sinkFpm = 2420;
    a.update(in, 0);
    a.update(in, 300);
    // Proves ALR-050.
    CHECK(is(a.text, "SINK RATE") && a.level == PanelAlerts::Caution);
    in.sinkFpm = 2200;  // Held down to 90 % of the line.
    a.update(in, 400);
    CHECK(is(a.text, "SINK RATE"));
    in.sinkFpm = 2100;
    a.update(in, 500);
    a.update(in, 2400);
    CHECK(!a.text);     // Gone at 500 ms; up 2 s (keepUp) until 2,300 ms.
    // Proves ALR-178.
    in.sinkFpm = 3100;  // Over the warning line, which comes as the caution's quarter second did.
    a.update(in, 2500);
    a.update(in, 2800);
    CHECK(is(a.text, "PULL UP") && a.level == PanelAlerts::Warning && a.cue == PanelAlerts::CueUp);
    // Proves ALR-017.
    in.height = NAN;  // The 3D fix lost: Mode 1 goes quiet at once, a warning never kept.
    a.update(in, 2900);
    CHECK(!a.text);
    // Proves ALR-169.
    // The path ahead still raises its own caution, as before.
    in.height = 1500, in.sinkFpm = 0, in.cautionAheadS = 30;
    a.update(in, 3000);
    a.update(in, 3300);
    CHECK(is(a.text, "TERRAIN") && a.level == PanelAlerts::Caution);
    // Held to 30 ft and to 100 ft over each line's top: SINK RATE up at 40 ft, gone at 28; raised under its top
    // of 5,500 ft, up at 5,590 ft and gone at 5,610. PULL UP likewise, to 30 ft, to 4,500 ft, and to 90 % of
    // its rate. Each change is read after the caution's 2 s on screen, and given the quarter second SINK RATE
    // takes to come in PULL UP's place.
    auto held = [](float height, float sinkFpm, float toHeight, float toSinkFpm) {
      PanelAlerts h;
      AlertInputs at;
      at.roll = at.pitch = 0, at.height = height, at.sinkFpm = sinkFpm;
      uint32_t t = 0;
      for (; t < 2500; t += 100) h.update(at, t);
      at.height = toHeight, at.sinkFpm = toSinkFpm;
      for (; t < 2900; t += 100) h.update(at, t);
      return h.text;
    };
    CHECK(is(held(60, 1500, 60, 1500), "PULL UP") && is(held(60, 1350, 60, 1350), "SINK RATE"));
    CHECK(is(held(60, 1350, 40, 1350), "SINK RATE") && !held(60, 1350, 28, 1350));
    CHECK(is(held(60, 1500, 40, 1500), "PULL UP") && !held(60, 1500, 28, 1500));
    CHECK(is(held(5490, 12100, 5590, 12100), "SINK RATE") && !held(5490, 12100, 5610, 12100));
    CHECK(is(held(4390, 12100, 4490, 12100), "PULL UP") && is(held(4390, 12100, 4510, 12100), "SINK RATE"));
    CHECK(is(held(1200, 2450, 1200, 2200), "PULL UP") && is(held(1200, 2450, 1200, 2100), "SINK RATE"));
  }
  // The look-ahead's seconds, each window from both sides: raised a second inside it and not a second outside,
  // kept a second inside its hold and let go a second outside.
  {
    struct Ahead {
      PanelAlerts a;
      AlertInputs in;
      uint32_t t = 0;
      // What is shown after `ms` more with the path's point, the level-off's and the climb-out's this far off.
      const char* run(float cautionS, float warningS, float imminentS, uint32_t ms) {
        in.roll = in.pitch = 0;
        in.cautionAheadS = cautionS, in.warningAheadS = warningS, in.imminentAheadS = imminentS;
        for (uint32_t end = t + ms; t < end; t += 50) a.update(in, t);
        return a.text;
      }
    };
    // The path within the clearance: TERRAIN within 40 s, kept until more than 45 s away. The caution goes
    // after a second of nothing.
    Ahead path;
    CHECK(!path.run(41, NAN, NAN, 3000));
    CHECK(is(path.run(39, NAN, NAN, 500), "TERRAIN") && path.a.level == PanelAlerts::Caution);
    CHECK(is(path.run(44, NAN, NAN, 3000), "TERRAIN"));
    CHECK(is(path.run(46, NAN, NAN, 900), "TERRAIN") && !path.run(46, NAN, NAN, 300));
    // The climb-out no longer clearing: TERRAIN within 60 s, 20 s before it is a warning, kept until more than
    // 65 s away.
    Ahead climb;
    CHECK(!climb.run(NAN, NAN, 61, 3000));
    CHECK(is(climb.run(NAN, NAN, 59, 500), "TERRAIN") && climb.a.level == PanelAlerts::Caution);
    CHECK(is(climb.run(NAN, NAN, 64, 3000), "TERRAIN"));
    CHECK(is(climb.run(NAN, NAN, 66, 900), "TERRAIN") && !climb.run(NAN, NAN, 66, 300));
    // And PULL UP within 40 s of it: at 41 s still the caution.
    CHECK(is(climb.run(NAN, NAN, 41, 500), "TERRAIN"));
    CHECK(is(climb.run(NAN, NAN, 39, 500), "PULL UP") && climb.a.level == PanelAlerts::Warning);
    // Levelling off no longer clearing: PULL UP within 20 s, kept until more than 25 s away, then gone at once.
    Ahead level;
    CHECK(!level.run(NAN, 21, NAN, 3000));
    CHECK(is(level.run(NAN, 19, NAN, 500), "PULL UP") && level.a.level == PanelAlerts::Warning);
    CHECK(is(level.run(NAN, 24, NAN, 3000), "PULL UP"));
    CHECK(!level.run(NAN, 26, NAN, 50));
    // Held by distance: raised at 60 m/s and slowed to 40, the seconds stretch by half, and the hold's 45 s is
    // 67.5 s as they read. 66 s keeps TERRAIN and 69 s lets it go; at the speed it was raised at, 66 s lets it
    // go. Faster than it was raised at, the seconds count as they are.
    for (float speed : {40.f, 60.f, 90.f}) {
      Ahead slowed;
      slowed.in.aheadSpeed = 60;
      CHECK(is(slowed.run(39, NAN, NAN, 500), "TERRAIN"));
      slowed.in.aheadSpeed = speed;
      CHECK(is(slowed.run(speed < 60 ? 66 : 44, NAN, NAN, 3000), "TERRAIN"));
      CHECK(!slowed.run(speed < 60 ? 69 : 46, NAN, NAN, 1200));
      // PULL UP's 25 s likewise: 37.5 s as they read.
      Ahead pull;
      pull.in.aheadSpeed = 60;
      CHECK(is(pull.run(NAN, 19, NAN, 500), "PULL UP"));
      pull.in.aheadSpeed = speed;
      CHECK(is(pull.run(NAN, speed < 60 ? 36 : 24, NAN, 3000), "PULL UP"));
      CHECK(!pull.run(NAN, speed < 60 ? 39 : 26, NAN, 50));
    }
    // Raising is by the seconds as they are: a slower aircraft's 41 s raises nothing.
    Ahead slow;
    slow.in.aheadSpeed = 40;
    CHECK(!slow.run(41, NAN, NAN, 3000) && !slow.run(NAN, 21, NAN, 3000));
    // Proves ALR-170.
    // A mast or tower is what the path comes near: OBSTACLE, a caution as TERRAIN is. It stays OBSTACLE while
    // the caution is held after the tower has left the path, and TERRAIN stays TERRAIN.
    for (bool tower : {true, false}) {
      Ahead by;
      by.in.obstacleAhead = tower;
      CHECK(is(by.run(30, NAN, NAN, 500), tower ? "OBSTACLE" : "TERRAIN") && by.a.level == PanelAlerts::Caution);
      by.run(30, NAN, NAN, 2500);
      by.in.obstacleAhead = !tower;
      CHECK(is(by.run(NAN, NAN, NAN, 900), tower ? "OBSTACLE" : "TERRAIN"));
      CHECK(!by.run(NAN, NAN, NAN, 300));
    }
  }
  // The laser's closure on the ground, which stands in only while the look-ahead is blind.
  {
    // The laser's height falling at `fpm` from `fromFt` to 60 ft, read every 100 ms: the height at which
    // `alert` is first shown, NAN if never.
    auto firstAt = [](float fromFt, float fpm, const char* alert, bool blind = true) -> float {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0, in.lookAheadBlind = blind;
      uint32_t t = 0;
      for (float h = fromFt; h > 60; h -= fpm / 600, t += 100) {
        in.laserFt = h;
        a.update(in, t);
        if (is(a.text, alert)) return h;
      }
      return NAN;
    };
    // With the look-ahead working, a closure of 3,000 fpm all the way down tells nothing; blind, it is PULL UP.
    CHECK(isnan(firstAt(2400, 3000, "TERRAIN", false)) && isnan(firstAt(2400, 3000, "PULL UP", false)));
    CHECK(firstAt(2400, 3000, "PULL UP") > 60);
    // TERRAIN at 1,500 fpm: 1,450 never tells it and 1,550 does. With 35 s to go: at 1,600 fpm that is 933 ft,
    // and it comes a second and the alerts' own quarter second (35 ft) under that.
    CHECK(isnan(firstAt(2400, 1450, "TERRAIN")) && firstAt(2400, 1550, "TERRAIN") > 60);
    float terrainFt = firstAt(2400, 1600, "TERRAIN");
    CHECK(terrainFt > 890 && terrainFt < 934);
    // PULL UP at 2,000 fpm: 1,950 never tells it and 2,050 does. With 20 s to go: at 2,100 fpm that is 700 ft.
    CHECK(isnan(firstAt(2400, 1950, "PULL UP")) && firstAt(2400, 2050, "PULL UP") > 60);
    float pullFt = firstAt(2400, 2100, "PULL UP");
    CHECK(pullFt > 650 && pullFt < 701);
    // Nothing above 2,500 ft, and held a second first: at 8,000 fpm, with 19 s to go at 2,500 ft, PULL UP
    // comes that second and the alerts' own quarter second (173 ft) under it, with no TERRAIN before it. A
    // hold a quarter second shorter or longer would show it 33 ft higher or lower.
    pullFt = firstAt(3490, 8000, "PULL UP");
    CHECK(pullFt > 2295 && pullFt < 2340 && isnan(firstAt(3490, 8000, "TERRAIN")));
    // Then for at least 5 s: levelled off as TERRAIN comes, it is still up 4.5 s on, and gone 2 s after that
    // (its 5 s and the second a terrain caution takes to clear).
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0, in.lookAheadBlind = true;
    uint32_t t = 0;
    for (float h = 2400; !a.text && h > 60; h -= 1600 / 600.f, t += 100) in.laserFt = h, a.update(in, t);
    CHECK(is(a.text, "TERRAIN") && a.level == PanelAlerts::Caution && a.byLaser);
    for (uint32_t end = t + 4500; t < end; t += 100) a.update(in, t);
    CHECK(is(a.text, "TERRAIN"));
    for (uint32_t end = t + 2000; t < end; t += 100) a.update(in, t);
    CHECK(!a.text);
  }
  // Proves ALR-101.
  // "500 FT": said once descending through 500 ft over the runway being landed on, or over the ground
  // elsewhere; armed again only above 700 ft, never said on a climb, and quiet without a 3D fix. The
  // 200 to 10 ft calls have no height good enough for them, so none of them comes from this one.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0;
    uint32_t t = 0;
    int calls = 0;
    const char* was = nullptr;
    auto fly = [&](float from, float to, float fpm, float noise = 0) {
      float step = fpm / 600 * (to < from ? -1 : 1);  // Every 100 ms.
      int n = int(fabsf(to - from) / fabsf(step)) + 1;
      for (int i = 0; i <= n; i++, t += 100) {
        in.fieldHeight = from + step * fminf(i, fabsf(to - from) / fabsf(step)) + noise * float((i * 7919) % 11 - 5) / 5;
        a.update(in, t);
        CHECK(!a.text || is(a.text, "500 FT"));
        if (a.text && a.text != was) {
          calls++;
          CHECK(a.level == PanelAlerts::Advisory);
        }
        was = a.text;
      }
    };
    fly(1500, 0, 700);  // A final: one call, and none at 200, 100 or 50.
    CHECK(calls == 1);
    fly(0, 1500, 700);  // The climb-out: none.
    CHECK(calls == 1);
    fly(1500, 400, 700);  // A go-around at 400 ft.
    CHECK(calls == 2);
    fly(400, 650, 500);  // Climbing back to 650 ft does not arm it,
    fly(650, 450, 500);
    CHECK(calls == 2);
    fly(450, 900, 500);  // and above 700 ft does.
    fly(900, 450, 500);
    CHECK(calls == 3);
    // A low pass over terrain: GPS height wandering 40 ft either side of 500 for a minute says it once.
    fly(800, 500, 500);
    CHECK(calls == 4);
    fly(500, 500, 500, 40);
    for (int i = 0; i < 600; i++, t += 100) {
      in.fieldHeight = 500 + 40 * sinf(i * .3f) + 15 * float((i * 7919) % 11 - 5) / 5;
      a.update(in, t);
      if (a.text && a.text != was) calls++;
      was = a.text;
    }
    CHECK(calls == 4);
    // Climbing out over rising ground: passed in the climb, not said, and not said later either.
    fly(500, 900, 500);
    in.sinkFpm = -700;
    fly(900, 450, 300);
    in.sinkFpm = 0;
    fly(450, 420, 300);
    CHECK(calls == 4);
    // Level over rising ground, it is.
    fly(420, 900, 500);
    fly(900, 450, 300);
    CHECK(calls == 5);
    in.sinkFpm = NAN;
    // No 3D fix: no height, no call.
    fly(500, 900, 500);
    in.fieldHeight = NAN;
    for (int i = 0; i < 100; i++, t += 100) {
      a.update(in, t);
      CHECK(!a.text);
    }
    // The height changing what it is over, level: from 1,000 ft over a runway 5 NM back to 450 ft over a hill
    // under the fix, or to a runway 550 ft higher. Not a descent through 500, so not a call; descending
    // through it over the new ground still is.
    for (float newRef : {NAN, 650.f}) {
      PanelAlerts r;
      AlertInputs over;
      over.roll = over.pitch = 0, over.sinkFpm = 0;
      over.fieldHeight = 1000, over.fieldRefFt = 100;
      r.update(over, 0);
      r.update(over, 100);
      over.fieldHeight = 450, over.fieldRefFt = newRef;
      r.update(over, 200);
      CHECK(!r.text);
      over.fieldHeight = 800, r.update(over, 300);
      over.fieldHeight = 480, r.update(over, 400);
      CHECK(is(r.text, "500 FT"));
    }
    // The 200 fpm itself: passed in a climb of 190 fpm it is said, of 210 fpm not.
    for (float climbFpm : {190.f, 210.f}) {
      PanelAlerts c;
      AlertInputs over;
      over.roll = over.pitch = 0, over.sinkFpm = -climbFpm;
      over.fieldHeight = 800, c.update(over, 0);
      over.fieldHeight = 520, c.update(over, 100);
      over.fieldHeight = 480, c.update(over, 200);
      CHECK(climbFpm < 200 ? is(c.text, "500 FT") : !c.text);
    }
    // Proves ALR-103.
    // Proves part of ALR-148.
    // A fine height alone still calls 200 to 10 ft, were anything ever to feed it.
    PanelAlerts f;
    AlertInputs fine;
    fine.fineHeight = 230;
    f.update(fine, 0);
    fine.fineHeight = 199;
    f.update(fine, 100);
    CHECK(is(f.text, "200 FT"));
  }
  // Mode 3, height lost after take-off, by the altimeter from where the aircraft left the ground.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0;
    uint32_t t = 0;
    int raised = 0;
    bool was = false;
    auto at = [&](AirGround::State state, float altitude, uint32_t ms = 100) {
      in.airGround = state;
      in.altitudeFt = altitude;
      for (uint32_t end = t + ms; t < end; t += 100) {
        a.update(in, t);
        bool now = is(a.text, "DON'T SINK");
        // Proves ALR-052.
        if (now) CHECK(a.level == PanelAlerts::Caution);
        if (now && !was) raised++;
        was = now;
      }
    };
    auto climb = [&](float from, float to, float fpm) {
      float step = fpm / 600 * (to < from ? -1 : 1);
      for (float h = from; step > 0 ? h < to : h > to; h += step) at(AirGround::Airborne, h);
      at(AirGround::Airborne, to);
    };
    in.latitude = 49.2f, in.longitude = -122.7f, in.track = 80;
    // From a field at 5,000 ft: on the ground, then off it at 20 ft.
    at(AirGround::Ground, 5000, 5000);
    climb(5020, 5400, 700);  // To 400 ft,
    CHECK(raised == 0);
    climb(5400, 5360, 300);  // and 40 ft lost: more than the 38.6 ft allowed at 360 ft.
    CHECK(raised == 1 && a.dontSink);
    climb(5360, 5600, 700);  // Climbing again clears it.
    CHECK(raised == 1 && !a.text);
    // Landed; off again. A level-off at 400 ft, with the altimeter wandering 6 ft: none.
    at(AirGround::Ground, 5000, 3000);
    climb(5020, 5400, 700);
    for (int i = 0; i < 600; i++) at(AirGround::Airborne, 5400 + 6 * sinf(i * .2f));
    CHECK(raised == 1);
    climb(5400, 5300, 1000);  // Then sinking from it: the alert comes.
    CHECK(raised == 2);
    // A touch and go arms it again. Low, the line is tighter: 14 ft lost at 86 ft, over the 13.3 allowed.
    // Under 50 ft above the field, nothing.
    at(AirGround::Ground, 5000, 3000);
    climb(5020, 5045, 500);
    climb(5045, 5025, 300);  // 20 ft lost at 25 ft above the field.
    CHECK(raised == 2);
    climb(5025, 5100, 500);
    climb(5100, 5088, 300);
    CHECK(raised == 2);
    climb(5088, 5086, 300);
    CHECK(raised == 3);
    // Above 700 ft it is disarmed for the flight: sinking back below does not raise it.
    climb(5086, 5750, 700);
    climb(5750, 5450, 500);
    CHECK(raised == 3);
    // A new altimeter setting in the climb moves the altimeter, not the aircraft: 0.10 inHg lower at 400 ft
    // reads 93 ft less, which is not height lost.
    at(AirGround::Ground, 5000, 3000);
    climb(5020, 5400, 700);
    in.altimeterSetFt -= 93;
    at(AirGround::Airborne, 5307, 1000);
    CHECK(raised == 3 && a.departing);
    climb(5307, 5265, 300);  // 42 ft lost after the setting, over the 39 allowed at 365 ft: still raised.
    CHECK(raised == 4);
    in.altimeterSetFt = 0;
    climb(5265, 5750, 700);
    // Beyond 5 NM of the field, or 110 degrees off the take-off track (a low circuit), disarmed too.
    at(AirGround::Ground, 5000, 3000);
    climb(5020, 5300, 700);
    in.latitude = 49.2f + 5.2f / 60;
    climb(5300, 5200, 500);
    CHECK(raised == 4);
    in.latitude = 49.2f;
    at(AirGround::Ground, 5000, 3000);
    climb(5020, 5500, 700);
    in.track = 260;
    climb(5500, 5300, 500);
    CHECK(raised == 4);
    in.track = 80;
    // Each figure from both sides, by a take-off to `topFt` over the field and 100 ft lost there: 105 degrees
    // off the track it left on is still the departure and 115 is not, to either side; 4.8 NM from the field
    // and 5.2; 690 ft over it and 710.
    auto sunk = [&](float trackOff, float miles, float topFt) {
      int before = raised;
      at(AirGround::Ground, 5000, 3000);
      climb(5020, 5000 + topFt, 700);
      in.track = 80 + trackOff, in.latitude = 49.2f + miles / 60;
      climb(5000 + topFt, 4900 + topFt, 500);
      in.track = 80, in.latitude = 49.2f;
      return raised - before;
    };
    CHECK(sunk(0, 0, 300) == 1 && sunk(105, 0, 300) == 1 && sunk(115, 0, 300) == 0);
    CHECK(sunk(-105, 0, 300) == 1 && sunk(-115, 0, 300) == 0);
    CHECK(sunk(0, 4.8f, 300) == 1 && sunk(0, 5.2f, 300) == 0);
    CHECK(sunk(0, 0, 690) == 1 && sunk(0, 0, 710) == 0);
    // And on the ground: a landing ends it.
    at(AirGround::Ground, 5000, 3000);
    climb(5020, 5300, 700);
    CHECK(a.departing);
    at(AirGround::Ground, 5000);
    CHECK(!a.departing);
    // Proves part of ALR-149, ALR-184.
    // With the landing said to be here, 100 ft lost after the take-off is not told; ended, it is.
    at(AirGround::Ground, 5000, 3000);
    climb(5020, 5300, 700);
    int before = raised;
    in.glideLanding = true;
    climb(5300, 5200, 500);
    CHECK(raised == before && !a.dontSink);
    in.glideLanding = false;
    at(AirGround::Airborne, 5200, 200);
    CHECK(raised == before + 1 && a.dontSink);
    // A climb-out from a ground that was never seen (the panel started in the air), or from far below
    // (a simulator jump from a crash): not a take-off.
    PanelAlerts b;
    AlertInputs air = in;
    air.airGround = AirGround::Unknown, air.altitudeFt = 3000;
    b.update(air, 0);
    air.airGround = AirGround::Airborne;
    for (int i = 0; i < 50; i++) air.altitudeFt = 3000 + 20 * i, b.update(air, 100 + 100 * i);
    for (int i = 0; i < 50; i++) air.altitudeFt = 4000 - 20 * i, b.update(air, 5100 + 100 * i);
    CHECK(!b.departing && !b.dontSink);
    air.airGround = AirGround::Ground, air.altitudeFt = 100;
    b.update(air, 10000);
    air.airGround = AirGround::Airborne, air.altitudeFt = 750;
    b.update(air, 10100);
    CHECK(!b.departing);
    // Nor from a ground left more than a mile away.
    air.airGround = AirGround::Ground, air.altitudeFt = 100;
    b.update(air, 11000);
    air.airGround = AirGround::Airborne, air.altitudeFt = 130, air.latitude += 2.f / 60;
    b.update(air, 11100);
    CHECK(!b.departing);
    // Without the altimeter, nothing.
    air.airGround = AirGround::Ground;
    b.update(air, 12000);
    air.airGround = AirGround::Airborne, air.altitudeFt = NAN;
    b.update(air, 12100);
    CHECK(!b.departing && !b.dontSink);
  }
  // Mode 3 after a missed approach (TSO-C151c 3.4b), and after a go-around flown without one.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0;
    in.airGround = AirGround::Airborne;
    in.latitude = 47.5f, in.longitude = -122.3f, in.track = 160;
    uint32_t t = 0;
    int raised = 0;
    bool was = false;
    // Altimeter `from` to `to` at `fpm`, with GPS height over the runway at `field` alongside.
    auto fly = [&](float from, float to, float fpm, float field = NAN) {
      float step = fpm / 600 * (to < from ? -1 : 1);
      for (float h = from;; h += step) {
        if (step > 0 ? h > to : h < to) h = to;
        in.altitudeFt = h;
        in.sinkFpm = to < from ? fpm : -fpm;
        in.fieldRefFt = field;
        in.fieldHeight = isfinite(field) ? h - field : NAN;
        a.update(in, t += 100);
        bool now = is(a.text, "DON'T SINK");
        if (now && !was) raised++;
        was = now;
        if (h == to) break;
      }
    };
    // The missed approach of an approach to a runway at 20 ft begins at 300 ft above it, the climb
    // begins, and 40 ft are lost at 360 ft: one DON'T SINK (39 allowed there).
    fly(1200, 320, 700);
    in.missedApproach = true, in.missedFieldFt = 20;
    fly(320, 420, 600);
    CHECK(a.departing && raised == 0);
    fly(420, 380, 300);
    CHECK(raised == 1);
    // Climbing away above 700 ft over the runway ends it; the missed approach goes on, and it is not
    // armed again until another one begins.
    fly(380, 800, 700);
    CHECK(!a.departing && !a.dontSink);
    fly(800, 600, 500);
    CHECK(raised == 1);
    in.missedApproach = false;
    // A missed approach begun above 700 ft over the runway (a high MDA, or long before it): not armed.
    fly(600, 900, 500);
    in.missedApproach = true;
    fly(900, 1000, 500);
    CHECK(!a.departing);
    in.missedApproach = false;
    // A go-around with no approach flown, over a runway at 20 ft by GPS: down to 80 ft over it, then
    // climbing away, then 40 ft lost at 380 ft over it: one DON'T SINK.
    fly(1000, 100, 600, 20);
    CHECK(!a.departing);
    fly(100, 420, 600, 20);
    CHECK(a.departing && near(a.fieldFt, 20, 1));
    fly(420, 380, 300, 20);
    CHECK(raised == 2);
    fly(380, 800, 700, 20);
    // A low pass not below 200 ft over the runway, or a level pass at 150 ft, arms nothing.
    fly(800, 260, 600, 20);
    fly(260, 600, 600, 20);
    CHECK(!a.departing);
    fly(600, 170, 600, 20);
    for (int i = 0; i < 100; i++) fly(170, 170, 0, 20);
    CHECK(!a.departing);
    // Then landing: on the ground, it is not a go-around however the height read in the flare.
    in.airGround = AirGround::Ground;
    fly(170, 25, 300, 20);
    CHECK(!a.departing && raised == 2);
  }
  // Proves ALR-129.
  // Low airspeed from the live pitot. Armed by five seconds at flying speed; quiet in the
  // climb-out and on the approach; raised in flight; cleared by the landing roll.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0;
    in.stallKt = 60;
    uint32_t now = 0;
    auto run = [&](float ias, float altitude, float agl, uint32_t ms) {
      in.ias = ias, in.altitudeFt = altitude, in.aglFt = agl;
      for (uint32_t end = now + ms; now < end; now += 100) a.update(in, now);
    };
    run(40, 600, NAN, 3000);  // Taxi and the take-off roll.
    CHECK(!a.flying && !a.slow);
    run(80, 600, NAN, 4000);
    CHECK(!a.flying);
    run(80, 700, NAN, 2000);
    CHECK(a.flying);
    // Proves ALR-130, SNS-035.
    run(63, 850, NAN, 1000);  // Slow, but less than 300 ft above where flying speed came.
    CHECK(!a.text);
    // Proves ALR-131.
    run(63, 1500, NAN, 200);
    // Proves ALR-055.
    CHECK(is(a.text, "AIRSPEED LOW") && a.level == PanelAlerts::Caution);
    run(66, 1500, NAN, 200);  // Held until seven knots above the stall.
    CHECK(is(a.text, "AIRSPEED LOW"));
    // Proves ALR-131.
    // Proves ALR-163.
    run(68, 1500, NAN, 200);  // Back over the line, but up less than 3 s: held, so it is not said twice.
    CHECK(is(a.text, "AIRSPEED LOW"));
    run(68, 1500, NAN, 3000);
    CHECK(!a.text);
    // Proves ALR-130, SNS-035.
    run(63, 1500, 60, 200);  // The laser sees the runway: the flare is meant to be slow.
    CHECK(!a.text);
    run(63, 1500, 400, 200);
    CHECK(is(a.text, "AIRSPEED LOW"));
    // Proves ALR-130, SNS-035.
    // No laser return: GPS height over the terrain store stands in, and it takes more than 200 ft of it, as
    // the store can be 100 ft out. The 900 ft gained since take-off does not count while there is a height.
    run(80, 1500, NAN, 3200);
    CHECK(!a.text);
    in.height = 150;
    run(63, 1500, NAN, 1000);
    CHECK(!a.text);
    in.height = 250;
    run(63, 1500, NAN, 200);
    CHECK(is(a.text, "AIRSPEED LOW"));
    in.height = NAN;
    // An airspeed dropout in flight does not disarm it: slow again the moment the reading is back, without
    // five more seconds at flying speed or another 300 ft of climb.
    run(80, 1500, NAN, 3200);  // Its least 3 s up, then cleared by the speed.
    run(NAN, 1500, NAN, 2000);
    CHECK(a.flying && !a.text);
    run(63, 1500, NAN, 100);
    CHECK(is(a.text, "AIRSPEED LOW"));
    // Proves ALR-133.
    // A reply or two lost while it is up keeps it up, so it is not raised and said again; two seconds without
    // an airspeed take it down.
    run(NAN, 1500, NAN, 600);
    CHECK(is(a.text, "AIRSPEED LOW"));
    run(63, 1500, NAN, 100);
    run(NAN, 1500, NAN, 2100);
    CHECK(!a.text);
    run(63, 1500, NAN, 100);
    CHECK(is(a.text, "AIRSPEED LOW"));
    // Proves ALR-163.
    run(25, 620, 2, 200);  // Landed.
    CHECK(!a.flying && !a.text);
    run(NAN, 620, NAN, 200);  // Pitot lost: no claim either way.
    CHECK(!a.text);
    // Proves ALR-132.
    // VY 66 kt is flown with take-off flap, 6 kt over the flaps up stall: the alert comes 4 kt under it, not
    // 1 kt, and clears 2 kt above that. Never closer to the stall than 2 kt.
    in.flownKt = 66;
    run(80, 1500, 600, 6000);
    run(64, 1500, 600, 300);
    CHECK(!a.text);
    run(61.5f, 1500, 600, 200);
    CHECK(is(a.text, "AIRSPEED LOW"));
    run(63.5f, 1500, 600, 200);
    CHECK(is(a.text, "AIRSPEED LOW"));
    run(64.5f, 1500, 600, 3000);
    CHECK(!a.text);
    in.flownKt = 90;  // Far above: the 5 kt stands.
    run(64, 1500, 600, 200);
    CHECK(is(a.text, "AIRSPEED LOW"));
    in.flownKt = NAN;
  }
  // Proves part of ALR-027.
  // GLIDEPATH, well below an approach's path (PathCaution in Approach.h decides): a caution, after SINK RATE,
  // DON'T SINK, APPROACHING STALL and AIRSPEED LOW (low and slow on a final, the speed is told first), said
  // once and again every 10 s while it lasts.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0;
    // Proves ALR-057.
    in.belowPath = true;
    a.update(in, 0);
    CHECK(is(a.text, "GLIDEPATH") && a.level == PanelAlerts::Caution);
    in.nearStall = true;
    a.update(in, 100);
    CHECK(is(a.text, "APPROACHING STALL"));
    in.nearStall = false;
    in.stallKt = 60, in.ias = 62, in.altitudeFt = 1500, in.aglFt = 600;  // AIRSPEED LOW: under 1.1 times the stall speed.
    a.flying = true, a.departureFt = 0;
    a.update(in, 150);
    CHECK(is(a.text, "APPROACHING STALL"));  // Below it in the order: up 2 s first (keepUp).
    a.update(in, 2150);
    CHECK(is(a.text, "AIRSPEED LOW"));
    in.stallKt = 0, in.ias = NAN;
    a.update(in, 4180);
    CHECK(is(a.text, "GLIDEPATH"));
    in.height = 900, in.sinkFpm = 2050;  // Inside Mode 1's SINK RATE line at 900 ft (about 1,880), short of PULL UP (2,140).
    a.update(in, 4200);
    a.update(in, 4500);
    CHECK(is(a.text, "SINK RATE"));
    // Proves ALR-015.
    AlertVoice v;
    bool cut = false;
    CHECK(is(v.update("GLIDEPATH", PanelAlerts::Caution, false, 0, cut), "GLIDEPATH"));
    CHECK(!v.update("GLIDEPATH", PanelAlerts::Caution, false, 9000, cut));
    CHECK(is(v.update("GLIDEPATH", PanelAlerts::Caution, false, 10000, cut), "GLIDEPATH"));
  }
  // Proves ALR-141.
  // Low airspeed under load: the stall speed times the square root of the load held for a second. A 60 degree
  // bank (2 g) at 1.2 times the stall speed is AIRSPEED LOW; wings level at that speed, a half-second gust, a
  // load under 1 g or no accelerometer is not.
  {
    PanelAlerts a;
    AlertInputs in;
    in.pitch = 0;
    in.stallKt = 60;
    in.altitudeFt = 3000, in.aglFt = 2000;
    uint32_t now = 0;
    auto run = [&](float ias, float roll, float load, uint32_t ms) {
      in.ias = ias, in.roll = roll, in.loadG = load;
      for (uint32_t end = now + ms; now < end; now += 50) a.update(in, now);
    };
    run(90, 0, 1, 6000);  // Armed.
    CHECK(a.flying && !a.text);
    run(72, 0, 1, 3000);  // 1.2 times the stall, wings level: no alert.
    CHECK(!a.text);
    run(72, 0, 1.8f, 500);  // A gust.
    CHECK(!a.text);
    run(72, 0, 1, 1000);
    run(72, 60, 2, 900);  // Into the turn: the load is not yet held.
    CHECK(is(a.text, "BANK ANGLE"));
    run(72, 60, 2, 1500);
    CHECK(is(a.text, "AIRSPEED LOW") && a.level == PanelAlerts::Caution);
    run(72, 0, 1, 100);  // Rolled out: held its least 3 s, then cleared.
    CHECK(is(a.text, "AIRSPEED LOW"));
    run(72, 0, 1, 3000);
    CHECK(!a.text);
    // Proves ALR-142.
    run(72, 0, .5f, 3000);  // Unloaded: never below the profile's stall speed.
    CHECK(!a.text);
    run(64, 0, .5f, 100);
    CHECK(is(a.text, "AIRSPEED LOW"));
    // Proves ALR-142.
    run(72, 60, NAN, 3000);  // No accelerometer: as without load.
    CHECK(is(a.text, "BANK ANGLE"));
    run(64, 0, NAN, 100);
    CHECK(is(a.text, "AIRSPEED LOW"));
    // Turbulence in a 48 degree turn at 1.5 g, readings between 1.2 and 1.8: held at its low, 1.2, so 69 kt is
    // steadily under 60 times the root of 1.2 plus 5 (70.7), where level it would be over 65.
    run(80, 0, 1, 3000);
    bool flicker = false, was = false;
    for (int i = 0; i < 200; i++) {
      run(69, 48, i % 3 == 0 ? 1.8f : i % 3 == 1 ? 1.2f : 1.5f, 50);
      bool slow = is(a.text, "AIRSPEED LOW");
      if (i > 60 && slow != was) flicker = true;
      was = slow;
    }
    CHECK(was && !flicker);
  }  // A stall flaps up with the stick held back: slow, with the nose held 9 degrees over the path, is STALL
     // after a
  // second; on the path at the same speed it is AIRSPEED LOW alone. Past 60 degrees of bank it is not judged.
  {
    PanelAlerts a;
    AlertInputs in;
    // Proves ALR-137.
    in.roll = 0, in.pitch = 2, in.pathDeg = 0;
    in.stallKt = 66, in.flapsStallKt = 60, in.flownKt = 72;
    in.altitudeFt = 5000, in.aglFt = 4000, in.loadG = 1;
    uint32_t now = 0;
    auto run = [&](float ias, uint32_t ms) {
      in.ias = ias;
      for (uint32_t end = now + ms; now < end; now += 50) a.update(in, now);
    };
    run(90, 6000);
    run(64, 3000);
    CHECK(is(a.text, "AIRSPEED LOW"));
    // Proves part of ALR-115.
    in.pitch = 12, in.pathDeg = 2;
    run(64, 900);
    CHECK(is(a.text, "PITCH HIGH") || is(a.text, "AIRSPEED LOW"));
    run(64, 300);
    CHECK(is(a.text, "STALL") && a.level == PanelAlerts::Warning && a.recovery());
    in.pitch = 8;  // Under 7 degrees over the path: the wing flies again.
    run(64, 100);
    CHECK(is(a.text, "AIRSPEED LOW") && !a.recovery());
    // Proves ALR-137.
    in.roll = 65, in.pitch = 20, in.pathDeg = 0;  // Over the path, but past 60 degrees of bank.
    run(64, 2000);
    CHECK(!is(a.text, "STALL"));
    // Proves ALR-137.
    // The figures, each from both sides. Slow for 3 s on the path, then 1.5 s with the nose and the bank given:
    // whether STALL is told.
    auto stallAt = [](float ias, float pitch, float pathDeg, float roll) {
      PanelAlerts s;
      AlertInputs at;
      at.roll = 0, at.pitch = 2, at.pathDeg = 0, at.stallKt = 66, at.flapsStallKt = 60, at.flownKt = 72;
      at.altitudeFt = 5000, at.aglFt = 4000, at.loadG = 1, at.ias = 90;
      uint32_t t = 0;
      for (; t < 6000; t += 50) s.update(at, t);
      at.ias = ias;
      for (; t < 9000; t += 50) s.update(at, t);
      at.pitch = pitch, at.pathDeg = pathDeg, at.roll = roll;
      for (; t < 10500; t += 50) s.update(at, t);
      return is(s.text, "STALL");
    };
    CHECK(!stallAt(64, 8.5f, 0, 0) && stallAt(64, 9.5f, 0, 0));      // 9 degrees over the path.
    CHECK(!stallAt(64, 12.5f, 4, 0) && stallAt(64, 13.5f, 4, 0));    // Over the path, not the horizon.
    // In the wing's plane: 6 degrees over the path is 8.6 at 46 degrees of bank and 9.3 at 50.
    CHECK(!stallAt(64, 8, 2, 46) && stallAt(64, 8, 2, 50) && stallAt(64, 8, 2, -50));
    CHECK(stallAt(64, 20, 0, 58) && !stallAt(64, 20, 0, 62));        // Not judged past 60 degrees of bank.
    CHECK(!stallAt(70, 14, 2, 0));                                   // Only at AIRSPEED LOW's speed, under 68 kt.
    // The second it is held for is counted through a dip of up to a degree: 9.4 degrees over the path with every
    // third reading 8.4 is told, with every third 7.8 it is not.
    auto dipping = [](float dip) {
      PanelAlerts s;
      AlertInputs at;
      at.roll = 0, at.pitch = 2, at.pathDeg = 0, at.stallKt = 66, at.flapsStallKt = 60, at.flownKt = 72;
      at.altitudeFt = 5000, at.aglFt = 4000, at.loadG = 1, at.ias = 90;
      uint32_t t = 0;
      for (; t < 6000; t += 50) s.update(at, t);
      at.ias = 64;
      for (; t < 9000; t += 50) s.update(at, t);
      for (int i = 0; t < 10500; t += 50, i++) at.pitch = i % 3 == 2 ? dip : 9.4f, s.update(at, t);
      return is(s.text, "STALL");
    };
    CHECK(dipping(8.4f) && !dipping(7.8f));
    // Once told it clears at 7 degrees: 7.5 over the path it stands, 6.5 it goes.
    in.roll = 0, in.pitch = 14, in.pathDeg = 2;
    run(64, 1500);
    CHECK(is(a.text, "STALL"));
    in.pitch = 9.5f;
    run(64, 1000);
    CHECK(is(a.text, "STALL"));
    in.pitch = 8.5f;
    run(64, 100);
    CHECK(!is(a.text, "STALL"));
  }
  // STALL by the speed: under VS0 (60 kt) for the load, held a second, clear of the ground, until 3 kt above.
  {
    // Proves ALR-136.
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0, in.stallKt = 66, in.flapsStallKt = 60;
    in.altitudeFt = 5000, in.aglFt = 4000, in.loadG = 1;
    uint32_t now = 0;
    auto run = [&](float ias, uint32_t ms) {
      in.ias = ias;
      for (uint32_t end = now + ms; now < end; now += 50) a.update(in, now);
    };
    run(90, 6000);
    run(61, 3000);  // A knot over VS0: slow, and not stalled.
    CHECK(is(a.text, "AIRSPEED LOW"));
    run(59, 1000);  // A knot under: not before its second.
    CHECK(is(a.text, "AIRSPEED LOW"));
    run(59, 100);
    CHECK(is(a.text, "STALL") && a.level == PanelAlerts::Warning);
    run(62.5f, 1000);  // Until 3 kt above.
    CHECK(is(a.text, "STALL"));
    run(63.5f, 50);
    CHECK(is(a.text, "AIRSPEED LOW"));
    // Clear of the ground: with the laser showing 90 ft it is not told, with 110 ft it is.
    in.aglFt = 90;
    run(59, 3000);
    CHECK(!a.text);
    in.aglFt = 110;
    run(59, 1100);
    CHECK(is(a.text, "STALL"));
    // For the load: at 2 g VS0 is 84.9 kt. 86 kt is not a stall there, 83 kt is; at 1 g neither is.
    in.aglFt = 4000;
    run(100, 6000);
    in.loadG = 2;
    run(86, 3000);
    CHECK(is(a.text, "AIRSPEED LOW"));
    run(83, 1100);
    CHECK(is(a.text, "STALL"));
    in.loadG = 1;
    run(83, 50);
    CHECK(!is(a.text, "STALL"));
  }
  // With the nose over the path the stall speed is the one for the highest load of the last 3 s: at 90 kt and
  // 2 g (AIRSPEED LOW's line there is 98 kt, VS0 for the load 85) with the nose 10 degrees over the path, STALL
  // stands for 3 s after the load has gone, as a wing that let go leaves it. On the path, the load gone is the
  // stall speed gone, at once.
  for (bool noseUp : {true, false}) {
    // Proves ALR-139.
    PanelAlerts a;
    AlertInputs in;
    in.roll = 0, in.pitch = 2, in.pathDeg = 0, in.stallKt = 66, in.flapsStallKt = 60;
    in.altitudeFt = 5000, in.aglFt = 4000, in.loadG = 1;
    uint32_t now = 0;
    auto run = [&](float ias, uint32_t ms) {
      in.ias = ias;
      for (uint32_t end = now + ms; now < end; now += 50) a.update(in, now);
    };
    run(110, 6000);
    in.loadG = 2;
    run(90, 5000);
    CHECK(is(a.text, "AIRSPEED LOW"));
    if (noseUp) in.pitch = 12, in.pathDeg = 2;
    run(90, 2000);
    CHECK(is(a.text, noseUp ? "STALL" : "AIRSPEED LOW"));
    in.loadG = 1;
    run(90, 2500);
    CHECK(noseUp ? is(a.text, "STALL") : !a.text);
    run(90, 1000);
    CHECK(!a.text);
  }
  // AIRSPEED LOW while the speed is changing. The stall speed is 60 kt and the line 65.
  {
    // The airspeed at which it first shows, falling from 95 kt at `fallKt` a second. With `felt`, an
    // accelerometer along the nose reads the same slowing.
    auto raisedAt = [](float fallKt, float flownKt = NAN, bool felt = false) -> float {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0, in.stallKt = 60, in.flownKt = flownKt, in.altitudeFt = 5000, in.aglFt = 4000;
      in.ias = 95, in.alongMps2 = felt ? 0 : NAN;
      uint32_t t = 0;
      for (; t < 6000; t += 100) a.update(in, t);
      if (felt) in.alongMps2 = -fallKt * .514444f;
      for (float v = 95; v > 55; v -= fallKt / 10, t += 100) {
        in.ias = v;
        a.update(in, t);
        if (is(a.text, "AIRSPEED LOW")) return v;
      }
      return NAN;
    };
    // Proves part of ALR-134.
    // Judged by the speed 1.5 s on: hardly slowing it comes at the line, at a knot a second 1.5 kt before it.
    // By no more than 3 kt: at 4 kt a second it comes at 68 kt, not 71. And never by a speed within 4 kt of
    // VREF: with VREF 68 kt the line is 64, and slowing at 4 kt a second it comes there, not at 67.
    float slowly = raisedAt(.1f), steadily = raisedAt(1), quickly = raisedAt(4), toVref = raisedAt(4, 68);
    CHECK(slowly > 64.9f && slowly < 65.3f && steadily > 66.2f && steadily < 66.6f);
    CHECK(quickly > 67.5f && quickly < 68.05f && toVref > 63.5f && toVref < 64.05f);
    // Proves ALR-086.
    // Proves part of ALR-167.
    // The slowing is the accelerometer's when there is one: felt along the nose, it is told as early.
    steadily = raisedAt(1, NAN, true), quickly = raisedAt(4, NAN, true);
    CHECK(steadily > 66.2f && steadily < 66.8f && quickly > 67.5f && quickly < 68.4f);
    // Gusts are taken out. Half a minute of the airspeed swinging `gustKt` either way about `aboutKt` every
    // `period` seconds, the aircraft's own speed unchanged as the accelerometer feels it: how many updates
    // show `alert`. Without the accelerometer the airspeed is all there is, and the same gusts are told.
    auto told = [](float aboutKt, float gustKt, float period, const char* alert, bool accelerometer) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0, in.stallKt = 60, in.flapsStallKt = 55, in.cautionKt = 130;
      in.altitudeFt = 5000, in.aglFt = 4000, in.alongMps2 = accelerometer ? 0 : NAN;
      uint32_t t = 0;
      in.ias = 90;
      for (; t < 6000; t += 50) a.update(in, t);
      for (; fabsf(in.ias - aboutKt) > .05f; in.ias += in.ias < aboutKt ? .02f : -.02f, t += 50) a.update(in, t);
      in.ias = aboutKt;
      for (uint32_t end = t + 5000; t < end; t += 50) a.update(in, t);
      CHECK(!is(a.text, alert));
      int n = 0;
      for (int i = 0; i < 600; i++, t += 50) {
        in.ias = aboutKt + gustKt * sinf(i * .05f * 6.2832f / period);
        a.update(in, t);
        n += is(a.text, alert);
      }
      return n;
    };
    CHECK(told(68, 3.5f, 2, "AIRSPEED LOW", true) == 0 && told(68, 3.5f, 2, "AIRSPEED LOW", false) > 100);
    CHECK(told(127, 4, 2, "CAUTION SPEED", true) == 0 && told(127, 4, 2, "CAUTION SPEED", false) > 100);
    CHECK(told(57, 3.5f, 4, "STALL", true) == 0 && told(57, 3.5f, 4, "STALL", false) > 50);
    // Never more than 2 kt over the airspeed itself: steady at 68 kt, an airspeed of 62.5 kt is told at once,
    // 2.5 kt under the line, and one of 63.5 kt is not.
    for (float dip : {63.5f, 62.5f}) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0, in.stallKt = 60, in.altitudeFt = 5000, in.aglFt = 4000, in.alongMps2 = 0;
      uint32_t t = 0;
      in.ias = 80;
      for (; t < 6000; t += 50) a.update(in, t);
      in.ias = 68;
      for (; t < 20000; t += 50) a.update(in, t);
      CHECK(!a.text);
      in.ias = dip;
      a.update(in, t);
      a.update(in, t + 50);
      CHECK(dip < 63 ? is(a.text, "AIRSPEED LOW") : !a.text);
    }
    // Proves ALR-135.
    // Still slowing, it does not clear because the load eased. Raised at 1.8 g, where the line is 93.5 kt; at
    // 88 kt the load goes to 1 g, where the line is 71. With the speed still falling 2 kt a second it stays for
    // the 3 s the 1.8 g counts, and goes after; with the speed no longer falling it goes within 1.5 s.
    for (bool falling : {true, false}) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0, in.stallKt = 66, in.altitudeFt = 5000, in.aglFt = 4000, in.loadG = 1;
      uint32_t t = 0;
      float v = 110;
      auto run = [&](float fallKt, uint32_t ms) {
        for (uint32_t end = t + ms; t < end; t += 100) in.ias = v -= fallKt / 10, a.update(in, t);
      };
      run(0, 6000);
      in.loadG = 1.8f;
      run(2, 11000);
      CHECK(is(a.text, "AIRSPEED LOW") && near(v, 88, .1));
      in.loadG = 1;
      run(falling ? 2 : 0, 1500);
      CHECK(falling ? is(a.text, "AIRSPEED LOW") : !a.text);
      run(falling ? 2 : 0, 1000);
      CHECK(falling ? is(a.text, "AIRSPEED LOW") : !a.text);
      run(falling ? 2 : 0, 1500);
      CHECK(!a.text);
    }
    // Proves ALR-166.
    // Being put right: once the speed is 2 kt over its least since AIRSPEED LOW came up. Up at 62 kt and
    // coming back at a fifth of a knot a second: not at 63.8 kt, and at 64.3 kt.
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0, in.stallKt = 60, in.altitudeFt = 5000, in.aglFt = 4000, in.ias = 90;
    uint32_t t = 0;
    for (; t < 6000; t += 100) a.update(in, t);
    in.ias = 62;
    for (; t < 10000; t += 100) a.update(in, t);
    CHECK(is(a.text, "AIRSPEED LOW") && !a.easing);
    for (; in.ias < 63.8f; in.ias += .02f, t += 100) a.update(in, t);
    CHECK(is(a.text, "AIRSPEED LOW") && !a.easing);
    for (; in.ias < 64.3f; in.ias += .02f, t += 100) a.update(in, t);
    CHECK(is(a.text, "AIRSPEED LOW") && a.easing);
  }
  // The take-off climb: from a lift-off, AIRSPEED LOW is judged by a take-off flap stall halfway between the
  // flaps up stall (66 kt) and VS0 (60 kt): 63 kt. VY is 72 kt.
  {
    // Proves ALR-165.
    // A lift-off to `aboveFt` over the field, `fastMs` at 83 kt (over VY + 10), then slowing gently to `ias`
    // at `load`: what is shown there.
    auto shown = [](float aboveFt, uint32_t fastMs, float ias, float load) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0, in.stallKt = 66, in.flapsStallKt = 60, in.vyKt = in.flownKt = 72;
      uint32_t t = 0;
      auto run = [&](float v, uint32_t ms) {
        in.ias = v;
        for (uint32_t end = t + ms; t < end; t += 100) a.update(in, t);
      };
      in.airGround = AirGround::Ground, in.altitudeFt = 600, in.aglFt = 0, in.loadG = 1;
      run(30, 3000);
      in.airGround = AirGround::Airborne, in.altitudeFt = 600 + aboveFt, in.aglFt = aboveFt;
      run(83, fastMs);
      run(80, 6000);
      in.loadG = load;
      for (float v = 80; v > ias; v -= .03f) run(v, 100);
      run(ias, 3000);
      return a.text;
    };
    // Wings level at the line it had, 4 kt under VY.
    CHECK(!shown(400, 0, 69, 1) && is(shown(400, 0, 67.5f, 1), "AIRSPEED LOW"));
    // Loaded, 3 kt over the stall for the load: at 1.3 g that is 74.8 kt, where flaps up it would be 77.3.
    CHECK(!shown(400, 0, 75.5f, 1.3f) && is(shown(400, 0, 74.5f, 1.3f), "AIRSPEED LOW"));
    // To 1,000 ft over the field: 76 kt at 1.3 g is quiet at 950 ft, and told at 1,050 ft.
    CHECK(!shown(950, 0, 76, 1.3f) && is(shown(1050, 0, 76, 1.3f), "AIRSPEED LOW"));
    // Or 10 s over VY + 10 kt: quiet after 9 s at 83 kt, told after 11 s.
    CHECK(!shown(400, 9000, 76, 1.3f) && is(shown(400, 11000, 76, 1.3f), "AIRSPEED LOW"));
  }
  // Proves ALR-008.
  // PULL UP past 60 degrees of bank: the chevrons point the roll, then up once the wings are inside 60.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = 70, in.pitch = -20, in.height = 900, in.sinkFpm = 4000;
    a.update(in, 0);
    a.update(in, 500);
    CHECK(is(a.text, "PULL UP") && a.cue == PanelAlerts::CueLeft);
    in.roll = -70;
    a.update(in, 600);
    CHECK(is(a.text, "PULL UP") && a.cue == PanelAlerts::CueRight);
    // Proves ALR-117.
    in.roll = 40;
    a.update(in, 700);
    CHECK(is(a.text, "PULL UP") && a.cue == PanelAlerts::CueUp && !a.recovery());
  }
  // PULL UP when the way out is the half turn: the chevrons point the roll into the turn until the bank is
  // within 10 degrees of the escape's 30, then up. The side is the one the warning began with.
  for (int side : {1, -1}) {
    // Proves ALR-010.
    // Proves part of ALR-009.
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0, in.height = 900, in.sinkFpm = 4000;
    in.escapeTurn = int8_t(side), in.escapeBank = 30;
    PanelAlerts::Cue into = side > 0 ? PanelAlerts::CueRight : PanelAlerts::CueLeft;
    a.update(in, 0);
    a.update(in, 500);
    CHECK(is(a.text, "PULL UP") && a.cue == into);
    in.roll = 19 * side;  // Into the turn, not yet within 10 degrees of its bank.
    a.update(in, 600);
    CHECK(a.cue == into);
    in.roll = 21 * side;
    a.update(in, 700);
    CHECK(a.cue == PanelAlerts::CueUp);
    in.roll = -21 * side;  // Banked the other way: still into the turn.
    a.update(in, 800);
    CHECK(a.cue == into);
    in.escapeTurn = int8_t(-side);  // The other side chosen while the warning is up: the chevrons do not swap,
    a.update(in, 900);
    CHECK(is(a.text, "PULL UP") && a.cue == into);
    in.escapeTurn = 0;  // nor go up when no side is given any more.
    a.update(in, 1000);
    CHECK(a.cue == into);
    in.sinkFpm = 0;  // The warning over, the next one takes the side given then.
    a.update(in, 1100);
    CHECK(!a.text);
    in.roll = 0, in.sinkFpm = 4000, in.escapeTurn = int8_t(-side);
    a.update(in, 1200);
    a.update(in, 1500);
    CHECK(is(a.text, "PULL UP") && a.cue != into && a.cue != PanelAlerts::CueUp);
  }

  // Proves ALR-143.
  // Off the altitude the flight director is holding.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0;
    in.holdErrorFt = 190;
    a.update(in, 0);
    CHECK(!a.text);
    // Proves ALR-079.
    in.holdErrorFt = -210;
    a.update(in, 100);
    CHECK(is(a.text, "ALTITUDE") && a.level == PanelAlerts::Caution && a.cue == PanelAlerts::CueUp);
    in.holdErrorFt = 230;
    a.update(in, 150);
    CHECK(is(a.text, "ALTITUDE") && a.cue == PanelAlerts::CueDown);
    in.holdErrorFt = -160;
    a.update(in, 200);
    CHECK(is(a.text, "ALTITUDE"));
    // Proves ALR-018.
    in.holdErrorFt = -140;
    a.update(in, 300);
    CHECK(is(a.text, "ALTITUDE"));  // Back within 150 ft, up its 2 s (keepUp).
    a.update(in, 2000);
    CHECK(is(a.text, "ALTITUDE"));  // It came at 100 ms: 1.9 s on it is still up, 2.1 s on it is gone.
    a.update(in, 2200);
    CHECK(!a.text);
    // Proves ALR-018.
    // Within its 2 s a caution below it does not take its place; a caution above it does, and a warning.
    PanelAlerts k;
    AlertInputs kept;
    kept.roll = 50, kept.pitch = 0;
    k.update(kept, 0);
    CHECK(is(k.text, "BANK ANGLE"));
    kept.roll = 0, kept.gpsLost = true;
    k.update(kept, 100);
    CHECK(is(k.text, "BANK ANGLE"));
    kept.belowPath = true;
    k.update(kept, 200);
    CHECK(is(k.text, "GLIDEPATH"));
    kept.belowPath = false, kept.stall = true;
    k.update(kept, 300);
    CHECK(is(k.text, "STALL"));
    // An advisory stays its 2 s as a caution does, and any new call takes its place.
    PanelAlerts c;
    AlertInputs call;
    call.roll = call.pitch = 0, call.approachCall = "MINIMUMS";
    c.update(call, 0);
    call.approachCall = nullptr;
    c.update(call, 100);
    c.update(call, 1900);
    CHECK(is(c.text, "MINIMUMS") && c.level == PanelAlerts::Advisory);
    c.update(call, 2100);
    CHECK(!c.text);
    call.approachCall = "MINIMUMS";
    c.update(call, 3000);
    call.approachCall = "MISSED APPROACH";
    c.update(call, 3100);
    CHECK(is(c.text, "MISSED APPROACH"));
  }
  // Below a step-down fix's altitude on an approach's final: ALTITUDE, with the chevrons up, once 100 ft below
  // it for 2 s, until back within 50 ft.
  {
    // Proves ALR-145.
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0;
    uint32_t t = 0;
    auto run = [&](float belowFt, uint32_t ms) {
      in.belowStepFt = belowFt;
      for (uint32_t end = t + ms; t < end; t += 100) a.update(in, t);
    };
    run(90, 5000);  // 90 ft below: never.
    CHECK(!a.text);
    run(110, 2000);  // 110 ft below: not before its 2 s.
    CHECK(!a.text);
    run(110, 200);
    CHECK(is(a.text, "ALTITUDE") && a.level == PanelAlerts::Caution && a.cue == PanelAlerts::CueUp);
    run(60, 3000);  // Back to 60 ft below: not yet within 50.
    CHECK(is(a.text, "ALTITUDE") && a.cue == PanelAlerts::CueUp);
    run(40, 100);
    CHECK(!a.text);
    run(110, 1000);  // A second below it and back is not told.
    run(60, 3000);
    CHECK(!a.text);
  }
  // A glide declared: no alert asks for a climb. With the landing said to be here, or the glide's field made,
  // the ground alerts stand down, and the speed, stall and attitude alerts go on.
  {
    // Proves part of ALR-149.
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0;
    uint32_t t = 0;
    auto run = [&](uint32_t ms) {
      for (uint32_t end = t + ms; t < end; t += 100) a.update(in, t);
      return a.text;
    };
    in.warningAheadS = 10;
    CHECK(is(run(500), "PULL UP"));
    in.gliding = true;  // PULL UP from the ground ahead is TERRAIN,
    CHECK(is(run(500), "TERRAIN") && a.level == PanelAlerts::Caution);
    in.warningAheadS = NAN, in.height = 800, in.sinkFpm = 3000;  // and so is the one from the descent rate.
    CHECK(is(run(3000), "TERRAIN"));
    in.gliding = false;
    CHECK(is(run(500), "PULL UP"));
    // Proves part of ALR-149, ALR-184.
    // The landing here: the ground ahead, a tower, the climb-out not clearing and the descent rate all stand,
    // and nothing is told of them.
    in.gliding = true, in.glideLanding = true;
    in.cautionAheadS = 30, in.warningAheadS = 10, in.imminentAheadS = 30, in.obstacleAhead = true;
    CHECK(!run(3000));
    // The attitude, the speed and the stall still are.
    in.stallKt = 66, in.flapsStallKt = 60, in.altitudeFt = 5000, in.aglFt = 800, in.ias = 90;
    CHECK(!run(6000));
    in.roll = 50;
    CHECK(is(run(100), "BANK ANGLE"));
    in.roll = 0, in.ias = 64;
    CHECK(is(run(100), "AIRSPEED LOW"));
    in.ias = 55;
    CHECK(is(run(1200), "STALL"));
    in.ias = 90, in.roll = 70, in.pitch = -25;
    CHECK(is(run(100), "ROLL LEFT"));
    in.roll = in.pitch = 0, in.glideLanding = false, in.gliding = false;  // Ended, the ground is told again.
    CHECK(is(run(500), "PULL UP"));
  }
  // Proves part of ALR-027.
  // The simulator's wing and ground.
  {
    PanelAlerts a;
    AlertInputs in;
    // Proves ALR-028.
    in.roll = 50, in.pitch = -25;
    in.nearStall = true;
    a.update(in, 0);
    CHECK(is(a.text, "ROLL LEFT"));  // An upset outranks the approach to the stall.
    // Proves ALR-032.
    in.stall = true;
    a.update(in, 100);
    CHECK(is(a.text, "STALL") && a.level == PanelAlerts::Warning);
    // Proves ALR-031.
    in.ground = true;
    a.update(in, 200);
    CHECK(is(a.text, "GROUND CONTACT"));
    // Proves ALR-054.
    // Proves part of ALR-148.
    in = AlertInputs();
    in.roll = in.pitch = 0, in.nearStall = true;
    a.update(in, 300);
    CHECK(is(a.text, "APPROACHING STALL") && a.level == PanelAlerts::Caution);
  }
  // The system notices and the calls, each standing by itself for half a minute: its level by name, and said
  // once however long it stays. A caution that lasts as long as its cause is said again every 10 s.
  {
    // Proves ALR-030, ALR-059, ALR-062, ALR-067, ALR-082, ALR-087, ALR-091, ALR-093.
    // Proves ALR-095, ALR-099, ALR-110, ALR-112, ALR-198, ALR-201.
    struct Raised {
      const char* text;
      PanelAlerts::Level level;
      int said;
      void (*raise)(AlertInputs&);
    };
    const Raised each[] = {
        {"GROUND CONTACT", PanelAlerts::Warning, 1, [](AlertInputs& in) { in.ground = true; }},
        {"ATTITUDE FAIL", PanelAlerts::Caution, 1, [](AlertInputs& in) { in.attitudeFail = true; }},
        {"ATT DISAGREE", PanelAlerts::Caution, 1, [](AlertInputs& in) { in.attDisagree = true; }},
        {"POD LOST", PanelAlerts::Caution, 1, [](AlertInputs& in) { in.podLost = true; }},
        {"AIRSPEED FAIL", PanelAlerts::Caution, 1, [](AlertInputs& in) { in.airspeedFail = true; }},
        {"POD BATTERY", PanelAlerts::Caution, 1, [](AlertInputs& in) { in.podBattery = true; }},
        {"ALT DISAGREE", PanelAlerts::Caution, 1, [](AlertInputs& in) { in.altDisagree = true; }},
        {"GPS INTERFERENCE", PanelAlerts::Caution, 1, [](AlertInputs& in) { in.gpsInterference = true; }},
        {"TERRAIN FAIL", PanelAlerts::Caution, 1, [](AlertInputs& in) { in.terrainFailed = true; }},
        {"TERRAIN N/A", PanelAlerts::Caution, 1, [](AlertInputs& in) { in.terrainUnavailable = true; }},
        {"APPROACHING MINIMUMS", PanelAlerts::Advisory, 1,
         [](AlertInputs& in) { in.approachCall = "APPROACHING MINIMUMS"; }},
        {"MISSED APPROACH", PanelAlerts::Advisory, 1, [](AlertInputs& in) { in.approachCall = "MISSED APPROACH"; }},
        {"CHECK ALTIMETER", PanelAlerts::Advisory, 1, [](AlertInputs& in) { in.checkAltimeter = true; }},
        {"TERRAIN AVAILABLE", PanelAlerts::Advisory, 1, [](AlertInputs& in) { in.terrainAvailable = true; }},
        {"GLIDEPATH", PanelAlerts::Caution, 4, [](AlertInputs& in) { in.belowPath = true; }},
    };
    for (const Raised& r : each) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0;
      r.raise(in);
      AlertVoice v;
      bool cut = false;
      int said = 0;
      for (uint32_t t = 0; t <= 30000; t += 100) {
        a.update(in, t);
        CHECK(is(a.text, r.text) && a.level == r.level);
        // The phrase takes a second and a half to say.
        said += v.update(a.text, a.level, t - v.saidAt < 1500 && said, t, cut) != nullptr;
      }
      CHECK(said == r.said);
    }
  }
  // An approach callout: an advisory under any caution, over a height call, said once.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0;
    // Proves ALR-097.
    in.approachCall = "MINIMUMS";
    a.update(in, 0);
    CHECK(is(a.text, "MINIMUMS") && a.level == PanelAlerts::Advisory);
    in.roll = 50;  // A caution comes first.
    a.update(in, 100);
    CHECK(is(a.text, "BANK ANGLE"));
    // Proves ALR-097.
    AlertVoice v;
    bool cut = false;
    CHECK(is(v.update("MINIMUMS", PanelAlerts::Advisory, false, 0, cut), "MINIMUMS"));
    CHECK(!v.update("MINIMUMS", PanelAlerts::Advisory, false, 3000, cut));  // Not repeated.
    // An advisory waits for one playing, so each is heard whole and none twice: "Check altimeter",
    // then "Approaching minimums", and the check back on the strip is not said again.
    AlertVoice w;
    CHECK(is(w.update("CHECK ALTIMETER", PanelAlerts::Advisory, false, 0, cut), "CHECK ALTIMETER"));
    CHECK(!w.update("APPROACHING MINIMUMS", PanelAlerts::Advisory, true, 400, cut) && !cut);
    CHECK(is(w.update("APPROACHING MINIMUMS", PanelAlerts::Advisory, false, 1500, cut),
             "APPROACHING MINIMUMS"));
    CHECK(!w.update("CHECK ALTIMETER", PanelAlerts::Advisory, false, 2900, cut));
    // A caution still cuts an advisory off.
    CHECK(is(w.update("BANK ANGLE", PanelAlerts::Caution, true, 3000, cut), "BANK ANGLE") && cut);
  }
}

// ---- Flight director ------------------------------------------------------------------------
FdInputs level(float heading, float altitude) {
  FdInputs in;
  in.bank = 0, in.pitch = 2, in.heading = heading, in.track = heading, in.tasKt = 110;
  in.altitudeFt = altitude, in.vsFpm = 0;
  return in;
}
void directorLaws() {
  CHECK(FlightDirector::bankLimit(NAN) == 20 && FlightDirector::bankLimit(60) == 12);
  CHECK(FlightDirector::bankLimit(200) == 25 && near(FlightDirector::bankLimit(110), 16.8, .3));

  // Engaging takes the present heading and altitude: no command, nothing to chase.
  FlightDirector fd;
  FdInputs in = level(357.6f, 4530);
  fd.engage(in);
  CHECK(fd.on && fd.lateral == FlightDirector::Heading && fd.vertical == FlightDirector::Altitude);
  CHECK(fd.selectedHeading == 358 && fd.selectedAltitude == 4500);
  fd.adjustHeading(5);
  CHECK(fd.selectedHeading == 3);
  fd.adjustHeading(-10);
  CHECK(fd.selectedHeading == 353);
  fd.adjustAltitude(100);
  CHECK(fd.selectedAltitude == 4600);
  fd.selectedAltitude = 4530;
  fd.adjustAltitude(100);
  CHECK(fd.selectedAltitude == 4600);
  fd.selectedAltitude = 4530;
  fd.adjustAltitude(-100);
  CHECK(fd.selectedAltitude == 4500);
  fd.adjustAltitude(-500);
  CHECK(fd.selectedAltitude == 4000);
  fd.selectedAltitude = 29990;
  fd.adjustAltitude(500);
  CHECK(fd.selectedAltitude == FlightDirector::maxAltitude);
  fd.adjustRate(5000);
  CHECK(fd.selectedRate == FlightDirector::maxRate);
  fd.setRate(30);
  CHECK(fd.selectedRate == FlightDirector::minRate);
  fd.setRate(730);
  CHECK(fd.selectedRate == 750);
  fd.setAltitude(4537);
  CHECK(fd.selectedAltitude == 4500);
  fd.setAltitude(99999);
  CHECK(fd.selectedAltitude == FlightDirector::maxAltitude);

  // Off the tunnel's path on a heading, the bars turn back toward it: 80 degrees a mile, at most 25.
  // Climbing below the path's climb, a little more rate: 1.5 fpm a foot, at most 300.
  fd = FlightDirector();
  in = level(90, 4500);
  fd.engage(in);
  in.holdCrossNm = .1f;
  in.holdTrack = 90;
  fd.update(in, .1f, 1000);
  CHECK(near(fd.headingCorrection, -8, .01) && fd.bankTarget < 0);
  in.holdCrossNm = -1;
  fd.update(in, .1f, 1100);
  CHECK(fd.headingCorrection == FlightDirector::maxHold);
  // Held by the track: drifting 10 degrees right of the path's track with the nose on the heading, the
  // heading steered for is 10 degrees left of it, whatever the heading reads.
  in.holdCrossNm = 0;
  in.track = 100;
  fd.update(in, .1f, 1150);
  CHECK(near(fd.headingCorrection, -10, .01));
  in.heading = 97;  // The compass 7 degrees out: the same track wanted, from where the nose reads.
  fd.update(in, .1f, 1160);
  CHECK(near(fd.selectedHeading + fd.headingCorrection - in.heading, -10, .01));
  in.heading = in.track = 90;
  in.holdCrossNm = NAN;
  fd.update(in, .1f, 1200);
  CHECK(fd.headingCorrection == 0);
  fd.setAltitude(5500);
  in.holdAboveFt = -100;
  fd.update(in, .1f, 1300);
  CHECK(fd.vertical == FlightDirector::VerticalSpeed && near(fd.rateTarget, 650, .01));
  in.holdAboveFt = -1000;
  fd.update(in, .1f, 1400);
  CHECK(near(fd.rateTarget, 800, .01));

  // A new altitude chooses the mode: more than 50 ft away, go there at the rate; closer, hold it.
  fd = FlightDirector();
  in = level(90, 4530);
  fd.engage(in);
  fd.setAltitude(4500);
  fd.update(in, .1f, 1);
  CHECK(fd.vertical == FlightDirector::Altitude && !fd.capturing);
  fd.setAltitude(5000);
  fd.update(in, .1f, 1);
  CHECK(fd.vertical == FlightDirector::VerticalSpeed && fd.capturing && fd.rateTarget == 500);
  fd.setAltitude(3000);
  fd.update(in, .1f, 1);
  CHECK(fd.vertical == FlightDirector::VerticalSpeed && fd.rateTarget == -500);
  fd.levelChange = true;  // FLC without an airspeed flies the rate instead, and says so.
  fd.setAltitude(2000);
  fd.update(in, .1f, 900);
  CHECK(fd.vertical == FlightDirector::VerticalSpeed && fd.verticalFlashing(1000));
  in.iasKt = 110;  // The airspeed back for a second: FLC again, and nothing flashing.
  for (int i = 0; i < 9; i++) fd.update(in, .1f, 1000);
  CHECK(fd.vertical == FlightDirector::VerticalSpeed);
  for (int i = 0; i < 2; i++) fd.update(in, .1f, 1000);
  CHECK(fd.vertical == FlightDirector::LevelChange && !fd.verticalFlashing(1000));
  fd.setAltitude(2500);
  fd.update(in, .1f, 900);
  CHECK(fd.vertical == FlightDirector::LevelChange && fd.speedTarget == 120 && fd.rateTarget == 0);

  // The short way round, through north, at no more than the roll rate, to the bank limit.
  fd = FlightDirector();
  in = level(350, 4500);
  fd.engage(in);
  fd.selectedHeading = 20;
  fd.update(in, .5f, 1);
  CHECK(fd.valid && near(fd.bankTarget, 3, .01));  // Right, six degrees a second.
  for (int i = 0; i < 100; i++) fd.update(in, .1f, 1);
  CHECK(near(fd.bankTarget, FlightDirector::bankLimit(110), .01));
  in.heading = 30;
  for (int i = 0; i < 100; i++) fd.update(in, .1f, 1);
  CHECK(near(fd.bankTarget, -10, .01));  // One degree of bank per degree to go.
  in.heading = 200;  // Exactly opposite: either way, but a full command.
  fd.selectedHeading = 20;
  for (int i = 0; i < 100; i++) fd.update(in, .1f, 1);
  CHECK(near(fabsf(fd.bankTarget), FlightDirector::bankLimit(110), .01));
  // Near a reversal the bars keep the way they already ask: 179 right, then 181, is still right.
  fd = FlightDirector();
  in = level(0, 4500);
  fd.engage(in);
  fd.selectedHeading = 179;
  for (int i = 0; i < 50; i++) fd.update(in, .1f, 1);
  CHECK(fd.bankTarget > 10);
  fd.selectedHeading = 181;
  for (int i = 0; i < 50; i++) fd.update(in, .1f, 1);
  CHECK(near(fd.bankTarget, FlightDirector::bankLimit(110), .01));

  // NAV: right of course turns left; the intercept is never more than 45 degrees.
  fd = FlightDirector();
  in = level(90, 4500);
  in.leg = true, in.desiredTrack = 90, in.crossTrackNm = .25f;
  fd.engage(in);
  CHECK(fd.selectNav(in));
  for (int i = 0; i < 100; i++) fd.update(in, .1f, 1);
  CHECK(near(fd.bankTarget, -15, .01));
  in.crossTrackNm = -3, in.track = 135;  // Three miles left, already on a 45 degree cut.
  for (int i = 0; i < 100; i++) fd.update(in, .1f, 1);
  CHECK(near(fd.bankTarget, 0, .01));
  in.crossTrackNm = 0, in.track = 90;
  for (int i = 0; i < 100; i++) fd.update(in, .1f, 1);
  CHECK(near(fd.bankTarget, 0, .01));

  // Losing a mode's source leaves the basic mode and says so.
  in.leg = false;
  fd.update(in, .1f, 5000);
  CHECK(fd.lateral == FlightDirector::Roll && fd.lateralFlashing(5100) && !fd.lateralFlashing(12000));
  CHECK(!strcmp(fd.lateralName(), "ROL"));
  CHECK(!fd.selectNav(in));
  // The source back: the mode returns with it, after a second and not on a flicker.
  in.leg = true;
  for (int i = 0; i < 5; i++) fd.update(in, .1f, 5100);
  in.leg = false;
  fd.update(in, .1f, 5100);
  in.leg = true;
  for (int i = 0; i < 9; i++) fd.update(in, .1f, 5100);
  CHECK(fd.lateral == FlightDirector::Roll && fd.lateralFlashing(5100));
  for (int i = 0; i < 2; i++) fd.update(in, .1f, 5100);
  CHECK(fd.lateral == FlightDirector::Nav && !fd.lateralFlashing(5100));
  in.leg = false;
  fd.update(in, .1f, 5000);
  CHECK(fd.lateral == FlightDirector::Roll && fd.lateralFlashing(5100));
  CHECK(fd.selectHeading(in, true) && !fd.lateralFlashing(5100));
  in.leg = true;  // The pilot chose heading in between: the leg coming back changes nothing.
  for (int i = 0; i < 30; i++) fd.update(in, .1f, 5200);
  CHECK(fd.lateral == FlightDirector::Heading);
  in.leg = false;
  float heading = in.heading;
  in.heading = NAN;
  fd.update(in, .1f, 6000);
  CHECK(fd.lateral == FlightDirector::Roll && fd.lateralFlashing(6100));
  for (int i = 0; i < 100; i++) fd.update(in, .1f, 6000);
  CHECK(near(fd.bankTarget, 0, .01));  // Wings level.
  in.heading = heading;  // The heading back: heading mode again, on the heading that was selected.
  for (int i = 0; i < 12; i++) fd.update(in, .1f, 6000);
  CHECK(fd.lateral == FlightDirector::Heading && !fd.lateralFlashing(6100));
  in.heading = NAN;
  fd.update(in, .1f, 6000);
  float altitude = in.altitudeFt;
  FlightDirector::Vertical chosen = fd.vertical;
  in.altitudeFt = NAN, in.pitch = 4;
  fd.update(in, .1f, 7000);
  CHECK(fd.vertical == FlightDirector::Pitch && fd.verticalFlashing(7100) && fd.pitchReference == 4);
  CHECK(!fd.selectAltitude(in, true));
  for (int i = 0; i < 100; i++) fd.update(in, .1f, 7000);
  CHECK(near(fd.pitchTarget, 4, .05));
  in.altitudeFt = altitude;  // The altitude back: the mode it had, and the altitude that was selected.
  for (int i = 0; i < 12; i++) fd.update(in, .1f, 7000);
  CHECK(fd.vertical == chosen && chosen != FlightDirector::Pitch && !fd.verticalFlashing(7100));
  in.altitudeFt = NAN;
  fd.update(in, .1f, 7000);
  CHECK(fd.vertical == FlightDirector::Pitch && fd.verticalFlashing(7100));
  in.bank = in.pitch = NAN;  // No attitude: no bars.
  fd.update(in, .1f, 8000);
  CHECK(!fd.valid);

  // Engaged with nothing but an attitude: there is nothing to take a target from, so nothing is set and the
  // bars stay off; no stand-in mode. Given a heading, that axis alone is set.
  fd = FlightDirector();
  FdInputs bare;
  bare.bank = 12, bare.pitch = 3;
  fd.engage(bare);
  CHECK(!fd.lateralSet() && !fd.verticalSet() && !fd.on);
  fd.update(bare, .1f, 1);
  CHECK(!fd.valid);
  bare.heading = 92;
  fd.engage(bare);
  CHECK(fd.lateral == FlightDirector::Heading && fd.selectedHeading == 92 && !fd.verticalSet() && fd.on);
  fd.update(bare, .1f, 2);
  CHECK(fd.valid && fd.pitchTarget == 3);
  fd.disengage();
  fd.update(bare, .1f, 3);
  CHECK(!fd.valid);

  // The pitch command stays inside its limits, whatever is asked (and they inside the pitch alerts', above).
  fd = FlightDirector();
  in = level(90, 1000);
  in.pitch = 14;
  fd.engage(in);
  fd.selectedAltitude = 20000;
  for (int i = 0; i < 200; i++) fd.update(in, .1f, 1);
  CHECK(fd.pitchTarget <= FlightDirector::highestPitch + .001f &&
        fd.pitchTarget > FlightDirector::highestPitch - 1);
  in.pitch = -9;
  fd.selectedAltitude = 0;
  for (int i = 0; i < 200; i++) fd.update(in, .1f, 1);
  CHECK(fd.pitchTarget >= FlightDirector::lowestPitch - .001f &&
        fd.pitchTarget < FlightDirector::lowestPitch + 1);
}

// A pilot following the bars in a simple aircraft: bank and pitch chase the command with a
// one-second lag, the turn follows the bank, the flight path follows the pitch.
struct Flown {
  FlightDirector fd;
  double east = 0, north = 0;  // NM.
  float heading = 90, bank = 0, pitch = 2, path = 0, altitude = 4000, tas = 110;
  float windEast = 0, windNorth = 0;  // Knots, the way the air is moving.
  float track = 90, vs = 0, worstBank = 0;
  float headingError = 0;  // What the heading reads over the truth.
  // On a heading, the tunnel's path along the leg's line (east along north = 0), settling on `holdTrack`.
  bool hold = false;
  float holdTrack = 90;
  // With `energy`, the speed trades with the climb: the power holds `trimKt` level, and a
  // climb costs g sin(path). Cruise climb at 88 kt then gives about 500 fpm, as in a DA40.
  bool energy = false;
  float trimKt = 110;
  float glideKt = NAN;  // The profile's best glide, when the glide is being flown.
  // The ground ahead, as PanelActions.h tells the director: a caution or warning, and the ways out.
  bool groundAhead = false;
  float climbClearFt = NAN, leftClearFt = NAN, rightClearFt = NAN, levelClearFt = NAN, levelNeedFt = NAN;
  bool engineOut = false;
  bool groundWatched = true;
  bool flies = true;  // The pilot follows the bars' bank; without, the wings stay where they are.
  uint32_t now = 1000;
  // The leg runs due east along north = 0. Right of it is south.
  FdInputs inputs() const {
    FdInputs in;
    in.bank = bank, in.pitch = pitch, in.heading = fmodf(heading + headingError + 360, 360), in.track = track, in.tasKt = tas;
    if (hold) in.holdCrossNm = float(-north), in.holdTrack = holdTrack;
    in.altitudeFt = altitude, in.vsFpm = vs, in.iasKt = tas;
    in.glideKt = glideKt;
    in.leg = true, in.desiredTrack = 90, in.crossTrackNm = float(-north);
    in.groundAhead = groundAhead;
    in.climbClearFt = climbClearFt, in.leftClearFt = leftClearFt, in.rightClearFt = rightClearFt;
    in.levelClearFt = levelClearFt, in.levelNeedFt = levelNeedFt;
    in.engineOut = engineOut;
    in.groundWatched = groundWatched;
    in.escapeClimbFpm = climbRateFpm(altitude);
    return in;
  }
  void step(float dt) {
    fd.update(inputs(), dt, now);
    now += uint32_t(dt * 1000);
    auto chase = [&](float& value, float target, float mostPerSecond) {
      float move = (target - value) * dt / 1.0f, most = mostPerSecond * dt;
      value += move > most ? most : move < -most ? -most : move;
    };
    if (flies) chase(bank, fd.bankTarget, 10);
    chase(pitch, fd.pitchTarget, 3);
    worstBank = fmaxf(worstBank, fabsf(bank));
    heading = fmodf(heading + 57.29578f * 9.80665f * tanf(bank * .0174533f) / (tas * .514444f) * dt + 360, 360);
    path += (pitch - 2 - path) * dt / 2.0f;  // Two degrees of incidence in level flight.
    vs = tas * 101.269f * tanf(path * .0174533f);
    altitude += vs * dt / 60;
    if (energy) tas += ((trimKt - tas) * .05f - 19.07f * sinf(path * .0174533f)) * dt;
    float vE = tas * sinf(heading * .0174533f) + windEast, vN = tas * cosf(heading * .0174533f) + windNorth;
    track = fmodf(atan2f(vE, vN) * 57.29578f + 360, 360);
    east += vE * dt / 3600, north += vN * dt / 3600;
  }
};
void directorFlown() {
  // HDG: a 150 degree turn ends on the heading without swinging through it.
  {
    Flown f;
    GuidanceCue cue;
    f.fd.engage(f.inputs());
    cue.step(f.fd, f.inputs(), 0, .05f, f.now);
    CHECK(cue.heading.locked && cue.altitude.locked);  // Engaged where it is: nothing to reach.
    f.fd.selectedHeading = 240;
    float past = 0, turnRate = 0;
    int chimes = 0;
    for (int i = 0; i < 20 * 120; i++) {
      float before = f.heading;
      f.step(.05f);
      turnRate += (remainderf(f.heading - before, 360) / .05f - turnRate) * (.05f / .8f);
      chimes += cue.step(f.fd, f.inputs(), turnRate, .05f, f.now);
      past = fmaxf(past, remainderf(f.heading - 240, 360));
      if (i == 20) CHECK(cue.heading.active && !cue.heading.locked && cue.heading.big);
    }
    CHECK(chimes == 1 && cue.heading.locked && cue.heading.lit == 1 && !strncmp(cue.heading.report, "Clean", 5));
    CHECK(cue.dock.on && cue.dock.amount == 1);
    CHECK(near(f.heading, 240, .5) && past < 2 && fabsf(f.bank) < .5f);
    CHECK(f.worstBank <= FlightDirector::bankLimit(110) + .01f);
    CHECK(near(f.altitude, 4000, 10));  // And ALT held it there.
  }
  // NAV: from a mile and a half left of the leg with a 20 kt crosswind. Intercepts, rolls out
  // on the line holding a crab, and does not weave across it.
  for (int side = -1; side <= 1; side += 2) {
    Flown f;
    f.north = 1.5 * side;
    f.windNorth = -20;
    f.fd.engage(f.inputs());
    CHECK(f.fd.selectNav(f.inputs()));
    float beyond = 0;
    for (int i = 0; i < 20 * 420; i++) {
      f.step(.05f);
      beyond = fmaxf(beyond, float(-f.north * side));  // Distance past the line.
    }
    CHECK(fabs(f.north) < .02 && beyond < .08f);
    CHECK(near(f.track, 90, .5) && fabsf(f.bank) < .5f);
    CHECK(remainderf(f.heading - 90, 360) < -8);  // Nose into the wind from the north.
    CHECK(f.worstBank <= FlightDirector::bankLimit(110) + .01f);
  }
  // HDG in a crosswind, the box followed exactly. The path was drawn along 090 in still air, and then 25 or 30
  // kt blows straight across, from either side, with the compass right or 8 degrees out. Steered by the
  // heading, the bars held the aircraft parallel to the path 1,000 ft or more downwind, the box centred (the
  // wind's 13 to 16 degrees of drift at 80 degrees a mile). By the track: blown at most 400 ft off it by the
  // wind's sudden whole, back within 40 ft in the first minute and on it in five, crabbed into the wind, and
  // no S-turn: the bank reverses at most once past a degree, on the way back.
  for (float kt : {25.f, 30.f})
    for (int side = -1; side <= 1; side += 2)
      for (float error : {0.f, 8.f}) {
        Flown f;
        f.hold = true;
        f.headingError = error;
        f.fd.engage(f.inputs());
        f.windNorth = -kt * side;  // From the north for side 1: the path's left.
        float worst = 0, late = 0, lastSign = 0;
        int reversals = 0;
        for (int i = 0; i < 20 * 300; i++) {
          f.step(.05f);
          worst = fmaxf(worst, float(fabs(f.north)) * 6076);
          if (i < 20 * 60) continue;
          late = fmaxf(late, float(fabs(f.north)) * 6076);
          if (fabsf(f.bank) > 1) {
            float sign = f.bank > 0 ? 1 : -1;
            reversals += lastSign && sign != lastSign;
            lastSign = sign;
          }
        }
        float crab = asinf(kt / 110) * 57.29578f;
        CHECK(late < 40 && fabs(f.north) * 6076 < 5 && worst < 400 && reversals <= 1);
        CHECK(near(remainderf(f.heading - 90, 360), -side * crab, 1) && near(f.track, 90, .5));
        CHECK(f.worstBank <= FlightDirector::bankLimit(110) + .01f);
      }
  // And in gusts: 30 kt across with 6 kt more or less on top, across and along, wandering over 5 s (the
  // turbulence's own scale at this speed) and carrying the aircraft over 3 s, as the simulator's weathervaning
  // does (FlightModel.h); and the GPS track, five times a second, half a degree out at random. Inside the tunnel's
  // walls, 220 ft, after the first minute; and the bars steady enough to follow: from second to second they
  // move under 1.5 degrees of bank, typically (4 pixels of the box), and never faster than their roll rate.
  {
    Flown f;
    f.hold = true;
    f.fd.engage(f.inputs());
    uint32_t seed = 12345;
    auto normal = [&seed] {
      float sum = 0;
      for (int k = 0; k < 4; k++) sum += float((seed = seed * 1664525u + 1013904223u) >> 8) / 16777216.f - .5f;
      return sum * 1.732f;  // Unit variance.
    };
    float gustE = 0, gustN = 0, late = 0, lastBars = 0, jumpiest = 0, moved = 0, trackRead = 90;
    int seconds = 0;
    for (int i = 0; i < 20 * 400; i++) {
      float keep = expf(-.05f / 5), kick = 6 * sqrtf(1 - keep * keep);
      gustE = gustE * keep + kick * normal();
      gustN = gustN * keep + kick * normal();
      f.windEast += (gustE - f.windEast) * .05f / 3;
      f.windNorth += (-30 + gustN - f.windNorth) * .05f / 3;
      f.track = trackRead;  // What the director is given; step() leaves the truth.
      f.step(.05f);
      if (i % 4 == 3) trackRead = fmodf(f.track + .5f * normal() + 360, 360);  // Read with the receiver's noise.
      if (i < 20 * 60) continue;
      late = fmaxf(late, float(fabs(f.north)) * 6076);
      if (i % 20 == 0) {
        float d = f.fd.bankTarget - lastBars;
        jumpiest = fmaxf(jumpiest, fabsf(d));
        moved += d * d;
        seconds++;
        lastBars = f.fd.bankTarget;
      }
    }
    float rms = sqrtf(moved / seconds);
    printf("HDG held in 30 kt across, gusting: at most %.0f ft off the path; the bars moved %.1f deg in a second, "
           "%.1f at most\n", late, rms, jumpiest);
    CHECK(late < 220 && rms < 1.5f && jumpiest <= FlightDirector::rollRate + .01f);
  }
  // NAV holds its leg the same way, in 30 kt across, gusting.
  {
    Flown f;
    f.north = .5;
    f.fd.engage(f.inputs());
    CHECK(f.fd.selectNav(f.inputs()));
    uint32_t seed = 777;
    auto normal = [&seed] {
      float sum = 0;
      for (int k = 0; k < 4; k++) sum += float((seed = seed * 1664525u + 1013904223u) >> 8) / 16777216.f - .5f;
      return sum * 1.732f;
    };
    float gustE = 0, gustN = 0, late = 0;
    for (int i = 0; i < 20 * 400; i++) {
      float keep = expf(-.05f / 5), kick = 6 * sqrtf(1 - keep * keep);
      gustE = gustE * keep + kick * normal();
      gustN = gustN * keep + kick * normal();
      f.windEast = gustE;
      f.windNorth = 30 + gustN;
      f.step(.05f);
      if (i >= 20 * 120) late = fmaxf(late, float(fabs(f.north)) * 6076);
    }
    printf("NAV held in 30 kt across, gusting: at most %.0f ft off the leg\n", late);
    CHECK(late < 220);
  }
  // ALT: a thousand feet up at 500 fpm, levelling on the altitude.
  {
    Flown f;
    f.fd.engage(f.inputs());
    f.fd.selectedAltitude = 5000;
    float top = 0, fastest = 0;
    for (int i = 0; i < 20 * 240; i++) {
      f.step(.05f);
      top = fmaxf(top, f.altitude);
      fastest = fmaxf(fastest, f.vs);
    }
    CHECK(near(f.altitude, 5000, 10) && top < 5030 && fabsf(f.vs) < 30);
    CHECK(fastest > 450 && fastest < 600);
  }
  // VS: 700 fpm toward a selected altitude arms the capture, which takes over without a step
  // in the command and levels there.
  {
    Flown f;
    f.fd.engage(f.inputs());
    f.fd.setRate(700);
    f.fd.setAltitude(5500);
    f.step(.05f);
    CHECK(f.fd.capturing && f.fd.vertical == FlightDirector::VerticalSpeed && f.fd.rateTarget == 700);
    float top = 0, atCapture = NAN, stepAtCapture = NAN;
    for (int i = 0; i < 20 * 300; i++) {
      bool was = f.fd.vertical == FlightDirector::VerticalSpeed;
      float before = f.fd.pitchTarget;
      f.step(.05f);
      if (was && f.fd.vertical == FlightDirector::Altitude) {
        atCapture = f.altitude;
        stepAtCapture = fabsf(f.fd.pitchTarget - before);
      }
      top = fmaxf(top, f.altitude);
    }
    CHECK(isfinite(atCapture) && near(5500 - atCapture, 140, 15));  // Where 5 fpm per foot asks for 700.
    CHECK(f.fd.vertical == FlightDirector::Altitude && !f.fd.capturing);
    CHECK(near(f.altitude, 5500, 10) && top < 5540);
    CHECK(stepAtCapture < .03f);  // Degrees in the frame the mode changes: the bar does not jump.
  }
  // Down at 500 fpm: the rate is a size, the way comes from the target.
  {
    Flown f;
    f.fd.engage(f.inputs());
    f.fd.setAltitude(3000);
    for (int i = 0; i < 20 * 60; i++) f.step(.05f);
    CHECK(f.fd.vertical == FlightDirector::VerticalSpeed && near(f.vs, -500, 40));
    for (int i = 0; i < 20 * 120; i++) f.step(.05f);
    CHECK(f.fd.vertical == FlightDirector::Altitude && near(f.altitude, 3000, 10) && fabsf(f.vs) < 30);
  }
  // GLD: the engine out at 110 kt in level flight. With no power the aircraft holds 88 kt on a
  // 9.7 to 1 path (the drag of `trimKt` 49 in this model). The bars trade the speed for height
  // first, then hold best glide down the path; the selected altitude is left behind and never
  // captured; and without an airspeed they fall back to holding the attitude, and say so.
  {
    Flown f;
    GuidanceCue cue;
    f.fd.engage(f.inputs());
    cue.step(f.fd, f.inputs(), 0, .05f, f.now);
    f.energy = true;
    f.trimKt = 49;
    f.glideKt = 88;
    CHECK(f.fd.selectGlide(f.inputs()) && !strcmp(f.fd.verticalName(), "GLD"));
    float highest = 0, slowest = 999, fastest = 0;
    int chimes = 0;
    for (int i = 0; i < 20 * 180; i++) {
      f.step(.05f);
      chimes += cue.step(f.fd, f.inputs(), 0, .05f, f.now);
      highest = fmaxf(highest, f.altitude);
      slowest = fminf(slowest, f.tas);
      if (i > 20 * 60) fastest = fmaxf(fastest, f.tas);
      CHECK(f.fd.vertical == FlightDirector::Glide && f.fd.speedTarget == 88 && !f.fd.capturing);
    }
    CHECK(highest > 4000 && highest < 4400);            // The 22 kt in hand became height, not a dive.
    CHECK(slowest > 83 && fastest < 91 && near(f.tas, 88, 1.5));
    CHECK(f.vs < -800 && f.vs > -1050 && f.altitude < 2200);  // About 920 fpm down at 88 kt.
    CHECK(chimes == 0 && !f.fd.verticalFlashing(f.now));
    FdInputs blind = f.inputs();
    blind.iasKt = NAN;
    f.fd.update(blind, .05f, f.now);
    CHECK(f.fd.vertical == FlightDirector::Pitch && f.fd.verticalFlashing(f.now + 100));
    CHECK(!f.fd.selectGlide(blind));
    // The airspeed back for a second: the glide again, without being asked.
    for (int i = 0; i < 19; i++) f.fd.update(f.inputs(), .05f, f.now);
    CHECK(f.fd.vertical == FlightDirector::Pitch);
    for (int i = 0; i < 3; i++) f.fd.update(f.inputs(), .05f, f.now);
    CHECK(f.fd.vertical == FlightDirector::Glide && !f.fd.verticalFlashing(f.now + 100) && f.fd.speedTarget == 88);
  }
  // FLC up: the bars hold the cruise climb speed and the power gives the rate. It captures where
  // the altitude law asks for the rate it was getting, and the card reports a clean capture.
  {
    Flown f;
    GuidanceCue cue;
    f.energy = true;
    f.fd.engage(f.inputs());
    cue.step(f.fd, f.inputs(), 0, .05f, f.now);
    f.fd.levelChange = true;
    f.fd.setAltitude(6000);
    float top = 0, slowest = 999, climbing = 0;
    int chimes = 0;
    for (int i = 0; i < 20 * 420; i++) {
      f.step(.05f);
      chimes += cue.step(f.fd, f.inputs(), 0, .05f, f.now);
      top = fmaxf(top, f.altitude);
      if (i > 20 * 60 && f.fd.vertical == FlightDirector::LevelChange) {
        slowest = fminf(slowest, f.tas);
        climbing = f.vs;
        CHECK(f.fd.speedTarget == 88 && cue.power == GuidanceCue::PowerRight);
      }
    }
    CHECK(slowest > 85 && climbing > 400 && climbing < 650);  // 88 kt held, about 500 fpm.
    CHECK(f.fd.vertical == FlightDirector::Altitude && near(f.altitude, 6000, 15) && top < 6040);
    CHECK(chimes == 1 && !strncmp(cue.altitude.report, "Clean", 5));
  }
  // FLC down with the power back: 120 kt, captured on the way.
  {
    Flown f;
    f.energy = true;
    f.altitude = 6000;
    f.trimKt = 95;
    f.fd.engage(f.inputs());
    f.fd.levelChange = true;
    f.fd.setAltitude(4000);
    float fastest = 0, bottom = 9999;
    for (int i = 0; i < 20 * 400; i++) {
      f.step(.05f);
      bottom = fminf(bottom, f.altitude);
      if (i > 20 * 60 && f.fd.vertical == FlightDirector::LevelChange) fastest = fmaxf(fastest, f.tas);
    }
    CHECK(fastest > 115 && fastest < 124);
    CHECK(f.fd.vertical == FlightDirector::Altitude && near(f.altitude, 4000, 15) && bottom > 3960);
  }
  // FLC up without the power for it: never away from the altitude while there is speed to give,
  // and the card asks for power.
  {
    Flown f;
    GuidanceCue cue;
    f.energy = true;
    f.trimKt = 84;
    f.fd.engage(f.inputs());
    cue.step(f.fd, f.inputs(), 0, .05f, f.now);
    f.fd.levelChange = true;
    f.fd.setAltitude(6000);
    float lowest = 9999;
    for (int i = 0; i < 20 * 120; i++) {
      f.step(.05f);
      cue.step(f.fd, f.inputs(), 0, .05f, f.now);
      lowest = fminf(lowest, f.altitude);
    }
    CHECK(lowest > 3980 && f.fd.vertical == FlightDirector::LevelChange);
    CHECK(cue.power == GuidanceCue::AddPower);
  }

}

// The cues: a capture holds for its dwell before it counts, is lost only past the wider band,
// and a big one is reported with its overshoot and time.
void guidanceCues() {
  CaptureTracker t(CaptureTracker::AltitudeKind);
  t.begin(1000, 1000);
  CHECK(t.active && t.big && !t.locked && t.progress() == 0);
  uint32_t now = 1000;
  float err = 1000;
  int earned = 0;
  // Climb 1,000 ft at 500 fpm, go 40 ft past, settle back.
  for (; err > -40; now += 100, err -= 5.f / 6) earned += t.step(err, false, .1f, now);
  CHECK(t.crossed && !t.locked && earned == 0);
  for (int i = 0; i < 60; i++, now += 100) {
    err += 1;
    earned += t.step(err, fabsf(err) < 10, .1f, now);
  }
  CHECK(earned == 1 && t.locked && !t.active);
  CHECK(!strncmp(t.report, "Overshoot 40 ft", 15) && strstr(t.report, "2:"));
  CHECK(t.reporting(now) && !t.reporting(now + 5001));
  // Inside 70 ft it stays captured; past it, it is lost; back inside and steady, regained, no chime.
  CHECK(!t.step(60, true, .1f, now) && t.locked);
  CHECK(!t.step(75, true, .1f, now) && !t.locked);
  CHECK(!t.step(20, true, .1f, now) && t.locked);
  // A small change is no journey worth a chime.
  t.begin(40, now);
  CHECK(!t.big && t.locked);
  CaptureTracker h(CaptureTracker::HeadingKind);
  h.begin(-30, 1);
  for (uint32_t ms = 1; ms < 30000; ms += 100) h.step(0, true, .1f, ms);
  CHECK(!strncmp(h.report, "Clean", 5));

  // Docking: inside for 0.4 s, then held until the error doubles.
  BarDock d;
  d.step(10, 0, .1f, 100);
  CHECK(!d.on);
  d.step(1, .5f, .1f, 200);
  d.step(1, .5f, .1f, 500);
  CHECK(!d.on);
  d.step(1, .5f, .1f, 700);
  CHECK(d.on && d.at == 700);
  d.step(4, 1.5f, .1f, 800);
  CHECK(d.on);
  d.step(6, 0, .1f, 900);
  CHECK(!d.on);

  // Flying what was set (HeldCue). A target set where the aircraft is: green at once, nothing earned.
  HeldCue held;
  float heads[3] = {0, 0, 0};
  uint32_t ms = 1000;
  auto heldStep = [&](float s, float h, float a, bool wrong = false) {
    heads[HeldCue::Speed] = s, heads[HeldCue::Heading] = h, heads[HeldCue::Altitude] = a;
    ms += 50;
    return held.step(heads, wrong, .05f, ms);
  };
  heldStep(0, 0, 0);
  CHECK(!heldStep(1, 0, 0) && !held.settledAt[HeldCue::Speed] && held.lit[HeldCue::Speed] == 1);
  // The altitude won, its green rising from none: it settles in, and the glow is gone in a second and a half.
  CHECK(!heldStep(1, 0, .15f) && held.settledAt[HeldCue::Altitude] == ms && held.settling(HeldCue::Altitude, ms) > .99f);
  for (int i = 0; i < 6; i++) heldStep(1, 0, fminf(1, .15f + .15f * i));
  CHECK(held.settling(HeldCue::Altitude, ms + 1500) == 0 && !held.together && held.linked == 0);
  // The heading won, the third: the moment. The three link once all are held, and bloom together.
  CHECK(heldStep(1, .15f, 1) && held.moments == 1 && held.momentAt == ms);
  uint32_t moment = ms;
  for (int i = 1; i < 30; i++) heldStep(1, fminf(1, .15f + .15f * i), 1);
  CHECK(held.together && held.linked > .99f);
  CHECK(held.bloom(moment + 150) > .99f && held.bloom(moment + 1000) < .4f && held.bloom(moment + 2600) == 0);
  // Lost and won back a moment later: the reading settles in again, but the three are no moment so soon.
  for (int i = 0; i < 32; i++) heldStep(1, fmaxf(0, 1 - .1f * i), 1);
  CHECK(!held.together && held.linked < .01f);
  CHECK(!heldStep(1, .15f, 1) && held.settledAt[HeldCue::Heading] == ms && held.moments == 1);
  for (int i = 0; i < 10; i++) heldStep(1, 1, 1);
  // Slipping without going wholly ice: no settling, no moment.
  uint32_t settled = held.settledAt[HeldCue::Heading];
  heldStep(1, .6f, 1);
  heldStep(1, .9f, 1);
  CHECK(held.settledAt[HeldCue::Heading] == settled);
  // A frame of missing data, its tracker reset: no settling when it comes straight back.
  heldStep(1, 0, 1);
  heldStep(1, .15f, 1);
  CHECK(held.settledAt[HeldCue::Heading] == settled);
  for (int i = 0; i < 10; i++) heldStep(1, 1, 1);
  // Twenty seconds apart, the three won again: a moment again.
  for (int i = 0; i < 21; i++) heldStep(1, 0, 1);
  ms += HeldCue::apartMs;
  CHECK(heldStep(1, .15f, 1) && held.moments == 2);
  for (int i = 0; i < 10; i++) heldStep(1, 1, 1);
  // Two won within a moment of each other count together: the second is the moment.
  for (int i = 0; i < 21; i++) heldStep(1, 0, 0);
  ms += HeldCue::apartMs;
  CHECK(!heldStep(1, .15f, 0) && heldStep(1, .3f, .15f) && held.moments == 3);
  for (int i = 0; i < 10; i++) heldStep(1, 1, 1);
  // Nothing while anything is wrong: no settling, no moment, the green and the link stepping back.
  for (int i = 0; i < 21; i++) heldStep(1, 0, 1);
  ms += HeldCue::apartMs;
  settled = held.settledAt[HeldCue::Heading];
  CHECK(!heldStep(1, .15f, 1, true) && held.settledAt[HeldCue::Heading] == settled && held.moments == 3);
  for (int i = 0; i < 10; i++) heldStep(1, 1, 1, true);
  CHECK(held.quiet > .99f && held.lit[HeldCue::Speed] < .01f && held.linked < .01f && held.bloom(ms) == 0);

  // The time to a target (TimeToGo). 1,500 ft to climb at 500 fpm: three minutes, in five-second steps.
  TimeToGo time;
  float left = 1500;
  auto climb = [&](float fpm, int frames, bool flown = true) {
    for (int i = 0; i < frames; i++) {
      left -= fpm / 60 * .05f;
      time.step(flown, left, fpm / 60, 100.f / 60, 80.f / 60, .05f);
    }
  };
  climb(500, 1);
  CHECK(time.on && time.shown == 180 && time.presence > 0 && time.presence < .5f);
  climb(500, 10);
  CHECK(time.presence > .99f);
  // A rate that wobbles 40 fpm either way, every few frames, for a minute: the time only ever runs down, and
  // in its steps; never back up, and never two changes within a step's worth of seconds.
  int was = time.shown, changes = 0;
  uint32_t changedAt = 0, frame = 0;
  for (int i = 0; i < 1200; i++, frame++) {
    climb(500 + 40 * sinf(i * .9f) + ((i / 7) % 2 ? 15 : -15), 1);
    CHECK(time.on && time.shown <= was && time.shown % 5 == 0);
    if (time.shown != was) {
      CHECK(!changedAt || frame - changedAt >= 80);  // Four seconds at least between five-second steps.
      changedAt = frame;
      changes++;
    }
    was = time.shown;
  }
  CHECK(changes >= 10 && changes <= 13 && fabsf(time.shown - left / 500 * 60) < 5);
  // Under a minute, whole seconds, each written about a second.
  climb(500, int((left / 500 * 60 - 50) * 20));
  CHECK(time.shown >= 49 && time.shown <= 51);
  was = time.shown;
  climb(500, 20);
  CHECK(time.shown == was - 1);
  // Climbing slower, the time grows to match within a few seconds, without a jump.
  float before = time.seconds;
  climb(250, 1);
  CHECK(time.seconds - before < 2);
  climb(250, 120);
  CHECK(fabsf(time.seconds - left / 250 * 60) < 2);
  // A rate on the edge does not flicker it: under 100 fpm it does not come, from 80 it stays, under it it goes.
  time.reset();
  left = 1000;
  climb(90, 20);
  CHECK(!time.on);
  climb(110, 1);
  CHECK(time.on);
  climb(85, 20);
  CHECK(time.on);
  climb(75, 1);
  CHECK(!time.on);
  // Moving away: none. Nor when not flown (captured, eased onto, something wrong): it fades in a third of a
  // second.
  time.reset();
  left = 1000;
  climb(-500, 20);
  CHECK(!time.on && time.presence == 0);
  climb(500, 20);
  CHECK(time.on && time.presence > .99f);
  climb(500, 1, false);
  CHECK(!time.on && time.presence > .8f);
  climb(500, 6, false);
  CHECK(time.presence == 0);
  // Past half an hour, none: 5,000 ft at 150 fpm. And almost there it lets go, under 2.5 s.
  time.reset();
  left = 5000;
  climb(150, 20);
  CHECK(!time.on);
  time.reset();
  left = 100;
  climb(1000, 1);
  CHECK(time.on && time.shown == 6);
  climb(1000, 59);
  CHECK(time.on && time.shown == 3);
  climb(1000, 12);
  CHECK(!time.on);
  // Nor does it come under four seconds.
  time.reset();
  left = 60;
  climb(1000, 2);
  CHECK(!time.on);
  // A turn: 60 degrees left at standard rate, twenty seconds.
  time.reset();
  time.step(true, -60, -3, .5f, .5f, .05f);
  CHECK(time.on && time.shown == 20);
}

// ---- Targets, each set or not ----------------------------------------------------------------
// No switch: each target is set and cleared on its own. An axis with none asks for nothing; the speed is
// held by FLC when set; Clear unsets one and leaves the others.
void targetChecks() {
  FlightDirector fd;
  FdInputs in = level(90, 4530);
  in.iasKt = 100;
  fd.update(in, .1f, 1000);
  CHECK(!fd.on && !fd.lateralSet() && !fd.verticalSet() && !fd.speedSet() && !fd.valid);
  // A heading alone: the bars turn, and ask nothing of the pitch.
  fd.selectedHeading = 120;
  CHECK(fd.selectHeading(in, false));
  CHECK(fd.on && fd.lateral == FlightDirector::Heading && fd.vertical == FlightDirector::NoVertical);
  for (int i = 0; i < 40; i++) fd.update(in, .05f, 1100 + i * 50);
  CHECK(fd.valid && fd.bankTarget > 10 && fd.pitchTarget == in.pitch);
  // An altitude set with the vertical axis unset sets it, aimed from where the aircraft is: 1,000 ft up is VS.
  fd.setAltitude(5500);
  CHECK(fd.vertical == FlightDirector::Altitude && fd.on);
  fd.update(in, .05f, 3200);
  CHECK(fd.vertical == FlightDirector::VerticalSpeed && fd.rateTarget > 0);
  // FLC with no speed selected holds the profile's climb speed; with one, that speed.
  fd.levelChange = true;
  fd.aim(in.altitudeFt);
  fd.update(in, .05f, 3250);
  CHECK(fd.vertical == FlightDirector::LevelChange && fd.speedTarget == in.climbKt);
  fd.setSpeed(95);
  for (int i = 0; i < 4; i++) fd.update(in, .05f, 3300 + i * 50);
  CHECK(fd.speedSet() && fd.selectedSpeed == 95 && fd.speedTarget == 95);
  // Clear: the speed back to the profile's; the altitude unset, the heading still flown.
  fd.clearSpeed();
  fd.update(in, .05f, 3600);
  CHECK(!fd.speedSet() && fd.speedTarget == in.climbKt);
  fd.clearVertical();
  for (int i = 0; i < 4; i++) fd.update(in, .05f, 3700 + i * 50);
  CHECK(fd.on && fd.vertical == FlightDirector::NoVertical && fd.lateral == FlightDirector::Heading && fd.pitchTarget == in.pitch);
  // A new altitude chosen elsewhere does not set the cleared axis behind the pilot's back.
  fd.selectedAltitude = 7000;
  fd.update(in, .05f, 4000);
  CHECK(fd.vertical == FlightDirector::NoVertical);
  // The last axis cleared: nothing asked, no box.
  fd.clearLateral();
  fd.update(in, .05f, 4100);
  CHECK(!fd.on && !fd.valid);
  // The speed alone is a target too, with no axis set: held within 3 kt for a second, lost past 6.
  GuidanceCue cue;
  fd = FlightDirector();
  fd.setSpeed(110);
  uint32_t now = 10000;
  in.iasKt = 100;
  cue.step(fd, in, 0, .1f, now);
  CHECK(cue.speed.active && !cue.speed.locked && !fd.on);
  for (int i = 0; i < 9; i++) cue.step(fd, in, 0, .1f, now += 100);
  in.iasKt = 108;
  for (int i = 0; i < 9; i++) cue.step(fd, in, 0, .1f, now += 100);
  CHECK(!cue.speed.locked);
  for (int i = 0; i < 4; i++) cue.step(fd, in, 0, .1f, now += 100);
  CHECK(cue.speed.locked);
  in.iasKt = 105;
  cue.step(fd, in, 0, .1f, now += 100);
  CHECK(cue.speed.locked);
  in.iasKt = 103;
  cue.step(fd, in, 0, .1f, now += 100);
  CHECK(!cue.speed.locked);
  // Set where the aircraft is already: held at once, nothing to reach.
  fd.clearSpeed();
  cue.step(fd, in, 0, .1f, now += 100);
  fd.setSpeed(104);
  cue.step(fd, in, 0, .1f, now += 100);
  CHECK(cue.speed.locked && !cue.speed.active);
}

// ---- Legs -----------------------------------------------------------------------------------
Waypoint at(const char* ident, double latitude, double longitude) {
  Waypoint w = coordinateWaypoint(latitude, longitude);
  snprintf(w.ident, sizeof(w.ident), "%s", ident);
  return w;
}
void legChecks() {
  // A leg of about 44 NM running east along 43 N.
  ActiveLeg leg;
  leg.active = true;
  leg.fromLatitude = 43, leg.fromLongitude = -80;
  leg.to = at("EAST", 43, -79);
  DirectLeg whole = directLeg(43, -80, 43, -79);
  CHECK(near(whole.nauticalMiles, 43.9, .1));
  // The great circle bows 0.0011 degrees north of the parallel at its middle. One mile is a
  // sixtieth of a degree of latitude.
  LegGuidance left = guideAlong(leg, 43.0011 + 1 / 60.0, -79.5);
  CHECK(near(left.crossTrackNm, -1, .02) && near(left.alongNm, whole.nauticalMiles / 2, .1));
  CHECK(near(left.desiredTrack, 90, .5));
  LegGuidance right = guideAlong(leg, 43.0011 - 1 / 60.0, -79.5);
  CHECK(near(right.crossTrackNm, 1, .02) && near(right.desiredTrack, 90, .5));
  // The course of a great circle turns along it: about a third of a degree either side here.
  LegGuidance start = guideAlong(leg, 43, -79.99), end = guideAlong(leg, 43, -79.02);
  CHECK(near(start.crossTrackNm, 0, .01) && near(end.crossTrackNm, 0, .01));
  CHECK(start.desiredTrack < 90 && end.desiredTrack > 90 && near(end.desiredTrack - start.desiredTrack, .66, .1));
  LegGuidance past = guideAlong(leg, 43, -78.9);
  CHECK(past.alongNm < -4 && near(past.nm, 4.39, .05) && near(past.bearing, 270, .2));
  CHECK(near(past.desiredTrack, 90.34, .1));  // Still the course the leg arrives on.
  // A leg with no length is the bearing to its waypoint.
  ActiveLeg here = leg;
  here.fromLatitude = 43, here.fromLongitude = -79;
  LegGuidance direct = guideAlong(here, 42.9, -79);
  CHECK(direct.crossTrackNm == 0 && near(direct.desiredTrack, 0, .01) && near(direct.alongNm, 6, .02));

  // Turn anticipation: the radius of the director's standard-rate turn (18.3 degrees of bank at 120 kt)
  // times tan(half the turn), and 1.5 s for the bank to build.
  CHECK(near(turnLeadNm(120, 90), .687, .01) && near(turnLeadNm(120, -90), .687, .01));
  CHECK(near(turnLeadNm(100, 140), 1.50, .02));  // Led in full past 120 degrees.
  CHECK(turnLeadNm(120, 2) == .15f && turnLeadNm(60, 0) == .15f && turnLeadNm(200, 170) == 2);
  CHECK(turnLeadNm(90, 45) < turnLeadNm(140, 45));

  // Sequencing through a plan with a right-angle turn at the second point.
  FlightPlan plan{};
  CHECK(plan.add(at("A", 43, -80)) && plan.add(at("B", 43, -79)) && plan.add(at("C", 44, -79)));
  CHECK(!plan.add(at("C", 44, -79)));  // The same waypoint twice in a row.
  CHECK(near(plan.totalNm(), whole.nauticalMiles + 60.04, .1) && near(plan.legNm(2), 60.04, .05));
  leg.planIndex = 1;
  float lead = turnLeadNm(120, -90);
  LegGuidance before = guideAlong(leg, 43, -79 - (lead + .1) / (60 * cos(43 * .0174533)));
  LegGuidance after = guideAlong(leg, 43, -79 - (lead - .1) / (60 * cos(43 * .0174533)));
  CHECK(!legComplete(leg, before, plan, 120) && legComplete(leg, after, plan, 120));
  CHECK(legComplete(leg, past, plan, 120));  // Flown past without being close: still moves on.
  leg.planIndex = 2;
  leg.to = plan.points[2];
  CHECK(!legComplete(leg, guideAlong(leg, 44, -79), plan, 120));  // The last waypoint stays.
  leg.planIndex = -1;
  CHECK(!legComplete(leg, after, plan, 120));  // A direct-to outside the plan.

  // Editing.
  CHECK(plan.move(2, -1) == 1 && !strcmp(plan.points[1].ident, "C") && !strcmp(plan.points[2].ident, "B"));
  CHECK(plan.move(0, -1) == 0 && plan.move(2, 1) == 2);
  plan.remove(0);
  CHECK(plan.count == 2 && !strcmp(plan.points[0].ident, "C"));
  plan.remove(7);
  CHECK(plan.count == 2);
  // Insert: before the waypoint at its index, the rest moving down; never beside itself, nor past the end.
  CHECK(plan.insert(1, at("D", 43.5, -79.5)) && plan.count == 3 && !strcmp(plan.points[1].ident, "D") &&
        !strcmp(plan.points[2].ident, "B"));
  CHECK(!plan.insert(1, at("C", 44, -79)) && !plan.insert(2, at("D", 43.5, -79.5)) && !plan.insert(4, at("E", 1, 1)));
  CHECK(plan.insert(3, at("E", 45, -79)) && plan.count == 4 && !strcmp(plan.points[3].ident, "E"));
  // Reverse: the way home, and back again.
  plan.reverse();
  CHECK(!strcmp(plan.points[0].ident, "E") && !strcmp(plan.points[1].ident, "B") && !strcmp(plan.points[3].ident, "C"));
  plan.reverse();
  CHECK(!strcmp(plan.points[0].ident, "C") && !strcmp(plan.points[3].ident, "E"));
  plan.remove(3);
  plan.remove(1);
  CHECK(plan.count == 2 && !strcmp(plan.points[1].ident, "B"));
  while (plan.count < planCapacity) CHECK(plan.add(at(plan.count & 1 ? "ODD" : "EVEN", 40 + plan.count, -80)));
  CHECK(!plan.add(at("MORE", 10, 10)) && !plan.insert(0, at("MORE", 10, 10)));
  FlightPlan one{};
  one.reverse();
  CHECK(one.count == 0 && one.add(at("A", 43, -80)));
  one.reverse();
  CHECK(one.count == 1 && !strcmp(one.points[0].ident, "A"));

  // What the pilot reads.
  NorthReference north;
  CHECK(north.shown(350) == 350 && !strcmp(north.suffix(), " T"));
  north.magnetic = true, north.variation = -10.4f;  // West, as at Toronto.
  CHECK(near(north.shown(350), .4, .01) && near(north.shown(5), 15.4, .01) && !*north.suffix());
  north.variation = 12;
  CHECK(near(north.shown(5), 353, .01));
  CHECK(near(glideMarginFt(5000, 500, 5, 9.7f), 1368, 1) && glideMarginFt(3000, 500, 5, 9.7f) < 0);
  CHECK(turnTo(10, 350) == 20 && turnTo(350, 10) == -20);
  char text[12];
  formatDuration(text, sizeof(text), 4.85f);
  CHECK(!strcmp(text, "4:51"));
  formatDuration(text, sizeof(text), 72);
  CHECK(!strcmp(text, "1h12"));
  formatDuration(text, sizeof(text), NAN);
  CHECK(!strcmp(text, "--"));
  formatArrival(text, sizeof(text), 23, 50, 0, 20);
  CHECK(!strcmp(text, "00:10"));
}

// ---- GPS ------------------------------------------------------------------------------------
struct Pvt {
  uint32_t epoch = 0;
  double latitude = 0, longitude = 0;
  float knots = 0, track = 0, mslFt = 0;
  uint8_t fixType = 3, flags = 1, valid = 3, satellites = 14, flags3 = 0;
  uint32_t headingAccuracy = 500000;  // 5 degrees.
  uint32_t verticalAccuracyMm = 4000;
};
template <typename T>
void put(std::vector<uint8_t>& frame, unsigned offset, T value) {
  memcpy(frame.data() + 6 + offset, &value, sizeof(value));
}
std::vector<uint8_t> frameOf(const Pvt& p) {
  std::vector<uint8_t> f(6 + 92 + 2, 0);
  f[0] = 0xb5, f[1] = 0x62, f[2] = 1, f[3] = 7, f[4] = 92, f[5] = 0;
  put<uint32_t>(f, 0, p.epoch);
  put<uint16_t>(f, 4, 2026);
  f[6 + 6] = 12, f[6 + 7] = 6, f[6 + 8] = 18, f[6 + 9] = 4, f[6 + 10] = uint8_t(p.epoch / 1000 % 60);
  f[6 + 11] = p.valid, f[6 + 20] = p.fixType, f[6 + 21] = p.flags, f[6 + 23] = p.satellites;
  put<int32_t>(f, 24, int32_t(lround(p.longitude * 1e7)));
  put<int32_t>(f, 28, int32_t(lround(p.latitude * 1e7)));
  put<int32_t>(f, 36, int32_t(lround(p.mslFt / .00328084)));
  put<uint32_t>(f, 40, 2500);  // 2.5 m.
  put<uint32_t>(f, 44, p.verticalAccuracyMm);
  put<int32_t>(f, 60, int32_t(lround(p.knots / 0.0019438445)));
  put<int32_t>(f, 64, int32_t(lround(p.track * 1e5)));
  put<uint32_t>(f, 72, p.headingAccuracy);
  f[6 + 78] = p.flags3;
  uint8_t a = 0, b = 0;
  for (unsigned i = 2; i < 6 + 92; i++) a += f[i], b += a;
  f[98] = a, f[99] = b;
  return f;
}
// Proves SNS-173.
// Each fix against the last and its own velocity (GpsPositionCheck, CabinGps.h).
void gpsPositionChecks() {
  struct Flown {
    GpsPositionCheck check;
    double latitude = 47.5, longitude = -122.3;
    uint32_t epoch = 86400000;
    bool everDoubted = false;
    // One fix, 0.2 s on: moved by the velocity, then `north` metres more that the velocity does not explain.
    void fix(float knots, float track, float north = 0, bool held = false, float accuracy = 1.5f) {
      const double k = 0.017453292519943295;
      double metres = knots * .514444 * .2;
      if (!held) {
        latitude += (metres * cos(track * k) + north) / 111320.0;
        longitude += metres * sin(track * k) / (111320.0 * cos(latitude * k));
      }
      epoch = (epoch + 200) % 604800000;
      check.step(int32_t(lround(latitude * 1e7)), int32_t(lround(longitude * 1e7)), knots, track, epoch, accuracy);
      everDoubted |= check.doubted;
    }
  };
  // Straight at 250 kt for a minute, then a turn at 6 degrees a second, twice a standard turn: never doubted.
  Flown fast;
  for (int i = 0; i < 300; i++) fast.fix(250, 60);
  for (int i = 0; i < 300; i++) fast.fix(250, fmodf(60 + i * 1.2f, 360));
  CHECK(!fast.everDoubted);
  // Across the end of the GPS week.
  Flown week;
  week.epoch = 604800000 - 1000;
  for (int i = 0; i < 20; i++) week.fix(120, 90);
  CHECK(!week.everDoubted);
  // A jump of 300 m: doubted at that fix, as a jump. Used again after 5 s of fixes that agree, and not before.
  Flown jump;
  for (int i = 0; i < 50; i++) jump.fix(100, 0);
  jump.fix(100, 0, 300);
  CHECK(jump.check.doubted && jump.check.jumped);
  for (int i = 0; i < 24; i++) jump.fix(100, 0);
  CHECK(jump.check.doubted);
  jump.fix(100, 0);
  CHECK(!jump.check.doubted);
  // Within the budget: 100 m and twice the receiver's own accuracy. 150 m at 30 m of accuracy is not a jump;
  // at 1.5 m it is.
  Flown poor, good;
  for (int i = 0; i < 10; i++) poor.fix(100, 0, 0, false, 30), good.fix(100, 0);
  poor.fix(100, 0, 150, false, 30);
  good.fix(100, 0, 150);
  CHECK(!poor.check.doubted && good.check.doubted);
  // The first fix after one is found again is the rough one: 90 m of accuracy, then 10 m and 150 m off it.
  // By the worse of the two, not a jump.
  Flown found;
  found.fix(100, 0, 0, false, 90);
  found.fix(100, 0, 150, false, 10);
  CHECK(!found.check.doubted);
  // Eastwards across 180 degrees: the short way round is 10 m, not the whole globe.
  Flown dateline;
  dateline.latitude = 52, dateline.longitude = 179.9995;
  for (int i = 0; i < 40; i++) {
    dateline.fix(100, 90);
    if (dateline.longitude > 180) dateline.longitude -= 360;
  }
  CHECK(dateline.longitude < 0 && !dateline.everDoubted);
  // The same position while the velocity says 100 kt: doubted at the eighth fix, as not moving, and used
  // again 5 s after it moves. A second jump while doubted starts the 5 s again.
  Flown frozen;
  for (int i = 0; i < 10; i++) frozen.fix(100, 0);
  for (int i = 0; i < 7; i++) frozen.fix(100, 0, 0, true);
  CHECK(!frozen.check.doubted);
  frozen.fix(100, 0, 0, true);
  CHECK(frozen.check.doubted && !frozen.check.jumped);
  for (int i = 0; i < 20; i++) frozen.fix(100, 0);
  frozen.fix(100, 0, 300);
  for (int i = 0; i < 24; i++) frozen.fix(100, 0);
  CHECK(frozen.check.doubted);
  frozen.fix(100, 0);
  CHECK(!frozen.check.doubted);
  // Parked, and at a walk: the same position is the truth.
  Flown parked;
  for (int i = 0; i < 300; i++) parked.fix(i < 150 ? 0 : 4, 0, 0, true);
  CHECK(!parked.everDoubted);
  // No fix for 3 s, the aircraft 150 m on: the next fix has nothing to be set against, and is not a jump.
  Flown outage;
  for (int i = 0; i < 10; i++) outage.fix(100, 0);
  outage.check.lost();
  outage.epoch += 3000;
  outage.latitude += 150 / 111320.0;
  outage.fix(100, 0);
  CHECK(!outage.check.doubted);
  // Fixes over a second apart are not compared either (a receiver that skipped some).
  outage.epoch += 1500;
  outage.fix(100, 0, 300);
  CHECK(!outage.check.doubted);
  // The simulator's own move of the aircraft: the two fixes that follow are taken as they come.
  Flown moved;
  for (int i = 0; i < 10; i++) moved.fix(100, 0);
  moved.check.moved();
  moved.fix(100, 0, 5000);
  moved.fix(100, 0, 5000);
  CHECK(!moved.check.doubted);
  moved.fix(100, 0, 5000);
  CHECK(moved.check.doubted);
  // A fix the panel will not use is not a fix: hasFix() says so with the receiver's own flags good.
  CabinGps gps;
  hostMillis = 5000;
  gps.updated = hostMillis, gps.packets = 1, gps.valid = true;
  CHECK(gps.hasFix());
  gps.position.doubted = true;
  CHECK(!gps.hasFix());
}
void gpsChecks() {
  gpsPositionChecks();
  UbxReceiver receiver;
  CabinGps gps;
  auto feed = [&](const std::vector<uint8_t>& bytes) {
    for (uint8_t b : bytes) receiver.receive(b, gps);
  };
  // Ten minutes at 120 kt on a track of 060 from Toronto City, one fix a second, with the
  // receiver's other chatter between frames. What comes out must be the path that went in.
  hostMillis = 5000;
  double latitude = 43.6275, longitude = -79.3962, firstLatitude = latitude, firstLongitude = longitude;
  const std::vector<uint8_t> chatter = {'$', 'G', 'N', 'R', 'M', 'C', ',', 0xb5, 0x11, 0xb5, 0xb5, 0x62, 0x01, 0x03,
                                        0x02, 0x00, 0xaa, 0xbb, 0x00, 0x00, '\r', '\n'};
  Pvt p;
  p.epoch = 86400000;
  for (int second = 0; second < 600; second++) {
    p.latitude = latitude, p.longitude = longitude, p.knots = 120, p.track = 60, p.mslFt = 3500;
    feed(chatter);
    feed(frameOf(p));
    CHECK(gps.packets == uint32_t(second + 1) && gps.hasFix() && gps.hasTrack() && gps.hasAltitude());
    CHECK(near(gps.latitude, latitude, 1e-7) && near(gps.longitude, longitude, 1e-7));
    CHECK(near(gps.knots, 120, .01) && near(gps.track, 60, .001) && near(gps.altitudeFt, 3500, .01));
    latitude += 120.0 / 3600 * cos(60 * .0174533) / 60;
    longitude += 120.0 / 3600 * sin(60 * .0174533) / (60 * cos(latitude * .0174533));
    p.epoch += 1000;
    hostMillis += 1000;
  }
  CHECK(gps.year == 2026 && gps.month == 12 && gps.day == 6 && gps.hour == 18 && gps.minute == 4);
  CHECK(gps.hasTime() && gps.hasDate() && gps.satellites == 14 && near(gps.horizontalAccuracyM, 2.5, .001));
  // The fixes describe the ground covered: 20 NM on 060, as the leg arithmetic sees it.
  DirectLeg flown = directLeg(firstLatitude, firstLongitude, gps.latitude, gps.longitude);
  CHECK(near(flown.nauticalMiles, 599.0 / 30, .05) && near(flown.trueBearing, 60, .3));
  CHECK(!strcmp(gps.status(), "3D FIX"));

  // A damaged frame changes nothing.
  CabinGps kept = gps;
  auto bad = frameOf(p);
  bad[40] ^= 0x10;
  feed(bad);
  CHECK(gps.packets == kept.packets && gps.latitude == kept.latitude);
  // Nor does the same epoch again, or one from before the last.
  p.epoch -= 1000;
  p.latitude = 10;
  feed(frameOf(p));
  p.epoch -= 5000;
  feed(frameOf(p));
  CHECK(gps.packets == kept.packets && gps.latitude == kept.latitude);
  // A frame cut short by the next one's start still lets the next one through.
  p.epoch += 9000;
  p.latitude = latitude;
  auto cut = frameOf(p);
  cut.resize(30);
  feed(cut);
  feed(frameOf(p));
  feed(frameOf(p));  // The first is swallowed as the cut frame's payload; the repeat is read.
  CHECK(gps.packets == kept.packets + 1 && near(gps.latitude, latitude, 1e-7));

  // What the receiver does not vouch for is not used.
  p.epoch += 1000, p.flags = 0;  // gnssFixOK clear.
  feed(frameOf(p));
  CHECK(!gps.hasFix() && !gps.hasTrack() && !strcmp(gps.status(), "NO FIX"));
  p.epoch += 1000, p.flags = 1, p.flags3 = 1;  // Position marked invalid.
  feed(frameOf(p));
  CHECK(!gps.hasFix());
  p.epoch += 1000, p.flags3 = 0, p.fixType = 2;
  feed(frameOf(p));
  CHECK(gps.hasFix() && !gps.hasAltitude() && !strcmp(gps.status(), "2D FIX"));
  // Nor a 3D fix's altitude unless its vertical accuracy estimate is under 150 ft: 149 ft is used, 151 ft not.
  p.epoch += 1000, p.fixType = 3, p.verticalAccuracyMm = 45415;
  feed(frameOf(p));
  CHECK(gps.hasFix() && gps.hasAltitude() && near(gps.verticalAccuracyFt, 149, .1));
  p.epoch += 1000, p.verticalAccuracyMm = 46025;
  feed(frameOf(p));
  CHECK(gps.hasFix() && !gps.hasAltitude() && near(gps.verticalAccuracyFt, 151, .1));
  p.verticalAccuracyMm = 4000;
  p.epoch += 1000, p.fixType = 3, p.knots = 1;  // Standing still: no track to show.
  feed(frameOf(p));
  CHECK(gps.hasFix() && !gps.hasTrack());
  p.epoch += 1000, p.knots = 60, p.headingAccuracy = 4000000;  // Track known to 40 degrees only.
  feed(frameOf(p));
  CHECK(!gps.hasTrack());
  p.epoch += 1000, p.headingAccuracy = 500000, p.valid = 0;  // No clock yet.
  feed(frameOf(p));
  CHECK(gps.hasTrack() && !gps.hasTime() && !gps.hasDate());
  // Silence: the fix is no longer current after two and a half seconds.
  hostMillis += 2400;
  CHECK(gps.hasFix());
  hostMillis += 200;
  CHECK(!gps.hasFix() && !gps.fresh());

  // The link checks the speed search relies on. A real NEO-F10N sentence counts; the same bytes
  // damaged, cut short or read as noise do not.
  NmeaSniffer nmea;
  CabinGps link;
  auto say = [&](const char* text) {
    for (const char* c = text; *c; c++) nmea.receive(uint8_t(*c), link);
  };
  say("$GNGGA,,,,,,0,00,99.99,,,,,,*56\r\n$GNGLL,,,,,,V,N*7A\r\n");
  CHECK(link.sentences == 2);
  say("$GNGGA,,,,,,0,00,99.98,,,,,,*56\r\n$GNGLL,,,,,,V,N*7\r\n$GNG\x86\xf0*00\r\n");
  CHECK(link.sentences == 2);
  // A VALSET the panel builds is a well-formed frame, and the receiver's ACK and NAK are counted.
  const UbxSetting settings[] = {{ubxKey::uart1Baud, 115200}, {ubxKey::measureMs, 200}, {ubxKey::pvtOnUart1, 1}};
  uint8_t frame[64];
  size_t n = ubxValset(frame, sizeof(frame), ubxKey::ram, settings, 3);
  CHECK(n == 6 + 4 + 8 + 6 + 5 + 2 && frame[2] == 6 && frame[3] == 0x8a && frame[4] == n - 8 && frame[7] == 1);
  CHECK(frame[10] == 0x01 && frame[13] == 0x40 && frame[14] == 0x00 && frame[15] == 0xc2 && frame[16] == 0x01);
  UbxReceiver checker;
  for (size_t i = 0; i < n; i++) checker.receive(frame[i], link);
  CHECK(link.frames == 1);
  CHECK(ubxValset(frame, 20, ubxKey::ram, settings, 3) == 0);  // Too small: nothing half-built.
  const uint8_t ack[] = {0xb5, 0x62, 5, 1, 2, 0, 6, 0x8a, 0x98, 0xc1};
  const uint8_t nak[] = {0xb5, 0x62, 5, 0, 2, 0, 6, 0x8a, 0x97, 0xbc};
  for (uint8_t b : ack) checker.receive(b, link);
  for (uint8_t b : nak) checker.receive(b, link);
  CHECK(link.acks == 1 && link.naks == 1 && link.frames == 3);

  // Every epoch is kept for the blackbox, in order, with its own time of week and the receiver's flags:
  // two read in one go (one frame on the panel) are both there.
  CabinGps two;
  UbxReceiver reader;
  Pvt e;
  e.epoch = 442440000, e.latitude = 43.6416, e.longitude = -79.4108, e.knots = 20, e.flags = 1 | 2;
  std::vector<uint8_t> both = frameOf(e);
  e.epoch += 200, e.latitude += 1e-5;
  std::vector<uint8_t> second = frameOf(e);
  both.insert(both.end(), second.begin(), second.end());
  for (uint8_t b : both) reader.receive(b, two);
  const GpsEpoch &first = two.epochs[0], &next = two.epochs[1];
  CHECK(two.kept == 2 && first.timeOfWeek == 442440000 && next.timeOfWeek == 442440200 && first.flags == 3 &&
        next.fixType == 3 && next.valid && next.latitude - first.latitude == 100 &&
        first.receivedUs == next.receivedUs && near(next.speedMs, 20 * .514444, .01) && first.timeKnown);
  // The ring keeps the last eight; the newest is always at kept - 1.
  for (int i = 0; i < 9; i++) {
    e.epoch += 200;
    for (uint8_t b : frameOf(e)) reader.receive(b, two);
  }
  CHECK(two.kept == 11 && two.epochs[(two.kept - 1) % CabinGps::epochCapacity].timeOfWeek == e.epoch);

  // Proves part of SNS-133.
  // The panel's last known position for a receiver that has lost its own: UBX-MGA-INI-POS_LLH, a
  // well-formed frame (the checker counts it), lat and lon in 1e-7 degrees, the accuracy in cm.
  uint8_t aid[28];
  size_t aidLength = ubxInitialPosition(aid, sizeof(aid), 43.6416, -79.4108, 0, ReceiverPlan::aidAccuracyCm);
  int32_t aidLat, aidLon;
  uint32_t aidAccuracy;
  memcpy(&aidLat, aid + 10, 4);
  memcpy(&aidLon, aid + 14, 4);
  memcpy(&aidAccuracy, aid + 22, 4);
  CHECK(aidLength == 28 && aid[2] == 0x13 && aid[3] == 0x40 && aid[4] == 20 && aid[5] == 0 && aid[6] == 1 &&
        aid[7] == 0);
  CHECK(aidLat == 436416000 && aidLon == -794108000 && aidAccuracy == 3000000);
  CabinGps heard;
  UbxReceiver aidChecker;
  for (size_t i = 0; i < aidLength; i++) aidChecker.receive(aid[i], heard);
  CHECK(heard.frames == 1);
  CHECK(ubxInitialPosition(aid, 27, 0, 0, 0, 1) == 0);  // Too small: nothing half-built.
  // It is given when the receiver's first epoch knows its place no better than 50 km and has no fix
  // (4,295 km, the receiver's "unknown", at the start of the road test), and the panel has one.
  CabinGps lost;
  lost.aidKnown = true, lost.aidLatitude = 43.6416, lost.aidLongitude = -79.4108;
  lost.horizontalAccuracyM = 4294967.5f;
  CHECK(ReceiverPlan::wantsAid(lost));
  lost.horizontalAccuracyM = 1440;  // A guess of its own on the way to a fix.
  CHECK(!ReceiverPlan::wantsAid(lost));
  lost.horizontalAccuracyM = 60000, lost.valid = true;
  CHECK(!ReceiverPlan::wantsAid(lost));
  lost.valid = false, lost.aidKnown = false;
  CHECK(!ReceiverPlan::wantsAid(lost));

  // Proves part of SNS-132.
  // The dynamic model: a car's while driving, else the airborne one.
  CabinGps car;
  CHECK(ReceiverPlan::model(car) == ubxKey::airborne2g);
  car.driving = true;
  CHECK(ReceiverPlan::model(car) == ubxKey::automotive);

  // Proves part of SNS-054.
  // WAAS integrity: only in the air, after a fix held 5 s; held through a lost fix until the ground;
  // never on the ground, driving, or with the pilot's setting off.
  ReceiverPlan plan;
  CabinGps air;
  Pvt q;
  q.epoch = 100000;
  UbxReceiver feeder;
  auto fixNow = [&]() {
    q.epoch += 200;
    for (uint8_t b : frameOf(q)) feeder.receive(b, air);
  };
  hostMillis = 900000;
  fixNow();
  CHECK(air.hasFix() && !plan.wantIntegrity(air, millis()));  // On the ground.
  air.airborne = true;
  for (int i = 0; i < 24; i++) {
    hostMillis += 200;
    fixNow();
    CHECK(!plan.wantIntegrity(air, millis()));  // Not yet 5 s of fix in the air.
  }
  hostMillis += 200;
  fixNow();
  CHECK(plan.wantIntegrity(air, millis()));
  hostMillis += 3000;  // The fix gone: still on.
  CHECK(!air.hasFix() && plan.wantIntegrity(air, millis()));
  air.airborne = false;
  CHECK(!plan.wantIntegrity(air, millis()));
  air.airborne = true;
  fixNow();
  CHECK(!plan.wantIntegrity(air, millis()));  // Again only after 5 s.
  hostMillis += 5000;
  fixNow();
  CHECK(plan.wantIntegrity(air, millis()));
  air.driving = true;
  CHECK(!plan.wantIntegrity(air, millis()));
  air.driving = false, air.wantIntegrity = false;
  CHECK(!plan.wantIntegrity(air, millis()));
}

// Any UBX frame, from its class, id and payload.
std::vector<uint8_t> ubxFrame(uint8_t cls, uint8_t id, const std::vector<uint8_t>& payload) {
  std::vector<uint8_t> f = {0xb5, 0x62, cls, id, uint8_t(payload.size()), uint8_t(payload.size() >> 8)};
  f.insert(f.end(), payload.begin(), payload.end());
  uint8_t a = 0, b = 0;
  for (size_t i = 2; i < f.size(); i++) a += f[i], b += a;
  f.push_back(a);
  f.push_back(b);
  return f;
}
// The sky, the signals and the security verdict, as the F10 sends them once a second; and the
// fix's own quality flags.
void skyChecks() {
  UbxReceiver receiver;
  CabinGps gps;
  auto feed = [&](const std::vector<uint8_t>& bytes) {
    for (uint8_t b : bytes) receiver.receive(b, gps);
  };
  hostMillis = 100000;
  // Three GPS satellites and a Galileo one: G5 high in the north-east and used, G12 low in the
  // west and used, G30 heard but not used, E11 used. Then the signals: G5 on L1 and L5, G12 on
  // L1 only, E11 on E1 and E5a, and an L5 signal from G30 that is not in the solution.
  struct Sat {
    uint8_t gnss, sv, cno;
    int8_t elevation;
    int16_t azimuth;
    bool used;
  };
  const Sat sats[] = {{0, 5, 44, 70, 45, true}, {0, 12, 31, 12, 270, true}, {0, 30, 18, 25, 180, false}, {2, 11, 40, 50, 120, true}};
  std::vector<uint8_t> sat(8 + 12 * 4, 0);
  sat[4] = 1, sat[5] = 4;
  for (int i = 0; i < 4; i++) {
    uint8_t* b = sat.data() + 8 + 12 * i;
    b[0] = sats[i].gnss, b[1] = sats[i].sv, b[2] = sats[i].cno, b[3] = uint8_t(sats[i].elevation);
    memcpy(b + 4, &sats[i].azimuth, 2);
    b[8] = sats[i].used ? 0x0f : 0x04;  // Quality 7 and svUsed, or quality 4 only.
  }
  struct Sig {
    uint8_t gnss, sv, sig;
    bool used;
  };
  const Sig sigs[] = {{0, 5, 0, true}, {0, 5, 7, true}, {0, 12, 0, true}, {2, 11, 1, true}, {2, 11, 4, true}, {0, 30, 7, false}};
  std::vector<uint8_t> sig(8 + 16 * 6, 0);
  sig[5] = 6;
  for (int i = 0; i < 6; i++) {
    uint8_t* b = sig.data() + 8 + 16 * i;
    b[0] = sigs[i].gnss, b[1] = sigs[i].sv, b[2] = sigs[i].sig, b[6] = 40, b[7] = 7;
    b[10] = sigs[i].used ? 0x08 : 0;  // prUsed.
  }
  CHECK(!gps.hasSky());
  feed(ubxFrame(1, 0x43, sig));  // Signals first: the sky that follows picks them up.
  feed(ubxFrame(1, 0x35, sat));
  CHECK(gps.hasSky() && gps.skyCount == 4 && gps.inView() == 4 && gps.dualUsed() == 2);
  CHECK(gps.sky[0].dual && !gps.sky[1].dual && !gps.sky[2].dual && !gps.sky[2].used && gps.sky[3].dual);
  CHECK(gps.sky[1].azimuth == 270 && gps.sky[1].elevation == 12 && gps.sky[0].cno == 44);
  // And the other way round: the sky first, then the signals mark it.
  gps.dualCount = 0;
  feed(ubxFrame(1, 0x35, sat));
  CHECK(gps.dualUsed() == 0);
  feed(ubxFrame(1, 0x43, sig));
  CHECK(gps.dualUsed() == 2);
  // A sky whose length disagrees with its count is ignored.
  std::vector<uint8_t> shortSky(sat.begin(), sat.end() - 12);
  feed(ubxFrame(1, 0x35, shortSky));
  CHECK(gps.skyCount == 4);
  hostMillis += 3600;
  CHECK(!gps.hasSky());

  // Security: jamming indicated, then spoofing affirmed; a detector that is off says nothing.
  std::vector<uint8_t> sec(12, 0);
  sec[0] = 1, sec[4] = 1 | (2 << 1), sec[8] = 1 | (1 << 1);
  feed(ubxFrame(0x27, 9, sec));
  CHECK(gps.securityKnown() && gps.jammed() && !gps.spoofed() && gps.jamming == 2 && gps.spoofing == 1);
  sec[4] = 1 | (1 << 1), sec[8] = 1 | (3 << 1);
  feed(ubxFrame(0x27, 9, sec));
  CHECK(!gps.jammed() && gps.spoofed() && gps.spoofing == 3);
  sec[4] = 2 << 1, sec[8] = 3 << 1;  // Both detectors disabled.
  feed(ubxFrame(0x27, 9, sec));
  CHECK(!gps.jammed() && !gps.spoofed() && gps.jamming == 0);
  hostMillis += 3600;
  CHECK(!gps.securityKnown());

  // Proves SNS-163.
  // The interference monitor's settings, asked for before they are sent: a receiver that has them is not told
  // again, which would start its monitor again; one that has others, or does not answer in 2 s, is.
  {
    const uint32_t keys[] = {ubxKey::interferenceMonitor, ubxKey::antenna};
    uint8_t ask[24];
    size_t n = ubxValget(ask, sizeof(ask), keys, 2);
    CHECK(n == 20 && !ubxValget(ask, 19, keys, 2));
    const std::vector<uint8_t> want = ubxFrame(6, 0x8b, {0, 0, 0, 0, 0x0d, 0, 0x41, 0x10, 0x10, 0, 0x41, 0x20});
    CHECK(std::vector<uint8_t>(ask, ask + n) == want);
    auto answer = [&](uint8_t on, uint8_t antenna) {
      gps.monitorSet = 0;
      feed(ubxFrame(6, 0x8b, {1, 0, 0, 0, 0x0d, 0, 0x41, 0x10, on, 0x10, 0, 0x41, 0x20, antenna}));
      return gps.monitorSet;
    };
    CHECK(answer(1, 2) == 1 && answer(0, 2) == -1 && answer(1, 0) == -1);
    gps.monitorSet = 0;
    feed(ubxFrame(6, 0x8b, {1, 0, 0, 0, 0x0d, 0, 0x41, 0x10, 1}));  // Only one of the two: nothing said.
    CHECK(!gps.monitorSet);
    CHECK(!ReceiverPlan::sendMonitor(1, 60000) && ReceiverPlan::sendMonitor(-1, 0));
    CHECK(!ReceiverPlan::sendMonitor(0, 1999) && ReceiverPlan::sendMonitor(0, 2000));
  }

  // The fix's quality: SBAS corrections applied, OSNMA verified, climb, DOP.
  Pvt p;
  p.epoch = 3000000, p.latitude = 43.6, p.longitude = -79.6, p.flags = 1 | 2;
  auto f = frameOf(p);
  int32_t down = -2540;  // 2.54 m/s up: 500 fpm.
  uint16_t dop = 134;
  memcpy(f.data() + 6 + 56, &down, 4);
  memcpy(f.data() + 6 + 76, &dop, 2);
  f[6 + 79] = 0x40;  // nmaFixStatus.
  uint8_t a = 0, b = 0;
  for (unsigned i = 2; i < 6 + 92; i++) a += f[i], b += a;
  f[98] = a, f[99] = b;
  feed(f);
  CHECK(gps.hasFix() && gps.corrected && gps.authenticated && near(gps.climbFpm, 500, 1) && near(gps.pdop, 1.34, .001));

  // Messages longer than the parser keeps are skipped whole, and the next frame still reads.
  std::vector<uint8_t> huge(UbxReceiver::capacity + 40, 0);
  feed(ubxFrame(1, 0x43, huge));
  p.epoch += 1000, p.flags = 1;
  feed(frameOf(p));
  CHECK(gps.hasFix() && !gps.corrected && !gps.authenticated && gps.epoch == p.epoch);

  // Proves part of SNS-169.
  // The panel's request for the receiver's account of its ports is a frame the parser itself takes as
  // checked.
  {
    CabinGps g;
    UbxReceiver r;
    for (uint8_t b : ubxPollComms) r.receive(b, g);
    CHECK(g.frames == 1 && g.badSums == 0);
  }
  // Its answer, UBX-MON-COMMS: the panel's port is UART1 (0x0100), here the second of two. Its output buffer
  // at its fullest and the bytes sent are read from it; a report that says output was dropped is counted.
  auto comms = [](uint32_t txBytes, uint8_t peak, bool dropped) {
    std::vector<uint8_t> c(8 + 40 * 2, 0);
    c[1] = 2, c[2] = dropped ? 2 : 0;
    c[8] = 0x00, c[9] = 0x00, c[8 + 9] = 99;  // I2C, its buffer full: not the panel's.
    c[48] = 0x00, c[49] = 0x01;
    memcpy(c.data() + 48 + 4, &txBytes, 4);
    c[48 + 9] = peak;
    return ubxFrame(0x0a, 0x36, c);
  };
  hostMillis = 100000;
  feed(comms(500000, 40, false));
  CHECK(gps.txBytes == 500000 && gps.txPeak == 40 && gps.txDropped == 0 && gps.commsAt == 100000);
  // A frame spoiled on the way is counted, not taken.
  {
    auto spoiled = comms(1, 1, true);
    spoiled[20] ^= 0x10;
    feed(spoiled);
    CHECK(gps.badSums == 1 && gps.txBytes == 500000 && gps.txDropped == 0);
  }
  // The minute's line: quiet over a clean minute, and said for one with output dropped, with the bytes a
  // second the receiver sent and its buffer at its fullest.
  {
    GpsLinkWatch w;
    char line[256] = "";
    gps.badSums = 0;
    uint32_t sent = 500000;
    w.step(gps, hostMillis, line, sizeof(line));
    for (int s = 1; s <= 60; s++) {
      hostMillis += 1000;
      feed(comms(sent += 3000, 50, false));
      CHECK(!w.step(gps, hostMillis, line, sizeof(line)) || s == 60);
    }
    CHECK(!line[0]);
    for (int s = 1; s <= 60; s++) {
      hostMillis += 1000;
      feed(comms(sent += 11520, s > 30 ? 100 : 90, s > 30));
      bool said = w.step(gps, hostMillis, line, sizeof(line));
      CHECK(said == (s == 60));
    }
    printf("%s\n", line);
    CHECK(strstr(line, "sent 11520 bytes a second") && strstr(line, "at most 100 % full") &&
          strstr(line, "dropped in 30 of 60 reports") && strstr(line, "0 frames failed"));
  }
}

// The position keeper: parked, lost on the ground, lost in the air, and what comes back.
void positionChecks() {
  PositionKeeper k;
  uint32_t now = 1000;
  PositionInputs in;
  auto step = [&](uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 200) {
      now += 200;
      k.update(in, now);
    }
  };
  // Proves part of SNS-042.
  // Powered on in a hangar, no fix ever: the remembered position, on the ground.
  in.remembered = true, in.rememberedLatitude = 43.6275, in.rememberedLongitude = -79.3962;
  step(1000);
  CHECK(k.source == PositionSource::Last && k.placed && k.latitude == 43.6275 && !k.flying && !isfinite(k.trackTrue));
  // Proves SNS-048.
  // Nothing remembered either: nowhere.
  PositionKeeper empty;
  PositionInputs none;
  empty.update(none, 2000);
  CHECK(empty.source == PositionSource::None && !empty.placed);

  // A fix: GPS, taxiing at 10 kt; then lost in a hangar. It stays where the fix was.
  in.fix = true, in.latitude = 43.6280, in.longitude = -79.3960, in.accuracyM = 2, in.groundKt = 10, in.trackTrue = 240;
  step(1000);
  CHECK(k.source == PositionSource::Gps && near(k.uncertaintyNm, 2 / 1852., 1e-6) && !k.flying);
  in.fix = false;
  step(5000);
  CHECK(k.source == PositionSource::Last && k.latitude == 43.6280 && k.longitude == -79.3960);

  // Proves SNS-036.
  // Flying: 120 kt true on a heading of 090 with the GPS tracking 080 at 130 kt. That is a wind
  // from about 200 at 24 kt, learned over half a minute.
  in.fix = true, in.groundKt = 130, in.trackTrue = 80, in.tasKt = 120, in.headingTrue = 90;
  step(30000);
  CHECK(k.flying && k.windKnown() && near(k.windKt(), 23.96, .3) && near(k.windFrom(), 199.6, 1));
  // Proves SNS-044.
  // The fix is lost. Ten minutes of dead reckoning on the same heading and airspeed carry the
  // position along the GPS track at the GPS groundspeed: the wind is allowed for.
  double lostLatitude = k.latitude, lostLongitude = k.longitude;
  in.fix = false;
  step(600000);
  CHECK(k.source == PositionSource::DeadReckoning && k.onHeading);
  DirectLeg went = directLeg(lostLatitude, lostLongitude, k.latitude, k.longitude);
  CHECK(near(went.nauticalMiles, 130.0 / 6, .3) && near(went.trueBearing, 80, .5));
  CHECK(near(k.trackTrue, 80, .5) && near(k.groundKt, 130, .5));
  // Proves SNS-045.
  // Uncertainty: the receiver's figure plus 8.8 kt of error for ten minutes.
  CHECK(near(k.uncertaintyNm, 2 / 1852. + 8.8 / 6, .02));
  // Proves SNS-048.
  // Proves SNS-047.
  // Twenty minutes in all, and it gives up: the place stays, nothing is steered by it.
  step(599800);
  CHECK(k.source == PositionSource::DeadReckoning);
  step(400);
  CHECK(k.source == PositionSource::None && k.placed && !isfinite(k.trackTrue));
  step(5000);
  CHECK(k.source == PositionSource::None);  // It stays given up.
  // A fix again: straight back to GPS, and the next loss starts afresh.
  in.fix = true, in.latitude = 44.0, in.longitude = -79.0;
  step(1000);
  CHECK(k.source == PositionSource::Gps && k.latitude == 44.0);

  // Proves SNS-044.
  // Lost with no airspeed (the pod is down): on along the last track at the last groundspeed,
  // with the uncertainty growing faster.
  in.fix = false, in.tasKt = NAN, in.headingTrue = NAN;
  step(60000);
  CHECK(k.source == PositionSource::DeadReckoning && !k.onHeading && k.flying);
  went = directLeg(44.0, -79.0, k.latitude, k.longitude);
  CHECK(near(went.nauticalMiles, 130.0 / 60, .05) && near(went.trueBearing, 80, .5));
  CHECK(near(k.uncertaintyNm, 2 / 1852. + (5 + .25 * 130) / 60, .01));
  // Landed: airspeed below 30 kt. It is on the ground where the reckoning ended.
  in.tasKt = 12;
  step(1000);
  CHECK(k.source == PositionSource::Last && !k.flying);

  // Flying without ever having had a fix or a direction: nowhere to reckon from.
  PositionKeeper blind;
  PositionInputs b;
  b.remembered = true, b.rememberedLatitude = 43.6, b.rememberedLongitude = -79.6, b.tasKt = 90;
  blind.update(b, 1000);
  blind.update(b, 1200);
  CHECK(blind.flying && blind.source == PositionSource::None && blind.placed);
  // Once a heading comes, it reckons from the parked position, without a wind. A long stall in
  // the loop counts as 5 s at most, so the position never jumps.
  b.headingTrue = 0;
  blind.update(b, 1400);
  blind.update(b, 101400);
  CHECK(blind.source == PositionSource::DeadReckoning && near(blind.latitude, 43.6 + 90.0 * 5.2 / 3600 / 60, 1e-6));
  // Proves part of ALR-066, SNS-109.
  // A dive's airflow is its whole velocity less the wind: 60 kt over the ground and 16,000 fpm down is 169 kt
  // through still air, not 109 kt the pitot overreads (IAS DISAGREE doubted a right pitot, and OVERSPEED waited).
  PositionKeeper dive;
  dive.windSeconds = 1000;
  PositionInputs d;
  d.fix = true, d.latitude = 43.6, d.longitude = -79.4, d.groundKt = 60, d.trackTrue = 0, d.climbFpm = -16000;
  d.tasKt = hypotf(60, 16000 / 101.27f), d.headingTrue = 0;
  dive.update(d, 1000);
  dive.update(d, 1200);
  CHECK(fabsf(dive.airspeedGapKt) < 1);
  // Proves SNS-036.
  // The 20 s and the 40 kt of each. After 19 s the wind is not yet known, and after 21 s it is. With the
  // groundspeed or the airspeed at 39 kt none is learned in a minute; with both at 41 kt it is.
  auto learned = [](float groundKt, float tasKt, uint32_t ms) {
    PositionKeeper w;
    PositionInputs f;
    f.fix = true, f.latitude = 43.6, f.longitude = -79.4, f.trackTrue = 80, f.headingTrue = 90;
    f.groundKt = groundKt, f.tasKt = tasKt;
    for (uint32_t t = 1000; t <= 1000 + ms; t += 200) w.update(f, t);
    return w.windKnown();
  };
  CHECK(!learned(130, 120, 19000) && learned(130, 120, 21000));
  CHECK(!learned(39, 60, 60000) && !learned(60, 39, 60000) && learned(41, 41, 60000));
  // Proves part of SNS-109.
  // An airspeed 15 kt out of what GPS and the wind give is not learned as wind, for three minutes. Still air
  // known at 100 kt, then the airspeed reads `lowKt` under it for `ms`. 16 kt low the gap says so, and the
  // wind is still none after 175 s and being learned by 190 s; 14 kt low it is learned from the start.
  auto lowFor = [](float lowKt, uint32_t ms) {
    PositionKeeper w;
    PositionInputs f;
    f.fix = true, f.latitude = 43.6, f.longitude = -79.4, f.trackTrue = 0, f.headingTrue = 0;
    f.groundKt = f.tasKt = 100;
    uint32_t t = 1000;
    for (; t <= 31000; t += 200) w.update(f, t);
    f.tasKt = 100 - lowKt;
    for (uint32_t end = t + ms; t < end; t += 200) w.update(f, t);
    return w;
  };
  CHECK(lowFor(16, 175000).windKt() < .1f && near(lowFor(16, 175000).airspeedGapKt, -16, .2));
  CHECK(lowFor(16, 190000).windKt() > 1 && lowFor(14, 10000).windKt() > 1);
  // The sources' order is part of the USB report (panel.ino).
  CHECK(int(PositionSource::None) == 0 && int(PositionSource::Gps) == 1 && int(PositionSource::Last) == 2 &&
        int(PositionSource::DeadReckoning) == 3);
}

// ---- Glide ----------------------------------------------------------------------------------
// Made-up ground for the glide: flat at `baseFt`, with a wall running east-west `wallNorthM`
// metres north of the start, `wallFt` high and 600 m thick.
struct WallGround {
  float baseFt = 0, wallFt = 0, wallNorthM = 1e9f;
  bool known() const { return true; }
  float start(double, double, float metres) { return metres; }
  float operator()(float north, float) const { return north >= wallNorthM && north < wallNorthM + 600 ? wallFt : baseFt; }
  bool partial() const { return false; }
};
uint16_t airportNamed(const char* ident) {
  for (unsigned i = 0; i < navdata::airportCount; i++)
    if (!strcmp(navdata::airports[i].ident, ident)) return uint16_t(i);
  std::fprintf(stderr, "No aerodrome %s in the database\n", ident);
  std::exit(1);
}
void glideChecks() {
  using namespace glide;
  // Still air, no turn, at best glide and no arrival height: the sum the panel had before.
  Ask a;
  a.want = true;
  a.latitude = 49.2, a.longitude = -122.7;
  a.altitudeFt = 5000;
  a.arriveFt = 0;
  CHECK(near(a.spareFt(0, 5, 500), glideMarginFt(5000, 500, 5, 9.7f), .5));
  CHECK(near(a.spareFt(217, 9, 20), glideMarginFt(5000, 20, 9, 9.7f), .5));
  CHECK(near(a.lossPerNm(123), 6076.12 / 9.7, .01) && a.groundFactor(300) == 1);
  // The arrival height comes off, all of it from 2 NM out and in proportion closer in.
  a.arriveFt = 1000;
  CHECK(near(a.spareFt(0, 5, 500), glideMarginFt(5000, 500, 5, 9.7f) - 1000, .5));
  CHECK(near(a.spareFt(0, 1, 500), glideMarginFt(5000, 500, 1, 9.7f) - 500, .5));
  CHECK(arriveFor(0, 1000) == 0 && arriveFor(2, 1000) == 1000 && arriveFor(30, 1000) == 1000);

  // Wind: 20 kt going north. True airspeed at 5,000 ft is about 95 kt.
  float still = a.spareFt(0, 5, 500);
  a.windNorthKt = 20;
  CHECK(near(a.tasKt(), 94.8, .5));
  CHECK(a.spareFt(0, 5, 500) > still + 400);    // A tailwind lengthens,
  CHECK(a.spareFt(180, 5, 500) < still - 600);  // a headwind shortens, and by more,
  CHECK(a.spareFt(90, 5, 500) < still && a.spareFt(90, 5, 500) > still - 120);  // and a crosswind costs a little.
  CHECK(near(a.groundFactor(0), (94.8 + 20) / 94.8, .005) && near(a.groundFactor(180), (94.8 - 20) / 94.8, .005));
  CHECK(near(a.groundKt(180), 74.8, .5));
  // More wind than airspeed: no way is made into it, and none across it.
  a.windNorthKt = 110;
  CHECK(a.groundFactor(180) == 0 && a.groundFactor(90) == 0 && a.spareFt(180, 1, 0) < -50000 && a.groundFactor(0) > 2);
  a.windNorthKt = 0;

  // The turn costs height: nothing straight ahead, about 510 ft a half turn at sea level and
  // more in thinner air, the same either way round.
  a.trackDeg = 0;
  CHECK(near(a.spareFt(0, 5, 500), still, .5));
  float behind = a.spareFt(180, 5, 500), abeam = a.spareFt(90, 5, 500);
  CHECK(near(still - behind, 596, 15) && near(still - abeam, 298, 8) && near(a.spareFt(270, 5, 500), abeam, .5));
  a.altitudeFt = 0;
  CHECK(near(a.turnFt(180), 513, 5) && near(a.turnFt(-180), 513, 5) && a.turnFt(0) == 0);
  a.altitudeFt = 5000;
  // Slower than best glide costs the height to speed up; faster is given nothing.
  a.indicatedKt = 70;
  CHECK(near(still - a.spareFt(0, 5, 500), 146, 8));
  a.indicatedKt = 120;
  CHECK(near(a.spareFt(0, 5, 500), still, .5));
  a.indicatedKt = NAN;
  a.trackDeg = NAN;

  // Over flat ground at 500 ft the area reaches as far as the arrival height allows:
  // (5,000 - 500 - 1,000) x 9.7 ft, 5.59 NM, the same all round.
  WallGround flat;
  flat.baseFt = 500;
  float open = reachAlong(a, flat, 0, .05f);
  CHECK(near(open, 3500 * 9.7 / 6076.12, .06) && near(reachAlong(a, flat, 137, .05f), open, .06));
  // Lower than the arrival height the area does not vanish: close in, less is asked.
  Ask low = a;
  low.altitudeFt = 1100;  // 600 ft over the ground.
  float lowReach = reachAlong(low, flat, 0, .02f);
  CHECK(lowReach > .5f && lowReach < .95f);
  // A ridge blocks. A wall 4,000 ft high 3 NM to the north: the path is at about 3,120 ft
  // there, so the glide ends in front of it, whatever lies beyond. To the south nothing changes.
  WallGround wall = flat;
  wall.wallNorthM = 3 * 1852, wall.wallFt = 4000;
  CHECK(near(reachAlong(a, wall, 0, .05f), 2.95, .08) && near(reachAlong(a, wall, 180, .05f), open, .06));
  // A lower wall that the path clears by more than 300 ft does not: the far side is reached.
  wall.wallFt = 2500;
  CHECK(near(reachAlong(a, wall, 0, .05f), open, .06));
  // The same for a field 5 NM north behind the wall.
  wall.wallFt = 4000;
  Spare over = spareTo(a, &flat, 5 * 1852, 0, 500, .05f), blocked = spareTo(a, &wall, 5 * 1852, 0, 500, .05f);
  CHECK(near(over.ft, still, 1) && !over.ground);
  CHECK(blocked.ground && blocked.ft < -1000 && near(blocked.atNm, 3.2, .25));
  // Cleared, but by less than the arrival leaves: the ridge sets the figure.
  wall.wallFt = 2600;
  Spare tight = spareTo(a, &wall, 5 * 1852, 0, 500, .05f);
  CHECK(tight.ground && tight.ft > 0 && tight.ft < over.ft && near(tight.ft, 5000 - 3.32 * 626.4 - 2600 - 300, 40));
  // With wind the area is longer downwind than upwind.
  a.windNorthKt = 20;
  CHECK(reachAlong(a, flat, 0, .05f) > open + .8f && reachAlong(a, flat, 180, .05f) < open - .8f);
  a.windNorthKt = 0;

  // A sweep over Pitt Meadows: the fields first, then the area a few radials at a time.
  Sweep sweep;
  a.reach = true;
  a.latitude = 49.205, a.longitude = -122.7;
  a.altitudeFt = 3500;
  a.at = 5000;
  flat.baseFt = 0;
  CHECK(!sweep.step(a, flat, 24) && sweep.running && sweep.out.fieldCount == fieldCapacity);
  uint16_t cypk = airportNamed("CYPK");
  CHECK(sweep.out.field[0].airport == cypk && sweep.out.field[0].nm < 1.5f && sweep.out.field[0].spare.ft > 2000);
  for (int i = 1; i < sweep.out.fieldCount; i++) {
    CHECK(sweep.out.field[i].nm >= sweep.out.field[i - 1].nm);
    const navdata::Airport& each = navdata::airports[sweep.out.field[i].airport];
    CHECK(each.runwayHundredsFt >= minRunwayHundredsFt && onLand(each));
  }
  int calls = 1;
  while (!sweep.step(a, flat, 24)) CHECK(++calls < 8);
  CHECK(calls == 4 && sweep.out.valid && sweep.out.reach && sweep.out.terrain && !sweep.running);
  CHECK(near(sweep.out.reachNm[0], 2500 * 9.7 / 6076.12, .1) && near(sweep.out.reachNm[50], sweep.out.reachNm[0], .01));
  // Not again within the second; then again.
  a.at = 5600;
  CHECK(!sweep.step(a, flat, 24) && !sweep.running);
  a.at = 6000;
  CHECK(!sweep.step(a, flat, 24) && sweep.running);
  while (!sweep.step(a, flat, 96)) {
  }
  // Without stored ground: the fields by wind and height alone, and no area.
  Sweep bare;
  NoGround none;
  a.to = true;
  a.toLatitude = 49.3, a.toLongitude = -122.7, a.toElevationFt = 100;
  CHECK(bare.step(a, none, 24) && bare.out.valid && !bare.out.reach && !bare.out.terrain);
  CHECK(bare.out.to && near(bare.out.toField.nm, 5.7, .05) && near(bare.out.toField.bearing, 0, .5));
  CHECK(near(bare.out.toField.spare.ft, a.spareFt(0, bare.out.toField.nm, 100), 2) && !bare.out.toField.spare.ground);
  CHECK(near(bare.out.toField.secondsToGo, bare.out.toField.nm / a.tasKt() * 3600, 2));

  // Which field. Height to spare first, in steps of 500 ft; then the runway.
  uint16_t cyxx = airportNamed("CYXX"), cynj = airportNamed("CYNJ");
  CHECK(better(cynj, 100, cyxx, -50) && !better(cyxx, -50, cynj, 100));
  CHECK(better(cynj, -200, cyxx, -900));                                   // Both short: the nearer miss.
  CHECK(better(cynj, 1100, cyxx, 700) && better(cyxx, 1700, cynj, 1300));  // A step more height wins.
  CHECK(lengthRank(cyxx) > lengthRank(cynj) && surfaceRank(cyxx) == 2);
  CHECK(better(cyxx, 2000, cynj, 4000) && better(cyxx, 1050, cynj, 1400));  // In the same step: the longer runway.
  // The choice holds through a rival that is only just better, takes a clear one after 3 s,
  // and drops a field that falls out of reach at once.
  Result r;
  r.valid = true;
  r.fieldCount = 2;
  r.field[0].airport = cynj, r.field[0].spare.ft = 800;
  r.field[1].airport = cypk, r.field[1].spare.ft = 1300;
  Chooser choose;
  CHECK(choose.update(r, 0) == 1 && choose.airport == cypk);
  r.field[0].spare.ft = 1100, r.field[1].spare.ft = 900;  // A step ahead, but not by the 250 ft the choice keeps.
  CHECK(choose.update(r, 1000) == 1 && choose.update(r, 9000) == 1);
  r.field[0].spare.ft = 1600;
  CHECK(choose.update(r, 10000) == 1 && choose.update(r, 12000) == 1 && choose.update(r, 13000) == 0 && choose.airport == cynj);
  r.field[0].spare.ft = -50, r.field[1].spare.ft = 100;
  CHECK(choose.update(r, 13100) == 1 && choose.airport == cypk);
  CHECK(choose.update(r, 13200, cypk) == 0);  // Left out, the other is all there is.
  r.fieldCount = 0;
  CHECK(choose.update(r, 13300) == -1 && choose.airport == noAirport);

  // Figures in round numbers that hold still.
  Rounded round;
  CHECK(round.update(1437) == 1400 && round.update(1395) == 1400 && round.update(1505) == 1400 && round.update(1560) == 1500);
  CHECK(round.update(1380) == 1300 && round.update(930) == 900 && round.update(960) == 900 && round.update(-120) == -150);

  // While gliding. A margin that holds says nothing.
  Watch watch;
  uint32_t now = 0;
  for (int i = 0; i < 120; i++, now += 1000) CHECK(watch.update(1400 + (i % 3 - 1) * 20, 200 - i, noAirport, 0, now) == Quiet);
  CHECK(near(watch.spareFt, 1400, 25) && !watch.tight());
  // One falling 6 ft a second with two minutes to go is said once, before it is gone.
  watch.begin();
  int said = 0;
  float margin = 600, saidAt = NAN;
  for (int i = 0; i < 60; i++, now += 1000, margin -= 6) {
    Event e = watch.update(margin, 120 - i, noAirport, 0, now);
    CHECK(e == Quiet || e == Shrinking);
    if (e == Shrinking) said++, saidAt = margin;
  }
  CHECK(said == 1 && saidAt > 250 && watch.shrinking.on && watch.tight());
  // On below zero it is out of reach, said once, and with the other field when there is one.
  said = 0;
  for (int i = 0; i < 80; i++, now += 1000, margin -= 6) {
    Event e = watch.update(margin, 60, cynj, 900, now);
    if (e == OutOfReach) said++;
    CHECK(e == Quiet || e == OutOfReach || (e == Better && said == 0));
  }
  CHECK(said == 1 && watch.isShort.on && watch.offered == cynj);
  // Hovering about zero does not say it again; well clear for ten seconds, then short, does.
  for (int i = 0; i < 30; i++, now += 1000) CHECK(watch.update(i & 1 ? 60 : -60, 60, noAirport, 0, now) == Quiet);
  for (int i = 0; i < 20; i++, now += 1000) CHECK(watch.update(400, 60, noAirport, 0, now) == Quiet);
  CHECK(!watch.isShort.on);
  said = 0;
  for (int i = 0; i < 12; i++, now += 1000) said += watch.update(-300, 60, noAirport, 0, now) == OutOfReach;
  CHECK(said == 1);
  // A tight field and a much better one: said once for that field, after five seconds.
  watch.begin();
  said = 0;
  for (int i = 0; i < 30; i++, now += 1000) {
    Event e = watch.update(200, 100, cypk, 900, now);
    CHECK(e == Quiet || e == Better);
    if (e == Better) {
      said++;
      CHECK(i >= 5 && i <= 7);
    }
  }
  CHECK(said == 1 && watch.offered == cypk);
  // Plenty in hand: another field with more is not news.
  watch.begin();
  for (int i = 0; i < 30; i++, now += 1000) CHECK(watch.update(1200, 100, cypk, 2500, now) == Quiet);
}

// ---- Terrain clearance by phase of flight (TerrainClearance.h) ------------------------------
// The sums the look-ahead is given, against TSO-C151c's Appendix 3, Class C. TerrainScenes flies the
// same cases over the terrain store.
void terrainClearanceChecks() {
  using namespace clearance;
  // Appendix 3 §1.1: the phase from the nearest runway threshold. Closing is under 90 degrees off.
  auto at = [](float nm, float aboveFt, float offDeg) {
    Place p;
    p.nm = nm, p.aboveFt = aboveFt, p.offDeg = offDeg;
    return p;
  };
  CHECK(phaseOf(at(6, 500, 0), false, Cruise) == Cruise);         // Outside the traffic area.
  CHECK(phaseOf(at(5, 900, 80), false, Cruise) == Landing);       // Inside it, closing, under 1,000 ft.
  CHECK(phaseOf(at(5.01f, 900, 0), false, Cruise) == Cruise);
  CHECK(phaseOf(at(3, 1010, 0), false, Cruise) == Cruise);        // Above 1,000 ft.
  CHECK(phaseOf(at(3, 1000, 0), false, Cruise) == Cruise);        // A circuit at 1,000 ft: begun 100 ft under it.
  CHECK(phaseOf(at(3, 800, 95), false, Cruise) == Cruise);        // Opening.
  CHECK(phaseOf(at(3, 800, 95), false, Cruise, true) == Landing);  // An approach flown to it: its downwind too.
  CHECK(phaseOf(at(1, 850, 170), false, Cruise, true) == Landing);
  CHECK(phaseOf(at(2, -300, 0), false, Cruise) == Landing);       // Below a field on a hill.
  CHECK(phaseOf(at(NAN, NAN, 180), false, Cruise) == Cruise);     // No runway known.
  CHECK(phaseOf(at(30, 1000, 0), true, Cruise) == Takeoff);       // After lift-off, whatever else.
  // Held against each edge: 0.2 NM, the 100 ft up to 1,000, 10 degrees.
  CHECK(phaseOf(at(5.1f, 990, 0), false, Landing) == Landing);
  CHECK(phaseOf(at(5.3f, 900, 0), false, Landing) == Cruise);
  CHECK(phaseOf(at(4, 1010, 0), false, Landing) == Cruise);
  CHECK(phaseOf(at(3, 800, 95), false, Landing) == Landing);
  CHECK(phaseOf(at(3, 800, 101), false, Landing) == Cruise);
  // Over the threshold and down the runway: held within a mile, the threshold behind.
  CHECK(phaseOf(at(.3f, 50, 170), false, Landing) == Landing);
  CHECK(phaseOf(at(.9f, 300, 180), false, Landing) == Landing);
  CHECK(phaseOf(at(1.2f, 300, 180), false, Landing) == Cruise);
  CHECK(phaseOf(at(.3f, 50, 170), false, Cruise) ==
        Cruise);  // Only held: a pass from the other way is not a landing.
  // The way in to a runway, for the premature descent: §10.2's line, 3,500 ft at 15 NM to 1,900 ft at 5.
  CHECK(!arriving(at(16, 1000, 0), false) && arriving(at(15, 3500, 0), false) && !arriving(at(15, 3510, 0), false));
  CHECK(arriving(at(10, 2700, 0), false) && !arriving(at(10, 2710, 0), false));
  CHECK(arriving(at(3, 1900, 0), false) && !arriving(at(3, 1910, 0), false));
  CHECK(!arriving(at(10, 1000, 95), false) && arriving(at(10, 1000, 95), false, true));
  CHECK(arriving(at(10, 1000, 95), true) && !arriving(at(10, 1000, 101), true));
  CHECK(arriving(at(15.1f, 3500, 0), true) && !arriving(at(15.3f, 3500, 0), true));
  CHECK(arriving(at(10, 2790, 0), true) && !arriving(at(10, 2810, 0), true));
  CHECK(!arriving(at(NAN, NAN, 180), true));

  // The alternate Table 3.1.1.
  auto required = [](Phase p, float level, float down) {
    Required r = requiredFt(p);
    return r.levelFt == level && r.descendingFt == down;
  };
  CHECK(required(Cruise, 250, 200));
  CHECK(required(Landing, 150, 100));
  CHECK(required(Takeoff, 100, 100));
  // Level is within 200 fpm (§1.3); descending below -300, level again above -200. The tables' slowest
  // descent, 500 fpm, is a descent.
  CHECK(!descending(-200, false) && !descending(-300, false) && descending(-310, false) && descending(-500, false));
  CHECK(descending(-210, true) && !descending(-200, true) && !descending(300, true));

  // Appendix 3's Tables A and E over flat ground. Columns B and C are the delay and a 1 g level-off; the
  // warning must come by column E's height, which keeps 200 or 100 ft; no alert above column F's, the
  // level-off height (500 or 250 ft) plus 10 to 15 % of the rate. The panel's own recovery is the gentler
  // quarter g with a second of its own lag, so its warning is above column E, and under column F.
  struct Row {
    Phase phase;
    float fpm, columnB, columnC, warningFt, cautionFt;
  };
  const Row rows[] = {{Cruise, 500, 25, 1, 226, 550},  {Cruise, 1000, 50, 4, 254, 600}, {Cruise, 2000, 100, 17, 317, 800},
                      {Landing, 500, 8, 1, 109, 300}, {Landing, 750, 12, 2, 114, 325}, {Landing, 1000, 17, 4, 121, 350}};
  for (const Row& r : rows) {
    float fps = r.fpm / 60, tsoDelay = reactionS(r.phase) - panelLagS, g = 32.174f;
    CHECK(near(fps * tsoDelay, r.columnB, 1));
    CHECK(near(fps * fps / (2 * g), r.columnC, 1));
    CHECK(near(requiredFt(r.phase).descendingFt + fps * tsoDelay + fps * fps / (2 * g), r.warningFt, 2));  // Column E.
    CHECK(descending(-r.fpm, false));
    Margins m = margins(r.phase, true);
    float warning = warningHeightFt(m, -r.fpm), caution = cautionHeightFt(m, -r.fpm);
    CHECK(warning >= r.warningFt);                            // Column E, with the panel's own lag on top.
    CHECK(caution > warning);                                  // The caution comes first.
    CHECK(caution <= levelOffFt(r.phase) + r.fpm * .1f);       // A level-off led by 10 %: quiet (§4.2, §4.3).
    CHECK(caution <= r.cautionFt);                             // Column F.
    std::printf("Table %c %-7s %4.0f fpm: PULL UP by %3.0f ft (the table's least %3.0f), TERRAIN by %3.0f ft (its most %3.0f)\n",
                r.phase == Cruise ? 'A' : 'E', phaseName(r.phase), r.fpm, warning, r.warningFt, caution, r.cautionFt);
    // At the start of the level-off, and all through it at a quarter g, the level-off's own
    // bottom stays clear of the caution's figure.
    float pull = .25f * g, from = levelOffFt(r.phase) + r.fpm * .1f;
    bool down = true;
    for (float s = 0; s <= fps / pull; s += .25f) {
      float height = from - (fps * s - .5f * pull * s * s), rate = (fps - pull * s) * 60;
      down = descending(-rate, down);
      CHECK(cautionHeightFt(margins(r.phase, down), -rate) < height);
    }
    // Level at the end of it, the level figure is under the level-off height.
    CHECK(requiredFt(r.phase).levelFt < levelOffFt(r.phase));
  }
  // Level flight, Table B: 340 ft over the cell and 50 ft under that are quiet, 240 ft is not. And 1.7,
  // landing: the level figure is 150 ft.
  CHECK(near(margins(Cruise, false).cautionM / .3048f, 250, .01));
  CHECK(290 > margins(Cruise, false).cautionM / .3048f && 240 <= margins(Cruise, false).cautionM / .3048f);
  CHECK(near(margins(Landing, false).cautionM / .3048f, 150, .01));
  // Level, the warning is the path meeting the ground (15 m), not the descending figure: no PULL UP
  // for level flight at 190 ft in cruise over flat ground.
  CHECK(near(margins(Cruise, false).warningM, levelWarningM, .01));
  CHECK(near(margins(Cruise, true).warningM / .3048f, 200, .01));
  for (Phase p : {Cruise, Landing, Takeoff})
    for (bool down : {false, true}) {
      Margins m = margins(p, down);
      CHECK(m.warningM <= m.cautionM && m.warningLeadS < m.cautionLeadS && m.imminentM == m.warningM);
    }

  // The climb-out: a quarter g to 6 degrees after the delay. At 120 kt the 6 degree climb is 1,277 fpm,
  // reached 2.6 s into the pull; level for the delay, then the pull's arc, then the climb.
  {
    float v = 120 * 1852 / 3600.f, rate = v * tanf(6 * .017453293f);
    CHECK(near(rate / .3048f * 60, 1277, 1));
    CHECK(climbOutGain(0, v, 2, 2) == 0);
    float pullS = rate / pullMps2;
    CHECK(near(climbOutGain(0, v, 2 + pullS, 2), .5f * rate * pullS, .01));
    CHECK(near(climbOutGain(0, v, 12 + pullS, 2), .5f * rate * pullS + rate * 10, .01));
    CHECK(near(climbOutGain(-5, v, 2, 2), -10, .01));            // Descending through the delay,
    CHECK(climbOutGain(-5, v, 30, 2) > levelOffLoss(5, 2) * 0);  // then up again.
    CHECK(near(climbOutGain(10, v, 20, 2), 200, .01));           // Climbing faster already: kept.
  }

  // Table G, imminent terrain impact (Appendix 2 §2.0): level toward a terrain cell, the alert must come
  // in time for a 1 s delay and a quarter g pull to a 6 degree climb to clear it, and again with the
  // altitude 200 ft in error (§2.2). Flown here as the look-ahead flies it, a point a second for 60 s,
  // over sea level with the cell as a wall a kilometre deep, flying toward the runway; the phase from
  // the distance to it. The recovery starts 1 s after the alert, plus 1 s for the panel's own lag, from
  // where the aircraft truly is. The caution and the warning are each checked; the error is taken as
  // the aircraft 200 ft lower than the panel believes, which is the side that delays the alert, and is
  // checked at the caution, the alert the TSO's tests start from.
  struct Cell {
    float kt, cellFt, cellNm, flownFt;
  };
  const Cell table[] = {
      {200, 10000, 30, 9000}, {250, 10000, 30, 9000}, {300, 10000, 30, 9000}, {400, 10000, 30, 8000},
      {500, 10000, 30, 8000}, {150, 2000, 10, 1500},  {200, 2000, 10, 1500},  {250, 2000, 10, 1500},
      {100, 600, 5, 500},     {120, 600, 5, 500},     {140, 600, 5, 500},     {100, 600, 4, 200},
      {120, 600, 4, 200},     {140, 600, 4, 200},     {160, 600, 4, 200},     {160, 600, 5, 500}};
  int warnedBefore = 0;
  for (const Cell& c : table) {
    float v = c.kt * 1852 / 3600, cellM = c.cellFt * .3048f, wallStart = 0, wallEnd = 1000;
    // The look from `x` metres short of the wall, believing the altitude `believedFt`: the seconds to
    // the caution's point, the warning's, the climb-out's, and the level warning of before this.
    auto look = [&](float x, float believedFt, float& caution, float& warning, float& imminent) {
      float nm = c.cellNm + x / 1852;
      Place p;
      p.nm = nm, p.aboveFt = believedFt, p.offDeg = 0;
      Margins m = margins(phaseOf(p, false, Cruise), false);
      caution = warning = imminent = INFINITY;
      for (int t = 1; t <= 60; t++) {
        float along = -x + v * t, ground = along >= wallStart && along <= wallEnd ? cellM : 0;
        float level = believedFt * .3048f - ground;
        if (!isfinite(caution) && t <= 40 && level <= m.cautionM) caution = float(t);
        if (!isfinite(warning) && t <= 20 && level <= m.warningM) warning = float(t);
        if (!isfinite(imminent) && t <= imminentS &&
            believedFt * .3048f + climbOutGain(0, v, float(t), m.warningLeadS) - ground <= m.imminentM)
          imminent = float(t);
      }
    };
    // Fly in from 90 s out, one look a second: where the caution and the warning are first raised.
    auto alertAt = [&](float errorFt, bool wantWarning, bool levelOnly) {
      for (float x = v * 90; x > 0; x -= v) {
        float caution, warning, imminent;
        look(x, c.flownFt + errorFt, caution, warning, imminent);
        if (wantWarning ? isfinite(warning) || (!levelOnly && isfinite(imminent)) : isfinite(caution))
          return x;
      }
      return 0.f;
    };
    // From `x` short of the wall at the true altitude: the height over the cell's top when it is reached.
    auto clears = [&](float x, float trueFt) {
      return trueFt * .3048f + climbOutGain(0, v, x / v, 2) - cellM;
    };
    float atCaution = alertAt(0, false, false), atWarning = alertAt(0, true, false);
    float erredCaution = alertAt(200, false, false);
    CHECK(atCaution > 0 && atWarning > 0 && atCaution >= atWarning);
    CHECK(clears(atCaution, c.flownFt) > 0);
    CHECK(clears(atWarning, c.flownFt) > 0);
    CHECK(clears(erredCaution, c.flownFt) > 0);
    // Before the climb-out, the warning was the level path meeting the cell within 20 s.
    if (clears(alertAt(0, true, true), c.flownFt) > 0) warnedBefore++;
    std::printf(
        "Table G %3.0f kt, %5.0f ft cell %2.0f NM out, flown at %4.0f ft: clears it by %4.0f ft from "
        "TERRAIN, "
        "%4.0f ft from PULL UP, %4.0f ft from TERRAIN with 200 ft of error\n",
        c.kt, c.cellFt, c.cellNm, c.flownFt, clears(atCaution, c.flownFt) / .3048f,
        clears(atWarning, c.flownFt) / .3048f, clears(erredCaution, c.flownFt) / .3048f);
  }
  std::printf(
      "Table G: every row clears; the level warning of before would have cleared %d of 16 from PULL UP.\n",
      warnedBefore);
}

// ---- Premature descent ----------------------------------------------------------------------
// TOO LOW (PanelAlerts::updatePremature) against TSO-C151c: Appendix 1 §3.2's cases where it must
// keep quiet, Appendix 2 §3.0 and Table H's descents, for which the TSO sets no figures and asks for the
// alert height and the recovery altitude to be worked out and written down, and §5.1's approach flown to
// its minimum altitude 50 ft low. A runway at sea level over level ground, as Table H has it, stepped at
// 10 Hz.
struct Arrival {
  float nm, ft, kt, fpm;     // Out from the runway, over it, over the ground, down.
  float levelFt = -1e9f;     // Level there once reached.
  float endNm = .5f;         // Flown to here.
  bool still = false;        // The distance held: the alert's height at that distance.
  bool inhibit = false, landingHere = false, approaching = true;
  float groundFt = 0;        // The ground under the aircraft, over the runway's elevation.
};
struct Arrived {
  bool alerted = false, shown = false;
  float ft = NAN, nm = NAN;  // Where it first came.
  bool byRunway = false;
  bool sinkRate = false;     // SINK RATE or its PULL UP was up at some time.
};
Arrived arrive(Arrival p) {
  PanelAlerts a;
  Arrived r;
  uint32_t t = 1000;
  for (int i = 0; i < 20000 && p.nm > p.endNm && p.ft - p.groundFt > 0; i++, t += 100) {
    bool level = p.ft <= p.levelFt;
    AlertInputs in;
    in.airGround = AirGround::Airborne;
    in.approaching = p.approaching;
    in.terrainInhibit = p.inhibit;
    in.glideLanding = p.landingHere;
    in.runwayNm = p.nm;
    in.overRunwayFt = p.ft;
    in.height = p.ft - p.groundFt;
    in.sinkFpm = level ? 0 : p.fpm;
    a.update(in, t);
    if (a.tooLow && !r.alerted) r = {true, false, a.lowFt, p.nm, a.lowByRunway, r.sinkRate};
    if (is(a.text, "TOO LOW")) r.shown = true;
    if (is(a.text, "SINK RATE") || is(a.text, "PULL UP")) r.sinkRate = true;
    if (!level) p.ft -= p.fpm / 600;
    if (!p.still) p.nm -= p.kt / 36000;
    if (p.still && (level || r.alerted)) break;
  }
  return r;
}
// ---- Driving --------------------------------------------------------------------------------
// A car on the road (AlertInputs::driving): what would be PULL UP from the path ahead, SINK RATE's PULL UP,
// TOO LOW and the 500 call in an aircraft is nothing, and nothing of them is held for after; the attitude
// alerts go on. Driving ended, the same inputs raise PULL UP again.
// The clock's take-off and timer (FlightTimes.h): a run from a taxi to flying speed is a take-off, timed from
// where it crossed; a panel that starts in the air records none; slowing to a taxi ends the flight at the
// touchdown; a touch-and-go is one flight; a car takes off when it starts moving and lands once parked.
void flightTimeChecks() {
  const float flyingKt = AirGround::flyingSpeedKt(60);  // 54 kt.
  {
    TakeoffWatch w;
    uint32_t t = 1000;
    auto run = [&](float ias, float gs, uint32_t ms, bool airborne = false) {
      for (uint32_t end = t + ms; t < end; t += 50) w.update(ias, gs, flyingKt, false, airborne, t);
    };
    // Started in the air: no take-off it did not see, however long it flies.
    run(110, 118, 60000);
    CHECK(!w.known() && !w.flying && w.elapsedMs(t) == 0);
    // Nor once slow in the air, the pod not aboard and the groundspeed into a strong wind: the airborne state,
    // which has the height, keeps it from arming.
    run(NAN, 25, 30000, true);
    CHECK(!w.armed && !w.known());
    // Landed and taxied in: armed by 10 s under taxi speed, still no take-off.
    run(12, 10, 9000);
    CHECK(!w.armed);
    run(12, 10, 2000);
    CHECK(w.armed && !w.known());
    // A gust on the line over flying speed for a second is not a take-off.
    run(58, 8, 1000);
    run(20, 15, 3000);
    CHECK(!w.known() && w.armed);
    // The take-off roll: past 54 kt at a known moment, held for 2 s.
    run(40, 38, 4000);
    const uint32_t crossed = t;
    run(60, 58, 1900);
    CHECK(!w.known());
    run(65, 62, 200);
    CHECK(w.known() && w.flying && w.takeoffAt >= crossed && w.takeoffAt < crossed + 50);
    run(110, 118, 600000);  // Ten minutes up.
    CHECK(w.elapsedMs(t) >= 600000 && w.elapsedMs(t) < 604000);
    // Slow in the air on the groundspeed alone, into the wind: no landing while it is airborne.
    run(NAN, 25, 30000, true);
    CHECK(w.flying && w.takeoffAt >= crossed && w.takeoffAt < crossed + 50);
    // A touch-and-go never slows to a taxi: one flight.
    run(50, 48, 8000);
    run(70, 68, 30000);
    CHECK(w.flying && w.takeoffAt >= crossed && w.takeoffAt < crossed + 50);
    // The landing: under the flying speed less 5 kt at the touchdown, then the roll-out and the taxi.
    run(60, 58, 3000);
    const uint32_t touchdown = t;
    run(45, 43, 6000);
    run(15, 12, 9900);
    CHECK(w.flying);
    run(15, 12, 200);
    CHECK(!w.flying && w.landedAt >= touchdown && w.landedAt < touchdown + 50 && w.armed);
    const uint32_t flight = w.elapsedMs(t);
    run(10, 8, 120000);  // Parked: the flight's length is held.
    CHECK(w.elapsedMs(t) == flight && w.known());
    // The next take-off starts afresh.
    run(70, 68, 2100);
    CHECK(w.flying && w.elapsedMs(t) < 2200);
    // Nothing to judge by keeps what was found.
    run(NAN, NAN, 30000);
    CHECK(w.flying);
  }
  {
    // Driving: by the GPS, standing for 5 s, then 5 kt held for 2 s; parked for 5 minutes ends it.
    TakeoffWatch w;
    uint32_t t = 1000;
    auto run = [&](float ias, float gs, uint32_t ms) {
      for (uint32_t end = t + ms; t < end; t += 50) w.update(ias, gs, flyingKt, true, false, t);
    };
    run(0, 0, 5100);
    CHECK(w.armed && w.driving);
    const uint32_t moved = t;
    run(80, 12, 2100);  // The pod's airspeed is the wind's too: the GPS alone.
    CHECK(w.flying && w.takeoffAt >= moved && w.takeoffAt < moved + 50);
    run(0, 0, 120000);  // Two minutes at a light, in a queue: still the same drive.
    run(0, 30, 60000);
    CHECK(w.flying);
    const uint32_t parked = t;
    run(0, 0, 300100);
    CHECK(!w.flying && w.landedAt >= parked && w.landedAt < parked + 50);
    // Back to an aircraft: starts again.
    w.update(0, 0, flyingKt, false, false, t);
    CHECK(!w.known() && !w.driving && !w.armed);
  }
  {
    // The simulator, flying where no take-off was seen, is given one; not over one seen, nor driving.
    TakeoffWatch w;
    w.simulated(300000, 1000000);
    CHECK(w.flying && w.takeoffAt == 700000 && w.elapsedMs(1000000) == 300000);
    w.simulated(60000, 1000000);
    CHECK(w.takeoffAt == 700000);
    // Soon after power-on, as in the browser whose clock starts near nothing: still five minutes ago.
    TakeoffWatch early;
    early.simulated(300000, 5000);
    CHECK(early.known() && early.elapsedMs(5000) == 300000 && early.elapsedMs(65000) == 360000);
    TakeoffWatch car;
    car.update(NAN, 0, flyingKt, true, false, 1000);
    car.simulated(300000, 1000000);
    CHECK(!car.known());
    // A start on the runway, rolling before it has armed: a take-off to see, not one made up.
    TakeoffWatch roll;
    for (uint32_t ms = 1000; ms <= 4000; ms += 500) roll.update(0, 0, flyingKt, false, false, ms);
    roll.update(70, 68, flyingKt, false, true, 6000);
    roll.simulated(300000, 6000);
    CHECK(!roll.known());
    // One stale reading of nothing, as at a change of source, is no standstill: still given one.
    TakeoffWatch stale;
    stale.update(NAN, 0, flyingKt, false, false, 1000);
    stale.update(99, 105, flyingKt, false, true, 1100);
    stale.simulated(300000, 1100);
    CHECK(stale.known());
  }
  {
    // The timer: a tap starts it, a tap stops it, two quick taps clear it.
    StopWatch w;
    constexpr uint32_t twice = 400;
    CHECK(!w.running && w.ms(5000) == 0);
    w.tap(1000, twice);
    CHECK(w.running && w.ms(61000) == 60000);
    w.tap(61000, twice);
    CHECK(!w.running && w.ms(90000) == 60000);
    w.tap(70000, twice);  // On again, from where it stood.
    CHECK(w.running && w.ms(75000) == 65000);
    w.tap(80000, twice);
    w.tap(80250, twice);  // Two quick taps, stopping it first: cleared.
    CHECK(!w.running && w.ms(90000) == 0);
    w.tap(80500, twice);  // A third tap after the pair starts it again.
    CHECK(w.running);
    w.tap(81000, twice), w.tap(81300, twice);
    CHECK(!w.running && w.ms(99000) == 0);
    w.tap(90000, twice), w.tap(90200, twice);  // Two quick taps at nothing: still nothing.
    CHECK(!w.running && w.ms(99000) == 0);
    w.tap(100000, twice), w.tap(100040, twice);  // One tap bouncing on the glass: started, not cleared.
    CHECK(w.running && w.ms(110000) == 10000);
  }
}
void drivingChecks() {
  // Proves ALR-187.
  auto inputs = [](bool driving, float heightFt) {
    AlertInputs in;
    in.driving = driving;
    in.airGround = driving ? AirGround::Ground : AirGround::Airborne;
    in.roll = 0, in.pitch = 0;
    in.warningAheadS = 10, in.cautionAheadS = 10, in.imminentAheadS = 20, in.aheadSpeed = 30;
    in.approaching = true, in.runwayNm = 3, in.overRunwayFt = heightFt;
    in.height = in.fieldHeight = in.fineHeight = heightFt;
    in.sinkFpm = 3000;
    return in;
  };
  PanelAlerts a;
  uint32_t t = 1000;
  bool ground = false, called = false;
  for (float ft = 700; ft > 20; ft -= 5, t += 100) {
    a.update(inputs(true, ft), t);
    ground = ground || a.terrain != PanelAlerts::Clear || a.tooLow || a.dontSink || a.sinking != PanelAlerts::Clear ||
             (a.text && (is(a.text, "PULL UP") || is(a.text, "TERRAIN") || is(a.text, "SINK RATE") ||
                         is(a.text, "TOO LOW") || is(a.text, "OBSTACLE") || is(a.text, "DON'T SINK")));
    called = called || a.heightCall >= 0;
  }
  CHECK(!ground && !called);
  // The attitude alerts are not the ground's: the nose 30 degrees down is PITCH UP, driving or not.
  AlertInputs nose = inputs(true, 100);
  nose.pitch = -30;
  for (int i = 0; i < 30; i++, t += 100) a.update(nose, t);
  CHECK(is(a.text, "PITCH UP"));
  // Driving ended: the same ground ahead is PULL UP again within the quarter second it is held.
  PanelAlerts b;
  for (int i = 0; i < 5; i++, t += 100) b.update(inputs(false, 400), t);
  CHECK(is(b.text, "PULL UP"));
  std::printf("Driving: no terrain alert or height call from 700 ft down at 3,000 fpm into the ground ahead; "
              "PITCH UP still told; PULL UP again once driving ends.\n");
}
void prematureChecks() {
  using namespace clearance;
  // The floor: nothing inside half a mile or beyond 15, and between them the points of TerrainClearance.h.
  CHECK(isnan(prematureFloorFt(.4f)) && isnan(prematureFloorFt(15.1f)) && isnan(prematureFloorFt(NAN)));
  CHECK(prematureFloorFt(.5f) == 0 && prematureFloorFt(2) == 150 && prematureFloorFt(5) == 300 &&
        prematureFloorFt(12) == 400 && prematureFloorFt(15) == 500);
  CHECK(near(prematureFloorFt(1), 50, .1) && near(prematureFloorFt(3.5f), 225, .1) && near(prematureFloorFt(13.5f), 450, .1));
  for (float nm = .5f; nm + .1f <= 15; nm += .1f) CHECK(prematureFloorFt(nm + .1f) >= prematureFloorFt(nm));

  // Appendix 2 Table H, and the 3,000 fpm §3.0 lists: at each distance the alert comes above the floor by the
  // height the descent takes to stop, and a pilot who takes 3 s and then pulls a quarter g levels off above
  // the runway's elevation. These are the criteria this design proposes, as the TSO asks the applicant to.
  const float rows[][3] = {{80, 750, 15},  {100, 1500, 15}, {120, 750, 15},  {140, 1500, 15}, {160, 750, 15},
                           {200, 1500, 15}, {250, 2000, 15}, {250, 3000, 15}, {80, 750, 12},  {100, 1500, 12},
                           {120, 750, 12},  {140, 1500, 12}, {160, 750, 12},  {160, 3000, 12}, {80, 750, 4},
                           {100, 1500, 4},  {120, 750, 4},   {140, 1500, 4},  {140, 3000, 4},  {80, 750, 2},
                           {100, 1500, 2},  {120, 750, 2},   {140, 1500, 2},  {140, 3000, 2}};
  for (const auto& row : rows) {
    Arrival p{row[2], 2500, row[0], row[1]};
    p.still = true;
    Arrived r = arrive(p);
    float fps = row[1] / 60, recovered = r.ft - (fps * 3 + fps * fps / (2 * .25f * 32.174f));
    std::printf("Table H %3.0f kt, %4.0f fpm, %2.0f NM out: TOO LOW at %4.0f ft, level by %4.0f ft; floor %3.0f ft\n",
                row[0], row[1], row[2], r.ft, recovered, prematureFloorFt(row[2]));
    CHECK(r.alerted && r.ft >= prematureFloorFt(row[2]) && recovered > 0);
    // No earlier than the lead and a step or two of the descent above the floor.
    CHECK(r.ft <= prematureFloorFt(row[2]) + prematureLossFt(row[1]) + fps * .5f + 1);
  }

  // §3.2 b: the traffic pattern, 800 ft over the field within 5 NM. c: 1,000 ft over the ground 10 to 15 NM
  // out. d: circling, 300 ft clear within 2 NM. Level, and coming down at a pattern's 500 fpm to them.
  for (float kt : {60.f, 100.f, 140.f}) {
    CHECK(!arrive({5, 800, kt, 0}).alerted);
    CHECK(!arrive({5, 1300, kt, 500, 800}).alerted);
    CHECK(!arrive({15, 1000, kt, 0, -1e9f, 10}).alerted);
    CHECK(!arrive({15, 1500, kt, 500, 1000, 10}).alerted);
    CHECK(!arrive({2, 300, kt, 0}).alerted);
    CHECK(!arrive({2, 500, kt, 500, 300}).alerted);
  }
  // A 3 degree path to the runway from 15 NM, on it and 100 ft low (§5.1's error before the final fix; 50 ft
  // after it), at 80 to 160 kt: quiet to the last half mile.
  for (float kt : {80.f, 120.f, 160.f})
    for (float low : {0.f, 100.f}) {
      PanelAlerts a;
      bool alerted = false;
      uint32_t t = 1000;
      for (float nm = 15; nm > .5f; nm -= kt / 36000, t += 100) {
        AlertInputs in;
        in.airGround = AirGround::Airborne;
        in.approaching = true;
        in.runwayNm = nm;
        in.height = in.overRunwayFt = 50 + nm * 318.4f - (nm > 5 ? low : low / 2);
        in.sinkFpm = kt * 101.27f * .0524f;
        a.update(in, t);
        alerted |= a.tooLow;
      }
      CHECK(!alerted);
    }
  // §5.1: from a final fix 5 NM out at 1,600 ft, down at 1,000 fpm to a minimum altitude 400 ft over the
  // runway, and to 50 ft under it, then level to the missed approach point.
  for (float kt : {80.f, 100.f, 120.f, 140.f})
    for (float mda : {400.f, 350.f}) CHECK(!arrive({5, 1600, kt, 1000, mda}).alerted);

  // What it is for: a 3 degree descent that meets the ground 3 NM short of the runway. Told with 150 ft or
  // more still under the aircraft and 10 s or more to go, at every approach speed.
  for (float kt : {80.f, 120.f, 160.f}) {
    float fpm = kt * 101.27f * .0524f;
    Arrived r = arrive({9, 6 * 318.4f, kt, fpm, -1e9f, 3});
    CHECK(r.alerted && r.shown && r.ft >= 150 && r.ft / fpm * 60 >= 10 && r.nm > 3);
  }
  // And level too low a long way out, as under a cloud base: 200 ft, 8 NM from the runway. It clears once
  // 50 ft over the floor again.
  {
    Arrived r = arrive({8, 200, 100, 0, -1e9f, 7});
    CHECK(r.alerted && r.shown && near(r.ft, 200, 1) && !r.byRunway);
    PanelAlerts a;
    AlertInputs in;
    in.airGround = AirGround::Airborne, in.approaching = true, in.runwayNm = 8, in.sinkFpm = 0;
    uint32_t t = 1000;
    auto at = [&](float ft) {
      in.height = in.overRunwayFt = ft;
      for (int i = 0; i < 5; i++) a.update(in, t += 100);
      return a.tooLow;
    };
    CHECK(at(200) && at(360) && at(390) && !at(400) && !at(350) && at(340));
    // Not from a height that is missing, nor one that is not a number yet.
    in.height = in.overRunwayFt = NAN;
    for (int i = 0; i < 5; i++) a.update(in, t += 100);
    CHECK(!a.tooLow);
  }
  // Within 5 NM the height is the lower of the two: over the runway's elevation above a valley, over the
  // ground above a hill. Beyond 5 NM it is the ground below alone.
  {
    Arrival valley{3, 100, 100, 0, -1e9f, 2.5f};
    valley.groundFt = -500;
    Arrived r = arrive(valley);
    CHECK(r.alerted && r.byRunway && near(r.ft, 100, 1));
    Arrival hill{3, 500, 100, 0, -1e9f, 2.5f};
    hill.groundFt = 400;
    r = arrive(hill);
    CHECK(r.alerted && !r.byRunway && near(r.ft, 100, 1));
    Arrival far{8, 100, 100, 0, -1e9f, 7};
    far.groundFt = -500;
    CHECK(!arrive(far).alerted);
  }
  // Not where there is no runway to arrive at (the en route and departure phases), not with the pilot's
  // word that the landing is here, and not inhibited. The inhibit leaves the sink rate's alerts: a descent
  // at 3,000 fpm, 8 NM out, still says SINK RATE or PULL UP (TSO-C151c Appendix 1 §9.1).
  {
    Arrival low{8, 200, 100, 0, -1e9f, 7};
    low.approaching = false;
    CHECK(!arrive(low).alerted);
    low.approaching = true, low.landingHere = true;
    CHECK(!arrive(low).alerted);
    low.landingHere = false, low.inhibit = true;
    CHECK(!arrive(low).alerted);
    Arrival dive{8, 2500, 120, 3000, -1e9f, 5};
    dive.inhibit = true;
    Arrived r = arrive(dive);
    CHECK(!r.alerted && r.sinkRate);
    dive.inhibit = false;
    r = arrive(dive);
    CHECK(r.alerted && r.sinkRate);
  }
  // On the ground it says nothing.
  {
    PanelAlerts a;
    AlertInputs in;
    in.airGround = AirGround::Ground, in.approaching = true, in.runwayNm = 3, in.height = in.overRunwayFt = 0;
    for (uint32_t t = 1000; t < 3000; t += 100) a.update(in, t);
    CHECK(!a.tooLow && !a.text);
  }
  std::puts("Table H: every descent is told above the floor and levels off above the runway; the pattern, the "
            "circle and an approach flown 50 ft low stay quiet.");

  // The alert rules against their known answers, as the panel checks itself (terrainRulesCheck).
  const char* failed = terrainRulesCheck();
  if (failed) std::printf("FAIL the terrain rules' own check: %s\n", failed);
  CHECK(!failed);
  // Proves part of ALR-176.
  // The test's result is owed until it has been shown: TERRAIN TEST OK 20 s (4 s until 15 December 2026, as
  // the other advisories that are not calls of the moment) or until it is put away, TERRAIN FAIL 4 s; a
  // failure is told though nobody asked.
  {
    TerrainSelfTest test;
    CHECK(test.result == TerrainSelfTest::NotRun && !test.owed);
    test.finish(nullptr, false);
    CHECK(test.result == TerrainSelfTest::Passed && !test.owes(TerrainSelfTest::Passed));
    test.finish(nullptr, true);
    CHECK(test.owes(TerrainSelfTest::Passed) && !test.owes(TerrainSelfTest::Failed));
    uint32_t t = 1000;
    test.update(nullptr, t);
    for (int i = 0; i < 30; i++) test.update("PULL UP", t += 100);  // Kept waiting by another alert.
    CHECK(test.owes(TerrainSelfTest::Passed));
    for (int i = 0; i < 199; i++) test.update("TERRAIN TEST OK", t += 100);
    CHECK(test.owes(TerrainSelfTest::Passed));
    test.update("TERRAIN TEST OK", t += 100);
    CHECK(!test.owed && test.result == TerrainSelfTest::Passed);
    test.finish(nullptr, true);
    test.dismiss();  // Put away by the pilot: read.
    CHECK(!test.owed && test.result == TerrainSelfTest::Passed);
    test.finish("the spoken phrases", true);
    test.dismiss();  // A failure is not put away.
    CHECK(test.owes(TerrainSelfTest::Failed) && is(test.failure, "the spoken phrases"));
    for (int i = 0; i < 41; i++) test.update("TERRAIN FAIL", t += 100);
    CHECK(!test.owed && test.result == TerrainSelfTest::Failed);
  }
  // A failed test is the terrain alerting failed: TERRAIN FAIL, as for the store.
  {
    using N = TerrainNotice;
    N n;
    for (uint32_t t = 0; t <= 6000; t += 100) n.update(true, N::SelfTestFailed, nullptr, t);
    CHECK(n.state == N::Failed && n.owes("TERRAIN FAIL") && is(N::reason(n.why), "the self-test failed"));
  }
  // Proves ALR-179.
  // Proves part of ALR-171.
  // What is said for the banner shown (PanelAlerts::spoken): PULL UP from the ground or a mast ahead in
  // TSO-C151c Table 4-1's words, from the sink rate "Pull up" alone, and with both the sink rate's.
  {
    AlertInputs quiet;
    quiet.airGround = AirGround::Airborne;
    auto ahead = [&](bool mast, float sinkFpm) {
      PanelAlerts a;
      AlertInputs in = quiet;
      in.cautionAheadS = 30, in.warningAheadS = 15, in.imminentAheadS = INFINITY, in.aheadSpeed = 50;
      in.obstacleAhead = mast;
      if (sinkFpm > 0) in.height = 1000, in.sinkFpm = sinkFpm;
      for (uint32_t t = 1000; t <= 1600; t += 100) a.update(in, t);
      return a;
    };
    PanelAlerts ground = ahead(false, 0), mast = ahead(true, 0), both = ahead(false, 3000);
    CHECK(is(ground.text, "PULL UP") && is(ground.spoken(ground.text), "TERRAIN PULL UP"));
    CHECK(is(mast.text, "PULL UP") && is(mast.spoken(mast.text), "OBSTACLE PULL UP"));
    CHECK(is(both.text, "PULL UP") && is(both.spoken(both.text), "PULL UP"));
    PanelAlerts a;
    CHECK(is(a.spoken("TERRAIN"), "TERRAIN") && is(a.spoken("OBSTACLE"), "OBSTACLE") &&
          is(a.spoken("SINK RATE"), "SINK RATE") && is(a.spoken("TOO LOW"), "TOO LOW") && !a.spoken(nullptr));
  }
  // Proves ALR-181.
  // With the volume Off a warning and the ground's own alerts are still said, at Low; nothing else is.
  for (const char* t : {"TERRAIN", "OBSTACLE", "TOO LOW", "SINK RATE", "DON'T SINK", "500 FT", "400 FT", "300 FT"}) {
    CHECK(spokenLevel(0, alertSpec(t)->level, t) == 1 && spokenLevel(3, alertSpec(t)->level, t) == 3);
  }
  for (const char* t : {"BANK ANGLE", "GPS LOST", "TERRAIN N/A", "MINIMUMS", "TERRAIN TEST OK", "200 FT"})
    CHECK(spokenLevel(0, alertSpec(t)->level, t) == 0 && spokenLevel(2, alertSpec(t)->level, t) == 2);
  CHECK(spokenLevel(0, PanelAlerts::Warning, "STALL") == 1 && spokenLevel(0, PanelAlerts::Caution) == 0);
  // Proves ALR-174, ALR-175.
  // The height call's height and its inhibit are the pilot's (Appendix 3 §3.3c): down from 900 ft to 100 ft
  // over the runway, the height chosen is called once, as it is passed, and no other; with none chosen,
  // nothing. Armed again 200 ft above it: down through 400 ft, up to 550 and down again is no second call,
  // up to 650 and down again is one.
  for (int call : {0, 300, 400, 500}) {
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0, in.sinkFpm = 600, in.fieldRefFt = 20, in.heightCallFt = call;
    uint32_t t = 0;
    int calls = 0;
    float calledAt = NAN;
    const char* was = nullptr;
    auto fly = [&](float from, float to) {
      for (float h = from; from > to ? h >= to : h <= to; h += from > to ? -2 : 2, t += 100) {
        in.fieldHeight = h, in.sinkFpm = from > to ? 600 : -600;
        a.update(in, t);
        if (a.text && a.text != was) calls++, calledAt = h;
        if (a.text) CHECK(a.level == PanelAlerts::Advisory && atoi(a.text) == call && is(a.text + 3, " FT"));
        was = a.text;
      }
    };
    fly(900, 100);
    CHECK(calls == (call ? 1 : 0));
    if (!call) continue;
    CHECK(calledAt <= call && calledAt > call - 4);
    fly(100, call + 150), fly(call + 150, 100);
    CHECK(calls == 1);
    fly(100, call + 250), fly(call + 250, 100);
    CHECK(calls == 2);
  }
}

}  // namespace

// ---- Terrain escape -------------------------------------------------------------------------
void escapeChecks() {
  // The manual's cruise climb, 1,310 kg, ISA: the table's rows, between them, and its ends.
  CHECK(climbRateFpm(0) == 651 && climbRateFpm(10000) == 596 && near(climbRateFpm(3000), 638.5, .01));
  CHECK(climbRateFpm(-400) == 651 && climbRateFpm(25000) == 546 && std::isnan(climbRateFpm(NAN)));

  // The choice: the climb when it clears by 150 ft; else the side with more room, if more than the climb.
  int8_t side = 0;
  FdInputs in = level(90, 4000);
  in.climbClearFt = 300, in.leftClearFt = 900, in.rightClearFt = 900;
  CHECK(FlightDirector::chooseEscape(in, false, side) == FlightDirector::EscapeClimb);
  in.climbClearFt = 60, in.leftClearFt = 400, in.rightClearFt = 200;
  CHECK(FlightDirector::chooseEscape(in, false, side) == FlightDirector::EscapeTurn && side == -1);
  in.leftClearFt = 100, in.rightClearFt = 450;
  CHECK(FlightDirector::chooseEscape(in, false, side) == FlightDirector::EscapeTurn && side == 1);
  in.leftClearFt = 20, in.rightClearFt = 40;  // Boxed in: the climb is still the most room there is.
  CHECK(FlightDirector::chooseEscape(in, false, side) == FlightDirector::EscapeClimb);
  in.climbClearFt = in.leftClearFt = in.rightClearFt = NAN;  // Nothing read yet: climb, the caution is up.
  CHECK(FlightDirector::chooseEscape(in, false, side) == FlightDirector::EscapeClimb);
  in.climbClearFt = -50, in.rightClearFt = 300;
  in.heading = NAN;  // No heading to turn by: the climb.
  CHECK(FlightDirector::chooseEscape(in, false, side) == FlightDirector::EscapeClimb);
  in.heading = 90;
  // Gliding there is no climb: the glide straight on when it clears, else only a turn with more room.
  in.climbClearFt = 400;
  CHECK(FlightDirector::chooseEscape(in, true, side) == FlightDirector::NoEscape);
  in.climbClearFt = -200, in.leftClearFt = NAN, in.rightClearFt = 300;
  CHECK(FlightDirector::chooseEscape(in, true, side) == FlightDirector::EscapeTurn && side == 1);
  in.rightClearFt = -300;
  CHECK(FlightDirector::chooseEscape(in, true, side) == FlightDirector::NoEscape);
  // Every glide meets the ground: a turn is taken only with 300 ft more room than the glide straight on,
  // so flat ground ahead, where the three differ by the terrain's noise, asks for nothing.
  in.climbClearFt = -200, in.leftClearFt = -190, in.rightClearFt = -185;
  CHECK(FlightDirector::chooseEscape(in, true, side) == FlightDirector::NoEscape);
  in.rightClearFt = 90;
  CHECK(FlightDirector::chooseEscape(in, true, side) == FlightDirector::NoEscape);
  in.rightClearFt = 110;
  CHECK(FlightDirector::chooseEscape(in, true, side) == FlightDirector::EscapeTurn && side == 1);
  in.climbClearFt = NAN;  // The glide straight on unknown: no half turn on a guess.
  CHECK(FlightDirector::chooseEscape(in, true, side) == FlightDirector::NoEscape);
  // Under power, a turn that does not itself clear needs 150 ft more room than the climb; one that
  // clears needs only to clear.
  in.climbClearFt = -50, in.leftClearFt = -60, in.rightClearFt = -20;
  CHECK(FlightDirector::chooseEscape(in, false, side) == FlightDirector::EscapeClimb);
  in.rightClearFt = 90;
  CHECK(FlightDirector::chooseEscape(in, false, side) == FlightDirector::EscapeClimb);
  in.rightClearFt = 110;
  CHECK(FlightDirector::chooseEscape(in, false, side) == FlightDirector::EscapeTurn && side == 1);
  in.climbClearFt = 140, in.rightClearFt = 160;
  CHECK(FlightDirector::chooseEscape(in, false, side) == FlightDirector::EscapeTurn && side == 1);

  // Climb: holding 4,000 ft on 090, the ground ahead and the climb clearing it. The bars climb straight on at
  // the climb speed, the cards' altitude left alone; clear for 5 s, the altitude reached is the one held.
  {
    Flown f;
    f.energy = true;
    f.fd.engage(f.inputs());
    f.fd.selectedHeading = 90;
    for (int i = 0; i < 20 * 5; i++) f.step(.05f);
    f.groundAhead = true;
    f.climbClearFt = 400, f.leftClearFt = 300, f.rightClearFt = 300;
    float top = f.altitude;
    for (int i = 0; i < 20 * 60; i++) {
      f.step(.05f);
      CHECK(f.fd.escaping() && f.fd.escape == FlightDirector::EscapeClimb);
      top = fmaxf(top, f.altitude);
    }
    CHECK(f.fd.selectedAltitude == 4000 && f.fd.speedTarget == 88);
    CHECK(top > 4350 && near(f.tas, 88, 4) && near(f.heading, 90, 1));  // About 500 fpm at 88 kt.
    f.groundAhead = false;
    for (int i = 0; i < 20 * 4; i++) f.step(.05f);
    CHECK(f.fd.escaping());  // Clear for under 5 s: still climbing.
    for (int i = 0; i < 20 * 2; i++) f.step(.05f);
    CHECK(!f.fd.escaping() && f.fd.escapeEndedAt);
    CHECK(f.fd.selectedAltitude >= f.altitude && f.fd.selectedAltitude % 100 == 0 && f.fd.selectedAltitude > 4300);
    CHECK(f.fd.lateral == FlightDirector::Heading && f.fd.selectedHeading == 90);
    float ended = f.altitude;
    for (int i = 0; i < 20 * 40; i++) f.step(.05f);
    CHECK(f.altitude >= ended - 20 && near(f.altitude, f.fd.selectedAltitude, 60));  // Never back down to the ground.
  }
  // A half turn at 110 kt takes over 30 s. With the ground clear early, one flown at the box's bank runs until
  // it is round; one not flown is given up 30 s after the ground cleared, the heading it is on selected.
  for (bool flies : {true, false}) {
    Flown f;
    f.fd.engage(f.inputs());
    f.flies = flies;
    f.groundAhead = true;
    f.climbClearFt = 5, f.leftClearFt = 2, f.rightClearFt = 400;
    for (int i = 0; i < 20; i++) f.step(.05f);
    CHECK(f.fd.escaping() && f.fd.escape == FlightDirector::EscapeTurn && f.fd.escapeSide == 1);
    f.groundAhead = false;
    float clearS = 0;
    while (f.fd.escaping() && clearS < 120) f.step(.05f), clearS += .05f;
    CHECK(!f.fd.escaping());
    if (flies) {
      CHECK(clearS > 30 && near(f.heading, 270, 10) && near(f.fd.selectedHeading, 270, 1));
    } else {
      CHECK(near(clearS, 30, .2f) && near(f.heading, 90, 3) && near(f.fd.selectedHeading, 90, 1));
    }
  }
  // Turn: following the leg east, the climb does not clear and the right has the room. Round to the right at
  // 30 degrees, onto 270 without swinging through it; clear, the reversed heading is the one selected.
  {
    Flown f;
    f.energy = true;
    f.fd.engage(f.inputs());
    CHECK(f.fd.selectNav(f.inputs()));
    for (int i = 0; i < 20 * 5; i++) f.step(.05f);
    f.groundAhead = true;
    f.climbClearFt = 40, f.leftClearFt = 20, f.rightClearFt = 500;
    float past = 0;
    bool rightFirst = true;
    for (int i = 0; i < 20 * 50; i++) {
      f.step(.05f);
      if (i < 20 * 25) CHECK(f.fd.escape == FlightDirector::EscapeTurn && f.fd.escapeSide == 1 && near(f.fd.escapeHeading, 270, 2));
      if (i == 20 * 8) rightFirst = f.heading > 100 && f.heading < 200;
      if (i > 20 * 20) past = fmaxf(past, remainderf(f.heading - 270, 360));
      if (i == 20 * 25) f.groundAhead = false;  // Clear halfway round: the turn is flown round all the same.
    }
    CHECK(rightFirst && f.worstBank <= FlightDirector::escapeBank + .01f && f.worstBank > 25);
    // Round, and clear for more than 5 s by then: over, onto the reversed heading the escape set.
    CHECK(near(f.heading, 270, 2) && past < 5 && f.altitude > 4000);
    CHECK(!f.fd.escaping() && f.fd.lateral == FlightDirector::Heading && near(f.fd.selectedHeading, 270, 2));
    CHECK(f.fd.selectedAltitude > 4000 && near(f.altitude, f.fd.selectedAltitude, 100));  // Settling on the next hundred above.
  }
  // A climb that stops clearing becomes the turn after 2 s; a turn never goes back to the climb.
  {
    Flown f;
    f.fd.engage(f.inputs());
    f.groundAhead = true;
    f.climbClearFt = 300, f.leftClearFt = f.rightClearFt = 200;
    f.step(.05f);
    CHECK(f.fd.escape == FlightDirector::EscapeClimb);
    f.climbClearFt = 50, f.leftClearFt = 600;
    for (int i = 0; i < 30; i++) f.step(.05f);
    CHECK(f.fd.escape == FlightDirector::EscapeClimb);
    for (int i = 0; i < 20; i++) f.step(.05f);
    CHECK(f.fd.escape == FlightDirector::EscapeTurn && f.fd.escapeSide == -1);
    f.climbClearFt = 900;
    for (int i = 0; i < 40; i++) f.step(.05f);
    CHECK(f.fd.escape == FlightDirector::EscapeTurn);
    // Off ends it, and on again starts clean.
    f.fd.disengage();
    CHECK(!f.fd.escaping());
    f.groundAhead = false;
    f.fd.engage(f.inputs());
    f.step(.05f);
    CHECK(!f.fd.escaping());
  }
  // A turn to the right from 090, and the aircraft turned 40 degrees the other way: the bars still ask for
  // the right, the side with the room, and the turn to go is the long way round, as the card says it.
  // A little past the reversed heading they come back the short way.
  {
    Flown f;
    f.fd.engage(f.inputs());
    f.groundAhead = true;
    f.climbClearFt = 40, f.leftClearFt = 20, f.rightClearFt = 500;
    f.step(.05f);
    CHECK(f.fd.escape == FlightDirector::EscapeTurn && f.fd.escapeSide == 1 && near(f.fd.escapeHeading, 270, 1));
    FdInputs in = f.inputs();
    uint32_t at = 100000;
    // Turned there at 20 degrees a second (a step in one frame is the heading's own frame moving:
    // FlightDirector::headingWas), through the reversed heading in under the 2 s a turn must be round before
    // another may begin, then held there 5 s.
    auto turnTo = [&](float heading, float way) {
      while (fabsf(remainderf(heading - in.heading, 360)) > .5f) {
        in.heading = fmodf(in.heading + way * 1.f + 360, 360);
        f.fd.update(in, .05f, at += 50);
      }
      in.heading = heading;
      for (int i = 0; i < 20 * 5; i++) f.fd.update(in, .05f, at += 50);
    };
    turnTo(50, -1);
    CHECK(near(f.fd.escapeToGo(in.heading), 220, 1) && near(f.fd.bankTarget, FlightDirector::escapeBank, .5f));
    turnTo(250, -1);  // On round the wrong way, to the last 20 degrees: rolling out.
    CHECK(near(f.fd.escapeToGo(in.heading), 20, 1) && near(f.fd.bankTarget, 20, .5f));
    turnTo(280, 1);  // Ten degrees past.
    CHECK(near(f.fd.escapeToGo(in.heading), 350, 1) && near(f.fd.bankTarget, -10, .5f));
  }
  // The ground no longer ahead on the climb, but level it would not clear: the climb goes on. Once level
  // clears too, five seconds end it.
  {
    Flown f;
    f.energy = true;
    f.fd.engage(f.inputs());
    f.groundAhead = true;
    f.climbClearFt = 400, f.leftClearFt = f.rightClearFt = 300;
    for (int i = 0; i < 20 * 5; i++) f.step(.05f);
    f.groundAhead = false;
    f.levelClearFt = 80;
    for (int i = 0; i < 20 * 20; i++) f.step(.05f);
    CHECK(f.fd.escape == FlightDirector::EscapeClimb);
    f.levelClearFt = 400;
    for (int i = 0; i < 20 * 4; i++) f.step(.05f);
    CHECK(f.fd.escaping());
    for (int i = 0; i < 20 * 2; i++) f.step(.05f);
    CHECK(!f.fd.escaping());
  }
  // En route the caution asks 700 ft of level flight: an escape levelled with 400 ft had it back at once.
  // The climb goes on until level clears by that and 100 ft more.
  {
    Flown f;
    f.energy = true;
    f.fd.engage(f.inputs());
    f.groundAhead = true;
    f.climbClearFt = 400, f.leftClearFt = f.rightClearFt = 300;
    f.levelNeedFt = 700;
    for (int i = 0; i < 20 * 5; i++) f.step(.05f);
    f.groundAhead = false;
    f.levelClearFt = 750;
    for (int i = 0; i < 20 * 20; i++) f.step(.05f);
    CHECK(f.fd.escape == FlightDirector::EscapeClimb);
    f.levelClearFt = 820;
    for (int i = 0; i < 20 * 6; i++) f.step(.05f);
    CHECK(!f.fd.escaping());
  }
  // A turn nobody flies: the aircraft stays on 090 and the ground clears. Not over at 29 s; over after 30,
  // and the heading selected is the one the aircraft is on, not the reversed one it never reached.
  {
    Flown f;
    f.fd.engage(f.inputs());
    f.groundAhead = true;
    f.climbClearFt = 40, f.leftClearFt = 20, f.rightClearFt = 500;
    f.step(.05f);
    CHECK(f.fd.escape == FlightDirector::EscapeTurn);
    FdInputs in = f.inputs();
    in.groundAhead = false;
    in.levelClearFt = 600;
    for (int i = 0; i < 20 * 29; i++) f.fd.update(in, .05f, 200000 + i * 50);
    CHECK(f.fd.escape == FlightDirector::EscapeTurn && near(f.fd.bankTarget, FlightDirector::escapeBank, .5f));
    for (int i = 0; i < 20 * 2; i++) f.fd.update(in, .05f, 230000 + i * 50);
    CHECK(!f.fd.escaping() && f.fd.lateral == FlightDirector::Heading && f.fd.selectedHeading == 90);
  }
  // The heading lost in a turn: wings level, not back onto the leg, and the turn cannot be judged round.
  {
    Flown f;
    f.fd.engage(f.inputs());
    CHECK(f.fd.selectNav(f.inputs()));
    f.north = .5;  // Half a mile left of the leg: NAV alone would bank right to come back.
    f.groundAhead = true;
    f.climbClearFt = 40, f.leftClearFt = 500, f.rightClearFt = 20;
    f.step(.05f);
    CHECK(f.fd.escape == FlightDirector::EscapeTurn && f.fd.escapeSide == -1);
    FdInputs in = f.inputs();
    in.heading = NAN;
    for (int i = 0; i < 20 * 8; i++) f.fd.update(in, .05f, 300000 + i * 50);
    CHECK(f.fd.escape == FlightDirector::EscapeTurn && near(f.fd.bankTarget, 0, .5f));
  }
  // A glide declared and the airspeed lost, so the bars hold a pitch: still no climb. Flat ground asks
  // for nothing, and a turn with the room is flown without the nose coming up for a climb there is no
  // engine for.
  {
    Flown f;
    f.engineOut = true;
    f.fd.engage(f.inputs());
    FdInputs in = f.inputs();
    in.iasKt = NAN;
    in.groundAhead = true;
    in.climbClearFt = -200, in.leftClearFt = -190, in.rightClearFt = -210;
    for (int i = 0; i < 20 * 5; i++) f.fd.update(in, .05f, 400000 + i * 50);
    CHECK(!f.fd.escaping());
    float pitchBefore = f.fd.pitchTarget;
    int altitudeBefore = f.fd.selectedAltitude;
    in.leftClearFt = 400;
    for (int i = 0; i < 20 * 5; i++) f.fd.update(in, .05f, 410000 + i * 50);
    CHECK(f.fd.escape == FlightDirector::EscapeTurn && f.fd.escapeSide == -1 && f.fd.bankTarget < -15);
    CHECK(f.fd.pitchTarget <= pitchBefore + .5f);
    in.groundAhead = false;
    for (int i = 0; i < 180; i++) in.heading = fmodf(in.heading - 1 + 360, 360), f.fd.update(in, .05f, 415000 + i * 50);
    for (int i = 0; i < 20 * 6; i++) f.fd.update(in, .05f, 425000 + i * 50);
    CHECK(near(in.heading, 270, .1f) && !f.fd.escaping() && f.fd.selectedAltitude == altitudeBefore);
  }
  // Gliding: the turn only, still at the glide speed.
  {
    Flown f;
    f.energy = true;
    f.glideKt = 88;
    f.fd.engage(f.inputs());
    CHECK(f.fd.selectGlide(f.inputs()));
    f.groundAhead = true;
    f.climbClearFt = -100, f.leftClearFt = 250, f.rightClearFt = NAN;
    for (int i = 0; i < 20 * 3; i++) f.step(.05f);
    CHECK(f.fd.escape == FlightDirector::EscapeTurn && f.fd.escapeSide == -1);
    CHECK(f.fd.vertical == FlightDirector::Glide && f.fd.speedTarget == 88 && f.fd.bankTarget < -15);
  }
  // Nothing set at all: the escape is armed all the same. The climb straight on, wings level, at the climb
  // speed; the half turn when the climb does not clear. Over, it leaves nothing set behind it.
  {
    Flown f;
    f.energy = true;
    f.bank = 12;
    for (int i = 0; i < 20 * 2; i++) f.step(.05f);
    CHECK(!f.fd.on && !f.fd.escaping());
    f.groundAhead = true;
    f.climbClearFt = 400, f.leftClearFt = 300, f.rightClearFt = 300;
    float top = f.altitude;
    for (int i = 0; i < 20 * 40; i++) {
      f.step(.05f);
      CHECK(f.fd.on && f.fd.escape == FlightDirector::EscapeClimb);
      top = fmaxf(top, f.altitude);
    }
    CHECK(near(f.bank, 0, 1) && f.fd.speedTarget == 88 && top > 4200);
    f.groundAhead = false;
    for (int i = 0; i < 20 * 6; i++) f.step(.05f);
    CHECK(!f.fd.escaping() && !f.fd.on && !f.fd.lateralSet() && !f.fd.verticalSet());
  }
  {
    Flown f;
    f.energy = true;
    for (int i = 0; i < 20 * 2; i++) f.step(.05f);
    f.groundAhead = true;
    f.climbClearFt = 40, f.leftClearFt = 20, f.rightClearFt = 500;
    float endedOn = NAN;  // The heading when it ends: with nothing set after it, the box asks for nothing more.
    for (int i = 0; i < 20 * 60 && !std::isfinite(endedOn); i++) {
      f.step(.05f);
      if (i == 20 * 25) f.groundAhead = false;
      if (i > 20 * 25 && !f.fd.escaping()) endedOn = f.heading;
    }
    CHECK(near(endedOn, 270, 10) && f.worstBank > 25 && f.worstBank <= FlightDirector::escapeBank + .01f);
    CHECK(!f.fd.on && !f.fd.lateralSet() && !f.fd.verticalSet());
  }

  // Proves ALR-194.
  // A turn flown round with the ground still ahead on the heading it came out on, and room to the side then:
  // after 2 s another half turn, to that side. Never another side or heading before the first is round.
  {
    Flown f;
    f.fd.engage(f.inputs());
    f.groundAhead = true;
    f.climbClearFt = 5, f.leftClearFt = 2, f.rightClearFt = 400;
    for (int i = 0; i < 20; i++) f.step(.05f);
    CHECK(f.fd.escape == FlightDirector::EscapeTurn && f.fd.escapeSide == 1 && near(f.fd.escapeHeading, 270, 1));
    uint32_t firstAt = f.fd.escapeAt;
    f.leftClearFt = 600, f.rightClearFt = -100;  // Midway, the left is the better: the turn goes on right.
    for (int i = 0; i < 20 * 25; i++) {
      f.step(.05f);
      CHECK(f.fd.escapeSide == 1 && f.fd.escapeAt == firstAt && f.fd.bankTarget > -1);
    }
    float roundAt = NAN;
    for (int i = 0; i < 20 * 20 && f.fd.escapeAt == firstAt; i++) {
      f.step(.05f);
      if (!std::isfinite(roundAt) && fabsf(remainderf(f.heading - 270, 360)) < 10) roundAt = i * .05f;
    }
    CHECK(f.fd.escaping() && f.fd.escapeSide == -1 && near(f.fd.escapeHeading, 90, 12));
    CHECK(std::isfinite(roundAt));
  }
  // The heading's frame stepping 150 degrees in a frame halfway round (the compass coming good): the turn
  // still ends on the heading it began on, reversed, as the aircraft flies it, not as the old frame had it.
  {
    Flown f;
    f.fd.engage(f.inputs());
    f.groundAhead = true;
    f.climbClearFt = 5, f.leftClearFt = 2, f.rightClearFt = 400;
    for (int i = 0; i < 20; i++) f.step(.05f);
    float offset = 0, trueStart = f.heading;
    f.groundAhead = false;
    float clearS = 0;
    while (f.fd.escaping() && clearS < 120) {
      FdInputs in = f.inputs();
      in.heading = fmodf(f.heading + offset + 360, 360);
      f.fd.update(in, .05f, f.now);
      f.now += 50;
      float move = (f.fd.bankTarget - f.bank) * .05f, most = .5f;
      f.bank += move > most ? most : move < -most ? -most : move;
      f.heading = fmodf(f.heading + 57.29578f * 9.80665f * tanf(f.bank * .0174533f) / (f.tas * .514444f) * .05f + 360, 360);
      clearS += .05f;
      if (offset == 0 && fabsf(remainderf(f.heading - trueStart, 360)) > 90) offset = 150;
    }
    CHECK(offset == 150 && !f.fd.escaping() && near(f.heading, fmodf(trueStart + 180, 360), 12));
  }
  // An aircraft that cannot climb at full power at the climb speed: the bars hold the speed no lower than 1.2
  // times the stall and never hunt about it (pitch reversals), level at the least while there is speed to give.
  for (float trim : {75.f, 65.f}) {
    Flown f;
    f.energy = true, f.trimKt = trim, f.tas = 100;
    f.fd.engage(f.inputs());
    f.groundAhead = true;
    f.climbClearFt = 400;
    float lo = 1e9f, hi = -1e9f, slow = 1e9f;
    for (int i = 0; i < 20 * 120; i++) {
      FdInputs in = f.inputs();
      in.stallKt = 66;
      f.fd.update(in, .05f, f.now);
      f.now += 50;
      auto chase = [&](float& value, float target, float most) {
        float move = target - value;
        value += move > most * .05f ? most * .05f : move < -most * .05f ? -most * .05f : move;
      };
      chase(f.pitch, f.fd.pitchTarget, 3);
      f.path += (f.pitch - 2 - f.path) * .05f / 2.0f;
      f.vs = f.tas * 101.269f * tanf(f.path * .0174533f);
      f.altitude += f.vs * .05f / 60;
      f.tas += ((f.trimKt - f.tas) * .05f - 19.07f * sinf(f.path * .0174533f)) * .05f;
      if (i > 20 * 60) lo = fminf(lo, f.fd.pitchTarget), hi = fmaxf(hi, f.fd.pitchTarget), slow = fminf(slow, f.tas);
    }
    CHECK(hi - lo < 1 && slow >= 1.2f * 66 - .5f);
  }

  // TERRAIN N/A: a caution, under GPS LOST, over the height calls.
  PanelAlerts alerts;
  AlertInputs a;
  a.terrainUnavailable = true;
  alerts.update(a, 1000);
  CHECK(is(alerts.text, "TERRAIN N/A") && alerts.level == PanelAlerts::Caution);
  a.gpsLost = true;
  alerts.update(a, 1100);
  CHECK(is(alerts.text, "GPS LOST"));
  a.gpsLost = false;
  a.cautionAheadS = 30;  // The path ahead says more than its absence.
  alerts.update(a, 1200);
  alerts.update(a, 1500);
  CHECK(is(alerts.text, "TERRAIN"));
}

// The escape and the alert that says why, as the panel runs them each frame (PanelActions.h): the director
// from the alerts of the frame before, then the alerts with the escape it flies, then the voice. Every frame,
// the box escaping has TERRAIN, OBSTACLE or PULL UP on screen, or a live caution standing over the one the
// escape carries; and the caution is carried only while the escape is flown.
struct EscapeAndAlert {
  Flown f;
  PanelAlerts alerts;
  AlertVoice voice;
  AlertInputs a;
  std::vector<std::string> said;
  int frames = 0;
  void step(float dt = .05f) {
    f.groundAhead = alerts.groundAhead;
    f.groundWatched = alerts.groundWatched;
    f.step(dt);
    a.escaping = f.fd.escaping();
    alerts.update(a, f.now);
    if (f.fd.escaping() && !alerts.groundWatched) {  // As the panel ends it, in the same frame.
      f.fd.endEscape(f.inputs(), f.now, false);
      f.fd.settle();
    }
    bool cut;
    if (const char* p = voice.update(alerts.text, alerts.level, false, f.now, cut, alerts.easing, alerts.carried))
      said.push_back(p);
    bool ground = is(alerts.text, "TERRAIN") || is(alerts.text, "OBSTACLE") || is(alerts.text, "PULL UP");
    bool over = alerts.text && alerts.level == PanelAlerts::Caution && !alerts.carried && !ground;
    CHECK(!f.fd.escaping() || ground || over);
    CHECK(!alerts.carried || (f.fd.escaping() && is(alerts.text, "TERRAIN")));
    frames++;
  }
  void fly(float seconds) {
    for (int i = 0; i < int(seconds * 20); i++) step();
  }
  int times(const char* phrase) const {
    int n = 0;
    for (auto& p : said) n += p == phrase;
    return n;
  }
};
void escapeAlertChecks() {
  // Proves ALR-189, ALR-190.
  // The climb with nothing set: TERRAIN, and the escape the frame after. The look-ahead clear, the climb not
  // yet where level flight keeps en route's 700 ft and 100 more: TERRAIN carried, the same banner, not said
  // again however long. The ground ahead again: said at once. Level flight keeping it for 5 s: the escape and
  // the banner end in the same frame.
  {
    EscapeAndAlert e;
    e.a.cautionAheadS = 30;
    e.f.climbClearFt = 400, e.f.leftClearFt = e.f.rightClearFt = 100;
    e.f.levelClearFt = 300, e.f.levelNeedFt = 700;
    e.fly(1);
    CHECK(e.f.fd.escaping() && e.f.fd.escape == FlightDirector::EscapeClimb && !e.f.fd.lateralSet());
    CHECK(is(e.alerts.text, "TERRAIN") && !e.alerts.carried && e.times("TERRAIN") == 1);
    e.a.cautionAheadS = NAN;
    e.fly(30);
    CHECK(e.f.fd.escaping() && e.alerts.carried && is(e.alerts.text, "TERRAIN") && e.times("TERRAIN") == 1);
    // The altitude the line climbs to: where level flight would keep 800 ft over the ground.
    CHECK(near(e.f.fd.escapeLevelFt, e.f.altitude + 800 - 300, 20));  // The altitude of the frame before.
    e.a.cautionAheadS = 30;
    e.fly(.5f);
    CHECK(!e.alerts.carried && e.times("TERRAIN") == 2);
    e.a.cautionAheadS = NAN;
    e.fly(3);
    CHECK(e.alerts.carried && e.times("TERRAIN") == 2);
    e.f.levelClearFt = 900;
    while (e.f.fd.escaping() && e.frames < 4000) {
      CHECK(is(e.alerts.text, "TERRAIN"));
      e.step();
    }
    CHECK(!e.f.fd.escaping() && !e.alerts.text && !e.f.fd.on && e.times("TERRAIN") == 2);
  }
  // The half turn under PULL UP, a heading set: PULL UP said; the ground ahead clear at once, TERRAIN carried
  // and not said, until the turn is round and clear for 5 s, when both end together and the reversed heading
  // is the selected one.
  {
    EscapeAndAlert e;
    e.f.fd.engage(e.f.inputs());
    e.a.warningAheadS = 10;
    e.f.climbClearFt = 5, e.f.leftClearFt = 2, e.f.rightClearFt = 400;
    e.fly(1);
    CHECK(e.f.fd.escaping() && e.f.fd.escape == FlightDirector::EscapeTurn && e.f.fd.escapeSide == 1);
    CHECK(is(e.alerts.text, "PULL UP") && e.times("PULL UP") >= 1);
    e.fly(7);  // Into the turn under the warning.
    CHECK(is(e.alerts.text, "PULL UP") && e.f.fd.escaping());
    e.a.warningAheadS = NAN;
    e.step();
    CHECK(e.alerts.carried && is(e.alerts.text, "TERRAIN"));
    while (e.f.fd.escaping() && e.frames < 4000) e.step();
    CHECK(!e.f.fd.escaping() && !e.alerts.text && e.times("TERRAIN") == 0);
    CHECK(e.f.fd.lateral == FlightDirector::Heading && near(e.f.fd.selectedHeading, 270, 2));
  }
  // A sink rate's PULL UP is not the ground ahead: no escape, and no TERRAIN carried after it. The path
  // ahead's caution under it still begins one.
  {
    EscapeAndAlert e;
    e.f.climbClearFt = 400, e.f.levelClearFt = 300, e.f.levelNeedFt = 700;
    e.a.height = 1000, e.a.sinkFpm = 4000;  // Mode 1's PULL UP: 2,200 fpm at 1,000 ft.
    bool terrainSeen = false;
    for (int i = 0; i < 60; i++) {
      e.step();
      CHECK(!e.f.fd.escaping());
      terrainSeen |= is(e.alerts.text, "TERRAIN");
    }
    CHECK(is(e.alerts.text, "PULL UP") && e.alerts.sinking == PanelAlerts::Pull && !e.alerts.groundAhead);
    e.a.sinkFpm = 0;
    for (int i = 0; i < 100; i++) {
      e.step();
      CHECK(!e.f.fd.escaping() && !e.alerts.carried);
      terrainSeen |= is(e.alerts.text, "TERRAIN");
    }
    CHECK(!terrainSeen && !e.alerts.text);
    e.a.sinkFpm = 4000, e.a.cautionAheadS = 30;
    e.fly(1);
    CHECK(is(e.alerts.text, "PULL UP") && e.alerts.groundAhead && e.f.fd.escaping());
  }
  // Proves ALR-193.
  // The look-ahead told lost (TERRAIN N/A) with no laser standing in: nothing watches the ground, and the escape
  // and its carried caution end in the frame it is told. With the laser standing in, the escape it began goes on.
  for (bool laser : {false, true}) {
    EscapeAndAlert e;
    e.f.climbClearFt = 400, e.f.levelClearFt = 300, e.f.levelNeedFt = 700;
    e.a.cautionAheadS = 30;
    e.fly(1);
    e.a.cautionAheadS = NAN;
    e.fly(2);
    CHECK(e.f.fd.escaping() && e.alerts.carried);
    e.a.terrainLost = true, e.a.lookAheadBlind = true;
    if (laser) e.a.laserFt = 900;
    e.step();
    CHECK(e.f.fd.escaping() == laser && e.alerts.carried == laser && e.alerts.groundWatched == laser);
  }
  // A live caution over the carried one: BANK ANGLE is shown, and the carried TERRAIN after it, unsaid.
  {
    EscapeAndAlert e;
    e.a.cautionAheadS = 30;
    e.f.climbClearFt = 400, e.f.levelClearFt = 300, e.f.levelNeedFt = 700;
    e.fly(1);
    e.a.cautionAheadS = NAN;
    e.fly(5);
    CHECK(e.alerts.carried);
    e.a.roll = 52, e.a.pitch = 0;
    e.step();
    CHECK(is(e.alerts.text, "BANK ANGLE") && !e.alerts.carried && e.f.fd.escaping());
    e.a.roll = 0;
    e.step();
    CHECK(is(e.alerts.text, "TERRAIN") && e.alerts.carried && e.times("TERRAIN") == 1);
  }
  // The terrain alerts inhibited: nothing could carry the escape's alert, and the escape ends with it, in the
  // same frame, without its green ring's end of a turn flown; with the inhibit, none is begun.
  {
    EscapeAndAlert e;
    e.a.cautionAheadS = 30;
    e.f.climbClearFt = 400, e.f.levelClearFt = 300, e.f.levelNeedFt = 700;
    e.fly(1);
    e.a.cautionAheadS = NAN;
    e.fly(5);
    CHECK(e.alerts.carried);
    e.a.terrainInhibit = true;
    e.step();
    CHECK(!e.f.fd.escaping() && !e.alerts.text);
    e.fly(5);
    CHECK(!e.f.fd.escaping());
    // The glide's landing too: an escape turn over the field never runs on into it.
    e.a.terrainInhibit = false;
    e.a.cautionAheadS = 30;
    e.fly(1);
    CHECK(e.f.fd.escaping());
    e.a.glideLanding = true;
    e.step();
    CHECK(!e.f.fd.escaping() && !e.alerts.carried);  // TERRAIN's own second's hold, then nothing.
    e.fly(2);
    CHECK(!e.f.fd.escaping() && !e.alerts.text);
  }
}

// The director never asks for a pitch that raises a pitch alert, with the alert's 2° of hysteresis to spare.
static_assert(FlightDirector::lowestPitch >= 2.5f - PanelAlerts::pitchLowDeg, "the bar may ask for PITCH LOW");
static_assert(FlightDirector::highestPitch <= PanelAlerts::pitchHighDeg - 2.5f, "the bar may ask for PITCH HIGH");

// ---- The edges of the alert rules ------------------------------------------------------------
// Each documented threshold, hold and hysteresis met from both sides, and each input the alert rules take
// that no other check feeds (the laser's closure, the airspeed against GPS, the accelerometer along the
// nose, the take-off flap). Every check here was written for a change to a rule that all the other checks
// and the CI flights let through: tools/mutate.py, docs/systems/simulator.md#mutation-testing.
void alertRuleEdges() {
  // OVERSPEED at V_NE, cleared 2 kt under it: 1.5 kt under is still a warning, 2.5 kt under is not.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0, in.cautionKt = 130, in.neverExceedKt = 172;
    in.ias = 172;
    a.update(in, 1000);
    CHECK(is(a.text, "OVERSPEED"));
    in.ias = 170.5f;
    a.update(in, 1100);
    CHECK(is(a.text, "OVERSPEED"));
    in.ias = 169.5f;
    a.update(in, 1200);
    CHECK(is(a.text, "CAUTION SPEED"));
  }
  // Mode 1 held: down to 90 % of its rate, and 100 ft over its top. SINK RATE's top is 5,500 ft.
  {
    auto heldAt = [](float height) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0;
      in.height = 5400, in.sinkFpm = 12500;
      a.update(in, 1000);
      a.update(in, 1300);
      CHECK(is(a.text, "SINK RATE"));
      in.height = height;
      a.update(in, 1400);
      return is(a.text, "SINK RATE") && a.sinking == PanelAlerts::Sink;
    };
    CHECK(heldAt(5590) && !heldAt(5610));
  }
  // The look-ahead's seconds (Table G): PULL UP within 20 s of the warning's line or 40 s of the climb-out
  // no longer clearing, TERRAIN within 40 s of the caution's or 60 s of the climb-out's. Once up, each is
  // held to 25 s, 45 s and 65 s.
  {
    auto raised = [](float cautionS, float warningS, float imminentS) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0, in.aheadSpeed = 60;
      in.cautionAheadS = cautionS, in.warningAheadS = warningS, in.imminentAheadS = imminentS;
      a.update(in, 1000);
      a.update(in, 1300);
      return a.text;
    };
    CHECK(is(raised(NAN, 19, NAN), "PULL UP") && !is(raised(NAN, 21, NAN), "PULL UP"));
    CHECK(is(raised(NAN, NAN, 38), "PULL UP") && is(raised(NAN, NAN, 42), "TERRAIN"));
    CHECK(is(raised(38, NAN, NAN), "TERRAIN") && !raised(42, NAN, NAN));
    CHECK(is(raised(NAN, NAN, 58), "TERRAIN") && !raised(NAN, NAN, 62));
    // Held: raised, then the seconds move out past the raising line but inside the holding one.
    auto held = [](float cautionS, float warningS, float imminentS, float laterCautionS, float laterWarningS,
                   float laterImminentS) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0, in.aheadSpeed = 60;
      in.cautionAheadS = cautionS, in.warningAheadS = warningS, in.imminentAheadS = imminentS;
      a.update(in, 1000);
      a.update(in, 1300);
      in.cautionAheadS = laterCautionS, in.warningAheadS = laterWarningS, in.imminentAheadS = laterImminentS;
      a.update(in, 1400);
      a.update(in, 4000);  // Past the caution's second of none and keepUp's 2 s.
      return a.text;
    };
    CHECK(is(held(NAN, 15, NAN, NAN, 24, NAN), "PULL UP") &&
          !is(held(NAN, 15, NAN, NAN, 27, NAN), "PULL UP"));
    CHECK(is(held(NAN, NAN, 35, NAN, NAN, 39), "PULL UP"));
    CHECK(is(held(35, NAN, NAN, 44, NAN, NAN), "TERRAIN") && !held(35, NAN, NAN, 47, NAN, NAN));
    CHECK(is(held(NAN, NAN, 55, NAN, NAN, 64), "TERRAIN") && !held(NAN, NAN, 55, NAN, NAN, 67));
    // Held, the seconds count at the speed it was raised at: they are a distance. Raised at 60 m/s 35 s
    // out, the aircraft slowing to 30 m/s puts the same ridge 80 s off at the new speed, 40 s at the old.
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0, in.aheadSpeed = 60, in.cautionAheadS = 35;
    a.update(in, 1000);
    a.update(in, 1300);
    CHECK(is(a.text, "TERRAIN"));
    for (uint32_t t = 1400; t <= 6000; t += 100) {
      in.aheadSpeed = 30, in.cautionAheadS = 80;
      a.update(in, t);
      CHECK(is(a.text, "TERRAIN"));
    }
    in.cautionAheadS = 100;  // 50 s at the old speed: past the hold.
    a.update(in, 6100);
    a.update(in, 9000);
    CHECK(!a.text);
  }
  // The laser's closure, while the look-ahead is blind: TERRAIN at 1,500 fpm or more within 35 s of the
  // ground, PULL UP at 2,000 fpm within 20 s, each held a second; nothing slower, and nothing while the
  // look-ahead sees.
  {
    auto closing = [](float fpm, float fromFt, bool blind, uint32_t ms) {
      PanelAlerts a;
      AlertInputs in;
      in.roll = in.pitch = 0, in.lookAheadBlind = blind;
      const char* worst = nullptr;
      for (uint32_t t = 100; t <= ms; t += 100) {
        in.laserFt = fromFt - fpm / 60 * t * .001f;
        a.update(in, t);
        if (a.text && (!worst || a.level == PanelAlerts::Warning)) worst = a.text;
      }
      return worst;
    };
    CHECK(is(closing(1800, 1000, true, 6000), "TERRAIN"));  // 33 s from the ground.
    CHECK(!closing(1800, 1000, false, 6000));
    CHECK(!closing(1800, 1400, true, 6000));  // 47 s from it.
    CHECK(!closing(1300, 600, true, 8000));
    CHECK(is(closing(2400, 700, true, 5000), "PULL UP"));
    CHECK(is(closing(1800, 550, true, 5000), "TERRAIN"));  // 18 s from the ground, but under 2,000 fpm.
  }
  // AIRSPEED LOW (alerting.md, Where each comes from). The factory profile's stalls: 66 kt flaps up, 60 kt
  // with landing flap; V_Y 72 kt. Flown level at 1,500 ft over the ground, flying for 6 s first.
  struct Slow {
    PanelAlerts a;
    AlertInputs in;
    uint32_t t = 0;
    Slow(float stallKt = 60) {
      in.roll = in.pitch = 0, in.stallKt = stallKt, in.altitudeFt = 3000, in.aglFt = 1500;
      in.airGround = AirGround::Airborne;
      fly(80, 6000);
    }
    // At `kt` for `ms`, or from where it is to `kt` at `ktPerS`; the accelerometer along the nose agreeing
    // when `along`.
    void fly(float kt, uint32_t ms, bool along = false, float ktPerS = 0) {
      for (uint32_t end = t + ms; t < end;) {
        t += 100;
        float step = ktPerS * .1f;
        in.ias = ktPerS ? (fabsf(kt - in.ias) <= step ? kt : in.ias + (kt > in.ias ? step : -step)) : kt;
        in.alongMps2 =
            along ? (ktPerS && in.ias != kt ? (kt > in.ias ? 1 : -1) * ktPerS * .514444f : 0) : NAN;
        a.update(in, t);
      }
    }
    bool low() const { return is(a.text, "AIRSPEED LOW"); }
  };
  {
    // Slowing, it is judged by the speed 1.5 s on, no more than 3 kt earlier: at 2 kt a second the line,
    // 65 kt, is met by 67 kt. By the airspeed's own fall, and by the accelerometer's when it has one.
    for (bool along : {false, true}) {
      Slow s;
      s.fly(75, 2000, along);
      while (s.in.ias > 66.6f && !s.low()) s.fly(60, 100, along, 2);
      CHECK(s.low() && s.in.ias > 66.5f);
    }
    // Steady at 72 kt, a gust takes the airspeed to 64.5 kt for a second and the accelerometer feels no
    // slowing: the wing did not slow, nothing is said. With no accelerometer, it is the speed itself.
    Slow s;
    s.fly(72, 30000, true);  // Long enough for the filter to have learned the accelerometer's bias.
    s.fly(64.5f, 1000, true);
    CHECK(!s.low());
    Slow bare;
    bare.fly(72, 30000);
    bare.fly(64.5f, 1000);
    CHECK(bare.low());
    // Raised, it stays up at least 3 s with the speed back: told once, not twice.
    Slow held;
    held.fly(63, 200);
    CHECK(held.low());
    held.fly(72, 2600);
    CHECK(held.low());
    held.fly(72, 600);
    CHECK(!held.low());
    // A reply or two lost, then the reading back under the line: slow again at once, the accelerometer's
    // filter started afresh rather than carried over the gap.
    Slow back;
    back.fly(80, 2000, true);
    back.fly(NAN, 2000, true);
    back.fly(63, 100, true);
    CHECK(back.low());
    // An airspeed 15 kt out from GPS and the wind is not one to warn by, though not yet IAS DISAGREE.
    Slow doubt;
    doubt.in.airspeedGapKt = -16.5f;
    doubt.fly(63, 1000);
    CHECK(!doubt.low() && !doubt.a.iasDisagree);
    doubt.in.airspeedGapKt = -13.5f;
    doubt.fly(63, 200);
    CHECK(doubt.low());
    // STALL: under V_S0 for the load, held 1 s, until 3 kt above it.
    Slow stall;
    stall.in.flapsStallKt = 54;
    stall.fly(52, 800);
    CHECK(!is(stall.a.text, "STALL"));
    stall.fly(52, 400);
    CHECK(is(stall.a.text, "STALL"));
    stall.fly(56, 500);
    CHECK(is(stall.a.text, "STALL"));
    stall.fly(58, 200);
    CHECK(!is(stall.a.text, "STALL"));
  }
  // The take-off climb, with take-off flap: judged by its stall, halfway between the two (63 kt), the line
  // 4 kt under V_Y wings level, and the loaded stall and 3 kt in a turn.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0, in.stallKt = 66, in.flapsStallKt = 60, in.vyKt = in.flownKt = 72;
    in.altitudeFt = 500, in.ias = 0, in.airGround = AirGround::Ground;
    uint32_t t = 0;
    auto fly = [&](float kt, uint32_t ms) {
      in.ias = kt;
      for (uint32_t end = t + ms; t < end;) a.update(in, t += 100);
    };
    fly(0, 1000);
    in.airGround = AirGround::Airborne, in.altitudeFt = 700, in.aglFt = 200, in.loadG = 1;
    fly(74, 6000);
    CHECK(a.takeoffFlaps && near(a.wingStallKt(in.stallKt, in.flapsStallKt), 63, .01));
    fly(69, 1000);
    CHECK(!is(a.text, "AIRSPEED LOW"));
    fly(67, 200);
    CHECK(is(a.text, "AIRSPEED LOW"));
    fly(74, 4000);
    CHECK(!a.text);
    in.loadG = 1.4f;  // 63 kt at 1.4 g is 74.5 kt: the line 77.5 kt.
    fly(76, 2500);
    CHECK(is(a.text, "AIRSPEED LOW"));
    in.loadG = 1;
    fly(78, 5000);
    CHECK(!a.text);
  }
  // IAS DISAGREE: 25 kt from what GPS and the wind make, for 3 s; cleared under 15 kt for 5 s. A gap with no
  // GPS to judge by starts the 3 s again.
  {
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0, in.ias = 100, in.stallKt = 60;
    uint32_t t = 0;
    auto fly = [&](float gapKt, uint32_t ms) {
      in.airspeedGapKt = gapKt;
      for (uint32_t end = t + ms; t < end; t += 100) a.update(in, t + 100);
    };
    fly(0, 1000);
    fly(22, 10000);
    CHECK(!a.iasDisagree);
    fly(28, 2500);
    CHECK(!a.iasDisagree);
    fly(28, 1000);
    CHECK(a.iasDisagree && is(a.text, "IAS DISAGREE"));
    fly(17, 10000);
    CHECK(a.iasDisagree);
    fly(13, 4500);
    CHECK(a.iasDisagree);
    fly(13, 1000);
    CHECK(!a.iasDisagree);
    fly(NAN, 5000);  // GPS lost: neither way.
    fly(30, 2000);
    CHECK(!a.iasDisagree);
    fly(30, 1500);
    CHECK(a.iasDisagree);
  }
}

int main() {
  alertChecks();
  alertRuleEdges();
  terrainNoticeChecks();
  altimeterSettingChecks();
  directorLaws();
  directorFlown();
  guidanceCues();
  targetChecks();
  legChecks();
  gpsChecks();
  skyChecks();
  positionChecks();
  glideChecks();
  terrainClearanceChecks();
  prematureChecks();
  drivingChecks();
  flightTimeChecks();
  escapeChecks();
  escapeAlertChecks();
  std::puts("Alerts, flight director, legs, GPS, sky, position, glide, terrain clearance, premature descent, "
            "escape and flight time checks passed.");
}
