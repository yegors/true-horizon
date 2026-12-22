#pragma once
#include <math.h>
#include <stdint.h>
#include "Mount.h"

// Gyro-propagated attitude with accelerometer tilt correction (Mahony-style PI filter).
//
// An accelerometer measures specific force, not gravity. In a coordinated turn or a
// pull-up the extra force points at the cabin floor, so a filter that treats the
// accelerometer as "down" slowly levels the wings while the aircraft is still banked.
// This filter removes the centripetal term omega x v before comparing the measured
// and estimated up directions, assuming the velocity lies along the aircraft nose.
// When no speed is available it relies on gating: corrections fade out whenever the
// remaining specific force differs from 1 g.

inline Rotation rotateVector(const Rotation& q, float x, float y, float z) {
  Rotation v = q * Rotation{x, y, z, 0} * q.inverse();
  v.w = 0;
  return v;
}

struct AttitudeFilter {
  static constexpr float gravity = 9.80665f;
  static constexpr float settleSeconds = 2.0f;  // Fast alignment after start or reset.
  static constexpr float fastGain = 2.0f;       // rad/s per unit error while settling.
  static constexpr float gain = 0.12f;          // About an 8 s tilt time constant in flight.
  static constexpr float biasGain = 0.002f;     // Slow integral term for gyro bias.
  static constexpr float biasLimit = 0.035f;    // rad/s, about 2 deg/s per axis.
  static constexpr float gate = 0.12f;          // Trust falls to zero at 1 g +/- 12 %.
  static constexpr float rawGate = 0.3f;        // And at once for a single sample 30 % off.

