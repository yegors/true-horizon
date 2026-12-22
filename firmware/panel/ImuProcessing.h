#pragma once
#include <Arduino.h>
#include <math.h>
#include "CabinSensors.h"
#include "Ahrs.h"
#include "LaserAgl.h"

// What the cabin makes of the attitude sensor's reports: attitude from its own turn-compensated
// filter (Ahrs.h), the magnetic heading, the rate of turn, load and the poses the laser height
// is tilted with. Free of the hardware: the BNO085 task (CabinSensors.cpp) hands it each decoded
// report, and the simulator (SimSensors.h) hands it the reports a BNO085 would make in the
// simulated aircraft. Both then go through exactly this code.
//
// Reports in SH-2 units and axes: sensor +X forward, +Y left, +Z up when mounted; world
// east/north/up. Acceleration m/s^2, rotation rate rad/s, field uT. Times: `now` in cabin
// milliseconds when the report arrived, `us` the sensor's own microsecond timestamp.
#if defined(ARDUINO_ARCH_ESP32)
struct ImuLock {
  portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
  void enter() { portENTER_CRITICAL(&mux); }
  void exit() { portEXIT_CRITICAL(&mux); }
};
#else
struct ImuLock {
  void enter() {}
  void exit() {}
};
#endif

// The sensor's stream lost: none of its own gyro or accelerometer reports for 1.2 s, once the session has run
// 3 s. The reports come every 10 ms, and are asked for again after 0.7 s without an attitude, so 1.2 s leaves
// that a chance first. It was 2.2 s, and the attitude then took 7 s to come back in a drive (imuWakeNext). Not the published pose: a new mount (Settings, Calibrate: Set wings level, Identify nose, Reset)
// clears that until the next sample, and the BNO085 task read the gap as the stream gone. In the road
// test each tap restarted the sensor and its filter, 16 s without an attitude in all, and each
// restart was reported as the feed lost, so the key was tapped again.
constexpr uint32_t imuLostMs = 1200, imuAnswerMs = 500;
inline bool imuStreamLost(const CabinImu& s, uint32_t now, uint32_t started) {
  auto fresh = [now](uint32_t at) { return at && now - at < imuLostMs; };
  return now - started >= 3000 && !fresh(s.gyroAt) && !fresh(s.accelAt);
}

// After a session with the sensor has ended: whether it is to be woken through its receive line (wakeSensor) before
// the next. One that said nothing at all is, and so is one that did not answer its reset, whatever else was
// heard: stray bytes of a stream that has stopped once had it sent a second reset it did not answer either.
inline bool imuWakeNext(bool heardFrames, bool answeredReset) {
  return !heardFrames || !answeredReset;
}
// How long that leaves the panel with no attitude from the sensor: the stream missed, the moment given to a sensor
// that spoke, the reset it does not answer, the wake, and its start (measured at 250 ms from a reset to an attitude).
constexpr uint32_t imuPauseMs = 150, imuWakeMs = 220, imuStartMs = 350;
constexpr uint32_t imuRecoveryMs = imuLostMs + imuPauseMs + imuAnswerMs + imuWakeMs + imuStartMs;

// Each pass of the BNO085 task takes every frame waiting, up to imuFramesPerPass, where it took one. SNS-165.
// The sensor library takes one frame a call, and the task passes once a tick at most (1 ms), sharing core 0
// at its priority with the radios and the terrain worker. The sensor sends 340 to 380 frames a second, so a
// task that got two ticks in three fell behind and the port's buffer stayed full: on a drive in December 2026
// it filled 207,000 times, and 1.1 % of the frames were lost. The cap keeps a stream of noise from holding
// the core. `takeOne` reads one frame and says whether there was one.
constexpr int imuFramesPerPass = 16;
template <class TakeOne>
int imuTakeWaiting(TakeOne takeOne) {
  int n = 0;
  while (n < imuFramesPerPass && takeOne()) n++;
  return n;
}

struct ImuProcessor {
  // When the first of each arrived since start-up (the USB 'b' report), cabin milliseconds.
  uint32_t firstAccelAt = 0, firstGyroAt = 0, firstPoseAt = 0;

