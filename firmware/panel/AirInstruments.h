#pragma once
#include "Mount.h"
#include <stdint.h>

struct LaserHeight {
  double feet = NAN;
  bool marked = false;
  bool tiltLimited = false;
  bool closer = false;
};

// Belly-mounted beam along aircraft down. The vertical component gives height
// above the struck surface, assuming the terrain is locally level.
inline double laserDownFraction(double bankDeg, double pitchDeg) {
  constexpr double radians = 0.017453292519943295;
  return cos(bankDeg * radians) * cos(pitchDeg * radians);
}
inline bool laserTiltLimited(double down) {
  return down <= 0.7071067811865476;  // cos(45 degrees off vertical), inclusive
}
inline LaserHeight projectLaserRange(double metres, double down) {
  if (!isfinite(metres) || metres < 0 || !isfinite(down)) return {};
  if (laserTiltLimited(down)) return {NAN, false, true};
  // Marked (its lamp, LASER, white rather than green) when the tilt correction is over 50 ft, or the beam meets
  // the ground over 150 ft to the side of the point under the aircraft: there it measures the slope beside,
  // not the ground below. In a 13 degree
  // bank at 1,000 ft over the hills by Boeing Field the box read 100 ft high, unmarked (bfi-vis-14r, the truth
  // monitors); 150 ft is half a cell of the terrain store, within which the ground is one height.
  double rangeFt = metres / 0.3048, heightFt = rangeFt * down, asideFt = sqrt(fmax(0, rangeFt * rangeFt - heightFt * heightFt));
  return {heightFt, rangeFt - heightFt > 50.0 || asideFt > 150.0, false};
}

// ISA pressure altitude, feet, relative to 1013.25 hPa.
inline float pressureAltitudeFt(float hPa) {
  return 145442.2f * (1 - powf(hPa / 1013.25f, .190263f));
}

// The pod BMP585 sits on the probe's static line; the cabin BMP580 is the fallback.
// Never blend the two: the tape reads one at a time, handed over by AltitudeFeed below.
enum class AltitudeSource : uint8_t { None, Static, Cabin };
inline const char* altitudeSourceLabel(AltitudeSource source) {
  switch (source) {
    case AltitudeSource::Static: return "STATIC";
    case AltitudeSource::Cabin: return "CABIN";
    default: return "NONE";
  }
}
struct AltitudeSample {
  AltitudeSource source = AltitudeSource::None;
  float hPa = NAN;
  uint32_t at = 0;
};
struct AltitudeSelector {
  static constexpr uint32_t settleMs = 2000;  // Pod must stay healthy this long to take over.
  AltitudeSource source = AltitudeSource::None;
  bool podSeen = false;
  uint32_t podSince = 0;
  AltitudeSample choose(uint32_t now, bool podOk, float podHpa, uint32_t podAt, bool cabinOk, float cabinHpa,
                        uint32_t cabinAt) {
    podOk = podOk && isfinite(podHpa);
    cabinOk = cabinOk && isfinite(cabinHpa);
    if (!podOk)
      podSeen = false;
    else if (!podSeen) {
      podSeen = true;
      podSince = now;
    }
    bool podSettled = source == AltitudeSource::Static || !cabinOk || now - podSince >= settleMs;
    AltitudeSample sample;
    if (podOk && podSettled)
      sample = {AltitudeSource::Static, podHpa, podAt};
    else if (cabinOk)
      sample = {AltitudeSource::Cabin, cabinHpa, cabinAt};
    source = sample.source;
    return sample;
  }
};