  Rotation q;       // Sensor to world. World is gravity aligned with arbitrary yaw.
  float bias[3]{};  // Estimated gyro bias, rad/s, sensor axes.
  bool ready = false;
  float settled = 0;        // Seconds of operation since alignment.
  float trust = 0;          // Accelerometer weight used on the last update, 0..1.
  float compensation[3]{};  // Last centripetal acceleration removed, m/s^2, sensor axes.
  // The force the gate judges, averaged over 0.1 s (ten samples). Judged sample by sample, a car's ride (0.07 g of
  // vibration, and the pitch of its body on the springs times its speed taken for a curving path) put one
  // sample in sixteen outside the gate: the trust fell to nothing and back 170 times a minute, the levelling
  // ran 40 % slower than meant and the AHRS figure shook. The levelling still takes each sample's direction.
  float forceLow[3] = {NAN, NAN, NAN};
  // Whether a speed has come since alignment. A panel powered up in the air has none for its first seconds
  // (the pod's link joining, the GPS's hot start): aligned and settled in a turn without one, it takes the
  // turn's push into the seat for gravity and shows the wings near level. Restarted in a 25 degree turn,
  // the bank was 12 degrees out, still 9 five seconds on. When the first speed comes, within the first
  // minute, the fast settling runs again, with the turn now removed.
  bool sawSpeed = false;
  static constexpr float resettleWithin = 60;
  // How fast the aircraft is turning, deg/s, the gyro's whole rate smoothed over a fifth of a second.
  // Turning, the accelerometer is not gravity: an attitude settled without a speed, or still settling, is not
  // yet the aircraft's (aligning).
  float rotating = NAN;  // NAN until the gyro has been read since alignment.
  static constexpr float turningDps = 2;
  // Found while still: a whole fast settling with the gyro all but quiet, so the accelerometer read gravity
  // alone and the attitude is the aircraft's, whatever turns follow. A panel powered up on the ground or the
  // bench, or rolled out straight after a restart in a turn, is never aligning again until it is reset.
  // Without this, no speed ever seen (a bench, a ground with no GPS fix) made every tilt over 2 deg/s blank
  // the horizon. Still is well under any turn: a 7 degree bank at 100 kt turns 1.5 deg/s.
  static constexpr float stillDps = 0.5f;
  float stillFor = 0;       // Seconds still without a break, since alignment, until found.
  bool foundStill = false;
  // Not yet to be shown as the aircraft's attitude: settling while turning, or turning with no speed seen
  // to take the turn's push out, unless found while still. Still, or with a speed, the accelerometer finds
  // gravity at once.
  bool aligning() const {
    return !ready || !(foundStill || rotating <= turningDps || (settled >= settleSeconds && sawSpeed));
  }
  // The gyro beyond correction (SNS-171): an error of its rates larger than the accelerometer can take out.
  // Two things show it, and either makes the attitude not the aircraft's, so it is not shown:
  //   The bias at its limit. A steady error is learned as a bias, up to `biasLimit` on each axis. An axis held
  //   there with the accelerometer still asking for more, for `pinnedSeconds` in all, has more than can be learned.
  //   The accelerometer refused while it reads one g. The turn's push is worked out from the gyro's rates and
  //   the speed and taken off the accelerometer; what is left should be gravity, one g. In steady flight the
  //   accelerometer reads one g by itself. If what is left is then not one g, for `refusedSeconds` in all,
  //   the rates say the aircraft turns or pulls and the accelerometer says it does not: the rates are wrong, and
  //   with the accelerometer refused nothing corrects them. Only with a speed something else bears out
  //   (`speedChecked`): a wrong speed makes the same of a turn that is flown, and an airspeed gone wrong must
  //   not take the horizon with it. With a blocked static line reading the airspeed twice too fast, a turn
  //   in the descent said ATTITUDE FAIL of a good attitude (Flights abn-static-desc) until this was asked.
  //   And only while the same is so of the force averaged over `refusedAverage`, as a vector, and the same
  //   way. A gyro gone wrong pushes one way for as long as it is wrong. A nose that nods or swings faster
  //   than the path follows (the short period in rough air, a Dutch roll, a car on its springs) has rates
  //   the path does not bear out either, but they push one way and then the other and are gone from the
  //   average: counted report by report alone, a nod of 1 degree at 0.7 Hz at 100 kt was beyond correction
  //   in 12 s with a gyro that was right. On the average alone, so were the gusts of a rough day (Flights
  //   xwind-hdg with ENV=1 ENV_GUST=3), where the nose goes one way for two or three seconds at a time.
  //   With both, 24 such days of 4 and 5 m/s gusts counted 2.9 s at most of the 4, an ordinary day 0.1 s.
  // A pitch rate of 4 degrees a second that was not there was the second: the nose was drawn 39 degrees up
  // after 20 s of level flight, then tumbled, and PITCH DOWN and STALL were said of an aircraft flying level
  // (Flights flt-gyro-drift). Shown again once neither has held for as long as it took to be found, the filter
  // started afresh (ImuProcessor::propagate): the gyro is back within what can be corrected.
  static constexpr float pinnedSeconds = 3, refusedSeconds = 4, refusedAverage = 2;
  float pinnedFor = 0;   // Seconds at the limit, less the seconds off it since.
  float refusedFor = 0;  // Seconds refused at one g, less the seconds not refused since.
  float rawLow = NAN;    // The accelerometer's own size, averaged as forceLow is, in g.
  float forceSlow[3] = {NAN, NAN, NAN};  // What is left of the accelerometer, averaged over refusedAverage.
  bool beyond = false;
  // The speed given is within a sixth of the one GPS and the wind give (ImuProcessor::setSpeed). Not kept by
  // reset(): it is the speed's, not the filter's.
  bool speedChecked = false;

  void reset() {
    q = {};
    bias[0] = bias[1] = bias[2] = 0;
    ready = false;
    settled = 0;
    trust = 0;
    sawSpeed = false;
    rotating = NAN;
    stillFor = 0;
    foundStill = false;
    forceLow[0] = forceLow[1] = forceLow[2] = NAN;
    pinnedFor = refusedFor = 0;
    rawLow = forceSlow[0] = NAN;
    beyond = false;
  }