  CabinImu read() {
    lock.enter();
    CabinImu result = imu;
    lock.exit();
    return result;
  }
  double downAt(uint32_t at) {
    lock.enter();
    double down = poses.downAt(at);
    lock.exit();
    return down;
  }
  // Speed along the nose for the turn compensation, m/s. NAN when there is none. Its rate of
  // change is worked out here too, over a quarter second at least (the pod's airspeed comes ten
  // times a second) and smoothed; a jump too sudden for an aircraft, as when the speed changes
  // source, starts it again.
  // `checkMetresPerSecond`, when there is one, is the same speed found another way (the GPS's velocity less
  // the wind, AirFeed.h), and the rate is taken from it instead. The pitot's rate can be wrong for as long as
  // a fault or a gust lasts: an iced pitot's speed bleeding away while the aircraft gained speed was taken for
  // a deceleration, and the horizon showed the nose 8 degrees high for 15 s (Flights abn-pitot-climb, the
  // truth monitors); a shear's step in the airspeed is no acceleration either. Over all the flights the
  // pitch shown came nearer the truth (the worst 8.3 degrees to 3.3, the median 1.15 to 0.9); after the
  // hardest pulls, the GPS's fifth of a second late, a little further (ups-inverted 2.7 to 3.3). The pitot's
  // rate corrected by the GPS's over seconds did worse in those pulls (5.4), so it is not used.
  struct RateOf {
    float rate = 0, from = 0;
    uint32_t at = 0;
    // A sample that changed faster than `maxSpeedRate` is not a rate to be used, and not none either
    // (SNS-184): the rate is kept as it was. It was put to nothing, and took over a second to come back to
    // what it had been, so the speed coming off in the zoom out of a dive, 7 m/s^2 with a sample over the
    // limit now and then, was left in the accelerometer as gravity, and the horizon read the nose 11 degrees
    // low for as long as the zoom went on (Flights cov-vertical: 5 with it kept).
    // The rate of `v`, updated at most every quarter second.
    void step(float v, uint32_t now) {
      if (!isfinite(v) || !at || now - at > 1500) {
        rate = 0, from = v, at = isfinite(v) ? now : 0;
        return;
      }
      if (now - at < 250) return;
      float seconds = (now - at) * .001f, raw = (v - from) / seconds;
      if (fabsf(raw) <= maxSpeedRate) rate += (1 - expf(-seconds / .6f)) * (raw - rate);
      from = v, at = now;
    }
  };
  // `pathDeg`: the flight path's angle to the horizon, from the GPS's velocity; NAN without one. Past
  // `offNoseDeg` from the pitch, the speed is not along the nose, whatever its size (offNose).
  // `gpsMetresPerSecond`: the GPS's own speed, over the ground and up or down; NAN without a fix.
  void setSpeed(float metresPerSecond, uint32_t now, float checkMetresPerSecond = NAN, float pathDeg = NAN,
                float gpsMetresPerSecond = NAN) {
    bool usable = isfinite(metresPerSecond) && metresPerSecond >= 0 && metresPerSecond < 150;
    bool checked = usable && isfinite(checkMetresPerSecond);
    if (checked != rateChecked) rate = RateOf{};  // A new source: start again.
    rateChecked = checked;
    rate.step(!usable ? NAN : checked ? checkMetresPerSecond : metresPerSecond, now);
    lock.enter();
    speedMps = usable ? metresPerSecond : 0;
    speedRate = usable ? rate.rate : 0;
    speedAt = usable ? now : 0;
    // Borne out (AttitudeFilter::beyond): within a sixth, or 8 m/s, of the airspeed GPS and the wind give.
    // Before a wind is known, within a fifth of the GPS's own speed: a wind of over a fifth of the airspeed
    // leaves it not borne out, and a speed has to be a quarter wrong to have a 25 degree turn refused.
    speedBorneOut = checked ? fabsf(metresPerSecond - checkMetresPerSecond) <= fmaxf(8, checkMetresPerSecond / 6)
                            : usable && isfinite(gpsMetresPerSecond) &&
                                  fabsf(metresPerSecond - gpsMetresPerSecond) <= metresPerSecond / 5;
    path = pathDeg;
    pathAt = isfinite(pathDeg) ? now : 0;
    lock.exit();
  }
  // Twice the angle of attack at which the wing stalls: never flown, only fallen. The GPS's path is over the
  // ground, and a wind moves it a few degrees at a light aircraft's speeds.
  static constexpr float offNoseDeg = 30;
  // The flight path known, and further off the nose than any wing flies: the attitude filter cannot take the
  // turn's push out (AttitudeFilter::update).
  bool offNose(const Rotation& aircraft, uint32_t now) const {
    return pathAt && now - pathAt < speedLifetimeMs && fabsf(pitchDegrees(aircraft) - path) > offNoseDeg;
  }
  void setMount(const Mount& mount) {
    Rotation correction = mount.correction();
    lock.enter();
    mounting = correction;
    mountChanged = true;
    poses.clear();
    imu.poseAt = 0;
    lock.exit();
  }
  void setCompassSave(int8_t state) {
    lock.enter();
    imu.compassSave = state;
    lock.exit();
  }
  // Everything learned is forgotten, as when the sensor resets. The compass-save result stays.
  void reset() {
    yawZeroSet = false;
    turnCount = 0;
    attitude.reset();
    accelUs = gyroUs = propagatedUs = 0;
    propagatedAt = 0;
    // The repeats are kept: a sensor still repeating itself after it is started again has nothing to show
    // (SNS-170), and a hundred of its reports would otherwise be taken and shown each time round.
    wasBeyond = false;
    rate = RateOf{};
    lock.enter();
    speedRate = 0;
    int8_t save = imu.compassSave;
    imu = CabinImu{};
    imu.compassSave = save;
    poses.clear();
    lock.exit();
  }

