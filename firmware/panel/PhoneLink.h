#pragma once
// The phone link: what the panel tells the True Horizon app, and what the app may ask of it
// (docs/systems/phone-link.md). The panel stays the instrument. It streams what it has worked
// out, with the same validity it uses for its own dashes, and carries out the app's commands
// through the functions its own keys call, so the two screens always agree.
//
// Everything here is plain C++ with no radio in it, so the panel, the desktop checks, the replay
// tool and the app's simulated panel all run the same code. Three things happen, on two tasks:
//
//   capture(now)          The drawing loop, once a frame after prepareFrame: copies what the
//                         screens read into the messages.
//   service(now)          The drawing loop: carries out the commands that have arrived, and
//                         reads the next pieces of a file the phone is fetching.
//   receive() and next()  The radio's task (PhoneRadio.cpp): takes a datagram in, and hands the
//                         next one to send. They touch only what capture() left for them.
//
// Everything the panel sends but the pieces of a file and of the ground ends with a signature, put
// on by the radio's task as the datagram leaves (seal, below): a device on the network that
// forges the panel's address can then show the phone nothing. The pieces are held to hashes that
// are themselves signed.
//
// The messages themselves are PhoneWire.h, written by tools/phonelink.py.
#include <stddef.h>
#include <sys/stat.h>

#include "PhoneSign.h"
#include "PhoneWire.h"
#include "Crc32.h"
#include "TerrainCodec.h"

// A random number, from the radio's hardware on the panel. Defined by the sketch and each host.
uint32_t phoneRandom();
// What the panel says its firmware is: when it was built. Off the panel (the web showcase, the
// desktop checks, the app's native library) it says what it is instead, so those builds come out
// the same every time.
#ifndef PHONELINK_BUILD
#ifdef ARDUINO
#define PHONELINK_BUILD __DATE__ " " __TIME__
#else
#define PHONELINK_BUILD "Simulated panel"
#endif
#endif

