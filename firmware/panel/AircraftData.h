#pragma once
// An aircraft profile: what the panel knows of the aircraft it is in, all of it from that aircraft's
// flight manual. Each is a text file (docs/guides/aircraft-profiles.md): the firmware carries some
// (firmware/panel/aircraft/, built into AircraftBuiltin.h by tools/aircraft.py) and the card's
// aircraft/ folder holds any others, so an aircraft is added without new firmware. Nothing here
// is any one type's: the figures, the climb and landing tables, the load limits and what the
// simulator flies all come from the profile in use.
//
// This file reads a profile and checks it. Which one is flown, the pilot's own changes to its
// figures and its call sign are AircraftProfiles.h's.
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Psram.h"

// The figures the display flies by, the ones the pilot can change in Settings, Aircraft. This is
// sent to the phone whole (PhoneLink.h), so its layout stays as it is: anything new goes in
// AircraftData.
struct AircraftProfile {
  float stallKt, cautionKt, neverExceedKt;
  float glideKt;     // Best glide speed.
  float glideRatio;  // Best glide, still air.
  float climbKt;     // The flight director's FLC speed going up.
  float descentKt;   // Its FLC speed going down.
  float arriveFt;    // Height to arrive with over the field at the end of a glide (Glide.h).
  float landingFt;   // Landing distance over a 50 ft obstacle at sea level, paved (LandingDistance.h).
  // The speed tape's references. VREF also sets the approach category.
  float approachKt;    // VREF: final approach, landing flaps, at the most landing mass.
  float flapsStallKt;  // VS0, stall with landing flaps: the bottom of the white arc.
  float flapsLimitKt;  // VFE with landing flaps: the top of the white arc.
  float rotateKt;      // VR, normal take-off.
  float vyKt;          // VY, best rate of climb, in the take-off configuration.
  // The first rule these figures break, in the names a profile file gives them; none when they are
  // in order. The panel keeps them in order, so a change that would break one is refused.
  const char* fault() const {
    if (!(stallKt >= 25)) return "vs1 is under 25 kt";
    if (!(stallKt < cautionKt)) return "vs1 is not under vno";
    if (!(cautionKt < neverExceedKt)) return "vno is not under vne";
    if (!(neverExceedKt <= 400)) return "vne is over 400 kt";
    if (!(glideKt >= stallKt && glideKt <= cautionKt)) return "vg is not from vs1 to vno";
    if (!(glideRatio >= 4 && glideRatio <= 60)) return "glide-ratio is not from 4 to 60";
    if (!(climbKt >= stallKt + 5 && climbKt <= cautionKt)) return "flc-climb is not from vs1 + 5 to vno";
    if (!(descentKt >= stallKt + 5 && descentKt <= cautionKt)) return "flc-descent is not from vs1 + 5 to vno";
    if (!(arriveFt >= 0 && arriveFt <= 3000)) return "glide-arrival-ft is not from 0 to 3,000";
    if (!(landingFt >= 300 && landingFt <= 10000)) return "landing-distance-ft is not from 300 to 10,000";
    if (!(flapsStallKt >= 25 && flapsStallKt <= stallKt)) return "vs0 is not from 25 kt to vs1";
    if (!(flapsLimitKt > flapsStallKt && flapsLimitKt <= cautionKt)) return "vfe is not over vs0 and up to vno";
    if (!(approachKt >= flapsStallKt && approachKt <= cautionKt)) return "vref is not from vs0 to vno";
    if (!(rotateKt >= flapsStallKt && rotateKt <= cautionKt)) return "vr is not from vs0 to vno";
    if (!(vyKt >= flapsStallKt && vyKt <= cautionKt)) return "vy is not from vs0 to vno";
    return nullptr;
  }
  bool sane() const { return !fault(); }
};
// The approach category from VREF: ICAO Doc 8168 and FAA 14 CFR 97.3 bands, A under 91 kt, B to 120,
// C to 140, D to 165, E above. 0 is A.
inline uint8_t categoryForKt(float vrefKt) {
  return vrefKt < 91 ? 0 : vrefKt <= 120 ? 1 : vrefKt <= 140 ? 2 : vrefKt <= 165 ? 3 : 4;
}

