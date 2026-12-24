#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "TerrainClearance.h"

// Airborne or on the ground, from what the panel measures. Airborne is flying speed and height together:
// the airspeed or the groundspeed over the flying speed, and more than 10 ft above the ground by the height
// the AGL box shows, the laser's or GPS over the terrain. Speed alone is the take-off roll, and height alone
// is a panel carried up a ladder. Slow but 100 ft or more up is still in the air: only slow near the
// ground, or slow with no height, is the ground. The blackbox notes each change, a lift-off arms DON'T SINK
// (PanelAlerts::updateDontSink) and the look-ahead's take-off phase (Terrain.h), and terrain
// availability is told only while airborne (TerrainNotice, below).
//
// The flying speed is the aircraft's: 10 % under its stall speed with landing flap, the slowest it can fly
// (VS0, from the aircraft profile, PanelState.h), so a short-field lift-off or a float in the flare at the
// edge of the stall still counts as flight. 54 kt in the factory profile. 50 kt until a profile is given.
// A change has to hold for a second, and coming back to the ground takes a little more than leaving it
// did (5 kt under the flying speed, 5 ft), so a float in the flare or a reading on the line does not flip
// it back and forth. What cannot be told, with the height missing or both speeds, keeps the last answer.
struct AirGround {
  enum State : uint8_t { Unknown, Ground, Airborne };
  static constexpr float heightFt = 10, groundFt = 5;  // Airborne above 10 ft; no longer at or below 5 ft.
  static constexpr float slowGroundFt = 100;           // Slower than flying speed is the ground below this.
  static constexpr float belowStall = .9f, landedBelowKt = 5;
  static constexpr uint32_t dwellMs = 1000;
  float flyingKt = 50;  // Airborne above it; no longer at or below `landedBelowKt` under it.
  State state = Unknown, candidate = Unknown;
  uint32_t candidateAt = 0;

  // The flying speed for a stall speed with landing flap, knots.
  static float flyingSpeedKt(float flapsStallKt) { return belowStall * flapsStallKt; }

  // NAN for whatever is not known.
  void update(float iasKt, float gsKt, float aglFt, uint32_t now) {
    bool flying = state == Airborne;
    bool anySpeed = isfinite(iasKt) || isfinite(gsKt), height = isfinite(aglFt);
    float fastest = fmaxf(isfinite(iasKt) ? iasKt : 0, isfinite(gsKt) ? gsKt : 0);
    bool fast = anySpeed && fastest > (flying ? flyingKt - landedBelowKt : flyingKt),
         high = height && aglFt > (flying ? groundFt : heightFt);
    // Slow alone is the ground only near it: a stall reads under the flying speed too, and one at 300 ft is
    // not a landing, nor its recovery a take-off from there. Near covers a height that reads tens of feet
    // on the runway, GPS over a terrain store's ground that far out; without a height, slow is the ground.
    bool near = !height || aglFt < slowGroundFt;
    State seen = fast && high                                       ? Airborne
                 : (anySpeed && !fast && near) || (height && !high) ? Ground
                                                                    : Unknown;
    if (seen == Unknown || seen == state) {
      candidate = state;
      return;
    }
    if (seen != candidate) candidate = seen, candidateAt = now;
    if (state == Unknown || now - candidateAt >= dwellMs) state = seen;
  }
};

// No attitude alert on the ground and not moving: PITCH UP, the rolls, UNUSUAL ATTITUDE, BANK ANGLE, PITCH
// HIGH and PITCH LOW are for an aircraft in the air, and a unit on the ground is tilted by hands, fitting and
// levelling it. Quiet only when the ground is known and so is the stop: the air-ground state is the ground
// and GPS reads under 5 kt, or the panel is driving, a car that never flies. Whatever cannot be told (no fix,
// the state unknown) leaves them on: a blocked pitot with GPS lost reads as the ground and must not quiet an
// upset. On the road test a panel being levelled in its mount said PITCH UP thirty times in
// 26 s, each one closing the Settings page the level is set on.
inline bool parkedForAttitude(bool driving, AirGround::State state, float gsKt) {
  return driving || (state == AirGround::Ground && isfinite(gsKt) && gsKt < 5);
}

// GPS altitude against the altimeter. The terrain alerts trust GPS altitude and the pilot flies the
// altimeter, so a steady difference between the two is worth telling, and which of the two is wrong
// decides what is told. The altimeter is wrong far more often than GPS: a setting not updated since the
// last field, or one turned a few hundredths off. That is a difference that holds still. A GPS fault is
// one that moves, or one so large that no altimeter setting the weather gives would explain it.
// The whole rule, with its error budget, is docs/systems/sensors.md, "The altimeter setting check".
//   Setting:  what the altimeter would read with the right setting is worked out from GPS altitude, with
//             the outside air's temperature from the pod's SHT41 taken into it: an altimeter assumes the
//             standard day's air between the station its setting is from and the aircraft, and reads high
//             in cold air by the column's temperature off standard over its absolute temperature (about 4 %
//             of the height above the station for every 10 degrees C). The deviation measured at the
//             aircraft is taken for the whole column, and the station is the field (`fieldFt`): the
//             nearest aerodrome. The 30 s mean of what is left (`steadyFt`) against an error budget
//             (`limitFt`): 35 ft for the sensor, the geoid and the setting's hundredths; twice the
//             receiver's vertical accuracy; 15 degrees C of the column's mean temperature (5 % of the
//             height above the field) for what one reading at the aircraft cannot know of the air below,
//             or 15 % with no temperature measured, as on a day 37 degrees off standard; the station's
//             elevation up to 500 ft from the field's, as near the field as the aircraft is high; and
//             the car's static error, driving. Over the budget, the altimeter's setting is the likely
//             fault: CHECK ALTIMETER, an advisory said once. It clears at 70 % of the budget, with a new
//             setting, or once the pilot has seen it on the altimeter card (acknowledge) until the
//             difference moves by the budget again.
//             An error the size of the budget can be the budget's own; one over twice it cannot. So no
//             advisory comes from a right setting while the budget's assumptions hold, and one always
//             comes for a setting that puts the altimeter out by more than twice the budget.
//   Suggested: the setting that would put the altimeter on the corrected GPS altitude, offered (`suggested`)
//             only when it is good to 0.10 inHg: the budget as a setting is within it, a second static
//             source reports and agrees with the tape's, and nothing is held for a fast climb. Else
//             the advisory says how far the altimeter reads off, and offers no setting.
//   Silent:   not judged, no advisory and no setting, and the 30 s start again once it can judge (`why`):
//             jamming or spoofing reported, fewer than 6 satellites, a PDOP over 3, the two static
//             sources apart (ALT DISAGREE, a port found stuck, or apart from their learned offset:
//             StaticPair), or the altimeter at or above 18,000 ft, where the setting is 29.92 by rule.
//             Climbing or descending faster than 1,000 ft a minute holds what was decided: the
//             altimeter's lag and the GPS's part at that rate.
//   Doubted:  GPS altitude is not used (TERRAIN N/A, no height alerts), and the setting's 30 s start
//             again once it is trusted, while either holds:
//     Implausible: the setting that would put the altimeter on GPS altitude, after the receiver's
//                  accuracy twice over and 15 % of the height for the temperature (37 degrees off
//                  standard), is outside 28.00 to 31.00 inHg, which no ordinary weather sets.
//     Growing:     the difference has moved by more than 150 ft, plus the receiver's accuracy, plus
//                  15 % of the climb or descent, over the last 30 s.
//     Moved:       it grew, and has not come back within the old setting limit of where it was before
//                  (`doubtLimitFt`), nor to within its floor (50 ft) of the altimeter.
//                  Between two settings the altimeter does not jump, so a difference that jumped and then
//                  holds still is GPS (or the static port), never the setting: it is not blamed on the
//                  setting after its 30 s, nor after a new setting, which moves where it was by as much
//                  as it moves the altimeter.
//   Settling: while the receiver's stated vertical accuracy is worse than the setting's floor (50 ft), no
//             history is kept and neither the setting nor a growth is judged; the 30 s start once it is better.
// Provisional: no public figure gives these limits, and the blackbox keeps both altitudes and the
// receiver's estimate to set them from.
// A static port in a car's airflow is not a surveyed one. On the road test, the pod on the
// outside of a car, the altimeter read 14 ft under GPS standing, 44 ft over it at 40 to 55 kt and 59 ft over at
// 55 to 70 kt: suction on the port of about 0.45 of the dynamic pressure, which said CHECK ALTIMETER four times
// with settings from 29.66 to 29.78 as the speed came and went. Driving, half the dynamic pressure's height at
// the groundspeed is allowed for it: V squared over 2 g, 81 ft at 60 kt. An aircraft's port gets none: its error
// is to be measured in flight and corrected, not allowed for (docs/systems/alerting.md, Gaps).
inline float carStaticErrorFt(float groundspeedKt) {
  if (!isfinite(groundspeedKt)) return 0;
  float v = groundspeedKt * .514444f;
  return .5f * v * v / (2 * 9.80665f) * 3.28084f;
}
// What the setting check judges by besides the two altitudes. A figure not given (NAN, -1) is not judged:
// the desktop checks leave out what they do not test; the panel gives all of them.
struct SettingEvidence {
  float outsideC = NAN;       // The still air's temperature from the pod's SHT41. NAN without one.
  float verticalFpm = NAN;    // The tape's vertical speed.
  int satellites = -1;        // Used in the fix.
  float pdop = NAN;           // The fix's position dilution: 0 or less is none given, and fails.
  bool interference = false;  // The receiver reports jamming or spoofing.
  bool secondStatic = true;   // A second static source reports and is compared with the tape's.
  bool staticsAgree = true;   // No ALT DISAGREE, no port found stuck, and the two within their learned offset.
};
struct GpsAltitudeCheck {
  static constexpr float settingFloorFt = 50, settingShare = .15f, settingClear = .7f;
  static constexpr float doubtShare = .15f, growthFt = 150;
  // The error budget (docs/systems/sensors.md, "The altimeter setting check"): what is not GPS's, the
  // column's temperature the reading at the aircraft cannot know, and how far the station may be.
  static constexpr float budgetFloorFt = 35, columnC = 15, stationFt = 500, maxDeviationC = 50;
  static constexpr int minSatellites = 6;
  static constexpr float maxPdop = 3, transitionFt = 18000, quietFpm = 1000;
  static constexpr int suggestHundredths = 10;  // The setting is offered when good to this.
  static constexpr int lowestSetting = 2800, highestSetting = 3100;  // Hundredths of an inch of mercury.
  static constexpr int plausibleSlack = 5;                           // Hundredths, to clear `implausible`.
  // On screen 20 s: at 4 s it was gone before it was read (road test), and it is not said again.
  static constexpr uint32_t sampleMs = 5000, sayMs = 20000;
  static constexpr int samples = 7;  // 30 s, end to end.
  // Why the setting is not judged now.
  enum Silence : uint8_t { Judging, Settling, Interference, FewSatellites, Geometry, StaticsApart, AboveTransition, Doubted };
  // A sample's place in the setting's judgement: judged, held for a fast climb, or not judged.
  enum Gate : uint8_t { Judged, Quiet, Blind };
  float differenceFt = NAN;    // GPS less the altimeter now. NAN when not compared.
  float correctedFt = NAN;     // What the altimeter would read on the right setting, less what it reads.
  float steadyFt = NAN;        // Its mean over the last 30 s, once there are 30 s of it.
  float limitFt = NAN;         // The setting's error budget now.
  float doubtLimitFt = NAN;    // The setting limit the doubt of GPS judges a move back by.
  float deviationC = NAN;      // The air's temperature off standard taken, NAN when none is.
  bool implausible = false, growing = false, moved = false;
  float movedFromFt = NAN;     // While `moved`: the difference before it grew.
  bool settingOff = false;     // The altimeter's setting is the likely fault, by `limitFt`.
  int impliedSetting = 0;      // The setting that GPS altitude implies, hundredths; 0 when not compared.
  int suggested = 0;           // While `settingOff` and good to 0.10 inHg: that setting, to a hundredth.
  int suggestBound = 0;        // While `settingOff`: how far that setting may be out, hundredths.
  // The altimeter card's GPS setting, shown whenever there is a GPS altitude, judged or not (SNS-166): the
  // setting that would put the altimeter on the corrected GPS altitude now, steadied over about 3 s and moved
  // only once it is 0.7 of a hundredth from what is shown. It does not hang on the setting in use, so setting
  // it does not move it. `cardBound` is how far it may be out: the error budget as a setting. 0 with no GPS
  // altitude.
  float cardSettingF = NAN;
  int cardSetting = 0, cardBound = 0;
  Silence why = Judging;
  float acknowledgedFt = NAN;  // `steadyFt` when the pilot last saw the advisory on the altimeter card.
  // The advisory, said once for each time it begins: owed until it has been on screen for `sayMs`.
  bool owed = false;
  uint32_t shownMs = 0, steppedAt = 0;
  float pastDifference[samples] = {}, pastAltitude[samples] = {}, pastCorrected[samples] = {};
  uint8_t pastGate[samples] = {};
  int count = 0, setting = -1;
  uint32_t sampledAt = 0;

