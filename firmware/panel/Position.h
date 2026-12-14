#pragma once
#include <math.h>
#include <stdint.h>

// Where the aircraft is, from the best source on hand, and how sure the panel is of it.
//   GPS   A fix now.
//   LAST  No fix, on the ground. The aircraft is where it was last seen: where the GPS left it
//         a moment ago, or where it was parked when the panel was switched off.
//   DR    No fix, flying. Dead reckoning from where the fix was lost, on the compass heading
//         and true airspeed, corrected by the wind measured while the GPS was still there.
//         Without a heading or an airspeed it carries on along the last GPS track at the last
//         groundspeed. It gives up after 20 minutes, as a certified navigator does.
//   NONE  Nothing to start from, or dead reckoning ran out.
// The uncertainty starts at the receiver's own figure and grows with every minute of dead
// reckoning, faster without a wind or a compass. Each use of the position decides which
// sources it takes: the synthetic view GPS and LAST, navigation all three, terrain alerts GPS.
enum class PositionSource : uint8_t { None, Gps, Last, DeadReckoning };

struct PositionInputs {
  bool fix = false;
  double latitude = 0, longitude = 0;
  float accuracyM = NAN;                  // The receiver's horizontal estimate.
  float groundKt = NAN, trackTrue = NAN;  // Track NAN when the GPS has none (stopped, or slow).
  float tasKt = NAN;                      // True airspeed. NAN without one.
  float climbFpm = NAN;                   // The GPS's vertical speed, up. NAN without one.
  float headingTrue = NAN;                // NAN without a heading that points at north.
  bool remembered = false;                // The position kept from before power-off.
  double rememberedLatitude = 0, rememberedLongitude = 0;
};

struct PositionKeeper {
  static constexpr float flyingKt = 45, landedKt = 30;
  static constexpr uint32_t reckonLimitMs = 20 * 60000UL;
  PositionSource source = PositionSource::None;
  bool placed = false;  // latitude and longitude mean something, whatever the source.
  double latitude = 0, longitude = 0;
  float uncertaintyNm = NAN;
  float trackTrue = NAN, groundKt = NAN;  // From the GPS, or the dead-reckoned ones. NAN on the ground.
  bool flying = false;    // From airspeed, or the GPS groundspeed without one. Held through dropouts.
  bool onHeading = false;  // Dead reckoning on the compass and airspeed, not the last track.
  bool expired = false;    // Dead reckoning ran its 20 minutes: no more until a fix or a landing.
  uint32_t since = 0, updatedAt = 0;
  // The wind: what the GPS saw over the ground less what the air data says through the air.
  float windNorthKt = 0, windEastKt = 0, windSeconds = 0;
  float lastGroundKt = NAN, lastTrack = NAN;
  // The true airspeed measured less the one the GPS's ground vector and the wind make: how far out the
  // airspeed is (an iced or blocked pitot). NAN until the wind is known, and without a fix or an airspeed.
  float airspeedGapKt = NAN;
  float gapSeconds = 0;  // How long the gap has been too wide to learn the wind from.

  bool windKnown() const { return windSeconds >= 20; }
  // Wind direction (from, true) and speed. NAN until known.
  float windFrom() const {
    return windKnown() ? fmodf(atan2f(-windEastKt, -windNorthKt) * 57.29578f + 360, 360) : NAN;
  }
  float windKt() const { return windKnown() ? hypotf(windNorthKt, windEastKt) : NAN; }
  // Minutes in the present source.
  float minutes(uint32_t now) const { return since ? (now - since) / 60000.f : 0; }

