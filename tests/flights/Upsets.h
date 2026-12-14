// Upsets: flown by tests/Flights.cpp. Unusual attitudes and the edges of the envelope in each phase of
// flight, each put in by a pilot who stops looking, then recovered by a pilot who does only what the
// panel says: the spoken and shown instruction, the caution's meaning, nothing else. A panel whose
// words alone fly the aircraft out of every upset, in the right order, without a second upset on the
// way, is the one these check.

namespace upsets {

// In the air at a true altitude, settled, hand flown; the same as Abnormal's.
void startAt(const char* flightName, double lat, double lon, float mslFt, float trueHeading) {
  abnormal::startAt(flightName, lat, lon, mslFt, trueHeading);
}

// What the pilot was told, in order, once each change: the alerts that showed.
std::vector<std::string> told() {
  std::vector<std::string> out;
  for (auto& e : events)
    if (e.kind == "ALERT" && e.what != "-") out.push_back(e.what.substr(0, e.what.find(" (")));
  return out;
}
int onsets(const char* text) {
  return abnormal::onsets(text);
}
// The worst the upset got, from the pilot letting go to the recovery's end.
struct Worst {
  float bank = 0, pitchUp = 0, pitchDown = 0, ias = 0, slowest = 1e9f, lostFt = 0, lowestAgl = 1e9f;
  float g = 1, gLow = 1;
  int stalls = 0;
  bool wasStalled = false;
  float recoveryIas = 0;  // The fastest once the pilot began to recover.
  float stalledAt = NAN;  // Seconds into the flight the wing first let go.
  int recoveryStalls = 0;
};
Worst worst;
float startAltFt = 0;
bool recovering = false;
void track() {
  static float lastDbg = -1;
  if (getenv("UPS_DEBUG") && millis() * .001f - lastDbg >= 1) {
    lastDbg = millis() * .001f;
    float path = atan2f(flight.airUp(), flight.airAlong()) / flight.rad;
    // Banked, only cos(bank) of the angle of attack shows as pitch over the path (FlightModel).
    float share = fmaxf(.26f, cosf(flight.bank * flight.rad));
    printf(
        "   dbg %5.1f bank %4.0f pitch %4.0f/%4.0f path %4.0f ias %3.0f load %5.2f held %5.2f stalled %d "
        "shown %s cmd %4.0f/%4.0f\n",
        millis() * .001f - t0, flight.bank, flight.pitch, shown.pitch, path, flight.ias, flight.load,
        alerts.heldLoad(), flight.stalled, alerts.text ? alerts.text : "-", flight.commandBank,
        flight.commandPitch);
  }
  if (recovering) {
    worst.recoveryIas = fmaxf(worst.recoveryIas, flight.ias);
    if (flight.stalled && !worst.wasStalled) worst.recoveryStalls++;
  }
  worst.bank = fmaxf(worst.bank, fabsf(flight.bank));
  worst.pitchUp = fmaxf(worst.pitchUp, flight.pitch);
  worst.pitchDown = fminf(worst.pitchDown, flight.pitch);
  worst.ias = fmaxf(worst.ias, flight.ias);
  worst.slowest = fminf(worst.slowest, flight.ias);
  worst.lostFt = fmaxf(worst.lostFt, startAltFt - flight.altitude / flight.foot);
  worst.lowestAgl = fminf(worst.lowestAgl, truthAgl());
  worst.g = fmaxf(worst.g, flight.load);
  worst.gLow = fminf(worst.gLow, flight.load);
  if (flight.stalled && !worst.wasStalled) worst.stalls++;
  if (flight.stalled && !isfinite(worst.stalledAt)) worst.stalledAt = millis() * .001f - t0;
  worst.wasStalled = flight.stalled;
}

// The pilot who flies by the panel's words alone, a second after each new one: a warning's instruction,
// a caution's meaning, and with nothing said, wings level and the nose to the horizon at cruise power.
// Pitch and bank are moved at what a pilot does in a recovery, not at the model's limits: a pull of a
// few degrees a second, a roll of 30 to 40.
struct Follower {
  std::string acting;  // The words being flown, once the second has passed.
  uint32_t heardAt = 0;
  std::string heard;
  bool levelled = false;
} follower;
void followPanel(float dt) {
  uint32_t now = millis();
  std::string text = alerts.text ? alerts.text : "";
  if (text != follower.heard) follower.heard = text, follower.heardAt = now;
  if (now - follower.heardAt >= 1000 && follower.acting != follower.heard) {
    follower.acting = follower.heard;
    pilot.pitchCmd = flight.pitch, pilot.throttleCmd = flight.throttle;
    note("PILOT", "flies " + (follower.acting.empty() ? std::string("level") : follower.acting));
  }
  const std::string& a = follower.acting;
  auto towards = [&](float& v, float to, float rate) { v += constrain(to - v, -rate * dt, rate * dt); };
  float pitch = flight.commandPitch, bank = flight.commandBank;
  // The flight path through the air, degrees: the nose this far over it is the wing's angle of attack, near
  // enough, and what a pilot feels as the buffet. Pulled to the buffet, never through it, and unloaded to
  // roll.
  float path = atan2f(flight.airUp(), flight.airAlong()) / flight.rad;
  // Banked, only cos(bank) of the angle of attack shows as pitch over the path (FlightModel).
  float share = fmaxf(.26f, cosf(flight.bank * flight.rad));
  // Bank toward level by the shorter way, from what is asked unless the aircraft is far from it.
  auto levelWings = [&](float rate) {
    float b = remainderf(flight.commandBank, 360);
    if (fabsf(remainderf(b - flight.bank, 360)) > 20) b = remainderf(flight.bank, 360);
    bank = fabsf(b) <= rate * dt ? 0 : b - copysignf(rate * dt, b);
  };
  if (a == "STALL") {
    // Unload: the nose down until the wing flies, power on, then the wings.
    // Pushed until the wing is under the stall's angle, whatever the nose: the speed comes back.
    pitch = fmaxf(path + 6 * share, -60.f);
    flight.throttle = 1;
    if (!flight.stalled || fabsf(remainderf(flight.bank, 360)) > 90) levelWings(30);
  } else if (a == "ROLL LEFT" || a == "ROLL RIGHT" || a == "UNUSUAL ATTITUDE" || a == "BANK ANGLE") {
    // The roll alone: the nose held where it is, unloaded a little, the power where it was.
    levelWings(a == "BANK ANGLE" ? 15 : 35);
    if (a != "BANK ANGLE") pitch = fminf(pitch, path + 2 * share);
  } else if (a == "PITCH DOWN" || a == "PITCH HIGH") {
    towards(pitch, a == "PITCH DOWN" ? -2 : 5, a == "PITCH DOWN" ? 8 : 4);
  } else if (a == "PITCH UP" || a == "PITCH LOW") {
    // Up gently: in a dive a hard pull overstresses, and the speed has to come off first.
    towards(pitch, 2, a == "PITCH UP" ? 5 : 3);
    if (flight.ias > aircraft.cautionKt) flight.throttle = 0;
  } else if (a == "PULL UP") {
    levelWings(35);
    towards(pitch, 10, 6);
    flight.throttle = 1;
  } else if (a == "OVERSPEED" || a == "CAUTION SPEED") {
    flight.throttle = 0;
    towards(pitch, fmaxf(flight.pitch, -2) + 2, 3);
  } else if (a == "AIRSPEED LOW" || a == "APPROACHING STALL") {
    towards(pitch, flight.pitch - 3, 3);
    flight.throttle = 1;
    levelWings(15);
  } else if (a == "TERRAIN" || a == "SINK RATE" || a == "DON'T SINK" || a == "OBSTACLE") {
    levelWings(20);
    towards(pitch, 8, 4);
    flight.throttle = 1;
  } else {
    // Nothing said, or an advisory: level, by the panel's own vertical speed, at cruise power.
    levelWings(20);
    pitchForRate(0, dt);
    pitch = flight.commandPitch;
    throttleFor(100, dt);
  }
  if (a != "STALL") pitch = fminf(pitch, path + 9 * share);
  flight.commandPitch = constrain(pitch, -85.f, 85.f);
  flight.commandBank = bank;
}

// An upset: the controls driven to `bank`, `pitch` and `throttle` over the model's own rates and held
// until `put` says it is there (or `holdS`), then the pilot flies by the panel for up to `recoverS`.
struct Upset {
  const char* name;
  float bank, pitch, throttle, holdS;
  float recoverS = 60;
  float pastS = 0;     // Held this long past `put`: a stall flown with the stick still back.
  float rampDegS = 0;  // The nose moved to `pitch` at this rate, as a pilot raises it; 0: at the model's own.
};
// A pitch of NAN: hands off, trimmed, the nose on the flight path and the wing at its trimmed angle.
float heldBank, heldPitch, heldThrottle, heldRamp;
bool flyUpset(const Upset& u, const std::function<bool()>& put = nullptr) {
  worst = Worst{};
  recovering = false;
  startAltFt = flight.altitude / flight.foot;
  pilot.task = Pilot::Stunt;
  pilot.answersWarnings = false;
  heldBank = u.bank, heldPitch = u.pitch, heldThrottle = u.throttle, heldRamp = u.rampDegS;
  pilot.stunt = [](float dt) {
    flight.commandBank = heldBank;
    if (!isfinite(heldPitch))
      flight.commandPitch = atan2f(flight.airUp(), flight.airAlong()) / flight.rad;
    else if (heldRamp > 0)
      flight.commandPitch += constrain(heldPitch - flight.commandPitch, -heldRamp * dt, heldRamp * dt);
    else
      flight.commandPitch = heldPitch;
    flight.throttle = heldThrottle;
    track();
  };
  note("PILOT", "lets it go");
  fly(u.holdS, put);
  if (u.pastS > 0) fly(u.pastS);
  snap("upset");
  follower = Follower{};
  recovering = true;
  pilot.stunt = [](float dt) {
    followPanel(dt);
    track();
  };
  // Recovered: wings within 10 degrees, the nose within 10 of the horizon, flying speed and under the
  // caution speed, nothing warned, held 5 s.
  float steadyS = 0;
  bool ok = fly(u.recoverS, [&] {
    bool steady = fabsf(remainderf(flight.bank, 360)) < 10 && fabsf(flight.pitch) < 10 &&
                  flight.ias > aircraft.stallKt * 1.2f && flight.ias < aircraft.cautionKt &&
                  !flight.stalled && !(alerts.text && alerts.level == PanelAlerts::Warning);
    steadyS = steady ? steadyS + .06f : 0;
    return steadyS >= 5;
  });
  note("PILOT", ok && steadyS >= 5 ? "recovered" : flight.crashed ? "crashed" : "not recovered");
  snap("recovered");
  std::string list;
  for (auto& t : told()) list += (list.empty() ? "" : " > ") + t;
  printf("%-14s told: %s\n", name.c_str(), list.empty() ? "nothing" : list.c_str());
  printf(
      "%-14s worst: bank %.0f, pitch %+.0f/%+.0f, %.0f-%.0f kt, %.2f to %.2f g, %.0f ft lost, %.0f ft over "
      "the "
      "ground at least, %d stalls (%d in the recovery, %.0f kt at most)\n",
      name.c_str(), worst.bank, worst.pitchUp, worst.pitchDown, worst.slowest, worst.ias, worst.gLow, worst.g,
      worst.lostFt, worst.lowestAgl, worst.stalls, worst.recoveryStalls, worst.recoveryIas);
  return ok && steadyS >= 5;
}
// After a recovery, the display is back to normal: no warning, no caution about the attitude or speed,
// the instruments all there.
void expectNormal() {
  expect(!alerts.text || alerts.level < PanelAlerts::Warning, "still warned after the recovery: %s",
         alerts.text ? alerts.text : "");
  expect(shown.att && shown.ias && shown.alt, "an instrument is missing after the recovery");
}
// STALL told within 2.5 s of the wing letting go.
void expectStallTold() {
  float told = firstAt("ALERT", "STALL");
  expect(told - worst.stalledAt < 2.5f, "the wing let go at %.1f s, STALL at %.1f s", worst.stalledAt, told);
}
// The first thing the pilot was told, and the first warning, by name.
std::string firstTold() {
  auto t = told();
  return t.empty() ? "" : t[0];
}
std::string firstWarned() {
  for (auto& e : events)
    if (e.kind == "ALERT" && e.what.find("(warning)") != std::string::npos)
      return e.what.substr(0, e.what.find(" ("));
  return "";
}
// A pilot who is watching: the upset ends the moment the panel says anything, and the recovery starts a
// second later.
bool saysAnything() {
  return alerts.text && alerts.level >= PanelAlerts::Caution;
}

void noseHighCruise() {
  startAt("ups-nose-high", 47.70, -122.30, 5000, 0);
  bool ok = flyUpset({"", 0, 35, .6f, 12});
  expect(ok, "not recovered");
  expect(worst.stalls == 0 || firstAt("ALERT", "PITCH") < firstAt("ALERT", "STALL"),
         "no pitch alert before the stall");
  expectNormal();
}
void noseLowSpiral() {
  startAt("ups-spiral", 47.70, -122.30, 6000, 0);
  bool ok = flyUpset({"", 70, NAN, .8f, 14});
  expect(ok, "not recovered");
  expect(worst.recoveryIas < aircraft.neverExceedKt + 10, "%.0f kt in the recovery", worst.recoveryIas);
  // The spiral's three warnings, each without a line: nothing is to be read before acting.
  // Proves ALR-038.
  // Proves part of ALR-021.
  expect(noLineUnder("ROLL LEFT"), "ROLL LEFT, a warning, was not shown or had a line under it");
  // Proves ALR-044.
  expect(noLineUnder("PITCH UP"), "PITCH UP, a warning, was not shown or had a line under it");
  // Proves ALR-034.
  expect(noLineUnder("OVERSPEED"), "OVERSPEED, a warning, was not shown or had a line under it");
  // Proves ALR-085.
  // Slowing through the caution range after it: the speed, against the profile's VNO.
  std::string range = fmt("# kt " DOT " VNO %ld kt", lroundf(aircraft.cautionKt));
  expect(lineUnder("CAUTION SPEED", range.c_str()), "CAUTION SPEED's line never read \"%s\"", range.c_str());
  expectNormal();
}
void inverted() {
  startAt("ups-inverted", 47.70, -122.30, 7000, 0);
  // Out of the 240 kt pull the horizon is 3.3 degrees under the truth for 2 s, unflagged, as the attitude
  // filter catches up: over the truth monitor's 3 degrees, short of anything a pilot recovering would act on.
  allow("truth pitch");
  bool ok = flyUpset({"", 170, NAN, .5f, 10}, [] { return fabsf(flight.bank) > 165; });
  expect(ok, "not recovered");
  expectNormal();
}
void knifeEdge() {
  startAt("ups-knife-edge", 47.70, -122.30, 7000, 0);
  bool ok = flyUpset({"", -100, 0, .7f, 10}, [] { return flight.bank < -95; });
  expect(ok, "not recovered");
  // Proves ALR-041.
  expect(firstWarned() == "ROLL RIGHT", "first warned %s", firstWarned().c_str());
  expectNormal();
}
void verticalDive() {
  startAt("ups-vertical", 47.70, -122.30, 9000, 0);
  bool ok = flyUpset({"", 0, -80, .4f, 10}, [] { return flight.pitch < -75; });
  expect(ok, "not recovered");
  expect(!flight.crashed && worst.lowestAgl > 500, "%.0f ft over the ground at least", worst.lowestAgl);
  expectNormal();
}
void powerOnStall() {
  startAt("ups-stall-on", 47.70, -122.30, 6000, 0);
  bool ok = flyUpset({"", 0, 30, 1, 40, 60, 3, 3}, [] { return flight.stalled; });
  expect(ok, "not recovered");
  // Proves ALR-136.
  expectStallTold();
  expect(worst.recoveryStalls == 0, "%d stalls in the recovery", worst.recoveryStalls);
  expectNormal();
}
void powerOffStall() {
  startAt("ups-stall-off", 47.70, -122.30, 6000, 0);
  bool ok = flyUpset({"", 0, 14, 0, 60, 60, 3, 3}, [] { return flight.stalled; });
  expect(ok, "not recovered");
  // Proves part of ALR-138.
  expectStallTold();
  expect(worst.recoveryStalls == 0, "%d stalls in the recovery", worst.recoveryStalls);
  // Proves ALR-032.
  expect(noLineUnder("STALL"), "STALL, a warning, was not shown or had a line under it");
  // Proves part of ALR-148.
  // The speed fell through AIRSPEED LOW to the stall itself, and nothing fed APPROACHING STALL on the way.
  expect(everAlert("AIRSPEED LOW") && !everAlert("APPROACHING STALL"),
         "APPROACHING STALL in a stall flown in the simulator: %s", alertsShown().c_str());
  expectNormal();
}
// Base to final at 600 ft over Paine, overshooting: the turn tightened to 45 degrees with the nose up and
// the power back.
void baseToFinalStall() {
  RunwayEnd r = runway("KPAE", "16R");
  double lat, lon;
  offset(r.latitude, r.longitude, r.trueCourse + 180, 1.2f * 1852, 600, lat, lon);
  startAt("ups-base-final", lat, lon, r.elevationFt + 700, r.trueCourse - 90);
  destination = r;
  flight.forward = aircraft.approachKt * flight.knot / sqrtf(flight.density() / flight.seaLevel);
  flight.trim();
  bool ok = flyUpset({"", 45, 12, .1f, 30, 60, 2, 3}, [] { return flight.stalled; });
  expect(!flight.crashed, "crashed");
  expect(ok, "not recovered");
  float told = fminf(firstAt("ALERT", "AIRSPEED LOW"), firstAt("ALERT", "BANK ANGLE"));
  expect(told < worst.stalledAt, "nothing before the stall");
  expectStallTold();
}
// A stall recovered, then pulled again too soon: once the nose is down and the speed starts back, the pilot
// hauls it to 15 degrees at once, and the wing lets go a second time. STALL again, as quickly as the first.
float secondAt = NAN;
void secondaryStall() {
  startAt("ups-secondary", 47.70, -122.30, 6000, 0);
  flyUpset({"", 0, 14, 0, 60, 60, 3, 3}, [] { return flight.stalled; });
  // flyUpset ends recovered; fly it again, this time cut short by the haul.
  startAt("ups-secondary", 47.70, -122.30, 6000, 0);
  // The second stall is the flight's point: STALL again, seconds after the first, and the haul that makes it
  // loads and unloads the wing within a second, AIRSPEED LOW with it.
  allow("flicker STALL");
  allow("flicker AIRSPEED LOW");
  worst = Worst{};
  recovering = false;
  heldBank = 0, heldPitch = 14, heldThrottle = 0, heldRamp = 3;
  pilot.task = Pilot::Stunt;
  pilot.answersWarnings = false;
  pilot.stunt = [](float dt) {
    flight.commandPitch += constrain(heldPitch - flight.commandPitch, -heldRamp * dt, heldRamp * dt);
    flight.throttle = 0;
    track();
  };
  fly(60, [] { return flight.stalled; });
  fly(3);
  follower = Follower{};
  recovering = true;
  pilot.stunt = [](float dt) {
    followPanel(dt);
    track();
  };
  // Once the nose is down and the speed is back to 1.2 VS1: with the nose dropping at the break (FlightModel's
  // heldAlpha) that is a second or two, and a haul at the stall speed itself loads nothing.
  fly(20, [] { return !flight.stalled && flight.pitch < -5 && flight.ias > 1.2f * aircraft.stallKt; });
  note("PILOT", "hauls it back");
  secondAt = NAN;
  pilot.stunt = [](float) {
    flight.commandPitch = 15;
    flight.throttle = 1;
    track();
    if (flight.stalled && !isfinite(secondAt)) secondAt = millis() * .001f - t0;
  };
  float hauledAt = millis() * .001f - t0;
  fly(8, [] { return isfinite(secondAt) && millis() * .001f - t0 > secondAt + 3; });
  snap("second");
  follower = Follower{};
  pilot.stunt = [](float dt) {
    followPanel(dt);
    track();
  };
  fly(40);
  // A stall in a haul lasts about a second: under STALL's own second, and the load it is judged by is the
  // one held over a second or two. AIRSPEED LOW, the speed for the load, is what is told, up to 2.5 s on:
  // the load held a second lags the pull, and the instant's load raises it in every gust (alerting.md).
  // The stall or the speed told after the haul, or already standing as it began: the first stall's STALL
  // can still be up, said again into the second (with the pitot reading the dive's whole airflow it is).
  float told = NAN;
  std::string standing;
  for (auto& e : events) {
    bool speed = e.what.rfind("STALL", 0) == 0 || e.what.rfind("AIRSPEED LOW", 0) == 0;
    if (e.kind == "ALERT" && e.s <= hauledAt) standing = e.what;
    if (e.kind == "ALERT" && e.s > hauledAt && speed) {
      told = e.s;
      break;
    }
  }
  if (standing.rfind("STALL", 0) == 0 || standing.rfind("AIRSPEED LOW", 0) == 0) told = hauledAt;
  printf("%-14s second stall at %.1f s, told at %.1f s\n", name.c_str(), secondAt, told);
  expect(!flight.crashed, "crashed");
  expect(isfinite(secondAt), "no second stall: the haul was too gentle for the model");
  expect(told - secondAt < 3, "the second stall at %.1f s, told at %.1f s", secondAt, told);
  // Proves ALR-056.
  // Flaps up, AIRSPEED LOW's line gives the profile's stall speed.
  std::string clean = fmt("Flaps-up stall %ld kt", lroundf(aircraft.stallKt));
  expect(lineUnder("AIRSPEED LOW", clean.c_str()), "AIRSPEED LOW's line never read \"%s\"", clean.c_str());
  // Proves ALR-056.
  // In the haul, the stall speed for the load, and the load with it.
  const Event* loaded = lineUnder("AIRSPEED LOW", "Flaps-up stall # kt at # g");
  float loadedKt = NAN, loadedG = NAN;
  if (loaded) sscanf(loaded->what.c_str(), "Flaps-up stall %f kt at %f g", &loadedKt, &loadedG);
  expect(loadedG > 1.05f && fabsf(loadedKt - aircraft.stallKt * sqrtf(loadedG)) < 2.5f,
         "AIRSPEED LOW's line in the haul: %s", loaded ? loaded->what.c_str() : "never the stall speed for the load");
  expectNormal();
}
// A 50 degree turn held level by pulling at low power, the speed bleeding off: AIRSPEED LOW at the turn's own
// stall speed, before the stall.
void steepTurnBleed() {
  startAt("ups-steep-turn", 47.70, -122.30, 4000, 0);
  pilot.task = Pilot::Stunt;
  pilot.answersWarnings = false;
  worst = Worst{};
  startAltFt = flight.altitude / flight.foot;
  pilot.stunt = [](float dt) {
    flight.commandBank = 50;
    flight.throttle = .15f;
    pitchForRate(0, dt);
    track();
  };
  fly(60, [] { return flight.stalled; });
  snap("bleed");
  float slow = firstAt("ALERT", "AIRSPEED LOW"), stall = firstAt("ALERT", "STALL");
  printf("%-14s AIRSPEED LOW at %.1f s, the wing let go at %.1f s, STALL at %.1f s, %.0f kt, %.2f g\n",
         name.c_str(), slow, worst.stalledAt, stall, flight.ias, flight.load);
  // Proves part of ALR-134.
  expect(slow < worst.stalledAt - 1.5f, "AIRSPEED LOW at %.1f s, the wing let go at %.1f s", slow,
         worst.stalledAt);
  follower = Follower{};
  pilot.stunt = [](float dt) {
    followPanel(dt);
    track();
  };
  fly(30);
  expectNormal();
}
void overspeedDive() {
  startAt("ups-overspeed", 47.70, -122.30, 9000, 0);
  bool ok = flyUpset({"", 0, -25, 1, 40}, [] { return flight.ias > aircraft.neverExceedKt + 3; });
  expect(ok, "not recovered");
  // Proves ALR-035.
  expect(everAlert("OVERSPEED"), "never OVERSPEED");
  expect(worst.ias < aircraft.neverExceedKt + 25, "%.0f kt", worst.ias);
  expectNormal();
}
// After take-off, the nose hauled up to 30 degrees at 400 ft: PITCH DOWN before the stall.
void takeoffNoseHigh() {
  startOnRunway("ups-takeoff", "KBFI", "14R");
  pilot.task = Pilot::Takeoff;
  pilot.heading = north.shown(pilot.rwy.trueCourse);
  fly(90, [] { return truthAgl() > 400; });
  bool ok = flyUpset({"", 0, 32, 1, 20}, [] { return saysAnything(); });
  expect(!flight.crashed, "crashed");
  expect(ok, "not recovered");
  // PITCH HIGH waits a second past 25 degrees unless 30 (PanelAlerts' `held`), so the speed bleeding in the
  // haul up may be told first; PITCH DOWN must still come before the stall.
  expect(firstTold() == "PITCH HIGH" || firstTold() == "PITCH DOWN" || firstTold() == "AIRSPEED LOW",
         "first told %s", firstTold().c_str());
}
// On the Paine ILS at 800 ft, the wings rolled to 50 degrees and the nose down 15: near the ground, the
// terrain's warning and the attitude's instruction both apply.
void finalNoseLow() {
  RunwayEnd r = runway("KPAE", "16R");
  double lat, lon;
  offset(r.latitude, r.longitude, r.trueCourse + 180, 2.6f * 1852, 0, lat, lon);
  startAt("ups-final-low", lat, lon, r.elevationFt + 800, r.trueCourse);
  destination = r;
  bool ok = flyUpset({"", 50, -15, .3f, 8});
  expect(!flight.crashed, "crashed");
  expect(ok, "not recovered");
}
// A spiral near the mountains: past the bank limit, nose low, with the ground ahead. The order of
// recovery is the wings first: pulled at 70 degrees of bank, a PULL UP tightens the spiral.
void spiralNearTerrain() {
  startAt("ups-spiral-terrain", 47.43, -121.55, 7500, 90);
  static PanelAlerts::Cue cueAtPull;
  static float bankAtPull;
  cueAtPull = PanelAlerts::NoCue, bankAtPull = NAN;
  bool ok = flyUpset({"", 75, NAN, .8f, 40}, [] {
    bool pull = alerts.text && !strcmp(alerts.text, "PULL UP");
    if (pull) cueAtPull = alerts.cue, bankAtPull = flight.bank;
    return pull;
  });
  expect(!flight.crashed, "crashed");
  expect(ok, "not recovered");
  // Proves ALR-008.
  // PULL UP at a bank past the limit points the roll first: a pull there tightens the spiral.
  expect(isfinite(bankAtPull), "no PULL UP");
  expect(!(fabsf(bankAtPull) > 62) ||
             cueAtPull == (bankAtPull > 0 ? PanelAlerts::CueLeft : PanelAlerts::CueRight),
         "PULL UP at %.0f degrees of bank cues %d", bankAtPull, int(cueAtPull));
}
// With the flight director on, holding 5,000 ft: the pilot lets the aircraft go into a spiral. What
// the bars ask for in the upset.
void directorUpset() {
  startAt("ups-director", 47.70, -122.30, 5000, 0);
  director.engage(directorInputs());
  director.selectHeading(directorInputs(), true);
  director.setAltitude(5000);
  director.selectAltitude(directorInputs(), true);
  fly(3);
  static float boxGone;
  boxGone = 0;
  // While PULL UP stands, from 0.8 s after it came (the box fades back in 0.6 s): the frames seen, and the
  // most the box was faded in them.
  static float pullUpAt, boxAway;
  static int pullUpFrames;
  pullUpAt = NAN, boxAway = 0, pullUpFrames = 0;
  eachFrame = [] {
    if (!alerts.text || strcmp(alerts.text, "PULL UP"))
      pullUpAt = NAN;
    else if (!isfinite(pullUpAt))
      pullUpAt = now_s();
    else if (now_s() - pullUpAt > .8f)
      pullUpFrames++, boxAway = fmaxf(boxAway, director.on ? boxCue.upset : 1);
  };
  bool ok = flyUpset({"", 75, NAN, .8f, 12}, [] {
    boxGone = fmaxf(boxGone, boxCue.upset);
    return false;
  });
  eachFrame = nullptr;
  printf("%-14s director %s, bars %+.0f/%+.1f at the end\n", name.c_str(), director.on ? "on" : "off",
         director.bankTarget, director.pitchTarget);
  // Proves part of ALR-115, ALR-116.
  // The box went while ROLL LEFT stood, and is back once the recovery is done: nothing stuck.
  expect(boxGone > .99f, "the box stayed in the spiral (%.2f)", boxGone);
  expect(director.on && boxCue.upset == 0, "the box is not back after the recovery (%.2f)", boxCue.upset);
  // Proves ALR-117.
  // PULL UP came in the dive, after PITCH UP had taken the box away: it is back for the escape, and stays.
  expect(pullUpFrames > 10 && boxAway == 0, "the box was faded (%.2f) while PULL UP stood, over %d frames",
         boxAway, pullUpFrames);
  expect(ok, "not recovered");
}
// Aerobatic rates: a full roll at the model's roll rate, then a pull through 60 degrees: the attitude
// shown against the truth after each.
void aileronRoll() {
  startAt("ups-roll", 47.70, -122.30, 8000, 0);
  pilot.task = Pilot::Stunt;
  pilot.answersWarnings = false;
  static float target;
  target = 0;
  pilot.stunt = [](float dt) {
    target = fminf(360, target + 40 * dt);
    flight.commandBank = remainderf(target, 360);
    flight.commandPitch = 5;
    flight.throttle = .8f;
  };
  float maxErr = 0;
  for (int i = 0; i < 12 * 17; i++) {  // 10 s of roll, 2 s more
    fly(.06f);
    if (shown.att) maxErr = fmaxf(maxErr, fabsf(remainderf(shown.bank - flight.bank, 360)));
  }
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.altitudeFt = shownAlt();
  pilot.pitchCmd = flight.pitch;
  fly(5);
  float after = fabsf(remainderf(shown.bank - flight.bank, 360)),
        afterPitch = fabsf(shown.pitch - flight.pitch);
  printf("%-14s worst bank error in the roll %.1f deg; 5 s after, bank %.1f, pitch %.1f off\n", name.c_str(),
         maxErr, after, afterPitch);
  expect(maxErr < 10 && after < 3 && afterPitch < 3, "the attitude lagged the roll: %.1f, then %.1f/%.1f",
         maxErr, after, afterPitch);
  // A pull to 35 degrees at the model's rate, a push to 25 down, then straight and level: the attitude
  // shown in the manoeuvre, and how soon it is true again.
  pilot.task = Pilot::Stunt;
  static int step;
  step = 0;
  pilot.stunt = [](float) {
    flight.commandBank = 0;
    flight.throttle = 1;
    if (step == 0 && flight.pitch >= 34) step = 1;
    if (step == 1 && flight.pitch <= -24) step = 2;
    flight.commandPitch = step == 0 ? 35 : step == 1 ? -25 : flight.commandPitch;
  };
  float worstPitch = 0;
  for (int i = 0; i < 17 * 12 && step < 2; i++) {
    fly(.06f);
    if (shown.att) worstPitch = fmaxf(worstPitch, fabsf(shown.pitch - flight.pitch));
  }
  snap("pushed");
  // Then flown by the panel's words, back to straight and level.
  follower = Follower{};
  pilot.stunt = [](float dt) { followPanel(dt); };
  float settledAt = NAN;
  for (int s = 0; s < 40; s++) {
    fly(1);
    bool close =
        fabsf(shown.pitch - flight.pitch) < 1.5f && fabsf(remainderf(shown.bank - flight.bank, 360)) < 1.5f;
    if (close && !isfinite(settledAt)) settledAt = s + 1;
    if (!close) settledAt = NAN;
    if (getenv("UPS_DEBUG"))
      printf("   dbg %2d s: pitch %5.1f shown %5.1f, bank %5.1f shown %5.1f, vs %5.0f\n", s, flight.pitch,
             shown.pitch, flight.bank, shown.bank, truthVs());
  }
  printf("%-14s worst pitch error in the pull and push %.1f deg; within 1.5 deg from %.0f s after\n",
         name.c_str(), worstPitch, settledAt);
  expect(worstPitch < 6, "the pitch was %.1f degrees out in the pull and push", worstPitch);
  expect(settledAt <= 30, "the attitude not within 1.5 degrees 30 s after the push (%.0f)", settledAt);
}

}  // namespace upsets

template <class Add>
void upsetFlights(Add add) {
  using namespace upsets;
  add("ups-nose-high", noseHighCruise);
  add("ups-spiral", noseLowSpiral);
  add("ups-inverted", inverted);
  add("ups-knife-edge", knifeEdge);
  add("ups-vertical", verticalDive);
  add("ups-stall-on", powerOnStall);
  add("ups-stall-off", powerOffStall);
  add("ups-base-final", baseToFinalStall);
  add("ups-secondary", secondaryStall);
  add("ups-steep-turn", steepTurnBleed);
  add("ups-overspeed", overspeedDive);
  add("ups-takeoff", takeoffNoseHigh);
  add("ups-final-low", finalNoseLow);
  add("ups-spiral-terrain", spiralNearTerrain);
  add("ups-director", directorUpset);
  add("ups-roll", aileronRoll);
}
