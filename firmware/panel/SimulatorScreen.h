#pragma once
// The simulator's page, opened from the Menu: fly the panel on the bench.
//
// It is two pages in one, by what is flying the display. With the cabin's sensors flying it, the
// page is a way to start: each choice is one large row that starts the simulator there and goes to
// the flight display. With the simulator flying it, the page is its controls at the left (motion,
// power, starting again, steering) and its sensors' faults at the right: a tab for each sensor, and
// under it that sensor's faults, each a row with its switch.
//
// Nothing is drawn that cannot be used now. A control that would be greyed out with a line saying
// why is left out instead, and the page says the state once, in its head.

constexpr int simSplit = 448, simRowH = 108, simCaptionH = 36;
// The faults: a strip of tabs, one a sensor (simFaultGroupNames), and rows for the largest group. A group with
// fewer leaves the rows under its last empty.
constexpr int simFaultsX = simSplit + 1, simTabsTop = headH + simCaptionH, simTabsH = 45, simFaultsTop = simTabsTop + simTabsH;
constexpr int simFaultH = (H - simFaultsTop) / simFaultRows();
constexpr int simStopW = 148, simClearW = 96;
static_assert(headH + 4 * simRowH == H, "four rows of controls fill the page");
static_assert(simFaultsTop + simFaultRows() * simFaultH == H, "the largest group's faults fill their column");
// Each tab as wide as its name asks; the last takes what is left.
constexpr int simTabW[simFaultGroupCount] = {72, 46, 44, 58, 56, W - simFaultsX - 72 - 46 - 44 - 58 - 56};
static_assert(simTabW[simFaultGroupCount - 1] >= 44, "the last tab is wide enough to touch");
constexpr int simTabX(int group) {
  int x = simFaultsX;
  for (int g = 0; g < group; g++) x += simTabW[g];
  return x;
}
inline int simRowY(int row) {
  return headH + row * simRowH;
}

// What the simulator is doing, for the page's head and the Menu's tile.
inline const char* simStateWords() {
  return simSettling ? "Reading the terrain" : flight.crashed ? "Stopped: it met the ground" : paused ? "Paused"
                                                             : flight.wheels ? "Rolling on the ground" : "Flying";
}
inline uint16_t simStateColour() {
  return flight.crashed ? amber : ice;
}

// A cell of a strip of keys: no plate of its own, a hairline at its left unless it starts the strip.
// The one in use is washed with the ice line at its foot; the one that starts something is magenta.
inline void simCell(int x, int y, int w, int h, const char* name, Action action, int arg = 0, KeyStyle style = Plain) {
  if (style == Selected) {
    fill(x + 1, y + 1, w - 1, h - 1, selectedFill);
    fill(x + 1, y + h - 2, w - 1, 2, ice);
  } else if (style == Primary)
    fill(x + (x ? 1 : 0), y + 1, w - (x ? 1 : 0), h - 1, navInk);
  if (x) vline(x, y + 1, y + h);
  textMid(b15s, x + w / 2, y + h / 2 + 1, name, style == Primary ? night : style == Selected ? ice : ink, Centre);
  target(x, y, w, h, action, arg);
}
// A row of the controls: its name in the caption with what it is doing now at the right, and the
// strip its cells go in. Returns the strip's top.
inline int simRow(int row, const char* name, const char* words, uint16_t wordsColour = dim) {
  int y = simRowY(row);
  label(16, y + 23, name);
  if (words && *words) text(b13, simSplit - 16, y + 23, words, wordsColour, Right);
  hline(0, simSplit, y + simCaptionH);
  if (row < 3) hline(0, simSplit, y + simRowH);
  return y + simCaptionH;
}