  void update(const PositionInputs& in, uint32_t now) {
    float dt = updatedAt ? (now - updatedAt) * .001f : 0;
    if (dt > 5) dt = 5;  // A stall longer than that loses distance rather than jumping.
    updatedAt = now ? now : 1;
    if (!in.fix) airspeedGapKt = NAN;
    float speed = isfinite(in.tasKt) ? in.tasKt : in.fix ? in.groundKt : NAN;
    if (speed >= flyingKt)
      flying = true;
    else if (speed < landedKt)
      flying = false;  // With neither, flying stays as it was.

    if (in.fix) {
      expired = false;
      learnWind(in, dt);
      enter(PositionSource::Gps, now);
      placed = true;
      latitude = in.latitude;
      longitude = in.longitude;
      uncertaintyNm = (isfinite(in.accuracyM) ? fmaxf(in.accuracyM, 1) : 10) / 1852;
      trackTrue = in.trackTrue;
      groundKt = in.groundKt;
      if (isfinite(in.trackTrue) && isfinite(in.groundKt)) lastTrack = in.trackTrue;
      if (isfinite(in.groundKt)) lastGroundKt = in.groundKt;
      return;
    }
    if (!placed) {
      if (!in.remembered) {
        enter(PositionSource::None, now);
        trackTrue = groundKt = NAN;
        return;
      }
      placed = true;
      latitude = in.rememberedLatitude;
      longitude = in.rememberedLongitude;
      uncertaintyNm = .03f;  // About where it stopped; the store follows it to within 50 m.
      lastGroundKt = 0;
    }
    if (!flying) {
      expired = false;
      enter(PositionSource::Last, now);
      trackTrue = groundKt = NAN;
      return;
    }
    if (source == PositionSource::DeadReckoning && now - since >= reckonLimitMs) expired = true;
    if (expired) {
      enter(PositionSource::None, now);
      trackTrue = groundKt = NAN;
      return;
    }
    // The velocity to carry the position on with, and how fast its error grows.
    float north, east, errorKt;
    onHeading = isfinite(in.tasKt) && isfinite(in.headingTrue);
    if (onHeading) {
      float h = in.headingTrue * .017453293f;
      north = in.tasKt * cosf(h);
      east = in.tasKt * sinf(h);
      if (windKnown()) {
        north += windNorthKt;
        east += windEastKt;
        errorKt = 4 + .04f * in.tasKt;  // The wind changes, the compass is a few degrees out.
      } else
        errorKt = 20;  // A typical wind, unaccounted for.
    } else if (isfinite(lastTrack) && isfinite(lastGroundKt)) {
      float t = lastTrack * .017453293f;
      north = lastGroundKt * cosf(t);
      east = lastGroundKt * sinf(t);
      errorKt = 5 + .25f * lastGroundKt;  // Any turn since is unseen.
    } else {
      enter(PositionSource::None, now);  // Flying, but nothing says which way.
      trackTrue = groundKt = NAN;
      return;
    }
    enter(PositionSource::DeadReckoning, now);
    latitude += north * dt / 216000;  // Knots for dt seconds, in degrees: a minute of arc is a mile.
    longitude += east * dt / (216000 * cos(latitude * .017453292519943295));
    longitude = remainder(longitude, 360.0);
    uncertaintyNm += errorKt * dt / 3600;
    groundKt = hypotf(north, east);
    trackTrue = fmodf(atan2f(east, north) * 57.29578f + 360, 360);
  }

 private:
  void enter(PositionSource s, uint32_t now) {
    if (s == source) return;
    source = s;
    since = now ? now : 1;
  }
  void learnWind(const PositionInputs& in, float dt) {
    airspeedGapKt = NAN;
    if (windKnown() && in.fix && isfinite(in.trackTrue) && in.groundKt >= 40 && isfinite(in.tasKt)) {
      // The airflow is the aircraft's whole velocity less the wind's, the vertical part too: judged by the
      // horizontal part alone, a dive at 16,000 fpm left 160 kt of airspeed unexplained, IAS DISAGREE doubted
      // a right pitot at 206 kt, and OVERSPEED came 8 s late.
      float t = in.trackTrue * .017453293f, upKt = isfinite(in.climbFpm) ? in.climbFpm / 101.27f : 0;
      airspeedGapKt = in.tasKt - sqrtf(sq(in.groundKt * cosf(t) - windNorthKt) +
                                       sq(in.groundKt * sinf(t) - windEastKt) + sq(upKt));
    }
    // An airspeed 15 kt out is not learned as wind: it is the airspeed. For three minutes; a wind that has
    // truly changed that much is learned after them.
    bool wide = fabsf(airspeedGapKt) > 15;
    gapSeconds = wide ? gapSeconds + fmaxf(dt, 0) : 0;
    if (wide && gapSeconds < 180) return;
    if (!(dt > 0) || !isfinite(in.trackTrue) || !(in.groundKt >= 40) || !(in.tasKt >= 40) || !isfinite(in.headingTrue))
      return;
    // The airflow's level part: climbing or diving, some of the airspeed is up or down, not along the ground.
    float upKt = isfinite(in.climbFpm) ? in.climbFpm / 101.27f : 0,
          levelKt = sqrtf(fmaxf(0, sq(in.tasKt) - sq(upKt)));
    float t = in.trackTrue * .017453293f, h = in.headingTrue * .017453293f;
    float north = in.groundKt * cosf(t) - levelKt * cosf(h), east = in.groundKt * sinf(t) - levelKt * sinf(h);
    if (hypotf(north, east) > 80) return;  // A heading this far out is not wind.
    // Averaged at first, then following the wind over about a minute.
    float k = windSeconds < 20 ? dt / (windSeconds + dt) : fminf(1, dt / 60);
    windNorthKt += (north - windNorthKt) * k;
    windEastKt += (east - windEastKt) * k;
    windSeconds += dt;
  }
};
