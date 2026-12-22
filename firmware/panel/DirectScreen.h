#pragma once
// Direct-to and the flight plan, laid out as the three things a pilot does there.
//   Find a place: one search field, with the nearest aerodromes and the recent waypoints beside
//     it. Typed coordinates are a second keypad of the same field.
//   Act on it: the card of the selected place, with one magenta key, Fly direct.
//   Manage the plan: its own list, with its own key.
// Figures are from the GPS position, or from the last one remembered and marked as such.

enum DirectList { NearestList, SearchList, RecentList, CoordinateEntry, PlanList };
int directTab = NearestList, directPage = 0;
constexpr unsigned nearbyCapacity = 30, hitCapacity = 18;
NearAirport nearby[nearbyCapacity];
unsigned nearbyCount = 0;
uint32_t nearbyAt = 0;
SearchHit hits[hitCapacity];
unsigned hitCount = 0;
char query[11] = "";
bool queryUsed = false;  // The typed text went into the plan: the next key starts a new search.
Waypoint chosen{};
bool hasChosen = false;
int planSelected = -1;  // The plan waypoint being edited, or -1.
bool confirmPlanClear = false, confirmEndRoute = false, navStorageError = false;
char latitudeText[12] = "", longitudeText[12] = "";
bool editLongitude = false, replaceValue = true;

// The keyboard takes the lower half while a place is typed.
inline bool directTyping() {
  return directTab == SearchList || directTab == CoordinateEntry;
}
inline unsigned rowsPerPage() {
  return directTab == SearchList ? 3 : 5;
}
// Figures for one waypoint from where the aircraft is now.
struct LegNow {
  bool known;
  float nm, bearing, turn, eteMin, glideFt;  // NAN when not available. The bearing is true.
};
inline float glideTagFt(const Waypoint& w);  // GlideScreen.h: the glide model's feet to spare, as the bar shows it.
LegNow legTo(const Waypoint& w) {
  LegNow leg{false, NAN, NAN, NAN, NAN, NAN};
  if (!shown.place) return leg;
  DirectLeg d = directLeg(shown.placeLatitude, shown.placeLongitude, w.latitude, w.longitude);
  leg.known = true;
  leg.nm = float(d.nauticalMiles);
  leg.bearing = float(d.trueBearing);
  // A position with no source gives no time, turn or glide. Dead reckoning gives all three.
  if (shown.placeSource == PositionSource::None) return leg;
  if (shown.course && isfinite(leg.bearing)) leg.turn = turnTo(leg.bearing, shown.courseTrue);
  if (shown.courseKt >= 20) leg.eteMin = leg.nm / shown.courseKt * 60;
  // From the glide model: wind, the turn, the ground on the way and the arrival height.
  leg.glideFt = glideTagFt(w);
  return leg;
}
inline const char* bearingText(float trueBearing) {
  return fmt("%s" DEG "%s", heading3(north.shown(trueBearing)), north.suffix());
}
void refreshNearby() {
  nearbyAt = stampNow();
  nearbyCount = shown.place ? nearestAirports(shown.placeLatitude, shown.placeLongitude, nearby, nearbyCapacity, 0, true) : 0;
}
// What a list opens with selected, so the card beside it is never empty without a reason. The
// waypoint being flown to comes first: direct-to again is then one tap. With nothing flown, the
// nearest list selects the nearest runway a landplane can use, when it is on the first page.
void chooseDefault() {
  planSelected = -1;
  if ((hasChosen = leg.active)) {
    chosen = leg.to;
    return;
  }
  if (directTab != NearestList) return;
  for (unsigned i = 0; i < nearbyCount && i < 5; i++)
    if (runwayLongEnough(navdata::airports[nearby[i].index])) {
      chosen = airportWaypoint(nearby[i].index);
      hasChosen = true;
      return;
    }
}
// The best match is selected as it is typed, so Fly direct follows the last letter.
void runSearch() {
  hitCount = searchWaypoints(query, hits, hitCapacity, shown.place, shown.placeLatitude, shown.placeLongitude);
  directPage = 0;
  queryUsed = false;
  if (hitCount) {
    chosen = hitWaypoint(hits[0]);
    hasChosen = true;
    planSelected = -1;
  } else if (*query)
    hasChosen = false;
  else
    chooseDefault();
}
bool parseCoordinates(Waypoint& out) {
  char *latEnd, *lonEnd;
  double lat = strtod(latitudeText, &latEnd), lon = strtod(longitudeText, &lonEnd);
  if (latEnd == latitudeText || lonEnd == longitudeText || *latEnd || *lonEnd || fabs(lat) > 90 || fabs(lon) > 180)
    return false;
  out = coordinateWaypoint(lat, lon);
  return true;
}
// The rows of the open list. Before anything is typed, the search lists the recent waypoints.
unsigned directRows() {
  return directTab == NearestList  ? nearbyCount
         : directTab == SearchList ? (*query ? hitCount : recentCount)
         : directTab == RecentList ? recentCount
         : directTab == PlanList   ? plan.count
                                   : 0;
}
Waypoint directRow(unsigned index) {
  return directTab == NearestList             ? airportWaypoint(nearby[index].index)
         : directTab == SearchList && *query ? hitWaypoint(hits[index])
         : directTab == PlanList              ? plan.points[index]
                                              : recents[index];
}
void showDirectTab(int which) {
  directTab = constrain(which, 0, int(PlanList));
  directPage = 0;
  replaceValue = true;
  queryUsed = false;
  planSelected = -1;
  if (directTab == CoordinateEntry) {
    // Start from where the aircraft is: most typed positions are near it.
    if (!*latitudeText && !*longitudeText) {
      if (shown.place) {
        snprintf(latitudeText, sizeof(latitudeText), "%.2f", shown.placeLatitude);
        snprintf(longitudeText, sizeof(longitudeText), "%.2f", shown.placeLongitude);
      } else
        strcpy(longitudeText, "-");  // No figures are invented, but the database is all west.
    }
    hasChosen = parseCoordinates(chosen);
  } else if (directTab == PlanList) {
    hasChosen = false;
    if (leg.active && leg.planIndex >= 0 && leg.planIndex < plan.count) {
      planSelected = leg.planIndex;
      chosen = plan.points[planSelected];
      hasChosen = true;
      directPage = planSelected / int(rowsPerPage());
    }
  } else if (directTab == SearchList && *query)
    runSearch();
  else
    chooseDefault();
}
void openDirect(int which = -1) {
  observe();
  page = Direct;
  refreshNearby();
  // A search starts empty. The last few places chosen are under Recent.
  *query = 0;
  hitCount = 0;
  // The database works without a position, so there is always somewhere to start.
  showDirectTab(which >= 0 ? which : shown.place ? NearestList : recentCount ? RecentList : SearchList);
}
// Direct-to from one of the bar's nearest aerodromes: the Nearest list with that one chosen, on the page of
// the list that holds it, so Fly direct is the next tap. The bar lists only runways long enough for the
// aircraft and the list every aerodrome, so the row is found by its ident.
void openDirectAt(int nearIndex) {
  if (nearIndex < 0 || nearIndex >= nearListCount) return openDirect();
  Waypoint w = nearList[nearIndex].airport;
  openDirect(NearestList);
  chosen = w;
  hasChosen = true;
  planSelected = -1;
  for (unsigned i = 0; i < nearbyCount; i++)
    if (sameWaypoint(airportWaypoint(nearby[i].index), w)) {
      directPage = int(i / rowsPerPage());
      break;
    }
}

