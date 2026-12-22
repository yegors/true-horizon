#pragma once
#include <math.h>
#include <stdint.h>

// The take-off's time and the pilot's timer, for the clock on the flight display (docs/systems/flight-display.md,
// "The clock"). Times are the panel's milliseconds; the clock puts them on UTC.

// When the aircraft took off and when it landed: a run from a standstill or a taxi to flying speed. It is armed
// once the speeds have held under taxi speed (30 kt) for 10 s, so a panel started in the air, or a simulator
// scene that starts flying, records no take-off it did not see. Armed, the take-off is the moment the faster of
// the airspeed and the groundspeed went over the flying speed (AirGround::flyingKt, 10 % under the stall with
// landing flap), once it has stayed over it for 2 s: a gust on the line is not a take-off. The flight ends when
// the speeds are back under taxi speed for 10 s, and it is timed to when they last went under the flying speed
// less 5 kt (AirGround's margin), the touchdown and not the end of the taxi. A touch-and-go, which never slows
// to a taxi, is one flight. Neither a landing nor the arming is taken while the airborne state (AirGround,
// PanelAlerts.h), which has the height, says airborne: with the pod not aboard the speed is the groundspeed
// alone, and a slow aircraft into a strong wind can hold it under taxi speed in the air.
//
// Driving (drivingMode, PanelState.h), by the GPS alone: armed by 5 s standing (under 3 kt), the take-off is the
// moment the car went over 5 kt, once it has held 2 s. It ends only after 5 minutes standing, a car parked and
// not one at a light, timed to when it stopped.
//
// Changing between the two starts again, as does anything that moves the aircraft somewhere else (simJumped,
// sourceChanged in AirFeed.h). The simulator, flying where no take-off was seen, is given one (simulated).
struct TakeoffWatch {
  static constexpr float taxiKt = 30, landingMarginKt = 5, standKt = 3, movingKt = 5;
  static constexpr uint32_t armMs = 10000, holdMs = 2000, carArmMs = 5000, parkedMs = 300000;
  bool driving = false;
  bool armed = false, flying = false;
  bool seenSlow = false;  // Under taxi speed on the ground for 2 s at some time since the last start again.
  uint32_t takeoffAt = 0, landedAt = 0;  // 0: none.
  uint32_t slowSince = 0, fastSince = 0, belowSince = 0;

  bool known() const { return takeoffAt != 0; }
  // When a condition began, kept while it holds: 0 while it does not. Never later than `now`, nor 0 while it holds.
  static void since(uint32_t& at, bool holds, uint32_t now) { at = holds ? (at ? at : (now ? now : 1)) : 0; }
  // How long the flight has lasted: running while flying, held once landed. 0 before a take-off.
  uint32_t elapsedMs(uint32_t now) const {
    if (!takeoffAt) return 0;
    return (flying ? now : landedAt) - takeoffAt;
  }
  // The simulator, flying with no take-off seen (a scene that starts in the air): a take-off `agoMs` before `now`,
  // so the clock has one to show. Nothing once a take-off is known, driving, or once the speeds have been under
  // taxi speed since the start: a run from a standstill is a take-off to be seen, not made up. Before `agoMs` has
  // passed since power-on (the browser's clock starts near nothing) the time wraps, as the subtraction of two
  // times does; only 0, which is none, is kept clear of.
  void simulated(uint32_t agoMs, uint32_t now) {
    if (takeoffAt || driving || seenSlow) return;
    flying = true;
    armed = false;
    takeoffAt = now - agoMs;
    if (!takeoffAt) takeoffAt = 1;
    landedAt = belowSince = fastSince = 0;
  }
  // Speeds in knots, NAN for one not known. `flyingKt`: AirGround's flying speed. `airborne`: the airborne state
  // says so.
  void update(float iasKt, float gsKt, float flyingKt, bool car, bool airborne, uint32_t now) {
    if (car != driving) {
      *this = TakeoffWatch{};
      driving = car;
    }
    if (driving) iasKt = NAN;  // A car's airspeed is the wind's as much as its own.
    bool anySpeed = isfinite(iasKt) || isfinite(gsKt);
    if (!anySpeed) {  // Nothing to judge by: what was being watched for starts again.
      slowSince = fastSince = 0;
      return;
    }
    float fastest = fmaxf(isfinite(iasKt) ? iasKt : 0, isfinite(gsKt) ? gsKt : 0);
    float slowKt = driving ? standKt : taxiKt;
    float fastKt = driving ? movingKt : fmaxf(flyingKt, taxiKt + landingMarginKt);
    float belowKt = driving ? standKt : fastKt - landingMarginKt;
    uint32_t settle = driving ? (flying ? parkedMs : carArmMs) : armMs;
    // Slow counts only off the ground by the airborne state: slow in the air is no taxi, and its seconds there do
    // not count toward one.
    bool slow = fastest < slowKt && !airborne;
    since(slowSince, slow, now);
    if (slowSince && now - slowSince >= holdMs) seenSlow = true;  // Not one stale reading at a change of source.
    bool settled = slowSince && now - slowSince >= settle;
    if (flying) {
      since(belowSince, fastest <= belowKt && !airborne, now);  // On the ground: the touchdown, not a slow approach.
      if (settled) {
        flying = false;
        landedAt = belowSince ? belowSince : slowSince;
        armed = true;
        fastSince = 0;
      }
      return;
    }
    if (settled) armed = true;
    since(fastSince, armed && fastest > fastKt, now);
    if (fastSince && now - fastSince >= holdMs) {
      flying = true;
      armed = false;
      takeoffAt = fastSince;
      landedAt = belowSince = 0;
    }
  }
};

// The pilot's timer: a tap starts it, a tap stops it, and two taps in quick succession set it back to nothing.
// Each tap acts as it lands, so the first of two starts or stops it for the moment before the second clears it.
// A second touch within 80 ms of the first is the same finger bouncing on the glass, not a second tap: it does
// nothing, so one tap never stops the timer and clears it. The 80 ms is provisional, under a deliberate double
// tap's interval.
struct StopWatch {
  static constexpr uint32_t bounceMs = 80;
  bool running = false, tapped = false;
  uint32_t startedAt = 0, heldMs = 0, tapAt = 0;

  uint32_t ms(uint32_t now) const { return heldMs + (running ? now - startedAt : 0); }
  // `doubleMs`: two taps closer than this are the reset (doubleTapMs, PanelActions.h).
  void tap(uint32_t now, uint32_t doubleMs) {
    if (tapped && now - tapAt < bounceMs) return;
    if (tapped && now - tapAt < doubleMs) {
      *this = StopWatch{};
      return;
    }
    tapped = true;
    tapAt = now;
    if (running) {
      heldMs += now - startedAt;
      running = false;
    } else {
      running = true;
      startedAt = now;
    }
  }
};
