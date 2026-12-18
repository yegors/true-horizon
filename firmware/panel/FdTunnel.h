#pragma once
// The flight director's picture: a box to fly the path marker into, and the tunnel in the sky it
// came from (docs/systems/guidance/README.md, "Flight director").
//
// The box sits off the path marker by the bank and pitch still to make: 2.6 px for each degree of
// bank, PPD for each degree of pitch. It is a square because the advice is judged the same on both
// axes: in once the marker is within 8 px of its middle for a quarter of a second, out past 14 px.
// In, it snaps a little smaller and turns green; held, it stays green and still, and after three
// seconds a small count of the seconds held shows over the nose. Not on an approach's
// final, nor within 1,000 ft of the ground: there the marker's side is for the runway and nothing else.
//
// The tunnel is the track the director will fly, fixed in the sky: the path is flown ahead once,
// with this director's own law and a pilot who follows it, when a target is set, and then left where
// it is. It never moves to meet the aircraft: off it, the bars steer back into it (FlightDirector's
// holdCrossNm, holdTrack and holdAboveFt), so the box is green only on the way back to the path, never beside it.
// Following a straight leg, the tunnel is the way onto the leg and then the course line itself, so
// wandering off it means coming back to the course, not heading straight for the waypoint over ground
// nobody planned. It is drawn again for a new target, after a jump, on a heading after half a mile off
// it for six seconds, or after six seconds well above or below it. Square,
// 220 ft from the middle to each wall, with rails along its corners and the middle of its floor, and a
// frame every 0.2 NM out to 2.2 NM. All of it turns green while the aircraft is inside it, in every shape alike:
// magenta is the way to go while it is not being followed; it steps back once the aircraft has settled in it. Nothing in it flashes: the only motion is the aircraft's own.
//
// Its shape says what is set. Both axes: the tunnel. Only the way to go (a heading or a leg): the curtain,
// the same path with no height, as two walls of light standing on the ground 220 ft either side of it,
// bright at their feet and gone well above the aircraft, with a post at each frame and a glow where each
// meets the ground (the terrain store's ground, else the grid's). Inside it is between the walls. Only the
// altitude: the level, straight ahead along the track (nothing lateral is asked, so no turn), the climb or
// descent to the altitude in magenta and then the altitude itself in ice, a lane 220 ft either side with a
// rung at each frame: level on it, it is a line through the box. Inside it is within 220 ft of its height.
// It is drawn again once the track has been more than 30 degrees off it for three seconds. Setting or
// clearing an axis changes the shape: the new one fades in over the old.
//
// With nothing set but a course to a waypoint (a direct-to, a plan's leg), the course is the curtain all the
// same: the way onto the leg as the director would fly it, then the leg, with no box to fly into. One picture
// for the way to go, whether the director is asked to fly it or not.
//
// While a warning asks for a recovery from the attitude or the speed (ROLL LEFT, PITCH UP, STALL,
// OVERSPEED...), the box fades out in 0.15 s and is not counted in: it flies what was selected, and the
// warning's chevrons are the only thing to follow. It fades back in as the warning goes. PULL UP keeps it:
// the escape it flies is the recovery.
//
// Escaping the ground ahead (FlightDirector.h), the box turns its alert's colour, amber for TERRAIN or
// OBSTACLE and red for PULL UP: it no longer flies what was selected. The colour in and out, with no count of
// seconds held, and chevrons from the path marker to it while the marker is out. The tunnel, the path that was selected, fades away
// until the escape is over and a path is drawn again for what is selected then.

// ---- The box -----------------------------------------------------------------------------------
constexpr float boxHalf = 17, boxIn = 8, boxOut = 14;
struct BoxLock {
  bool on = false;
  uint32_t since = 0, at = 0;  // `at`: when it last came in, for the snap and the bloom.
  float lit = 0;
  void step(bool inside, bool outside, float dt, uint32_t now) {
    if (!on) {
      if (inside) {
        if (!since) since = now ? now : 1;
        if (now - since >= 250) {
          on = true;
          at = now ? now : 1;
          since = 0;
        }
      } else
        since = 0;
    } else if (outside) {
      on = false;
      since = 0;
    }
    lit = fmaxf(0, fminf(1, lit + (on ? dt / .18f : -dt / .4f)));
  }
};
struct BoxCue {
  float dx = 0, dy = 0;     // Pixels from the path marker.
  float anchorX = CX, anchorY = CY;  // The path marker this frame, or the aircraft symbol without one.
  BoxLock lock;
  uint32_t ringAt = 0;      // A target set and reached: one ring from the box.
  // The rings' times, for drawBox and for the phone, which is told each ring by when it began (PhoneLink.h):
  // the green ring's life; an escape's ring's life, and how often one leaves the box.
  static constexpr uint32_t greenRingMs = 750, escapeRingMs = 700, escapeRingEveryMs = 1300;
  // Seconds held in the box, and the last count shown (three seconds or more) once let go.
  float held = 0, last = 0, shown = 0;
  // The escape's colour, one source for the box, its rings and chevrons, its marks on the tapes and the
  // phone's: the alert's that drives it, on screen beside it (PanelAlerts::carried keeps one there for as long
  // as the escape is flown). `escape` 0..1 is how far the box has turned from magenta to the escape's colour,
  // `urgent` 0..1 how far that colour has turned from amber (the caution, TERRAIN or OBSTACLE) to red (the
  // warning, PULL UP). Both move only in alertStep, once a frame after the alerts, and blend over a quarter of
  // a second from the frame the escape or the banner changes: the box is the banner's colour, whatever the
  // manoeuvre. A half turn begun under the caution is amber; a climb under PULL UP is red.
  static constexpr float colourS = .25f;
  float escape = 0, urgent = 0;
  // 0..1: gone while the panel asks for a recovery from the attitude or the speed (PanelAlerts::recovery).
  // The box flies what was selected, and in a spiral that is a pull, which tightens it: the warning's
  // chevrons are the one thing to follow. It comes back as the warning goes.
  float upset = 0;
  void reset() {
    lock = BoxLock{};
    held = last = shown = 0;
    ringAt = 0;
  }
  // `escaping`: no seconds are counted in an escape. `quiet`: no count of seconds shown.
  void step(const BarDock& dock, bool on, bool escaping, float dt, uint32_t now, bool quiet = false) {
    dx = fmaxf(-110, fminf(110, dock.bank * 2.6f));
    dy = fmaxf(-62, fminf(62, -dock.pitch * PPD));
    float off = fmaxf(fabsf(dx), fabsf(dy));
    lock.step(on && off < boxIn, !on || off > boxOut, dt, now);
    if (lock.on && on && !escaping)
      held += dt;
    else if (held > 0) {
      if (held >= 3) last = held;  // A shorter hold was never shown: the count fading out stays the last one's.
      held = 0;
    }
    shown = fmaxf(0, fminf(1, shown + (held >= 3 && !quiet ? dt / .4f : -dt / (quiet ? .5f : 1.5f))));
  }
  // Once a frame, after the alerts: `escaping` while the director flies an escape, `warned` while it is
  // flown under the warning on screen.
  void alertStep(bool escaping, bool warned, float dt) {
    escape = fmaxf(0, fminf(1, escape + (escaping ? dt : -dt) / colourS));
    urgent = fmaxf(0, fminf(1, urgent + (escaping && warned ? dt : -dt) / colourS));
  }
  // The chevrons from the path marker toward the box in an escape: how strongly the i-th (0..2, nearest the
  // marker first) is drawn, 0 for none, and where it sits, its distance from the marker along the way to the
  // box. Each needs room between the marker and the box, so they are swallowed one by one as the marker
  // closes, and none is left once it is in. Their way is the box's, whatever the manoeuvre.
  static constexpr float arrowFirst = 23, arrowGap = 11;
  float arrow(int i) const {
    float dist = hypotf(dx, dy), at = arrowFirst + i * arrowGap, room = dist - half() - 3 - (at + 6);
    if (lock.on || escape <= 0 || room <= 0) return 0;
    return fminf(1, room / 5) * escape;
  }
  // Half the box's side: a little larger while the marker is far, drawing in as it nears.
  float nearness() const {
    float dist = hypotf(dx, dy);
    return smoothStep(lock.on ? 1 : fmaxf(0, fminf(1, 1 - (dist - boxIn) / 64)));
  }
  float half() const { return boxHalf + 10 * (1 - nearness()); }
  float x() const { return anchorX + dx; }
  float y() const { return anchorY + dy; }
};
BoxCue boxCue;
bool directorBoxAt(int& x, int& y, int& half) {
  if (!director.on || !director.valid || guidance.presence <= 0) return false;
  x = int(lroundf(boxCue.x()));
  y = int(lroundf(boxCue.y()));
  half = int(lroundf(boxCue.half()));
  return true;
}
float boxLit() { return boxCue.lock.lit; }
float boxEscape() { return boxCue.escape; }
float boxUpset() {
  return boxCue.upset;
}
float boxUrgent() { return boxCue.urgent; }