// ---- Storage --------------------------------------------------------------------------------
void storeRecents() {
  if (!prefsReady) return;
  prefs.putBytes("recents", recents, sizeof(recents));
  prefs.putUChar("recent_n", uint8_t(recentCount));
}
void storePlan() {
  navStorageError = !prefsReady || prefs.putBytes("plan", &plan, sizeof(plan)) != sizeof(plan);
}

// ---- Flying a leg ---------------------------------------------------------------------------
// Start a leg from where the aircraft is to a waypoint. `planIndex` is its place in the
// plan, so the plan carries on from there, or -1.
void flyDirect(const Waypoint& to, int planIndex) {
  leg = ActiveLeg{};
  leg.active = true;
  leg.direct = true;
  leg.to = to;
  leg.planIndex = int8_t(planIndex);
  if (shown.placeSource != PositionSource::None) {
    leg.fromLatitude = shown.placeLatitude;
    leg.fromLongitude = shown.placeLongitude;
    leg.lengthNm = float(directLeg(shown.placeLatitude, shown.placeLongitude, to.latitude, to.longitude).nauticalMiles);
  } else
    leg.originPending = true;  // It begins at the first position known.
}
// The plan leg that ends at waypoint `index`, from the waypoint before it.
void flyPlanLeg(int index) {
  const Waypoint &from = plan.points[index - 1], &to = plan.points[index];
  leg = ActiveLeg{};
  leg.active = true;
  leg.to = to;
  leg.fromLatitude = from.latitude;
  leg.fromLongitude = from.longitude;
  leg.planIndex = int8_t(index);
  leg.lengthNm = float(directLeg(from.latitude, from.longitude, to.latitude, to.longitude).nauticalMiles);
}
int planIndexOf(const Waypoint& w) {
  for (int i = 0; i < plan.count; i++)
    if (sameWaypoint(plan.points[i], w)) return i;
  return -1;
}
// After the plan is edited: the leg being flown keeps its waypoint, wherever that now is.
void planEdited() {
  if (leg.active && leg.planIndex >= 0) leg.planIndex = int8_t(planIndexOf(leg.to));
  storePlan();
}
void activateDirect() {
  if (!hasChosen) return;
  flyDirect(chosen, directTab == PlanList && planSelected >= 0 ? planSelected : planIndexOf(chosen));
  recentCount = rememberWaypoint(recents, recentCount, recentCapacity, chosen);
  storeRecents();
  page = Instrument;
}
// From the top of the plan. Sitting at the first waypoint, the leg to fly is the one that
// leaves it; anywhere else, the first thing to do is get to it.
void flyPlan() {
  if (!plan.count) return;
  bool atFirst = shown.place && roughNm(shown.placeLatitude, shown.placeLongitude, plan.points[0].latitude,
                                        plan.points[0].longitude) < 3;
  if (plan.count >= 2 && atFirst)
    flyPlanLeg(1);
  else
    flyDirect(plan.points[0], 0);
  page = Instrument;
}

// ---- Typing ---------------------------------------------------------------------------------
void searchKey(char c) {
  bool again = queryUsed;
  if (again) *query = 0;
  size_t length = strlen(query);
  if (length + 1 < sizeof(query) && !(c == ' ' && (!length || query[length - 1] == ' '))) {
    query[length] = c;
    query[length + 1] = 0;
  } else if (!again)
    return;
  runSearch();
}
void searchBackspace() {
  size_t length = strlen(query);
  if (length) query[length - 1] = 0;
  runSearch();
}
void directKey(int index) {
  char* v = editLongitude ? longitudeText : latitudeText;
  size_t length = strlen(v);
  if (index == 9) {  // The other hemisphere: south and west are stored negative.
    if (*v == '-')
      memmove(v, v + 1, length);
    else if (length < 10) {
      memmove(v + 1, v, length + 1);
      *v = '-';
    }
    replaceValue = false;
  } else {
    char c = "123456789?0."[index];
    if (replaceValue) {  // The first figure replaces what was there, and keeps its hemisphere.
      v[*v == '-' ? 1 : 0] = 0;
      length = strlen(v);
      replaceValue = false;
    }
    if (length < 10 && (c != '.' || !strchr(v, '.'))) {
      v[length] = c;
      v[length + 1] = 0;
    }
  }
  hasChosen = parseCoordinates(chosen);
}
// Backspace and Clear take figures away. The hemisphere is the N / S or E / W key's alone.
void directBackspace() {
  char* v = editLongitude ? longitudeText : latitudeText;
  size_t length = strlen(v);
  if (length > (*v == '-' ? 1u : 0u)) v[length - 1] = 0;
  replaceValue = false;
  hasChosen = parseCoordinates(chosen);
}
void directClear() {
  char* v = editLongitude ? longitudeText : latitudeText;
  v[*v == '-' ? 1 : 0] = 0;
  replaceValue = false;
  hasChosen = false;
}

