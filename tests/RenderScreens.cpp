// Renders the panel's screens on a desktop with sample inputs, and checks that no drawing
// call writes outside the frame. Build with a C++17 compiler:
//   -I tests/host -I firmware/libraries/PodLink/src
// Usage: RenderScreens <output folder>   (tools/screens.py turns the dumps into PNG)
#include <Arduino.h>
#include <Preferences.h>
#include <algorithm>
#include <cassert>
#include <string>
#include <vector>
#include <filesystem>

uint32_t hostMillis = 600000;
// Every text the display draws passes Glass.h's hook, and is kept while a check has asked for it (textsDrawn):
// a Settings pane's rows are then read as words, not saved as a picture. Flights.cpp has its own hook.
static std::vector<std::string>* drawnTexts = nullptr;
#ifndef GLASS_TEXT_SEEN
inline void textDrawn(const char* s) {
  if (drawnTexts) drawnTexts->push_back(s);
}
#define GLASS_TEXT_SEEN(s) ::textDrawn(s)
#endif
#include "../firmware/panel/PanelScreens.h"

PodStatus hostPod{};
PodStatus readPodStatus() {
  return hostPod;
}
bool selectPod(const char* id) {
  snprintf(hostPod.paired, sizeof(hostPod.paired), "%s", id);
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
// The phone's network (PhoneRadio.h): none here. The scenes set what the radio would report.
PhoneRadioStatus hostPhoneRadio{};
PhoneRadioStatus readPhoneRadio() {
  return hostPhoneRadio;
}
void requestCompassSave() {}
// What the panel last asked of the sensor's own magnetometer calibration (CabinSensors.h).
bool hostMagSelfCalibration = true;
void setMagnetometerSelfCalibration(bool on) {
  hostMagSelfCalibration = on;
}
void applyCabinMount(const Mount&) {}
// No cabin attitude sensor on the desktop: the live scenes set what it would have given.
double cabinDownAt(uint32_t) {
  return NAN;
}
float lastAttitudeSpeed = NAN;  // What the attitude filter was last given, m/s.
void setAttitudeSpeed(float metresPerSecond, float, float, float) {
  lastAttitudeSpeed = metresPerSecond;
}
bool backlight() {
  return true;
}
bool beginSound() {
  return true;
}
bool sayPhrase(const char*, bool) {
  return true;
}
bool voiceIntact = true;  // What the phrases' checksum is taken to say (voiceClipsIntact): a check may fail it.
bool voiceClipsIntact() {
  return voiceIntact;
}
void playChime() {}
void playCapture() {}
void playAllHeld() {}
void playTick() {}
bool soundPlaying() {
  return false;
}
void setSoundGain(float) {}

constexpr int guard = 8 * W;
alignas(8) static uint16_t memory[guard + W * H + guard];
static std::string folder;
static int failures = 0;

void checkGuards(const char* scene) {
  for (int i = 0; i < guard; i++)
    if (memory[i] != 0xdead || memory[guard + W * H + i] != 0xdead) {
      printf("FAIL %s: wrote outside the frame\n", scene);
      failures++;
      for (int k = 0; k < guard; k++) memory[k] = memory[guard + W * H + k] = 0xdead;
      return;
    }
}
// The panel draws each frame as bands in a small buffer (panel.ino). Every band must
// stay inside its own rows, and together they must equal the frame drawn in one piece.
void checkBands(const char* scene) {
  constexpr int rows = 80;
  alignas(8) static uint16_t band[guard + rows * W + guard], pieces[W * H];
  uint16_t* whole = frame;
  for (int top = 0; top < H; top += rows) {
    for (int i = 0; i < guard; i++) band[i] = band[guard + rows * W + i] = 0xdead;
    frame = band + guard - top * W;
    {
      Clip clip(0, top, W, rows);
      drawPage();
    }
    for (int i = 0; i < guard; i++)
      if (band[i] != 0xdead || band[guard + rows * W + i] != 0xdead) {
        printf("FAIL %s: the band at row %d wrote outside itself\n", scene, top);
        failures++;
        break;
      }
    memcpy(pieces + top * W, band + guard, rows * W * sizeof(uint16_t));
  }
  frame = whole;
  if (memcmp(pieces, whole, sizeof(pieces))) {
    int count = 0, firstX = -1, firstY = -1;
    for (int i = 0; i < W * H; i++)
      if (pieces[i] != whole[i] && !count++) {
        firstX = i % W;
        firstY = i / W;
      }
    printf("FAIL %s: drawn in bands, %d pixels differ from the whole frame, the first at %d,%d\n", scene, count, firstX,
           firstY);
    failures++;
  }
}
// What an explanation line breaks of the line's grammar (alerting.md, Its line), or nullptr: sentence case,
// no full stop, parts joined by " · " alone, thousands with a comma except a minimum as the plate writes it,
// and each figure with its unit. The page's own lines leave the unit off an altitude ("240 ft below 4,500",
// "Climb to 3,000"), a minimum ("DA 770") and an altimeter setting ("GPS suggests 29.91"): only those may.
const char* lineGrammar(const char* s) {
  auto digit = [](char c) { return c >= '0' && c <= '9'; };
  auto lower = [](char c) { return c >= 'a' && c <= 'z'; };
  auto follows = [&](const char* at, const char* word) {
    size_t n = strlen(word);
    return size_t(at - s) >= n && !strncmp(at - n, word, n);
  };
  if (!*s || lower(*s) || *s == ' ') return "has a line that starts with neither a capital nor a figure";
  for (const char* p = s; *p; p++) {
    char before = p > s ? p[-1] : ' ';
    if (*p == '.' && !(digit(before) && digit(p[1]))) return "has a line with a full stop";
    if (*p == ',' && !(digit(before) && digit(p[1]))) return "has a line with a comma outside a figure";
    if (strchr(";:|()/!?", *p) || !strncmp(p, " - ", 3)) return "has a line with a separator other than the dot";
    if (!strncmp(p, DOT, 2) && (before != ' ' || p[2] != ' ')) return "has a line whose dot lacks its spaces";
    if (p > s && before == ' ' && *p >= 'A' && *p <= 'Z' && lower(p[1])) return "has a line not in sentence case";
    if (!digit(*p) || before != ' ') continue;
    // A figure: its digits, its thousands and its decimals, then its unit.
    const char* end = p;
    while (digit(*end)) end++;
    bool long_ = end - p > 3, comma = *end == ',', minimum = follows(p, "DA ");
    bool grouped = comma && digit(end[1]) && digit(end[2]) && digit(end[3]) && !digit(end[4]);
    if (minimum ? comma : long_ || comma != grouped)
      return "has a line with thousands not written as the rule has them";
    while (digit(*end) || ((*end == ',' || *end == '.') && digit(end[1]))) end++;
    bool unit = !strncmp(end, DEG, 2);
    for (const char* u : {" ft", " kt", " fpm", " NM", " g"})
      if (!strncmp(end, u, strlen(u)) && (!end[strlen(u)] || end[strlen(u)] == ' ')) unit = true;
    bool bare = minimum;  // And an altitude or a setting, after the word that says which.
    for (const char* word : {"below ", "above ", "to ", "suggests "}) bare = bare || follows(p, word);
    if (!unit && !bare) return "has a line with a figure without its unit";
    p = end - 1;
  }
  return nullptr;
}
// The alert up, against its row in alertSpecs (PanelAlerts.h): it has one, at its level. A warning has no
// explanation line. A caution or an advisory has its line once it has had time to fade in, the line fits its
// pill, and whenever it has one the line keeps the line's grammar.
void checkAlert(const char* scene) {
  // Proves part of ALR-021, ALR-022.
  if (!alerts.text) return;
  const AlertSpec* a = alertSpec(alerts.text);
  const char* detail = alertDetail();
  bool warning = alerts.level == PanelAlerts::Warning;
  const char* wrong = !a                                  ? "is not in alertSpecs"
                      : a->level != alerts.level          ? "is not at its level"
                      : warning                           ? (detail ? "is a warning with a line" : nullptr)
                      : detail && lineGrammar(detail)     ? lineGrammar(detail)
                      : frameNow - alerts.since < 500     ? nullptr
                      : !detail                           ? "has no explanation line"
                      : textWidth(b13, detail) + 28 > 440 ? "has a line too long"
                                                          : nullptr;
  if (!wrong) return;
  printf("FAIL %s: the alert %s %s%s%s\n", scene, alerts.text, wrong, detail ? ": " : "",
         detail ? detail : "");
  failures++;
}
void save(const char* name) {
  std::string kept = name;  // `name` may be a fmt() buffer that drawing reuses.
  const char* scene = kept.c_str();
  checkGuards(scene);
  checkBands(scene);
  checkAlert(scene);
  if (folder.empty()) return;
  FILE* f = fopen((folder + "/" + scene + ".rgb565").c_str(), "wb");
  assert(f);
  fwrite(frame, sizeof(uint16_t), W * H, f);
  fclose(f);
}
// The simulator's scenes here are drawing tests. The display is handed what the simulated
// sensors report once settled on the aircraft's state, without flying them there: the
// simulator's own path from the aircraft through its sensors is tested by flySim.
bool fixtureReadings = true;  // Off while the simulator flies through its own sensors (flySim).
void settleReadings() {
  if (live || !fixtureReadings) return;
  uint32_t now = millis();
  double latitude = simLatitudeNow(), longitude = simLongitudeNow();
  int8_t save = cabin.compassSave;
  cabin = CabinImu{};
  cabin.compassSave = save;
  cabin.bank = flight.bank;
  cabin.pitch = flight.pitch;
  cabin.yaw = remainderf(flight.heading, 360);
  cabin.poseAt = cabin.accelAt = cabin.turnAt = cabin.gyroAt = cabin.fieldAt = cabin.magAt = now;
  cabin.linearAt = cabin.gravityAt = now;
  cabin.turnRate = flight.turn;
  cabin.totalG = flight.load;
  cabin.accel[2] = 9.80665f * flight.load;  // Coordinated: the load goes through the floor.
  cabin.gravity[2] = 9.80665f;
  cabin.magQuality = cabin.fieldQuality = 3;
  cabin.magHorizontal = true;
  cabin.ahrsTrust = 1;
  float variation = magneticVariation(latitude, longitude, flight.altitude * .001f, 2026.93f);
  cabinHeading = HeadingSolution{};
  cabinHeading.source = NorthRef::Magnetic;
  cabinHeading.degrees = cabin.magnetic = fmodf(flight.heading - variation + 720, 360);
  headingRibbon.legend = int(lroundf(cabinHeading.degrees) + 360) % 360;
  liveIas = flight.ias;
  iasState = "LIVE";
  pressure.hPa = flight.pressure() * .01f;
  pressure.altitudeFt = pressureAltitudeFt(pressure.hPa);
  pressure.temperatureC = 21;
  pressure.at = now;
  altitudeTape.value = pressure.altitudeFt;  // Pressure altitude: the day's setting makes it true.
  verticalSpeed.fpm = flight.vertical * 60 / flight.foot;
  altitudeSource = AltitudeSource::Static;
  altitudeStandIn = false;
  bool integrity = gps.wantIntegrity;
  gps = CabinGps{};
  gps.wantIntegrity = integrity;
  gps.packets = 100;
  gps.bytes = 9200;
  gps.updated = gps.lastByte = gps.skyAt = gps.signalsAt = gps.securityAt = now;
  gps.fixType = 3;
  gps.satellites = 14;
  gps.valid = true;
  gps.latitude = latitude;
  gps.longitude = longitude;
  gps.knots = hypotf(flight.groundEast(), flight.groundNorth()) / flight.knot;
  gps.track = fmodf(atan2f(flight.groundEast(), flight.groundNorth()) / flight.rad + 360, 360);
  gps.courseAccuracy = 1;
  gps.altitudeFt = flight.altitude / flight.foot;
  gps.verticalAccuracyFt = 8;
  gps.horizontalAccuracyM = 1.4f;
  gps.climbFpm = verticalSpeed.fpm;
  gps.year = 2026;
  gps.month = 12;
  gps.day = 7;
  gps.hour = 15;
  gps.timeValid = gps.dateValid = true;
  gps.jamming = gps.spoofing = 1;
  // The beam reaches a little past where a real one is expected to.
  double down = laserDownFraction(flight.bank, flight.pitch);
  if (flight.height / flight.foot < HeightKeeper::laserReachFt + 300) {
    laserHeight = projectLaserRange(down > 0 ? flight.height / down : 0, down);
    aglState = isfinite(laserHeight.feet) ? "LIVE" : "TILT LIM";
  } else {
    laserHeight = LaserHeight{};
    aglState = "NO ECHO";
  }
}
void frameAt(uint32_t now) {
  settleReadings();
  // The scenes draw a panel whose terrain alerting works, and the desktop has no store: the notice
  // starts afresh each frame, or every scene flown for 5 s would say TERRAIN N/A. flySim leaves it be.
  terrainNotice = TerrainNotice{};
  prepareFrame(now);
}
// One frame of whichever page is showing.
void paint() {
  frameAt(millis());
  drawPage();
}
// The same, with every reading treated as long established: no arrival is mid-animation.
void show() {
  frameAt(millis());
  settleDisplay();
  paint();
}
// The texts one more drawing of the page writes, in the order drawn.
std::vector<std::string> textsDrawn() {
  std::vector<std::string> seen;
  drawnTexts = &seen;
  drawPage();
  drawnTexts = nullptr;
  return seen;
}
// The value a row of a Settings pane gives beside its name (dataRow draws the name, then the value).
std::string rowValue(const std::vector<std::string>& seen, const char* name) {
  for (size_t i = 0; i + 1 < seen.size(); i++)
    if (seen[i] == name) return seen[i + 1];
  return "(no such row)";
}
bool wasDrawn(const std::vector<std::string>& seen, const char* words) {
  return std::find(seen.begin(), seen.end(), words) != seen.end();
}
unsigned airportIndex(const char* ident) {
  for (unsigned i = 0; i < navdata::airportCount; i++)
    if (!strcmp(navdata::airports[i].ident, ident)) return i;
  assert(!"airport not in the database");
  return 0;
}
// Presses the control under the point, as a finger would.
void tap(int x, int y) {
  touchDown(x, y, millis());
  // On a target's head, strip or tape, as a finger taps it: held 60 ms (touchUp's tapLeastMs). Elsewhere no
  // time passes.
  if (directorDrag != NoDrag || dmapDragging) hostMillis += 60;
  touchUp();
}
// The control of the page as it is drawn now that does `action` (with `arg`, when one is given): the
// one painted last, as targetAt has it. -1 when the page has none.
int targetFor(Action action, int arg = -1) {
  for (int i = int(targetCount) - 1; i >= 0; i--)
    if (targets[i].action == action && (arg < 0 || targets[i].arg == uint8_t(arg))) return i;
  return -1;
}
struct Spot {
  int x, y;
};
// The middle of it, where a finger lands. It must be reachable there: no later control over it.
// `line` is the caller's, said when the page has no such control.
Spot spot(Action action, int arg = -1, int line = __builtin_LINE()) {
  drawPage();
  int i = targetFor(action, arg);
  if (i < 0) fprintf(stderr, "line %d: the page has no control for action %d, arg %d\n", line, int(action), arg);
  assert(i >= 0);
  Spot at{targets[i].x + targets[i].w / 2, targets[i].y + targets[i].h / 2};
  int hit = targetAt(at.x, at.y);
  bool reached = hit >= 0 && targets[hit].action == action && (arg < 0 || targets[hit].arg == uint8_t(arg));
  if (!reached) fprintf(stderr, "line %d: the control for action %d, arg %d is under another at %d,%d\n", line, int(action), arg, at.x, at.y);
  assert(reached);
  return at;
}
// Presses the control that does `action`, wherever the page has put it (as tests/flights' press).
void press(Action action, int arg = -1, int line = __builtin_LINE()) {
  Spot at = spot(action, arg, line);
  tap(at.x, at.y);
}
// The flight display's bar: the Menu cell at its left, the nav bar, which opens direct-to, and the
// Direct-to key in its right corner.
constexpr int barY = navSheet.y + navSheet.h / 2, menuCellX = menuSheet.x + menuSheet.w / 2, navBarX = navLeft + navWidth / 2;
constexpr int directKeyX = directCellX + directCellW / 2;
// Direct-to as it opens by itself: the key in the corner while nothing is flown, when the bar's columns are the
// nearest aerodromes' own keys (DirectNearest), and the bar's middle while a leg is.
void navBar() {
  tap(leg.active || approachFlown() ? navBarX : directKeyX, barY);
}
// A touch on the menu that is on none of it: the flight display, seen through it.
constexpr int menuOutsideY = (headH + menuFlyingY) / 2;
// The menu's tile `i` (menuSettings, menuEmergency), from the bar.
void menuTo(int i) {
  // As on the panel: the clock has moved on between the pass's reading of it and the touch,
  // and the frame is prepared with the reading. The menu shut in that frame once.
  uint32_t pass = hostMillis;
  hostMillis += 2;
  tap(menuCellX, barY);
  assert(menu.open);
  frameAt(pass);
  assert(menu.open);
  // The touch that opened it, landing again, is not an answer to it.
  tap(menuTileX(i) + menuTileW / 2, menuTileY + menuTileH / 2);
  tap(400, menuOutsideY);
  assert(menu.open && page == Instrument);
  hostMillis += menuGuardMs + 50;
  paint();
  tap(menuTileX(i) + menuTileW / 2, menuTileY + menuTileH / 2);
  assert(!menu.open);
}
// The middle of a row of the Emergency page, and of its End glide key.
inline int emergencyRowY(int row) {
  return emergencyRowsTop + row * emergencyRowH + 30;
}
void resetNavigation() {
  leg = ActiveLeg{};
  plan.count = 0;
  director.disengage();
  planSelected = -1;
  *query = 0;
  hitCount = 0;
  nearestAt = northAt = 0;
}

// A turn onto a direct-to leg in the simulator.
void simulatorFlight() {
  live = false;
  paused = false;
  booting = false;
  page = Instrument;
  alerts = PanelAlerts{};
  resetNavigation();
  flight.reset(1210);
  flight.windEast = flight.windNorth = flight.gustiness = 0;  // Still air: the scenes are drawn as before.
  flight.commandBank = flight.bank = -12;
  flight.commandPitch = flight.pitch = 2;
  flight.heading = 245;
  flight.ias = 112;
  flight.forward = 118 * flight.knot;
  flight.vertical = 500 * flight.foot / 60;
  flight.turn = -2;
  flight.load = 1.02f;
  baroSetting = 3021;
  baroOffsetFt = altitudeOffset(baroSetting);
  flight.seaLevelPa = 3021 * 33.86389f;  // The day's air, so 30.21 is the right setting and reads true.
  settleReadings();
  stepPanel(millis());
  flyDirect(airportWaypoint(airportIndex("CZBA")), -1);
  // As if the leg had begun 21 miles out, a little north of the straight line.
  leg.fromLatitude = 43.82;
  leg.fromLongitude = -79.30;
  leg.lengthNm = float(directLeg(leg.fromLatitude, leg.fromLongitude, leg.to.latitude, leg.to.longitude).nauticalMiles);
}
// The sky over Toronto as the F10 might see it: 22 satellites heard, 14 used, 9 of them on L1
// and L5, with SBAS corrections and a Galileo-authenticated fix.
void fillSky() {
  struct S {
    uint8_t gnss, sv, cno;
    int8_t elevation;
    int16_t azimuth;
    bool used, dual;
  };
  const S sky[] = {{0, 2, 44, 62, 48, true, true},    {0, 5, 41, 35, 292, true, true},  {0, 12, 38, 18, 205, true, false},
                   {0, 15, 36, 71, 140, true, false}, {0, 18, 22, 9, 330, false, false}, {0, 24, 45, 44, 98, true, true},
                   {0, 25, 30, 25, 250, true, true},  {0, 29, 0, 4, 20, false, false},   {2, 3, 42, 55, 175, true, true},
                   {2, 8, 39, 30, 60, true, true},    {2, 13, 33, 21, 310, true, false}, {2, 21, 19, 12, 120, false, false},
                   {2, 26, 40, 66, 260, true, true},  {3, 19, 35, 40, 30, true, true},   {3, 22, 31, 28, 215, true, false},
                   {3, 37, 17, 8, 160, false, false}, {1, 131, 38, 33, 225, false, false}, {1, 133, 37, 30, 235, true, false},
                   {0, 10, 25, 15, 85, false, false}, {2, 30, 0, 2, 350, false, false},  {3, 45, 26, 50, 340, true, false},
                   {0, 32, 21, 11, 15, false, false}};
  gps.skyCount = 0;
  for (const S& s : sky) gps.sky[gps.skyCount++] = {s.gnss, s.sv, s.cno, s.elevation, s.azimuth, s.used, s.dual};
  gps.skyAt = gps.signalsAt = gps.securityAt = millis();
  gps.satellites = 14;
  gps.corrected = gps.authenticated = true;
  gps.horizontalAccuracyM = 1.6f;
  gps.pdop = 1.1f;
  gps.jamming = gps.spoofing = 1;
}
// The bench: cabin sensors live, pod linked, parked with a GPS fix.
void liveBench() {
  uint32_t now = millis();
  live = true;
  booting = false;
  page = Instrument;
  alerts = PanelAlerts{};
  airGroundState = AirGround{};
  resetNavigation();
  lastFix = RememberedFix{};
  positionKeeper = PositionKeeper{};  // As after a power cycle.
  gt = 0x5d;
  cabin = CabinImu{};
  cabin.bank = .4f;
  cabin.pitch = .7f;
  cabin.yaw = 0;
  cabin.poseAt = cabin.accelAt = cabin.turnAt = cabin.gyroAt = cabin.fieldAt = cabin.magAt = now;
  cabin.linearAt = cabin.gravityAt = now;
  cabin.totalG = 1;
  cabin.accel[0] = .12f;
  cabin.accel[1] = .07f;
  cabin.accel[2] = 9.8f;
  cabin.gravity[2] = 9.8f;
  cabin.field[0] = 18.2f;
  cabin.field[1] = -4.1f;
  cabin.field[2] = -47.6f;
  cabin.magQuality = cabin.fieldQuality = 3;
  cabin.magnetic = 245;
  cabin.magHorizontal = true;
  cabin.ahrsTrust = .97f;
  cabinHeading = HeadingSolution{};
  cabinHeading.degrees = 245;
  cabinHeading.source = NorthRef::Magnetic;
  headingRibbon.legend = 245;
  localFieldBearing = 244;
  pressure = {1014.83f, -44, 22.4f, now};
  light = {412, now};
  gps = CabinGps{};
  gps.packets = 100;
  gps.bytes = 9200;
  gps.updated = gps.lastByte = now;
  gps.fixType = 3;
  gps.satellites = 9;
  gps.valid = true;
  gps.latitude = 43.6275;
  gps.longitude = -79.3962;
  gps.knots = 0;
  gps.altitudeFt = 262;
  gps.verticalAccuracyFt = 18;
  gps.year = 2026;
  gps.month = 12;
  gps.day = 6;
  gps.hour = 19;
  gps.minute = 41;
  gps.timeValid = gps.dateValid = true;
  snprintf(gps.software, sizeof(gps.software), "EXT SPGL1L5 6.00 (041e8a)");
  fillSky();
  liveIas = 0;
  iasState = aglState = "LIVE";
  altitudeTape.value = 250;
  altitudeSource = AltitudeSource::Static;
  verticalSpeed.fpm = 0;
  laserHeight = {17.1, false, false, false};
  hostPod = PodStatus{};
  snprintf(hostPod.paired, sizeof(hostPod.paired), "TH-Pod-5A5BF9");
  hostPod.ready = hostPod.connected = hostPod.synchronized = true;
  hostPod.receivedAt = now;
  hostPod.sessionAt = now - 60000;
  hostPod.rttMs = 10;
  hostPod.samples = 4120;
  hostPod.knownSensors = hostPod.sessionSensors = PodLink::allSensors;
  auto& r = hostPod.reply;
  r.version = PodLink::version;
  r.sensors = PodLink::allSensors;
  r.podTxMs = r.pressureMs = r.uartMs = r.airspeedMs = r.pitotReadMs = r.airTempMs = 5000;
  r.airTempCentiC = 1840;
  r.humidityCentiPct = 6230;
  probeAirC = 18.4f;  // Standing still: the SHT41 reads the air.
  outsideHumidity = 62.3f;
  airTemp = AirTempFeed{};
  airTemp.update(now, 0, 1014.4f, probeAirC, 22.6f, 21);
  outsideAirC = airTemp.celsius;
  airTempStandIn = nullptr;
  r.periodMs = 100;
  r.pressurePa = 101440;
  r.temperatureCentiC = 2260;
  r.rangeDm = 52;
  r.airspeedCentiKt = 0;
  r.differentialPa = 0;
  r.zeroCounts = 8082;
  r.diag.laser = PodLink::Measured;
  r.diag.laserCount = 8;
  r.diag.airCount = 4;
  r.diag.bmpAddress = 0x47;
  r.diag.bootSeen = r.diag.bootStatus = 1;
  r.diag.angleState = PodLink::AngleValid;
}
// Cruising on the cabin sensors: 118 kt at 4,500 ft on a track of 250 true.
void liveCruise() {
  liveBench();
  cabin.bank = 0;
  cabin.pitch = 1.5f;
  liveIas = 112;
  altitudeTape.value = 4500 - baroOffsetFt;
  laserHeight = LaserHeight{};
  aglState = "NO ECHO";
  gps.knots = 118;
  gps.track = 250;
  gps.courseAccuracy = 2;
  gps.altitudeFt = 4540;
  cabinHeading.degrees = 262;  // Magnetic, with about ten degrees of westerly variation and a little drift.
  headingRibbon.legend = 262;
}
// What the live sources would refresh by themselves, after the clock has been moved on.
void keepLive() {
  uint32_t now = millis();
  cabin.poseAt = cabin.accelAt = cabin.turnAt = cabin.gyroAt = cabin.fieldAt = cabin.magAt = now;
  cabin.linearAt = cabin.gravityAt = now;
  pressure.at = light.at = now;
  gps.updated = gps.lastByte = gps.skyAt = gps.signalsAt = gps.securityAt = now;
}
void runFor(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 200) {
    hostMillis += 200;
    keepLive();
    frameAt(millis());
  }
}
// When the GPS gives no position: parked on the last one, then lost in flight with the leg
// flown on dead reckoning, then interference.
void gpsScenes() {
  // The director scenes before may leave a target sheet open, and the bench clock starts again
  // here, so the sheet's five-second close would never come.
  editor = EditorState{};
  // Proves part of SNS-043, SNS-052.
  // Parked, the receiver searching indoors: the last position, plainly. Nothing to alarm.
  liveBench();
  show();
  gps.valid = false;
  gps.satellites = 3;
  gps.skyCount = 0;
  show();
  assert(shown.placeSource == PositionSource::Last && shown.place && nearest.known && !alerts.text);
  assert(north.magnetic && shown.course && shown.courseFromNose);
  save("live-parked-last");
  // A leg chosen there is steered from it: the director's NAV mode engages before taxi.
  flyDirect(airportWaypoint(airportIndex("CZBA")), -1);
  show();
  director.engage(directorInputs());
  assert(director.selectNav(directorInputs()) && director.lateral == FlightDirector::Nav);
  show();
  assert(navNow.valid && navNow.stale && !navNow.reckoned && isfinite(navNow.turn));
  save("live-parked-nav");
  resetNavigation();
  // Proves part of SNS-052.
  // A jamming warning on the ground (the monitor gives them indoors): the GPS page's business,
  // not the flight display's.
  gps.jamming = 2;
  gps.securityAt = millis();
  runFor(5000);
  show();
  assert(gps.jammed() && !positionKeeper.flying && !alerts.text && strcmp(positionWords(shown).detail, "JAMMING INDICATED"));
  gps.jamming = 1;

  // Cruising toward CZBA with the fix, long enough to learn the wind.
  liveCruise();
  fillSky();
  show();
  flyDirect(airportWaypoint(airportIndex("CZBA")), -1);
  show();
  director.engage(directorInputs());
  director.selectNav(directorInputs());
  runFor(30000);
  show();
  assert(positionKeeper.flying && positionKeeper.windKnown() && shown.placeSource == PositionSource::Gps);
  assert(director.lateral == FlightDirector::Nav && !alerts.text);
  // Proves ALR-089, SNS-049.
  // Proves part of SNS-046.
  // The fix goes. One caution, said once; the leg carries on, on dead reckoning.
  gps.valid = false;
  gps.satellites = 2;
  runFor(1000);
  show();
  assert(shown.placeSource == PositionSource::DeadReckoning && navNow.valid && navNow.reckoned);
  assert(alerts.text && !strcmp(alerts.text, "GPS LOST") && alerts.level == PanelAlerts::Caution);
  assert(director.lateral == FlightDirector::Nav && directorInputs().leg);
  save("live-gps-lost");
  // Proves part of SNS-051.
  // Three minutes on: quiet, with DR where the leg's progress was and on the outside view.
  runFor(180000);
  show();
  assert(shown.placeSource == PositionSource::DeadReckoning && !alerts.text && director.lateral == FlightDirector::Nav);
  assert(positionKeeper.uncertaintyNm > .2f && positionKeeper.uncertaintyNm < 1);
  // The time since the fix went is the alert list's DR row, from when it went; the GPS chip says only how far out
  // the position may be.
  {
    const AlertEvent* dr = alertLog.openOne("DR", false);
    assert(dr && frameNow - dr->onAt >= 180000 && frameNow - dr->onAt < 183000);
    assert(!strncmp(gpsChip(shown).words, "DR " PLUSMINUS, 4));
  }
  save("live-dead-reckoning");
  // The fix comes back: GPS at once, and nothing said.
  gps.valid = true;
  gps.satellites = 11;
  runFor(1000);
  show();
  assert(shown.placeSource == PositionSource::Gps && navNow.valid && !navNow.stale && !alerts.text);
  // Proves SNS-168.
  // Back for 2 s is not back: gone again, it is not told again, and the alert list's DR row has it.
  runFor(1000);
  gps.valid = false;
  gps.satellites = 2;
  runFor(1000);
  show();
  assert(shown.placeSource == PositionSource::DeadReckoning && !alerts.text && alertLog.openOne("DR", false));
  // Back for over 30 s, it is: the next loss is told.
  gps.valid = true;
  gps.satellites = 11;
  runFor(31000);
  gps.valid = false;
  gps.satellites = 2;
  runFor(1000);
  show();
  assert(alerts.text && !strcmp(alerts.text, "GPS LOST"));
  gps.valid = true;
  gps.satellites = 11;
  runFor(9000);
  show();
  assert(shown.placeSource == PositionSource::Gps && !alerts.text);
  // Proves ALR-087.
  // Proves part of SNS-050.
  // Jamming reported while the fix holds: after 3 s, one caution, and the GPS page says so.
  gps.jamming = 2;
  runFor(4000);
  show();
  assert(alerts.text && !strcmp(alerts.text, "GPS INTERFERENCE"));
  // Proves part of ALR-088.
  // Its line is what the receiver reports, jamming or spoofing, and no more while the position stands.
  assert(alertDetail() && !strcmp(alertDetail(), "Jamming indicated"));
  gps.spoofing = 2;
  assert(gps.spoofed() && !strcmp(alertDetail(), "Spoofing indicated"));
  gps.spoofing = 1;
  // The alert list leaves out its own row while the banner says it, and has it back, its time from the start,
  // once the banner has gone.
  {
    ListRow rows[6];
    const FlightChips c = flightChips(shown);
    assert(c.position && !strcmp(c.position, "GPS INTERFERENCE") && !alertListRows(c, rows, alerts.text));
    assert(alertListRows(c, rows, nullptr) == 1 && alertLog.openOne("GPS INTERFERENCE", false));
  }
  save("live-gps-interference");
  page = Settings;
  tab = SystemsTab;
  systemRow = 4;
  show();
  save("settings-systems-gps-jammed");
  // In dead reckoning, the page says where the panel thinks it is and how sure it is.
  gps.jamming = 1;
  gps.valid = false;
  // Without a fix the receiver still hears satellites but uses none of them.
  for (uint8_t i = 0; i < gps.skyCount; ++i) gps.sky[i].used = gps.sky[i].dual = false;
  gps.dualCount = 0;
  runFor(120000);
  show();
  assert(shown.placeSource == PositionSource::DeadReckoning);
  save("settings-systems-gps-dr");
  page = Instrument;
  resetNavigation();
  // Proves SNS-047, ALR-090.
  // With no leg: the bar still gives the estimate at 19 minutes, and NO POSITION once it is given up at 20.
  // GPS LOST's line, were it up then, is "No position".
  while (positionKeeper.minutes(millis()) < 19) runFor(10000);
  show();
  assert(shown.placeSource == PositionSource::DeadReckoning && !wasDrawn(textsDrawn(), "NO POSITION"));
  while (positionKeeper.minutes(millis()) < 20.1f) runFor(10000);
  show();
  assert(shown.placeSource == PositionSource::None && wasDrawn(textsDrawn(), "NO POSITION"));
  assert(!strcmp(positionWords(shown).line, "NO POSITION"));
  {
    const PanelAlerts was = alerts;
    alerts.text = alertSpec("GPS LOST")->text;
    alerts.level = PanelAlerts::Caution;
    assert(alertDetail() && !strcmp(alertDetail(), "No position"));
    alerts = was;
  }
}
void flightScenes() {
  simulatorFlight();
  show();
  assert(navNow.valid && fabsf(navNow.crossTrackNm) < 30 && north.magnetic && north.variation < -8 && north.variation > -12);
  assert(!alerts.text);
  // A two degree a second turn to the left is on the heading strip in figures, and one G is unremarkable.
  assert(turnCue.written && turnCue.figure == 2 && loadRange == LoadNormal);
  save("flight");

  // Terrain alerts come from the terrain ahead, as in the air: TerrainScenes.cpp flies them.

  // Proves ALR-038.
  // Proves part of ALR-007.
  // Nose well down and banked: the one thing to do first, not three messages.
  simulatorFlight();
  flight.bank = 48;
  flight.pitch = -22;
  flight.vertical = -2400 * flight.foot / 60;
  show();
  assert(!strcmp(alerts.text, "ROLL LEFT") && alerts.level == PanelAlerts::Warning && alerts.cue == PanelAlerts::CueLeft);
  // A new warning flashes for under half a second, then holds still.
  assert(alerts.since == millis());
  paint();
  save("flight-warning-onset");
  flight.load = 2.3f;
  hostMillis += 590;
  show();
  assert(loadRange == LoadNormal);  // Well inside the limit load: the pill in ink.
  save("flight-unusual");

  // Proves ALR-036, ALR-040, ALR-044.
  // Proves part of ALR-007.
  // The other three directions, and a description that has none.
  flight.bank = -64;
  flight.pitch = -4;
  flight.load = 1.7f;
  show();
  assert(!strcmp(alerts.text, "ROLL RIGHT") && alerts.cue == PanelAlerts::CueRight && loadRange == LoadNormal);
  hostMillis += 330;
  show();
  save("flight-roll-right");
  flight.bank = 4;
  flight.pitch = -24;
  flight.load = 1.02f;
  show();
  assert(!strcmp(alerts.text, "PITCH UP") && alerts.cue == PanelAlerts::CueUp && loadRange == LoadNormal);
  hostMillis += 590;
  show();
  save("flight-pitch-up");
  flight.pitch = 33;
  flight.load = .4f;
  show();
  assert(!strcmp(alerts.text, "PITCH DOWN") && alerts.cue == PanelAlerts::CueDown && loadRange == LoadNormal);
  hostMillis += 460;
  show();
  save("flight-pitch-down");
  flight.pitch = 4;
  flight.bank = 50;
  flight.load = 1.45f;
  show();
  assert(!strcmp(alerts.text, "BANK ANGLE") && alerts.cue == PanelAlerts::NoCue);
  // Proves ALR-030, ALR-032, ALR-178, ALR-034, ALR-036, ALR-038, ALR-040, ALR-042, ALR-044.
  // Proves part of ALR-021.
  // The caution has its line. Each of the nine warnings, up in its place, has none: not its own, and not the
  // line the caution leaves behind.
  {
    assert(alertDetail() && !strcmp(alertDetail(), "Bank 50" DEG " right " DOT " limit 45" DEG));
    const PanelAlerts was = alerts;
    int warnings = 0;
    for (const AlertSpec& spec : alertSpecs) warnings += spec.level == PanelAlerts::Warning;
    assert(warnings == 9);
    for (const char* name : {"GROUND CONTACT", "STALL", "PULL UP", "OVERSPEED", "PITCH DOWN", "ROLL LEFT", "ROLL RIGHT",
                             "UNUSUAL ATTITUDE", "PITCH UP"}) {
      const AlertSpec* spec = alertSpec(name);
      assert(spec && spec->level == PanelAlerts::Warning);
      alerts.text = spec->text;
      alerts.level = PanelAlerts::Warning;
      assert(!alertDetail());
    }
    alerts = was;
  }
  flight.load = 1.3f;
  flight.turn = .2f;
  show();
  assert(loadRange == LoadNormal && !turnCue.written && !turnCue.bar);
  // The heading strip shows held turns only. Frames 50 ms apart, as the panel draws them.
  auto fly = [](float rate, uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 50) {
      flight.turn = rate;
      hostMillis += 50;
      frameAt(millis());
    }
  };
  // A wing rocking either way in rough air, 2 degrees a second each way: nothing appears.
  for (int i = 0; i < 20; i++) fly(i & 1 ? 2 : -2, 150);
  assert(!turnCue.bar && !turnCue.written && turnCue.presence == 0);
  // Proves part of SNS-019.
  // A turn that starts: the bar after a second, the figure after more, in half degrees.
  fly(2.2f, 600);
  assert(!turnCue.bar && !turnCue.written);
  fly(2.2f, 2400);
  assert(turnCue.bar && turnCue.presence == 1 && turnCue.written && turnCue.figure == 2);
  // Proves part of SNS-017.
  // The bar's end is where the nose will be in six seconds, on the strip's own scale of degrees: six times the
  // rate of this turn, 12 degrees on at 2 degrees a second, 18 at standard rate either way.
  assert(fabsf(turnCue.rate - 2.2f) < .2f && fabsf(turnPixels(turnCue.rate) - turnCue.rate * 6 * HPD) < .01f);
  assert(fabsf(turnPixels(.5f) - 3 * HPD) < .01f && fabsf(turnPixels(2) - 12 * HPD) < .01f);
  assert(fabsf(turnPixels(3) - 18 * HPD) < .01f && fabsf(turnPixels(-3) + 18 * HPD) < .01f);
  // Past 3 degrees a second each further degree a second is a third as long, 2 degrees of the strip, and the
  // bar never leaves the strip.
  assert(fabsf(turnPixels(4) - 20 * HPD) < .01f && fabsf(turnPixels(-6) + 24 * HPD) < .01f);
  assert(turnPixels(200) == 262 && turnPixels(-200) == -262 && 262 < 688 - CX);
  // Wandering a little inside the turn moves neither the figure nor the bar's presence.
  fly(2.4f, 1000);
  fly(2.0f, 1000);
  assert(turnCue.written && turnCue.figure == 2);
  // Easing to a shallow turn keeps it written, then rolling out takes it away, after a while.
  fly(1.2f, 3000);
  assert(turnCue.written && turnCue.figure == 1);
  // Proves part of SNS-019.
  // Under 1 degree a second it stays a while, then goes; a turn of 1.3 degrees a second has the bar and
  // never the figure.
  fly(.8f, 1000);
  assert(turnCue.written);
  fly(.8f, 2500);
  assert(!turnCue.written && turnCue.bar);
  fly(1.3f, 4000);
  assert(turnCue.bar && !turnCue.written);
  // Proves part of SNS-018.
  // Zones: standard rate lights its gate green; past it, steep or with a critical load, the rate is only a rate,
  // its bar and figure in ink, never coloured as a limit (the load has its own pill). Each frame is kept to look
  // at.
  flight.bank = 16;
  flight.load = 1.04f;
  fly(3.0f, 3000);
  assert(turnCue.zone == TurnCue::Standard && turnCue.standardLit == 1);
  paint();
  save("turn-standard");
  fly(3.55f, 1000);  // Inside the margin: still standard.
  assert(turnCue.zone == TurnCue::Standard);
  flight.bank = 34;
  flight.load = 1.2f;
  fly(7, 3000);
  assert(turnCue.zone == TurnCue::Brisk && turnCue.standardLit == 0);
  paint();
  {
    // The bar's end and the figure are ink: no amber or red on the strip.
    int coloured = 0;
    for (int y = 40; y < 58; y++)
      for (int x = stripLeft; x < stripRight; x++) {
        uint16_t c = frame[y * W + x];
        coloured += c == amber || c == warningRed;
      }
    assert(coloured == 0);
  }
  save("turn-steep");
  // A steep turn pulled to the limit load: 2.15 g, a 62 degree turn's, is well inside it (loadScenes).
  flight.bank = 62;
  flight.load = 3.9f;
  fly(9, 1500);
  assert(loadRange == LoadCritical && turnCue.zone == TurnCue::Brisk);
  paint();
  {
    int coloured = 0;
    for (int y = 40; y < 58; y++)
      for (int x = stripLeft; x < stripRight; x++) {
        uint16_t c = frame[y * W + x];
        coloured += c == amber || c == warningRed;
      }
    assert(coloured == 0);
  }
  save("turn-critical");
  flight.bank = 50;
  flight.load = 1.3f;
  fly(1.2f, 6000);
  assert(turnCue.zone == TurnCue::Below && turnCue.figure == 1);
  fly(.1f, 600);
  assert(turnCue.written && turnCue.bar);
  fly(.1f, 3000);
  assert(!turnCue.written && !turnCue.bar && turnCue.presence == 0);

  simulatorFlight();
  leg = ActiveLeg{};
  flight.bank = flight.pitch = flight.turn = 0;
  flight.vertical = 0;
  show();
  assert(nearest.known && !alerts.text);
  save("flight-level");
  // Proves SNS-027.
  // The vertical speed is written in steps of 50 ft/min: 574 is +550, 576 is +600, and so going down.
  {
    auto written = [](float fpm, const char* figure) {
      flight.vertical = fpm * flight.foot / 60;
      show();
      return fabsf(shown.vsFpm - fpm) < .5f && wasDrawn(textsDrawn(), figure);
    };
    assert(written(574, "+550") && written(576, "+600"));
    assert(written(-574, MINUS "550") && written(-576, MINUS "600"));
    assert(!written(574, "+574") && !written(574, "+570") && !written(574, "+600"));
    // Level flight shows no pill: it comes at 50 ft/min either way and stays down to 40.
    auto pill = [](float fpm) {
      flight.vertical = fpm * flight.foot / 60;
      show();
      return shown.vsPill;
    };
    assert(!pill(24) && !pill(45) && pill(55) && wasDrawn(textsDrawn(), "+50") && pill(45) && !pill(35));
    assert(!pill(-45) && pill(-52) && wasDrawn(textsDrawn(), MINUS "50") && !pill(-30) && !pill(0));
    flight.vertical = 0;
  }
  // The airspeed's trend: where it will be in six seconds, shown from 5 kt away and kept to 3. A steady
  // 1.5 kt a second is +9; 0.3 kt a second, or a gust, is nothing.
  {
    auto accelerate = [](float ktPerSecond, uint32_t ms) {
      for (uint32_t t = 0; t < ms; t += 50) {
        flight.ias += ktPerSecond * .05f;
        hostMillis += 50;
        frameAt(millis());
      }
      show();
    };
    float was = flight.ias;
    accelerate(0, 1000);
    assert(!shown.iasPill);
    accelerate(.3f, 4000);
    assert(!shown.iasPill);
    flight.ias += 4;
    accelerate(0, 200);
    flight.ias -= 4;
    accelerate(0, 400);
    assert(!shown.iasPill);
    accelerate(1.5f, 4000);
    assert(shown.iasPill && lroundf(shown.iasTrendKt) == 9 && speedTrendBar(shown).shown && speedTrendBar(shown).tint.tone == phonewire::Tone::Ink);
    // A bar on the speed tape, right of its coloured ranges, from the pointer up 9 kt: 27 px. No figure.
    assert(!wasDrawn(textsDrawn(), "+9"));
    save("speed-trend-up");
    accelerate(-1.5f, 6000);
    assert(shown.iasPill && lroundf(shown.iasTrendKt) == -9 && speedTrendBar(shown).shown && !wasDrawn(textsDrawn(), MINUS "9"));
    accelerate(0, 6000);
    assert(!shown.iasPill);
    // The airspeed as it is read is the pod's eased over half a second (ShownSpeed): a gust of 6 kt for a fifth of
    // a second moves the tape's figure by under 3 kt, a speed held is read to the knot within 3 s, and the pod's
    // own figure, which the alerts and the blackbox take, is not eased at all.
    {
      assert(fabsf(shown.iasShownKt - shown.iasKt) < .5f);
      float steady = shown.iasShownKt;
      flight.ias += 6;
      accelerate(0, 200);
      assert(shown.iasKt - steady > 3 && shown.iasShownKt - steady < 3 && shown.iasShownKt - steady > .5f);
      flight.ias -= 6;
      accelerate(0, 3000);
      assert(fabsf(shown.iasShownKt - steady) < .5f && fabsf(shown.iasKt - steady) < .5f);
      // From nothing and to nothing it is taken as it is: no figure creeping up from zero or down to it.
      ShownSpeed eased;
      assert(eased.step(0, 1000) == 0 && eased.step(22, 1100) == 22 && eased.step(26, 1200) > 22 && eased.step(26, 1200) < 26);
      assert(eased.step(0, 1300) == 0 && isnan(eased.step(NAN, 1400)) && eased.step(60, 1500) == 60);
      assert(eased.step(70, 1600) < 62 && eased.step(70, 3200) == 70);  // And after a second and a half with none.
    }
    flight.ias = was;
    accelerate(0, 1000);
  }
  // Proves part of SNS-004.
  // The flight path marker is drawn from 20 kt over the ground, and not under it.
  flight.forward = 19.5f * flight.knot;
  show();
  assert(shown.gs && shown.vs && fabsf(shown.gsKt - 19.5f) < .1f && isnan(pathMarkerX) && isnan(pathMarkerY));
  flight.forward = 20.5f * flight.knot;
  show();
  assert(fabsf(shown.gsKt - 20.5f) < .1f && isfinite(pathMarkerX) && isfinite(pathMarkerY));

  liveBench();
  show();
  assert(nearest.known && !strcmp(nearest.airport.ident, "CYTZ") && lastFix.known && fabs(lastFix.latitude - 43.6275) < 1e-9);
  save("live-bench");

  // Pod lost: airspeed, laser height and static pressure fall away; attitude stays. The GPS
  // has lost its fix as well, and the position it last gave still says where the aircraft is.
  liveIas = NAN;
  iasState = aglState = "POD LOST";
  laserHeight = LaserHeight{};
  altitudeSource = AltitudeSource::Cabin;
  gps.valid = false;
  cabinHeading.source = NorthRef::Estimate;
  show();
  assert(!shown.position && shown.place && shown.placeStale && nearest.known && !strcmp(nearest.airport.ident, "CYTZ"));
  save("live-degraded");
  // Proves SNS-016.
  // The heading's tag, as drawn: EST for the estimate, REL for yaw from the reference, none for the compass.
  {
    auto tags = [](NorthRef source) {
      cabinHeading.source = source;
      show();
      std::vector<std::string> seen = textsDrawn();
      return std::string(wasDrawn(seen, "EST") ? "EST" : "") + (wasDrawn(seen, "REL") ? "REL" : "") +
             (wasDrawn(seen, "M") ? "M" : "");
    };
    assert(tags(NorthRef::Estimate) == "EST" && !strcmp(shown.hdgTag, "EST"));
    assert(tags(NorthRef::Relative) == "REL" && !strcmp(shown.hdgTag, "REL"));
    assert(tags(NorthRef::Magnetic) == "" && !*shown.hdgTag);
    cabinHeading.source = NorthRef::Estimate;
  }

  draftBaro = baroSetting;
  page = Altimeter;
  show();
  save("altimeter");
  page = Instrument;
}
// Power-on: the flight display from the first frame, each instrument joining as its source arrives.
void startupScenes() {
  liveBench();
  uint32_t start = millis();
  PodStatus linked = hostPod;
  CabinGps fixed = gps;
  auto at = [&](uint32_t ms) {
    hostMillis = start + ms;
    // The times the bench panel reports for itself (USB 'b').
    cabin.poseAt = cabin.accelAt = cabin.turnAt = ms > 385 ? hostMillis : 0;
    pressure.at = ms > 360 ? hostMillis : 0;
    gps = fixed;
    gps.updated = gps.lastByte = ms > 500 ? hostMillis : 0;
    gps.packets = ms > 500 ? 20 : 0;
    gps.valid = ms > 9000;
    gps.satellites = ms > 9000 ? 9 : ms > 4000 ? 3 : 0;
    cabinHeading.degrees = ms > 385 ? 245 : NAN;
    cabinHeading.source = ms > 2500 ? NorthRef::Magnetic : ms > 385 ? NorthRef::Estimate : NorthRef::Missing;
    cabin.magQuality = ms > 2500 ? 3 : 1;
    hostPod = linked;
    hostPod.receivedAt = hostMillis;
    hostPod.sessionAt = start + 3000;
    if (ms < 3000) {
      hostPod.connected = false;
      hostPod.receivedAt = 0;
    }
    if (ms < 4200) hostPod.reply.sensors = 0;
    altitudeSource = ms > 5200 ? AltitudeSource::Static : ms > 360 ? AltitudeSource::Cabin : AltitudeSource::None;
    liveIas = ms > 4200 ? 0 : NAN;
    iasState = aglState = ms > 4200 ? "LIVE" : "LINKING";
    laserHeight = ms > 4200 ? LaserHeight{17.1, false, false, false} : LaserHeight{};
    altitudeTape.value = ms > 360 ? 250 : NAN;
    verticalSpeed.fpm = ms > 2400 ? 0 : NAN;
  };
  at(0);
  startBoot(start);
  lastFix = RememberedFix{};
  positionKeeper = PositionKeeper{};  // As after a power cycle.
  // Powered up nose-down: the warning waits for the outside view it refers to, and no longer.
  float benchPitch = cabin.pitch;
  cabin.pitch = -30;
  for (uint32_t early = 0; early < PowerOn::worldAt; early += 20) {
    at(early);
    paint();
    assert(!alerts.text);
  }
  at(PowerOn::worldAt);
  paint();
  assert(alerts.text && !strcmp(alerts.text, "PITCH UP") && attitudeArrival.was);
  cabin.pitch = benchPitch;
  alerts = PanelAlerts{};
  at(0);
  startBoot(start);
  // The first second, frame by frame: the line, the tapes, the scales, the bar, the view.
  // The checks keep state between frames, so every frame is stepped.
  static const struct {
    uint32_t ms;
    const char* name;
  } film[] = {{250, "startup-1a-line"},  {440, "startup-1b-tapes"}, {600, "startup-1c-scales"}, {740, "startup-1d-bar"},
              {900, "startup-2a-opening"}, {1060, "startup-2b-opening"}, {1500, "startup-2c-open"}};
  uint32_t ms = 0;
  for (const auto& shot : film) {
    for (; ms < shot.ms; ms += 20) {
      at(ms);
      paint();
      // Attitude is real from 385 ms; the view waits for the tapes and no longer.
      assert(booting && !alerts.text && attitudeArrival.was == (ms > 385 && ms >= PowerOn::worldAt));
    }
    at(shot.ms);
    paint();
    save(shot.name);
  }
  assert(shown.att && attitudeArrival.was && !powerOn.running && attitudeArrival.progress(millis(), 600) >= 1);
  for (ms = 1540; ms < 3600; ms += 40) {
    at(ms);
    paint();
  }
  assert(booting && checks[1].state == Passed && checks[5].state == Passed && checks[7].state == Working);
  save("startup-3-pod");
  for (ms = 3600; ms < 6400; ms += 40) {
    at(ms);
    paint();
  }
  // Everything but the fix has settled: ready, and the bar says the GPS is still searching.
  assert(booting && bootReadyAt && checks[4].state == Acquiring && !strcmp(bootHeadline, "READY"));
  save("startup-4-ready");
  for (ms = 6400; ms < 9600; ms += 40) {
    at(ms);
    paint();
  }
  assert(!booting && shown.position);
  save("startup-5-running");
  // After a restart nobody asked for the same strip says so, with how it ended and how many there have been, until
  // the checks have settled and 8 s more; one asked for, or a power-on, says nothing of it.
  {
    blackbox::BootInfo was = blackbox::boot;
    blackbox::boot.previousEnd = blackbox::Watchdog, blackbox::boot.restarts = 2;
    start += 10000;
    at(0);
    startBoot(start);
    uint32_t t = 0, readyAt = 0;
    for (; t < 30000 && (booting || !t); t += 40) {
      at(t);
      paint();
      if (bootReadyAt && !readyAt) readyAt = t;
      if (t == 2000) {
        assert(shown.att && !strcmp(bootHeadline, "PANEL RESTARTED") && !strcmp(bootHint, "Watchdog " DOT " 2 since power-on"));
        assert(bootColour == tint::Amber);  // The horizon is there meanwhile.
        save("startup-6-restarted");
      }
    }
    assert(readyAt && t - readyAt >= restartToldMs && t - readyAt < restartToldMs + 200);
    blackbox::boot.previousEnd = blackbox::Restart;
    assert(!startedByFault());
    blackbox::boot.previousEnd = blackbox::PowerOff, blackbox::boot.restarts = 0;
    assert(!startedByFault());
    blackbox::boot = was;
  }
  // Restarts no session recorded are kept for the next start that records one: the last three, oldest first,
  // and only those nobody asked for.
  {
    blackbox::Unrecorded u{};
    u.add({blackbox::PowerOff, 1, "", 0});
    u.add({blackbox::Crash, 8, "BNO085", 0x40100000});
    u.add({blackbox::Restart, 9, "", 0});
    u.add({blackbox::Watchdog, 48, "terrain_work", 0});
    assert(u.count == 2 && u.end[0].seconds == 8 && !strcmp(u.end[0].task, "BNO085") &&
           u.end[1].end == blackbox::Watchdog);
    u.add({blackbox::Brownout, 2, "", 0});
    u.add({blackbox::Crash, 3, "", 0});
    assert(u.count == 3 && u.end[0].seconds == 48 && u.end[2].seconds == 3);
  }
  // The nine checks never held an instrument back: attitude was up within a frame of its sensor.
  hostMillis = start + 20000;
  liveBench();
}
// The simulator's page (SimulatorScreen.h): a way to start while the cabin's sensors fly the display,
// the controls and the faults while the simulator does.
void simulatorScenes() {
  liveBench();
  // On the bench there is no path marker, and the aircraft symbol's nose dot is what is pointed with.
  show();
  assert(!isfinite(pathMarkerY) && frame[CY * W + CX] == gold);
  page = SimulatorPage;
  show();
  save("simulator-off");
  // Off, there is nothing to pause, power or fail, and nothing to stop.
  for (Action a : {PauseSim, SimThrottle, LevelSim, ToggleFault, ClearFaults, UseLive, LowReset, HighReset}) assert(targetFor(a, -1) < 0);
  // Close goes back to the flight display.
  press(CloseSimulator);
  assert(page == Instrument && live);
  // A start row starts it there and shows the flight display.
  page = SimulatorPage;
  paint();
  press(SimStart, 1);
  assert(!live && page == Instrument && !paused);

  simulatorFlight();
  page = SimulatorPage;
  show();
  save("simulator-flying");
  assert(targetFor(SimStart, -1) < 0);
  // Motion is one key.
  press(PauseSim);
  assert(paused && page == SimulatorPage);
  paint();
  press(PauseSim);
  assert(!paused);
  // Power: idle, cruise and full, the one in use lit.
  paint();
  press(SimThrottle, 0);
  assert(flight.throttle == 0);
  paint();
  press(SimThrottle, 2);
  assert(flight.throttle == 1);
  paint();
  press(SimThrottle, 1);
  assert(flight.throttle > 0 && flight.throttle < 1 && flight.throttle == flight.cruiseThrottle);
  // A fault's whole row is its switch, and Clear all is there only while one is set. The faults are under
  // a tab for each sensor now (there are 42, where there were nine rows), so each is reached by its tab
  // and its row there, not by its place in one list.
  paint();
  assert(targetFor(ClearFaults, -1) < 0);
  assert(simFaultGroup == FaultsAttitude && targetFor(ToggleFault, 0) >= 0 && targetFor(ToggleFault, 5) < 0);
  tap(simTabX(FaultsSpeed) + 10, simTabsTop + simTabsH / 2);  // The pitot's tab.
  assert(simFaultGroup == FaultsSpeed && simFaultAt(FaultsSpeed, 0) == 5);
  paint();
  tap(simFaultsX + 60, simFaultsTop + simFaultH / 2);  // Pitot ices over, by its name: its tab's first row.
  assert(simSensors.faults.pitot);
  paint();
  tap(simTabX(FaultsGps) + 10, simTabsTop + simTabsH / 2);
  assert(simFaultGroup == FaultsGps && simFaultAt(FaultsGps, 0) == 1);
  paint();
  tap(W - 20, simFaultsTop + simFaultH / 2);  // GPS receiver goes silent, by its switch.
  assert(simSensors.faults.gps && simSensors.faults.pitot);
  show();
  save("simulator-faults");
  // Every fault has a row under one tab, and a switch of its own.
  {
    int rows = 0;
    for (int g = 0; g < simFaultGroupCount; g++) {
      press(FaultGroup, g);
      paint();
      for (int row = 0; row < simFaultsIn(g); row++, rows++) {
        int i = simFaultAt(g, row);
        assert(i >= 0 && simFaultNames[i].group == g && targetFor(ToggleFault, i) >= 0 && simFault(i));
        for (int other = 0; other < i; other++) assert(simFault(other) != simFault(i));
      }
      assert(simFaultAt(g, simFaultsIn(g)) < 0);
    }
    assert(rows == simFaultCount);
    press(FaultGroup, FaultsSpeed);
    paint();
  }
  press(ToggleFault, 5);
  assert(!simSensors.faults.pitot && simSensors.faults.gps);
  paint();
  press(ClearFaults);
  assert(!simSensors.faults.gps);
  paint();
  assert(targetFor(ClearFaults, -1) < 0);
  // Met the ground, the motion key is the way back into the air.
  flight.crashed = true;
  show();
  save("simulator-crashed");
  // Met there, the page stays: GROUND CONTACT does not take it back to the flight display, and its keys are this
  // frame's, not the ones it opened with.
  assert(page == SimulatorPage && targetFor(PauseSim, -1) < 0 && targetFor(LowReset, -1) >= 0);
  flight.crashed = false;
  // Stop gives the display back to the cabin's sensors, and the page becomes the way to start.
  // Proves ALR-205.
  // A simulated pod's cell low and its airspeed gone, on the ground, so owed and not yet said: neither is owed
  // of the paired pod, which would have had POD BATTERY said of it at 45 kt.
  simulatorFlight();
  const PodLink::Board boardWas = podBoard;
  const char* const iasWas = iasState;
  positionKeeper.flying = false;
  podBoard = PodLink::Board{}, podBoardFresh = true;
  podBoard.hardware = PodLink::Mk1B, podBoard.power = PodLink::CellRead | PodLink::CellLow, podBoard.cellMv = 3550;
  iasState = "INOP";
  AlertInputs owed;
  noticeSensors(millis(), owed);
  noticeSensors(millis() + SensorNotice::holdMs, owed);
  assert(sensorNotice.batteryTold.owed && sensorNotice.airspeedTold.owed && !owed.podBattery && !owed.airspeedFail);
  podBoard = boardWas, iasState = iasWas;
  page = SimulatorPage;
  paint();
  press(UseLive);
  assert(live && page == SimulatorPage);
  assert(!sensorNotice.batteryTold.owed && !sensorNotice.batteryLow);
  assert(!sensorNotice.airspeedTold.owed && !sensorNotice.airspeedGone);
  paint();
  assert(targetFor(SimStart, 0) >= 0 && targetFor(UseLive, -1) < 0);
  page = Instrument;
}
void settingsScenes() {
  liveBench();
  show();
  page = Settings;
  // The phone link as the panel has it once it has started: a pairing, and its network on the air.
  assert(phonelink::begin());
  hostPhoneRadio.up = true;
  const char* names[] = {"settings-flight", "settings-aircraft", "settings-systems", "settings-calibrate", "settings-pod",
                         "settings-blackbox", "settings-navdata", "settings-storage", "settings-phone-waiting"};
  static_assert(sizeof(names) / sizeof(*names) == tabCount, "a picture of each group");
  // Storage, as a full card reads: the terrain store, the approach pack, airspace and some flights.
  {
    storage::Report& r = storage::report;
    r = storage::Report{};
    r.card = r.measured = r.terrain = true;
    r.totalBytes = 512110190592ull;
    r.freeBytes = 494316339200ull;
    r.bytes[storage::Terrain] = 16877218816ull, r.files[storage::Terrain] = 746;
    r.bytes[storage::NavFolder] = 338480 + 1658285 + 300, r.files[storage::NavFolder] = 3;
    r.bytes[storage::ObstacleFolder] = 2416948 + 90, r.files[storage::ObstacleFolder] = 2;
    r.bytes[storage::ApproachPack] = 88604672, r.files[storage::ApproachPack] = 1;
    r.approachAirports = 3284;
    snprintf(r.faaCycle, sizeof(r.faaCycle), "2612");
    snprintf(r.capEdition, sizeof(r.capEdition), "2611");
    snprintf(r.approachBuilt, sizeof(r.approachBuilt), "2026-12-06");
    storage::voicePhrases = 44;
    r.bytes[storage::Airspace] = 4411392, r.files[storage::Airspace] = 1;
    r.bytes[storage::Recordings] = 791674880, r.files[storage::Recordings] = 187;
    r.bytes[storage::AircraftFolder] = 2861, r.files[storage::AircraftFolder] = 1;
    r.bytes[storage::Other] = 1048576, r.files[storage::Other] = 3;
    r.baseArcsec = 3, r.levels = 8, r.tiles = 4230;
    snprintf(r.built, sizeof(r.built), "2026-12-06");
    r.obstacles = 201411, r.runways = 10577;
    r.obstacleBytes = 2416948, r.runwayBytes = 338480;
    snprintf(r.obstaclesDate, sizeof(r.obstaclesDate), "2026-11-29");
    storage::voiceBytes = 412000;
    navinstall::phase = navinstall::NoFile;
  }
  {
    const bool mountedWas = usbdisk::cardMounted;
    usbdisk::cardMounted = true;  // Read at start-up, as a panel with a card is once it has started.
    for (int i = 0; i < tabCount; i++) {
      tab = Tab(i);
      show();
      save(names[i]);
    }
    usbdisk::cardMounted = mountedWas;
  }
  // Without a card the group says so, and what needs one.
  {
    storage::Report kept = storage::report;
    storage::report = storage::Report{};
    tab = StorageTab;
    show();
    save("settings-storage-nocard");
    tab = NavDataTab;
    show();
    save("settings-navdata-nocard");
    storage::report = kept;
  }
  // A set installed from the card in use (tests/data/navdata, built with tools/navdata.py --box), and
  // what the group says of another on the card that waits for the next start.
  {
    static std::vector<uint32_t> pack;
    FILE* f = fopen("tests/data/navdata/navdata.bin", "rb");
    assert(f);
    pack.assign(1 << 12, 0);
    size_t n = fread(pack.data(), 1, pack.size() * 4, f);
    fclose(f);
    assert(navdata::use(reinterpret_cast<const uint8_t*>(pack.data()), n) && navdata::source == navdata::Installed);
    navinstall::cardSet = navdata::PackHeader{};
    snprintf(navinstall::cardSet.region, sizeof(navinstall::cardSet.region), "Europe");
    snprintf(navinstall::cardSet.airportsDate, sizeof(navinstall::cardSet.airportsDate), "2026-12-06");
    navinstall::phase = navinstall::Late;
    tab = NavDataTab;
    show();
    save("settings-navdata-installed");
    // While it installs, at a start on the ground, the page is the panel's: nothing else is drawn or touched.
    navinstall::phase = navinstall::Installing;
    navinstall::toWrite = 254716, navinstall::written = 120000;
    show();
    assert(targetCount == 0);
    save("navdata-installing");
    navinstall::phase = navinstall::Restarting;
    navinstall::written = navinstall::toWrite;
    show();
    save("navdata-installed");
    navinstall::phase = navinstall::NoFile;
    navdata::useBuiltin();
    show();
  }
  // The call sign: typed on the Aircraft group's keyboard, kept with Done, let go with Cancel.
  {
    tab = AircraftTab;
    aircraftSection = 3;  // Airframe, where the call sign is.
    callSign[0] = 0;
    paint();
    press(OpenCallSign);
    assert(callSignOpen && !*callSignDraft);
    for (char c : {'C', '-', 'G', 'T', 'H', 'Z'}) press(CallSignKey, c);
    act(CallSignKey, 'a');
    act(CallSignKey, '!');
    assert(!strcmp(callSignDraft, "C-GTHZ"));  // Lower case and signs other than the dash are refused.
    show();
    save("settings-aircraft-callsign");
    press(CallSignDone);
    assert(!callSignOpen && !strcmp(callSign, "C-GTHZ"));
    show();
    save("settings-aircraft-airframe-callsign");  // As it reads with one set.
    press(OpenCallSign);
    press(CallSignBackspace);
    press(CallSignClear);
    for (int i = 0; i < 12; i++) press(CallSignKey, '7');
    assert(strlen(callSignDraft) == callSignLength);
    press(CallSignCancel);
    assert(!callSignOpen && !strcmp(callSign, "C-GTHZ"));
    press(OpenCallSign);
    paint();
    tap(railW / 2, railTop + railPitch / 2 + FlightTab * railPitch);  // Another group lets it go.
    assert(!callSignOpen && tab == FlightTab && !strcmp(callSign, "C-GTHZ"));
    callSign[0] = 0;
    storeAircraft();
    aircraftSection = 0;
  }
  // Opening the group asks the card's task to count its folders again.
  storage::refresh = false;
  tab = FlightTab;
  paint();
  tap(railW / 2, railTop + railPitch / 2 + StorageTab * railPitch);
  assert(tab == StorageTab && storage::refresh);
  // The picture's place on the glass, in Calibrate: a pixel a touch, within its range, kept.
  tab = CalibrateTab;
  calibrationRow = PictureCal;
  pictureLead = pictureLeadDefault;
  paint();
  press(PictureNudge, 0);
  assert(pictureLead == pictureLeadDefault + 1);
  paint();
  press(PictureNudge, 1);
  paint();
  press(PictureNudge, 1);
  assert(pictureLead == pictureLeadDefault - 1);
  pictureLead = pictureLeadDefault;
  // Every calibration has its own detail, chosen from the list.
  for (int row = 0; row < calibrationRows; row++) {
    paint();
    press(SelectCalibration, row);
    assert(calibrationRow == row);
    paint();
    static const char* const names[] = {"level", "nose", "compass", "pitot", "picture"};
    if (row != CompassCal) save(fmt("settings-calibrate-%s", names[row]));  // The compass's, with its own scenes.
    checkGuards("calibration rows");
  }
  calibrationRow = LevelCal;
  // The nine groups are reached from the rail.
  for (int i = 0; i < tabCount; i++) {
    paint();
    tap(railW / 2, railTop + railPitch / 2 + i * railPitch);
    assert(tab == Tab(i));
  }
  // A touch between two keys takes one of them.
  paint();
  tap(railW / 2, railTop + railPitch - 1);
  assert(tab == FlightTab || tab == AircraftTab);
  // Proves part of SNS-055.
  // Every row of the sensor list has its own detail pane.
  tab = SystemsTab;
  for (int row = 0; row < systemRows; row++) {
    paint();
    press(SelectSystem, row);
    assert(systemRow == row);
    paint();
    if (row == 1) save("settings-systems-compass");
    if (row == 2) save("settings-systems-barometer");
    if (row == 4) save("settings-systems-gps");
    if (row == podStaticRow) save("settings-systems-static");
    if (row == laserRow) save("settings-systems-laser");
    if (row == pitotRow) save("settings-systems-pitot");
    if (row == secondAirRow) save("settings-systems-airspeed-check");
    if (row == podPowerRow) save("settings-systems-pod-battery");
    if (row == airRow) save("settings-systems-air");
    if (row == batteryRow) save("settings-systems-battery-unread");
    if (row == terrainRow) save("settings-systems-terrain");
    checkGuards("systems rows");
  }
  // The terrain settings, in Flight. INHIBIT takes a second tap, and a touch on anything else between forgets
  // the first; tapped again it ends. The phrases' toggle is kept.
  tab = FlightTab;
  paint();
  press(TerrainInhibit);
  assert(confirmInhibit && !terrainInhibit);
  paint();
  save("settings-flight-inhibit-confirm");
  press(SetHeightCall, 2);  // Anything else.
  assert(!confirmInhibit && !terrainInhibit);
  act(SetHeightCall, 3);
  paint();
  press(TerrainInhibit);
  paint();
  press(TerrainInhibit);
  assert(terrainInhibit && !confirmInhibit);
  paint();
  save("settings-flight-inhibited");
  press(TerrainInhibit);
  assert(!terrainInhibit);
  // The height call: a tap on 500, 400, 300 or Off.
  assert(heightCallFt == 500);
  paint();
  press(SetHeightCall, 2);
  assert(heightCallFt == 400);
  paint();
  press(SetHeightCall, 0);
  assert(heightCallFt == 0);
  paint();
  save("settings-flight-call-off");
  press(SetHeightCall, 3);
  assert(heightCallFt == 500);
  tab = SystemsTab;
  systemRow = terrainRow;
  checkGuards("terrain keys");
  // The battery as the board reports it: a 4.000 V cell at 76 %, charging.
  const uint8_t batteryBlock[] = {0x3e, 0x0b, 0, 0, 0xa0, 0x0f, 0, 0, 76, 1, 1};
  boardPower.take(batteryBlock, millis());
  systemRow = batteryRow;
  paint();
  save("settings-systems-battery");
  boardPower = BoardPower();
  systemRow = 0;

  // The panes' rows, read as the words drawn. What the pod sent goes in before the frame; what the panel
  // works out each frame is set after it, and the pane drawn again.
  {
    const PodStatus podWas = hostPod;
    auto pane = [](int row) {
      systemRow = row;
      paint();
      return textsDrawn();
    };
    // Proves SNS-015.
    // Attitude: Not checking; then the bank GPS velocity gives, and how far the shown bank is from it.
    assert(rowValue(pane(0), "Bank from GPS velocity") == "Not checking");
    const GpsAttitude attitudeWas = gpsAttitude;
    gpsAttitude.checking = true, gpsAttitude.bank = 20.4f, gpsAttitude.bankError = -3.4f;
    assert(rowValue(textsDrawn(), "Bank from GPS velocity") == "+20" DEG " " DOT " 3" DEG " off");
    gpsAttitude.bank = -7.6f, gpsAttitude.bankError = 12.6f;
    assert(rowValue(textsDrawn(), "Bank from GPS velocity") == "-8" DEG " " DOT " 13" DEG " off");
    gpsAttitude = attitudeWas;
    // Proves SNS-026.
    // Cabin pressure: GPS altitude less the altimeter now, and what is made of it: within the limit, GPS
    // doubted, or the setting GPS suggests.
    pane(2);
    const GpsAltitudeCheck checkWas = gpsAltitudeCheck;
    gpsAltitudeCheck = GpsAltitudeCheck{};
    assert(rowValue(textsDrawn(), "GPS less altimeter") == "Not compared");
    gpsAltitudeCheck.differenceFt = -42.4f, gpsAltitudeCheck.limitFt = 150;
    gpsAltitudeCheck.correctedFt = -12.6f;  // The difference after the temperature is what is judged.
    assert(rowValue(textsDrawn(), "GPS less altimeter") == "-13 ft " DOT " limit 150");
    gpsAltitudeCheck.differenceFt = 902.3f, gpsAltitudeCheck.moved = true;
    assert(rowValue(textsDrawn(), "GPS less altimeter") == "+902 ft " DOT " GPS doubted");
    gpsAltitudeCheck.moved = false, gpsAltitudeCheck.settingOff = true;
    gpsAltitudeCheck.steadyFt = -371.6f, gpsAltitudeCheck.suggested = 2992;
    assert(rowValue(textsDrawn(), "GPS less altimeter") == "-372 ft " DOT " set 29.92?");
    // Proves SNS-160.
    // Told with no setting offered, and why it is not judged; and the temperature it corrects by.
    gpsAltitudeCheck.suggested = 0;
    assert(rowValue(textsDrawn(), "GPS less altimeter") == "-372 ft " DOT " limit 150 " DOT " no setting");
    gpsAltitudeCheck.settingOff = false, gpsAltitudeCheck.why = GpsAltitudeCheck::FewSatellites;
    assert(rowValue(textsDrawn(), "GPS less altimeter") == "-13 ft " DOT " not judged: few satellites");
    gpsAltitudeCheck.why = GpsAltitudeCheck::StaticsApart;
    assert(rowValue(textsDrawn(), "GPS less altimeter") == "-13 ft " DOT " not judged: statics apart");
    assert(rowValue(textsDrawn(), "Temperature") == "Not measured " DOT " 15 % allowed");
    gpsAltitudeCheck.deviationC = -21.6f;
    assert(rowValue(textsDrawn(), "Temperature") == "ISA -22 " DEG "C " DOT " corrected");
    gpsAltitudeCheck = checkWas;
    // And what the look-ahead is doing: its phase, its clearance, and how far the runway it is judged from.
    // On the Terrain pane.
    const TerrainLook lookWas = terrainLook;
    terrainLook = TerrainLook{};
    pane(terrainRow);
    assert(rowValue(textsDrawn(), "Look-ahead") == "Not looking");
    terrainLook.looking = true, terrainLook.phase = clearance::Landing, terrainLook.cautionFt = 248.6f;
    terrainLook.thresholdNm = 2.34f;
    assert(rowValue(textsDrawn(), "Look-ahead") == "Landing " DOT " 249 ft " DOT " rwy 2.3 NM");
    terrainLook.phase = clearance::Cruise, terrainLook.cautionFt = 500, terrainLook.thresholdNm = NAN;
    assert(rowValue(textsDrawn(), "Look-ahead") == "Cruise " DOT " 500 ft");
    terrainLook = lookWas;
    // Proves part of SNS-121.
    // Pod static: the still air's temperature, what the SHT41 itself reads, and the humidity.
    {
      std::vector<std::string> seen = pane(airRow);
      outsideAirC = 12.3f, probeAirC = 14.8f, outsideHumidity = 61.6f;
      seen = textsDrawn();
      assert(rowValue(seen, "Outside air") == "12.3 " DEG "C" && rowValue(seen, "SHT41 reads") == "14.8 " DEG "C");
      assert(rowValue(seen, "Humidity") == "62%");
      probeAirC = outsideAirC = 18.4f, outsideHumidity = 62.3f;
    }
    // Proves SNS-086.
    // Laser: the beam's own distance in metres, as the pod sent it in tenths of a metre.
    hostPod.reply.rangeDm = 1000;
    assert(rowValue(pane(laserRow), "Range") == "100.0 m");
    hostPod.reply.rangeDm = 57;
    assert(rowValue(pane(laserRow), "Range") == "5.7 m");
    // Proves part of SNS-064.
    // Pitot: the pressure from the zero in whole Pa with its sign, the chip's temperature from the reply's
    // 11 bits (749 counts of 2,047 over 200 degrees from -50), the four bytes, and the saved zero in counts.
    hostPod.reply.differentialPa = -7.4f;
    hostPod.reply.zeroCounts = 8081.5f;
    const uint8_t pitotBytes[] = {0x02, 0x9C, 0x5D, 0xA0};
    memcpy(hostPod.reply.diag.airBytes, pitotBytes, 4);
    {
      std::vector<std::string> seen = pane(pitotRow);
      assert(rowValue(seen, "Differential") == "-7 Pa" && rowValue(seen, "Chip temperature") == "23.2 " DEG "C");
      assert(rowValue(seen, "I2C reply") == "02 9C 5D A0 ");
      hostPod.reply.differentialPa = 123.6f;
      assert(rowValue(pane(pitotRow), "Differential") == "124 Pa");
    }
    hostPod = podWas;
    // Proves SNS-181.
    // An MK1-B pod, by what it says of its board (PodLink::Board): its two airspeed sensors and its cell
    // each have a row, with which sensor answers and why the laser's switch is off. An MK1 pod has neither,
    // and they read as not installed.
    {
      auto line = [](int row) { return systemLine(row, framePod); };
      paint();
      assert(!strcmp(line(pitotRow).name, "Pitot") && !strcmp(line(secondAirRow).status, "Not installed") &&
             !strcmp(line(podPowerRow).status, "Not installed"));
      PodLink::Board& b = hostPod.reply.board;
      b.hardware = PodLink::Mk1B;
      b.airState = PodLink::AirBoth;
      b.power = PodLink::LaserPowered | PodLink::CellRead;
      b.cellMv = 3920, b.cellMa = 310;
      b.firstPa = 1012.4f, b.secondPa = 1001.6f, b.zeroPa = 8.2f;
      std::vector<std::string> seen = pane(pitotRow);
      assert(!strcmp(line(pitotRow).name, "Airspeed") && !strcmp(line(pitotRow).status, "Receiving"));
      assert(rowValue(seen, "State") == "Both agree" && rowValue(seen, "MS5525 reads") == "1,012 Pa" &&
             rowValue(seen, "Its zero, by the SDP33") == "8 Pa" && rowValue(seen, "SDP33 reads") == "1,002 Pa");
      save("settings-systems-airspeed-mk1b");
      seen = pane(secondAirRow);
      assert(!strcmp(line(secondAirRow).status, "Receiving") && rowValue(seen, "Apart by") == "3 Pa" &&
             rowValue(seen, "Apart is over") == "110 Pa");
      save("settings-systems-airspeed-check-mk1b");
      // Apart: neither answers, and both rows say which it disagrees with.
      b.airState = PodLink::AirApart, b.secondPa = 760;
      seen = pane(pitotRow);
      assert(rowValue(seen, "State") == "Neither: the two disagree" && !strcmp(line(pitotRow).status, "Disagrees with SDP33") &&
             !strcmp(line(secondAirRow).status, "Disagrees with MS5525"));
      // The first silent, the second answering for it; then past the second's range, the first alone.
      b.airState = PodLink::AirSecondAlone, b.firstPa = NAN;
      paint();
      assert(!strcmp(line(pitotRow).status, "No data") && !strcmp(line(secondAirRow).status, "Answers for MS5525"));
      b.airState = PodLink::AirFirstAlone, b.firstPa = 1620, b.secondPa = 1500;
      assert(rowValue(pane(pitotRow), "State") == "MS5525 alone: past the SDP33's range" &&
             !strcmp(line(secondAirRow).status, "Past its range"));
      b.secondPa = NAN;
      assert(rowValue(pane(pitotRow), "State") == "MS5525 alone: SDP33 silent" && !strcmp(line(secondAirRow).status, "No data"));
      // The cell: its voltage, low in amber, and the laser's switch with the reason it is off.
      seen = pane(podPowerRow);
      assert(rowValue(seen, "Cell") == "3.92 V" && rowValue(seen, "Current") == "310 mA" && rowValue(seen, "Laser switch") == "On" &&
             !strcmp(line(podPowerRow).status, "Good") && line(podPowerRow).colour == good);
      save("settings-systems-pod-battery-mk1b");
      b.cellMv = 3480, b.power = PodLink::CellRead | PodLink::CellLow;
      seen = pane(podPowerRow);
      assert(rowValue(seen, "Cell") == "3.48 V" && rowValue(seen, "Laser switch") == "Off: cell low" &&
             !strcmp(line(podPowerRow).status, "Low") && line(podPowerRow).colour == amber);
      assert(rowValue(pane(laserRow), "State") == "Switched off" && rowValue(textsDrawn(), "Power switch") == "Off: cell low");
      b.power = 0;
      assert(rowValue(pane(podPowerRow), "Laser switch") == "Off: no cell reading" && !strcmp(line(podPowerRow).status, "No data"));
      b.power = PodLink::OnUsb | PodLink::CellRead, b.cellMv = 4100;
      assert(rowValue(pane(podPowerRow), "Laser switch") == "Off: on USB" && rowValue(textsDrawn(), "Power from") == "USB");
      // The first sensor repeating itself still sends a figure, and is not used: its row says so, and is not
      // green. With the second answering for it, the same.
      b.power = PodLink::LaserPowered | PodLink::CellRead, b.cellMv = 3920;
      b.airState = PodLink::AirNone, b.firstPa = 1620, b.secondPa = 1500;
      paint();
      assert(!strcmp(line(pitotRow).status, "Repeats itself") && line(pitotRow).colour == amber);
      b.airState = PodLink::AirSecondAlone, b.secondPa = 1100;
      paint();
      assert(!strcmp(line(pitotRow).status, "Repeats itself") && !strcmp(line(secondAirRow).status, "Answers for MS5525"));
      // Past the top of its range: said, with the pressure it stops at.
      b.airState = PodLink::AirNone, b.flags = PodLink::FirstOverRange, b.firstPa = 6895, b.secondPa = 1500;
      assert(rowValue(pane(pitotRow), "MS5525 reads") == "Over 6,895 Pa" && !strcmp(line(pitotRow).status, "Past its range"));
      b.flags = 0;
      // The laser's row in the list says what the height box does: held off by the pod's switch, or taken
      // for stuck, it is not ranging.
      b.power = PodLink::CellRead;
      paint();
      assert(!strcmp(line(laserRow).status, "Switched off") && line(laserRow).colour == amber);
      b.power = PodLink::LaserPowered | PodLink::CellRead;
      laserRepeat.stuck = true;
      paint();
      assert(!strcmp(line(laserRow).status, "Repeats one range") && rowValue(pane(laserRow), "State") == "Repeats one range");
      laserRepeat = LaserRepeat{};
      // The pod no longer answering: it is still an MK1-B, by its last word, and its rows keep their names.
      {
        const PodStatus answering = hostPod;
        hostPod.receivedAt = 0;
        paint();
        assert(!strcmp(line(pitotRow).name, "Airspeed") && !strcmp(line(pitotRow).status, "No data") &&
               !strcmp(line(secondAirRow).status, "No data") && !strcmp(line(podPowerRow).status, "No data"));
        assert(rowValue(pane(laserRow), "State") == "Pod offline");
        hostPod = answering;
        paint();
      }
      // The Sensor pod page lists all six, each with the word Systems gives it.
      b.power = PodLink::LaserPowered | PodLink::CellRead, b.airState = PodLink::AirBoth, b.firstPa = 1012, b.secondPa = 1002;
      tab = PodTab;
      paint();
      seen = textsDrawn();
      for (int i = podFirstRow; i < systemRows; i++) assert(rowValue(seen, line(i).name) == line(i).status);
      save("settings-pod-mk1b");
      checkGuards("the MK1-B's sensor pod page");
      tab = SystemsTab;
    }
    hostPod = podWas;
    // Proves ALR-199.
    // AIRSPEED FAIL's line, by what the pod says of its airspeed: none; its two sensors apart; or past the
    // top of the first one's range, with how fast that is.
    {
      const PanelAlerts alertsWas = alerts;
      const PodLink::Board boardWas = podBoard;
      const bool freshWas = podBoardFresh;
      alerts.text = "AIRSPEED FAIL", alerts.level = PanelAlerts::Caution;
      podBoard = PodLink::Board{}, podBoardFresh = true;
      podBoard.hardware = PodLink::Mk1B;
      assert(!strcmp(alertDetailNow(), "No airspeed " DOT " no stall warning"));
      podBoard.airState = PodLink::AirApart;
      assert(!strcmp(alertDetailNow(), "Airspeed sensors disagree " DOT " no stall warning"));
      podBoard.airState = PodLink::AirNone, podBoard.flags = PodLink::FirstOverRange, podBoard.firstPa = 6895;
      assert(!strcmp(alertDetailNow(), "Past the airspeed sensor's range " DOT " over 206 kt"));
      assert(!lineGrammar(alertDetailNow()));
      alerts = alertsWas, podBoard = boardWas, podBoardFresh = freshWas;
    }
    // An MK1 pod again, answering and then not: its two rows it never had say so either way.
    paint();
    assert(!strcmp(systemLine(pitotRow, framePod).name, "Pitot") && !strcmp(systemLine(secondAirRow, framePod).status, "Not installed"));
    hostPod.receivedAt = 0;
    paint();
    assert(!strcmp(systemLine(pitotRow, framePod).name, "Pitot") && !strcmp(systemLine(secondAirRow, framePod).status, "Not installed") &&
           !strcmp(systemLine(podPowerRow, framePod).status, "Not installed"));
    hostPod = podWas;
    paint();
    // Proves SNS-059.
    // Calibrate: the pitot zero's card says it is collecting, then that the zero is saved, or why it failed.
    tab = CalibrateTab;
    calibrationRow = PitotCal;
    static const struct {
      PodLink::ZeroState state;
      const char* words;
    } zeros[] = {{PodLink::ZeroCollecting, "Collecting still-air samples"},
                 {PodLink::ZeroSaved, "Zero saved"},
                 {PodLink::ZeroUnstable, "Failed: pressure was not steady"},
                 {PodLink::ZeroTimeout, "Failed: no usable samples"},
                 {PodLink::ZeroStorage, "Failed: pod storage"}};
    for (const auto& zero : zeros) {
      hostPod.reply.zeroState = zero.state;
      paint();
      std::vector<std::string> seen = textsDrawn();
      for (const auto& other : zeros) assert(wasDrawn(seen, other.words) == (&other == &zero));
    }
    hostPod = podWas;
    // Proves part of SNS-057.
    // The compass card: the field's and the rotation's quality, and Ready to save from a field quality of 2.
    {
      const CabinImu handWas = hand;
      calibrationRow = CompassCal;
      paint();
      hand.fieldAt = hand.magAt = millis();
      hand.fieldQuality = 2, hand.magQuality = 3, hand.compassSave = 0;
      std::vector<std::string> seen = textsDrawn();
      assert(wasDrawn(seen, "Ready to save") && rowValue(seen, "Field") == "2/3" && rowValue(seen, "Rotation") == "3/3");
      hand.fieldQuality = 1;
      seen = textsDrawn();
      assert(!wasDrawn(seen, "Ready to save") && rowValue(seen, "Field") == "1/3");
      hand = handWas;
      calibrationRow = LevelCal;
    }
    tab = SystemsTab;
    systemRow = 0;
    paint();
  }

  // Aircraft figures: the keys of the open row change it and refuse to put the speeds out of order. The speeds
  // first: VS0, VS1, VFE, VNO, VNE, then VR, VY, VREF and best glide. Then the performance section's FLC climb
  // and descent, glide ratio, glide arrival height and landing distance.
  enum { FigVs0, FigVs1, FigVfe, FigVno, FigVne, FigVr, FigVy, FigVref, FigGlide, FigClimb, FigDescent, FigRatio, FigArrive,
         FigLanding };
  assert(aircraftFigure(FigVs0) == &aircraft.flapsStallKt && aircraftFigure(FigVr) == &aircraft.rotateKt &&
         aircraftFigure(FigArrive) == &aircraft.arriveFt && aircraftFigure(FigLanding) == &aircraft.landingFt);
  // A figure is tapped in its own section, which is opened first.
  auto cell = [](int i) {
    int section = i < aircraftSpeedFigures ? 0 : 1;
    if (aircraftSection != section) {
      press(AircraftSection, section);
      paint();
    }
    press(AircraftField, i);
  };
  auto plus = []() { press(AircraftAdjust, 1); };
  auto minus = []() { press(AircraftAdjust, 0); };
  auto hold = [](bool up) {
    paint();
    Spot key = spot(AircraftAdjust, up);  // On the open row.
    touchDown(key.x, key.y, millis());
    for (int i = 0; i < 80; i++) {
      hostMillis += 50;
      touchHeld(millis());
    }
    touchUp();
  };
  AircraftData da40, c172;
  assert(builtinAircraft(0, da40) && builtinAircraft(1, c172) && !strcmp(da40.id, "fw:DA40NG") && !strcmp(c172.id, "fw:C172S"));
  tab = AircraftTab;
  aircraftSection = 0;
  aircraft = flownAircraft->figures;
  assert(!strcmp(flownAircraft->id, "fw:DA40NG") && aircraft.sane());
  paint();
  save("settings-aircraft");
  press(AircraftSection, 1);
  paint();
  save("settings-aircraft-performance");
  assert(aircraftSection == 1 && aircraftRow >= aircraftSpeedFigures);
  press(AircraftSection, 2);
  paint();
  save("settings-aircraft-cruise");
  press(AircraftSection, 3);
  paint();
  save("settings-aircraft-airframe");
  press(AircraftSection, 0);
  paint();
  cell(FigRatio);
  assert(aircraftRow == FigRatio);
  paint();
  plus();
  assert(fabsf(aircraft.glideRatio - 9.8f) < 1e-4f && aircraftUnsaved);
  paint();
  minus();
  assert(fabsf(aircraft.glideRatio - 9.7f) < 1e-4f);
  paint();
  // The height to arrive with over the field, in hundreds, between none and 3,000 ft.
  cell(FigArrive);
  assert(aircraftRow == FigArrive && aircraft.arriveFt == 1000);
  paint();
  plus();
  assert(aircraft.arriveFt == 1100);
  paint();
  hold(false);
  assert(aircraft.arriveFt == 0 && aircraft.sane());
  paint();
  cell(FigGlide);  // Best glide speed, held down until it meets the stall speed.
  paint();
  hold(false);
  assert(aircraft.glideKt == aircraft.stallKt && aircraft.sane());
  // The FLC speeds: climb up one, descent held up until it meets the top of the green arc.
  paint();
  cell(FigClimb);
  assert(aircraftRow == FigClimb);
  paint();
  plus();
  assert(aircraft.climbKt == da40.figures.climbKt + 1);
  paint();
  cell(FigDescent);
  assert(aircraftRow == FigDescent);
  paint();
  hold(true);
  assert(aircraft.descentKt == aircraft.cautionKt && aircraft.sane());
  // The take-off speeds never go below the stall with landing flaps, and the white arc keeps its order.
  paint();
  cell(FigVr);
  paint();
  hold(false);
  assert(aircraft.rotateKt == aircraft.flapsStallKt && aircraft.sane());
  paint();
  cell(FigVfe);
  paint();
  hold(false);
  assert(aircraft.flapsLimitKt == aircraft.flapsStallKt + 1 && aircraft.sane());
  // The landing distance moves 50 ft at a time, and the runway asked for moves with it.
  assert(aircraft.landingFt == 2150 && landingNeedFt(0, true) == 2150);
  paint();
  cell(FigLanding);
  assert(aircraftRow == FigLanding);
  paint();
  plus();
  assert(aircraft.landingFt == 2200 && landingNeedFt(0, true) == 2200 && aircraftUnsaved);
  paint();
  plus();
  assert(aircraft.landingFt == 2250 && landingNeedFt(0, true) == 2250);
  // The approach speed sets the category: from the AFM's 77 kt (A), held up into B at 91 kt.
  assert(da40.figures.approachKt == 77);
  assert(categoryForKt(77) == 0 && categoryForKt(90.9f) == 0 && categoryForKt(91) == 1 && categoryForKt(120) == 1);
  assert(categoryForKt(121) == 2 && categoryForKt(141) == 3 && categoryForKt(166) == 4);
  paint();
  cell(FigVref);
  assert(aircraftRow == FigVref);
  for (int i = 0; i < 14; i++) {
    paint();
    plus();
  }
  assert(aircraft.approachKt == 91 && approachCategory() == 1 && aircraft.sane());
  paint();
  save("settings-aircraft-edited");
  // Another profile: the C172S, its own figures and tables; the DA40 NG's changes are kept with it.
  press(SelectAircraft, 1);
  assert(!strcmp(flownAircraft->id, "fw:C172S") && !memcmp(&aircraft, &c172.figures, sizeof(aircraft)) && !aircraftUnsaved);
  assert(flownAircraft->limitLoadG == 3.8f && climbRateFpm(0) == 728 && landingNeedFt(0, true) == 1350);
  assert(fabsf(flight.mass - 2550 / aircraftfile::lbPerKg) < .5f && fabsf(flight.area - 174 / aircraftfile::sqFtPerM2) < .01f);
  paint();
  save("settings-aircraft-c172");
  press(AircraftSection, 1);
  paint();
  save("settings-aircraft-c172-performance");
  press(AircraftSection, 2);
  paint();
  save("settings-aircraft-c172-cruise");
  press(AircraftSection, 3);
  paint();
  save("settings-aircraft-c172-airframe");
  press(AircraftSection, 0);
  paint();
  // The third: the Archer III, its tables read from Piper's graphs.
  press(SelectAircraft, 2);
  assert(!strcmp(flownAircraft->id, "fw:PA28-181") && aircraft.approachKt == 66 && climbRateFpm(0) == 690 &&
         landingNeedFt(0, true) == 1450 && flownAircraft->cruiseRows == 8 && flownAircraft->takeoffRows == 5);
  paint();
  save("settings-aircraft-pa28");
  press(AircraftSection, 2);
  paint();
  save("settings-aircraft-pa28-cruise");
  press(AircraftSection, 0);
  paint();
  press(SelectAircraft, 0);
  assert(!strcmp(flownAircraft->id, "fw:DA40NG") && aircraft.approachKt == 91 && aircraft.landingFt == 2250);
  assert(climbRateFpm(0) == 651 && flight.mass == 1310);
  // Reset figures, in the head: the second touch puts back the profile's own; the call sign stays.
  paint();
  press(AircraftReset);
  assert(confirmAircraftReset && aircraft.glideKt == aircraft.stallKt);
  paint();
  press(AircraftReset);
  assert(!confirmAircraftReset && !aircraftUnsaved && !memcmp(&aircraft, &da40.figures, sizeof(aircraft)));
  paint();
  drawPage();
  assert(targetFor(AircraftReset, -1) < 0);  // Nothing left to reset: the key takes no touch.

  // Profiles on the card: aircraft/, read by the card's task (profiles::scan) and taken by the loop. One the
  // panel flies by, with its own call sign, and one it will not, which says why. Chosen, the profile is kept
  // whole on the panel, so it is flown from power-on with no card in; a changed file is read again.
  {
    const char* root = ".build/aircraft-checks";
    std::filesystem::create_directories(std::filesystem::path(root) / "aircraft");
    auto write = [](const char* name, const std::string& text) {
      FILE* f = fopen((std::string(".build/aircraft-checks/aircraft/") + name).c_str(), "wb");
      assert(f);
      fwrite(text.data(), 1, text.size(), f);
      fclose(f);
    };
    const std::string skyhawk = std::string(builtinaircraft::files[1].text) + "short   GABC 172\ncallsign C-GABC\n";
    write("C172-GABC.txt", skyhawk);
    write("Broken.txt", "true-horizon-aircraft 1\nname Broken\nshort Broken\nvno 90\n");
    write("notes.md", "Not a profile.");
    profiles::scan(root);
    profiles::tick();
    using profiles::entries;
    // Sorted by name: Broken.txt, then C172-GABC.txt, after the firmware's three.
    assert(profiles::entryCount == 5 && !entries[3].usable && !strncmp(entries[3].why, "No vs0", 6) && entries[4].usable &&
           !strcmp(entries[4].id, "sd:C172-GABC") && !strcmp(entries[4].callSign, "C-GABC"));
    aircraftSection = 0;
    paint();
    save("settings-aircraft-card");
    press(SelectAircraft, 4);
    assert(flownAircraft->fromCard && !strcmp(callSign, "C-GABC") && !strcmp(flownAircraft->shortName, "GABC 172"));
    assert(prefs.getBytesLength("ac_card") == sizeof(AircraftData));
    press(AircraftSection, 3);
    paint();
    save("settings-aircraft-card-airframe");
    press(AircraftSection, 0);
    // Power off and on with no card: the profile flown is the one kept, listed after the firmware's.
    profiles::cardSerial = profiles::seenSerial = 0;
    loadPanelSettings();
    assert(!strcmp(flownAircraft->id, "sd:C172-GABC") && !strcmp(callSign, "C-GABC") && profiles::entryCount == 4 &&
           climbRateFpm(0) == 728);
    // The card in again, its file changed: read again.
    write("C172-GABC.txt", skyhawk + "vref 66\n");
    profiles::scan(root);
    profiles::tick();
    assert(aircraft.approachKt == 66 && flownAircraft->figures.approachKt == 66 && profiles::entryCount == 5);
    paint();
    press(SelectAircraft, 0);
    assert(!strcmp(flownAircraft->id, "fw:DA40NG") && !*callSign);
    profiles::cardSerial = profiles::seenSerial = 0;
    profiles::listEntries();
  }

  // Driving, in Flight: On, then Off.
  tab = FlightTab;
  paint();
  press(ToggleDriving);
  assert(drivingMode);
  paint();
  save("settings-flight-driving");
  press(ToggleDriving);
  assert(!drivingMode);
  // The height call, a tap on its value.
  paint();
  press(SetHeightCall, 1);
  assert(heightCallFt == 300);
  paint();
  press(SetHeightCall, 3);
  assert(heightCallFt == 500);

  // Two-step confirmations.
  liveBench();
  page = Settings;
  tab = CalibrateTab;
  calibrationRow = PitotCal;
  paint();
  // Proves part of SNS-058, SNS-103.
  press(ZeroPitot);
  assert(confirmZero);
  paint();
  save("settings-calibrate-pitot-confirm");
  press(SelectCalibration, PitotCal);  // Anything else withdraws it.
  assert(!confirmZero);
  paint();
  press(ClearMount);  // Reset level and nose, in the head
  assert(confirmClear);
  paint();
  press(ZeroPitot);  // Any other control withdraws the confirmation.
  paint();
  assert(!confirmClear && confirmZero);
  save("settings-calibrate-confirm");
  press(SelectCalibration, LevelCal);
  assert(!confirmZero);

  // Proves SNS-144.
  // Set wings level: one tap starts it, it takes the level by itself once the unit has been still a second,
  // and says what it is waiting for meanwhile. A unit that keeps moving is not levelled, and is told so; a
  // second tap cancels. Never a tap that does nothing.
  {
    const Mount mountWas = mount;
    const CabinImu handWas = hand;
    auto wait = [](uint32_t ms) {
      for (uint32_t end = hostMillis + ms; hostMillis < end;) {
        hostMillis += 50;
        hand.poseAt = hostMillis;
        observeGesture();
      }
    };
    hand = cabin;
    hand.aligning = false;
    hand.gyro[0] = hand.gyro[1] = hand.gyro[2] = 0;
    mount = Mount{};
    paint();
    press(LevelMount);
    assert(gesture == Levelling && !mount.leveled);
    hand.gyro[0] = 10 * DEG_TO_RAD;  // A hand still settling it.
    wait(2000);
    paint();
    assert(gesture == Levelling && !mount.leveled && wasDrawn(textsDrawn(), "Hold the unit still."));
    save("settings-calibrate-levelling");
    hand.gyro[0] = 2 * DEG_TO_RAD;  // An engine idling under it: still enough.
    wait(900);
    assert(gesture == Levelling);
    wait(200);
    assert(gesture == Idle && mount.leveled && !strcmp(alignmentNote, "Level saved."));
    paint();
    save("settings-calibrate-levelled");
    press(LevelMount);  // Again at once, as the attitude comes back from the last one: it waits, then takes it.
    hand.aligning = true;
    wait(1500);
    paint();
    assert(gesture == Levelling && wasDrawn(textsDrawn(), "Waiting for the attitude sensor."));
    hand.aligning = false;
    wait(1100);
    assert(gesture == Idle && mount.leveled);
    paint();
    press(LevelMount);
    paint();
    press(LevelMount);  // Cancel.
    assert(gesture == Idle && !strcmp(alignmentNote, "Level cancelled."));
    paint();
    press(LevelMount);
    hand.gyro[1] = 20 * DEG_TO_RAD;
    wait(levelGiveUpMs + 100);
    assert(gesture == Idle && strstr(alignmentNote, "kept moving"));
    mount = mountWas;
    applyCabinMount(mount);
    hand = handWas;
    alignmentNote = "";
    liveBench();  // The seconds it took have aged the bench's readings.
    page = Settings;
    tab = CalibrateTab;
    calibrationRow = PitotCal;
    paint();
  }

  // Proves SNS-183.
  // With no airspeed, the attitude filter is given the GPS's whole speed: 20 kt over the ground and 18,000 fpm
  // down is 179 kt along the path, not 20. With an airspeed it is given that.
  {
    const float iasWas = liveIas, knotsWas = gps.knots, climbWas = gps.climbFpm;
    assert(live && gps.hasFix());
    liveIas = NAN, gps.knots = 20, gps.climbFpm = -18000;
    feedAttitudeSpeed();
    assert(fabsf(lastAttitudeSpeed / .514444f - hypotf(20, 18000 / 101.27f)) < .5f);
    liveIas = 150;
    feedAttitudeSpeed();
    assert(fabsf(lastAttitudeSpeed / .514444f - (isfinite(airTemp.ratio) ? airTemp.tasKt(150) : 150)) < .5f);
    liveIas = iasWas, gps.knots = knotsWas, gps.climbFpm = climbWas;
    feedAttitudeSpeed();
  }
  // Proves part of SNS-058, SNS-103.
  // Moving: the pitot zero is refused.
  gps.knots = 14;
  paint();
  press(ZeroPitot);
  assert(!confirmZero && *zeroNote);
  paint();
  save("settings-calibrate-moving");
  gps.knots = 0;
  tap(setL + 100, headH / 2);  // The head's words: no control.
  // Proves part of SNS-103.
  // No GPS fix, as in a hangar: GPS cannot say, and the confirm tap alone allows it. In flight with GPS lost
  // it is refused: no groundspeed says moving, and the zero would be taken in the cruise's ram pressure.
  {
    const CabinGps gpsWas = gps;
    const AirGround groundWas = airGroundState;
    paint();
    gps.fixType = 0;
    gps.valid = false;
    assert(!gps.hasFix());
    airGroundState.state = AirGround::Ground;
    *zeroNote = 0;
    press(ZeroPitot);
    assert(confirmZero && !*zeroNote);
    paint();
    press(SelectCalibration, PitotCal);
    assert(!confirmZero);
    paint();
    airGroundState.state = AirGround::Airborne;
    press(ZeroPitot);
    assert(!confirmZero && !strcmp(zeroNote, "In flight. Zero only when stopped."));
    gps = gpsWas;
    airGroundState = groundWas;
    tap(setL + 100, headH / 2);
    *zeroNote = 0;
  }

  tab = PodTab;
  paint();
  // The pod's sensors, each with the word Systems gives it, and a tap on one opens it there.
  {
    std::vector<std::string> seen = textsDrawn();
    for (int i = podFirstRow; i < systemRows; i++) {
      SystemLine line = systemLine(i, framePod);
      assert(rowValue(seen, line.name) == line.status);
    }
    press(OpenSystemRow, laserRow);
    assert(tab == SystemsTab && systemRow == laserRow);
    systemRow = 0;
    tab = PodTab;
    paint();
  }
  // The pod's own account of itself: a pod from before it says nothing; one that restarted by a watchdog says
  // so, in amber, with where its loop was and how often its sensors' bus had to start again.
  {
    assert(rowValue(textsDrawn(), "Last start") == "Not reported");
    const PodLink::Health healthWas = hostPod.reply.health;
    hostPod.reply.health = {7, uint8_t(2 | PodLink::StepPitot << 4), 3};  // Task watchdog (6), plus 1.
    paint();
    std::vector<std::string> seen = textsDrawn();
    assert(rowValue(seen, "Last start") == "Task watchdog");
    assert(rowValue(seen, "Restarts by itself") == "2 " DOT " in pitot");
    assert(rowValue(seen, "Sensor bus restarts") == "3");
    save("settings-pod-health");
    hostPod.reply.health = healthWas;
    paint();
  }
  // Proves part of SNS-060.
  press(ForgetPod);
  assert(confirmForget);
  paint();
  save("settings-pod-confirm");
  press(ForgetPod);  // Confirm forget
  assert(!*hostPod.paired);
  hostPod.count = 2;
  snprintf(hostPod.nearby[0].id, sizeof(hostPod.nearby[0].id), "TH-Pod-5A5BF9");
  hostPod.nearby[0].rssi = -48;
  snprintf(hostPod.nearby[1].id, sizeof(hostPod.nearby[1].id), "TH-Pod-7C01D2");
  hostPod.nearby[1].rssi = -81;
  hostPod.connected = false;
  paint();
  save("settings-pod-unpaired");
  // Proves part of SNS-060.
  press(PairPod, 0);  // Pair the first
  assert(!strcmp(hostPod.paired, "TH-Pod-5A5BF9"));

  // The Phone page. The code drawn is the pairing's, module for module.
  tab = PhoneTab;
  paint();
  auto codeDrawn = [] {
    qr::Code code;
    char words[qr::capacity + 1];
    phonelink::pairingText(words, sizeof(words));
    assert(strlen(words) == 74 && qr::encode(words, strlen(words), code));
    assert(phoneCode.generation == phonelink::pairing.generation);
    for (int y = -qr::quiet; y < qr::size + qr::quiet; y++)
      for (int x = -qr::quiet; x < qr::size + qr::quiet; x++) {
        bool dark = x >= 0 && y >= 0 && x < qr::size && y < qr::size && code.dark(x, y);
        // The middle of the module, and its corners. The code is at the head of the group's left column.
        int left = setX + 16 + (x + qr::quiet) * phoneCodeModule, top = railTop + 8 + (y + qr::quiet) * phoneCodeModule;
        assert(frame[(top + 3) * W + left + 3] == (dark ? night : white));
        if (x >= 0 && y >= 0 && x < qr::size && y < qr::size)
          assert(frame[top * W + left] == (dark ? night : white) && frame[(top + 6) * W + left + 6] == (dark ? night : white));
      }
  };
  codeDrawn();
  // A phone says hello, as the app does after it has scanned the code, and is streamed to.
  {
    phonewire::Hello hello{};
    phonelink::header(hello, phonewire::Type::Hello);
    snprintf(hello.phoneName, sizeof(hello.phoneName), "Pixel 8 Pro");
    phonesign::sign(phonelink::pairing.secret, &hello, sizeof(hello) - phonesign::macBytes, hello.mac);
    uint8_t reply[sizeof(phonewire::Welcome)];
    bool adopt = false;
    // Once to be given the panel's number, and again with it.
    assert(phonelink::receive(reinterpret_cast<const uint8_t*>(&hello), sizeof(hello), millis(), reply, sizeof(reply), adopt) == sizeof(reply) && !adopt);
    phonewire::Welcome asked;
    memcpy(&asked, reply, sizeof(asked));
    assert(asked.result == phonewire::Result::Challenge);
    hello.challenge = asked.challenge;
    phonesign::sign(phonelink::pairing.secret, &hello, sizeof(hello) - phonesign::macBytes, hello.mac);
    assert(phonelink::receive(reinterpret_cast<const uint8_t*>(&hello), sizeof(hello), millis(), reply, sizeof(reply), adopt) == sizeof(reply) && adopt);
    phonelink::service(millis());
    assert(phonelink::streaming(millis()) && !strcmp(phonelink::pairing.phone, "Pixel 8 Pro"));
    hostPhoneRadio.stations = 1;
    phonelink::shared->flightsPerSecond = 50;
    phonelink::shared->pingsPerSecond = 5;
    phonelink::shared->gapShownMs = 240;
    phonelink::shared->commands = 12;
    phonelink::shared->refused = 1;
  }
  paint();
  save("settings-phone");
  // Forget phone asks first, and any other key withdraws the question.
  phonelink::Pairing before = phonelink::pairing;
  press(ForgetPhone);
  assert(confirmForgetPhone && !strcmp(phonelink::pairing.password, before.password));
  paint();
  save("settings-phone-confirm");
  press(SelectTab, PhoneTab);  // Anything else.
  assert(!confirmForgetPhone && !strcmp(phonelink::pairing.password, before.password));
  paint();
  press(ForgetPhone);
  assert(confirmForgetPhone);
  paint();
  tap(railW / 2, railTop + railPitch / 2 + PhoneTab * railPitch);  // Another control.
  assert(!confirmForgetPhone && tab == PhoneTab && !strcmp(phonelink::pairing.password, before.password));
  paint();
  press(ForgetPhone);
  paint();
  press(ForgetPhone);  // Confirm forget
  // A new password and secret under the same name, no phone, and the stream ended at once.
  assert(!confirmForgetPhone && strcmp(phonelink::pairing.password, before.password) && memcmp(phonelink::pairing.secret, before.secret, sizeof(before.secret)));
  assert(!strcmp(phonelink::pairing.id, before.id) && phonelink::pairing.generation == before.generation + 1);
  assert(!*phonelink::pairing.phone && !phonelink::streaming(millis()) && !phonelink::quality(millis()).connected);
  hostPhoneRadio.stations = 0;
  paint();
  codeDrawn();  // The new pairing's code, not the old one's.
  hostPhoneRadio = PhoneRadioStatus{};
  hostPhoneRadio.up = true;

  // Pod absent altogether, and the simulator page while flying the simulator.
  liveBench();
  page = Settings;
  hostPod.connected = false;
  hostPod.receivedAt = 0;
  tab = SystemsTab;
  systemRow = laserRow;
  show();
  save("settings-systems-pod-lost");
  systemRow = 0;
  simulatorScenes();

  // Altimeter keys in Settings: a held key repeats and the write waits for it to stop.
  liveBench();
  page = Settings;
  tab = FlightTab;
  baroSetting = 2992;
  show();
  Spot more = spot(BaroNudge, 1);  // +
  touchDown(more.x, more.y, millis());
  assert(baroSetting == 2993 && baroUnsaved);
  for (int i = 0; i < 20; i++) {
    hostMillis += 50;
    touchHeld(millis());
    serviceControls(millis());
  }
  assert(baroSetting > 2996 && baroUnsaved);
  touchUp();
  hostMillis += 1600;
  serviceControls(millis());
  assert(!baroUnsaved && !settingsUnsaved);
  paint();
  press(BaroQuickStandard);  // STD
  assert(baroSetting == standardBaro);
  paint();
  tap(closeX + closeW / 2, headH / 2);  // Close: back to the flight display
  assert(page == Instrument && !baroUnsaved);
}
// A key of the keyboard's grid (DirectScreen.h, keyCell): four rows of ten cells across the screen.
void keyboardKey(int row, int column) {
  paint();
  tap(column * keyCellW + keyCellW / 2, directKeysTop + row * directKeyPitch + directKeyPitch / 2);
}
void type(char c) {
  static const char* const rows[] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
  if (c == ' ') return paint(), press(SearchKey, ' ');
  for (int r = 0; r < 4; r++)
    if (const char* at = strchr(rows[r], c)) {
      keyboardKey(r, int(at - rows[r]));
      return;
    }
  assert(!"no such key");
}
void type(const char* text) {
  for (; *text; text++) type(*text);
}
// A key of the coordinate keypad: four columns, the figures in the first three.
void keypadKey(int row, int column) {
  paint();
  tap(column * (W / 4) + W / 8, directKeysTop + row * directKeyPitch + directKeyPitch / 2);
}
void typeFigures(const char* text) {
  for (; *text; text++) {
    if (*text == '0')
      keypadKey(3, 0);
    else if (*text == '.')
      keypadKey(3, 2);
    else
      keypadKey((*text - '1') / 3, (*text - '1') % 3);
  }
}
void directScenes() {
  // Airborne over Toronto in the simulator, as in the flight scene.
  simulatorFlight();
  leg = ActiveLeg{};
  recentCount = 0;
  *latitudeText = *longitudeText = 0;
  show();
  // The nearest runway long enough for the aircraft is two taps away: the direct-to key opens the
  // nearest list with it selected, and Fly direct is lit.
  unsigned tapsBefore = touches;
  navBar();
  assert(page == Direct && directTab == NearestList && nearbyCount == nearbyCapacity);
  for (unsigned i = 1; i < nearbyCount; i++) assert(nearby[i].nauticalMiles >= nearby[i - 1].nauticalMiles);
  for (unsigned i = 0; i < nearbyCount; i++) assert(onLand(navdata::airports[nearby[i].index]));
  unsigned usable = 0;
  while (!runwayLongEnough(navdata::airports[nearby[usable].index])) usable++;
  assert(usable < 5 && hasChosen && sameWaypoint(chosen, airportWaypoint(nearby[usable].index)));
  // Nothing is flown: there is no route to end, and nothing under where that key would be.
  paint();
  assert(targetFor(EndRoute) < 0);
  save("direct-nearest");
  press(DirectActivate);
  assert(touches - tapsBefore == 2 && page == Instrument && leg.active &&
         sameWaypoint(leg.to, airportWaypoint(nearby[usable].index)) && recentCount == 1);
  // Opened again, the place being flown to is the one selected, and End route is there.
  show();
  navBar();
  assert(page == Direct && directTab == NearestList && hasChosen && sameWaypoint(chosen, leg.to));
  paint();
  save("direct-destination");
  // End route is beside Close and throws the route away: it asks first, and any other touch
  // withdraws the question.
  press(EndRoute);
  assert(page == Direct && leg.active && confirmEndRoute);
  paint();
  save("direct-end-route-confirm");
  press(DirectRow, 1);
  assert(page == Direct && leg.active && !confirmEndRoute);
  paint();
  press(EndRoute);
  paint();
  press(EndRoute);
  assert(page == Instrument && !leg.active && !confirmEndRoute);
  recentCount = 0;

  show();
  navBar();
  paint();
  press(DirectRow, 1);  // Second row
  assert(hasChosen && sameWaypoint(chosen, airportWaypoint(nearby[1].index)));
  paint();
  save("direct-selected");
  press(AddToPlan);  // Add to plan, from any list. A second press has nothing to do.
  assert(plan.count == 1 && sameWaypoint(plan.points[0], chosen) && !queryUsed);
  paint();
  assert(targetFor(AddToPlan) < 0);
  tap(directSplit + 50, directCardKeys + 26);  // Where Add to plan is.
  assert(plan.count == 1);
  plan.count = 0;
  planEdited();
  paint();
  press(DirectPage, 1);  // Next page, at the foot of the list's edge
  assert(directPage == 1);
  paint();
  save("direct-page-2");
  press(DirectPage, 0);
  assert(directPage == 0);
  paint();
  press(DirectActivate);  // Fly direct
  assert(page == Instrument && leg.active && !leg.originPending && sameWaypoint(leg.to, chosen) && recentCount == 1 &&
         leg.lengthNm > 0 && leg.planIndex == -1);
  show();
  assert(navNow.valid && fabsf(navNow.crossTrackNm) < .05f && fabsf(navNow.alongNm - leg.lengthNm) < .05f);
  save("flight-direct-active");

  // The kinds of place Nearest shows. It opens on the aerodromes alone. A kind tapped is added or taken away; from
  // All, a kind tapped is that kind alone; taking away the last kind shown shows them all again.
  {
    Waypoint flownTo = leg.to;
    unsigned recentBefore = recentCount;
    navBar();
    assert(page == Direct && directTab == NearestList && nearestShow == ShowAirports);
    paint();
    press(DirectShow, NavaidPoint);
    assert(nearestShow == (ShowAirports | ShowNavaids));
    paint();
    press(DirectShow, AirportPoint);
    assert(nearestShow == ShowNavaids && nearbyCount == nearbyCapacity && hasChosen);
    for (unsigned i = 0; i < nearbyCount; i++) assert(nearby[i].kind == NavaidPoint);
    for (unsigned i = 1; i < nearbyCount; i++) assert(nearby[i].nauticalMiles >= nearby[i - 1].nauticalMiles);
    // The navaid's row: its mark, its frequency with the unit, its kind; the card the same and where it is.
    std::vector<std::string> seen = textsDrawn();
    int toronto = findNavaid(directRow(0));
    assert(toronto >= 0 && wasDrawn(seen, navaidFrequency(navdata::navaids[toronto])) && wasDrawn(seen, "Navaids"));
    save("direct-nearest-navaids");
    press(DirectShow, FixPoint);  // A second kind is added to the first.
    assert(nearestShow == (ShowNavaids | ShowFixes));
    paint();
    press(DirectShow, FixPoint);
    press(DirectShow, NavaidPoint);  // The last one taken away: everything again.
    assert(nearestShow == (ShowAirports | ShowNavaids | ShowFixes));
    paint();
    press(DirectShow, FixPoint);  // From All: the fixes alone.
    assert(nearestShow == ShowFixes);
    paint();
    press(DirectShow, 4);
    assert(nearestShow == (ShowAirports | ShowNavaids | ShowFixes));
    bool kinds[4] = {};
    for (unsigned i = 0; i < nearbyCount; i++) kinds[nearby[i].kind] = true;
    assert(kinds[AirportPoint] && kinds[FixPoint] && !kinds[UserPoint]);
    // A fix in the list is placed from its VOR, as charted.
    for (unsigned i = 0; i < nearbyCount; i++)
      if (nearby[i].kind == FixPoint) {
        Waypoint f = hitWaypoint(nearby[i]);
        VorReference r = vorReference(f.latitude, f.longitude);
        assert(r.index >= 0 && r.nauticalMiles < 100 && *referenceWords(f));
        break;
      }
    paint();
    save("direct-nearest-all");
    // The same places on the map: north up, the aircraft among them, a tap on a mark selects it.
    press(DirectView, 1);
    assert(directMapShown && dmap.fitted);
    paint();
    assert(dmapCount == nearbyCount && targetFor(DirectMapPick) < 0 && targetFor(DirectMapZoom, 1) >= 0);
    save("direct-nearest-map");
    // A tap on a mark picks the nearest within a fingertip, as the finger lifts.
    int picked = -1;
    for (unsigned i = 0; i < dmapCount && picked < 0; i++) {
      const DirectMapMark& k = dmapMarks[i];
      if (k.selected || k.x < dmapL + 4 || k.x > dmapR - 4 || k.y < dmapT + 4 || k.y > dmapB - 4) continue;
      if (directMapMarkAt(int(k.x), int(k.y)) != int(i)) continue;
      tap(int(k.x), int(k.y));
      picked = int(i);
    }
    assert(picked >= 0 && hasChosen && sameWaypoint(chosen, directRow(unsigned(picked))));
    paint();
    // A drag that begins on a mark moves the map and picks nothing; a brush picks nothing either.
    {
      const DirectMapMark& k = dmapMarks[picked];
      Waypoint was = chosen;
      double west = dmap.longitude;
      int x = int(k.x), y = int(k.y);
      touchDown(x, y, millis());
      touchMove(x - 40, y);
      hostMillis += 60;
      touchUp();
      assert(dmap.longitude > west && !dmap.fitted && sameWaypoint(chosen, was));
      press(DirectMapFit);
      paint();
      int other = picked == 0 ? 1 : 0;
      touchDown(int(dmapMarks[other].x), int(dmapMarks[other].y), millis());
      touchUp();  // Held no time at all.
      assert(sameWaypoint(chosen, was));
    }
    // Ranged in, then dragged: it no longer holds the list, and Fit brings it back.
    float fittedPpn = dmap.ppn;
    press(DirectMapZoom, 1);
    assert(!dmap.fitted && fabsf(dmap.ppn - 2 * fittedPpn) < 1e-3f);
    paint();
    double before = dmap.longitude;
    touchDown(200, 300, millis());
    touchMove(260, 300);
    touchUp();
    assert(dmap.longitude < before);
    paint();
    press(DirectMapFit);
    assert(dmap.fitted);
    paint();
    assert(fabsf(dmap.ppn - fittedPpn) < 1e-3f);
    press(DirectView, 0);
    paint();
    press(DirectShow, AirportPoint);  // From All: the aerodromes alone, as it opened.
    assert(nearestShow == ShowAirports && !directMapShown);
    paint();
    press(CloseDirect);
    assert(leg.active && sameWaypoint(leg.to, flownTo) && recentCount == recentBefore);
    show();
  }

  // Search: the field at the top opens the keyboard. Before anything is typed it lists the
  // recent waypoints.
  navBar();
  paint();
  press(DirectTab, SearchList);
  assert(directTab == SearchList && !hitCount && directRows() == 1 && sameWaypoint(directRow(0), recents[0]));
  paint();
  save("direct-search-empty");
  press(DirectRow, 0);
  assert(hasChosen && sameWaypoint(chosen, recents[0]));
  // An ident with its national prefix left off: the best match is selected as it is typed.
  type("YYZ");
  assert(!strcmp(query, "YYZ") && hitCount == 2 && !strcmp(hitWaypoint(hits[0]).ident, "CYYZ"));
  assert(hasChosen && !strcmp(chosen.ident, "CYYZ") && findAirport(chosen) >= 0);
  paint();
  save("direct-search");
  press(DirectRow, 1);  // The second match is the VOR
  assert(hasChosen && !strcmp(chosen.ident, "YYZ") && chosen.kind == NavaidPoint);
  paint();
  press(DirectRow, 0);
  assert(!strcmp(chosen.ident, "CYYZ"));
  paint();
  press(SearchClear);  // The cross in the field clears it: the leg's waypoint is selected again.
  assert(!*query && !hitCount && hasChosen && sameWaypoint(chosen, leg.to));
  // More matches than fit: the page keys are at the edge of the list.
  type("TOR");
  assert(hitCount > 3 && directPage == 0);
  paint();
  press(DirectPage, 1);
  assert(directPage == 1);
  paint();
  save("direct-search-page-2");
  press(DirectPage, 0);
  assert(directPage == 0);
  paint();
  press(SearchClear);
  // A name.
  type("WITTMAN");
  assert(!strcmp(query, "WITTMAN") && hitCount);
  bool wittman = false;
  for (unsigned i = 0; i < hitCount; i++) wittman |= !strcmp(hitWaypoint(hits[i]).ident, "KOSH");
  assert(wittman);
  paint();
  save("direct-search-name");
  // Nothing matches: nothing is selected, and Fly direct does nothing.
  type("QQ");
  assert(!hitCount && !hasChosen);
  paint();
  save("direct-search-none");
  assert(targetFor(DirectActivate) < 0);
  tap(W - 60, directShortKeys + 26);  // Where Fly direct is.
  assert(page == Direct);
  for (int i = 0; i < 2; i++) keyboardKey(2, 9);  // Backspace
  assert(!strcmp(query, "WITTMAN") && hasChosen);
  // Closing and coming back starts a new search, on the list.
  paint();
  press(CloseDirect);
  assert(page == Instrument && !strcmp(query, "WITTMAN"));
  paint();
  navBar();
  assert(page == Direct && directTab == NearestList && !*query && !hitCount);
  paint();
  press(DirectTab, SearchList);
  type("WITTMAN");
  for (int i = 0; i < 7; i++) keyboardKey(2, 9);
  assert(!*query);
  // A held backspace repeats.
  type("KJFK");
  paint();
  Spot back = spot(SearchBackspace);
  touchDown(back.x, back.y, millis());
  for (int i = 0; i < 20; i++) {
    hostMillis += 50;
    touchHeld(millis());
  }
  touchUp();
  assert(!*query);
  // Nearest and Recent put the keyboard away.
  paint();
  press(DirectTab, RecentList);
  assert(directTab == RecentList);
  paint();
  press(DirectTab, NearestList);
  assert(directTab == NearestList);
  paint();
  press(CloseDirect);
  // A known ident takes its letters and three taps more: the key, the field, Fly direct.
  show();
  tapsBefore = touches;
  navBar();
  paint();
  press(DirectTab, SearchList);
  type("OSH");
  paint();
  press(DirectActivate);
  assert(touches - tapsBefore == 3 + 3 && page == Instrument && leg.active && !strcmp(leg.to.ident, "KOSH"));
  show();
  navBar();
  paint();
  press(DirectTab, SearchList);

  // A plan: Toronto City, a navaid, a fix, Oshawa. After Add to plan the next letter starts
  // the next waypoint. Then edit the plan and fly it.
  struct Entry {
    const char* ident;
    int row;  // "YYZ" finds the airport first, then the VOR.
  };
  for (Entry entry : {Entry{"CYTZ", 0}, Entry{"YYZ", 1}, Entry{"BULGE", 0}, Entry{"CYOO", 0}}) {
    type(entry.ident);
    assert(!strcmp(query, entry.ident) && hitCount && hasChosen);
    paint();
    if (entry.row) press(DirectRow, entry.row);
    assert(hasChosen && !strcmp(chosen.ident, entry.ident));
    paint();
    press(AddToPlan);  // Add to plan
    assert(queryUsed);
  }
  assert(plan.count == 4 && plan.points[1].kind == NavaidPoint && plan.points[2].kind == FixPoint && !navStorageError);
  paint();
  save("direct-search-added");
  keyboardKey(2, 9);  // Backspace edits what was typed after all.
  assert(!strcmp(query, "CYO") && !queryUsed);
  paint();
  press(DirectTab, PlanList);  // Plan
  assert(directTab == PlanList && planSelected == -1);
  paint();
  save("direct-plan");
  press(DirectRow, 2);  // Third waypoint
  assert(planSelected == 2 && hasChosen && !strcmp(chosen.ident, "BULGE"));
  paint();
  save("direct-plan-selected");
  // The plan on the map: its legs, each waypoint's mark and ident, BULGE ringed, a tap on another selects it.
  press(DirectView, 1);
  paint();
  assert(dmapCount == 4 && dmapMarks[2].selected && dmapMarks[1].mark == PlaceVor && dmapMarks[2].mark == PlaceFix);
  for (unsigned i = 0; i < 4; i++) assert(dmapMarks[i].x > dmapL && dmapMarks[i].x < dmapR && dmapMarks[i].y > dmapT && dmapMarks[i].y < dmapB);
  save("direct-plan-map");
  tap(int(dmapMarks[3].x), int(dmapMarks[3].y));
  assert(planSelected == 3 && !strcmp(chosen.ident, "CYOO"));
  paint();
  save("direct-plan-map-airport");
  press(DirectView, 0);
  paint();
  press(DirectRow, 2);
  assert(planSelected == 2 && !strcmp(chosen.ident, "BULGE"));
  paint();
  press(PlanMove, 0);  // Up the list
  assert(planSelected == 1 && !strcmp(plan.points[1].ident, "BULGE") && !strcmp(plan.points[2].ident, "YYZ"));
  paint();
  press(PlanMove, 1);  // Down it
  assert(planSelected == 2 && !strcmp(plan.points[2].ident, "BULGE"));
  paint();
  // Insert: the next place chosen goes in before BULGE, and the one after it after that one.
  press(PlanInsert);
  assert(directTab == SearchList && planInsertAt == 2);
  type("CYYZ");
  paint();
  save("direct-plan-insert");
  press(AddToPlan);
  assert(plan.count == 5 && !strcmp(plan.points[2].ident, "CYYZ") && !strcmp(plan.points[3].ident, "BULGE") && planInsertAt == 3);
  paint();
  press(DirectTab, PlanList);  // Back at the plan, the insertion is done.
  assert(planInsertAt == -1);
  paint();
  press(DirectRow, 2);
  paint();
  press(PlanRemove);
  assert(plan.count == 4 && !strcmp(plan.points[2].ident, "BULGE"));
  paint();
  press(DirectRow, 2);
  assert(planSelected == 2 && !strcmp(chosen.ident, "BULGE"));
  paint();
  press(PlanRemove);  // Remove
  assert(plan.count == 3 && planSelected == -1 && !strcmp(plan.points[2].ident, "CYOO"));
  paint();
  press(PlanReverse);  // The way home, and back again.
  assert(!strcmp(plan.points[0].ident, "CYOO") && !strcmp(plan.points[2].ident, "CYTZ"));
  paint();
  press(PlanReverse);
  assert(!strcmp(plan.points[0].ident, "CYTZ") && !strcmp(plan.points[2].ident, "CYOO"));
  paint();
  {
    // The leg flown, as the plan is edited about it. Flying YYZ to CYOO: reversed, that leg is not in the plan,
    // so it is a direct-to CYOO from here, the plan carried on from CYOO, now its first waypoint. Put back, the
    // direct-to stands. A waypoint put in before the one flown to does the same; one moved elsewhere changes nothing.
    ActiveLeg kept = leg;
    flyPlanLeg(2);
    planEdited();
    assert(leg.active && !leg.direct && leg.planIndex == 2);
    press(PlanReverse);
    assert(leg.active && leg.direct && leg.planIndex == 0 && !strcmp(leg.to.ident, "CYOO") &&
           fabs(leg.fromLatitude - shown.placeLatitude) < 1e-9);
    paint();
    press(PlanReverse);
    assert(leg.direct && leg.planIndex == 2 && !strcmp(leg.to.ident, "CYOO"));
    flyPlanLeg(2);
    assert(plan.insert(2, coordinateWaypoint(43.7, -79.0)));
    planEdited();
    assert(leg.direct && leg.planIndex == 3 && !strcmp(leg.to.ident, "CYOO"));
    plan.remove(2);
    flyPlanLeg(2);
    assert(plan.insert(0, coordinateWaypoint(43.5, -79.9)));  // Before the leg's start: the leg is still YYZ-CYOO.
    planEdited();
    assert(!leg.direct && leg.planIndex == 3);
    plan.remove(0);
    planEdited();
    assert(!leg.direct && leg.planIndex == 2);
    // Insert is not lit for the waypoint already either side of where it would go in.
    if (planSelected != 1) press(DirectRow, 1);
    assert(planSelected == 1);
    press(PlanInsert);
    chosen = plan.points[1];
    hasChosen = true;
    drawPage();
    assert(planInsertAt == 1 && targetFor(AddToPlan) < 0);
    chosen = plan.points[0];
    drawPage();
    assert(targetFor(AddToPlan) < 0);
    chosen = plan.points[2];
    drawPage();
    assert(targetFor(AddToPlan) >= 0);
    press(DirectTab, PlanList);
    assert(planInsertAt == -1 && plan.count == 3);
    leg = kept;
    planEdited();
    paint();
  }
  {
    // The map's range across 180 and near the pole: places either side of the date line together, and a typed
    // position at the pole draws a map at 85 degrees, not one of endless lines.
    FlightPlan kept = plan;
    ActiveLeg keptLeg = leg;
    leg = ActiveLeg{};
    plan = FlightPlan{};
    plan.add(coordinateWaypoint(52.0, 179.5));
    plan.add(coordinateWaypoint(52.0, -179.5));
    press(DirectView, 1);
    paint();
    assert(dmapCount == 2 && fabs(fabs(dmap.longitude) - 180) < .01 && dmap.ppn > 1 &&
           fabsf(dmapMarks[0].x - dmapMarks[1].x) < 400);
    plan = FlightPlan{};
    plan.add(coordinateWaypoint(89.999, 10));
    fitDirectMap();
    paint();
    assert(dmap.latitude <= 85.0 && dmapCount == 1);
    press(DirectView, 0);
    plan = kept;
    leg = keptLeg;
    planEdited();
    planSelected = -1;  // As the plan was: nothing selected.
    hasChosen = false;
    paint();
  }
  press(PlanClear);  // Clear plan asks first
  assert(confirmPlanClear && plan.count == 3);
  paint();
  save("direct-plan-clear");
  press(DirectRow, 0);  // Anything else withdraws it
  assert(!confirmPlanClear && planSelected == 0);
  paint();
  press(DirectRow, 0);  // A second tap lets go of the row
  assert(planSelected == -1);
  paint();
  press(DirectTab, SearchList);  // Add waypoint goes to the keyboard
  assert(directTab == SearchList);
  paint();
  press(DirectTab, PlanList);
  paint();
  press(PlanFly);  // Fly plan: the simulator is not at the first waypoint, so go to it.
  assert(page == Instrument && leg.active && leg.planIndex == 0 && !strcmp(leg.to.ident, "CYTZ"));
  show();
  save("flight-plan-active");
  // The nav bar opens the plan while one is being flown, anywhere along it.
  for (int x : {navLeft + 130, navBarX, W - 220})
    assert(targetAt(x, barY) >= 0 && targets[targetAt(x, barY)].action == OpenPlan);
  navBar();
  assert(page == Direct && directTab == PlanList && planSelected == 0);
  paint();
  save("direct-plan-flying");
  press(CloseDirect);
  assert(page == Instrument);
  ActiveLeg flown = leg;
  Waypoint recentKept[recentCapacity];
  unsigned recentKeptCount = recentCount;
  memcpy(recentKept, recents, sizeof(recentKept));
  show();
  // The menu's Map tile opens the moving map.
  menuTo(menuMap);
  assert(page == MapPage && mapState.up == TrackUp && !mapState.profileOpen && profileBox.y == mapBottom);
  // The map has the whole screen: nothing of the bar is there to tap.
  paint();
  assert(targetAt(menuCellX, barY) >= 0 && targets[targetAt(menuCellX, barY)].action != OpenMenu);
  show();
  save("map-track-up");
  // Close, in the corner as on every page.
  tap(closeX + closeW / 2, headH / 2);
  assert(page == Instrument);
  paint();
  menuTo(menuMap);
  assert(page == MapPage);
  paint();
  press(MapRange, 0);  // Closer.
  assert(mapState.range == 3);
  paint();
  press(MapRange, 1);  // Farther.
  assert(mapState.range == 4);
  paint();
  press(MapUpSet, NorthUp);
  assert(mapState.up == NorthUp);
  show();
  save("map-north-up");
  press(MapUpSet, DestinationUp);  // The destination, ranged to hold the aircraft, its sheet open.
  assert(mapState.up == DestinationUp && mapState.selected && !strcmp(mapState.selection.ident, leg.to.ident));
  show();
  save("map-destination");
  // A drag moves the map, and Re-centre puts it back.
  touchDown(300, 150, millis());
  touchMove(360, 190);
  touchUp();
  assert(mapState.panned && mapState.selected);
  show();
  press(MapRecentre);
  assert(!mapState.panned);
  paint();
  // The sheet's cross closes it. A tap on a place opens its sheet, and Fly direct flies there.
  press(MapCloseSheet);
  assert(!mapState.selected);
  paint();
  press(MapUpSet, NorthUp);
  show();
  {
    const MapMark* other = nullptr;
    for (unsigned i = 0; i < mapMarkCount && !other; i++)
      if (mapMarks[i].kind == AirportMark && mapMarks[i].labelled && mapMarks[i].x < sheetX - 30) other = &mapMarks[i];
    assert(other);
    char ident[8];
    strcpy(ident, other->text);
    tap(int(other->x), int(other->y));
    assert(mapState.selected && !strcmp(mapState.selection.ident, ident));
    show();
    save("map-place-sheet");
    press(MapFlyDirect);
    assert(leg.active && !strcmp(leg.to.ident, ident) && !mapState.selected);
    show();
  }
  // The map until the profile is asked for; PROFILE at the top right puts it in the map's place.
  assert(!mapState.profileOpen);
  tap(viewKeyX + viewKeyW * 3 / 4, headH / 2);  // Profile
  assert(mapState.profileOpen);
  show();
  assert(profileBox.y == sideBox.y && profileBox.y1 == sideBox.y1);
  assert(targetAt(400, 200) >= 0 && targets[targetAt(400, 200)].action == ProfileTouch);  // No map under it.
  save("map-profile-open");
  // A tap on the profile sets the altitude, the director turned on to fly it.
  director.disengage();
  tap(400, profileBox.y0 + 10);
  assert(director.on && director.selectedAltitude == int(lroundf(profileFeet(profileBox.y0 + 10) / 100)) * 100);
  show();
  save("map-profile-set");
  director.disengage();
  tap(viewKeyX + viewKeyW / 4, headH / 2);  // Map: the map again, the whole screen.
  assert(!mapState.profileOpen);
  show();
  assert(profileBox.y == mapBottom);
  tap(closeX + closeW / 2, headH / 2);  // Close.
  assert(page == Instrument);
  // What the map changed goes back for the checks that follow.
  leg = flown;
  recentCount = recentKeptCount;
  memcpy(recents, recentKept, sizeof(recentKept));
  editor.flash = NoEditor;
  editor.flashAt = 0;

  show();
  navBar();
  paint();
  press(DirectTab, RecentList);  // Recent
  assert(directTab == RecentList && hasChosen && recentCount >= 2);
  paint();
  save("direct-recent");
  // Coordinates are the keyboard's other keypad. It starts from where the aircraft is.
  press(DirectTab, SearchList);
  assert(directTab == SearchList);
  keyboardKey(3, 9);  // Lat / Lon
  assert(directTab == CoordinateEntry && hasChosen && !strcmp(chosen.ident, "USER") && !strncmp(latitudeText, "43.", 3));
  paint();
  save("direct-coordinates");
  // Type 44.5 over the latitude: the first key replaces the old value.
  typeFigures("44.5");
  assert(!strcmp(latitudeText, "44.5") && hasChosen && fabs(chosen.latitude - 44.5) < 1e-9);
  keypadKey(0, 3);  // Backspace twice leaves "44"
  keypadKey(0, 3);
  assert(!strcmp(latitudeText, "44"));
  paint();
  tap(directSplit * 3 / 4 - 40, directListTop + 38);  // Longitude field
  assert(editLongitude);
  char before[12];
  strcpy(before, longitudeText);
  assert(*before == '-');
  keypadKey(1, 3);  // E / W on a western longitude
  assert(!strcmp(longitudeText, before + 1));
  keypadKey(1, 3);
  assert(!strcmp(longitudeText, before));
  keypadKey(2, 3);  // Next goes to the other field, and back.
  assert(!editLongitude);
  keypadKey(2, 3);
  assert(editLongitude);
  paint();
  press(DirectClear);  // The cross in the field clears its figures and keeps its hemisphere.
  assert(!strcmp(longitudeText, "-") && !hasChosen);
  keypadKey(0, 3);  // Backspace has nothing to take.
  assert(!strcmp(longitudeText, "-"));
  paint();
  save("direct-coordinates-empty");
  typeFigures("79.6");
  assert(!strcmp(longitudeText, "-79.6") && hasChosen && fabs(chosen.longitude + 79.6) < 1e-9 && fabs(chosen.latitude - 44) < 1e-9);
  paint();
  press(DirectClear);
  typeFigures("190");  // Past 180 is not a position.
  assert(!strcmp(longitudeText, "-190") && !hasChosen);
  paint();
  save("direct-coordinates-invalid");
  for (int i = 0; i < 3; i++) keypadKey(0, 3);
  typeFigures("79.6");
  assert(hasChosen);
  keypadKey(3, 3);  // ABC: back to the letters
  assert(directTab == SearchList);
  paint();
  press(EndRoute);  // End route, and again to confirm it
  paint();
  press(EndRoute);
  assert(page == Instrument && !leg.active);
  // Simulator only: Jump puts the aircraft over the selected place.
  show();
  navBar();
  paint();
  press(DirectRow, 2);
  Waypoint there = chosen;
  paint();
  // The simulator's own keys, marked SIM and in its ice, so they are not taken for the page's.
  {
    std::vector<std::string> seen = textsDrawn();
    assert(wasDrawn(seen, "SIM") && wasDrawn(seen, "Jump") && targetFor(JumpTo) >= 0);
  }
  save("direct-jump");
  press(JumpTo);
  assert(page == Instrument && fabs(simLatitude - there.latitude) < 1e-9 && fabs(simLongitude - there.longitude) < 1e-9 &&
         sameWaypoint(recents[0], there));
  // An airport's card has Near as well: a start somewhere 1.5 to 4.8 NM out, spread over the
  // ring, headed for the field, 1,500 ft over it and 1,000 ft over the terrain at least.
  for (int i = 0; i <= 10; i++)
    for (int j = 0; j < 12; j++) {
      NearStart s = nearStart(43.68, -79.63, i / 10.f, j / 12.f);
      DirectLeg d = directLeg(s.latitude, s.longitude, 43.68, -79.63);
      assert(d.nauticalMiles > 1.49 && d.nauticalMiles < 4.81 && fabs(remainder(d.trueBearing - s.course, 360.)) < .5);
    }
  {
    show();
    navBar();
    paint();
    press(DirectTab, SearchList);
    type("CYYZ");
    assert(hasChosen && chosen.kind == AirportPoint && !strcmp(chosen.ident, "CYYZ"));
    Waypoint field = chosen;
    paint();
    save("direct-near");
    double lastLatitude = NAN;
    for (int k = 0; k < 3; k++) {  // Three starts, three different places.
      if (k) {
        paint();
        navBar();
        paint();
        assert(hasChosen && sameWaypoint(chosen, field));
      }
      press(StartNear);
      assert(page == Instrument && sameWaypoint(recents[0], field));
      DirectLeg d = directLeg(simLatitude, simLongitude, field.latitude, field.longitude);
      assert(d.nauticalMiles > 1.49 && d.nauticalMiles < 4.81 && fabs(remainder(d.trueBearing - flight.heading, 360.)) < .5);
      assert(fabsf(flight.altitude / flight.foot - (field.elevationFt + 1500)) < 1 && flight.bank == 0 && fabsf(flight.ias - 100) < 1);
      assert(simLatitude != lastLatitude);
      lastLatitude = simLatitude;
      settleJump(jumpedAt + 6000);
      assert(!simSettling && flight.height / flight.foot > 999);
    }
  }

  // How long a runway must be comes from the flight manual and nowhere else: the profile's
  // landing distance, grown by the manual's own table for the field's elevation and by its
  // factor for a runway that is not paved. These are the DA40 NG's figures at 1,310 kg.
  aircraft = flownAircraft->figures;
  auto about = [](float a, float b) { return fabsf(a - b) < .5f; };
  assert(landingNeedFt(0, true) == 2150 && landingNeedFt(-300, true) == 2150);  // Sea level, and below it.
  assert(about(landingNeedFt(500, true), 2150 * 655.f / 650));                   // Between two rows.
  assert(about(landingNeedFt(5000, true), 2150 * 704.f / 650));
  assert(about(landingNeedFt(0, false), 2150 * (650 + .45f * 318) / 650));       // Grass: 45 % on the ground roll.
  assert(about(landingNeedFt(10000, false), 2150 * (936 + .45f * 565) / 650));
  assert(isnan(landingNeedFt(10001, true)) && isnan(landingNeedFt(unknownElevation, true)));  // No figure, no offer.
  aircraft.landingFt = 4000;
  assert(landingNeedFt(0, true) == 4000 && about(landingNeedFt(5000, true), 4000 * 704.f / 650));
  aircraft = flownAircraft->figures;
  {
    navdata::Airport field{};
    field.elevationFt = 0;
    field.flags = 1 << 2;  // Hard.
    field.runwayHundredsFt = 21;
    assert(!runwayLongEnough(field));
    field.runwayHundredsFt = 22;
    assert(runwayLongEnough(field));
    field.flags = 2 << 2;  // Soft: 2,624 ft.
    field.runwayHundredsFt = 26;
    assert(!runwayLongEnough(field));
    field.flags = 0;  // Surface unknown: as soft.
    field.runwayHundredsFt = 27;
    assert(runwayLongEnough(field));
    field.elevationFt = unknownElevation;
    field.runwayHundredsFt = 90;
    assert(!runwayLongEnough(field));
  }

  // Parked on a 3,900 ft runway, the bar and the list both offer it. With a profile that needs
  // 4,000 ft it is still first in the list, and neither offers it.
  liveBench();
  nearestAt = 0;
  show();
  unsigned island = airportIndex("CYTZ");
  assert(navdata::airports[island].runwayHundredsFt == 39 && nearest.known && !strcmp(nearest.airport.ident, "CYTZ"));
  navBar();
  assert(page == Direct && nearby[0].index == island && hasChosen && !strcmp(chosen.ident, "CYTZ"));
  paint();
  press(CloseDirect);
  assert(page == Instrument);
  aircraft.landingFt = 4000;
  nearestAt = 0;
  show();
  assert(nearest.known && strcmp(nearest.airport.ident, "CYTZ") &&
         runwayLongEnough(navdata::airports[airportIndex(nearest.airport.ident)]));
  navBar();
  assert(page == Direct && nearby[0].index == island);
  assert(!hasChosen || runwayLongEnough(navdata::airports[airportIndex(chosen.ident)]));
  bool longerInView = false;
  for (unsigned i = 0; i < 5; i++) longerInView |= runwayLongEnough(navdata::airports[nearby[i].index]);
  assert(hasChosen == longerInView);
  paint();
  save("direct-nearest-longer-runway");
  press(CloseDirect);
  aircraft = flownAircraft->figures;

  // A grass strip long enough were it paved, and too short as it is. Parked on it, the bar
  // offers another runway, and the list has it first without choosing it. It can still be
  // selected and flown to: its card says the runway is short and what the landing needs there.
  NearAirport grass;
  bool found = nearestAirports(43.6275, -79.3962, &grass, 1, 1, true, [](const navdata::Airport& a) {
    return ((a.flags >> 2) & 3) == 2 && a.elevationFt != unknownElevation &&
           a.runwayHundredsFt * 100 >= landingNeedFt(a.elevationFt, true) && !runwayLongEnough(a);
  });
  assert(found);
  const navdata::Airport& strip = navdata::airports[grass.index];
  liveBench();
  gps.latitude = strip.latitude;
  gps.longitude = strip.longitude;
  nearestAt = 0;
  show();
  assert(nearest.known && !sameWaypoint(nearest.airport, airportWaypoint(grass.index)) &&
         runwayLongEnough(navdata::airports[findAirport(nearest.airport)]));
  navBar();
  assert(page == Direct && nearby[0].index == grass.index);
  assert(!hasChosen || !sameWaypoint(chosen, airportWaypoint(grass.index)));
  paint();
  press(DirectRow, 0);
  assert(hasChosen && sameWaypoint(chosen, airportWaypoint(grass.index)));
  paint();
  save("direct-short-runway");
  press(DirectActivate);
  assert(page == Instrument && leg.active && sameWaypoint(leg.to, airportWaypoint(grass.index)));

  // No fix, but a position remembered from before: distances are from it and say so.
  liveBench();
  show();
  gps.valid = false;
  *latitudeText = *longitudeText = 0;
  show();
  navBar();
  assert(page == Direct && directTab == NearestList && nearbyCount && shown.placeStale && hasChosen);
  paint();
  assert(targetFor(JumpTo) < 0 && targetFor(StartNear) < 0);  // No Jump outside the simulator.
  save("direct-last-position");
  press(DirectRow, 0);
  assert(hasChosen && !strcmp(chosen.ident, "CYTZ"));
  paint();
  // A leg chosen on the ground without a fix starts from the last position, and is steered
  // from it: the nose stands in for the track, so the director's NAV mode works before taxi.
  press(DirectActivate);
  assert(leg.active && !leg.originPending);
  show();
  assert(shown.placeSource == PositionSource::Last && shown.course && shown.courseFromNose);
  assert(navNow.active && navNow.valid && navNow.stale && !navNow.reckoned && isfinite(navNow.nm) &&
         isfinite(navNow.crossTrackNm) && isfinite(navNow.turn));
  assert(directorInputs().leg);
  save("live-leg-no-fix");
  gps.valid = true;
  show();
  assert(navNow.valid && !navNow.stale);
  leg = ActiveLeg{};

  // Never had a position at all: the list has nothing, search still works, and no
  // coordinates are invented.
  liveBench();
  gps.valid = false;
  lastFix = RememberedFix{};
  positionKeeper = PositionKeeper{};  // As after a power cycle.
  hadFix = false;
  recentCount = 0;
  nearest.known = false;
  show();
  assert(!shown.place && !north.magnetic && !nearest.known);
  save("live-no-position");
  navBar();
  assert(page == Direct && directTab == SearchList && !hasChosen);
  paint();
  save("direct-search-no-position");
  press(DirectTab, NearestList);
  assert(directTab == NearestList && !nearbyCount && !hasChosen);
  paint();
  save("direct-no-position");
  press(DirectTab, SearchList);
  type("YTZ");
  assert(hasChosen && !strcmp(chosen.ident, "CYTZ"));
  paint();
  save("direct-search-found-no-position");
  keyboardKey(3, 9);
  assert(directTab == CoordinateEntry && !*latitudeText && !strcmp(longitudeText, "-") && !hasChosen);
  paint();
  save("direct-coordinates-no-position");
  press(CloseDirect);
  assert(page == Instrument);
  *longitudeText = 0;
}
// The flight director: its key turns it on and off. Its two cards open sheets that set the
// targets, and the heading strip and altitude tape set them directly.
void runFrames(int n) {
  for (int i = 0; i < n; i++) {
    hostMillis += 50;
    paint();
  }
}
// ---- Approaches ---------------------------------------------------------------------------------
// The simulator somewhere, at an altitude above sea level, wings level.
void placeSim(double latitude, double longitude, float altitudeFt, float heading) {
  flight.ground = 0;  // Sea level: no terrain on the desktop.
  flight.reset(altitudeFt);
  flight.heading = heading;
  flight.ias = 100;
  flight.forward = 100 * flight.knot;
  simLatitude = latitude;
  simLongitude = longitude;
  baroSetting = standardBaro;
  baroOffsetFt = 0;
  flight.seaLevelPa = 101325;  // A standard day: 29.92 reads true.
  for (int i = 0; i < 3; i++) frameAt(millis());
}
// Where the approach puts a point `nm` out along its final course, before the threshold.
void onFinal(float nm, double& latitude, double& longitude) {
  const approach::Procedure& p = flown.flyer.procedure;
  float x = p.tx - nm * approach::sinDeg(p.finalCourse), y = p.ty - nm * approach::cosDeg(p.finalCourse);
  p.toEarth(x, y, latitude, longitude);
}
// The menu's Approach key, the nearest airports with an approach, Paine's approaches and the brief of its ILS, then
// the ILS flown: on the final down the path, at the minimums, and into the missed approach.
void approachScenes() {
  std::string here = __FILE__, root = here.substr(0, here.find_last_of("/\\")) + "/data";
  assert(approachpack::open(root.c_str()));
  double keptLatitude = simLatitude, keptLongitude = simLongitude;
  float keptBase = flight.ground;
  simulatorFlight();
  leg = ActiveLeg{};
  placeSim(48.10, -122.29, 3000, 160);  // 12 NM north of Paine.
  show();
  act(OpenApproach, 0);  // The Approach key of the menu (MenuScreen.h, on integration)
  assert(page == Approaches && approachPage.view == NearestApproaches && approachPage.nearCount == 3);
  assert(!strcmp(approachpack::pack.airports[approachPage.near[0].index].ident, "KPAE"));
  assert(approachPage.best[0].approach >= 0 && *approachPage.best[0].minimums);
  paint();
  save("approach-nearest");
  // Search: any airport on the card, by ident or by a word of its name.
  press(ApproachTab, SearchApproaches);  // The search field under the head.
  assert(approachPage.view == SearchApproaches && !*approachPage.query && approachPage.hitCount == 0);
  paint();
  save("approach-search-empty");
  for (char c : {'S', 'E', 'A'}) act(ApproachKey, c);
  assert(approachPage.hitCount > 0 && !strcmp(approachpack::pack.airports[approachPage.hits[0].index].ident, "KSEA"));
  paint();
  save("approach-search-sea");
  act(ApproachBackspace, 0);
  act(ApproachBackspace, 0);
  act(ApproachBackspace, 0);
  for (char c : {'P', 'A', 'I', 'N', 'E'}) act(ApproachKey, c);  // A word of a name.
  paint();
  save("approach-search-name");
  act(ApproachClear, 0);
  for (char c : {'S', 'E', 'A'}) act(ApproachKey, c);
  act(ApproachRow, 0);
  assert(approachPage.view == AirportApproaches && browsed.data && !strcmp(browsed.entry().ident, "KSEA"));
  paint();
  save("approach-search-opened");
  act(ApproachTab, NearestApproaches);
  assert(approachPage.view == NearestApproaches && approachPage.nearCount == 3);
  paint();  // The keys tapped next are the ones it draws.

  press(ApproachAirport);  // All approaches
  assert(approachPage.view == AirportApproaches && browsed.data && approachPage.selected == approachPage.best[0].approach);
  paint();
  save("approach-airport-best");
  // The ILS Z, by name.
  int ils = -1;
  for (unsigned k = 0; k < browsed.block->approaches; k++) {
    char name[48];
    approachName(name, sizeof(name), browsed, browsed.approaches[k]);
    if (!strcmp(name, "ILS Z RWY 16R")) ils = int(k);
  }
  assert(ils >= 0);
  approachPage.listPage = ils / int(approachRowsPerPage);
  paint();
  press(ApproachRow, ils % int(approachRowsPerPage));
  assert(approachPage.view == ApproachDetail && approachPage.selected == ils && approachPage.tab == BriefTab);
  paint();
  save("approach-brief");
  // Every tab of it.
  static const char* const tabShots[] = {"", "approach-legs", "approach-profile", "approach-minimums-tab", "approach-missed-tab",
                                         "approach-airport-tab"};
  for (int t = 1; t < approachDetailTabs; t++) {
    press(ApproachDetailTab, t);
    assert(approachPage.tab == t);
    paint();
    save(tabShots[t]);
  }
  // The RNAV approaches of the same runway, briefed and in profile.
  for (unsigned k = 0; k < browsed.block->approaches; k++) {
    char name[48];
    approachName(name, sizeof(name), browsed, browsed.approaches[k]);
    if (strncmp(name, "RNAV", 4) || !strstr(name, "16R")) continue;
    press(ApproachBack);  // Back to the list, in the head
    assert(approachPage.view == AirportApproaches);
    approachPage.listPage = int(k) / int(approachRowsPerPage);
    paint();
    press(ApproachRow, int(k) % int(approachRowsPerPage));
    assert(approachPage.view == ApproachDetail && approachPage.selected == int(k) && approachPage.tab == BriefTab);
    paint();
    save("approach-rnav-brief");
    press(ApproachDetailTab, ProfileTab);
    paint();
    save("approach-rnav-profile");
    press(ApproachDetailTab, LegsTab);
    paint();
    save("approach-rnav-legs");
    break;
  }
  press(ApproachBack);
  approachPage.listPage = ils / int(approachRowsPerPage);
  paint();
  press(ApproachRow, ils % int(approachRowsPerPage));
  assert(approachPage.selected == ils && approachPage.tab == BriefTab);
  paint();
  int choices = joinChoices(browsed.approaches[ils]);
  for (int i = 0; i < choices && strcmp(joinName(browsed, browsed.approaches[ils], approachPage.from), "Vectors to final"); i++) {
    press(ApproachJoin);
    paint();
  }
  assert(!strcmp(joinName(browsed, browsed.approaches[ils], approachPage.from), "Vectors to final"));
  press(ApproachFly);
  assert(flown.flyer.active && page == Instrument && director.on && leg.active);
  assert(flown.flyer.step == flown.flyer.procedure.finalFix);
  show();
  assert(director.lateral == FlightDirector::Nav);
  // The clock's arrival is at the approach's end, the missed approach point, not at the final fix the leg is to.
  assert(approachRestNm() > 3 && minutesToEnd(shown, navNow) > navNow.eteMin + 1);
  save("approach-vectors");

  // Five miles out on the final, on the path: the director descends on it.
  double lat, lon;
  onFinal(5, lat, lon);
  const approach::Procedure& p = flown.flyer.procedure;
  float pathFt = p.thresholdCrossFt + 5 * approach::feetPerNm * tanf(p.pathAngle * .0174533f);
  placeSim(lat, lon, pathFt, p.finalCourse - north.variation);
  flight.vertical = -500 * flight.foot / 60;
  show();
  assert(flown.guide.onFinal && fabsf(flown.guide.pathAltitudeFt - pathFt) < 60);
  assert(director.vertical == FlightDirector::Glidepath && director.selectedAltitude == 3000);
  save("approach-final");
  act(OpenApproach, 0);
  assert(page == Approaches && approachPage.view == ApproachDetail && approachPage.selected == ils);
  paint();
  save("approach-flying-brief");
  tap(closeX + closeW / 2, headH / 2);  // Close
  assert(page == Instrument);

  // The "500" is measured from the flown approach's own runway within 5 NM of its threshold, before any
  // runway in the store, even a nearer one; beyond 5 NM the store's nearest takes over.
  {
    auto at = [&](float nm) {
      onFinal(nm, lat, lon);
      placeSim(lat, lon, p.thresholdCrossFt + nm * approach::feetPerNm * tanf(p.pathAngle * .0174533f),
               p.finalCourse - north.variation);
      show();
    };
    terrain::Runway r = {};
    auto storeRunwayNear = [&]() {  // One store runway a mile north of where the aircraft is, at 900 ft.
      r.latitude[0] = r.latitude[1] = float(shown.latitude) + 1 / 60.f;
      r.longitude[0] = r.longitude[1] = float(shown.longitude);
      r.elevationFt[0] = r.elevationFt[1] = 900, r.surface = 1;
      terrain::runways = &r;
      terrain::runwayCount = 1;
    };
    at(4);
    assert(isfinite(p.fieldFt) && landingFieldFt(shown) == p.fieldFt);
    storeRunwayNear();
    assert(landingFieldFt(shown) == p.fieldFt);
    terrain::runways = nullptr, terrain::runwayCount = 0;
    at(5.5f);
    assert(isnan(landingFieldFt(shown)));  // Beyond 5 NM, and no store: the ground's.
    storeRunwayNear();
    assert(landingFieldFt(shown) == 900);
    terrain::runways = nullptr, terrain::runwayCount = 0;
  }

  // Proves ALR-058.
  // Low on the final, inside the 150 ft the PATH card used to turn amber at: 120 ft low at 1.7 NM, going
  // down a little steeper than the path. GLIDEPATH after 2 s, with how far below under it; the PATH card
  // turns amber with it.
  {
    float pathAt = p.thresholdCrossFt + 1.7f * approach::feetPerNm * tanf(p.pathAngle * .0174533f);
    onFinal(1.7f, lat, lon);
    placeSim(lat, lon, pathAt - 120, p.finalCourse - north.variation);
    flight.vertical = -650 * flight.foot / 60;
    for (int i = 0; i < 25; i++) {
      hostMillis += 100;
      show();
    }
    assert(approachBelowPath() && alerts.text && !strcmp(alerts.text, "GLIDEPATH"));
    const char* why = alertDetail();
    assert(why && strstr(why, "below the path"));
    hostMillis += 600;
    show();
    save("approach-glidepath");
  }

  // Proves ALR-095.
  // A hundred feet above the minimums, on the path: "Approaching minimums", said once.
  float nearFt = p.thresholdCrossFt + .7f * approach::feetPerNm * tanf(p.pathAngle * .0174533f);
  onFinal(.7f, lat, lon);
  placeSim(lat, lon, nearFt, p.finalCourse - north.variation);
  show();
  assert(flown.call && !strcmp(flown.call, "APPROACHING MINIMUMS") && !flown.guide.belowMinimums);
  assert(approachCallout(millis()) && !strcmp(approachCallout(millis()), "APPROACHING MINIMUMS"));
  save("approach-approaching-minimums");
  show();
  assert(!strcmp(flown.call, "APPROACHING MINIMUMS"));  // not called again on the next frame
  // Proves ALR-096.
  // GLIDEPATH's two seconds over, the callout is the alert up. Its line: the height above the minimums, to
  // 10 ft, and the minimums as the plate writes them.
  hostMillis += 1000;
  show();
  assert(alerts.text && !strcmp(alerts.text, "APPROACHING MINIMUMS") && alerts.level == PanelAlerts::Advisory);
  assert(lroundf(shown.altFt) == 843 && alertDetail() && !strcmp(alertDetail(), "70 ft above DA 770"));

  // At the decision altitude, half a mile out: called once.
  onFinal(.4f, lat, lon);
  placeSim(lat, lon, 760, p.finalCourse - north.variation);
  show();
  assert(flown.guide.belowMinimums && flown.minimumsAt && !flown.guide.missed);
  assert(!strcmp(flown.call, "MINIMUMS"));
  save("approach-minimums");
  // Proves ALR-098.
  // Its line is the minimums alone, as the plate writes them.
  assert(alerts.text && !strcmp(alerts.text, "MINIMUMS") && alerts.level == PanelAlerts::Advisory);
  assert(alertDetail() && !strcmp(alertDetail(), "DA 770"));

  // Proves ALR-099.
  // Go around: the missed approach's altitude, climbing at the climb speed.
  act(OpenApproach, 0);
  paint();
  press(ApproachGoAround);
  assert(page == Instrument);
  show();
  assert(flown.guide.missed && director.vertical != FlightDirector::Glidepath && director.selectedAltitude == 3000);
  assert(!strcmp(flown.call, "MISSED APPROACH"));
  save("approach-missed-call");
  // Proves ALR-100.
  // Its line is the altitude to climb to.
  assert(alerts.text && !strcmp(alerts.text, "MISSED APPROACH") && alerts.level == PanelAlerts::Advisory);
  assert(alertDetail() && !strcmp(alertDetail(), "Climb to 3,000"));
  hostMillis += 6000;
  show();
  assert(!approachCallout(millis()));  // the callout banner lasts only as long as it is said
  show();
  save("approach-missed");
  // Its coded steps done (a Canadian one, say, whose next fix is not placed): the plate's words take the strip.
  // Set by hand for the picture; ApproachChecks flies one there.
  flown.flyer.ended = true;
  show();
  assert(flown.guide.ended);
  save("approach-missed-ended");
  flown.flyer.ended = false;

  // Stopped, on the second press.
  act(OpenApproach, 0);
  paint();
  press(ApproachStop);
  assert(flown.flyer.active && approachPage.confirmStop);
  paint();
  save("approach-stop-confirm");
  press(ApproachStop);
  assert(!flown.flyer.active && !leg.active && approachPage.view == ApproachDetail);
  paint();
  tap(closeX + closeW / 2, headH / 2);
  // A direct-to chosen meanwhile ends an approach as well.
  browse(approachPage.near[0].index);
  assert(flyApproach(unsigned(ils), 0) && flown.flyer.active);
  show();
  flyDirect(airportWaypoint(airportIndex("KBFI")), -1);
  show();
  assert(!flown.flyer.active && leg.active && !strcmp(leg.to.ident, "KBFI"));
  // The menu opens over the map too: Close goes back to the map.
  act(OpenMap, 0);
  assert(page == MapPage);
  act(OpenApproach, 0);
  assert(page == Approaches && approachPage.back == MapPage);
  paint();
  act(CloseApproach, 0);
  assert(page == MapPage);
  act(CloseMap, 0);
  assert(page == Instrument);
  // The menu key's words: plain, then lit and naming the approach while one is flown.
  assert(!approachMenuLit() && !strcmp(approachMenuName(), "Approaches"));
  browse(approachPage.near[0].index);
  assert(flyApproach(unsigned(ils), 0) && approachMenuLit());
  assert(!strcmp(approachMenuName(), "Flying ILS Z 16R") && strstr(approachMenuWords(), "KPAE"));
  stopApproach();
  // Seattle: four runways and a busy airport's frequencies; Boeing Field's approaches, one not an ILS or RNAV.
  for (const char* ident : {"KSEA", "KBFI"}) {
    int index = -1;
    for (unsigned i = 0; i < approachpack::pack.header.airportCount; i++)
      if (!strcmp(approachpack::pack.airports[i].ident, ident)) index = int(i);
    assert(index >= 0 && browse(index));
    act(OpenApproach, 0);
    int k = 0;
    for (unsigned j = 0; j < browsed.block->approaches; j++) {
      using namespace approachpack;
      const Approach& p = browsed.approaches[j];
      if (!strcmp(ident, "KBFI") ? (p.type != Ils && p.type != Rnav && p.type != Gps && p.type != RnavRnp) : p.type == Ils) {
        k = int(j);
        break;
      }
    }
    openApproachDetail(k);
    paint();
    save(fmt("approach-%s-brief", ident));
    act(ApproachDetailTab, !strcmp(ident, "KSEA") ? AirportTab : LegsTab);
    paint();
    save(fmt("approach-%s-%s", ident, !strcmp(ident, "KSEA") ? "airport" : "legs"));
    act(ApproachDetailTab, ProfileTab);
    paint();
    save(fmt("approach-%s-profile", ident));
    act(ApproachBack, 0);
    paint();
    save(fmt("approach-%s-list", ident));
    act(CloseApproach, 0);
  }
  resetNavigation();
  page = Instrument;
  simLatitude = keptLatitude;
  simLongitude = keptLongitude;
  flight.ground = keptBase;
  director = FlightDirector{};  // The go-around left it in FLC.
}
// With a full pack (TH_FULL_PACK: a folder holding approach/approaches.bin, such as .build/assets/plates/card),
// Toronto's approaches, read off the NAV CANADA plates, which the public test file cannot carry: some coded and
// flown (CYYZ ILS 06L, CYKF RNAV 14; CYYZ ILS 24R from its final approach fix, the fix before it not placed), some
// withheld and saying what is missing (CYYZ ILS 23, CYTZ LOC 26). Each approach
// named is drawn on every tab. Local only: nothing is asserted that the test file decides.
void fullPackScenes() {
  const char* root = getenv("TH_FULL_PACK");
  browsed.release();  // It belongs to the pack about to be let go of.
  if (!root || !approachpack::open(root)) {
    std::string here = __FILE__, data = here.substr(0, here.find_last_of("/\\")) + "/data";
    assert(approachpack::open(data.c_str()));
    return;
  }
  double keptLatitude = simLatitude, keptLongitude = simLongitude;
  float keptBase = flight.ground;
  simulatorFlight();
  leg = ActiveLeg{};
  placeSim(43.60, -79.95, 3000, 90);  // 15 NM west of Pearson.
  show();
  act(OpenApproach, 0);
  paint();
  save("full-nearest");
  static const char* const shots[] = {"brief", "legs", "profile", "minimums", "missed", "airport"};
  struct Want {
    const char* airport;
    const char* approach;
  };
  for (Want w : {Want{"CYYZ", "ILS RWY 23"}, Want{"CYYZ", "ILS RWY 06L"}, Want{"CYYZ", "ILS RWY 24R"}, Want{"CYTZ", "LOC RWY 26"},
                 Want{"CYKF", "RNAV (GNSS) RWY 14"}}) {
    int index = -1;
    for (unsigned i = 0; i < approachpack::pack.header.airportCount; i++)
      if (!strcmp(approachpack::pack.airports[i].ident, w.airport)) index = int(i);
    if (index < 0 || !browse(index)) continue;
    approachPage.view = AirportApproaches;
    paint();
    save(fmt("full-%s-list", w.airport));
    int k = -1;
    for (unsigned j = 0; j < browsed.block->approaches; j++) {
      char name[48];
      approachName(name, sizeof(name), browsed, browsed.approaches[j]);
      if (!strcmp(name, w.approach)) k = int(j);
    }
    if (k < 0) continue;
    openApproachDetail(k);
    for (int t = 0; t < approachDetailTabs; t++) {
      act(ApproachDetailTab, t);
      paint();
      char shot[64];
      snprintf(shot, sizeof(shot), "full-%s-%s-%s", w.airport, w.approach, shots[t]);
      for (char* c = shot; *c; c++)
        if (*c == ' ' || *c == '(' || *c == ')') *c = '_';
      save(shot);
    }
  }
  act(CloseApproach, 0);
  resetNavigation();
  page = Instrument;
  simLatitude = keptLatitude;
  simLongitude = keptLongitude;
  flight.ground = keptBase;
  browsed.release();
  std::string here = __FILE__, data = here.substr(0, here.find_last_of("/\\")) + "/data";
  assert(approachpack::open(data.c_str()));
}
// Already two miles down the final: the default join is vectors to final, and the fix flown to lies ahead.
// Run last: it moves the simulated aircraft, and the ground grid's spacing remembers where it has been.
void approachJoinChecks() {
  simulatorFlight();
  leg = ActiveLeg{};
  placeSim(48.10, -122.29, 3000, 160);
  show();
  act(OpenApproach, 0);
  assert(approachPage.nearCount && browse(approachPage.near[0].index));
  int ils = -1;
  for (unsigned k = 0; k < browsed.block->approaches; k++) {
    char name[48];
    approachName(name, sizeof(name), browsed, browsed.approaches[k]);
    if (!strcmp(name, "ILS Z RWY 16R")) ils = int(k);
  }
  assert(ils >= 0 && flyApproach(unsigned(ils), 0));
  double latitude, longitude;
  onFinal(2, latitude, longitude);
  float course = flown.flyer.procedure.finalCourse;
  stopApproach();
  placeSim(latitude, longitude, 1300, course);
  show();
  const approachpack::Approach& ap = browsed.approaches[ils];
  int join = defaultJoin(browsed, ap);
  assert(!strcmp(joinName(browsed, ap, join), "Vectors to final"));
  assert(flyApproach(unsigned(ils), join) && flown.flyer.step > flown.flyer.procedure.finalFix);
  show();
  assert(flown.guide.onFinal && flown.guide.toGoNm > 0 && flown.guide.toGoNm < 2.5f);
  stopApproach();
  placeSim(48.10, -121.90, 3000, 270);  // Twenty miles east, heading west: a transition or the first fix, as before.
  show();
  assert(strcmp(joinName(browsed, ap, defaultJoin(browsed, ap)), "Vectors to final"));

  // The ground ahead on the final, the director going down the path. The desktop has no terrain store, so
  // the caution and the ways out are set as the look-ahead would set them. The escape is a go-around: the
  // missed approach begins with the climb, and when the climb is over the bars are on the missed approach
  // at its altitude, not back down the path they left.
  // Placed there first and the approach chosen from there: vectors chosen far away lead to a join point
  // outside the final fix.
  auto downTheFinal = [&]() {
    stopApproach();
    assert(flyApproach(unsigned(ils), join));
    const approach::Procedure& p = flown.flyer.procedure;
    onFinal(5, latitude, longitude);
    float pathFt = p.thresholdCrossFt + 5 * approach::feetPerNm * tanf(p.pathAngle * .0174533f);
    float heading = p.finalCourse - north.variation;
    stopApproach();
    placeSim(latitude, longitude, pathFt, heading);
    assert(flyApproach(unsigned(ils), join));
    flight.vertical = -500 * flight.foot / 60;
    show();
    assert(director.on && director.vertical == FlightDirector::Glidepath && !flown.flyer.missed && positionKeeper.flying);
  };
  auto frames = [&](int count) {
    for (int i = 0; i < count; i++) {
      hostMillis += 50;
      frameAt(millis());
    }
    drawPage();  // The picture saved is of the last frame, not of the one before them.
  };
  downTheFinal();
  lastAhead = terrain::Ahead{};
  lastAhead.climbClearM = 150;
  alerts.terrain = PanelAlerts::Closing;
  alerts.groundAhead = alerts.fromAhead = true;  // From the path ahead, as the look-ahead would raise it.
  show();
  assert(director.escaping() && director.escape == FlightDirector::EscapeClimb);
  assert(flown.flyer.active && flown.flyer.missed);
  frames(20);
  assert(director.escaping() && flown.guide.missed);
  save("approach-terrain-escape");
  frames(120);  // Six seconds with nothing ahead.
  assert(!director.escaping() && flown.flyer.active && flown.guide.missed);
  assert(director.lateral == FlightDirector::Nav && director.vertical != FlightDirector::Glidepath);
  assert(director.selectedAltitude == 3000);  // The missed approach's.
  frames(40);
  assert(director.vertical != FlightDirector::Glidepath && director.selectedAltitude == 3000);

  // The same with no climb that clears and room to the right: the half turn. Flown round, it ends the
  // approach: the reversed heading is held, and nothing leads back along the final.
  downTheFinal();
  float inbound = flight.heading;
  lastAhead = terrain::Ahead{};
  lastAhead.climbClearM = 5, lastAhead.leftClearM = 2, lastAhead.rightClearM = 180;
  alerts.terrain = PanelAlerts::Closing;
  alerts.groundAhead = alerts.fromAhead = true;  // From the path ahead, as the look-ahead would raise it.
  show();
  assert(director.escaping() && director.escape == FlightDirector::EscapeTurn && director.escapeSide == 1);
  assert(flown.flyer.active && flown.flyer.missed);
  float back = director.escapeHeading;
  frames(20);
  save("approach-terrain-turn");
  // Round, and higher. Put there, not turned: a step in one frame would be the heading's own frame moving
  // (FlightDirector::headingWas).
  director.headingWas = NAN;
  placeSim(latitude, longitude, 2600, fmodf(inbound + 180, 360));
  assert(director.escaping() && fabsf(remainderf(shown.heading - back, 360)) < 3);
  frames(120);
  assert(!director.escaping() && !flown.flyer.active && !leg.active);
  assert(director.lateral == FlightDirector::Heading && fabsf(remainderf(director.selectedHeading - back, 360)) < 1.5f);
  assert(director.selectedAltitude >= 2600);
  frames(20);
  assert(director.lateral == FlightDirector::Heading && !flown.flyer.active);
  resetNavigation();
  page = Instrument;
}
// A clean tap on the outside view, where nothing else is. It does nothing: there is no director switch.
constexpr int horizonTapX = 250, horizonTapY = 120;
void tapHorizon(int line = __builtin_LINE()) {
  paint();
  assert(targetAt(horizonTapX, horizonTapY) < 0);
  bool was = director.on;
  DirectorEditor open = editor.open;
  tap(horizonTapX, horizonTapY);
  if (director.on != was) fprintf(stderr, "line %d: a tap on the view switched the director\n", line);
  assert(director.on == was && (open != NoEditor || editor.open == NoEditor));
}
// Where a finger lands on a target's head: the speed column's, the heading strip's left end, the altitude
// column's.
constexpr int headTapY = 21;
inline int headTapX(DirectorEditor e) {
  return e == SpeedEditor ? speedSheet.x + speedSheet.w / 2 : e == AltitudeEditor ? altitudeSheet.x + altitudeSheet.w / 2 : stripLeft + headW / 2;
}
// The centre of a pick on the open sheet: the sheet's own key for it.
bool pickAt(DirectorEditor e, PickKind kind, int& x, int& y) {
  Pick picks[pickCapacity];
  int n = directorPicks(e, picks);
  for (int i = 0; i < n; i++)
    if (picks[i].kind == kind) {
      drawPage();
      int t = targetFor(DirectorPick, i);
      if (t < 0) return false;
      x = targets[t].x + targets[t].w / 2;
      y = targets[t].y + targets[t].h / 2;
      return true;
    }
  return false;
}
// A tap on the target's head opens its sheet. It sets nothing.
void openSheet(DirectorEditor e) {
  paint();
  bool lateral = director.lateralSet(), vertical = director.verticalSet(), speed = director.speedSet();
  tap(headTapX(e), headTapY);
  assert(editor.open == e);
  assert(director.lateralSet() == lateral && director.verticalSet() == vertical && director.speedSet() == speed);
  runFrames(6);  // Slid out.
}
// The speed tape's references beyond G: R and Y for a take-off and the climb, REF on an approach,
// nothing extra in the cruise.
void speedReferenceScenes() {
  simulatorFlight();
  show();
  uint32_t t = millis() + 100000;
  speedRefs = SpeedRefs{};
  nearest.known = false;
  Shown look = shown;
  look.ias = look.vs = true;
  look.heightSource = HeightSource::Laser;
  auto fly = [&](float kt, double ft, float fpm, int steps) {
    look.iasKt = kt;
    look.heightFt = ft;
    look.vsFpm = fpm;
    for (int i = 0; i < steps; i++) stepSpeedRefs(look, t += 50);
  };
  auto picture = [&](const char* name) {
    prepareFrame(millis());
    float r = speedRefs.rotate, c = speedRefs.climb, a = speedRefs.approach;
    shown.ias = shown.vs = true;
    shown.iasKt = shown.iasShownKt = look.iasKt;
    shown.vsFpm = look.vsFpm;
    shown.heightFt = look.heightFt;
    speedRefs.rotate = r;
    speedRefs.climb = c;
    speedRefs.approach = a;
    drawPage();
    save(name);
  };
  // Rolling: R and Y.
  fly(48, 3, 0, 20);
  assert(speedRefs.rotate > .99f && speedRefs.climb > .99f && speedRefs.approach == 0);
  picture("speed-takeoff");
  // Climbing out at 400 ft: Y, and R gone.
  fly(74, 400, 700, 30);
  assert(speedRefs.rotate == 0 && speedRefs.climb > .99f);
  // A gust's worth of level flight does not take Y away.
  fly(74, 450, 0, 20);
  assert(speedRefs.climb > .99f);
  // Cruising: only G.
  fly(112, 4000, 0, 200);
  assert(speedRefs.rotate == 0 && speedRefs.climb == 0 && speedRefs.approach == 0);
  // Descending inside 8 NM of a field below 2,000 ft: REF.
  nearest.known = true;
  nearest.nm = 3;
  fly(95, 800, -500, 30);
  assert(speedRefs.approach > .99f && speedRefs.climb == 0 && speedRefs.rotate == 0);
  picture("speed-approach");
  // The flare and the roll-out: REF holds, and the take-off marks stay away.
  fly(68, 8, -60, 60);
  assert(speedRefs.approach > .99f && speedRefs.rotate == 0 && speedRefs.climb == 0);
  // Far from any field, a descent is not an approach.
  speedRefs = SpeedRefs{};
  nearest.nm = 30;
  fly(110, 1500, -700, 40);
  assert(speedRefs.approach == 0);
  nearest.known = false;
}
void directorScenes() {
  simulatorFlight();
  flight.bank = 0;
  flight.turn = 0;
  flight.vertical = 0;
  show();
  float heading = shown.heading;
  // Nothing set: three heads of dashes, no box, the data line in its place.
  assert(!director.on && !director.lateralSet() && !director.verticalSet() && !director.speedSet());
  {
    bool gliding;
    assert(!*speedHead().value && !*headingHead().value && !*altitudeHead(gliding).value && !gliding);
    assert(!strcmp(speedHead().label, "SPD") && !strcmp(headingHead().label, "HDG") && !strcmp(altitudeHead(gliding).label, "ALT"));
  }
  save("flight-director-unset");
  // A tap on the outside view does nothing: there is no switch.
  tapHorizon();
  assert(!director.on);
  save("flight-view-tap");

  // The heading's sheet, from its head. Unset, it starts from the present heading and sets nothing until
  // touched. Plus ten times is ten degrees right; held, it runs by fives.
  openSheet(HeadingEditor);
  save("flight-director-heading-sheet-unset");
  for (int i = 0; i < 10; i++) {
    paint();
    press(DirectorStep, 1);
  }
  assert(director.lateral == FlightDirector::Heading && !director.verticalSet());
  assert(fabsf(remainderf(director.selectedHeading - roundf(heading), 360) - 10) < 1);
  paint();
  Spot plus = spot(DirectorStep, 1);
  touchDown(plus.x, plus.y, millis());
  for (int i = 0; i < 40; i++) {
    hostMillis += 50;
    touchHeld(millis());
    paint();
  }
  touchUp();
  assert(int(director.selectedHeading) % 5 == 0 && remainderf(director.selectedHeading - heading, 360) > 25);
  assert(editor.open == HeadingEditor);
  save("flight-director-heading-sheet");
  // Left alone for five seconds it closes. The bars meanwhile ask for a right turn, building at
  // the roll rate and stopping at the bank limit.
  runFrames(110);
  assert(editor.open == NoEditor && editor.slide == 0);
  assert(director.on && director.valid && director.bankTarget > 12 && director.bankTarget <= 25);
  assert(guidance.heading.active && !guidance.heading.locked && guidance.heading.big);
  // The box is to the right of the marker, out; the path ahead turns right, and is on the screen: with only the
  // heading set, the curtain (tunnelShapeScenes has the shapes in full).
  assert(boxCue.dx > boxOut && !boxCue.lock.on);
  assert(tunnel.on && tunnelShape() == ShapeCurtain && tunnelNow->count > 10 && tunnelPicture->segs > 20);
  {
    const TunnelPath& path = *tunnelNow;
    float turned = remainderf(path.p[path.count - 1].track - path.p[0].track, 360);
    assert(turned > 20);
  }
  assert(headingHead().valueTint.tone == phonewire::Tone::Reaching && guidance.heading.lit < .5f);
  save("flight-director-turn");

  // Dragging the strip moves the bug under the finger, ten degrees for 72 pixels.
  paint();
  float before = director.selectedHeading;
  touchDown(400, 30, millis());
  touchMove(472, 30);
  touchUp();
  float moved = remainderf(director.selectedHeading - before, 360);
  assert(moved >= 8.5f && moved <= 12 && editor.open == NoEditor);
  // A tap on it opens the heading's sheet and sets nothing; a second tap shuts it.
  paint();
  float bugX = isfinite(navNow.view) ? CX + fmaxf(-stripReach, fminf(stripReach, navNow.view)) * HPD : 400;
  int x = bugX > 400 ? 300 : 500;
  before = director.selectedHeading;
  tap(x, 30);
  assert(editor.open == HeadingEditor && director.selectedHeading == before);
  runFrames(2);
  tap(x, 30);
  assert(editor.open == NoEditor && director.selectedHeading == before);
  // A tap on the waypoint's bug flies direct to it: a course from here to it, fixed, followed by the
  // bars. Without a position it can only set the heading that flies there.
  {
    ActiveLeg planned = leg;
    bool placed = shown.place && shown.placeSource != PositionSource::None;
    auto wentDirect = [&]() {
      if (!placed) return fabsf(remainderf(director.selectedHeading - headingToWaypoint(), 360)) < .6f;
      return director.lateral == FlightDirector::Nav && leg.direct && !strcmp(leg.to.ident, planned.to.ident) &&
             fabs(leg.fromLatitude - shown.placeLatitude) < 1e-6 && fabs(leg.fromLongitude - shown.placeLongitude) < 1e-6;
    };
    if (navNow.valid && isfinite(navNow.view) && fabsf(navNow.view) <= stripReach) {
      paint();
      tap(int(lroundf(bugX)), 30);
      assert(wentDirect() && editor.flash == HeadingEditor);
      runFrames(2);
      assert(!placed || fabsf(navNow.crossTrackNm) < .02f);
      leg = planned;
      changeHeading(before);
    }
    if (navNow.valid) {
      act(GoToWaypoint, 0);  // The beacon and the sheet's pick do the same.
      assert(wentDirect());
    }
    leg = planned;
    changeHeading(before);
    runFrames(1);
  }

  // Altitude, unset: +500 on its sheet is 500 ft over the present altitude, climbed to at the selected rate.
  assert(!director.verticalSet());
  openSheet(AltitudeEditor);
  int level = int(roundf(shown.altFt / 100) * 100), px, py;
  assert(pickAt(AltitudeEditor, PickUp500, px, py));
  tap(px, py);
  assert(director.verticalSet() && director.selectedAltitude == level + 500 && editor.open == NoEditor &&
         editor.flash == AltitudeEditor);
  runFrames(40);
  // The selected rate, plus at most 300 fpm toward the tunnel's height if the climb lags it.
  assert(director.vertical == FlightDirector::VerticalSpeed && director.capturing &&
         fabsf(director.rateTarget - 500) <= FlightDirector::holdHeightMost);
  assert(director.pitchTarget > shown.pitch + 1 && !alerts.text);
  // The rate: 700 fpm. The sheet stays open for it.
  openSheet(AltitudeEditor);
  {
    int choice = 0;
    for (int i = 1; i < rateChoices; i++)
      if (directorRates[i - 1] == 700) choice = i;
    assert(choice);
    press(DirectorRateSet, choice);
  }
  assert(director.selectedRate == 700 && !director.levelChange && editor.open == AltitudeEditor);
  runFrames(2);
  assert(fabsf(director.rateTarget - 700) <= FlightDirector::holdHeightMost);
  // The climb as the pilot knows it: the mode, VS or FLC, then the mode's one setting, the rate in FPM.
  {
    auto seen = textsDrawn();
    assert(wasDrawn(seen, "CLIMB / DESCENT") && wasDrawn(seen, "VS") && wasDrawn(seen, "FLC") && wasDrawn(seen, "700") &&
           wasDrawn(seen, "FPM") && !wasDrawn(seen, "Holds"));
  }
  // − and + step through the rates, and stop at their ends.
  assert(rateChoice(700, -1) && directorRates[rateChoice(700, -1) - 1] == 500 && directorRates[rateChoice(700, 1) - 1] == 1000);
  assert(!rateChoice(300, -1) && !rateChoice(1500, 1) && directorRates[rateChoice(650) - 1] == 700);
  save("flight-director-altitude-sheet");
  // FLC with no speed selected: the bars hold the profile's cruise climb speed, a magenta bug on the speed tape.
  press(DirectorRateSet, 0);
  runFrames(2);
  assert(director.levelChange && director.vertical == FlightDirector::LevelChange &&
         director.speedTarget == aircraft.climbKt && director.rateTarget == 0);
  // FLC's row says the speed it holds, the cruise climb with the altitude above; the rate's keys are gone.
  {
    auto seen = textsDrawn();
    assert(editor.open == AltitudeEditor && wasDrawn(seen, "Holds") && wasDrawn(seen, fmt("%.0f", aircraft.climbKt)) &&
           !wasDrawn(seen, "FPM"));
  }
  save("flight-director-flc-sheet");
  runFrames(110);
  assert(editor.open == NoEditor);
  save("flight-director-flc");
  // The speed's sheet, the altitude's twin. Unset, it starts from the present airspeed.
  assert(!director.speedSet());
  openSheet(SpeedEditor);
  // The present speed with the gold mark, then all five of the profile's, fastest first as the tape runs.
  {
    Pick picks[pickCapacity];
    int n = directorPicks(SpeedEditor, picks);
    assert(n == 6 && picks[0].kind == PickSpeedHere && picks[0].now);
    bool seen[PickSpeedBestRate + 1] = {};
    for (int i = 1; i < n; i++) {
      assert(!picks[i].now && atoi(picks[i].figure) <= atoi(picks[i - 1 > 0 ? i - 1 : 1].figure));
      seen[picks[i].kind] = true;
    }
    assert(seen[PickSpeedDescent] && seen[PickSpeedClimb] && seen[PickSpeedGlide] && seen[PickSpeedBestRate] && seen[PickSpeedApproach]);
    assert(pickAt(SpeedEditor, PickSpeedBestRate, px, py));  // Every one has its row.
  }
  save("flight-director-speed-sheet");
  // A pick from the profile: FLC now holds the speed selected, and the magenta mark gives way to the bug.
  assert(pickAt(SpeedEditor, PickSpeedGlide, px, py));
  tap(px, py);
  assert(director.speedSet() && director.selectedSpeed == aircraft.glideKt && editor.open == NoEditor && editor.flash == SpeedEditor);
  runFrames(4);
  assert(director.speedTarget == aircraft.glideKt);
  assert(!strcmp(speedHead().value, fmt("%.0f", aircraft.glideKt)));
  save("flight-director-speed");
  // Its minus: a knot from what is set.
  openSheet(SpeedEditor);
  press(DirectorStep, 0);
  assert(director.selectedSpeed == aircraft.glideKt - 1);
  assert(pickAt(SpeedEditor, PickSpeedClimb, px, py));
  tap(px, py);
  assert(director.selectedSpeed == aircraft.climbKt && editor.open == NoEditor);
  // A drag on the speed tape moves the bug: 30 pixels up is ten knots.
  paint();
  touchDown(speedSheet.x + speedSheet.w / 2, CY, millis());
  touchMove(speedSheet.x + speedSheet.w / 2, CY - 30);
  touchUp();
  assert(fabsf(director.selectedSpeed - aircraft.climbKt - 10) < 1 && editor.open == NoEditor);
  changeSpeed(aircraft.climbKt);
  // A drag on the altitude tape: 30 pixels up is 100 ft. A tap on it opens the altitude's sheet.
  paint();
  int altitude = director.selectedAltitude;
  touchDown(altitudeSheet.x + altitudeSheet.w / 2, CY, millis());
  touchMove(altitudeSheet.x + altitudeSheet.w / 2, CY - 30);
  touchUp();
  assert(director.selectedAltitude == altitude + 100 && editor.open == NoEditor);
  paint();
  tap(altitudeSheet.x + altitudeSheet.w / 2, CY - 60);
  assert(editor.open == AltitudeEditor && director.selectedAltitude == altitude + 100);
  tap(horizonTapX, horizonTapY);  // A touch elsewhere shuts it, and does nothing else.
  assert(editor.open == NoEditor && director.selectedAltitude == altitude + 100);

  // NAV follows the active leg, from the heading sheet. Its head says NAV, with the leg's course, in magenta.
  openSheet(HeadingEditor);
  assert(pickAt(HeadingEditor, PickFollowLeg, px, py));
  tap(px, py);
  assert(director.lateral == FlightDirector::Nav && editor.open == NoEditor);
  runFrames(4);
  assert(!strcmp(headingHead().label, "NAV") && headingHead().labelTint.tone == phonewire::Tone::Magenta);
  assert(tunnel.on && tunnelPicture->segs > 20);
  {
    // The tunnel's straight run ahead is the leg itself: its end is on the course line, along it.
    const TunnelPoint& end = tunnelNow->p[tunnelNow->count - 1];
    float course = navNow.desiredTrack, t = course * 0.0174532925f;
    float cross = navNow.crossTrackNm + ((end.e - tunnel.camE) * cosf(t) - (end.n - tunnel.camN) * sinf(t)) / nmM;
    assert(fabsf(cross) < .01f && fabsf(remainderf(end.track - course, 360)) < .5f);
  }
  save("flight-director-nav");
  // Clear on a leg: the director stops steering it, and the leg stays.
  openSheet(HeadingEditor);
  press(DirectorClear);
  assert(!director.lateralSet() && leg.active && editor.open == NoEditor);
  // ...and back to a heading: Hold takes the present one.
  openSheet(HeadingEditor);
  assert(pickAt(HeadingEditor, PickHold, px, py));
  tap(px, py);
  assert(director.lateral == FlightDirector::Heading && fabsf(remainderf(director.selectedHeading - shown.heading, 360)) < .6f);
  director.selectNav(directorInputs());
  // Ending the route takes the leg away: the director falls back to wings level and says so in the head's label.
  ActiveLeg planned = leg;
  leg = ActiveLeg{};
  runFrames(6);
  assert(director.lateral == FlightDirector::Roll && director.lateralFlashing(millis()));
  assert(headingHead().labelTint.tone == phonewire::Tone::Flashing);
  save("flight-director-reverted");
  runFrames(130);  // Past the flashing: amber for as long as it lasts.
  assert(headingHead().labelTint.tone == phonewire::Tone::Amber);
  leg = planned;
  // Held: every target where the aircraft is, all three heads green.
  openSheet(HeadingEditor);
  assert(pickAt(HeadingEditor, PickHold, px, py));
  tap(px, py);
  openSheet(AltitudeEditor);
  assert(pickAt(AltitudeEditor, PickLevel, px, py));
  tap(px, py);
  openSheet(SpeedEditor);
  assert(pickAt(SpeedEditor, PickSpeedHere, px, py));
  tap(px, py);
  runFrames(60);
  show();
  assert(guidance.heading.locked && guidance.altitude.locked && guidance.speed.locked);
  assert(guidance.heading.lit > .9f && guidance.altitude.lit > .9f && guidance.speed.lit > .9f);
  save("flight-director-held");
  // Clear on each sheet unsets its target; with none, no box, and the data line has its place back.
  for (DirectorEditor e : {HeadingEditor, AltitudeEditor, SpeedEditor}) {
    openSheet(e);
    press(DirectorClear);
    assert(editor.open == NoEditor);
  }
  assert(!director.on && !director.speedSet());
  paint();
  save("flight-director-off");
  // A hand steadied on the glass opens nothing: it rests longer than a tap, or slides.
  paint();
  touchDown(headTapX(HeadingEditor), headTapY, millis());
  hostMillis += tapMs + 50;
  touchUp();
  assert(editor.open == NoEditor && !director.on);
  // Nor does a brush: one report of the touch controller, 10 ms (a car's vibration, a cable; the road
  // test).
  touchDown(headTapX(HeadingEditor), headTapY, millis());
  hostMillis += 10;
  touchUp();
  assert(editor.open == NoEditor && !director.on);
  // Just beside the speed tape is the tape's, within a finger's reach: its sheet opens, and sets nothing.
  paint();
  tap(110, horizonTapY);
  assert(editor.open == SpeedEditor && !director.speedSet());
  tap(horizonTapX, horizonTapY);
  assert(!director.on && editor.open == NoEditor);

  // On the cabin sensors, cruising: magnetic courses and a held altitude.
  liveCruise();
  show();
  assert(north.magnetic && isfinite(navNow.drift));
  openSheet(HeadingEditor);
  assert(pickAt(HeadingEditor, PickHold, px, py));
  tap(px, py);
  openSheet(AltitudeEditor);
  assert(pickAt(AltitudeEditor, PickLevel, px, py));
  tap(px, py);
  assert(director.on && director.selectedAltitude == 4500);
  show();
  save("live-cruise-director");
  // Proves ALR-143.
  // Two hundred and fifty feet low on an altitude that had been reached: one caution.
  altitudeTape.value -= 250;
  show();
  assert(alerts.text && !strcmp(alerts.text, "ALTITUDE") && alerts.level == PanelAlerts::Caution);
  // Proves part of ALR-081.
  // Low, so the way back is up.
  assert(alerts.cue == PanelAlerts::CueUp && alerts.offAltitude);
  save("live-altitude-alert");
  altitudeTape.value += 500;
  show();
  assert(alerts.text && !strcmp(alerts.text, "ALTITUDE") && alerts.cue == PanelAlerts::CueDown);
  save("live-altitude-alert-high");
  altitudeTape.value -= 250;
  // A newly selected altitude is not a deviation.
  openSheet(AltitudeEditor);
  assert(pickAt(AltitudeEditor, PickUp1000, px, py));
  tap(px, py);
  show();
  assert(director.selectedAltitude == 5500 && !alerts.text);
  director.disengage();
}
// Flying what was set (HeldCue, GuidanceCue.h): a target held edges its own value box in green; won, the box
// settles in with a ring; all three won together bloom once across the three boxes and heads, then stay
// linked, their labels green too. Lost, it all goes back.
void heldScenes() {
  simulatorFlight();
  flight.commandBank = flight.bank = 0;
  flight.turn = 0;
  flight.vertical = 0;
  editor.open = NoEditor;
  editor.slide = 0;
  editor.flash = NoEditor;
  targetsHeld.reset();
  show();
  int px, py;
  float iasKt = flight.ias;
  // Flown as a pilot would: turned onto the bars' heading, rolling out as it comes; the altitude and the
  // speed held. The scenes hand the display the aircraft's state, so the turn is put there frame by frame.
  auto hold = [&](int frames, bool steer) {
    for (int i = 0; i < frames; i++) {
      float rate = steer ? fmaxf(-3, fminf(3, guidance.heading.error * .9f)) : 0;
      if (fabsf(rate) < .3f) rate = 0;
      flight.heading = fmodf(flight.heading + rate * .05f + 360, 360);
      flight.turn = rate;
      flight.bank = rate * 5;
      flight.ias = iasKt;
      runFrames(1);
    }
  };
  // The altitude, where the aircraft is: green at once, and nothing earned for it.
  openSheet(AltitudeEditor);
  assert(pickAt(AltitudeEditor, PickLevel, px, py));
  tap(px, py);
  hold(30, false);
  assert(guidance.altitude.locked && targetsHeld.lit[HeldCue::Altitude] > .99f);
  assert(!targetsHeld.settledAt[HeldCue::Altitude] && targetsHeld.moments == 0);
  // A heading eight degrees right: ice, still to fly.
  openSheet(HeadingEditor);
  for (int i = 0; i < 8; i++) press(DirectorStep, 1);
  tap(horizonTapX, horizonTapY);
  hold(8, false);
  assert(guidance.heading.active && targetsHeld.lit[HeldCue::Heading] == 0);
  save("flight-held-one");
  // The speed, where it is: two held.
  openSheet(SpeedEditor);
  assert(pickAt(SpeedEditor, PickSpeedHere, px, py));
  tap(px, py);
  hold(10, false);
  assert(targetsHeld.lit[HeldCue::Speed] > .99f && targetsHeld.linked == 0 && targetsHeld.moments == 0);
  save("flight-held-two");
  // The turn flown: the heading won, the third. The moment, a fifth of a second on.
  for (int i = 0; i < 600 && !targetsHeld.moments; i++) hold(1, true);
  assert(targetsHeld.moments == 1 && guidance.heading.locked && targetsHeld.settledAt[HeldCue::Heading]);
  hold(4, true);
  assert(targetsHeld.bloom(frameNow) > .6f);
  save("flight-held-all-moment");
  // Then calm: the three linked.
  hold(60, true);
  assert(targetsHeld.linked > .99f && targetsHeld.bloom(frameNow) == 0 && targetsHeld.settling(HeldCue::Heading, frameNow) == 0);
  save("flight-held-all");
  // Ten knots fast: the speed lost, and the link with it.
  iasKt += 10;
  hold(30, true);
  assert(!guidance.speed.locked && targetsHeld.lit[HeldCue::Speed] == 0 && targetsHeld.linked == 0);
  save("flight-held-lost");
  // Won back a moment later: the speed's box settles in again, but the three are not a moment again so soon.
  iasKt -= 10;
  for (int i = 0; i < 100 && !guidance.speed.locked; i++) hold(1, true);
  hold(1, true);
  assert(guidance.speed.locked && targetsHeld.settling(HeldCue::Speed, frameNow) > .5f && targetsHeld.moments == 1);
  hold(40, true);
  assert(targetsHeld.linked > .99f);
  for (DirectorEditor e : {HeadingEditor, AltitudeEditor, SpeedEditor}) {
    openSheet(e);
    press(DirectorClear);
  }
  runFrames(10);
  assert(!director.on && targetsHeld.linked == 0);
}
// The time to a selected target (TimeToGo, GuidanceCue.h): climbing or descending to the altitude, the vertical
// speed's pill opens on its outer side for it; turning to the heading, it stands beyond the rate. Never moving
// away, never once there, never as the bars ease on.
void timeToGoScenes() {
  simulatorFlight();
  flight.commandBank = flight.bank = 0;
  flight.turn = 0;
  flight.vertical = 0;
  editor.open = NoEditor;
  editor.slide = 0;
  editor.flash = NoEditor;
  targetsHeld.reset();
  altitudeToGo.reset();
  headingToGo.reset();
  show();
  // The aircraft flown as the scene says, frame by frame: the display is handed its state.
  auto fly = [](float fpm, float turn, int frames) {
    flight.vertical = fpm * flight.foot / 60;
    flight.turn = turn;
    flight.bank = flight.commandBank = turn * 5;
    for (int i = 0; i < frames; i++) {
      flight.altitude += flight.vertical * .05f;
      flight.heading = fmodf(flight.heading + turn * .05f + 360, 360);
      runFrames(1);
    }
  };
  // The time as written, and whether a drawing of the page writes it. Kept: clockText's buffer is reused.
  auto written = [](const TimeToGo& t) { return std::string(clockText(float(t.shown))); };
  auto drawn = [](const std::string& text) {
    for (const std::string& t : textsDrawn())
      if (t == text) return true;
    return false;
  };
  float level = roundf(shown.altFt / 100) * 100;
  // Climbing to 1,500 ft above at 500 fpm: three minutes, in five-second steps, and nothing on the heading.
  director.setAltitude(int(level) + 1500);
  director.selectAltitude(directorInputs(), false);
  fly(500, 0, 60);
  assert(director.vertical == FlightDirector::VerticalSpeed || director.vertical == FlightDirector::LevelChange);
  assert(altitudeToGo.on && altitudeToGo.presence > .99f && headingToGo.presence == 0);
  {
    float left = (director.selectedAltitude - shown.altFt) / 500 * 60;
    assert(altitudeToGo.shown % 5 == 0 && fabsf(altitudeToGo.shown - left) < 4);
    assert(drawn(written(altitudeToGo)));
  }
  save("flight-time-climb");
  // It runs down with the clock, and does not jitter with a rate that wobbles: over ten seconds at 480 to
  // 520 fpm it only ever goes down, in its steps.
  {
    int was = altitudeToGo.shown, changes = 0;
    for (int i = 0; i < 200; i++) {
      fly(500 + 20 * sinf(i * .7f), 0, 1);
      assert(altitudeToGo.on && altitudeToGo.shown <= was);
      changes += altitudeToGo.shown != was;
      was = altitudeToGo.shown;
    }
    assert(changes >= 1 && changes <= 3);
  }
  // Moving away from it: descending with the altitude above, none.
  fly(-500, 0, 20);
  assert(!altitudeToGo.on && altitudeToGo.presence == 0);
  assert(!drawn(written(altitudeToGo)));
  // Turning to a heading 90 degrees left, at standard rate, while descending to a floor 800 ft down: both.
  float heading = roundf(shown.heading);
  director.setAltitude(int(roundf(shown.altFt / 100) * 100) - 800);
  director.selectAltitude(directorInputs(), false);
  director.selectedHeading = normalHeading(heading - 90);
  director.selectHeading(directorInputs(), false);
  fly(-500, -3, 60);
  assert(director.lateral == FlightDirector::Heading && turnCue.written);
  assert(altitudeToGo.on && headingToGo.on && headingToGo.presence > .99f);
  {
    float off = fabsf(remainderf(director.selectedHeading - shown.heading, 360));
    assert(fabsf(headingToGo.shown - off / fabsf(turnCue.rate)) < 2);
    assert(drawn(written(headingToGo)) && drawn(written(altitudeToGo)));
  }
  save("flight-time-descent-turn");
  // As the bars roll out onto the heading, the time goes: what is left over the rate would stand still.
  {
    bool went = false;
    for (int i = 0; i < 600 && !went; i++) {
      float off = remainderf(director.selectedHeading - shown.heading, 360);
      fly(-500, fmaxf(-3, fminf(3, off * .2f)), 1);
      went = !headingToGo.on;
      if (went) assert(fabsf(off) <= FlightDirector::bankLimit(directorInputs().tasKt) + .5f);
    }
    assert(went);
  }
  // Turning away from it, none.
  director.selectedHeading = normalHeading(roundf(shown.heading) + 60);
  fly(-500, -3, 60);
  assert(turnCue.written && !headingToGo.on && headingToGo.presence == 0);
  save("flight-time-away");
  // Captured and held, at the altitude and on the heading: none.
  director.selectedHeading = normalHeading(roundf(shown.heading));
  director.setAltitude(int(roundf(shown.altFt / 100) * 100));
  director.selectAltitude(directorInputs(), false);
  flight.altitude = director.selectedAltitude * flight.foot;
  fly(0, 0, 80);
  assert(director.vertical == FlightDirector::Altitude && guidance.altitude.locked);
  assert(altitudeToGo.presence == 0 && headingToGo.presence == 0);
  save("flight-time-held");
  director.disengage();
  runFrames(2);
}
// The heads at their widest real values; the seconds held over the nose in still air and in a crosswind
// either way, clear of the box, the marker, the horizon, the wings and the banner; the data line, chosen.
void displayScenes() {
  // A value never touches its label: at the widest each head can hold, a size down and then without its
  // comma, with headGap to spare.
  for (const char* name : {"SPD", "HDG", "NAV", "ALT", "PATH"})
    for (const char* value : {"180", "359" DEG "T", "28,800", MINUS "1,000", "13,500", "GLIDE"}) {
      int room = altitudeSheet.w - 2 * headInset - textWidth(b12, name, 1.3f);
      HeadFit fit = headFit(room, value);
      assert(textWidth(*fit.font, fit.value) + headGap <= room);
    }
  // 13,500 ft selected: ALT and its value apart, a size down.
  simulatorFlight();
  flight.commandBank = flight.bank = 0;
  flight.turn = 0;
  flight.vertical = 0;
  show();
  director.engage(directorInputs());
  assert(director.selectAltitude(directorInputs(), true));
  changeAltitude(13500);
  runFrames(40);
  assert(wasDrawn(textsDrawn(), "13,500"));
  save("flight-head-13500");
  director.disengage();
  runFrames(10);

  // The count: altitude and heading held for over three seconds, in still air, then a crosswind from the left
  // and from the right that puts the marker and the box off to one side.
  struct Wind {
    const char* name;
    float from, kt;
  };
  for (const Wind& w : {Wind{"flight-held-count-still", 0, 0}, Wind{"flight-held-count-drift-left", 203, 23},
                        Wind{"flight-held-count-drift-right", 23, 23}}) {
    simulatorFlight();
    flight.commandBank = flight.bank = 0;
    flight.turn = 0;
    flight.vertical = 0;
    flight.heading = 113;
    if (w.kt > 0) flight.setWind(w.from, w.kt);
    show();
    int px, py;
    openSheet(AltitudeEditor);
    assert(pickAt(AltitudeEditor, PickLevel, px, py));
    tap(px, py);
    openSheet(HeadingEditor);
    assert(pickAt(HeadingEditor, PickHold, px, py));
    tap(px, py);
    for (int i = 0; i < 140; i++) {
      flight.heading = 113;
      flight.turn = flight.bank = 0;
      runFrames(1);
    }
    assert(boxCue.lock.on && boxCue.held >= 3 && heldCountShown() && heldCount.room == 1);
    // Clear of the box and the marker, whichever side they are on.
    float h = boxCue.half();
    assert(fabsf(boxCue.x() - CX) > h + heldCountHalfW || boxCue.y() - h > heldCountY + heldCountHalfH);
    assert(boxCue.anchorY - 17 > heldCountY + heldCountHalfH);
    if (w.kt > 0) assert(fabsf(boxCue.anchorX - CX) > 15);  // Off to one side: the drift is drawn.
    save(w.name);
    if (w.kt > 0) continue;
    // Nose down past the horizon's reach: the horizon would cross it, so it fades, and it comes back.
    flight.pitch = -6;
    runFrames(6);
    assert(heldCount.room == 0 && !heldCountShown());
    save("flight-held-count-horizon");
    flight.pitch = 2;
    runFrames(6);
    assert(heldCount.room == 1);
    // The data line, chosen in Settings: on the shelf's row, and the path above it.
    showTelemetry = true;
    runFrames(2);
    save("flight-data-line");
    showTelemetry = false;
  }
  director.disengage();
  runFrames(10);
  flight.setWind(0, 0);
}
// Beyond a lost leg: air data lost. No words but the heads'. A terrain escape is in escapeAlertScenes.
void escapeAndLostScenes() {
  simulatorFlight();
  flight.bank = 0;
  flight.turn = 0;
  flight.vertical = 0;
  editor.open = NoEditor;  // The last scene's sheet, still sliding away.
  editor.slide = 0;
  editor.flash = NoEditor;
  show();
  // An escape with nothing set: escapeAlertScenes, with the alert that says why.
  // The air data lost under an altitude set: holding pitch, and the altitude's label flashing.
  openSheet(AltitudeEditor);
  int px, py;
  assert(pickAt(AltitudeEditor, PickLevel, px, py));
  tap(px, py);
  runFrames(4);
  {
    FdInputs in = directorInputs();
    in.altitudeFt = in.vsFpm = NAN;
    director.update(in, .05f, millis());
  }
  bool gliding;
  assert(director.vertical == FlightDirector::Pitch && altitudeHead(gliding).labelTint.tone == phonewire::Tone::Flashing);
  paint();
  save("flight-director-lost");
  director.disengage();
}
// The ground ahead and the director's escape from it, as the pilot sees them: the box turns to the escape's
// colour and leads away from what was selected, and from the escape's first frame to its last the alert that
// began it is on screen saying why, its line the way out. The look-ahead clear before the escape ends, the
// caution is carried, silent, with the same words; it goes in the frame the escape ends. The desktop has no
// terrain store: the caution and the ways out are set each frame as the look-ahead would set them.
void escapeAlertScenes() {
  // Proves ALR-189, ALR-191.
  int frames = 0;
  // `live`: the look-ahead's caution stands this frame. Each frame, the box in the escape's colour has the
  // ground caution with it, carried only while the escape is flown; under a caution it is amber, never red.
  auto fly = [&](const terrain::Ahead& ahead, bool live, int n) {
    for (int i = 0; i < n; i++) {
      lastAhead = ahead;
      if (live) {
        alerts.terrain = alerts.candidate = PanelAlerts::Closing, alerts.candidateAt = millis();
        alerts.groundAhead = alerts.fromAhead = true;  // From the path ahead, as the look-ahead would raise it.
      }
      hostMillis += 50;
      paint();
      frames++;
      bool ground = alerts.text && (!strcmp(alerts.text, "TERRAIN") || !strcmp(alerts.text, "OBSTACLE"));
      if (director.escaping() && !ground) {
        printf("FAIL escape: the box escapes with %s on screen\n", alerts.text ? alerts.text : "nothing");
        failures++;
      }
      if (alerts.carried != (director.escaping() && alerts.terrain < PanelAlerts::Closing)) {
        printf("FAIL escape: TERRAIN carried %d with the escape %d and the caution %d\n", alerts.carried,
               director.escaping(), int(alerts.terrain));
        failures++;
      }
      if (boxCue.urgent > 0) {
        printf("FAIL escape: the box turned red under %s\n", alerts.text ? alerts.text : "nothing");
        failures++;
      }
    }
  };
  auto line = [](const char* start) {
    const char* d = alertDetail();
    return d && !strncmp(d, start, strlen(start));
  };
  auto settle = [] {
    simulatorFlight();
    resetNavigation();
    director.disengage();
    flight.commandBank = flight.bank = 0;
    flight.turn = 0;
    flight.vertical = 0;
    editor.open = NoEditor;
    editor.slide = 0;
    editor.flash = NoEditor;
    show();
    assert(positionKeeper.flying && !director.on && !alerts.text);
  };

  // The climb, with nothing set: the ground ahead in the minute, the manual's climb clearing it, level flight
  // 330 ft over it where en route asks 700. The box comes, amber, and TERRAIN says to climb, and to where.
  settle();
  terrain::Ahead ahead{};
  ahead.known = true;
  ahead.climbClearM = 150, ahead.leftClearM = 60, ahead.rightClearM = 60;
  ahead.levelClearM = 100, ahead.cautionFt = 700;
  // Proves ALR-194.
  // Begun with Approaches open: the escape brings the flight display back, as a warning does. Its box is
  // amber a quarter of a second on, above the marker.
  page = Approaches;
  fly(ahead, true, 1);
  assert(director.escaping() && director.escape == FlightDirector::EscapeClimb && !director.lateralSet() &&
         !director.verticalSet());
  assert(alerts.text && !strcmp(alerts.text, "TERRAIN") && !alerts.carried);
  assert(page == Instrument);
  fly(ahead, true, 14);
  assert(boxCue.escape == 1 && boxCue.urgent == 0 && boxCue.dy < 0);
  {
    // The chevrons' rule (BoxCue::arrow): none in no escape, none with the box held or near, all three with
    // it far, the farthest first to go as it nears, and their way the box's whatever the manoeuvre.
    BoxCue c;
    c.alertStep(true, false, 1);
    c.dx = 78, c.dy = -62;  // As far as the box goes: 30 degrees of bank and 12 of pitch still to make.
    bool far = c.arrow(0) > 0 && c.arrow(1) > 0 && c.arrow(2) > 0;
    c.dx = 0, c.dy = -60;
    bool nearer = c.arrow(0) > 0 && c.arrow(2) == 0;
    c.dy = -25;
    bool close = c.arrow(0) == 0;
    c.dy = -60, c.lock.on = true;
    bool held = c.arrow(0) == 0;
    c.lock.on = false;
    c.alertStep(false, false, 1);
    bool over = c.arrow(0) == 0 && c.escape == 0;
    c.alertStep(true, true, .125f);
    bool blending = fabsf(c.escape - .5f) < .01f && fabsf(c.urgent - .5f) < .01f;
    if (!far || !nearer || !close || !held || !over || !blending) {
      printf("FAIL escape: chevrons far %d nearer %d close %d held %d over %d, colour blending %d\n", far, nearer, close,
             held, over, blending);
      failures++;
    }
  }
  long to = lroundf(ceilf((shown.altFt + 800 - 100 / .3048f) / 100) * 100);
  if (!line(fmt("Climb to %s " DOT " full power", thousands(to)))) {
    printf("FAIL escape: TERRAIN's line reads \"%s\", not the climb to %ld\n", alertDetail() ? alertDetail() : "-", to);
    failures++;
  }
  save("terrain-escape-climb");
  // The ground ahead clear, the climb not yet where level flight keeps the clearance: TERRAIN carried, the
  // same words, said no more.
  fly(ahead, false, 40);
  assert(director.escaping() && alerts.carried && !strcmp(alerts.text, "TERRAIN") && line("Climb to "));
  save("terrain-escape-carried");
  // Level flight now keeps it: 5 s on, the escape ends, and its alert in the same frame.
  ahead.levelClearM = 300;
  while (director.escaping() && frames < 2000) fly(ahead, false, 1);
  assert(!director.escaping() && !alerts.text && !director.on);
  fly(ahead, false, 4);
  save("terrain-escape-climb-over");

  // The half turn, a heading set: the climb does not clear, the right has room. Amber under the caution: red is
  // the warning's. TERRAIN's line is the turn's side, the bank and the power; round, the climb's.
  settle();
  director.selectHeading(directorInputs(), true);
  director.settle();
  float inbound = flight.heading;
  ahead = terrain::Ahead{};
  ahead.known = true;
  ahead.climbClearM = 5, ahead.leftClearM = 2, ahead.rightClearM = 180;
  ahead.cautionFt = 700;
  fly(ahead, true, 20);
  assert(director.escaping() && director.escape == FlightDirector::EscapeTurn && director.escapeSide == 1);
  assert(!strcmp(alerts.text, "TERRAIN") && line("Turn right " DOT " 30" DEG " bank " DOT " full power"));
  // The heading selected is not flown: its head is ice, not green, though the aircraft is still on it. The
  // box is to the right, the way of the turn.
  assert(guidance.heading.lit == 0 && boxCue.dx > 0);
  save("terrain-escape-turn");
  // Clear ahead before the turn is round: still TERRAIN, carried, and the turn on.
  fly(ahead, false, 40);
  assert(director.escaping() && alerts.carried && line("Turn right"));
  float back = director.escapeHeading;
  // Round: put there, not turned (a step in one frame would be the heading's own frame moving).
  director.headingWas = NAN;
  flight.heading = fmodf(inbound + 180, 360);
  fly(ahead, false, 4);
  assert(director.escaping() && fabsf(remainderf(shown.heading - back, 360)) < 10 && line("Climb " DOT " full power"));
  save("terrain-escape-turn-round");
  while (director.escaping() && frames < 4000) fly(ahead, false, 1);
  assert(!director.escaping() && !alerts.text && director.lateral == FlightDirector::Heading &&
         fabsf(remainderf(director.selectedHeading - back, 360)) < 1.5f);
  fly(ahead, false, 6);  // The green ring, and the heading's head aglow.
  save("terrain-escape-turn-over");

  // The terrain alerts inhibited under an escape: nothing could carry its alert, and box and banner go together.
  settle();
  ahead = terrain::Ahead{};
  ahead.known = true;
  ahead.climbClearM = 150, ahead.cautionFt = 700;
  fly(ahead, true, 10);
  fly(ahead, false, 30);
  assert(director.escaping() && alerts.carried);
  terrainInhibit = true;
  fly(ahead, false, 1);
  assert(!director.escaping() && !alerts.text);
  fly(ahead, false, 2);
  terrainInhibit = false;
  lastAhead = terrain::Ahead{};
  director.disengage();
}
// The load factor's pill: only when it says something, under the speed trend's place; against the profile's
// limit loads (+3.8 and -1.52 g), amber from 80 % of either and a red plate at the limit. A 60 degree turn's
// 2 g is ordinary.
void loadScenes() {
  simulatorFlight();
  flight.bank = 0;
  flight.turn = 0;
  struct Case {
    float g, bank;
    LoadRange range;
    const char* name;
  };
  const Case cases[] = {{1.2f, 0, LoadNormal, nullptr},
                        {1.4f, 0, LoadNormal, "flight-load-14"},
                        {2.f, 60, LoadNormal, "flight-load-steep-turn"},
                        {3.1f, 0, LoadCaution, "flight-load-31"},
                        {3.9f, 0, LoadCritical, "flight-load-39"},
                        {.3f, 0, LoadNormal, "flight-load-03"},
                        {-1.3f, 0, LoadCaution, "flight-load-minus-13"},
                        {-1.6f, 0, LoadCritical, "flight-load-minus-16"}};
  for (const Case& c : cases) {
    flight.load = c.g;
    flight.bank = flight.commandBank = c.bank;
    show();
    show();
    assert(shown.loadPill == (c.g >= 1.3f || c.g <= .5f) && loadRange == c.range);
    if (c.name) save(c.name);
  }
  flight.bank = flight.commandBank = 0;
  // Out of a range only 0.1 g inside where it came in.
  flight.load = 3.1f;
  show();
  flight.load = 2.98f;
  show();
  assert(loadRange == LoadCaution);
  flight.load = 2.9f;
  show();
  assert(loadRange == LoadNormal);
  flight.load = 3.9f;
  show();
  flight.load = 3.75f;
  show();
  assert(loadRange == LoadCritical);
  flight.load = 3.65f;
  show();
  assert(loadRange == LoadCaution);
  // Hysteresis: once up it stays to 1.25 G, and goes below.
  flight.load = 1.4f;
  show();
  flight.load = 1.27f;
  show();
  assert(shown.loadPill);
  flight.load = 1.22f;
  show();
  assert(!shown.loadPill);
  flight.load = 1.02f;
  show();
}
// The bar's nearest aerodromes on their four columns, the whole bar, whatever is in them: three, four and five
// letters, a wide ident, a tenth of a mile to three figures, one to four of them, and GLIDE over those in reach.
// Each ident and each figure stays inside its column, clear of its lines. The GPS is not the bar's (17 December
// 2026: it had a block at the bar's right): its chip opens the receiver's detail (gpsTapScenes).
void nearestBarScenes() {
  liveCruise();
  resetNavigation();
  page = Instrument;
  show();
  assert(nearListCount == 4);
  // Each column is its aerodrome's key: direct-to opens with that one chosen, on the page of the list that
  // holds it, and Fly direct flies there.
  for (int i = 0; i < nearListCount; i++) {
    page = Instrument;
    show();
    Waypoint want = nearList[i].airport;
    tap(navLeft + i * nearColumn + nearColumn / 2, barY);
    assert(page == Direct && directTab == NearestList && hasChosen && sameWaypoint(chosen, want));
    show();
    bool listed = false;
    for (unsigned r = 0; r < rowsPerPage() && directPage * rowsPerPage() + r < directRows(); r++)
      listed |= sameWaypoint(directRow(directPage * rowsPerPage() + r), want);
    assert(listed);
  }
  press(DirectActivate);
  assert(leg.active && sameWaypoint(leg.to, nearList[nearListCount - 1].airport));
  resetNavigation();
  page = Instrument;
  show();
  // The last column is the fourth aerodrome's to the bar's right end.
  page = Instrument;
  show();
  tap(navLeft + navWidth - 2, barY);
  assert(page == Direct);
  page = Instrument;
  show();
  struct Fake {
    const char* ident;
    float nm;
  };
  auto set = [](std::initializer_list<Fake> list) {
    int i = 0;
    for (const Fake& f : list) {
      snprintf(nearList[i].airport.ident, sizeof(nearList[i].airport.ident), "%s", f.ident);
      nearList[i].nm = f.nm;
      i++;
    }
    nearest = nearList[0];
    nearestAt = hostMillis ? hostMillis : 1;
    show();
    // Every word of a column inside it, navPad off its lines.
    for (int c = 0; c < nearColumns; c++) {
      int left = navLeft + c * nearColumn;
      for (int y = barLabelBase + 2; y < H; y++)
        for (int x = left - 5; x <= left + 5; x++) {
          if (x == left || x < navLeft + 1 || x >= navLeft + navWidth) continue;
          uint16_t p = frame[y * W + x];
          int r = p >> 11, g = (p >> 5) & 63, b = p & 31;
          if (r > 12 || g > 24 || b > 14) {
            printf("FAIL nearest bar: lettering at %d,%d, %d px from column %d's line\n", x, y, abs(x - left), c);
            failures++;
            return;
          }
        }
    }
  };
  set({{"S50", .1f}, {"1WA6", 7.7f}, {"KS50", 12}, {"MHWW", 99}});
  save("bar-nearest-idents");
  set({{"CYTZ", 9.9f}, {"KMWMW", 45}, {"W3W", 99.4f}, {"CYKZ", 123}});
  save("bar-nearest-wide");
  nearListCount = 1;
  set({{"CYTZ", 2.4f}});
  save("bar-nearest-one");
  // High over the city: every one in reach.
  gps.altitudeFt = 9540;
  altitudeTape.value = 9500 - baroOffsetFt;
  resetNavigation();
  for (int i = 0; i < 40; i++) {
    hostMillis += 250;
    keepLive();
    show();
  }
  assert(nearListCount >= 3);
  nearListCount = 3;
  set({{"CYTZ", 3.1f}, {"CYYZ", 11}, {"CNC3", 22}});
  save("bar-nearest-glide");
  nearestAt = 0;
}
// Proves SNS-041.
// The GPS chip at the foot of the outside view, beside the height, in every state it has (17 December 2026: the
// bar's GPS block, which a leg flown took away). A good fix is the satellite in ink and the count, with SBAS
// while it is applied; everything else is said, in amber but a search on the ground with satellites in view.
void gpsTapScenes() {
  simulatorFlight();
  resetNavigation();
  show();
  assert(targetFor(OpenGpsDetail) >= 0);
  {
    GpsChip g = gpsChip(shown);
    assert(g.tint.tone == phonewire::Tone::Ink && !*g.words && g.count && g.sbas == gps.corrected);
    save("flight-gps-chip");
    // Flying a leg, the chip stays.
    leg.active = true;
    show();
    assert(targetFor(OpenGpsDetail) >= 0);
    leg.active = false;
    show();
    const CabinGps keptGps = gps;
    gps.fixType = 2;
    g = gpsChip(shown);
    assert(g.tint.tone == phonewire::Tone::Amber && !strcmp(g.words, "2D") && g.count);
    gps.fixType = 3;
    gps.jamming = 2, gps.securityAt = hostMillis ? hostMillis : 1;
    g = gpsChip(shown);
    assert(!positionKeeper.flying || (g.tint.tone == phonewire::Tone::Amber && !strcmp(g.words, "JAMMING")));
    gps = keptGps;
    shown.placeSource = PositionSource::DeadReckoning, shown.placeUncertaintyNm = .42f;
    g = gpsChip(shown);
    assert(g.tint.tone == phonewire::Tone::Amber && !strcmp(g.words, "DR " PLUSMINUS "0.4 NM") && !g.count);
    // No position in the air: said in amber, with the satellites the receiver has.
    shown.placeSource = PositionSource::None;
    g = gpsChip(shown);
    assert(!positionKeeper.flying || (g.tint.tone == phonewire::Tone::Amber && !strcmp(g.words, "NO POSITION") && g.count));
    show();
  }
  // A tap on the chip opens the receiver's detail; the bar opens direct-to.
  tap(gpsChipLeft(shown) + 10, gpsChipMid);
  assert(page == Settings && tab == SystemsTab && systemRow == gpsRow);
  page = Instrument;
  systemRow = 0;
  show();
  tap(navLeft + 30, barY);
  assert(page != Settings);
  page = Instrument;
  show();
  press(OpenGpsDetail);
  assert(page == Settings && tab == SystemsTab && systemRow == gpsRow);
  show();
  save("flight-gps-detail");
  page = Instrument;
  systemRow = 0;
}
// The alert list and its log (17 December 2026: the faults' chips stood at the top right with the simulator's).
// Nothing up, a faint key at the top left opens the log. The log keeps what was on the banner and in the list,
// each with when it came and went, newest first, a page at a time; its keys page it and shut it, and a touch off
// it shuts it and does nothing else.
// The clock in the bar (drawClock): its sheet the timer's key, which starts it, stops it and two quick taps clear;
// the take-off's time and how long ago; the arrival at the end of the plan, the same as the nav panel's for a
// single leg; N/A with nothing flown.
void clockScenes() {
  simulatorFlight();
  resetNavigation();
  page = Instrument;
  show();
  const TakeoffWatch keptWatch = takeoffWatch;
  const FlightPlan keptPlan = plan;
  stopWatch = StopWatch{};
  takeoffWatch = TakeoffWatch{};
  drawPage();
  std::vector<std::string> seen = textsDrawn();
  assert(wasDrawn(seen, "TIMER") && wasDrawn(seen, "UTC") && wasDrawn(seen, "T/O") && wasDrawn(seen, "N/A"));
  assert(wasDrawn(seen, "0:00") && wasDrawn(seen, DASH " " DASH) && targetFor(TimerTap) >= 0);
  // The simulator flying with no take-off seen is given one, two minutes ago or more.
  show();
  assert(takeoffWatch.known() && takeoffWatch.flying && takeoffWatch.elapsedMs(millis()) >= 120000);
  assert(!wasDrawn(textsDrawn(), DASH " " DASH));
  // In the bar beside the Menu key, its rows inside its sheet and its columns apart, the widest figures included.
  const int left = clockSheet.x + clockPad, right = clockSheet.x + clockSheet.w - clockPad;
  assert(clockSheet.x == menuSheet.x + menuSheet.w + 8 && navSheet.x == clockSheet.x + clockSheet.w + 8);
  assert(clockFirstBase - 11 >= clockSheet.y + 3 && clockFirstBase + 3 * clockRowPitch <= clockSheet.y + clockSheet.h - 5);
  assert(left + textWidth(b12, "TIMER", 1.3f) + 8 <= clockTimesRight() - textWidth(k14, "00:00Z"));
  assert(left + textWidth(b12, "UTC", 1.3f) + 8 <= right - textWidth(k14, "00:00:00"));
  assert(left + textWidth(b12, "TIMER", 1.3f) + 8 <= right - textWidth(k14, "0:00:00"));
  press(TimerTap);
  assert(stopWatch.running);
  hostMillis += 83000;
  show();
  save("flight-clock-timer");
  press(TimerTap);
  assert(!stopWatch.running && stopWatch.ms(millis()) == 83000 && wasDrawn(textsDrawn(), "1:23"));
  hostMillis += 1000;
  press(TimerTap);
  hostMillis += 150;
  press(TimerTap);
  assert(!stopWatch.running && stopWatch.ms(millis()) == 0);
  // In flight, 42 minutes and 10 seconds after the take-off, and flying a plan of three: the arrival is at its end.
  takeoffWatch.flying = true;
  takeoffWatch.takeoffAt = millis() - 2530000;
  plan = FlightPlan{};
  for (const char* ident : {"CYTZ", "CYYZ", "CYOO"}) plan.add(airportWaypoint(airportIndex(ident)));
  flyPlan();
  show();
  assert(leg.active && leg.planIndex == 0 && isfinite(navNow.eteMin));
  int32_t utc = utcClock.at(frameNow);
  float toEnd = navNow.eteMin + (plan.legNm(1) + plan.legNm(2)) / shown.courseKt * 60;
  char span[12];
  formatDuration(span, sizeof(span), toEnd);
  seen = textsDrawn();
  assert(wasDrawn(seen, "42:10") && wasDrawn(seen, clockHm(utc - 2530)) && wasDrawn(seen, span));
  assert(wasDrawn(seen, clockHm(utc + int32_t(lroundf(toEnd * 60)))));
  save("flight-clock");
  // A single leg: the clock's arrival is the bar's.
  plan = FlightPlan{};
  flyDirect(airportWaypoint(airportIndex("CYYZ")), -1);
  show();
  seen = textsDrawn();
  const char* arrival = clockHm(utc + int32_t(lroundf(navNow.eteMin * 60)));
  assert(wasDrawn(seen, arrival) && wasDrawn(seen, (std::string("ETA ") + arrival).c_str()));
  takeoffWatch = keptWatch;
  plan = keptPlan;
  resetNavigation();
  show();
}
void alertLogScenes() {
  simulatorFlight();
  resetNavigation();
  page = Instrument;
  show();
  assert(!flightChips(shown).position && targetFor(OpenAlertLog) >= 0);
  const AlertLog keptLog = alertLog;
  alertLog = AlertLog{};
  FlightChips none{}, lost{};
  lost.position = "DR";
  uint32_t t0 = hostMillis;
  alertLog.step(shown, t0, "GPS LOST", tint::Amber, lost);
  alertLog.step(shown, t0 + 8000, nullptr, tint::Ice, lost);
  alertLog.step(shown, t0 + 9000, "BANK ANGLE", tint::Amber, lost);
  alertLog.step(shown, t0 + 9500, "BANK ANGLE", tint::Amber, lost);  // Still up: no second entry.
  alertLog.step(shown, t0 + 12000, nullptr, tint::Ice, none);
  assert(alertLog.count == 3);
  const AlertEvent &bank = alertLog.newest(0), &dr = alertLog.newest(1), &gpsLost = alertLog.newest(2);
  assert(!strcmp(bank.text, "BANK ANGLE") && bank.banner && !bank.open && bank.offAt - bank.onAt == 3000);
  assert(!strcmp(dr.text, "DR") && !dr.banner && !dr.open && dr.offAt - dr.onAt == 12000);
  assert(!strcmp(gpsLost.text, "GPS LOST") && gpsLost.offAt - gpsLost.onAt == 8000);
  assert(!strcmp(durationText(754000), "12:34") && !strcmp(durationText(3723000), "1:02:03"));
  // A lost fix takes the clock with it: the log carries the UTC clock on from its last reading, and has none before
  // the clock has read once.
  {
    UtcClock clock;
    Shown without = shown;
    without.clock = false;
    assert(shown.clock && clock.read(without, 1000) == -1 && !clock.known());
    int32_t read = clock.read(shown, 5000);
    assert(read >= 0 && clock.read(without, 65500) == (read + 60) % 86400 && clock.at(65500) == (read + 60) % 86400);
  }
  // A flight's worth, a page and more, on the UTC clock and ending now: the newest on the first page, the rest on
  // the next, and the pilot's inhibit, still up, reading NOW.
  alertLog.count = alertLog.head = 0;
  const uint32_t end = hostMillis;
  const int32_t endClock = utcClock.read(shown, end);
  assert(endClock >= 3600);
  auto ago = [&](int seconds, const char* banner, Tint tone, const FlightChips& c) {
    Shown then = shown;
    int32_t clock = endClock - seconds;
    then.hour = clock / 3600, then.minute = clock / 60 % 60, then.second = clock % 60;
    alertLog.step(then, end - uint32_t(seconds) * 1000, banner, tone, c);
  };
  FlightChips heading{}, inhibit{};
  heading.heading = "HDG GPS";
  inhibit.inhibit = "TERRAIN INHIBIT";
  ago(2290, "TERRAIN AVAILABLE", tint::Ice, none);
  ago(2285, nullptr, tint::Ice, none);
  ago(2010, "BANK ANGLE", tint::Amber, none);
  ago(2006, nullptr, tint::Ice, none);
  ago(1420, "GPS LOST", tint::Amber, lost);
  ago(1412, nullptr, tint::Ice, lost);
  ago(1228, nullptr, tint::Ice, none);
  ago(1100, "CHECK ALTIMETER", tint::Ice, none);
  ago(1094, nullptr, tint::Ice, none);
  ago(905, "SINK RATE", tint::Amber, none);
  ago(902, "PULL UP", tint::Red, none);
  ago(898, nullptr, tint::Ice, none);
  ago(610, nullptr, tint::Ice, heading);
  ago(130, nullptr, tint::Ice, none);
  ago(75, nullptr, tint::Ice, inhibit);
  assert(alertLog.count == alertLogRows + 1);
  const bool keptInhibit = terrainInhibit;
  terrainInhibit = true;  // Up now, so the panel's own step keeps it open.
  // With only a mode up, whose row ends the mode, the key at the list's head still opens the log.
  show();
  press(OpenAlertLog);
  assert(alertLogOpen && alertLogPage == 0);
  show();
  assert(alertLog.newest(0).open && !strcmp(alertLog.newest(0).text, "TERRAIN INHIBIT"));
  save("flight-alert-log");
  // A touch on the sheet, off its keys, leaves it open.
  tap(alertLogX + 60, alertLogY + 120);
  assert(alertLogOpen);
  assert(targetFor(AlertLogPage, 1) >= 0 && targetFor(CloseAlertLog) >= 0);
  tap(targets[targetFor(AlertLogPage, 1)].x + 10, targets[targetFor(AlertLogPage, 1)].y + 10);
  assert(alertLogOpen && alertLogPage == 1);
  show();
  save("flight-alert-log-older");
  // A touch off it shuts it, and only that: the bar under it does not open direct-to.
  tap(navLeft + 30, barY);
  assert(!alertLogOpen && page == Instrument);
  show();
  press(OpenAlertLog);
  show();
  press(CloseAlertLog);
  assert(!alertLogOpen);
  terrainInhibit = keptInhibit;
  alertLog = keptLog;
  show();
}
// The path's three shapes (FdTunnel.h), by what is set: both, the tunnel; only the way to go, the curtain,
// over the grid and over the ground; only the altitude, the level, on the way to it and on it; and the change
// from one to another as an axis is set or cleared.
void tunnelShapeScenes() {
  simulatorFlight();
  auto fly = [](float bank, float pitch, float fpm) {
    flight.bank = flight.commandBank = bank;
    flight.pitch = flight.commandPitch = pitch;
    flight.turn = bank * .17f;
    flight.vertical = fpm * flight.foot / 60;
  };
  fly(0, 2, 0);
  show();
  FdInputs in = directorInputs();
  float heading = roundf(shown.heading);
  // Every piece of the path is drawn inside the outside view: drawn without them, nothing else changes. And
  // there is something of it to see.
  auto inView = [](const char* scene) {
    static uint16_t with[W * H];
    frameAt(millis());
    drawPage();
    memcpy(with, frame, sizeof(with));
    TunnelPicture& pic = *tunnelPicture;
    int segs = pic.segs, frames = pic.frameCount;
    pic.segs = pic.frameCount = 0;
    drawPage();
    int changed = 0, outside = 0;
    int left = speedSheet.x + speedSheet.w, right = altitudeSheet.x;
    for (int i = 0; i < W * H; i++)
      if (with[i] != frame[i]) {
        changed++;
        int x = i % W, y = i / W;
        if (x < left || x >= right || y >= barTop) outside++;
      }
    pic.segs = segs;
    pic.frameCount = frames;
    drawPage();
    if (changed < 150 || outside) {
      printf("FAIL %s: the path drew %d pixels, %d of them outside the view\n", scene, changed, outside);
      failures++;
    }
  };
  // What the phone is told: the shape, and no height for the curtain's points.
  auto told = [](uint8_t shape) {
    static phonewire::Path p;
    phonelink::fillPath(p, millis());
    assert(p.shape == shape && p.count > 10);
    if (shape == ShapeCurtain)
      for (int i = 0; i < p.count; i++) assert(p.points[i].up == 0);
  };

  // Both set: the tunnel, climbing straight ahead, and then turning.
  director.selectedHeading = heading;
  director.selectHeading(in, false);
  director.setAltitude(int(shown.altFt) + 500);
  director.selectAltitude(in, false);
  runFrames(30);
  assert(tunnel.on && tunnelShape() == ShapeTunnel && tunnelNow->count > 10 && tunnelPicture->segs > 20);
  told(ShapeTunnel);
  inView("tunnel-shape-tunnel");
  save("tunnel-shape-tunnel");
  director.selectedHeading = normalHeading(heading + 60);
  runFrames(30);
  assert(tunnelShape() == ShapeTunnel &&
         remainderf(tunnelNow->p[tunnelNow->count - 1].track - tunnelNow->p[0].track, 360) > 40);
  inView("tunnel-shape-tunnel-turn");
  save("tunnel-shape-tunnel-turn");

  // The altitude cleared: the curtain, the same turn with no height. Its points stay at the height it was
  // drawn from, and its walls stand on the grid's ground. Just after, the tunnel still fades out over it.
  director.clearVertical();
  runFrames(6);
  assert(tunnelShape() == ShapeCurtain && tunnel.oldShape == ShapeTunnel && tunnel.oldFade > 0 &&
         tunnelOld->count);
  save("tunnel-shape-tunnel-to-curtain");
  runFrames(30);
  assert(!tunnelOld->count && tunnelShape() == ShapeCurtain);
  for (int i = 1; i < tunnelNow->count; i++) assert(tunnelNow->p[i].altFt == tunnelNow->p[0].altFt);
  told(ShapeCurtain);
  inView("tunnel-shape-curtain-turn");
  save("tunnel-shape-curtain-turn");
  // Following the leg: the way onto it and then the course line, walls either side.
  director.selectNav(directorInputs());
  runFrames(30);
  assert(tunnelShape() == ShapeCurtain && director.lateral == FlightDirector::Nav);
  inView("tunnel-shape-curtain-leg");
  save("tunnel-shape-curtain-leg");
  // On it and settled, the curtain steps back, and its nearest posts and feet are green.
  director.selectedHeading = heading;
  director.selectHeading(directorInputs(), false);
  runFrames(120);
  assert(tunnelShape() == ShapeCurtain && tunnel.inside && tunnel.lit > .9f && tunnel.show < .5f);
  inView("tunnel-shape-curtain-inside");
  save("tunnel-shape-curtain-inside");

  // The heading cleared and an altitude set: the level, straight ahead along the track even with the wings
  // banked, climbing at the rate to the altitude and then level at it.
  director.clearLateral();
  director.setAltitude(int(roundf(shown.altFt / 100)) * 100 + 500);
  director.selectAltitude(directorInputs(), false);
  fly(10, 4, 500);
  runFrames(30);
  assert(tunnelShape() == ShapeLevel && tunnel.levelFt == director.selectedAltitude);
  {
    const TunnelPath& P = *tunnelNow;
    for (int i = 1; i < P.count; i++) assert(fabsf(remainderf(P.p[i].track - P.p[0].track, 360)) < .5f);

    assert(P.p[0].altFt < tunnel.levelFt - 400 && P.p[P.count - 1].altFt == tunnel.levelFt);
  }
  told(ShapeLevel);
  inView("tunnel-shape-level-climb");
  save("tunnel-shape-level-climb");
  // Level on it, wings level: the lane is a line through the box, along the horizon, and green once held.
  fly(0, 2, 0);
  flight.altitude += (director.selectedAltitude - shown.altFt) * flight.foot;
  director.clearVertical();
  show();
  director.setAltitude(director.selectedAltitude);
  runFrames(80);
  assert(tunnelShape() == ShapeLevel && tunnel.inside && tunnel.lit > .9f);
  {
    Attitude att(shown.bank, shown.pitch);
    const TunnelPicture& pic = *tunnelPicture;
    assert(pic.segs > 6);
    for (int i = 0; i < pic.segs; i++)
      assert(fabsf(att.below(pic.seg[i].x0, pic.seg[i].y0)) < 3 &&
             fabsf(att.below(pic.seg[i].x1, pic.seg[i].y1)) < 3);
  }
  inView("tunnel-shape-level-on");
  save("tunnel-shape-level-on");
  // Turned well away from it for three seconds, it is drawn again along the new track.
  {
    float was = tunnelNow->p[tunnel.idx].track;
    flight.heading += 50;
    runFrames(20);
    assert(fabsf(remainderf(tunnelNow->p[tunnel.idx].track - was, 360)) < 1);
    runFrames(50);
    assert(fabsf(remainderf(tunnelNow->p[tunnel.idx].track - was, 360)) > 40 && tunnelOld->count);
    flight.heading -= 50;
  }
  // A climb to it again, and a heading set as well: the tunnel fades in over the level.
  director.setAltitude(director.selectedAltitude + 500);
  fly(0, 4, 500);
  runFrames(40);
  director.selectedHeading = normalHeading(roundf(shown.heading) - 40);
  director.selectHeading(directorInputs(), false);
  runFrames(8);
  assert(tunnelShape() == ShapeTunnel && tunnel.oldShape == ShapeLevel && tunnel.oldFade > 0);
  inView("tunnel-shape-level-to-tunnel");
  save("tunnel-shape-level-to-tunnel");
  // Both cleared with a course still active: the curtain along the course, one wall to keep to, and nothing
  // over it. No separate ribbon to learn.
  director.clearLateral();
  director.clearVertical();
  runFrames(30);
  assert(!director.on && courseOnly() && tunnelShape() == ShapeCurtain && tunnelShown());
  inView("tunnel-shape-course");
  save("tunnel-shape-course");
  // The course ended too: no path at all.
  const ActiveLeg legWas = leg;
  leg = ActiveLeg{};
  runFrames(30);
  assert(!director.on && !courseOnly() && !tunnelShown());
  leg = legWas;

  // Over the ground: rolling hills and a ridge across the way ahead, from a store made up here. The walls
  // stand on the ground the store gives under each point.
  static double hillsLatitude, hillsLongitude;  // Where the simulator is: the ground is laid out around it.
  hillsLatitude = simLatitudeNow();
  hillsLongitude = simLongitudeNow();
  auto hills = [](double latitude, double longitude) {
    double east = (longitude - hillsLongitude) * 111195 * cos(hillsLatitude * 0.0174533);
    double north = (latitude - hillsLatitude) * 111195;
    double ridge = 720 * exp(-pow((east + 2600 + .2 * north) / 600, 2));
    return float(260 + 70 * sin(east / 900) * cos(north / 1300) + 40 * sin(north / 500 + 1) + ridge);
  };
  static float (*ground)(double, double) = hills;
  terrain::fetch = [](terrain::Chunk* c) {
    double per = 3600 / (terrain::base * double(1 << c->level));
    for (int i = 0; i < terrain::chunkSide; i++)
      for (int j = 0; j < terrain::chunkSide; j++) {
        double latitude = 90 - (c->row * terrain::chunkSide + i) / per;
        double longitude = (c->col * terrain::chunkSide + j) / per - 180;
        c->heights[i * terrain::chunkSide + j] = int16_t(lroundf(ground(latitude, longitude) / 2) * 2);
      }
    terrain::settle(c, true);
  };
  flight.ground = hills(hillsLatitude, hillsLongitude);
  flight.reset(2300);
  flight.heading = 330;
  fly(0, 2, 0);
  for (int i = 0; i < 4; i++) show();
  assert(terrain::active);
  director.selectedHeading = normalHeading(roundf(shown.heading) - 35);
  director.selectHeading(directorInputs(), false);
  runFrames(40);
  assert(tunnelShape() == ShapeCurtain && terrain::active);
  {
    // Every point in reach has the ground under it.
    const TunnelPath& P = *tunnelNow;
    float here = P.p[tunnel.idx].s;
    int read = 0;
    for (int i = 0; i < P.count; i++) {
      const TunnelPoint& p = P.p[i];
      if (p.s < here || p.s > here + tunnelAheadM) continue;
      double latitude = tunnel.originLatitude + p.n / (terrain::degree * terrain::radius);
      double longitude =
          tunnel.originLongitude + p.e / (terrain::degree * terrain::radius * cos(latitude * 0.0174533));
      // The ground the terrain is drawn from (its windows), and near the store's own.
      float drawn = terrain::heightAt(latitude, longitude) / .3048f;
      assert(isfinite(p.groundFt) && fabsf(p.groundFt - drawn) < 20 &&
             fabsf(p.groundFt - hills(latitude, longitude) / .3048f) < 150);
      read++;
    }
    assert(read > 20);
  }
  inView("tunnel-shape-curtain-terrain");
  save("tunnel-shape-curtain-terrain");
  // With the data line chosen, the walls' near posts stop above it.
  showTelemetry = true;
  paint();
  save("tunnel-shape-curtain-data-line");
  showTelemetry = false;
  // Put back as it was: no store, and nothing of this one left in the cache or the windows.
  director.disengage();
  terrain::fetch = nullptr;
  for (terrain::Chunk& c : terrain::cache) c.level = -1, c.state = terrain::Empty;
  for (terrain::Chunk*& c : terrain::lastChunk) c = nullptr;
  if (terrain::ground)
    for (terrain::Window& w : terrain::ground->window) w.row = -1, w.complete = false;
  flight.ground = 0;
  runFrames(2);
}
// The AGL box's sources: GPS over the terrain above the laser's reach, GPS standing in for a
// laser that should see, and the laser back.
terrain::Mesh groundUnderFix;
void heightScenes() {
  liveCruise();
  heightKeeper = HeightKeeper{};
  // Proves SNS-029.
  groundUnderFix.ground = 300;  // 984 ft: 4,540 ft by GPS is 3,556 ft over it.
  groundUnderFix.at = millis();
  terrain::front = &groundUnderFix;
  show();
  assert(shown.gpsAlt && shown.heightSource == HeightSource::Gps && shown.heightFt == 3560 && !shown.laserExpected);
  save("live-agl-gps-high");
  // Proves part of SNS-030.
  // Lower, where the laser should see, and it does not.
  gps.altitudeFt = 1800;
  altitudeTape.value = 1760 - baroOffsetFt;
  aglState = "POD LOST";
  groundUnderFix.at = millis();
  show();
  assert(shown.heightSource == HeightSource::Gps && shown.heightFt == 820 && shown.laserExpected);
  save("live-agl-gps-low");
  // Proves SNS-032.
  // Proves part of SNS-028.
  // The laser back: it takes the box after a second of returns.
  aglState = "LIVE";
  laserHeight = {812.4, false, false, false};
  for (int i = 0; i < 6; i++) {
    hostMillis += 250;
    keepLive();
    groundUnderFix.at = millis();
    show();
  }
  assert(shown.heightSource == HeightSource::Laser && fabs(shown.heightFt - 812.4) < .01);
  save("live-agl-laser");
  // Proves part of SNS-031.
  // The mesh gone stale, as with no card: no GPS height, and the laser word back.
  laserHeight = LaserHeight{};
  aglState = "NO ECHO";
  hostMillis += 2000;
  keepLive();
  show();
  assert(shown.heightSource == HeightSource::None);
  terrain::front = nullptr;
  heightKeeper = HeightKeeper{};
  // The "500" is measured from the nearest surveyed runway end within 5 NM; with none, from the ground.
  {
    float north = float(shown.latitude), east = float(shown.longitude);
    terrain::Runway r[2] = {};
    r[0].latitude[0] = north + .03f, r[0].latitude[1] = north + .045f;  // 1.8 and 2.7 NM north.
    r[1].latitude[0] = r[1].latitude[1] = north + .1f;                   // 6 NM.
    for (auto& w : r) w.longitude[0] = w.longitude[1] = east, w.surface = 1;
    r[0].elevationFt[0] = 250, r[0].elevationFt[1] = 300, r[1].elevationFt[0] = r[1].elevationFt[1] = 900;
    terrain::runways = r;
    terrain::runwayCount = 2;
    assert(shown.position && landingFieldFt(shown) == 250);
    r[0].elevationFt[0] = -32768;  // An end without its elevation is passed over.
    assert(landingFieldFt(shown) == 300);
    r[0].latitude[0] = r[0].latitude[1] = north + .09f;  // 5.4 NM: none near.
    assert(isnan(landingFieldFt(shown)));
    terrain::runways = nullptr;
    terrain::runwayCount = 0;
  }
}
// The engine-out glide with no terrain card in: the fields are judged by height, wind and the
// turn alone, and the sheet says the terrain was not checked. The flow with terrain, the area
// on the map and the profile are in TerrainScenes.
void glideScenes() {
  glide::Panel& panel = *glide::panel;
  auto frames = [](int n) {
    for (int i = 0; i < n; i++) {
      hostMillis += 250;
      keepLive();
      show();
    }
  };
  liveCruise();
  resetNavigation();
  panel = glide::Panel();
  *glide::sweep = glide::Sweep();
  gps.latitude = 43.680;  // Over the city north of Billy Bishop, at 9,500 ft.
  gps.longitude = -79.440;
  gps.altitudeFt = 9540;
  altitudeTape.value = 9500 - baroOffsetFt;
  page = Instrument;
  frames(12);
  const glide::Result& first = *glide::result;
  assert(panel.known && first.valid && !first.terrain && !first.reach && first.fieldCount > 3);
  assert(panel.inReach && panel.best.spare.ft > 0 && !panel.best.spare.ground);
  // The nearest aerodrome's GLIDE tag is the model's figure, not the still-air sum: the turn
  // toward it and the arrival height are in it.
  assert(nearest.known && isfinite(nearest.glideFt) && fabsf(nearest.glideFt - glide::spareFor(nearest.airport)) < 1);
  assert(nearest.glideFt < glideMarginFt(shown.altFt + baroOffsetFt, nearest.airport.elevationFt, nearest.nm, aircraft.glideRatio));
  // Only the menu key opens the menu: a tap on the horizon is nothing, and a slide there is nothing. A
  // touch off the menu's keys shuts it; left, it shuts by itself.
  tap(400, 120);
  assert(!menu.open && page == Instrument && !director.on);
  touchDown(400, 120, millis());
  assert(!menu.open);
  touchMove(460, 150);
  touchUp();
  assert(!menu.open && page == Instrument && !director.on);
  tap(menuCellX, barY);
  assert(menu.open && page == Instrument);
  frames(2);
  save("menu");
  int key = targetAt(menuTileX(menuEmergency) + menuTileW / 2, menuTileY + menuTileH / 2);
  assert(key >= 0 && targets[key].action == OpenEmergency);
  tap(400, menuOutsideY);
  assert(!menu.open && page == Instrument);
  frames(2);
  tap(menuCellX, barY);
  frames(40);
  assert(!menu.open);
  // Close, in the corner of its head as on every page, shuts it too. (The menu's tiles are over the bar:
  // its Menu cell is not there to touch while the menu is open.)
  tap(menuCellX, barY);
  assert(menu.open);
  paint();
  hostMillis += menuGuardMs + 50;
  assert(targets[targetAt(menuCellX, barY)].action == OpenMap);
  press(CloseMenu);
  assert(!menu.open && page == Instrument);
  frames(2);
  tap(menuCellX, barY);
  assert(menu.open);
  hostMillis += menuGuardMs + 50;
  paint();
  tap(400, menuOutsideY);
  assert(!menu.open);
  frames(2);
  // Emergency opens on the fields in reach, the best first, and declares nothing.
  menuTo(menuEmergency);
  frames(2);
  int fields = 0;
  while (fields < glide::Panel::offers && panel.offer[fields] != glide::noAirport) fields++;
  assert(page == Emergency && !panel.active && !leg.active && !director.on && fields >= 2 && panel.offer[0] == panel.best.airport);
  save("emergency");
  tap(closeX + closeW / 2, headH / 2);  // Close.
  assert(page == Instrument && !panel.active && !leg.active);
  frames(2);
  // A row of a page that is shut is not a key: there, it is the horizon, whose tap is nothing.
  tap(500, emergencyRowY(0));
  assert(!panel.active && !leg.active && !menu.open && !director.on);

  // Declared on the way somewhere else with the director holding an altitude: the first row
  // goes direct to the best field at best glide, with a chime and no words: the field and the height to
  // spare are the bar's.
  flyDirect(airportWaypoint(airportIndex("CYOO")), -1);
  frames(2);
  director.engage(directorInputs());
  assert(director.selectAltitude(directorInputs(), true));
  frames(2);
  menuTo(menuEmergency);
  frames(2);
  uint16_t best = panel.offer[0], second = panel.offer[1];
  press(GlideTo, 0);
  assert(page == Instrument && panel.active && leg.active && leg.planIndex < 0 && !strcmp(leg.to.ident, airportIdent(best)));
  assert(director.on && director.vertical == FlightDirector::Glide);
  assert(!panel.notice[0]);
  frames(3);
  assert(director.lateral == FlightDirector::Nav && panel.judged && isfinite(panel.spareFt) && director.speedTarget == aircraft.glideKt);
  assert(nearest.known);
  save("glide-declared");
  // The altitude tape sets nothing while gliding, and the right card opens Emergency.
  assert(targetAt(altitudeSheet.x + 20, 200) < 0);
  assert(targetFor(OpenEmergency) >= 0);
  tap(menuCellX, barY);
  frames(2);
  save("menu-gliding");
  tap(400, menuOutsideY);
  frames(2);
  // Slow, the bars ask for the nose down; fast, up. Nothing is flashing: the mode is meant.
  liveIas = 74;
  frames(8);
  assert(!panel.onSpeed && director.pitchTarget < cabin.pitch - 1);
  liveIas = 104;
  frames(8);
  assert(!panel.onSpeed && director.pitchTarget > cabin.pitch + 1);
  liveIas = 88;
  frames(12);
  assert(panel.onSpeed);
  frames(40);
  // Lower than the glide can make it from: said once, in amber, with the field that is in reach.
  float tape = altitudeTape.value;
  double gpsFt = gps.altitudeFt;
  float short_ = panel.now.spare.ft + 400;
  altitudeTape.value -= short_;
  gps.altitudeFt -= short_;
  int said = 0;
  char words[sizeof(panel.notice)] = "";
  uint32_t saidAt = 0;
  for (int i = 0; i < 80; i++) {
    frames(1);
    if (panel.notice[0] && panel.noticeAt != saidAt) {
      saidAt = panel.noticeAt;
      said++;
      snprintf(words, sizeof(words), "%s", panel.notice);
      if (said == 1) {
        frames(1);  // The words fade in.
        save("glide-out-of-reach");
      }
    }
  }
  assert(said == 1 && panel.noticeCaution && strstr(words, "out of reach") && panel.spareFt < 0 && panel.active);
  altitudeTape.value = tape;
  gps.altitudeFt = gpsFt;
  frames(60);
  assert(panel.spareFt > 0);
  // Proves part of SNS-037.
  // By now the panel has learnt the wind: its two parts under the wings.
  assert(positionKeeper.windKnown() && windLit >= 1);
  save("glide-wind");
  // Proves SNS-039.
  // The glide is worked out with that wind, and the map, opened, has the same one to draw.
  {
    const PositionKeeper& k = positionKeeper;
    assert(k.windKt() >= 3 && glide::ask.windNorthKt == k.windNorthKt && glide::ask.windEastKt == k.windEastKt);
    act(OpenMap, 0);
    frames(1);
    assert(page == MapPage && mapState.windSeen);
    assert(mapState.windNorth == k.windNorthKt && mapState.windEast == k.windEastKt);
    assert(glide::ask.windNorthKt == k.windNorthKt && glide::ask.windEastKt == k.windEastKt);
    act(CloseMap, 0);
    frames(1);
    assert(page == Instrument && panel.active);
  }
  // A direct-to chosen while gliding is a change of field, not the end of the glide.
  if (second != glide::noAirport) {
    flyDirect(airportWaypoint(second), -1);
    frames(2);
    assert(panel.active && panel.airport == second && director.vertical == FlightDirector::Glide);
    assert(!panel.notice[0] && !strcmp(leg.to.ident, airportIdent(second)));
  }
  // End glide, on the Emergency page, puts back the leg and leaves the director on, on the
  // present heading and attitude. It never holds an altitude by itself: the engine may still be out.
  press(OpenEmergency);
  frames(2);
  assert(page == Emergency && panel.active);
  save("emergency-gliding");
  press(GlideEnd);  // In the head, beside Close.
  frames(2);
  assert(page == Instrument && !panel.active && leg.active && !strcmp(leg.to.ident, "CYOO"));
  assert(director.on && director.vertical == FlightDirector::Pitch && director.lateral == FlightDirector::Heading);
  assert(abs(director.selectedAltitude - int(shown.altFt)) <= 50 && !director.verticalFlashing(millis()));
  // Declared with the director off and no leg, End glide leaves neither.
  resetNavigation();
  frames(2);
  menuTo(menuEmergency);
  frames(2);
  press(GlideTo, 0);
  assert(panel.active && director.on);
  frames(2);
  // The leg cancelled is the glide ended, and the bars it turned on go with it.
  leg = ActiveLeg{};
  frames(2);
  assert(!panel.active && !director.on);
  menuTo(menuEmergency);
  frames(2);
  press(GlideTo, 0);
  frames(2);
  assert(panel.active);
  act(GlideEnd, 0);
  frames(2);
  assert(!panel.active && !leg.active && !director.on);
  // Without a position there is no glide to offer: the sheet says what it needs.
  gps.valid = false;
  positionKeeper = PositionKeeper();
  frames(30);
  if (!shown.place || shown.placeSource != PositionSource::Gps) {
    menuTo(menuEmergency);
    frames(2);
    if (!panel.known) save("emergency-no-position");
    tap(closeX + closeW / 2, headH / 2);
  }
  gps.valid = true;
  frames(4);
  resetNavigation();
  panel = glide::Panel();
}
// A point on every control of the flight display reaches its action.
void flightTouch() {
  simulatorFlight();
  show();
  // The menu's own row, while something is flown: the flight director Off | On (only the one not in use
  // takes a touch), the simulator's Pause, and End route, which asks twice. The menu stays open for each
  // of them but the route's end, so the change is seen where it was made.
  flyDirect(airportWaypoint(airportIndex("CYYZ")), -1);
  show();
  assert(leg.active && !director.on && !paused);
  auto controls = [](Action action) {
    drawPage();
    int n = 0;
    for (unsigned i = 0; i < targetCount; i++) n += targets[i].action == action;
    return n;
  };
  // A switch made in the menu is a touch on it: the next one is taken a moment later, as the first was.
  auto menuPress = [](Action action) {
    hostMillis += menuGuardMs + 50;
    paint();
    press(action);
  };
  tap(menuCellX, barY);
  assert(menu.open);
  show();
  save("menu-flying");
  // No switch for the flight director: its targets are set on the flight display. The row's keys stand on
  // the cells' edges below.
  assert(controls(DirectorSheet) == 0);
  assert(spot(PauseSim).x == menuTileX(menuTiles - 1) + menuTileW / 2);
  menuPress(PauseSim);
  assert(paused && menu.open);
  menuPress(PauseSim);
  assert(!paused && menu.open);
  menuPress(EndRoute);
  assert(confirmEndRoute && leg.active && menu.open);
  menuPress(EndRoute);
  assert(!leg.active && !confirmEndRoute && !menu.open && page == Instrument);
  show();
  // Its tiles: the map, the approaches, Emergency, the simulator and Settings. Direct-to is not
  // among them: it has the key in the bar's right corner.
  for (int i = 0; i < menuTiles; i++) {
    static const Page pages[] = {MapPage, Approaches, Emergency, SimulatorPage, Settings};
    static const Action shut[] = {CloseMap, CloseApproach, CloseEmergency, CloseSimulator, CloseSettings};
    menuTo(i);
    assert(page == pages[i]);
    paint();
    press(shut[i]);
    assert(page == Instrument);
    show();
  }
  menuTo(menuSettings);
  assert(page == Settings);
  paint();
  tap(closeX + closeW / 2, headH / 2);
  assert(page == Instrument);
  // The Direct-to key, in the bar's right corner, opens the page as the nav bar does.
  paint();
  assert(targetAt(directKeyX, barY) >= 0 && targets[targetAt(directKeyX, barY)].action == OpenDirect);
  tap(directKeyX, barY);
  assert(page == Direct && !menu.open);
  paint();
  press(CloseDirect);
  assert(page == Instrument);
  paint();
  press(OpenBaro);  // Altimeter setting on the altitude tape
  assert(page == Altimeter);
  paint();
  press(BaroStep, 0);  // -0.10
  assert(draftBaro == baroSetting - 10);
  paint();
  press(BaroCancel);
  assert(page == Instrument && baroSetting == 3021);
  // A touch off the card cancels it too, as a touch off any sheet shuts the sheet; a touch on
  // the card between its keys does nothing.
  paint();
  press(OpenBaro);
  paint();
  press(BaroStep, 0);
  paint();
  tap(baroCardX + baroCardW / 2, baroCardY + 115);  // On the setting's figure, which is not a key.
  assert(page == Altimeter && draftBaro == baroSetting - 10);
  paint();
  tap(100, 300);
  assert(page == Instrument && baroSetting == 3021 && !menu.open);
  // Simulator: a drag on the horizon banks and pitches. A tap there steers nothing and switches nothing;
  // the simulator's page has Wings level.
  paint();
  assert(!director.on);
  touchDown(400, 176, millis());
  touchMove(500, 126);
  assert(fabsf(flight.commandBank - (-12 + 28)) < .01f && fabsf(flight.commandPitch - (2 + 9)) < .01f);
  touchUp();
  assert(!menu.open && !director.on);  // A drag is not a tap.
  paint();
  tap(400, 176);
  assert(!director.on && fabsf(flight.commandBank - 16) < .01f && fabsf(flight.commandPitch - 11) < .01f && !menu.open);
  paint();
  tap(250, 120);
  assert(!director.on && fabsf(flight.commandBank - 16) < .01f && fabsf(flight.commandPitch - 11) < .01f && !menu.open);
  page = SimulatorPage;
  paint();
  press(LevelSim);
  assert(flight.commandBank == 0 && flight.commandPitch == 0 && page == Instrument);
  // A near miss still finds the control. A touch in open sky finds nothing.
  paint();
  assert(targetAt(menuCellW + 4, barY) >= 0 && targetAt(400, 250) < 0);
  // While the panel is starting, the bar opens the systems list.
  liveBench();
  startBoot(millis());
  paint();
  assert(booting);
  tap(navBarX, barY);
  assert(page == Settings && tab == SystemsTab);
  booting = false;
  page = Instrument;
}
// Slip brick. In a slip to the left the aircraft is banked left without turning, so the
// specific force (straight up from the ground) leans toward the right wing in aircraft axes.
// A ball would fall to the low, left wing: brick left of the pointer, a negative angle.
void slipChecks() {
  bool valid;
  const float level[] = {0, 0, 9.81f};
  assert(fabsf(slipAngle(Rotation{}, level, valid)) < .01f && valid);
  // Proves part of SNS-003.
  const float leftWingLow[] = {0, -9.81f * sinf(.1f), 9.81f * cosf(.1f)};  // +Y is the left wing.
  float slip = slipAngle(Rotation{}, leftWingLow, valid);
  assert(valid && fabsf(slip + 5.73f) < .05f);
  const float inverted[] = {0, 0, -9.81f};
  slipAngle(Rotation{}, inverted, valid);
  assert(!valid);
}
// What the panel keeps across power-off: the plan, the aircraft figures and where it last was.
void memoryChecks() {
  liveBench();
  show();
  plan.count = 0;
  plan.add(airportWaypoint(airportIndex("CYTZ")));
  plan.add(airportWaypoint(airportIndex("CYOO")));
  planEdited();
  aircraft.glideRatio = 10.4f;
  storeAircraft();
  // Parked indoors, the fix wandering 30 m either way: stored once when it stops, then left
  // alone, however long it sits there.
  gps.knots = 0;
  double parkedAt = gps.latitude;
  for (int i = 0; i < 4; i++) {
    hostMillis += 4000;
    gps.updated = gps.lastByte = cabin.poseAt = millis();
    paint();
  }
  assert(fabs(storedFix.latitude - parkedAt) < 1e-9);
  for (int i = 0; i < 60; i++) {
    gps.latitude = parkedAt + (i % 2 ? .00027 : -.00027) + i * 1e-7;
    hostMillis += 5000;
    gps.updated = gps.lastByte = cabin.poseAt = millis();
    paint();
  }
  assert(fabs(storedFix.latitude - parkedAt) < 1e-9);
  gps.latitude = parkedAt;
  // Proves part of SNS-042.
  // Flying: the position is stored about once a minute, and when the fix is lost.
  gps.knots = 110;
  for (int minute = 0; minute < 3; minute++) {
    gps.latitude += .03;
    hostMillis += 61000;
    gps.updated = gps.lastByte = cabin.poseAt = millis();
    paint();
  }
  double storedLatitude = storedFix.latitude;
  assert(fabs(storedLatitude - gps.latitude) < 1e-9);
  gps.latitude += .01;
  hostMillis += 5000;
  gps.updated = gps.lastByte = millis();
  paint();
  assert(storedFix.latitude == storedLatitude);  // Not yet: less than a minute since the last write.
  gps.valid = false;
  paint();
  assert(fabs(storedFix.latitude - gps.latitude) < 1e-9 && storedFix.dated && storedFix.year == 2026);

  // Proves part of SNS-053.
  // WAAS integrity is on unless the pilot turns it off, and stays as set across power cycles.
  assert(gps.wantIntegrity);
  act(ToggleWaasIntegrity, 0);
  assert(!gps.wantIntegrity);
  // Proves part of SNS-042, SNS-054.
  // Power off and on.
  double was = gps.latitude;
  plan.count = 0;
  aircraft = flownAircraft->figures;
  lastFix = storedFix = RememberedFix{};
  positionKeeper = PositionKeeper{};  // As after a power cycle.
  hadFix = false;
  fixStoredAt = 0;
  gps = CabinGps{};
  loadPanelSettings();
  assert(plan.count == 2 && !strcmp(plan.points[1].ident, "CYOO") && fabsf(aircraft.glideRatio - 10.4f) < 1e-4f);
  assert(lastFix.known && fabs(lastFix.latitude - was) < 1e-9 && lastFix.dated);
  assert(!gps.wantIntegrity);
  act(ToggleWaasIntegrity, 0);
  assert(gps.wantIntegrity);
  // Proves ALR-160.
  // The alert volume starts at Mid with none saved, and the level set is the one found after a power cycle.
  Preferences::store().erase("volume");
  soundLevel = 0;
  loadPanelSettings();
  assert(soundLevel == 2 && !strcmp(soundLevelNames[soundLevel], "Mid"));
  act(SetSound, 3);
  assert(!strcmp(soundLevelNames[soundLevel], "High"));
  soundLevel = 0;  // Power off and on.
  loadPanelSettings();
  assert(!strcmp(soundLevelNames[soundLevel], "High"));
  act(SetSound, 1);
  soundLevel = 3;
  loadPanelSettings();
  assert(!strcmp(soundLevelNames[soundLevel], "Low"));
  act(SetSound, 2);
  assert(!strcmp(soundLevelNames[soundLevel], "Mid"));
  nearestAt = northAt = 0;
  north.magnetic = false;
  show();
  assert(shown.place && shown.placeStale && nearest.known && north.magnetic && north.variation < -8);
  save("live-remembered-position");
  // Nonsense in storage is not believed.
  RememberedFix bad{};
  bad.known = true;
  bad.latitude = 912;
  prefs.putBytes("last_fix", &bad, sizeof(bad));
  // A panel from before the aircraft profiles: one aircraft's figures and call sign, which become the first
  // profile's changes, nonsense refused.
  auto beforeProfiles = [](const void* figures, size_t n, const char* sign) {
    auto& kept = Preferences::store();
    for (auto it = kept.begin(); it != kept.end();)
      it = !it->first.compare(0, 2, "ae") || !it->first.compare(0, 3, "ac_") ? kept.erase(it) : std::next(it);
    prefs.putBytes("aircraft", figures, n);
    char call[callSignLength + 1] = "";
    snprintf(call, sizeof(call), "%s", sign);
    prefs.putBytes("callsign", call, sizeof(call));
  };
  AircraftProfile silly = {90, 80, 70, 10, 2};
  beforeProfiles(&silly, sizeof(silly), "C-GOLD");
  lastFix = RememberedFix{};
  positionKeeper = PositionKeeper{};  // As after a power cycle.
  loadPanelSettings();
  assert(!lastFix.known && aircraft.sane() && !strcmp(flownAircraft->id, "fw:DA40NG") &&
         !memcmp(&aircraft, &flownAircraft->figures, sizeof(aircraft)) && !strcmp(callSign, "C-GOLD"));
  assert(!prefs.getBytesLength("aircraft") && !prefs.getBytesLength("callsign") && prefs.getBytesLength("ac_sel"));
  // One stored before the landing distance keeps its figures and takes the profile's for the rest.
  float older[7] = {66, 130, 172, 88, 10.1f, 88, 120};
  beforeProfiles(older, sizeof(older), "");
  aircraft = flownAircraft->figures;
  loadPanelSettings();
  assert(fabsf(aircraft.glideRatio - 10.1f) < 1e-4f && aircraft.landingFt == flownAircraft->figures.landingFt && aircraft.sane());
  loadPanelSettings();  // Taken over once: the second start finds the profile's changes.
  assert(fabsf(aircraft.glideRatio - 10.1f) < 1e-4f && !*callSign);
  aircraft = flownAircraft->figures;
  storeAircraft();
  plan.count = 0;
  planEdited();
}
void navigationChecks() {
  // Over Billy Bishop the nearest field is the island itself.
  NearAirport near[5];
  assert(nearestAirports(43.6275, -79.3962, near, 5) == 5);
  assert(!strcmp(navdata::airports[near[0].index].ident, "CYTZ") && near[0].nauticalMiles < .5f);
  assert(near[1].nauticalMiles >= near[0].nauticalMiles && near[4].nauticalMiles >= near[3].nauticalMiles);
  // 9.7:1 covers 9.7 NM for every 6,076 ft.
  assert(fabsf(glideMarginFt(6076.12f, 0, 9.7f, 9.7f)) < .5f);
  assert(glideMarginFt(3000, 500, 5, 9.7f) < 0 && glideMarginFt(4000, 500, 5, 9.7f) > 0);
  assert(turnTo(10, 350) == 20 && turnTo(350, 10) == -20 && fabsf(turnTo(180, 0)) == 180);
  char out[12];
  formatDuration(out, sizeof(out), 4.85f);
  assert(!strcmp(out, "4:51"));
  formatDuration(out, sizeof(out), 72);
  assert(!strcmp(out, "1h12"));
  formatDuration(out, sizeof(out), NAN);
  assert(!strcmp(out, "--"));
  formatArrival(out, sizeof(out), 23, 50, 30, 20);
  assert(!strcmp(out, "00:10"));
  // The nearest places of any kind: in order, of the kinds asked for and no other, the island first of the
  // aerodromes, and over Toronto the Toronto VOR among the navaids.
  SearchHit places[30];
  unsigned placeCount = nearestPlaces(43.6275, -79.3962, ShowAirports, places, 30);
  assert(placeCount == 30 && places[0].kind == AirportPoint && !strcmp(navdata::airports[places[0].index].ident, "CYTZ"));
  placeCount = nearestPlaces(43.6275, -79.3962, ShowNavaids | ShowFixes, places, 30);
  assert(placeCount == 30);
  bool kindSeen[4] = {};
  for (unsigned i = 0; i < placeCount; i++) {
    kindSeen[places[i].kind] = true;
    assert(i == 0 || places[i].nauticalMiles >= places[i - 1].nauticalMiles);
  }
  assert(!kindSeen[AirportPoint] && kindSeen[NavaidPoint] && kindSeen[FixPoint]);
  // The fixes judged by latitude first lose none: the same as measuring every one.
  placeCount = nearestPlaces(43.6275, -79.3962, ShowFixes, places, 10);
  float tenth = 1e9f;
  {
    std::vector<float> all;
    for (unsigned i = 0; i < navdata::fixCount; i++) {
      const navdata::Fix& f = navdata::fixes[i];
      all.push_back(roughNm(43.6275, -79.3962, fixLatitude(f), fixLongitude(f)));
    }
    std::sort(all.begin(), all.end());
    tenth = all[9];
  }
  assert(placeCount == 10 && fabsf(places[9].nauticalMiles - tenth) < 1e-3f);
  assert(nearestPlaces(43.6275, -79.3962, 0, places, 30) == 0);
  // A navaid waypoint finds its record again by ident and place; a moved one does not.
  Waypoint vor{};
  for (unsigned i = 0; i < navdata::navaidCount; i++)
    if (!strcmp(navdata::navaids[i].ident, "YYZ")) vor = navaidWaypoint(i);
  int vorIndex = findNavaid(vor);
  assert(vorIndex >= 0 && !strcmp(navdata::navaids[vorIndex].ident, "YYZ") && navdata::navaids[vorIndex].kind >= 1);
  vor.latitude += 1;
  assert(findNavaid(vor) < 0 && findNavaid(coordinateWaypoint(43.6, -79.6)) < 0);
  // A place is charted from its nearest VOR within 100 NM: 0.6 NM north of YYZ, from YYZ on 000 true.
  VorReference fromYyz = vorReference(navdata::navaids[vorIndex].latitude + .01, navdata::navaids[vorIndex].longitude);
  assert(fromYyz.index == vorIndex && fabsf(fromYyz.nauticalMiles - .6f) < .01f &&
         (fromYyz.trueBearing < 1 || fromYyz.trueBearing > 359));
  assert(vorReference(0, -30).index < 0);  // Mid-Atlantic: nothing within 100 NM.
  // Degrees and decimal minutes, as a GPS gives them: never 60.0'.
  char position[32];
  formatPosition(position, sizeof(position), 43.6772, -79.6306, DEG);
  assert(!strcmp(position, "N43" DEG "40.6' W079" DEG "37.8'"));
  formatPosition(position, sizeof(position), -33.99999, 151.0, DEG);
  assert(!strcmp(position, "S34" DEG "00.0' E151" DEG "00.0'"));
  Waypoint list[3]{};
  unsigned count = 0;
  Waypoint a = coordinateWaypoint(1, 1), b = coordinateWaypoint(2, 2), c = coordinateWaypoint(3, 3), d = coordinateWaypoint(4, 4);
  for (const Waypoint& w : {a, b, c, d, b}) count = rememberWaypoint(list, count, 3, w);
  assert(count == 3 && sameWaypoint(list[0], b) && sameWaypoint(list[1], d) && sameWaypoint(list[2], c));
  assert(ambientBrightness(0) == dimmest && ambientBrightness(65535) == 100);
  assert(ambientBrightness(40) > ambientBrightness(10) && ambientBrightness(4000) > ambientBrightness(400));
  assert(!strcmp(runwayName(9 | 1 << 6), "09L/27R") && !strcmp(runwayName(18), "18/36") && !strcmp(runwayName(1), "01/19"));
  assert(!strcmp(frequencyText(18350), "118.350") && !strcmp(frequencyText(21500), "121.500"));
  // Proves ALR-023.
  // A figure of an alert's line is rounded to its step, and moves only once the value is more than three
  // quarters of a step from the one shown: 7.4 away it stays, 7.6 away it goes to the next step, either way.
  float kept = NAN;
  assert(steadyFigure(kept, 296, 10) == 300 && steadyFigure(kept, 304, 10) == 300);
  assert(steadyFigure(kept, 292.6f, 10) == 300 && steadyFigure(kept, 292.4f, 10) == 290);
  assert(steadyFigure(kept, 297.4f, 10) == 290 && steadyFigure(kept, 297.6f, 10) == 300);
  assert(steadyFigure(kept, 2437, 50) == 2450 && steadyFigure(kept, 2413, 50) == 2450);
  assert(steadyFigure(kept, 2412, 50) == 2400);
  // The line's grammar as checkAlert holds every line to it: the page's own lines keep it, and a full stop, a
  // thousand without its comma, a minimum with one, a capital in mid-sentence or a figure without its unit do not.
  for (const char* line : {"2,400 fpm down " DOT " 1,500 ft above ground", "100 ft above DA 770", "DA 1220",
                           "Climb to 3,000", "Reads 380 ft high " DOT " GPS suggests 29.91",
                           "Flaps-up stall 79 kt at 1.4 g", "Nose 27" DEG " up " DOT " limit 25" DEG,
                           "170 ft below 1,220 until HITUT"})
    assert(!lineGrammar(line));
  for (const char* line : {"Ground ahead.", "2400 fpm down", "DA 1,220", "Ground Ahead", "ground ahead",
                           "Bank 48 right", "Laser: ground closing", "Reads 380 ft high" DOT "GPS suggests 29.91",
                           "12,00 ft lost"})
    assert(lineGrammar(line));
}
// Every attitude, including inverted and vertical, must stay inside the frame.
void attitudeSweep() {
  simulatorFlight();
  director.engage(directorInputs());
  for (int bank = -180; bank <= 180; bank += 9)
    for (int pitch = -90; pitch <= 90; pitch += 6) {
      flight.bank = bank;
      flight.pitch = pitch;
      flight.heading = fmodf(bank * 7 + pitch * 3 + 720, 360);
      flight.east = bank * 211.f;
      flight.north = pitch * 97.f;
      flight.height = (bank & 1) ? 6 : 900;
      hostMillis += 37;
      paint();
      if ((bank + pitch) % 5 == 0) checkBands("attitude sweep");
    }
  checkGuards("attitude sweep");
  director.disengage();
  assert(!director.on);
}

// ---- Blackbox ---------------------------------------------------------------------------------------
// The log's last bytes across a restart (Held, Blackbox.h): as they were after the chip's start-up has tested the
// memory, which writes one word in eight of it, and not taken at all when anything about them has changed.
void heldLogChecks() {
  using namespace blackbox;
  alignas(64) static uint8_t memory[heldBytes];
  static uint8_t log[heldCapacity], out[heldCapacity];
  for (uint32_t i = 0; i < heldCapacity; i++) log[i] = uint8_t(i * 7 + i / 251);
  assert(heldPlace(heldCapacity - 1) == heldBytes - 1);
  Held h{};
  h.magic = heldMagic, h.session = 12, h.memory = memory, h.fileBytes = 5000;
  strcpy(h.file, "00000012.BIN");
  for (uint32_t count : {1u, 27u, 28u, 29u, 5073u, heldCapacity}) {
    memset(memory, 0, sizeof(memory));
    for (uint32_t i = 0, n; i < count; i += n) {  // As it comes, in pieces of every length.
      n = i % 97 + 1 < count - i ? i % 97 + 1 : count - i;
      heldPut(memory, i, log + i, n);
    }
    h.count = count, h.dataCrc = crc32(log, count), h.crc = heldCrc(h);
    for (uint32_t w = 0; w < heldBytes / 4; w += 8) reinterpret_cast<uint32_t*>(memory)[w] = w ^ 0xaaaaaaaa;  // The test.
    assert(heldSound(h, memory));
    heldGet(memory, 0, out, count);
    assert(!memcmp(out, log, count));
  }
  assert(!heldSound(h, memory + 64));  // The buffer elsewhere.
  h.fileBytes++;
  assert(!heldSound(h, memory));  // A word of the account changed.
  h.crc = heldCrc(h);
  assert(heldSound(h, memory));
  memory[heldPlace(1000)] ^= 1;
  assert(!heldSound(h, memory));  // A byte of the log did.
  memory[heldPlace(1000)] ^= 1;
  h.count = 0, h.crc = heldCrc(h);
  assert(!heldSound(h, memory));
  h.count = heldCapacity + 1, h.crc = heldCrc(h);
  assert(!heldSound(h, memory));
  assert(abnormal(Watchdog) && abnormal(Crash) && abnormal(Brownout) && !abnormal(PowerOff) && !abnormal(Restart) && !abnormal(Reset));
}

blackbox::Summary sampleSession(uint32_t n, uint8_t day, uint8_t hour, uint32_t seconds, uint8_t end) {
  blackbox::Summary s = blackbox::freshSummary();
  s.session = n;
  s.year = 2026;
  s.month = 12;
  s.day = day;
  s.hour = hour;
  s.minute = 14;
  s.second = 9;
  s.seconds = seconds;
  s.end = end;
  s.live = 1;
  s.bytes = seconds * 3400;
  return s;
}
// The tab: this session recording, the ones before it, a crash among them; no card; the delete.
// USB disk (UsbDiskScreen.h): the key at the foot of Storage, and the page while the card is away.
void usbDiskScenes() {
  using namespace usbdisk;
  tab = StorageTab;
  // No card, or not parked: the key is there but does nothing.
  cardMounted = true;
  paint();
  Spot disk = spot(OpenUsbDisk);
  cardMounted = false;
  paint();
  assert(targetFor(OpenUsbDisk) < 0);
  tap(disk.x, disk.y);
  assert(!requested);
  cardMounted = true;
  paint();
  press(OpenUsbDisk);
  assert(requested);
  requested = false;
  // The page: the card being closed, then waiting for a computer, with Cancel.
  phase = Closing;
  paint();
  save("usb-disk-closing");
  phase = Serving;
  paint();
  save("usb-disk-waiting");
  press(UsbDiskCancel);
  assert(cancelled);
  cancelled = false;
  // In use: no Cancel, nothing else on the screen answers a touch.
  hostSeen = true;
  bytesRead = 1843200;
  bytesWritten = 10817536;
  paint();
  save("usb-disk-serving");
  assert(targetCount == 0);
  phase = Leaving;
  leavingReason = "Ejected";
  paint();
  save("usb-disk-leaving");
  phase = Off;
  hostSeen = false;
  bytesRead = bytesWritten = 0;
  paint();
}
void blackboxScenes() {
  using namespace blackbox;
  liveBench();
  show();
  state = Recording;
  session = 142;
  cardBytes = 3100000;
  cardFreeMb = 12800;
  current = freshSummary();
  current.session = 142;
  current.flights = 1;
  current.flightSeconds = 2580;
  current.marks = 2;
  sessions[0] = sampleSession(141, 6, 14, 4320, PowerOff);
  sessions[0].flights = 1;
  sessions[0].flightSeconds = 3480;
  sessions[0].maxAltFt = 4500;
  sessions[0].maxIasKt = 128;
  sessions[0].maxGsKt = 141;
  sessions[0].distanceNm = 84.2f;
  sessions[0].cautions = 1;
  sessions[1] = sampleSession(140, 5, 18, 1260, Crash);
  sessions[1].crashPc = 0x4ff1a2c4;
  sessions[2] = sampleSession(139, 5, 9, 640, Brownout);
  sessions[2].live = 0;
  sessions[3] = sampleSession(138, 0, 0, 95, Unknown);
  sessions[3].year = 0;
  sessionCount = 4;
  boot = BootInfo{};
  boot.reason = 1;
  boot.previousEnd = PowerOff;
  attention = true;
  usbdisk::cardMounted = true;  // Parked on the bench with a card: USB disk is offered.

  // The dot on the settings key, until the tab has been seen.
  page = Instrument;
  show();
  save("flight-blackbox-attention");
  page = Settings;
  tab = FlightTab;
  paint();
  tap(railW / 2, railTop + railPitch / 2 + BlackboxTab * railPitch);
  assert(tab == BlackboxTab && !attention);
  blackboxRow = 0;
  show();
  save("settings-blackbox");
  // This session names its firmware: the version, and off the panel "simulated" where the commit goes.
  const char* named = firmwareText();
  assert(strstr(named, firmware::version) == named && strstr(named, "simulated"));
  // Mark: one more, at once.
  press(MarkLog);
  assert(current.marks == 3);
  // Each earlier session has its own page.
  paint();
  press(SelectSession, 2);
  assert(blackboxRow == 2);
  paint();
  save("settings-blackbox-crash");
  paint();
  press(SelectSession, 1);
  paint();
  save("settings-blackbox-session");
  paint();
  press(SelectSession, 4);
  paint();
  save("settings-blackbox-untimed");
  // Delete takes two presses, and a press anywhere else cancels it.
  blackboxRow = 0;
  paint();
  press(DeleteLogs);
  assert(confirmDelete && !deleteRequested);
  paint();
  save("settings-blackbox-confirm");
  press(SelectSession, 0);  // Anywhere else.
  assert(!confirmDelete && !deleteRequested);
  paint();
  press(DeleteLogs);
  paint();
  press(DeleteLogs);
  assert(deleteRequested && !confirmDelete);
  deleteRequested = false;
  usbDiskScenes();
  // No card: memory only, nothing to list or delete.
  state = MemoryOnly;
  session = 0;
  sessionCount = 0;
  boot.previousEnd = Brownout;
  paint();
  save("settings-blackbox-nocard");
  state = Starting;
  boot = BootInfo{};
  current = freshSummary();
  page = Instrument;
}

// A whole session through the recorder, written out as the card would have it: on the bench, a
// takeoff, cruise with an overspeed and a mark, a landing, a look at the simulator. The file
// goes beside the program; tools/blackbox.py check reads it back.
uint8_t blackboxMemory[1 << 20];
void blackboxRecording(const std::string& path) {
  using namespace blackbox;
  begin(blackboxMemory, sizeof(blackboxMemory));
  feed = Feed{};
  FILE* f = fopen(path.c_str(), "wb");
  assert(f);
  static uint8_t header[headerCapacity], piece[4096];
  uint32_t headerBytes = buildHeader(header, sizeof(header));
  assert(headerBytes > 3000 && headerBytes < headerCapacity);
  fwrite(header, 1, headerBytes, f);
  cardStart();
  // A session's file on the card: named by its number alone until its start is known, then by the start
  // and the number. Either name gives the number back, a core dump's as its recording's, and no other
  // name in the folder is taken for a session.
  {
    char name[fileNameCapacity];
    uint32_t n = 0;
    Summary s = freshSummary();
    s.session = 123;
    fileName(name, sizeof(name), s, "BIN");
    assert(!strcmp(name, "00000123.BIN") && fileSession(name, "BIN", n) && n == 123);
    s.year = 2025, s.month = 1, s.day = 1, s.hour = 12, s.minute = 0, s.second = 23;
    fileName(name, sizeof(name), s, "BIN");
    assert(!strcmp(name, "2025-01-01_1200Z_123.BIN") && fileSession(name, "BIN", n = 0) && n == 123);
    assert(!fileSession(name, "CORE", n));
    fileName(name, sizeof(name), s, "CORE");
    assert(!strcmp(name, "2025-01-01_1200Z_123.CORE") && fileSession(name, "CORE", n = 0) && n == 123);
    assert(fileSession("00000007.bin", "BIN", n) && n == 7);
    s.session = 4000000000u;
    fileName(name, sizeof(name), s, "CORE");
    assert(strlen(name) == 32 && fileSession(name, "CORE", n) && n == 4000000000u);
    for (const char* other : {"", "INDEX.DAT", "0000123.BIN", "000001230.BIN", "00000123.BIN.part", "00000123.BINX",
                              "2025-01-01_1200Z_.BIN", "2025-01-01_1200_123.BIN", "2025-01-01_1200Z_123", "2025-01-01 1200Z_123.BIN",
                              "2025-01-01_1200Z_99999999999.BIN", "2025-01-01_1200Z_4294967296.BIN", "x2025-01-01_1200Z_123.BIN"})
      assert(!fileSession(other, "BIN", n));
  }
  // The record and the report line the panel writes at start-up: tools/version.py reads both back.
  boot = BootInfo{};
  boot.reason = 1, boot.boots = 7, boot.previousEnd = PowerOff;
  writeBoot(1);
  logBuild();
  event(Started, 1);
  liveBench();
  cabin.bank = cabin.pitch = 0;
  uint32_t lastPerf = millis();
  double latitude = gps.latitude, longitude = gps.longitude;
  // A fix with WAAS corrections in it, and all five satellite groups, including one satellite with no signal.
  gps.fixFlags = 1 | 2;
  gps.corrected = true;
  gps.skyCount = 7;
  gps.sky[0] = {0, 5, 45, 60, 90, true, false};
  gps.sky[1] = {2, 11, 38, 40, 200, true, false};
  gps.sky[2] = {1, 133, 30, 20, 240, false, false};
  gps.sky[3] = {3, 20, 0, -91, 0, false, false};
  gps.sky[4] = {3, 21, 22, 35, 160, true, false};
  gps.sky[5] = {6, 7, 27, 50, 130, true, false};
  gps.sky[6] = {1, 135, 20, 25, 225, true, false};
  // The pod as the radio has it: up 700 s more by its own clock (every time of its reply moves with that),
  // and its signal at the panel. Put back as it was after the flight.
  const PodStatus podBefore = hostPod;
  hostPod.signalDbm = -61;
  for (uint32_t* t : {&hostPod.reply.podRxMs, &hostPod.reply.podTxMs, &hostPod.reply.pressureMs, &hostPod.reply.uartMs,
                      &hostPod.reply.airspeedMs, &hostPod.reply.pitotReadMs, &hostPod.reply.airTempMs})
    *t += 700000;
  const unsigned long podUpS = hostPod.reply.podTxMs / 1000;
  // With blips, the airspeed drops out for 300 ms every 2 s, as it did on the pod link outdoors.
  auto fly = [&](uint32_t ms, float ias, float knots, float altitudeFt, bool blips = false) {
    for (uint32_t t = 0; t < ms; t += 25) {
      hostMillis += 25;
      uint32_t now = millis();
      cabin.poseAt = cabin.accelAt = cabin.turnAt = cabin.gyroAt = cabin.fieldAt = cabin.magAt = now;
      cabin.linearAt = cabin.gravityAt = now;
      pressure.at = light.at = now;
      liveIas = blips && now % 2000 < 300 ? NAN : ias;
      altitudeTape.value = altitudeFt - baroOffsetFt;
      hostPod.receivedAt = now;
      hostPod.reply.sequence = uint16_t(now / 100);  // The pod's sampler, ten a second.
      // Along 250 true at the groundspeed, a fix every 200 ms.
      if (now % 200 < 25) {
        double nm = knots / 3600.0 * .2;
        latitude += nm / 60 * cos(250 * DEG_TO_RAD);
        longitude += nm / 60 * sin(250 * DEG_TO_RAD) / cos(latitude * DEG_TO_RAD);
        gps.latitude = latitude;
        gps.longitude = longitude;
        gps.knots = knots;
        gps.track = 250;
        gps.courseAccuracy = 2;
        gps.altitudeFt = altitudeFt + 40;
        gps.second = (now / 1000) % 60;
        gps.epoch = 86400000 + now;  // Monday, as GPS time of week.
        gps.packets++;
        gps.updated = gps.lastByte = now;
        gps.keepEpoch(micros64());
      }
      if (now % 1000 < 25) gps.skyAt = now;
      prepareFrame(now);
      recordFrame(now);
      if (now - lastPerf >= 3000) {
        lastPerf = now;
        recordPerf(42, 21, 30, .3f, 150000, 90000, 20000000);
        recordHealth(now / 10, 3, 1, 0, 0, 0, 1, 48.5f);
      }
      while (uint32_t n = cardPeek(piece, sizeof(piece))) {
        fwrite(piece, 1, n, f);
        cardTook(n);
      }
    }
  };
  const float airBeforeC = outsideAirC, humidityBefore = outsideHumidity;  // The opening scene's.
  fly(20000, 0, 0, 260);        // Parked.
  fly(20000, 72, 70, 600);      // The takeoff roll and climb.
  hostPod.session++;  // The panel joined the pod anew, which is no restart of the pod.
  fly(60000, 118, 125, 4500, true);  // Cruise, the airspeed blinking out.
  logNote("PANEL TEST a line from the test, long enough that it has to be split into two MSG records to fit");
  mark();
  fly(6000, 178, 185, 4500);    // Past the never-exceed speed.
  fly(27000, 112, 118, 4500);
  // The pod started again: the number of its start is another. By its watchdog, it says, its loop at the
  // barometer; and a little later it has had to start its sensors' bus again.
  hostPod.reply.boot ^= 0x5a5a;
  hostPod.reply.health = {uint8_t(6 + 1), uint8_t(1 | PodLink::StepBarometer << 4), 0};
  fly(1000, 112, 118, 4500);
  hostPod.reply.health.busRecoveries = 2;
  // Three seconds with no laser return, GPS height over the terrain standing in the height box.
  uint64_t standInFrom = micros64();
  laserHeight = LaserHeight{};
  aglState = "NO ECHO";
  outsideAirC = 3.5f, probeAirC = 6.1f, outsideHumidity = 41.5f;
  groundUnderFix.ground = 300;
  terrain::front = &groundUnderFix;
  for (int i = 0; i < 30; i++) {
    groundUnderFix.at = millis();
    fly(100, 112, 118, 4500);
  }
  bool stoodIn = shown.heightSource == HeightSource::Gps && shown.heightFt == 3560;
  uint64_t standInTo = micros64();
  terrain::front = nullptr;
  laserHeight = {17.1, false, false, false};
  aglState = "LIVE";
  probeAirC = outsideAirC = 18.4f, outsideHumidity = 62.3f;
  fly(40000, 0, 0, 260);        // Landed and stopped.
  uint64_t switchedAt = micros64();
  act(UseSim, 0);
  fly(3000, 0, 0, 260);
  act(UseLive, 0);
  fly(2000, 0, 0, 260);
  // Two epochs read in one frame, then a third without a fix, as the receiver reports before its first:
  // its last place and a guess at 3,000 ft, 2 km out. Going live took the cabin's receiver, silent here.
  gps.valid = true, gps.fixType = 3, gps.fixFlags = 1 | 2, gps.satellites = 14;
  gps.year = 2026, gps.month = 12, gps.day = 7, gps.hour = 15, gps.timeValid = gps.dateValid = true;
  for (int k = 0; k < 3; k++) {
    gps.epoch += 200;
    gps.latitude += 1e-4;
    if (k == 2) {
      gps.valid = false, gps.fixType = 0, gps.fixFlags = 0;
      gps.altitudeFt = 2985, gps.horizontalAccuracyM = 2129;
    }
    gps.packets++;
    gps.keepEpoch(micros64());
  }
  hostMillis += 25;
  prepareFrame(millis());
  recordFrame(millis());
  while (uint32_t n = cardPeek(piece, sizeof(piece))) {
    fwrite(piece, 1, n, f);
    cardTook(n);
  }
  fclose(f);
  hostPod.reply = podBefore.reply, hostPod.session = podBefore.session, hostPod.signalDbm = podBefore.signalDbm;
  // Blips of a moment are summed up once a minute, never narrated one by one.
  {
    std::string log;
    if (FILE* in = fopen(path.c_str(), "rb")) {
      char buffer[65536];
      while (size_t n = fread(buffer, 1, sizeof(buffer), in)) log.append(buffer, n);
      fclose(in);
    }
    if (log.find("Airspeed dropped out") == std::string::npos || log.find("Airspeed lost") != std::string::npos ||
        log.find("Airspeed up") == std::string::npos) {
      printf("FAIL blackbox notes: airspeed blips were narrated, or not summed up\n");
      failures++;
    }
    // The pod's samples, ten a second, are each in the log once, with the signal the radio read; and a pod
    // that started again is said, with how long it had been up.
    {
      auto size = [&](size_t at) { return size_t(lengths.of[uint8_t(log[at + 2])]); };
      int pods = 0, repeated = 0, passed = 0, unsigned_ = 0, restartEvents = 0;
      uint32_t last = 0;
      uint64_t first = 0, final = 0;
      for (size_t at = headerBytes; at + 3 <= log.size() && size(at); at += size(at)) {
        Pod p;
        if (uint8_t(log[at + 2]) == EvType && at + 3 + sizeof(Ev) <= log.size()) {
          Ev e;
          memcpy(&e, log.data() + at + 3, sizeof(e));
          restartEvents += e.id == PodRestarted ? (e.value == int32_t(podUpS) ? 1 : 100) : 0;
        }
        if (uint8_t(log[at + 2]) != PodType || at + 3 + sizeof(p) > log.size()) continue;
        memcpy(&p, log.data() + at + 3, sizeof(p));
        if (p.us >= switchedAt) break;
        if (pods) repeated += p.sequence == last, passed += p.sequence - last > 1;
        unsigned_ += p.signalDbm != -61;
        last = p.sequence;
        if (!pods++) first = p.us;
        final = p.us;
      }
      double seconds = (final - first) * 1e-6;
      bool restarted = podUpS >= 700 && restartEvents == 1 && log.find(fmt("Pod restarted: it had been up %lu s", podUpS)) != std::string::npos;
      bool signalSaid = log.find("Pod link up, rtt") != std::string::npos && log.find("signal -61 dBm") != std::string::npos;
      // Proves part of SNS-148.
      // Its own account of itself: nothing from a pod that sends none, then the start it said, then its bus.
      bool healthSaid = log.find("s; it says nothing of its start") != std::string::npos &&
                        log.find("s, started by task watchdog") != std::string::npos &&
                        log.find("Pod: 1 unasked start since power, its loop then at barometer") != std::string::npos &&
                        log.find("Pod: its sensors' bus fell silent, started again 2 times") != std::string::npos;
      if (!healthSaid) {
        printf("FAIL blackbox pod: what the pod says of its own start and its bus is not in the log\n");
        failures++;
      }
      if (repeated || passed || unsigned_ || fabs(pods - 1 - seconds * 10) > 2 || !restarted || !signalSaid) {
        printf("FAIL blackbox pod: %d POD records in %.1f s, %d of a sample written before, %d after a sample passed over, "
               "%d without the signal; the restart said %d, the signal said %d\n",
               pods, seconds, repeated, passed, unsigned_, restarted, signalSaid);
        failures++;
      }
      // A record every 100 ms is ten a second whatever the frames' rate, where it was 8.4 a second at 59 ms a
      // frame (every second frame); and one asked for more often than the frames come is written at each.
      for (uint32_t frame : {25u, 33u, 59u, 73u, 99u}) {
        uint32_t at = 0, fast = 0;
        int tenths = 0, frames = 0, fasts = 0;
        for (uint32_t now = 5000; now < 65000; now += frame, frames++) tenths += due(at, now, 100), fasts += due(fast, now, 40);
        int most = frame > 40 ? frames : 1500;
        if (abs(tenths - 600) > 1 || abs(fasts - most) > 1) {
          printf("FAIL blackbox rates: at %u ms a frame, %d records of 600 every 100 ms and %d of %d every 40 ms\n",
                 unsigned(frame), tenths, fasts, most);
          failures++;
        }
      }
      // And after a pause it starts from now, with no burst to catch up.
      uint32_t at = 1000;
      if (!due(at, 9000, 100) || at != 9000 || due(at, 9050, 100) || !due(at, 9100, 100)) {
        printf("FAIL blackbox rates: a record's time after a pause\n");
        failures++;
      }
    }
    // Proves SNS-035.
    // The log's height is the laser's alone: its AIR records carry none while GPS stood in the height box,
    // and the laser's in the three seconds before.
    int laserBefore = 0, noneDuring = 0, others = 0;
    auto length = [&](size_t at) { return size_t(lengths.of[uint8_t(log[at + 2])]); };
    for (size_t at = headerBytes; at + 3 <= log.size() && length(at); at += length(at)) {
      Air a;
      if (uint8_t(log[at + 2]) != AirType || at + 3 + sizeof(a) > log.size()) continue;
      memcpy(&a, log.data() + at + 3, sizeof(a));
      if (a.us > standInFrom && a.us <= standInTo)
        isnan(a.agl) ? noneDuring++ : others++;
      else if (a.us > standInFrom - 3000000 && a.us <= standInFrom)
        fabsf(a.agl - 17.1f) < .01f ? laserBefore++ : others++;
    }
    // Proves part of SNS-122.
    // Its ENV records carry the still air's temperature, not the probe's own, and the humidity, as OAT and RH.
    int airBefore = 0, airDuring = 0, airOthers = 0;
    for (size_t at = headerBytes; at + 3 <= log.size() && length(at); at += length(at)) {
      Env e;
      if (uint8_t(log[at + 2]) != EnvType || at + 3 + sizeof(e) > log.size()) continue;
      memcpy(&e, log.data() + at + 3, sizeof(e));
      if (e.us > standInFrom + 1000000 && e.us <= standInTo)
        e.oatC == 3.5f && e.rhPct == 41.5f ? airDuring++ : airOthers++;
      else if (e.us <= standInFrom)
        e.oatC == airBeforeC && e.rhPct == humidityBefore ? airBefore++ : airOthers++;
    }
    // Each receiver epoch once, by its own time of week (GMS), 200 ms apart without a gap: the two read in
    // one frame both there. The last, without a fix, keeps nothing of the receiver's guesses.
    std::vector<Gps> fixes;
    int skies = 0, skyWrong = 0, gaps = 0;
    uint32_t lastMs = 0;
    for (size_t at = headerBytes; at + 3 <= log.size() && length(at); at += length(at)) {
      uint8_t type = uint8_t(log[at + 2]);
      if (type == GpsType && at + 3 + sizeof(Gps) <= log.size()) {
        fixes.emplace_back();
        memcpy(&fixes.back(), log.data() + at + 3, sizeof(Gps));
        // Up to the switch to the simulator, where the source changes.
        if (fixes.back().us < switchedAt && lastMs) gaps += fixes.back().weekMs - lastMs != 200;
        lastMs = fixes.back().weekMs;
      } else if (type == SkyType && at + 3 + sizeof(Sky) <= log.size()) {
        Sky k;
        memcpy(&k, log.data() + at + 3, sizeof(k));
        if (k.us >= switchedAt) continue;
        skies++;
        bool right = k.gpsView == 1 && k.gpsUsed == 1 && k.galileoView == 1 && k.galileoUsed == 1 &&
                     k.sbasView == 2 && k.sbasUsed == 1 && k.beidouView == 1 && k.beidouUsed == 1 &&
                     k.otherView == 1 && k.otherUsed == 1 &&
                     k.strongest[0] == 45 && k.strongest[1] == 38 && k.strongest[2] == 30 &&
                     k.strongest[3] == 27 && k.flags == 1;
        skyWrong += !right;
      }
    }
    size_t n = fixes.size();
    if (n < 3) fixes.resize(n = 3);
    bool fixed = n > 800 && fixes[n - 2].status == 3 && fixes[n - 2].fix == (3 | 3 << 8) &&
                 fixes[n - 2].week == 2448 && fixes[n - 3].us == fixes[n - 2].us &&
                 fixes[n - 2].lat != fixes[n - 3].lat;
    const Gps& none = fixes.back();
    bool cleared = none.status == 1 && none.fix == 0 && none.lat == 0 && none.lng == 0 && isnan(none.alt) &&
                   isnan(none.hAcc) && isnan(none.vAcc) && isnan(none.speed) && isnan(none.course) &&
                   none.sats == 14 && none.weekMs == fixes[n - 2].weekMs + 200;
    // The week from the UTC date, which counts whole seconds, and the time of week, which does not: 0.4 s
    // into GPS week 2449, the UTC second still reads Saturday 23:59:41 of 2448; and 0.1 s before it, a UTC
    // second rounded up (NAV-PVT's nano is negative then) already reads 2449.
    uint16_t week;
    uint32_t weekMs;
    gpsWeek(2026, 12, 12, 23, 59, 41, week, weekMs);
    bool turned = week == 2448 && gpsWeekOf(2026, 12, 12, 23, 59, 41, 400) == 2449 &&
                  gpsWeekOf(2026, 12, 12, 23, 59, 42, 604799900) == 2448 &&
                  gpsWeekOf(2026, 12, 11, 2, 54, 0, 442440200) == 2448;
    if (!turned) {
      printf("FAIL blackbox GPS week: not taken from the time of week at the week's turn\n");
      failures++;
    }
    if (gaps || !fixed || !cleared || skies < 150 || skyWrong) {
      printf(
          "FAIL blackbox GPS: %zu epochs, %d not 200 ms after the one before, the last fixes right %d, the "
          "one "
          "without a fix cleared %d; %d SKY records, %d wrong\n",
          n, gaps, fixed, cleared, skies, skyWrong);
      failures++;
    }
    bool named = std::string((const char*)header, headerBytes).find("Lux,OAT,RH") != std::string::npos;
    if (!named || airBefore < 20 || airDuring < 2 || airOthers) {
      printf("FAIL blackbox outside air: named %d; ENV records with the air's figures before %d, the changed ones %d, "
             "others %d\n",
             named, airBefore, airDuring, airOthers);
      failures++;
    }
    if (!stoodIn || laserBefore < 25 || noneDuring < 25 || others) {
      printf("FAIL blackbox height: GPS stood in %d; AIR records with the laser's height before %d, with none "
             "during %d, others %d\n",
             stoodIn, laserBefore, noneDuring, others);
      failures++;
    }
  }
  const Summary& s = current;
  bool ok = s.flights == 1 && s.flightSeconds > 100 && s.flightSeconds < 200 && s.maxIasKt >= 178 &&
            s.maxGsKt >= 185 && s.distanceNm > 3.6 && s.distanceNm < 3.9 && s.warnings + s.cautions >= 1 && s.marks == 1 && s.year == 2026 &&
            s.maxAltFt >= 4400 && s.live && !ring.dropped;
  if (!ok) {
    printf("FAIL blackbox summary: flights=%u flight_s=%lu ias=%u gs=%u nm=%.1f warnings=%u cautions=%u marks=%u year=%u alt=%ld dropped=%llu\n",
           s.flights, (unsigned long)s.flightSeconds, s.maxIasKt, s.maxGsKt, s.distanceNm, s.warnings, s.cautions,
           s.marks, s.year, long(s.maxAltFt), (unsigned long long)ring.dropped);
    failures++;
  }
  // The ring keeps whole records when it wraps with no card taking from it, and a stream that
  // falls behind is moved on to the oldest whole record.
  static uint8_t small[2000];
  begin(small, sizeof(small));
  streamStart();
  for (int i = 0; i < 200; i++) text("ring wrap");
  uint64_t at = ring.tail;
  while (at < ring.head) at += lengths.of[small[(at + 2) % sizeof(small)]];
  if (at != ring.head || ring.lost == 0 || ring.stream != ring.tail) {
    printf("FAIL blackbox ring: records do not tile the ring after it wrapped\n");
    failures++;
  }
  // With the card writer behind, records are refused and counted rather than overwritten.
  cardStart();
  for (int i = 0; i < 100; i++) text("card behind");
  if (!ring.dropped || ring.head - ring.card > sizeof(small)) {
    printf("FAIL blackbox ring: the card writer was overrun\n");
    failures++;
  }
  // The stream's line: base64 and CRC-32 as everyone else computes them.
  char line[lineCapacity];
  streamLine(line, 7, reinterpret_cast<const uint8_t*>("Man"), 3);
  if (strcmp(line, "GBX 7 TWFu 51efd138\n") || crc32(reinterpret_cast<const uint8_t*>("123456789"), 9) != 0xCBF43926) {
    printf("FAIL blackbox stream line: %s", line);
    failures++;
  }
  ring = Ring{};
}

// ---- The simulator through its sensors ----------------------------------------------------------
// The panel's loop as panel.ino runs it, for `ms` of simulated time: the model stepped over
// the ground it has, its sensors' reports through the same processing as the cabin's
// (takeReadings), and a frame every 60 ms.
// A fault the simulator's sensors do not have, put on what the attitude sensor's processing made of
// them, before the display reads it. Only the checks set it.
void (*attitudeFault)(uint32_t now) = nullptr;
// What the speaker would say, picked as panel.ino's serviceSound picks it, each phrase taking 1.5 s.
struct Speaker {
  AlertVoice voice;
  uint32_t endsAt = 0;
  std::vector<std::string> said;
  int count(const char* text) const { return int(std::count(said.begin(), said.end(), std::string(text))); }
};
Speaker* listening = nullptr;
float simGpsBiasFt = 0;  // Added to each GPS altitude the receiver reports.
void flySim(uint32_t ms) {
  fixtureReadings = false;
  for (uint32_t t = 0; t < ms; t += 20) {
    hostMillis += 20;
    uint32_t now = millis();
    if (!paused) {
      feedSimGround(now, .02f);
      flight.step(.02f);
    }
    takeReadings(now);
    if (attitudeFault) attitudeFault(now);
    // On each new report, as the receiver would give it: the copy the panel reads is taken every step.
    if (simGpsBiasFt != 0 && simSensors.gps.updated == now) simSensors.gps.altitudeFt += simGpsBiasFt;
    if (simGpsBiasFt != 0) gps.altitudeFt = simSensors.gps.altitudeFt;
    if (t % 60) continue;
    prepareFrame(now);
    if (listening) {
      bool cut;
      if (const char* phrase = listening->voice.update(
              alerts.text, alerts.level, int32_t(listening->endsAt - now) > 0, now, cut, alerts.easing, alerts.carried)) {
        listening->said.push_back(phrase);
        listening->endsAt = now + 1500;
      }
    }
  }
}
int simFailures = 0;
#define SIM_CHECK(cond, ...)                \
  do {                                      \
    if (!(cond)) {                          \
      printf("FAIL simulator: " __VA_ARGS__); \
      printf("\n");                         \
      failures++;                           \
      simFailures++;                        \
    }                                       \
  } while (0)
// The simulator somewhere, its sensors powered up there, in the default air.
void startSim(double latitude, double longitude, float feet, float heading) {
  live = false;
  paused = booting = false;
  page = Instrument;
  alerts = PanelAlerts{};
  staticNotice = StaticNotice{};
  terrainNotice = TerrainNotice{};
  resetNavigation();
  simLatitude = latitude;
  simLongitude = longitude;
  flight.reset(feet);
  flight.heading = heading;
  flight.setWind(250, 10);
  flight.gustiness = FlightModel::lightGusts;
  simSensors.faults = SimFaults{};
  simSensors.begin(millis());
  // Fresh sensors, a fresh heading: the last scene's, carried onto the new gyro as if it had only restarted,
  // was up to 150 degrees off for most of a minute, until the compass and the GPS were found to disagree.
  headingFusion.restart();
  baroSetting = draftBaro = standardBaro;
  baroOffsetFt = 0;
  flight.seaLevelPa = 101325;
}
inline float angleOff(float a, float b) {
  return fabsf(remainderf(a - b, 360));
}
inline float truthTrack() {
  return fmodf(atan2f(flight.groundEast(), flight.groundNorth()) / flight.rad + 360, 360);
}
inline float truthGroundKt() {
  return hypotf(flight.groundEast(), flight.groundNorth()) / flight.knot;
}
// What the display shows against the simulated aircraft's truth, as a real flight would be
// judged against its own: every instrument within what its sensor and processing allow.
void compareWithTruth(const char* when, bool laser) {
  const Shown& s = shown;
  SIM_CHECK(s.att && fabsf(remainderf(s.bank - flight.bank, 360)) < 2.5f && fabsf(s.pitch - flight.pitch) < 2.5f,
            "%s: attitude %.1f/%.1f, truth %.1f/%.1f", when, s.bank, s.pitch, flight.bank, flight.pitch);
  SIM_CHECK(s.hdg && s.headingMagnetic && angleOff(north.shown(flight.heading), s.heading) < 5,
            "%s: heading %.1f (%s), truth %.1f magnetic", when, s.heading, s.hdgTag, north.shown(flight.heading));
  SIM_CHECK(s.ias && fabsf(s.iasKt - flight.ias) < 5, "%s: IAS %.1f, truth %.1f", when, s.iasKt, flight.ias);
  SIM_CHECK(s.alt && fabsf(s.altFt - flight.altitude / flight.foot) < 40, "%s: altitude %.0f, truth %.0f", when,
            s.altFt, flight.altitude / flight.foot);
  SIM_CHECK(s.vs && fabsf(s.vsFpm - flight.vertical * 60 / flight.foot) < 250, "%s: V/S %.0f, truth %.0f", when,
            s.vsFpm, flight.vertical * 60 / flight.foot);
  double metres = directLeg(s.latitude, s.longitude, simLatitudeNow(), simLongitudeNow()).nauticalMiles * 1852;
  SIM_CHECK(s.position && metres < 30, "%s: position %.0f m off", when, metres);
  SIM_CHECK(s.gs && fabsf(s.gsKt - truthGroundKt()) < 2.5f, "%s: ground speed %.1f, truth %.1f", when, s.gsKt,
            truthGroundKt());
  SIM_CHECK(s.trk && angleOff(s.track, truthTrack()) < 3, "%s: track %.1f, truth %.1f", when, s.track, truthTrack());
  if (laser)
    SIM_CHECK(isfinite(s.agl.feet) && fabsf(float(s.agl.feet) - flight.height / flight.foot) < 15,
              "%s: laser height %.0f (%s), truth %.0f", when, s.agl.feet, s.aglWord, flight.height / flight.foot);
}
void simulatorSensorChecks() {
  // The panel's own sensor, on a pod with none: the two together are flown in tests/flights/Faults.h.
  simSensors.podHasGyro = false;
  int before = failures;
  Mount kept = mount;
  mount = Mount{};
  // Over the desktop's flat ground at sea level: settled after power-up, in a light wind.
  flight.ground = 0;
  startSim(43.62, -79.40, 1500, 30);
  // The receiver's first fix comes with its satellites, as a real one's does.
  for (int i = 0; i < 150 && !gps.hasFix(); i++) flySim(20);
  SIM_CHECK(gps.hasFix() && gps.satellites > 0, "first fix: %d, %u satellites", gps.hasFix(), unsigned(gps.satellites));
  flySim(20000);
  compareWithTruth("level", true);
  SIM_CHECK(!alerts.text, "level: alert %s", alerts.text);
  // The wind blows the track off the heading, by what the GPS sees.
  float drift = remainderf(shown.track - flight.heading, 360);
  SIM_CHECK(fabsf(drift) > 2, "level: no drift in a 10 kt crosswind (%.1f)", drift);
  // Proves part of SNS-038.
  // The wind arrow, drawn: the way the air goes (from 250, so toward 070 true) off the nose, not off north.
  auto windAcrossNose = [&](const char* when) {
    windShownAngle = NAN;
    drawPage();
    float want = remainderf(70 - flight.heading, 360);
    SIM_CHECK(angleOff(windShownAngle, want) < 12,
              "%s: the wind arrow is %.0f off the nose, the wind blows %.0f off it", when,
              windShownAngle, want);
    return windShownAngle;
  };
  float headingLevel = flight.heading, arrowLevel = windAcrossNose("level");
  // And whole on the heading strip: its speed on the scale at the bearing it comes from, moving with the scale,
  // held at the nearer end past the strip's reach (here, from behind on the left).
  auto windOnStrip = [&](const char* when) {
    bool pegged;
    float x = stripWindX(shown, pegged);
    float from = remainderf(windShownAngle + 180, 360);
    float want = CX + fmaxf(-stripReach, fminf(stripReach, from)) * HPD;
    SIM_CHECK(isfinite(x) && fabsf(x - want) < .5f && pegged == (fabsf(from) > stripReach),
              "%s: the wind's speed on the strip at %.0f, from %.0f off the nose", when, x, from);
  };
  windOnStrip("level");
  // And written as its two parts, under the wings: the headwind and the crosswind of the wind the panel has
  // learned, off the aircraft's true heading, each to a knot. A headwind is positive, a crosswind blowing to the
  // right positive. (The wind learned is still short of the 10 kt here: its direction is what the arrow checks.)
  {
    const PositionKeeper& k = positionKeeper;
    float off = (atan2f(k.windEastKt, k.windNorthKt) / 0.0174532925f - flight.heading) * 0.0174532925f;
    float head = -k.windKt() * cosf(off), cross = k.windKt() * sinf(off);
    SIM_CHECK(labs(windHeadKt() - lroundf(head)) <= 1 && labs(windCrossKt() - lroundf(cross)) <= 1,
              "level: headwind %ld and crosswind %ld written, the wind learned gives %.1f and %.1f", windHeadKt(),
              windCrossKt(), head, cross);
  }

  // Proves part of SNS-001.
  // A 30 degree banked turn: the attitude filter keeps the bank against the turn's pull, and the
  // turn rate and load are the aircraft's.
  flight.commandBank = 30;
  flySim(15000);
  compareWithTruth("turning", true);
  SIM_CHECK(shown.turn && fabsf(shown.turnRate - flight.turn) < .6f, "turning: rate %.2f, truth %.2f", shown.turnRate,
            flight.turn);
  SIM_CHECK(fabsf(shown.g - flight.load) < .1f, "turning: load %.2f, truth %.2f", shown.g, flight.load);
  flight.commandBank = 0;
  flySim(10000);
  compareWithTruth("rolled out", true);
  // Proves part of SNS-038.
  // A quarter turn on, the arrow has turned with the aircraft, the other way round the nose.
  {
    float turned = remainderf(flight.heading - headingLevel, 360),
        swung = remainderf(arrowLevel - windAcrossNose("rolled out"), 360);
    windOnStrip("rolled out");
    SIM_CHECK(fabsf(turned) > 60 && angleOff(swung, turned) < 10, "rolled out: turned %.0f, the wind arrow swung %.0f",
              turned,
              swung);
  }

  // Proves part of SNS-104.
  // Speed changing along the nose: a zoom climb losing it, then a held dive gaining it. The
  // attitude filter must take the change of speed out of what it feels, or it reads the dive
  // ten degrees shallower than it is.
  float cruise = flight.throttle, worstPitch = 0;
  auto holdPitch = [&](float pitch, float throttle, uint32_t ms) {
    flight.commandPitch = pitch;
    flight.throttle = throttle;
    flySim(3000);  // Into it.
    for (uint32_t t = 3000; t < ms; t += 500) {
      flySim(500);
      worstPitch = fmaxf(worstPitch, fabsf(shown.pitch - flight.pitch));
    }
  };
  holdPitch(15, 1, 12000);
  SIM_CHECK(worstPitch < 2.5f, "zoom climb: pitch off by %.1f", worstPitch);
  worstPitch = 0;
  holdPitch(-20, cruise, 12000);
  SIM_CHECK(worstPitch < 2.5f, "held dive: pitch off by %.1f", worstPitch);
  flight.commandPitch = 0;
  flySim(10000);
  // Proves part of SNS-025.
  // Two working static sensors through turns, a zoom climb and a dive never disagree.
  SIM_CHECK(!staticNotice.since && !staticNotice.showing, "working sensors: ALT DISAGREE (%u ms)",
            unsigned(staticNotice.since));

  // The panel fitted a quarter turn round, with that mount set: it reads the same.
  mount.edge = 1;
  flySim(8000);
  compareWithTruth("mounted turned", true);
  mount = Mount{};
  flySim(6000);

  // Each fault, then put right. What the display does is what it would do in the air.
  SimFaults& f = simSensors.faults;
  // Proves SNS-090.
  // The laser still ranging and no attitude to correct it by: the height box says INOP, where it said LIVE.
  SIM_CHECK(!strcmp(shown.aglWord, "LIVE") && isfinite(shown.agl.feet), "before the faults: the height box says %s",
            shown.aglWord);
  f.attitude = true;
  flySim(1200);
  SIM_CHECK(!shown.att, "attitude sensor silent: attitude still shown");
  SIM_CHECK(!strcmp(shown.aglWord, "INOP") && !isfinite(shown.agl.feet) && shown.ias,
            "attitude sensor silent: the height box says %s, height %.0f", shown.aglWord, shown.agl.feet);
  f.attitude = false;
  flySim(6000);
  SIM_CHECK(shown.att && fabsf(shown.bank - flight.bank) < 2.5f, "attitude sensor back: %.1f, truth %.1f", shown.bank,
            flight.bank);

  f.pitot = true;
  flySim(25000);
  SIM_CHECK(!shown.ias || shown.iasKt < 30, "pitot iced: IAS still %.0f with %.0f flown", shown.iasKt, flight.ias);
  f.pitot = false;
  flySim(4000);
  SIM_CHECK(shown.ias && fabsf(shown.iasKt - flight.ias) < 5, "pitot clear: IAS %.0f, truth %.0f", shown.iasKt, flight.ias);

  // Proves part of SNS-025.
  // A blocked static port still answers, with the pressure it had: an altimeter on it stops.
  float throttle = flight.throttle, from = flight.altitude / flight.foot;
  f.podStatic = true;
  flight.throttle = 1;
  flight.commandPitch = 8;
  // Proves ALR-082.
  // Proves part of ALR-020, SNS-105.
  // The cabin sensor goes on climbing: the two part, and ALT DISAGREE is said once and stays on the tape.
  uint32_t blockedAt = millis(), saidAfter = 0;
  int sided = 0;
  for (int i = 0; i < 60; i++) {
    flySim(500);
    if (!saidAfter && alerts.text && !strcmp(alerts.text, "ALT DISAGREE")) saidAfter = millis() - blockedAt;
    // Proves part of ALR-083.
    // Once GPS altitude has sided with the cabin's sensor, the line under the caution says so.
    if (alerts.text && !strcmp(alerts.text, "ALT DISAGREE") && staticVote.podStuck) {
      const char* line = alertDetail();
      sided++;
      SIM_CHECK(line && !strcmp(line, "GPS sides with the cabin " DOT " cabin static in use"),
                "pod static blocked: ALT DISAGREE's line is %s", line ? line : "none");
    }
  }
  SIM_CHECK(sided, "pod static blocked: GPS never sided with the cabin while ALT DISAGREE was up");
  SIM_CHECK(saidAfter && saidAfter < 20000, "pod static blocked: ALT DISAGREE after %u ms", unsigned(saidAfter));
  SIM_CHECK(staticNotice.showing, "pod static blocked: the tape no longer says ALT DISAGREE");
  float frozen = shown.altFt, truth = flight.altitude / flight.foot;
  printf("simulator: pod static blocked, climbed %.0f to %.0f ft; altimeter %.0f on %s; ALT DISAGREE after %.1f s\n", from,
         truth, frozen, altitudeSourceLabel(altitudeSource), saidAfter * .001f);
  SIM_CHECK(truth - from > 250 && (altitudeSource != AltitudeSource::Static || fabsf(frozen - from) < 60),
            "pod static blocked: the altimeter moved with a blocked port (%.0f)", frozen);
  f.podStatic = false;
  flight.throttle = throttle;
  flight.commandPitch = 0;
  flySim(8000);
  SIM_CHECK(shown.alt && fabsf(shown.altFt - flight.altitude / flight.foot) < 40, "pod static clear: altitude %.0f, truth %.0f",
            shown.altFt, flight.altitude / flight.foot);
  SIM_CHECK(!staticNotice.showing, "pod static clear: ALT DISAGREE still on the tape");

  f.link = true;
  flySim(4000);
  // Proves SNS-040.
  // The feed interrupted: POD LOST on the speed tape and in the height box.
  SIM_CHECK(!strcmp(iasState, "POD LOST") && !strcmp(shown.aglWord, "POD LOST"),
            "pod link down: the tape says %s, the box %s",
            iasState, shown.aglWord);
  SIM_CHECK(!shown.ias && altitudeSource == AltitudeSource::Cabin && !isfinite(shown.agl.feet),
            "pod link down: IAS %d, altitude source %d, laser %.0f", shown.ias, int(altitudeSource), shown.agl.feet);
  SIM_CHECK(shown.alt && fabsf(shown.altFt - flight.altitude / flight.foot) < 60, "pod link down: cabin altitude %.0f, truth %.0f",
            shown.altFt, flight.altitude / flight.foot);
  f.link = false;
  flySim(8000);
  SIM_CHECK(shown.ias && altitudeSource == AltitudeSource::Static, "pod link back: IAS %d, altitude source %d", shown.ias,
            int(altitudeSource));

  f.laser = true;
  flySim(3000);
  SIM_CHECK(!isfinite(shown.agl.feet), "laser silent: height %.0f still shown", shown.agl.feet);
  // Proves SNS-090.
  // No range from a laser the pod has: INOP, and the airspeed from the same pod still shown.
  SIM_CHECK(!strcmp(shown.aglWord, "INOP") && shown.ias, "laser silent: the height box says %s", shown.aglWord);
  f.laser = false;
  flySim(3000);

  f.gps = true;
  flySim(5000);
  SIM_CHECK(!shown.position && shown.placeSource == PositionSource::DeadReckoning, "GPS silent: position %d from source %d",
            shown.position, int(shown.placeSource));
  f.gps = false;
  flySim(4000);
  SIM_CHECK(shown.position && shown.placeSource == PositionSource::Gps, "GPS back: position %d", shown.position);

  f.jammed = true;
  flySim(6000);
  SIM_CHECK(gps.jammed() && !shown.position, "GPS jammed: jammed %d, position %d", gps.jammed(), shown.position);
  printf("simulator: jammed, the panel says %s\n", alerts.text ? alerts.text : "nothing");
  // Proves part of ALR-088.
  // Its line: what the receiver reports, and what the position has become.
  {
    const char* line = alerts.text && !strcmp(alerts.text, "GPS INTERFERENCE") ? alertDetail() : nullptr;
    SIM_CHECK(line && !strcmp(line, "Jamming indicated " DOT " dead reckoning"), "GPS jammed: the line is %s",
              line ? line : "none");
  }
  f.jammed = false;
  flySim(6000);
  SIM_CHECK(shown.position && !gps.jammed(), "GPS clear: position %d", shown.position);

  // To the cabin's sensors and back: the altitude, its slope and what was learned of the simulated
  // cabin sensor start again, or the first frame reads the change of place as a dive.
  SIM_CHECK(isfinite(verticalSpeed.fpm) && altitudeFeed.handover.learned, "before the switch: V/S %.0f, learned %d",
            verticalSpeed.fpm, altitudeFeed.handover.learned);
  SIM_CHECK(positionKeeper.windKnown() && fabsf(positionKeeper.windKt() - 10) < 3, "before the switch: wind %.1f kt",
            positionKeeper.windKt());
  RememberedFix rememberedBefore = lastFix;
  SIM_CHECK(gps.hasFix(), "before the switch: the simulated receiver has a fix %d", gps.hasFix());
  act(UseLive, 0);
  // Nor is the simulator's place remembered as the aircraft's: the last known position is the cabin
  // receiver's, as it was.
  {
    bool cabinFix = cabinGps.hasFix();
    double wantLatitude = cabinFix ? cabinGps.latitude : rememberedBefore.latitude;
    double wantLongitude = cabinFix ? cabinGps.longitude : rememberedBefore.longitude;
    SIM_CHECK(lastFix.known == (cabinFix || rememberedBefore.known) &&
                (!lastFix.known || (lastFix.latitude == wantLatitude && lastFix.longitude == wantLongitude)),
              "to live: last known position %.4f %.4f (known %d), the cabin's was %.4f %.4f (known %d)", lastFix.latitude,
              lastFix.longitude, lastFix.known, wantLatitude, wantLongitude, cabinFix || rememberedBefore.known);
  }
  SIM_CHECK(!isfinite(verticalSpeed.fpm) && !isfinite(altitudeTape.value) && !altitudeFeed.handover.learned,
            "to live: V/S %.0f, tape %.0f, learned %d", verticalSpeed.fpm, altitudeTape.value, altitudeFeed.handover.learned);
  // Nor does the simulator's wind, place or flight: standing on the bench, the panel showed its 10 kt wind.
  SIM_CHECK(!positionKeeper.windKnown() && positionKeeper.source != PositionSource::DeadReckoning,
            "to live: wind %d, source %d", positionKeeper.windKnown(), int(positionKeeper.source));
  act(UseSim, 0);
  flySim(6000);
  SIM_CHECK(shown.alt && shown.vs && fabsf(shown.vsFpm - flight.vertical * 60 / flight.foot) < 250, "back to the simulator: V/S %.0f",
            shown.vsFpm);

  // Into the ground: wings level, nose down, power on. On the way, GPS height over the terrain's ground
  // under the fix (sea level here, as a card would give it) against the descent rate raises Mode 1's
  // SINK RATE or PULL UP before the ground. Then the simulator ends it.
  groundUnderFix.ground = 0;
  terrain::front = &groundUnderFix;
  // Proves ALR-101.
  // Proves part of ALR-148.
  // First a gentle descent through 500 ft over that ground: the "500" is called once, and nothing lower.
  float trimThrottle = flight.throttle;
  flight.commandPitch = -5;
  flight.throttle = .3f;
  int fiveHundred = 0, lower = 0, calledWas = -1;
  for (int i = 0; i < 600 && flight.height / flight.foot > 420; i++) {
    groundUnderFix.at = millis();
    flySim(200);
    if (alerts.heightCall == 500 && calledWas != 500) {
      fiveHundred++;
      // Proves ALR-102.
      // Off any runway, its line says what the height is over.
      const char* line = alerts.text && !strcmp(alerts.text, "500 FT") ? alertDetail() : nullptr;
      SIM_CHECK(line && !strcmp(line, "GPS height over the ground"), "descending through 500 ft: the line is %s",
                line ? line : "none");
    }
    if (alerts.heightCall >= 0 && alerts.heightCall != 500) lower++;
    calledWas = alerts.heightCall;
  }
  SIM_CHECK(fiveHundred == 1 && !lower, "descending through 500 ft: called %d times, lower calls %d", fiveHundred, lower);
  flight.throttle = trimThrottle;
  flight.commandPitch = -15;
  const char* mode1 = nullptr;
  float mode1Ft = NAN, mode1Fpm = NAN;
  int pullUps = 0;
  for (int i = 0; i < 300 && !flight.crashed; i++) {
    groundUnderFix.at = millis();
    flySim(200);
    if (alerts.heightCall >= 0 && alerts.heightCall != 500) lower++;
    if (!mode1 && alerts.text && (!strcmp(alerts.text, "SINK RATE") || !strcmp(alerts.text, "PULL UP")))
      mode1 = alerts.text, mode1Ft = flight.height / flight.foot, mode1Fpm = -flight.vertical * 60 / flight.foot;
    // Proves ALR-178.
    // PULL UP, as the sink rate raises it, has no line.
    if (alerts.text && !strcmp(alerts.text, "PULL UP")) {
      pullUps++;
      SIM_CHECK(!alertDetail(), "into the ground: PULL UP has a line, %s", alertDetail());
    }
  }
  printf("simulator: into the ground, %s at %.0f ft over it, sinking %.0f fpm\n", mode1 ? mode1 : "nothing", mode1Ft,
         mode1Fpm);
  SIM_CHECK(mode1 && mode1Ft > 100 && !lower, "into the ground: Mode 1 %s at %.0f ft, lower calls %d", mode1 ? mode1 : "none",
            mode1Ft, lower);
  SIM_CHECK(pullUps, "into the ground: PULL UP never came");
  // Proves ALR-031.
  // Proves part of ALR-150.
  flySim(1000);
  terrain::front = nullptr;
  SIM_CHECK(flight.crashed && alerts.text && !strcmp(alerts.text, "GROUND CONTACT"), "into the ground: crashed %d, alert %s",
            flight.crashed, alerts.text ? alerts.text : "none");
  // Proves ALR-030.
  SIM_CHECK(!alertDetail(), "into the ground: GROUND CONTACT has a line, %s", alertDetail());
  // The way on from it. The menu opens and stays open under it: every other warning shuts it, and this one stays
  // until the simulator is started again, so the Simulator page's restart was out of reach. And the banner offers
  // the restart itself.
  page = Instrument;
  paint();
  tap(menuCellX, barY);
  flySim(1000);
  SIM_CHECK(menu.open && flight.crashed, "into the ground: the menu under GROUND CONTACT is %s", menu.open ? "open" : "shut");
  menu.open = false;
  show();
  save("simulator-ground-contact");
  press(LowReset);
  flySim(200);
  SIM_CHECK(!flight.crashed && !flight.wheels && fabsf(flight.height / flight.foot - 650) < 60,
            "into the ground: RESTART AT 650 FT left it crashed %d, %.0f ft over the ground", flight.crashed,
            flight.height / flight.foot);
  // Proves part of SNS-038.
  // Into the wind, from 16 degrees left of the nose: its speed stands on the strip's scale there, not held at an
  // end, and the headwind is under the left wing, its arrow down.
  startSim(43.62, -79.40, 1500, 266);
  for (int i = 0; i < 150 && !gps.hasFix(); i++) flySim(20);
  flySim(20000);
  // A second of frames, as the panel draws them, for the wind to fade in: it steps only with a frame.
  for (int i = 0; i < 5; i++) {
    flySim(200);
    show();
  }
  windOnStrip("into the wind");
  {
    bool pegged;
    float x = stripWindX(shown, pegged);
    SIM_CHECK(!pegged && x < CX - 60 && windHeadKt() > 0, "into the wind: on the strip at %.0f, pegged %d, headwind %ld",
              x, pegged, windHeadKt());
  }
  save("flight-wind-ahead");
  // Proves SNS-182.
  // With the simulator flying, Systems and the Sensor pod page show its pod, the one the instruments read:
  // an MK1-B by its own account, its cell read. Not the paired pod, and without the key that forgets that one.
  {
    Page pageWas = page;
    Tab tabWas = tab;
    int rowWas = systemRow;
    assert(!live && &shownPod() == &simSensors.pod);
    page = Settings, tab = PodTab;
    paint();
    std::vector<std::string> seen = textsDrawn();
    assert(std::count(seen.begin(), seen.end(), "Simulated pod") == 1 && targetFor(ForgetPod, -1) < 0);
    assert(rowValue(seen, "Pod battery") == "Good" && rowValue(seen, "Protocol") == "v8");
    save("settings-pod-simulated");
    tab = SystemsTab, systemRow = podPowerRow;
    paint();
    seen = textsDrawn();
    assert(rowValue(seen, "Cell") == "3.90 V" && rowValue(seen, "Laser switch") == "On");
    systemRow = pitotRow;
    paint();
    seen = textsDrawn();
    assert(std::count(seen.begin(), seen.end(), "MS5525DSO " DOT " pitot, the whole range") == 1);
    save("settings-systems-airspeed-simulated");
    page = pageWas, tab = tabWas, systemRow = rowWas;
    paint();
  }
  mount = kept;
  fixtureReadings = true;
  if (failures == before) puts("Simulator: its sensors, through the panel's processing, read as the aircraft flies.");
}

// The attitude against GPS velocity alone (GpsAttitude.h), flown through the simulator's sensors:
// never apart through a flight with turns, climbs and descents in a strong wind and rough air, and
// ATT DISAGREE for a roll that freezes or drifts in a turn, or a filter left without its speed.
// Never on the ground, and never without the GPS.
float frozenBank = 0, bankDrift = 0;  // Degrees, degrees a second: what the faults below do.
uint32_t driftFrom = 0;
void freezeRoll(uint32_t) { cabin.bank = frozenBank; }
void driftRoll(uint32_t now) { cabin.bank -= fminf(20, bankDrift * (now - driftFrom) * .001f); }
void withholdSpeed(uint32_t now) { simSensors.imu.setSpeed(0, now); }
void attitudeCrossCheck() {
  int before = failures;
  Mount kept = mount;
  mount = Mount{};
  flight.ground = 0;
  simSensors.podHasGyro = false;
  startSim(43.62, -79.40, 3000, 30);
  flight.setWind(250, 35);
  flight.gustiness = 2;  // Moderate: three times the simulator's usual.
  gpsAttitude.reset();
  for (int i = 0; i < 150 && !gps.hasFix(); i++) flySim(20);
  flySim(15000);
  SIM_CHECK(positionKeeper.flying && gpsAttitude.checking, "cross-check: not checking in flight (flying %d)",
            positionKeeper.flying);
  // A flight: rate-one and 45 degree turns, quick reversals, a climbing and a descending turn, and the
  // simulator paused in a bank, which the ball shows as a slip. Each step for `ms`, sampled every 60 ms.
  float worstBank = 0, worstPitch = -99;
  uint32_t checkedMs = 0, flownMs = 0;
  bool apart = false;
  // `judged`: whether to count its errors. The pause is not: no aircraft stops turning in an instant,
  // so the GPS side takes a second or two to follow it, and only ATT DISAGREE is looked for.
  auto fly = [&](float bank, float pitch, float throttle, uint32_t ms, bool judged = true) {
    flight.commandBank = bank;
    flight.commandPitch = pitch;
    flight.throttle = throttle;
    for (uint32_t t = 0; t < ms; t += 60) {
      flySim(60);
      flownMs += 60;
      if (!gpsAttitude.checking) continue;
      checkedMs += 60;
      float bankError = gpsAttitude.bankError;
      if (judged && isfinite(bankError)) worstBank = fmaxf(worstBank, fabsf(bankError));
      if (judged) worstPitch = fmaxf(worstPitch, gpsAttitude.pitchError);
      apart = apart || gpsAttitude.disagree || (alerts.text && !strcmp(alerts.text, "ATT DISAGREE"));
    }
  };
  float cruise = flight.throttle;
  fly(15, 0, cruise, 60000);   // Rate one, right, half way round.
  fly(0, 0, cruise, 15000);
  // Steep, left, with power added as a pilot adds it: at cruise power the aircraft lost 21 kt in 36 s and was
  // still slowing, and with the gusts rocking the wings it stalled.
  fly(-45, 4, 1, 40000);
  fly(0, 0, cruise, 10000);
  for (int i = 0; i < 4; i++) fly(i % 2 ? -30 : 30, 0, cruise, 6000);  // Reversals.
  fly(0, 0, cruise, 10000);
  // A climbing turn. At 10 degrees nose up in the 20 degree bank the aircraft slowed to 77 kt in 40 s and was
  // still slowing; with the gusts rocking the nose it stalled, and the scene is not about the stall.
  fly(20, 8, 1, 40000);
  fly(0, 0, cruise, 10000);
  // A descending one, power off, the nose lowered over a few seconds: pushed to 8 degrees down in under a
  // second as the wings rolled, the load fell to 0.2 g, the path hardly turned, and the GPS's bank read 20
  // degrees short of the wings' for a moment, as it would in the aircraft.
  fly(-25, -4, 0, 3000);
  fly(-25, -8, 0, 37000);
  fly(0, 0, cruise, 15000);
  fly(45, 4, 1, 20000);
  paused = true;  // Held in the bank, the path straight: the ball says by how much.
  fly(45, 4, 1, 12000, false);
  paused = false;
  fly(45, 4, 1, 5000, false);
  fly(0, 0, cruise, 15000);
  printf("simulator: GPS cross-check over %.0f s in a 35 kt wind and rough air, checked %.0f%% of it; bank within "
         "%.1f, pitch %.1f inside its band\n", flownMs * .001f, 100. * checkedMs / flownMs, worstBank, -worstPitch);
  SIM_CHECK(!apart, "cross-check: ATT DISAGREE in a normal flight (worst bank %.1f, pitch %.1f)", worstBank, worstPitch);
  SIM_CHECK(checkedMs > flownMs * 8 / 10, "cross-check: checked only %u of %u ms", unsigned(checkedMs), unsigned(flownMs));
  SIM_CHECK(worstBank < GpsAttitude::bankTogether, "cross-check: bank %.1f from the GPS's in a normal flight", worstBank);

  // Proves ALR-062.
  // Faults, each in a turn: how long until ATT DISAGREE is said.
  auto caught = [&](void (*fault)(uint32_t), float bank, uint32_t limitMs) {
    gpsAttitude.reset();
    alerts = PanelAlerts{};
    flight.commandBank = 0;
    flySim(15000);
    attitudeFault = fault;
    driftFrom = millis();
    flight.commandBank = bank;
    uint32_t from = millis(), said = 0;
    while (!said && millis() - from < limitMs) {
      flySim(100);
      if (alerts.text && !strcmp(alerts.text, "ATT DISAGREE")) said = millis() - from;
    }
    attitudeFault = nullptr;
    return said;
  };
  // Proves part of SNS-010.
  frozenBank = 0;  // Frozen as the turn starts.
  uint32_t frozen = caught(freezeRoll, 30, 30000);
  SIM_CHECK(frozen && gpsAttitude.disagree, "cross-check: roll frozen level in a 30 deg turn, no ATT DISAGREE");
  // Proves ALR-063.
  attitudeFault = freezeRoll;  // The display as the pilot sees it: wings level, the chip and the caution.
  flySim(800);                 // The line under the caution has faded in: the bank GPS gives.
  {
    const char* why = alerts.text && !strcmp(alerts.text, "ATT DISAGREE") ? alertDetail() : nullptr;
    SIM_CHECK(why && strstr(why, "GPS says") && strstr(why, "bank"), "ATT DISAGREE's line: %s", why ? why : "none");
  }
  drawPage();
  save("sim-att-disagree");
  attitudeFault = nullptr;
  // Proves part of SNS-011.
  // Put right, rolled out: the chip goes after 3 s of agreeing.
  flight.commandBank = 0;
  flySim(8000);
  SIM_CHECK(!gpsAttitude.disagree, "cross-check: ATT DISAGREE stays with the attitude put right");
  bankDrift = 1;  // A degree a second, toward level, to 20.
  uint32_t drift = caught(driftRoll, 30, 60000);
  SIM_CHECK(drift, "cross-check: roll drifting toward level in a 30 deg turn, no ATT DISAGREE");
  // The cabin filter with no speed to take the turn out of the accelerometer: the wings level in a
  // long shallow turn, as the BNO085's own fusion does.
  uint32_t level = caught(withholdSpeed, 20, 180000);
  SIM_CHECK(level, "cross-check: filter without its speed in a 20 deg turn, no ATT DISAGREE");
  printf("simulator: ATT DISAGREE %.1f s into a turn with the roll frozen level, %.1f s with it drifting a degree a "
         "second, %.1f s with the filter levelling the wings\n", frozen * .001f, drift * .001f, level * .001f);
  flight.commandBank = 0;
  flySim(15000);

  // Proves ALR-147.
  // Tumbled: the roll stuck at 70 degrees in level flight. Its own ROLL warning comes first, until GPS
  // velocity says it is wrong; from then on ATT DISAGREE is said and nothing the bad attitude would ask
  // for is, through and after ATT DISAGREE's 8 s.
  frozenBank = 70;
  uint32_t tumbled = caught(freezeRoll, 0, 20000);
  SIM_CHECK(tumbled && gpsAttitude.disagree, "cross-check: roll stuck at 70 deg in level flight, no ATT DISAGREE");
  attitudeFault = freezeRoll;
  const char* misled = nullptr;
  for (int i = 0; i < 200 && !misled; i++) {
    flySim(100);
    for (const char* each : {"ROLL LEFT", "ROLL RIGHT", "PITCH UP", "PITCH DOWN", "UNUSUAL ATTITUDE", "BANK ANGLE",
                             "PITCH HIGH", "PITCH LOW"})
      if (alerts.text && !strcmp(alerts.text, each)) misled = each;
  }
  SIM_CHECK(!misled, "cross-check: %s from an attitude GPS velocity disagrees with", misled);
  attitudeFault = nullptr;
  frozenBank = 0;
  flySim(10000);
  SIM_CHECK(!gpsAttitude.disagree, "cross-check: ATT DISAGREE stays after the stuck roll is put right");

  // Proves part of SNS-012.
  // Without the GPS, the same frozen roll says nothing.
  simSensors.faults.gps = true;
  flySim(3000);
  SIM_CHECK(!caught(freezeRoll, 30, 20000) && !gpsAttitude.checking, "cross-check: ATT DISAGREE without the GPS");
  simSensors.faults.gps = false;
  flight.commandBank = 0;
  flySim(10000);
  // Proves part of SNS-012.
  // On the ground, landed and stopped, nor does it: the panel tilted on the ramp.
  flight.setWind(250, 10);
  flight.reset(0);
  flight.throttle = 0;
  flySim(60000);
  frozenBank = 20;
  SIM_CHECK(flight.wheels && !positionKeeper.flying && !caught(freezeRoll, 0, 20000) && !gpsAttitude.checking,
            "cross-check: ATT DISAGREE on the ground (wheels %d, flying %d)", flight.wheels, positionKeeper.flying);
  frozenBank = 0;
  mount = kept;
  fixtureReadings = true;
  if (failures == before) puts("Simulator: the attitude agrees with GPS velocity in flight, and a failed one does not.");
}

// ---- Terrain alerting that cannot work --------------------------------------------------------
// The simulator in flight with a terrain store that is all sea at sea level, read at once: the
// look-ahead answers. What stops it is told in the air, once, and kept on the display; on the ground
// nothing is.
void terrainNoticeChecks() {
  int before = failures;
  Mount kept = mount;
  mount = Mount{};
  flight.ground = 0;
  Speaker speaker;
  listening = &speaker;
  auto said = [&](const char* text) { return speaker.count(text); };
  auto terrainSaid = [&] { return said("TERRAIN N/A") + said("TERRAIN FAIL") + said("TERRAIN AVAILABLE"); };
  auto chip = [] {
    return terrainNotice.state == TerrainNotice::Failed        ? "TERRAIN FAIL"
           : terrainNotice.state == TerrainNotice::Unavailable ? "TERRAIN N/A"
                                                               : "none";
  };

  // Parked without a store, for a minute: nothing is said or shown.
  startSim(43.62, -79.40, 0, 30);
  flight.wheels = true;
  flight.altitude = flight.height = flight.forward = flight.vertical = flight.throttle = 0;
  flight.setWind(250, 0);
  flySim(60000);
  SIM_CHECK(airGroundState.state == AirGround::Ground && !terrainSaid() && terrainNotice.state == TerrainNotice::Available,
            "parked without a store: %s, %d said", chip(), terrainSaid());

  // In the air with the store: it works, and nothing is said.
  terrain::fetch = [](terrain::Chunk* c) { terrain::settle(c, false); };
  startSim(43.62, -79.40, 1500, 30);
  for (int i = 0; i < 150 && !gps.hasFix(); i++) flySim(20);
  flySim(20000);
  SIM_CHECK(airGroundState.state == AirGround::Airborne && !terrainSaid() && terrainNotice.state == TerrainNotice::Available,
            "cruise with a store: airborne %d, %s, %d said", airGroundState.state == AirGround::Airborne, chip(), terrainSaid());

  // More masts in reach than the 32 the look-ahead keeps: it keeps the nearest. 39 towers stand 3 km off to
  // either side, abeam and just behind, and one stands in the path 2.5 km ahead. The store is in order of
  // latitude, and the one in the path is the last of them: with the first 32 met kept, it was never looked at.
  {
    double latitude = simLatitudeNow(), longitude = simLongitudeNow();
    float track = truthTrack(), rad = flight.rad, perDegree = 111320;
    auto at = [&](float along, float across, int topFt) {
      float north = along * cosf(track * rad) - across * sinf(track * rad);
      float east = along * sinf(track * rad) + across * cosf(track * rad);
      terrain::Obstacle o{};
      o.latitude = float(latitude + north / perDegree);
      o.longitude = float(longitude + east / (perDegree * cos(latitude * rad)));
      o.top = uint16_t(topFt);
      o.height = 500;
      return o;
    };
    std::vector<terrain::Obstacle> towers;
    for (int i = 0; i < 39; i++) towers.push_back(at(-900 + i * 20, i % 2 ? 3000 : -3000, 2500));
    towers.push_back(at(2500, 0, 2500));
    const terrain::Obstacle inPath = towers.back();
    std::sort(towers.begin(), towers.end(),
              [](const terrain::Obstacle& a, const terrain::Obstacle& b) { return a.latitude < b.latitude; });
    assert(towers.back().latitude == inPath.latitude && towers.back().longitude == inPath.longitude);
    float altitude = float(flight.altitude), speed = 60;
    auto look = [&] { return terrain::lookAhead(latitude, longitude, altitude, track, 0, speed, 0, nullptr, 0); };
    terrain::Obstacles* before = terrain::obstacleSet;
    terrain::Ahead clear = look();
    SIM_CHECK(clear.known && !isfinite(clear.cautionS), "over the lake with no towers: known %d, caution in %.0f s",
              clear.known, clear.cautionS);
    terrain::Obstacles all{towers.data(), unsigned(towers.size())}, sides{towers.data(), unsigned(towers.size() - 1)};
    terrain::obstacleSet = &sides;
    terrain::Ahead beside = look();
    SIM_CHECK(beside.known && !isfinite(beside.cautionS), "39 towers 3 km to the sides: caution in %.0f s", beside.cautionS);
    terrain::obstacleSet = &all;
    terrain::Ahead ahead = look();
    SIM_CHECK(ahead.known && ahead.obstacle && ahead.cautionS < 60,
              "40 towers, the last in the store's order in the path: obstacle %d, caution in %.0f s", ahead.obstacle,
              ahead.cautionS);
    // And only those whose tops could matter are counted among the 32: 40 masts 300 ft tall right ahead,
    // 1,200 ft under the aircraft, take none of the room.
    std::vector<terrain::Obstacle> low;
    for (int i = 0; i < 40; i++) low.push_back(at(200 + i * 20, i % 2 ? 150 : -150, 300));
    low.push_back(inPath);
    std::sort(low.begin(), low.end(),
              [](const terrain::Obstacle& a, const terrain::Obstacle& b) { return a.latitude < b.latitude; });
    terrain::Obstacles under{low.data(), unsigned(low.size())};
    terrain::obstacleSet = &under;
    terrain::Ahead over = look();
    SIM_CHECK(over.known && over.obstacle && over.cautionS < 60,
              "40 low masts nearer than the tower in the path: obstacle %d, caution in %.0f s", over.obstacle,
              over.cautionS);
    terrain::obstacleSet = before;
  }

  // Proves ALR-093, ALR-094.
  // Proves part of ALR-019.
  // Jammed: GPS INTERFERENCE and GPS LOST take the first seconds, and TERRAIN N/A is still heard after
  // them, once, and stays on the display.
  speaker.said.clear();
  simSensors.faults.jammed = true;
  bool banner = false;
  for (int i = 0; i < 60; i++) {
    flySim(500);
    if (!banner && alerts.text && !strcmp(alerts.text, "TERRAIN N/A")) {
      banner = true;
      flySim(800);  // Its line under it has faded in.
      assert(alerts.text && !strcmp(alerts.text, "TERRAIN N/A"));
      const char* why = alertDetail();
      // At 1,500 ft the laser reaches the ground: its closure stands in, and the line says so.
      assert(why && !strcmp(why, "No GPS position or track " DOT " laser below"));
      drawPage();
      save("terrain-unavailable-said");
    }
  }
  auto firstOf = [&](const char* text) {
    return int(std::find(speaker.said.begin(), speaker.said.end(), std::string(text)) - speaker.said.begin());
  };
  SIM_CHECK(said("TERRAIN N/A") == 1 && said("GPS LOST") + said("GPS INTERFERENCE") >= 1 &&
                firstOf("TERRAIN N/A") > std::min(firstOf("GPS LOST"), firstOf("GPS INTERFERENCE")),
            "jammed: TERRAIN N/A said %d times, GPS LOST %d, GPS INTERFERENCE %d", said("TERRAIN N/A"), said("GPS LOST"),
            said("GPS INTERFERENCE"));
  SIM_CHECK(terrainNotice.state == TerrainNotice::Unavailable && !alerts.text, "jammed, 30 s on: tag %s, alert %s", chip(),
            alerts.text ? alerts.text : "none");
  drawPage();
  save("terrain-unavailable");
  printf("simulator: jammed, the panel said");
  for (auto& each : speaker.said) printf(" \"%s\"", each.c_str());
  printf(", then kept %s on the display\n", chip());

  // Proves ALR-112.
  // Clear: TERRAIN AVAILABLE once, and the tag goes.
  speaker.said.clear();
  simSensors.faults.jammed = false;
  flySim(30000);
  SIM_CHECK(said("TERRAIN AVAILABLE") == 1 && !said("TERRAIN N/A") && terrainNotice.state == TerrainNotice::Available,
            "jamming cleared: TERRAIN AVAILABLE said %d times, tag %s", said("TERRAIN AVAILABLE"), chip());

  // A fix and no track at cruise speed: the receiver gives its course as no better than 45 degrees. The
  // look-ahead has no path to look along, and says so. It read as too slow to look: the terrain alerts
  // stopped, and nothing was said or shown.
  speaker.said.clear();
  attitudeFault = [](uint32_t) { gps.courseAccuracy = 45; };
  flySim(20000);
  SIM_CHECK(shown.position && !shown.trk && shown.gsKt > 80 && !terrainLook.looking,
            "a fix with no track: position %d, track %d, %.0f kt, looking %d", shown.position, shown.trk, shown.gsKt,
            terrainLook.looking);
  SIM_CHECK(terrainNotice.state == TerrainNotice::Unavailable && terrainNotice.why == TerrainNotice::NoPosition &&
                said("TERRAIN N/A") == 1,
            "a fix with no track: tag %s, TERRAIN N/A said %d times", chip(), said("TERRAIN N/A"));
  attitudeFault = nullptr;
  speaker.said.clear();
  flySim(30000);
  SIM_CHECK(said("TERRAIN AVAILABLE") == 1 && terrainNotice.state == TerrainNotice::Available && terrainLook.looking,
            "the track back: TERRAIN AVAILABLE said %d times, tag %s", said("TERRAIN AVAILABLE"), chip());

  // Slow over the ground into a strong wind: the look-ahead does not look, on purpose. Not N/A.
  speaker.said.clear();
  flight.setWind(30, 80);
  flySim(30000);
  SIM_CHECK(shown.gs && shown.gsKt < 50 && airGroundState.state == AirGround::Airborne && !terrainSaid() &&
                terrainNotice.state == TerrainNotice::Available,
            "slow into the wind (%.0f kt): %s, %d said", shown.gsKt, chip(), terrainSaid());
  flight.setWind(250, 10);
  flySim(20000);

  // GPS altitude jumps 900 ft high and stays there. A jump is GPS's, never the setting's (the altimeter
  // does not jump between settings): terrain alerting is not available, and nothing ahead reaches the
  // alerts, for as long as it stays.
  speaker.said.clear();
  // Until then the answer kept for the ways out (lastAhead) is the look-ahead's.
  SIM_CHECK(terrainLook.looking && lastAhead.known, "before the jump: looking %d, an answer kept %d",
            terrainLook.looking,
            lastAhead.known);
  simGpsBiasFt = 900;
  int doubtedLines = 0;
  for (int i = 0; i < 100; i++) {
    flySim(600);
    // Proves ALR-094.
    // The banner's line gives this cause, with the laser's part only while the laser has the height box.
    if (alerts.text && !strcmp(alerts.text, "TERRAIN N/A") && shown.heightSource == HeightSource::Laser) {
      const char* why = alertDetail();
      doubtedLines++;
      SIM_CHECK(why && !strcmp(why, "GPS altitude doubted against the altimeter " DOT " laser below"),
                "GPS altitude 900 ft high: the line is %s", why ? why : "none");
      // One frame without a laser return does not change it (alertLineChecks: gone 2 s does).
      shown.heightSource = HeightSource::Gps;  // The next frame takes it afresh.
      why = alertDetail();
      SIM_CHECK(why && !strcmp(why, "GPS altitude doubted against the altimeter " DOT " laser below"),
                "GPS altitude 900 ft high, the laser out a frame: the line is %s", why ? why : "none");
      shown.heightSource = HeightSource::Laser;
      alertDetail();
    }
  }
  SIM_CHECK(doubtedLines, "GPS altitude 900 ft high: TERRAIN N/A's line was never up to read");
  // Doubted, the look-ahead's answer is not kept: the ways out have nothing to choose from.
  SIM_CHECK(!terrainLook.looking && !lastAhead.known, "GPS altitude 900 ft high: looking %d, an answer kept %d",
            terrainLook.looking, lastAhead.known);
  SIM_CHECK(gpsAltitudeCheck.moved && said("TERRAIN N/A") == 1 && !said("CHECK ALTIMETER") &&
                terrainNotice.state == TerrainNotice::Unavailable &&
                terrainNotice.why == TerrainNotice::GpsAltitudeDoubted,
            "GPS altitude 900 ft high: moved %d (%.0f ft), said N/A %d, CHECK ALTIMETER %d, tag %s",
            gpsAltitudeCheck.moved, gpsAltitudeCheck.differenceFt, said("TERRAIN N/A"),
            said("CHECK ALTIMETER"), chip());
  // The height alerts take GPS height by the same rule: Mode 1 and the "500" go quiet with the look-ahead.
  SIM_CHECK(shown.gpsAlt && !gpsHeightTrusted(shown), "GPS altitude 900 ft high: the height alerts still trust it");
  printf(
      "simulator: GPS altitude jumped 900 ft high and stayed, %.0f ft from the altimeter: %s, not the "
      "setting\n",
      gpsAltitudeCheck.differenceFt, chip());
  // Back to 30 ft high, within the setting's limit of where it was: trusted again, nothing advised.
  simGpsBiasFt = 30;
  flySim(45000);
  SIM_CHECK(!gpsAltitudeCheck.failing() && !gpsAltitudeCheck.settingOff &&
                terrainNotice.state == TerrainNotice::Available && gpsHeightTrusted(shown),
            "GPS altitude back: failing %d, setting off %d, tag %s", gpsAltitudeCheck.failing(),
            gpsAltitudeCheck.settingOff, chip());
  simGpsBiasFt = 0;
  flySim(35000);

  // Proves SNS-020.
  // Proves ALR-110.
  // The altimeter set 0.40 inHg high, as a setting left from the last field: it reads about 370 ft high,
  // steadily. That is the setting's: CHECK ALTIMETER once, and the terrain alerts carry on. At this height
  // the budget is worth more than 0.10 inHg, so no setting is offered: the line says how far off alone.
  speaker.said.clear();
  int setBefore = baroSetting;
  setBaro(baroSetting + 40);
  uint32_t waited = 0;
  for (; waited < 40000 && !(alerts.text && !strcmp(alerts.text, "CHECK ALTIMETER")); waited += 100)
    flySim(100);
  flySim(800);  // Its line has faded in.
  // Proves SNS-159.
  // The line: how far the altimeter reads from GPS and which way, with no setting where none is offered.
  {
    const char* line = alerts.text && !strcmp(alerts.text, "CHECK ALTIMETER") ? alertDetail() : nullptr;
    int feet = 0;
    char words[64] = "";
    if (line && sscanf(line, "Reads %d ft high", &feet) == 1) snprintf(words, sizeof(words), "Reads %d ft high", feet);
    SIM_CHECK(line && !strcmp(line, words) && feet > 340 && feet < 400,
              "altimeter 0.40 high: the line is %s", line ? line : "none");
  }
  drawPage();
  save("altimeter-advisory");
  flySim(40000 - waited);
  SIM_CHECK(said("CHECK ALTIMETER") == 1 && !said("TERRAIN N/A") && gpsAltitudeCheck.advising() &&
                !gpsAltitudeCheck.suggested && gpsAltitudeCheck.suggestBound > GpsAltitudeCheck::suggestHundredths &&
                terrainNotice.state == TerrainNotice::Available && gpsHeightTrusted(shown),
            "altimeter 0.40 high: CHECK ALTIMETER said %d, N/A %d, advising %d, suggests %d (good to %d), tag %s",
            said("CHECK ALTIMETER"), said("TERRAIN N/A"), gpsAltitudeCheck.advising(),
            gpsAltitudeCheck.suggested, gpsAltitudeCheck.suggestBound, chip());
  flySim(8000);
  drawPage();
  save("altimeter-check");
  // The pilot taps the altimeter: nothing is offered (SNS-158), the card's GPS setting is not lit, and the
  // pilot sets the day's.
  act(OpenBaro, 0);
  flySim(500);
  drawPage();
  save("altimeter-card");
  SIM_CHECK(!gpsAltitudeCheck.advising() && gpsAltitudeCheck.settingOff,
            "the card open: the advisory is not seen");
  int draft = draftBaro, bound = gpsAltitudeCheck.suggestBound;
  // Proves SNS-166.
  // Not offered, GPS's setting is still on the card to take, with how far it may be out: here more than the
  // 0.10 inHg an offer asks. Until 17 December 2026 the card had no GPS key unless one was offered, and the
  // pilot could not see what GPS gave. Taken, it is only the draft until Set.
  int gpsSetting = gpsCardSetting();
  Tint qualifierTone;
  char qualifier[24];
  snprintf(qualifier, sizeof(qualifier), "%s", gpsCardQualifier(qualifierTone));
  act(BaroUseGps, 0);
  SIM_CHECK(gpsSetting && draftBaro == gpsSetting && baroSetting == draft && *qualifier &&
                gpsAltitudeCheck.cardBound > GpsAltitudeCheck::suggestHundredths &&
                abs(gpsSetting - setBefore) <= gpsAltitudeCheck.cardBound,
            "the card's GPS setting: %d, draft %d, set %d, day's %d, %s (bound %d)", gpsSetting, draftBaro, baroSetting,
            setBefore, qualifier, gpsAltitudeCheck.cardBound);
  draftBaro = setBefore;
  act(BaroSet, 0);
  flySim(40000);
  SIM_CHECK(baroSetting == setBefore && !gpsAltitudeCheck.settingOff && said("CHECK ALTIMETER") == 1,
            "set by hand: %d for %d, setting off %d", baroSetting, setBefore, gpsAltitudeCheck.settingOff);
  printf("simulator: altimeter set 0.40 high, the panel said \"Check altimeter\" once, offered no setting "
         "(good to %d hundredths); the card gave GPS's %d.%02d %s\n", bound, gpsSetting / 100, gpsSetting % 100, qualifier);
  setBaro(setBefore);
  flySim(35000);

  // Proves ALR-091.
  // A store that failed its checks: TERRAIN FAIL, said once and kept.
  speaker.said.clear();
  auto reader = terrain::fetch;
  terrain::fetch = nullptr;
  terrain::storeFailed = true;
  int failedLines = 0;
  for (int i = 0; i < 50; i++) {
    flySim(600);
    // Proves ALR-173.
    // Its line gives the cause.
    if (alerts.text && !strcmp(alerts.text, "TERRAIN FAIL")) {
      const char* why = alertDetail();
      failedLines++;
      SIM_CHECK(why && !strcmp(why, "The store failed its checks"), "store failed its checks: the line is %s",
                why ? why : "none");
    }
  }
  SIM_CHECK(failedLines, "store failed its checks: TERRAIN FAIL's line was never up to read");
  SIM_CHECK(said("TERRAIN FAIL") == 1 && !said("TERRAIN N/A") && terrainNotice.state == TerrainNotice::Failed,
            "store failed its checks: TERRAIN FAIL said %d times, tag %s", said("TERRAIN FAIL"), chip());
  drawPage();
  save("terrain-failed");
  terrain::storeFailed = false;
  terrain::fetch = reader;

  // The terrain alerting's test of itself. It ran at power-on, in silence, and passed. Asked for on the
  // ground it is told: TERRAIN TEST OK, once, for the pilot to see and hear.
  auto chipShown = [] {
    const char* c = flightChips(shown).terrain;
    return c ? c : "none";
  };
  startSim(43.62, -79.40, 0, 30);
  flight.wheels = true;
  flight.altitude = flight.height = flight.forward = flight.vertical = flight.throttle = 0;
  flySim(8000);
  speaker.said.clear();
  SIM_CHECK(terrainSelfTest.result == TerrainSelfTest::Passed && !terrainSelfTest.owed && !strcmp(chipShown(), "none"),
            "power-on test: result %d, owed %d, chip %s", int(terrainSelfTest.result), terrainSelfTest.owed, chipShown());
  act(TerrainTest, 0);
  flySim(1000);
  SIM_CHECK(alerts.text && !strcmp(alerts.text, "TERRAIN TEST OK") && alerts.level == PanelAlerts::Advisory,
            "the pilot's test passed: shows %s", alerts.text ? alerts.text : "nothing");
  drawPage();
  save("terrain-test-ok");
  // Said once and shown for its 20 s (4 s until 15 December 2026): still up after 8.
  flySim(8000);
  SIM_CHECK(said("TERRAIN TEST OK") == 1 && alerts.text && !strcmp(alerts.text, "TERRAIN TEST OK") && !said("TERRAIN FAIL"),
            "the pilot's test passed: TERRAIN TEST OK said %d times, then %s", said("TERRAIN TEST OK"),
            alerts.text ? alerts.text : "nothing");
  // Proves ALR-197.
  // One tap on its banner does nothing; two put it away, and it is not said or shown again.
  act(TapNotice, NoAction);
  hostMillis += doubleTapMs;
  serviceControls(millis());
  flySim(500);
  SIM_CHECK(alerts.text && !strcmp(alerts.text, "TERRAIN TEST OK"), "one tap on TERRAIN TEST OK: shows %s",
            alerts.text ? alerts.text : "nothing");
  act(TapNotice, NoAction);
  hostMillis += 150;
  act(TapNotice, NoAction);
  SIM_CHECK(!alerts.text && !terrainSelfTest.owed, "two taps on TERRAIN TEST OK: shows %s, owed %d",
            alerts.text ? alerts.text : "nothing", terrainSelfTest.owed);
  flySim(8000);
  SIM_CHECK(said("TERRAIN TEST OK") == 1 && !alerts.text, "put away, TERRAIN TEST OK said %d times, then %s",
            said("TERRAIN TEST OK"), alerts.text ? alerts.text : "nothing");
  // Phrases that fail their checksum: TERRAIN FAIL with what failed, on the ground, and its chip stays.
  speaker.said.clear();
  voiceIntact = false;
  act(TerrainTest, 0);
  flySim(1000);
  SIM_CHECK(alerts.text && !strcmp(alerts.text, "TERRAIN FAIL") && alertDetail() &&
                !strcmp(alertDetail(), "Self-test failed " DOT " the spoken phrases"),
            "a failed test: shows %s, \"%s\"", alerts.text ? alerts.text : "nothing", alertDetail() ? alertDetail() : "");
  drawPage();
  save("terrain-test-failed");
  flySim(8000);
  SIM_CHECK(said("TERRAIN FAIL") == 1 && !said("TERRAIN TEST OK") && !strcmp(chipShown(), "TERRAIN FAIL"),
            "a failed test: TERRAIN FAIL said %d times, chip %s", said("TERRAIN FAIL"), chipShown());
  // In the air a failed test is the terrain alerting failed: the look-ahead's answer is not taken.
  startSim(43.62, -79.40, 1500, 30);
  for (int i = 0; i < 150 && !gps.hasFix(); i++) flySim(20);
  flySim(15000);
  SIM_CHECK(terrainNotice.state == TerrainNotice::Failed && !terrainLook.looking && !strcmp(chipShown(), "TERRAIN FAIL"),
            "a failed test, in flight: notice %d, looking %d", int(terrainNotice.state), terrainLook.looking);
  // The test is not run in the air; on the ground again, with the phrases sound, it passes and the chip goes.
  voiceIntact = true;
  act(TerrainTest, 0);
  SIM_CHECK(terrainSelfTest.result == TerrainSelfTest::Failed, "the test ran in the air");
  startSim(43.62, -79.40, 0, 30);
  flight.wheels = true;
  flight.altitude = flight.height = flight.forward = flight.vertical = flight.throttle = 0;
  flySim(3000);
  act(TerrainTest, 0);
  flySim(8000);
  SIM_CHECK(terrainSelfTest.result == TerrainSelfTest::Passed && !strcmp(chipShown(), "none"),
            "the test passed again: result %d, chip %s", int(terrainSelfTest.result), chipShown());

  // The pilot's inhibit, in flight: the look-ahead stands down, nothing is said of it, its chip is on the
  // flight display, and a tap on the chip ends it.
  startSim(43.62, -79.40, 1500, 30);
  for (int i = 0; i < 150 && !gps.hasFix(); i++) flySim(20);
  flySim(15000);
  speaker.said.clear();
  SIM_CHECK(terrainLook.looking, "before the inhibit the look-ahead was not looking");
  act(TerrainInhibit, 0);
  act(TerrainInhibit, 0);
  flySim(20000);
  const char* inhibitChip = flightChips(shown).inhibit;
  SIM_CHECK(terrainInhibit && !terrainLook.looking && !terrainSaid() && inhibitChip && !strcmp(inhibitChip, "TERRAIN INHIBIT") &&
                !strcmp(chipShown(), "none"),
            "inhibited: on %d, looking %d, %d said, chip %s", terrainInhibit, terrainLook.looking, terrainSaid(),
            inhibitChip ? inhibitChip : "none");
  page = Instrument;
  drawPage();
  save("terrain-inhibited");
  bool ended = false;
  for (unsigned i = 0; i < targetCount && !ended; i++)
    if (targets[i].action == EndTerrainInhibit) {
      tap(targets[i].x + targets[i].w / 2, targets[i].y + targets[i].h / 2);
      ended = true;
    }
  flySim(10000);
  SIM_CHECK(ended && !terrainInhibit && terrainLook.looking && !terrainSaid(),
            "the chip's tap: found %d, inhibit %d, looking %d, %d said", ended, terrainInhibit, terrainLook.looking, terrainSaid());

  // Driving (drivingMode), switched on in the same cruise: the panel is on the ground whatever the speed and
  // height, the look-ahead stands down, nothing of the terrain is said, the DRIVING chip is on the flight
  // display, the setting is kept for the next power-on, and a tap on the chip ends it.
  // Proves ALR-186, ALR-188.
  speaker.said.clear();
  act(ToggleDriving, 0);
  flySim(20000);
  const char* drivingChip = flightChips(shown).driving;
  bool keptOn = prefs.getBool("driving", false);
  SIM_CHECK(drivingMode && keptOn && airGroundState.state == AirGround::Ground && !terrainLook.looking && !terrainSaid() &&
                drivingChip && !strcmp(drivingChip, "DRIVING") && !alerts.text,
            "driving: on %d, kept %d, ground %d, looking %d, %d said, chip %s, alert %s", drivingMode, keptOn,
            airGroundState.state == AirGround::Ground, terrainLook.looking, terrainSaid(), drivingChip ? drivingChip : "none",
            alerts.text ? alerts.text : "none");
  // The logbook counts no flight from it either: three seconds at this speed with live sensors would be one
  // (blackbox::trackSummary). Not driving, the same seconds are.
  {
    bool wasLive = live;
    live = true;
    blackbox::Feed feedWas = blackbox::feed;
    auto counted = [] {
      blackbox::feed = blackbox::Feed{};
      for (int i = 0; i < 40; i++) {
        hostMillis += 100;
        blackbox::trackSummary(millis(), shown);
      }
      return blackbox::feed.airborne;
    };
    bool whileDriving = counted();
    drivingMode = false;
    bool notDriving = counted();
    drivingMode = true;
    blackbox::feed = feedWas;
    live = wasLive;
    SIM_CHECK(!whileDriving && notDriving, "the logbook: a flight counted driving %d, not driving %d", whileDriving, notDriving);
  }
  page = Instrument;
  // No wind under the wings or on the strip: a car's airspeed against the GPS is no wind aloft (17 December 2026:
  // it showed one).
  for (int i = 0; i < 5; i++) {
    flySim(200);
    drawPage();
  }
  SIM_CHECK(!windOn && windLit <= 0, "driving: the wind is shown, on %d, lit %.2f", windOn, windLit);
  save("driving");
  ended = false;
  for (unsigned i = 0; i < targetCount && !ended; i++)
    if (targets[i].action == EndDriving) {
      tap(targets[i].x + targets[i].w / 2, targets[i].y + targets[i].h / 2);
      ended = true;
    }
  flySim(10000);
  SIM_CHECK(ended && !drivingMode && !prefs.getBool("driving", true) && airGroundState.state == AirGround::Airborne &&
                terrainLook.looking,
            "the driving chip's tap: found %d, driving %d, airborne %d, looking %d", ended, drivingMode,
            airGroundState.state == AirGround::Airborne, terrainLook.looking);

  terrain::fetch = nullptr;
  listening = nullptr;
  mount = kept;
  fixtureReadings = true;
  if (failures == before)
    puts("Terrain notice: said once in the air, after GPS LOST, kept on the display, silent on the ground; the test "
         "tells its result on the ground, and the inhibit shows its chip.");
}

// ---- The departure, and what is not one ------------------------------------------------------
// A simulator reset from the ground is not a lift-off: neither DON'T SINK (Mode 3) nor the look-ahead's
// departure clearance is armed by it. A real lift-off arms the look-ahead's departure, a jump into the air
// does not, and a climb out near a runway with no lift-off seen (a go-around) is flown as one too.
Shown flyingAt(double latitude, double longitude, float altitudeFt, float track, float knots, float fpm) {
  Shown s = shown;
  s.sim = false;
  s.position = s.trk = s.gs = s.gpsAlt = s.vs = true;
  s.turn = false;
  s.latitude = latitude, s.longitude = longitude, s.gpsAltFt = altitudeFt, s.track = track, s.gsKt = knots, s.vsFpm = fpm;
  return s;
}
void departureChecks() {
  int before = failures;
  Mount kept = mount;
  mount = Mount{};
  flight.ground = 0;
  terrain::fetch = [](terrain::Chunk* c) { terrain::settle(c, false); };  // All sea at sea level.

  // Proves part of ALR-128.
  // Parked, then the low reset: 650 ft over the same spot. Climb 150 ft, then sink 250.
  startSim(43.62, -79.40, 0, 30);
  flight.wheels = true;
  flight.altitude = flight.height = flight.forward = flight.vertical = flight.throttle = 0;
  flight.setWind(250, 0);
  flySim(20000);
  SIM_CHECK(airGroundState.state == AirGround::Ground && terrain::phasing.airGround == AirGround::Ground,
            "parked: airborne state %d, the look-ahead's %d", airGroundState.state, terrain::phasing.airGround);
  act(LowReset, 0);
  flySim(5000);
  SIM_CHECK(airGroundState.state == AirGround::Airborne && !alerts.departing && !terrain::phasing.departing,
            "low reset from the ground: airborne state %d, DON'T SINK armed %d, departure phase %d", airGroundState.state,
            alerts.departing, terrain::phasing.departing);
  float startFt = shown.altFt;
  flight.commandPitch = 8, flight.throttle = 1;
  for (int i = 0; i < 200 && shown.altFt < startFt + 150; i++) flySim(200);
  flight.commandPitch = -4, flight.throttle = 0;
  bool dontSink = false;
  for (int i = 0; i < 100 && shown.altFt > startFt - 100; i++) {
    flySim(200);
    dontSink = dontSink || alerts.dontSink;
  }
  SIM_CHECK(!dontSink && !terrain::phasing.departing, "low reset from the ground, then a sink: DON'T SINK %d, departure %d",
            dontSink, terrain::phasing.departing);

  // The look-ahead's own record, request by request: the ground at sea level, then airborne 50 ft over
  // it, is a lift-off; airborne 650 ft over it (a jump) is not.
  auto request = [](uint8_t airGround, float feet) {
    terrain::Request q;
    q.valid = true;
    q.latitude = 43.62, q.longitude = -79.40, q.altitude = feet * .3048f, q.airGround = airGround;
    return q;
  };
  for (float liftFt : {50.f, 650.f}) {
    terrain::Phasing p;
    p.watch(request(AirGround::Ground, 0));
    p.watch(request(AirGround::Airborne, liftFt));
    SIM_CHECK(p.departing == (liftFt < 200), "airborne %.0f ft over where it stood: departure %d", liftFt, p.departing);
  }

  // A go-around: never on the ground, climbing 700 fpm 2 NM north of CYTZ (outside its keep-out), away
  // from it and toward it. Flown as a departure, so the en-route 700 ft does not raise TERRAIN over the
  // water. Level there, it is not.
  airGroundState.state = AirGround::Airborne;
  terrain::phasing = terrain::Phasing{};
  uint32_t now = millis() + 100000;
  double latitude = 43.6275 + 2 / 60.0, longitude = -79.3962;
  for (float feet : {450.f, 550.f, 650.f})
    for (float track : {0.f, 180.f}) {
      terrain::Ahead a{};
      for (int k = 0; k < 3; k++) a = terrainAhead(flyingAt(latitude, longitude, feet, track, 90, 700), now += 3000);
      SIM_CHECK(a.known && a.phase == clearance::Takeoff && !isfinite(a.cautionS),
                "climbing out at %.0f ft, track %.0f: phase %s, caution in %.0f s", feet, track,
                clearance::phaseName(a.phase), a.cautionS);
    }
  terrain::Ahead level{};
  for (int k = 0; k < 3; k++) level = terrainAhead(flyingAt(latitude, longitude, 1000, 0, 90, 0), now += 3000);
  SIM_CHECK(level.known && level.phase != clearance::Takeoff, "level at 1,000 ft 2 NM out: phase %s",
            clearance::phaseName(level.phase));

  // The phase the look-ahead gives there after `seconds` at one altitude, track and vertical speed, asked
  // once a second.
  auto phaseAfter = [&](int seconds, float feet, float track, float fpm) {
    terrain::Ahead a{};
    for (int k = 0; k < seconds; k++)
      a = terrainAhead(flyingAt(latitude, longitude, feet, track, 90, fpm), now += 1000);
    return a.known ? int(a.phase) : -1;
  };
  // With no lift-off seen, a climb is a departure from more than 500 fpm, or from more than 300 fpm once it
  // has gained 100 ft: not at 480 fpm, not at 320 fpm 90 ft up, not at 280 fpm however far up.
  {
    auto climbOut = [&](float fpm, float gainedFt) {
      terrain::phasing = terrain::Phasing{};
      phaseAfter(6, 550, 0, fpm);
      return phaseAfter(6, 550 + gainedFt, 0, fpm) == clearance::Takeoff;
    };
    bool fast = climbOut(520, 0), slower = climbOut(480, 0);
    SIM_CHECK(fast && !slower, "no lift-off seen: a take-off at 520 fpm %d, at 480 fpm %d", fast, slower);
    bool up = climbOut(320, 110), lower = climbOut(320, 90), slow = climbOut(280, 110);
    SIM_CHECK(up && !lower && !slow,
              "no lift-off seen: a departure at 320 fpm 110 ft up %d, 90 ft up %d, at 280 fpm %d", up,
              lower, slow);
  }
  // After a lift-off has been seen and its departure has ended, the same climb past this field is not one.
  terrain::phasing = terrain::Phasing{};
  terrain::phasing.liftOffSeen = true;
  SIM_CHECK(phaseAfter(9, 650, 0, 700) != clearance::Takeoff && phaseAfter(9, 650, 180, 700) != clearance::Takeoff,
            "a lift-off seen, climbing past the field at 700 fpm: phase %s",
            clearance::phaseName(terrain::phasing.phase));
  // A go-around, with the rule for a climb with no lift-off seen out (a lift-off was seen): down the approach, then a 700 fpm climb. A
  // departure once the climb has held 3 s, not at 2 s, and still one levelled off at 600 ft.
  {
    auto approachThen = [&](int levelSeconds, float climbFpm, int climbSeconds) {
      terrain::phasing = terrain::Phasing{};
      terrain::phasing.liftOffSeen = true;
      int descending = phaseAfter(6, 600, 180, -500);
      SIM_CHECK(descending == clearance::Landing, "down the approach at 600 ft 2 NM out: phase %d", descending);
      if (levelSeconds) phaseAfter(levelSeconds, 600, 180, 0);
      return phaseAfter(climbSeconds, 600, 180, climbFpm) == clearance::Takeoff;
    };
    bool after2 = approachThen(0, 700, 3), after3 = approachThen(0, 700, 4);  // The first climb is seen at 0 s.
    SIM_CHECK(!after2 && after3, "a go-around: a departure after 2 s of climb %d, after 3 s %d", after2, after3);
    SIM_CHECK(phaseAfter(20, 600, 180, 0) == clearance::Takeoff, "a go-around levelled off at 600 ft: phase %s",
              clearance::phaseName(terrain::phasing.phase));
    // Not at 280 fpm; and only within 2 minutes of the approach's descent.
    bool slow = approachThen(0, 280, 8), soon = approachThen(110, 700, 5), late = approachThen(125, 700, 8);
    SIM_CHECK(!slow && soon && !late, "a go-around: at 280 fpm %d; 110 s after the descent %d, 125 s after it %d", slow,
              soon,
              late);
  }
  // Nothing is looked at under the flying speed, 54 kt in the factory profile, by the groundspeed or by the
  // airspeed; nor under 20 kt over the ground, whatever the airspeed. The speed is the profile's.
  {
    terrain::phasing = terrain::Phasing{};
    auto looks = [&](float groundKt, float airKt) {
      Shown s = flyingAt(latitude, longitude, 3000, 0, groundKt, 0);
      s.ias = isfinite(airKt);
      s.iasKt = s.iasShownKt = airKt;
      terrain::Ahead a{};
      for (int k = 0; k < 3; k++) a = terrainAhead(s, now += 1000);
      return a.known;
    };
    AircraftProfile profile = aircraft;
    aircraft = flownAircraft->figures;
    SIM_CHECK(fabsf(flyingSpeedKt() - 54) < .01f, "the factory profile's flying speed is %.1f kt", flyingSpeedKt());
    SIM_CHECK(looks(54.5f, NAN) && !looks(53.5f, NAN),
              "no airspeed: looks at 54.5 kt over the ground %d, at 53.5 kt %d",
              looks(54.5f, NAN), looks(53.5f, NAN));
    SIM_CHECK(looks(20.5f, 54.5f) && !looks(20.5f, 53.5f),
              "20.5 kt over the ground: looks at 54.5 kt of airspeed %d, at 53.5 kt %d",
              looks(20.5f, 54.5f), looks(20.5f, 53.5f));
    SIM_CHECK(!looks(19.5f, 54.5f) && !looks(19.5f, 120),
              "19.5 kt over the ground: looks at 54.5 kt of airspeed %d, at 120 kt %d",
              looks(19.5f, 54.5f), looks(19.5f, 120));
    aircraft.flapsStallKt = 50;  // Nine tenths of it is 45 kt.
    SIM_CHECK(looks(45.5f, NAN) && !looks(44.5f, NAN),
              "a 50 kt stall: looks at 45.5 kt over the ground %d, at 44.5 kt %d",
              looks(45.5f, NAN), looks(44.5f, NAN));
    aircraft = profile;
  }
  // The colour the outside view gives a point of the ground (terrain::colour), by its height against the
  // aircraft's. 200 ft under it the ground is plain. 99 ft under, level with it and above it, it is tinted
  // toward amber; while a terrain warning is up, toward red instead, and then even where the amber mark has
  // faded out near the ground (markStrength 0).
  {
    bool wasRed = terrain::red;
    float wasStrength = terrain::markStrength;
    auto at = [](float feetAbove) {
      terrain::Vertex v{};
      terrain::colour(v, 400, 200, feetAbove * .3048f, 0);
      return v;
    };
    auto same = [](const terrain::Vertex& a, const terrain::Vertex& b) {
      return a.r == b.r && a.g == b.g && a.b == b.b;
    };
    // How far a colour is from the plain ground's toward `to`, 0 to 1; -1 when it is not on the way there.
    auto toward = [](const terrain::Vertex& v, const terrain::Vertex& plain, terrain::Rgb to) {
      float k = (v.r - plain.r) / (to.r * 31 / 255 - plain.r);
      bool onTheWay = fabsf(v.g - plain.g - k * (to.g * 63 / 255 - plain.g)) < .02f &&
                      fabsf(v.b - plain.b - k * (to.b * 31 / 255 - plain.b)) < .02f;
      return onTheWay && k > .05f ? k : -1.f;
    };
    terrain::red = false, terrain::markStrength = 1;
    terrain::Vertex plain = at(-200);
    SIM_CHECK(same(at(-1000), plain) && toward(plain, plain, terrain::caution) < 0, "ground 200 ft under: not plain");
    for (float feet : {-99.f, 0.f, 300.f})
      SIM_CHECK(toward(at(feet), plain, terrain::caution) > 0 && toward(at(feet), plain, terrain::danger) < 0,
                "ground %.0f ft above the aircraft: amber %.2f, red %.2f", feet,
                toward(at(feet), plain, terrain::caution), toward(at(feet), plain, terrain::danger));
    // No hard edge: no tint 150 ft below, part of it 100 ft below, and all of it from 49 ft below up.
    float full = toward(at(0), plain, terrain::caution), part = toward(at(-100), plain, terrain::caution);
    SIM_CHECK(same(at(-150), plain) && part > .25f * full && part < .75f * full &&
                  fabsf(toward(at(-49), plain, terrain::caution) - full) < .02f &&
                  fabsf(toward(at(300), plain, terrain::caution) - full) < .02f,
              "the amber's edge: %.2f at 100 ft below, %.2f at 49 ft below, %.2f level", part,
              toward(at(-49), plain, terrain::caution), full);
    terrain::markStrength = 0;
    SIM_CHECK(same(at(0), plain), "the amber mark faded out: ground level with the aircraft is still tinted");
    terrain::red = true;
    SIM_CHECK(same(at(-200), plain), "a warning up: ground 200 ft under is tinted");
    for (float feet : {-99.f, 0.f, 300.f})
      SIM_CHECK(toward(at(feet), plain, terrain::danger) > 0 && toward(at(feet), plain, terrain::caution) < 0,
                "a warning up, ground %.0f ft above the aircraft: red %.2f, amber %.2f", feet,
                toward(at(feet), plain, terrain::danger), toward(at(feet), plain, terrain::caution));
    terrain::red = wasRed, terrain::markStrength = wasStrength;
  }

  terrain::fetch = nullptr;
  terrain::phasing = terrain::Phasing{};
  mount = kept;
  fixtureReadings = true;
  if (failures == before) puts("Take-off: a reset is not a lift-off, and a climb out near a runway is a take-off.");
}

// ---- What the pod's state is called -----------------------------------------------------------
// The word on the speed tape and in the height box when the pod gives no reading, and how old a reading may
// be, from the pod's status as the radio reports it (PodStatus, PodRadio.h). Run last: it uses the live
// instruments' own feed (updateAirInstruments), which leaves the tape and the trackers as the bench would.
void podStateChecks() {
  int before = failures;
  liveBench();
  const PodStatus linked = hostPod;
  uint32_t now = millis();
  auto word = [](PodLink::Sensor sensor) { return std::string(hostPod.unavailable(sensor)); };
  auto both = [&](const char* state) { return word(PodLink::Airspeed) == state && word(PodLink::Range) == state; };
  // Proves SNS-040.
  // NO POD: no pairing.
  hostPod = PodStatus{};
  SIM_CHECK(both("NO POD"), "no pairing: %s", word(PodLink::Airspeed).c_str());
  // LINKING: paired, the radio starting or connecting. SEEK POD: the radio up and 8 s of searching gone.
  snprintf(hostPod.paired, sizeof(hostPod.paired), "TH-Pod-5A5BF9");
  hostPod.selectedAt = now - 60000;
  SIM_CHECK(both("LINKING"), "paired, the radio not ready: %s", word(PodLink::Airspeed).c_str());
  hostPod.ready = true;
  SIM_CHECK(both("SEEK POD"), "paired, 60 s of searching: %s", word(PodLink::Airspeed).c_str());
  hostPod.selectedAt = now - 7900;
  SIM_CHECK(both("LINKING"), "paired, 7.9 s of searching: %s", word(PodLink::Airspeed).c_str());
  hostPod.selectedAt = now - 8100;
  SIM_CHECK(both("SEEK POD"), "paired, 8.1 s of searching: %s", word(PodLink::Airspeed).c_str());
  // WAIT: connected, the pod's sensors starting: no reply yet.
  hostPod.connected = true;
  hostPod.sessionAt = now - 1000;
  SIM_CHECK(both("WAIT"), "connected a second ago, no reply yet: %s", word(PodLink::Airspeed).c_str());
  // POD LOST: a feed that had begun, interrupted.
  hostPod = linked;
  hostPod.receivedAt = now - 1600;
  SIM_CHECK(both("POD LOST"), "no reply for 1.6 s: %s", word(PodLink::Airspeed).c_str());
  // NO SENSOR: a sensor this pod has never shown. INOP: one it has, giving nothing now.
  hostPod = linked;
  hostPod.reply.sensors &= ~PodLink::Airspeed;
  hostPod.knownSensors &= ~PodLink::Airspeed;
  SIM_CHECK(word(PodLink::Airspeed) == "NO SENSOR", "a pitot never seen: %s", word(PodLink::Airspeed).c_str());
  hostPod.knownSensors = PodLink::allSensors;
  SIM_CHECK(word(PodLink::Airspeed) == "INOP", "a pitot seen before, not replying: %s",
            word(PodLink::Airspeed).c_str());
  // Proves SNS-040, SNS-089, SNS-090.
  // NO ECHO: the laser's reply says it had no return, with the panel near level. Beyond 45 degrees of tilt it
  // is TILT LIM instead. INOP: a reply that cannot be read. Each through the instruments' own feed.
  auto heightBox = [&](PodLink::LaserResult laser, float bank) {
    hostPod = linked;
    hostPod.reply.diag.laser = laser;
    hostPod.reply.rangeDm = 0;
    hostPod.reply.sensors &= ~PodLink::Range;
    cabin.bank = bank;
    cabin.poseAt = millis();
    updateAirInstruments();
    return std::string(aglState);
  };
  SIM_CHECK(heightBox(PodLink::NoReturn, 0) == "NO ECHO" && !isfinite(laserHeight.feet), "no return, level: %s",
            aglState);
  SIM_CHECK(heightBox(PodLink::NoReturn, 50) == "TILT LIM", "no return, banked 50 degrees: %s", aglState);
  SIM_CHECK(heightBox(PodLink::InvalidFrame, 0) == "INOP", "a laser reply that cannot be read: %s", aglState);
  SIM_CHECK(heightBox(PodLink::NoReturn, 44) == "NO ECHO", "no return, banked 44 degrees: %s", aglState);
  SIM_CHECK(heightBox(PodLink::NoReturn, 46) == "TILT LIM", "no return, banked 46 degrees: %s", aglState);
  // No timing sync with the pod, the laser ranging and the replies coming: INOP.
  hostPod = linked;
  hostPod.synchronized = false;
  hostPod.receivedAt = now - 100;
  cabin.bank = .4f;
  cabin.poseAt = millis();
  updateAirInstruments();
  SIM_CHECK(hostPod.has(PodLink::Range) && !strcmp(aglState, "INOP"), "no timing sync: %s", aglState);
  // Proves SNS-090.
  // It is INOP however old the last reply is while its range is still current: a reply 300 ms old, as when one
  // is lost on the way, read WAIT, and the box changed between the two words with every late reply. The same
  // with the sync made and no attitude to correct the beam by.
  hostPod.receivedAt = now - 300;
  cabin.poseAt = millis();
  updateAirInstruments();
  SIM_CHECK(hostPod.has(PodLink::Range) && !strcmp(aglState, "INOP"), "no timing sync, the reply 300 ms old: %s",
            aglState);
  hostPod = linked;
  hostPod.receivedAt = now - 300;
  cabin.poseAt = millis() - 1000;
  updateAirInstruments();
  SIM_CHECK(hostPod.has(PodLink::Range) && !strcmp(aglState, "INOP"), "no attitude, the reply 300 ms old: %s",
            aglState);
  // The range itself gone stale with the reply: the pod's word again, WAIT until the link is called lost.
  hostPod = linked;
  hostPod.receivedAt = now - 1400;
  cabin.poseAt = millis();
  updateAirInstruments();
  SIM_CHECK(!hostPod.has(PodLink::Range) && !strcmp(aglState, "WAIT"), "the reply 1.4 s old: %s", aglState);
  // Proves SNS-086.
  // Banked 50 degrees the height box gives no height, and the Laser pane still shows the beam's distance.
  hostPod = linked;
  hostPod.reply.rangeDm = 1234;
  cabin.bank = 50;
  cabin.poseAt = millis();
  updateAirInstruments();
  page = Settings, tab = SystemsTab, systemRow = laserRow;
  paint();
  SIM_CHECK(!strcmp(aglState, "TILT LIM") && rowValue(textsDrawn(), "Range") == "123.4 m",
            "banked 50 degrees: the box says %s, the Laser pane %s", aglState, rowValue(textsDrawn(), "Range").c_str());
  systemRow = 0;
  page = Instrument;
  cabin.bank = .4f;
  // Proves SNS-066.
  // The airspeed is shown until its sample is 1.5 s old, by its age on the pod and since the reply came.
  auto tape = [&](uint32_t onPodMs, uint32_t sinceMs) {
    hostPod = linked;
    hostPod.reply.airspeedCentiKt = 9000;
    hostPod.reply.airspeedMs = hostPod.reply.podTxMs - onPodMs;
    hostPod.receivedAt = now - sinceMs;
    updateAirInstruments();
    return liveIas;
  };
  SIM_CHECK(tape(0, 0) == 90 && !strcmp(iasState, "LIVE"), "a new airspeed sample: %.1f kt, %s", liveIas, iasState);
  SIM_CHECK(tape(1400, 0) == 90 && tape(0, 1400) == 90 && tape(700, 700) == 90,
            "an airspeed sample 1.4 s old is not shown");
  SIM_CHECK(isnan(tape(1500, 0)) && isnan(tape(700, 800)), "an airspeed sample 1.5 s old is still shown");
  SIM_CHECK(isnan(tape(0, 1500)) && !strcmp(iasState, "POD LOST"), "no reply for 1.5 s: %.1f kt, %s", liveIas,
            iasState);
  // Proves SNS-100.
  // The feed itself is fresh until 3.5 s after the last reply.
  hostPod = linked;
  hostPod.receivedAt = now - 3400;
  bool at3400 = hostPod.fresh();
  hostPod.receivedAt = now - 3500;
  SIM_CHECK(at3400 && !hostPod.fresh(), "the pod's feed: fresh 3.4 s after a reply %d, 3.5 s after %d", at3400,
            hostPod.fresh());
  // The laser's range has a shorter life: two and a half of its periods and 100 ms, 350 ms at ten a second.
  hostPod = linked;
  hostPod.reply.uartMs = hostPod.reply.podTxMs - 300;
  bool at300 = hostPod.rangeCurrent();
  hostPod.reply.uartMs = hostPod.reply.podTxMs - 400;
  SIM_CHECK(hostPod.reply.periodMs == 100 && at300 && !hostPod.rangeCurrent() && hostPod.fresh(),
            "the laser's range: current 300 ms old %d, 400 ms old %d", at300, hostPod.rangeCurrent());
  hostPod = linked;
  if (failures == before) puts("Pod states: each word for its state, and a reading shown until it is too old.");
}

// ---- Airspace on the flight display ---------------------------------------------------------
// The committed test store (tests/data), from the project root as tests/run.sh runs this, or
// from beside this file.
const airspace::Store* testAirspace() {
  if (const airspace::Store* s = airspace::load("tests/data")) return s;
  std::string here = __FILE__;
  size_t slash = here.find_last_of("/\\");
  return slash == std::string::npos ? nullptr : airspace::load((here.substr(0, slash) + "/data").c_str());
}
// Cruising on the cabin sensors toward airspace, with the map never opened.
void airspaceCruise(double latitude, double longitude, float altitudeFt, float trueTrack, float magnetic) {
  liveCruise();
  cabin.pitch = 0;
  gps.latitude = latitude;
  gps.longitude = longitude;
  gps.altitudeFt = altitudeFt;
  altitudeTape.value = altitudeFt - baroOffsetFt;
  gps.track = trueTrack;
  cabinHeading.degrees = magnetic;
  headingRibbon.legend = int(lroundf(magnetic)) % 360;
  show();
}
// What is told of the airspace ahead is worked out with the map shut, and stands on the flight
// display in the lower shelf; an alert has the pilot first; the map, opened, tells the same at once.
// Proves ASP-026, ASP-029.
// Proves part of ASP-028.
// A rib stands once: the piece that ends at a post draws its rib and the piece that starts there does not,
// and the side that closes an outline does not stand the rib of the corner it began at again.
// (Two shelves that share a corner each stand a rib there, with feet of their own: a limit the page lists.)
// Proves part of ASP-036.
void airRibsOnce(const char* scene) {
  const terrain::Mesh& m = *terrain::front;
  int ribs = 0, twice = 0;
  for (int k = 0; k < m.airWallCount; k++)
    for (int e = 0; e < 2; e++) {
      if (!(m.airWall[k].flags & (e ? terrain::AirWallAt::Rib1 : terrain::AirWallAt::Rib0))) continue;
      ribs++;
      for (int j = 0; j < k; j++)
        for (int f = 0; f < 2; f++)
          if ((m.airWall[j].flags & (f ? terrain::AirWallAt::Rib1 : terrain::AirWallAt::Rib0)) && m.airWall[j].x[f] == m.airWall[k].x[e] &&
              m.airWall[j].top[f] == m.airWall[k].top[e] && m.airWall[j].foot[f] == m.airWall[k].foot[e])
            twice++;
    }
  if (!ribs || twice) {
    printf("FAIL %s: %d ribs, %d of them drawn twice\n", scene, ribs, twice);
    failures++;
  }
}
void airspaceFlightScenes() {
  const airspace::Store* store = testAirspace();
  if (!store) {
    printf("FAIL airspace: no store under tests/data; run from the project root\n");
    failures++;
    return;
  }
  airspace::publish(store);
  auto saying = [](const char* words) { return airMap->watch.on && strstr(airMap->saying, words); };
  // East of Pitt Meadows at 1,400 ft, westbound for its control zone. Said after 1.5 s, not before.
  airspaceCruise(49.215, -122.560, 1400, 269, 254);
  assert(page == Instrument && !airMap->watch.on && !alerts.text);
  runFor(1000);
  show();
  assert(!airMap->watch.on);
  runFor(800);
  show();
  assert(saying("Pitt Meadows Class C in") && airspaceOnFlight());
  save("flight-airspace");
  // Nothing else on the display moved: without the store, only the line's own box changes.
  {
    static uint16_t with[W * H];
    memcpy(with, frame, sizeof(with));
    int w = airStripSize().w, x, y;
    airFlightPlace(w, x, y);
    // Clear of the GPS chip, which shares its row.
    if (y + airStripH > gpsChipMid - gpsChipH / 2 && x + w > gpsChipLeft(shown) - 8) {
      printf("FAIL flight-airspace: the strip covers the GPS chip\n");
      failures++;
    }
    airspace::publish(nullptr);
    paint();
    assert(!airMap->watch.on && !airspaceOnFlight());
    int left = W, right = -1, top = H, bottom = -1;
    for (int i = 0; i < W * H; i++)
      if (with[i] != frame[i]) {
        left = std::min(left, i % W), right = std::max(right, i % W);
        top = std::min(top, i / W), bottom = std::max(bottom, i / W);
      }
    if (right < 0 || left < x || right > x + w || top < y || bottom >= y + airStripH) {
      printf("FAIL flight-airspace: the strip changed %d,%d to %d,%d, outside its box\n", left, top, right, bottom);
      failures++;
    }
    airspace::publish(store);
  }
  runFor(1800);
  show();
  assert(saying("Pitt Meadows Class C in"));
  // Banked past the caution's angle: the alert has the place, and the line waits under it.
  cabin.bank = 50;
  runFor(600);
  show();
  assert(alerts.text && airMap->watch.on && !airspaceOnFlight());
  save("flight-airspace-alert");
  cabin.bank = 0;
  runFor(2100);  // The caution's least 2 s up (PanelAlerts::keepUp).
  show();
  assert(!alerts.text && airspaceOnFlight());
  // The map, opened, has the same heads-up on its chip at once: one heads-up, timed once.
  act(OpenMap, 0);
  paint();
  assert(page == MapPage && saying("Pitt Meadows Class C in") && airspaceSays());
  act(CloseMap, 0);
  paint();
  assert(saying("Pitt Meadows Class C in") && airspaceOnFlight());
  // The menu covers its place: hidden while it is open.
  tap(menuCellX, barY);
  paint();
  assert(menu.open && airMap->watch.on && !airspaceOnFlight());
  menu = Menu{};
  // Toward the Yakima firing range's restricted areas at 4,500 ft: amber. The track the path
  // follows is smoothed, and takes a moment to swing round from the last scene's.
  airspaceCruise(46.594, -120.522, 4500, 60, 45);
  runFor(3000);
  show();
  assert(saying("Restricted area R-6714") && airspaceOnFlight());
  save("flight-airspace-restricted");
  // With ground in the outside view, the airspace stands in it: the walls of what is told of, and
  // the mark where the path goes into it.
  // Proves ASP-038.
  // Proves part of ASP-034.
  terrain::fetch = [](terrain::Chunk* c) { terrain::settle(c, false); };  // All sea at sea level.
  runFor(1500);
  show();
  assert(terrain::active && terrain::airWallCount > 0 && terrain::airGateOn);
  save("flight-airspace-restricted-view");
  airRibsOnce("flight-airspace-restricted-view");
  // And all round, under a terminal area's shelves, where many outlines' first corners come into view.
  for (int heading = 0; heading < 360; heading += 45) {
    airspaceMoved();
    airspaceCruise(47.52, -122.20, 3000, float(heading), float(heading));
    runFor(1200);
    show();
    airRibsOnce("under the Seattle Class B");
  }
  airspaceMoved();
  airspaceCruise(49.215, -122.560, 1400, 269, 254);
  runFor(4500);
  show();
  assert(saying("Pitt Meadows Class C in") && terrain::active && terrain::airWallCount > 0 && terrain::airGateOn);
  save("flight-airspace-view");
  {
    // What is told of stands at full strength, the rest at half: both are there, the zone ahead and the
    // terminal area's shelf over it.
    int told = 0, others = 0;
    float highest = 1e9f;  // The topmost of the zone's rail, down the level view.
    auto rail = [&] {
      float top = 1e9f;
      const terrain::Mesh& m = *terrain::front;
      for (int k = 0; k < m.airWallCount; k++)
        if ((m.airWall[k].flags & terrain::AirWallAt::Subject) && (m.airWall[k].flags & terrain::AirWallAt::Ground))
          top = fminf(top, fminf(m.airWall[k].top[0], m.airWall[k].top[1]));
      return top;
    };
    for (int k = 0; k < terrain::front->airWallCount; k++) (terrain::front->airWall[k].flags & terrain::AirWallAt::Subject ? told : others)++;
    highest = rail();
    if (!told || !others) {
      printf("FAIL flight-airspace-view: %d pieces of wall of what is told of, %d of the rest\n", told, others);
      failures++;
    }
    // Proves ASP-035.
    // The altimeter set 500 ft higher over the same GPS altitude: the zone's 2,500 ft ceiling is 500 ft nearer the
    // aircraft's height, so its rail stands lower in the view. By the GPS's altitude it would not have moved.
    altitudeTape.value += 500;
    runFor(900);
    show();
    float after = rail();
    if (!(after > highest + 3) || !saying("Pitt Meadows Class C in")) {
      printf("FAIL flight-airspace-view: the altimeter 500 ft higher moved the zone's rail from %.1f to %.1f px below level\n", highest, after);
      failures++;
    }
    altitudeTape.value -= 500;
  }
  {
    airRibsOnce("flight-airspace-view");
  }
  {
    // Proves ASP-037.
    // A ridge of 900 m between the aircraft and the zone, north of the track only: the zone's wall still
    // stands on the ground to the left, and to the right, behind the ridge, nothing of it reaches the ground.
    auto feet = [](bool right) {
      const terrain::Mesh& m = *terrain::front;
      float edge = focal * .21f;  // 12 degrees off the nose: the ridge begins 8 degrees off it.
      int n = 0;
      for (int k = 0; k < m.airWallCount; k++) {
        const terrain::AirWallAt& w = m.airWall[k];
        if (!(w.flags & terrain::AirWallAt::Told) || !(w.flags & terrain::AirWallAt::Ground)) continue;
        if (right ? fminf(w.x[0], w.x[1]) > edge : fmaxf(w.x[0], w.x[1]) < -edge) n++;
      }
      return n;
    };
    auto forget = [] {
      for (terrain::Chunk& c : terrain::cache) c.level = -1, c.state = terrain::Empty;
      for (terrain::Chunk*& c : terrain::lastChunk) c = nullptr;
      if (terrain::ground)
        for (terrain::Window& w : terrain::ground->window) w.row = -1, w.complete = false;
    };
    airspaceMoved();
    airspaceCruise(49.215, -122.560, 1400, 269, 254);
    runFor(4500);
    show();
    int leftBefore = feet(false), rightBefore = feet(true);
    terrain::fetch = [](terrain::Chunk* c) {
      double per = 3600 / (terrain::base * double(1 << c->level));
      for (int i = 0; i < terrain::chunkSide; i++)
        for (int j = 0; j < terrain::chunkSide; j++) {
          double latitude = 90 - (c->row * terrain::chunkSide + i) / per, longitude = (c->col * terrain::chunkSide + j) / per - 180;
          double east = (longitude + 122.560) * 111195 * cos(49.215 * 0.0174533), north = (latitude - 49.215) * 111195;
          double share = north < 200 ? 0 : north > 400 ? 1 : (north - 200) / 200;
          c->heights[i * terrain::chunkSide + j] = int16_t(lround(900 * share * exp(-pow((east + 2800) / 350, 2))));
        }
      terrain::settle(c, true);
    };
    forget();
    airspaceMoved();
    airspaceCruise(49.215, -122.560, 1400, 269, 254);
    runFor(4500);
    show();
    int leftAfter = feet(false), rightAfter = feet(true);
    if (!(leftBefore > 0 && rightBefore > 0 && leftAfter > 0 && rightAfter == 0) || !terrain::active) {
      printf("FAIL flight-airspace-ridge: the zone's wall stood on the ground in %d pieces left and %d right over the sea, %d and %d with the ridge\n",
             leftBefore, rightBefore, leftAfter, rightAfter);
      failures++;
    }
    save("flight-airspace-ridge");
    terrain::fetch = [](terrain::Chunk* c) { terrain::settle(c, false); };
    forget();
    runFor(1500);
    // A restricted area's long wall behind a ridge to the left of the track: the wall is cut where it goes
    // behind, and its line on the ground is kept up to the cut, not lost for the whole piece.
    // Proves part of ASP-036.
    terrain::fetch = [](terrain::Chunk* c) {
      double per = 3600 / (terrain::base * double(1 << c->level));
      for (int i = 0; i < terrain::chunkSide; i++)
        for (int j = 0; j < terrain::chunkSide; j++) {
          double latitude = 90 - (c->row * terrain::chunkSide + i) / per, longitude = (c->col * terrain::chunkSide + j) / per - 180;
          double east = (longitude + 120.522) * 111195 * cos(46.594 * 0.0174533), north = (latitude - 46.594) * 111195;
          double ahead = north * .5 + east * .866, right = east * .5 - north * .866;  // Along 060 and across it.
          double share = right > -200 ? 0 : right < -400 ? 1 : (-right - 200) / 200;
          c->heights[i * terrain::chunkSide + j] = int16_t(lround(1250 * share * exp(-pow((ahead - 3000) / 350, 2))));
        }
      terrain::settle(c, true);
    };
    forget();
    airspaceMoved();
    airspaceCruise(46.594, -120.522, 4500, 60, 45);
    runFor(4500);
    show();
    {
      // The ridge hides the area's foot from some 60 px left of the nose. Between there and 160 px the near
      // wall is one piece from rib to rib; cut where it goes behind, its part in view keeps the line.
      const terrain::Mesh& m = *terrain::front;
      int lined = 0, bare = 0;
      float without = 0;
      for (int k = 0; k < m.airWallCount; k++) {
        const terrain::AirWallAt& w = m.airWall[k];
        if (!(w.flags & terrain::AirWallAt::Told)) continue;
        float x0 = fminf(w.x[0], w.x[1]), x1 = fmaxf(w.x[0], w.x[1]);
        bool line = w.flags & terrain::AirWallAt::Ground;
        if (x0 <= -100 && x1 >= -100) (line ? lined : bare)++;
        if (!line) without += x1 - x0;
      }
      if (!lined || !bare || without > 200) {
        printf("FAIL flight-airspace-ridge-long: 100 px left of the nose %d pieces of the area's walls have the line on the ground and %d do not; %.0f px of wall without it\n",
               lined, bare, without);
        failures++;
      }
    }
    save("flight-airspace-ridge-long");
    terrain::fetch = [](terrain::Chunk* c) { terrain::settle(c, false); };
    forget();
    runFor(1500);
  }
  // Proves ASP-017, ASP-019, ASP-022.
  // A mile from the zone, half a minute out: close, with the firmer edge.
  airspaceCruise(49.215, -122.6085, 1400, 269, 254);
  airspaceMoved();
  runFor(4500);
  show();
  assert(saying("Pitt Meadows Class C in") && airMap->watch.stage == airspace::Close && airMap->told.close && airspaceOnFlight());
  save("flight-airspace-close");
  // In the restricted area: told at once, with the nearest way out, and for as long as it lasts.
  airspaceCruise(46.680, -120.400, 4500, 60, 45);
  airspaceMoved();
  runFor(1200);
  show();
  assert(saying("Inside Restricted area R-6714") && airMap->told.in && airMap->told.keepOut && !strcmp(airMap->told.whenLabel, "NEAREST EDGE") &&
         strstr(airMap->told.when, " NM ") && airspaceOnFlight());
  save("flight-airspace-inside");
  runFor(20000);
  show();
  assert(saying("Inside Restricted area R-6714") && airspaceOnFlight());
  // Proves ASP-018, ASP-033.
  // Put down inside Pitt Meadows' zone: the flight starts there, or the simulator moved it there. Nothing
  // was gone into, whichever frame first looks at where the aircraft is.
  for (int frames = 1; frames <= 9; frames++) {
    airspaceCruise(49.250, -122.560, 1400, 269, 254);
    airspaceMoved();
    runFor(600);
    airspaceCruise(49.216, -122.700, 1400, 269, 254);
    airspaceMoved();
    for (int i = 0; i < frames; i++) show();
    runFor(2500);
    show();
    if ((airMap->watch.on && airMap->watch.stage == airspace::In) || !airMap->in.count) {
      printf("FAIL flight-airspace: put down inside the zone, %d frames in: %s, in %u airspaces\n", frames, airMap->watch.on ? airMap->saying : "nothing told",
             airMap->in.count);
      failures++;
    }
  }
  terrain::fetch = nullptr;
  airspace::publish(nullptr);
  show();
  assert(!airMap->watch.on);
}
// The rules of what is drawn and told that a picture alone does not hold.
// A tap on the middle of the airspace strip, wherever it stands (airFlightPlace).
void tapAirStrip() {
  int x, y;
  airFlightPlace(airStripSize().w, x, y);
  tap(x + airStripSize().w / 2, y + airStripH / 2);
}
void airspaceRuleChecks() {
  using namespace airspace;
  const Store* store = testAirspace();
  if (!store) return;
  int before = failures;
  auto wrong = [](const char* what) {
    printf("FAIL airspace: %s\n", what);
    failures++;
  };
  auto find = [&](const char* name, uint8_t kind, bool surface) -> const Record* {
    for (uint32_t i = 0; i < store->count; i++) {
      const Record& r = store->records[i];
      if (r.kind == kind && fromSurface(r) == surface && !strcmp(words(*store, r, controlled(kind) ? Name : Ident), name)) return &r;
    }
    return nullptr;
  };
  const Record *zone = find("Pitt Meadows", ClassC, true), *shelf = nullptr, *moa = nullptr, *tacoma = find("Seattle-Tacoma", ClassD, true);
  for (uint32_t i = 0; i < store->count; i++) {
    const Record& r = store->records[i];
    if (r.kind == Moa && !moa) moa = &r;
    // Vancouver's shelf over Pitt Meadows: 2,500 to 4,500 ft.
    if (r.kind == ClassC && r.floorFt == 2500 && r.ceilingFt == 4500 && !strcmp(words(*store, r, Name), "Vancouver") &&
        contains(*store, r, 49216000, -122710000))
      shelf = &r;
  }
  if (!zone || !shelf || !moa || !tacoma) {
    wrong("the test store has no Pitt Meadows zone, Vancouver shelf over it, Seattle-Tacoma Class D or military operations area");
    return;
  }
  airspace::publish(store);
  // Proves ASP-003.
  if (!(airShows(*zone, 40) && airShows(*moa, 10) && !airShows(*moa, 20)))
    wrong("a control zone shows at every range, a military operations area at 10 NM and not at 20");
  // Proves ASP-004.
  {
    liveCruise();
    show();
    director.disengage();
    auto at = [](float ft) {
      shown.alt = true;
      shown.altFt = ft;
    };
    at(1000);
    bool under = airInPlay(*shelf, false);  // Its 2,500 ft floor is 1,500 ft above: just in.
    at(900);
    bool below = airInPlay(*shelf, false), kept = airInPlay(*shelf, true);  // 1,600 ft above: out, but kept if it was in.
    at(3000);
    bool over = airInPlay(*zone, false);  // Its 2,500 ft ceiling is 500 ft below: just in.
    at(3100);
    bool above = airInPlay(*zone, false);
    if (!under || below || !kept || !over || above)
      wrong("in play is a floor within 1,500 ft above and a ceiling within 500 ft below, with 200 ft to stay in");
    // The altitude asked of the director counts as the aircraft's does.
    at(900);
    director.engage(directorInputs());
    director.setAltitude(4500);
    if (!airInPlay(*shelf, false)) wrong("a shelf the director is asked to climb into is in play");
    director.disengage();
  }
  // Proves ASP-005.
  if (strcmp(airTag(*store, *zone), "C") || strcmp(airHundreds(*zone, true), "25") || strcmp(airHundreds(*zone, false), "SFC") ||
      strcmp(airHundreds(*shelf, false), "25") || strcmp(airHundreds(*shelf, true), "45"))
    wrong("a label is the class letter and the limits in hundreds of feet, SFC at the surface");
  // Proves ASP-011.
  {
    airMap->turnRate = 0;
    bool straight = airHorizon(39) == 0 && fabsf(airHorizon(120) - 10) < .01f && airHorizon(600) == 40;
    airMap->turnRate = 3;
    bool turning = fabsf(airHorizon(120) - 3) < .01f;
    airMap->turnRate = -1.5f;
    bool gently = fabsf(airHorizon(120) - 10) < .01f;
    airMap->turnRate = 0;
    if (!straight || !turning || !gently) wrong("the horizon is five minutes of groundspeed to 40 NM, none under 40 kt, a minute and a half in a turn past 2 degrees a second");
  }
  // Proves part of ASP-021.
  {
    Shown kept = shown;
    shown.place = true, shown.placeSource = PositionSource::Gps, shown.placeUncertaintyNm = 0;
    bool fix = airPlaced();
    shown.placeSource = PositionSource::DeadReckoning, shown.placeUncertaintyNm = .9f;
    bool reckoned = airPlaced();
    shown.placeUncertaintyNm = 1.1f;
    bool drifted = airPlaced();
    shown.placeSource = PositionSource::None, shown.placeUncertaintyNm = 0;
    bool none = airPlaced();
    shown = kept;
    if (!fix || !reckoned || drifted || none) wrong("a position to tell from is a fix, or one reckoned that has not drifted a mile");
  }
  // Toward Pitt Meadows' zone on the flight display, as the scenes fly it.
  airspaceCruise(49.215, -122.560, 1400, 269, 254);
  airspaceMoved();
  runFor(4500);
  show();
  const AirTold& t = airMap->told;
  if (!airMap->watch.on || airMap->watch.stage != Ahead) wrong("Pitt Meadows' zone is not told of as ahead");
  // Proves ASP-022.
  if (strcmp(t.tag, "CLASS C") || strcmp(t.name, "Pitt Meadows") || strncmp(t.whenLabel, "AHEAD " DOT " ", 9) || !strstr(t.whenLabel, " NM") ||
      strcmp(t.when, airClock(airMap->watch.seconds)) || strcmp(t.top, "2,500") || strcmp(t.floor, "SFC") || t.keepOut || t.in || t.close) {
    printf("FAIL airspace: the strip's cells read \"%s\" \"%s\" \"%s\" \"%s\" \"%s\" over \"%s\"\n", t.tag, t.name, t.whenLabel, t.when, t.top, t.floor);
    failures++;
  }
  if (strcmp(airClock(92.4f), "1:30") || strcmp(airClock(58), "1:00") || strcmp(airClock(7), "0:05") || strcmp(airClock(-3), "0:00"))
    wrong("the time to go is minutes and seconds in steps of five");
  // Proves ASP-023.
  {
    uint8_t unit = 9;
    uint16_t own = airFrequency(*store, *zone, unit);
    bool tower = own == 26300 && unit == 1 && !strcmp(t.lastLabel, "TOWER") && !strcmp(t.last, "126.30");
    // Seattle-Tacoma's Class D gives none of its own: its aerodrome's tower stands in. A shelf has no tower to stand in.
    uint16_t stood = airFrequency(*store, *tacoma, unit);
    bool standIn = tacoma->khz == 0 && stood != 0 && unit == 1;
    const Record* area = nullptr;
    for (uint32_t i = 0; i < store->count && !area; i++)
      if (store->records[i].kind == ClassB && !fromSurface(store->records[i]) && !store->records[i].khz) area = &store->records[i];
    bool none = area && airFrequency(*store, *area, unit) == 0 && unit == 0;
    if (!tower || !standIn || !none) {
      printf("FAIL airspace: whom to call: the zone's own %u (%s %s), Seattle-Tacoma's tower %u, a shelf's %d\n", own, t.lastLabel, t.last, stood, none ? 0 : 1);
      failures++;
    }
  }
  // A keep-out area's published times: whole when they fit, and a part of them is never read as the whole.
  // Proves ASP-023.
  {
    struct {
      const char *published, *shown;
    } cases[] = {
      {"Intermittent By NOTAM", "Intermittent By NOTAM"},
      {"0700-2300, Mon-Fri", "0700-2300, Mon-Fri"},
      {"0700-2300, Mon-Fri; Other Times By NOTAM", "0700-2300, Mon-Fri..."},
      {"Continuous, 0600 Mon-1900 Fri", nullptr},
      {"Continuous, 0001 Mon-2359 Fri; Other Times By NOTAM", nullptr},
      {"Intermittent By NOTAM 24 Hours IN Advance", "Intermittent By NOTAM..."},
      {"Sunrise-Sunset, Tue-Sat; Other Times By NOTAM 6 Hours IN Advance", nullptr},
    };
    for (auto& c : cases) {
      char shown[40];
      airPublished(c.published, shown, sizeof(shown));
      size_t n = strlen(shown);
      bool whole = !strcmp(shown, c.published), dotted = n > 3 && !strcmp(shown + n - 3, "...");
      bool part = dotted && !strncmp(shown, c.published, n - 3) && isalnum((unsigned char)shown[n - 4]);
      if (!(whole || part) || textWidth(b13s, shown) > airTimesW || (c.shown && strcmp(shown, c.shown)) || !strcmp(shown, "Continuous")) {
        printf("FAIL airspace: published times \"%s\" are shown as \"%s\"\n", c.published, shown);
        failures++;
      }
    }
  }
  // Proves ASP-025.
  {
    uint16_t year = gps.year;
    if (t.stale) wrong("the strip calls a store in its cycle expired");
    gps.year = uint16_t(store->expires / 10000 + 1);
    runFor(600);
    show();
    if (!airMap->told.stale) wrong("past the store's last day the strip does not say DATA EXPIRED");
    save("flight-airspace-expired");
    gps.year = year;
    runFor(600);
    show();
  }
  // Proves ASP-027.
  // Proves part of ASP-006.
  {
    // One tap opens the map once no second has followed it (doubleTapMs): until 15 December 2026 it opened at
    // the touch, and two taps could not have been told from one.
    uint32_t record = airMap->watch.entry.record;
    tapAirStrip();
    paint();
    if (page != Instrument) wrong("one tap on the strip opens the map before a second could follow");
    hostMillis += doubleTapMs;
    serviceControls(millis());
    paint();
    if (page != MapPage || !airMap->selected || airMap->selection != record) wrong("a tap on the strip does not open the map on the sheet of the airspace told of");
    act(MapCloseSheet, 0);
    act(CloseMap, 0);
    paint();
    if (page != Instrument || !airspaceOnFlight()) wrong("back from the map the strip is not on the flight display");
    // Proves ASP-051.
    // Two taps put it away: the strip goes, the map is not opened, and it is not told of again though the
    // path still goes into it.
    // And the log has it (the blackbox's notes, BlackboxFeed.h): what was told in the strip's words, that
    // the pilot put it away, and for how long it had been told and on screen. Nothing of the strip was in a
    // log before 15 December 2026.
    static std::vector<std::string> noted;
    noted.clear();
    auto notedWith = [](const char* start) {
      for (const std::string& n : noted)
        if (!n.compare(0, strlen(start), start)) return true;
      return false;
    };
    void (*trailWas)(const char*) = blackbox::trail;
    blackbox::trail = [](const char* line) { noted.push_back(line); };
    blackbox::noteChanges(millis(), shown, framePod);  // The feed's first look is where it starts from.
    blackbox::feed.airKey = 0;
    blackbox::noteChanges(millis(), shown, framePod);
    if (!notedWith((std::string("Airspace told: ") + airMap->saying).c_str())) wrong("the log does not say what the strip told");
    airspace::Watch kept = airMap->watch;
    tapAirStrip();
    paint();
    hostMillis += 150;
    tapAirStrip();
    if (airMap->watch.on) wrong("two taps on the strip do not put the airspace away");
    runFor(5000);
    show();
    if (page != Instrument || airMap->watch.on || airspaceOnFlight()) wrong("the airspace put away is opened or told of again");
    blackbox::noteChanges(millis(), shown, framePod);
    if (!notedWith("Airspace put away: ") || !notedWith("Airspace no longer told: told "))
      wrong("the log does not say the airspace was put away, and for how long it was told");
    // And when the altimeter's setting is judged again after the check stopped judging it. On a drive in
    // December 2026 the log said "no longer judged" as the GPS's geometry dipped for a moment, never that it
    // was judged again, and a CHECK ALTIMETER came 8 minutes later.
    {
      // On the feed's own clock, and the feed put back after: the panel's stays where the airspace checks
      // have it.
      const GpsAltitudeCheck checkWas = gpsAltitudeCheck;
      const blackbox::Feed feedWas = blackbox::feed;
      uint32_t now = millis();
      gpsAltitudeCheck = GpsAltitudeCheck{};
      gpsAltitudeCheck.settingOff = true, gpsAltitudeCheck.steadyFt = -87, gpsAltitudeCheck.limitFt = 86;
      for (int i = 0; i < 7; i++, now += 1000) blackbox::noteChanges(now, shown, framePod);
      gpsAltitudeCheck.settingOff = false, gpsAltitudeCheck.why = GpsAltitudeCheck::Geometry;
      blackbox::noteChanges(now += 1000, shown, framePod);
      gpsAltitudeCheck.why = GpsAltitudeCheck::Judging;  // Back within the 5 s a reason must hold to be told.
      noted.clear();
      for (int i = 0; i < 7; i++, now += 1000) blackbox::noteChanges(now, shown, framePod);
      if (!notedWith("Altimeter setting judged against GPS altitude"))
        wrong("the log does not say the altimeter's setting is judged again");
      gpsAltitudeCheck = checkWas;
      blackbox::feed = feedWas;
    }
    blackbox::trail = trailWas;
    airMap->watch = kept;  // As it was, for what follows.
    runFor(600);
    show();
    if (!airspaceOnFlight()) wrong("the strip is not back for the checks that follow");
  }
  // Proves ASP-009.
  {
    auto noted = [] {  // The amber words of the note, under the map's keys.
      int n = 0;
      for (int y = keysRowBottom + 8; y < keysRowBottom + 28; y++)
        for (int x = CX - 110; x < CX + 110; x++) n += frame[y * W + x] == amber;
      return n;
    };
    act(OpenMap, 0);
    paint();
    int with = noted();
    airspace::publish(nullptr);
    paint();
    paint();
    int without = noted();
    save("map-airspace-none");
    airspace::publish(store);
    uint16_t year = gps.year;
    gps.year = uint16_t(store->expires / 10000 + 1);
    runFor(300);
    paint();
    int expired = noted();
    save("map-airspace-expired");
    gps.year = year;
    runFor(300);
    act(CloseMap, 0);
    paint();
    if (with || without < 20 || expired < 20) {
      printf("FAIL airspace: the map's note: %d amber pixels with a store in its cycle, %d with none, %d with one expired\n", with, without, expired);
      failures++;
    }
  }
  // Proves ASP-033.
  runFor(3000);
  show();
  if (!airMap->watch.on) wrong("the zone ahead is not told of again after the map");
  simMoved();
  if (airMap->watch.on || airMap->in.count) wrong("the simulator's move left what was told of standing");
  airspace::publish(nullptr);
  show();
  if (failures == before) puts("Airspace: what shows at each range and height, the horizon, the strip's cells, whom to call, the tap, the map's note.");
}

// The line under a caution's or an advisory's banner: its figures hold still, an alert kept up past its
// condition keeps the line it had, and TERRAIN N/A's does not follow a laser return that comes and goes.
void alertLineChecks() {
  auto lineIs = [](const char* when, const std::string& want) {
    const char* line = alertDetail();
    if (line && want == line) return;
    printf("FAIL alert line, %s: \"%s\", not \"%s\"\n", when, line ? line : "none", want.c_str());
    failures++;
  };
  // The alert as if decided, nothing else about it: the line is worked out from the readings shown.
  auto put = [](const char* name) {
    const AlertSpec* spec = alertSpec(name);
    assert(spec && spec->level != PanelAlerts::Warning);
    alerts = PanelAlerts{};
    alerts.text = spec->text;
    alerts.level = spec->level;
    alerts.since = millis();
  };
  simulatorFlight();
  show();
  detailFigures = DetailFigures{};

  // Proves ALR-023.
  // Every measured figure of a line is steady, not only SINK RATE's, DON'T SINK's and GLIDEPATH's: it moves
  // once the reading is more than three quarters of a step from the figure shown. BANK ANGLE read 50 and 51
  // degrees by turns at 50.5, and ALTITUDE 200 and 210 ft at 205.
  put("BANK ANGLE");
  shown.att = true;
  shown.bank = 50;
  lineIs("bank 50.0", "Bank 50" DEG " right " DOT " limit 45" DEG);
  shown.bank = 50.6f;
  lineIs("bank 50.6 after 50.0", "Bank 50" DEG " right " DOT " limit 45" DEG);
  shown.bank = 50.8f;
  lineIs("bank 50.8", "Bank 51" DEG " right " DOT " limit 45" DEG);
  shown.bank = 50.3f;
  lineIs("bank 50.3 after 51", "Bank 51" DEG " right " DOT " limit 45" DEG);
  shown.bank = -50.6f;
  lineIs("bank 50.6 left", "Bank 51" DEG " left " DOT " limit 45" DEG);

  put("PITCH HIGH");
  shown.pitch = 27;
  lineIs("nose 27.0", "Nose 27" DEG " up " DOT " limit 25" DEG);
  shown.pitch = 27.6f;
  lineIs("nose 27.6 after 27.0", "Nose 27" DEG " up " DOT " limit 25" DEG);
  shown.pitch = 27.8f;
  lineIs("nose 27.8", "Nose 28" DEG " up " DOT " limit 25" DEG);

  put("ALTITUDE");
  director.on = true;
  director.selectedAltitude = 3000;
  shown.alt = true;
  shown.altFt = 3200;
  lineIs("200 ft above the altitude held", "200 ft above 3,000");
  shown.altFt = 3205.9f;
  lineIs("205.9 ft above after 200", "200 ft above 3,000");
  shown.altFt = 3208;
  lineIs("208 ft above", "210 ft above 3,000");
  shown.altFt = 2794;
  lineIs("206 ft below", "210 ft below 3,000");
  // Below a step-down fix's altitude on a final.
  alerts.belowStep = true;
  alerts.stepFloorFt = 1220;
  snprintf(alerts.stepFix, sizeof(alerts.stepFix), "HITUT");
  shown.altFt = 1050;
  lineIs("170 ft below the step", "170 ft below 1,220 until HITUT");
  shown.altFt = 1044.1f;
  lineIs("175.9 ft below the step after 170", "170 ft below 1,220 until HITUT");
  shown.altFt = 1042;
  lineIs("178 ft below the step", "180 ft below 1,220 until HITUT");
  director.disengage();

  // Proves part of ALR-047.
  // With no escape flown, TERRAIN's line is the phase and the clearance held to.
  put("TERRAIN");
  {
    assert(!director.escaping());
    const TerrainLook was = terrainLook;
    terrainLook.looking = true;
    terrainLook.cautionFt = 300;
    std::string phase = clearance::phaseName(clearance::Phase(terrainLook.phase));
    phase[0] = char(toupper(phase[0]));
    lineIs("300 ft clearance", phase + " " DOT " 300 ft clearance");
    terrainLook.cautionFt = 305.9f;
    lineIs("305.9 ft clearance after 300", phase + " " DOT " 300 ft clearance");
    terrainLook.cautionFt = 308;
    lineIs("308 ft clearance", phase + " " DOT " 310 ft clearance");
    terrainLook = was;
  }

  put("CAUTION SPEED");
  assert(aircraft.cautionKt > 0 && aircraft.stallKt > 0);
  std::string vno = fmt(" kt " DOT " VNO %ld kt", lroundf(aircraft.cautionKt));
  shown.ias = true;
  shown.iasKt = 150;
  lineIs("150.0 kt", "150" + vno);
  shown.iasKt = 150.6f;
  lineIs("150.6 kt after 150", "150" + vno);
  shown.iasKt = 150.8f;
  lineIs("150.8 kt", "151" + vno);

  // The load to a tenth of a g, and the stall speed for the load as it is written.
  put("AIRSPEED LOW");
  auto stallAt = [](float g) {
    return std::string(fmt("Flaps-up stall %ld kt at %.1f g", lroundf(aircraft.stallKt * sqrtf(g)), g));
  };
  alerts.loadNow = alerts.loadBefore = 1.4f;
  lineIs("1.40 g", stallAt(1.4f));
  alerts.loadNow = alerts.loadBefore = 1.46f;
  lineIs("1.46 g after 1.4", stallAt(1.4f));
  alerts.loadNow = alerts.loadBefore = 1.48f;
  lineIs("1.48 g", stallAt(1.5f));
  alerts.loadNow = alerts.loadBefore = 1.0f;
  lineIs("1.00 g", fmt("Flaps-up stall %ld kt", lroundf(aircraft.stallKt)));
  alerts.loadNow = alerts.loadBefore = 1.06f;
  lineIs("1.06 g after 1.0", fmt("Flaps-up stall %ld kt", lroundf(aircraft.stallKt)));

  put("ATT DISAGREE");
  {
    const GpsAttitude was = gpsAttitude;
    gpsAttitude.bankError = 15;
    gpsAttitude.bank = 20;
    lineIs("GPS bank 20.0", "GPS says 20" DEG " right bank");
    gpsAttitude.bank = 20.6f;
    lineIs("GPS bank 20.6 after 20", "GPS says 20" DEG " right bank");
    gpsAttitude.bank = 20.8f;
    lineIs("GPS bank 20.8", "GPS says 21" DEG " right bank");
    gpsAttitude = was;
  }

  put("IAS DISAGREE");
  {
    float gapWas = positionKeeper.airspeedGapKt, tasWas = shown.tasKt;
    float ratio = airTemp.ratio;  // True over indicated, as the line takes it.
    shown.tas = true;
    positionKeeper.airspeedGapKt = 0;
    shown.tasKt = 111 * ratio;
    lineIs("GPS speed 111 kt", "GPS and wind say 110 kt " DOT " fly pitch and power");
    shown.tasKt = 113.4f * ratio;
    lineIs("GPS speed 113.4 kt after 110", "GPS and wind say 110 kt " DOT " fly pitch and power");
    shown.tasKt = 114.2f * ratio;
    lineIs("GPS speed 114.2 kt", "GPS and wind say 115 kt " DOT " fly pitch and power");
    positionKeeper.airspeedGapKt = gapWas;
    shown.tasKt = tasWas;
  }

  // The two that were steady already, and the two advisories with a measured figure.
  put("SINK RATE");
  shown.vs = true;
  shown.vsFpm = -2400;
  shown.gpsAglFt = 1500;
  lineIs("2,400 fpm down at 1,500 ft", "2,400 fpm down " DOT " 1,500 ft above ground");
  shown.vsFpm = -2430;
  shown.gpsAglFt = 1494;
  lineIs("2,430 fpm down at 1,494 ft after those", "2,400 fpm down " DOT " 1,500 ft above ground");
  shown.vsFpm = -2440;
  shown.gpsAglFt = 1492;
  lineIs("2,440 fpm down at 1,492 ft", "2,450 fpm down " DOT " 1,490 ft above ground");
  put("DON'T SINK");
  alerts.highestFt = 900;
  shown.altFt = 800;
  lineIs("100 ft lost", "100 ft lost in the climb-out");
  shown.altFt = 794;
  lineIs("106 ft lost after 100", "100 ft lost in the climb-out");
  shown.altFt = 792;
  lineIs("108 ft lost", "110 ft lost in the climb-out");
  put("APPROACHING MINIMUMS");
  {
    const approach::Minimums was = flown.flyer.minimums;
    flown.flyer.minimums.altitudeFt = 770;
    flown.flyer.minimums.decision = true;
    shown.altFt = 870;
    lineIs("100 ft above the minimums", "100 ft above DA 770");
    shown.altFt = 864;
    lineIs("94 ft above after 100", "100 ft above DA 770");
    shown.altFt = 862;
    lineIs("92 ft above", "90 ft above DA 770");
    flown.flyer.minimums = was;
  }
  put("CHECK ALTIMETER");
  {
    const GpsAltitudeCheck was = gpsAltitudeCheck;
    gpsAltitudeCheck.settingOff = true;
    gpsAltitudeCheck.suggested = 2991;
    gpsAltitudeCheck.steadyFt = -380.2f;
    lineIs("reads 380.2 ft high", "Reads 380 ft high " DOT " GPS suggests 29.91");
    gpsAltitudeCheck.steadyFt = -380.6f;
    lineIs("reads 380.6 ft high after 380", "Reads 380 ft high " DOT " GPS suggests 29.91");
    gpsAltitudeCheck.steadyFt = -380.9f;
    lineIs("reads 380.9 ft high", "Reads 381 ft high " DOT " GPS suggests 29.91");
    gpsAltitudeCheck = was;
  }

  // Proves ALR-018.
  // A caution kept up its 2 s after its condition ends keeps the line it had. Banked 50 degrees, then rolled
  // out to 10 within the second: BANK ANGLE is still up, and still says the 50 it came up for, not "Bank 10".
  simulatorFlight();
  flight.bank = 50;
  flight.pitch = 4;
  show();
  assert(alerts.text && !strcmp(alerts.text, "BANK ANGLE"));
  hostMillis += 600;
  show();
  lineIs("banked 50", "Bank 50" DEG " right " DOT " limit 45" DEG);
  flight.bank = 10;
  hostMillis += 400;
  show();
  assert(alerts.text && !strcmp(alerts.text, "BANK ANGLE") && fabsf(shown.bank - 10) < 1);
  lineIs("BANK ANGLE kept, the wings back at 10", "Bank 50" DEG " right " DOT " limit 45" DEG);
  hostMillis += 600;
  show();
  lineIs("BANK ANGLE kept, 0.6 s on", "Bank 50" DEG " right " DOT " limit 45" DEG);
  // Well past the limit again while it is kept: its condition is there again, and the line is the reading's.
  flight.bank = 52;
  hostMillis += 200;
  show();
  assert(alerts.text && !strcmp(alerts.text, "BANK ANGLE"));
  lineIs("BANK ANGLE again at 52", "Bank 52" DEG " right " DOT " limit 45" DEG);
  flight.bank = 5;
  hostMillis += 2500;
  show();
  assert(!alerts.text && !alertDetail());

  // Proves ALR-094.
  // TERRAIN N/A's line says "laser below" while the laser has the height. A return that comes and goes five
  // times a second, as near the top of the laser's reach, does not change the line; the laser gone 2 s does,
  // once, and back 2 s puts it back.
  {
    const TerrainNotice noticeWas = terrainNotice;
    const AirGround groundWas = airGroundState;
    HeightSource sourceWas = shown.heightSource;
    uint32_t frameWas = frameNow;
    put("TERRAIN N/A");
    terrainNotice.why = TerrainNotice::NoPosition;
    airGroundState.state = AirGround::Airborne;
    shown.heightSource = HeightSource::Laser;
    std::string with = "No GPS position or track " DOT " laser below", without = "No GPS position or track";
    lineIs("TERRAIN N/A with the laser returning", with);
    int changes = 0;
    std::string last = with;
    auto step = [&](uint32_t ms, HeightSource source) {
      frameNow += ms;
      shown.heightSource = source;
      const char* line = alertDetail();
      if (!line || last != line) changes++, last = line ? line : "";
    };
    for (int i = 0; i < 35; i++) step(200, i % 2 ? HeightSource::Laser : HeightSource::Gps);
    if (changes) printf("FAIL alert line: TERRAIN N/A's changed %d times in 7 s of a flickering laser\n", changes), failures++;
    for (int i = 0; i < 19; i++) step(100, HeightSource::Gps);
    if (changes || last != with)
      printf("FAIL alert line: TERRAIN N/A's is \"%s\" with the laser gone 1.9 s\n", last.c_str()), failures++;
    for (int i = 0; i < 10; i++) step(100, HeightSource::Gps);
    if (changes != 1 || last != without)
      printf("FAIL alert line: TERRAIN N/A's is \"%s\" after %d changes, the laser gone 2.9 s\n", last.c_str(), changes),
          failures++;
    for (int i = 0; i < 30; i++) step(100, HeightSource::Laser);
    if (changes != 2 || last != with)
      printf("FAIL alert line: TERRAIN N/A's is \"%s\" after %d changes, the laser back 3 s\n", last.c_str(), changes),
          failures++;
    // Up again later with no laser: it starts as the laser is then.
    alerts.since += 5000;
    frameNow += 5000;
    shown.heightSource = HeightSource::Gps;
    lineIs("TERRAIN N/A up again without the laser", without);
    terrainNotice = noticeWas;
    airGroundState = groundWas;
    shown.heightSource = sourceWas;
    frameNow = frameWas;
  }
  alerts = PanelAlerts{};
  detailFigures = DetailFigures{};
  laserBelowNote = LaserBelowNote{};
}

// The outside air's stand-ins (AirTempFeed, Ahrs.h), last: they leave the cruise behind them.
void airTempScenes() {
  // Cruising with the SHT41 gone: the pod's chip stands in, corrected by what it read beside the SHT41
  // (AirTempFeed), and the foot of the airspeed tape says so. Then the pod page with it.
  liveCruise();
  {
    uint32_t t = millis();
    airTemp = AirTempFeed{};
    for (int i = 0; i < 600; i++) airTemp.update(t + 100 * i, liveIas, 846, -6.1f, -0.4f, 23);
    airTemp.update(t + 60000, liveIas, 846, NAN, -0.4f, 23);
    probeAirC = outsideHumidity = NAN;
    hostPod.reply.sensors &= ~PodLink::AirTemp;
    hostPod.reply.temperatureCentiC = -40;
    outsideAirC = airTemp.celsius;
    airTempStandIn = "OAT POD BOX";
  }
  show();
  assert(shown.tas && fabsf(shown.tasKt - airTemp.tasKt(liveIas)) < .01f);
  save("live-oat-pod-box");
  // Proves SNS-120, part of SNS-121.
  // Systems, Outside air: the stand-in's figure in amber in the list, which one it is, and where the detail says
  // it is taken from.
  page = Settings;
  tab = SystemsTab;
  systemRow = airRow;
  paint();
  {
    std::vector<std::string> seen = textsDrawn();
    assert(wasDrawn(seen, "Pod box stands in") && rowValue(seen, "Taken from") == airTempSourceText());
    assert(rowValue(seen, "SHT41 reads") != "" && rowValue(seen, "Humidity") == DASH DASH);
  }
  save("settings-systems-air-pod-box");
  systemRow = 0;
  page = Instrument;
}
// ---- The compass's installation calibration ---------------------------------------------------
// Settings, Calibrate: the swing taken through the panel's own feed (updateAirInstruments), fitted, kept
// across a power-off; the sensor's own magnetometer calibration off while it is kept; and from the next
// power-up a magnetic heading within seconds standing still, the sensor rating itself unreliable throughout.
void compassChecks() {
  int before = failures;
  liveBench();
  page = Settings;
  tab = CalibrateTab;
  fieldCheck = FieldCheck{};
  installedHeading.reset();
  compassInstall = compass::Install{};
  wmm::Field w = wmm::field(gps.latitude, gps.longitude, 0, 2026.9);
  north.fieldHorizontalUt = float(hypot(w.north, w.east) * .001);
  north.fieldDownUt = float(w.down * .001);
  const float H = north.fieldHorizontalUt, Z = north.fieldDownUt;
  const float iron[3] = {21, -9, 6};  // The installation's own field, in the sensor's frame.
  // The sensor says its own calibration is unreliable, and gives no calibrated field.
  cabin.magQuality = cabin.fieldQuality = 0;
  cabin.magnetic = 200;
  cabin.fieldAt = 0;
  cabin.rawPose = Rotation{};
  int step = 0;
  // One 20 ms sample, the unit level with its nose at magnetic `heading`: north is seen at that angle to the
  // left of the nose. The gyro's yaw has its own zero.
  auto sample = [&](float heading) {
    hostMillis += 20;
    step++;
    uint32_t now = millis();
    float h = heading * .017453292f;
    cabin.rawField[0] = H * cosf(h) + iron[0] + .3f * sinf(step * 1.7f);
    cabin.rawField[1] = H * sinf(h) + iron[1] + .3f * cosf(step * 2.3f);
    cabin.rawField[2] = -Z + iron[2] + .3f * sinf(step * 3.1f);
    cabin.yaw = remainderf(heading - 30, 360);
    cabin.poseAt = cabin.rawFieldAt = cabin.magAt = cabin.accelAt = cabin.gyroAt = now;
    gps.updated = gps.lastByte = now;
    hand = cabin;  // Live: the panel's own sensor is the cabin's.
    updateAirInstruments();
  };
  calibrationRow = CompassCal;
  sample(10);
  paint();
  save("settings-calibrate-compass");
  SIM_CHECK(hostMagSelfCalibration && !compassInstall.valid(), "no calibration kept: the sensor's own is on");
  // Proves SNS-131.
  // The swing: half a circle is not enough to fit.
  press(CompassSwing);
  SIM_CHECK(compassSwing && compassSwing->active, "the swing did not start");
  for (int i = 0; i <= 1500; i++) sample(10 + 180.f * i / 1500);
  paint();
  save("settings-calibrate-compass-swing");
  drawPage();
  SIM_CHECK(targetFor(CompassFit) < 0, "Fit now offered at half a circle");
  act(CompassFit, 0);
  SIM_CHECK(compassSwing->active && !compassInstall.valid() && compassSwing->coveredDeg() < 330,
            "fitted from half a circle: %d degrees", compassSwing->coveredDeg());
  // The rest of the circle: it finishes by itself, is kept, and the sensor's own calibration is turned off.
  for (int i = 1; i <= 1600; i++) sample(190 + 190.f * i / 1600);
  stepPanel(millis());
  SIM_CHECK(!compassSwing->active && compassInstall.valid() && !hostMagSelfCalibration,
            "a full circle: active %d, kept %d (%s)", compassSwing->active, compassInstall.valid(), compassNote);
  SIM_CHECK(fabsf(compassInstall.offset[0] - iron[0]) < 1.5f && fabsf(compassInstall.offset[1] - iron[1]) < 1.5f &&
                fabsf(compassInstall.offset[2] - iron[2]) < 1.5f,
            "the offset found: %.1f, %.1f, %.1f uT", compassInstall.offset[0], compassInstall.offset[1],
            compassInstall.offset[2]);
  // Proves SNS-129.
  // Off and on again, standing still at 250: kept, and magnetic within 6 s with no turn, the sensor rating
  // itself unreliable all the while. An estimate while it settles.
  compassInstall = compass::Install{};
  hostMagSelfCalibration = true;
  installedHeading.reset();
  loadPanelSettings();
  SIM_CHECK(compassInstall.valid() && !hostMagSelfCalibration, "the calibration was not kept across a power-off");
  page = Settings;
  tab = CalibrateTab;
  for (int i = 0; i < 150; i++) sample(250);
  SIM_CHECK(cabinHeading.installed && cabinHeading.source == NorthRef::Estimate,
            "3 s after power-up: %s, installed %d", cabinHeading.label(), cabinHeading.installed);
  paint();
  save("settings-calibrate-compass-settling");
  for (int i = 0; i < 150; i++) sample(250);
  SIM_CHECK(cabinHeading.installed && cabinHeading.source == NorthRef::Magnetic &&
                fabsf(remainderf(cabinHeading.degrees - 250, 360)) < 3,
            "6 s after power-up: %s %.1f", cabinHeading.label(), cabinHeading.degrees);
  paint();
  save("settings-calibrate-compass-installed");
  // A right turn of 60 degrees in 10 s: the gyro's, within 3 degrees all through.
  float worst = 0;
  for (int i = 1; i <= 500; i++) {
    sample(250 + 60.f * i / 500);
    worst = fmaxf(worst, fabsf(remainderf(cabinHeading.degrees - (250 + 60.f * i / 500), 360)));
  }
  SIM_CHECK(cabinHeading.source == NorthRef::Magnetic && worst < 3, "through a turn: %s, %.1f degrees out at worst",
            cabinHeading.label(), worst);
  // Cleared, with a second touch: the sensor's own calibration again, and no magnetic heading from the field.
  press(CompassClear);
  SIM_CHECK(confirmCompassClear && compassInstall.valid(), "the first touch cleared it");
  paint();
  save("settings-calibrate-compass-clear");
  press(CompassClear);
  SIM_CHECK(!compassInstall.valid() && hostMagSelfCalibration, "the second touch did not clear it");
  for (int i = 0; i < 50; i++) sample(310);
  SIM_CHECK(!cabinHeading.installed && cabinHeading.source != NorthRef::Magnetic, "cleared, still %s",
            cabinHeading.label());
  page = Instrument;
  if (failures == before) puts("Compass: swung, kept, magnetic from power-up, cleared.");
}
// What the panel draws that the phone mirrors from what it is told (PhoneLinkChecks holds the messages to it):
// the director in a recovery, the three states of a view with no attitude, and the chips of the pilot's choices.
// Last, so the screens before them are drawn at the same moments as before.
void phoneParityScenes() {
  // Proves part of ALR-115.
  // A recovery with targets set: the box, its count and the director's magenta notches on the heading strip and
  // the altitude tape go with it, and the warning's chevrons are the one thing to follow.
  simulatorFlight();
  show();
  changeHeading(normalHeading(shown.heading + 90));
  changeAltitude(shown.altFt + 1500);
  for (int i = 0; i < 20; i++) {
    hostMillis += 50;
    paint();
  }
  assert(director.on && boxCue.upset == 0 && directorTurn(shown, turnCue).show > .5f);
  flight.bank = 48;
  flight.pitch = -22;
  flight.vertical = -2400 * flight.foot / 60;
  show();
  hostMillis += 590;
  show();
  assert(alerts.recovery() && boxCue.upset == 1 && directorTurn(shown, turnCue).show == 0);
  save("flight-director-recovery");
  director.disengage();

  // The three states of a view with no attitude, composed once (viewWords) for the panel and the phone.
  // Restarted in a turn: the attitude is there and still being found. Ice, and not a failure.
  simulatorFlight();
  show();
  shown.att = false, shown.attAligning = true;
  drawPage();
  assert(viewWords(shown).aligning && wasDrawn(textsDrawn(), "ATTITUDE ALIGNING"));
  save("flight-attitude-aligning");
  shown.attAligning = false;
  drawPage();
  assert(!viewWords(shown).aligning && wasDrawn(textsDrawn(), "ATTITUDE"));
  save("flight-attitude-failed");

  // The chips the pilot's own choices and the heading's references put on the view: amber for a fault, ice for
  // a mode chosen, written as the panel's chips are, with no colon.
  simulatorFlight();
  show();
  {
    auto keptVerdict = headingFusion.verdict;
    auto keptCompass = headingFusion.compassRef;
    headingFusion.verdict = compass::HeadingFusion::GpsOut;
    terrainInhibit = true, landingHere.on = true;
    // Proves SNS-143.
    // No compass to be the heading's (a car's bent field): the GPS left out is not HDG COMPASS.
    headingFusion.compassRef.reset();
    drawPage();
    assert(!wasDrawn(textsDrawn(), "HDG COMPASS"));
    headingFusion.compassRef.theta = 0, headingFusion.compassRef.P = 4;
    drawPage();
    std::vector<std::string> said = textsDrawn();
    assert(wasDrawn(said, "HDG COMPASS") && wasDrawn(said, "TERRAIN INHIBIT") && wasDrawn(said, "LANDING HERE"));
    save("flight-chips");
    headingFusion.verdict = keptVerdict, headingFusion.compassRef = keptCompass, terrainInhibit = false, landingHere = LandingHere{};
  }
}
int main(int argc, char** argv) {
  if (argc > 1) folder = argv[1];
  for (int i = 0; i < guard; i++) memory[i] = memory[guard + W * H + i] = 0xdead;
  frame = memory + guard;
  loadPanelSettings();
  frameRate = 42;
  flightScenes();
  startupScenes();
  heldLogChecks();
  settingsScenes();
  blackboxScenes();
  directScenes();
  approachScenes();
  fullPackScenes();
  directorScenes();
  heldScenes();
  timeToGoScenes();
  displayScenes();
  escapeAndLostScenes();
  escapeAlertScenes();
  loadScenes();
  gpsTapScenes();
  alertLogScenes();
  clockScenes();
  nearestBarScenes();
  tunnelShapeScenes();
  speedReferenceScenes();
  gpsScenes();
  heightScenes();
  glideScenes();
  flightTouch();
  slipChecks();
  memoryChecks();
  navigationChecks();
  attitudeSweep();
  airspaceFlightScenes();
  airspaceRuleChecks();
  // The recorded session goes beside this program, for tools/blackbox.py check.
  std::string self = argv[0], dir = self.find_last_of("/\\") == std::string::npos ? "." : self.substr(0, self.find_last_of("/\\"));
  blackboxRecording(dir + "/blackbox-sim.BIN");
  approachJoinChecks();
  simulatorSensorChecks();
  attitudeCrossCheck();
  terrainNoticeChecks();
  departureChecks();
  podStateChecks();
  alertLineChecks();
  airTempScenes();
  compassChecks();
  phoneParityScenes();
  if (failures) return 1;
  puts("Screens rendered inside the frame. Controls, navigation, flight director, glide, memory, slip and blackbox checks passed.");
  return 0;
}
