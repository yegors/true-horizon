#pragma once
// The menu: the hub, over the flight display. It is laid out as the phone app's is (app/android:
// ui/MenuPage.kt), so the two are one thing learned once. At its head the small flight display, its
// name and where the position comes from, with Close in the corner. In the middle the flight goes
// on, dimmed. Under it what is being flown, with the keys that end or pause it. The flight director
// has no switch here: its targets are set on the flight display. At the foot a cell for each page, saying what is behind it now: Direct-to,
// Map, Approaches, Emergency, Settings.
//
// Only the Menu key on the bar opens it. A touch on the dimmed flight shuts it, and it shuts by
// itself if left.
//
// It is there whole in the frame after the touch and gone whole in the frame after the next: no
// fade. At the panel's frame rate a fade is two frames of a half-drawn menu, and the blends it
// needs cost a third of a frame each. The dimming is a shift (veil), the rest opaque fills.

constexpr uint32_t menuMs = 8000;  // Untouched this long, it shuts.
// A touch this soon after it opens is not an answer to it: nobody has seen it yet. It is the
// touch that opened it, landing again, and taken as a new one it shut the menu at once.
constexpr uint32_t menuGuardMs = 250;
// The rows: what is flown, then the five cells. The cells, left to right.
constexpr int menuFlyingY = 264, menuTileY = 336, menuTileW = W / 5, menuTileH = H - menuTileY;
constexpr int menuMap = 0, menuApproach = 1, menuEmergency = 2, menuSimulator = 3, menuSettings = 4, menuTiles = 5;
// The flying row's keys, from the right: the simulator's pause, End route. A cell's width, so their
// edges stand on the cells' below.
constexpr int menuKeyW = menuTileW;
constexpr uint16_t menuPlate = rgb(0x070B12);
inline int menuTileX(int i) {
  return i * menuTileW;
}
// Only over the flight display: the pages have the whole screen and their own Close.
inline bool menuPage() {
  return page == Instrument;
}
inline void openMenu(uint32_t now) {
  menu.open = true;
  menu.openedAt = menu.usedAt = now ? now : 1;
}
// Once a frame.
void stepMenu(uint32_t now) {
  // Signed: a stamp a moment ahead of `now` is young, not ancient.
  if (menu.open && (!menuPage() || int32_t(now - menu.usedAt) > int32_t(menuMs))) menu.open = false;
}

