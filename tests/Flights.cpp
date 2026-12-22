// End-to-end flights. The simulator flown through the panel's whole loop over the real terrain, from
// a runway to a runway, by a pilot who flies what the display asks: the flight director's bars when it
// is on, the selected heading and altitude by hand when it is not, the runway by eye below the minimums.
// Every change the pilot would notice is written to a timeline as it happens, with the truth beside it:
// each alert and its explanation line, each phrase said, the director's modes, the approach's calls,
// the air-ground state and the terrain's phase. Each alert's first frame is saved as a picture.
//   g++ -std=c++17 -O1 -I tests/host -I firmware/libraries/PodLink/src -o .build/Flights tests/Flights.cpp
//   .build/Flights <terrain store root | region file> [<output folder> | -] [<approach pack root> | -]
//                  [only=<name>,<name>] [jobs=<n>] [timeline=<folder>] [costs=<file>] [scenario=<file>,...]
//                  [list]
// From the project folder; tools/flights.sh does it all. Over the full terrain store all of them, over the
// showcase's region (web/data/terrain.bin) the ones it holds (tests/run.sh). The approach pack in tests/data
// unless another is given. A flight that breaks one of its checks, or a monitor's, is a FAIL; the timelines
// are for reading, and for tools/flightdiff.py. docs/systems/simulator.md says more.
// Every text the display draws passes here (Glass.h's hook), for the monitors below.
void textSeen(const char* s);
#define GLASS_TEXT_SEEN(s) ::textSeen(s)
// And every action taken, pressed or called (PanelActions.h's hook), for the timeline's ACTION lines.
void actionSeen(int action, int arg);
#define PANEL_ACTION_SEEN(action, arg) ::actionSeen(action, arg)
#define main renderScreensMain
#include "RenderScreens.cpp"
#undef main
// The actions' names, in PanelUi.h's order: tools/traceability.py --check holds the two together.
// clang-format off
const char* const actionNames[] = {
    "NoAction", "OpenSettings", "OpenSystems", "OpenGpsDetail", "OpenDirect", "OpenPlan", "OpenBaro", "BaroStep",
    "BaroStandard", "BaroUseGps", "BaroCancel", "BaroSet", "DirectorSheet", "DirectorStep", "DirectorPick",
    "DirectorRateSet", "DirectorRibbon", "DirectorClear", "StripTouch", "TapeTouch", "SpeedTouch", "GoToWaypoint",
    "CloseSettings", "SelectTab",
    "BaroNudge", "BaroQuickStandard", "Dimmer", "Brighter", "ToggleAutoBrightness", "PictureNudge", "ToggleTelemetry",
    "SetSound", "AircraftField", "AircraftAdjust", "AircraftReset", "SelectSystem", "SelectCalibration", "OpenSystemRow",
    "ToggleCsv", "ToggleWaasIntegrity", "LevelMount", "DetectFront", "ClearMount", "SaveCompass", "ZeroPitot",
    "PairPod", "ForgetPod", "UseLive", "UseSim", "PauseSim", "ToggleFault",
    "ClearFaults", "SimStart", "OpenSimulator", "CloseSimulator", "LowReset", "HighReset", "LevelSim", "SimThrottle",
    "CloseDirect", "DirectTab", "DirectRow", "DirectPage", "DirectField", "DirectKey", "DirectBackspace",
    "DirectClear", "SearchKey", "SearchBackspace", "SearchClear", "DirectActivate", "AddToPlan", "PlanMove",
    "PlanRemove", "PlanClear", "PlanFly", "EndRoute", "JumpTo", "SimSteer", "SelectSession", "MarkLog", "DeleteLogs",
    "OpenMap", "OpenAirspace", "CloseMap", "MapUpSet", "MapRange", "MapRecentre", "MapTouch", "ProfileTouch",
    "MapPick", "MapFlyDirect", "MapCloseSheet", "MapProfile", "OpenMenu", "CloseMenu", "OpenEmergency",
    "CloseEmergency", "GlideTo", "GlideEnd", "OpenApproach", "CloseApproach", "ApproachTab", "ApproachRow",
    "ApproachAirport", "ApproachFlyBest", "ApproachFly", "ApproachJoin", "ApproachListPage", "ApproachGoAround",
    "ApproachStop", "OpenUsbDisk", "UsbDiskCancel", "ApproachBriefBest", "ApproachDetailTab", "ApproachBack",
    "ApproachLegsPage", "ApproachKey", "ApproachBackspace", "ApproachClear", "StartNear", "ForgetPhone",
    "ShowFlight", "LandHere", "NotLandingHere", "TerrainTest", "TerrainInhibit",
    "EndTerrainInhibit", "ToggleDriving", "EndDriving", "CompassSwing", "CompassFit", "CompassClear",
    "DirectNearest", "OpenCallSign", "CallSignKey", "CallSignBackspace", "CallSignClear", "CallSignDone",
    "CallSignCancel", "SelectAircraft", "AircraftSection", "AircraftStrip", "SetHeightCall",
    "TapNotice", "PutAway", "OpenAlertLog", "AlertLogPage", "CloseAlertLog", "TimerTap", "DirectShow", "DirectView",
    "DirectMapPick", "DirectMapZoom", "DirectMapFit", "DirectMapTouch", "PlanReverse", "PlanInsert", "FaultGroup"
};
// clang-format on
static_assert(sizeof(actionNames) / sizeof(*actionNames) == FaultGroup + 1, "an Action without its name");
#include <functional>
#include <set>
#include <cstdarg>
#if defined(__unix__) || defined(__APPLE__)
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#include <chrono>
#include <fstream>
#include <map>
#include "../firmware/panel/TerrainPack.h"
#include "../web/Region.h"

