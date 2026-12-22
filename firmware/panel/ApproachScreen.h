#pragma once
// Instrument approaches from the card (approach/approaches.bin, made by tools/plates/pack.py).
// No chart is ever drawn. What a pilot needs off the plate is read from it and shown as text: the
// approaches an airport has, the minimums for this aircraft's category, the missed approach, the
// equipment each needs, and the frequencies. One key flies the chosen approach on the flight
// director: its legs from CIFP and a vertical path down to the minimums, then the missed approach.
// A Canadian approach flies the same way, on legs read off its plate; one whose fixes could not all be
// placed is listed and briefed, says what is missing, and is not flown.
//
// The menu's Approach key opens the nearest airports that have one, best approach first: the page
// for when the panel is what is left. Search finds any airport on the card by ident or name.
//
// The guidance is GPS only. An ILS is flown on its course and glidepath as GPS draws them, not on the
// localizer. The page says so wherever an approach needs a receiver the panel does not have.

#include <new>
#include "Psram.h"
#include "ApproachPack.h"
#include "Approach.h"
#include "VisualApproach.h"

FdInputs directorInputs();  // PanelActions.h
float modelYear();

// ---- State -----------------------------------------------------------------------------------------
enum ApproachView : uint8_t { NearestApproaches, AirportApproaches, ApproachDetail, SearchApproaches };
// The tabs of one approach (ApproachBrief.h).
enum DetailTab : uint8_t { BriefTab, LegsTab, ProfileTab, MinimumsTab, MissedTab, AirportTab };
constexpr int approachDetailTabs = 6;
constexpr unsigned approachNearCapacity = 5, approachRowsPerPage = 6;
constexpr int approachRowPitch = 64;  // The airport's list: six rows fill its card.
struct ApproachChoice {
  int16_t approach = -1;  // Best approach at that airport, or -1.
  char name[40] = "";
  char minimums[28] = "";  // "DA 770 " DOT " RVR 1800"
  char airportName[64] = "";
  char strip[56] = "";  // "CRS 164" DEG " " DOT " GP 3.00" DEG " " DOT " ISEA 110.30"
  float fieldFt = NAN;
  bool helicopters = false;  // Without one to offer: its only paths are helicopters'.
};
// An airport the search found: where it is in the pack, how well it matched, how far it is.
struct ApproachHit {
  uint16_t index;
  uint8_t rank;  // 0 the ident, 1 the ident begins with the text, 2 a word of the name does.
  float nauticalMiles;
};
constexpr unsigned approachHitCapacity = 24, approachHitsPerPage = 3;
struct ApproachPage {
  ApproachView view = NearestApproaches;
  char query[11] = "";
  ApproachHit hits[approachHitCapacity];
  unsigned hitCount = 0;
  int hitPage = 0;
  approachpack::Near near[approachNearCapacity]{};
  ApproachChoice best[approachNearCapacity];
  unsigned nearCount = 0;
  uint32_t nearAt = 0;
  int nearSelected = 0;
  int listPage = 0;
  int selected = -1;  // Approach in `browsed`.
  int from = 0;       // Where to join: a transition, then straight in, then vectors to final.
  int tab = BriefTab;  // Of the approach open in detail.
  int legsPage = 0;
  bool confirmStop = false;
  Page back = Instrument;  // The page to go back to.
};
ApproachPage approachPage;
approachpack::Airport browsed;  // The airport the page shows.

// The approach being flown. It keeps its own copy of what the panel shows, so the page can browse
// another airport meanwhile.
struct FlownApproach {
  approach::Flyer flyer;
  approach::Guidance guide;
  char airport[8] = "", name[48] = "", minimums[28] = "", missed[200] = "";
  float missedAltitudeFt = NAN;  // Where the missed approach climbs to.
  int16_t index = -1;            // In the pack's airports, and the approach in that airport.
  int16_t approachIndex = -1;
  uint8_t shownStep = 255;       // The step `leg` was last pointed at.
  Waypoint legTo{};              // What `leg` was set to: another one chosen ends the approach.
  bool legActive = false;
  bool wasMissed = false, wasBelow = false;
  uint32_t minimumsAt = 0, missedAt = 0;  // When each was announced.
  // Callouts. Each is armed above the minimums and said once on the way down past its height; it is
  // armed again only 150 ft above, so holding level at an MDA never repeats one.
  bool approachingArmed = false, minimumsArmed = false;
  const char* call = nullptr;
  uint32_t callAt = 0;
  // GLIDEPATH (Approach.h), only where the path is the approach's own vertical guidance, flown to a DA.
  approach::PathCaution pathCaution;
  bool pathGuided = false;
  // The path withdrawn for want of a GPS fix: since when the position has been reckoned, and whether
  // that has lasted longer than a dropout.
  uint32_t reckonedSince = 0;
  bool pathLost = false;
};
// How long the path outlasts the GPS fix: a dropout's few seconds, not a reckoned approach.
constexpr uint32_t pathReckonMs = 5000;
FlownApproach flown;
bool approachFlown() { return flown.flyer.active; }
bool approachInbound() {
  return flown.flyer.active && !flown.flyer.missed;
}
// The approach callout due now, for the alerts (PanelAlerts.h) to show and say: for 2.5 s after it falls due.
constexpr uint32_t approachCallMs = 2500;
const char* approachCallout(uint32_t now) {
  return flown.flyer.active && flown.call && now - flown.callAt < approachCallMs ? flown.call : nullptr;
}
// On the final and well below its path, for the GLIDEPATH caution (PanelAlerts.h).
bool approachBelowPath() { return flown.flyer.active && flown.guide.valid && flown.pathCaution.on; }
// On the final before a step-down fix, one whose altitude is above the minimums: how far below that altitude
// the aircraft is, the altitude and the fix (ALTITUDE, PanelAlerts.h). NAN off such a segment, in the missed
// approach, and after the last step, where the descent below the MDA is the pilot's, with the runway in
// sight.
void approachStepFloor(const Shown& s, float& belowFt, float& floorFt, const char*& fix) {
  belowFt = floorFt = NAN;
  fix = "";
  const approach::Flyer& f = flown.flyer;
  if (!f.active || !flown.guide.valid || !flown.guide.onFinal || flown.guide.missed || !s.alt ||
      f.step >= f.procedure.count)
    return;
  const approach::Step& step = f.procedure.steps[f.step];
  float floor = approach::floorOf(step);
  if (!isfinite(floor) || !(floor > f.minimums.altitudeFt)) return;
  belowFt = floor - s.altFt;
  floorFt = floor;
  fix = step.fix;
}
float approachPathFt() { return flown.flyer.active && flown.guide.onFinal ? flown.guide.pathAltitudeFt : NAN; }
bool approachPathLost() {
  return flown.flyer.active && flown.guide.onFinal && flown.pathLost;
}
// The aircraft's approach category, from the VREF in its profile (taken from its flight manual). Charts
// print minimums for A to D; the pack carries those four.
uint8_t approachCategory() {
  uint8_t c = categoryForKt(aircraft.approachKt);
  return c > 3 ? 3 : c;
}