// ---- The tunnel's path -------------------------------------------------------------------------
constexpr float tunnelHalfM = 220 * .3048f, tunnelNearM = 40 * .3048f, nmM = 1852;
constexpr float tunnelFrameGapM = .2f * nmM, tunnelAheadM = 2.2f * nmM;
constexpr int tunnelMaxPoints = 240;
struct TunnelPoint {
  float e, n;    // Metres east and north of where the path was flown from.
  float altFt;
  float track;   // True, degrees.
  float s;       // Metres along the path.
  float slope;   // Feet up per metre along, for the straight run past the end.
  float groundFt = NAN;  // The curtain's: the terrain store's ground under it. NAN until the worker says.
};
// What the path is drawn as, by what is set: the wire's PathShape.
enum TunnelShape : uint8_t { ShapeTunnel, ShapeCurtain, ShapeLevel };
struct TunnelPath {
  TunnelPoint p[tunnelMaxPoints];
  int count = 0;
};
// Screen-space pieces, worked out once a frame and drawn band by band. Every line is the one-pixel
// anti-aliased line the map draws thousands of: thick strokes and filled floors cost 7 to 15 ms a
// frame on the panel.
struct TunnelSegment {
  float x0, y0, x1, y1;
  uint16_t colour;
  uint8_t alpha;   // 0..32, at the start.
  uint8_t alpha1;  // At the end: the curtain's posts fade along their length.
};
struct TunnelFrame {
  float q[8];  // Four corners on the screen: top left, top right, bottom right, bottom left.
  uint16_t colour;
  uint8_t alpha;  // 0..32, before the frame's own strength.
};
constexpr int tunnelMaxSegments = 640, tunnelMaxFrames = 24;
struct TunnelPicture {
  TunnelSegment seg[tunnelMaxSegments];
  TunnelFrame frames[tunnelMaxFrames];
  int segs = 0, frameCount = 0;
};
TunnelPath* tunnelNow = psram::make<TunnelPath>();
TunnelPath* tunnelOld = psram::make<TunnelPath>();
TunnelPicture* tunnelPicture = psram::make<TunnelPicture>();

struct TunnelKey {
  uint8_t lateral = 255, family = 255;
  int16_t heading = 0, track = 0;
  int altitude = 0, rate = 0;
  bool levelChange = false;
  double legLat = 0, legLon = 0;  // Where the leg starts: a new direct-to is a new course, even on the same track.
  bool operator!=(const TunnelKey& o) const {
    return lateral != o.lateral || family != o.family || heading != o.heading || track != o.track ||
           altitude != o.altitude || rate != o.rate || levelChange != o.levelChange || legLat != o.legLat ||
           legLon != o.legLon;
  }
};
struct Tunnel {
  bool on = false;
  TunnelKey key;
  float camE = 0, camN = 0;   // The aircraft, in the path's metres, moved on by the GPS track and speed.
  int idx = 0;
  float nearM = 0, latM = 0, vertM = 0, outFor = 0;
  float oldFade = 0;
  uint32_t bornAt = 0;
  bool inside = false;
  uint32_t insideSince = 0;
  float lit = 0, steady = 0, show = 0;
  uint8_t shape = ShapeTunnel, oldShape = ShapeTunnel;
  float levelFt = NAN, oldLevelFt = NAN;  // The level's altitude, where its climb or descent ends. NAN: none.
  float turnedFor = 0;                    // The level: seconds the track has been far off it.
  // Where the path was flown from, for the ground under the curtain. `placed` without a position.
  double originLatitude = 0, originLongitude = 0;
  bool placed = false;
  bool course = false;     // Only a course: drawn with nothing set (courseOnly).
  float courseShown = 0;   // 0..1, its fade, in place of the director's presence.
};
Tunnel tunnel;
bool tunnelShown() { return tunnel.on && tunnel.show > 0; }
// What the path is drawn as now (TunnelShape): what the phone is told.
uint8_t tunnelShape() {
  return tunnel.shape;
}
// Nothing set, but a course to a waypoint: the curtain along it, with no box (the director is not on).
bool courseOnly() {
  if (director.lateralSet() || director.verticalSet() || director.escape != FlightDirector::NoEscape) return false;
  FdInputs in = directorInputs();
  return in.leg && isfinite(in.desiredTrack) && isfinite(in.crossTrackNm);
}
// The director as the path is drawn for: as it is, or flying the course when only a course is there.
FlightDirector pathDirector() {
  FlightDirector fd = director;
  if (courseOnly()) {
    fd.lateral = FlightDirector::Nav;
    fd.vertical = FlightDirector::NoVertical;
    fd.on = true;
  }
  return fd;
}
uint8_t tunnelShapeNow() {
  if (courseOnly()) return ShapeCurtain;
  bool across = director.lateralSet(), up = director.verticalSet();
  return across && up ? ShapeTunnel : across ? ShapeCurtain : ShapeLevel;
}

inline float tunnelWrap(float d) { return remainderf(d, 360); }
// The vertical modes that fly to the selected altitude: the path changes with it, not as they hand over.
inline uint8_t verticalFamily(uint8_t v) {
  return v == FlightDirector::VerticalSpeed || v == FlightDirector::Altitude || v == FlightDirector::LevelChange ? 0 : v;
}
TunnelKey tunnelKeyNow() {
  TunnelKey k;
  const FlightDirector director = pathDirector();
  k.lateral = director.lateral;
  k.family = verticalFamily(director.vertical);
  k.heading = director.lateral == FlightDirector::Heading ? int16_t(lroundf(director.selectedHeading)) : 0;
  FdInputs in = directorInputs();
  k.track = director.lateral == FlightDirector::Nav && isfinite(in.desiredTrack) ? int16_t(lroundf(in.desiredTrack / 5)) : 0;
  k.altitude = k.family == 0 ? director.selectedAltitude : 0;
  k.rate = k.family == 0 && !director.levelChange ? director.selectedRate : 0;
  k.levelChange = director.levelChange;
  if (director.lateral == FlightDirector::Nav && leg.active) k.legLat = leg.fromLatitude, k.legLon = leg.fromLongitude;
  return k;
}
bool steeringByApproach();  // PanelActions.h: an approach's own course (arcs, holds) is being flown.

