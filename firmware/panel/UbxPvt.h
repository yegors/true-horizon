#pragma once
// UBX frame parser for the cabin GPS. It takes bytes and fills a CabinGps from each
// NAV-PVT message, so the desktop checks can feed it recorded or made-up traffic.
#include <string.h>
#include "CabinGps.h"
#ifdef ARDUINO
#include <esp_timer.h>
#endif

// The blackbox's clock (Blackbox.h micros64), for when an epoch was read.
inline uint64_t ubxReadUs() {
#ifdef ARDUINO
  return uint64_t(esp_timer_get_time());
#else
  return uint64_t(millis()) * 1000;
#endif
}

struct UbxReceiver {
  enum Parse : uint8_t { Sync1, Sync2, Class, Id, LengthLo, LengthHi, Payload, CheckA, CheckB };
  static constexpr unsigned pvtLength = 92;
  // NAV-SIG is the longest message read: 8 bytes and 16 for each signal, about 80 of them.
  static constexpr unsigned capacity = 1544;
  uint8_t payload[capacity], msgClass = 0, msgId = 0, ckA = 0, ckB = 0;
  uint16_t length = 0, used = 0;
  Parse parser = Sync1;

  void reset() { parser = Sync1; }
  template <typename T>
  T field(unsigned offset) const {
    T value;
    memcpy(&value, payload + offset, sizeof(value));  // UBX and both build targets are little-endian.
    return value;
  }
  void accept(CabinGps& gps) {
    uint32_t epoch = field<uint32_t>(0);
    constexpr uint32_t weekMs = 604800000;
    if (epoch >= weekMs || (gps.packets && epoch == gps.epoch)) return;
    if (gps.fresh() && (epoch + weekMs - gps.epoch) % weekMs > weekMs / 2) return;  // Older than the last one.
    gps.epoch = epoch;
    gps.year = field<uint16_t>(4);
    gps.month = payload[6];
    gps.day = payload[7];
    gps.hour = payload[8];
    gps.minute = payload[9];
    gps.second = payload[10];
    gps.dateValid = (payload[11] & 1) && gps.year >= 2024 && gps.month >= 1 && gps.month <= 12 && gps.day >= 1 && gps.day <= 31;
    gps.timeValid = (payload[11] & 2) && gps.hour < 24 && gps.minute < 60;
    gps.fixType = payload[20];
    gps.fixFlags = payload[21];
    gps.satellites = payload[23];
    gps.longitude = field<int32_t>(24) * 1e-7;
    gps.latitude = field<int32_t>(28) * 1e-7;
    gps.altitudeFt = field<int32_t>(36) * .00328084f;
    gps.horizontalAccuracyM = field<uint32_t>(40) * .001f;
    gps.verticalAccuracyFt = field<uint32_t>(44) * .00328084f;
    gps.valid = (gps.fixType == 2 || gps.fixType == 3) && (payload[21] & 1) && !(payload[78] & 1) &&
                fabs(gps.latitude) <= 90 && fabs(gps.longitude) <= 180;
    gps.knots = field<int32_t>(60) * 0.0019438445f;
    gps.track = field<int32_t>(64) * 1e-5f;
    gps.courseAccuracy = field<uint32_t>(72) * 1e-5f;
    gps.climbFpm = field<int32_t>(56) * -.19685f;  // Down, mm/s.
    gps.speedAccuracyKt = field<uint32_t>(68) * 0.0019438445f;
    gps.pdop = field<uint16_t>(76) * .01f;
    gps.corrected = payload[21] & 2;
    gps.authenticated = field<uint16_t>(78) & 0x4000;
    if (gps.valid)
      gps.position.step(field<int32_t>(28), field<int32_t>(24), gps.knots, gps.track, epoch, gps.horizontalAccuracyM);
    else
      gps.position.lost();
    gps.updated = millis();
    ++gps.packets;
    gps.keepEpoch(ubxReadUs());
  }
  // The second-band signals: GPS L5, Galileo E5a, BeiDou B2a, QZSS L5. NavIC sends only L5,
  // so it never has a second band.
  static bool secondBand(uint8_t gnss, uint8_t sig) {
    switch (gnss) {
      case 0: return sig == 6 || sig == 7;
      case 2: return sig == 3 || sig == 4;
      case 3: return sig == 7 || sig == 8;
      case 5: return sig == 8 || sig == 9;
      default: return false;
    }
  }
  static bool isDual(const CabinGps& gps, uint8_t gnss, uint8_t sv) {
    uint16_t key = uint16_t(gnss << 8 | sv);
    for (unsigned i = 0; i < gps.dualCount; i++)
      if (gps.dualKeys[i] == key) return true;
    return false;
  }
  void acceptSky(CabinGps& gps) {
    unsigned n = payload[5];
    if (length != 8 + 12 * n) return;
    gps.skyCount = 0;
    for (unsigned i = 0; i < n && gps.skyCount < CabinGps::skyCapacity; i++) {
      const uint8_t* b = payload + 8 + 12 * i;
      GpsSatellite& s = gps.sky[gps.skyCount++];
      s.gnss = b[0];
      s.sv = b[1];
      s.cno = b[2];
      s.elevation = int8_t(b[3]);
      s.azimuth = field<int16_t>(12 + 12 * i);
      s.used = b[8] & 8;
      s.dual = s.used && isDual(gps, s.gnss, s.sv);
    }
    gps.skyAt = millis();
  }
  void acceptSignals(CabinGps& gps) {
    unsigned n = payload[5];
    if (length != 8 + 16 * n) return;
    gps.dualCount = 0;
    for (unsigned i = 0; i < n; i++) {
      const uint8_t* b = payload + 8 + 16 * i;
      bool used = field<uint16_t>(18 + 16 * i) & 8;
      if (!used || !secondBand(b[0], b[2]) || isDual(gps, b[0], b[1])) continue;
      if (gps.dualCount < CabinGps::skyCapacity) gps.dualKeys[gps.dualCount++] = uint16_t(b[0] << 8 | b[1]);
    }
    for (unsigned i = 0; i < gps.skyCount; i++)
      gps.sky[i].dual = gps.sky[i].used && isDual(gps, gps.sky[i].gnss, gps.sky[i].sv);
    gps.signalsAt = millis();
  }
  // UBX-CFG-VALGET's answer: the interference monitor's two settings, when both are in it.
  void acceptSettings(CabinGps& gps) {
    int monitor = -1, antenna = -1;
    if (payload[0] != 1 || payload[1]) return;
    for (unsigned at = 4; at + 5 <= length;) {
      uint32_t key = field<uint32_t>(at);
      unsigned size = (key >> 28) & 7;
      size = size <= 2 ? 1 : size == 3 ? 2 : size == 4 ? 4 : 8;
      if (key == 0x1041000d) monitor = payload[at + 4];
      if (key == 0x20410010) antenna = payload[at + 4];
      at += 4 + size;
    }
    if (monitor >= 0 && antenna >= 0) gps.monitorSet = monitor == 1 && antenna == 2 ? 1 : -1;
  }
  // UBX-MON-COMMS: each port's output buffer at its fullest since the last report (%) and the bytes it has
  // sent, and whether any output was dropped for want of room in it. The panel's port is the receiver's
  // UART1.
  void acceptComms(CabinGps& gps) {
    unsigned ports = payload[1];
    if (length < 8 + 40 * ports) return;
    for (unsigned i = 0; i < ports; i++) {
      unsigned at = 8 + 40 * i;
      if (field<uint16_t>(at) != 0x0100) continue;
      gps.txBytes = field<uint32_t>(at + 4);
      gps.txPeak = payload[at + 9];
    }
    if (payload[2] & 2) ++gps.txDropped;
    gps.commsAt = millis();
  }
  void acceptSecurity(CabinGps& gps) {
    gps.jamming = payload[4] & 1 ? (payload[4] >> 1) & 3 : 0;
    gps.spoofing = payload[8] & 1 ? (payload[8] >> 1) & 7 : 0;
    gps.securityAt = millis();
  }
  void receive(uint8_t b, CabinGps& gps) {
    if (parser >= Class && parser <= Payload) {
      ckA += b;
      ckB += ckA;
    }
    switch (parser) {
      case Sync1:
        if (b == 0xb5) parser = Sync2;
        break;
      case Sync2:
        parser = b == 0x62 ? Class : b == 0xb5 ? Sync2 : Sync1;
        ckA = ckB = 0;
        break;
      case Class:
        msgClass = b;
        parser = Id;
        break;
      case Id:
        msgId = b;
        parser = LengthLo;
        break;
      case LengthLo:
        length = b;
        parser = LengthHi;
        break;
      case LengthHi:
        length |= uint16_t(b) << 8;
        used = 0;
        parser = length > capacity ? Sync1 : length ? Payload : CheckA;
        break;
      case Payload:
        payload[used] = b;
        if (++used == length) parser = CheckA;
        break;
      case CheckA:
        if (b != ckA) ++gps.badSums;
        parser = b == ckA ? CheckB : b == 0xb5 ? Sync2 : Sync1;
        break;
      case CheckB:
        if (b != ckB) ++gps.badSums;
        if (b == ckB) {
          ++gps.frames;
          if (msgClass == 5 && length == 2) ++(msgId == 1 ? gps.acks : gps.naks);
        }
        if (b == ckB && msgClass == 1 && msgId == 7 && length == pvtLength) accept(gps);
        if (b == ckB && msgClass == 1 && msgId == 0x35 && length >= 8) acceptSky(gps);
        if (b == ckB && msgClass == 1 && msgId == 0x43 && length >= 8) acceptSignals(gps);
        if (b == ckB && msgClass == 0x27 && msgId == 9 && length == 12) acceptSecurity(gps);
        if (b == ckB && msgClass == 0x0a && msgId == 0x36 && length >= 8) acceptComms(gps);
        if (b == ckB && msgClass == 0x06 && msgId == 0x8b && length >= 8) acceptSettings(gps);
        if (b == ckB && msgClass == 0x0a && msgId == 4 && length >= 40) {
          memcpy(gps.software, payload, 30);
          gps.software[30] = 0;
        }
        parser = b != ckB && b == 0xb5 ? Sync2 : Sync1;
        break;
    }
  }
};

