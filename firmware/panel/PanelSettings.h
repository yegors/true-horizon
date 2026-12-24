#pragma once
// Settings, in nine groups: what you set for a flight, the aircraft's own speeds and call sign,
// what every sensor reports, the calibrations, the wireless pod, the flight recorder, the nav
// data and where it is, the card, and the phone that runs the True Horizon app.

bool confirmClear = false, confirmForget = false, confirmZero = false, podStorageError = false;
bool settingsUnsaved = false;  // The last change could not be stored.
char zeroNote[64] = "";
int systemRow = 0;
int calibrationRow = 0;  // The calibration told in full on Calibrate.
constexpr int calibrationRows = 5;
// The Systems list, in two groups: what is in the panel itself, then what is out on the sensor pod (podFirstRow
// on), in the order the Sensor pod page lists them.
// The pod's are an MK1-B's (hardware/breakout-build): two airspeed sensors on the one pitot line, and a cell
// with a power monitor. An MK1 pod has neither the second sensor nor the monitor, and says so.
enum SystemsRow : int {
  attitudeRow, compassRow, cabinPressureRow, lightRow, gpsRow, batteryRow, terrainRow,
  pitotRow, secondAirRow, podStaticRow, airRow, laserRow, podPowerRow, systemRows
};
constexpr int podFirstRow = pitotRow;
bool confirmInhibit = false;  // The Terrain row's INHIBIT key, tapped once.
int aircraftRow = 7;  // The figure open, whose minus and plus keys change it: VREF to begin with.
constexpr int aircraftFigures = 14;
float* aircraftFigure(int index);  // PanelActions.h
bool confirmAircraftReset = false;
float modelYear();  // PanelActions.h
NearbyPod displayedPods[3]{};
bool confirmForgetPhone = false;
void phoneTab();  // PhoneScreen.h
void forgetPhone();
// The page is laid on one grid (PanelUi.h): the head across the top, the groups in a rail down the
// left with a hairline at its right edge, and the group's own cells to the right of that line.
// Text and keys keep to the same two margins on every group.
constexpr int railW = slotW, railTop = headH + 1, railPitch = 44, setX = railW + 1, setL = setX + 16, setR = W - 16;
constexpr int setMid = setX + (W - setX) / 2;  // The line between a group's two columns.
// A temperature to a tenth, with a true minus.
const char* celsiusText(float c, bool unit = true) {
  return fmt("%s%.1f%s", c <= -.05f ? MINUS : "", fabsf(c), unit ? " " DEG "C" : "");
}
// Where the outside air's temperature comes from (AirTempFeed, Ahrs.h), in a word or two.
const char* airTempSourceText() {
  switch (airTemp.source) {
    case AirTempSource::Probe: return "SHT41";
    case AirTempSource::PodChip:
      return airTemp.probeDoubted ? "Pod box: SHT41 doubted" : airTemp.chipLearned ? "Pod box, corrected" : "Pod box";
    case AirTempSource::Cabin: return airTemp.cabinLearned ? "Cabin, corrected" : "Cabin";
    default: return "Nothing";
  }
}
static_assert(railTop + tabCount * railPitch <= H, "the rail fits the page");

// The pod the instruments read (sourcePod, AirFeed.h): the paired one, or the simulator's while it flies. The
// pages that say what the pod reads show that one. They showed the paired pod always, so with the simulator
// flying a failed airspeed sensor, Systems said the real pod's was receiving, or that there was none.
const PodStatus& shownPod() {
  return live ? framePod : simSensors.pod;
}
void settingsShell(const char* title, const char* subtitle, int room = closeX) {
  targetCount = 0;
  backdrop();
  fill(0, railTop, railW, H - railTop, rail);
  pageHead("SETTINGS", *subtitle ? fmt("%s " DOT " %s", title, subtitle) : title, CloseSettings, room);
  vline(railW, railTop, H);
  static const char* const names[] = {"Flight", "Aircraft", "Systems", "Calibrate", "Sensor pod", "Blackbox", "Nav data", "Storage", "Phone"};
  static_assert(sizeof(names) / sizeof(*names) == tabCount, "a name for each group");
  for (int i = 0; i < tabCount; i++) {
    int y = railTop + i * railPitch, mid = y + railPitch / 2;
    bool active = i == tab;
    rowGround(0, y, railW, railPitch - 1, active);
    uint16_t c = active ? ice : dim;
    switch (i) {
      case FlightTab: iconPlane(26, mid, c); break;
      case AircraftTab: iconSpeeds(26, mid, c); break;
      case SystemsTab: iconPulse(26, mid, c); break;
      case CalibrateTab: iconTarget(26, mid, c); break;
      case PodTab: iconRadio(26, mid - 3, c); break;
      case BlackboxTab: iconRecorder(26, mid, c); break;
      case NavDataTab: iconLayers(26, mid, c); break;
      case StorageTab: iconCard(26, mid, c); break;
      default: iconPhone(26, mid, c);
    }
    textMid(b15s, 50, mid, names[i], active ? ice : ink);
    // The recorder has something to say: the dot that was on the Menu key, on its group.
    if (i == BlackboxTab && blackbox::attention) circle(railW - 16, mid, 3.5f, amber);
    target(0, y, railW, railPitch, SelectTab, i);
  }
}
// A setting's name and a line about it, at the left of its row.
inline void settingName(int x, int top, int h, const char* name, const char* about, uint16_t strong = ink, uint16_t soft = dim) {
  if (about && *about) {
    text(b15s, x, top + h / 2 - 3, name, strong);
    text(b13, x, top + h / 2 + 16, about, soft);
  } else
    textMid(b15s, x, top + h / 2, name, strong);
}

// ---- Flight ---------------------------------------------------------------------------------
// What is set for a flight and changed during it, one setting a row as every list of settings is: its name and
// what it does at the left, its keys in one column at the right, as wide on every row. The altimeter first and
// largest; then the display and the sound; then what the terrain alerting does. What is set once for the
// installation is in Calibrate; what the aircraft is, in Aircraft; what a sensor shows, in Systems.
bool airspaceExpired();                // AirspaceMap.h
const char* airDate(uint32_t yyyymmdd);
constexpr int controlW = 264, controlX = setR - controlW;  // The column every row's keys are in.
// A group's name over its rows, and the hairline under it.
inline int settingsGroup(int y, const char* name) {
  constexpr int bandH = 28;
  label(setL, y + 19, name, faint);
  hline(setX, W, y + bandH);
  return y + bandH + 1;
}
void flightTab() {
  settingsShell("Flight", "");
  // The altimeter setting, the one figure set on every flight: the first row, and the largest.
  constexpr int a = railTop, b = a + 96;
  label(setL, a + 24, "ALTIMETER SETTING");
  int end = text(k40, setL, a + 68, fmt("%d.%02d", baroSetting / 100, baroSetting % 100), ink);
  text(b15, end + 8, a + 68, "inHg", dim);
  if (settingsUnsaved)
    text(b13, setL, a + 87, "Storage unavailable. This lasts until power-off.", amber);
  else if (shown.alt)
    text(b13, setL, a + 87, fmt("Indicated altitude %s ft", thousands(lroundf(shown.altFt))), dim);
  else
    text(b13, setL, a + 87, "No altitude source", dim);
  constexpr int stepW = 64, altKeyY = a + 24;
  key(controlX, altKeyY, stepW, 48, MINUS, BaroNudge, 0, baroSetting > minBaro ? Plain : Disabled, true, b20);
  key(controlX + stepW - 1, altKeyY, stepW, 48, "+", BaroNudge, 1, baroSetting < maxBaro ? Plain : Disabled, true, b20);
  key(controlX + 2 * stepW - 2, altKeyY, controlW - 2 * stepW + 2, 48, "STD 29.92", BaroQuickStandard, 0,
      baroSetting == standardBaro ? Selected : Plain);
  hline(setX, W, b);

  constexpr int rowH = 45, keyH = 37, keyY = (rowH - keyH) / 2;
  auto row = [&](int y) {
    hline(setX, W, y + rowH);
    return y + rowH + 1;
  };
  // The glass and the sound.
  int y = settingsGroup(b, "DISPLAY AND SOUND");
  settingName(setL, y, rowH, "Brightness", autoBrightness ? "Following the cabin's light" : "Set by hand, or AUTO");
  {
    constexpr int autoW = 72, nudgeW = 52;
    key(controlX, y + keyY, autoW, keyH, "AUTO", ToggleAutoBrightness, 0, autoBrightness ? Selected : Plain);
    int x = controlX + autoW + 8;
    key(x, y + keyY, nudgeW, keyH, MINUS, Dimmer, 0, !autoBrightness && brightness > 10 ? Plain : Disabled, true, b20);
    valueCell(x + nudgeW - 1, y + keyY, setR - nudgeW - x - nudgeW + 2, keyH, fmt("%u %%", brightness), autoBrightness ? dim : ink);
    key(setR - nudgeW, y + keyY, nudgeW, keyH, "+", Brighter, 0, !autoBrightness && brightness < 100 ? Plain : Disabled, true, b20);
  }
  y = row(y);
  settingName(setL, y, rowH, "Alert volume", soundLevel ? "Heard as it is chosen" : "Warnings and terrain still at Low",
              ink, soundLevel ? dim : amber);
  segmented(setR, y + keyY, controlW, keyH, soundLevelNames, int(soundLevels), int(soundLevel), SetSound);
  y = row(y);
  // Roll, pitch and yaw, the filter's trust in the accelerometer, the compass's quality and the slip, in figures
  // along the foot of the flight display.
  settingName(setL, y, rowH, "Data line", "Attitude and sensor figures, under the view");
  offOn(setR, y + keyY, keyH, showTelemetry, ToggleTelemetry, 0, true, controlW);
  y = row(y);

  // The terrain alerting: the call on the way down, and the two modes that leave it off, each in ice while it
  // is on, as its chip on the flight display is. The inhibit: the terrain store's alerts off, for a field the
  // database does not know; a second tap confirms it. Driving (drivingMode, PanelState.h): the panel in a car,
  // never airborne.
  y = settingsGroup(y - 1, "TERRAIN ALERTS");
  settingName(setL, y, rowH, "Height call", "Said once, over the runway, on the way down");
  {
    static const char* const calls[] = {"Off", "300", "400", "500"};
    int chosen = 0;
    for (int i = 0; i < 4; i++)
      if (heightCallFt == heightCalls[i]) chosen = i;
    segmented(setR, y + keyY, controlW, keyH, calls, 4, chosen, SetHeightCall);
  }
  y = row(y);
  settingName(setL, y, rowH, "Terrain inhibit", terrainInhibit ? "Terrain and obstacle alerts off until ended"
                                                                : "Silences terrain and obstacle alerts",
              terrainInhibit ? ice : ink);
  key(controlX, y + keyY, controlW, keyH, terrainInhibit ? "End inhibit" : confirmInhibit ? "Confirm inhibit" : "Inhibit",
      TerrainInhibit, 0, terrainInhibit ? Selected : confirmInhibit ? Danger : Plain);
  y = row(y);
  settingName(setL, y, rowH, "Driving mode", "In a car: never airborne, no terrain alerts", drivingMode ? ice : ink);
  offOn(setR, y + keyY, keyH, drivingMode, ToggleDriving, 0, true, controlW);
}

