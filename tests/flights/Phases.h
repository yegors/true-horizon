// Phases: flown by tests/Flights.cpp. The phases and procedures between the others: the traffic pattern
// at an uncontrolled field, landings in a crosswind and a tailwind, a take-off at a high density altitude,
// a missed approach to its hold and a second approach, a non-precision approach's steps, and the cruise's
// own changes (the top of the climb, the top of the descent, a wind that shifts).

namespace phases {

// Where the aircraft is against a runway end, by the truth (what the pilot sees out of the window): along
// its course from the threshold, and to the right of its centreline, in NM.
void runwayFrame(const RunwayEnd& r, float& alongNm, float& rightNm) {
  double n = metresNorth(r.latitude, simLatitudeNow()),
         e = metresEast(r.latitude, r.longitude, simLongitudeNow());
  float c = r.trueCourse * 0.0174533f;
  alongNm = float(n * cos(c) + e * sin(c)) / 1852;
  rightNm = float(-n * sin(c) + e * cos(c)) / 1852;
}
inline float magnetic(float trueDeg) {
  return fmodf(north.shown(trueDeg) + 360, 360);
}
// Alerts at caution or warning level, each onset, as "TEXT at 12 s".
std::vector<std::string> loudAlerts() {
  std::vector<std::string> out;
  for (auto& e : events)
    if (e.kind == "ALERT" &&
        (e.what.find("(warning)") != std::string::npos || e.what.find("(caution)") != std::string::npos))
      out.push_back(e.what + " at " + std::to_string(int(e.s)) + " s, " + std::to_string(int(e.aglFt)) +
                    " ft");
  return out;
}
std::string joined(const std::vector<std::string>& v) {
  std::string s;
  for (auto& x : v) s += (s.empty() ? "" : "; ") + x;
  return s.empty() ? "none" : s;
}
int count(const char* kind, const char* what) {
  int n = 0;
  for (auto& e : events) n += e.kind == kind && e.what.rfind(what, 0) == 0;
  return n;
}

// ---- The traffic pattern ------------------------------------------------------------------------
// One circuit from the runway, left-hand, at 1,000 ft over the field, as a pilot flies it at an
// uncontrolled field: up the runway's line to 600 ft, a left turn to crosswind, downwind 0.8 NM out at
// pattern altitude and 95 kt, base 45 s past the threshold with the power back, and the final by eye.
// Ends on the wheels.
void circuit(const RunwayEnd& r, int n) {
  float rwy = magnetic(r.trueCourse), patternFt = r.elevationFt + 1000;
  pilot.task = Pilot::Takeoff;
  pilot.heading = rwy;
  fly(120, [] { return truthAgl() > 400; });
  pilot.task = Pilot::Hand;
  pilot.pitchForSpeed = true;
  pilot.speedKt = aircraft.vyKt;
  pilot.throttle = 1;
  pilot.heading = rwy;
  pilot.altitudeFt = patternFt;
  fly(120, [&] { return shownAlt() > r.elevationFt + 600; });
  note("PILOT", "crosswind, circuit " + std::to_string(n));
  pilot.maxBank = 20;  // A climbing turn at VY is a shallow one: at 25 degrees VY is 3 kt over the stall.
  pilot.heading = fmodf(rwy + 270, 360);
  float along, right;
  bool level = false;
  auto levelAtPattern = [&] {
    if (level || shownAlt() < patternFt - 80) return;
    level = true;  // Pattern altitude: the nose down, the power to cruise.
    note("PILOT", "level at pattern altitude");
    pilot.pitchForSpeed = false;
    pilot.throttle = NAN;
    pilot.speedKt = 95;
    pilot.altitudeFt = patternFt;
  };
  fly(180, [&] {
    levelAtPattern();
    runwayFrame(r, along, right);
    return right < -.75f;
  });
  note("PILOT", "downwind");
  pilot.maxBank = 25;
  pilot.heading = fmodf(rwy + 180, 360);
  fly(300, [&] {
    levelAtPattern();
    runwayFrame(r, along, right);
    return along < 0;
  });
  // Abeam the threshold: the power back, 80 kt and 500 fpm down; base 45 s on.
  note("PILOT", "abeam, power back");
  level = true;
  pilot.speedKt = 80;
  pilot.altitudeFt = r.elevationFt + 300;
  pilot.rateFpm = 500;
  fly(120, [&] {
    runwayFrame(r, along, right);
    return along < -.65f;
  });
  snap("downwind-" + std::to_string(n));
  note("PILOT", "base");
  pilot.heading = fmodf(rwy + 90, 360);
  fly(180, [&] {
    runwayFrame(r, along, right);
    return right > -.25f;
  });
  note("PILOT", "final");
  pilot.task = Pilot::Land;
  pilot.rwy = r;
  bool shot = false;
  fly(240, [&] {
    if (!shot && truthAgl() < 300) {
      shot = true;
      snap("final-" + std::to_string(n));
    }
    return flight.wheels;
  });
}
// Arlington 34, left traffic: a take-off, a circuit, a touch-and-go, a second circuit and a full stop. An
// uncontrolled field's circuit is the commonest flying there is: nothing but the 500 call may be said in
// it, and the terrain look-ahead must go departure, approach and departure again with it.
void patternArlington() {
  startOnRunway("pattern-kawo", "KAWO", "34");
  destination = pilot.rwy;
  RunwayEnd r = pilot.rwy;
  circuit(r, 1);
  expect(flight.wheels && !flight.crashed, "the first circuit did not end on the runway");
  fly(3);
  note("PILOT", "touch-and-go");
  circuit(r, 2);
  expect(flight.wheels && !flight.crashed, "the second circuit did not end on the runway");
  fly(40, [] { return flight.ias < 20; });
  snap("stopped");
  auto loud = loudAlerts();
  expect(loud.empty(), "the circuits raised %s", joined(loud).c_str());
  expect(count("SAYS", "\"500 FT\"") == 2, "the 500 call came %d times in two circuits",
         count("SAYS", "\"500 FT\""));
  // Each circuit: the take-off to 1,000 ft above the runway, cruise along the downwind, the landing from
  // 900 ft on the way in, and the take-off again from the roll. Not to and fro at the circuit's height.
  for (auto& e : events)
    if (e.kind == "PHASE" && e.aglFt > 0)
      expect(e.what == "take-off" || (e.what == "cruise" && e.aglFt > 900) || (e.what == "landing" && e.aglFt < 1000),
             "the look-ahead went %s at %.0f ft in the circuit", e.what.c_str(), e.aglFt);
  expect(count("PHASE", "") <= 9, "%d phase changes in two circuits", count("PHASE", ""));
  printf("%-14s alerts: %s; %d phase changes\n", name.c_str(), alertsShown().c_str(), count("PHASE", ""));
}

// ---- Landings in the wind ------------------------------------------------------------------------
// A visual approach from `nm` out on the centreline to a landing, in a wind from `windFrom` (degrees off the
// runway's course, + from the right) at `windKt`. What the panel shows in the last mile, and nothing loud.
void windLanding(const char* flightName, const char* airportIdent, const char* end, float nm, float windOff,
                 float windKt) {
  RunwayEnd r = runway(airportIdent, end);
  if (!isfinite(r.latitude)) return;
  double lat, lon;
  offset(r.latitude, r.longitude, r.trueCourse + 180, (nm + .47f) * 1852, 0, lat, lon);
  startAt(flightName, lat, lon, r.elevationFt + 50 + nm * 6076 * tanf(3 * .0174533f), r.trueCourse);
  flight.setWind(r.trueCourse + windOff, windKt);
  destination = r;
  pilot.task = Pilot::Land;
  pilot.rwy = r;
  flight.forward = aircraft.approachKt * flight.knot;
  flight.vertical = -flight.forward * tanf(3 * .0174533f);
  flight.pitch = -1;
  flight.throttle = .15f;
  pilot.answersWarnings = false;
  bool shortFinal = false;
  fly(600, [&] {
    if (!shortFinal && truthAgl() < 300) {
      shortFinal = true;
      snap("short-final");
    }
    return flight.wheels && flight.ias < 30;
  });
  snap("rollout");
  expect(flight.wheels && !flight.crashed, "did not land");
  auto loud = loudAlerts();
  expect(loud.empty(), "a landing in a %.0f kt wind raised %s", windKt, joined(loud).c_str());
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
// 20 kt straight across Arlington 34 from the left, the most the DA40's handbook demonstrates.
void crosswindArlington() {
  windLanding("xwind-kawo", "KAWO", "34", 4, -90, 20);
}
// 10 kt behind, down Arlington 16.
void tailwindArlington() {
  windLanding("tailwind-kawo", "KAWO", "16", 4, 180, 10);
}

// ---- Hot and high ---------------------------------------------------------------------------------
// Leadville 16 at 9,927 ft on a day 30 degrees warmer than standard: a density altitude near 13,000 ft. The
// roll is long and the climb is weak; what the panel says while it climbs out toward the valley.
void hotHighLeadville() {
  startOnRunway("hot-klxv", "KLXV", "16");
  flight.isaDeviation = 30;
  settle(5);
  destination = pilot.rwy;
  float rollFrom = now_s();
  pilot.task = Pilot::Takeoff;
  pilot.heading = magnetic(pilot.rwy.trueCourse);
  fly(180, [] { return !flight.wheels; });
  float roll = now_s() - rollFrom;
  note("PILOT", "off after " + std::to_string(int(roll)) + " s");
  fly(180, [] { return truthAgl() > 400; });
  snap("climb-out");
  pilot.task = Pilot::Hand;
  pilot.pitchForSpeed = true;
  pilot.speedKt = aircraft.vyKt;
  pilot.throttle = 1;
  pilot.heading = magnetic(pilot.rwy.trueCourse);
  pilot.altitudeFt = pilot.rwy.elevationFt + 2500;
  fly(240, [] { return truthAgl() > 1500; });
  snap("climb");
  expect(!flight.crashed, "hit the ground");
  printf("%-14s alerts: %s; climb %.0f fpm\n", name.c_str(), alertsShown().c_str(), truthVs());
}

// ---- Instrument procedures -----------------------------------------------------------------------
// At Paine, 8 NM short of the first fix of `approachName` joined by `join`, 500 ft above its altitude, with
// the approach begun (as flyArrival starts) and not yet flown.
bool beginApproachAt(const char* flightName, const char* approachName, const char* join) {
  int k = arrivalApproach("KPAE", approachName);
  expect(k >= 0, "no %s at KPAE", approachName);
  if (k < 0) return false;
  int c = arrivalJoin(k, join), transitions = browsed.approaches[k].transitionCount;
  if (c < 0) return false;
  approach::Procedure probe;
  approach::buildCoded(probe, browsed, unsigned(k), c < transitions ? c : -1, airportVariation(browsed));
  double lat, lon;
  float heading,
      floorFt = firstFixStart(probe, c > transitions ? unsigned(probe.finalFix) : 0, lat, lon, heading);
  startAt(flightName, lat, lon, (isfinite(floorFt) ? floorFt : 3000) + 500, heading);
  destination = runway("KPAE", strstr(approachName, "34L") || strstr(approachName, "VOR-A") ? "34L" : "16R");
  return beginApproach("KPAE", approachName, join);
}
// Paine's LOC Z 16R from the PAE VOR: out to WEBVE and its hold in lieu of a procedure turn, the course
// reversal, down the localizer past HITUT's step to the MDA, a go-around there, the missed approach to its
// hold at ECEPO, then the approach again, Direct WEBVE from the hold, to a landing. Each call is said once an
// approach, MISSED APPROACH once, and nothing loud.
void locTwice() {
  if (!beginApproachAt("pae-loc-twice", "LOC Z RWY 16R", "From PAE")) return;
  float holdFrom = NAN, holdTo = NAN;
  fly(3600, [&] {
    bool atHold = flown.flyer.procedure.steps[flown.flyer.step].kind == approach::Hold;
    if (atHold && !isfinite(holdFrom)) holdFrom = now_s();
    if (!atHold && isfinite(holdFrom) && !isfinite(holdTo)) holdTo = now_s();
    if (atHold && flown.guide.holding && now_s() - holdFrom > 60 && now_s() - holdFrom < 61)
      snap("course-reversal");
    return flown.guide.belowMinimums;
  });
  expect(flown.guide.belowMinimums, "never reached the minimums");
  expect(holdTo - holdFrom < 240, "the hold in lieu of a procedure turn took %.0f s", holdTo - holdFrom);
  note("PILOT", "course reversal took " + std::to_string(int(holdTo - holdFrom)) + " s");
  snap("minimums");
  goAroundAndFlyMissed(true);
  note("PILOT", "the approach again from the hold");
  if (!beginApproach("KPAE", "LOC Z RWY 16R", "Direct WEBVE")) return;
  fly(1800, [] { return flown.guide.belowMinimums; });
  expect(flown.guide.belowMinimums, "the second approach never reached the minimums");
  expect(!flown.guide.missed, "the second approach is still the missed approach");
  snap("minimums-again");
  pilot.task = Pilot::Land;
  pilot.rwy = destination;
  fly(240, [] { return flight.wheels && flight.ias < 30; });
  expect(flight.wheels && !flight.crashed, "did not land");
  expect(speaker.count("MINIMUMS") == 2, "MINIMUMS said %d times in two approaches",
         speaker.count("MINIMUMS"));
  expect(speaker.count("MISSED APPROACH") == 1, "MISSED APPROACH said %d times",
         speaker.count("MISSED APPROACH"));
  auto loud = loudAlerts();
  expect(loud.empty(), "two approaches raised %s", joined(loud).c_str());
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
// The same final by hand, the pilot going down at 800 fpm from JUGBA for the MDA instead of holding HITUT's
// 1,220 ft to it: below a step-down fix's altitude before the fix. ALTITUDE, with which way and to what; back
// up at 1,220 it clears, and past HITUT the descent to the MDA is quiet.
void stepDownEarly() {
  if (!beginApproachAt("pae-step-early", "LOC Z RWY 16R", "Vectors to final")) return;
  fly(1200, [] { return flown.guide.onFinal; });
  note("PILOT", "dives for the MDA");
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.speedKt = 90;
  pilot.altitudeFt = 900;
  pilot.rateFpm = 800;
  bool told = false;
  fly(300, [&] {
    pilot.heading = magnetic(destination.trueCourse) - flown.guide.crossTrackNm * 30;
    told = alerts.text && !strcmp(alerts.text, "ALTITUDE");
    return told || flown.flyer.procedure.steps[flown.flyer.step].fix != std::string("HITUT");
  });
  // Proves ALR-145.
  expect(told, "no ALTITUDE below HITUT's 1,220 ft before HITUT");
  expect(alerts.cue == PanelAlerts::CueUp, "ALTITUDE below a step without the cue up");
  float belowFt = 1220 - shownAlt();
  expect(belowFt > 90 && belowFt < 250, "ALTITUDE came %.0f ft below the step", belowFt);
  fly(1.5f);
  snap("below-step");
  note("PILOT", "back up to the step");
  pilot.altitudeFt = 1240;
  fly(60, [] { return !alerts.text || strcmp(alerts.text, "ALTITUDE"); });
  expect(!alerts.text || strcmp(alerts.text, "ALTITUDE"), "ALTITUDE stayed up back at the step");
  fly(300, [] { return flown.flyer.procedure.steps[flown.flyer.step].fix != std::string("HITUT"); });
  note("PILOT", "past HITUT, down to the MDA");
  pilot.altitudeFt = 960;
  pilot.rateFpm = 600;
  int before = cautions("ALTITUDE");
  fly(120, [] { return flown.guide.belowMinimums || flown.guide.pastMissedPoint; });
  expect(cautions("ALTITUDE") == before, "ALTITUDE in the descent to the MDA past the last step");
  // Proves ALR-080.
  expect(lineUnder("ALTITUDE", "# ft below 1,220 until HITUT"),
         "ALTITUDE's line never said how far below HITUT's 1,220 ft, and until where it holds");
  // Proves ALR-096.
  expect(lineUnder("APPROACHING MINIMUMS", "# ft above MDA #"),
         "APPROACHING MINIMUMS' line never gave the height above the minimum descent altitude");
  // Proves ALR-098.
  expect(lineUnder("MINIMUMS", "MDA #"), "MINIMUMS' line never gave the minimum descent altitude");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

// Paine's VOR-A, a circling approach from the north down 180, to its MDA, and a circle to land on 34L: past
// the missed approach point at the MDA, a left downwind west of 34L, base and the final, as the plate's
// circling allows. The approach ends with the landing; nothing loud in the circle, no missed approach.
void circleToLand() {
  if (!beginApproachAt("pae-circle", "VOR-A", "Vectors to final")) return;
  fly(1800, [] { return flown.guide.belowMinimums || flown.guide.pastMissedPoint; });
  expect(flown.guide.onFinal || flown.guide.pastMissedPoint, "never reached the circling minimums");
  snap("circling-minimums");
  const RunwayEnd r = destination;
  float rwy = magnetic(r.trueCourse), mdaFt = shownAlt();
  note("PILOT", "circles to land 34L at " + std::to_string(int(mdaFt)) + " ft");
  pilot.task = Pilot::Hand;
  pilot.speedKt = 90;
  pilot.altitudeFt = fmaxf(mdaFt, r.elevationFt + 400);
  float along, right;
  fly(300, [&] {
    runwayFrame(r, along, right);
    pilot.heading = fmodf(rwy + 180 + constrain((right + .75f) * 60, -45.f, 45.f) + 360, 360);
    return along < -.6f && fabsf(right + .75f) < .3f;
  });
  snap("circling-downwind");
  note("PILOT", "base");
  pilot.heading = fmodf(rwy + 90, 360);
  pilot.altitudeFt = r.elevationFt + 250;
  pilot.rateFpm = 500;
  pilot.speedKt = 80;
  fly(180, [&] {
    runwayFrame(r, along, right);
    return right > -.25f;
  });
  pilot.task = Pilot::Land;
  pilot.rwy = r;
  fly(240, [] { return flight.wheels && flight.ias < 30; });
  expect(flight.wheels && !flight.crashed, "did not land on 34L");
  expect(!flown.flyer.active, "the approach is still flown on the runway");
  expect(!everSaid("MISSED APPROACH"), "the circle was called a missed approach");
  auto loud = loudAlerts();
  expect(loud.empty(), "the circle raised %s", joined(loud).c_str());
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

// ---- Cruise ----------------------------------------------------------------------------------------
// The wind turned to `fromDeg` at `kt`, evenly over `seconds`, flown meanwhile.
void windRamp(float fromDeg, float kt, float seconds) {
  float fromN = flight.windNorth, fromE = flight.windEast;
  flight.setWind(fromDeg, kt);
  float toN = flight.windNorth, toE = flight.windEast, startS = now_s();
  fly(seconds + 30, [&] {
    float k = fminf(1, (now_s() - startS) / seconds);
    flight.windNorth = fromN + (toN - fromN) * k;
    flight.windEast = fromE + (toE - fromE) * k;
    return false;
  });
}
// A shear the wind's filter cannot follow: 45 kt swung in 20 s at 8,500 ft. The airspeed is doubted at first
// (GPS and the old wind say otherwise), and believed again once the wind is learned: the stall and speed
// alerts are silenced only while it is doubted.
void windShear() {
  RunwayEnd r = runway("KAWO", "34");
  double lat, lon;
  offset(r.latitude, r.longitude, 180, 45 * 1852, 0, lat, lon);
  startAirborne("wind-shear", lat, lon, 8500, 0);
  flight.altitude = 8500 * flight.foot;
  flight.setWind(200, 20);
  settle(20);
  flyDirect(airportPoint("KAWO"), -1);
  directorOnNav(8500);
  pilot.speedKt = 125;
  fly(90);
  windRamp(10, 30, 20);
  float doubtedAt = alerts.iasDisagree ? now_s() : NAN;
  fly(400, [] { return !alerts.iasDisagree; });
  expect(!alerts.iasDisagree, "the airspeed is still doubted %.0f s after the shear", now_s() - doubtedAt);
  float believedS = now_s();
  fly(90);
  expect(positionKeeper.windKnown() && fabsf(positionKeeper.windKt() - 30) < 6,
         "the wind reads %.0f kt, not 30", positionKeeper.windKt());
  printf("%-14s alerts: %s; believed again at %.0f s\n", name.c_str(), alertsShown().c_str(), believedS);
}
// Direct to Arlington from 55 NM south at 8,500 ft on the director, a 30 kt wind shift from behind to the
// nose on the way, and the descent to the pattern altitude: what the panel tells of the ground speed, the
// time to go and the wind, and when the descent should begin.
void cruiseDescent() {
  RunwayEnd r = runway("KAWO", "34");
  double lat, lon;
  offset(r.latitude, r.longitude, 180, 55 * 1852, 0, lat, lon);
  startAirborne("cruise-kawo", lat, lon, 8500, 0);
  flight.altitude = 8500 * flight.foot;
  flight.setWind(200, 20);
  settle(20);
  destination = r;
  flyDirect(airportPoint("KAWO"), -1);
  directorOnNav(8500);
  pilot.speedKt = 125;
  fly(90);
  snap("tailwind");
  float gsBefore = shown.gsKt, eteBefore = navNow.eteMin;
  // A front: over four minutes the wind goes from 20 kt behind to 30 kt on the nose, 11 kt a minute. (The
  // model's airspeed does not feel a wind changed under it: a step would be a gust no aircraft meets.)
  note("WIND", "shifts to 010 at 30 kt over four minutes");
  windRamp(10, 30, 240);
  fly(90);
  snap("headwind");
  float gsAfter = shown.gsKt;
  expect(gsBefore - gsAfter > 35, "the ground speed fell %.0f kt for a 45 kt swing", gsBefore - gsAfter);
  expect(positionKeeper.windKnown() && fabsf(positionKeeper.windKt() - 30) < 6,
         "the wind reads %.0f kt, not 30", positionKeeper.windKt());
  note("ETE", std::to_string(eteBefore) + " min then " + std::to_string(navNow.eteMin));
  // The strip counts down to the top of the descent; the pilot begins it when told, at 500 fpm, to the
  // pattern altitude.
  uint16_t colour;
  auto words = [&] {
    const char* w = descentWords(shown, navNow, colour);
    return std::string(w ? w : "");
  };
  fly(1200, [&] {
    std::string w = words();
    return w.rfind("DESCEND IN 0:", 0) == 0 && atoi(w.c_str() + 13) <= 30;
  });
  expect(words().rfind("DESCEND IN", 0) == 0, "no time to the top of the descent: \"%s\"", words().c_str());
  snap("descent-due");
  fly(120, [&] { return words().rfind("DESCEND IN", 0) != 0; });
  note("PILOT", "descends to pattern altitude: " + words());
  expect(words().rfind("DESCEND 500 FPM", 0) == 0, "at the top of the descent: \"%s\"", words().c_str());
  director.setRate(500);
  pilot.speedKt = 110;  // The power back for the descent, clear of the yellow arc.
  int patternFt = int(lroundf(r.elevationFt / 100) * 100 + 1000);
  director.setAltitude(patternFt);
  director.selectAltitude(directorInputs(), false);
  fly(60);
  snap("descending");
  fly(1200, [&] { return navNow.nm < 2 || fabsf(shownAlt() - patternFt) < 50; });
  note("PILOT", "at pattern altitude");
  expect(navNow.nm > 2 && navNow.nm < 6, "at the pattern altitude %.1f NM out", navNow.nm);
  fly(20);
  snap("pattern-altitude");
  expect(!flight.crashed, "hit the ground");
  auto loud = loudAlerts();
  expect(loud.empty(), "the cruise and descent raised %s", joined(loud).c_str());
  printf("%-14s alerts: %s; %.1f NM out at %.0f ft\n", name.c_str(), alertsShown().c_str(), navNow.nm,
         shownAlt());
}

// Paine's RNAV (GPS) 34L to its LNAV/VNAV path and a landing on 34L, the long runway, with the short 34R
// 700 ft to its right: down the path past ZEREN's 1,160 ft step, which the path stays above, so its
// ALTITUDE is never raised; nothing loud.
void rnav34l() {
  flyArrival({"pae-rnav-34l-vectors", "KPAE", "RNAV (GPS) RWY 34L", "Vectors to final", "34L", NAN, true});
  expect(cautions("ALTITUDE") == 0, "ALTITUDE on the path past ZEREN");
}

}  // namespace phases

template <class Add>
void phaseFlights(Add add) {
  add("pattern-kawo", phases::patternArlington);
  add("xwind-kawo", phases::crosswindArlington);
  add("tailwind-kawo", phases::tailwindArlington);
  add("hot-klxv", phases::hotHighLeadville);
  add("pae-loc-twice", phases::locTwice);
  add("pae-step-early", phases::stepDownEarly);
  add("pae-circle", phases::circleToLand);
  add("pae-rnav-34l-vectors", phases::rnav34l);
  add("cruise-kawo", phases::cruiseDescent);
  add("wind-shear", phases::windShear);
}
