#pragma once
// What every control does, how a touch finds its control, and the logic that runs once a
// frame between the sensors and the screens.

// ---- Stored settings ------------------------------------------------------------------------
bool baroUnsaved = false;  // Changed in Settings and waiting for the write.
uint32_t baroChangedAt = 0;
RememberedFix storedFix{};  // The remembered position as it is in storage.
uint32_t fixStoredAt = 0;
bool hadFix = false;

inline bool plausibleFix(const RememberedFix& f) {
  return f.known && fabs(f.latitude) <= 90 && fabs(f.longitude) <= 180 && (f.latitude != 0 || f.longitude != 0);
}
void loadPanelSettings() {
  prefsReady = prefs.begin("gnc-panel", false);
  baroOffsetFt = altitudeOffset(baroSetting);
  if (!prefsReady) return;
  uint16_t saved = prefs.getUShort("baro_inhg", standardBaro);
  if (saved >= minBaro && saved <= maxBaro) baroSetting = draftBaro = saved;
  baroOffsetFt = altitudeOffset(baroSetting);
  brightness = constrain(prefs.getUChar("brightness", 85), 10, 100);
  autoBrightness = prefs.getBool("auto_bright", false);
  pictureLead = constrain(int(prefs.getUChar("lead", pictureLeadDefault)), 0, pictureLeadMax);
  // Off unless chosen: its roll and pitch are the attitude's, and its yaw sat beside the heading.
  showTelemetry = prefs.getBool("telemetry", false);
  drivingMode = prefs.getBool("driving", false);
  if (drivingMode) logNote("PANEL DRIVING on: never airborne, no terrain alerts");
  heightCallFt = prefs.getUShort("ter_call", 500);
  if (heightCallFt != 300 && heightCallFt != 400 && heightCallFt != 500) heightCallFt = heightCallFt ? 500 : 0;
  soundLevel = unsigned(constrain(int(prefs.getUChar("volume", 2)), 0, int(soundLevels) - 1));
  gps.wantIntegrity = prefs.getBool("waas_integ", true);
  // The compass's installation calibration: with one kept, the sensor's own calibration of its magnetometer
  // is turned off, so the field it was fitted to is the field it goes on measuring.
  compassInstall = compass::Install{};
  if (prefs.getBytesLength("compass") == sizeof(compassInstall)) {
    prefs.getBytes("compass", &compassInstall, sizeof(compassInstall));
    if (!compassInstall.valid()) compassInstall = compass::Install{};
  }
  setMagnetometerSelfCalibration(!compassInstall.valid());
  if (compassInstall.valid())
    logNote("PANEL COMPASS installation calibration kept: offset %.1f uT, scatter %.1f deg",
            compassInstall.offsetUt(), compassInstall.errorDeg);
  if (prefs.getBytesLength("mount") == sizeof(mount)) {
    prefs.getBytes("mount", &mount, sizeof(mount));
    if (!mount.valid()) mount = Mount{};
  }
  podMount = Mount{};
  if (prefs.getBytesLength("mount_pod") == sizeof(podMount)) {
    prefs.getBytes("mount_pod", &podMount, sizeof(podMount));
    if (!podMount.valid()) podMount = Mount{};
  }
  podCompassInstall = compass::Install{};
  if (prefs.getBytesLength("compass_pod") == sizeof(podCompassInstall)) {
    prefs.getBytes("compass_pod", &podCompassInstall, sizeof(podCompassInstall));
    if (!podCompassInstall.valid()) podCompassInstall = compass::Install{};
  }
  profiles::load();  // The aircraft flown, its figures and call sign (AircraftProfiles.h).
  // Stored waypoints are checked before anything is drawn from them.
  // A list stored when Recent held fewer is read as far as it goes.
  size_t recentBytes = prefs.getBytesLength("recents");
  if (recentBytes && recentBytes <= sizeof(recents) && recentBytes % sizeof(Waypoint) == 0) {
    prefs.getBytes("recents", recents, recentBytes);
    recentCount = prefs.getUChar("recent_n", 0);
    if (recentCount > recentBytes / sizeof(Waypoint)) recentCount = 0;
    for (unsigned i = 0; i < recentCount; i++)
      if (!sanitizeWaypoint(recents[i])) recentCount = 0;
  }
  if (prefs.getBytesLength("plan") == sizeof(plan)) {
    prefs.getBytes("plan", &plan, sizeof(plan));
    if (plan.count > planCapacity) plan.count = 0;
    for (unsigned i = 0; i < plan.count; i++)
      if (!sanitizeWaypoint(plan.points[i])) plan.count = 0;
  }
  if (prefs.getBytesLength("last_fix") == sizeof(lastFix)) {
    prefs.getBytes("last_fix", &lastFix, sizeof(lastFix));
    if (!plausibleFix(lastFix)) lastFix = RememberedFix{};
    storedFix = lastFix;
  }
}
void storeBaro() {
  baroUnsaved = false;
  settingsUnsaved = !prefsReady || prefs.putUShort("baro_inhg", uint16_t(baroSetting)) != sizeof(uint16_t);
}
// The Settings altimeter keys repeat while held. The write waits until they have been
// still for a moment so a long press costs one flash write, not thirty.
void setBaro(int hundredths) {
  baroSetting = draftBaro = constrain(hundredths, minBaro, maxBaro);
  baroOffsetFt = altitudeOffset(baroSetting);
  baroUnsaved = true;
  baroChangedAt = stampNow();
}
// The aircraft's figures and call sign are kept with its profile (AircraftProfiles.h).
void storeAircraft() {
  profiles::storeEdits();
}
void storeFlag(const char* name, bool value) {
  if (prefsReady) prefs.putBool(name, value);
}

// ---- Brightness -----------------------------------------------------------------------------
// Backlight percent for an ambient light reading (VEML7700 at gain 1, 100 ms). Equal ratios of
// light give equal steps, the way the eye judges it: a dark cabin sits at the floor, an
// overcast day near the middle, direct sun at full.
constexpr float darkCounts = 4, sunCounts = 6000;
constexpr unsigned dimmest = 15;
inline unsigned ambientBrightness(unsigned counts) {
  float t = logf(fmaxf(float(counts), darkCounts) / darkCounts) / logf(sunCounts / darkCounts);
  return dimmest + unsigned(lroundf(fminf(1, t) * (100 - dimmest)));
}
float ambientLevel = NAN;
uint32_t ambientAt = 0;
// Follows the light slowly, so a hand over the sensor or a cloud shadow does not pump the screen.
void followAmbientLight(uint32_t now) {
  if (!autoBrightness || !freshSample(light.at, 1000) || now - ambientAt < 100) return;
  float dt = ambientAt ? fminf(1, (now - ambientAt) * .001f) : 0;
  ambientAt = now;
  float wanted = float(ambientBrightness(light.counts));
  ambientLevel = isfinite(ambientLevel) ? ambientLevel + (wanted - ambientLevel) * fminf(1, dt / 1.5f) : wanted;
  unsigned next = unsigned(lroundf(ambientLevel));
  if (next == brightness || (abs(int(next) - int(brightness)) < 2 && fabsf(wanted - ambientLevel) > .5f)) return;
  unsigned previous = brightness;
  brightness = next;
  if (!backlight()) brightness = previous;
}
void stepBrightness(int change) {
  unsigned previous = brightness;
  brightness = unsigned(constrain((int(brightness) + 5) / 10 * 10 + change, 10, 100));
  if (!backlight())
    brightness = previous;
  else if (prefsReady)
    prefs.putUChar("brightness", uint8_t(brightness));
}
// Each choice is heard at the new volume, so the level is known as it is set.
void stepSound(int change) {
  soundLevel = unsigned(constrain(int(soundLevel) + change, 0, int(soundLevels) - 1));
  setSoundGain(soundLevelGains[soundLevel]);
  if (prefsReady) prefs.putUChar("volume", uint8_t(soundLevel));
  // Heard at the level chosen, in a voice as the alerts are: the choice is its own test.
  if (soundLevel && !sayPhrase("AUDIO CHECK", true)) playChime();
}