// The tape does not step when its source changes. While it reads the static port the panel learns how far
// the cabin sensor reads from it. When the pod drops out the cabin sensor stands in with that difference
// added, and what little is left over when the pod comes back is taken out over a few seconds. This is one
// source at a time with a correction learned beforehand, not a blend. A difference too large to be a
// correction is shown as it is, at once.
struct AltitudeHandover {
  static constexpr float snapFt = 15;    // More than this is a real step: show it, do not glide it away.
  static constexpr float limitFt = 200;  // Further apart than this, one of the two is wrong: not a correction.
  // The offset is the two ports' position error, which moves only a few feet with airspeed. Moved
  // further than this from what was learned, one of them is failing (a blocked port holds its old
  // pressure while the aircraft climbs): nothing to learn from it, or the cabin's stand-in is wrong after.
  // It is learned slowly for the same reason: followed in a minute, a port held at any climb or descent
  // past 50 fpm leaves the offset behind by more than this, and the learning stops.
  static constexpr float agreeFt = 50;
  static constexpr float learnMs = 60000;
  AltitudeSource source = AltitudeSource::None;
  float cabinOffsetFt = 0;  // Static minus cabin, learned while the tape reads the static port.
  float biasFt = 0;         // Added to the source being read now.
  float stepFt = NAN;       // How far the tape stepped at the last change, when it had to. NAN at the first.
  uint32_t learnedAt = 0, at = 0;
  bool learned = false;
  bool disagree = false;    // The two read further apart than their offset allows.
  float target() const {
    return source == AltitudeSource::Cabin && learned ? fmaxf(-limitFt, fminf(limitFt, cabinOffsetFt)) : 0;
  }
  void learn(float staticFt, float cabinFt, uint32_t now) {
    float apart = staticFt - cabinFt;
    if (!isfinite(apart)) return;
    disagree = learned && fabsf(apart - cabinOffsetFt) > (disagree ? agreeFt - 20 : agreeFt);
    if (disagree) {
      learnedAt = now;
      return;
    }
    if (!learned)
      cabinOffsetFt = apart;
    else
      cabinOffsetFt += (1 - expf(-float(uint32_t(now - learnedAt)) / learnMs)) * (apart - cabinOffsetFt);
    learned = true;
    learnedAt = now;
  }
  // The source changes to `next`. `shownFt` is what the tape reads now, `rawFt` the new source's altitude.
  // True when the tape has to start again from the new source: the first one, or a step.
  bool change(AltitudeSource next, float shownFt, float rawFt, uint32_t now) {
    source = next;
    at = now;
    float carry = shownFt - rawFt;
    if (!isfinite(carry) || fabsf(carry - target()) > snapFt) {
      biasFt = target();
      stepFt = target() - carry;
      return true;
    }
    biasFt = carry;
    return false;
  }
  float correct(float rawFt, uint32_t now) {
    int32_t dt = int32_t(now - at);
    if (dt > 0) {
      biasFt += (1 - expf(-float(dt) / 3000)) * (target() - biasFt);
      at = now;
    }
    return rawFt + biasFt;
  }
};

// Which static port is stuck, when the two part (AltitudeHandover::disagree): each one's change since they
// parted, against GPS altitude's. GPS altitude is not good enough to fly by, but its change over a minute
// is. Once GPS has moved 150 ft, a port that followed it to within a third and 60 ft is right, and the
// other, more than 150 ft out, is stuck. The pod's port found stuck is left out (AirFeed.h): the cabin
// sensor stands in with the offset learned while the two agreed, until they agree again for 3 s. Found
// the other way round, the pod's port is on the tape already; only ALT DISAGREE's line says which.
struct StaticVote {
  static constexpr float movedFt = 150, stuckFt = 150, agreeFt = 30;
  static constexpr uint32_t agreeMs = 3000;
  bool podStuck = false, cabinStuck = false;
  float podFt = NAN, cabinFt = NAN, gpsFt = NAN;  // Where each was when the two parted.
  uint32_t agreedSince = 0;
  // Pressure altitudes, feet, NAN when not known; `offsetFt` is the pod's less the cabin's as learned.
  void update(bool parted, float podNow, float cabinNow, float gpsNow, float offsetFt, uint32_t now) {
    if (!isfinite(podNow) || !isfinite(cabinNow)) return;
    if (podStuck || cabinStuck) {
      bool agree = fabsf(podNow - cabinNow - offsetFt) < agreeFt;
      if (!agree)
        agreedSince = 0;
      else if (!agreedSince)
        agreedSince = now ? now : 1;
      else if (now - agreedSince >= agreeMs)
        *this = StaticVote{};
      return;
    }
    if (!parted) {
      podFt = cabinFt = gpsFt = NAN;
      return;
    }
    if (!isfinite(gpsNow)) return;
    if (!isfinite(gpsFt)) {
      podFt = podNow, cabinFt = cabinNow, gpsFt = gpsNow;
      return;
    }
    float gps = gpsNow - gpsFt;
    if (fabsf(gps) < movedFt) return;
    auto follows = [&](float moved) { return fabsf(moved - gps) < fabsf(gps) / 3 + 60; };
    auto stuck = [&](float moved) { return fabsf(moved - gps) > stuckFt; };
    float pod = podNow - podFt, cabin = cabinNow - cabinFt;
    podStuck = follows(cabin) && stuck(pod);
    cabinStuck = follows(pod) && stuck(cabin);
  }
};

