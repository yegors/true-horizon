#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include "FlightDirector.h"

// What the flight director's picture says about how the pilot is doing, settled once a frame.
// Attention discipline: green, glow and sound only for an achievement that has held, with a
// wider band to lose it than to win it, so a target sitting on the edge never flickers.
//
// One tracker per target follows its journey: set, flown, captured. A capture is a target held
// inside its tolerance, steady, for a dwell. A big change (5 degrees, 100 ft, 0.2 NM, 10 kt) that is
// captured earns the chime and a report of how it went: clean, or by how much it went past, and how
// long it took. The display shows no words for it: the head turning green says it.
struct CaptureTracker {
  enum Kind : uint8_t { HeadingKind, AltitudeKind, NavKind, SpeedKind };
  struct Limits {
    float enter, exit;   // Captured inside `enter` while steady; lost past `exit`.
    uint32_t dwellMs;
    float big;           // A change at least this big earns the chime and the report.
    float unlock;        // A change bigger than this is a new journey.
    float clean;         // Went past by no more than this: clean.
  };
  static Limits limits(Kind k) {
    return k == HeadingKind ? Limits{2.5f, 5, 1000, 5, 3, 1.5f}
         : k == AltitudeKind ? Limits{30, 70, 1000, 100, 50, 20}
         : k == SpeedKind    ? Limits{3, 6, 1000, 10, 5, 2}
                             : Limits{.06f, .15f, 2000, .2f, .1f, .03f};
  }
  Kind kind;
  bool active = false;   // On the way to a new target.
  bool locked = true;    // Captured and still inside the wider band.
  bool big = false, crossed = false;
  int8_t direction = 0;  // The sign of the error when the journey began.
  float over = 0;        // Furthest past the target since it was crossed.
  float span = 0;        // The size of the change, for the card's progress line.
  float error = 0;
  float lit = 1;         // 0..1, how green the target is: fades in and out.
  uint32_t startedAt = 0, since = 0, lockedAt = 0;
  uint32_t reportAt = 0;  // When the report was written, 0 when there is none.
  char report[32] = "";

  explicit CaptureTracker(Kind k) : kind(k) {}
  void reset(bool captured) {
    active = crossed = false;
    locked = captured;
    lit = captured ? 1 : 0;
    since = lockedAt = reportAt = 0;
  }
  void begin(float err, uint32_t now) {
    Limits l = limits(kind);
    active = true;
    crossed = false;
    over = 0;
    since = 0;
    startedAt = now ? now : 1;
    direction = err > 0 ? 1 : err < 0 ? -1 : 0;
    span = fabsf(err);
    error = err;
    big = span >= l.big;
    if (span > l.unlock) locked = false;
    reportAt = 0;
  }
  // True on a big capture: the moment for the chime.
  bool step(float err, bool steady, float dt, uint32_t now) {
    Limits l = limits(kind);
    bool earned = false;
    error = err;
    float size = fabsf(err);
    if (active) {
      if (!crossed && direction && (err > 0 ? 1 : err < 0 ? -1 : 0) == -direction) crossed = true;
      if (crossed && size > over) over = size;
      if (size < l.enter && steady) {
        if (!since) since = now ? now : 1;
        if (now - since >= l.dwellMs) {
          active = false;
          locked = true;
          lockedAt = now ? now : 1;
          since = 0;
          if (big) {
            writeReport(now);
            earned = true;
          }
        }
      } else
        since = 0;
    } else if (locked && size > l.exit)
      locked = false;
    else if (!locked && size < l.enter && steady) {
      locked = true;
      lockedAt = now ? now : 1;
    }
    lit = fmaxf(0, fminf(1, lit + (locked ? dt / .35f : -dt / .5f)));
    return earned;
  }
  // 0..1 along the way to the target, for the card's progress line.
  float progress() const { return span > 0 ? fmaxf(0, fminf(1, 1 - fabsf(error) / span)) : 0; }
  bool reporting(uint32_t now) const { return reportAt && now - reportAt < 5000; }

