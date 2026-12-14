#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

// The compass as a certified attitude and heading reference does it: calibrated once where it is installed,
// trusted from every power-up after, the gyro carrying the heading and the field correcting it slowly.
//
// The BNO085 calibrates its magnetometer by itself, and at every power-up rates that calibration unreliable
// until it has been turned about all three axes: an aircraft or a car is only ever turned about one, and the
// compass read EST or REL for nearly all of a 50 minute drive (10 December 2026). Garmin's magnetometers are
// swung once at installation instead. So here: the installer turns the installed unit slowly through a full
// circle on the ground (a taxi round, or the car driven round a car park), and the fit of what the
// magnetometer saw (Swing) is kept for good (Install). After that, from power-up, HeadingFilter has the
// heading: the gyro's yaw carries it, and the installed field's bearing pulls it towards itself over tens of
// seconds, faster in the first seconds after power-up, and not at all while the field is off the World
// Magnetic Model's.
//
// Free of any one sensor. The cabin BNO085's uncalibrated field goes through it today; the next sensor pod's
// own magnetometer is to be its primary, with the cabin's as the backup.
//
// Axes: a sensor frame of +X forward, +Y left, +Z up (SH-2); field in uT; `up` the world's up in the sensor's
// frame, a unit vector; bearings and yaw in degrees, clockwise.
namespace compass {

// The sensor's frame turned level about its own heading: x its +X along the ground, z up, y left. A field
// sample there turns only as the heading does.
struct Level {
  float x[3], y[3], z[3];  // Each axis in sensor coordinates.
  bool ok = false;
  static Level from(const float up[3]) {
    Level l;
    float n = sqrtf(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    if (!(n > .5f)) return l;
    for (int i = 0; i < 3; i++) l.z[i] = up[i] / n;
    // +X less its share along up.
    float d = l.z[0];
    float fx[3] = {1 - d * l.z[0], -d * l.z[1], -d * l.z[2]};
    float m = sqrtf(fx[0] * fx[0] + fx[1] * fx[1] + fx[2] * fx[2]);
    if (!(m > .3f)) return l;  // Standing on its nose: no heading in its own x.
    for (int i = 0; i < 3; i++) l.x[i] = fx[i] / m;
    l.y[0] = l.z[1] * l.x[2] - l.z[2] * l.x[1];
    l.y[1] = l.z[2] * l.x[0] - l.z[0] * l.x[2];
    l.y[2] = l.z[0] * l.x[1] - l.z[1] * l.x[0];
    l.ok = true;
    return l;
  }
  void toLevel(const float s[3], float out[3]) const {
    out[0] = x[0] * s[0] + x[1] * s[1] + x[2] * s[2];
    out[1] = y[0] * s[0] + y[1] * s[1] + y[2] * s[2];
    out[2] = z[0] * s[0] + z[1] * s[1] + z[2] * s[2];
  }
  void toSensor(const float l[3], float out[3]) const {
    for (int i = 0; i < 3; i++) out[i] = x[i] * l[0] + y[i] * l[1] + z[i] * l[2];
  }
};

// The installation calibration, as kept (Preferences "compass"): corrected = matrix * (raw - offset), in the
// sensor's frame.
struct Install {
  static constexpr uint32_t mark = 0x31504d43;  // "CMP1"
  uint32_t magic = 0;
  float offset[3]{};     // Hard iron: the field the installation adds, uT.
  float matrix[9]{};     // Soft iron, row by row: an ellipse back to a circle, the world's size.
  float residualUt = 0;  // The corrected horizontal field's RMS distance from its circle.
  float errorDeg = 0;    // The corrected bearing's RMS disagreement with the gyro's turn through the swing.
  float horizontalUt = 0, downUt = 0;  // The world's field where it was swung, for when there is no position.
  bool valid() const {
    if (magic != mark) return false;
    for (float v : offset)
      if (!isfinite(v)) return false;
    for (float v : matrix)
      if (!isfinite(v)) return false;
    return horizontalUt > 1 && isfinite(downUt) && isfinite(errorDeg);
  }
  void apply(const float raw[3], float out[3]) const {
    float d[3] = {raw[0] - offset[0], raw[1] - offset[1], raw[2] - offset[2]};
    for (int i = 0; i < 3; i++) out[i] = matrix[3 * i] * d[0] + matrix[3 * i + 1] * d[1] + matrix[3 * i + 2] * d[2];
  }
  float offsetUt() const { return sqrtf(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]); }
};

// Solve a small system in place by Gaussian elimination with partial pivoting. False when singular.
template <int N>
inline bool solve(double a[N][N], double b[N]) {
  for (int c = 0; c < N; c++) {
    int p = c;
    for (int r = c + 1; r < N; r++)
      if (fabs(a[r][c]) > fabs(a[p][c])) p = r;
    if (!(fabs(a[p][c]) > 1e-12)) return false;
    if (p != c) {
      for (int k = 0; k < N; k++) {
        double t = a[c][k];
        a[c][k] = a[p][k];
        a[p][k] = t;
      }
      double t = b[c];
      b[c] = b[p];
      b[p] = t;
    }
    for (int r = c + 1; r < N; r++) {
      double f = a[r][c] / a[c][c];
      for (int k = c; k < N; k++) a[r][k] -= f * a[c][k];
      b[r] -= f * b[c];
    }
  }
  for (int c = N - 1; c >= 0; c--) {
    for (int k = c + 1; k < N; k++) b[c] -= a[c][k] * b[k];
    b[c] /= a[c][c];
  }
  return true;
}

// The swing: the uncalibrated field as the installed unit is turned through a full circle. Kept in 36
// ten-degree slices of the gyro's yaw, a few samples each, so a slow part of the turn does not outweigh the
// rest.
struct Swing {
  static constexpr int slices = 36, perSlice = 6;
  static constexpr int sliceDeg = 360 / slices;
  static constexpr int neededSlices = 33;      // 330 degrees of the circle, each slice with...
  static constexpr int neededPerSlice = 2;     // ...at least this many samples.
  static constexpr float maxTiltSpreadDeg = 8;  // The unit's tilt through the swing: it must stay level-ish.
  static constexpr float maxErrorDeg = 4;       // The fit's bearing against the gyro's turn, RMS.
  static constexpr float maxAxisRatio = 1.6f;   // An ellipse longer than this is a field that moved, not iron.
  static constexpr float maxOffsetUt = 400;     // More than this saturates the sensor's range in a turn.
  enum Result : uint8_t { Fitted, TooLittleTurn, NoModel, Tilted, Unfit, Inconsistent, Collecting };
  static const char* name(Result r) {
    switch (r) {
      case Fitted: return "fitted";
      case TooLittleTurn: return "not turned through a full circle";
      case NoModel: return "no position for the world's field";
      case Tilted: return "tilted too much through the turn";
      case Unfit: return "the field drew no circle";
      case Inconsistent: return "the field's turn disagreed with the gyro's";
      default: return "collecting";
    }
  }
  struct Sample {
    float field[3];  // Levelled.
    float yaw;
  };
  bool active = false;
  Sample sample[slices][perSlice];
  uint8_t count[slices]{}, next[slices]{};
  double upSum[3]{};
  uint32_t taken = 0;
  float modelHorizontalUt = NAN, modelDownUt = NAN;