// Flies the path ahead from here: a copy of the director, and an aircraft that follows its bars,
// in this wind, until it has settled for six seconds and gone at least 1.5 NM, or 7 NM in all. The level's
// is flown wings level, straight on along the track: nothing lateral is asked. The curtain's stays at the
// height it began: it has none of its own.
void flyTunnel(const Shown& s, TunnelPath& out, uint8_t shape) {
  bool straight = shape == ShapeLevel, flatOut = shape == ShapeCurtain;
  out.count = 0;
  FdInputs in = directorInputs();
  in.holdCrossNm = in.holdAboveFt = in.holdTrack = NAN;  // The path being flown is the one to hold, not the last one.
  FlightDirector fd = pathDirector();
  fd.escape = FlightDirector::NoEscape;  // The path of what is selected, never of an escape.
  float variation = tunnelWrap(s.courseTrue - north.shown(s.courseTrue));  // Display north to true.
  float tas = s.tas && s.tasKt > 40 ? s.tasKt : s.courseKt;
  float heading = s.heading, track = north.shown(s.courseTrue);
  // The wind is what makes the track differ from the heading now, so the path starts on the track flown.
  float windE = 0, windN = 0;
  if (s.headingMagnetic || !s.hdgTag) {
    float h = (heading + variation) * 0.0174532925f, t = s.courseTrue * 0.0174532925f;
    windE = s.courseKt * sinf(t) - tas * sinf(h);
    windN = s.courseKt * cosf(t) - tas * cosf(h);
    float w = hypotf(windE, windN);
    if (w > 60) windE *= 60 / w, windN *= 60 / w;
  } else
    heading = track;
  float desired = in.desiredTrack, cross0 = in.crossTrackNm;
  float rightE = isfinite(desired) ? cosf((desired + variation) * 0.0174532925f) : 0;
  float rightN = isfinite(desired) ? -sinf((desired + variation) * 0.0174532925f) : 0;
  float e = 0, n = 0, alt = s.altFt, vs = flatOut ? 0 : s.vsFpm, bank = straight ? 0 : s.bank, along = 0,
        calm = 0, lastStored = -1e9f;
  float vs0 = s.vsFpm;
  uint32_t now = frameNow;
  constexpr float dt = .5f;
  auto store = [&](float trackTrue, float slope) {
    if (out.count >= tunnelMaxPoints) return;
    out.p[out.count++] = TunnelPoint{e, n, alt, trackTrue, along, slope};
    lastStored = along;
  };
  float trackTrue = s.courseTrue, slope = 0;
  store(trackTrue, 0);
  for (int i = 0; i < 840 && along < 7 * nmM; i++) {
    in.bank = bank;
    in.pitch = 0;
    in.heading = fmodf(heading + 720, 360);
    in.track = fmodf(track + 720, 360);
    in.tasKt = tas;
    in.altitudeFt = alt;
    in.vsFpm = vs;
    if (in.leg) in.crossTrackNm = cross0 + (e * rightE + n * rightN) / nmM;
    if (isfinite(in.pathFt)) in.pathFt += in.pathFpm * dt / 60;
    now += 500;
    fd.update(in, dt, now);
    bank = straight ? 0 : fd.bankTarget;
    heading += 1091 * tanf(bank * 0.0174532925f) / fmaxf(tas, 40) * dt;
    float h = (heading + variation) * 0.0174532925f;
    float ve = tas * sinf(h) + windE, vn = tas * cosf(h) + windN, gs = fmaxf(20, hypotf(ve, vn));
    trackTrue = fmodf(atan2f(ve, vn) * 57.2957795f + 360, 360);
    track = trackTrue - variation;
    float toGo = fd.selectedAltitude - alt, target = vs0;
    uint8_t v = fd.vertical;
    if (v == FlightDirector::VerticalSpeed || v == FlightDirector::Altitude || v == FlightDirector::Glidepath)
      target = fd.rateTarget;
    else if (v == FlightDirector::LevelChange)
      target = (toGo > 0 ? 1 : -1) * fmaxf(fabsf(vs0), 300);
    if (flatOut) target = 0;
    vs += (target - vs) * fminf(1, dt / 1.2f);
    alt += vs / 60 * dt;
    float metres = gs * .514444f * dt;
    e += ve * .514444f * dt;
    n += vn * .514444f * dt;
    along += metres;
    slope = vs / 60 * dt / metres;
    bool flat = v == FlightDirector::VerticalSpeed || v == FlightDirector::Altitude || v == FlightDirector::LevelChange;
    bool calmLateral = fabsf(bank) < .3f && (fd.lateral != FlightDirector::Heading || fabsf(tunnelWrap(fd.selectedHeading - heading)) < 1);
    bool calmVertical = fabsf(vs - target) < 40 && (!flat || (fabsf(toGo) < 15 && fabsf(vs) < 40));
    calm = calmLateral && calmVertical ? calm + dt : 0;
    if (along - lastStored >= 90) store(trackTrue, flat ? 0 : slope);
    if (calm > 6 && along > 1.5f * nmM) break;
  }
  if (out.p[out.count - 1].s < along) store(trackTrue, slope);
  out.p[out.count - 1].slope = slope;
  // Following a straight leg, the tunnel is the way onto it and then the leg itself: the flown path is
  // eased onto the course line as it settles there (close to it and nearly parallel), and its last mile
  // is on it exactly, so the straight part ahead is the leg and nothing else.
  if (fd.lateral == FlightDirector::Nav && in.leg && isfinite(desired) && !steeringByApproach()) {
    float courseTrue = desired + variation, end = out.p[out.count - 1].s, w = 0;
    for (int i = 0; i < out.count; i++) {
      TunnelPoint& p = out.p[i];
      float cross = cross0 + (p.e * rightE + p.n * rightN) / nmM;
      float settled = smoothStep(1 - fabsf(cross) / .08f) * smoothStep(1 - fabsf(tunnelWrap(p.track - courseTrue)) / 8);
      w = fmaxf(w, fmaxf(settled, smoothStep(1 - (end - p.s) / nmM)));
      p.e -= cross * nmM * rightE * w;
      p.n -= cross * nmM * rightN * w;
      p.track = fmodf(p.track + tunnelWrap(courseTrue - p.track) * w + 360, 360);
    }
  }
}
// Straight on past the settled end, at the slope it ended on.
void extendTunnel(TunnelPath& path, float toM) {
  if (!path.count) return;
  while (path.count < tunnelMaxPoints && path.p[path.count - 1].s < toM) {
    TunnelPoint q = path.p[path.count - 1];
    float t = q.track * 0.0174532925f, step = 90;
    q.e += sinf(t) * step;
    q.n += cosf(t) * step;
    q.s += step;
    q.altFt += q.slope * step;
    q.groundFt = NAN;
    path.p[path.count++] = q;
  }
}
void buildTunnel(const Shown& s) {
  if (tunnelNow->count) {
    // The old path fades out where it is, in the new path's metres.
    *tunnelOld = *tunnelNow;
    for (int i = 0; i < tunnelOld->count; i++) {
      tunnelOld->p[i].e -= tunnel.camE;
      tunnelOld->p[i].n -= tunnel.camN;
    }
    tunnel.oldFade = 1;
    tunnel.oldShape = tunnel.shape;
    tunnel.oldLevelFt = tunnel.levelFt;
  }
  tunnel.camE = tunnel.camN = 0;
  tunnel.shape = tunnelShapeNow();
  // The level's altitude: the one its climb or descent goes to. A glide or a lost altitude has none.
  tunnel.levelFt = tunnel.shape == ShapeLevel && verticalFamily(director.vertical) == 0
                       ? float(director.selectedAltitude)
                       : NAN;
  tunnel.placed = s.place;
  tunnel.originLatitude = s.placeLatitude;
  tunnel.originLongitude = s.placeLongitude;
  flyTunnel(s, *tunnelNow, tunnel.shape);
  // The level's altitude is the one selected exactly, from where the climb or descent comes within 15 ft of
  // it: the model's last few feet of capture would leave it a little off, and drifting along the run ahead.
  if (isfinite(tunnel.levelFt)) {
    bool there = false;
    for (int i = 0; i < tunnelNow->count; i++) {
      TunnelPoint& p = tunnelNow->p[i];
      there = there || fabsf(p.altFt - tunnel.levelFt) < 15;
      if (there) p.altFt = tunnel.levelFt, p.slope = 0;
    }
  }
  extendTunnel(*tunnelNow, tunnelNow->p[tunnelNow->count - 1].s + 2 * nmM);
  tunnel.idx = 0;
  tunnel.outFor = tunnel.turnedFor = 0;
  tunnel.bornAt = frameNow ? frameNow : 1;
}
// Where the aircraft is against the path: the nearest point, and how far across and up from it.
void placeOnTunnel(float altFt) {
  const TunnelPath& P = *tunnelNow;
  if (P.count < 2) return;
  int best = tunnel.idx < P.count - 1 ? tunnel.idx : P.count - 2;
  float bestD = 1e18f;
  for (int j = best > 20 ? best - 20 : 0; j < P.count - 1 && j < best + 60; j++) {
    float de = P.p[j].e - tunnel.camE, dn = P.p[j].n - tunnel.camN, d = de * de + dn * dn;
    if (d < bestD) bestD = d, best = j;
  }
  tunnel.idx = best;
  tunnel.nearM = sqrtf(bestD);
  const TunnelPoint& p = P.p[best];
  float t = p.track * 0.0174532925f;
  tunnel.latM = (tunnel.camE - p.e) * cosf(t) - (tunnel.camN - p.n) * sinf(t);
  tunnel.vertM = (altFt - p.altFt) * .3048f;
}
// The ground under the curtain: the terrain worker reads it for the points in reach that lack it, from the
// windows it keeps around the aircraft (Terrain.h, GroundAsk). One set at a time, matched by its serial: the
// next is asked once the last is answered, or after a second.
struct CurtainAsk {
  uint32_t serial = 0, born = 0, at = 0;
  int count = 0;
  float s[terrain::groundPoints];  // Metres along the path of each point asked for.
};
CurtainAsk curtainAsk;
void askCurtainGround() {
  terrain::GroundAsk& g = terrain::groundAsk;
  TunnelPath& P = *tunnelNow;
  if (tunnel.shape != ShapeCurtain || !tunnel.placed || !terrain::fetch || P.count < 2) {
    g.count = 0;
    return;
  }
  const terrain::Mesh* m = terrain::front;
  bool mine = curtainAsk.born == tunnel.bornAt && curtainAsk.serial;
  bool answered = mine && m && m->groundSerial == curtainAsk.serial;
  if (answered)
    for (int i = 0, j = 0; i < curtainAsk.count; i++) {
      while (j < P.count && P.p[j].s < curtainAsk.s[i]) j++;
      if (j < P.count && P.p[j].s == curtainAsk.s[i] && isfinite(m->groundM[i]))
        P.p[j].groundFt = m->groundM[i] / .3048f;
    }
  if (mine && !answered && curtainAsk.count && frameNow - curtainAsk.at < 1000) return;
  float here = P.p[tunnel.idx].s;
  curtainAsk.count = 0;
  for (int i = 0; i < P.count && curtainAsk.count < terrain::groundPoints; i++) {
    const TunnelPoint& p = P.p[i];
    if (p.s < here - .3f * nmM || isfinite(p.groundFt)) continue;
    if (p.s > here + tunnelAheadM + 200) break;
    g.east[curtainAsk.count] = p.e;
    g.north[curtainAsk.count] = p.n;
    curtainAsk.s[curtainAsk.count++] = p.s;
  }
  curtainAsk.serial = curtainAsk.serial + 1 ? curtainAsk.serial + 1 : 1;
  curtainAsk.born = tunnel.bornAt;
  curtainAsk.at = frameNow;
  g.serial = curtainAsk.serial;
  g.count = curtainAsk.count;
  g.latitude = tunnel.originLatitude;
  g.longitude = tunnel.originLongitude;
}
// Once a frame, after the director: keep the path, and see whether the aircraft is in it.
void stepTunnel(const Shown& s, float dt) {
  // Only for what is set, or a course with nothing set: an escape flown with nothing set has no path.
  tunnel.course = courseOnly();
  bool can = ((director.on && (director.lateralSet() || director.verticalSet()) && director.valid) || tunnel.course) &&
             s.att && s.hdg && s.alt && s.vs && s.course && !s.courseFromNose && s.courseKt >= 30 && !powerOn.running;
  tunnel.courseShown = fmaxf(0, fminf(1, tunnel.courseShown + (tunnel.course ? dt : -dt) / .3f));
  if (!can) {
    tunnel.on = false;
    tunnelNow->count = tunnelOld->count = 0;
    tunnel.show = 0;
    tunnel.inside = false;
    tunnel.lit = 0;
    tunnel.key = TunnelKey{};
    return;
  }
  // Moved on by the GPS track and speed, as the ground grid is, so it never steps with a fix.
  float metres = s.courseKt * .514444f * dt, t = s.courseTrue * 0.0174532925f;
  tunnel.camE += metres * sinf(t);
  tunnel.camN += metres * cosf(t);
  TunnelKey key = tunnelKeyNow();
  bool busy = guidance.heading.active || guidance.altitude.active || guidance.nav.active ||
              (isfinite(tunnel.levelFt) && fabsf(s.altFt - tunnel.levelFt) > tunnelHalfM / .3048f);
  if (!tunnel.on || key != tunnel.key || !tunnelNow->count) {
    tunnel.key = key;
    tunnel.on = true;
    buildTunnel(s);
  }
  placeOnTunnel(s.altFt);
  // The path stays where it was set: off it, the bars steer back into it. Following a leg it is the leg,
  // and only a jump draws it again. On a heading it is drawn again from here only half a mile off it for
  // six seconds, or a mile away; above or below it, 550 ft off for six seconds. The curtain has no height
  // to be off. The level is along the track it was drawn on: turned more than 30 degrees off that for three
  // seconds, it is drawn again along the new one.
  bool nav = pathDirector().lateral == FlightDirector::Nav;
  bool out = (tunnel.shape != ShapeCurtain && fabsf(tunnel.vertM) > tunnelHalfM * 2.5f) ||
             (!nav && fabsf(tunnel.latM) > .5f * nmM);
  tunnel.outFor = out ? tunnel.outFor + dt : 0;
  bool turned =
      tunnel.shape == ShapeLevel && fabsf(tunnelWrap(s.courseTrue - tunnelNow->p[tunnel.idx].track)) > 30;
  tunnel.turnedFor = turned ? tunnel.turnedFor + dt : 0;
  if (tunnel.nearM > (nav ? 4 : 1) * nmM || tunnel.outFor > 6 || tunnel.turnedFor > 3) {
    buildTunnel(s);
    placeOnTunnel(s.altFt);
  }
  // A little behind and enough ahead; the settled end only ever grows straight on.
  TunnelPath& P = *tunnelNow;
  if (tunnel.idx > 8) {
    int drop = tunnel.idx - 8;
    memmove(P.p, P.p + drop, sizeof(TunnelPoint) * (P.count - drop));
    P.count -= drop;
    tunnel.idx -= drop;
  }
  if (P.p[P.count - 1].s - P.p[tunnel.idx].s < tunnelAheadM + 600) extendTunnel(P, P.p[tunnel.idx].s + tunnelAheadM + nmM);
  if (tunnel.oldFade > 0) {
    tunnel.oldFade -= dt / .8f;
    if (tunnel.oldFade <= 0) tunnelOld->count = 0;
  }
  askCurtainGround();
  // Inside it: half a second to be in, a wider wall to be out. Between the curtain's walls at any height;
  // at the level's height wherever it is across.
  float across = tunnel.shape == ShapeLevel ? 0 : fabsf(tunnel.latM),
        up = tunnel.shape == ShapeCurtain ? 0 : fabsf(tunnel.vertM);
  bool inNow = across < tunnelHalfM && up < tunnelHalfM;
  bool outNow = across > tunnelHalfM * 1.15f || up > tunnelHalfM * 1.15f;
  if (!tunnel.inside) {
    if (inNow) {
      if (!tunnel.insideSince) tunnel.insideSince = frameNow ? frameNow : 1;
      if (frameNow - tunnel.insideSince > 500) tunnel.inside = true, tunnel.insideSince = 0;
    } else
      tunnel.insideSince = 0;
  } else if (outNow)
    tunnel.inside = false;
  tunnel.lit = fmaxf(0, fminf(1, tunnel.lit + (tunnel.inside ? dt : -dt) / .6f));
  // Bright while there is somewhere new to go; settled and inside it, it steps back.
  tunnel.steady = !busy && tunnel.inside ? tunnel.steady + dt : 0;
  float want = director.escaping() ? 0 : tunnel.steady > 3 ? .45f : 1;
  tunnel.show += fmaxf(-dt / 1.5f, fminf(dt / .5f, want - tunnel.show));
}

