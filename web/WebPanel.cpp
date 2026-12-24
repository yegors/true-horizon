// The panel in a browser: the firmware's own screens and logic (PanelScreens.h) compiled to
// WebAssembly. In the simulator its sensors are the simulator's (SimSensors.h); in live mode they
// are a bench that the page's controls set. Either way the instruments are made of their reports
// by the panel's own processing. Nothing on the display is redrawn in JavaScript, so what the
// page shows is what the panel would draw for the same readings. web/build.py builds it; site/runtime.js loads it into the pages.
//
// What differs from the panel: there is no SD card (Settings shows the bench panel's, benchCard). A page may hand over a region cut from the
// terrain store (web/refresh/region.py), and the outside view then draws it as the panel
// would; without one it keeps its flat grid. Settings last only until the page is reloaded,
// and the frame rate is the browser's.
#include <Arduino.h>
#include <Preferences.h>

uint32_t hostMillis = 1000;
#include "../firmware/panel/PanelScreens.h"
#include "../firmware/panel/VoiceClips.h"

#ifdef __wasm__
#define EXPORT(name) __attribute__((export_name(name)))
#else
#define EXPORT(name)
#endif

// ---- What the sketch provides on the panel ----------------------------------------------------
PodStatus hostPod{};
PodStatus readPodStatus() {
  return hostPod;
}
bool selectPod(const char* id) {
  snprintf(hostPod.paired, sizeof(hostPod.paired), "%s", id);
  hostPod.selectedAt = millis();
  return true;
}
bool requestPitotZero() {
  return true;
}
void doubtPodAirspeed(bool) {}
// The phone link's random numbers (PhoneLink.h): the same every run here, so what is drawn and
// checked does not change. Only the panel's own are secret.
uint32_t phoneRandom() {
  static uint32_t x = 0x7AE5C0DE;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  return x;
}
// The app beside the panel on the showcase talks the phone link through the page (phoneReceive below).
uint8_t phoneIn[1500], phoneOut[1500];
bool phoneStreaming = false;  // A phone has said hello: the panel's loop serves the link from then on.
bool phoneAdopted = false;
// The phone's network (PhoneRadio.h): a page in a browser has none. The Phone page is shown as the
// panel shows it at rest, with its network up and no phone joined.
PhoneRadioStatus readPhoneRadio() {
  PhoneRadioStatus radio{};
  radio.up = true;
  return radio;
}
void requestCompassSave() {}
void setMagnetometerSelfCalibration(bool) {}
void applyCabinMount(const Mount&) {}
bool backlight() {
  return true;
}
bool beginSound() {
  storage::voicePhrases = voice::count;
  storage::voiceBytes = 0;
  for (unsigned i = 0; i < voice::count; i++) storage::voiceBytes += voice::clips[i].samples;
  return true;
}
// The page plays the phrase. One request is kept: its number changes with every new one.
struct Speech {
  const voice::Clip* clip = nullptr;  // nullptr for the chime.
  uint32_t serial = 0, until = 0;
} speech;
float soundGain = 1;
bool soundPlaying() {
  return int32_t(speech.until - millis()) > 0;
}
bool sayPhrase(const char* text, bool interrupt) {
  const voice::Clip* clip = voice::find(text);
  if (!clip) return false;
  if (soundPlaying() && !interrupt) return true;
  speech.clip = clip;
  speech.serial++;
  speech.until = millis() + clip->samples * 1000 / voice::rate + 250;
  return true;
}
bool voiceClipsIntact() {
  return voice::intact();
}
void playChime() {
  speech.clip = nullptr;
  speech.serial++;
  speech.until = millis() + 450;
}
// The flight director's capture tone and setting tick: silent in the browser for now.
void playCapture() {}
void playAllHeld() {}
void playTick() {}
void setSoundGain(float gain) {
  soundGain = constrain(gain, 0.f, 1.f);
}

// ---- The bench: what the cabin's sensors report -----------------------------------------------
// In live mode the page sets these, and every tick they are written where the panel's loop puts
// its sensors' reports (panel.ino: hand, cabinGps, cabinPressure, and the pod's status).
// takeReadings() then makes the instruments of them exactly as the panel does. The simulator has
// its own sensors (SimSensors.h), read through the same takeReadings().
struct Bench {
  // Sources. 0 is always absent.
  int attitude = 1;     // 1: the IMU is reporting.
  int compass = 3;      // 1 relative, 2 estimated, 3 magnetic.
  int cabinStatic = 1;  // 1: the cabin barometer is reporting.
  int pod = 2;          // 0 none paired, 1 paired and out of reach, 2 linked.
  int pitot = 1;        // 1: airspeed from the pod.
  int laser = 2;        // 0 no valid frames, 1 ranging with nothing in range, 2 measuring.
  int podStatic = 1;    // 1: static pressure from the pod.
  int gps = 2;          // 0 no data, 1 searching, 2 3D fix.
  // Readings.
  float roll = .4f, pitch = .7f, heading = 245, g = 1, turn = 0, slip = 0;
  float ias = 0, pressureAltFt = 250, vs = 0, agl = 17, gs = 0;
  double latitude = 43.6275, longitude = -79.3962;
  // Power-on: each source first reports this long after `since`.
  uint32_t since = 0;
  uint32_t attitudeAt = 0, pressureAt = 0, magneticAt = 0, gpsAt = 0, fixAt = 0, podAt = 0, podSensorsAt = 0,
           podStaticAt = 0, trendAt = 0;
  bool podSeen = true;  // The pod has answered since power-on.
  int utcSeconds = 19 * 3600 + 41 * 60;
  uint32_t utcAt = 0;
} bench;