  // In words, for the log.
  static const char* reason(Silence s) {
    switch (s) {
      case Settling: return "GPS height not yet good to the setting's floor";
      case Interference: return "GPS jamming or spoofing reported";
      case FewSatellites: return "fewer than 6 satellites";
      case Geometry: return "PDOP over 3, or none given";
      case StaticsApart: return "the two static sources apart";
      case AboveTransition: return "at or above 18,000 ft";
      case Doubted: return "GPS altitude doubted";
      default: return "judging";
    }
  }
  bool failing() const { return implausible || growing || moved; }
  // The advisory stands: the setting is off and the pilot has not looked at this difference yet.
  bool advising() const {
    return settingOff && !(isfinite(acknowledgedFt) && fabsf(steadyFt - acknowledgedFt) < limitFt);
  }
  // The pilot has had the altimeter card open while it stood: the setting there was looked at.
  void acknowledge() {
    if (settingOff) acknowledgedFt = steadyFt, owed = false;
  }
  // The pilot has put the advisory away (two taps on its banner): it has been read. The setting is still
  // off and still offered on the altimeter, and the advisory comes again as it would have.
  void dismiss() { owed = false; }
  // What the altimeter adds for a setting, feet, as PanelState.h's altitudeOffset; and the setting for an
  // addition, in hundredths.
  static float offsetFt(float hundredths) { return 145442.2f * (powf(hundredths / 2992.f, .190263f) - 1); }
  static float settingFor(float ft) { return 2992.f * powf(1 + ft / 145442.2f, 1 / .190263f); }
  // The standard atmosphere's temperature at a pressure altitude, kelvin.
  static float standardK(float pressureFt) { return fmaxf(216.65f, 288.15f - .0019812f * pressureFt); }
  // The column's mean temperature over the standard day's, from the field to an altimeter reading, with the
  // air `deviationC` off standard all the way: true height above the field over the height the altimeter
  // shows. 1 with no temperature.
  static float columnRatio(float altimeterFt, float fieldFt, float deviationC) {
    if (!isfinite(deviationC)) return 1;
    float meanK = standardK((altimeterFt + fieldFt) / 2);
    return (meanK + deviationC) / meanK;
  }
  // The error budget, feet, at `heightFt` above the field, for the column ratio `ratio` (1: none measured).
  static float budgetFt(float accuracyFt, float heightFt, float ratio, bool measured, float meanK, float staticErrorFt) {
    float share = measured ? columnC / (meanK * ratio) : settingShare;
    float station = measured ? fabsf(1 - 1 / ratio) * fminf(stationFt, heightFt) : 0;
    // GPS's error reaches the altimeter's reading divided by the ratio, as all of GPS's height does.
    return budgetFloorFt + 2 * accuracyFt / ratio + share * heightFt + station + staticErrorFt;
  }
  void silence(Silence reason) {
    why = reason;
    settingOff = owed = false;
    suggested = suggestBound = 0;
  }

  // Feet above sea level, NAN when not known: GPS altitude from a 3D fix, the altimeter with its setting,
  // and the field taken to be where the setting is from. `shown` is the alert on screen since the last
  // call. A new setting starts the check again.
  // `staticErrorFt` is what the static port may be out by at this speed where it is not an aircraft's surveyed
  // port (carStaticErrorFt): allowed on top of every limit here. 0 in an aircraft.
  void update(float gpsFt, float accuracyFt, float altimeterFt, float fieldFt, int baroSetting,
              const char* shown, uint32_t now, float staticErrorFt = 0, const SettingEvidence& e = SettingEvidence{}) {
    uint32_t step = steppedAt ? now - steppedAt : 0;
    steppedAt = now ? now : 1;
    if (owed && shown && !strcmp(shown, "CHECK ALTIMETER")) shownMs += step;
    if (owed && shownMs >= sayMs) owed = false;
    if (!isfinite(gpsFt) || !isfinite(accuracyFt) || !isfinite(altimeterFt)) {
      float kept = acknowledgedFt;
      int keptSetting = setting;
      *this = GpsAltitudeCheck{};
      if (keptSetting == baroSetting) acknowledgedFt = kept;  // A gap in the fix is not a new look.
      setting = keptSetting;
      return;
    }
    if (baroSetting != setting) {
      if (moved && setting > 0) movedFromFt -= offsetFt(float(baroSetting)) - offsetFt(float(setting));
      setting = baroSetting;
      count = 0;
      growing = settingOff = owed = false;
      steadyFt = NAN;
      acknowledgedFt = NAN;
      suggested = suggestBound = 0;
    }
    differenceFt = gpsFt - altimeterFt;
    float field = isfinite(fieldFt) ? fieldFt : 0;
    // By the altimeter, which reads high in the cold, where the most is allowed; never by GPS, whose
    // own error would widen its limit.
    float height = fmaxf(0, altimeterFt - field);
    // Doubted: even with the receiver's error and the temperature taken off, the setting GPS implies is
    // not one the weather gives.
    float allowed = 2 * accuracyFt + doubtShare * height + staticErrorFt;
    float residual = copysignf(fmaxf(0, fabsf(differenceFt) - allowed), differenceFt);
    impliedSetting = int(lroundf(settingFor(offsetFt(float(baroSetting)) + residual)));
    int slack = implausible ? plausibleSlack : 0;
    implausible = impliedSetting < lowestSetting + slack || impliedSetting > highestSetting - slack;
    // The limit a move back is judged by, by the lower of the two: a setting that is off raises the
    // altimeter's height, and must not widen its own limit by it.
    float lower = fmaxf(0, fminf(altimeterFt, gpsFt) - field);
    doubtLimitFt = fmaxf(settingFloorFt, 2 * accuracyFt) + settingShare * lower + staticErrorFt;
    // The temperature: the SHT41's still air against the standard day's at the altimeter's pressure
    // altitude. A reading further off than any weather gives is a fault of the probe's, not taken.
    float pressureFt = altimeterFt - offsetFt(float(baroSetting));
    float off = isfinite(e.outsideC) ? e.outsideC + 273.15f - standardK(pressureFt) : NAN;
    deviationC = isfinite(off) && fabsf(off) <= maxDeviationC ? off : NAN;
    bool measured = isfinite(deviationC);
    float ratio = columnRatio(altimeterFt, field, deviationC);
    correctedFt = field + (gpsFt - field) / ratio - altimeterFt;
    // The budget by the lower of the altimeter and what it would read on the right setting, as above.
    float lowerCorrected = fmaxf(0, fminf(altimeterFt, altimeterFt + correctedFt) - field);
    limitFt = budgetFt(accuracyFt, lowerCorrected, ratio, measured, standardK((altimeterFt + field) / 2),
                       staticErrorFt);
    {
      float raw = settingFor(offsetFt(float(baroSetting)) + correctedFt);
      cardSettingF = isfinite(cardSettingF) ? cardSettingF + (raw - cardSettingF) * fminf(1, step / 3000.f) : raw;
      if (!cardSetting || fabsf(cardSettingF - float(cardSetting)) > .7f) cardSetting = int(lroundf(cardSettingF));
      cardBound = int(lroundf(fabsf(settingFor(offsetFt(float(cardSetting)) + limitFt) - float(cardSetting))));
    }
    // What stops the setting being judged now. A receiver that does not know its height to the setting's
    // floor is still settling: in the road test, at 60 ft of stated accuracy, it swung 280 ft
    // and back in a minute. Its heights are not history: a swing would be taken for a jump, and a value
    // from it for where the difference was before, which the good fix after never comes back to
    // (doubted for the rest of the drive, and the altimeter, 100 ft out on an old setting, never told).
    // The 30 s begin again once it knows. Implausible still holds.
    if (accuracyFt > settingFloorFt) {
      count = 0;
      growing = false;
      steadyFt = NAN;
      silence(Settling);
      return;
    }
    Silence blind = e.interference                                       ? Interference
                    : e.satellites >= 0 && e.satellites < minSatellites ? FewSatellites
                    : isfinite(e.pdop) && !(e.pdop > 0 && e.pdop <= maxPdop) ? Geometry
                    : !e.staticsAgree                                    ? StaticsApart
                    : altimeterFt >= transitionFt                        ? AboveTransition
                                                                         : Judging;
    Gate gate = blind != Judging                                         ? Blind
                : isfinite(e.verticalFpm) && fabsf(e.verticalFpm) > quietFpm ? Quiet
                                                                         : Judged;
    if (blind != Judging) silence(blind);  // At once: the next sample is up to 5 s away.
    if (count && now - sampledAt < sampleMs) return;
    if (count == samples) {
      memmove(pastDifference, pastDifference + 1, sizeof(float) * (samples - 1));
      memmove(pastAltitude, pastAltitude + 1, sizeof(float) * (samples - 1));
      memmove(pastCorrected, pastCorrected + 1, sizeof(float) * (samples - 1));
      memmove(pastGate, pastGate + 1, samples - 1);
      count--;
    }
    pastDifference[count] = differenceFt;
    pastAltitude[count] = altimeterFt;
    pastCorrected[count] = correctedFt;
    pastGate[count++] = gate;
    sampledAt = now;
    if (count < samples) return;
    growing = fabsf(differenceFt - pastDifference[0]) >
              growthFt + accuracyFt + doubtShare * fabsf(altimeterFt - pastAltitude[0]) + staticErrorFt;
    if (growing && !moved) moved = true, movedFromFt = pastDifference[0];
    // Back where it was, or in agreement with the altimeter to the setting's floor: a GPS that agrees that
    // closely is not in doubt, whatever it jumped from (a fix that was wrong before the jump, say).
    bool agrees = fabsf(differenceFt) < fmaxf(settingFloorFt, 2 * accuracyFt);
    if (moved && !growing && (fabsf(differenceFt - movedFromFt) < doubtLimitFt || agrees)) {
      // Trusted again: the 30 s start afresh from here, for the growth as for the setting. Measured against
      // the jump's own samples still in the window, the way back was taken for a jump of its own, and GPS was
      // doubted for good (the desktop checks: 300 ft out and back over 30 s).
      moved = false, movedFromFt = NAN;
      pastDifference[0] = differenceFt, pastAltitude[0] = altimeterFt, pastCorrected[0] = correctedFt;
      pastGate[0] = gate;
      count = 1;
      silence(Judging);
      return;
    }
    bool was = advising();
    float sum = 0;
    bool anyBlind = false, anyQuiet = false;
    for (int i = 0; i < samples; i++) {
      sum += pastCorrected[i];
      anyBlind |= pastGate[i] == Blind;
      anyQuiet |= pastGate[i] == Quiet;
    }
    steadyFt = sum / samples;
    if (failing()) {
      // Each sample in the window is spoiled for the setting: the jump's own, and those on its way up before
      // it was large enough to be a growth. The 30 s start again once it is trusted, as after any silence. On
      // a drive, judged at once on a window that still held a 280 ft swing, it said the altimeter read 80 ft
      // low 15 s after the doubt ended, with GPS and the altimeter 13 ft apart.
      memset(pastGate, Blind, sizeof(pastGate));
      silence(Doubted);
    } else if (anyBlind) {
      silence(blind);  // Judging, if it is only the 30 s since that are being waited out.
    } else {
      why = Judging;
      // Held through a fast climb or descent: nothing new is decided on it.
      if (!anyQuiet) settingOff = fabsf(steadyFt) > limitFt * (settingOff ? settingClear : 1);
      if (settingOff) {
        int s = int(lroundf(settingFor(offsetFt(float(baroSetting)) + steadyFt)));
        suggestBound = int(lroundf(fabsf(settingFor(offsetFt(float(s)) + limitFt) - s)));
        if (!anyQuiet) suggested = e.secondStatic && suggestBound <= suggestHundredths ? s : 0;
      } else {
        suggested = suggestBound = 0;
      }
    }
    if (!settingOff && why == Judging) acknowledgedFt = NAN;  // Agreed again: a new difference is new.
    if (advising() && !was) owed = true, shownMs = 0;
    if (!advising()) owed = false;
  }
};

// Whether the terrain alerts can work, told in the air. The look-ahead (Terrain.h) answers, or it cannot:
// no store, no GPS position, track or altitude, a GPS altitude the check against the altimeter doubts
// (GpsAltitudeCheck: one that moves, or one no altimeter setting explains; a steady difference is the
// setting's, and leaves the alerts working), or terrain not yet read along the path. Under the flying
// speed it does not look, on purpose: that is not a loss, and changes nothing here. A store that failed its
// checks is TERRAIN FAIL. A change has to hold 5 s, so a late chunk or a fix that flickers does not chatter.
// Then its alert, TERRAIN N/A or TERRAIN FAIL (or, on the way back, the TERRAIN AVAILABLE advisory), stays
// owed until it has been on screen for 8 s (20 s, as every advisory that is not a call of the moment; the
// pilot puts that one away sooner with two taps), however long a higher alert keeps it waiting: when the fix
// goes, GPS LOST has the first 8 s and TERRAIN N/A is said after it. The flight display keeps an amber tag
// while it lasts. On the ground nothing is told, and landing clears it.
struct TerrainNotice {
  enum Cause : uint8_t {
    Working,
    NotLooking,
    NoStore,
    NoPosition,
    NoGpsAltitude,
    GpsAltitudeDoubted,
    NotRead,
    StoreFailed,
    SelfTestFailed  // The terrain alerting failed its own test (TerrainSelfTest): not trusted to alert.
  };
  enum State : uint8_t { Available, Unavailable, Failed };
  static constexpr uint32_t holdMs = 5000, sayMs = 8000, sayBackMs = 20000;
  State state = Available;
  Cause why = Working;         // What stops it, while it is not available.
  const char* owed = nullptr;  // The alert still to be shown, or nullptr.
  bool changing = false, stepped = false;
  uint32_t changingSince = 0, shownMs = 0, steppedAt = 0;

  // Once a frame, before the alerts. `shown` is the alert that was on screen since the last frame.
  void update(bool airborne, Cause cause, const char* shown, uint32_t now) {
    uint32_t step = stepped ? now - steppedAt : 0;
    if (!airborne) {
      *this = TerrainNotice{};
      return;
    }
    stepped = true;
    steppedAt = now;
    if (owed && shown && !strcmp(shown, owed)) shownMs += step;
    if (owed && shownMs >= (state == Available ? sayBackMs : sayMs)) owed = nullptr;
    if (cause == NotLooking) {
      changing = false;
      return;
    }
    State want = cause == Working ? Available : cause >= StoreFailed ? Failed : Unavailable;
    if (want != Available) why = cause;
    if (want == state) {
      changing = false;
      return;
    }
    if (!changing) changing = true, changingSince = now;
    if (now - changingSince < holdMs) return;
    state = want;
    changing = false;
    shownMs = 0;
    owed = state == Available ? "TERRAIN AVAILABLE" : state == Failed ? "TERRAIN FAIL" : "TERRAIN N/A";
  }
  bool owes(const char* text) const { return owed && !strcmp(owed, text); }
  // The pilot has put TERRAIN AVAILABLE away: it has been read. The cautions are not put away.
  void dismiss() {
    if (owes("TERRAIN AVAILABLE")) owed = nullptr;
  }
  static const char* reason(Cause c) {
    switch (c) {
      case NoStore: return "no terrain store";
      case NoPosition: return "no GPS position or track";
      case NoGpsAltitude: return "no GPS altitude";
      case GpsAltitudeDoubted: return "GPS altitude doubted against the altimeter";
      case NotRead: return "terrain not read along the path";
      case StoreFailed: return "the store failed its checks";
      case SelfTestFailed: return "the self-test failed";
      default: return "";
    }
  }
};