// The path the tunnel holds, for the bars to steer back into. Only the path drawn for what is selected
// now: a new target is given its own path first.
void holdTunnel(FdInputs& in) {
  if (!tunnel.on || tunnelNow->count < 2 || tunnelKeyNow() != tunnel.key || director.escaping()) return;
  // On a heading, across it and toward the track it settles on: its last point's, as it runs on straight.
  if (director.lateral == FlightDirector::Heading) {
    in.holdCrossNm = tunnel.latM / nmM;
    in.holdTrack = north.shown(tunnelNow->p[tunnelNow->count - 1].track);
  }
  // The curtain has no height to hold; the level's is along the track it was drawn on, and only near it.
  if (tunnel.shape == ShapeTunnel || (tunnel.shape == ShapeLevel && !tunnel.turnedFor))
    in.holdAboveFt = tunnel.vertM / .3048f;
}

// ---- Seeing it ---------------------------------------------------------------------------------
struct Cam {
  float f, r, u;  // Metres forward, right and up of the aircraft.
};
struct TunnelView {
  float sinH, cosH, camE, camN, altFt;
  const Attitude* att;
  Cam of(float e, float n, float altitude) const {
    float de = e - camE, dn = n - camN;
    return Cam{de * sinH + dn * cosH, de * cosH - dn * sinH, (altitude - altFt) * .3048f};
  }
  void screen(const Cam& c, float& x, float& y) const { att->screen(focal * c.r / c.f, -focal * c.u / c.f, x, y); }
};
inline Cam cut(const Cam& p, const Cam& q) {
  float t = (tunnelNearM - p.f) / (q.f - p.f);
  return Cam{tunnelNearM, p.r + (q.r - p.r) * t, p.u + (q.u - p.u) * t};
}
inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
inline uint8_t alpha32(float a) { return uint8_t(lroundf(clamp01(a) * opaque)); }

// The camera-space corners of the tunnel at one path point: top left, top right, bottom right,
// bottom left, and the middle of the floor.
struct Section {
  Cam c[5];
  float d;  // Metres ahead of the aircraft along the path.
  bool used;
};
void sectionAt(const TunnelView& v, const TunnelPoint& p, float here, Section& out) {
  float t = p.track * 0.0174532925f, re = cosf(t) * tunnelHalfM, rn = -sinf(t) * tunnelHalfM, h = tunnelHalfM / .3048f;
  out.c[0] = v.of(p.e - re, p.n - rn, p.altFt + h);
  out.c[1] = v.of(p.e + re, p.n + rn, p.altFt + h);
  out.c[2] = v.of(p.e + re, p.n + rn, p.altFt - h);
  out.c[3] = v.of(p.e - re, p.n - rn, p.altFt - h);
  out.c[4] = v.of(p.e, p.n, p.altFt - h);
  out.d = p.s - here;
  out.used = true;
}
// Faint far away, gone at the end of the reach; green all along while the aircraft is inside. Once only the
// nearest 0.7 NM turned green, and the curtain's nearest 0.6 NM: inside the curtain the rest stayed magenta, as if
// not followed (17 December 2026). `d` is kept for the fade.
inline float tunnelFar(float d) {
  float x = clamp01(1 - d / tunnelAheadM);
  return x * sqrtf(x);
}
inline uint16_t tunnelColour(float) { return mix(navInk, good, unsigned(lroundf(tunnel.lit * opaque))); }
// How far along the path the aircraft is: its nearest point's distance, moved on by how far past that point it
// is. Measured from the point alone it would step 90 m at a time, and every fade along the path with it.
inline float tunnelHere(const TunnelPath& P, int from, const TunnelView& v) {
  const TunnelPoint& p = P.p[from];
  float t = p.track * 0.0174532925f;
  return p.s + (v.camE - p.e) * sinf(t) + (v.camN - p.n) * cosf(t);
}
// Whether a point starts a new section: one in each `every` metres of the path, by its own distance along it,
// so the points that make the rails are the same ones frame after frame as the aircraft flies on.
inline bool newSection(float s, float lastUsed, float every) { return floorf(s / every) != floorf(lastUsed / every); }

