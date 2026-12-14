#pragma once
#include <math.h>
#include <stdint.h>

// Flight director: the bank and pitch that fly the selected heading or the active leg, and
// the selected altitude or vertical speed. Guidance only. Nothing here moves a control.
//
// There is no switch. Each axis has a target or has none, and the pilot sets and clears them one at a
// time. An axis with none asks for nothing: the box stays on the marker that way, as if the aircraft
// were already doing what is wanted. `on` says some axis has a target or an escape is flown; with
// neither, there is no box and no path. The selected speed is a third target of the same kind: FLC
// holds it when set. The escape from the ground ahead is always armed, whatever is set: with nothing
// set it climbs straight on, wings level, or flies the half turn, and leaves nothing set behind it.
//
// Lateral   --   nothing set: no bank asked for
//           HDG  turn the shortest way to the selected heading, then hold the tunnel's path along it: by the
//                GPS track, as NAV holds a leg, so whatever the wind does after the path is drawn the bars keep
//                the aircraft on it, crabbed, with no standing offset
//           NAV  intercept and track the active leg, from GPS track and cross-track error
//           ROL  wings level: what is left when the mode's source is lost
// A mode lost with its source comes back with it: once the source has been back for a second, the bars return
// to what the pilot chose. Anything the pilot selects in between is the choice from then on, and nothing
// comes back by itself after that.
// Vertical  --   nothing set: no climb or descent asked for
//           The pilot picks an altitude and a rate. More than 50 ft away the bars climb or
//           descend toward it at the rate (VS), then capture it where the altitude law asks
//           for that same rate, so the hand-over has no step, and hold it (ALT).
//           FLC  instead of a rate, the pitch holds the selected speed, or without one a speed from
//                the aircraft profile: cruise climb going up, the descent speed going down. The power sets the rate, so the
//                pilot is told when it needs more or less. Like the real mode it will not fly
//                away from the altitude while there is speed to spare.
//           GLD  an engine-out glide: the pitch holds best-glide speed, and that is all. No
//                altitude is captured and none is held, and nobody is told about the power.
//           PIT  hold the present pitch: what is left when the air data is lost
//           PATH an approach's vertical path: descend at the path's own rate, corrected toward it. Lost
//                path (off the final, no position): hold the present altitude, and say so.
// Escape    Ground ahead (PanelAlerts' TERRAIN, OBSTACLE or PULL UP, from the path ahead against the terrain)
//           takes the bars off what was selected. Climb straight on at the climb speed, power full, when
//           the manual's climb (ClimbPerformance.h) clears the ground ahead by the caution's own 150 ft.
//           Otherwise a half turn, at 30 degrees of bank, to the side with more room, climbing as it can;
//           unless neither side has more room than the climb, when the climb is still the best there is.
//           A turn that does not itself clear is taken only with 150 ft more room than the climb, so the
//           terrain's own noise never chooses it. Gliding there is no climb: only the turn, at the glide
//           speed, and only with 300 ft more room than the glide straight on, since every glide meets the
//           ground. A climb that stops clearing turns into the turn; a turn is flown round, and round with the
//           ground still ahead it is the climb again, which may turn again to the side with room. It ends once
//           the ground has been clear for 5 s, level as well as climbing, so levelling off does not bring
//           the caution straight back, and the turn once it is round, or, left unflown, once the ground
//           has been clear for 30 s of it not being flown: a turn flown at the asked bank runs until round. What was selected then follows what was flown: the reversed heading
//           (the present one after a turn left unflown), and an altitude no lower than the one reached, so
//           the bars never lead back to the ground they left. The alert that began it stays on screen,
//           carried, until it ends (PanelAlerts' `carried`): with the ground no longer watched (terrain
//           alerts inhibited, the glide's landing, TERRAIN N/A) nothing could carry it, and it ends at once.
struct FdInputs {
  float bank = NAN, pitch = NAN;  // Degrees. NAN without an attitude.
  float heading = NAN;            // Same north as selectedHeading.
  float track = NAN;              // GPS track, same north as desiredTrack.
  float tasKt = NAN, iasKt = NAN;
  float climbKt = 88, descentKt = 120;  // FLC speeds, from the aircraft profile.
  float glideKt = NAN;                  // Best glide, from the aircraft profile, for the glide mode.
  float stallKt = NAN;                  // Flaps up, from the profile: the escape's climb is never slower than 1.2 of it.
  float altitudeFt = NAN, vsFpm = NAN;
  bool leg = false;  // An active leg with a live position.
  float desiredTrack = NAN, crossTrackNm = NAN;  // Right of course is positive.
  float pathFt = NAN, pathFpm = NAN;  // An approach's vertical path here, and the rate it descends at.
  // The path the tunnel holds (FdTunnel.h): how far right of it and above it the aircraft is, and the track it
  // settles on (same north as track). Off it, the bars steer back into it: on a heading across, climbing or
  // descending up. NAN when there is none.
  float holdCrossNm = NAN, holdAboveFt = NAN, holdTrack = NAN;
  // The ground ahead (PanelActions.h): a terrain or obstacle caution, or a pull-up, from the path ahead; the
  // least height over the ground in the next minute climbing straight on as the manual says, and along a
  // half turn each way (Terrain.h, Ahead); and the manual's climb here, for the bars without an airspeed.
  bool groundAhead = false;
  bool engineOut = false;  // A glide declared (GlideScreen.h): no climb, whatever the bars' mode has fallen to.
  float climbClearFt = NAN, leftClearFt = NAN, rightClearFt = NAN;
  float levelClearFt = NAN;  // Straight on and level: an escape ends only once this clears too. NAN: unknown.
  // The clearance the terrain caution asks of level flight in this phase (TerrainClearance.h): 700 ft en
  // route. An escape that levelled with less had the caution back within seconds. NAN: unknown.
  float levelNeedFt = NAN;
  float escapeClimbFpm = NAN;
  // The ground ahead is watched (PanelActions.h): false while the terrain alerts are inhibited, on the
  // glide's landing, driving, or with TERRAIN N/A or TERRAIN FAIL. Without it no escape is begun or kept.
  bool groundWatched = true;
};
struct FlightDirector {
  enum Lateral : uint8_t { Roll, Heading, Nav, NoLateral };
  enum Vertical : uint8_t { Pitch, VerticalSpeed, Altitude, LevelChange, Glide, Glidepath, NoVertical };
  static constexpr float altitudeGain = 5;        // fpm of vertical speed per foot of error: 12 s to capture.
  static constexpr float pathGain = 4;            // fpm per foot off the path, on top of the path's own rate.
  static constexpr float pathCorrection = 600;    // Most fpm that correction may add or take away.
  static constexpr float interceptPerNm = 60;     // Degrees of intercept per mile off course.
  static constexpr float maxIntercept = 45;
  // The most nose-down and nose-up the bar asks for. Inside PITCH LOW's 10° and PITCH HIGH's 25° with room
  // to overshoot: a bar at -10° from above the path led the pilot onto PITCH LOW's own line in gusts.
  static constexpr float lowestPitch = -7.5f, highestPitch = 15;
  // On a heading, degrees of track back toward the path per mile off it, and the most. With the bank's one
  // degree per degree of track this closes on the path critically damped at 110 kt: about 25 s, no overshoot.
  static constexpr float holdPerNm = 80;
  static constexpr float maxHold = 25;
  static constexpr float holdHeightGain = 1.5f;   // fpm per foot off the path's height, climbing or descending.
  static constexpr float holdHeightMost = 300;
  static constexpr float bankPerDegree = 1;       // Bank per degree of heading or track error.
  static constexpr float rollRate = 6;            // Degrees per second the bank target may move.
  static constexpr float climbLimit = 500;        // Least fpm the altitude law may use.
  static constexpr int minAltitude = -1000, maxAltitude = 30000, minRate = 100, maxRate = 2000;
  static constexpr int minSpeed = 40, maxSpeed = 300;  // kt, the selected speed's range.
  static constexpr float reaimFt = 50;            // Closer than this a new altitude is just held.
  static constexpr uint32_t revertFlashMs = 6000;
  // The escape: the clearance a climb must give (the terrain caution's own, Terrain.h), the turn's bank and
  // how fast the bars roll into it, how long the ground must be clear, and how long a climb that no longer
  // clears is kept before it becomes the turn.
  static constexpr float escapeClearFt = 150, escapeBank = 30, escapeRollRate = 10, escapeEndS = 5, escapeTurnS = 2;
  // The room a turn must have over the way straight on when it does not itself clear, under power and in a
  // glide; and how long, with the ground clear, a turn may go unflown before it is given up. Unflown is
  // banked less than escapeFlownBank toward it: one flown at the box's 30 degrees is never given up, and is
  // flown round. Counted from when the ground cleared, a half turn at 110 kt (31 s for the 180 degrees at
  // 30 degrees of bank) that cleared early was cut off 19 degrees short, the bars back on a heading the turn
  // had not reached.
  static constexpr float escapeTurnMarginFt = 150, escapeGlideMarginFt = 300, escapeUnflownS = 30;
  static constexpr float escapeFlownBank = 10;
  // Over the caution's own level clearance, before an escape may level off: room for a gust and the
  // ground a little further on, so levelling off does not bring the caution straight back.
  static constexpr float escapeLevelMarginFt = 100;
  enum Escape : uint8_t { NoEscape, EscapeClimb, EscapeTurn };

