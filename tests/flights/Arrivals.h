// Arrivals: flown by tests/Flights.cpp. Instrument approaches from each way in, the path joined from below
// and from above, unstable finals, the go-around and the missed approach flown out, a mis-set altimeter,
// and visual arrivals at fields with and without an approach, in the flat and in the mountains.

// The approach called `wanted` at an airport in the pack, browsed; -1 if it is not there.
int arrivalApproach(const char* airportIdent, const char* wanted) {
  for (unsigned i = 0; i < approachpack::pack.header.airportCount; i++) {
    if (strcmp(approachpack::pack.airports[i].ident, airportIdent)) continue;
    if (!browse(int(i))) return -1;
    for (unsigned k = 0; k < browsed.block->approaches; k++) {
      char n[48];
      approachName(n, sizeof(n), browsed, browsed.approaches[k]);
      if (!strcmp(n, wanted)) return int(k);
    }
  }
  return -1;
}
// The join choice called `join` ("From CVV", "Vectors to final") of approach k of `browsed`; -1 if none.
int arrivalJoin(int k, const char* join) {
  int choices = joinChoices(browsed.approaches[k]);
  for (int c = 0; c < choices; c++)
    if (!strcmp(joinName(browsed, browsed.approaches[k], c), join)) return c;
  printf("  joins of this approach:");
  for (int c = 0; c < choices; c++) printf(" [%s]", joinName(browsed, browsed.approaches[k], c));
  printf("\n");
  return -1;
}
void dumpProcedure() {
  const approach::Procedure& p = flown.flyer.procedure;
  printf(
      "  procedure: %u steps, final fix %d, missed point %d, missed first %d, path %.2f deg, TCH alt %.0f, "
      "course %.0f T\n",
      p.count, p.finalFix, p.missedPoint, p.missedFirst, p.pathAngle, p.thresholdCrossFt, p.finalCourse);
  for (unsigned i = 0; i < p.count; i++) {
    const approach::Step& s = p.steps[i];
    printf("   %2u %-6s kind %d pt %2d roles %02x  x %6.2f y %6.2f course %5.1f alt %5.0f%s\n", i, s.fix,
           s.kind, s.pathTerm, s.roles, s.x, s.y, s.course, approach::floorOf(s), s.missed ? " missed" : "");
  }
}
// Airborne at an altitude above sea level, settled, the pilot holding it by hand.
// The sensors settle for half a minute and the aircraft flies on meanwhile: it is put back where it started
// with the simulator's own jump, and has flown on 17 s (0.47 NM at the trim speed) when the flight begins.
void startAt(const char* flightName, double lat, double lon, float mslFt, float trueHeading) {
  startAirborne(flightName, lat, lon, 3000, trueHeading);
  Waypoint back{};
  back.latitude = lat;
  back.longitude = lon;
  jumpTo(back);
  flySim(2000);
  flight.altitude = mslFt * flight.foot;
  flight.placeOver(flight.ground, false);
  flySim(15000);  // The altitude settles in the filters.
  pilot.heading = shownHeading();
  pilot.altitudeFt = shownAlt();
  // The settling above dropped the aircraft to its altitude: whatever the director made of that jump (an escape,
  // armed whatever is set) is not part of the flight, as the panel's own jump ends it.
  director.disengage();
  t0 = millis() * .001f;
}
// Fly approach `approachName` at `airportIdent`, joined by `join`; the director on and followed. Returns
// false (and FAILs) if the approach would not start.
bool beginApproach(const char* airportIdent, const char* approachName, const char* join) {
  int k = arrivalApproach(airportIdent, approachName);
  expect(k >= 0, "no %s at %s", approachName, airportIdent);
  if (k < 0) return false;
  int c = arrivalJoin(k, join);
  expect(c >= 0, "no join %s", join);
  if (c < 0) return false;
  if (!director.on) director.engage(directorInputs());
  bool ok = flyApproach(unsigned(k), c);
  expect(ok, "%s %s from %s would not start", airportIdent, approachName, join);
  if (!ok) return false;
  note("PILOT", std::string("flies ") + airportIdent + " " + approachName + ", " + join);
  pilot.task = Pilot::Director;
  pilot.speedKt = 100;
  return true;
}
// The lowest the aircraft came over the ground, and the steepest descent.
struct Watch {
  float leastAglFt = INFINITY, steepestFpm = 0;
};
Watch watched;
void watchStep() {
  if (!flight.wheels) watched.leastAglFt = fminf(watched.leastAglFt, truthAgl());
  watched.steepestFpm = fminf(watched.steepestFpm, truthVs());
}

