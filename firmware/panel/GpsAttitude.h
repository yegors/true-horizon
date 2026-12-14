#pragma once
#include <math.h>
#include <stdint.h>

// A second opinion on the attitude, from GPS velocity alone: no gyro, no accelerometer's idea of
// down. It cannot draw a horizon, but it can tell an attitude that is grossly wrong: a solution that
// has frozen, tumbled, or levelled the wings in a long turn, as a fusion that takes the accelerometer
// for down does. Small errors are not its business.
//
// Bank. In a coordinated turn the lift tilts with the wings and its sideways part turns the path:
// tan(bank) = sideways acceleration / (g + upward acceleration). The receiver's velocity gives both.
// The sideways one is groundspeed times the rate of change of the track, taken here from the change of
// the velocity vector between two solutions, so the track's wrap at 360 never enters it. In a steady
// wind it is the turn's own acceleration (true airspeed times the heading rate) times the cosine of the
// drift angle: the wind adds a constant to the velocity, and a constant does not change. So groundspeed
// is the speed to go with the track rate. True airspeed with the track rate would be wrong by the ratio
// of airspeed to groundspeed, two thirds too much straight into 40 kt of wind at 100 kt. What remains,
// the drift's cosine, reads the bank short by at most 3.1 degrees with 40 kt of wind across 90 kt.
//
// Slip. A wing held down against the rudder in a slip, or the sim paused in a bank, tilts the wings
// without turning the path. The ball says by how much, so the shown bank less the ball's angle is what
// is compared: what the wings would be in a coordinated turn with the same path.
//
// Pitch. The nose is the flight path angle plus the angle of attack, which the panel does not know.
// For a light aircraft the nose stays within about 5 degrees below the path and 18 above it, more in
// gusts, so only a nose more than 15 below the path or 30 above it counts as apart.
//
// Lag. The receiver's solution comes 5 times a second, about 70 ms after its epoch, and the change
// between two of them belongs to the middle of the two: the GPS side is about 0.25 s behind the shown
// attitude before either is smoothed. Both are smoothed over a second, and the shown one over 0.25 s
// longer, so a steady roll lags the same on both sides and a roll-in or roll-out does not part them.
//
// Thresholds: apart is the bank more than 12 degrees from the GPS's (back within 8 to be together), or
// the pitch outside its band. Apart for 5 s is a disagreement; together for 3 s ends it. In the
// simulator (tests/RenderScreens.cpp), a flight in 35 kt of wind and rough air, with 45 degree turns,
// quick reversals, climbs and descents, and turbulence rocking the wings, keeps the bank within 6.7 degrees
// of the GPS's and the pitch 11 inside its band. A roll frozen level as a 30 degree turn starts is called 6 s
// in; one drifting a degree a second toward level 19 s in; the filter left without its speed in a 20 degree
// turn 85 s in.
//
// It is judged only in flight, at 50 kt over the ground or more, with a 3D fix that is not dead
// reckoning, jammed or spoofed, and after both sides have settled for 3 s. A receiver that repeats its
// velocity unchanged, or one that changes by more than 3 g between solutions, is not believed. While
// it cannot judge, a disagreement already found stays.

struct GpsAttitudeInputs {
  bool gps = false;        // A 3D fix to judge by now: not dead reckoning, no jamming or spoofing.
  uint32_t solutions = 0;  // The receiver's count of solutions: a new one each time it changes.
  uint32_t epochMs = 0;    // That solution's GPS time of week, ms.
  float groundKt = NAN, trackDeg = NAN, climbFpm = NAN;
  bool flying = false;
  float bank = NAN, pitch = NAN;  // Shown, degrees, right bank positive. NAN without an attitude.
  float slipDeg = 0;              // The ball's angle, right bank positive in a slip. 0 when unknown.
};

