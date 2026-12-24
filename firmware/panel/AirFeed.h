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
  return attitudeChain.downAt(at, live ? cabinDownAt(at) : simSensors.imu.downAt(at));
}
// How the pod's gyro sits against the aircraft. The simulator's pod is square to it.
inline Mount sourcePodMount() {
  return live ? podMount : Mount{};
}
// The pod's compass calibration in use: the one swung, or in the simulator, whose pod has no iron, a swing that
// found none.
inline compass::Install sourcePodCompass() {
  if (live) return podCompassInstall;
  compass::Install swung;
  swung.magic = compass::Install::mark;
  swung.matrix[0] = swung.matrix[4] = swung.matrix[8] = 1;
  swung.horizontalUt = north.fieldHorizontalUt, swung.downUt = north.fieldDownUt;
  return swung;
}
inline bool sourcePodLevelled() {
  return !live || podMount.leveled;
}
inline void sourceSpeed(float metresPerSecond, float checkMetresPerSecond = NAN, float pathDeg = NAN,
                        float gpsMetresPerSecond = NAN) {
  if (live)
    setAttitudeSpeed(metresPerSecond, checkMetresPerSecond, pathDeg, gpsMetresPerSecond);
  else
    simSensors.imu.setSpeed(metresPerSecond, millis(), checkMetresPerSecond, pathDeg, gpsMetresPerSecond);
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
  gpsTurn.reset();
  attitudeChain.reset();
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
  laserRepeat = LaserRepeat{};
  altitudeTape.reset();
  verticalSpeed.reset();
  altitudeFeed.handover = AltitudeHandover{};
  staticVote = StaticVote{};
  staticPair = StaticPair{};
  staticNotice = StaticNotice{};
  sensorNotice = SensorNotice{};  // Nor is a simulated pod's low cell or lost airspeed told of the paired pod (ALR-205).
  gpsAttitude.reset();
  gpsTurn.reset();
  attitudeChain.reset();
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
// Each compass has its own cards: the pod's sees none of the cabin's iron.
inline const char* headingCardKey(bool driving, bool pod) {
  return pod ? (driving ? "hdg_card_pcar" : "hdg_card_pair") : driving ? "hdg_card_car" : "hdg_card_air";
}
void loadHeadingCard() {
  bool driving = drivingMode;
  headingCardDriving = driving;
  spareHeadingCardChanged = false;
  float stored[compass::Deviation::storedFloats];
  for (bool spare : {true, false}) {
    compass::Deviation& card = spare ? spareHeadingCard : headingFusion.deviation;
    card.clear();
    const char* key = headingCardKey(driving, headingCardOfPod != spare);
    if (prefsReady && prefs.getBytesLength(key) == sizeof(stored) &&
        prefs.getBytes(key, stored, sizeof(stored)) == sizeof(stored) && card.load(stored) && !spare)
      logNote("PANEL HEADING %s compass card kept: %d of 12 sectors, %.0f deg at its worst", driving ? "car" : "aircraft",
              headingFusion.deviation.sectorsLearned(), headingFusion.deviationWorst());
  }
}
void storeHeadingCard(uint32_t now) {
  if (!prefsReady) return;
  float stored[compass::Deviation::storedFloats];
  headingFusion.deviation.store(stored);
  prefs.putBytes(headingCardKey(headingCardDriving == 1, headingCardOfPod), stored, sizeof(stored));
  headingFusion.deviationChanged = false;
  headingCardStoredAt = now ? now : 1;
  logNote("PANEL HEADING compass card kept: %d of 12 sectors, %.0f deg at its worst",
          headingFusion.deviation.sectorsLearned(), headingFusion.deviationWorst());
}
// Whose magnetometer the heading is from (AttitudeChain): the pod's while its field is one, else the panel's.
// GPS may say the pod's is wrong (HeadingFusion): if the panel's own is then where GPS has the heading, the
// panel's is taken instead (SNS-190).
void chooseCompass(bool pose, uint32_t now) {
  AttitudeChain& c = attitudeChain;
  const Mount podSits = sourcePodMount();
  AttitudeChain::Reading pod = c.podCompass(cabin, mount, podSits), own = c.panelCompass(cabin, mount);
  bool podGood = pose && freshSample(pod.fieldAt, 500) && plausibleField(pod.raw);
  bool ownGood = pose && freshSample(own.fieldAt, 500) && plausibleField(own.field);
  static uint32_t wrongAt = 0, togetherAt = 0;
  if (podGood && ownGood) {
    const compass::Install swung = sourcePodCompass();
    if (swung.valid()) swung.apply(pod.raw, pod.field);
    float podBearing = fieldBearing(pod.pose, pod.mounting, pod.field), ownBearing = fieldBearing(own.pose, own.mounting, own.field);
    // The heading GPS gives, by how far the fusion found the compass from it: it says the two are apart, and not
    // which is wrong. The panel's compass says which.
    float truth = c.compass == AttitudeChain::Pod && isfinite(headingFusion.apart) ? podBearing - headingFusion.apart : NAN;
    bool wrong = headingFusion.verdict != compass::HeadingFusion::Agree && fabsf(headingFusion.apart) > 12 &&
                 fabsf(remainderf(podBearing - ownBearing, 360)) > 12 && fabsf(remainderf(ownBearing - truth, 360)) < 8;
    if (!wrong) wrongAt = 0;
    else if (!wrongAt) wrongAt = now ? now : 1;
    if (wrongAt && now - wrongAt >= 3000 && !c.podCompassDoubted) {
      c.podCompassDoubted = true;
      logNote("PANEL COMPASS the pod's doubted: %.0f, the panel's %.0f, GPS %.0f", podBearing, ownBearing, truth);
    }
    if (fabsf(remainderf(podBearing - ownBearing, 360)) > 6) togetherAt = 0;
    else if (!togetherAt) togetherAt = now ? now : 1;
    if (togetherAt && now - togetherAt >= 10000) c.podCompassDoubted = false;
  } else {
    wrongAt = togetherAt = 0;
  }
  bool doubted = c.podCompassDoubted;
  bool panelOnly = live && compassInstall.valid() && !podCompassInstall.valid();
  if (!c.chooseCompass(podGood, ownGood, panelOnly, now)) return;
  logNote("PANEL COMPASS from the %s", c.compass == AttitudeChain::Pod ? "pod" : c.compass == AttitudeChain::Panel ? "panel" : "- none");
  bool ofPod = c.compass == AttitudeChain::Pod || (c.compass == AttitudeChain::None && headingCardOfPod);
  if (ofPod != headingCardOfPod) {
    // Each compass's own card goes with it, learned or not yet kept.
    std::swap(headingFusion.deviation, spareHeadingCard);
    std::swap(headingFusion.deviationChanged, spareHeadingCardChanged);
    headingCardOfPod = ofPod;
    fieldCheck = FieldCheck{};
    installedHeading.reset();
    if (doubted) headingFusion.compassOut = false, headingFusion.compassRef.reset();
  }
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
                      : isfinite(cabin.magAccuracy) && attitudeChain.compass != AttitudeChain::Pod
                          ? constrain(cabin.magAccuracy, 4.f, 30.f)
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
  // Not an airspeed IAS DISAGREE doubts (SNS-175): the wind and the heading's own reference are worked out
  // without one meanwhile, as with no pod. A pitot icing over read less and less for the 2 s before it was
  // doubted and on down to nothing after; taken as measured, it turned the wind worked out into a tail wind
  // of the missing knots, the next turn was read against that wind, and HDG DISAGREE blamed a compass that
  // was right, for a minute (Flights flt-pitot-iced).
  in.tasKt = isfinite(liveIas) && isfinite(airTemp.ratio) && !alerts.iasDisagree ? airTemp.tasKt(liveIas) : NAN;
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
  podBoardFresh = pod.fresh();
  podBoard = podBoardFresh ? pod.reply.board : PodLink::Board{};
  auto laser = pod.reply.diag.laser;
  bool freshReply =
      pod.synchronized && pod.rangeCurrent() && (laser == PodLink::Measured || laser == PodLink::NoReturn);
  // A range that repeats while the altimeter moves is not a measurement (LaserRepeat, SNS-178). By the
  // pressure itself, the pod's first: the altitude shown moves with the altimeter's setting, and setting it
  // on the ground would have a parked laser taken for stuck.
  if (pod.rangeCurrent()) {
    bool podBaro = pod.has(PodLink::Pressure), cabinBaro = freshSample(pressure.at, 1200);
    laserRepeat.step(pod.session, pod.reply.shotSequence, pod.has(PodLink::Range) ? pod.reply.rangeDm : 0,
                     podBaro     ? pressureAltitudeFt(pod.reply.pressurePa * .01f)
                     : cabinBaro ? pressureAltitudeFt(pressure.hPa)
                                 : NAN,
                     podBaro ? 1 : cabinBaro ? 2 : 0, positionKeeper.flying, millis());
  } else if (!pod.fresh()) {
    laserRepeat = LaserRepeat{};  // No pod, no verdict on its laser.
  }
  bool measured = pod.has(PodLink::Range) && pod.reply.rangeDm && !laserRepeat.stuck;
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
  chooseCompass(pose, millis());
  const bool podMag = attitudeChain.compass == AttitudeChain::Pod;
  const AttitudeChain::Reading mag = podMag ? attitudeChain.podCompass(cabin, mount, sourcePodMount()) : attitudeChain.panelCompass(cabin, mount);
  const compass::Install install = podMag ? sourcePodCompass() : compassInstall;
  bool freshField = freshSample(mag.fieldAt, 500);
  bool disturbed = freshField && !plausibleField(mag.field);
  localFieldBearing = pose && freshField ? fieldBearing(mag.pose, mag.mounting, mag.field) : NAN;
  // The panel sensor's own fused heading is that sensor's: nothing of it beside the pod's compass.
  float fused = !podMag && !disturbed && freshSample(cabin.magAt, 500) && cabin.magHorizontal ? cabin.magnetic : NAN;
  // The calibrated field, levelled, against the world's model here (FieldCheck): once it has held through a
  // turn, the heading is magnetic whatever the sensor's own rating, which a power-up leaves low.
  {
    float horizontal = NAN, down = NAN;
    if (pose && freshField) {
      Rotation b = mag.pose * Rotation{mag.field[0], mag.field[1], mag.field[2], 0} * mag.pose.inverse();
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
                                mag.quality, pose && fabsf(cabin.pitch) < 80 ? cabin.yaw : NAN,
                                fieldCheck.vouched && !disturbed);
  // The installation calibration (CompassCal.h). The uncalibrated field, levelled, goes to a swing being
  // taken; corrected by a calibration kept, it pulls the heading the gyro carries. That heading comes first:
  // magnetic from power-up once settled, whatever the sensor rates itself, and an estimate when it has
  // coasted on the gyro too long.
  {
    bool rawFresh = pose && freshSample(mag.rawAt, 500), kept = install.valid();
    float bearing = NAN, horizontal = NAN, down = NAN;
    // One turn swings both compasses, whichever is in use.
    if (pose && fabsf(cabin.pitch) < 80 && compassSwing && compassSwing->active) {
      auto swing = [&](compass::Swing* s, const AttitudeChain::Reading& r) {
        if (!s || !s->active || !freshSample(r.rawAt, 500)) return;
        Rotation up = r.pose.inverse() * Rotation{0, 0, 1, 0} * r.pose;
        const float upSensor[3] = {up.x, up.y, up.z};
        s->add(r.raw, upSensor, cabin.yaw, north.fieldHorizontalUt, north.fieldDownUt);
      };
      swing(compassSwing, attitudeChain.panelCompass(cabin, mount));
      swing(podSwing, attitudeChain.podCompass(cabin, mount, sourcePodMount()));
    }
    if (rawFresh) {
      if (kept) {
        float c[3];
        install.apply(mag.raw, c);
        Rotation b = mag.pose * Rotation{c[0], c[1], c[2], 0} * mag.pose.inverse();
        horizontal = hypotf(b.x, b.y);
        down = -b.z;
        bearing = fieldBearing(mag.pose, mag.mounting, c);
      }
    }
    if (kept) {
      // The world's field here, or where it was swung when there is no position.
      bool model = north.fieldHorizontalUt > 1 && isfinite(north.fieldDownUt);
      bool was = installedHeading.magnetic;
      installedHeading.update(bearing, horizontal, down, model ? north.fieldHorizontalUt : install.horizontalUt,
                              model ? north.fieldDownUt : install.downUt,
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
                                                                                         : mag.fieldAt;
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
    // The GPS's whole speed, down or up as well as along (SNS-183): its speed over the ground alone is next
    // to nothing in a steep dive, and with the airspeed gone past the sensor's range there, the pull out was
    // taken for no turn at all and the horizon read 11 degrees out through it (Flights cov-vertical).
    knots = hypotf(gps.knots, gps.climbFpm / 101.27f);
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
  // And the GPS's own speed, to bear the speed out before the wind is known (ImuProcessor::setSpeed).
  float gpsKnots = gps.hasFix() ? hypotf(gps.knots, gps.climbFpm / 101.27f) : NAN;
  sourceSpeed(knots * metresPerKnot, checkKnots * metresPerKnot, pathDeg, gpsKnots * metresPerKnot);
}

// ---- The simulator's sensors --------------------------------------------------------------------
// The ground under the simulator, as the host knows it: its height is the model's own; its rise
// comes from the terrain (PanelActions.h feedSimGround on the panel, the region on the web).
SimGround simGround;
// The faults the Simulator page offers. A fault's place here is its number: on the phone's link (Cmd::SimFault,
// Status.simFaults), in the browser (WebPanel.cpp, SimFault) and for ToggleFault. So new ones go at the end,
// and the page shows them by the sensor they are set on (SimFaultGroup), not in this order. The first nine
// are as they were when there were nine.
enum SimFaultGroup : uint8_t { FaultsAttitude, FaultsGps, FaultsAir, FaultsSpeed, FaultsLaser, FaultsPod, simFaultGroupCount };
// The page's tab for each: the panel's attitude sensor and both compasses, the GPS receiver, the static pressure and the
// outside air, the airspeed, the laser, and the pod with its link and its cell. The pod is an MK1-B
// (hardware/breakout-build): its parts are named as they are there.
constexpr const char* simFaultGroupNames[simFaultGroupCount] = {"Attitude", "GPS", "Air", "Speed", "Laser", "Pod"};
struct SimFaultName {
  const char *name, *what;
  SimFaultGroup group;
};
constexpr SimFaultName simFaultNames[] = {
    {"Panel gyro", "Goes silent", FaultsAttitude},
    {"GPS receiver", "Goes silent", FaultsGps},
    {"GPS jamming", "No fix, interference", FaultsGps},
    {"Cabin static", "Sensor fails", FaultsAir},
    {"Pod link", "No replies", FaultsPod},
    {"Pitot", "Ices over", FaultsSpeed},
    {"Static line", "Blocks", FaultsAir},
    {"Laser", "Stops sending", FaultsLaser},
    {"Link holes", "A weak link's dropouts", FaultsPod},
    {"Panel gyro", "Repeats itself", FaultsAttitude},
    {"Panel gyro", "Reads zero", FaultsAttitude},
    {"Panel gyro roll", "Sticks", FaultsAttitude},
    {"Panel gyro", "Pitch drifts", FaultsAttitude},
    {"Panel gyro", "Restarts", FaultsAttitude},
    {"Panel compass", "Turned 20 degrees", FaultsAttitude},
    {"GPS spoofing", "Flagged, led away", FaultsGps},
    {"GPS receiver", "Restarts", FaultsGps},
    {"GPS fix", "2D, no height", FaultsGps},
    {"GPS position", "Led away, no flag", FaultsGps},
    {"GPS position", "Jumps 2 NM", FaultsGps},
    {"GPS position", "Repeats itself", FaultsGps},
    {"GPS height", "Reads 400 ft high", FaultsGps},
    {"Cabin static", "Repeats itself", FaultsAir},
    {"Cabin static", "Drifts", FaultsAir},
    {"BMP585 static", "Goes silent", FaultsAir},
    {"BMP585 static", "Drifts", FaultsAir},
    {"Pitot", "Leaks, reads low", FaultsSpeed},
    {"Pitot", "Blocked with its drain", FaultsSpeed},
    {"MS5525 airspeed", "Repeats itself", FaultsSpeed},
    {"MS5525 airspeed", "Goes silent", FaultsSpeed},
    {"SHT41 outside air", "Goes silent", FaultsAir},
    {"SHT41 outside air", "Reads 20 \xC2\xB0" "C warm", FaultsAir},
    {"Laser", "No echo", FaultsLaser},
    {"Laser", "Repeats one range", FaultsLaser},
    {"Laser", "False close return", FaultsLaser},
    {"Pod", "Restarts", FaultsPod},
    {"Pod sensor bus", "Sticks", FaultsPod},
    {"MS5525 airspeed", "Zero 100 Pa out", FaultsSpeed},
    {"SDP33 airspeed", "Goes silent", FaultsSpeed},
    {"SDP33 airspeed", "Reads a quarter low", FaultsSpeed},
    {"Pod cell", "Runs down", FaultsPod},
    {"Pod cell monitor", "Goes silent", FaultsPod},
    {"Pod gyro", "Goes silent", FaultsPod},
    {"Pod gyro", "Repeats itself", FaultsPod},
    {"Pod gyro", "Roll drifts", FaultsPod},
    {"Pod compass", "Goes silent", FaultsAttitude},
    {"Pod compass", "Turned 20 degrees", FaultsAttitude},
};
constexpr int simFaultCount = sizeof(simFaultNames) / sizeof(simFaultNames[0]);
constexpr int simFaultHoles = 8;  // Link holes: the one that is on as the simulator starts.
inline bool* simFault(int i) {
  SimFaults& f = simSensors.faults;
  bool* all[] = {&f.attitude,       &f.gps,           &f.jammed,          &f.cabinStatic,    &f.link,        &f.pitot,
                 &f.podStatic,      &f.laser,         &f.holes,           &f.attitudeFrozen, &f.gyroZero,    &f.gyroAxis,
                 &f.gyroDrift,      &f.attitudeRestart, &f.compass,       &f.gpsSpoof,       &f.gpsRestart,  &f.gps2d,
                 &f.gpsWalk,        &f.gpsJump,       &f.gpsFrozen,       &f.gpsHigh,        &f.cabinFrozen, &f.cabinDrift,
                 &f.podStaticSilent, &f.podStaticDrift, &f.pitotLeak,     &f.pitotBlocked,   &f.pitotStuck,  &f.pitotSilent,
                 &f.oatSilent,      &f.oatWarm,       &f.laserNoEcho,     &f.laserStuck,     &f.laserFalse,  &f.podRestart,
                 &f.podBus,         &f.pitotZero,     &f.secondSilent,    &f.secondLow,      &f.cell,
                 &f.cellMonitor,   &f.podGyro,        &f.podGyroFrozen,   &f.podGyroDrift,   &f.podCompass,     &f.podCompassTurned};
  static_assert(sizeof(all) / sizeof(all[0]) == simFaultCount, "a fault's name without its switch");
  return i >= 0 && i < simFaultCount ? all[i] : nullptr;
}
// A fault's setting as the simulator starts. Link holes are on: a real link has them.
inline bool simFaultNormal(int i) {
  return i == simFaultHoles;
}
// How many faults a group holds, and the page's `row`th of it: -1 past its last.
constexpr int simFaultsIn(int group) {
  int n = 0;
  for (int i = 0; i < simFaultCount; i++) n += simFaultNames[i].group == group;
  return n;
}
constexpr int simFaultAt(int group, int row) {
  for (int i = 0; i < simFaultCount; i++)
    if (simFaultNames[i].group == group && row-- == 0) return i;
  return -1;
}
// The largest group: the page keeps that many rows (SimulatorScreen.h).
constexpr int simFaultRows() {
  int most = 0;
  for (int g = 0; g < simFaultGroupCount; g++) most = simFaultsIn(g) > most ? simFaultsIn(g) : most;
  return most;
}
uint8_t simFaultGroup = FaultsAttitude;  // The group the Simulator page is showing.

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
  // The attitude the instruments read: the pod's, or the panel's own just read standing in for it.
  {
    AttitudeChain& c = attitudeChain;
    const AttitudeChain::Source was = c.source;
    const bool podWas = c.podDoubted, panelWas = c.panelDoubted;
    cabin = c.step(instrumentPodStatus(), sourcePodMount(), sourcePodLevelled(), cabin, mount, gpsAttitude.bank,
                   gpsAttitude.path, shown.load && shown.slip ? shown.slipDeg : 0, now);
    if (c.source != was)
      logNote("PANEL ATTITUDE from the %s", c.source == AttitudeChain::Pod ? "pod" : c.source == AttitudeChain::Panel ? "panel" : "- none");
    if (c.podDoubted != podWas || c.panelDoubted != panelWas)
      logNote("PANEL ATTITUDE %.0f deg apart: %s", c.apart, c.podDoubted ? "the pod's doubted" : c.panelDoubted ? "the panel's doubted" : "agreed again");
  }
  gps.wantIntegrity = cabinGps.wantIntegrity = integrity;
  updateAirInstruments();
  feedAttitudeSpeed();
  // The pod's own filter takes the turn out of its accelerometer with its own airspeed: not one GPS or the
  // cabin's pressure says is wrong. Held 10 s past the word, as the doubt comes and goes about its limits.
  static uint32_t doubtedAt = 0;
  if (alerts.iasDisagree || altitudeDisagree) doubtedAt = now ? now : 1;
  bool doubted = doubtedAt && now - doubtedAt < 10000;
  if (!doubted) doubtedAt = 0;
  simSensors.airspeedDoubted = doubted && !live;
  doubtPodAirspeed(doubted && live);
}