  // Align tilt from a single accelerometer sample. Yaw starts at zero.
  bool align(const float* accel) {
    float n = sqrtf(accel[0] * accel[0] + accel[1] * accel[1] + accel[2] * accel[2]);
    if (!(n > 0.8f * gravity && n < 1.2f * gravity)) return false;
    float ux = accel[0] / n, uy = accel[1] / n, uz = accel[2] / n;
    // Shortest rotation taking measured up (sensor axes) to world +Z.
    float w = 1 + uz;
    if (w < 1e-6f) {
      q = {1, 0, 0, 0};  // Upside down: 180 degrees about X.
    } else {
      float x = uy, y = -ux;  // u x z
      float norm = sqrtf(x * x + y * y + w * w);
      q = {x / norm, y / norm, 0, w / norm};
    }
    ready = true;
    settled = 0;
    rotating = NAN;
    stillFor = 0;
    foundStill = false;
    return true;
  }

  // gyro: rad/s, accel: m/s^2, both in sensor axes. mount: sensor-from-aircraft rotation,
  // the same rotation used for aircraft = pose * mount. speed: airspeed along the nose in
  // m/s, or 0 when unknown. dt: seconds since the previous gyro sample. speedRate: how fast that
  // speed is changing, m/s^2, 0 when unknown. offNose: the flight path is known to be far off the nose
  // (ImuProcessor::offNose), so the turn's push cannot be taken out and the accelerometer is not used.
  void update(const float* gyro, const float* accel, float speed, const Rotation& mount, float dt,
              float speedRate = 0, bool offNose = false) {
    if (!ready) {
      align(accel);
      return;
    }
    if (!(dt > 0) || dt > 0.1f) return;
    if (speed > 0 && !sawSpeed) {
      sawSpeed = true;
      if (settled < resettleWithin) settled = 0;
    }
    float w[3] = {gyro[0] - bias[0], gyro[1] - bias[1], gyro[2] - bias[2]};
    float dps = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]) * 57.29578f;
    rotating = isfinite(rotating) ? rotating + (dps - rotating) * fminf(1, dt / .2f) : dps;
    if (!foundStill) {
      if (rotating <= stillDps) {
        // Still after a turn with no speed to take the turn's push out: the tilt may be that push's, so
        // settle again, fast, on gravity alone, and learn the gyro's bias again, as what was learned took
        // the push for a drift. With a speed the push was already removed.
        if (stillFor == 0 && !sawSpeed) {
          settled = 0;
          bias[0] = bias[1] = bias[2] = 0;
          w[0] = gyro[0], w[1] = gyro[1], w[2] = gyro[2];
        }
        stillFor += dt;
        foundStill = stillFor >= settleSeconds;
      } else {
        stillFor = 0;
      }
    }

    // The aircraft's own acceleration in aircraft axes: the change of speed along the nose, and
    // the centripetal omega x (V, 0, 0) = (0, wz V, -wy V). Without the first, a dive gaining speed
    // (which feels lighter along the nose than gravity alone makes it) is taken for a shallower
    // one, and a climb losing speed for a steeper one: ten degrees in a held 22 degree dive.
    Rotation rate = rotateVector(mount.inverse(), w[0], w[1], w[2]);
    Rotation turn = rotateVector(mount, speedRate, rate.z * speed, -rate.y * speed);
    compensation[0] = turn.x;
    compensation[1] = turn.y;
    compensation[2] = turn.z;
    float m[3] = {accel[0] - turn.x, accel[1] - turn.y, accel[2] - turn.z};
    float n = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);

    if (!isfinite(forceLow[0]))
      for (int i = 0; i < 3; i++) forceLow[i] = m[i];
    else
      for (int i = 0; i < 3; i++) forceLow[i] += (m[i] - forceLow[i]) * fminf(1, dt / .1f);
    float nLow = sqrtf(forceLow[0] * forceLow[0] + forceLow[1] * forceLow[1] + forceLow[2] * forceLow[2]);
    trust = 0;
    // A sample far out (a pull, a bump) is not averaged in first: out at once.
    if (n > 0 && nLow > 0 && fabsf(n / gravity - 1) < rawGate) {
      float error = fabsf(nLow / gravity - 1);
      trust = error >= gate ? 0 : 1 - error / gate;
    }
    // Turning with no speed ever seen, the accelerometer is the turn's push as much as gravity, and over a
    // held turn it levels the wings (20 degrees read 4 after 20 s). The gyro alone carries the attitude found
    // while still until the turn ends. Once a speed has come the push is removed instead.
    if (foundStill && !sawSpeed && rotating > turningDps) trust = 0;
    // The push is taken out as omega x V with V along the nose. Falling flat, the nose up and the path
    // straight down, V is across the nose, and its push is the pitch rate times the whole speed: in the pitch
    // down out of abn-nose-high's sink at 6,000 fpm the gravity it left read the nose 2 degrees lower within
    // a second, and the horizon stayed 3.3 degrees low for 25 s. The gyro alone carries it until the path
    // is back near the nose.
    if (offNose) trust = 0;
    // Refused while the accelerometer by itself reads one g, now and on the slow average, the same way (beyond,
    // above). Not counted up while the path is far off the nose, nor turning with no speed ever seen: there
    // the push cannot be worked out, and is not claimed. Once beyond, the attitude that says where the nose
    // is has no meaning, and the accelerometer's own size no longer matters: what is left of it is one g
    // again only when the rates explain it.
    {
      float raw = sqrtf(accel[0] * accel[0] + accel[1] * accel[1] + accel[2] * accel[2]) / gravity;
      rawLow = isfinite(rawLow) ? rawLow + (raw - rawLow) * fminf(1, dt / .1f) : raw;
      float k = isfinite(forceSlow[0]) ? fminf(1, dt / refusedAverage) : 1;  // The first report is the average.
      for (int i = 0; i < 3; i++) forceSlow[i] = k < 1 ? forceSlow[i] + (m[i] - forceSlow[i]) * k : m[i];
      float now = nLow / gravity - 1;
      float slow = sqrtf(forceSlow[0] * forceSlow[0] + forceSlow[1] * forceSlow[1] + forceSlow[2] * forceSlow[2]) / gravity - 1;
      bool unclaimed = offNose || (foundStill && !sawSpeed && rotating > turningDps);
      bool refused = settled >= settleSeconds && fabsf(now) >= gate && fabsf(slow) >= gate && now * slow > 0 &&
                     (beyond || fabsf(rawLow - 1) < gate);
      if (!refused)
        refusedFor = fmaxf(0, refusedFor - dt);
      else if (beyond || (!unclaimed && speedChecked))
        refusedFor = fminf(refusedSeconds, refusedFor + dt);
    }
    if (trust > 0) {
      m[0] /= n;
      m[1] /= n;
      m[2] /= n;
      Rotation up = rotateVector(q.inverse(), 0, 0, 1);  // Estimated up, sensor axes.
      float e[3] = {m[1] * up.z - m[2] * up.y, m[2] * up.x - m[0] * up.z, m[0] * up.y - m[1] * up.x};
      bool settling = settled < settleSeconds;
      float kp = (settling ? fastGain : gain) * trust;
      bool pinned = false;
      for (int i = 0; i < 3; i++) {
        w[i] += kp * e[i];
        if (!settling) {
          bias[i] -= biasGain * trust * e[i] * dt;
          bias[i] = fmaxf(-biasLimit, fminf(biasLimit, bias[i]));
          // At the limit, and the accelerometer asks for more of the same.
          pinned |= fabsf(bias[i]) >= biasLimit && bias[i] * e[i] < 0;
        }
      }
      if (!settling) pinnedFor = pinned ? fminf(pinnedSeconds, pinnedFor + dt) : fmaxf(0, pinnedFor - dt);
    }
    if (pinnedFor >= pinnedSeconds || refusedFor >= refusedSeconds)
      beyond = true;
    else if (pinnedFor <= 0 && refusedFor <= 0)
      beyond = false;

    // q <- q * exp(w dt / 2)
    float angle = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]) * dt;
    if (angle > 0) {
      float s = sinf(angle / 2) / (angle / dt);
      Rotation step{w[0] * s, w[1] * s, w[2] * s, cosf(angle / 2)};
      q = q * step;
      float norm = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
      q = {q.x / norm, q.y / norm, q.z / norm, q.w / norm};
    }
    settled += dt;
  }
};