// The two static sources against each other, for the altimeter setting check (GpsAltitudeCheck, PanelAlerts.h).
// A setting is common to both, so the pair cannot see one; what it can see is one of them drifting, which GPS
// would otherwise take for the setting. Their difference is not fixed: each port has its own position error, a
// share of the dynamic pressure (on the road test, 44 % for the pod's port on a car's side
// glass and 18 % for the cabin), so the difference in pressure is learned as an offset and a share of the
// dynamic pressure, by least squares over the last half hour (exponentially weighted), and compared in feet at
// the altitude flown. A sensor fails in seconds (ALT DISAGREE) or drifts over months: a learning this slow
// follows neither, so a drift of tens of feet a minute is left standing out of the fit. The share is drawn
// toward none while the speed has not varied enough to tell it (`ridgeHpa2`), so a cruise at one speed learns
// the offset alone; and for as much of the share as is not yet known, up to half the dynamic pressure is
// allowed for a speed away from the one learned at (a port's error is not more). More than 40 ft from the fit
// and that allowance, the two are apart (30 ft to agree again), and nothing apart is learned. The two are
// compared at one time: the pod's sample, older by its trip over the link, is carried to the cabin's by the
// vertical speed, and a second of that speed more is allowed for the sensors' own filters. Over 500 fpm
// nothing is learned, nor with no vertical speed known, so what is left of a lag never enters the fit. In the
// first 20 s a sample further from the mean so far than the two may be apart starts the learning again: a
// first sample taken across a step (a pod's last before a hole) would otherwise stand as the fit, and with
// nothing apart learned, keep the two apart for good. For the same reason, two that have stood apart for the
// learning's whole half hour without ALT DISAGREE are learned afresh; a drift still going is found again in
// minutes. AltitudeHandover's offset, learned in a minute, is the tape's hand-over and not this: it follows
// a drift and so cannot find one.
struct StaticPair {
  static constexpr float agreeFt = 40, clearFt = 30, learnS = 1800, readyS = 20, ridgeHpa2 = 4, maxShare = .5f;
  static constexpr float lagS = 1, steadyFpm = 500;
  static constexpr uint32_t sampleMs = 1000;
  double s0 = 0, sq = 0, sqq = 0, sy = 0, sqy = 0;  // Weighted sums of 1, q, q^2, the difference, q times it.
  float learnedS = 0;      // Seconds learned from, up to readyS.
  float residualFt = NAN;  // The pod's less the cabin's pressure altitude, less what the fit expects. NAN: not compared.
  bool apart = false;
  uint32_t at = 0, apartAt = 0;
  bool compared() const { return isfinite(residualFt); }
  // The dynamic pressure, hPa, for an indicated airspeed: its definition.
  static float dynamicHpa(float iasKt) {
    float v = iasKt * .514444f;
    return .5f * 1.225f * v * v * .01f;
  }
  // Feet of pressure altitude for a hectopascal, at a pressure altitude: 27 at sea level, 36 at 10,000 ft.
  static float feetPerHpa(float pressureFt) { return 27.31f * powf(fmaxf(.2f, 1 - pressureFt / 145442.2f), -4.2559f); }
  // The cabin's pressure less the pod's, hPa, that the fit expects at `qHpa`.
  float expectedHpa(float qHpa) const {
    double mq = sq / s0, my = sy / s0;
    double var = sqq / s0 - mq * mq, cov = sqy / s0 - mq * my;
    double share = cov / (fmax(0, var) + ridgeHpa2);
    return float(my + share * (qHpa - mq));
  }
  // What is allowed for the share not yet known, at `qHpa`, hPa.
  float unknownHpa(float qHpa) const {
    double mq = sq / s0, var = fmax(0, sqq / s0 - mq * mq);
    return float(maxShare * fabs(qHpa - mq) * ridgeHpa2 / (var + ridgeHpa2));
  }
  // Pressure altitudes, feet, NAN when that source is not reporting; the indicated airspeed, NAN unknown;
  // `disagree` is ALT DISAGREE's, when the two parted fast. `fpm` is the vertical speed, NAN unknown, and
  // `podOlderMs` how much earlier the pod's sample was taken than the cabin's.
  void update(float podFt, float cabinFt, float iasKt, bool disagree, uint32_t now, float fpm = NAN,
              int32_t podOlderMs = 0) {
    float q = isfinite(iasKt) ? dynamicHpa(fmaxf(0, iasKt)) : NAN;
    float rate = isfinite(fpm) ? fpm / 60 : 0;  // Feet a second.
    float perHpa = feetPerHpa(cabinFt);
    float y = (podFt + rate * podOlderMs * .001f - cabinFt) / perHpa;  // Higher altitude: lower pressure.
    if (!isfinite(y) || !isfinite(q)) {
      residualFt = NAN;
      apart = false;
      return;
    }
    residualFt = learnedS >= readyS ? (y - expectedHpa(q)) * perHpa : NAN;
    if (isfinite(residualFt))
      apart = fabsf(residualFt) > (apart ? clearFt : agreeFt) + unknownHpa(q) * perHpa + fabsf(rate) * lagS;
    if (!apart || disagree) apartAt = 0;
    else if (!apartAt) apartAt = now ? now : 1;
    else if (now - apartAt >= uint32_t(learnS * 1000)) *this = StaticPair{};  // Apart a half hour: afresh.
    if (disagree || apart || !isfinite(fpm) || fabsf(rate) * 60 > steadyFpm || (at && now - at < sampleMs)) return;
    // Still warming up: a sample the mean so far cannot hold starts it again.
    if (learnedS < readyS && s0 > 0 && fabs(y - sy / s0) > agreeFt / perHpa + unknownHpa(q)) s0 = sq = sqq = sy = sqy = 0, learnedS = 0;
    float dt = at ? fminf(float(now - at) * .001f, 10) : 1;
    at = now ? now : 1;
    double keep = exp(-dt / learnS);
    s0 = s0 * keep + dt, sq = sq * keep + dt * q, sqq = sqq * keep + dt * q * q;
    sy = sy * keep + dt * y, sqy = sqy * keep + dt * q * y;
    learnedS = fminf(readyS, learnedS + dt);
  }
};