// ---- Storage --------------------------------------------------------------------------------
// The card and what is on it, then what the firmware carries. One row a store: a swatch that is its
// colour in the bar, its name, what it holds, its date and its size. Amber where a store is missing
// or out of date.
// ---- Nav data -------------------------------------------------------------------------------
// Days since 1 March of year 0, for the age of a date.
inline long civilDays(int y, int m, int d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy;
}
// The date a count of days names, as YYYY-MM-DD.
inline void civilDate(long days, int& y, int& m, int& d) {
  long era = (days >= 0 ? days : days - 146096) / 146097, doe = days - era * 146097;
  long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  long mp = (5 * doy + 2) / 153;
  d = int(doy - (153 * mp + 2) / 5 + 1);
  m = int(mp < 10 ? mp + 3 : mp - 9);
  y = int(yoe + era * 400 + (m <= 2));
}
// The first day of an AIRAC cycle, "2612" (the twelfth of 2026): every 28 days from 22 January 2026,
// numbered from one within each year. Empty for what is not a cycle.
const char* airacDate(const char* cycle) {
  int yy = 0, n = 0;
  if (!cycle || strlen(cycle) != 4 || sscanf(cycle, "%2d%2d", &yy, &n) != 2 || n < 1 || n > 14) return "";
  int year = 2000 + yy, y, m, d;
  long day = civilDays(2026, 1, 22);
  auto yearOf = [&](long t) { civilDate(t, y, m, d); return y; };
  while (yearOf(day) < year) day += 28;
  while (yearOf(day - 28) >= year) day -= 28;
  day += 28L * (n - 1);
  if (yearOf(day) != year) return "";
  return fmt("%04d-%02d-%02d", y, m, d);
}
// Today, from the GPS or the last fix that carried a date; 0 when neither has one.
inline long todayDays() {
  if (gps.hasDate() && gps.year >= 2025) return civilDays(gps.year, gps.month, gps.day);
  if (lastFix.known && lastFix.dated && lastFix.year >= 2025) return civilDays(lastFix.year, lastFix.month, lastFix.day);
  return 0;
}
// "6 days old", "3 weeks old", "4 months old", "2 years old"; empty without today or a date.
const char* ageWords(const char* date) {
  int y = 0, m = 0, d = 0;
  long today = todayDays();
  if (!today || !date || sscanf(date, "%d-%d-%d", &y, &m, &d) != 3 || y < 1990 || m < 1 || m > 12 || d < 1 || d > 31) return "";
  long days = today - civilDays(y, m, d);
  if (days < 0) return "";
  if (days == 0) return "Today";
  if (days < 14) return fmt("%ld day%s old", days, days == 1 ? "" : "s");
  if (days < 70) return fmt("%ld weeks old", days / 7);
  if (days < 730) return fmt("%ld months old", lroundf(days / 30.44f));
  return fmt("%ld years old", days / 365);
}
// What became of the card's set of airports, navaids and fixes, when it is worth a word: amber, in
// place of what the set in use holds. Empty when the set in use is the card's, or there is none.
const char* cardSetWords(bool& amberWords) {
  namespace ni = navinstall;
  amberWords = true;
  if (ni::installedBad) return "The installed set failed its checks: the firmware's is in use";
  switch (ni::phase) {
    case ni::Waiting: return fmt("The card's %s set installs once stopped", ni::cardSet.region);
    case ni::Late: return fmt("The card's %s set installs at the next start", ni::cardSet.region);
    case ni::Older: return fmt("The card's set (%s, %s) is older: not installed", ni::cardSet.region, ni::cardSet.airportsDate);
    case ni::BadFile: return "navdata/navdata.bin on the card failed its checks";
    case ni::Failed: return "The card's set would not install: tried again at the next start";
    default: break;
  }
  amberWords = false;
  if (ni::installedShadowed) return "The firmware's set is newer than the one installed from the card";
  return "";
}
// Every set of data the panel navigates and warns from: what it is and where it came from, where it
// lives, its date and its size. Each set's figures are here and nowhere else in Settings.
void navDataTab() {
  using namespace storage;
  const Report& r = report;
  static char sizes[10][16];
  int slot = 0;
  auto size = [&](uint64_t bytes) { return bytes ? sizeWords(bytes, sizes[slot], sizeof(sizes[slot])) : ""; };
  const bool installed = navdata::source == navdata::Installed;
  // Cards of before 12 December 2026 keep the obstacles and runways in terrain/.
  const uint64_t inTerrain = (r.tablesInTerrain[0] ? r.obstacleBytes : 0) + (r.tablesInTerrain[1] ? r.runwayBytes : 0);
  const uint64_t heightBytes = r.bytes[Terrain] > inTerrain ? r.bytes[Terrain] - inTerrain : 0;
  // What the card holds in all is Storage's; the head says what no date here can.
  settingsShell("Nav data", "Check current charts and NOTAMs");

  constexpr int top = railTop, captionH = 27, rowH = 44, nameX = setL, whereX = 470, dateR = 684;
  label(nameX, top + 19, "DATA", faint);
  label(whereX, top + 19, "WHERE", faint);
  label(dateR, top + 19, "DATED", faint, Right);
  label(setR, top + 19, "SIZE", faint, Right);
  int y = top + captionH;
  hline(setX, W, y);
  enum Place { InFirmware, OnCard, InPanel };
  // `place` is where the set lives: the firmware, the card (and its folder), or the panel's flash,
  // installed from the card's folder. A set the card should hold and does not is amber, with what is
  // missing in place of what it holds.
  auto row = [&](const char* name, const char* what, Place place, const char* folder, const char* date, const char* sizeText,
                 bool missing = false, bool old = false, const char* dateNote = nullptr, bool amberWhat = false) {
    int mid = y + rowH / 2;
    text(b15s, nameX, mid - 3, name, missing ? dim : ink);
    textFit(b13, nameX, mid + 15, whereX - 16 - nameX, what, missing || amberWhat ? amber : dim);
    text(b13s, whereX, mid - 3, place == InFirmware ? "Firmware" : place == OnCard ? "SD card" : "Installed", missing ? dim : ink);
    if (place != InFirmware) text(b13, whereX, mid + 15, place == InPanel ? fmt("from %s", folder) : folder, faint);
    if (date && *date) {
      text(b13s, dateR, mid - 3, date, old ? amber : ink, Right);
      const char* note = dateNote ? dateNote : ageWords(date);
      if (*note) text(b13, dateR, mid + 15, note, old ? amber : dim, Right);
    }
    if (sizeText && *sizeText) textMid(b15s, setR, mid, sizeText, missing ? dim : ink, Right);
    y += rowH;
    hline(setL, setR, y, 5);
    slot++;
  };
  const char* noCard = r.card ? nullptr : "No card";
  const Place setPlace = installed ? InPanel : InFirmware;
  {
    bool amberWords = false;
    const char* words = cardSetWords(amberWords);
    int end = text(b15s, nameX, y + rowH / 2 - 3, "Airports", ink);
    text(b13, end + 8, y + rowH / 2 - 3, navdata::region, faint);
    row("", *words ? words : fmt("%s airports " DOT " OurAirports", thousands(navdata::airportCount)), setPlace, "navdata/",
        navdata::airportsDate, size(navdata::airportBytes), false, false, nullptr, amberWords);
  }
  row("Navaids and fixes",
      navdata::fixCount ? fmt("%s navaids " DOT " %s fixes " DOT " FAA NASR", thousands(navdata::navaidCount), thousands(navdata::fixCount))
                        : fmt("%s navaids " DOT " OurAirports " DOT " no fixes in this set", thousands(navdata::navaidCount)),
      setPlace, "navdata/", navdata::fixCount ? navdata::fixesCycle : "", size(navdata::navaidBytes));
  const char* runwayFolder = r.tablesInTerrain[1] ? "terrain/" : "navdata/";
  if (r.runways)
    row("Runways", fmt("%s runways, drawn on the ground " DOT " OurAirports", thousands(r.runways)), OnCard, runwayFolder, "",
        size(r.runwayBytes));
  else
    row("Runways", noCard ? noCard : r.terrain ? "Not on the card" : "Read with the terrain store", OnCard, "navdata/", "", "", true);
  if (r.approachAirports) {
    const char* cycle = r.faaCycle[0] && r.capEdition[0] ? fmt("FAA %s " DOT " CAP %s", r.faaCycle, r.capEdition)
                        : r.faaCycle[0]                 ? fmt("FAA %s", r.faaCycle)
                                                        : fmt("CAP %s", r.capEdition);
    // Dated by its cycle: the day the procedures in it took effect.
    const char* effective = airacDate(r.faaCycle[0] ? r.faaCycle : r.capEdition);
    row("Approaches", fmt("%s airports " DOT " %s", thousands(r.approachAirports), cycle), OnCard, "approach/",
        *effective ? effective : r.approachBuilt, size(r.bytes[ApproachPack]));
  } else
    row("Approaches", noCard ? noCard : "Not on the card", OnCard, "approach/", "", "", true);
  if (const airspace::Store* store = airspace::store()) {
    // Its cycle over, or a file from before the checksum, which no damage to could be told from: said, in amber.
    bool old = airspaceExpired(), unsealed = !store->sealed;
    row("Airspace", fmt("%s areas " DOT " FAA, 56-day cycle", thousands(store->count)), OnCard, "airspace/", airDate(store->effective),
        size(r.bytes[Airspace]), false, old || unsealed, old ? "Cycle over" : unsealed ? "No checksum" : nullptr);
  } else
    row("Airspace", noCard ? noCard : "Not on the card", OnCard, "airspace/", "", "", true);
  if (r.terrain)
    row("Terrain", fmt("%s tiles " DOT " %.0f arc-seconds " DOT " Copernicus DEM", thousands(r.tiles), r.baseArcsec), OnCard, "terrain/",
        r.built, size(heightBytes));
  else
    row("Terrain", noCard ? noCard : "No terrain store on the card", OnCard, "terrain/", "", "", true);
  const char* obstacleFolder = r.tablesInTerrain[0] ? "terrain/" : "obstacles/";
  if (r.obstacles)
    row("Obstacles", fmt("%s masts, towers and turbines " DOT " FAA DOF", thousands(r.obstacles)), OnCard, obstacleFolder, r.obstaclesDate,
        size(r.obstacleBytes));
  else
    row("Obstacles", noCard ? noCard : r.terrain ? "None on the card: no obstacle alerts" : "Read with the terrain store", OnCard,
        "obstacles/", "", "", true);
  bool expired = modelYear() > wmm::validUntil;
  // With a position, the variation there: what the courses are measured from. Without one, they are true.
  const char* variation = north.magnetic ? fmt(" " DOT " %.0f" DEG " %s here", fabsf(north.variation), north.variation < 0 ? "W" : "E")
                                         : " " DOT " courses true until a fix";
  row("Magnetic model", fmt("WMM %.0f " DOT " NOAA " DOT " good to %.0f%s", wmm::epoch, wmm::validUntil, variation), InFirmware, "", "",
      size(sizeof(wmm::terms)), false, expired);
  if (voicePhrases) row("Voice", fmt("%u phrases for the alerts", voicePhrases), InFirmware, "", "", size(voiceBytes));
}
// The card itself: how full it is, and with what. Each set of nav data is in Nav data.
void storageTab() {
  using namespace storage;
  const Report& r = report;
  static char words[7][16];
  auto size = [&](int slot, uint64_t bytes) { return sizeWords(bytes, words[slot], sizeof(words[slot])); };
  settingsShell("Storage", "");

  // The parts of the card: the nav data, the recordings, the aircraft profiles, and anything else.
  const uint64_t navBytes =
      r.bytes[Terrain] + r.bytes[ApproachPack] + r.bytes[Airspace] + r.bytes[NavFolder] + r.bytes[ObstacleFolder];
  constexpr int partCount = 4;
  const uint64_t partBytes[partCount] = {navBytes, r.bytes[Recordings], r.bytes[AircraftFolder], r.bytes[Other]};
  static const uint16_t colours[partCount] = {ice, gold, good, rgb(0x6B7A8C)};
  constexpr int a = railTop, barY = a + 72, barH = 10, tableTop = a + 94, rowH = 44, captionH = 27;
  label(setL, a + 24, "CARD");
  if (!r.card) {
    text(k29, setL, a + 62, "No card", amber);
    text(b13, setL, a + 84, "Terrain, obstacles, approaches, airspace and recordings need one.", dim);
  } else if (!r.measured) {
    text(k29, setL, a + 62, "Reading the card", dim);
  } else {
    int end = text(k29, setL, a + 62, size(0, r.freeBytes), ink);
    text(b15, end + 8, a + 62, "free", dim);
    uint64_t used = r.totalBytes > r.freeBytes ? r.totalBytes - r.freeBytes : 0;
    text(b13, setR, a + 62, fmt("%s used of %s", size(2, used), size(1, r.totalBytes)), dim, Right);
    fill(setL, barY, setR - setL, barH, keyFill);
    if (r.totalBytes) {
      // Each part at least two pixels wide, so a few megabytes on a large card still show.
      int x = setL;
      for (int i = 0; i < partCount; i++) {
        if (!partBytes[i]) continue;
        int w = int(double(partBytes[i]) / double(r.totalBytes) * (setR - setL));
        if (w < 2) w = 2;
        if (x + w > setR) w = setR - x;
        fill(x, barY, w, barH, colours[i]);
        x += w + 1;
      }
    }
  }
  hline(setX, W, tableTop);
  int y = tableTop;
  label(setL, y + 19, "ON THE CARD", faint);
  label(setR, y + 19, "SIZE", faint, Right);
  y += captionH;
  hline(setX, W, y);
  auto row = [&](int part, const char* name, const char* what, const char* sizeText, bool missing) {
    int mid = y + rowH / 2;
    fill(setL, mid - 4, 8, 8, missing ? faint : colours[part]);
    text(b15s, setL + 18, mid - 3, name, missing ? dim : ink);
    textFit(b13, setL + 18, mid + 15, setR - 120 - setL, what, missing ? amber : dim);
    if (sizeText) textMid(b15s, setR, mid, sizeText, ink, Right);
    y += rowH;
    hline(setL, setR, y, 5);
  };
  row(0, "Nav data", r.card ? "Terrain, runways, obstacles, approaches, airspace " DOT " in Nav data" : "No card",
      r.card ? size(3, navBytes) : nullptr, !r.card || !navBytes);
  {
    bool any = r.card && r.files[Recordings];
    int flights = blackbox::sessionCount;
    row(1, "Recordings",
        !r.card ? "No card" : !any ? "None yet" : flights ? fmt("%d earlier sessions " DOT " %s files " DOT " in Blackbox", flights, thousands(r.files[Recordings]))
                                                         : fmt("%s files " DOT " in Blackbox", thousands(r.files[Recordings])),
        any ? size(4, r.bytes[Recordings]) : nullptr, !any);
  }
  if (r.card && r.files[AircraftFolder])
    row(2, "Aircraft profiles", fmt("%s file%s " DOT " in Aircraft", thousands(r.files[AircraftFolder]), r.files[AircraftFolder] == 1 ? "" : "s"),
        size(5, r.bytes[AircraftFolder]), false);
  if (r.card && r.files[Other])
    row(3, "Other files", fmt("%s file%s the panel does not use", thousands(r.files[Other]), r.files[Other] == 1 ? "" : "s"),
        size(6, r.bytes[Other]), false);

  // The card to a computer, to load or take off what is listed here: parked only (UsbDiskScreen.h).
  constexpr int foot = H - 64;
  bool usb = usbdisk::allowed(shown.ias, shown.iasKt, shown.gs, shown.gsKt), card = r.card && usbdisk::cardMounted;
  hline(setX, W, foot);
  settingName(setL, foot, 64, "USB disk",
              !r.card                ? "Needs a card"
              : !usbdisk::cardMounted ? "The card is still being read"
              : usb                  ? "The card to a computer, as a drive"
                                     : "Only when stopped",
              ink, card && usb ? dim : faint);
  key(controlX, foot + 12, controlW, 40, "Open as USB disk", OpenUsbDisk, 0, card && usb ? Plain : Disabled);
}

// ---- Aircraft -------------------------------------------------------------------------------
// The aircraft flown, chosen from a strip of its profiles (AircraftProfiles.h) across the top, and the
// profile's figures under it in four sections: the speeds, as a tape beside them in the tape's own order;
// the glide, climb, take-off and landing figures with their table by altitude; the manual's cruise, with
// how long and how far the usable fuel goes at each; and the airframe with its call sign. A figure the pilot
// can change is a row that opens, tapped, to its keys; what only the profile's file sets is in plain rows.
int aircraftSection = 0;     // 0 speeds, 1 performance, 2 cruise, 3 airframe.
constexpr int aircraftSections = 4;
int aircraftStripFirst = 0;  // The first profile the strip shows, when there are more than fit.
constexpr int aircraftSpeedFigures = 9;  // aircraftFigure's first nine are speeds, the rest performance.
constexpr int stripY = railTop, stripH = 64, sectionY = stripY + stripH, sectionH = 40, bodyY = sectionY + sectionH;
constexpr int stripSlots = 5, stripW = (W - setX) / stripSlots;
// A figure's keys, on its row once it is opened: minus, the figure, plus.
constexpr int figureKeyW = 48, figureValueW = 76, figureKeysW = 2 * figureKeyW + figureValueW, figureOpenH = 64,
              figureKeyH = 44;