  // A sensor that repeats itself (SNS-170). Its accelerometer and its gyro have noise of a few steps of
  // their reports each, so the same three figures twice running is already rare, and a hundred times running
  // from both at once is a sensor that has stopped measuring: its link alive and its numbers still. From
  // then every report of its is dropped, until one of the two differs, so the attitude, the heading and the
  // load age out as they do when it is silent, and the task takes its stream for lost and starts it again
  // (imuStreamLost). It showed a horizon and a heading that did not move: through a 90 degree turn, with ATT
  // DISAGREE after 6 s, and through a climb with nothing said (Flights flt-att-frozen).
  static constexpr unsigned repeatsStuck = 100;  // A second of each, at 100 reports a second.
  bool repeating() const { return accelRepeats >= repeatsStuck && gyroRepeats >= repeatsStuck; }
  static void countRepeat(float last[3], unsigned& repeats, float x, float y, float z) {
    bool same = x == last[0] && y == last[1] && z == last[2];
    repeats = !same ? 0 : repeats < repeatsStuck ? repeats + 1 : repeats;
    last[0] = x, last[1] = y, last[2] = z;
  }

  void accelerometer(float x, float y, float z, uint64_t us, uint32_t now) {
    float g = sqrtf(x * x + y * y + z * z) / 9.80665f;
    if (!isfinite(g)) return;
    countRepeat(lastAccelReport, accelRepeats, x, y, z);
    if (repeating()) return;
    accelSensor[0] = x;
    accelSensor[1] = y;
    accelSensor[2] = z;
    accelUs = us;
    if (!firstAccelAt) firstAccelAt = now;
    lock.enter();
    imu.accel[0] = x;
    imu.accel[1] = y;
    imu.accel[2] = z;
    uint32_t dt = now - imu.accelAt;
    imu.totalG = imu.accelAt && dt < 300 ? imu.totalG + (g - imu.totalG) * dt / (70.f + dt) : g;
    imu.accelAt = now;
    // Along the nose, less gravity's share at the pitch shown: the aircraft's own acceleration. Only with an
    // attitude, and smoothed over 0.2 s, past the engine's shake.
    if (imu.poseAt && now - imu.poseAt < 200) {
      Rotation mount = mounting;  // Read under the lock, as currentMount does.
      Rotation body = mount.inverse() * Rotation{x, y, z, 0} * mount;
      float a = body.x - 9.80665f * sinf(imu.pitch * 0.017453292f);
      bool fresh = isfinite(imu.along) && imu.alongAt && now - imu.alongAt < 300;
      imu.along = fresh ? imu.along + (a - imu.along) * dt / (200.f + dt) : a;
      imu.alongAt = now;
    }
    lock.exit();
  }
  void magneticField(float x, float y, float z, uint8_t status, uint32_t now) {
    if (!isfinite(x) || !isfinite(y) || !isfinite(z) || repeating()) return;
    lock.enter();
    imu.field[0] = x;
    imu.field[1] = y;
    imu.field[2] = z;
    imu.fieldAt = now;
    imu.fieldQuality = status & 3;
    lock.exit();
  }
  // The field before the sensor's own calibration (SH-2 Magnetic Field Uncalibrated), uT.
  void magneticUncalibrated(float x, float y, float z, uint32_t now) {
    if (!isfinite(x) || !isfinite(y) || !isfinite(z) || repeating()) return;
    lock.enter();
    imu.rawField[0] = x;
    imu.rawField[1] = y;
    imu.rawField[2] = z;
    imu.rawFieldAt = now;
    lock.exit();
  }
  void gravity(float x, float y, float z, uint32_t now) {
    if (repeating()) return;
    lock.enter();
    imu.gravity[0] = x;
    imu.gravity[1] = y;
    imu.gravity[2] = z;
    imu.gravityAt = now;
    lock.exit();
  }
  void linear(float x, float y, float z, uint32_t now) {
    if (repeating()) return;
    lock.enter();
    imu.linear[0] = x;
    imu.linear[1] = y;
    imu.linear[2] = z;
    imu.linearAt = now;
    lock.exit();
  }
  void gyroscope(float x, float y, float z, uint64_t us, uint32_t now) {
    Rotation mount = currentMount();
    if (!isfinite(x) || !isfinite(y) || !isfinite(z)) return;
    countRepeat(lastGyroReport, gyroRepeats, x, y, z);
    if (repeating()) return;
    lock.enter();
    imu.gyro[0] = x;
    imu.gyro[1] = y;
    imu.gyro[2] = z;
    imu.gyroAt = now;
    lock.exit();
    if (!firstGyroAt) firstGyroAt = now;
    propagate(x, y, z, us, mount, now);
    Rotation body = mount.inverse() * Rotation{x, y, z, 0} * mount;
    updateTurn(body.y, body.z, now);
  }
  // The rotation vector (`magnetic`, referenced to magnetic north) or the game rotation vector.
  // `accuracy`: the rotation vector's estimate of its heading error, radians (SH-2), NAN without one.
  void rotation(bool magnetic, float x, float y, float z, float w, uint8_t status, uint32_t now, float accuracy = NAN) {
    Rotation mount = currentMount();
    float norm = x * x + y * y + z * z + w * w;
    if (!(norm > .9f && norm < 1.1f) || repeating()) return;
    float scale = 1 / sqrtf(norm);
    Rotation raw{x * scale, y * scale, z * scale, w * scale};
    Rotation aircraft = raw * mount;
    if (magnetic) {
      // SH-2 world is east/north/up. Mount sensor +X forward, +Y left and +Z up.
      Rotation nose = aircraft.nose();
      float bearing = fmodf(atan2f(nose.x, nose.y) * RAD_TO_DEG + 360, 360);
      lock.enter();
      imu.magnetic = bearing;
      imu.magAt = now;
      imu.magQuality = status & 3;
      imu.magAccuracy = isfinite(accuracy) && accuracy >= 0 ? accuracy * RAD_TO_DEG : NAN;
      imu.magHorizontal = hypotf(nose.x, nose.y) > .17f;
      lock.exit();
      return;
    }
    // The BNO085's own game rotation vector is no longer the attitude source. Keep
    // its bank and pitch for side-by-side comparison with the compensated filter.
    lock.enter();
    imu.bnoBank = bankDegrees(aircraft);
    imu.bnoPitch = pitchDegrees(aircraft);
    imu.bnoAt = now;
    lock.exit();
  }

