#pragma once
#include "ImuProcessing.h"
#include "PodRadio.h"

// Where the attitude and the compass come from. A pod with a gyro and a magnetometer of its own (MK1-B and
// after) is the first source of both, and the panel's own sensor the backup: two sensors of two makers, each
// with its own processor and its own filter (PodAttitude.h on the pod, Ahrs.h here). One is selected, never a
// mixture: a blend hides which of the two has failed, and pulls the good one toward the bad. A pod without
// them (MK1) leaves the panel's own sensor the only source, as it always was.
//
// The order:
//   1. The pod's attitude, while it is fresh, found, and not doubted.
//   2. The panel's, at once when the pod's is gone or doubted. The pod is taken back only after three seconds
//      without a break, so a weak link does not hand the horizon to and fro.
//   3. Neither: no horizon is drawn. The turn is then shown from GPS (GpsTurn.h), which is not an attitude.
//
// Apart. Both sources are read all the time, and the angle between their two ideas of up is compared. Past
// `apartDeg` for two seconds one of them is wrong, and two cannot say which: the bank and the path that GPS
// velocity gives do (GpsAttitude.h). The one GPS is against is doubted: not drawn, and not a backup either,
// until the two have agreed again for ten seconds of turning. Agreeing with the wings level proves nothing: a
// gyro that reads nothing at all is levelled by its accelerometer, and is wrong again in the next turn. While GPS
// cannot say, the source drawn stays, and ATT DISAGREE says the two differ.
//
// The compass is chosen the same way and apart from the attitude, as a magnetometer fails by itself: the pod's
// field first, then the panel's.
struct AttitudeChain {
  enum Source : uint8_t { None, Pod, Panel };
  static constexpr uint32_t podFreshMs = 200;    // Ten frames of the pod's: older, it is gone.
  static constexpr uint32_t podAloneMs = 500;    // With no backup to go to, as long as the panel's own is kept.
  static constexpr uint32_t panelFreshMs = 500;
  static constexpr uint32_t returnMs = 3000;     // The pod's back without a break this long before it is drawn.
  static constexpr uint32_t sayMs = 5000;        // On the backup this long before it is marked.
  static constexpr uint32_t firstSayMs = 15000;  // At power-on the pod is still joining.
  static constexpr float apartDeg = 8, togetherDeg = 5;
  static constexpr uint32_t apartMs = 2000, unsettledMs = 4000;
  static constexpr float turnedDeg = 15, turnedS = 10;  // Banked past this, for this long, and together.
  static constexpr float easeS = .15f;           // A change of source between two that agree is eased over this.
  static constexpr float lagS = 1.25f;           // The GPS's bank is this far behind (GpsAttitude.h).
  static constexpr unsigned repeatsStuck = 50;   // A second of frames, all the same.

  Source source = None;       // What is drawn.
  Source compass = None;      // Whose magnetometer the heading is from.
  bool podDoubted = false, panelDoubted = false;
  bool podCompassDoubted = false;
  bool podUsable = false, panelUsable = false;  // Good in themselves, doubted or not.
  bool podExpected = false;   // The pod has a gyro: it has sent an attitude, now or in a flight before.
  bool compassExpected = false;
  bool differ = false;        // Apart, and nothing to say which is wrong.
  float apart = NAN;          // The angle between the two, degrees. NAN without both.
  uint32_t switches = 0;