// The call sign: typed on a keyboard of ten columns under the field, across the group's side of the page.
constexpr int callKeysTop = 255, callKeyPitch = 56, callKeyW = (W - setX) / 10;
static_assert(callKeysTop + 4 * callKeyPitch + 1 == H, "the call sign's keyboard ends at the foot of the screen");
void callKey(int column, int row, int columns, const char* name, Action action, int arg = 0, KeyStyle style = Plain,
             bool repeat = false, const Font& font = b20) {
  int x = setX + column * callKeyW, y = callKeysTop + row * callKeyPitch;
  int w = column + columns == 10 ? W - x : columns * callKeyW + 1;
  key(x, y, w, callKeyPitch + 1, name, action, arg, style, repeat, font);
}
void callSignEditor() {
  constexpr int cancelW = 112;
  settingsShell("Aircraft", "Call sign", closeX - cancelW);
  headKey(closeX, cancelW, "Cancel", CallSignCancel);
  constexpr int a = railTop;
  label(setL, a + 30, "CALL SIGN");
  int end = text(k29, setL, a + 88, callSignDraft, ink);
  if (strlen(callSignDraft) < callSignLength) fill(end + 3, a + 62, 2, 30, ice);
  text(b13, setR, a + 88, fmt("%u of %u", unsigned(strlen(callSignDraft)), callSignLength), faint, Right);
  hline(setL, setR, a + 104);
  text(b13, setL, a + 134, "The registration or call sign: letters, figures and dashes, as C-GABC or N123AB.", dim);
  text(b13, setL, a + 154,
       profiles::storageError ? "Storage unavailable." : fmt("Kept on the panel with the %s's profile.", flownAircraft->shortName),
       profiles::storageError ? amber : faint);
  static const char* const rowsOfKeys[] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
  for (int r = 0; r < 4; r++)
    for (int i = 0; rowsOfKeys[r][i]; i++) {
      char name[2] = {rowsOfKeys[r][i], 0};
      callKey(i, r, 1, name, CallSignKey, name[0]);
    }
  callKey(9, 2, 1, "", CallSignBackspace, 0, Plain, true);
  iconBackspace(setX + 9 * callKeyW + (W - setX - 9 * callKeyW) / 2, callKeysTop + 2 * callKeyPitch + callKeyPitch / 2, ink);
  callKey(7, 3, 1, "-", CallSignKey, '-');
  callKey(8, 3, 1, "Clear", CallSignClear, 0, *callSignDraft ? Plain : Disabled, false, b13s);
  callKey(9, 3, 1, "Done", CallSignDone, 0, Selected, false, b13s);
}
// A row of the Speeds or Performance list: a figure the pilot can change (figure >= 0), or one only the
// profile's file sets (figure < 0), which is shown and not selected.
enum FigureUnit { Knots, Feet, Ratio, Percent };
struct FigureLine {
  int figure;          // aircraftFigure's index, or -1.
  float value;         // NAN: not published.
  const char* symbol;  // "VNE", or "" for a figure with no symbol of its own.
  const char* name;    // "Never exceed"
  const char* about;   // What it does on the panel: said when the row is open.
  FigureUnit unit = Knots;
};
const char* figureText(float v, FigureUnit unit) {
  if (!isfinite(v)) return DASH DASH;
  return unit == Ratio ? fmt("%.1f", v) : unit == Feet ? thousands(lroundf(v)) : fmt("%.0f", v);
}
const char* unitText(FigureUnit unit) {
  return unit == Ratio ? ": 1" : unit == Feet ? "FT" : unit == Percent ? "%" : "KT";
}
// A figure and its unit, right-aligned at `right`; returns where the figure starts.
int figureAt(int right, int mid, float v, FigureUnit unit, uint16_t c, const Font& font = k19) {
  const char* u = unitText(unit);
  int unitAt = right - textWidth(b12, u, 1);
  text(b12, unitAt, mid + 6, u, dim, Left, 1);
  const char* t = figureText(v, unit);
  text(font, unitAt - 5, mid + 7, t, c, Right);
  return unitAt - 5 - textWidth(font, t);
}
// The rows from y0 to y1 between x0 and x1: the open one tall with what it does and its keys, the others as
// tall as the rest of the room allows. `mids` takes each row's middle, for the tape's leader lines.
void figureRows(const FigureLine* lines, int count, int x0, int x1, int y0, int y1, int* mids = nullptr, bool narrow = false) {
  // In a half-width column the keys are narrower, to leave the name its room.
  const int keyW = narrow ? 40 : figureKeyW, valueW = narrow ? 66 : figureValueW, keysW = 2 * keyW + valueW;
  int open = -1;
  for (int i = 0; i < count; i++)
    if (lines[i].figure >= 0 && lines[i].figure == aircraftRow) open = i;
  int rowH = open >= 0 ? (y1 - y0 - figureOpenH) / (count - 1) : (y1 - y0) / count;
  if (rowH > 44) rowH = 44;
  int y = y0;
  for (int i = 0; i < count; i++) {
    const FigureLine& l = lines[i];
    bool opened = i == open, info = l.figure < 0;
    int h = opened ? figureOpenH : rowH, mid = y + h / 2;
    if (mids) mids[i] = mid;
    FigureUnit unit = l.unit;
    if (opened) {
      rowGround(x0, y, x1 - x0, h, true);
      int end = *l.symbol ? text(b15s, x0 + 15, mid - 4, l.symbol, ice) + 8 : x0 + 15;
      text(b15s, end, mid - 4, l.name, *l.symbol ? ink : ice);
      // An about that begins with "!" is said in gold: what the figure decides elsewhere.
      bool gilt = *l.about == '!';
      textFit(b12, x0 + 15, mid + 15, x1 - 16 - keysW - 12 - x0 - 15, l.about + gilt, gilt ? gold : dim);
      int kx = x1 - 16 - keysW, ky = mid - figureKeyH / 2;
      key(kx, ky, keyW + 1, figureKeyH, MINUS, AircraftAdjust, 0, Plain, true, b20);
      valueCell(kx + keyW, ky, valueW + 1, figureKeyH, "", ice);
      figureAt(kx + keyW + valueW - 8, mid - 1, l.value, unit, ice, narrow ? k17 : k19);
      key(kx + keyW + valueW, ky, keyW, figureKeyH, "+", AircraftAdjust, 1, Plain, true, b20);
      target(x0, y, kx - x0, h, AircraftField, l.figure);
    } else {
      int end = *l.symbol ? text(b13s, x0 + 15, mid + 5, l.symbol, info ? dim : ink, Left, 1) + 8 : x0 + 15;
      text(b13, end, mid + 5, l.name, info ? faint : *l.symbol ? dim : ink);
      if (info && !isfinite(l.value))
        text(b13, x1 - 16, mid + 5, "Not published", faint, Right);
      else
        figureAt(x1 - 16, mid - 1, l.value, unit, info ? dim : ink, info ? k17 : k19);
      if (!info) target(x0, y, x1 - x0, h, AircraftField, l.figure);
    }
    y += h;
    if (i + 1 < count) hline(x0 + 15, x1, y, opened || i + 1 == open ? hair : 4);
  }
}
// A figure only the profile's file sets: its name at the left, the figure at the right.
void profileRow(int x0, int x1, int y, const char* name, const char* value) {
  bool known = value && *value;
  dataRow(x0, x1, y, name, known ? value : "Not published", known ? ink : faint);
}
// The strip of profiles: the one flown in ice. A card file the panel will not fly by says why, in amber.
void aircraftStrip() {
  using profiles::entries;
  unsigned count = profiles::entryCount;
  bool paged = count > unsigned(stripSlots);
  int shown = paged ? stripSlots - 1 : int(count);
  if (aircraftStripFirst >= int(count)) aircraftStripFirst = 0;
  for (int k = 0; k < stripSlots; k++) {
    int x = setX + k * stripW, w = k == stripSlots - 1 ? W - x : stripW;
    if (k) vline(x, stripY, stripY + stripH);
    if (k == shown && paged) {  // More than fit: the last slot turns the strip on.
      int left = int(count) - aircraftStripFirst - shown;
      textMid(b15s, x + w / 2 - 6, stripY + stripH / 2, left > 0 ? fmt("%d more", left) : "First", dim, Centre);
      iconChevronRight(x + w - 18, stripY + stripH / 2, dim);
      target(x, stripY, w, stripH, AircraftStrip);
      continue;
    }
    unsigned i = unsigned(aircraftStripFirst + k);
    if (k >= shown || i >= count) {
      if (k == shown) {  // After the last: where another comes from.
        text(b13s, x + 14, stripY + 27, "Add an aircraft", dim);
        text(b12, x + 14, stripY + 46, "aircraft/ on the card", faint);
      }
      continue;
    }
    const profiles::Entry& e = entries[i];
    bool flown = !strcmp(e.id, flownAircraft->id);
    rowGround(x, stripY, w, stripH, flown);
    int nameY = stripY + 27, subY = stripY + 46;
    textFit(b15s, x + 14, nameY, w - 28, e.shortName, !e.usable ? dim : flown ? ice : ink);
    if (!e.usable)
      textFit(b12, x + 14, subY, w - 24, e.why, amber);
    else
      text(b13, x + 14, subY, *e.callSign ? e.callSign : "No call sign", *e.callSign ? dim : faint);
    if (!strncmp(e.id, "sd:", 3)) label(x + w - 10, stripY + 18, "SD", faint, Right, 1);
    if (e.usable) target(x, stripY, w, stripH, SelectAircraft, int(i));
  }
  hline(setX, W, sectionY);
}
// The four sections, under the strip.
void aircraftSectionKeys() {
  static const char* const names[] = {"Speeds", "Performance", "Cruise", "Airframe"};
  static_assert(sizeof(names) / sizeof(*names) == aircraftSections, "a name for each section");
  constexpr int w = (W - setX) / aircraftSections;
  for (int i = 0; i < aircraftSections; i++) {
    int x = setX + i * w, cellW = i == aircraftSections - 1 ? W - x : w;
    bool active = i == aircraftSection;
    if (i) vline(x, sectionY + 10, sectionY + sectionH - 10);
    textMid(b15s, x + cellW / 2, sectionY + sectionH / 2, names[i], active ? ice : dim, Centre);
    if (active) fill(x + 1, sectionY + sectionH - 2, cellW - 1, 2, ice);
    target(x, sectionY, cellW, sectionH, AircraftSection, i);
  }
  hline(setX, W, bodyY);
}
// The speeds as the tape colours and marks them, top to bottom as the tape has them: a tape down the left with
// its arcs and figures, every speed a row to its right, and a line from each row to where it is on the tape.
void speedsSection() {
  const AircraftData& a = *flownAircraft;
  const AircraftProfile& f = aircraft;
  // Words made here are kept apart from fmt's buffers, which the drawing below goes through many times.
  static char vxName[40], vfeName[32], vyAbout[56], vrefAbout[56];
  if (isfinite(a.vxHighKt))
    snprintf(vxName, sizeof(vxName), "Best angle " DOT " %.0f at %s ft", a.vxHighKt, thousands(lroundf(a.vxHighFt)));
  else
    snprintf(vxName, sizeof(vxName), "Best angle of climb");
  snprintf(vfeName, sizeof(vfeName), "Take-off flaps%s%s", *a.takeoffFlaps ? ", " : "", a.takeoffFlaps);
  if (isfinite(a.vyHighKt))
    snprintf(vyAbout, sizeof(vyAbout), "The Y on the tape. %.0f at %s ft", a.vyHighKt, thousands(lroundf(a.vyHighFt)));
  else
    snprintf(vyAbout, sizeof(vyAbout), "The Y on the tape, and the take-off climb");
  snprintf(vrefAbout, sizeof(vrefAbout), "!The REF on the tape. Approach category %c", 'A' + categoryForKt(f.approachKt));
  FigureLine lines[12] = {
      {4, f.neverExceedKt, "VNE", "Never exceed", "The red line"},
      {3, f.cautionKt, "VNO", "Top of the green", "Above it, smooth air only: CAUTION SPEED"},
      {-1, a.manoeuvreKt, a.manoeuvreIsVo ? "VO" : "VA", "Manoeuvring", ""},
      {-1, a.vfeTakeoffKt, "VFE", vfeName, ""},
      {2, f.flapsLimitKt, "VFE", "Landing flaps", "The top of the white arc"},
      {8, f.glideKt, "VG", "Best glide", "Flown by the glide guidance"},
      {6, f.vyKt, "VY", "Best rate of climb", vyAbout},
      {-1, a.vxKt, "VX", vxName, ""},
      {7, f.approachKt, "VREF", "Approach", vrefAbout},
      {5, f.rotateKt, "VR", "Rotation", "The R on the tape"},
      {1, f.stallKt, "VS1", "Stall, flaps up", "The foot of the green arc, and the stall warning's"},
      {0, f.flapsStallKt, "VS0", "Stall, landing flaps", "The foot of the white arc, and the stall warning's"},
  };
  // Those the manual does not publish are left out, and the rest sorted, fastest first, as the tape reads.
  int count = 0;
  for (const FigureLine& l : lines)
    if (l.figure >= 0 || isfinite(l.value)) lines[count++] = l;
  for (int i = 1; i < count; i++)
    for (int j = i; j > 0 && lines[j].value > lines[j - 1].value; j--) {
      FigureLine t = lines[j];
      lines[j] = lines[j - 1], lines[j - 1] = t;
    }
  // The tape, from 10 kt under VS0 to 10 over VNE, its arcs as the flight display's.
  constexpr int tapeTop = bodyY + 16, tapeBottom = H - 16, numbersR = setX + 40, arcX = setX + 50, rowsX = setX + 128;
  float lo = floorf((f.flapsStallKt - 10) / 10) * 10, hi = ceilf((f.neverExceedKt + 10) / 10) * 10;
  auto at = [&](float kt) { return tapeBottom - int(lroundf((kt - lo) * (tapeBottom - tapeTop) / (hi - lo))); };
  vline(arcX + 14, tapeTop, tapeBottom, 4);
  for (float v = lo; v <= hi; v += 10) {
    int y = at(v);
    hline(arcX + 14, arcX + 19, y, int(v) % 20 ? 6 : 12);
    if (int(v) % 20 == 0) text(b12, numbersR, y + 4, fmt("%.0f", v), faint, Right);
  }
  fill(arcX, at(f.flapsLimitKt), 4, at(f.flapsStallKt) - at(f.flapsLimitKt), white);
  fill(arcX + 6, at(f.cautionKt), 6, at(f.stallKt) - at(f.cautionKt), good);
  fill(arcX + 6, at(f.neverExceedKt), 6, at(f.cautionKt) - at(f.neverExceedKt), amber);
  fill(arcX - 2, at(f.neverExceedKt) - 1, 18, 3, danger);
  // The rows, and a line from each to its speed: the open one's in ice.
  int mids[12];
  figureRows(lines, count, rowsX, W, bodyY, H, mids);
  for (int i = 0; i < count; i++) {
    bool open = lines[i].figure >= 0 && lines[i].figure == aircraftRow;
    int y = at(lines[i].value), x0 = arcX + 22, x1 = rowsX - 2;
    uint16_t c = open ? ice : white;
    unsigned alpha = open ? opaque : lines[i].figure < 0 ? 4 : 7;
    line(x0, y, x0 + 8, y, c, alpha);
    line(x0 + 8, y, x1 - 10, mids[i], c, alpha);
    line(x1 - 10, mids[i], x1, mids[i], c, alpha);
  }
  vline(rowsX, bodyY, H);
}
// The rate of climb, the take-off and the landing by altitude, as the manual has them in standard air: the
// climb the terrain escape counts on, the take-off to 50 ft, and the runway the nearest fields are chosen by.
float takeoffOver50Ft(float altitudeFt, const AircraftData& a) {
  if (a.takeoffRows < 2 || altitudeFt < a.takeoff[0].pressureAltitudeFt || altitudeFt > a.takeoff[a.takeoffRows - 1].pressureAltitudeFt)
    return NAN;
  unsigned i = 1;
  while (i + 1 < a.takeoffRows && a.takeoff[i].pressureAltitudeFt < altitudeFt) i++;
  const TakeoffRow &r0 = a.takeoff[i - 1], &r1 = a.takeoff[i];
  float t = (altitudeFt - r0.pressureAltitudeFt) / (r1.pressureAltitudeFt - r0.pressureAltitudeFt);
  return r0.over50Ft + t * (r1.over50Ft - r0.over50Ft);
}
void performanceSection() {
  const AircraftData& a = *flownAircraft;
  const AircraftProfile& f = aircraft;
  // The figures the pilot sets, then the profile's own.
  FigureLine lines[] = {
      {11, f.glideRatio, "", "Glide ratio", "How far a glide goes", Ratio},
      {12, f.arriveFt, "", "Glide arrival", "Left at a glide's end", Feet},
      {9, f.climbKt, "", "FLC climb", "Flown by FLC going up", Knots},
      {10, f.descentKt, "", "FLC descent", "Flown by FLC going down", Knots},
      {13, f.landingFt, "", "Landing distance", "Over 50 ft, sea level", Feet},
      {-1, a.crosswindKt, "", "Crosswind, demonstrated", "", Knots},
      {-1, a.ceilingFt, "", "Ceiling", "", Feet},
      {-1, a.unpavedRoll * 100, "", "Unpaved, landing roll", "", Percent},
  };
  vline(setMid, bodyY, H);
  figureRows(lines, sizeof(lines) / sizeof(*lines), setX, setMid, bodyY, H, nullptr, true);
  // The table: altitude, climb, take-off, landing.
  constexpr int altX = setMid + 16, climbR = setMid + 152, takeoffR = setMid + 240, landR = setR, headY = bodyY + 18;
  label(altX, headY, "ALTITUDE", faint);
  label(climbR, headY, "CLIMB", faint, Right);
  label(takeoffR, headY, "TAKE-OFF", faint, Right);
  label(landR, headY, "LANDING", faint, Right);
  text(b12, climbR, headY + 16, "FPM", dim, Right, 1);
  text(b12, takeoffR, headY + 16, "FT", dim, Right, 1);
  text(b12, landR, headY + 16, "FT", dim, Right, 1);
  constexpr int tableTop = bodyY + 44, rows = 6, rowH = (H - 44 - tableTop) / rows;
  hline(setMid + 1, W, tableTop);
  static const int altitudes[rows] = {0, 2000, 4000, 6000, 8000, 10000};
  for (int r = 0; r < rows; r++) {
    int ry = tableTop + r * rowH + rowH / 2 + 6, alt = altitudes[r];
    text(b13s, altX, ry, alt ? fmt("%s ft", thousands(alt)) : "Sea level", dim);
    bool climbs = a.climbRows >= 2 && alt <= a.climb[a.climbRows - 1].pressureAltitudeFt;
    text(k17, climbR, ry, climbs ? thousands(lroundf(climbRateFpm(float(alt), a))) : DASH, climbs ? ink : faint, Right);
    float off = takeoffOver50Ft(float(alt), a);
    text(k17, takeoffR, ry, isfinite(off) ? thousands(lroundf(off)) : DASH, isfinite(off) ? ink : faint, Right);
    float need = landingNeedFt(alt, true);
    text(k17, landR, ry, isfinite(need) ? thousands(lroundf(need)) : DASH, isfinite(need) ? ink : faint, Right);
    if (r < rows - 1) hline(altX, setR, tableTop + (r + 1) * rowH, 4);
  }
  hline(setMid + 1, W, H - 44);
  static char how[72];
  snprintf(how, sizeof(how), "Climb at %.0f kt.%s%s%s To and over 50 ft.", a.climbKt, *a.takeoffFlaps ? " Flaps " : "",
           a.takeoffFlaps, *a.takeoffFlaps ? "." : "");
  textFit(b12, altX, H - 25, setR - altX, how, faint);
  text(b12, altX, H - 9, "Standard air, at the manual's mass.", faint);
}
// The manual's cruise, a row a setting, and what the usable fuel gives at each: to dry tanks, with no reserve,
// no climb and no wind, so the figures are the most the tanks hold and never a plan.
void cruiseSection() {
  const AircraftData& a = *flownAircraft;
  constexpr int altX = setL, powerR = setX + 200, ktasR = setX + 290, fuelR = setX + 400, enduranceR = setX + 510, rangeR = setR;
  constexpr int headY = bodyY + 18;
  const bool litres = a.fuelInLitres;
  label(altX, headY, "ALTITUDE", faint);
  label(powerR, headY, "POWER", faint, Right);
  label(ktasR, headY, "TRUE", faint, Right);
  label(fuelR, headY, "FUEL", faint, Right);
  label(enduranceR, headY, "ENDURANCE", faint, Right);
  label(rangeR, headY, "RANGE", faint, Right);
  text(b12, powerR, headY + 16, "%", dim, Right, 1);
  text(b12, ktasR, headY + 16, "KT", dim, Right, 1);
  text(b12, fuelR, headY + 16, litres ? "L/H" : "GAL/H", dim, Right, 1);
  text(b12, enduranceR, headY + 16, "TO DRY", dim, Right, 1);
  text(b12, rangeR, headY + 16, "NM", dim, Right, 1);
  constexpr int tableTop = bodyY + 44, foot = H - 44;
  hline(setX, W, tableTop);
  if (!a.cruiseRows) {
    text(b15, setL, tableTop + 40, "The profile has no cruise table.", faint);
  } else {
    int rowH = (foot - tableTop) / int(a.cruiseRows);
    if (rowH > 40) rowH = 40;
    bool fuel = isfinite(a.usableFuelGal);
    for (unsigned i = 0; i < a.cruiseRows; i++) {
      const CruiseRow& r = a.cruise[i];
      int y = tableTop + int(i) * rowH, ry = y + rowH / 2 + 6;
      // An altitude is said once, on its first row.
      if (!i || a.cruise[i - 1].pressureAltitudeFt != r.pressureAltitudeFt)
        text(b13s, altX, ry, r.pressureAltitudeFt ? fmt("%s ft", thousands(lroundf(r.pressureAltitudeFt))) : "Sea level", dim);
      text(k17, powerR, ry, fmt("%.0f", r.powerPct), ink, Right);
      text(k17, ktasR, ry, fmt("%.0f", r.ktas), ink, Right);
      text(k17, fuelR, ry, fmt("%.1f", litres ? r.gph * aircraftfile::litresPerGal : r.gph), ink, Right);
      float hours = fuel ? a.usableFuelGal / r.gph : NAN;
      text(k17, enduranceR, ry, fuel ? fmt("%d:%02d", int(hours), int(fmodf(hours, 1) * 60)) : DASH, fuel ? ink : faint, Right);
      text(k17, rangeR, ry, fuel ? thousands(lroundf(hours * r.ktas)) : DASH, fuel ? ink : faint, Right);
      if (i + 1 < a.cruiseRows) {
        bool sameAltitude = a.cruise[i + 1].pressureAltitudeFt == r.pressureAltitudeFt;
        hline(sameAltitude ? powerR - 40 : altX, setR, y + rowH, sameAltitude ? 3 : 5);
      }
    }
  }
  hline(setX, W, foot);
  const float usable = litres ? a.usableFuelGal * aircraftfile::litresPerGal : a.usableFuelGal;
  static char how[96];
  if (isfinite(usable))
    snprintf(how, sizeof(how), "Standard air, at the manual's mass. %.0f %s usable, to dry tanks: no reserve, no climb, no wind.",
             usable, litres ? "L" : "gal");
  else
    snprintf(how, sizeof(how), "Standard air, at the manual's mass. The profile gives no usable fuel.");
  textFit(b12, setL, H - 17, setR - setL, how, faint);
}
void airframeSection() {
  const AircraftData& a = *flownAircraft;
  // The call sign: the whole row opens its keyboard.
  constexpr int callH = 64;
  label(setL, bodyY + 22, "CALL SIGN");
  if (*callSign)
    text(k29, setL, bodyY + 54, callSign, ink);
  else
    text(b15, setL, bodyY + 50, "None set", faint);
  text(b13, setR - 24, bodyY + callH / 2 + 5, *callSign ? "Change" : "Set the registration or call sign", dim, Right);
  iconChevronRight(setR - 6, bodyY + callH / 2, dim);
  target(setX, bodyY, W - setX, callH, OpenCallSign);
  int top = bodyY + callH;
  constexpr int foot = H - 52;
  hline(setX, W, top);
  vline(setMid, top, foot);
  // What the airframe is, in the units its manual gives.
  int y = top + 24;
  constexpr int pitch = 29;
  auto mass = [&](float kg) {
    return !isfinite(kg) ? "" : a.massInLb ? fmt("%s lb", thousands(lroundf(kg * aircraftfile::lbPerKg))) : fmt("%s kg", thousands(lroundf(kg)));
  };
  auto gallons = [&](float gal) { return a.fuelInLitres ? fmt("%.0f L", gal * aircraftfile::litresPerGal) : fmt("%.0f gal", gal); };
  profileRow(setL, setMid - 16, y, "Type designator", a.type);
  profileRow(setL, setMid - 16, y + pitch, "Engine", a.engine);
  profileRow(setL, setMid - 16, y + 2 * pitch, "Power",
             a.powerInHp ? fmt("%.0f hp", a.powerKw * aircraftfile::hpPerKw) : fmt("%.1f kW", a.powerKw));
  profileRow(setL, setMid - 16, y + 3 * pitch, "Red line", isfinite(a.maxRpm) ? fmt("%s rpm", thousands(lroundf(a.maxRpm))) : "");
  profileRow(setL, setMid - 16, y + 4 * pitch, "Propeller", a.propeller);
  profileRow(setL, setMid - 16, y + 5 * pitch, "Fuel", a.fuel);
  int x0 = setMid + 16;
  profileRow(x0, setR, y, "Take-off mass", mass(a.massKg));
  profileRow(x0, setR, y + pitch, "Landing mass", mass(isfinite(a.landingMassKg) ? a.landingMassKg : NAN));
  profileRow(x0, setR, y + 2 * pitch, "Wing area",
             a.areaInSqFt ? fmt("%.0f sq ft", a.wingAreaM2 * aircraftfile::sqFtPerM2) : fmt("%.2f m" "\xC2\xB2", a.wingAreaM2));
  profileRow(x0, setR, y + 3 * pitch, "Load limits", fmt("+%g / " MINUS "%g g", a.limitLoadG, -a.limitUnloadG));
  profileRow(x0, setR, y + 4 * pitch, "Flaps out", isfinite(a.limitLoadFlapsG) ? fmt("+%.1f g", a.limitLoadFlapsG) : "");
  profileRow(x0, setR, y + 5 * pitch, "Usable fuel",
             !isfinite(a.usableFuelGal)  ? ""
             : isfinite(a.fuelTotalGal) ? fmt("%s of %s", gallons(a.usableFuelGal), gallons(a.fuelTotalGal))
                                        : gallons(a.usableFuelGal));
  // Where the profile is from.
  hline(setX, W, foot);
  text(b13s, setL, foot + 21, a.fromCard ? fmt("From the card " DOT " aircraft/%s.txt", a.id + 3) : "Built into the firmware", ink);
  textFit(b13, setL, foot + 40, setR - setL, a.manual, dim);
}
void aircraftTab() {
  if (callSignOpen) {
    callSignEditor();
    return;
  }
  // Putting the figures back as the profile has them clears the pilot's changes: a key in the head, as
  // every clearing key is, the second touch does it.
  constexpr int resetW = 170;
  bool changed = memcmp(&aircraft, &flownAircraft->figures, sizeof(aircraft)) != 0;
  settingsShell("Aircraft", flownAircraft->name, closeX - resetW);
  headKey(closeX, resetW, confirmAircraftReset ? "Confirm reset" : "Reset figures", AircraftReset, 0,
          confirmAircraftReset ? Danger : changed ? Plain : Disabled);
  aircraftStrip();
  aircraftSectionKeys();
  if (aircraftSection == 0)
    speedsSection();
  else if (aircraftSection == 1)
    performanceSection();
  else if (aircraftSection == 2)
    cruiseSection();
  else
    airframeSection();
  if (profiles::storageError) text(b12, setR, sectionY - 8, "Storage unavailable: changes last until power-off", amber, Right);
}

