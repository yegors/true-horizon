#pragma once
#include "SimSensors.h"

// From the sensors' reports to the instruments: airspeed, altitude and vertical speed, laser
// height and heading. One path for the cabin's real sensors and for the simulator's (SimSensors.h):
// only where the reports come from differs, so whatever the instruments do in the simulator they
// do in the air. The panel, the web showcase and the desktop checks all run this.

// The simulator's sensors, fed from the simulated aircraft while the simulator flies.
SimSensors simSensors;

// Where the reports come from: the cabin's sensors, or the simulator's.
inline PodStatus sourcePod() {
  return live ? readPodStatus() : simSensors.pod;
}
inline double sourceDownAt(uint32_t at) {
  return live ? cabinDownAt(at) : simSensors.imu.downAt(at);
}
inline void sourceSpeed(float metresPerSecond, float checkMetresPerSecond = NAN, float pathDeg = NAN) {
  if (live)
    setAttitudeSpeed(metresPerSecond, checkMetresPerSecond, pathDeg);
  else
    simSensors.imu.setSpeed(metresPerSecond, millis(), checkMetresPerSecond, pathDeg);
}

AltitudeFeed altitudeFeed;
// The simulator moved the aircraft somewhere else in one step. No aircraft gets there in a frame and no
// sensor of a real one ever reports it: what the sensors integrate, and the altitude filter and the
// vertical speed's slope, start again from the new place, as at power-on. Without this a 2,000 ft move
// reads as 80,000 fpm for seconds, and whatever follows the vertical speed (the profile's projected
// path, the director's climb) follows that.
void simJumped(uint32_t now) {
  simSensors.jumped(now);
  altitudeTape.reset();
  verticalSpeed.reset();
  gpsAttitude.reset();
  headingFusion.restart();
  // Neither on the ground nor in the air until seen again here: a jump from the runway is not a lift-off.
  airGroundState = AirGround{};
  takeoffWatch = TakeoffWatch{};  // Nor is it a take-off, nor the flight left a landing.
  // A new flight, as far as terrain is concerned: nothing to tell of the place left.
  terrainNotice = TerrainNotice{};
  gpsAltitudeCheck = GpsAltitudeCheck{};
  staticVote = StaticVote{};
  staticPair = StaticPair{};
}
// The panel changed between the cabin's sensors and the simulator's: other sensors, somewhere else,
// as at power-on. The tape and the vertical speed start again (else a 900 ft drop read -30,000 fpm),
// what was learned of the cabin sensor's offset belongs to the sensors left behind, and so do the
// position keeper's place, wind and "flying": on the bench after the simulator, the panel standing
// still showed the simulator's 10 kt wind, and with no fix indoors it would have dead-reckoned on
// from the simulator's place.
void sourceChanged() {
  airTemp = AirTempFeed{};
  altitudeTape.reset();
  verticalSpeed.reset();
  altitudeFeed.handover = AltitudeHandover{};
  staticVote = StaticVote{};
  staticPair = StaticPair{};
  staticNotice = StaticNotice{};
  gpsAttitude.reset();
  positionKeeper = PositionKeeper{};
  headingFusion.restart();
  airGroundState = AirGround{};
  takeoffWatch = TakeoffWatch{};
  terrainNotice = TerrainNotice{};
  gpsAltitudeCheck = GpsAltitudeCheck{};
}
// Altitude tape and V/S follow one pressure source at a time: pod static when healthy, else cabin. The
// hand-over between them, and what a hole in the samples does, are AltitudeFeed's (AirInstruments.h).
void updateAltitude(const PodStatus& pod) {
  bool podOk = pod.has(PodLink::Pressure) && pod.synchronized;
  float podHpa = pod.reply.pressurePa * .01f;
  bool cabinOk = freshSample(pressure.at, 1200);
  // GPS's change of altitude says which port has stuck (StaticVote): the pod's, and the cabin's stands in.
  staticVote.update(altitudeFeed.handover.disagree, podOk ? pressureAltitudeFt(podHpa) : NAN,
                    cabinOk ? pressureAltitudeFt(pressure.hPa) : NAN,
                    gps.hasAltitude() ? gps.altitudeFt : NAN, altitudeFeed.handover.cabinOffsetFt, millis());
  // And through their learned difference, which a slow drift of either leaves (StaticPair): what the setting
  // check needs to tell a sensor from the setting.
  staticPair.update(podOk ? pressureAltitudeFt(podHpa) : NAN, cabinOk ? pressureAltitudeFt(pressure.hPa) : NAN,
                    liveIas, altitudeFeed.handover.disagree, millis(), verticalSpeed.fpm,
                    int32_t(pressure.at - pod.pressureAt));
  if (staticVote.podStuck && cabinOk) podOk = false;
  altitudeFeed.update(millis(), podOk, podHpa, pod.pressureAt, cabinOk, pressure.hPa, pressure.at, altitudeTape,
                      verticalSpeed);
  altitudeSource = altitudeFeed.source;
  altitudeStandIn = altitudeFeed.standingIn();
  altitudeDisagree = altitudeFeed.handover.disagree;
}
// Bench, USB 'X<ms>': the instruments see no new reply from the pod until then, as when a weak link drops
// them. What they had goes on ageing, so every instrument does what it does in a real hole.
uint32_t podHoleUntil = 0;
PodStatus instrumentPodStatus() {
  static PodStatus held;
  if (podHoleUntil && int32_t(millis() - podHoleUntil) < 0) return held;
  podHoleUntil = 0;
  return held = sourcePod();
}
// The compass card the heading fusion learned (HeadingFusion.h), kept across power-offs: one for the car and
// one for the aircraft, as their iron is not the same. Written seldom, at a stop, so flash is not worn and a
// write never lands mid-manoeuvre.
inline const char* headingCardKey(bool driving) { return driving ? "hdg_card_car" : "hdg_card_air"; }
void loadHeadingCard() {
  bool driving = drivingMode;
  headingCardDriving = driving;
  headingFusion.deviation.clear();
  float stored[compass::Deviation::storedFloats];
  const char* key = headingCardKey(driving);
  if (prefsReady && prefs.getBytesLength(key) == sizeof(stored) && prefs.getBytes(key, stored, sizeof(stored)) == sizeof(stored) &&
      headingFusion.deviation.load(stored))
    logNote("PANEL HEADING %s compass card kept: %d of 12 sectors, %.0f deg at its worst", driving ? "car" : "aircraft",
            headingFusion.deviation.sectorsLearned(), headingFusion.deviationWorst());
}
void storeHeadingCard(uint32_t now) {
  if (!prefsReady) return;
  float stored[compass::Deviation::storedFloats];
  headingFusion.deviation.store(stored);
  prefs.putBytes(headingCardKey(headingCardDriving == 1), stored, sizeof(stored));
  headingFusion.deviationChanged = false;
  headingCardStoredAt = now ? now : 1;
  logNote("PANEL HEADING compass card kept: %d of 12 sectors, %.0f deg at its worst",
          headingFusion.deviation.sectorsLearned(), headingFusion.deviationWorst());
}
// The heading from the gyro, the compass and the GPS track (HeadingFusion.h). The compass it is given is the
// best magnetic heading the steps before found, before the ribbon: the installed swing's, the field the model
// vouched for, or the sensor's own fusion. What it makes of them is the heading shown; what it finds wrong is
// the chip on the outside view (flightChips), told in the log as it changes.
void fuseHeading(bool pose) {
  uint32_t now = millis();
  if (headingCardDriving != int8_t(drivingMode)) {
    if (headingCardDriving >= 0 && headingFusion.deviationChanged) storeHeadingCard(now);
    loadHeadingCard();
  }
  compass::HeadingInputs in;
  in.now = now;
  in.gyroYaw = pose && fabsf(cabin.pitch) < 80 ? cabin.yaw : NAN;
  in.bank = cabin.bank;
  in.pitch = cabin.pitch;
  if (cabinHeading.source == NorthRef::Magnetic && isfinite(cabinHeading.degrees)) {
    in.compass = cabinHeading.degrees;
    in.compassSigma = cabinHeading.installed ? 4.f
                      : cabinHeading.fromField ? 8.f
                      : isfinite(cabin.magAccuracy) ? constrain(cabin.magAccuracy, 4.f, 30.f)
                                                    : 10.f;
  }
  // The field against the world's model: a fifth off is a field bent by something near, whatever the card.
  float h = cabinHeading.installed ? installedHeading.horizontalRatio : fieldCheck.horizontalRatio;
  float v = cabinHeading.installed ? installedHeading.verticalRatio : fieldCheck.verticalRatio;
  in.fieldFits = !isfinite(h) || !isfinite(v) ? -1 : fabsf(h - 1) <= .2f && fabsf(v - 1) <= .2f;
  // The variation only from a position: before one it reads 0, which is a heading 10 degrees out in Toronto.
  in.variation = isfinite(north.fieldHorizontalUt) ? north.variation : NAN;
  in.fix = gps.hasFix() && gps.fixType == 3;
  in.epoch = gps.epoch;
  in.fixAt = gps.updated;
  in.track = gps.track;
  in.knots = gps.knots;
  in.trackSigma = gps.courseAccuracy > 0 ? gps.courseAccuracy : 30;
  in.speedSigmaKt = gps.speedAccuracyKt > 0 ? gps.speedAccuracyKt : 2;
  in.airborne = airGroundState.state == AirGround::Airborne;
  // The receiver's jamming warning counts in the air only, as on the flight display (positionWords): on the
  // ground its monitor says it on and off beside a building, a car's electronics or the panel itself, with
  // the fix as good as ever. On the drives of 11 December 2026 it took the track out of the heading for two
  // minutes after every start, in a car whose compass is no use. Spoofing counts anywhere.
  in.interference = gps.spoofed() || (gps.jammed() && in.airborne);
  in.onGround = airGroundState.state == AirGround::Ground;  // Not while it is still being told.
  in.tasKt = isfinite(liveIas) && isfinite(airTemp.ratio) ? airTemp.tasKt(liveIas) : NAN;
  in.learn = live;  // Never a card from the simulator's compass.
  const char* chipWas = headingFusion.chip();
  auto verdictWas = headingFusion.verdict;
  headingFusion.update(in);
  const char* chip = headingFusion.chip();
  if (chip != chipWas || headingFusion.verdict != verdictWas) {
    char why[96];
    bool agree = headingFusion.verdict == compass::HeadingFusion::Agree;
    logNote("PANEL HEADING %s%s%s", agree ? "references agree" : chip ? chip : "HDG", agree ? "" : ": ",
            agree ? "" : headingFusion.explain(why, sizeof(why)));
  }
  // The card kept at a stop on the ground, at most every ten minutes.
  if (live && headingFusion.deviationChanged && !in.airborne && gps.hasFix() && gps.knots < 2 &&
      (!headingCardStoredAt || now - headingCardStoredAt >= 600000))
    storeHeadingCard(now);
  // Nothing absolute to go on: the steps before know as much (an estimate from the field, or the gyro alone).
  if (!isfinite(headingFusion.degrees) || headingFusion.source == compass::HeadingFusion::Relative) return;
  HeadingSolution f;
  f.degrees = headingFusion.degrees;
  f.fieldDegrees = cabinHeading.fieldDegrees;
  using F = compass::HeadingFusion;
  f.source = headingFusion.source == F::Relative   ? NorthRef::Relative
             : headingFusion.source == F::Estimate ? NorthRef::Estimate
                                                   : NorthRef::Magnetic;
  f.gps = headingFusion.source == F::Gps;
  f.fused = true;  // Carried by the gyro: its time is the pose's.
  // The installed swing's compass, when that was the compass the fusion was given and it is in use.
  f.installed = cabinHeading.installed && headingFusion.source != compass::HeadingFusion::Gps;
  cabinHeading = f;
}
void updateAirInstruments() {
  PodStatus pod = instrumentPodStatus();
  bool hadIas = isfinite(liveIas);
  liveIas = pod.has(PodLink::Airspeed) ? pod.reply.airspeedCentiKt * .01f : NAN;
  if (hadIas && !isfinite(liveIas)) ++iasDropouts;
  iasState = isfinite(liveIas) ? "LIVE" : pod.unavailable(PodLink::Airspeed);
  auto laser = pod.reply.diag.laser;
  bool freshReply =
      pod.synchronized && pod.rangeCurrent() && (laser == PodLink::Measured || laser == PodLink::NoReturn);
  bool measured = pod.has(PodLink::Range) && pod.reply.rangeDm;
  bool attitudeReady = freshSample(cabin.poseAt, 160) && gesture == Idle;
  laserHeight = aglTracker.update(millis(), pod.session, pod.reply.shotSequence, pod.shotAt,
                                  PodLink::rangeLifetime(pod.reply.periodMs), freshReply, measured,
                                  attitudeReady, laserDownFraction(cabin.bank, cabin.pitch),
                                  sourceDownAt(pod.shotAt), pod.reply.rangeDm * .1);
  aglState = isfinite(laserHeight.feet) ? "LIVE"
             : laserHeight.tiltLimited  ? "TILT LIM"
                                        : pod.unavailable(PodLink::Range);
  // The pod's range is current and there is still no height: what is missing is the panel's, the timing sync
  // or the attitude, and that is INOP for as long as it lasts. Left to the pod's word it was INOP while the
  // last reply was under 200 ms old and WAIT once it was older, so it changed with every late reply. WAIT is
  // for the link's first 3 s, while the sync is still being made.
  if (pod.has(PodLink::Range) && !isfinite(laserHeight.feet) && !laserHeight.tiltLimited)
    aglState = millis() - pod.sessionAt < 3000 ? "WAIT" : "INOP";
  updateAltitude(pod);
  // The outside air: the SHT41, else the pod's chip, else the cabin's (AirTempFeed, Ahrs.h). True airspeed
  // takes the pressure the altitude tape reads, the static port's when it is in use.
  bool air = pod.has(PodLink::AirTemp), podBaro = pod.has(PodLink::Pressure), cabinBaro = freshSample(pressure.at, 1200);
  probeAirC = air ? pod.reply.airTempCentiC * .01f : NAN;
  outsideHumidity = air ? pod.reply.humidityCentiPct * .01f : NAN;
  float staticHpa = altitudeSource == AltitudeSource::Static && podBaro ? pod.reply.pressurePa * .01f
                    : cabinBaro                                         ? pressure.hPa
                                                                        : NAN;
  airTemp.update(millis(), liveIas, staticHpa, probeAirC, podBaro ? pod.reply.temperatureCentiC * .01f : NAN,
                 cabinBaro ? pressure.temperatureC : NAN);
  outsideAirC = airTemp.celsius;
  airTempStandIn = !airTemp.standingIn(pod.knownSensors & PodLink::AirTemp) ? nullptr
                   : airTemp.standardDay                                     ? "OAT ISA"
                   : airTemp.source == AirTempSource::PodChip                ? "OAT POD BOX"
                                                                             : "OAT CABIN";
  bool pose = freshSample(cabin.poseAt, 500);
  bool freshField = freshSample(cabin.fieldAt, 500);
  bool disturbed = freshField && !plausibleField(cabin.field);
  localFieldBearing = pose && freshField ? fieldBearing(cabin.rawPose, mount.correction(), cabin.field) : NAN;
  float fused = !disturbed && freshSample(cabin.magAt, 500) && cabin.magHorizontal ? cabin.magnetic : NAN;
  // The calibrated field, levelled, against the world's model here (FieldCheck): once it has held through a
  // turn, the heading is magnetic whatever the sensor's own rating, which a power-up leaves low.
  {
    float horizontal = NAN, down = NAN;
    if (pose && freshField) {
      Rotation b = cabin.rawPose * Rotation{cabin.field[0], cabin.field[1], cabin.field[2], 0} * cabin.rawPose.inverse();
      horizontal = hypotf(b.x, b.y);
      down = -b.z;
    }
    bool was = fieldCheck.vouched;
    fieldCheck.update(horizontal, down, north.fieldHorizontalUt, north.fieldDownUt, pose ? cabin.yaw : NAN, millis());
    if (fieldCheck.vouched != was)
      logNote("PANEL COMPASS field %s horizontal=%.0f%% vertical=%.0f%% of the model", was ? "off the model" : "vouched",
              fieldCheck.horizontalRatio * 100, fieldCheck.verticalRatio * 100);
  }
  cabinHeading = resolveHeading(fused, cabin.magQuality, disturbed ? NAN : localFieldBearing,
                                cabin.fieldQuality, pose && fabsf(cabin.pitch) < 80 ? cabin.yaw : NAN,
                                fieldCheck.vouched && !disturbed);
  // The installation calibration (CompassCal.h). The uncalibrated field, levelled, goes to a swing being
  // taken; corrected by a calibration kept, it pulls the heading the gyro carries. That heading comes first:
  // magnetic from power-up once settled, whatever the sensor rates itself, and an estimate when it has
  // coasted on the gyro too long.
  {
    bool rawFresh = pose && freshSample(cabin.rawFieldAt, 500), kept = compassInstall.valid();
    float bearing = NAN, horizontal = NAN, down = NAN;
    if (rawFresh) {
      Rotation up = cabin.rawPose.inverse() * Rotation{0, 0, 1, 0} * cabin.rawPose;
      const float upSensor[3] = {up.x, up.y, up.z};
      if (compassSwing && compassSwing->active && fabsf(cabin.pitch) < 80)
        compassSwing->add(cabin.rawField, upSensor, cabin.yaw, north.fieldHorizontalUt, north.fieldDownUt);
      if (kept) {
        float c[3];
        compassInstall.apply(cabin.rawField, c);
        Rotation b = cabin.rawPose * Rotation{c[0], c[1], c[2], 0} * cabin.rawPose.inverse();
        horizontal = hypotf(b.x, b.y);
        down = -b.z;
        bearing = fieldBearing(cabin.rawPose, mount.correction(), c);
      }
    }
    if (kept) {
      // The world's field here, or where it was swung when there is no position.
      bool model = north.fieldHorizontalUt > 1 && isfinite(north.fieldDownUt);
      bool was = installedHeading.magnetic;
      installedHeading.update(bearing, horizontal, down, model ? north.fieldHorizontalUt : compassInstall.horizontalUt,
                              model ? north.fieldDownUt : compassInstall.downUt,
                              pose && fabsf(cabin.pitch) < 80 ? cabin.yaw : NAN, cabin.bank, cabin.pitch, millis());
      if (installedHeading.magnetic != was)
        logNote("PANEL COMPASS installed heading %s at %.0f, field %.0f%%/%.0f%% of the model",
                was ? "coasting too long: estimate" : "magnetic", installedHeading.degrees,
                installedHeading.horizontalRatio * 100, installedHeading.verticalRatio * 100);
      bool magnetic = installedHeading.magnetic;
      if (isfinite(installedHeading.degrees) && (magnetic || cabinHeading.source != NorthRef::Magnetic)) {
        HeadingSolution h;
        h.degrees = installedHeading.degrees;
        h.fieldDegrees = bearing;
        h.source = magnetic ? NorthRef::Magnetic : NorthRef::Estimate;
        h.installed = true;
        cabinHeading = h;
      }
    } else
      installedHeading.reset();
  }
  fuseHeading(pose);
  uint32_t bearingAt = cabinHeading.installed || cabinHeading.fused                      ? cabin.poseAt
                       : cabinHeading.source == NorthRef::Relative                         ? cabin.poseAt
                       : !cabinHeading.fromField && isfinite(fused) && cabin.magQuality >= 1 ? cabin.magAt
                                                                                         : cabin.fieldAt;
  cabinHeading.degrees = headingRibbon.add(cabinHeading.source, cabinHeading.degrees, bearingAt,
                                           pose && fabsf(cabin.pitch) < 80 ? cabin.yaw : NAN, cabin.poseAt,
                                           cabinHeading.fromField);
}
// Speed for removing turn acceleration in the attitude filter. True airspeed from the
// pod pitot when it is flying speed, else GPS groundspeed, else low-speed IAS. With it, as a check on how
// fast it changes, the airspeed the GPS's velocity less the learned wind gives (ImuProcessing::setSpeed), as
// IAS DISAGREE takes it (Position.h). The pitot is kept under IAS DISAGREE: after a shear it is the right one
// and the learned wind the stale one, and the groundspeed in its place turned the wind, and so the doubt,
// wrong for good (wind-shear).
void feedAttitudeSpeed() {
  constexpr float metresPerKnot = 0.514444f;
  float knots = NAN;
  if (isfinite(liveIas) && liveIas >= 20) {
    knots = isfinite(airTemp.ratio) ? airTemp.tasKt(liveIas) : liveIas;
  } else if (gps.hasFix()) {
    knots = gps.knots;
  } else if (isfinite(liveIas)) {
    knots = liveIas;
  }
  float checkKnots = NAN;
  const PositionKeeper& k = positionKeeper;
  // On the wheels the GPS's own groundspeed: a gust changes the airspeed, not the speed the wheels roll at.
  // Taking the take-off roll's acceleration from the airspeed, in 1.6 m/s gusts the horizon showed the nose
  // 4 degrees up before the rotation (the fuzz's gusty days, the truth monitors).
  if (gps.hasFix() && isfinite(knots) && (airGroundState.state == AirGround::Ground))
    checkKnots = hypotf(gps.knots, gps.climbFpm / 101.27f);
  else if (gps.hasFix() && gps.hasTrack() && k.windKnown() && isfinite(knots)) {
    float t = gps.track * .017453293f;
    checkKnots = sqrtf(sq(gps.knots * cosf(t) - k.windNorthKt) + sq(gps.knots * sinf(t) - k.windEastKt) +
                      sq(gps.climbFpm / 101.27f));
  }
  // The flight path, for the filter to know when the speed is not along the nose (ImuProcessor::offNose).
  float pathDeg = gps.hasFix() && airGroundState.state != AirGround::Ground
                      ? atan2f(gps.climbFpm / 101.27f, gps.knots) * 57.29578f
                      : NAN;
  sourceSpeed(knots * metresPerKnot, checkKnots * metresPerKnot, pathDeg);
}