  // The pod's attitude turned into what the panel's own sensor would have reported had it been there, so every
  // instrument that reads `cabin` reads either alike. `panel` is the panel sensor's own, `mount` its mounting.
  CabinImu step(const PodStatus& pod, const Mount& podMount, bool podLevelled, const CabinImu& panel,
                const Mount& mount, float gpsBank, float gpsPath, float slipDeg, uint32_t now) {
    readPod(pod, podMount, podLevelled, panelUsable && !panelDoubted, now);
    podExpected = podLevelled && (pod.knownSensors & PodLink::Attitude);
    compassExpected = pod.knownSensors & PodLink::Compass;
    bool panelFresh = panel.poseAt && since(panel.poseAt, now) < panelFreshMs;
    panelUsable = panelFresh && !panel.aligning;
    Rotation panelPose = panel.rawPose * mount.correction();
    judge(panel, panelPose, gpsBank, gpsPath, slipDeg, now);
    choose(panel, now);

    float dt = steppedAt ? fminf(.5f, (now - steppedAt) * .001f) : 0;
    steppedAt = now ? now : 1;
    CabinImu out = panel;
    if (source == Pod) fromPod(out, mount, now, dt);
    if (source == None) {
      // Nothing to draw. One still being found says so; else the pose is gone.
      bool finding = (panelFresh && panel.aligning && !panelDoubted) || podFinding;
      out.aligning = finding;
      out.poseAt = finding ? now : 0;
      if (!finding) out.turnAt = 0;
    } else {
      out.yaw = remainderf(out.yaw + yawOffset, 360);
      float k = expf(-dt / easeS);
      easeBank *= k, easePitch *= k;
      out.bank = remainderf(out.bank + easeBank, 360);
      out.pitch = fmaxf(-90, fminf(90, out.pitch + easePitch));
      lastBank = out.bank, lastPitch = out.pitch, lastYaw = out.yaw;
      drawn = true;
    }
    return out;
  }

  // What the outside view says of where its horizon is from, when that is not as it should be.
  const char* chip(uint32_t now) const {
    if (!podExpected) return nullptr;
    if (source == Panel && now - sourceAt >= (everPod ? sayMs : firstSayMs)) return "PANEL ATT";
    if (source == Pod && now - backupSeenAt >= sayMs) return "NO ATT BACKUP";
    return nullptr;
  }
  const char* compassChip(uint32_t now) const {
    return compassExpected && compass == Panel && now - compassAt >= (everPodCompass ? sayMs : firstSayMs)
               ? "PANEL COMPASS"
               : nullptr;
  }
  // The down component of the beam's axis at a past moment, for the laser: from the source drawn.
  double downAt(uint32_t at, double panelDown) const { return source == Pod ? poses.downAt(at) : panelDown; }

  // The compass in use. `field` in the axes of the sensor it came from, `pose` that sensor's to world, and
  // `mounting` as Mount::correction(), so a calibration kept for a sensor goes with it.
  struct Reading {
    Rotation pose, mounting;
    float field[3]{}, raw[3]{};
    uint32_t fieldAt = 0, rawAt = 0;
    uint8_t quality = 0;
  };
  // `cabin` is what step() gave: the pose in use, in the panel sensor's axes, and that sensor's own field.
  Reading panelCompass(const CabinImu& panel, const Mount& mount) const {
    Reading r;
    r.mounting = mount.correction();
    r.pose = panel.rawPose;
    for (int i = 0; i < 3; i++) r.field[i] = panel.field[i], r.raw[i] = panel.rawField[i];
    r.fieldAt = panel.fieldAt, r.rawAt = panel.rawFieldAt;
    r.quality = panel.fieldQuality;
    return r;
  }
  Reading podCompass(const CabinImu& cabin, const Mount& mount, const Mount& podMount) const {
    Reading r;
    r.mounting = podMount.correction();
    r.pose = cabin.rawPose * mount.correction() * r.mounting.inverse();
    for (int i = 0; i < 3; i++) r.field[i] = r.raw[i] = podField[i];
    r.fieldAt = r.rawAt = podFieldAt;  // Dated in readPod, never ahead.
    r.quality = 1;  // As measured: an estimate until a swing or the world's field has vouched for it.
    return r;
  }
  // `podGood`, `panelGood`: each has a field that can be one, now. `panelOnly`: the panel's has been swung where
  // it is installed and the pod's has not, so the one that is calibrated is used. True when it has changed.
  bool chooseCompass(bool podGood, bool panelGood, bool panelOnly, uint32_t now) {
    bool pod = podGood && !podCompassDoubted && !panelOnly;
    if (!pod) podCompassGoodAt = 0;
    else if (!podCompassGoodAt) podCompassGoodAt = now ? now : 1;
    bool takePod = pod && (compass == Pod || compass == None || !panelGood || now - podCompassGoodAt >= returnMs);
    Source to = takePod ? Pod : panelGood ? Panel : None;
    if (panelOnly) compassExpected = false;
    if (to == Pod) everPodCompass = true;
    if (to == compass) return false;
    compass = to, compassAt = now;
    return true;
  }
  // The pod's attitude as it stands, its sensor to world: for Set wings level. False without one.
  bool podRaw(Rotation& q) const {
    if (!podHeard) return false;
    q = podSensorPose;
    return true;
  }
  void reset() { *this = AttitudeChain{}; }

