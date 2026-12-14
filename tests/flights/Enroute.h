// En route and terminal: flown by tests/Flights.cpp.

Waypoint navaid(const char* ident) {
  for (unsigned i = 0; i < navdata::navaidCount; i++)
    if (!strcmp(navdata::navaids[i].ident, ident)) return navaidWaypoint(i);
  printf("FAIL no navaid %s\n", ident);
  failures++;
  return Waypoint{};
}
Waypoint fixPoint(const char* ident) {
  for (unsigned i = 0; i < navdata::fixCount; i++)
    if (!strncmp(navdata::fixes[i].ident, ident, 5)) return fixWaypoint(i);
  printf("FAIL no fix %s\n", ident);
  failures++;
  return Waypoint{};
}
Waypoint airportPoint(const char* ident) {
  int a = airport(ident);
  return a < 0 ? Waypoint{} : airportWaypoint(unsigned(a));
}
// The director on, flying the leg, at an altitude.
// Straight after a direct-to the leg is not yet worked out (a frame does it): flown half a second, as a
// pilot's hand takes, and NAV selected then. NAV refused was a flight flown on HDG instead, unnoticed.
void directorOnNav(int altitudeFt) {
  director.engage(directorInputs());
  if (!director.selectNav(directorInputs())) {
    fly(.5f);
    expect(director.selectNav(directorInputs()), "NAV would not select on the leg");
  }
  director.setAltitude(altitudeFt);
  director.selectAltitude(directorInputs(), false);
  pilot.task = Pilot::Director;
}
// Off a leg, the most either side once the turn onto it is over.
struct LegWatch {
  std::string ident;
  float most = 0, startS = 0;
  bool turned = false;
};