// ---- Words and figures ----------------------------------------------------------------------
const char* waypointLine(const Waypoint& w) {
  return w.elevationFt == unknownElevation ? w.name : fmt("%s " DOT " %s ft", w.name, thousands(w.elevationFt));
}
inline const char* frequencyText(uint16_t khz) {
  return fmt("%u.%03u", 100 + khz / 1000, khz % 1000);
}
// "09L/27R" from the low end of a runway.
inline const char* runwayName(uint8_t packed) {
  unsigned number = packed & 63, side = packed >> 6;
  static const char* const sides[] = {"", "L", "R", "C"};
  static const char* const opposite[] = {"", "R", "L", "C"};
  return number ? fmt("%02u%s/%02u%s", number, sides[side], (number + 17) % 36 + 1, opposite[side]) : "";
}
inline const char* surfaceName(const navdata::Airport& a) {
  unsigned surface = (a.flags >> 2) & 3;
  bool lit = a.flags & 16;
  return surface == 1   ? (lit ? "Paved " DOT " lighted" : "Paved")
         : surface == 2 ? (lit ? "Unpaved " DOT " lighted" : "Unpaved")
         : surface == 3 ? "Water"
                        : (lit ? "Lighted" : DASH DASH);
}
// One word for a list row.
inline const char* surfaceWord(const navdata::Airport& a) {
  unsigned surface = (a.flags >> 2) & 3;
  return surface == 1 ? "Paved" : surface == 2 ? "Unpaved" : surface == 3 ? "Water" : "";
}
inline const char* milesText(float nm) {
  return fmt(nm < 100 ? "%.1f" : "%.0f", nm);
}
inline const char* distanceText(float nm) {
  return fmt("%s NM", milesText(nm));
}
// "12.3 NM · 274°", or less of it when less is known.
const char* fromHere(const LegNow& leg) {
  if (!leg.known) return DASH DASH;
  return isfinite(leg.bearing) ? fmt("%s " DOT " %s", distanceText(leg.nm), bearingText(leg.bearing)) : distanceText(leg.nm);
}
// Where the figures are measured from. A fix now is quiet; anything else says so.
const char* fromWords(uint16_t& colour, bool brief = false) {
  colour = faint;
  if (!shown.place) return brief ? "" : "NO POSITION";
  if (shown.placeSource == PositionSource::Gps) return brief ? "" : "FROM HERE";
  colour = shown.placeSource == PositionSource::Last ? dim : amber;
  return shown.placeSource == PositionSource::Last            ? (brief ? "LAST POSITION" : "FROM LAST POSITION")
         : shown.placeSource == PositionSource::DeadReckoning ? (brief ? "DR POSITION" : "FROM DR POSITION")
                                                              : (brief ? "OLD POSITION" : "FROM OLD POSITION");
}

// ---- Icons of this page ---------------------------------------------------------------------
inline void iconSearch(int x, int y, uint16_t c) {
  circle(x - 2, y - 2, 6, c, opaque, .9f);
  stroke(x + 2.6f, y + 2.6f, x + 8, y + 8, 1, c);
}
// A route: three waypoints and the legs between them.
inline void iconRoute(int x, int y, uint16_t c) {
  stroke(x - 9, y + 6, x - 1, y - 5, .8f, c);
  stroke(x - 1, y - 5, x + 9, y + 2, .8f, c);
  circle(x - 9, y + 6, 2.6f, c);
  circle(x - 1, y - 5, 2.6f, c);
  circle(x + 9, y + 2, 2.6f, c);
}
// An arrow up the list (direction -1) or down it (1).
inline void iconMove(int x, int y, int direction, uint16_t c) {
  float tip = y + 7.f * direction, back = y - 7.f * direction, barb = tip - 5.f * direction;
  stroke(x, back, x, tip, 1, c);
  stroke(x, tip, x - 5, barb, 1, c);
  stroke(x, tip, x + 5, barb, 1, c);
}
// Small dial with an arrow: where the waypoint is from the nose (or from north without a track).
void bearingDial(int x, int y, const LegNow& leg, uint16_t c) {
  circle(x, y, 17, white, 4, .8f);
  float angle = isfinite(leg.turn) ? leg.turn : isfinite(leg.bearing) ? north.shown(leg.bearing) : NAN;
  if (!isfinite(angle)) return;
  float a = angle * 0.0174532925f, s = sinf(a), k = cosf(a);
  const float arrow[] = {x + 11 * s,         y - 11 * k,          x - 8 * s + 6 * k, y + 8 * k + 6 * s,
                         x - 3 * s,          y + 3 * k,           x - 8 * s - 6 * k, y + 8 * k - 6 * s};
  const float left[] = {arrow[0], arrow[1], arrow[2], arrow[3], arrow[4], arrow[5]};
  const float right[] = {arrow[0], arrow[1], arrow[4], arrow[5], arrow[6], arrow[7]};
  polygon(left, 3, c);
  polygon(right, 3, c);
}

// ---- Layout ---------------------------------------------------------------------------------
// One grid (PanelUi.h). Under the head, the ways to find a place are a row of cells over the list,
// the list's rows are divided by hairlines with its page keys in a column at its right edge, and
// right of the line down the page is the selected place, with what to do with it in the cells at
// its foot. While a place is typed both columns are short and the keyboard is the lower half.
constexpr int directSplit = 500, directListX = 0, directListW = directSplit, directCardX = directSplit + 1,
              directCardW = W - directCardX, directTabsH = 46, directTop = headH, directListTop = headH + directTabsH,
              directBottom = H, directShortBottom = 255, directRowRight = directSplit - pagerW - 14, directMidColumn = 332,
              directInk0 = directCardX + 16, directInk1 = W - 16, directKeysTop = directShortBottom, directKeyPitch = 56,
              directCaptionH = 20, directRowsTop = directListTop + directCaptionH, directRowPitch = 73, directResultPitch = 54,
              directCardKeys = H - 52, directCardKeysAbove = directCardKeys - 51, directShortKeys = directShortBottom - 51;
static_assert(directKeysTop + 4 * directKeyPitch + 1 == H, "the keyboard's four rows end at the foot of the screen");
constexpr uint16_t directSelected = selectedFill;
// How wide the list's rows are: up to its page keys when it has more than a page.
int directRowW = directSplit;