  // Each count, sum and model back to none, in place. Never `*this = Swing{}`: that builds the whole swing, its
  // 3.5 KB of samples, on the caller's stack first. Inlined into act() it made act's frame 3.9 KB, and Start
  // simulator, which calls act() from act(), ran the loop task's 8 KB stack out (12 December 2026). The samples
  // need no clearing: a slice's count says how many of them are its own.
  void start() {
    memset(count, 0, sizeof(count));
    memset(next, 0, sizeof(next));
    upSum[0] = upSum[1] = upSum[2] = 0;
    taken = 0;
    modelHorizontalUt = modelDownUt = NAN;
    active = true;
  }
  void stop() { active = false; }
  // `raw`: the uncalibrated field, sensor frame. `up`: the world's up in the sensor's frame. `yaw`: the gyro's
  // heading of the nose, any zero. The world's field here, NAN without a position.
  void add(const float raw[3], const float up[3], float yaw, float modelHorizontalUt, float modelDownUt) {
    if (!active || !isfinite(raw[0]) || !isfinite(raw[1]) || !isfinite(raw[2]) || !isfinite(yaw)) return;
    Level l = Level::from(up);
    if (!l.ok) return;
    if (modelHorizontalUt > 1 && isfinite(modelDownUt)) {
      this->modelHorizontalUt = modelHorizontalUt;
      this->modelDownUt = modelDownUt;
    }
    int s = int(floorf(fmodf(fmodf(yaw, 360) + 360, 360) / sliceDeg)) % slices;
    Sample& x = sample[s][next[s]];
    l.toLevel(raw, x.field);
    x.yaw = yaw;
    next[s] = (next[s] + 1) % perSlice;
    if (count[s] < perSlice) count[s]++;
    for (int i = 0; i < 3; i++) upSum[i] += l.z[i];
    taken++;
  }
  int sliceCount() const {
    int n = 0;
    for (int s = 0; s < slices; s++) n += count[s] >= neededPerSlice;
    return n;
  }
  int coveredDeg() const { return sliceCount() * sliceDeg; }
  bool enough() const { return sliceCount() >= neededSlices; }
  bool complete() const { return sliceCount() == slices; }
  float tiltSpreadDeg() const {
    double n = sqrt(upSum[0] * upSum[0] + upSum[1] * upSum[1] + upSum[2] * upSum[2]);
    if (!taken) return 0;
    double r = n / taken;
    return float(acos(r > 1 ? 1 : r) * 57.29577951308232);
  }

