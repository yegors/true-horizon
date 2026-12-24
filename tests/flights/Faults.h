// Every simulator fault (AirFeed.h, simFaultNames) but the link's holes, one flight each: what the panel says and shows of it,
// how soon, and that it is right again after. Each is flown the same way, by the truth and not by what is
// shown, so a wrong display cannot fly the aircraft somewhere the next fault's flight does not go: level,
// a 90 degree turn, a climb of 1,000 ft, then the fault taken away. The laser's are flown low over Lake
// Washington, inside its reach. The pod is an MK1-B (hardware/breakout-build): level is at 100 kt, past the
// range of its second airspeed sensor, and the climb at 84 kt is inside it.
//
// The truth monitors (Truth.h) run throughout. Where a fault shows something wrong and nothing can flag it,
// the flight says which figures and why (`wrong`), and they are judged again `rearm` seconds after the fault
// is gone: the recovery is the monitors' to prove.
namespace faults {
float targetHdg = 0, targetAltFt = 4000, trimPitch = 0, targetKt = 0;
void truthPilot(float) {
  float off = remainderf(targetHdg - flight.heading, 360);
  flight.commandBank = constrain(off * 1.5f, -25.f, 25.f);
  float altFt = flight.altitude / flight.foot, err = targetAltFt - altFt;
  flight.commandPitch = trimPitch + constrain(err * .03f - truthVs() * .004f, -6.f, 8.f);
  flight.throttle = err > 150 ? 1 : flight.cruiseThrottle;
  if (targetKt > 0) flight.throttle = constrain(flight.cruiseThrottle + (targetKt - flight.ias) * .05f, 0.f, 1.f);
}
void status(const char* tag) {
  const Shown& s = shown;
  FlightChips c = flightChips(s);
  char line[400];
  snprintf(line, sizeof(line),
           "%s att %d%s bank %.1f/%.1f pitch %.1f/%.1f | ias %s %.0f/%.0f | alt %.0f/%.0f standin %d | hdg %.0f/%.0f '%s' | "
           "agl %s %.0f/%.0f src %d | pos %d err %.2f NM | oat %.1f src %d | chips %s %s %s %s | ag %d",
           tag, s.att, s.attAligning ? "(aligning)" : "", s.bank, flight.bank, s.pitch, flight.pitch, iasState,
           s.ias ? s.iasKt : NAN, flight.ias, s.alt ? s.altFt : NAN, flight.altitude / flight.foot,
           int(altitudeStandIn), s.hdg ? s.heading : NAN, fmodf(flight.heading - truth::variationDeg() + 720, 360),
           s.hdgTag, aglState, s.heightFt, truthAgl(), int(s.heightSource), int(s.placeSource),
           truth::distanceNm(s.placeLatitude, s.placeLongitude, simLatitudeNow(), simLongitudeNow()),
           airTemp.celsius, int(airTemp.source), c.attitude ? c.attitude : "-", c.heading ? c.heading : "-",
           c.position ? c.position : "-", c.terrain ? c.terrain : "-", int(airGroundState.state));
  note("STATUS", line);
}

using Check = std::function<bool()>;
struct Spec {
  const char* name;
  bool SimFaults::*which;
  bool low = false;                  // Flown at 800 ft over the lake.
  const char* alert = nullptr;       // The alert it must raise, and within how many seconds of the fault.
  float alertWithin = 0;
  Check shows = nullptr;             // What the display must come to show while it is on, and how soon.
  float showsWithin = 0;
  Check back = nullptr;              // What it must show again once the fault is gone, and how soon.
  float backWithin = 0;
  std::vector<const char*> wrong{};  // Truth monitors that cannot hold while it is on (the reason beside each).
  float rearm = 15;                  // Seconds after the fault until they must hold again.
  std::vector<const char*> never{};  // Alerts it must not raise.
  bool quiet = false;                // No alert at all.
  bool clearsItself = false;         // A restart: the switch goes off by itself.
  float worstPitch = 0;              // The most the shown pitch may be from the truth while shown, 0 unjudged.
  bool cover = false;                // The second airspeed sensor must take over in the climb, inside its range.
  float slowKt = 0;                  // Slowed to this after the climb, the fault still on: 50 s more.
  int alertTimes = 0;                // How many times the alert must come in all, 0 unjudged.
  const char* first = nullptr;       // An alert that must come before that one, and within how many seconds.
  float firstWithin = 0;
  const char* line = nullptr;        // The line under an alert that must be read while the fault is on.
  int firstTimes = 0;                // How many times `first` must come in all, 0 unjudged.
  bool SimFaults::*also = nullptr;   // A second fault, `alsoAfter` seconds into the first, and gone with it.
  float alsoAfter = 0;
  Check always = nullptr;            // What must hold at every moment, from `alwaysAfter` seconds after the last fault.
  float alwaysAfter = 0;
  float turnBank = 0;                // The most GPS TURN's bank may be from the truth's while drawn, settled; 0 unjudged.
};

float seenAt, backAt, goneAt, worstPitchSeen, faultAt, alwaysBrokeAt, worstTurn, truthBankSlow, turnFrom;
long turnSeen;
bool grounded, covered;
const Spec* flown;
bool faultOn;
bool watch() {
  if (faultOn && flown->shows && !isfinite(seenAt) && flown->shows()) seenAt = now_s();
  // A fault that clears itself is gone when its switch goes off, not when the flight would take it away.
  if (faultOn && flown->clearsItself && !isfinite(goneAt) && !(simSensors.faults.*flown->which)) goneAt = now_s();
  if (isfinite(goneAt) && flown->back && !isfinite(backAt) && flown->back()) backAt = now_s();
  if (shown.att && !shown.attAligning) worstPitchSeen = fmaxf(worstPitchSeen, fabsf(shown.pitch - flight.pitch));
  if (faultOn && flown->also && now_s() - faultAt >= flown->alsoAfter) simSensors.faults.*flown->also = true;
  if (faultOn && flown->always && now_s() - faultAt >= flown->alsoAfter + flown->alwaysAfter && !flown->always() && !isfinite(alwaysBrokeAt))
    alwaysBrokeAt = now_s();
  // GPS TURN's bank against the aircraft's, both a second behind, while it is what is shown.
  static float lastS = 0;
  truthBankSlow += (flight.bank - truthBankSlow) * fminf(1, fmaxf(0, now_s() - lastS) / .9f);
  lastS = now_s();
  if (!shown.att && gpsTurn.known()) {
    if (!isfinite(turnFrom)) turnFrom = now_s();
    if (now_s() - turnFrom > 3) worstTurn = fmaxf(worstTurn, fabsf(gpsTurn.bankDeg - truthBankSlow)), turnSeen++;
  } else
    turnFrom = NAN;
  grounded |= airGroundState.state == AirGround::Ground;
  // The second sensor's airspeed in the first's place: shown, and the pod's pair says it is the second's.
  covered |= faultOn && shown.ias && simSensors.airspeedFrom() == AirspeedPair::SecondAlone &&
             fabsf(shown.iasKt - flight.ias) < 4;
  return false;
}
void flyWatching(float seconds, const char* tag) {
  for (float t = 0; t < seconds; t += 10) {
    fly(fminf(10, seconds - t), watch);
    status(tag);
  }
}
float alertAfter(const char* what, float from) {
  for (auto& e : events)
    if (e.kind == "ALERT" && e.s >= from && e.what.rfind(what, 0) == 0) return e.s;
  return NAN;
}

void run(const Spec& f) {
  if (f.low)
    abnormal::startAt(f.name, 47.600, -122.255, 800, 0);
  else
    abnormal::startAt(f.name, 47.700, -122.300, 4000, 0);
  pilot.task = Pilot::Stunt;
  pilot.stunt = truthPilot;
  targetHdg = flight.heading, targetAltFt = f.low ? 800 : 4000, trimPitch = flight.pitch;
  flown = &f;
  seenAt = backAt = goneAt = alwaysBrokeAt = turnFrom = NAN;
  worstTurn = truthBankSlow = 0, turnSeen = 0;
  targetKt = 0;
  worstPitchSeen = 0;
  grounded = covered = faultOn = false;
  fly(20);
  status("before");
  expect(alertsShown() == "none", "an alert before the fault: %s", alertsShown().c_str());
  for (const char* key : f.wrong) allow(key);
  note("FAULT", "on");
  simSensors.faults.*f.which = true;
  faultOn = true;
  float onAt = faultAt = now_s();
  flyWatching(40, "level");
  if (!f.low) {
    targetHdg = fmodf(flight.heading + 90, 360);
    flyWatching(10, "turn");
    snap("turning");
    flyWatching(30, "turn");
  }
  targetAltFt += f.low ? 300 : 1000;
  flyWatching(50, "climb");
  if (f.slowKt > 0) {
    targetKt = f.slowKt;
    flyWatching(50, "slow");
  }
  snap("fault-on");
  if (f.clearsItself) expect(!(simSensors.faults.*f.which), "the restart never finished");
  note("FAULT", "off");
  simSensors.faults.*f.which = false;
  if (f.also) simSensors.faults.*f.also = false;
  faultOn = false;
  if (!isfinite(goneAt)) goneAt = now_s();
  flyWatching(f.rearm, "after");
  for (const char* key : f.wrong) allowed.erase(key);
  flyWatching(30, "again");
  snap("fault-gone");
  printf("%-18s alerts: %s\n", name.c_str(), alertsShown().c_str());

  if (f.alert) {
    float at = alertAfter(f.alert, onAt);
    expect(at - onAt <= f.alertWithin, "%s %.1f s after the fault, to be within %.0f s", f.alert, at - onAt,
           f.alertWithin);
  }
  if (f.first) {
    float at = alertAfter(f.first, onAt);
    expect(at - onAt <= f.firstWithin, "%s %.1f s after the fault, to be within %.0f s", f.first, at - onAt,
           f.firstWithin);
    if (f.alert) expect(at < alertAfter(f.alert, onAt), "%s did not come before %s", f.first, f.alert);
  }
  if (f.firstTimes)
    expect(abnormal::onsets(f.first) == f.firstTimes, "%s came %d times, not %d", f.first, abnormal::onsets(f.first),
           f.firstTimes);
  if (f.line) {
    bool read = false;
    for (auto& e : events) read |= e.kind == "DETAIL" && e.s >= onAt && e.what == f.line;
    expect(read, "no alert's line read: %s", f.line);
  }
  if (f.shows)
    expect(seenAt - onAt <= f.showsWithin, "shown %.1f s after the fault, to be within %.0f s", seenAt - onAt,
           f.showsWithin);
  if (f.back)
    expect(backAt - goneAt <= f.backWithin, "back %.1f s after the fault went, to be within %.0f s", backAt - goneAt,
           f.backWithin);
  if (f.alertTimes)
    expect(abnormal::onsets(f.alert) == f.alertTimes, "%s came %d times, not %d", f.alert, abnormal::onsets(f.alert),
           f.alertTimes);
  for (const char* a : f.never) expect(!everAlert(a), "%s was raised", a);
  if (f.quiet) expect(alertsShown() == "none", "alerts: %s", alertsShown().c_str());
  if (f.worstPitch > 0)
    expect(worstPitchSeen <= f.worstPitch, "the pitch shown was %.1f degrees from the truth, to be within %.0f",
           worstPitchSeen, f.worstPitch);
  if (f.always)
    expect(!isfinite(alwaysBrokeAt), "did not hold %.1f s after the fault", alwaysBrokeAt - onAt);
  if (f.turnBank > 0) {
    expect(turnSeen > 100, "GPS TURN was not drawn");
    expect(worstTurn <= f.turnBank, "GPS TURN's bank was %.1f degrees from the truth, to be within %.0f", worstTurn, f.turnBank);
  }
  if (f.cover) expect(covered, "the second airspeed sensor never took over");
  // In the air throughout, whatever a sensor said (H-AGL-3).
  expect(!grounded, "the air-ground state went to the ground in flight");
  expect(!flight.crashed, "crashed");
  flown = nullptr;
}

bool noAttitude() { return !shown.att; }
bool attitude() { return shown.att && !shown.attAligning; }
bool noPosition() { return shown.placeSource != PositionSource::Gps; }
bool position() { return shown.placeSource == PositionSource::Gps; }
bool noAirspeed() { return !shown.ias; }
bool airspeed() { return shown.ias && !strcmp(iasState, "LIVE"); }
bool cabinStandsIn() { return altitudeStandIn && shown.alt; }
bool podStatic() { return !altitudeStandIn && shown.alt; }
bool gpsHeight() { return shown.heightSource == HeightSource::Gps && shown.laserExpected; }
bool laserHeight() { return shown.heightSource == HeightSource::Laser; }
bool standInAir() { return airTemp.source == AirTempSource::PodChip || airTemp.source == AirTempSource::Cabin; }
bool probeAir() { return airTemp.source == AirTempSource::Probe; }
bool headingDoubted() { return flightChips(shown).heading != nullptr; }
bool noGpsAltitude() { return !shown.gpsAlt; }
bool gpsAltitude() { return shown.gpsAlt; }

// The faults and what each must do, a flight each. `wrong` names what is shown wrong with nothing to flag it:
// the limits of a panel with one of each sensor, kept in docs/certification/safety/failures.md.

// ---- Attitude -------------------------------------------------------------------------------------
// The panel's own sensor as the only source: on a pod with no gyro or magnetometer, as MK1 is.
void attSilent() {
  simSensors.podHasGyro = false;
  run({.name = "flt-att-silent", .which = &SimFaults::attitude, .alert = "ATTITUDE FAIL", .alertWithin = 3,
   .shows = noAttitude, .showsWithin = 1, .back = attitude, .backWithin = 4});
}
// Proves SNS-170.
// The sensor repeats itself: found within a second and treated as silent.
void attFrozen() {
  simSensors.podHasGyro = false;
  run({.name = "flt-att-frozen", .which = &SimFaults::attitudeFrozen, .alert = "ATTITUDE FAIL", .alertWithin = 4,
   .shows = noAttitude, .showsWithin = 2, .back = attitude, .backWithin = 4});
}
// A gyro that reads nothing, or one axis held: the accelerometer alone levels the horizon, right when
// level and wrong in a turn, where GPS disagrees after its 5 s (the turn starts 40 s after the fault). The
// pitch lags a climb by the filter's 8 s with nothing to compare it to. The attitude is never taken away,
// so there is no coming back to ask for: the monitors hold again 15 s after.
void gyroZero() {
  simSensors.podHasGyro = false;
  run({.name = "flt-gyro-zero", .which = &SimFaults::gyroZero, .alert = "ATT DISAGREE", .alertWithin = 55,
   .wrong = {"truth bank", "truth pitch"}});
}
void gyroAxis() {
  simSensors.podHasGyro = false;
  run({.name = "flt-gyro-axis", .which = &SimFaults::gyroAxis, .alert = "ATT DISAGREE", .alertWithin = 55,
   .wrong = {"truth bank", "truth pitch"}});
}
// Proves SNS-171.
// A gyro running away, 4 degrees a second in 20 s: the horizon is taken away before it
// tumbles, and no alert that reads the pitch is raised of an aircraft flying level. The pitch is wrong
// while the error grows, up to 13 degrees: the rates must be refused for 4 s, on a 2 s average too, which
// is what keeps a rough day's gusts from being taken for this (AttitudeFilter::beyond). It was 12 with 3 s.
void gyroDrift() {
  simSensors.podHasGyro = false;
  run({.name = "flt-gyro-drift", .which = &SimFaults::gyroDrift, .alert = "ATTITUDE FAIL", .alertWithin = 15,
   .shows = noAttitude, .showsWithin = 14, .back = attitude, .backWithin = 12, .wrong = {"truth pitch"},
   .never = {"PITCH DOWN", "PITCH HIGH", "PITCH UP", "STALL", "UNUSUAL ATTITUDE"}, .worstPitch = 14});
}
// The sensor restarts itself: 0.3 s without it, and its attitude found again from the start (the simulator's
// sensor says it restarted, which is the reset's own path, not the gap's).
void attRestart() {
  simSensors.podHasGyro = false;
  run({.name = "flt-att-restart", .which = &SimFaults::attitudeRestart, .back = attitude, .backWithin = 1,
   .quiet = true, .clearsItself = true});
}
// The compass turned 20 degrees: only a turn tells it from a crosswind.
void compassTurned() {
  simSensors.podHasGyro = false;
  run({.name = "flt-compass", .which = &SimFaults::compass, .shows = headingDoubted, .showsWithin = 100,
   .wrong = {"truth hdg", "hdg disagree"}, .rearm = 60});
}

// ---- The two sources of attitude, and of heading (AttitudeChain.h) -----------------------------------
bool chipIs(const char* text) {
  FlightChips c = flightChips(shown);
  for (const char* f : {c.attitudeSource, c.compassSource})
    if (f && !strcmp(f, text)) return true;
  return false;
}
bool onPod() { return attitude() && attitudeChain.source == AttitudeChain::Pod && !flightChips(shown).attitudeSource; }
bool onPanel() { return attitude() && attitudeChain.source == AttitudeChain::Panel; }
bool markedPanel() { return onPanel() && chipIs("PANEL ATT"); }
bool markedNoBackup() { return attitudeChain.source == AttitudeChain::Pod && attitude() && chipIs("NO ATT BACKUP"); }
bool podCompassInUse() { return attitudeChain.compass == AttitudeChain::Pod && !flightChips(shown).compassSource; }
bool markedPanelCompass() { return attitudeChain.compass == AttitudeChain::Panel && chipIs("PANEL COMPASS"); }
// The pod's gyro silent, or repeating itself: the panel's sensor at once, with never a moment without a horizon
// and no alert, marked after five seconds; the pod's again three seconds after it is back.
// Proves SNS-185.
void podGyroSilent() {
  run({.name = "flt-pod-gyro", .which = &SimFaults::podGyro, .shows = markedPanel, .showsWithin = 7, .back = onPod,
   .backWithin = 10, .quiet = true, .worstPitch = 3, .always = attitude});
}
void podGyroFrozen() {
  run({.name = "flt-pod-frozen", .which = &SimFaults::podGyroFrozen, .shows = markedPanel, .showsWithin = 8, .back = onPod,
   .backWithin = 10, .quiet = true, .worstPitch = 3, .always = attitude});
}
// Proves SNS-186.
// The pod's gyro with a roll that is not there. The two part, GPS says which, and the pod's is doubted: not drawn,
// and marked. The bank is wrong while it is found.
void podGyroDrift() {
  run({.name = "flt-pod-drift", .which = &SimFaults::podGyroDrift, .shows = onPanel, .showsWithin = 20,
   .wrong = {"truth bank"}, .rearm = 30, .quiet = true, .always = attitude});
}
// A second or so without a horizon, no more: with no backup, a hole in the pod's link takes it away until the next
// frame. Longer is a failure.
bool attitudeButHoles() {
  static float goneFrom = NAN;
  if (attitude()) goneFrom = NAN;
  else if (!isfinite(goneFrom)) goneFrom = now_s();
  return attitude() || now_s() - goneFrom < 1.3f;
}
// The panel's own sensor failing each way it can, with the pod's drawn: nothing changes on the horizon and
// nothing is said, as nothing drawn is wrong, but that there is no backup now is marked.
void backupSilent() {
  run({.name = "flt-backup-silent", .which = &SimFaults::attitude, .shows = markedNoBackup, .showsWithin = 7,
   .back = onPod, .backWithin = 6, .quiet = true, .worstPitch = 3, .always = attitudeButHoles});
}
void backupFrozen() {
  run({.name = "flt-backup-frozen", .which = &SimFaults::attitudeFrozen, .shows = markedNoBackup, .showsWithin = 8,
   .back = onPod, .backWithin = 6, .quiet = true, .worstPitch = 3, .always = attitudeButHoles});
}
// Proves SNS-187.
// Those that were found only by the wrong horizon they drew, a turn later (flt-gyro-zero, flt-gyro-axis): found
// by the pod's now, and never drawn.
void backupZero() {
  run({.name = "flt-backup-zero", .which = &SimFaults::gyroZero, .shows = markedNoBackup, .showsWithin = 60,
   .rearm = 30, .quiet = true, .worstPitch = 3, .always = attitudeButHoles});
}
void backupAxis() {
  run({.name = "flt-backup-axis", .which = &SimFaults::gyroAxis, .shows = markedNoBackup, .showsWithin = 60,
   .rearm = 30, .quiet = true, .worstPitch = 3, .always = attitudeButHoles});
}
void backupDrift() {
  run({.name = "flt-backup-drift", .which = &SimFaults::gyroDrift, .shows = markedNoBackup, .showsWithin = 20,
   .rearm = 30, .quiet = true, .worstPitch = 3, .always = attitudeButHoles});
}
// Both gone: ATTITUDE FAIL, no horizon, and the turn from GPS, near the aircraft's own bank all through the turn
// and the climb. The horizon again with the first of them back.
bool gpsTurnShown() { return !shown.att && gpsTurn.known(); }
// Proves SNS-188.
void bothSilent() {
  run({.name = "flt-att-both", .which = &SimFaults::podGyro, .alert = "ATTITUDE FAIL", .alertWithin = 14, .shows = gpsTurnShown,
   .showsWithin = 12, .back = attitude, .backWithin = 4, .alertTimes = 1,
   .line = "No attitude \xC2\xB7 fly the standby or centre the bar", .also = &SimFaults::attitude, .alsoAfter = 10,
   .always = gpsTurnShown, .alwaysAfter = 2, .turnBank = 8});
}
// The panel's lying and the pod's gone: the one that was doubted is not a backup. No horizon rather than a wrong
// one (the panel's gyro has been reading zero for a minute, through a turn, when the pod's goes).
bool noHorizon() { return !shown.att; }
void doubtedIsNoBackup() {
  run({.name = "flt-att-doubted", .which = &SimFaults::gyroZero, .alert = "ATTITUDE FAIL", .alertWithin = 90, .shows = noHorizon,
   .showsWithin = 82, .rearm = 30, .also = &SimFaults::podGyro, .alsoAfter = 80, .always = noHorizon, .alwaysAfter = 1});
}
// Both gone and the GPS too: nothing is known of the turn, and no bar is drawn.
bool nothingShown() { return !shown.att && !gpsTurn.known(); }
void bothAndGps() {
  simSensors.podHasGyro = false;
  run({.name = "flt-att-gps", .which = &SimFaults::attitude, .alert = "ATTITUDE FAIL", .alertWithin = 4, .shows = nothingShown,
   .showsWithin = 13, .back = attitude, .backWithin = 4, .wrong = {"truth dr"}, .also = &SimFaults::gps, .alsoAfter = 10, .always = nothingShown,
   .alwaysAfter = 3});
}
// Proves SNS-194.
// The two apart with no GPS to say which is wrong: said, with the advice that is left, and neither is taken away.
void attDiffer() {
  run({.name = "flt-att-differ", .which = &SimFaults::gps, .alert = "ATT DISAGREE", .alertWithin = 30,
   .wrong = {"truth bank", "truth pitch", "truth dr", "truth hdg"}, .rearm = 40,
   .line = "Pod and panel differ \xC2\xB7 fly the standby", .also = &SimFaults::podGyroDrift, .alsoAfter = 10});
}
// The weak link of a real installation, a second at a time without a word: the panel's own through each hole, the
// horizon never gone, and nothing marked or said.
bool unmarked() { return attitude() && !flightChips(shown).attitudeSource; }
void podHoles() {
  run({.name = "flt-pod-holes", .which = &SimFaults::holes, .quiet = true, .worstPitch = 3, .always = unmarked});
}
// Proves SNS-189.
// The pod's magnetometer silent: the panel's compass, marked, with the heading never off.
void podCompassSilent() {
  run({.name = "flt-pod-compass", .which = &SimFaults::podCompass, .shows = markedPanelCompass, .showsWithin = 7,
   .back = podCompassInUse, .backWithin = 8, .quiet = true});
}
// Proves SNS-190.
// It is turned 20 degrees by something on the pod: GPS leaves it out, and the panel's, which GPS agrees with, is
// taken in its place. Like flt-compass, only a turn tells it from a crosswind.
void podCompassTurned() {
  run({.name = "flt-pod-compass-turned", .which = &SimFaults::podCompassTurned, .shows = markedPanelCompass, .showsWithin = 130,
   .wrong = {"truth hdg", "hdg disagree"}, .rearm = 60});
}

// ---- GPS ------------------------------------------------------------------------------------------
void gpsSilent() {
  run({.name = "flt-gps-silent", .which = &SimFaults::gps, .alert = "GPS LOST", .alertWithin = 4, .shows = noPosition,
   .showsWithin = 4, .back = position, .backWithin = 3});
}
void gpsJammed() {
  run({.name = "flt-gps-jammed", .which = &SimFaults::jammed, .alert = "GPS INTERFERENCE", .alertWithin = 4,
   .shows = noPosition, .showsWithin = 3, .back = position, .backWithin = 12});
}
// The receiver says it is spoofed and the position is led away: said, and the position still used.
void gpsSpoof() {
  run({.name = "flt-gps-spoof", .which = &SimFaults::gpsSpoof, .alert = "GPS INTERFERENCE", .alertWithin = 4,
   .wrong = {"truth pos", "truth agl", "truth trk", "truth gs"}});
}
void gpsRestart() {
  run({.name = "flt-gps-restart", .which = &SimFaults::gpsRestart, .alert = "GPS LOST", .alertWithin = 4,
   .shows = noPosition, .showsWithin = 3, .back = position, .backWithin = 2, .clearsItself = true});
}
void gps2d() {
  run({.name = "flt-gps-2d", .which = &SimFaults::gps2d, .alert = "TERRAIN N/A", .alertWithin = 12,
   .shows = noGpsAltitude, .showsWithin = 3, .back = gpsAltitude, .backWithin = 12});
}
// Led away with nothing in the receiver's flags: one receiver cannot tell (sensors.md).
void gpsWalk() {
  run({.name = "flt-gps-walk", .which = &SimFaults::gpsWalk,
   .wrong = {"truth pos", "truth agl", "truth trk", "truth gs"}});
}
// Proves SNS-173.
// The position jumps 2 NM: not used, said, and the place it stays at taken after 5 s. The same at the jump
// back when the fault goes: said a second time, and the right place used within 8 s.
void gpsJump() {
  run({.name = "flt-gps-jump", .which = &SimFaults::gpsJump, .alert = "GPS LOST", .alertWithin = 1,
   .shows = noPosition, .showsWithin = 1,
   .back = [] { return position() && truth::distanceNm(shown.placeLatitude, shown.placeLongitude, simLatitudeNow(),
                                                         simLongitudeNow()) < .05; },
   .backWithin = 8, .wrong = {"truth pos", "truth agl"}, .alertTimes = 2});
}
// Proves SNS-173.
// The position stops while the velocity goes on.
void gpsFrozen() {
  run({.name = "flt-gps-frozen", .which = &SimFaults::gpsFrozen, .alert = "GPS LOST", .alertWithin = 3,
   .shows = noPosition, .showsWithin = 3, .back = position, .backWithin = 8});
}
// The altitude 400 ft high: terrain is given up while it disagrees with the altimeter.
void gpsHigh() {
  run({.name = "flt-gps-high", .which = &SimFaults::gpsHigh, .alert = "TERRAIN N/A", .alertWithin = 12,
   .wrong = {"truth agl"}});
}

// ---- Static ---------------------------------------------------------------------------------------
// The cabin's sensor is the pod's check: silent, nothing shown changes.
void cabinSilent() {
  run({.name = "flt-cabin-silent", .which = &SimFaults::cabinStatic, .quiet = true});
}
void cabinFrozen() {
  run({.name = "flt-cabin-frozen", .which = &SimFaults::cabinFrozen, .alert = "ALT DISAGREE", .alertWithin = 100});
}
void cabinDrift() {
  run({.name = "flt-cabin-drift", .which = &SimFaults::cabinDrift, .alert = "ALT DISAGREE", .alertWithin = 80});
}
// The one static line blocked: the BMP585 and both airspeed sensors' low ports keep its pressure, so the
// altitude stays and the airspeed falls away in the climb.
void staticBlocked() {
  run({.name = "flt-static-blocked", .which = &SimFaults::podStatic, .alert = "ALT DISAGREE", .alertWithin = 100,
   .wrong = {"truth alt", "truth vs", "truth ias"}});
}
void staticSilent() {
  run({.name = "flt-static-silent", .which = &SimFaults::podStaticSilent, .shows = cabinStandsIn, .showsWithin = 4,
   .back = podStatic, .backWithin = 4});
}
// 5 Pa a second: the tape is up to 90 ft out before ALT DISAGREE (the drift stops at 300 Pa).
void staticDrift() {
  run({.name = "flt-static-drift", .which = &SimFaults::podStaticDrift, .alert = "ALT DISAGREE", .alertWithin = 60,
   .wrong = {"truth alt", "truth vs"}});
}

// ---- Air ------------------------------------------------------------------------------------------
// Proves SNS-175.
// The pitot ices over: IAS DISAGREE, and the heading's reference left alone by the airspeed it doubts (the
// monitors fail a HDG DISAGREE raised of a compass that is right).
void pitotIced() {
  run({.name = "flt-pitot-iced", .which = &SimFaults::pitot, .alert = "IAS DISAGREE", .alertWithin = 30,
   .wrong = {"truth ias"}});
}
// A fifth of the pressure lost reads 10 kt low: within what the wind could be.
void pitotLeak() {
  run({.name = "flt-pitot-leak", .which = &SimFaults::pitotLeak, .wrong = {"truth ias"}});
}
void pitotBlocked() {
  run({.name = "flt-pitot-blocked", .which = &SimFaults::pitotBlocked, .alert = "IAS DISAGREE", .alertWithin = 110,
   .wrong = {"truth ias"}});
}
// Proves SNS-176.
// The first airspeed sensor repeats itself: taken for silent after 5 s (AirspeedPair). Past the second's
// range there is then no airspeed, flagged and said (AIRSPEED FAIL); inside it, in the climb, the second's.
// Proves ALR-200.
void ms5525Stuck() {
  run({.name = "flt-ms5525-stuck", .which = &SimFaults::pitotStuck, .alert = "AIRSPEED FAIL", .alertWithin = 10,
   .shows = noAirspeed, .showsWithin = 8, .back = airspeed, .backWithin = 3, .cover = true, .alertTimes = 1});
}
// Proves ALR-199.
void ms5525Silent() {
  run({.name = "flt-ms5525-silent", .which = &SimFaults::pitotSilent, .alert = "AIRSPEED FAIL", .alertWithin = 5,
   .shows = noAirspeed, .showsWithin = 3, .back = airspeed, .backWithin = 3, .cover = true, .alertTimes = 1,
   .line = "No airspeed " DOT " no stall warning"});
}
// Proves ALR-199.
// Its zero 100 Pa out: 3 kt at 100 and 4 in the climb, inside what the two may differ by, and nothing says
// so. Slowed to 62 kt the same 100 Pa is past it (30 Pa and 8 %): the two are apart, and the pod answers with
// neither until they agree again. The second sensor finds a zero only at rest (PodChecks). What that costs
// is in this flight too: slowed to this aircraft's stall speed, 66 kt, with no airspeed there is no AIRSPEED LOW
// and no STALL for 40 s, and both come when the airspeed is back. AIRSPEED FAIL says so when the airspeed
// goes: "Airspeed sensors disagree, no stall warning". Before it was said, the tape's INOP was all there was.
void ms5525Zero() {
  run({.name = "flt-ms5525-zero", .which = &SimFaults::pitotZero, .alert = "AIRSPEED FAIL", .alertWithin = 180,
   .shows = noAirspeed, .showsWithin = 180, .back = airspeed, .backWithin = 8, .slowKt = 62, .alertTimes = 1,
   .line = "Airspeed sensors disagree " DOT " no stall warning"});
}
// The second sensor silent: the first alone, as it was past the second's range.
void sdp33Silent() {
  run({.name = "flt-sdp33-silent", .which = &SimFaults::secondSilent, .quiet = true});
}
// The second reads a quarter low: by its own reading it is in range at 100 kt (1,215 Pa of the 1,620), so the
// two are apart at once, and neither is answered with.
void sdp33Low() {
  run({.name = "flt-sdp33-low", .which = &SimFaults::secondLow, .alert = "AIRSPEED FAIL", .alertWithin = 6,
   .shows = noAirspeed, .showsWithin = 5, .back = airspeed, .backWithin = 12, .alertTimes = 1});
}
void oatSilent() {
  run({.name = "flt-oat-silent", .which = &SimFaults::oatSilent, .shows = standInAir, .showsWithin = 5, .back = probeAir,
   .backWithin = 5});
}
// Proves SNS-179.
// 20 degrees warm at once: the pod's box beside it did not warm with it, so after 3 s of that it is doubted
// and the box stands in, corrected, until the two agree again. Wrong for those 3 s, and right from then.
void oatWarm() {
  run({.name = "flt-oat-warm", .which = &SimFaults::oatWarm, .shows = standInAir, .showsWithin = 5, .back = probeAir,
   .backWithin = 5, .quiet = true});
}

// ---- Laser ----------------------------------------------------------------------------------------
void laserSilent() {
  run({.name = "flt-laser-silent", .which = &SimFaults::laser, .low = true, .shows = gpsHeight, .showsWithin = 5,
   .back = laserHeight, .backWithin = 5});
}
void laserNoecho() {
  run({.name = "flt-laser-noecho", .which = &SimFaults::laserNoEcho, .low = true, .shows = gpsHeight, .showsWithin = 5,
   .back = laserHeight, .backWithin = 5});
}
// Proves SNS-178.
// Held at its last range. Level, that is the height, and nothing can tell. In the climb the altimeter moves
// and the range does not: 60 ft on it is taken for a laser that has failed, and GPS height stands in, amber.
// The climb starts 40 s after the fault.
void laserStuck() {
  run({.name = "flt-laser-stuck", .which = &SimFaults::laserStuck, .low = true, .shows = gpsHeight, .showsWithin = 55,
   .back = laserHeight, .backWithin = 3, .quiet = true});
}
// Proves SNS-174.
// A return from 1 ft away at 800 ft: not believed, GPS stands in, never on the ground.
void laserFalse() {
  run({.name = "flt-laser-false", .which = &SimFaults::laserFalse, .low = true, .shows = gpsHeight, .showsWithin = 2,
   .back = laserHeight, .backWithin = 5});
}

// ---- Pod ------------------------------------------------------------------------------------------
void podLink() {
  run({.name = "flt-pod-link", .which = &SimFaults::link, .alert = "POD LOST", .alertWithin = 5, .shows = noAirspeed,
   .showsWithin = 4, .back = airspeed, .backWithin = 5});
}
// Link holes, the dropouts of a real link, are on in every flight there is: no flight of their own.
void podRestart() {
  run({.name = "flt-pod-restart", .which = &SimFaults::podRestart, .shows = noAirspeed, .showsWithin = 4,
   .back = airspeed, .backWithin = 1, .clearsItself = true});
}
void podBus() {
  run({.name = "flt-pod-bus", .which = &SimFaults::podBus, .alert = "AIRSPEED FAIL", .alertWithin = 7,
   .shows = [] { return noAirspeed() && cabinStandsIn(); }, .showsWithin = 5,
   .back = [] { return airspeed() && podStatic(); }, .backWithin = 5});
}
// Proves SNS-177.
// Proves ALR-202, ALR-203.
// The cell runs down: under 3.6 V (15 s) the pod says so and POD BATTERY is said, the laser is switched off
// at 3.5 V (20 s), the pod stops at 3.3 V (30 s) and POD LOST is said; with the cell back the pod starts as
// from power on.
void podCell() {
  run({.name = "flt-pod-cell", .which = &SimFaults::cell, .low = true, .alert = "POD LOST", .alertWithin = 36,
   .shows = gpsHeight, .showsWithin = 24, .back = [] { return airspeed() && laserHeight(); }, .backWithin = 12,
   .first = "POD BATTERY", .firstWithin = 18, .line = "Pod cell low " DOT " the laser stops before the pod",
   .firstTimes = 1});
}
// The cell's monitor alone silent: with no voltage read the pod switches its laser off, which is the rule
// (CellGuard), and GPS height stands in. The pod itself runs on.
void podMonitor() {
  run({.name = "flt-pod-monitor", .which = &SimFaults::cellMonitor, .low = true, .shows = gpsHeight, .showsWithin = 5,
   .back = laserHeight, .backWithin = 5, .never = {"POD LOST", "POD BATTERY", "AIRSPEED FAIL"}});
}
// Proves ALR-200, ALR-203.
// Said once. The first airspeed sensor silent at 100 kt and the link lost for 2.2 s, twice: AIRSPEED FAIL once,
// though the tape goes from INOP to POD LOST and back each time. With the airspeed back for 10 s and gone
// again, it is said again. Then a cell running down whose monitor misses 3 s of readings once it is low:
// POD BATTERY once.
void saidOnce() {
  abnormal::startAt("flt-said-once", 47.600, -122.255, 800, 0);
  pilot.task = Pilot::Stunt;
  pilot.stunt = truthPilot;
  targetHdg = flight.heading, targetAltFt = 800, trimPitch = flight.pitch, targetKt = 0;
  fly(20);
  expect(alertsShown() == "none", "an alert before the fault: %s", alertsShown().c_str());
  simSensors.faults.pitotSilent = true;
  fly(12);
  for (int hole = 0; hole < 2; hole++) {
    simSensors.faults.link = true;
    fly(2.2f);
    simSensors.faults.link = false;
    fly(14);
  }
  expect(abnormal::onsets("AIRSPEED FAIL") == 1, "AIRSPEED FAIL said %d times through two holes in the link",
         abnormal::onsets("AIRSPEED FAIL"));
  simSensors.faults.pitotSilent = false;
  fly(10);
  simSensors.faults.pitotSilent = true;
  fly(8);
  expect(abnormal::onsets("AIRSPEED FAIL") == 2, "AIRSPEED FAIL said %d times for two losses of the airspeed",
         abnormal::onsets("AIRSPEED FAIL"));
  simSensors.faults.pitotSilent = false;
  fly(10);
  simSensors.faults.cell = true;
  fly(17);  // Low at 15 s, said 1.5 s after.
  simSensors.faults.cellMonitor = true;
  fly(3);
  simSensors.faults.cellMonitor = false;
  fly(8);
  expect(abnormal::onsets("POD BATTERY") == 1, "POD BATTERY said %d times, the monitor silent for 3 s meanwhile",
         abnormal::onsets("POD BATTERY"));
  simSensors.faults.cell = false;
  printf("%-18s alerts: %s\n", name.c_str(), alertsShown().c_str());
}
}  // namespace faults
template <class Add>
void faultFlights(Add add) {
  using namespace faults;
  add("flt-att-silent", attSilent);
  add("flt-att-frozen", attFrozen);
  add("flt-gyro-zero", gyroZero);
  add("flt-gyro-axis", gyroAxis);
  add("flt-gyro-drift", gyroDrift);
  add("flt-att-restart", attRestart);
  add("flt-compass", compassTurned);
  add("flt-pod-gyro", podGyroSilent);
  add("flt-pod-frozen", podGyroFrozen);
  add("flt-pod-drift", podGyroDrift);
  add("flt-backup-silent", backupSilent);
  add("flt-backup-frozen", backupFrozen);
  add("flt-backup-zero", backupZero);
  add("flt-backup-axis", backupAxis);
  add("flt-backup-drift", backupDrift);
  add("flt-att-both", bothSilent);
  add("flt-att-doubted", doubtedIsNoBackup);
  add("flt-att-gps", bothAndGps);
  add("flt-att-differ", attDiffer);
  add("flt-pod-holes", podHoles);
  add("flt-pod-compass", podCompassSilent);
  add("flt-pod-compass-turned", podCompassTurned);
  add("flt-gps-silent", gpsSilent);
  add("flt-gps-jammed", gpsJammed);
  add("flt-gps-spoof", gpsSpoof);
  add("flt-gps-restart", gpsRestart);
  add("flt-gps-2d", gps2d);
  add("flt-gps-walk", gpsWalk);
  add("flt-gps-jump", gpsJump);
  add("flt-gps-frozen", gpsFrozen);
  add("flt-gps-high", gpsHigh);
  add("flt-cabin-silent", cabinSilent);
  add("flt-cabin-frozen", cabinFrozen);
  add("flt-cabin-drift", cabinDrift);
  add("flt-static-blocked", staticBlocked);
  add("flt-static-silent", staticSilent);
  add("flt-static-drift", staticDrift);
  add("flt-pitot-iced", pitotIced);
  add("flt-pitot-leak", pitotLeak);
  add("flt-pitot-blocked", pitotBlocked);
  add("flt-ms5525-stuck", ms5525Stuck);
  add("flt-ms5525-silent", ms5525Silent);
  add("flt-ms5525-zero", ms5525Zero);
  add("flt-sdp33-silent", sdp33Silent);
  add("flt-sdp33-low", sdp33Low);
  add("flt-oat-silent", oatSilent);
  add("flt-oat-warm", oatWarm);
  add("flt-laser-silent", laserSilent);
  add("flt-laser-noecho", laserNoecho);
  add("flt-laser-stuck", laserStuck);
  add("flt-laser-false", laserFalse);
  add("flt-pod-link", podLink);
  add("flt-pod-restart", podRestart);
  add("flt-pod-bus", podBus);
  add("flt-pod-cell", podCell);
  add("flt-pod-monitor", podMonitor);
  add("flt-said-once", saidOnce);
}
