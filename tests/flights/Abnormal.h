// Abnormal: flown by tests/Flights.cpp. Sensors failing at the worst moments, a wrong altimeter
// setting in the mountains, the engine stopping, and the edges of the envelope, each flown by a pilot
// who flies by the panel. What matters is what the pilot sees and hears, in what order, and whether
// the guidance stays honest once something it steers by is gone.

namespace abnormal {

// Airborne at an altitude above sea level rather than over the ground, settled, hand flown.
// In the air at a true altitude, settled; `seaLevelPa` is the day's pressure at sea level, the standard's
// unless given, and the air `isaC` warmer than standard.
void startAt(const char* flightName, double lat, double lon, float mslFt, float trueHeading,
             float seaLevelPa = NAN, float isaC = 0) {
  begin(flightName);
  Mount kept = mount;
  mount = Mount{};
  startSim(lat, lon, 1000, trueHeading);
  if (isfinite(seaLevelPa)) flight.seaLevelPa = seaLevelPa;
  flight.isaDeviation = isaC;
  simMoved();  // As the panel's own jump: nothing learned at the last flight's place (its altimeter check)
               // stays.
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
  // The settling above dropped the aircraft to its altitude: whatever the director made of that jump (an escape,
  // armed whatever is set) is not part of the flight, as the panel's own jump ends it.
  director.disengage();
  t0 = millis() * .001f;
}
// How many times an alert came on, for stutter.
int onsets(const char* text) {
  int n = 0;
  for (auto& e : events)
    if (e.kind == "ALERT" && e.what.rfind(text, 0) == 0 && e.what[strlen(text)] == ' ') n++;
  return n;
}
// The ILS Z 16R at Paine, flown on the director from `nm` out on its final, on the path.
bool onPaineFinal(const char* flightName, float nm, float seaLevelPa = NAN) {
  RunwayEnd r = runway("KPAE", "16R");
  double lat, lon;
  offset(r.latitude, r.longitude, r.trueCourse, -nm * 1852, 0, lat, lon);
  float pathFt = r.elevationFt + 50 + nm * 6076 * tanf(3 * 0.0174533f);
  startAt(flightName, lat, lon, pathFt, r.trueCourse, seaLevelPa);
  destination = r;
  int k = findApproach("KPAE", "ILS Z RWY 16R");
  expect(k >= 0, "no ILS Z RWY 16R at KPAE");
  if (k < 0) return false;
  int choices = joinChoices(browsed.approaches[k]), pick = 0;
  for (int c = 0; c < choices; c++)
    if (!strcmp(joinName(browsed, browsed.approaches[k], c), "Vectors to final")) pick = c;
  expect(flyApproach(unsigned(k), pick), "the approach would not start");
  pilot.task = Pilot::Director;
  pilot.speedKt = 90;
  pilot.rwy = r;
  fly(3);
  return true;
}
// Below the minimums with the runway in sight, the pilot lands; else goes on.
bool landWhenBelowMinimums(float seconds) {
  fly(seconds, [] { return flown.guide.belowMinimums; });
  if (!flown.guide.belowMinimums) return false;
  pilot.task = Pilot::Land;
  fly(200, [] { return flight.wheels && flight.ias < 20; });
  return flight.wheels;
}

// ---- Sensors failing --------------------------------------------------------------------------

// The GPS falls silent four miles out on an ILS: the approach's guidance comes from the position, so
// the director must say it has lost the path, not fly a dead-reckoned one into the ground unannounced.
void gpsLostOnFinal() {
  if (!onPaineFinal("abn-gps-final", 7)) return;
  traceEvery = 5;
  fly(80, [] { return guideAlong(leg, shown.latitude, shown.longitude).nm < 4.5f; });
  note("FAULT", "GPS receiver silent");
  simSensors.faults.gps = true;
  fly(3);
  expect(director.vertical == FlightDirector::Glidepath, "the path went with a dropout's few seconds");
  fly(5);
  snap("lost-8s");
  // The path is gone and the bars hold the altitude: no descent on a reckoned position.
  expect(director.vertical == FlightDirector::Altitude && approachPathLost(),
         "the director still flies a path (%s)", director.verticalName());
  float held = shownAlt();
  fly(30);
  snap("lost-38s");
  expect(fabsf(shownAlt() - held) < 120, "the bars left the held altitude: %.0f ft to %.0f ft", held,
         shownAlt());
  // The pilot goes around: the missed approach is flown on the reckoned course.
  act(ApproachGoAround, 0);
  pilot.task = Pilot::Director;
  fly(60);
  snap("missed");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  expect(everAlert("GPS LOST"), "GPS LOST never showed");
  // Proves ALR-090.
  expect(lineUnder("GPS LOST", "Approach path withdrawn"),
         "GPS LOST's line never said the approach's path is withdrawn");
  // Proves ALR-094.
  // TERRAIN N/A's line holds still. Near 2,000 ft the laser's return comes and goes several times a second,
  // and the line said "laser below" and dropped it with each: 34 times in 7 s.
  int lines = 0;
  for (auto& e : events) lines += e.kind == "DETAIL" && e.what.rfind("No GPS position or track", 0) == 0;
  expect(everAlert("TERRAIN N/A") && lines >= 1 && lines <= 3, "TERRAIN N/A's line changed %d times", lines);
  expect(flown.guide.missed && truthAgl() > 1500, "not climbing away on the missed approach: %.0f ft",
         truthAgl());
  expect(!flight.crashed, "crashed");
}
void gpsJammedOnFinal() {
  if (!onPaineFinal("abn-jam-final", 7)) return;
  traceEvery = 5;
  fly(80, [] { return guideAlong(leg, shown.latitude, shown.longitude).nm < 4.5f; });
  note("FAULT", "GPS jammed");
  simSensors.faults.jammed = true;
  fly(8);
  snap("jammed-8s");
  landWhenBelowMinimums(120);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  // Proves part of SNS-050.
  expect(everAlert("GPS INTERFERENCE"), "GPS INTERFERENCE never showed");
  expect(!flight.crashed, "crashed");
}
// Jammed in a turn in the valley north of Pitt Meadows, the ridges either side.
void gpsJammedInValleyTurn() {
  startAt("abn-jam-valley", 49.300, -122.620, 2500, 15);
  pilot.heading = north.shown(60);
  pilot.altitudeFt = 2500;
  traceEvery = 10;
  fly(10);
  note("FAULT", "GPS jammed");
  simSensors.faults.jammed = true;
  fly(60);
  snap("jammed-60s");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  expect(everAlert("GPS INTERFERENCE"), "GPS INTERFERENCE never showed");
  // The look-ahead is blind without a fix; the laser sees the valley floor rise to the wall and says so,
  // the caution before the warning, and the pilot who climbs at the warning clears it.
  float caution = firstAt("ALERT", "TERRAIN ("), warning = firstAt("ALERT", "PULL UP");
  expect(caution < warning && !flight.crashed, "TERRAIN at %.1f s, PULL UP at %.1f s, %s", caution, warning,
         flight.crashed ? "hit the ground" : "clear");
  // A system's state never cuts off a phrase: "Terrain" is heard whole.
  for (auto& e : events)
    expect(!(e.kind == "SAYS" && e.what.find("cuts in") != std::string::npos &&
             (e.what.find("N/A") != std::string::npos || e.what.find("GPS") != std::string::npos)),
           "%s at %.1f s", e.what.c_str(), e.s);
}
// The attitude sensor fails in a climbing turn after take-off.
void attitudeFailsClimbingTurn() {
  startOnRunway("abn-att-climb", "KBFI", "14R");
  simSensors.podHasGyro = false;  // The panel's own sensor the only one.
  pilot.task = Pilot::Takeoff;
  pilot.heading = north.shown(pilot.rwy.trueCourse);
  fly(90, [] { return truthAgl() > 600; });
  pilot.task = Pilot::Hand;
  pilot.pitchForSpeed = true;
  pilot.speedKt = aircraft.vyKt;
  pilot.throttle = 1;
  pilot.heading = north.shown(pilot.rwy.trueCourse - 120);
  fly(8);
  note("FAULT", "attitude sensor silent");
  simSensors.faults.attitude = true;
  fly(4);
  snap("failed-4s");
  fly(30);
  snap("failed-34s");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  expect(!flight.crashed, "crashed");
}
// The pitot ices in the climb: the airspeed bleeds away and the pilot, flying it, lowers the nose.
void pitotIcesInClimb() {
  startOnRunway("abn-pitot-climb", "KBFI", "14R");
  // The iced pitot reads up to 25 kt low before IAS DISAGREE: a gap of 25 kt for 3 s is the rule, so a shear
  // is not taken for a failed pitot (alerting.md). The truth monitor sees the airspeed 16 kt out unflagged.
  allow("truth ias");
  pilot.task = Pilot::Takeoff;
  pilot.heading = north.shown(pilot.rwy.trueCourse);
  fly(90, [] { return truthAgl() > 1500; });
  pilot.task = Pilot::Hand;
  pilot.pitchForSpeed = true;
  pilot.speedKt = aircraft.vyKt;
  pilot.throttle = 1;
  traceEvery = 5;
  note("FAULT", "pitot iced");
  simSensors.faults.pitot = true;
  float icedAt = now_s();
  // The pilot chases the airspeed, as anyone would, until the panel says it is not to be believed.
  fly(30, [] { return alerts.text && !strcmp(alerts.text, "IAS DISAGREE"); });
  float toldAt = now_s();
  float tapeKt = shown.ias ? shown.iasKt : NAN;  // What the tape read as it was doubted.
  snap("iced");
  // Then pitch and power, the drill: 7 degrees and full power to the cruise height, then 2 degrees and 65%.
  note("PILOT", "flies pitch and power");
  pilot.task = Pilot::Stunt;
  pilot.stunt = [](float) {
    bool climbing = truthAgl() < 3000;
    flight.commandPitch = climbing ? 7 : 2;
    flight.commandBank = 0;
    flight.throttle = climbing ? 1 : .65f;
  };
  fly(150);
  snap("pitch-power");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  // Proves ALR-064.
  // Proves part of ALR-066, SNS-109.
  expect(toldAt - icedAt < 12, "IAS DISAGREE %.0f s after the pitot iced", toldAt - icedAt);
  // Proves ALR-140.
  // Proves part of ALR-146.
  expect(!everAlert("STALL"), "a STALL warning from an iced pitot, %.0f kt true", flight.ias);
  expect(!everAlert("OVERSPEED") && !everAlert("CAUTION SPEED"), "a speed warning from an iced pitot");
  // Proves part of ALR-146.
  expect(alerts.iasDisagree, "IAS DISAGREE cleared with the pitot still iced");
  // Proves ALR-064.
  expect(shownAs("IAS DISAGREE", "caution"), "IAS DISAGREE not a caution: %s", alertsShown().c_str());
  // Proves ALR-065.
  // What GPS and the wind say is a speed to fly by: within 15 kt of the true one as the line came up.
  const Event* line = lineUnder("IAS DISAGREE", "GPS and wind say # kt " DOT " fly pitch and power");
  expect(line && fabsf(atof(line->what.c_str() + strlen("GPS and wind say ")) - line->iasKt) < 15,
         "IAS DISAGREE's line: %s, at %.0f kt", line ? line->what.c_str() : "never what GPS and the wind say",
         line ? line->iasKt : flight.ias);
  // Proves part of ALR-019.
  expect(fabsf(secondsShown("IAS DISAGREE") - 8) < .3f, "IAS DISAGREE on screen %.1f s, not a notice's 8",
         secondsShown("IAS DISAGREE"));
  // Proves ALR-140, ALR-163.
  // Proves part of ALR-146.
  // The iced reading falls through the stall speed in its first seconds, before it is far enough out to be
  // doubted: AIRSPEED LOW then is fair. Once doubted the caution is dropped, short of the 3 s it is kept
  // otherwise, and stays away while the tape reads less and less, well under the stall speed.
  expect(onsets("AIRSPEED LOW") == 1 && secondsShown("AIRSPEED LOW") < 3 && tapeKt < aircraft.stallKt,
         "AIRSPEED LOW came %d times from the iced pitot, %.1f s in all; the tape read %.0f kt when doubted",
         onsets("AIRSPEED LOW"), secondsShown("AIRSPEED LOW"), tapeKt);
  expect(!flight.crashed, "crashed");
}
// The pod's static port blocks on a descent on the director: the altimeter stops.
void staticBlocksOnDescent() {
  startAt("abn-static-desc", 47.700, -122.300, 6000, 0);
  // The pod is an MK1-B: its one static line feeds both airspeed sensors' low ports as well as the static
  // sensor. Blocked in a descent, the airspeed reads faster by the pressure the aircraft has descended through,
  // 6 kt out after 5 s and IAS DISAGREE 10 s later, at 20 kt (asked for below). Until then nothing flags it.
  traceEvery = 10;
  director.engage(directorInputs());
  director.setAltitude(2500);
  director.setRate(700);
  director.selectAltitude(directorInputs(), false);
  pilot.task = Pilot::Director;
  fly(30);
  allow("truth ias");
  note("FAULT", "pod static blocked");
  simSensors.faults.podStatic = true;
  fly(240, [] { return truthAgl() < 800; });
  snap("blocked");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  // Proves part of SNS-108.
  // GPS altitude's change says the pod's port is the stuck one: the cabin's reading takes the tape, the
  // director descends on it as selected, and the pilot is told once.
  expect(everAlert("ALT DISAGREE") && staticVote.podStuck, "the stuck port not found");
  // Proves ALR-082.
  // Proves part of SNS-025.
  expect(shownAs("ALT DISAGREE", "caution") && speaker.count("ALT DISAGREE") == 1,
         "ALT DISAGREE not a caution said once: said %d times, %s", int(speaker.count("ALT DISAGREE")),
         alertsShown().c_str());
  // The same line is under both airspeed sensors: the airspeed it spoils is found against GPS and the wind.
  expect(everAlert("IAS DISAGREE"), "the airspeed read against a blocked static line was not doubted");
  // Proves part of ALR-083.
  expect(lineUnder("ALT DISAGREE", "GPS sides with the cabin " DOT " cabin static in use"),
         "ALT DISAGREE's line never said which port GPS altitude sides with");
  // Proves part of ALR-019.
  expect(fabsf(secondsShown("ALT DISAGREE") - 8) < .3f, "ALT DISAGREE on screen %.1f s, not a notice's 8",
         secondsShown("ALT DISAGREE"));
  expect(fabsf(shownAlt() - flight.altitude / flight.foot) < 100, "the tape reads %.0f ft, truth %.0f",
         shownAlt(), flight.altitude / flight.foot);
  // Until GPS has moved 150 ft the director chases the stuck tape and the nose goes down: a PITCH LOW then
  // is fair; after the port is found, nothing more.
  float foundAt = firstAt("ALERT", "ALT DISAGREE");
  for (auto& e : events)
    expect(!(e.kind == "ALERT" && e.s > foundAt &&
             (e.what.rfind("PITCH LOW", 0) == 0 || e.what.rfind("TERRAIN", 0) == 0)),
           "%s at %.0f s, after the stuck port was found", e.what.c_str(), e.s);
  expect(!flight.crashed, "crashed");
}
void podLinkLost() {
  if (!onPaineFinal("abn-link-final", 7)) return;
  traceEvery = 10;
  fly(30);
  note("FAULT", "pod link lost");
  simSensors.faults.link = true;
  fly(10);
  snap("lost");
  bool landed = landWhenBelowMinimums(400);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  expect(!flight.crashed && landed, "did not land: crashed %d", flight.crashed);
  // The approach goes on without the pod: its path is from GPS, the height calls from GPS height.
  expect(everAlert("MINIMUMS") && everAlert("500 FT"), "approach calls missing without the pod");
  // Proves ALR-067.
  expect(shownAs("POD LOST", "caution"), "POD LOST not a caution: %s", alertsShown().c_str());
  // Proves part of ALR-019.
  expect(fabsf(secondsShown("POD LOST") - 8) < .3f, "POD LOST on screen %.1f s, not a notice's 8",
         secondsShown("POD LOST"));
  // Proves ALR-102.
  expect(lineUnder("500 FT", "GPS height over the runway"),
         "500 FT's line never said the height is GPS's, over the runway");
}
void laserStopsLow() {
  if (!onPaineFinal("abn-laser-final", 3)) return;
  fly(60, [] { return truthAgl() < 300; });
  note("FAULT", "laser silent");
  simSensors.faults.laser = true;
  fly(4);
  snap("stopped");
  landWhenBelowMinimums(100);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  expect(!flight.crashed && flight.wheels, "did not land");
}

// ---- A wrong altimeter ------------------------------------------------------------------------
// The day's pressure is lower than the setting, so the altimeter reads `errorFt` high: the aircraft
// is lower than it shows. Hand flown level at an indicated 3,500 ft up the valley toward Golden Ears.
// The day's pressure `errorFt` of the standard atmosphere under 29.92, which the altimeter is left at.
float pressureLowBy(float errorFt) {
  return 101325 * powf(1 - 2.25577e-5f * errorFt * flight.foot, 5.25588f);
}
void wrongAltimeter(const char* flightName, float errorFt) {
  startAt(flightName, 49.215, -122.690, 3500, 36, pressureLowBy(errorFt));
  pilot.altitudeFt = 3500;  // As shown: the aircraft is truly lower by the error.
  traceEvery = 15;
  fly(240);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  float toldAt = firstAt("ALERT", "CHECK ALTIMETER"), limit = gpsAltitudeCheck.limitFt;
  // Proves SNS-151.
  // 3,300 ft over the field on a standard day measured by the SHT41, the budget is 35 ft, twice the
  // receiver's 8 ft, and 15 °C of the column's temperature, 5 % of the height: about 190 ft. Over it the
  // setting is told at the first judgement; under it nothing is said.
  expect(limit > 150 && limit < 260, "the budget at 3,300 ft over the field is %.0f ft", limit);
  if (errorFt > 1.15f * limit)
    expect(toldAt < 40, "CHECK ALTIMETER %s", isfinite(toldAt) ? fmt("at %.0f s", toldAt) : "never");
  else if (errorFt < .85f * limit)
    expect(!isfinite(toldAt), "CHECK ALTIMETER for %.0f ft at 3,300 ft over the field", errorFt);
  // Proves SNS-158.
  // Aloft a GPS setting is good only to the budget, more than 0.10 inHg: how far off, and no setting.
  expect(!gpsAltitudeCheck.suggested, "GPS suggested %d at 3,300 ft over the field", gpsAltitudeCheck.suggested);
  // Whatever the setting, the terrain alerts work on, from GPS altitude.
  expect(!everAlert("TERRAIN N/A"), "TERRAIN N/A for an altimeter %.0f ft off", errorFt);
  expect(!flight.crashed, "crashed");
}
void wrongAltimeter100() {
  wrongAltimeter("abn-baro-100", 100);
}
void wrongAltimeter300() {
  wrongAltimeter("abn-baro-300", 300);
}
void wrongAltimeter1000() {
  wrongAltimeter("abn-baro-1000", 1000);
}
// The same on the ILS at Paine: the path is flown on the altimeter, so the aircraft is low on it by the
// error. Near the field the budget is tight: told before the minimums, the pilot sets what the card
// suggests, or with none offered the setting the tower gives, and lands.
void wrongAltimeterOnApproach(const char* flightName, float errorFt) {
  if (!onPaineFinal(flightName, 6, pressureLowBy(errorFt))) return;
  traceEvery = 10;
  fly(300,
      [] { return flown.guide.belowMinimums || (alerts.text && !strcmp(alerts.text, "CHECK ALTIMETER")); });
  float toldAt = firstAt("ALERT", "CHECK ALTIMETER");
  float hatFt = flight.altitude / flight.foot - destination.elevationFt;
  note("PILOT",
       fmt("%s at %.0f ft over the runway", isfinite(toldAt) ? "told" : "minimums, not told", hatFt));
  snap("told");
  if (isfinite(toldAt)) {
    // The day's setting, as the tower gives it: the standard's less the error.
    int tower = int(lroundf(2992 * flight.seaLevelPa / 101325));
    setBaro(gpsAltitudeCheck.suggested ? gpsAltitudeCheck.suggested : tower);
    note("PILOT", fmt("sets %d.%02d%s", baroSetting / 100, baroSetting % 100,
                      gpsAltitudeCheck.suggested ? " as GPS suggests" : " from the tower"));
  }
  bool landed = landWhenBelowMinimums(300);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  float minimumsAt = firstAt("ALERT", "MINIMUMS");
  expect(toldAt < minimumsAt || (isfinite(toldAt) && !isfinite(minimumsAt)),
         "CHECK ALTIMETER at %.0f s, the minimums at %.0f s", toldAt, minimumsAt);
  expect(landed && !flight.crashed, "did not land");
}
void wrongAltimeterApproach100() {
  wrongAltimeterOnApproach("abn-baro-app-100", 100);
}
void wrongAltimeterApproach300() {
  wrongAltimeterOnApproach("abn-baro-app-300", 300);
}

// ---- A wrong setting on a cold or a hot day -------------------------------------------------------
// Hand flown at 2,000 ft over the Fraser Valley, west toward Langley, on a day `isaC` off standard. For
// two minutes the setting is the day's: the altimeter reads off GPS by the temperature alone (a cold day
// high by about 7 %, a hot day low), and nothing is said. Then the pilot dials a setting 0.30 inHg off the
// way the temperature hides: low on a cold day, high on a hot one, so the altimeter and GPS are no further
// apart than the temperature alone put them, and an uncorrected comparison would not see it.
void settingOnDay(const char* flightName, float isaC) {
  int off = isaC < 0 ? -30 : 30;
  startAt(flightName, 49.15, -122.45, 2000, 270, NAN, isaC);
  traceEvery = 15;
  fly(120);
  float rightFt = gpsAltitudeCheck.differenceFt, dev = gpsAltitudeCheck.deviationC;
  note("PILOT", fmt("right setting: GPS less the altimeter %+.0f ft, %+.0f C off standard", rightFt, dev));
  snap("right");
  // Proves SNS-149.
  // The SHT41's still air, taken for the column: the day's deviation, and the temperature alone puts GPS
  // and the altimeter apart, which is not told.
  expect(fabsf(dev - isaC) < 3, "the deviation taken is %+.1f C on a day %+.0f C off", dev, isaC);
  expect(fabsf(rightFt) > 80 && (rightFt < 0) == (isaC < 0), "GPS less the altimeter %+.0f ft on a day %+.0f C off",
         rightFt, isaC);
  // Proves SNS-151.
  expect(!everAlert("CHECK ALTIMETER"), "CHECK ALTIMETER with the day's setting, %+.0f C off standard", isaC);
  setBaro(baroSetting + off);
  note("PILOT", fmt("sets %d.%02d, 0.30 inHg %s", baroSetting / 100, baroSetting % 100, off < 0 ? "low" : "high"));
  pilot.altitudeFt = shownAlt();
  fly(90);
  float wrongFt = gpsAltitudeCheck.differenceFt;
  printf("%-14s right %+.0f ft, 0.30 off %+.0f ft apart, limit %.0f, steady %+.0f\n", name.c_str(), rightFt, wrongFt,
         gpsAltitudeCheck.limitFt, gpsAltitudeCheck.steadyFt);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  snap("wrong");
  // The temperature hides it: GPS and the altimeter are closer than with the right setting's 280 ft alone.
  expect(fabsf(wrongFt) < 250, "GPS and the altimeter %+.0f ft apart: the temperature did not hide the setting",
         wrongFt);
  // Proves SNS-151.
  float toldAt = firstAt("ALERT", "CHECK ALTIMETER");
  expect(isfinite(toldAt) && toldAt < 165, "CHECK ALTIMETER %s for 0.30 inHg off on a day %+.0f C off",
         isfinite(toldAt) ? fmt("at %.0f s", toldAt) : "never", isaC);
  expect(lineUnder("CHECK ALTIMETER", off < 0 ? "Reads # ft low" : "Reads # ft high"),
         "CHECK ALTIMETER's line did not say the altimeter reads %s", off < 0 ? "low" : "high");
  expect(!flight.crashed, "crashed");
}
void coldDaySetting() {
  settingOnDay("abn-baro-cold", -25);
}
void hotDaySetting() {
  settingOnDay("abn-baro-hot", 25);
}

// ---- A static sensor drifting --------------------------------------------------------------------
// Level at 3,000 ft over Puget Sound with the day's setting. After two minutes the pod's BMP585 starts to
// drift, 30 ft a minute, for eight: the altimeter, on the pod's port, ends 240 ft high, which GPS alone
// would take for a setting 0.25 inHg off. The tape's own hand-over follows a drift this slow and never
// says ALT DISAGREE; the two sources' learned difference finds it, and the setting is not judged while
// they are apart.
void staticDrift() {
  startAt("abn-baro-drift", 47.80, -122.45, 3000, 180);
  // The tape reads the drifting port: past 60 ft of drift the truth monitor sees it wrong, and nothing flags it
  // (sensors.md, Gaps).
  allow("truth alt");
  traceEvery = 30;
  fly(120);
  expect(staticPair.compared() && !staticPair.apart && gpsAltitudeCheck.why == GpsAltitudeCheck::Judging,
         "before the drift: the two statics %s, the setting %s", staticPair.compared() ? "compared" : "not compared",
         gpsAltitudeCheck.why == GpsAltitudeCheck::Judging ? "judged" : "not judged");
  note("FAULT", "pod static drifting 30 ft a minute");
  float startS = millis() * .001f, apartAt = NAN;
  fly(480, [&] {
    float minutes = (millis() * .001f - startS) / 60;
    // 30 ft a minute of pressure altitude, in pascals at 3,000 ft (0.30 ft a pascal).
    simSensors.faults.podDriftPa = 30 * minutes / (StaticPair::feetPerHpa(shownAlt()) * .01f);
    if (staticPair.apart && !isfinite(apartAt)) apartAt = minutes;
    return false;
  });
  printf("%-14s apart after %.1f min, the altimeter %+.0f ft off GPS, %s\n", name.c_str(), apartAt,
         -gpsAltitudeCheck.differenceFt, gpsAltitudeCheck.why == GpsAltitudeCheck::StaticsApart ? "not judged" : "judged");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  snap("drifted");
  // Proves SNS-155.
  expect(isfinite(apartAt) && apartAt < 3, "the statics apart %s", isfinite(apartAt) ? fmt("after %.1f min", apartAt) : "never");
  // Proves SNS-154.
  expect(gpsAltitudeCheck.why == GpsAltitudeCheck::StaticsApart, "the setting judged with a static drifting 240 ft");
  expect(!everAlert("CHECK ALTIMETER"), "CHECK ALTIMETER for a drifting static: %s", alertsShown().c_str());
  expect(!everAlert("ALT DISAGREE"), "ALT DISAGREE for a drift of 30 ft a minute: the hand-over found it");
  expect(!flight.crashed, "crashed");
}

// ---- GPS degrading -----------------------------------------------------------------------------
// Level at 3,000 ft over Puget Sound with the day's setting. After two minutes the receiver loses all but
// 5 satellites, its PDOP 4.5, and its height wanders 100 ft a minute high for four minutes, while it states
// 40 ft. A comparison that took it at its word would tell a setting 400 ft low. Then the sky comes back.
void gpsDegrading() {
  startAt("abn-baro-gps", 47.80, -122.45, 3000, 180);
  traceEvery = 30;
  fly(120);
  note("FAULT", "GPS down to 5 satellites, its height wandering");
  simSensors.faults.gpsPoor = true;
  float startS = millis() * .001f;
  bool few = false;
  bool judged = false;
  fly(240, [&] {
    simSensors.faults.gpsHighFt = 100 * (millis() * .001f - startS) / 60;
    few |= gpsAltitudeCheck.why == GpsAltitudeCheck::FewSatellites;
    judged |= gpsAltitudeCheck.why == GpsAltitudeCheck::Judging && millis() * .001f - startS > 2;
    return false;
  });
  snap("poor");
  printf("%-14s GPS %+.0f ft off the altimeter, %s\n", name.c_str(), gpsAltitudeCheck.differenceFt,
         judged ? "judged" : "not judged");
  // Proves SNS-153.
  expect(!judged, "the setting judged on 5 satellites");
  expect(few, "never not judged for the satellites");
  expect(gpsAltitudeCheck.differenceFt > 300, "GPS only %+.0f ft off: the fault did not reach the check",
         gpsAltitudeCheck.differenceFt);
  expect(!everAlert("CHECK ALTIMETER"), "CHECK ALTIMETER on a degraded GPS: %s", alertsShown().c_str());
  expect(!gpsAltitudeCheck.suggested, "a setting suggested on a degraded GPS");
  note("FAULT", "the sky back");
  simSensors.faults.gpsPoor = false;
  simSensors.faults.gpsHighFt = 0;
  fly(90);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  expect(gpsAltitudeCheck.why == GpsAltitudeCheck::Judging, "the setting not judged again with the sky back");
  expect(!everAlert("CHECK ALTIMETER"), "CHECK ALTIMETER once the sky came back: %s", alertsShown().c_str());
  expect(!flight.crashed, "crashed");
}

// ---- The engine stops ---------------------------------------------------------------------------
inline float trueTrackNow() {
  return fmodf(atan2f(flight.groundEast(), flight.groundNorth()) / flight.rad + 360, 360);
}
// The engine stops; three seconds later the pilot opens Emergency and takes the best field, follows
// the bars at best glide, and lands there by eye.
void engineFailure(const char* flightName, double lat, double lon, float mslFt, float trueHeading,
                   bool mustMake) {
  startAt(flightName, lat, lon, mslFt, trueHeading);
  traceEvery = 20;
  fly(10);
  note("FAULT", "engine stopped");
  pilot.engineFailed = true;
  pilot.task = Pilot::Hand;
  pilot.pitchForSpeed = true;
  pilot.speedKt = aircraft.glideKt;
  fly(3);
  act(OpenEmergency, 0);
  fly(1);
  snap("emergency");
  glide::Panel& p = *glide::panel;
  expect(page == Emergency && p.offer[0] != glide::noAirport, "no field offered");
  if (p.offer[0] == glide::noAirport) return;
  Waypoint w = airportWaypoint(p.offer[0]);
  note("PILOT", std::string("glides to ") + w.ident);
  glideTo(w);
  page = Instrument;
  pilot.task = Pilot::Director;
  fly(3);
  snap("declared");
  // Down to the field, what the glide says on the way: each notice, and the margin every 30 s.
  static Waypoint field;
  field = w;
  bool madeField = false;
  std::string said = p.notice;
  float nextMargin = 0;
  auto nmToField = [] {
    return float(hypot(metresNorth(field.latitude, simLatitudeNow()),
                       metresEast(field.latitude, field.longitude, simLongitudeNow())) /
                 1852);
  };
  for (int i = 0; i < 1500 && !flight.crashed; i++) {
    fly(1);
    if (said != p.notice && (said = p.notice).size()) note("GLIDE", said);
    if (now_s() >= nextMargin) {
      nextMargin += 30;
      note("GLIDE", fmt("%.1f NM to %s, %s ft to spare as shown", nmToField(), field.ident,
                        isfinite(p.spareFt) ? thousands(lroundf(p.spareFt)) : "-"));
    }
    // The field made: over it, low enough to fly the landing (by eye, not by this pilot's sums).
    if (nmToField() < 1.5f && flight.altitude / flight.foot - field.elevationFt < 1000) {
      note("GLIDE", fmt("%s made: %.1f NM out, %.0f ft over it", field.ident, nmToField(),
                        flight.altitude / flight.foot - field.elevationFt));
      madeField = true;
      break;
    }
    if (truthAgl() < 400) break;
  }
  if (!madeField) {
    // Short of the field: a field ahead, the flattest stretch within 60 degrees of the track that a
    // glide reaches, at best glide and a flare.
    RunwayEnd r;
    float bestSlope = 1e9;
    for (float turn = -60; turn <= 60; turn += 10) {
      float course = fmodf(trueTrackNow() + turn + 360, 360), worst = 0, was = NAN;
      double sLat = 0, sLon = 0;
      for (int m = 600; m <= 2400; m += 50) {
        double lat, lon;
        bool exact = true;
        offset(simLatitudeNow(), simLongitudeNow(), course, float(m), 0, lat, lon);
        float g = terrain::groundAt(lat, lon, exact);
        if (m == 600) sLat = lat, sLon = lon;
        if (isfinite(was)) worst = fmaxf(worst, fabsf(g - was) / 50);
        was = g;
      }
      if (worst + fabsf(turn) * .0005f >= bestSlope) continue;  // Straight ahead, other things equal.
      bestSlope = worst + fabsf(turn) * .0005f;
      r.latitude = sLat;
      r.longitude = sLon;
      r.trueCourse = course;
    }
    bool exact = true;
    r.elevationFt = terrain::groundAt(r.latitude, r.longitude, exact) / flight.foot;
    note("PILOT", fmt("picks a field %.0f deg off the track, %.0f%% slope at worst",
                      remainderf(r.trueCourse - trueTrackNow(), 360), bestSlope * 100));
    note("PILOT", "lands ahead");
    pilot.rwy = r;
    traceEvery = getenv("ABN_DEBUG") ? .5f : traceEvery;
    pilot.flareFt = 50;  // A glide comes down at a thousand feet a minute: the flare starts higher.
    pilot.task = Pilot::Land;
    pilot.answersWarnings = false;  // Committed: no engine to climb with.
    fly(240, [] { return flight.wheels && flight.ias < 20; });
  }
  snap(madeField ? "field-made" : "landed");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  expect(!flight.crashed, "crashed on the way to %s", w.ident);
  expect(madeField == mustMake, "%s %s", w.ident, madeField ? "made, out of reach as offered" : "not made");
  // Proves part of ALR-149.
  // No alert asks an engine-out aircraft to climb.
  expect(!everAlert("PULL UP"), "PULL UP while gliding");
}
// Over the Cascades by Snoqualmie Pass, the strip at Bandera in the valley below, 1.7 NM off with height to
// lose: the glide must stay over it, not fly on past it into the mountains.
void engineOutMountains() {
  engineFailure("abn-engine-mtn", 47.42, -121.55, 7500, 90, true);
}
// Over the prairie east of Regina at 2,600 ft: no field in reach. The landing is in a field ahead.
void engineOutFlat() {
  engineFailure("abn-engine-flat", 50.55, -103.90, 4800, 0, false);
  // Proves ALR-102.
  // No runway is near: the 500 ft called is over the ground.
  expect(lineUnder("500 FT", "GPS height over the ground"),
         "500 FT's line never said the height is GPS's, over the ground");
}

// ---- The envelope -------------------------------------------------------------------------------
// The recovery as taught: power to idle if fast, wings level, the nose lowered until the speed is back
// (1.3 times the stall), then the nose to the horizon and cruise power, hand flown from there.
void recover(float seconds) {
  note("PILOT", "recovers");
  pilot.answersWarnings = true;
  pilot.task = Pilot::Stunt;
  pilot.stunt = [](float) {
    flight.commandBank = 0;
    flight.throttle = flight.ias > aircraft.cautionKt - 10 ? 0 : 1;
    if (fabsf(flight.bank) > 30) return;  // Level the wings first.
    // The nose a few degrees over the flight path, unloading the wing, until the speed is back; then up
    // gently to the horizon as the path flattens.
    float path = atan2f(flight.vertical, fmaxf(1.f, flight.forward)) / flight.rad;
    flight.commandPitch = fminf(path + (flight.ias < aircraft.stallKt * 1.3f ? 3 : 8), 5);
  };
  fly(seconds, [] {
    return fabsf(flight.bank) < 5 && flight.ias > aircraft.stallKt * 1.3f &&
           flight.ias < aircraft.cautionKt && fabsf(truthVs()) < 500;
  });
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.altitudeFt = shownAlt();
  pilot.pitchCmd = flight.pitch;
  pilot.throttle = NAN;
  pilot.speedKt = 100;
  fly(15);
}
// A stunt flown with the controls held for `holdS`, then the recovery: wings level, the nose to the
// horizon, cruise power.
float stuntBank, stuntPitch, stuntThrottle;
void stunt(const char* flightName, double lat, double lon, float mslFt, float hdg, float bank, float pitch,
           float throttle, float holdS) {
  startAt(flightName, lat, lon, mslFt, hdg);
  pilot.task = Pilot::Stunt;
  pilot.answersWarnings = false;
  stuntBank = bank, stuntPitch = pitch, stuntThrottle = throttle;
  pilot.stunt = [](float) {
    flight.commandBank = stuntBank;
    flight.commandPitch = stuntPitch;
    flight.throttle = stuntThrottle;
  };
  for (float t = 0; t < holdS; t += 1) {
    fly(1);
    if (getenv("ABN_DEBUG"))
      printf("   dbg %.0f s ias %.1f shown %.1f slow %d flying %d agl %.0f text %s g %.2f\n", t, flight.ias,
             shown.iasKt, alerts.slow, alerts.flying, shown.agl.feet, alerts.text ? alerts.text : "-",
             alerts.heldLoad());
  }
  snap("held");
  recover(30);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
void spiralDive() {
  stunt("abn-spiral", 47.70, -122.30, 5000, 0, 60, -8, .7f, 25);
}
void overspeedDescent() {
  stunt("abn-overspeed", 47.70, -122.30, 8000, 0, 0, -12, 1, 40);
}
void noseHighSlow() {
  stunt("abn-nose-high", 47.70, -122.30, 5000, 0, 0, 25, .3f, 15);
}
void steepTurnLow() {
  stunt("abn-steep-low", 47.70, -122.30, 600, 0, 50, 6, 1, 25);
}
// After take-off, a climbing turn pulled too tight: the stall.
void stallClimbingTurn() {
  startOnRunway("abn-stall-turn", "KBFI", "14R");
  pilot.task = Pilot::Takeoff;
  pilot.heading = north.shown(pilot.rwy.trueCourse);
  // At 800 ft: the wing lets go at 48 kt sinking 2,000 fpm, and the recovery takes 450 ft. Pulled at 500 ft
  // it reached the ground once the climb was the manual's (SimValidation), as such a stall often does.
  fly(120, [] { return truthAgl() > 800; });
  pilot.task = Pilot::Stunt;
  pilot.answersWarnings = false;
  pilot.stunt = [](float) {
    flight.commandBank = 40;
    flight.commandPitch = 28;
    flight.throttle = 1;
  };
  fly(30, [] { return flight.stalled; });
  expect(flight.stalled, "never stalled");
  snap("stall");
  fly(2);
  recover(30);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  // Low airspeed in time to stop pulling: before the stall, at the stall speed for the turn's load.
  // Told before the wing let go (the pitch, or the speed for the turn's load), then the stall itself.
  float toldAt = fminf(firstAt("ALERT", "AIRSPEED LOW"), firstAt("ALERT", "PITCH HIGH")),
        stalledAt = firstAt("PILOT", "recovers") - 2;
  // No stall sensor: the pitch or the speed, within moments of the wing letting go.
  expect(toldAt < stalledAt + 1.5f, "the first caution at %.1f s, the stall at %.1f s", toldAt, stalledAt);
  // Proves ALR-136.
  expect(everAlert("STALL"), "the stall was never told");
  expect(!flight.crashed, "crashed");
}

}  // namespace abnormal

template <class Add>
void abnormalFlights(Add add) {
  using namespace abnormal;
  add("abn-gps-final", gpsLostOnFinal);
  add("abn-jam-final", gpsJammedOnFinal);
  add("abn-jam-valley", gpsJammedInValleyTurn);
  add("abn-att-climb", attitudeFailsClimbingTurn);
  add("abn-pitot-climb", pitotIcesInClimb);
  add("abn-static-desc", staticBlocksOnDescent);
  add("abn-link-final", podLinkLost);
  add("abn-laser-final", laserStopsLow);
  add("abn-baro-100", wrongAltimeter100);
  add("abn-baro-300", wrongAltimeter300);
  add("abn-baro-1000", wrongAltimeter1000);
  add("abn-baro-app-100", wrongAltimeterApproach100);
  add("abn-baro-app-300", wrongAltimeterApproach300);
  add("abn-baro-cold", coldDaySetting);
  add("abn-baro-hot", hotDaySetting);
  add("abn-baro-drift", staticDrift);
  add("abn-baro-gps", gpsDegrading);
  add("abn-engine-mtn", engineOutMountains);
  add("abn-engine-flat", engineOutFlat);
  add("abn-spiral", spiralDive);
  add("abn-overspeed", overspeedDescent);
  add("abn-nose-high", noseHighSlow);
  add("abn-steep-low", steepTurnLow);
  add("abn-stall-turn", stallClimbingTurn);
}