// The cabin's sensors fly the display: start the simulator, low or high over the terrain here. Each
// row is one touch that starts it and shows the flight display.
void drawSimulatorStart() {
  constexpr int top = headH, rowsTop = top + simCaptionH, rowH = (H - rowsTop) / 2;
  label(16, top + 23, "START FLYING");
  text(b13, W - 16, top + 23, "Over the terrain here", dim, Right);
  hline(0, W, rowsTop);
  struct Start {
    const char *name, *about;
  };
  static const Start starts[2] = {{"650 ft above the ground", "Low: terrain, obstacles, the alerts and the laser"},
                                  {"5,000 ft above the ground", "High: the map, an approach, a glide to a field"}};
  for (int i = 0; i < 2; i++) {
    int y = rowsTop + i * rowH, mid = y + rowH / 2;
    if (i) hline(0, W, y);
    text(k22, 24, mid - 4, starts[i].name, ink);
    text(b13, 24, mid + 20, starts[i].about, dim);
    // The mark of something that starts flying, as on Fly and Direct-to.
    fill(W - 24 - 56, mid - 28, 56, 56, navInk);
    iconPlay(W - 24 - 28, mid, night, 1.5f);
    target(0, y, W, rowH, SimStart, i);
  }
}

// The simulator flies the display: its controls, and its sensors' faults.
void drawSimulatorControls() {
  constexpr int stripH = simRowH - simCaptionH, third = simSplit / 3;
  // Motion: one key, for what can be done to it now.
  int y = simRow(0, "MOTION", simStateWords(), simStateColour());
  if (flight.crashed)
    simCell(0, y, simSplit, stripH, "Restart at 650 ft above the ground", LowReset, 0, Primary);
  else if (!simSettling)
    simCell(0, y, simSplit, stripH, paused ? "Resume" : "Pause", PauseSim, 0, paused ? Selected : Plain);
  // The engine. Idle also brakes once it is on its wheels.
  int setting = flight.throttle <= 0 ? 0 : flight.throttle >= 1 ? 2 : fabsf(flight.throttle - flight.cruiseThrottle) < .01f ? 1 : -1;
  y = simRow(1, "POWER", setting == 0 ? (flight.wheels ? "Idle, braking" : "Idle, gliding") : fmt("%d%%", int(lroundf(flight.throttle * 100))));
  static const char* const powers[3] = {"Idle", "Cruise", "Full"};
  for (int i = 0; i < 3; i++)
    simCell(i * third, y, i == 2 ? simSplit - 2 * third : third, stripH, powers[i], SimThrottle, i, setting == i ? Selected : Plain);
  // Here again, low or high; or somewhere else, which is Direct-to's Jump.
  y = simRow(2, "START AGAIN", "Here, or at a place from Direct-to");
  simCell(0, y, third, stripH, "650 ft AGL", LowReset);
  simCell(third, y, third, stripH, "5,000 ft AGL", HighReset);
  simCell(2 * third, y, simSplit - 2 * third, stripH, "Move to", OpenDirect);
  // How it is flown: a finger dragged on the outside view, or the panel tilted in the hands. The
  // choice is drawn only when there is one: tilt needs the cabin's sensor to say how the panel is held.
  bool tilt = tiltSteering, choice = tiltReady() || tilt;
  y = simRow(3, "STEERING", tilt && !tiltReady() ? "No attitude from the cabin sensor" : tilt ? "Tilt the panel" : "Drag the outside view",
             tilt && !tiltReady() ? amber : dim);
  int at = 0;
  if (choice) {
    simCell(0, y, third, stripH, "Finger", SimSteer, 0, tilt ? Plain : Selected);
    simCell(third, y, third, stripH, "Tilt", SimSteer, 1, tilt ? Selected : Plain);
    at = 2 * third;
  }
  simCell(at, y, simSplit - at, stripH, "Wings level", LevelSim);

  // The faults: set on the simulated sensor, so the display does what it would with that sensor
  // failed in the air. A row is its own switch.
  vline(simSplit, headH + 1, H);
  constexpr int x = simFaultsX;
  int failed = 0, changed = 0;
  for (int i = 0; i < simFaultCount; i++) {
    changed += *simFault(i) != simFaultNormal(i);
    failed += *simFault(i) && !simFaultNormal(i);
  }
  label(x + 16, headH + 23, "SENSOR FAULTS");
  if (changed) {
    // Back to how the simulator starts: nothing failed, and the link with its holes.
    vline(W - simClearW, headH + 1, simTabsTop);
    textMid(b15s, W - simClearW / 2, headH + simCaptionH / 2 + 1, "Clear all", ink, Centre);
    target(W - simClearW, headH, simClearW, simCaptionH, ClearFaults);
    if (failed) text(b13, W - simClearW - 14, headH + 23, fmt("%d failed", failed), amber, Right);
  } else
    text(b13, W - 16, headH + 23, "None failed", dim, Right);
  hline(x, W, simTabsTop);
  // The tabs: the one shown is washed, as a key in use is; one with a fault set says so in amber, shown or not.
  for (int g = 0; g < simFaultGroupCount; g++) {
    int tx = simTabX(g), tw = simTabW[g], set = 0;
    for (int i = 0; i < simFaultCount; i++) set += simFaultNames[i].group == g && *simFault(i) && !simFaultNormal(i);
    bool shown = g == simFaultGroup;
    if (shown) {
      fill(tx + (g ? 1 : 0), simTabsTop + 1, tw - (g ? 1 : 0), simTabsH - 1, selectedFill);
      fill(tx + (g ? 1 : 0), simFaultsTop - 2, tw - (g ? 1 : 0), 2, ice);
    }
    if (set) fill(tx + (g ? 1 : 0), simTabsTop + 1, tw - (g ? 1 : 0), 3, amber);
    if (g) vline(tx, simTabsTop + 1, simFaultsTop);
    textMid(b13s, tx + tw / 2, simTabsTop + simTabsH / 2 + 1, simFaultGroupNames[g], set ? amber : shown ? ice : ink, Centre);
    target(tx, simTabsTop, tw, simTabsH, FaultGroup, g);
  }
  hline(x, W, simFaultsTop);
  const int rows = simFaultsIn(simFaultGroup);
  for (int row = 0; row < rows; row++) {
    const int i = simFaultAt(simFaultGroup, row);
    int ry = simFaultsTop + row * simFaultH;
    // The link's holes are on as the simulator starts, because a real link has them: on is that
    // row's ordinary state and is lit as a choice, not as a failure.
    bool on = *simFault(i), failure = on && !simFaultNormal(i);
    if (failure) {
      fill(x, ry + 1, W - x, simFaultH - 1, rgb(0x241C0E));
      fill(x, ry + 1, 3, simFaultH - 1, amber);
    }
    textMid(b15s, x + 16, ry + simFaultH / 2, simFaultNames[i].name, failure ? amber : ink, Left);
    textMid(b13, x + 138, ry + simFaultH / 2, simFaultNames[i].what, dim, Left);
    // The switch shows it; the whole row takes the touch.
    constexpr int switchW = 38;
    int sx = W - 2 * switchW;
    vline(sx, ry + 1, ry + simFaultH);
    vline(sx + switchW, ry + 1, ry + simFaultH);
    int lit = sx + (on ? switchW : 0);
    fill(lit + 1, ry + 1, switchW - 1, simFaultH - 1, failure ? amber : selectedFill);
    if (!failure) fill(lit + 1, ry + simFaultH - 2, switchW - 1, 2, ice);
    textMid(b13s, sx + switchW / 2, ry + simFaultH / 2, "Off", on ? dim : ice, Centre);
    textMid(b13s, sx + switchW + switchW / 2, ry + simFaultH / 2, "On", failure ? night : on ? ice : dim, Centre);
    if (ry + simFaultH < H) hline(x, W, ry + simFaultH);
    target(x, ry, W - x, simFaultH, ToggleFault, i);
  }
}

void drawSimulator() {
  // Its controls afresh each frame, as every page's: kept, they filled the list within a few frames, and a key that
  // changed under them (Pause to Restart, at a crash) went on doing what it first did.
  targetCount = 0;
  fill(0, 0, W, H, night);
  if (live)
    pageHead("SIMULATOR", "Off " DOT " the cabin's sensors fly the display", CloseSimulator);
  else {
    int room = headKey(closeX, simStopW, "Stop simulator", UseLive);
    pageHead("SIMULATOR", simStateWords(), CloseSimulator, room, simStateColour());
  }
  if (live)
    drawSimulatorStart();
  else
    drawSimulatorControls();
}
