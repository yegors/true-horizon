#pragma once
#include <Arduino.h>
#include <math.h>
#include <string.h>
#include "FlightModel.h"
#include "ImuProcessing.h"
#include "PodReplies.h"
#include <PodAir.h>
#include <PodAttitude.h>
#include "CabinGps.h"
#include "UbxPvt.h"
#include "MagVar.h"
#include "AirInstruments.h"

// The simulator's sensors. The simulated aircraft (FlightModel.h) is the truth; this makes what
// each real sensor would report from inside it, at that sensor's own rate, in its own units and
// frames, with its noise, its errors and its delays, and hands the reports to the same code the
// real ones go through:
//
//   attitude sensor  BNO085 reports (accelerometer and calibrated gyro at 100 Hz, calibrated
//                    field at 50 Hz, rotation vector at 25 Hz, game rotation vector, gravity and
//                    linear acceleration at 10 Hz) through the panel's mount, into ImuProcessing.h
//   GPS              UBX frames as the NEO-F10N sends them: NAV-PVT at 5 Hz, 70 ms after its
//                    epoch, NAV-SAT, NAV-SIG and SEC-SIG once a second, into UbxPvt.h's decoder
//   cabin static     the cabin BMP580 at 10 Hz, a little below outside pressure at speed
//   sensor pod       the pod's own sampling (BMP585 static, Matek pitot counts through the pod's
//                    PitotIndication, the laser's shots along the beam to the ground) and its
//                    replies over the link, with the link's holes, into PodReplies.h
//   pod's gyro       the ICM-45686 at 100 Hz through the pod's own attitude filter (PodAttitude.h), with the
//   and compass      RM3100's field, sent 50 times a second over the same link (PodLink::AttitudeFrame)
//
// Faults are set on the sensors (SimFaults), never on the display: whatever the panel then shows
// is what it would show in the air with that sensor in that state.
//
// Sizes of noise and error are ours, from the parts' datasheets where they give one, and from the
// panel's own blackbox at rest on the bench where they were guesses (simulator.md, "Measured"): the
// compass's noise and the pitot's counts. They never feed a decision.

struct SimFaults {
  bool attitude = false;     // The BNO085 falls silent.
  bool gps = false;          // The receiver falls silent: no bytes at all.
  bool jammed = false;       // The receiver hears jamming: no fix, SEC-SIG says critical.
  bool cabinStatic = false;  // The cabin BMP580 stops answering.
  bool link = false;         // No replies from the pod: out of range, or its power is gone.
  bool pitot = false;        // The pitot ices over: the pressure in it bleeds away.
  bool podStatic = false;    // The pod's static port is blocked: its pressure holds.
  float podDriftPa = 0;      // Taken off the pod's static pressure: its sensor has drifted, and reads high.
  bool gpsPoor = false;      // The receiver keeps 5 satellites at a PDOP of 4.5, and states its height to 40 ft.
  float gpsHighFt = 0;       // Its height this much over the truth, whatever it states.
  bool laser = false;        // The laser stops sending.
  bool holes = true;         // The link drops replies now and then, as a weak one does.

  // More ways each sensor fails (simulator.md, "Faults"). The sizes are ours: they are what shows the
  // failure on the display within a minute, not a measurement of any part.
  // The attitude sensor.
  bool attitudeFrozen = false;   // It repeats its last reports: the link is alive and the numbers do not change.
  bool gyroZero = false;         // Its gyro reads nothing: every rate is zero.
  bool gyroAxis = false;         // One axis of its gyro holds what it last read: the sensor's x, the aircraft's
                                 // roll axis with the panel mounted square.
  bool gyroDrift = false;        // Its gyro reads a pitch rate that is not there, growing to 4 degrees a second:
                                 // twice what the attitude filter can learn as a bias (Ahrs.h).
  bool attitudeRestart = false;  // It restarts by itself: nothing for 0.3 s, then its reports again, with
                                 // everything it had learned gone. Clears itself once it reports.
  bool compass = false;          // Something magnetic beside the panel turns its compass 20 degrees, and the
                                 // sensor still calls its heading good.
  // The GPS receiver.
  bool gpsSpoof = false;    // A false signal: the receiver says so (SEC-SIG), and its position is led away.
  bool gpsRestart = false;  // It restarts: silent for 1 s, then 8 s with no fix. Clears itself with the fix.
  bool gps2d = false;       // Four satellites low in the sky: a 2D fix, its height held and not to be used.
  bool gpsWalk = false;     // Its position is led away at 40 kt, and nothing it reports says so.
  bool gpsJump = false;     // Its position is 2 NM north of the truth, at once.
  bool gpsFrozen = false;   // It repeats one position, height and velocity, each with a new time.
  bool gpsHigh = false;     // Its height reads 400 ft over the truth, stated as good.
  // The cabin's pressure sensor.
  bool cabinFrozen = false;  // It repeats one pressure, each sample new.
  bool cabinDrift = false;   // It reads lower by 4 Pa more each second, to 500 Pa: the altitude 140 ft high.
  // The pod is an MK1-B (hardware/breakout-build, "Pod"): one pitot and one static line, the first through a
  // water trap to both airspeed sensors' high ports, the second to their low ports and to the BMP585.
  // The pod's static sensor.
  bool podStaticSilent = false;  // The BMP585 stops answering, the pod and its link alive.
  bool podStaticDrift = false;   // It reads lower by 5 Pa more each second, to 300 Pa: the altitude 80 ft high.
  // The pitot's line, the same at both airspeed sensors.
  bool pitotLeak = false;     // A leak before the tee: a fifth of the pressure is lost, 10 kt at 100.
  bool pitotBlocked = false;  // The tube and its drain are blocked: the pressure in it is kept, and the
                              // airspeed then reads as an altimeter does, higher in a climb.
  // The first airspeed sensor, the MS5525DSO.
  bool pitotStuck = false;   // It repeats one reading, each sample new.
  bool pitotSilent = false;  // It stops answering: the part, or the 5 V supply (U1) that only it has.
  bool pitotZero = false;    // Its zero is 100 Pa out, as from heat: 25 kt read at rest.
  // The second, the SDP33.
  bool secondSilent = false;  // It stops answering.
  bool secondLow = false;     // A leak in its own leg, after the tee: it reads a quarter low.
  // The outside air.
  bool oatSilent = false;     // The SHT41 stops answering.
  bool oatWarm = false;       // It reads 20 C warm, as one in the sun or beside something hot.
  // The laser.
  bool laserNoEcho = false;  // It sends, and nothing comes back.
  bool laserStuck = false;   // It repeats one range, each shot new.
  bool laserFalse = false;   // Its window is fouled: every shot comes back from 0.4 m.
  // The pod itself.
  bool podRestart = false;  // It restarts (a brownout): its radio back after 3 s, its sensors after it (PodWake),
                            // as a new session. Clears itself with its first reply.
  bool podBus = false;      // Its sensor bus sticks: both airspeed sensors, the static sensor, the SHT41 and
                            // the cell's monitor stop answering. With no cell voltage read, the laser is
                            // switched off (CellGuard).
  bool cell = false;        // Its cell runs down, 0.02 V a second from 3.9 V: the laser is switched off at
                            // 3.5 V, and the pod stops at 3.3 V. Off, the cell is full again and the pod starts.
  bool cellMonitor = false; // Its cell's monitor alone stops answering: with no voltage read, the pod switches
                            // the laser off, and has nothing to say of its cell.
  // The pod's gyro and accelerometer, the first source of attitude (AttitudeChain.h), and its magnetometer.
  bool podGyro = false;           // The ICM-45686 stops answering, the pod and its link alive.
  bool podGyroFrozen = false;     // It repeats one reading, each frame new.
  bool podGyroDrift = false;      // It reads a roll rate that is not there, 1.5 degrees a second.
  bool podCompass = false;        // The RM3100 stops answering.
  bool podCompassTurned = false;  // Something magnetic on the pod turns its compass 20 degrees.
};