void feedBench(uint32_t now, float dt) {
  Bench& b = bench;
  uint32_t t = now - b.since;
  // Motion that follows from the readings themselves.
  b.heading = fmodf(b.heading + b.turn * dt + 360, 360);
  b.pressureAltFt = constrain(b.pressureAltFt + b.vs * dt / 60, -1000.f, 18000.f);
  float track = fmodf(b.heading + (north.magnetic ? north.variation : 0) + 360, 360);  // No wind.
  if (b.gs > 0) {
    double metres = b.gs * .514444 * dt;
    b.latitude += metres * cos(track * DEG_TO_RAD) / 111320.0;
    b.longitude += metres * sin(track * DEG_TO_RAD) / (111320.0 * cos(b.latitude * DEG_TO_RAD));
  }

  // The IMU. Its heading is the fused one, of the quality the compass key gives it; no raw field
  // is reported, so nothing is weighed against it.
  if (b.attitude && t >= b.attitudeAt) {
    CabinImu& c = hand;
    bool fused = b.compass >= 2;
    c.bank = b.roll;
    c.pitch = b.pitch;
    c.yaw = b.compass ? remainderf(b.heading, 360) : NAN;
    c.totalG = b.g;
    c.turnRate = b.turn;
    // What the accelerometer feels in the aircraft's own axes: load along the mast, and a
    // little sideways when the ball is off centre.
    Rotation felt = rotateVector(mount.correction(), 0, 9.80665f * b.g * tanf(b.slip * DEG_TO_RAD), 9.80665f * b.g);
    c.accel[0] = felt.x;
    c.accel[1] = felt.y;
    c.accel[2] = felt.z;
    c.gravity[2] = 9.8f;
    c.magnetic = fused ? b.heading : NAN;
    c.magQuality = c.fieldQuality = b.compass == 3 && t >= b.magneticAt ? 3 : fused ? 1 : 0;
    c.magHorizontal = fused;
    c.ahrsTrust = .97f;
    c.poseAt = c.accelAt = c.turnAt = c.gyroAt = c.magAt = c.linearAt = c.gravityAt = now;
  }

  float hPa = 1013.25f * powf(1 - b.pressureAltFt / 145442.2f, 1 / .190263f);
  if (b.cabinStatic && t >= b.pressureAt) cabinPressure = {hPa, b.pressureAltFt, 22.4f, now};
  light = {412, now};

  // GPS.
  CabinGps& g = cabinGps;
  bool talking = b.gps && t >= b.gpsAt;
  if (talking) {
    bool fix = b.gps == 2 && t >= b.fixAt;
    g.packets = 100;
    g.bytes += 92;
    g.updated = g.lastByte = now;
    g.fixType = fix ? 3 : 0;
    g.satellites = fix ? 9 : 3;
    g.valid = fix;
    g.latitude = b.latitude;
    g.longitude = b.longitude;
    g.knots = b.gs;
    g.track = track;
    g.courseAccuracy = 2;
    g.altitudeFt = b.pressureAltFt + baroOffsetFt + 40;
    g.verticalAccuracyFt = 18;
    g.horizontalAccuracyM = 3;
    int seconds = (b.utcSeconds + (now - b.utcAt) / 1000) % 86400;
    g.year = 2026;
    g.month = 12;
    g.day = 6;
    g.hour = seconds / 3600;
    g.minute = seconds / 60 % 60;
    g.second = seconds % 60;
    g.timeValid = g.dateValid = true;
    snprintf(g.software, sizeof(g.software), "ROM SPG 5.10");
  } else if (!b.gps)
    g.bytes = g.packets = 0;

  // The pod: a reply every tick, its clock the cabin's, the laser firing ten times a second.
  PodStatus& p = hostPod;
  char paired[sizeof(p.paired)];
  snprintf(paired, sizeof(paired), "%s", p.paired);
  bool linked = b.pod == 2 && *paired && t >= b.podAt;
  uint32_t session = p.sessionAt, selected = p.selectedAt, samples = p.samples;
  if (linked && !p.connected) session = now;
  if (linked) b.podSeen = true;
  p = PodStatus{};
  snprintf(p.paired, sizeof(p.paired), "%s", b.pod ? (*paired ? paired : "TH-Pod-5A5BF9") : "");
  p.ready = true;
  p.selectedAt = selected;
  p.sessionAt = session;
  p.samples = b.podSeen ? (linked ? samples + 1 : samples ? samples : 1) : 0;
  p.knownSensors = 7;
  p.count = 1;
  snprintf(p.nearby[0].id, sizeof(p.nearby[0].id), "TH-Pod-5A5BF9");
  p.nearby[0].rssi = -52;
  if (linked) {
    bool sensors = t >= b.podSensorsAt;
    p.connected = p.synchronized = true;
    p.receivedAt = p.lastAnswerAt = p.pressureAt = p.shotAt = now;
    p.rttMs = 10;
    p.session = 1;
    p.sessionSensors = 7;
    auto& r = p.reply;
    r.version = PodLink::version;
    r.podTxMs = r.pressureMs = r.uartMs = r.airspeedMs = r.pitotReadMs = now;
    r.shotSequence = now / 100;
    r.sequence = uint16_t(now / 100);
    r.periodMs = 100;
    r.pressurePa = uint32_t(lroundf(hPa * 100));
    r.temperatureCentiC = 2260;
    r.zeroCounts = 8082;
    r.diag.bmpAddress = 0x47;
    r.diag.bootSeen = r.diag.bootStatus = 1;
    r.diag.angleState = PodLink::AngleValid;
    r.diag.airCount = 4;
    if (sensors) {
      double down = laserDownFraction(b.roll, b.pitch);
      double slantDm = down > .05 ? b.agl * .3048 / down * 10 : 0;
      if (b.podStatic && t >= b.podStaticAt) r.sensors |= PodLink::Pressure;
      // The bench's pod is an MK1-B too (PodLink::Board): its two airspeed sensors agreeing, the second out
      // of its range past 1,400 Pa, and a full cell with the laser's switch on.
      float q = .5f * 1.225f * sq(b.ias * .514444f);
      r.board.hardware = PodLink::Mk1B;
      r.board.power = PodLink::LaserPowered | PodLink::CellRead;
      r.board.cellMv = 3920;
      r.board.cellMa = 310;
      r.board.zeroPa = 0;
      r.board.firstPa = b.pitot ? q : NAN;
      r.board.secondPa = b.pitot ? fminf(q, 1500) : NAN;
      r.board.airState = !b.pitot ? PodLink::AirNone : q < AirspeedPair::secondRangePa ? PodLink::AirBoth : PodLink::AirFirstAlone;
      if (b.pitot) {
        r.sensors |= PodLink::Airspeed;
        r.airspeedCentiKt = int(lroundf(b.ias * 100));
        r.differentialPa = q;
      } else
        r.diag.airBytes[0] = 3 << 6;  // The sensor's own fault flag.
      r.diag.laser = b.laser == 2 ? PodLink::Measured : b.laser == 1 ? PodLink::NoReturn : PodLink::InvalidFrame;
      r.diag.laserCount = b.laser ? 8 : 0;
      if (b.laser == 2 && slantDm >= 1 && slantDm < 1800) {
        r.sensors |= PodLink::Range;
        r.rangeDm = uint16_t(lround(slantDm));
      }
    }
  }
}
// What the panel's own IMU answers: the attitude at the laser's shot, and the speed it is told.
double cabinDownAt(uint32_t) {
  return laserDownFraction(bench.roll, bench.pitch);
}
void setAttitudeSpeed(float, float, float, float) {}

// Every source reporting, as it is once the panel has been on for a while.
void settleBench(uint32_t now) {
  Bench& b = bench;
  b.since = now - 600000;
  b.attitudeAt = b.pressureAt = b.magneticAt = b.gpsAt = b.fixAt = b.podAt = b.podSensorsAt = b.podStaticAt = b.trendAt = 0;
  b.podSeen = true;
}
// Power-on, with the times the bench panel reports for itself (USB 'b').
void switchOn(uint32_t now, bool attitudeLate) {
  Bench& b = bench;
  b.since = now;
  b.attitudeAt = attitudeLate ? 4000 : 385;
  b.pressureAt = 360;
  b.magneticAt = b.attitudeAt + 2100;
  b.gpsAt = 500;
  b.fixAt = 9000;
  b.podAt = PodWake::link;
  b.podSensorsAt = PodWake::sensors;
  b.podStaticAt = PodWake::pressure;
  b.trendAt = 2400;
  b.podSeen = false;
  cabin = hand = CabinImu{};
  pressure = cabinPressure = CabinPressure{};
  gps = cabinGps = CabinGps{};
  // Started again: nothing is carried over from before.
  altitudeFeed = AltitudeFeed{};
  altitudeTape.reset();
  verticalSpeed.reset();
  aglTracker = AglTracker{};
  headingRibbon = HeadingRibbon{};
  uint32_t selected = now;
  char paired[sizeof(hostPod.paired)];
  snprintf(paired, sizeof(paired), "%s", hostPod.paired);
  hostPod = PodStatus{};
  snprintf(hostPod.paired, sizeof(hostPod.paired), "%s", paired);
  hostPod.selectedAt = selected;
  alerts = PanelAlerts{};
  airGroundState = AirGround{};  // Told afresh from the new place: it would hold the old answer for a second.
  director.disengage();
  page = Instrument;
  live = true;
  feedBench(now, 0);
  startBoot(now);
}
// Three benches worth seeing: parked, cruising, and with half the sensors gone.
void benchScene(int scene) {
  Bench& b = bench;
  b.attitude = b.cabinStatic = b.pitot = b.podStatic = 1;
  b.compass = 3;
  b.pod = b.laser = b.gps = 2;
  b.roll = .4f;
  b.pitch = .7f;
  b.heading = 245;
  b.g = 1;
  b.turn = b.slip = b.ias = b.vs = b.gs = 0;
  b.pressureAltFt = 250 - baroOffsetFt;
  b.agl = 17;
  b.latitude = 43.6275;
  b.longitude = -79.3962;
  if (scene >= 1) {
    b.roll = 0;
    b.pitch = 1.5f;
    b.heading = 262;
    b.ias = 112;
    b.gs = 118;
    b.pressureAltFt = 4500 - baroOffsetFt;
    b.laser = 1;
  }
  if (scene == 2) {
    b.pod = 1;
    b.gps = 1;
    b.compass = 2;
  }
}

