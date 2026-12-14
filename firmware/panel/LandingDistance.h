#pragma once
// How long a runway this aircraft needs at a given field. Every number is the flight manual's, from
// the profile in use (AircraftData.h): its landing table (on a dry, paved, level runway, no wind, in
// standard air, by pressure altitude) and what an unpaved runway adds to the ground roll. The panel
// chooses none of its own. The database says only hard or soft, so a soft runway, or one whose
// surface it does not know, takes the profile's figure for unpaved, its larger one where the manual
// gives two.

// The landing distance over a 50 ft obstacle at a field of this elevation, in feet. The manual's
// rule is that the runway must be at least this long. NAN where the manual has no figure: the
// elevation is unknown, or above its table.
//
// The table gives how the distance grows with altitude and on grass. Its size is the profile's
// Landing distance: the sea-level, paved figure for the mass flown, set in Settings. The
// field's elevation stands for its pressure altitude and the air is taken as standard, so a
// hot day or a low altimeter setting needs more than this. A field below sea level takes the
// sea-level row. Wind, a wet runway and slope are not known and not applied.
inline float landingNeedFt(int elevationFt, bool paved) {
  const AircraftData& a = *flownAircraft;
  const LandingRow* rows = a.landing;
  unsigned count = a.landingRows;
  if (count < 2 || elevationFt == unknownElevation || elevationFt > rows[count - 1].pressureAltitudeFt) return NAN;
  float at = fmaxf(rows[0].pressureAltitudeFt, float(elevationFt));
  unsigned i = 1;
  while (i < count - 1 && rows[i].pressureAltitudeFt < at) i++;
  const LandingRow &low = rows[i - 1], &high = rows[i];
  float t = (at - low.pressureAltitudeFt) / (high.pressureAltitudeFt - low.pressureAltitudeFt);
  float roll = low.groundRollFt + (high.groundRollFt - low.groundRollFt) * t;
  float over50 = low.over50Ft + (high.over50Ft - low.over50Ft) * t;
  return aircraft.landingFt * ((over50 + (paved ? 0 : a.unpavedRoll * roll)) / rows[0].over50Ft);
}
inline float landingNeedFt(const navdata::Airport& a) {
  return landingNeedFt(a.elevationFt, ((a.flags >> 2) & 3) == 1);
}
// Whether the aerodrome's longest runway is long enough to be offered. Lengths are stored in
// hundreds of feet rounded down, so one that passes is at least as long as the need. A runway
// of unknown length, or a field the manual has no figure for, is not offered.
inline bool runwayLongEnough(const navdata::Airport& a) {
  float need = landingNeedFt(a);
  return a.runwayHundredsFt && isfinite(need) && a.runwayHundredsFt * 100 >= need;
}