namespace flights {

void readNow(terrain::Chunk* c) {
  terrain::settle(c, terrainpack::read(c->level, c->row, c->col, c->heights) == terrainpack::Read);
}

// ---- Places -------------------------------------------------------------------------------------
struct RunwayEnd {
  double latitude = NAN, longitude = NAN;  // The threshold.
  float elevationFt = NAN, trueCourse = NAN, lengthM = NAN;
  char ident[8] = "";
};
inline double metresNorth(double lat1, double lat2) {
  return (lat2 - lat1) * 111320.0;
}
inline double metresEast(double lat, double lon1, double lon2) {
  return (lon2 - lon1) * 111320.0 * cos(lat * 0.017453292519943295);
}
// A point `m` metres along `trueCourse` from a place, and `right` metres to its right.
inline void offset(double lat, double lon, float trueCourse, float m, float right, double& outLat,
                   double& outLon) {
  float r = trueCourse * 0.0174533f;
  double n = m * cosf(r) - right * sinf(r), e = m * sinf(r) + right * cosf(r);
  outLat = lat + n / 111320.0;
  outLon = lon + e / (111320.0 * cos(lat * 0.017453292519943295));
}
int airport(const char* ident) {
  for (unsigned i = 0; i < navdata::airportCount; i++)
    if (!strcmp(navdata::airports[i].ident, ident)) return int(i);
  printf("FAIL no %s in the navigation data\n", ident);
  failures++;
  return -1;
}
// The runway end called `end` ("14R") at an airport, from the terrain store's runways.
RunwayEnd runway(const char* airportIdent, const char* end) {
  RunwayEnd r;
  int a = airport(airportIdent);
  if (a < 0) return r;
  Waypoint field = airportWaypoint(unsigned(a));
  for (unsigned i = 0; i < terrain::runwayCount; i++) {
    const terrain::Runway& w = terrain::runways[i];
    for (int k = 0; k < 2; k++) {
      if (strncmp(w.ident[k], end, 4)) continue;
      double n = metresNorth(field.latitude, w.latitude[k]),
             e = metresEast(field.latitude, field.longitude, w.longitude[k]);
      if (hypot(n, e) > 5000) continue;
      r.latitude = w.latitude[k];
      r.longitude = w.longitude[k];
      r.elevationFt = w.elevationFt[k] != -32768 ? w.elevationFt[k] : field.elevationFt;
      double dn = metresNorth(w.latitude[k], w.latitude[1 - k]),
             de = metresEast(w.latitude[k], w.longitude[k], w.longitude[1 - k]);
      r.trueCourse = fmodf(float(atan2(de, dn) / 0.0174533) + 360, 360);
      r.lengthM = float(hypot(dn, de));
      snprintf(r.ident, sizeof(r.ident), "%s", end);
      return r;
    }
  }
  printf("FAIL no runway %s at %s in the store\n", end, airportIdent);
  failures++;
  return r;
}

// ---- The timeline -------------------------------------------------------------------------------
std::string name;       // The flight's.
RunwayEnd destination;  // The runway the flight is going to, for where each line is.
float traceEvery = 0;   // Seconds between TRACE lines; 0 for none.
float nextTraceS = 0;   // When the next is due, in the flight's seconds.
std::string folderOut;  // Where its pictures go; empty for none.
float t0 = 0;           // The flight's start, in host seconds.
std::string timelineDir;   // Where each flight's timeline is written as data; empty for none.
FILE* timeline = nullptr;  // This flight's.
std::set<std::string> timelinesOpened;
long framesPrepared = 0, pagesDrawn = 0;  // For the profile line.
Speaker speaker;
struct Seen {
  std::string alert, detail, detailWords, lateral, vertical, call, leg, ag, phase, approach, page, step,
      minimums;
  int action = -1, actionArg = 0;
  uint32_t actionAt = 0;
  int escape = -1;
  bool directorOn = false, below = false, missed = false, onFinal = false, wheels = false;
} seen;
std::vector<std::string> shotNames;
std::set<std::string> alertsShot;
struct Event {
  float s;
  std::string kind, what;
  float aglFt, iasKt, vsFpm, altFt;
};
std::vector<Event> events;

inline float now_s() {
  return millis() * .001f - t0;
}
inline float truthAgl() {
  return flight.height / flight.foot;
}
inline float truthVs() {
  return flight.vertical * 60 / flight.foot;
}
void note(const char* kind, const std::string& what) {
  Event e{now_s(), kind, what, truthAgl(), flight.ias, truthVs(), flight.altitude / flight.foot};
  events.push_back(e);
  if (timeline && strcmp(kind, "TRACE"))
    fprintf(timeline, "%.1f\t%s\t%s\t%.0f\t%.0f\t%.0f\t%.0f\n", e.s, kind, what.c_str(), e.aglFt, e.iasKt,
            e.vsFpm, e.altFt);
  // Where, against the destination's runway when there is one: miles to its threshold and off its line.
  char where[40] = "";
  if (isfinite(destination.latitude)) {
    double n = metresNorth(destination.latitude, simLatitudeNow()),
           ea = metresEast(destination.latitude, destination.longitude, simLongitudeNow());
    float c = destination.trueCourse * 0.0174533f;
    float along = float(n * cos(c) + ea * sin(c)), right = float(-n * sin(c) + ea * cos(c));
    snprintf(where, sizeof(where), "%5.1f NM %+5.2f", -along / 1852, right / 1852);
  }
  printf("%-14s %6.1f s %5.0f AGL %5.0f MSL %3.0f kt %+5.0f fpm %s  %-8s %s\n", name.c_str(), e.s, e.aglFt,
         e.altFt, e.iasKt, e.vsFpm, where, kind, what.c_str());
}
// The panel's fades (the wind, an alert's explanation line) move on only as frames are drawn, and the loop
// below draws none: a picture is taken after 0.6 s of flight drawn frame by frame, as the panel draws it.
bool fly(float seconds, const std::function<bool()>& until);
bool snapping = false;
void monitorDrawn();
// The air and the sensors a flight is flown in, beyond its own (tests/flights/Realism.h): set as the
// simulator starts, before the flight sets its own wind, and stepped with the aircraft.
std::function<void()> onStart;
std::function<void(float)> onStep;
void snap(const std::string& what) {
  if (!snapping && !flight.crashed) {
    snapping = true;
    fly(.6f, nullptr);
    snapping = false;
  }
  drawPage();
  pagesDrawn++;
  monitorDrawn();
  std::string file = name + "-" + what;
  save(file.c_str());
  shotNames.push_back(file);
}
// ---- Monitors -----------------------------------------------------------------------------------
// Checked on every frame of every flight, on top of each flight's own checks: what no flight may show,
// whatever it flies. Each is told once a flight, with its key; a flight that means one says so with
// allow("<key>"), or allow("<kind>") for every key of the kind (allow("flicker")).
//   text      a number gone wrong drawn anywhere: nan, inf, or an int's end (2147483648...)
//   flicker   an alert gone and back within 3 s (not when a higher one stood over it meanwhile): gone to
//             nothing, to a lower level, or, for a caution, to a caution below it in the order
//   kept      an alert kept up past its condition whose line changed
//   line      a line under a banner with a figure below nothing ("-10 ft below the path")
//   short     a caution or an advisory gone before its least time up (PanelAlerts::keptMs), but for a
//             warning or one above it in the order (any alert, for an advisory)
//   ground    a warning while stopped on the ground
//   banner    the alert's banner over the flight path marker it is flown by
//   voice     a phrase said with no alert up
//   director  bars that are not numbers, or past the director's own limits
//   escape    the box in an escape's colours with nothing on screen that says why: no TERRAIN, OBSTACLE or
//             PULL UP, and no warning or live caution standing over the one the escape carries; or that
//             caution carried with no escape flown; or an escape flown with the ground not watched
//   escape colour  the box's colour moving away from its alert's (amber for the caution, red for PULL UP,
//             magenta with no escape), or not there a quarter of a second after the alert or the escape changed
//   escape arrows  the chevrons from the path marker to the box swinging more than 45 degrees in a frame
//   escape side    the half turn asking for the bank of the other side before its last 30 degrees
std::set<std::string> allowed, told;
std::map<std::string, float> clearedAt;  // When each alert last went, for the flicker.
std::string shownAlert;                  // The alert up at the last frame, and its level.
int shownLevel = 0;
bool shownCarried = false;               // And whether it was a ground caution an escape carried.
std::string badText;  // The first text drawn since the last frame that shows a number gone wrong.
void allow(const std::string& key) {
  allowed.insert(key);
}
void monitorFail(const std::string& key, const char* fmt_, ...) {
  if (allowed.count(key) || allowed.count(key.substr(0, key.find(' '))) || !told.insert(key).second) return;
  char line[300];
  va_list args;
  va_start(args, fmt_);
  vsnprintf(line, sizeof(line), fmt_, args);
  va_end(args);
  printf("FAIL %s: %s at %.1f s [monitor %s]\n", name.c_str(), line, now_s(), key.c_str());
  if (timeline) fprintf(timeline, "%.1f\tFAIL\t%s\t\t\t\t\n", now_s(), line);
  failures++;
}
void monitor() {
  if (!badText.empty()) {
    monitorFail("text", "drew \"%s\"", badText.c_str());
    badText.clear();
  }
  // The simulator's compass and GPS are both right, whatever the wind: HDG DISAGREE is the heading's fusion
  // mistaking one for the other, and a chip that shows with nothing wrong is one a pilot learns to ignore. 58
  // of 152 flights raised it, six and a half hours of it between them, while the GPS in the air took a wind
  // for a turn of the heading (HeadingFusion.h). A flight that fails the compass or the GPS on purpose says
  // so with allowed. Not a replay: a recorded log's sensors are not the simulator's, and may disagree.
  extern void (*replaying)(uint32_t now);
  if (const char* chip = headingFusion.chip(); chip && !strcmp(chip, "HDG DISAGREE") && !replaying) {
    char why[96];
    monitorFail("hdg disagree", "HDG DISAGREE with the compass and the GPS both right: %s",
                headingFusion.explain(why, sizeof(why)));
  }
  // Proves ALR-018.
  std::string now = alerts.text ? alerts.text : "";
  static float upAt = 0;
  // A carried caution goes with its escape, and under any live caution (PanelAlerts::carried).
  if (now != shownAlert && !shownAlert.empty() && shownLevel != PanelAlerts::Warning &&
      now_s() - upAt < PanelAlerts::keptMs * .001f - .05f && !(shownCarried && (!director.escaping() || alerts.text)) &&
      !(alerts.text && (alerts.level > shownLevel ||
                        (alerts.level == shownLevel &&
                         (shownLevel == PanelAlerts::Advisory ||
                          PanelAlerts::rankOf(alerts.text) < PanelAlerts::rankOf(shownAlert.c_str()))))))
    monitorFail("short " + shownAlert, "%s up %.1f s", shownAlert.c_str(), now_s() - upAt);
  if (now != shownAlert) upAt = now_s();
  // Proves ALR-135, ALR-164.
  if (now != shownAlert) {
    // Gone: nothing in its place, or a lower level, or a caution below it in the order, which shows only once
    // this one's condition has ended. One above it may only be standing over it, and that is no flicker.
    // A carried caution stands under every live one, whatever the order: one over it is not its end.
    bool below = !now.empty() && alerts.level == shownLevel && shownLevel == PanelAlerts::Caution &&
                 PanelAlerts::rankOf(alerts.text) > PanelAlerts::rankOf(shownAlert.c_str()) && !shownCarried;
    if (!shownAlert.empty() && (now.empty() || alerts.level < shownLevel || below)) clearedAt[shownAlert] = now_s();
    auto was = clearedAt.find(now);
    if (!now.empty() && was != clearedAt.end() && now_s() - was->second < 3)
      monitorFail("flicker " + now, "%s back %.1f s after it went", now.c_str(), now_s() - was->second);
    shownAlert = now;
    shownLevel = alerts.level;
  }
  shownCarried = alerts.carried;
  // Proves ALR-189.
  // The box in an escape's colours says why, in step with the alert that began it: from its first frame to
  // its last, TERRAIN, OBSTACLE or PULL UP is on screen, or a warning or a live caution stands over the caution
  // the escape carries; and that caution is carried only while the escape is flown. The ground no longer
  // watched ends both in the same frame. Only while the alerts are worked out: a jump's settling skips them.
  if (!simSettling) {
    bool ground = alerts.text && (!strcmp(alerts.text, "TERRAIN") || !strcmp(alerts.text, "OBSTACLE") ||
                                  !strcmp(alerts.text, "PULL UP"));
    bool over = alerts.text && (alerts.level == PanelAlerts::Warning ||
                                (alerts.level == PanelAlerts::Caution && !ground));
    if (director.escaping() && !ground && !over)
      monitorFail("escape", "the box escapes the ground with %s on screen", alerts.text ? alerts.text : "nothing");
    if (alerts.carried && !director.escaping())
      monitorFail("escape carried", "%s carried with no escape flown", alerts.text ? alerts.text : "-");
    // Proves ALR-193.
    if (director.escaping() && (!alerts.groundWatched || terrainInhibit || drivingMode))
      monitorFail("escape", "an escape flown with the ground not watched (%s)", alerts.text ? alerts.text : "nothing");
  }
  // Proves ALR-192.
  // Its colour is the alert's, one source for the box, its chevrons and its marks (BoxCue::alertStep): it
  // moves only toward amber in an escape and red under PULL UP, and is there a quarter of a second after
  // either changed.
  {
    static float escapeWas = 0, urgentWas = 0, steadyS = 0;
    static int wantWas = -1;
    static uint32_t lastMs = 0;
    static std::string flown;
    if (flown != name) flown = name, lastMs = 0, wantWas = -1, escapeWas = boxCue.escape, urgentWas = boxCue.urgent;
    float flightDt = lastMs && millis() > lastMs ? (millis() - lastMs) * .001f : 0;
    lastMs = millis();
    float wantEscape = director.escaping() ? 1 : 0, wantUrgent = director.escaping() && alerts.pullUpShown() ? 1 : 0;
    int want = int(wantEscape) + 2 * int(wantUrgent);
    steadyS = want == wantWas ? steadyS + flightDt : 0;
    wantWas = want;
    if ((boxCue.escape - escapeWas) * (wantEscape - escapeWas) < 0 || (boxCue.urgent - urgentWas) * (wantUrgent - urgentWas) < 0)
      monitorFail("escape colour", "the box's colour moved away from its alert's (%s)", alerts.text ? alerts.text : "nothing");
    if (steadyS > BoxCue::colourS + .05f && (boxCue.escape != wantEscape || boxCue.urgent != wantUrgent))
      monitorFail("escape colour", "the box's colour %.2f/%.2f, not its alert's (%s), %.2f s on", boxCue.escape, boxCue.urgent,
                  alerts.text ? alerts.text : "nothing", steadyS);
    escapeWas = boxCue.escape, urgentWas = boxCue.urgent;
  }
  // Proves ALR-194.
  // Its chevrons lead from the path marker to the box (BoxCue::arrow) and never swing more than 45 degrees
  // in a frame; the half turn asks the side chosen until its last 30 degrees, never the other side.
  {
    static bool shownWas = false;
    static float wayWas = 0, bankWas = 0;
    static std::string flown;
    if (flown != name) flown = name, shownWas = false, bankWas = director.bankTarget;
    bool shownNow = boxCue.arrow(0) > 0 && boxCue.upset < 1 && director.valid;
    float way = atan2f(boxCue.dy, boxCue.dx) * 57.29578f;
    if (shownNow && shownWas && fabsf(remainderf(way - wayWas, 360)) > 45)
      monitorFail("escape arrows", "the chevrons to the box swung from %.0f to %.0f degrees in a frame", wayWas, way);
    shownWas = shownNow, wayWas = way;
    FdInputs in = directorInputs();
    if (director.escaping() && director.escape == FlightDirector::EscapeTurn && isfinite(in.heading)) {
      float toGo = director.escapeToGo(in.heading), side = director.escapeSide;
      if (toGo > 35 && toGo < 325 && director.bankTarget * side < 0 && fabsf(director.bankTarget) > fabsf(bankWas) + .01f)
        monitorFail("escape side", "the half turn %s asks %.0f degrees of bank the other way, %.0f to go",
                    side > 0 ? "right" : "left", director.bankTarget, toGo);
    }
    bankWas = director.bankTarget;
  }
  if (alerts.text && alerts.level == PanelAlerts::Warning && flight.wheels && flight.forward < 1)
    monitorFail(std::string("ground ") + alerts.text, "%s, a warning, stopped on the ground", alerts.text);
  // Only what the director asks for: an axis with nothing set and no escape asks nothing, and its target is
  // the aircraft's own attitude, there to keep the box on the marker.
  bool asksBank = director.lateralSet() || director.escaping(), asksPitch = director.verticalSet() || director.escaping();
  if (director.on && ((asksBank && (!isfinite(director.bankTarget) || fabsf(director.bankTarget) > FlightDirector::escapeBank + .5f)) ||
                      (asksPitch && (!isfinite(director.pitchTarget) || director.pitchTarget < -10.5f || director.pitchTarget > 15.5f))))
    monitorFail("director", "bars at bank %.1f, pitch %.1f", director.bankTarget, director.pitchTarget);
}
// After the flight display is drawn: the banner clear of the path marker (alertTop, FlightScreen.h).
void monitorDrawn() {
  // Proves part of ALR-002, ALR-162.
  if (page != Instrument || !alerts.text || !isfinite(pathMarkerX) || !isfinite(alertY)) return;
  float w = textWidth(b20, alerts.text, b20.size * .13f) + 44, x = CX - w / 2, r = 9;
  if (pathMarkerX > x - r && pathMarkerX < x + w + r && pathMarkerY > alertY - r &&
      pathMarkerY < alertY + 39 + r)
    monitorFail(std::string("banner ") + alerts.text,
                "%s's banner (y %.0f..%.0f, side %d) over the flight path marker (%.0f, %.0f)", alerts.text,
                alertY, alertY + 39, alertSide, pathMarkerX, pathMarkerY);
}

// A replay's sensors instead of the model's (flights/Replay.h): the cabin's, from a recorded log.
void (*replaying)(uint32_t now) = nullptr;
#include "Truth.h"

// What changed since the last frame.
void (*eachFrame)() = nullptr;  // A flight's own look at every frame, besides what watch() notes.
// What a page is called in the timeline's PAGE lines: Settings with its tab, Approaches with its view.
const char* pageName(Page p) {
  switch (p) {
    case Instrument: return "flight";
    case Settings: return "settings";
    case Direct: return "direct";
    case Altimeter: return "altimeter";
    case MapPage: return "map";
    case Emergency: return "emergency";
    case Approaches: return "approaches";
  }
  return "?";
}
std::string pageNow() {
  static const char* const tabs[] = {"flight", "aircraft", "systems",   "calibrate",
                                     "pod",    "blackbox", "simulator", "phone"};
  static const char* const views[] = {"nearest", "airport", "detail", "search"};
  std::string p = pageName(page);
  if (page == Settings) p += std::string(" ") + tabs[tab];
  if (page == Approaches && approachPage.view < 4) p += std::string(" ") + views[approachPage.view];
  return p;
}
// An action taken, by a finger on the screen or a flight calling act() itself: one ACTION line, the same
// action again within a second (a drag, a held key) not repeated.
void actionTaken(int action, int arg) {
  uint32_t now = millis();
  if (action == seen.action && arg == seen.actionArg && now - seen.actionAt < 1000) {
    seen.actionAt = now;
    return;
  }
  seen.action = action, seen.actionArg = arg, seen.actionAt = now;
  if (action >= 0 && action <= CompassClear) note("ACTION", fmt("%s %d", actionNames[action], arg));
}
// The approach's step being flown: its kind, its ARINC leg, its fix; a hold's phase too.
std::string stepNow() {
  if (!flown.flyer.active || flown.flyer.step >= flown.flyer.procedure.count) return "";
  const approach::Step& st = flown.flyer.procedure.steps[flown.flyer.step];
  static const char* const kinds[] = {"to fix", "course to altitude", "intercept", "course only", "arc",
                                      "hold"};
  static const char* const terms[] = {"IF", "TF", "CF", "DF", "FA", "FC", "FD", "FM", "CA", "CD", "CI", "CR",
                                      "RF", "AF", "VA", "VD", "VI", "VM", "VR", "PI", "HA", "HF", "HM"};
  static const char* const phases[] = {"", " entering", " outbound", " inbound"};
  return fmt(
      "%s %s %s%s%s", st.kind < 6 ? kinds[st.kind] : "?", st.pathTerm < 23 ? terms[st.pathTerm] : "?",
      *st.fix ? st.fix : "-", st.missed ? " missed" : "",
      st.kind == approach::Hold ? phases[flown.flyer.holdPhase + 1 < 4 ? flown.flyer.holdPhase + 1 : 0] : "");
}
void watch() {
  monitor();
  truth::frame();
  if (eachFrame) eachFrame();
  auto changed = [](std::string& was, const std::string& now, const char* kind, bool quiet = false) {
    if (now == was) return false;
    was = now;
    if (!quiet) note(kind, now.empty() ? "-" : now);
    return true;
  };
  std::string alert = alerts.text ? alerts.text : "";
  if (alerts.text) {
    const char* lv[] = {"", "advisory", "caution", "warning"};
    alert += std::string(" (") + lv[alerts.level] + ")";
  }
  if (changed(seen.alert, alert, "ALERT") && alerts.text) {
    std::string key = alerts.text;
    if (!alertsShot.count(key) && !snapping) {
      alertsShot.insert(key);
      // The banner is drawn whole and its explanation line has faded in a moment later: the picture
      // waits for the next frames (taken by the caller's loop), so it is marked here.
      std::string file = key;
      for (char& c : file) c = isalnum((unsigned char)c) ? char(tolower(c)) : '-';  // A name a file may have.
      snap("alert-" + file);
    }
  }
  // The explanation line, logged when its words change: its figures move every frame.
  const char* why = alertDetail();
  // Proves ALR-018.
  // An alert kept up past its condition keeps the line it had, frame after frame: the same words and the same
  // figures. And no line has a figure below nothing, as GLIDEPATH's had, kept with the aircraft back on the
  // path: "-10 ft below the path".
  static std::string lineBefore, lineFor;
  if (why && alerts.keptPast && lineFor == alerts.text && lineBefore != why)
    monitorFail(std::string("kept ") + alerts.text, "%s, kept past its condition, changed its line from \"%s\" to \"%s\"",
                alerts.text, lineBefore.c_str(), why);
  lineBefore = why ? why : "";
  lineFor = alerts.text ? alerts.text : "";
  for (const char* p = why; p && *p; p++)
    if (*p == '-' && isdigit((unsigned char)p[1]))
      monitorFail(std::string("line ") + alerts.text, "%s's line reads \"%s\"", alerts.text, why);
  std::string words = why ? why : "";
  words.erase(std::remove_if(words.begin(), words.end(), [](char c) { return isdigit(c) || c == ','; }),
              words.end());
  if (changed(seen.detailWords, words, "DETAIL", true)) note("DETAIL", why ? why : "-");
  // Proves part of ALR-021.
  // Every caution and advisory has its line once it has had time to fade in (checkAlert, RenderScreens.cpp),
  // all the time it is up, not only in its picture. Told once for each alert.
  static std::set<std::string> lineless;
  if (alerts.text && alerts.level != PanelAlerts::Warning && millis() - alerts.since >= 500 && !why &&
      lineless.insert(alerts.text).second) {
    printf("FAIL %s: %s up at %.1f s without its line\n", name.c_str(), alerts.text, now_s());
    failures++;
  }
  changed(seen.lateral, director.on ? director.lateralName() : "", "FD-LAT",
          !director.on && seen.lateral.empty());
  changed(seen.vertical, director.on ? director.verticalName() : "", "FD-VERT",
          !director.on && seen.vertical.empty());
  // The escape in its colours, once each a flight, as the pilot sees it: under the caution, under PULL UP,
  // and with the caution carried after the ground ahead has cleared.
  if (director.escaping() && boxCue.escape >= 1 && alerts.text && !snapping) {
    const char* kind = boxCue.urgent >= 1                        ? "escape-warning"
                       : alerts.carried                          ? "escape-carried"
                       : alerts.level == PanelAlerts::Caution &&
                               millis() - alerts.since > 500 &&
                               boxCue.urgent <= 0                ? "escape-caution"
                                                                 : nullptr;
    if (kind && !alertsShot.count(kind)) {
      alertsShot.insert(kind);
      snap(kind);
    }
  }
  int esc = director.escaping() ? int(director.escape) * (director.escapeSide < 0 ? -1 : 1) : 0;
  if (esc != seen.escape) {
    seen.escape = esc;
    note("ESCAPE", esc == 0                                  ? "none"
                   : abs(esc) == FlightDirector::EscapeClimb ? "climb"
                   : esc < 0                                 ? "turn left"
                                                             : "turn right");
  }
  const char* ags[] = {"unknown", "ground", "airborne"};
  changed(seen.ag, ags[airGroundState.state], "AIR/GND");
  changed(seen.phase,
          terrainLook.looking ? clearance::phaseName(clearance::Phase(terrainLook.phase)) : "not looking",
          "PHASE");
  changed(seen.leg, leg.active ? leg.to.ident : "", "LEG");
  changed(seen.approach, flown.flyer.active ? flown.name : "", "APPROACH");
  changed(seen.minimums,
          flown.flyer.active
              ? fmt("%s: %s", *flown.flyer.minimums.label ? flown.flyer.minimums.label : "-", flown.minimums)
              : "",
          "MINIMUMS", !flown.flyer.active && seen.minimums.empty());
  changed(seen.step, stepNow(), "STEP", !flown.flyer.active && seen.step.empty());
  changed(seen.page, pageNow(), "PAGE");
  changed(seen.call, flown.call ? flown.call : "", "CALL", true);
  if (flown.flyer.active && flown.guide.onFinal != seen.onFinal) {
    seen.onFinal = flown.guide.onFinal;
    note("APPROACH", seen.onFinal ? "on the final" : "off the final");
  }
  if (flown.flyer.active && flown.guide.belowMinimums != seen.below) {
    seen.below = flown.guide.belowMinimums;
    note("APPROACH", seen.below ? "below the minimums" : "above the minimums");
  }
  if (flown.flyer.active && flown.guide.missed != seen.missed) {
    seen.missed = flown.guide.missed;
    note("APPROACH", seen.missed ? "missed approach" : "missed approach over");
  }
  if (flight.wheels != seen.wheels) {
    seen.wheels = flight.wheels;
    note("WHEELS", flight.wheels ? "on the ground" : "lift-off");
  }
}

// ---- The pilot ----------------------------------------------------------------------------------
// Flies by the display as a pilot does: what the panel shows, never the truth, except out of the
// window (the runway below the minimums, the ground in the flare).
struct Pilot {
  enum Task : uint8_t { Parked, Takeoff, Director, Hand, Land, Stunt };
  Task task = Parked;
  // Hand flying: a magnetic heading (or a true course to fly by the GPS track when `byTrack`), an
  // altitude reached at `rateFpm`, the speed held with the throttle; or, when `pitchForSpeed`, the
  // speed held with the pitch at a fixed throttle (a climb).
  float heading = NAN, altitudeFt = NAN, rateFpm = 700, speedKt = 100, throttle = NAN, maxBank = 25;
  bool byTrack = false, pitchForSpeed = false;
  // Followed when the flight director is on: its bars, and the power its mode wants.
  float climbThrottle = 1;
  // How the pilot answers a warning: PULL UP flown as the manual says, after this long.
  float reactS = 1.5f;
  bool answersWarnings = true;
  // A terrain caution by hand is climbed for while it is up. Without this, only while the look-ahead calls it,
  // not while the director's escape carries it (PanelAlerts::carried): the pilot levels off as the ground ahead
  // clears, and the caution comes again, as a pilot head down in a page might fly it.
  bool climbsCarried = true;
  bool engineFailed = false;  // The throttle does nothing: whatever the pilot sets, the engine gives none.
  uint32_t warnedAt = 0, quietSince = 0;
  bool escaping = false;
  // Landing: the runway, flown to by eye.
  RunwayEnd rwy;
  float flareFt = 18;
  float pathDeg = 3;  // Land's path to the aim point.
  // Inner state.
  float pitchCmd = 0, throttleCmd = .6f;
  // A stunt: the controls set by the flight itself each step.
  std::function<void(float)> stunt;
};
Pilot pilot;

inline float shownIas() {
  return shown.ias ? shown.iasKt : flight.ias;
}
inline float shownAlt() {
  return shown.alt ? shown.altFt : flight.altitude / flight.foot;
}
inline float shownVs() {
  return shown.vs ? shown.vsFpm : truthVs();
}
inline float shownHeading() {
  return shown.hdg ? shown.heading : north.shown(flight.heading);
}

void throttleFor(float speedKt, float dt) {
  pilot.throttleCmd = constrain(pilot.throttleCmd + dt * .04f * (speedKt - shownIas()), 0.f, 1.f);
  flight.throttle = pilot.throttleCmd;
}
// Pitch toward a vertical speed: a slow integral and a little straight from the error.
void pitchForRate(float fpm, float dt, float vs = NAN) {
  float err = fpm - (isfinite(vs) ? vs : shownVs());
  pilot.pitchCmd = constrain(pilot.pitchCmd + dt * .0035f * err, -12.f, 15.f);
  flight.commandPitch = constrain(pilot.pitchCmd + .002f * err, -15.f, 18.f);
}
// Pitch for a speed: slow, as the speed follows the pitch only over seconds; faster gains porpoise.
void pitchForSpeed(float kt, float dt) {
  float err = shownIas() - kt;
  pilot.pitchCmd = constrain(pilot.pitchCmd + dt * .06f * err, -8.f, 15.f);
  flight.commandPitch = constrain(pilot.pitchCmd + .4f * err, -8.f, 18.f);
}
void bankForHeading(float dt) {
  (void)dt;
  if (!isfinite(pilot.heading)) {
    flight.commandBank = 0;
    return;
  }
  float now = pilot.byTrack && shown.trk ? shown.track : shownHeading();
  float err = remainderf(pilot.heading - now, 360);
  flight.commandBank = constrain(err * 1.6f, -pilot.maxBank, pilot.maxBank);
}
// The approach speed, with half the gust factor added in rough air (none in light turbulence), as taught.
float approachSpeedKt() {
  float sigmaKt = flight.gustiness / flight.knot;
  return aircraft.approachKt + constrain(1.5f * sigmaKt - 2, 0.f, 10.f);
}
// The flaps as the manual has them: take-off flap for the roll and the climb, up at 700 ft; landing flap on
// a final under 1,500 ft and for a landing by eye; take-off flap again going around, and in the circuit.
float pilotFlaps() {
  bool landing = pilot.task == Pilot::Land ||
                 (flown.flyer.active && flown.guide.onFinal && !flown.guide.missed && truthAgl() < 1500);
  if (pilot.task == Pilot::Takeoff || (flight.wheels && flight.throttle > .5f)) return .5f;
  if (landing) return 1;
  // In the circuit, from the downwind on: take-off flap under 1,200 ft within 3 NM of the runway, not
  // climbing.
  bool circuit = isfinite(destination.latitude) && !flight.wheels && flight.vertical < .5f &&
                 truthAgl() < 1200 &&
                 hypot(metresNorth(destination.latitude, simLatitudeNow()),
                       metresEast(destination.latitude, destination.longitude, simLongitudeNow())) < 3 * 1852;
  if (circuit) return .5f;
  if (flight.flaps > .75f && !flight.wheels) return .5f;
  if (flight.flaps > .25f && truthAgl() > 700) return 0;
  return flight.flaps;
}
// Toward the runway's centreline and down a line (pathDeg, 3 degrees) to a point 300 m past its threshold,
// by eye (the truth: it is out of the window); then the flare and the roll.
void flyToRunway(float dt) {
  const RunwayEnd& r = pilot.rwy;
  double lat = simLatitudeNow(), lon = simLongitudeNow();
  double n = metresNorth(r.latitude, lat), e = metresEast(r.latitude, r.longitude, lon);
  float c = r.trueCourse * 0.0174533f;
  float along = float(n * cos(c) + e * sin(c)), right = float(-n * sin(c) + e * cos(c));
  if (flight.wheels) {
    flight.throttle = 0;
    flight.commandPitch = 0;
    flight.commandBank = 0;
    flight.heading = r.trueCourse;  // The rudder keeps it on the centreline.
    return;
  }
  // Lateral: aim at a point 600 m ahead on the centreline.
  float trueTrack = atan2f(flight.groundEast(), flight.groundNorth()) / 0.0174533f;
  float wanted = r.trueCourse - constrain(atan2f(right, 600) / 0.0174533f, -30.f, 30.f);
  float err = remainderf(wanted - trueTrack, 360);
  flight.commandBank = constrain(err * 1.5f, -15.f, 15.f);
  float height = truthAgl();
  if (height > pilot.flareFt) {
    float toAim = 300 - along;  // metres to the aim point
    float slope = tanf(pilot.pathDeg * 0.0174533f);
    float aboveFt = flight.altitude / flight.foot - r.elevationFt - toAim * slope / flight.foot;
    float gs = hypotf(flight.groundEast(), flight.groundNorth()) / flight.knot;
    float rate = -gs * 101.3f * slope - aboveFt * 4;
    // No more than 1,000 fpm down, the stabilised approach's limit: asked for 1,200 a high final overshot to
    // 1,450 at 450 ft and met Mode 1's caution line (pattern-kawo), as a pilot diving for the runway should.
    pitchForRate(constrain(rate, -1000.f, 300.f), dt);
    throttleFor(approachSpeedKt(), dt);
    if (pilot.engineFailed) pitchForSpeed(aircraft.glideKt, dt);  // No power to hold a path with: the speed.
  } else {
    // The flare: power off, the sink eased to a hundred feet a minute or so as the wheels near the ground,
    // judged by eye against the ground (which may rise to meet them), from no lower than level.
    flight.throttle = 0;
    pilot.pitchCmd = fmaxf(pilot.pitchCmd, 0);
    float err = -(60 + height * 12) + flight.closure() / flight.foot * 60;
    pilot.pitchCmd = constrain(pilot.pitchCmd + dt * .0035f * err, -12.f, 15.f);
    flight.commandPitch = pilot.pitchCmd + .002f * err;
    flight.commandPitch = constrain(flight.commandPitch, 0.f, 10.f);
    flight.commandBank = constrain(flight.commandBank, -3.f, 3.f);
  }
}
// The power the director's vertical mode wants.
float directorThrottle(float dt) {
  using FD = FlightDirector;
  if (director.escaping()) return 1;
  if (director.vertical == FD::LevelChange) {
    bool up = director.selectedAltitude > shownAlt();
    return up ? pilot.climbThrottle : .25f;
  }
  if (director.vertical == FD::Glide) return 0;
  float speed = flown.flyer.active && flown.guide.onFinal ? approachSpeedKt() + 5 : pilot.speedKt;
  throttleFor(speed, dt);
  return pilot.throttleCmd;
}
// Proves ALR-194.
// An escape flown by following the box (the director's bars, never the pilot's own pull) keeps the aircraft
// off the ground: its least height over the ground goes in the timeline as it ends, and under 100 ft fails.
void escapeFollowed() {
  static bool was = false, followed = true;
  static float least = INFINITY;
  static std::string flown;
  if (flown != name) flown = name, was = false;
  bool now = director.escaping();
  if (now && !was) least = INFINITY, followed = true;
  if (now) {
    least = fminf(least, truthAgl());
    followed &= pilot.task == Pilot::Director && !pilot.escaping && director.valid;
  }
  if (!now && was) {
    note("ESCAPED", fmt("least %.0f ft over the ground, %s", least, followed ? "the box followed" : "not followed"));
    if (followed && least < 100) monitorFail("escape ground", "the box followed to %.0f ft over the ground", least);
  }
  was = now;
}
void pilotStep(float dt) {
  uint32_t now = millis();
  escapeFollowed();
  flight.flaps = pilotFlaps();
  // A warning answered as trained: full power, wings level and the nose up at the best-rate speed, until
  // the terrain alerts have been quiet for 5 s. A TERRAIN caution on hand: the descent stopped.
  if (pilot.answersWarnings && pilot.task != Pilot::Parked && pilot.task != Pilot::Takeoff &&
      !flight.wheels) {
    bool warned = alerts.text && alerts.level == PanelAlerts::Warning &&
                  (!strcmp(alerts.text, "PULL UP") || !strcmp(alerts.text, "OBSTACLE"));
    bool terrainSaid =
        alerts.text && (!strcmp(alerts.text, "TERRAIN") || !strcmp(alerts.text, "OBSTACLE") ||
                        !strcmp(alerts.text, "SINK RATE") || !strcmp(alerts.text, "DON'T SINK") || warned);
    if (warned && !pilot.warnedAt) pilot.warnedAt = now;
    if (terrainSaid)
      pilot.quietSince = 0;
    else if (!pilot.quietSince)
      pilot.quietSince = now;
    if (pilot.escaping && pilot.quietSince && now - pilot.quietSince >= 5000) {
      pilot.escaping = false, pilot.warnedAt = 0;
      note("PILOT", "climb over");
    }
    // Without the engine there is no climb to give: the glide goes on.
    if (!pilot.escaping && !pilot.engineFailed && pilot.warnedAt &&
        now - pilot.warnedAt >= uint32_t(pilot.reactS * 1000)) {
      note("PILOT", "pulls up");
      pilot.escaping = true;
      pilot.pitchCmd = fmaxf(pilot.pitchCmd, 8);
    }
    if (!warned && !pilot.escaping) pilot.warnedAt = 0;
    if (pilot.escaping) {
      flight.throttle = 1;
      flight.commandBank = 0;
      pitchForSpeed(aircraft.vyKt, dt);
      return;
    }
    // A caution flown by hand: level off, or climb if it is the terrain.
    if (pilot.task == Pilot::Hand && terrainSaid && (pilot.climbsCarried || !alerts.carried) &&
        !director.lateralSet() && !director.verticalSet() && !pilot.engineFailed) {
      bankForHeading(dt);
      pitchForRate(500, dt);
      flight.throttle = 1;
      return;
    }
  }
  switch (pilot.task) {
    case Pilot::Parked:
      flight.throttle = 0;
      flight.commandBank = flight.commandPitch = 0;
      break;
    case Pilot::Takeoff:
      flight.throttle = 1;
      flight.commandBank = 0;
      if (flight.wheels) {
        flight.heading = pilot.rwy.trueCourse;
        flight.commandPitch = shownIas() >= aircraft.rotateKt ? 9 : 0;
        pilot.pitchCmd = 9;
      } else {
        pitchForSpeed(aircraft.vyKt, dt);
        bankForHeading(dt);
        if (truthAgl() < 50) flight.commandBank = 0;
      }
      break;
    case Pilot::Director:
      if (director.on && director.valid) {
        flight.commandBank = director.bankTarget;
        flight.commandPitch = director.pitchTarget;
        pilot.pitchCmd = director.pitchTarget;
        flight.throttle = directorThrottle(dt);
      }
      break;
    case Pilot::Hand: {
      bankForHeading(dt);
      if (pilot.pitchForSpeed) {
        flight.throttle = isfinite(pilot.throttle) ? pilot.throttle : 1;
        pitchForSpeed(pilot.speedKt, dt);
        break;
      }
      float rate = 0;
      if (isfinite(pilot.altitudeFt)) {
        float off = pilot.altitudeFt - shownAlt();
        rate = constrain(off * 4, -pilot.rateFpm, pilot.rateFpm);
      }
      pitchForRate(rate, dt);
      if (isfinite(pilot.throttle))
        flight.throttle = pilot.throttle;
      else
        throttleFor(pilot.speedKt, dt);
      break;
    }
    case Pilot::Land: flyToRunway(dt); break;
    case Pilot::Stunt:
      if (pilot.stunt) pilot.stunt(dt);
      break;
  }
}

// ---- Flying -------------------------------------------------------------------------------------
// The panel's loop as panel.ino runs it, with the pilot at the controls, until `until` says stop or
// `seconds` have gone. Returns false if the aircraft hit the ground.
bool fly(float seconds, const std::function<bool()>& until = nullptr);
bool fly(float seconds, const std::function<bool()>& until) {
  fixtureReadings = false;
  for (uint32_t t = 0; t < uint32_t(seconds * 1000) && !flight.crashed; t += 20) {
    hostMillis += 20;
    uint32_t now = millis();
    if (replaying) replaying(now);
    if (!paused && !replaying) {
      feedSimGround(now, .02f);
      pilotStep(.02f);
      if (pilot.engineFailed) flight.throttle = 0;
      if (onStep) onStep(.02f);
      flight.step(.02f);
    }
    takeReadings(now);
    if (attitudeFault) attitudeFault(now);  // As flySim: a fault put on the attitude sensor's output.
    if (simGpsBiasFt != 0 && simSensors.gps.updated == now) simSensors.gps.altitudeFt += simGpsBiasFt;
    if (simGpsBiasFt != 0) gps.altitudeFt = simSensors.gps.altitudeFt;
    if (t % 60) continue;
    prepareFrame(now);
    framesPrepared++;
    if (snapping) drawPage();
    bool cut;
    const char* phrase = speaker.voice.update(alerts.text, alerts.level, int32_t(speaker.endsAt - now) > 0,
                                              now, cut, alerts.easing, alerts.carried);
    if (phrase && spokenLevel(soundLevel, alerts.level, phrase)) {  // As panel.ino's serviceSound: heard at all.
      if (!alerts.text) monitorFail(std::string("voice ") + phrase, "said \"%s\" with no alert up", phrase);
      speaker.said.push_back(phrase);
      speaker.endsAt = now + 1500;
      note("SAYS", std::string("\"") + phrase + "\"" + (cut ? " (cuts in)" : ""));
    }
    watch();
    // What fades on the display is stepped as it is drawn: drawn once a second, a picture taken later
    // shows it as the pilot would see it (the wind, the cards' glow), not as it was at the flight's start.
    if (t % 1000 == 0) {
      drawPage();
      pagesDrawn++;
      monitorDrawn();
    }
    if (traceEvery > 0 && now_s() >= nextTraceS) {
      nextTraceS = now_s() + traceEvery;
      char line[240];
      LegGuidance g = leg.active ? guideAlong(leg, shown.latitude, shown.longitude) : LegGuidance{};
      snprintf(line, sizeof(line),
               "FD %s %s %s bars %+.0f/%+.1f sel %d ft; leg %s %.1f NM xtk %+.2f; shown %.0f ft %.0f kt hdg "
               "%.0f; path %+.0f ft; ahead c/w/i %.0f/%.0f/%.0f s least %.0f ft %s",
               director.on ? "on" : "off", director.lateralName(), director.verticalName(),
               director.bankTarget, director.pitchTarget, director.selectedAltitude,
               leg.active ? leg.to.ident : "-", g.nm, g.crossTrackNm, shown.altFt, shown.iasKt, shown.heading,
               flown.flyer.active ? shown.altFt - flown.guide.pathAltitudeFt : NAN, lastAhead.cautionS,
               lastAhead.warningS, lastAhead.imminentS, lastAhead.clearanceM / .3048f,
               clearance::phaseName(lastAhead.phase));
      note("TRACE", line);
    }
    if (until && until()) return !flight.crashed;
  }
  if (flight.crashed) note("CRASH", "ground contact");
  return !flight.crashed;
}
// A flight begins: everything as at power-on, the aircraft where it is put.
std::string renamed;  // A flight flown again under a name of its own (tests/flights/Realism.h).
void begin(const char* flightName) {
  name = renamed.empty() ? flightName : renamed;
  events.clear();
  alertsShot.clear();
  seen = Seen{};
  speaker = Speaker{};
  pilot = Pilot{};
  destination = RunwayEnd{};
  traceEvery = nextTraceS = 0;
  if (getenv("TRACE")) traceEvery = float(atof(getenv("TRACE")));  // TRACE=10: a line every 10 s.
  simGpsBiasFt = 0;
  attitudeFault = nullptr;
  flight.flaps = 0;
  director = FlightDirector{};
  // Each flight is its own, whatever flew before it: the same gusts, and nothing learned at the last
  // flight's place (the altimeter check's history), as after the panel's own jump.
  // The panel is as at power-on in the ways a jump does not reach: the terrain phase's lift-off and
  // departure, and the air-ground state, are the last flight's otherwise.
  flight.seed = 0x2545f491;
  simMoved();
  terrain::phasing = terrain::Phasing{};
  airGroundState = AirGround{};
  allowed.clear();
  told.clear();
  clearedAt.clear();
  shownAlert.clear();
  shownLevel = 0;
  badText.clear();
  truth::restart();
  if (!timelineDir.empty()) {
    if (timeline) fclose(timeline);
    // Written as the flight goes, a line for each event the log shows but the traces, so a later run's can
    // be set beside it (tools/flightdiff.py). Under the name it flies as: a flight flown again under
    // another (rl-vibration is cytz-dep-26 in rough air) wrote into the first's file from another process.
    timeline =
        fopen((timelineDir + "/" + name + ".tsv").c_str(), timelinesOpened.insert(name).second ? "w" : "a");
  }
  printf("\n==== %s ====\n", name.c_str());
}
void settle(float seconds) {
  float kept = t0;
  fly(seconds);
  t0 = kept;
}
// Airborne at `feet` over the ground, `knots`, on `trueHeading`, settled.
void startAirborne(const char* flightName, double lat, double lon, float feetAgl, float trueHeading) {
  begin(flightName);
  Mount kept = mount;
  mount = Mount{};
  startSim(lat, lon, 1000, trueHeading);
  if (onStart) onStart();
  flySim(1500);
  flight.altitude = flight.ground + feetAgl * flight.foot;
  flight.placeOver(flight.ground, false);
  flySim(20000);
  mount = kept;
  pilot.task = Pilot::Hand;
  pilot.heading = shownHeading();
  pilot.altitudeFt = shownAlt();
  pilot.throttleCmd = flight.cruiseThrottle;
  pilot.pitchCmd = flight.pitch;
  t0 = millis() * .001f;
}
// On the runway's threshold, lined up, stopped, the engine at idle, the panel settled.
void startOnRunway(const char* flightName, const char* airportIdent, const char* end) {
  begin(flightName);
  RunwayEnd r = runway(airportIdent, end);
  double lat, lon;
  offset(r.latitude, r.longitude, r.trueCourse, 60, 0, lat, lon);
  startSim(lat, lon, 1000, r.trueCourse);
  if (onStart) onStart();
  flySim(1500);
  flight.east = flight.north = 0;  // Back on the threshold's centreline: the first 1.5 s flew on.
  flight.altitude = flight.ground;
  flight.height = 0;
  flight.wheels = true;
  flight.forward = 0;
  flight.vertical = 0;
  flight.pitch = flight.commandPitch = 0;
  flight.throttle = 0;
  flight.ias = 0;
  pilot.rwy = r;
  pilot.task = Pilot::Parked;
  for (int i = 0; i < 1000; i++) {  // 20 s: the sensors settle, as on the ramp.
    hostMillis += 20;
    uint32_t now = millis();
    feedSimGround(now, .02f);
    flight.heading = r.trueCourse;
    if (onStep) onStep(.02f);
    flight.step(.02f);
    takeReadings(now);
    if (i % 3 == 0) prepareFrame(now);
  }
  t0 = millis() * .001f;
  watch();
  note("START",
       std::string("on ") + airportIdent + " " + end + ", " + std::to_string(int(r.elevationFt)) + " ft");
}

// ---- Checks -------------------------------------------------------------------------------------
int flightFailures = 0;
void expect(bool ok, const char* fmt_, ...) {
  if (ok) return;
  char line[300];
  va_list args;
  va_start(args, fmt_);
  vsnprintf(line, sizeof(line), fmt_, args);
  va_end(args);
  printf("FAIL %s: %s\n", name.c_str(), line);
  if (timeline) fprintf(timeline, "%.1f\tFAIL\t%s\t\t\t\t\n", now_s(), line);
  failures++;
  flightFailures++;
}
bool everAlert(const char* text) {
  for (auto& e : events)
    if (e.kind == "ALERT" && e.what.rfind(text, 0) == 0) return true;
  return false;
}
bool everSaid(const char* phrase) {
  return speaker.count(phrase) > 0;
}
float firstAt(const char* kind, const char* what) {
  for (auto& e : events)
    if (e.kind == kind && e.what.rfind(what, 0) == 0) return e.s;
  return NAN;
}
// The alerts that showed, in order, each once.
std::string alertsShown() {
  std::string out;
  for (auto& e : events)
    if (e.kind == "ALERT" && e.what != "-") out += (out.empty() ? "" : ", ") + e.what;
  return out.empty() ? "none" : out;
}

}  // namespace flights
void actionSeen(int action, int arg) {
  flights::actionTaken(action, arg);
}
using namespace flights;