// Counts NMEA sentences whose checksum is right. Bytes read at the wrong baud rate never pass,
// so a sentence means the panel is listening at the receiver's speed.
struct NmeaSniffer {
  uint8_t sum = 0, want = 0, got = 0, length = 0;
  enum : uint8_t { Idle, Body, Hex1, Hex2 } state = Idle;
  static int hex(uint8_t c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
  }
  void receive(uint8_t c, CabinGps& gps) {
    if (c == '$') {
      state = Body, sum = 0, length = 0;
      return;
    }
    switch (state) {
      case Idle: break;
      case Body:
        if (c == '*') state = Hex1;
        else if (c < 32 || c > 126 || ++length > 90) state = Idle;
        else sum ^= c;
        break;
      case Hex1:
        state = hex(c) < 0 ? Idle : Hex2;
        want = uint8_t(hex(c) << 4);
        break;
      case Hex2:
        if (hex(c) >= 0 && uint8_t(want | hex(c)) == sum && length >= 5) ++gps.sentences;
        state = Idle;
        break;
    }
  }
};

// UBX-MON-COMMS asked for: answered with each port's buffers (UbxReceiver::acceptComms).
constexpr uint8_t ubxPollComms[] = {0xb5, 0x62, 0x0a, 0x36, 0, 0, 0x40, 0xca};