 private:
  uint32_t steppedAt = 0, sourceAt = 0, compassAt = 0, podGoodAt = 0, podCompassGoodAt = 0, backupSeenAt = 0;
  uint32_t apartAt = 0, seenFrames = 0;
  float turned = 0;  // Seconds together in a turn, since they were last apart.
  bool everPod = false, everPodCompass = false, podFinding = false, podHeard = false, drawn = false, eased = false;
  Rotation podPose, podSensorPose;  // Aircraft to world, by the pod; its sensor to world.
  float podRate[3]{}, podForce[3]{}, podField[3]{};  // Aircraft axes, aircraft axes, the sensor's.
  uint32_t podPoseAt = 0, podFieldAt = 0;
  int16_t lastRaw[6]{};
  unsigned repeats = 0;
  PoseHistory poses;
  float turnRate = 0, totalG = NAN, along = NAN;
  float yawOffset = 0, easeBank = 0, easePitch = 0, lastBank = 0, lastPitch = 0, lastYaw = 0;
  float podBankSlow = NAN, panelBankSlow = NAN, podPitchSlow = NAN, panelPitchSlow = NAN;
  uint32_t slowAt = 0;

  // How long ago. The radio's task dates a frame on the other core, and may be a millisecond ahead of the `now` this
  // step began with: that is no age, not the 49 days it wraps to, which handed the horizon to the backup.
  static uint32_t since(uint32_t at, uint32_t now) { return int32_t(now - at) > 0 ? now - at : 0; }
  static Rotation rotated(const Rotation& q, const float v[3]) { return rotateVector(q, v[0], v[1], v[2]); }

  void readPod(const PodStatus& pod, const Mount& podMount, bool levelled, bool backup, uint32_t now) {
    const PodLink::AttitudeFrame& f = pod.attitude;
    bool fresh = pod.attitudeAt && since(pod.attitudeAt, now) < (backup ? podFreshMs : podAloneMs);
    if (pod.attitudeFrames != seenFrames && pod.attitudeAt) {
      unsigned came = pod.attitudeFrames - seenFrames;
      seenFrames = pod.attitudeFrames;
      Rotation raw{f.pose[0] / 32767.f, f.pose[1] / 32767.f, f.pose[2] / 32767.f, f.pose[3] / 32767.f};
      Rotation mounting = podMount.correction(), toAircraft = mounting.inverse();
      podSensorPose = raw;
      podPose = raw * mounting;
      podPoseAt = pod.attitudeAt;
      int16_t reads[6];
      for (int i = 0; i < 3; i++) reads[i] = f.rate[i], reads[i + 3] = f.force[i];
      bool same = !memcmp(reads, lastRaw, sizeof(reads));
      repeats = same ? repeats + came : 0;
      memcpy(lastRaw, reads, sizeof(reads));
      const float rate[3] = {f.rate[0] * .001f, f.rate[1] * .001f, f.rate[2] * .001f};
      const float force[3] = {f.force[0] * .005f, f.force[1] * .005f, f.force[2] * .005f};
      Rotation r = rotated(toAircraft, rate), a = rotated(toAircraft, force);
      podRate[0] = r.x, podRate[1] = r.y, podRate[2] = r.z;
      podForce[0] = a.x, podForce[1] = a.y, podForce[2] = a.z;
      if (f.flags & PodLink::FieldGood) {
        for (int i = 0; i < 3; i++) podField[i] = f.field[i] * .01f;
        podFieldAt = now - since(pod.attitudeAt, now);
      }
      if (f.flags & PodLink::AttitudeGood) poses.add(pod.attitudeAt, podPose);
    }
    bool sound = fresh && levelled && repeats < repeatsStuck && !(f.flags & PodLink::GyroBeyond);
    podHeard = fresh && (f.flags & PodLink::AttitudeGood) && repeats < repeatsStuck;
    podFinding = sound && !podDoubted && (f.flags & PodLink::AttitudeAligning);
    podUsable = sound && (f.flags & PodLink::AttitudeGood);
    if (!podUsable) podGoodAt = 0;
    else if (!podGoodAt) podGoodAt = now ? now : 1;
  }