// ---- The simulator's sensors --------------------------------------------------------------------
// The ground under the simulator, as the host knows it: its height is the model's own; its rise
// comes from the terrain (PanelActions.h feedSimGround on the panel, the region on the web).
SimGround simGround;
// The faults the Simulator tab offers, in its order.
struct SimFaultName {
  const char *name, *what;
};
constexpr SimFaultName simFaultNames[] = {
    {"Attitude sensor", "Goes silent"}, {"GPS receiver", "Goes silent"},  {"GPS jamming", "No fix, interference"},
    {"Cabin static", "Sensor fails"},   {"Pod link", "No replies"},       {"Pitot", "Ices over"},
    {"Pod static", "Port blocks"},      {"Laser", "Stops sending"},       {"Link holes", "A weak link's dropouts"},
};
constexpr int simFaultCount = sizeof(simFaultNames) / sizeof(simFaultNames[0]);
inline bool* simFault(int i) {
  SimFaults& f = simSensors.faults;
  bool* all[simFaultCount] = {&f.attitude, &f.gps, &f.jammed, &f.cabinStatic, &f.link, &f.pitot, &f.podStatic, &f.laser, &f.holes};
  return i >= 0 && i < simFaultCount ? all[i] : nullptr;
}
// A fault's setting as the simulator starts. Link holes are on: a real link has them.
inline bool simFaultNormal(int i) {
  return i == simFaultCount - 1;
}

// Each loop, after the cabin's sensors are read (hand, cabinGps, cabinPressure) and, in the
// simulator, the model is stepped: what the instruments read, and what they make of it.
void takeReadings(uint32_t now) {
  bool integrity = gps.wantIntegrity;
  if (live) {
    gps = cabinGps;
    cabin = hand;
    pressure = cabinPressure;
  } else {
    simGround.height = flight.ground;
    simSensors.step(flight, simLatitudeNow(), simLongitudeNow(), simGround, mount, now);
    gps = simSensors.gps;
    cabin = simSensors.imu.read();
    pressure = simSensors.pressure;
  }
  gps.wantIntegrity = cabinGps.wantIntegrity = integrity;
  updateAirInstruments();
  feedAttitudeSpeed();
}