// ---- Once a frame ---------------------------------------------------------------------------
// What the flight director steers from: the same heading and courses the display shows.
bool steeringByApproach() { return flown.flyer.active; }
FdInputs directorInputs() {
  const Shown& s = shown;
  FdInputs in;
  if (s.att) {
    in.bank = s.bank;
    in.pitch = s.pitch;
  }
  if (s.hdg) in.heading = s.heading;
  if (s.course) in.track = north.shown(s.courseTrue);
  in.tasKt = s.tas ? s.tasKt : s.gs ? s.gsKt : NAN;
  if (s.ias) in.iasKt = s.iasKt;
  in.climbKt = aircraft.climbKt;
  in.stallKt = aircraft.stallKt;
  in.descentKt = aircraft.descentKt;
  in.glideKt = aircraft.glideKt;
  if (s.alt) in.altitudeFt = s.altFt;
  if (s.vs) in.vsFpm = s.vsFpm;
  in.leg = navNow.valid && s.course;
  if (in.leg) {
    in.desiredTrack = north.shown(navNow.desiredTrack);
    in.crossTrackNm = navNow.crossTrackNm;
  }
  // An approach steers by its own course, which may be an arc or a hold, and gives the path.
  if (flown.flyer.active) {
    const approach::Guidance& g = flown.guide;
    in.leg = g.valid && s.course && isfinite(g.desiredTrack) && isfinite(g.crossTrackNm);
    if (in.leg) {
      in.desiredTrack = north.shown(g.desiredTrack);
      in.crossTrackNm = g.crossTrackNm;
    }
    if (g.valid && g.onFinal && !g.missed && isfinite(g.pathAltitudeFt) && isfinite(g.pathFpm)) {
      in.pathFt = g.pathAltitudeFt;
      in.pathFpm = g.pathFpm;
    }
  }
  return in;
}
// The year for the magnetic model: from the GPS, else from the remembered fix, else the date
// of the navigation database, which is about when this firmware was built.
float modelYear() {
  if (gps.hasDate() && gps.year >= 2025) return decimalYear(gps.year, gps.month, gps.day);
  if (lastFix.known && lastFix.dated && lastFix.year >= 2025) return decimalYear(lastFix.year, lastFix.month, lastFix.day);
  int year = 0, month = 1, day = 1;
  sscanf(navdata::airportsDate, "%d-%d-%d", &year, &month, &day);
  return decimalYear(year, month, day);
}
// The swing as it stands, fitted: kept for good if it fits, and the sensor's own magnetometer calibration
// turned off; else why not, in the compass's cell and the log.
void finishCompassSwing() {
  if (!compassSwing) return;
  compass::Swing& s = *compassSwing;
  compass::Install fitted;
  compass::Swing::Result r = s.fit(fitted);
  s.stop();
  // The pod's compass, from the same turn. Kept only if it fits: else the panel's, if that does, is the one used.
  if (podSwing && podSwing->active) {
    compass::Install podFitted;
    compass::Swing::Result pr = podSwing->taken ? podSwing->fit(podFitted) : compass::Swing::Collecting;
    podSwing->stop();
    if (pr == compass::Swing::Fitted) {
      podCompassInstall = podFitted;
      installedHeading.reset();
      if (headingCardOfPod) headingFusion.compassChanged();
      else spareHeadingCard.clear(), spareHeadingCardChanged = true;
      if (prefsReady) prefs.putBytes("compass_pod", &podCompassInstall, sizeof(podCompassInstall));
    }
    logNote("PANEL COMPASS pod swing: %s offset=%.1f uT scatter=%.1f deg samples=%lu", compass::Swing::name(pr),
            podFitted.offsetUt(), podFitted.errorDeg, (unsigned long)podSwing->taken);
  }
  if (r == compass::Swing::Fitted) {
    compassInstall = fitted;
    installedHeading.reset();
    if (!headingCardOfPod) headingFusion.compassChanged();
    else spareHeadingCard.clear(), spareHeadingCardChanged = true;
    compassStorageError =
        !prefsReady || prefs.putBytes("compass", &compassInstall, sizeof(compassInstall)) != sizeof(compassInstall);
    setMagnetometerSelfCalibration(false);
    snprintf(compassNote, sizeof(compassNote), "%s", compassStorageError ? "Calibrated, but not stored." : "");
    logNote("PANEL COMPASS installed: offset=%.1f,%.1f,%.1f uT scatter=%.1f deg residual=%.2f uT tilt=%.1f deg "
            "samples=%lu world=%.1f/%.1f uT",
            compassInstall.offset[0], compassInstall.offset[1], compassInstall.offset[2], compassInstall.errorDeg,
            compassInstall.residualUt, s.tiltSpreadDeg(), (unsigned long)s.taken, compassInstall.horizontalUt,
            compassInstall.downUt);
  } else {
    snprintf(compassNote, sizeof(compassNote), "Not calibrated: %s.", compass::Swing::name(r));
    logNote("PANEL COMPASS swing refused: %s covered=%d deg tilt=%.1f deg scatter=%.1f deg samples=%lu",
            compass::Swing::name(r), s.coveredDeg(), s.tiltSpreadDeg(), fitted.errorDeg, (unsigned long)s.taken);
  }
}
double northLatitude = 0, northLongitude = 0;
uint32_t northAt = 0;
// Variation changes by a degree over about fifty miles at most: work it out again after a
// quarter of a degree of travel, and now and then for the date.
void updateNorth(uint32_t now) {
  const Shown& s = shown;
  if (!s.place) {
    north.magnetic = false;
    north.fieldHorizontalUt = north.fieldDownUt = NAN;
    return;
  }
  if (north.magnetic && fabs(s.placeLatitude - northLatitude) < .25 && fabs(s.placeLongitude - northLongitude) < .25 &&
      now - northAt < 600000)
    return;
  wmm::Field field = wmm::field(s.placeLatitude, s.placeLongitude, s.alt ? s.altFt * .0003048f : 0, modelYear());
  float variation = float(atan2(field.east, field.north) * 57.29577951308232);
  if (!isfinite(variation)) return;
  north.variation = variation;
  north.fieldHorizontalUt = float(hypot(field.north, field.east) * .001);
  north.fieldDownUt = float(field.down * .001);
  north.magnetic = true;
  northLatitude = s.placeLatitude;
  northLongitude = s.placeLongitude;
  northAt = now;
}
// Keep the last position the GPS gave, in memory every frame and in storage about once a
// minute while it is moving, once it has stopped for 10 s, and at the moment the fix is lost.
// So the parked aircraft is remembered to within a few metres, wherever the panel is switched off.
// Parked, it is stored once per stop: a fix indoors wanders tens of metres, and following it
// would write the flash every few seconds for as long as the panel sat there.
uint32_t stoppedSince = 0;
bool parkStored = false;
void rememberPosition(uint32_t now) {
  if (!live) return;
  bool fix = gps.hasFix();
  if (fix) {
    lastFix.latitude = gps.latitude;
    lastFix.longitude = gps.longitude;
    lastFix.dated = gps.hasDate() && gps.hasTime();
    if (lastFix.dated) {
      lastFix.year = gps.year;
      lastFix.month = gps.month;
      lastFix.day = gps.day;
      lastFix.hour = gps.hour;
      lastFix.minute = gps.minute;
    }
    lastFix.known = true;
    lastFixAt = now ? now : 1;
  }
  if (!lastFix.known || !prefsReady) {
    hadFix = fix;
    return;
  }
  float movedNm = storedFix.known ? roughNm(storedFix.latitude, storedFix.longitude, lastFix.latitude, lastFix.longitude) : 1e9f;
  bool lost = hadFix && !fix;
  hadFix = fix;
  bool due = !fixStoredAt || now - fixStoredAt >= 60000;
  bool stopped = fix && gps.knots < 2;
  if (!stopped)
    stoppedSince = 0, parkStored = false;
  else if (!stoppedSince)
    stoppedSince = now ? now : 1;
  bool parked = stoppedSince && now - stoppedSince >= 10000 && !parkStored;
  if (parked) parkStored = true;  // Once per stop, stored or already close enough.
  if ((fix && due && movedNm > .054f) || (lost && movedNm > .01f) || (parked && movedNm > .0054f)) {  // 100, 20, 10 m.
    prefs.putBytes("last_fix", &lastFix, sizeof(lastFix));
    storedFix = lastFix;
    fixStoredAt = now ? now : 1;
  }
}
// The nearest runway long enough for this aircraft to land on, for the bar at the bottom.
void updateNearest(uint32_t now) {
  const Shown& s = shown;
  if (!s.place) {
    nearest.known = false;
    nearListCount = 0;
    nearestAt = 0;
    return;
  }
  if (nearestAt && now - nearestAt < 3000) return;
  nearestAt = now ? now : 1;
  NearAirport near[nearCapacity];
  nearListCount = int(nearestAirports(s.placeLatitude, s.placeLongitude, near, nearCapacity, 1, true, runwayLongEnough));
  if (!nearListCount) {
    nearest.known = false;
    return;
  }
  for (int i = 0; i < nearListCount; i++) {
    Nearest& a = nearList[i];
    a.known = true;
    a.airport = airportWaypoint(near[i].index);
    DirectLeg d = directLeg(s.placeLatitude, s.placeLongitude, a.airport.latitude, a.airport.longitude);
    a.nm = float(d.nauticalMiles);
    a.bearing = float(d.trueBearing);
  }
  nearest = nearList[0];
}
void noteMilestones(uint32_t now) {
  auto reached = [&](Milestone m, bool is) {
    if (is && !milestones[m]) milestones[m] = now ? now : 1;
  };
  const PodStatus& pod = framePod;
  reached(FirstPose, freshSample(cabin.poseAt, 500));
  reached(FirstPressure, freshSample(pressure.at, 1200));
  reached(PodLinked, pod.fresh());
  reached(FirstAirspeed, pod.has(PodLink::Airspeed));
  reached(FirstLaser, pod.has(PodLink::Range) || (pod.fresh() && pod.rangeCurrent() && pod.reply.diag.laser == PodLink::NoReturn));
  reached(FirstStatic, altitudeSource == AltitudeSource::Static);
  reached(GpsTalking, gps.fresh());
  reached(GpsFix, gps.hasFix());
}
// Every reading is treated as having been there all along: no arrival is animated. For a
// change of source by hand, and for the desktop renderer.
void settleDisplay() {
  const Shown& s = shown;
  bool is[] = {s.att, s.ias, s.alt, isfinite(s.heightFt)};
  Arrival* each[] = {&attitudeArrival, &speedArrival, &altitudeArrival, &heightArrival};
  for (int i = 0; i < 4; i++) {
    each[i]->was = is[i];
    each[i]->at = 0;
  }
  turnCue.settle(s.turn, s.turnRate);
  placeProfile();
}
// ---- Simulator: jumps and tilt steering ------------------------------------------------------
// Put the simulator over a waypoint, to see the terrain there: the same height above the
// ground (500 ft at least, 650 after a crash), wings level, on the same heading. An airport
// brings its elevation; the simulator then holds still until the terrain under it is read, and
// settleJump() sets its ground there.
void settleSim(bool keepAltitude) {
  simSettling = terrain::fetch;
  simKeepsAltitude = keepAltitude;
  simClearsBy = 0;
  terrain::askHighest = false;
  paused = simSettling;
  jumpedAt = stampNow();
}
// The simulator put somewhere else in one step: the ground the flight director was turning or
// climbing away from is not there, so its escape is over and the bars are back on what is selected.
void simMoved() {
  simJumped(stampNow());
  director.escape = FlightDirector::NoEscape;
  alerts = PanelAlerts{};
  airspaceMoved();
}
// A jump is a new start: nothing of the flight left behind flies on. On Paine's ILS, a start near another
// field kept the approach, its leg and the bars, which banked back for the old final and descended to its
// decision altitude. The approach and a glide end and the bars go off; the leg is the field started near,
// which the start heads for, from where it starts, or none.
void startAfresh(const Waypoint* headedFor = nullptr, double latitude = 0, double longitude = 0) {
  if (flown.flyer.active) stopApproach();
  endGlide(false);
  director.disengage();
  leg = ActiveLeg{};
  if (!headedFor) return;
  flyDirect(*headedFor, -1);
  leg.originPending = false;
  leg.fromLatitude = latitude;
  leg.fromLongitude = longitude;
  leg.lengthNm = float(directLeg(latitude, longitude, headedFor->latitude, headedFor->longitude).nauticalMiles);
}
void jumpTo(const Waypoint& w) {
  if (live) return;
  startAfresh();
  float heightFt = flight.crashed || flight.wheels ? 650 : fmaxf(500, flight.height / flight.foot), heading = flight.heading;
  flight.reset(heightFt);
  flight.heading = heading;
  simLatitude = w.latitude;
  simLongitude = w.longitude;
  if (w.elevationFt != unknownElevation) flight.placeOver(w.elevationFt * flight.foot, true);
  settleSim(false);
  simMoved();
  nearestAt = 0;
  page = Instrument;
}
// Start near an airport: somewhere 1.5 to 4.8 NM out, wings level at the trim speed, 1,500 ft
// over the field and headed straight for it. Once the terrain there is read, settleJump() lifts
// it to 1,000 ft over the highest ground within 1 NM if that is higher: a start on a mountain
// slope would otherwise be flown into the rising ground in its first seconds.
uint32_t nearSeed = 0x9e3779b9;
float nearRandom() {
  nearSeed ^= nearSeed << 13;
  nearSeed ^= nearSeed >> 17;
  nearSeed ^= nearSeed << 5;
  return (nearSeed >> 8) / 16777216.0f;
}
// `u` and `v`, from 0 to 1, pick the spot: how far out across the ring, and which way.
void startNear(const Waypoint& w, float u, float v) {
  if (live || w.kind != AirportPoint) return;
  NearStart s = nearStart(w.latitude, w.longitude, u, v);
  startAfresh(&w, s.latitude, s.longitude);
  bool known = w.elevationFt != unknownElevation;
  flight.reset(known ? 1500 : 2000);
  flight.heading = s.course;
  simLatitude = s.latitude;
  simLongitude = s.longitude;
  if (known) flight.placeOver(w.elevationFt * flight.foot, true);
  flight.trim();
  settleSim(known);  // Without the field's elevation, 2,000 ft over whatever is there.
  simClearsBy = 1000 * flight.foot;
  terrain::askHighest = true;
  simMoved();
  nearestAt = 0;
  page = Instrument;
}
// Each tap of Near: a new spot, from the clock as well as the last one.
void startNear(const Waypoint& w) {
  nearSeed ^= micros() | 1;
  float u = nearRandom(), v = nearRandom();
  startNear(w, u, v);
}
// Whether a mesh was asked for within `metres` of where the simulator now is: the worker is a
// frame or so behind. Its simulator fields are from the simulator's own place, not the panel's
// picture of it, which lags the receiver's fixes by up to 270 ms and drifts without them: the
// first meshes after a jump were of the place left, and a start near Golden was never lifted
// and met the slope in its first second.
bool meshIsHere(const terrain::Mesh& m, float metres) {
  double latitude = simLatitudeNow();
  double north = (m.simLatitude - latitude) * 111320.0;
  double east = remainder(m.simLongitude - simLongitudeNow(), 360.0) * 111320.0 * cos(latitude * 0.017453292519943295);
  return north * north + east * east < double(metres) * metres;
}
// After a jump: the ground is the terrain's under the new position, from the first mesh asked
// for there, once the card has given its finest samples; after 5 s, coarser ones do. With no
// terrain on the card there, the ground stays.
void settleJump(uint32_t now) {
  if (!simSettling) return;
  const terrain::Mesh* m = terrain::front;
  bool waited = now - jumpedAt >= 5000;
  bool known = m && int32_t(m->at - jumpedAt) >= 0 && meshIsHere(*m, 150) && isfinite(m->simGround) &&
               (!simClearsBy || isfinite(m->simHighest)) && (m->simExact || waited);
  if (!known && !waited) return;
  if (known) {
    flight.placeOver(m->simGround, !simKeepsAltitude);
    if (simClearsBy && flight.altitude < m->simHighest + simClearsBy) {
      flight.altitude = m->simHighest + simClearsBy;
      flight.height = flight.altitude - m->simGround;
      flight.trim();
    }
  }
  simClearsBy = 0;
  terrain::askHighest = false;
  simSettling = paused = false;
  alerts = PanelAlerts{};
}
// Tilt steering: the panel's attitude away from its level one is the simulator's. Bank is
// geared up by half again so a turn of the wrist reaches a steep turn, and a degree or so
// either side of level is held level. Without a fresh attitude the simulator keeps its own.
// Every frame: the simulator's ground is the terrain under it, read by the worker at its own
// place for the last mesh. Without a recent one it keeps the ground it has. So it does while
// the card has yet to give the finest samples there and a coarser level stands in, or sea
// level where none is in memory either: a start on the panel took sea level for its ground,
// and flew 214 ft over Toronto instead of 650. After 5 s of that, the coarser ground does.
uint32_t simGroundRoughSince = 0;
void feedSimGround(uint32_t now, float dt) {
  if (live || simSettling) return;
  const terrain::Mesh* m = terrain::front;
  if (!(m && isfinite(m->simGround) && now - m->at < 1500 && int32_t(m->at - jumpedAt) >= 0 && meshIsHere(*m, 1000))) return;
  if (m->simExact)
    simGroundRoughSince = 0;
  else {
    if (!simGroundRoughSince) simGroundRoughSince = now ? now : 1;
    if (now - simGroundRoughSince < 5000) return;
  }
  flight.setGround(m->simGround, dt);
  simGround.slopeEast = m->simSlopeEast;
  simGround.slopeNorth = m->simSlopeNorth;
  simGround.water = m->simWater;
}
void steerByTilt() {
  if (live || !tiltSteering || !tiltReady()) return;
  auto dead = [](float v, float band) { return copysignf(fmaxf(0, fabsf(v) - band), v); };
  flight.commandBank = constrain(dead(remainderf(hand.bank - tiltBank, 360), 1.5f) * 1.5f, -65.f, 65.f);
  flight.commandPitch = constrain(dead(hand.pitch - tiltPitch, 1), -32.f, 32.f);
}