// The manual's rate of climb at the profile's climb speed (FlightDirector.h's terrain escape), and its
// landing distance (LandingDistance.h), by pressure altitude, in standard air.
struct ClimbRow {
  float pressureAltitudeFt, rateFpm;
};
struct LandingRow {
  float pressureAltitudeFt, groundRollFt, over50Ft;
};
using TakeoffRow = LandingRow;  // Its ground roll, and the distance to 50 ft.
// The manual's cruise: at a pressure altitude in standard air, a power setting, the true airspeed it gives and
// the fuel it burns.
struct CruiseRow {
  float pressureAltitudeFt, powerPct, ktas, gph;
};
constexpr unsigned aircraftTableRows = 16, aircraftIdLength = 20;

struct AircraftData {
  // "fw:" and the file's name for one the firmware carries, "sd:" and it for one from the card.
  char id[aircraftIdLength];
  char name[32];       // "Diamond DA40 NG"
  char shortName[12];  // "DA40 NG": the key that picks it, and the phone's
  char type[8];        // ICAO type designator, "DA40"
  char manual[48];     // The manual the figures are from.
  char engine[32];
  char fuel[24];
  char callSign[9];  // The file's; the pilot's own is kept with their changes (AircraftProfiles.h).
  AircraftProfile figures;
  // Speeds the manual publishes that nothing flies by yet. NAN: not published.
  float vxKt = NAN;
  // VX and VY change with altitude: the manual's at one altitude above sea level, for a straight line from the
  // sea-level figure (vx, and vy, the take-off climb's).
  float vxHighFt = NAN, vxHighKt = NAN, vyHighFt = NAN, vyHighKt = NAN;
  float vfeTakeoffKt = NAN;    // VFE with take-off flaps, where the manual gives one apart from landing flaps'.
  char takeoffFlaps[12] = "";  // The take-off flap setting, in the manual's words: "T/O", "10".
  float manoeuvreKt = NAN;     // VA, or VO where the manual gives that instead (manoeuvreIsVo).
  bool manoeuvreIsVo = false;
  float crosswindKt = NAN;     // Demonstrated.
  float ceilingFt = NAN;       // Service ceiling, or the most the manual allows.
  // The airframe. Mass, wing area and power also make the simulator's aircraft (FlightModel.h).
  float massKg = NAN, wingAreaM2 = NAN, powerKw = NAN;
  float landingMassKg = NAN;   // Most landing mass, where it is under the take-off's.
  float turboToFt = 0;         // The engine holds its power to here: 0 for one without a turbocharger.
  float maxRpm = NAN;          // The engine's, or the propeller's for a geared one: the red line on the tachometer.
  char propeller[16] = "";     // "Fixed pitch" or "Constant speed".
  float usableFuelGal = NAN, fuelTotalGal = NAN;
  // Limit load factors, flaps up, for the load's pill (PanelActions.h). Without them in the file, the
  // least CS 23.337 and 14 CFR 23.337 allow a normal-category aircraft: +3.8 g, and -0.4 times that.
  float limitLoadG = 3.8f, limitUnloadG = -1.52f, limitLoadFlapsG = NAN;
  float climbKt = NAN;  // The speed the climb table is flown at.
  // Its power, % of the engine's rated power: 100 is full throttle, which above sea level gives what the air
  // lets an unboosted engine give. The simulator's propeller is fitted to the table at this power.
  float climbPowerPct = 100;
  ClimbRow climb[aircraftTableRows]{};
  LandingRow landing[aircraftTableRows]{};
  TakeoffRow takeoff[aircraftTableRows]{};
  CruiseRow cruise[aircraftTableRows]{};
  uint8_t climbRows = 0, landingRows = 0, takeoffRows = 0, cruiseRows = 0;
  float unpavedRoll = .45f;     // The share of the ground roll an unpaved runway adds, landing.
  float unpavedTakeoff = NAN;   // And taking off, where the manual gives it.
  // The units the file gave, for showing the figures as the manual has them.
  bool massInLb = false, areaInSqFt = false, powerInHp = false, fuelInLitres = false;
  bool fromCard = false;
  uint32_t crc = 0;  // Of the file's text: a card file that changed is read again.
};

