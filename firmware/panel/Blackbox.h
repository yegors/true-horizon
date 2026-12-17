#pragma once
// The blackbox: what the panel knew and did, recorded for every session from power-on.
//
// Records are ArduPilot DataFlash records, the format of its .BIN logs: 0xA3 0x95, a type
// byte, then that type's fixed payload, little-endian. The log describes itself. It opens
// with an FMT record for every type, naming its fields and their encoding, then UNIT, MULT
// and FMTU records giving each field's unit. So a decoder needs no knowledge of this panel:
// tools/blackbox.py, pymavlink's DFReader, MAVExplorer and UAV Log Viewer all read it, and a
// field added here shows up in all of them.
//
// Every record goes into one ring in PSRAM, from any task. Two readers take from it: the SD
// card writer (BlackboxCard.h), which the ring never runs ahead of, so the file has every
// record or knows how many were refused; and the USB stream, which skips ahead when it falls
// behind. Before the card is mounted the ring keeps everything since power-on, and the card
// gets all of it once mounted. Without a card the ring is the last few minutes.
//
// This file is the part that runs anywhere; the desktop checks build it with the screens.
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <FirmwareVersion.h>
#include "BlackboxNote.h"
#ifdef ARDUINO
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#endif

namespace blackbox {

// ---- The clock and the lock -------------------------------------------------------------------
#ifdef ARDUINO
inline uint64_t micros64() {
  return uint64_t(esp_timer_get_time());
}
inline portMUX_TYPE ringLock = portMUX_INITIALIZER_UNLOCKED;
struct Guard {
  Guard() { portENTER_CRITICAL(&ringLock); }
  ~Guard() { portEXIT_CRITICAL(&ringLock); }
};
#else
inline uint64_t micros64() {
  return uint64_t(millis()) * 1000;
}
struct Guard {
  Guard() {}  // Nothing to lock on a desktop; the constructor keeps the compiler quiet.
};
#endif

// ---- Record types -----------------------------------------------------------------------------
enum Type : uint8_t {
  AttType = 1,  // Attitude and heading as shown, 25 Hz.
  AirType,      // Air data as shown, 10 Hz.
  GpsType,      // Each receiver epoch once, 5 Hz.
  ImuType,      // The cabin sensor's raw vectors, 25 Hz.
  EnvType,      // Pressures, temperatures, light, 10 Hz.
  PodType,      // The pod link and its raw sensors: once for each sample the pod makes, ten a second.
  NavType,      // The leg flown and the flight director, 2 Hz.
  AlrtType,     // Each change of the alert shown.
  MsgType,      // A line of text: what used to go only to USB.
  EvType,       // A numbered event, for searching.
  PerfType,     // Drawing, memory and the recorder itself, every 3 s.
  BootType,     // Once per session, and at the start of a USB stream.
  CrshType,     // The crash that ended the session before, from the core dump.
  PanlType,     // The panel's mode and page, on each change.
  MagType,      // The compass: the sensor's own error estimate and the field against the world's model, 5 Hz.
  HdgType,      // The heading from the gyro, the compass and the GPS track (HeadingFusion.h), 5 Hz.
  GpaType,      // With each GPS record: the receiver's PDOP, speed and track accuracy, and vertical speed.
  HlthType,     // With PERF: the attitude sensor's link, the receiver's interference levels, phones, the chip's temperature.
  SkyType,      // The satellites in view and used, by constellation, and the strongest signals, about 1 Hz.
  FmtType = 128,  // Fixed by the format.
  UnitType,
  MultType,
  FmtuType,
};
struct Format {
  uint8_t type;
  const char *name, *format, *labels;
  const char *units, *mults;  // One character per field, from the tables below. Null: no FMTU.
};
// Field encodings, as ArduPilot defines them: b B int8/uint8, h H int16/uint16, i I int32/uint32,
// f float, d double, Q uint64, n char[4], N char[16], Z char[64], L int32 degrees * 1e7.
constexpr Format formats[] = {
    {FmtType, "FMT", "BBnNZ", "Type,Length,Name,Format,Columns", nullptr, nullptr},
    {UnitType, "UNIT", "QbZ", "TimeUS,Id,Label", nullptr, nullptr},
    {MultType, "MULT", "Qbd", "TimeUS,Id,Mult", nullptr, nullptr},
    {FmtuType, "FMTU", "QBNN", "TimeUS,FmtType,UnitIds,MultIds", nullptr, nullptr},
    {AttType, "ATT", "QfffffffB", "TimeUS,Roll,Pitch,Yaw,Turn,G,Slip,Trust,HdgM", "sddhkgd--", "F--------"},
    {AirType, "AIR", "QffffffffB", "TimeUS,IAS,TAS,Alt,VS,AGL,GS,Trk,Baro,ASrc", "sKKFVFKhI-", "F---------"},
    {GpsType, "GPS", "QBIHBfLLffffH", "TimeUS,Status,GMS,GWk,NSats,HAcc,Lat,Lng,Alt,Spd,GCrs,VAcc,Fix",
     "s-s-SmDUmnhm-", "F-C---GG-----"},
    {SkyType, "SKY", "QBBBBBBBBBBBBBBB", "TimeUS,GV,GU,EV,EU,BV,BU,SV,SU,OV,OU,C1,C2,C3,C4,Flg",
     "sSSSSSSSSSSYYYY-", "F---------------"},
    {ImuType, "IMU", "QfffffffffBB", "TimeUS,AccX,AccY,AccZ,GyrX,GyrY,GyrZ,MagX,MagY,MagZ,MagQ,FldQ", "soooEEETTT--",
     "F-----------"},
    {EnvType, "ENV", "QffffHff", "TimeUS,CPrs,CTmp,PPrs,PTmp,Lux,OAT,RH", "sPOPO-O%", "F-------"},
    {PodType, "POD", "QBBBHHfHfIHb", "TimeUS,Conn,Sens,Known,Rtt,Outs,Range,Ptot,Diff,Seq,Age,Sig", "s---x-m-p-x-",
     "F-----------"},
    {NavType, "NAV", "QBNffffBfih", "TimeUS,Leg,Wpt,Dist,Brg,DTrk,XTK,FD,SHdg,SAlt,SVS", "s--NhhN-hFV", "F----------"},
    {AlrtType, "ALRT", "QBBZ", "TimeUS,Level,Terr,Text", "s---", "F---"},
    {MsgType, "MSG", "QZ", "TimeUS,Message", "s-", "F-"},
    {EvType, "EV", "QBi", "TimeUS,Id,Value", "s--", "F--"},
    {PerfType, "PERF", "QffffIIIIIIH", "TimeUS,FPS,Draw,Worst,Step,Heap,Big,Psram,Drop,Used,Wrote,WMax", "szxxxbbbbbbx",
     "F-----------"},
    {BootType, "BOOT", "QIBINNNIBI", "TimeUS,Sess,Reason,Boots,Build,Ver,Git,Prev,PrevEnd,PrevUp", "s--------s",
     "F---------"},
    {CrshType, "CRSH", "QNIIIIIN", "TimeUS,Task,PC,RA,SP,Cause,Tval,Sha", "s-------", "F-------"},
    {PanlType, "PANL", "QBBBBBB", "TimeUS,Live,Page,Tab,Paused,Bright,Vol", "s----%-", "F------"},
    {MagType, "MAG", "QfffBBffBfffff", "TimeUS,Acc,HRat,VRat,Vch,Src,Turn,IHdg,ICal,IHR,IVR,UX,UY,UZ",
     "sd%%--dd-%%TTT", "F-------------"},
    {HdgType, "HDG", "QffBBffffffffff", "TimeUS,Hdg,Sig,Src,Ver,Cmp,CCor,GHdg,Apt,CNis,GNis,Dev,WN,WE,Air",
     "shd--hhhd--dKKK", "F--------------"},
    {GpaType, "GPA", "Qffff", "TimeUS,PDop,SAcc,CAcc,VSpd", "s-ndn", "F----"},
    {HlthType, "HLTH", "QIIIIIIBBBf", "TimeUS,Frm,Rej,Ovf,Full,Line,Own,Jam,Spf,Phn,ChpT", "s---------O", "F----------"},
};
struct Unit {
  char id;
  const char* label;
};
constexpr Unit units[] = {
    {'-', ""},     {'s', "s"},      {'d', "deg"},       {'h', "degheading"}, {'k', "deg/s"},        {'g', "G"},
    {'K', "kt"},   {'F', "ft"},     {'V', "ft/min"},    {'I', "inHg"},       {'P', "hPa"},          {'p', "Pa"},
    {'m', "m"},    {'n', "m/s"},    {'o', "m/s/s"},     {'E', "rad/s"},      {'T', "uT"},           {'O', "degC"},
    {'S', "satellites"},            {'D', "deglatitude"}, {'U', "deglongitude"}, {'N', "nmi"},      {'b', "B"},
    {'z', "Hz"},   {'x', "ms"},     {'%', "%"},         {'Y', "dBHz"},
};
struct Mult {
  char id;
  double value;
};
constexpr Mult mults[] = {{'-', 0}, {'F', 1e-6}, {'C', 1e-3}, {'G', 1e-7}};

constexpr int fieldSize(char c) {
  switch (c) {
    case 'b': case 'B': case 'M': return 1;
    case 'h': case 'H': case 'c': case 'C': return 2;
    case 'i': case 'I': case 'f': case 'e': case 'E': case 'L': case 'n': return 4;
    case 'd': case 'q': case 'Q': return 8;
    case 'N': return 16;
    case 'Z': return 64;
  }
  return -1000;  // Unknown: makes the length wrong, which a check below catches.
}
constexpr int payloadSize(const char* f) {
  return *f ? fieldSize(*f) + payloadSize(f + 1) : 0;
}
constexpr int fieldCount(const char* f) {
  return *f ? 1 + fieldCount(f + 1) : 0;
}
constexpr int labelCount(const char* s) {
  return *s ? (*s == ',') + labelCount(s + 1) : 1;
}
constexpr int length(const char* s) {
  return *s ? 1 + length(s + 1) : 0;
}
struct Lengths {
  uint8_t of[256];
};
constexpr Lengths makeLengths() {
  Lengths l{};
  for (const Format& f : formats) l.of[f.type] = uint8_t(3 + payloadSize(f.format));
  return l;
}
constexpr Lengths lengths = makeLengths();
constexpr bool formatsSound() {
  for (const Format& f : formats) {
    if (payloadSize(f.format) <= 0 || 3 + payloadSize(f.format) > 255 || length(f.name) > 4 || length(f.format) > 16 ||
        length(f.labels) > 64 || fieldCount(f.format) != labelCount(f.labels))
      return false;
    if (f.units && (length(f.units) != fieldCount(f.format) || length(f.mults) != fieldCount(f.format))) return false;
  }
  return true;
}
static_assert(formatsSound(), "every format names each field once, within DataFlash's limits");

// The payloads, in the order of their format strings.
#pragma pack(push, 1)
struct FmtBody {
  uint8_t type, length;
  char name[4], format[16], labels[64];
};
struct UnitBody {
  uint64_t us;
  int8_t id;
  char label[64];
};
struct MultBody {
  uint64_t us;
  int8_t id;
  double value;
};
struct FmtuBody {
  uint64_t us;
  uint8_t type;
  char units[16], mults[16];
};
struct Att {
  uint64_t us;
  float roll, pitch, yaw, turn, g, slip, trust;  // Degrees, degrees, heading, deg/s, G, degrees, 0..1.
  uint8_t magnetic;                              // The heading is a calibrated compass heading.
};
struct Air {
  uint64_t us;
  float ias, tas, alt, vs, agl, gs, track, baro;  // kt, kt, ft indicated, ft/min, ft, kt, deg true, inHg.
  uint8_t altSource;                              // 0 none, 1 pod static, 2 cabin.
};
// One per receiver epoch (CabinGps::epochs), at the moment the panel read it. GMS is the receiver's own
// time of the fix, so the epochs' spacing is GMS's, not TimeUS's. Without a fix the receiver's guesses are
// not kept: Lat and Lng 0, the rest NAN.
struct Gps {
  uint64_t us;
  uint8_t status;  // 0 no receiver, 1 no fix, 2 2D, 3 3D: as ArduPilot counts them.
  uint32_t weekMs;  // GPS time of week (the receiver's iTOW); 0 with the week before the date is known.
  uint16_t week;
  uint8_t sats;
  float hAcc;
  int32_t lat, lng;  // Degrees * 1e7.
  float alt, speed, course, vAcc;  // m above mean sea level, m/s, deg true, m.
  uint16_t fix;  // The receiver's own: its fixType, plus 256 times its flags (1 gnssFixOK, 2 diffSoln).
};
// With every GPS record, the rest of what the receiver said of that epoch and the panel judges by. GPS's
// labels are at DataFlash's 64 characters, so these have a record of their own, as ArduPilot's GPA.
struct Gpa {
  uint64_t us;     // The GPS record's.
  float pdop;      // Position dilution of precision: the altimeter setting check does not judge over 3. 0 before any.
  float speedAcc;  // The speed's stated accuracy, m/s.
  float courseAcc; // The track's stated accuracy, degrees.
  float climb;     // The receiver's own vertical speed, m/s up.
};
// About once a second, from UBX-NAV-SAT: satellites in view (a signal heard) and used, for GPS, Galileo,
// BeiDou, SBAS and the others (QZSS, GLONASS, NavIC); the four strongest signals in view, dBHz; and
// flags: 1 SBAS corrections in the fix, 2 the receiver told to use WAAS integrity.
struct Sky {
  uint64_t us;
  uint8_t gpsView, gpsUsed, galileoView, galileoUsed, beidouView, beidouUsed, sbasView, sbasUsed, otherView,
      otherUsed;
  uint8_t strongest[4];
  uint8_t flags;
};
struct Imu {
  uint64_t us;
  float acc[3], gyr[3], mag[3];  // Sensor frame: m/s/s, rad/s, uT.
  uint8_t magQuality, fieldQuality;
};
struct Env {
  uint64_t us;
  float cabinHpa, cabinC, podHpa, podC;
  uint16_t light;    // Ambient light counts.
  float oatC, rhPct;  // The pod SHT41's still-air temperature (OutsideAir) and relative humidity.
};
struct Pod {
  uint64_t us;
  uint8_t connected, sensors, known;  // Sensors delivering now and ever seen, as PodLink::Sensor bits.
  uint16_t rttMs, outages;
  float rangeM;
  uint16_t pitotCounts;
  float diffPa;
  uint32_t sequence;
  uint16_t ageMs;  // Since the last valid reply; 65535 for none.
  int8_t signalDbm;  // The pod's signal at the panel's radio, as last read while joined; 0 for none read.
};
struct Nav {
  uint64_t us;
  uint8_t leg;  // 0 none, 1 direct, 2 a leg of the plan.
  char waypoint[16];
  float nm, bearing, desiredTrack, crossTrackNm;
  uint8_t director;
  float selectedHeading;
  int32_t selectedAlt;
  int16_t selectedVs;
};
struct Alrt {
  uint64_t us;
  uint8_t level, terrain;  // PanelAlerts::Level and ::Terrain.
  char text[64];
};
struct Msg {
  uint64_t us;
  char text[64];
};
struct Ev {
  uint64_t us;
  uint8_t id;
  int32_t value;
};
struct Perf {
  uint64_t us;
  float fps, drawMs, worstMs, stepMs;
  uint32_t heap, largest, psram;     // Free internal heap, its largest block, free PSRAM.
  uint32_t dropped, used, written;   // Recorder: bytes refused, held in the ring, on the card.
  uint16_t writeWorstMs;             // The slowest card write since the last PERF.
};
struct Hlth {
  uint64_t us;
  uint32_t frames, rejected, overflows, ringFull, lineErrors;  // The attitude sensor's link, since power-on (ImuStart).
  uint32_t ownResets;                                          // Its resets the panel did not ask for.
  uint8_t jamming, spoofing;  // UBX-SEC-SIG: 0 unknown, 1 clear, 2 indicated, 3 critical or affirmed.
  uint8_t phones;             // Joined to the panel's network.
  float chipC;                // The chip's own temperature.
};
struct Boot {
  uint64_t us;
  uint32_t session;   // 0 until the card gives the session its number.
  uint8_t reason;     // esp_reset_reason_t.
  uint32_t boots;     // Every start since the panel's storage was new.
  char build[16];     // When the firmware was compiled, "2026-12-06 18:22".
  char version[16];   // Its version and the commit it was built from (FirmwareVersion.h).
  char commit[16];
  uint32_t previous;  // The session before, from the crash trail; 0 when unknown.
  uint8_t previousEnd;
  uint32_t previousSeconds;
};
struct Crsh {
  uint64_t us;
  char task[16];
  uint32_t pc, ra, sp, cause, tval;
  char sha[16];  // The start of the crashed program's ELF SHA-256, to find its .elf.
};
struct Panl {
  uint64_t us;
  uint8_t live, page, tab, paused, brightness, volume;
};
struct Mag {
  uint64_t us;
  float accuracy;               // The BNO085's own estimate of its heading error, degrees; NAN without one.
  float horizontal, vertical;   // The levelled field's parts, percent of the world's model there (FieldCheck).
  uint8_t vouched;              // The field has held to the model through a turn.
  uint8_t source;               // The heading shown: NorthRef, 0 none, 1 REL, 2 EST, 3 magnetic.
  float turn;                   // The turn held to the model so far, degrees.
  // The installation calibration (CompassCal.h): the heading it and the gyro give, degrees magnetic (NAN
  // without one); its state, 0 none kept, 1 kept and settling or coasting, 2 kept and magnetic, 3 a swing
  // being taken; its field's parts, percent of the world's model.
  float installedHeading;
  uint8_t installed;
  float installedHorizontal, installedVertical;
  float raw[3];  // The uncalibrated field, sensor frame, uT: a swing can be fitted again from the log.
};
struct Hdg {
  uint64_t us;
  float heading, sigma;  // Degrees magnetic, its error 1 sigma; NAN without one.
  uint8_t source;        // HeadingFusion::Source: 0 none, 1 REL, 2 EST, 3 compass, 4 GPS, 5 both.
  uint8_t verdict;       // HeadingFusion::Verdict: 0 agree, 1 disagree, 2 compass out, 3 GPS out.
  float compass, corrected;  // The compass given, and corrected by the card learned; degrees magnetic.
  float gpsHeading;          // The heading the GPS gave at its last epoch, degrees magnetic.
  float apart;               // The compass's offset less the GPS's, degrees.
  float compassNis, gpsNis;  // Each one's innovations against their stated spread: above 6, not following the gyro.
  float cardWorst;           // The card's largest correction, degrees.
  float windN, windE, airKt; // The wind and airspeed the GPS's offset was found with in the air, knots.
};
#pragma pack(pop)

// ---- Events -----------------------------------------------------------------------------------
enum Event : uint8_t {
  Started = 1,     // Recording began; value: the reset reason.
  CardReady,       // value: the session number.
  Takeoff,
  Landing,         // value: seconds airborne.
  Mark,            // The pilot marked the moment; value: the mark's number.
  StreamOn,        // value: baud.
  StreamOff,
  LiveMode,
  SimMode,
  CardFault,       // value: errno.
  Deleted,         // An old session made room; value: its number.
  PodLost,
  PodBack,
  GpsFix,          // value: the fix type.
  GpsLost,
  AttitudeLost,
  AttitudeBack,
  AltitudeChange,  // value: 0 none, 1 pod static, 2 cabin.
  AirspeedLost,
  AirspeedBack,
  Downloaded,      // value: the session sent over USB.
  Pressed,         // A key, a tap or a phone's command acted on; value: the Action (PanelUi.h) << 16 | its argument.
  PodRestarted,    // The pod itself started again; value: the seconds it had been up.
};

// ---- How a session ended, and its summary -------------------------------------------------------
enum End : uint8_t { Running, PowerOff, Brownout, Crash, Watchdog, Restart, Reset, Unknown };
inline const char* endName(uint8_t end) {
  static const char* const names[] = {"Recording", "Power off", "Brownout", "Crash", "Watchdog", "Restart", "Reset", "Unknown"};
  return names[end < 8 ? end : 7];
}
// An end nobody asked for.
inline bool abnormal(uint8_t end) {
  return end == Brownout || end == Crash || end == Watchdog;
}
// Restarts nobody asked for whose account no session has recorded yet, kept through each restart until one
// does (BlackboxCard.h, the crash trail). After one power-on in December 2026 the panel restarted three times
// in a minute: the second start crashed before the card was ready, the third told of that crash, and nothing
// told of the first.
struct Unrecorded {
  struct End {
    uint8_t end;       // End.
    uint32_t seconds;  // How long that start had run.
    char task[16];     // The crashed task, from the dump, or empty.
    uint32_t pc;
  };
  static constexpr int kept = 3;
  End end[kept];
  uint8_t count;
  // A start's: the earlier ends still waiting, and the one before this start if it was nobody's asking. The
  // oldest go first once there are more than kept.
  void add(const End& e) {
    if (!abnormal(e.end)) return;
    if (count >= kept) {
      for (int i = 1; i < kept; i++) end[i - 1] = end[i];
      count = kept - 1;
    }
    end[count++] = e;
  }
};

// One slot of LOGS/INDEX.DAT, so the list of sessions opens without reading the logs.
struct Summary {
  uint32_t magic;  // summaryMagic when the slot is used.
  uint32_t session;
  uint16_t year;  // UTC when the session started; 0 when the GPS never gave the date.
  uint8_t month, day, hour, minute, second;
  uint8_t end;  // End.
  uint32_t seconds, flightSeconds;
  uint16_t flights, warnings, cautions, marks;
  int32_t maxAltFt;  // INT32_MIN when no altitude was shown.
  uint16_t maxIasKt, maxGsKt;
  float distanceNm;
  uint32_t bytes;
  uint32_t crashPc;
  uint8_t live;         // Live sensors were shown at some point, not only the simulator.
  uint8_t resetReason;  // How the session itself started.
  uint8_t reserved[10];
};
static_assert(sizeof(Summary) == 64, "an index slot is 64 bytes");
constexpr uint32_t summaryMagic = 0x31584247;  // "GBX1"
inline Summary freshSummary() {
  Summary s{};
  s.magic = summaryMagic;
  s.maxAltFt = INT32_MIN;
  return s;
}

// ---- A session's file on the card -----------------------------------------------------------------
// LOGS/2025-01-01_1200Z_123.BIN: when the session started, in UTC, and its number. The date is the GPS's,
// so a session opens as LOGS/00000123.BIN and is given its name once the date is in; one that never
// learns the date keeps the number alone, as every session did before 12 December 2026. A crash's core
// dump has the name of the session it ended, ending .CORE.
constexpr size_t fileNameCapacity = 40;
inline void fileName(char* out, size_t size, const Summary& s, const char* kind) {
  if (s.year)
    snprintf(out, size, "%04u-%02u-%02u_%02u%02uZ_%lu.%s", unsigned(s.year), unsigned(s.month), unsigned(s.day),
             unsigned(s.hour), unsigned(s.minute), (unsigned long)s.session, kind);
  else
    snprintf(out, size, "%08lu.%s", (unsigned long)s.session, kind);
}
// The session a file of this kind ("BIN") is of, from its name in either form. False for any other name.
inline bool fileSession(const char* name, const char* kind, uint32_t& n) {
  const char* p = name;
  bool dated = true;
  for (const char* shape = "dddd-dd-dd_ddddZ_"; *shape && dated; shape++, p++)
    dated = *shape == 'd' ? (*p >= '0' && *p <= '9') : *p == *shape;
  if (!dated) p = name;
  uint64_t value = 0;
  int digits = 0;
  for (; *p >= '0' && *p <= '9' && digits < 10; p++, digits++) value = value * 10 + unsigned(*p - '0');
  if ((dated ? digits < 1 : digits != 8) || value > UINT32_MAX || *p++ != '.') return false;
  for (; *kind; kind++, p++)
    if ((*p | 0x20) != (*kind | 0x20)) return false;
  if (*p) return false;
  n = uint32_t(value);
  return true;
}

// ---- State the screens read ---------------------------------------------------------------------
enum State : uint8_t {
  Starting,    // Waiting for the card.
  Recording,   // To the card.
  MemoryOnly,  // No card: the last minutes, in memory.
  CardError,   // The card refused a write; memory only from then.
};
inline volatile State state = Starting;
inline volatile uint32_t session = 0;  // This session's number, once the card has given it.
inline volatile uint32_t cardFreeMb = 0, writeWorstMs = 0;
inline volatile uint64_t cardBytes = 0;  // Written to this session's file.
inline volatile bool streaming = false;
inline volatile uint32_t streamBaud = 0;
// Something the pilot should look at in Settings: the last session crashed or browned out, or
// the card failed. Shown as a dot on the settings key until the Blackbox tab is opened.
inline volatile bool attention = false;
// Earlier sessions, newest first, for the list. Filled once the card is read.
constexpr int sessionCapacity = 8;
inline Summary sessions[sessionCapacity]{};
inline volatile int sessionCount = 0;
// Each one's file as it is named on the card, and this session's: "" where the card writer has not said
// (off the panel), and the name is then the one its summary gives.
inline char sessionFiles[sessionCapacity][fileNameCapacity]{};
inline char currentFile[fileNameCapacity] = "";
// This session. The feed (BlackboxFeed.h) keeps it; the card writer stores it now and then.
inline Summary current = freshSummary();
inline volatile bool summaryDirty = false;  // Something worth storing at once: a landing, a mark.
inline volatile bool deleteRequested = false;  // Settings asked for every earlier session to go.
// How this session started and how the one before ended, for the screen and the BOOT record.
struct BootInfo {
  uint8_t reason = 0;  // esp_reset_reason_t.
  uint8_t previousEnd = Unknown;
  uint32_t previousSession = 0, previousSeconds = 0, boots = 0;
  uint32_t restarts = 0;  // Since power-on, those nobody asked for: crashes, watchdogs, brownouts.
  bool crashed = false;  // The last session panicked, and its core dump was found.
  char crashTask[16] = "";
  uint32_t crashPc = 0, crashRa = 0;
  char lastWords[64] = "";  // The last line logged before an abnormal end.
};
inline BootInfo boot;

// ---- The ring -----------------------------------------------------------------------------------
constexpr uint64_t none = ~0ull;
struct Ring {
  uint8_t* data = nullptr;
  uint32_t size = 0;
  uint64_t head = 0, tail = 0;     // Bytes ever written, and where the oldest whole record held starts.
  uint64_t card = none;            // The card writer's place, none when it is not taking.
  uint64_t stream = none;          // The USB stream's place.
  uint64_t dropped = 0, lost = 0;  // Bytes refused while the card lagged; bytes the stream skipped.
  uint32_t records = 0;
};
inline Ring ring;

inline void begin(uint8_t* memory, uint32_t size) {
  ring = Ring{};
  ring.data = memory;
  ring.size = size;
  current = freshSummary();
}
inline uint32_t used() {
  Guard g;
  return uint32_t(ring.head - ring.tail);
}
namespace detail {
inline void copyIn(uint64_t at, const uint8_t* p, uint32_t n) {
  uint32_t i = uint32_t(at % ring.size), first = n < ring.size - i ? n : ring.size - i;
  memcpy(ring.data + i, p, first);
  memcpy(ring.data, p + first, n - first);
}
inline void copyOut(uint64_t at, uint8_t* out, uint32_t n) {
  uint32_t i = uint32_t(at % ring.size), first = n < ring.size - i ? n : ring.size - i;
  memcpy(out, ring.data + i, first);
  memcpy(out + first, ring.data, n - first);
}
}  // namespace detail

// One whole record in, or none of it. False when the card writer has not yet taken the space.
inline bool append(const uint8_t* record, uint32_t n) {
  if (!ring.data || n > ring.size / 8) return false;
  Guard g;
  if (ring.card != none && ring.head + n - ring.card > ring.size) {
    ring.dropped += n;
    return false;
  }
  while (ring.head + n - ring.tail > ring.size) {
    uint8_t len = lengths.of[ring.data[(ring.tail + 2) % ring.size]];
    if (!len) {  // Cannot happen; if it ever did, start the ring again rather than walk garbage.
      ring.tail = ring.head;
      break;
    }
    ring.tail += len;
  }
  if (ring.stream != none && ring.stream < ring.tail) {
    ring.lost += ring.tail - ring.stream;
    ring.stream = ring.tail;
  }
  detail::copyIn(ring.head, record, n);
  ring.head += n;
  ring.records++;
  return true;
}
// The log's last seconds, kept for the next start. The large memory keeps its contents through every reset but a
// power-off, and these seconds are in no file yet: the card is written once a second and synced every five. So
// what the card may lack is kept in a buffer of its own, with what it is written down beside it in RTC memory, and
// the next start adds it to the file of the session that ended (BlackboxCard.h).
//
// The chip's start-up tests that memory by writing one word in every eight, at each address that divides by 32.
// The buffer is laid out round them: 28 bytes of log after each such word. Kept in the ring itself, one word in
// eight came back wrong.
constexpr uint32_t heldBytes = 64 * 1024, heldCapacity = heldBytes / 32 * 28;  // Ten seconds and more.
constexpr uint32_t heldPlace(uint32_t i) { return i / 28 * 32 + 4 + i % 28; }
// `memory` starts at an address that divides by 32.
inline void heldPut(uint8_t* memory, uint32_t at, const uint8_t* p, uint32_t n) {
  while (n) {
    uint32_t k = 28 - at % 28;
    if (k > n) k = n;
    memcpy(memory + heldPlace(at), p, k);
    at += k, p += k, n -= k;
  }
}
inline void heldGet(const uint8_t* memory, uint32_t at, uint8_t* out, uint32_t n) {
  while (n) {
    uint32_t k = 28 - at % 28;
    if (k > n) k = n;
    memcpy(out, memory + heldPlace(at), k);
    at += k, out += k, n -= k;
  }
}
struct Held {
  uint32_t magic, session;
  const uint8_t* memory;  // The buffer.
  uint32_t count;         // Bytes of log in it.
  uint32_t fileBytes;     // The file's length up to the first of them.
  uint32_t dataCrc;       // Of those bytes.
  char file[40];          // Its name (fileNameCapacity).
  uint32_t crc;
};
constexpr uint32_t heldMagic = 0x324c4548;  // "HEL2"
inline uint32_t crc32(const uint8_t* p, uint32_t n, uint32_t crc = 0);
inline uint32_t heldCrc(const Held& h) { return crc32(reinterpret_cast<const uint8_t*>(&h), offsetof(Held, crc)); }
// Whether what was kept lies in `memory`, this start's buffer, and is as it was left.
inline bool heldSound(const Held& h, const uint8_t* memory) {
  if (h.magic != heldMagic || h.crc != heldCrc(h) || h.memory != memory || !h.count || h.count > heldCapacity || !h.session ||
      !h.file[0] || h.file[sizeof(h.file) - 1])
    return false;
  uint32_t crc = 0;
  uint8_t piece[28];
  for (uint32_t i = 0; i < h.count; i += 28) {
    uint32_t n = h.count - i < 28 ? h.count - i : 28;
    heldGet(memory, i, piece, n);
    crc = crc32(piece, n, crc);
  }
  return crc == h.dataCrc;
}

template <uint8_t type, class T>
inline bool write(const T& body) {
  static_assert(sizeof(T) + 3 == lengths.of[type], "the payload matches the type's format");
  uint8_t record[sizeof(T) + 3] = {0xA3, 0x95, type};
  memcpy(record + 3, &body, sizeof(T));
  return append(record, sizeof(record));
}

// The card writer: start where the ring's oldest record is, take what is there, and say how much
// was written. The ring never runs past this reader, so it copies without the lock.
inline void cardStart() {
  Guard g;
  ring.card = ring.tail;
}
inline void cardStop() {
  Guard g;
  ring.card = none;
}
inline uint32_t cardPeek(uint8_t* out, uint32_t max) {
  uint64_t at, head;
  {
    Guard g;
    at = ring.card;
    head = ring.head;
  }
  if (at == none) return 0;
  uint32_t n = head - at < max ? uint32_t(head - at) : max;
  detail::copyOut(at, out, n);
  return n;
}
inline void cardTook(uint32_t n) {
  Guard g;
  if (ring.card != none) ring.card += n;
}
inline uint32_t cardPending() {
  Guard g;
  return ring.card == none ? 0 : uint32_t(ring.head - ring.card);
}
// The USB stream: from now on, skipping ahead when it falls behind.
inline void streamStart() {
  Guard g;
  ring.stream = ring.head;
}
inline void streamStop() {
  Guard g;
  ring.stream = none;
}
inline uint32_t streamTake(uint8_t* out, uint32_t max) {
  uint64_t at, head;
  {
    Guard g;
    at = ring.stream;
    head = ring.head;
  }
  if (at == none) return 0;
  uint32_t n = head - at < max ? uint32_t(head - at) : max;
  detail::copyOut(at, out, n);
  Guard g;
  if (ring.stream != at) return 0;  // Overrun while copying: what was copied may be torn.
  ring.stream += n;
  return n;
}

// ---- The self-description ------------------------------------------------------------------------
// FMT for every type, then UNIT, MULT and FMTU: what opens every file and every USB stream.
inline uint32_t buildHeader(uint8_t* out, uint32_t cap) {
  uint32_t n = 0;
  auto put = [&](uint8_t type, const void* body, uint32_t size) {
    if (n + 3 + size > cap) return;
    out[n] = 0xA3;
    out[n + 1] = 0x95;
    out[n + 2] = type;
    memcpy(out + n + 3, body, size);
    n += 3 + size;
  };
  for (const Format& f : formats) {
    FmtBody b{};
    b.type = f.type;
    b.length = lengths.of[f.type];
    strncpy(b.name, f.name, sizeof(b.name));
    strncpy(b.format, f.format, sizeof(b.format));
    strncpy(b.labels, f.labels, sizeof(b.labels));
    put(FmtType, &b, sizeof(b));
  }
  uint64_t us = micros64();
  for (const Unit& u : units) {
    UnitBody b{us, int8_t(u.id), {}};
    strncpy(b.label, u.label, sizeof(b.label));
    put(UnitType, &b, sizeof(b));
  }
  for (const Mult& m : mults) {
    MultBody b{us, int8_t(m.id), m.value};
    put(MultType, &b, sizeof(b));
  }
  for (const Format& f : formats) {
    if (!f.units) continue;
    FmtuBody b{us, f.type, {}, {}};
    strncpy(b.units, f.units, sizeof(b.units));
    strncpy(b.mults, f.mults, sizeof(b.mults));
    put(FmtuType, &b, sizeof(b));
  }
  return n;
}
constexpr uint32_t headerCapacity = 6144;

// ---- Text and events -------------------------------------------------------------------------------
inline void (*trail)(const char* line) = nullptr;  // The crash trail keeps the last lines (BlackboxCard.h).
// A line as MSG records of at most 64 characters, broken at a space where it can be.
inline void text(const char* line) {
  if (!strncmp(line, "PANEL ", 5)) line += 5;  // Every panel line says so; the log does not need to.
  size_t left = strlen(line);
  uint64_t us = micros64();
  while (left) {
    Msg m{us, {}};
    size_t take = left;
    if (take > sizeof(m.text)) {
      take = sizeof(m.text);
      for (size_t i = take; i > 40; i--)
        if (line[i] == ' ') {
          take = i;
          break;
        }
    }
    memcpy(m.text, line, take);
    write<MsgType>(m);
    line += take;
    left -= take;
    while (*line == ' ') line++, left--;
  }
}
inline void event(Event id, int32_t value = 0) {
  write<EvType>(Ev{micros64(), uint8_t(id), value});
}
// When this program was compiled, "2026-12-06 18:22" from the compiler's date and time, in 16
// characters. Off the panel it says so instead, as the commit does, so a recording made by the
// desktop checks is the same every time.
inline void builtAt(char* out) {
  char stamp[20] = "simulated";
#ifdef ARDUINO
  static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  const char* d = __DATE__;  // "Dec  6 2026"
  int month = 1;
  for (int i = 0; i < 12; i++)
    if (!strncmp(months + 3 * i, d, 3)) month = i + 1;
  snprintf(stamp, sizeof(stamp), "%.4s-%02d-%02d %.5s", d + 7, month, atoi(d + 4), __TIME__);
#endif
  strncpy(out, stamp, 16);
}
// The BOOT record: the session, how it started, which firmware this is, and the session before.
// Once at power-on, before the card has given the session its number, and again at the start of
// a USB stream.
inline void writeBoot(uint32_t number) {
  const BootInfo& b = boot;
  Boot r{micros64(), number, b.reason, b.boots, {}, {}, {}, b.previousSession, b.previousEnd, b.previousSeconds};
  builtAt(r.build);
  strncpy(r.version, firmware::version, sizeof(r.version));
  strncpy(r.commit, firmware::commit, sizeof(r.commit));
  write<BootType>(r);
}
inline void mark() {
  current.marks++;
  summaryDirty = true;
  event(Mark, current.marks);
  char line[32];
  snprintf(line, sizeof(line), "Mark %u", unsigned(current.marks));
  text(line);
}

// ---- The USB stream's lines ---------------------------------------------------------------------------
// GBX <sequence> <base64 of up to 192 bytes> <CRC-32 of those bytes, hex>. Text, so the stream can
// share the port with every other line, and checked, so a garbled line is dropped, not decoded.
inline uint32_t crc32(const uint8_t* p, uint32_t n, uint32_t crc) {
  crc = ~crc;
  while (n--) {
    crc ^= *p++;
    for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (0xEDB88320u & (0u - (crc & 1)));
  }
  return ~crc;
}
constexpr uint32_t lineBytes = 192;
inline int streamLine(char* out, uint32_t sequence, const uint8_t* p, uint32_t n) {
  static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int k = snprintf(out, 24, "GBX %lu ", (unsigned long)sequence);
  for (uint32_t i = 0; i < n; i += 3) {
    uint32_t v = uint32_t(p[i]) << 16 | (i + 1 < n ? uint32_t(p[i + 1]) << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
    out[k++] = digits[v >> 18 & 63];
    out[k++] = digits[v >> 12 & 63];
    out[k++] = i + 1 < n ? digits[v >> 6 & 63] : '=';
    out[k++] = i + 2 < n ? digits[v & 63] : '=';
  }
  k += snprintf(out + k, 12, " %08lx\n", (unsigned long)crc32(p, n));
  return k;
}
constexpr int lineCapacity = 24 + (lineBytes + 2) / 3 * 4 + 12;

// ---- Calendar ----------------------------------------------------------------------------------------
// Days since 1970-01-01 for a civil date, and back (Howard Hinnant's algorithms).
inline int32_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  int era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = unsigned(y - era * 400), doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + int32_t(doe) - 719468;
}
inline void civilFromDays(int32_t z, int& y, unsigned& m, unsigned& d) {
  z += 719468;
  int era = (z >= 0 ? z : z - 146096) / 146097;
  unsigned doe = unsigned(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = int(yoe) + era * 400 + (m <= 2);
}
// GPS week and milliseconds into it for a UTC time. GPS time runs 18 s ahead of UTC.
constexpr int leapSeconds = 18;
inline void gpsWeek(int y, unsigned mo, unsigned d, unsigned h, unsigned mi, unsigned s, uint16_t& week, uint32_t& ms) {
  int64_t seconds = int64_t(daysFromCivil(y, mo, d) - daysFromCivil(1980, 1, 6)) * 86400 + h * 3600 + mi * 60 + s + leapSeconds;
  week = uint16_t(seconds / 604800);
  ms = uint32_t(seconds % 604800) * 1000;
}
// The GPS week of a receiver epoch: from its UTC date, which goes in whole seconds, and its time of week,
// which does not. Across the week's turn the two can disagree for a moment; the time of week decides.
inline uint16_t gpsWeekOf(int y, unsigned mo, unsigned d, unsigned h, unsigned mi, unsigned s,
                          uint32_t timeOfWeekMs) {
  uint16_t week;
  uint32_t ms;
  gpsWeek(y, mo, d, h, mi, s, week, ms);
  int64_t apart = int64_t(ms) - int64_t(timeOfWeekMs);
  if (apart > 302400000) return uint16_t(week + 1);
  if (apart < -302400000) return uint16_t(week - 1);
  return week;
}
// The session's start, from a UTC time seen `uptimeS` seconds into it.
inline void noteStart(int y, unsigned mo, unsigned d, unsigned h, unsigned mi, unsigned s, uint32_t uptimeS) {
  if (current.year) return;
  int64_t at = int64_t(daysFromCivil(y, mo, d)) * 86400 + h * 3600 + mi * 60 + s - uptimeS;
  int32_t day = int32_t(at / 86400);
  uint32_t rest = uint32_t(at % 86400);
  int year;
  unsigned month, dayOfMonth;
  civilFromDays(day, year, month, dayOfMonth);
  Guard g;
  current.year = uint16_t(year);
  current.month = uint8_t(month);
  current.day = uint8_t(dayOfMonth);
  current.hour = uint8_t(rest / 3600);
  current.minute = uint8_t(rest / 60 % 60);
  current.second = uint8_t(rest % 60);
}

}  // namespace blackbox

// Printed on USB as always, and kept as MSG records. Not inline: the other parts of the program
// call it through BlackboxNote.h.
void logNote(const char* format, ...) {
  char line[384];
  va_list args;
  va_start(args, format);
  vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  Serial.printf("%s\n", line);
  blackbox::text(line);
  if (blackbox::trail) blackbox::trail(line);
}
// Which firmware this is: the first line of the start-up report (USB `b`), and so a line of the log.
void logBuild() {
  char built[17] = "";
  blackbox::builtAt(built);
  logNote("PANEL BUILD version=%s commit=%s built=%s", firmware::version, firmware::commit, built);
}
