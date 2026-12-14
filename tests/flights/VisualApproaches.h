// Visual approaches built from the runway (firmware/panel/VisualApproach.h): flown by tests/Flights.cpp. At
// Billy Bishop, whose instrument approaches the panel cannot place, and at Boeing Field, which the test pack
// has: straight in, joined from the downwind, flown low to see GLIDEPATH, and gone around. The CYTZ flights
// need the full approach pack (Flights' third argument) and say so when it is not there.

namespace visuals {

// The visual approach to `end` at `airport`, browsed; -1 (and a line saying why) when the pack has none.
int visualFor(const char* airportIdent, const char* end, const char* flightName) {
  char wanted[24];
  snprintf(wanted, sizeof(wanted), "VISUAL RWY %s", end);
  int k = arrivalApproach(airportIdent, wanted);
  if (k < 0) printf("%-14s skipped: %s is not in this approach pack\n", flightName, airportIdent);
  return k;
}
// The path the visual flies, and its brief's note.
void describeVisual(int k) {
  const approachpack::Approach& p = browsed.approaches[k];
  printf("  %s: path %.2f deg, TCH %u ft, course %.0f M; %s\n", browsed.text(p.name), p.pathAngle100 / 100.f,
         p.tchFt, p.finalCourse10 / 10.f, browsed.text(p.notes));
}
// Follow the director down the visual's path until `handOverFt` over the runway, then land by eye on its
// angle. Checks the landing, the calls and that nothing louder than an advisory was raised.
void downAndLand(float handOverFt) {
  float angle = flown.flyer.procedure.pathAngle;
  fly(1800, [&] { return flown.guide.onFinal && flown.guide.thresholdNm < 3 && truthAgl() < handOverFt; });
  snap("final");
  pilot.task = Pilot::Land;
  pilot.rwy = destination;
  pilot.pathDeg = angle;
  pilot.flareFt = 18 * angle / 3;
  bool flare = false;
  fly(300, [&] {
    if (!flare && truthAgl() < 40) {
      flare = true;
      fly(.6f);
      snap("flare");
    }
    return flight.wheels && flight.ias < 30;
  });
  snap("rollout");
  expect(flight.wheels && !flight.crashed, "did not land: %s", flight.crashed ? "crashed" : "flying");
  expect(everSaid("500 FT"), "no 500 call");
  expect(!everSaid("APPROACHING MINIMUMS") && !everSaid("MINIMUMS"),
         "a visual approach called minimums it has not got");
  expect(!flown.flyer.active, "the approach is still flown on the runway");
  for (auto& e : events)
    if (e.kind == "ALERT" &&
        (e.what.find("(warning)") != std::string::npos || e.what.find("(caution)") != std::string::npos))
      expect(false, "a visual approach raised %s at %.0f s, %.0f ft over the ground", e.what.c_str(), e.s,
             e.aglFt);
}
// Straight in from `nm` out on the runway's line, at the circuit's height.
bool straightIn(const char* flightName, const char* airportIdent, const char* end, float nm) {
  RunwayEnd r = runway(airportIdent, end);
  if (!isfinite(r.latitude)) return false;
  int k = visualFor(airportIdent, end, flightName);
  if (k < 0) return false;
  double lat, lon;
  offset(r.latitude, r.longitude, r.trueCourse + 180, (nm + .47f) * 1852, 0, lat, lon);
  startAt(flightName, lat, lon, r.elevationFt + 1000, r.trueCourse);
  destination = r;
  describeVisual(k);
  char wanted[24];
  snprintf(wanted, sizeof(wanted), "VISUAL RWY %s", end);
  if (!beginApproach(airportIdent, wanted, "Straight in")) return false;
  dumpProcedure();
  pilot.speedKt = aircraft.approachKt + 10;
  return true;
}
// On the downwind, `side` NM abeam the runway's middle (right of the final positive), at the circuit's
// height: the join the panel calls Vectors to final.
bool downwind(const char* flightName, const char* airportIdent, const char* end, float side) {
  RunwayEnd r = runway(airportIdent, end);
  if (!isfinite(r.latitude)) return false;
  int k = visualFor(airportIdent, end, flightName);
  if (k < 0) return false;
  double mid_lat, mid_lon, lat, lon;
  offset(r.latitude, r.longitude, r.trueCourse, r.lengthM / 2, 0, mid_lat, mid_lon);
  offset(mid_lat, mid_lon, r.trueCourse, 0, side * 1852, lat, lon);
  startAt(flightName, lat, lon, r.elevationFt + 1000, fmodf(r.trueCourse + 180, 360));
  destination = r;
  describeVisual(k);
  char wanted[24];
  snprintf(wanted, sizeof(wanted), "VISUAL RWY %s", end);
  if (!beginApproach(airportIdent, wanted, "Vectors to final")) return false;
  dumpProcedure();
  pilot.speedKt = aircraft.approachKt + 10;
  return true;
}

// ---- Billy Bishop ---------------------------------------------------------------------------------
// 26 straight in over the Port Lands: the Hearn stack, 952 ft 2.6 NM out under the final, steepens the path,
// and the brief names it.
// The approach page as a pilot opens it at the airport: the list, then the visual's brief and profile.
void showPages(int k) {
  page = Approaches;
  approachPage.view = AirportApproaches;
  snap("list");
  approachPage.view = ApproachDetail;
  approachPage.selected = k;
  approachPage.tab = BriefTab;
  snap("brief");
  approachPage.tab = ProfileTab;
  snap("profile");
  approachPage.tab = BriefTab;
  approachPage.view = AirportApproaches;
  page = Instrument;
}
void cytz26Straight() {
  cytz::publishToronto();
  if (!straightIn("cytz-vis-26", "CYTZ", "26", 6)) return;
  showPages(arrivalApproach("CYTZ", "VISUAL RWY 26"));
  float angle = flown.flyer.procedure.pathAngle;
  expect(angle >= 3.5f && angle <= 4.5f,
         "the 26 path is %.2f deg: the Hearn stack, 952 ft 2.6 NM out, needs more than 3", angle);
  downAndLand(400);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
// 26 from the downwind over the lake south of the island, its circuit's side: the base turned 1 NM outside
// the final fix over the Eastern Gap.
void cytz26Downwind() {
  cytz::publishToronto();
  if (!downwind("cytz-vis-26-dw", "CYTZ", "26", -1.2f)) return;
  fly(60);
  snap("joining");
  downAndLand(400);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
// 08 from the downwind south of the island, over the lake: 3 degrees, nothing in the obstacle file under it.
void cytz08Downwind() {
  cytz::publishToronto();
  if (!downwind("cytz-vis-08", "CYTZ", "08", 1.2f)) return;
  float angle = flown.flyer.procedure.pathAngle;
  expect(fabsf(angle - 3) < .01f, "the 08 path is %.2f deg", angle);
  fly(60);
  snap("joining");
  downAndLand(400);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
// 26 flown 2 degrees under the path from 4 NM: GLIDEPATH, said once, and gone when the path is regained.
void cytz26Low() {
  cytz::publishToronto();
  if (!straightIn("cytz-vis-26-low", "CYTZ", "26", 5)) return;
  float angle = flown.flyer.procedure.pathAngle;
  fly(600, [] { return flown.guide.onFinal && flown.guide.thresholdNm < 2.6f; });
  // Down at 900 fpm by hand, steeper than the path's 500: under it within a mile.
  note("PILOT", "descends at 900 fpm, under the path");
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.altitudeFt = destination.elevationFt + 150;
  pilot.rateFpm = 900;
  pilot.speedKt = aircraft.approachKt;
  bool caution = false;
  fly(120, [&] {
    caution = caution || (alerts.text && !strcmp(alerts.text, "GLIDEPATH"));
    return caution || truthAgl() < 250;
  });
  expect(caution, "no GLIDEPATH at 900 fpm under a %.2f deg path", angle);
  snap("low");
  pilot.task = Pilot::Director;
  fly(60, [] { return !approachBelowPath(); });
  expect(!approachBelowPath(), "GLIDEPATH stayed after the path was regained");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
// 08 held at the circuit's height past the final fix, then down by eye to the runway from 300 ft high: above
// the path GLIDEPATH says nothing (it is GPWS Mode 5's, below only), and nothing else may either.
void cytz08High() {
  cytz::publishToronto();
  if (!straightIn("cytz-vis-08-high", "CYTZ", "08", 5)) return;
  float angle = flown.flyer.procedure.pathAngle;
  fly(600, [] { return flown.guide.onFinal && flown.guide.thresholdNm < 2.8f; });
  note("PILOT", "holds the circuit's height down the final");
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.altitudeFt = shownAlt();
  pilot.speedKt = aircraft.approachKt;
  float highest = 0;
  fly(120, [&] {
    highest = fmaxf(highest, flown.guide.valid ? shownAlt() - flown.guide.pathAltitudeFt : 0);
    return flown.guide.thresholdNm < 2;
  });
  snap("high");
  expect(highest > 250, "only %.0f ft above the path", highest);
  // Down at 800 fpm to the path, as a pilot regains it from above, then the line to the runway.
  pilot.altitudeFt = destination.elevationFt + 100;
  pilot.rateFpm = 800;
  fly(90, [] { return shownAlt() <= flown.guide.pathAltitudeFt || truthAgl() < 300; });
  pilot.task = Pilot::Land;
  pilot.rwy = destination;
  pilot.pathDeg = angle;
  bool flare = false;
  fly(300, [&] {
    if (!flare && truthAgl() < 40) {
      flare = true;
      fly(.6f);
    }
    return flight.wheels && flight.ias < 30;
  });
  expect(flight.wheels && !flight.crashed, "did not land");
  expect(!everSaid("GLIDEPATH"), "GLIDEPATH above the path");
  for (auto& e : events)
    if (e.kind == "ALERT" &&
        (e.what.find("(warning)") != std::string::npos || e.what.find("(caution)") != std::string::npos))
      expect(false, "a high final raised %s at %.0f s, %.0f ft over the ground", e.what.c_str(), e.s,
             e.aglFt);
  printf("%-14s %.0f ft above the path; alerts: %s\n", name.c_str(), highest, alertsShown().c_str());
}
// The go-around off the visual: Go around, and the climb on runway heading to 1,300.
void cytz26GoAround() {
  cytz::publishToronto();
  if (!straightIn("cytz-vis-26-ga", "CYTZ", "26", 5)) return;
  fly(1200, [] { return flown.guide.onFinal && truthAgl() < 300; });
  note("PILOT", "goes around");
  act(ApproachGoAround, 0);
  pilot.task = Pilot::Director;
  fly(90, [] { return truthAgl() > 900; });
  snap("going-around");
  expect(flown.guide.missed, "the go-around did not start the visual's missed approach");
  expect(isfinite(flown.missedAltitudeFt) && fabsf(flown.missedAltitudeFt - 1300) < 1,
         "the missed approach climbs to %.0f, not 1,300", flown.missedAltitudeFt);
  for (auto& e : events)
    if (e.kind == "ALERT" && e.what.find("(warning)") != std::string::npos)
      expect(false, "the go-around raised %s at %.0f s", e.what.c_str(), e.s);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

// ---- Boeing Field, in the test pack -------------------------------------------------------------------
// 14R from the downwind west of the field: the path at the runway's own lights' angle, which the FAA's data
// gives.
void bfi14rDownwind() {
  if (!downwind("bfi-vis-14r", "KBFI", "14R", 1.2f)) return;  // West of the field, off Beacon Hill.
  fly(60);
  snap("joining");
  downAndLand(400);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}

}  // namespace visuals

template <typename Add>
void visualFlights(Add add) {
  add("cytz-vis-26", visuals::cytz26Straight);
  add("cytz-vis-26-dw", visuals::cytz26Downwind);
  add("cytz-vis-08", visuals::cytz08Downwind);
  add("cytz-vis-08-high", visuals::cytz08High);
  add("cytz-vis-26-low", visuals::cytz26Low);
  add("cytz-vis-26-ga", visuals::cytz26GoAround);
  add("bfi-vis-14r", visuals::bfi14rDownwind);
}