namespace gpsattitude {
constexpr float gravity = 9.80665f, degrees = 57.2957795f, knot = 1852.f / 3600, fpm = .3048f / 60;
// Acceleration across the path between two velocities `dt` seconds apart, m/s^2, to the right
// positive. Velocities north and east, m/s.
inline float sidewaysAcceleration(float north0, float east0, float north1, float east1, float dt) {
  float north = (north0 + north1) * .5f, east = (east0 + east1) * .5f;
  float speed = sqrtf(north * north + east * east);
  if (!(dt > 0) || !(speed > 1)) return NAN;
  float aNorth = (north1 - north0) / dt, aEast = (east1 - east0) / dt;
  return (aEast * north - aNorth * east) / speed;
}
// The bank of a coordinated turn with these accelerations, degrees, right positive. NAN when the
// force is too small to have a direction: under a third of a g, as in a push to zero g.
inline float coordinatedBank(float sideways, float upward) {
  float lift = gravity + upward;
  if (!(sideways * sideways + lift * lift > gravity * gravity / 9)) return NAN;
  return atan2f(sideways, lift) * degrees;
}
// The flight path's angle above the horizon, degrees, from the climb and the groundspeed in m/s.
inline float flightPathAngle(float climb, float ground) { return atan2f(climb, ground) * degrees; }
// How far the pitch lies outside the band the angle of attack allows around the path, degrees:
// positive outside, negative inside.
constexpr float noseBelowPath = 15, noseAbovePath = 30;
inline float pitchOutside(float pitch, float path) {
  return fmaxf(path - noseBelowPath - pitch, pitch - path - noseAbovePath);
}
inline float wrapped(float degreesAngle) { return remainderf(degreesAngle, 360); }
}  // namespace gpsattitude

struct GpsAttitude {
  static constexpr float minGroundKt = 50;           // Below it the track is too short to turn.
  static constexpr float smoothS = 1, lagS = .25f;   // Smoothing; the shown side's extra lag.
  static constexpr float bankApart = 12, bankTogether = 8;
  static constexpr float pitchTogether = -4;         // Back inside the band by this much.
  static constexpr float levelOnlyPitch = 60;        // Steeper, a bank means nothing: pitch only.
  static constexpr float mostG = 3;                  // Acceleration over the ground no aircraft here has.
  static constexpr uint32_t settleMs = 3000, holdMs = 5000, clearMs = 3000;
  static constexpr uint32_t sayMs = 8000;            // Said for this long, once, in flight.
  static constexpr uint32_t weekMs = 604800000;

  // From the GPS, smoothed: the bank of a coordinated turn and the path's angle. NAN when unknown.
  float bank = NAN, path = NAN;
  // While checking: the shown bank (less the ball) minus the GPS's, and how far the shown pitch is
  // outside its band around the path. NAN otherwise.
  float bankError = NAN, pitchError = NAN;
  bool checking = false;    // Both sides settled: the comparison is being made.
  bool apart = false;       // Grossly apart now.
  bool disagree = false;    // Apart for 5 s; ends after 3 s together, or on the ground.
  uint32_t disagreeAt = 0;  // When it began, for the caution. 0 when not disagreeing.

  void reset() { *this = GpsAttitude{}; }