namespace phonelink {
namespace wire = phonewire;

#if defined(ESP_PLATFORM)
inline portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
struct Guard {
  Guard() { portENTER_CRITICAL(&mux); }
  ~Guard() { portEXIT_CRITICAL(&mux); }
};
#else
struct Guard {
  Guard() {}  // One thread on the desktop and in the app.
  ~Guard() {}
};
#endif

// ---- Pairing ----------------------------------------------------------------------------------
// The panel's own Wi-Fi network for the phone, and the secret that signs commands. All of it is
// made at the first start, kept in the panel's settings, and shown as the code on the Phone
// page. Forgetting the phone makes a new password and secret: the old phone can no longer join.
struct Pairing {
  char id[8];                              // Six hex digits.
  char password[20];                       // 16 characters.
  uint8_t secret[phonesign::keyBytes];
  char phone[24];                          // The phone that last said hello. Empty before one has.
  uint32_t generation;                     // Goes up when the password changes: the radio starts its network again.
};
inline Pairing pairing{};
inline bool pairingStorageError = false;
// What is kept: everything but the generation.
struct StoredPairing {
  char id[8], password[20];
  uint8_t secret[phonesign::keyBytes];
  char phone[24];
};
inline void network(char* out, size_t size) {
  size_t n = strlen(pairing.id);
  snprintf(out, size, "TH-Panel-%s", n >= 4 ? pairing.id + n - 4 : pairing.id);
}
// What the code on the Phone page holds: the network, its password, the secret and the panel's id.
inline void pairingText(char* out, size_t size) {
  char name[24], hex[2 * phonesign::keyBytes + 1];
  network(name, sizeof(name));
  for (size_t i = 0; i < phonesign::keyBytes; i++) snprintf(hex + 2 * i, 3, "%02x", pairing.secret[i]);
  snprintf(out, size, "TH1:%s;%s;%s;%s", name, pairing.password, hex, pairing.id);
}
inline void storePairing() {
  StoredPairing s{};
  memcpy(s.id, pairing.id, sizeof(s.id));
  memcpy(s.password, pairing.password, sizeof(s.password));
  memcpy(s.secret, pairing.secret, sizeof(s.secret));
  memcpy(s.phone, pairing.phone, sizeof(s.phone));
  pairingStorageError = !prefsReady || prefs.putBytes("phone_pair", &s, sizeof(s)) != sizeof(s);
}
// A new password and secret. The id is the panel's and stays.
inline void renewPairing() {
  // No 0, O, 1, l or i: read aloud or typed by hand, none is mistaken for another.
  static const char letters[] = "abcdefghjkmnpqrstuvwxyz23456789";
  Pairing p = pairing;
  if (!p.id[0]) snprintf(p.id, sizeof(p.id), "%06lX", (unsigned long)(phoneRandom() & 0xffffff));
  for (int i = 0; i < 16; i++) p.password[i] = letters[phoneRandom() % (sizeof(letters) - 1)];
  p.password[16] = 0;
  for (size_t i = 0; i < sizeof(p.secret); i += 4) {
    uint32_t r = phoneRandom();
    memcpy(p.secret + i, &r, 4);
  }
  p.phone[0] = 0;
  p.generation++;
  Guard g;
  pairing = p;
}
inline void loadPairing() {
  StoredPairing s{};
  if (prefsReady && prefs.getBytesLength("phone_pair") == sizeof(s) && prefs.getBytes("phone_pair", &s, sizeof(s)) == sizeof(s) &&
      s.id[0] && strlen(s.password) == 16) {
    memcpy(pairing.id, s.id, sizeof(s.id));
    memcpy(pairing.password, s.password, sizeof(s.password));
    memcpy(pairing.secret, s.secret, sizeof(s.secret));
    memcpy(pairing.phone, s.phone, sizeof(s.phone));
    pairing.id[sizeof(pairing.id) - 1] = pairing.phone[sizeof(pairing.phone) - 1] = 0;
    pairing.generation = 1;
    return;
  }
  renewPairing();
  storePairing();
}
// The Phone page's Forget key, after its confirm.
inline void forget() {
  renewPairing();
  storePairing();
}
// For the radio's task: the pairing as it is now.
inline Pairing readPairing() {
  Guard g;
  return pairing;
}

// ---- What the two tasks share -----------------------------------------------------------------
// When each reading was taken, on the panel's clock. The age goes into the message as it is sent.
struct Stamps {
  uint32_t attitude, air, altitude, gps, height, load;
  // When the terrain escape began, when the newest ring left the box, and when a head began to
  // glow. 0: none.
  uint32_t escape, ring, glow;
};
// The attitude straight from its sensor, for the radio's task: the drawing loop turns 17 times a
// second over terrain, the stream goes 50 times a second, and the horizon must not wait for a frame.
struct Pose {
  bool fresh = false;  // Read now, from the aircraft's own sensor.
  float bank = 0, pitch = 0, turnRate = 0, load = 0;
  uint32_t poseAt = 0, turnAt = 0, accelAt = 0;
};
struct Messages {
  wire::Flight flight;
  wire::Nav nav;
  wire::Path path;
  wire::Glide glide;
  wire::Status status;
  wire::AlertDetail alert;
  wire::Procedure procedure;
  wire::Words words;
  Stamps stamps;
  uint32_t capturedAt;
  bool sim;  // The simulator's attitude is the frame's: there is no sensor to read between frames.
};
constexpr int inboxSize = 8, outboxSize = 4;
constexpr uint32_t challengeMs = 2000;
// A file the phone is fetching goes in pieces. The drawing loop reads them from the card into
// `pieces`; the radio's task sends them, one a pass, after everything else that is due.
constexpr int packKinds = 4, pieceRing = 32, wantBits = 128;
constexpr uint32_t pieceBytes = sizeof(wire::Chunk::data);
struct Shared {
  Messages m;
  bool captured = false;
  // What the Pack messages say, as the drawing loop last left them.
  wire::Pack pack[packKinds];
  // The pieces the phone last asked for (the radio's task writes; the drawing loop reads).
  uint8_t wantKind = 0;
  uint32_t wantTag = 0, wantFirst = 0, wantSerial = 0;
  uint8_t want[wantBits / 8] = {};
  // The pack that is open for fetching, and its tag (the drawing loop writes). 255: none.
  uint8_t openKind = 255;
  uint32_t openTag = 0;
  // Pieces read and waiting to go (the drawing loop adds; the radio's task takes).
  wire::Chunk pieces[pieceRing];
  int pieceHead = 0, pieceCount = 0;
  uint32_t pieceSentAt = 0, piecesSent = 0, fetches = 0;
  // The number the next hello must carry, and when it was given (the radio's task only). 0: none.
  uint32_t challenge = 0, challengeAt = 0;
  uint8_t otherVersion = 0;  // The version of the last hello that was not this panel's, and when. 0: none yet.
  uint32_t otherVersionAt = 0;
  wire::Command inbox[inboxSize];
  int inboxHead = 0, inboxCount = 0;
  wire::Ack outbox[outboxSize];
  int outboxHead = 0, outboxCount = 0;
  wire::Ack lastAck{};  // Sent again when its command arrives again.
  uint32_t session = 0, lastCounter = 0, heardAt = 0, helloAt = 0;
  // When the phone last proved itself: a hello welcomed, or a new signed command or Fetch, from the
  // address the stream goes to. A ping is not signed and anyone on the network can send one, so a
  // ping keeps the stream coming and nothing more: only this keeps a pack open.
  uint32_t signedAt = 0, fetchCounter = 0, wantCounter = 0;
  bool phoneNamed = false;  // The phone's name changed: the drawing loop stores it.
  // Counted by the radio's task, read by the Phone page.
  uint32_t sent = 0, received = 0, commands = 0, refused = 0, pings = 0;
  uint32_t longestGapMs = 0, gapWindowAt = 0, gapShownMs = 0;
  uint32_t pingWindowAt = 0, pingsInWindow = 0, pingsPerSecond = 0, flightWindowAt = 0, flightsInWindow = 0, flightsPerSecond = 0;
};
inline Shared* shared = nullptr;
inline Messages* scratch = nullptr;  // The drawing loop's own: filled, then copied across in one go.
namespace packs {
inline bool makeStates();  // The packs' own memory, below.
}
namespace ground {
inline bool make();
}
// False when the panel has no memory for the link. `shared` then stays null, and every entry point
// here does nothing: the sketch does not start the phone's network at all.
inline bool begin() {
  if (shared) return true;
  loadPairing();
  Shared* room = static_cast<Shared*>(psram::take(sizeof(Shared)));
  Messages* messages = static_cast<Messages*>(psram::take(sizeof(Messages)));
  if (!room || !messages || !packs::makeStates() || !ground::make()) {
    free(room);
    free(messages);
    return false;
  }
  new (room) Shared();
  memset(messages, 0, sizeof(Messages));
  scratch = messages;
  shared = room;  // Last: whoever sees it set sees it whole.
  return true;
}
// How long ago `at` was. The two tasks each read the clock for themselves: the drawing loop at the
// top of its pass, the radio's task as each datagram comes. A stamp the radio's task wrote a moment
// after the drawing loop read the clock is in that loop's future, and `now - at` would wrap to 49
// days. It is taken as just now.
inline uint32_t since(uint32_t now, uint32_t at) {
  int32_t ms = int32_t(now - at);
  return ms < 0 ? 0 : uint32_t(ms);
}
// How long the panel keeps streaming after the phone was last heard.
constexpr uint32_t silenceMs = 3000;
inline bool streaming(uint32_t now) {
  return shared && shared->session && shared->heardAt && since(now, shared->heardAt) < silenceMs;
}

// ---- Filling the messages (the drawing loop) --------------------------------------------------
template <size_t N>
inline void put(char (&out)[N], const char* text) {
  memset(out, 0, N);
  if (!text) return;
  size_t n = strlen(text);
  if (n > N - 1) {
    n = N - 1;
    while (n && (uint8_t(text[n]) & 0xC0) == 0x80) n--;  // Never half of a UTF-8 character.
  }
  memcpy(out, text, n);
}
inline uint8_t unit(float v) { return uint8_t(lroundf(fmaxf(0, fminf(1, isfinite(v) ? v : 0)) * 255)); }
inline int32_t e7(double degrees) { return isfinite(degrees) ? int32_t(llround(degrees * 1e7)) : 0; }
inline uint16_t ageOf(uint32_t at, uint32_t now) {
  if (!at) return 65535;
  uint32_t age = since(now, at);  // Stamped by another task a moment after `now` was read: no age.
  return age > 65534 ? 65534 : uint16_t(age);
}
template <class T>
inline void header(T& m, uint8_t type) {
  m.header.magic = wire::magic;
  m.header.version = wire::version;
  m.header.type = type;
  m.header.size = sizeof(T);
}
inline uint8_t alertSerial = 0;
inline const char* alertWas = nullptr;
inline uint8_t alertLevelWas = 0;
// Free internal memory in KB, for the Status message. Set by the sketch; 0 where there is no such thing.
inline uint16_t (*freeKb)() = nullptr;

inline void fillFlight(wire::Flight& f, Stamps& at, uint32_t now) {
  using namespace wire;
  const Shown& s = shown;
  memset(&f, 0, sizeof(f));
  header(f, Type::Flight);
  f.frameMs = now;
  float trueHeading = trueHeadingOf(s);
  float viewFt = terrainAltitudeFt(s);
  bool view = viewPlaced(s) && isfinite(viewFt);
  const PositionKeeper& k = positionKeeper;
  bool wind = k.flying && k.windKnown() && isfinite(k.windKt());
  f.valid = (s.att ? Valid::Attitude : 0) | (s.hdg ? Valid::Heading : 0) | (s.ias ? Valid::Ias : 0) | (s.tas ? Valid::Tas : 0) |
            (s.gs ? Valid::Gs : 0) | (s.trk ? Valid::Track : 0) | (s.alt ? Valid::Altitude : 0) | (s.vs ? Valid::Vs : 0) |
            (s.load ? Valid::Load : 0) | (s.load && s.slip ? Valid::Slip : 0) | (s.turn ? Valid::Turn : 0) |
            (s.position ? Valid::Position : 0) | (s.place ? Valid::Place : 0) | (s.gpsAlt ? Valid::GpsAltitude : 0) |
            (wind ? Valid::Wind : 0) | (s.clock && gps.hasDate() ? Valid::Clock : 0) | (s.course ? Valid::Course : 0) |
            (isfinite(navNow.drift) ? Valid::Drift : 0) | (view ? Valid::View : 0) | (isfinite(trueHeading) ? Valid::TrueHeading : 0) |
            (s.gs && s.vs && s.gsKt >= 20 ? Valid::Marker : 0) | (isfinite(navNow.view) ? Valid::BearingView : 0);
  const FlightChips chips = flightChips(s);
  auto is = [](const char* a, const char* b) { return a && !strcmp(a, b); };
  f.chips = (chips.attitude ? Chip::AttDisagree : 0) | (is(chips.position, "DR") ? Chip::DeadReckoning : 0) |
            (is(chips.position, "NO POSITION") ? Chip::NoPosition : 0) | (is(chips.position, "GPS INTERFERENCE") ? Chip::GpsInterference : 0) |
            (is(chips.sim, "SIM") ? Chip::Sim : 0) | (is(chips.sim, "SIM PAUSED") ? Chip::SimPaused : 0) |
            (is(chips.terrain, "TERRAIN FAIL") ? Chip::TerrainFail : 0) | (is(chips.terrain, "TERRAIN N/A") ? Chip::TerrainNotAvailable : 0) |
            (is(chips.heading, "HDG DISAGREE") ? Chip::HdgDisagree : 0) | (is(chips.heading, "HDG GPS") ? Chip::HdgGps : 0) |
            (is(chips.heading, "HDG COMPASS") ? Chip::HdgCompass : 0) | (chips.inhibit ? Chip::TerrainInhibit : 0) |
            (chips.landing ? Chip::LandingHere : 0) | (chips.driving ? Chip::Driving : 0);
  bool advised = gpsAltitudeCheck.advising() && gpsAltitudeCheck.suggested;
  f.state = (s.sim ? State::Sim : 0) | (s.sim && paused ? State::Paused : 0) | (booting ? State::Booting | State::WaitingAltitude : 0) |
            (k.flying ? State::Flying : 0) | (terrain::warning ? State::TerrainWarning : 0) | (s.laserExpected ? State::LaserExpected : 0) |
            (s.agl.marked ? State::HeightMarked : 0) | (s.agl.closer ? State::HeightCloser : 0) | (s.agl.tiltLimited ? State::TiltLimited : 0) |
            (altitudeSource == ::AltitudeSource::Cabin && altitudeStandIn ? State::CabinStatic : 0) |
            (staticNotice.showing ? State::AltDisagree : 0) | (s.headingMagnetic ? State::HeadingMagnetic : 0) |
            (north.magnetic ? State::NorthMagnetic : 0) | (alerts.terrain != PanelAlerts::Clear ? State::VsCaution : 0) |
            (advised ? State::BaroAdvised : 0);
  // When each reading was taken. The pod's are as the panel received them.
  PodStatus pod = live ? framePod : simSensors.pod;
  at.attitude = cabin.poseAt;
  at.air = pod.receivedAt;
  at.altitude = altitudeSource == ::AltitudeSource::Static ? pod.pressureAt : pressure.at;
  at.gps = gps.updated;
  at.height = s.heightSource == ::HeightSource::Laser ? pod.shotAt : s.heightSource == ::HeightSource::Gps ? gps.updated : 0;
  at.load = cabin.accelAt;

  f.bank = s.bank;
  f.pitch = s.pitch;
  f.bankRate = f.pitchRate = NAN;
  f.turnRate = s.turnRate;
  f.slipDeg = s.slipDeg;
  f.load = s.g;
  f.heading = s.heading;
  f.trueHeading = trueHeading;
  f.headingLegend = int16_t(s.legend);
  f.headingSource = !s.hdg                                         ? HeadingSource::NoHeading
                    : cabinHeading.source == NorthRef::Magnetic    ? (cabinHeading.gps ? HeadingSource::Gps : HeadingSource::Magnetic)
                    : cabinHeading.source == NorthRef::Relative    ? HeadingSource::Relative
                                                                   : HeadingSource::Estimate;
  f.loadRange = uint8_t(loadRange);
  f.turnCueRate = turnCue.rate;
  f.turnFigure = turnCue.figure;
  f.turnPresence = unit(turnCue.presence);
  f.turnStandardLit = unit(turnCue.standardLit);
  f.turnZone = uint8_t(turnCue.zone);
  // The director's notch on the turn cue's scale, as the heading strip draws it (directorTurn).
  DirectorTurn asked = directorTurn(s, turnCue);
  f.turnWanted = asked.wanted;
  f.turnWantedShow = unit(asked.show);
  f.turnFlags = (turnCue.bar ? TurnFlag::Bar : 0) | (turnCue.written ? TurnFlag::Written : 0) | (asked.met ? TurnFlag::Met : 0);
  f.iasKt = s.iasShownKt;  // The figure the panel's tape reads: the app draws the same.
  f.tasKt = s.tasKt;
  // The speed tape's trend bar, as drawSpeedTrend draws it.
  const SpeedTrendBar trend = speedTrendBar(s);
  if (trend.shown) {
    f.valid |= Valid::SpeedTrend;
    f.speedTrendKt = trend.kt;
    f.speedTrendTone = trend.tint.tone;
  }
  // The outside air and where it is from (AirTempFeed, Ahrs.h), and the stand-in the airspeed tape names.
  f.airTemp = (::airTemp.source == ::AirTempSource::Probe     ? AirTemp::Sht41
               : ::airTemp.source == ::AirTempSource::PodChip ? AirTemp::PodBox | (::airTemp.chipLearned ? AirTemp::Corrected : 0)
               : ::airTemp.source == ::AirTempSource::Cabin   ? AirTemp::Cabin | (::airTemp.cabinLearned ? AirTemp::Corrected : 0)
                                                              : 0) |
              (s.tas && airTempStandIn ? AirTemp::StandIn : 0) | (::airTemp.standardDay ? AirTemp::StandardDay : 0);
  // The OAT cell under the speed column, as drawOutsideAir writes it: the figure only for a temperature measured,
  // in amber for a stand-in's.
  if (isfinite(outsideAirShown())) f.airTemp |= AirTemp::Measured | (airTempStandIn ? AirTemp::Amber : 0);
  if (isfinite(outsideAirC)) {
    f.valid |= Valid::OutsideAir;
    f.outsideAirC10 = int16_t(lroundf(constrain(outsideAirC, -99.f, 99.f) * 10));
  }
  if (isfinite(outsideHumidity)) {
    f.valid |= Valid::Humidity;
    f.humidity = uint8_t(lroundf(constrain(outsideHumidity, 0.f, 100.f)));
  }
  f.altFt = s.altFt;
  f.vsFpm = s.vsFpm;
  f.baro = uint16_t(baroSetting);
  f.baroSuggested = advised ? uint16_t(gpsAltitudeCheck.suggested) : 0;
  f.altitudeSource = uint8_t(altitudeSource);
  f.heightSource = uint8_t(s.heightSource);
  f.refRotate = unit(speedRefs.rotate);
  f.refClimb = unit(speedRefs.climb);
  f.refApproach = unit(speedRefs.approach);
  f.fixType = gps.fresh() ? gps.fixType : 0;
  f.satellites = gps.fresh() ? gps.satellites : 0;
  f.placeSource = uint8_t(s.placeSource);
  f.heightFt = float(s.heightFt);
  put(f.iasWord, iasState);
  put(f.heightWord, s.agl.tiltLimited ? "TILT LIM" : s.aglWord);
  f.latitude = e7(s.latitude);
  f.longitude = e7(s.longitude);
  f.placeLatitude = e7(s.placeLatitude);
  f.placeLongitude = e7(s.placeLongitude);
  f.placeUncertaintyNm = s.placeUncertaintyNm;
  f.gpsAltFt = s.gpsAltFt;
  f.gsKt = s.gsKt;
  f.track = s.track;
  f.courseTrue = s.courseTrue;
  f.courseKt = s.courseKt;
  f.year = gps.year;
  f.month = gps.month;
  f.day = gps.day;
  f.hour = uint8_t(s.hour);
  f.minute = uint8_t(s.minute);
  f.second = uint8_t(s.second);
  f.viewLatitude = e7(s.position ? s.latitude : s.placeLatitude);
  f.viewLongitude = e7(s.position ? s.longitude : s.placeLongitude);
  f.viewAltitudeM = view ? viewFt * .3048f : NAN;
  f.windNorthKt = k.windNorthKt;
  f.windEastKt = k.windEastKt;
  f.drift = navNow.drift;
  f.bearingView = navNow.view;

  if (alerts.text != alertWas || uint8_t(alerts.level) != alertLevelWas) {
    alertWas = alerts.text;
    alertLevelWas = uint8_t(alerts.level);
    alertSerial++;
  }
  f.alertLevel = alerts.text ? uint8_t(alerts.level) : 0;
  f.alertTerrain = uint8_t(alerts.terrain);
  f.alertCue = uint8_t(alerts.cue);
  f.alertSerial = alertSerial;
  f.alertAge = alerts.text ? ageOf(alerts.since ? alerts.since : 1, now) : 0;
  put(f.alertText, alerts.text);

  const FlightDirector& d = director;
  f.fdFlags = (d.on ? Fd::On : 0) | (d.valid ? Fd::Valid : 0) | (d.capturing ? Fd::Capturing : 0) | (d.levelChange ? Fd::LevelChange : 0) |
              (tunnelShown() ? Fd::TunnelShown : 0) | (tunnel.inside ? Fd::TunnelInside : 0) | (boxCue.lock.on ? Fd::BoxLock : 0) |
              (guidance.heading.locked ? Fd::HeadingLocked : 0) | (guidance.altitude.locked ? Fd::AltitudeLocked : 0) |
              (guidance.nav.locked ? Fd::NavLocked : 0) | (d.lateralFlashing(now) ? Fd::LateralFlashing : 0) |
              (d.verticalFlashing(now) ? Fd::VerticalFlashing : 0) | (d.escaping() ? Fd::Escaping : 0) |
              (guidance.altitude.active ? Fd::AltitudeActive : 0) | (guidance.heading.active ? Fd::HeadingActive : 0) |
              (d.speedSet() && guidance.speed.locked ? Fd::SpeedLocked : 0);
  f.fdLateral = uint8_t(d.lateral);
  f.fdVertical = uint8_t(d.vertical);
  f.fdEscape = uint8_t(d.escape);
  f.fdEscapeSide = d.escapeSide;
  f.fdPower = uint8_t(guidance.power);
  f.fdPresence = unit(guidance.presence);
  f.boxEscape = unit(boxCue.escape);
  f.boxUrgent = unit(boxCue.urgent);
  f.headingLit = unit(guidance.heading.lit);
  f.altitudeLit = unit(guidance.altitude.lit);
  f.speedLit = unit(d.speedSet() ? guidance.speed.lit : 0);
  // All three held: the link and its moments (HeldCue). Each reading's own green the phone works out from the lits.
  f.heldLinked = unit(targetsHeld.linked);
  f.heldMoments = targetsHeld.moments;
  f.tunnelLit = unit(tunnel.lit);
  f.tunnelShow = unit(tunnel.on ? tunnel.show : 0);
  f.selectedHeading = d.selectedHeading;
  f.selectedAltitude = d.selectedAltitude;
  f.selectedRate = uint16_t(d.selectedRate);
  f.selectedSpeed = d.speedSet() ? uint16_t(lroundf(fmaxf(1, d.selectedSpeed))) : 0;
  f.bankTarget = d.bankTarget;
  f.pitchTarget = d.pitchTarget;
  f.rateTarget = d.rateTarget;
  f.speedTarget = d.speedTarget;
  f.headingCorrection = d.headingCorrection;
  f.escapeHeading = d.escapeHeading;
  f.dockBank = guidance.dock.bank;
  f.dockPitch = guidance.dock.pitch;
  f.heldSeconds = boxCue.held;
  // The box as drawBox draws it: gone in a recovery, green as it is held, drawing in as the marker nears.
  f.boxUpset = unit(boxCue.upset);
  f.boxLit = unit(boxCue.lock.lit);
  f.boxNear = unit(boxCue.nearness());
  f.tunnelRightM = tunnel.latM;
  f.tunnelAboveM = tunnel.vertM;

  // The rings from the box, as drawBox times them, and the glow on a head, as drawHead does. Each is told
  // by when it began, and the radio's task makes that an age as each message leaves (flightAges): the phone
  // draws them at the panel's moments, not a frame of the panel's late.
  at.escape = at.ring = at.glow = 0;
  f.ringKind = Ring::NoRing;
  if (boxCue.escape > 0) {
    // An escape, for as long as the box is in its colour. Timed from when it began, or became the half turn.
    uint32_t began = d.escapeAt ? d.escapeAt : now, age = now - began, phase = age % BoxCue::escapeRingEveryMs;
    at.escape = began ? began : 1;
    // A ring as the escape begins, whatever else; then again and again until the marker is in the box.
    float calling = age < BoxCue::escapeRingEveryMs ? 1 : 1 - boxCue.lock.lit;
    if (phase < BoxCue::escapeRingMs && calling > .02f) {
      f.ringKind = Ring::Escape;
      f.ringShow = unit(calling);
      at.ring = now - phase ? now - phase : 1;
    }
  }
  // A target captured, or an escape flown and over: the one green ring. The newer of the two rings is told.
  if (boxCue.ringAt && since(now, boxCue.ringAt) < BoxCue::greenRingMs && (!at.ring || int32_t(boxCue.ringAt - at.ring) >= 0)) {
    f.ringKind = Ring::Green;
    f.ringShow = 255;
    at.ring = boxCue.ringAt;
  }
  // The glow lasts while e^(-age / 500 ms) is over 0.03: 1.8 s. The head is named for no longer.
  if (editor.flash != NoEditor && editor.flashAt && since(now, editor.flashAt) < 1800) {
    f.headGlow = editor.flash == HeadingEditor ? HeadGlow::Heading : editor.flash == AltitudeEditor ? HeadGlow::Altitude : HeadGlow::Speed;
    at.glow = editor.flashAt;
  }
}
// The ages a Flight message carries, worked out as it leaves: each reading's, and the rings' and the glow's.
inline void flightAges(wire::Flight& f, const Stamps& at, uint32_t now) {
  f.panelMs = now;
  f.ageAttitude = ageOf(at.attitude, now);
  f.ageAir = ageOf(at.air, now);
  f.ageAltitude = ageOf(at.altitude, now);
  f.ageGps = ageOf(at.gps, now);
  f.ageHeight = ageOf(at.height, now);
  f.ageLoad = ageOf(at.load, now);
  f.escapeAge = at.escape ? since(now, at.escape) : 0xffffffffu;
  f.ringAge = ageOf(at.ring, now);
  f.headGlowAge = ageOf(at.glow, now);
}

inline void fillNav(wire::Nav& n, uint32_t now) {
  using namespace wire;
  const Shown& s = shown;
  memset(&n, 0, sizeof(n));
  header(n, Type::Nav);
  n.panelMs = now;
  const NavNow& v = navNow;
  bool eta = leg.active && s.clock && isfinite(v.eteMin);
  n.leg = (leg.active ? Leg::Active : 0) | (leg.direct ? Leg::Direct : 0) | (leg.originPending ? Leg::OriginPending : 0) |
          (v.valid ? Leg::Valid : 0) | (v.stale ? Leg::Stale : 0) | (v.reckoned ? Leg::Reckoned : 0) | (nearest.known ? Leg::NearestKnown : 0) |
          (eta ? Leg::Eta : 0);
  n.planCount = plan.count;
  n.planIndex = leg.active ? leg.planIndex : -1;
  n.variation = north.variation;
  if (leg.active) {
    n.toKind = leg.to.kind;
    put(n.toIdent, leg.to.ident);
    put(n.toName, leg.to.name);
    n.toLatitude = e7(leg.to.latitude);
    n.toLongitude = e7(leg.to.longitude);
    n.fromLatitude = e7(leg.fromLatitude);
    n.fromLongitude = e7(leg.fromLongitude);
    n.lengthNm = leg.lengthNm;
    if (leg.planIndex >= 0 && leg.planIndex + 1 < plan.count) put(n.nextIdent, plan.points[leg.planIndex + 1].ident);
  }
  n.nm = v.nm;
  n.bearing = v.bearing;
  n.turn = v.turn;
  n.eteMin = v.eteMin;
  n.desiredTrack = v.desiredTrack;
  n.crossTrackNm = v.crossTrackNm;
  n.alongNm = v.alongNm;
  if (eta) {
    long seconds = s.hour * 3600L + s.minute * 60L + s.second + lroundf(v.eteMin * 60);
    long minutes = (seconds + 30) / 60 % 1440;
    n.etaHour = uint8_t(minutes / 60);
    n.etaMinute = uint8_t(minutes % 60);
  }
  for (int i = 0; i < plan.count && i < 12; i++) {
    put(n.plan[i].ident, plan.points[i].ident);
    n.plan[i].latitude = e7(plan.points[i].latitude);
    n.plan[i].longitude = e7(plan.points[i].longitude);
  }
  n.nearestNm = n.nearestBearing = n.nearestGlideFt = NAN;
  if (nearest.known) {
    put(n.nearestIdent, nearest.airport.ident);
    n.nearestNm = nearest.nm;
    n.nearestBearing = nearest.bearing;
    n.nearestGlideFt = nearest.glideFt;
  }
  n.approachToGoNm = n.approachTargetFt = n.approachPathFt = n.approachPathFpm = n.approachThresholdNm = NAN;
  if (approachFlown()) {
    const approach::Guidance& g = flown.guide;
    n.approach = Approach::Flown | (g.valid ? Approach::Valid : 0) | (g.onFinal ? Approach::OnFinal : 0) | (g.missed ? Approach::Missed : 0) |
                 (g.belowMinimums ? Approach::BelowMinimums : 0) | (g.holding ? Approach::Holding : 0) |
                 (flown.pathGuided ? Approach::PathGuided : 0) | (approachBelowPath() ? Approach::BelowPath : 0);
    n.approachStep = g.step;
    put(n.approachAirport, flown.airport);
    put(n.approachName, flown.name);
    put(n.approachMinimums, flown.minimums);
    put(n.approachCall, approachCallout(now));
    n.approachToGoNm = g.toGoNm;
    n.approachTargetFt = g.targetAltitudeFt;
    n.approachPathFt = approachPathFt();
    n.approachPathFpm = g.pathFpm;
    n.approachThresholdNm = g.thresholdNm;
  }
  if (airMap && airMap->store && airMap->watch.fade > 0) {
    bool out = airspace::keepOut(airMap->store->records[airMap->watch.entry.record].kind);
    // Shown wherever the panel would show it, whichever page the panel itself is on.
    const glide::Panel& g = *glide::panel;
    bool glideSays = g.notice[0] && now - g.noticeAt < 8000;
    const AirTold& t = airMap->told;
    const airspace::Watch& w = airMap->watch;
    n.airspace = (!alerts.text && !glideSays ? Airspace::Visible : 0) | (out ? Airspace::KeepOut : 0) | (t.close ? Airspace::Close : 0) |
                 (t.in ? Airspace::Inside : 0) | (t.stale ? Airspace::Stale : 0) | Airspace::Told;
    n.airspaceFade = unit(w.fade);
    put(n.airspaceText, airMap->saying);
    // The strip, cell by cell, as the panel has it (airTell): the phone draws the same cells and composes none.
    put(n.airspaceTag, t.tag);
    put(n.airspaceName, t.name);
    put(n.airspaceWhenLabel, t.whenLabel);
    put(n.airspaceWhen, t.when);
    put(n.airspaceTop, t.top);
    put(n.airspaceFloor, t.floor);
    put(n.airspaceLastLabel, t.lastLabel);
    put(n.airspaceLast, t.last);
    // Which airspace it is, for the phone's own outside view, and where the path goes into it: as the
    // panel's view has them (airspaceView), along the path it was found on, the map's or the one flown.
    n.airspaceRecord = w.entry.record;
    const airspace::Entry& f = airMap->found;
    if (w.on && w.stage != airspace::In && f.found && airspace::related(*airMap->store, f.record, w.entry.record)) {
      const airspace::Path& path = page == MapPage ? airMap->path : airMap->toldPath;
      n.airspace |= Airspace::Gate;
      n.airspaceGateLatitude = e7((path.latitude + double(path.cosB) * f.nm / 6e-5) * 1e-6);
      n.airspaceGateLongitude = e7((path.longitude + double(path.sinB) * f.nm / path.kx) * 1e-6);
      n.airspaceGateFt = f.atFt;
    }
  }
  PositionWords words = positionWords(s);
  put(n.positionLine, words.line);
  put(n.positionDetail, words.detail);
}

inline void fillPath(wire::Path& p, uint32_t now) {
  using namespace wire;
  const Shown& s = shown;
  memset(&p, 0, sizeof(p));
  header(p, Type::Path);
  p.panelMs = now;
  p.bornMs = tunnel.bornAt;
  p.halfM = tunnelHalfM;
  p.gapM = tunnelFrameGapM;
  static_assert(int(PathShape::Tunnel) == ShapeTunnel && int(PathShape::Curtain) == ShapeCurtain &&
                    int(PathShape::Level) == ShapeLevel,
                "PathShape");
  p.shape = tunnelShape();
  if (!tunnelShown() || !tunnelNow || tunnelNow->count < 2 || !s.place || !s.alt) return;
  const TunnelPath& t = *tunnelNow;
  // The points are from the aircraft now (tunnel.camE, moved on each frame), so the origin is where it is now:
  // the last fix moved on along the GPS track for the time since it came. The fix alone is up to a fifth of a
  // second old, and each message would put the path that much travel behind where it is.
  double latitude = s.placeLatitude, longitude = s.placeLongitude;
  if (s.placeSource == ::PositionSource::Gps && s.course && isfinite(s.courseKt) && gps.updated) {
    float age = fminf(1, (now - gps.updated) * .001f), m = s.courseKt * .514444f * age,
          c = s.courseTrue * 0.0174532925f;
    latitude += m * cosf(c) / 111320.0;
    longitude += m * sinf(c) / (111320.0 * cos(latitude * 0.017453292519943295));
  }
  // Each point is rounded to the link's half metre and foot by itself, not from wherever the aircraft is, and the
  // origin moved by what that leaves of the aircraft's own place (under a quarter of a metre): a point is then the
  // same in every message, and the path does not shimmer each time it is sent again.
  float camE2 = roundf(tunnel.camE * 2), camN2 = roundf(tunnel.camN * 2), altFt = roundf(s.altFt);
  latitude += (camN2 / 2 - tunnel.camN) / 111320.0;
  longitude += (camE2 / 2 - tunnel.camE) / (111320.0 * cos(latitude * 0.017453292519943295));
  p.originLatitude = e7(latitude);
  p.originLongitude = e7(longitude);
  p.originAltFt = altFt;
  int first = tunnel.idx > 3 ? tunnel.idx - 3 : 0;
  float last = t.p[tunnel.idx < t.count ? tunnel.idx : t.count - 1].s + tunnelAheadM;
  p.startM = t.p[first].s;
  int n = 0;
  auto clamp16 = [](float v) { return int16_t(lroundf(fmaxf(-32767, fminf(32767, v)))); };
  for (int i = first; i < t.count && n < 64 && t.p[i].s <= last + 100; i++, n++) {
    PathPoint& o = p.points[n];
    o.east = clamp16(roundf(t.p[i].e * 2) - camE2);
    o.north = clamp16(roundf(t.p[i].n * 2) - camN2);
    o.up = p.shape == PathShape::Curtain ? 0 : clamp16(roundf(t.p[i].altFt) - altFt);  // The curtain has no height.
    o.track = uint16_t(lroundf(fmodf(t.p[i].track + 360, 360) * 100)) % 36000;
  }
  p.count = uint8_t(n);
}

inline void fillField(wire::GlideField& out, const glide::Field& f, const Waypoint* named) {
  out.nm = f.nm;
  out.bearing = f.bearing;
  out.spareFt = f.spare.ft > -99998 ? f.spare.ft : NAN;
  if (named) {
    put(out.ident, named->ident);
    out.latitude = e7(named->latitude);
    out.longitude = e7(named->longitude);
  } else if (f.airport != glide::noAirport) {
    const navdata::Airport& a = navdata::airports[f.airport];
    char ident[8];
    snprintf(ident, sizeof(ident), "%.6s", a.ident);
    put(out.ident, ident);
    out.latitude = e7(a.latitude);
    out.longitude = e7(a.longitude);
  }
}
inline void fillGlide(wire::Glide& g, uint32_t now) {
  using namespace wire;
  memset(&g, 0, sizeof(g));
  header(g, Type::Glide);
  g.panelMs = now;
  g.noticeAge = 65535;
  g.best[0].spareFt = g.to[0].spareFt = NAN;
  if (!glide::panel || !glide::result) return;
  const glide::Panel& p = *glide::panel;
  const glide::Result& r = *glide::result;
  // The reach, as the newest result has it: the panel eases its own edge only while a page shows it.
  bool area = p.known && r.reach;
  g.flags = (p.known ? GlideFlag::Known : 0) | (p.anyField ? GlideFlag::AnyField : 0) | (p.inReach ? GlideFlag::InReach : 0) |
            (area ? GlideFlag::Area : 0) | (p.active ? GlideFlag::Active : 0) | (p.judged ? GlideFlag::Judged : 0) |
            (p.onSpeed ? GlideFlag::OnSpeed : 0) | (p.noticeCaution ? GlideFlag::NoticeCaution : 0);
  g.centreLatitude = e7(r.latitude);
  g.centreLongitude = e7(r.longitude);
  if (p.known && p.anyField) fillField(g.best[0], p.best, nullptr);
  if (p.active) {
    glide::Field f = p.now;
    if (!p.judged) f.spare.ft = -99999;
    else f.spare.ft = isfinite(p.spareFt) ? p.spareFt : f.spare.ft;
    fillField(g.to[0], f, &p.to);
  }
  if (p.notice[0]) {
    put(g.notice, p.notice);
    g.noticeAge = ageOf(p.noticeAt ? p.noticeAt : 1, now);
  }
  uint16_t offer[glide::Panel::offers];
  int count = glideOffers(p, r, offer);
  for (int i = 0; i < count; i++)
    if (const glide::Field* f = glide::fieldOf(r, offer[i])) fillField(g.offers[g.offerCount++], *f, nullptr);
  if (area)
    for (int i = 0; i < 96 && i < glide::radials; i++) g.reachNm[i] = uint16_t(lroundf(fmaxf(0, fminf(655, r.reachNm[i])) * 100));
}

inline void fillStatus(wire::Status& t, uint32_t now) {
  using namespace wire;
  memset(&t, 0, sizeof(t));
  header(t, Type::Status);
  t.panelMs = now;
  const PodStatus& pod = framePod;
  t.settings = (autoBrightness ? Setting::AutoBrightness : 0) | (showTelemetry ? Setting::Telemetry : 0) |
               (live ? Setting::Live : 0) | (paused ? Setting::Paused : 0) | (tiltSteering ? Setting::TiltSteering : 0) |
               (terrain::fetch ? Setting::Terrain : 0) | (approachpack::pack.open ? Setting::Approaches : 0) |
               (airMap && airMap->store ? Setting::AirspaceStore : 0) | (*pod.paired ? Setting::PodPaired : 0) |
               (pod.fresh() ? Setting::PodFresh : 0) | (booting ? Setting::Booting : 0) | (flight.crashed ? Setting::SimCrashed : 0) |
               (showAirspaceView ? Setting::AirspaceView : 0);
  // The first 16 only: the field has a bit for each of those (PhoneWire.h).
  for (int i = 0; i < simFaultCount && i < 16; i++)
    if (*simFault(i)) t.simFaults |= uint16_t(1u << i);
  static_assert(sizeof(AircraftProfile) == sizeof(t.profile), "the profile is sent whole");
  memcpy(t.profile, &aircraft, sizeof(t.profile));
  t.brightness = uint8_t(brightness);
  t.soundLevel = uint8_t(soundLevel);
  t.podSensors = (pod.has(PodLink::Pressure) ? 1 : 0) | (pod.has(PodLink::Range) ? 2 : 0) | (pod.has(PodLink::Airspeed) ? 4 : 0);
  for (const Check& c : checks) t.checksDone += c.state >= Passed;
  t.podRttMs = uint16_t(pod.rttMs > 65535 ? 65535 : pod.rttMs);
  t.frameRate10 = uint16_t(lroundf(frameRate * 10));
  t.simThrottle = flight.throttle;
  t.uptimeS = now / 1000;
  if (airMap && airMap->store) {
    t.airspaceEffective = airMap->store->effective;
    t.airspaceExpires = airMap->store->expires;
  }
  t.internalFreeKb = freeKb ? freeKb() : 0;
  t.streamHz = uint8_t(shared->flightsPerSecond > 255 ? 255 : shared->flightsPerSecond);
  put(t.panelId, pairing.id);
  put(t.firmware, PHONELINK_BUILD);
  // The profile's name, or its short one where the name is longer than the message holds.
  put(t.aircraftName, strlen(flownAircraft->name) < sizeof(t.aircraftName) ? flownAircraft->name : flownAircraft->shortName);
  put(t.navdataDate, navdata::airportsDate);
  if (approachpack::pack.open) {
    char cycle[9];
    snprintf(cycle, sizeof(cycle), "%.8s", approachpack::pack.header.faaCycle);
    put(t.approachCycle, cycle);
  }
  put(t.podId, pod.paired);
  put(t.podWord, !*pod.paired ? "No pod" : pod.fresh() ? "Receiving" : pod.incompatible ? "Version mismatch" : pod.connected ? "Waiting for data" : "Reconnecting");
  put(t.phoneName, pairing.phone);
}

inline void fillAlert(wire::AlertDetail& a, uint32_t now) {
  memset(&a, 0, sizeof(a));
  header(a, wire::Type::AlertDetail);
  a.panelMs = now;
  a.level = alerts.text ? uint8_t(alerts.level) : 0;
  a.serial = alertSerial;
  put(a.text, alerts.text);
  put(a.detail, alertDetail());
}

inline void fillProcedure(wire::Procedure& p, uint32_t now) {
  using namespace wire;
  memset(&p, 0, sizeof(p));
  header(p, Type::Procedure);
  p.panelMs = now;
  if (!approachFlown()) return;
  const approach::Procedure& proc = flown.flyer.procedure;
  p.step = flown.guide.step;
  int n = 0;
  for (int i = 0; i < proc.count && n < 40; i++) {
    const approach::Step& step = proc.steps[i];
    if (!isfinite(step.x) || !isfinite(step.y)) continue;
    ProcedureStep& o = p.steps[n++];
    double latitude, longitude;
    proc.toEarth(step.x, step.y, latitude, longitude);
    o.latitude = e7(latitude);
    o.longitude = e7(longitude);
    o.altitudeFt = step.altitude1;
    o.flags = (i == proc.finalFix ? ProcedureFlag::Final : 0) | (i == proc.missedPoint ? ProcedureFlag::MissedPoint : 0) |
              (step.missed ? ProcedureFlag::Missed : 0);
    put(o.name, step.fix);
  }
  p.count = uint8_t(n);
}

// What the panel writes on its flight display beyond the figures: the targets' heads, the director's
// line, the navigation bar, the start-up and what the view says with no attitude. Nothing is composed
// here. Each comes from the function the screen itself draws from (speedHead, headingHead,
// altitudeHead, navBarWords and approachBarWords, viewWords, the boot's headline),
// tones and all, so what the phone shows cannot drift from what the panel shows.
static_assert(int(Pending) == wire::CheckState::Pending && int(Working) == wire::CheckState::Working &&
                  int(Passed) == wire::CheckState::Passed && int(Acquiring) == wire::CheckState::Acquiring &&
                  int(Attention) == wire::CheckState::Attention && int(Failed) == wire::CheckState::Failed,
              "CheckState");
static_assert(checkCount == sizeof(wire::Words::bootChecks), "bootChecks");
inline void putHead(wire::Head& out, const HeadWords& h) {
  put(out.label, h.label);
  put(out.value, h.value);
  out.labelTone = h.labelTint.tone;
  out.valueTone = h.valueTint.tone;
}
// The alert list's rows, each by the Chip bit its words are sent as: when it came up, from the alert log the
// panel's list counts its time from (drawAlertList). The simulator's chips are not the list's, and not timed.
inline void putChipSince(wire::Words& w, const FlightChips& c) {
  using namespace wire;
  static const struct {
    uint16_t bit;
    const char* words;
  } named[] = {{Chip::AttDisagree, "ATT DISAGREE"}, {Chip::DeadReckoning, "DR"}, {Chip::NoPosition, "NO POSITION"},
               {Chip::GpsInterference, "GPS INTERFERENCE"}, {Chip::TerrainFail, "TERRAIN FAIL"},
               {Chip::TerrainNotAvailable, "TERRAIN N/A"}, {Chip::HdgDisagree, "HDG DISAGREE"}, {Chip::HdgGps, "HDG GPS"},
               {Chip::HdgCompass, "HDG COMPASS"}, {Chip::TerrainInhibit, "TERRAIN INHIBIT"}, {Chip::LandingHere, "LANDING HERE"}};
  for (const char* row : {c.attitude, c.heading, c.position, c.terrain, c.inhibit, c.landing}) {
    if (!row) continue;
    const AlertEvent* e = alertLog.openOne(row, false);
    for (const auto& n : named)
      if (e && !strcmp(n.words, row)) w.chipSince[__builtin_ctz(n.bit)] = e->onAt;
  }
}
inline uint8_t wordsSerial = 0;
inline uint32_t wordsSum = 0, wordsAt = 0;
constexpr uint32_t wordsEveryMs = 200;  // Composed at most this often, five times a second: it is words, read by eye.
inline void fillWords(wire::Words& w, uint32_t now) {
  using namespace wire;
  const Shown& s = shown;
  memset(&w, 0, sizeof(w));
  header(w, Type::Words);
  uint16_t flags = blackbox::attention ? WordsFlag::Recorder : 0;
  // The bar: the start-up while the panel starts, then navigation or the approach flown.
  if (booting) {
    flags |= WordsFlag::Boot | (bootReadyAt ? WordsFlag::BootReady : 0);
    put(w.bootHeadline, bootHeadline);
    put(w.bootHint, bootHint);
    w.bootTone = bootColour.tone;
    for (int i = 0; i < checkCount; i++) w.bootChecks[i] = uint8_t(checks[i].state);
  } else {
    BarWords b = approachFlown() ? approachBarWords(s) : navBarWords(s, navNow);
    w.barLeft = b.left;
    w.barRight = b.right;
    w.barProgress = unit(b.progress);
    put(w.barLabel, b.label);
    put(w.barTitle, b.title);
    put(w.barWhere, b.where);
    put(w.barWhen, b.when);
    put(w.barMark, b.mark);
    put(w.barText, b.text);
    put(w.barHead, b.head);
    put(w.barLine, b.line);
    put(w.barDetail, b.detail);
    put(w.barFigure, b.figure);
    put(w.barUnit, b.unit);
    put(w.barSideHead, b.sideHead);
    put(w.barSide, b.side);
    put(w.barThen, b.then);
    w.barLabelTone = b.labelTint.tone;
    w.barTitleTone = b.titleTint.tone;
    w.barWhereTone = b.whereTint.tone;
    w.barHeadTone = b.headTint.tone;
    w.barLineTone = b.lineTint.tone;
    w.barDetailTone = b.detailTint.tone;
    w.barFigureTone = b.figureTint.tone;
    w.barSideTone = b.sideTint.tone;
    if (b.minimumsNew) flags |= WordsFlag::MinimumsNew;
    // The nearest few, for the phone's bar to show as many of as fit, composed as the panel draws them.
    w.barNearCount = uint8_t(b.near);
    for (int i = 0; i < b.near && i < 4; i++) {
      const Nearest& a = nearList[i];
      put(w.barNear[i].ident, a.airport.ident);
      put(w.barNear[i].miles, oneFigure(a.nm));
      put(w.barNear[i].bearing, isfinite(a.bearing) ? fmt("%s" DEG "%s", heading3(north.shown(a.bearing)), north.suffix()) : "");
      float r = nearRelative(a);
      w.barNear[i].relative = int16_t(isfinite(r) ? lroundf(r) : 32767);
      w.barNear[i].glide = a.glideFt >= 0;
      w.barNear[i].latitude = int32_t(llround(double(a.airport.latitude) * 1e7));
      w.barNear[i].longitude = int32_t(llround(double(a.airport.longitude) * 1e7));
    }
  }
  // The heads, as drawn. Not while the panel starts: the screen has none yet.
  if (!powerOn.running) {
    bool gliding;
    putHead(w.speedHead[0], speedHead());
    putHead(w.headingHead[0], headingHead());
    putHead(w.altitudeHead[0], altitudeHead(gliding));
    if (trackHeadShown(s)) putHead(w.trackHead[0], trackHead());
    if (gliding) flags |= WordsFlag::Gliding;
  }
  // The GPS chip, as drawGpsChip draws it from gpsChip: its tone, its words, the count and SBAS. Not while the
  // panel starts, when the screen has none.
  if (!powerOn.running) {
    const GpsChip g = gpsChip(s);
    put(w.gpsWords, g.words);
    w.gpsTone = g.tint.tone;
    w.gpsFlags = GpsFlag::Shown | (g.count ? GpsFlag::Count : 0) | (g.sbas ? GpsFlag::Sbas : 0);
    w.gpsCount = uint8_t(gps.satellites);
  }
  // The altimeter card's GPS key (SNS-166): the setting it dials in and what qualifies it, as the card writes them.
  {
    Tint tone;
    put(w.baroGpsWord, gpsCardQualifier(tone));
    w.baroGpsTone = tone.tone;
    w.baroGps = uint16_t(gpsCardSetting());
  }
  putChipSince(w, flightChips(s));
  // With no attitude the view waits while the panel starts, and is the ATTITUDE caution after.
  if (!s.att) {
    ViewWords v = viewWords(s);
    put(w.viewLine, v.line);
    put(w.viewDetail, v.detail);
    w.viewTone = v.tint.tone;
    if (v.waiting) flags |= WordsFlag::ViewWaiting;
    if (v.aligning) flags |= WordsFlag::ViewAligning;
  }
  w.flags = flags;
  // Anything changed: the serial goes up, and the message goes at once (next()).
  uint32_t sum = phonesign::crc32(reinterpret_cast<const uint8_t*>(&w), sizeof(w));
  if (sum != wordsSum) wordsSerial++;
  wordsSum = sum;
  w.serial = wordsSerial;
  w.panelMs = now;
}

// Once a frame, after prepareFrame: everything the phone is told, as the screens read it now.
// Only while a phone is listening, so a panel with no phone spends nothing on it.
inline void capture(uint32_t now) {
  if (!shared || !streaming(now)) return;
  Messages& m = *scratch;
  fillFlight(m.flight, m.stamps, now);
  fillNav(m.nav, now);
  fillPath(m.path, now);
  fillGlide(m.glide, now);
  fillStatus(m.status, now);
  fillAlert(m.alert, now);
  fillProcedure(m.procedure, now);
  if (!wordsAt || since(now, wordsAt) >= wordsEveryMs || !m.words.header.magic) {
    fillWords(m.words, now);
    wordsAt = now ? now : 1;
  }
  m.capturedAt = now;
  m.sim = !live;
  Guard g;
  memcpy(&shared->m, &m, sizeof(m));
  shared->captured = true;
}

// ---- Packs: the card's small files, fetched by the paired phone (the drawing loop) -------------
// The airspace store and the approach pack are built on the owner's computer and copied to the
// card. The owner's phone may fetch them from here, so they need not be carried to it by hand.
// They go to the paired phone only, on the panel's own network, and nowhere else: the licences of
// what they are built from allow the owner's own use and no passing on.
//
// The phone opens a pack with a signed command. The panel refuses in flight. It reads the file
// through once for its length and SHA-256, then answers signed Fetch messages, each naming up to
// 128 pieces of 1024 bytes, with Chunk messages. The phone checks each piece's CRC and the whole
// file's hash, asks again for what did not arrive, and can go on after a break where it stopped:
// the hash names the file, so pieces of two versions are never mixed.
//
// Nothing here may cost the flight stream or the pod link. The file is read a little each pass of
// the drawing loop, pieces go one a pass of the radio's task and after every other message, and
// the moment the aircraft flies the pack is closed.
//
// What the phone goes by is signed. The Pack message that says Ready carries the file's length and
// hash under the pairing secret, with the number the phone put in its PackOpen, so the phone knows
// the panel said it, and said it in answer to this open. The pieces are not signed: each has its
// CRC, and the whole file must give the signed hash before the phone uses it.
inline uint8_t refuse(char* note, size_t size, const char* why) {
  snprintf(note, size, "%s", why);
  return wire::Result::Refused;
}
namespace packs {
// What one pass of the drawing loop may read from the card: 32 KB while the file is read through
// for its hash, 8 pieces (8 KB) while it is served. A pack whose phone has not proved itself for
// this long (Shared::signedAt) is closed; one being read through is first read to its end.
constexpr uint32_t prepareBytesAPass = 32768, idleCloseMs = 30000;
// With no speed known at all, the panel cannot say it is on the ground. For this long after it
// started that is taken as "may be flying": a panel restarted in the air has no airspeed until the
// pod has joined again and no groundspeed until the GPS has a fix. After it, a panel that still
// knows no speed is taken to be on a desk.
constexpr uint32_t settleMs = 30000;
constexpr int piecesAPass = 8;

// Where a pack is, as it is now. `bytes` 0: there is none.
struct Source {
  const char* path = nullptr;
  const uint8_t* memory = nullptr;
  uint32_t bytes = 0;
  const void* identity = nullptr;  // Changes when another file has taken its place.
  uint32_t generation = 0;
  const char* built = nullptr;     // The runway and obstacle tables: when their store was built.
};
// The terrain store's two tables (runways, obstacles), as the platform has them: a file on the card
// or bytes in memory, with the 16-byte header the store's own files carry. Nothing when it has none.
inline Source (*tableSource)(int kind) = nullptr;
inline Source source(int kind) {
  Source s;
  if (kind == wire::PackKind::Runways || kind == wire::PackKind::Obstacles) return tableSource ? tableSource(kind) : s;
  if (kind == wire::PackKind::Airspace) {
    const airspace::Store* store = airspace::store();
    uint32_t bytes = __atomic_load_n(&airspace::image.bytes, __ATOMIC_ACQUIRE);
    if (!store || !bytes) return s;
    s.path = airspace::image.path;
    s.memory = airspace::image.memory;
    s.bytes = bytes;
    s.identity = store;
  } else if (kind == wire::PackKind::Approaches) {
    if (!approachpack::pack.open) return s;
    s.path = approachpack::pack.path;
    s.bytes = approachpack::pack.header.fileSize;
    s.generation = approachpack::closings;
  }
  return s;
}
// Reads a pack for one pass of the drawing loop. The file is opened at the first read and shut at
// the end of the pass: nothing is held open on the card between passes, so a new file sent to the
// card, or the card handed to a computer, finds it free.
struct Reader {
  const Source& s;
  FILE* f = nullptr;
  long at = -1;
  explicit Reader(const Source& source) : s(source) {}
  ~Reader() {
    if (f) fclose(f);
  }
  // `n` bytes from `from`. False when the card would not give them all.
  bool read(uint32_t from, uint8_t* to, uint32_t n) {
    if (uint64_t(from) + n > s.bytes) return false;
    if (s.memory) {
      memcpy(to, s.memory + from, n);
      return true;
    }
    if (!f && !(s.path && (f = fopen(s.path, "rb")))) return false;
    if (at != long(from) && fseek(f, long(from), SEEK_SET)) return false;
    at = fread(to, 1, n, f) == n ? long(from + n) : -1;
    return at >= 0;
  }
};

struct State {
  uint8_t state = wire::PackState::Absent;
  uint32_t bytes = 0, prepared = 0, tag = 0;
  uint8_t hash[32] = {};
  bool hashed = false;         // `hash` is of the file `identity` and `generation` name.
  const void* identity = nullptr;
  uint32_t generation = 0, hashedBytes = 0;
  long stamp = 0;              // The file's time on the card when it was read through.
  phonesign::Sha256 sha;
  char note[40] = "";
  uint32_t opener = 0;         // The `b` of the PackOpen that opened it: goes back in the signed Pack.
};
// Each pack's state, in PSRAM with the rest of the link's memory: made by begin().
inline State* state = nullptr;
inline int open = -1;          // The pack being fetched, or -1.
inline uint32_t openedAt = 0;
inline uint32_t wantSeen = 0;  // The request being answered, and how far through it the reading is.
inline int wantNext = wantBits;
inline uint32_t wantFirstNow = 0;
inline uint8_t* wantNow = nullptr;  // wantBits / 8 bytes, and then the room one pass reads into.
inline uint8_t* scratchBytes = nullptr;

inline uint32_t startedAt = 0;  // The drawing loop's first pass: when the panel started, near enough.
inline uint32_t activeAt = 0;   // When the open pack was opened, or last read through a little further.

inline bool makeStates() {
  if (state) return true;
  State* room = static_cast<State*>(psram::take(sizeof(State) * packKinds));
  if (!room) return false;
  for (int k = 0; k < packKinds; k++) new (room + k) State();
  state = room;
  return true;
}
// Why no pack may be fetched now, or null. The one decision: not in flight, and when the panel
// cannot tell, not yet. In the panel's simulator nothing flies.
inline const char* refusal(uint32_t now) {
  if (!live) return nullptr;
  if (positionKeeper.flying) return "Not while flying";
  bool speedKnown = shown.tas || shown.gs;  // An airspeed from the pod, or a groundspeed from the GPS.
  if (!speedKnown && since(now, startedAt) < settleMs) return "Not yet: the panel has just started";
  return nullptr;
}
inline void clearPieces() {
  Guard g;
  shared->pieceHead = shared->pieceCount = 0;
  shared->openKind = 255;
  shared->openTag = 0;
  shared->wantSerial++;  // Whatever was asked for is no longer wanted.
  wantSeen = shared->wantSerial;
  wantNext = wantBits;
}
inline void close(const char* why, uint32_t now) {
  if (open < 0) return;
  State& p = state[open];
  p.state = why ? uint8_t(wire::PackState::Stopped) : uint8_t(wire::PackState::Present);
  snprintf(p.note, sizeof(p.note), "%s", why ? why : "");
  open = -1;
  clearPieces();
  (void)now;
}
// PackOpen. A Result, and why when refused. `opener` is the command's `b`: the phone's own number
// for this open, which the signed Pack carries back. Its lowest bit asks for the file to be read
// through again even if its hash is known (the phone asks so after a file it fetched did not match).
// For the pack that is already open, and not afresh, it changes the number and nothing else: a
// file half read through goes on from where it is.
inline uint8_t openPack(int kind, uint32_t opener, uint32_t now, char* note, size_t size) {
  if (kind < 0 || kind >= packKinds) return wire::Result::Unknown;
  bool afresh = opener & 1;
  if (const char* why = refusal(now)) return refuse(note, size, why);
  Source s = source(kind);
  static const char* const none[packKinds] = {"No airspace store on the card", "No approach pack on the card", "No runway table on the card",
                                              "No obstacle table on the card"};
  if (!s.bytes) return refuse(note, size, none[kind]);
  // What is sent is the file as the card has it now: its own length, and its time to know it by.
  long stamp = 0;
  if (!s.memory) {
    struct stat st;
    if (stat(s.path, &st) || st.st_size <= 0 || uint64_t(st.st_size) > 0xffffffffu) return refuse(note, size, "The card could not be read");
    s.bytes = uint32_t(st.st_size);
    stamp = long(st.st_mtime);
  }
  if (!wantNow) wantNow = static_cast<uint8_t*>(psram::take(wantBits / 8 + prepareBytesAPass));
  if (!wantNow) return refuse(note, size, "The panel is out of memory");
  scratchBytes = wantNow + wantBits / 8;
  if (open >= 0 && open != kind) close(nullptr, now);
  State& p = state[kind];
  // The same file as was read through before, wholly (its hash is known) or as far as `prepared`
  // (a read broken off by the phone going, taken up where it stopped).
  bool same = !afresh && p.identity == s.identity && p.generation == s.generation && p.stamp == stamp &&
              (p.hashed ? p.hashedBytes == s.bytes : p.prepared > 0 && p.bytes == s.bytes);
  if (!same) {
    p = State{};
    p.identity = s.identity;
    p.generation = s.generation;
    p.stamp = stamp;
  }
  p.bytes = s.bytes;
  p.note[0] = 0;
  p.opener = opener;
  p.state = p.hashed ? uint8_t(wire::PackState::Ready) : uint8_t(wire::PackState::Preparing);
  open = kind;
  openedAt = activeAt = now;
  clearPieces();
  Guard g;
  shared->openKind = p.hashed ? uint8_t(kind) : uint8_t(255);
  shared->openTag = p.tag;
  return wire::Result::Done;
}
inline uint8_t closePack(int kind, uint32_t now) {
  if (kind < 0 || kind >= packKinds) return wire::Result::Unknown;
  if (open == kind) close(nullptr, now);
  if (state[kind].state == wire::PackState::Stopped) state[kind].state = wire::PackState::Present;
  return wire::Result::Done;
}
// What the Pack message of one kind says now.
inline void describe(int kind, uint32_t now, wire::Pack& m) {
  memset(&m, 0, sizeof(m));
  header(m, wire::Type::Pack);
  m.panelMs = now;
  m.kind = uint8_t(kind);
  m.chunkBytes = uint16_t(pieceBytes);
  State& p = state[kind];
  Source s = source(kind);
  if (kind != open && p.state != wire::PackState::Stopped) p.state = s.bytes ? uint8_t(wire::PackState::Present) : uint8_t(wire::PackState::Absent);
  m.state = p.state;
  m.bytes = kind == open ? p.bytes : s.bytes;
  m.prepared = p.prepared;
  if (kind == wire::PackKind::Airspace) {
    if (const airspace::Store* store = airspace::store()) {
      m.effective = store->effective;
      m.expires = store->expires;
    }
  } else if (kind == wire::PackKind::Runways || kind == wire::PackKind::Obstacles) {
    if (s.built) put(m.built, s.built);
  } else if (approachpack::pack.open) {
    char text[17];
    snprintf(text, 9, "%.8s", approachpack::pack.header.faaCycle);
    put(m.cycle, text);
    snprintf(text, 9, "%.8s", approachpack::pack.header.capEdition);
    put(m.edition, text);
    snprintf(text, 17, "%.16s", approachpack::pack.header.built);
    put(m.built, text);
  }
  if (p.state == wire::PackState::Ready) {
    m.tag = p.tag;
    memcpy(m.hash, p.hash, sizeof(m.hash));
    m.opener = p.opener;  // The radio's task signs it as it goes, as it does every Pack (next()).
  }
  put(m.note, p.note);
}
// Each pass of the drawing loop: the open pack is read a little further. With no pack open and no
// phone listening it does nothing. A pack that is open is seen to its end whether or not the phone
// is still there: read through to its hash, then closed when the phone has not proved itself for
// 30 s.
inline void serve(uint32_t now) {
  if (open < 0 && !streaming(now)) return;
  if (open >= 0) {
    State& p = state[open];
    Source s = source(open);
    bool changed = !s.bytes || s.identity != p.identity || s.generation != p.generation;
    s.bytes = p.bytes;  // The file's own length, as it was when opened.
    uint32_t signedAt;
    {
      Guard g;
      signedAt = shared->signedAt;
    }
    if (const char* why = refusal(now))
      close(why, now);
    else if (changed)
      close("The file on the card changed", now);
    else if (since(now, activeAt) > idleCloseMs && since(now, signedAt) > idleCloseMs)
      close(nullptr, now);  // The phone has gone, or stopped asking. It opens the pack again to go on.
    else if (p.state == wire::PackState::Preparing) {
      uint32_t n = p.bytes - p.prepared < prepareBytesAPass ? p.bytes - p.prepared : prepareBytesAPass;
      Reader reader(s);
      if (n && !reader.read(p.prepared, scratchBytes, n))
        close("The card could not be read", now);
      else {
        p.sha.add(scratchBytes, n);
        p.prepared += n;
        activeAt = now;  // Reading it through is the panel's own work: it is not left half done.
        if (p.prepared == p.bytes) {
          p.sha.finish(p.hash);
          memcpy(&p.tag, p.hash, 4);
          p.hashed = true;
          p.hashedBytes = p.bytes;
          p.state = wire::PackState::Ready;
          Guard g;
          shared->openKind = uint8_t(open);
          shared->openTag = p.tag;
        }
      }
    } else if (p.state == wire::PackState::Ready) {
      {
        Guard g;
        if (shared->wantSerial != wantSeen && shared->wantKind == open && shared->wantTag == p.tag) {
          wantSeen = shared->wantSerial;
          wantFirstNow = shared->wantFirst;
          memcpy(wantNow, shared->want, wantBits / 8);
          wantNext = 0;
          shared->pieceHead = shared->pieceCount = 0;  // What was read for the request before is not wanted now.
        }
      }
      uint32_t pieces = (p.bytes + pieceBytes - 1) / pieceBytes;
      Reader reader(s);
      for (int done = 0; done < piecesAPass && wantNext < wantBits; wantNext++) {
        if (!(wantNow[wantNext >> 3] >> (wantNext & 7) & 1)) continue;
        uint32_t index = wantFirstNow + uint32_t(wantNext);
        if (index >= pieces) {
          wantNext = wantBits;
          break;
        }
        int room;
        {
          Guard g;
          room = pieceRing - shared->pieceCount;
        }
        if (!room) break;
        wire::Chunk c{};
        header(c, wire::Type::Chunk);
        c.kind = uint8_t(open);
        c.tag = p.tag;
        c.index = index;
        uint32_t at = index * pieceBytes;
        c.bytes = uint16_t(p.bytes - at < pieceBytes ? p.bytes - at : pieceBytes);
        if (!reader.read(at, c.data, c.bytes)) {
          close("The card could not be read", now);
          break;
        }
        c.crc = phonesign::crc32(c.data, c.bytes);
        Guard g;
        if (shared->wantSerial != wantSeen) break;  // Asked afresh meanwhile: this one is not wanted.
        shared->pieces[(shared->pieceHead + shared->pieceCount++) % pieceRing] = c;
        done++;
      }
    }
  }
  wire::Pack m[packKinds];
  for (int k = 0; k < packKinds; k++) describe(k, now, m[k]);
  Guard g;
  memcpy(shared->pack, m, sizeof(m));
}
}  // namespace packs

// ---- Ground: the terrain store, chunk by chunk, for the phone's outside view ------------------
// The phone keeps its own copy of the ground it needs and asks for what it lacks, nearest and
// coarsest first (docs/systems/phone-link.md, Ground). A Want names up to 16 chunks in order and
// replaces the one before. Each chunk is read from the store, packed (TerrainCodec.h, about four
// times smaller), signed once, and kept in one of a few slots while its pieces go, one a pass of
// the radio's task beside a pack's.
//
// The card's own reader is not for two tasks: on the panel, work() runs on the card's task
// (TerrainCard.h), between the flight display's own reads, which always go first. In flight the
// card is read for the phone at most once every sparingEveryMs, and only while the display has
// asked it for nothing for displayQuietMs: the panel's own ground and look-ahead come first. Off
// the panel (the showcase, the replay tool) the store is a region in memory, and the drawing loop
// calls work() from service().
namespace ground {
constexpr int wantMost = sizeof(wire::Want::items) / sizeof(wire::Want::items[0]);
constexpr int slotCount = 6;   // Packed chunks kept: those being sent, and the next few.
constexpr int aheadMost = 2;   // Read and packed ahead of the radio, at most.
// While sparing: a chunk read from the card at most every sparingEveryMs, and one made at all (from
// the display's cache, which costs the core and not the card) every heldEveryMs.
constexpr uint32_t sparingEveryMs = 1500, heldEveryMs = 250, displayQuietMs = 500, storeEveryMs = 2000;
constexpr uint8_t onCardOnly = 255;  // read(): the chunk is not to hand, and the card may not be read now.
constexpr uint32_t pieceData = sizeof(wire::GroundPiece::data);
constexpr uint32_t piecesMost = (terraincodec::maxBytes + pieceData - 1) / pieceData;
static_assert(piecesMost <= 255, "a chunk's pieces are counted in a byte");

// What the platform says of its store. Filled on the drawing loop.
struct StoreInfo {
  uint32_t tag = 0;
  uint8_t state = wire::StoreState::NoStore;
  uint8_t levels = 0;
  bool sealed = false;
  float base = 0;
  uint32_t tiles = 0;
  char built[16] = "";
};
// The platform's: its store as it is now, and one chunk of it into `out` (65,536 heights), as a
// GroundKind: Heights, Water or Failed, or onCardOnly when it would have to read the card and
// `cardToo` is false. `card` is set when it came from the card itself; `sum` to the heights'
// CRC-32 when the store's own sums gave it (a sealed store), else 0.
inline StoreInfo (*describe)() = nullptr;
inline uint8_t (*read)(int level, long row, long col, int16_t* out, bool cardToo, bool& card, uint32_t& sum) = nullptr;
// The platform's, when the flight display shares the store's reader: true when the display has
// asked for a chunk meanwhile. A chunk read for the phone is then put aside, and packed after.
inline bool (*displayWaiting)() = nullptr;
// Set on a platform whose drawing loop is the store's only reader: service() does the work.
inline bool inService = false;

struct Slot {
  uint8_t state = 0;  // 0 free, 1 being filled, 2 ready.
  uint8_t level = 0, kind = 0, sending = 0;
  uint16_t row = 0, col = 0;
  uint32_t store = 0, total = 0, sum = 0, usedAt = 0;
  // The SHA-256 of what is sent, worked out as it is made; the signature is made from it as it is
  // sent, under the pairing as it is then (macKey names it), so a phone paired afresh is not sent
  // a chunk signed for the one before.
  uint8_t sha[32] = {};
  uint8_t mac[8] = {};
  uint32_t macKey = 0;
  uint8_t* data = nullptr;  // terraincodec::maxBytes, in PSRAM.
};
struct Item {
  wire::Wanted w;
  uint16_t next = 0;  // The radio's task: the next piece to look at.
  bool done = false;  // Every piece of it sent (or none to send).
};
struct State {
  // The radio's task writes the list; the work and the radio's task read it. All under the Guard.
  Item item[wantMost];
  int count = 0;
  uint32_t serial = 0, store = 0;
  uint32_t live = 0;  // The tag of the store as the drawing loop last found it Ready; 0 with none.
  Slot slot[slotCount];
  uint32_t served = 0, cardReads = 0, lastCardAt = 0, lastMadeAt = 0;
  // The drawing loop's: the Store message, for the radio's task to send.
  wire::GroundStore message{};
  bool described = false;
  int16_t* raw = nullptr;   // One chunk of heights, and room for the codec: PSRAM.
  int16_t* half = nullptr;
  bool noMemory = false;
  uint32_t noMemoryAt = 0;
  // A chunk read into `raw` and put aside because the display asked the card for one meanwhile:
  // packed at the next turn if it is still wanted, not read again.
  struct Parked {
    bool is = false;
    uint8_t level = 0, kind = 0;
    uint16_t row = 0, col = 0;
    uint32_t store = 0, sum = 0;
  } parked;
  // Perhaps in flight (packs::refusal), as the drawing loop last found: the card is spared. Until
  // it has looked, spared.
  bool sparing = true;
};
inline State* state = nullptr;
inline uint32_t clock = 0;

inline bool make() {
  if (state) return true;
  State* s = static_cast<State*>(psram::take(sizeof(State)));
  if (!s) return false;
  new (s) State();
  state = s;
  return true;
}
// The memory for the chunks themselves, about 1 MB of PSRAM, taken when the phone first asks.
inline bool room() {
  State& s = *state;
  if (s.raw) return true;
  // Tried again a minute after it failed: the memory may have come free.
  if (s.noMemory && millis() - s.noMemoryAt < 60000) return false;
  s.noMemory = false;
  s.raw = static_cast<int16_t*>(psram::take(terraincodec::rawBytes));
  s.half = static_cast<int16_t*>(psram::take(terraincodec::rawBytes));
  bool all = s.raw && s.half;
  for (Slot& slot : s.slot) all = all && (slot.data = static_cast<uint8_t*>(psram::take(terraincodec::maxBytes)));
  if (!all) {
    free(s.raw);
    free(s.half);
    s.raw = s.half = nullptr;
    for (Slot& slot : s.slot) free(slot.data), slot.data = nullptr;
    s.noMemory = true;
    s.noMemoryAt = millis();
  }
  return all;
}
inline bool same(const Slot& a, const wire::Wanted& w) {
  return a.state && a.level == w.level && a.row == w.row && a.col == w.col;
}
inline uint32_t piecesOf(const Slot& a) {
  return a.kind == wire::GroundKind::Heights ? (a.total + pieceData - 1) / pieceData : 1;
}
// The largest row and column a level can have: 180 and 360 degrees of its samples, in chunks.
inline bool onEarth(const wire::Wanted& w, float base) {
  if (w.level >= terrain::levels || base <= 0) return false;
  double perChunk = base * double(1 << w.level) * 256 / 3600;
  return w.row < long(ceil(180 / perChunk)) && w.col < long(ceil(360 / perChunk));
}
// The chunk's signature: the HMAC under the pairing secret, cut to 8 bytes, of 60 bytes: "THG1",
// its level and kind and two zeroes, its row and column (u16), the store's tag, the packed length
// and the heights' CRC-32 (u32), the SHA-256 of the packed bytes, and four zeroes. All little-endian.
inline void hashChunk(Slot& a) {
  phonesign::Sha256 sha;
  if (a.total) sha.add(a.data, a.total);
  sha.finish(a.sha);
  a.macKey = 0;
}
inline void signChunk(Slot& a, const uint8_t* secret) {
  uint8_t text[60] = {'T', 'H', 'G', '1', a.level, a.kind, 0, 0};
  memcpy(text + 8, &a.row, 2);
  memcpy(text + 10, &a.col, 2);
  memcpy(text + 12, &a.store, 4);
  memcpy(text + 16, &a.total, 4);
  memcpy(text + 20, &a.sum, 4);
  memcpy(text + 24, a.sha, 32);
  memcpy(text + 56, "\0\0\0\0", 4);
  phonesign::sign(secret, text, sizeof(text), a.mac);
}

// What work() did: nothing to do, a chunk made, or chunks wanted that must wait (for the radio
// to send what is made, or for the card to be free to read in flight).
enum Work { Idle, Made, Waiting };
// The work: reads and packs the next chunk the phone wants and no slot holds. `displayQuiet`: the
// flight display has asked the card for nothing lately.
inline Work work(uint32_t now, bool displayQuiet) {
  if (!state || !read || !describe) return Idle;
  State& s = *state;
  bool sparing = __atomic_load_n(&s.sparing, __ATOMIC_ACQUIRE);
  wire::Wanted want[wantMost];
  bool done[wantMost];
  int count;
  uint32_t serial, store;
  {
    Guard g;
    count = s.count;
    serial = s.serial;
    store = s.store;
    for (int i = 0; i < count; i++) want[i] = s.item[i].w, done[i] = s.item[i].done;
  }
  if (!count) return Idle;
  StoreInfo info = describe();
  if (info.state != wire::StoreState::Ready || store != info.tag || !room()) return Idle;
  // The chunks to make, in the list's order: those not sent whole and held by no slot. No more
  // than aheadMost are made before the radio has sent them, so a list the phone changes costs little.
  int ahead = 0, todo[wantMost], todoCount = 0;
  {
    Guard g;
    for (int i = 0; i < count; i++) {
      bool held = false;
      for (Slot& a : s.slot)
        if (same(a, want[i]) && a.store == store) held = true, a.usedAt = ++clock;
      if (done[i]) continue;
      if (held) ahead++;
      else todo[todoCount++] = i;
    }
  }
  if (!todoCount) return Idle;
  if (ahead >= aheadMost) return Waiting;
  if (sparing && s.lastMadeAt && now - s.lastMadeAt < heldEveryMs) return Waiting;
  bool cardToo = !sparing || (displayQuiet && (!s.lastCardAt || now - s.lastCardAt >= sparingEveryMs));
  // One put aside and still wanted goes first: it has been read.
  for (int t = 0; t < todoCount && s.parked.is; t++) {
    const wire::Wanted& w = want[todo[t]];
    if (s.parked.level == w.level && s.parked.row == w.row && s.parked.col == w.col && s.parked.store == store) {
      int first = todo[0];
      todo[0] = todo[t], todo[t] = first;
      break;
    }
  }
  // A slot nobody is sending from, holding nothing still to send: the free first, then the least
  // lately wanted.
  Slot* victim = nullptr;
  {
    Guard g;
    if (s.serial != serial) return Made;  // A new list meanwhile: look again at once.
    for (Slot& a : s.slot) {
      if (a.state == 1 || a.sending) continue;
      bool listed = false;
      for (int i = 0; i < count; i++) listed |= !done[i] && same(a, want[i]) && a.store == store;
      if (listed && a.state) continue;
      if (!victim || !a.state || (victim->state && a.usedAt < victim->usedAt)) victim = &a;
    }
    if (!victim) return Waiting;
    victim->state = 1;
    victim->store = store;
  }
  Slot& a = *victim;
  // The first that can be had now: in flight, one that needs the card when the card is not to be
  // read does not hold up the next, which the display's cache may have.
  uint8_t kind = onCardOnly;
  bool card = false;
  uint32_t sum = 0;
  const wire::Wanted* w = nullptr;
  for (int t = 0; t < todoCount && kind == onCardOnly; t++) {
    w = &want[todo[t]];
    bool parked = s.parked.is && s.parked.level == w->level && s.parked.row == w->row && s.parked.col == w->col && s.parked.store == store;
    if (parked) {
      kind = s.parked.kind, sum = s.parked.sum;
    } else if (!onEarth(*w, info.base) || w->level >= info.levels) {
      kind = wire::GroundKind::Refused;
    } else {
      s.parked.is = false;  // `raw` is read over.
      kind = read(w->level, w->row, w->col, s.raw, cardToo, card, sum);
    }
    s.parked.is = false;
  }
  if (kind == onCardOnly) {
    Guard g;
    a.state = 0;
    return Waiting;
  }
  if (card) s.cardReads++, s.lastCardAt = now ? now : 1;
  // The display has asked meanwhile: it goes first, and this waits beside the codec, read.
  if (kind == wire::GroundKind::Heights && displayWaiting && displayWaiting()) {
    s.parked = {true, w->level, kind, w->row, w->col, store, sum};
    Guard g;
    a.state = 0;
    return Waiting;
  }
  a.level = w->level;
  a.row = w->row;
  a.col = w->col;
  a.kind = kind;
  a.total = a.sum = 0;
  if (kind == wire::GroundKind::Heights) {
    a.sum = sum ? sum : checksum32(s.raw, terraincodec::rawBytes);
    a.total = uint32_t(terraincodec::encode(s.raw, a.data, s.half));
  }
  hashChunk(a);
  Guard g;
  a.usedAt = ++clock;
  a.state = 2;
  s.lastMadeAt = now ? now : 1;
  return Made;
}

// The phone's Want, on the radio's task, already checked.
inline void take(const wire::Want& m) {
  if (!state) return;
  State& s = *state;
  Guard g;
  int n = m.count < wantMost ? m.count : wantMost;
  // What was being sent of a chunk still wanted goes on from where it was: the list is asked
  // again every second, and its first chunk must not start over each time. A chunk sent whole and
  // asked for again is sent again: its pieces were lost on the way.
  Item kept[wantMost];
  int keptCount = s.count;
  for (int i = 0; i < keptCount; i++) kept[i] = s.item[i];
  for (int i = 0; i < n; i++) {
    Item it;
    it.w = m.items[i];
    for (int j = 0; j < keptCount; j++)
      if (kept[j].w.level == it.w.level && kept[j].w.row == it.w.row && kept[j].w.col == it.w.col && kept[j].w.first == it.w.first &&
          !memcmp(kept[j].w.mask, it.w.mask, 8) && m.store == s.store && !kept[j].done)
        it.next = kept[j].next;
    s.item[i] = it;
  }
  s.count = n;
  s.store = m.store;
  s.serial++;
}
// Forgets the list: the phone has gone.
inline void clear() {
  if (!state) return;
  Guard g;
  state->count = 0;
  state->serial++;
}
// Each pass of the drawing loop: what the Store message says now, and on a host the work too.
inline void service(uint32_t now) {
  if (!state || !describe) return;
  State& s = *state;
  if (!streaming(now) && s.count) clear();
  StoreInfo info = describe();
  bool sparing = packs::refusal(now) != nullptr;
  __atomic_store_n(&s.sparing, sparing, __ATOMIC_RELEASE);
  {
    // Another store, or none: what was packed from the last is never sent.
    uint32_t live = info.state == wire::StoreState::Ready && !s.noMemory ? info.tag : 0;
    Guard g;
    if (live != s.live) {
      s.live = live;
      for (Slot& a : s.slot)
        if (a.state == 2 && a.store != live) a.state = 0;
    }
  }
  wire::GroundStore m{};
  header(m, wire::Type::GroundStore);
  m.panelMs = now;
  m.tag = info.tag;
  m.state = s.noMemory && info.state == wire::StoreState::Ready ? uint8_t(wire::StoreState::NoStore) : info.state;
  m.levels = info.levels;
  m.flags = uint8_t((info.sealed ? wire::StoreFlag::Sealed : 0) | (sparing ? wire::StoreFlag::Sparing : 0));
  m.base = info.base;
  m.tiles = info.tiles;
  put(m.built, info.built);
  m.everyMs = sparing ? uint16_t(sparingEveryMs) : 0;
  {
    Guard g;
    int waiting = 0;
    for (int i = 0; i < s.count; i++) waiting += !s.item[i].done;
    m.waiting = uint16_t(waiting);
    m.served = s.served;
    m.cardReads = s.cardReads;
    s.message = m;
    s.described = true;
  }
  if (inService && streaming(now))
    for (int i = 0; i < aheadMost && work(now, true) == Made; i++) {
    }
}
// The radio's task: the next piece to send, into `out` (the datagram itself). False when none is ready.
inline bool nextPiece(wire::GroundPiece& out) {
  if (!state) return false;
  State& s = *state;
  Slot* from = nullptr;
  uint32_t index = 0;
  {
    Guard g;
    for (int i = 0; i < s.count && !from; i++) {
      Item& it = s.item[i];
      if (it.done) continue;
      Slot* a = nullptr;
      if (s.store != s.live) break;
      for (Slot& each : s.slot)
        if (each.state == 2 && same(each, it.w) && each.store == s.store) a = &each;
      if (!a) continue;  // Not read yet: the next one may be.
      uint32_t pieces = piecesOf(*a);
      uint32_t p = it.next > it.w.first ? it.next : it.w.first;
      bool all = !memcmp(it.w.mask, "\0\0\0\0\0\0\0\0", 8);
      while (p < pieces && !all) {
        uint32_t bit = p - it.w.first;
        if (bit < 64 && (it.w.mask[bit >> 3] >> (bit & 7) & 1)) break;
        if (bit >= 64) p = pieces;  // Past what the mask names.
        else p++;
      }
      if (p >= pieces) {
        it.done = true;
        s.served++;
        continue;
      }
      it.next = uint16_t(p + 1);
      if (it.next >= pieces) it.done = true, s.served++;
      a->sending++;
      a->usedAt = ++clock;
      from = a;
      index = p;
    }
  }
  if (!from) return false;
  Slot& a = *from;
  memset(&out, 0, offsetof(wire::GroundPiece, data));
  header(out, wire::Type::GroundPiece);
  out.level = a.level;
  out.kind = a.kind;
  out.index = uint8_t(index);
  out.pieces = uint8_t(piecesOf(a));
  out.row = a.row;
  out.col = a.col;
  out.store = a.store;
  out.total = a.total;
  out.sum = a.sum;
  uint32_t at = index * pieceData;
  out.bytes = uint16_t(a.total > at ? (a.total - at < pieceData ? a.total - at : pieceData) : 0);
  if (out.bytes) memcpy(out.data, a.data + at, out.bytes);
  memset(out.data + out.bytes, 0, pieceData - out.bytes);  // Nothing of an earlier datagram goes with it.
  out.crc = checksum32(out.data, out.bytes);
  // Signed as it goes, under the pairing as it is now: only this task signs a slot.
  Pairing p = readPairing();
  uint32_t key = checksum32(p.secret, sizeof(p.secret)) | 1;
  if (a.macKey != key) signChunk(a, p.secret), a.macKey = key;
  memcpy(out.mac, a.mac, sizeof(out.mac));
  Guard g;
  a.sending--;
  // A chunk the card could not give is not kept: asked for again, it is read again.
  if (a.kind == wire::GroundKind::Failed && !a.sending) a.state = 0;
  return true;
}
}  // namespace ground

// ---- Commands (the drawing loop) --------------------------------------------------------------
// The waypoint a command names: looked up in the panel's own database by its identifier, kind and
// place, so the phone can only send the panel somewhere the panel knows. A plain point is taken as
// given.
inline bool resolve(const wire::Command& c, int kind, Waypoint& out) {
  if (!isfinite(c.latitude) || !isfinite(c.longitude) || fabs(c.latitude) > 90 || fabs(c.longitude) > 180) return false;
  if (kind == UserPoint) {
    out = coordinateWaypoint(c.latitude, c.longitude);
    return true;
  }
  char ident[sizeof(c.text) + 1];
  snprintf(ident, sizeof(ident), "%.*s", int(sizeof(c.text)), c.text);
  if (!ident[0]) return false;
  SearchHit hits[24];
  unsigned n = searchWaypoints(ident, hits, 24, true, c.latitude, c.longitude);
  for (unsigned i = 0; i < n; i++) {
    if (hits[i].kind != kind) continue;
    Waypoint w = hitWaypoint(hits[i]);
    if (strcmp(w.ident, ident) || roughNm(c.latitude, c.longitude, w.latitude, w.longitude) > 2) continue;
    out = w;
    return true;
  }
  return false;
}
// One command, done as the panel's own key would do it. Returns a Result, and why when refused.
inline uint8_t execute(const wire::Command& c, char* note, size_t size, uint32_t now) {
  using namespace wire;
  note[0] = 0;
  auto no = [&](const char* why) { return refuse(note, size, why); };
  // What a key on the panel does first: a pending "Confirm ..." is withdrawn, the menu closes.
  switch (c.command) {
    case Cmd::SetBaro:
      if (c.a < minBaro || c.a > maxBaro) return no("Outside 25.00 to 35.00");
      setBaro(c.a);
      storeBaro();
      return Result::Done;
    case Cmd::SetHeading:
      if (!isfinite(c.x)) return no("No heading given");
      changeHeading(fmodf(fmodf(c.x, 360) + 360, 360));
      return Result::Done;
    case Cmd::SetAltitude:
      changeAltitude(float(c.a));
      return Result::Done;
    case Cmd::SetSpeed:
      if (c.a <= 0 || c.a > 400) return no("Outside 1 to 400 kt");
      changeSpeed(float(c.a));
      return Result::Done;
    case Cmd::Clear:
      if (c.a < 0 || c.a > 2) return Result::Unknown;
      clearTarget(c.a == 0 ? HeadingEditor : c.a == 1 ? AltitudeEditor : SpeedEditor);
      return Result::Done;
    case Cmd::SetRate: {
      director.levelChange = c.a == 0;
      if (c.a > 0) director.setRate(c.a);
      FdInputs in = directorInputs();
      if ((director.vertical == FlightDirector::VerticalSpeed || director.vertical == FlightDirector::LevelChange) && isfinite(in.altitudeFt))
        director.aim(in.altitudeFt);
      return Result::Done;
    }
    case Cmd::Pick: {
      if (c.a < 0 || c.a > int(PickSpeedBestRate)) return Result::Unknown;
      if (c.a == PickSpeedBestRate && !isfinite(aircraft.vyKt)) return no("No VY in the profile");
      if ((c.a == PickWaypoint || c.a == PickFollowLeg) && !leg.active) return no("No leg to follow");
      if (c.a == PickSpeedHere && !shown.ias) return no("No airspeed");
      ::Pick p{};
      p.kind = PickKind(c.a);
      applyPick(p);
      return Result::Done;
    }
    case Cmd::DirectTo: {
      Waypoint w;
      if (!resolve(c, c.a, w)) return no("Not in the panel's database");
      flyDirect(w, -1);
      recentCount = rememberWaypoint(recents, recentCount, recentCapacity, w);
      storeRecents();
      return Result::Done;
    }
    case Cmd::EndRoute:
      leg = ActiveLeg{};
      return Result::Done;
    case Cmd::FlyApproach: {
      char ident[sizeof(c.text) + 1];
      snprintf(ident, sizeof(ident), "%.*s", int(sizeof(c.text)), c.text);
      if (!approachpack::pack.open) return no("No approach data on the card");
      int index = approachpack::find(ident);
      if (index < 0 || !browse(index)) return no("No approaches for it on the card");
      if (c.a < 0 || c.a >= int(browsed.block->approaches) || !flyable(browsed, unsigned(c.a))) return no("That approach cannot be flown");
      const approachpack::Approach& p = browsed.approaches[c.a];
      // The phone's own copy of the pack may be another cycle's: the course must be the same approach's.
      if (isfinite(c.x) && fabsf(remainderf(c.x - p.finalCourse10 * .1f, 360)) > .5f) return no("The phone's approach data differs");
      int join = c.b >= 0 && c.b < joinChoices(p) ? c.b : defaultJoin(browsed, p);
      if (!flyApproach(unsigned(c.a), join)) return no(shown.placeSource == PositionSource::None ? "No position yet" : "That approach cannot be flown");
      return Result::Done;
    }
    case Cmd::GoAround:
      if (!approachFlown()) return no("No approach is flown");
      goAroundApproach();
      return Result::Done;
    case Cmd::StopApproach:
      if (!approachFlown()) return no("No approach is flown");
      stopApproach();
      return Result::Done;
    case Cmd::GlideTo: {
      Waypoint w;
      if (!resolve(c, AirportPoint, w)) return no("Not in the panel's database");
      glideTo(w);
      return Result::Done;
    }
    case Cmd::EndGlide:
      if (!glide::panel->active) return no("No glide is declared");
      endGlide(true);
      return Result::Done;
    case Cmd::Simulator:
      // Not from the phone in flight: the simulator takes the instrument off the aircraft's sensors.
      if (c.a && live && positionKeeper.flying) return no("Not while flying");
      if (bool(c.a) == live) act(c.a ? UseSim : UseLive, 0);
      return Result::Done;
    case Cmd::SimPause:
      if (live) return no("Not in the simulator");
      paused = c.a != 0;
      return Result::Done;
    case Cmd::SimReset:
      if (live) return no("Not in the simulator");
      act(c.a ? HighReset : LowReset, 0);
      return Result::Done;
    case Cmd::SimThrottle:
      if (live) return no("Not in the simulator");
      if (!isfinite(c.x)) return no("No power given");
      flight.throttle = constrain(c.x, 0.f, 1.f);
      return Result::Done;
    case Cmd::SimSteer:
      if (live) return no("Not in the simulator");
      if (!isfinite(c.x) || !isfinite(c.y)) return no("No attitude given");
      tiltSteering = false;
      flight.commandBank = constrain(c.x, -65.f, 65.f);
      flight.commandPitch = constrain(c.y, -32.f, 32.f);
      return Result::Done;
    case Cmd::SimFault: {
      bool* fault = simFault(c.a);
      if (!fault) return Result::Unknown;
      *fault = c.b != 0;
      return Result::Done;
    }
    case Cmd::SimPlace: {
      if (live) return no("Not in the simulator");
      Waypoint w;
      if (!resolve(c, c.b, w)) return no("Not in the panel's database");
      if (c.a == 1 && w.kind != AirportPoint) return no("Not an aerodrome");
      if (c.a == 1) startNear(w);
      else jumpTo(w);
      return Result::Done;
    }
    case Cmd::Brightness:
      if (c.a == 0) act(ToggleAutoBrightness, 0);
      else act(c.a < 0 ? Dimmer : Brighter, 0);
      return Result::Done;
    case Cmd::Sound:
      stepSound(constrain(c.a, 0, int(soundLevels) - 1) - int(soundLevel));
      return Result::Done;
    case Cmd::ShowTelemetry:
      if (bool(c.a) != showTelemetry) act(ToggleTelemetry, 0);
      return Result::Done;
    case Cmd::ShowRibbon:  // Retired: the course ribbon is gone.
      return Result::Unknown;
    case Cmd::MarkLog:
      blackbox::mark();
      return Result::Done;
    case Cmd::PackOpen:
      return packs::openPack(c.a, uint32_t(c.b), now, note, size);
    case Cmd::PackClose:
      return packs::closePack(c.a, now);
  }
  return Result::Unknown;
}

inline void queueAck(const wire::Ack& a) {
  Shared& s = *shared;
  if (s.outboxCount == outboxSize) {
    s.outboxHead = (s.outboxHead + 1) % outboxSize;
    s.outboxCount--;
  }
  s.outbox[(s.outboxHead + s.outboxCount++) % outboxSize] = a;
}
// The drawing loop, each pass: the commands that have arrived, in order, each answered.
inline void service(uint32_t now) {
  if (!shared) return;
  if (!packs::startedAt) packs::startedAt = now ? now : 1;
  bool named;
  {
    Guard g;
    named = shared->phoneNamed;
    shared->phoneNamed = false;
  }
  if (named) storePairing();  // The phone's name, for the Phone page after the next power-on.
  for (;;) {
    wire::Command c;
    {
      Guard g;
      if (!shared->inboxCount) break;
      c = shared->inbox[shared->inboxHead];
      shared->inboxHead = (shared->inboxHead + 1) % inboxSize;
      shared->inboxCount--;
    }
    wire::Ack a{};
    header(a, wire::Type::Ack);
    a.counter = c.counter;
    a.command = c.command;
    a.result = execute(c, a.note, sizeof(a.note), now);
    Guard g;
    shared->lastAck = a;
    queueAck(a);
    if (a.result == wire::Result::Done) shared->commands++;
    else shared->refused++;
  }
  packs::serve(now);
  ground::service(now);
}

// ---- Signing what the panel sends (the radio's task) -------------------------------------------
// The session's key (PhoneSign.h, streamKey), made once for a session and kept ready: the stream is
// signed 60 times a second and more, and the key costs six blocks of SHA-256 to make. It is made
// again when the session changes, and when the secret does: after Forget phone nothing more is
// signed for the phone that was forgotten. The secret it was made from is kept beside it and
// compared each time, so no way of changing the pairing can leave an old key in use.
struct SessionKey {
  phonesign::Keyed key;
  uint32_t session = 0;
  uint8_t secret[phonesign::keyBytes] = {};
  bool made = false;
};
inline SessionKey sessionKey;
inline void keyOf(const uint8_t* secret, uint32_t session, phonesign::Keyed& out) {
  uint8_t raw[phonesign::streamKeyBytes];
  phonesign::streamKey(secret, session, raw);
  out.set(raw, sizeof(raw));
}
// Signs a message as it leaves: its last 8 bytes become the first 8 of the HMAC, under the key of
// `session`, of every byte before them, header and sequence among them. So a message changed on the
// way, one made up, and one recorded in another session all fail the phone's check, and one of
// this session sent again or out of its turn carries the count and the clock it was sent with.
inline void seal(uint8_t* message, size_t size, uint32_t session) {
  uint8_t* mac = message + size - phonesign::macBytes;
  SessionKey& k = sessionKey;
  Pairing p = readPairing();
  if (!k.made || session != k.session || memcmp(p.secret, k.secret, sizeof(k.secret))) {
    if (!shared || session != shared->session) {
      // The answer to a command of a session that has ended: signed for that session, so the phone
      // that sent it can believe it. Not kept.
      phonesign::Keyed other;
      keyOf(p.secret, session, other);
      other.sign(message, size - phonesign::macBytes, mac);
      return;
    }
    keyOf(p.secret, session, k.key);
    k.session = session;
    memcpy(k.secret, p.secret, sizeof(k.secret));
    k.made = true;
  }
  k.key.sign(message, size - phonesign::macBytes, mac);
}

// ---- The radio's task -------------------------------------------------------------------------
// One datagram in. Returns the bytes of an answer written to `reply` (0 for none). `adopt` is set
// when the sender has just said a valid hello: the stream goes to its address from now on.
// `fromPhone`: it came from the address and port the stream goes to now. Only such a datagram
// counts as hearing the phone, and only such a Fetch is taken.
inline size_t receive(const uint8_t* in, size_t n, uint32_t now, uint8_t* reply, size_t capacity, bool& adopt, bool fromPhone = true) {
  using namespace wire;
  adopt = false;
  if (!shared || n < sizeof(Header)) return 0;
  Header h;
  memcpy(&h, in, sizeof(h));
  if (h.magic != magic || h.size != n) return 0;
  Shared& s = *shared;
  if (h.version != version) {
    // An app that speaks another version of these messages. Its hello is told so, since the header
    // and the numbers of Hello and Welcome are the same in every version; nothing else is read.
    if (h.type != Type::Hello || capacity < sizeof(Welcome)) return 0;
    Welcome w{};
    header(w, Type::Welcome);
    w.panelMs = now;
    w.result = Result::BadVersion;
    s.refused++;
    s.otherVersion = h.version;
    s.otherVersionAt = now ? now : 1;
    memcpy(reply, &w, sizeof(w));
    return sizeof(w);
  }
  s.received++;
  if (h.type == Type::Hello && n == sizeof(Hello) && capacity >= sizeof(Welcome)) {
    Hello hello;
    memcpy(&hello, in, sizeof(hello));
    Pairing p = readPairing();
    Welcome w{};
    header(w, Type::Welcome);
    w.panelMs = now;
    put(w.panelId, p.id);
    put(w.firmware, PHONELINK_BUILD);
    // Which hello this answers. The phone takes a welcome only for the hello it last said, so one
    // recorded on another day, signed as it is, gives it no session.
    w.nonce = hello.nonce;
    bool known = phonesign::signedBy(p.secret, in, n - phonesign::macBytes, hello.mac);
    if (!known) {
      w.result = Result::BadSignature;
      s.refused++;
    } else if (!hello.challenge || hello.challenge != s.challenge || now - s.challengeAt >= challengeMs) {
      // Signed, but it may be an old hello sent again by someone else on the network. The phone is
      // given a number it cannot have seen before, and must say hello with it. One number serves
      // for two seconds, so hellos sent again cannot keep changing it under the phone.
      if (!s.challenge || now - s.challengeAt >= challengeMs) {
        do s.challenge = phoneRandom();
        while (!s.challenge);
        s.challengeAt = now;
      }
      w.challenge = s.challenge;
      w.result = Result::Challenge;
    } else {
      s.challenge = 0;  // Used once.
      Guard g;
      // A phone that says hello again within its session keeps it: its commands under way still count.
      if (!s.session || now - s.heardAt >= silenceMs) {
        do s.session = phoneRandom();
        while (!s.session);
        s.lastCounter = 0;
        s.inboxCount = s.outboxCount = 0;
        s.lastAck = Ack{};
      }
      s.heardAt = s.helloAt = s.signedAt = now ? now : 1;
      // The phone has just proved it is here now: its requests are counted from the start again, so
      // an app that was shut and opened again within the session is not held to its last run's count.
      s.fetchCounter = s.wantCounter = 0;
      s.otherVersion = 0;  // The phone that is here now speaks this version.
      hello.phoneName[sizeof(hello.phoneName) - 1] = 0;
      if (strcmp(pairing.phone, hello.phoneName)) {
        put(pairing.phone, hello.phoneName);
        s.phoneNamed = true;
      }
      w.session = s.session;
      w.result = Result::Done;
      adopt = true;
    }
    // Signed with the pairing secret: the session's key comes from the session this gives. A hello
    // that was not signed with it is from a phone this panel shares no secret with, and its
    // refusal goes unsigned.
    if (known) phonesign::sign(p.secret, &w, sizeof(w) - phonesign::macBytes, w.mac);
    memcpy(reply, &w, sizeof(w));
    return sizeof(w);
  }
  if (h.type == Type::Ping && n == sizeof(Ping) && capacity >= sizeof(Pong)) {
    Ping ping;
    memcpy(&ping, in, sizeof(ping));
    // Only the phone's own pings keep the stream coming. Anyone is told the time.
    if (s.session && fromPhone) {
      // The longest silence between pings in the last ten seconds: the link's holes, for the Phone page.
      uint32_t gap = s.heardAt ? now - s.heardAt : 0;
      if (now - s.gapWindowAt >= 10000) {
        s.gapShownMs = s.longestGapMs;
        s.longestGapMs = 0;
        s.gapWindowAt = now;
      }
      if (gap > s.longestGapMs && gap < silenceMs) s.longestGapMs = gap;
      s.heardAt = now ? now : 1;
      s.pings++;
      s.pingsInWindow++;
      if (now - s.pingWindowAt >= 1000) {
        s.pingsPerSecond = s.pingsInWindow * 1000 / (now - s.pingWindowAt);
        s.pingsInWindow = 0;
        s.pingWindowAt = now;
      }
    }
    Pong pong{};
    header(pong, Type::Pong);
    pong.appMs = ping.appMs;
    pong.panelMs = now;
    pong.nonce = ping.nonce;
    memcpy(reply, &pong, sizeof(pong));
    // Signed for the phone of the session. With no session there is no key, and the pong goes bare.
    if (s.session) seal(reply, sizeof(pong), s.session);
    return sizeof(pong);
  }
  if (h.type == Type::Command && n == sizeof(Command) && capacity >= sizeof(Ack)) {
    Command c;
    memcpy(&c, in, sizeof(c));
    Pairing p = readPairing();
    Ack a{};
    header(a, Type::Ack);
    a.counter = c.counter;
    a.command = c.command;
    bool again = false;  // The last answer, sent again: `reply` holds it.
    if (!phonesign::signedBy(p.secret, in, n - phonesign::macBytes, c.mac))
      a.result = Result::BadSignature;
    else if (!s.session || c.session != s.session)
      a.result = Result::BadSession;
    else {
      Guard g;
      if (fromPhone) {
        s.heardAt = now ? now : 1;
        // A command sent again by someone else has a counter already seen: it proves nothing.
        if (c.counter > s.lastCounter) s.signedAt = s.heardAt;
      }
      if (c.counter == s.lastCounter) {
        // Sent again: its answer again if it has one, else it is still waiting its turn.
        if (s.lastAck.counter != c.counter || !s.lastAck.header.magic) return 0;
        memcpy(reply, &s.lastAck, sizeof(Ack));
        again = true;
      } else if (c.counter < s.lastCounter)
        a.result = Result::Stale;
      else if (s.inboxCount == inboxSize)
        return 0;  // Full: the phone sends it again.
      else {
        s.inbox[(s.inboxHead + s.inboxCount++) % inboxSize] = c;
        s.lastCounter = c.counter;
        return 0;  // Answered once it is done.
      }
    }
    if (!again) {
      s.refused++;
      memcpy(reply, &a, sizeof(a));
    }
    // Signed outside the lock, for the session the command named: a phone told BadSession is of a
    // session that ended, and believes only that session's key. BadSignature goes unsigned: whoever
    // sent the command does not hold the secret the key is made from.
    if (a.result != Result::BadSignature) seal(reply, sizeof(Ack), c.session);
    return sizeof(Ack);
  }
  if (h.type == Type::Fetch && n == sizeof(Fetch)) {
    // Which pieces of the open pack the phone wants next. Not answered: the pieces are the answer,
    // and the Pack message says when there is no such pack open.
    Fetch f;
    memcpy(&f, in, sizeof(f));
    Pairing p = readPairing();
    // Signed, of this session, from the phone's own address, and newer than any before it: one
    // recorded and sent again would otherwise empty the queue of pieces and keep the pack open.
    if (!phonesign::signedBy(p.secret, in, n - phonesign::macBytes, f.mac) || !s.session || f.session != s.session || !fromPhone ||
        f.counter <= s.fetchCounter) {
      s.refused++;
      return 0;
    }
    Guard g;
    s.fetchCounter = f.counter;
    s.heardAt = s.signedAt = now ? now : 1;
    if (f.kind != s.openKind || f.tag != s.openTag) return 0;
    s.wantKind = f.kind;
    s.wantTag = f.tag;
    s.wantFirst = f.first;
    memcpy(s.want, f.want, sizeof(s.want));
    s.wantSerial++;
    s.fetches++;
    return 0;
  }
  if (h.type == Type::Want && n == sizeof(Want)) {
    // Which chunks of the terrain store the phone wants, most wanted first. Not answered: the
    // pieces are the answer. Taken on the same terms as a Fetch.
    Want w;
    memcpy(&w, in, sizeof(w));
    Pairing p = readPairing();
    if (!phonesign::signedBy(p.secret, in, n - phonesign::macBytes, w.mac) || !s.session || w.session != s.session || !fromPhone ||
        w.counter <= s.wantCounter) {
      s.refused++;
      return 0;
    }
    {
      Guard g;
      s.wantCounter = w.counter;
      s.heardAt = s.signedAt = now ? now : 1;
    }
    ground::take(w);
    return 0;
  }
  return 0;
}

// When each message is next due.
struct Schedule {
  uint32_t flight = 0, nav = 0, path = 0, glide = 0, status = 0, alert = 0, procedure = 0, words = 0, store = 0, pack[packKinds] = {};
  uint32_t pathBorn = 0;
  uint8_t alertSerial = 0, wordsSerial = 0;
  uint32_t alertDetailSum = 0;  // Of the alert's second line as last sent: a new line goes at once.
  bool groundTurn = false;  // Pieces of a pack and of the ground take turns.
  // Each type's own count: Flight 0, AlertDetail 1, Path 2, Nav 3, Glide 4, Status 5, Procedure 6,
  // Words 9, Chunk 10, Pack 11 to 14, Ground 15, Store 16.
  uint16_t sequence[20] = {};
  // For the rates between two messages.
  bool had = false;
  float bank = 0, pitch = 0, bankRate = 0, pitchRate = 0;
  uint32_t poseAt = 0;
};
inline Schedule schedule;
constexpr uint32_t flightEveryMs = 20;
// A piece of a file at most this often: 250 a second, about 250 KB. One a pass of the radio's task.
constexpr uint32_t pieceEveryMs = 4;

// The next datagram to send, or 0 when nothing is due. `pose` is the attitude read now from the
// aircraft's sensor, when the radio's task can have it. Call until it returns 0, then wait a few ms.
inline size_t next(uint8_t* out, size_t capacity, uint32_t now, const Pose* pose = nullptr) {
  using namespace wire;
  if (!shared || capacity < sizeof(Chunk) || capacity < sizeof(GroundPiece)) return 0;
  Shared& s = *shared;
  Schedule& d = schedule;
  bool ack = false;
  uint32_t session;
  {
    Guard g;
    session = s.session;
    if (s.outboxCount) {
      memcpy(out, &s.outbox[s.outboxHead], sizeof(Ack));
      s.outboxHead = (s.outboxHead + 1) % outboxSize;
      s.outboxCount--;
      s.sent++;
      ack = true;
    }
  }
  if (ack) {
    // An answer waiting is of the session that is on: a new session empties the outbox.
    seal(out, sizeof(Ack), session);
    return sizeof(Ack);
  }
  if (!streaming(now) || !s.captured) return 0;
  auto due = [&](uint32_t& at, uint32_t every) {
    if (at && int32_t(now - at) < 0) return false;
    // From when it was due, not from now: asked a few milliseconds late each time, the rate would sag.
    at = at && now - at < every ? at + every : now + every;
    return true;
  };
  if (due(d.flight, flightEveryMs)) {
    Flight f;
    Stamps at;
    bool sim;
    {
      Guard g;
      memcpy(&f, &s.m.flight, sizeof(f));
      at = s.m.stamps;
      sim = s.m.sim;
    }
    if (pose && pose->fresh && !sim) {
      // The newest attitude, with the panel's own rule for whether there is one.
      bool att = pose->poseAt && since(now, pose->poseAt) < 500;
      f.valid = (f.valid & ~uint32_t(Valid::Attitude)) | (att ? Valid::Attitude : 0);
      f.bank = pose->bank;
      f.pitch = pose->pitch;
      f.turnRate = pose->turnRate;
      f.load = pose->load;
      at.attitude = pose->poseAt;
      at.load = pose->accelAt;
    }
    // How fast the attitude is moving, from one message to the next: the app draws between them with it.
    if (at.attitude && d.had && at.attitude != d.poseAt) {
      float dt = (at.attitude - d.poseAt) * .001f;
      if (dt > 0 && dt < .5f) {
        float k = fminf(1, dt / .06f);
        d.bankRate += (remainderf(f.bank - d.bank, 360) / dt - d.bankRate) * k;
        d.pitchRate += ((f.pitch - d.pitch) / dt - d.pitchRate) * k;
      } else
        d.bankRate = d.pitchRate = 0;
    }
    if (at.attitude != d.poseAt || !d.had) {
      d.had = at.attitude != 0;
      d.bank = f.bank;
      d.pitch = f.pitch;
      d.poseAt = at.attitude;
    }
    f.bankRate = d.had ? d.bankRate : NAN;
    f.pitchRate = d.had ? d.pitchRate : NAN;
    flightAges(f, at, now);
    f.header.sequence = d.sequence[0]++;
    memcpy(out, &f, sizeof(f));
    seal(out, sizeof(f), s.session);
    s.sent++;
    s.flightsInWindow++;
    if (now - s.flightWindowAt >= 1000) {
      s.flightsPerSecond = s.flightsInWindow * 1000 / (now - s.flightWindowAt);
      s.flightsInWindow = 0;
      s.flightWindowAt = now;
    }
    return sizeof(f);
  }
  // The slower ones, one a call. A rebuilt path, a changed alert and changed words go at once.
  auto send = [&](const void* message, size_t size, int slot) {
    {
      Guard g;
      memcpy(out, message, size);
    }
    Header h;
    memcpy(&h, out, sizeof(h));
    h.sequence = d.sequence[slot]++;
    memcpy(out, &h, sizeof(h));
    seal(out, size, session);  // Its count is in what is signed.
    s.sent++;
    return size;
  };
  // The second line changes under one alert (a clearance, then the climb, then the turn of an escape): each is
  // sent as it is written, not at the next half second.
  uint32_t detailSum = 2166136261u;
  for (const char* c = s.m.alert.detail; c < s.m.alert.detail + sizeof(s.m.alert.detail) && *c; c++) detailSum = (detailSum ^ uint8_t(*c)) * 16777619u;
  if (s.m.alert.serial != d.alertSerial || detailSum != d.alertDetailSum || due(d.alert, 500)) {
    d.alertSerial = s.m.alert.serial;
    d.alertDetailSum = detailSum;
    d.alert = now + 500;
    return send(&s.m.alert, sizeof(AlertDetail), 1);
  }
  if (s.m.path.bornMs != d.pathBorn || due(d.path, 500)) {
    d.pathBorn = s.m.path.bornMs;
    d.path = now + 500;
    return send(&s.m.path, sizeof(Path), 2);
  }
  if (s.m.words.serial != d.wordsSerial || due(d.words, 500)) {
    d.wordsSerial = s.m.words.serial;
    d.words = now + 500;
    return send(&s.m.words, sizeof(Words), 9);
  }
  if (due(d.nav, 500)) return send(&s.m.nav, sizeof(Nav), 3);
  if (due(d.glide, 1000)) return send(&s.m.glide, sizeof(Glide), 4);
  if (due(d.status, 1000)) return send(&s.m.status, sizeof(Status), 5);
  if (due(d.procedure, s.m.procedure.count ? 1000 : 4000)) return send(&s.m.procedure, sizeof(Procedure), 6);
  for (int k = 0; k < packKinds; k++) {
    uint8_t state = s.pack[k].state;
    bool busy = state == PackState::Preparing || state == PackState::Ready;
    // One being fetched is told twice a second; the rest, what the card holds, every four seconds.
    if (d.pack[k] && busy && int32_t(d.pack[k] - now) > 500) d.pack[k] = now;
    // What the phone fetches by, once it says Ready: signed as it goes, as the rest of the stream is.
    if (s.pack[k].header.magic && due(d.pack[k], busy ? 500 : 4000)) return send(&s.pack[k], sizeof(Pack), 11 + k);
  }
  if (ground::state && ground::state->described && due(d.store, ground::storeEveryMs)) {
    GroundStore m;
    {
      Guard g;
      m = ground::state->message;
    }
    return send(&m, sizeof(GroundStore), 16);
  }
  // Last of all, and never two together: a piece of the file being fetched, or of the ground, in turn.
  // The pieces go as they are, unsealed: a file is held to the hash in its signed Pack, and a chunk
  // of the ground to its own signature.
  if (now - s.pieceSentAt >= pieceEveryMs) {
    for (int turn = 0; turn < 2; turn++) {
      if (d.groundTurn != bool(turn)) {
        if (ground::nextPiece(*reinterpret_cast<GroundPiece*>(out))) {
          Header h;
          memcpy(&h, out, sizeof(h));
          h.sequence = d.sequence[15]++;
          memcpy(out, &h, sizeof(h));
          s.pieceSentAt = now;
          d.groundTurn = false;
          Guard g;
          s.sent++;
          return sizeof(GroundPiece);
        }
        continue;
      }
      Guard g;
      if (s.pieceCount) {
        memcpy(out, &s.pieces[s.pieceHead], sizeof(Chunk));
        s.pieceHead = (s.pieceHead + 1) % pieceRing;
        s.pieceCount--;
        Header h;
        memcpy(&h, out, sizeof(h));
        h.sequence = d.sequence[10]++;
        memcpy(out, &h, sizeof(h));
        s.pieceSentAt = now;
        s.sent++;
        s.piecesSent++;
        d.groundTurn = true;
        return sizeof(Chunk);
      }
    }
  }
  return 0;
}

// ---- For the Phone page -----------------------------------------------------------------------
struct LinkQuality {
  bool connected;         // A phone is being streamed to.
  uint32_t pingsPerSecond, flightsPerSecond, longestGapMs, commands, refused, sent;
  uint32_t pieces;        // Pieces of packs sent since power-on.
  uint8_t otherVersion;   // The version of a hello in the last 10 s that was not this panel's. 0: none.
};
inline LinkQuality quality(uint32_t now) {
  LinkQuality q{};
  if (!shared) return q;
  Guard g;
  q.connected = streaming(now);
  q.pingsPerSecond = q.connected ? shared->pingsPerSecond : 0;
  q.flightsPerSecond = q.connected ? shared->flightsPerSecond : 0;
  q.longestGapMs = shared->gapShownMs > shared->longestGapMs ? shared->gapShownMs : shared->longestGapMs;
  q.commands = shared->commands;
  q.refused = shared->refused;
  q.sent = shared->sent;
  q.pieces = shared->piecesSent;
  // An app of another version says hello every 400 ms. Once it stops, or a phone connects, it is
  // no longer said: anything on the network can send one such datagram.
  q.otherVersion = shared->otherVersionAt && since(now, shared->otherVersionAt) < 10000 ? shared->otherVersion : 0;
  return q;
}
}  // namespace phonelink