  // The fit: a circle-made ellipse in the level plane (hard and soft iron there), scaled to the world's
  // horizontal field; the vertical offset from the world's vertical field, the one turn about one axis being
  // unable to show it any other way. Then back into the sensor's frame at the swing's mean tilt.
  Result fit(Install& out) const {
    if (!enough()) return TooLittleTurn;
    if (!(modelHorizontalUt > 1) || !isfinite(modelDownUt)) return NoModel;
    if (tiltSpreadDeg() > maxTiltSpreadDeg) return Tilted;
    // Centred and scaled, for the conditioning of the normal equations.
    double mx = 0, my = 0, mz = 0;
    int n = 0;
    for (int s = 0; s < slices; s++)
      for (int k = 0; k < count[s]; k++) {
        mx += sample[s][k].field[0];
        my += sample[s][k].field[1];
        mz += sample[s][k].field[2];
        n++;
      }
    mx /= n, my /= n, mz /= n;
    double scale = 0;
    for (int s = 0; s < slices; s++)
      for (int k = 0; k < count[s]; k++) {
        double u = sample[s][k].field[0] - mx, v = sample[s][k].field[1] - my;
        scale += u * u + v * v;
      }
    scale = sqrt(scale / n);
    if (!(scale > .5)) return Unfit;
    // a u^2 + b uv + c v^2 + d u + e v = 1, least squares.
    double ata[5][5]{}, atb[5]{};
    for (int s = 0; s < slices; s++)
      for (int k = 0; k < count[s]; k++) {
        double u = (sample[s][k].field[0] - mx) / scale, v = (sample[s][k].field[1] - my) / scale;
        double row[5] = {u * u, u * v, v * v, u, v};
        for (int i = 0; i < 5; i++) {
          atb[i] += row[i];
          for (int j = 0; j < 5; j++) ata[i][j] += row[i] * row[j];
        }
      }
    if (!solve<5>(ata, atb)) return Unfit;
    double a = atb[0], b = atb[1] * .5, c = atb[2], d = atb[3], e = atb[4];
    double det = a * c - b * b;
    if (!(a > 0 && det > 0)) return Unfit;  // Not an ellipse.
    // Its centre: M u0 = -g/2.
    double u0 = (-.5 * d * c + .5 * e * b) / det, v0 = (-.5 * e * a + .5 * d * b) / det;
    double kk = 1 + a * u0 * u0 + 2 * b * u0 * v0 + c * v0 * v0;
    if (!(kk > 0)) return Unfit;
    // (p - p0)^T Q (p - p0) = 1 in uT.
    double q11 = a / (kk * scale * scale), q12 = b / (kk * scale * scale), q22 = c / (kk * scale * scale);
    double px = mx + scale * u0, py = my + scale * v0;
    double tr = q11 + q22, dq = q11 * q22 - q12 * q12, root = sqrt(dq);
    double l1 = .5 * (tr + sqrt(fmax(0., tr * tr - 4 * dq))), l2 = dq / l1;
    if (!(l2 > 0) || sqrt(l1 / l2) > maxAxisRatio) return Unfit;
    // The symmetric square root of Q, times the world's horizontal field: the ellipse to its circle.
    double t = sqrt(tr + 2 * root), H = modelHorizontalUt;
    double w11 = H * (q11 + root) / t, w12 = H * q12 / t, w22 = H * (q22 + root) / t;
    double kz = H * sqrt(root);  // The vertical's gain: the horizontal's mean.
    // Corrected up = kz (z - bz) = -down.
    double bz = mz + modelDownUt / kz;
    // How well it fits: the corrected field's size against the circle, and its bearing against the gyro's turn.
    double radial = 0, sinSum = 0, cosSum = 0;
    for (int s = 0; s < slices; s++)
      for (int k = 0; k < count[s]; k++) {
        const Sample& x = sample[s][k];
        double dx = x.field[0] - px, dy = x.field[1] - py;
        double cx = w11 * dx + w12 * dy, cy = w12 * dx + w22 * dy;
        double r = hypot(cx, cy) - H;
        radial += r * r;
        // North seen at an angle that turns with the heading: theta - yaw holds still.
        double off = atan2(cy, cx) - x.yaw * .017453292519943295;
        sinSum += sin(off), cosSum += cos(off);
      }
    double mean = atan2(sinSum, cosSum), spread = 0;
    for (int s = 0; s < slices; s++)
      for (int k = 0; k < count[s]; k++) {
        const Sample& x = sample[s][k];
        double dx = x.field[0] - px, dy = x.field[1] - py;
        double cx = w11 * dx + w12 * dy, cy = w12 * dx + w22 * dy;
        double off = remainder(atan2(cy, cx) - x.yaw * .017453292519943295 - mean, 2 * M_PI);
        spread += off * off;
      }
    Install fitted;
    fitted.residualUt = float(sqrt(radial / n));
    fitted.errorDeg = float(sqrt(spread / n) * 57.29577951308232);
    fitted.horizontalUt = modelHorizontalUt;
    fitted.downUt = modelDownUt;
    if (fitted.errorDeg > maxErrorDeg) {
      out = fitted;
      out.magic = 0;
      return Inconsistent;
    }
    // Back to the sensor's frame at the mean tilt: offset = R^T b, matrix = R^T A R.
    float up[3] = {float(upSum[0]), float(upSum[1]), float(upSum[2])};
    Level l = Level::from(up);
    if (!l.ok) return Tilted;
    float bl[3] = {float(px), float(py), float(bz)};
    l.toSensor(bl, fitted.offset);
    double A[3][3] = {{w11, w12, 0}, {w12, w22, 0}, {0, 0, kz}};
    const float* R[3] = {l.x, l.y, l.z};  // R's rows: the level axes in sensor coordinates.
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++) {
        double m = 0;
        for (int p = 0; p < 3; p++)
          for (int q = 0; q < 3; q++) m += R[p][i] * A[p][q] * R[q][j];
        fitted.matrix[3 * i + j] = float(m);
      }
    if (fitted.offsetUt() > maxOffsetUt) return Unfit;
    fitted.magic = Install::mark;
    out = fitted;
    return Fitted;
  }
};