// A key of the keyboard's grid: its cells run the whole width and share their edges.
constexpr int keyCellW = W / 10;
void keyCell(int column, int row, int columns, const char* name, Action action, int arg = 0, KeyStyle style = Plain,
             bool repeat = false, const Font& font = b20, int cellW = keyCellW) {
  int x = column * cellW, y = directKeysTop + row * directKeyPitch, w = columns * cellW + 1, h = directKeyPitch + 1;
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  key(x, y, w, h, name, action, arg, style, repeat, font);
}
inline void keyCellMid(int column, int row, int columns, int& x, int& y, int cellW = keyCellW) {
  x = column * cellW + columns * cellW / 2;
  y = directKeysTop + row * directKeyPitch + directKeyPitch / 2;
}
// The letters and figures, four rows of ten. The cells left over (the end of the third row, the
// last three of the fourth) are the page's own.
void letterKeys(Action type) {
  static const char* const rowsOfKeys[] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
  for (int r = 0; r < 4; r++)
    for (int i = 0; rowsOfKeys[r][i]; i++) {
      char name[2] = {rowsOfKeys[r][i], 0};
      keyCell(i, r, 1, name, type, name[0]);
    }
}

// The magenta key of a card: the direct-to symbol, and the words for what it will do.
void flyKey(int x, int y, int w, int h, const char* name, Action action, bool enabled = true) {
  key(x, y, w, h, "", action, 0, enabled ? Primary : Disabled);
  uint16_t c = enabled ? night : faint;
  int left = x + (w - textWidth(b15s, name) - 36) / 2;
  iconDirect(left + 13, y + h / 2, c);
  textMid(b15s, left + 36, y + h / 2, name, c);
}
// "Add to plan" and "Fly direct", side by side: the cells at the foot of a place's column.
void waypointKeys(int y) {
  constexpr int x = directSplit, add = 118;
  bool last = plan.count && hasChosen && sameWaypoint(plan.points[plan.count - 1], chosen);
  const char* name = last ? fmt("In plan " DOT " %u", plan.count) : plan.count >= planCapacity ? "Plan full" : "Add to plan";
  key(x, y, add + 1, 52, name, AddToPlan, 0, !hasChosen || last || plan.count >= planCapacity ? Disabled : Plain, false, b13s);
  flyKey(x + add, y, W - x - add, 52, "Fly direct", DirectActivate, hasChosen);
}
// Simulator only: put the aircraft over the chosen waypoint, top right of its column, or for an
// airport somewhere within 5 NM of it, headed for it. Drawn as the simulator's own marks are, the SIM chip's: words
// in ice on dark glass edged in ice, with SIM under them, so they are not taken for keys of the page that act on a
// flight.
void simKey(int x, int y, int w, int h, const char* name, Action action) {
  fill(x, y, w, h, night);
  box(x, y, w, h, ice, 20, 1);
  textMid(b13s, x + w / 2, y + h / 2, name, ice, Centre);
  target(x, y, w, h, action);
}
void jumpKey() {
  if (live || !hasChosen) return;
  constexpr int w = 68, h = 36, y = directTop + 12;
  bool near = chosen.kind == AirportPoint;
  int left = directInk1 - w - (near ? w - 1 : 0);
  if (near) simKey(left, y, w, h, "Near", StartNear);
  simKey(directInk1 - w, y, w, h, "Jump", JumpTo);
  // SIM under the keys, centred: beside them it would meet a long head ("WAYPOINT 1 OF 3") on the card's top line,
  // and the ident below ends well left of them.
  label((left + directInk1) / 2, directTop + 62, "SIM", ice, Centre);
}
// The two figures a choice turns on: how far and which way, and how long.
void legFigures(const LegNow& there, int y) {
  constexpr int l = directInk0, r = directInk1;
  uint16_t fromColour;
  const char* from = fromWords(fromColour);
  if (there.known) {
    int end = text(k22, l, y, milesText(there.nm), ink);
    end = text(b12, end + 4, y, "NM", dim, Left, 1);
    if (isfinite(there.bearing)) text(k22, end + 14, y, bearingText(there.bearing), ink);
  } else
    text(k22, l, y, DASH " " DASH, faint);
  label(l, y + 19, from, fromColour);
  char duration[12];
  formatDuration(duration, sizeof(duration), there.eteMin);
  bool timed = isfinite(there.eteMin);
  text(k22, r, y, timed ? duration : DASH " " DASH, timed ? ink : faint, Right);
  if (timed && shown.clock) {
    char arrival[8];
    formatArrival(arrival, sizeof(arrival), shown.hour, shown.minute, shown.second, there.eteMin);
    label(r, y + 19, fmt("ETA %sZ", arrival), dim, Right);
  } else
    label(r, y + 19, "ETE", faint, Right);
}
// What the database knows about the place, as rows down its card. Returns the next row's y.
int placeRows(const Waypoint& w, int y) {
  constexpr int l = directInk0, r = directInk1;
  int pitch = 29;
  auto row = [&](const char* name, const char* value, uint16_t c = ink) {
    dataRow(l, r, y, name, value, c);
    y += pitch;
  };
  int airport = findAirport(w);
  if (airport >= 0) {
    const navdata::Airport& a = navdata::airports[airport];
    if (a.runwayHundredsFt) {
      const char* name = runwayName(a.runway);
      // Too short for this aircraft, it is amber, and the landing distance that field asks for is
      // under it. Five rows sit a little closer so the glide line keeps its place.
      float need = landingNeedFt(a);
      bool enough = runwayLongEnough(a);
      if (!enough && a.commKhz && a.weatherKhz) pitch = 26;
      row("Longest runway", *name ? fmt("%s " DOT " %s ft", name, thousands(a.runwayHundredsFt * 100L))
                                  : fmt("%s ft", thousands(a.runwayHundredsFt * 100L)),
          enough || !isfinite(need) ? ink : amber);
      if (!enough)
        row("Landing distance", isfinite(need) ? fmt("%s ft", thousands(long(ceilf(need / 10)) * 10)) : "Not known",
            isfinite(need) ? amber : dim);
      row("Surface", surfaceName(a));
    } else
      row("Longest runway", "Not in the database", dim);
    if (a.commKhz) row(a.flags & 32 ? "Tower" : "CTAF", frequencyText(a.commKhz));
    if (a.weatherKhz) row("Weather", frequencyText(a.weatherKhz));
  } else if (w.kind == NavaidPoint) {
    // The frequency rides with the database record. A stored waypoint keeps only its name.
    for (unsigned i = 0; i < navdata::navaidCount; i++) {
      const navdata::Navaid& n = navdata::navaids[i];
      if (strcmp(n.ident, w.ident) || fabs(n.latitude - w.latitude) > .01 || fabs(n.longitude - w.longitude) > .01) continue;
      row("Frequency", n.kind == 0 ? fmt("%u kHz", n.frequency) : fmt("%u.%02u MHz", n.frequency / 100, n.frequency % 100));
      break;
    }
  }
  return y;
}
// Whether a glide reaches it, on its own line above the keys. Declaring a glide is the GLIDE
// key's on the bar, so the card only reports.
void glideLine(const Waypoint& w, const LegNow& there, int y) {
  if (w.kind != AirportPoint && !isfinite(there.glideFt)) return;
  text(b13, directInk0, y, "Engine-out glide", dim);
  if (!isfinite(there.glideFt))
    text(b15s, directInk1, y, DASH DASH, dim, Right);
  else if (there.glideFt >= 0)
    text(b15s, directInk1, y, fmt("Reaches, %s ft spare", thousands(lroundf(there.glideFt / 10) * 10)), good, Right);
  else
    text(b15s, directInk1, y, fmt("Short by %s ft", thousands(lroundf(-there.glideFt / 10) * 10)), dim, Right);
}
// What kind of place it is, in the small capitals at the head of its card.
const char* kindWords(const Waypoint& w) {
  return w.kind == AirportPoint ? "AIRPORT" : w.kind == NavaidPoint ? "NAVAID" : w.kind == FixPoint ? "WAYPOINT" : "COORDINATES";
}
// The head of a place's card: what it is, its ident and its name. Magenta is the place being
// flown to, and nothing else.
void placeHead(const Waypoint& w, const char* words, uint16_t wordsColour) {
  bool flown = leg.active && sameWaypoint(w, leg.to);
  label(directInk0, directTop + 26, words, wordsColour);
  text(k29, directInk0, directTop + 62, w.ident, flown ? navInk : ink);
  {
    Clip name(directInk0, directTop + 68, directInk1 - directInk0, 24);
    text(b13, directInk0, directTop + 84, waypointLine(w), dim);
  }
  rule(directInk0, directInk1, directTop + 97);
}
// The selected place, down the right of the page: what it is, the leg to it, what is known of it,
// and the two things to do with it.
void drawPlaceCard() {
  if (!hasChosen) {
    label(directInk0, directTop + 26, "DIRECT TO");
    text(b15, directInk0, directTop + 62, "Choose a place.", dim);
    waypointKeys(directCardKeys);
    return;
  }
  bool flown = leg.active && sameWaypoint(chosen, leg.to);
  LegNow there = legTo(chosen);
  placeHead(chosen, flown ? "DESTINATION" : kindWords(chosen), flown ? navInk : dim);
  jumpKey();
  legFigures(there, directTop + 130);
  rule(directInk0, directInk1, directTop + 162);
  placeRows(chosen, directTop + 186);
  glideLine(chosen, there, directCardKeys - 20);
  waypointKeys(directCardKeys);
}
// The same in the short column over the keyboard: the leg and the runway on a line each.
void drawPlaceCardShort(const char* prompt) {
  constexpr int l = directInk0, r = directInk1;
  if (hasChosen) {
    bool flown = leg.active && sameWaypoint(chosen, leg.to);
    LegNow there = legTo(chosen);
    text(k29, l, directTop + 42, chosen.ident, flown ? navInk : ink);
    {
      Clip name(l, directTop + 48, r - l, 24);
      text(b13, l, directTop + 64, waypointLine(chosen), dim);
    }
    jumpKey();
    char duration[12];
    formatDuration(duration, sizeof(duration), there.eteMin);
    int end = text(b13s, l, directTop + 92, isfinite(there.eteMin) ? fmt("%s " DOT " %s", fromHere(there), duration) : fromHere(there),
                   there.known ? ink : faint);
    uint16_t fromColour;
    const char* from = fromWords(fromColour, true);
    if (*from && end + 12 + textWidth(b12, from, 1.3f) <= r) label(r, directTop + 92, from, fromColour, Right);
    int airport = findAirport(chosen);
    if (airport >= 0) {
      const navdata::Airport& a = navdata::airports[airport];
      const char* runway = a.runwayHundredsFt ? fmt("Runway %s ft", thousands(a.runwayHundredsFt * 100L)) : "Runway unknown";
      bool shortRunway = a.runwayHundredsFt && isfinite(landingNeedFt(a)) && !runwayLongEnough(a);
      int runwayEnd = text(b13, l, directTop + 114, runway, shortRunway ? amber : dim);
      if (a.commKhz)
        text(b13, runwayEnd, directTop + 114, fmt(" " DOT " %s %s", a.flags & 32 ? "Twr" : "CTAF", frequencyText(a.commKhz)), dim);
    }
  } else {
    label(l, directTop + 26, "DIRECT TO");
    text(b15, l, directTop + 62, prompt, dim);
  }
  waypointKeys(directShortKeys);
}

