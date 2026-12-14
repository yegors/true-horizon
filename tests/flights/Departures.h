// Departures: flown by tests/Flights.cpp.

// The approach called `approachName` at an airport in the pack, browsed; -1 if it is not there.
int findApproach(const char* airportIdent, const char* wanted) {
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

// Boeing Field 14R to Paine 16R: the take-off, the climb on the flight director, direct to Paine, its ILS
// from the fix the pilot picks, the minimums, and the landing by eye.
void bfiToPae() {
  startOnRunway("bfi-pae", "KBFI", "14R");
  destination = runway("KPAE", "16R");
  traceEvery = 20;
  snap("lined-up");
  pilot.task = Pilot::Takeoff;
  pilot.heading = north.shown(pilot.rwy.trueCourse);
  fly(90, [] { return truthAgl() > 400; });
  expect(!flight.wheels && truthAgl() > 300, "never left the runway: %.0f ft, %.0f kt", truthAgl(),
         flight.ias);
  snap("climb-out");
  // 400 ft: the director on, runway heading and 3,000 ft.
  director.engage(directorInputs());
  director.selectHeading(directorInputs(), true);
  director.setAltitude(3000);
  director.selectAltitude(directorInputs(), false);
  pilot.task = Pilot::Director;
  fly(60);
  // Direct to Paine.
  flyDirect(airportWaypoint(unsigned(airport("KPAE"))), -1);
  fly(.5f);  // The pilot taps the lateral card once the leg is drawn.
  expect(director.selectNav(directorInputs()), "NAV would not select on the direct-to");
  fly(240, [] { return leg.active && guideAlong(leg, shown.latitude, shown.longitude).nm < 14; });
  snap("enroute");
  int k = findApproach("KPAE", "ILS Z RWY 16R");
  expect(k >= 0, "no ILS Z RWY 16R at KPAE");
  if (k < 0) return;
  int choices = joinChoices(browsed.approaches[k]), pick = 0;
  for (int c = 0; c < choices; c++) {
    printf("  join %d: %s\n", c, joinName(browsed, browsed.approaches[k], c));
    if (!strcmp(joinName(browsed, browsed.approaches[k], c), "Vectors to final")) pick = c;
  }
  expect(flyApproach(unsigned(k), pick), "the approach would not start");
  pilot.task = Pilot::Director;
  fly(1500, [] { return flown.guide.belowMinimums; });  // Vectors from the south join 4 NM outside the fix.
  snap("minimums");
  pilot.task = Pilot::Land;
  pilot.rwy = runway("KPAE", "16R");
  fly(240, [] { return flight.wheels && flight.ias < 20; });
  snap("rollout");
  expect(!flight.crashed && flight.wheels, "did not land: %s", flight.crashed ? "crashed" : "flying");
  printf("%-22s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

// ---- Departures by hand -------------------------------------------------------------------------
float vyOffsetKt = 0;  // The climb flown this far off VY: a pilot holds it within a knot or two.
// Off the runway at full power, rotated at VR and climbed at VY on the runway's heading; from 400 ft the
// pilot turns to `heading` (magnetic; NAN keeps the runway's) and climbs on to `levelFt`, where the speed is
// let build to cruise. Stops at `seconds` or when `until` says.
void takeOff(float heading, float levelFt) {
  pilot.task = Pilot::Takeoff;
  pilot.heading = north.shown(pilot.rwy.trueCourse);
  fly(120, [] { return truthAgl() > 400; });
  expect(!flight.wheels && truthAgl() > 300, "never left the runway: %.0f ft, %.0f kt", truthAgl(),
         flight.ias);
  pilot.task = Pilot::Hand;
  pilot.pitchForSpeed = true;
  pilot.speedKt = aircraft.vyKt + vyOffsetKt;
  pilot.throttle = 1;
  if (isfinite(heading)) pilot.heading = heading;
  pilot.altitudeFt = levelFt;
}
// Hand climb at VY to 700 ft over the field, where the take-off flaps come up and the climb goes on at the
// cruise climb speed, until `levelFt`; then level at cruise.
void climbTo(float levelFt, float seconds) {
  float fieldFt = pilot.rwy.elevationFt, startS = now_s();
  fly(seconds, [levelFt, fieldFt] { return shownAlt() > levelFt - 150 || shownAlt() > fieldFt + 700; });
  if (shownAlt() < levelFt - 150) {
    note("PILOT", "flaps up, cruise climb");
    pilot.speedKt = aircraft.climbKt;
    fly(seconds - (now_s() - startS), [levelFt] { return shownAlt() > levelFt - 150; });
  }
  pilot.pitchForSpeed = false;
  pilot.throttle = NAN;
  pilot.speedKt = 110;
  pilot.altitudeFt = levelFt;
  pilot.throttleCmd = 1;
}
// The phases the look-ahead gave, each change counted, and what it was on the roll and through 1,000 ft.
int phaseChanges() {
  int n = 0;
  for (auto& e : events) n += e.kind == "PHASE";
  return n;
}
std::string phaseAt(float s) {
  std::string p = "not looking";
  for (auto& e : events)
    if (e.kind == "PHASE" && e.s <= s) p = e.what;
  return p;
}
// Alerts other than the ones a departure may expect (none).
int alertCount(const char* except = nullptr) {
  int n = 0;
  for (auto& e : events)
    if (e.kind == "ALERT" && e.what != "-" && (!except || e.what.rfind(except, 0) != 0)) n++;
  return n;
}

// ---- What an alert showed, read back from the events -------------------------------------------
// `text` is `words` and no more. A '#' in `words` stands for a figure: digits, with a comma or a point
// inside it.
bool reads(const std::string& text, const char* words) {
  size_t i = 0;
  auto digit = [&](size_t k) { return k < text.size() && isdigit((unsigned char)text[k]); };
  for (const char* w = words; *w; w++) {
    if (*w != '#') {
      if (i >= text.size() || text[i++] != *w) return false;
      continue;
    }
    size_t from = i;
    while (digit(i) || (i > from && i < text.size() && (text[i] == ',' || text[i] == '.') && digit(i + 1))) i++;
    if (i == from) return false;
  }
  return i == text.size();
}
// The line under `alert`'s banner, at the first time it read `words` (as reads() takes them) while the
// banner was up; nullptr if it never did.
const Event* lineUnder(const char* alert, const char* words) {
  std::string banner = std::string(alert) + " (";
  bool up = false;
  for (auto& e : events) {
    if (e.kind == "ALERT") up = e.what.rfind(banner, 0) == 0;
    if (up && e.kind == "DETAIL" && reads(e.what, words)) return &e;
  }
  return nullptr;
}
// `alert` was shown, and at no time it was up was anything written under its banner: a warning's way.
bool noLineUnder(const char* alert) {
  std::string banner = std::string(alert) + " (", line = "-";
  bool was = false, up = false;
  for (size_t i = 0; i < events.size(); i++) {
    const Event& e = events[i];
    if (e.kind == "DETAIL") line = e.what;
    if (e.kind == "DETAIL" && up && line != "-") return false;
    if (e.kind != "ALERT") continue;
    up = e.what.rfind(banner, 0) == 0;
    if (!up) continue;
    was = true;
    // The line is noted right after the banner, in the same frame, when its words change.
    if (i + 1 < events.size() && events[i + 1].kind == "DETAIL") line = events[++i].what;
    if (line != "-") return false;
  }
  return was;
}
// `alert` was shown, and every time at this level: "warning", "caution" or "advisory".
bool shownAs(const char* alert, const char* level) {
  std::string banner = std::string(alert) + " (";
  int times = 0;
  for (auto& e : events) {
    if (e.kind != "ALERT" || e.what.rfind(banner, 0) != 0) continue;
    if (e.what != banner + level + ")") return false;
    times++;
  }
  return times > 0;
}
// The seconds `alert`'s banner was on screen, all its times together.
float secondsShown(const char* alert) {
  std::string banner = std::string(alert) + " (";
  float total = 0, since = NAN;
  for (auto& e : events) {
    if (e.kind != "ALERT") continue;
    if (isfinite(since)) total += e.s - since;
    since = e.what.rfind(banner, 0) == 0 ? e.s : NAN;
  }
  return isfinite(since) ? total + now_s() - since : total;
}

// A clean departure from Boeing Field 14R over the flat Duwamish: off at VR, VY to 2,500 ft, no alert at all,
// and the look-ahead in its take-off phase from the roll on (to 1,000 ft above the runway or 5 NM out).
void depBfiClean() {
  startOnRunway("dep-bfi", "KBFI", "14R");
  snap("lined-up");
  expect(terrain::runwaysShown > 0, "lined up on 14R, no runway drawn");
  takeOff(NAN, 2500);
  climbTo(2500, 400);
  fly(60);
  snap("level");
  float lifted = firstAt("WHEELS", "lift-off");
  for (auto& e : events)
    if (e.kind == "PHASE" && e.s <= lifted + 1)
      expect(e.what == "take-off" || e.what == "not looking", "the roll is in the %s phase at %.0f kt",
             e.what.c_str(), e.iasKt);
  for (auto& e : events)
    if (e.kind == "PHASE" && e.s > lifted && e.aglFt < 800)  // It ends 1,000 ft above the runway, over higher ground.
      expect(e.what == "take-off", "%s at %.0f ft over the ground in the climb-out", e.what.c_str(),
             e.aglFt);
  expect(alertCount() == 0, "alerts in a clean departure: %s", alertsShown().c_str());
  int ag = 0;
  for (auto& e : events) ag += e.kind == "AIR/GND";
  expect(ag == 2, "the air-ground state changed %d times", ag);
  printf("%-14s alerts: %s; %d phase changes\n", name.c_str(), alertsShown().c_str(), phaseChanges());
}
// Pitt Meadows 36, toward Golden Ears: a climb at VY on 020 into rising ground, climbing as it rises.
// The terrain is told in time and nothing else is said.
void depCypkGoldenEars() {
  startOnRunway("dep-cypk", "CYPK", "36");
  takeOff(20, 7000);
  climbTo(7000, 300);
  // Proves SNS-036.
  // The wind learned in the climb: the simulator's 10 kt from 250.
  expect(positionKeeper.windKnown() && fabsf(positionKeeper.windKt() - 10) < 2 &&
             fabsf(remainderf(positionKeeper.windFrom() - 250, 360)) < 10,
         "the wind is %.1f kt from %.0f", positionKeeper.windKt(), positionKeeper.windFrom());
  snap("climb");
  printf("%-14s alerts: %s; %d phase changes\n", name.c_str(), alertsShown().c_str(), phaseChanges());
  expect(!flight.crashed, "hit the ground");
}
// A mountain field at high density altitude: the climb is slow, the valley narrow.
void depMountain(const char* flightName, const char* field, const char* end, float heading, float levelFt) {
  startOnRunway(flightName, field, end);
  flight.isaDeviation = 20;  // A summer afternoon.
  takeOff(heading, levelFt);
  climbTo(levelFt, 420);
  snap("climb");
  printf("%-14s alerts: %s; %d phase changes\n", name.c_str(), alertsShown().c_str(), phaseChanges());
  expect(!flight.crashed, "hit the ground");
}
// The same clean departure with VY flown 2 kt slow, as a pilot holds it in light turbulence: still no alert.
void depBfiSlowVy() {
  vyOffsetKt = -2;
  startOnRunway("dep-bfi-vy", "KBFI", "14R");
  takeOff(NAN, 3000);
  climbTo(3000, 300);
  vyOffsetKt = 0;
  // Proves ALR-132.
  expect(alertCount() == 0, "alerts in a VY climb 2 kt slow: %s", alertsShown().c_str());
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
void depLeadville() {
  depMountain("dep-klxv", "KLXV", "34", NAN, 12500);
}
void depAspen() {
  depMountain("dep-kase", "KASE", "33", NAN, 10500);
}
void depTruckee() {
  depMountain("dep-ktrk", "KTRK", "29", NAN, 9500);
}
void depGolden() {
  depMountain("dep-cyge", "CYGE", "32", NAN, 6500);
}

// Mode 3: at 400 ft the pilot lets the power come back and the nose drop, and loses 150 ft. DON'T SINK.
void depMode3() {
  startOnRunway("dep-mode3", "KBFI", "14R");
  takeOff(NAN, 3000);
  fly(30, [] { return truthAgl() > 600; });
  pilot.pitchForSpeed = false;
  pilot.throttle = .15f;
  pilot.altitudeFt = shownAlt() - 400;
  pilot.rateFpm = 600;
  fly(40, [] { return alerts.text && !strcmp(alerts.text, "DON'T SINK"); });
  fly(2);
  snap("dont-sink");
  expect(everAlert("DON'T SINK"), "no DON'T SINK: %s", alertsShown().c_str());
  // Proves ALR-053.
  expect(lineUnder("DON'T SINK", "# ft lost in the climb-out"), "DON'T SINK's line never gave the height lost");
  pilot.throttle = 1;
  pilot.pitchForSpeed = true;
  climbTo(3000, 30);
  // The power off with the nose held up for a rate, the speed decays 2 kt a second to 70 kt, 4 kt over the
  // flaps up stall: AIRSPEED LOW, judged 1.5 s on, may come first; and again in the pull out of the sink,
  // 1.45 g at 78 kt, where the flaps up stall speed for the load is 79 (the take-off flap the panel does
  // not know is what keeps the wing flying). Nothing else may.
  expect(alertCount("AIRSPEED LOW") == 1, "more than DON'T SINK: %s", alertsShown().c_str());
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
// The speed let go in the initial climb: at 300 ft the nose comes up and the speed decays toward the
// stall. AIRSPEED LOW comes before it, under 700 ft.
void depSlowClimb() {
  startOnRunway("dep-slow", "KBFI", "14R");
  takeOff(NAN, 3000);
  pilot.speedKt = aircraft.vyKt - 12;
  fly(60, [] { return alerts.text && !strcmp(alerts.text, "AIRSPEED LOW"); });
  fly(1);
  snap("airspeed-low");
  // Proves ALR-129.
  expect(everAlert("AIRSPEED LOW") && truthAgl() < 700, "no AIRSPEED LOW in the initial climb: %.0f ft, %s",
         truthAgl(), alertsShown().c_str());
  // Proves ALR-163.
  expect(alertCount() == 1, "more than AIRSPEED LOW: %s", alertsShown().c_str());
  // Proves ALR-056, ALR-165.
  // In the take-off climb the line gives the stall speed halfway between the profile's two.
  std::string flap = fmt("Take-off flap stall %ld kt", lroundf((aircraft.stallKt + aircraft.flapsStallKt) / 2));
  expect(lineUnder("AIRSPEED LOW", flap.c_str()), "AIRSPEED LOW's line never read \"%s\"", flap.c_str());
  pilot.speedKt = aircraft.vyKt;
  climbTo(3000, 200);
  // Proves ALR-015, ALR-166.
  // Up past the 10 s at which a caution is said again, and not said again: the speed was coming back.
  float upS = secondsShown("AIRSPEED LOW");
  expect(upS > 10 && speaker.count("AIRSPEED LOW") == 1,
         "AIRSPEED LOW up %.1f s with the speed coming back, and said %d times", upS,
         int(speaker.count("AIRSPEED LOW")));
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
// Engine failure at 500 ft: the power gone, the pilot lowers the nose to best glide and lands ahead.
void depEngineFailure() {
  startOnRunway("dep-engine", "KBFI", "14R");
  takeOff(NAN, 3000);
  fly(60, [] { return truthAgl() > 500; });
  note("PILOT", "engine fails");
  float failedAt = now_s();
  pilot.engineFailed = true;
  pilot.throttle = 0;
  pilot.pitchCmd = -2;  // The nose down at once, to the glide's attitude.
  pilot.speedKt = aircraft.glideKt;
  fly(4);
  snap("engine-out");
  fly(120, [] { return truthAgl() < 60 || flight.wheels; });
  snap("short-final");
  // The height lost is Mode 3's to tell, first. Gliding into ground off any runway, TERRAIN and PULL UP
  // follow: with no engine sensor or gear and flap positions, the panel cannot tell a forced landing.
  expect(everAlert("DON'T SINK"), "no DON'T SINK after the engine failed: %s", alertsShown().c_str());
  // Proves ALR-191.
  // TERRAIN begins the escape in its own frame, and its line is the way out from that frame: "Climb · full
  // power", as the panel, with no engine sensor, flies it. The phase and its clearance ("Take-off · 100 ft
  // clearance", ALR-047) are the line only with no escape flown (RenderScreens' lines): here they showed for a
  // frame at most, before the escape began, and no check should hang on that frame.
  {
    std::string banner = "TERRAIN (";
    const Event* first = nullptr;
    for (size_t i = 0; i + 1 < events.size() && !first; i++)
      if (events[i].kind == "ALERT" && events[i].what.rfind(banner, 0) == 0 && events[i + 1].kind == "DETAIL")
        first = &events[i + 1];
    expect(first && reads(first->what, "Climb " DOT " full power"), "TERRAIN's first line was \"%s\", not the climb",
           first ? first->what.c_str() : "-");
  }
  // Proves ALR-178.
  // Proves part of ALR-021.
  expect(noLineUnder("PULL UP"), "PULL UP, a warning, was not shown or had a line under it");
  // One descent, told once: DON'T SINK gives way to TERRAIN, then SINK RATE and PULL UP, and is not said again.
  expect(speaker.count("DON'T SINK") == 1, "DON'T SINK said %d times", int(speaker.count("DON'T SINK")));
  // The pitch-over from the VY climb costs a few knots for a second or two, where AIRSPEED LOW is right;
  // at best glide, from 5 s after the failure, nothing about the speed.
  expect(!everAlert("STALL"), "a stall at best glide: %s", alertsShown().c_str());
  for (auto& e : events)
    if (e.kind == "ALERT" && e.what.rfind("AIRSPEED LOW", 0) == 0 && e.s > failedAt + 5)
      expect(false, "AIRSPEED LOW at best glide, %.0f s after the failure", e.s - failedAt);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
// The altimeter set 0.30 inHg too high (300 ft) before take-off: the panel tells it on the ground.
void depWrongBaro() {
  startOnRunway("dep-baro", "KBFI", "14R");
  baroSetting = draftBaro = standardBaro + 30;
  baroOffsetFt = altitudeOffset(baroSetting);
  fly(30);
  snap("ground");
  bool onGround = everAlert("CHECK ALTIMETER");
  takeOff(NAN, 3000);
  climbTo(3000, 300);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  expect(everAlert("CHECK ALTIMETER"), "no CHECK ALTIMETER: %s", alertsShown().c_str());
  // Told standing on the runway, before the roll: the first time it showed, not some time in the flight.
  bool standing = false;
  for (auto& e : events)
    if (e.kind == "ALERT" && e.what.rfind("CHECK ALTIMETER", 0) == 0) {
      standing = e.aglFt < 1 && e.iasKt < 10 && e.s < firstAt("WHEELS", "lift-off");
      break;
    }
  expect(standing, "CHECK ALTIMETER first at %.1f s, not standing on the ground before the take-off",
         firstAt("ALERT", "CHECK ALTIMETER"));
  // Proves ALR-110.
  expect(shownAs("CHECK ALTIMETER", "advisory"), "CHECK ALTIMETER not an advisory: %s", alertsShown().c_str());
  // Proves SNS-159.
  expect(lineUnder("CHECK ALTIMETER", "Reads # ft high " DOT " GPS suggests #"),
         "CHECK ALTIMETER's line never gave how far the altimeter reads off and the setting GPS suggests");
  printf("%-14s CHECK ALTIMETER on the ground: %d, first at %.1f s\n", name.c_str(), onGround,
         firstAt("ALERT", "CHECK ALTIMETER"));
}

// A go-around with no approach flown: a visual approach to Boeing Field 14R, power at 50 ft over the
// runway, a climb on its heading, and then the height let go after 600 ft. The look-ahead flies the climb as
// a departure, and DON'T SINK guards it as after a take-off.
void depGoAround() {
  RunwayEnd r = runway("KBFI", "14R");
  double lat, lon;
  // 3.5 NM out, so 3 NM once settled (20 s at 100 kt), on a 3 degree path.
  offset(r.latitude, r.longitude, r.trueCourse, -3.5f * 1852, 0, lat, lon);
  startAirborne("dep-goaround", lat, lon, 960, r.trueCourse);
  destination = r;
  pilot.rwy = r;
  pilot.task = Pilot::Land;
  pilot.flareFt = 0;  // No flare: the go-around comes first.
  fly(200, [] { return truthAgl() < 50 && flight.vertical < 0; });
  note("PILOT", "goes around");
  pilot.task = Pilot::Hand;
  pilot.heading = north.shown(r.trueCourse);
  pilot.pitchForSpeed = true;
  pilot.speedKt = aircraft.vyKt;
  pilot.throttle = 1;
  pilot.pitchCmd = 8;
  fly(90, [] { return truthAgl() > 650; });
  snap("climb");
  pilot.pitchForSpeed = false;
  pilot.throttle = .15f;
  pilot.altitudeFt = shownAlt() - 400;
  pilot.rateFpm = 700;
  fly(40, [] { return alerts.text && !strcmp(alerts.text, "DON'T SINK"); });
  fly(2);
  snap("dont-sink");
  expect(everAlert("DON'T SINK"), "no DON'T SINK after the go-around: %s", alertsShown().c_str());
  expect(firstAt("PHASE", "take-off") > firstAt("PILOT", "goes around") - 5,
         "the go-around is not flown as a take-off");
  // No lift-off was seen in this flight, so the climb alone is a take-off only while it lasts. The go-around
  // is one until a take-off's would end: still in the sink after it, where DON'T SINK is the alert and the
  // en-route 700 ft says nothing.
  bool sinking = false;
  for (auto& e : events)
    if (e.kind == "ALERT" && e.what.rfind("DON'T SINK", 0) == 0) sinking = e.vsFpm < -300;
  expect(sinking && phaseAt(now_s()) == "take-off", "sinking after the go-around in the %s phase",
         phaseAt(now_s()).c_str());
  expect(!everAlert("TERRAIN") && !everAlert("PULL UP"), "TERRAIN or PULL UP in the sink after a go-around: %s",
         alertsShown().c_str());
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

template <class Add>
void departureFlights(Add add) {
  add("bfi-pae", bfiToPae);
  add("dep-bfi", depBfiClean);
  add("dep-bfi-vy", depBfiSlowVy);
  add("dep-cypk", depCypkGoldenEars);
  add("dep-klxv", depLeadville);
  add("dep-kase", depAspen);
  add("dep-ktrk", depTruckee);
  add("dep-cyge", depGolden);
  add("dep-mode3", depMode3);
  add("dep-slow", depSlowClimb);
  add("dep-engine", depEngineFailure);
  add("dep-baro", depWrongBaro);
  add("dep-goaround", depGoAround);
}
