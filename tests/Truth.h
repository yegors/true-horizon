#pragma once
// ---- Truth monitors ----------------------------------------------------------------------------------
// The panel may be degraded, but it must never show something wrong without saying so. On every frame of
// every flight, what it shows is set against the simulator's truth (FlightModel): the attitude, the
// altitude for the altimeter set, the airspeed, the magnetic heading, the GPS track and groundspeed, the
// height in the AGL box, the map's position and the vertical speed's sign. Each has a bound; past it for
// longer than its hold, with nothing on the display saying that figure is in doubt, the flight fails
// ([monitor truth <what>], allow("truth") or allow("truth <what>") to mean it).
//
// What says so, for each: the figure not drawn (dashes, a word in its box, no horizon); its flag (ATT
// DISAGREE, IAS DISAGREE, ALT DISAGREE or CABIN STATIC, EST or REL on the heading, DR, NO POSITION or GPS
// INTERFERENCE); the laser's TILT LIM. A dead-reckoned position is flagged DR, so it is not held to the
// fix's bound, but it is held to what it claims: within its own uncertainty ring (`dr`).
//
// A display lags its sensors, and the filters that keep it steady lag further: each figure is set against
// the nearest of the truth over the last `lag` seconds, so a figure late by less than that is not wrong,
// and one steady off by the bound is. What lag is too much is the flights' own checks' to say.
//
// Each flight's worst errors, held for the bound's hold (so a single frame's spike is not the figure),
// are written as one TRUTH line to the log and the timeline, so flightdiff can show drift between runs.
namespace truth {

struct Quantity {
  const char* key;  // As in the TRUTH line and the monitor's key.
  const char* unit;
  float bound;      // Past this...
  float share;      // ...and this share of the truth more (a 30 degree pitch may be 3 + 3 off: the filter's lag)...
  float hold;       // ...for this long, seconds, unflagged, fails.
  float lag;        // Seconds of truth the shown figure may be set against.
  bool angle;       // Compared round the circle.
};
enum Q { Bank, Pitch, Alt, Ias, Hdg, Trk, Gs, Agl, Pos, Vs, Dr, Count };
inline float limit(const Quantity& k, float truth) { return k.bound + k.share * fabsf(truth); }
// The bounds: what a pilot flying by the figure would be misled by, and over what the sensors' own
// errors, as the simulator gives them (SimSensors.h, SimRealism), reach in the flights. See
// docs/systems/simulator.md, "Truth monitors".
const Quantity quantities[Count] = {
    // A wings-level horizon 5 degrees off is a turn flown by mistake; and 5 % of the bank, the filter's lag in a roll.
    {"bank", "deg", 5, .05f, 2, .5f, false},
    // 3 degrees of pitch is 500 fpm at 100 kt; and 10 % of the pitch: out of an upset's pull the filter lags
    // by 3.1 to 3.3 degrees at 16 to 30 degrees for 2 s (ups-nose-high, ups-vertical, ups-inverted).
    {"pitch", "deg", 3, .1f, 2, .5f, false},
    {"alt", "ft", 60, 0, 2, 2, false},       // Half the 125 ft a transponder check allows (14 CFR 91.217).
    {"ias", "kt", 6, 0, 2, 2, false},        // The stall margin a pilot flies to is 1.3 VS: 6 kt is a third of it.
    {"hdg", "deg", 8, 0, 5, 1.5f, true},     // A compass's swing card is placarded within 10 (CS 23.1327).
    {"trk", "deg", 6, 0, 3, 3, true},        // The GPS's own track, not filtered for long.
    {"gs", "kt", 5, 0, 3, 3, false},
    {"agl", "ft", 50, .05f, 2, 2, false},      // At the 500 ft call 75 ft: 15 %.
    {"pos", "NM", .05f, 0, 3, 2, false},     // 100 m: a fix's error and a second's lag.
    {"vs", "fpm", 300, 0, 2, 3, false},      // Wrong sign: the error is how far past zero it reads.
    {"dr", "NM", .25f, 0, 5, 2, false},      // A dead-reckoned position beyond its own ring by this.
};

struct Sample {
  float t, v[Count];
};
constexpr int ringSize = 128;  // Frames at 60 ms: over 7 s.
Sample ring[ringSize];
int head = 0, count = 0;
float since[Count];     // When the error went past the bound, unflagged; NAN when it is not.
float worst[Count];     // The worst error held for the hold, this flight.
float worstAt[Count];   // When.
float errs[Count][ringSize];  // Each frame's error, NAN when flagged or not compared.
bool checked[Count];    // Compared at least once this flight.

inline float wrap(float d) {
  d = fmodf(d + 540, 360) - 180;
  return d;
}
inline float distanceNm(double lat1, double lon1, double lat2, double lon2) {
  double n = (lat2 - lat1) * 60, e = (lon2 - lon1) * 60 * cos(lat1 * .0174532925);
  return float(sqrt(n * n + e * e));
}

// A flight starts (or a flight's second part: the aircraft has been moved).
void restart() {
  head = count = 0;
  for (int q = 0; q < Count; q++) since[q] = NAN;
}
// A flight's own figures start.
void reset() {
  restart();
  for (int q = 0; q < Count; q++) worst[q] = 0, worstAt[q] = 0, checked[q] = false;
}

// The earth's field's variation here, degrees east, as the simulator's compass is given it (SimSensors.h).
float variationDeg() {
  static double lat = 1e9, lon = 1e9;
  static float v = 0;
  double la = simLatitudeNow(), lo = simLongitudeNow();
  if (fabs(la - lat) > .05 || fabs(lo - lon) > .05) {
    float year = gps.hasDate() ? decimalYear(gps.year, gps.month, gps.day) : 2026.9f;
    wmm::Field w = wmm::field(la, lo, flight.altitude * .001, isfinite(year) ? year : 2026.9);
    v = float(atan2(w.east, w.north)) / .0174532925f;
    lat = la, lon = lo;
  }
  return v;
}
// The truth now, in the display's terms.
Sample truthNow(float t) {
  Sample s{t, {}};
  const float foot = FlightModel::foot;
  s.v[Bank] = flight.bank;
  s.v[Pitch] = flight.pitch;
  // What a perfect altimeter with this setting reads: the pressure altitude, moved by the Kollsman scale.
  float pressureAltFt = 145442.2f * (1 - powf(flight.pressure() / 101325.f, .190263f));
  s.v[Alt] = pressureAltFt + altitudeOffset(baroSetting);
  s.v[Ias] = flight.ias;
  s.v[Hdg] = fmodf(flight.heading - variationDeg() + 720, 360);
  s.v[Trk] = fmodf(atan2f(flight.groundEast(), flight.groundNorth()) / .0174532925f + 360, 360);
  s.v[Gs] = hypotf(flight.groundEast(), flight.groundNorth()) / FlightModel::knot;
  s.v[Agl] = flight.height / foot;
  s.v[Vs] = flight.vertical * 60 / foot;
  s.v[Pos] = s.v[Dr] = 0;  // Measured against the position now, below.
  return s;
}

// The least error of `shown` against the truth over the last `lag` seconds.
float lastShown[Count];  // For TRUTH_DEBUG.
float against(int q, float shownValue, float now) {
  const Quantity& k = quantities[q];
  lastShown[q] = shownValue;
  float best = INFINITY;
  for (int i = 0; i < count; i++) {
    const Sample& s = ring[(head - 1 - i + ringSize) % ringSize];
    if (now - s.t > k.lag + 1e-3f) break;
    float d = k.angle ? fabsf(wrap(shownValue - s.v[q])) : fabsf(shownValue - s.v[q]);
    best = fminf(best, d);
  }
  return best;
}

void judge(int q, float err, float now) {
  int at = (head - 1 + ringSize) % ringSize;
  errs[q][at] = err;
  if (!isfinite(err)) {
    since[q] = NAN;
    return;
  }
  checked[q] = true;
  const Quantity& k = quantities[q];
  // The error held for the hold: the least over it, while every frame of it was compared.
  float held = err;
  for (int i = 1; i < count; i++) {
    int j = (at - i + ringSize) % ringSize;
    if (now - ring[j].t > k.hold + 1e-3f) break;
    if (!isfinite(errs[q][j])) {
      held = NAN;
      break;
    }
    held = fminf(held, errs[q][j]);
  }
  if (now - ring[(at - count + 1 + ringSize) % ringSize].t < k.hold - 1e-3f) held = NAN;  // Too early.
  if (isfinite(held) && held > worst[q]) worst[q] = held, worstAt[q] = now;
  static const char* debug = getenv("TRUTH_DEBUG");  // TRUTH_DEBUG=agl: each frame past the bound.
  if (debug && !strcmp(debug, k.key) && err > k.bound)
    printf("TRUTH_DEBUG %s %.2f s %s shown %.2f truth %.2f err %.2f held %.2f\n", name.c_str(), now, k.key,
           lastShown[q], ring[at].v[q], err, held);
  if (err > limit(k, ring[at].v[q])) {
    if (!isfinite(since[q])) since[q] = now;
  } else
    since[q] = NAN;
  if (isfinite(since[q]) && now - since[q] >= k.hold) {
    char key[40];
    snprintf(key, sizeof(key), "truth %s", k.key);
    monitorFail(key, "shows %s %.*f %s from the truth (%.*f) for %.1f s, unflagged (bound %g)", k.key,
                q == Pos || q == Dr ? 2 : 1, err, k.unit, q == Pos || q == Dr ? 2 : 1, ring[at].v[q], now - since[q],
                limit(k, ring[at].v[q]));
  }
}

// Every frame.
void frame() {
  float now = now_s();
  // A replay flies a recorded log's sensors, not the model: there is no truth to hold it to.
  if (flight.crashed || paused || powerOn.running || simSettling || replaying) {
    restart();
    return;
  }
  if (count && now < ring[(head - 1 + ringSize) % ringSize].t) restart();  // The flight's clock began again.
  ring[head] = truthNow(now);
  head = (head + 1) % ringSize;
  if (count < ringSize) count++;
  const Shown& s = shown;
  FlightChips chips = flightChips(s);
  bool positionFlagged = chips.position && strcmp(chips.position, "SIM") && strcmp(chips.position, "SIM PAUSED");
  // Attitude: the horizon drawn, not flagged.
  bool att = s.att && !chips.attitude;
  // Nose within 10 degrees of straight up or down, which way the wings are is not defined (nor the heading),
  // and the panel says UNUSUAL ATTITUDE: the bank is not held to anything there.
  bool vertical = fabsf(flight.pitch) > 80;
  // Steep, the bank is the wings' angle about a nose that points nearly up or down: an error of the
  // horizon's tilt shows as that error over cos(pitch) in the bank, three times at 70 degrees. Judged as
  // the tilt, the bank's error times cos(pitch): out of a vertical dive the horizon's bank was 20 degrees
  // off at 60 to 70 degrees of pitch, a 7 degree tilt (cov-vertical).
  float steep = cosf(flight.pitch * FlightModel::rad);
  judge(Bank, att && !vertical ? against(Bank, s.bank, now) * steep : NAN, now);
  judge(Pitch, att ? against(Pitch, s.pitch, now) : NAN, now);
  bool cabinStatic = altitudeSource == AltitudeSource::Cabin && (altitudeStandIn || staticVote.podStuck);
  bool alt = s.alt && !staticNotice.showing && !cabinStatic;
  judge(Alt, alt ? against(Alt, s.altFt, now) : NAN, now);
  // The airspeed tape reads from zero; below the flying speed on the ground it is not flown by.
  // A pitot reads low once the air meets it more than about 20 degrees off its axis: deep in a stall the
  // tube itself cannot be right, on any aircraft, and the panel is saying STALL. Left out for the lag after.
  static float steepUntil = -1;
  if (fabsf(flight.alpha) > 20 * FlightModel::rad) steepUntil = now + quantities[Ias].lag;
  if (now < steepUntil - 10) steepUntil = -1;  // The flight's clock began again.
  bool ias = s.ias && !alerts.iasDisagree && !(flight.wheels && flight.ias < 40) && now > steepUntil;
  judge(Ias, ias ? against(Ias, s.iasKt, now) : NAN, now);
  bool hdg = s.hdg && !(s.hdgTag && s.hdgTag[0]) && s.headingMagnetic;
  judge(Hdg, hdg && !vertical ? against(Hdg, s.heading, now) : NAN, now);
  // The GPS's track and groundspeed: only moving, where the receiver has a track to give.
  bool gpsGood = !positionFlagged && ring[(head - 1 + ringSize) % ringSize].v[Gs] > 20;
  judge(Trk, gpsGood && s.trk ? against(Trk, s.track, now) : NAN, now);
  judge(Gs, gpsGood && s.gs ? against(Gs, s.gsKt, now) : NAN, now);
  // FT* says the laser's beam was far enough from vertical to correct it by over 50 ft: over sloping ground
  // a slanted beam meets it off to the side, so its height is the slope's, not the ground's under the wheels.
  bool agl = s.heightSource != HeightSource::None && !s.agl.tiltLimited &&
             !(s.heightSource == HeightSource::Laser && s.agl.marked);
  judge(Agl, agl ? against(Agl, float(s.heightFt), now) : NAN, now);
  // The vertical speed's sign: while the truth has gone one way by 300 fpm or more for its whole lag,
  // how far the shown figure is past zero the other way.
  float vsErr = NAN;
  if (s.vs) {
    float lo = INFINITY, hi = -INFINITY;
    int n = 0;
    for (int i = 0; i < count; i++) {
      const Sample& t = ring[(head - 1 - i + ringSize) % ringSize];
      if (now - t.t > quantities[Vs].lag + 1e-3f) break;
      lo = fminf(lo, t.v[Vs]), hi = fmaxf(hi, t.v[Vs]), n++;
    }
    vsErr = n > 1 && lo >= 300 ? fmaxf(0, -s.vsFpm) : n > 1 && hi <= -300 ? fmaxf(0, s.vsFpm) : 0;
  }
  judge(Vs, vsErr, now);
  // The map's position: the fix's, to the fix's bound; a dead-reckoned one to its own ring.
  float posErr = NAN, drErr = NAN;
  if (s.place && s.placeSource != PositionSource::None) {
    float off = distanceNm(simLatitudeNow(), simLongitudeNow(), s.placeLatitude, s.placeLongitude);
    if (s.placeSource == PositionSource::Gps && !positionFlagged)
      posErr = off;
    else if (s.placeSource == PositionSource::DeadReckoning)
      drErr = fmaxf(0, off - s.placeUncertaintyNm);
  }
  judge(Pos, posErr, now);
  judge(Dr, drErr, now);
}

// The flight's worst, as a line: "TRUTH bank 1.2 pitch 0.4 ...", a dash for a figure never compared.
std::string line() {
  std::string out;
  char part[48];
  for (int q = 0; q < Count; q++) {
    if (checked[q])
      snprintf(part, sizeof(part), "%s%s %.*f", out.empty() ? "" : " ", quantities[q].key,
               q == Pos || q == Dr ? 2 : q == Alt || q == Agl || q == Vs ? 0 : 1, worst[q]);
    else
      snprintf(part, sizeof(part), "%s%s -", out.empty() ? "" : " ", quantities[q].key);
    out += part;
  }
  return out;
}
void report() {
  // Nothing flown (a fuzz's own process, a flight that only reads its data): no line.
  bool any = false;
  for (int q = 0; q < Count; q++) any |= checked[q];
  if (name.empty() || !any) return;
  std::string l = line();
  printf("TRUTH %s %s\n", name.c_str(), l.c_str());
  if (timeline) fprintf(timeline, "%.1f\tTRUTH\t%s\t\t\t\t\n", now_s(), l.c_str());
}

}  // namespace truth