// The sensors' imperfections beyond their noise, as a panel in a piston aircraft meets them. All off
// by default, as the bench and the browser want a steady picture; the desktop flights turn them on to fly
// the panel through what the air will give it (tests/flights/Realism.h). The sizes are ours: the parts'
// datasheets give the noise, not what an installation adds.
struct SimRealism {
  // The engine shakes the panel: accelerometer m/s^2 and gyro rad/s RMS at full power, a third of it at
  // idle. A panel-mounted MEMS part in a four-cylinder single sees around 0.05 to 0.1 g of it after its own
  // filtering.
  float vibration = 0, gyroVibration = 0;
  float gyroWander = 0;  // The gyro's bias walks, rad/s per root second, beyond the BNO085's own calibration.
  float deviation = 0;   // Magnetic deviation, degrees, swinging once round the compass, and a fixed
  float deviationFixed = 0;  // part: the cabin's steel and its currents, which no calibration takes out.
  float gpsDropped = 0;      // The share of GPS epochs whose frame never arrives.
  uint32_t gpsJitterMs = 0;  // Up to this much later than the usual 70 ms.
  bool noSbas = false;       // No SBAS: the position wanders twice as far, the height three times.
  // The pod's static port reads low (and the altitude high) by this share of the dynamic pressure, and more
  // by `staticPerAlpha` for each radian of angle of attack above the cruise's: a port's position error.
  float staticShare = 0, staticPerAlpha = 0;
};

// The ground under the aircraft as a plane: its height (m above the geoid) and its rise to the
// east and north (m per m). Enough to aim the laser at hills.
struct SimGround {
  float height = NAN, slopeEast = 0, slopeNorth = 0;
  bool water = false;  // Open water, by the terrain store: the laser's beam glances off it (shoot).
};

struct SimNoise {
  uint32_t state = 0x9e3779b9;
  float uniform() {  // 0..1
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return (state >> 8) * (1.f / 16777216.f);
  }
  float normal() {  // Unit spread (Box-Muller).
    float u = fmaxf(1e-7f, uniform()), v = uniform();
    return sqrtf(-2 * logf(u)) * cosf(6.2831853f * v);
  }
};

// The simulator's clock at its start: UTC, 2026-12-07 15:00. A host may move it
// (tools/phone/SimPanel.h), to show its own place in daylight.
inline int64_t simStartUnix = 1796655600;
// A pod switched on with the panel, after it: its radio associates once the ESP32 has booted, then the pitot
// and the laser report, the static port last. Milliseconds from power-on. The web bench's switch-on keeps the same.
struct PodWake {
  static constexpr uint32_t link = 3000, sensors = 4200, pressure = 5200;
};
struct SimSensors {
  SimFaults faults;
  SimRealism real;
  ImuProcessor imu;
  CabinGps gps;
  CabinPressure pressure;
  PodStatus pod{};
  // The pod has a gyro and a magnetometer, as MK1-B has. Off, it is a pod without, as MK1: the panel's own sensor
  // is then the only one, and what a flight does to it is what the display shows.
  bool podHasGyro = true;
  bool airspeedDoubted = false;  // What the panel told it (PodLink::AirspeedDoubted).

  // Which of the pod's two airspeed sensors its answer is from, and its cell's voltage: for the flights.
  AirspeedPair::State airspeedFrom() const { return pair.state; }
  float cellVolts() const { return cellV; }

  // Fresh sensors, as at power-on: the pod boots again, the GPS starts with a fix.
  void begin(uint32_t now) {
    startedAt = now;
    wakeAt = 0;
    imu.reset();
    gps = CabinGps{};
    pressure = CabinPressure{};
    pod = PodStatus{};
    snprintf(pod.paired, sizeof(pod.paired), "%s", "5E:00:00:00:51:4D");
    pod.ready = true;
    pod.radioReadyAt = pod.selectedAt = now;
    receiver.reset();
    replies = PodReplies{};
    latest = PodLink::Reply{};
    latest.version = PodLink::version;
    latest.boot = 0x51310000u + noise.state % 65536;
    latest.zeroCounts = pitotZero;
    latest.zeroState = PodLink::ZeroSaved;
    pitotTape.reset();
    podOffset = 7000 + uint32_t(noise.uniform() * 100000);
    nextImu = nextField = nextRotation = nextSlow = nextBaro = now;
    nextEpoch = now + 100;
    nextSky = now + 400;
    nextPodSample = nextShot = nextExchange = nextAirTemp = now + 300;
    pending = false;
    holeUntil = 0;
    nextHole = now + holeGap();
    linkDownAt = 0;
    joined = true;
    pod.connected = true;
    pod.associatedAt = now;
    lastShotAt = now;
    previousAt = 0;
    for (float& b : gyroBias) b = noise.normal() * .0015f;
    throttle = 0;
    headingError = noise.normal() * 1.f;
    fieldAt = 0;
    imuQuietUntil = gpsQuietUntil = gpsFixAt = busTriedAt = 0;
    restartingImu = restartingGps = restartingPod = false;
    gyroDriftRate = cabinDriftPa = podDriftPa = 0;
    ledEast = 0;
    flatAltitude = NAN;
    lastAccel[0] = lastAccel[1] = 0, lastAccel[2] = g0;
    lastGyro[0] = lastGyro[1] = lastGyro[2] = 0;
    haveField = haveRotation = haveSlow = haveEpoch = false;
    trappedPa = heldLinePa = NAN;
    heldCounts = heldRangeDm = 0;
    pair.reset();
    cellGuard = CellGuard{};
    cellV = cellFullV;
    cellAt = 0;
    podDead = false;
    podFilter.reset();
    nextPodGyro = now + 300;
    podGyroSequence = 0;
    podFramesDue = 0;
    // What is left of its bias once the pod has learned it at rest before the flight, and keeps it.
    for (float& b : podGyroBias) b = podNoise.normal() * .0004f;
    const float learned[3] = {0, 0, 0};
    podFilter.knownBias(learned);
    haveHeldPodGyro = false;
  }

  // Fresh sensors as when the panel is switched on: as begin(), and the pod not yet awake (PodWake). Only a
  // start-up in the simulator asks for this; the simulator chosen from the menu has its pod at once.
  void powerUp(uint32_t now) {
    begin(now);
    joined = false;
    pod.connected = false;
    pod.associatedAt = 0;
    wakeAt = now ? now : 1;
  }
  // The pod's part `ms` after its power-on is running at `now`: always, unless powerUp() started it.
  bool awake(uint32_t now, uint32_t ms) const { return !wakeAt || int32_t(now - (wakeAt + ms)) >= 0; }

  // The aircraft was moved as only a simulator can move it (a jump, a reset): what integrates or
  // smooths over time starts again from where it now is, or it would take the move for motion. The
  // attitude sensor aligns again; the pitot reads again after its three samples, rather than show
  // the old flight's speed meanwhile. The GPS and the barometers simply report the new place. A
  // failed sensor stays failed.
  void jumped(uint32_t now) {
    imu.reset();
    gps.position.moved();  // The receiver went with the aircraft: its next fixes are not a jump of its own.
    nextImu = nextField = nextRotation = nextSlow = now;
    previousAt = 0;  // No acceleration or rate from the move itself.
    podFilter.reset();
    pod.attitudeAt = 0;
    nextPodGyro = now;
    pitotTape.reset();
    latest.sensors &= ~PodLink::Airspeed;
    latest.airspeedCentiKt = 0;
    pod.reply.sensors &= ~PodLink::Airspeed;
  }

  // Once a loop, after the model has been stepped to `now`. `latitude` and `longitude` are where
  // the aircraft is; `mount` is the panel's, so the reports reach the panel as the real sensor's do.
  void step(const FlightModel& f, double latitude, double longitude, const SimGround& ground, const Mount& mount,
            uint32_t now) {
    if (!startedAt) begin(now);
    Rotation correction = mount.correction();
    if (correction.x != mounted.x || correction.y != mounted.y || correction.z != mounted.z ||
        correction.w != mounted.w || !mountKnown) {
      mounted = correction;
      mountKnown = true;
      imu.setMount(mount);
    }
    throttle = f.throttle;
    truth(f, latitude, longitude, now);
    alpha = f.alpha - f.incidence;
    stepImu(now);
    stepGps(f, now);
    stepBaro(f, now);
    stepPod(f, ground, now);
  }