// ---- Reading the pack --------------------------------------------------------------------------------
// Every approach with a path to fly can be flown: an RNP AR or special one, or one for helicopters, too. The
// panel does not decide what the crew is authorized for; the brief and the list say what each one needs.
inline bool flyable(const approachpack::Airport& a, unsigned k) {
  using namespace approachpack;
  if (k >= a.block->approaches || !a.usable[k]) return false;
  return a.approaches[k].flags & Coded;
}
// One the Nearest list may offer without being asked: an aeroplane's public approach, before any that needs an
// authorization; never a helicopter's.
inline int offerRank(const approachpack::Approach& p) {
  using namespace approachpack;
  if (p.flags & CopterOnly) return -1;
  return p.kind == approachpack::Instrument && !(p.flags & NeedsAuthorization) ? 0 : 1;
}
inline float approachFieldFt(const approachpack::Airport& a, const approachpack::Approach& p) {
  return p.tdzeFt != -32768 ? p.tdzeFt : a.entry().elevationFt;
}
// Decision-altitude minimums need vertical guidance the procedure itself provides: a glideslope or GLS, or
// an RNAV path. A localizer, VOR or NDB approach is flown to its MDA, even where the plate draws an
// advisory descent angle.
inline bool flownVertically(const approachpack::Approach& p) {
  using namespace approachpack;
  return (p.flags & VerticalPath) && (p.type == Ils || p.type == Gls || p.type == Rnav || p.type == RnavRnp ||
                                      p.type == Gps || p.type == Visual);
}
// An ILS whose glideslope angle was not read off the plate: the panel has no path to fly, so it gives the
// localizer's minimums, and says so wherever an ILS's would be expected.
inline bool ilsWithoutPath(const approachpack::Approach& p) {
  return p.type == approachpack::Ils && !flownVertically(p);
}
// "DA 770 " DOT " RVR 1800", "MDA 1100 " DOT " 1 SM" ("LOC MDA 980 ..." on an ILS without its angle), or ""
// without minimums.
void minimumsLine(char* out, size_t size, const approachpack::Airport& a, const approachpack::Approach& p) {
  approach::Minimums m = approach::chooseMinimums(a, p, approachCategory(), flownVertically(p));
  if (!isfinite(m.altitudeFt)) {
    // A visual approach has none: it is flown with the runway in sight, and the strip says so.
    snprintf(out, size, "%s", p.type == approachpack::Visual ? "Runway in sight" : "");
    return;
  }
  char vis[16];
  approachpack::formatVisibility(vis, sizeof(vis), m.visibility);
  // A visibility in miles says so, as the brief does: a bare "1" after the MDA read as part of it.
  snprintf(out, size, "%s%s %ld%s%s%s", ilsWithoutPath(p) && !m.decision ? "LOC " : "",
           m.decision ? "DA" : "MDA", lroundf(m.altitudeFt), *vis ? " " DOT " " : "", vis,
           *vis && !strstr(vis, "RVR") ? " SM" : "");
}
// The line under an approach callout: the minimums it is about, as the plate writes them ("DA 770", as the
// strip's MINIMUMS has them), or the missed approach's altitude. nullptr for anything else.
const char* approachCallDetail(const char* call) {
  const approach::Minimums& m = flown.flyer.minimums;
  const char* kind = m.decision ? "DA" : "MDA";
  if (!strcmp(call, "APPROACHING MINIMUMS") && isfinite(m.altitudeFt) && shown.alt)
    return fmt("%ld ft above %s %ld",
               steadyFigure(detailFigures.aboveMinimumsFt, fmaxf(0, shown.altFt - m.altitudeFt), 10), kind,
               lroundf(m.altitudeFt));
  if (!strcmp(call, "MINIMUMS") && isfinite(m.altitudeFt)) return fmt("%s %ld", kind, lroundf(m.altitudeFt));
  if (!strcmp(call, "MISSED APPROACH"))
    return isfinite(flown.missedAltitudeFt) ? fmt("Climb to %s", thousands(lroundf(flown.missedAltitudeFt)))
                                            : "Climb";
  return nullptr;
}
// Height of the minimums above the field: how good an approach is. Large when unknown.
float approachHeight(const approachpack::Airport& a, unsigned k) {
  const approachpack::Approach& p = a.approaches[k];
  approach::Minimums m = approach::chooseMinimums(a, p, approachCategory(), flownVertically(p));
  float h = isfinite(m.altitudeFt) ? m.altitudeFt - approachFieldFt(a, p) : 5000;
  return h;
}
int bestApproach(const approachpack::Airport& a) {
  for (int rank = 0; rank <= 1; rank++) {
    int best = -1;
    float lowest = INFINITY;
    for (unsigned k = 0; k < a.block->approaches; k++) {
      if (!flyable(a, k) || offerRank(a.approaches[k]) != rank) continue;
      float h = approachHeight(a, k);
      if (h < lowest) {
        lowest = h;
        best = int(k);
      }
    }
    if (best >= 0) return best;
  }
  return -1;
}
// Why an airport has nothing to offer: its approaches are briefs without a path, or for helicopters.
bool onlyHelicopters(const approachpack::Airport& a) {
  bool any = false;
  for (unsigned k = 0; k < a.block->approaches; k++) {
    if (!flyable(a, k)) continue;
    if (!(a.approaches[k].flags & approachpack::CopterOnly)) return false;
    any = true;
  }
  return any;
}
// The approach's name as the plate prints it, else its type and runway.
void approachName(char* out, size_t size, const approachpack::Airport& a, const approachpack::Approach& p) {
  const char* n = a.text(p.name);
  if (*n)
    snprintf(out, size, "%s", n);
  else if (p.runway >= 0) {
    char rw[5];
    approachpack::name<4>(rw, a.runways[p.runway].name);
    snprintf(out, size, "%s RWY %s", approachpack::typeName(p.type), rw);
  } else
    snprintf(out, size, "%s", approachpack::typeName(p.type));
}
// The approach's figures on one line: final course, path, navaid.
void approachStrip(char* out, size_t size, const approachpack::Approach& p) {
  *out = 0;
  auto add = [&](const char* s) { snprintf(out + strlen(out), size - strlen(out), "%s%s", *out ? "  " DOT "  " : "", s); };
  if (p.finalCourse10 != approachpack::noCourse) add(fmt("CRS %s" DEG, heading3(p.finalCourse10 / 10.f)));
  if (p.pathAngle100)
    add(fmt("%s %.2f" DEG, p.type == approachpack::Ils ? "GS" : flownVertically(p) ? "GP" : "VDA", p.pathAngle100 / 100.f));
  bool rnav = p.type == approachpack::Rnav || p.type == approachpack::RnavRnp || p.type == approachpack::Gps;
  if (p.navFrequency && *p.navIdent && !rnav)
    add(p.navFrequency & 0x8000 ? fmt("%.6s %u", p.navIdent, unsigned(p.navFrequency & 0x7FFF))
                                : fmt("%.6s %u.%02u", p.navIdent, unsigned(p.navFrequency / 100), unsigned(p.navFrequency % 100)));
}
// The navigation database's name for an airport, by ident.
const char* airportNameOf(const char* ident) {
  int lo = 0, hi = int(navdata::airportCount) - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    const navdata::Airport& a = navdata::airports[navdata::airportsByIdent[mid]];
    int order = strcmp(a.ident, ident);
    if (!order) return navdata::airportNames + a.name;
    if (order < 0)
      lo = mid + 1;
    else
      hi = mid - 1;
  }
  return "";
}
float airportVariation(const approachpack::Airport& a);
// An airport of the pack, with a visual approach to each of its runways after its own (VisualApproach.h).
bool loadAirport(int index, approachpack::Airport& a) {
  if (!approachpack::load(index, a)) return false;
  visual::addVisuals(a, airportVariation(a));
  return a.data != nullptr;
}
bool browse(int index) {
  if (browsed.index == index && browsed.data) return true;
  approachPage.selected = -1;
  approachPage.listPage = 0;
  return index >= 0 && loadAirport(index, browsed);
}

// The nearest airports with an approach, each with its best one. An airport already listed keeps its
// summary: only one that joins the list is read from the card.
void refreshApproachNearest() {
  ApproachPage& pg = approachPage;
  pg.nearAt = frameNow ? frameNow : 1;
  const Shown& s = shown;
  if (!approachpack::pack.open || s.placeSource == PositionSource::None) {
    pg.nearCount = 0;
    return;
  }
  approachpack::Near was[approachNearCapacity];
  ApproachChoice kept[approachNearCapacity];
  unsigned wasCount = pg.nearCount;
  for (unsigned i = 0; i < wasCount; i++) {
    was[i] = pg.near[i];
    kept[i] = pg.best[i];
  }
  int selectedIndex = pg.nearSelected < int(wasCount) ? pg.near[pg.nearSelected].index : -1;
  pg.nearCount = approachpack::nearest(s.placeLatitude, s.placeLongitude, pg.near, approachNearCapacity, 400);
  pg.nearSelected = 0;
  for (unsigned i = 0; i < pg.nearCount; i++) {
    if (pg.near[i].index == selectedIndex) pg.nearSelected = int(i);
    bool found = false;
    for (unsigned j = 0; j < wasCount && !found; j++)
      if (was[j].index == pg.near[i].index) {
        pg.best[i] = kept[j];
        found = true;
      }
    if (found) continue;
    ApproachChoice c;
    const approachpack::PackAirport& e = approachpack::pack.airports[pg.near[i].index];
    snprintf(c.airportName, sizeof(c.airportName), "%s", airportNameOf(e.ident));
    c.fieldFt = e.elevationFt;
    approachpack::Airport a;
    if (loadAirport(pg.near[i].index, a)) {
      if (*a.name()) snprintf(c.airportName, sizeof(c.airportName), "%s", a.name());
      int k = bestApproach(a);
      if (k >= 0) {
        const approachpack::Approach& p = a.approaches[k];
        c.approach = int16_t(k);
        approachName(c.name, sizeof(c.name), a, p);
        minimumsLine(c.minimums, sizeof(c.minimums), a, p);
        approachStrip(c.strip, sizeof(c.strip), p);
        c.fieldFt = approachFieldFt(a, p);
      } else {
        c.helicopters = onlyHelicopters(a);
      }
      a.release();
    }
    pg.best[i] = c;
  }
}

