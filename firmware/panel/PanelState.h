#pragma once
// Everything the screens read. The sketch fills it from the sensors. The desktop renderer
// (tests/RenderScreens.cpp) fills it with sample values.

// The aircraft the panel is in: its profile (AircraftData.h) and the figures the display flies by, the
// profile's with the pilot's own changes from Settings, Aircraft (AircraftProfiles.h).
#include "AircraftData.h"
#include "AttitudeChain.h"
#include "GpsTurn.h"
// The profile's figures as stored before the FLC speeds, before the arrival height and the landing
// distance, and before the speed tape's references: a panel stored them so before there were profiles,
// and they become its first profile's changes (AircraftProfiles.h).
constexpr unsigned aircraftBytesBeforeFlc = 5 * sizeof(float), aircraftBytesBeforeGlide = 7 * sizeof(float),
                   aircraftBytesBeforeSpeeds = 9 * sizeof(float);
AircraftProfile aircraft = flownAircraft->figures;
bool aircraftUnsaved = false;  // Changed in Settings and waiting for the write.
uint32_t aircraftChangedAt = 0;
// The aircraft's call sign or registration, as the pilot typed it: capitals, figures and dashes.
constexpr unsigned callSignLength = 8;
char callSign[callSignLength + 1] = "";
// Typed on the Aircraft group's keyboard, kept when Done is touched.
bool callSignOpen = false;
char callSignDraft[callSignLength + 1] = "";
inline bool callSignCharacter(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
}
inline bool validCallSign(const char* s) {
  for (unsigned i = 0; i < callSignLength && s[i]; i++)
    if (!callSignCharacter(s[i])) return false;
  return true;
}

