#pragma once
#include <stdint.h>
#include "AirInstruments.h"

// Local IMU receipt times. Never interpolate across a sensor gap or a new mount.
class PoseHistory {
  // 100 Hz attitude: 256 samples cover 2.5 s, longer than any accepted shot age.
  static constexpr unsigned size = 256;
  struct Sample {
    uint32_t at;
    Rotation q;
  };
  Sample samples[size]{};
  unsigned next = 0, count = 0;

 public:
  void clear() { count = 0; }
  void add(uint32_t at, Rotation q) {
    if (count) {
      auto& last = samples[(next + size - 1) % size];
      if (at == last.at) {
        last.q = q;
        return;
      }
      if (at - last.at > 160) clear();
    }
    samples[next] = {at, q};
    next = (next + 1) % size;
    if (count < size) ++count;
  }
  double downAt(uint32_t at) const {
    for (unsigned i = 0; i < count; ++i) {
      unsigned index = (next + size - 1 - i) % size;
      const auto& a = samples[index];
      int32_t age = int32_t(at - a.at);
      if (age < 0) continue;
      Rotation q = a.q;
      if (age) {
        if (i == 0) return NAN;
        const auto& b = samples[(index + 1) % size];
        double t = double(age) / (b.at - a.at);
        double sign = q.x * b.q.x + q.y * b.q.y + q.z * b.q.z + q.w * b.q.w < 0 ? -1 : 1;
        q.x += (sign * b.q.x - q.x) * t;
        q.y += (sign * b.q.y - q.y) * t;
        q.z += (sign * b.q.z - q.z) * t;
        q.w += (sign * b.q.w - q.w) * t;
      }
      double horizontal = double(q.x) * q.x + double(q.y) * q.y;
      return 1 - 2 * horizontal / (horizontal + double(q.z) * q.z + double(q.w) * q.w);
    }
    return NAN;
  }
};

// ---- The AGL box's height ---------------------------------------------------------------------
// The laser measures the ground under the belly out to about 3,000 ft. Above that, or with the
// laser out, GPS altitude over the terrain store's ground under the fix stands in: tens of feet
// rougher, and blind to whatever the DEM leaves out. The laser wins whenever it measures. Once
// GPS has stood in, the laser takes the box back only after a second of steady returns, and a
// laser that drops out with GPS to fall back on holds its last height for a second first, so a
// beam at the edge of its range or tilted in a turn does not make the box flicker.
//
// A return that cannot be the ground (SNS-174). The laser measures whatever is under it, and a wrong return (a
// fouled window, rain, a stuck reading) is a height like any other to everything that takes it: one of 1 ft
// at 3,800 ft and 100 kt put the air-ground state on the ground, so nothing of terrain or DON'T SINK could
// be told, and filled the AGL box with it (Flights flt-laser-false). GPS over the terrain is rough, by its
// own error and by whatever stands on the ground, and it is never out by half the height and 600 ft more:
// with GPS saying the ground is over 600 ft and twice the laser's height below, the laser is not believed,
// GPS stands in and the box is amber as for a laser that has failed. Believed again 100 ft inside that.
// A wrong return that GPS cannot tell from the ground (within that budget) is not found.
// A laser that repeats one range (SNS-178). Its range is to a tenth of a metre, and its noise and the ground
// keep it from the same figure for long in flight. The same range in every shot while the pressure altitude
// has moved (the pressure's own, not the altimeter's with its setting) is a laser that has stopped measuring: it is taken for one that has failed, GPS height stands in,
// amber, and the laser is believed again at the first range that differs. Parked, the range is the same and
// so is the altitude, and nothing is doubted; the altitude is counted from where the repeats began, and
// from afresh every `windowMs`, so the pressure's own drift over an hour on the ground is not a climb.
// One stuck at 800 ft was shown as it was through a climb of 300 ft (Flights flt-laser-stuck).
//   The altitude has to have stayed moved for `movedShots`, by one pressure sensor: a door shut on the
//   cabin's, or the altitude handed from one sensor to the other, is a step of one reading. And the
//   counting from afresh is for the ground only: at flying speed the altitude is counted from where the
//   repeats began, however slowly it goes. Counted afresh in the air too, a climb of under 180 fpm never
//   made its 60 ft inside a window, and a stuck laser was never found in it.
struct LaserRepeat {
  static constexpr unsigned shots = 20;       // 2 s of them, ten a second.
  static constexpr unsigned movedShots = 10;  // And the altitude moved for a second of them.
  static constexpr float movedFt = 60;
  static constexpr uint32_t windowMs = 20000;
  bool stuck = false;
  uint32_t session = 0, sequence = 0, anchoredAt = 0;
  uint16_t range = 0;
  unsigned repeats = 0, moved = 0;
  float anchorFt = NAN;
  uint8_t source = 0;
  // Each reply: the link's session, the shot's number, its range in tenths of a metre (0 for none), the
  // pressure altitude now (NAN without one) and which sensor it is from, and whether at flying speed.
  void step(uint32_t link, uint32_t shot, uint16_t rangeDm, float altitudeFt, uint8_t from, bool flying, uint32_t now) {
    if (link != session) *this = LaserRepeat{}, session = link;
    if (shot == sequence) return;  // The same shot again.
    sequence = shot;
    bool differs = !rangeDm || rangeDm != range;
    if (differs) range = rangeDm, repeats = 0, stuck = false;
    if (differs || !isfinite(anchorFt) || from != source ||
        (!stuck && !flying && uint32_t(now - anchoredAt) > windowMs)) {
      anchorFt = altitudeFt, anchoredAt = now, source = from, moved = 0;
      if (differs) return;
    }
    if (repeats < shots) ++repeats;
    bool away = isfinite(altitudeFt) && isfinite(anchorFt) && fabsf(altitudeFt - anchorFt) > movedFt;
    moved = !away ? 0 : moved < movedShots ? moved + 1 : moved;
    if (repeats >= shots && moved >= movedShots) stuck = true;
  }
};
enum class HeightSource : uint8_t { None, Laser, Gps };
class HeightKeeper {
  uint32_t laserAt = 0, laserSince = 0;
  bool returning = false;
  double laserFt = NAN;

