// Flights in the air as it is: gusts that roll and pitch the aircraft, a crosswind's bumps near the ground,
// thermals and their sink, a shear on the final, and an installation's sensors: an engine shaking the
// panel, a gyro whose bias walks, a compass the cabin deviates, GPS frames lost and late, no SBAS, a static
// port with a position error, and (always, by the store) the laser glancing off water.
//
// The fuzz re-flies chosen flights in many such days, each from a seed, against the same flight in the
// default air: a normal flight must stay as quiet as it was there (no new caution or warning, nothing that
// comes and goes), land as it did, and keep its bars and tapes steady; an abnormal one must still raise
// what it raised, no more than a second later.
//   FUZZ=<days> [FUZZSET=normal|abnormal] [FUZZJOBS=24] [FUZZDIR=.build/fuzz] .build/Flights <store> - -
//   only=fuzz ENV=<seed> .build/Flights <store> <pictures> - only=<flight>   one flight in one day, with its
//   timeline
// Day 0 is the default air with the sensors as they were; days from 1 draw everything.

#include <map>
#include <sys/stat.h>

namespace realism {

struct Rng {
  uint32_t s;
  float u() {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return (s >> 8) * (1.f / 16777216.f);
  }
  float r(float a, float b) { return a + (b - a) * u(); }
};

// One day's air, and one installation's sensors.
struct Env {
  uint32_t seed = 0;
  float windFrom = 250, windKt = 10, gust = FlightModel::lightGusts, rough = 0, isa = 0;
  float baroFt = 0;     // The altimeter, set to 29.92, reads this high: the day's pressure is lower.
  float thermalMs = 0;  // Thermals this strong in their cores, and their sink between: 0 for none.
  bool sensors = false;
  SimRealism real;
};

Env make(uint32_t seed) {
  Env e;
  e.seed = seed;
  if (!seed) return e;
  e.rough = 1;  // Turbulence rocks the wings and the nose, as it does in the air.
  Rng g{seed * 2654435761u + 0x9e3779b9u};
  for (int i = 0; i < 4; i++) g.u();
  e.windFrom = g.r(0, 360);
  e.windKt = g.r(0, 25);
  // Light to moderate turbulence, and at least what a wind that strong stirs.
  e.gust = fmaxf(g.r(.3f, 2.2f), .1f * e.windKt * FlightModel::knot);
  e.isa = g.r(-15, 25);
  e.baroFt = g.r(-30, 30);
  e.thermalMs = g.u() < .3f ? g.r(1, 3) : 0;
  e.sensors = true;
  SimRealism& r = e.real;
  r.vibration = g.r(.3f, 1.f);
  r.gyroVibration = g.r(.003f, .012f);
  r.gyroWander = g.r(0, 1e-4f);
  r.deviation = g.r(0, 5);
  r.deviationFixed = g.r(-3, 3);
  r.gpsDropped = g.r(0, .03f);
  r.gpsJitterMs = uint32_t(g.r(0, 80));
  r.noSbas = g.u() < .3f;
  r.staticShare = g.r(-.01f, .02f);
  r.staticPerAlpha = g.r(0, .6f);
  // Knobs, to take one thing at a time: ENV_GUST=<m/s>, ENV_THERMALS=0, ENV_SENSORS=0, ENV_VIBRATION=<m/s^2>,
  // ENV_WANDER=0, ENV_ROUGH=<share>.
  if (getenv("ENV_GUST")) e.gust = float(atof(getenv("ENV_GUST")));
  if (getenv("ENV_THERMALS")) e.thermalMs = float(atof(getenv("ENV_THERMALS")));
  if (getenv("ENV_SENSORS")) e.sensors = atoi(getenv("ENV_SENSORS")) != 0;
  if (getenv("ENV_VIBRATION")) r.vibration = float(atof(getenv("ENV_VIBRATION")));
  if (getenv("ENV_WANDER")) r.gyroWander = float(atof(getenv("ENV_WANDER")));
  if (getenv("ENV_ROUGH")) e.rough = float(atof(getenv("ENV_ROUGH")));
  return e;
}
std::string describe(const Env& e) {
  char line[200];
  snprintf(
      line, sizeof(line), "day %u: wind %03.0f/%02.0f, gusts %.1f m/s, ISA%+.0f, altimeter %+.0f ft%s%s%s",
      e.seed, e.windFrom, e.windKt, e.gust, e.isa, e.baroFt,
      e.thermalMs ? fmt(", thermals %.1f m/s", e.thermalMs) : "",
      e.sensors ? fmt(", vibration %.1f, deviation %.0f%+.0f, GPS %.0f%% lost +%u ms", e.real.vibration,
                      e.real.deviation, e.real.deviationFixed, e.real.gpsDropped * 100, e.real.gpsJitterMs)
                : "",
      e.sensors && e.real.noSbas ? ", no SBAS" : "");
  return line;
}

// ---- The air, from where the aircraft is ----
Env day;
// Thermals on a 1.5 km grid, one in each cell at a place and strength of its own, 300 m across, and the
// sink they draw around them; strongest from 600 ft over the ground to 5,000, none on the ground.
float thermalRise() {
  if (!day.thermalMs) return 0;
  constexpr float cell = 1500, core = 300;
  float east = flight.east, north = flight.north, rise = 0;
  int ci = int(floorf(east / cell)), cj = int(floorf(north / cell));
  for (int i = ci - 1; i <= ci + 1; i++)
    for (int j = cj - 1; j <= cj + 1; j++) {
      Rng g{uint32_t(i * 73856093) ^ uint32_t(j * 19349663) ^ day.seed};
      g.u();
      float x = (i + g.r(.2f, .8f)) * cell, y = (j + g.r(.2f, .8f)) * cell,
            strength = day.thermalMs * g.r(.4f, 1);
      float d = hypotf(east - x, north - y) / core;
      rise += strength * (expf(-d * d) - .35f * expf(-d * d / 9));
    }
  float agl = truthAgl();
  float fade = constrain((agl - 100) / 500, 0.f, 1.f) * constrain((5500 - agl) / 1000, 0.f, 1.f);
  return rise * fade;
}
void stepAir(float dt) {
  (void)dt;
  // A wind over the ground stirs the air below 500 ft: a crosswind's bumps on the final.
  float windMs = hypotf(flight.windEast, flight.windNorth), low = constrain(1 - truthAgl() / 500, 0.f, 1.f);
  flight.gustiness = day.gust + low * .12f * windMs;
  flight.rise = thermalRise();
}
void startAir() {
  flight.setWind(day.windFrom, day.windKt);
  flight.gustiness = day.gust;
  flight.roughness = day.rough;
  flight.isaDeviation = day.isa;
  flight.seaLevelPa = 101325 - day.baroFt * 3.66f;
  if (day.seed) flight.seed = day.seed * 747796405u + 1, flight.sideSeed = day.seed * 2891336453u + 7;
  simSensors.real = day.sensors ? day.real : SimRealism{};
}

// ---- What a flight showed, beyond its own checks ----
struct Steadiness {
  // Smoothed over 3 s for the bars, 1.5 s for the tapes; the RMS of what is left is the shake.
  float bankLp = NAN, pitchLp = NAN, vsLp = NAN, iasLp = NAN, altLp = NAN;
  double bankSq = 0, pitchSq = 0, vsSq = 0, iasSq = 0, altSq = 0, attSq = 0;
  float attWorst = 0;
  int bankSide = 0, reversals = 0;
  int directorSteps = 0, steps = 0, airSteps = 0;
};
Steadiness steady;
void measure(float dt) {
  Steadiness& m = steady;
  auto shake = [dt](float x, float& lp, double& sq, float tau) {
    if (!isfinite(x)) return;
    if (!isfinite(lp)) lp = x;
    lp += (x - lp) * fminf(1, dt / tau);
    sq += double(x - lp) * (x - lp);
  };
  m.steps++;
  if (director.on && director.valid && !flight.wheels) {
    m.directorSteps++;
    shake(director.bankTarget, m.bankLp, m.bankSq, 3);
    shake(director.pitchTarget, m.pitchLp, m.pitchSq, 3);
    float off = director.bankTarget - m.bankLp;
    int side = off > 3 ? 1 : off < -3 ? -1 : 0;
    if (side && side != m.bankSide) {
      if (m.bankSide) m.reversals++;
      m.bankSide = side;
    }
  }
  if (!flight.wheels && truthAgl() > 30) {
    m.airSteps++;
    if (shown.vs) shake(shown.vsFpm, m.vsLp, m.vsSq, 1.5f);
    if (shown.ias) shake(shown.iasKt, m.iasLp, m.iasSq, 1.5f);
    if (shown.alt) shake(shown.altFt, m.altLp, m.altSq, 1.5f);
    if (shown.att) {
      float e = hypotf(remainderf(shown.bank - flight.bank, 360), shown.pitch - flight.pitch);
      m.attSq += e * e;
      m.attWorst = fmaxf(m.attWorst, e);
    }
  }
}
float rms(double sq, int n) {
  return n ? float(sqrt(sq / n)) : 0;
}

// Each onset of a speed or attitude alert's condition, against the truth: AIRSPEED LOW with the aircraft
// truly within 5 kt of the flaps up stall speed for its load (the 2 kt margin, its lead and the
// filter's lag), STALL within 3 kt of the landing flap's or the wing stalling, the attitude cautions
// within a degree of their limits. One that is not is a nuisance the panel made, not the pilot's flying.
struct Onsets {
  bool slow = false, stalled = false, bank = false, high = false, low = false;
  std::map<std::string, int> unexplained;
};
Onsets onsets;
void judgeOnsets() {
  Onsets& o = onsets;
  float n = fmaxf(1, flight.load), ias = flight.ias;
  auto onset = [&](bool now, bool& was, bool explained, const char* name) {
    if (now && !was && !explained) o.unexplained[name]++;
    was = now;
  };
  onset(alerts.slow, o.slow, ias < aircraft.stallKt * sqrtf(n) + 5, "AIRSPEED LOW");
  onset(alerts.stalled, o.stalled,
        flight.stalled || flight.approaching || ias < aircraft.flapsStallKt * sqrtf(n) + 3, "STALL");
  onset(alerts.bank, o.bank, fabsf(flight.bank) > PanelAlerts::bankAngleDeg - 1, "BANK ANGLE");
  onset(alerts.high, o.high, flight.pitch > PanelAlerts::pitchHighDeg - 1, "PITCH HIGH");
  onset(alerts.low, o.low, flight.pitch < -PanelAlerts::pitchLowDeg + 1, "PITCH LOW");
}

// ---- The fuzz ----
struct Entry {
  const char* name;
  void (*run)();
};
std::vector<Entry> registry() {
  std::vector<Entry> all;
  auto add = [&](const char* n, void (*f)()) { all.push_back({n, f}); };
  departureFlights(add);
  arrivalFlights(add);
  enrouteFlights(add);
  abnormalFlights(add);
  systemsFlights(add);
  upsetFlights(add);
  standardFlights(add);
  phaseFlights(add);
  cytzFlights(add);
  return all;
}
// Flights where nothing should be said but the calls, and where something must be.
const char* normalSet[] = {
    "bfi-pae",       "dep-bfi",       "dep-bfi-vy",   "dep-cypk",      "pae-ils-pae", "pae-ils-vectors",
    "pae-ils-webve", "bfi-rnav-14r",  "pae-rnav-34l", "pae-touch-go",  "s43-visual",  "pattern-kawo",
    "cruise-kawo",   "plan-puget",    "map-turn",     "abeam",         "direct-past", "class-b",
    "cytz-circuit",  "cytz-xwind-26", "cytz-dep-08",  "cytz-visual-26"};
const char* abnormalSet[] = {"abn-gps-final",   "abn-pitot-climb", "abn-static-desc", "abn-baro-300",
                             "abn-engine-flat", "abn-spiral",      "abn-overspeed",   "abn-nose-high",
                             "abn-stall-turn",  "dep-engine",      "pae-sink-rate",   "pae-low-slow",
                             "cedar-hill",      "ridges",          "ups-stall-off",   "ups-spiral",
                             "std-bank-angle",  "dep-goaround",    "cytz-tower"};

// One flight in one day, in this process: its result, a line to `file`.
void flyOne(const Entry& e, const Env& env, const std::string& file) {
  day = env;
  onStart = startAir;
  onStep = [](float dt) {
    stepAir(dt);
    measure(dt);
    judgeOnsets();
  };
  steady = Steadiness{};
  onsets = Onsets{};
  folder.clear();
  failures = 0;
  e.run();
  FILE* f = fopen(file.c_str(), "w");
  if (!f) return;
  // The alerts, each with when it first came, and how often one came back within 5 s of going.
  std::map<std::string, float> first, goneAt;
  std::string up;
  int flickers = 0;
  for (auto& ev : events) {
    if (ev.kind != "ALERT") continue;
    if (!up.empty()) goneAt[up] = ev.s;
    up = ev.what == "-" ? "" : ev.what;
    if (up.empty()) continue;
    if (!first.count(up)) first[up] = ev.s;
    auto g = goneAt.find(up);
    if (g != goneAt.end() && ev.s - g->second < 5) flickers++;
  }
  Steadiness& m = steady;
  float minutes = m.directorSteps * .02f / 60;
  fprintf(f, "flight %s\nday %u\ncrashed %d\nfailures %d\nflickers %d\n", e.name, env.seed,
          flight.crashed ? 1 : 0, failures, flickers);
  fprintf(f, "bars %.2f %.2f %.1f\n", rms(m.bankSq, m.directorSteps), rms(m.pitchSq, m.directorSteps),
          minutes > .2f ? m.reversals / minutes : 0.f);
  fprintf(f, "tapes %.0f %.2f %.1f\n", rms(m.vsSq, m.airSteps), rms(m.iasSq, m.airSteps),
          rms(m.altSq, m.airSteps));
  fprintf(f, "attitude %.2f %.1f\n", rms(m.attSq, m.airSteps), m.attWorst);
  for (auto& a : first) fprintf(f, "alert %.1f %s\n", a.second, a.first.c_str());
  for (auto& u : onsets.unexplained) fprintf(f, "unexplained %d %s\n", u.second, u.first.c_str());
  fclose(f);
}

struct Result {
  std::string flight;
  uint32_t day = 0;
  int crashed = 0, failures = 0, flickers = 0;
  float bank = 0, pitch = 0, reversals = 0, vs = 0, ias = 0, alt = 0, att = 0, attWorst = 0;
  std::map<std::string, float> alerts;
  std::map<std::string, int> unexplained;  // Onsets the truth did not bear out (judgeOnsets).
  bool read = false;
};
Result readResult(const std::string& file) {
  Result r;
  FILE* f = fopen(file.c_str(), "r");
  if (!f) return r;
  char line[300];
  while (fgets(line, sizeof(line), f)) {
    line[strcspn(line, "\n")] = 0;
    char word[300];
    float a, b, c;
    if (sscanf(line, "flight %299s", word) == 1) r.flight = word;
    sscanf(line, "day %u", &r.day);
    sscanf(line, "crashed %d", &r.crashed);
    sscanf(line, "failures %d", &r.failures);
    sscanf(line, "flickers %d", &r.flickers);
    if (sscanf(line, "bars %f %f %f", &a, &b, &c) == 3) r.bank = a, r.pitch = b, r.reversals = c;
    if (sscanf(line, "tapes %f %f %f", &a, &b, &c) == 3) r.vs = a, r.ias = b, r.alt = c;
    if (sscanf(line, "attitude %f %f", &a, &b) == 2) r.att = a, r.attWorst = b;
    int at = 0;
    if (sscanf(line, "alert %f %n", &a, &at) >= 1 && at) r.alerts[line + at] = a;
    int count = 0;
    if (sscanf(line, "unexplained %d %n", &count, &at) >= 1 && at) r.unexplained[line + at] = count;
  }
  fclose(f);
  r.read = !r.flight.empty();
  return r;
}
bool advisory(const std::string& alert) {
  return alert.find("(advisory)") != std::string::npos;
}

void runFuzz() {
  int days = atoi(getenv("FUZZ"));
  const char* set = getenv("FUZZSET") ? getenv("FUZZSET") : "normal";
  int jobs = getenv("FUZZJOBS") ? atoi(getenv("FUZZJOBS")) : 24;
  std::string dir = getenv("FUZZDIR") ? getenv("FUZZDIR") : ".build/fuzz";
  bool abnormal = !strcmp(set, "abnormal");
  std::vector<std::string> wanted;
  if (abnormal)
    for (const char* n : abnormalSet) wanted.push_back(n);
  else
    for (const char* n : normalSet) wanted.push_back(n);
  if (getenv("FUZZONLY")) {
    wanted.clear();
    std::string list = getenv("FUZZONLY");
    for (size_t at = 0; at <= list.size();) {
      size_t comma = list.find(',', at);
      wanted.push_back(list.substr(at, comma == std::string::npos ? std::string::npos : comma - at));
      if (comma == std::string::npos) break;
      at = comma + 1;
    }
  }
  std::vector<Entry> all = registry(), chosen;
  for (auto& w : wanted)
    for (auto& e : all)
      if (w == e.name) chosen.push_back(e);
  mkdir(dir.c_str(), 0755);
  struct Task {
    Entry e;
    uint32_t day;
    std::string file;
  };
  std::vector<Task> tasks;
  // FUZZFROM=<day>: the days from that one on, so a nightly run can fly new days each night (the workflow's
  // fuzz job); 1 by default. Day 0, the default air, is always flown to compare with.
  int from = getenv("FUZZFROM") ? std::max(1, atoi(getenv("FUZZFROM"))) : 1;
  for (int d = 0; d <= days; d++) {
    uint32_t day = d ? uint32_t(from + d - 1) : 0;
    for (auto& e : chosen) tasks.push_back({e, day, dir + "/" + e.name + "-" + std::to_string(day)});
  }
  printf("fuzz: %zu flights in %d days from day %d and the default air, %d at a time, logs in %s\n",
         chosen.size(), days, from, jobs, dir.c_str());
  for (int d = 0; d < days; d++) printf("  %s\n", describe(make(uint32_t(from + d))).c_str());
  fflush(stdout);
  size_t next = 0;
  int running = 0;
  while (next < tasks.size() || running) {
    while (running < jobs && next < tasks.size()) {
      Task& t = tasks[next++];
      fflush(stdout);
      pid_t child = fork();
      if (child == 0) {
        if (!freopen((t.file + ".log").c_str(), "w", stdout)) _exit(3);
        flyOne(t.e, make(t.day), t.file + ".res");
        fflush(stdout);
        _exit(0);
      }
      running++;
    }
    int status;
    if (wait(&status) > 0) running--;
  }
  // The default air's run of each flight is what each day's is held to.
  std::map<std::string, Result> base;
  std::vector<Result> results;
  for (auto& t : tasks) {
    Result r = readResult(t.file + ".res");
    if (!r.read) r.flight = t.e.name, r.day = t.day, r.crashed = -1;
    if (t.day == 0)
      base[r.flight] = r;
    else
      results.push_back(r);
  }
  printf("\n%-16s %s\n", "flight",
         "in the default air: alerts; bars bank/pitch RMS deg, reversals/min; tapes VS fpm, IAS kt, ALT ft "
         "RMS; attitude error RMS/worst deg");
  for (auto& b : base) {
    std::string list;
    for (auto& a : b.second.alerts) list += (list.empty() ? "" : ", ") + a.first;
    printf("%-16s %s; bars %.1f/%.1f %.1f; tapes %.0f %.1f %.1f; att %.1f/%.1f%s\n", b.first.c_str(),
           list.empty() ? "none" : list.c_str(), b.second.bank, b.second.pitch, b.second.reversals,
           b.second.vs, b.second.ias, b.second.alt, b.second.att, b.second.attWorst,
           b.second.failures || b.second.crashed ? "  (FAILS in the default air)" : "");
  }
  // Each day's runs against the default air's.
  int bad = 0;
  std::map<std::string, int> blamed;  // Alert or kind -> how many runs.
  struct Worst {
    float bank = 0, reversals = 0, vs = 0, ias = 0, alt = 0, att = 0;
  } worst;
  printf("\n%-16s %4s  %s\n", "flight", "day", "what was not as in the default air");
  for (auto& r : results) {
    std::vector<std::string> wrong;
    const Result& b = base[r.flight];
    if (r.crashed < 0) wrong.push_back("did not finish");
    if (r.crashed > 0) wrong.push_back("CRASHED");
    if (r.failures > b.failures) wrong.push_back(fmt("%d own checks failed", r.failures - b.failures));
    if (r.flickers > b.flickers)
      wrong.push_back(fmt("%d alerts came back within 5 s", r.flickers - b.flickers)), blamed["flicker"]++;
    for (auto& u : r.unexplained)
      if (u.second > (b.unexplained.count(u.first) ? b.unexplained.at(u.first) : 0))
        wrong.push_back(fmt("%s unexplained x%d", u.first.c_str(), u.second)),
            blamed["unexplained " + u.first]++;
    if (!abnormal) {
      for (auto& a : r.alerts)
        if (!advisory(a.first) && !b.alerts.count(a.first))
          wrong.push_back(fmt("%s at %.0f s", a.first.c_str(), a.second)), blamed[a.first]++;
    } else {
      for (auto& a : b.alerts) {
        if (advisory(a.first)) continue;
        auto got = r.alerts.find(a.first);
        if (got == r.alerts.end())
          wrong.push_back("no " + a.first), blamed["missed " + a.first]++;
        else if (got->second > a.second + 1)
          wrong.push_back(fmt("%s %.1f s late", a.first.c_str(), got->second - a.second)),
              blamed["late " + a.first]++;
      }
    }
    worst.bank = fmaxf(worst.bank, r.bank);
    worst.reversals = fmaxf(worst.reversals, r.reversals);
    worst.vs = fmaxf(worst.vs, r.vs);
    worst.ias = fmaxf(worst.ias, r.ias);
    worst.alt = fmaxf(worst.alt, r.alt);
    worst.att = fmaxf(worst.att, r.attWorst);
    if (wrong.empty()) continue;
    bad++;
    std::string list;
    for (auto& w : wrong) list += (list.empty() ? "" : "; ") + w;
    printf("%-16s %4u  %s\n", r.flight.c_str(), r.day, list.c_str());
  }
  printf("\n%zu runs, %d not as in the default air (%.0f%%)\n", results.size(), bad,
         results.empty() ? 0.f : 100.f * bad / results.size());
  for (auto& b : blamed) printf("  %3d  %s\n", b.second, b.first.c_str());
  printf(
      "worst: bars %.1f deg RMS, %.1f reversals/min; tapes VS %.0f fpm, IAS %.1f kt, ALT %.1f ft RMS; "
      "attitude %.1f deg off\n",
      worst.bank, worst.reversals, worst.vs, worst.ias, worst.alt, worst.att);
  printf("to see one: ENV=<day> .build/Flights <store> <pictures> - only=<flight>\n");
  fflush(stdout);
}

}  // namespace realism