  void writeReport(uint32_t now) {
    Limits l = limits(kind);
    unsigned seconds = (now - startedAt + 500) / 1000;
    char how[20];
    if (over <= l.clean)
      snprintf(how, sizeof(how), "Clean");
    else if (kind == HeadingKind)
      snprintf(how, sizeof(how), "Overshoot %d\xC2\xB0", int(lroundf(over)));
    else if (kind == AltitudeKind)
      snprintf(how, sizeof(how), "Overshoot %d ft", int(lroundf(over / 10)) * 10);
    else if (kind == SpeedKind)
      snprintf(how, sizeof(how), "Overshoot %d kt", int(lroundf(over)));
    else
      snprintf(how, sizeof(how), "Overshoot %.2f NM", over);
    snprintf(report, sizeof(report), "%s \xC2\xB7 %u:%02u", how, seconds / 60 % 100, seconds % 60);
    reportAt = now ? now : 1;
  }
};

// The bars meet the wings: inside the tolerance for a moment they dock, drawn on the symbol
// with a bloom, and stay docked until the error is twice as large.
struct BarDock {
  bool on = true;
  uint32_t since = 0, at = 0;  // `at`: when they last docked, for the bloom.
  float amount = 1;            // 0..1, eased toward docked.
  float bank = 0, pitch = 0;   // The errors drawn, eased so the bars glide.
  void reset() { *this = BarDock{}; }
  void step(float bankError, float pitchError, float dt, uint32_t now) {
    bankError = fmaxf(-30, fminf(30, bankError));
    pitchError = fmaxf(-12, fminf(12, pitchError));
    bool inside = fabsf(bankError) < 2.5f && fabsf(pitchError) < 1;
    bool outside = fabsf(bankError) > 5 || fabsf(pitchError) > 2;
    if (!on) {
      if (inside) {
        if (!since) since = now ? now : 1;
        if (now - since > 400) {
          on = true;
          at = now ? now : 1;
          since = 0;
        }
      } else
        since = 0;
    } else if (outside) {
      on = false;
      since = 0;
    }
    amount = fmaxf(0, fminf(1, amount + (on ? dt / .15f : -dt / .2f)));
    float k = fminf(1, dt / .12f);
    bank += (bankError - bank) * k;
    pitch += (pitchError - pitch) * k;
  }
};

// Flying what was set. Each target held turns its own reading green (the speed box, the heading box, the
// altitude box), settling in with a soft glow the moment it is won; all three held at once is a moment of its
// own, and they stay linked for as long as it lasts. Fed once a frame with how green each head is (0 for one
// not turning green: nothing set, a mode lost, PATH) and whether anything is wrong (a caution, a warning, an
// escape), which takes every reward away. A target is won when its green starts to rise after a second or more
// of none, the frame its tracker captures it: one set where the aircraft already is goes green at once and
// earns nothing, nor does one won back after a moment's slip, or after a frame of missing data that reset its
// tracker. Two won within a moment of each other count together. The phone works out each settling
// from the same figures (Instruments.kt); the linking and its moment it is sent (Flight's `heldLinked`,
// `heldMoments`).
struct HeldCue {
  enum Axis : uint8_t { Speed, Heading, Altitude };
  static constexpr float held = .8f;          // A head this green is held.
  static constexpr uint32_t apartMs = 20000;  // The three apart this long before their moment is earned again.
  float was[3] = {0, 0, 0};
  float iceFor[3] = {10, 10, 10};     // Seconds each has had no green.
  uint32_t settledAt[3] = {0, 0, 0};  // When each was last won, for its glow.
  float lit[3] = {0, 0, 0};           // How green each reading is: its head's, while nothing is wrong.
  float quiet = 0;                    // 0..1, the rewards stepping back while something is wrong.
  float linked = 0;                   // 0..1, all three held and nothing wrong.
  bool together = false;              // All three held now.
  uint32_t togetherAt = 0;            // The last frame all three were held, 0 never.
  uint32_t momentAt = 0;              // The last time all three were won together.
  uint8_t moments = 0;                // Goes up by one at each.