void projectLayer(const TunnelPath& P, int from, float alpha, const TunnelView& v) {
  TunnelPicture& pic = *tunnelPicture;
  if (P.count < 2 || alpha <= .01f) return;
  float here = tunnelHere(P, from, v);
  float bx = boxCue.x(), by = boxCue.y(), bh = director.on ? boxCue.half() : 0;
  static Section prev, cur;
  prev.used = false;
  float lastUsed = -1e9f;
  for (int i = 0; i < P.count; i++) {
    const TunnelPoint& p = P.p[i];
    if (p.s < here - .3f * nmM || p.s > here + tunnelAheadM) {
      prev.used = false;
      continue;
    }
    // A section every 180 m or so: closer than that the curve is already smooth on the screen.
    bool last = i + 1 >= P.count || P.p[i + 1].s > here + tunnelAheadM;
    if (prev.used && !newSection(p.s, lastUsed, 210) && !last) continue;
    sectionAt(v, p, here, cur);
    lastUsed = p.s;
    if (prev.used) {
      float f = tunnelFar(cur.d);
      uint16_t colour = tunnelColour(cur.d);
      // The rails: four corners and the floor's middle line. They fade as they come close, so
      // nothing sweeps across the view, and where they would run behind the box.
      for (int r = 0; r < 5 && f > 0 && pic.segs < tunnelMaxSegments; r++) {
        Cam a = prev.c[r], b = cur.c[r];
        float near = clamp01((fminf(a.f, b.f) / .3048f - 250) / 900);
        if (near <= 0 || (a.f < tunnelNearM && b.f < tunnelNearM)) continue;
        if (a.f < tunnelNearM) a = cut(a, b);
        if (b.f < tunnelNearM) b = cut(b, a);
        TunnelSegment& sg = pic.seg[pic.segs];
        v.screen(a, sg.x0, sg.y0);
        v.screen(b, sg.x1, sg.y1);
        float clear = bh > 0 ? clamp01((hypotf(sg.x1 - bx, sg.y1 - by) - bh - 8) / 40) : 1;
        sg.alpha = alpha32((r < 4 ? .85f : .4f) * f * near * clear * alpha);
        sg.colour = colour;
        sg.alpha1 = sg.alpha;
        if (sg.alpha) pic.segs++;
      }
    }
    prev = cur;
  }
  // The frames, at fixed places along the path.
  for (float at = ceilf((here - 90) / tunnelFrameGapM) * tunnelFrameGapM; at <= here + tunnelAheadM; at += tunnelFrameGapM) {
    if (pic.frameCount >= tunnelMaxFrames) break;
    int j = from + 1;
    while (j > 1 && P.p[j - 1].s > at) j--;  // A frame a little behind the nearest point: on its own piece.
    while (j < P.count && P.p[j].s < at) j++;
    if (j >= P.count) break;
    const TunnelPoint &A = P.p[j - 1], &B = P.p[j];
    float u = clamp01((at - A.s) / fmaxf(1, B.s - A.s));
    TunnelPoint m{A.e + (B.e - A.e) * u, A.n + (B.n - A.n) * u, A.altFt + (B.altFt - A.altFt) * u,
                  A.track + tunnelWrap(B.track - A.track) * u, at, 0};
    Section s;
    sectionAt(v, m, here, s);
    bool behind = false;
    for (int k = 0; k < 4; k++) behind |= s.c[k].f < tunnelNearM;
    if (behind) continue;
    // Each stays until it is flown through: it goes over its last 70 m, as its frame sweeps out past the
    // edges of the view.
    float nearest = fminf(fminf(s.c[0].f, s.c[1].f), fminf(s.c[2].f, s.c[3].f));
    float a = alpha * tunnelFar(s.d) * clamp01((nearest - 35) / 70);
    if (a <= .01f) continue;
    TunnelFrame& fr = pic.frames[pic.frameCount];
    for (int k = 0; k < 4; k++) v.screen(s.c[k], fr.q[2 * k], fr.q[2 * k + 1]);
    float cx = (fr.q[0] + fr.q[4]) / 2, cy = (fr.q[1] + fr.q[5]) / 2, half = fabsf(fr.q[4] - fr.q[0]) / 2;
    // Small far frames gathered around the box would only crowd it.
    if (bh > 0 && fabsf(cx - bx) < half + bh && fabsf(cy - by) < half + bh) a *= clamp01((half - 30) / 25);
    fr.alpha = alpha32(a);
    fr.colour = tunnelColour(s.d);
    if (fr.alpha) pic.frameCount++;
  }
}
// ---- The curtain and the level -----------------------------------------------------------------
// A piece of either, with the part of it within the box cut out, so the box stays clear wherever they
// cross it. The alpha runs from a0 to a1 along it.
void tunnelPiece(float x0, float y0, float x1, float y1, uint16_t colour, float a0, float a1) {
  TunnelPicture& pic = *tunnelPicture;
  auto put = [&](float t0, float t1) {
    if (pic.segs >= tunnelMaxSegments || t1 - t0 < .001f) return;
    float b0 = a0 + (a1 - a0) * t0, b1 = a0 + (a1 - a0) * t1;
    TunnelSegment& g = pic.seg[pic.segs];
    g = TunnelSegment{
        x0 + (x1 - x0) * t0, y0 + (y1 - y0) * t0, x0 + (x1 - x0) * t1, y0 + (y1 - y0) * t1, colour,
        alpha32(b0),         alpha32(b1)};
    if (g.alpha || g.alpha1) pic.segs++;
  };
  if (a0 <= .01f && a1 <= .01f) return;
  float half = director.on ? boxCue.half() + 5 : 0;
  if (half <= 0) return put(0, 1);
  // Liang-Barsky against the box's square: the part inside is left out.
  float l = boxCue.x() - half, r = boxCue.x() + half, t = boxCue.y() - half, b = boxCue.y() + half;
  float dx = x1 - x0, dy = y1 - y0, in0 = 0, in1 = 1;
  const float p[4] = {-dx, dx, -dy, dy}, q[4] = {x0 - l, r - x0, y0 - t, b - y0};
  for (int i = 0; i < 4; i++) {
    if (p[i] == 0) {
      if (q[i] < 0) return put(0, 1);
      continue;
    }
    float u = q[i] / p[i];
    if (p[i] < 0)
      in0 = fmaxf(in0, u);
    else
      in1 = fminf(in1, u);
  }
  if (in0 >= in1) return put(0, 1);
  put(0, in0);
  put(in1, 1);
}
// Up the screen, a unit step: the way the curtain rises and its glow spills.
inline void screenUp(const TunnelView& v, float& ux, float& uy) {
  float ax, ay, bx, by;
  v.screen(Cam{1000, 0, 0}, ax, ay);
  v.screen(Cam{1000, 0, 10}, bx, by);
  float len = hypotf(bx - ax, by - ay);
  ux = len > 0 ? (bx - ax) / len : 0;
  uy = len > 0 ? (by - ay) / len : -1;
}
// Where the ground is under the curtain, as an altitude on the aircraft's altimeter. Over the terrain
// store, the ground it gives each point, moved by what the altimeter reads above the altitude the terrain
// is drawn from, and dropped with the earth's curve as the terrain's mesh is. Without it, the grid's.
struct CurtainGround {
  bool terrain;
  float offsetFt;  // Altimeter less the terrain's eye altitude.
  float flatFt;    // The flat ground's altitude: under the terrain's last known ground, or the grid's.
};
inline float curvatureFt(const Cam& c) {
  return (c.f * c.f + c.r * c.r) / (2 * terrain::sightRadius) / .3048f;
}

