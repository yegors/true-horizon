// The simulator both avionics fly: True Horizon's FlightModel (firmware/panel/FlightModel.h, on
// the DA40 NG's own polar and propeller rather than the panel's profile fit) over the terrain
// region the True Horizon pages use (web/TerrainRegion.h), with the DA40 NG's hands and systems
// around it (Airframe.h). Compiled to WebAssembly by
// sim-nxi/build.py; the page (sim-nxi/src/sim/core.ts) steps it and reads its state.
//
// The page talks to it through two arrays in memory: `controls()` (written by the page each
// frame) and `state()` (read after each step). Their layouts are the enums below; core.ts mirrors
// them by name, so add to the end and keep the two in step.
#include <Arduino.h>

uint32_t hostMillis = 1;
#include "../../firmware/panel/FlightModel.h"
#include "../../firmware/panel/MagVar.h"
#include "../../web/TerrainRegion.h"
#include "Airframe.h"

#define EXPORT(name) __attribute__((export_name(name)))

using namespace airframe;

namespace {
FlightModel flight;
Airframe air;
double originLatitude = 47.53, originLongitude = -122.30;
double simTime = 0;
bool haveRegion = false;
float prevBank = 0, prevPitch = 0, prevHeading = 0;
float decimalYearNow = 2026.9f;
float servoEffortPitch = 0, servoEffortRoll = 0;  // The autopilot's servos (afcs).
bool trimServoFailed = false;                      // The pitch trim servo (afcs): no autotrim.

double latitudeNow() { return originLatitude + flight.north / 111320.0; }
double longitudeNow() { return originLongitude + flight.east / (111320.0 * cos(originLatitude * 0.017453292519943295)); }
float groundAt(double lat, double lon) { return haveRegion ? region::height(lat, lon) : 0.f; }

// The page writes these.
enum Control {
  CAileron, CElevator, CRudder, CPowerLever, CFlapSwitch, CTrimRate, CBrakeLeft, CBrakeRight, CParkingBrake,
  CServos, CServoBank, CServoPitch,
  // Switches.
  SBattery, SAlternator, SAvionics, SEngineMaster, SStart, SFuelPump, STransferPump, SPitotHeat, SEssentialBus,
  SFuelSelector, SEcuBTest,
  // Failures.
  FAlternator, FEngine, FOilLeak, FCoolantLeak, FEcuA, FEcuB, FFuelLeakLeft, FFuelLeakRight, FPitot, FStatic,
  FFuelPressure, FGearboxHot,
  // The air.
  WWindFrom, WWindKt, WGusts, WIsaDev, WSeaLevelHpa,
  CTrimSet,  // When not NAN: set the trim to hold this speed, then cleared by the core.
  // Engine and fuel systems (cns): ECU TEST button, VOTER, doors, tank size, more failures.
  SEcuTest, SVoter, SDoorOpen, CTankCapacity, FStarter, FAltnAmps, FPitotHeat, FTransferPump,
  // The light switches and the EMERGENCY switch (cns).
  SLandingLight, STaxiLight, SPositionLights, SStrobes, SEmergency,
  // The autopilot's pitch trim servo failed (afcs): no autotrim.
  FTrimServo,
  CCount
};
// The page reads these.
enum State {
  Time, Latitude, Longitude, AltitudeFt, HeightFt, GroundFt, Bank, Pitch, HeadingTrue, TrackTrue,
  Ias, Tas, GroundSpeedKt, VerticalFpm, Load, TurnRate, Slip, Stalled, StallWarning, OnGround, Crashed,
  PressureAltFt, StaticHpa, OatC, WindFromTrue, WindKt, MagVar,
  Flaps, Trim, TrimSpeed,
  EngRunning, EngLoad, EngRpm, Coolant, OilTemp, Gearbox, FuelTemp, OilPress, FuelFlow, Glow,
  FuelLeft, FuelRight, FuelAuxLeft, FuelAuxRight, FuelUsed,
  BusVolts, BattAmps, BattCharge, EcuBackup,
  PitchRate, RollRate, YawRate, CommandBank, CommandPitch, AlphaShare, GustAlong, GustUp,
  ThrottleShare, Cranking, FuelPressure, DensityAltFt, EastM, NorthM,
  // Engine and fuel systems (cns).
  AltAmps, AltOnline, EcuPowered, EcuAFail, EcuBFail, Starter, FuelXfer, FuelTempR, CoolantLow, DoorOpen,
  PitotHeatOn, PitotHeatFail, FuelPressBar, EcuTest, TankCapacity, OilQuantity,
  // The autopilot's servos (afcs): the effort each holds, in elevator / aileron travel, + nose up / right.
  ServoEffortPitch, ServoEffortRoll,
  SCount
};
float controlIn[CCount];
double stateOut[SCount];

void fitWing() {
  // The DA40 NG's own polar and propeller (Airframe.h, fitted to the AFM's section 5), in place of
  // the fit to True Horizon's aircraft profile the panel flies (docs/systems/aircraft-profile.md).
  flight.airframe(Da40ng::massKg, Da40ng::wingAreaM2, Da40ng::powerKw, Da40ng::turboToFt);
  flight.fitPolar(Da40ng::stallUp, Da40ng::parasite, Da40ng::induced);
  flight.propDiameter = Da40ng::propDiameter;
  flight.bladeEfficiency = Da40ng::bladeEfficiency;
  flight.bladeStall = Da40ng::bladeStall;
  flight.windmillPower = Da40ng::windmillPower;
  flight.windmillBlades = Da40ng::windmillBlades;
  // The stall warning about 6 KIAS above the stall in each configuration. [EST]
  flight.warningOn = .77f;
  flight.warningOff = .70f;
  air.cleanLiftMax = flight.liftMax;
  air.cleanParasite = flight.parasite;
  air.cleanIncidence = flight.incidence;
}

void applyFlaps() {
  // Lift: the stall speed falls to the profile's T/O and LDG figures.
  float f = air.flaps;
  auto lift = [](float stall) { return (Da40ng::stallUp / stall) * (Da40ng::stallUp / stall); };
  float liftShare = f <= 1 ? 1 + (lift(Da40ng::stallTo) - 1) * f : lift(Da40ng::stallTo) + (lift(Da40ng::stallLdg) - lift(Da40ng::stallTo)) * (f - 1);
  float dragShare = f <= 1 ? 1 + Da40ng::flapDragTo * f : 1 + Da40ng::flapDragTo + (Da40ng::flapDragLdg - Da40ng::flapDragTo) * (f - 1);
  flight.liftMax = air.cleanLiftMax * liftShare;
  flight.liftSlope = flight.liftMax / flight.stallAlpha;
  flight.parasite = air.cleanParasite * dragShare;
  // The wing's zero is the clean one's: flaps fly the same speed at a lower nose.
  flight.incidence = air.cleanIncidence + .9f * rad * f;
}

// ---- The engine and its systems ----------------------------------------------------------------
// The AE300 under its FADEC, the fuel system and the electrics, as the AFM describes them; the
// dynamics (lags, warm-up, loads) are ours, chosen so the gauges move as the aircraft's do.
namespace eng {
bool wasEcuPowered = false;
// Oil pressure, bar, of a warm engine against propeller RPM (the pump turns with the engine).
float oilPressureWarm(float rpm) {
  static const float r[] = {0, 300, 710, 1200, 1800, 2100, 2300, 2600};
  static const float p[] = {0, .6f, 1.8f, 2.7f, 3.5f, 4.1f, 4.5f, 4.9f};
  if (rpm <= 0) return 0;
  for (int i = 1; i < 8; i++)
    if (rpm <= r[i]) return p[i - 1] + (p[i] - p[i - 1]) * (rpm - r[i - 1]) / (r[i] - r[i - 1]);
  return p[7];
}
// The RPM the propeller turns at on its fine-pitch stop for a load and airspeed: where the
// governor's setpoint cannot be reached (on the ground, slow at low power).
float rpmFinePitch(float load, float ias) {
  // From the ground-idle load (.07), so idle on the ground reads the AFM's 710 RPM.
  float staticRpm = Da40ng::rpmGroundIdle + 1540 * sqrtf(fmaxf(0, (load - .07f) / .88f));
  return staticRpm + 10 * fmaxf(0, ias - 25);
}
// The load that turns the propeller at `rpm` on the fine-pitch stop, standing still (ECU test).
float loadForRpm(float rpm) {
  float x = fmaxf(0, (rpm - Da40ng::rpmGroundIdle) / 1540);
  return .07f + .88f * x * x;
}
// The ECU test's RPM, `t` seconds into one ECU's half (about 10.5 s): up above 1900 (AFM 4A.6.4), a
// slight dip as the propeller governor is checked, back up, then down to idle. [EST: the timings]
float ecuTestRpm(float t) {
  if (t < .5f) return Da40ng::rpmGroundIdle;
  if (t < 2.5f) return Da40ng::rpmGroundIdle + (1940 - Da40ng::rpmGroundIdle) * (t - .5f) / 2;
  if (t < 4.5f) return 1940;
  if (t < 5.5f) return 1800;
  if (t < 7) return 1940;
  return Da40ng::rpmGroundIdle;
}
}  // namespace eng

void stepEngine(float dt) {
  Engine& e = air.engine;
  Switches& s = air.switches;
  Failures& f = air.failures;
  Fuel& fuel = air.fuel;
  Electrics& el = air.electrics;
  float oat = flight.temperature() - 273.15f;
  air.oatC = oat;
  float ias = flight.ias;
  bool ground = flight.wheels;

  // ---- Electrics (AFM 7.10 schematic and breaker panel). The main battery (24 V, 13.6 Ah) feeds
  // battery buses 1 and 2 through the ELECTRIC MASTER's relay; battery bus 2 feeds the ECU bus (ECU A
  // and B, their fuel pumps), and the main bus through the power relay, which the ESSENTIAL BUS
  // switch opens. The essential bus (PFD, GIA 1 = COM 1 and GPS/NAV 1, AHRS, ADC, GEA, XPDR, standby
  // horizon, flaps, pitot heat, landing light) is tied to the main bus, or with ESSENTIAL BUS ON
  // straight to battery bus 2. The avionic bus (GIA 2, audio panel, autopilot, data links) is fed
  // from the main bus through the avionic master relay, so ESSENTIAL BUS ON sheds the main bus (MFD,
  // fan, strobe, position and taxi lights, transfer pump, starter) and the avionic bus with it. The
  // alternator, belt-driven, feeds the ECU bus; it is online once the engine turns fast enough
  // (there is no alternator switch on the DA40 NG).
  bool mainBus = s.battery && !s.essentialBus;
  bool avionicBus = mainBus && s.avionics;
  // The main battery's charge left at the rate it is being drawn: its capacity shrinks with the
  // current (Peukert, exponent 1.2 from the 20-hour rating; it comes back when the load is shed).
  // [EST] el.loadAmps is the steady load (without the starter and glow pulses) averaged over the
  // last few minutes: what the battery's state follows.
  auto usable = [&](float amps) { return 1 - (1 - el.battCharge) * fminf(2.6f, powf(fmaxf(amps, .68f) / .68f, .2f)); };
  // The battery still above the ECU's minimum; once ECU B has gone to its backup it stays there
  // until the main battery has some charge back (shedding load does not bring it back). [EST]
  bool battUp = s.battery && usable(el.loadAmps) > (el.ecuBackup < .999f ? .15f : .02f);
  e.starter = (s.start || f.starterStuck) && mainBus && battUp;
  // A flat main battery: the ECU backup batteries take over ECU B by themselves (AFM 7.10).
  e.ecuPowered = s.engineMaster && (battUp || (e.running && el.ecuBackup > 0));
  bool ecuOnMain = e.ecuPowered && battUp;
  bool pumps = e.ecuPowered;  // One low-pressure pump per ECU lane runs whenever the ECU is powered.
  // The loads, A, by bus. [EST: the units' typical draw]
  float load = 0;
  if (s.battery) {
    load += 7.2f;  // Essential: PFD 3.0, GIA 1 1.8, AHRS and magnetometer .7, ADC .4, GEA .4, XPDR .5, standby horizon .4.
    if (mainBus) load += 3.4f;                                // Main: MFD 3.0, avionics/CDU fan .4.
    if (avionicBus) load += 2.8f + (air.servos ? 1.2f : 0);   // Avionic: GIA 2 1.8, audio .5, data link .5; servos engaged.
    if (ecuOnMain) load += 3.5f;                              // ECU bus: ECU A and B.
    if (ecuOnMain) load += 1.5f + (s.fuelPump ? 1.5f : 0);       // The ECUs' fuel pumps.
    if (fuel.transferring) load += 3;
    if (s.pitotHeat && !f.pitotHeat) load += 9;
    if (s.landingLight) load += 3.2f;           // LED landing and taxi lights, position and strobes. [EST]
    if (mainBus && s.taxiLight) load += 2.6f;
    if (mainBus && s.positionLights) load += 1.4f;
    if (mainBus && s.strobes) load += 1.8f + .6f * sinf(float(simTime) * 4.4f);
  }
  float steady = load;
  if (s.battery) {
    if (e.glow > 0) load += 42;                 // Four glow plugs.
    if (e.starter) load += e.running ? 120 : 175;
  }
  bool altTurning = !f.alternator && e.running && e.rpm > 600 && s.battery;
  el.altExcite = altTurning ? el.altExcite + dt : 0;
  el.altOnline = el.altExcite > 1.5f;
  float volts, altAmps = 0;
  if (!s.battery) {
    volts = 0;
    el.battAmps = 0;
  } else if (el.altOnline) {
    // The regulator holds 28 V; the battery takes back what it gave, fast at first: about +30 A on
    // top of the load after a start, tapering over a few minutes. [EST]
    float deficit = 1 - el.battCharge;
    float charge = clampf(800 * deficit, 0, 40);
    volts = 28.05f - .003f * load + .05f * sinf(float(simTime) * .7f);
    altAmps = load + charge;
    if (f.altnOvercurrent) altAmps = fmaxf(altAmps, 76 + 4 * sinf(float(simTime) * .3f));
    el.battAmps = charge;
    el.battCharge = fminf(1, el.battCharge + charge * .3f * dt / (13.6f * 3600));
  } else {
    // On the battery: the essential bus and the ECUs alone (about 12 A) last about 36 minutes from
    // a full charge, with the landing light about 27, with the pitot heat as well about 17 - the
    // AFM's "about 30 minutes" after an alternator failure (3.2.8). The voltage is the open-circuit
    // one (25.2 V charged, 23.3 V flat) less what the internal resistance drops, and it collapses
    // as the battery empties: VOLTS LOW at once, the displays' low-voltage messages near the end,
    // then they go dark (below 18 V) shortly before the ECU loses the main battery and ECU B goes
    // to its backup. [EST]
    el.battCharge = fmaxf(0, el.battCharge - load * dt / (13.6f * 3600));
    float left = fmaxf(0, usable(el.loadAmps));
    float empty = left < .12f ? (.12f - left) / .12f : 0;
    volts = fmaxf(0, 23.3f + 1.9f * left - .03f * steady - .02f * (load - steady) - 10 * empty * empty);
    el.battAmps = -load;
  }
  el.altAmps = lag(el.altAmps, altAmps, .6f, dt);
  el.busVolts = lag(el.busVolts, volts, e.starter ? .15f : .4f, dt);
  el.loadAmps = lag(el.loadAmps, steady, 240, dt);
  // The ECU backup batteries (2 x 12 V, 7.2 Ah) run ECU B alone for at least 30 minutes (AFM 3.4.1). [EST: 40]
  // The ECU bus charges them again once the alternator is back. [EST: an hour]
  if (e.ecuPowered && !battUp) el.ecuBackup = fmaxf(0, el.ecuBackup - dt / (40 * 60));
  else if (el.altOnline) el.ecuBackup = fminf(1, el.ecuBackup + dt / 3600);

  // ---- Glow: when the ECU powers up with a cold engine it heats the glow plugs; GLOW ON until done.
  if (e.ecuPowered && !eng::wasEcuPowered && !e.running)
    e.glow = e.coolant < 20 ? clampf(3 + (20 - e.coolant) * .35f, 3, 15) : 0;
  if (!e.ecuPowered) e.glow = 0;
  eng::wasEcuPowered = e.ecuPowered;
  if (e.glow > 0) e.glow = fmaxf(0, e.glow - dt);

  // ---- Fuel. The valve: NORMAL feeds from the left (main) tank; EMERGENCY from the right, the
  // surplus returning to the left; OFF, nothing.
  fuel.capacity = fmaxf(Da40ng::tankStandard, fuel.capacity);
  fuel.left = clampf(fuel.left, 0, fuel.capacity);
  fuel.right = clampf(fuel.right, 0, fuel.capacity);
  float* tank = s.fuelSelector == 1 ? &fuel.left : s.fuelSelector == 2 ? &fuel.right : nullptr;
  bool feed = tank && *tank > .05f;
  float pressTarget = pumps && feed && !f.fuelPressure ? 5.6f + (s.fuelPump ? .25f : 0) : pumps && feed ? 2.6f : 1;
  fuel.pressureBar = lag(fuel.pressureBar, pressTarget, pumps && feed ? .8f : 2.5f, dt);
  fuel.pressure = clampf((fuel.pressureBar - 1) / 4.6f, 0, 1);
  // Transfer: the pump runs while the switch is on, there is fuel on the right and room on the
  // left; it stops when the left is full and starts again when it has dropped a little.
  bool canTransfer = s.transferPump && mainBus && !f.transferPump && el.busVolts > 18 && fuel.right > .05f;
  if (!canTransfer) fuel.transferring = false;
  else if (fuel.transferring && fuel.left >= fuel.capacity - .05f) fuel.transferring = false;
  else if (!fuel.transferring && fuel.left < fuel.capacity - .5f) fuel.transferring = true;
  if (fuel.transferring) {
    float move = fminf(fminf(Da40ng::transferGph / 3600 * dt, fuel.right), fuel.capacity - fuel.left);
    fuel.right -= move;
    fuel.left += move;
  }
  if (f.fuelLeakLeft) fuel.left = fmaxf(0, fuel.left - 6.f / 3600 * dt);
  if (f.fuelLeakRight) fuel.right = fmaxf(0, fuel.right - 6.f / 3600 * dt);

  // ---- Starting: ENGINE MASTER on (glow when cold), then the key to START cranks until the
  // FADEC catches it. VOTER on a failed lane stops it.
  bool laneOk = s.voter == 1 ? !f.ecuA : s.voter == 2 ? !f.ecuB : !(f.ecuA && f.ecuB);
  bool canRun = e.ecuPowered && fuel.pressureBar > 3 && !f.engine && laneOk;
  e.cranking = e.starter && !e.running && el.busVolts > 14;
  if (e.cranking) {
    e.crankTime += dt;
    float needed = e.coolant < 0 ? 4.2f : e.coolant < 20 ? 2.8f : 1.6f;
    if (e.glow > 0) needed += 2;
    if (canRun && e.crankTime > needed) {
      e.running = true;
      e.sinceCatch = 0;
    }
  } else {
    e.crankTime = 0;
  }
  if (e.running && !canRun) e.running = false;
  e.sinceCatch += dt;

  // ---- ECU test: hold the button at idle on the ground. Each lane in turn takes the engine up
  // to above 1900 RPM and checks the propeller governor; ECU A FAIL and ECU B FAIL show throughout.
  // It does not start unless the VOTER is in AUTO (AFM 4A.6.4).
  bool testAllowed = e.running && ground && air.controls.powerLever < .05f && (e.ecuTest >= 0 || s.voter == 0);
  if (!s.ecuTest) e.ecuTest = -1;
  else if (e.ecuTest < 0 && testAllowed && e.rpm < 1000) e.ecuTest = 0;
  else if (e.ecuTest >= 0 && !testAllowed) e.ecuTest = -1;
  if (e.ecuTest >= 0) e.ecuTest += dt;
  bool testing = e.ecuTest > .3f && e.ecuTest < 21;
  e.ecuAFail = (f.ecuA && e.ecuPowered) || (testing && e.ecuPowered);
  e.ecuBFail = (f.ecuB && e.ecuPowered) || (testing && e.ecuPowered);

  // ---- The FADEC: the power lever asks for a load, 0 to 100 %; the turbocharger gives 100 % near
  // sea level and about 92 % at 12,000 ft (AFM 5.3.11); on the ground the propeller standing in
  // still air takes a little less.
  float lever = air.controls.powerLever;
  float paFt = flight.altitude / foot;
  float avail = fminf(flight.available() / flight.shaftPower, 1 - .08f * clampf((paFt - 3000) / 9000, 0, 1));
  if (ground) avail = fminf(avail, .94f + .06f * clampf(ias / 50, 0, 1));
  float idleLoad = ground ? .07f : .02f;
  float wanted = 0;
  if (e.running) {
    wanted = fmaxf(idleLoad, fminf(lever, avail));
    if (f.ecuA != f.ecuB) wanted = fminf(wanted, avail);  // One lane flies the engine alone.
    if (e.ecuTest >= 0 && e.ecuTest < 21) wanted = eng::loadForRpm(eng::ecuTestRpm(fmodf(e.ecuTest, 10.5f)));
  }
  e.load = lag(e.load, wanted, wanted > e.load ? 1.f : .5f, dt);

  // Propeller: the governor's setpoint from the lever, unless the blades are on the fine stop.
  float rpmTarget = 0;
  if (e.running) {
    rpmTarget = fminf(Da40ng::rpmSchedule(lever), eng::rpmFinePitch(e.load, ias));
    if (e.ecuTest >= 0 && e.ecuTest < 21) rpmTarget = eng::ecuTestRpm(fmodf(e.ecuTest, 10.5f));
    if (e.sinceCatch < 2.2f) rpmTarget = fmaxf(rpmTarget, 960);  // The start's overshoot.
  } else if (!e.cranking) {
    // A windmilling propeller on a stopped AE300, on its fine-pitch stop: it turns the engine
    // through the gearbox at about 1000 RPM at the glide speed, faster as the air is, and stops
    // below about 40 KIAS. [EST]
    rpmTarget = 1000 * sqrtf(clampf((ias - 40) / 48, 0, 2));
  }
  if (e.cranking) e.rpm = approach(e.rpm, 215 + 25 * sinf(float(simTime) * 16), 300, dt);
  else e.rpm = lag(e.rpm, rpmTarget, e.running ? (e.sinceCatch < 4 ? .9f : .7f) : 1.3f, dt);
  // On its fine-pitch stop the propeller's thrust is held by its RPM, not by the power.
  bool fineStop = e.running && eng::rpmFinePitch(e.load, ias) < Da40ng::rpmSchedule(lever);
  float revs = e.rpm / 60;
  flight.thrustLimit = fineStop ? Da40ng::staticThrust * flight.density() * revs * revs * powf(Da40ng::propDiameter, 4) : 1e9f;

  // Fuel flow: from the load only (AFM 5.3.2).
  float flow = e.running ? Da40ng::fuelFlow(e.load) : e.cranking && canRun ? .4f : 0;
  e.fuelFlow = lag(e.fuelFlow, flow, .8f, dt);
  if (e.fuelFlow > 0 && tank) {
    float burn = e.fuelFlow / 3600 * dt;
    if (s.fuelSelector == 2) {
      // EMERGENCY: the pump draws about 45 gal/h from the right; what the engine does not burn
      // returns to the left.
      float drawn = fminf(fuel.right, Da40ng::emergencyGph / 3600 * dt);
      fuel.right -= drawn;
      fuel.left = fminf(fuel.capacity, fuel.left + fmaxf(0, drawn - burn));
    } else {
      fuel.left = fmaxf(0, fuel.left - burn);
    }
    fuel.used += burn;
  }

  // ---- Temperatures: each follows a target set by the load, the cooling air and the outside
  // air, at its own pace (the gearbox slowest). Thermostat-held once warm.
  float L = e.load;
  float cool = clampf((ias - 70) / 60, 0, 1);
  float dOat = oat - 15;
  if (f.coolantLeak) e.coolantLevel = fmaxf(0, e.coolantLevel - dt / 240);
  if (f.oilLeak) e.oilQuantity = fmaxf(0, e.oilQuantity - dt / 300);
  float coolantTarget = oat, oilTarget = oat, gearTarget = oat;
  if (e.running) {
    coolantTarget = 70 + 18 * L + 15 * fmaxf(0, L - .5f) - 3 * cool + .25f * dOat - (ground && L < .12f ? 2 : 0);
    if (e.coolantLevel < .4f) coolantTarget += 70 * (.4f - e.coolantLevel) / .4f;
    oilTarget = 60 + 50 * L - 4 * cool + .3f * dOat + 35 * (1 - e.oilQuantity);
    gearTarget = 38 + 52 * L - 3 * cool + .4f * dOat + (f.gearboxHot ? 55 : 0);
  }
  e.coolant = lag(e.coolant, coolantTarget, e.running ? 200 : 1500, dt);
  e.oil = lag(e.oil, oilTarget, e.running ? 330 : 1800, dt);
  e.gearbox = lag(e.gearbox, gearTarget, e.running ? 560 : 2000, dt);
  // Fuel temperature: the returned fuel warms the tanks, more as they empty; the left (feed) tank a little more.
  float emptyL = 1 - fuel.left / fuel.capacity, emptyR = 1 - fuel.right / fuel.capacity;
  e.fuelTemp = lag(e.fuelTemp, e.running ? oat + 4 + 14 * L + 8 * emptyL : oat, e.running ? 1800 : 3600, dt);
  fuel.tempRight = lag(fuel.tempRight, e.running ? oat + 2 + 10 * L + 6 * emptyR : oat, e.running ? 1800 : 3600, dt);

  // ---- Oil pressure: the pump's speed, thicker cold oil (to the relief valve's 6.2 bar), less oil.
  float pressure = e.running || e.cranking ? eng::oilPressureWarm(e.rpm) : 0;
  if (pressure > 0 && e.oil < 80) pressure += 2 * (80 - e.oil) / 60 * clampf(e.rpm / 700, 0, 1);
  pressure = fminf(pressure, 6.2f) * clampf(e.oilQuantity / .4f, 0, 1);
  e.oilPressure = lag(e.oilPressure, pressure, pressure > e.oilPressure ? .5f : .9f, dt);
}

// ---- The pilot's hands and the servos -----------------------------------------------------------
void stepControls(float dt) {
  Controls& c = air.controls;
  // Flaps travel to the switch.
  air.flaps = approach(air.flaps, float(c.flapSwitch), 2 / Da40ng::flapTravel, dt);
  applyFlaps();
  // Trim: electric, about 6 s end to end.
  if (c.trimRate != 0) air.trim = clampf(air.trim + c.trimRate * dt / 6, -1, 1);
  air.trimSpeedKt = Airframe::trimToSpeed(air.trim);
  flight.throttle = air.engine.load;

  float ias = fmaxf(1, flight.ias), v = fmaxf(12, flight.trueAirspeed());
  if (air.servos && !flight.wheels) {
    // The servos drive the attitude the autopilot asks for, no faster than the GFC 700's servos
    // move the surfaces (the autopilot shapes its own commands well inside these). Their slip
    // clutches let a pilot overpower them: stick travel beyond about 30 % moves the aircraft
    // against the servo, which then holds its full clutch force the other way.
    auto move = [&](float now, float wanted, float rate) { return approach(now, wanted, rate, dt); };
    auto over = [](float input) { return fabsf(input) > .3f ? (input - copysignf(.3f, input)) / .7f : 0.f; };
    float pilotRoll = over(c.aileron), pilotPitch = over(c.elevator);
    flight.commandBank = clampf(move(flight.commandBank, clampf(air.servoBank, -45, 45), 7) + pilotRoll * 25 * dt, -85, 85);
    flight.commandPitch = clampf(move(flight.commandPitch, clampf(air.servoPitch, -20, 25), 3.5f) + pilotPitch * 7 * dt, -60, 60);
    // The pitch servo's effort, in elevator travel (+ nose up), up to its clutch's force: the
    // elevator that holds this load at this trim (the hands-off law below, solved for the elevator),
    // and against the pilot's hand, which below the clutch's force (30 % of travel) the servo holds
    // off. Overpowered, the clutch slips at its full force the other way, whatever the trim.
    // Autotrim runs the trim to unload it, at the electric trim's speed, slower when fast: against
    // a pilot holding a force it trims the way that balances the hand; against a pilot who
    // overpowers the servo it runs on to the stop, as it does in the aircraft (PG 383, 388).
    const float clutch = .3f;
    float speedShare = ias / air.trimSpeedKt;
    float authority = clampf(ias * ias / (70 * 70), .25f, 1.6f);
    float hold = (flight.load - speedShare * speedShare) / (2.6f * authority);
    float effort = pilotPitch != 0 ? -copysignf(clutch, c.elevator) : clampf(hold - c.elevator, -clutch, clutch);
    float rollEffort = pilotRoll != 0 ? -copysignf(clutch, c.aileron) : -c.aileron;
    servoEffortPitch = lag(servoEffortPitch, effort, .8f, dt);
    servoEffortRoll = lag(servoEffortRoll, rollEffort, .8f, dt);
    float metRate = .1f * clampf(1.6f - ias / 150, .45f, 1.f);  // trim travel per second
    if (!trimServoFailed && fabsf(servoEffortPitch) > .015f) air.trim = clampf(air.trim + clampf(.6f * servoEffortPitch, -metRate, metRate) * dt, -1, 1);
    air.trimSpeedKt = Airframe::trimToSpeed(air.trim);
    return;
  }
  servoEffortPitch = servoEffortRoll = 0;
  if (flight.wheels) {
    // On its wheels the elevator only lifts the nose, harder with speed.
    float authority = clampf(ias * ias / (60 * 60), 0, 1.2f);
    float wanted = clampf(c.elevator * 14 * authority + (air.flaps > .5f ? 0 : 0), 0, 14);
    flight.commandPitch = approach(flight.commandPitch, wanted, 8, dt);
    flight.commandBank = 0;
    return;
  }
  // Roll: the ailerons ask for a roll rate, up to 60 deg/s at full deflection and speed.
  float rollAuthority = clampf(ias / 90, .3f, 1.2f);
  flight.commandBank = clampf(flight.commandBank + c.aileron * 60 * rollAuthority * dt, -85, 85);
  // Pitch: the elevator asks for a load factor over the trimmed one; the aircraft pitches at the
  // rate that load turns its path. At the trimmed speed, hands off, that load is the one that
  // holds the path, so it flies on as trimmed.
  float speedShare = ias / air.trimSpeedKt;
  float nz = speedShare * speedShare + c.elevator * 2.6f * clampf(ias * ias / (70 * 70), .25f, 1.6f);
  float gamma = atan2f(flight.airUp(), flight.airAlong());
  float level = cosf(flight.bank * rad) * cosf(gamma);
  float q = (nz - level) * g / v / rad;  // deg/s
  q = clampf(q, -15, 15);
  // Long-period damping (the phugoid stays, as in the aircraft, but dies away in a minute or so).
  q -= flight.vertical * .025f;
  flight.commandPitch = clampf(flight.commandPitch + q * dt, -60, 60);
  if (fabsf(flight.commandPitch - flight.pitch) > 6) flight.commandPitch = flight.pitch + copysignf(6, flight.commandPitch - flight.pitch);
}

void stepGround(float dt) {
  Controls& c = air.controls;
  if (!flight.wheels) return;
  // Nosewheel caster and differential brakes: rudder steers through the brakes and the
  // rudder's air; brakes slow it.
  float gs = flight.groundAlong();
  float steer = c.rudder * 22 * clampf(fabsf(gs) / 4, 0, 1) + (c.brakeRight - c.brakeLeft) * 18 * clampf(fabsf(gs) / 2, 0, 1);
  flight.heading = fmodf(flight.heading + steer * dt + 360, 360);
  float brake = c.parkingBrake ? 1 : (c.brakeLeft + c.brakeRight) / 2;
  if (brake > 0 && gs > 0) flight.forward = fmaxf(-flight.windAlong(), flight.forward - brake * 3.2f * dt);
  if (c.parkingBrake && flight.forward + flight.windAlong() > 0) flight.forward = fmaxf(-flight.windAlong(), flight.forward - 6 * dt);
}

void stepSlip(float dt) {
  // The ball: rudder not matched to the turn. Adverse yaw from the roll rate.
  float rollRate = (flight.bank - prevBank) / fmaxf(1e-3f, dt);
  float wanted = air.servos ? 0 : -.18f * air.controls.rudder + .0016f * rollRate;
  if (flight.wheels) wanted = 0;
  air.slip = lag(air.slip, clampf(wanted, -.35f, .35f), .4f, dt);
  // Rudder alone turns the aircraft a little (a skid).
  if (!flight.wheels && !air.servos) flight.heading = fmodf(flight.heading + air.controls.rudder * 2.5f * dt + 360, 360);
}

void readControls() {
  float* in = controlIn;
  Controls& c = air.controls;
  Switches& s = air.switches;
  Failures& f = air.failures;
  c.aileron = clampf(in[CAileron], -1, 1);
  c.elevator = clampf(in[CElevator], -1, 1);
  c.rudder = clampf(in[CRudder], -1, 1);
  c.powerLever = clampf(in[CPowerLever], 0, 1);
  c.flapSwitch = int(clampf(in[CFlapSwitch], 0, 2) + .5f);
  c.trimRate = clampf(in[CTrimRate], -1, 1);
  c.brakeLeft = clampf(in[CBrakeLeft], 0, 1);
  c.brakeRight = clampf(in[CBrakeRight], 0, 1);
  c.parkingBrake = in[CParkingBrake] != 0;
  air.servos = in[CServos] != 0;
  air.servoBank = in[CServoBank];
  air.servoPitch = in[CServoPitch];
  trimServoFailed = in[FTrimServo] != 0;
  bool wasMaster = s.engineMaster;
  s.battery = in[SBattery] != 0;
  s.alternator = in[SAlternator] != 0;
  s.avionics = in[SAvionics] != 0;
  s.engineMaster = in[SEngineMaster] != 0;
  s.start = in[SStart] != 0;
  s.fuelPump = in[SFuelPump] != 0;
  s.transferPump = in[STransferPump] != 0;
  s.pitotHeat = in[SPitotHeat] != 0;
  s.essentialBus = in[SEssentialBus] != 0;
  s.fuelSelector = int(in[SFuelSelector]);
  s.ecuBTest = in[SEcuBTest] != 0;
  (void)wasMaster;  // Glow starts when the ECU powers up (stepEngine).
  s.ecuTest = in[SEcuTest] != 0;
  s.voter = int(clampf(in[SVoter], 0, 2) + .5f);
  s.doorOpen = in[SDoorOpen] != 0;
  air.fuel.capacity = in[CTankCapacity] > 15 ? Da40ng::tankLongRange : Da40ng::tankStandard;
  f.starterStuck = in[FStarter] != 0;
  f.altnOvercurrent = in[FAltnAmps] != 0;
  f.pitotHeat = in[FPitotHeat] != 0;
  f.transferPump = in[FTransferPump] != 0;
  s.landingLight = in[SLandingLight] != 0;
  s.taxiLight = in[STaxiLight] != 0;
  s.positionLights = in[SPositionLights] != 0;
  s.strobes = in[SStrobes] != 0;
  s.emergency = in[SEmergency] != 0;
  f.alternator = in[FAlternator] != 0;
  f.engine = in[FEngine] != 0;
  f.oilLeak = in[FOilLeak] != 0;
  f.coolantLeak = in[FCoolantLeak] != 0;
  f.ecuA = in[FEcuA] != 0;
  f.ecuB = in[FEcuB] != 0;
  f.fuelLeakLeft = in[FFuelLeakLeft] != 0;
  f.fuelLeakRight = in[FFuelLeakRight] != 0;
  f.pitotBlocked = in[FPitot] != 0;
  f.staticBlocked = in[FStatic] != 0;
  f.fuelPressure = in[FFuelPressure] != 0;
  f.gearboxHot = in[FGearboxHot] != 0;
  flight.setWind(in[WWindFrom], in[WWindKt]);
  flight.gustiness = fmaxf(0, in[WGusts]);
  flight.isaDeviation = in[WIsaDev];
  flight.seaLevelPa = in[WSeaLevelHpa] * 100;
  if (!isnan(in[CTrimSet])) {
    air.trim = Airframe::speedToTrim(in[CTrimSet]);
    controlIn[CTrimSet] = NAN;
  }
}

void writeState() {
  double* o = stateOut;
  double lat = latitudeNow(), lon = longitudeNow();
  float ge = flight.groundEast(), gn = flight.groundNorth();
  o[Time] = simTime;
  o[Latitude] = lat;
  o[Longitude] = lon;
  o[AltitudeFt] = flight.altitude / foot;
  o[HeightFt] = flight.height / foot;
  o[GroundFt] = flight.ground / foot;
  o[Bank] = flight.bank;
  o[Pitch] = flight.pitch;
  o[HeadingTrue] = flight.heading;
  o[TrackTrue] = hypotf(ge, gn) > .5f ? fmodf(atan2f(ge, gn) / rad + 360, 360) : flight.heading;
  o[Ias] = flight.ias + Da40ng::airspeedError(flight.ias, air.flaps);  // Indicated: the calibrated, and the indicator's error.
  o[Tas] = flight.trueAirspeed() / knot;
  o[GroundSpeedKt] = hypotf(ge, gn) / knot;
  o[VerticalFpm] = flight.vertical / foot * 60;
  o[Load] = flight.load;
  o[TurnRate] = flight.turn;
  o[Slip] = air.slip;
  o[Stalled] = flight.stalled;
  o[StallWarning] = flight.approaching && !flight.wheels;
  o[OnGround] = flight.wheels;
  o[Crashed] = flight.crashed;
  // Pressure altitude: the height in the standard atmosphere with this static pressure.
  float p = flight.pressure();
  o[PressureAltFt] = (1 - powf(p / 101325, 1 / 5.25588f)) / 2.25577e-5f / foot;
  o[StaticHpa] = p / 100;
  o[OatC] = flight.temperature() - 273.15f;
  float wk = hypotf(flight.windEast, flight.windNorth);
  o[WindFromTrue] = fmodf(atan2f(-flight.windEast, -flight.windNorth) / rad + 360, 360);
  o[WindKt] = wk / knot;
  o[MagVar] = ::magneticVariation(lat, lon, flight.altitude / 1000, decimalYearNow);
  o[Flaps] = air.flaps;
  o[Trim] = air.trim;
  o[TrimSpeed] = air.trimSpeedKt;
  const Engine& e = air.engine;
  o[EngRunning] = e.running;
  o[EngLoad] = e.load * 100;
  o[EngRpm] = e.rpm;
  o[Coolant] = e.coolant;
  o[OilTemp] = e.oil;
  o[Gearbox] = e.gearbox;
  o[FuelTemp] = e.fuelTemp;
  o[OilPress] = e.oilPressure;
  o[FuelFlow] = e.fuelFlow;
  o[Glow] = e.glow;
  o[FuelLeft] = air.fuel.left;
  o[FuelRight] = air.fuel.right;
  o[FuelAuxLeft] = air.fuel.auxLeft;
  o[FuelAuxRight] = air.fuel.auxRight;
  o[FuelUsed] = air.fuel.used;
  o[BusVolts] = air.electrics.busVolts;
  o[BattAmps] = air.electrics.battAmps;
  o[BattCharge] = air.electrics.battCharge;
  o[EcuBackup] = air.electrics.ecuBackup;
  o[PitchRate] = air.pitchRate;
  o[RollRate] = air.rollRate;
  o[YawRate] = air.yawRate;
  o[CommandBank] = flight.commandBank;
  o[CommandPitch] = flight.commandPitch;
  float alpha = remainderf(flight.pitch * rad + flight.incidence - atan2f(flight.airUp(), flight.airAlong()), 2 * PI);
  o[AlphaShare] = alpha / flight.stallAlpha;
  o[GustAlong] = flight.gustAlong;
  o[GustUp] = flight.gustUp;
  o[ThrottleShare] = flight.throttle;
  o[Cranking] = e.cranking;
  o[FuelPressure] = air.fuel.pressure;
  // Density altitude from the density.
  float rho = flight.density();
  o[DensityAltFt] = (1 - powf(rho / 1.225f, 1 / 4.2559f)) / 2.25577e-5f / foot;
  o[EastM] = flight.east;
  o[NorthM] = flight.north;
  const Electrics& el = air.electrics;
  o[AltAmps] = el.altAmps;
  o[AltOnline] = el.altOnline;
  o[EcuPowered] = e.ecuPowered;
  o[EcuAFail] = e.ecuAFail;
  o[EcuBFail] = e.ecuBFail;
  o[Starter] = e.starter;
  o[FuelXfer] = air.fuel.transferring;
  o[FuelTempR] = air.fuel.tempRight;
  o[CoolantLow] = e.coolantLevel < .6f;
  o[DoorOpen] = air.switches.doorOpen;
  o[PitotHeatOn] = air.switches.pitotHeat && air.switches.battery && !air.failures.pitotHeat;
  o[PitotHeatFail] = air.switches.pitotHeat && air.failures.pitotHeat;
  o[FuelPressBar] = air.fuel.pressureBar;
  o[EcuTest] = e.ecuTest;
  o[TankCapacity] = air.fuel.capacity;
  o[OilQuantity] = e.oilQuantity;
  o[ServoEffortPitch] = servoEffortPitch;
  o[ServoEffortRoll] = servoEffortRoll;
}

void stepOnce(float dt) {
  prevBank = flight.bank;
  prevPitch = flight.pitch;
  prevHeading = flight.heading;
  stepControls(dt);
  stepEngine(dt);
  float ground = groundAt(latitudeNow(), longitudeNow());
  flight.setGround(ground, dt);
  flight.step(dt);
  stepGround(dt);
  stepSlip(dt);
  air.rollRate = (flight.bank - prevBank) / dt;
  air.pitchRate = (flight.pitch - prevPitch) / dt;
  air.yawRate = remainderf(flight.heading - prevHeading, 360) / dt;
  simTime += dt;
  hostMillis = uint32_t(simTime * 1000) + 1;
}
}  // namespace

