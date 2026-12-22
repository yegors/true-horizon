#pragma once
// Colours, controls and icons shared by every screen.
#include <stdarg.h>

#include "PhoneWire.h"

using namespace glass;

// One meaning per colour: magenta is navigation, gold is this aircraft, green/amber/red are status.
constexpr uint16_t ink = rgb(0xF2F6FA), dim = rgb(0x93A5B8), faint = rgb(0x5B6B7C), navInk = rgb(0xFF5CD2),
                   gold = rgb(0xFFC53D), good = rgb(0x4ADE9B), amber = rgb(0xFFB224), danger = rgb(0xFF5A5A),
                   ice = rgb(0x9BE3FF), night = rgb(0x04070C), glassTint = rgb(0x0A121D), white = 0xffff,
                   cardFill = rgb(0x0B1119), rail = rgb(0x070B12), keyFill = rgb(0x141B25);
// Airspace has its own: its outlines on the map, its walls in the outside view, what is told of it.
constexpr uint16_t airInk = rgb(0x93A7FF);
// A colour for words, with the name the phone is told for it (PhoneWire.h: Tone). It draws as its
// colour. Words the phone is to show too are given one of these where they are composed, so the
// panel's picture and the phone's are told apart by nothing.
struct Tint {
  uint16_t colour = 0;
  uint8_t tone = phonewire::Tone::Ink;
  constexpr operator uint16_t() const { return colour; }
};
namespace tint {
constexpr Tint Ink{ink, phonewire::Tone::Ink}, Dim{dim, phonewire::Tone::Dim}, Faint{faint, phonewire::Tone::Faint},
    Ice{ice, phonewire::Tone::Ice}, Magenta{navInk, phonewire::Tone::Magenta}, Green{good, phonewire::Tone::Green},
    Amber{amber, phonewire::Tone::Amber}, Red{danger, phonewire::Tone::Red}, Gold{gold, phonewire::Tone::Gold};
}
#define DEG "\xC2\xB0"
#define DOT "\xC2\xB7"
#define MINUS "\xE2\x88\x92"
#define DASH "\xE2\x80\x93"
#define PLUSMINUS "\xC2\xB1"

// Short-lived formatted text. Sixteen buffers rotate, so one draw call can use several, and the
// words of a whole card or of the navigation bar can be composed before any of them is drawn.
inline const char* fmt(const char* format, ...) {
  static char buffers[16][56];
  static unsigned next = 0;
  char* out = buffers[next++ % 16];
  va_list args;
  va_start(args, format);
  vsnprintf(out, sizeof(buffers[0]), format, args);
  va_end(args);
  return out;
}
// A figure for an alert's explanation line, rounded to `step` and steady: it moves only once the value is more
// than three quarters of a step from the one shown, so the sensors' noise never flickers it between two figures.
// `kept` is the figure last shown, NAN before the first.
inline float steadyValue(float& kept, float value, float step) {
  if (!isfinite(kept) || fabsf(value - kept) > .75f * step) kept = roundf(value / step) * step;
  return kept;
}
inline long steadyFigure(float& kept, float value, float step) {
  return lroundf(steadyValue(kept, value, step));
}
// With a minus sign, not a hyphen, below nothing.
inline const char* thousands(long value) {
  long whole = labs(value);
  const char* sign = value < 0 ? MINUS : "";
  return whole < 1000 ? fmt("%s%ld", sign, whole) : fmt("%s%ld,%03ld", sign, whole / 1000, whole % 1000);
}
inline const char* heading3(float degrees) {
  return fmt("%03d", ((int)lroundf(degrees) % 360 + 360) % 360);
}