// Two walls standing on the ground either side of the path, with no height of their own: a glow where
// each meets the ground, and at each frame a post that rises from it, fading, gone well above the aircraft.
void projectCurtain(const TunnelPath& P, int from, float alpha, const TunnelView& v, const CurtainGround& G) {
  if (P.count < 2 || alpha <= .01f) return;
  float here = tunnelHere(P, from, v);
  // The ground under each point in reach: the store's where it has been read, else the nearest that has.
  static float foot[tunnelMaxPoints];
  int lo = from, hi = from;
  while (lo > 0 && P.p[lo - 1].s >= here - .3f * nmM) lo--;
  while (hi < P.count - 1 && P.p[hi].s < here + tunnelAheadM + 100) hi++;
  float known = NAN;
  for (int i = lo; i <= hi; i++) {
    foot[i] = G.terrain ? P.p[i].groundFt : NAN;
    if (isfinite(foot[i]))
      known = foot[i];
    else if (isfinite(known))
      foot[i] = known;
  }
  known = NAN;
  for (int i = hi; i >= lo; i--) {
    if (isfinite(foot[i]))
      known = foot[i];
    else
      foot[i] = known;
  }
  auto ground = [&](float g) { return isfinite(g) ? g + G.offsetFt : G.flatFt; };
  float ux, uy;
  screenUp(v, ux, uy);
  // The feet, and rails along each wall at a few heights, fading as they rise: sections every 180 m or so,
  // as the tunnel's. The wall fades out above the aircraft: 500 ft, or 40% of its height over the ground
  // there, whichever is more, and 1,200 ft over the ground at least.
  // One fade for the whole wall, by the share of its height: full at the foot, nothing at the top, so it has
  // no top edge. The rails close up as they rise, so the wall opens upward into the fade.
  auto fadeAt = [](float t) {
    float x = clamp01(1 - t);
    return x * sqrtf(x);
  };
  constexpr int rails = 4;
  static const float railAt[rails] = {0, .26f, .47f, .64f};
  auto riseOf = [&](float g) { return fmaxf(1200, v.altFt - g + fmaxf(500, (v.altFt - g) * .4f)); };
  // Even along the wall, fading only toward the end of its reach. Feet, rails and posts turn green all along
  // while the aircraft is inside (tunnelColour).
  auto wallFar = [](float d) {
    float x = clamp01(1 - d / tunnelAheadM);
    return sqrtf(x * sqrtf(x));
  };
  auto wallColour = [](float d) { return tunnelColour(d); };
  struct Feet {
    Cam c[2][rails];
    float d;
    bool used;
  } prev{}, cur{};
  float lastUsed = -1e9f;
  for (int i = lo; i <= hi; i++) {
    const TunnelPoint& p = P.p[i];
    if (p.s > here + tunnelAheadM && i > lo && P.p[i - 1].s > here + tunnelAheadM) break;
    bool last = i == hi || P.p[i + 1].s > here + tunnelAheadM;
    // Far away, where the wall is seen along its length, half as many pieces show it as well.
    if (prev.used && !newSection(p.s, lastUsed, p.s - here < 1.2f * nmM ? 210 : 420) && !last) continue;
    float t = p.track * 0.0174532925f, re = cosf(t) * tunnelHalfM, rn = -sinf(t) * tunnelHalfM,
          g = ground(foot[i]);
    float rise = riseOf(g);
    for (int k = 0; k < 2; k++) {
      float side = k ? 1 : -1;
      Cam c = v.of(p.e + side * re, p.n + side * rn, g);
      if (G.terrain && isfinite(foot[i])) c.u -= curvatureFt(c) * .3048f;
      for (int r = 0; r < rails; r++) {
        cur.c[k][r] = c;
        cur.c[k][r].u += rise * railAt[r] * .3048f;
      }
    }
    cur.d = p.s - here;
    cur.used = true;
    lastUsed = p.s;
    if (prev.used) {
      float f = wallFar(cur.d);
      uint16_t colour = wallColour(cur.d);
      for (int k = 0; k < 2 && f > 0; k++)
        for (int r = 0; r < rails; r++) {
          Cam a = prev.c[k][r], b = cur.c[k][r];
          // Close by, a rail high on the wall would cut across the view: the higher, the farther off it
          // starts.
          float near = clamp01((fminf(a.f, b.f) / .3048f - 150 - 1.5f * rise * railAt[r]) / 700);
          if (near <= 0 || (a.f < tunnelNearM && b.f < tunnelNearM)) continue;
          if (a.f < tunnelNearM) a = cut(a, b);
          if (b.f < tunnelNearM) b = cut(b, a);
          float x0, y0, x1, y1;
          v.screen(a, x0, y0);
          v.screen(b, x1, y1);
          float s = (r ? .75f * (1 - railAt[r]) : 1) * f * near * alpha;
          tunnelPiece(x0, y0, x1, y1, colour, s, s);
          if (r) continue;
          // The foot, the strongest line: a glow a pixel below it, and its light spilling up the wall above.
          tunnelPiece(x0 - ux, y0 - uy, x1 - ux, y1 - uy, colour, .35f * s, .35f * s);
          tunnelPiece(x0 + ux, y0 + uy, x1 + ux, y1 + uy, colour, .6f * s, .6f * s);
          tunnelPiece(x0 + 2 * ux, y0 + 2 * uy, x1 + 2 * ux, y1 + 2 * uy, colour, .3f * s, .3f * s);
        }
    }
    prev = cur;
  }
  // The posts, at the frames' places along the path, an even rhythm: each as bright at its foot as the next,
  // with the wall's own fade up it, drawn as four pieces.
  for (float at = ceilf((here - 90) / tunnelFrameGapM) * tunnelFrameGapM; at <= here + tunnelAheadM;
       at += tunnelFrameGapM) {
    int j = from + 1;
    while (j > 1 && P.p[j - 1].s > at) j--;  // A frame a little behind the nearest point: on its own piece.
    while (j < P.count && P.p[j].s < at) j++;
    if (j >= P.count) break;
    const TunnelPoint &A = P.p[j - 1], &B = P.p[j];
    float u = clamp01((at - A.s) / fmaxf(1, B.s - A.s));
    float e = A.e + (B.e - A.e) * u, n = A.n + (B.n - A.n) * u,
          track = A.track + tunnelWrap(B.track - A.track) * u;
    float gA = j - 1 >= lo && j - 1 <= hi ? foot[j - 1] : NAN, gB = j >= lo && j <= hi ? foot[j] : NAN;
    float g = isfinite(gA) && isfinite(gB) ? gA + (gB - gA) * u : isfinite(gA) ? gA : gB;
    bool onStore = G.terrain && isfinite(g);
    g = ground(g);
    float rise = riseOf(g);
    float t = track * 0.0174532925f, re = cosf(t) * tunnelHalfM, rn = -sinf(t) * tunnelHalfM;
    float d = at - here, a = alpha * wallFar(d);
    if (a <= .01f) continue;
    uint16_t colour = wallColour(d);
    for (int k = 0; k < 2; k++) {
      float side = k ? 1 : -1;
      Cam F = v.of(e + side * re, n + side * rn, g);
      if (F.f < tunnelNearM * 4) continue;
      // Each goes as it comes by, out toward the edge of the view, not while it still stands near the middle.
      float drop = onStore ? curvatureFt(F) : 0, s = .85f * a * clamp01((F.f - 110) / 200);
      if (s <= .01f) continue;
      constexpr int pieces = 4;
      static const float at[pieces + 1] = {0, .2f, .42f, .66f, 1};
      float px[pieces + 1], py[pieces + 1];
      for (int m = 0; m <= pieces; m++) {
        Cam c = F;
        c.u = (g - drop + rise * at[m] - v.altFt) * .3048f;
        v.screen(c, px[m], py[m]);
      }
      // A beam: the line, and within the mile a softer one a pixel to the side of it.
      float sx = -uy, sy = ux;
      bool beam = d < nmM;
      for (int m = 0; m < pieces; m++) {
        float a0 = fadeAt(at[m]) * s, a1 = fadeAt(at[m + 1]) * s;
        tunnelPiece(px[m], py[m], px[m + 1], py[m + 1], colour, a0, a1);
        if (beam)
          tunnelPiece(px[m] + sx, py[m] + sy, px[m + 1] + sx, py[m + 1] + sy, colour, .35f * a0, .35f * a1);
      }
    }
  }
}