  static float bankDegrees(const Rotation& a) {
    return atan2f(2 * (a.y * a.z + a.w * a.x), 1 - 2 * (a.x * a.x + a.y * a.y)) * RAD_TO_DEG;
  }
  static float pitchDegrees(const Rotation& a) {
    Rotation nose = a.nose();
    return atan2f(nose.z, hypotf(nose.x, nose.y)) * RAD_TO_DEG;
  }

 private:
  ImuLock lock;
  CabinImu imu;
  PoseHistory poses;
  bool yawZeroSet = false;
  float yawZero = 0;
  Rotation mounting;
  bool mountChanged = false;

  // A new mount starts the attitude's yaw, the turn and the poses again.
  Rotation currentMount() {
    lock.enter();
    Rotation mount = mounting;
    if (mountChanged) {
      mountChanged = false;
      yawZeroSet = false;
      turnCount = 0;
      imu.poseAt = imu.magAt = imu.turnAt = 0;
    }
    lock.exit();
    return mount;
  }

  // Average over the last second of gyro samples; do not bridge a sensor outage.
  struct TurnSample {
    uint32_t at;
    float rate;
  };
  TurnSample turnWindow[32]{};
  unsigned turnCount = 0, nextTurn = 0;
  float noseHorizontalSq = 0, upY = 0, upZ = 0;

