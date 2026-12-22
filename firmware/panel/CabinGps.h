#pragma once
#include <Arduino.h>

// One satellite the receiver sees, from UBX-NAV-SAT. `dual` marks one whose second-band signal
// (GPS L5, Galileo E5a, BeiDou B2a) is in the solution as well as its L1-band one.
struct GpsSatellite {
  uint8_t gnss, sv, cno;  // u-blox gnssId, satellite number, signal strength in dBHz.
  int8_t elevation;       // Degrees; out of range when unknown.
  int16_t azimuth;        // Degrees true.
  bool used, dual;
};

// One receiver epoch as the blackbox keeps it (BlackboxFeed.h): each NAV-PVT once, with the receiver's
// own time of it and the moment the panel read it. The panel reads the link once a frame, so two epochs
// can come in one frame: kept here, neither is lost.
struct GpsEpoch {
  uint64_t receivedUs;  // When the panel read it, on the blackbox's clock (micros64).
  uint32_t timeOfWeek;  // The receiver's GPS time of week (iTOW), ms: the moment the fix is for.
  uint16_t year;
  uint8_t month, day, hour, minute, second;
  bool timeKnown;                      // Date and time valid.
  uint8_t fixType, flags, satellites;  // As the receiver gives them: fixType 0-5, its flags byte.
  bool valid;                          // A fix the panel uses (CabinGps::valid).
  int32_t latitude, longitude;         // Degrees * 1e7.
  float altitudeM, speedMs, track, horizontalM, verticalM;
  float pdop, speedAccuracyMs, courseAccuracy, climbMs;  // As the receiver gives them; the climb up.
};

// A position that does not move as its own velocity says (SNS-173). Each fix is set against the last: where
// the receiver's own velocity would have carried the aircraft between the two, and where it says it is.
//   A jump: the two are more than 100 m apart, and twice the receiver's own accuracy figure more. An aircraft
//   at 200 kt covers 20 m between fixes, so no manoeuvre makes one.
//   Not moving: the same position to the last digit eight fixes running (1.6 s) while the velocity is 10 kt or
//   more. The digit is a centimetre; at 10 kt a fix is a metre from the last.
// Either is a receiver whose position is not a measurement, with nothing in its flags to say so, and the fix
// is not used (CabinGps::hasFix): the display dead reckons and says GPS LOST, as with no fix at all. Used
// again once the fixes have agreed with their velocity for 5 s: the position may then be a new place, as after
// a receiver's own recovery, and it is taken. A position led away smoothly, its velocity with it, is not
// found by this: nothing in one receiver's reports shows it (sensors.md).
// Found by Flights flt-gps-jump and flt-gps-frozen: the map and the height over the terrain followed a
// position 2 NM out, and one that stood still for two minutes, with nothing said.
struct GpsPositionCheck {
  static constexpr float jumpM = 100, movingMs = 5.14444f;
  static constexpr unsigned frozenFixes = 8;
  static constexpr uint32_t trustMs = 5000, pairMs = 1000, weekMs = 604800000;
  bool doubted = false;  // The fixes are not to be used.
  bool jumped = false;   // What made them so: a jump, or (false) a position that does not move.
  bool have = false;     // A fix to set the next against.
  int32_t latitude = 0, longitude = 0;  // The last fix, degrees * 1e7.
  uint32_t epoch = 0;                   // Its GPS time of week, ms.
  float north = 0, east = 0;            // Its velocity, m/s.
  float accuracy = 0;                   // Its accuracy figure, m.
  unsigned repeats = 0;                 // Fixes running at the same position while moving.
  uint32_t agreedMs = 0;                // How long the fixes have agreed with their velocity, while doubted.
  uint8_t skip = 0;                     // Fixes to take without comparing (moved()).