  // The two compared, and GPS asked when they differ.
  void judge(const CabinImu& panel, const Rotation& panelPose, float gpsBank, float gpsPath, float slip, uint32_t now) {
    float dt = slowAt ? fminf(.5f, (now - slowAt) * .001f) : 0, k = 1 - expf(-dt / lagS);
    slowAt = now ? now : 1;
    auto follow = [&](float& slow, bool good, float value) {
      slow = !good ? NAN : !isfinite(slow) ? value : remainderf(slow + k * remainderf(value - slow, 360), 360);
    };
    float podBank = ImuProcessor::bankDegrees(podPose), podPitch = ImuProcessor::pitchDegrees(podPose);
    follow(podBankSlow, podUsable, podBank), follow(podPitchSlow, podUsable, podPitch);
    follow(panelBankSlow, panelUsable, panel.bank), follow(panelPitchSlow, panelUsable, panel.pitch);
    if (!podUsable || !panelUsable) {
      // One alone cannot be compared. A doubt already found stays: the source left is not cleared by the good
      // one's going.
      apart = NAN;
      apartAt = 0;
      turned = 0;
      differ = false;
      return;
    }
    Rotation a = rotateVector(podPose.inverse(), 0, 0, 1), b = rotateVector(panelPose.inverse(), 0, 0, 1);
    float dot = a.x * b.x + a.y * b.y + a.z * b.z;
    apart = acosf(fmaxf(-1, fminf(1, dot))) * RAD_TO_DEG;
    uint32_t stamp = now ? now : 1;
    if (apart < togetherDeg) {
      apartAt = 0;
      differ = false;
      if (podDoubted || panelDoubted) {
        if (fabsf(podDoubted ? panel.bank : podBank) >= turnedDeg) turned += dt;
        if (turned >= turnedS) podDoubted = panelDoubted = false, turned = 0;
      }
      return;
    }
    turned = 0;
    if (apart < apartDeg && !apartAt) return;
    if (!apartAt) apartAt = stamp;
    if (now - apartAt < apartMs || podDoubted || panelDoubted) return;
    // GPS's bank against each, the ball's angle taken off as GpsAttitude does.
    float podOff = fabsf(remainderf(podBankSlow - slip - gpsBank, 360));
    float panelOff = fabsf(remainderf(panelBankSlow - slip - gpsBank, 360));
    if (isfinite(podOff) && isfinite(panelOff) && fabsf(podOff - panelOff) >= 4 && fminf(podOff, panelOff) < 6) {
      (podOff > panelOff ? podDoubted : panelDoubted) = true;
    } else {
      // The nose is seldom more than 6 degrees under the path or 16 over it: one outside that, the other in.
      auto out = [&](float pitch) { return fmaxf(gpsPath - 6 - pitch, pitch - gpsPath - 16); };
      float podOut = out(podPitchSlow), panelOut = out(panelPitchSlow);
      if (isfinite(podOut) && isfinite(panelOut) && (podOut > 0) != (panelOut > 0))
        (podOut > 0 ? podDoubted : panelDoubted) = true;
    }
    differ = !podDoubted && !panelDoubted && now - apartAt >= unsettledMs;
  }