  void updateTurn(float bodyY, float bodyZ, uint32_t now) {
    lock.enter();
    bool posed = imu.poseAt && now - imu.poseAt < 200;
    lock.exit();
    if (!posed || noseHorizontalSq < .03f || !isfinite(bodyY) || !isfinite(bodyZ)) {
      turnCount = 0;
      lock.enter();
      imu.turnAt = 0;
      lock.exit();
      return;
    }
    // Bearing increases clockwise. Rotation about the nose itself cannot turn the nose.
    const float rate = -(bodyY * upY + bodyZ * upZ) * RAD_TO_DEG / noseHorizontalSq;
    if (turnCount && now - turnWindow[(nextTurn + 31) % 32].at >= 200) turnCount = 0;
    turnWindow[nextTurn] = {now, rate};
    nextTurn = (nextTurn + 1) % 32;
    if (turnCount < 32) turnCount++;
    float area = 0;
    uint32_t duration = 0;
    for (unsigned back = 1; back < turnCount && duration < 1000; back++) {
      TurnSample newest = turnWindow[(nextTurn + 32 - back) % 32];
      TurnSample older = turnWindow[(nextTurn + 31 - back) % 32];
      uint32_t dt = newest.at - older.at;
      if (!dt) continue;
      uint32_t span = dt < 1000u - duration ? dt : 1000u - duration;
      float edge = newest.rate + (older.rate - newest.rate) * span / dt;
      area += (newest.rate + edge) * .5f * span;
      duration += span;
    }
    if (!duration) return;
    float mean = area / duration;
    lock.enter();
    imu.turnRate = fabsf(mean) < (imu.turnRate == 0 ? .25f : .15f) ? 0 : mean;
    imu.turnAt = now;
    lock.exit();
  }

  // Attitude comes from the cabin's own turn-compensated filter (Ahrs.h), fed with
  // calibrated gyro and raw accelerometer reports at 100 Hz.
  AttitudeFilter attitude;
  float accelSensor[3]{};
  uint64_t accelUs = 0, gyroUs = 0;
  uint64_t propagatedUs = 0;  // The gyro report the attitude was last carried on with; 0 before the first.
  float lastAccelReport[3]{}, lastGyroReport[3]{};
  unsigned accelRepeats = 0, gyroRepeats = 0;  // How many times running each has repeated its last report.
  // An attitude not carried on for `gapUs` is settled again, and for `lostUs` not carried on at all (SNS-172):
  // the display has withdrawn it for its age by the first (0.5 s), and what the aircraft did meanwhile was
  // not measured.
  static constexpr uint64_t gapUs = 500000, lostUs = 2000000;
  uint32_t propagatedAt = 0;  // The panel's time of that report, ms; 0 before the first.
  bool wasBeyond = false;  // The gyro was beyond correction at the last report (AttitudeFilter::beyond).
  bool speedBorneOut = false;  // The speed given agrees with the one GPS and the wind give (setSpeed).
  float speedMps = 0, speedUsed = 0, speedRate = 0;
  uint32_t speedAt = 0;
  float path = NAN;  // The flight path's angle, degrees (setSpeed's `pathDeg`).
  uint32_t pathAt = 0;
  RateOf rate;               // The speed's rate (setSpeed's own).
  bool rateChecked = false;  // ...taken from the check speed.
  static constexpr float maxSpeedRate = 8;  // m/s^2: more than any light aircraft gains or loses.
  static constexpr uint32_t speedLifetimeMs = 1500;
  static constexpr uint64_t accelLifetimeUs = 50000;