// ---- Search --------------------------------------------------------------------------------------------
// The airports on the card for typed text, as direct-to finds places: the ident first ("YYZ" finds CYYZ, the
// national prefix optional), then those it begins, then a word of the name from three letters; the nearest first
// within each. Only airports with an approach are on the card.
void searchApproachAirports() {
  ApproachPage& pg = approachPage;
  pg.hitCount = 0;
  pg.hitPage = 0;
  size_t n = strlen(pg.query);
  if (!n || !approachpack::pack.open) return;
  const Shown& s = shown;
  bool here = s.placeSource != PositionSource::None;
  for (uint32_t i = 0; i < approachpack::pack.count; i++) {
    const approachpack::PackAirport& e = approachpack::pack.airports[i];
    if (!e.approachCount) continue;
    char ident[9];
    approachpack::name<8>(ident, e.ident);
    size_t len = strlen(ident);
    bool national = len == 4 && strchr("KCP", ident[0]);
    uint8_t rank;
    if (!strcmp(ident, pg.query) || (national && !strcmp(ident + 1, pg.query)))
      rank = 0;
    else if (!strncmp(ident, pg.query, n) || (national && n >= 2 && !strncmp(ident + 1, pg.query, n)))
      rank = 1;
    else if (n >= 3 && nameHasWord(airportNameOf(ident), pg.query, n))
      rank = 2;
    else
      continue;
    ApproachHit hit{uint16_t(i), rank, here ? roughNm(s.placeLatitude, s.placeLongitude, e.latitude, e.longitude) : 0};
    auto before = [](const ApproachHit& a, const ApproachHit& b) {
      return a.rank != b.rank ? a.rank < b.rank : a.nauticalMiles < b.nauticalMiles;
    };
    if (pg.hitCount == approachHitCapacity && !before(hit, pg.hits[pg.hitCount - 1])) continue;
    unsigned at = pg.hitCount < approachHitCapacity ? pg.hitCount++ : approachHitCapacity - 1;
    for (; at > 0 && before(hit, pg.hits[at - 1]); at--) pg.hits[at] = pg.hits[at - 1];
    pg.hits[at] = hit;
  }
}
void approachSearchKey(char c) {
  ApproachPage& pg = approachPage;
  size_t length = strlen(pg.query);
  if (length + 1 >= sizeof(pg.query) || (c == ' ' && (!length || pg.query[length - 1] == ' '))) return;
  pg.query[length] = c;
  pg.query[length + 1] = 0;
  searchApproachAirports();
}
void approachSearchBackspace() {
  ApproachPage& pg = approachPage;
  size_t length = strlen(pg.query);
  if (length) pg.query[length - 1] = 0;
  searchApproachAirports();
}
// An airport chosen anywhere on the page: its approaches, the best one marked.
void openApproachAirport(int index) {
  ApproachPage& pg = approachPage;
  if (!browse(index)) return;
  pg.view = AirportApproaches;
  pg.selected = bestApproach(browsed);
  pg.listPage = pg.selected >= 0 ? pg.selected / int(approachRowsPerPage) : 0;
}