// Fitted to the profile from the start, and again by each host's loop to the figures as the pilot has
// set them.
FlightModel flight = [] {
  FlightModel f;
  f.airframe(flownAircraft->massKg, flownAircraft->wingAreaM2, flownAircraft->powerKw, flownAircraft->turboToFt);
  f.fit(aircraft.stallKt, aircraft.glideKt, aircraft.glideRatio, aircraft.flapsStallKt);
  f.fitPerformance(*flownAircraft);
  f.reset(650);
  return f;
}();
// The simulator's airframe, wing and drag from the profile, so it flies the aircraft the panel is set for.
inline void fitSimulator() {
  flight.airframe(flownAircraft->massKg, flownAircraft->wingAreaM2, flownAircraft->powerKw, flownAircraft->turboToFt);
  flight.fit(aircraft.stallKt, aircraft.glideKt, aircraft.glideRatio, aircraft.flapsStallKt);
  flight.fitPerformance(*flownAircraft);
}
// What the instruments read: the cabin's sensors, or the simulator's (AirFeed.h takeReadings).
// The attitude in use, whichever source it is from (AttitudeChain.h): the pod's, or the panel's own sensor's
// standing in, both as the panel's sensor would report them. The compass has its own source there.
CabinImu cabin;
AttitudeChain attitudeChain;
CabinPressure pressure;
CabinLight light;
CabinGps gps;
// The panel's own battery, read from the board controller by the sketch (BoardPower.h). The desktop
// renderer and the web page leave it unread.
BoardPower boardPower;
// The cabin's own sensors, read every loop in either mode. `hand` is the panel's attitude sensor
// as the hands hold it: the simulator's tilt steering and the alignment gestures use it.
CabinImu hand;
CabinGps cabinGps;
CabinPressure cabinPressure;
PressureTrend verticalSpeed;
PressureFilter altitudeTape;
LaserHeight laserHeight;
AglTracker aglTracker;
HeightKeeper heightKeeper;
LaserRepeat laserRepeat;
HeadingSolution cabinHeading;
HeadingRibbon headingRibbon;
FieldCheck fieldCheck;  // The magnetometer's field against the world's model (AirInstruments.h).
// The compass's installation calibration (CompassCal.h): kept for good once swung, the heading the gyro and
// the installed field give with it, and the swing being taken (Settings, Calibrate), in PSRAM once begun.
compass::Install compassInstall;
// The pod's compass has its own, found in the same swing. In the air one of the two is in use at a time.
compass::Install podCompassInstall;
compass::HeadingFilter installedHeading;
// The heading from the gyro, the compass and the GPS track together (HeadingFusion.h), and when its compass
// card was last kept: one card for the car, one for the aircraft, as their iron is not the same.
compass::HeadingFusion headingFusion;
uint32_t headingCardStoredAt = 0;
int8_t headingCardDriving = -1;  // The card loaded: 0 the aircraft's, 1 the car's, -1 none yet.
compass::Swing* compassSwing = nullptr;
compass::Swing* podSwing = nullptr;  // The pod's compass, through the same turn.
// The compass card learned for the compass not in use, swapped in with it.
compass::Deviation spareHeadingCard;
bool spareHeadingCardChanged = false, headingCardOfPod = false;
char compassNote[96] = "";  // What the last swing came to, for its cell.
bool confirmCompassClear = false, compassStorageError = false;
AltitudeSource altitudeSource = AltitudeSource::None;
// The cabin sensor is standing in for the static port and has been for long enough to say so on the tape
// (AltitudeFeed::standingIn). The sketch keeps it; the desktop renderer leaves it set.
bool altitudeStandIn = true;
// The two static sensors read further apart than their learned offset (AltitudeHandover::disagree): one
// of them is failing, most likely a blocked port holding its old pressure while the aircraft climbs.
bool altitudeDisagree = false;
StaticVote staticVote;  // Which of the two GPS altitude sides with, once it can tell (AirInstruments.h).
StaticPair staticPair;  // The two static sources through their learned difference, for the setting check.
// An alert told once for an event: owed until it has been on screen for its time, however long a higher
// alert keeps it waiting, as a failure found while PITCH LOW stands must still be heard once that goes.
struct OwedAlert {
  bool owed = false;
  uint32_t shownMs = 0, steppedAt = 0;
  void begin() { owed = true, shownMs = 0; }
  // Once a frame: `shown` is the alert on screen since the last.
  void step(const char* name, const char* shown, uint32_t sayMs, uint32_t now) {
    uint32_t step = steppedAt ? now - steppedAt : 0;
    steppedAt = now ? now : 1;
    if (owed && shown && !strcmp(shown, name)) shownMs += step;
    if (shownMs >= sayMs) owed = false;
  }
};
// Believed once it has held 5 s, as a gust can part the two for a moment. Then ALT DISAGREE is said once,
// in flight (a caution for 8 s on screen), and the foot of the altitude tape says it until the two have
// agreed again for 3 s. The disagreement alone does not switch the tape to the cabin sensor: which of the two
// is wrong is not known. Once GPS altitude's change shows the pod's port stuck, it is left out (StaticVote,
// AirInstruments.h; updateAltitude, AirFeed.h).
// The tape says ALT DISAGREE 2 s into a disagreement; the caution is told 5 s into it. With one hold of 5 s for
// both, a pod port blocked in a 1,900 fpm descent showed an altitude 137 ft high, unflagged, before the tape
// said anything (abn-static-desc, the truth monitors). A flag on the instrument costs nothing to show early.
struct StaticNotice {
  static constexpr uint32_t labelMs = 2000, holdMs = 5000, clearMs = 3000, sayMs = 8000;
  uint32_t since = 0, agreedSince = 0;
  bool showing = false;  // The tape's label.
  bool raised = false;   // The caution, told once.
  OwedAlert told;
};
StaticNotice staticNotice;
// The attitude sensor or the pod gone quiet in flight. Each was shown and never said: the outside view
// went to its ATTITUDE flag, or the speed tape and the height box to POD LOST, with nothing heard, and a
// pilot looking out or at a page met it late. Told once, as GPS LOST is: a caution for 8 s on screen, owed
// however long a higher alert keeps it waiting. 1.5 s gone first, so a dropped report or two is not a
// failure; at power-on the attitude is aligning and the pod linking, not failed, and on the ground
// neither is said.
// The pod answering with no airspeed (AIRSPEED FAIL), and its cell low (POD BATTERY), are told the same way.
// An airspeed lost with the pod alive was INOP on the tape and nothing more: the stall alerts have no
// airspeed then, and in Flights flt-ms5525-zero the aircraft flew 40 s at its stall speed with nothing said.
// A cell running down was not told at all: the laser went out, then POD LOST (flt-pod-cell).
struct SensorNotice {
  static constexpr uint32_t sayMs = 8000, holdMs = 1500;
  // The airspeed's and the battery's are said again only after 5 s of the thing being well: an airspeed
  // that is live, a cell read and not low. Neither a link lost in between nor a reading missed is that. Told
  // again whenever the condition was not so for a frame, AIRSPEED FAIL was said three times through two
  // holes in the link, and POD BATTERY again after the monitor missed a reading.
  static constexpr uint32_t wellMs = 5000;
  uint32_t airspeedWell = 0, batteryWell = 0;
  uint32_t attitudeSince = 0, podSince = 0, airspeedSince = 0, batterySince = 0;
  bool attitudeGone = false, podGone = false, airspeedGone = false, batteryLow = false;
  OwedAlert attitudeTold, podTold, airspeedTold, batteryTold;
};
SensorNotice sensorNotice;
// The attitude against one worked out from GPS velocity alone (GpsAttitude.h). A gross disagreement
// held 5 s is said once in flight, ATT DISAGREE (a caution for 8 s), and the chip on the outside view
// says it until the two have agreed again for 3 s or the aircraft is on the ground.
GpsAttitude gpsAttitude;
// The turn GPS still knows, drawn when there is no attitude from the pod or the panel (GpsTurn.h).
GpsTurn gpsTurn;
float localFieldBearing = NAN, liveIas = NAN;
// The pod's SHT41 (AirFeed.h): what it reads and the relative humidity, NAN when the pod has none. The
// outside air's temperature, from the SHT41 or a stand-in for it (AirTempFeed, Ahrs.h), NAN with none.
float probeAirC = NAN, outsideAirC = NAN, outsideHumidity = NAN;
AirTempFeed airTemp;
// What stands in for the pod's SHT41, said in amber at the foot of the airspeed tape as CABIN STATIC is at
// the altitude tape's: OAT POD BOX, OAT CABIN or OAT ISA. Null while the SHT41 reads, or for a pod that never
// had one (it never reported AirTemp), whose true airspeed has always come from a stand-in.
const char* airTempStandIn = nullptr;
const char *iasState = "LINKING", *aglState = "LINKING";
// What the pod says of its own board in its latest reply (PodLink::Board): only while it answers.
PodLink::Board podBoard{};
bool podBoardFresh = false;
uint32_t iasDropouts = 0;

