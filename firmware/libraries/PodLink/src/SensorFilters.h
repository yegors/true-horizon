#pragma once
#include <math.h>
#include <stdint.h>

// Median rejects a single impulse. Apply the time-based pole once per physical sample.
struct PressureFilter {
  float older = NAN, newer = NAN, value = NAN;
  uint32_t at = 0;
  void reset() { older = newer = value = NAN; }
  float add(float raw, uint32_t now, unsigned gapMs, float tauMs) {
    uint32_t dt = now - at;
    if (dt >= gapMs) reset();
    at = now;
    if (isfinite(older)) {
      float mid = fmaxf(fminf(older, newer), fminf(fmaxf(older, newer), raw));
      value = isfinite(value) ? value + (1 - expf(-float(dt) / tauMs)) * (mid - value) : mid;
    }
    older = newer;
    newer = raw;
    return value;
  }
};

struct PitotIndication {
  static constexpr uint32_t lifetime = 650;
  // The tape comes alive at 20 kt and goes back to zero under 15 kt, as an airspeed tape does. The sensor
  // reads in steps of 6.4 Pa, and one step from nothing is 8 kt: with the edges at 12 Pa and 7 Pa, the
  // road test read zero in a quarter of its samples at 21 kt and went between zero and
  // 8 to 10 kt all the way up from a walk. In sea-level air, as the knots themselves are.
  static constexpr float aliveKt = 20, deadKt = 15;
  static constexpr float pascals(float kt) { return .5f * 1.225f * (kt * .5144444f) * (kt * .5144444f); }
  PressureFilter pressure;
  uint32_t goodAt = 0;
  float knots = NAN;
  bool moving = false;
  void reset() {
    pressure.reset();
    knots = NAN;
    moving = false;
  }
  bool current(uint32_t now) const { return isfinite(knots) && now - goodAt < lifetime; }
  void update(uint32_t now, bool missed, bool usable, float pa) {
    if (missed) {
      if (!current(now)) reset();
      return;
    }
    if (!usable || !isfinite(pa)) {
      reset();
      return;
    }
    if (isfinite(pressure.value) && now - pressure.at >= lifetime) reset();
    // At rest this bench sensor occasionally goes two quantization steps below zero.
    // Expire sustained reverse pressure, with faster rejection for a clear reversal.
    if (pa < -10 && (!current(now) || now - goodAt >= 450 || (pa < -20 && pressure.newer < -20))) {
      reset();
      return;
    }
    float filtered = pressure.add(pa, now, lifetime, 140);
    if (!isfinite(filtered)) return;
    moving = filtered >= pascals(moving ? deadKt : aliveKt);
    knots = moving ? sqrtf(2 * filtered / 1.225f) / .5144444f : 0;
    if (pa >= -10) goodAt = now;
  }
};