// Up to two lines of small words in a width, cut at a space.
void menuWords(int x, int y, int w, const char* s, uint16_t c) {
  if (textWidth(b13, s) <= w) {
    text(b13, x, y, s, c);
    return;
  }
  char first[64];
  size_t n = strlen(s);
  if (n > sizeof(first) - 1) n = sizeof(first) - 1;
  for (; n; n--) {
    if (s[n] != ' ') continue;
    memcpy(first, s, n);
    first[n] = 0;
    if (textWidth(b13, first) <= w) break;
  }
  if (!n) {
    textFit(b13, x, y, w, s, c);
    return;
  }
  text(b13, x, y, first, c);
  textFit(b13, x, y + 17, w, s + n + 1, c);
}
// One cell: its drawing, its name and what is behind it now. `flown` is what is being flown: in
// magenta, with a line of it along the foot.
void menuTile(int i, Action action, const char* name, const char* words, uint16_t wordsColour, bool flown,
              void (*icon)(int x, int y, uint16_t c)) {
  int x = menuTileX(i), y = menuTileY;
  target(x, y, menuTileW, menuTileH, action);
  if (!rowsVisible(y, y + menuTileH)) return;
  if (i) vline(x, y + 1, H);
  if (flown) fill(x + (i ? 1 : 0), H - 2, menuTileW - (i ? 1 : 0), 2, navInk);
  icon(x + 32, y + 36, flown ? navInk : ink);
  text(b20, x + 16, y + 90, name, ink);
  menuWords(x + 16, y + 111, menuTileW - 28, words, wordsColour);
}
// What is being flown, in the director's magenta: where to, how far, which way, how long.
void menuFlying(const Shown& s) {
  constexpr int y = menuFlyingY, x = 16;
  const glide::Panel& g = *glide::panel;
  const NavNow& n = navNow;
  bool approach = approachFlown(), plan = leg.active && leg.planIndex >= 0;
  const char* head = g.active ? "GLIDING" : approach ? "FLYING THE APPROACH" : plan ? "FLYING THE PLAN" : leg.active ? "FLYING DIRECT" : "ROUTE";
  int end = label(x, y + 23, head, leg.active ? navInk : dim);
  if (approach) label(end + 10, y + 23, fmt("%s %s", flown.flyer.procedure.airport, flown.flyer.procedure.name), dim);
  if (!leg.active) {
    text(b15, x, y + 52, "No route", dim);
    return;
  }
  end = text(k22, x, y + 54, leg.to.ident, navInk);
  if (!n.valid || !isfinite(n.nm)) {
    text(b13s, end + 14, y + 53, "WAITING FOR A POSITION", amber);
    return;
  }
  end = text(k19, end + 16, y + 54, fmt("%.1f NM", n.nm), navInk);
  if (isfinite(n.bearing)) end = text(k19, end + 14, y + 54, fmt("%s" DEG "%s", heading3(north.shown(n.bearing)), north.suffix()), navInk);
  if (g.active && isfinite(g.spareFt)) {
    bool reaches = g.spareFt >= 0;
    text(k19, end + 14, y + 54, fmt("%s FT %s", thousands(labs(lroundf(g.spareFt))), reaches ? "TO SPARE" : "SHORT"), reaches ? good : amber);
  } else if (isfinite(n.eteMin) && !n.passed) {
    char duration[12];
    formatDuration(duration, sizeof(duration), n.eteMin);
    text(k19, end + 14, y + 54, fmt("ETE %s", duration), navInk);
  }
}
void drawMenu() {
  if (!menu.open || !menuPage()) return;
  const Shown& s = shown;
  // A touch on the flight shuts it; a touch on the menu's own ground does nothing but keep it open.
  target(0, 0, W, H, CloseMenu);
  target(0, 0, W, headH, OpenMenu);
  target(0, menuFlyingY, W, H - menuFlyingY, OpenMenu);
  // The flight goes on between the head and the rows, dimmed: still there, plainly not what the
  // finger is on. The head and the rows are plates of the night: nothing reads through them.
  veil(0, headH, W, menuFlyingY - headH, night);
  if (rowsVisible(0, headH)) {
    fill(0, 0, W, headH, menuPlate);
    PositionWords p = positionWords(s);
    pageHead("MENU", live ? p.line : fmt("%s " DOT " SIMULATOR%s", p.line, paused ? " PAUSED" : ""), CloseMenu, closeX,
             p.lineColour);
  } else
    target(closeX - 2, 0, closeW + 2, headH + 6, CloseMenu);

  bool rows = rowsVisible(menuFlyingY, H);
  if (rows) {
    fill(0, menuFlyingY, W, H - menuFlyingY, menuPlate);
    hline(0, W, menuFlyingY);
    hline(0, W, menuTileY);
    menuFlying(s);
  }
  int right = W;
  auto rowKey = [&](const char* name, const char* under, Action action, KeyStyle style) {
    int x = right - menuKeyW, y = menuFlyingY;
    if (rows) {
      if (style == Danger) fill(x, y + 1, menuKeyW, menuTileY - y - 1, amber);
      if (style == Selected) {
        fill(x, y + 1, menuKeyW, menuTileY - y - 1, selectedFill);
        fill(x, menuTileY - 2, menuKeyW, 2, ice);
      }
      vline(x, y + 1, menuTileY);
      uint16_t c = style == Danger ? night : style == Selected ? ice : ink;
      textMid(b15s, x + menuKeyW / 2, y + (under ? 30 : 36), name, c, Centre);
      if (under) label(x + menuKeyW / 2, y + 54, under, style == Danger ? night : dim, Centre, 1);
    }
    target(x, y, menuKeyW, menuTileY - y, action);
    right = x;
  };
  // The simulator's motion, while it is the simulator that flies.
  if (!live) rowKey(paused ? "Resume" : "Pause", "SIMULATOR", PauseSim, paused ? Selected : Plain);
  // End route throws the route away: the first touch asks, the second does it. A glide and an
  // approach are ended on their own pages.
  const glide::Panel& g = *glide::panel;
  if (leg.active && !g.active && !approachFlown())
    rowKey(confirmEndRoute ? "Confirm end" : "End route", nullptr, EndRoute, confirmEndRoute ? Danger : Plain);

  // The five pages. Direct-to is not one of them: it has its own key, at the right of the bar.
  menuTile(menuMap, OpenMap, "Map", "Terrain, airspace and the route", dim, false, [](int x, int y, uint16_t c) { iconMap(x, y, c, 1.35f); });
  menuTile(menuApproach, OpenApproach, "Approaches", approachMenuWords(), approachMenuLit() ? navInk : dim, approachMenuLit(),
           [](int x, int y, uint16_t c) { iconApproach(x, y + 1, c, navInk, 1.5f); });
  if (g.active)
    menuTile(menuEmergency, OpenEmergency, "Emergency", fmt("Gliding to %s", g.to.ident), navInk, true,
             [](int x, int y, uint16_t c) { iconGlide(x, y, c, c, 1.5f); });
  else {
    const char* words = !g.known ? "Best glide and fields" : g.inReach && g.anyField ? fmt("%s in reach", navdata::airports[g.best.airport].ident) : "No field in reach";
    menuTile(menuEmergency, OpenEmergency, "Emergency", words, !g.known ? dim : g.inReach && g.anyField ? good : amber, false,
             [](int x, int y, uint16_t c) {
               const glide::Panel& p = *glide::panel;
               iconGlide(x, y, c, p.known && p.inReach ? good : amber, 1.5f);
             });
  }
  // The simulator: what it is doing while it flies the display.
  menuTile(menuSimulator, OpenSimulator, "Simulator", live ? "Fly the panel on the bench" : simStateWords(), live ? dim : simStateColour(), false,
           [](int x, int y, uint16_t c) { iconPlay(x + 4, y, c, 1.9f); });
  // The recorder has something to say, as the amber dot on the Menu key said.
  menuTile(menuSettings, OpenSettings, "Settings", blackbox::attention ? "The recorder needs a look" : "Aircraft, systems, recorder",
           blackbox::attention ? amber : dim, false, [](int x, int y, uint16_t c) { iconGear(x, y, c, 1.5f); });
}