  void reset() { *this = HeldCue{}; }
  // Won: green rising after a second of none, not set green at once.
  static bool won(float was, float iceFor, float now) { return was <= 0 && iceFor >= 1 && now > 0 && now < held; }
  // Held, for the moment: green enough, or won a moment ago and on its way.
  bool holding(int i, float l, uint32_t now) const { return l >= held || (l > 0 && settledAt[i] && now - settledAt[i] < 600); }
  // True at the moment all three are won together: the last of them won while the other two are held.
  bool step(const float heads[3], bool wrong, float dt, uint32_t now) {
    uint32_t stamp = now ? now : 1;
    bool moment = false, all = true;
    float l[3];
    for (int i = 0; i < 3; i++) l[i] = fmaxf(0, fminf(1, heads[i]));
    quiet = fmaxf(0, fminf(1, quiet + (wrong ? dt / .2f : -dt / .6f)));
    for (int i = 0; i < 3; i++) {
      if (won(was[i], iceFor[i], l[i]) && !wrong) {
        settledAt[i] = stamp;
        int a = (i + 1) % 3, b = (i + 2) % 3;
        if (holding(a, l[a], now) && holding(b, l[b], now) && (!togetherAt || now - togetherAt >= apartMs) &&
            (!momentAt || now - momentAt >= apartMs))
          moment = true;
      }
      iceFor[i] = l[i] <= 0 ? fminf(10, iceFor[i] + dt) : 0;
      was[i] = l[i];
      lit[i] = l[i] * (1 - quiet);
      all = all && l[i] >= held;
    }
    together = all;
    if (all) togetherAt = stamp;
    if (moment) {
      momentAt = stamp;
      moments++;
    }
    linked = fmaxf(0, fminf(1, linked + (all && !wrong ? dt / .6f : -dt / .4f)));
    return moment;
  }
  // 0..1: a reading settling in, gone in about a second.
  float settling(int axis, uint32_t now) const {
    if (!settledAt[axis] || now - settledAt[axis] >= 1500) return 0;
    return expf(-float(now - settledAt[axis]) / 380) * (1 - quiet);
  }
  // 0..1: the moment all three were won, one bloom across the three readings and their heads, gone in about
  // two seconds; at once if one is lost or something goes wrong.
  float bloom(uint32_t now) const {
    if (!momentAt || now - momentAt >= 2600 || (!together && now - momentAt > 600)) return 0;
    float t = float(now - momentAt);  // Up in 150 ms, then dying away.
    return (t < 150 ? t / 150 : expf(-(t - 150) / 700)) * (1 - quiet);
  }
};

