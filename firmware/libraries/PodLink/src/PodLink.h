#pragma once
#include <stdint.h>

#if defined(ARDUINO) && __has_include("PodLinkSecret.h")
#include "PodLinkSecret.h"
#else
#ifdef ARDUINO  // Only the boards use the key; desktop checks and the web build need not warn.
#warning "PodLinkSecret.h is missing: using the public bench Wi-Fi key. See docs/guides/getting-started.md."
#endif
namespace PodLink {
constexpr char networkKey[] = "TH-Bench-Pod-v1";
}
#endif

namespace PodLink {
constexpr char prefix[] = "TH-Pod-";
constexpr uint8_t channel = 6;
constexpr uint16_t port = 42085;

// One protocol version. Flash the pod and the cabin together; a pod running any
// other version is reported as incompatible (or does not answer at all).
constexpr uint8_t version = 8;
constexpr uint32_t magic = 0x35434e47;  // "PANEL"

// AirTemp: the SHT41 out in the air, temperature and relative humidity (version 6).
// Attitude and Compass: a gyro and a magnetometer in the pod (version 8), whose readings are in AttitudeFrame.
enum Sensor : uint8_t { Pressure = 1, Range = 2, Airspeed = 4, AirTemp = 8, Attitude = 16, Compass = 32 };
constexpr uint8_t allSensors = Pressure | Range | Airspeed | AirTemp | Attitude | Compass;
enum LaserResult : uint8_t { Silent, Measured, NoReturn, InvalidFrame };
enum AngleResult : uint8_t { NotQueried, NoAngleReply, AngleFailed, AngleValid };
enum ZeroState : uint8_t { ZeroIdle, ZeroCollecting, ZeroSaved, ZeroUnstable, ZeroTimeout, ZeroStorage };

// Both ESP32 targets are little-endian, 32-bit, with natural alignment.
struct Request {
  uint32_t magic;
  uint32_t challenge;
  uint8_t zeroId;  // Non-zero while the cabin asks for a still-air pitot zero.
  uint8_t flags;   // RequestBit.
  uint8_t reserved[2];
};
// What the panel tells the pod. Only ever to use less: the pod's attitude takes nothing from the panel or from GPS.
enum RequestBit : uint8_t {
  AirspeedDoubted = 1,  // GPS or the cabin's pressure says the pod's airspeed is wrong (IAS DISAGREE, ALT DISAGREE):
                        // the pod's attitude filter does without one.
};
static_assert(sizeof(Request) == 12, "Unexpected request size");

struct Diagnostics {
  LaserResult laser;
  uint8_t laserCount, laserBytes[8];
  uint8_t bmpAddress, airCount;
  uint8_t bmpBytes[6], airBytes[4];
  uint8_t bootSeen, bootStatus, bootError;
  AngleResult angleState;
  uint8_t angleStatus, angleHigh, angleLow;
};
static_assert(sizeof(Diagnostics) == 29, "Unexpected diagnostics size");

// The pod's own state, in what were the reply's last three bytes of padding: a pod or a cabin from before
// them (12 December 2026) sends or reads zeros there, and the link is the same version. The pod keeps no
// log of its own, so this is how the cabin's blackbox comes to say why a pod started and what it had to do
// to keep its sensors. During testing a pod that had been left on answered for 275 s with no sensor in its
// replies: its sampling loop had stopped (its sequence moved on only with the laser's restarts, once in
// 3.2 s) while its radio task went on answering, and unplugging it was the cure.
enum LoopStep : uint8_t { StepNone, StepCommands, StepBarometer, StepPitot, StepOutsideAir, StepPublish, StepReport, StepWait };
struct Health {
  uint8_t resetReason;    // esp_reset_reason() of this start, plus 1; 0 from a pod that sends none.
  uint8_t restarts;       // Low four bits: starts since power came on that no one asked for (a watchdog, a
                          // panic, a brownout), to 15. High four: the LoopStep the loop was at when the last came.
  uint8_t busRecoveries;  // Times the I2C bus was cleared and started again since this start, to 255.
  bool sent() const { return resetReason != 0; }
  uint8_t unasked() const { return restarts & 15; }
  LoopStep lastStep() const { return LoopStep(restarts >> 4); }
};
static_assert(sizeof(Health) == 3, "Unexpected health size");
// A start by the chip itself, which no one asked for: esp_reset_reason()'s panic (4), interrupt watchdog (5),
// task watchdog (6), other watchdog (7), brownout (9), power glitch (14) and CPU lock-up (15).
inline bool unaskedReset(int reason) {
  return reason == 4 || reason == 5 || reason == 6 || reason == 7 || reason == 9 || reason == 14 || reason == 15;
}
inline const char* resetName(int reason) {
  static const char* const names[] = {"unknown",  "power on",   "reset pin", "restart", "panic",     "interrupt watchdog",
                                      "task watchdog", "watchdog", "deep sleep", "brownout", "SDIO",    "USB",
                                      "JTAG",     "efuse",      "power glitch", "CPU lock-up"};
  return reason >= 0 && reason < 16 ? names[reason] : "unknown";
}
inline const char* stepName(LoopStep step) {
  static const char* const names[] = {"none", "commands", "barometer", "pitot", "outside air", "publish", "report", "wait"};
  return step < 8 ? names[step] : "none";
}

// What an MK1-B pod has that MK1 had not (version 7): a cell with a power monitor in its lead, a switch
// between the cell and the laser, and two airspeed sensors on the one pitot line (PodAir.h). The reply's
// airspeed is the one the pod answers with; this says which of the two it is and what each reads, so the
// panel can say why there is none, and the cell's voltage, so it can say the pod is about to stop before it
// does. With version 6 a cell running down showed only as the laser going out and then POD LOST.
// An MK1 pod sends this block as zeros: `hardware` Mk1, nothing else in it read.
enum Hardware : uint8_t { Mk1 = 0, Mk1B = 1 };
enum PowerBit : uint8_t {
  OnUsb = 1,         // Powered from USB: the laser is never switched on.
  LaserPowered = 2,  // The laser's switch is on.
  CellRead = 4,      // The power monitor answered: cellMv and cellMa are readings.
  CellLow = 8,       // The cell is under CellGuard::lowV: the laser goes next, then the pod.
};
// The first airspeed sensor is at the top of its range (6,895 Pa, 206 kt): it has no airspeed to give, and
// the aircraft is going at least that fast. `firstPa` is then that top. Without this the airspeed was simply
// gone past 206 kt, and OVERSPEED with it, in the dive that most needs it said.
enum BoardFlag : uint8_t { FirstOverRange = 1 };
// AirspeedPair::State, as it goes over the link.
enum AirState : uint8_t { AirNone, AirBoth, AirFirstAlone, AirSecondAlone, AirApart };
struct Board {
  uint8_t hardware;  // Hardware.
  uint8_t airState;  // AirState: which of the two airspeed sensors the reply's airspeed is from.
  uint8_t power;     // PowerBit.
  uint8_t flags;     // BoardFlag.
  uint16_t cellMv;   // The cell at the power monitor, mV.
  int16_t cellMa;    // Out of the cell, mA; into it when negative.
  float firstPa;     // The first airspeed sensor's own pressure (MS5525DSO), NAN when it has none.
  float secondPa;    // The second's (SDP33), NAN when it has none.
  float zeroPa;      // The first's zero as found against the second.
  bool mk1b() const { return hardware == Mk1B; }
  bool cellRead() const { return mk1b() && (power & CellRead); }
  // At least this fast, knots of indicated airspeed, when the first sensor is past its range; else NAN.
  float atLeastKt() const {
    if (!mk1b() || !(flags & FirstOverRange) || !(firstPa > 0)) return __builtin_nanf("");
    return __builtin_sqrtf(2 * firstPa / 1.225f) / .514444f;
  }
  float cellVolts() const { return cellMv * .001f; }
};
static_assert(sizeof(Board) == 20, "Unexpected board size");

// Every *Ms field is a pod millis() timestamp. The cabin converts them with PodClock.
struct Reply {
  Request request;            // Echo of the request being answered.
  uint8_t version;            // Always PodLink::version.
  uint8_t sensors;            // Sensor bits with a current, valid value.
  uint8_t zeroId;             // Last zero request the pod accepted.
  uint8_t zeroState;          // ZeroState of the latest zero attempt.
  uint32_t boot;              // Random per pod boot.
  uint32_t podRxMs, podTxMs;  // Request receipt and reply transmission.
  uint32_t pressureMs;        // Last valid BMP585 sample.
  uint32_t pressurePa;
  int16_t temperatureCentiC;
  uint16_t rangeDm;
  uint32_t shotSequence;       // Advances once per complete laser reply.
  uint32_t uartMs;             // Laser reply received on the pod UART.
  uint16_t periodMs, probeMs;  // Observed reply period; startup single-shot turnaround.
  uint32_t airspeedMs;         // Last usable IAS observation.
  uint16_t airspeedCentiKt;
  uint16_t sequence;     // Advances whenever the pod refreshes this snapshot.
  float differentialPa;  // Zero-referenced pitot pressure, NAN when unusable.
  float zeroCounts;      // Saved still-air zero, NAN when none.
  uint32_t pitotReadMs;  // Last Matek I2C read attempt.
  // The SHT41 as it reads, out in the air: warmed a little by the air it slows (the panel takes that
  // off with the true airspeed, OutsideAir in Ahrs.h), and the relative humidity, in hundredths.
  uint32_t airTempMs;  // Last valid SHT41 sample.
  int16_t airTempCentiC;
  uint16_t humidityCentiPct;
  Diagnostics diag;
  Health health;
  Board board;
};
static_assert(sizeof(Reply) == 132, "Unexpected reply size");

inline bool valid(const Reply& r) {
  if (r.version != version || (r.sensors & ~allSensors) || r.zeroState > ZeroStorage) return false;
  const Diagnostics& d = r.diag;
  if (d.laserCount > 8 || d.airCount > 4 || d.laser > InvalidFrame || d.angleState > AngleValid) return false;
  const Board& b = r.board;
  if (b.hardware > Mk1B || b.airState > AirApart || (b.power & ~(OnUsb | LaserPowered | CellRead | CellLow)) ||
      (b.flags & ~FirstOverRange))
    return false;
  if (b.cellRead() && (b.cellMv < 2000 || b.cellMv > 5000)) return false;  // No cell reads outside this.
  // Past its range, the top of the range is a pressure a pitot sensor has: 1 to 20 kPa (78 to 350 kt).
  if ((b.flags & FirstOverRange) && !(b.firstPa >= 1000 && b.firstPa <= 20000)) return false;
  if ((r.sensors & AirTemp) && (r.airTempCentiC < -4500 || r.airTempCentiC > 8500 || r.humidityCentiPct > 10000))
    return false;
  if (!(r.sensors & Pressure)) return true;
  bool pressureOk = r.pressurePa >= 30000 && r.pressurePa <= 125000;
  bool temperatureOk = r.temperatureCentiC >= -4000 && r.temperatureCentiC <= 8500;
  return pressureOk && temperatureOk;
}

// The pod's attitude and compass (version 8), from a pod with a gyro and a magnetometer of its own (MK1-B and
// after). Sent by the pod without being asked, `attitudeHz` times a second, to the cabin whose request it last
// answered: the replies come some ten to twenty-five times a second and wait to be asked, which is too slow and
// too uneven to draw a horizon from. The attitude is the pod's own answer (PodAttitude.h), not its samples. The
// field is as measured: the installation calibration is the panel's (CompassCal.h).
constexpr uint32_t attitudeMagic = 0x54415450;  // "PTAT"
constexpr unsigned attitudeHz = 50;
enum AttitudeBit : uint8_t {
  AttitudeGood = 1,      // The attitude is to be used.
  AttitudeAligning = 2,  // There is one, still being found.
  GyroBeyond = 4,        // The gyro is wrong by more than can be corrected.
  AirspeedAided = 8,     // The turn is taken out of the accelerometer with the pod's airspeed.
  FieldGood = 16,        // The magnetometer answered: `field` is a reading.
};
struct AttitudeFrame {
  uint32_t magic;
  uint8_t version, flags;  // AttitudeBit.
  uint16_t sequence;       // Advances with each new reading of the gyro sent.
  uint32_t boot;           // The pod's, as in its replies.
  uint32_t sampleMs;       // The gyro's reading, on the pod's clock.
  int16_t pose[4];         // Pod to world, scalar last, in 1/32767.
  int16_t rate[3];         // Less the bias found, mrad/s.
  int16_t force[3];        // The accelerometer's, 0.005 m/s^2.
  int16_t field[3];        // 0.01 uT.
  uint16_t check;          // Of everything before it.
};
static_assert(sizeof(AttitudeFrame) == 44, "Unexpected attitude size");
inline uint16_t attitudeCheck(const AttitudeFrame& f) {  // CRC-16/CCITT-FALSE.
  const uint8_t* b = reinterpret_cast<const uint8_t*>(&f);
  uint16_t crc = 0xffff;
  for (unsigned i = 0; i < __builtin_offsetof(AttitudeFrame, check); i++) {
    crc ^= uint16_t(b[i] << 8);
    for (int bit = 0; bit < 8; bit++) crc = crc & 0x8000 ? uint16_t((crc << 1) ^ 0x1021) : uint16_t(crc << 1);
  }
  return crc;
}
inline int16_t packed(float value, float unit) {
  float v = value / unit;
  return int16_t(__builtin_lroundf(v > 32767 ? 32767 : v < -32767 ? -32767 : v));
}
inline void seal(AttitudeFrame& f) {
  f.magic = attitudeMagic;
  f.version = version;
  f.check = attitudeCheck(f);
}
inline bool valid(const AttitudeFrame& f) {
  if (f.magic != attitudeMagic || f.version != version || (f.flags & 0xe0) || f.check != attitudeCheck(f)) return false;
  float n = 0;
  for (int16_t v : f.pose) n += float(v) * v;
  return n > 32767.f * 32767.f * .98f && n < 32767.f * 32767.f * 1.02f;
}

// Both clocks are monotonic modulo 2^32. Prefer the shortest recent round trip
// to limit queueing bias, excluding time spent servicing the request on the pod.
struct PodClock {
  uint32_t offset = 0, updated = 0, bestRtt = 0;
  bool synced = false;
  void observe(uint32_t sent, uint32_t received, uint32_t podRxMs, uint32_t podTxMs) {
    uint32_t elapsed = received - sent;
    uint32_t service = podTxMs - podRxMs;
    if (service > elapsed || elapsed - service > 150) return;
    uint32_t rtt = elapsed - service;
    if (synced && rtt > bestRtt && received - updated < 5000) return;
    bestRtt = rtt;
    updated = received;
    synced = true;
    offset = sent + rtt / 2 - podRxMs;
  }
  uint32_t toCabin(uint32_t podMs) const { return podMs + offset; }
  uint32_t shotTime(const Reply& r) const {
    // The UART frame carries no optical timestamp. Estimate the middle of the
    // acquisition interval, bounded by the observed single-shot response time.
    unsigned span = r.probeMs && r.probeMs < r.periodMs ? r.probeMs : r.periodMs;
    return toCabin(r.uartMs) - span / 2;
  }
};

inline unsigned rangeLifetime(unsigned periodMs) {
  unsigned ms = periodMs * 5 / 2 + 100;
  return ms < 350 ? 350 : ms > 1250 ? 1250 : ms;
}

// Cabin side of the pitot-zero handshake. The id is sent until the pod reports
// it accepted that id, so a lost datagram is retried but a pod reboot never
// repeats a finished zero.
struct ZeroRequest {
  static constexpr uint32_t timeoutMs = 3000;
  uint8_t id = 0;
  bool pending = false;
  uint32_t since = 0;
  void start(uint8_t podHandled, uint32_t now) {
    id = uint8_t(podHandled + 1);
    if (!id) id = 1;
    pending = true;
    since = now;
  }
  bool expired(uint32_t now) const { return pending && now - since >= timeoutMs; }
  uint8_t outgoing(uint32_t now) const { return pending && !expired(now) ? id : 0; }
  void observe(uint8_t podHandled) {
    if (pending && podHandled == id) pending = false;
  }
};
// Pod side: start one zero per new, non-zero request id.
inline bool startsZero(uint8_t requested, uint8_t handled) {
  return requested && requested != handled;
}

// SHT41 (Sensirion SHT4x): six bytes, temperature then humidity, each a big-endian word and its CRC-8.
inline uint8_t sht4xCrc(const uint8_t* b) {
  uint8_t crc = 0xff;
  for (int i = 0; i < 2; i++) {
    crc ^= b[i];
    for (int bit = 0; bit < 8; bit++) crc = crc & 0x80 ? uint8_t((crc << 1) ^ 0x31) : uint8_t(crc << 1);
  }
  return crc;
}
// False for a frame that fails its checks. Humidity is clamped to 0-100 %, as the datasheet says.
inline bool decodeSht4x(const uint8_t* b, float& celsius, float& percent) {
  if (sht4xCrc(b) != b[2] || sht4xCrc(b + 3) != b[5]) return false;
  celsius = -45 + 175 * ((b[0] << 8) | b[1]) / 65535.f;
  percent = -6 + 125 * ((b[3] << 8) | b[4]) / 65535.f;
  percent = percent < 0 ? 0 : percent > 100 ? 100 : percent;
  return true;
}

inline uint16_t pitotCounts(const Diagnostics& d) {
  return ((d.airBytes[0] & 63) << 8) | d.airBytes[1];
}
inline uint16_t pitotTempCounts(const Diagnostics& d) {
  return (d.airBytes[2] << 3) | (d.airBytes[3] >> 5);
}
inline float pitotTempC(const Diagnostics& d) {
  return pitotTempCounts(d) * (200.f / 2047.f) - 50.f;
}
}  // namespace PodLink
