#pragma once
// Direct-to and the flight plan, laid out as the three things a pilot does there.
//   Find a place: one search field, with the nearest places and the recent ones beside it, each
//     narrowed to the kinds wanted (aerodromes, navaids, fixes, typed positions), as a list or as
//     a map. Typed coordinates are a second keypad of the same field.
//   Act on it: the card of the selected place, with what the database knows of it and one magenta
//     key, Fly direct.
//   Manage the plan: its own list or map, with its own keys.
// Every place carries the chart's mark for its kind, in the list, the search and the map, so an
// aerodrome is never taken for the VOR of the same name.
// Figures are from the GPS position, or from the last one remembered and marked as such.

enum DirectList { NearestList, SearchList, RecentList, CoordinateEntry, PlanList };
int directTab = NearestList, directPage = 0;
constexpr unsigned nearbyCapacity = 30, hitCapacity = 18;
SearchHit nearby[nearbyCapacity];  // The nearest places of the kinds Nearest shows (nearestPlaces).
unsigned nearbyCount = 0;
uint32_t nearbyAt = 0;
SearchHit hits[hitCapacity];
unsigned hitCount = 0;
char query[11] = "";
bool queryUsed = false;  // The typed text went into the plan: the next key starts a new search.
Waypoint chosen{};
bool hasChosen = false;
int planSelected = -1;  // The plan waypoint being edited, or -1.
// Where the next waypoint added goes in the plan: before this one, after Insert; -1 at its end.
int planInsertAt = -1;
bool confirmPlanClear = false, confirmEndRoute = false, navStorageError = false;
char latitudeText[12] = "", longitudeText[12] = "";
bool editLongitude = false, replaceValue = true;
// The kinds each list shows. Nearest starts with the aerodromes alone, what "nearest" means when it matters;
// Recent with everything, since what was flown to is what is wanted again. Kept until power-off.
uint8_t nearestShow = ShowAirports, recentShow = ShowEverything;
uint8_t nearbyShown = 0;  // What `nearby` was gathered for.
bool directMapShown = false;  // The lists as a map, Nearest, Recent and the plan alike.

