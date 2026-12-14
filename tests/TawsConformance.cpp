// The terrain alerts against the standard: TSO-C151c (FAA, 2012), Class C (its Appendix 3, and what of
// Appendices 1 and 2 that leaves as written), clause by clause, each case just inside a boundary (must
// alert) and just outside it (must not). The figures, and how sure each is:
//   TSO   printed in TSO-C151c as a number: Appendix 3's alternate Table 3.1.1, its §1.1 and its Tables A,
//         B and E; Appendix 1 §3.2; Appendix 2 §9.
//   FIG   read off TSO-C151c Appendix 2 Figure 1 (Mode 1), a 556 by 417 pixel picture: to about 100 fpm
//         and 50 ft. The must-alert cases sit that far inside the line read.
//   OURS  the panel's own figure where the standard gives none: DO-161A's Mode 3 envelope, which the TSO
//         takes by reference (§3.4b), is not public; the Mode 1 line on the quiet side is the panel's
//         (the TSO gives the least height at which Mode 1 must alert, none at which it must not); the
//         traffic area's 5 NM, the landing phase's start at 900 ft, and the premature descent's floor.
// A failure names its row. docs/systems/terrain-awareness.md, "Against the standard", says what each is for.
// Build from the project root:
//   g++ -std=c++17 -O1 -Wall -I tests/host -o .build/TawsConformance tests/TawsConformance.cpp
#include "../firmware/panel/PanelAlerts.h"
#include "../firmware/panel/TerrainClearance.h"
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <initializer_list>

uint32_t hostMillis = 0;