  // Once a frame. `dt` is the time since the last call, seconds.
  void update(const GpsAttitudeInputs& in, uint32_t now, float dt) {
    using namespace gpsattitude;
    uint32_t stamp = now ? now : 1;
    if (!in.flying) {
      reset();
      return;
    }
    // The GPS side, once for each new solution.
    bool usable = in.gps && in.groundKt >= minGroundKt && isfinite(in.trackDeg) && isfinite(in.climbFpm);
    if (!usable) {
      forgetGps();
    } else if (in.solutions != solutions) {
      solutions = in.solutions;
      float ground = in.groundKt * knot, track = in.trackDeg / degrees;
      float north = ground * cosf(track), east = ground * sinf(track), up = in.climbFpm * fpm;
      uint32_t step = (in.epochMs + weekMs - epoch) % weekMs;
      // The same velocity again, to the last millimetre a second, is a receiver that has stopped
      // measuring it, not an aircraft that has.
      bool frozen = previous && in.groundKt == lastKt && in.trackDeg == lastTrack && in.climbFpm == lastClimb;
      bool paired = previous && !frozen && step >= 50 && step <= 1000;
      float dts = step * .001f, rise = paired ? (up - lastUp) / dts : NAN;
      float side = paired ? sidewaysAcceleration(lastNorth, lastEast, north, east, dts) : NAN;
      // More than an aircraft can pull is a break in the velocity (a glitch, or the simulator moved),
      // not a turn: start again rather than smooth it in.
      if (!(fabsf(side) <= mostG * gravity && fabsf(rise) <= mostG * gravity)) {
        smoothed = false;
        gpsSince = 0;
        bank = path = NAN;
      } else {
        float angle = flightPathAngle(up, ground);
        if (!smoothed) {
          sideways = side;
          upward = rise;
          path = angle;
          smoothed = true;
          gpsSince = stamp;
        } else {
          float k = 1 - expf(-dts / smoothS);
          sideways += k * (side - sideways);
          upward += k * (rise - upward);
          path += k * (angle - path);
        }
        bank = coordinatedBank(sideways, upward);
      }
      previous = true;
      epoch = in.epochMs;
      lastNorth = north;
      lastEast = east;
      lastUp = up;
      lastKt = in.groundKt;
      lastTrack = in.trackDeg;
      lastClimb = in.climbFpm;
    }
    // The shown side, every frame, a little slower to match the GPS's lag.
    if (!isfinite(in.bank) || !isfinite(in.pitch)) {
      shownSince = 0;
    } else {
      float level = wrapped(in.bank - in.slipDeg);
      if (!shownSince) {
        shownBank = level;
        shownPitch = in.pitch;
        shownSince = stamp;
      } else if (dt > 0) {
        float k = 1 - expf(-dt / (smoothS + lagS));
        shownBank = wrapped(shownBank + k * wrapped(level - shownBank));
        shownPitch += k * (in.pitch - shownPitch);
      }
    }
    checking = shownSince && gpsSince && isfinite(path) && now - shownSince >= settleMs &&
               now - gpsSince >= settleMs;
    if (!checking) {
      apart = false;
      apartSince = togetherSince = 0;
      bankError = pitchError = NAN;
      return;
    }
    bankError = isfinite(bank) && fabsf(shownPitch) < levelOnlyPitch ? wrapped(shownBank - bank) : NAN;
    pitchError = pitchOutside(shownPitch, path);
    apart = (isfinite(bankError) && fabsf(bankError) > (apart ? bankTogether : bankApart)) ||
            pitchError > (apart ? pitchTogether : 0);
    if (apart) {
      togetherSince = 0;
      if (!apartSince) apartSince = stamp;
      if (!disagree && now - apartSince >= holdMs) {
        disagree = true;
        disagreeAt = stamp;
      }
    } else {
      apartSince = 0;
      if (disagree && !togetherSince) togetherSince = stamp;
      if (disagree && now - togetherSince >= clearMs) {
        disagree = false;
        disagreeAt = togetherSince = 0;
      }
    }
  }

 private:
  // The GPS side: the last solution, and the smoothed accelerations since the first pair.
  bool previous = false, smoothed = false;
  uint32_t solutions = 0, epoch = 0, gpsSince = 0;
  float lastNorth = 0, lastEast = 0, lastUp = 0, lastKt = 0, lastTrack = 0, lastClimb = 0;
  float sideways = 0, upward = 0;
  // The shown side, smoothed.
  uint32_t shownSince = 0;
  float shownBank = 0, shownPitch = 0;
  uint32_t apartSince = 0, togetherSince = 0;

  void forgetGps() {
    previous = smoothed = false;
    gpsSince = 0;
    bank = path = NAN;
  }
};