// ---- Flying one -------------------------------------------------------------------------------------
// The joining choices: each transition, then straight in, then vectors to final.
inline int joinChoices(const approachpack::Approach& p) {
  return (p.flags & approachpack::Coded ? p.transitionCount + 1 : 1) + 1;
}
const char* joinName(const approachpack::Airport& a, const approachpack::Approach& p, int choice) {
  int transitions = p.flags & approachpack::Coded ? p.transitionCount : 0;
  if (choice < transitions) {
    char n[7];
    approachpack::name<6>(n, a.transitions[p.transitionFirst + choice].name);
    return fmt("From %s", n);
  }
  if (choice == transitions) {
    // An approach with no coded legs (a charted visual) has no fix of its own to name, and a visual built
    // from the runway's has only the runway's line.
    if (!(p.flags & approachpack::Coded) || !p.finalCount || p.type == approachpack::Visual)
      return "Straight in";
    char n[7];
    approachpack::name<6>(n, a.legs[p.finalFirst].fix);
    return *n ? fmt("Direct %s", n) : "Straight in";
  }
  return "Vectors to final";
}
float airportVariation(const approachpack::Airport& a);
// The approach as the panel flies it, from the final on (no transition): built once per approach into a
// few KB of PSRAM kept for the purpose: what the Brief and Profile tabs read the missed approach's climb from,
// and what a key press checks the aircraft against to say whether it is already on the final.
const approach::Procedure* builtFinal(const approachpack::Airport& a, unsigned k) {
  static approach::Procedure* store = nullptr;
  static int airport = -1, approachIndex = -1;
  static uint32_t packOpen = 0;
  static bool ok = false;
  if (!store) store = static_cast<approach::Procedure*>(psram::take(sizeof(approach::Procedure)));
  if (!store || !a.block || k >= a.block->approaches) return nullptr;
  if (airport == int(a.index) && approachIndex == int(k) && packOpen == approachpack::closings) return ok ? store : nullptr;
  new (store) approach::Procedure();
  const approachpack::Approach& p = a.approaches[k];
  float variation = airportVariation(a);
  ok = (p.flags & approachpack::Coded) && approach::buildCoded(*store, a, k, -1, variation) && store->count;
  airport = int(a.index);
  approachIndex = int(k);
  packOpen = approachpack::closings;
  return ok ? store : nullptr;
}
// Whether the aircraft is already on this approach's final: alongside one of its legs and going its way.
bool onFinalOf(const approachpack::Airport& a, const approachpack::Approach& p) {
  const Shown& s = shown;
  if (s.placeSource == PositionSource::None || !s.course) return false;
  const approach::Procedure* built = builtFinal(a, unsigned(&p - a.approaches));
  return built && approach::joinStep(*built, 0, s.placeLatitude, s.placeLongitude, s.courseTrue) > 0;
}
// Vectors to final when the aircraft is already on the final, else the transition that starts nearest it,
// else straight in.
int defaultJoin(const approachpack::Airport& a, const approachpack::Approach& p) {
  int transitions = p.flags & approachpack::Coded ? p.transitionCount : 0;
  const Shown& s = shown;
  int best = transitions;
  if (s.placeSource == PositionSource::None) return best;
  if (onFinalOf(a, p)) return transitions + 1;
  if (!transitions) return best;
  float bestNm = INFINITY;
  for (int t = 0; t < transitions; t++) {
    const approachpack::Transition& tr = a.transitions[p.transitionFirst + t];
    if (!tr.legCount) continue;
    const approachpack::Leg& first = a.legs[tr.legFirst];
    if (!isfinite(first.latitude)) continue;
    float nm = float(directLeg(s.placeLatitude, s.placeLongitude, first.latitude, first.longitude).nauticalMiles);
    if (nm < bestNm) {
      bestNm = nm;
      best = t;
    }
  }
  return best;
}
float airportVariation(const approachpack::Airport& a) {
  const approachpack::PackAirport& e = a.entry();
  if (e.variation10) return e.variation10 / 10.f;
  float v = magneticVariation(e.latitude, e.longitude, 0, modelYear());
  return isfinite(v) ? v : 0;
}
// The missed approach's altitude: the highest it climbs to.
float missedAltitude(const approach::Procedure& p) {
  float best = NAN;
  for (unsigned i = p.missedFirst >= 0 ? unsigned(p.missedFirst) : p.count; i < p.count; i++) {
    const approach::Step& s = p.steps[i];
    if (s.altitude1 != approach::noAltitude && !(s.altitude1 <= best)) best = s.altitude1;
  }
  return best;
}
// How far it is from the fix `leg` points at to the end of the approach, the missed approach point (else the last
// step before the missed approach), straight from fix to fix: for the clock's arrival (minutesToEnd,
// FlightScreen.h). A hold or an arc on the way is counted as the line between its fixes. NAN in the missed
// approach, or on vectors with no fix ahead.
float approachRestNm() {
  if (!approachInbound()) return NAN;
  const approach::Procedure& p = flown.flyer.procedure;
  int end = p.missedPoint >= 0 ? p.missedPoint : p.missedFirst > 0 ? p.missedFirst - 1 : int(p.count) - 1;
  int from = -1;
  for (int i = flown.flyer.step; i < int(p.count) && from < 0; i++)
    if (isfinite(p.steps[i].x)) from = i;
  if (from < 0) return NAN;
  float rest = 0, x = p.steps[from].x, y = p.steps[from].y;
  for (int i = from + 1; i <= end; i++) {
    const approach::Step& s = p.steps[i];
    if (s.missed || !isfinite(s.x)) continue;
    rest += hypotf(s.x - x, s.y - y);
    x = s.x, y = s.y;
  }
  return rest;
}
// Point `leg` at the step's fix, so the map and the bearing marks show where the approach goes next.
void pointLegAtStep() {
  const approach::Procedure& p = flown.flyer.procedure;
  const approach::Step& s = p.steps[flown.flyer.step];
  flown.shownStep = flown.flyer.step;
  // A step that ends at no fix (a climb to an altitude, a heading) shows the next fix there is.
  const approach::Step* to = &s;
  for (unsigned i = flown.flyer.step + 1u; i < p.count && !isfinite(to->x); i++) to = &p.steps[i];
  if (!isfinite(to->x)) {  // Vectors from here on: the last fix stays.
    flown.legTo = leg.to;
    flown.legActive = leg.active;
    return;
  }
  Waypoint w{};
  snprintf(w.ident, sizeof(w.ident), "%s", *to->fix ? to->fix : "FIX");
  snprintf(w.name, sizeof(w.name), "%s %s", flown.airport, flown.name);
  p.toEarth(to->x, to->y, w.latitude, w.longitude);
  w.kind = FixPoint;
  leg = ActiveLeg{};
  leg.active = true;
  leg.to = w;
  leg.planIndex = -1;
  const approach::Step* before = nullptr;
  for (int i = int(flown.flyer.step) - 1; i >= 0 && !before; i--)
    if (isfinite(p.steps[i].x)) before = &p.steps[i];
  if (before && to == &s && s.lineFromPrevious)
    p.toEarth(before->x, before->y, leg.fromLatitude, leg.fromLongitude);
  else if (shown.placeSource != PositionSource::None) {
    leg.fromLatitude = shown.placeLatitude;
    leg.fromLongitude = shown.placeLongitude;
  } else
    leg.originPending = true;
  leg.lengthNm = float(directLeg(leg.fromLatitude, leg.fromLongitude, w.latitude, w.longitude).nauticalMiles);
  flown.legTo = leg.to;
  flown.legActive = true;
}
bool flyApproach(unsigned k, int choice) {
  using namespace approachpack;
  const Airport& a = browsed;
  if (!a.data || !flyable(a, k) || shown.placeSource == PositionSource::None) return false;
  const Approach& p = a.approaches[k];
  new (&flown) FlownApproach();
  approach::Flyer& f = flown.flyer;
  int transitions = p.flags & Coded ? p.transitionCount : 0;
  float variation = airportVariation(a);
  bool built = approach::buildCoded(f.procedure, a, k, choice < transitions ? choice : -1, variation);
  if (!built || !f.procedure.count) {
    flown.flyer.active = false;
    return false;
  }
  f.procedure.circuitJoin = p.type == approachpack::Visual;
  f.minimums = approach::chooseMinimums(a, p, approachCategory(), flownVertically(p));
  // A visual's path has no decision altitude, and is the approach's own: well below it is as much a
  // GLIDEPATH.
  flown.pathGuided = flownVertically(p) && (f.minimums.decision || p.type == approachpack::Visual) &&
                     !f.procedure.advisoryPath;
  f.start(shown.placeLatitude, shown.placeLongitude);
  if (choice > transitions) f.vectorsToFinal(shown.placeLatitude, shown.placeLongitude, shown.course ? shown.courseTrue : NAN);
  snprintf(flown.airport, sizeof(flown.airport), "%s", a.entry().ident);
  approachName(flown.name, sizeof(flown.name), a, p);
  minimumsLine(flown.minimums, sizeof(flown.minimums), a, p);
  snprintf(flown.missed, sizeof(flown.missed), "%s", a.text(p.missedText));
  flown.missedAltitudeFt = missedAltitude(f.procedure);
  flown.index = int16_t(a.index);
  flown.approachIndex = int16_t(k);
  // The director flies it: NAV on the approach's course, and the first altitude to keep.
  FdInputs in = directorInputs();
  setBothAxes(in);
  pointLegAtStep();
  return true;
}
// One approach of `browsed`, in detail, on its brief.
void openApproachDetail(int k) {
  ApproachPage& pg = approachPage;
  if (k < 0 || !browsed.data || k >= int(browsed.block->approaches)) return;
  bool same = pg.view == ApproachDetail && pg.selected == k;
  pg.view = ApproachDetail;
  pg.selected = k;
  pg.listPage = k / int(approachRowsPerPage);
  pg.legsPage = 0;
  if (!same) pg.tab = BriefTab;
  pg.from = flown.flyer.active && flown.index == browsed.index && flown.approachIndex == k ? pg.from
                                                                                         : defaultJoin(browsed, browsed.approaches[k]);
}
// The menu's Approach key, from the flight display or the map: the approach being flown, else the
// nearest airports with one. Close goes back to the page it came from.
void openApproach() {
  ApproachPage& pg = approachPage;
  pg.back = page == MapPage ? MapPage : Instrument;
  pg.confirmStop = false;
  page = Approaches;
  observe();
  if (flown.flyer.active && browse(flown.index)) {
    openApproachDetail(flown.approachIndex);
  } else
    pg.view = NearestApproaches;
  refreshApproachNearest();
}
void stopApproach() {
  flown.flyer.stop();
  flown.guide = approach::Guidance{};
  if (director.on && director.vertical == FlightDirector::Glidepath) director.selectAltitude(directorInputs(), true);
  leg = ActiveLeg{};
}
// Go around now: the missed approach from here, climbing.
void goAroundApproach() {
  if (!flown.flyer.active || shown.placeSource == PositionSource::None) return;
  flown.flyer.goAround(shown.placeLatitude, shown.placeLongitude);
}