uint32_t steppedAt = 0;
int heldAltitude = INT32_MIN;  // The selected altitude, once the aircraft has reached it.
// GPS trouble in the air is told once, as it starts: a caution, and its phrase, for 8 s. After
// that it stays where the position is shown, in amber, without talking. Interference must hold
// 3 s first: the receiver's detectors flicker. On the ground neither is spoken.
// A fix that comes back for less than 30 s is not back: losing it again is not told again, and the GPS chip
// and the alert list keep showing it. On a drive a fix that came and went every few seconds said GPS LOST 3
// times in 50 s (SNS-168).
struct GpsNotice {
  static constexpr uint32_t sayMs = 8000, holdMs = 3000, backMs = 30000;
  PositionSource was = PositionSource::None;
  uint32_t lostAt = 0, troubleSince = 0, troubleAt = 0;
  uint32_t gpsSince = 0;  // When the position was last from GPS, held since; 0 while it is not.
  bool toldLost = false;  // GPS LOST has been told, and the fix has not been back for `backMs` since.
  bool troubled = false;
  OwedAlert lostTold, troubleTold;  // Each owed from its start until seen, or until the GPS is back.
};
GpsNotice gpsNotice;
void noticeGps(uint32_t now, AlertInputs& a) {
  GpsNotice& g = gpsNotice;
  uint32_t stamp = now ? now : 1;
  PositionSource source = shown.placeSource;
  if (source == PositionSource::Gps) {
    if (!g.gpsSince) g.gpsSince = stamp;
    if (now - g.gpsSince >= GpsNotice::backMs) g.toldLost = false;
  } else {
    g.gpsSince = 0;
  }
  if (source == PositionSource::DeadReckoning && g.was != PositionSource::DeadReckoning) {
    g.lostAt = stamp;
    if (!g.toldLost) g.lostTold.begin();
  }
  if (source != PositionSource::DeadReckoning) g.lostAt = 0, g.lostTold.owed = false;
  g.was = source;
  bool trouble = gps.jammed() || gps.spoofed();
  if (!trouble) {
    g.troubled = g.troubleTold.owed = false;
    g.troubleSince = g.troubleAt = 0;
  } else if (!g.troubled) {
    if (!g.troubleSince) g.troubleSince = stamp;
    if (now - g.troubleSince >= GpsNotice::holdMs) {
      g.troubled = true;
      g.troubleAt = stamp;
      g.troubleTold.begin();
    }
  }
  g.lostTold.step("GPS LOST", alerts.text, GpsNotice::sayMs, now);
  g.troubleTold.step("GPS INTERFERENCE", alerts.text, GpsNotice::sayMs, now);
  bool flying = positionKeeper.flying;
  a.gpsLost = flying && g.lostTold.owed;
  if (a.gpsLost) g.toldLost = true;
  a.gpsInterference = flying && g.troubleTold.owed;
}
void noticeStatic(uint32_t now, AlertInputs& a) {
  StaticNotice& n = staticNotice;
  uint32_t stamp = now ? now : 1;
  if (altitudeDisagree || staticVote.podStuck) {  // Stuck and left out, the pod's port still disagrees.
    n.agreedSince = 0;
    if (!n.since) n.since = stamp;
    if (now - n.since >= StaticNotice::labelMs) n.showing = true;
    if (!n.raised && now - n.since >= StaticNotice::holdMs) {
      n.raised = true;
      n.told.begin();
    }
  } else {
    n.since = 0;
    if (n.showing && !n.agreedSince) n.agreedSince = stamp;
    if (n.showing && now - n.agreedSince >= StaticNotice::clearMs) n = StaticNotice{};
  }
  n.told.step("ALT DISAGREE", alerts.text, StaticNotice::sayMs, now);
  a.altDisagree = positionKeeper.flying && n.told.owed;
}
// The elevation the "500 FT" call is measured from: the runway being landed on. The approach's, while one
// is flown and within 5 NM of its threshold (of the aerodrome when circling); else the nearest surveyed
// threshold within 5 NM in the card's runway store. NAN elsewhere, where the call is measured from the
// terrain store's ground under the fix.
float landingFieldFt(const Shown& s) {
  if (!s.position) return NAN;
  const approach::Procedure& p = flown.flyer.procedure;
  if (flown.flyer.active && isfinite(p.fieldFt)) {
    float x, y;
    p.toPlane(s.latitude, s.longitude, x, y);
    float dx = x - (isfinite(p.tx) ? p.tx : 0), dy = y - (isfinite(p.ty) ? p.ty : 0);
    if (dx * dx + dy * dy <= 25) return p.fieldFt;
  }
  float closest = 25, fieldFt = NAN, latitude = float(s.latitude), longitude = float(s.longitude);
  float across = cosf(latitude * terrain::degree);
  runwaysNear(s.latitude, s.longitude, 8, [&](const terrain::Runway& r) {
    for (int k = 0; k < 2; k++) {
      if (r.elevationFt[k] == -32768) continue;
      float east = remainderf(r.longitude[k] - longitude, 360) * 60 * across, north = (r.latitude[k] - latitude) * 60;
      if (east * east + north * north <= closest) closest = east * east + north * north, fieldFt = r.elevationFt[k];
    }
  });
  return fieldFt;
}
// GPS altitude the height alerts may use: from a 3D fix (CabinGps::hasAltitude), and not doubted by the
// check against the altimeter, which also takes the look-ahead's answer away (noticeTerrain).
bool gpsHeightTrusted(const Shown& s) { return s.gpsAlt && !gpsAltitudeCheck.failing(); }
struct AttitudeNotice {
  uint32_t disagreeAt = 0, shownMs = 0, steppedAt = 0;
};
AttitudeNotice attitudeNotice;
// The attitude shown against the one GPS velocity gives (GpsAttitude.h): only a gross disagreement,
// held, counts. It is said once in flight; the chip on the outside view keeps it in sight.
void noticeAttitude(uint32_t now, float dt, AlertInputs& a) {
  const Shown& s = shown;
  if (simSettling) {
    gpsAttitude.reset();  // The aircraft is being moved, not flown.
    gpsTurn.reset();
    return;
  }
  GpsAttitudeInputs in;
  in.gps = s.position && gps.fixType == 3 && gps.speedAccuracyKt <= 2 &&
           s.placeSource == PositionSource::Gps && !gps.jammed() && !gps.spoofed();
  in.solutions = gps.packets;
  in.epochMs = gps.epoch;
  in.groundKt = gps.knots;
  in.trackDeg = gps.track;
  in.climbFpm = gps.climbFpm;
  in.flying = positionKeeper.flying;
  if (s.att && gesture == Idle) {
    in.bank = s.bank;
    in.pitch = s.pitch;
  }
  in.slipDeg = s.load && s.slip ? s.slipDeg : 0;
  gpsAttitude.update(in, now, dt);
  gpsTurn.update(in, now);
  // Owed until it has been on screen for its 8 s, however long a higher alert keeps it waiting.
  AttitudeNotice& n = attitudeNotice;
  uint32_t step = n.steppedAt ? now - n.steppedAt : 0;
  n.steppedAt = now ? now : 1;
  if (gpsAttitude.disagreeAt != n.disagreeAt) {
    n.disagreeAt = gpsAttitude.disagreeAt;  // A new disagreement, or none.
    n.shownMs = 0;
  } else if (alerts.text && !strcmp(alerts.text, "ATT DISAGREE"))
    n.shownMs += step;
  // The two sources apart with nothing to say which is wrong (AttitudeChain) is said the same way.
  static bool differed = false;
  if (attitudeChain.differ && !differed && !gpsAttitude.disagree) n.shownMs = 0;
  differed = attitudeChain.differ;
  a.attDisagree = positionKeeper.flying && (gpsAttitude.disagree || attitudeChain.differ) && n.shownMs < GpsAttitude::sayMs;
}
void noticeSensors(uint32_t now, AlertInputs& a) {
  SensorNotice& n = sensorNotice;
  uint32_t stamp = now ? now : 1;
  auto watch = [&](bool missing, uint32_t& since, bool& gone, OwedAlert& told) {
    if (!missing) {
      since = 0;
      gone = told.owed = false;
    } else if (!gone) {
      if (!since) since = stamp;
      if (now - since >= SensorNotice::holdMs) gone = true, told.begin();
    }
  };
  auto watchKept = [&](bool missing, bool well, uint32_t& since, uint32_t& wellSince, bool& gone, OwedAlert& told) {
    if (!well)
      wellSince = 0;
    else if (!wellSince)
      wellSince = stamp;
    else if (now - wellSince >= SensorNotice::wellMs)
      since = 0, gone = told.owed = false;
    if (gone) return;
    if (!missing)
      since = 0;
    else {
      if (!since) since = stamp;
      if (now - since >= SensorNotice::holdMs) gone = true, told.begin();
    }
  };
  watch(!shown.att && !shown.attAligning && !booting, n.attitudeSince, n.attitudeGone, n.attitudeTold);
  watch(!strcmp(iasState, "POD LOST"), n.podSince, n.podGone, n.podTold);
  // INOP is the pod answering, with an airspeed sensor it has had before and nothing from it now
  // (PodStatus::unavailable): not a pod still starting, and not a link lost, which is POD LOST's.
  watchKept(!strcmp(iasState, "INOP"), !strcmp(iasState, "LIVE"), n.airspeedSince, n.airspeedWell, n.airspeedGone,
            n.airspeedTold);
  // The pod's word that its cell is low; well again only on a voltage that was read.
  bool mk1b = podBoardFresh && podBoard.mk1b();
  watchKept(mk1b && (podBoard.power & PodLink::CellLow), mk1b && podBoard.cellRead() && !(podBoard.power & PodLink::CellLow),
            n.batterySince, n.batteryWell, n.batteryLow, n.batteryTold);
  n.attitudeTold.step("ATTITUDE FAIL", alerts.text, SensorNotice::sayMs, now);
  n.podTold.step("POD LOST", alerts.text, SensorNotice::sayMs, now);
  n.airspeedTold.step("AIRSPEED FAIL", alerts.text, SensorNotice::sayMs, now);
  n.batteryTold.step("POD BATTERY", alerts.text, SensorNotice::sayMs, now);
  a.attitudeFail = positionKeeper.flying && n.attitudeTold.owed;
  a.podLost = positionKeeper.flying && n.podTold.owed;
  a.airspeedFail = positionKeeper.flying && n.airspeedTold.owed;
  a.podBattery = positionKeeper.flying && n.batteryTold.owed;
}
// Whether the terrain alerts can work (TerrainNotice, PanelAlerts.h), with GPS altitude checked against
// the altimeter (GpsAltitudeCheck). The look-ahead's answer reaches the alerts only when it can: never from
// a GPS altitude the check doubts. A steady difference is the altimeter's setting instead: CHECK ALTIMETER,
// with the alerts left working. Its suggestion is shown on the altimeter, and opening the altimeter card
// while it stands counts as having seen it. Airborne by the panel's state, or before that is known (no height
// yet at a power-on in the air), by flying speed.
// The terrain alerting's test of itself (TerrainSelfTest, PanelAlerts.h): the alert rules against known
// answers, the phrases against their checksum, and the store: its tables as they are in memory now against
// theirs, and whatever of it has failed a checksum since the card was read. `tell`: the pilot asked, and is
// told the result; a failure is told in any case.
void runTerrainTest(bool tell) {
  const char* failed = terrainRulesCheck();
  if (!failed && !voiceClipsIntact()) failed = "the spoken phrases";
  if (!failed && terrain::checkStore) failed = terrain::checkStore();
  if (!failed && __atomic_load_n(&terrain::storeFailed, __ATOMIC_ACQUIRE))
    failed = terrain::storeFault ? terrain::storeFault : "the terrain store";
  terrainSelfTest.finish(failed, tell || failed);
  logNote("PANEL TERRAIN test=%s%s%s by=%s", failed ? "fail" : "pass", failed ? " of=" : "", failed ? failed : "",
          tell ? "pilot" : "power-on");
}
void noticeTerrain(uint32_t now, const terrain::Ahead& ahead, AlertInputs& a) {
  const Shown& s = shown;
  if (terrainSelfTest.result == TerrainSelfTest::NotRun) runTerrainTest(false);
  terrainSelfTest.update(alerts.text, now);
  // The field the altimeter setting is taken to be from: the nearest aerodrome or the ground below,
  // whichever is lower, as more height above it allows more.
  float fieldFt = terrainGroundFt(now);
  if (nearest.known && nearest.airport.elevationFt != unknownElevation)
    fieldFt = fminf(float(nearest.airport.elevationFt), isfinite(fieldFt) ? fieldFt : INFINITY);
  // What the setting is judged by besides the two altitudes (docs/systems/sensors.md, "The altimeter setting
  // check"): the outside air from the SHT41 only, as the chips that stand in for it read warm; the fix's
  // satellites and geometry; and the two static sources against each other.
  SettingEvidence evidence;
  evidence.outsideC = airTemp.source == AirTempSource::Probe ? outsideAirC : NAN;
  evidence.verticalFpm = s.vs ? s.vsFpm : NAN;
  evidence.satellites = gps.satellites;
  evidence.pdop = gps.pdop;
  evidence.interference = gps.jammed() || gps.spoofed();
  evidence.secondStatic = altitudeSource == AltitudeSource::Static && staticPair.compared();
  evidence.staticsAgree = !altitudeDisagree && !staticVote.podStuck && !staticVote.cabinStuck && !staticPair.apart;
  gpsAltitudeCheck.update(s.gpsAlt ? s.gpsAltFt : NAN, gps.verticalAccuracyFt, s.alt ? s.altFt : NAN, fieldFt,
                          baroSetting, alerts.text, now, drivingMode ? carStaticErrorFt(s.gs ? s.gsKt : NAN) : 0,
                          evidence);
  if (page == Altimeter) gpsAltitudeCheck.acknowledge();
  using N = TerrainNotice;
  // Under its speed the look-ahead does not look, on purpose, and nothing is told; inhibited, likewise, but for
  // its chip. At its speed with a fix and no track it cannot look, and that is TERRAIN N/A: asked as one question
  // (terrainLooking), no track read as too slow, and the alerts stopped with nothing said.
  N::Cause cause = __atomic_load_n(&terrain::storeFailed, __ATOMIC_ACQUIRE) ? N::StoreFailed
                   : terrainSelfTest.result == TerrainSelfTest::Failed      ? N::SelfTestFailed
                   : terrainInhibit || drivingMode                          ? N::NotLooking
                   : !terrain::fetch                                        ? N::NoStore
                   : !s.position                                            ? N::NoPosition
                   : !s.gpsAlt                                              ? N::NoGpsAltitude
                   : gpsAltitudeCheck.failing()                             ? N::GpsAltitudeDoubted
                   : !terrainSpeed(s)                                       ? N::NotLooking
                   : !s.trk                                                 ? N::NoPosition
                   : ahead.known                                            ? N::Working
                                                                            : N::NotRead;
  if (simSettling) {  // Held still after a jump, until the ground there is read: nothing to judge yet.
    cause = N::NotLooking;
    gpsAltitudeCheck = GpsAltitudeCheck{};
  }
  terrainLook.looking = cause == N::Working;
  if (cause == N::Working) {
    terrainLook.phase = ahead.phase;
    terrainLook.cautionFt = ahead.cautionFt;
    terrainLook.thresholdNm = ahead.thresholdNm;
    terrainLook.cautionS = ahead.cautionS;
    a.cautionAheadS = ahead.cautionS;
    a.warningAheadS = ahead.warningS;
    a.imminentAheadS = ahead.imminentS;
    a.aheadSpeed = ahead.speed;
    a.obstacleAhead = ahead.obstacle;
    // The premature descent (PanelAlerts::updatePremature): in the phases that have a runway to arrive at,
    // how far its nearest point is, and the height over it by GPS altitude.
    a.approaching = ahead.arriving;
    a.runwayNm = ahead.runwayNm;
    a.overRunwayFt = gpsHeightTrusted(s) && isfinite(ahead.runwayFt) ? s.gpsAltFt - ahead.runwayFt : NAN;
  }
  a.terrainInhibit = terrainInhibit;
  a.driving = drivingMode;
  AirGround::State air = airGroundState.state;
  bool airborne = air == AirGround::Airborne || (air == AirGround::Unknown && positionKeeper.flying);
  terrainNotice.update(airborne, cause, alerts.text, now);
  a.terrainUnavailable = terrainNotice.owes("TERRAIN N/A");
  a.terrainLost = terrainNotice.state != TerrainNotice::Available;
  // A failed test is told on the ground too, where the notice tells nothing: before the flight is when
  // to hear of it.
  a.terrainFailed = terrainNotice.owes("TERRAIN FAIL") || terrainSelfTest.owes(TerrainSelfTest::Failed);
  a.terrainAvailable = terrainNotice.owes("TERRAIN AVAILABLE");
  a.terrainTestPassed = terrainSelfTest.owes(TerrainSelfTest::Passed);
  a.checkAltimeter = gpsAltitudeCheck.owed && gpsAltitudeCheck.advising();
}
// An approach and the director's escape from the ground ahead. The approach steers the director every frame
// (stepApproach), so left alone it would take the bars back onto the final and down its path the frame
// after an escape ended. Instead the escape on the final is a go-around: the missed approach from here, or,
// where the approach has none to fly, the approach ended. Before the final it is ended too: a missed approach
// flown from short of the final fix would lead to a hold beyond the airport. A turn ends it in any case: the
// heading it came out on is held, and nothing leads back along the approach.
void approachEscape(uint8_t was) {
  if (!flown.flyer.active || !director.on) return;
  uint8_t now = director.escaping() ? uint8_t(director.escape) : uint8_t(FlightDirector::NoEscape);
  if (was == FlightDirector::NoEscape && now != FlightDirector::NoEscape && !flown.flyer.missed &&
      (!flown.guide.onFinal || !flown.flyer.goAround(shown.placeLatitude, shown.placeLongitude)))
    stopApproach();
  if (was == FlightDirector::EscapeTurn && now == FlightDirector::NoEscape && flown.flyer.active) stopApproach();
}
// What the director is told of the ground ahead, for its escape: the terrain caution or warning from the
// path ahead, and the ways out the worker tried, from the frame before. And whether the ground is watched
// at all (PanelAlerts::groundWatched): inhibited, or on the glide's landing, no alert would carry an escape
// to its end, and none is flown.
terrain::Ahead lastAhead;
void escapeInputs(FdInputs& in) {
  in.groundAhead = positionKeeper.flying && alerts.groundAhead;
  in.groundWatched = alerts.groundWatched && !terrainInhibit && !drivingMode;
  in.engineOut = glide::panel->active;
  constexpr float feet = 1 / .3048f;
  in.climbClearFt = lastAhead.climbClearM * feet;
  in.leftClearFt = lastAhead.leftClearM * feet;
  in.rightClearFt = lastAhead.rightClearM * feet;
  in.levelClearFt = lastAhead.levelClearM * feet;
  in.levelNeedFt = lastAhead.cautionFt;
  if (shown.alt) in.escapeClimbFpm = climbRateFpm(shown.altFt - baroOffsetFt);
}
// Back to the flight display from whatever page is open, with what was being changed settled as
// that page's own Close settles it: the altimeter card's draft dropped, Settings' changes kept.
void cancelGesture();
void leavePage() {
  if (page == Altimeter) baroSaveError = false;
  if (page == Settings) {
    cancelGesture();
    callSignOpen = false;
    if (baroUnsaved) storeBaro();
    if (aircraftUnsaved) storeAircraft();
  }
  page = Instrument;
}
void giveWayToWarning(bool escapeBegan);
// Everything the display works out from the sensors, in order: what is shown, where north
// is, the leg and its guidance, the flight director, and the one alert.
// How long ago the simulator would have taken off, for a scene that starts in the air (TakeoffWatch::simulated):
// from the nearest aerodrome at the groundspeed now, or as long as a climb at 500 fpm to the height now takes,
// whichever is longer, and never under two minutes.
inline uint32_t simulatedTakeoffAgoMs(const Shown& s) {
  float minutes = 2;
  if (nearest.known && s.gs && s.gsKt > 20) minutes = fmaxf(minutes, nearest.nm / s.gsKt * 60);
  if (s.heightSource != HeightSource::None && isfinite(s.heightFt)) minutes = fmaxf(minutes, float(s.heightFt) / 500);
  return uint32_t(fminf(minutes, 600) * 60000);
}