// ---- Joins of the ILS Z 16R at Paine ------------------------------------------------------------
// Vectors to final chosen far on the wrong side of the airport: south of Boeing Field, 20 NM from Paine's
// runway, flying north. The final is to the north. A sensible panel takes the aircraft to the final fix
// and turns it onto the final outside it, at the fix's altitude, never down the path from behind.
void paeVectorsFromSouth() {
  startAt("pae-vectors-south", 47.62, -122.30, 3000, 340);
  destination = runway("KPAE", "16R");
  traceEvery = 30;
  if (!beginApproach("KPAE", "ILS Z RWY 16R", "Vectors to final")) return;
  dumpProcedure();
  watched = Watch{};
  bool pathBehind = false;
  fly(2400, [&] {
    watchStep();
    // On the path's mode while the runway is behind: the flaw.
    if (director.vertical == FlightDirector::Glidepath && flown.guide.thresholdNm < 0) pathBehind = true;
    return flown.guide.belowMinimums;
  });
  expect(!pathBehind, "the director flew the path with the runway behind");
  expect(watched.leastAglFt > 900 || flown.guide.belowMinimums,
         "came within %.0f ft of the ground before the minimums", watched.leastAglFt);
  expect(flown.guide.belowMinimums, "never reached the minimums");
  snap("minimums");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

// The first flight's case: climbing out of Boeing Field on runway heading with the director in HDG, 30 NM
// south of Paine's threshold and 4 NM east of its extended centreline, vectors to final chosen.
void paeVectorsHeadingAway() {
  RunwayEnd r = runway("KPAE", "16R");
  double lat, lon;
  offset(r.latitude, r.longitude, r.trueCourse, 30.5f * 1852, -4.2f * 1852, lat, lon);
  startAt("pae-vectors-away", lat, lon, 3000, 133);
  destination = r;
  traceEvery = 30;
  director.engage(directorInputs());
  director.selectHeading(directorInputs(), true);
  director.setAltitude(3000);
  director.selectAltitude(directorInputs(), false);
  pilot.task = Pilot::Director;
  fly(5);
  if (!beginApproach("KPAE", "ILS Z RWY 16R", "Vectors to final")) return;
  watched = Watch{};
  bool pathBehind = false;
  fly(2400, [&] {
    watchStep();
    if (director.vertical == FlightDirector::Glidepath && flown.guide.thresholdNm < 0) pathBehind = true;
    return flown.guide.belowMinimums;
  });
  expect(!pathBehind, "the director flew the path with the runway behind");
  expect(watched.leastAglFt > 900 || flown.guide.belowMinimums,
         "came within %.0f ft of the ground before the minimums", watched.leastAglFt);
  expect(flown.guide.belowMinimums, "never reached the minimums");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

// ---- Flown to the runway -------------------------------------------------------------------------
// Starts 8 NM outside the first fix of the way in chosen, headed for it, 500 ft above its altitude (or
// `startFt`), and flies the approach on the director to the minimums, then lands by eye. What a correct panel
// does: no warning or caution on a stable approach, the calls once each, no missed approach called on the
// way to the runway, and once on the ground the approach over and the director's bars gone.
struct ArrivalRun {
  const char* name;
  const char* airport;
  const char* approach;
  const char* join;
  const char* runwayEnd;
  float startFt = NAN;
  bool land = true;
  bool fullPack = false;  // Only in the full approach pack (Flights' third argument): skipped without it.
};
// After the approach to the minimums: a go-around, with the Go around key (`key`) or flown by hand without
// it, level at the minimums past the missed approach point and then a climb. The missed approach is called
// once, the director climbs to its altitude at the climb speed on its course, and it is flown out to the
// hold.
void goAroundAndFlyMissed(bool key) {
  if (key) {
    act(OpenApproach, 0);
    paint();
    // Go around, at the foot of the brief's rail while the approach is flown: wherever the page has it.
    bool pressed = false;
    for (int i = int(targetCount) - 1; i >= 0 && !pressed; i--)
      if (targets[i].action == ApproachGoAround) {
        tap(targets[i].x + targets[i].w / 2, targets[i].y + targets[i].h / 2);
        pressed = true;
      }
    expect(pressed, "no Go around key on the approach page");
    expect(page == Instrument, "the Go around key left the approach page up");
  } else {
    // By hand: level until past the missed approach point, then the climb, with no key.
    pilot.task = Pilot::Hand;
    pilot.heading = shownHeading();
    pilot.altitudeFt = shownAlt();
    pilot.speedKt = aircraft.approachKt + 5;
    fly(120, [] { return flown.guide.pastMissedPoint; });
    expect(flown.guide.pastMissedPoint && !flown.guide.missed,
           "the missed approach began before the pilot climbed");
    fly(8);
    expect(!flown.guide.missed, "the missed approach began with the aircraft level past the point");
    pilot.pitchForSpeed = true;
    pilot.throttle = 1;
    pilot.speedKt = aircraft.vyKt;
    fly(60, [] { return flown.guide.missed; });
    expect(flown.guide.missed,
           "a climb away past the missed approach point did not begin the missed approach");
    pilot.task = Pilot::Director;
    pilot.pitchForSpeed = false;
    pilot.throttle = NAN;
    pilot.speedKt = 100;
  }
  fly(2);
  expect(flown.guide.missed && everSaid("MISSED APPROACH"), "no MISSED APPROACH");
  expect(director.on && director.vertical == FlightDirector::LevelChange &&
             director.selectedAltitude == int(lroundf(flown.missedAltitudeFt)),
         "the director is not climbing to the missed approach's %.0f ft (%s, %d)", flown.missedAltitudeFt,
         director.verticalName(), director.selectedAltitude);
  fly(5);
  snap("missed");
  fly(1200, [] { return flown.guide.holding; });
  expect(flown.guide.holding, "never reached the missed approach's hold");
  expect(fabsf(shownAlt() - flown.missedAltitudeFt) < 200,
         "at %.0f ft in the hold, not the missed approach's %.0f", shownAlt(), flown.missedAltitudeFt);
  fly(240);
  snap("hold");
  // Proves ALR-099.
  expect(speaker.count("MISSED APPROACH") == 1, "MISSED APPROACH said %d times",
         speaker.count("MISSED APPROACH"));
  for (auto& e : events)
    if (e.kind == "ALERT" &&
        (e.what.find("(warning)") != std::string::npos || e.what.find("(caution)") != std::string::npos))
      expect(false, "the go-around raised %s at %.0f s", e.what.c_str(), e.s);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
bool flyArrival(const ArrivalRun& a);
void paeGoAroundKey() {
  if (!flyArrival({"pae-go-around", "KPAE", "ILS Z RWY 16R", "Vectors to final", "16R", NAN, false})) return;
  goAroundAndFlyMissed(true);
  // The approach's three calls, each as its row of the alerts' table gives it: the level, how often it is said,
  // and its line.
  // Proves ALR-095.
  expect(shownAs("APPROACHING MINIMUMS", "advisory") && speaker.count("APPROACHING MINIMUMS") == 1,
         "APPROACHING MINIMUMS not an advisory said once: said %d times, %s",
         int(speaker.count("APPROACHING MINIMUMS")), alertsShown().c_str());
  // Proves ALR-096.
  expect(lineUnder("APPROACHING MINIMUMS", "# ft above DA #"),
         "APPROACHING MINIMUMS' line never gave the height above the decision altitude");
  // Proves ALR-098.
  expect(lineUnder("MINIMUMS", "DA #"), "MINIMUMS' line never gave the decision altitude");
  // Proves ALR-099.
  expect(shownAs("MISSED APPROACH", "advisory"), "MISSED APPROACH not an advisory: %s", alertsShown().c_str());
  // Proves ALR-100.
  expect(lineUnder("MISSED APPROACH", "Climb to #"), "MISSED APPROACH's line never gave the altitude to climb to");
}
void paeGoAroundByHand() {
  if (flyArrival({"pae-go-around-hand", "KPAE", "ILS Z RWY 16R", "Vectors to final", "16R", NAN, false}))
    goAroundAndFlyMissed(false);
}
float firstFixStart(const approach::Procedure& p, unsigned first, double& lat, double& lon,
                    float& trueHeading) {
  const approach::Step* s = nullptr;
  for (unsigned i = first; i < p.count && !s; i++)
    if (isfinite(p.steps[i].x)) s = &p.steps[i];
  float course = s && isfinite(s->course) ? s->course : p.finalCourse;
  float x = s->x - 8 * approach::sinDeg(course), y = s->y - 8 * approach::cosDeg(course);
  p.toEarth(x, y, lat, lon);
  trueHeading = course;
  return approach::floorOf(*s);
}
bool flyArrival(const ArrivalRun& a) {
  // Where to start: built once to read its first fix, then flown for real from there.
  int k = arrivalApproach(a.airport, a.approach);
  if (k < 0 && a.fullPack) {
    printf("%-14s skipped: %s at %s is only in the full pack\n", a.name, a.approach, a.airport);
    return false;
  }
  expect(k >= 0, "no %s at %s", a.approach, a.airport);
  if (k < 0) return false;
  int c = arrivalJoin(k, a.join);
  if (c < 0) return false;
  approach::Procedure probe;
  int transitions = browsed.approaches[k].transitionCount;
  approach::buildCoded(probe, browsed, unsigned(k), c < transitions ? c : -1, airportVariation(browsed));
  double lat, lon;
  float heading,
      floorFt = firstFixStart(probe, c > transitions ? unsigned(probe.finalFix) : 0, lat, lon, heading);
  float startFt = isfinite(a.startFt) ? a.startFt : (isfinite(floorFt) ? floorFt : 3000) + 500;
  startAt(a.name, lat, lon, startFt, heading);
  destination = runway(a.airport, a.runwayEnd);
  if (!beginApproach(a.airport, a.approach, a.join)) return false;
  dumpProcedure();
  watched = Watch{};
  fly(3600, [] {
    watchStep();
    return flown.guide.belowMinimums;
  });
  expect(flown.guide.belowMinimums, "never reached the minimums");
  snap("minimums");
  if (!a.land) return true;
  pilot.task = Pilot::Land;
  pilot.rwy = destination;
  bool flare = false;
  fly(240, [&] {
    if (!flare && truthAgl() < 40) {
      flare = true;
      fly(.6f);
      snap("flare");
    }
    return flight.wheels && flight.ias < 30;
  });
  snap("rollout");
  expect(!flight.crashed && flight.wheels, "did not land: %s", flight.crashed ? "crashed" : "flying");
  expect(!everSaid("MISSED APPROACH") && !flown.guide.missed,
         "the missed approach began on the way to the runway");
  expect(!flown.flyer.active, "the approach is still flown on the runway");
  expect(!director.on, "the director's bars are still up on the runway");
  // Proves ALR-031.
  for (auto& e : events)
    if (e.kind == "ALERT" &&
        (e.what.find("(warning)") != std::string::npos || e.what.find("(caution)") != std::string::npos))
      expect(false, "a stable approach raised %s at %.0f s", e.what.c_str(), e.s);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  return true;
}
void paeIlsFromCvv() {
  flyArrival({"pae-ils-cvv", "KPAE", "ILS Z RWY 16R", "From CVV", "16R"});
}
void paeIlsFromPae() {
  flyArrival({"pae-ils-pae", "KPAE", "ILS Z RWY 16R", "From PAE", "16R"});
}
void paeIlsWebve() {
  flyArrival({"pae-ils-webve", "KPAE", "ILS Z RWY 16R", "Direct WEBVE", "16R"});
}
void paeIlsVectors() {
  flyArrival({"pae-ils-vectors", "KPAE", "ILS Z RWY 16R", "Vectors to final", "16R"});
}
// RNAV: the GPS approach to Paine's 34L from Seattle's VOR, a transition that turns onto the final; Boeing
// Field's 14R straight in from its initial fix.
void paeRnav34() {
  flyArrival({"pae-rnav-34l", "KPAE", "RNAV (GPS) RWY 34L", "From SEA", "34L"});
}
void bfiRnav14() {
  flyArrival({"bfi-rnav-14r", "KBFI", "RNAV (GPS) Y RWY 14R", "Direct LEMNN", "14R"});
}
// In the mountains, with the full pack: Eagle's 25 down the Eagle River's valley, to a landing; Hailey's 31
// down the Wood River's, to its high minimums and the missed approach back up the valley. Terrain close on
// both sides the whole way: neither may raise a TERRAIN caution. (The model pilot's flare cannot hold
// Hailey's runway, which rises under it.)
void ksunRnav31() {
  if (flyArrival({"ksun-rnav-31", "KSUN", "RNAV (GPS) Y RWY 31", "Direct JUNOL", "31", NAN, false, true}))
    goAroundAndFlyMissed(true);
}
void kegeRnav25() {
  flyArrival({"kege-rnav-25", "KEGE", "RNAV (GPS) Y RWY 25", "Direct HADIE", "25", NAN, true, true});
}
// Juneau's final lies off the runway's line, its visual segment flown along the channel, which the model
// pilot cannot: to the minimums, and the missed approach up the mountains from there.
void pajnRnav8() {
  if (flyArrival({"pajn-rnav-8", "PAJN", "RNAV (GPS) Z RWY 08", "From SSR", "08", NAN, false, true}))
    goAroundAndFlyMissed(true);
}

// ---- Unstable finals ------------------------------------------------------------------------------
// On the final of the ILS Z 16R at Paine, `nm` from the threshold, `aboveFt` above the path (negative:
// below), at `knots`, the director on and the approach flown from there (vectors to final).
bool startOnFinal(const char* flightName, float nm, float aboveFt, float knots) {
  int k = arrivalApproach("KPAE", "ILS Z RWY 16R");
  if (k < 0) return false;
  approach::Procedure p;
  approach::buildCoded(p, browsed, unsigned(k), -1, airportVariation(browsed));
  double lat, lon;
  float back = nm + .47f;  // What the start's settling flies.
  p.toEarth(p.tx - back * approach::sinDeg(p.finalCourse), p.ty - back * approach::cosDeg(p.finalCourse), lat,
            lon);
  float pathFt = p.thresholdCrossFt + nm * approach::feetPerNm * tanf(p.pathAngle * .0174533f);
  startAt(flightName, lat, lon, pathFt + aboveFt, p.finalCourse);
  destination = runway("KPAE", "16R");
  flight.forward = knots * flight.knot;
  pilot.speedKt = knots;
  if (!beginApproach("KPAE", "ILS Z RWY 16R", "Vectors to final")) return false;
  pilot.speedKt = knots;
  return true;
}
// 5 NM out and 700 ft high at 110 kt: the director must bring the aircraft down to the path and join it
// from above well before the minimums, and say nothing alarming on the way.
void paeHighAndFast() {
  if (!startOnFinal("pae-high-fast", 6, 700, 110)) return;
  traceEvery = 15;
  float joinedNm = NAN;
  fly(900, [&] {
    if (!isfinite(joinedNm) && director.vertical == FlightDirector::Glidepath)
      joinedNm = flown.guide.thresholdNm;
    if (flown.guide.thresholdNm < 4) pilot.speedKt = aircraft.approachKt + 5;
    return flown.guide.belowMinimums;
  });
  snap("minimums");
  expect(isfinite(joinedNm) && joinedNm > 2, "the path was joined at %.1f NM: too late to be stable",
         joinedNm);
  printf("%-14s joined the path at %.1f NM; alerts: %s\n", name.c_str(), joinedNm, alertsShown().c_str());
}
// The figure in GLIDEPATH's line, read every frame the banner is up: how many times it moved, and the first
// thing wrong with it, if anything. A steady figure is a whole 10 ft, never more than three quarters of that
// from the height below the path, and moves only once that height is three quarters of it from the one shown.
struct PathFigure {
  long was = -1;
  int moves = 0;
  std::string wrong;
} pathFigure;
void watchPathFigure() {
  const char* line = alerts.text && !strcmp(alerts.text, "GLIDEPATH") ? alertDetailNow() : nullptr;
  PathFigure& f = pathFigure;
  if (!line || !f.wrong.empty()) return;
  long figure = 0;
  for (const char* c = line; isdigit((unsigned char)*c) || *c == ','; c++)
    if (*c != ',') figure = figure * 10 + (*c - '0');
  float below = approachPathFt() - shown.altFt;
  bool moved = f.was >= 0 && figure != f.was;
  if (figure % 10 || fabsf(below - figure) > 7.51f)
    f.wrong = fmt("it read %ld ft with the aircraft %.1f ft below the path", figure, below);
  else if (moved && fabsf(below - f.was) <= 7.5f)
    f.wrong = fmt("it moved from %ld to %ld ft with the aircraft %.1f ft below the path", f.was, figure, below);
  f.moves += moved;
  f.was = figure;
}
// Low and slow: 3 NM out, 250 ft below the path, still going down at the path's rate by hand. GLIDEPATH with
// its line, then, levelled until the path comes down to it, gone; the director joins from below.
void paeLowAndSlow() {
  if (!startOnFinal("pae-low-slow", 3, -260, 80)) return;
  traceEvery = 2;
  pathFigure = PathFigure{};
  eachFrame = watchPathFigure;
  // Going down at the path's rate by hand: the pilot has not seen the needle.
  pilot.task = Pilot::Stunt;
  pilot.heading = shownHeading();
  pilot.stunt = [](float dt) {
    bankForHeading(dt);
    pitchForRate(-430, dt);
    throttleFor(78, dt);
  };
  float said = NAN;
  fly(40, [&] {
    if (!isfinite(said) && alerts.text && !strcmp(alerts.text, "GLIDEPATH")) said = now_s();
    return isfinite(said) && now_s() > said + 1;
  });
  expect(isfinite(said), "no GLIDEPATH 250 ft below the path at 3 NM");
  fly(.3f);
  snap("glidepath");
  // Seen: level off and let the path come down; the director takes it from below.
  pilot.task = Pilot::Director;
  pilot.speedKt = aircraft.approachKt + 5;
  fly(120, [] { return director.vertical == FlightDirector::Glidepath; });
  eachFrame = nullptr;
  // Proves ALR-023.
  // As the path comes down to the aircraft the line's figure steps with it, once for each 10 ft.
  expect(pathFigure.moves >= 3 && pathFigure.wrong.empty(), "GLIDEPATH's figure is not steady: %s (%d moves)",
         pathFigure.wrong.empty() ? "it hardly moved" : pathFigure.wrong.c_str(), pathFigure.moves);
  expect(!(alerts.text && !strcmp(alerts.text, "GLIDEPATH")), "GLIDEPATH still up on the path");
  expect(director.vertical == FlightDirector::Glidepath, "the director never joined the path from below");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
// Sinking hard on a short final: 2 NM out on the path, 1,500 fpm down. SINK RATE before the ground.
void paeSinkRate() {
  if (!startOnFinal("pae-sink-rate", 2.5f, 0, 85)) return;
  pilot.task = Pilot::Stunt;
  pilot.answersWarnings = false;
  pilot.stunt = [](float dt) {
    pitchForRate(-2000, dt);
    flight.throttle = .2f;
  };
  // SINK RATE outranks GLIDEPATH: it is the one shown, well before the ground.
  auto sinking = [] {
    return alerts.text && (!strcmp(alerts.text, "SINK RATE") || !strcmp(alerts.text, "PULL UP"));
  };
  fly(60, [&] { return sinking() || truthAgl() < 150; });
  expect(sinking() && truthAgl() > 300, "no SINK RATE descending at 2,000 fpm above 300 ft (%s at %.0f ft)",
         alerts.text ? alerts.text : "none", truthAgl());
  fly(.4f);
  snap("sink");
  // Proves ALR-051.
  expect(lineUnder("SINK RATE", "# fpm down " DOT " # ft above ground"),
         "SINK RATE's line never gave the sink and the height above the ground");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

// ---- The altimeter mis-set ----------------------------------------------------------------------
// The ILS with 30.31 dialled on a 29.92 day: the altimeter reads about 370 ft high, so the path flown by it
// is that much under the real one. CHECK ALTIMETER with GPS's setting, before the final fix; the pilot taps
// it and takes the setting, and the altimeter then reads true and the approach is flown to the runway.
void paeAltimeterMisSet() {
  startAt("pae-altimeter", 48.10, -122.27, 3000, 179);
  baroSetting = draftBaro = 3031;
  baroOffsetFt = altitudeOffset(baroSetting);
  note("PILOT", "sets 30.31");
  destination = runway("KPAE", "16R");
  if (!beginApproach("KPAE", "ILS Z RWY 16R", "Vectors to final")) return;
  float advisedAt = NAN;
  fly(600, [&] {
    if (!isfinite(advisedAt) && alerts.text && !strcmp(alerts.text, "CHECK ALTIMETER")) advisedAt = now_s();
    return isfinite(advisedAt) && now_s() > advisedAt + 4;
  });
  // Its limit allows 15% of the height for the cold (GpsAltitudeCheck), so 360 ft shows below about 2,400 ft
  // over the field: on the final, but well before the 1,000 ft gate where the approach must be stable.
  expect(isfinite(advisedAt) && truthAgl() > 1000, "no CHECK ALTIMETER above 1,000 ft (%s)",
         isfinite(advisedAt) ? "late" : "none");
  if (!isfinite(advisedAt)) return;
  snap("check-altimeter");
  float errorBefore = shownAlt() - flight.altitude / flight.foot;
  // The banner opens the altimeter card; GPS's setting, then Set.
  act(OpenBaro, 0);
  paint();
  snap("baro-card");
  act(BaroUseGps, 0);
  act(BaroSet, 0);
  note("PILOT", fmt("sets %d.%02d", baroSetting / 100, baroSetting % 100));
  fly(30);
  float errorAfter = shownAlt() - flight.altitude / flight.foot;
  expect(fabsf(errorAfter) < 60, "the altimeter reads %.0f ft off after GPS's setting (%.0f before)",
         errorAfter, errorBefore);
  expect(!(alerts.text && !strcmp(alerts.text, "CHECK ALTIMETER")),
         "CHECK ALTIMETER still up after the setting");
  fly(900, [] { return flown.guide.belowMinimums; });
  pilot.task = Pilot::Land;
  pilot.rwy = destination;
  fly(240, [] { return flight.wheels && flight.ias < 30; });
  expect(flight.wheels && !flight.crashed, "did not land");
  printf("%-14s read %.0f ft high, then %.0f; alerts: %s\n", name.c_str(), errorBefore, errorAfter,
         alertsShown().c_str());
}

// ---- Visual arrivals ------------------------------------------------------------------------------
// Down a line to a runway by eye, from `nm` out on its centre line, the director off. A correct panel stays
// quiet: no terrain caution on a normal approach, and the 500 call over the runway.
void visualArrival(const char* flightName, const char* airportIdent, const char* end, float nm,
                   float pathDeg = 3) {
  RunwayEnd r = runway(airportIdent, end);
  if (!isfinite(r.latitude)) return;
  double lat, lon;
  float back = nm + .47f;
  offset(r.latitude, r.longitude, r.trueCourse + 180, back * 1852, 0, lat, lon);
  startAt(flightName, lat, lon, r.elevationFt + 50 + nm * 6076 * tanf(pathDeg * .0174533f), r.trueCourse);
  destination = r;
  pilot.task = Pilot::Land;
  pilot.rwy = r;
  pilot.pathDeg = pathDeg;
  pilot.flareFt = 18 * pathDeg / 3;  // A steeper line, an earlier flare.
  // Set up for it: at the approach speed and already coming down the line.
  // The approach speed is indicated: at Hailey's 7,500 ft the air is thinner, and as a true airspeed it
  // read 66 kt, under AIRSPEED LOW, which arms once airborne.
  flight.forward = aircraft.approachKt * flight.knot / sqrtf(flight.density() / flight.seaLevel);
  flight.vertical = -flight.forward * tanf(pathDeg * .0174533f);
  flight.pitch = -pathDeg + 2;
  flight.throttle = .15f;
  pilot.answersWarnings = false;  // A visual approach flown as planned, to see what the panel says.
  bool flare = false;
  fly(600, [&] {
    if (!flare && truthAgl() < 40) {
      flare = true;
      fly(.6f);
      snap("flare");
    }
    return flight.wheels && flight.ias < 30;
  });
  snap("rollout");
  expect(flight.wheels && !flight.crashed, "did not land");
  expect(everSaid("500 FT"), "no 500 call");
  for (auto& e : events)
    if (e.kind == "ALERT" &&
        (e.what.find("(warning)") != std::string::npos || e.what.find("(caution)") != std::string::npos))
      expect(false, "a normal visual approach raised %s at %.0f s, %.0f ft over the ground", e.what.c_str(),
             e.s, e.aglFt);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
void harveyVisual() {
  visualArrival("s43-visual", "S43", "15L", 5);
}
// Aspen's runway 15 lies at the head of a valley whose floor rises toward it: a 3 degree line passes 140 ft
// over the ground 5 NM out, where the panel's TERRAIN is right. The published approaches descend at 6 degrees
// and more; this visual at 5.
void aspenVisual() {
  visualArrival("kase-visual", "KASE", "15", 7, 5);
}
void haileyVisual() {
  visualArrival("ksun-visual", "KSUN", "31", 7);
}

// ---- Touch-and-go ---------------------------------------------------------------------------------
// The ILS to Paine, a landing, and full power on the runway: the approach is over with the landing, and the
// climb-out is a departure, with no missed approach called and Mode 3 armed.
void paeTouchAndGo() {
  if (!flyArrival({"pae-touch-go", "KPAE", "ILS Z RWY 16R", "Vectors to final", "16R", NAN, false})) return;
  pilot.task = Pilot::Land;
  pilot.rwy = destination;
  fly(240, [] { return flight.wheels; });
  fly(3);
  expect(!flown.flyer.active && !director.on, "the approach or the director is still on after the landing");
  pilot.task = Pilot::Takeoff;
  pilot.heading = north.shown(pilot.rwy.trueCourse);
  fly(120, [] { return truthAgl() > 800; });
  expect(!flight.wheels && truthAgl() > 700, "never climbed away");
  expect(!everSaid("MISSED APPROACH"), "MISSED APPROACH called on a touch-and-go");
  expect(terrainLook.looking && terrainLook.phase == clearance::Takeoff,
         "the climb-out is not a departure (%s)", clearance::phaseName(clearance::Phase(terrainLook.phase)));
  snap("climb-out");
  for (auto& e : events)
    if (e.kind == "ALERT" &&
        (e.what.find("(warning)") != std::string::npos || e.what.find("(caution)") != std::string::npos))
      expect(false, "the touch-and-go raised %s at %.0f s", e.what.c_str(), e.s);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

template <class Add>
void arrivalFlights(Add add) {
  add("ksun-rnav-31", ksunRnav31);
  add("kege-rnav-25", kegeRnav25);
  add("pajn-rnav-8", pajnRnav8);
  add("pae-rnav-34l", paeRnav34);
  add("bfi-rnav-14r", bfiRnav14);
  add("pae-altimeter", paeAltimeterMisSet);
  add("s43-visual", harveyVisual);
  add("kase-visual", aspenVisual);
  add("ksun-visual", haileyVisual);
  add("pae-touch-go", paeTouchAndGo);
  add("pae-high-fast", paeHighAndFast);
  add("pae-low-slow", paeLowAndSlow);
  add("pae-sink-rate", paeSinkRate);
  add("pae-ils-webve", paeIlsWebve);
  add("pae-ils-cvv", paeIlsFromCvv);
  add("pae-ils-pae", paeIlsFromPae);
  add("pae-ils-vectors", paeIlsVectors);
  add("pae-go-around", paeGoAroundKey);
  add("pae-go-around-hand", paeGoAroundByHand);
  add("pae-vectors-south", paeVectorsFromSouth);
  add("pae-vectors-away", paeVectorsHeadingAway);
}