// ---- Systems --------------------------------------------------------------------------------
const char* hexBytes(const uint8_t* bytes, unsigned count) {
  if (!count) return DASH DASH;
  static char out[28];
  out[0] = 0;
  for (unsigned i = 0; i < count && i < 8; i++) snprintf(out + 3 * i, sizeof(out) - 3 * i, "%02X ", bytes[i]);
  return out;
}
// An MK1-B's laser is behind a switch the pod holds off on USB, on a low cell and with no cell reading.
const char* laserSwitch(const PodLink::Board& b) {
  if (b.power & PodLink::LaserPowered) return "On";
  return b.power & PodLink::OnUsb ? "Off: on USB" : !b.cellRead() ? "Off: no cell reading" : "Off: cell low";
}
const char* laserState(const PodStatus& p) {
  if (!p.fresh()) return "Pod offline";
  if (p.reply.board.mk1b() && !(p.reply.board.power & PodLink::LaserPowered)) return "Switched off";
  if (p.reply.diag.laser == PodLink::InvalidFrame) return "Invalid reply";
  if (!p.rangeCurrent()) return "No fresh reply";
  if (p.has(PodLink::Range)) return "Ranging";
  return p.reply.diag.laser == PodLink::NoReturn ? "No return" : "No UART reply";
}
const char* pitotState(const PodStatus& p) {
  if (!p.fresh()) return "Pod offline";
  const auto& d = p.reply.diag;
  if (!d.airCount) return "No I2C reply";
  if (d.airCount != 4) return "Short read";
  if (!(d.airBytes[0] >> 6) && !p.pitotDecoded()) return "Stale sample";
  const char* status[] = {"Receiving", "Command mode", "Stale sample", "Sensor fault"};
  return status[d.airBytes[0] >> 6];
}
// Which of an MK1-B's two airspeed sensors answers, in a few words (PodLink::AirState).
const char* airPairState(const PodStatus& p) {
  if (!p.fresh()) return "Pod offline";
  const PodLink::Board& b = p.reply.board;
  switch (b.airState) {
    case PodLink::AirBoth: return "Both agree";
    case PodLink::AirFirstAlone: return isfinite(b.secondPa) ? "MS5525 alone: past the SDP33's range" : "MS5525 alone: SDP33 silent";
    case PodLink::AirSecondAlone: return "SDP33 answers: MS5525 silent";
    case PodLink::AirApart: return "Neither: the two disagree";
    default: return "Neither answers";
  }
}
const char* pascals(float pa) {
  return isfinite(pa) ? fmt("%s%s Pa", lroundf(pa) < 0 ? MINUS : "", thousands(labs(lroundf(pa)))) : DASH DASH;
}
const char* vector3(const float* a, uint32_t at, int digits) {
  return freshSample(at, 550) ? fmt("%.*f  %.*f  %.*f", digits, a[0], digits, a[1], digits, a[2]) : "No feed";
}
// Why a pod sensor has nothing, in the settings' words: PodStatus::unavailable gives the flight display's flags.
const char* podWord(const char* flag) {
  static const char* const words[][2] = {{"NO POD", "No pod"},     {"LINK ERR", "Link error"}, {"WAIT", "Waiting"},
                                         {"POD LOST", "Pod lost"}, {"LINKING", "Linking"},     {"SEEK POD", "Searching"},
                                         {"NO ECHO", "No echo"},   {"INOP", "Failed"},         {"NO SENSOR", "None fitted"}};
  for (const auto& w : words)
    if (!strcmp(flag, w[0])) return w[1];
  return flag;
}
struct SystemLine {
  const char *name, *part, *value, *status;
  uint16_t colour;
};
// Whether the pod shown is an MK1-B: by its own word while it answers, and by its last word while it does
// not, as `knownSensors` is for its sensors. A pod that had dropped out read as an MK1, its airspeed row
// renamed and its two own rows gone amber for a pod that never had them. Forgotten with the pairing.
bool shownMk1b(const PodStatus& pod) {
  static bool known[2] = {false, false};
  bool& k = known[live ? 0 : 1];
  if (!*pod.paired)
    k = false;
  else if (pod.fresh())
    k = pod.reply.board.mk1b();
  return k;
}
SystemLine systemLine(int row, const PodStatus& pod) {
  bool pose = freshSample(cabin.poseAt, 500), bar = freshSample(pressure.at, 1200), lit = freshSample(light.at, 1000);
  auto podPart = [&](PodLink::Sensor sensor, const char* name, const char* part, const char* value,
                     const char* receiving) -> SystemLine {
    bool has = pod.has(sensor), installed = pod.knownSensors & sensor;
    return {name, part, has ? value : podWord(pod.unavailable(sensor)), has ? receiving : installed ? "No data" : "Not installed",
            has ? good : installed ? amber : faint};
  };
  switch (row) {
    case attitudeRow:
      return {"Attitude",
              !attitudeChain.podExpected                      ? "BNO085 " DOT " gyro and accelerometer, cabin filter"
              : attitudeChain.source == AttitudeChain::Pod    ? "Pod's ICM-45686 " DOT " panel's BNO085 as backup"
              : attitudeChain.source == AttitudeChain::Panel  ? "Panel's BNO085 " DOT " standing in for the pod's"
                                                              : "Pod's ICM-45686 " DOT " panel's BNO085",
              pose ? fmt("Bank %.0f" DEG " " DOT " Pitch %s%.0f" DEG, fabsf(cabin.bank),
                         lroundf(cabin.pitch) < 0 ? MINUS : lroundf(cabin.pitch) > 0 ? "+" : "", fabsf(cabin.pitch))
                   : "No feed",
              pose ? "Receiving" : "No data", pose ? good : amber};
    case compassRow: {
      bool magnetic = cabinHeading.source == NorthRef::Magnetic, any = isfinite(cabinHeading.degrees);
      return {"Compass",
              !attitudeChain.compassExpected                  ? "BNO085 " DOT " magnetometer"
              : attitudeChain.compass == AttitudeChain::Pod   ? "Pod's RM3100 " DOT " panel's BNO085 as backup"
                                                              : "Panel's BNO085 " DOT " standing in for the pod's",
              any ? fmt("%s" DEG " %s", heading3(cabinHeading.degrees), cabinHeading.label()) : "No bearing",
              cabinHeading.disagreement ? "Bearings disagree" : magnetic ? "Magnetic" : any ? "Not calibrated" : "No data",
              magnetic ? good : amber};
    }
    case cabinPressureRow:
      return {"Cabin pressure", "BMP580 " DOT " cabin barometer", bar ? fmt("%.2f hPa", pressure.hPa) : "No feed",
              bar ? "Receiving" : "No data", bar ? good : amber};
    case lightRow:
      return {"Ambient light", "VEML7700 " DOT " light sensor", lit ? fmt("%s counts", thousands(light.counts)) : "No feed",
              lit ? "Receiving" : "No data", lit ? good : amber};
    case gpsRow: {
      bool fix = gps.hasFix(), trouble = gps.jammed() || gps.spoofed();
      return {"GPS", "SparkFun NEO-F10N " DOT " u-blox L1/L5",
              fix                                                           ? fmt("%s " DOT " %u sat", gps.fixType == 2 ? "2D" : "3D", gps.satellites)
              : shown.placeSource == PositionSource::Last                   ? "Last position"
              : shown.placeSource == PositionSource::DeadReckoning          ? "Dead reckoning"
                                                                            : gps.status(),
              trouble ? (gps.spoofed() ? "Spoofing indicated" : "Jamming indicated")
              : fix   ? (gps.corrected ? "Fix " DOT " SBAS" : "Position fix")
              : gps.fresh() ? "Searching"
                            : "No data",
              fix && !trouble ? good : amber};
    }
    case podStaticRow:
      return podPart(PodLink::Pressure, "Pod static", "BMP585 " DOT " on the pitot-static line",
                     fmt("%.2f hPa", pod.reply.pressurePa * .01f), "Receiving");
    case laserRow: {
      SystemLine line = podPart(PodLink::Range, "Laser", "LR1200E2 " DOT " range finder, straight down",
                                fmt("%.1f m", pod.reply.rangeDm * .1f), "Ranging");
      // What the list says is what the height box does: a laser taken for stuck (LaserRepeat), or held off
      // by the pod's switch, is not one that is ranging.
      if (pod.fresh() && laserRepeat.stuck) line.status = "Repeats one range", line.colour = amber;
      if (pod.fresh() && pod.reply.board.mk1b() && !(pod.reply.board.power & PodLink::LaserPowered))
        line.value = "Off", line.status = "Switched off", line.colour = amber;
      return line;
    }
    case pitotRow: {
      const PodLink::Board& b = pod.reply.board;
      if (!shownMk1b(pod))
        return podPart(PodLink::Airspeed, "Pitot", "ASPD-4525 " DOT " differential pressure",
                       fmt("%.1f kt", pod.reply.airspeedCentiKt * .01f), "Receiving");
      if (!pod.fresh())
        return {"Airspeed", "MS5525DSO " DOT " pitot, the whole range", podWord(pod.unavailable(PodLink::Airspeed)), "No data", amber};
      // The MK1-B's first airspeed sensor, and the airspeed the pod answers with, which may be the second's.
      // Its word is the pod's verdict on it (airState), not whether it sends a figure: one that repeats itself
      // sends one, and is not used.
      bool has = pod.has(PodLink::Airspeed), own = isfinite(b.firstPa), apart = b.airState == PodLink::AirApart;
      bool used = b.airState == PodLink::AirBoth || b.airState == PodLink::AirFirstAlone;
      bool over = b.flags & PodLink::FirstOverRange;
      return {"Airspeed", "MS5525DSO " DOT " pitot, the whole range",
              has ? fmt("%.1f kt", pod.reply.airspeedCentiKt * .01f) : podWord(pod.unavailable(PodLink::Airspeed)),
              apart ? "Disagrees with SDP33" : over ? "Past its range" : used ? "Receiving" : own ? "Repeats itself" : "No data",
              used && !over ? good : amber};
    }
    case secondAirRow: {
      const PodLink::Board& b = pod.reply.board;
      if (!shownMk1b(pod)) return {"Airspeed check", "SDP33 " DOT " pitot, to 96 kt", "None fitted", "Not installed", faint};
      if (!pod.fresh()) return {"Airspeed check", "SDP33 " DOT " pitot, to 96 kt", podWord(pod.unavailable(PodLink::Airspeed)), "No data", amber};
      bool own = isfinite(b.secondPa), apart = b.airState == PodLink::AirApart;
      bool past = own && fabsf(b.secondPa) >= AirspeedPair::secondRangePa;
      return {"Airspeed check", "SDP33 " DOT " pitot, to 96 kt", own ? pascals(b.secondPa) : "No data",
              apart                                      ? "Disagrees with MS5525"
              : b.airState == PodLink::AirSecondAlone    ? "Answers for MS5525"
              : past                                     ? "Past its range"
              : own                                      ? "Receiving"
                                                         : "No data",
              apart || !own || b.airState == PodLink::AirSecondAlone ? amber : good};
    }
    case podPowerRow: {
      const PodLink::Board& b = pod.reply.board;
      if (!shownMk1b(pod)) return {"Pod battery", "INA228 " DOT " cell monitor, laser switch", "None fitted", "Not installed", faint};
      if (!pod.fresh()) return {"Pod battery", "INA228 " DOT " cell monitor, laser switch", podWord(pod.unavailable(PodLink::Pressure)), "No data", amber};
      bool read = b.cellRead(), low = b.power & PodLink::CellLow;
      return {"Pod battery", "INA228 " DOT " cell monitor, laser switch", read ? fmt("%.2f V", b.cellVolts()) : "No data",
              !read ? "No data" : low ? "Low" : b.power & PodLink::OnUsb ? "On USB" : "Good", read && !low ? good : amber};
    }
    case airRow: {
      // The SHT41 out in the air on the pod, or what stands in for it (AirTempFeed, Ahrs.h): the pod's box,
      // corrected by what it read beside the SHT41, or the cabin's. A stand-in's figure is amber.
      bool probe = pod.has(PodLink::AirTemp) && airTemp.source == AirTempSource::Probe, any = isfinite(outsideAirC);
      bool fitted = pod.knownSensors & PodLink::AirTemp;
      return {"Outside air", "SHT41 " DOT " temperature and humidity", any ? celsiusText(outsideAirC) : "No figure",
              probe                                          ? "Receiving"
              : airTemp.probeDoubted                         ? "Doubted: pod box stands in"
              : airTemp.source == AirTempSource::PodChip     ? "Pod box stands in"
              : airTemp.source == AirTempSource::Cabin       ? "Cabin stands in"
              : fitted                                       ? "No data"
                                                             : "Not installed",
              probe ? good : any || fitted ? amber : faint};
    }
    case terrainRow: {
      // The terrain alerting as a whole: the store on the card, the look-ahead, its test and the inhibit.
      bool failed = __atomic_load_n(&terrain::storeFailed, __ATOMIC_ACQUIRE) ||
                    terrainSelfTest.result == TerrainSelfTest::Failed;
      bool store = terrain::fetch != nullptr;
      static char phase[16];
      snprintf(phase, sizeof(phase), "%s", clearance::phaseName(clearance::Phase(terrainLook.phase)));
      phase[0] = char(toupper(phase[0]));
      return {"Terrain", "Terrain store " DOT " look-ahead and alerts",
              failed ? "Failed" : terrainInhibit ? "Inhibited" : !store ? "No store" : terrainLook.looking ? phase : "Standing by",
              failed           ? "Failed"
              : terrainInhibit ? "Inhibited"
              : !store         ? "No store"
              : terrainLook.looking ? "Looking ahead"
                                    : "Ready",
              failed || terrainInhibit ? amber : store ? good : faint};
    }
    default: {  // batteryRow
      static_assert(batteryRow < podFirstRow, "the battery is the panel's");
      // Charging or charged is the normal state; on the cell, a low cell or a fault is worth a look.
      const BoardPower& b = boardPower;
      BoardPower::State s = b.state(millis());
      bool cell = s == BoardPower::Charging || s == BoardPower::Charged || s == BoardPower::OnBattery ||
                  s == BoardPower::Idle;
      return {"Battery", "TP4059 charger " DOT " board controller",
              cell ? fmt("%.2f V " DOT " %u%%", b.cellMv * .001f, b.percent) : BoardPower::name(s),
              b.low() && s == BoardPower::OnBattery ? "Low" : BoardPower::name(s),
              s == BoardPower::Charging || s == BoardPower::Charged ? good
              : s == BoardPower::NoBattery                          ? faint
                                                                    : amber};
    }
  }
}
// The list takes the left of the group, every sensor a row; what is chosen is told in full to its right.
constexpr int systemsListW = 300, systemsSplit = setX + systemsListW, systemsDetailL = systemsSplit + 17, systemsRowH = 48;
// The sensor list's own rows: all of them down the page, under the two groups' heads.
constexpr int systemsHeadH = 26, systemRowH = (H - railTop - 2 * systemsHeadH) / systemRows;
constexpr int systemRowY(int row) {
  return railTop + systemsHeadH * (row < podFirstRow ? 1 : 2) + row * systemRowH;
}
// The GPS in detail: the sky as the receiver sees it, how much of it is in the solution and on
// both bands, how good the fix is and whether anything vouches for it, then where the panel
// thinks it is and from what.
void drawSky(int cx, int cy, int radius) {
  circle(cx, cy, radius, white, 3, .5f);
  circle(cx, cy, radius * .5f, white, 2, .5f);  // 45 degrees up.
  line(cx - radius, cy, cx + radius, cy, white, 2);
  line(cx, cy - radius, cx, cy + radius, white, 2);
  label(cx, cy - radius - 5, "N", faint, Centre);
  if (!gps.hasSky()) {
    text(b13, cx, cy + 4, gps.fresh() ? "Waiting for the sky" : "No receiver", faint, Centre);
    return;
  }
  // Unused first, so a used satellite is never hidden under one that is not.
  for (int pass = 0; pass < 2; pass++)
    for (unsigned i = 0; i < gps.skyCount; i++) {
      const GpsSatellite& s = gps.sky[i];
      if (s.used != bool(pass) || s.elevation < 0 || s.elevation > 90 || s.azimuth < 0 || s.azimuth > 360) continue;
      float r = radius * (90 - s.elevation) / 90.f, a = s.azimuth * .017453293f;
      float x = cx + r * sinf(a), y = cy - r * cosf(a);
      if (s.used) {
        circle(x, y, 4, ice);
        if (s.dual) circle(x, y, 7, ice, 18, .6f);  // L1 and L5 both.
      } else if (s.cno)
        circle(x, y, 3.5f, dim, 32, .7f);  // Heard, not used.
      else
        circle(x, y, 1.6f, faint);  // Expected there, not heard.
    }
}
void drawGpsDetail() {
  constexpr int cx = systemsDetailL + 62, cy = 198, radius = 60, x1 = systemsDetailL + 150, x2 = setR;
  drawSky(cx, cy, radius);
  bool sky = gps.hasSky(), fix = gps.hasFix();
  auto figure = [&](int y, const char* name, const char* value, uint16_t c) {
    label(x1, y, name, faint);
    text(b15s, x1, y + 20, value, c);
  };
  // The sky's own used marks, so the count and the dots on the plot always agree.
  unsigned used = 0;
  for (uint8_t i = 0; sky && i < gps.skyCount; ++i) used += gps.sky[i].used;
  figure(134, "IN USE", sky ? fmt("%u of %u", used, gps.inView()) : gps.fresh() ? fmt("%u", gps.satellites) : DASH DASH,
         gps.fresh() ? ink : faint);
  figure(176, "L1 + L5", sky && fix ? fmt("%u satellites", gps.dualUsed()) : DASH DASH, sky && fix ? ink : faint);
  figure(218, "ACCURACY", fix ? fmt(PLUSMINUS "%.1f m " DOT " DOP %.1f", gps.horizontalAccuracyM, gps.pdop) : DASH DASH,
         fix ? ink : faint);
  // A position the panel will not use (GpsPositionCheck, CabinGps.h) is said here, where the receiver's own
  // flags are: there is no fix for the lines above to describe.
  const char* integrity = gps.spoofed() ? "Spoofing indicated"
                          : gps.jammed() ? "Jamming indicated"
                          : gps.fresh() && gps.valid && gps.position.doubted
                              ? (gps.position.jumped ? "Position jumped" : "Position not moving")
                          : !fix ? DASH DASH
                          : gps.corrected && gps.authenticated ? "SBAS " DOT " OSNMA"
                          : gps.corrected     ? "SBAS"
                          : gps.authenticated ? "OSNMA"
                                              : "Unaugmented";
  figure(260, "INTEGRITY", integrity,
         gps.jammed() || gps.spoofed() || (gps.fresh() && gps.valid && gps.position.doubted) ? amber : fix ? ink : faint);
  // A legend for the dots, under the sky.
  circle(systemsDetailL + 6, 284, 4, ice);
  label(systemsDetailL + 14, 288, "USED", faint);
  circle(systemsDetailL + 62, 284, 4, ice);
  circle(systemsDetailL + 62, 284, 7, ice, 18, .6f);
  label(systemsDetailL + 74, 288, "L1+L5", faint);
  int y = 322;
  auto row = [&](const char* name, const char* value, uint16_t c = ink) {
    dataRow(systemsDetailL, x2, y, name, value, c);
    y += 34;
  };
  const Shown& s = shown;
  const char* where = s.place ? fmt("%.5f  %.5f", s.placeLatitude, s.placeLongitude) : "None yet";
  switch (s.placeSource) {
    case PositionSource::Gps: row("Position", where); break;
    case PositionSource::Last: row("Last position", where); break;
    case PositionSource::DeadReckoning:
      row(fmt("DR " DOT " " PLUSMINUS "%s NM", oneFigure(s.placeUncertaintyNm)), where, amber);
      break;
    default: row("Old position", where, s.place ? amber : faint);
  }
  if (!fix && lastFix.known && lastFix.dated)
    row("Last fix, UTC", fmt("%04u-%02u-%02u %02u:%02u", lastFix.year, lastFix.month, lastFix.day, lastFix.hour, lastFix.minute));
  else
    row("Receiver", gps.software[0] ? gps.software : DASH DASH);
}
// The head of a detail: its name, its state with a dot, and a line of what it is.
void detailHead(const char* name, const char* status, uint16_t statusColour, const char* about, uint16_t aboutColour = dim) {
  text(k22, systemsDetailL, railTop + 33, name, ink);
  if (*status) statusRight(setR, railTop + 31, status, statusColour);
  textFit(b12, systemsDetailL, railTop + 53, setR - systemsDetailL, about, aboutColour);
  hline(systemsSplit + 1, W, railTop + 67);
}
void systemsTab() {
  settingsShell("Systems", "");
  const PodStatus& pod = shownPod();
  vline(systemsSplit, railTop, H);
  // Where each comes from: the panel, or the pod out in the air (its link is the Sensor pod page's).
  for (int group = 0; group < 2; group++) {
    int y = systemRowY(group ? podFirstRow : 0) - systemsHeadH;
    label(setL, y + 18, group ? "SENSOR POD" : "PANEL", faint);
    hline(setX, systemsSplit, y + systemsHeadH - 1);
  }
  for (int i = 0; i < systemRows; i++) {
    SystemLine line = systemLine(i, pod);
    int y = systemRowY(i), mid = y + systemRowH / 2 - 1;
    rowGround(setX, y, systemsListW, systemRowH - 1, i == systemRow);
    statusDot(setL + 2, mid, line.colour);
    textMid(b15s, setL + 16, mid, line.name, i == systemRow ? ice : ink);
    textMid(b13, systemsSplit - 14, mid, line.value, dim, Right);
    target(setX, y, systemsListW, systemRowH, SelectSystem, i);
  }
  SystemLine line = systemLine(systemRow, pod);
  detailHead(line.name, line.status, line.colour, line.part);
  const auto& r = pod.reply;
  const auto& d = r.diag;
  bool detailed = pod.fresh();
  int y = railTop + 90;
  auto row = [&](const char* name, const char* value, uint16_t c = ink) {
    dataRow(systemsDetailL, setR, y, name, value, c);
    y += 33;
  };
  switch (systemRow) {
    case attitudeRow:
      row("Acceleration, m/sÂ²", vector3(cabin.accel, cabin.accelAt, 2));
      row("Angular rate, rad/s", vector3(cabin.gyro, cabin.gyroAt, 2));
      row("Linear acceleration, m/sÂ²", vector3(cabin.linear, cabin.linearAt, 2));
      row("Gravity, m/sÂ²", vector3(cabin.gravity, cabin.gravityAt, 2));
      row("Turn compensation", cabin.ahrsSpeed > 0 ? fmt("%.0f kt along the nose", cabin.ahrsSpeed / .514444f) : "No speed");
      // With a pod that has a gyro: how far apart the two sources are, and which is not believed.
      if (attitudeChain.podExpected)
        row("Pod and panel apart",
            attitudeChain.podDoubted     ? "Pod's doubted"
            : attitudeChain.panelDoubted ? "Panel's doubted"
            : isfinite(attitudeChain.apart) ? fmt("%.1f" DEG, attitudeChain.apart)
                                            : "Only one",
            attitudeChain.podDoubted || attitudeChain.panelDoubted || !isfinite(attitudeChain.apart) ? amber : ink);
      else
        row("Accelerometer trust", fmt("%.2f", cabin.ahrsTrust));
      row("BNO085 fusion", freshSample(cabin.bnoAt, 500) ? fmt("%+.1f" DEG "  %+.1f" DEG, cabin.bnoBank, cabin.bnoPitch) : "No feed");
      // The cross-check (GpsAttitude.h): the bank GPS velocity gives, and how far the shown one is from it.
      row("Bank from GPS velocity",
          !gpsAttitude.checking              ? "Not checking"
          : isfinite(gpsAttitude.bankError) ? fmt("%+.0f" DEG " " DOT " %.0f" DEG " off", gpsAttitude.bank,
                                                  fabsf(gpsAttitude.bankError))
                                            : fmt("Path %+.0f" DEG, gpsAttitude.path));
      break;
    case compassRow: {
      bool field = freshSample(cabin.fieldAt, 500), rot = freshSample(cabin.magAt, 500);
      const char* edges[] = {"+X", "+Y", MINUS "X", MINUS "Y"};
      row("Field strength", field ? fmt("%.1f ÂµT", hypotf(hypotf(cabin.field[0], cabin.field[1]), cabin.field[2])) : DASH DASH);
      row("Field XYZ, ÂµT", vector3(cabin.field, cabin.fieldAt, 1));
      row("Field quality", field ? fmt("%d / 3", int(cabin.fieldQuality)) : DASH DASH);
      row("Rotation quality", rot ? fmt("%d / 3", int(cabin.magQuality)) : DASH DASH);
      row("Fused bearing", rot && cabin.magHorizontal ? fmt("%s" DEG, heading3(cabin.magnetic)) : DASH DASH);
      row("Field bearing", isfinite(localFieldBearing) ? fmt("%s" DEG, heading3(localFieldBearing)) : DASH DASH);
      row("Nose edge", fmt("%s %s", edges[mount.edge], mount.front ? "set" : "default"));
      break;
    }
    case cabinPressureRow: {
      bool bar = freshSample(pressure.at, 1200);
      row("Pressure", bar ? fmt("%.2f hPa", pressure.hPa) : "No feed");
      row("Chip temperature", bar ? fmt("%.1f " DEG "C", pressure.temperatureC) : "No feed");
      row("Pressure altitude", bar ? fmt("%s ft", thousands(lroundf(pressure.altitudeFt))) : "No feed");
      row("Altitude tape uses", altitudeSource == AltitudeSource::Static  ? "Pod static"
                                : altitudeSource == AltitudeSource::Cabin ? "This sensor"
                                                                          : "Nothing");
      // GPS altitude against the altimeter (GpsAltitudeCheck): the difference, and what is made of it.
      const GpsAltitudeCheck& c = gpsAltitudeCheck;
      // The difference after the temperature (GpsAltitudeCheck::correctedFt), and why it is not judged.
      static const char* const silent[] = {"", "GPS settling", "interference", "few satellites", "GPS geometry",
                                           "statics apart", "over 18,000 ft", "GPS doubted"};
      row("GPS less altimeter",
          !isfinite(c.differenceFt) ? "Not compared"
          : c.failing()             ? fmt("%+ld ft " DOT " GPS doubted", lroundf(c.differenceFt))
          : c.why != GpsAltitudeCheck::Judging
              ? fmt("%+ld ft " DOT " not judged: %s", lroundf(c.correctedFt), silent[c.why])
          : c.settingOff && c.suggested
              ? fmt("%+ld ft " DOT " set %d.%02d?", lroundf(c.steadyFt), c.suggested / 100, c.suggested % 100)
          : c.settingOff ? fmt("%+ld ft " DOT " limit %ld " DOT " no setting", lroundf(c.steadyFt), lroundf(c.limitFt))
                         : fmt("%+ld ft " DOT " limit %ld", lroundf(c.correctedFt), lroundf(c.limitFt)));
      row("Temperature", isfinite(c.deviationC) ? fmt("ISA %+ld " DEG "C " DOT " corrected", lroundf(c.deviationC))
                                                : "Not measured " DOT " 15 % allowed");
      break;
    }
    case terrainRow: {
      bool store = terrain::fetch != nullptr, bad = __atomic_load_n(&terrain::storeFailed, __ATOMIC_ACQUIRE);
      row("Store", bad     ? "Failed its checks"
                   : store ? fmt("%.0f arc-second " DOT " %u runways", terrain::base, terrain::runwayCount)
                           : "None on the card");
      // Sealed (tools/terrain.py): every table, index and chunk of heights read is checked against its sum.
      row("Checksums", bad && terrain::storeFault ? fmt("Failed: %s", terrain::storeFault)
                       : !store                   ? DASH DASH
                       : terrain::sealed          ? "Checked as read"
                                                  : "None " DOT " seal the store");
      row("Obstacles", terrain::obstacleSet ? thousands(long(terrain::obstacleSet->count)) : "None");
      // The look-ahead's phase of flight and the clearance it holds the path to (TerrainClearance.h).
      const TerrainLook& t = terrainLook;
      char phase[16];
      snprintf(phase, sizeof(phase), "%s", clearance::phaseName(clearance::Phase(t.phase)));
      phase[0] = char(toupper(phase[0]));
      row("Look-ahead",
          terrainInhibit ? "Inhibited"
          : !t.looking   ? "Not looking"
          : isfinite(t.thresholdNm)
              ? fmt("%s " DOT " %ld ft " DOT " rwy %.1f NM", phase, lroundf(t.cautionFt), t.thresholdNm)
              : fmt("%s " DOT " %ld ft", phase, lroundf(t.cautionFt)));
      const TerrainSelfTest& test = terrainSelfTest;
      row("Last test", test.result == TerrainSelfTest::Passed   ? "Passed"
                       : test.result == TerrainSelfTest::Failed ? fmt("Failed: %s", test.failure)
                                                                : "Not run");
      // What the alerts say, and the inhibit, are set in Flight; the test is the foot's.
      break;
    }
    case lightRow:
      row("ALS output", freshSample(light.at, 1000) ? fmt("%s counts", thousands(light.counts)) : "No feed");
      break;
    case gpsRow:
      drawGpsDetail();
      break;
    case podStaticRow:
      row("Pressure", pod.has(PodLink::Pressure) ? fmt("%.2f hPa", r.pressurePa * .01f) : DASH DASH);
      row("Chip temperature", pod.has(PodLink::Pressure) ? celsiusText(r.temperatureCentiC * .01f) : DASH DASH);
      row("Registers", detailed && d.bmpAddress ? hexBytes(d.bmpBytes, 6) : DASH DASH);
      row("I2C address", detailed && d.bmpAddress ? fmt("0x%02X", d.bmpAddress) : DASH DASH);
      row("Altitude tape uses", altitudeSource == AltitudeSource::Static ? "This sensor" : "Cabin pressure");
      break;
    case airRow: {
      // The still air's temperature (OutsideAir, Ahrs.h), what the SHT41 itself reads (warmer in flight, by the
      // air it slows), the humidity, and the pod's box beside it, which stands in without it.
      bool probe = pod.has(PodLink::AirTemp);
      row("Outside air", isfinite(outsideAirC) ? celsiusText(outsideAirC) : DASH DASH);
      row("Taken from", airTempSourceText(),
          airTemp.standingIn(pod.knownSensors & PodLink::AirTemp) || airTemp.source == AirTempSource::None ? amber : ink);
      row("SHT41 reads", probe ? celsiusText(probeAirC) : pod.knownSensors & PodLink::AirTemp ? podWord(pod.unavailable(PodLink::AirTemp)) : "None fitted");
      row("Humidity", probe ? fmt("%.0f%%", outsideHumidity) : DASH DASH);
      row("Pod box reads", pod.has(PodLink::Pressure) ? celsiusText(r.temperatureCentiC * .01f) : DASH DASH);
      row("True airspeed from", isfinite(airTemp.ratio) ? (airTemp.standardDay ? "A standard day" : "The air measured") : DASH DASH,
          airTemp.standardDay && (pod.knownSensors & PodLink::AirTemp) ? amber : ink);
      break;
    }
    case laserRow: {
      const char* angle = DASH DASH;
      if (detailed && d.angleState == PodLink::AngleValid) angle = fmt("Raw 0x%X", (d.angleHigh << 8) | d.angleLow);
      if (detailed && d.angleState == PodLink::AngleFailed) angle = fmt("Failed 0x%X", d.angleStatus);
      if (detailed && d.angleState == PodLink::NoAngleReply) angle = "No valid reply";
      row("State", detailed && laserRepeat.stuck ? "Repeats one range" : laserState(pod), detailed && laserRepeat.stuck ? amber : ink);
      row("Range", pod.has(PodLink::Range) ? fmt("%.1f m", r.rangeDm * .1f) : DASH DASH);
      if (detailed && r.board.mk1b()) row("Power switch", laserSwitch(r.board), r.board.power & PodLink::LaserPowered ? ink : amber);
      row("UART reply", detailed ? hexBytes(d.laserBytes, d.laserCount) : DASH DASH);
      row("Reply period", detailed && r.periodMs ? fmt("%u ms", r.periodMs) : DASH DASH);
      row("Angle query", angle);
      row("Power-on test", !detailed || !d.bootSeen ? "Not observed" : d.bootStatus == 1 ? "Passed" : fmt("Error 0x%X", d.bootError));
      break;
    }
    case batteryRow: {
      const BoardPower& b = boardPower;
      BoardPower::State s = b.state(millis());
      bool read = s != BoardPower::NoReading;
      row("State", BoardPower::name(s));
      row("Cell", read && s != BoardPower::NoBattery ? fmt("%.2f V", b.cellMv * .001f) : DASH DASH);
      row("Charge", read && s != BoardPower::NoBattery ? fmt("%u%%%s", b.percent, b.low() ? " " DOT " low" : "") : DASH DASH);
      row("Power from", !read ? DASH DASH : s == BoardPower::OnBattery ? "The cell" : "USB");
      row("Charge light", read ? BoardPower::ledName(b.led) : DASH DASH);
      row("ADC pin", read ? fmt("%u mV " DOT " %s", b.pinMv, b.bigEndian ? "MSB first" : "LSB first") : DASH DASH);
      row("Registers 04-0A", read ? hexBytes(b.raw + 4, 7) : DASH DASH);
      break;
    }
    case secondAirRow: {
      // The MK1-B's second airspeed sensor: exact near nothing, and out of range past 1,500 Pa. It is what
      // the first is checked against, what finds the first's zero at rest, and what answers when the first
      // is silent (AirspeedPair, PodAir.h).
      const PodLink::Board& b = r.board;
      bool mk1b = detailed && b.mk1b();
      row("State", !detailed ? "Pod offline" : mk1b ? airPairState(pod) : "None fitted");
      row("SDP33 reads", mk1b ? pascals(b.secondPa) : DASH DASH);
      row("MS5525 reads", mk1b ? pascals(b.firstPa) : DASH DASH);
      row("Apart by", mk1b && isfinite(b.firstPa) && isfinite(b.secondPa) && fabsf(b.secondPa) < AirspeedPair::secondRangePa
                          ? pascals(b.firstPa - b.zeroPa - b.secondPa)
                          : DASH DASH,
          mk1b && b.airState == PodLink::AirApart ? amber : ink);
      row("Apart is over", mk1b && isfinite(b.secondPa) ? pascals(AirspeedPair::apartPa + AirspeedPair::apartShare * fabsf(b.secondPa)) : DASH DASH);
      row("In range to", fmt("%ld Pa " DOT " 93 kt", lroundf(AirspeedPair::secondRangePa)));
      break;
    }
    case podPowerRow: {
      // The MK1-B's cell as its power monitor reads it, and the switch between the cell and the laser
      // (CellGuard, PodAir.h).
      const PodLink::Board& b = r.board;
      bool mk1b = detailed && b.mk1b(), read = mk1b && b.cellRead();
      row("Cell", read ? fmt("%.2f V", b.cellVolts()) : !detailed ? "Pod offline" : mk1b ? "No reading" : "None fitted",
          read && (b.power & PodLink::CellLow) ? amber : ink);
      row("Current", read ? fmt("%d mA", int(b.cellMa)) : DASH DASH);
      row("Power from", !mk1b ? DASH DASH : b.power & PodLink::OnUsb ? "USB" : "The cell");
      row("Laser switch", mk1b ? laserSwitch(b) : DASH DASH,
          mk1b && !(b.power & PodLink::LaserPowered) ? amber : ink);
      row("Low under", fmt("%.1f V " DOT " said in flight", CellGuard::lowV));
      row("Laser off under", fmt("%.1f V", CellGuard::laserOffV));
      row("Pod off under", fmt("%.1f V", CellGuard::deadV));
      break;
    }
    default: {  // pitotRow
      const PodLink::Board& b = r.board;
      if (detailed && b.mk1b()) {
        // An MK1-B: the airspeed the pod answers with, which of its two sensors that is, and the first's own.
        row("State", airPairState(pod), b.airState == PodLink::AirBoth || b.airState == PodLink::AirFirstAlone ? ink : amber);
        row("Airspeed", pod.has(PodLink::Airspeed) ? fmt("%.1f kt", r.airspeedCentiKt * .01f) : DASH DASH);
        row("Answered with", isfinite(r.differentialPa) ? pascals(r.differentialPa) : DASH DASH);
        row("MS5525 reads", b.flags & PodLink::FirstOverRange ? fmt("Over %s", pascals(b.firstPa)) : pascals(b.firstPa),
            b.flags & PodLink::FirstOverRange ? amber : ink);
        row("Its zero, by the SDP33", pascals(b.zeroPa));
        row("SDP33 reads", pascals(b.secondPa));
        row("Dropouts", fmt("%lu", (unsigned long)iasDropouts));
        break;
      }
      bool decoded = pod.pitotDecoded();
      row("State", pitotState(pod));
      row("Airspeed", pod.has(PodLink::Airspeed) ? fmt("%.1f kt", r.airspeedCentiKt * .01f) : DASH DASH);
      row("Differential", decoded && isfinite(r.differentialPa) ? fmt("%ld Pa", lroundf(r.differentialPa)) : DASH DASH);
      row("Chip temperature", decoded ? fmt("%.1f " DEG "C", PodLink::pitotTempC(d)) : DASH DASH);
      row("I2C reply", detailed ? hexBytes(d.airBytes, d.airCount) : DASH DASH);
      row("Dropouts", fmt("%lu", (unsigned long)iasDropouts));
    }
  }
  // The foot of the detail: the one setting or test that goes with the system, where it has one.
  constexpr int foot = H - 64;
  if (systemRow == attitudeRow) {
    // The raw vectors above, with the cabin's pressure and light, five times a second over USB, for a computer.
    hline(systemsSplit + 1, W, foot);
    settingName(systemsDetailL, foot, 64, "USB data stream", "Vectors, pressure, light, as CSV");
    offOn(setR, foot + 12, 40, csv, ToggleCsv);
  } else if (systemRow == gpsRow) {
    // Use only the GPS satellites WAAS vouches for. Out of reach of the WAAS satellites that leaves Galileo and
    // BeiDou.
    hline(systemsSplit + 1, W, foot);
    settingName(systemsDetailL, foot, 64, "WAAS integrity", "Only satellites WAAS vouches for");
    offOn(setR, foot + 12, 40, gps.wantIntegrity, ToggleWaasIntegrity);
  } else if (systemRow == terrainRow) {
    // The pilot's test, on the ground: the rules, the phrases and the store checked, then the result shown and
    // said, for the pilot to see and hear.
    bool ground = airGroundState.state != AirGround::Airborne, store = terrain::fetch != nullptr;
    hline(systemsSplit + 1, W, foot);
    settingName(systemsDetailL, foot, 64, "Self-test", !store ? "Needs the terrain store" : ground ? "Seen and heard" : "On the ground",
                ink, store && ground ? dim : faint);
    key(setR - offOnW, foot + 12, offOnW, 40, "Test", TerrainTest, 0, ground && store ? Plain : Disabled);
  }
}

