#pragma once
// How fast this aircraft can climb, for the flight director's terrain escape (FlightDirector.h): whether
// climbing straight ahead clears the ground, or the way out is a turn. Every number is the flight
// manual's, from the profile in use (AircraftData.h): its climb table, at its climb speed, in standard
// air, at the mass the manual gives it for. The panel chooses none of its own. The mass flown is not
// known, so a profile takes the heaviest: lighter climbs better.
#include "AircraftData.h"

// The rate of climb at this pressure altitude, ft/min. Standard air: a hot day climbs less. Below the
// table its first row; above it its top row, the most the manual says.
inline float climbRateFpm(float pressureAltitudeFt, const AircraftData& a = *flownAircraft) {
  if (!isfinite(pressureAltitudeFt) || a.climbRows < 2) return NAN;
  const ClimbRow* rows = a.climb;
  unsigned count = a.climbRows;
  float at = fmaxf(rows[0].pressureAltitudeFt, fminf(rows[count - 1].pressureAltitudeFt, pressureAltitudeFt));
  unsigned i = 1;
  while (i < count - 1 && rows[i].pressureAltitudeFt < at) i++;
  const ClimbRow &low = rows[i - 1], &high = rows[i];
  float t = (at - low.pressureAltitudeFt) / (high.pressureAltitudeFt - low.pressureAltitudeFt);
  return low.rateFpm + (high.rateFpm - low.rateFpm) * t;
}