bool live = true, paused = false, csv = false;
// How many pixels early the picture is sent to the glass (panel.ino, drawFrame): the glass shows the
// stream that many pixels late. Set in Settings, Flight; kept in the panel's settings.
constexpr int pictureLeadMax = 24, pictureLeadDefault = 10;
int pictureLead = pictureLeadDefault;
enum Page { Instrument, Settings, Direct, Altimeter, MapPage, Emergency, Approaches, SimulatorPage };
Page page = Instrument, baroReturn = Instrument, emergencyReturn = Instrument;
// The menu over the flight display and the map (MenuScreen.h).
struct Menu {
  bool open = false;
  uint32_t openedAt = 0;
  uint32_t usedAt = 0;  // The last touch that left it open: it shuts menuMs after this, not after it opened.
};
Menu menu;
enum Tab { FlightTab, AircraftTab, SystemsTab, CalibrateTab, PodTab, BlackboxTab, NavDataTab, StorageTab, PhoneTab };
constexpr int tabCount = PhoneTab + 1;
Tab tab = FlightTab;
// Raise and Lower are the nose's (Identify nose). Levelling is Set wings level at work: one tap starts it,
// and it saves by itself once the unit has been still for a second (observeGesture, PanelSettings.h).
enum Gesture { Idle, Raise, Lower, Levelling };
Gesture gesture = Idle;
uint32_t levelStartedAt = 0, levelSteadySince = 0;
Mount mount;
// The pod's gyro against the aircraft: how its box sits, from the same Set wings level as the panel's. Until it
// has been set the pod's attitude is not used. Its pitot points ahead, so its nose is the aircraft's.
Mount podMount;
Preferences prefs;
bool prefsReady = false;
int frontCandidate = 0;
float startElevation[2]{};
const char* alignmentNote = "";
PanelAlerts alerts;
AirGround airGroundState;
// Flying speed for the aircraft in the profile (AirGround, PanelAlerts.h): 10 % under its stall speed with
// landing flap. The airborne state and the terrain look-ahead both go by it.
inline float flyingSpeedKt() {
  return AirGround::flyingSpeedKt(aircraft.flapsStallKt);
}
// The take-off's time and the pilot's timer, for the clock on the flight display (FlightTimes.h).
TakeoffWatch takeoffWatch;
StopWatch stopWatch;
// Whether the terrain alerts can work, and GPS altitude against the altimeter (noticeTerrain in PanelActions.h).
TerrainNotice terrainNotice;
GpsAltitudeCheck gpsAltitudeCheck;
// The look-ahead's last answer, kept for the screens: its phase and clearance, for the alert's line and
// the Systems page. `looking` while it answers (TerrainNotice's Working).
struct TerrainLook {
  bool looking = false;
  uint8_t phase = 0;  // clearance::Phase.
  float cautionFt = NAN, thresholdNm = NAN, cautionS = NAN;
};
TerrainLook terrainLook;
// The pilot's inhibit of the alerts that look at the terrain store (TSO-C151c Appendix 1 §9.1): the path
// ahead (TERRAIN, OBSTACLE and their PULL UP) and the premature descent (TOO LOW), for a landing
// where the store has no runway, or a store or GPS seen to be wrong. SINK RATE, its PULL UP, DON'T SINK and
// the "500" go on. Set in Settings, Systems, Terrain, after a second tap; while it lasts TERRAIN INHIBIT is
// on the flight display, and a tap there ends it. It is not kept across a power-off.
bool terrainInhibit = false;
// Driving: the panel and its pod tried out in a car, on the road the whole time (Settings, Aircraft). The
// panel is never airborne (AirGround, PanelActions.h), so there is no take-off, no flight in the logbook
// and none of the alerts that wait for flight (AIRSPEED LOW, STALL, DON'T SINK, the notices told only in
// the air). And no terrain alerting at all: the look-ahead, the laser standing in for it, SINK RATE and its
// PULL UP, TOO LOW and the height call would each be judging ground the car is on. The attitude, speed and
// system alerts go on. A DRIVING chip stays at the top right of the outside view while it lasts; a tap there
// ends it. Kept across a power-off, as a day's driving is many, and a reset on the road must not bring
// PULL UP back. Not for an aircraft: the chip is there so it is never left on in one unseen.
bool drivingMode = false;
// The terrain alerting's test of itself (PanelAlerts.h), at power-on and when the pilot asks.
TerrainSelfTest terrainSelfTest;
// Which set of phrases the path ahead is said in (TSO-C151c Table 4-1 asks for both, selectable): "Caution,
// terrain" and "Terrain, terrain. Pull up, pull up.", or "Terrain ahead" and "Terrain ahead, pull up." Kept.
// The height the call on the way down is made at, feet over the runway: 500, 400 or 300, or 0 for none
// (TSO-C151c Appendix 3 §3.3c asks that the pilot can select both). Kept.
constexpr int heightCalls[] = {0, 300, 400, 500};
int heightCallFt = 500;
// The pilot's word, from a tap under a ground alert below 1,000 ft, that the aircraft is landing here, off
// any runway: an engine failure after take-off, too low for the Emergency page. The ground alerts (TERRAIN,
// OBSTACLE, PULL UP, SINK RATE, DON'T SINK) then keep quiet, as on a declared glide's last mile, and the
// speed and attitude alerts go on. It ends on the ground, with a tap on its chip, above 1,500 ft over the
// ground, or after 5 s climbing at 300 fpm: the engine back, or a go-around.
struct LandingHere {
  bool on = false;
  uint32_t climbingSince = 0;
};
LandingHere landingHere;
uint8_t gt = 0;  // GT911 touch controller address, 0 when not found.
unsigned frames = 0, touches = 0, brightness = 85;
uint32_t drawMicros = 0;  // Time spent drawing the last frame.
bool autoBrightness = false, showTelemetry = false;
bool showAirspaceView = true;  // Airspace stands in the outside view (terrain::addAirspace).
unsigned soundLevel = 2;  // Index into soundLevelNames (PanelAudio.h). 0 is off.