namespace aircraftfile {
constexpr float lbPerKg = 2.20462262f, sqFtPerM2 = 10.7639104f, hpPerKw = 1.34102209f, litresPerGal = 3.78541178f;
constexpr float feetPerMetre = 1 / .3048f;

inline uint32_t crc32(const void* data, size_t n, uint32_t crc = 0) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  crc = ~crc;
  for (size_t i = 0; i < n; i++) {
    crc ^= p[i];
    for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (0xEDB88320u & (0u - (crc & 1)));
  }
  return ~crc;
}
// Numbers after a name, as many as are asked for and no more.
inline bool numbers(const char* s, float* out, int count) {
  for (int i = 0; i < count; i++) {
    char* end;
    out[i] = strtof(s, &end);
    if (end == s || !isfinite(out[i])) return false;
    s = end;
  }
  while (isspace((unsigned char)*s)) s++;
  return !*s;
}
inline void copyText(char* to, size_t size, const char* from) {
  snprintf(to, size, "%s", from);
}

// What each name sets, so that the ones a profile must have can be counted.
enum Need : uint32_t {
  NeedName = 1 << 0, NeedShort = 1 << 1, NeedVs0 = 1 << 2, NeedVs1 = 1 << 3, NeedVfe = 1 << 4, NeedVno = 1 << 5,
  NeedVne = 1 << 6, NeedVr = 1 << 7, NeedVy = 1 << 8, NeedVref = 1 << 9, NeedVg = 1 << 10, NeedClimb = 1 << 11,
  NeedDescent = 1 << 12, NeedRatio = 1 << 13, NeedMass = 1 << 14, NeedArea = 1 << 15, NeedPower = 1 << 16,
  NeedClimbKt = 1 << 17, NeedAll = (1 << 18) - 1
};
inline const char* needName(uint32_t missing) {
  static const char* const names[] = {"name", "short", "vs0", "vs1", "vfe", "vno", "vne", "vr", "vy",
                                      "vref", "vg", "flc-climb", "flc-descent", "glide-ratio",
                                      "mass-kg or mass-lb", "wing-area-m2 or wing-area-sqft",
                                      "power-kw or power-hp", "climb-kt"};
  for (int i = 0; i < 18; i++)
    if (missing & (1u << i)) return names[i];
  return "";
}