// The terrain alerting's test of itself (TSO-C151c Appendix 1 §7 and §8: a failure monitor, and a self-test
// that verifies "system operation and integrity", with its failure annunciated). Two parts:
//  - At power-on, and again whenever the pilot asks: the alert rules against known answers
//    (terrainRulesCheck, below), the spoken phrases against the checksum they were built with, and the
//    terrain store's tables against theirs (PanelActions.h runs them). A failure is TERRAIN FAIL, kept.
//  - Asked for by the pilot (Settings, Systems, Terrain; on the ground): the same, and then its result is
//    shown and said, TERRAIN TEST OK or TERRAIN FAIL, so the pilot checks the display and the speaker, the
//    two outputs nothing in the panel can check for itself (the TSO's own note to §8 allows it).
// The result is owed until it has been on screen: TERRAIN FAIL 4 s, and it stays as the caution it is;
// TERRAIN TEST OK 20 s, as the other advisories that are not calls of the moment, or until the pilot puts
// it away with two taps.
struct TerrainSelfTest {
  enum Result : uint8_t { NotRun, Passed, Failed };
  static constexpr uint32_t sayMs = 4000, sayPassedMs = 20000;
  Result result = NotRun;
  const char* failure = "";  // What failed, in words for the alert's line and the Systems page.
  bool owed = false, stepped = false;
  uint32_t shownMs = 0, steppedAt = 0;

  // `failed`: what failed, or nullptr when everything passed. `tell`: asked for by the pilot.
  void finish(const char* failed, bool tell) {
    result = failed ? Failed : Passed;
    failure = failed ? failed : "";
    owed = tell;
    shownMs = 0;
  }
  // Once a frame. `shown` is the alert that was on screen since the last frame.
  void update(const char* shown, uint32_t now) {
    uint32_t step = stepped ? now - steppedAt : 0;
    stepped = true;
    steppedAt = now;
    if (owed && shown && !strcmp(shown, result == Failed ? "TERRAIN FAIL" : "TERRAIN TEST OK")) shownMs += step;
    if (owed && shownMs >= (result == Passed ? sayPassedMs : sayMs)) owed = false;
  }
  bool owes(Result r) const { return owed && result == r; }
  // The pilot has put TERRAIN TEST OK away: it has been read.
  void dismiss() {
    if (result == Passed) owed = false;
  }
};

// One alert at a time. Every condition is tracked, then the most urgent one is the only
// thing shown. A warning tells the pilot what to do ("ROLL LEFT"); a caution names what is
// wrong ("BANK ANGLE"). The two are never combined in one message.
struct AlertInputs {
  float roll = NAN, pitch = NAN;  // Degrees. NAN without an attitude.
  float ias = NAN;                // Knots.
  // TAWS Class B's height modes (PanelActions.h feeds them), from GPS altitude with a live 3D fix only:
  // never laser height, which cannot see rising ground ahead, and never dead reckoning. NAN without one.
  // `height` is over the terrain store's ground under the fix, for Mode 1 with the barometric descent
  // rate (fpm, positive down). `fieldHeight` is over the threshold of the runway being landed on, else
  // over the store's ground, for the height call alone. `fineHeight` is for the 200 to 10 ft calls and
  // is fed by nothing: GPS height errs by tens of feet.
  float height = NAN, sinkFpm = NAN, fieldHeight = NAN, fineHeight = NAN;
  // The height that call is made at, feet: 500, or the 300 or 400 the pilot chose, or 0 for none
  // (TSO-C151c Appendix 3 §3.3c: the callout's altitude and its inhibit are the pilot's to select).
  int heightCallFt = 500;
  // The elevation `fieldHeight` is over: a runway's, or NAN over the store's ground. When it changes, a
  // runway left behind or another one nearer, the height jumps without a descent and is not a call.
  float fieldRefFt = NAN;
  // Mode 3, height lost after take-off: airborne or not, the position (degrees) and the GPS track,
  // with `altitudeFt` below. NAN for what is not known.
  AirGround::State airGround = AirGround::Unknown;
  float latitude = NAN, longitude = NAN, track = NAN;
  // Mode 3 after a missed approach too (TSO-C151c 3.4b): the approach's missed approach has begun
  // (ApproachScreen.h), and the elevation of its runway's touchdown zone, feet. NAN without one.
  bool missedApproach = false;
  float missedFieldFt = NAN;
  // The path ahead against the terrain database, live or simulated: seconds until it comes within
  // the clearance of the phase of flight, and until levelling off no longer keeps the recovery
  // margin (TerrainClearance.h). NAN while terrain alerting cannot work (TerrainNotice) or the
  // look-ahead is not looking.
  float cautionAheadS = NAN, warningAheadS = NAN;
  // Seconds until ground that the TSO's climb-out (a quarter g to 6 degrees after the pilot's reaction)
  // would no longer clear: within 40 s, PULL UP at once (TerrainClearance.h). NAN as the two above.
  float imminentAheadS = NAN;
  float aheadSpeed = NAN;      // The groundspeed those seconds are at, metres a second.
  bool obstacleAhead = false;  // A mast or tower, not the ground, is what the path comes near.
  // Premature descent (TSO-C151c Appendix 1 §3.2, updatePremature): on the way to a runway, by the
  // look-ahead's way in to a runway (clearance::arriving); how far the nearest point of that runway is, nautical miles;
  // and GPS height over its threshold's elevation, feet. NAN without a runway or the look-ahead's answer.
  bool approaching = false;
  float runwayNm = NAN, overRunwayFt = NAN;
  // The pilot has inhibited the terrain alerts that come from the database (TerrainInhibit, PanelState.h):
  // the look-ahead's TERRAIN, OBSTACLE and PULL UP, the laser standing in for it, and TOO LOW.
  // Never SINK RATE and its PULL UP, DON'T SINK or the "500" (TSO-C151c Appendix 1 §9.1).
  bool terrainInhibit = false;
  // The way out of the ground ahead is a half turn (FlightDirector::chooseEscape): -1 left, 1 right; 0 when
  // it is the climb, or not known. And the bank the turn is flown at, degrees.
  int8_t escapeTurn = 0;
  float escapeBank = 30;
  // The flight director flies its escape from the ground ahead this frame (FlightDirector::stepEscape). The
  // alert that began it is carried until it ends (PanelAlerts::carried).
  bool escaping = false;
  bool nearStall = false, stall = false;  // No stall sensor feeds these yet.
  bool ground = false;                    // The simulator met the ground: the flight ends.
  // Low airspeed in flight, from the live pitot; the altimeter is Mode 3's too.
  float altitudeFt = NAN, aglFt = NAN;
  // What the altimeter setting adds to the altitude, feet. A new setting moves the altimeter without
  // the aircraft moving: the altitudes kept from before (Mode 3's field and highest point, low
  // airspeed's departure) move with it.
  float altimeterSetFt = 0;
  float stallKt = 0, cautionKt = 0, neverExceedKt = 0;
  float flownKt = NAN;     // The slowest speed the profile has the pilot fly: VY or VREF. NAN: none.
  float vyKt = NAN;        // VY, the take-off climb's speed, with take-off flaps. NAN: none.
  float flapsStallKt = 0;  // VS0: under it, for the load, the wing is not flying whatever the flaps (STALL).
  // The flight path's angle to the horizon, degrees, from the vertical speed over the true airspeed: with the
  // pitch, how far the nose is over the path, the angle of attack as near as the panel can tell. NAN without.
  float pathDeg = NAN;