// True airspeed from indicated airspeed using ISA density at the measured static pressure.
inline float trueAirspeed(float indicated, float hPa) {
  if (!isfinite(indicated) || !isfinite(hPa) || hPa <= 0) return indicated;
  float altitudeM = 44330.8f * (1 - powf(hPa / 1013.25f, 0.190263f));
  float kelvin = fmaxf(216.65f, 288.15f - 0.0065f * altitudeM);
  float density = hPa * 100 / (287.053f * kelvin);
  return indicated * sqrtf(1.225f / density);
}

// The outside air from the pod's SHT41, and the true airspeed it gives. A sensor out in the stream
// reads warmer than the still air by recovery * V^2 / (2 cp): the air it slows gives up its speed as
// heat (about 2 C at 140 kt). The recovery for a bare chip in its holder is an estimate, 0.8, until a
// flight measures it. TAS needs the still air's temperature and the warming needs TAS, so the two
// are found together; two rounds settle it, the warming being a few degrees at most.
struct OutsideAir {
  float tasKt;     // From the measured temperature when there is one, else the standard atmosphere's.
  float celsius;   // The still air's (static) temperature, NAN with no reading.
};
constexpr float airRecovery = 0.8f;
// True over indicated airspeed in air at this pressure and (still air) temperature.
inline float trueOverIndicated(float hPa, float kelvin) {
  return sqrtf(1.225f / (hPa * 100 / (287.053f * kelvin)));
}
inline OutsideAir outsideAir(float indicated, float hPa, float probeC) {
  if (!isfinite(probeC)) return {trueAirspeed(indicated, hPa), NAN};
  constexpr float metresPerKnot = 0.514444f, cp = 1005;
  bool flowing = isfinite(indicated) && indicated > 0;
  bool weighed = isfinite(hPa) && hPa > 0;
  float kelvin = probeC + 273.15f, tas = flowing ? indicated : 0;
  for (int round = 0; round < 2 && flowing; round++) {
    if (weighed) tas = indicated * trueOverIndicated(hPa, kelvin);
    float ms = tas * metresPerKnot;
    kelvin = probeC + 273.15f - airRecovery * ms * ms / (2 * cp);
  }
  if (flowing && weighed) tas = indicated * trueOverIndicated(hPa, kelvin);
  return {flowing ? tas : indicated, kelvin - 273.15f};
}

