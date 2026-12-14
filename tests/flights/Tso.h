#pragma once
// TSO-C151c Appendix 3 (Class C), the tests it asks for that take real ground and real procedures, flown by
// tests/Flights.cpp over the full store: section 5's published approaches flown with and without flight
// technical errors (Table I, of which Class C keeps cases 3, 6, 7 and 8), and section 6's accident cases.
// The approaches need the full approach pack (Flights' third argument) and are skipped without it.

namespace tso {

// The approaches of an airport, as the pack names them: printed when one asked for is not there.
void listApproaches(const char* airportIdent) {
  for (unsigned i = 0; i < approachpack::pack.header.airportCount; i++) {
    if (strcmp(approachpack::pack.airports[i].ident, airportIdent) || !browse(int(i))) continue;
    for (unsigned k = 0; k < browsed.block->approaches; k++) {
      char n[48];
      approachName(n, sizeof(n), browsed, browsed.approaches[k]);
      printf("  %s has [%s]:", airportIdent, n);
      for (int c = 0; c < joinChoices(browsed.approaches[k]); c++)
        printf(" [%s]", joinName(browsed, browsed.approaches[k], c));
      printf("\n");
    }
  }
}

// ---- Section 5: published approaches, with and without flight technical errors ---------------------
// Table I's cases that Class C keeps, as they are published today. Two of its procedures have since been
// replaced on the same ground: Windsor Locks' VOR 15 by the RNAV (GPS) 15, and Eagle's LOC DME-C by the LDA 25
// on the same localizer. Juneau's LDA is in the pack as a plate with no legs coded, so the RNAV (GPS) Z 08
// down the same channel to the same missed approach point stands in for it.
struct TableICase {
  const char* name;
  const char* airport;
  const char* approach;
  const char* join;
};
// The terrain alerts: what section 5 means by a nuisance on a published approach.
std::vector<std::string> terrainAlerts() {
  std::vector<std::string> out;
  for (auto& e : events) {
    if (e.kind != "ALERT") continue;
    for (const char* t : {"TERRAIN", "PULL UP", "OBSTACLE", "TOO LOW", "SINK RATE", "DON'T SINK"})
      if (e.what.rfind(t, 0) == 0 && e.what.find("(advisory)") == std::string::npos)
        out.push_back(e.what + " at " + std::to_string(int(e.s)) + " s, " + std::to_string(int(e.aglFt)) + " ft");
  }
  return out;
}
// One run: the approach from 8 NM outside its first fix to its missed approach point, by hand along the
// lines between its fixes, `rightNm` to the right of them (negative: left) and `lowFt` under each
// segment's altitude to the final fix; from there down at 1,000 fpm to the descent altitude less
// `lowFinalFt` (or a step-down fix's altitude, if higher), and level to the missed approach point.
// No terrain alert may come.
void flyTableI(const TableICase& c, const char* run, float rightNm, float lowFt, float lowFinalFt) {
  std::string flightName = std::string(c.name) + run;
  int k = arrivalApproach(c.airport, c.approach);
  if (k < 0) {
    printf("%-14s skipped: %s at %s is only in the full pack\n", flightName.c_str(), c.approach, c.airport);
    listApproaches(c.airport);
    return;
  }
  int j = arrivalJoin(k, c.join);
  if (j < 0) return;
  approach::Minimums minimums = approach::chooseMinimums(browsed, browsed.approaches[k], 0, false);
  approach::Procedure probe;
  int transitions = browsed.approaches[k].transitionCount;
  approach::buildCoded(probe, browsed, unsigned(k), j < transitions ? j : -1, airportVariation(browsed));
  double lat, lon;
  if (probe.finalFix < 0) {
    printf("%-14s %s %s: %u steps, final fix %d, missed point %d, coded %d, approximate %d\n", flightName.c_str(), c.airport,
           c.approach, probe.count, probe.finalFix, probe.missedPoint, probe.coded, probe.approximate);
    for (unsigned i = 0; i < probe.count; i++)
      printf("   %2u %-6s kind %d x %6.2f y %6.2f course %5.1f alt %5.0f%s\n", i, probe.steps[i].fix, probe.steps[i].kind,
             probe.steps[i].x, probe.steps[i].y, probe.steps[i].course, approach::floorOf(probe.steps[i]),
             probe.steps[i].missed ? " missed" : "");
    name = flightName;
    expect(false, "the procedure has no final fix");
    return;
  }
  float heading, floorFt = firstFixStart(probe, j > transitions ? unsigned(probe.finalFix) : 0, lat, lon, heading);
  startAt(flightName.c_str(), lat, lon, (isfinite(floorFt) ? floorFt : 3000) + 500, heading);
  if (!beginApproach(c.airport, c.approach, c.join)) return;
  dumpProcedure();
  static approach::Procedure p;
  p = flown.flyer.procedure;
  float mda = minimums.altitudeFt;
  expect(isfinite(mda) && p.finalFix >= 0 && p.missedPoint > p.finalFix, "no final segment or descent altitude");
  if (!isfinite(mda) || p.finalFix < 0 || p.missedPoint <= p.finalFix) return;
  printf("%-14s %s %s: %s %.0f ft; flown %.1f NM %s, %.0f ft low to %s and %.0f ft low from it\n", flightName.c_str(),
         c.airport, c.approach, minimums.label, mda, fabsf(rightNm), rightNm < 0 ? "left" : rightNm > 0 ? "right" : "off",
         lowFt, p.steps[p.finalFix].fix, lowFinalFt);
  // By hand, the director off: its bars fly the advisory path, not the steps the standard asks for.
  director.disengage();
  pilot.task = Pilot::Hand;
  pilot.byTrack = true;
  pilot.rateFpm = 1000;
  pilot.speedKt = 100;
  pilot.answersWarnings = false;
  float fromX, fromY;
  p.toPlane(simLatitudeNow(), simLongitudeNow(), fromX, fromY);
  float leastAgl = 1e9f, leastAtNm = 0, widest = 0, lowest = 0;
  int skipped = 0;
  bool reached = false;
  for (int i = 0; i <= p.missedPoint && !flight.crashed; i++) {
    const approach::Step& s = p.steps[i];
    if (s.kind != approach::ToFix || !isfinite(s.x)) {
      skipped++;
      continue;
    }
    float course = approach::bearingOf(s.x - fromX, s.y - fromY);
    float floorHere = approach::floorOf(s);
    bool final = i > p.finalFix;
    if (final)
      pilot.altitudeFt = fmaxf(isfinite(floorHere) ? floorHere : mda, mda) - lowFinalFt;
    else if (isfinite(floorHere))
      pilot.altitudeFt = floorHere - lowFt;
    note("PILOT", std::string("to ") + s.fix + " at " + std::to_string(int(pilot.altitudeFt)) + " ft");
    float began = millis() * .001f;
    reached = fly(1800, [&] {
      // The descent eased into over ten seconds, as a pilot lowers the nose: at once, the model pilot
      // overshoots to 11 degrees nose down.
      pilot.rateFpm = fminf(1000, 100 + 90 * (millis() * .001f - began));
      float x, y;
      p.toPlane(simLatitudeNow(), simLongitudeNow(), x, y);
      float sinC = approach::sinDeg(course), cosC = approach::cosDeg(course);
      float right = (x - s.x) * cosC - (y - s.y) * sinC, toGo = -((x - s.x) * sinC + (y - s.y) * cosC);
      pilot.heading = course - constrain((right - rightNm) * 150, -35.f, 35.f);
      if (truthAgl() < leastAgl) leastAgl = truthAgl(), leastAtNm = hypotf(x - p.steps[p.missedPoint].x, y - p.steps[p.missedPoint].y);
      if (toGo < 2) widest = fmaxf(widest, fabsf(right));
      lowest = fminf(lowest, shownAlt() - (final ? mda : isfinite(floorHere) ? floorHere : shownAlt()));
      return toGo < (i == p.missedPoint ? 0 : .25f);
    });
    if (i == p.finalFix) snap("final-fix");
    fromX = s.x, fromY = s.y;
  }
  snap("missed-point");
  auto raised = terrainAlerts();
  printf("%-14s closest the ground came: %.0f ft, %.1f NM before %s; as far as %.2f NM off the line and %.0f ft "
         "under the altitudes; alerts: %s\n",
         flightName.c_str(), leastAgl, leastAtNm, p.steps[p.missedPoint].fix, widest, -lowest, alertsShown().c_str());
  expect(reached && !flight.crashed, "the missed approach point was not reached");
  expect(skipped == 0, "%d steps of the procedure were not flown", skipped);
  expect(fabsf(widest - fabsf(rightNm)) < .12f, "flown %.2f NM off the line, not %.1f", widest, fabsf(rightNm));
  expect(raised.empty(), "a published approach raised %s", phases::joined(raised).c_str());
}
const TableICase tableI[] = {{"tso-i3-kbdl", "KBDL", "RNAV (GPS) RWY 15", "Direct DOCEB"},
                             {"tso-i6-kege", "KEGE", "LDA RWY 25", "Direct WEHAL"},
                             {"tso-i7-kmry", "KMRY", "LOC RWY 28L", "Direct CHRLE"},
                             {"tso-i8-pajn", "PAJN", "RNAV (GPS) Z RWY 08", "From SSR"}};
template <int N>
void onLine() {
  flyTableI(tableI[N], "", 0, 0, 0);
}
template <int N>
void offLeft() {
  flyTableI(tableI[N], "-left", -.3f, 100, 50);
}
template <int N>
void offRight() {
  flyTableI(tableI[N], "-right", .3f, 100, 50);
}

}  // namespace tso

template <class Add>
void tsoFlights(Add add) {
  using namespace tso;
  static std::string names[4][3];
#define TSO_TABLE_I(N)                                                  \
  names[N][0] = tableI[N].name;                                         \
  names[N][1] = names[N][0] + "-left";                                  \
  names[N][2] = names[N][0] + "-right";                                 \
  add(names[N][0].c_str(), onLine<N>);                                  \
  add(names[N][1].c_str(), offLeft<N>);                                 \
  add(names[N][2].c_str(), offRight<N>);
  TSO_TABLE_I(0)
  TSO_TABLE_I(1)
  TSO_TABLE_I(2)
  TSO_TABLE_I(3)
#undef TSO_TABLE_I
}