  // No fix: the next has nothing to be set against. A doubt stays until fixes have agreed for their time.
  void lost() {
    have = false;
    repeats = 0;
    agreedMs = 0;
  }
  // The receiver itself was moved, as only the simulator moves one: nothing is known of it, and the fix or
  // two still on their way from the old place are not compared.
  void moved() {
    *this = GpsPositionCheck{};
    skip = 2;
  }
  // A valid fix: its position (degrees * 1e7), velocity (knots, track in degrees), time of week and the
  // receiver's horizontal accuracy figure, metres.
  void step(int32_t latE7, int32_t lonE7, float knots, float track, uint32_t timeOfWeek, float accuracyM) {
    float speed = knots * .514444f, t = track * .017453293f;
    float n = speed * cosf(t), e = speed * sinf(t);
    uint32_t gap = (timeOfWeek + weekMs - epoch) % weekMs;
    bool paired = have && !skip && gap > 0 && gap <= pairMs;
    if (skip) skip--;
    if (paired) {
      float dt = gap * .001f;
      int64_t turned = int64_t(lonE7) - longitude;  // Across 180 degrees it is the short way round.
      if (turned > 1800000000) turned -= 3600000000ll;
      if (turned < -1800000000) turned += 3600000000ll;
      float movedNorth = (latE7 - latitude) * 1e-7f * 111320.f;
      float movedEast = turned * 1e-7f * 111320.f * cosf(latE7 * 1e-7f * .017453293f);
      float offNorth = movedNorth - (n + north) * .5f * dt, offEast = movedEast - (e + east) * .5f * dt;
      // By the worse of the two fixes: the first after a fix is found again is the rough one.
      bool jump = hypotf(offNorth, offEast) > jumpM + 2 * fmaxf(accuracy, isfinite(accuracyM) ? accuracyM : 0);
      bool same = latE7 == latitude && lonE7 == longitude && speed >= movingMs;
      repeats = same ? repeats + 1 : 0;
      if (jump || repeats >= frozenFixes) {
        doubted = true;
        jumped = jump;
        agreedMs = 0;
      } else if (same) {
        agreedMs = 0;  // Not yet doubted for it, and not agreeing either.
      } else if (doubted) {
        agreedMs += gap;
        if (agreedMs >= trustMs) doubted = false;
      }
    } else {
      repeats = 0;
      agreedMs = 0;
    }
    have = true;
    latitude = latE7;
    longitude = lonE7;
    epoch = timeOfWeek;
    north = n;
    east = e;
    accuracy = isfinite(accuracyM) ? accuracyM : 0;
  }
};

// SparkFun NEO-F10N (or any u-blox M10/F10), UBX-NAV-PVT. Position, speed and track share one
// receiver epoch. The panel finds the receiver's baud rate and moves it to 115200.
struct CabinGps {
  uint32_t bytes = 0, packets = 0, lastByte = 0, updated = 0, epoch = 0;
  uint32_t baud = 0, frames = 0, sentences = 0, acks = 0, naks = 0;  // Link: checked UBX frames, NMEA lines.
  // The link from both ends. Here: UBX frames that failed their checksum, bytes lost on the way. The
  // receiver's, in UBX-MON-COMMS asked for once a second: its output buffer for this port at its fullest
  // since its last report
  // (%), the bytes it has sent on it, and the reports that said output was dropped for want of room.
  uint32_t badSums = 0, txBytes = 0, txDropped = 0, commsAt = 0;
  uint8_t txPeak = 0;
  uint8_t fixType = 0, satellites = 0;
  uint8_t fixFlags = 0;  // NAV-PVT's flags byte: gnssFixOK, diffSoln, ...
  bool valid = false;
  GpsPositionCheck position;  // Each fix against the last and its velocity: a doubted one is not a fix.
  double latitude = 0, longitude = 0;
  float knots = 0, track = 0, courseAccuracy = 0;
  float altitudeFt = 0, verticalAccuracyFt = 0, horizontalAccuracyM = 0;  // Above mean sea level.
  float climbFpm = 0, speedAccuracyKt = 0, pdop = 0;
  bool corrected = false;      // SBAS (WAAS) corrections are in the solution.
  bool authenticated = false;  // Galileo OSNMA confirms the solution.
  // The pilot's setting: use only the GPS satellites WAAS gives integrity for. The receiver is told
  // only in the air, with a fix held (ReceiverPlan, UbxPvt.h); `integrityOn` is what it was last told.
  bool wantIntegrity = true, integrityOn = false;
  // What the panel tells the link each loop (panel.ino), for ReceiverPlan: driving (a car's dynamic
  // model), in the air, and the last known position to aid a receiver that has lost its own.
  bool driving = false, airborne = false;
  bool aidKnown = false;
  double aidLatitude = 0, aidLongitude = 0;
  uint32_t aidedAt = 0;  // When the receiver was given that position; 0 never.
  char software[31]{};
  uint16_t year = 0;
  uint8_t month = 0, day = 0, hour = 0, minute = 0, second = 0;  // UTC from the receiver.
  bool timeValid = false, dateValid = false;

  // The sky, about once a second: every satellite in view, from UBX-NAV-SAT and UBX-NAV-SIG.
  static constexpr unsigned skyCapacity = 48;
  GpsSatellite sky[skyCapacity]{};
  uint8_t skyCount = 0;
  uint32_t skyAt = 0;
  uint16_t dualKeys[skyCapacity]{};  // gnssId << 8 | sv of each satellite used on both bands.
  uint8_t dualCount = 0;
  uint32_t signalsAt = 0;
  // Signal security, from UBX-SEC-SIG: 0 unknown, 1 clear, 2 indicated, 3 critical (jamming,
  // no fix) or affirmed (spoofing).
  uint8_t jamming = 0, spoofing = 0;
  int8_t monitorSet = 0;  // The monitor's settings as asked for: 1 they are, -1 they are not, 0 not said.
  bool monitorSent = false;  // They were sent in this session.
  uint32_t securityAt = 0;

