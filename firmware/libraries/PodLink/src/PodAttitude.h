#pragma once
#include <math.h>
#include <stdint.h>
#include "PodLink.h"

// The pod's own attitude, worked out on the pod from its gyro, its accelerometer and its own airspeed. It is
// the panel's first source of attitude, and the panel's own sensor (Ahrs.h) is the backup, so this shares as
// little with that one as it can: another maker's sensor, another processor, no GPS, and another method,
// written from the requirement and not from Ahrs.h. That one is a complementary filter with fixed gains. This
// is an extended Kalman filter of the attitude's error and the gyro's bias, whose gain follows from how sure
// it is of each. The pod, the simulator and the desktop checks (tests/PodChecks.cpp) run this same code.
//
// Axes: the pod's, x ahead along the pitot, y left, z up. World: z up, the heading arbitrary, as nothing here
// knows north. Rates rad/s, the accelerometer's force m/s^2, speed m/s.
//
// An accelerometer feels the turn as well as gravity. The turn's part is the rate of turn times the speed, and
// the change of speed is along the nose: both are taken off with the pod's own true airspeed before what is
// left is compared with gravity. Without an airspeed, the accelerometer is not used while the pod turns, and
// the gyro carries the attitude alone: good for a minute or two.
struct PodAttitudeFilter {
  static constexpr float g = 9.80665f, degrees = 57.29578f;
  static constexpr float gyroNoise = .003f;      // rad/s per root Hz: the part's, and what a mount adds.
  static constexpr float biasWalk = 2e-5f;       // rad/s per root second.
  static constexpr float tiltNoise = .3f;        // What one reading of gravity is trusted to, in g.
  static constexpr float forceGate = .15f;       // Past this far from one g, what is left is not gravity.
  static constexpr float turningDps = 2, stillDps = .5f;
  static constexpr float settleS = 2;            // Running this long before the attitude is given.
  static constexpr float biasMost = .035f;       // rad/s, 2 degrees a second: more is a gyro that has failed.
  static constexpr float leanMost = .03f, leansS = 25;  // In g; seconds. See correct().
  static constexpr float refusedS = 4;           // Gravity not found this long, though the force is one g.
  static constexpr float stuckS = .5f;           // The same reading over and over for this long.
  static constexpr float mostSpeedRate = 8;      // m/s^2: a faster change is the sensor's, not the aircraft's.

  float q[4] = {0, 0, 0, 1};  // Pod to world, scalar last.
  float bias[3] = {0, 0, 0};
  bool ready = false;

  // Everything found is forgotten but the bias learned at rest, which is the part's and not the flight's.
  void reset() {
    float b[3] = {restBias[0], restBias[1], restBias[2]};
    bool known = rested;
    *this = PodAttitudeFilter{};
    if (known) knownBias(b);
  }
  // The bias as last learned at rest: kept across a power-off by the pod, so one started in the air has it.
  void knownBias(const float b[3]) {
    for (int i = 0; i < 3; i++) restBias[i] = bias[i] = b[i];
    rested = true;
  }
  bool rested = false;
  float restBias[3] = {0, 0, 0};