// A UBX-CFG-VALSET frame. Each key carries its value size in bits 28-30.
struct UbxSetting {
  uint32_t key, value;
};
inline size_t ubxValset(uint8_t* out, size_t capacity, uint8_t layers, const UbxSetting* settings, size_t count) {
  size_t n = 10;  // Sync, class, id, length, then version, layers and two reserved bytes.
  for (size_t i = 0; i < count; i++) {
    unsigned size = (settings[i].key >> 28) & 7;
    size = size <= 2 ? 1 : size == 3 ? 2 : 4;
    if (n + 4 + size + 2 > capacity) return 0;
    for (unsigned k = 0; k < 4; k++) out[n++] = uint8_t(settings[i].key >> (8 * k));
    for (unsigned k = 0; k < size; k++) out[n++] = uint8_t(settings[i].value >> (8 * k));
  }
  size_t length = n - 6;
  const uint8_t head[] = {0xb5, 0x62, 0x06, 0x8a, uint8_t(length), uint8_t(length >> 8), 0, layers, 0, 0};
  memcpy(out, head, sizeof(head));
  uint8_t a = 0, b = 0;
  for (size_t i = 2; i < n; i++) a += out[i], b += a;
  out[n++] = a;
  out[n++] = b;
  return n;
}
// UBX-CFG-VALGET: what the receiver has some settings at, in the memory it runs from. Answered by the same message
// with each key and its value (UbxReceiver::acceptSettings). 0 if `capacity` is short.
inline size_t ubxValget(uint8_t* out, size_t capacity, const uint32_t* keys, size_t count) {
  size_t length = 4 + 4 * count, n = 6;
  if (length > 255 || capacity < length + 8) return 0;
  const uint8_t head[] = {0xb5, 0x62, 0x06, 0x8b, uint8_t(length), 0};
  memcpy(out, head, sizeof(head));
  for (int i = 0; i < 4; i++) out[n++] = 0;  // Version, layer 0 (RAM), position.
  for (size_t i = 0; i < count; i++)
    for (unsigned k = 0; k < 4; k++) out[n++] = uint8_t(keys[i] >> (8 * k));
  uint8_t a = 0, b = 0;
  for (size_t i = 2; i < n; i++) a += out[i], b += a;
  out[n++] = a;
  out[n++] = b;
  return n;
}
// UBX-MGA-INI-POS_LLH: where the receiver is, to within `accuracyCm` (one standard deviation), for a
// receiver that has lost its own idea of it. The F10's interface description warns that a position
// further out than the accuracy given can make the receiver substantially worse, so it is given
// generously. 28 bytes; 0 if `capacity` is short.
inline size_t ubxInitialPosition(uint8_t* out, size_t capacity, double latitude, double longitude,
                                 int32_t altitudeCm, uint32_t accuracyCm) {
  constexpr size_t length = 20;
  if (capacity < 8 + length) return 0;
  // Sync, class, id, length, then the payload's type (1), its version (0) and two reserved bytes.
  const uint8_t head[] = {0xb5, 0x62, 0x13, 0x40, uint8_t(length), 0, 0x01, 0x00, 0, 0};
  memcpy(out, head, sizeof(head));
  int32_t lat = int32_t(lround(latitude * 1e7)), lon = int32_t(lround(longitude * 1e7));
  memcpy(out + 10, &lat, 4);
  memcpy(out + 14, &lon, 4);
  memcpy(out + 18, &altitudeCm, 4);
  memcpy(out + 22, &accuracyCm, 4);
  uint8_t a = 0, b = 0;
  for (size_t i = 2; i < 6 + length; i++) a += out[i], b += a;
  out[6 + length] = a;
  out[7 + length] = b;
  return 8 + length;
}