// Once a frame, after the position is settled: the guidance, the leg the displays show, and what the
// director is asked for.
void stepApproach(uint32_t now) {
  FlownApproach& fa = flown;
  if (!fa.flyer.active) return;
  const Shown& s = shown;
  if (s.placeSource == PositionSource::None) {
    fa.guide = approach::Guidance{};
    fa.pathCaution.reset();
    return;
  }
  // A direct-to or a route chosen meanwhile replaces the approach.
  if (leg.active != fa.legActive || (leg.active && !sameWaypoint(leg.to, fa.legTo))) {
    fa.flyer.stop();
    fa.guide = approach::Guidance{};
    return;
  }
  float groundKt = s.gs ? s.gsKt : s.tas ? s.tasKt : 90;
  fa.guide = fa.flyer.update(s.placeLatitude, s.placeLongitude, s.alt ? s.altFt : NAN, groundKt);
  // The path is worked out from the GPS's position. Dead reckoning keeps the course, for the missed
  // approach, but its error along the final is height on the path: a mile is 300 ft. So the path goes
  // once the fix has been gone longer than a dropout; the director holds the altitude, and the strip and
  // its card say why. It comes back with the fix.
  if (s.placeSource == PositionSource::Gps)
    fa.reckonedSince = 0;
  else if (!fa.reckonedSince)
    fa.reckonedSince = now ? now : 1;
  fa.pathLost = fa.reckonedSince && now - fa.reckonedSince >= pathReckonMs;
  if (fa.pathLost) fa.guide.pathAltitudeFt = fa.guide.pathFpm = NAN;
  const approach::Guidance& g = fa.guide;
  fa.pathCaution.update(g, fa.flyer.procedure, fa.pathGuided, s.alt ? s.altFt : NAN, s.vs ? s.vsFpm : NAN, now);
  if (fa.flyer.step != fa.shownStep) pointLegAtStep();
  if (g.belowMinimums && !fa.wasBelow) fa.minimumsAt = now ? now : 1;
  fa.wasBelow = g.belowMinimums;
  bool missedStarted = g.missed && !fa.wasMissed;
  fa.wasMissed = g.missed;
  if (missedStarted) fa.missedAt = now ? now : 1;
  // The callouts a pilot expects on the way down: 100 ft above the minimums, at them, and the missed
  // approach when it begins. Said once each; spoken by the alert voice, shown as an advisory.
  auto call = [&](const char* what) {
    fa.call = what;
    fa.callAt = now;
  };
  const approach::Minimums& mins = fa.flyer.minimums;
  if (g.onFinal && !g.pastMissedPoint && isfinite(mins.altitudeFt) && s.alt) {
    float above = s.altFt - mins.altitudeFt;
    if (above > 150) fa.approachingArmed = fa.minimumsArmed = true;
    if (fa.approachingArmed && above <= 100 && !g.belowMinimums) {
      fa.approachingArmed = false;
      call("APPROACHING MINIMUMS");
    }
  }
  if (g.belowMinimums && fa.minimumsArmed && !g.pastMissedPoint) {
    fa.minimumsArmed = fa.approachingArmed = false;
    call("MINIMUMS");
  }
  if (missedStarted) call("MISSED APPROACH");
  if (!director.on) return;
  FdInputs in = directorInputs();
  if (director.lateral != FlightDirector::Nav && in.leg) director.selectNav(in);
  if (missedStarted) {
    // Climb away at the climb speed, to the missed approach's altitude.
    if (isfinite(fa.missedAltitudeFt)) director.selectedAltitude = int(lroundf(fa.missedAltitudeFt));
    director.levelChange = true;
    director.selectAltitude(in, false);
    return;
  }
  // A minimum descent altitude is a floor: the path is followed down to it, then the altitude is held
  // there to the missed approach point.
  const approach::Minimums& m = fa.flyer.minimums;
  bool aboveFloor = m.decision || !isfinite(m.altitudeFt) || (isfinite(g.pathAltitudeFt) && g.pathAltitudeFt > m.altitudeFt + 20);
  if (director.vertical == FlightDirector::Glidepath) {
    if (aboveFloor) return;  // Down the path, the missed approach's altitude set.
    director.selectedAltitude = int(lroundf(m.altitudeFt));
    director.selectAltitude(in, false);
    return;
  }
  // Join the path from below or level with it, never from far above; and only established on the final,
  // the runway ahead: a turn onto the final from the wrong side, or a pass over the field, never takes it.
  float trackOff = s.course ? fabsf(remainderf(s.courseTrue - g.desiredTrack, 360)) : NAN;
  bool inbound = g.thresholdNm > 0 && trackOff < 45 && fabsf(g.crossTrackNm) < 1;
  if (g.onFinal && inbound && aboveFloor && isfinite(g.pathAltitudeFt) && isfinite(in.altitudeFt) &&
      g.pathAltitudeFt - in.altitudeFt <= 60 && in.altitudeFt - g.pathAltitudeFt < 300 &&
      director.selectPath(in)) {
    if (isfinite(fa.missedAltitudeFt)) director.selectedAltitude = int(lroundf(fa.missedAltitudeFt));
    return;
  }
  // The path lost on the final: held where it went, never on down to the minimums without it.
  if (g.onFinal && fa.pathLost) return;
  // High on the final: down at the path's own rate and 500 fpm more, never steeper than 1,200 fpm, so the
  // path is met from above and joined before the minimums. At the path's rate it would be followed down to
  // the runway as high as it began.
  if (g.onFinal && inbound && aboveFloor && isfinite(g.pathAltitudeFt) && isfinite(g.pathFpm) &&
      isfinite(in.altitudeFt) && in.altitudeFt - g.pathAltitudeFt >= 300)
    director.setRate(int(fminf(1200, -g.pathFpm + 500)));
  // Below the path on the final: level, and the path comes down to the aircraft and is joined from below.
  // Down to the minimums from there would take it further under the path, toward the ground the path clears.
  if (g.onFinal && inbound && isfinite(g.pathAltitudeFt) && isfinite(in.altitudeFt) &&
      g.pathAltitudeFt - in.altitudeFt > 60 && !g.pastMissedPoint) {
    if (director.vertical != FlightDirector::Altitude && director.vertical != FlightDirector::Pitch)
      director.selectAltitude(in, true);
    return;
  }
  // Past the missed approach point no lower: the runway is in sight and flown by eye, or the missed approach
  // is about to be flown.
  if (g.pastMissedPoint) {
    if (director.vertical != FlightDirector::Glidepath && director.vertical != FlightDirector::Pitch &&
        isfinite(in.altitudeFt) && director.selectedAltitude < in.altitudeFt - 50)
      director.selectAltitude(in, true);
    return;
  }
  // Otherwise the altitude to be at now: a constraint, the minimums, the missed approach's.
  if (isfinite(g.targetAltitudeFt) && int(lroundf(g.targetAltitudeFt)) != director.selectedAltitude) {
    director.selectedAltitude = int(lroundf(g.targetAltitudeFt));
    if (director.vertical != FlightDirector::Pitch) director.selectAltitude(in, false);
  }
}

// ---- Drawing ----------------------------------------------------------------------------------------
// Words in lines no wider than `width`, at most `maxLines`; what does not fit ends in "...". Returns
// the lines written.
int wrapText(const Font& f, int x, int y, int width, int pitch, const char* s, uint16_t c, int maxLines) {
  int lines = 0;
  char line[160], trial[164];
  while (*s && lines < maxLines) {
    while (*s == ' ') s++;
    size_t len = 0;
    const char* rest = s;
    for (;;) {
      const char* word = rest;
      while (*word == ' ') word++;
      if (!*word) {
        rest = word;
        break;
      }
      const char* end = word;
      while (*end && *end != ' ') end++;
      size_t wordLen = size_t(end - word), add = (len ? 1 : 0) + wordLen;
      if (len + add >= sizeof(line)) {
        if (len) break;
        wordLen = add = sizeof(line) - 1;  // One word longer than a line: cut.
      }
      memcpy(trial, line, len);
      if (len) trial[len] = ' ';
      memcpy(trial + len + (len ? 1 : 0), word, wordLen);
      trial[len + add] = 0;
      if (len && textWidth(f, trial) > width) break;
      memcpy(line, trial, len + add + 1);
      len += add;
      rest = word + wordLen;
    }
    if (!len) break;
    while (*rest == ' ') rest++;
    if (lines + 1 == maxLines && *rest) {
      // The last line, with more to say: cut it to leave room for the dots, on a character boundary.
      for (;;) {
        snprintf(trial, sizeof(trial), "%.*s...", int(len), line);
        if (!len || textWidth(f, trial) <= width) break;
        do len--;
        while (len > 0 && (line[len] & 0xC0) == 0x80);
      }
      text(f, x, y + lines * pitch, trial, c);
    } else {
      line[len] = 0;
      text(f, x, y + lines * pitch, line, c);
    }
    lines++;
    s = rest;
  }
  return lines;
}
// The runway-and-path symbol of the menu's Approach key: a runway in perspective, its centre line,
// and the path coming down to it. `k` scales it, as iconGear and iconGlide (2.4 on the menu).
inline void iconApproach(int x, int y, uint16_t c, uint16_t path, float k = 1) {
  auto at = [&](float v) { return int(lroundf(v * k)); };
  float w = .9f * fmaxf(1, k * .8f);
  stroke(x + at(-9), y + at(9), x + at(-3), y + at(-7), w, c);
  stroke(x + at(9), y + at(9), x + at(3), y + at(-7), w, c);
  stroke(x + at(-3), y + at(-7), x + at(3), y + at(-7), w, c);
  stroke(x, y + at(6), x, y + at(2), w, c);
  stroke(x, y + at(-1), x, y + at(-4), w, c);
  stroke(x + at(-13), y + at(-12), x + at(-4), y + at(-2), w * 1.2f, path);
}

