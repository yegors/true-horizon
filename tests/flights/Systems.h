// Systems: flown by tests/Flights.cpp. The pages beside the flight display used in flight, as a pilot
// uses them: the map and its profile through each phase, the direct-to and plan pages, the approaches,
// the altimeter setting, the emergency page, settings, and the menu. What matters is that no page ever
// hides what the pilot must see, that a page left open does not go stale as the flight changes, and
// that the pilot is brought back to where they were once it is over.

namespace systems {

// In the air at an altitude above sea level, settled, hand flown.
void startAt(const char* flightName, double lat, double lon, float mslFt, float trueHeading) {
  begin(flightName);
  Mount kept = mount;
  mount = Mount{};
  startSim(lat, lon, 1000, trueHeading);
  flySim(1500);
  flight.altitude = mslFt * flight.foot;
  flight.placeOver(flight.ground, false);
  flySim(20000);
  mount = kept;
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.altitudeFt = shownAlt();
  pilot.throttleCmd = flight.cruiseThrottle;
  pilot.pitchCmd = flight.pitch;
  t0 = millis() * .001f;
}
// An approach from the pack, joined from vectors to final, as the pilot would pick it.
int systemsApproach(const char* airportIdent, const char* wanted) {
  int k = findApproach(airportIdent, wanted);
  expect(k >= 0, "no %s at %s", wanted, airportIdent);
  if (k < 0) return k;
  int choices = joinChoices(browsed.approaches[k]), pick = 0;
  for (int c = 0; c < choices; c++)
    if (!strcmp(joinName(browsed, browsed.approaches[k], c), "Vectors to final")) pick = c;
  expect(flyApproach(unsigned(k), pick), "%s would not start", wanted);
  return k;
}
// Keeps up with the page: watch() logs its changes (PAGE).
Page pageSeen = Instrument;
void watchPage() {
  pageSeen = page;
}
bool flyWatching(float seconds, const std::function<bool()>& until = nullptr) {
  return fly(seconds, [&] {
    watchPage();
    return until && until();
  });
}

// Presses the control for `action` (and `arg`, unless negative) as the screen shows it now, as a
// finger would: false if there is none.
// (RenderScreens' press is the same touch for a control that must be there: it asserts.)
bool tapOn(Action action, int arg = -1) {
  drawPage();
  for (int i = int(targetCount) - 1; i >= 0; i--) {
    const Target& t = targets[i];
    if (t.action != action || (arg >= 0 && t.arg != arg)) continue;
    tap(t.x + t.w / 2, t.y + t.h / 2);
    note("TAP", fmt("%d,%d", t.x + t.w / 2, t.y + t.h / 2));
    return true;
  }
  return false;
}
int targetsFor(Action action) {
  drawPage();
  int n = 0;
  for (unsigned i = 0; i < targetCount; i++) n += targets[i].action == action;
  return n;
}
// The menu, then one of its tiles, a moment apart as a hand is. The map, the approaches, Emergency and
// Settings are reached this way; direct-to is also the nav bar's own tap.
bool fromMenu(Action key) {
  if (!tapOn(OpenMenu)) return false;
  fly(.6f);
  return tapOn(key);
}

// ---- A page open as the ground comes up -------------------------------------------------------
// Out of Pitt Meadows level at 1,200 ft toward Golden Ears, the ground rising into the mountains, with a
// page open: the caution and then the warning must reach the pilot whatever is open, and once the pull-up
// has cleared it the pilot is back where they were. Head down in the page, the pilot climbs for the caution
// only while the look-ahead calls it and levels off as it clears: climbing on while the director's escape
// carried it, the pilot outclimbed the valley and no warning came to test.
struct PageCase {
  const char* name;
  Action open;
};
void pageOverWarning(const PageCase& c, const std::function<void()>& eachFrame = nullptr) {
  startAt(c.name, 49.215, -122.690, 1200, 36);
  pilot.climbsCarried = false;
  if (eachFrame) eachFrame();
  pageSeen = page;
  act(c.open, 0);
  paint();
  watchPage();
  Page opened = page;
  bool menuOpen = menu.open;
  note("OPEN", std::string(pageName(page)) + (menuOpen ? " with the menu" : ""));
  snap("open");
  Page atCaution = page, atWarning = page;
  bool caution = false, warning = false, climbed = false, turned = false, stripShown = false;
  uint32_t cautionSince = 0;
  flyWatching(400, [&] {
    if (eachFrame) eachFrame();
    if (!caution && alerts.text && !strcmp(alerts.text, "TERRAIN")) {
      caution = true, atCaution = page;
      drawPage();
      for (unsigned i = 0; i < targetCount; i++) stripShown |= targets[i].action == ShowFlight;
    }
    // Climbed for a caution, the pilot does not go back down into it.
    if (alerts.text && !strcmp(alerts.text, "TERRAIN"))
      pilot.altitudeFt = fmaxf(pilot.altitudeFt, shownAlt());
    if (!warning && alerts.level == PanelAlerts::Warning) warning = true, atWarning = page;
    climbed |= pilot.escaping;
    // The caution on for a minute and still climbing into it: the valley rises faster than the aircraft climbs,
    // and the pilot turns back as for a pull-up (at the manual's climb, 600 fpm, Golden Ears outclimbs it).
    if (alerts.text && !strcmp(alerts.text, "TERRAIN")) {
      if (!cautionSince) cautionSince = millis();
    } else
      cautionSince = 0;
    climbed |= cautionSince && millis() - cautionSince > 60000;
    // The climb over, the pilot levels off at the height it gave, and back at cruise speed turns back for the
    // valley: a pull-up held at VY ends at AIRSPEED LOW's line, and a turn there, climbing, stalled.
    if (climbed && !turned && !pilot.escaping && shownIas() < 95)
      pilot.altitudeFt = fmaxf(pilot.altitudeFt, shownAlt());
    else if (climbed && !turned && !pilot.escaping) {
      turned = true;
      pilot.heading = fmodf(pilot.heading + 180, 360);
      pilot.altitudeFt = shownAlt() + 300;
      note("PILOT", "turns back for the valley");
    }
    return turned && !alerts.text && pilot.quietSince && millis() - pilot.quietSince > 20000;
  });
  snap("after");
  printf("%-14s opened %s; TERRAIN on %s, PULL UP on %s, after on %s; alerts: %s\n", name.c_str(),
         pageName(opened), caution ? pageName(atCaution) : "-", warning ? pageName(atWarning) : "-",
         pageName(page), alertsShown().c_str());
  expect(warning, "no warning on the way into Golden Ears");
  expect(!flight.crashed, "crashed with the %s page open", pageName(opened));
  // Proves part of ALR-024.
  // The warning is flown on the attitude: no page may hide it, nor the menu.
  expect(atWarning == Instrument && !menu.open, "PULL UP came with the %s page up%s", pageName(atWarning),
         menu.open ? " and the menu open" : "");
  // Proves part of ALR-025.
  // A caution on a page that covers the flight display is shown on it, with the way back.
  bool full =
      atCaution == Settings || atCaution == Direct || atCaution == Emergency || atCaution == Approaches;
  expect(!full || stripShown, "TERRAIN on the %s page had no strip", pageName(atCaution));
  // Proves part of ALR-024.
  // It does not come back on its own: the pilot is left on the attitude.
  expect(page == Instrument, "the %s page came back after the warning", pageName(page));
}

// ---- The engine stops over the Fraser Valley -------------------------------------------------
// The engine quits at 4,500 ft east of Langley. The pilot opens Emergency from the menu, watches the
// list for a while as the aircraft glides, takes the best field from it, looks at the map and the
// profile, flies the bars; then the engine catches again and the pilot ends the glide from the page.
// Nothing of the glide may be left behind it.
void glideDeclaredAndEnded() {
  startAt("sys-glide", 49.10, -122.45, 4500, 300);
  traceEvery = 10;
  fly(10);
  note("FAULT", "engine stopped");
  pilot.engineFailed = true;
  pilot.pitchForSpeed = true;
  pilot.speedKt = aircraft.glideKt;
  fly(4);
  expect(fromMenu(OpenEmergency), "no Emergency key in the menu");
  fly(1);
  expect(page == Emergency, "Emergency did not open: %s", pageName(page));
  snap("page");
  glide::Panel& p = *glide::panel;
  uint16_t first[glide::Panel::offers];
  memcpy(first, p.offer, sizeof first);
  int rows = targetsFor(GlideTo);
  expect(p.offer[0] != glide::noAirport && rows > 0, "no field to tap (%d rows)", rows);
  // A tap on the page where there is nothing of it does nothing: not what the flight display had there
  // (its Menu cell, its nav bar), nor the director's switch, which is a tap on the outside view.
  tap(menuCellW / 2, 445);
  tap(140, 380);
  fly(.5f);
  expect(page == Emergency && !director.on, "a tap on the bare page did something: %s page, director %s",
         pageName(page), director.on ? "on" : "off");
  // The list stays as it opened while the finger is over it, every row still a row.
  fly(20);
  snap("page-20s");
  expect(!memcmp(first, p.offer, sizeof first), "the list reshuffled under the finger");
  expect(targetsFor(GlideTo) == rows, "rows went from %d to %d", rows, targetsFor(GlideTo));
  Waypoint w = airportWaypoint(p.offer[0]);
  expect(tapOn(GlideTo, 0), "the first field could not be tapped");
  fly(1);
  printf("%-14s glides to %s from %.0f ft\n", name.c_str(), w.ident, shownAlt());
  expect(p.active && !strcmp(p.to.ident, w.ident) && page == Instrument && director.on,
         "the tap did not declare the glide: active %d to %s, %s page, director %s", p.active, p.to.ident,
         pageName(page), director.on ? "on" : "off");
  pilot.task = Pilot::Director;
  fly(3);
  snap("declared");
  expect(fromMenu(OpenMap), "no Map tile in the menu");
  fly(2);
  expect(page == MapPage && !mapState.profileOpen, "the map is not the map: %s", pageName(page));
  snap("map");
  expect(tapOn(MapProfile), "no profile key on the map");
  fly(2);
  snap("profile");
  expect(tapOn(CloseMap), "no way off the map");
  fly(40, [&] {
    expect(strncmp(p.notice, "Holding height", 14), "asked about the engine in the glide, %.0f fpm",
           shownVs());
    return false;
  });
  // The engine catches. The pilot levels off, and ends the glide from the page.
  note("FAULT", "engine running again");
  float back = now_s();
  pilot.engineFailed = false;
  pilot.task = Pilot::Hand;
  pilot.pitchForSpeed = false;
  pilot.speedKt = 100;
  pilot.altitudeFt = shownAlt();
  pilot.heading = shownHeading();
  // Holding height at best glide or faster is the engine giving power: the panel asks, once, and the
  // question opens the page that ends it.
  fly(60, [&] { return !strcmp(p.notice, "Holding height " DOT " end the glide?"); });
  float asked = now_s();
  snap("engine-back");
  expect(*p.notice && now_s() - back < 45, "the panel took %.0f s to notice the height held", now_s() - back);
  expect(tapOn(OpenEmergency), "the question does not open Emergency");
  fly(1);
  snap("page-gliding");
  expect(tapOn(GlideEnd), "no End glide on the page");
  fly(2);
  expect(!p.active && page == Instrument, "the glide did not end: active %d, %s page", p.active,
         pageName(page));
  expect(!director.on || director.vertical != FlightDirector::Glide, "the director still flies a glide");
  snap("ended");
  expect(fromMenu(OpenMap), "no Map tile in the menu");
  fly(2);
  snap("map-after");
  expect(!p.active && !*p.notice, "the glide's notice is still up: %s", p.notice);
  printf("%-14s asked %.0f s after the engine came back\n", name.c_str(), asked - back);
  expect(!flight.crashed, "crashed");
}

// ---- The map through a whole flight ----------------------------------------------------------
// Boeing Field to Paine with the map open from the line-up to the roll-out, as a pilot who flies by the
// map would: the profile looked at in each phase, the range and the orientation changed in cruise, the
// approach on it, and what is left on it and on the flight display after the landing.
void mapAndProfile(const char* phase) {
  expect(tapOn(MapProfile, 2), "no Profile key on the map %s", phase);
  fly(1.5f);
  snap(std::string("profile-") + phase);
  expect(tapOn(MapProfile, 1), "no Map key on the profile %s", phase);
  fly(1.5f);
  snap(std::string("map-") + phase);
}
void mapThroughFlight() {
  startOnRunway("sys-map", "KBFI", "14R");
  destination = runway("KPAE", "16R");
  traceEvery = 20;
  expect(fromMenu(OpenMap), "no Map tile in the menu on the runway");
  fly(1);
  mapAndProfile("lined-up");
  // On the runway there is no path to hold the ground to: the relief, and nothing asked of it.
  expect(!isfinite(terrain::mapAsk.altitudeFt) && mapState.state == Unasked && !mapState.pick,
         "the map judges the ground on the runway: picture at %.0f ft, state %d, pick %d",
         terrain::mapAsk.altitudeFt, int(mapState.state), int(mapState.pick));
  pilot.task = Pilot::Takeoff;
  pilot.heading = north.shown(pilot.rwy.trueCourse);
  fly(90, [] {
    watchPage();
    return truthAgl() > 400;
  });
  expect(page == MapPage, "the map closed on the take-off: %s", pageName(page));
  mapAndProfile("climb-out");
  director.engage(directorInputs());
  director.selectHeading(directorInputs(), true);
  director.setAltitude(3000);
  director.selectAltitude(directorInputs(), false);
  pilot.task = Pilot::Director;
  flyWatching(60);
  flyDirect(airportWaypoint(unsigned(airport("KPAE"))), -1);
  fly(.5f);
  expect(director.selectNav(directorInputs()), "NAV would not select on the direct-to");
  flyWatching(240, [] { return leg.active && guideAlong(leg, shown.latitude, shown.longitude).nm < 20; });
  mapAndProfile("cruise");
  // The range, out and in, and north up: each a tap, each kept.
  int range = mapState.range;
  expect(tapOn(MapRange, 1) && mapState.range == range + 1, "range out did nothing: %d", mapState.range);
  fly(1.5f);
  snap("map-cruise-out");
  expect(tapOn(MapRange, 0) && tapOn(MapRange, 0) && mapState.range == range - 1, "range in did nothing: %d",
         mapState.range);
  fly(1.5f);
  snap("map-cruise-in");
  expect(tapOn(MapUpSet, NorthUp) && mapState.up == NorthUp, "north up did nothing");
  fly(1.5f);
  snap("map-cruise-north");
  expect(tapOn(MapUpSet, TrackUp) && mapState.up == TrackUp, "track up did nothing");
  int k = findApproach("KPAE", "ILS Z RWY 16R");
  expect(k >= 0, "no ILS Z RWY 16R at KPAE");
  if (k < 0) return;
  int choices = joinChoices(browsed.approaches[k]), pick = 0;
  for (int c = 0; c < choices; c++)
    if (!strcmp(joinName(browsed, browsed.approaches[k], c), "Vectors to final")) pick = c;
  expect(flyApproach(unsigned(k), pick), "the approach would not start");
  fly(2);
  mapAndProfile("approach-start");
  flyWatching(1500, [] { return leg.active && guideAlong(leg, shown.latitude, shown.longitude).nm < 6 &&
                                director.vertical == FlightDirector::Glidepath; });
  mapAndProfile("final");
  // The path is the glidepath to the runway: nothing past it is ground in the way, and no altitude to climb to.
  expect(fabsf(pathFt(1) - (shownAlt() - 318)) < 150 && mapState.state == Unasked && !mapState.pick,
         "on the glidepath the profile shows %.0f ft at 1 NM from %.0f ft, state %d, pick %d", pathFt(1),
         shownAlt(), int(mapState.state), int(mapState.pick));
  bool nagged = false;
  flyWatching(1500, [&] {
    nagged |= page == MapPage && mapState.pick;
    return flown.guide.belowMinimums;
  });
  expect(!nagged, "the map offered an altitude on the final");
  snap("map-minimums");
  // Landing is flown on the flight display.
  expect(tapOn(CloseMap), "no Close on the map");
  pilot.task = Pilot::Land;
  pilot.rwy = runway("KPAE", "16R");
  flyWatching(240, [] { return flight.wheels && flight.ias < 20; });
  expect(!flight.crashed && flight.wheels, "did not land: %s", flight.crashed ? "crashed" : "flying");
  fly(20);
  snap("flight-landed");
  expect(fromMenu(OpenMap), "no Map tile in the menu after landing");
  fly(1.5f);
  snap("map-landed");
  expect(tapOn(MapProfile, 2), "no Profile key after landing");
  fly(1.5f);
  snap("profile-landed");
  printf("%-14s after landing: approach flown %d, leg %s, director %s; alerts: %s\n", name.c_str(),
         approachFlown(), leg.active ? leg.to.ident : "-", director.on ? "on" : "off", alertsShown().c_str());
}

// ---- The volume turned off in flight ----------------------------------------------------------
// Over Boundary Bay at 3,000 ft the pilot turns the alert volume down to Off in Settings, then lets a steep
// turn wind past 60 degrees. The caution is seen and not heard; the warning is heard all the same.
void volumeOff() {
  startAt("sys-mute", 49.06, -123.00, 3000, 90);
  traceEvery = 5;
  fly(3);
  expect(fromMenu(OpenSettings), "no Settings key in the menu");
  fly(.5f);
  // Proves part of ALR-159.
  expect(tapOn(SetSound, 0), "no Off for the alert volume");
  fly(.3f);
  expect(soundLevel == 0, "the volume would not go to Off: %u", soundLevel);
  snap("settings-off");
  expect(tapOn(CloseSettings), "no Close on Settings");
  fly(2);
  size_t before = speaker.said.size();
  note("PILOT", "lets the turn wind up");
  pilot.task = Pilot::Stunt;
  pilot.stunt = [](float) {
    flight.commandBank = fminf(75, fabsf(flight.bank) + 8);
    flight.commandPitch = 2;
    flight.throttle = .7f;
  };
  fly(12, [] { return alerts.level == PanelAlerts::Warning && now_s() > 0 && fabsf(flight.bank) > 65; });
  fly(2);
  pilot.stunt = [](float) {  // Wings level first, the nose a little low, full power; then by hand.
    flight.commandBank = 0;
    flight.commandPitch = fabsf(flight.bank) > 20 ? -2 : 3;
    flight.throttle = 1;
  };
  fly(8);
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.altitudeFt = shownAlt();
  fly(15);
  std::vector<std::string> heard(speaker.said.begin() + long(before), speaker.said.end());
  std::string list;
  for (auto& h : heard) list += h + "; ";
  printf("%-14s heard with the volume Off: %s alerts: %s\n", name.c_str(), list.c_str(), alertsShown().c_str());
  bool caution = false, warning = false;
  for (auto& e : events)
    if (e.kind == "ALERT") {
      caution |= e.what.find("(caution)") != std::string::npos;
      warning |= e.what.find("(warning)") != std::string::npos;
    }
  expect(caution && warning, "the turn gave no caution then warning");
  // Proves part of ALR-182.
  for (auto& h : heard)
    expect(h == "ROLL LEFT" || h == "ROLL RIGHT" || h == "PITCH UP" || h == "STALL" || h == "UNUSUAL ATTITUDE",
           "\"%s\" heard with the volume Off", h.c_str());
  expect(!heard.empty(), "the warning was not heard with the volume Off");
  expect(!flight.crashed, "crashed");
}

// ---- CHECK ALTIMETER, from the page that is open --------------------------------------------
// At 1,000 ft over the Fraser Valley with the altimeter still on 29.92 on a 1,030 hPa day, the pilot is
// looking at the nearest airports when CHECK ALTIMETER comes. This low over the field the setting GPS
// suggests is good to 0.10 inHg, so the card offers it. The strip opens the card, the GPS's setting is taken
// and set, and the pilot is back on the airports with the advisory gone.
void checkAltimeterFromPage() {
  begin("sys-baro");
  Mount kept = mount;
  mount = Mount{};
  startSim(49.15, -122.45, 1000, 270);
  flight.seaLevelPa = 103000;
  simMoved();
  flySim(1500);
  flight.altitude = 1000 * flight.foot;
  flight.placeOver(flight.ground, false);
  flySim(20000);
  mount = kept;
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.altitudeFt = shownAlt();
  pilot.throttleCmd = flight.cruiseThrottle;
  pilot.pitchCmd = flight.pitch;
  t0 = millis() * .001f;
  traceEvery = 20;
  expect(tapOn(OpenDirect), "the nav bar does not open direct-to");
  fly(1);
  flyWatching(240, [] { return alerts.text && !strcmp(alerts.text, "CHECK ALTIMETER"); });
  expect(alerts.text && !strcmp(alerts.text, "CHECK ALTIMETER"), "no CHECK ALTIMETER in 4 minutes");
  fly(1);
  snap("advisory-on-page");
  // Proves part of ALR-025.
  // One tap on it, and the card opens once no second has followed (doubleTapMs): at the touch, until two taps
  // came to put an advisory away (15 December 2026). The panel's loop looks every pass (serviceControls).
  expect(page == Direct && tapOn(TapNotice, OpenBaro), "no way to the card from the %s page's strip", pageName(page));
  fly(1);
  serviceControls(millis());
  fly(.1f);
  expect(page == Altimeter, "the strip did not open the card: %s", pageName(page));
  expect(tapOn(BaroUseGps), "the card offers no GPS setting");
  fly(.5f);
  snap("card");
  int offered = draftBaro;
  expect(tapOn(BaroSet), "no Set on the card");
  fly(2);
  printf("%-14s set %d.%02d from the strip; back on %s\n", name.c_str(), offered / 100, offered % 100,
         pageName(page));
  expect(page == Direct, "Set went to the %s page, not back to direct-to", pageName(page));
  expect(abs(baroSetting - 3042) <= 3, "the setting is %d, the day's is 30.42", baroSetting);
  fly(10);
  expect(!alerts.text || strcmp(alerts.text, "CHECK ALTIMETER"), "CHECK ALTIMETER stayed after the setting");
  // Proves SNS-159.
  // The day's pressure is above the setting, so the altimeter reads low: the line says so, with GPS's setting.
  expect(lineUnder("CHECK ALTIMETER", "Reads # ft low " DOT " GPS suggests #"),
         "CHECK ALTIMETER's line never gave how far the altimeter reads off and the setting GPS suggests");
  snap("after");
}

// ---- A jump in the simulator, mid-approach --------------------------------------------------
// On Paine's ILS with the director on the glidepath, the pilot opens direct-to and jumps to start near
// another airport. Nothing of the approach left behind may fly on: not the path, not the leg, not the bars.
void jumpMidApproach() {
  begin("sys-jump");
  RunwayEnd r = runway("KPAE", "16R");
  double lat, lon;
  offset(r.latitude, r.longitude, r.trueCourse, -8 * 1852, 0, lat, lon);
  Mount kept = mount;
  mount = Mount{};
  startSim(lat, lon, 1000, r.trueCourse);
  flySim(1500);
  flight.altitude = (r.elevationFt + 50 + 8 * 6076 * tanf(3 * 0.0174533f)) * flight.foot;
  flight.placeOver(flight.ground, false);
  flySim(20000);
  mount = kept;
  t0 = millis() * .001f;
  destination = r;
  traceEvery = 10;
  int k = systemsApproach("KPAE", "ILS Z RWY 16R");
  if (k < 0) return;
  pilot.task = Pilot::Director;
  pilot.speedKt = 90;
  fly(40);
  expect(approachFlown() && director.vertical == FlightDirector::Glidepath, "not on the glidepath: %s",
         director.verticalName());
  snap("on-final");
  expect(tapOn(OpenDirect) || tapOn(OpenPlan), "the nav bar does not open direct-to");
  fly(1);
  expect(tapOn(DirectRow, 1), "no second row on direct-to");
  fly(.5f);
  Waypoint to = chosen;
  expect(tapOn(StartNear), "no Near key");
  note("PILOT", std::string("jumps near ") + to.ident);
  fly(.5f);
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.altitudeFt = shownAlt();
  fly(20);
  snap("after-jump");
  printf("%-14s jumped near %s: approach %d, leg %s, director %s %s/%s\n", name.c_str(), to.ident,
         approachFlown(), leg.active ? leg.to.ident : "-", director.on ? "on" : "off", director.lateralName(),
         director.verticalName());
  expect(!approachFlown() && !director.on, "the approach or the bars flew on after the jump");
  expect(leg.active && sameWaypoint(leg.to, to), "the leg is %s, not the field started near",
         leg.active ? leg.to.ident : "none");
  LegGuidance g = guideAlong(leg, shown.latitude, shown.longitude);
  expect(fabsf(g.crossTrackNm) < .5f, "the leg starts away from the start: %.1f NM off it", g.crossTrackNm);
}

// ---- The blackbox, through a flight with alerts ---------------------------------------------
// The flight into Golden Ears with the map open, recorded as the panel records it, then read back with
// tools/blackbox.py: every byte decodes, and the log tells the flight as the pilot saw it.
struct Recorder {
  FILE* f = nullptr;
  uint32_t lastPerf = 0;
  void start(const std::string& path) {
    using namespace blackbox;
    begin(blackboxMemory, sizeof(blackboxMemory));
    feed = Feed{};
    f = fopen(path.c_str(), "wb");
    // Without a file there is no flight to read back: a FAIL, not a crash on the first write.
    if (!f) {
      printf("FAIL %s: cannot write %s\n", name.c_str(), path.c_str());
      failures++;
      f = fopen("/dev/null", "wb");
    }
    static uint8_t header[headerCapacity];
    fwrite(header, 1, buildHeader(header, sizeof(header)), f);
    cardStart();
    Boot b{micros64(), 1, 1, 7, {}, 0, PowerOff, 0};
    memcpy(b.build, "2026-12-09 12:00", 16);
    write<BootType>(b);
    event(Started, 1);
    lastPerf = millis();
  }
  void step() {
    using namespace blackbox;
    uint32_t now = millis();
    recordFrame(now);
    if (now - lastPerf >= 3000) {
      lastPerf = now;
      recordPerf(42, 21, 30, .3f, 150000, 90000, 20000000);
      recordHealth(now / 10, 0, 0, 0, 0, 0, 0, 48);
    }
    static uint8_t piece[4096];
    while (uint32_t n = cardPeek(piece, sizeof(piece))) {
      fwrite(piece, 1, n, f);
      cardTook(n);
    }
  }
  void stop() {
    step();
    fclose(f);
    blackbox::ring = blackbox::Ring{};
  }
};
void blackboxThroughFlight() {
  static Recorder rec;
  static std::string path;
  path.clear();
  static PageCase c{"sys-blackbox", OpenMap};
  pageOverWarning(c, [&] {
    if (path.empty()) {
      path = (folderOut.empty() ? std::string(".build") : folderOut) + "/sys-blackbox.BIN";
      rec.start(path);
    }
    rec.step();
  });
  expect(!blackbox::ring.dropped, "the recorder dropped %llu records", (unsigned long long)blackbox::ring.dropped);
  rec.stop();
  printf("%-14s recorded %s\n", name.c_str(), path.c_str());
  // The summary counts flights with live sensors only, so the simulator's are not in it.

  // Read back as anyone would.
  std::string check = "python3 tools/blackbox.py check " + path + " > /dev/null 2>&1";
  expect(system(check.c_str()) == 0, "tools/blackbox.py check failed on %s", path.c_str());
  std::string info;
  if (FILE* p = popen(("python3 tools/blackbox.py info " + path + " 2>&1").c_str(), "r")) {
    char line[512];
    while (fgets(line, sizeof line, p)) info += line;
    pclose(p);
  }
  // Every alert the pilot saw is in the log, in order.
  size_t at = 0;
  int found = 0, shown = 0;
  for (auto& e : events) {
    if (e.kind != "ALERT" || e.what == "-") continue;
    shown++;
    std::string text = e.what.substr(0, e.what.find(" ("));
    size_t next = info.find("alert: " + text, at);
    if (next != std::string::npos) at = next + 1, found++;
  }
  printf("%-14s %d of %d alerts in the log, in order\n", name.c_str(), found, shown);
  expect(found == shown, "the log has %d of the %d alerts shown", found, shown);
}

}  // namespace systems