namespace {
int failures = 0, rows = 0;
void row(bool ok, const char* source, const char* fmt, ...) {
  rows++;
  if (ok) return;
  char line[300];
  va_list args;
  va_start(args, fmt);
  vsnprintf(line, sizeof(line), fmt, args);
  va_end(args);
  printf("NONCONFORMING [%s] %s\n", source, line);
  failures++;
}
bool is(const char* text, const char* expected) {
  return text && !strcmp(text, expected);
}
using namespace clearance;

// ---- FLTA: the clearance asked by phase, Appendix 3's alternate Table 3.1.1 -------------------------
void requiredClearance() {
  struct {
    Phase phase;
    float levelFt, descendingFt;
    const char* what;
  } table[] = {
      {Cruise, 250, 200, "Table 3.1.1 cruise"},
      {Landing, 150, 100, "Table 3.1.1 landing"},
      {Takeoff, 100, 100, "Table 3.1.1 take-off"},
  };
  for (auto& t : table) {
    Required r = requiredFt(t.phase);
    row(r.levelFt == t.levelFt && r.descendingFt == t.descendingFt, "TSO", "%s: %.0f/%.0f ft, the table %.0f/%.0f",
        t.what, r.levelFt, r.descendingFt, t.levelFt, t.descendingFt);
    // Level, the caution comes where the path is within the clearance: so just inside it alerts and just
    // outside it does not.
    float at = cautionHeightFt(margins(t.phase, false), 0);
    row(fabsf(at - t.levelFt) < 1, "TSO", "%s: level, the caution at %.0f ft", t.what, at);
  }
  // Level flight is within 200 fpm either way (Appendix 3 §1.3): at 200 fpm down the level figure still.
  row(!descending(-200, false) && !descending(-200, true) && descending(-310, false), "TSO",
      "Appendix 3 §1.3: 200 fpm down is level flight");
  // Table B: a 5,000 ft cell, level in cruise at 100 to 200 kt. 5,240 ft must alert; 5,340 ft, or 50 ft
  // under it, must not.
  float cruise = cautionHeightFt(margins(Cruise, false), 0);
  row(cruise >= 240, "TSO", "Table B: 240 ft over the cell must alert, the caution at %.0f ft", cruise);
  row(cruise < 290, "TSO", "Table B: 290 ft over the cell must not alert, the caution at %.0f ft", cruise);
  // Note 1: in take-off, alert within 100 ft of the terrain; should not above 250 ft.
  for (float fpm : {0.f, -300.f, -400.f}) {
    float at = cautionHeightFt(margins(Takeoff, descending(fpm, false)), fpm);
    row(at >= 100 && at <= 250, "TSO", "Table 3.1.1 Note 1: take-off at %.0f fpm cautions %.0f ft over", fpm, at);
  }
}

// ---- FLTA: the phases, Appendix 3 §1.1 ---------------------------------------------------------------
// "Landing: inside traffic area and distance to nearest runway threshold is decreasing, and airplane is
// below 1,000 feet. Cruise: anytime the airplane is outside the airport traffic control area. Takeoff:
// positive ROC, inside traffic area, distance to nearest runway threshold is increasing, and airplane is
// below 1,000 feet." The standard gives the traffic area no radius: the panel's is 5 NM (OURS).
void phases() {
  auto at = [](float nm, float aboveFt, float offDeg) {
    Place p;
    p.nm = nm, p.aboveFt = aboveFt, p.offDeg = offDeg;
    return p;
  };
  struct {
    float nm, aboveFt, offDeg;
    Phase was, expect;
    const char* source;
    const char* what;
  } table[] = {
      {3, 500, 0, Cruise, Landing, "TSO", "§1.1: inside the traffic area, closing, below 1,000 ft"},
      {3, 1050, 0, Cruise, Cruise, "TSO", "§1.1: above 1,000 ft"},
      {3, 1050, 0, Landing, Cruise, "TSO", "§1.1: above 1,000 ft, from the landing phase"},
      {3, 500, 100, Cruise, Cruise, "TSO", "§1.1: opening is not a landing"},
      {30, 500, 0, Cruise, Cruise, "TSO", "§1.1: outside the traffic area"},
      {4.9f, 500, 0, Cruise, Landing, "OURS", "the traffic area: inside 5 NM"},
      {5.3f, 500, 0, Cruise, Cruise, "OURS", "the traffic area: beyond 5 NM"},
      {3, 950, 0, Cruise, Cruise, "OURS", "the landing phase begins under 900 ft"},
      {3, 950, 0, Landing, Landing, "OURS", "and is kept up to 1,000 ft"},
  };
  for (auto& t : table) {
    Phase p = phaseOf(at(t.nm, t.aboveFt, t.offDeg), false, t.was);
    row(p == t.expect, t.source, "%s: %s", t.what, phaseName(p));
  }
  // An approach being flown keeps the landing phase while the range opens, on its downwind or its
  // procedure turn (the panel's `inbound`): Appendix 1 §10.2's note, for Class B's terminal phase.
  row(phaseOf(at(3, 800, 160), false, Cruise, true) == Landing, "OURS", "a downwind on an approach");
  // The take-off is the caller's to begin and end (Terrain.h Phasing: 1,000 ft over the runway or 5 NM, which
  // TerrainScenes and Flights fly); here, only that a take-off is one wherever it is.
  row(phaseOf(at(2, 500, 170), true, Cruise) == Takeoff, "TSO", "§1.1: taking off");
}

// ---- FLTA: Appendix 3 Tables A and E -----------------------------------------------------------------
// Descending over flat ground toward a level-off 500 ft over it in cruise and 250 ft landing: column E is
// the least height at which the warning must have come, column F the most at which an alert may (the
// nuisance case, a level-off led by 10 to 15 % of the vertical speed). Over flat ground the panel's warning
// comes at warningHeightFt, its caution at cautionHeightFt.
void descents() {
  struct {
    Phase phase;
    float fpm, columnE, columnF;
    const char* table;
  } table[] = {
      {Cruise, 500, 226, 550, "A"},  {Cruise, 1000, 254, 600, "A"},  {Cruise, 2000, 317, 800, "A"},
      {Landing, 500, 109, 300, "E"}, {Landing, 750, 114, 325, "E"}, {Landing, 1000, 121, 350, "E"},
  };
  for (auto& t : table) {
    Margins m = margins(t.phase, true);
    float warn = warningHeightFt(m, -t.fpm), caution = cautionHeightFt(m, -t.fpm);
    row(warn >= t.columnE, "TSO", "Table %s, %.0f fpm: the warning at %.0f ft, column E %.0f", t.table, t.fpm, warn,
        t.columnE);
    row(caution <= t.columnF, "TSO", "Table %s, %.0f fpm: the caution at %.0f ft, column F %.0f", t.table, t.fpm,
        caution, t.columnF);
    row(caution >= warn, "OURS", "Table %s, %.0f fpm: the caution (%.0f ft) no lower than the warning (%.0f ft)",
        t.table, t.fpm, caution, warn);
  }
}

// ---- §3.2: what must not alert in the airport area -----------------------------------------------------
// Level flight, so FLTA's caution is the path coming within the level clearance: a circuit at 800 ft within
// 5 NM (§3.2b), 1,000 ft over the ground 10 to 15 NM out (§3.2c), circling at 300 ft within 2 NM (§3.2d,
// "must not cause PDA or FLTA alerts"). Over level ground: the look-ahead's corridor sees higher ground
// beside. The premature descent's floor (OURS: the TSO leaves its figures to the maker) is under each too.
void airportArea() {
  struct {
    Phase phase;
    float nm, heightFt;
    const char* what;
  } table[] = {
      {Landing, 5, 800, "§3.2b: a circuit at 800 ft, 5 NM"},
      {Landing, 1, 800, "§3.2b: a circuit at 800 ft, 1 NM"},
      {Cruise, 12, 1000, "§3.2c: 1,000 ft over the ground, 12 NM"},
      {Cruise, 15, 1000, "§3.2c: 1,000 ft over the ground, 15 NM"},
      {Landing, 2, 300, "§3.2d: circling at 300 ft, 2 NM"},
  };
  for (auto& t : table) {
    float at = cautionHeightFt(margins(t.phase, false), 0);
    row(at < t.heightFt, "TSO", "%s: level, the caution at %.0f ft", t.what, at);
    float floor = prematureFloorFt(t.nm);
    row(floor < t.heightFt, "TSO", "%s: the premature descent's floor at %.0f ft", t.what, floor);
  }
}

// ---- Mode 1, Appendix 2 §7.0 and Figure 1 --------------------------------------------------------------
// "The curve in figure 1 represents the minimum heights at which alerting must occur", down to 100 ft over
// the terrain. Read off the figure (FIG): the sink rate line from 1,240 fpm at 200 ft to 6,000 fpm at
// 3,200 ft and 10,560 fpm at 5,000 ft; the pull-up line from 1,600 fpm at 250 ft to 6,000 fpm at 2,420 ft
// and 10,560 fpm at 3,980 ft; under them, 1,600 fpm from 100 ft. Each sampled 100 fpm inside.
float lineFpm(const float (&points)[3][2], float heightFt) {
  if (heightFt < points[0][1] || heightFt > points[2][1]) return NAN;
  int i = heightFt <= points[1][1] ? 1 : 2;
  const float *a = points[i - 1], *b = points[i];
  return a[0] + (b[0] - a[0]) * (heightFt - a[1]) / (b[1] - a[1]);
}
const char* mode1(float heightFt, float sinkFpm) {
  PanelAlerts a;
  AlertInputs in;
  in.roll = in.pitch = 0;
  in.height = heightFt, in.sinkFpm = sinkFpm;
  a.update(in, 1000);
  a.update(in, 1300);
  return a.text;
}
void excessiveDescent() {
  const float sink[3][2] = {{1240, 200}, {6000, 3200}, {10560, 5000}};
  const float pull[3][2] = {{1600, 250}, {6000, 2420}, {10560, 3980}};
  for (float h = 100; h <= 5000; h += 50) {
    float s = lineFpm(sink, h), p = lineFpm(pull, h);
    if (h < 200) s = p = 1600;
    if (h >= 200 && h < 250) p = 1600;
    if (isfinite(s)) {
      const char* t = mode1(h, s + 100);
      row(is(t, "SINK RATE") || is(t, "PULL UP"), "FIG", "Figure 1: %.0f fpm at %.0f ft, %s", s + 100, h,
          t ? t : "nothing");
    }
    if (isfinite(p)) {
      const char* t = mode1(h, p + 100);
      row(is(t, "PULL UP"), "FIG", "Figure 1 pull-up: %.0f fpm at %.0f ft, %s", p + 100, h, t ? t : "nothing");
    }
  }
  // The quiet side is the panel's own line (OURS): 3 % under it, nothing; over it, the alert. Its corners.
  const float sinkLine[][2] = {{50, 1150}, {1500, 2400}, {3070, 4900}, {5500, 12000}};
  for (auto& c : sinkLine) {
    row(!mode1(c[0], c[1] * .97f), "OURS", "Mode 1 under the panel's line: %.0f fpm at %.0f ft alerts", c[1] * .97f,
        c[0]);
    row(mode1(c[0], c[1] * 1.03f) != nullptr, "OURS", "Mode 1 over the panel's line: %.0f fpm at %.0f ft, nothing",
        c[1] * 1.03f, c[0]);
  }
}

// ---- Mode 3, Appendix 2 §8.0 -----------------------------------------------------------------------------
// "Use the existing performance envelopes specified in RTCA/DO-161A", which is not public: the panel's line
// (OURS), 10 ft lost at 50 ft over the field to 70 ft at 700 ft. Off the ground at a field at 1,000 ft, up to
// a height, then that much lost: 2 ft more than the line alerts, 2 ft less does not.
const char* afterLoss(float heightFt, float lostFt) {
  PanelAlerts a;
  AlertInputs in;
  in.roll = in.pitch = 0;
  in.latitude = 49.2f, in.longitude = -122.7f, in.track = 80;
  uint32_t t = 0;
  auto at = [&](AirGround::State s, float altitude) {
    in.airGround = s, in.altitudeFt = altitude;
    a.update(in, t += 100);
  };
  for (int i = 0; i < 30; i++) at(AirGround::Ground, 1000);
  for (float h = 20; h < heightFt; h += 10) at(AirGround::Airborne, 1000 + h);
  at(AirGround::Airborne, 1000 + heightFt);
  for (float l = 0; l < lostFt; l += 2) at(AirGround::Airborne, 1000 + heightFt - l);
  for (int i = 0; i < 5; i++) at(AirGround::Airborne, 1000 + heightFt - lostFt);
  return a.text;
}
void altitudeLoss() {
  for (float h : {80.f, 100.f, 300.f, 500.f, 690.f}) {
    // The line is taken at the height the loss ends at: the loss whose end is on it.
    float lost = 10;
    for (int i = 0; i < 20; i++) lost = 10 + (h - lost - 50) * (60.f / 650);
    row(is(afterLoss(h, lost + 2), "DON'T SINK"), "OURS", "Mode 3: %.0f ft lost from %.0f ft, nothing", lost + 2, h);
    row(!afterLoss(h, lost - 2), "OURS", "Mode 3: %.0f ft lost from %.0f ft alerts", lost - 2, h);
  }
  row(!afterLoss(45, 30), "OURS", "Mode 3: under 50 ft over the field");
  row(!afterLoss(720, 100) || is(afterLoss(720, 100), "SINK RATE"), "OURS", "Mode 3: disarmed over 700 ft");
}

// ---- The "Five Hundred" call, Appendix 1 §3.4c and Appendix 2 §9 -------------------------------------
// §9.2: "When the height above the runway value first reaches 500 feet, a single voice callout". §9.1's test
// (Class A's, taken here too): descending at 1,500 fpm, within one second of passing 500 ft. §3.4c: also
// over the terrain when not landing.
void fiveHundred() {
  for (float ref : {120.f, NAN}) {  // Over a runway at 120 ft; over the terrain store's ground.
    PanelAlerts a;
    AlertInputs in;
    in.roll = in.pitch = 0, in.sinkFpm = 1500, in.fieldRefFt = ref;
    int calls = 0;
    float passedAt = NAN, calledAt = NAN;
    const char* was = nullptr;
    for (int i = 0; i <= 600; i++) {  // 60 s at 1,500 fpm from 1,200 ft, every 100 ms.
      float h = 1200 - 2.5f * i;
      if (h < 0) break;
      in.fieldHeight = h;
      a.update(in, uint32_t(i) * 100);
      if (h <= 500 && !isfinite(passedAt)) passedAt = i * .1f;
      if (is(a.text, "500 FT") && a.text != was) calls++, calledAt = isfinite(calledAt) ? calledAt : i * .1f;
      was = a.text;
    }
    const char* over = isfinite(ref) ? "a runway" : "the terrain";
    row(calls == 1, "TSO", "§9.2: over %s, %d calls of 500", over, calls);
    row(calledAt - passedAt <= 1, "TSO", "§9.1: over %s, the call %.1f s after 500 ft", over, calledAt - passedAt);
  }
}

// ---- The order, Table 4-3 ---------------------------------------------------------------------------------
// "An example internal priority scheme" (§4.b(2)): sink rate pull-up, terrain pull-up, terrain caution, PDA,
// "500", sink rate, don't sink. The panel has one PULL UP for both, and puts the height call, which Appendix
// 3 calls an advisory (Table 4-1, Note 1), under every caution: a deviation it keeps (terrain-awareness.md,
// Decisions). Checked as it is, so a change to it is seen.
void order() {
  auto rank = [](const char* t) { return PanelAlerts::rankOf(t); };
  row(rank("PULL UP") < rank("TERRAIN") && rank("TERRAIN") < rank("TOO LOW") && rank("TOO LOW") < rank("SINK RATE") &&
          rank("SINK RATE") < rank("DON'T SINK"),
      "TSO", "Table 4-3: PULL UP %d, TERRAIN %d, TOO LOW %d, SINK RATE %d, DON'T SINK %d", rank("PULL UP"),
      rank("TERRAIN"), rank("TOO LOW"), rank("SINK RATE"), rank("DON'T SINK"));
  row(rank("DON'T SINK") < rank("500 FT"), "OURS", "Table 4-3 deviation: 500 FT (%d) under DON'T SINK (%d)",
      rank("500 FT"), rank("DON'T SINK"));
}
}  // namespace

int main() {
  requiredClearance();
  phases();
  descents();
  airportArea();
  excessiveDescent();
  altitudeLoss();
  fiveHundred();
  order();
  printf("TAWS conformance: %d of %d rows conform to TSO-C151c Class C as the panel reads it\n", rows - failures,
         rows);
  return failures ? 1 : 0;
}