 public:
  static constexpr float laserReachFt = 3000;  // Where the laser stops being expected to return.
  static constexpr float reachBand = 100;      // Either side of it before `laserExpected` turns.
  static constexpr uint32_t holdMs = 1000;
  HeightSource source = HeightSource::None;
  double feet = NAN;
  // Below the laser's reach, or with no GPS height to say otherwise. GPS shown while this holds
  // means the laser has failed or cannot see.
  bool laserExpected = true;
  static constexpr float doubtFt = 600, doubtBandFt = 100;
  bool laserDoubted = false;  // Its return is not the ground: far under what GPS says of it.
  void update(double laserNowFt, float gpsAglFt, uint32_t now) {
    bool laser = isfinite(laserNowFt), gps = isfinite(gpsAglFt);
    if (!laser || !gps)
      laserDoubted = false;
    else
      laserDoubted = gpsAglFt > doubtFt - (laserDoubted ? doubtBandFt : 0) + 2 * laserNowFt;
    if (laserDoubted) {
      laser = false;
      laserFt = NAN;  // Nor held: it was never the ground.
    }
    if (laser) {
      if (!returning) laserSince = now;
      laserAt = now;
      laserFt = laserNowFt;
    }
    returning = laser;
    if (!gps || laserDoubted)
      laserExpected = true;
    else if (gpsAglFt > laserReachFt + reachBand)
      laserExpected = false;
    else if (gpsAglFt < laserReachFt - reachBand)
      laserExpected = true;
    bool steady = laser && now - laserSince >= holdMs;
    bool recent = isfinite(laserFt) && now - laserAt < holdMs;
    if (laser && (source != HeightSource::Gps || steady || !gps)) {
      source = HeightSource::Laser;
      feet = laserNowFt;
    } else if (gps && source == HeightSource::Laser && recent) {
      feet = laserFt;
    } else if (gps) {
      source = HeightSource::Gps;
      feet = 10 * round(fmax(0, gpsAglFt) / 10);  // No finer than it is good for.
    } else {
      source = HeightSource::None;
      feet = NAN;
    }
  }
};

class AglTracker {
  uint32_t session = 0, sequence = 0, lastAt = 0;
  bool consumed = false;
  double height = NAN, rate = 0, pending = NAN;
  LaserHeight display;
  void reset() {
    height = pending = NAN;
    rate = 0;
    display = {};
  }

 public:
  LaserHeight update(uint32_t now, uint32_t link, uint32_t shot, uint32_t at, unsigned lifetime,
                     bool freshReply, bool measured, bool attitudeReady, double currentDown, double shotDown,
                     double metres) {
    if (link != session) {
      reset();
      consumed = false;
      session = link;
    }
    bool tilted = attitudeReady && laserTiltLimited(currentDown);
    int32_t age = int32_t(now - at);
    if (!freshReply || !attitudeReady || tilted || !measured || age > int32_t(lifetime) || age < -150) {
      reset();
      consumed = true;
      sequence = shot;
      display.tiltLimited = freshReply && attitudeReady && tilted;
      return display;
    }
    if (isfinite(height) && now - lastAt > lifetime) reset();
    if (age < 0) return display;  // Allow a small clock-sync error without discarding the entire new shot.
    if (consumed && sequence == shot) return display;
    // A UART reply can reach the panel just before the next IMU report.
    if (!isfinite(shotDown)) return display;
    consumed = true;
    sequence = shot;
    auto projected = projectLaserRange(metres, shotDown);
    if (!isfinite(projected.feet)) {
      reset();
      display = projected;
      return display;
    }
    double feet = projected.feet;
    uint32_t elapsed = at - lastAt;
    if (!isfinite(height) || elapsed == 0 || elapsed > lifetime) {
      height = feet;
      rate = 0;
      pending = NAN;
    } else {
      double dt = elapsed * .001;
      double predicted = height + rate * dt;
      double residual = feet - predicted;
      if (residual < -8) {
        // Show the first closer return immediately. Two successive closer
        // returns establish a new height, without carrying the old rate forward.
        if (!isfinite(pending)) {
          pending = feet;
          display = projected;
          display.closer = true;
          return display;
        }
        height = feet;
        rate = 0;
      } else {
        double pole = exp(-dt / .32);
        height = fmax(0, predicted + (1 - pole * pole) * residual);
        rate += (1 - pole) * (1 - pole) * residual / dt;
      }
      pending = NAN;
    }
    lastAt = at;
    display = projected;
    display.feet = height;
    return display;
  }
};