// The level: the climb or descent to the altitude, in magenta, along the track, and over all its reach the
// altitude itself in ice, a lane 220 ft either side with a rung across it at each frame, where the climb
// meets it. Level on it, the lane is a line through the box.
void projectLevel(const TunnelPath& P, int from, float alpha, const TunnelView& v, float levelFt) {
  if (P.count < 2 || alpha <= .01f) return;
  float here = tunnelHere(P, from, v);
  bool lane = isfinite(levelFt);
  auto isLevel = [&](const TunnelPoint& p) { return lane && fabsf(p.altFt - levelFt) < 1; };
  // Ice, the altitude asked for; green all along once the aircraft is in the lane, not on the way to it.
  float halfFt = tunnelHalfM / .3048f,
        held = lane ? tunnel.lit * clamp01((1.15f * halfFt - fabsf(v.altFt - levelFt)) / (.15f * halfFt)) : 0;
  auto iceAt = [&](float d) {
    (void)d;
    return mix(ice, good, unsigned(lroundf(held * opaque)));
  };
  float ux, uy;
  screenUp(v, ux, uy);
  // Sections every 180 m or so, as the tunnel's: the climb's two edges, and the lane's at the altitude.
  struct Edges {
    Cam path[2], at[2];
    float d;
    bool used, level;
  } prev{}, cur{};
  float lastUsed = -1e9f;
  for (int i = 0; i < P.count; i++) {
    const TunnelPoint& p = P.p[i];
    if (p.s < here - .3f * nmM || p.s > here + tunnelAheadM) {
      prev.used = false;
      continue;
    }
    bool last = i + 1 >= P.count || P.p[i + 1].s > here + tunnelAheadM;
    bool level = isLevel(p);
    // Every 180 m, and where the climb meets the level.
    if (prev.used && !newSection(p.s, lastUsed, 210) && !last && level == prev.level) continue;
    float t = p.track * 0.0174532925f, re = cosf(t) * tunnelHalfM, rn = -sinf(t) * tunnelHalfM;
    cur.path[0] = v.of(p.e - re, p.n - rn, p.altFt);
    cur.path[1] = v.of(p.e + re, p.n + rn, p.altFt);
    cur.at[0] = v.of(p.e - re, p.n - rn, lane ? levelFt : p.altFt);
    cur.at[1] = v.of(p.e + re, p.n + rn, lane ? levelFt : p.altFt);
    cur.d = p.s - here;
    cur.used = true;
    cur.level = level;
    lastUsed = p.s;
    if (prev.used) {
      float f = tunnelFar(cur.d);
      for (int k = 0; k < 4 && f > 0; k++) {
        bool climb = k < 2;
        if (climb && (prev.level && level)) continue;  // Reached: the climb is the lane.
        if (!climb && !lane) continue;
        Cam a = climb ? prev.path[k] : prev.at[k - 2], b = climb ? cur.path[k] : cur.at[k - 2];
        float near = clamp01((fminf(a.f, b.f) / .3048f - 250) / 900);
        if (near <= 0 || (a.f < tunnelNearM && b.f < tunnelNearM)) continue;
        if (a.f < tunnelNearM) a = cut(a, b);
        if (b.f < tunnelNearM) b = cut(b, a);
        float x0, y0, x1, y1;
        v.screen(a, x0, y0);
        v.screen(b, x1, y1);
        float s = f * near * alpha;
        if (climb) {
          tunnelPiece(x0, y0, x1, y1, tunnelColour(cur.d), .7f * s, .7f * s);
        } else {
          // The lane's edge, and a glow a pixel either side of it.
          uint16_t colour = iceAt(cur.d);
          tunnelPiece(x0, y0, x1, y1, colour, .95f * s, .95f * s);
          tunnelPiece(x0 + ux, y0 + uy, x1 + ux, y1 + uy, colour, .3f * s, .3f * s);
          tunnelPiece(x0 - ux, y0 - uy, x1 - ux, y1 - uy, colour, .3f * s, .3f * s);
        }
      }
    }
    prev = cur;
  }
  // The rungs across the lane, at the frames' places: a line across, brighter at its two ends.
  if (!lane) return;
  TunnelPicture& pic = *tunnelPicture;
  for (float at = ceilf((here - 90) / tunnelFrameGapM) * tunnelFrameGapM; at <= here + tunnelAheadM;
       at += tunnelFrameGapM) {
    int j = from + 1;
    while (j > 1 && P.p[j - 1].s > at) j--;  // A frame a little behind the nearest point: on its own piece.
    while (j < P.count && P.p[j].s < at) j++;
    if (j >= P.count) break;
    const TunnelPoint &A = P.p[j - 1], &B = P.p[j];
    float u = clamp01((at - A.s) / fmaxf(1, B.s - A.s));
    float e = A.e + (B.e - A.e) * u, n = A.n + (B.n - A.n) * u,
          track = A.track + tunnelWrap(B.track - A.track) * u;
    float t = track * 0.0174532925f, re = cosf(t) * tunnelHalfM, rn = -sinf(t) * tunnelHalfM;
    Cam L = v.of(e - re, n - rn, levelFt), R = v.of(e + re, n + rn, levelFt);
    if (L.f < tunnelNearM || R.f < tunnelNearM) continue;
    float d = at - here, s = alpha * tunnelFar(d) * clamp01((fminf(L.f, R.f) - 35) / 70);
    if (s <= .01f || pic.segs + 6 > tunnelMaxSegments) continue;
    float lx, ly, rx, ry;
    v.screen(L, lx, ly);
    v.screen(R, rx, ry);
    uint16_t colour = iceAt(d);
    float arm = .22f;
    tunnelPiece(lx, ly, rx, ry, colour, .55f * s, .55f * s);
    tunnelPiece(lx + ux, ly + uy, rx + ux, ry + uy, colour, .2f * s, .2f * s);
    tunnelPiece(lx, ly, lx + (rx - lx) * arm, ly + (ry - ly) * arm, colour, s, s);
    tunnelPiece(rx, ry, rx + (lx - rx) * arm, ry + (ly - ry) * arm, colour, s, s);
  }
}
void projectShape(uint8_t shape, const TunnelPath& P, int from, float alpha, const TunnelView& v,
                  float levelFt, const CurtainGround& G) {
  if (shape == ShapeCurtain)
    projectCurtain(P, from, alpha, v, G);
  else if (shape == ShapeLevel)
    projectLevel(P, from, alpha, v, levelFt);
  else
    projectLayer(P, from, alpha, v);
}
// Once a frame: the box's place, and the tunnel on the screen.
void prepareTunnel(const Shown& s, const Attitude& att) {
  TunnelPicture& pic = *tunnelPicture;
  pic.segs = pic.frameCount = 0;
  // The box hangs off the path marker, or off the aircraft symbol when there is none.
  boxCue.anchorX = CX;
  boxCue.anchorY = CY;
  if (s.gs && s.vs && s.gsKt >= 20) {
    float angle = atanf(s.vsFpm / (s.gsKt * 101.269f)) * 57.2957795f, drift = navNow.drift;
    float side = isfinite(drift) ? focal * tanf(fmaxf(-25, fminf(25, drift)) * 0.0174532925f) : 0;
    att.screen(side, -angle * PPD, boxCue.anchorX, boxCue.anchorY);
  }
  // The director's presence, or the course's own while only a course is drawn.
  float vis = tunnel.show * fmaxf(guidance.presence, tunnel.courseShown);
  if (!tunnel.on || vis <= 0 || !tunnelNow->count) return;
  float nose = trueHeadingOf(s);
  if (!isfinite(nose)) return;
  TunnelView v{sinf(nose * 0.0174532925f), cosf(nose * 0.0174532925f), tunnel.camE, tunnel.camN, s.altFt, &att};
  // The curtain's ground: the terrain's while it is drawn, else the grid's, at the height it is drawn from.
  CurtainGround G{false, 0, s.altFt - gridHeightM / .3048f};
  float eyeFt = terrainAltitudeFt(s);
  if (terrain::active && isfinite(eyeFt)) {
    G.terrain = true;
    G.offsetFt = s.altFt - eyeFt;
    float under = terrainGroundFt(frameNow);
    if (isfinite(under)) G.flatFt = under + G.offsetFt;
  }
  float grow = smoothStep(fminf(1, (frameNow - tunnel.bornAt) / 800.f));
  if (tunnelOld->count && tunnel.oldFade > 0) {
    // The old path's nearest point to the aircraft, to measure its reach from.
    int from = 0;
    float best = 1e18f;
    for (int i = 0; i < tunnelOld->count; i++) {
      float de = tunnelOld->p[i].e - tunnel.camE, dn = tunnelOld->p[i].n - tunnel.camN, d = de * de + dn * dn;
      if (d < best) best = d, from = i;
    }
    projectShape(tunnel.oldShape, *tunnelOld, from, vis * tunnel.oldFade, v, tunnel.oldLevelFt, G);
  }
  projectShape(tunnel.shape, *tunnelNow, tunnel.idx, vis * grow, v, tunnel.levelFt, G);
}
void drawTunnel() {
  const TunnelPicture& pic = *tunnelPicture;
  for (int i = 0; i < pic.segs; i++) {
    const TunnelSegment& g = pic.seg[i];
    bool steep = fabsf(g.y1 - g.y0) > fabsf(g.x1 - g.x0);
    float u0 = steep ? g.y0 : g.x0, du = (steep ? g.y1 : g.x1) - u0;
    if (g.alpha == g.alpha1 || fabsf(du) < 4) {
      line(g.x0, g.y0, g.x1, g.y1, g.colour, (g.alpha + g.alpha1 + 1) / 2);
      continue;
    }
    // Fading along it: the alpha a straight step along its longer axis, in 1/65536ths, from a pixel of it
    // on the screen, so the sums stay small however far off the screen its ends are.
    float middle = steep ? H / 2 : W / 2, ref = fminf(fmaxf(middle, fminf(u0, u0 + du)), fmaxf(u0, u0 + du));
    int32_t per = int32_t((int(g.alpha1) - int(g.alpha)) * 65536.f / du);
    int32_t base = int32_t((g.alpha + (int(g.alpha1) - int(g.alpha)) * (ref - u0) / du) * 65536.f);
    int origin = int(ref);
    lineWith(g.x0, g.y0, g.x1, g.y1, g.colour, [steep, per, base, origin](int x, int y) -> unsigned {
      int32_t a = (base + per * ((steep ? y : x) - origin)) >> 16;
      return a < 0 ? 0 : a > int32_t(opaque) ? opaque : unsigned(a);
    });
  }
  for (int i = 0; i < pic.frameCount; i++) {
    const TunnelFrame& f = pic.frames[i];
    float t = fminf(fminf(f.q[1], f.q[3]), fminf(f.q[5], f.q[7])), b = fmaxf(fmaxf(f.q[1], f.q[3]), fmaxf(f.q[5], f.q[7]));
    if (b < clipT - 3 || t > clipB + 3) continue;
    // A whole thin frame, as a pathway box is drawn: corners are the director's box's shape and nothing else's.
    unsigned a = f.alpha * 24 / 32;
    for (int k = 0; k < 4 && a; k++) {
      int n = (k + 1) % 4;
      line(f.q[2 * k], f.q[2 * k + 1], f.q[2 * n], f.q[2 * n + 1], f.colour, a);
    }
  }
}