extern "C" {
EXPORT("controls") float* controls() { return controlIn; }
EXPORT("state") double* state() { return stateOut; }
EXPORT("controlCount") int controlCount() { return CCount; }
EXPORT("stateCount") int stateCount() { return SCount; }

EXPORT("init") void init(float year) {
  decimalYearNow = year;
  for (float& v : controlIn) v = 0;
  controlIn[SBattery] = controlIn[SAlternator] = controlIn[SAvionics] = controlIn[SEngineMaster] = 1;
  controlIn[SFuelSelector] = 1;
  controlIn[WWindFrom] = 250;
  controlIn[WWindKt] = 10;
  controlIn[WGusts] = flight.lightGusts;
  controlIn[WSeaLevelHpa] = 1013.25f;
  controlIn[CTrimSet] = NAN;
  controlIn[CTankCapacity] = Da40ng::tankStandard;
  fitWing();
  readControls();
}

// Puts the aircraft at a place, `feet` above the geoid (or `onGround`, on its wheels there), on a
// true heading, at `kias` (level, in trim, the power that holds it), engine running or not.
EXPORT("place") void place(double latitude, double longitude, float feet, float heading, float kias, int onGround, int running) {
  originLatitude = latitude;
  originLongitude = longitude;
  flight.east = flight.north = 0;
  flight.crashed = false;
  float ground = groundAt(latitude, longitude);
  flight.ground = ground;
  readControls();
  Engine& e = air.engine;
  e.running = running;
  e.glow = 0;
  e.cranking = false;
  // A running engine is already fed: without this the first step finds no fuel pressure and stops it.
  air.fuel.pressure = running && air.switches.engineMaster ? 1 : 0;
  air.fuel.pressureBar = running && air.switches.engineMaster ? 5.6f : 1;
  air.fuel.transferring = false;
  e.ecuPowered = air.switches.engineMaster && air.switches.battery;
  eng::wasEcuPowered = e.ecuPowered;
  e.ecuTest = -1;
  e.ecuAFail = e.ecuBFail = false;
  e.starter = false;
  e.sinceCatch = 99;
  e.coolantLevel = e.oilQuantity = 1;
  air.electrics.battCharge = 1;
  air.electrics.ecuBackup = 1;
  air.electrics.altOnline = running;
  air.electrics.altExcite = running ? 5 : 0;
  if (onGround) {
    flight.altitude = ground;
    flight.height = 0;
    flight.groundRate = 0;
    flight.groundPending = false;
    flight.bank = flight.pitch = flight.commandBank = flight.commandPitch = 0;
    flight.heading = fmodf(heading + 360, 360);
    flight.forward = -flight.windAlong();
    flight.vertical = 0;
    flight.wheels = true;
    flight.stalled = flight.approaching = false;
    flight.ias = 0;
    flight.turn = 0;
    flight.load = 1;
    air.trim = Airframe::speedToTrim(78);
    e.load = running ? .07f : 0;
    e.rpm = running ? Da40ng::rpmGroundIdle : 0;
    e.fuelFlow = running ? Da40ng::fuelFlow(.07f) : 0;
  } else {
    flight.altitude = fmaxf(feet * foot, ground + 100 * foot);
    flight.height = flight.altitude - ground;
    flight.groundRate = 0;
    flight.groundPending = false;
    flight.wheels = false;
    flight.heading = fmodf(heading + 360, 360);
    flight.bank = flight.pitch = 0;
    flight.gustAlong = flight.gustUp = 0;
    flight.stalled = flight.approaching = false;
    // Level at the speed asked for: the true airspeed, then the attitude and load that hold it.
    kias -= Da40ng::airspeedError(kias, air.flaps);  // Calibrated.
    float tas = kias * knot / sqrtf(flight.density() / flight.seaLevel);
    flight.forward = tas;
    flight.vertical = 0;
    float load = flight.throttleFor(tas);
    e.load = load;
    air.controls.powerLever = clampf(load, 0, 1);  // The lever asks for the load directly.
    e.rpm = Da40ng::rpmSchedule(air.controls.powerLever);
    e.fuelFlow = Da40ng::fuelFlow(load);
    // The pitch that holds level: lift equals weight at this speed.
    float q = .5f * flight.density() * tas * tas * flight.area;
    float cl = flight.mass * flight.g / q;
    flight.pitch = flight.commandPitch = (cl / flight.liftSlope - flight.incidence) / rad;
    flight.commandBank = 0;
    flight.ias = kias;
    flight.load = 1;
    air.trim = Airframe::speedToTrim(kias);
  }
  float oatPlaced = flight.temperature() - 273.15f;
  if (running) {
    // Warm, as the targets in stepEngine would hold it at this load.
    float L = e.load, cool = onGround ? 0 : clampf((kias - 70) / 60, 0, 1), dOat = oatPlaced - 15;
    e.coolant = 70 + 18 * L + 15 * fmaxf(0, L - .5f) - 3 * cool + .25f * dOat;
    e.oil = 60 + 50 * L - 4 * cool + .3f * dOat;
    e.gearbox = 38 + 52 * L - 3 * cool + .4f * dOat;
    e.fuelTemp = oatPlaced + 4 + 14 * L;
    air.fuel.tempRight = oatPlaced + 2 + 10 * L;
    e.oilPressure = eng::oilPressureWarm(e.rpm);
  } else {
    e.coolant = e.oil = e.gearbox = e.fuelTemp = air.fuel.tempRight = oatPlaced;
    e.oilPressure = 0;
    e.rpm = 0;
  }
  air.electrics.busVolts = !air.switches.battery ? 0 : running ? 28 : 25.2f;
  air.electrics.altAmps = running ? 18 : 0;
  air.trimSpeedKt = Airframe::trimToSpeed(air.trim);
  writeState();
}

// Lever position the page should show after place(): the core chose it.
EXPORT("leverAfterPlace") float leverAfterPlace() { return air.controls.powerLever; }

// Fuel on board, US gal usable per main and auxiliary tank.
EXPORT("setFuel") void setFuel(float left, float right, float auxLeft, float auxRight) {
  air.fuel.left = left;
  air.fuel.right = right;
  air.fuel.auxLeft = auxLeft;
  air.fuel.auxRight = auxRight;
}
EXPORT("resetFuelUsed") void resetFuelUsed() { air.fuel.used = 0; }

// Steps `dt` seconds in steps of at most 20 ms, as the True Horizon page steps it.
EXPORT("step") void step(float dt) {
  readControls();
  dt = fminf(dt, .25f);
  while (dt > .02f) {
    stepOnce(.02f);
    dt -= .02f;
  }
  if (dt > 1e-4f) stepOnce(dt);
  writeState();
}

// ---- The terrain region -------------------------------------------------------------------------
EXPORT("regionBuffer") uint8_t* regionBuffer(uint32_t bytes) {
  free(region::blob);
  region::blob = static_cast<uint8_t*>(malloc(bytes));
  region::blobSize = region::blob ? bytes : 0;
  haveRegion = false;
  return region::blob;
}
EXPORT("regionReady") int regionReady() {
  haveRegion = region::decode();
  return haveRegion ? int(region::chunkCount) : -1;
}
EXPORT("height") float height(double latitude, double longitude) { return groundAt(latitude, longitude); }
// Heights, metres, of an nx by ny grid from (north, west), `step` degrees of latitude and of
// longitude apart, read from the coarsest level that still has a sample per cell. Water is
// returned as -1000 - height, so the page can colour it.
float gridOut[512 * 512];
// Beside it, each point's water fraction (0..1): the four samples' water bits, bilinear. The map
// draws the 0.5 contour of it, anti-aliased, so shorelines stay smooth at close ranges.
float gridWaterOut[512 * 512];
EXPORT("gridWater") float* gridWater() { return gridWaterOut; }
EXPORT("grid") float* grid(double north, double west, double stepLat, double stepLon, int nx, int ny) {
  if (nx * ny > 512 * 512) return gridOut;
  int k = 0;
  double per = 3600 / region::base;
  while (k + 1 < region::levels && stepLat * per / double(1 << (k + 1)) >= 1) k++;
  double scale = per / double(1 << k);
  for (int y = 0; y < ny; y++)
    for (int x = 0; x < nx; x++) {
      if (!haveRegion) {
        gridOut[y * nx + x] = 0;
        gridWaterOut[y * nx + x] = 0;
        continue;
      }
      double r = (90 - (north - y * stepLat)) * scale, c = (west + x * stepLon + 180) * scale;
      long i = long(floor(r)), j = long(floor(c));
      float fr = float(r - i), fc = float(c - j);
      int16_t a = region::at(k, i, j), b = region::at(k, i, j + 1), cc = region::at(k, i + 1, j), d = region::at(k, i + 1, j + 1);
      float h = (region::metres(a) * (1 - fc) + region::metres(b) * fc) * (1 - fr) + (region::metres(cc) * (1 - fc) + region::metres(d) * fc) * fr;
      bool water = (a & 1) && (b & 1) && (cc & 1) && (d & 1);
      gridOut[y * nx + x] = water ? -1000 - h : h;
      // The water bits at the finest level that really covers the point (outside a level's box its
      // samples copy the level above's bits, whose steps would show): bilinear there.
      int e = k;
      double re = r, ce = c;
      while (e + 1 < region::levels) {
        const region::Level& l = region::level[e];
        long lr = (long(floor(re)) >> 8) - l.row, lc = (long(floor(ce)) >> 8) - l.col;
        if (lr >= 0 && lc >= 0 && lr < l.rows && lc < l.cols) break;
        e++;
        re *= 0.5;
        ce *= 0.5;
      }
      // A tent of radius 2 samples about the point smooths the mask's steps (a one-sample-wide
      // river still reaches 0.5 along its middle).
      constexpr float R = 2.0f;
      long r0 = long(ceil(re - R)), r1 = long(floor(re + R)), c0 = long(ceil(ce - R)), c1 = long(floor(ce + R));
      float sum = 0, wsum = 0;
      for (long ii = r0; ii <= r1; ii++) {
        float wr = 1 - float(fabs(double(ii) - re)) / R;
        if (wr <= 0) continue;
        for (long jj = c0; jj <= c1; jj++) {
          float w = wr * (1 - float(fabs(double(jj) - ce)) / R);
          if (w <= 0) continue;
          sum += w * float(region::at(e, ii, jj) & 1);
          wsum += w;
        }
      }
      gridWaterOut[y * nx + x] = wsum > 0 ? sum / wsum : float(water);
    }
  return gridOut;
}
EXPORT("runways") const uint8_t* runways() { return haveRegion ? region::runwayBytes : nullptr; }
EXPORT("runwayCount") int runwayCount() { return haveRegion ? int(region::runwayCount) : 0; }
EXPORT("obstacles") const uint8_t* obstacles() { return haveRegion ? region::obstacleBytes : nullptr; }
EXPORT("obstacleCount") int obstacleCount() { return haveRegion ? int(region::obstacleCount) : 0; }
EXPORT("magVar") float magVar(double latitude, double longitude) { return ::magneticVariation(latitude, longitude, 0, decimalYearNow); }
EXPORT("malloc") void* exportMalloc(uint32_t bytes) { return malloc(bytes); }
}