constexpr int standardBaro = 2992, minBaro = 2500, maxBaro = 3500;
int baroSetting = standardBaro, draftBaro = standardBaro;
float baroOffsetFt = 0;
bool baroSaveError = false;
inline float altitudeOffset(int hundredths) {
  // Kollsman scale displacement from the standard pressure-altitude datum.
  return 145442.2f * (powf(float(hundredths) / standardBaro, .190263f) - 1);
}

// Navigation: the flight plan, the leg being flown and the north that courses are shown in.
FlightPlan plan{};
ActiveLeg leg;
NorthReference north;
constexpr unsigned recentCapacity = 15;  // Three pages of Recent. Five before 2026-12-22: a shorter list stored is kept.
Waypoint recents[recentCapacity]{};
unsigned recentCount = 0;

// The last position the GPS gave, kept across power-off. It answers "where are we" before
// the receiver has a fix and after it loses one. Never used to steer by.
struct RememberedFix {
  double latitude, longitude;
  uint16_t year;
  uint8_t month, day, hour, minute;
  bool dated;  // The receiver knew the date and time.
  bool known;
};
RememberedFix lastFix{};
uint32_t lastFixAt = 0;  // millis() when it was taken in this session, 0 when it is from storage.
// The position everything measures from: the fix, the remembered one, or dead reckoning
// (Position.h). Updated once a frame by observe().
PositionKeeper positionKeeper;