// ---- Calibrate ------------------------------------------------------------------------------
float lateralElevation() {
  return asinf(constrain(sinf(hand.bank * DEG_TO_RAD) * cosf(hand.pitch * DEG_TO_RAD), -1.f, 1.f)) * RAD_TO_DEG;
}
// Logged, each change: in the road test the mount was set three times on the bench and nothing
// in the log said so; it had to be found from the attitude shown against the sensor's own tilt.
void storeMount(const char* what) {
  logNote("PANEL MOUNT %s edge=%u leveled=%u front=%u", what, unsigned(mount.edge), unsigned(mount.leveled),
          unsigned(mount.front));
  applyCabinMount(mount);
  if (!prefsReady || prefs.putBytes("mount", &mount, sizeof(mount)) != sizeof(mount))
    alignmentNote = "Active for this session. Storage unavailable.";
}
// Set wings level, from the tap to the save. Still is the gyro under 3 degrees a second for a second with the
// filter holding an attitude: a hand settling the unit or a tap on its glass is more, an engine idling under
// it is less (1 degree a second, the old line taken at the instant of the tap, refused a unit in a running
// car and one still ringing from the tap itself). The level is then taken and kept. It waits 10 s for that,
// through the attitude coming back after the last level, and says which it is waiting for.
constexpr uint32_t levelStillMs = 1000, levelGiveUpMs = 10000;
constexpr float levelStillRate = 3 * DEG_TO_RAD;
bool levelWaitingForAttitude() {
  return !freshSample(hand.poseAt, 500) || hand.aligning;
}
void observeLevel() {
  uint32_t now = millis();
  if (now - levelStartedAt >= levelGiveUpMs) {
    gesture = Idle;
    alignmentNote = levelWaitingForAttitude() ? "Not set: no attitude from the sensor."
                                              : "Not set: the unit kept moving. Rest it and tap again.";
    return;
  }
  bool still = !levelWaitingForAttitude() && hypotf(hypotf(hand.gyro[0], hand.gyro[1]), hand.gyro[2]) <= levelStillRate;
  if (!still) {
    levelSteadySince = 0;
    return;
  }
  if (!levelSteadySince) levelSteadySince = now ? now : 1;
  if (now - levelSteadySince < levelStillMs) return;
  // What the level was taken from: the attitude read before it (how far the old level was from this one),
  // how long after the tap, and the weight the filter was giving the accelerometer. On the road test
  // a level saved a second after the unit was put down, the attitude still 12 degrees from where it came to
  // rest, left the horizon 7 degrees nose up for the drive, and nothing in the log said the level was early.
  logNote("PANEL MOUNT level taken %.1f s after the tap: attitude read pitch %+.1f bank %+.1f before it, accelerometer weight %.2f",
          (now - levelStartedAt) * .001f, hand.pitch, hand.bank, cabin.ahrsTrust);
  mount.level(hand.rawPose);
  // The pod's gyro on the same level, from its frame of this moment. The aircraft is still, so both feel gravity
  // alone. Not heard, the pod keeps the level it had, or none, and is then not a source of attitude.
  const PodStatus pod = readPodStatus();
  if (pod.has(PodLink::Attitude)) {
    const int16_t* p = pod.attitude.pose;
    podMount.level(Rotation{p[0] / 32767.f, p[1] / 32767.f, p[2] / 32767.f, p[3] / 32767.f});
    bool kept = prefsReady && prefs.putBytes("mount_pod", &podMount, sizeof(podMount)) == sizeof(podMount);
    logNote("PANEL MOUNT pod level taken%s", kept ? "" : ", not stored");
  }
  gesture = Idle;
  alignmentNote = pod.has(PodLink::Attitude) ? "Level saved, panel and pod." : "Level saved.";
  storeMount("level");
}
void observeGesture() {
  if (gesture == Idle) return;
  if (gesture == Levelling) return observeLevel();
  if (!freshSample(hand.poseAt, 350)) {
    gesture = Idle;
    alignmentNote = "IMU feed lost. Start again.";
    return;
  }
  float delta[] = {hand.pitch - startElevation[0], lateralElevation() - startElevation[1]};
  if (gesture == Raise) {
    if (fmaxf(fabsf(delta[0]), fabsf(delta[1])) < 15) return;
    frontCandidate = Mount::liftedEdge(delta[0], delta[1]);
    if (frontCandidate < 0) {
      alignmentNote = "Lift one edge squarely, then return to level.";
      return;
    }
    gesture = Lower;
    alignmentNote = "";
  } else if (fabsf(delta[0]) <= 4 && fabsf(delta[1]) <= 4) {
    mount.edge = (mount.edge + frontCandidate) % 4;
    mount.front = 1;
    gesture = Idle;
    alignmentNote = "Nose direction saved. Relative yaw zeroed.";
    storeMount("nose");
  }
}
// A moving aircraft has ram pressure on the probe. Refuse when GPS shows motion. With no fix, as in a
// hangar, GPS cannot say, and the zero is allowed on the confirm tap: but not in flight, where a zero taken
// with GPS lost would be taken in the ram pressure of the cruise.
bool stoppedForZero() {
  if (gps.hasFix() && gps.knots >= 2) {
    snprintf(zeroNote, sizeof(zeroNote), "Groundspeed %.0f kt. Zero only when stopped.", gps.knots);
    return false;
  }
  if (airGroundState.state == AirGround::Airborne) {
    snprintf(zeroNote, sizeof(zeroNote), "In flight. Zero only when stopped.");
    return false;
  }
  return true;
}
bool zeroBusy(const PodStatus& p) {
  bool waiting = p.zero.pending && !p.zero.expired(frameNow);
  return waiting || p.reply.zeroState == PodLink::ZeroCollecting;
}
// Cabin refusal, handshake, then the pod's own result.
const char* pitotZeroStatus(const PodStatus& p, uint16_t& colour) {
  colour = amber;
  if (*zeroNote) return zeroNote;
  if (!p.fresh()) return "Pod offline";
  if (p.zero.expired(frameNow)) return "No response from the pod";
  if (p.zero.pending) return "Sending the request";
  colour = dim;
  switch (p.reply.zeroState) {
    case PodLink::ZeroCollecting: colour = ice; return "Collecting still-air samples";
    case PodLink::ZeroSaved: colour = good; return "Zero saved";
    case PodLink::ZeroUnstable: colour = amber; return "Failed: pressure was not steady";
    case PodLink::ZeroTimeout: colour = amber; return "Failed: no usable samples";
    case PodLink::ZeroStorage: colour = amber; return "Failed: pod storage";
    default: return "Available below 2 kt groundspeed";
  }
}
// The calibrations in a list down the left, each with where it stands, and the one chosen in full to its
// right: what it does, its steps with the one under way lit, what it reads, and its keys at the foot.
// Laid like Systems, so the two read alike.
enum Calibration { LevelCal, NoseCal, CompassCal, PitotCal, PictureCal };
struct CalibrationLine {
  const char* name;
  const char* state;
  uint16_t colour;
};
struct CompassState {
  bool swinging, kept, canSave, field, rot, model;
  const compass::Swing* swing;
};
CompassState compassState() {
  CompassState c{};
  c.field = freshSample(hand.fieldAt, 500), c.rot = freshSample(hand.magAt, 500);
  c.canSave = cabinHeading.source == NorthRef::Magnetic && c.field && c.rot && hand.fieldQuality >= 2 && hand.compassSave != 1;
  c.swing = compassSwing && compassSwing->active ? compassSwing : nullptr;
  c.swinging = c.swing;
  c.kept = compassInstall.valid();
  c.model = north.fieldHorizontalUt > 1;
  return c;
}
CalibrationLine calibrationLine(int row) {
  const PodStatus& pod = framePod;
  switch (row) {
    case LevelCal: {
      bool working = gesture == Levelling;
      return {"Level reference", working ? "Working" : mount.leveled ? "Saved" : "Not set", working ? ice : mount.leveled ? good : dim};
    }
    case NoseCal: {
      bool nosing = gesture == Raise || gesture == Lower;
      return {"Nose direction", nosing ? "Listening" : mount.front ? "Saved" : "Not set", nosing ? ice : mount.front ? good : dim};
    }
    case CompassCal: {
      CompassState c = compassState();
      if (c.swing) return {"Compass", fmt("%d" DEG " of 360", c.swing->coveredDeg()), ice};
      if (c.kept) return {"Compass", installedHeading.magnetic ? "Installed" : "Settling", installedHeading.magnetic ? good : ice};
      return {"Compass",
              cabinHeading.disagreement ? "Disagrees"
              : hand.compassSave == 2   ? "Sensor's saved"
              : hand.compassSave < 0    ? "Save failed"
              : hand.compassSave == 1   ? "Saving"
              : c.canSave               ? "Ready to save"
                                        : "Not swung",
              hand.compassSave == 2 ? good : c.canSave ? ice : hand.compassSave < 0 || cabinHeading.disagreement ? amber : dim};
    }
    case PitotCal: {
      bool has = pod.fresh() && isfinite(pod.reply.zeroCounts);
      if (pod.fresh() && pod.reply.zeroState == PodLink::ZeroCollecting) return {"Pitot zero", "Collecting", ice};
      return {"Pitot zero", has ? "Saved" : pod.fresh() ? "No zero" : "Pod offline", has ? good : pod.fresh() ? amber : dim};
    }
    default:
      return {"Picture position", pictureLead ? fmt("%d px left", pictureLead) : "Not shifted", pictureLead ? good : dim};
  }
}
// The level and the nose share one note (alignmentNote): each detail shows the ones about it, and the two that
// are about both (a mount that could not be stored, the axes put back).
bool noteAbout(const char* words, bool level) {
  auto starts = [&](const char* head) { return !strncmp(words, head, strlen(head)); };
  if (starts("Active") || starts("Factory")) return true;
  return level ? starts("Level") || starts("Not set") : starts("Nose") || starts("Lift") || starts("IMU");
}
// A calibration's steps, numbered down the detail: one done is dim, the one under way ice, those to come ink.
// Returns the line under the last.
int calibrationSteps(int y, const char* const* steps, int count, int now) {
  for (int i = 0; i < count; i++) {
    uint16_t c = now < 0 ? ink : i < now ? faint : i == now ? ice : ink;
    text(k17, systemsDetailL, y, fmt("%d", i + 1), now == i ? ice : faint);
    textFit(b15, systemsDetailL + 22, y, setR - systemsDetailL - 22, steps[i], c);
    y += 26;
  }
  return y;
}
void calibrateTab() {
  // Reset is the group's own key, in the head beside Close; the second touch does it.
  constexpr int resetW = 190;
  settingsShell("Calibrate", "", closeX - resetW);
  headKey(closeX, resetW, confirmClear ? "Confirm reset" : "Reset level and nose", ClearMount, 0, confirmClear ? Danger : Plain);
  bool pose = freshSample(hand.poseAt, 500);
  const PodStatus& pod = framePod;

  // The list: a row each, as tall as the page allows, its state under its name.
  vline(systemsSplit, railTop, H);
  constexpr int rowH = (H - railTop) / calibrationRows;
  for (int i = 0; i < calibrationRows; i++) {
    CalibrationLine line = calibrationLine(i);
    int y = railTop + i * rowH, mid = y + rowH / 2 - 1;
    rowGround(setX, y, systemsListW, rowH - 1, i == calibrationRow);
    statusDot(setL + 2, mid - 9, line.colour);
    textMid(b15s, setL + 16, mid - 9, line.name, i == calibrationRow ? ice : ink);
    textMid(b13, setL + 16, mid + 13, line.state, line.colour == good ? dim : line.colour);
    target(setX, y, systemsListW, rowH, SelectCalibration, i);
  }

  // The detail: its head, its steps, what it reads, and its keys across the foot. Where it stands is the list's,
  // beside it, and not said again.
  CalibrationLine line = calibrationLine(calibrationRow);
  line.state = "";
  constexpr int stepsY = railTop + 100, keyH = 44, keyY = H - 16 - keyH, keyW = setR - systemsDetailL, half = keyW / 2;
  int y = 0;
  auto row = [&](const char* name, const char* value, uint16_t c = ink) {
    dataRow(systemsDetailL, setR, y, name, value, c);
    y += 33;
  };
  // A note from the last attempt, under the readings: what went wrong, or what was saved.
  auto note = [&](const char* words, uint16_t c) {
    if (words && *words) textFit(b13, systemsDetailL, keyY - 14, keyW, words, c);
  };
  auto footKey = [&](int x0, int w, const char* name, Action action, KeyStyle style) {
    key(systemsDetailL + x0, keyY, w, keyH, name, action, 0, style);
  };
  switch (calibrationRow) {
    case LevelCal: {
      detailHead("Level reference", line.state, line.colour, "The attitude that reads level. Relative yaw is zeroed with it.");
      bool levelling = gesture == Levelling;
      static const char* const steps[] = {"Rest the unit in its level-flight attitude.", "Set wings level.",
                                          "Keep it still for a second."};
      y = calibrationSteps(stepsY, steps, 3, levelling ? 2 : -1) + 22;
      label(systemsDetailL, y, "NOW READS", faint);
      y += 30;
      bool reads = pose && !hand.aligning;
      row("Pitch", reads ? fmt("%+.1f" DEG, hand.pitch) : DASH DASH);
      row("Roll", reads ? fmt("%+.1f" DEG, hand.bank) : DASH DASH);
      note(levelling                   ? (levelWaitingForAttitude() ? "Waiting for the attitude sensor."
                                          : !levelSteadySince        ? "Hold the unit still."
                                                                     : "Measuring. Keep it still.")
           : gesture == Idle && noteAbout(alignmentNote, true) ? alignmentNote
                                                               : "",
           levelling ? ice : !strncmp(alignmentNote, "Not set", 7) || !strncmp(alignmentNote, "Active", 6) ? amber : dim);
      footKey(0, keyW, levelling ? "Cancel" : "Set wings level", LevelMount, levelling ? Selected : gesture == Idle ? Plain : Disabled);
      break;
    }
    case NoseCal: {
      detailHead("Nose direction", line.state, line.colour, "Which edge of the unit faces forward.");
      static const char* const steps[] = {"Identify nose.", "Raise the forward edge 15" DEG " or more.", "Lower it back to level."};
      int now = gesture == Raise ? 1 : gesture == Lower ? 2 : -1;
      y = calibrationSteps(stepsY, steps, 3, now) + 22;
      label(systemsDetailL, y, "SAVED", faint);
      y += 30;
      row("Turned from the sensor's axes", mount.front ? fmt("%d" DEG, mount.edge * 90) : "Not chosen", mount.front ? ink : dim);
      bool levelling = gesture == Levelling;
      // What happened last, or why the key is off.
      note(noteAbout(alignmentNote, false) ? alignmentNote
           : !pose                          ? "Waiting for the attitude sensor."
           : levelling                      ? "Level reference is being set."
                                            : "",
           !strncmp(alignmentNote, "Nose direction", 14) || !strncmp(alignmentNote, "Factory", 7) || !noteAbout(alignmentNote, false) ? dim : amber);
      footKey(0, keyW, gesture == Idle || levelling ? "Identify nose" : "Cancel", DetectFront,
              !pose || levelling ? Disabled : gesture == Idle ? Plain : Selected);
      break;
    }
    case CompassCal: {
      // Its installation calibration (CompassCal.h), swung once where the unit is installed. Without one, the
      // sensor's own calibration and its Save.
      CompassState c = compassState();
      detailHead("Compass", line.state, line.colour, "Swung once where the unit is installed, for the iron near it.");
      static const char* const steps[] = {"Swing compass, on level ground.", "Turn slowly through a full circle.",
                                          "It finishes by itself."};
      y = calibrationSteps(stepsY, steps, 3, c.swing ? (c.swing->coveredDeg() >= 360 ? 2 : 1) : -1) + 22;
      if (c.swing) {
        // How far round, as a bar: the circle to close.
        label(systemsDetailL, y, "THE CIRCLE", faint);
        fill(systemsDetailL, y + 10, keyW, 6, keyFill);
        fill(systemsDetailL, y + 10, keyW * constrain(c.swing->coveredDeg(), 0, 360) / 360, 6, ice);
        y += 46;
        bool tilted = c.swing->tiltSpreadDeg() > compass::Swing::maxTiltSpreadDeg;
        row("Samples", thousands(long(c.swing->taken)));
        row("Tilt spread", fmt("%.1f" DEG, c.swing->tiltSpreadDeg()), tilted ? amber : ink);
        note(!c.model ? "Needs a GPS position: the world's field there." : tilted ? "Too much tilt: keep to level ground." : "",
             amber);
        footKey(0, half + 1, "Cancel", CompassSwing, Selected);
        footKey(half, keyW - half, "Fit now", CompassFit, c.swing->enough() ? Plain : Disabled);
      } else if (c.kept) {
        label(systemsDetailL, y, "INSTALLED", faint);
        y += 30;
        row("Offset", fmt("%.0f uT", compassInstall.offsetUt()));
        row("Scatter", fmt("%.1f" DEG, compassInstall.errorDeg));
        row("Field strength", isfinite(installedHeading.horizontalRatio) ? fmt("%.0f%% of the model's", installedHeading.horizontalRatio * 100)
                                                                       : DASH DASH);
        note(compassNote, compassStorageError ? amber : dim);
        footKey(0, half + 1, "Swing again", CompassSwing, pose ? Plain : Disabled);
        footKey(half, keyW - half, confirmCompassClear ? "Confirm clear" : "Clear", CompassClear, confirmCompassClear ? Danger : Plain);
      } else {
        // The sensor's own calibration, graded 0 to 3, and its Save from a field graded 2.
        label(systemsDetailL, y, "THE SENSOR'S OWN", faint);
        y += 30;
        row("Field", c.field ? fmt("%d/3", int(hand.fieldQuality)) : DASH DASH, c.field && hand.fieldQuality >= 2 ? ink : dim);
        row("Rotation", c.rot ? fmt("%d/3", int(hand.magQuality)) : DASH DASH, c.rot && hand.magQuality >= 2 ? ink : dim);
        note(compassNote, amber);
        footKey(0, half + 1, "Swing compass", CompassSwing, pose ? Plain : Disabled);
        footKey(half, keyW - half, "Save sensor's", SaveCompass, c.canSave ? Plain : Disabled);
      }
      break;
    }
    case PitotCal: {
      detailHead("Pitot zero", line.state, line.colour, "The probe's reading in still air, taken off every one after.");
      static const char* const steps[] = {"Stop, with the probe out of any wind.", "Zero pitot.", "Confirm still air."};
      bool busy = zeroBusy(pod);
      y = calibrationSteps(stepsY, steps, 3, busy ? 2 : confirmZero ? 2 : -1) + 22;
      label(systemsDetailL, y, "ZERO", faint);
      y += 30;
      bool has = pod.fresh() && isfinite(pod.reply.zeroCounts);
      row("Saved", has ? fmt("%.1f counts", pod.reply.zeroCounts) : pod.fresh() ? "None" : DASH DASH, has ? ink : dim);
      // Where the zero stands, over the key: refused, sent, collecting, saved or why it failed.
      uint16_t zeroColour;
      const char* zero = pitotZeroStatus(pod, zeroColour);  // Sets the colour: called before it is read.
      note(zero, zeroColour);
      bool canZero = pod.fresh() && !busy;
      footKey(0, keyW, confirmZero ? "Confirm still air" : "Zero pitot", ZeroPitot, !canZero ? Disabled : confirmZero ? Danger : Plain);
      break;
    }
    default: {
      // Where the picture sits on the glass, for a panel whose glass shows it to one side: set once, with the
      // panel installed.
      detailHead("Picture position", line.state, line.colour, "Where the picture sits on the glass.");
      static const char* const steps[] = {"With the panel installed, look at its left edge.", "Shift until no strip shows there."};
      y = calibrationSteps(stepsY, steps, 2, -1) + 22;
      label(systemsDetailL, y, "SHIFT", faint);
      y += 30;
      row("Left of where the glass puts it", fmt("%d px", pictureLead));
      key(systemsDetailL, keyY, half + 1, keyH, "Left", PictureNudge, 0, pictureLead < pictureLeadMax ? Plain : Disabled, true);
      key(systemsDetailL + half, keyY, keyW - half, keyH, "Right", PictureNudge, 1, pictureLead > 0 ? Plain : Disabled, true);
      break;
    }
  }
}