// ---- A region of the terrain store, handed over by the page ----------------------------------
#include "Region.h"

// Over the region, the model's ground is the terrain under it, read straight from the region
// each frame (the panel reads it from the mesh its worker built: feedSimGround). Its height is
// then the height above the terrain, and it lands or crashes where it meets it. The ground's
// rise, 60 m either side as the mesh gives it, is where the laser's beam meets it.
void feedGround(float dt) {
  if (!terrain::fetch || live || simSettling) return;
  double latitude = simLatitudeNow(), longitude = simLongitudeNow();
  flight.setGround(region::height(latitude, longitude), dt);
  double north = 60 / 111320.0, east = 60 / (111320.0 * cos(latitude * DEG_TO_RAD));
  simGround.slopeEast = (region::height(latitude, longitude + east) - region::height(latitude, longitude - east)) / 120;
  simGround.slopeNorth = (region::height(latitude + north, longitude) - region::height(latitude - north, longitude)) / 120;
}

// ---- The frame --------------------------------------------------------------------------------
alignas(8) static uint16_t screen[W * H];
alignas(8) static uint8_t rgba[W * H * 4];
AlertVoice alertVoice;
uint32_t rateAt = 0, rateFrames = 0;

void paint(uint32_t now) {
  prepareFrame(now);
  drawPage();
  const char* phrase;
  bool interrupt;
  if ((phrase = alertVoice.update(alerts.text, alerts.level, soundPlaying(), now, interrupt)) &&
      spokenLevel(soundLevel, alerts.level, phrase))
    if (!sayPhrase(alerts.spoken(phrase), interrupt)) playChime();
  for (int i = 0; i < W * H; i++) {
    uint16_t v = screen[i];
    uint8_t r = v >> 11, g = v >> 5 & 63, b = v & 31;
    rgba[4 * i] = r << 3 | r >> 2;
    rgba[4 * i + 1] = g << 2 | g >> 4;
    rgba[4 * i + 2] = b << 3 | b >> 2;
    rgba[4 * i + 3] = 255;
  }
  rateFrames++;
  if (now - rateAt >= 3000) {
    frameRate = rateFrames * 1000.f / (now - rateAt);
    rateAt = now;
    rateFrames = 0;
  }
}

// The region as the panel's card would give it to the phone (PhoneLink.h, ground and packs): its
// chunks, the rest of the world as open water, and its runways and obstacles as the store's own
// files, with their 16-byte headers.
namespace regionstore {
uint8_t* table[2] = {};
uint32_t tableBytes[2] = {};
uint32_t tag = 0;
void makeTable(int k, const char* magic, const uint8_t* records, uint32_t count, uint32_t size) {
  free(table[k]);
  tableBytes[k] = 16 + count * size;
  table[k] = static_cast<uint8_t*>(malloc(tableBytes[k]));
  if (!table[k]) return void(tableBytes[k] = 0);
  memcpy(table[k], magic, 4);
  uint16_t version = 1, zero = 0;
  uint32_t sum = checksum32(records, size_t(count) * size);
  memcpy(table[k] + 4, &version, 2);
  memcpy(table[k] + 6, &zero, 2);
  memcpy(table[k] + 8, &count, 4);
  memcpy(table[k] + 12, &sum, 4);
  memcpy(table[k] + 16, records, size_t(count) * size);
}
void opened() {
  makeTable(0, "GNCR", region::runwayBytes, region::runwayCount, 32);
  makeTable(1, "GNCO", region::obstacleBytes, region::obstacleCount, 12);
  tag = checksum32(region::level, sizeof(region::level), region::chunkCount) | 1;
}
void closed() {
  for (int k = 0; k < 2; k++) free(table[k]), table[k] = nullptr, tableBytes[k] = 0;
  tag = 0;
}
phonelink::ground::StoreInfo describe() {
  phonelink::ground::StoreInfo i;
  if (!tag) return i;
  i.tag = tag;
  i.state = phonewire::StoreState::Ready;
  i.levels = uint8_t(terrain::levels);
  i.base = region::base;
  return i;  // A region has no build date of its own: `built` stays empty.
}
uint8_t read(int k, long row, long col, int16_t* out, bool, bool& card, uint32_t& sum) {
  card = false;
  sum = 0;
  const region::Level& l = region::level[k];
  long r = row - l.row, c = col - l.col;
  // Outside the region's box the store is not known: not water, which would be wrong where the
  // world goes on. The phone uses the levels above.
  if (r < 0 || c < 0 || r >= l.rows || c >= l.cols) return phonewire::GroundKind::Refused;
  int32_t i = l.index[r * l.cols + c];
  if (i < 0) return phonewire::GroundKind::Water;
  memcpy(out, region::chunks + size_t(i) * 65536, 65536 * sizeof(int16_t));
  return phonewire::GroundKind::Heights;
}
phonelink::packs::Source source(int kind) {
  phonelink::packs::Source s;
  int k = kind == phonewire::PackKind::Runways ? 0 : 1;
  if (!table[k]) return s;
  s.memory = table[k];
  s.bytes = tableBytes[k];
  s.identity = table[k];
  return s;
}
void connect() {
  phonelink::ground::describe = describe;
  phonelink::ground::read = read;
  phonelink::ground::inService = true;
  phonelink::packs::tableSource = source;
}
}  // namespace regionstore