// The heading: carried by the gyro, pulled towards the installed field's bearing. Magnetic once it has had
// a few seconds of field in the world's model; it coasts on the gyro through a field that leaves the model
// (a car alongside, a magnet, a heater turned on), and after three minutes of coasting it is an estimate.
struct HeadingFilter {
  static constexpr float settleTau = 1.5f;      // s: from power-up, to find the heading.
  static constexpr float trackTau = 30;         // s: then, against the gyro's drift.
  static constexpr uint32_t settleMs = 5000;    // Field in the model this long: settled.
  static constexpr uint32_t coastMs = 180000;   // No field in the model this long: an estimate.
  static constexpr float tolerance = .08f;      // Of the model's horizontal and vertical parts (FieldCheck's).
  static constexpr float maxTiltDeg = 30;       // Banked or pitched beyond this, the field is not taken.
  static constexpr float wanderDeg = 20;        // The field this far off the heading for...
  static constexpr uint32_t wanderMs = 10000;   // ...this long, settled: settle again.
  float degrees = NAN;
  float horizontalRatio = NAN, verticalRatio = NAN;
  bool fits = false, magnetic = false;
  uint32_t settledFor = 0, lastAt = 0, fieldAt = 0, wanderSince = 0;
  float lastYaw = NAN;

  void reset() { *this = HeadingFilter{}; }
  bool settled() const { return settledFor >= settleMs; }
  // `bearing`: the installed field's bearing of the nose, NAN without one. `horizontalUt`, `downUt`: the
  // installed field, levelled. The world's field here, or where it was swung. `yaw`: the gyro's heading of
  // the nose, any zero, NAN without an attitude.
  void update(float bearing, float horizontalUt, float downUt, float modelHorizontalUt, float modelDownUt, float yaw,
              float bankDeg, float pitchDeg, uint32_t now) {
    uint32_t dt = lastAt ? now - lastAt : 0;
    lastAt = now ? now : 1;
    if (dt > 200) dt = 200;
    // The gyro carries it. An attitude lost and found has a new zero: what was known of the heading is kept,
    // but it must settle again.
    if (isfinite(yaw) && isfinite(lastYaw) && isfinite(degrees))
      degrees = fmodf(degrees + remainderf(yaw - lastYaw, 360) + 720, 360);
    else if (!isfinite(yaw) || !isfinite(lastYaw))
      settledFor = 0;
    lastYaw = yaw;
    bool known = isfinite(horizontalUt) && isfinite(downUt) && modelHorizontalUt > 1 && fabsf(modelDownUt) > 1;
    horizontalRatio = known ? horizontalUt / modelHorizontalUt : NAN;
    verticalRatio = known ? downUt / modelDownUt : NAN;
    fits = known && fabsf(horizontalRatio - 1) <= tolerance && fabsf(verticalRatio - 1) <= tolerance;
    bool take = fits && isfinite(bearing) && isfinite(yaw) && fabsf(bankDeg) <= maxTiltDeg && fabsf(pitchDeg) <= maxTiltDeg;
    if (take) {
      if (!isfinite(degrees)) {
        degrees = fmodf(bearing + 360, 360);
        settledFor = 0;
      } else {
        float error = remainderf(bearing - degrees, 360);
        if (settled() && fabsf(error) > wanderDeg) {
          if (!wanderSince) wanderSince = now ? now : 1;
          if (now - wanderSince >= wanderMs) settledFor = wanderSince = 0;
        } else
          wanderSince = 0;
        float tau = settled() ? trackTau : settleTau;
        degrees = fmodf(degrees + (1 - expf(-float(dt) * .001f / tau)) * error + 720, 360);
      }
      if (settledFor < settleMs) settledFor += dt;
      fieldAt = now ? now : 1;
    }
    magnetic = isfinite(degrees) && settled() && fieldAt && now - fieldAt < coastMs;
  }
};

}  // namespace compass
