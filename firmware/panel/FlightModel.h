#pragma once
#include <math.h>
#include <stdint.h>
#include <utility>

// The touchscreen simulator's aircraft: a point mass flown by attitude (the pilot asks for a bank
// and a pitch, the aircraft rolls and pitches to them at its own rates, the air does the rest)
// over the real terrain, through moving and bumpy air.
//
// Height is kept above the geoid (`altitude`), as the aircraft's own. The host tells it the
// ground under it every frame (setGround), from the terrain store; height above the ground is
// the difference, so ASL and AGL are both true wherever it flies. It meets the ground as an
// aircraft does: gently enough, wings level and nose up, it lands and rolls; otherwise it has
// crashed and stops.
//
// The air is the ISA standard atmosphere (sea level 1013.25 hPa, 15 °C, `isaDeviation` warmer),
// so the altimeter reads true with 29.92 set on a standard day; or another day's sea-level pressure
// (`seaLevelPa`), when it reads true at sea level with that day's setting. Off standard it reads as a
// real one does: high in the cold, by the column's temperature off standard, low in the heat. It moves: a steady wind (`windEast`, `windNorth`,
// the air's own velocity) carries the aircraft over the ground, and gusts along the flight path
// and up and down (first-order Dryden, `gustiness` their size) change the airspeed and the angle
// of attack, so the speed wanders and the ride bumps as in real air. On its wheels the wind
// still blows over the wing, but the aircraft goes where its wheels roll. The gusts also blow across
// the heading, so the track wanders, and roll and pitch the aircraft (`roughness`, degrees of each
// for each m/s of gust): turbulence that only changed the airspeed left the attitude as steady as a
// simulator's, which the air never is. Air rising or sinking over a wider area (`rise`: a thermal, a
// downdraft, a mountain wave, set by the host for where the aircraft is) carries the aircraft with
// it at the same airspeed. A change of the wind (`shiftWind`) is a shear: the aircraft keeps its
// speed over the ground for that moment, so its airspeed takes the change.
//
// The wing is fitted to the aircraft profile (fit): its lift runs out at the profile's flaps-up
// stall speed, and with the flaps out (`flaps`, 1 for landing flap, half for take-off) at a lower one, the
// landing flap's at its stall speed with landing flap; the flaps lower the nose for a speed and add drag.
// Without them a climb at the take-off flap's VY flew 6 kt over the stall and a moderate gust stalled it,
// where the aircraft has 10. With the propeller windmilling and the flaps up it glides at the profile's
// best glide speed and ratio, so the simulator agrees with the panel's own glide reach. The mass, the wing's
// area and the engine's power are the profile's too (airframe): the most it may weigh, which its stall and
// glide figures are given at, and its power at 100 % load, held to the profile's turbo-to-ft (none without a
// turbocharger) and falling with density above as an unboosted engine's does (Gagg and Ferrar). The profile's
// performance tables make the rest (fitPerformance): the propeller's efficiency, a line through the climb
// table's speeds and one through the cruise table's; how much of the glide's drag is the windmilling
// propeller's, which power takes away; and the brakes, from the landing table. So each aircraft climbs, cruises
// and stops as its own manual says (SimValidation). What the profile does not hold is ours, for the bench only
// and never used for a decision: a propeller that gives no more than its static thrust; rolling at up to 40
// degrees a second and pitching at up to 12, each settling on what is asked within about half a second; the
// stall's break, the nose dropping onto the flight path once the wing is 2 degrees past its stall (heldAlpha);
// and the size of light gusts.
//
// A host that knows the aircraft better than the profile does (the G1000 NXi simulator, sim-nxi)
// may fly it on its own polar and propeller instead (fitPolar, then the propeller's figures): a
// parabolic polar, a propeller of real diameter whose thrust follows momentum theory (the
// slipstream's losses, so its efficiency falls at low speed and high power, as a real one's does)
// with its blades' own losses on top, and a windmilling propeller's drag at zero power that is
// its own term, not a share of the wing's. Until a host sets `propDiameter`, everything below
// flies as it always has.
struct FlightModel {
  static constexpr float rad = PI / 180, knot = 1852.f / 3600, foot = .3048f;
  static constexpr float g = 9.80665f, seaLevel = 1.225f;
  // The airframe, from the aircraft profile (airframe): kg, m2, W at the shaft at 100 % load, and the
  // height its turbocharger holds that to, m. Set before fit.
  float mass = 0, area = 0, shaftPower = 0, criticalMetres = 0;
  void airframe(float massKg, float wingAreaM2, float powerKw, float turboToFt) {
    mass = massKg, area = wingAreaM2, shaftPower = powerKw * 1000, criticalMetres = turboToFt * foot;
  }
  static constexpr float stallAlpha = 15 * rad;  // The wing's angle of attack at its most lift.
  // The most angle of attack the elevator can hold, the yoke full back: 2 degrees past the stall. Beyond it the
  // tail weathervanes the nose down onto the flight path (at up to breakRate), whatever pitch is asked: the
  // stall's break. Without it a pitch held high flew the wing at 40 to 170 degrees, the aircraft fell tail first,
  // and with the nose lowered to 5 below the horizon it never flew again. Ours: a light single's stall, the
  // nose dropping by itself; held back it mushes on at the stall with nearly all its lift. Held 4 degrees past,
  // a haul's accelerated stall kept too little of its load for the panel to tell it (Flights: ups-secondary).
  static constexpr float heldAlpha = stallAlpha + 2 * rad, breakRate = 30;
  static constexpr float staticSpeed = 30;  // m/s: below it the propeller gives no more thrust (its static thrust).
  // The propeller's efficiency: the share of the engine's power that pushes, by true airspeed, in two lines.
  // The climb's: `climbEta` at `climbTop` m/s, `climbSlope` less for each m/s under it, down to staticSpeed. It
  // falls at climb speeds, as a fixed-pitch blade's does and a constant-speed one's still does a little, and a
  // fixed-pitch propeller holds the engine under its rated revolutions in a climb, so under its rated power:
  // that is in this share too. The cruise's: `cruiseEta` at `cruiseTop`, `cruiseSlope` more for each m/s over
  // it, from `cruiseLow` on, held past cruiseTop. Between the two, a straight line. fitPerformance fits them to
  // the profile's climb and cruise tables, so each aircraft climbs and cruises as its manual says. Until then,
  // the DA40 NG's: 0.911 from 58 m/s up, 0.006 less for each m/s under it (with 0.9 at every speed its cruise
  // climb at 88 KIAS was 781 fpm at sea level, the manual's 651).
  float climbEta = .911f, climbTop = 58, climbSlope = .006f;
  float cruiseEta = .911f, cruiseTop = 58, cruiseSlope = 0, cruiseLow = 58;
  float efficiency(float speed) const {
    auto climbing = [&](float v) { return climbEta + climbSlope * (fmaxf(staticSpeed, v) - climbTop); };
    auto cruising = [&](float v) { return cruiseEta + cruiseSlope * (fminf(v, cruiseTop) - cruiseTop); };
    float join = fmaxf(cruiseLow, climbTop + 5), share;
    if (speed <= climbTop) share = climbing(speed);
    else if (speed >= join) share = cruising(speed);
    else share = climbing(climbTop) + (cruising(join) - climbing(climbTop)) * (speed - climbTop) / (join - climbTop);
    return constrain(share, .3f, 1.f);
  }
  static constexpr float windmillShare = .25f;  // Of the glide's drag, the windmilling propeller's, until fitPerformance.
  static constexpr float trimKt = 100;  // Indicated speed held level with the nose on the horizon.
  // Touching down: sink against the ground no faster than 10 ft/s (CS-23/FAR 23.473 limit drop),
  // wings within 10 degrees of level, nose between level and the tail's clearance.
  static constexpr float landSink = 10 * foot, landBank = 10, tailStrike = 13;
  // Wheel friction, paved; braked at idle. The braking is fitted to the profile's landing table (fitPerformance):
  // its lowest row's ground roll, from a touchdown at 1.1 VS0 (ours). Until then, the DA40 NG's: 318 m from 66 kt
  // at sea level (5.3.12); at .35 it stopped in 204 m.
  static constexpr float rolling = .04f;
  float braking = .2f;
  static constexpr float rollRate = 40, pitchRate = 12, settle = .45f;  // deg/s, deg/s, s. Ours.
  static constexpr float lightGusts = .7f;  // m/s, light turbulence. Ours.
  static constexpr float scaleHigh = 533, scaleLow = 60;  // Gust length scales, m (MIL-F-8785C).
  // Bank and pitch the gusts give, degrees RMS for each m/s of gust: light turbulence (0.7 m/s) rocks the
  // wings about 1.4 degrees and the nose about 0.4, moderate (2 m/s) 4 and 1.2. Ours, from the
  // turbulence reporting criteria's "slight erratic changes in attitude" and "changes in attitude".
  static constexpr float bankPerGust = 2, pitchPerGust = .6f, bumpSeconds = 1.2f;

