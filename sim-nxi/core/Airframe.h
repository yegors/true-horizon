#pragma once
// The DA40 NG around True Horizon's FlightModel: what a pilot's hands and the aircraft's systems
// add to the point mass. The FlightModel is the one the True Horizon panel flies, given the DA40
// NG's own polar and propeller (Da40ng below, fitted to the AFM); this layer sets its public inputs
// (commandBank, commandPitch, throttle) and its coefficients (flaps), so both avionics fly one
// aircraft.
//
//   Controls   A yoke, rudder pedals, power lever, flap switch, trim and toe brakes, turned into
//              the bank and pitch the FlightModel is asked for. The elevator asks for a load
//              factor against the trimmed speed, so the aircraft is speed-stable as a real one
//              is: let go and it returns towards the trimmed speed; bank and hold the yoke still
//              and it descends. An autopilot drives the same two commands through its servos.
//   Flaps      UP, T/O, LDG: more lift (the stall speeds of the profile), more drag, travel time.
//   Engine     The Austro AE300 under its FADEC: power lever to load, the propeller governed by
//              the FADEC's schedule, temperatures that follow the load and the cooling air, oil
//              pressure from RPM and oil temperature, fuel flow from the delivered power.
//   Fuel       The left (main) tank feeds the engine; the right (auxiliary) tank is moved to it
//              by the transfer pump. The fuel valve: NORMAL, EMERGENCY (feeds from the right), OFF.
//   Electrics  Battery, alternator, the essential bus, the ECU backup battery, glow and starter.
//
// Figures marked AFM are from the DA40 NG flight manual; the rest are ours, chosen so the gauges
// read as the aircraft's do in each phase, and gathered in `Da40ng` so one place holds them.
#include <math.h>
#include <stdint.h>