void textSeen(const char* s) {
  if (!badText.empty()) return;
  for (const char* p = s; p[0] && p[1] && p[2]; p++) {
    char a = char(tolower(p[0])), b = char(tolower(p[1])), c = char(tolower(p[2]));
    bool word = (p == s || !isalpha((unsigned char)p[-1])) && !isalpha((unsigned char)p[3]);
    if (word && ((a == 'n' && b == 'a' && c == 'n') || (a == 'i' && b == 'n' && c == 'f'))) {
      badText = s;
      return;
    }
  }
  if (strstr(s, "2147483648") || strstr(s, "2147483647") || strstr(s, "922337203685477")) badText = s;
}

// ---- The flights --------------------------------------------------------------------------------
#include "flights/Departures.h"
#include "flights/Arrivals.h"
#include "flights/Enroute.h"
#include "flights/Abnormal.h"
#include "flights/Faults.h"
#include "flights/Systems.h"
#include "flights/Upsets.h"
#include "flights/Standards.h"
#include "flights/Phases.h"
#include "flights/Tso.h"
#include "flights/Ground.h"
#include "flights/Cytz.h"
#include "flights/VisualApproaches.h"
#include "flights/Climbs.h"
#include "flights/Scenarios.h"
#include "flights/Realism.h"
#include "flights/Replay.h"
#include "flights/Coverage.h"