  // Pilot's controls: the attitude asked for. The aircraft's attitude follows them.
  float commandBank = 0, commandPitch = 0;
  // The aircraft's state. `heading` is true; `east` and `north` are over the ground, metres.
  float bank = 0, pitch = 0, heading = 0, east = 0, north = 0;
  float throttle = 0;           // 0 idle, 1 full.
  float altitude = 0;           // Metres above the geoid.
  float ground = 0;             // The terrain under it, metres above the geoid.
  float height = 0;             // Above that ground, metres.
  float forward = 0, vertical = 0;  // Along the heading and up, m/s, against the steady air.
  // The steady air's velocity, m/s (blowing towards). By default from 250 degrees at 10 kt. Ours.
  float windEast = 10 * knot * .9396926f, windNorth = 10 * knot * .3420201f;
  float gustiness = lightGusts;       // Size of the gusts, m/s, 0 for smooth air.
  float gustAlong = 0, gustUp = 0;    // The gusts now: air moving along the heading and upwards, m/s.
  float gustSide = 0;                 // And across it, to the right, m/s: the track wanders.
  float drift = 0;  // The aircraft carried across by it, m/s: the gust followed over a few seconds, as a
                    // light aircraft's weathervaning takes it. Followed at once, the sideways steps were
                    // jolts of 0.4 g that no aircraft feels, and the accelerometer felt every one.
  // Share of bankPerGust and pitchPerGust the gusts give: 0, the default, for none. The flights were tuned
  // in air that left the attitude alone, and some of what they time (an upset's recovery to within 1.5
  // degrees, a stall told before the wing lets go) is not the panel's to keep in rocking air; the days of
  // tests/flights/Realism.h set it to 1.
  float roughness = 0;
  float bumpBank = 0, bumpPitch = 0;  // What the gusts do to the attitude now, degrees.
  float rise = 0;                     // The air mass rising (or, negative, sinking) here, m/s. The host's.
  float isaDeviation = 0;             // Degrees warmer than standard.
  float seaLevelPa = 101325;          // The day's sea-level pressure: the altimeter setting that reads true.
  uint32_t seed = 0x2545f491;  // For the gusts.
  // For the gusts across and the rocking: a stream of their own, so the gusts along and up go as they went
  // before there were any, and a flight tuned in them flies the same.
  uint32_t sideSeed = 0x9e3779b9;
  float ias = 0, load = 1, turn = 0;
  float alpha = 0;       // The wing's angle of attack, radians: for the pod's static port's error.
  float groundRate = 0;  // How fast the ground under it rises, m/s, smoothed over half a second.
  float risingFor = 0;   // Seconds the ground has risen into the wheels faster than a landing may sink.
  bool stalled = false, approaching = false;
  bool wheels = false;   // Down and rolling.
  bool crashed = false;  // Met the ground too hard, or not on its wheels. Stays until reset.
  // The wing and drag, from fit().
  float liftMax = 0, liftSlope = 0, incidence = 0, parasite = 0, induced = 0, windmill = 0;
  float flapLift = 0;  // The landing flap's lift over the clean wing's, less one, from fit().
  float flaps = 0;     // 0 up, .5 take-off, 1 landing: set by whoever flies it.
  float cruiseThrottle = .6f;
  // The aircraft's own propeller (fitPolar's hosts set these; propDiameter 0: the profile fit's).
  float propDiameter = 0;     // m.
  float bladeEfficiency = 0;  // Share of the shaft power the blades give the slipstream (their profile losses).
  float bladeStall = 0;       // Share of that lost at a standstill, where the blades run stalled...
  float bladeStallSpeed = 30; // ...falling to none at this speed, m/s.
  // Windmilling (no power): what the propeller takes from the air to turn the dead engine, W, while
  // the air is fast enough to turn it (above windmillSpeed, m/s; below, it turns slower and takes
  // less), and its blades' own drag (coefficient on the wing's area).
  float windmillPower = 0, windmillSpeed = 30, windmillBlades = 0;
  // The most thrust the propeller can give at the RPM it turns while it sits on its fine-pitch stop
  // (slow, on the ground), N; the host's, from the RPM. Above it, power makes no more thrust.
  float thrustLimit = 1e9f;
  // The stall warning comes on at this share of the stalling angle of attack, and goes off below the second.
  float warningOn = .82f, warningOff = .74f;
  bool groundPending = true;  // Moved since the ground was last told: the next one only places it.