  float holdErrorFt = NAN;  // Altitude minus the altitude the flight director is holding.
  // In flight, for the first seconds only (PanelActions.h): the fix was lost and the position
  // is now dead reckoning; the receiver reports jamming or spoofing.
  bool gpsLost = false, gpsInterference = false;
  // In flight, for the first seconds only (PanelActions.h): the two static sensors disagree.
  bool altDisagree = false;
  // An approach callout, for the moment it is due (ApproachScreen.h): "APPROACHING MINIMUMS", "MINIMUMS",
  // "MISSED APPROACH". An advisory, said once, under every caution and over the height calls.
  const char* approachCall = nullptr;
  // Terrain alerting cannot work (TERRAIN N/A), its store failed its checks (TERRAIN FAIL), or it works
  // again (TERRAIN AVAILABLE, an advisory): each for the moment it is to be said (PanelActions.h).
  bool terrainUnavailable = false, terrainFailed = false, terrainAvailable = false;
  // The look-ahead told lost, from the moment TERRAIN N/A or TERRAIN FAIL is raised until TERRAIN AVAILABLE
  // (TerrainNotice::state): with no laser standing in for it, the ground is no longer watched.
  bool terrainLost = false;
  // GPS altitude and the altimeter part steadily, as a setting that is off does (GpsAltitudeCheck): CHECK
  // ALTIMETER, an advisory, for the moment it is to be said (PanelActions.h).
  bool checkAltimeter = false;
  // The pilot's terrain test passed (TerrainSelfTest): TERRAIN TEST OK, an advisory, shown and said so the
  // display and the speaker are both checked by the pilot. A failed one is TERRAIN FAIL (`terrainFailed`).
  bool terrainTestPassed = false;
  // On an approach's final, below its vertical path by more than the caution allows (ApproachScreen.h).
  bool belowPath = false;
  // On an approach's final before a step-down fix: how far below the fix's altitude the aircraft is, the
  // altitude and the fix (ApproachScreen.h). NAN off a step-down segment.
  float belowStepFt = NAN, stepFloorFt = NAN;
  const char* stepFix = "";
  // In flight, for the first seconds only (PanelActions.h): the attitude disagrees with the attitude
  // worked out from GPS velocity alone (GpsAttitude.h).
  bool attDisagree = false;
  // The attitude sensor or the pod gone quiet in flight, owed until seen (noticeSensors, PanelActions.h).
  bool attitudeFail = false, podLost = false;
  // The pod answering with no airspeed, and the pod's cell low, in flight, owed the same way.
  bool airspeedFail = false, podBattery = false;
  // With no airspeed because the pod's sensor is past the top of its range: the least the airspeed can be,
  // knots (PodLink::Board::atLeastKt). NAN otherwise.
  float iasAtLeast = NAN;
  // Load factor in g: the accelerometer's total, in coordinated flight the load along the aircraft's vertical
  // axis. NAN without an accelerometer. It raises the stall speed AIRSPEED LOW is judged by.
  float loadG = NAN;
  // The aircraft's own change of speed along its nose, m/s^2 (CabinImu::along). NAN without one.
  float alongMps2 = NAN;
  // The laser's height over the ground under the belly, feet, NAN without a return; and whether the
  // look-ahead is blind in flight (TERRAIN N/A's causes: no fix, no track, no card). The laser's closure on
  // the ground stands in for the look-ahead only then (laserClosure).
  float laserFt = NAN;
  bool lookAheadBlind = false;
  // The true airspeed less the one the GPS and the wind make (PositionKeeper), in flight; NAN when it cannot
  // be told. Far out, it is IAS DISAGREE, and the airspeed tells nothing.
  float airspeedGapKt = NAN;
  // A glide declared (GlideScreen.h): the engine is out, so no alert asks for a climb; and whether the
  // aircraft is on the last of it, within 2 NM of its field and 1,000 ft over it, landing there, or the
  // pilot has said it is landing here (LandingHere, PanelState.h).
  bool gliding = false, glideLanding = false;
  // Driving (drivingMode, PanelState.h): a car on the road. None of the terrain alerting, nor anything of it
  // kept for after: TERRAIN, OBSTACLE, their PULL UP, the laser's, SINK RATE and its PULL UP, TOO LOW,
  // DON'T SINK and the height call. The air-ground state is the ground throughout, which quiets the rest
  // that wait for flight.
  bool driving = false;
};
struct PanelAlerts {
  enum Level : uint8_t { None, Advisory, Caution, Warning };
  // The attitude cautions' limits, each with 2 to 3 degrees of hysteresis below it (decide).
  static constexpr float pitchHighDeg = 25, pitchLowDeg = 10, bankAngleDeg = 45;
  enum Terrain : uint8_t { Clear, Sink, Closing, Pull };
  bool bank = false, limit = false, steep = false, high = false, low = false, noseHigh = false, noseLow = false;
  bool vertical =
      false;  // The nose within 10 degrees of straight up or down, held to 15: the roll is no direction.
  const char* rollSaid = nullptr;  // ROLL LEFT or ROLL RIGHT while one is the recovery; else nullptr.
  bool fast = false, overspeed = false, slow = false, offAltitude = false;
  // Below a step-down fix's altitude before the fix (ALTITUDE): since when, and the altitude and fix told.
  bool belowStep = false;
  uint32_t belowStepSince = 0;
  float stepFloorFt = NAN;
  char stepFix[8] = "";
  uint32_t iasLostAt = 0;                 // When the airspeed went missing; 0 while there is one.
  // How fast the airspeed is falling, kt/s, smoothed over about a second; the last reading and when.
  float iasFallKt = 0, iasWas = NAN;
  uint32_t iasWasAt = 0;
  // The airspeed with the gusts taken out (updateLowSpeed), knots. NAN until there is one.
  float steadyKt = NAN, alongBiasKt = 0;  // And the accelerometer's bias along the nose learned, kt/s.
  // Since when each attitude caution's limit has been passed, for the second it must hold.
  uint32_t bankSince = 0, highSince = 0, lowSince = 0;
  static constexpr float gustAllowanceKt = 2;  // How far a gust may take the airspeed under the speed judged.
  static constexpr float flownGapKt = 4;  // AIRSPEED LOW comes this far below VY and VREF, at the least.
  // The nose this far over the flight path, under the flaps up stall speed, is a stalled wing (STALL). Ours,
  // and provisional: the simulator's wing stalls 10 degrees over its path; an approach flies 2 to 5.
  static constexpr float stallOverPathDeg = 9;
  bool dontSink = false;  // Height lost after take-off (Mode 3).
  // Premature descent (updatePremature): under the floor on the way to a runway, since when, and for its
  // line the height it was judged by, whether that is over the runway or over the ground below, and how
  // far the runway is.
  bool tooLow = false, lowByRunway = false;
  uint32_t tooLowSince = 0;
  float lowFt = NAN, lowNm = NAN;
  Terrain terrain = Clear, candidate = Clear;
  int8_t turnSide = 0;      // PULL UP's way out is a turn to this side (AlertInputs::escapeTurn).
  float raisedSpeed = NAN;  // The look-ahead's groundspeed when the terrain caution or warning was raised.
  Terrain sinking = Clear;  // Mode 1 alone, for its own hysteresis.
  // What is said for the alert shown, where one banner has more than one phrase (VoiceClips.h): PULL UP from
  // the ground or an obstacle ahead is "Terrain, terrain. Pull up, pull up." (TSO-C151c Table 4-1), and
  // from the sink rate "Pull up"; with both, the sink rate's, first in the TSO's order (Table 4-3).
  // `shownText` is the banner the voice was given.
  const char* spoken(const char* shownText) const {
    if (!shownText) return nullptr;
    bool mast = byObstacle && !byLaser;
    if (!strcmp(shownText, "PULL UP") && sinking != Pull) return mast ? "OBSTACLE PULL UP" : "TERRAIN PULL UP";
    return shownText;
  }
  uint32_t candidateAt = 0, heightAt = 0, flyingSince = 0;
  uint8_t armed = 0;
  int heightCall = -1;
  bool heightCallOverField = false;  // The call's height is over the runway landed on, not the ground below.
  float previousHeight = NAN, previousField = NAN, previousRef = NAN, previousSetFt = NAN;
  // Mode 3: the altimeter and the position the last time the aircraft was on the ground; after a lift-off
  // from there, whether it is armed, the highest it has been and the track it left on.
  bool wasGround = false, departing = false, wasMissed = false;
  // A go-around without an approach: low over a runway (`fieldHeight` under 200 ft), the altimeter's
  // reading of that runway at the lowest point, and where.
  bool lowOverRunway = false;
  float lowestField = NAN, lowFieldFt = NAN;
  float fieldFt = NAN, fieldLatitude = NAN, fieldLongitude = NAN, highestFt = NAN, departureTrack = NAN;
  // Low airspeed is armed by flying speed and compared with the altitude where that happened,
  // so the landing roll does not raise it.
  bool flying = false;
  float departureFt = NAN;
  // Under VS0 for the load, clear of the ground: since when, and whether STALL is up for it.
  uint32_t underSince = 0;
  bool stalled = false;
  // The airspeed is out from what the GPS and the wind make (updateAirspeedCheck): since when it has been
  // wide and since when near, and how long IAS DISAGREE has been on screen for this disagreement.
  bool iasDisagree = false;
  static constexpr uint32_t iasTellMs = 8000;
  uint32_t gapSince = 0, agreeSince = 0, checkedAt = 0, iasToldMs = 0;
  // The load factor held: the lowest reading of this second and of the one before (updateLoad).
  float loadNow = NAN, loadBefore = NAN, peakLoad = NAN;
  static constexpr uint32_t slowHoldMs = 3000;  // AIRSPEED LOW's least time up (updateLowSpeed).
  // The take-off climb, flown with take-off flaps (updateLowSpeed): from a lift-off until the flaps are
  // evidently up, the field it left, and since when the speed has been over VY + 10 kt.
  bool takeoffFlaps = false, lowWasGround = false;
  float takeoffFieldFt = NAN;
  uint32_t cleanSince = 0;
  static constexpr float takeoffMarginKt = 3;
  uint32_t slowSince = 0;
  uint32_t loadAt = 0, peakLoadAt = 0;
  // The laser's closure on the ground while the look-ahead is blind: the last height and when, the rate it
  // falls at (fpm, smoothed), since when it has been closing enough to alert, and whether the terrain
  // alert now is the laser's rather than the look-ahead's or Mode 1's.
  float laserWasFt = NAN, closureFpm = NAN;
  uint32_t laserWasAt = 0, closingSince = 0, laserUntil = 0;
  float laserClosedFt =
      NAN;  // The altimeter where the ground last closed under an alert: the gain is from it.
  uint32_t laserClosedAt = 0;
  Terrain laserHeld = Clear;
  float closureShownFpm = NAN;  // The closure as told: in 500s, moving only on a change of 750 fpm or more.
  bool byLaser = false;
  bool byObstacle = false;  // The look-ahead's caution or warning is a mast's or a tower's (updateTerrain).
  // TERRAIN, OBSTACLE or PULL UP is up from the path ahead, or the laser standing in for it: what begins the
  // director's escape (PanelActions.h). Never Mode 1's PULL UP alone: a sink rate is put right by the pull
  // it calls for, wings level, with no way out of ground ahead to fly and no caution to carry after it.
  // `fromAhead`: the terrain state as last set came from the path ahead, so a caution held after it is too.
  bool groundAhead = false, fromAhead = false;
  // The ground caution on screen is carried by the director's escape past its own condition: TERRAIN or
  // OBSTACLE, as it was raised, from the moment the look-ahead clears until the escape ends, and gone the
  // frame it ends. The box is amber or red for exactly as long as the alert that began it says why. Silent
  // (AlertVoice): the ground ahead has been told and is clear; what is left is the climb to where level
  // flight keeps the clearance, or the rest of the half turn. Under every live caution, as it is no
  // condition of its own: AIRSPEED LOW or BANK ANGLE in the escape is shown, and the carried caution after.
  bool carried = false;
  // The ground ahead is watched: not inhibited, not on the glide's landing, not driving, and not told lost
  // (TERRAIN N/A, TERRAIN FAIL) with no laser standing in. Without it no alert could carry an escape, and the
  // director flies none (PanelActions.h, escapeInputs).
  bool groundWatched = true;
  const char* text = nullptr;  // The one alert, or nullptr.
  bool easing = false;         // The caution up is being put right: its repeat is not said (AlertVoice).
  float slowestKt = NAN;       // The least gust-free airspeed since AIRSPEED LOW came up.
  // How long an alert stays up, in this one place; when one starts is its condition's own (held a second
  // for the attitude, terrain's 0.25 s, the step's 2 s...). A warning is up the moment it is decided and goes
  // the moment it ends: it says what to do now, and a stale one would say the wrong thing. A caution or an
  // advisory, once up, stays up keptMs even if its condition has passed, unless a warning or one above it in
  // the order (alertSpecs) takes its place (any other advisory, for an advisory). The banner flicked through
  // the cautions of a recovery a few tenths of a second each (BANK ANGLE 0.4 s, then CAUTION SPEED; SINK RATE
  // 0.2 s): read by no one, and each a change of colour and words in the corner of the eye. Kept, each is
  // read, and said whole.
  static constexpr uint32_t keptMs = 2000;
  // A recovery warning given way to another that asks the same of the hands is kept a second, long enough to
  // be read and said once: PITCH UP and OVERSPEED (the nose up, the power off), STALL and PITCH DOWN (the
  // nose down), a roll and UNUSUAL ATTITUDE (the wings). In compound upsets PITCH UP was up 0.6 s before
  // OVERSPEED and STALL 0.7 s before PITCH DOWN, each cutting the last phrase off. One that asks something
  // else takes its place at once: kept a second, PITCH UP pulled in a 70 degree bank and cost 850 ft in a
  // dive. So do STALL, PULL UP and GROUND CONTACT; and it goes at once when no warning is called for.
  static constexpr uint32_t recoveryKeptMs = 1000;
  const char* keptText = nullptr;
  Level keptLevel = None;
  bool keptCarried = false;  // The alert kept is the ground caution an escape carried (`carried`).

  uint32_t keptSince = 0;
  bool keptFlying = false;
  // The alert shown is one kept up after its condition passed. Its line is then the last it had while the
  // condition stood (alertDetail, FlightScreen.h): worked out afresh, GLIDEPATH's read "-10 ft below the path".
  bool keptPast = false;
  // Where an alert stands in the order: its row of alertSpecs, the height calls with the approach calls.
  static int rankOf(const char* t);
  static bool sameText(const char* a, const char* b) { return a == b || (a && b && !strcmp(a, b)); }
  Level level = None;
  // Which way to go: for the warnings, the controls; for ALTITUDE, back to the held altitude.
  enum Cue : uint8_t { NoCue, CueLeft, CueRight, CueUp, CueDown };
  Cue cue = NoCue;
  uint32_t since = 0;  // When the alert shown now took the place of another, or of none.
  char callText[16] = "";
  // An advisory the pilot put away with two taps on its banner (dismiss): gone at once, kept or not, and
  // passed over for awayMs, longer than a call of the moment is called for (2.5 s) and kept. The advisories
  // owed their 20 s (CHECK ALTIMETER, TERRAIN AVAILABLE, TERRAIN TEST OK) are also put away by what owes
  // them (putAdvisoryAway, PanelActions.h), so they are not shown again after it. A caution or a warning is
  // never put away: it goes when what it names is put right.
  static constexpr uint32_t awayMs = 5000;
  char awayText[24] = "";
  uint32_t awayAt = 0;
  bool away(const char* t, uint32_t now) const {
    return awayText[0] && t && now - awayAt < awayMs && !strcmp(t, awayText);
  }
  bool dismiss(uint32_t now) {
    if (level != Advisory || !text) return false;
    snprintf(awayText, sizeof(awayText), "%s", text);
    awayAt = now;
    text = keptText = nullptr;
    level = keptLevel = None;
    keptPast = keptCarried = false;
    since = now;
    return true;
  }

  // PULL UP on screen: the one test of an escape's red (BoxCue::alertStep) and of the warning's chevrons.
  bool pullUpShown() const { return level == Warning && text && !strcmp(text, "PULL UP"); }
  void update(const AlertInputs& in, uint32_t now) {
    const char* before = text;
    Level levelBefore = level;
    bool carriedBefore = carried;
    float shift = isfinite(previousSetFt) ? in.altimeterSetFt - previousSetFt : 0;
    previousSetFt = in.altimeterSetFt;
    if (shift != 0) fieldFt += shift, highestFt += shift, departureFt += shift;
    decide(in, now);
    keepUp(in, now, carriedBefore);
    // The turn's side, kept for the warning once there is one: a turn is never undone, so the chevrons never
    // swap sides (FlightDirector::stepEscape).
    bool pulling = pullUpShown();
    turnSide = !pulling ? 0 : turnSide ? turnSide : in.escapeTurn;
    cue = NoCue;
    if (level == Warning && text) {
      if (!strcmp(text, "ROLL LEFT"))
        cue = CueLeft;
      else if (!strcmp(text, "ROLL RIGHT"))
        cue = CueRight;
      else if (!strcmp(text, "PULL UP") && limit && fabsf(in.roll) < 179)
        // Past the bank limit a pull tightens the turn and gains nothing: the wings first, then the pull,
        // as the escape is flown. PULL UP is still what is said and shown; its chevrons point the roll.
        cue = in.roll > 0 ? CueLeft : CueRight;
      else if (!strcmp(text, "PULL UP") && turnSide && !(turnSide * in.roll >= in.escapeBank - 10))
        // The way out is the turn: the climb does not clear what is ahead (the CN Tower from 1,000 ft), and
        // up-chevrons led straight at it while the director's bars banked away. They point the roll into the
        // turn, then the pull in it once the bank is there: what the director flies, shown to a hand.
        cue = turnSide > 0 ? CueRight : CueLeft;
      else if (!strcmp(text, "PITCH UP") || !strcmp(text, "PULL UP"))
        cue = CueUp;
      else if (!strcmp(text, "PITCH DOWN"))
        cue = CueDown;
    } else if (level == Caution && text && !strcmp(text, "ALTITUDE") && belowStep)
      cue = CueUp;
    else if (level == Caution && text && !strcmp(text, "ALTITUDE") && isfinite(in.holdErrorFt))
      cue = in.holdErrorFt > 0 ? CueDown : CueUp;
    if (!sameText(text, before) || level != levelBefore) since = now;
    // Being put right: the speed coming back under AIRSPEED LOW. Its 10 s repeat is then not said
    // (AlertVoice): recovering at VY from a slow climb it was said again 10 s on, the nose already down.
    bool lowUp = level == Caution && text && !strcmp(text, "AIRSPEED LOW");
    slowestKt = !lowUp ? NAN : isfinite(slowestKt) ? fminf(slowestKt, steadyKt) : steadyKt;
    easing = lowUp && (iasFallKt < -.5f || steadyKt > slowestKt + 2);
  }

  // A warning that asks for a recovery from the attitude or the speed: the flight director's box has nothing
  // to add to it, and goes until it is over (FdTunnel.h).
  bool recovery() const { return level == Warning && isRecovery(text); }
  static bool sameHands(const char* a, const char* b) {
    auto hands = [](const char* t) {
      return !t                                                  ? 0
             : !strcmp(t, "ROLL LEFT")                           ? 1
             : !strcmp(t, "ROLL RIGHT")                          ? 2
             : !strcmp(t, "UNUSUAL ATTITUDE")                    ? 3
             : !strcmp(t, "PITCH UP") || !strcmp(t, "OVERSPEED") ? 4
             : !strcmp(t, "PITCH DOWN") || !strcmp(t, "STALL")   ? 5
                                                                 : 0;
    };
    int x = hands(a), y = hands(b);
    // UNUSUAL ATTITUDE is the wings either way; ROLL LEFT and ROLL RIGHT are not each other's.
    return x && y && (x == y || (x <= 3 && y <= 3 && (x == 3 || y == 3)));
  }
  static bool isRecovery(const char* text) {
    if (!text) return false;
    static const char* const recoveries[] = {"ROLL LEFT",        "ROLL RIGHT", "PITCH UP", "PITCH DOWN",
                                             "UNUSUAL ATTITUDE", "STALL",      "OVERSPEED"};
    for (const char* t : recoveries)
      if (!strcmp(text, t)) return true;
    return false;
  }
  // The wing's stall speed at 1 g that AIRSPEED LOW is judged by: halfway between the profile's two in the
  // take-off climb, as the manual gives no take-off flap figure the profile holds; flaps up's otherwise.
  float wingStallKt(float stallKt, float flapsStallKt) const {
    return takeoffFlaps && flapsStallKt > 0 ? (stallKt + flapsStallKt) / 2 : stallKt;
  }
  // The load factor AIRSPEED LOW is judged by: the lowest of the last one to two seconds. NAN without one.
  float heldLoad() const {
    return isfinite(loadBefore) && isfinite(loadNow) ? fminf(loadBefore, loadNow) : NAN;
  }