// The time to a selected target being closed on: the altitude at the vertical speed, the heading at the rate of
// turn. Written beside its rate (FlightScreen.h), and only while it is a time worth reading: the rate is real
// and toward the target, the target is flown to at a held rate rather than eased onto (the caller says), and
// nothing is wrong. Easing on, the rate falls with what is left, so what is left over the rate stops counting
// down: no time is better than one that sits still. Under 2.5 s or past half an hour it goes.
// It must never jitter. The estimate runs down with the clock between readings and is drawn toward each new
// reading over a second and a half, so a rate that wobbles moves it little; what is written changes only when
// the estimate leaves it by three quarters of a step: whole seconds under a minute, five above. Each limit
// has a margin, so a figure on one does not flicker. The phone keeps its own from the same readings
// (Instruments.kt's TimeToGo), held to the same rules.
struct TimeToGo {
  static constexpr float firstSeconds = 4, lastSeconds = 2.5f, firstMost = 1800, lastMost = 1980;
  float seconds = NAN;  // The estimate, NAN while there is none.
  int shown = 0;        // What is written, in seconds.
  bool on = false;
  float presence = 0;   // 0..1, fading in and out.
  void reset() { *this = TimeToGo{}; }
  // `toGo` what is left and `rate` how fast it changes a second, the same sign when closing. A rate under
  // `start` does not bring the time, and one under `keep` takes it away. `flown`: the target is being flown to
  // at a held rate, and nothing is wrong.
  void step(bool flown, float toGo, float rate, float start, float keep, float dt) {
    bool closing = flown && isfinite(toGo) && isfinite(rate) && toGo * rate > 0 && fabsf(rate) >= (on ? keep : start);
    if (!closing) {
      on = false;
      seconds = NAN;
    } else {
      float raw = toGo / rate;
      if (isfinite(seconds)) {
        seconds -= dt;
        seconds += (raw - seconds) * fminf(1, dt / 1.5f);
      } else
        seconds = raw;
      bool was = on;
      on = on ? seconds >= lastSeconds && seconds <= lastMost : seconds >= firstSeconds && seconds <= firstMost;
      if (on) {
        int step = seconds < 59.5f ? 1 : 5;
        if (!was || fabsf(seconds - shown) > step * .75f) shown = int(lroundf(seconds / step)) * step;
      }
    }
    presence = fmaxf(0, fminf(1, presence + (on ? dt : -dt) / .3f));
  }
};

struct GuidanceCue {
  // FLC and V/S have no throttle to move: the pilot is told when the power is wrong.
  enum Power : uint8_t { PowerRight, AddPower, ReducePower };
  CaptureTracker heading{CaptureTracker::HeadingKind}, altitude{CaptureTracker::AltitudeKind},
      nav{CaptureTracker::NavKind}, speed{CaptureTracker::SpeedKind};
  BarDock dock;
  float presence = 0;  // 0..1, the director's things fading in and out.
  Power power = PowerRight;
  uint32_t powerSince = 0;
  bool wasOn = false;
  float lastHeading = NAN, lastSpeed = NAN;
  int lastAltitude = 0;
  uint8_t lastLateral = FlightDirector::NoLateral, lastVertical = FlightDirector::NoVertical;