extern "C" {
// Switches on. `utcSeconds` is the time of day the GPS will report.
// Settings' Storage and Nav data, as the bench panel's card read on 12 December 2026, with its
// obstacles and runways in the folders of that day (obstacles/, navdata/): the page has no card, and
// the groups would otherwise only say so. No nav data set on it: the firmware's is in use.
void benchCard() {
  storage::Report& r = storage::report;
  r = storage::Report{};
  r.card = r.measured = r.terrain = true;
  r.totalBytes = 511867399680ull;
  r.freeBytes = 493966983168ull;
  r.bytes[storage::Terrain] = 16877218816ull, r.files[storage::Terrain] = 746;
  r.bytes[storage::NavFolder] = 338480, r.files[storage::NavFolder] = 1;
  r.bytes[storage::ObstacleFolder] = 2416948 + 90, r.files[storage::ObstacleFolder] = 2;
  snprintf(r.obstaclesDate, sizeof(r.obstaclesDate), "2026-11-29");
  navinstall::phase = navinstall::NoFile;
  r.baseArcsec = 3, r.levels = 8, r.tiles = 4230;
  snprintf(r.built, sizeof(r.built), "2026-12-06");
  r.obstacles = 201411, r.runways = 10577;
  r.obstacleBytes = 2416948, r.runwayBytes = 338480;
  r.bytes[storage::ApproachPack] = 13000000, r.files[storage::ApproachPack] = 1;
  r.approachAirports = 3284;
  snprintf(r.faaCycle, sizeof(r.faaCycle), "2612");
  snprintf(r.capEdition, sizeof(r.capEdition), "2611");
  r.bytes[storage::Airspace] = 1400000, r.files[storage::Airspace] = 1;
  r.bytes[storage::Recordings] = 855000000, r.files[storage::Recordings] = 295;
}
EXPORT("start") void start(uint32_t now, int utcSeconds) {
  hostMillis = now ? now : 1;
  frame = screen;
  gt = 0x5d;
  loadPanelSettings();
  beginSound();  // The voice's phrases and their size, for Settings.
  benchCard();
  phonelink::begin();  // A pairing, so the Phone page has its code, and the link the app beside it talks.
  regionstore::connect();
  frameRateShown = false;  // The data line's frame rate would be the browser's, not the panel's.
  fitSimulator();
  flight.reset(650);
  bench.utcSeconds = utcSeconds;
  bench.utcAt = hostMillis;
  rateAt = hostMillis;
  snprintf(hostPod.paired, sizeof(hostPod.paired), "TH-Pod-5A5BF9");
  benchScene(0);
  switchOn(hostMillis, false);
}
EXPORT("pixels") const uint8_t* pixels() {
  return rgba;
}
// One pass of the sketch's loop().
EXPORT("tick") void tick(uint32_t now) {
  if (!now) now = 1;
  float dt = fminf(.15f, (now - hostMillis) * .001f);
  hostMillis = now;
  touchHeld(now);
  serviceControls(now);
  if (phoneStreaming) phonelink::service(now);  // The app's commands, as the panel's loop takes them.
  feedBench(now, dt);
  if (!live && !paused) {
    fitSimulator();
    feedGround(dt);
    while (dt > .02f) {
      flight.step(.02f);
      dt -= .02f;
    }
    flight.step(dt);
  }
  // The instruments read the bench's reports, or the simulator's sensors', as the panel's loop does.
  takeReadings(now);
  region::impact = flight.crashed;
  observeGesture();
  paint(now);
  if (phoneStreaming) phonelink::capture(now);  // What the app is sent next, from this pass.
}
// The mouse as a finger: 0 down, 1 moved, 2 lifted.
EXPORT("touch") void touchEvent(int kind, int x, int y) {
  x = constrain(x, 0, W - 1);
  y = constrain(y, 0, H - 1);
  if (kind == 0 && !touch.down)
    touchDown(x, y, millis());
  else if (kind == 1 && touch.down)
    touchMove(x, y);
  else if (kind == 2 && touch.down)
    touchUp();
}

// The power lever, as the AE300's load: 0 idle, 1 its full 125 kW. The simulator starts at 80 %,
// a cruise setting, level at the speed that load holds where it is.
constexpr float cruiseLoad = .8f;
float power = cruiseLoad;
void setPower(float load) {
  power = load;
  flight.throttle = load;
}
// The true airspeed (m/s) that `load` holds level where the simulator is, from its trim speed
// (on the front of the power curve) up; the trim speed if that load cannot hold even that.
float levelSpeed(float load) {
  float slow = flight.forward, fast = 120;
  if (flight.throttleFor(slow) > load) return slow;
  for (int i = 0; i < 40; i++) {
    float mid = (slow + fast) / 2;
    (flight.throttleFor(mid) <= load ? slow : fast) = mid;
  }
  return slow;
}
// The simulator here, wings level at the trim speed, `feet` above the geoid, or `aglFeet` above
// the region's ground; never closer to it than 50 ft.
void placeSim(double latitude, double longitude, float feet, float aglFeet) {
  float heading = flight.heading;
  simLatitude = latitude;
  simLongitude = longitude;
  flight.reset(0);
  float ground = terrain::fetch ? region::height(latitude, longitude) : 0;
  flight.ground = ground;
  flight.altitude = isfinite(aglFeet) ? ground + aglFeet * flight.foot : feet * flight.foot;
  flight.height = flight.altitude - ground;
  flight.placeOver(ground, false);
  flight.trim();
  flight.heading = heading;
  flight.forward = levelSpeed(cruiseLoad);
  flight.ias = flight.forward / flight.knot * sqrtf(flight.density() / flight.seaLevel);
  // Faster than the trim speed, the nose sits a little below the horizon to hold level.
  float cl = flight.mass * flight.g / (.5f * flight.density() * sq(flight.forward) * flight.area);
  flight.pitch = flight.commandPitch = (cl / flight.liftSlope - flight.incidence) / flight.rad;
  flight.cruiseThrottle = cruiseLoad;
  setPower(cruiseLoad);
  simSettling = paused = false;
  region::impact = false;
  // No aircraft gets from there to here in a frame: what the sensors integrate starts again here.
  simJumped(millis());
  // Nor is the ground the flight director was escaping here: the bars are back on what is selected.
  director.escape = FlightDirector::NoEscape;
}

// Placed in flight: it took off from the ground below a while ago, so the low-speed alert is armed
// as it would be (PanelAlerts: flying, and the height gained since).
void inFlight() {
  alerts = PanelAlerts{};
  alerts.flying = true;
  alerts.departureFt = flight.ground / flight.foot;
}
// The simulator, put into a state worth looking at. It is placed level at the trim speed and the
// pilot rolls and pitches into the scene's attitude, as fast as the aircraft does: an attitude
// that arrived in one frame would be felt by no sensor as it is here. It flies on from there.
void simulatorScene(int scene) {
  static const struct {
    float feet, bank, pitch;
  } scenes[] = {
      {5000, 0, 0},    // 0 Level.
      {5000, 17, 1},   // 1 Three degrees a second.
      {5000, 55, 6},   // 2 Steep and pulling: about 2 G.
      {5000, 0, 7},    // 3 Climb.
      {5000, 0, -5},   // 4 Descent.
      {5000, 64, 2},   // 5 Past the bank limit.
      {5000, 0, 31},   // 6 Nose high.
      {5000, 0, -22},  // 7 Nose low, then the speed limits.
      {5000, 0, 16},   // 8 Runs out of speed.
      {900, 0, -12},   // 9 Toward the ground.
      {650, 0, 0},     // 10 Low and level.
  };
  if (scene < 0 || scene >= int(sizeof(scenes) / sizeof(*scenes))) return;
  const auto& s = scenes[scene];
  if (live) act(UseSim, 0);
  page = Instrument;
  paused = false;
  airGroundState = AirGround{};  // Told afresh from the new place: it would hold the old answer for a second.
  placeSim(simLatitudeNow(), simLongitudeNow(), NAN, s.feet);
  inFlight();
  flight.commandBank = s.bank;
  flight.commandPitch = s.pitch;
}
// The USB bench commands the panel takes, and the page's own.
EXPORT("command") void command(int c, int arg) {
  uint32_t now = millis();
  switch (c) {
    case 'F':
      page = Instrument;
      menu.open = false;  // The flight display itself, not the menu over it.
      break;
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
      page = Settings;
      act(SelectTab, c - '1');
      break;
    case '7': act(OpenSimulator, 0); break;  // The simulator's page, where its settings group was.
    // For the page's Faults tab: the panel's own page for a group of faults. The simulator's page with that
    // group's tab chosen, and the sensor in Settings, Systems that the group is set on (SimFaultSystem).
    case 'z':
      act(OpenSimulator, 0);
      act(FaultGroup, arg);
      break;
    case 'y':
      page = Settings;
      act(SelectTab, arg >= 0 ? SystemsTab : PodTab);  // As a touch on the rail: what the last group held is closed.
      if (arg >= 0) act(OpenSystemRow, arg);
      break;
    case '8':
      page = Settings;
      act(SelectTab, PhoneTab);
      break;
    case '9':
      page = Settings;
      act(SelectTab, StorageTab);
      break;
    case '0':
      page = Settings;
      act(SelectTab, NavDataTab);
      break;
    case 'D': act(OpenDirect, 0); break;
    case 'S':  // Direct-to on one of its lists. arg: DirectList.
      act(OpenDirect, 0);
      act(DirectTab, arg);
      break;
    case 'E':
      if (page != Instrument && page != MapPage) page = Instrument;
      act(OpenEmergency, 0);
      break;
    case 'U':
      if (page != MapPage) page = Instrument;
      act(OpenMenu, 0);
      break;
    case 'R':  // Approaches. 0 the page, 1 the nearest airport's approaches, 2 fly its best one, 3 go around,
               // 4 join the open one on vectors to final (the join key's last choice), 5 the nearest
               // airport's best approach in full, 10 and up one of its tabs (DetailTab).
      if (arg == 3) {
        act(ApproachGoAround, 0);
        break;
      }
      if (arg == 4) {
        if (page == Approaches && approachPage.selected >= 0 && browsed.data)
          approachPage.from = joinChoices(browsed.approaches[approachPage.selected]) - 1;
        break;
      }
      if (page != MapPage && page != Approaches) page = Instrument;
      if (page != Approaches || arg < 10 || approachPage.view != ApproachDetail) {
        if (page == Approaches) page = approachPage.back;
        act(OpenApproach, 0);
        approachPage.view = NearestApproaches;
        refreshApproachNearest();
        approachPage.nearSelected = 0;  // The page asks for the nearest airport, not the one last looked at.
        if (arg == 1) act(ApproachAirport, 0);
        if (arg == 2) act(ApproachFlyBest, 0);
        if (arg >= 5) act(ApproachBriefBest, 0);
      }
      if (arg >= 10) act(ApproachDetailTab, arg - 10);
      break;
    case 'N': act(OpenMap, 0); break;
    case 'V': mapState.profileOpen = arg != 0; break;  // The map's profile: 1 open, 0 shut.
    case 'P': act(OpenPlan, 0); break;
    case 'A':
      page = Instrument;
      act(OpenBaro, 0);
      break;
    case 'L':
      settleBench(now);
      feedBench(now, 0);
      act(UseLive, 0);
      break;
    case 'M': act(UseSim, 0); break;
    case 'B': switchOn(now, arg == 1); break;
    // The showcase's scripts: 1, heading and altitude set from the present values, the ones the panel has a
    // reading for (sent again until both are: the altimeter settles a moment after a move); 2, every target
    // cleared; 0, one or the other. The panel itself has no switch: a pilot sets each target on its own.
    case 'T': {
      bool both = director.lateralSet() && director.verticalSet();
      if (arg == 2 || (arg == 0 && both))
        director.disengage();
      else if (!both)
        director.engage(directorInputs());
      break;
    }
    case 'p': act(PauseSim, 0); break;
    case 's': simulatorScene(arg); break;
    case 'b':
      benchScene(arg);
      settleBench(now);
      feedBench(now, 0);
      act(UseLive, 0);
      page = Instrument;
      break;
  }
}

enum Value {
  Roll = 1, Pitch, Heading, Load, Turn, Slip, Ias, Altitude, Vs, Agl, Gs,
  Attitude = 20, Compass, CabinStatic, Pod, Pitot, Laser, PodStatic, Gps,
  IsLive = 100, PageNow, TabNow, Booting, Paused, Air, DirectorOn, Brightness, SpeechSerial, SpeechClip,
  SpeechSamples, SoundGain, AlertLevel, SimBank, SimPitch, DirectListNow, ProfileOpen, MenuOpen, Gliding,
  ApproachFlown, ApproachAltitude, ApproachViewNow, ApproachMissed, ApproachTabNow,
  SimLatitude = 130, SimLongitude, SimFeet, SimHeading, SimSpeed, SimPower, Ground, Impact, Terrain, Leg,
  LegLatitude, LegLongitude, EscapeBank, EscapePitch,
  // The simulator's sensor faults (AirFeed.h, simFaultNames), for the page to list as the panel does: how
  // many and in how many groups; then by a fault's number, 150 and on whether it is set, 250 and on its group,
  // 350 and on its setting as the simulator starts. text() gives their names.
  SimFaultCount = 148, SimFaultGroups,
  SimFault = 150, SimFaultGroupOf = 250, SimFaultStarts = 350, SimFaultEnd = 450,
  // Where the panel itself shows a group's sensor: its row in Settings, Systems, or -1 for the Sensor pod page.
  // And which group's tab the simulator's page has open.
  SimFaultSystem = 450, SimFaultTab = 460,
};
// A group's sensor in Settings, Systems. The pod's faults are the pod's own page.
constexpr int simFaultSystemRow[simFaultGroupCount] = {attitudeRow, gpsRow, podStaticRow, pitotRow, laserRow, -1};
static_assert(SimFaultSystem + simFaultGroupCount <= SimFaultTab, "more groups than the page's numbers hold");
static_assert(simFaultCount <= SimFaultGroupOf - SimFault, "more faults than the page's numbers hold");
EXPORT("set") void set(int id, float v) {
  Bench& b = bench;
  switch (id) {
    case Roll: b.roll = v; break;
    case Pitch: b.pitch = v; break;
    case Heading: b.heading = fmodf(v + 360, 360); break;
    case Load: b.g = v; break;
    case Turn: b.turn = v; break;
    case Slip: b.slip = v; break;
    case Ias: b.ias = v; break;
    case Altitude: b.pressureAltFt = v - baroOffsetFt; break;
    case Vs: b.vs = v; break;
    case Agl: b.agl = v; break;
    case Gs: b.gs = v; break;
    case Attitude: b.attitude = int(v); break;
    case Compass: b.compass = int(v); break;
    case CabinStatic: b.cabinStatic = int(v); break;
    case Pod: b.pod = int(v); break;
    case Pitot: b.pitot = int(v); break;
    case Laser: b.laser = int(v); break;
    case PodStatic: b.podStatic = int(v); break;
    case Gps: b.gps = int(v); break;
    // The page's hand on the stick: the attitude it asks for, which the aircraft rolls and pitches to.
    case SimBank: flight.commandBank = constrain(v, -80.f, 80.f); break;
    case SimPitch: flight.commandPitch = constrain(v, -40.f, 40.f); break;
    case SimPower: setPower(constrain(v, 0.f, 1.f)); break;
    default:
      if (id >= SimFault && id < SimFaultGroupOf)
        if (bool* fault = simFault(id - SimFault)) *fault = v != 0;
  }
}
EXPORT("get") double get(int id) {
  const Bench& b = bench;
  switch (id) {
    case Roll: return b.roll;
    case Pitch: return b.pitch;
    case Heading: return b.heading;
    case Load: return b.g;
    case Turn: return b.turn;
    case Slip: return b.slip;
    case Ias: return b.ias;
    case Altitude: return b.pressureAltFt + baroOffsetFt;
    case Vs: return b.vs;
    case Agl: return b.agl;
    case Gs: return b.gs;
    case Attitude: return b.attitude;
    case Compass: return b.compass;
    case CabinStatic: return b.cabinStatic;
    case Pod: return b.pod;
    case Pitot: return b.pitot;
    case Laser: return b.laser;
    case PodStatic: return b.podStatic;
    case Gps: return b.gps;
    case IsLive: return live;
    case PageNow: return page;
    case TabNow: return tab;
    case Booting: return booting;
    case Paused: return paused;
    case DirectorOn: return director.lateralSet() && director.verticalSet();  // Both targets set.
    case Brightness: return brightness;
    case SpeechSerial: return speech.serial;
    case SpeechClip: return speech.clip ? double(uintptr_t(speech.clip->ulaw)) : 0;
    case SpeechSamples: return speech.clip ? speech.clip->samples : 0;
    case SoundGain: return soundLevel ? soundGain : soundLevelGains[1];  // Off: what is still said, at Low.
    case AlertLevel: return alerts.text ? alerts.level : 0;
    case SimBank: return flight.commandBank;
    case SimPitch: return flight.commandPitch;
    case DirectListNow: return directTab;
    case ProfileOpen: return mapState.profileOpen;
    case MenuOpen: return menu.open;
    case Gliding: return glide::panel->active;
    case ApproachFlown: return approachFlown();
    // The altitude the approach asks for here: the path on the final, else the one to be at.
    case ApproachAltitude:
      return !approachFlown() ? NAN : isfinite(flown.guide.pathAltitudeFt) && !flown.guide.missed ? flown.guide.pathAltitudeFt : flown.guide.targetAltitudeFt;
    case ApproachViewNow: return approachPage.view;
    case ApproachMissed: return approachFlown() && flown.guide.missed;
    case ApproachTabNow: return approachPage.tab;
    case SimLatitude: return simLatitudeNow();
    case SimLongitude: return simLongitudeNow();
    case SimFeet: return flight.altitude / flight.foot;  // Above the geoid.
    case SimHeading: return flight.heading;                         // True.
    case SimSpeed: return flight.ias;
    case SimPower: return power;
    case Ground: return terrain::fetch ? region::height(simLatitudeNow(), simLongitudeNow()) / .3048f : NAN;
    case Impact: return region::impact;
    case Terrain: return terrain::fetch != nullptr;
    case Leg: return leg.active;
    case LegLatitude: return leg.active ? leg.to.latitude : NAN;
    case LegLongitude: return leg.active ? leg.to.longitude : NAN;
    // The attitude the box asks for while it escapes the ground, for the tour to fly as a pilot would.
    case EscapeBank: return director.escaping() ? director.bankTarget : NAN;
    case EscapePitch: return director.escaping() ? director.pitchTarget : NAN;
  }
  if (id == SimFaultCount) return simFaultCount;
  if (id >= SimFaultSystem && id < SimFaultSystem + simFaultGroupCount) return simFaultSystemRow[id - SimFaultSystem];
  if (id == SimFaultTab) return simFaultGroup;
  if (id == SimFaultGroups) return simFaultGroupCount;
  if (id >= SimFaultStarts && id < SimFaultStarts + simFaultCount) return simFaultNormal(id - SimFaultStarts);
  if (id >= SimFaultGroupOf && id < SimFaultGroupOf + simFaultCount) return simFaultNames[id - SimFaultGroupOf].group;
  if (id >= SimFault && id < SimFaultGroupOf)
    if (bool* fault = simFault(id - SimFault)) return *fault;
  return NAN;
}
// 0: the alert on the display, 1: what the voice last said.
EXPORT("text") const char* text(int id) {
  if (id == 0) return alerts.text ? alerts.text : "";
  if (id == 1) return speech.clip ? speech.clip->spoken : "";
  // A fault's name (150 and on), what it does (250 and on), and a group's name (350 and on).
  if (id >= SimFault && id < SimFault + simFaultCount) return simFaultNames[id - SimFault].name;
  if (id >= SimFaultGroupOf && id < SimFaultGroupOf + simFaultCount) return simFaultNames[id - SimFaultGroupOf].what;
  if (id >= SimFaultStarts && id < SimFaultStarts + simFaultGroupCount) return simFaultGroupNames[id - SimFaultStarts];
  return "";
}

// ---- The page's own: the region, a place to fly from, and a leg to fly ------------------------
EXPORT("regionBuffer") uint8_t* regionBuffer(uint32_t bytes) {
  regionstore::closed();
  region::clear();  // The last region's runways and obstacles live in the blob about to go.
  free(region::blob);
  region::blob = static_cast<uint8_t*>(malloc(bytes));
  region::blobSize = region::blob ? bytes : 0;
  return region::blob;
}
// The number of chunks the region holds, or -1 when it is not one.
EXPORT("regionReady") int regionReady() {
  if (!region::open()) return -1;
  regionstore::opened();
  return int(region::chunkCount);
}
// Back to no region at all: the panel without a card.
EXPORT("regionClear") void regionClear() {
  regionstore::closed();
  region::clear();
  free(region::blob);
  region::blob = nullptr;
  region::blobSize = 0;
}
// As the panel's USB 'O': the simulator at a place, `feet` above the geoid, on a true heading,
// level at 80 % load, over the region's ground when there is one (50 ft over it at least).
// `pitch` is from the level attitude.
EXPORT("origin") void origin(double latitude, double longitude, float feet, float heading, float bank, float pitch) {
  act(UseSim, 0);
  act(LowReset, 0);
  placeSim(latitude, longitude, feet, NAN);
  flight.heading = fmodf(heading + 360, 360);
  flight.commandBank = bank;
  flight.commandPitch += pitch;  // From the attitude that holds level at the cruise load.
  inFlight();
  airGroundState = AirGround{};  // Told afresh from the new place: it would hold the old answer for a second.
  page = Instrument;
}
// Power-on where the simulator is: the start-up the panel runs at switch-on, its checks following the simulator's
// sensors as they come up, the pod's a few seconds after the panel's (PodWake). Switched on in flight.
EXPORT("bootHere") void bootHere() {
  page = Instrument;
  simSensors.powerUp(hostMillis);  // The pod switched on with it, so it wakes a few seconds after.
  headingFusion.restart();         // As at power-on: nothing of the heading kept but the compass card.
  startBoot(hostMillis);
}
// The airspace around the region: a cut of airspace.bin (web/refresh/airspace.py), read from
// memory as Airspace.h reads the card's file.
uint8_t* airspaceBlob = nullptr;
size_t airspaceBytes = 0;
EXPORT("airspaceBuffer") uint8_t* airspaceBuffer(uint32_t bytes) {
  airspaceBlob = static_cast<uint8_t*>(malloc(bytes));
  airspaceBytes = airspaceBlob ? bytes : 0;
  return airspaceBlob;
}
// The number of airspaces it holds, or -1 when it is not a store: checked as the card's file is,
// its checksum with the rest (airspace::adopt).
EXPORT("airspaceReady") int airspaceReady() {
  const airspace::Store* s = airspaceBlob ? airspace::adopt(airspaceBlob, airspaceBytes) : nullptr;
  if (!s) return -1;
  airspace::publish(s);
  return int(s->count);
}
// The approaches, as the panel reads them from its card: the page serves /sdcard/approach/approaches.bin.
// The number of airports it holds, or -1 when there is no pack.
EXPORT("approachOpen") int approachOpen() {
  return approachpack::open("/sdcard") ? int(approachpack::pack.count) : -1;
}
char identBuffer[8];  // An identifier from the page.
EXPORT("identBuffer") char* identPointer() {
  return identBuffer;
}
// Direct to the aerodrome named in identBuffer: 1, or 0 when there is none. `clear` ends the leg.
EXPORT("directTo") int directTo(int clear) {
  if (clear) {
    leg = ActiveLeg{};
    return 1;
  }
  identBuffer[sizeof(identBuffer) - 1] = 0;
  for (unsigned i = 0; i < navdata::airportCount; i++)
    if (!strcmp(navdata::airports[i].ident, identBuffer)) {
      flyDirect(airportWaypoint(i), -1);
      return 1;
    }
  return 0;
}

// ---- The phone link, for the app beside the panel ---------------------------------------------
// The showcase runs the app's flight display (web/app) beside the panel. The two talk the phone
// link as a phone and a panel do (PhoneLink.h): the page carries each datagram from one to the
// other where a panel's radio would send it. The panel's side here is PhoneRadio.cpp's, with the
// page for the network.
EXPORT("phoneInBuffer") uint8_t* phoneInBuffer() {
  return phoneIn;
}
EXPORT("phoneOutBuffer") const uint8_t* phoneOutBuffer() {
  return phoneOut;
}
// A datagram from the phone, `n` bytes in phoneIn. The length of the panel's answer in phoneOut, or 0.
EXPORT("phoneReceive") int phoneReceive(int n) {
  phoneStreaming = true;
  bool adopt = false;
  size_t reply = phonelink::receive(phoneIn, size_t(n), hostMillis, phoneOut, sizeof(phoneOut), adopt, phoneAdopted);
  if (adopt) phoneAdopted = true;
  return int(reply);
}
// The next datagram due to the phone, in phoneOut: its length, or 0 when none is due.
EXPORT("phoneNext") int phoneNext() {
  return phoneAdopted ? int(phonelink::next(phoneOut, sizeof(phoneOut), hostMillis)) : 0;
}
// The pairing code's text, as the code on the Phone page holds it.
EXPORT("phonePairing") const char* phonePairing() {
  static char text[160];
  phonelink::pairingText(text, sizeof(text));
  return text;
}

// ---- The terrain, as the app reads it (app/android/.../cpp/th_jni.cpp) -------------------------
int32_t levelsOut[4 * terrain::levels];
// Where the region has terrain, a level at a time: first row, first column, rows, columns. Null without one.
EXPORT("appRegionLevels") const int32_t* appRegionLevels() {
  if (!terrain::fetch) return nullptr;
  for (int k = 0; k < terrain::levels; k++) {
    levelsOut[4 * k] = region::level[k].row;
    levelsOut[4 * k + 1] = region::level[k].col;
    levelsOut[4 * k + 2] = region::level[k].rows;
    levelsOut[4 * k + 3] = region::level[k].cols;
  }
  return levelsOut;
}
int16_t heightsOut[256 * 256];
// `n` by `n` samples at one level, every `step`th from (row, col), into heightsOut. 1 when any is land.
EXPORT("appHeights") int appHeights(int level, int row, int col, int n, int step) {
  if (!terrain::fetch || level < 0 || level >= terrain::levels || n * n > int(sizeof(heightsOut) / 2)) return -1;
  bool land = false;
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++) {
      int16_t h = region::at(level, long(row) + long(y) * step, long(col) + long(x) * step);
      heightsOut[y * n + x] = h;
      land |= h != 1;
    }
  return land;
}
// What the region knows of a chunk, as the app's ground cache says it (tools/phone/GroundCache.h):
// 0 heights, 1 water, 254 nothing (outside the region's box at that level).
EXPORT("appGroundKind") int appGroundKind(int level, int row, int col) {
  if (!terrain::fetch || level < 0 || level >= terrain::levels) return 254;
  const region::Level& l = region::level[level];
  long r = row - l.row, c = col - l.col;
  if (r < 0 || c < 0 || r >= l.rows || c >= l.cols) return 254;
  return l.index[r * l.cols + c] < 0 ? 1 : 0;
}
EXPORT("appHeightsBuffer") const int16_t* appHeightsBuffer() {
  return heightsOut;
}
EXPORT("appGround") float appGround(double latitude, double longitude) {
  return terrain::fetch ? region::height(latitude, longitude) : NAN;
}
// The region's runways (32 bytes each) and obstacles (12 bytes each), as the store has them.
EXPORT("appRunways") const void* appRunways() {
  return terrain::runways;
}
EXPORT("appRunwayBytes") int appRunwayBytes() {
  return terrain::runways ? int(terrain::runwayCount * sizeof(terrain::Runway)) : 0;
}
EXPORT("appObstacles") const void* appObstacles() {
  return terrain::obstacleSet ? terrain::obstacleSet->data : nullptr;
}
EXPORT("appObstacleBytes") int appObstacleBytes() {
  return terrain::obstacleSet ? int(terrain::obstacleSet->count * sizeof(terrain::Obstacle)) : 0;
}