// Where the outside air's temperature, and so the true airspeed, comes from. The SHT41 out in the air
// when it reads. Without it a stand-in, said on the display as the cabin static is: the pod's BMP585, a
// chip inside the pod beside its ESP32, then the cabin's pressure sensor, a chip inside the panel. Both
// read warm, so each is corrected by how far it read from the SHT41 while both reported, learned slowly
// as AltitudeHandover learns the cabin's static. The pod's chip is warmed by the air it slows as the SHT41
// is, so it is compared with what the SHT41 reads and goes through the same correction; the cabin's is
// not, and is compared with the still air.
//
// Without that offset (no SHT41 since power-on) the pod's chip is taken as it reads: a few degrees warm,
// but nearer than the standard day's on most days a light aircraft flies. The cabin's chip, heated by the
// cabin and the panel, is used for true airspeed only once its offset is learned, and is shown as it reads
// until then. With the pod gone there is no airspeed, so the cabin's chip is almost always only the figure
// on the Sensor pod page.
enum class AirTempSource : uint8_t { None, Probe, PodChip, Cabin };
struct AirTempFeed {
  static constexpr float learnMs = 60000;        // As AltitudeHandover's: a minute.
  static constexpr float limitC = 40;            // Further apart than this, one of the two is wrong.
  static constexpr uint32_t takeBackMs = 2000;   // A returning SHT41 reads this long before it is used.
  // The SHT41 doubted (SNS-179). The pod's box sits beside it and reads warmer by an offset learned over a
  // minute. The box is slow, and the two do not part by `doubtC` more than that offset inside a minute unless
  // one of them is wrong; the box has no way to be wrong so quickly, and the SHT41 has: water on it, or a
  // fault. Then the box stands in, corrected by the offset as it was, and nothing is learned from the SHT41
  // until the two are back within `doubtC` / 2 for `takeBackMs`. An SHT41 reading 20 degrees warm was used as
  // it read, with nothing said, and the true airspeed 3 % out with it (Flights flt-oat-warm).
  //   The air itself changes faster than the box follows in a climb, a descent or a change of speed: the
  //   SHT41 goes with it at once, some 2 C a thousand feet and the heat of the air it slows, and the box
  //   minutes later. So what the two may part by grows with how far the altitude and that heat have moved
  //   inside the same minute (`lapseC` a thousand feet, more than the air ever gives), and the doubt is for
  //   steady flight. Without it, a dive of 18,000 fpm had a good SHT41 doubted, and the heading's reference
  //   34 degrees out for it (Flights cov-inverted).
  //   Past the limit for `doubtHoldMs` before it is doubted, and nothing is learned from it meanwhile: one
  //   reading is not a fault. And what was learned beside an SHT41 is not kept across a minute without it
  //   (the pod off and cooled, its box then settling somewhere else): the offset starts again when it is
  //   back, as there is nothing left to doubt it by. Kept, a pod back after ten minutes off had a good SHT41
  //   doubted for the hour that followed.
  static constexpr float doubtC = 8, lapseC = 3;
  static constexpr uint32_t doubtHoldMs = 3000;
  bool probeDoubted = false;
  uint32_t probeAgreedFrom = 0, movedAt = 0, probeOverFrom = 0, probeLostAt = 0;
  float altLagFt = NAN, ramLagC = NAN;  // The pressure altitude and the slowed air's heat, a minute behind.
  // How far the two may part just now.
  float doubtAllowed(uint32_t now, float indicated, float hPa) {
    bool pressure = isfinite(hPa) && hPa > 0;
    float altFt = pressure ? 145366.45f * (1 - powf(hPa / 1013.25f, .190284f)) : NAN;
    float tas = isfinite(indicated) && pressure ? trueAirspeed(indicated, hPa) * .514444f : 0;
    float ramC = tas * tas / 2010;  // v^2 / 2 cp.
    float k = movedAt ? 1 - expf(-float(uint32_t(now - movedAt)) / learnMs) : 1;
    movedAt = now ? now : 1;
    if (isfinite(altFt)) altLagFt = isfinite(altLagFt) ? altLagFt + k * (altFt - altLagFt) : altFt;
    ramLagC = isfinite(ramLagC) ? ramLagC + k * (ramC - ramLagC) : ramC;
    float moved = isfinite(altFt) && isfinite(altLagFt) ? fabsf(altFt - altLagFt) : 0;
    return doubtC + lapseC * moved / 1000 + fabsf(ramC - ramLagC);
  }
  float chipOffsetC = 0, cabinOffsetC = 0;       // Each chip less the SHT41.
  bool chipLearned = false, cabinLearned = false;
  bool probeSeen = false, probeReading = false;  // The SHT41 has reported since power-on; reports now.
  uint32_t chipAt = 0, cabinAt = 0, probeFrom = 0;
  AirTempSource source = AirTempSource::None;
  float celsius = NAN;      // The still air's temperature, from the source. NAN with none.
  float ratio = NAN;        // True over indicated airspeed. NAN without a pressure.
  bool standardDay = true;  // The ratio is the standard atmosphere's, not from a temperature measured.