// Least-squares slope of the recent pressure-altitude samples (feet/minute).
struct PressureTrend {
  // A hole this long in the samples starts the slope again. The pod's link drops replies for a second at a
  // time when it is weak; a slope across such a hole is still the slope.
  static constexpr uint32_t gapMs = 1500;
  struct Sample {
    uint32_t ms;
    float ft;
  };
  Sample samples[40]{};
  unsigned next = 0, count = 0;
  float fpm = NAN;
  void reset() {
    count = next = 0;
    fpm = NAN;
  }
  // The altitude stepped by this much for a reason that is not a climb: move what is remembered with it,
  // so the slope goes on unbroken.
  void shift(float ft) {
    for (Sample& s : samples) s.ft += ft;
  }
  void add(uint32_t ms, float ft) {
    if (!isfinite(ft)) {
      reset();
      return;
    }
    if (count) {
      uint32_t gap = ms - samples[(next + 39) % 40].ms;
      if (!gap) return;
      if (gap > gapMs) reset();
    }
    samples[next] = {ms, ft};
    next = (next + 1) % 40;
    if (count < 40) count++;
    float sx = 0, sy = 0, sxx = 0, sxy = 0;
    unsigned n = 0;
    uint32_t span = 0;
    for (unsigned i = 0; i < count; i++) {
      const Sample& s = samples[(next + 39 - i) % 40];
      uint32_t age = ms - s.ms;
      if (age > 3000) break;
      span = age;
      float x = -.001f * age, y = s.ft - ft;
      n++;
      sx += x;
      sy += y;
      sxx += x * x;
      sxy += x * y;
    }
    if (span >= 1000) fpm = 60 * (n * sxy - sx * sy) / (n * sxx - sx * sx);
  }
};