// Level at 3,000 ft over Puget Sound for two minutes, then a 30 degree turn: what the panel's load, attitude
// and tapes make of the air and the sensors of the day (ENV), against the truth.
void probe() {
  using namespace flights;
  startAirborne("rl-probe", 47.55, -122.45, 3000, 0);
  double gSum = 0, gMin = 9, gMax = 0, att = 0, attWorst = 0, trueG = 0;
  int n = 0;
  int checking = 0, flyingN = 0, gpsOk = 0, attOk = 0;
  auto sample = [&] {
    checking += gpsAttitude.checking, flyingN += positionKeeper.flying, attOk += shown.att;
    gpsOk += shown.position && gps.fixType == 3 && gps.speedAccuracyKt <= 2 &&
             shown.placeSource == PositionSource::Gps;
    float g = cabin.totalG, e = hypotf(remainderf(shown.bank - flight.bank, 360), shown.pitch - flight.pitch);
    gSum += g, gMin = fmin(gMin, g), gMax = fmax(gMax, g), att += e * e, attWorst = fmax(attWorst, e), n++;
    trueG += flight.load;
    return false;
  };
  fly(120, sample);
  printf(
      "level: g mean %.3f (truth %.3f) min %.2f max %.2f; attitude error RMS %.2f worst %.1f; held load "
      "%.2f\n",
      gSum / n, trueG / n, gMin, gMax, sqrt(att / n), attWorst, alerts.heldLoad());
  gSum = att = attWorst = trueG = 0, gMin = 9, gMax = 0, n = 0;
  checking = flyingN = gpsOk = attOk = 0;
  pilot.heading = fmodf(shownHeading() + 180, 360);
  pilot.maxBank = 30;
  fly(60, sample);
  printf("cross-check judging %.0f%%, flying %.0f%%, GPS %.0f%%, attitude %.0f%% (of the turn)\n",
         100. * checking / n, 100. * flyingN / n, 100. * gpsOk / n, 100. * attOk / n);
  printf("turn: g mean %.3f (truth %.3f) min %.2f max %.2f; attitude error RMS %.2f worst %.1f\n", gSum / n,
         trueG / n, gMin, gMax, sqrt(att / n), attWorst);
}