// ---- The menu's Approach key (MenuScreen.h) --------------------------------------------------
// Lit, in the director's magenta, while an approach is flown.
inline bool approachMenuLit() {
  return approachFlown();
}
constexpr int menuApproachTextW = 208;  // The menu key's 232 less its margins.
// "Approach", or what is flown, short enough for the key: "Flying ILS Z 16R".
inline const char* approachMenuName() {
  if (!approachFlown()) return "Approaches";
  static char out[56];
  char name[48];
  snprintf(name, sizeof(name), "%s", flown.flyer.procedure.name);
  // The key's width keeps the type, the letter and the runway: "RNAV (GPS) Y RWY 16R" is "RNAV Y 16R".
  for (const char* cut : {"RWY ", "(GPS) ", "(GNSS) ", "(RNP) "}) {
    char* at = strstr(name, cut);
    if (at) memmove(at, at + strlen(cut), strlen(at + strlen(cut)) + 1);
  }
  snprintf(out, sizeof(out), "Flying %s", name);
  return textWidth(k22, out) <= menuApproachTextW ? out : "Flying approach";
}
// The line under it: what the key opens.
inline const char* approachMenuWords() {
  if (!approachFlown()) return "Nearest, search and the brief";
  return fmt("%s %s", flown.flyer.procedure.airport, flown.flyer.procedure.name);
}
// The head: what is flown, Go around and Stop while an approach is, and Close in the corner as on every
// page. Under it, as on direct-to, the ways to find an approach are one row of cells: the search field,
// Nearest, and the airport that is open.
constexpr int approachGoW = 108, approachStopW = 128, approachAirportX = directRecentX;
void approachHeader() {
  ApproachPage& pg = approachPage;
  bool flying = flown.flyer.active;
  pageHead("APPROACHES", flying ? fmt("Flying %s %s", flown.airport, flown.name) : "Brief one, then fly it", CloseApproach,
           flying ? closeX - approachGoW - approachStopW : closeX, flying ? navInk : dim);
  if (flying) {
    int x = headKey(closeX, approachStopW, pg.confirmStop ? "Confirm stop" : "Stop approach", ApproachStop, 0,
                    pg.confirmStop ? Danger : Plain);
    headKey(x, approachGoW, "Go around", ApproachGoAround, 0, flown.guide.missed ? Disabled : Plain);
  }
  constexpr int y = headH, h = directTabsH, mid = directTabsMid, fw = directFieldW;
  bool typing = pg.view == SearchApproaches, blink = (frameNow / 500) & 1;
  fill(0, y, fw + 1, h, typing ? selectedFill : keyFill);
  edge(0, y, fw + 1, h, white);
  if (typing) fill(1, y + h - 3, fw - 1, 2, ice);
  iconSearch(24, mid, typing ? ice : dim);
  if (typing && *pg.query) {
    int end = textMid(k22, 46, mid, pg.query, ink);
    if (blink) fill(end + 3, mid - 10, 2, 20, ice);
    iconCross(214, mid, dim);
    target(192, y, fw - 192, h, ApproachClear);
  } else {
    if (typing && blink) fill(46, mid - 10, 2, 20, ice);
    textMid(b15, typing ? 56 : 46, mid, typing ? "Ident or name" : "Search", typing ? faint : dim);
  }
  if (!typing) target(0, y, fw, h, ApproachTab, SearchApproaches);
  key(directNearestX, y, directTabW + 1, h, "Nearest", ApproachTab, NearestApproaches, pg.view == NearestApproaches ? Selected : Plain);
  key(approachAirportX, y, directTabW + 1, h, browsed.data ? browsed.entry().ident : "Airport", ApproachTab, AirportApproaches,
      !browsed.data ? Disabled : pg.view == AirportApproaches ? Selected : Plain);
  hline(approachAirportX + directTabW + 1, W, y + h - 1);
}
void noApproachData() {
  const char* why = !approachpack::pack.open ? "No approach data on the card."
                    : shown.placeSource == PositionSource::None ? "No GPS position yet."
                                                                 : "No instrument approach within 400 NM.";
  text(b15, W / 2, 258, why, dim, Centre);
  text(b13, W / 2, 282, !approachpack::pack.open ? "Copy approach/approaches.bin from tools/plates/pack.py."
                                                 : "Search finds any airport on the card.",
       faint, Centre);
}
// The pack's editions, for the search page: how current the plates and the coded data are.
const char* approachEdition() {
  const approachpack::Header& h = approachpack::pack.header;
  if (!approachpack::pack.open) return "";
  return *h.faaCycle && *h.capEdition ? fmt("Plates and procedures: CIFP %.4s " DOT " CAP %.4s", h.faaCycle, h.capEdition)
         : *h.faaCycle               ? fmt("Plates and procedures: CIFP %.4s", h.faaCycle)
                                     : fmt("Plates: CAP %.4s", h.capEdition);
}
// One airport the search found: ident, name, its approaches, and how far and which way.
void approachHitRow(int y, unsigned i, unsigned row, int right) {
  const ApproachPage& pg = approachPage;
  const approachpack::PackAirport& e = approachpack::pack.airports[pg.hits[i].index];
  char ident[9];
  approachpack::name<8>(ident, e.ident);
  bool isFlown = flown.flyer.active && flown.index == int(pg.hits[i].index);
  rowGround(0, y, right, directResultPitch - 1, false);
  int end = text(k22, 18, y + 34, ident, isFlown ? navInk : ink);
  const Shown& s = shown;
  int nameEnd = right - 44;
  if (s.placeSource != PositionSource::None) {
    DirectLeg to = directLeg(s.placeLatitude, s.placeLongitude, e.latitude, e.longitude);
    const char* nm = fmt("%.0f NM", float(to.nauticalMiles));
    text(b15s, right - 44, y + 24, nm, ink, Right);
    nameEnd = right - 44 - textWidth(b15s, nm) - 14;
    if (isfinite(to.trueBearing))
      text(b13, right - 44, y + 43, fmt("%s" DEG "%s", heading3(north.shown(float(to.trueBearing))), north.suffix()), dim, Right);
  }
  int nameX = end + 16 > 110 ? end + 16 : 110;
  {
    Clip c(nameX, y + 8, nameEnd - nameX, 26);
    text(b15, nameX, y + 26, airportNameOf(ident), dim);
  }
  text(b13, nameX, y + 45, fmt("%u approach%s", unsigned(e.approachCount), e.approachCount == 1 ? "" : "es"), faint);
  iconChevronRight(right - 20, y + 27, dim);
  target(0, y, right, directResultPitch, ApproachRow, row);
}
// The keyboard, as direct-to's: four rows of ten cells; Clear in the corner.
void approachKeyboard() {
  letterKeys(ApproachKey);
  keyCell(9, 2, 1, "", ApproachBackspace, 0, Plain, true);
  int x, y;
  keyCellMid(9, 2, 1, x, y);
  iconBackspace(x, y, ink);
  keyCell(7, 3, 2, "Space", ApproachKey, ' ', Plain, false, b13s);
  keyCell(9, 3, 1, "Clear", ApproachClear, 0, *approachPage.query ? Plain : Disabled, false, b13s);
}
// Search: the airports on the card as the ident or name is typed, and the keyboard under them.
void drawApproachSearch() {
  ApproachPage& pg = approachPage;
  constexpr int top = directListTop, bottom = directShortBottom;
  unsigned pages = (pg.hitCount + approachHitsPerPage - 1) / approachHitsPerPage;
  if (pg.hitPage >= int(pages)) pg.hitPage = pages ? int(pages) - 1 : 0;
  constexpr int pagerX = W - pagerW;
  int right = pages > 1 ? pagerX : W;
  if (!pg.hitCount) {
    text(b15, 400, 150, *pg.query ? "No airport on the card matches." : "Any airport with an instrument approach.", dim, Centre);
    text(b13, 400, 176, *pg.query ? "Try fewer letters, or part of the name." : "YYZ finds CYYZ. Three letters search the names too.",
         faint, Centre);
    text(b13, 400, 224, approachEdition(), faint, Centre);
  }
  for (unsigned r = 0; r < approachHitsPerPage; r++) {
    unsigned i = unsigned(pg.hitPage) * approachHitsPerPage + r;
    if (i >= pg.hitCount) break;
    approachHitRow(top + int(r) * directResultPitch, i, r, right);
  }
  listPager(pagerX, top - 1, bottom + 1, pg.hitPage, pages, ApproachListPage);
  approachKeyboard();
}
// One airport of the nearest list, a row of the column at the left.
constexpr int approachSplit = 320, approachNearTop = directRowsTop, approachNearPitch = directRowPitch;
void nearestApproachRow(int y, unsigned i, bool selected) {
  const ApproachPage& pg = approachPage;
  const approachpack::PackAirport& e = approachpack::pack.airports[pg.near[i].index];
  const ApproachChoice& c = pg.best[i];
  rowGround(0, y, approachSplit, approachNearPitch - 1, selected);
  text(k22, 18, y + 31, e.ident, flown.flyer.active && flown.index == pg.near[i].index ? navInk : ink);
  const Shown& s = shown;
  DirectLeg to = directLeg(s.placeLatitude, s.placeLongitude, e.latitude, e.longitude);
  const char* where = isfinite(to.trueBearing)
                          ? fmt("%.0f NM " DOT " %s" DEG "%s", pg.near[i].nauticalMiles, heading3(north.shown(float(to.trueBearing))),
                                north.suffix())
                          : fmt("%.0f NM", pg.near[i].nauticalMiles);
  text(b15s, approachSplit - 16, y + 30, where, ink, Right);
  {
    Clip name(18, y + 38, approachSplit - 34, 26);
    text(b15, 18, y + 56, c.approach >= 0 ? c.name : c.helicopters ? "Helicopter approaches only" : "Briefs only, no path to fly",
         c.approach >= 0 ? dim : faint);
  }
  target(0, y, approachSplit, approachNearPitch, ApproachRow, i);
}
// The glide verdict for an airport: height over it after a still-air glide.
void glideVerdict(int x, int y, float nm, float fieldFt) {
  const Shown& s = shown;
  if (!s.alt || !isfinite(fieldFt)) return;
  float margin = glideMarginFt(s.altFt, fieldFt, nm, aircraft.glideRatio);
  if (margin >= 0)
    statusRight(x, y, fmt("GLIDE +%s FT", thousands(lroundf(margin / 100) * 100)), good);
  else
    statusRight(x, y, "BEYOND GLIDE", faint);
}
// The keys of the chosen airport, the cells at the foot of its column: brief the best approach or see
// them all, and under those the one that flies it.
constexpr int approachKeysX = approachSplit, approachBriefW = 240, approachKeysTop = H - 52 - 51, approachFlyTop = H - 52;
void drawNearestApproaches() {
  ApproachPage& pg = approachPage;
  if (!pg.nearCount) {
    noApproachData();
    return;
  }
  constexpr int top = directListTop, L = approachSplit + 17, R = W - 16;
  label(16, top + 15, "NEAREST WITH AN APPROACH", dim);
  hline(0, approachSplit, approachNearTop - 1);
  vline(approachSplit, top, H);
  for (unsigned i = 0; i < pg.nearCount; i++) nearestApproachRow(approachNearTop + i * approachNearPitch, i, int(i) == pg.nearSelected);
  unsigned i = unsigned(pg.nearSelected);
  const approachpack::PackAirport& e = approachpack::pack.airports[pg.near[i].index];
  const ApproachChoice& c = pg.best[i];
  text(k29, L, top + 44, e.ident, flown.flyer.active && flown.index == pg.near[i].index ? navInk : ink);
  {
    Clip name(L, top + 50, R - L, 24);
    text(b15, L, top + 68, *c.airportName ? c.airportName : (e.flags & approachpack::Canadian ? "Canada" : ""), dim);
  }
  glideVerdict(R, top + 38, pg.near[i].nauticalMiles, isfinite(c.fieldFt) ? c.fieldFt : e.elevationFt);
  rule(L, R, top + 84);
  if (c.approach < 0) {
    text(b15, L, top + 122, c.helicopters ? "Only helicopter approaches have a path here." : "No approach here has a path to fly.", dim);
    text(b13, L, top + 144, c.helicopters ? "The airport's list has them, and their briefs." : "The airport's list has their briefs.", faint);
  } else {
    label(L, top + 112, "BEST APPROACH", dim);
    {
      Clip name(L, top + 118, R - L, 32);
      text(k22, L, top + 142, c.name, ink);
    }
    {
      Clip strip(L, top + 150, R - L, 22);
      text(b15s, L, top + 168, c.strip, dim);
    }
    dataRow(L, R, top + 206, fmt("Minimums " DOT " category %c", 'A' + approachCategory()), *c.minimums ? c.minimums : DASH,
            *c.minimums ? ink : dim);
    dataRow(L, R, top + 240, "Touchdown zone", fmt("%s ft", thousands(lroundf(c.fieldFt))));
  }
  constexpr int x0 = approachKeysX, w = W - x0;
  key(x0, approachKeysTop, approachBriefW + 1, 52, "Brief", ApproachBriefBest, 0, c.approach >= 0 ? Plain : Disabled);
  key(x0 + approachBriefW, approachKeysTop, w - approachBriefW, 52,
      fmt("All %u approach%s", unsigned(e.approachCount), e.approachCount == 1 ? "" : "es"), ApproachAirport, 0, Plain);
  key(x0, approachFlyTop, w, 52, c.approach >= 0 ? fmt("Fly %s", c.name) : "Fly", ApproachFlyBest, 0, c.approach >= 0 ? Primary : Disabled);
}
// One approach of the airport's list, the full width: its name and figures, the minimums for this
// aircraft's category on the right. A tap opens it. `right` is the row's right edge: the page's, less the page
// keys when the list has them.
constexpr int approachAirportH = 43, approachListTop = directListTop + approachAirportH + 1, approachListPitch = 57;
static_assert(approachListTop + int(approachRowsPerPage) * approachListPitch == H, "the airport's approaches fill the page to its foot");
void approachRow(int y, unsigned k, unsigned row, int right) {
  const approachpack::Airport& a = browsed;
  const approachpack::Approach& p = a.approaches[k];
  bool can = flyable(a, k), isFlown = flown.flyer.active && flown.index == a.index && flown.approachIndex == int(k);
  rowGround(0, y, right, approachListPitch - 1, isFlown, navInk);
  char name[48], strip[56], minimums[28];
  approachName(name, sizeof(name), a, p);
  {
    Clip c(18, y + 4, 434, 30);
    text(k19, 18, y + 26, name, !can ? faint : isFlown ? navInk : ink);
  }
  approachStrip(strip, sizeof(strip), p);
  {
    Clip c(18, y + 32, 454, 20);
    text(b13, 18, y + 46, strip, can ? dim : faint);
  }
  minimumsLine(minimums, sizeof(minimums), a, p);
  text(b15s, right - 44, y + 26, *minimums ? minimums : "No minimums read", *minimums && can ? ink : faint, Right);
  const char* tag = isFlown                            ? "FLYING"
                    : !(p.flags & approachpack::Coded) ? "NOT FLOWN " DOT " SEE BRIEF"
                    : p.flags & approachpack::NeedsAuthorization
                        ? (p.type == approachpack::RnavRnp ? "RNP AR" : "AUTHORIZATION REQUIRED")
                    : p.flags & approachpack::CopterOnly ? "HELICOPTER"
                    : p.type == approachpack::Visual     ? "BUILT FROM THE RUNWAY"
                    : p.kind != approachpack::Instrument ? "SPECIAL"
                                                         : "";
  if (*tag) {
    label(right - 44, y + 46, tag, isFlown ? navInk : faint, Right);
  } else if (*minimums) {
    approach::Minimums m = approach::chooseMinimums(a, p, approachCategory(), flownVertically(p));
    text(b13, right - 44, y + 46, fmt("HAT %ld", lroundf(m.altitudeFt - approachFieldFt(a, p))), dim, Right);
  }
  iconChevronRight(right - 20, y + 28, can ? dim : faint);
  target(0, y, right, approachListPitch, ApproachRow, row);
}
void drawAirportApproaches() {
  ApproachPage& pg = approachPage;
  const approachpack::Airport& a = browsed;
  const approachpack::PackAirport& e = a.entry();
  constexpr int base = directListTop + 28;
  int end = text(k22, 18, base, e.ident, flown.flyer.active && flown.index == a.index ? navInk : ink);
  {
    Clip c(end + 12, base - 20, 470 - end, 28);
    text(b15, end + 12, base, *a.name() ? a.name() : airportNameOf(e.ident), dim);
  }
  text(b13, W - 16, base - 1, fmt("Field %s ft " DOT " category %c", thousands(e.elevationFt), 'A' + approachCategory()), dim, Right);
  hline(0, W, approachListTop - 1);
  unsigned count = a.block->approaches, pages = (count + approachRowsPerPage - 1) / approachRowsPerPage;
  if (pg.listPage >= int(pages)) pg.listPage = pages ? int(pages) - 1 : 0;
  // The page keys at the list's right edge, as on direct-to; the rows give them room.
  constexpr int pagerX = W - pagerW;
  int rowRight = pages > 1 ? pagerX : W;
  for (unsigned r = 0; r < approachRowsPerPage; r++) {
    unsigned k = pg.listPage * approachRowsPerPage + r;
    if (k >= count) break;
    approachRow(approachListTop + int(r) * approachListPitch, k, r, rowRight);
  }
  if (!count) text(b15, 400, 280, "No approaches on the card for this airport.", dim, Centre);
  listPager(pagerX, approachListTop - 1, H, pg.listPage, pages, ApproachListPage);
}
void drawApproachDetail();  // ApproachBrief.h
void drawApproach() {
  targetCount = 0;
  backdrop();
  ApproachPage& pg = approachPage;
  if ((pg.view == AirportApproaches || pg.view == ApproachDetail) && !browsed.data) pg.view = NearestApproaches;
  if (pg.view == ApproachDetail) {
    drawApproachDetail();
    if (pg.view == ApproachDetail) return;
  }
  approachHeader();
  if (pg.view == NearestApproaches)
    drawNearestApproaches();
  else if (pg.view == SearchApproaches)
    drawApproachSearch();
  else
    drawAirportApproaches();
}