  static float density(float metres) {
    return seaLevel * powf(fmaxf(.2f, 1 - 2.25577e-5f * metres), 4.2559f);
  }
  // Static pressure (Pa) and outside air temperature (K) where it flies.
  // Hydrostatic in the day's air: the standard lapse from a sea level `isaDeviation` warmer. On a standard
  // day this is the standard atmosphere's; on a cold one the pressure falls faster with height, so an
  // altimeter on the day's setting reads high, as a real one does (GpsAltitudeCheck corrects for it).
  float pressure() const {
    return seaLevelPa * powf(fmaxf(.2f, 1 - .0065f * altitude / (288.15f + isaDeviation)), 5.25588f);
  }
  float temperature() const { return 288.15f - .0065f * fminf(altitude, 11000) + isaDeviation; }
  float density() const { return pressure() / (287.053f * temperature()); }
  // Wind from a direction (degrees true) at a speed (knots).
  void setWind(float fromDeg, float kt) {
    windEast = -kt * knot * sinf(fromDeg * rad);
    windNorth = -kt * knot * cosf(fromDeg * rad);
  }
  // Through the air (the gusts included), m/s.
  float airAlong() const { return forward - gustAlong; }
  float airUp() const { return vertical - gustUp - rise; }
  float trueAirspeed() const { return hypotf(airAlong(), airUp()); }
  // Over the ground, m/s. On its wheels it rolls where it points.
  float windAlong() const { return windEast * sinf(heading * rad) + windNorth * cosf(heading * rad); }
  float groundAlong() const { return forward + windAlong(); }
  float groundEast() const {
    return wheels ? groundAlong() * sinf(heading * rad)
                  : forward * sinf(heading * rad) + windEast + drift * cosf(heading * rad);
  }
  float groundNorth() const {
    return wheels ? groundAlong() * cosf(heading * rad)
                  : forward * cosf(heading * rad) + windNorth - drift * sinf(heading * rad);
  }
  // A shear: the wind becomes this one, and the aircraft keeps its speed over the ground along its
  // heading, so the change shows on its airspeed (a headwind lost is speed lost). On its wheels the
  // ground holds it anyway.
  void shiftWind(float fromDeg, float kt) {
    float before = windAlong();
    setWind(fromDeg, kt);
    if (!wheels) forward += before - windAlong();
  }
  float available() const {
    if (altitude <= criticalMetres) return shaftPower;
    return shaftPower * fmaxf(0, 1.132f * density() / density(criticalMetres) - .132f);
  }
  float power() const { return available() * throttle; }
  // Ground under the aircraft. `dt` is the time since the last one, for its rate of rise.
  void setGround(float metres, float dt) {
    if (!isfinite(metres)) return;
    if (groundPending) {
      placeOver(metres, true);
      return;
    }
    if (dt > 0) groundRate += ((metres - ground) / dt - groundRate) * fminf(1, dt / .5f);
    ground = metres;
    height = altitude - ground;
  }
  // The ground where it now is after a jump, or read for the first time: no rate from it. The
  // height above it is kept, or the altitude while it clears it by 50 ft.
  void placeOver(float metres, bool keepHeight) {
    if (!isfinite(metres)) return;
    if (keepHeight) altitude = metres + height;
    ground = metres;
    groundRate = 0;
    groundPending = false;
    altitude = fmaxf(altitude, ground + 50 * foot);
    height = altitude - ground;
  }
  // Closing on the ground below: its rise less the climb, m/s.
  float closure() const { return groundRate - vertical; }