  // The last epochs, oldest first from epochs[kept % epochCapacity]: the newest is
  // epochs[(kept - 1) % epochCapacity].
  static constexpr unsigned epochCapacity = 8;
  GpsEpoch epochs[epochCapacity]{};
  uint32_t kept = 0;
  // The fields as they stand, as an epoch received at `us`.
  void keepEpoch(uint64_t us) {
    GpsEpoch& e = epochs[kept++ % epochCapacity];
    e.receivedUs = us;
    e.timeOfWeek = epoch;
    e.year = year, e.month = month, e.day = day, e.hour = hour, e.minute = minute, e.second = second;
    e.timeKnown = timeValid && dateValid;
    e.fixType = fixType, e.flags = fixFlags, e.satellites = satellites;
    e.valid = valid;
    e.latitude = int32_t(lround(latitude * 1e7));
    e.longitude = int32_t(lround(longitude * 1e7));
    e.altitudeM = altitudeFt * .3048f;
    e.speedMs = knots * .514444f;
    e.track = track;
    e.horizontalM = horizontalAccuracyM;
    e.verticalM = verticalAccuracyFt * .3048f;
    e.pdop = pdop;
    e.speedAccuracyMs = speedAccuracyKt * .514444f;
    e.courseAccuracy = courseAccuracy;
    e.climbMs = climbFpm * .00508f;
  }

  bool hasTime() const { return fresh() && timeValid; }
  bool hasDate() const { return fresh() && dateValid; }
  bool fresh() const { return packets && millis() - updated < 2500; }
  bool hasFix() const { return fresh() && valid && !position.doubted; }
  bool hasTrack() const { return hasFix() && knots >= 2 && courseAccuracy < 30; }
  // A 3D fix good enough to compare with the altimeter.
  bool hasAltitude() const { return hasFix() && fixType == 3 && verticalAccuracyFt < 150; }
  bool hasSky() const { return skyAt && millis() - skyAt < 3500; }
  bool securityKnown() const { return securityAt && millis() - securityAt < 3500; }
  bool jammed() const { return securityKnown() && jamming >= 2; }
  bool spoofed() const { return securityKnown() && spoofing >= 2; }
  unsigned inView() const {
    unsigned n = 0;
    for (unsigned i = 0; i < skyCount; i++) n += sky[i].cno > 0;
    return n;
  }
  unsigned dualUsed() const {
    unsigned n = 0;
    for (unsigned i = 0; i < skyCount; i++) n += sky[i].used && sky[i].dual;
    return n;
  }
  const char* status() const {
    if (hasFix()) return fixType == 2 ? "2D FIX" : "3D FIX";
    if (fresh()) return "NO FIX";
    return bytes && millis() - lastByte < 2500 ? "NO PVT" : "NO FEED";
  }
};

// The link over a minute, for the blackbox (BlackboxFeed.h): a line when anything was lost on it, from either
// end, or the receiver's output buffer came near full. Quiet when all is well.
struct GpsLinkWatch {
  static constexpr uint32_t minuteMs = 60000;
  static constexpr uint8_t nearFullPct = 80;
  uint32_t since = 0, packets = 0, badSums = 0, txBytes = 0, txDropped = 0, commsAt = 0, reports = 0;
  uint8_t peak = 0;
  void restart(const CabinGps& gps, uint32_t now) {
    since = now ? now : 1;
    packets = gps.packets, badSums = gps.badSums, txBytes = gps.txBytes, txDropped = gps.txDropped;
    commsAt = gps.commsAt, peak = 0, reports = 0;
  }
  // Once a frame. True, with the line written to `line`, at the end of a minute that has one.
  bool step(const CabinGps& gps, uint32_t now, char* line, size_t size) {
    if (!since) {
      restart(gps, now);
      return false;
    }
    if (gps.commsAt != commsAt) {
      if (!commsAt) txBytes = gps.txBytes;  // The receiver's first report: its count starts here.
      commsAt = gps.commsAt;
      reports++;
      if (gps.txPeak > peak) peak = gps.txPeak;
    }
    if (now - since < minuteMs) return false;
    uint32_t epochs = gps.packets - packets, bad = gps.badSums - badSums, dropped = gps.txDropped - txDropped;
    bool due = bad || dropped || peak >= nearFullPct;
    if (due)
      snprintf(line, size,
               "GPS link in the last minute: %lu position epochs, %lu frames failed their checksum here; the "
               "receiver "
               "sent %lu bytes a second, its output buffer at most %u %% full, output dropped in %lu of %lu "
               "reports",
               (unsigned long)epochs, (unsigned long)bad,
               (unsigned long)((gps.txBytes - txBytes) * 1000ull / (now - since)), unsigned(peak),
               (unsigned long)dropped, (unsigned long)reports);
    restart(gps, now);
    return due;
  }
};

void beginCabinGps();
void pollCabinGps(CabinGps& gps);