  static float wrap(float d) { return remainderf(d, 360); }
  // A target just set where the aircraft already is: held at once, nothing to reach. Else the journey begins.
  static void arm(CaptureTracker& t, float error, uint32_t now) {
    bool there = fabsf(error) < CaptureTracker::limits(t.kind).enter;
    t.reset(there);
    if (!there) t.begin(error, now);
  }
  // `turnRate` is the filtered rate from the heading strip. True on a big capture.
  bool step(const FlightDirector& fd, const FdInputs& in, float turnRate, float dt, uint32_t now) {
    bool earned = false;
    // In an escape from the ground ahead nothing selected is flown, so nothing selected reads as held: each
    // head is ice until the escape is over, and is held again then without a chime. The HDG head stayed green
    // through the start of a half turn away from it.
    bool escaping = fd.escaping();
    // The selected speed is a target whether or not the director has an axis set: within 3 kt for a second.
    float speedError = fd.speedSet() && isfinite(in.iasKt) && !escaping ? fd.selectedSpeed - in.iasKt : NAN;
    if (!isfinite(speedError))
      speed.reset(false);
    else {
      if (!isfinite(lastSpeed)) arm(speed, speedError, now);
      else if (fd.selectedSpeed != lastSpeed) speed.begin(speedError, now);
      earned |= speed.step(speedError, true, dt, now);
    }
    lastSpeed = isfinite(speedError) ? fd.selectedSpeed : NAN;

    presence = fmaxf(0, fminf(1, presence + (fd.on ? dt : -dt) / .25f));
    if (!fd.on) {
      wasOn = false;
      power = PowerRight;
      powerSince = 0;
      heading.reset(false);
      altitude.reset(false);
      nav.reset(false);
      lastLateral = FlightDirector::NoLateral;
      lastVertical = FlightDirector::NoVertical;
      return earned;
    }
    if (!wasOn) {
      wasOn = true;
      dock.reset();
    }
    // Against the heading the bars are flying: the selected one, turned back toward the path when off it.
    float headingError = isfinite(in.heading) ? wrap(fd.selectedHeading + fd.headingCorrection - in.heading) : NAN;
    float altitudeError = isfinite(in.altitudeFt) ? fd.selectedAltitude - in.altitudeFt : NAN;
    // A new target, from any control, starts a new journey. An axis set from unset is armed: held at once
    // when set where the aircraft is.
    if (fd.lateral == FlightDirector::Heading && isfinite(headingError)) {
      if (lastLateral == FlightDirector::NoLateral) arm(heading, headingError, now);
      else if (fd.selectedHeading != lastHeading || lastLateral != fd.lateral) heading.begin(headingError, now);
    }
    if (fd.lateral == FlightDirector::Nav && lastLateral != fd.lateral && isfinite(in.crossTrackNm))
      nav.begin(in.crossTrackNm, now);
    bool flownTo = fd.vertical != FlightDirector::Pitch && fd.vertical != FlightDirector::Glide &&
                   fd.vertical != FlightDirector::NoVertical;  // An altitude is being flown to.
    if (flownTo && isfinite(altitudeError)) {
      if (lastVertical == FlightDirector::NoVertical) arm(altitude, altitudeError, now);
      else if (fd.selectedAltitude != lastAltitude) altitude.begin(altitudeError, now);
    }
    lastHeading = fd.selectedHeading;
    lastAltitude = fd.selectedAltitude;
    lastLateral = fd.lateral;
    lastVertical = fd.vertical;

    if (fd.lateral == FlightDirector::Heading && isfinite(headingError) && !escaping)
      earned |= heading.step(headingError, fabsf(turnRate) < 1, dt, now);
    else
      heading.reset(false);
    if (fd.lateral == FlightDirector::Nav && isfinite(in.crossTrackNm) && !escaping) {
      bool steady = isfinite(in.track) && isfinite(in.desiredTrack) && fabsf(wrap(in.track - in.desiredTrack)) < 4;
      earned |= nav.step(in.crossTrackNm, steady, dt, now);
    } else
      nav.reset(false);
    // No altitude is being flown to in a glide.
    if (flownTo && isfinite(altitudeError) && isfinite(in.vsFpm) && !escaping)
      earned |= altitude.step(altitudeError, fabsf(in.vsFpm) < 120, dt, now);
    else
      altitude.reset(false);

    if (fd.valid && isfinite(in.bank) && isfinite(in.pitch))
      dock.step(fd.bankTarget - in.bank, fd.pitchTarget - in.pitch, dt, now);

    // Power: held for a few seconds before it is said, and gone at once when it is put right.
    Power wish = PowerRight;
    if (isfinite(in.iasKt) && isfinite(in.vsFpm) && !fd.escaping()) {
      if (fd.vertical == FlightDirector::LevelChange && isfinite(fd.speedTarget)) {
        bool up = fd.selectedAltitude > in.altitudeFt;
        if (up && in.iasKt < fd.speedTarget + 3 && in.vsFpm < 150) wish = AddPower;
        if (!up && in.iasKt > fd.speedTarget - 3 && in.vsFpm > -150) wish = ReducePower;
      } else if (fd.vertical == FlightDirector::VerticalSpeed && fd.rateTarget > 0 && in.iasKt < in.climbKt - 8)
        wish = AddPower;  // Holding the rate is costing speed.
    }
    if (wish == PowerRight) {
      power = PowerRight;
      powerSince = 0;
    } else if (wish != power) {
      if (!powerSince) powerSince = now ? now : 1;
      if (now - powerSince >= 4000) {
        power = wish;
        powerSince = 0;
      }
    }
    return earned;
  }
};