// Touch targets are registered from the same rectangles used to paint each control.
enum Action : uint8_t {
  NoAction,
  OpenSettings,
  OpenSystems,
  OpenGpsDetail,  // Settings, Systems, with the GPS row chosen: the GPS chip.
  OpenDirect,
  OpenPlan,
  OpenBaro,
  BaroStep,  // arg: index into baroSteps
  BaroStandard,
  BaroUseGps,  // The setting GPS altitude suggests (GpsAltitudeCheck, PanelAlerts.h).
  BaroCancel,
  BaroSet,
  DirectorSheet,    // arg: DirectorEditor. Opens or closes that target's sheet.
  DirectorStep,     // arg: 0 down, 1 up. Repeats, faster.
  DirectorPick,     // arg: index of the pick on the open sheet
  DirectorRateSet,  // arg: 0 FLC, then the rates in directorRates
  DirectorRibbon,   // Drag the sheet's ribbon.
  DirectorClear,    // The open sheet's target unset.
  StripTouch,       // Drag the heading strip: the heading bug. A tap opens the heading sheet.
  TapeTouch,        // Drag the altitude tape: the altitude bug. A tap opens the altitude sheet.
  SpeedTouch,       // Drag the speed tape: the speed bug. A tap opens the speed sheet.
  GoToWaypoint,     // The heading that flies to the waypoint, wind included.
  CloseSettings,
  SelectTab,  // arg: Tab
  BaroNudge,  // arg: 0 down, 1 up
  BaroQuickStandard,
  Dimmer,
  Brighter,
  ToggleAutoBrightness,
  PictureNudge,  // arg: 0 the picture a pixel to the left, 1 to the right (pictureLead).
  ToggleTelemetry,
  SetSound,  // arg: the level, 0 (Off) to 3 (High)
  AircraftField,   // arg: which figure
  AircraftAdjust,  // arg: 0 down, 1 up
  AircraftReset,
  SelectSystem,  // arg: row
  SelectCalibration,  // arg: row
  OpenSystemRow,      // arg: the Systems row: Settings, Systems, with it chosen (the Sensor pod page's sensors).
  ToggleCsv,
  ToggleWaasIntegrity,
  LevelMount,
  DetectFront,
  ClearMount,
  SaveCompass,
  ZeroPitot,
  PairPod,  // arg: nearby index
  ForgetPod,
  UseLive,
  UseSim,
  PauseSim,
  ToggleFault,  // arg: which (simFaultNames)
  ClearFaults,  // The simulated faults as the simulator starts: none failed.
  SimStart,     // arg: 0 low, 1 high. Starts the simulator there if it is not flying, and shows the flight display.
  OpenSimulator,   // The simulator's own page (SimulatorScreen.h), from the Menu.
  CloseSimulator,
  LowReset,
  HighReset,
  LevelSim,
  SimThrottle,  // arg: 0 idle, 1 cruise, 2 full
  CloseDirect,
  DirectTab,  // arg: DirectList
  DirectRow,  // arg: row on the page
  DirectPage,  // arg: 0 previous, 1 next
  DirectField,  // arg: 0 latitude, 1 longitude
  DirectKey,  // arg: key index
  DirectBackspace,
  DirectClear,
  SearchKey,  // arg: the character
  SearchBackspace,
  SearchClear,
  DirectActivate,
  AddToPlan,
  PlanMove,  // arg: 0 earlier, 1 later
  PlanRemove,
  PlanClear,
  PlanFly,
  EndRoute,
  JumpTo,    // Simulator: over the chosen waypoint.
  SimSteer,  // arg: 0 finger, 1 tilt
  SelectSession,  // arg: row of the blackbox list
  MarkLog,
  DeleteLogs,
  OpenMap,      // The map key or the middle of the nav bar: the moving map, or back from it.
  OpenAirspace, // The airspace strip on the flight display: the map, with the sheet of the airspace told of.
  CloseMap,
  MapUpSet,     // arg: MapUp
  MapRange,     // arg: 0 closer, 1 farther
  MapRecentre,
  MapTouch,     // Tap a place, or drag the map.
  ProfileTouch, // Tap or drag the profile: the altitude bug.
  MapPick,      // The profile's suggestion: an altitude or a climb rate.
  MapFlyDirect,
  MapCloseSheet,
  MapProfile,   // The profile, open or shut.
  OpenMenu,       // The menu key: Settings, Approach and Emergency.
  CloseMenu,      // A touch anywhere off the menu's three keys.
  OpenEmergency,  // Engine out: best glide, the fields in reach and the calls. Declares nothing.
  CloseEmergency,
  GlideTo,      // Declare the glide. arg: a field of the Emergency page, 0 the best. From anywhere else, glideTo(waypoint).
  GlideEnd,     // Back to what was being flown before.
  OpenApproach,      // The menu's Approach key: the nearest approaches, or the one being flown.
  CloseApproach,
  ApproachTab,       // arg: ApproachView
  ApproachRow,       // arg: row on the list
  ApproachAirport,   // The nearest airport chosen: all its approaches.
  ApproachFlyBest,   // Fly the chosen airport's best approach.
  ApproachFly,       // Fly the approach whose brief is open.
  ApproachJoin,      // Where to join it: the next choice.
  ApproachListPage,  // arg: 0 previous, 1 next
  ApproachGoAround,
  ApproachStop,
  OpenUsbDisk,   // The card to a computer, parked only (UsbDiskScreen.h).
  UsbDiskCancel, // Back, before the computer has looked.
  ApproachBriefBest,  // The chosen nearest airport's best approach, in detail.
  ApproachDetailTab,  // arg: DetailTab
  ApproachBack,       // From an approach in detail to its airport's list.
  ApproachLegsPage,   // arg: 0 previous, 1 next
  ApproachKey,        // arg: the character typed into the approach search
  ApproachBackspace,
  ApproachClear,
  StartNear,          // Simulator: somewhere within 5 NM of the chosen airport, headed for it.
  ForgetPhone,        // The Phone page: a new password and secret, after a second tap.
  ShowFlight,         // A page's alert strip: back to the flight display.
  LandHere,           // Under a ground alert, low: the landing is here; the ground alerts keep quiet.
  NotLandingHere,     // The LANDING HERE chip: the ground alerts again.
  TerrainTest,        // Settings, Systems, Terrain: the terrain alerting's test of itself, on the ground.
  TerrainInhibit,     // The same page: inhibit the terrain store's alerts, after a second tap; again, to end it.
  EndTerrainInhibit,  // The TERRAIN INHIBIT chip: the alerts again.
  ToggleDriving,         // Settings, Flight: driving, a car on the road, never airborne and no terrain alerts.
  EndDriving,            // The DRIVING chip: an aircraft again.
  CompassSwing,          // Settings, Calibrate: begin the compass's installation swing, or cancel it.
  CompassFit,            // The same: fit the swing as it stands (330 degrees or more of it).
  CompassClear,          // The same: forget the installation calibration (the second touch).
  DirectNearest,         // arg: which of the bar's nearest aerodromes. Direct-to opens with it chosen.
  OpenCallSign,          // Settings, Aircraft: type the call sign.
  CallSignKey,           // arg: the character typed.
  CallSignBackspace,
  CallSignClear,
  CallSignDone,          // Keep what was typed.
  CallSignCancel,        // Leave it as it was.
  SelectAircraft,        // arg: which of the Aircraft page's profiles (profiles::entries) is flown.
  AircraftSection,       // arg: the Aircraft page's section, 0 speeds, 1 performance, 2 airframe.
  AircraftStrip,         // The Aircraft page's strip of profiles, on to the next that fit.
  SetHeightCall,         // arg: Settings, Flight: the height call, heightCalls' index (0 none).
  TapNotice,             // A tap on an advisory's banner or the airspace strip. arg: the action one tap does
                         // there, done when no second follows within doubleTapMs; a second puts it away.
  PutAway,               // Two taps there: the advisory shown, or (arg OpenAirspace) the airspace told of, away.
  OpenAlertLog,          // The alert list's key, or a fault's row: the log of what was told, over the view.
  AlertLogPage,          // arg: 0 the newer page of the log, 1 the older.
  CloseAlertLog,
  TimerTap,              // The clock's timer: start, stop; two quick taps set it back to nothing.
  DirectShow,            // Direct-to's kinds of place. arg: a WaypointKind to show or hide, or 4 for all of them.
  DirectView,            // Direct-to's list or map. arg: 0 the list, 1 the map.
  DirectMapPick,         // A place on direct-to's map. arg: its row in the open list.
  DirectMapZoom,         // arg: 0 out, 1 in.
  DirectMapFit,          // The map back to what the list holds.
  DirectMapTouch,        // Drag direct-to's map.
  PlanReverse,           // The plan, last waypoint first.
  PlanInsert,            // The next waypoint chosen goes in before the selected one.
  FaultGroup,            // arg: the sensor whose faults the Simulator page shows (SimFaultGroup).
};
struct Target {
  int16_t x, y, w, h;
  uint8_t action, arg;
  bool repeat;  // Fires again while held.
};
constexpr unsigned targetCapacity = 80;
Target targets[targetCapacity];
unsigned targetCount = 0;
inline void target(int x, int y, int w, int h, Action action, int arg = 0, bool repeat = false) {
  if (targetCount < targetCapacity)
    targets[targetCount++] = {int16_t(x), int16_t(y), int16_t(w), int16_t(h), uint8_t(action), uint8_t(arg), repeat};
}
void act(Action action, int arg);  // PanelActions.h
void glideTo(const Waypoint& w);    // GlideScreen.h: declare an engine-out glide to a field.