// ---- Lists ----------------------------------------------------------------------------------
// The page keys, a column at the right edge of the list they move (listPager, PanelUi.h).
void drawPager(int top, int bottom, unsigned pages) {
  listPager(directSplit - pagerW, top, bottom, directPage, pages, DirectPage);
}
// A place in a list: where it is from the nose, its ident and name, its longest runway, and
// how far and which way. Enough to choose between places; the rest is in its column.
void placeRow(int y, const Waypoint& w, bool selected, int arg) {
  target(directListX, y, directRowW, directRowPitch, DirectRow, arg);
  if (!rowsVisible(y, y + directRowPitch)) return;
  LegNow there = legTo(w);
  bool flown = leg.active && sameWaypoint(w, leg.to);
  rowGround(directListX, y, directRowW, directRowPitch - 1, selected);
  bearingDial(38, y + 36, there, flown ? navInk : ink);
  int identEnd = text(k22, 70, y + 31, w.ident, flown ? navInk : ink);
  if (there.glideFt >= 0) label(identEnd + 10, y + 30, "GLIDE", good);
  int nameEnd = directRowRight;
  int airport = findAirport(w);
  if (airport >= 0) {
    const navdata::Airport& a = navdata::airports[airport];
    if (a.runwayHundredsFt) {
      // A runway long enough for the aircraft reads in ink. One that is not steps back.
      text(b15s, directMidColumn, y + 30, fmt("%s ft", thousands(a.runwayHundredsFt * 100L)),
           runwayLongEnough(a) ? ink : dim, Right);
      const char* surface = surfaceWord(a);
      text(b13, directMidColumn, y + 54, surface, dim, Right);
      nameEnd = directMidColumn - textWidth(b13, surface) - 14;
    } else
      text(b15s, directMidColumn, y + 30, DASH " " DASH, faint, Right);
  }
  if (there.known) {
    int unit = directRowRight - textWidth(b12, "NM", 1);
    text(b12, unit, y + 31, "NM", dim, Left, 1);
    text(k22, unit - 5, y + 31, milesText(there.nm), ink, Right);
    if (isfinite(there.bearing)) {
      const char* bearing = bearingText(there.bearing);
      text(b13, directRowRight, y + 54, bearing, dim, Right);
      if (airport < 0) nameEnd = directRowRight - textWidth(b13, bearing) - 14;
    }
  }
  Clip name(70, y + 38, nameEnd - 70, 26);
  text(b13, 70, y + 54, w.name, dim);
}
// A plan row: its place in the plan, the distance so far, and the leg that reaches it with its course.
void planRow(int y, unsigned index, bool selected, int arg) {
  target(directListX, y, directRowW, directRowPitch, DirectRow, arg);
  if (!rowsVisible(y, y + directRowPitch)) return;
  const Waypoint& w = plan.points[index];
  bool flying = leg.active && leg.planIndex == int(index);
  rowGround(directListX, y, directRowW, directRowPitch - 1, selected);
  if (flying) {
    circle(38, y + 36, 17, navInk, 6);
    iconArrow(38, y + 36, navInk, 7);
  } else {
    circle(38, y + 36, 17, white, 4, .8f);
    textMid(k17, 38, y + 36, fmt("%u", index + 1), dim, Centre);
  }
  text(k22, 70, y + 31, w.ident, flying ? navInk : ink);
  int nameEnd = directRowRight;
  if (index) {
    float soFar = 0;
    for (unsigned i = 1; i <= index; i++) soFar += plan.legNm(i);
    text(b15s, directMidColumn, y + 30, distanceText(soFar), ink, Right);
    int unit = directRowRight - textWidth(b12, "NM", 1);
    text(b12, unit, y + 31, "NM", dim, Left, 1);
    text(k22, unit - 5, y + 31, milesText(plan.legNm(index)), ink, Right);
    DirectLeg d = directLeg(plan.points[index - 1].latitude, plan.points[index - 1].longitude, w.latitude, w.longitude);
    if (isfinite(d.trueBearing)) {
      const char* course = bearingText(float(d.trueBearing));
      nameEnd = directRowRight - textWidth(b13, course) - 14;
      text(b13, directRowRight, y + 54, course, dim, Right);
    }
  } else
    text(b13, directRowRight, y + 31, "Start", dim, Right);
  Clip name(70, y + 38, nameEnd - 70, 26);
  text(b13, 70, y + 54, waypointLine(w), dim);
}
// The plan's own column: the whole route with what to do with it, or the selected waypoint with
// the keys that move it.
void drawPlanCard() {
  constexpr int l = directInk0, r = directInk1, x0 = directSplit, w = W - directSplit;
  if (planSelected >= 0 && hasChosen) {
    LegNow there = legTo(chosen);
    placeHead(chosen, fmt("WAYPOINT %d OF %u", planSelected + 1, plan.count), dim);
    jumpKey();
    legFigures(there, directTop + 130);
    rule(l, r, directTop + 162);
    if (planSelected > 0) {
      const Waypoint& from = plan.points[planSelected - 1];
      DirectLeg d = directLeg(from.latitude, from.longitude, chosen.latitude, chosen.longitude);
      dataRow(l, r, directTop + 186, fmt("Leg from %s", from.ident),
              isfinite(d.trueBearing) ? fmt("%s " DOT " %s", distanceText(float(d.nauticalMiles)), bearingText(float(d.trueBearing)))
                                      : distanceText(float(d.nauticalMiles)));
    }
    // Up and down the list as it is drawn, and out of it.
    bool up = planSelected > 0, down = planSelected + 1 < plan.count;
    constexpr int y = directCardKeysAbove, middle = y + 26;
    key(x0, y, 81, 52, "", PlanMove, 0, up ? Plain : Disabled);
    iconMove(x0 + 40, middle, -1, up ? ink : faint);
    key(x0 + 80, y, 81, 52, "", PlanMove, 1, down ? Plain : Disabled);
    iconMove(x0 + 120, middle, 1, down ? ink : faint);
    key(x0 + 160, y, w - 160, 52, "Remove", PlanRemove, 0, Plain, false, b13s);
    flyKey(x0, directCardKeys, w, 52, "Fly direct", DirectActivate);
    return;
  }
  label(l, directTop + 26, "FLIGHT PLAN");
  bool full = plan.count >= planCapacity;
  if (!plan.count) {
    text(b15, l, directTop + 62, "Up to twelve waypoints,", dim);
    text(b15, l, directTop + 82, "flown in order.", dim);
    key(x0, directCardKeys, w, 52, "Add waypoint", DirectTab, SearchList);
    return;
  }
  text(k29, l, directTop + 62, fmt("%s " DASH " %s", plan.points[0].ident, plan.points[plan.count - 1].ident), ink);
  text(b13, l, directTop + 84, fmt("%u waypoint%s", plan.count, plan.count == 1 ? "" : "s"), dim);
  rule(l, r, directTop + 97);
  // The whole route: how far, and how long at the speed over the ground now.
  bool moving = shown.gs && shown.gsKt >= 20;
  float total = plan.totalNm();
  int end = text(k22, l, directTop + 130, milesText(total), ink);
  text(b12, end + 4, directTop + 130, "NM", dim, Left, 1);
  label(l, directTop + 149, "DISTANCE", faint);
  char duration[12];
  formatDuration(duration, sizeof(duration), moving ? total / shown.gsKt * 60 : NAN);
  text(k22, r, directTop + 130, moving ? duration : DASH " " DASH, moving ? ink : faint, Right);
  label(r, directTop + 149, moving ? fmt("AT %ld KT", lroundf(shown.gsKt)) : "TIME", faint, Right);
  rule(l, r, directTop + 162);
  if (navStorageError) {
    text(b13, l, directTop + 190, "Storage unavailable.", amber);
    text(b13, l, directTop + 208, "Kept until power-off.", amber);
  }
  key(x0, directCardKeysAbove, 119, 52, confirmPlanClear ? "Confirm clear" : "Clear plan", PlanClear, 0,
      confirmPlanClear ? Danger : Plain, false, b13s);
  key(x0 + 118, directCardKeysAbove, w - 118, 52, full ? "Plan full" : "Add waypoint", DirectTab, SearchList, full ? Disabled : Plain,
      false, b13s);
  flyKey(x0, directCardKeys, w, 52, "Fly plan", PlanFly);
}
// Nearest, Recent or the plan: five rows to a page.
void drawList() {
  unsigned rows = directRows(), perPage = rowsPerPage(), pages = (rows + perPage - 1) / perPage;
  if (directPage >= int(pages)) directPage = pages ? int(pages) - 1 : 0;
  directRowW = pages > 1 ? directSplit - pagerW : directSplit;
  bool planning = directTab == PlanList;
  vline(directSplit, directListTop, directBottom);
  if (!rows) {
    const char* none = directTab == RecentList ? "No recent waypoints yet."
                       : planning              ? "The flight plan is empty."
                                               : "No GPS position yet.";
    const char* more = planning                  ? "Add waypoints, then fly them in order."
                       : directTab == RecentList ? "Waypoints you fly to are kept here."
                                                 : "Search finds any place without one.";
    text(b15, directListW / 2, 258, none, dim, Centre);
    text(b13, directListW / 2, 282, more, faint, Centre);
  } else {
    // Quiet captions over the columns. A position that is not a fix now is named on the left.
    constexpr int caption = directListTop + 15;
    uint16_t fromColour;
    const char* from = planning ? "" : fromWords(fromColour, true);
    if (*from) label(16, caption, fmt("FROM %s", from), fromColour);
    label(directMidColumn, caption, planning ? "TOTAL" : "RUNWAY", faint, Right);
    label(directRowRight, caption, planning ? "LEG" : "DISTANCE", faint, Right);
    hline(0, directSplit, directRowsTop - 1);
    for (unsigned r = 0; r < perPage; r++) {
      unsigned index = directPage * perPage + r;
      if (index >= rows) break;
      int y = directRowsTop + r * directRowPitch;
      if (planning)
        planRow(y, index, int(index) == planSelected, r);
      else {
        Waypoint w = directRow(index);
        placeRow(y, w, hasChosen && sameWaypoint(w, chosen), r);
      }
    }
    drawPager(directRowsTop - 1, directBottom, pages);
  }
  if (planning)
    drawPlanCard();
  else
    drawPlaceCard();
}