// ---- Sensor pod -----------------------------------------------------------------------------
void podTab() {
  settingsShell("Sensor pod", "");
  const PodStatus& pod = shownPod();
  const auto& r = pod.reply;
  constexpr int nameH = 64, top = railTop;
  if (!*pod.paired) {
    // The pods in range, a row each, with the key that pairs it.
    textMid(b15s, setL, top + 24, "Nearby pods", ink);
    statusRight(setR, top + 29, podStorageError ? "Storage unavailable" : !pod.ready ? "Radio starting" : "Searching", podStorageError ? amber : ice);
    hline(setX, W, top + 48);
    memcpy(displayedPods, pod.nearby, sizeof(displayedPods));
    if (!pod.count) text(b15, setL, top + 84, "Looking for a powered sensor pod.", dim);
    for (unsigned i = 0; i < pod.count && i < 3; i++) {
      int y = top + 49 + 72 * i;
      iconRadio(setL + 12, y + 30, ice);
      text(k22, setL + 40, y + 33, displayedPods[i].id, ink);
      text(b13, setL + 40, y + 54, fmt("Signal %d dBm", displayedPods[i].rssi), dim);
      key(controlX, y + 12, controlW, 48, "Pair", PairPod, i, Selected);
      hline(setX, W, y + 71);
    }
    text(b13, setL, H - 18, "A paired pod reconnects on its own whenever it has power.", dim);
    return;
  }
  // The pod as a thing paired: its name and whether it is answering, the link's health, its sensors and whether
  // each works, and the key that forgets it. What they read is in Systems, where a tap on one opens it.
  bool up = pod.fresh();
  iconRadio(setL + 12, top + 28, up ? ice : dim);
  textMid(k22, setL + 40, top + nameH / 2, live ? pod.paired : "Simulated pod", ink);
  const char* link = podStorageError    ? "Storage unavailable"
                     : !pod.ready       ? "Radio starting"
                     : up               ? "Receiving"
                     : pod.incompatible ? "Version mismatch"
                     : pod.connected    ? "Waiting for data"
                                        : "Reconnecting";
  statusRight(setR, top + nameH / 2 + 5, link, up ? good : amber);
  hline(setX, W, top + nameH);
  constexpr int low = top + nameH;
  vline(setMid, low + 1, H);
  label(setL, low + 26, "LINK");
  int y = low + 52;
  auto row = [&](const char* name, const char* value, uint16_t c = ink) {
    dataRow(setL, setMid - 16, y, name, value, c);
    y += 30;
  };
  // The signal as last read, kept once the pod goes quiet: what a lost link had before it went.
  row("Signal", pod.signalDbm < 0 ? fmt("%d dBm", pod.signalDbm) : DASH DASH, up ? ink : dim);
  row("Round trip", up ? fmt("%lu ms", (unsigned long)pod.rttMs) : DASH DASH);
  row("Replies", thousands(long(pod.samples)));
  // An outage is a gap of more than half a second between replies (PodRadio.h): how many since power-on, and
  // the longest.
  row("Gaps over 0.5 s", pod.outages ? fmt("%lu " DOT " longest %.1f s", (unsigned long)pod.outages, pod.longestOutageMs * .001f) : "None");
  row("Protocol", up ? fmt("v%u", r.version) : fmt("v%u expected", PodLink::version), pod.incompatible ? amber : ink);
  // The pod's own account of itself, in every reply (PodLink::Health): how long it has run, what started it,
  // the starts no one asked for (a watchdog, a panic, a brownout) and the step its loop was at, and how often
  // it has had to start its sensors' bus again. A pod from before 12 December 2026 sends none of it.
  y += 34;
  label(setL, y - 26, "POD");
  const PodLink::Health& h = r.health;
  bool told = up && h.sent();
  if (up) {
    unsigned long s = r.podTxMs / 1000;
    row("Up for", fmt("%lu:%02lu:%02lu", s / 3600, s / 60 % 60, s % 60));
  } else
    row("Up for", DASH DASH);
  static char started[24];
  snprintf(started, sizeof(started), "%s", told ? PodLink::resetName(h.resetReason - 1) : up ? "Not reported" : DASH DASH);
  started[0] = char(toupper(started[0]));
  row("Last start", started, told && PodLink::unaskedReset(h.resetReason - 1) ? amber : told ? ink : dim);
  row("Restarts by itself", !told ? DASH DASH : h.unasked() ? fmt("%u " DOT " in %s", unsigned(h.unasked()), PodLink::stepName(h.lastStep())) : "None",
      told && h.unasked() ? amber : ink);
  row("Sensor bus restarts", !told ? DASH DASH : h.busRecoveries ? fmt("%u", unsigned(h.busRecoveries)) : "None",
      told && h.busRecoveries ? amber : ink);
  // Its sensors, in the Systems list's order, each with the word Systems gives it: working, no data, or never
  // seen on this pod. Each row opens the sensor in Systems.
  constexpr int sensorX = setMid + 16, sensorRowH = 40;
  label(sensorX, low + 26, "SENSORS");
  for (int i = podFirstRow; i < systemRows; i++) {
    SystemLine line = systemLine(i, pod);
    int y0 = low + 36 + (i - podFirstRow) * sensorRowH, mid = y0 + sensorRowH / 2;
    statusDot(sensorX + 2, mid - 1, line.colour);
    textMid(b15s, sensorX + 16, mid, line.name, ink);
    text(b13, setR - 22, mid + 4, line.status, line.colour, Right);
    iconChevronRight(setR - 6, mid, dim);
    hline(sensorX, setR, y0 + sensorRowH);
    target(setMid + 1, y0, W - setMid - 1, sensorRowH, OpenSystemRow, i);
  }
  // Pairing: one pod at a time. Forgetting it takes a second tap, and a touch on anything else between forgets
  // the first.
  constexpr int keyX = sensorX, keyW = setR - keyX, keyY = H - 16 - 44;
  if (!live) {
    // The simulator's pod is not one to forget: the key is the paired pod's, and it is not shown here.
    text(b13, keyX, keyY - 14, "The simulator's pod, an MK1-B.", dim);
    key(keyX, keyY, keyW, 44, "Forget pod", ForgetPod, 0, Disabled);
    return;
  }
  text(b13, keyX, keyY - 14, "Reconnects whenever it has power.", dim);
  key(keyX, keyY, keyW, 44, confirmForget ? "Confirm forget" : "Forget pod", ForgetPod, 0, confirmForget ? Danger : Plain);
}