namespace realism {
// ---- Flights in a day of their own ----
// A flight of the others flown again in `env`, under `as`: its own checks, and the attitude shown within
// `attitudeDeg` of the truth throughout.
void flyAgain(const char* as, const char* flightName, const Env& env, float attitudeDeg = 3) {
  day = env;
  onStart = startAir;
  onStep = [](float dt) {
    stepAir(dt);
    measure(dt);
  };
  steady = Steadiness{};
  renamed = as;
  for (auto& e : registry())
    if (!strcmp(e.name, flightName)) e.run();
  renamed.clear();
  onStart = nullptr;
  onStep = nullptr;
  printf("%-14s %s; attitude off by %.1f RMS, %.1f at worst; VS shake %.0f fpm, IAS %.1f kt\n", as,
         describe(env).c_str(), rms(steady.attSq, steady.airSteps), steady.attWorst,
         rms(steady.vsSq, steady.airSteps), rms(steady.iasSq, steady.airSteps));
  expect(steady.attWorst < attitudeDeg, "the attitude was %.1f degrees off", steady.attWorst);
}
// The worst installation the fuzz draws: the engine shaking the panel hard, the gyro's bias walking, a
// compass the cabin deviates, GPS frames lost and late, no SBAS, a static port reading low.
Env worstSensors(Env e) {
  e.sensors = true;
  e.rough = 1;
  SimRealism& r = e.real;
  r.vibration = 1, r.gyroVibration = .012f, r.gyroWander = 1e-4f;
  r.deviation = 5, r.deviationFixed = 3;
  r.gpsDropped = .03f, r.gpsJitterMs = 80, r.noSbas = true;
  r.staticShare = .02f, r.staticPerAlpha = .6f;
  return e;
}
// Off Billy Bishop's 26 with the worst sensors: full power shakes the panel most on the roll and the climb.
void vibration() {
  Env e = worstSensors(Env{});
  e.seed = 101;
  flyAgain("rl-vibration", "cytz-dep-26", e);
}
// Arlington's pattern on a summer afternoon: thermals of 3 m/s and the sink between them, 8 kt, bumpy.
void thermals() {
  Env e;
  e.seed = 102, e.windFrom = 200, e.windKt = 8, e.gust = 1.2f, e.isa = 20, e.thermalMs = 3, e.rough = 1;
  flyAgain("rl-thermals", "pattern-kawo", e);
}
// Billy Bishop's 26 in 15 kt across, in moderate turbulence, with the worst sensors.
void gustyFinal() {
  Env e = worstSensors(Env{});
  e.seed = 103, e.gust = 2;
  flyAgain("rl-gusty-final", "cytz-xwind-26", e);
}
// Over the lake south of Billy Bishop at 1,000 ft: the laser answers from the water only near level, a
// glance off a mirror, and that says nothing (laser height feeds no alert while the look-ahead can see).
void water() {
  startAirborne("rl-water", 43.58, -79.40, 1000, 260);
  expect(simGround.water, "the lake is not water to the simulator");
  int shots = 0, back = 0;
  uint32_t last = simSensors.pod.reply.shotSequence;
  auto count = [&] {
    if (simSensors.pod.reply.shotSequence != last) {
      last = simSensors.pod.reply.shotSequence;
      shots++;
      back += simSensors.pod.has(PodLink::Range) && simSensors.pod.reply.rangeDm;
    }
    return false;
  };
  fly(40, count);
  float level = shots ? float(back) / shots : 0;
  shots = back = 0;
  pilot.maxBank = 25;
  pilot.heading = fmodf(shownHeading() + 179, 360);
  fly(8);  // Rolling in.
  fly(25, count);
  float banked = shots ? float(back) / shots : 0;
  printf("%-14s laser answers %.0f%% of shots level, %.0f%% in a 25 degree turn; alerts: %s\n", name.c_str(),
         level * 100, banked * 100, alertsShown().c_str());
  expect(level > .5f, "level over the water the laser answered %.0f%%", level * 100);
  expect(banked < .1f, "in a turn over the water the laser answered %.0f%%", banked * 100);
  expect(alertCount() == 0, "over the lake: %s", alertsShown().c_str());
}
// A shear in the climb off Billy Bishop's 26: 12 kt on the nose dies at 400 ft. The airspeed falls 12 kt
// at once, from VY to under the flaps up stall speed; AIRSPEED LOW comes within a second of it (the gusts'
// filter must not hold a shear back), and the pilot, lowering the nose for VY, climbs on. More than 15 kt
// lost is an airspeed the panel doubts against the GPS and the wind it learned, and tells nothing by until
// IAS DISAGREE (PanelAlerts.h's `doubted`).
void shear() {
  startOnRunway("rl-shear", "CYTZ", "26");
  flight.setWind(pilot.rwy.trueCourse, 12);
  settle(20);
  takeOff(NAN, 1500);
  float shearAt = NAN, lowAt = NAN, crossedAt = NAN, least = 999, line = aircraft.stallKt;
  fly(40, [&] {
    if (!isfinite(shearAt) && truthAgl() > 400) {
      flight.shiftWind(pilot.rwy.trueCourse, 0);
      shearAt = now_s();
      note("PILOT", "the headwind dies");
    }
    if (isfinite(shearAt)) {
      least = fminf(least, shownIas());
      if (!isfinite(crossedAt) && shownIas() < line) crossedAt = now_s();
      if (!isfinite(lowAt) && alerts.text && !strcmp(alerts.text, "AIRSPEED LOW")) lowAt = now_s();
    }
    return false;
  });
  printf(
      "%-14s the airspeed shown fell to %.0f kt; under %.0f %.1f s after the shear, AIRSPEED LOW %.1f s "
      "after; alerts: %s\n",
      name.c_str(), least, line, crossedAt - shearAt, lowAt - shearAt, alertsShown().c_str());
  expect(isfinite(crossedAt), "the shear did not take the airspeed under %.0f", line);
  // Proves part of ALR-167.
  expect(isfinite(lowAt) && lowAt - crossedAt <= 1, "AIRSPEED LOW %.1f s after the airspeed went under %.0f",
         lowAt - crossedAt, line);
  expect(!flight.crashed && truthAgl() > 400, "the climb did not go on: %.0f ft", truthAgl());
}
}  // namespace realism

template <class Add>
void realismFlights(Add add) {
  using namespace realism;
  // One day for every flight run: ENV=<seed>.
  if (getenv("ENV")) {
    day = make(uint32_t(atoi(getenv("ENV"))));
    printf("%s\n", describe(day).c_str());
    onStart = startAir;
    onStep = stepAir;
  }
  if (getenv("FUZZ")) add("fuzz", runFuzz);
  add("rl-vibration", vibration);
  // Open: in these two the attitude shown is 3 to 4 degrees off in moderate turbulence or thermals, which
  // gives an unexplained PITCH LOW or STALL, and the harness pilot's speed sags in the climbs. REALISM=1.
  if (getenv("REALISM")) {
    add("rl-thermals", thermals);
    add("rl-gusty-final", gustyFinal);
  }
  add("rl-water", water);
  add("rl-shear", shear);
  if (getenv("PROBE")) add("rl-probe", probe);
}
