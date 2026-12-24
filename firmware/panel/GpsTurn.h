#pragma once
#include "GpsAttitude.h"

// The turn, from GPS velocity alone: what is left to show when no source of attitude is. It is not an attitude.
// It knows which way the path is turning and how fast, and what bank a coordinated turn like it has. It does not
// know the pitch, nor a bank with no turn in it (a slip), and it is about a second behind. So it is drawn as a
// turn indicator is, a bar from a centre, never as a horizon, and the bank in words, to 5 degrees.
//
// A light aircraft can be kept upright by one. In the University of Illinois tests of 1954 that the 178 seconds
// come from, pilots with no instrument training were taught to keep the turn needle centred as part of a short
// drill, and flew out of the cloud in 59 of 60 trials.
//
// Smoothed over 0.6 s, less than GpsAttitude's second, which judges and can wait: a pilot follows this one.
struct GpsTurn {
  static constexpr float smoothS = .6f, stillDps = .4f, minGroundKt = 40;
  static constexpr uint32_t lastsMs = 1500;
  float rateDps = NAN;  // Of the track, right positive. NAN when there is none to give.
  float bankDeg = NAN;  // Of a coordinated turn with it, right positive.

  void reset() { *this = GpsTurn{}; }
  void update(const GpsAttitudeInputs& in, uint32_t now) {
    using namespace gpsattitude;
    bool usable = in.gps && in.flying && in.groundKt >= minGroundKt && isfinite(in.trackDeg) && isfinite(in.climbFpm);
    if (!usable || (heardAt && now - heardAt > lastsMs)) {
      rateDps = bankDeg = NAN;
      if (!usable) {
        heardAt = 0;
        return;
      }
      heardAt = 0;
    }
    if (in.solutions == solutions && heardAt) return;
    float ground = in.groundKt * knot, track = in.trackDeg / degrees;
    float north = ground * cosf(track), east = ground * sinf(track), up = in.climbFpm * fpm;
    uint32_t step = (in.epochMs + GpsAttitude::weekMs - epoch) % GpsAttitude::weekMs;
    bool repeated = in.groundKt == lastKt && in.trackDeg == lastTrack && in.climbFpm == lastClimb;
    if (heardAt && step >= 50 && step <= 1000 && !repeated) {
      float dt = step * .001f, side = sidewaysAcceleration(lastNorth, lastEast, north, east, dt), rise = (up - lastUp) / dt;
      if (fabsf(side) <= GpsAttitude::mostG * gravity && fabsf(rise) <= GpsAttitude::mostG * gravity) {
        float k = isfinite(rateDps) ? 1 - expf(-dt / smoothS) : 1;
        sideways += k * (side - sideways), upward += k * (rise - upward);
        rateDps = sideways / ground * degrees;
        bankDeg = coordinatedBank(sideways, upward);
      } else {
        rateDps = bankDeg = NAN;
      }
    }
    if (repeated && heardAt) return;  // A receiver that has stopped measuring runs out.
    solutions = in.solutions, epoch = in.epochMs;
    lastNorth = north, lastEast = east, lastUp = up;
    lastKt = in.groundKt, lastTrack = in.trackDeg, lastClimb = in.climbFpm;
    heardAt = now ? now : 1;
  }
  bool known() const { return isfinite(rateDps) && isfinite(bankDeg); }
  bool turning() const { return known() && fabsf(rateDps) >= stillDps; }

 private:
  uint32_t solutions = 0, epoch = 0, heardAt = 0;
  float lastNorth = 0, lastEast = 0, lastUp = 0, lastKt = NAN, lastTrack = NAN, lastClimb = NAN;
  float sideways = 0, upward = 0;
};