namespace airframe {
constexpr float rad = 0.017453293f, knot = 1852.f / 3600, foot = .3048f, g = 9.80665f;
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
inline float approach(float now, float target, float rate, float dt) {
  float d = target - now, step = rate * dt;
  return fabsf(d) <= step ? target : now + (d > 0 ? step : -step);
}
// First-order lag towards a target, with time constant `tau` seconds.
inline float lag(float now, float target, float tau, float dt) {
  return now + (target - now) * (1 - expf(-dt / fmaxf(1e-3f, tau)));
}

struct Da40ng {
  // Stall speeds at 1310 kg, power off, KCAS (AFM 5.3.5: 66, 62 and 60 KIAS; the indicator's error
  // near the stall is airspeedError's).
  static constexpr float stallUp = 63, stallTo = 59, stallLdg = 58;
  static constexpr float vfeTo = 108, vfeLdg = 98;
  // The airframe the polar was fitted with: 1,310 kg, 13.244 m2, the engine's 125 kW held to 16,400 ft
  // (the AFM's take-off rating is 123.5 kW; the fit below was made with 125 and is kept with it).
  static constexpr float massKg = 1310, wingAreaM2 = 13.244f, powerKw = 125, turboToFt = 16400;
  // Flap travel, seconds UP to LDG. Ours.
  static constexpr float flapTravel = 9;
  // The polar and the propeller, fitted to the AFM's section 5 (performance.md in sim-nxi/docs):
  // parasite drag and the induced drag factor (e = .95 for the wing's aspect ratio of 10.2); the
  // 1.90 m MTV-6 propeller's blade efficiency, less near a standstill; the windmilling propeller
  // sized so the glide is the AFM's 9.7 at 88 KIAS and best there (3.1.2, 5.3.15).
  static constexpr float parasite = .0292f, induced = .0328f;
  static constexpr float propDiameter = 1.9f, bladeEfficiency = .776f, bladeStall = .145f;
  static constexpr float windmillPower = 20800, windmillBlades = .0048f;
  // The propeller's static thrust coefficient on its fine-pitch stop, T = c rho n^2 D^4: at the
  // ground idle's 710 RPM it gives less than the wheels' rolling friction, so the aircraft stands
  // at idle; at full power it does not limit. [EST]
  static constexpr float staticThrust = .16f;
  // Extra parasite drag with flaps, as a share of the clean figure: from the take-off climb (5.3.8)
  // and the go-around climb (5.3.14).
  static constexpr float flapDragTo = .50f, flapDragLdg = 1.87f;
  // The airspeed indicator's error, KIAS less KCAS, against KCAS (AFM 5.3.1; at the stall, 5.3.5).
  static float airspeedError(float kcas, float flaps) {
    static const float cas[] = {0, 40, 58, 63, 70, 79, 89, 93, 138, 149, 159, 170};
    static const float up[] = {0, 0, 3, 3, 0, 1, 1, 2, 2, 1, 1, 0};
    static const float to[] = {0, 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    static const float ldg[] = {0, 0, 2, 1, 1, 2, 1, 0, 0, 0, 0, 0};
    auto at = [&](const float* e) {
      if (kcas <= cas[0]) return e[0];
      for (int i = 1; i < 12; i++)
        if (kcas <= cas[i]) return e[i - 1] + (e[i] - e[i - 1]) * (kcas - cas[i - 1]) / (cas[i] - cas[i - 1]);
      return e[11];
    };
    float f = clampf(flaps, 0, 2);
    return f <= 1 ? at(up) + (at(to) - at(up)) * f : at(to) + (at(ldg) - at(to)) * (f - 1);
  }
  // Trim: the speed held hands-off at the trim wheel's ends. Ours.
  static constexpr float trimFastKt = 165, trimSlowKt = 58;
  // Engine. AE300: 123.5 kW at 100 % load (AFM 2.4). The FADEC sets the propeller RPM from the
  // power lever: 2150 at idle, 1800 at 20 %, 2100 at 92 %, 2300 at 100 % (AFM 7.9.3), unless the
  // propeller sits on its fine-pitch stop, as it does on the ground at idle: 710 +/- 30 (AFM 4A.5.3).
  static constexpr float rpmGroundIdle = 710, rpmMax = 2300;
  static float rpmSchedule(float demand) {  // demand 0..1
    float l = demand * 100;
    if (l <= 20) return 2150 - 17.5f * l;
    if (l <= 92) return 1800 + (300.f / 72) * (l - 20);
    return 2100 + 25 * (l - 92);
  }
  // Fuel flow, US gal/h, against the load only (AFM 5.3.2 and the cruise tables).
  static float fuelFlow(float load) {  // load 0..1
    static const float pct[] = {0, 5, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90, 92, 100, 110};
    static const float gph[] = {.75f, .9f, 2.9f, 3.3f, 3.7f, 4.0f, 4.4f, 4.7f, 5.1f, 5.6f, 6.1f, 6.6f, 7.1f, 7.6f, 8.1f, 8.3f, 9.4f, 10.8f};
    float l = load * 100;
    if (l <= 0) return gph[0];
    for (int i = 1; i < 18; i++)
      if (l <= pct[i]) return gph[i - 1] + (gph[i] - gph[i - 1]) * (l - pct[i - 1]) / (pct[i] - pct[i - 1]);
    return gph[17];
  }
  // Fuel (AFM 2.14, 7.9.4). The LEFT tank is the main tank and feeds the engine; the RIGHT is the
  // auxiliary, moved to the left by the electric transfer pump at about 1 US gal/min. 14 US gal
  // usable each (19.5 with the long-range tanks); the gauges read no more than 14.
  static constexpr float tankStandard = 14, tankLongRange = 19.5f, gaugeMax = 14;
  static constexpr float transferGph = 60, emergencyGph = 45;
  // Kept for the code that still names them.
  static constexpr float mainUsable = 14, auxUsable = 5, unusable = .5f;
};

enum Flap : int { FlapUp = 0, FlapTo = 1, FlapLdg = 2 };

struct Controls {
  float aileron = 0, elevator = 0, rudder = 0;  // -1..1. Elevator +1 is full aft (nose up).
  float powerLever = 0;                         // 0 idle, 1 full.
  int flapSwitch = FlapUp;
  float trimRate = 0;                           // -1 nose down .. 1 nose up, while held.
  float brakeLeft = 0, brakeRight = 0;          // 0..1.
  bool parkingBrake = false;
};

struct Switches {
  bool battery = true, alternator = true, avionics = true, engineMaster = true, start = false;
  bool fuelPump = false, transferPump = false, pitotHeat = false;
  bool essentialBus = false;  // Essential bus switch: only the essential loads.
  int fuelSelector = 1;       // The fuel valve: 0 OFF, 1 NORMAL (left tank), 2 EMERGENCY (right tank).
  bool ecuBTest = false, ecuSwap = false;
  bool ecuTest = false;       // ECU TEST button, held.
  int voter = 0;              // VOTER: 0 AUTO, 1 ECU A, 2 ECU B.
  bool doorOpen = false;      // Canopy or rear door not closed and latched.
  // The light switches (LANDING, TAXI, POSITION, STROBE) and the guarded EMERGENCY switch (the
  // standby horizon and flood light on their own dry battery: no load on the aircraft's buses).
  bool landingLight = false, taxiLight = false, positionLights = false, strobes = false, emergency = false;
};

// Failures a scenario may inject. Each is the aircraft's, never the display's.
struct Failures {
  bool alternator = false, engine = false, oilLeak = false, coolantLeak = false, ecuA = false, ecuB = false;
  bool fuelLeakLeft = false, fuelLeakRight = false, pitotBlocked = false, staticBlocked = false;
  bool fuelPressure = false, gearboxHot = false;
  bool starterStuck = false, altnOvercurrent = false, pitotHeat = false, transferPump = false;
};

struct Engine {
  bool running = true, cranking = false;
  bool ecuPowered = true, starter = false;
  float load = 0;          // Delivered share of 123.5 kW.
  float rpm = 0;           // Propeller.
  float coolant = 80, oil = 85, gearbox = 70, fuelTemp = 25;  // deg C. fuelTemp: the left tank's.
  float oilPressure = 3.5f;  // bar.
  float fuelFlow = 0;        // US gal/h.
  float glow = 0;            // Seconds of glow left; the GLOW annunciation is on while > 0.
  float crankTime = 0;
  float sinceCatch = 99;     // Seconds since the engine started running (the start overshoot).
  float ecuTest = -1;        // Seconds into the ECU test, -1 when not testing.
  bool ecuAFail = false, ecuBFail = false;  // What the ECUs report (faults and the test).
  float coolantLevel = 1;    // Expansion tank, 0..1; the COOL LVL switch below .6.
  float oilQuantity = 1;
};

struct Fuel {
  float left = 14, right = 14, auxLeft = 0, auxRight = 0;  // US gal usable. Left: main; right: auxiliary.
  float capacity = 14;                                     // Usable per tank: 14, or 19.5 long range.
  float used = 0;                                          // Since the totaliser was reset.
  float pressure = 0;                                      // Fuel feed, as a share of normal.
  float pressureBar = 0;                                   // Low-pressure supply, bar absolute.
  float tempRight = 20;                                    // Right tank, deg C.
  bool transferring = false;
};

struct Electrics {
  float busVolts = 0, battAmps = 0, loadAmps = 0, battCharge = 1;  // battCharge 0..1.
  float ecuBackup = 1;
  float altAmps = 0;          // Alternator output, including the battery's charge.
  bool altOnline = false;
  float altExcite = 0;        // Seconds the alternator has been turning fast enough.
  float rechargeAh = 0;       // What the battery still takes back after a start.
};

struct Airframe {
  Controls controls;
  Switches switches;
  Failures failures;
  Engine engine;
  Fuel fuel;
  Electrics electrics;
  float flaps = 0;  // 0 UP .. 1 T/O .. 2 LDG, moving.
  float trim = 0;   // -1 nose down .. 1 nose up.
  float trimSpeedKt = 100;
  float slip = 0;   // Inclinometer: lateral acceleration, g, right positive.
  float yawRate = 0;
  float pitchRate = 0, rollRate = 0;  // deg/s, of the aircraft's attitude.
  // The autopilot's servos: when engaged, the bank and pitch it asks for, which the aircraft is
  // driven to at the servos' rates; the pilot's yoke is then not read.
  bool servos = false;
  float servoBank = 0, servoPitch = 0;
  // Set from the fitted wing (fit), kept so flaps can scale them.
  float cleanLiftMax = 0, cleanParasite = 0, cleanIncidence = 0;
  float oatC = 15;

  // The trim wheel's speed: hands off, the elevator holds this.
  static float trimToSpeed(float t) {
    // Nose-up trim is slower. Uniform in 1/V^2 so the wheel's feel is even in load.
    float a = 1 / (Da40ng::trimFastKt * Da40ng::trimFastKt), b = 1 / (Da40ng::trimSlowKt * Da40ng::trimSlowKt);
    float s = (t + 1) / 2;
    return 1 / sqrtf(a + (b - a) * s);
  }
  static float speedToTrim(float kt) {
    float a = 1 / (Da40ng::trimFastKt * Da40ng::trimFastKt), b = 1 / (Da40ng::trimSlowKt * Da40ng::trimSlowKt);
    float s = (1 / (kt * kt) - a) / (b - a);
    return clampf(s * 2 - 1, -1, 1);
  }
};
}  // namespace airframe
