// The installation compass calibration and the heading filter (firmware/panel/CompassCal.h), on the desktop:
// a unit swung through a circle with known hard and soft iron, the fit that finds them, and the heading the
// filter makes of the corrected field and the gyro.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include "../firmware/panel/CompassCal.h"

using namespace compass;

namespace {
constexpr float deg = 0.017453292f;
uint32_t seed = 12345;
float uniform() {
  seed = seed * 1664525u + 1013904223u;
  return (seed >> 8) * (1.f / 16777216.f);
}
float normal() {
  float u = uniform() + 1e-7f, v = uniform();
  return sqrtf(-2 * logf(u)) * cosf(6.2831853f * v);
}
// Toronto: 18.5 uT across, 50.7 down. Magnetic north along the world's +y (east, north, up).
constexpr float H = 18.5f, Z = 50.7f;
struct Mat {
  float m[3][3];
  void apply(const float v[3], float out[3]) const {
    for (int i = 0; i < 3; i++) out[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2];
  }
  void applyTransposed(const float v[3], float out[3]) const {
    for (int i = 0; i < 3; i++) out[i] = m[0][i] * v[0] + m[1][i] * v[1] + m[2][i] * v[2];
  }
  Mat operator*(const Mat& o) const {
    Mat r{};
    for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++)
        for (int k = 0; k < 3; k++) r.m[i][j] += m[i][k] * o.m[k][j];
    return r;
  }
};
// Body (x forward, y left, z up) to world (east, north, up), at a heading clockwise from north, with the
// installation's own tilt and the moment's bank and pitch.
Mat bodyToWorld(float headingDeg, float rollDeg, float pitchDeg) {
  float h = headingDeg * deg, r = rollDeg * deg, p = pitchDeg * deg;
  // Heading: nose to (sin h, cos h), left to (-cos h, sin h).
  Mat heading{{{sinf(h), -cosf(h), 0}, {cosf(h), sinf(h), 0}, {0, 0, 1}}};
  // Pitch: nose up about y (left); roll: right wing down about x.
  Mat pitch{{{cosf(p), 0, -sinf(p)}, {0, 1, 0}, {sinf(p), 0, cosf(p)}}};
  Mat roll{{{1, 0, 0}, {0, cosf(r), -sinf(r)}, {0, sinf(r), cosf(r)}}};
  return heading * pitch * roll;
}
// What an installed magnetometer reads: soft iron S and hard iron b on the world's field, and noise.
struct Installed {
  Mat soft;
  float hard[3];
  float noiseUt = .65f;  // The BNO085 at rest, RMS on each axis (the blackbox, 2026-12-06).
  void read(const Mat& toWorld, float raw[3], float up[3]) const {
    const float world[3] = {0, H, -Z}, worldUp[3] = {0, 0, 1};
    float body[3];
    toWorld.applyTransposed(world, body);
    toWorld.applyTransposed(worldUp, up);
    soft.apply(body, raw);
    for (int i = 0; i < 3; i++) raw[i] += hard[i] + normal() * noiseUt;
  }
};
// The bearing of the nose from a corrected field in the sensor's frame, levelled by `up`.
float bearingOf(const float corrected[3], const float up[3]) {
  Level l = Level::from(up);
  float f[3];
  l.toLevel(corrected, f);
  return fmodf(atan2f(f[1], f[0]) / deg + 720, 360);
}
// A car's or an aircraft's slow circle: heading from `from` through `turn` degrees, a sample every 20 ms at
// `rate` degrees a second, the installation tilted a little and the ground uneven.
void swing(Swing& s, const Installed& unit, float from, float turn, float rate, float tiltRoll, float tiltPitch,
           bool noModel = false) {
  int steps = int(fabsf(turn) / rate / .02f);
  for (int i = 0; i <= steps; i++) {
    float heading = from + turn * i / steps;
    Mat w = bodyToWorld(heading, tiltRoll + 1.5f * sinf(i * .013f), tiltPitch + 1.f * cosf(i * .021f));
    float raw[3], up[3];
    unit.read(w, raw, up);
    // The gyro's yaw has its own zero: 40 degrees off the magnetic heading here.
    s.add(raw, up, heading - 40, noModel ? NAN : H, noModel ? NAN : Z);
  }
}
}  // namespace