 private:
  void keepUp(const AlertInputs& in, uint32_t now, bool carriedBefore) {
    bool same = sameText(text, keptText) && level == keptLevel;
    // An advisory is a call of its moment: any new alert takes its place, as the next call of an approach
    // does (MINIMUMS, then MISSED APPROACH as the go-around starts); kept only from going to none.
    // The ground caution an escape carries stands under every live caution (decide): any is above it.
    bool above = text && (level > keptLevel || (level == keptLevel && (keptLevel == Advisory || keptCarried ||
                                                                       rankOf(text) < rankOf(keptText))));
    // A landing ends the flight path's alerts: none up in flight is kept on the runway.
    bool landed = keptFlying && !flying;
    // Nor one whose subject the pilot has taken away: ALTITUDE once no altitude is held or stepped down to
    // (a new one selected, the director off).
    // Nor the ground caution an escape carried, once the escape is over: it goes with the box's amber, in the
    // same frame, and the box's green ring is the end of it.
    bool withdrawn = (sameText(keptText, "ALTITUDE") && !isfinite(in.holdErrorFt) && !isfinite(in.belowStepFt)) ||
                     (carriedBefore && !in.escaping);
    bool recoveryKept = !same && keptLevel == Warning && level == Warning && sameHands(keptText, text) &&
                        !sameText(text, "STALL") && now - keptSince < recoveryKeptMs;
    keptPast = !same && keptText && keptLevel != Warning && now - keptSince < keptMs && !above && !landed &&
               !withdrawn;
    if (recoveryKept || keptPast) {
      text = keptText;
      level = keptLevel;
      carried = false;
      return;
    }
    if (!same) keptText = text, keptLevel = text ? level : None, keptSince = now, keptFlying = flying;
    if (!same || !carried) keptCarried = carried;  // A live one carried keeps a live one's 2 s.
  }
  void decide(const AlertInputs& in, uint32_t now) {
    float roll = fabsf(in.roll);
    updateAirspeedCheck(in, now);
    // The attitude alerts speak whenever there is an attitude fed: not one GPS velocity disagrees with (ATT
    // DISAGREE instead), nor on the ground and stopped (parkedForAttitude); both are PanelActions.h's.
    bool attitude = isfinite(in.roll) && isfinite(in.pitch);
    // Past a caution's limit for a moment, as turbulence takes the wings or the nose there, is not yet an
    // attitude to tell: told once it has held a second, or at once 5 degrees past. A descent at 1,300 fpm in
    // moderate turbulence, its nose at 8 degrees down, said PITCH LOW every few seconds. Cleared at once.
    auto held = [now](bool was, bool past, bool far, uint32_t& since) {
      if (!past) return since = 0, false;
      if (was || far) return true;
      if (!since) since = now ? now : 1;
      return int32_t(now - since) >= 1000;
    };
    bank = attitude &&
           held(bank, roll > (bank ? bankAngleDeg - 3 : bankAngleDeg), roll >= bankAngleDeg + 5, bankSince);
    limit = attitude && roll > (limit ? 58 : 60);
    steep = attitude && roll > (steep ? 20 : 30);
    high = attitude && held(high, in.pitch > (high ? pitchHighDeg - 2 : pitchHighDeg),
                            in.pitch >= pitchHighDeg + 5, highSince);
    low = attitude && held(low, in.pitch < (low ? 2 - pitchLowDeg : -pitchLowDeg),
                           in.pitch <= -pitchLowDeg - 5, lowSince);
    noseHigh = attitude && in.pitch > (noseHigh ? 28 : 30);
    // Within 10 degrees of vertical the roll is no direction, its error five times the attitude's: a 70 degree
    // bank going through 83 degrees nose down swung its roll from 47 to 8 degrees, then past -90, in half a
    // second. At 85, the old line, PITCH UP came between ROLL LEFT and UNUSUAL ATTITUDE for 0.3 s, and ROLL
    // LEFT for 0.4 s as the nose came back through 84. Held to 15 degrees, so it does not flick back.
    vertical = attitude && fabsf(in.pitch) > (vertical ? 75 : 80);
    noseLow = attitude && in.pitch < (noseLow ? -18 : -20);
    // The caution range by the speed with the gusts out (updateLowSpeed's), as a gusty descent at 126 kt
    // touched 130 a dozen times; VNE by the airspeed itself.
    float steadyIas = isfinite(steadyKt) && isfinite(in.ias) ? steadyKt : in.ias;
    fast = !iasDisagree && in.cautionKt > 0 && steadyIas > in.cautionKt - (fast ? 2 : 0);
    // With the sensor past the top of its range there is no airspeed, and the aircraft is at least that fast.
    float fastest = isfinite(in.ias) ? in.ias : in.iasAtLeast;
    overspeed = !iasDisagree && in.neverExceedKt > 0 && fastest >= in.neverExceedKt - (overspeed ? 2 : 0);
    offAltitude = isfinite(in.holdErrorFt) && fabsf(in.holdErrorFt) > (offAltitude ? 150 : 200);
    // A step-down fix's altitude is the least for the final until the fix is passed. Below it by 100 ft for
    // 2 s, until back within 50 ft: down early to the next one or to the MDA, which is how a non-precision
    // approach meets the ground short of the runway, and which the director's path (above every step) and
    // GLIDEPATH (only on a decision altitude's path) never tell. The plate's tolerance is none; 100 ft is
    // past the altimeter's noise and a pilot's hold of a level.
    bool under = isfinite(in.belowStepFt) && in.belowStepFt > (belowStep ? 50 : 100);
    if (!under)
      belowStepSince = 0, belowStep = false;
    else if (!belowStepSince)
      belowStepSince = now ? now : 1;
    else if (now - belowStepSince >= 2000)
      belowStep = true;
    if (under) {
      stepFloorFt = in.stepFloorFt;
      strncpy(stepFix, in.stepFix, sizeof(stepFix) - 1);  // Never null: empty without a fix.
    }
    updateLowSpeed(in, now);
    // The laser stands in while it has had a return in the last 10 s: one dropped for a frame ended the
    // escape it had begun, and the next frame began it again.
    bool laserWatching = in.lookAheadBlind && (isfinite(in.laserFt) || (laserWasAt && now - laserWasAt < 10000));
    groundWatched = !in.terrainInhibit && !in.glideLanding && !in.driving && !(in.terrainLost && !laserWatching);
    carried = false;
    if (in.driving)
      quietGround();
    else {
      updateTerrain(in, now);
      updatePremature(in, now);
      updateDontSink(in);
    }

    text = nullptr;
    level = Warning;
    // Recovery from an unusual attitude, one step at a time. Nose high: lower it before
    // anything else. Nose low or past the bank limit: level the wings, then raise the nose.
    // Inverted, or within 10 degrees of vertical (`vertical`, held to 15), no one direction holds: which way
    // is down for the nose, or the short way round for the wings, turns on a degree. Whatever the step would
    // have been, it is UNUSUAL ATTITUDE: the nose 88 degrees up read PITCH DOWN, and 88 down PITCH UP.
    // (No quotation marks in this function's comments: InstrumentChecks reads every quoted word as an alert.)
    bool upright = roll < 179 && !vertical;
    const char* recover = nullptr;
    if (noseHigh)
      recover = upright ? "PITCH DOWN" : "UNUSUAL ATTITUDE";
    else if (vertical)
      recover = "UNUSUAL ATTITUDE";
    else if (limit || (noseLow && steep)) {
      // Near inverted either way round is about as short, and the wings swing past 180 as a roll is begun
      // or stopped: the way already said is kept until they are within 150 degrees of level on the other
      // side. Rolled through 180 under ROLL LEFT, the panel said UNUSUAL ATTITUDE, ROLL RIGHT, UNUSUAL
      // ATTITUDE, ROLL LEFT in 1.5 s, and a pilot doing what it said lost 2.6 s in a dive at 11,000 fpm.
      if (rollSaid && roll > 150)
        recover = rollSaid;
      else
        recover = !upright ? "UNUSUAL ATTITUDE" : in.roll > 0 ? "ROLL LEFT" : "ROLL RIGHT";
    } else if (noseLow)
      recover = "PITCH UP";
    rollSaid =
        recover && (!strcmp(recover, "ROLL LEFT") || !strcmp(recover, "ROLL RIGHT")) ? recover : nullptr;
    if (in.ground)
      text = "GROUND CONTACT";
    else if (in.stall || stalled)
      text = "STALL";
    else if (terrain == Pull)
      text = "PULL UP";
    else if (overspeed)
      text = "OVERSPEED";
    else if (recover)
      text = recover;
    else {
      level = Caution;
      if (terrain == Closing)
        text = byObstacle ? "OBSTACLE" : "TERRAIN";
      else if (tooLow)
        text = "TOO LOW";
      else if (terrain == Sink)
        text = "SINK RATE";
      else if (dontSink)
        text = "DON'T SINK";
      else if (in.nearStall)
        text = "APPROACHING STALL";
      else if (slow)
        text = "AIRSPEED LOW";
      else if (in.belowPath)
        text = "GLIDEPATH";
      else if (belowStep)
        text = "ALTITUDE";
      else if (in.attitudeFail)
        text = "ATTITUDE FAIL";
      else if (in.attDisagree)
        text = "ATT DISAGREE";
      else if (iasDisagree && iasToldMs < iasTellMs)
        text = "IAS DISAGREE";
      else if (in.airspeedFail)
        text = "AIRSPEED FAIL";
      else if (in.podLost)
        text = "POD LOST";
      else if (in.podBattery)
        text = "POD BATTERY";
      else if (high)
        text = "PITCH HIGH";
      else if (bank)
        text = "BANK ANGLE";
      else if (low)
        text = "PITCH LOW";
      else if (offAltitude)
        text = "ALTITUDE";
      else if (in.altDisagree)
        text = "ALT DISAGREE";
      else if (fast)
        text = "CAUTION SPEED";
      else if (in.gpsInterference)
        text = "GPS INTERFERENCE";
      else if (in.gpsLost)
        text = "GPS LOST";
      else if (in.terrainFailed)
        text = "TERRAIN FAIL";
      else if (in.terrainUnavailable)
        text = "TERRAIN N/A";
      else if (in.escaping && terrain < Closing && groundWatched) {
        // The escape the ground caution or warning began, still flown: that caution, carried.
        text = byObstacle ? "OBSTACLE" : "TERRAIN";
        carried = true;
      } else {
        // The advisories, in their order, less one the pilot has just put away (dismiss).
        char height[16];
        height[0] = 0;
        if (heightCall >= 0) snprintf(height, sizeof(height), "%d FT", heightCall);
        level = Advisory;
        if (in.approachCall && !away(in.approachCall, now)) {
          text = in.approachCall;
        } else if (heightCall >= 0 && !away(height, now)) {
          memcpy(callText, height, sizeof(callText));
          text = callText;
        } else if (in.checkAltimeter && !away("CHECK ALTIMETER", now)) {
          text = "CHECK ALTIMETER";
        } else if (in.terrainAvailable && !away("TERRAIN AVAILABLE", now)) {
          text = "TERRAIN AVAILABLE";
        } else if (in.terrainTestPassed && !away("TERRAIN TEST OK", now)) {
          text = "TERRAIN TEST OK";
        } else
          level = None;
      }
    }
  }
  // A load factor counts once it has been held: the lowest reading over the last one to two seconds, so a
  // gust shorter than a second never moves it and a turn does once it is established. NAN without one.
  void updateLoad(float g, uint32_t now) {
    if (!isfinite(g)) {
      loadNow = loadBefore = NAN;
      loadAt = 0;
      return;
    }
    if (!loadAt || int32_t(now - loadAt) >= 1000) {
      loadBefore = loadAt && int32_t(now - loadAt) < 2000 ? loadNow : NAN;  // A gap leaves nothing held.
      loadNow = g;
      loadAt = now ? now : 1;
    } else
      loadNow = fminf(loadNow, g);
  }
  // IAS DISAGREE: the airspeed 25 kt out from what the GPS and the wind make, for 3 s, as an iced or blocked
  // pitot reads; cleared once within 15 kt for 5 s. A gust is shorter, and a wind that changes is learned
  // over a minute. While it stands, no alert is told from the airspeed: an iced pitot reads ever lower, and
  // STALL and AIRSPEED LOW would have the pilot lower the nose of an aircraft that is fast. It is said for
  // its first 8 s on screen, as the other disagreements are; the airspeed's own flag stays (FlightScreen.h).
  // Without a gap to judge by (GPS lost), it stands as it was.
  void updateAirspeedCheck(const AlertInputs& in, uint32_t now) {
    uint32_t step = checkedAt ? now - checkedAt : 0;
    checkedAt = now ? now : 1;
    if (iasDisagree && text && !strcmp(text, "IAS DISAGREE")) iasToldMs += step;
    if (!isfinite(in.airspeedGapKt)) {
      gapSince = agreeSince = 0;
      return;
    }
    bool wide = fabsf(in.airspeedGapKt) > 25, near = fabsf(in.airspeedGapKt) < 15;
    if (!wide)
      gapSince = 0;
    else if (!gapSince)
      gapSince = now ? now : 1;
    if (!near)
      agreeSince = 0;
    else if (!agreeSince)
      agreeSince = now ? now : 1;
    if (!iasDisagree && gapSince && now - gapSince >= 3000) {
      iasDisagree = true;
      iasToldMs = 0;
    } else if (iasDisagree && agreeSince && now - agreeSince >= 5000)
      iasDisagree = false;
  }
  // The take-off climb: from a lift-off until 1,000 ft over the field left, or 10 s over VY + 10 kt, as a
  // climb with the flaps up is flown. The panel has no flap sensor; those are where the flaps are up.
  void updateTakeoffFlaps(const AlertInputs& in, uint32_t now) {
    bool ground = in.airGround == AirGround::Ground;
    if (ground) {
      takeoffFlaps = false;
      takeoffFieldFt = in.altitudeFt;
    } else if (lowWasGround && in.airGround == AirGround::Airborne)
      takeoffFlaps = isfinite(in.vyKt) && in.flapsStallKt > 0 && in.flapsStallKt < in.stallKt;
    if (in.airGround != AirGround::Unknown) lowWasGround = ground;
    if (!takeoffFlaps) return;
    if (!(isfinite(in.ias) && in.ias > in.vyKt + 10))
      cleanSince = 0;
    else if (!cleanSince)
      cleanSince = now ? now : 1;
    if ((cleanSince && now - cleanSince >= 10000) || !(in.altitudeFt - takeoffFieldFt < 1000))
      takeoffFlaps = false;
  }
  void updateLowSpeed(const AlertInputs& in, uint32_t now) {
    updateLoad(in.loadG, now);
    updateTakeoffFlaps(in, now);
    if (iasDisagree) {  // The airspeed is not to be believed: neither slow nor stalled can be told from it.
      slow = stalled = false;
      underSince = 0;
      return;
    }
    if (in.stallKt <= 0) {
      flying = slow = stalled = false;
      flyingSince = underSince = 0;
      return;
    }
    // No airspeed says nothing either way. It does not land the aircraft: were it to, one dropped reply
    // would disarm the alert until the aircraft had climbed another 300 ft.
    // A gap of under 2 s (a pod reply or two lost) keeps the caution up: dropped and raised again it would be
    // said again.
    if (!isfinite(in.ias)) {
      if (!iasLostAt) iasLostAt = now ? now : 1;
      if (now - iasLostAt >= 2000) slow = stalled = false;
      flyingSince = underSince = 0;
      return;
    }
    iasLostAt = 0;
    float gap = (now - iasWasAt) * .001f;
    bool continuous = isfinite(iasWas) && gap > 0 && gap < .5f;
    // The speed the wing flies at, the gusts aside. A gust moves the airspeed for a second or two and not the
    // aircraft, whose own change of speed the accelerometer along the nose follows: the airspeed's slow part
    // with the accelerometer's quick part, and how fast that falls. In moderate turbulence a climb at VY
    // dipped under the line with each gust, and the trend made each dip a deceleration: AIRSPEED LOW nine
    // times in half a minute. A turn bleeding speed slows the aircraft as well as the airspeed, and is seen
    // at once. The accelerometer's reading along the nose carries gravity's share at the pitch shown, and a
    // pitch 2.5 degrees out, as in a climb in rough air, reads 0.9 kt a second of slowing that is not there;
    // taken as it came, it held the speed judged 5 kt under the airspeed through a climb and said AIRSPEED
    // LOW at 80 kt. So the difference the airspeed keeps from it is learned as a bias and taken out, over
    // about 10 s (a second-order complementary filter: 0.4 rad/s, damped 0.7). Without the accelerometer,
    // the airspeed itself and its fall over a second. No light aircraft loses more than 8 kt a second: a step
    // in the reading is not a deceleration.
    constexpr float mpsPerKt = .514444f, follow = .56f, learn = .16f;
    if (continuous && isfinite(in.alongMps2) && isfinite(steadyKt)) {
      float off = in.ias - steadyKt, speeding = in.alongMps2 / mpsPerKt - alongBiasKt;
      steadyKt += (speeding + follow * off) * gap;
      alongBiasKt = fminf(3, fmaxf(-3, alongBiasKt - learn * off * gap));
      iasFallKt += (fminf(8, fmaxf(-8, -speeding)) - iasFallKt) * fminf(1, gap / 1.f);
    } else if (continuous) {
      steadyKt = in.ias;
      alongBiasKt = 0;
      iasFallKt += (fminf(8, fmaxf(-8, (iasWas - in.ias) / gap)) - iasFallKt) * fminf(1, gap / 1.f);
    } else if (!(gap > 0 && gap < .5f)) {
      steadyKt = in.ias;
      alongBiasKt = iasFallKt = 0;
    }
    if (!isfinite(steadyKt)) steadyKt = in.ias;
    if (gap > 0 || !isfinite(iasWas)) iasWas = in.ias, iasWasAt = now;
    // The gusts' allowance is no more than the margin: an airspeed under the flaps up stall speed is told
    // whatever the slow part says, as a shear's is. 12 kt of headwind lost at 400 ft in the climb took the
    // airspeed from 74 to 63 kt and back in 4 s, and the slow part alone never came under the line.
    float judgedKt = fminf(steadyKt, in.ias + gustAllowanceKt);
    // Flying: five seconds above 1.2 times the stall speed, or airborne by the panel's state: a climb at VY
    // is under 1.2 times the flaps-up stall speed (79 kt in the factory profile), and is where a stall is
    // likeliest. Landed: below half of it near the ground, or on the ground by the panel's state.
    if (in.ias > in.stallKt * 1.2f || in.airGround == AirGround::Airborne) {
      if (!flyingSince) flyingSince = now ? now : 1;
      if (!flying && now - flyingSince >= 5000) {
        flying = true;
        departureFt = in.altitudeFt;
      }
    } else
      flyingSince = 0;
    // Near the ground the speed is meant to be low. The laser says so when it has a return; above its
    // reach, GPS height over the terrain store, with 100 ft more for the store's error; without either, the
    // height gained since flying speed. A panel that came on in the air has gained nothing yet and must not
    // be silent for it.
    bool clearOfGround = isfinite(in.aglFt)    ? in.aglFt > 100
                         : isfinite(in.height) ? in.height > 200
                                               : isfinite(in.altitudeFt) && isfinite(departureFt) &&
                                                     in.altitudeFt - departureFt > 300;
    // Landed: below half the stall speed near the ground (high up that is a stall with the pitot reading
    // low), or on the ground: armed at lift-off, the height gained without a laser return was counted from
    // the departure field, and a landing at one 300 ft higher (Paine Field after Boeing Field) raised
    // AIRSPEED LOW on its roll.
    if ((in.ias < in.stallKt * .5f && !(flying && clearOfGround)) || in.airGround == AirGround::Ground)
      flying = false, flyingSince = 0;
    // Loaded, the wing stalls at the stall speed times the square root of the load factor (a 60 degree bank
    // at 2 g: 1.41 times). Only upward: under 1 g, or with no accelerometer, the profile's stall speed
    // stands. Still a speed, not an angle of attack, and the flaps are not known: the stall speed is the
    // profile's flaps up one. The margin is 5 kt, less where that would come within `flownGapKt` of a speed
    // the profile has the pilot fly: VY is the take-off flap one, and must not sit at the edge of an alert
    // judged by flaps up. Never under 2 kt.
    // In the take-off climb the wing has its take-off flaps, and stalls between the profile's two stall
    // speeds (wingStallKt). Wings level the line stays where it was, 4 kt under VY; loaded, it is the
    // stall for the load and 3 kt: VY is 1.14 times the take-off flap stall, a 30 degree climbing turn
    // 1.06 times it for the load, and that turn keeps clear of the line. Judged by flaps up with the full
    // margin, a 28 degree turn out of Billy Bishop at VY said AIRSPEED LOW. STALL's own speed, VS0, stands.
    float wingKt = wingStallKt(in.stallKt, in.flapsStallKt);
    float n = heldLoad(), stallKt = wingKt * (n > 1 ? sqrtf(n) : 1);
    float margin = isfinite(in.flownKt) ? fminf(5, fmaxf(2, in.flownKt - flownGapKt - wingKt)) : 5;
    auto lineFor = [&](float loadedStallKt) {
      return takeoffFlaps ? fmaxf(wingKt + margin, loadedStallKt + takeoffMarginKt) : loadedStallKt + margin;
    };
    // The nose well over the flight path, in the wing's own plane so a bank does not hide it: the angle of
    // attack of a stalled wing, as near as the panel can tell without a sensor.
    float bankShare = cosf(in.roll * .0174532925f);  // Past 60 degrees, or upside down, not judged.
    float overPath = bankShare > .5f ? (in.pitch - in.pathDeg) / bankShare : NAN;
    // While the second STALL waits for is being counted, a dip of up to a degree does not begin it again: a climbing
    // turn's stall held 8.6 to 9.5 degrees over the path, and a tenth of a degree of noise decided whether it was told.
    bool nosedUp = isfinite(overPath) && overPath > stallOverPathDeg - (stalled ? 2 : underSince ? 1 : 0);
    // The highest load of the last 3 s. A wing that lets go stops carrying the load, and judged by the load
    // left the stall speed fell faster than the airspeed: in a stalled turn AIRSPEED LOW cleared, BANK ANGLE
    // came back for a second, then AIRSPEED LOW again. With the nose still over the path it is the load the
    // wing was carrying that counts; unloaded, as a roll-out does, the stall speed falls with it at once.
    if (isfinite(n) && (!(n < peakLoad) || now - peakLoadAt > 3000)) peakLoad = n, peakLoadAt = now;
    if (nosedUp && peakLoad > 1) stallKt = fmaxf(stallKt, wingKt * sqrtf(peakLoad));
    // An airspeed 15 kt out from what the GPS and the wind make is not yet IAS DISAGREE, nor a speed to warn
    // by: an aircraft truly slowing slows over the ground too.
    bool doubted = isfinite(in.airspeedGapKt) && fabsf(in.airspeedGapKt) > 15;
    // Slowing, the speed a second and a half on, by no more than 3 kt: a 50 degree turn bleeding 3 kt a
    // second came to its stall a second after the margin, and the 3 kt keeps a gust in the climb at VY from
    // reaching the line. Never to within `flownGapKt` of VY or VREF, as the margin itself keeps: slowing to
    // VREF over the fence on a short final at Billy Bishop said AIRSPEED LOW at 71 kt. Loaded, the line is
    // above that, and the lead stands.
    float lead = fminf(3, fmaxf(0, iasFallKt * 1.5f));
    if (isfinite(in.flownKt)) lead = fminf(lead, fmaxf(0, judgedKt - (in.flownKt - flownGapKt)));
    // Once up, at least 3 s: the line moves with the held load and the lead with the slowing, and on a
    // climb at VY a 1.1 g pull came and went with them, AIRSPEED LOW cleared after 1.2 s and was said
    // again half a second later. A speed truly back clears it 3 s on; doubted, landed or near the ground,
    // at once. And still slowing, it does not go because the load eased: until the speed stops falling it is
    // judged by the highest load of the last 3 s. Pushing over from a nose-high upset the load fell from
    // 1.8 g to 1 g as the speed fell from 88 to 81 kt, and AIRSPEED LOW went for 0.9 s and came back at 74
    // kt.
    bool belowLine = judgedKt - lead < lineFor(stallKt) + (slow ? 2 : 0);
    bool held = slow && now - slowSince < slowHoldMs;
    float peakStallKt = wingKt * (peakLoad > 1 ? sqrtf(peakLoad) : 1);
    bool stillSlowing = slow && iasFallKt > 1 && judgedKt - lead < lineFor(peakStallKt) + 2;
    bool wasSlow = slow;
    slow = !doubted && flying && clearOfGround && (belowLine || held || stillSlowing);
    if (slow && !wasSlow) slowSince = now;
    // Under the stall speed with landing flap, for the load, the wing is not flying with any flap: STALL, a
    // warning, once that has held a second, and until 3 kt above it. Not a stall sensor: a speed, read by a
    // pitot that itself reads low at the stall's angle of attack, which only makes it surer.
    // A stall told is not dropped for a pitot reading under what GPS and the wind give: at the stall's angle
    // of attack it reads low. Rolling in a stall, the pitot fell 15 kt under GPS's airspeed, STALL went
    // for 2.5 s with the aircraft still stalled, and came back. A pitot reading high is still doubted.
    bool stallDoubted = doubted && !(stalled && in.airspeedGapKt < 0);
    bool under = !stallDoubted && flying && clearOfGround && in.flapsStallKt > 0 &&
                 judgedKt < in.flapsStallKt * (n > 1 ? sqrtf(n) : 1) + (stalled ? 3 : 0);
    // Slow, as AIRSPEED LOW, with the nose held well over the path: STALL, as above. Without it a stall
    // flaps up, the stick held back, said nothing but AIRSPEED LOW: the speed sat between the two stall
    // speeds as the aircraft sank with its nose up.
    // Under the line now: AIRSPEED LOW held its 3 s with the speed back is not a slow wing, and with the nose
    // 9 degrees over a path a thermal's sink had flattened it said STALL in a climb at VY.
    under = under || (slow && belowLine && nosedUp);
    if (!under)
      underSince = 0, stalled = false;
    else if (!underSince)
      underSince = now ? now : 1;
    else if (now - underSince >= 1000)
      stalled = true;
  }
  // TAWS Class B Mode 1: the barometric descent rate against GPS height over the terrain store. Garmin's
  // envelope to TSO-C151d, read off a graph to about 50 ft, but for its foot: SINK RATE from 1,150 fpm at
  // 50 ft (Garmin's 1,300) to 12,000 fpm at 5,500 ft, PULL UP from 1,400 fpm at 50 ft to 12,000 fpm at
  // 4,400 ft, straight between the points. Against TSO-C151c's own curve (Appendix 2 Figure 1, the least
  // heights at which Mode 1 must alert) Garmin's foot was late at 200 and 250 ft, 1,340 and 1,420 fpm
  // passing with nothing said (TawsConformance); from 1,150 fpm at 50 ft the line is on or over the
  // TSO's curve, within what the figure can be read to, from 100 ft up. Nothing below 50 ft or above the top. Once up,
  // each holds down to 90 % of its rate, 30 ft and 100 ft over its top, so a noisy height or rate on the
  // line does not make it flicker.
  static float envelopeFpm(const float (&points)[4][2], float height, bool held) {
    float floor = held ? 30 : points[0][0], top = points[3][0] + (held ? 100 : 0);
    if (!(height >= floor && height <= top)) return INFINITY;
    height = fminf(fmaxf(height, points[0][0]), points[3][0]);
    int i = 1;
    while (i < 3 && height > points[i][0]) i++;
    const float *a = points[i - 1], *b = points[i];
    return (a[1] + (b[1] - a[1]) * (height - a[0]) / (b[0] - a[0])) * (held ? .9f : 1);
  }
  void updateTerrain(const AlertInputs& in, uint32_t now) {
    static constexpr float sinkRate[4][2] = {{50, 1150}, {1500, 2400}, {3070, 4900}, {5500, 12000}};
    static constexpr float pullUp[4][2] = {{50, 1400}, {1200, 2400}, {2450, 4900}, {4400, 12000}};
    Terrain next = Clear;
    float height = in.height, sink = in.sinkFpm;
    if (isfinite(height) && isfinite(sink)) {
      if (sink >= envelopeFpm(pullUp, height, sinking == Pull))
        next = Pull;
      else if (sink >= envelopeFpm(sinkRate, height, sinking != Clear))
        next = Sink;
    }
    sinking = next;
    updateCalls(in, now);
    // Rising ground ahead: a warning 20 s before levelling off no longer clears it, or as soon as the
    // climb-out would not clear ground within 40 s (imminent impact, Table G); a caution 40 s before
    // the path comes within the clearance, or 60 s before the climb-out would no longer clear it, so a
    // tower or a ridge far over the path is a caution for 20 s before it is PULL UP (TerrainClearance.h).
    // Each holds 5 s longer than it takes to raise; the climb-out holds until it clears by 15 m more
    // (Terrain.h). The imminent warning too: held only while the climb-out failed within the same 40 s, an
    // escape turn off the CN Tower 40 s ahead took it to 41 s and back to 40 within half a second, and PULL
    // UP went and came back (Flights: cytz-tower-chevrons, cytz-tower-zoom).
    // Held, the seconds are counted at the speed the alert was raised at: they are a distance. An aircraft
    // that slowed after it (a zoom, an escape climbing at the climb speed from cruise) put the same ridge or
    // tower more seconds off than the hold allows, and the alert went and came back (Flights: pass-4500,
    // cytz-tower-zoom). Raising is by the seconds as they are.
    float k = terrain >= Closing && raisedSpeed > 0 && isfinite(in.aheadSpeed)
                  ? fminf(1, in.aheadSpeed / raisedSpeed)
                  : 1;
    float cautionS = in.cautionAheadS, warningS = in.warningAheadS, imminentS = in.imminentAheadS;
    // Inhibited by the pilot: nothing from the path ahead, nor from the laser standing in for it. Mode 1,
    // above, is not the inhibit's to stop.
    if (in.terrainInhibit) cautionS = warningS = imminentS = NAN;
    // What the path ahead says alone, without Mode 1: what starts the director's escape (`groundAhead`).
    Terrain path = Clear;
    if (warningS <= 20 || imminentS <= 40 || (terrain == Pull && (warningS * k <= 25 || imminentS * k <= 45)))
      next = path = Pull;
    else if (cautionS <= 40 || imminentS <= 60 ||
             (terrain >= Closing && (cautionS * k <= 45 || imminentS * k <= 65))) {
      path = Closing;
      if (next < Closing) next = Closing;
    }
    // What the look-ahead met first, by the caution's path or by the climb-out's, kept while the caution is
    // held after it: read afresh, the climb-out that met the CN Tower said TERRAIN after OBSTACLE as the
    // escape turn took the tower out of the path, two calls for one tower.
    if (next == Closing || next == Pull) byObstacle = in.obstacleAhead;
    Terrain laser = in.terrainInhibit ? Clear : laserClosure(in, now);
    byLaser = laser > next;
    if (byLaser) next = laser, byObstacle = false;
    if (laser > path) path = laser;  // The laser stands in for the look-ahead while it is blind.
    // Engine out, PULL UP asks for what the aircraft cannot do: pulled up without power it stalls, the
    // commonest way a forced landing is lost. The ground ahead is still told, as TERRAIN, for a turn, and
    // the director's escape turns. On the last of the glide to its field the ground is where it is meant to
    // be, and nothing is told.
    if (in.gliding && next == Pull) next = Closing;
    if (in.glideLanding) next = path = Clear;
    if (next != candidate) {
      candidate = next;
      candidateAt = now;
    }
    // Raised after 250 ms of the same answer. The caution clears after a second of none: cleared at once, a
    // climb that took the ground just out of the look-ahead for a moment cleared TERRAIN for 0.4 s and
    // raised it again, two calls for one hazard (Flights: pass-4500). The rest clear at once.
    uint32_t hold = next != Clear ? 250 : terrain == Closing ? 1000 : 0;
    if (now - candidateAt >= hold) {
      if (next >= Closing && terrain < Closing) raisedSpeed = in.aheadSpeed;
      terrain = next;
      fromAhead = path >= Closing;
    }
    groundAhead = terrain >= Closing && fromAhead;
  }
  // Without its look-ahead (no fix, no track, no card) the panel would fly into a hill unannounced while the
  // laser watches the ground come up under the belly. TAWS Class A's Mode 2 alerts on a radio altimeter's
  // closure rate; the laser is one, to 3,000 ft. So while the look-ahead is blind in flight, the laser's
  // closure stands in: TERRAIN when the ground closes at 1,500 fpm or more and would be met within 35 s,
  // PULL UP at 2,000 fpm within 20 s, between 50 and 2,500 ft. Each must hold a second, and once up stays
  // at least 5 s, so a closure hovering on the line does not chatter. The rate is smoothed over 1.5 s and
  // each step of it limited to 10,000 fpm, so a beam stepping onto a ridge's top or tilted in a turn does not
  // alert on one shot. A normal approach closes at under 1,000 fpm. It sees only the ground below, so it is
  // late against a wall: a backup to the look-ahead, never in its place.
  // Once the closure ends, TERRAIN stays until the altimeter has gained 300 ft over where the ground last
  // closed, or for 45 s, as Mode 2's altitude gain does in Class A units (Honeywell's EGPWS): it sees no
  // further than the slope under it, and a hill's top is no sign of the next. Ended with the closure, into
  // the Cascade foothills without GPS, TERRAIN and PULL UP went as each crest passed and came back 1 to 11 s
  // later on the next slope, the pilot levelled a few hundred feet over each.
  static constexpr float laserGainFt = 300;
  static constexpr uint32_t laserGainMs = 45000;
  Terrain laserClosure(const AlertInputs& in, uint32_t now) {
    float h = in.laserFt;
    if (!in.lookAheadBlind) {
      laserWasFt = closureFpm = closureShownFpm = laserClosedFt = NAN;
      closingSince = laserUntil = 0;
      laserHeld = Clear;
      return Clear;
    }
    // Held after the closure: TERRAIN until the gain is made or its time is up; then nothing is held.
    auto held = [&]() {
      if (int32_t(now - laserUntil) < 0) return laserHeld;
      bool gaining = laserHeld != Clear && isfinite(laserClosedFt) && isfinite(in.altitudeFt) &&
                     in.altitudeFt < laserClosedFt + laserGainFt && now - laserClosedAt < laserGainMs;
      if (!gaining) laserHeld = Clear, laserClosedFt = NAN;
      return gaining ? Closing : Clear;
    };
    // A shot with no return tells nothing of the ground: what is held stays held, and the rate and the second
    // a closure must hold go on from the next return if it comes within half a second. Forgetting it all on
    // one missing return, TERRAIN went 32 ft into its 300 ft gain over the Cascade foothills, the escape ended
    // 5 s on, and the next slope raised it again 6 s later (cov-laser-foothills).
    if (!isfinite(h)) return held();
    if (isfinite(laserWasFt) && now - laserWasAt <= 500) {
      if (now != laserWasAt) {
        float dt = (now - laserWasAt) * .001f;
        float rate = fminf(10000, fmaxf(-10000, (laserWasFt - h) / dt * 60));
        closureFpm = isfinite(closureFpm) ? closureFpm + (rate - closureFpm) * fminf(1, dt / 1.5f)
                                          : rate * fminf(1, dt / 1.5f);
      }
    } else
      closureFpm = NAN, closingSince = 0;
    laserWasFt = h;
    laserWasAt = now;
    if (!isfinite(closureFpm) || h < 50 || h > 2500 || closureFpm <= 0) {
      closingSince = 0;
      return held();
    }
    float toGroundS = h / closureFpm * 60;
    Terrain want = closureFpm >= 2000 && toGroundS <= 20   ? Pull
                   : closureFpm >= 1500 && toGroundS <= 35 ? Closing
                                                           : Clear;
    if (want == Clear) {
      closingSince = 0;
      // Still closing, if under the alert's rate, is still the slope: the gain is counted from where the
      // ground last came nearer by 500 fpm or more. Counted from where the rate fell under 1,500, a climb of
      // 650 fpm up foothills rising at 2,000 made its 300 ft, and TERRAIN went and came back 6 s on at
      // 1,300 ft over the ground (cov-laser-foothills, at the manual's climb).
      if (laserHeld != Clear && closureFpm >= 500) laserClosedFt = in.altitudeFt, laserClosedAt = now;
    } else {
      if (!closingSince) closingSince = now ? now : 1;
      if (now - closingSince >= 1000 && (want >= laserHeld || int32_t(now - laserUntil) >= 0)) {
        laserHeld = want;
        laserUntil = now + 5000;
      }
      if (laserHeld != Clear) laserClosedFt = in.altitudeFt, laserClosedAt = now;
    }
    if (!isfinite(closureShownFpm) || fabsf(closureFpm - closureShownFpm) >= 750)
      closureShownFpm = roundf(closureFpm / 500) * 500;
    return held();
  }
  // Height calls on the way down, each said once as it is passed. The first, "500" unless the pilot chose
  // another height or none, comes from `fieldHeight` and is armed again only 200 ft above it, so GPS
  // height's tens of feet of noise cannot repeat it; the 200 to 10 ft calls come from `fineHeight` alone.
  // Without its height a call is disarmed. Passed in a climb of more than 200 fpm, rising ground under a
  // climb-out, a call is disarmed and not said.
  void updateCalls(const AlertInputs& in, uint32_t now) {
    const int levels[] = {in.heightCallFt, 200, 100, 50, 40, 30, 20, 10};
    bool climbing = in.sinkFpm < -200;
    bool sameRef = isfinite(in.fieldRefFt) ? in.fieldRefFt == previousRef : !isfinite(previousRef);
    previousRef = in.fieldRefFt;
    for (unsigned i = 0; i < 8; i++) {
      float height = i ? in.fineHeight : in.fieldHeight, before = i ? previousHeight : sameRef ? previousField : NAN;
      if (!isfinite(height) || levels[i] <= 0) {
        armed &= ~(1 << i);
        if (heightCall == levels[i]) heightCall = -1;
        continue;
      }
      if (i ? height >= levels[i] + fmaxf(5, levels[i] * .05f) : height > levels[0] + 200) armed |= 1 << i;
      if ((armed & (1 << i)) && before > levels[i] && height <= levels[i]) {
        if (!climbing)
          heightCall = levels[i], heightAt = now, heightCallOverField = !i && isfinite(in.fieldRefFt);
        armed &= ~(1 << i);
      }
    }
    previousField = in.fieldHeight;
    previousHeight = in.fineHeight;
    if (now - heightAt >= 2000) heightCall = -1;
  }
  // TAWS premature descent alert (PDA, TSO-C151c Appendix 1 §3.2): on the way to a runway, lower than any
  // approach to it would be. The look-ahead is switched off near an aerodrome so a landing stays quiet
  // (Terrain.h's keep-outs), and this is what watches the ground short of the runway there: a third of the
  // accidents the TSO was written for.
  //  - Where: on the look-ahead's way in to a runway (clearance::arriving), so within 15 NM of the runway and closing on
  //    it (or flying an approach to it), never on a departure or a go-around, which are Mode 3's.
  //  - The floor: clearance::prematureFloorFt, by the distance to the nearest point of the runway.
  //  - The height: GPS height over the terrain store's ground under the fix. Within 5 NM, the lower of that
  //    and the height over the runway's elevation: the ground short of a runway is near its level, and a
  //    runway on higher ground than the aircraft is over must still be reached from above. Beyond 5 NM the
  //    ground below alone, so 1,000 ft over a valley is quiet whatever a field on a hill ahead stands at.
  //  - Descending, the height is taken as what a level-off begun after the pilot's delay would leave
  //    (clearance::prematureLossFt). Not raised in a climb of more than 300 fpm: that is the way out.
  //  - Held a quarter second, as the terrain alerts are; once up, until 50 ft over the floor.
  //  - Not with a glide declared, nor once the pilot has said the landing is here, nor inhibited.
  void updatePremature(const AlertInputs& in, uint32_t now) {
    bool watched = in.approaching && !in.terrainInhibit && !in.gliding && !in.glideLanding &&
                   in.airGround != AirGround::Ground;
    float floor = watched ? clearance::prematureFloorFt(in.runwayNm) : NAN;
    float height = in.height;
    bool byRunway = false;
    if (in.runwayNm <= clearance::trafficNm && isfinite(in.overRunwayFt) && !(height <= in.overRunwayFt))
      height = in.overRunwayFt, byRunway = true;
    bool under = false;
    if (isfinite(floor) && isfinite(height)) {
      float sink = isfinite(in.sinkFpm) ? in.sinkFpm : 0;
      float judged = height - clearance::prematureLossFt(sink);
      under = tooLow ? judged < floor + clearance::prematureClearFt : judged < floor && sink > -300;
    }
    if (!under) {
      tooLow = false;
      tooLowSince = 0;
      return;
    }
    if (!tooLowSince) tooLowSince = now ? now : 1;
    if (now - tooLowSince >= 250) tooLow = true;
    lowFt = height;
    lowByRunway = byRunway;
    lowNm = in.runwayNm;
  }
  // TAWS Class B Mode 3, height lost after take-off or a missed approach (TSO-C151c 3.4b). Armed:
  //  - At a lift-off, the airborne state coming from the ground within a mile of where the ground was last
  //    seen and less than 200 ft above it (not a simulator jump). The field is where the altimeter read on
  //    the ground, so a field missing from the stores, or a high one, is the same as any.
  //  - When an approach's missed approach begins, from its touchdown zone.
  //  - At a go-around flown without an approach: below 200 ft over the runway being landed on
  //    (`fieldHeight`, GPS), then climbing at more than 300 fpm. The field is the altimeter's reading at
  //    the lowest point less the GPS height there, so it is the runway on the altimeter's own scale.
  // Each from where it is armed: the 5 NM and the 110 degrees are counted from there. DON'T SINK when the
  // height lost since the highest point exceeds DO-161A's line, 10 ft lost at 50 ft above the field to 70 ft
  // at 700 ft, and until the loss is 5 ft under it. Disarmed above 700 ft, beyond 5 NM, 110 degrees off the
  // track it left on (Garmin's TAWS-B rule, which keeps a low circuit quiet), and on the ground.
  static float milesApart(float latitude, float longitude, float toLatitude, float toLongitude) {
    float north = (toLatitude - latitude) * 60;
    float east = remainderf(toLongitude - longitude, 360) * 60 * cosf(latitude * .017453293f);
    return sqrtf(north * north + east * east);
  }
  // Driving (AlertInputs::driving): no terrain alert, and none held or armed for when it ends.
  void quietGround() {
    terrain = candidate = sinking = laserHeld = Clear;
    byLaser = byObstacle = groundAhead = fromAhead = false;
    laserWasFt = closureFpm = closureShownFpm = laserClosedFt = NAN;
    closingSince = laserUntil = 0;
    tooLow = dontSink = departing = lowOverRunway = false;
    tooLowSince = 0;
    heightCall = -1;
    armed = 0;
    previousHeight = previousField = previousRef = NAN;
    wasGround = true;
  }
  void updateDontSink(const AlertInputs& in) {
    bool placed = isfinite(in.latitude) && isfinite(in.longitude), fieldPlaced = isfinite(fieldLatitude);
    float altitude = in.altitudeFt;
    if (in.airGround == AirGround::Ground) {
      departing = false;
      fieldFt = altitude;
      fieldLatitude = placed ? in.latitude : NAN;
      fieldLongitude = placed ? in.longitude : NAN;
    } else if (in.airGround == AirGround::Airborne && wasGround) {
      departing = isfinite(altitude) && altitude - fieldFt < 200 &&
                  !(placed && fieldPlaced && milesApart(fieldLatitude, fieldLongitude, in.latitude, in.longitude) > 1);
      highestFt = altitude;
      departureTrack = in.track;
    }
    if (in.airGround != AirGround::Unknown) wasGround = in.airGround == AirGround::Ground;
    // Not on the ground, or not known to be, and near enough to the runway left to be leaving it.
    auto goAround = [&](float field) {
      if (!isfinite(altitude) || !isfinite(field) || altitude - field > 700 ||
          in.airGround == AirGround::Ground)
        return;
      departing = true;
      fieldFt = field;
      fieldLatitude = placed ? in.latitude : NAN;
      fieldLongitude = placed ? in.longitude : NAN;
      highestFt = altitude;
      departureTrack = in.track;
    };
    if (in.missedApproach && !wasMissed) goAround(in.missedFieldFt);
    wasMissed = in.missedApproach;
    bool low = in.airGround == AirGround::Airborne && isfinite(in.fieldRefFt) && isfinite(in.fieldHeight);
    if (low && in.fieldHeight < 200) {
      if (!lowOverRunway || in.fieldHeight < lowestField)
        lowestField = in.fieldHeight, lowFieldFt = altitude - in.fieldHeight;
      lowOverRunway = true;
    } else if (!low || in.fieldHeight > 400)
      lowOverRunway = false;
    if (lowOverRunway && in.sinkFpm < -300) {
      if (!departing) goAround(lowFieldFt);
      lowOverRunway = false;
    }
    if (departing && isfinite(altitude)) {
      if (!isfinite(departureTrack)) departureTrack = in.track;
      float above = altitude - fieldFt;
      bool far = placed && fieldPlaced && milesApart(fieldLatitude, fieldLongitude, in.latitude, in.longitude) > 5;
      bool turned = isfinite(in.track) && fabsf(remainderf(in.track - departureTrack, 360)) >= 110;
      if (above > 700 || far || turned) departing = false;
      highestFt = fmaxf(highestFt, altitude);
      float allowed = 10 + (above - 50) * (60.f / 650);
      dontSink =
          departing && !in.glideLanding && above >= 50 && highestFt - altitude > allowed - (dontSink ? 5 : 0);
    } else
      dontSink = false;
  }
};