 private:
  static constexpr float g0 = 9.80665f, deg = 0.017453292519943295f;
  static constexpr float pitotZero = 8190;  // Matek counts in still air, on a step.
  static constexpr int pitotStep = 6;       // Its resolution, counts.
  static constexpr float pitotPaPerCount = 2 * 6894.757f / (.8f * 16383);  // Type A, +/-1 psi.
  static constexpr uint32_t laserPeriod = 100, exchangeMs = 40;    // Laser shots; link round, ms.
  static constexpr float laserSure = 950, laserLast = 1050;        // Slant range, m: always, never.

  SimNoise noise;
  // The pod's air temperature and humidity draw from a stream of their own: a sensor added to the
  // simulator does not move every other sensor's noise, and so every flight flown before it.
  SimNoise airNoise{0x5bd1e995};
  uint32_t startedAt = 0;
  uint32_t wakeAt = 0;  // When powerUp() switched the pod on; 0, awake from the start.
  float throttle = 0, alpha = 0;  // The engine's, for its vibration; the wing's over the cruise's, radians.
  // A deviation, degrees, for a heading (true, radians from the attitude): the swinging part and the fixed.
  float deviationAt(const Rotation& pose) const {
    float turned = faults.compass ? compassTurnDeg : 0;
    if (!real.deviation && !real.deviationFixed) return turned;
    Rotation nose = rotateVector(pose, 1, 0, 0);
    float heading = atan2f(nose.x, nose.y);
    return turned + real.deviationFixed + real.deviation * sinf(heading + .7f);
  }
  Rotation mounted;
  bool mountKnown = false;

  // ---- The truth, once a loop ----
  Rotation attitude;  // Aircraft to world (east, north, up; true north).
  Rotation rate;      // Body rates, rad/s, aircraft axes (x forward, y left, z up).
  float force[3]{};   // Specific force, m/s^2, aircraft axes.
  float velocity[3]{};
  double latitude = 0, longitude = 0;
  float altitude = 0;
  uint32_t previousAt = 0;
  Rotation previousAttitude;
  float previousVelocity[3]{};

  static Rotation around(float x, float y, float z, float angle) {
    float s = sinf(angle / 2);
    return {x * s, y * s, z * s, cosf(angle / 2)};
  }
  void truth(const FlightModel& f, double lat, double lon, uint32_t now) {
    latitude = lat;
    longitude = lon;
    altitude = f.altitude;
    attitude = Rotation::aroundZ((90 - f.heading) * deg) * around(0, 1, 0, -f.pitch * deg) *
               around(1, 0, 0, f.bank * deg);
    float v[3] = {f.groundEast(), f.groundNorth(), f.wheels ? 0.f : f.vertical};
    float dt = (now - previousAt) * .001f;
    bool continuous = previousAt && dt > 0 && dt < .5f;
    float accel[3]{};
    if (continuous) {
      for (int i = 0; i < 3; i++) accel[i] = (v[i] - previousVelocity[i]) / dt;
      // The change of attitude over the loop, as the rate that makes it.
      Rotation d = previousAttitude.inverse() * attitude;
      if (d.w < 0) d = {-d.x, -d.y, -d.z, -d.w};
      float half = acosf(fminf(1, d.w)), s = sinf(half);
      float k = s > 1e-6f ? 2 * half / s / dt : 2 / dt;
      rate = {d.x * k, d.y * k, d.z * k, 0};
    } else {
      rate = {};
    }
    accel[2] += g0;
    Rotation body = rotateVector(attitude.inverse(), accel[0], accel[1], accel[2]);
    force[0] = body.x;
    force[1] = body.y;
    force[2] = body.z;
    memcpy(previousVelocity, v, sizeof(v));
    memcpy(velocity, v, sizeof(v));
    previousAttitude = attitude;
    previousAt = now;
  }

  // ---- Attitude sensor ----
  uint32_t nextImu = 0, nextField = 0, nextRotation = 0, nextSlow = 0, driftAt = 0;
  float gyroBias[3]{};
  float headingError = 0;  // The rotation vector's own, degrees; it wanders.
  float fieldWorld[3]{};   // The earth's field here, uT, east/north/up.
  // The installation's own field in the sensor's frame, uT, as the BNO085's uncalibrated report has it: the
  // installation calibration (CompassCal.h) finds it.
  float hardIron[3] = {7, -5, 4};
  float variation = 0;
  uint32_t fieldAt = 0;
  double fieldLatitude = 1e9, fieldLongitude = 1e9;

  Rotation sensorPose() const { return attitude * mounted.inverse(); }  // Sensor to world.
  Rotation toSensor(const float v[3]) const { return rotateVector(mounted, v[0], v[1], v[2]); }

  void updateField(uint32_t now) {
    if (fieldAt && now - fieldAt < 5000 && fabs(latitude - fieldLatitude) < .05 && fabs(longitude - fieldLongitude) < .05)
      return;
    float year = gps.hasDate() ? decimalYear(gps.year, gps.month, gps.day) : 2026.9f;
    wmm::Field w = wmm::field(latitude, longitude, altitude * .001, isfinite(year) ? year : 2026.9);
    fieldWorld[0] = float(w.east) * .001f;
    fieldWorld[1] = float(w.north) * .001f;
    fieldWorld[2] = float(-w.down) * .001f;
    variation = float(atan2(w.east, w.north));
    fieldAt = now;
    fieldLatitude = latitude;
    fieldLongitude = longitude;
  }

  // A restart of the sensor alone: its reset clears what the panel's processing had (CabinSensors.cpp,
  // resetAcquisition), and its first reports come 0.3 s later (ImuProcessing.h, imuStartMs).
  static constexpr uint32_t imuRestartMs = 300;
  static constexpr float compassTurnDeg = 20;
  static constexpr float gyroDriftTo = .07f, gyroDriftPerSecond = .0035f;  // rad/s, and its growth each second.
  uint32_t imuQuietUntil = 0;
  bool restartingImu = false;
  float gyroDriftRate = 0;
  // The last reports sent, for a sensor that repeats them.
  float lastAccel[3]{}, lastGyro[3]{}, lastField[3]{}, lastRawField[3]{}, lastDown[3]{}, lastLinear[3]{};
  Rotation lastRotation, lastGame;
  bool haveField = false, haveRotation = false, haveSlow = false;

