// Billy Bishop, Toronto City (CYTZ): flown by tests/Flights.cpp. The home field of the panel's first
// flights in the air: a 3,988 ft runway on an island, the lake to the south, the CN Tower 0.7 NM north of
// the threshold of 26 and the city's towers beyond it, Pearson's terminal area overhead. Every flight a
// pilot makes from there first, with the airspace published from tests/data/toronto: the departures
// both ways, the circuits over the lake, the landings, a go-around, the lakeshore, a trip east, an engine
// lost over the middle of the lake, and the one flight that must be loud, at the tower too low.

namespace cytz {

constexpr double towerLat = 43.6425, towerLon = -79.3871;  // CN Tower, 1,815 ft over the ground.

const airspace::Store* torontoAirspace() {
  if (const airspace::Store* s = airspace::load("tests/data/toronto")) return s;
  std::string here = __FILE__;
  size_t slash = here.find_last_of("/\\");
  return slash == std::string::npos ? nullptr
                                    : airspace::load((here.substr(0, slash) + "/../data/toronto").c_str());
}
// Toronto's airspace on the card, as the panel would have it at CYTZ.
void publishToronto() {
  const airspace::Store* store = torontoAirspace();
  expect(store, "no airspace store in tests/data/toronto");
  airspace::publish(store);
}
float nmTo(double lat, double lon) {
  return float(hypot(metresNorth(lat, simLatitudeNow()), metresEast(lat, lon, simLongitudeNow())) / 1852);
}
// Warnings and cautions from the ground ahead: none belongs in a normal flight at CYTZ.
int terrainAlerts() {
  int n = 0;
  for (auto& e : events)
    if (e.kind == "ALERT" && (e.what.rfind("TERRAIN", 0) == 0 || e.what.rfind("OBSTACLE", 0) == 0 ||
                              e.what.rfind("PULL UP", 0) == 0 || e.what.rfind("TOO LOW", 0) == 0))
      n++;
  return n;
}
// The airspace heads-up watched through a flight: each change of what it says or whether it shows.
struct Heads {
  AirspaceSeen seen;
  void step() { seen.watch(); }
};

// ---- On the ground ------------------------------------------------------------------------------
// Lined up on 26 after the power-on: a minute on the ground with nothing said, the heading the runway's
// magnetic one (261, with the variation about 10 W), CYTZ the nearest airport.
void groundAtCytz() {
  publishToronto();
  startOnRunway("cytz-ground", "CYTZ", "26");
  fly(60);
  snap("lined-up");
  float mag = phases::magnetic(pilot.rwy.trueCourse);
  expect(fabsf(remainderf(mag - 261, 360)) < 3, "runway 26 is %.0f magnetic", mag);
  expect(shown.hdg && fabsf(remainderf(shown.heading - mag, 360)) < 4,
         "lined up on 26 the heading reads %.0f", shown.heading);
  expect(nearest.known && !strcmp(nearest.airport.ident, "CYTZ"), "the nearest airport is %s",
         nearest.known ? nearest.airport.ident : "unknown");
  expect(alertCount() == 0, "on the ground at CYTZ: %s", alertsShown().c_str());
  printf("%-14s heading %.0f, runway %.0f magnetic; alerts: %s\n", name.c_str(), shown.heading, mag,
         alertsShown().c_str());
}

// ---- Departures ---------------------------------------------------------------------------------
// Off 26 out over the lake toward Humber Bay, up to 1,500 ft: the towers behind and to the right.
void departure26() {
  publishToronto();
  startOnRunway("cytz-dep-26", "CYTZ", "26");
  Heads h;
  takeOff(NAN, 1500);
  climbTo(1500, 240);
  fly(90, [&] {
    h.step();
    return false;
  });
  snap("climb-out");
  expect(terrainAlerts() == 0, "a departure off 26 over the lake: %s", alertsShown().c_str());
  expect(!everAlert("AIRSPEED LOW") && !everAlert("SINK RATE"), "%s", alertsShown().c_str());
  printf("%-14s alerts: %s; %d phase changes, %d heads-up changes\n", name.c_str(), alertsShown().c_str(),
         phaseChanges(), h.seen.changes);
}
// Off 08, the CN Tower 0.7 NM off the left wing at the end of the runway, then a right turn over the lake
// at 400 ft to 120, as the noise rules have it, up to 1,500 ft.
void departure08() {
  publishToronto();
  startOnRunway("cytz-dep-08", "CYTZ", "08");
  Heads h;
  takeOff(120, 1500);
  climbTo(1500, 240);
  fly(60, [&] {
    h.step();
    return false;
  });
  snap("over-the-lake");
  expect(terrainAlerts() == 0, "a departure off 08 turning over the lake: %s", alertsShown().c_str());
  printf("%-14s alerts: %s; %d phase changes, %d heads-up changes\n", name.c_str(), alertsShown().c_str(),
         phaseChanges(), h.seen.changes);
}

// Off 26 with take-off flaps (pilotFlaps), at VY, and from 400 ft a climbing left turn at 28 degrees of bank
// out over the lake to 150: the turn out of the zone a pilot makes, held at VY. With `slowS`, the pilot lets
// the speed bleed in the turn, pulling for 60 kt, and recovers 1.5 s after AIRSPEED LOW: it must come before
// the wing lets go.
void departureTurn(const char* flightName, bool bleed) {
  publishToronto();
  startOnRunway(flightName, "CYTZ", "26");
  pilot.maxBank = 28;
  takeOff(150, 2000);
  float minIas = INFINITY, maxBank = 0, slowAt = NAN, stallAt = NAN, warnedAt = NAN;
  if (bleed) pilot.speedKt = 60;
  fly(60, [&] {
    if (truthAgl() < 300) return false;
    if (fabsf(remainderf(flight.heading - pilot.rwy.trueCourse, 360)) > 20) {
      minIas = fminf(minIas, flight.ias);
      maxBank = fmaxf(maxBank, fabsf(flight.bank));
    }
    if (flight.approaching && !isfinite(slowAt)) slowAt = now_s();
    if (flight.stalled && !isfinite(stallAt)) stallAt = now_s();
    if (bleed && alerts.text && !strcmp(alerts.text, "AIRSPEED LOW") && !isfinite(warnedAt)) {
      warnedAt = now_s();
      snap("bleeding");
    }
    if (bleed && isfinite(warnedAt) && now_s() - warnedAt >= 1.5f && pilot.speedKt < aircraft.vyKt) {
      note("PILOT", "lowers the nose, rolls to 15 degrees");
      pilot.speedKt = aircraft.vyKt;
      pilot.maxBank = 15;
    }
    return !bleed && fabsf(remainderf(shownHeading() - 150, 360)) < 5;
  });
  if (!bleed) snap("turned");
  if (bleed) {
    // Proves ALR-165.
    expect(isfinite(warnedAt), "pulled to 60 kt in a 28 degree climbing turn, AIRSPEED LOW never came: %s",
           alertsShown().c_str());
    expect(!isfinite(stallAt) || warnedAt <= stallAt - 1, "AIRSPEED LOW at %.1f s, the wing let go at %.1f s",
           warnedAt, stallAt);
  } else {
    expect(maxBank > 25 && minIas > aircraft.vyKt - 3, "the turn flew %.0f degrees at %.0f kt", maxBank,
           minIas);
    // Proves ALR-165.
    expect(!everAlert("AIRSPEED LOW") && !everAlert("STALL"), "a climbing turn at VY: %s",
           alertsShown().c_str());
  }
  printf(
      "%-14s turn %.0f deg, %.0f kt least; AIRSPEED LOW %.1f s, wing near the stall %.1f s, stalled %.1f s; "
      "alerts: %s\n",
      name.c_str(), maxBank, minIas, warnedAt, slowAt, stallAt, alertsShown().c_str());
}
void departureTurn26() {
  departureTurn("cytz-dep-turn", false);
}
void departureTurnSlow() {
  departureTurn("cytz-dep-turn-slow", true);
}

// ---- The circuit -------------------------------------------------------------------------------
// Circuits on 26, south over the lake (left-hand), with a touch-and-go and a full stop: nothing but the 500
// calls, the CN Tower 1.5 NM north of the downwind.
void circuits26() {
  publishToronto();
  startOnRunway("cytz-circuit", "CYTZ", "26");
  destination = pilot.rwy;
  RunwayEnd r = pilot.rwy;
  phases::circuit(r, 1);
  expect(flight.wheels && !flight.crashed, "the first circuit did not end on the runway");
  fly(3);
  note("PILOT", "touch-and-go");
  phases::circuit(r, 2);
  expect(flight.wheels && !flight.crashed, "the second circuit did not end on the runway");
  fly(40, [] { return flight.ias < 20; });
  auto loud = phases::loudAlerts();
  // Proves part of ALR-134.
  expect(loud.empty(), "circuits at CYTZ raised %s", phases::joined(loud).c_str());
  printf("%-14s alerts: %s; %d phase changes\n", name.c_str(), alertsShown().c_str(), phaseChanges());
}

// ---- Landings -----------------------------------------------------------------------------------
// The visual approaches: 26 over the Port Lands and the Eastern Gap, 08 over the lake from Humber Bay.
void visual26() {
  publishToronto();
  visualArrival("cytz-visual-26", "CYTZ", "26", 4);
}
void visual08() {
  publishToronto();
  visualArrival("cytz-visual-08", "CYTZ", "08", 4);
}
// 15 kt across 26 from the south, the island's usual wind off the lake; the landing stops on the runway.
// The airspace heads-up shown under 500 ft on the way in: the landing is not going on into Pearson's zone.
std::string saidLow;
void watchLow() {
  if (saidLow.empty() && airspaceOnFlight() && truthAgl() < 500 && !flight.wheels)
    saidLow = std::string(airMap->saying) + " at " + std::to_string(int(truthAgl())) + " ft, track " +
              std::to_string(int(shown.track));
}
void crosswind26() {
  // Proves ASP-031.
  publishToronto();
  saidLow.clear();
  eachFrame = watchLow;
  phases::windLanding("cytz-xwind-26", "CYTZ", "26", 3, -90, 15);
  eachFrame = nullptr;
  expect(saidLow.empty(), "the airspace heads-up on short final: %s", saidLow.c_str());
  RunwayEnd r = runway("CYTZ", "26");
  float along, right;
  phases::runwayFrame(r, along, right);
  float lengthNm = 3988 / 6076.f;
  expect(along > 0 && along < lengthNm && fabsf(right) < .02f,
         "stopped %.0f ft along 26 and %.0f ft off its centreline", along * 6076, right * 6076);
  printf("%-14s stopped %.0f ft along, %.0f ft off the centreline\n", name.c_str(), along * 6076,
         right * 6076);
}
// A go-around from 100 ft on 26: runway heading to 800 ft, a left turn south over the lake, 1,500 ft.
// Nothing from the towers: they are behind and to the right.
void goAround26() {
  publishToronto();
  RunwayEnd r = runway("CYTZ", "26");
  double lat, lon;
  offset(r.latitude, r.longitude, r.trueCourse, -3.0f * 1852, 0, lat, lon);
  startAirborne("cytz-goaround", lat, lon, 850, r.trueCourse);
  destination = r;
  pilot.rwy = r;
  pilot.task = Pilot::Land;
  pilot.flareFt = 0;
  fly(200, [] { return truthAgl() < 100 && flight.vertical < 0; });
  note("PILOT", "goes around");
  pilot.task = Pilot::Hand;
  pilot.heading = north.shown(r.trueCourse);
  pilot.pitchForSpeed = true;
  pilot.speedKt = aircraft.vyKt;
  pilot.throttle = 1;
  pilot.pitchCmd = 8;
  pilot.altitudeFt = 1500;
  fly(120, [] { return shownAlt() > 800; });
  pilot.maxBank = 20;
  pilot.heading = north.shown(r.trueCourse - 90);
  fly(120, [] { return shownAlt() > 1400; });
  snap("climb");
  expect(terrainAlerts() == 0 && !everAlert("DON'T SINK"), "a go-around off 26: %s", alertsShown().c_str());
  printf("%-14s alerts: %s; %d phase changes\n", name.c_str(), alertsShown().c_str(), phaseChanges());
}

// ---- Along the lakeshore -----------------------------------------------------------------------
// East along the shore at 1,500 ft, south of the island, from Humber Bay to the Scarborough Bluffs: under
// Pearson's terminal area, through the City Centre zone, the CN Tower 1.8 NM to the north. Quiet: no
// terrain or obstacle alert, and the heads-up says what the path goes into without nagging.
void lakeshore() {
  publishToronto();
  startAt("cytz-lakeshore", 43.612, -79.52, 1500, 90);
  pilot.byTrack = true;
  pilot.heading = 90;
  pilot.altitudeFt = 1500;
  Heads h;
  float closest = 99;
  bool shot = false;
  fly(900, [&] {
    h.step();
    closest = fminf(closest, nmTo(towerLat, towerLon));
    if (!shot && simLongitudeNow() > towerLon) {
      shot = true;
      snap("abeam-tower");
    }
    return simLongitudeNow() > -79.20;
  });
  expect(terrainAlerts() == 0, "along the lakeshore at 1,500 ft: %s", alertsShown().c_str());
  expect(h.seen.changes <= 6, "the airspace heads-up changed %d times along the shore", h.seen.changes);
  printf("%-14s closest to the tower %.1f NM; alerts: %s; %d heads-up changes\n", name.c_str(), closest,
         alertsShown().c_str(), h.seen.changes);
}
// At the CN Tower from the lake at 1,000 ft, 3.2 NM out: the one flight here that must be loud. A climb
// cannot clear a tower 1,000 ft over the path, so OBSTACLE comes a minute out, before any PULL UP, and the
// director's escape is a turn away (FlightDirector::chooseEscape), flown before the warning is due.
void towerTooLow() {
  publishToronto();
  startAt("cytz-tower", towerLat - 3.2 / 60, towerLon, 1000, 0);
  flight.setWind(0, 0);  // Still air: the heading held is the track, straight at the tower.
  // On the director, holding the heading and 1,000 ft: a climb straight on cannot clear a tower 1,000 ft
  // over the path, and its escape is the turn, which the director flies (FlightDirector::chooseEscape).
  director.engage(directorInputs());
  director.selectHeading(directorInputs(), true);
  director.setAltitude(1000);
  director.selectAltitude(directorInputs(), false);
  pilot.task = Pilot::Director;
  pilot.speedKt = 100;
  float cautionNm = NAN, warningNm = NAN, cleared = 1e9f, nearest = 1e9f;
  fly(300, [&] {
    float nm = nmTo(towerLat, towerLon);
    nearest = fminf(nearest, nm);
    // Aimed at the tower until it is told, then the director's.
    if (!isfinite(cautionNm)) {
      float north = (towerLat - simLatitudeNow()) * 60,
            east = (towerLon - simLongitudeNow()) * 60 * cosf(towerLat * .0174533f);
      director.selectedHeading =
          float(int(lroundf(phases::magnetic(atan2f(east, north) / .0174533f) + 360)) % 360);
    }
    if (!isfinite(cautionNm) && alerts.text && alerts.level >= PanelAlerts::Caution &&
        (!strcmp(alerts.text, "OBSTACLE") || !strcmp(alerts.text, "TERRAIN"))) {
      cautionNm = nm;
      snap("caution");
    }
    if (!isfinite(warningNm) && alerts.text && alerts.level == PanelAlerts::Warning) {
      warningNm = nm;
      snap("warning");
    }
    if (nm < .3f) cleared = fminf(cleared, flight.altitude / flight.foot - 2055);
    return simLatitudeNow() > towerLat + .02 || (isfinite(warningNm) && !director.escaping() && nm > 1.5f);
  });
  printf("%-14s caution %.1f NM out, warning %.1f NM out, nearest %.1f NM; alerts: %s\n", name.c_str(),
         cautionNm, warningNm, nearest, alertsShown().c_str());
  expect(isfinite(cautionNm) && cautionNm > 1.3f, "no caution before 1.3 NM from the tower: %.1f NM",
         cautionNm);
  expect(!isfinite(warningNm), "PULL UP %.1f NM from the tower, the escape turn flown", warningNm);
  expect(alertCount() == 1 && everAlert("OBSTACLE"), "the tower told other than as one OBSTACLE: %s",
         alertsShown().c_str());
  expect(cleared > 0, "passed the tower %.0f ft under its top", -cleared);
}

// ---- Away ---------------------------------------------------------------------------------------
// Off 08 and east to Oshawa at 1,500 ft on the director, under the terminal area: direct to CYOO, the
// heads-up for its zone, nothing loud.
void toOshawa() {
  publishToronto();
  startOnRunway("cytz-cyoo", "CYTZ", "08");
  Heads h;
  takeOff(120, 1500);
  fly(60, [] { return shownAlt() > 1000; });
  director.engage(directorInputs());
  director.selectHeading(directorInputs(), true);
  director.setAltitude(1500);
  director.selectAltitude(directorInputs(), false);
  pilot.task = Pilot::Director;
  pilot.speedKt = 110;  // Cruise, the climb over.
  fly(30);
  flyDirect(airportPoint("CYOO"), -1);
  fly(.5f);
  expect(director.selectNav(directorInputs()), "NAV would not select on the direct-to");
  fly(1200, [&] {
    h.step();
    return nmTo(43.9228, -78.8950) < 4;
  });
  snap("near-oshawa");
  expect(terrainAlerts() == 0, "CYTZ to Oshawa at 1,500 ft: %s", alertsShown().c_str());
  expect(h.seen.changes <= 8, "the airspace heads-up changed %d times on the way", h.seen.changes);
  printf("%-14s alerts: %s; %d heads-up changes\n", name.c_str(), alertsShown().c_str(), h.seen.changes);
}
// The engine stops over the middle of the lake on the way to Niagara, 4,500 ft, 12 NM from either shore:
// no field in reach. What the Emergency page offers, and what the glide says on the way down.
void engineOverLake() {
  publishToronto();
  startAt("cytz-lake-engine", 43.42, -79.35, 4500, 180);
  fly(10);
  note("FAULT", "engine stopped");
  pilot.engineFailed = true;
  pilot.pitchForSpeed = true;
  pilot.speedKt = aircraft.glideKt;
  fly(3);
  act(OpenEmergency, 0);
  fly(2);
  snap("emergency");
  glide::Panel& p = *glide::panel;
  std::string offered;
  for (int i = 0; i < 3; i++)
    if (p.offer[i] != glide::noAirport)
      offered += std::string(i ? ", " : "") + airportWaypoint(p.offer[i]).ident;
  printf("%-14s offered: %s; notice: %s\n", name.c_str(), offered.empty() ? "none" : offered.c_str(),
         p.notice);
  note("GLIDE", "offered " + (offered.empty() ? std::string("none") : offered));
  // 12 NM out from 4,500 ft at 9.7 to 1, no field is in reach: the page says so, and offers the nearest to
  // glide toward, short by what it is short.
  expect(p.known && p.anyField && !p.inReach, "the page should say no field is in reach");
  expect(offered.rfind("CYTZ", 0) == 0, "the field offered first is %s, not Billy Bishop", offered.c_str());
  if (p.offer[0] != glide::noAirport) {
    Waypoint w = airportWaypoint(p.offer[0]);
    glideTo(w);
    page = Instrument;
    pilot.task = Pilot::Director;
    fly(4);
    snap("declared");
    std::string said = p.notice;
    fly(600, [&] {
      if (said != p.notice && (said = p.notice).size()) note("GLIDE", said);
      return truthAgl() < 300;
    });
    snap("low");
  }
  // Proves part of ALR-149.
  expect(!everAlert("PULL UP"), "PULL UP while gliding over the lake");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

}  // namespace cytz

template <class Add>
void cytzFlights(Add add) {
  using namespace cytz;
  add("cytz-ground", groundAtCytz);
  add("cytz-dep-26", departure26);
  add("cytz-dep-08", departure08);
  add("cytz-dep-turn", departureTurn26);
  add("cytz-dep-turn-slow", departureTurnSlow);
  add("cytz-circuit", circuits26);
  add("cytz-visual-26", visual26);
  add("cytz-visual-08", visual08);
  add("cytz-xwind-26", crosswind26);
  add("cytz-goaround", goAround26);
  add("cytz-lakeshore", lakeshore);
  add("cytz-tower", towerTooLow);
  add("cytz-cyoo", toOshawa);
  add("cytz-lake-engine", engineOverLake);
}