void stepPanel(uint32_t now) {
  float dt = steppedAt ? fminf(.5f, (now - steppedAt) * .001f) : 0;
  steppedAt = now ? now : 1;
  steerByTilt();
  observe();
  rememberPosition(now);
  updateNorth(now);
  if (compassSwing && compassSwing->active && compassSwing->complete()) finishCompassSwing();
  // A leg chosen before the first fix starts where that fix is.
  if (leg.active && leg.originPending && shown.placeSource != PositionSource::None) {
    leg.fromLatitude = shown.placeLatitude;
    leg.fromLongitude = shown.placeLongitude;
    leg.lengthNm = float(directLeg(shown.placeLatitude, shown.placeLongitude, leg.to.latitude, leg.to.longitude).nauticalMiles);
    leg.originPending = false;
  }
  observe();  // With the north and the leg that were just settled.
  if (navNow.valid) {
    LegGuidance g;
    g.nm = navNow.nm;
    g.bearing = navNow.bearing;
    g.desiredTrack = navNow.desiredTrack;
    g.crossTrackNm = navNow.crossTrackNm;
    g.alongNm = navNow.alongNm;
    if (legComplete(leg, g, plan, shown.gs ? shown.gsKt : 0)) {
      flyPlanLeg(leg.planIndex + 1);
      observe();
    }
  }
  stepApproach(now);
  const Shown& s = shown;
  stepPowerOn(now);
  attitudeArrival.note(s.att && worldReady(now), now);
  speedArrival.note(s.ias, now);
  altitudeArrival.note(s.alt, now);
  heightArrival.note(isfinite(s.heightFt), now);
  // The engine-out glide (GlideScreen.h), and from it the GLIDE tag beside the nearest: wind,
  // the turn, terrain and the arrival height, in place of the still-air sum.
  stepGlide(now);
  stepMenu(now);
  updateNearest(now);
  nearest.glideFt = nearest.known ? glideTagFt(nearest.airport) : NAN;
  for (int i = 0; i < nearListCount; i++) nearList[i].glideFt = nearest.known ? glideTagFt(nearList[i].airport) : NAN;

  // Load, against the limit loads of the aircraft's profile (AircraftData.h): caution from 80 % of either, critical
  // at the limit itself. A 60 degree turn's 2 g is well inside a 3.8 g limit, and says so. Out of either range
  // only 0.1 g inside where it came in, so a load on the edge does not flicker.
  float margin = loadRange == LoadNormal ? 0 : .1f;
  const float limitLoadG = flownAircraft->limitLoadG, limitUnloadG = flownAircraft->limitUnloadG;
  if (!s.load)
    loadRange = LoadNormal;
  else if (s.g >= limitLoadG - (loadRange == LoadCritical ? .1f : 0) || s.g <= limitUnloadG + (loadRange == LoadCritical ? .1f : 0))
    loadRange = LoadCritical;
  else if (s.g >= .8f * limitLoadG - margin || s.g <= .8f * limitUnloadG + margin)
    loadRange = LoadCaution;
  else
    loadRange = LoadNormal;
  turnCue.step(s.turn, s.turnRate, dt, now);

  FdInputs steering = directorInputs();
  holdTunnel(steering);
  escapeInputs(steering);
  uint8_t escapeWas = director.escaping() ? director.escape : FlightDirector::NoEscape;
  director.update(steering, dt, now);
  // An escape over: the head it changed shows what is selected now, and says so with a glow. With nothing
  // set, nothing was changed.
  if (escapeWas != FlightDirector::NoEscape && !director.escaping()) {
    bool turn = escapeWas == FlightDirector::EscapeTurn;
    if (turn ? director.lateralSet() : director.verticalSet()) flashHead(turn ? HeadingEditor : AltitudeEditor);
    boxCue.ringAt = now ? now : 1;  // And the box, with its one green ring: flown, and clear.
  }
  approachEscape(escapeWas);
  bool captured = guidance.step(director, steering, turnCue.rate, dt, now);
  if (captured) boxCue.ringAt = now ? now : 1;
  // Flying what was set. Nothing is rewarded while anything is wrong: the alert is the last frame's.
  float heads[3];
  heldHeads(heads);
  bool wrong = (alerts.text && alerts.level >= PanelAlerts::Caution) || director.escaping();
  if (targetsHeld.step(heads, wrong, dt, now)) {
    if (soundLevel) playAllHeld();  // In place of the capture's pair: the three won together.
  } else if (captured && soundLevel)
    playCapture();
  // The time to each selected target (TimeToGo), steps back with the rewards while anything is wrong. Only while
  // it is flown to at a held rate: the altitude by V/S or FLC, gone at the capture, where the altitude law eases
  // on; the heading while the bars still ask for the whole bank, gone as they roll out onto it. Beyond that,
  // what is left over the rate stands still. The heading's comes only with its rate written (TurnCue).
  {
    const FlightDirector& d = director;
    bool climbing = d.on && (d.vertical == FlightDirector::VerticalSpeed || d.vertical == FlightDirector::LevelChange) &&
                    !glide::panel->active && s.alt && s.vs && !wrong;
    altitudeToGo.step(climbing, d.selectedAltitude - s.altFt, s.vsFpm / 60, 100.f / 60, 80.f / 60, dt);
    float off = s.hdg ? remainderf(d.selectedHeading - s.heading, 360) : NAN;
    float rollOut = FlightDirector::bankLimit(steering.tasKt) / FlightDirector::bankPerDegree + (headingToGo.on ? 0 : 2);
    bool turning = d.on && d.lateral == FlightDirector::Heading && turnCue.written && fabsf(off) > rollOut && !wrong;
    headingToGo.step(turning, off, turnCue.rate, .5f, .5f, dt);
  }
  bool lowOrFinal = (approachFlown() && flown.guide.onFinal) || (isfinite(s.heightFt) && s.heightFt < 1000);
  bool recovering = alerts.recovery();  // As the last frame left it.
  boxCue.step(guidance.dock, director.on && director.valid && !recovering, director.escaping(), dt, now, lowOrFinal);
  boxCue.upset = fmaxf(0, fminf(1, boxCue.upset + (recovering ? dt / .15f : -dt / .6f)));
  stepTunnel(s, dt);
  attitudeFigures.step(s, dt);
  if (editor.open != NoEditor && now - editor.touchedAt > 5000) editor.open = NoEditor;
  editor.slide = fmaxf(0, fminf(1, editor.slide + (editor.open != NoEditor ? dt / .22f : -dt / .18f)));
  // An altitude alert is for leaving an altitude that was reached, not for one just selected.
  // Nor for leaving the minimums: at them the descent below is the landing, the runway in sight.
  bool atMinimums = approachFlown() && flown.guide.onFinal && flown.guide.belowMinimums;
  bool holding = director.on && director.vertical == FlightDirector::Altitude && s.alt &&
                 !director.escaping() && !atMinimums;
  if (!holding || heldAltitude != director.selectedAltitude) heldAltitude = INT32_MIN;
  if (holding && fabsf(s.altFt - director.selectedAltitude) < 100) heldAltitude = director.selectedAltitude;

  AlertInputs a;
  // No attitude alert before the outside view is open: at power-on that is under a second. Nor from an
  // attitude GPS velocity says is wrong (GpsAttitude.h): the recovery it would ask for could be the wrong
  // way round. ATT DISAGREE is said instead, and its chip stays.
  bool attitudeDoubted = positionKeeper.flying && (gpsAttitude.disagree || attitudeChain.differ);
  a.ias = s.ias ? s.iasKt : NAN;
  // Held a second past the pod's word, until the tape has an airspeed again: coming back down through the
  // top of the range the sensor reads at once and the tape takes three readings, and OVERSPEED went for
  // 0.2 s between the two.
  {
    static float least = NAN;
    static uint32_t leastAt = 0;
    float said = podBoardFresh ? podBoard.atLeastKt() : NAN;
    // Believed only with GPS to bear it out, within 60 kt of wind: a sensor stuck at the top of its range, or
    // a pod that is wrong, would otherwise be a standing OVERSPEED with nothing to end it.
    if (isfinite(said) && !(gps.hasFix() && hypotf(gps.knots, gps.climbFpm / 101.27f) >= said - 60)) said = NAN;
    if (isfinite(said)) least = said, leastAt = millis();
    if (s.ias || uint32_t(millis() - leastAt) >= 1000) least = NAN;
    a.iasAtLeast = least;
  }
  // Airborne or not, by the speeds and the height the display is showing. Not for 3 s after a simulator
  // jump or reset (simJumped makes it unknown): the pitot and GPS speeds still read the place left, and
  // a jump from the runway would read as standing at the new place, then as a lift-off from there.
  airGroundState.flyingKt = flyingSpeedKt();
  AirGround::State airWas = airGroundState.state;
  // Driving, a car on the road: the ground, whatever the speeds and the height read (drivingMode).
  if (drivingMode)
    airGroundState.state = airGroundState.candidate = AirGround::Ground;
  else if (!(s.sim && (simSettling || now - jumpedAt < 3000)))
    airGroundState.update(s.ias ? s.iasKt : NAN, s.gs ? s.gsKt : NAN,
                          s.heightSource != HeightSource::None && isfinite(s.heightFt) ? float(s.heightFt) : NAN, now);
  // The take-off for the clock (FlightTimes.h), from the same speeds and with the same pause after a jump.
  if (!(s.sim && (simSettling || now - jumpedAt < 3000))) {
    bool flew = takeoffWatch.flying;
    takeoffWatch.update(s.ias ? s.iasKt : NAN, s.gs ? s.gsKt : NAN, airGroundState.flyingKt, drivingMode,
                        airGroundState.state == AirGround::Airborne, now);
    if (takeoffWatch.flying != flew)
      logNote(flew ? "PANEL LANDED after %s" : "PANEL TAKEOFF %s ago", durationText(flew ? takeoffWatch.elapsedMs(now) : now - takeoffWatch.takeoffAt));
    // The simulator flying with no take-off seen, a scene started in the air: one made up for the clock, from the
    // nearest aerodrome at the groundspeed now, and no sooner than a climb at 500 fpm to the height now would take,
    // at least two minutes ago.
    if (s.sim && !takeoffWatch.known() && airGroundState.state == AirGround::Airborne)
      takeoffWatch.simulated(simulatedTakeoffAgoMs(s), now);
  }
  // Nor on the ground and not moving (parkedForAttitude, PanelAlerts.h): a unit being fitted, levelled or
  // carried to the aircraft is tilted every way, and each tilt was a spoken warning that closed Settings.
  bool parked = parkedForAttitude(drivingMode, airGroundState.state, s.gs ? s.gsKt : NAN);
  if (s.att && attitudeArrival.was && gesture == Idle && !attitudeDoubted && !parked) {
    a.roll = s.bank;
    a.pitch = s.pitch;
  }
  // Landed: the approach flown is over and the director's bars go, as an autopilot's modes do. Nothing they
  // ask is for the runway, and a touch-and-go or the next take-off starts afresh.
  if (airWas == AirGround::Airborne && airGroundState.state == AirGround::Ground) {
    if (approachFlown()) stopApproach();
    if (director.on) director.disengage();
  }
  // Terrain alerts come from GPS and the terrain database on the card: the path ahead, below.
  // Laser AGL only when the look-ahead is blind (PanelAlerts::laserClosure): a downward beam cannot see
  // rising terrain ahead and drops out over water. The simulator feeds them nothing of its own: they hear of
  // its terrain as they would in the air. Only meeting the ground is the simulator's to say, as it ends the
  // flight.
  if (s.sim) a.ground = flight.crashed;
  terrain::Ahead ahead = terrainAhead(s, now);
  settleJump(now);
  noticeTerrain(now, ahead, a);
  // The ways out only from an answer the terrain alerts take: never from a GPS altitude the check doubts.
  lastAhead = terrainLook.looking ? ahead : terrain::Ahead{};
  // The way out PULL UP's chevrons point (PanelAlerts::cue): the director's escape while it flies one, else
  // the one it would choose, so a pilot flying by hand is shown the turn the panel would fly, not a climb
  // into what the climb does not clear.
  {
    int8_t side = 0;
    if (director.escaping())
      side = director.escape == FlightDirector::EscapeTurn ? director.escapeSide : 0;
    else {
      FdInputs in = directorInputs();
      escapeInputs(in);
      if (!lastAhead.known ||
          FlightDirector::chooseEscape(in, glide::panel->active, side) != FlightDirector::EscapeTurn)
        side = 0;
    }
    a.escapeTurn = side;
    a.escapeBank = FlightDirector::escapeBank;
  }
  // The escape flown this frame: its alert is carried until it ends, and goes with it (PanelAlerts::carried).
  a.escaping = director.escaping();
  a.altitudeFt = s.alt ? s.altFt : NAN;
  a.altimeterSetFt = baroOffsetFt;
  a.aglFt = isfinite(s.agl.feet) ? float(s.agl.feet) : NAN;
  // The laser's closure stands in for the look-ahead while it is blind in flight (PanelAlerts::laserClosure).
  a.laserFt = s.heightSource == HeightSource::Laser && isfinite(s.heightFt) ? float(s.heightFt) : NAN;
  a.lookAheadBlind = airGroundState.state == AirGround::Airborne && !terrainLook.looking && !terrainInhibit;
  {
    const glide::Panel& g = *glide::panel;
    a.gliding = g.active;
    float overFt = s.alt && g.to.elevationFt != unknownElevation ? s.altFt - g.to.elevationFt : NAN;
    // Landing: on the last 2 NM to the field, or wherever it is once the field is out of reach and the
    // ground is under 1,000 ft below: then the landing is off the field, and that is where the ground is.
    bool short_ = g.judged && isfinite(g.spareFt) && g.spareFt < 0;
    float aglFt = isfinite(s.gpsAglFt)                   ? s.gpsAglFt
                  : s.heightSource != HeightSource::None ? float(s.heightFt)
                                                         : NAN;
    LandingHere& h = landingHere;
    if (h.on) {
      bool climbing = s.vs && s.vsFpm > 300;
      if (!climbing)
        h.climbingSince = 0;
      else if (!h.climbingSince)
        h.climbingSince = now;
      if (airGroundState.state == AirGround::Ground || aglFt > 1500 ||
          (h.climbingSince && now - h.climbingSince >= 5000))
        h = LandingHere{};
    }
    a.glideLanding =
        h.on ||
        (g.active && ((s.place && overFt < 1000 &&
                       roughNm(s.placeLatitude, s.placeLongitude, g.to.latitude, g.to.longitude) < 2) ||
                      (short_ && aglFt < 1000)));
  }
  a.stallKt = aircraft.stallKt;
  a.flownKt = fminf(aircraft.vyKt, aircraft.approachKt);
  a.vyKt = aircraft.vyKt;
  a.flapsStallKt = aircraft.flapsStallKt;
  // The path through the air, for how far the nose is over it (STALL): the climb against the true airspeed,
  // which is along the path, or against the groundspeed, which is level, without one. The climb is GPS's,
  // as the attitude cross-check takes it, when it is good: the vertical speed's slope over a few seconds of
  // pressure lagged a stall by two, calling it as the nose came up and missing it as the aircraft sank.
  bool gpsClimb = s.position && gps.fixType == 3 && gps.speedAccuracyKt <= 2 &&
                  s.placeSource == PositionSource::Gps && !gps.jammed() && !gps.spoofed() &&
                  isfinite(gps.climbFpm);
  float upKt = gpsClimb ? gps.climbFpm / 101.269f : s.vs ? s.vsFpm / 101.269f : NAN;
  a.pathDeg = s.tas && s.tasKt > 20 ? asinf(fmaxf(-1, fminf(1, upKt / s.tasKt))) * 57.2957795f
              : s.gs && s.gsKt > 20 ? atan2f(upKt, s.gsKt) * 57.2957795f
                                    : NAN;
  a.airspeedGapKt = positionKeeper.flying ? positionKeeper.airspeedGapKt : NAN;
  a.loadG = s.load ? s.g : NAN;
  a.alongMps2 = freshSample(cabin.alongAt, 300) ? cabin.along : NAN;
  a.cautionKt = aircraft.cautionKt;
  a.neverExceedKt = aircraft.neverExceedKt;
  a.holdErrorFt = heldAltitude != INT32_MIN ? s.altFt - heldAltitude : NAN;
  // TAWS Class B's height modes. GPS altitude with a 3D fix that the altimeter does not doubt
  // (gpsHeightTrusted), never dead reckoning and never the laser: Mode 1 over the terrain store's ground, the
  // "500" over the runway being landed on. Mode 3 takes the altimeter, which is good for a loss over seconds,
  // from where the aircraft left the ground.
  bool gpsHeight = gpsHeightTrusted(s);
  a.height = gpsHeight ? s.gpsAglFt : NAN;
  a.sinkFpm = s.vs ? -s.vsFpm : NAN;
  float fieldFt = gpsHeight ? landingFieldFt(s) : NAN;
  a.fieldHeight = !gpsHeight ? NAN : isfinite(fieldFt) ? s.gpsAltFt - fieldFt : s.gpsAglFt;
  a.heightCallFt = heightCallFt;
  a.fieldRefFt = fieldFt;
  a.airGround = airGroundState.state;
  a.latitude = s.place ? float(s.placeLatitude) : NAN;
  a.longitude = s.place ? float(s.placeLongitude) : NAN;
  a.track = s.trk ? s.track : NAN;
  a.approachCall = approachCallout(now);
  a.missedApproach = approachFlown() && flown.guide.valid && flown.guide.missed;
  a.missedFieldFt = flown.flyer.procedure.fieldFt;
  a.belowPath = approachBelowPath();
  approachStepFloor(s, a.belowStepFt, a.stepFloorFt, a.stepFix);
  noticeGps(now, a);
  noticeStatic(now, a);
  noticeAttitude(now, dt, a);
  noticeSensors(now, a);
  if (!simSettling) alerts.update(a, now);  // Not over the old ground's height after a jump.
  // The ground ahead raised this frame: the escape begins with it, this frame, as the next frame's update
  // would. The director steps before the alerts do, so without this TERRAIN showed for a frame with no way out,
  // its line the phase's clearance ("Take-off · 100 ft clearance") and not the escape's (ALR-191).
  if (!director.escaping() && alerts.groundAhead && positionKeeper.flying) {
    FdInputs in = directorInputs();
    holdTunnel(in);
    escapeInputs(in);
    director.stepEscape(in, 0, now ? now : 1);
    director.settle();
    director.escapeWithinLimits();
    approachEscape(FlightDirector::NoEscape);
  }
  // The ground no longer watched (inhibited, the glide's landing): nothing carries the escape's alert, and the
  // escape ends with it, this frame, as the next frame's would (escapeInputs). Not flown, so no green ring.
  if (director.escaping() && !alerts.groundWatched) {
    FdInputs in = directorInputs();
    director.endEscape(in, now, false);
    director.settle();
  }
  // The escape's colour, from the alert now on screen: red while PULL UP drives it, amber under the caution.
  boxCue.alertStep(director.escaping(), alerts.pullUpShown(), dt);
  terrain::warning = alerts.level == PanelAlerts::Warning && alerts.terrain == PanelAlerts::Pull;
  terrain::alerted = alerts.terrain >= PanelAlerts::Closing;
  giveWayToWarning(escapeWas == FlightDirector::NoEscape && director.escaping());
  // What was told, into the log: the banner as it now stands and the alert list's rows.
  alertLog.step(shown, now, alerts.text, alertTint(alerts.level), flightChips(shown));

  noteMilestones(now);
  if (booting) evaluateStartup(now);
}

