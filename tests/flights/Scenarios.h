#pragma once
// Flights written as a few lines of text, not C++: for trying a situation, or keeping one a pilot met,
// without building anything. `scenario=<file>,<file>` runs them instead of the flights here, each one a
// flight. One command a line; # starts a comment; a word with spaces is quoted.
//
//   name <flight name>                       (else the file's name)
//   start runway <airport> <end>             lined up on the threshold, stopped
//   start air <lat> <lon> <feet MSL> <true heading>
//   destination <airport> <end>              the runway the timeline measures from, and lands on
//   wind <from> <knots>     gusts <m/s>      (light gusts, 0.7, unless said)
//   takeoff                                  the roll and the climb to 400 ft, then a climb at VY on that
//   heading hand <heading | -> <altitude> [<fpm>]    flown by hand: a magnetic heading (- keeps it), to an
//   altitude;
//                                            a climb at VY at full power unless a rate is given
//   direct <airport>                         direct-to, as the page does it
//   director <altitude>                      the director on, flying the leg (or the heading) to an altitude
//   approach <airport> "<approach>" "<join>" flown on the director to the minimums (then `land`)
//   land                                     the runway by eye from here: a flare and a landing
//   fail <fault> | fix <fault>               attitude gps jammed cabin-static link pitot pod-static laser
//                                            holes, and the rest of SimFaults by the names in fault() below
//                                            (gyro-drift, gps-jump, ms5525-stuck, sdp33-low, pod-cell ...)
//                                            engine
//   fly <seconds> [until <what>]             final | minimums | wheels | stopped | alert <TEXT> | agl > <ft>
//   |
//                                            agl < <ft>
//   snap <what>                              a picture
//   allow <monitor key>                      a monitor's finding this flight means (Flights.cpp's monitors)
//   expect alert <TEXT> | expect no alert <TEXT> | expect said <phrase> | expect no warning
//   expect landed | expect no crash
//   note <words>