// A plan round Puget Sound flown on the director: a direct to its first waypoint, a 30 degree turn at
// SEA, a 125 degree turn at PAE, a direct to OLM chosen mid-plan and the plan taken up again from
// there. At each waypoint the leg changes as the turn starts and the turn ends on the next leg.
void planPugetSound() {
  startAirborne("plan-puget", 47.37, -122.30, 2500, 0);
  plan.count = 0;
  for (const char* id : {"SEA", "PAE"}) plan.add(navaid(id));
  plan.add(airportPoint("KPWT"));
  plan.add(navaid("OLM"));
  flyPlan();
  fly(.5f);
  directorOnNav(3500);
  traceEvery = 60;
  std::vector<LegWatch> legs;
  std::string was;
  auto track = [&]() {
    if (!leg.active) return false;
    if (was != leg.to.ident) {
      was = leg.to.ident;
      legs.push_back({was, 0, now_s()});
    }
    LegGuidance g = guideAlong(leg, simLatitudeNow(), simLongitudeNow());
    // Once the turn onto the leg has brought the track within 10 degrees of it, the aircraft is on it.
    if (!legs.back().turned && fabsf(remainderf(truthTrack() - g.desiredTrack, 360)) < 10)
      legs.back().turned = true;
    if (legs.back().turned && g.alongNm > 1)
      legs.back().most = fmaxf(legs.back().most, fabsf(g.crossTrackNm));
    return false;
  };
  fly(1500, [&] {
    track();
    return leg.active && !strcmp(leg.to.ident, "KPWT") &&
           guideAlong(leg, shown.latitude, shown.longitude).nm < 12;
  });
  expect(!strcmp(leg.to.ident, "KPWT"), "never sequenced to KPWT: leg %s", leg.to.ident);
  snap("leg-kpwt");
  // Direct to OLM, chosen in the plan: the plan carries on from there.
  flyDirect(plan.points[3], 3);
  fly(2400, [&] {
    track();
    return leg.active && guideAlong(leg, shown.latitude, shown.longitude).nm < 2;
  });
  snap("olm");
  for (auto& l : legs) {
    printf("%-14s leg to %-5s held within %.2f NM of its line\n", name.c_str(), l.ident.c_str(), l.most);
    expect(l.most < .15f, "off the leg to %s by %.2f NM after its turn", l.ident.c_str(), l.most);
  }
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

// Direct to OLM and on past it with nothing after it: the time to it runs down to the waypoint, and past
// it the bar says it was passed and gives no time to a place behind. No name stands on the path marker.
void directPast() {
  Waypoint olm = navaid("OLM");
  double lat, lon;
  offset(olm.latitude, olm.longitude, 5, 6 * 1852, 0, lat, lon);
  startAirborne("direct-past", lat, lon, 3300, 185);
  plan.count = 0;
  flyDirect(olm, -1);
  fly(.5f);
  directorOnNav(3500);
  fly(100);
  expect(!navNow.passed && isfinite(navNow.eteMin), "before OLM: passed %d, ETE %.1f", navNow.passed,
         navNow.eteMin);
  snap("before");
  fly(240, [] { return navNow.passed && navNow.nm > 1; });
  expect(navNow.passed && !isfinite(navNow.eteMin), "past OLM: passed %d, ETE %.1f", navNow.passed,
         navNow.eteMin);
  fly(.2f);
  snap("past");
}

// The selected altitude changed again and again on the director, over the flat water of Puget Sound:
// FLC up, VS down, the altitude changed while it is being captured, and a level-off from a fast climb.
// Each is reached without passing it by more than a little, the ALTITUDE caution never comes on for
// an altitude being captured, and it does come when the pilot lets a held altitude go.
struct Capture {
  float mostPastFt = 0;  // Past the selected altitude, the far side, after first reaching it.
  float seconds = NAN;   // To within 50 ft.
};
Capture flyTo(int feet, bool levelChange, int rate, float seconds) {
  Capture c;
  director.levelChange = levelChange;
  director.setRate(rate);
  director.setAltitude(feet);
  director.selectAltitude(directorInputs(), false);
  float from = flight.altitude / flight.foot, start = now_s();
  bool up = feet > from, reached = false;
  fly(seconds, [&] {
    float alt = flight.altitude / flight.foot, past = up ? alt - feet : feet - alt;
    if (!reached && past > -50) reached = true, c.seconds = now_s() - start;
    if (reached) c.mostPastFt = fmaxf(c.mostPastFt, past);
    return false;
  });
  printf("%-14s to %d ft by %s: %.0f s, past it by %.0f ft at most\n", name.c_str(), feet,
         levelChange ? "FLC" : "VS", c.seconds, c.mostPastFt);
  return c;
}
void altitudeChanges() {
  startAirborne("altitudes", 47.60, -122.42, 3000, 340);
  director.engage(directorInputs());
  director.selectHeading(directorInputs(), true);
  pilot.task = Pilot::Director;
  traceEvery = 30;
  Capture c = flyTo(6500, true, 700, 300);
  expect(c.mostPastFt < 80, "FLC climb to 6,500 went %.0f ft past", c.mostPastFt);
  snap("level-6500");
  c = flyTo(4500, false, 800, 240);
  expect(c.mostPastFt < 80, "VS descent to 4,500 went %.0f ft past", c.mostPastFt);
  // Down at 1,000 fpm to 2,500, changed to 3,500 just as the capture starts.
  director.levelChange = false;
  director.setRate(1000);
  director.setAltitude(2500);
  director.selectAltitude(directorInputs(), false);
  fly(120, [] { return director.vertical == FlightDirector::Altitude; });
  snap("capturing-2500");
  c = flyTo(3500, false, 1000, 180);
  expect(c.mostPastFt < 80, "the capture changed to 3,500 went %.0f ft past", c.mostPastFt);
  // A fast climb on VS at 1,500 fpm, levelled at 4,000.
  c = flyTo(4000, false, 1500, 180);
  expect(c.mostPastFt < 100, "the 1,500 fpm climb to 4,000 went %.0f ft past", c.mostPastFt);
  expect(!everAlert("ALTITUDE"), "ALTITUDE came on while altitudes were being captured");
  // Held, then let go: the pilot stops following the bars and lets the nose sag 2 degrees.
  fly(20);
  pilot.task = Pilot::Stunt;
  // The speed is held with the power, so the sag is all descent: 3 degrees, as 2 with the throttle
  // chasing the speed took 90 s to lose 126 ft, under the alert's 200.
  float pitch0 = flight.pitch;
  pilot.stunt = [pitch0](float dt) {
    flight.commandPitch = pitch0 - 3;
    flight.commandBank = director.bankTarget;
    throttleFor(100, dt);
  };
  float t = now_s();
  fly(90, [] { return alerts.text && !strcmp(alerts.text, "ALTITUDE"); });
  float off = 4000 - shownAlt();
  printf("%-14s ALTITUDE after %.1f s, %.0f ft low\n", name.c_str(), now_s() - t, off);
  expect(alerts.text && !strcmp(alerts.text, "ALTITUDE") && off > 180 && off < 260,
         "ALTITUDE %s, %.0f ft low", alerts.text ? alerts.text : "not shown", off);
  fly(1);
  snap("altitude-let-go");
  // Back on the bars: it goes again.
  pilot.task = Pilot::Director;
  fly(60);
  expect(!alerts.text, "%s still up after the altitude was flown back", alerts.text ? alerts.text : "");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

// The ground at a place from the store's finest samples, metres (as TerrainScenes reads the truth).
float trueGroundM(double latitude, double longitude) {
  double per = 3600 / terrain::base, r = (90 - latitude) * per, c = (longitude + 180) * per;
  long i = long(floor(r)), j = long(floor(c));
  float fr = float(r - i), fc = float(c - j);
  auto h = [](long a, long b) { return terrain::metres(terrain::sample(0, a, b)); };
  return (h(i, j) * (1 - fc) + h(i, j + 1) * fc) * (1 - fr) +
         (h(i + 1, j) * (1 - fc) + h(i + 1, j + 1) * fc) * fr;
}
// The highest ground within `halfNm` of a straight line `nm` long from a place, feet.
float highestAlongFt(double lat, double lon, float trueCourse, float nm, float halfNm) {
  float most = -1e9f;
  for (float a = 0; a <= nm * 1852; a += 90)
    for (float r = -halfNm * 1852; r <= halfNm * 1852; r += 90) {
      double la, lo;
      offset(lat, lon, trueCourse, a, r, la, lo);
      most = fmaxf(most, trueGroundM(la, lo) / .3048f);
    }
  return most;
}
// Level across the Cascades on a heading, `clearFt` over the highest ground within `halfNm` of the line
// for 25 NM, with no wind to blow it off the line. Returns the alerts that showed.
std::string ridgeCrossing(const char* flightName, double lat, double lon, float trueCourse, float clearFt,
                          float halfNm = 1) {
  startAirborne(flightName, lat, lon, 1000, trueCourse);
  highestAlongFt(lat, lon, trueCourse, 25,
                 halfNm);  // The first look asks for the chunks; the second reads them.
  float top = highestAlongFt(lat, lon, trueCourse, 25, halfNm);
  float altitude = top + clearFt;
  flight.altitude = altitude * flight.foot;
  // Put up there in one step, as the simulator's jump does: an escape from the ground at the start's 1,000 ft,
  // and the caution it carries, are of a place left.
  simMoved();
  flight.setWind(0, 0);
  flySim(15000);
  // By hand along the line itself, by the GPS track: a heading held for 25 NM drifted 0.2 NM off a line
  // whose ground was measured 0.05 NM either side.
  pilot.task = Pilot::Hand;
  pilot.byTrack = true;
  pilot.heading = trueCourse;
  pilot.altitudeFt = altitude;
  pilot.answersWarnings = false;
  t0 = millis() * .001f;
  float least = 1e9f, widest = 0;
  printf("%-14s highest ground %.0f ft; flown at %.0f ft\n", flightName, top, altitude);
  fly(25 * 3600 / 100.f, [&] {
    least = fminf(least, truthAgl());
    double n = metresNorth(lat, simLatitudeNow()), e = metresEast(lat, lon, simLongitudeNow());
    float c = trueCourse * 0.0174533f;
    float rightNm = float(-n * sin(c) + e * cos(c)) / 1852;
    pilot.heading = trueCourse - constrain(rightNm * 150, -15.f, 15.f);
    widest = fmaxf(widest, fabsf(rightNm));
    return false;
  });
  printf("%-14s closest the ground came: %.0f ft, as far as %.2f NM off the line; alerts: %s\n", flightName, least,
         widest, alertsShown().c_str());
  return alertsShown();
}
void ridgeCrossings() {
  // East from North Bend over the Cascade crest north of the pass, and north-east from Enumclaw
  // past Mount Rainier's foothills. 1,000 ft over the highest ground is legal and calm: no TERRAIN.
  struct Line {
    const char* name;
    double lat, lon;
    float course;
  } lines[] = {{"ridge-cascades", 47.55, -121.75, 85},
               {"ridge-enumclaw", 47.20, -121.95, 120},
               {"ridge-olympics", 47.75, -123.55, 160}};
  for (auto& l : lines) {
    std::string said = ridgeCrossing(l.name, l.lat, l.lon, l.course, 1000);
    expect(said == "none", "1,000 ft over the ridges raised %s", said.c_str());
  }
  // 200 ft over the highest ground on the line itself is below the 250 ft clearance of cruise: TERRAIN.
  std::string said = ridgeCrossing("ridge-200", 47.55, -121.75, 85, 200, .05f);
  expect(everAlert("TERRAIN"), "200 ft over the ridges raised %s", said.c_str());
}

// Through Snoqualmie Pass along I-90 as VFR pilots fly it, on a plan of points along the valley: the
// valley floor rising from 500 ft to the pass at 3,000, the walls up to 5,600 ft either side. At
// 5,500 ft the way ahead clears by 700 ft except where it should not; at 4,500 ft the walls ahead of
// the turns are close.
void snoqualmiePass(const char* flightName, int altitudeFt, std::string* said) {
  startAirborne(flightName, 47.53, -121.90, 1500, 110);
  flight.altitude = altitudeFt * flight.foot;
  flySim(10000);
  t0 = millis() * .001f;
  plan.count = 0;
  const double points[][2] = {{47.495, -121.77}, {47.435, -121.62}, {47.415, -121.47},
                              {47.395, -121.38}, {47.27, -121.21},  {47.19, -120.93}};
  for (auto& p : points) plan.add(coordinateWaypoint(p[0], p[1]));
  plan.add(navaid("ELN"));
  flyPlan();
  fly(.5f);
  directorOnNav(altitudeFt);
  pilot.answersWarnings = false;
  float least = 1e9f;
  fly(2400, [&] {
    least = fminf(least, truthAgl());
    return leg.active && leg.planIndex == plan.count - 1 &&
           guideAlong(leg, shown.latitude, shown.longitude).nm < 3;
  });
  printf("%-14s closest the ground came: %.0f ft; alerts: %s\n", flightName, least, alertsShown().c_str());
  *said = alertsShown();
}
int cautions(const char* text) {
  int n = 0;
  for (auto& e : events) n += e.kind == "ALERT" && e.what.rfind(text, 0) == 0;
  return n;
}
void passFlights() {
  std::string said;
  // The escape, ended once level flight clears by the caution's 700 ft and 100 more, is not a staircase of
  // short climbs: five TERRAIN cautions at 5,500 ft and twelve at 4,500 before, two and three now.
  snoqualmiePass("pass-5500", 5500, &said);
  expect(!flight.crashed && cautions("TERRAIN") <= 2 && !everAlert("PULL UP"), "%s", said.c_str());
  snap("east-of-pass");
  snoqualmiePass("pass-4500", 4500, &said);
  expect(!flight.crashed && cautions("TERRAIN") <= 3 && !everAlert("PULL UP"), "%s", said.c_str());
}

// Toward Seattle's Class B from the west, at 2,500 ft under its shelves and then into its surface
// area: the heads-up under the outside view, what it says and when, and what is said once inside.
struct AirspaceSeen {
  std::string was;
  bool shown = false;
  int changes = 0, aheads = 0, insides = 0;
  float since = 0, shortestInside = 1e9f;  // Seconds: when the last change was, and the least an "Inside" stood.
  bool wasInside = false;
  void watch() {
    bool on = airspaceOnFlight();
    std::string now = airMap->watch.fade > 0 ? std::string(airMap->saying) : "";
    // Only the place and the distance's first change: the miles count down every search.
    std::string key = now.substr(0, now.find(" in "));
    key = key.substr(0, key.find(" \xC2\xB7 nearest edge"));
    if (key != was || on != shown) {
      note("AIRSPACE", (on            ? "shown: "
                        : now.empty() ? ""
                                      : "held: ") +
                           (now.empty() ? std::string("-") : now));
      if (wasInside) shortestInside = fminf(shortestInside, now_s() - since);
      bool inside = !key.compare(0, 7, "Inside ");
      if (key != was && !key.empty()) (inside ? insides : aheads)++;
      wasInside = inside && on;
      since = now_s();
      was = key;
      shown = on;
      changes++;
    }
  }
};
void seattleClassB() {
  // Proves ASP-032.
  const airspace::Store* store = testAirspace();
  expect(store, "no airspace store in tests/data");
  if (!store) return;
  airspace::publish(store);
  startAirborne("class-b", 47.47, -122.80, 2500, 90);
  pilot.altitudeFt = 2500;
  pilot.heading = shownHeading();
  traceEvery = 0;
  AirspaceSeen a;
  float firstNm = NAN, firstS = NAN;
  fly(900, [&] {
    a.watch();
    if (!isfinite(firstS) && airspaceOnFlight()) {
      firstS = now_s();
      firstNm = airMap->watch.entry.nm;
      snap("heads-up");
    }
    return shown.longitude > -122.33;
  });
  snap("inside");
  printf("%-14s first said %.1f NM out at %.0f s\n", name.c_str(), firstNm, firstS);
  expect(isfinite(firstS), "never said anything about Seattle's airspace");
  // Held level by hand under the 3,000 ft shelf, each airspace the path goes into is told of once ahead, in
  // order, and once more as it is gone into; it used to swap between the shelf above ("Climbing into") and the
  // zone ahead every few seconds. The start's own (the descent to 2,500 ft, answered at once) is one of them.
  expect(a.aheads <= 4, "airspace ahead was told of %d times", a.aheads);
  expect(a.insides >= 1 && a.insides <= 3, "being inside was told %d times", a.insides);
  // And what is gone into stands its few seconds: Class B 1.6 NM on took its place after one.
  expect(a.shortestInside >= 5, "an airspace gone into was told for only %.1f s", a.shortestInside);
  expect(a.changes <= 9, "what is told of changed %d times", a.changes);
  airspace::publish(nullptr);
}

// Toward the Cedar Hill masts south-west of Dallas, the tallest standing 2,000 ft over the ground, at
// 1,000 ft over the ground as a night VFR flight might be: OBSTACLE in time, and the mast in the picture.
void cedarHill() {
  // The tallest mast within 10 NM of the farm.
  const terrain::Obstacle* tallest = nullptr;
  for (unsigned i = 0; i < terrain::obstacleSet->count; i++) {
    const terrain::Obstacle& o = terrain::obstacleSet->data[i];
    if (fabs(o.latitude - 32.60) > .15 || fabs(o.longitude + 96.95) > .18) continue;
    if (!tallest || (o.top & 0x7fff) > (tallest->top & 0x7fff)) tallest = &o;
  }
  expect(tallest, "no masts near Cedar Hill");
  if (!tallest) return;
  float topFt = tallest->top & 0x7fff;
  double lat, lon;
  offset(tallest->latitude, tallest->longitude, 45, 7 * 1852, 0, lat, lon);  // 7 NM north-east of it.
  startAirborne("cedar-hill", lat, lon, 1000, 225);
  flight.setWind(0, 0);
  float groundFt = flight.ground / flight.foot;
  printf("%-14s the tallest mast tops %.0f ft, %.0f ft over the ground here; flying at %.0f ft\n",
         name.c_str(), topFt, topFt - groundFt, flight.altitude / flight.foot);
  pilot.task = Pilot::Hand;
  pilot.altitudeFt = shownAlt();
  pilot.answersWarnings = false;
  // Steered at the mast by its bearing, as a pilot who has not seen it would fly on.
  pilot.byTrack = true;
  auto toMast = [&] {
    return float(
        directLeg(simLatitudeNow(), simLongitudeNow(), tallest->latitude, tallest->longitude).trueBearing);
  };
  float nmAtAlert = NAN;
  const char* first = nullptr;
  int departures = 0;
  fly(400, [&] {
    pilot.heading = toMast();
    float nm = float(
        directLeg(simLatitudeNow(), simLongitudeNow(), tallest->latitude, tallest->longitude).nauticalMiles);
    if (alerts.text && !first) {
      first = alerts.text, nmAtAlert = nm;
      fly(1);
      snap("warning");
    }
    departures += terrain::phasing.phase == clearance::Takeoff;
    return nm < .3f || flight.crashed;
  });
  float kt = hypotf(flight.groundEast(), flight.groundNorth()) / flight.knot, s = nmAtAlert / kt * 3600;
  printf("%-14s first %s at %.2f NM, %.0f s out; alerts: %s\n", name.c_str(), first ? first : "nothing",
         nmAtAlert, s, alertsShown().c_str());
  // Level and 930 ft under the top, a 6 degree climb begun now would not clear it: the TSO's imminent
  // impact, a warning (docs/systems/terrain-awareness.md). It comes 40 s out at least.
  expect(first && s >= 40, "the first alert only %.0f s before the mast", s);
  // Too tall to climb over from 40 s out, it is a caution first: PULL UP used to come with nothing before it.
  expect(first && !strcmp(first, "OBSTACLE"), "the first alert was %s, not OBSTACLE",
         first ? first : "nothing");
  // Held level by hand at 850 ft over the ground, nothing here is a departure: a gust used to make it one.
  expect(!departures, "a departure for %d steps", departures);
}

// The map through the turn at Paine onto the leg to Bremerton, and the profile in the descent after it:
// the leg drawn ahead as the aircraft turns, the next leg's line, and the path down to the selected altitude.
void mapInTurn() {
  Waypoint pae = navaid("PAE");
  double lat, lon;
  offset(pae.latitude, pae.longitude, 180, 4 * 1852, 0, lat, lon);
  startAirborne("map-turn", lat, lon, 4000, 340);
  plan.count = 0;
  for (const char* id : {"SEA", "PAE"}) plan.add(navaid(id));
  plan.add(airportPoint("KPWT"));
  flyPlanLeg(1);  // On the leg from Seattle to Paine already.
  fly(.5f);
  directorOnNav(4500);
  act(OpenMap, 0);
  mapState.range = 3;  // 10 NM.
  setMapUp(TrackUp);
  fly(120, [] { return !strcmp(leg.to.ident, "KPWT") && fabsf(shown.bank) > 15; });
  expect(page == MapPage && !strcmp(leg.to.ident, "KPWT"), "on the map in the turn: page %d, leg to %s", page,
         leg.to.ident);
  fly(3);
  snap("map-in-turn");
  fly(60);
  // Down at 700 fpm to 2,500 on the leg to Bremerton, with the profile open.
  director.levelChange = false;
  director.setRate(700);
  director.setAltitude(2500);
  director.selectAltitude(directorInputs(), false);
  act(MapProfile, 2);
  fly(60);
  expect(page == MapPage && mapState.profileOpen && shown.vsFpm < -400,
         "profile in the descent: page %d, open %d, %.0f fpm", page, mapState.profileOpen, shown.vsFpm);
  snap("profile-descent");
  act(CloseMap, 0);
  fly(120);
  expect(fabsf(shown.altFt - 2500) < 100, "levelled at %.0f ft", shown.altFt);
}

// Off the plan's line by 2 NM on a heading parallel to it, past Seattle abeam: the plan goes on to the
// next leg there, as the waypoint is passed, and NAV, chosen then, intercepts the leg to Paine.
void passedAbeam() {
  Waypoint olm = navaid("OLM"), sea = navaid("SEA");
  float course = float(directLeg(olm.latitude, olm.longitude, sea.latitude, sea.longitude).trueBearing);
  double lat, lon, abeamLat, abeamLon;
  offset(sea.latitude, sea.longitude, course + 180, 8 * 1852, 0, lat, lon);
  offset(lat, lon, course + 90, 2 * 1852, 0, lat, lon);
  offset(sea.latitude, sea.longitude, course + 90, 2 * 1852, 0, abeamLat, abeamLon);
  startAirborne("abeam", lat, lon, 3000, course - north.variation);
  plan.count = 0;
  for (const char* id : {"OLM", "SEA", "PAE"}) plan.add(navaid(id));
  flyPlanLeg(1);
  fly(.5f);
  director.engage(directorInputs());
  director.selectHeading(directorInputs(), false);
  director.selectedHeading = float(int(lroundf(course - north.variation + 360)) % 360);
  director.setAltitude(3500);
  director.selectAltitude(directorInputs(), false);
  pilot.task = Pilot::Director;
  float abeamNm = NAN;
  fly(600, [&] {
    if (!strcmp(leg.to.ident, "PAE")) {
      abeamNm = float(directLeg(simLatitudeNow(), simLongitudeNow(), abeamLat, abeamLon).nauticalMiles);
      return true;
    }
    return false;
  });
  printf("%-14s on to PAE %.2f NM from abeam Seattle\n", name.c_str(), abeamNm);
  expect(abeamNm < .5f, "on to PAE %.2f NM from abeam Seattle", abeamNm);
  snap("sequenced");
  director.selectNav(directorInputs());
  float off = NAN;
  fly(400, [&] {
    LegGuidance g = guideAlong(leg, simLatitudeNow(), simLongitudeNow());
    off = fabsf(g.crossTrackNm);
    return off < .05f;
  });
  expect(off < .05f, "NAV left the leg to PAE %.2f NM off", off);
}

// The box followed exactly in a crosswind, over the flat water of Puget Sound: the pilot keeps the marker in
// it and nothing else, and must stay in the tunnel. On a heading the path is drawn along the track the heading
// makes good in the wind as it is when set; then the wind may build or veer, or gust. A wind 10 degrees of drift
// from the one drawn held the aircraft 760 ft downwind of the path with the box centred, while the director
// steered by the heading: these five were 250 to 680 ft off the path after the first minute, every one out of
// the tunnel. It steers by the track now (docs/systems/guidance/README.md, "Decisions").
struct CrosswindCase {
  const char* name;
  float heading;           // True, at the start.
  float turnBy;            // Degrees the selected heading is turned from the present one.
  float windFrom, windKt;  // At the start, true.
  float gust, rough;       // The gusts' size, m/s, and the share of the rocking they give.
  float laterFrom, laterKt, laterS;  // The wind it changes to after the heading is set, over laterS (0: none).
  float wallFt;            // The most off the path once a minute has gone.
};
// The tunnel's own way out: 15% past its wall of 220 ft (FdTunnel.h, stepTunnel).
constexpr float tunnelOutFt = 220 * 1.15f;
// XW_OUT names a folder for each flight's cross-track over time, as CSV.
void crosswindHeading(const CrosswindCase& c) {
  startAirborne(c.name, 47.60, -122.42, 3000, c.heading);
  flight.setWind(c.windFrom, c.windKt);
  flight.gustiness = c.gust;
  flight.roughness = c.rough;
  fly(40);
  director.engage(directorInputs());
  director.adjustHeading(int(c.turnBy));
  pilot.task = Pilot::Director;
  float t = now_s();
  FILE* out = nullptr;
  if (const char* folder = getenv("XW_OUT")) {
    out = fopen((std::string(folder) + "/" + c.name + ".csv").c_str(), "w");
    if (out) fprintf(out, "t,right_ft,heading,track,selected,correction,bank,bars,inside,true_heading\n");
  }
  float worst = 0, late = 0, lastSign = 0;
  int reversals = 0, frame = 0;
  bool left = false;
  float e0 = -c.windKt * sinf(c.windFrom * .0174533f), n0 = -c.windKt * cosf(c.windFrom * .0174533f);
  float e1 = -c.laterKt * sinf(c.laterFrom * .0174533f), n1 = -c.laterKt * cosf(c.laterFrom * .0174533f);
  fly(360, [&] {
    float s = now_s() - t;
    if (c.laterS > 0) {  // From 20 s on, over laterS.
      float u = fminf(1, fmaxf(0, (s - 20) / c.laterS));
      flight.windEast = (e0 + (e1 - e0) * u) * flight.knot;
      flight.windNorth = (n0 + (n1 - n0) * u) * flight.knot;
    }
    float right = tunnel.latM / .3048f;
    if (out && ++frame % 25 == 0)
      fprintf(out, "%.1f,%.1f,%.1f,%.1f,%.0f,%.2f,%.2f,%.2f,%d,%.1f\n", s, right, shown.heading,
              north.shown(shown.courseTrue), director.selectedHeading, director.headingCorrection, flight.bank,
              director.bankTarget, tunnel.inside, north.shown(flight.heading));
    worst = fmaxf(worst, fabsf(right));
    if (s > 60) late = fmaxf(late, fabsf(right)), left = left || !tunnel.inside;
    // An S-turn is the aircraft banked one way and then the other: reversals past 3 degrees, once the turn
    // the heading asked for is over.
    if (s > 60 && fabsf(flight.bank) > 3) {
      float sign = flight.bank > 0 ? 1 : -1;
      if (lastSign && sign != lastSign) reversals++;
      lastSign = sign;
    }
    return false;
  });
  if (out) fclose(out);
  snap("held");
  printf("%-14s off the path: at most %.0f ft, %.0f ft after the first minute, %+.0f ft at the end; %d bank "
         "reversals; heading %.0f for %.0f, track %.0f\n",
         c.name, worst, late, tunnel.latM / .3048f, reversals, shown.heading, director.selectedHeading,
         north.shown(shown.courseTrue));
  expect(late < c.wallFt && !left, "following the box %.0f ft off the path after the first minute%s", late,
         left ? ", out of the tunnel" : "");
  expect(c.rough > 0 || reversals <= 1, "%d bank reversals following the box in smooth air", reversals);
  expect(director.lateral == FlightDirector::Heading && tunnel.on, "HDG %s, the tunnel %s", director.lateralName(),
         tunnel.on ? "on" : "off");
}
void crosswindHolds() {
  const CrosswindCase cases[] = {
      // Turned 60 degrees right onto 30 kt straight across from the right, and 60 left onto it.
      {"xwind-hdg-30", 60, 60, 210, 30, .7f, 0, 0, 0, 0, 100},
      {"xwind-hdg-30l", 180, -60, 210, 30, .7f, 0, 0, 0, 0, 100},
      // The heading set in near calm, then 30 kt across builds over a minute.
      {"xwind-hdg-build", 120, 0, 210, 3, .7f, 0, 210, 30, 60, 150},
      // 10 kt from behind veering to 25 kt across.
      {"xwind-hdg-veer", 120, 10, 250, 10, .7f, 0, 210, 25, 60, 150},
      // 25 kt across in moderate turbulence, rocking the wings: never out of the tunnel.
      {"xwind-hdg-gusts", 120, 20, 210, 25, 2, 1, 0, 0, 0, tunnelOutFt},
  };
  for (const CrosswindCase& c : cases) crosswindHeading(c);
}

template <class Add>
void enrouteFlights(Add add) {
  add("xwind-hdg", crosswindHolds);
  add("plan-puget", planPugetSound);
  add("direct-past", directPast);
  add("altitudes", altitudeChanges);
  add("ridges", ridgeCrossings);
  add("pass", passFlights);
  add("class-b", seattleClassB);
  add("cedar-hill", cedarHill);
  add("map-turn", mapInTurn);
  add("abeam", passedAbeam);
}