// The altitude tape and vertical speed, fed one pressure sample at a time from whichever source the
// selector chooses. A hole in the samples holds the tape where it was; it does not blank it. A change of
// source hands over without a step (AltitudeHandover) and without blanking: when the tape does have to
// step, it holds what it showed until the new source has given the three samples the filter wants, and the
// vertical speed is carried across the step, not started again.
// `Filter` is the PressureFilter of SensorFilters.h.
struct AltitudeFeed {
  static constexpr uint32_t holdMs = 5000;    // The tape keeps its value through a hole this long.
  static constexpr uint32_t labelMs = 3000;   // The cabin sensor has stood in this long before the tape says so.
  AltitudeSelector selector;
  AltitudeHandover handover;
  AltitudeSource source = AltitudeSource::None;
  uint32_t sourceAt = 0;  // When the source last changed.
  uint32_t fedAt = 0, clock = 0;
  bool fed = false, clocked = false, hadStatic = false, said = false;
  float heldFt = NAN;  // Shown while a new source's first samples come in after a step.
  // The cabin sensor is standing in, and the tape says so: at once before the pod has ever linked, else only
  // when the pod has been silent for three seconds. A pod that drops a second or two of replies is not worth
  // a change on the screen, and once said it stays until the static port is back on the tape.
  bool standingIn() const { return said; }
  // Once a frame. True when the source changed.
  template <class Filter>
  bool update(uint32_t now, bool podOk, float podHpa, uint32_t podAt, bool cabinOk, float cabinHpa, uint32_t cabinAt,
              Filter& tape, PressureTrend& trend) {
    AltitudeSample sample = selector.choose(now, podOk, podHpa, podAt, cabinOk, cabinHpa, cabinAt);
    bool changed = sample.source != source;
    if (sample.source == AltitudeSource::None) {
      if (changed) {
        tape.reset();
        trend.reset();
        handover.source = source = AltitudeSource::None;
        heldFt = NAN;
        fed = said = false;
        sourceAt = now;
      }
      return changed;
    }
    float rawFt = pressureAltitudeFt(sample.hPa);
    if (changed) {
      if (handover.change(sample.source, tape.value, rawFt, now)) {
        heldFt = tape.value;
        tape.reset();
        if (isfinite(handover.stepFt))
          trend.shift(handover.stepFt);
        else
          trend.reset();
      }
      source = sample.source;
      sourceAt = now;
      fed = false;
      if (source == AltitudeSource::Static) hadStatic = true;
    }
    if (!fed || sample.at != fedAt) {
      fedAt = sample.at;
      fed = true;
      // The two sensors' sample times interleave. The filters' clock only goes forward.
      uint32_t t = clocked && int32_t(sample.at - clock) <= 0 ? clock + 1 : sample.at;
      clock = t;
      clocked = true;
      if (isfinite(heldFt)) tape.value = NAN;  // The filter's own state: nothing until three samples are in.
      float ft = tape.add(handover.correct(rawFt, t), t, holdMs, 120);
      if (isfinite(ft)) {
        heldFt = NAN;
        trend.add(t, ft);
      } else if (isfinite(heldFt)) {
        tape.value = heldFt;
      }
      if (!changed && source == AltitudeSource::Static && cabinOk && isfinite(cabinHpa))
        handover.learn(rawFt, pressureAltitudeFt(cabinHpa), now);
    }
    // The two are compared only while the tape reads the static port and the cabin sensor answers.
    if (source != AltitudeSource::Static || !cabinOk) handover.disagree = false;
    if (clocked && int32_t(now - clock) >= int32_t(PressureTrend::gapMs)) trend.reset();
    if (source != AltitudeSource::Cabin)
      said = false;
    else if (!hadStatic || (!selector.podSeen && now - sourceAt >= labelMs))
      said = true;
    return changed;
  }
};