template <class Add>
void systemsFlights(Add add) {
  using namespace systems;
  static const PageCase pages[] = {{"sys-warn-map", OpenMap},
                                   {"sys-warn-direct", OpenDirect},
                                   {"sys-warn-plan", OpenPlan},
                                   {"sys-warn-approach", OpenApproach},
                                   {"sys-warn-settings", OpenSettings},
                                   {"sys-warn-baro", OpenBaro},
                                   {"sys-warn-emergency", OpenEmergency},
                                   {"sys-warn-menu", OpenMenu}};
  add("sys-warn-map", [] { pageOverWarning(pages[0]); });
  add("sys-warn-direct", [] { pageOverWarning(pages[1]); });
  add("sys-warn-plan", [] { pageOverWarning(pages[2]); });
  add("sys-warn-approach", [] { pageOverWarning(pages[3]); });
  add("sys-warn-settings", [] { pageOverWarning(pages[4]); });
  add("sys-warn-baro", [] { pageOverWarning(pages[5]); });
  add("sys-warn-emergency", [] { pageOverWarning(pages[6]); });
  add("sys-warn-menu", [] { pageOverWarning(pages[7]); });
  add("sys-glide", glideDeclaredAndEnded);
  add("sys-map", mapThroughFlight);
  add("sys-mute", volumeOff);
  add("sys-baro", checkAltimeterFromPage);
  add("sys-jump", jumpMidApproach);
  add("sys-blackbox", blackboxThroughFlight);
}
