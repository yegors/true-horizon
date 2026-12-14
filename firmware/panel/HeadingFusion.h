#pragma once
// The heading from everything the panel has: the gyro carries it, the compass and the GPS track correct it,
// and each is checked against the other and against the gyro's own turns.
//
// The road test showed the heading 41 degrees from the GPS track at the median, more than 30
// degrees off for two thirds of the drive and 150 to 167 degrees off for whole stretches, untagged, as a
// qualified magnetic heading: the sensor's own fusion in a car's steel. A compass alone cannot see that it is
// wrong. The GPS track can: on the wheels the nose points along it, and in the air it is the heading and the
// wind, which turns separate (the wind triangle). But the GPS can be wrong too, jammed or spoofed, and the
// compass right. So neither is simply preferred:
//
// - The gyro's yaw carries the heading between corrections. Each reference has its own estimate of the
//   gyro's offset from magnetic north (`Offset`): one corrected only by the compass, one only by the GPS.
//   They are independent, so they can be compared.
// - A reference whose readings do not follow the gyro's turns is inconsistent: its innovations are larger
//   than its stated error (the average normalised innovation, `nis`). A compass in a car's iron reads a
//   different error at every heading; a spoofed track turns when the aircraft does not.
// - The compass's error at each heading (its deviation, as on a compass card) is learned from the GPS
//   while the GPS is trusted, and kept across power-offs: from then on the compass alone is right too, as
//   when the GPS goes.
// - When the two disagree, the one that is inconsistent, or reported jammed or spoofed, or whose field is
//   off the world's model, is left out, and the pilot is told which (`chip`, `explain`). When neither can be
//   blamed the pilot is told they disagree, and the compass is shown, as a standby compass would be.
//
// Free of the panel, for the desktop checks (tests/HeadingChecks.cpp).
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace compass {

inline float wrap360(float a) {
  a = fmodf(a, 360);
  return a < 0 ? a + 360 : a;
}
inline float wrap180(float a) { return remainderf(a, 360); }

// The compass's error by heading, learned: d(h) = c0 + c1 cos h + s1 sin h + c2 cos 2h + s2 sin 2h, degrees,
// h the magnetic heading. A constant (the unit's own nose, a mount turned), one cycle (hard iron, an
// offset field) and two cycles (soft iron, a field stretched): the terms of a compass card. Least squares
// with a prior that holds each term near zero until the headings it needs have been seen, so a drive along
// one road teaches only the constant. Older samples fade over an hour of learning.
struct Deviation {
  static constexpr int n = 5;
  static constexpr float sampleSigma = 4;    // Degrees: one second's compass residual.
  static constexpr float priorConstant = 45;  // Degrees: what is known of each term before any sample.
  static constexpr float priorHarmonic = 12;
  static constexpr float fadeSeconds = 3600;  // Of samples taken, not of time.
  float A[n][n] = {}, b[n] = {};  // Information: the samples only, the prior added when solving.
  float c[n] = {};
  float covariance[n][n] = {};  // Of the coefficients, with the prior.
  float seconds = 0;            // Learning taken, faded.
  float sectors[12] = {};       // Weight seen in each 30-degree sector of heading.
  bool solved = false;

  static void basis(float headingDeg, float h[n]) {
    float a = headingDeg * 0.017453293f;
    h[0] = 1;
    h[1] = cosf(a);
    h[2] = sinf(a);
    h[3] = cosf(2 * a);
    h[4] = sinf(2 * a);
  }
  float at(float headingDeg) const {
    float h[n];
    basis(headingDeg, h);
    float d = 0;
    for (int i = 0; i < n; i++) d += c[i] * h[i];
    return d;
  }
  // Its own error at that heading, 1 sigma, degrees.
  float sigmaAt(float headingDeg) const {
    if (!solved) return priorConstant;
    float h[n], v = 0;
    basis(headingDeg, h);
    for (int i = 0; i < n; i++)
      for (int j = 0; j < n; j++) v += h[i] * covariance[i][j] * h[j];
    return sqrtf(fmaxf(v, 0));
  }
  // `residual`: the compass less the heading the GPS gives, degrees, taken over `dt` seconds.
  void add(float headingDeg, float residual, float dt) {
    float fade = expf(-dt / fadeSeconds), h[n], w = dt / (sampleSigma * sampleSigma);
    basis(headingDeg, h);
    for (int i = 0; i < n; i++) {
      b[i] = b[i] * fade + w * h[i] * residual;
      for (int j = 0; j < n; j++) A[i][j] = A[i][j] * fade + w * h[i] * h[j];
    }
    for (float& s : sectors) s *= fade;
    sectors[int(wrap360(headingDeg) / 30) % 12] += dt;
    seconds = seconds * fade + dt;
  }
  // Sectors of 30 degrees with at least 20 s of learning: how much of the card is known.
  int sectorsLearned() const {
    int k = 0;
    for (float s : sectors) k += s >= 20;
    return k;
  }
  void solve() {
    float m[n][2 * n];
    for (int i = 0; i < n; i++) {
      for (int j = 0; j < n; j++) {
        float prior = i == j ? 1 / (i == 0 ? priorConstant * priorConstant : priorHarmonic * priorHarmonic) : 0;
        m[i][j] = A[i][j] + prior;
        m[i][n + j] = i == j;
      }
    }
    // Gauss-Jordan on a symmetric positive-definite matrix: no pivoting needed, but take it anyway.
    for (int col = 0; col < n; col++) {
      int pivot = col;
      for (int r = col + 1; r < n; r++)
        if (fabsf(m[r][col]) > fabsf(m[pivot][col])) pivot = r;
      if (fabsf(m[pivot][col]) < 1e-12f) return;
      if (pivot != col)
        for (int k = 0; k < 2 * n; k++) {
          float t = m[col][k];
          m[col][k] = m[pivot][k];
          m[pivot][k] = t;
        }
      float inv = 1 / m[col][col];
      for (int k = 0; k < 2 * n; k++) m[col][k] *= inv;
      for (int r = 0; r < n; r++) {
        if (r == col) continue;
        float f = m[r][col];
        if (f != 0)
          for (int k = 0; k < 2 * n; k++) m[r][k] -= f * m[col][k];
      }
    }
    for (int i = 0; i < n; i++) {
      c[i] = 0;
      for (int j = 0; j < n; j++) {
        covariance[i][j] = m[i][n + j];
        c[i] += covariance[i][j] * b[j];
      }
    }
    solved = true;
  }
  void clear() { *this = Deviation{}; }
  // Kept across power-offs: the samples' information (`A`'s upper triangle and `b`), 20 floats.
  static constexpr int storedFloats = n * (n + 1) / 2 + n + 13;
  void store(float* out) const {
    int k = 0;
    for (int i = 0; i < n; i++)
      for (int j = i; j < n; j++) out[k++] = A[i][j];
    for (int i = 0; i < n; i++) out[k++] = b[i];
    out[k++] = seconds;
    for (float s : sectors) out[k++] = s;
  }
  // Read back at half weight: the installation may have changed since, and the new drive or flight
  // should be able to correct it within minutes.
  bool load(const float* in) {
    Deviation d;
    int k = 0;
    for (int i = 0; i < n; i++)
      for (int j = i; j < n; j++) d.A[i][j] = d.A[j][i] = .5f * in[k++];
    for (int i = 0; i < n; i++) d.b[i] = .5f * in[k++];
    d.seconds = .5f * in[k++];
    for (float& s : d.sectors) s = .5f * in[k++];
    for (int i = 0; i < n; i++)
      if (!isfinite(d.b[i]) || !isfinite(d.A[i][i]) || d.A[i][i] < 0) return false;
    d.solve();
    if (!d.solved) return false;
    *this = d;
    return true;
  }
};

// One reference's estimate of the gyro's offset from magnetic north: heading = gyro yaw + `theta`.
// The offset moves as the gyro's yaw drifts: a calibrated MEMS gyro keeps a bias about the vertical of a
// tenth of a degree a second or more, which the attitude filter cannot see (gravity says nothing of it).
// Taken for a wander, as it was, it left the compass 2 to 5 degrees behind on every leg and let the GPS's
// offset, held through a straight leg, go 10 degrees a minute wrong while it claimed a degree or two. So
// each reference also finds that drift, `rate`, from its own readings.
struct Offset {
  static constexpr float rateSigma = .15f;  // Degrees a second: what is known of the drift before a reading.
  static constexpr float rateWander = 5e-7f;  // Degrees squared a second cubed: it changes as the gyro warms.
  static constexpr float rateLimit = .5f;     // Degrees a second: more is not a drift.
  float theta = NAN, P = 0;  // Degrees, degrees squared.
  float rate = 0;            // How fast theta moves, degrees a second.
  float Prate = rateSigma * rateSigma, Pcross = 0;  // Its variance; its covariance with theta.
  float nis = 1;             // Its innovations against their stated spread, averaged over about 20 s.
  uint32_t updatedAt = 0;    // Last taken.
  uint32_t rejectedSince = 0;
  bool valid() const { return isfinite(theta); }
  float sigma() const { return valid() ? sqrtf(P) : INFINITY; }
  void reset() { *this = Offset{}; }
  void predict(float q, float dt) {
    if (!valid()) return;
    theta = wrap360(theta + rate * dt);
    P += 2 * dt * Pcross + dt * dt * Prate + q;
    Pcross += dt * Prate;
    Prate += rateWander * dt;
  }
  // Set anew from outside (a restart, the first reading in the air): theta known that well, nothing of
  // how it goes with the drift, which is kept.
  void place(float value, float variance) {
    theta = wrap360(value);
    P = variance;
    Pcross = 0;
  }
  // Averages the normalised innovation, capped so one wild reading does not condemn a reference.
  void score(float value, float dt) {
    float k = 1 - expf(-dt / 20);
    nis += k * (fminf(value, 50) - nis);
  }
  // A measurement of the offset `z`, error `R` (degrees squared). False when it lies too far out to take.
  // `learnRate`: the drift may be learned from it too.
  bool update(float z, float R, uint32_t now, float dt, bool learnRate = true) {
    if (!valid()) {
      float r = rate, pr = Prate;  // A drift already found is the gyro's, not the estimate's.
      *this = Offset{};
      rate = r, Prate = pr;
      theta = wrap360(z);
      P = R;
      updatedAt = now ? now : 1;
      return true;
    }
    float nu = wrap180(z - theta), S = P + R, n = nu * nu / S;
    score(n, dt);
    if (n > 25) {  // Five sigma: not taken.
      if (!rejectedSince) rejectedSince = now ? now : 1;
      return false;
    }
    rejectedSince = 0;
    float K = P / S, Kr = learnRate ? Pcross / S : 0;
    theta = wrap360(theta + K * nu);
    rate = fmaxf(-rateLimit, fminf(rateLimit, rate + Kr * nu));
    Prate -= Kr * Pcross;
    Pcross -= K * Pcross;  // (1 - K) Pcross: from P's row before P changes.
    P = (1 - K) * P;
    updatedAt = now ? now : 1;
    return true;
  }
};

struct HeadingInputs {
  uint32_t now = 0;           // Milliseconds.
  float gyroYaw = NAN;        // The attitude filter's yaw, degrees, any zero; NAN without an attitude.
  float bank = 0, pitch = 0;  // Degrees.
  float compass = NAN;        // A magnetic heading measured now, degrees; NAN without a fresh one.
  float compassSigma = 10;    // Its error, 1 sigma, degrees.
  int8_t fieldFits = -1;      // The compass's field against the world's model: 1 fits, 0 does not, -1 unknown.
  float variation = NAN;      // Degrees, east positive.
  bool fix = false;           // A 3D fix of the receiver's own, not dead reckoning.
  uint32_t epoch = 0;         // Changes with every new solution.
  uint32_t fixAt = 0;         // When that solution arrived, milliseconds.
  float track = NAN, knots = NAN;  // True track, degrees; groundspeed.
  float trackSigma = 30, speedSigmaKt = 5;  // The receiver's own accuracy estimates, 1 sigma.
  bool interference = false;  // Jamming or spoofing reported by the receiver.
  bool airborne = false;
  // Not airborne, and known to be on the wheels: false while the air-ground state is still being told (a
  // start in the air), when the track is not yet the nose's.
  bool onGround = true;
  float tasKt = NAN;          // True airspeed, NAN without the pod.
  bool learn = true;          // The compass card may be learned: the panel's own sensors, not the simulator's.
};

struct HeadingFusion {
  enum Source : uint8_t { NoHeading, Relative, Estimate, Compass, Gps, Both };
  enum Verdict : uint8_t { Agree, Disagree, CompassOut, GpsOut };
  // Tuning.
  static constexpr float gyroDrift = .03f;          // Degrees squared a second: the yaw's own wander.
  static constexpr float gyroScale = .005f;         // Of each degree turned: the gyro's scale error.
  static constexpr float groundKnots = 5;            // Below this the track is not the nose's.
  static constexpr float groundTurnRate = 25;        // Degrees a second: faster, the tyres slip.
  static constexpr float airKnots = 40;              // True airspeed and groundspeed both, for the wind triangle.
  static constexpr float trackLatencyMs = 120;       // The receiver's track is this old when it arrives.
  static constexpr float slipDeg = 2.5f;             // The nose from the track on the wheels, 1 sigma.
  static constexpr float apartDeg = 10;              // The least disagreement worth telling.
  static constexpr uint32_t apartMs = 8000;          // Held this long.
  static constexpr float inconsistent = 6;           // Average normalised innovation: not following the gyro.
  static constexpr float consistent = 2.5f;          // ...and back.
  static constexpr uint32_t backMs = 30000;          // A reference left out comes back after this long behaving.
  static constexpr float estimateDeg = 15;           // Above this error the heading is only an estimate.
  // In the air the GPS's velocity is the heading and the wind together, and on a straight leg it cannot tell
  // one from the other: a wind that builds or veers moves the track exactly as a turn of the heading would.
  // Only a turn separates them. So the GPS corrects its offset in the air only within a turn or soon after
  // one: while the yaw is this far from its own average over the last half minute.
  static constexpr float turnSeenDeg = 10;
  static constexpr float turnSeenSeconds = 30;
  static constexpr uint32_t fieldOffMs = 2000;  // The compass's field off the model this long: left out.

  // Inputs kept between updates.
  uint32_t lastAt = 0, compassAt = 0, lastEpoch = 0;
  float lastYaw = NAN, lastVariation = NAN;
  // The yaw's recent history, for the GPS's latency: a sample every 20 ms or more, about 1.3 s.
  struct YawSample {
    uint32_t at;
    float yaw;  // Unwrapped.
  };
  static constexpr int historySize = 64;
  YawSample history[historySize] = {};
  int historyCount = 0, historyHead = 0;
  float unwrapped = NAN;
  float yawAverage = NAN;      // The unwrapped yaw over the last half minute: how far it is off is a turn.
  uint32_t fieldOffSince = 0;  // The compass's field off the model since.

  Offset compassRef, gpsRef;
  // In the air the GPS's offset is found with the wind and the true airspeed: north and east, knots. The
  // airspeed is the pod's when it is linked, else found too, from the turns (as a GPS circle finds it).
  static constexpr int airStates = 4;
  float windN = 0, windE = 0, airKt = NAN;
  float P[airStates][airStates] = {};  // theta (gps), windN, windE, airspeed; gpsRef.P mirrors P[0][0].
  bool windActive = false;
  uint32_t compassApartSince = 0;  // On the wheels, left out as apart from the track since.
  Deviation deviation;
  uint32_t solvedAt = 0;
  bool deviationChanged = false;  // A new solution worth storing.

  // What is shown.
  float degrees = NAN, sigma = INFINITY;
  Source source = NoHeading;
  Verdict verdict = Agree;
  float apart = NAN;  // The compass less the GPS, degrees, when both are known.
  uint32_t apartSince = 0, agreeSince = 0;
  bool compassOut = false, gpsOut = false;  // Left out until they behave.
  uint32_t compassGoodSince = 0, gpsGoodSince = 0;
  const char* compassWhy = nullptr;  // Why the compass is left out.
  const char* gpsWhy = nullptr;
  bool airborne = false;
  uint32_t groundSince = 0;  // On the wheels since; the track is the nose's only once that has held 3 s.
  float compassRaw = NAN, compassCorrected = NAN, gpsHeading = NAN;  // For the log and the Systems page.

  void reset() { *this = HeadingFusion{}; }
  // Other sensors, or the same somewhere else (the simulator started, stopped or moved): all but the card
  // starts again, and the card is kept, which is the installation's.
  void restart() {
    Deviation card = deviation;
    bool changed = deviationChanged;
    *this = HeadingFusion{};
    deviation = card;
    deviationChanged = changed;
  }
  // The compass calibrated again, or its calibration cleared: what was learned of it is of another compass.
  void compassChanged() {
    compassRef.reset();
    deviation.clear();
    deviationChanged = true;
    compassOut = false;
    compassWhy = nullptr;
    compassGoodSince = compassApartSince = apartSince = 0;
  }
  // The card's largest correction, degrees, over the headings it has learned: a compass that needs tens of
  // degrees is one to swing again or move.
  float deviationWorst() const {
    if (!deviation.solved) return 0;
    float worst = 0;
    for (int s = 0; s < 12; s++)
      if (deviation.sectors[s] >= 20) worst = fmaxf(worst, fabsf(deviation.at(s * 30 + 15.f)));
    return worst;
  }
  // The yaw at `at`, from the history: what the gyro said when the GPS measured.
  float yawAt(uint32_t at) const {
    if (!historyCount) return NAN;
    int newest = (historyHead + historySize - 1) % historySize;
    if (int32_t(at - history[newest].at) >= 0) return history[newest].yaw;
    for (int k = 1; k < historyCount; k++) {
      const YawSample& later = history[(historyHead + historySize - k) % historySize];
      const YawSample& earlier = history[(historyHead + historySize - k - 1) % historySize];
      if (int32_t(at - earlier.at) >= 0) {
        float span = float(later.at - earlier.at);
        float f = span > 0 ? float(at - earlier.at) / span : 1;
        return earlier.yaw + f * (later.yaw - earlier.yaw);
      }
    }
    return history[(historyHead + historySize - historyCount) % historySize].yaw;  // Older than kept.
  }
  void remember(uint32_t at, float yaw) {
    if (historyCount) {
      int newest = (historyHead + historySize - 1) % historySize;
      if (at - history[newest].at < 20) return;
    }
    history[historyHead] = {at, yaw};
    historyHead = (historyHead + 1) % historySize;
    if (historyCount < historySize) historyCount++;
  }
  // The gyro's offset lost, as when the attitude restarts with a new zero: what was known of the heading
  // is kept, each reference's offset re-based on it with its error opened up.

  void update(const HeadingInputs& in) {
    uint32_t now = in.now;
    float dt = lastAt ? fminf((now - lastAt) * .001f, 1.f) : 0;
    lastAt = now ? now : 1;
    if (!isfinite(in.gyroYaw)) {
      // No attitude: nothing carries the heading. What was known is held for when it comes back.
      if (isfinite(lastYaw)) {
        heldHeading = degrees;
        lastYaw = NAN;
        historyCount = 0;
        unwrapped = yawAverage = NAN;
      }
      degrees = NAN;
      source = NoHeading;
      return;
    }
    if (!isfinite(lastYaw) && isfinite(heldHeading)) {
      // Back: the gyro has a new zero. Re-based on the heading last shown, as an estimate only: the vehicle
      // may have turned meanwhile, so the first readings of each reference are taken whole.
      for (Offset* o : {&compassRef, &gpsRef})
        if (o->valid()) {
          o->place(heldHeading - in.gyroYaw, 90 * 90);
          o->rejectedSince = 0;
        }
      windActive = false;
      heldHeading = NAN;
    }
    float turned = isfinite(lastYaw) ? wrap180(in.gyroYaw - lastYaw) : 0;
    if (fabsf(turned) > fmaxf(20.f, 300 * dt)) {
      // Faster than anything turns: the yaw's zero moved (the mount set again, the attitude restarted on
      // its own). The heading is what it was; each offset moves by the step.
      for (Offset* o : {&compassRef, &gpsRef})
        if (o->valid()) o->theta = wrap360(o->theta - turned);
      historyCount = 0;
      unwrapped = yawAverage = NAN;
      windActive = false;
      turned = 0;
    }
    unwrapped = isfinite(unwrapped) ? unwrapped + turned : in.gyroYaw;
    yawAverage = isfinite(yawAverage)
                     ? yawAverage + (unwrapped - yawAverage) * (1 - expf(-dt / turnSeenSeconds))
                     : unwrapped;
    lastYaw = in.gyroYaw;
    remember(now, unwrapped);
    float rate = dt > 0 ? fabsf(turned) / dt : 0;
    float q = gyroDrift * dt + square(gyroScale * turned);
    compassRef.predict(q, dt);
    gpsRef.predict(q, dt);
    if (windActive) {
      P[0][0] = gpsRef.P;
      // The wind changes with height and place, and a shear in minutes: with it held near fixed, a shear
      // read as a turn of the heading until the next turn put it right.
      P[1][1] += .5f * dt;
      P[2][2] += .5f * dt;
      P[3][3] += 1 * dt;  // Power and pitch change the airspeed: a knot a second.
    }
    if (in.airborne || !in.onGround)
      groundSince = 0;
    else if (!groundSince)
      groundSince = now ? now : 1;
    if (in.airborne != airborne) {
      airborne = in.airborne;
      // Into the air the wind is unknown, the offset carried from the ground; onto it there is none.
      windActive = false;
      windN = windE = 0;
    }
    // The variation found again (a position at last, or a new one across the isogonals): the GPS gives the
    // true heading, so its offset from magnetic north moves the other way.
    if (isfinite(in.variation)) {
      if (isfinite(lastVariation) && gpsRef.valid()) gpsRef.theta = wrap360(gpsRef.theta - wrap180(in.variation - lastVariation));
      lastVariation = in.variation;
    }
    updateCompass(in, dt);
    updateGps(in, rate);
    learn(in, dt);
    judge(in);
    show(in);
  }

 private:
  float heldHeading = NAN;
  static float square(float x) { return x * x; }

  // The air filter's covariance after a measurement taken with gain K (H, `m` rows, each of variance `rr`),
  // in Joseph's form, right for any gain: so for one that leaves the offset alone off a turn. The offset's
  // covariance with its drift shrinks as the offset is corrected; the drift itself the air leaves as the
  // ground or the compass found it.
  void josephUpdate(const float (&K)[airStates][2], const float (&H)[2][airStates], int m, float rr) {
    constexpr int n = airStates;
    float A[n][n], AP[n][n] = {}, next[n][n] = {};
    for (int i = 0; i < n; i++)
      for (int j = 0; j < n; j++) {
        A[i][j] = i == j;
        for (int r = 0; r < m; r++) A[i][j] -= K[i][r] * H[r][j];
      }
    for (int i = 0; i < n; i++)
      for (int j = 0; j < n; j++)
        for (int l = 0; l < n; l++) AP[i][j] += A[i][l] * P[l][j];
    for (int i = 0; i < n; i++)
      for (int j = 0; j < n; j++) {
        for (int l = 0; l < n; l++) next[i][j] += AP[i][l] * A[j][l];
        for (int r = 0; r < m; r++) next[i][j] += rr * K[i][r] * K[j][r];
      }
    for (int i = 0; i < n; i++)
      for (int j = 0; j < n; j++) P[i][j] = .5f * (next[i][j] + next[j][i]);
    gpsRef.Pcross *= A[0][0];
    gpsRef.P = P[0][0];
  }

  void updateCompass(const HeadingInputs& in, float dt) {
    compassRaw = in.compass;
    compassCorrected = NAN;
    // A field off the model is not taken; it is left out (judge) only once it has stayed off for 2 s. The
    // field's own noise reaches a fifth of the horizontal part now and then: one such sample left the
    // compass out for good in the air, as it could not be shown to agree with a GPS that had gone wrong.
    if (in.fieldFits != 0)
      fieldOffSince = 0;
    else if (!fieldOffSince)
      fieldOffSince = in.now ? in.now : 1;
    if (!isfinite(in.compass) || in.fieldFits == 0) return;
    // Taken five times a second at most: its samples' errors run together, and at the sensor's rate the
    // filter would believe them far more than they deserve.
    if (compassAt && in.now - compassAt < 200) return;
    float step = compassAt ? fminf((in.now - compassAt) * .001f, 1.f) : .2f;
    compassAt = in.now ? in.now : 1;
    // Banked or pitched steeply the field's levelling is poor.
    if (fabsf(in.bank) > 30 || fabsf(in.pitch) > 30) return;
    float guess = isfinite(degrees) ? degrees : in.compass;
    float d = deviation.solved ? deviation.at(guess) : 0;
    compassCorrected = wrap360(in.compass - d);
    float R = square(in.compassSigma) + (deviation.solved ? square(fminf(deviation.sigmaAt(guess), 30.f)) : 0);
    if (!compassRef.update(compassCorrected - in.gyroYaw, R, in.now, step) && compassRef.rejectedSince &&
        in.now - compassRef.rejectedSince > 8000) {
      // Out of its gate this long: the estimate is wrong, not the readings (as at a power-up next to iron
      // since driven away from). Started again on the readings; its record stays poor until it behaves.
      float nis = compassRef.nis;
      compassRef.reset();
      compassRef.update(compassCorrected - in.gyroYaw, R, in.now, step);
      compassRef.nis = nis;
    }
    (void)dt;
  }

  bool gpsUsable(const HeadingInputs& in) const {
    return in.fix && !in.interference && isfinite(in.variation) && isfinite(in.track) && isfinite(in.knots);
  }

  void updateGps(const HeadingInputs& in, float rate) {
    bool fresh = in.epoch != lastEpoch;
    lastEpoch = in.epoch;
    if (!fresh) return;  // The last epoch's heading stands until the next.
    gpsHeading = NAN;
    if (!gpsUsable(in)) return;
    float yaw = yawAt(in.fixAt - uint32_t(trackLatencyMs));
    if (!isfinite(yaw)) return;
    float magneticTrack = wrap360(in.track - in.variation);
    if (!in.airborne) {
      // On the wheels: the nose along the track, forwards, unless sliding or slow. Only once on them for
      // 3 s: a moment's "ground" at flying speed (a bounce, a state still deciding) would take a crab for
      // the heading, with all the confidence of a wheel's.
      if (!groundSince || in.now - groundSince < 3000) return;
      if (in.knots < groundKnots || rate > groundTurnRate || in.trackSigma > 15) return;
      gpsHeading = magneticTrack;
      float R = square(fmaxf(in.trackSigma, 1.f)) + square(slipDeg) + square(rate * .05f);
      float zTheta = magneticTrack - yaw;
      // The drift only from a taxi or a drive: faster on the wheels is a take-off or a landing roll, where
      // the nose leaves the track as the wheels unload (a crab coming in over a few seconds), and that was
      // learned as a drift of a third of a degree a second, which held the heading 10 degrees off the compass
      // after every turn of the flight that followed.
      bool learnRate = in.knots < airKnots;
      if (!gpsRef.update(zTheta, R, in.now, .2f, learnRate) && gpsRef.rejectedSince &&
          in.now - gpsRef.rejectedSince > 8000) {
        // Out this long. Unless the compass still holds the old estimate (backing up a car, the track
        // turned round), the estimate was the wrong one.
        bool compassBacks = compassRef.valid() && compassRef.sigma() < 15 &&
                            fabsf(wrap180(compassRef.theta - gpsRef.theta)) < 30;
        if (!compassBacks) {
          float nis = gpsRef.nis;
          gpsRef.reset();
          gpsRef.update(zTheta, R, in.now, .2f, learnRate);
          gpsRef.nis = nis;
        }
      }
      P[0][0] = gpsRef.P;
      return;
    }
    // In the air: groundspeed = true airspeed along the heading + the wind. The offset, the wind and the
    // airspeed together, from the GPS's velocity; a turn tells them apart. The pod's airspeed, when linked,
    // is a measurement of the last.
    bool pod = in.tasKt >= airKnots;
    if (!(in.knots >= airKnots * .5f) || in.trackSigma > 15) return;
    constexpr float k = 0.017453293f;
    constexpr int n = airStates;
    if (!gpsRef.valid() || gpsRef.P > 40 * 40) {
      // Up without a heading from the ground (a restart in flight): the nose along the track, to within
      // the crab a wind could give, independent of the compass. And so again once the offset carried since
      // the last turn is known worse than that: from 60 degrees out (its error 140 by then), one turn's
      // readings, taken against a heading that far wrong, settled it 24 degrees out, claiming a degree.
      gpsRef.place(magneticTrack - yaw, 30 * 30);
      gpsRef.updatedAt = in.now ? in.now : 1;
      windActive = false;
    }
    float vn = in.knots * cosf(in.track * k), ve = in.knots * sinf(in.track * k);
    float r = in.speedSigmaKt + 1.5f;  // The receiver's, and slip and gusts.
    if (!windActive) {
      // The wind as this epoch has it, with the airspeed the pod's or the groundspeed: so the first
      // reading is no surprise, and a bad start cannot settle into a no-airspeed solution.
      windActive = true;
      airKt = pod ? in.tasKt : in.knots;
      float h = (yaw + gpsRef.theta + in.variation) * k, c = cosf(h), s = sinf(h);
      windN = vn - airKt * c;
      windE = ve - airKt * s;
      // Found from the offset and the airspeed, the wind is as wrong as they are, and its errors go with
      // theirs. Taken as unrelated, the first reading of a straight leg told the offset to 12 degrees
      // from 30.
      float p0 = gpsRef.P, pa = pod ? 5 * 5 : 30 * 30, a = airKt * k;
      for (auto& row : P)
        for (float& v : row) v = 0;
      P[0][0] = p0;
      P[3][3] = pa;
      P[0][1] = P[1][0] = a * s * p0;
      P[0][2] = P[2][0] = -a * c * p0;
      P[3][1] = P[1][3] = -c * pa;
      P[3][2] = P[2][3] = -s * pa;
      P[1][1] = a * a * s * s * p0 + c * c * pa + r * r;
      P[2][2] = a * a * c * c * p0 + s * s * pa + r * r;
      P[1][2] = P[2][1] = -a * a * s * c * p0 + s * c * pa;
      return;
    }
    // Only a turn tells the heading from the wind. Out of one the offset is left as it is, its error growing
    // with the gyro's, and the wind and the airspeed take what the GPS says: a wind building across a
    // straight leg turned the heading shown 15 degrees in a few seconds and 34 in five minutes, and claimed
    // 3 degrees for it, as the filter's own linearisation found the offset where nothing measured it.
    bool turning = fabsf(unwrapped - yawAverage) >= turnSeenDeg;
    float K[n][2] = {}, H[2][n] = {};
    if (pod) {  // The airspeed: H = [0 0 0 1].
      float rp = .03f * in.tasKt + 2, S = P[3][3] + rp * rp, y = in.tasKt - airKt;
      H[0][3] = 1;
      for (int i = turning ? 0 : 1; i < n; i++) K[i][0] = P[i][3] / S;
      gpsRef.theta = wrap360(gpsRef.theta + K[0][0] * y);
      windN += K[1][0] * y;
      windE += K[2][0] * y;
      airKt += K[3][0] * y;
      josephUpdate(K, H, 1, rp * rp);
      H[0][3] = 0;
    }
    float heading = (yaw + gpsRef.theta + in.variation) * k;  // True.
    float pn = airKt * cosf(heading) + windN, pe = airKt * sinf(heading) + windE;
    float y[2] = {vn - pn, ve - pe};
    H[0][0] = -airKt * sinf(heading) * k, H[0][1] = 1, H[0][2] = 0, H[0][3] = cosf(heading);
    H[1][0] = airKt * cosf(heading) * k, H[1][1] = 0, H[1][2] = 1, H[1][3] = sinf(heading);
    float PHt[n][2] = {};
    for (int i = 0; i < n; i++)
      for (int j = 0; j < 2; j++)
        for (int m = 0; m < n; m++) PHt[i][j] += P[i][m] * H[j][m];
    float S[2][2];
    for (int i = 0; i < 2; i++)
      for (int j = 0; j < 2; j++) {
        S[i][j] = (i == j ? r * r : 0);
        for (int m = 0; m < n; m++) S[i][j] += H[i][m] * PHt[m][j];
      }
    float det = S[0][0] * S[1][1] - S[0][1] * S[1][0];
    if (!(det > 1e-9f)) return;
    float Si[2][2] = {{S[1][1] / det, -S[0][1] / det}, {-S[1][0] / det, S[0][0] / det}};
    float nis = y[0] * (Si[0][0] * y[0] + Si[0][1] * y[1]) + y[1] * (Si[1][0] * y[0] + Si[1][1] * y[1]);
    gpsRef.score(nis * .5f, .2f);  // Two components: halved, to read as one.
    if (nis > 2 * 25) {
      // Out this long: the wind or the airspeed found is wrong (taken at a moment the gyro and the GPS
      // did not line up), not the offset, which the ground or the compass gave. Found again.
      if (!gpsRef.rejectedSince) gpsRef.rejectedSince = in.now ? in.now : 1;
      if (in.now - gpsRef.rejectedSince > 10000) {
        windActive = false;
        gpsRef.rejectedSince = 0;
      }
      return;
    }
    gpsRef.rejectedSince = 0;
    for (int i = 0; i < n; i++)
      for (int j = 0; j < 2; j++) {
        K[i][j] = 0;
        if (i == 0 && !turning) continue;
        for (int m = 0; m < 2; m++) K[i][j] += PHt[i][m] * Si[m][j];
      }
    float dx[n] = {};
    for (int i = 0; i < n; i++) dx[i] = K[i][0] * y[0] + K[i][1] * y[1];
    gpsRef.theta = wrap360(gpsRef.theta + dx[0]);
    windN += dx[1];
    windE += dx[2];
    airKt += dx[3];
    if (airKt < airKnots * .75f || hypotf(windN, windE) > 100) {
      // Not flight: the airspeed gone to nothing and the wind become the groundspeed explains any heading
      // at all. Found again from the next epoch.
      windActive = false;
      return;
    }
    josephUpdate(K, H, 2, r * r);
    if (turning) gpsRef.updatedAt = in.now ? in.now : 1;
    gpsHeading = wrap360(yaw + gpsRef.theta);
  }

  // The compass's card, from the GPS's heading while that is sure and the compass's field fits, and while
  // the GPS knows the gyro's drift (found on the wheels): the air does not find it, and a GPS heading carried
  // from a turn on a drift not known taught the card the drift, 4 degrees of it, as deviation.
  static constexpr float learnRateSigma = .02f;  // Degrees a second.
  void learn(const HeadingInputs& in, float dt) {
    if (!in.learn || !isfinite(compassRaw) || !gpsRef.valid() || gpsRef.sigma() > 4 || gpsOut ||
        gpsRef.nis > consistent || gpsRef.Prate > square(learnRateSigma) || in.fieldFits == 0 ||
        !gpsUsable(in) || !isfinite(degrees) || in.now - gpsRef.updatedAt > 2000)
      return;
    if (fabsf(in.bank) > 10 || fabsf(in.pitch) > 15) return;
    float heading = wrap360(in.gyroYaw + gpsRef.theta);
    float residual = wrap180(compassRaw - heading);
    // A field the moment bends (a truck alongside, a bridge, a magnet set down in the cockpit) is not the
    // installation's: far from the card where the card is sure, it is left out, and the compass with it
    // (judge). Where the card is not yet sure, everything is learning.
    if (deviation.solved) {
      float spread = sqrtf(square(Deviation::sampleSigma) + square(deviation.sigmaAt(heading)));
      if (fabsf(wrap180(residual - deviation.at(heading))) > 3 * spread + 5) return;
    }
    deviation.add(heading, residual, dt);
    if (!solvedAt || in.now - solvedAt >= 1000) {
      float before = deviation.solved ? deviation.at(heading) : 0;
      deviation.solve();
      solvedAt = in.now ? in.now : 1;
      if (fabsf(deviation.at(heading) - before) > .5f) deviationChanged = true;
    }
  }

  void judge(const HeadingInputs& in) {
    uint32_t now = in.now;
    bool compassKnown = compassRef.valid() && now - compassRef.updatedAt < 10000;
    bool gpsKnown = gpsRef.valid() && gpsRef.sigma() < estimateDeg && now - gpsRef.updatedAt < 60000;
    apart = compassKnown && gpsKnown ? wrap180(compassRef.theta - gpsRef.theta) : NAN;
    // Each on its own record: readings that do not follow the gyro, a field off the model, interference.
    bool fieldOff = fieldOffSince && now - fieldOffSince >= fieldOffMs;
    // A field off the model is the compass's fault for as long as it lasts, its readings not taken meanwhile.
    const char* compassFault = fieldOff && compassRef.valid()  ? "field off the model"
                               : !compassKnown                 ? nullptr
                               : compassRef.nis > inconsistent ? "off the gyro's turns"
                                                               : nullptr;
    const char* gpsFault = in.interference                   ? "interference reported"
                           : gpsKnown && gpsRef.nis > inconsistent ? "track off the gyro's turns"
                                                                   : nullptr;
    // The two apart, beyond what their errors allow, for 8 s.
    float allowed = isfinite(apart) ? fmaxf(apartDeg, 3 * sqrtf(compassRef.P + gpsRef.P)) : INFINITY;
    bool far = isfinite(apart) && fabsf(apart) > allowed;
    if (far) {
      agreeSince = 0;
      if (!apartSince) apartSince = now ? now : 1;
    } else {
      apartSince = 0;
      if (!agreeSince && isfinite(apart)) agreeSince = now ? now : 1;
    }
    bool disagree = apartSince && now - apartSince >= apartMs;
    // Leave one out: the one at fault; when both or neither are, on the wheels the track (the nose follows
    // it unless the GPS is at fault), in the air no one.
    if (compassFault && !gpsFault) leaveOut(compassOut, compassWhy, compassFault, compassGoodSince);
    if (gpsFault && !compassFault) leaveOut(gpsOut, gpsWhy, gpsFault, gpsGoodSince);
    if (disagree && !compassOut && !gpsOut) {
      if (!in.airborne && !gpsFault && gpsRef.nis <= consistent)
        leaveOut(compassOut, compassWhy, "apart from the GPS track", compassGoodSince);
    }
    // On the wheels, apart from a consistent track for two minutes while its own readings are steady: the
    // installation has changed (the unit moved, something steel put by it), and the card learned is not
    // its card. Learned again from the start.
    bool relearn = !in.airborne && compassOut && far && !compassFault && !gpsFault && gpsRef.nis <= consistent &&
                   deviation.solved;
    if (!relearn)
      compassApartSince = 0;
    else if (!compassApartSince)
      compassApartSince = now ? now : 1;
    else if (now - compassApartSince >= 120000) {
      deviation.clear();
      deviationChanged = true;
      compassApartSince = 0;
    }
    // Back once it has behaved for 30 s and agrees.
    comeBack(compassOut, compassWhy, compassFault, compassGoodSince, compassRef, now);
    comeBack(gpsOut, gpsWhy, gpsFault, gpsGoodSince, gpsRef, now);
    verdict = compassOut ? CompassOut : gpsOut ? GpsOut : disagree ? Disagree : Agree;
  }
  static void leaveOut(bool& out, const char*& why, const char* reason, uint32_t& goodSince) {
    if (!out) why = reason;
    out = true;
    goodSince = 0;
  }
  void comeBack(bool& out, const char*& why, const char* fault, uint32_t& goodSince, const Offset& ref, uint32_t now) {
    if (!out) return;
    bool behaving = !fault && ref.valid() && ref.nis <= consistent && (!isfinite(apart) || fabsf(apart) <= apartDeg);
    if (!behaving) {
      goodSince = 0;
      return;
    }
    if (!goodSince) goodSince = now ? now : 1;
    if (now - goodSince >= backMs) {
      out = false;
      why = nullptr;
      goodSince = 0;
    }
  }

  void show(const HeadingInputs& in) {
    // A reference that has not measured for a minute is carried by the gyro alone: still known, as an
    // estimate, but not shown as the heading's source.
    bool compassOk = compassRef.valid() && !compassOut && in.now - compassRef.updatedAt < 60000;
    bool gpsOk = gpsRef.valid() && !gpsOut && in.now - gpsRef.updatedAt < 60000;
    float c = compassOk ? compassRef.sigma() : INFINITY, g = gpsOk ? gpsRef.sigma() : INFINITY;
    float theta = NAN;
    if (verdict == Disagree) {
      // Unresolved: the compass, as a standby compass would be read.
      theta = compassRef.theta;
      sigma = c;
      source = Compass;
    } else if (isfinite(c) && isfinite(g) && c < estimateDeg && g < estimateDeg) {
      float w = compassRef.P / (compassRef.P + gpsRef.P);  // The GPS's share.
      theta = wrap360(compassRef.theta + w * wrap180(gpsRef.theta - compassRef.theta));
      sigma = sqrtf(compassRef.P * gpsRef.P / (compassRef.P + gpsRef.P));
      source = Both;
    } else if (g <= c && isfinite(g)) {
      theta = gpsRef.theta;
      sigma = g;
      source = Gps;
    } else if (isfinite(c)) {
      theta = compassRef.theta;
      sigma = c;
      source = Compass;
    } else {
      // Nothing absolute left that may be used: what is known, however poorly, as an estimate, else yaw.
      const Offset* o = compassRef.valid() && (!gpsRef.valid() || compassRef.P <= gpsRef.P) ? &compassRef : &gpsRef;
      if (o->valid()) {
        theta = o->theta;
        sigma = o->sigma();
        source = Estimate;
      } else {
        degrees = wrap360(in.gyroYaw);
        sigma = INFINITY;
        source = Relative;
        return;
      }
    }
    if (sigma > estimateDeg) source = Estimate;
    degrees = wrap360(in.gyroYaw + theta);
  }

 public:
  // The tag in the heading box: nothing for a heading the compass or both give, GPS when it is the GPS's
  // alone (the compass absent or left out), EST and REL as before.
  const char* tag() const {
    switch (source) {
      case Gps: return "GPS";
      case Estimate: return "EST";
      case Relative: return "REL";
      default: return nullptr;
    }
  }
  // The chip on the outside view: what the pilot should know of the heading, or nothing.
  const char* chip() const {
    switch (verdict) {
      case Disagree: return "HDG DISAGREE";
      case CompassOut: return compassRef.valid() ? "HDG GPS" : nullptr;
      // Only while there is a compass to be the heading's: with none (a field off the model, as in a car), the
      // heading is the gyro's from where the track left it, and its box says EST.
      case GpsOut: return compassRef.valid() && !compassOut ? "HDG COMPASS" : nullptr;
      default: return nullptr;
    }
  }
  // A line for the notice bar and the Systems page: what is wrong and what to do.
  const char* explain(char* out, int size) const {
    switch (verdict) {
      case Disagree:
        snprintf(out, size, "Compass %.0f\xC2\xB0 from GPS track \xC2\xB7 cross-check the standby compass", fabsf(apart));
        break;
      case CompassOut:
        if (isfinite(apart) && fabsf(apart) >= 5)
          snprintf(out, size, "Compass %s, %.0f\xC2\xB0 off \xC2\xB7 heading from GPS track", compassWhy ? compassWhy : "left out",
                   fabsf(apart));
        else
          snprintf(out, size, "Compass %s \xC2\xB7 heading from GPS track", compassWhy ? compassWhy : "left out");
        break;
      case GpsOut:
        if (compassRef.valid() && !compassOut)
          snprintf(out, size, "GPS %s \xC2\xB7 heading from the compass", gpsWhy ? gpsWhy : "left out");
        else
          snprintf(out, size, "GPS %s, no compass in use \xC2\xB7 heading carried by the gyro", gpsWhy ? gpsWhy : "left out");
        break;
      default:
        if (source == Estimate)
          snprintf(out, size, "No compass or GPS track to correct it \xC2\xB7 heading carried by the gyro");
        else
          out[0] = 0;
    }
    return out;
  }
};

}  // namespace compass
