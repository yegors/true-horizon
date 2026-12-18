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
  bool hasFix() const { return fresh() && valid; }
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
