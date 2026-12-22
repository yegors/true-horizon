// Coverage: flown by tests/Flights.cpp. What no other flight reached, found by tools/coverage.sh and
// tools/traceability.py (docs/systems/simulator.md, "Coverage and traceability"): the approach legs no
// flight had flown (the RF arcs of an RNP approach, a DME arc, a procedure turn), the alerts no flight had
// raised (UNUSUAL ATTITUDE, ATT DISAGREE, TERRAIN FAIL), the roll told through inverted, the director's
// reversions to ROL and PIT, and the terrain escape that turns right. The next round's list is
// tests/coverage-targets.md.

namespace coverage {

// ---- Approach legs ------------------------------------------------------------------------------
// Where approach `wanted` at `airport`, joined by `join`, begins: its first fix, and the true course from
// it to the next. False if the pack has no such approach.
bool firstFix(const char* airport, const char* wanted, const char* join, double& lat, double& lon,
              float& course, float& altitudeFt) {
  int k = arrivalApproach(airport, wanted);
  if (k < 0) return false;
  int c = arrivalJoin(k, join);
  if (c < 0) return false;
  static approach::Procedure p;
  if (!approach::buildCoded(p, browsed, unsigned(k), c, 0) || p.count < 2) return false;
  const approach::Step &a = p.steps[0], &b = p.steps[1];
  lat = p.latitude + a.y / 60;
  lon = p.longitude + a.x / 60 / p.cosLatitude;
  course = fmodf(atan2f(b.x - a.x, b.y - a.y) / .0174533f + 360, 360);
  altitudeFt = fmaxf(approach::floorOf(a), approach::floorOf(b));
  return true;
}
// One approach flown on the director from 4 NM before its first fix: how far off its course on the steps of
// `kind` and `pathTerm` the aircraft went (after `settleS` on each, the turn onto it), whether the final and
// the minimums were reached, and nothing loud said on the way.
struct LegsFlown {
  float worstNm = 0;
  int stepsOfKind = 0;
  bool flown = false, final = false, minimums = false;
};
LegsFlown flyLegs(const char* flightName, const char* airport, const char* wanted, const char* join,
                  approach::StepKind kind, uint8_t pathTerm, float settleS) {
  LegsFlown out;
  double lat, lon;
  float course, altitudeFt;
  if (arrivalApproach(airport, wanted) < 0) {
    printf("%-14s skipped: %s at %s is only in the full pack\n", flightName, wanted, airport);
    return out;
  }
  if (!firstFix(airport, wanted, join, lat, lon, course, altitudeFt)) {
    begin(flightName);
    expect(false, "%s %s from %s would not build", airport, wanted, join);
    return out;
  }
  double sLat, sLon;
  offset(lat, lon, course + 180, 4 * 1852, 0, sLat, sLon);
  startAt(flightName, sLat, sLon, fmaxf(altitudeFt, 2000) + 300, course);
  if (!beginApproach(airport, wanted, join)) return out;
  out.flown = true;
  int lastStep = -1;
  float stepS = 0;
  fly(3600, [&] {
    const approach::Flyer& f = flown.flyer;
    if (!f.active) return true;
    bool entered = f.step != lastStep;
    if (entered) lastStep = f.step, stepS = now_s();
    const approach::Step& s = f.procedure.steps[f.step];
    if (s.kind == kind && s.pathTerm == pathTerm && !s.missed) {
      if (entered) out.stepsOfKind++;
      if (now_s() - stepS > settleS && isfinite(flown.guide.crossTrackNm))
        out.worstNm = fmaxf(out.worstNm, fabsf(flown.guide.crossTrackNm));
    }
    out.final |= flown.guide.onFinal;
    out.minimums |= flown.guide.belowMinimums;
    return flown.guide.belowMinimums || flight.wheels;
  });
  snap("minimums");
  printf("%-14s %d legs flown, %.2f NM off at most; alerts: %s\n", name.c_str(), out.stepsOfKind, out.worstNm,
         alertsShown().c_str());
  auto loud = phases::loudAlerts();
  expect(loud.empty(), "the approach raised %s", phases::joined(loud).c_str());
  expect(out.final && out.minimums, "the final %d, the minimums %d", out.final, out.minimums);
  return out;
}
// Seattle's RNAV (RNP) Z 34C from SHIPZ: RF legs, constant-radius turns the director flies as arcs. An RNP
// approach holds its course to 0.3 NM and less: the director's arcs keep within it.
void rnpArcs() {
  LegsFlown f = flyLegs("cov-sea-rnp-arcs", "KSEA", "RNAV (RNP) Z RWY 34C", "From SHIPZ", approach::Arc,
                        approachpack::RF, 10);
  if (!f.flown) return;
  expect(f.stepsOfKind >= 2, "only %d RF legs flown", f.stepsOfKind);
  expect(f.worstNm < .3f, "%.2f NM off an RF leg's arc", f.worstNm);
}
// Paine's VOR-A from ECEPO: the DME arc (AF) round the VOR, then the circling final.
void dmeArc() {
  LegsFlown f =
      flyLegs("cov-pae-dme-arc", "KPAE", "VOR-A", "From ECEPO", approach::Arc, approachpack::AF, 20);
  if (!f.flown) return;
  expect(f.stepsOfKind >= 1, "the DME arc not flown");
  expect(f.worstNm < .5f, "%.2f NM off the DME arc", f.worstNm);
}
// Arlington's LOC 34 from AW: the procedure turn, out and back onto the localizer (the full pack only).
void procedureTurn() {
  LegsFlown f =
      flyLegs("cov-awo-pt", "KAWO", "LOC RWY 34", "From AW", approach::Hold, approachpack::PT, 1e9f);
  if (!f.flown) return;
  expect(f.stepsOfKind >= 1, "no procedure turn flown");
}

// ---- Alerts no flight raised ---------------------------------------------------------------------
// Rolled through to inverted and past it, the pilot not looking: the panel says which way to roll and
// keeps saying it as the wings swing through 180, never ROLL LEFT, then UNUSUAL ATTITUDE, then ROLL RIGHT
// (PanelAlerts::rollSaid). The pilot does what it says and recovers.
void inverted() {
  upsets::startAt("cov-inverted", 47.70, -122.30, 8000, 0);
  allow("truth pitch");  // As ups-inverted: out of the pull the horizon lags the truth by 3.9 degrees for 2 s.
  bool ok = upsets::flyUpset({"", 180, NAN, .5f, 8}, [] { return fabsf(flight.bank) > 179; });
  expect(ok, "not recovered");
  // The roll instructions in order, each change once.
  std::vector<std::string> rolls;
  for (auto& e : events)
    if (e.kind == "ALERT" && (e.what.rfind("ROLL ", 0) == 0 || e.what.rfind("UNUSUAL", 0) == 0) &&
        (rolls.empty() || rolls.back() != e.what))
      rolls.push_back(e.what);
  expect(rolls.size() == 1, "the roll told as %s", phases::joined(rolls).c_str());
  upsets::expectNormal();
}
// Nose down past 85 degrees in a bank, nearly vertical: which way the wings are is not defined, and the
// panel says UNUSUAL ATTITUDE, not a roll. The pilot unloads and levels the wings by the horizon.
void vertical() {
  upsets::startAt("cov-vertical", 47.70, -122.30, 10000, 0);
  // The dive goes past 206 kt, the top of the pod's airspeed sensor, and OVERSPEED now stays there (ALR-204),
  // so the pilot pulls out sooner and zooms: 35 degrees nose up, the speed coming off at 7 m/s^2, with no
  // airspeed for the first of it. The attitude filter takes the speed's change out of the accelerometer by
  // a rate it limits to 8 m/s^2 and smooths over 0.6 s, which in that zoom reads short, and the pitch shown
  // is 5.6 degrees low for a few seconds with nothing to flag it. It was 11 before the GPS's whole speed was
  // given for the missing airspeed (SNS-183) and the rate kept through a sample over its limit (SNS-184:
  // without that, 10.6); a wider limit did worse elsewhere (ups-director, flt-gyro-drift). Held to 7 here.
  allow("truth pitch");
  bool ok = upsets::flyUpset({"", 70, -88, .3f, 12}, [] { return flight.pitch < -86; });
  // Proves SNS-184.
  printf("%-14s the pitch shown was %.1f degrees out at most\n", name.c_str(), truth::worst[truth::Pitch]);
  expect(truth::worst[truth::Pitch] < 7, "the pitch shown was %.1f degrees out in the zoom, to be under 7",
         truth::worst[truth::Pitch]);
  expect(everAlert("OVERSPEED"), "past the airspeed sensor's range, no OVERSPEED: %s", alertsShown().c_str());
  expect(!flight.crashed, "crashed");
  expect(ok, "not recovered");
  expect(everAlert("UNUSUAL ATTITUDE"), "nose down past 85 degrees, never UNUSUAL ATTITUDE: %s",
         alertsShown().c_str());
  expect(speaker.count("UNUSUAL ATTITUDE") >= 1, "UNUSUAL ATTITUDE not said");
  upsets::expectNormal();
}
// The attitude sensor's roll stuck level in a turn, as a gyro that has stopped: GPS's track says the wings
// are banked, and ATT DISAGREE comes, its line saying what GPS gives, and the chip once it goes. Once the sensor is
// right again the disagreement ends. Nothing else is said: the wings it shows are level.
void stuckRoll(uint32_t) {
  cabin.bank = 0;
}
void attitudeDisagree() {
  abnormal::startAt("cov-att-disagree", 47.70, -122.30, 5000, 0);
  fly(30);
  note("FAULT", "attitude sensor's roll stuck level");
  attitudeFault = stuckRoll;
  // The wings shown level in a 20 degree turn until ATT DISAGREE: 12 degrees apart for 5 s is the cross-check's
  // rule (sensors.md), so the truth monitor sees them wrong, unflagged, for those seconds.
  allow("truth bank");
  // The pilot flies by GPS track, not the frozen wings: a turn of 20 degrees of bank, held a minute.
  pilot.task = Pilot::Stunt;
  pilot.stunt = [](float) {
    flight.commandBank = 20;
    flight.commandPitch = 2;
    flight.throttle = flight.cruiseThrottle;
  };
  float said = NAN;
  std::string why;
  fly(60, [&] {
    if (!isfinite(said) && alerts.text && !strcmp(alerts.text, "ATT DISAGREE")) said = now_s();
    if (isfinite(said) && why.empty() && now_s() - said > 1) why = alertDetail() ? alertDetail() : "-";
    return false;
  });
  snap("disagree");
  expect(isfinite(said) && said < 30 + 15, "ATT DISAGREE at %.0f s, the roll stuck at 30 s", said);
  expect(why.find("GPS") != std::string::npos, "ATT DISAGREE's line: %s", why.c_str());
  FlightChips chips = flightChips(shown);
  expect(chips.attitude && !strcmp(chips.attitude, "ATT DISAGREE"), "no ATT DISAGREE chip");
  attitudeFault = nullptr;
  note("FAULT", "attitude sensor right again");
  pilot.stunt = [](float) {
    flight.commandBank = 0;
    flight.commandPitch = 2;
    flight.throttle = flight.cruiseThrottle;
  };
  fly(40, [] { return !gpsAttitude.disagree; });
  expect(!gpsAttitude.disagree, "still disagreeing 40 s after the sensor came right");
  fly(10);
  for (auto& e : events)
    if (e.kind == "ALERT" && e.what != "-" && e.what.rfind("ATT DISAGREE", 0) != 0)
      expect(false, "%s at %.0f s besides ATT DISAGREE", e.what.c_str(), e.s);
}
// The terrain store fails its checks in flight: TERRAIN FAIL, said once, its chip kept, and nothing from a
// look-ahead that can no longer be trusted. No other alert.
void terrainFail() {
  abnormal::startAt("cov-terrain-fail", 47.70, -122.30, 4000, 0);
  fly(20);
  note("FAULT", "terrain store fails its checks");
  bool kept = terrain::storeFailed;
  terrain::storeFailed = true;
  float told = NAN;
  fly(30, [&] {
    if (!isfinite(told) && alerts.text && !strcmp(alerts.text, "TERRAIN FAIL")) told = now_s();
    return false;
  });
  snap("terrain-fail");
  // The notice holds 5 s before it is told (TerrainNotice::holdMs), as any change of the look-ahead's state.
  expect(isfinite(told) && told < 20 + 7, "TERRAIN FAIL at %.0f s, the store failed at 20 s", told);
  expect(speaker.count("TERRAIN FAIL") == 1, "TERRAIN FAIL said %d times", speaker.count("TERRAIN FAIL"));
  fly(120);
  FlightChips chips = flightChips(shown);
  expect(chips.terrain && !strcmp(chips.terrain, "TERRAIN FAIL"), "no TERRAIN FAIL chip 2 minutes on");
  expect(phases::count("ALERT", "TERRAIN FAIL") == 1, "TERRAIN FAIL raised %d times",
         phases::count("ALERT", "TERRAIN FAIL"));
  expect(alertCount("TERRAIN FAIL") == 0, "besides TERRAIN FAIL: %s", alertsShown().c_str());
  terrain::storeFailed = kept;
}

// ---- The director ---------------------------------------------------------------------------------
// On NAV and ALT in cruise, the GPS goes silent: NAV flies on by dead reckoning (Position.h) for its 20
// minutes, then has nothing to steer by and reverts to ROL, the bars still there holding the wings. With
// GPS back NAV comes back by itself. Then the air data goes, pod and cabin: ALT has nothing to hold and
// reverts to PIT, and comes back with it.
void directorReverts() {
  // South-west down the Sound toward Olympia, 50 NM over low ground: the 20 minutes of dead reckoning stay
  // clear of the Cascades, where the laser alone tells of the ground (see coverage-targets.md).
  abnormal::startAt("cov-fd-revert", 47.75, -122.30, 4000, 210);
  flyDirect(airportPoint("KOLM"), -1);
  directorOnNav(4000);
  pilot.speedKt = 110;
  fly(30);
  expect(director.lateral == FlightDirector::Nav && director.vertical == FlightDirector::Altitude,
         "not on NAV and ALT: %s %s", director.lateralName(), director.verticalName());
  note("FAULT", "GPS receiver silent");
  simSensors.faults.gps = true;
  float rolAt = NAN;
  fly(60);
  expect(director.lateral == FlightDirector::Nav, "NAV gone a minute into dead reckoning: %s",
         director.lateralName());
  fly(20 * 60 + 60, [&] {
    if (!isfinite(rolAt) && director.lateral == FlightDirector::Roll) rolAt = now_s();
    return isfinite(rolAt) && now_s() - rolAt > 5;
  });
  expect(isfinite(rolAt) && rolAt > 30 + 20 * 60, "NAV reverted at %.0f s, GPS lost at 30 s", rolAt);
  if (isfinite(rolAt)) expect(director.on && director.valid, "the bars went with NAV");
  note("FAULT", "GPS back");
  simSensors.faults.gps = false;
  fly(90, [] { return director.lateral == FlightDirector::Nav; });
  expect(director.lateral == FlightDirector::Nav, "NAV did not come back with GPS: %s",
         director.lateralName());
  note("FAULT", "pod link and cabin static fail");
  simSensors.faults.link = simSensors.faults.cabinStatic = true;
  float pitAt = NAN;
  fly(90, [&] {
    if (!isfinite(pitAt) && director.vertical == FlightDirector::Pitch) pitAt = now_s();
    return isfinite(pitAt) && now_s() - pitAt > 5;
  });
  printf("%-14s ROL at %.0f s, PIT at %.0f s; alerts: %s\n", name.c_str(), rolAt, pitAt,
         alertsShown().c_str());
  expect(isfinite(pitAt), "ALT never reverted without air data");
  snap("air-data-lost");
  simSensors.faults.link = simSensors.faults.cabinStatic = false;
  fly(60, [] { return director.vertical == FlightDirector::Altitude; });
  expect(director.vertical == FlightDirector::Altitude, "ALT did not come back with the air data: %s",
         director.verticalName());
}
// Toward the CN Tower from the west at 1,000 ft, past the island airport: the tower is too high to climb
// over; to the right, the lake, is clear, to the left the city is not. The escape turns right.
void escapeRight() {
  cytz::publishToronto();
  startAt("cov-escape-right", cytz::towerLat, cytz::towerLon - 3.2 / 60 / cos(cytz::towerLat * .0174533),
          1000, 90);
  flight.setWind(0, 0);
  director.engage(directorInputs());
  director.selectHeading(directorInputs(), true);
  director.setAltitude(1000);
  director.selectAltitude(directorInputs(), false);
  pilot.task = Pilot::Director;
  pilot.speedKt = 100;
  float told = NAN, cleared = 1e9f;
  int side = 0;
  fly(300, [&] {
    float nm = cytz::nmTo(cytz::towerLat, cytz::towerLon);
    if (!isfinite(told)) {
      float north = float((cytz::towerLat - simLatitudeNow()) * 60),
            east = float((cytz::towerLon - simLongitudeNow()) * 60 * cos(cytz::towerLat * .0174533));
      director.selectedHeading =
          float(int(lroundf(phases::magnetic(atan2f(east, north) / .0174533f) + 360)) % 360);
    }
    if (!isfinite(told) && alerts.text && alerts.level >= PanelAlerts::Caution) told = now_s();
    if (director.escaping() && director.escape == FlightDirector::EscapeTurn) side = director.escapeSide;
    if (nm < .3f) cleared = fminf(cleared, flight.altitude / flight.foot - 2055);
    return simLongitudeNow() > cytz::towerLon + .03 || (isfinite(told) && !director.escaping() && nm > 1.5f);
  });
  printf("%-14s escape side %d; alerts: %s\n", name.c_str(), side, alertsShown().c_str());
  expect(isfinite(told), "nothing told toward the tower");
  expect(side > 0, "the escape did not turn right (side %d)", side);
  expect(!everAlert("PULL UP"), "PULL UP with the escape flown");
  expect(cleared > 0, "passed the tower %.0f ft under its top", -cleared);
}

// ---- The laser alone ----------------------------------------------------------------------------------
// GPS lost in cruise at 3,000 ft, east toward the Cascade foothills: the look-ahead stops (TERRAIN N/A) and
// the laser's closure is all that tells of the ground below, slope by slope. The pilot holds the heading and
// climbs when told. Each slope is told once and held until the climb has gained 300 ft: ended with the
// closure, TERRAIN and PULL UP went as each crest passed and came back on the next slope, 1 to 11 s later.
void laserFoothills() {
  abnormal::startAt("cov-laser-foothills", 47.42, -122.05, 3000, 100);
  director.engage(directorInputs());
  director.selectHeading(directorInputs(), true);
  director.setAltitude(3000);
  director.selectAltitude(directorInputs(), false);
  pilot.task = Pilot::Director;
  pilot.speedKt = 110;
  fly(20);
  note("FAULT", "GPS receiver silent");
  simSensors.faults.gps = true;
  float lowest = INFINITY;
  fly(600, [&] {
    lowest = fminf(lowest, (flight.altitude - flight.ground) / flight.foot);
    return false;
  });
  printf("%-14s %.0f ft over the ground at the lowest; alerts: %s\n", name.c_str(), lowest,
         alertsShown().c_str());
  expect(everAlert("TERRAIN N/A"), "the look-ahead's loss never told");
  expect(everAlert("TERRAIN") || everAlert("PULL UP"), "the slopes never told by the laser");
  expect(lowest > 300, "%.0f ft over the ground", lowest);
  simSensors.faults.gps = false;
}

}  // namespace coverage

template <class Add>
void coverageFlights(Add add) {
  add("cov-sea-rnp-arcs", coverage::rnpArcs);
  add("cov-pae-dme-arc", coverage::dmeArc);
  add("cov-awo-pt", coverage::procedureTurn);
  add("cov-inverted", coverage::inverted);
  add("cov-vertical", coverage::vertical);
  add("cov-att-disagree", coverage::attitudeDisagree);
  add("cov-terrain-fail", coverage::terrainFail);
  add("cov-fd-revert", coverage::directorReverts);
  add("cov-escape-right", coverage::escapeRight);
  add("cov-laser-foothills", coverage::laserFoothills);
}