  void fit(float stallKt, float glideKt, float glideRatio, float flapsStallKt = 0) {
    flapLift = flapsStallKt > 0 && flapsStallKt < stallKt ? sq(stallKt / flapsStallKt) - 1 : 0;
    float weight = mass * g;
    auto lift = [&](float kt) { return weight / (.5f * seaLevel * sq(kt * knot) * area); };
    liftMax = lift(stallKt);
    liftSlope = liftMax / stallAlpha;
    incidence = lift(trimKt) / liftSlope;
    // A parabolic polar whose best glide is the profile's: at its lift coefficient there the
    // parasite and induced drag are equal and add to lift / ratio.
    float best = lift(glideKt), drag = best / glideRatio;
    windmill = windmillShare * drag / 2;
    parasite = drag / 2 - windmill;
    induced = drag / 2 / sq(best);
  }
  // The aircraft's own polar: the flaps-up stall speed (calibrated), the parasite drag coefficient
  // and the induced one (1 / (pi e AR)). The propeller's figures are set after it.
  void fitPolar(float stallKt, float parasiteDrag, float inducedDrag) {
    float weight = mass * g;
    auto lift = [&](float kt) { return weight / (.5f * seaLevel * sq(kt * knot) * area); };
    liftMax = lift(stallKt);
    liftSlope = liftMax / stallAlpha;
    incidence = lift(trimKt) / liftSlope;
    parasite = parasiteDrag;
    induced = inducedDrag;
    windmill = 0;
  }
  // The propeller's thrust, N, from `shaft` W at `speed` m/s through the air here. Momentum theory:
  // the blades give the slipstream bladeEfficiency of the power; that moves the air through the
  // disc, T = 2 rho A w (V + w), and what it costs is T (V + w).
  float propellerThrust(float shaft, float speed) const {
    if (propDiameter <= 0) return efficiency(speed) * shaft / fmaxf(staticSpeed, speed);
    float v = fmaxf(0, speed), slow = fmaxf(0, 1 - v / bladeStallSpeed);
    float useful = shaft * bladeEfficiency * (1 - bladeStall * slow * slow);
    if (useful <= 0) return 0;
    float k = 2 * density() * PI / 4 * sq(propDiameter);
    // The induced speed w: Newton from the standing value, which is above it (k w (V + w)^2 rises
    // with w and is convex), so it closes in from above.
    float w = cbrtf(useful / k);
    for (int i = 0; i < 8; i++) w -= (k * w * sq(v + w) - useful) / (k * (sq(v + w) + 2 * w * (v + w)));
    return fminf(k * w * (v + w), thrustLimit);
  }
  // The windmilling propeller's drag, N, with no power at all.
  float windmillDrag(float speed) const {
    float v = fmaxf(0, speed), q = .5f * density() * v * v * area;
    float turning = v >= windmillSpeed ? windmillPower / v : windmillPower * v / sq(windmillSpeed);
    return turning + q * windmillBlades;
  }
  // The propeller's force along the path, N: thrust, less the windmilling drag the engine's power
  // does not yet cover.
  float propellerForce(float shaft, float speed) const {
    if (propDiameter <= 0) return propellerThrust(shaft, speed);
    float unpowered = windmillPower > 0 ? fmaxf(0, 1 - shaft / windmillPower) : 0;
    return propellerThrust(shaft, speed) - windmillDrag(speed) * unpowered;
  }
  // Wings level at the trim speed, `feet` over the ground, heading north from where it started,
  // cruise throttle. The host then tells it the ground there.
  void reset(float feet) {
    altitude = ground + feet * foot;
    height = feet * foot;
    groundRate = risingFor = 0;
    bank = pitch = heading = east = north = turn = 0;
    gustAlong = gustUp = gustSide = drift = bumpBank = bumpPitch = rise = 0;
    groundPending = true;
    stalled = approaching = wheels = crashed = false;
    trim();
  }
  // Level at the trim speed where it is, with the throttle that holds it there.
  void trim() {
    float tas = trimKt * knot / sqrtf(density() / seaLevel);
    commandBank = bank;
    commandPitch = pitch;
    forward = tas;
    vertical = 0;
    load = 1;
    ias = trimKt;
    cruiseThrottle = throttle = throttleFor(tas);
  }
  // The throttle that holds level flight at this true airspeed here.
  float throttleFor(float tas) const {
    float q = .5f * density() * tas * tas * area, cl = mass * g / q;
    float drag = q * (parasite + induced * cl * cl), mill = q * windmill;
    if (propDiameter > 0) {
      // The force rises with the throttle: halve to the one that balances the drag.
      float lo = 0, hi = 1;
      for (int i = 0; i < 24; i++) {
        float mid = (lo + hi) / 2;
        (propellerForce(available() * mid, tas) < drag ? lo : hi) = mid;
      }
      return (lo + hi) / 2;
    }
    float full = efficiency(tas) * available() / fmaxf(staticSpeed, tas);
    return constrain((drag + mill) / fmaxf(1, full + mill), 0.f, 1.f);
  }
  // Uniform in -1..1; then near normal with unit spread (a sum of three).
  float uniform() {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed * (2.f / 4294967295.f) - 1;
  }
  float normal() { return uniform() + uniform() + uniform(); }
  float sideNormal() {
    std::swap(seed, sideSeed);
    float n = normal();
    std::swap(seed, sideSeed);
    return n;
  }
  // The gusts, Dryden in first order: each wanders over its length scale, which shrinks near the
  // ground, as does the vertical gust's size.
  void stepGusts(float dt) {
    float lowScale = fminf(1, fmaxf(3, height) / 300);
    float scale = scaleLow + (scaleHigh - scaleLow) * lowScale;
    float keep = expf(-dt * fmaxf(15, trueAirspeed()) / scale), kick = sqrtf(1 - keep * keep);
    gustAlong = gustAlong * keep + gustiness * kick * normal();
    gustUp = gustUp * keep + gustiness * (.4f + .6f * lowScale) * kick * normal();
    gustSide = gustSide * keep + gustiness * kick * sideNormal();
    drift += (roughness * gustSide - drift) * fminf(1, dt / 3);  // With the rocking: off by default.
    // Rolled and pitched by the gusts, wandering over about a second; not on the wheels.
    float hold = expf(-dt / bumpSeconds), push = sqrtf(1 - hold * hold),
          size = wheels ? 0 : roughness * gustiness;
    bumpBank = bumpBank * hold + bankPerGust * size * push * sideNormal();
    bumpPitch = bumpPitch * hold + pitchPerGust * size * push * sideNormal();
  }
  // Roll and pitch towards what is asked, no faster than the aircraft can.
  void stepAttitude(float dt) {
    auto follow = [&](float now, float wanted, float most) {
      float rate = constrain((wanted - now) / settle, -most, most);
      return fabsf(wanted - now) <= fabsf(rate * dt) ? wanted : now + rate * dt;
    };
    bank = follow(bank, commandBank + bumpBank, rollRate);
    pitch = follow(pitch, commandPitch + bumpPitch, pitchRate);
  }
  // The profile's performance tables (an AircraftData's): the aircraft made to fly the manual's climb table
  // (`climb`, at climbKt and climbPowerPct), its cruise table (`cruise`: altitude, % power, KTAS) and its landing
  // table (`landing`) on the wing fit() made. Three things are fitted. The brakes (braking): the landing table's
  // lowest row's ground roll, from a touchdown at 1.1 VS0 (`flapsStallKt`, ours), flaps down, idle, braking. The propeller (efficiency): each row says what share of its power the propeller must
  // give at its true airspeed; a line through the climb's rows and one through the cruise's are the propeller.
  // And how the glide's drag divides between the airframe and the windmilling propeller, which only the glide
  // has: the division whose rows lie closest to their lines. The glide itself, its speed and ratio, stays the
  // profile's. Without a cruise table the cruise's share is the climb's at its top. After fit.
  template <class Profile>
  void fitPerformance(const Profile& a) {
    if (!(mass > 0) || !(shaftPower > 0)) return;
    fitPropeller(a);
    if (a.landingRows) fitBraking(a.landing[0].pressureAltitudeFt * foot, a.figures.flapsStallKt * 1.1f, a.landing[0].groundRollFt * foot);
  }
  // The braking that stops a landing from `kias` at `metres` above the sea in `roll` m, standard air: the ground
  // roll step() rolls, integrated over the speed (flaps down, idle, the nose on its wheel).
  void fitBraking(float metres, float kias, float roll) {
    if (!(roll > 0) || !(kias > 0) || liftSlope <= 0) return;
    float keep = altitude, keepIsa = isaDeviation, keepPa = seaLevelPa;
    altitude = metres, isaDeviation = 0, seaLevelPa = 101325;
    float rho = density(), v0 = kias * knot / sqrtf(rho / seaLevel), flapped = 1 + flapLift;
    float cl = incidence / stallAlpha * liftMax * flapped;
    auto rolled = [&](float mu) {
      const int n = 200;
      float metresRolled = 0;
      for (int i = 0; i < n; i++) {
        float v = v0 * (i + .5f) / n, qs = .5f * rho * v * v * area / mass;
        float decel = qs * (2 * parasite + induced * sq(cl / flapped) + windmill) + mu * fmaxf(0, g - qs * cl);
        metresRolled += v * (v0 / n) / decel;
      }
      return metresRolled;
    };
    float lo = .02f, hi = .8f;
    for (int i = 0; i < 30; i++) {
      float mid = (lo + hi) / 2;
      (rolled(mid) > roll ? lo : hi) = mid;
    }
    braking = (lo + hi) / 2;
    altitude = keep, isaDeviation = keepIsa, seaLevelPa = keepPa;
  }
  template <class Profile>
  void fitPropeller(const Profile& a) {
    if (a.climbRows < 2) return;
    // The manual's tables are in standard air: the day the host has set is put aside meanwhile.
    float keep = altitude, keepIsa = isaDeviation, keepPa = seaLevelPa, weight = mass * g;
    isaDeviation = 0, seaLevelPa = 101325;
    struct Line {
      float level = 0, slope = 0, top = 0, low = INFINITY, error = 0;
      int n = 0;
      double sv = 0, se = 0, svv = 0, sve = 0, see = 0;
      void add(float v, float eta) {
        n++, sv += v, se += eta, svv += double(v) * v, sve += double(v) * eta, see += double(eta) * eta;
        top = fmaxf(top, v), low = fminf(low, v);
      }
      // The least-squares line, its slope held from `least` to `most`; its mean squared miss.
      void solve(float least, float most) {
        if (!n) return;
        double mv = sv / n, me = se / n, var = svv / n - mv * mv;
        slope = var > 1e-6 ? constrain(float((sve / n - mv * me) / var), least, most) : 0;
        level = float(me + slope * (top - mv));
        double b = me - slope * mv;  // eta = b + slope v
        error = float(see / n - 2 * b * me - 2 * slope * sve / n + b * b + 2 * b * slope * mv + double(slope) * slope * svv / n);
      }
    };
    // A row's share at this division of the glide's drag.
    auto share = [&](float metres, float tas, float shaft, float climbing) {
      altitude = metres;
      if (!(shaft > 0) || shaft > available() * 1.001f) return NAN;  // Not flyable here: no figure.
      float q = .5f * density() * tas * tas, cl = weight / (q * area), throttle = shaft / available();
      float drag = q * area * (parasite + induced * cl * cl + windmill * (1 - throttle));
      return (drag * tas + climbing * weight) / shaft;
    };
    float glideDrag = parasite + windmill, bestError = INFINITY, bestWindmill = windmill;
    Line bestClimb, bestCruise;
    bool cruiseTable = a.cruiseRows > 0;
    for (int step = 0; step <= (cruiseTable ? 30 : 0); step++) {
      if (cruiseTable) windmill = step * .02f * glideDrag, parasite = glideDrag - windmill;
      Line climb, cruise;
      for (unsigned i = 0; i < a.climbRows; i++) {
        altitude = a.climb[i].pressureAltitudeFt * foot;
        float tas = a.climbKt * knot / sqrtf(density() / seaLevel);
        float eta = share(altitude, tas, fminf(available(), a.climbPowerPct / 100 * shaftPower), a.climb[i].rateFpm * foot / 60);
        if (isfinite(eta)) climb.add(tas, eta);
      }
      for (unsigned i = 0; i < a.cruiseRows; i++) {
        float tas = a.cruise[i].ktas * knot;
        float eta = share(a.cruise[i].pressureAltitudeFt * foot, tas, a.cruise[i].powerPct / 100 * shaftPower, 0);
        if (isfinite(eta)) cruise.add(tas, eta);
      }
      climb.solve(0, .03f);
      cruise.solve(-.02f, .02f);
      // A share over 1 is no propeller: what is wanted of one is out of reach, and counted so.
      float error = climb.error + cruise.error + 4 * (sq(fmaxf(0, climb.level - 1)) + sq(fmaxf(0, cruise.level - 1)));
      if (climb.n && error < bestError) bestError = error, bestWindmill = windmill, bestClimb = climb, bestCruise = cruise;
    }
    windmill = bestWindmill, parasite = glideDrag - windmill;
    altitude = keep, isaDeviation = keepIsa, seaLevelPa = keepPa;
    if (!bestClimb.n) return;
    climbEta = bestClimb.level, climbTop = bestClimb.top, climbSlope = bestClimb.slope;
    if (bestCruise.n)
      cruiseEta = bestCruise.level, cruiseTop = bestCruise.top, cruiseSlope = bestCruise.slope, cruiseLow = bestCruise.low;
    else
      cruiseEta = climbEta, cruiseTop = cruiseLow = climbTop, cruiseSlope = 0;
  }
  void step(float dt) {
    if (crashed || liftSlope <= 0) return;
    stepAttitude(dt);
    stepGusts(dt);
    if (wheels) {
      // On its wheels the wings are level and the nose sits between its wheel and its tail.
      bank = 0;
      pitch = constrain(pitch, 0.f, tailStrike);
    }
    float gamma = atan2f(airUp(), airAlong()), speed = trueAirspeed();
    // The nose's lift over the path, in the wing's own plane: banked, the nose sits over the path along the
    // tilted lift, and only its share cos(bank) of the angle of attack shows as pitch over the path. Taken
    // as level flight's, a 50 degree turn stalled 1.4 s later than its pitch over the path says a wing does.
    // Upside down the sign turns: the nose over the path is the air on the wing's top. Within 75 degrees of
    // the knife edge's no share is taken as a quarter.
    float c = cosf(bank * rad), share = copysignf(fmaxf(.26f, fabsf(c)), c);
    alpha = remainderf((pitch * rad - gamma) / share + incidence, 2 * PI);
    // Past what the elevator can hold, the nose weathervanes onto the path: the stall's break (heldAlpha).
    if (!wheels && speed > 1 && fabsf(alpha) > heldAlpha) {
      float over = alpha - copysignf(heldAlpha, alpha);
      float turn = constrain(over * share / rad, -breakRate * dt, breakRate * dt);
      pitch = constrain(pitch - turn, -90.f, 90.f);
      alpha = remainderf((pitch * rad - gamma) / share + incidence, 2 * PI);
    }
    float a = fabsf(alpha);
    approaching = a >= stallAlpha * (approaching ? warningOff : warningOn);
    stalled = a >= stallAlpha * (stalled ? .87f : 1.f);
    float flapped = 1 + flapLift * constrain(flaps, 0.f, 1.f);
    float cl = constrain(alpha / stallAlpha, -1.f, 1.f) * liftMax * flapped;
    float sep = constrain((a - stallAlpha) / (14 * rad), 0.f, 1.f);
    sep *= sep * (3 - 2 * sep);
    cl += sep * (sinf(2 * alpha) - cl);
    float qs = .5f * density() * speed * speed * area / mass, lift = qs * cl;
    // Flaps' drag: ours, the landing flap's doubling the parasite drag, as a light single's roughly does.
    float drag = qs * (parasite * (1 + constrain(flaps, 0.f, 1.f)) + induced * sq(cl / flapped) +
                       sep * (.30f + 1.55f * sq(sinf(alpha))));
    float thrust = propDiameter > 0 ? propellerForce(power(), speed) / mass
                                    : efficiency(speed) * power() / (mass * fmaxf(staticSpeed, speed)) -
                                          qs * windmill * (1 - throttle);
    float along = thrust * cosf(pitch * rad) - drag * cosf(gamma) - lift * cosf(bank * rad) * sinf(gamma);
    float up = thrust * sinf(pitch * rad) - drag * sinf(gamma) + lift * cosf(bank * rad) * cosf(gamma) - g;
    if (wheels) {
      if (up > 0 && airAlong() > 0) {
        wheels = false;  // Flying: off.
      } else {
        // The wheels carry what the wing does not; they roll, and brake when the power is off.
        // They work against the speed over the ground, which the wind does not share.
        float friction = (throttle < .05f ? braking : rolling) * -up;
        along = groundAlong() > 0 ? along - friction : fmaxf(0, along - friction);
        up = 0;
        vertical = 0;
      }
    }
    forward = wheels ? fmaxf(-windAlong(), forward + along * dt) : fmaxf(-1e3f, forward + along * dt);
    vertical += up * dt;
    altitude += vertical * dt;
    load = wheels ? 1 : lift / g;
    turn = wheels ? 0 : lift * sinf(bank * rad) / fmaxf(10, forward) / rad;
    heading = fmodf(heading + turn * dt + 360, 360);
    east += groundEast() * dt;
    north += groundNorth() * dt;
    height = altitude - ground;
    // On its wheels it rides the ground. The ground comes in steps, the store's samples a mesh at a time,
    // and a runway's are tens of feet apart: leaving the wheels at the last height when the next sample is
    // lower dropped it off a crest at taxiing speed, and the sample after that met it as a crash. Only the
    // wing lifts it off (above).
    if (wheels) altitude = ground, height = 0;
    // Rolling into ground that keeps rising is a crash; a step between the store's samples is over in
    // half a second, and rolled over at landing speed it read as one.
    risingFor = wheels && closure() > 2 * landSink ? risingFor + dt : 0;
    if (height <= 0) touch();
    ias = trueAirspeed() * sqrtf(density() / seaLevel) / knot;
  }
  // At the ground: a landing, rolling on, or a crash.
  void touch() {
    // Rolling into rising ground is a crash too.
    bool landing = wheels ? risingFor < 1
                          : (closure() <= landSink && fabsf(bank) <= landBank && pitch >= -1 &&
                             pitch <= tailStrike && forward > 0);
    altitude = ground;
    height = 0;
    if (landing) {
      wheels = true;
      vertical = 0;
      return;
    }
    forward = vertical = turn = load = 0;
    crashed = true;
  }
};