FlightDirector director;  // The targets: heading or leg, altitude, speed. Each set or not.
GuidanceCue guidance;     // How the pilot is doing against it, settled once a frame.
HeldCue targetsHeld;      // Flying what was set: the readings green, and all three at once (GuidanceCue.h).
TimeToGo altitudeToGo, headingToGo;  // The time to the selected altitude and heading, beside their rates.
// The sheet a tap on a target's head, reading or scale opens, to set that target: the heading's over the
// lower outside view, the altitude's and the speed's beside their columns. It closes after five seconds
// untouched, or at a touch anywhere else.
enum DirectorEditor : uint8_t { NoEditor, HeadingEditor, AltitudeEditor, SpeedEditor };
struct EditorState {
  DirectorEditor open = NoEditor;
  DirectorEditor shown = NoEditor;  // What the sheet shows while it slides away.
  float slide = 0;                  // 0..1, how far the sheet is out.
  uint32_t touchedAt = 0;
  DirectorEditor flash = NoEditor;  // The head whose target was just set, glowing for a moment.
  uint32_t flashAt = 0;
};
EditorState editor;

// Start-up. The flight display is up from the first frame and each instrument joins it when
// its own source is valid. `booting` only decides what the bar at the bottom reports.
uint32_t bootStartedAt = 0, bootReadyAt = 0, firstPoseAt = 0;
bool booting = false;