// ---- Actions --------------------------------------------------------------------------------
void cancelGesture() {
  if (gesture != Idle) alignmentNote = gesture == Levelling ? "Level cancelled." : "Nose alignment cancelled.";
  gesture = Idle;
}
unsigned heldRepeats = 0;  // How many times the held key has repeated: long holds step faster.
inline void directorTick() {
  if (soundLevel) playTick();
}
// The sheet's minus and plus, from the target set or, unset, from what the aircraft is doing. Held, the
// heading and the speed run by fives, and the altitude, after a while, by 500s.
void stepDirector(int direction) {
  editor.touchedAt = frameNow;
  // A tap is one; held, to the next multiple of five, then by fives.
  auto byFives = [&](float base) {
    int at = int(lroundf(base));
    return float(!heldRepeats ? at + direction : direction > 0 ? (at / 5 + 1) * 5 : at % 5 ? at / 5 * 5 : at - 5);
  };
  if (editor.open == HeadingEditor)
    changeHeading(byFives(headingBase()));
  else if (editor.open == AltitudeEditor) {
    if (!director.verticalSet()) director.selectedAltitude = int(altitudeBase());
    director.adjustAltitude(direction * (heldRepeats > 10 ? 500 : 100));
  } else if (editor.open == SpeedEditor)
    changeSpeed(byFives(speedBase()));
  else
    return;
  directorTick();
}
// Clear: the open sheet's target unset. On a leg the director stops steering it, and the leg stays.
void clearTarget(DirectorEditor e) {
  if (e == HeadingEditor) director.clearLateral();
  if (e == AltitudeEditor) director.clearVertical();
  if (e == SpeedEditor) director.clearSpeed();
}
// FLC, or one of the rates. Already on the way, the change of method keeps going there.
void chooseRate(int choice) {
  editor.touchedAt = frameNow;
  director.levelChange = choice == 0;
  if (choice > 0) director.setRate(directorRates[constrain(choice, 1, rateChoices - 1) - 1]);
  FdInputs in = directorInputs();
  if ((director.vertical == FlightDirector::VerticalSpeed || director.vertical == FlightDirector::LevelChange) &&
      isfinite(in.altitudeFt))
    director.aim(in.altitudeFt);
  directorTick();
}
// Dragging a bug: the strip and the tapes move it under the finger, the sheet's ribbon slides
// the scale the other way. Small moves are fine, big ones go faster. A press that never moves
// is a tap, taken when the finger lifts: it opens the target's sheet.
enum DirectorDrag : uint8_t { NoDrag, StripDrag, TapeDrag, SpeedDrag, RibbonDrag };
DirectorDrag directorDrag = NoDrag;
// A warning is flown on the attitude: every page and the menu give way to the flight display at
// once, the map as it always has. The page does not come back by itself afterwards: the climb goes
// on past the warning, and a page sliding back over the attitude then would take it away again.
// A warning, for as long as it is up, and an escape from the ground ahead, the frame it begins (under a
// caution, which closes nothing of itself): the flight display, with nothing open over it. On Approaches the
// TERRAIN banner covered half the Fly key and left the rest of it live while the box turned away.
void giveWayToWarning(bool escapeBegan) {
  if (!escapeBegan && (!alerts.text || alerts.level != PanelAlerts::Warning)) return;
  // The simulator's GROUND CONTACT has nothing left to fly, and stays until it is started again: held to the flight
  // display under it, the menu shut every frame and the Simulator page's restart could not be reached.
  if (!escapeBegan && simGroundContact()) return;
  menu.open = false;
  editor.open = NoEditor;
  directorDrag = NoDrag;
  if (page != Instrument) leavePage();
}
bool dragMoved = false;
int dragAtX = 0, dragAtY = 0;  // Where the finger landed.
float dragFrom = 0;            // The target when it did.
long dragDetent = 0;
// What a drag sets: the strip the heading, the speed tape the speed, the ribbon its sheet's target.
inline DirectorEditor dragTarget(DirectorDrag kind) {
  return kind == StripDrag ? HeadingEditor : kind == TapeDrag ? AltitudeEditor : kind == SpeedDrag ? SpeedEditor : editor.open;
}
inline long detentOf(DirectorEditor e) {
  return e == HeadingEditor ? long(director.selectedHeading) / 5
         : e == SpeedEditor ? (director.speedSet() ? long(director.selectedSpeed) : -1)
                            : long(director.selectedAltitude);
}
void startDirectorDrag(DirectorDrag kind) {
  directorDrag = kind;
  dragMoved = false;
  DirectorEditor e = dragTarget(kind);
  dragFrom = e == HeadingEditor ? headingBase() : e == SpeedEditor ? speedBase() : altitudeBase();
  dragDetent = detentOf(e);
  if (kind == RibbonDrag) editor.touchedAt = frameNow;
}
inline float accelerated(float px, float unit) {
  float a = fabsf(px), v = a / unit;
  if (a > 70) v += (a - 70) / unit * 1.6f;
  return copysignf(v, px);
}
inline float snapHeading(float v) {  // Tens are sticky.
  float tens = roundf(v / 10) * 10;
  return fabsf(v - tens) <= 1.5f ? tens : roundf(v);
}
void dragDirector(int x, int y) {
  float dx = float(x - dragAtX), dy = float(y - dragAtY);
  if (!dragMoved && dx * dx + dy * dy < 64) return;  // Within 8 px it may still be a tap (tapReach).
  dragMoved = true;
  DirectorEditor e = dragTarget(directorDrag);
  if (directorDrag == RibbonDrag) editor.touchedAt = frameNow;
  // The column sheets' ribbons run as the tapes do: dragged down, the scale brings the higher figures in.
  if (directorDrag == StripDrag)
    changeHeading(snapHeading(dragFrom + accelerated(dx, HPD)));
  else if (directorDrag == RibbonDrag && e == HeadingEditor)
    changeHeading(snapHeading(dragFrom - accelerated(dx, 3)));
  else if (directorDrag == RibbonDrag && e == AltitudeEditor)
    changeAltitude(dragFrom + accelerated(dy, .3f));
  else if (directorDrag == RibbonDrag && e == SpeedEditor)
    changeSpeed(dragFrom + accelerated(dy, 3));
  else if (directorDrag == TapeDrag)
    changeAltitude(dragFrom + accelerated(-dy, .3f));
  else if (directorDrag == SpeedDrag)
    changeSpeed(dragFrom + accelerated(-dy, 3));
  long detent = detentOf(e);
  if (detent != dragDetent) directorTick();
  dragDetent = detent;
}
DirectorEditor sheetClosedByTouch = NoEditor;  // The sheet the finger down shut, so its own lift does not reopen it.
// A tap on the strip, a tape, a head or a reading opens that target's sheet; a second tap shuts it. On the
// waypoint's bug the tap flies direct to it instead.
void tapDirector() {
  if (directorDrag == StripDrag && shown.hdg) {
    float to = headingToWaypoint();
    if (isfinite(to) && isfinite(navNow.view)) {
      float bugX = CX + fmaxf(-stripReach, fminf(stripReach, navNow.view)) * HPD;
      if (fabsf(dragAtX - bugX) < (fabsf(navNow.view) > stripReach ? 18 : 16)) {
        goDirect();
        flashHead(HeadingEditor);
        directorTick();
        return;
      }
    }
  }
  DirectorEditor e = dragTarget(directorDrag);
  if (directorDrag == RibbonDrag || e == sheetClosedByTouch) return;
  act(DirectorSheet, e);
}
// The controls that belong to the open sheet. A touch on anything else closes it.
inline bool sheetAction(Action a) {
  return a == DirectorSheet || a == DirectorStep || a == DirectorPick || a == DirectorRateSet || a == DirectorRibbon ||
         a == DirectorClear;
}
// The figures of the aircraft profile, in the order Settings shows them.
float* aircraftFigure(int index) {
  // The speeds: the limits and arcs, then the speeds to fly, from the take-off to the glide and FLC's two.
  // Then the performance section's: the glide ratio, the height to arrive with and the landing distance.
  float* figures[] = {&aircraft.flapsStallKt, &aircraft.stallKt,   &aircraft.flapsLimitKt, &aircraft.cautionKt,
                      &aircraft.neverExceedKt, &aircraft.rotateKt,  &aircraft.vyKt,         &aircraft.approachKt,
                      &aircraft.glideKt,       &aircraft.climbKt,   &aircraft.descentKt,    &aircraft.glideRatio,
                      &aircraft.arriveFt,      &aircraft.landingFt};
  return figures[constrain(index, 0, aircraftFigures - 1)];
}
// Two taps put away an advisory or the airspace told of: read, and in the way of what is behind it. One tap
// still does what it did (CHECK ALTIMETER's opens the altimeter card, the airspace strip's the map), once
// doubleTapMs have gone by with no second: the price of telling the two apart. Only what informs is put
// away so; a caution or a warning goes when what it names is put right.
constexpr uint32_t doubleTapMs = 400;
struct NoticeTap {
  bool waiting = false;
  uint8_t single = 0;  // The action one tap does there.
  uint32_t at = 0;
} noticeTap;
// The advisory on screen, put away by the pilot. What owed it its time stops owing.
void putAdvisoryAway() {
  if (alerts.level != PanelAlerts::Advisory || !alerts.text) return;
  logNote("Advisory put away: %s", alerts.text);
  if (!strcmp(alerts.text, "CHECK ALTIMETER")) gpsAltitudeCheck.dismiss();
  if (!strcmp(alerts.text, "TERRAIN AVAILABLE")) terrainNotice.dismiss();
  if (!strcmp(alerts.text, "TERRAIN TEST OK")) terrainSelfTest.dismiss();
  alerts.dismiss(millis());
}
void act(Action action, int arg) {
#ifdef PANEL_ACTION_SEEN
  PANEL_ACTION_SEEN(
      action, arg);  // The desktop flights log what was pressed (tests/Flights.cpp); the panel defines none.
#endif
  // Every action in the log: in the road test the flight director went on and off four times in
  // two seconds and nothing said what had done it.
  blackbox::event(blackbox::Pressed, int32_t(uint32_t(action) << 16 | (uint32_t(arg) & 0xffff)));
  loopWhere.action = uint8_t(action), loopWhere.actionArg = uint8_t(arg), loopWhere.actionMs = millis();  // Kept through a crash.
  // A two-step confirmation lasts only until the next touch on anything else.
  if (action != ClearMount) confirmClear = false;
  if (action != CompassClear) confirmCompassClear = false;
  if (action != ForgetPod) confirmForget = false;
  if (action != ForgetPhone) confirmForgetPhone = false;
  if (action != ZeroPitot) confirmZero = false;
  if (action != PlanClear) confirmPlanClear = false;
  if (action != EndRoute) confirmEndRoute = false;
  if (action != AircraftReset) confirmAircraftReset = false;
  if (action != TerrainInhibit) confirmInhibit = false;
  if (action != DeleteLogs) confirmDelete = false;
  if (action != ApproachStop) approachPage.confirmStop = false;
  *zeroNote = 0;
  // The menu goes with whatever is touched, its page keys included. What it only switches (the
  // director, the simulator's pause, End route's first touch) leaves it open, so the change is seen.
  bool menuStays = menu.open && (action == OpenMenu || action == PauseSim || (action == EndRoute && !confirmEndRoute));
  if (menuStays)
    menu.usedAt = stampNow() ? stampNow() : 1;  // Not openedAt: the guard against a bouncing finger is for the opening touch only.
  else
    menu.open = false;
  switch (action) {
    case OpenMenu:
      if (!menu.open) openMenu(stampNow());  // A touch on the open menu itself only keeps it open.
      break;
    case CloseMenu: break;
    case OpenEmergency:
      if (page != Emergency) emergencyReturn = page == MapPage ? MapPage : Instrument;
      page = Emergency;
      editor.open = NoEditor;
      directorDrag = NoDrag;
      break;
    case CloseEmergency: page = emergencyReturn; break;
    case OpenSettings: page = Settings; break;
    case OpenSystems:
      page = Settings;
      tab = SystemsTab;
      break;
    case OpenGpsDetail:
      page = Settings;
      tab = SystemsTab;
      systemRow = gpsRow;
      break;
    case OpenDirect: openDirect(); break;
    case DirectNearest: openDirectAt(arg); break;
    case OpenPlan: openDirect(PlanList); break;
    case OpenMap:
      directorDrag = NoDrag;
      openMap();
      break;
    case OpenAirspace:
      directorDrag = NoDrag;
      openAirspaceTold();
      break;
    case TapNotice:
      // The second of two taps on the same notice puts it away; the first waits for it (serviceControls).
      if (noticeTap.waiting && noticeTap.single == uint8_t(arg) && millis() - noticeTap.at < doubleTapMs) {
        noticeTap.waiting = false;
        act(PutAway, arg);
      } else
        noticeTap = {true, uint8_t(arg), millis()};
      break;
    case PutAway:
      if (arg == OpenAirspace)
        dismissAirspace();
      else
        putAdvisoryAway();
      break;
    case CloseMap: closeMap(); break;
    case MapUpSet:
      setMapUp(arg);
      directorTick();
      break;
    case MapRange:
      mapState.range = constrain(mapState.range + (arg ? 1 : -1), 0, mapRangeCount - 1);
      directorTick();
      break;
    case MapRecentre:
      mapState.panned = false;
      mapState.panEast = mapState.panNorth = 0;
      directorTick();
      break;
    case MapTouch: startMapDrag(dragAtX, dragAtY); break;
    case MapProfile:  // 1 the map, 2 the profile, 0 the other of the two.
      mapState.profileOpen = arg ? arg == 2 : !mapState.profileOpen;
      if (mapState.profileOpen) {  // The sheets belong to the map.
        mapState.selected = false;
        closeAirspaceSheet();
      }
      directorTick();
      break;
    // The profile sets the altitude as the tape does.
    case ProfileTouch:
      if (!shown.alt) break;
      mapDrag = ProfileDrag;
      setAltitudeFromProfile(dragAtY);
      directorTick();
      break;
    case MapPick:
      if (mapState.pick == NoPick) break;
      if (mapState.pick == PickAltitude)
        changeAltitude(float(mapState.pickAltitude));
      else {
        director.levelChange = false;
        director.setRate(1000);
        FdInputs in = directorInputs();
        if (director.vertical == FlightDirector::VerticalSpeed && isfinite(in.altitudeFt)) director.aim(in.altitudeFt);
      }
      flashHead(AltitudeEditor);
      directorTick();
      break;
    case MapFlyDirect:
      flyDirectFromMap();
      directorTick();
      break;
    case MapCloseSheet:
      mapState.selected = false;
      closeAirspaceSheet();
      break;
    case LandHere:
      landingHere = LandingHere{};
      landingHere.on = true;
      break;
    case NotLandingHere: landingHere = LandingHere{}; break;
    case TerrainTest:  // On the ground: its "Terrain system test OK" is not for a cockpit in flight.
      if (airGroundState.state != AirGround::Airborne) runTerrainTest(true);
      break;
    case TerrainInhibit:
      if (terrainInhibit)
        terrainInhibit = false;
      else if (confirmInhibit) {
        terrainInhibit = true;
        confirmInhibit = false;
      } else
        confirmInhibit = true;
      if (!confirmInhibit) logNote("PANEL TERRAIN inhibit=%d", int(terrainInhibit));
      break;
    case EndTerrainInhibit:
      terrainInhibit = false;
      logNote("PANEL TERRAIN inhibit=0");
      break;
    case ToggleDriving:
      storeFlag("driving", drivingMode = !drivingMode);
      logNote("PANEL DRIVING %s", drivingMode ? "on" : "off");
      break;
    case EndDriving:
      storeFlag("driving", drivingMode = false);
      logNote("PANEL DRIVING off");
      break;
    case OpenAlertLog:
      alertLogOpen = true;
      alertLogPage = 0;
      editor.open = NoEditor;
      break;
    case AlertLogPage:
      alertLogPage = arg ? alertLogPage + 1 : (alertLogPage > 0 ? alertLogPage - 1 : 0);
      break;
    case CloseAlertLog:
      alertLogOpen = false;
      break;
    case TimerTap: stopWatch.tap(millis(), doubleTapMs); break;
    case OpenBaro:
      draftBaro = baroSetting;
      baroReturn = page;
      baroSaveError = false;
      page = Altimeter;
      break;
    case BaroStep: draftBaro = constrain(draftBaro + baroSteps[arg & 3], minBaro, maxBaro); break;
    case BaroStandard: draftBaro = standardBaro; break;
    case BaroUseGps:
      if (int gps = gpsCardSetting()) draftBaro = gps;
      break;
    case BaroCancel:
      baroSaveError = false;
      page = baroReturn;
      break;
    case BaroSet:
      baroSaveError = draftBaro != baroSetting &&
                      (!prefsReady || prefs.putUShort("baro_inhg", uint16_t(draftBaro)) != sizeof(uint16_t));
      if (!baroSaveError) {
        baroSetting = draftBaro;
        baroOffsetFt = altitudeOffset(baroSetting);
        baroUnsaved = false;
        page = baroReturn;
      }
      break;

    // The flight director has no switch: each target is set and cleared on its own sheet, which a tap on
    // its head, its reading or its scale opens. One sheet at a time; the same tap again shuts it.
    case DirectorSheet: {
      DirectorEditor e = DirectorEditor(constrain(arg, int(HeadingEditor), int(SpeedEditor)));
      editor.open = editor.open == e ? NoEditor : e;
      editor.touchedAt = frameNow;
      if (editor.open != NoEditor) editor.shown = editor.open;
      break;
    }
    case DirectorStep: stepDirector(arg ? 1 : -1); break;
    case DirectorPick: {
      Pick picks[pickCapacity];
      int count = directorPicks(editor.open, picks);
      if (arg < count) {
        applyPick(picks[arg]);
        flashHead(pickTarget(picks[arg].kind));
        directorTick();
        editor.open = NoEditor;
      }
      break;
    }
    case DirectorClear:
      clearTarget(editor.open);
      directorTick();
      editor.open = NoEditor;
      break;
    case DirectorRateSet: chooseRate(arg); break;
    case DirectorRibbon: startDirectorDrag(RibbonDrag); break;
    case StripTouch: startDirectorDrag(StripDrag); break;
    case TapeTouch: startDirectorDrag(TapeDrag); break;
    case SpeedTouch: startDirectorDrag(SpeedDrag); break;
    case GoToWaypoint:
      if (goDirect()) {
        flashHead(HeadingEditor);
        directorTick();
      }
      break;

    case CloseSettings: leavePage(); break;
    case ShowFlight: leavePage(); break;
    case SelectTab:
      if (baroUnsaved) storeBaro();
      if (aircraftUnsaved) storeAircraft();
      tab = Tab(constrain(arg, 0, tabCount - 1));
      callSignOpen = false;  // What was typed and not kept is let go.
      if (tab != CalibrateTab) cancelGesture();
      if (tab == BlackboxTab) blackbox::attention = false;  // Seen.
      if (tab == StorageTab) storage::refresh = true;  // The card's task counts its folders again.
      break;
    case BaroNudge: setBaro(baroSetting + (arg ? 1 : -1)); break;
    case BaroQuickStandard: setBaro(standardBaro); break;
    case PictureNudge:
      pictureLead = constrain(pictureLead + (arg ? -1 : 1), 0, pictureLeadMax);
      if (prefsReady) prefs.putUChar("lead", uint8_t(pictureLead));
      break;
    case Dimmer: stepBrightness(-10); break;
    case Brighter: stepBrightness(10); break;
    case ToggleAutoBrightness:
      autoBrightness = !autoBrightness;
      storeFlag("auto_bright", autoBrightness);
      ambientLevel = NAN;
      ambientAt = 0;
      if (!autoBrightness && prefsReady) {  // Back to the level that was set by hand.
        brightness = constrain(prefs.getUChar("brightness", 85), 10, 100);
        backlight();
      }
      break;
    case ToggleTelemetry: storeFlag("telemetry", showTelemetry = !showTelemetry); break;
    case SetSound: stepSound(constrain(arg, 0, int(soundLevels) - 1) - int(soundLevel)); break;
    case AircraftField: aircraftRow = constrain(arg, 0, aircraftFigures - 1); break;
    case AircraftSection:
      aircraftSection = constrain(arg, 0, aircraftSections - 1);
      // The figure open is one of the section's: VREF in the speeds, the glide ratio in performance.
      if (aircraftSection == 0 && aircraftRow >= aircraftSpeedFigures) aircraftRow = 7;
      if (aircraftSection == 1 && aircraftRow < aircraftSpeedFigures) aircraftRow = 11;
      break;
    case AircraftStrip: {
      int perPage = stripSlots - 1;
      aircraftStripFirst += perPage;
      if (aircraftStripFirst >= int(profiles::entryCount)) aircraftStripFirst = 0;
      break;
    }
    case SelectAircraft:
      if (unsigned(arg) < profiles::entryCount && profiles::entries[arg].usable && strcmp(profiles::entries[arg].id, flownAircraft->id)) {
        char id[aircraftIdLength];
        snprintf(id, sizeof(id), "%s", profiles::entries[arg].id);  // The list is made again as it is chosen.
        profiles::choose(id);
      }
      break;
    case SetHeightCall:
      heightCallFt = heightCalls[constrain(arg, 0, 3)];
      if (prefsReady) prefs.putUShort("ter_call", uint16_t(heightCallFt));
      break;
    case AircraftAdjust: {
      // A change that would put the speeds out of order is refused.
      float* figure = aircraftFigure(aircraftRow);
      float before = *figure, step = figure == &aircraft.glideRatio ? .1f
                                     : figure == &aircraft.landingFt ? 50
                                     : figure == &aircraft.arriveFt  ? 100
                                                                     : 1;
      *figure = roundf((before + (arg ? step : -step)) * 10) / 10;
      if (!aircraft.sane())
        *figure = before;
      else {
        aircraftUnsaved = true;
        aircraftChangedAt = stampNow();
      }
      break;
    }
    case OpenCallSign:
      memcpy(callSignDraft, callSign, sizeof(callSignDraft));
      confirmAircraftReset = false;
      callSignOpen = true;
      break;
    case CallSignKey: {
      size_t n = strlen(callSignDraft);
      if (n < callSignLength && callSignCharacter(char(arg))) callSignDraft[n] = char(arg), callSignDraft[n + 1] = 0;
      break;
    }
    case CallSignBackspace: {
      size_t n = strlen(callSignDraft);
      if (n) callSignDraft[n - 1] = 0;
      break;
    }
    case CallSignClear: callSignDraft[0] = 0; break;
    case CallSignDone:
      memcpy(callSign, callSignDraft, sizeof(callSign));
      callSignOpen = false;
      storeAircraft();
      break;
    case CallSignCancel: callSignOpen = false; break;
    case AircraftReset:
      if (confirmAircraftReset) {
        aircraft = flownAircraft->figures;  // The profile's own; the call sign stays.
        confirmAircraftReset = false;
        storeAircraft();
      } else
        confirmAircraftReset = true;
      break;
    case SelectSystem: systemRow = constrain(arg, 0, systemRows - 1); break;
    case OpenSystemRow:
      tab = SystemsTab;
      systemRow = constrain(arg, 0, systemRows - 1);
      break;
    case SelectCalibration: calibrationRow = constrain(arg, 0, calibrationRows - 1); break;
    case ToggleCsv:
      csv = !csv;
      if (csv) Serial.println("CSV,ms,ax,ay,az,gx,gy,gz,mx,my,mz,hPa,ALS");
      break;
    case ToggleWaasIntegrity: storeFlag("waas_integ", gps.wantIntegrity = !gps.wantIntegrity); break;  // CabinGps sends it.

    case LevelMount:
      // One tap starts it and it finishes itself (observeGesture): the unit has to be still for a second,
      // which a tap is not, so the level is never taken from the moment of the touch. A second tap cancels.
      if (gesture == Levelling) {
        gesture = Idle;
        alignmentNote = "Level cancelled.";
      } else if (gesture == Idle) {
        gesture = Levelling;
        levelStartedAt = millis();
        levelSteadySince = 0;
        alignmentNote = "";
      }
      break;
    case DetectFront:
      if (gesture == Levelling) break;  // Its key is disabled meanwhile.
      if (gesture != Idle)
        cancelGesture();
      else if (freshSample(hand.poseAt, 500)) {
        startElevation[0] = hand.pitch;
        startElevation[1] = lateralElevation();
        gesture = Raise;
        alignmentNote = "";
      }
      break;
    case ClearMount:
      if (confirmClear) {
        mount = Mount{};
        podMount = Mount{};
        if (prefsReady) prefs.putBytes("mount_pod", &podMount, sizeof(podMount));
        gesture = Idle;
        confirmClear = false;
        alignmentNote = "Factory sensor axes restored.";
        storeMount("reset");
      } else
        confirmClear = true;
      break;
    case SaveCompass: requestCompassSave(); break;
    case CompassSwing:
      if (compassSwing && compassSwing->active) {
        compassSwing->stop();
        if (podSwing) podSwing->stop();
        snprintf(compassNote, sizeof(compassNote), "Swing cancelled.");
        logNote("PANEL COMPASS swing cancelled at %d deg", compassSwing->coveredDeg());
        break;
      }
      if (!compassSwing) compassSwing = psram::make<compass::Swing>();
      if (!compassSwing) {
        snprintf(compassNote, sizeof(compassNote), "No memory for the swing.");
        break;
      }
      compassSwing->start();
      if (attitudeChain.compassExpected || framePod.has(PodLink::Compass)) {
        if (!podSwing) podSwing = psram::make<compass::Swing>();
        if (podSwing) podSwing->start();
      }
      *compassNote = 0;
      logNote("PANEL COMPASS swing started");
      break;
    case CompassFit:
      if (compassSwing && compassSwing->active && compassSwing->enough()) finishCompassSwing();
      break;
    case CompassClear:
      if (!confirmCompassClear) {
        confirmCompassClear = compassInstall.valid();
        break;
      }
      confirmCompassClear = false;
      compassInstall = compass::Install{};
      podCompassInstall = compass::Install{};
      if (prefsReady) prefs.putBytes("compass_pod", &podCompassInstall, sizeof(podCompassInstall));
      installedHeading.reset();
      headingFusion.compassChanged();
      compassStorageError =
          !prefsReady || prefs.putBytes("compass", &compassInstall, sizeof(compassInstall)) != sizeof(compassInstall);
      setMagnetometerSelfCalibration(true);
      snprintf(compassNote, sizeof(compassNote), "Installation calibration cleared.");
      logNote("PANEL COMPASS installation calibration cleared");
      break;
    case ZeroPitot:
      if (!stoppedForZero()) {
        confirmZero = false;
        break;
      }
      if (!confirmZero) {
        confirmZero = true;
        break;
      }
      confirmZero = false;
      if (!requestPitotZero()) snprintf(zeroNote, sizeof(zeroNote), "Pod not connected.");
      break;

    case PairPod: podStorageError = !selectPod(displayedPods[constrain(arg, 0, 2)].id); break;
    case ForgetPod:
      if (confirmForget) {
        podStorageError = !selectPod("");
        confirmForget = false;
      } else
        confirmForget = true;
      break;
    case ForgetPhone:
      if (confirmForgetPhone) {
        forgetPhone();
        confirmForgetPhone = false;
      } else
        confirmForgetPhone = true;
      break;

    case UseLive:
    case UseSim:
      if (action == UseSim && live) simSensors.begin(stampNow());  // Its sensors power up with it.
      if ((action == UseLive) != live) sourceChanged();
      live = action == UseLive;
      // Going live, the cabin's sensors are read before anything is worked out from them. Left for a
      // frame with the simulator's readings, the panel took the simulator's fix for the aircraft's: it
      // showed the simulator's place as its last position, and at the "loss" of that fix a frame later
      // stored it as the last known position.
      if (live) takeReadings(stampNow());
      booting = false;
      simSettling = false;
      alerts = PanelAlerts{};
      director.disengage();
      nearestAt = northAt = 0;
      north.magnetic = false;
      stepPanel(stampNow());
      settleDisplay();
      break;
    case PauseSim: paused = !paused; break;
    case ClearFaults:
      for (int i = 0; i < simFaultCount; i++) *simFault(i) = simFaultNormal(i);
      break;
    case OpenSimulator: page = SimulatorPage; break;
    case CloseSimulator: leavePage(); break;
    case SimStart:
      if (live) act(UseSim, 0);
      act(arg ? HighReset : LowReset, 0);
      break;
    case ToggleFault:
      if (bool* f = simFault(arg)) *f = !*f;
      break;
    case FaultGroup:
      if (arg >= 0 && arg < simFaultGroupCount) simFaultGroup = uint8_t(arg);
      break;
    case LowReset:
    case HighReset:
      flight.reset(action == LowReset ? 650 : 5000);
      settleSim(false);
      simMoved();
      page = Instrument;
      break;
    case SimThrottle:
      flight.throttle = arg == 0 ? 0 : arg == 2 ? 1 : flight.throttleFor(flight.trimKt * flight.knot / sqrtf(flight.density() / flight.seaLevel));
      flight.cruiseThrottle = arg == 1 ? flight.throttle : flight.cruiseThrottle;
      break;
    case LevelSim:
      flight.commandBank = flight.commandPitch = 0;
      if (tiltSteering && tiltReady()) levelTilt();
      page = Instrument;
      break;
    case SimSteer:
      tiltSteering = arg == 1 && tiltReady();
      if (tiltSteering) levelTilt();
      break;
    case JumpTo:
      if (!hasChosen) break;
      jumpTo(chosen);
      rememberRecent(chosen);
      break;
    case StartNear:
      if (!hasChosen) break;
      startNear(chosen);
      rememberRecent(chosen);
      break;

    case CloseDirect: page = Instrument; break;
    case OpenApproach: openApproach(); break;
    case CloseApproach: page = approachPage.back; break;
    case ApproachTab:
      approachPage.view = ApproachView(arg);
      if (arg == NearestApproaches) refreshApproachNearest();
      if (arg == SearchApproaches) searchApproachAirports();  // Distances from here, now.
      break;
    case ApproachRow:
      if (approachPage.view == SearchApproaches) {
        unsigned i = unsigned(approachPage.hitPage) * approachHitsPerPage + unsigned(arg);
        if (i < approachPage.hitCount) openApproachAirport(approachPage.hits[i].index);
      } else if (approachPage.view == NearestApproaches) {
        if (arg < int(approachPage.nearCount)) approachPage.nearSelected = arg;
      } else if (browsed.data) {
        int k = approachPage.listPage * int(approachRowsPerPage) + arg;
        if (k < int(browsed.block->approaches)) openApproachDetail(k);
      }
      break;
    case ApproachAirport:
    case ApproachBriefBest:
    case ApproachFlyBest: {
      ApproachPage& pg = approachPage;
      if (pg.nearSelected >= int(pg.nearCount) || !browse(pg.near[pg.nearSelected].index)) break;
      int best = pg.best[pg.nearSelected].approach;
      if (action == ApproachAirport) {
        pg.view = AirportApproaches;
        pg.selected = best;
        if (best >= 0) pg.listPage = best / int(approachRowsPerPage);
      } else if (action == ApproachBriefBest) {
        openApproachDetail(best);
      } else if (best >= 0 && flyApproach(unsigned(best), defaultJoin(browsed, browsed.approaches[best]))) {
        page = approachPage.back;
      }
      break;
    }
    case ApproachFly:
      if (approachPage.selected >= 0 && flyApproach(unsigned(approachPage.selected), approachPage.from)) page = approachPage.back;
      break;
    case ApproachJoin:
      if (approachPage.selected >= 0)
        approachPage.from = (approachPage.from + 1) % joinChoices(browsed.approaches[approachPage.selected]);
      break;
    case ApproachListPage: {
      if (approachPage.view == SearchApproaches) {
        int pages = int((approachPage.hitCount + approachHitsPerPage - 1) / approachHitsPerPage);
        approachPage.hitPage = constrain(approachPage.hitPage + (arg ? 1 : -1), 0, pages > 0 ? pages - 1 : 0);
        break;
      }
      int pages = browsed.data ? int((browsed.block->approaches + approachRowsPerPage - 1) / approachRowsPerPage) : 1;
      approachPage.listPage = constrain(approachPage.listPage + (arg ? 1 : -1), 0, pages > 0 ? pages - 1 : 0);
      break;
    }
    case ApproachGoAround:
      goAroundApproach();
      page = approachPage.back;
      break;
    case ApproachStop:
      if (!approachPage.confirmStop) {
        approachPage.confirmStop = true;
        break;
      }
      stopApproach();
      if (approachPage.view != ApproachDetail) {
        approachPage.view = NearestApproaches;
        refreshApproachNearest();
      }
      break;
    case ApproachDetailTab:
      approachPage.tab = constrain(arg, 0, approachDetailTabs - 1);
      approachPage.legsPage = 0;
      break;
    case ApproachBack: approachPage.view = AirportApproaches; break;
    case ApproachLegsPage: approachPage.legsPage = arg ? approachPage.legsPage + 1 : approachPage.legsPage > 0 ? approachPage.legsPage - 1 : 0; break;  // Drawing caps it.
    case ApproachKey:
      if (arg == ' ' || isalnum(arg)) approachSearchKey(char(toupper(arg)));
      break;
    case ApproachBackspace: approachSearchBackspace(); break;
    case ApproachClear:
      *approachPage.query = 0;
      searchApproachAirports();
      break;
    case DirectTab: showDirectTab(arg); break;
    case DirectRow: {
      unsigned index = unsigned(directPage) * rowsPerPage() + unsigned(arg);
      if (index >= directRows()) break;
      if (directTab == PlanList && planSelected == int(index)) {  // A second tap lets go of it.
        planSelected = -1;
        hasChosen = false;
        break;
      }
      chosen = directRow(index);
      hasChosen = true;
      if (directTab == PlanList) planSelected = int(index);
      break;
    }
    case DirectPage: {
      unsigned perPage = rowsPerPage();
      int pages = int((directRows() + perPage - 1) / perPage);
      directPage = constrain(directPage + (arg ? 1 : -1), 0, pages > 0 ? pages - 1 : 0);
      break;
    }
    case DirectField:
      editLongitude = arg;
      replaceValue = true;
      break;
    case DirectKey: directKey(constrain(arg, 0, 11)); break;
    case DirectBackspace: directBackspace(); break;
    case DirectClear: directClear(); break;
    case SearchKey:
      if (arg == ' ' || isalnum(arg)) searchKey(char(arg));
      break;
    case SearchBackspace: searchBackspace(); break;
    case SearchClear:
      *query = 0;
      runSearch();
      break;
    case DirectActivate: activateDirect(); break;
    case AddToPlan:
      // What was typed has done its work: the next key starts the next waypoint.
      if (addChosenToPlan()) queryUsed = directTab == SearchList && *query;
      break;
    case PlanInsert:
      if (planSelected >= 0 && plan.count < planCapacity) {
        planInsertAt = planSelected;
        *query = 0;  // A new search for the place to put in.
        hitCount = 0;
        showDirectTab(SearchList);
      }
      break;
    case PlanReverse:
      plan.reverse();
      if (planSelected >= 0) planSelected = plan.count - 1 - planSelected;
      planEdited();
      break;
    case DirectShow: showKind(arg == 4 ? -1 : arg); break;
    case DirectView:
      directMapShown = arg == 1;
      fitDirectMap();
      break;
    case DirectMapPick: pickDirectRow(unsigned(arg)); break;  // No key does this: a tap on a mark (pickDirectMap).
    case DirectMapZoom: zoomDirectMap(arg == 1); break;
    case DirectMapFit: fitDirectMap(); break;
    case DirectMapTouch: startDirectMapDrag(dragAtX, dragAtY); break;
    case PlanMove:
      if (planSelected >= 0) {
        planSelected = int(plan.move(unsigned(planSelected), arg ? 1 : -1));
        directPage = planSelected / int(rowsPerPage());
        planEdited();
      }
      break;
    case PlanRemove:
      if (planSelected >= 0) {
        plan.remove(unsigned(planSelected));
        planSelected = -1;
        hasChosen = false;
        planEdited();
      }
      break;
    case PlanClear:
      if (confirmPlanClear) {
        plan.count = 0;
        planSelected = -1;
        confirmPlanClear = false;
        planEdited();
      } else
        confirmPlanClear = true;
      break;
    case PlanFly: flyPlan(); break;
    case SelectSession: blackboxRow = constrain(arg, 0, int(blackbox::sessionCount)); break;
    case MarkLog: blackbox::mark(); break;
    case DeleteLogs:  // Every earlier session on the card, after a second press.
      if (!confirmDelete) {
        confirmDelete = true;
        break;
      }
      confirmDelete = false;
      blackboxRow = 0;
      blackbox::deleteRequested = true;
      break;
    case OpenUsbDisk:
      if (usbdisk::allowed(shown.ias, shown.iasKt, shown.gs, shown.gsKt)) usbdisk::requested = true;
      break;
    case UsbDiskCancel: usbdisk::cancelled = true; break;
    case EndRoute:
      // Beside Close, and it throws the route away: the first touch asks, the second does it.
      if (!confirmEndRoute) {
        confirmEndRoute = true;
        break;
      }
      confirmEndRoute = false;
      leg = ActiveLeg{};
      page = Instrument;
      break;
    case GlideTo: {
      // One of the Emergency page's fields. Only from the open page: never from a stale key.
      // The page goes back to where it came from, to fly it.
      uint16_t airport = glide::panel->offer[constrain(arg, 0, glide::Panel::offers - 1)];
      if (page == Emergency && airport != glide::noAirport) {
        page = emergencyReturn;
        glideTo(airportWaypoint(airport));
      }
      break;
    }
    case GlideEnd:
      endGlide(true);
      if (page == Emergency) page = emergencyReturn;
      break;
    default: break;
  }
}