// The box: four corners. Out, magenta, drawing in as the marker nears; in, it snaps a little
// smaller with an overshoot, turns green and blooms once; held, it stays green and still.
// Escaping the ground ahead it is in the colour of the alert that drives the escape, in and out alike: amber
// under TERRAIN or OBSTACLE, red under PULL UP, with a white-hot core so it reads over ground that is itself
// red. In every escape, the climb as well as the half turn, a ring bursts from it as the escape begins (or
// becomes the turn), and again every second or so for as long as the marker is out of it: a beacon, the place
// to fly to. Between the marker and the box, chevrons light in turn toward it, the way to fly; each needs
// room, so they are swallowed one by one as the marker closes. Ring and chevrons are the box's colour. In the
// box everything is still: the only motion on the display is there while the escape is not being flown.
inline float overshoot(float t) {
  t = clamp01(t) - 1;
  return 1 + 2.70158f * t * t * t + 1.70158f * t * t;
}
void drawBox() {
  if (!director.valid || guidance.presence <= 0) return;
  const BoxCue& b = boxCue;
  const BoxLock& L = b.lock;
  float x = b.x(), y = b.y(), e = b.nearness(), h = b.half();
  // In an escape its chevrons reach back to the marker.
  bool escaping = b.escape > 0;
  if (!rowsVisible(int(fminf(y - h - 30, escaping ? b.anchorY - 14 : y)), int(fmaxf(y + h + 30, escaping ? b.anchorY + 14 : y)))) return;
  float presence = guidance.presence * (1 - b.upset);
  if (presence <= 0) return;
  // Magenta flies what was selected; an escape from the ground ahead is its alert's colour, in and out alike:
  // amber for the caution, red for the warning.
  unsigned away = unsigned(lroundf(b.escape * opaque)), hot = unsigned(lroundf(b.urgent * opaque));
  uint16_t outInk = mix(mix(navInk, amber, away), warningRed, hot), inInk = mix(mix(good, amber, away), warningRed, hot);
  uint16_t core = mix(warningRed, white, 24);
  uint16_t escInk = mix(amber, warningRed, hot), escLit = mix(escInk, white, 24);  // The escape's ring and chevrons.
  if (!L.on && e > 0) rounded(int(x - h), int(y - h), int(2 * h), int(2 * h), 4, outInk, alpha32(.07f * e * e * presence));
  float since = L.at ? (frameNow - L.at) * .001f : 9, lit = L.lit;
  float snap = L.on ? overshoot(since / .22f) : lit;
  float scale = 1 - .16f * snap, w = h * scale, arm = w * (.42f + .2f * e);
  float bloom = L.on ? expf(-since / .45f) : 0;
  uint16_t colour = mix(outInk, inInk, unsigned(lroundf(lit * opaque)));
  if (bloom > .02f)
    colour = mix(colour, mix(mix(rgb(0xE6FFF2), amber, away), core, hot), unsigned(lroundf(bloom * .6f * opaque)));
  float a = presence * (.7f + .3f * e + .3f * b.urgent), lw = (1.9f + .5f * e) / 2;
  if (lit > 0) rounded(int(x - w), int(y - w), int(2 * w), int(2 * w), 6, inInk, alpha32((.07f * lit + .2f * bloom) * presence));
  // Dark under it, the bloom, the box, and in the turn a bright core.
  for (int pass = 0; pass < 4; pass++) {
    if ((pass == 1 && bloom <= .02f) || (pass == 3 && !hot)) continue;
    for (int sx = -1; sx <= 1; sx += 2)
      for (int sy = -1; sy <= 1; sy += 2) {
        float cx = x + sx * w, cy = y + sy * w;
        float hw = pass == 0 ? lw + 1.3f + b.urgent : pass == 1 ? lw + 3 * bloom : pass == 2 ? lw + .8f * b.urgent : .6f;
        uint16_t c = pass == 0 ? night : pass == 1 ? inInk : pass == 2 ? colour : core;
        unsigned al = pass == 0   ? alpha32((.55f + .35f * b.urgent) * a)
                      : pass == 1 ? alpha32(.3f * bloom * a)
                      : pass == 2 ? alpha32(a)
                                  : alpha32(b.urgent * a);
        stroke(cx - sx * arm, cy, cx, cy, hw, c, al);
        stroke(cx, cy, cx, cy - sy * arm, hw, c, al);
      }
  }
  if (escaping) {
    // Timed from when the escape began, or became the half turn: the box has moved to a new place.
    uint32_t age = director.escapeAt ? frameNow - director.escapeAt : 0;
    // The ring: once as the escape begins, whatever else; then again and again until the marker is in the box.
    // Every second beat of the chevrons, so the two keep time.
    constexpr uint32_t ringMs = BoxCue::escapeRingMs, everyMs = BoxCue::escapeRingEveryMs;
    uint32_t phase = age % everyMs;
    float calling = age < everyMs ? 1 : 1 - L.lit;
    if (phase < ringMs && calling > .02f) {
      float t = phase / float(ringMs), grow = 1 - powf(1 - t, 3);
      int r = int(h + boxHalf * 1.3f * grow);
      rounded(int(x) - r, int(y) - r, 2 * r, 2 * r, r < 12 ? r : 12, escInk, alpha32((1 - t) * calling * b.escape * presence), 3);
    }
    // The marker out of the box: from it toward the box, chevrons that light in turn (BoxCue::arrow).
    float dist = hypotf(b.dx, b.dy);
    if (dist > 1) {
      float ux = b.dx / dist, uy = b.dy / dist;
      unsigned beat = (age / 130) % 5;  // None, one, two, three, three: the warning chevrons' beat.
      for (int i = 0; i < 3; i++) {
        float shown = b.arrow(i) * presence;
        if (shown <= 0) break;
        float at = BoxCue::arrowFirst + i * BoxCue::arrowGap, cx = b.anchorX + ux * at, cy = b.anchorY + uy * at;
        chevron(cx - ux, cy - uy, ux, uy, 8, 11, 7, night, alpha32(.8f * shown));
        chevron(cx, cy, ux, uy, 7, 9, 4.5f, unsigned(i) < beat ? escLit : escInk, alpha32(shown));
      }
    }
  }
  // A target set and reached: one ring that grows and fades from the box.
  if (b.ringAt && frameNow - b.ringAt < BoxCue::greenRingMs) {
    float age = (frameNow - b.ringAt) / float(BoxCue::greenRingMs), grow = 1 - powf(1 - age, 3), g = 1 + grow * 1.1f;
    int r = int(boxHalf * g);
    rounded(int(x) - r, int(y) - r, 2 * r, 2 * r, r < 10 ? r : 10, good, alpha32((1 - age) * .8f * presence), 2);
  }
}
// The seconds held: one figure over the nose, the one place near it that is clear of the box, the marker,
// the horizon, the wings and the banner in a normal flight. The box hangs off the path marker, which is below
// the nose by the angle of attack, so a held box is under it; the horizon is above it only nose-down past
// about 3 degrees; the banner comes up there only above a marker that has sunk low. Wherever one of them
// would touch it, it fades out (HeldCount) rather than move: it is always found in the same place, or not at
// all. Green while held, grey once let go; a dark halo parts it from the ladder and the tunnel behind it.
struct HeldCount {
  float room = 1;  // 0..1: clear of everything it could touch.
  uint32_t at = 0;
} heldCount;
// Once a frame, after the box and its marker are placed (prepareTunnel), and the banner with the last frame's.
void stepHeldCount(const Shown& s, const Attitude& att) {
  const BoxCue& b = boxCue;
  float dt = heldCount.at ? fminf(.2f, (frameNow - heldCount.at) * .001f) : 0;
  heldCount.at = frameNow ? frameNow : 1;
  constexpr float l = CX - heldCountHalfW, r = CX + heldCountHalfW, t = heldCountY - heldCountHalfH,
                  bt = heldCountY + heldCountHalfH;
  auto touches = [&](float x0, float y0, float x1, float y1) { return x0 < r && x1 > l && y0 < bt && y1 > t; };
  float h = b.half() + 4;
  bool clear = !touches(b.x() - h, b.y() - h, b.x() + h, b.y() + h);
  // The marker, when there is one: its ring, its wings and its fin.
  if (b.anchorX != CX || b.anchorY != CY) clear = clear && !touches(b.anchorX - 20, b.anchorY - 17, b.anchorX + 20, b.anchorY + 9);
  // The horizon: all four corners on one side of it, with two pixels to spare.
  float c[4] = {att.below(l, t), att.below(r, t), att.below(l, bt), att.below(r, bt)};
  bool sky = true, ground = true;
  for (float v : c) sky = sky && v < -2, ground = ground && v > 2;
  clear = clear && (sky || ground);
  // The banner and its line, or the glide's notice, where they were drawn last.
  if ((alerts.text || glide::panel->notice[0]) && isfinite(alertY))
    clear = clear && !touches(l, alertY - 2, r, alertY + alertBlock + 2);
  heldCount.room = clamp01(heldCount.room + (clear ? dt : -dt) / .15f);
}
inline float heldCountAlpha() {
  const BoxCue& b = boxCue;
  return director.on && director.valid ? b.shown * guidance.presence * (1 - b.upset) * heldCount.room : 0;
}
bool heldCountShown() { return heldCountAlpha() > .01f; }
void drawHeldCount() {
  const BoxCue& b = boxCue;
  float a = heldCountAlpha();
  if (a <= .01f || !rowsVisible(heldCountY - heldCountHalfH, heldCountY + heldCountHalfH)) return;
  bool live = b.held > 0;
  int secs = int(live ? b.held : b.last);
  const char* figure = secs < 60 ? fmt("%ds", secs) : fmt("%d:%02d", secs / 60, secs % 60);
  for (int dx = -1; dx <= 1; dx++)
    for (int dy = -1; dy <= 1; dy++)
      if (dx || dy) textMid(k14, CX + dx, heldCountY + dy, figure, night, Centre, 0, alpha32(a * .7f));
  textMid(k14, CX, heldCountY, figure, live ? good : dim, Centre, 0, alpha32(a * (live ? .95f : .7f)));
}
