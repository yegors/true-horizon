#pragma once
// Flights for the alert rules (docs/systems/alerting.md): each caution a pilot meets in the open sky, flown
// to its banner, its line and its voice, so each is checked and pictured as it is met. Every flight also
// holds each alert it shows to its row of alertSpecs (checkAlert, RenderScreens.cpp).

namespace standards {
using abnormal::recover;
using abnormal::startAt;
using abnormal::stunt;

// The line for an alert was shown, with these words in it.
bool lineSaid(const char* words) {
  for (auto& e : events)
    if (e.kind == "DETAIL" && e.what.find(words) != std::string::npos) return true;
  return false;
}

// A steep turn past 45°: BANK ANGLE, its line saying how far past, short of the 60° that asks to roll back.
void bankAngle() {
  stunt("std-bank-angle", 47.70, -122.30, 5000, 0, 52, 4, .9f, 8);
  expect(everAlert("BANK ANGLE"), "no BANK ANGLE");
  // Proves ALR-074.
  expect(lineSaid("right " DOT " limit 45" DEG), "the line never said the bank against its limit");
  // Proves ALR-039.
  expect(!everAlert("ROLL LEFT"), "ROLL LEFT short of 60" DEG);
  expect(!flight.crashed, "crashed");
}
// The nose 27° up at full power: PITCH HIGH, and the pitch in its line. From 130 kt, so the nose passes 25°
// with speed to spare: from cruise the pull to 27° is a 1.9 g one at 93 kt, and AIRSPEED LOW, above PITCH
// HIGH, is up first and rightly stays while the speed falls.
void pitchHigh() {
  startAt("std-pitch-high", 47.70, -122.30, 5000, 0);
  flight.forward = 130 * flight.knot / sqrtf(flight.density() / flight.seaLevel);
  pilot.task = Pilot::Stunt;
  pilot.answersWarnings = false;
  static float pitch = 0;
  pitch = 0;
  pilot.stunt = [](float) {
    flight.commandBank = 0;
    flight.commandPitch = pitch;
    flight.throttle = 1;
  };
  fly(3);
  note("PILOT", "pulls to 27 degrees");
  pitch = 27;
  fly(5);
  snap("held");
  recover(30);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  // Proves ALR-072.
  expect(everAlert("PITCH HIGH"), "no PITCH HIGH");
  // Proves ALR-071.
  expect(lineSaid("up " DOT " limit 25" DEG), "the line never said the pitch against its limit");
  // Proves ALR-037.
  expect(!everAlert("PITCH DOWN"), "PITCH DOWN short of 30" DEG);
  expect(!flight.crashed, "crashed");
}
// The nose 13° down at low power: PITCH LOW.
void pitchLow() {
  stunt("std-pitch-low", 47.70, -122.30, 6000, 0, 0, -13, .2f, 5);
  // Proves ALR-078.
  expect(everAlert("PITCH LOW"), "no PITCH LOW");
  // Proves ALR-077.
  expect(lineSaid("down " DOT " limit 10" DEG), "the line never said the pitch against its limit");
  expect(!flight.crashed, "crashed");
}
// Level at 4,500 on the director, then let down 300 ft by hand without a new altitude: ALTITUDE, its
// chevrons pointing back up, the line saying how far below which altitude; said once; gone once back.
void altitudeDrift() {
  startAt("std-altitude", 47.70, -122.30, 4500, 0);
  director.engage(directorInputs());
  director.setAltitude(4500);
  director.selectAltitude(directorInputs(), false);
  pilot.task = Pilot::Director;
  fly(40);
  note("PILOT", "lets the aircraft down by hand, the director still at 4,500");
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.altitudeFt = 4150;
  pilot.rateFpm = 400;
  fly(90, [] { return alerts.text && !strcmp(alerts.text, "ALTITUDE"); });
  fly(3);
  snap("off");
  // Proves part of ALR-081.
  expect(alerts.cue == PanelAlerts::CueUp, "no chevron back up to 4,500");
  pilot.altitudeFt = 4500;
  fly(90, [] { return fabsf(shownAlt() - 4500) < 50; });
  fly(5);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  expect(everAlert("ALTITUDE"), "no ALTITUDE");
  // Proves ALR-080.
  expect(lineSaid("ft below 4,500"), "the line never said how far below 4,500");
  expect(speaker.count("ALTITUDE") == 1, "ALTITUDE said %d times", int(speaker.count("ALTITUDE")));
  expect(!alerts.text, "%s still up, back at 4,500", alerts.text ? alerts.text : "");
}
// GPS lost in cruise on a leg: the notice once, then the DR chip and the strip saying how long and how
// far the position may be out. Then it comes back: terrain alerting says it works again, and the chips go.
void gpsLostCruise() {
  Waypoint olm = navaid("OLM");
  double lat, lon;
  offset(olm.latitude, olm.longitude, 5, 15 * 1852, 0, lat, lon);
  startAirborne("std-gps-cruise", lat, lon, 4000, 185);
  plan.count = 0;
  flyDirect(olm, -1);
  pilot.byTrack = true;
  pilot.heading = 185;
  fly(20);
  note("FAULT", "GPS lost");
  simSensors.faults.gps = true;
  fly(8);
  snap("lost");
  fly(60);
  snap("reckoning");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  expect(everAlert("GPS LOST"), "no GPS LOST");
  // Proves ALR-090.
  expect(lineSaid("Position by dead reckoning"), "the line never said the position is reckoned");
  // Proves ALR-089, SNS-049.
  expect(speaker.count("GPS LOST") == 1, "GPS LOST said %d times", int(speaker.count("GPS LOST")));
  // Proves part of ALR-019, SNS-051.
  expect(fabsf(secondsShown("GPS LOST") - 8) < .3f, "GPS LOST on screen %.1f s, not a notice's 8",
         secondsShown("GPS LOST"));
  // Proves ALR-093.
  expect(shownAs("TERRAIN N/A", "caution"), "TERRAIN N/A not a caution: %s", alertsShown().c_str());
  // Proves ALR-094.
  // At 4,000 ft the laser has no return, and the line is the cause alone.
  expect(lineUnder("TERRAIN N/A", "No GPS position or track"), "TERRAIN N/A's line never gave the cause alone");
  expect(!alerts.text, "%s still up a minute on", alerts.text ? alerts.text : "");
  expect(shown.placeSource == PositionSource::DeadReckoning, "not on dead reckoning");
  note("FAULT", "GPS back");
  simSensors.faults.gps = false;
  fly(60, [] { return alerts.text && !strcmp(alerts.text, "TERRAIN AVAILABLE"); });
  snap("back");
  fly(20);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  expect(everAlert("TERRAIN AVAILABLE"), "terrain alerting never said it works again");
  // Proves ALR-113.
  expect(lineSaid("Terrain and obstacle alerts back"), "TERRAIN AVAILABLE without its line");
  // Proves ALR-112.
  expect(shownAs("TERRAIN AVAILABLE", "advisory"), "TERRAIN AVAILABLE not an advisory: %s",
         alertsShown().c_str());
  expect(shown.placeSource == PositionSource::Gps && terrainNotice.state == TerrainNotice::Available,
         "the position or terrain alerting not back");
}

// Down to 800 ft over Possession Sound on the way in to Paine Field from the north, whose runways are 600 ft
// up on a bluff: 800 ft over the water, which the look-ahead is content with, and under 200 ft over the
// runway with 5 NM to go. TOO LOW, by the height over the runway, said once; gone in the climb.
// Proves part of ALR-172.
void tooLow() {
  startAt("std-too-low", 48.045, -122.300, 1500, 180);
  pilot.heading = 176;
  pilot.altitudeFt = 790;
  pilot.rateFpm = 600;
  note("PILOT", "descends to 790 ft, 8 NM north of a field 600 ft up");
  fly(240, [] { return alerts.text && !strcmp(alerts.text, "TOO LOW"); });
  float nm = alerts.lowNm, ft = alerts.lowFt;
  std::string before = alertsShown();
  bool first = before.rfind("TOO LOW", 0) == 0 && before.find(',') == std::string::npos;
  fly(3);
  snap("low");
  note("PILOT", "climbs to 1,400 ft");
  pilot.altitudeFt = 1400;
  pilot.rateFpm = 700;
  fly(60, [] { return !alerts.text; });
  fly(20);
  printf("%-14s alerts: %s; TOO LOW %.1f NM out, %.0f ft\n", name.c_str(), alertsShown().c_str(), nm, ft);
  expect(everAlert("TOO LOW"), "no TOO LOW");
  expect(first, "another alert before it: %s", alertsShown().c_str());
  expect(nm > 4 && nm <= 5.1f && ft > 100 && ft < 300, "judged at %.1f NM and %.0f ft", nm, ft);
  expect(lineSaid("ft over the runway " DOT), "the line never said the height over the runway");
  expect(speaker.count("TOO LOW") == 1, "said %d times", int(speaker.count("TOO LOW")));
  expect(!alerts.text, "%s still up in the climb", alerts.text ? alerts.text : "");
  expect(!flight.crashed, "crashed");
}

}  // namespace standards

template <class Add>
void standardFlights(Add add) {
  using namespace standards;
  add("std-bank-angle", bankAngle);
  add("std-pitch-high", pitchHigh);
  add("std-pitch-low", pitchLow);
  add("std-altitude", altitudeDrift);
  add("std-gps-cruise", gpsLostCruise);
  add("std-too-low", tooLow);
}