  bool on = false;               // Some axis has a target, or an escape is flown. Kept by the setters and update().
  Lateral lateral = NoLateral;
  Vertical vertical = NoVertical;
  float selectedHeading = 0;
  float selectedSpeed = NAN;     // kt, indicated. NAN: none selected.
  int selectedAltitude = 0, selectedRate = 500;  // The rate is a size: the sign comes from the way to go.
  bool levelChange = false;     // Reach a new altitude at a speed (FLC) rather than at the rate.
  float pitchReference = 0;
  // Outputs.
  bool valid = false;           // There is an attitude to steer from.
  bool capturing = false;       // Climbing or descending to the selected altitude.
  float bankTarget = 0, pitchTarget = 0;
  float rateTarget = 0;         // fpm the bars are flying for now, signed. 0 outside ALT and VS.
  // On a heading: degrees added to it for the heading the bars steer for. Holding the path, that is the crab the
  // wind asks for beyond the one the path was drawn with, and the turn back to the path when off it.
  float headingCorrection = 0;
  float speedTarget = NAN;      // kt the bars are flying for in FLC. NAN otherwise.
  float holdRate = climbLimit;  // Most fpm the altitude law may use: the rate it took over at.
  float iasSmooth = NAN, iasRate = 0;  // Airspeed and its trend in kt/s, for FLC.
  static constexpr int noAim = -100000;  // aimedAltitude with the vertical axis cleared: no altitude equals it.
  int aimedAltitude = 0;        // The altitude the vertical mode was last chosen for.
  uint32_t lateralRevertedAt = 0, verticalRevertedAt = 0;  // 0 when the pilot chose the mode.
  // What a reversion took the bars out of, to go back to. Only meant while its RevertedAt stands: every
  // selection clears that, and with it this.
  static constexpr uint8_t nothingToResume = 255;
  static constexpr float resumeAfterS = 1;  // The source back this long before the mode returns.
  uint8_t lateralWas = nothingToResume, verticalWas = nothingToResume;
  float lateralBackS = 0, verticalBackS = 0;
  float pitchSmooth = NAN;      // The aircraft's own pitch, slowed, as the reference to command from.
  Escape escape = NoEscape;
  int8_t escapeSide = 0;        // The turn's: -1 left, 1 right.
  float escapeHeading = 0;      // Where the turn goes: the heading it began on, reversed.
  float escapeClearS = 0, escapeWorseS = 0;
  float escapeIdleS = 0;  // With the ground clear, the seconds the turn has gone unflown (escapeUnflownS).
  float headingWas = NAN;  // The last heading known, for a step of its own frame under the turn.
  uint32_t escapeAt = 0, escapeEndedAt = 0;  // When it began, and when the last one ended.
  // The altitude at which level flight here would keep the caution's clearance and the margin, so the escape
  // could end: the alert's line climbs to it (FlightScreen.h). NAN when not known, gliding, or not escaping.
  float escapeLevelFt = NAN;
  bool escaping() const { return on && escape != NoEscape; }
  bool lateralSet() const { return lateral != NoLateral; }
  bool verticalSet() const { return vertical != NoVertical; }
  bool speedSet() const { return isfinite(selectedSpeed); }
  void settle() { on = lateral != NoLateral || vertical != NoVertical || escape != NoEscape; }
  // An escape begun with an axis unset starts from the aircraft's own attitude there: never from past the
  // limits it asks within.
  void escapeWithinLimits() {
    if (escape != NoEscape && lateral == NoLateral) bankTarget = limit(bankTarget, -escapeBank, escapeBank);
    if (escape != NoEscape && vertical == NoVertical) pitchTarget = limit(pitchTarget, lowestPitch, highestPitch);
  }
  // The turn still to go, in degrees, round the way it began: 180 at its start, 0 on the reversed heading,
  // and just under 360 a little past it. More than 180 when the aircraft has been turned the other way.
  float escapeToGo(float heading) const { return fmodf(escapeSide * wrap(escapeHeading - heading) + 360, 360); }