// ---- Blackbox -------------------------------------------------------------------------------
// The recorder: this session as it is being written, and the sessions before it, from the
// card's index. A session that ended in a crash, a watchdog or a brownout is amber, and so is
// a recorder that cannot write; everything else is plain.
int blackboxRow = 0;  // 0 this session, then the earlier ones, newest first.
bool confirmDelete = false;
const char* clockText(uint32_t seconds, bool withSeconds) {
  if (withSeconds)
    return fmt("%lu:%02lu:%02lu", (unsigned long)(seconds / 3600), (unsigned long)(seconds / 60 % 60),
               (unsigned long)(seconds % 60));
  return fmt("%lu:%02lu", (unsigned long)(seconds / 3600), (unsigned long)(seconds / 60 % 60));
}
const char* sizeText(uint64_t bytes) {
  if (bytes >= 1000000000ull) return fmt("%.1f GB", bytes / 1e9);
  if (bytes >= 1000000) return fmt("%.1f MB", bytes / 1e6);
  return fmt("%lu KB", (unsigned long)((bytes + 999) / 1000));
}
const char* monthName(int month) {
  static const char* const names[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  return names[constrain(month, 1, 12) - 1];
}
bool abnormalEnd(uint8_t end) {
  return blackbox::abnormal(end);
}
const char* sessionName(const blackbox::Summary& s) {
  return s.year ? fmt("%s %u, %02u:%02u", monthName(s.month), s.day, s.hour, s.minute)
                : fmt("Session %lu", (unsigned long)s.session);
}
const char* flightText(const blackbox::Summary& s, const char* none) {
  return s.flights ? fmt("%s " DOT " %u flight%s", clockText(s.flightSeconds, false), s.flights, s.flights == 1 ? "" : "s")
                   : none;
}
// The firmware as the pilot reads it: its version and the commit it was built from (FirmwareVersion.h).
const char* firmwareText() {
  return fmt("%s " DOT " %s", firmware::version, firmware::commit);
}
void blackboxTab() {
  using namespace blackbox;
  settingsShell("Blackbox", "");
  int count = sessionCount;
  if (blackboxRow > count) blackboxRow = 0;
  State now = state;
  bool writing = now == Recording;
  uint16_t stateColour = writing ? good : now == Starting ? dim : amber;
  const char* stateText = writing ? "Recording" : now == Starting ? "Waiting for card" : now == MemoryOnly ? "Memory only" : "Card error";

  vline(systemsSplit, railTop, H);
  for (int i = 0; i <= count && i < 9; i++) {
    int y = railTop + i * systemsRowH, mid = y + systemsRowH / 2 - 1;
    rowGround(setX, y, systemsListW, systemsRowH - 1, i == blackboxRow);
    if (i == 0) {
      statusDot(setL + 2, mid, stateColour);
      textMid(b15s, setL + 16, mid, "This session", i == blackboxRow ? ice : ink);
      textMid(b13, systemsSplit - 14, mid, clockText(frameNow / 1000, false), dim, Right);
    } else {
      const Summary& s = sessions[i - 1];
      statusDot(setL + 2, mid, abnormalEnd(s.end) ? amber : faint);
      textMid(b15s, setL + 16, mid, sessionName(s), i == blackboxRow ? ice : ink);
      textMid(b13, systemsSplit - 14, mid, clockText(s.seconds, false), dim, Right);
    }
    target(setX, y, systemsListW, systemsRowH, SelectSession, i);
  }
  if (!count) text(b13, setL + 16, railTop + systemsRowH + 30, now == MemoryOnly ? "No card in the panel." : "No earlier sessions.", faint);

  int y = railTop + 90;
  auto row = [&](const char* name, const char* value, uint16_t c = ink) {
    dataRow(systemsDetailL, setR, y, name, value, c);
    y += 33;
  };
  if (blackboxRow == 0) {
    Summary s = current;
    // The file as the card has it: under the number until the GPS gives the date, then under both.
    char file[fileNameCapacity];
    snprintf(file, sizeof(file), "%s", currentFile);
    if (!*file) fileName(file, sizeof(file), s, "BIN");
    const char* where = writing             ? fmt("On the card as LOGS/%s", file)
                        : now == MemoryOnly ? "No card: the last five minutes, in memory"
                        : now == CardError  ? "The card stopped taking it: memory only"
                                            : "Held in memory until the card is ready";
    detailHead("This session", stateText, stateColour, where, writing || now == Starting ? dim : amber);
    row("Running", clockText(frameNow / 1000, true));
    row("Flight time", flightText(s, "On the ground"));
    row("Recorded", writing || now == CardError ? sizeText(cardBytes) : DASH DASH);
    row("Marks", s.marks ? fmt("%u", s.marks) : "None");
    row("Sent over USB", streaming ? fmt("Yes " DOT " %lu baud", (unsigned long)streamBaud) : "No");
    row("Firmware", firmwareText());
    const BootInfo& b = boot;
    if (abnormalEnd(b.previousEnd) || b.crashed)
      row("Last session ended", b.crashed ? fmt("Crash " DOT " %s", b.crashTask) : endName(b.previousEnd), amber);
    if (b.restarts) row("Restarts", fmt("%lu since power-on", (unsigned long)b.restarts), amber);
    // The session's keys, side by side along the foot of the detail: a mark for later, and the earlier
    // sessions deleted, which takes a second tap.
    constexpr int keyY = H - 16 - 44, keyX = systemsDetailL, keysW = setR - keyX, half = keysW / 2;
    key(keyX, keyY, half + 1, 44, "Mark", MarkLog);
    if (confirmDelete)
      key(keyX + half, keyY, keysW - half, 44, "Confirm delete", DeleteLogs, 0, Danger);
    else
      key(keyX + half, keyY, keysW - half, 44, "Delete earlier", DeleteLogs, 0, count && writing ? Plain : Disabled);
    return;
  }
  const Summary& s = sessions[blackboxRow - 1];
  char file[fileNameCapacity];
  snprintf(file, sizeof(file), "%s", sessionFiles[blackboxRow - 1]);
  if (!*file) fileName(file, sizeof(file), s, "BIN");
  detailHead(s.year ? fmt("%u %s %u", s.day, monthName(s.month), s.year) : fmt("Session %lu", (unsigned long)s.session),
             endName(s.end), abnormalEnd(s.end) ? amber : dim,
             fmt("LOGS/%s " DOT " %s", file, sizeText(s.bytes)));
  row("Started, UTC", s.year ? fmt("%02u:%02u:%02u", s.hour, s.minute, s.second) : "No GPS time");
  row("Powered", clockText(s.seconds, true));
  row("Flight time", flightText(s, "None"));
  row("Highest", s.maxAltFt != INT32_MIN ? fmt("%s ft", thousands(s.maxAltFt)) : DASH DASH);
  row("Fastest", s.maxIasKt || s.maxGsKt ? fmt("%u kt IAS " DOT " %u kt GS", s.maxIasKt, s.maxGsKt) : DASH DASH);
  row("Distance", s.distanceNm >= .1f ? fmt("%.1f nm", s.distanceNm) : DASH DASH);
  row("Alerts", s.warnings || s.cautions ? fmt("%u warning%s " DOT " %u caution%s", s.warnings, s.warnings == 1 ? "" : "s",
                                               s.cautions, s.cautions == 1 ? "" : "s")
                                         : "None");
  row("Marks", s.marks ? fmt("%u", s.marks) : "None");
  if (s.end == Crash && s.crashPc) row("Crashed at", fmt("0x%08lx", (unsigned long)s.crashPc), amber);
  if (!s.live) text(b12, systemsDetailL, H - 16, "Simulator only: no live sensors in this session.", faint);
}

void drawSettings() {
  switch (tab) {
    case FlightTab: flightTab(); break;
    case AircraftTab: aircraftTab(); break;
    case SystemsTab: systemsTab(); break;
    case CalibrateTab: calibrateTab(); break;
    case PodTab: podTab(); break;
    case BlackboxTab: blackboxTab(); break;
    case NavDataTab: navDataTab(); break;
    case StorageTab: storageTab(); break;
    default: phoneTab();
  }
}