  void choose(const CabinImu& panel, uint32_t now) {
    bool pod = podUsable && !podDoubted, own = panelUsable && !panelDoubted;
    if (own || !podExpected) backupSeenAt = now;
    bool takePod = pod && (source != Panel || !own || now - podGoodAt >= returnMs);
    Source to = takePod ? Pod : own ? Panel : None;
    if (to == Pod) everPod = true;
    if (to == source) return;
    // Between two that agree the change is not to be seen: the difference, a degree or so, is let go over a
    // moment. From one that was wrong, or from nothing, the good one is drawn as it is.
    float bank = to == Pod ? ImuProcessor::bankDegrees(podPose) : panel.bank;
    float pitch = to == Pod ? ImuProcessor::pitchDegrees(podPose) : panel.pitch;
    float yaw = to == Pod ? bearing(podPose) : panel.yaw;
    bool both = to != None && source != None;
    float overBank = remainderf(lastBank - bank, 360), overPitch = lastPitch - pitch;
    bool ease = both && fabsf(overBank) < apartDeg && fabsf(overPitch) < apartDeg;
    easeBank = ease ? overBank : 0, easePitch = ease ? overPitch : 0;
    // Each source's yaw has its own zero: the heading the gyro carries goes on from where it was.
    if (to != None) yawOffset = drawn && switches ? remainderf(lastYaw - yaw, 360) : 0;
    source = to, sourceAt = now;
    ++switches;
  }
  static float bearing(const Rotation& a) {
    Rotation nose = a.nose();
    return atan2f(nose.x, nose.y) * RAD_TO_DEG;
  }

  void fromPod(CabinImu& out, const Mount& mount, uint32_t now, float dt) {
    // Carried on by its own rates to now: a frame is some 20 to 60 ms old when it is drawn.
    float age = fminf(.1f, since(podPoseAt, now) * .001f);
    float size = sqrtf(podRate[0] * podRate[0] + podRate[1] * podRate[1] + podRate[2] * podRate[2]), half = size * age / 2;
    float s = size > 1e-6f ? sinf(half) / size : 0;
    Rotation a = podPose * Rotation{podRate[0] * s, podRate[1] * s, podRate[2] * s, cosf(half)};
    Rotation toSensor = mount.correction();
    out.bank = ImuProcessor::bankDegrees(a);
    out.pitch = ImuProcessor::pitchDegrees(a);
    out.yaw = bearing(a);
    out.rawPose = a * toSensor.inverse();
    out.aligning = out.gyroBeyond = false;
    Rotation force = rotated(toSensor, podForce), rate = rotated(toSensor, podRate);
    out.accel[0] = force.x, out.accel[1] = force.y, out.accel[2] = force.z;
    out.gyro[0] = rate.x, out.gyro[1] = rate.y, out.gyro[2] = rate.z;
    // As ImuProcessing has them from the panel's sensor: the load over 70 ms, the turn over half a second with
    // the same quiet middle, the change of speed along the nose over 0.2 s.
    float g = sqrtf(podForce[0] * podForce[0] + podForce[1] * podForce[1] + podForce[2] * podForce[2]) / 9.80665f;
    totalG = isfinite(totalG) ? totalG + (g - totalG) * dt / (.07f + dt) : g;
    Rotation nose = a.nose();
    float level = nose.x * nose.x + nose.y * nose.y;
    float upY = 2 * (a.y * a.z + a.w * a.x), upZ = 1 - 2 * (a.x * a.x + a.y * a.y);
    bool turning = level >= .03f;
    if (turning) turnRate += (-(podRate[1] * upY + podRate[2] * upZ) * RAD_TO_DEG / level - turnRate) * (1 - expf(-dt / .35f));
    float ahead = podForce[0] - 9.80665f * sinf(out.pitch * DEG_TO_RAD);
    along = isfinite(along) ? along + (ahead - along) * dt / (.2f + dt) : ahead;
    out.totalG = totalG;
    out.turnRate = fabsf(turnRate) < .2f ? 0 : turnRate;
    out.along = along;
    const uint32_t at = now - since(podPoseAt, now);
    out.poseAt = out.accelAt = out.gyroAt = out.alongAt = at;
    out.turnAt = turning ? at : 0;
  }
};