// ---- Touch ----------------------------------------------------------------------------------
// The control under a point. A touch that just misses still finds the nearest control
// within `reach` pixels: fingers in a moving cockpit are not precise.
constexpr int reach = 10;
int targetAt(int x, int y) {
  int best = -1, bestMiss = reach + 1;
  for (int i = int(targetCount) - 1; i >= 0; i--) {  // The control painted last is on top.
    const Target& t = targets[i];
    int dx = x < t.x ? t.x - x : x >= t.x + t.w ? x - (t.x + t.w - 1) : 0;
    int dy = y < t.y ? t.y - y : y >= t.y + t.h ? y - (t.y + t.h - 1) : 0;
    int miss = dx > dy ? dx : dy;
    if (!miss) return i;
    if (miss < bestMiss) {
      bestMiss = miss;
      best = i;
    }
  }
  return best;
}
struct TouchState {
  bool down = false, dragging = false, repeating = false;
  bool horizon = false;  // Landed on the outside view, on no control: a tap there does nothing.
  int x = 0, y = 0, startX = 0, startY = 0;
  float bank = 0, pitch = 0;
  Target held{};
  uint32_t pressedAt = 0, repeatedAt = 0;
};
TouchState touch;
constexpr uint32_t repeatDelayMs = 450, repeatEveryMs = 90;