inline float wrapBearing(float degrees) {
  return fmodf(degrees + 720, 360);
}
enum class NorthRef { Missing, Relative, Estimate, Magnetic };
struct HeadingRibbon {
  NorthRef source = NorthRef::Missing;
  float degrees = NAN;
  float previousYaw = NAN;
  uint32_t poseAt = 0;
  int legend = -1;
  uint32_t at = 0;
  // `blended`: the bearing is the field's own (HeadingSolution::fromField), a few degrees of noise each sample:
  // the gyro carries it, as for EST.
  float add(NorthRef ref, float bearing, uint32_t sampleAt, float yaw = NAN, uint32_t yawAt = 0, bool blended = false) {
    uint32_t dt = sampleAt - at;
    bool reset = ref != source || !isfinite(degrees) || dt >= 300;
    bool gyro = (ref == NorthRef::Estimate || blended) && isfinite(yaw) && isfinite(previousYaw) && yawAt - poseAt < 300;
    if (reset || !isfinite(bearing) || ref == NorthRef::Relative) {
      degrees = bearing;
    } else if (gyro) {
      // Game rotation supplies short-term motion. A fresh compass sample slowly removes drift.
      degrees = wrapBearing(degrees + remainderf(yaw - previousYaw, 360));
      if (dt) {
        float error = remainderf(bearing - degrees, 360);
        float outside = copysignf(fmaxf(0.f, fabsf(error) - 1.5f), error);
        float tau = fabsf(error) > 12 ? 900.f : 3500.f;
        degrees = wrapBearing(degrees + (1 - expf(-float(dt) / tau)) * outside);
      }
    } else if (dt) {
      float change = remainderf(bearing - degrees, 360);
      // Damp compass chatter but follow substantial turns promptly.
      float tau = fabsf(change) > 5 ? 65.f : ref == NorthRef::Estimate ? 230.f : 120.f;
      degrees = wrapBearing(degrees + (1 - expf(-float(dt) / tau)) * change);
    }
    previousYaw = yaw;
    poseAt = yawAt;
    at = sampleAt;
    source = ref;
    if (!isfinite(degrees))
      legend = -1;
    else if (reset || legend < 0 || fabsf(remainderf(degrees - legend, 360)) > .7f)
      legend = int(lroundf(degrees) + 360) % 360;
    return degrees;
  }
};
struct HeadingSolution {
  float degrees = NAN, fieldDegrees = NAN;
  NorthRef source = NorthRef::Missing;
  bool disagreement = false;
  bool fromField = false;  // Magnetic by the field the model vouched for (FieldCheck), not the sensor's fusion.
  bool installed = false;  // From the installation calibration and the gyro (CompassCal.h).
  bool fused = false;      // From the gyro, the compass and the GPS track together (HeadingFusion.h).
  bool gps = false;        // Magnetic by the GPS track alone, the compass left out or absent (HeadingFusion.h).
  const char* label() const {
    if (gps && source == NorthRef::Magnetic) return "GPS";
    switch (source) {
      case NorthRef::Relative: return "REL";
      case NorthRef::Estimate: return "EST";
      case NorthRef::Magnetic: return "M";
      default: return "--";
    }
  }
};
// `vouched`: the calibrated field has held to the world's model through a turn (FieldCheck). The sensor's
// own rating of medium or better comes first; the field the model vouched for next, before anything EST.
inline HeadingSolution resolveHeading(float fused, int rotationQuality, float field, int fieldQuality,
                                      float relative, bool vouched = false) {
  HeadingSolution h;
  h.fieldDegrees = field;
  // Reject a gross discrepancy with a medium/high-quality measured field.
  // This gate detects conflicting reports; it cannot establish compass accuracy.
  h.disagreement = isfinite(fused) && rotationQuality >= 1 && isfinite(field) && fieldQuality >= 2 &&
                   fabsf(remainderf(fused - field, 360)) > 45;
  if (h.disagreement) {
    if (isfinite(relative)) {
      h.degrees = wrapBearing(relative);
      h.source = NorthRef::Relative;
    }
  } else if (isfinite(fused) && rotationQuality >= 2) {
    h.degrees = fused;
    h.source = NorthRef::Magnetic;
  } else if (vouched && isfinite(field)) {
    h.degrees = field;
    h.source = NorthRef::Magnetic;
    h.fromField = true;
  } else if (isfinite(fused) && rotationQuality == 1) {
    h.degrees = fused;
    h.source = NorthRef::Estimate;
  } else if (isfinite(field) && fieldQuality >= 1) {
    h.degrees = field;
    h.source = NorthRef::Estimate;
  } else if (isfinite(relative)) {
    h.degrees = wrapBearing(relative);
    h.source = NorthRef::Relative;
  }
  return h;
}
// The magnetometer's calibration, vouched for by the world's field. The BNO085 keeps its calibration across
// a power-off but starts every power-up rating its heading unreliable until it has been turned about all
// three axes, and a panel in an aircraft or a car is only ever turned about one: the compass sat at EST or
// REL for nearly all of a 50 minute drive (10 December 2026). Its calibrated field is checked against the
// World Magnetic Model at the position instead: the horizontal and the vertical parts each within 8 %.
// A calibration gone wrong is an offset that turns with the sensor, so it shows as the horizontal part
// rising and falling with the heading; at a single heading an offset across the field hides (at Toronto's
// 18.5 uT horizontal, a 6 uT one moves the total under 1 % and the heading 18 degrees). So the field must
// hold to the model through a turn of 120 degrees, a taxi's or the first corners', before it is vouched for;
// out of it for 3 s, it is not again until another such turn. A field the car's body or a magnet bends fails,
// as it should.
struct FieldCheck {
  static constexpr float tolerance = .08f;   // Of the model's horizontal and vertical parts.
  static constexpr float turnDeg = 120;      // The turn the field must hold to the model through.
  static constexpr uint32_t breakMs = 1000;  // Out of the model this long: a turn being watched starts again.
  static constexpr uint32_t lapseMs = 3000;  // And this long: no longer vouched for.
  bool vouched = false;
  float turned = 0, low = 0, high = 0, lastYaw = NAN;
  uint32_t fitAt = 0, offSince = 0;
  float horizontalRatio = NAN, verticalRatio = NAN;  // The last measured over the model's.
  // The measured field level, uT: horizontal and down. The model's at the position, NAN without one. `yaw`:
  // the heading of the sensor's own frame, degrees, which only has to turn as the aircraft does.
  void update(float horizontalUt, float downUt, float modelHorizontalUt, float modelDownUt, float yaw, uint32_t now) {
    bool known = isfinite(horizontalUt) && isfinite(downUt) && modelHorizontalUt > 1 && fabsf(modelDownUt) > 1 &&
                 isfinite(yaw);
    horizontalRatio = known ? horizontalUt / modelHorizontalUt : NAN;
    verticalRatio = known ? downUt / modelDownUt : NAN;
    bool fits = known && fabsf(horizontalRatio - 1) <= tolerance && fabsf(verticalRatio - 1) <= tolerance;
    if (!fits) {
      if (!offSince) offSince = now ? now : 1;
      if (now - offSince >= lapseMs) vouched = false;
      return;
    }
    offSince = 0;
    if (!fitAt || now - fitAt >= breakMs || !isfinite(lastYaw)) {
      turned = low = high = 0;
    } else {
      turned += remainderf(yaw - lastYaw, 360);
      low = fminf(low, turned);
      high = fmaxf(high, turned);
    }
    lastYaw = yaw;
    fitAt = now ? now : 1;
    if (high - low >= turnDeg) vouched = true;
  }
};
inline bool plausibleField(const float* b) {
  float squared = b[0] * b[0] + b[1] * b[1] + b[2] * b[2];
  return squared >= 15 * 15 && squared <= 100 * 100;
}
// Both vectors are rotated into the *same* gravity-aligned game frame.
// Its arbitrary yaw cancels when subtracting the two horizontal bearings.
inline float fieldBearing(Rotation pose, Rotation mounting, const float* field) {
  Rotation b = pose * Rotation{field[0], field[1], field[2], 0} * pose.inverse();
  Rotation aircraft = pose * mounting;
  Rotation f = aircraft.nose();
  if (!(hypotf(b.x, b.y) >= 5 && hypotf(f.x, f.y) > .17f)) return NAN;
  return wrapBearing((atan2f(f.x, f.y) - atan2f(b.x, b.y)) * 57.2957795f);
}