// Keys from the u-blox F10 SPG 6.00 interface description (UBX-23002975).
namespace ubxKey {
constexpr uint32_t uart1Baud = 0x40520001, measureMs = 0x30210001, pvtOnUart1 = 0x20910007;
// NMEA out of UART1, on from the factory: at 5 epochs a second, 85 sentences and 5.4 kB a second with no
// satellite in view, nearly half the link at 115200, and more with each satellite listed. On a drive the
// receiver's reports then reached the panel 57 % of the time. The panel reads UBX only.
constexpr uint32_t nmeaOnUart1 = 0x10740002;
constexpr uint32_t dynamicModel = 0x20110021;  // 4 automotive, 7 airborne under 2 g.
constexpr uint32_t interferenceMonitor = 0x1041000d, antenna = 0x20410010;  // Antenna 2: active.
constexpr uint32_t satOnUart1 = 0x20910016, sigOnUart1 = 0x20910346, securityOnUart1 = 0x20910635;
// On, the receiver uses only the GPS satellites SBAS (WAAS) vouches for. The NEO-F10N integration
// manual (UBXDOC-963802114-12193 R05, 3.1.1): once applied, every signal without integrity data is left
// out, Galileo and BeiDou included; it is applied only with integrity for at least five GPS
// satellites. Off by default in the receiver.
constexpr uint32_t sbasIntegrity = 0x10360005;
// AssistNow Autonomous: the receiver extends the broadcast orbits it has seen by itself, for up to
// three days, kept in its battery-backed memory. Off by default.
constexpr uint32_t useAssistAutonomous = 0x10230001;
constexpr uint8_t ram = 1, batteryBacked = 2;
constexpr uint32_t automotive = 4, airborne2g = 7, activeAntenna = 2;
}  // namespace ubxKey