// A finger landed. Runs the control under it, or starts a simulator drag on the horizon.
void touchDown(int x, int y, uint32_t now) {
  touches++;
  touch.down = true;
  touch.dragging = touch.repeating = touch.horizon = false;
  touch.x = touch.startX = x;
  touch.y = touch.startY = y;
  touch.pressedAt = touch.repeatedAt = now;
  heldRepeats = 0;
  directorDrag = NoDrag;
  mapDrag = NoMapDrag;
  dmapDragging = false;
  dragAtX = x;
  dragAtY = y;
  touch.held = Target{};
  if (menu.open && int32_t(now - menu.openedAt) < int32_t(menuGuardMs)) return;
  int hit = targetAt(x, y);
  bool sheetWasOpen = editor.open != NoEditor || alertLogOpen;
  // The alert log is a sheet: a touch off it shuts it, and does only that; one on it, off its keys, does nothing.
  // Gone with the flight display, whatever took it away.
  if (alertLogOpen && (page != Instrument || menu.open)) alertLogOpen = false;
  if (alertLogOpen) {
    Action a = hit >= 0 ? Action(targets[hit].action) : NoAction;
    if (a != AlertLogPage && a != CloseAlertLog) {
      bool on = x >= alertLogX && x < alertLogX + alertLogW && y >= alertLogY && y < alertLogY + alertLogH;
      if (!on) alertLogOpen = false;
      return;
    }
  }
  sheetClosedByTouch = NoEditor;
  if (editor.open != NoEditor && (hit < 0 || !sheetAction(Action(targets[hit].action)))) {
    sheetClosedByTouch = editor.open;
    editor.open = NoEditor;
  }
  // The altimeter's card is a sheet too: a touch off it cancels the edit, and does only that.
  if (hit < 0 && page == Altimeter &&
      (x < baroCardX || x >= baroCardX + baroCardW || y < baroCardY || y >= baroCardY + baroCardH)) {
    act(BaroCancel, 0);
    return;
  }
  if (hit >= 0) {
    touch.held = targets[hit];
    touch.repeating = touch.held.repeat;
    // The screen under the finger may be about to change. Controls register again with the next frame.
    targetCount = 0;
    act(Action(touch.held.action), touch.held.arg);
    return;
  }
  // The outside view, between the tapes and under the heading strip. A tap there does nothing; in the
  // simulator a finger there may be about to steer.
  bool outside = page == Instrument && !menu.open && x > 110 && x < 690 && y > 58 && y < 345;
  touch.horizon = outside && !sheetWasOpen && !powerOn.running;
  if (outside && !live) {
    touch.dragging = true;
    touch.bank = flight.commandBank;
    touch.pitch = flight.commandPitch;
  }
}
void touchMove(int x, int y) {
  touch.x = x;
  touch.y = y;
  if (directorDrag != NoDrag) {
    dragDirector(x, y);
    return;
  }
  if (mapDrag == PanDrag) {
    dragMap(x, y);
    return;
  }
  if (dmapDragging) {
    dragDirectMap(x, y);
    return;
  }
  if (mapDrag == ProfileDrag) {
    int before = director.selectedAltitude;
    setAltitudeFromProfile(y);
    if (director.selectedAltitude != before) directorTick();
    return;
  }
  if (!touch.dragging) return;
  if (tiltSteering) return;  // The panel's tilt flies it; a finger only taps.
  flight.commandBank = constrain(touch.bank + (x - touch.startX) * .28f, -65.f, 65.f);
  flight.commandPitch = constrain(touch.pitch + (touch.startY - y) * .18f, -32.f, 32.f);
}
// A tap: down and up within this, and the finger where it landed. A hand steadied on the glass in
// rough air rests longer or slides, and opens nothing.
constexpr uint32_t tapMs = 600;
constexpr int tapReach = 8;
// And held at least this: a finger's touch spans several of the touch controller's reports, a car's vibration
// or a cable's brush gave one. In the road test such brushes switched the director, then on a tap
// of the outside view, four times in two seconds; now a brush opens no target's sheet.
constexpr uint32_t tapLeastMs = 50;
void touchUp() {
  // A tap on the outside view does nothing: in the simulator, what its first pixels of travel steered is undone.
  if (touch.horizon && page == Instrument && abs(touch.x - touch.startX) < tapReach && abs(touch.y - touch.startY) < tapReach &&
      millis() - touch.pressedAt < tapMs && !live && touch.dragging) {
    flight.commandBank = touch.bank;
    flight.commandPitch = touch.pitch;
  }
  uint32_t held = millis() - touch.pressedAt;
  if (directorDrag != NoDrag && !dragMoved && held < tapMs && held >= tapLeastMs) tapDirector();
  directorDrag = NoDrag;
  // A tap on the map that never moved picks the place under it.
  if (mapDrag == PanDrag && !mapMoved && page == MapPage) pickPlace(mapDownX, mapDownY);
  mapDrag = NoMapDrag;
  // So does a tap on direct-to's map, held as a finger holds one: a brush picks nothing.
  if (dmapDragging && !dmapMoved && page == Direct && directMapOpen() && held >= tapLeastMs) pickDirectMap(dmapDownX, dmapDownY);
  dmapDragging = false;
  touch.down = touch.dragging = touch.repeating = touch.horizon = false;
  heldRepeats = 0;
}
// True while the finger now down will do something as it lifts: the frame after the lift is
// then worth hurrying.
inline bool liftActs() {
  return touch.down && ((directorDrag != NoDrag && !dragMoved) || (mapDrag == PanDrag && !mapMoved) || (dmapDragging && !dmapMoved));
}
// Call every pass while the finger is down: a held +/- key keeps stepping.
void touchHeld(uint32_t now) {
  if (touch.down && editor.open != NoEditor && (touch.repeating || directorDrag == RibbonDrag)) editor.touchedAt = now;
  if (!touch.down || !touch.repeating || now - touch.pressedAt < repeatDelayMs || now - touch.repeatedAt < repeatEveryMs)
    return;
  touch.repeatedAt = now;
  heldRepeats++;
  act(Action(touch.held.action), touch.held.arg);
}
// Housekeeping that follows the controls: delayed writes and automatic brightness.
void serviceControls(uint32_t now) {
  if (baroUnsaved && !touch.down && now - baroChangedAt > 1500) storeBaro();
  if (aircraftUnsaved && !touch.down && now - aircraftChangedAt > 1500) storeAircraft();
  profiles::tick();  // What the card's task found in aircraft/.
  followAmbientLight(now);
  // One tap on a notice, and no second: what one tap does there.
  if (noticeTap.waiting && now - noticeTap.at >= doubleTapMs) {
    noticeTap.waiting = false;
    if (noticeTap.single != NoAction) act(Action(noticeTap.single), 0);
  }
}
// Settle everything the frame shows. Call once, then drawPage() for the whole frame or once
// for each band of it.
void prepareFrame(uint32_t now) {
  frameNow = now;
  framePod = readPodStatus();
  stepPanel(now);
  // Airspace: the heads-up is worked out on every page; the map works out its own (AirspaceMap.h).
  if (page != MapPage) {
    PerfTimer t{35};
    airspaceAway(now);
  }
  airspaceView();
  if (page == Instrument || page == Altimeter) {
    PerfTimer t{30};
    prepareFlight(now);
  }
  else if (page == Direct && directTab == NearestList && (now - nearbyAt > 3000 || nearbyShown != nearestShow))
    refreshNearby();
  else if (page == Approaches && approachPage.view == NearestApproaches && now - approachPage.nearAt > 5000)
    refreshApproachNearest();
  else if (page == MapPage) {
    uint32_t t = micros();
    prepareMap(now);
    mapTimes.prepare += micros() - t;
  }
}
void drawPage() {
  if (usbdisk::phase != usbdisk::Off)
    drawUsbDisk();
  else if (navinstall::showing())
    drawNavInstall();
  else if (page == Settings)
    drawSettings();
  else if (page == Direct)
    drawDirect();
  else if (page == Altimeter)
    drawBaroEditor();
  else if (page == MapPage)
    drawMap();
  else if (page == Emergency)
    drawEmergency();
  else if (page == SimulatorPage)
    drawSimulator();
  else if (page == Approaches)
    drawApproach();
  else
    drawFlight();
  if (page == Settings || page == Direct || page == Emergency || page == Approaches || page == SimulatorPage) drawPageAlert();
  PerfTimer t{29};
  drawMenu();
}