  void stepImu(uint32_t now) {
    if (faults.attitudeRestart && !restartingImu) {
      restartingImu = true;
      imuQuietUntil = now + imuRestartMs;
      imu.reset();
    }
    if (!faults.attitudeRestart) restartingImu = false;
    if (restartingImu && int32_t(now - imuQuietUntil) >= 0 && !faults.attitude) restartingImu = faults.attitudeRestart = false;
    if (faults.attitude || restartingImu) {
      nextImu = nextField = nextRotation = nextSlow = now;
      return;
    }
    const bool still = faults.attitudeFrozen;
    gyroDriftRate = faults.gyroDrift ? fminf(gyroDriftTo, gyroDriftRate + gyroDriftPerSecond * fminf(.5f, (now - driftAt) * .001f)) : 0;
    driftAt = now;
    if (int32_t(now - nextImu) > 500) nextImu = nextField = nextRotation = nextSlow = now;  // A stalled host.
    updateField(now);
    // The engine's shake, a third of it at idle, and the bias's walk over each 10 ms.
    float shake = .33f + .67f * constrain(throttle, 0.f, 1.f), an = .04f + real.vibration * shake,
          gn = .002f + real.gyroVibration * shake, walk = real.gyroWander * .1f;
    while (int32_t(now - nextImu) >= 0) {
      uint32_t at = nextImu;
      uint64_t us = uint64_t(at) * 1000 + 137;
      Rotation a = toSensor(force);
      // C++ leaves argument evaluation order unspecified. Draw Z, Y, X explicitly to
      // preserve the GCC flight baselines and give every compiler the same sensor noise.
      const float az = noise.normal(), ay = noise.normal(), ax = noise.normal();
      if (!still) lastAccel[0] = a.x + ax * an, lastAccel[1] = a.y + ay * an, lastAccel[2] = a.z + az * an;
      imu.accelerometer(lastAccel[0], lastAccel[1], lastAccel[2], us, at);
      // The pitch rate that is not there is about the aircraft's own pitch axis, its y: nose up.
      float r[3] = {rate.x, rate.y - gyroDriftRate, rate.z};
      Rotation w = toSensor(r);
      if (walk)
        for (float& b : gyroBias) b += noise.normal() * walk;
      const float gz = noise.normal(), gy = noise.normal(), gx = noise.normal();
      if (!still) {
        if (!faults.gyroAxis) lastGyro[0] = w.x + gyroBias[0] + gx * gn;
        lastGyro[1] = w.y + gyroBias[1] + gy * gn;
        lastGyro[2] = w.z + gyroBias[2] + gz * gn;
        if (faults.gyroZero) lastGyro[0] = lastGyro[1] = lastGyro[2] = 0;
      }
      imu.gyroscope(lastGyro[0], lastGyro[1], lastGyro[2], us + 400, at);
      nextImu += 10;
    }
    Rotation pose = sensorPose();
    float deviation = deviationAt(pose) * deg;
    while (int32_t(now - nextField) >= 0) {
      // The cabin's own field turns the earth's as the deviation does.
      Rotation turned =
          rotateVector(Rotation::aroundZ(-deviation), fieldWorld[0], fieldWorld[1], fieldWorld[2]);
      Rotation b = rotateVector(pose.inverse(), turned.x, turned.y, turned.z);
      // 0.55 to 0.71 uT RMS on each axis at rest on the bench (the blackbox, 2026-12-06).
      float nx = noise.normal() * .65f, ny = noise.normal() * .65f, nz = noise.normal() * .65f;
      if (!still || !haveField) {
        lastField[0] = b.x + nx, lastField[1] = b.y + ny, lastField[2] = b.z + nz;
        // Before the sensor's own calibration, the installation's iron is in it too.
        for (int i = 0; i < 3; i++) lastRawField[i] = lastField[i] + hardIron[i];
        haveField = true;
      }
      imu.magneticField(lastField[0], lastField[1], lastField[2], 3, nextField);
      imu.magneticUncalibrated(lastRawField[0], lastRawField[1], lastRawField[2], nextField);
      nextField += 20;
    }
    while (int32_t(now - nextRotation) >= 0) {
      // Referenced to magnetic north, with the fusion's own small heading error.
      headingError += (-headingError * .04f + noise.normal() * .2f) * .04f;
      Rotation q = Rotation::aroundZ(variation + headingError * deg + deviation) * pose;
      if (!still || !haveRotation) lastRotation = q, haveRotation = true;
      imu.rotation(true, lastRotation.x, lastRotation.y, lastRotation.z, lastRotation.w, 3, nextRotation);
      nextRotation += 40;
    }
    while (int32_t(now - nextSlow) >= 0) {
      Rotation q = Rotation::aroundZ(1.f) * pose;  // The game rotation vector: its own yaw.
      Rotation down = rotateVector(pose.inverse(), 0, 0, g0);
      Rotation a = toSensor(force);
      if (!still || !haveSlow) {
        lastGame = q;
        lastDown[0] = down.x, lastDown[1] = down.y, lastDown[2] = down.z;
        lastLinear[0] = a.x - down.x, lastLinear[1] = a.y - down.y, lastLinear[2] = a.z - down.z;
        haveSlow = true;
      }
      imu.rotation(false, lastGame.x, lastGame.y, lastGame.z, lastGame.w, 3, nextSlow);
      imu.gravity(lastDown[0], lastDown[1], lastDown[2], nextSlow);
      imu.linear(lastLinear[0], lastLinear[1], lastLinear[2], nextSlow);
      nextSlow += 100;
    }
  }

  // ---- GPS ----
  UbxReceiver receiver;
  uint32_t nextEpoch = 0, nextSky = 0;
  struct Epoch {
    uint32_t at;
    double latitude, longitude;
    float altitude, velocity[3];
  } epoch{};
  bool pending = false;
  uint32_t lateMs = 70;
  float errorEast = 0, errorNorth = 0, errorUp = 0;  // Metres; they wander over a minute.
  // A receiver that restarts says nothing for a second, then reports without a fix while it finds its
  // satellites again: 8 s, a hot start's. A position led away goes east at 40 kt, its velocity with it, as a
  // false signal drags a receiver; a jump is 2 NM north.
  static constexpr uint32_t gpsRestartQuietMs = 1000, gpsRestartFixMs = 9000;
  static constexpr float ledMps = 40 * .514444f, jumpM = 2 * 1852, gpsHighFt = 400;
  uint32_t gpsQuietUntil = 0, gpsFixAt = 0;
  bool restartingGps = false, haveEpoch = false;
  float ledEast = 0;       // How far east the position has been led from the truth, metres.
  float flatAltitude = NAN;  // The height a 2D fix holds, metres.
  bool led() const { return faults.gpsSpoof || faults.gpsWalk; }
  // No fix: jammed, or still finding its satellites after a restart.
  bool gpsSearching() const { return faults.jammed || restartingGps; }