// The keyboard takes the lower half while a place is typed.
inline bool directTyping() {
  return directTab == SearchList || directTab == CoordinateEntry;
}
inline bool directMapOpen() {
  return directMapShown && !directTyping();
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
  nearbyShown = nearestShow;
  nearbyCount = shown.place ? nearestPlaces(shown.placeLatitude, shown.placeLongitude, nearestShow, nearby, nearbyCapacity) : 0;
}
// The recent places of the kinds Recent shows, by their place in the whole list.
unsigned recentShownCount() {
  unsigned n = 0;
  for (unsigned i = 0; i < recentCount; i++) n += kindShown(recentShow, recents[i].kind);
  return n;
}
const Waypoint& recentShownAt(unsigned index) {
  for (unsigned i = 0; i < recentCount; i++)
    if (kindShown(recentShow, recents[i].kind) && !index--) return recents[i];
  return recents[0];
}
// What a list opens with selected, so the card beside it is never empty without a reason. The
// waypoint being flown to comes first: direct-to again is then one tap. With nothing flown, the
// nearest list selects the nearest runway a landplane can use, when it is on the first page, and
// with the aerodromes not shown, the nearest place.
void chooseDefault() {
  planSelected = -1;
  if ((hasChosen = leg.active)) {
    chosen = leg.to;
    return;
  }
  if (directTab != NearestList) return;
  for (unsigned i = 0; i < nearbyCount && i < 5; i++)
    if (nearby[i].kind == AirportPoint && runwayLongEnough(navdata::airports[nearby[i].index])) {
      chosen = airportWaypoint(nearby[i].index);
      hasChosen = true;
      return;
    }
  if (nearbyCount && !(nearestShow & ShowAirports)) {
    chosen = hitWaypoint(nearby[0]);
    hasChosen = true;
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
// The rows of the open list. Before anything is typed, the search lists the recent waypoints, all of them.
unsigned directRows() {
  return directTab == NearestList  ? nearbyCount
         : directTab == SearchList ? (*query ? hitCount : recentCount)
         : directTab == RecentList ? recentShownCount()
         : directTab == PlanList   ? plan.count
                                   : 0;
}
Waypoint directRow(unsigned index) {
  return directTab == NearestList             ? hitWaypoint(nearby[index])
         : directTab == SearchList && *query ? hitWaypoint(hits[index])
         : directTab == SearchList            ? recents[index]
         : directTab == PlanList              ? plan.points[index]
                                              : recentShownAt(index);
}
struct DirectMapView;
void fitDirectMap();
void showDirectTab(int which) {
  directTab = constrain(which, 0, int(PlanList));
  directPage = 0;
  replaceValue = true;
  queryUsed = false;
  planSelected = -1;
  if (directTab == PlanList) planInsertAt = -1;  // Back at the plan, the insertion is done.
  fitDirectMap();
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
  else {
    if (directTab == NearestList && nearbyShown != nearestShow) refreshNearby();
    chooseDefault();
  }
}
// A kind shown or hidden, or all of them (arg 4). From everything, a kind tapped is that kind alone: the
// common wish is one kind, nearest VORs, in one tap. After that each tap adds or takes away one, and taking
// away the last shows everything again, so a list is never empty by its filter.
void showKind(int which) {
  uint8_t& show = directTab == RecentList ? recentShow : nearestShow;
  uint8_t every = directTab == RecentList ? uint8_t(ShowEverything) : uint8_t(ShowAirports | ShowNavaids | ShowFixes);
  if (which < 0 || which > FixPoint)
    show = every;
  else {
    uint8_t bit = uint8_t(1 << which);
    show = show == every ? bit : uint8_t(show ^ bit);
    if (!(show & every)) show = every;
  }
  directPage = 0;
  fitDirectMap();
  if (directTab == NearestList) refreshNearby();
  // The selection stays while the list still holds it.
  if (hasChosen && !kindShown(show, chosen.kind) && !(leg.active && sameWaypoint(chosen, leg.to))) hasChosen = false;
  if (!hasChosen) chooseDefault();
}
void openDirect(int which = -1) {
  observe();
  page = Direct;
  planInsertAt = -1;
  refreshNearby();
  // A search starts empty. The last few places chosen are under Recent.
  *query = 0;
  hitCount = 0;
  // The database works without a position, so there is always somewhere to start.
  showDirectTab(which >= 0 ? which : shown.place ? NearestList : recentCount ? RecentList : SearchList);
}
// Direct-to from one of the bar's nearest aerodromes: the Nearest list with that one chosen, on the page of
// the list that holds it, so Fly direct is the next tap. The bar lists only runways long enough for the
// aircraft and the list every aerodrome, so the row is found by its ident. Nearest shows the aerodromes then,
// whatever it was narrowed to.
void openDirectAt(int nearIndex) {
  if (nearIndex < 0 || nearIndex >= nearListCount) return openDirect();
  Waypoint w = nearList[nearIndex].airport;
  nearestShow |= ShowAirports;
  openDirect(NearestList);
  chosen = w;
  hasChosen = true;
  planSelected = -1;
  for (unsigned i = 0; i < nearbyCount; i++)
    if (sameWaypoint(hitWaypoint(nearby[i]), w)) {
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
void rememberRecent(const Waypoint& w) {
  recentCount = rememberWaypoint(recents, recentCount, recentCapacity, w);
  storeRecents();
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
// After the plan is edited: the leg being flown keeps its waypoint, wherever that now is. A plan leg runs from
// the waypoint before it; when another now stands there (reversed, moved, one put in before it), the leg it was
// is no longer in the plan, so it becomes a direct-to from here to the same waypoint, the plan carried on from it.
void planEdited() {
  if (leg.active && leg.planIndex >= 0) {
    int index = planIndexOf(leg.to);
    leg.planIndex = int8_t(index);
    bool from = index > 0 && fabs(plan.points[index - 1].latitude - leg.fromLatitude) < 1e-6 &&
                fabs(remainder(plan.points[index - 1].longitude - leg.fromLongitude, 360.0)) < 1e-6;
    if (index >= 0 && !leg.direct && !leg.originPending && !from) {
      Waypoint to = leg.to;  // A copy: flyDirect starts the leg afresh before it reads this.
      flyDirect(to, index);
    }
  }
  storePlan();
  if (directTab == PlanList) fitDirectMap();
}
void activateDirect() {
  if (!hasChosen) return;
  flyDirect(chosen, directTab == PlanList && planSelected >= 0 ? planSelected : planIndexOf(chosen));
  rememberRecent(chosen);
  page = Instrument;
}
// Adds the chosen place to the plan: at its end, or after Insert, before the waypoint it was pressed on, and
// the next one after this one. Kept among the recent places too.
bool addChosenToPlan() {
  if (!hasChosen) return false;
  bool added = planInsertAt >= 0 ? plan.insert(unsigned(planInsertAt), chosen) : plan.add(chosen);
  if (!added) return false;
  if (planInsertAt >= 0) planInsertAt++;
  planEdited();
  rememberRecent(chosen);
  return true;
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
const char* referenceWords(const Waypoint& w);
// What names a place under its ident: a fix has no name, nor has a typed position but its figures, so where it is
// from its VOR stands there, as a fix is charted.
const char* placeLine(const Waypoint& w) {
  if (w.kind != FixPoint && w.kind != UserPoint) return waypointLine(w);
  const char* from = referenceWords(w);
  return *from ? from : w.kind == FixPoint ? "Waypoint" : w.name;
}
inline const char* frequencyText(uint16_t khz) {
  return fmt("%u.%03u", 100 + khz / 1000, khz % 1000);
}
// A navaid's frequency with its unit: an NDB's in kHz, the others' in MHz.
inline const char* navaidFrequency(const navdata::Navaid& n) {
  return n.kind == 0 ? fmt("%u kHz", n.frequency) : fmt("%u.%02u MHz", n.frequency / 100, n.frequency % 100);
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
// Where a place is from its nearest VOR, as a fix is charted: kept for the few places drawn, since the frame is
// drawn in bands and each band asks again.
const VorReference& referenceOf(const Waypoint& w) {
  struct Kept {
    double latitude, longitude;
    VorReference r;
  };
  constexpr unsigned keep = 16;
  static Kept kept[keep];
  static unsigned count = 0, next = 0;
  for (unsigned i = 0; i < count; i++)
    if (kept[i].latitude == w.latitude && kept[i].longitude == w.longitude) return kept[i].r;
  Kept& k = kept[next];
  next = (next + 1) % keep;
  if (count < keep) count++;
  k = {w.latitude, w.longitude, vorReference(w.latitude, w.longitude)};
  return k.r;
}
// "From YYZ 124° · 12.3 NM": a fix or a typed position, placed as a pilot places one on a chart. The bearing is
// shown as courses are, magnetic. "" with no VOR within 100 NM.
const char* referenceWords(const Waypoint& w) {
  const VorReference& r = referenceOf(w);
  if (r.index < 0) return "";
  return fmt("From %s %s " DOT " %s", navdata::navaids[r.index].ident, bearingText(r.trueBearing), distanceText(r.nauticalMiles));
}
inline const char* positionText(const Waypoint& w) {
  static char text[32];
  formatPosition(text, sizeof(text), w.latitude, w.longitude, DEG);
  return text;
}
// What kind of place it is, in the small capitals at the head of its card: a navaid by its own kind.
const char* kindWords(const Waypoint& w) {
  if (w.kind == NavaidPoint) {
    int n = findNavaid(w);
    return n >= 0 ? navaidKindName(navdata::navaids[n].kind) : "NAVAID";
  }
  return w.kind == AirportPoint ? "AIRPORT" : w.kind == FixPoint ? "WAYPOINT" : "USER WAYPOINT";
}

// ---- The chart's marks ----------------------------------------------------------------------
// Each kind of place has the mark the moving map gives it, and an aeronautical chart before it: an aerodrome a
// ring crossed by its runway, a VOR a hexagon, an NDB a dotted ring, a fix a triangle. A typed position, in no
// database, is a diamond. The same marks lead each row of a list, so a place's kind is read before its ident.
enum PlaceMark : uint8_t { PlaceAirport, PlaceVor, PlaceNdb, PlaceFix, PlaceUser };
inline uint8_t markOf(const Waypoint& w) {
  if (w.kind == AirportPoint) return PlaceAirport;
  if (w.kind == FixPoint) return PlaceFix;
  if (w.kind == UserPoint) return PlaceUser;
  int n = findNavaid(w);
  return n >= 0 && navdata::navaids[n].kind == 0 ? PlaceNdb : PlaceVor;
}
// An aerodrome's longest runway, true degrees, for its mark; NAN unknown. From its number, which is magnetic.
inline float runwayTrueOf(const Waypoint& w) {
  int a = findAirport(w);
  if (a < 0 || !(navdata::airports[a].runway & 63)) return NAN;
  return (navdata::airports[a].runway & 63) * 10.f + (north.magnetic ? north.variation : 0);
}
// The mark, centred on (x, y). `k` scales it: 1 on the map, larger in a list's row.
void placeMark(uint8_t mark, float x, float y, uint16_t c, float k = 1, float runwayTrue = NAN, unsigned a = opaque) {
  switch (mark) {
    case PlaceAirport: {
      circle(x, y, 4.6f * k, c, a, .7f);
      float angle = isfinite(runwayTrue) ? runwayTrue * .0174533f : 0;
      float ux = sinf(angle) * 8.5f * k, uy = -cosf(angle) * 8.5f * k;
      band(x - ux, y - uy, x + ux, y + uy, .85f, c, a);
      break;
    }
    case PlaceVor:
      for (int j = 0; j < 6; j++) {
        float a0 = j * 1.0472f, a1 = a0 + 1.0472f;
        line(x + 6 * k * cosf(a0), y + 6 * k * sinf(a0), x + 6 * k * cosf(a1), y + 6 * k * sinf(a1), c, a);
      }
      circle(x, y, 1.3f, c, a);
      break;
    case PlaceNdb:
      dashes(x, y, 5.5f * k, 0, 360, 30, 12, .7f, c, a);
      circle(x, y, 1.3f, c, a);
      break;
    case PlaceFix: {
      const float t[] = {x, y - 5.5f * k, x + 5 * k, y + 3.5f * k, x - 5 * k, y + 3.5f * k};
      outline(t, 3, c, a);
      break;
    }
    default: {
      const float d[] = {x, y - 5.5f * k, x + 5.5f * k, y, x, y + 5.5f * k, x - 5.5f * k, y};
      outline(d, 4, c, a);
      break;
    }
  }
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
inline void iconPlus(int x, int y, uint16_t c) {
  stroke(x - 7, y, x + 7, y, 1, c);
  stroke(x, y - 7, x, y + 7, 1, c);
}
inline void iconMinus(int x, int y, uint16_t c) {
  stroke(x - 7, y, x + 7, y, 1, c);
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
// One grid (PanelUi.h). Under the head, the ways to find a place are a row of cells over the list.
// Under them a strip: the list or the map, and the kinds of place it shows. The list's rows are
// divided by hairlines with its page keys in a column at its right edge; the map has its zoom keys
// in the same column. Right of the line down the page is the selected place, with what to do with
// it in the cells at its foot. While a place is typed both columns are short and the keyboard is
// the lower half.
constexpr int directSplit = 500, directListX = 0, directListW = directSplit, directCardX = directSplit + 1,
              directCardW = W - directCardX, directTabsH = 46, directTop = headH, directListTop = headH + directTabsH,
              directStripH = 40, directBottom = H, directShortBottom = 255, directRowRight = directSplit - pagerW - 14,
              directMidColumn = 332, directInk0 = directCardX + 16, directInk1 = W - 16, directKeysTop = directShortBottom,
              directKeyPitch = 56, directRowsTop = directListTop + directStripH, directRowPitch = 69, directResultPitch = 54,
              directCardKeys = H - 52, directCardKeysAbove = directCardKeys - 51, directShortKeys = directShortBottom - 51;
static_assert(directKeysTop + 4 * directKeyPitch + 1 == H, "the keyboard's four rows end at the foot of the screen");
static_assert(directRowsTop + 5 * directRowPitch <= H, "five rows to a page under the strip");
constexpr uint16_t directSelected = selectedFill;
// A row's ident and the line under it start here, right of its dial and its kind's mark.
constexpr int directIdentX = 92, directMarkX = 76;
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
// "Add to plan" and "Fly direct", side by side: the cells at the foot of a place's column. After Insert the
// first says where in the plan the place will go.
void waypointKeys(int y) {
  constexpr int x = directSplit, add = 118;
  bool full = plan.count >= planCapacity;
  bool inserting = planInsertAt >= 0 && planInsertAt <= plan.count;
  bool last = !inserting && plan.count && hasChosen && sameWaypoint(plan.points[plan.count - 1], chosen);
  // The plan takes no waypoint beside itself: where it would go in, either side.
  bool beside = inserting && hasChosen && ((planInsertAt > 0 && sameWaypoint(plan.points[planInsertAt - 1], chosen)) ||
                                           (planInsertAt < plan.count && sameWaypoint(plan.points[planInsertAt], chosen)));
  const char* name = full ? "Plan full" : inserting ? fmt("Insert at %d", planInsertAt + 1) : last ? fmt("In plan " DOT " %u", plan.count) : "Add to plan";
  key(x, y, add + 1, 52, name, AddToPlan, 0, !hasChosen || last || full || beside ? Disabled : Plain, false, b13s);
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
// What the database knows about the place, as rows down its card, ending with where it is. Returns the next
// row's y. `last` is the lowest a row's baseline may be: rows that would go below it are left off, the
// position first.
int placeRows(const Waypoint& w, int y, int last = directCardKeys - 46) {
  constexpr int l = directInk0, r = directInk1;
  constexpr int pitch = 29;
  auto row = [&](const char* name, const char* value, uint16_t c = ink) {
    if (y > last) return;
    dataRow(l, r, y, name, value, c);
    y += pitch;
  };
  int airport = findAirport(w);
  if (airport >= 0) {
    const navdata::Airport& a = navdata::airports[airport];
    if (a.runwayHundredsFt) {
      const char* name = runwayName(a.runway);
      // Too short for this aircraft, it is amber, and the landing distance that field asks for is under it.
      float need = landingNeedFt(a);
      bool enough = runwayLongEnough(a);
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
    int n = findNavaid(w);
    if (n >= 0) row("Frequency", navaidFrequency(navdata::navaids[n]));
  }
  // A fix or a typed position is placed from its VOR under its ident (placeLine); every place has its position.
  row("Position", positionText(w));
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
// The head of a place's card: what it is, its ident and its name. Magenta is the place being
// flown to, and nothing else.
void placeHead(const Waypoint& w, const char* words, uint16_t wordsColour) {
  bool flown = leg.active && sameWaypoint(w, leg.to);
  label(directInk0, directTop + 26, words, wordsColour);
  int end = text(k29, directInk0, directTop + 62, w.ident, flown ? navInk : ink);
  placeMark(markOf(w), end + 16, directTop + 51, flown ? navInk : dim, 1.25f, runwayTrueOf(w));
  {
    Clip name(directInk0, directTop + 68, directInk1 - directInk0, 24);
    text(b13, directInk0, directTop + 84, placeLine(w), dim);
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
  bool glide = chosen.kind == AirportPoint || isfinite(there.glideFt);
  placeRows(chosen, directTop + 186, glide ? directCardKeys - 46 : directCardKeys - 20);
  glideLine(chosen, there, directCardKeys - 20);
  waypointKeys(directCardKeys);
}
// One line of what kind of place it is and the figure that goes with its kind, for a search's row: "Airport ·
// 11,100 ft", "VOR-DME · 113.30 MHz", "Waypoint".
const char* kindLine(const Waypoint& w) {
  if (w.kind == AirportPoint) {
    int a = findAirport(w);
    return a >= 0 && navdata::airports[a].runwayHundredsFt
               ? fmt("Airport " DOT " %s ft", thousands(navdata::airports[a].runwayHundredsFt * 100L))
               : "Airport";
  }
  if (w.kind == NavaidPoint) {
    int n = findNavaid(w);
    return n >= 0 ? fmt("%s " DOT " %s", navaidKindName(navdata::navaids[n].kind), navaidFrequency(navdata::navaids[n]))
                  : "Navaid";
  }
  // A fix or a typed position has where it is from its VOR over this (placeLine).
  return w.kind == FixPoint ? "Waypoint" : "Typed position";
}
// The same in the short column over the keyboard: the leg and the runway on a line each.
void drawPlaceCardShort(const char* prompt) {
  constexpr int l = directInk0, r = directInk1;
  if (hasChosen) {
    bool flown = leg.active && sameWaypoint(chosen, leg.to);
    LegNow there = legTo(chosen);
    int end = text(k29, l, directTop + 42, chosen.ident, flown ? navInk : ink);
    placeMark(markOf(chosen), end + 16, directTop + 31, flown ? navInk : dim, 1.25f, runwayTrueOf(chosen));
    {
      Clip name(l, directTop + 48, r - l, 24);
      text(b13, l, directTop + 64, placeLine(chosen), dim);
    }
    jumpKey();
    char duration[12];
    formatDuration(duration, sizeof(duration), there.eteMin);
    int lineEnd = text(b13s, l, directTop + 92, isfinite(there.eteMin) ? fmt("%s " DOT " %s", fromHere(there), duration) : fromHere(there),
                       there.known ? ink : faint);
    uint16_t fromColour;
    const char* from = fromWords(fromColour, true);
    if (*from && lineEnd + 12 + textWidth(b12, from, 1.3f) <= r) label(r, directTop + 92, from, fromColour, Right);
    int airport = findAirport(chosen);
    if (airport >= 0) {
      const navdata::Airport& a = navdata::airports[airport];
      const char* runway = a.runwayHundredsFt ? fmt("Runway %s ft", thousands(a.runwayHundredsFt * 100L)) : "Runway unknown";
      bool shortRunway = a.runwayHundredsFt && isfinite(landingNeedFt(a)) && !runwayLongEnough(a);
      int runwayEnd = text(b13, l, directTop + 114, runway, shortRunway ? amber : dim);
      if (a.commKhz)
        text(b13, runwayEnd, directTop + 114, fmt(" " DOT " %s %s", a.flags & 32 ? "Twr" : "CTAF", frequencyText(a.commKhz)), dim);
    } else {
      Clip kind(l, directTop + 100, r - l, 20);
      text(b13, l, directTop + 114, chosen.kind == NavaidPoint ? kindLine(chosen) : positionText(chosen), dim);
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
// A place in a list: where it is from the nose, its kind's mark, its ident and what names it, the figure its kind
// is chosen by (an aerodrome's longest runway, a navaid's frequency), and how far and which way. Enough to choose
// between places; the rest is in its column.
void placeRow(int y, const Waypoint& w, bool selected, int arg) {
  constexpr int pitch = directRowPitch, x = directIdentX;
  target(directListX, y, directRowW, pitch, DirectRow, arg);
  if (!rowsVisible(y, y + pitch)) return;
  LegNow there = legTo(w);
  bool flown = leg.active && sameWaypoint(w, leg.to);
  rowGround(directListX, y, directRowW, pitch - 1, selected);
  bearingDial(38, y + 34, there, flown ? navInk : ink);
  placeMark(markOf(w), directMarkX, y + 21, flown ? navInk : dim, 1.15f, runwayTrueOf(w));
  int identEnd = text(k22, x, y + 29, w.ident, flown ? navInk : ink);
  if (there.glideFt >= 0) label(identEnd + 10, y + 28, "GLIDE", good);
  int nameEnd = directRowRight;
  const char* below = w.kind == AirportPoint ? w.name : placeLine(w);
  int airport = findAirport(w);
  if (airport >= 0) {
    const navdata::Airport& a = navdata::airports[airport];
    if (a.runwayHundredsFt) {
      // A runway long enough for the aircraft reads in ink. One that is not steps back.
      text(b15s, directMidColumn, y + 28, fmt("%s ft", thousands(a.runwayHundredsFt * 100L)), runwayLongEnough(a) ? ink : dim,
           Right);
      const char* surface = surfaceWord(a);
      text(b13, directMidColumn, y + 51, surface, dim, Right);
      nameEnd = directMidColumn - textWidth(b13, surface) - 14;
    } else
      text(b15s, directMidColumn, y + 28, DASH " " DASH, faint, Right);
  } else if (w.kind == NavaidPoint) {
    int n = findNavaid(w);
    if (n >= 0) {
      const navdata::Navaid& v = navdata::navaids[n];
      text(b15s, directMidColumn, y + 28, navaidFrequency(v), ink, Right);
      const char* kind = navaidKindName(v.kind);
      text(b13, directMidColumn, y + 51, kind, dim, Right);
      nameEnd = directMidColumn - textWidth(b13, kind) - 14;
      below = navaidPlaceName(unsigned(n));
    }
  }
  if (there.known) {
    int unit = directRowRight - textWidth(b12, "NM", 1);
    text(b12, unit, y + 29, "NM", dim, Left, 1);
    text(k22, unit - 5, y + 29, milesText(there.nm), ink, Right);
    if (isfinite(there.bearing)) {
      const char* bearing = bearingText(there.bearing);
      text(b13, directRowRight, y + 51, bearing, dim, Right);
      if (airport < 0 && w.kind != NavaidPoint) nameEnd = directRowRight - textWidth(b13, bearing) - 14;
    }
  }
  textFit(b13, x, y + 51, nameEnd - x, below, dim);
}
// A plan row: its place in the plan, its kind's mark, the distance so far, and the leg that reaches it with its
// course.
void planRow(int y, unsigned index, bool selected, int arg) {
  constexpr int pitch = directRowPitch, x = directIdentX;
  target(directListX, y, directRowW, pitch, DirectRow, arg);
  if (!rowsVisible(y, y + pitch)) return;
  const Waypoint& w = plan.points[index];
  bool flying = leg.active && leg.planIndex == int(index);
  rowGround(directListX, y, directRowW, pitch - 1, selected);
  if (flying) {
    circle(38, y + 34, 17, navInk, 6);
    iconArrow(38, y + 34, navInk, 7);
  } else {
    circle(38, y + 34, 17, white, 4, .8f);
    textMid(k17, 38, y + 34, fmt("%u", index + 1), dim, Centre);
  }
  placeMark(markOf(w), directMarkX, y + 21, flying ? navInk : dim, 1.15f, runwayTrueOf(w));
  text(k22, x, y + 29, w.ident, flying ? navInk : ink);
  int nameEnd = directRowRight;
  if (index) {
    float soFar = 0;
    for (unsigned i = 1; i <= index; i++) soFar += plan.legNm(i);
    text(b15s, directMidColumn, y + 28, distanceText(soFar), ink, Right);
    nameEnd = directMidColumn - textWidth(b15s, distanceText(soFar)) - 14;
    int unit = directRowRight - textWidth(b12, "NM", 1);
    text(b12, unit, y + 29, "NM", dim, Left, 1);
    text(k22, unit - 5, y + 29, milesText(plan.legNm(index)), ink, Right);
    DirectLeg d = directLeg(plan.points[index - 1].latitude, plan.points[index - 1].longitude, w.latitude, w.longitude);
    if (isfinite(d.trueBearing)) text(b13, directRowRight, y + 51, bearingText(float(d.trueBearing)), dim, Right);
  } else
    text(b13, directRowRight, y + 29, "Start", dim, Right);
  const char* below = placeLine(w);
  textFit(b13, x, y + 51, (index ? directMidColumn - 14 : nameEnd) - x, below, dim);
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
    int y = directTop + 186;
    // The legs either side of it, what moving or removing it changes.
    auto legRow = [&](const char* words, const Waypoint& a, const Waypoint& b) {
      DirectLeg d = directLeg(a.latitude, a.longitude, b.latitude, b.longitude);
      dataRow(l, r, y, words,
              isfinite(d.trueBearing) ? fmt("%s " DOT " %s", distanceText(float(d.nauticalMiles)), bearingText(float(d.trueBearing)))
                                      : distanceText(float(d.nauticalMiles)));
      y += 29;
    };
    if (planSelected > 0) legRow(fmt("Leg from %s", plan.points[planSelected - 1].ident), plan.points[planSelected - 1], chosen);
    if (planSelected + 1 < plan.count)
      legRow(fmt("Next leg to %s", plan.points[planSelected + 1].ident), chosen, plan.points[planSelected + 1]);
    placeRows(chosen, y, directCardKeysAbove - 18);
    // Up and down the list as it is drawn, a waypoint put in before it, and out of it.
    bool up = planSelected > 0, down = planSelected + 1 < plan.count, room = plan.count < planCapacity;
    constexpr int keyY = directCardKeysAbove, middle = keyY + 26, step = 62;
    key(x0, keyY, step + 1, 52, "", PlanMove, 0, up ? Plain : Disabled);
    iconMove(x0 + step / 2, middle, -1, up ? ink : faint);
    key(x0 + step, keyY, step + 1, 52, "", PlanMove, 1, down ? Plain : Disabled);
    iconMove(x0 + step + step / 2, middle, 1, down ? ink : faint);
    key(x0 + 2 * step, keyY, 89, 52, "Insert", PlanInsert, 0, room ? Plain : Disabled, false, b13s);
    key(x0 + 2 * step + 88, keyY, w - 2 * step - 88, 52, "Remove", PlanRemove, 0, Plain, false, b13s);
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
  {
    Clip route(l, directTop + 36, r - l, 32);
    text(k29, l, directTop + 62, fmt("%s " DASH " %s", plan.points[0].ident, plan.points[plan.count - 1].ident), ink);
  }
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
  // Where the flight stands on it: flown, what is left of it and when it ends; not yet flown, how far it is to
  // its start. The longest leg, which is where a plan with a slip in it shows one.
  int y = directTop + 186;
  bool flying = leg.active && leg.planIndex >= 0 && leg.planIndex < plan.count;
  if (flying && shown.place) {
    float left = float(directLeg(shown.placeLatitude, shown.placeLongitude, leg.to.latitude, leg.to.longitude).nauticalMiles);
    for (unsigned i = unsigned(leg.planIndex) + 1; i < plan.count; i++) left += plan.legNm(i);
    char time[12];
    formatDuration(time, sizeof(time), moving ? left / shown.gsKt * 60 : NAN);
    dataRow(l, r, y, fmt("Flying to %s", leg.to.ident), moving ? fmt("%s " DOT " %s", distanceText(left), time) : distanceText(left),
            navInk);
    y += 29;
    if (moving && shown.clock) {
      char arrival[8];
      formatArrival(arrival, sizeof(arrival), shown.hour, shown.minute, shown.second, left / shown.gsKt * 60);
      dataRow(l, r, y, fmt("Arrival at %s", plan.points[plan.count - 1].ident), fmt("%sZ", arrival));
      y += 29;
    }
  } else if (shown.place) {
    LegNow start = legTo(plan.points[0]);
    dataRow(l, r, y, fmt("To the start, %s", plan.points[0].ident), fromHere(start));
    y += 29;
  }
  // Where it ends: the destination's longest runway, amber when it is too short for the aircraft, as on its own
  // card. What to check before the flight, not found out on the final.
  int field = findAirport(plan.points[plan.count - 1]);
  if (plan.count > 1 && field >= 0 && navdata::airports[field].runwayHundredsFt) {
    const navdata::Airport& a = navdata::airports[field];
    bool enough = runwayLongEnough(a) || !isfinite(landingNeedFt(a));
    dataRow(l, r, y, fmt("Runway at %s", a.ident), fmt("%s ft", thousands(a.runwayHundredsFt * 100L)), enough ? ink : amber);
    y += 29;
  }
  if (navStorageError) {
    text(b13, l, y + 4, "Storage unavailable.", amber);
    text(b13, l, y + 22, "Kept until power-off.", amber);
  }
  constexpr int third = 100;
  key(x0, directCardKeysAbove, third + 1, 52, confirmPlanClear ? "Confirm clear" : "Clear plan", PlanClear, 0,
      confirmPlanClear ? Danger : Plain, false, b13s);
  key(x0 + third, directCardKeysAbove, third + 1, 52, "Reverse", PlanReverse, 0, plan.count > 1 ? Plain : Disabled, false, b13s);
  key(x0 + 2 * third, directCardKeysAbove, w - 2 * third, 52, full ? "Plan full" : "Add waypoint", DirectTab, SearchList,
      full ? Disabled : Plain, false, b13s);
  flyKey(x0, directCardKeys, w, 52, "Fly plan", PlanFly);
}

// ---- The strip: list or map, and the kinds shown --------------------------------------------
// List and Map at its left, two cells of a choice of views. Then, over Nearest and Recent, the kinds of place:
// quieter than keys, each a word lit in ice on its wash when shown, so they read as what narrows the list and
// not as more ways to find a place. Over the plan, the captions of its columns.
constexpr int directViewW = 64, directKindsX = 2 * directViewW + 12;
void drawStrip() {
  constexpr int y = directListTop, h = directStripH, mid = y + h / 2;
  hline(0, directSplit, y + h - 1);
  bool map = directMapShown;
  for (int i = 0; i < 2; i++) {
    bool lit = bool(i) == map;
    int x = i * directViewW;
    fill(x, y, directViewW + 1, h - 1, lit ? selectedFill : keyFill);
    edge(x, y, directViewW + 1, h, white);
    if (lit) fill(x + 1, y + h - 3, directViewW - 1, 2, ice);
    textMid(b13s, x + directViewW / 2, mid, i ? "Map" : "List", lit ? ice : ink, Centre);
    if (!lit) target(x, y, directViewW, h, DirectView, i);
  }
  if (directTab == PlanList) {
    if (!map && plan.count) {
      label(directMidColumn, y + h - 12, "TOTAL", faint, Right);
      label(directRowRight, y + h - 12, "LEG", faint, Right);
    }
    return;
  }
  bool recent = directTab == RecentList;
  uint8_t show = recent ? recentShow : nearestShow;
  uint8_t every = recent ? uint8_t(ShowEverything) : uint8_t(ShowAirports | ShowNavaids | ShowFixes);
  struct Kind {
    const char* name;
    int which;
  };
  static const Kind kinds[] = {{"All", 4}, {"Airports", AirportPoint}, {"Navaids", NavaidPoint}, {"Waypoints", FixPoint}, {"User", UserPoint}};
  int x = directKindsX;
  for (unsigned i = 0; i < (recent ? 5u : 4u); i++) {
    const Kind& k = kinds[i];
    bool lit = k.which == 4 ? show == every : show != every && kindShown(show, uint8_t(k.which));
    int w = textWidth(b13s, k.name) + 22;
    if (lit) {
      fill(x, y + 7, w, h - 14, selectedFill);
      fill(x, y + h - 9, w, 2, ice);
    }
    textMid(b13s, x + w / 2, mid, k.name, lit ? ice : dim, Centre);
    target(x, y, w, h, DirectShow, k.which);
    x += w + 2;
  }
  // A position that is not a fix now is named where there is room for it; the card names it always.
  uint16_t fromColour;
  const char* from = fromWords(fromColour, true);
  if (*from && x + 10 + textWidth(b12, from, 1.3f) <= directSplit - 12) label(directSplit - 12, mid + 4, from, fromColour, Right);
}

// ---- The map --------------------------------------------------------------------------------
// The open list drawn where its places are: north up, like a chart, ranged to hold them all (and the aircraft,
// over Nearest and Recent), the plan's legs between its waypoints. Every place has its kind's mark and its
// ident; the one selected is ringed in ice, the one flown to magenta. A tap on a mark selects it, as a tap on
// its row does, and the card beside it is its own. Drag to look elsewhere; + and - range in and out, and Fit
// ranges back to the list. A faint grid of latitude and longitude, labelled at its edges, and a scale say where
// and how big. It draws only what it is given, so it costs the frame a few dozen marks.
constexpr int dmapL = 0, dmapT = directRowsTop, dmapR = directSplit - pagerW, dmapB = H;
constexpr float dmapCx = (dmapL + dmapR) / 2.f, dmapCy = (dmapT + dmapB) / 2.f;
constexpr uint16_t dmapBack = rgb(0x070B11), dmapRoute = rgb(0x8D9AA8);
struct DirectMapView {
  bool fitted = true;
  double latitude = 0, longitude = 0;
  float ppn = 8;  // Pixels a nautical mile.
  float cosLatitude() const { return cosf(float(latitude) * .0174533f); }
  void at(double lat, double lon, float& x, float& y) const {
    x = dmapCx + float(remainder(lon - longitude, 360.0)) * 60 * cosLatitude() * ppn;
    y = dmapCy - float(lat - latitude) * 60 * ppn;
  }
};
DirectMapView dmap;
constexpr float dmapMostPpn = 120, dmapLeastPpn = .02f;
// The map ranges itself to the list again at the next frame.
void fitDirectMap() {
  dmap.fitted = true;
}
// Ranged to hold the open list's places, with a margin for their labels. Over Nearest and Recent the aircraft
// is among them: the map is about where they are from here. Over the plan it is the route.
void fitDirectMapNow() {
  // Longitudes are taken east of the first place's, so places either side of 180 lie together.
  double south = 90, northmost = -90, west = 360, east = -360, base = 0;
  unsigned n = directRows(), held = 0;
  auto take = [&](double lat, double lon) {
    if (!held) base = lon;
    double east0 = remainder(lon - base, 360.0);
    south = fmin(south, lat), northmost = fmax(northmost, lat), west = fmin(west, east0), east = fmax(east, east0);
    held++;
  };
  for (unsigned i = 0; i < n; i++) {
    Waypoint w = directRow(i);
    take(w.latitude, w.longitude);
  }
  if (directTab != PlanList && shown.place) take(shown.placeLatitude, shown.placeLongitude);
  if (!held) {
    if (!shown.place) return;
    take(shown.placeLatitude, shown.placeLongitude);
  }
  // Short of the poles, where a degree of longitude closes to nothing and the grid would be lines without end.
  dmap.latitude = fmax(-85.0, fmin(85.0, (south + northmost) / 2));
  dmap.longitude = remainder(base + (west + east) / 2, 360.0);
  float wideNm = float(east - west) * 60 * dmap.cosLatitude(), highNm = float(northmost - south) * 60;
  float roomX = (dmapR - dmapL) - 2 * 52.f, roomY = (dmapB - dmapT) - 2 * 40.f;
  float ppn = fminf(roomX / fmaxf(wideNm, .1f), roomY / fmaxf(highNm, .1f));
  if (wideNm < 2 && highNm < 2) ppn = roomY / 20;  // One place: 10 NM about it.
  dmap.ppn = fminf(fmaxf(ppn, dmapLeastPpn), dmapMostPpn);
  dmap.fitted = true;
}
// A drag of the map: where it began and the view then.
int dmapDownX = 0, dmapDownY = 0;
double dmapDownLatitude = 0, dmapDownLongitude = 0;
bool dmapDragging = false, dmapMoved = false;
void startDirectMapDrag(int x, int y) {
  dmapDragging = true;
  dmapMoved = false;
  dmapDownX = x, dmapDownY = y;
  dmapDownLatitude = dmap.latitude, dmapDownLongitude = dmap.longitude;
}
void dragDirectMap(int x, int y) {
  if (!dmapDragging) return;
  if (!dmapMoved && abs(x - dmapDownX) < 8 && abs(y - dmapDownY) < 8) return;  // A tap, until it moves.
  dmapMoved = true;
  dmap.fitted = false;
  dmap.latitude = fmax(-85.0, fmin(85.0, dmapDownLatitude + (y - dmapDownY) / dmap.ppn / 60));
  dmap.longitude = remainder(dmapDownLongitude - (x - dmapDownX) / (dmap.ppn * 60 * dmap.cosLatitude()), 360.0);
}
void zoomDirectMap(bool in) {
  dmap.ppn = fminf(fmaxf(in ? dmap.ppn * 2 : dmap.ppn / 2, dmapLeastPpn), dmapMostPpn);
  dmap.fitted = false;
}
// Laid out on each band of the frame from what it shows, the same every time: a few dozen places cost less to
// place again than to keep.
struct DirectMapMark {
  float x, y;
  uint8_t mark;
  bool flown, selected, labelled;
  int16_t labelX, labelY;
  uint8_t align;
  float runway;
  char ident[8];
};
constexpr unsigned dmapCapacity = nearbyCapacity > recentCapacity ? nearbyCapacity : recentCapacity;
DirectMapMark dmapMarks[dmapCapacity];
unsigned dmapCount = 0;
struct DirectMapBox {
  int16_t x, y, w, h;
};
DirectMapBox dmapBoxes[96];
unsigned dmapBoxCount = 0;
// True when nothing placed overlaps the box; nothing is kept.
bool dmapClear(int x, int y, int w, int h) {
  for (unsigned i = 0; i < dmapBoxCount; i++) {
    const DirectMapBox& b = dmapBoxes[i];
    if (x < b.x + b.w && b.x < x + w && y < b.y + b.h && b.y < y + h) return false;
  }
  return true;
}
bool dmapFree(int x, int y, int w, int h) {
  if (x < dmapL + 2 || x + w > dmapR - 2 || y < dmapT + 2 || y + h > dmapB - 2) return false;
  for (unsigned i = 0; i < dmapBoxCount; i++) {
    const DirectMapBox& b = dmapBoxes[i];
    if (x < b.x + b.w && b.x < x + w && y < b.y + b.h && b.y < y + h) return false;
  }
  if (dmapBoxCount < sizeof(dmapBoxes) / sizeof(*dmapBoxes)) dmapBoxes[dmapBoxCount++] = {int16_t(x), int16_t(y), int16_t(w), int16_t(h)};
  return true;
}
// A label beside a mark: right of it, else left, above, below; or none where none is free.
bool dmapLabel(const char* s, const Font& f, float x, float y, int gap, int16_t& lx, int16_t& ly, uint8_t& align) {
  int w = textWidth(f, s) + 4, h = f.cap + 4;
  const int tries[4][3] = {{int(x) + gap, int(y) + h / 3, Left},
                           {int(x) - gap, int(y) + h / 3, Right},
                           {int(x), int(y) - gap - 2, Centre},
                           {int(x), int(y) + gap + h - 2, Centre}};
  for (const auto& t : tries) {
    int left = t[2] == Left ? t[0] : t[2] == Right ? t[0] - w : t[0] - w / 2;
    if (dmapFree(left - 2, t[1] - h + 2, w + 4, h + 2)) {
      lx = int16_t(t[0]), ly = int16_t(t[1]), align = uint8_t(t[2]);
      return true;
    }
  }
  return false;
}
// The grid's step, in minutes of arc: the smallest that leaves 70 px between its lines of latitude.
float dmapGridMinutes() {
  static const float steps[] = {1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 1200};
  for (float s : steps)
    if (s * dmap.ppn >= 70) return s;
  return 1200;
}
const char* angleWords(double degrees, char positive, char negative) {
  double a = fabs(degrees);
  int d = int(a + 1e-9), m = int(lround((a - d) * 60));
  if (m == 60) d++, m = 0;
  return m ? fmt("%d" DEG "%02d'%c", d, m, degrees < 0 ? negative : positive) : fmt("%d" DEG "%c", d, degrees < 0 ? negative : positive);
}
// The scale's length: a round distance that draws 50 to 120 px.
float dmapScaleNm() {
  static const float lengths[] = {.5f, 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000};
  for (float l : lengths)
    if (l * dmap.ppn >= 50) return l;
  return 1000;
}
void layoutDirectMap() {
  if (dmap.fitted) fitDirectMapNow();
  dmapCount = dmapBoxCount = 0;
  unsigned n = directRows();
  // The scale and the north mark keep their corners.
  dmapFree(dmapL + 8, dmapB - 34, 130, 30);
  dmapFree(dmapR - 34, dmapT + 4, 30, 34);
  bool planning = directTab == PlanList;
  for (unsigned i = 0; i < n && dmapCount < dmapCapacity; i++) {
    Waypoint w = directRow(i);
    DirectMapMark& k = dmapMarks[dmapCount++];
    dmap.at(w.latitude, w.longitude, k.x, k.y);
    k.mark = markOf(w);
    k.runway = runwayTrueOf(w);
    k.flown = leg.active && (planning ? leg.planIndex == int(i) : sameWaypoint(w, leg.to));
    k.selected = hasChosen && (planning ? planSelected == int(i) : sameWaypoint(w, chosen));
    k.labelled = false;
    memcpy(k.ident, w.ident, sizeof(k.ident));
    // Each mark keeps its own patch clear of labels.
    int half = k.mark == PlaceAirport ? 10 : 7;  // An aerodrome's runway reaches past its ring.
    if (k.x > dmapL && k.x < dmapR && k.y > dmapT && k.y < dmapB) dmapFree(int(k.x) - half, int(k.y) - half, 2 * half, 2 * half);
  }
  if (shown.place) {  // And the aircraft its own.
    float ax, ay;
    dmap.at(shown.placeLatitude, shown.placeLongitude, ax, ay);
    dmapFree(int(ax) - 12, int(ay) - 12, 24, 24);
  }
  // The labels: the selected place's and the flown one's first, then the rest in the list's order, nearest first.
  for (int pass = 0; pass < 2; pass++)
    for (unsigned i = 0; i < dmapCount; i++) {
      DirectMapMark& k = dmapMarks[i];
      if ((pass == 0) != (k.selected || k.flown) || k.labelled) continue;
      if (k.x < dmapL || k.x > dmapR || k.y < dmapT || k.y > dmapB) continue;
      // Clear of its own patch: the selected ring's, a runway's, a mark's.
      int gap = k.selected ? 17 : k.mark == PlaceAirport ? 13 : 10;
      k.labelled = dmapLabel(k.ident, k.selected || k.flown ? k17 : b12, k.x, k.y, gap, k.labelX, k.labelY, k.align);
    }
}
// The aircraft as the moving map draws it, smaller, turned to its track.
void dmapAircraft(float x, float y, float trueTrack) {
  float angle = (isfinite(trueTrack) ? trueTrack : 0) * .0174533f, c = cosf(angle), s = sinf(angle);
  auto shape = [&](float scale, uint16_t colour, unsigned alpha) {
    static const float body[] = {0, -11, 7, 8, 0, 4, -7, 8};
    float q[8];
    for (int i = 0; i < 4; i++) {
      float bx = body[2 * i] * scale, by = body[2 * i + 1] * scale;
      q[2 * i] = x + bx * c - by * s;
      q[2 * i + 1] = y + bx * s + by * c;
    }
    const float right[] = {q[0], q[1], q[2], q[3], q[4], q[5]}, left[] = {q[0], q[1], q[4], q[5], q[6], q[7]};
    polygon(right, 3, colour, alpha);
    polygon(left, 3, colour, alpha);
  };
  shape(1.3f, night, 24);
  shape(1, ink, opaque);
}
// Words on the map on a plate of its dark, as a chart's names stand clear of its lines.
void dmapWords(const Font& f, int x, int y, const char* s, uint16_t c, Align align) {
  int w = textWidth(f, s, .4f), left = align == Left ? x : align == Right ? x - w : x - w / 2;
  fill(left - 3, y - f.cap - 3, w + 6, f.cap + 6, dmapBack, 26);
  text(f, x, y, s, c, align, .4f);
}
// What an empty list says, as a list and as a map: why it is empty and what to do.
const char* directEmptyWords(const char*& more) {
  bool planning = directTab == PlanList;
  bool filtered = directTab == RecentList ? recentCount > 0 : directTab == NearestList && shown.place;
  more = planning                  ? "Add waypoints, then fly them in order."
         : directTab == RecentList ? (filtered ? "Tap All to see every one." : "Places you fly to or plan are kept here.")
         : filtered                ? "Tap All to see every kind."
                                   : "Search finds any place without one.";
  return directTab == RecentList ? (filtered ? "No recent places of these kinds." : "No recent waypoints yet.")
         : planning              ? "The flight plan is empty."
         : filtered              ? "Nothing of these kinds nearby."
                                 : "No GPS position yet.";
}
// The mark nearest a tap, within a fingertip (22 px) of it: the index of its row, or -1.
int directMapMarkAt(int x, int y) {
  int best = -1;
  float bestD = 22 * 22;
  for (unsigned i = 0; i < dmapCount; i++) {
    const DirectMapMark& k = dmapMarks[i];
    if (k.x < dmapL || k.x > dmapR || k.y < dmapT || k.y > dmapB) continue;
    float d = (k.x - x) * (k.x - x) + (k.y - y) * (k.y - y);
    if (d <= bestD) best = int(i), bestD = d;
  }
  return best;
}
// A row chosen from the map, as a tap on its row chooses it.
void pickDirectRow(unsigned index) {
  if (index >= directRows()) return;
  chosen = directRow(index);
  hasChosen = true;
  if (directTab == PlanList) planSelected = int(index);
  directPage = int(index / rowsPerPage());  // The list, turned back to, shows it.
}
void pickDirectMap(int x, int y) {
  int i = directMapMarkAt(x, y);
  if (i >= 0) pickDirectRow(unsigned(i));
}
void drawDirectMap() {
  layoutDirectMap();
  // The background takes the drags; the marks over it take their taps.
  target(dmapL, dmapT, dmapR - dmapL, dmapB - dmapT, DirectMapTouch);
  bool planning = directTab == PlanList;
  {
    Clip area(dmapL, dmapT, dmapR - dmapL, dmapB - dmapT);
    fill(dmapL, dmapT, dmapR - dmapL, dmapB - dmapT, dmapBack);
    // The grid of latitude and longitude, with its labels at the left and top edges.
    float step = dmapGridMinutes() / 60, cosLat = dmap.cosLatitude();
    double halfHigh = (dmapB - dmapT) / 2.0 / dmap.ppn / 60, halfWide = fmin(180.0, (dmapR - dmapL) / 2.0 / (dmap.ppn * 60 * cosLat));
    for (double lat = floor((dmap.latitude - halfHigh) / step) * step; lat <= dmap.latitude + halfHigh + step; lat += step) {
      float x, y;
      dmap.at(lat, dmap.longitude, x, y);
      if (y < dmapT || y > dmapB) continue;
      span(dmapL, dmapR, int(lroundf(y)), white, 3);
      const char* words = angleWords(lat, 'N', 'S');
      if (dmapClear(dmapL + 4, int(y) - 15, textWidth(b12, words, .4f) + 4, 13))
        text(b12, dmapL + 6, int(y) - 4, words, faint, Left, .4f, 26);
    }
    for (double lon = floor((dmap.longitude - halfWide) / step) * step; lon <= dmap.longitude + halfWide + step; lon += step) {
      float x, y;
      dmap.at(dmap.latitude, lon, x, y);
      if (x < dmapL || x > dmapR) continue;
      fill(int(lroundf(x)), dmapT, 1, dmapB - dmapT, white, 3);
      const char* words = angleWords(remainder(lon, 360.0), 'E', 'W');
      if (dmapClear(int(x) + 2, dmapT + 2, textWidth(b12, words, .4f) + 4, 15))
        text(b12, int(x) + 4, dmapT + 14, words, faint, Left, .4f, 26);
    }
    // The route: the plan's legs grey, the one flown magenta with its glow. Over Nearest and Recent the leg
    // flown alone, so the picture says where the aircraft is going among the places listed.
    if (planning)
      for (int i = 1; i < plan.count; i++) {
        if (leg.active && leg.planIndex == i && !leg.direct) continue;
        float ax, ay, bx, by;
        dmap.at(plan.points[i - 1].latitude, plan.points[i - 1].longitude, ax, ay);
        dmap.at(plan.points[i].latitude, plan.points[i].longitude, bx, by);
        if (cutLine(ax, ay, bx, by, dmapL - 20, dmapT - 20, dmapR + 20, dmapB + 20)) band(ax, ay, bx, by, .9f, dmapRoute, 22);
      }
    // Which way the route runs: a small arrowhead at the middle of each leg long enough to hold one.
    if (planning)
      for (int i = 1; i < plan.count; i++) {
        float ax, ay, bx, by;
        dmap.at(plan.points[i - 1].latitude, plan.points[i - 1].longitude, ax, ay);
        dmap.at(plan.points[i].latitude, plan.points[i].longitude, bx, by);
        float dx = bx - ax, dy = by - ay, length = sqrtf(dx * dx + dy * dy);
        if (length < 60) continue;
        float ux = dx / length, uy = dy / length, mx = (ax + bx) / 2, my = (ay + by) / 2;
        bool flownLeg = leg.active && leg.planIndex == i;
        const float head[] = {mx + ux * 6, my + uy * 6, mx - ux * 4 - uy * 5, my - uy * 4 + ux * 5, mx - ux * 4 + uy * 5,
                              my - uy * 4 - ux * 5};
        polygon(head, 3, flownLeg ? navInk : dmapRoute, flownLeg ? opaque : 26);
      }
    if (leg.active) {
      float ax, ay, bx, by;
      bool pending = leg.originPending || !shown.place;
      if (!pending) {
        dmap.at(leg.fromLatitude, leg.fromLongitude, ax, ay);
        dmap.at(leg.to.latitude, leg.to.longitude, bx, by);
        if (cutLine(ax, ay, bx, by, dmapL - 20, dmapT - 20, dmapR + 20, dmapB + 20)) {
          band(ax, ay, bx, by, 4.5f, navInk, 5);
          band(ax, ay, bx, by, 1.4f, navInk);
        }
      }
    }
    // Each leg of the plan with its course and length beside its middle, where there is room.
    if (planning)
      for (int i = 1; i < plan.count; i++) {
        float ax, ay, bx, by;
        dmap.at(plan.points[i - 1].latitude, plan.points[i - 1].longitude, ax, ay);
        dmap.at(plan.points[i].latitude, plan.points[i].longitude, bx, by);
        float dx = bx - ax, dy = by - ay, length = sqrtf(dx * dx + dy * dy);
        if (length < 120) continue;
        DirectLeg d = directLeg(plan.points[i - 1].latitude, plan.points[i - 1].longitude, plan.points[i].latitude,
                                plan.points[i].longitude);
        const char* words = fmt("%s %s", bearingText(float(d.trueBearing)), distanceText(float(d.nauticalMiles)));
        float mx = (ax + bx) / 2, my = (ay + by) / 2, nx = -dy / length, ny = dx / length;
        if (ny > 0) nx = -nx, ny = -ny;  // The side above the line.
        int w = textWidth(b12, words) + 4;
        int lx = int(mx + nx * 14), ly = int(my + ny * 14);
        if (dmapFree(lx - w / 2, ly - 10, w, 13)) dmapWords(b12, lx, ly, words, leg.active && leg.planIndex == i ? navInk : dim, Centre);
      }
    // The marks, the selected and the flown last, over the others.
    for (int pass = 0; pass < 2; pass++)
      for (unsigned i = 0; i < dmapCount; i++) {
        const DirectMapMark& k = dmapMarks[i];
        bool lifted = k.selected || k.flown;
        if ((pass == 1) != lifted) continue;
        uint16_t c = k.flown ? navInk : k.selected ? ice : k.mark == PlaceAirport ? ink : dim;
        if (k.selected) {
          circle(k.x, k.y, 13, ice, 10);
          circle(k.x, k.y, 13, ice, opaque, .8f);
        }
        placeMark(k.mark, k.x, k.y, c, 1.1f, k.runway);
        if (k.labelled) dmapWords(lifted ? k17 : b12, k.labelX, k.labelY, k.ident, c, Align(k.align));
      }
    // The aircraft, or an arrow at the edge toward it.
    if (shown.place) {
      float ax, ay;
      dmap.at(shown.placeLatitude, shown.placeLongitude, ax, ay);
      float track = shown.course ? shown.courseTrue : trueHeadingOf(shown);
      if (ax > dmapL + 8 && ax < dmapR - 8 && ay > dmapT + 8 && ay < dmapB - 8)
        dmapAircraft(ax, ay, track);
      else {
        float angle = atan2f(ax - dmapCx, -(ay - dmapCy)), c = cosf(angle), s = sinf(angle);
        float ex = fmaxf(dmapL + 24, fminf(dmapR - 24, ax)), ey = fmaxf(dmapT + 28, fminf(dmapB - 40, ay));
        const float arrow[] = {ex + 9 * s, ey - 9 * c, ex + 7 * c - 6 * s, ey + 7 * s + 6 * c, ex - 7 * c - 6 * s, ey - 7 * s + 6 * c};
        polygon(arrow, 3, ink);
        float nm = roughNm(dmap.latitude, dmap.longitude, shown.placeLatitude, shown.placeLongitude);
        text(b12, int(ex), int(ey + 20), distanceText(nm), ink, Centre);
      }
    }
    // The scale, at the foot on the left, and north, at the top on the right.
    float scale = dmapScaleNm(), length = scale * dmap.ppn;
    int sx = dmapL + 14, sy = dmapB - 16;
    span(sx, sx + int(length), sy, ink, 20);
    fill(sx, sy - 4, 1, 8, ink, 20);
    fill(sx + int(length), sy - 4, 1, 8, ink, 20);
    text(b12, sx + int(length) + 8, sy + 4, distanceText(scale), dim, Left, .4f);
    int nx = dmapR - 18, ny = dmapT + 22;
    const float arrowUp[] = {float(nx), float(ny - 10), float(nx + 5), float(ny + 2), float(nx - 5), float(ny + 2)};
    polygon(arrowUp, 3, dim);
    text(b12, nx, ny + 16, "N", dim, Centre);
  }
  // A mark takes its tap as the finger lifts without moving (pickDirectMap), so a drag begins anywhere.
  if (!directRows()) {
    const char* more;
    text(b15, int(dmapCx), dmapT + 120, directEmptyWords(more), dim, Centre);
  }
  // The zoom keys, a column at the map's right edge where the list has its page keys: in at the top, out at the
  // foot, and between them Fit, which ranges back to what the list holds.
  constexpr int x = dmapR, w = pagerW, keyH = 60;
  vline(x, dmapT, dmapB);
  bool in = dmap.ppn < dmapMostPpn, out = dmap.ppn > dmapLeastPpn;
  key(x, dmapT, w, keyH, "", DirectMapZoom, 1, in ? Plain : Disabled);
  iconPlus(x + w / 2, dmapT + keyH / 2, in ? ink : faint);
  key(x, dmapB - keyH, w, keyH, "", DirectMapZoom, 0, out ? Plain : Disabled);
  iconMinus(x + w / 2, dmapB - keyH / 2, out ? ink : faint);
  key(x, int(dmapCy) - 30, w, 60, "Fit", DirectMapFit, 0, dmap.fitted ? Disabled : Plain, false, b13s);
}
// Nearest, Recent or the plan: five rows to a page, or the map.
void drawList() {
  bool planning = directTab == PlanList;
  vline(directSplit, directListTop, directBottom);
  drawStrip();
  unsigned rows = directRows(), perPage = rowsPerPage(), pages = (rows + perPage - 1) / perPage;
  if (directPage >= int(pages)) directPage = pages ? int(pages) - 1 : 0;
  if (directMapShown)
    drawDirectMap();
  else if (!rows) {
    const char* more;
    const char* none = directEmptyWords(more);
    text(b15, directListW / 2, 290, none, dim, Centre);
    text(b13, directListW / 2, 314, more, faint, Centre);
  } else {
    directRowW = pages > 1 ? directSplit - pagerW : directSplit;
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
// A match under the search field: its kind's mark, its ident, its name over what kind of place it is, and how
// far and which way.
void resultRow(int y, const Waypoint& w, bool selected, int arg) {
  constexpr int pitch = directResultPitch;
  target(directListX, y, directRowW, pitch, DirectRow, arg);
  if (!rowsVisible(y, y + pitch)) return;
  LegNow there = legTo(w);
  bool flown = leg.active && sameWaypoint(w, leg.to);
  rowGround(directListX, y, directRowW, pitch - 1, selected);
  placeMark(markOf(w), 24, y + 27, flown ? navInk : dim, 1.15f, runwayTrueOf(w));
  int identEnd = text(k22, 44, y + 35, w.ident, flown ? navInk : ink);
  int nameEnd = directRowRight;
  if (there.known) {
    const char* distance = distanceText(there.nm);
    text(b15s, directRowRight, y + 24, distance, ink, Right);
    nameEnd = directRowRight - textWidth(b15s, distance) - 14;
    if (isfinite(there.bearing)) text(b13, directRowRight, y + 43, bearingText(there.bearing), dim, Right);
  }
  int nameX = identEnd + 14 > 128 ? identEnd + 14 : 128;
  const char* name = w.kind == NavaidPoint && findNavaid(w) >= 0 ? navaidPlaceName(unsigned(findNavaid(w)))
                     : w.kind == AirportPoint                     ? w.name
                                                                  : placeLine(w);
  textFit(b13, nameX, y + 24, nameEnd - nameX, name, ink);
  textFit(b13, nameX, y + 43, nameEnd - nameX, kindLine(w), dim);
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
// The head is the same in every state: the page's name (DIRECT-TO, or FLIGHT PLAN over the plan), what is
// flown now, End route while something is, and Close in the corner, as on every page. End route throws the
// route away, so it asks twice, as Clear plan does. Under it the ways to find a place, one row of cells over the
// list: the search field, Nearest, Recent and the plan, the open one lit.
constexpr int directFieldW = 236, directTabW = 88, directNearestX = directFieldW, directRecentX = directNearestX + directTabW,
              directPlanX = directRecentX + directTabW, directEndW = 116, directEndX = closeX - directEndW,
              directTabsMid = headH + directTabsH / 2;
static_assert(directPlanX + directTabW == directSplit, "the row of ways to find a place ends at the line down the page");
void drawDirectBar() {
  const char* about = "Choose where to fly";
  uint16_t aboutColour = leg.active ? navInk : dim;
  if (planInsertAt >= 0 && planInsertAt < plan.count && directTab != PlanList) {
    about = fmt("Choose a place to insert before %s", plan.points[planInsertAt].ident);
    aboutColour = ice;
  } else if (leg.active) {
    LegNow there = legTo(leg.to);
    about = there.known ? fmt("Flying to %s " DOT " %s", leg.to.ident, distanceText(there.nm)) : fmt("Flying to %s", leg.to.ident);
  }
  pageHead(directTab == PlanList ? "FLIGHT PLAN" : "DIRECT-TO", about, CloseDirect, leg.active ? directEndX : closeX, aboutColour);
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