// Built for coverage, a flight's process writes its counters out before _exit, which skips the writing gcov
// does at exit: libgcov merges each child's counts into the files under a lock. Two builds ask for it:
//  - tools/coverage.sh (-DFLIGHTS_COVERAGE --coverage): each flight counts only its own, from zeroed counters.
//  - tests/run.sh --coverage (-DLINE_COVERAGE): the lines of firmware/panel all the checks ran.
// Otherwise nothing.
#if defined(FLIGHTS_COVERAGE) || defined(LINE_COVERAGE)
extern "C" void __gcov_reset();
extern "C" void __gcov_dump();
inline void coverageChildStart() {
#ifdef FLIGHTS_COVERAGE
  __gcov_reset();
#endif
}
inline void coverageChildEnd() {
  __gcov_dump();
}
#else
inline void coverageChildStart() {}
inline void coverageChildEnd() {}
#endif

int main(int argc, char** argv) {
  if (argc < 2) {
    puts("usage: Flights <terrain store root> [<output folder> [<approach pack root>]] [only=<substring>]");
    return 2;
  }
  // The full store, a folder holding terrain/; or a region of it in one gzipped file as web/refresh/region.py
  // cuts it (web/data), which is all CI has: the flights over it are the ones its box holds.
  std::string store = argv[1];
  bool regionFile = store.size() > 4 && store.compare(store.size() - 4, 4, ".bin") == 0;
  if (regionFile) {
    FILE* in = popen(("gzip -dc '" + store + "'").c_str(), "r");
    std::vector<uint8_t>* blob = new std::vector<uint8_t>;
    uint8_t buffer[1 << 16];
    size_t n;
    while (in && (n = fread(buffer, 1, sizeof(buffer), in))) blob->insert(blob->end(), buffer, buffer + n);
    if (in) pclose(in);
    region::blob = blob->data();
    region::blobSize = blob->size();
    if (blob->empty() || !region::open()) {
      printf("no terrain region in %s\n", argv[1]);
      return 2;
    }
  } else if (!terrainpack::open(argv[1])) {
    printf("no terrain store under %s\n", argv[1]);
    return 2;
  }
  if (argc > 2 && strcmp(argv[2], "-")) folder = argv[2];
  std::string here = __FILE__, packRoot = argc > 3 && strcmp(argv[3], "-")
                                              ? argv[3]
                                              : here.substr(0, here.find_last_of("/\\")) + "/data";
  const char* only = nullptr;
  bool listOnly = false;
  const char* scenarioList = nullptr;
  const char* costsFile = nullptr;
  const char* replayList = nullptr;
  int jobs = 1;
#if defined(__unix__) || defined(__APPLE__)
  jobs = int(sysconf(_SC_NPROCESSORS_ONLN));
#endif
  for (int i = 2; i < argc; i++) {
    if (!strncmp(argv[i], "only=", 5)) only = argv[i] + 5;
    if (!strncmp(argv[i], "jobs=", 5)) jobs = atoi(argv[i] + 5);
    if (!strncmp(argv[i], "timeline=", 9)) timelineDir = argv[i] + 9;
    if (!strcmp(argv[i], "list")) listOnly = true;
    if (!strncmp(argv[i], "scenario=", 9)) scenarioList = argv[i] + 9;
    if (!strncmp(argv[i], "costs=", 6)) costsFile = argv[i] + 6;
    if (!strncmp(argv[i], "replay=", 7)) replayList = argv[i] + 7;
  }
  if (jobs < 1) jobs = 1;
  if (timelineDir.empty() && !folder.empty()) timelineDir = folder + "/timeline";
  folderOut = folder;
#if defined(__unix__) || defined(__APPLE__)
  if (!folder.empty()) mkdir(folder.c_str(), 0755);  // One level, as the pictures and the timelines need.
  mkdir(".build", 0755);  // Where a flight's other files go without an output folder (sys-blackbox's log).
  if (!timelineDir.empty()) mkdir(timelineDir.c_str(), 0755);
#endif
  for (int i = 0; i < guard; i++) memory[i] = memory[guard + W * H + i] = 0xdead;
  frame = memory + guard;
  loadPanelSettings();
  frameRate = 42;
  unsigned runways = terrain::runwayCount, obstacles = terrain::obstacleSet ? terrain::obstacleSet->count : 0;
  if (!regionFile) {
    terrain::base = terrainpack::store.base;
    terrain::runways = static_cast<const terrain::Runway*>(terrainpack::loadRunways(runways));
    terrain::runwayCount = runways;
    if (const void* data = terrainpack::loadObstacles(obstacles))
      terrain::obstacleSet = new terrain::Obstacles{static_cast<const terrain::Obstacle*>(data), obstacles};
    terrain::fetch = readNow;
  }
  if (!approachpack::open(packRoot.c_str()))
    printf("no approach pack under %s: the approaches are not flown\n", packRoot.c_str());
  printf("%u runways, %u obstacles\n", runways, obstacles);
  struct Entry {
    const char* name;
    std::function<void()> run;
  };
  std::vector<Entry> all;
  departureFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  arrivalFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  enrouteFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  faultFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  abnormalFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  systemsFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  upsetFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  standardFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  tsoFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  phaseFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  groundFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  cytzFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  visualFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  climbFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  realismFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  coverageFlights([&](const char* n, void (*f)()) { all.push_back({n, f}); });
  // scenario=<file>,<file>: those, written as text (flights/Scenarios.h), instead of the flights here; or
  // replay=<feed>,<feed>: recorded logs as tools/blackbox.py replay writes them (flights/Replay.h).
  if (scenarioList || replayList) {
    static std::vector<std::string> files, names;
    std::string list = scenarioList ? scenarioList : replayList;
    for (size_t at = 0; at <= list.size();) {
      size_t comma = list.find(',', at);
      std::string file = list.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
      if (!file.empty()) files.push_back(file);
      if (comma == std::string::npos) break;
      at = comma + 1;
    }
    names.reserve(files.size());
    all.clear();
    for (auto& file : files) {
      std::string n = file.substr(file.find_last_of("/\\") + 1);
      names.push_back(n.substr(0, n.find('.')));
      if (replayList)
        all.push_back({names.back().c_str(), [file, flightName = names.back().c_str()] {
                         begin(flightName);
                         replay::run(file);
                       }});
      else
        all.push_back({names.back().c_str(), [file] { scenarios::run(file); }});
    }
  }
  // Two flights of one name would write over each other's pictures and timeline.
  std::set<std::string> names;
  for (auto& e : all)
    if (!names.insert(e.name).second) {
      printf("FAIL two flights are called %s\n", e.name);
      return 1;
    }
  std::vector<Entry> chosen;
  for (auto& e : all) {
    // only=a,b: the flights whose names hold any of them.
    if (only) {
      bool any = false;
      std::string list = only;
      for (size_t at = 0; at <= list.size();) {
        size_t comma = list.find(',', at);
        std::string part = list.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
        any |= !part.empty() && strstr(e.name, part.c_str());
        if (comma == std::string::npos) break;
        at = comma + 1;
      }
      if (!any) continue;
    }
    chosen.push_back(e);
  }
  if (listOnly) {
    for (auto& e : chosen) puts(e.name);
    return 0;
  }
  // A flight's own process runs it, prints a line of what it cost, and says by its exit whether it passed.
  auto runOne = [&](const Entry& e) {
    failures = 0;  // The flights before it are the parent's to count.
    auto wall = std::chrono::steady_clock::now();
    uint32_t simFrom = hostMillis;
    truth::reset();
    e.run();
    climbs::expectNoToggles();  // Every flight: no ground alert comes and goes (Climbs.h).
    truth::report();
    if (timeline) fclose(timeline), timeline = nullptr;
    float wallS = std::chrono::duration<float>(std::chrono::steady_clock::now() - wall).count(),
          simS = (hostMillis - simFrom) * .001f;
    printf("PROFILE %-16s %6.0f s flown in %5.1f s (%4.0fx), %ld frames, %ld drawn\n", e.name, simS, wallS,
           simS / fmaxf(wallS, .001f), framesPrepared, pagesDrawn);
    fflush(stdout);
  };
#if defined(__unix__) || defined(__APPLE__)
  // Each flight in a process of its own, from the panel as set up above: as after a power-on, nothing of the
  // flight before it (the terrain phase, the filters, the wind learned, the alerts' history) is left over, so
  // a flight passes or fails the same alone or in the set. `jobs` of them at once, each one's output held
  // until it is done and printed whole, in the order the flights are listed; one at a time, as it goes.
  struct Child {
    pid_t pid = 0;
    std::string out;
    bool done = false;
    int status = 0;
    std::chrono::steady_clock::time_point started;
    float took = 0;
  };
  std::vector<Child> children(chosen.size());
  // The costliest first, by what each took last time (costs=<file>, kept by tools/flights.sh): the run ends
  // with its longest flight, and a long one started last keeps the rest waiting for it. New ones first of
  // all.
  std::map<std::string, float> cost;
  if (costsFile) {
    std::ifstream f(costsFile);
    std::string n;
    float s;
    while (f >> n >> s) cost[n] = s;
  }
  std::vector<size_t> order(chosen.size());
  for (size_t i = 0; i < order.size(); i++) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
    auto ca = cost.find(chosen[a].name), cb = cost.find(chosen[b].name);
    return (ca == cost.end() ? 1e9f : ca->second) > (cb == cost.end() ? 1e9f : cb->second);
  });
  size_t next = 0, printed = 0;
  int running = 0;
  auto finish = [&](size_t i) {
    Child& c = children[i];
    if (!c.out.empty()) {
      if (FILE* f = fopen(c.out.c_str(), "r")) {
        char buffer[65536];
        size_t n;
        while ((n = fread(buffer, 1, sizeof(buffer), f))) fwrite(buffer, 1, n, stdout);
        fclose(f);
      }
      unlink(c.out.c_str());
    }
    if (!WIFEXITED(c.status) || WEXITSTATUS(c.status)) {
      if (!WIFEXITED(c.status))
        printf("FAIL %s: the flight stopped (signal %d)\n", chosen[i].name, WTERMSIG(c.status));
      failures++;
    }
    fflush(stdout);
  };
  while (printed < chosen.size()) {
    while (running < jobs && next < chosen.size()) {
      size_t i = order[next];
      Child& c = children[i];
      c.started = std::chrono::steady_clock::now();
      int fd = -1;
      if (jobs > 1) {
        char path[] = "/tmp/flight-XXXXXX";
        fd = mkstemp(path);
        if (fd >= 0) c.out = path;
      }
      fflush(stdout);
      c.pid = fork();
      if (c.pid == 0) {
        if (fd >= 0) dup2(fd, 1), dup2(fd, 2);
        coverageChildStart();
        runOne(chosen[i]);
        coverageChildEnd();
        _exit(failures ? 1 : 0);
      }
      if (fd >= 0) close(fd);
      next++;
      running++;
    }
    int status = 0;
    pid_t pid = waitpid(-1, &status, 0);
    if (pid < 0) break;
    for (auto& c : children)
      if (c.pid == pid) {
        c.done = true, c.status = status;
        c.took = std::chrono::duration<float>(std::chrono::steady_clock::now() - c.started).count();
      }
    running--;
    while (printed < chosen.size() && children[printed].done) finish(printed++);
  }
  if (costsFile) {
    for (size_t i = 0; i < chosen.size(); i++)
      if (children[i].done) cost[chosen[i].name] = children[i].took;
    if (FILE* f = fopen(costsFile, "w")) {
      for (auto& k : cost) fprintf(f, "%s %.1f\n", k.first.c_str(), k.second);
      fclose(f);
    }
  }
#else
  for (auto& e : chosen) runOne(e);
#endif
  if (failures) {
    printf("\n%d flights failed\n", failures);
    return 1;
  }
  puts("\nEvery flight flew as it should.");
  return 0;
}