// What the panel asks of the receiver as it goes, beyond the start-up settings (CabinGps.cpp sends it):
// apart from the link, so the desktop checks can try it.
struct ReceiverPlan {
  // The interference monitor's settings, sent only to a receiver that does not have them: setting them starts the
  // monitor again, and after each restart of the panel in a drive the receiver then reported interference for half a
  // minute with the fix as good as before. One that does not say what it has is told after `monitorAnswerMs`.
  static constexpr uint32_t monitorAnswerMs = 2000;
  static bool sendMonitor(int8_t monitorSet, uint32_t sinceAskedMs) {
    return monitorSet < 0 || (!monitorSet && sinceAskedMs >= monitorAnswerMs);
  }
  static constexpr uint32_t integrityAfterMs = 5000;
  static constexpr float aidAboveM = 50000;  // The receiver's own idea of its place is worse than this.
  static constexpr uint32_t aidAccuracyCm = 3000000;  // 30 km: a parked aircraft's, with room to spare.
  uint32_t fixSince = 0;
  bool integrity = false;

  // WAAS integrity, the pilot's setting: only in the air, once a fix has held 5 s, and then until the
  // ground. Never on the ground or driving: in the road test the fix took 147 s and stayed on
  // 4 to 6 satellites for minutes downtown, where a receiver limited to WAAS's GPS satellites would
  // have had fewer still.
  bool wantIntegrity(const CabinGps& gps, uint32_t now) {
    fixSince = gps.hasFix() ? (fixSince ? fixSince : now ? now : 1) : 0;
    if (!gps.wantIntegrity || !gps.airborne || gps.driving)
      integrity = false;
    else if (fixSince && now - fixSince >= integrityAfterMs)
      integrity = true;  // Held through a lost fix: the setting is for the flight.
    return integrity;
  }
  // The dynamic model: a car's when driving, else the airborne one (no 2D fixes in it).
  static uint32_t model(const CabinGps& gps) { return gps.driving ? ubxKey::automotive : ubxKey::airborne2g; }
  // The panel's last known position, to a receiver whose first epoch knows its own no better than 50 km.
  static bool wantsAid(const CabinGps& gps) {
    return gps.aidKnown && !gps.valid && !(gps.horizontalAccuracyM <= aidAboveM) &&
           fabs(gps.aidLatitude) <= 90 && fabs(gps.aidLongitude) <= 180;
  }
};