  // One reading of the gyro and the accelerometer, `dt` seconds after the last. `speed`: the pod's own true
  // airspeed, NAN without one.
  void update(const float gyro[3], const float force[3], float speed, float dt) {
    for (int i = 0; i < 3; i++)
      if (!isfinite(gyro[i]) || !isfinite(force[i])) return;
    // A sensor that repeats itself has stopped measuring: both have noise of a few steps in every reading, so the
    // same six figures for half a second are not a reading. Found afresh once they change.
    bool same = true;
    for (int i = 0; i < 3; i++) same = same && gyro[i] == last[i] && force[i] == last[i + 3], last[i] = gyro[i], last[i + 3] = force[i];
    repeated = same ? repeated + (dt > 0 ? dt : 0) : 0;
    if (repeated >= stuckS) {
      float kept[6], held = repeated;
      for (int i = 0; i < 6; i++) kept[i] = last[i];
      reset();
      for (int i = 0; i < 6; i++) last[i] = kept[i];
      repeated = held;
      return;
    }
    if (!ready) {
      align(force);
      return;
    }
    if (!(dt > 0) || dt > .5f) {
      // A hole in the readings: what was turned through it is not known.
      if (dt > .5f) reset();
      return;
    }
    float w[3] = {gyro[0] - bias[0], gyro[1] - bias[1], gyro[2] - bias[2]};
    float dps = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]) * degrees;
    turning += (dps - turning) * fminf(1, dt / .2f);
    stepSpeed(speed, dt);
    rest(gyro, force, dt);
    predict(w, dt);
    correct(w, force, dt);
    age += dt;
    still = turning <= stillDps ? still + dt : 0;
    if (still >= settleS || hasSpeed) grounded = true;
  }

  // Still being found: running for under two seconds, or turned since the start with neither a still moment
  // nor an airspeed to tell the turn from gravity.
  bool aligning() const { return !ready || age < settleS || !(grounded || turning <= turningDps); }
  // The gyro is wrong by more than can be corrected: its bias is past what a working one has, or gravity has
  // not been where its rates put it for four seconds of steady force.
  bool beyond() const { return failed; }
  bool aided() const { return hasSpeed; }
  void rates(const float gyro[3], float out[3]) const {
    for (int i = 0; i < 3; i++) out[i] = gyro[i] - bias[i];
  }
  // Right wing down and nose up positive, degrees.
  float bankDeg() const {
    return atan2f(2 * (q[1] * q[2] + q[3] * q[0]), 1 - 2 * (q[0] * q[0] + q[1] * q[1])) * degrees;
  }
  float pitchDeg() const {
    float s = 2 * (q[0] * q[2] - q[3] * q[1]);
    return asinf(s > 1 ? 1 : s < -1 ? -1 : s) * degrees;
  }

 private:
  float P[6][6] = {};  // The error's covariance: three of tilt and turn, rad^2, three of bias.
  float age = 0, still = 0, turning = 0, refused = 0, sizeLow = NAN;
  float speedNow = NAN, speedFrom = NAN, speedRate = 0, speedHeld = 0, speedGone = 0;
  float last[6] = {}, repeated = 0;
  float forceMean[3] = {0, 0, 0}, rateMean[3] = {0, 0, 0}, forceSpread = 1, atRest = 0;
  float leftSlow[3] = {0, 0, 0}, leanLow[3] = {0, 0, 0}, leaning = 0;
  bool grounded = false, hasSpeed = false, failed = false;

  void align(const float f[3]) {
    float n = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (!(n > .8f * g && n < 1.2f * g)) return;
    float ux = f[0] / n, uy = f[1] / n, uz = f[2] / n, w = 1 + uz;
    if (w < 1e-5f) {
      q[0] = 1, q[1] = q[2] = q[3] = 0;
    } else {
      float s = 1 / sqrtf(ux * ux + uy * uy + w * w);
      q[0] = uy * s, q[1] = -ux * s, q[2] = 0, q[3] = w * s;
    }
    for (auto& row : P)
      for (float& v : row) v = 0;
    for (int i = 0; i < 3; i++) P[i][i] = .3f * .3f, P[i + 3][i + 3] = rested ? .001f * .001f : .01f * .01f;
    age = still = refused = turning = 0;
    grounded = failed = false;
    sizeLow = 1;
    leftSlow[0] = leftSlow[1] = leftSlow[2] = 0;
    leanLow[0] = leanLow[1] = leanLow[2] = leaning = 0;
    ready = true;
  }
  // The airspeed comes ten times a second. Its rate is taken over half a second and smoothed over one. One held
  // for two seconds without a new one is no longer one.
  void stepSpeed(float speed, float dt) {
    if (!isfinite(speed) || speed < 10) {
      speedGone += dt;
      if (speedGone > 2) hasSpeed = false, speedNow = speedFrom = NAN, speedRate = 0;
      return;
    }
    speedGone = 0;
    if (!hasSpeed) speedFrom = speed, speedHeld = 0, speedRate = 0;
    hasSpeed = true;
    speedNow = speed;
    speedHeld += dt;
    if (speedHeld < .5f) return;
    float rate = (speed - speedFrom) / speedHeld;
    if (fabsf(rate) <= mostSpeedRate) speedRate += (rate - speedRate) * (1 - expf(-speedHeld));
    speedFrom = speed, speedHeld = 0;
  }
  // At rest with the engine off, the gyro's whole reading is its bias, the part about the vertical too, which
  // gravity never shows and the heading drifts by. Rest is a force that holds to 0.02 m/s^2 for three seconds, as
  // no engine and no air lets it, with next to no rate and no airspeed.
  void rest(const float gyro[3], const float force[3], float dt) {
    float k = fminf(1, dt / .5f);
    bool quiet = !hasSpeed;
    for (int i = 0; i < 3; i++) {
      forceMean[i] += k * (force[i] - forceMean[i]);
      forceSpread += fminf(1, dt / 1.f) * ((force[i] - forceMean[i]) * (force[i] - forceMean[i]) - forceSpread);
      rateMean[i] += k * (gyro[i] - rateMean[i]);
      quiet = quiet && fabsf(rateMean[i]) < .02f;
    }
    quiet = quiet && forceSpread < .0016f;
    atRest = quiet ? atRest + dt : 0;
    if (atRest < 3) return;
    for (int i = 0; i < 3; i++) {
      bias[i] += fminf(1, dt / 2) * (gyro[i] - bias[i]);
      if (atRest > 8) restBias[i] = bias[i], rested = true;
      P[i + 3][i + 3] = fminf(P[i + 3][i + 3], .0005f * .0005f);
    }
  }
  void predict(const float w[3], float dt) {
    float size = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]), half = size * dt / 2;
    float s = size > 1e-9f ? sinf(half) / size : dt / 2;
    turn(w[0] * s, w[1] * s, w[2] * s, cosf(half));
    // F = [I - [w]dt, -I dt; 0, I].
    float F[6][6] = {};
    for (int i = 0; i < 6; i++) F[i][i] = 1;
    F[0][1] = w[2] * dt, F[0][2] = -w[1] * dt;
    F[1][0] = -w[2] * dt, F[1][2] = w[0] * dt;
    F[2][0] = w[1] * dt, F[2][1] = -w[0] * dt;
    for (int i = 0; i < 3; i++) F[i][i + 3] = -dt;
    float A[6][6];
    for (int i = 0; i < 6; i++)
      for (int j = 0; j < 6; j++) {
        A[i][j] = 0;
        for (int k = 0; k < 6; k++) A[i][j] += F[i][k] * P[k][j];
      }
    for (int i = 0; i < 6; i++)
      for (int j = 0; j < 6; j++) {
        float v = 0;
        for (int k = 0; k < 6; k++) v += A[i][k] * F[j][k];
        P[i][j] = v;
      }
    for (int i = 0; i < 3; i++) {
      P[i][i] += gyroNoise * gyroNoise * dt;
      P[i + 3][i + 3] += biasWalk * biasWalk * dt;
    }
  }
  void correct(const float w[3], const float f[3], float dt) {
    float v = hasSpeed ? speedNow : 0, dv = hasSpeed ? speedRate : 0;
    // The force less the aircraft's own acceleration, in g: gravity's, if the rates and the speed are right.
    float m[3] = {(f[0] - dv) / g, (f[1] - w[2] * v) / g, (f[2] + w[1] * v) / g};
    float up[3] = {2 * (q[0] * q[2] - q[3] * q[1]), 2 * (q[1] * q[2] + q[3] * q[0]),
                   1 - 2 * (q[0] * q[0] + q[1] * q[1])};
    float size = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
    float raw = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]) / g;
    sizeLow += (size - sizeLow) * fminf(1, dt / .15f);
    for (int i = 0; i < 3; i++) leftSlow[i] += (m[i] - up[i] - leftSlow[i]) * fminf(1, dt / 2);
    float leftOver = sqrtf(leftSlow[0] * leftSlow[0] + leftSlow[1] * leftSlow[1] + leftSlow[2] * leftSlow[2]);
    // Found where the rates say it is not, and for long: the accelerometer by itself reads one g, as in steady
    // flight, and what is left once the turn the gyro claims is taken off is not gravity.
    bool contradicted = age > settleS && leftOver > .2f && fabsf(raw - 1) < .1f;
    refused = contradicted ? fminf(refusedS, refused + dt) : fmaxf(0, refused - dt);
    float most = fmaxf(fabsf(bias[0]), fmaxf(fabsf(bias[1]), fabsf(bias[2])));
    if (refused >= refusedS || most >= biasMost) failed = true;
    else if (refused <= 0 && most < .9f * biasMost) failed = false;

    if (!hasSpeed && turning > turningDps) return;
    float off = fabsf(sizeLow - 1);
    if (off >= forceGate || fabsf(size - 1) > .4f) return;
    float slack = off / forceGate, R = tiltNoise * tiltNoise * (1 + 20 * slack * slack);
    // What is left stands off from where the gyro has carried gravity to. A tilt that was really there would have
    // been turned through, and the gyro would have it: a force that leans with no turn to explain it is the
    // aircraft speeding up, or an airspeed that is wrong, and is worth the less the more it leans. A take-off roll
    // was taken for the nose 5 degrees up. No aircraft here speeds up for `leansS` on end: a lean that lasts longer
    // is the attitude's own error after all, and is put right.
    for (int i = 0; i < 3; i++) leanLow[i] += (m[i] - up[i] - leanLow[i]) * fminf(1, dt / .3f);
    float lean = sqrtf(leanLow[0] * leanLow[0] + leanLow[1] * leanLow[1] + leanLow[2] * leanLow[2]);
    leaning = lean > 1.5f * leanMost ? fminf(leansS + 5, leaning + dt) : fmaxf(0, leaning - 2 * dt);
    if (age > settleS + 3 && leaning < leansS) R *= 1 + (lean / leanMost) * (lean / leanMost);
    if (age < settleS) R *= .04f;  // At the start, found fast.
    // Three readings, one at a time: m - up = [up]x error.
    const float H[3][3] = {{0, -up[2], up[1]}, {up[2], 0, -up[0]}, {-up[1], up[0], 0}};
    float e[6] = {};
    for (int r = 0; r < 3; r++) {
      float PH[6], S = R;
      for (int i = 0; i < 6; i++) PH[i] = P[i][0] * H[r][0] + P[i][1] * H[r][1] + P[i][2] * H[r][2];
      for (int k = 0; k < 3; k++) S += H[r][k] * PH[k];
      float y = m[r] - up[r];
      for (int k = 0; k < 3; k++) y -= H[r][k] * e[k];
      for (int i = 0; i < 6; i++) e[i] += PH[i] / S * y;
      for (int i = 0; i < 6; i++)
        for (int j = 0; j < 6; j++) P[i][j] -= PH[i] * PH[j] / S;
    }
    // Gravity says nothing of the heading, nor of a bias about it: none is taken from it. In a turn the two seem
    // to be tied, and a wrong airspeed in one left a drift of 0.1 degree a second on the heading (Flights
    // flt-pitot-iced). The bias about the vertical is learned at rest (rest()).
    float about = e[0] * up[0] + e[1] * up[1] + e[2] * up[2], drift = e[3] * up[0] + e[4] * up[1] + e[5] * up[2];
    for (int i = 0; i < 3; i++) e[i] -= about * up[i], e[i + 3] -= drift * up[i];
    turn(e[0] / 2, e[1] / 2, e[2] / 2, 1);
    for (int i = 0; i < 3; i++) {
      bias[i] += e[i + 3];
      bias[i] = bias[i] > biasMost ? biasMost : bias[i] < -biasMost ? -biasMost : bias[i];
    }
    for (int i = 0; i < 6; i++) {
      for (int j = 0; j < i; j++) P[i][j] = P[j][i] = (P[i][j] + P[j][i]) / 2;
      if (!(P[i][i] > 1e-12f)) P[i][i] = 1e-12f;
      if (P[i][i] > (i < 3 ? 10.f : .01f)) P[i][i] = i < 3 ? 10.f : .01f;
    }
  }
  // q <- q * (x, y, z, w), kept at length one.
  void turn(float x, float y, float z, float w) {
    float a[4] = {q[3] * x + q[0] * w + q[1] * z - q[2] * y, q[3] * y + q[1] * w + q[2] * x - q[0] * z,
                  q[3] * z + q[2] * w + q[0] * y - q[1] * x, q[3] * w - q[0] * x - q[1] * y - q[2] * z};
    float n = 1 / sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2] + a[3] * a[3]);
    for (int i = 0; i < 4; i++) q[i] = a[i] * n;
  }
};