// ---- Typing a place -------------------------------------------------------------------------
// A match under the search field: ident, name, and how far and which way.
void resultRow(int y, const Waypoint& w, bool selected, int arg) {
  constexpr int pitch = directResultPitch;
  target(directListX, y, directRowW, pitch, DirectRow, arg);
  if (!rowsVisible(y, y + pitch)) return;
  LegNow there = legTo(w);
  bool flown = leg.active && sameWaypoint(w, leg.to);
  rowGround(directListX, y, directRowW, pitch - 1, selected);
  int identEnd = text(k22, 18, y + 34, w.ident, flown ? navInk : ink);
  int nameEnd = directRowRight;
  if (there.known) {
    const char* distance = distanceText(there.nm);
    text(b15s, directRowRight, y + 24, distance, ink, Right);
    nameEnd = directRowRight - textWidth(b15s, distance) - 14;
    if (isfinite(there.bearing)) text(b13, directRowRight, y + 43, bearingText(there.bearing), dim, Right);
  }
  int nameX = identEnd + 14 > 110 ? identEnd + 14 : 110;
  Clip name(nameX, y + 16, nameEnd - nameX, 26);
  text(b13, nameX, y + 33, w.name, dim);
}
// The keyboard: four rows of ten cells across the whole width, a thumb's width between centres.
// Clear is the cross in the field; the last key swaps the letters for the coordinate keypad.
void drawKeyboard() {
  letterKeys(SearchKey);
  keyCell(9, 2, 1, "", SearchBackspace, 0, Plain, true);
  int x, y;
  keyCellMid(9, 2, 1, x, y);
  iconBackspace(x, y, ink);
  keyCell(7, 3, 2, "Space", SearchKey, ' ', Plain, false, b13s);
  keyCell(9, 3, 1, "Lat / Lon", DirectTab, CoordinateEntry, Plain, false, b13s);
}
// Search: what it finds as it is typed, the best match selected, and the keyboard.
void drawSearch() {
  unsigned rows = directRows(), perPage = rowsPerPage(), pages = (rows + perPage - 1) / perPage;
  if (directPage >= int(pages)) directPage = pages ? int(pages) - 1 : 0;
  directRowW = pages > 1 ? directSplit - pagerW : directSplit;
  vline(directSplit, directListTop, directShortBottom);
  if (!rows) {
    int cx = directListW / 2;
    text(b15, cx, 164, *query ? "Nothing matches." : "Airports, navaids and waypoints.", dim, Centre);
    text(b13, cx, 188, *query ? "Try fewer letters, or part of the name." : "YYZ finds CYYZ. Three letters search names.", faint, Centre);
  }
  for (unsigned r = 0; r < perPage; r++) {
    unsigned index = directPage * perPage + r;
    if (index >= rows) break;
    Waypoint w = directRow(index);
    resultRow(directListTop + r * directResultPitch, w, hasChosen && sameWaypoint(w, chosen), r);
  }
  drawPager(directListTop - 1, directShortBottom + 1, pages);
  drawPlaceCardShort("Type an ident or a name.");
  drawKeyboard();
}
// Coordinates: two fields in decimal degrees and a keypad with keys a hand's width across. The
// hemisphere is a letter and its own key, never a sign to remember.
void drawCoordinates() {
  constexpr int top = directListTop, fieldW = directSplit / 2, fieldH = 76;
  vline(directSplit, directListTop, directShortBottom);
  for (int i = 0; i < 2; i++) {
    bool active = editLongitude == bool(i);
    int x = i * fieldW;
    const char* value = i ? longitudeText : latitudeText;
    bool negative = *value == '-';
    const char* figures = value + negative;
    if (active) {
      fill(x, top, fieldW, fieldH, directSelected);
      fill(x, top + fieldH - 2, fieldW, 2, ice);
    }
    label(x + 16, top + 26, i ? "LONGITUDE" : "LATITUDE", active ? ice : dim);
    const char* hemisphere = i ? (negative ? "W" : "E") : (negative ? "S" : "N");
    int unit = x + fieldW - 56 - textWidth(k22, hemisphere);
    text(k22, unit, top + 60, hemisphere, *figures ? dim : faint);
    text(k22, unit - 8, top + 60, *figures ? fmt("%s" DEG, figures) : DASH " " DASH, *figures ? ink : faint, Right);
    target(x, top, fieldW, fieldH, DirectField, i);
    if (active && *figures) {  // The cross clears the field it is in.
      iconCross(x + fieldW - 26, top + fieldH / 2, dim);
      target(x + fieldW - 52, top, 52, fieldH, DirectClear);
    }
  }
  vline(fieldW, top, top + fieldH);
  hline(0, directSplit, top + fieldH);
  bool typed = latitudeText[*latitudeText == '-'] && longitudeText[*longitudeText == '-'];
  text(b13, 16, top + fieldH + 28, typed && !hasChosen ? "Not a position: latitude to 90" DEG ", longitude to 180" DEG "." : "Decimal degrees.",
       typed && !hasChosen ? amber : faint);
  drawPlaceCardShort("Type a position.");

  // Four columns: the figures, and beside them what acts on the field.
  constexpr int cell = W / 4;
  static const char* const figures[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9"};
  for (int i = 0; i < 9; i++) keyCell(i % 3, i / 3, 1, figures[i], DirectKey, i, Plain, false, b20, cell);
  keyCell(0, 3, 2, "0", DirectKey, 10, Plain, false, b20, cell);
  keyCell(2, 3, 1, ".", DirectKey, 11, Plain, false, b20, cell);
  keyCell(3, 0, 1, "", DirectBackspace, 0, Plain, true, b20, cell);
  int x, y;
  keyCellMid(3, 0, 1, x, y, cell);
  iconBackspace(x, y, ink);
  keyCell(3, 1, 1, editLongitude ? "E / W" : "N / S", DirectKey, 9, Plain, false, b15s, cell);
  keyCell(3, 2, 1, "Next", DirectField, !editLongitude, Plain, false, b15s, cell);
  keyCell(3, 3, 1, "ABC", DirectTab, SearchList, Plain, false, b15s, cell);
}

// ---- The page -------------------------------------------------------------------------------
// The head is the same in every state: what is flown now, End route while something is, and Close
// in the corner, as on every page. End route throws the route away, so it asks twice, as Clear
// plan does. Under it the ways to find a place, one row of cells over the list: the search field,
// Nearest, Recent and the plan, the open one lit.
constexpr int directFieldW = 236, directTabW = 88, directNearestX = directFieldW, directRecentX = directNearestX + directTabW,
              directPlanX = directRecentX + directTabW, directEndW = 116, directEndX = closeX - directEndW,
              directTabsMid = headH + directTabsH / 2;
static_assert(directPlanX + directTabW == directSplit, "the row of ways to find a place ends at the line down the page");
void drawDirectBar() {
  const char* about = "Choose where to fly";
  if (leg.active) {
    LegNow there = legTo(leg.to);
    about = there.known ? fmt("Flying to %s " DOT " %s", leg.to.ident, distanceText(there.nm)) : fmt("Flying to %s", leg.to.ident);
  }
  pageHead("DIRECT-TO", about, CloseDirect, leg.active ? directEndX : closeX, leg.active ? navInk : dim);
  if (leg.active)
    headKey(closeX, directEndW, confirmEndRoute ? "Confirm end" : "End route", EndRoute, 0, confirmEndRoute ? Danger : Plain);

  constexpr int y = headH, h = directTabsH, mid = directTabsMid;
  bool typing = directTyping();
  fill(0, y, directFieldW + 1, h, typing ? directSelected : keyFill);
  edge(0, y, directFieldW + 1, h, white);
  if (typing) fill(1, y + h - 3, directFieldW - 1, 2, ice);
  iconSearch(24, mid, typing ? ice : dim);
  if (directTab == SearchList) {
    bool blink = (frameNow / 500) & 1;
    if (*query) {
      int end = textMid(k22, 46, mid, query, queryUsed ? dim : ink);
      if (blink && !queryUsed) fill(end + 3, mid - 10, 2, 20, ice);
      // How many it found, when the query leaves room for the words.
      const char* found = hitCount == hitCapacity ? fmt("%u or more", hitCount) : fmt("%u found", hitCount);
      if (hitCount && end + 14 < 190 - textWidth(b13, found)) textMid(b13, 190, mid, found, dim, Right);
      iconCross(214, mid, dim);
      target(192, y, directFieldW - 192, h, SearchClear);
    } else {
      if (blink) fill(46, mid - 10, 2, 20, ice);
      textMid(b15, 56, mid, "Ident or name", faint);
    }
  } else {
    if (directTab == CoordinateEntry)
      textMid(b15s, 46, mid, "Lat / Lon", ice);
    else
      textMid(b15, 46, mid, "Ident or name", dim);
    target(0, y, directFieldW, h, DirectTab, SearchList);
  }
  key(directNearestX, y, directTabW + 1, h, "Nearest", DirectTab, NearestList, directTab == NearestList ? Selected : Plain);
  key(directRecentX, y, directTabW + 1, h, "Recent", DirectTab, RecentList, directTab == RecentList ? Selected : Plain);
  bool planning = directTab == PlanList;
  key(directPlanX, y, directTabW + 1, h, "", DirectTab, PlanList, planning ? Selected : Plain);
  const char* name = plan.count ? fmt("Plan " DOT " %u", plan.count) : "Plan";
  int left = directPlanX + (directTabW - 24 - textWidth(b15s, name)) / 2;
  iconRoute(left + 8, mid, planning ? ice : dim);
  textMid(b15s, left + 24, mid, name, planning ? ice : ink);
}
void drawDirect() {
  targetCount = 0;
  backdrop();
  drawDirectBar();
  if (directTab == SearchList)
    drawSearch();
  else if (directTab == CoordinateEntry)
    drawCoordinates();
  else
    drawList();
}
