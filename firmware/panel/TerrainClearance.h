#pragma once
// The clearance the terrain look-ahead asks of the path, by phase of flight, as a TAWS does.
// The class is C, the FAA's for small aeroplanes that no rule asks a TAWS of: TSO-C151c (2012),
// Appendix 3, which is Class B with the changes it lists. Its three phases (§1.1), the required
// terrain clearance of its alternate Table 3.1.1, and level flight as within 200 fpm (§1.3).
// The recovery a warning allows for is a pilot's delay, then a pull to level flight. The tests
// of Appendix 3 may assume a pull of 1 g; the panel assumes the quarter g of Appendix 2, which
// a pilot startled in cloud will make, so its warning comes earlier and still inside the
// tables' column F. Pure sums, so GuidanceChecks checks them without a terrain store;
// Terrain.h applies them to the path ahead.
#include <math.h>
#include <stdint.h>

namespace clearance {
enum Phase : uint8_t { Cruise, Landing, Takeoff };
inline const char* phaseName(Phase p) {
  return p == Landing ? "landing" : p == Takeoff ? "take-off" : "cruise";
}

// Appendix 3 §1.1. Landing: inside the traffic area, the distance to the nearest runway
// threshold falling, below 1,000 ft. Take-off: climbing, inside it, the distance rising, below
// 1,000 ft. Cruise: everywhere else. The traffic area is taken as 5 NM from the threshold, and
// the 1,000 ft as above it. The landing begins 100 ft under that and is held up to it: the usual circuit
// is flown at 1,000 ft, and begun at 1,000 ft it went landing, cruise and landing again along the downwind.
constexpr float trafficNm = 5, landingCeilingFt = 1000, landingBeginsFt = 900;
// The take-off ends 1,000 ft above the runway left, 5 NM from where the aircraft lifted off,
// or back on the ground.
constexpr float takeoffEndFt = 1000, takeoffNm = 5;
constexpr float overRunwayNm = 1;
// The way in to a runway, for the premature descent (§3.2, which Appendix 3 leaves as written):
// within 15 NM of the nearest threshold, closing, and at or below a line from 3,500 ft above it
// at 15 NM to 1,900 ft at 5 NM and inside, which is §10.2's terminal area of Class B. It is not
// a phase and changes no clearance.
constexpr float arrivalNm = 15, arrivalInnerFt = 1900;
inline float arrivalCeilingFt(float nm) {
  return arrivalInnerFt + (fminf(fmaxf(nm, trafficNm), arrivalNm) - trafficNm) * 160;
}

// Where the aircraft is against the nearest runway threshold: how far, how high above it,
// and the angle between the track and the bearing to it, 0 to 180. Under 90 the range is
// falling: closing, as §10.2 and §10.3 ask. NAN distance: no runway known.
struct Place {
  float nm = NAN, aboveFt = NAN, offDeg = 180;
};
// The phase, held against each edge it is in by 0.2 NM, 100 ft (inside the 1,000) and 10 degrees, so flying
// along an edge (or abeam a field, where closing turns to opening) does not flip the
// clearance back and forth. With an approach flown to a runway (`inbound`, not on its missed
// approach) the range need not be closing: a downwind, a base, a procedure turn or a hold
// opens it by design.
inline Phase phaseOf(const Place& p, bool departing, Phase was, bool inbound = false) {
  if (departing) return Takeoff;
  if (!(p.nm <= trafficNm + .2f) || !isfinite(p.aboveFt)) return Cruise;
  bool held = was == Landing;
  // Over the threshold and down the runway the nearest threshold is behind until the far end's is nearer:
  // a landing, or a low pass, stays in the landing's clearances. Within a mile of it, never above 1,000 ft.
  if (held && p.nm <= overRunwayNm && p.aboveFt <= landingCeilingFt) return Landing;
  if (!inbound && !(p.offDeg < (held ? 100 : 90))) return Cruise;
  if (p.nm <= trafficNm + (held ? .2f : 0) && p.aboveFt <= (held ? landingCeilingFt : landingBeginsFt)) return Landing;
  return Cruise;
}
// On the way in to a runway, for the premature descent: held against its edges as the phase is.
inline bool arriving(const Place& p, bool was, bool inbound = false) {
  if (!(p.nm <= arrivalNm + (was ? .2f : 0)) || !isfinite(p.aboveFt)) return false;
  if (!inbound && !(p.offDeg < (was ? 100 : 90))) return false;
  return p.aboveFt <= arrivalCeilingFt(p.nm) + (was ? 100 : 0);
}

// Appendix 3's alternate Table 3.1.1, feet: cruise 250 level and 200 descending, landing 150
// and 100, take-off 100 (Note 1: alert within 100 ft, not above 250). The figures of "small
// aircraft flying visually": Class B asks 700 and 500 en route.
struct Required {
  float levelFt, descendingFt;
};
inline Required requiredFt(Phase p) {
  switch (p) {
    case Landing:
      return {150, 100};
    case Takeoff:
      return {100, 100};
    default:
      return {250, 200};
  }
}
// The height a pilot levels off at with no alert, over the ground, in the tables' column F: the
// alternate table's own obstacle clearance, 500 ft in cruise and 250 ft landing.
inline float levelOffFt(Phase p) {
  return p == Landing ? 250 : 500;
}
// Level flight is within 200 fpm either way (Appendix 3 §1.3). Descending below -300 fpm, and
// level again above -200, so a descent near the edge keeps one figure. The tables' slowest
// descent is 500 fpm.
inline bool descending(float fpm, bool was) {
  return fpm < (was ? -200 : -300);
}

// The pilot's delay before the recovery, Appendix 3 §1.2c and §1.6c: 3 s in cruise, 1 s
// nearer a field. The panel adds 1 s for its own lag: the fix's age, the frame and the
// alert's 250 ms debounce. Then a pull of 0.25 g to level flight.
constexpr float pullMps2 = .25f * 9.80665f, panelLagS = 1;
inline float reactionS(Phase p) {
  return (p == Cruise ? 3 : 1) + panelLagS;
}
// The caution's lead: the level-off a pilot flying by hand begins ahead of the level by 10 %
// of the vertical speed (Appendix 3 §1.2c Note 4, §4.2). 10 % of the rate in feet a minute is
// 6 s of it.
constexpr float cautionLeadS = 6;
// Height lost descending at `sink` (positive down, per second) for `lead` seconds, then
// levelling off at 0.25 g: Tables A and E, columns B and C, which take 1 g. In metres with
// metres a second; times 1/0.3048 for feet.
inline float levelOffLoss(float sink, float lead) {
  return sink > 0 ? sink * lead + sink * sink / (2 * pullMps2) : 0;
}

// Imminent impact (§3.1.2, Appendix 2 §2.0 and Table G): ground above the path, as a ridge or a
// mast ahead of level flight. The TSO's recovery is a pilot's delay, then a pull of a quarter g
// to a constant 6 degree climb, which must clear it. So the warning also comes when that climb,
// begun after the pilot's reaction, would no longer clear the ground ahead by the warning's
// margin, within the caution's 40 s: a ridge too tall to be climbed over in the last 20 s is
// warned of when it still can be. A climb steeper than 6 degrees already is kept.
constexpr float climbOutDeg = 6, imminentS = 40;
// The look-ahead's minute, and how far it looks while an alert is up: an aircraft that slows (a zoom, a climb
// at the climb speed from cruise) carries what it was told of further off in seconds than the alerts' 5 s
// of hold, and the alert went and came back (PanelAlerts.h holds it by the speed it was raised at).
constexpr int horizonS = 60, heldHorizonS = 80;
// The same climb-out looked for over the whole minute, for a caution before that warning: level at 1,000 ft
// toward the CN Tower, 2,055 ft at its top, the caution's path and the climb-out met it at the same second,
// so PULL UP came 40 s out with nothing before it, and a climb straight on from there cannot clear a tower
// 1,000 ft over the path. 20 s of OBSTACLE first leaves room to turn.
constexpr float imminentCautionS = 60;
// Height gained `t` seconds on, metres: climbing at `climb` (m/s, up positive) for `lead` seconds,
// then pulling at a quarter g to the climb-out's rate at `speed` (m/s over the ground), held.
inline float climbOutGain(float climb, float speed, float t, float lead) {
  float target = fmaxf(climb, speed * tanf(climbOutDeg * .017453293f));
  if (t <= lead) return climb * t;
  float pulling = t - lead, pullS = (target - climb) / pullMps2;
  if (pulling <= pullS) return climb * t + .5f * pullMps2 * pulling * pulling;
  return climb * (lead + pullS) + .5f * pullMps2 * pullS * pullS + target * (pulling - pullS);
}

// Premature descent (§3.2, Appendix 2 §3.0 and Table H): on the way to a runway, lower than any approach
// to it would be. The TSO defines no surface and leaves it to the maker, with three cases that must stay
// quiet: 800 ft above the field within 5 NM (a circuit), 1,000 ft above the ground 10 to 15 NM out, and a
// circling minimum 300 ft above the obstacles within 2 NM. The floor here, by the distance to the runway:
// none within half a mile (the landing itself), 150 ft at 2 NM, 300 ft at 5 NM, 400 ft at 12 NM and 500 ft
// at 15 NM, straight between the points, nothing beyond. Under every one of the three cases, and under a
// 250 ft minimum descent altitude flown 50 ft low from 3 NM in (Appendix 2 §5.1). NAN where there is none.
constexpr float prematureEndNm = .5f, prematureClearFt = 50;
constexpr float prematureFloor[5][2] = {{prematureEndNm, 0}, {2, 150}, {trafficNm, 300}, {12, 400}, {arrivalNm, 500}};
inline float prematureFloorFt(float nm) {
  if (!(nm >= prematureFloor[0][0] && nm <= prematureFloor[4][0])) return NAN;
  int i = 1;
  while (i < 4 && nm > prematureFloor[i][0]) i++;
  const float *a = prematureFloor[i - 1], *b = prematureFloor[i];
  return a[1] + (b[1] - a[1]) * (nm - a[0]) / (b[0] - a[0]);
}
// The height a descent at `sinkFpm` (positive down) is judged by: the height now less what the pilot's
// delay near a field and a quarter-g level-off lose (reactionS, levelOffLoss), so the alert comes while
// that level-off still ends above the floor. Feet.
inline float prematureLossFt(float sinkFpm) {
  return sinkFpm > 0 ? levelOffLoss(sinkFpm * .3048f / 60, reactionS(Landing)) / .3048f : 0;
}

// What the look-ahead is given: the clearance the caution asks of the path, the margin the
// warning's recovery must keep, and how long each waits before levelling off. Metres and
// seconds. The default is cruise, the widest. `imminentM` is the warning's margin for the
// climb-out, more by `heldM` while PULL UP is up so that it clears only once the climb does.
constexpr float levelWarningM = 15, heldM = 15;
struct Margins {
  float cautionM = 250 * .3048f, warningM = 200 * .3048f, imminentM = 200 * .3048f;
  float cautionLeadS = clearance::cautionLeadS, warningLeadS = 3 + panelLagS;
};
inline Margins margins(Phase p, bool down) {
  Required r = requiredFt(p);
  Margins m;
  m.cautionM = (down ? r.descendingFt : r.levelFt) * .3048f;
  // Tables A and E: descending, the recovery keeps the descending figure, 200 or 100 ft.
  // Level or climbing there is no descent to recover from, and Table B asks only for the caution:
  // the warning is the path itself coming within 15 m (49 ft) of the ground, rising ground ahead.
  // Else level flight at 190 ft over flat ground in cruise would be told to pull up.
  m.warningM = m.imminentM = down ? r.descendingFt * .3048f : levelWarningM;
  m.warningLeadS = reactionS(p);
  return m;
}
// Over flat ground, descending at `fpm` (negative down): the heights above it at which the
// look-ahead raises the caution and the warning, in feet. Its sums, for the checks against
// Appendix 2's tables.
inline float cautionHeightFt(const Margins& m, float fpm) {
  return (m.cautionM + levelOffLoss(-fpm * .3048f / 60, m.cautionLeadS)) / .3048f;
}
inline float warningHeightFt(const Margins& m, float fpm) {
  return (m.warningM + levelOffLoss(-fpm * .3048f / 60, m.warningLeadS)) / .3048f;
}
}  // namespace clearance