// The frame the pod sends of it (PodLink::AttitudeFrame). `gyroRead`: the gyro answers. `field`: the magnetometer's
// reading in the pod's axes, uT, null when it does not answer.
inline PodLink::AttitudeFrame podAttitudeFrame(const PodAttitudeFilter& a, bool gyroRead, const float rate[3],
                                               const float force[3], const float* field, uint16_t sequence, uint32_t boot,
                                               uint32_t sampleMs) {
  PodLink::AttitudeFrame f{};
  bool found = gyroRead && a.ready && !a.beyond();
  f.flags = uint8_t((found && !a.aligning() ? PodLink::AttitudeGood : 0) |
                    (gyroRead && !a.beyond() && a.aligning() ? PodLink::AttitudeAligning : 0) |
                    (a.beyond() ? PodLink::GyroBeyond : 0) | (a.aided() ? PodLink::AirspeedAided : 0) |
                    (field ? PodLink::FieldGood : 0));
  f.sequence = sequence, f.boot = boot, f.sampleMs = sampleMs;
  float w[3];
  a.rates(rate, w);
  for (int i = 0; i < 4; i++) f.pose[i] = PodLink::packed(a.q[i], 1 / 32767.f);
  for (int i = 0; i < 3; i++) {
    f.rate[i] = PodLink::packed(gyroRead ? w[i] : 0, .001f);
    f.force[i] = PodLink::packed(gyroRead ? force[i] : 0, .005f);
    f.field[i] = PodLink::packed(field ? field[i] : 0, .01f);
  }
  PodLink::seal(f);
  return f;
}