// Dark glass over whatever is behind it: the attitude display stays visible through the instruments.
inline void glassPanel(int x, int y, int w, int h, int r = 12, unsigned strength = 22) {
  rounded(x, y, w, h, r, glassTint, strength);
  rounded(x, y, w, h, r, white, 3, 1);
  span(x + r, x + w - r, y, white, 2);
}
// The background of the pages that are not the flight display: near-black, a little lighter
// at the top. Dithered row by row, because the steps RGB565 has down here are tinted.
inline void backdrop() {
  static const float order[4] = {-.375f, .125f, -.125f, .375f};
  for (int y = clipT > 0 ? clipT : 0; y < clipB && y < H; y++) {
    float t = float(y) / H, e = order[y & 3];
    int r = int(floorf((8 - 4 * t) * 31 / 255 + e + .5f)), g = int(floorf((13 - 6 * t) * 63 / 255 + e + .5f)),
        b = int(floorf((22 - 10 * t) * 31 / 255 + e + .5f));
    span(0, W, y, uint16_t((r < 0 ? 0 : r) << 11 | (g < 0 ? 0 : g) << 5 | (b < 0 ? 0 : b)));
  }
}
// ---- The grid --------------------------------------------------------------------------------
// A page is one sheet, divided into cells by hairlines. Nothing on it sits in a box of its own with
// rounded corners: a group is the cells between two lines, a key is a cell with a lighter ground,
// and what is chosen is washed in ice with a bar of ice along one edge. Every page is laid on the
// same lines, so the eye finds the same thing in the same place on each. The phone app's pages are
// drawn to the same rules (app/android: ui/Kit.kt), sharper.
constexpr unsigned hair = 4;  // A hairline's strength, of 32.
inline void hline(int x0, int x1, int y, unsigned a = hair) {
  span(x0, x1, y, white, a);
}
inline void vline(int x, int y0, int y1, unsigned a = hair) {
  fill(x, y0, 1, y1 - y0, white, a);
}
// A rectangle's edge, one pixel wide, inside it.
inline void edge(int x, int y, int w, int h, uint16_t c, unsigned a = hair) {
  span(x, x + w, y, c, a);
  span(x, x + w, y + h - 1, c, a);
  fill(x, y + 1, 1, h - 2, c, a);
  fill(x + w - 1, y + 1, 1, h - 2, c, a);
}
// A panel that must stand over something else (the map, the flight display): a flat plate and its edge.
inline void card(int x, int y, int w, int h) {
  fill(x, y, w, h, cardFill);
  edge(x, y, w, h, white);
}
// Small capitals with open tracking.
inline int label(int x, int y, const char* s, uint16_t c = dim, Align align = Left, float tracking = 1.3f) {
  return text(b12, x, y, s, c, align, tracking);
}
// What is chosen, of a list's rows or a row of keys: washed in ice, written in ice. Magenta is kept
// for what is being flown.
constexpr uint16_t selectedFill = rgb(0x12293A);
enum KeyStyle { Plain, Selected, Primary, Disabled, Danger };
// A key: a flat cell a finger lands on. Keys side by side share an edge: lay the next one a pixel
// over the last. Selected carries a line of ice along its foot; Primary (it starts flying something)
// is solid magenta; Danger (the second touch of something that cannot be undone) is solid amber.
inline void key(int x, int y, int w, int h, const char* name, Action action, int arg = 0, KeyStyle style = Plain,
                bool repeat = false, const Font& font = b15s) {
  uint16_t fillColour = style == Primary ? navInk : style == Danger ? amber : style == Selected ? selectedFill : keyFill;
  fill(x, y, w, h, fillColour, style == Disabled ? 14 : opaque);
  if (style != Primary && style != Danger) edge(x, y, w, h, white, style == Disabled ? 2 : hair);
  if (style == Selected) fill(x + 1, y + h - 3, w - 2, 2, ice);
  uint16_t c = style == Primary || style == Danger ? night : style == Selected ? ice : style == Disabled ? faint : ink;
  textMid(font, x + w / 2, y + h / 2, name, c, Centre);
  if (style != Disabled) target(x, y, w, h, action, arg, repeat);
}
// ---- One way to do each thing, on every page -------------------------------------------------
// The pages that take the whole screen (Settings, Direct-to, Approaches, Emergency) share these, so
// a thing learned on one is known on all of them.
//
// The head: 48 high, the full width, a hairline under it. At its left the small flight display
// (attitude, speed, altitude and heading: a pilot in a page still has the aircraft in the corner of
// the eye), then the page's name in spaced capitals over a line of what it is about. At its right
// the page's own keys as cells, and last Close, an X in the corner of the glass: the only way out
// of a page, the same on every one. Its touch runs to the corner.
constexpr int headH = 48, slotW = 148, closeW = 56, closeX = W - closeW;
constexpr int topY = 0, topH = headH;
void miniFlight(int x, int y, int w, int h);  // FlightScreen.h
inline void closeKey(Action action, bool plate = false) {
  if (plate) fill(closeX, 0, closeW, headH, keyFill);
  vline(closeX, 0, headH);
  if (plate) hline(closeX, W, headH - 1);
  for (int i = -1; i <= 1; i += 2) stroke(closeX + closeW / 2 - 8, headH / 2 - 8 * i, closeX + closeW / 2 + 8, headH / 2 + 8 * i, 1.1f, ink);
  target(closeX - 2, 0, closeW + 2, headH + 6, action);
}
// A key of the head, its right edge at `right`: a cell the head's full height, a hairline at its
// left. Returns its left edge, where the next one ends.
inline int headKey(int right, int w, const char* name, Action action, int arg = 0, KeyStyle style = Plain,
                   const Font& font = b15s) {
  int x = right - w;
  if (style == Selected) {
    fill(x, 0, w, headH, selectedFill);
    fill(x, headH - 2, w, 2, ice);
  } else if (style == Danger)
    fill(x, 0, w, headH, amber);
  else if (style == Primary)
    fill(x, 0, w, headH, navInk);
  vline(x, 0, headH);
  uint16_t c = style == Danger || style == Primary ? night : style == Selected ? ice : style == Disabled ? faint : ink;
  textMid(font, x + w / 2, headH / 2, name, c, Centre);
  if (style != Disabled) target(x, 0, w, headH + 4, action, arg);
  return x;
}
inline int textFit(const Font& f, int x, int y, int w, const char* s, uint16_t c);
// The head itself. `room` is how far the words may run: the left edge of the page's first key.
inline void pageHead(const char* title, const char* detail, Action close, int room = closeX, uint16_t detailColour = dim) {
  miniFlight(0, 0, slotW, headH);
  vline(slotW, 0, headH);
  if (detail && *detail) {
    text(b13s, slotW + 16, 21, title, ink, Left, 2.6f);
    textFit(b13, slotW + 16, 39, room - slotW - 28, detail, detailColour);
  } else
    textMid(b13s, slotW + 16, headH / 2, title, ink, Left, 2.6f);
  hline(0, W, headH);
  closeKey(close);
}
// A list's row: the chosen one washed in ice with a bar at its left edge (`bar` magenta for what
// is flown). The hairline under it is the next row's top.
inline void rowGround(int x, int y, int w, int h, bool chosen, uint16_t bar = ice) {
  if (chosen) {
    fill(x, y, w, h, bar == ice ? selectedFill : rgb(0x2A1326));
    fill(x, y, 3, h, bar);
  }
  hline(x, x + w, y + h);
}
// Off and On, side by side, the one in use lit: a setting that is one or the other. Its right edge
// is at `right`. Only the one not in use takes a touch.
constexpr int offOnW = 104;
inline void offOn(int right, int y, int h, bool on, Action action, int arg = 0, bool usable = true, int width = offOnW) {
  int x = right - width, half = width / 2;
  for (int i = 0; i < 2; i++) {
    bool lit = bool(i) == on;
    int cx = x + i * (half);
    fill(cx, y, half + (i ? 0 : 1), h, lit ? selectedFill : keyFill, usable ? opaque : 14);
    edge(cx, y, half + (i ? 0 : 1), h, white, usable ? hair : 2);
    if (lit) fill(cx + 1, y + h - 3, half - 1, 2, usable ? ice : faint);
    textMid(b15s, cx + half / 2, y + h / 2, i ? "On" : "Off", !usable ? faint : lit ? ice : dim, Centre);
    if (usable && !lit) target(cx, y - 4, half, h + 8, action, arg);
  }
}
// One of a few, side by side, the one chosen lit as Off and On are: the height call's 500, 400, 300 or Off, the
// volume's levels. Its right edge at `right`, `w` across in all; each but the chosen takes a touch, with its
// index for `arg`.
inline void segmented(int right, int y, int w, int h, const char* const* names, int count, int chosen, Action action,
                      bool usable = true, const Font& font = b15s) {
  int x = right - w;
  for (int i = 0; i < count; i++) {
    int x0 = x + i * w / count, x1 = x + (i + 1) * w / count;
    bool lit = i == chosen;
    fill(x0, y, x1 - x0 + (i + 1 < count), h, lit ? selectedFill : keyFill, usable ? opaque : 14);
    edge(x0, y, x1 - x0 + (i + 1 < count), h, white, usable ? hair : 2);
    if (lit) fill(x0 + 1, y + h - 3, x1 - x0 - 1, 2, usable ? ice : faint);
    textMid(font, (x0 + x1) / 2, y + h / 2, names[i], !usable ? faint : lit ? ice : dim, Centre);
    if (usable && !lit) target(x0, y - 4, x1 - x0, h + 8, action, i);
  }
}
// A figure between a setting's keys: a cell drawn as the keys are but without their fill, so it reads as what
// they change, not as something to press.
inline void valueCell(int x, int y, int w, int h, const char* value, uint16_t c = ink, const Font& font = b15s) {
  edge(x, y, w, h, white);
  textMid(font, x + w / 2, y + h / 2, value, c, Centre);
}
// Text that must fit a width: when it is longer it is cut at a character and ended with three dots, so a
// reader sees that there is more. A clip alone slices through a letter and says nothing. Returns where it ends.
inline int textFit(const Font& f, int x, int y, int w, const char* s, uint16_t c) {
  if (textWidth(f, s) <= w) return text(f, x, y, s, c);
  char cut[128];
  size_t n = strlen(s);
  if (n > sizeof(cut) - 4) n = sizeof(cut) - 4;
  for (int dots = textWidth(f, "..."); n; n--) {
    while (n && (uint8_t(s[n]) & 0xC0) == 0x80) n--;  // Never inside a character.
    while (n && s[n - 1] == ' ') n--;
    memcpy(cut, s, n);
    cut[n] = 0;
    if (textWidth(f, cut) + dots <= w) break;
  }
  memcpy(cut + n, "...", 4);
  return text(f, x, y, cut, c);
}
inline void iconChevronUp(int x, int y, uint16_t c) {
  stroke(x - 6, y + 3, x, y - 3, 1, c);
  stroke(x, y - 3, x + 6, y + 3, 1, c);
}
inline void iconChevronDown(int x, int y, uint16_t c) {
  stroke(x - 6, y - 3, x, y + 3, 1, c);
  stroke(x, y + 3, x + 6, y - 3, 1, c);
}
// A list longer than its card: page keys at its right edge, one at the top and one at the foot,
// with a mark between them for where the page is. Nothing when there is one page. `x` is the
// keys' left edge; the gutter 6 either side is theirs. `action` takes 0 previous, 1 next.
constexpr int pagerW = 46;
inline void listPager(int x, int top, int bottom, int page, unsigned pages, Action action) {
  if (pages < 2) return;
  // A column of the grid at the list's right edge: a key at its head and one at its foot, and
  // between them where this page is among the others.
  constexpr int w = pagerW;
  int h = bottom - top > 240 ? 60 : (bottom - top) * 2 / 5;
  bool back = page > 0, more = page + 1 < int(pages);
  vline(x, top, bottom);
  key(x, top, w, h, "", action, 0, back ? Plain : Disabled);
  iconChevronUp(x + w / 2, top + h / 2, back ? ink : faint);
  key(x, bottom - h, w, h, "", action, 1, more ? Plain : Disabled);
  iconChevronDown(x + w / 2, bottom - h / 2, more ? ink : faint);
  int y0 = top + h + 12, y1 = bottom - h - 12;
  if (y1 - y0 < 40) return;
  fill(x + w / 2, y0, 1, y1 - y0, white, hair);
  int span = (y1 - y0) / int(pages);
  fill(x + w / 2 - 1, y0 + page * (y1 - y0 - span) / (int(pages) - 1), 3, span, dim);
}
inline void statusDot(int x, int y, uint16_t c) {
  circle(x, y, 3, c);
}
// Status text with its dot, right-aligned at x.
inline void statusRight(int x, int y, const char* s, uint16_t c) {
  int left = x - textWidth(b13s, s);
  text(b13s, left, y, s, c);
  statusDot(left - 9, y - 4, c);
}
inline void rule(int x0, int x1, int y, unsigned a = hair) {
  span(x0, x1, y, white, a);
}
// Name on the left, value on the right, hairline below.
inline void dataRow(int x0, int x1, int y, const char* name, const char* value, uint16_t c = ink) {
  text(b13, x0, y, name, dim);
  text(b15s, x1, y, value, c, Right);
  rule(x0, x1, y + 12);
}