// Reads a profile from its text into `a`, and checks it. False, with why in `why` (its line, when it is
// one line's), for a file the panel will not fly by: nothing it holds is then used.
inline bool parse(const char* text, size_t length, const char* id, AircraftData& a, char* why, size_t whySize) {
  a = AircraftData{};
  copyText(a.id, sizeof(a.id), id);
  a.figures.arriveFt = NAN;
  a.figures.landingFt = NAN;
  a.crc = crc32(text, length);
  uint32_t have = 0;
  bool headed = false;
  int lineNumber = 0;
  const char *p = text, *end = text + length;
  auto fail = [&](const char* format, const char* detail) {
    char what[112];
    snprintf(what, sizeof(what), format, detail);
    if (lineNumber)
      snprintf(why, whySize, "Line %d: %s", lineNumber, what);
    else
      snprintf(why, whySize, "%s", what);
    if (whySize) why[0] = char(toupper((unsigned char)why[0]));
    return false;
  };
  while (p < end) {
    const char* stop = static_cast<const char*>(memchr(p, '\n', size_t(end - p)));
    if (!stop) stop = end;
    lineNumber++;
    char line[160];
    size_t n = size_t(stop - p);
    if (n >= sizeof(line)) return fail("longer than %s characters", "159");
    memcpy(line, p, n);
    line[n] = 0;
    p = stop + (stop < end);
    if (char* hash = strchr(line, '#')) *hash = 0;
    char* s = line;
    while (isspace((unsigned char)*s)) s++;
    size_t m = strlen(s);
    while (m && isspace((unsigned char)s[m - 1])) s[--m] = 0;
    if (!*s) continue;
    char* rest = s;
    while (*rest && !isspace((unsigned char)*rest)) rest++;
    if (*rest) *rest++ = 0;
    while (isspace((unsigned char)*rest)) rest++;
    const char* key = s;
    if (!headed) {
      if (strcmp(key, "true-horizon-aircraft") || strcmp(rest, "1"))
        return fail("%s", "not a profile: the first line must be \"true-horizon-aircraft 1\"");
      headed = true;
      continue;
    }
    float v[4];
    auto one = [&](float& to, uint32_t need = 0) {
      if (!numbers(rest, v, 1)) return false;
      to = v[0];
      have |= need;
      return true;
    };
    bool ok = true;
    AircraftProfile& f = a.figures;
    if (!strcmp(key, "name")) copyText(a.name, sizeof(a.name), rest), have |= NeedName;
    else if (!strcmp(key, "short")) copyText(a.shortName, sizeof(a.shortName), rest), have |= NeedShort;
    else if (!strcmp(key, "type")) copyText(a.type, sizeof(a.type), rest);
    else if (!strcmp(key, "manual")) copyText(a.manual, sizeof(a.manual), rest);
    else if (!strcmp(key, "engine")) copyText(a.engine, sizeof(a.engine), rest);
    else if (!strcmp(key, "fuel")) copyText(a.fuel, sizeof(a.fuel), rest);
    else if (!strcmp(key, "callsign")) copyText(a.callSign, sizeof(a.callSign), rest);
    else if (!strcmp(key, "vs0")) ok = one(f.flapsStallKt, NeedVs0);
    else if (!strcmp(key, "vs1")) ok = one(f.stallKt, NeedVs1);
    else if (!strcmp(key, "vfe")) ok = one(f.flapsLimitKt, NeedVfe);
    else if (!strcmp(key, "vno")) ok = one(f.cautionKt, NeedVno);
    else if (!strcmp(key, "vne")) ok = one(f.neverExceedKt, NeedVne);
    else if (!strcmp(key, "vr")) ok = one(f.rotateKt, NeedVr);
    else if (!strcmp(key, "vy")) ok = one(f.vyKt, NeedVy);
    else if (!strcmp(key, "vref")) ok = one(f.approachKt, NeedVref);
    else if (!strcmp(key, "vg")) ok = one(f.glideKt, NeedVg);
    else if (!strcmp(key, "flc-climb")) ok = one(f.climbKt, NeedClimb);
    else if (!strcmp(key, "flc-descent")) ok = one(f.descentKt, NeedDescent);
    else if (!strcmp(key, "glide-ratio")) ok = one(f.glideRatio, NeedRatio);
    else if (!strcmp(key, "glide-arrival-ft")) ok = one(f.arriveFt);
    else if (!strcmp(key, "landing-distance-ft")) ok = one(f.landingFt);
    else if (!strcmp(key, "vx")) ok = one(a.vxKt);
    else if (!strcmp(key, "va")) ok = one(a.manoeuvreKt), a.manoeuvreIsVo = false;
    else if (!strcmp(key, "vo")) ok = one(a.manoeuvreKt), a.manoeuvreIsVo = true;
    else if (!strcmp(key, "crosswind-kt")) ok = one(a.crosswindKt);
    else if (!strcmp(key, "ceiling-ft")) ok = one(a.ceilingFt);
    else if (!strcmp(key, "mass-kg")) ok = one(a.massKg, NeedMass), a.massInLb = false;
    else if (!strcmp(key, "mass-lb")) ok = one(a.massKg, NeedMass), a.massKg /= lbPerKg, a.massInLb = true;
    else if (!strcmp(key, "wing-area-m2")) ok = one(a.wingAreaM2, NeedArea), a.areaInSqFt = false;
    else if (!strcmp(key, "wing-area-sqft")) ok = one(a.wingAreaM2, NeedArea), a.wingAreaM2 /= sqFtPerM2, a.areaInSqFt = true;
    else if (!strcmp(key, "power-kw")) ok = one(a.powerKw, NeedPower), a.powerInHp = false;
    else if (!strcmp(key, "power-hp")) ok = one(a.powerKw, NeedPower), a.powerKw /= hpPerKw, a.powerInHp = true;
    else if (!strcmp(key, "turbo-to-ft")) ok = one(a.turboToFt);
    else if (!strcmp(key, "usable-fuel-gal")) ok = one(a.usableFuelGal), a.fuelInLitres = false;
    else if (!strcmp(key, "usable-fuel-l")) ok = one(a.usableFuelGal), a.usableFuelGal /= litresPerGal, a.fuelInLitres = true;
    else if (!strcmp(key, "fuel-total-gal")) ok = one(a.fuelTotalGal);
    else if (!strcmp(key, "fuel-total-l")) ok = one(a.fuelTotalGal), a.fuelTotalGal /= litresPerGal;
    else if (!strcmp(key, "landing-mass-kg")) ok = one(a.landingMassKg);
    else if (!strcmp(key, "landing-mass-lb")) ok = one(a.landingMassKg), a.landingMassKg /= lbPerKg;
    else if (!strcmp(key, "max-rpm")) ok = one(a.maxRpm);
    else if (!strcmp(key, "propeller")) copyText(a.propeller, sizeof(a.propeller), rest);
    else if (!strcmp(key, "vfe-takeoff")) ok = one(a.vfeTakeoffKt);
    else if (!strcmp(key, "takeoff-flaps")) copyText(a.takeoffFlaps, sizeof(a.takeoffFlaps), rest);
    else if (!strcmp(key, "vx-high") || !strcmp(key, "vy-high")) {
      ok = numbers(rest, v, 2);
      (key[1] == 'x' ? a.vxHighFt : a.vyHighFt) = v[0];
      (key[1] == 'x' ? a.vxHighKt : a.vyHighKt) = v[1];
    } else if (!strcmp(key, "cruise-row") || !strcmp(key, "cruise-row-l")) {
      if (a.cruiseRows == aircraftTableRows) return fail("more than %s cruise rows", "16");
      ok = numbers(rest, v, 4);
      a.cruise[a.cruiseRows++] = {v[0], v[1], v[2], key[10] == '-' ? v[3] / litresPerGal : v[3]};
    } else if (!strcmp(key, "takeoff-row-ft") || !strcmp(key, "takeoff-row-m")) {
      if (a.takeoffRows == aircraftTableRows) return fail("more than %s take-off rows", "16");
      ok = numbers(rest, v, 3);
      float k = key[12] == 'm' ? feetPerMetre : 1;
      a.takeoff[a.takeoffRows++] = {v[0], v[1] * k, v[2] * k};
    } else if (!strcmp(key, "unpaved-takeoff")) ok = one(a.unpavedTakeoff);
    else if (!strcmp(key, "load-limits")) {
      ok = numbers(rest, v, 2);
      a.limitLoadG = v[0], a.limitUnloadG = v[1];
    } else if (!strcmp(key, "load-limit-flaps")) ok = one(a.limitLoadFlapsG);
    else if (!strcmp(key, "climb-kt")) ok = one(a.climbKt, NeedClimbKt);
    else if (!strcmp(key, "climb-power")) {
      ok = one(a.climbPowerPct);
      if (ok && !(a.climbPowerPct >= 30 && a.climbPowerPct <= 100)) return fail("climb-power is not from %s", "30 to 100");
    }
    else if (!strcmp(key, "climb-row")) {
      if (a.climbRows == aircraftTableRows) return fail("more than %s climb rows", "16");
      ok = numbers(rest, v, 2);
      a.climb[a.climbRows++] = {v[0], v[1]};
    } else if (!strcmp(key, "landing-row-ft") || !strcmp(key, "landing-row-m")) {
      if (a.landingRows == aircraftTableRows) return fail("more than %s landing rows", "16");
      ok = numbers(rest, v, 3);
      float k = key[12] == 'm' ? feetPerMetre : 1;
      a.landing[a.landingRows++] = {v[0], v[1] * k, v[2] * k};
    } else if (!strcmp(key, "unpaved-roll")) ok = one(a.unpavedRoll);
    else
      return fail("no such name, \"%.32s\"", key);
    if (!ok) return fail("\"%.32s\" needs its numbers, and nothing else", key);
  }
  lineNumber = 0;  // What follows is the whole file's.
  if (!headed) return fail("%s", "empty: the first line must be \"true-horizon-aircraft 1\"");
  if ((have & NeedAll) != NeedAll) return fail("no %s", needName(NeedAll & ~have));
  // The tables: two rows at least, by rising altitude, each figure positive and in reason.
  if (a.climbRows < 2) return fail("%s", "the climb table needs two rows at least");
  if (a.landingRows < 2) return fail("%s", "the landing table needs two rows at least");
  for (unsigned i = 0; i < a.climbRows; i++) {
    const ClimbRow& r = a.climb[i];
    if (i && r.pressureAltitudeFt <= a.climb[i - 1].pressureAltitudeFt) return fail("%s", "climb rows must rise in altitude");
    if (!(r.rateFpm > 0 && r.rateFpm <= 6000) || r.pressureAltitudeFt < -2000) return fail("%s", "a climb row is out of reason");
  }
  for (unsigned i = 0; i < a.landingRows; i++) {
    const LandingRow& r = a.landing[i];
    if (i && r.pressureAltitudeFt <= a.landing[i - 1].pressureAltitudeFt)
      return fail("%s", "landing rows must rise in altitude");
    if (!(r.groundRollFt > 0 && r.groundRollFt < r.over50Ft && r.over50Ft <= 20000) || r.pressureAltitudeFt < -2000)
      return fail("%s", "a landing row is out of reason: ground roll, then the longer distance over 50 ft");
  }
  // The take-off table may be left out; one given has two rows at least, as the landing's.
  if (a.takeoffRows == 1) return fail("%s", "the take-off table needs two rows at least");
  for (unsigned i = 0; i < a.takeoffRows; i++) {
    const TakeoffRow& r = a.takeoff[i];
    if (i && r.pressureAltitudeFt <= a.takeoff[i - 1].pressureAltitudeFt)
      return fail("%s", "take-off rows must rise in altitude");
    if (!(r.groundRollFt > 0 && r.groundRollFt < r.over50Ft && r.over50Ft <= 20000) || r.pressureAltitudeFt < -2000)
      return fail("%s", "a take-off row is out of reason: ground roll, then the longer distance to 50 ft");
  }
  // Cruise rows, in the manual's order; each in reason.
  for (unsigned i = 0; i < a.cruiseRows; i++) {
    const CruiseRow& r = a.cruise[i];
    if (!(r.pressureAltitudeFt >= -2000 && r.pressureAltitudeFt <= 45000 && r.powerPct > 0 && r.powerPct <= 100 && r.ktas > 0 &&
          r.ktas <= 400 && r.gph > 0 && r.gph <= 500))
      return fail("%s", "a cruise row is out of reason: altitude, % power, KTAS, then fuel an hour");
  }
  // What the file may leave out: the landing distance is the table's at sea level, rounded up to the next
  // 50 ft, and the height to arrive over a field with is 1,000 ft, a circuit's worth.
  AircraftProfile& f = a.figures;
  if (!isfinite(f.landingFt)) f.landingFt = ceilf(a.landing[0].over50Ft / 50) * 50;
  if (!isfinite(f.arriveFt)) f.arriveFt = 1000;
  if (const char* wrong = f.fault()) return fail("%s", wrong);
  if (!(a.massKg >= 150 && a.massKg <= 6000)) return fail("%s", "the mass is not from 150 to 6,000 kg");
  if (!(a.wingAreaM2 >= 3 && a.wingAreaM2 <= 60)) return fail("%s", "the wing area is not from 3 to 60 m2");
  if (!(a.powerKw >= 15 && a.powerKw <= 800)) return fail("%s", "the power is not from 15 to 800 kW");
  if (!(a.turboToFt >= 0 && a.turboToFt <= 40000)) return fail("%s", "turbo-to-ft is not from 0 to 40,000");
  if (!(a.climbKt >= f.flapsStallKt && a.climbKt <= f.cautionKt)) return fail("%s", "climb-kt is not from vs0 to vno");
  if (isfinite(a.vxKt) && !(a.vxKt >= f.flapsStallKt && a.vxKt <= f.vyKt)) return fail("%s", "vx is not from vs0 to vy");
  if (isfinite(a.manoeuvreKt) && !(a.manoeuvreKt >= f.stallKt && a.manoeuvreKt <= f.neverExceedKt))
    return fail("%s", "va or vo is not from vs1 to vne");
  if (isfinite(a.crosswindKt) && !(a.crosswindKt > 0 && a.crosswindKt <= 60)) return fail("%s", "crosswind-kt is not from 0 to 60");
  if (isfinite(a.ceilingFt) && !(a.ceilingFt >= 1000 && a.ceilingFt <= 45000))
    return fail("%s", "ceiling-ft is not from 1,000 to 45,000");
  if (!(a.limitLoadG >= 2 && a.limitLoadG <= 10 && a.limitUnloadG < 0 && a.limitUnloadG >= -6))
    return fail("%s", "load-limits are not from +2 to +10 g, then from 0 to -6 g");
  if (isfinite(a.limitLoadFlapsG) && !(a.limitLoadFlapsG > 0 && a.limitLoadFlapsG <= a.limitLoadG))
    return fail("%s", "load-limit-flaps is not over 0 and up to the flaps-up limit");
  if (isfinite(a.usableFuelGal) && !(a.usableFuelGal > 0 && a.usableFuelGal <= 2000)) return fail("%s", "the usable fuel is out of reason");
  if (isfinite(a.fuelTotalGal) && !(a.fuelTotalGal > 0 && a.fuelTotalGal <= 2000 && !(a.fuelTotalGal < a.usableFuelGal)))
    return fail("%s", "fuel-total is out of reason, or under the usable fuel");
  if (!(a.unpavedRoll >= 0 && a.unpavedRoll <= 2)) return fail("%s", "unpaved-roll is not from 0 to 2");
  if (isfinite(a.unpavedTakeoff) && !(a.unpavedTakeoff >= 0 && a.unpavedTakeoff <= 2)) return fail("%s", "unpaved-takeoff is not from 0 to 2");
  if (isfinite(a.landingMassKg) && !(a.landingMassKg >= a.massKg * .5f && a.landingMassKg <= a.massKg))
    return fail("%s", "the landing mass is not from half the mass to the mass");
  if (isfinite(a.maxRpm) && !(a.maxRpm >= 1000 && a.maxRpm <= 10000)) return fail("%s", "max-rpm is not from 1,000 to 10,000");
  if (isfinite(a.vfeTakeoffKt) && !(a.vfeTakeoffKt >= f.flapsLimitKt && a.vfeTakeoffKt <= f.cautionKt))
    return fail("%s", "vfe-takeoff is not from vfe to vno");
  if (isfinite(a.vxHighKt) && !(isfinite(a.vxKt) && a.vxHighFt >= 1000 && a.vxHighFt <= 45000 && a.vxHighKt >= f.flapsStallKt &&
                                a.vxHighKt <= f.cautionKt))
    return fail("%s", "vx-high needs vx, an altitude from 1,000 to 45,000 ft and a speed from vs0 to vno");
  if (isfinite(a.vyHighKt) &&
      !(a.vyHighFt >= 1000 && a.vyHighFt <= 45000 && a.vyHighKt >= f.flapsStallKt && a.vyHighKt <= f.cautionKt))
    return fail("%s", "vy-high needs an altitude from 1,000 to 45,000 ft and a speed from vs0 to vno");
  return true;
}
}  // namespace aircraftfile

#include "AircraftBuiltin.h"

// The firmware's own profiles, read from their text. The first is the one a new panel flies.
inline bool builtinAircraft(unsigned index, AircraftData& a) {
  if (index >= builtinaircraft::count) return false;
  char id[aircraftIdLength], why[96];
  snprintf(id, sizeof(id), "fw:%s", builtinaircraft::files[index].id);
  const char* text = builtinaircraft::files[index].text;
  return aircraftfile::parse(text, strlen(text), id, a, why, sizeof(why));
}
// The profile flown, as its file has it, in PSRAM: setup() moves it there (psram::rehome) before any task
// can see it. The pilot's own changes to its figures are in `aircraft` (PanelState.h), not here.
inline AircraftData* flownAircraft = [] {
  AircraftData* a = psram::make<AircraftData>();
  if (a) builtinAircraft(0, *a);
  return a;
}();