// ---- The airspace, as the app reads it (th_jni.cpp: airspaceSerial, airspaceIn, airspaceWords) ---
// The page's app asks the panel's program beside it what the phone's app asks its own copy of the
// panel's code, and is answered in the same numbers and words.
//
// Which store is in: 0 without one, else a number that changes with each store taken.
EXPORT("appAirspaceSerial") int appAirspaceSerial() {
  static const airspace::Store* seen = nullptr;
  static int serial = 0;
  const airspace::Store* s = airspace::store();
  if (s != seen) seen = s, serial++;
  return s ? serial : 0;
}
int32_t* airOut = nullptr;
size_t airOutRoom = 0, airOutCount = 0;
inline bool airOutPut(const int32_t* v, size_t n) {
  if (airOutCount + n > airOutRoom) {
    size_t room = (airOutCount + n) * 2 + 1024;
    int32_t* grown = static_cast<int32_t*>(realloc(airOut, room * sizeof(int32_t)));
    if (!grown) return false;
    airOut = grown, airOutRoom = room;
  }
  memcpy(airOut + airOutCount, v, n * sizeof(int32_t));
  airOutCount += n;
  return true;
}
// The airspace whose box touches the given one, as th_jni.cpp's airspaceIn gives it: the serial,
// the store's first day and the day it expires, how many airspaces follow, and each of them with
// its rings. How many numbers there are at appAirspaceBuffer, or 0 without a store or the room.
EXPORT("appAirspaceIn") int appAirspaceIn(double south, double west, double north, double east, int rangeNm, int least, int most) {
  const airspace::Store* s = airspace::store();
  airOutCount = 0;
  if (!s) return 0;
  auto millionths = [](double v, double lo, double hi) { return int32_t(lround(fmin(hi, fmax(lo, v)) * 1e6)); };
  int32_t bs = millionths(south, -90, 90), bn = millionths(north, -90, 90), bw = millionths(west, -180, 180), be = millionths(east, -180, 180);
  const int32_t head[4] = {appAirspaceSerial(), int32_t(s->effective), int32_t(s->expires), 0};
  bool whole = airOutPut(head, 4);
  int count = 0;
  for (int pass = 0; pass < 2 && whole; pass++)
    airspace::within(*s, bs, bw, bn, be, [&](uint32_t i, const airspace::Record& r) {
      if (!whole || airspace::matters(r.kind) != (pass == 0) || count >= most || !airShows(r, rangeNm)) return;
      if (r.north - r.south < least && r.east - r.west < least) return;
      const int32_t record[13] = {int32_t(i), int32_t(r.kind), int32_t(r.flags), int32_t(r.floorFt), int32_t(r.ceilingFt), int32_t(r.khz), r.south,
                                  r.west, r.north, r.east, r.labelLatitude, r.labelLongitude, int32_t(r.rings)};
      whole = airOutPut(record, 13);
      const int32_t* p = s->geometry + r.geometry / 4;
      for (unsigned k = 0; k < r.rings && whole; k++) {
        uint32_t n = uint32_t(*p);
        whole = airOutPut(p, 1 + 2 * n);
        p += 1 + 2 * n;
      }
      count++;
    });
  if (!whole) return 0;
  airOut[3] = count;
  return int(airOutCount);
}
EXPORT("appAirspaceBuffer") const int32_t* appAirspaceBuffer() {
  return airOut;
}
// Room for `n` numbers of airspaces in the store, for appAirspaceWords to be asked about.
int32_t* airAsked = nullptr;
EXPORT("appAirspaceAsk") int32_t* appAirspaceAsk(int n) {
  free(airAsked);
  airAsked = static_cast<int32_t*>(malloc(size_t(n > 0 ? n : 1) * sizeof(int32_t)));
  return airAsked;
}
// The words of the `n` airspaces at appAirspaceAsk, a line each, as th_jni.cpp's airspaceWords
// gives them: ident, name, detail, times of use, how the panel says it, and its tower's frequency.
// How many bytes there are at appAirspaceWordsBuffer, or -1 when the store is no longer `serial`.
char* airWords = nullptr;
EXPORT("appAirspaceWords") int appAirspaceWords(int serial, int n) {
  const airspace::Store* s = airspace::store();
  if (!s || !airAsked || serial != appAirspaceSerial()) return -1;
  free(airWords);
  size_t room = size_t(n > 0 ? n : 0) * 480 + 1, used = 0;
  airWords = static_cast<char*>(malloc(room));
  if (!airWords) return -1;
  for (int k = 0; k < n; k++) {
    int32_t i = airAsked[k];
    if (i < 0 || uint32_t(i) >= s->count) {
      used += size_t(snprintf(airWords + used, room - used, "\t\t\t\t\t0\n"));
      continue;
    }
    const airspace::Record& r = s->records[i];
    char said[96];
    airspace::spoken(*s, r, said, sizeof(said));
    int wrote = snprintf(airWords + used, room - used, "%.60s\t%.90s\t%.120s\t%.90s\t%s\t%u\n", airspace::words(*s, r, airspace::Ident),
                         airspace::words(*s, r, airspace::Name), airspace::words(*s, r, airspace::Detail), airspace::words(*s, r, airspace::Times),
                         said, unsigned(airTowerKhz(r)));
    used += size_t(wrote);
  }
  airWords[used] = 0;
  return int(used);
}
EXPORT("appAirspaceWordsBuffer") const char* appAirspaceWordsBuffer() {
  return airWords;
}
}

