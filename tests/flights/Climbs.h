// Climbs toward the ground ahead: flown by tests/Flights.cpp. A zoom is not a climb the aircraft can keep:
// the look-ahead credits the climb it can (ClimbPerformance.h's), so pulling up hard at an obstacle the
// aircraft cannot out-climb does not clear the caution for the few seconds the speed lasts, only for it to
// come back. And for every flight: a ground alert that goes and comes back within `toggleS` is a toggle.

namespace climbs {

// The ground alerts: raised, cleared ("-", not another alert shown over it) and raised again within
// `toggleS` while the aircraft climbed throughout, at the clear and at the return. A return after the pilot
// went back to descending (a hand-flown 500 fpm answer to TERRAIN, then the descent resumed) is the pilot's
// doing, and told rightly.
constexpr float toggleS = 15;
bool groundAlert(const std::string& what) {
  for (const char* g : {"TERRAIN", "OBSTACLE", "PULL UP"})
    if (what.rfind(std::string(g) + " (", 0) == 0) return true;
  return false;
}
std::string toggles() {
  std::string out, up, last;
  float clearedAt = -1e9f, clearedFpm = 0;
  for (auto& e : events) {
    if (e.kind != "ALERT") continue;
    if (groundAlert(e.what)) {
      if (e.what == last && e.s - clearedAt < toggleS && clearedFpm >= 0 && e.vsFpm >= 0)
        out += (out.empty() ? "" : ", ") + e.what + " again " + std::to_string(int(e.s - clearedAt)) +
               " s on at " + std::to_string(int(e.s)) + " s, climbing " + std::to_string(int(e.vsFpm)) +
               " fpm";
      up = e.what;
      last.clear();
    } else if (e.what == "-" && !up.empty()) {
      last = up;
      clearedAt = e.s;
      clearedFpm = e.vsFpm;
      up.clear();
    } else if (e.what != "-")
      up.clear(), last.clear();  // Another alert over it: what is under it is not known.
  }
  return out;
}
void expectNoToggles() {
  std::string t = toggles();
  expect(t.empty(), "a ground alert came and went: %s", t.c_str());
}

// At 1,000 ft straight at the CN Tower, 3 NM south of it, by hand; told of it, the pilot holds on to 1.2 NM,
// then zooms, 15 degrees nose up at full power, and holds the heading. The tower's top is 1,000 ft over the
// path: no climb this aircraft can keep clears it in the minute, so the caution stays until the turn the
// pilot then makes.
void zoomAtTower() {
  cytz::publishToronto();
  startAt("cytz-tower-zoom", cytz::towerLat - 3.2 / 60, cytz::towerLon, 1000, 0);
  flight.setWind(0, 0);
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.altitudeFt = 1000;
  pilot.answersWarnings = false;  // The zoom is the pilot's answer; the harness's own is not flown.
  bool zooming = false;
  float cautionAt = NAN, clearedAt = NAN, zoomPeakFpm = 0, toldAt = NAN;
  fly(120, [&] {
    float north = (cytz::towerLat - simLatitudeNow()) * 60,
          east = (cytz::towerLon - simLongitudeNow()) * 60 * cosf(cytz::towerLat * .0174533f);
    pilot.heading = float(int(lroundf(phases::magnetic(atan2f(east, north) / .0174533f) + 360)) % 360);
    bool told = alerts.text && alerts.level >= PanelAlerts::Caution &&
                (!strcmp(alerts.text, "OBSTACLE") || !strcmp(alerts.text, "TERRAIN") ||
                 !strcmp(alerts.text, "PULL UP"));
    if (told && !isfinite(toldAt)) toldAt = millis() * .001f - t0;
    // The zoom at 1.2 NM, 40 s from the tower: well inside the minute, where the climb decides, not the
    // look-ahead's edge (a zoom further out slows the aircraft enough to take the tower past the minute).
    if (told && !zooming && cytz::nmTo(cytz::towerLat, cytz::towerLon) < 1.2f) {
      zooming = true;
      cautionAt = millis() * .001f - t0;
      note("PILOT", "zooms: 15 degrees nose up, full power, straight on");
      pilot.task = Pilot::Stunt;
      pilot.stunt = [](float dt) {
        flight.throttle = 1;
        flight.commandPitch = 15;
        bankForHeading(dt);
      };
    }
    if (zooming) zoomPeakFpm = fmaxf(zoomPeakFpm, truthVs());
    if (zooming && !told && !isfinite(clearedAt)) clearedAt = millis() * .001f - t0;
    // 20 s of the zoom: long enough for the speed to go, and the tower still a mile and more away.
    return zooming && millis() * .001f - t0 > cautionAt + 20;
  });
  snap("zoom");
  printf("%-14s caution at %.0f s, zoom to %.0f fpm, %.0f kt now, %.1f NM from the tower; alerts: %s\n",
         name.c_str(), cautionAt, zoomPeakFpm, shownIas(), cytz::nmTo(cytz::towerLat, cytz::towerLon),
         alertsShown().c_str());
  expect(isfinite(cautionAt), "no caution flying at the tower");
  expect(zoomPeakFpm > 1500, "the zoom reached only %.0f fpm", zoomPeakFpm);
  expect(!isfinite(clearedAt),
         "the zoom cleared the caution at %.0f s, %.0f s after it: the tower is still there", clearedAt,
         clearedAt - cautionAt);
  // Then the turn away, level, at the climb speed: the caution goes and stays gone.
  note("PILOT", "turns away");
  pilot.task = Pilot::Hand;
  pilot.heading = 180;
  pilot.pitchForSpeed = true;  // The speed back first: the zoom left it near the stall.
  pilot.throttle = 1;
  pilot.speedKt = aircraft.vyKt;
  fly(60);
  expect(!alerts.text || alerts.level < PanelAlerts::Caution, "%s still up, turned away from the tower",
         alerts.text ? alerts.text : "");
}

// At 1,000 ft straight at the CN Tower by hand, the director off: the pilot flies nothing but what PULL UP's
// chevrons point, a roll to 30 degrees while they point a side, a pull at the climb speed while they point
// up, the turn held while the ground is told. The climb cannot clear a tower 1,000 ft over the path; the turn
// can. Up-chevrons alone took the aircraft over the tower's foot 600 ft under its top.
void chevronsAtTower() {
  cytz::publishToronto();
  startAt("cytz-tower-chevrons", cytz::towerLat - 3.2 / 60, cytz::towerLon, 1000, 0);
  flight.setWind(0, 0);
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.altitudeFt = 1000;
  pilot.answersWarnings = false;
  bool warned = false, sawUp = false, sawSide = false;
  PanelAlerts::Cue first = PanelAlerts::NoCue;
  float nearest = 1e9f, under = 1e9f;
  fly(150, [&] {
    float nm = cytz::nmTo(cytz::towerLat, cytz::towerLon);
    nearest = fminf(nearest, nm);
    if (nm < .2f) under = fminf(under, flight.altitude / flight.foot - 2070);
    bool pull = alerts.text && alerts.level == PanelAlerts::Warning && !strcmp(alerts.text, "PULL UP");
    if (pull && !warned) {
      warned = true;
      first = alerts.cue;
      note("PILOT", "follows the chevrons");
      snap("pull-up");
      pilot.task = Pilot::Stunt;
      pilot.stunt = [](float dt) {
        flight.throttle = 1;
        PanelAlerts::Cue c = alerts.text && !strcmp(alerts.text, "PULL UP") ? alerts.cue : PanelAlerts::NoCue;
        if (c == PanelAlerts::CueLeft || c == PanelAlerts::CueRight)
          flight.commandBank = c == PanelAlerts::CueRight ? 30 : -30;
        // After PULL UP, the turn held while the ground is still told, then the wings level.
        if (!alerts.text || alerts.level < PanelAlerts::Caution) flight.commandBank = 0;
        pitchForSpeed(aircraft.vyKt, dt);  // The pull: at the climb speed, in the bank it is given.
      };
    }
    if (warned && alerts.cue == PanelAlerts::CueUp) sawUp = true;
    if (warned && (alerts.cue == PanelAlerts::CueLeft || alerts.cue == PanelAlerts::CueRight)) sawSide = true;
    return warned && (!alerts.text || alerts.level < PanelAlerts::Caution);
  });
  snap("clear");
  // Wings level on the heading the turn left it on: the tower stays told of no more.
  size_t told = events.size();
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.pitchForSpeed = true;
  pilot.throttle = 1;
  pilot.speedKt = aircraft.vyKt;
  fly(45, [&] {
    float nm = cytz::nmTo(cytz::towerLat, cytz::towerLon);
    nearest = fminf(nearest, nm);
    if (nm < .2f) under = fminf(under, flight.altitude / flight.foot - 2070);
    return false;
  });
  for (size_t i = told; i < events.size(); i++)
    if (events[i].kind == "ALERT" && climbs::groundAlert(events[i].what))
      expect(false, "%s at %.0f s, the turn flown and the wings level", events[i].what.c_str(), events[i].s);
  printf("%-14s first cue %d, nearest %.2f NM, %.0f ft over its top near it; alerts: %s\n", name.c_str(),
         int(first), nearest, under, alertsShown().c_str());
  // Proves part of ALR-009.
  expect(warned, "no PULL UP flying at the tower");
  expect(first == PanelAlerts::CueLeft || first == PanelAlerts::CueRight,
         "PULL UP's chevrons pointed %s, not into the turn: a climb straight on does not clear the tower",
         first == PanelAlerts::CueUp ? "up" : "nowhere");
  expect(sawSide, "the chevrons never pointed the roll");
  (void)sawUp;  // Up once the bank is there; here the turn takes PULL UP away first.
  expect(!flight.crashed && under > 1e8f, "passed within 0.2 NM of the tower, %.0f ft over its top", under);
}

}  // namespace climbs

template <typename Add>
void climbFlights(Add add) {
  add("cytz-tower-zoom", climbs::zoomAtTower);
  add("cytz-tower-chevrons", climbs::chevronsAtTower);
}
