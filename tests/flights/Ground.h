#pragma once
// Ground and the first minutes: what the panel says when a sensor goes quiet, on the ground and in the air;
// taxiing at walking pace with tight turns, the run-up and the roll; and the panel losing its power in a
// turn at 3,000 ft and coming back, which no other flight does: how soon it is of use again, and whether
// what it shows meanwhile can be trusted.

namespace ground {
using abnormal::startAt;

bool lineSaid(const char* words) {
  for (auto& e : events)
    if (e.kind == "DETAIL" && e.what.find(words) != std::string::npos) return true;
  return false;
}
// Alerts other than these, as a list, or "" when there were none.
std::string alertsBut(std::initializer_list<const char*> allowed) {
  std::string out;
  for (auto& e : events) {
    if (e.kind != "ALERT" || e.what == "-") continue;
    bool ok = false;
    for (const char* a : allowed) ok = ok || e.what.rfind(a, 0) == 0;
    if (!ok) out += (out.empty() ? "" : ", ") + e.what;
  }
  return out;
}

// The attitude sensor falls silent at 4,000 ft: ATTITUDE FAIL, said once, its line, and the flag after.
// On the ground the same fault is shown and not said.
void attitudeFail() {
  startAt("gnd-attitude-fail", 47.70, -122.30, 4000, 0);
  fly(10);
  note("FAULT", "attitude sensor silent");
  simSensors.faults.attitude = true;
  fly(3);
  snap("failed");
  fly(40);
  snap("flag");
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  // Proves part of ALR-061.
  expect(everAlert("ATTITUDE FAIL"), "no ATTITUDE FAIL");
  // Proves ALR-059.
  expect(speaker.count("ATTITUDE FAIL") == 1, "ATTITUDE FAIL said %d times",
         int(speaker.count("ATTITUDE FAIL")));
  // Proves ALR-060.
  expect(lineSaid("fly the standby"), "ATTITUDE FAIL without its line");
  expect(!alerts.text, "%s still up 40 s on", alerts.text ? alerts.text : "");
  note("FAULT", "attitude sensor back");
  simSensors.faults.attitude = false;
  fly(10);
  expect(shown.att && fabsf(remainderf(shown.bank - flight.bank, 360)) < 3, "the attitude did not come back");
  expect(alertsBut({"ATTITUDE FAIL"}).empty(), "more than ATTITUDE FAIL: %s", alertsShown().c_str());
}
void attitudeFailParked() {
  startOnRunway("gnd-attitude-parked", "KBFI", "14R");
  fly(5);
  simSensors.faults.attitude = true;
  fly(20);
  // Proves part of ALR-061.
  expect(!everSaid("ATTITUDE FAIL"), "ATTITUDE FAIL said on the ground");
}
// The pod stops answering at 4,000 ft: POD LOST, said once; the altitude goes on from the cabin's static.
void podLost() {
  startAt("gnd-pod-lost", 47.70, -122.30, 4000, 0);
  fly(10);
  note("FAULT", "pod silent");
  simSensors.faults.link = true;
  fly(4);
  snap("lost");
  fly(40);
  printf("%-14s alerts: %s\n", name.c_str(), alertsShown().c_str());
  // Proves SNS-040.
  // Proves part of ALR-069.
  expect(everAlert("POD LOST"), "no POD LOST");
  // Proves ALR-067.
  expect(speaker.count("POD LOST") == 1, "POD LOST said %d times", int(speaker.count("POD LOST")));
  // Proves ALR-068.
  expect(lineSaid("No airspeed or laser height"), "POD LOST without its line");
  // Proves part of ALR-069.
  expect(shown.alt && fabsf(shownAlt() - flight.altitude / flight.foot) < 120,
         "the altitude went with the pod");
  expect(alertsBut({"POD LOST"}).empty(), "more than POD LOST: %s", alertsShown().c_str());
  note("FAULT", "pod back");
  simSensors.faults.link = false;
  fly(15);
  expect(!strcmp(iasState, "LIVE"), "the airspeed did not come back: %s", iasState);
}
void podLostParked() {
  startOnRunway("gnd-pod-parked", "KBFI", "14R");
  fly(5);
  simSensors.faults.link = true;
  fly(20);
  // Proves part of ALR-069.
  expect(!everSaid("POD LOST"), "POD LOST said on the ground");
}

// Taxiing: 12 kt along the runway, then a 180 at walking pace, a 90 the other way, and stopped. Nothing is
// said; the panel stays on the ground; the heading follows the turns; the attitude stays level.
void taxi() {
  startOnRunway("gnd-taxi", "KBFI", "14R");
  static float targetKt, turnRate;
  targetKt = 12, turnRate = 0;
  pilot.task = Pilot::Stunt;
  pilot.stunt = [](float dt) {
    float kt = flight.forward / flight.knot;
    flight.throttle = constrain(.08f + (targetKt - kt) * .05f, 0.f, .4f);
    if (kt > targetKt + 1) flight.forward = (targetKt + 1) * flight.knot;  // The brakes.
    flight.heading = fmodf(flight.heading + turnRate * dt + 360, 360);
    flight.commandPitch = 0;
  };
  float worstHeading = 0, worstAttitude = 0;
  auto watchTaxi = [&](float seconds) {
    for (float s = 0; s < seconds; s += .5f) {
      fly(.5f);
      if (s < 2) continue;  // The turn just begun: the heading's own lag.
      if (isfinite(shownHeading()))
        worstHeading =
            fmaxf(worstHeading, fabsf(remainderf(shownHeading() - north.shown(flight.heading), 360)));
      if (shown.att) worstAttitude = fmaxf(worstAttitude, fmaxf(fabsf(shown.bank), fabsf(shown.pitch)));
    }
  };
  watchTaxi(25);
  targetKt = 5, turnRate = 0;
  watchTaxi(8);
  note("PILOT", "a 180 at walking pace");
  turnRate = 15;
  watchTaxi(12);
  snap("turning");
  turnRate = 0;
  watchTaxi(6);
  note("PILOT", "a 90 to the left");
  turnRate = -12;
  watchTaxi(7.5f);
  turnRate = 0, targetKt = 0;
  watchTaxi(8);
  snap("stopped");
  printf("%-14s worst heading %.1f deg, attitude %.1f deg off level; %s\n", name.c_str(), worstHeading,
         worstAttitude, alertsShown().c_str());
  expect(alertsShown() == "none", "taxiing raised %s", alertsShown().c_str());
  expect(speaker.said.empty(), "something was said while taxiing");
  expect(airGroundState.state != AirGround::Airborne, "taxiing read as airborne");
  expect(worstHeading < 5, "the heading was %.0f deg out in a taxi turn", worstHeading);
  expect(worstAttitude < 3, "the attitude showed %.1f deg off level on the ground", worstAttitude);
}

// The run-up at full power on the brakes, then the roll and the lift-off: nothing said until airborne,
// and the air-ground state changes once.
void runUp() {
  startOnRunway("gnd-runup", "KBFI", "14R");
  pilot.task = Pilot::Stunt;
  pilot.stunt = [](float) {
    flight.throttle = 1;
    flight.forward = 0;  // On the brakes.
    flight.commandPitch = 0;
  };
  fly(20);
  snap("runup");
  expect(alertsShown() == "none" && speaker.said.empty(), "the run-up raised %s", alertsShown().c_str());
  expect(airGroundState.state != AirGround::Airborne, "the run-up read as airborne");
  pilot = Pilot{};
  pilot.rwy = runway("KBFI", "14R");
  pilot.task = Pilot::Takeoff;
  fly(60, [] { return truthAgl() > 400; });
  int changes = 0;
  for (auto& e : events)
    if (e.kind == "AIR/GND") changes++;
  printf("%-14s air-ground changes %d; %s\n", name.c_str(), changes, alertsShown().c_str());
  expect(alertsShown() == "none", "the roll and climb raised %s", alertsShown().c_str());
  expect(airGroundState.state == AirGround::Airborne, "not airborne at 400 ft");
}

// The panel's power goes for 2 s in a 25° turn at 3,000 ft, and comes back: the sensors as after a power-on
// (the attitude sensor aligning, the GPS's hot start 5 s, the pod's link 3 s), the panel as at power-on.
// How soon it shows an attitude, that no attitude shown is wrong in the turn, and what it says meanwhile.
void reboot() {
  startAt("gnd-reboot", 47.70, -122.30, 3000, 0);
  pilot.task = Pilot::Stunt;
  static float pitch0;
  pitch0 = flight.pitch + 1;
  pilot.stunt = [](float dt) {
    flight.commandBank = 25;
    flight.commandPitch = pitch0;
    throttleFor(100, dt);
  };
  fly(30);
  note("FAULT", "panel power lost");
  snap("before");
  for (int i = 0; i < 100; i++) {  // Dark: the aircraft flies on, nothing reads or draws.
    hostMillis += 20;
    feedSimGround(millis(), .02f);
    pilot.stunt(.02f);
    flight.step(.02f);
  }
  uint32_t now = millis();
  note("FAULT", "panel power back");
  sourceChanged();
  simSensors.begin(now);
  alerts = PanelAlerts{};
  director = FlightDirector{};
  startBoot(now);
  simSensors.faults.gps = simSensors.faults.link = true;
  float back = millis() * .001f, attitudeAt = NAN, worstBank = 0, worstAfter5 = 0, speedAt = NAN, altAt = NAN;
  float alignedAt = NAN, aligningFor = 0;  // When the attitude came back for good; how long it said aligning.
  for (int i = 0; i < 300; i++) {  // 30 s.
    float since = i * .1f;
    if (since >= 3) simSensors.faults.link = false;
    if (since >= 5) simSensors.faults.gps = false;
    fly(.1f);
    if (shown.att && !isfinite(attitudeAt)) attitudeAt = since;
    if (shown.attAligning) aligningFor += .1f, alignedAt = NAN;
    if (shown.att && !isfinite(alignedAt)) alignedAt = since;
    if (!isfinite(speedAt) && !strcmp(iasState, "LIVE")) speedAt = since;
    if (!isfinite(altAt) && shown.alt) altAt = since;
    if (shown.att) {
      float e = fabsf(remainderf(shown.bank - flight.bank, 360));
      worstBank = fmaxf(worstBank, e);
      if (since >= 5) worstAfter5 = fmaxf(worstAfter5, e);
    }
    if (fabsf(since - 1) < .05f) snap("back-1s");
    if (fabsf(since - 6) < .05f) snap("back-6s");
  }
  (void)back;
  printf(
      "%-14s back: attitude for good at %.1f s (aligning %.1f s), altitude %.1f s, airspeed %.1f s; bank "
      "worst "
      "shown %.1f deg, %.1f after 5 s; %s\n",
      name.c_str(), alignedAt, aligningFor, altAt, speedAt, worstBank, worstAfter5, alertsShown().c_str());
  // Proves part of SNS-110, SNS-111, SNS-112.
  // The attitude found in the turn, not the one the accelerometer alone gives: until it is, the view says it
  // is aligning (AttitudeFilter::aligning) and shows no horizon. Once a speed comes, 2 s more.
  expect(alignedAt < speedAt + 3, "the attitude back for good %.1f s after the power, the speed at %.1f s",
         alignedAt, speedAt);
  expect(worstBank < 3, "a bank %.1f deg out was shown after the power came back", worstBank);
  expect(!everAlert("PULL UP") && !everAlert("SINK RATE") && !everAlert("ROLL") && !everAlert("STALL"),
         "the restart raised %s", alertsShown().c_str());
  expect(!flight.crashed, "crashed");
}

// Engine failure at 500 ft after take-off, as `dep-engine`, but the pilot taps LANDING HERE under the first
// ground alert: the rest of the forced landing is quiet but for the speed, the chip up until the ground.
void engineLandingHere() {
  startOnRunway("gnd-engine-here", "KBFI", "14R");
  takeOff(NAN, 3000);
  fly(60, [] { return truthAgl() > 500; });
  note("PILOT", "engine fails");
  pilot.engineFailed = true;
  pilot.throttle = 0;
  pilot.pitchCmd = -2;
  pilot.speedKt = aircraft.glideKt;
  float offeredAt = NAN, tappedAt = NAN;
  fly(120, [&] {
    if (!isfinite(offeredAt) && offersLandingHere()) offeredAt = now_s();
    if (isfinite(offeredAt) && !isfinite(tappedAt) && now_s() - offeredAt > 1.5f) {
      snap("offered");
      // Proves part of ALR-183.
      expect(systems::tapOn(LandHere), "no LANDING HERE to tap");
      tappedAt = now_s();
      fly(1);
      snap("landing-here");
    }
    return truthAgl() < 60 || flight.wheels;
  });
  // The pilot flown here does not flare off a runway, so the flight ends 60 ft up, as dep-engine's does.
  // Proves part of ALR-184.
  int after = 0;
  for (auto& e : events)
    if (e.kind == "ALERT" && e.s > tappedAt + .5f)
      for (const char* g : {"TERRAIN", "OBSTACLE", "PULL UP", "SINK RATE", "DON'T SINK"})
        after += e.what.rfind(g, 0) == 0;
  printf("%-14s offered %.1f s after the failure; alerts: %s\n", name.c_str(), offeredAt,
         alertsShown().c_str());
  expect(isfinite(tappedAt), "LANDING HERE never offered: %s", alertsShown().c_str());
  expect(!after, "%d ground alerts after LANDING HERE: %s", after, alertsShown().c_str());
  // Proves part of ALR-157.
  expect(landingHere.on, "LANDING HERE gone before the ground");
  expect(!everAlert("STALL"), "a stall: %s", alertsShown().c_str());
}

template <typename Add>
void groundFlights(Add add) {
  add("gnd-attitude-fail", attitudeFail);
  add("gnd-attitude-parked", attitudeFailParked);
  add("gnd-pod-lost", podLost);
  add("gnd-pod-parked", podLostParked);
  add("gnd-taxi", taxi);
  add("gnd-runup", runUp);
  add("gnd-reboot", reboot);
  add("gnd-engine-here", engineLandingHere);
}
}  // namespace ground
using ground::groundFlights;