// The nav panel while an approach is flown: where it goes now, and the vertical picture. Its words
// are composed here and drawn below, and the phone is sent the same (BarWords, FlightScreen.h).
BarWords approachBarWords(const Shown& s) {
  namespace BarLeft = phonewire::BarLeft;
  namespace BarRight = phonewire::BarRight;
  const FlownApproach& fa = flown;
  const approach::Guidance& g = fa.guide;
  const approach::Procedure& p = fa.flyer.procedure;
  BarWords b;
  if (g.missed && g.ended && *fa.missed) {
    // The coded missed approach is done and the bars hold its course and altitude: what follows is on the
    // plate, so its words take the strip (the Missed tab has them in full).
    b.left = BarLeft::MissedText;
    b.titleTint = tint::Amber;
    b.text = fa.missed;
    return b;
  }
  char now[24], then[24] = "";
  approach::describe(now, sizeof(now), p.steps[fa.flyer.step]);
  // In the missed approach, a step with no fix of its own (a climb to an altitude) says the fix or the turn
  // that follows it, as the plate does: "Climb to 1,100", then "Then PAE".
  bool next = g.missed && fa.flyer.step + 1 < p.count;
  if (next) {
    approach::describe(then, sizeof(then), p.steps[fa.flyer.step + 1]);
    if (then[0] && then[1] >= 'a' && then[1] <= 'z') then[0] = char(tolower(then[0]));  // A word, not a fix.
  }
  b.left = BarLeft::Step;
  b.title = fmt("%s", now);
  b.titleTint = tint::Magenta;  // The leg flown, the missed approach's as any other's.
  b.where = !g.valid ? "NO POSITION"
            : isfinite(g.distanceToFix) && isfinite(g.bearingToFix)
                ? fmt("%.1f NM " DOT " %s" DEG "%s", g.distanceToFix, heading3(north.shown(g.bearingToFix)), north.suffix())
            : next && then[0] ? fmt("Then %s", then)
                              : fmt("%s %s", fa.airport, fa.name);
  b.whereTint = g.valid ? tint::Dim : tint::Amber;
  bool recent = fa.minimumsAt && frameNow - fa.minimumsAt < 5000;
  if (recent || (g.belowMinimums && !g.missed)) {
    // At the minimums: the decision, plainly. In ice, as its callout's banner is: an advisory, the minimums the
    // pilot chose reached, not a fault.
    b.right = BarRight::Minimums;
    b.minimumsNew = recent;
    b.head = "MINIMUMS";
    b.headTint = tint::Ice;
    b.line = fa.minimums;
  } else if (g.missed) {
    // Flown on the bars: what to climb to is the step's, on the left, and the missed approach's altitude is the
    // altitude's head. Here, only which approach it was.
    b.right = BarRight::Missed;
    b.head = "MISSED APPROACH";
    b.headTint = tint::Ice;
    b.line = fmt("%s %s", fa.airport, fa.name);
  } else if (g.onFinal && fa.pathLost) {
    // The path went with the GPS: said where the path's own words are, with the minimums still beside it.
    b.right = BarRight::OnPath;
    b.head = "PATH";
    b.headTint = tint::Amber;
    b.line = "Lost " DOT " no GPS";
    b.lineTint = tint::Amber;
    b.sideHead = "MINIMUMS";
    b.side = *fa.minimums ? fa.minimums : DASH;
  } else if (g.onFinal && isfinite(g.pathAltitudeFt) && s.alt) {
    // On the path, or how far off it.
    float off = s.altFt - g.pathAltitudeFt;
    b.right = BarRight::OnPath;
    b.head = p.advisoryPath ? "PATH " DOT " ADVISORY" : "PATH";
    b.headTint = p.advisoryPath ? tint::Amber : tint::Dim;
    b.line = fabsf(off) < 50 ? "On path" : fmt("%s%s ft %s", "", thousands(lroundf(fabsf(off) / 10) * 10), off > 0 ? "high" : "low");
    b.lineTint = fabsf(off) < 150 && !approachBelowPath() ? tint::Ink : tint::Amber;  // GLIDEPATH: amber with it.
    // While GLIDEPATH's banner is up its line says how far below: said once, there, where the eye is.
    if (alerts.text && !strcmp(alerts.text, "GLIDEPATH")) b.line = "";
    b.sideHead = "MINIMUMS";
    b.side = *fa.minimums ? fa.minimums : DASH;
  } else {
    b.right = BarRight::Approach;
    b.head = "APPROACH";
    b.line = fmt("%s %s", fa.airport, fa.name);
    if (isfinite(g.targetAltitudeFt)) b.side = fmt("%s ft", thousands(lroundf(g.targetAltitudeFt)));
  }
  return b;
}
void drawApproachPanel(const Shown& s) {
  namespace BarLeft = phonewire::BarLeft;
  namespace BarRight = phonewire::BarRight;
  constexpr int x0 = navLeft + navPad, split = navLeft + navSplit, right = navLeft + navWidth - navPad;
  const BarWords b = approachBarWords(s);
  if (b.left == BarLeft::MissedText) {
    iconArrow(x0 + 6, barUpperBase + 1, b.titleTint);
    wrapText(b13s, x0 + 26, barUpperBase, right - x0 - 26, barLowerBase - barUpperBase, b.text, ink, 2);
    return;
  }
  iconArrow(x0 + 6, barUpperBase + 1, b.titleTint);
  {
    Clip c(x0 + 26, barUpperBase - 19, split - navPad - x0 - 26, 26);
    text(k22, x0 + 26, barUpperBase, b.title, b.titleTint);
  }
  {
    Clip c(x0 + 26, barLowerBase - 11, split - navPad - x0 - 26, 18);
    text(b13, x0 + 26, barLowerBase, b.where, b.whereTint);
  }
  barRule(split);
  // The approach's head over its line, the line on the bar's lower line.
  constexpr int head = barLowerBase - 22;
  int x = split + navPad;
  // The right half is 240 px beside the clock: a line longer than its room ends in three dots.
  if (b.right == BarRight::Minimums) {
    label(x, head, b.head, b.headTint);
    textFit(b13s, x, barLowerBase, right - x, b.line, b.lineTint);
  } else if (b.right == BarRight::Missed) {
    label(x, head, b.head, b.headTint);
    Clip c(x, barLowerBase - 12, right - x, 18);
    text(b13s, x, barLowerBase, b.line, b.lineTint);
  } else if (b.right == BarRight::OnPath) {
    label(x, head, b.head, b.headTint);
    int sideW = textWidth(b13s, b.side);
    textFit(b13s, x, barLowerBase, right - sideW - 12 - x, b.line, b.lineTint);
    label(right, head, b.sideHead, dim, Right);
    text(b13s, right, barLowerBase, b.side, b.sideTint, Right);
  } else {
    label(x, head, b.head, b.headTint);
    {
      Clip c(x, barLowerBase - 12, right - x, 18);
      text(b13s, x, barLowerBase, b.line, b.lineTint);
    }
    if (*b.side) text(b13s, right, head, b.side, b.sideTint, Right);
  }
}

#include "ApproachBrief.h"