  static void learn(float& offset, bool& learned, uint32_t& at, float apart, uint32_t now) {
    if (!isfinite(apart) || fabsf(apart) > limitC) return;
    if (!learned)
      offset = apart;
    else
      offset += (1 - expf(-float(uint32_t(now - at)) / learnMs)) * (apart - offset);
    learned = true;
    at = now;
  }
  // `probeC` what the SHT41 reads, `chipC` the pod's BMP585, `cabinC` the cabin's chip: NAN for each
  // with no current reading. `hPa` the static pressure, `indicated` the indicated airspeed (NAN without).
  void update(uint32_t now, float indicated, float hPa, float probeC, float chipC, float cabinC) {
    bool probe = isfinite(probeC), first = probe && !probeSeen;
    if (probe && !probeReading) {
      probeFrom = now;
      if (probeLostAt && uint32_t(now - probeLostAt) >= uint32_t(learnMs)) chipLearned = false;  // Learned afresh.
    }
    if (!probe && probeReading) probeLostAt = now ? now : 1;
    probeReading = probe;
    float allowed = doubtAllowed(now, indicated, hPa);
    bool over = false;  // Past the limit now, doubted yet or not: nothing is learned from it.
    if (probe && chipLearned && isfinite(chipC)) {
      float off = fabsf(chipC - probeC - chipOffsetC);
      over = off > allowed;
      if (!over)
        probeOverFrom = 0;
      else if (!probeOverFrom)
        probeOverFrom = now ? now : 1;
      if (!probeDoubted && over && uint32_t(now - probeOverFrom) >= doubtHoldMs) probeDoubted = true, probeAgreedFrom = 0;
      if (probeDoubted) {
        if (off > allowed / 2)
          probeAgreedFrom = 0;
        else if (!probeAgreedFrom)
          probeAgreedFrom = now ? now : 1;
        else if (uint32_t(now - probeAgreedFrom) >= takeBackMs)
          probeDoubted = false;
      }
    } else if (!probe || !isfinite(chipC)) {
      probeDoubted = false;  // Nothing to doubt, or nothing to doubt it by.
      probeOverFrom = 0;
    }
    if (probeDoubted) probe = false;
    if (probe) probeSeen = true;
    if (probe && !over) {
      learn(chipOffsetC, chipLearned, chipAt, chipC - probeC, now);
      learn(cabinOffsetC, cabinLearned, cabinAt, cabinC - outsideAir(indicated, hPa, probeC).celsius, now);
    }
    // The first time at once; after a stand-in, once it has read for a while.
    bool takeProbe =
        probe && (first || source == AirTempSource::Probe || uint32_t(now - probeFrom) >= takeBackMs);
    standardDay = false;
    if (takeProbe || isfinite(chipC)) {
      source = takeProbe ? AirTempSource::Probe : AirTempSource::PodChip;
      float c = takeProbe ? probeC : chipC - (chipLearned ? chipOffsetC : 0);
      celsius = outsideAir(indicated, hPa, c).celsius;
    } else if (isfinite(cabinC)) {
      source = AirTempSource::Cabin;
      celsius = cabinC - (cabinLearned ? cabinOffsetC : 0);
      standardDay = !cabinLearned;
    } else {
      source = AirTempSource::None;
      celsius = NAN;
      standardDay = true;
    }
    if (!isfinite(hPa) || hPa <= 0)
      ratio = NAN;
    else if (standardDay)
      ratio = trueAirspeed(100, hPa) / 100;
    else
      ratio = trueOverIndicated(hPa, celsius + 273.15f);
  }
  // True airspeed for this indicated airspeed: NAN without a pressure or an airspeed.
  float tasKt(float indicated) const { return indicated * ratio; }
  // A stand-in where an SHT41 should be: the pod has reported one before (PodStatus::knownSensors).
  bool standingIn(bool podHasProbe) const { return podHasProbe && source != AirTempSource::Probe; }
};