#ifdef PROTOTYPE_CHECK
// Desktop run of the same code: every scene steps for a while and the alerts it raises are
// printed. Pass a folder to keep a frame of each as .rgb565 (tools/screens.py makes PNG).
#include <string>
int main(int argc, char** argv) {
  std::string folder = argc > 1 ? argv[1] : "";
  uint32_t now = 1000;
  auto run = [&](const char* name, uint32_t ms) {
    std::string seen, last;
    for (uint32_t end = now + ms; now < end; now += 16) {
      tick(now);
      const char* a = text(0);
      if (last != a) {
        last = a;
        if (*a) seen += std::string(seen.empty() ? "" : ", ") + a;
      }
    }
    printf("%-22s live=%d page=%d booting=%d alerts: %s\n", name, live, page, booting, seen.empty() ? "none" : seen.c_str());
    if (folder.empty()) return;
    FILE* f = fopen((folder + "/" + name + ".rgb565").c_str(), "wb");
    if (!f) return;
    fwrite(screen, sizeof(uint16_t), W * H, f);
    fclose(f);
  };
  start(now, 19 * 3600 + 41 * 60);
  // With a region (unzipped): fly the showcase's places instead, a frame of each.
  if (argc > 2) {
    FILE* f = fopen(argv[2], "rb");
    if (!f) return 1;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    fread(regionBuffer(uint32_t(size)), 1, size_t(size), f);
    fclose(f);
    printf("region: %d chunks, %u runways, %u obstacles\n", regionReady(), terrain::runwayCount,
           terrain::obstacleSet ? terrain::obstacleSet->count : 0);
    run("settle", 6000);
    struct Place {
      const char* name;
      double latitude, longitude;
      float feet, heading, bank, pitch;
      const char* direct;
      unsigned ms;
    } places[] = {
        {"seattle", 47.585, -122.420, 1400, 62, 0, 0, nullptr, 3000},
        {"rainier", 46.856, -121.825, 11000, 92, 0, 1, nullptr, 40000},
        {"sound", 47.330, -122.520, 7500, 128, 0, 0, nullptr, 3000},
        {"snoqualmie", 47.470, -121.700, 6500, 112, -8, 0, nullptr, 3000},
        {"tiger", 47.505, -122.130, 2900, 88, 0, 0, nullptr, 6000},
        {"approach", 47.600, -122.375, 1500, 146, 0, -2, "KBFI", 3000},
    };
    for (const Place& p : places) {
      origin(p.latitude, p.longitude, p.feet, p.heading, p.bank, p.pitch);
      if (p.direct) {
        snprintf(identBuffer, sizeof(identBuffer), "%s", p.direct);
        directTo(0);
      }
      run(p.name, p.ms);
      printf("  %.4f %.4f %.0f ft, ground %.0f ft, impact %d\n", get(SimLatitude), get(SimLongitude), get(SimFeet),
             get(Ground), region::impact);
    }
    return 0;
  }
  run("boot-0.3s", 300);
  run("boot-1.5s", 1200);
  run("boot-5s", 3500);
  run("boot-12s", 7000);
  command('b', 1);
  run("live-cruise", 2000);
  set(Roll, 50);
  run("live-roll-50", 2500);
  set(Roll, 0);
  set(Load, 2.3f);
  set(Turn, 4);
  run("live-2g-turn", 2500);
  set(Load, 1);
  set(Turn, 0);
  command('b', 2);
  run("live-degraded", 6000);
  set(Attitude, 0);
  run("live-no-attitude", 2000);
  command('B', 1);
  run("boot-attitude-late", 2500);
  static const char* scenes[] = {"sim-level", "sim-rate-one", "sim-steep", "sim-climb", "sim-descent", "sim-overbank",
                                 "sim-nose-high", "sim-nose-low", "sim-stall", "sim-terrain", "sim-low"};
  for (int i = 0; i < 11; i++) {
    command('s', i);
    run(scenes[i], i >= 8 ? 20000 : 6000);
  }
  command('s', 0);
  touchEvent(0, 400, 200);
  touchEvent(1, 500, 170);
  run("sim-dragged", 500);
  printf("dragged: bank=%.1f pitch=%.1f\n", flight.bank, flight.pitch);
  touchEvent(2, 500, 170);
  for (int c : {'1', '2', '3', '4', '5', '6', 'D', 'P', 'A'}) {
    command(c, 0);
    char name[16];
    snprintf(name, sizeof(name), "page-%c", c);
    run(name, 200);
  }
  return 0;
}
#endif