// What the flight display says about load and turn, settled once a frame with a little
// hysteresis so a figure that sits on a limit does not flicker.
enum LoadRange : uint8_t { LoadNormal, LoadCaution, LoadCritical };
LoadRange loadRange = LoadNormal;
// The rate of turn on the heading strip. A wing that rocks a few degrees in rough air is not a
// turn, and a cue that flickers with it teaches the pilot to ignore the strip. So the rate is
// filtered over about a second; the trend bar comes only once a turn has held for a second and
// fades in and out, and the figure only once it has held for one and a half; each goes only
// after the turn has been over for a while. The figure moves in half-degree steps.
// The turn also has a zone. Standard rate (2.5 to 3.5 degrees a second) is the one to fly and
// is rewarded in green, its gate lit; under it or past it the rate is only a rate, in ink, never coloured
// as a limit: a 30 degree bank at 60 kt is already 10.5 degrees a second, and the load has its own pill.
// Each edge has a margin, so a rate on it does not flicker. (The phone link's TurnZone keeps Steep and
// Critical, 3 and 4, from before; the panel no longer sends them.)
struct TurnCue {
  enum Zone : uint8_t { Below, Standard, Brisk };
  float rate = 0;       // Filtered, degrees a second, positive to the right.
  float figure = 0;     // What is written: a multiple of 0.5, changed only when the rate leaves it.
  float presence = 0;   // 0..1, the trend bar's strength.
  bool bar = false, written = false;
  uint32_t barChange = 0, writtenChange = 0;  // When each first wanted to change, 0 when not.
  Zone zone = Below;
  float standardLit = 0;    // 0..1: the standard-rate gate on the side of the turn.
  uint32_t standardAt = 0;  // When the turn last reached standard rate: the gate blooms, then settles.

  static Zone classify(float size, Zone was) {
    if (was == Standard ? size >= 2.4f && size <= 3.6f : size >= 2.6f && size <= 3.4f) return Standard;
    return size > 3.5f ? Brisk : Below;
  }
  void enter(Zone z, uint32_t now) {
    if (z == zone) return;
    zone = z;
    if (z == Standard) standardAt = now ? now : 1;
  }

  // One condition with hysteresis and a dwell: `on` flips once its wish has held `onMs` (or
  // `offMs` to go off).
  static void dwell(bool& on, uint32_t& since, bool wish, uint32_t now, uint32_t onMs, uint32_t offMs) {
    if (wish == on) {
      since = 0;
      return;
    }
    if (!since) since = now ? now : 1;
    if (now - since >= (wish ? onMs : offMs)) {
      on = wish;
      since = 0;
    }
  }
  void step(bool valid, float raw, float dt, uint32_t now) {
    if (!valid) {
      *this = TurnCue{};
      return;
    }
    rate += (raw - rate) * fminf(1, dt / .8f);
    float size = fabsf(rate);
    enter(classify(size, zone), now);
    standardLit = fmaxf(0, fminf(1, standardLit + (zone == Standard ? dt : -dt) / .3f));
    dwell(bar, barChange, size >= (bar ? .5f : 1.f), now, 1000, 1500);
    bool was = written;
    dwell(written, writtenChange, size >= (written ? 1.f : 1.5f), now, 1500, 1500);
    if (written && (!was || fabsf(size - figure) > .28f)) figure = roundf(size * 2) / 2;
    presence = fmaxf(0, fminf(1, presence + (bar ? dt : -dt) / .4f));
  }
  // As if the present rate had held all along: no fade and no wait.
  void settle(bool valid, float raw) {
    *this = TurnCue{};
    if (!valid) return;
    rate = raw;
    zone = classify(fabsf(raw), Below);
    standardLit = zone == Standard;
    bar = fabsf(raw) >= 1;
    presence = bar;
    written = fabsf(raw) >= 1.5f;
    figure = roundf(fabsf(raw) * 2) / 2;
  }
};
TurnCue turnCue;
float frameRate = 0;  // Frames a second over the last three seconds, 0 until measured.
bool frameRateShown = true;  // On the data line. Not in a browser, whose frame rate is its own, not the panel's.
// When each source first delivered, in ms since power-on, for the USB 'b' report.
enum Milestone : uint8_t { FirstFrame, FirstPose, FirstPressure, PodLinked, FirstAirspeed, FirstLaser, FirstStatic, GpsTalking, GpsFix, MilestoneCount };
uint32_t milestones[MilestoneCount]{};