  static int64_t daysFromCivil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = unsigned(y - era * 400), doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + int64_t(doe) - 719468;
  }
  static void civilFromDays(int64_t z, int& y, unsigned& m, unsigned& d) {
    z += 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = unsigned(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y = int(yoe + era * 400 + (m <= 2));
  }

  static void put16(uint8_t* p, uint16_t v) { memcpy(p, &v, 2); }
  static void put32(uint8_t* p, uint32_t v) { memcpy(p, &v, 4); }
  void send(uint8_t cls, uint8_t id, const uint8_t* payload, uint16_t length) {
    uint8_t head[6] = {0xb5, 0x62, cls, id, uint8_t(length), uint8_t(length >> 8)};
    uint8_t a = 0, b = 0;
    for (int i = 2; i < 6; i++) b += a += head[i];
    for (uint16_t i = 0; i < length; i++) b += a += payload[i];
    for (uint8_t c : head) receiver.receive(c, gps);
    for (uint16_t i = 0; i < length; i++) receiver.receive(payload[i], gps);
    receiver.receive(a, gps);
    receiver.receive(b, gps);
    gps.bytes += length + 8;
    gps.lastByte = millis();
  }
  uint32_t timeOfWeek(uint32_t at, int64_t& unixSeconds, unsigned& millisecond) const {
    int64_t ms = simStartUnix * 1000 + int64_t(at - startedAt);
    unixSeconds = ms / 1000;
    millisecond = unsigned(ms % 1000);
    int64_t gpsSeconds = unixSeconds - 315964800 + 18;  // GPS time runs 18 s ahead of UTC.
    return uint32_t((gpsSeconds % 604800) * 1000 + millisecond);
  }
  void sendPvt(const Epoch& e) {
    uint8_t p[92]{};
    int64_t unixSeconds;
    unsigned ms;
    put32(p, timeOfWeek(e.at, unixSeconds, ms));
    int y;
    unsigned mo, d;
    civilFromDays(unixSeconds / 86400, y, mo, d);
    unsigned second = unsigned(unixSeconds % 86400);
    put16(p + 4, uint16_t(y));
    p[6] = uint8_t(mo);
    p[7] = uint8_t(d);
    p[8] = uint8_t(second / 3600);
    p[9] = uint8_t(second / 60 % 60);
    p[10] = uint8_t(second % 60);
    p[11] = 0x07;  // Date, time, fully resolved.
    // No fix before the receiver has its satellites: a real one never reports a fix from none.
    bool fix = !gpsSearching() && usedCount > 0;
    // Four satellites low in the sky give a position and no height: a 2D fix, without SBAS.
    bool flat = fix && faults.gps2d;
    p[20] = fix ? (flat ? 2 : 3) : 0;
    p[21] = fix ? (real.noSbas || flat ? 0x01 : 0x03) : 0;  // gnssFixOK, differential (SBAS).
    p[23] = fix ? uint8_t(usedCount) : 0;
    put32(p + 24, uint32_t(int32_t(lround(e.longitude * 1e7))));
    put32(p + 28, uint32_t(int32_t(lround(e.latitude * 1e7))));
    float up = (faults.gpsHighFt + (faults.gpsHigh ? gpsHighFt : 0)) * .3048f;
    put32(p + 32, uint32_t(int32_t(lround((e.altitude + up - 35) * 1000))));  // Ellipsoid, a nominal geoid.
    put32(p + 36, uint32_t(int32_t(lround((e.altitude + up) * 1000))));
    put32(p + 40, fix ? (flat ? 30000 : real.noSbas ? 2800 : 1400) : 50000000);
    put32(p + 44, fix ? (flat ? 200000 : faults.gpsPoor ? 12200 : real.noSbas ? 6900 : 2300) : 50000000);
    put32(p + 48, uint32_t(int32_t(lround(e.velocity[1] * 1000))));
    put32(p + 52, uint32_t(int32_t(lround(e.velocity[0] * 1000))));
    put32(p + 56, uint32_t(int32_t(lround(-e.velocity[2] * 1000))));
    float speed = hypotf(e.velocity[0], e.velocity[1]);
    put32(p + 60, uint32_t(int32_t(lround(speed * 1000))));
    float track = fmodf(atan2f(e.velocity[0], e.velocity[1]) / deg + 360, 360);
    put32(p + 64, uint32_t(int32_t(lround(track * 1e5))));
    put32(p + 68, 150);
    float headAcc = fminf(180, atan2f(.15f, fmaxf(.01f, speed)) / deg);
    put32(p + 72, uint32_t(lround(headAcc * 1e5)));
    put16(p + 76, fix ? (flat ? 980 : faults.gpsPoor ? 450 : 110) : 9999);
    send(1, 7, p, sizeof(p));
  }
  // The sky: satellites in fixed orbits, turning slowly overhead.
  unsigned usedCount = 0;
  struct Orbit {
    uint8_t gnss, sv, dual;
    float azimuth, elevation, drift;
  };
  static constexpr Orbit orbits[18] = {
      {0, 2, 1, 40, 62, .004f},   {0, 5, 0, 110, 35, -.003f}, {0, 12, 1, 200, 48, .002f}, {0, 15, 0, 290, 22, .003f},
      {0, 18, 1, 330, 70, -.002f}, {0, 25, 0, 160, 12, .004f}, {0, 29, 0, 250, 8, -.003f},  {2, 4, 1, 80, 55, .002f},
      {2, 9, 1, 140, 28, -.002f}, {2, 19, 0, 230, 40, .003f}, {2, 27, 1, 310, 18, .002f}, {3, 22, 1, 20, 33, -.003f},
      {3, 35, 0, 180, 66, .002f}, {3, 44, 1, 270, 45, .003f}, {1, 131, 0, 205, 30, 0},    {1, 133, 0, 230, 26, 0},
      {0, 31, 0, 60, 4, .003f},   {2, 33, 0, 350, 3, -.002f}};
  void sendSky(uint32_t at) {
    int64_t unixSeconds;
    unsigned ms;
    uint32_t tow = timeOfWeek(at, unixSeconds, ms);
    float minutes = (at - startedAt) / 60000.f;
    constexpr unsigned n = sizeof(orbits) / sizeof(orbits[0]);
    uint8_t sat[8 + 12 * n]{};
    put32(sat, tow);
    sat[4] = 1;
    sat[5] = n;
    uint8_t sig[8 + 16 * 2 * n]{};
    put32(sig, tow);
    unsigned signals = 0;
    usedCount = 0;
    for (unsigned i = 0; i < n; i++) {
      const Orbit& o = orbits[i];
      float elevation = o.elevation + 6 * sinf(minutes * .05f + i);
      float azimuth = fmodf(o.azimuth + o.drift * minutes * 60 + 360, 360);
      bool up = elevation > 0;
      uint8_t cno = faults.jammed || !up ? 0 : uint8_t(28 + elevation * .25f + 2 * noise.uniform());
      bool used = cno && elevation > 10 && o.gnss != 1 && !(faults.gpsPoor && usedCount >= 5) && !restartingGps &&
                  !(faults.gps2d && usedCount >= 4);
      usedCount += used;
      uint8_t* s = sat + 8 + 12 * i;
      s[0] = o.gnss;
      s[1] = o.sv;
      s[2] = cno;
      s[3] = uint8_t(int8_t(lroundf(elevation)));
      put16(s + 4, uint16_t(int16_t(lroundf(azimuth))));
      put32(s + 8, (used ? 8u : 0u) | (cno ? 7u : 0u));
      // Each satellite's first band, and its second where it sends one and it is used.
      for (int band = 0; band < (o.dual ? 2 : 1); band++) {
        uint8_t* g = sig + 8 + 16 * signals++;
        g[0] = o.gnss;
        g[1] = o.sv;
        g[2] = band == 0 ? 0 : o.gnss == 0 ? 6 : o.gnss == 2 ? 3 : 7;
        g[6] = cno;
        put16(g + 10, used ? 8 : 0);
      }
    }
    send(1, 0x35, sat, sizeof(sat));
    sig[5] = uint8_t(signals);
    send(1, 0x43, sig, uint16_t(8 + 16 * signals));
    uint8_t sec[12]{};
    sec[0] = 1;
    sec[4] = uint8_t(1 | ((faults.jammed ? 3 : 1) << 1));  // Jamming: valid, then clear or critical.
    sec[8] = uint8_t(1 | ((faults.gpsSpoof ? 2 : 1) << 1));  // Spoofing: valid, then none or indicated.
    send(0x27, 9, sec, sizeof(sec));
  }
  void stepGps(const FlightModel& f, uint32_t now) {
    if (faults.gpsRestart && !restartingGps) {
      restartingGps = true;
      gpsQuietUntil = now + gpsRestartQuietMs;
      gpsFixAt = now + gpsRestartFixMs;
      usedCount = 0;
    }
    if (!faults.gpsRestart) restartingGps = false;
    if (restartingGps && int32_t(now - gpsFixAt) >= 0) restartingGps = faults.gpsRestart = false;
    if (faults.gps || (restartingGps && int32_t(now - gpsQuietUntil) < 0)) {
      nextEpoch = now + 200;
      nextSky = now + 1000;
      pending = false;
      receiver.reset();
      return;
    }
    if (int32_t(now - nextEpoch) > 2000) nextEpoch = now;
    while (int32_t(now - nextEpoch) >= 0) {
      // The receiver's position for this epoch; its frame reaches the panel 70 ms later.
      float keep = expf(-.2f / 60), kick = sqrtf(1 - keep * keep), wide = real.noSbas ? 2 : 1,
            high = real.noSbas ? 3 : 1;
      errorEast = errorEast * keep + .8f * wide * kick * noise.normal();
      errorNorth = errorNorth * keep + .8f * wide * kick * noise.normal();
      errorUp = errorUp * keep + 1.6f * high * kick * noise.normal();
      epoch.at = nextEpoch;
      // Led away: further each epoch while it lasts, and back at the truth at once when it ends.
      ledEast = led() ? ledEast + ledMps * .2f : 0;
      float awayNorth = faults.gpsJump ? jumpM : 0;
      // The same three draws as ever, in the order they were always made in: east, north, up.
      float v0 = noise.normal(), v1 = noise.normal(), v2 = noise.normal();
      if (!faults.gps2d)
        flatAltitude = NAN;
      else if (!isfinite(flatAltitude))
        flatAltitude = altitude + errorUp;
      // Repeating itself: the last position, height and velocity again, the time moving on.
      if (!(faults.gpsFrozen && haveEpoch)) {
        epoch.latitude = latitude + (errorNorth + awayNorth) / 111320.0;
        epoch.longitude = longitude + (errorEast + ledEast) / (111320.0 * cos(latitude * deg));
        epoch.altitude = isfinite(flatAltitude) ? flatAltitude : altitude + errorUp;
        epoch.velocity[0] = velocity[0] + v0 * .05f + (led() ? ledMps : 0);
        epoch.velocity[1] = velocity[1] + v1 * .05f;
        epoch.velocity[2] = isfinite(flatAltitude) ? 0 : velocity[2] + v2 * .05f;
        haveEpoch = true;
      }
      pending =
          !real.gpsDropped || noise.uniform() >= real.gpsDropped;  // A frame lost: the epoch never arrives.
      lateMs = 70 + (real.gpsJitterMs ? uint32_t(noise.uniform() * real.gpsJitterMs) : 0);
      nextEpoch += 200;
    }
    if (pending && int32_t(now - epoch.at) >= int32_t(lateMs)) {
      pending = false;
      sendPvt(epoch);
    }
    if (int32_t(now - nextSky) >= 0) {
      nextSky = now + 1000;
      sendSky(now);
    }
  }

  // ---- Cabin static ----
  uint32_t nextBaro = 0;
  float cabinDriftPa = 0;  // How far the cabin's sensor has drifted, read low.
  static constexpr float cabinDriftPerSecond = 4, cabinDriftTo = 500;
  void stepBaro(const FlightModel& f, uint32_t now) {
    if (faults.cabinStatic || int32_t(now - nextBaro) < 0) return;
    nextBaro = now + 100;
    // Repeating itself: the reading it has, as a new sample.
    if (faults.cabinFrozen && pressure.at) {
      pressure.at = now;
      return;
    }
    cabinDriftPa = faults.cabinDrift ? fminf(cabinDriftTo, cabinDriftPa + cabinDriftPerSecond * .1f) : 0;
    // The cabin sits a little below the outside air once moving: the slipstream draws on its vents.
    float q = .5f * f.density() * sq(f.trueAirspeed());
    float hPa = (f.pressure() - .02f * q - cabinDriftPa) * .01f + noise.normal() * .006f;
    pressure.hPa = hPa;
    pressure.temperatureC = 21 + noise.normal() * .02f;
    pressure.altitudeFt = pressureAltitudeFt(hPa);
    pressure.at = now;
  }

  // ---- Sensor pod ----
  PodReplies replies;
  PodLink::Reply latest{};
  PitotIndication pitotTape;
  uint32_t podOffset = 0;  // Pod clock = cabin clock + this.
  uint32_t nextPodSample = 0, nextShot = 0, nextExchange = 0, lastShotAt = 0, nextAirTemp = 0;
  uint32_t holeUntil = 0, nextHole = 0, linkDownAt = 0;
  bool joined = false;
  float icedPa = NAN;        // What is left in an iced pitot.
  float heldPressure = NAN;  // A blocked static port's.
  float trappedPa = NAN;     // The whole pressure kept in a blocked pitot tube.
  float podDriftPa = 0;      // How far the pod's static sensor has drifted, read low.
  uint16_t heldCounts = 0;   // The reading a stuck pitot sensor repeats.
  uint16_t heldRangeDm = 0;  // The range a stuck laser repeats.
  uint32_t busTriedAt = 0;   // When the pod last cleared a stuck sensor bus and started it again.
  bool restartingPod = false;
  // MK1-B's own: its two airspeed sensors into the one pressure it answers with, and its cell.
  AirspeedPair pair;
  SimNoise pairNoise{0x2545f491};  // The SDP33's, apart from the rest: the others' draws stay as they were.
  CellGuard cellGuard;
  static constexpr float cellFullV = 3.9f, cellDrainPerSecond = .02f, pitotZeroPa = 100, secondLowShare = .25f;
  float cellV = cellFullV;
  uint32_t cellAt = 0;
  bool podDead = false;     // The cell is under what the pod's computer runs on.
  float heldLinePa = NAN;   // The pressure kept in a blocked static line.
  static constexpr float podDriftPerSecond = 5, podDriftTo = 300, pitotLeakShare = .2f, oatWarmC = 20;
  static constexpr float laserFalseM = .4f;
  static constexpr uint32_t airTempLifetimeMs = 3000;  // pod.ino's airLifetimeMs.

  // The pod's gyro, accelerometer and magnetometer, through the pod's own filter (PodAttitude.h), and the frames
  // it sends. The noise is the ICM-45686's and the RM3100's by their datasheets, with what a mount adds; it draws
  // from a stream of its own, so the other sensors' stays as it was.
  PodAttitudeFilter podFilter;
  SimNoise podNoise{0x1f123bb5};
  float podGyroBias[3]{}, heldPodGyro[3]{}, heldPodForce[3]{};
  bool haveHeldPodGyro = false;
  uint32_t nextPodGyro = 0;
  uint16_t podGyroSequence = 0;
  unsigned podFramesDue = 0;
  static constexpr float podDriftRate = .026f;  // rad/s.
  static constexpr uint32_t podGyroMs = 10;
  void stepPodGyro(uint32_t now, bool linked) {
    latest.sensors &= ~(PodLink::Attitude | PodLink::Compass);
    bool gyro = podHasGyro && !podDead && !faults.podGyro, compass = podHasGyro && !podDead && !faults.podCompass;
    if (!podHasGyro) return;
    if (int32_t(now - nextPodGyro) > 500) nextPodGyro = now;
    updateField(now);
    while (int32_t(now - nextPodGyro) >= 0) {
      uint32_t at = nextPodGyro;
      nextPodGyro += podGyroMs;
      if (!awake(at, PodWake::sensors) || podDead) continue;
      float shake = .33f + .67f * constrain(throttle, 0.f, 1.f), an = .03f + real.vibration * shake,
            gn = .001f + real.gyroVibration * shake;
      float force_[3], rate_[3];
      const float turned[3] = {rate.x + (faults.podGyroDrift ? podDriftRate : 0), rate.y, rate.z};
      for (int i = 0; i < 3; i++) {
        force_[i] = force[i] + podNoise.normal() * an;
        rate_[i] = turned[i] + podGyroBias[i] + podNoise.normal() * gn;
        if (faults.podGyroFrozen && haveHeldPodGyro) force_[i] = heldPodForce[i], rate_[i] = heldPodGyro[i];
        heldPodForce[i] = force_[i], heldPodGyro[i] = rate_[i];
      }
      haveHeldPodGyro = true;
      // Its own airspeed, as it has it: indicated, taken to true with its own pressure and outside air.
      float tas = NAN;
      if ((latest.sensors & PodLink::Airspeed) && !airspeedDoubted) {
        float ias = latest.airspeedCentiKt * .01f;
        tas = outsideAir(ias, latest.pressurePa * .01f, latest.sensors & PodLink::AirTemp ? latest.airTempCentiC * .01f : NAN).tasKt * .514444f;
      }
      if (gyro) podFilter.update(rate_, force_, tas, podGyroMs * .001f);
      else podFilter.reset();
      if (++podFramesDue < 1000 / PodLink::attitudeHz / podGyroMs) continue;
      podFramesDue = 0;
      if (!linked || !joined) continue;
      Rotation t = Rotation::aroundZ(faults.podCompassTurned ? -compassTurnDeg * deg : 0);
      Rotation b = rotateVector(attitude.inverse() * t, fieldWorld[0], fieldWorld[1], fieldWorld[2]);
      const float field[3] = {b.x + podNoise.normal() * .1f, b.y + podNoise.normal() * .1f, b.z + podNoise.normal() * .1f};
      PodLink::AttitudeFrame f = podAttitudeFrame(podFilter, gyro, rate_, force_, compass ? field : nullptr,
                                                  ++podGyroSequence, latest.boot, podMs(at));
      publishPodAttitude(pod, replies, f, at + 3);
    }
    if (gyro) latest.sensors |= PodLink::Attitude;
    if (compass) latest.sensors |= PodLink::Compass;
  }

  uint32_t podMs(uint32_t now) const { return now + podOffset; }
  uint32_t holeGap() { return 20000 + uint32_t(noise.uniform() * 50000); }

  void sampleAir(const FlightModel& f, uint32_t now) {
    uint32_t t = podMs(now);
    // Static: the BMP585, its port on the pod's side.
    float pa = f.pressure() + noise.normal() * 2.f;
    if (real.staticShare || real.staticPerAlpha) {
      float q = .5f * f.density() * sq(f.trueAirspeed());
      pa -= q * (real.staticShare + real.staticPerAlpha * alpha);
    }
    if (faults.podStatic) {
      if (!isfinite(heldPressure)) heldPressure = pa, heldLinePa = f.pressure();
      pa = heldPressure + noise.normal() * 2.f;
    } else {
      heldPressure = heldLinePa = NAN;
    }
    podDriftPa = faults.podStaticDrift ? fminf(podDriftTo, podDriftPa + podDriftPerSecond * .1f) : 0;
    pa -= faults.podDriftPa + podDriftPa;
    // The sensor bus stuck, nothing on it answers: the pod clears the bus and starts it again after a second,
    // then every 5 s, and counts each try (pod.ino, watchBus).
    const bool bus = faults.podBus;
    if (!bus)
      busTriedAt = 0;
    else if (!busTriedAt)
      busTriedAt = now + 1000;
    else if (int32_t(now - busTriedAt) >= 0) {
      busTriedAt = now + 5000;
      if (latest.health.busRecoveries < 255) latest.health.busRecoveries++;
    }
    // A static sensor that does not answer: the pod marks its pressure gone and keeps the last (pod.ino, loop).
    if (faults.podStaticSilent || bus) {
      latest.sensors &= ~PodLink::Pressure;
    } else {
      if (awake(now, PodWake::pressure)) latest.sensors |= PodLink::Pressure;
      latest.pressurePa = uint32_t(lroundf(pa));
      // The BMP585's own temperature: inside the pod beside its ESP32, warmed by both and by the air the box
      // slows. Ours, a guess: 4 C over the air outside it. It stands in when the SHT41 has none (AirTempFeed).
      float boxTas = f.trueAirspeed();
      latest.temperatureCentiC = int16_t(lroundf((f.temperature() - 273.15f + 4 + boxTas * boxTas / (2 * 1005.f)) * 100));
      latest.pressureMs = t;
    }
    // The SHT41 out in the air, once a second as on the pod: the still air warmed by the air it slows
    // (the airRecovery the panel takes off again, Ahrs.h), and a humidity the model does not keep.
    if (int32_t(now - nextAirTemp) >= 0) {
      nextAirTemp = now + 1000;
      float tas = f.trueAirspeed();
      float probe =
          f.temperature() - 273.15f + airRecovery * tas * tas / (2 * 1005.f) + airNoise.normal() * .05f;
      float humidity = constrain(55 + airNoise.normal() * .5f, 0.f, 100.f);
      if (faults.oatWarm) probe += oatWarmC;
      if (!faults.oatSilent && !bus) {
        latest.sensors |= PodLink::AirTemp;
        latest.airTempCentiC = int16_t(lroundf(probe * 100));
        latest.humidityCentiPct = uint16_t(lroundf(humidity * 100));
        latest.airTempMs = t;
      }
    }
    // One that has not answered for 3 s is marked gone (pod.ino, loop).
    if (t - latest.airTempMs >= airTempLifetimeMs) latest.sensors &= ~PodLink::AirTemp;
    // Pitot: dynamic pressure through the pod's own filter. The first sensor's steps and noise are still the
    // Matek's that MK1 carried, as measured on the bench, and the link's diagnostics its bytes: the MS5525DSO's
    // own are to be measured once it is wired.
    // The pitot faces along the nose: it feels the airflow's part along it, the whole of it in a dive as
    // in level flight (a few degrees of attack take only a fraction of a percent off).
    float pitch = f.pitch * f.rad, along = f.airAlong() * cosf(pitch) + f.airUp() * sinf(pitch);
    float q = .5f * f.density() * sq(fmaxf(0, along));
    if (faults.pitot) {
      icedPa = isfinite(icedPa) ? icedPa * expf(-.1f / 6) : q;
      q = icedPa;
    } else {
      icedPa = NAN;
    }
    // A leak lets a share of the pressure out. A tube blocked with its drain keeps the whole pressure it had,
    // and the sensor reads that against the static pressure of wherever the aircraft goes next.
    if (faults.pitotLeak) q *= 1 - pitotLeakShare;
    if (faults.pitotBlocked) {
      if (!isfinite(trappedPa)) trappedPa = f.pressure() + q;
      q = trappedPa - f.pressure();
    } else {
      trappedPa = NAN;
    }
    // The static line blocked: both sensors' low ports keep the pressure it had, as the BMP585 does, and read
    // the pitot against that.
    if (isfinite(heldLinePa)) q += f.pressure() - heldLinePa;
    const float line = q;  // What is across both sensors.
    if (faults.pitotZero) q += pitotZeroPa;
    // The pod's sensor reads in steps of 6 counts (6.3 Pa), 3.6 counts RMS in still air: every reading the
    // blackbox kept on the bench was 8070, 8076, 8082 or 8088 (2026-12-06).
    float counts = constrain(pitotZero - q / pitotPaPerCount + noise.normal() * 3.6f, 0.f, 16383.f);
    uint16_t c = uint16_t(lroundf(counts / pitotStep) * pitotStep);
    if (faults.pitotStuck && heldCounts)
      c = heldCounts;
    else
      heldCounts = c;
    uint16_t tc = uint16_t(constrain((f.temperature() - 273.15f + 50) * 2047 / 200, 0.f, 2047.f));
    // A first sensor that does not answer, or a stuck bus, gives no bytes at all.
    const bool firstAnswers = !bus && !faults.pitotSilent;
    latest.diag.airCount = firstAnswers ? 4 : 0;
    latest.diag.airBytes[0] = uint8_t(c >> 8 & 63);
    latest.diag.airBytes[1] = uint8_t(c);
    latest.diag.airBytes[2] = uint8_t(tc >> 3);
    latest.diag.airBytes[3] = uint8_t(tc << 5);
    float measured = (pitotZero - PodLink::pitotCounts(latest.diag)) * pitotPaPerCount;
    // The second sensor, on the same two lines: a third of a pascal of noise, and nothing past 1,500 Pa.
    float second = NAN;
    if (!bus && !faults.secondSilent)
      second = constrain(line * (faults.secondLow ? 1 - secondLowShare : 1) + pairNoise.normal() * .3f, -1500.f, 1500.f);
    // The one pressure the pod answers with (AirspeedPair, PodAir.h), and each sensor's own beside it.
    float first = firstAnswers && c >= 1638 && c <= 14746 ? measured : NAN;
    measured = pair.update(t, first, second);
    // Past the top of its range (the counts run down as the pressure rises): it says so, and how much that is.
    bool over = firstAnswers && c < 1638;
    latest.board.flags = over ? PodLink::FirstOverRange : 0;
    latest.board.firstPa = over ? (pitotZero - 1638) * pitotPaPerCount : first;
    latest.board.secondPa = second;
    latest.board.zeroPa = pair.zero;
    latest.board.airState = uint8_t(pair.state);
    bool usable = isfinite(measured);
    pitotTape.update(t, bus, usable, measured);
    if (pitotTape.current(t)) {
      latest.sensors |= PodLink::Airspeed;
      latest.airspeedCentiKt = uint16_t(lroundf(pitotTape.knots * 100));
      latest.airspeedMs = pitotTape.goodAt;
    } else {
      latest.sensors &= ~PodLink::Airspeed;
      latest.airspeedCentiKt = 0;
    }
    latest.differentialPa = usable ? measured : NAN;
    latest.pitotReadMs = t;
    ++latest.sequence;
  }
  // The laser looks straight down out of the aircraft's floor. Where its beam meets the ground,
  // and whether enough comes back.
  void shoot(const SimGround& ground, uint32_t now) {
    uint32_t t = podMs(now);
    Rotation beam = rotateVector(attitude, 0, 0, -1);
    float over = altitude - ground.height;
    float closing = -beam.z - ground.slopeEast * beam.x - ground.slopeNorth * beam.y;
    float slant = isfinite(over) && over > 0 && closing > .05f ? over / closing : INFINITY;
    float chance = slant <= laserSure ? .99f : slant >= laserLast ? 0 : .99f * (laserLast - slant) / (laserLast - laserSure);
    // Water is near a mirror: the beam comes back from within 2 degrees of straight down, fading to 3 in a
    // hundred past 5 degrees. Ours: the laser's makers give none, and say only that water scatters little.
    if (ground.water) chance *= constrain(1 - (acosf(fminf(1, -beam.z)) / deg - 2) / 3, .03f, 1.f);
    bool ok = noise.uniform() < chance;
    float metres = slant + noise.normal() * .08f;
    // Nothing comes back; or every shot comes back from the fouled window, whatever is below.
    if (faults.laserNoEcho) ok = false;
    if (faults.laserFalse) ok = true, metres = laserFalseM;
    uint16_t dm = ok ? uint16_t(constrain(lroundf(metres * 10), 1L, 65534L)) : 0;
    // Repeating itself: the last range it measured, as a new shot.
    if (faults.laserStuck && heldRangeDm)
      dm = heldRangeDm, ok = true;
    else if (ok)
      heldRangeDm = dm;
    latest.diag.laser = ok ? PodLink::Measured : PodLink::NoReturn;
    latest.diag.laserCount = 8;
    latest.rangeDm = dm;
    latest.sensors = (latest.sensors & ~PodLink::Range) | (ok ? PodLink::Range : 0);
    ++latest.shotSequence;
    latest.uartMs = t;
    latest.periodMs = laserPeriod;
    latest.probeMs = 38;
    ++latest.sequence;
    lastShotAt = now;
  }
  // pod.ino's snapshotFor: the latest values, with anything gone stale since cleared.
  PodLink::Reply snapshot(const PodLink::Request& request, uint32_t rxMs, uint32_t txMs) const {
    PodLink::Reply reply = latest;
    reply.request = request;
    reply.podRxMs = rxMs;
    reply.podTxMs = txMs;
    uint32_t now = txMs;
    if (now - reply.pressureMs >= 1000) reply.sensors &= ~PodLink::Pressure;
    if (now - reply.airTempMs >= airTempLifetimeMs) reply.sensors &= ~PodLink::AirTemp;
    if (now - reply.pitotReadMs > PitotIndication::lifetime) {
      reply.diag.airCount = 0;
      reply.differentialPa = NAN;
    }
    if (now - reply.airspeedMs >= PitotIndication::lifetime) {
      reply.sensors &= ~PodLink::Airspeed;
      reply.airspeedCentiKt = 0;
    }
    if (now - reply.uartMs > PodLink::rangeLifetime(reply.periodMs)) {
      reply.sensors &= ~PodLink::Range;
      reply.rangeDm = 0;
      if (reply.diag.laser != PodLink::InvalidFrame) {
        reply.diag.laser = PodLink::Silent;
        reply.diag.laserCount = 0;
      }
    }
    return reply;
  }
  // The pod restarts, as after a brownout: a new boot, its clock and its counters from nothing, its pitot's
  // zero kept (it is saved), and its parts awake in their order (PodWake). The cabin's radio finds it gone and
  // joins it again.
  void restartPod(uint32_t now, bool powerOn = false) {
    restartingPod = true;
    wakeAt = now ? now : 1;
    uint32_t boot = latest.boot + 1 + noise.state % 4096;
    latest = PodLink::Reply{};
    latest.version = PodLink::version;
    latest.boot = boot;
    latest.zeroCounts = pitotZero;
    latest.zeroState = PodLink::ZeroSaved;
    latest.health.resetReason = powerOn ? 1 + 1 : 9 + 1;  // Power on, or a brownout (PodLink::resetName).
    latest.health.restarts = powerOn ? 0 : 1;
    podOffset = uint32_t(0) - now;  // Its clock starts again.
    pitotTape.reset();
    icedPa = heldPressure = trappedPa = heldLinePa = NAN;
    heldCounts = heldRangeDm = 0;
    pair.reset();
    podFilter.reset();
    podGyroSequence = 0;
    cellGuard = CellGuard{};
    nextPodSample = nextShot = nextAirTemp = now;
    lastShotAt = now;
    joined = false;
  }
  void stepPod(const FlightModel& f, const SimGround& ground, uint32_t now) {
    // The cell: running down, or full. Under what the computer runs on, the pod is off, and starts as from
    // power on when the cell is back. The laser's switch follows the voltage the pod reads, and is off when
    // the monitor does not answer.
    if (faults.cell && cellAt) cellV = fmaxf(3.0f, cellV - cellDrainPerSecond * (now - cellAt) * .001f);
    if (!faults.cell) cellV = cellFullV;
    cellAt = now ? now : 1;
    bool wasDead = podDead;
    podDead = !CellGuard::runs(cellV);
    if (wasDead && !podDead) restartPod(now, true);
    bool cellRead = !faults.podBus && !faults.cellMonitor;  // The power monitor is on the sensors' bus.
    bool laserPower = !podDead && cellGuard.update(cellRead ? cellV : NAN, false);
    bool laserOn = laserPower && !faults.laser;
    // What the pod says of itself (PodLink::Board): an MK1-B, its cell as read, its laser's switch.
    latest.board.hardware = PodLink::Mk1B;
    latest.board.power = uint8_t((laserPower ? PodLink::LaserPowered : 0) | (cellRead ? PodLink::CellRead : 0) |
                                 (cellGuard.low ? PodLink::CellLow : 0));  // Kept through a reading missed.
    latest.board.cellMv = cellRead ? uint16_t(lroundf(cellV * 1000)) : 0;
    latest.board.cellMa = cellRead ? int16_t(laserPower ? 310 : 120) : 0;  // The computer and radio; the laser on top.
    if (faults.podRestart && !restartingPod) restartPod(now);
    if (!faults.podRestart) restartingPod = false;
    if (int32_t(now - nextPodSample) > 2000) nextPodSample = nextShot = nextExchange = now;
    // The pod's sampler and laser run up to each exchange before it is answered, so a reply
    // never carries a sample from after it was sent.
    auto sampleUntil = [&](uint32_t until) {
      while (int32_t(until - nextPodSample) >= 0) {
        if (!podDead && awake(nextPodSample, PodWake::sensors)) sampleAir(f, nextPodSample);
        nextPodSample += 100;
      }
      while (int32_t(until - nextShot) >= 0) {
        if (laserOn && awake(nextShot, PodWake::sensors)) shoot(ground, nextShot);
        nextShot += laserPeriod;
      }
    };
    // A laser that has gone quiet for 1.7 s: the pod reports it silent and starts it again.
    if (!laserOn && now - lastShotAt >= 1700) {
      latest.sensors &= ~PodLink::Range;
      latest.rangeDm = 0;
      latest.diag.laser = PodLink::Silent;
      latest.diag.laserCount = 0;
      ++latest.sequence;
      lastShotAt = now;
    }
    // Holes: a weak link drops every reply for up to a second now and then (measured outdoors).
    if (faults.holes && int32_t(now - nextHole) >= 0) {
      holeUntil = now + 250 + uint32_t(noise.uniform() * 900);
      nextHole = holeUntil + holeGap();
    }
    bool hole = int32_t(holeUntil - now) > 0;
    stepPodGyro(now, !faults.link && !podDead && !hole);
    while (int32_t(now - nextExchange) >= 0) {
      uint32_t at = nextExchange;
      nextExchange += exchangeMs;
      sampleUntil(at - 9);
      if (faults.link || podDead || hole || !awake(at, PodWake::link)) continue;
      if (!joined) {
        // A new association: PodRadio.cpp starts each one with a fresh link.
        joined = true;
        replies = PodReplies{};
        pod.connected = true;
        pod.associatedAt = at;
        ++pod.attempts;
        continue;
      }
      uint32_t sent = at - 9, rx = podMs(sent + 3), tx = rx + 1;
      PodLink::Request request{PodLink::magic, noise.state, pod.zero.outgoing(sent), 0, {}};
      PodLink::Reply reply = snapshot(request, rx, tx);
      notePodAnswer(pod, at);
      bool advanced = false;
      bool newSession = replies.observe(reply, sent, at, advanced);
      publishPodReply(pod, replies.clock, reply, newSession, advanced, at);
      if (!pod.firstReplyAt) pod.firstReplyAt = at;
      if (restartingPod) restartingPod = faults.podRestart = false;  // It is back.
    }
    sampleUntil(now);
    // Silent for 6 s: the link is left, as PodRadio.cpp leaves it, and joined again when replies can come.
    // Counted from the association too: from the last answer alone, a link joined again after an outage of
    // over 6 s was left in the same step, and the pod never came back.
    uint32_t heard = pod.lastAnswerAt && int32_t(pod.lastAnswerAt - pod.associatedAt) > 0 ? pod.lastAnswerAt
                                                                                          : pod.associatedAt;
    if (pod.connected && pod.lastAnswerAt && now - heard >= 6000) {
      pod.connected = false;
      pod.receivedAt = 0;
      joined = false;
    }
  }
};