int main() {
  // A car's steel: 25 uT of hard iron, and soft iron stretching one axis 18 % and skewing another.
  Installed car{{{{1.18f, .06f, 0}, {.06f, .93f, .02f}, {0, .02f, 1.05f}}}, {25, -14, 9}};

  // Proves SNS-127.
  // The fit finds the installation's iron from one slow circle, a little tilted: every corrected bearing then
  // within 4 degrees of the truth at a level unit, the RMS under 2, and the corrected field the world's size.
  {
    Swing s;
    s.start();
    swing(s, car, 10, 370, 6, 3, -2);
    assert(s.complete() && s.coveredDeg() == 360);
    Install fit;
    Swing::Result r = s.fit(fit);
    printf("fit: %s, residual %.2f uT, error %.2f deg, offset %.1f uT, tilt spread %.1f deg\n", Swing::name(r),
           fit.residualUt, fit.errorDeg, fit.offsetUt(), s.tiltSpreadDeg());
    assert(r == Swing::Fitted && fit.valid());
    assert(fit.errorDeg < 3 && fit.residualUt < 1.5f);  // Each sample, its noise included.
    // The constant between the field's bearing and the truth is the soft iron's turn, which no field can
    // show: it is the nose's, set apart. Here it is found from the corrected bearings and must be small.
    double rms = 0, sinSum = 0, cosSum = 0;
    float worst = 0, horizontal = 0, vertical = 0;
    Installed quiet = car;
    quiet.noiseUt = 0;
    for (int h = 0; h < 360; h += 5) {
      Mat w = bodyToWorld(h, 3, -2);
      float raw[3], up[3], c[3];
      quiet.read(w, raw, up);
      fit.apply(raw, c);
      float e = remainderf(bearingOf(c, up) - h, 360);
      sinSum += sin(e * deg), cosSum += cos(e * deg);
      Level l = Level::from(up);
      float f[3];
      l.toLevel(c, f);
      horizontal = fmaxf(horizontal, fabsf(hypotf(f[0], f[1]) / H - 1));
      vertical = fmaxf(vertical, fabsf(-f[2] / Z - 1));
    }
    float turn = atan2f(float(sinSum), float(cosSum)) / deg;
    for (int h = 0; h < 360; h += 5) {
      Mat w = bodyToWorld(h, 3, -2);
      float raw[3], up[3], c[3];
      quiet.read(w, raw, up);
      fit.apply(raw, c);
      float e = remainderf(bearingOf(c, up) - h - turn, 360);
      rms += e * e;
      worst = fmaxf(worst, fabsf(e));
    }
    rms = sqrt(rms / 72);
    printf("corrected: worst %.2f deg, rms %.2f deg, soft iron's turn %.2f deg, horizontal %.1f %%, vertical %.1f %%\n",
           worst, rms, turn, horizontal * 100, vertical * 100);
    assert(worst < 4 && rms < 2 && fabsf(turn) < 5);
    assert(horizontal < .04f && vertical < .04f);
    // Uncorrected, the same unit is tens of degrees out.
    float rawWorst = 0;
    for (int h = 0; h < 360; h += 5) {
      Mat w = bodyToWorld(h, 3, -2);
      float raw[3], up[3];
      quiet.read(w, raw, up);
      rawWorst = fmaxf(rawWorst, fabsf(remainderf(bearingOf(raw, up) - h, 360)));
    }
    assert(rawWorst > 30);
  }

  // Proves SNS-128.
  // Not enough of a circle, no position, or a unit rocked about: no calibration.
  {
    Swing s;
    s.start();
    swing(s, car, 0, 250, 6, 0, 0);
    Install fit;
    assert(!s.enough() && s.coveredDeg() < 330);
    assert(s.fit(fit) == Swing::TooLittleTurn && !fit.valid());
    Swing nowhere;
    nowhere.start();
    swing(nowhere, car, 0, 365, 6, 0, 0, true);
    assert(nowhere.fit(fit) == Swing::NoModel && !fit.valid());
    Swing rocked;
    rocked.start();
    for (int i = 0; i <= 3000; i++) {
      float heading = 365.f * i / 3000;
      Mat w = bodyToWorld(heading, 20 * sinf(i * .05f), 15 * cosf(i * .031f));
      float raw[3], up[3];
      car.read(w, raw, up);
      rocked.add(raw, up, heading, H, Z);
    }
    assert(rocked.fit(fit) == Swing::Tilted && !fit.valid());
    // A field that moves through the swing (a vehicle parked alongside for part of it): its bearing cannot
    // follow the gyro's turn, and the fit is refused.
    Swing moved;
    moved.start();
    for (int i = 0; i <= 3000; i++) {
      float heading = 365.f * i / 3000;
      Mat w = bodyToWorld(heading, 0, 0);
      float raw[3], up[3];
      car.read(w, raw, up);
      if (heading > 90 && heading < 200) raw[0] += 12 * sinf((heading - 90) * 3.14159f / 110);
      moved.add(raw, up, heading, H, Z);
    }
    Swing::Result r = moved.fit(fit);
    printf("moved field: %s, error %.1f deg\n", Swing::name(r), fit.errorDeg);
    assert(r != Swing::Fitted && !fit.valid());
  }

  // The filter, from power-up with a calibration kept.
  Swing s;
  s.start();
  swing(s, car, 0, 365, 6, 0, 0);
  Install fit;
  assert(s.fit(fit) == Swing::Fitted);
  auto feed = [&](HeadingFilter& f, float heading, float gyroYaw, uint32_t t, float extra = 0, float bank = 0) {
    Mat w = bodyToWorld(heading, bank, 0);
    float raw[3], up[3], c[3];
    car.read(w, raw, up);
    raw[0] += extra;
    fit.apply(raw, c);
    Level l = Level::from(up);
    float lv[3];
    l.toLevel(c, lv);
    f.update(bearingOf(c, up), hypotf(lv[0], lv[1]), -lv[2], H, Z, gyroYaw, bank, 0, t);
  };

  // Proves SNS-129.
  // Power-up, standing still at 250: magnetic within 6 s, within 3 degrees, with no turn at all.
  {
    HeadingFilter f;
    uint32_t t = 1000;
    for (; t < 1000 + 4000; t += 20) feed(f, 250, 17, t);
    assert(!f.magnetic && isfinite(f.degrees));
    for (; t < 1000 + 6000; t += 20) feed(f, 250, 17, t);
    printf("power-up: %.1f deg, magnetic %d\n", f.degrees, f.magnetic);
    assert(f.magnetic && fabsf(remainderf(f.degrees - 250, 360)) < 3);
    // A turn of 90 to the right is the gyro's at once, and stays within 3 degrees through it.
    float worst = 0;
    for (int i = 0; i <= 300; i++, t += 20) {
      float h = 250 + 90.f * i / 300;
      feed(f, h, 17 + 90.f * i / 300, t);
      worst = fmaxf(worst, fabsf(remainderf(f.degrees - h, 360)));
    }
    assert(worst < 3 && f.magnetic);

    // Proves SNS-130.
    // A magnet near the unit for 20 s: 15 uT more across. The field leaves the model and is not taken; the
    // gyro carries the heading through a 40 degree turn, and it stays magnetic.
    float before = f.degrees;
    for (int i = 0; i <= 1000; i++, t += 20) {
      float h = 340 + 40.f * i / 1000;
      feed(f, h, 107 + 40.f * i / 1000, t, 15);
      assert(!f.fits);
    }
    printf("through a disturbance: %.1f deg (truth 20), from %.1f\n", f.degrees, before);
    assert(f.magnetic && fabsf(remainderf(f.degrees - 20, 360)) < 3);
    // Off the model for three minutes: coasting too long to be called magnetic.
    for (int i = 0; i < 9100; i++, t += 20) feed(f, 20, 147, t, 15);
    assert(!f.magnetic && isfinite(f.degrees));
    // Back in the model: magnetic again.
    for (int i = 0; i < 400; i++, t += 20) feed(f, 20, 147, t);
    assert(f.magnetic);
    // Banked 40 degrees: the field is not taken, the gyro carries it.
    uint32_t fieldAt = f.fieldAt;
    for (int i = 0; i < 50; i++, t += 20) feed(f, 20, 147, t, 0, 40);
    assert(f.fieldAt == fieldAt);
  }
  // A gyro that drifts a degree a minute: the field holds the heading to it.
  {
    HeadingFilter f;
    uint32_t t = 1000;
    float worst = 0;
    for (int i = 0; i < 30000; i++, t += 20) {
      float drift = i * .02f / 60;
      feed(f, 75, drift, t);
      if (i > 500) worst = fmaxf(worst, fabsf(remainderf(f.degrees - 75, 360)));
    }
    printf("10 min of 1 deg/min gyro drift: worst %.2f deg\n", worst);
    assert(worst < 2.5f);
    // The gyro's heading jumps 40 degrees (a knock, a reset taken for a turn): the field, 40 off, settles it
    // again after 10 s, and within a few seconds more it is back on the field.
    float jumped = 30000 * .02f / 60 + 40;
    for (int i = 0; i < 520; i++, t += 20) feed(f, 75, jumped, t);
    assert(!f.settled());
    for (int i = 0; i < 300; i++, t += 20) feed(f, 75, jumped, t);
    printf("after a 40 deg jump of the gyro: %.1f deg\n", f.degrees);
    assert(f.magnetic && fabsf(remainderf(f.degrees - 75, 360)) < 3);
  }
  // A calibration kept with no position: the world's field where it was swung stands in.
  {
    HeadingFilter f;
    uint32_t t = 1000;
    for (int i = 0; i < 400; i++, t += 20) {
      Mat w = bodyToWorld(130, 0, 0);
      float raw[3], up[3], c[3];
      car.read(w, raw, up);
      fit.apply(raw, c);
      Level l = Level::from(up);
      float lv[3];
      l.toLevel(c, lv);
      f.update(bearingOf(c, up), hypotf(lv[0], lv[1]), -lv[2], fit.horizontalUt, fit.downUt, 0, 0, 0, t);
    }
    assert(f.magnetic && fabsf(remainderf(f.degrees - 130, 360)) < 3);
  }
  // Kept and read back whole.
  {
    Install copy;
    memcpy(&copy, &fit, sizeof(fit));
    assert(copy.valid());
    copy.magic = 0;
    assert(!copy.valid());
    copy = fit;
    copy.offset[1] = NAN;
    assert(!copy.valid());
  }
  printf("Compass: the installation calibration and the heading filter.\n");
  return 0;
}