  static float wrap(float degrees) { return remainderf(degrees, 360); }
  static float limit(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
  // Bank for a standard-rate turn at this speed, kept inside 12..25 degrees.
  static float bankLimit(float tasKt) {
    if (!isfinite(tasKt) || tasKt < 40) return 20;
    return limit(atanf(tasKt * .514444f * .0523599f / 9.80665f) * 57.29578f, 12, 25);
  }

  // Both axes on what the aircraft is doing now: the present heading and altitude. For an approach flown,
  // and the checks; the pilot sets one axis at a time.
  // Both targets from the present heading and altitude, for the showcase's scripts and the checks. An axis
  // without its reading stays unset, holding the attitude as an unset axis does: no stand-in mode.
  void engage(const FdInputs& in) {
    escape = NoEscape;
    escapeEndedAt = 0;
    lateralRevertedAt = verticalRevertedAt = 0;
    pitchSmooth = NAN;
    bankTarget = isfinite(in.bank) ? in.bank : 0;
    pitchTarget = isfinite(in.pitch) ? in.pitch : 0;
    selectHeading(in, true);
    selectAltitude(in, true);
    settle();
  }
  // Every target cleared, the speed's too: on the landing, at the end of a glide, when the simulator moves.
  void disengage() {
    clearLateral();
    clearVertical();
    clearSpeed();
    escape = NoEscape;
    on = false;
  }
  void clearLateral() {
    lateral = NoLateral;
    lateralRevertedAt = 0;
    lateralWas = nothingToResume;
    settle();
  }
  // The next altitude set aims again, whatever it is.
  void clearVertical() {
    vertical = NoVertical;
    verticalRevertedAt = 0;
    verticalWas = nothingToResume;
    aimedAltitude = noAim;
    capturing = false;
    settle();
  }
  void setSpeed(float kt) {
    if (isfinite(kt)) selectedSpeed = limit(roundf(kt), minSpeed, maxSpeed);
  }
  void clearSpeed() { selectedSpeed = NAN; }
  // Sync puts the bug on the present heading. Without a heading the mode is not available.
  bool selectHeading(const FdInputs& in, bool sync) {
    if (!isfinite(in.heading)) return false;
    if (sync) selectedHeading = float((int(lroundf(in.heading)) % 360 + 360) % 360);
    lateral = Heading;
    lateralRevertedAt = 0;
    on = true;
    return true;
  }
  bool selectNav(const FdInputs& in) {
    if (!in.leg || !isfinite(in.track) || !isfinite(in.desiredTrack) || !isfinite(in.crossTrackNm)) return false;
    lateral = Nav;
    lateralRevertedAt = 0;
    on = true;
    return true;
  }
  // The approach's path, once there is one here. The selected altitude stays as it was: the missed
  // approach's, ready for a go-around.
  bool selectPath(const FdInputs& in) {
    if (!isfinite(in.pathFt) || !isfinite(in.pathFpm) || !isfinite(in.altitudeFt) || !isfinite(in.vsFpm)) return false;
    vertical = Glidepath;
    aimedAltitude = selectedAltitude;
    verticalRevertedAt = 0;
    on = true;
    return true;
  }
  // Sync holds the present altitude, to the nearest hundred. Otherwise fly to the selected one.
  bool selectAltitude(const FdInputs& in, bool sync) {
    if (!isfinite(in.altitudeFt) || !isfinite(in.vsFpm)) return false;
    if (sync) selectedAltitude = int(limit(lroundf(in.altitudeFt / 100) * 100, minAltitude, maxAltitude));
    aim(in.altitudeFt);
    return true;
  }
  // Best glide by pitch, until something else is selected. Needs an airspeed.
  bool selectGlide(const FdInputs& in) {
    if (!isfinite(in.iasKt) || !isfinite(in.glideKt)) return false;
    vertical = Glide;
    verticalRevertedAt = 0;
    on = true;
    return true;
  }
  void setAltitude(int feet) {
    selectedAltitude = int(limit(lroundf(feet / 100.f) * 100, minAltitude, maxAltitude));
    askAltitude();
  }
  // An altitude set with the axis unset sets the axis: the next update aims for it from where the aircraft is.
  void askAltitude() {
    if (vertical != NoVertical) return;
    vertical = Altitude;
    aimedAltitude = noAim;
    verticalRevertedAt = 0;
    on = true;
  }
  void setRate(int fpm) { selectedRate = int(limit(lroundf(fpm / 50.f) * 50, minRate, maxRate)); }
  void adjustHeading(int degrees) {
    selectedHeading = float(((int(lroundf(selectedHeading)) + degrees) % 360 + 360) % 360);
  }
  // To the next multiple of the step, so 4,530 goes to 4,600 or 4,500.
  void adjustAltitude(int feet) {
    float size = fabsf(float(feet)), at = selectedAltitude / size;
    float next = feet > 0 ? floorf(at) + 1 : ceilf(at) - 1;
    selectedAltitude = int(limit(next * size, minAltitude, maxAltitude));
    askAltitude();
  }
  void adjustRate(int fpm) { setRate(selectedRate + fpm); }
  // Far from the altitude: go there at the selected rate. Near it: hold it.
  void aim(float altitudeFt) {
    aimedAltitude = selectedAltitude;
    vertical = fabsf(selectedAltitude - altitudeFt) <= reaimFt ? Altitude : levelChange ? LevelChange : VerticalSpeed;
    holdRate = fmaxf(climbLimit, float(selectedRate));
    verticalRevertedAt = 0;
    on = true;
  }

  // The way out of the ground ahead: the climb when it clears by escapeClearFt, else the turn to the side with
  // more room, if it has more than the climb. Gliding, the climb is the glide straight on: no escape, unless
  // a turn has more room. Unknown clearances (nothing read yet) climb: the caution is up all the same.
  static Escape chooseEscape(const FdInputs& in, bool gliding, int8_t& side) {
    float climb = in.climbClearFt;
    float left = isfinite(in.leftClearFt) ? in.leftClearFt : -INFINITY;
    float right = isfinite(in.rightClearFt) ? in.rightClearFt : -INFINITY;
    float turn = fmaxf(left, right);
    side = right >= left ? 1 : -1;
    if (isfinite(climb) && climb >= escapeClearFt) return gliding ? NoEscape : EscapeClimb;
    // A turn that clears beats a climb that does not. One that does not clear either must have real room
    // over the way straight on, more than the terrain's noise: flat ground ahead never asks for a half turn.
    float need = gliding ? escapeGlideMarginFt : turn >= escapeClearFt ? 0 : escapeTurnMarginFt;
    bool turnBetter = isfinite(turn) && (isfinite(climb) ? turn > climb + need : !gliding);
    if (turnBetter && isfinite(in.heading)) return EscapeTurn;
    return gliding ? NoEscape : EscapeClimb;
  }
  void beginTurn(const FdInputs& in, int8_t side, uint32_t stamp) {
    escape = EscapeTurn;
    escapeWorseS = 0;
    escapeSide = side;
    escapeHeading = fmodf(in.heading + 180, 360);
    escapeAt = stamp;
  }
  // The ground clear and the turn round: what is selected follows what was flown, so nothing leads back.
  // After a turn nobody flew (`round` false), that is the heading the aircraft is on.
  void endEscape(const FdInputs& in, uint32_t stamp, bool round = true) {
    if (escape == EscapeTurn && lateral != NoLateral) {  // With nothing set, nothing is left set.
      selectedHeading = float(int(lroundf(round || !isfinite(in.heading) ? escapeHeading : in.heading)) % 360);
      if (isfinite(in.heading)) {
        lateral = Heading;
        lateralRevertedAt = 0;
        lateralWas = nothingToResume;
      }
    }
    if (vertical != Glide && vertical != NoVertical && !in.engineOut && isfinite(in.altitudeFt) && isfinite(in.vsFpm)) {
      if (vertical == Glidepath || selectedAltitude < in.altitudeFt)
        selectedAltitude = int(limit(ceilf(in.altitudeFt / 100) * 100, minAltitude, maxAltitude));
      aim(in.altitudeFt);
    }
    escape = NoEscape;
    escapeEndedAt = stamp;
    escapeLevelFt = NAN;
  }
  void stepEscape(const FdInputs& in, float dt, uint32_t stamp) {
    bool gliding = vertical == Glide || in.engineOut;
    // Clear climbing is not enough: level off too soon and the caution is back.
    // And level with the caution's clearance to spare: levelled at 150 ft the caution came back within
    // ten seconds, and a climb up a rising valley became a staircase of TERRAIN calls a few hundred feet
    // apart. Where the caution's clearance is not known, the escape's own. A glide never levels off, and
    // comes down toward its field through any clearance on purpose: the ground ahead gone is its end. Held
    // to level flight's, an escape turn over the field ran on and took the glide out of its reach.
    float need = isfinite(in.levelNeedFt) ? fmaxf(escapeClearFt, in.levelNeedFt + escapeLevelMarginFt)
                                          : escapeClearFt;
    escapeLevelFt = NAN;
    // Nothing watching the ground, nothing to carry the alert to the escape's end, and nothing to tell it.
    if (!in.groundWatched) {
      if (escape != NoEscape) endEscape(in, stamp, false);
      return;
    }
    if (escape != NoEscape && !gliding && isfinite(in.levelClearFt) && isfinite(in.altitudeFt))
      escapeLevelFt = in.altitudeFt + need - in.levelClearFt;
    // The heading's own frame stepping under the turn, faster than any aircraft turns: the compass coming good
    // (REL or EST to M) moved it 155 degrees in one frame, and the turn, its end fixed in the old frame, went on
    // round a second time into the wall it had turned from. Where the turn goes moves with the frame.
    if (isfinite(in.heading)) {
      float step = isfinite(headingWas) ? wrap(in.heading - headingWas) : 0;
      if (escape == EscapeTurn && fabsf(step) > 2 + 45 * dt) escapeHeading = fmodf(escapeHeading + step + 360, 360);
      headingWas = in.heading;
    }
    bool round = escape != EscapeTurn || !isfinite(in.heading) || fabsf(wrap(escapeHeading - in.heading)) < 10;
    if (!in.groundAhead) {
      if (escape == NoEscape) return;
      bool level = gliding || !isfinite(in.levelClearFt) || in.levelClearFt >= need;
      escapeClearS = level ? escapeClearS + dt : 0;
      bool flown = escape == EscapeTurn && isfinite(in.bank) && escapeSide * in.bank >= escapeFlownBank;
      if (level && !flown) escapeIdleS += dt;
      // A turn left unflown is over too, in the end: the way the aircraft points has been clear all that time.
      if (escapeClearS >= escapeEndS && (round || escapeIdleS >= escapeUnflownS)) endEscape(in, stamp, round);
      return;
    }
    escapeClearS = escapeIdleS = 0;
    int8_t side = 0;
    Escape choice = chooseEscape(in, gliding, side);
    if (escape == NoEscape) {
      escapeWorseS = 0;
      if (choice == EscapeTurn)
        beginTurn(in, side, stamp);
      else if (choice == EscapeClimb) {
        escape = EscapeClimb;
        escapeAt = stamp;
      }
    } else if (round) {
      // A climb that no longer clears, held a moment, becomes the turn; and so does a turn flown round with the
      // ground still ahead on the heading it came out on, to the side with the room then. A turn is never
      // undone or turned the other way before it is round: flown round onto a heading with the ground ahead and
      // room to the side, it held that heading, climbed what it could, and met the ground.
      escapeWorseS = choice == EscapeTurn ? escapeWorseS + dt : 0;
      if (escapeWorseS >= escapeTurnS) beginTurn(in, side, stamp);
    }
  }

  void update(const FdInputs& in, float dt, uint32_t now) {
    if (!(dt >= 0)) dt = 0;
    if (dt > .5f) dt = .5f;
    uint32_t stamp = now ? now : 1;
    // Armed whatever is set: the ground ahead is watched with no target at all.
    stepEscape(in, dt, stamp);
    settle();
    valid = on && isfinite(in.bank) && isfinite(in.pitch);
    capturing = false;
    if (!on) {
      bankTarget = isfinite(in.bank) ? in.bank : 0;  // Ready to start from the aircraft when something is asked.
      if (isfinite(in.pitch)) pitchTarget = in.pitch;
      pitchSmooth = NAN;
      return;
    }
    escapeWithinLimits();

    // ---- Lateral ----
    bool navOk = in.leg && isfinite(in.track) && isfinite(in.desiredTrack) && isfinite(in.crossTrackNm);
    bool headingOk = isfinite(in.heading);
    if (lateral == Nav ? !navOk : lateral == Heading && !headingOk) {
      lateralWas = lateral;
      lateral = Roll;
      lateralRevertedAt = stamp;
      lateralBackS = 0;
    } else if (lateral == Roll && lateralRevertedAt && lateralWas != nothingToResume) {
      lateralBackS = (lateralWas == Nav ? navOk : headingOk) ? lateralBackS + dt : 0;
      if (lateralBackS >= resumeAfterS) {
        lateral = Lateral(lateralWas);
        lateralRevertedAt = 0;
        lateralWas = nothingToResume;
      }
    }
    float wanted = 0, most = bankLimit(in.tasKt);
    headingCorrection = 0;
    bool turning = escape == EscapeTurn && isfinite(in.heading);
    if (turning) {
      // Round the way chosen, at the escape's bank, until the last 30 degrees, and back the short way from
      // a little past it. Turned the other way, the side chosen is still the one with the room.
      float toGo = escapeToGo(in.heading);
      wanted = toGo > 30 && toGo < 330 ? escapeSide * escapeBank : bankPerDegree * wrap(escapeHeading - in.heading);
      most = escapeBank;
    } else if (escape == EscapeTurn)
      wanted = 0;  // No heading to turn by: wings level, never back onto the leg toward the ground.
    else if (lateral == Heading) {
      // The path drawn for the heading is held as a leg is, by the track over the ground: the heading steered
      // for is the selected one, plus the drift the path was drawn with less the drift there is now, plus a
      // turn back toward the path, 80 degrees a mile, when off it. Heading plus drift is the track, so this
      // is the track the path settles on, less the turn back: whatever the heading reads, and whatever the
      // wind has done since, the aircraft stays on the path, crabbed; in the wind it was drawn in it flies the
      // selected heading exactly. Steered by the heading alone, a wind 10 degrees of drift from the one drawn
      // held it parallel to the path 760 ft downwind, the box centred. Taken apart this way the turn is still
      // the heading's shortest way, as the path was drawn, even near a half turn.
      // The drift as it is now, unsmoothed: the heading in it cancels the heading above exactly, so a compass
      // that steps, as the panel's fusion can by 15 degrees in a few seconds when the wind changes, does not
      // move the bars at all. Slowed over 2 s, such a step swung them the wrong way, and the aircraft 60 ft
      // further off the path.
      if (isfinite(in.holdTrack) && isfinite(in.holdCrossNm) && isfinite(in.track))
        headingCorrection = wrap(in.holdTrack - selectedHeading) - wrap(in.track - in.heading) -
                            limit(in.holdCrossNm * holdPerNm, -maxHold, maxHold);
      wanted = bankPerDegree * (wrap(selectedHeading - in.heading) + headingCorrection);
    } else if (lateral == Nav) {
      float intercept = limit(in.crossTrackNm * interceptPerNm, -maxIntercept, maxIntercept);
      wanted = bankPerDegree * wrap(in.desiredTrack - intercept - in.track);
    } else if (lateral == NoLateral)
      wanted = escape == EscapeClimb || !isfinite(in.bank) ? 0 : in.bank;  // Nothing asked; climbing away, straight on.
    // Near a reversal keep turning the way the bars already ask, so they never swap sides.
    if (!turning && fabsf(wanted) > 165 && fabsf(bankTarget) > 2 && (wanted > 0) != (bankTarget > 0))
      wanted += bankTarget > 0 ? 360 : -360;
    wanted = limit(wanted, -most, most);
    float step = (turning ? escapeRollRate : rollRate) * dt;
    if (lateral == NoLateral && escape == NoEscape)
      bankTarget = wanted;  // On the marker, with no lag to make the box swim.
    else
      bankTarget += limit(wanted - bankTarget, -step, step);

    // ---- Vertical ----
    bool air = isfinite(in.altitudeFt) && isfinite(in.vsFpm);
    rateTarget = 0;
    speedTarget = NAN;
    if (isfinite(in.iasKt)) {
      float was = isfinite(iasSmooth) ? iasSmooth : in.iasKt;
      iasSmooth = was + (in.iasKt - was) * fminf(1, dt / .5f);
      if (dt > 0) iasRate += ((iasSmooth - was) / dt - iasRate) * fminf(1, dt / 1.5f);
    } else
      iasSmooth = NAN, iasRate = 0;
    // A glide needs only the airspeed; the others need the altitude and its rate.
    bool speed = isfinite(in.iasKt);
    if (vertical == Glide ? !speed || !isfinite(in.glideKt) : vertical != Pitch && vertical != NoVertical && !air) {
      verticalWas = vertical;
      vertical = Pitch;
      verticalRevertedAt = stamp;
      verticalBackS = 0;
      pitchReference = isfinite(in.pitch) ? in.pitch : 0;
    }
    // The path lost: hold here rather than keep descending blind.
    if (vertical == Glidepath && air && !(isfinite(in.pathFt) && isfinite(in.pathFpm))) {
      selectedAltitude = int(limit(lroundf(in.altitudeFt / 100) * 100, minAltitude, maxAltitude));
      aim(in.altitudeFt);
      verticalRevertedAt = stamp;
      verticalWas = nothingToResume;  // The path does not come back by itself: the approach is flown again.
    }
    // A new altitude, from any control, chooses the mode again, even after a reversion. Not in a
    // glide: there is no altitude to go to. On the approach's path the selected altitude is the
    // missed approach's, set ahead: it does not end the descent.
    if (air && vertical != Glide && vertical != Glidepath && vertical != NoVertical && selectedAltitude != aimedAltitude)
      aim(in.altitudeFt);
    // Nothing asked: the box on the marker, with no lag.
    if (vertical == NoVertical && escape == NoEscape) {
      if (isfinite(in.pitch)) pitchTarget = in.pitch;
      pitchSmooth = NAN;  // Taken afresh from the pitch once something is asked.
      return;
    }
    // FLC without an airspeed climbs or descends at the rate instead, and says so.
    if (vertical == LevelChange && !speed) {
      verticalWas = LevelChange;
      vertical = VerticalSpeed;
      verticalRevertedAt = stamp;
      verticalBackS = 0;
    } else if (verticalRevertedAt && verticalWas != nothingToResume &&
               (vertical == Pitch || (vertical == VerticalSpeed && verticalWas == LevelChange))) {
      // The source back for a second: the mode comes back. A glide wants its airspeed, the approach's path
      // its path, FLC its airspeed, and the rest the altitude and its rate.
      bool back = vertical == VerticalSpeed    ? speed
                  : verticalWas == Glide       ? speed && isfinite(in.glideKt)
                  : verticalWas == Glidepath   ? air && isfinite(in.pathFt) && isfinite(in.pathFpm)
                                               : air;
      verticalBackS = back ? verticalBackS + dt : 0;
      if (verticalBackS >= resumeAfterS) {
        Vertical was = Vertical(verticalWas);
        verticalWas = nothingToResume;
        if (was == Glide || was == Glidepath || vertical == VerticalSpeed) {
          vertical = was;
          verticalRevertedAt = 0;
        } else {
          aim(in.altitudeFt);  // ALT, VS or FLC, chosen again from where the aircraft is now.
        }
      }
    }
    if (!isfinite(in.pitch)) return;
    pitchSmooth = isfinite(pitchSmooth) ? pitchSmooth + (in.pitch - pitchSmooth) * fminf(1, dt / 3) : in.pitch;
    float command = pitchReference;
    if (escape != NoEscape && vertical != Glide && !in.engineOut) {
      // Away from the ground: the climb speed, as FLC climbs, and never down while there is speed to give.
      // Without an airspeed, the manual's rate of climb.
      float knots = isfinite(in.tasKt) && in.tasKt > 40 ? in.tasKt : 100;
      float pathNow = isfinite(in.vsFpm) ? atanf(in.vsFpm / (knots * 101.269f)) * 57.29578f : 0;
      if (speed) {
        float error = iasSmooth - in.climbKt;
        speedTarget = in.climbKt;
        command = pitchSmooth + limit(.5f * error + 3 * iasRate, -6, 6);
        // Level at the least while the speed is 5 kt or more over the slowest the escape flies, and the speed
        // alone at that slowest, blended between: 10 kt under the climb speed, and never under 1.2 times the
        // stall (1.12 of it at the turn's 30 degrees of bank), whatever the profile's climb speed. Switched
        // at once, an aircraft that could not climb at full power hunted round that speed, the box swinging 9
        // degrees up and down every few seconds.
        float slowest = fmaxf(in.climbKt - 10, isfinite(in.stallKt) ? 1.2f * in.stallKt : 0);
        float give = limit((iasSmooth - slowest) / 5, 0, 1);
        command += give * fmaxf(0, pitchSmooth + limit(-pathNow, -6, 6) - command);
      } else if (isfinite(in.vsFpm)) {
        float rate = isfinite(in.escapeClimbFpm) ? in.escapeClimbFpm : climbLimit;
        rateTarget = rate;
        command = pitchSmooth + limit(atanf(rate / (knots * 101.269f)) * 57.29578f - pathNow, -6, 6);
      } else
        command = fmaxf(pitchReference, pitchSmooth);
    } else if (vertical == Glide) {
      // Too fast: nose up; too slow: nose down, as far as it takes. The trend damps it.
      speedTarget = in.glideKt;
      command = pitchSmooth + limit(.5f * (iasSmooth - in.glideKt) + 3 * iasRate, -6, 6);
    } else if (vertical != Pitch) {
      float toGo = selectedAltitude - in.altitudeFt, rate = 0;
      if (vertical == VerticalSpeed) {
        // Capture where the altitude law asks for this same rate, so the hand-over has no step.
        rate = toGo > 0 ? float(selectedRate) : -float(selectedRate);
        if (fabsf(toGo) * altitudeGain <= selectedRate) vertical = Altitude;
        // Below the path's climb, a little more rate; above it, less.
        else if (isfinite(in.holdAboveFt)) rate += limit(-in.holdAboveFt * holdHeightGain, -holdHeightMost, holdHeightMost);
      }
      if (vertical == VerticalSpeed) holdRate = fmaxf(climbLimit, float(selectedRate));
      bool up = toGo > 0;
      if (vertical == LevelChange) {
        // Capture where the altitude law asks for the rate the power is giving.
        float flown = (in.vsFpm > 0) == up ? fabsf(in.vsFpm) : 0;
        if (fabsf(toGo) * altitudeGain <= fmaxf(flown, 200)) {
          vertical = Altitude;
          holdRate = fmaxf(climbLimit, flown);
        }
      }
      if (vertical == Altitude) rate = limit(toGo * altitudeGain, -holdRate, holdRate);
      if (vertical == Glidepath)
        rate = limit(in.pathFpm + limit((in.pathFt - in.altitudeFt) * pathGain, -pathCorrection, pathCorrection),
                     -float(maxRate), 500);
      capturing = vertical == VerticalSpeed || vertical == LevelChange;
      // Pitch moves the flight path a little later than it moves the nose. Commanding from the
      // slowed pitch gives the nose credit at once and stops the pilot chasing the bar.
      float knots = isfinite(in.tasKt) && in.tasKt > 40 ? in.tasKt : 100;
      float pathNow = atanf(in.vsFpm / (knots * 101.269f)) * 57.29578f;
      if (vertical == LevelChange) {
        // Too fast: nose up. The trend damps it, so the bar leads the speed instead of chasing it.
        float want = speedSet() ? selectedSpeed : up ? in.climbKt : in.descentKt, error = iasSmooth - want;
        speedTarget = want;
        command = pitchSmooth + limit(.5f * error + 3 * iasRate, -6, 6);
        // Never away from the altitude while there is speed to give: at worst, level.
        float level = pitchSmooth + limit(-pathNow, -6, 6);
        if (up && error > -10) command = fmaxf(command, level);
        if (!up && error < 10) command = fminf(command, level);
      } else {
        rateTarget = rate;
        float pathWanted = atanf(rate / (knots * 101.269f)) * 57.29578f;
        command = pitchSmooth + limit(pathWanted - pathNow, -6, 6);
      }
    }
    command = limit(command, lowestPitch, highestPitch);
    pitchTarget += (command - pitchTarget) * fminf(1, dt / .4f);
  }

  const char* lateralName() const {
    return lateral == Heading ? "HDG" : lateral == Nav ? "NAV" : lateral == NoLateral ? "--" : "ROL";
  }
  const char* verticalName() const {
    return vertical == Altitude        ? "ALT"
           : vertical == VerticalSpeed ? "VS"
           : vertical == LevelChange   ? "FLC"
           : vertical == Glide         ? "GLD"
           : vertical == Glidepath     ? "PATH"
           : vertical == NoVertical    ? "--"
                                       : "PIT";
  }
  bool lateralFlashing(uint32_t now) const { return lateralRevertedAt && now - lateralRevertedAt < revertFlashMs; }
  bool verticalFlashing(uint32_t now) const { return verticalRevertedAt && now - verticalRevertedAt < revertFlashMs; }
};