// ---- Lines for the maps (the moving map, direct-to's) ---------------------------------------
// A line a few pixels wide, as a quadrilateral: thick strokes cost their bounding box.
inline void band(float x0, float y0, float x1, float y1, float half, uint16_t c, unsigned a = opaque) {
  float dx = x1 - x0, dy = y1 - y0, length = sqrtf(dx * dx + dy * dy);
  if (length < .01f) return;
  float nx = -dy / length * half, ny = dx / length * half;
  const float q[8] = {x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny};
  polygon(q, 4, c, a);
}
// Cuts a line to a rectangle. False when none of it is inside.
inline bool cutLine(float& x0, float& y0, float& x1, float& y1, float l, float t, float r, float b) {
  float t0 = 0, t1 = 1, dx = x1 - x0, dy = y1 - y0;
  const float p[4] = {-dx, dx, -dy, dy}, q[4] = {x0 - l, r - x0, y0 - t, b - y0};
  for (int i = 0; i < 4; i++) {
    if (p[i] == 0) {
      if (q[i] < 0) return false;
      continue;
    }
    float u = q[i] / p[i];
    if (p[i] < 0) {
      if (u > t1) return false;
      if (u > t0) t0 = u;
    } else {
      if (u < t0) return false;
      if (u < t1) t1 = u;
    }
  }
  float ax = x0 + t0 * dx, ay = y0 + t0 * dy;
  x1 = x0 + t1 * dx;
  y1 = y0 + t1 * dy;
  x0 = ax;
  y0 = ay;
  return true;
}
// Dashes along a line, `on` pixels drawn and `off` left, counted from its start.
inline void dashed(float x0, float y0, float x1, float y1, float on, float off, uint16_t c, unsigned a) {
  float dx = x1 - x0, dy = y1 - y0, length = sqrtf(dx * dx + dy * dy);
  if (length < 1) return;
  float ux = dx / length, uy = dy / length;
  float cx0 = x0, cy0 = y0, cx1 = x1, cy1 = y1;
  if (!cutLine(cx0, cy0, cx1, cy1, float(clipL) - 4, float(clipT) - 4, float(clipR) + 4, float(clipB) + 4)) return;
  float from = (cx0 - x0) * ux + (cy0 - y0) * uy, to = (cx1 - x0) * ux + (cy1 - y0) * uy, period = on + off;
  for (float d = floorf(from / period) * period; d < to; d += period) {
    float s = fmaxf(d, from), e = fminf(d + on, to);
    if (e > s) line(x0 + ux * s, y0 + uy * s, x0 + ux * e, y0 + uy * e, c, a);
  }
}
// ---- Icons, centred on (x, y) ---------------------------------------------------------------
// Settings: a six-toothed gear in outline, with its hole.
inline void iconGear(int x, int y, uint16_t c, float k = 1) {
  const float tip = 11 * k, root = 8 * k, tipHalf = 10, rootHalf = 17, w = .9f * k;  // Radii and half-widths in degrees.
  auto at = [&](float r, float degrees, float& px, float& py) {
    float a = degrees * 0.0174532925f;
    px = x + r * sinf(a);
    py = y - r * cosf(a);
  };
  for (int i = 0; i < 6; i++) {
    float c0 = i * 60.f, ax, ay, bx, by, cx, cy, dx, dy;
    at(root, c0 - rootHalf, ax, ay);
    at(tip, c0 - tipHalf, bx, by);
    at(tip, c0 + tipHalf, cx, cy);
    at(root, c0 + rootHalf, dx, dy);
    stroke(ax, ay, bx, by, w, c);
    stroke(bx, by, cx, cy, w, c);
    stroke(cx, cy, dx, dy, w, c);
    arc(x, y, root, c0 + rootHalf, c0 + 60 - rootHalf, w, c);
  }
  circle(x, y, 3.4f * k, c, opaque, w);
}
inline void iconArrow(int x, int y, uint16_t c, float size = 8) {
  stroke(x - size, y, x + size, y, 1, c);
  stroke(x + size, y, x + size - 5, y - 5, 1, c);
  stroke(x + size, y, x + size - 5, y + 5, 1, c);
}
inline void iconChevronLeft(int x, int y, uint16_t c) {
  stroke(x + 3, y - 6, x - 3, y, 1, c);
  stroke(x - 3, y, x + 3, y + 6, 1, c);
}
inline void iconChevronRight(int x, int y, uint16_t c) {
  stroke(x - 3, y - 6, x + 3, y, 1, c);
  stroke(x + 3, y, x - 3, y + 6, 1, c);
}
// The direct-to symbol: a D with an arrow through it.
inline void iconDirect(int x, int y, uint16_t c, float k = 1) {
  float w = k > 1.2f ? 1.2f : 1;
  stroke(x - 8 * k, y - 9 * k, x - 8 * k, y + 9 * k, w, c);
  stroke(x - 8 * k, y - 9 * k, x - 3 * k, y - 9 * k, w, c);
  stroke(x - 8 * k, y + 9 * k, x - 3 * k, y + 9 * k, w, c);
  arc(x - 3 * k, y, 9 * k, 0, 180, w, c);
  stroke(x - 13 * k, y, x + 14 * k, y, w, c);
  stroke(x + 14 * k, y, x + 9 * k, y - 5 * k, w, c);
  stroke(x + 14 * k, y, x + 9 * k, y + 5 * k, w, c);
}
// A map folded in three.
inline void iconMap(int x, int y, uint16_t c, float k = 1) {
  const float top[] = {x - 12 * k, y - 7 * k, x - 4 * k, y - 10 * k, x + 4 * k, y - 7 * k, x + 12 * k, y - 10 * k};
  const float foot[] = {x - 12 * k, y + 10 * k, x - 4 * k, y + 7 * k, x + 4 * k, y + 10 * k, x + 12 * k, y + 7 * k};
  for (int i = 0; i < 3; i++) {
    stroke(top[2 * i], top[2 * i + 1], top[2 * i + 2], top[2 * i + 3], k, c);
    stroke(foot[2 * i], foot[2 * i + 1], foot[2 * i + 2], foot[2 * i + 3], k, c);
  }
  for (int i = 0; i < 4; i++) stroke(top[2 * i], top[2 * i + 1], foot[2 * i], foot[2 * i + 1], (i == 0 || i == 3 ? 1 : .6f) * k, c);
}
// The glide: a path coming down to a runway.
inline void iconGlide(int x, int y, uint16_t c, uint16_t path, float k = 1) {
  const float x0 = -14 * k, y0 = -9 * k, x1 = 4 * k, y1 = 3.5f * k;
  constexpr float dash[] = {0, .26f, .37f, .63f, .74f, 1};
  for (int i = 0; i < 3; i++)
    stroke(x + x0 + (x1 - x0) * dash[2 * i], y + y0 + (y1 - y0) * dash[2 * i], x + x0 + (x1 - x0) * dash[2 * i + 1],
           y + y0 + (y1 - y0) * dash[2 * i + 1], .9f * k, path);
  stroke(x - 2 * k, y + 8 * k, x + 14 * k, y + 8 * k, 1.3f * k, c);
}
// The menu: three bars.
inline void iconMenu(int x, int y, uint16_t c) {
  for (int i = -1; i <= 1; i++) stroke(x - 11, y + i * 7, x + 11, y + i * 7, 1, c);
}
inline void iconCheck(int x, int y, uint16_t c) {
  stroke(x - 5, y, x - 1.5f, y + 4, 1, c);
  stroke(x - 1.5f, y + 4, x + 6, y - 4, 1, c);
}
inline void iconCaution(int x, int y, uint16_t c) {
  stroke(x, y - 6, x - 7, y + 5, .8f, c);
  stroke(x - 7, y + 5, x + 7, y + 5, .8f, c);
  stroke(x + 7, y + 5, x, y - 6, .8f, c);
  stroke(x, y - 2, x, y + 1, .8f, c);
  circle(x, y + 3.4f, .9f, c);
}
inline void iconCross(int x, int y, uint16_t c) {
  stroke(x - 5, y - 5, x + 5, y + 5, 1, c);
  stroke(x - 5, y + 5, x + 5, y - 5, 1, c);
}
// Three-quarter ring that turns with time.
inline void iconWorking(int x, int y, uint16_t c, uint32_t ms) {
  float start = (ms % 1000) * .36f;
  circle(x, y, 6, c, 6, 1);
  arc(x, y, 6, start, start + 110, 1, c);
}
inline void iconPlane(int x, int y, uint16_t c) {
  const float body[] = {x - 8.f, y + 1.f, x + 8.f, y - 7.f, x + 1.f, y + 8.f, x - 1.f, y + 2.f};
  outline(body, 4, c);
}
inline void iconPulse(int x, int y, uint16_t c) {
  const float p[] = {-9, 0, -4, 0, -1.5f, -6, 1.5f, 6, 4, 0, 9, 0};
  for (int i = 0; i < 5; i++) stroke(x + p[2 * i], y + p[2 * i + 1], x + p[2 * i + 2], y + p[2 * i + 3], .9f, c);
}
inline void iconTarget(int x, int y, uint16_t c) {
  circle(x, y, 5.5f, c, opaque, .9f);
  for (int i = 0; i < 4; i++) {
    float s = i == 1 ? 1 : i == 3 ? -1 : 0, k = i == 0 ? -1 : i == 2 ? 1 : 0;
    stroke(x + 3.5f * s, y + 3.5f * k, x + 9 * s, y + 9 * k, .9f, c);
  }
}
inline void iconRadio(int x, int y, uint16_t c) {
  circle(x, y + 6, 1.4f, c);
  arc(x, y + 6, 5, -45, 45, .9f, c);
  arc(x, y + 6, 9.5f, -45, 45, .9f, c);
  arc(x, y + 6, 14, -45, 45, .9f, c);
}
// A phone, upright: its outline and the bar at the foot of its screen.
inline void iconPhone(int x, int y, uint16_t c) {
  edge(x - 6, y - 10, 13, 21, c, opaque);
  fill(x - 2, y + 6, 5, 1, c);
}
// A key that removes the last character.
inline void iconBackspace(int x, int y, uint16_t c) {
  const float body[] = {x - 11.f, y + 0.f, x - 4.f, y - 7.f, x + 10.f, y - 7.f, x + 10.f, y + 7.f, x - 4.f, y + 7.f};
  outline(body, 5, c);
  stroke(x - 1, y - 3, x + 5, y + 3, .8f, c);
  stroke(x - 1, y + 3, x + 5, y - 3, .8f, c);
}
inline void iconSpeeds(int x, int y, uint16_t c) {
  arc(x, y + 3, 9, -90, 90, .9f, c);
  stroke(x, y + 3, x + 5, y - 3, .9f, c);
  circle(x, y + 3, 1.3f, c);
}
// The blackbox: a recorder's case with its record lamp and a trace.
inline void iconRecorder(int x, int y, uint16_t c) {
  const float body[] = {x - 9.f, y - 6.f, x + 9.f, y - 6.f, x + 9.f, y + 6.f, x - 9.f, y + 6.f};
  outline(body, 4, c);
  circle(x - 4, y, 2.2f, c);
  stroke(x, y, x + 5, y, .9f, c);
}
// Storage: a memory card, its corner cut, with three contacts.
inline void iconCard(int x, int y, uint16_t c) {
  const float body[] = {x - 7.f, y - 9.f, x + 3.f, y - 9.f, x + 7.f, y - 5.f, x + 7.f, y + 9.f, x - 7.f, y + 9.f};
  outline(body, 5, c);
  for (int i = -1; i <= 1; i++) stroke(x - 1 + i * 3.f, y - 6, x - 1 + i * 3.f, y - 2, .8f, c);
}
// Nav data: the layers the panel draws from, one over another.
inline void iconLayers(int x, int y, uint16_t c) {
  const float top[] = {x + 0.f, y - 9.f, x + 9.f, y - 4.f, x + 0.f, y + 1.f, x - 9.f, y - 4.f};
  outline(top, 4, c);
  stroke(x - 9, y + 1, x, y + 6, .9f, c);
  stroke(x, y + 6, x + 9, y + 1, .9f, c);
  stroke(x - 9, y + 5, x, y + 10, .9f, c);
  stroke(x, y + 10, x + 9, y + 5, .9f, c);
}
inline void iconPlay(int x, int y, uint16_t c, float k = 1) {
  circle(x, y, 8 * k, c, opaque, k > 1.2f ? 1.2f : .9f);
  const float tri[] = {x - 2.5f * k, y - 4 * k, x + 4 * k, y + 0.f, x - 2.5f * k, y + 4 * k};
  polygon(tri, 3, c);
}