// Every alert the panel can show, in one table: the words on its banner, its level, how it is said and,
// for one told once, what stays on the display after it. docs/systems/alerting.md has the same table
// with the reasons, and InstrumentChecks holds the code, the phrases and that page to it.
//  - Instruction: a warning that says which way to move the controls, with chevrons. Said again 0.6 s
//    after each phrase, for as long as it lasts.
//  - Urgent: a warning that is a state with no one direction to give. Said as an instruction is.
//  - Condition: a caution that lasts as long as its cause. Said at once and again every 10 s.
//  - Notice: a caution about a system, not the flight path. On screen 8 s in all, said once, waiting
//    for a phrase playing rather than cutting it off; then the mark in `after` keeps it.
//  - Call: an advisory, said once. A callout, a height, or a setting to check.
// GROUND CONTACT and ALTITUDE are said once: the one cannot be flown away from, the other is a drift
// the pilot is already correcting.
struct AlertSpec {
  enum Kind : uint8_t { Instruction, Urgent, Condition, Notice, Call };
  const char* text;
  PanelAlerts::Level level;
  Kind kind;
  bool once;          // Said once, whatever the kind.
  const char* after;  // A notice's lasting mark, or nullptr.
};
constexpr AlertSpec alertSpecs[] = {
    {"GROUND CONTACT", PanelAlerts::Warning, AlertSpec::Urgent, true, nullptr},
    {"STALL", PanelAlerts::Warning, AlertSpec::Urgent, false, nullptr},
    {"PULL UP", PanelAlerts::Warning, AlertSpec::Instruction, false, nullptr},
    {"OVERSPEED", PanelAlerts::Warning, AlertSpec::Urgent, false, nullptr},
    {"PITCH DOWN", PanelAlerts::Warning, AlertSpec::Instruction, false, nullptr},
    {"ROLL LEFT", PanelAlerts::Warning, AlertSpec::Instruction, false, nullptr},
    {"ROLL RIGHT", PanelAlerts::Warning, AlertSpec::Instruction, false, nullptr},
    {"UNUSUAL ATTITUDE", PanelAlerts::Warning, AlertSpec::Urgent, false, nullptr},
    {"PITCH UP", PanelAlerts::Warning, AlertSpec::Instruction, false, nullptr},
    {"TERRAIN", PanelAlerts::Caution, AlertSpec::Condition, false, nullptr},
    {"OBSTACLE", PanelAlerts::Caution, AlertSpec::Condition, false, nullptr},
    {"TOO LOW", PanelAlerts::Caution, AlertSpec::Condition, false, nullptr},
    {"SINK RATE", PanelAlerts::Caution, AlertSpec::Condition, false, nullptr},
    {"DON'T SINK", PanelAlerts::Caution, AlertSpec::Condition, false, nullptr},
    {"APPROACHING STALL", PanelAlerts::Caution, AlertSpec::Condition, false, nullptr},
    {"AIRSPEED LOW", PanelAlerts::Caution, AlertSpec::Condition, false, nullptr},
    {"GLIDEPATH", PanelAlerts::Caution, AlertSpec::Condition, false, nullptr},
    {"ATTITUDE FAIL", PanelAlerts::Caution, AlertSpec::Notice, true, "ATTITUDE flag over the outside view"},
    {"ATT DISAGREE", PanelAlerts::Caution, AlertSpec::Notice, true, "ATT DISAGREE chip"},
    {"IAS DISAGREE", PanelAlerts::Caution, AlertSpec::Notice, true, "IAS DISAGREE under the speed tape"},
    {"AIRSPEED FAIL", PanelAlerts::Caution, AlertSpec::Notice, true, "INOP on the speed tape"},
    {"POD LOST", PanelAlerts::Caution, AlertSpec::Notice, true,
     "POD LOST on the speed tape and the height box"},
    {"POD BATTERY", PanelAlerts::Caution, AlertSpec::Notice, true, "Pod battery, amber, in Settings, Systems"},
    {"PITCH HIGH", PanelAlerts::Caution, AlertSpec::Condition, false, nullptr},
    {"BANK ANGLE", PanelAlerts::Caution, AlertSpec::Condition, false, nullptr},
    {"PITCH LOW", PanelAlerts::Caution, AlertSpec::Condition, false, nullptr},
    {"ALTITUDE", PanelAlerts::Caution, AlertSpec::Condition, true, nullptr},
    {"ALT DISAGREE", PanelAlerts::Caution, AlertSpec::Notice, true, "ALT DISAGREE under the altitude tape"},
    {"CAUTION SPEED", PanelAlerts::Caution, AlertSpec::Condition, false, nullptr},
    {"GPS INTERFERENCE", PanelAlerts::Caution, AlertSpec::Notice, true, "GPS INTERFERENCE chip"},
    {"GPS LOST", PanelAlerts::Caution, AlertSpec::Notice, true, "DR chip"},
    {"TERRAIN FAIL", PanelAlerts::Caution, AlertSpec::Notice, true, "TERRAIN FAIL chip"},
    {"TERRAIN N/A", PanelAlerts::Caution, AlertSpec::Notice, true, "TERRAIN N/A chip"},
    {"APPROACHING MINIMUMS", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"MINIMUMS", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"MISSED APPROACH", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"500 FT", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"400 FT", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"300 FT", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"200 FT", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"100 FT", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"50 FT", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"40 FT", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"30 FT", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"20 FT", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"10 FT", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"CHECK ALTIMETER", PanelAlerts::Advisory, AlertSpec::Call, true, "GPS setting on the altimeter"},
    {"TERRAIN AVAILABLE", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
    {"TERRAIN TEST OK", PanelAlerts::Advisory, AlertSpec::Call, true, nullptr},
};
inline const AlertSpec* alertSpec(const char* text) {
  if (!text) return nullptr;
  for (const AlertSpec& a : alertSpecs)
    if (!strcmp(a.text, text)) return &a;
  return nullptr;
}
inline int PanelAlerts::rankOf(const char* t) {
  const AlertSpec* a = alertSpec(t);
  return a ? 2 * int(a - alertSpecs) : 2 * int(alertSpec("CHECK ALTIMETER") - alertSpecs) - 1;
}

// The terrain alert rules against known answers, run on the unit itself at power-on and in the pilot's
// test (TerrainSelfTest): each function fed a case with one right answer, through the same code the flight
// uses, on a copy of the rules that no flight touches. A wrong answer, from a damaged program or a processor
// that no longer adds up, is named; nullptr when every answer is right. The desktop checks run it too.
inline const char* terrainRulesCheck() {
  auto shows = [](const PanelAlerts& a, const char* text) { return a.text && !strcmp(a.text, text); };
  // The sums the look-ahead is given (TerrainClearance.h).
  using namespace clearance;
  if (requiredFt(Cruise).levelFt != 250 || requiredFt(Landing).descendingFt != 100 ||
      fabsf(warningHeightFt(margins(Cruise, true), -1000) - 284) > 2 || prematureFloorFt(2) != 150 ||
      isfinite(prematureFloorFt(16)))
    return "the clearance sums";
  AlertInputs quiet;
  quiet.airGround = AirGround::Airborne;
  {  // Mode 1: 2,100 fpm at 1,000 ft over the ground is SINK RATE, 3,000 fpm PULL UP, said "Pull up".
    PanelAlerts a;
    AlertInputs in = quiet;
    in.height = 1000, in.sinkFpm = 2100;
    a.update(in, 1000), a.update(in, 1300);
    if (!shows(a, "SINK RATE")) return "the sink rate caution";
    in.sinkFpm = 3000;
    a.update(in, 1400), a.update(in, 1700);
    if (!shows(a, "PULL UP") || strcmp(a.spoken(a.text), "PULL UP")) return "the sink rate warning";
  }
  {  // The path ahead: within the caution's 40 s, TERRAIN, or OBSTACLE for a mast; within 20 s, PULL UP.
    PanelAlerts a;
    AlertInputs in = quiet;
    in.cautionAheadS = 30, in.warningAheadS = in.imminentAheadS = INFINITY, in.aheadSpeed = 50;
    a.update(in, 1000), a.update(in, 1300);
    if (!shows(a, "TERRAIN")) return "the terrain caution";
    in.warningAheadS = 15;
    a.update(in, 1400), a.update(in, 1700);
    if (!shows(a, "PULL UP") || strcmp(a.spoken(a.text), "TERRAIN PULL UP")) return "the terrain warning";
    in.terrainInhibit = true;
    a.update(in, 1800), a.update(in, 2100);
    if (a.text) return "the inhibit";
    PanelAlerts b;
    in = quiet;
    in.cautionAheadS = 30, in.warningAheadS = in.imminentAheadS = INFINITY, in.aheadSpeed = 50;
    in.obstacleAhead = true;
    b.update(in, 1000), b.update(in, 1300);
    if (!shows(b, "OBSTACLE")) return "the obstacle caution";
  }
  {  // Premature descent: 100 ft over the runway 3 NM out is under the 200 ft floor; 300 ft is not.
    PanelAlerts a;
    AlertInputs in = quiet;
    in.approaching = true, in.runwayNm = 3, in.height = in.overRunwayFt = 300, in.sinkFpm = 0;
    a.update(in, 1000), a.update(in, 1300);
    if (a.text) return "the premature descent floor";
    in.height = in.overRunwayFt = 100;
    a.update(in, 1400), a.update(in, 1700);
    if (!shows(a, "TOO LOW")) return "the premature descent alert";
  }
  {  // Mode 3: 50 ft lost 300 ft above the field after a lift-off, where 33 ft is allowed.
    PanelAlerts a;
    AlertInputs in;
    in.airGround = AirGround::Ground, in.altitudeFt = 1000;
    a.update(in, 1000);
    in.airGround = AirGround::Airborne, in.altitudeFt = 1010;
    a.update(in, 1100);
    in.altitudeFt = 1300;
    a.update(in, 1200);
    in.altitudeFt = 1250;
    a.update(in, 1300);
    if (!shows(a, "DON'T SINK")) return "the altitude loss alert";
  }
  {  // The "500": said passing 500 ft over the runway on the way down, armed above 700 ft.
    PanelAlerts a;
    AlertInputs in = quiet;
    in.fieldHeight = 800, in.fieldRefFt = 20, in.sinkFpm = 600;
    a.update(in, 1000);
    in.fieldHeight = 510;
    a.update(in, 1100);
    in.fieldHeight = 495;
    a.update(in, 1200);
    if (!shows(a, "500 FT")) return "the five hundred call";
  }
  return nullptr;
}