namespace scenarios {

std::vector<std::string> words(const std::string& line) {
  std::vector<std::string> out;
  for (size_t i = 0; i < line.size();) {
    while (i < line.size() && isspace((unsigned char)line[i])) i++;
    if (i >= line.size() || line[i] == '#') break;
    if (line[i] == '"') {
      size_t end = line.find('"', i + 1);
      out.push_back(line.substr(i + 1, end == std::string::npos ? std::string::npos : end - i - 1));
      i = end == std::string::npos ? line.size() : end + 1;
    } else {
      size_t end = i;
      while (end < line.size() && !isspace((unsigned char)line[end])) end++;
      out.push_back(line.substr(i, end - i));
      i = end;
    }
  }
  return out;
}
std::string rest(const std::vector<std::string>& w, size_t from) {
  std::string out;
  for (size_t i = from; i < w.size(); i++) out += (i > from ? " " : "") + w[i];
  return out;
}
bool* fault(const std::string& what) {
  SimFaults& f = simSensors.faults;
  if (what == "attitude") return &f.attitude;
  if (what == "gps") return &f.gps;
  if (what == "jammed") return &f.jammed;
  if (what == "cabin-static") return &f.cabinStatic;
  if (what == "link") return &f.link;
  if (what == "pitot") return &f.pitot;
  if (what == "pod-static") return &f.podStatic;
  if (what == "laser") return &f.laser;
  if (what == "holes") return &f.holes;
  if (what == "attitude-frozen") return &f.attitudeFrozen;
  if (what == "gyro-zero") return &f.gyroZero;
  if (what == "gyro-axis") return &f.gyroAxis;
  if (what == "gyro-drift") return &f.gyroDrift;
  if (what == "attitude-restart") return &f.attitudeRestart;
  if (what == "compass") return &f.compass;
  if (what == "gps-spoof") return &f.gpsSpoof;
  if (what == "gps-restart") return &f.gpsRestart;
  if (what == "gps-2d") return &f.gps2d;
  if (what == "gps-walk") return &f.gpsWalk;
  if (what == "gps-jump") return &f.gpsJump;
  if (what == "gps-frozen") return &f.gpsFrozen;
  if (what == "gps-high") return &f.gpsHigh;
  if (what == "cabin-frozen") return &f.cabinFrozen;
  if (what == "cabin-drift") return &f.cabinDrift;
  if (what == "static-silent") return &f.podStaticSilent;
  if (what == "static-drift") return &f.podStaticDrift;
  if (what == "pitot-leak") return &f.pitotLeak;
  if (what == "pitot-blocked") return &f.pitotBlocked;
  if (what == "ms5525-stuck") return &f.pitotStuck;
  if (what == "ms5525-silent") return &f.pitotSilent;
  if (what == "ms5525-zero") return &f.pitotZero;
  if (what == "sdp33-silent") return &f.secondSilent;
  if (what == "sdp33-low") return &f.secondLow;
  if (what == "oat-silent") return &f.oatSilent;
  if (what == "oat-warm") return &f.oatWarm;
  if (what == "laser-no-echo") return &f.laserNoEcho;
  if (what == "laser-stuck") return &f.laserStuck;
  if (what == "laser-false") return &f.laserFalse;
  if (what == "pod-restart") return &f.podRestart;
  if (what == "pod-bus") return &f.podBus;
  if (what == "pod-cell") return &f.cell;
  if (what == "pod-monitor") return &f.cellMonitor;
  if (what == "pod-gyro") return &f.podGyro;
  if (what == "pod-gyro-frozen") return &f.podGyroFrozen;
  if (what == "pod-gyro-drift") return &f.podGyroDrift;
  if (what == "pod-compass") return &f.podCompass;
  if (what == "pod-compass-turned") return &f.podCompassTurned;
  return nullptr;
}
bool alertUp(const std::string& text) {
  return alerts.text && text == alerts.text;
}

// Runs the scenario in `file` as a flight. A line it cannot read is a FAIL, and the flight ends there.
void run(const std::string& file) {
  std::ifstream in(file);
  std::string line, flightName = file.substr(file.find_last_of("/\\") + 1);
  flightName = flightName.substr(0, flightName.find('.'));
  std::vector<std::vector<std::string>> lines;
  std::vector<int> numbers;
  for (int n = 1; std::getline(in, line); n++) {
    auto w = words(line);
    if (w.empty()) continue;
    if (w[0] == "name" && w.size() > 1) flightName = w[1];
    lines.push_back(w);
    numbers.push_back(n);
  }
  if (lines.empty()) {
    printf("FAIL %s: no scenario in %s\n", flightName.c_str(), file.c_str());
    failures++;
    return;
  }
  static std::string kept;
  kept = flightName;
  bool started = false;
  for (size_t k = 0; k < lines.size(); k++) {
    const auto& w = lines[k];
    const std::string& c = w[0];
    auto bad = [&] {
      if (!started) begin(kept.c_str());
      printf("FAIL %s: %s line %d not understood: %s\n", kept.c_str(), file.c_str(), numbers[k],
             rest(w, 0).c_str());
      failures++;
    };
    auto num = [&](size_t i) { return i < w.size() ? float(atof(w[i].c_str())) : NAN; };
    if (c == "name") continue;
    if (c == "start" && w.size() >= 4 && w[1] == "runway") {
      startOnRunway(kept.c_str(), w[2].c_str(), w[3].c_str());
      started = true;
    } else if (c == "start" && w.size() >= 6 && w[1] == "air") {
      abnormal::startAt(kept.c_str(), num(2), num(3), num(4), num(5));
      pilot.task = Pilot::Hand;
      started = true;
    } else if (!started) {
      bad();
      return;
    } else if (c == "destination" && w.size() >= 3) {
      destination = runway(w[1].c_str(), w[2].c_str());
    } else if (c == "wind" && w.size() >= 3) {
      flight.setWind(num(1), num(2));
    } else if (c == "gusts" && w.size() >= 2) {
      flight.gustiness = num(1);
    } else if (c == "takeoff") {
      pilot.task = Pilot::Takeoff;
      pilot.heading = north.shown(pilot.rwy.trueCourse);
      fly(120, [] { return truthAgl() > 400; });
      expect(!flight.wheels && truthAgl() > 300, "never left the runway: %.0f ft, %.0f kt", truthAgl(),
             flight.ias);
      pilot.task = Pilot::Hand;
      pilot.heading = shownHeading();
      pilot.altitudeFt = shownAlt() + 2000;
      pilot.pitchForSpeed = true;
      pilot.speedKt = aircraft.vyKt;
      pilot.throttle = 1;
    } else if (c == "hand" && w.size() >= 3) {
      pilot.task = Pilot::Hand;
      if (w[1] != "-") pilot.heading = num(1);
      pilot.altitudeFt = num(2);
      // A climb of more than a few hundred feet is flown at VY at full power, levelling at the altitude.
      pilot.pitchForSpeed = w.size() <= 3 && pilot.altitudeFt > shownAlt() + 300;
      if (pilot.pitchForSpeed) pilot.speedKt = aircraft.vyKt, pilot.throttle = 1;
      if (w.size() > 3) pilot.rateFpm = num(3);
    } else if (c == "direct" && w.size() >= 2) {
      Waypoint to = airportPoint(w[1].c_str());
      if (!to.ident[0]) {
        bad();
        return;
      }
      flyDirect(to, -1);
      fly(.5f);
    } else if (c == "director" && w.size() >= 2) {
      if (leg.active) {
        directorOnNav(int(num(1)));
      } else {
        director.engage(directorInputs());
        director.selectHeading(directorInputs(), true);
        director.setAltitude(int(num(1)));
        director.selectAltitude(directorInputs(), false);
        pilot.task = Pilot::Director;
      }
    } else if (c == "approach" && w.size() >= 4) {
      if (!beginApproach(w[1].c_str(), w[2].c_str(), w[3].c_str())) return;
    } else if (c == "land") {
      if (!isfinite(destination.latitude)) {
        bad();
        return;
      }
      pilot.task = Pilot::Land;
      pilot.rwy = destination;
      fly(300, [] { return flight.wheels && flight.ias < 30; });
    } else if ((c == "fail" || c == "fix") && w.size() >= 2) {
      if (w[1] == "engine") {
        pilot.engineFailed = c == "fail";
      } else if (bool* f = fault(w[1])) {
        *f = c == "fail";
      } else {
        bad();
        return;
      }
      note("FAULT", (c == "fail" ? "fails: " : "fixed: ") + w[1]);
    } else if (c == "fly" && w.size() >= 2) {
      float seconds = num(1);
      std::string until = w.size() > 3 && w[2] == "until" ? w[3] : "";
      std::string arg = rest(w, 4);
      float feet = w.size() > 5 ? num(5) : NAN;
      if (until.empty())
        fly(seconds);
      else if (until == "final")
        fly(seconds, [] { return flown.flyer.active && flown.guide.onFinal; });
      else if (until == "minimums")
        fly(seconds, [] { return flown.flyer.active && flown.guide.belowMinimums; });
      else if (until == "wheels")
        fly(seconds, [] { return flight.wheels; });
      else if (until == "stopped")
        fly(seconds, [] { return flight.wheels && flight.ias < 30; });
      else if (until == "alert")
        fly(seconds, [&] { return alertUp(arg); });
      else if (until == "agl" && w.size() > 5 && w[4] == ">")
        fly(seconds, [&] { return truthAgl() > feet; });
      else if (until == "agl" && w.size() > 5 && w[4] == "<")
        fly(seconds, [&] { return truthAgl() < feet; });
      else {
        bad();
        return;
      }
    } else if (c == "snap" && w.size() >= 2) {
      snap(w[1]);
    } else if (c == "allow" && w.size() >= 2) {
      allow(rest(w, 1));
    } else if (c == "note") {
      note("PILOT", rest(w, 1));
    } else if (c == "expect" && w.size() >= 2) {
      std::string what = w[1], arg = rest(w, w[1] == "no" ? 3 : 2);
      if (what == "alert")
        expect(everAlert(arg.c_str()), "no %s", arg.c_str());
      else if (what == "no" && w.size() >= 3 && w[2] == "alert")
        expect(!everAlert(arg.c_str()), "%s", arg.c_str());
      else if (what == "no" && w.size() >= 3 && w[2] == "warning") {
        bool any = false;
        for (auto& e : events) any |= e.kind == "ALERT" && e.what.find("(warning)") != std::string::npos;
        expect(!any, "a warning: %s", alertsShown().c_str());
      } else if (what == "said")
        expect(everSaid(arg.c_str()), "never said \"%s\"", arg.c_str());
      else if (what == "landed")
        expect(flight.wheels && !flight.crashed && flight.ias < 30, "not landed and stopped");
      else if (what == "no" && w.size() >= 3 && w[2] == "crash")
        expect(!flight.crashed, "crashed");
      else {
        bad();
        return;
      }
    } else {
      bad();
      return;
    }
    if (flight.crashed) break;
  }
  printf("%-14s alerts: %s\n", kept.c_str(), alertsShown().c_str());
}

}  // namespace scenarios