  void publish(const Rotation& raw, const Rotation& mount, uint32_t now) {
    Rotation aircraft = raw * mount;
    Rotation nose = aircraft.nose();
    // SH-2 world is east/north/up. Mount sensor +X forward, +Y left and +Z up.
    float bearing = fmodf(atan2f(nose.x, nose.y) * RAD_TO_DEG + 360, 360);
    noseHorizontalSq = nose.x * nose.x + nose.y * nose.y;
    upY = 2 * (aircraft.y * aircraft.z + aircraft.w * aircraft.x);
    upZ = 1 - 2 * (aircraft.x * aircraft.x + aircraft.y * aircraft.y);
    if (!yawZeroSet) {
      yawZero = bearing;
      yawZeroSet = true;
    }
    lock.enter();
    imu.bank = bankDegrees(aircraft);
    imu.pitch = pitchDegrees(aircraft);
    imu.yaw = remainderf(bearing - yawZero, 360);
    imu.rawPose = raw;
    imu.poseAt = now;
    if (!firstPoseAt) firstPoseAt = now;
    imu.ahrsTrust = attitude.trust;
    imu.gyroBeyond = false;
    imu.aligning = attitude.aligning();
    imu.ahrsSpeed = speedUsed;
    if (!mountChanged) poses.add(now, aircraft);
    lock.exit();
  }

  void propagate(float gx, float gy, float gz, uint64_t timestampUs, const Rotation& mount, uint32_t now) {
    int64_t accelAge = int64_t(timestampUs - accelUs);
    bool accelFresh = accelUs && accelAge < int64_t(accelLifetimeUs) && accelAge > -int64_t(accelLifetimeUs);
    float dt = gyroUs && timestampUs > gyroUs ? float(timestampUs - gyroUs) * 1e-6f : 0;
    gyroUs = timestampUs;
    if (!accelFresh) return;  // Never propagate on a gyro alone across an accelerometer outage.
    // Back after a gap (SNS-172): reports lost, the sensor silent or repeating itself, the accelerometer out.
    // Carried on as it was, the attitude came back wrong by whatever the aircraft had done meanwhile and was
    // shown at once, pulled right only over the filter's 8 s: after a silence through a climb the nose was
    // drawn 7 degrees low with nothing said (Flights flt-att-silent).
    //   Up to `lostUs`: the attitude is kept and settled again, fast. It is out by what was flown in the gap,
    //   a few degrees, and the accelerometer less the turn's push finds the rest in a second. Started afresh
    //   instead, a turn of over 1.2 g had no attitude at all until the load came off, as the accelerometer
    //   alone cannot find gravity there: half a minute with none after 0.6 s lost in a 45 degree turn.
    //   Longer: nothing of it is worth keeping, and it is found again from the start, with its aligning
    //   notice in a turn, as after a reset.
    // Both clocks have to say so. The sensor's own times alone would make a gap of a step in them, and the
    // panel's alone of a task that was kept waiting with every report still in its buffer.
    uint64_t gap = propagatedUs && timestampUs > propagatedUs ? timestampUs - propagatedUs : 0;
    if (attitude.ready && gap > gapUs && propagatedAt && now - propagatedAt > gapUs / 2000) {
      if (gap > lostUs) {
        attitude.reset();
        yawZeroSet = false;
        turnCount = 0;
        lock.enter();
        poses.clear();
        imu.poseAt = imu.turnAt = 0;
        lock.exit();
      } else {
        attitude.settled = 0;
      }
    }
    propagatedAt = now ? now : 1;
    propagatedUs = timestampUs;
    lock.enter();
    bool speedFresh = speedAt && now - speedAt < speedLifetimeMs;
    float speed = speedFresh ? speedMps : 0, rate = speedFresh ? speedRate : 0;
    bool off = attitude.ready && offNose(attitude.q * mount, now);
    bool checkedNow = speedFresh && speedBorneOut;
    lock.exit();
    const float gyro[3] = {gx, gy, gz};
    speedUsed = speed;
    attitude.speedChecked = checkedNow;
    attitude.update(gyro, accelSensor, speed, mount, dt, rate, off);
    // A gyro beyond correction (SNS-171): the attitude worked out is not the aircraft's, and is not given.
    // Within it again, the attitude is found from the start: what was worked out meanwhile is worth nothing.
    if (attitude.beyond) {
      lock.enter();
      poses.clear();
      imu.poseAt = imu.turnAt = 0;
      imu.gyroBeyond = wasBeyond = true;
      lock.exit();
      return;
    }
    if (wasBeyond) {
      wasBeyond = false;
      attitude.reset();
      yawZeroSet = false;
      turnCount = 0;
      return;
    }
    if (attitude.ready) publish(attitude.q, mount, now);
  }
};