// One frame may be drawn in several passes, so everything a pass reads is settled first
// (prepareFrame in PanelActions.h) and stays put until the frame is finished.
// Where a frame's time goes, part by part, summed between the panel's reports (PANEL PARTS and
// PANEL MAPX). A timer costs two reads of the clock; they stay in, so the next slow frame can be
// explained from the log.
struct PerfParts {
  uint32_t part[40] = {};
};
PerfParts perfParts;
// Where the main loop was, kept through a crash or a watchdog reset (not a power-off) and reported at the
// next start (BlackboxCard.h): the part of the frame being prepared or drawn (a PerfTimer's number), or the
// step of the loop (LoopStep). An interrupt watchdog on 11 December left the second core's state out of
// its dump, and the loop runs there: this says what it was doing.
enum LoopStep : int16_t {
  StepReadGps = 200, StepTouch, StepPhone, StepSimulator, StepReadings, StepGesture, StepPrepare, StepRecord,
  StepCapture, StepDraw, StepPresent, StepUsb, StepRest,
  // The rest's own calls, each one named: on 11 December 2026 three more interrupt watchdogs all read "step
  // 212", the rest, which is nine calls to three devices.
  StepBacklight = 220, StepSound, StepBattery, StepBootLine, StepUsbDisk, StepCardTick, StepUnderrunLine,
  StepStatusLine, StepDelay,
};
// And when: the loop's last step by the clock, and the last time the other core ran (a 50 ms timer there,
// panel.ino), so a watchdog's report says which core stood still and for how long: the watchdog's own dump
// names only the core it fired on, idle both times it was read. With them the last action done (a key, a
// touch or the phone's) and its time: every one of the four resets of 11 December came within 2 s of one.
struct LoopWhere {
  uint32_t magic, frame;
  int16_t part, step;
  uint32_t loopMs, otherCoreMs, actionMs;
  uint8_t action, actionArg;
  // Each core's last tick interrupt and last turn of its idle task. They tell a core whose tick stopped (it
  // idles on, and the loop never wakes from its delay) from one held in an interrupt or with interrupts off
  // (neither moves), which the three watchdogs of 11 December, all in the loop's rest, could have been.
  uint32_t tickMs[2], idleMs[2];
};
constexpr uint32_t loopWhereMagic = 0x33524857;  // "WHR3"
#if defined(ARDUINO_ARCH_ESP32)
RTC_NOINIT_ATTR
#endif
LoopWhere loopWhere;
inline void loopAt(LoopStep step) {
  loopWhere.step = step;
  loopWhere.part = -1;
  loopWhere.loopMs = millis();
}
struct PerfTimer {
  int i;
  uint32_t t;
  int16_t was;
  PerfTimer(int part) : i(part), t(micros()), was(loopWhere.part) { loopWhere.part = int16_t(part); }
  ~PerfTimer() {
    perfParts.part[i] += micros() - t;
    loopWhere.part = was;
  }
};
uint32_t frameNow = 0;  // millis() when the frame was prepared.
// The figure each alert's line last showed (steadyFigure, PanelUi.h; alertDetail, FlightScreen.h; the
// approach's call, ApproachScreen.h). Every figure that is measured is steady: only SINK RATE's, DON'T SINK's
// and GLIDEPATH's were, and BANK ANGLE's line read 50 and 51 degrees by turns at 50.5.
struct DetailFigures {
  float sinkFpm = NAN, sinkHeightFt = NAN, lostFt = NAN, belowPathFt = NAN;
  float clearanceFt = NAN, belowStepFt = NAN, offAltitudeFt = NAN, loadG = NAN, noseDeg = NAN, bankDeg = NAN,
        speedKt = NAN, gpsSpeedKt = NAN, gpsBankDeg = NAN, altimeterOffFt = NAN, aboveMinimumsFt = NAN,
        escapeLevelFt = NAN;
} detailFigures;
// millis() at the top of this pass of the main loop, and what every action stamps. Never a later
// reading of the clock: the frame prepared in the same pass judges those stamps against the
// pass's own time, and a menu stamped one millisecond after it read as 49 days old and shut in
// the frame it opened. 0 where there is no loop (the desktop checks): the clock itself.
uint32_t passNow = 0;
inline uint32_t stampNow() {
  return passNow ? passNow : millis();
}
PodStatus framePod{};   // The pod link as it was then.

bool backlight();  // Sends `brightness` to the panel. Defined by the sketch.
