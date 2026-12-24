#pragma once
// The flight display: synthetic horizon, speed and altitude tapes, heading strip, the
// lower shelf and the navigation bar.

// The outside view runs to the foot of the screen: the bar floats over it, glass as the tapes are.
constexpr int CX = 400, CY = 176, horizonBottom = H;
constexpr float PPD = 5, HPD = 7.2f, focal = 286.5f;  // Pixels per degree: pitch, heading. Focal length.
constexpr uint16_t warningRed = rgb(0xE5484D);  // A warning's red.

// What the display shows this frame, from the cabin sensors or from the simulator.
struct Shown {
  bool sim;
  bool att;
  bool attAligning;  // An attitude there, but still being found in a turn after a power-on: not shown.
  float bank, pitch, yaw;
  bool hdg;
  bool headingMagnetic;  // A calibrated compass heading, good enough to place true bearings against.
  float heading;
  int legend;
  const char* hdgTag;  // "EST" or "REL" when the heading is not magnetic.
  bool ias, tas, alt, vs, gs, trk, turn, load, slip;
  float iasKt, tasKt, altFt, vsFpm, gsKt, track, turnRate, g, slipDeg;  // `track` is true.
  float iasShownKt;  // The airspeed as the tape and every figure of it read (ShownSpeed); iasKt is the pod's, as it comes.
  // The floating pills beside the readings: the vertical speed once it is 50 fpm or more either way,
  // where the airspeed will be in six seconds once that is 5 kt or more away (SpeedTrend), and the load
  // factor once it is 1.3 G or more, or 0.5 G or less.
  bool vsPill, iasPill, loadPill;
  float iasTrendKt;
  LaserHeight agl;
  const char* aglWord;
  // The AGL box (HeightKeeper, LaserAgl.h): the laser, or GPS over the terrain's ground.
  HeightSource heightSource;
  double heightFt;
  bool laserExpected;
  bool position;  // A GPS fix now.
  double latitude, longitude;
  // Somewhere to measure from (Position.h): the fix, the last position on the ground, or dead
  // reckoning in the air. Stale is anything but a fix now. A place with no source (dead
  // reckoning ran out) gives distances and bearings, never steering.
  bool place, placeStale;
  PositionSource placeSource;
  float placeUncertaintyNm;
  double placeLatitude, placeLongitude;
  // The direction the aircraft is going over the ground, true, to steer by: the GPS track,
  // the dead-reckoned one, or, stopped or slow, the way the nose points.
  bool course, courseFromNose;
  float courseTrue;
  float courseKt;  // Groundspeed to go with it. NAN when not known.
  bool gpsAlt;
  float gpsAltFt;
  float gpsAglFt;  // GPS altitude over the terrain store's ground under the fix. NAN without both.
  bool clock;
  int hour, minute, second;
};
struct NavNow {
  bool active;  // A leg is selected.
  bool valid;     // ...and there is a position to steer from (Position.h).
  bool stale;     // ...that is not a GPS fix now.
  bool reckoned;  // ...because it is dead reckoning.
  float nm, bearing;  // True bearing.
  float turn;         // Bearing minus track, right positive. NAN without a GPS track.
  float eteMin;       // NAN below 20 kt groundspeed, and once the waypoint is passed.
  bool passed;        // Past the waypoint: the last of the plan, or a direct-to, flown on beyond.
  float desiredTrack, crossTrackNm, alongNm;  // True course of the leg, miles right of it, miles to run.
  float drift;        // Track minus heading. NAN unless both can be trusted.
  float view;         // Where the waypoint is from the nose, degrees right. NAN when unknown.
};
Shown shown{};
NavNow navNow{};

// The director's turn on the turn cue's scale: the rate of turn its bank asks for at this speed.
// The heading strip draws it as a magenta notch, and the phone is told the same three things
// (PhoneLink.h), so they are worked out here and nowhere else.
struct DirectorTurn {
  float wanted = NAN;  // Degrees a second, positive to the right. Not a number when it asks for none.
  float show = 0;      // 0..1: the notch's strength. It is drawn only above 0.
  bool met = false;    // The turn cue's bar is on the notch: the notch is filled.
};
float boxUpset();  // FdTunnel.h: 0..1, gone while a warning asks for a recovery.
// Gone with the box while a warning asks for a recovery (ALR-115): the warning's chevrons are the one thing to follow.
inline DirectorTurn directorTurn(const Shown& s, const TurnCue& t) {
  DirectorTurn d;
  if (!director.valid) return d;
  float knots = s.tas ? s.tasKt : s.gs ? s.gsKt : NAN;
  d.wanted = isfinite(knots) && knots > 40 ? 1091 * tanf(director.bankTarget * 0.0174532925f) / knots : NAN;
  d.show = isfinite(d.wanted) ? fmaxf(0, fminf(1, (fabsf(d.wanted) - .35f) / .5f)) * guidance.presence * (1 - boxUpset()) : 0;
  d.met = d.show > 0 && fabsf(t.rate - d.wanted) < .45f && t.presence > .5f;
  return d;
}

// When a reading last came alive. The display marks the moment, then leaves it alone.
struct Arrival {
  bool was = false;
  uint32_t at = 0;
  void note(bool is, uint32_t now) {
    if (is && !was) at = now ? now : 1;
    was = is;
  }
  // 0..1 over `ms` after arriving. 1 when that is over, or it never arrived.
  float progress(uint32_t now, uint32_t ms) const { return at && now - at < ms ? float(now - at) / ms : 1; }
  void settle() { at = 0; }
};
Arrival attitudeArrival, speedArrival, altitudeArrival, heightArrival;

// ---- Power-on -------------------------------------------------------------------------------
// The display lights in under a second: a line where the horizon will be, the tapes unfolding
// from it, the scales fanning out from the centre, then the bar. The outside view opens from
// that same line as soon as the attitude is real and the tapes that frame it are up. No
// reading is drawn before its source is valid, and none is held back past this first second.
struct PowerOn {
  static constexpr uint32_t lineAt = 120, tapesAt = 380, scalesAt = 520, barAt = 560, worldAt = 760, over = 960;
  bool running = false;
  float line = 1, tapes = 1, scales = 1, bar = 1;  // How far each stage has come, 0..1.
};
PowerOn powerOn;
// 0..1 across `ms` from `from`, quick at first and settling at the end.
inline float stage(uint32_t t, uint32_t from, uint32_t ms) {
  if (t <= from) return 0;
  if (t >= from + ms) return 1;
  float left = 1 - float(t - from) / ms;
  return 1 - left * left * left;
}
inline void stepPowerOn(uint32_t now) {
  uint32_t t = now - bootStartedAt;
  powerOn = PowerOn{};
  if (!(booting && bootStartedAt && t < PowerOn::over)) return;
  powerOn.running = true;
  powerOn.line = stage(t, PowerOn::lineAt, 300);
  powerOn.tapes = stage(t, PowerOn::tapesAt, 380);
  powerOn.scales = stage(t, PowerOn::scalesAt, 340);
  powerOn.bar = stage(t, PowerOn::barAt, 360);
}
// The outside view may open: always, except in the moments before the tapes are up.
inline bool worldReady(uint32_t now) {
  return !(booting) || now - bootStartedAt >= PowerOn::worldAt;
}
// Strength of the outline that marks a reading coming alive: bright, then gone in under a second.
inline unsigned glow(const Arrival& a, uint32_t now) {
  float p = a.progress(now, 900);
  return p >= 1 ? 0 : unsigned((1 - p) * (1 - p) * 30);
}

// Slip is the sideways part of what the accelerometer feels, in aircraft axes (+Y left, +Z up).
// A ball falls toward the low wing: positive means the brick sits right of the pointer.
inline float slipAngle(const Rotation& mounting, const float* accel, bool& valid) {
  Rotation f = rotateVector(mounting.inverse(), accel[0], accel[1], accel[2]);
  valid = f.z > 3;
  return valid ? atan2f(f.y, f.z) * 57.2957795f : 0;
}

// Where the simulator started: Toronto Pearson, unless a jump or the USB bench command O moves
// it (panel.ino). Its altitude is its own (FlightModel.h), over the terrain under it.
double simLatitude = 43.6, simLongitude = -79.6;
inline double simLatitudeNow() { return simLatitude + flight.north / 111320.0; }
inline double simLongitudeNow() {
  return simLongitude + flight.east / (111320.0 * cos(simLatitude * 0.017453292519943295));
}
// How the simulator is flown: a finger dragged on the attitude display, or the panel itself
// tilted, as the cabin IMU measures it from the attitude it had when tilt was chosen. Always the
// panel's real sensor (`hand`), never the simulated one the instruments read.
bool tiltSteering = false;
float tiltBank = 0, tiltPitch = 0;  // The panel's attitude that flies wings level.
inline bool tiltReady() { return freshSample(hand.poseAt, 300); }
inline void levelTilt() {
  tiltBank = hand.bank;
  tiltPitch = hand.pitch;
}
// After a jump, the simulator holds still until the terrain under it is read (PanelActions.h),
// then keeps its height above it, or with simKeepsAltitude its altitude (the bench's O).
bool simSettling = false, simKeepsAltitude = false;
float simClearsBy = 0;  // After a start near an airport: the least height over the terrain found, metres.
uint32_t jumpedAt = 0;
inline float terrainGroundFt(uint32_t now);
// The airspeed's trend: where it will be in six seconds at the rate it is changing, from a rate taken
// every 0.2 s and smoothed over a second, so a gust does not make it, and an acceleration held does. Shown
// as a bar on the speed tape from 5 kt away, and kept to 3 kt, so it does not flicker at the edge.
struct SpeedTrend {
  float rate = 0, from = NAN;
  uint32_t at = 0;
  bool showing = false;
  void step(bool valid, float kt, uint32_t now) {
    if (!valid || !isfinite(kt) || !at || now - at > 1500) {
      rate = 0, from = kt, at = valid && isfinite(kt) ? now : 0, showing = false;
      return;
    }
    if (now - at < 200) return;
    float seconds = (now - at) * .001f, raw = (kt - from) / seconds;
    if (fabsf(raw) < 15) rate += (1 - expf(-seconds / 1.f)) * (raw - rate);
    from = kt, at = now;
    float six = fabsf(rate * 6);
    showing = showing ? six >= 3 : six >= 5;
  }
  float sixSeconds() const { return rate * 6; }
};
SpeedTrend speedTrend;
// The airspeed as it is shown: the pod's, eased over half a second. The pod's own smoothing is 140 ms on
// ten samples a second, and at a steady 60 kt on the road test the tape's figure changed
// five times a second, 2 kt either way: the air beside a car, not the sensor, whose step there is 0.3 kt.
// Half a second leaves 2.5 changes a second and 1.4 kt (the drive report's figures, tools/blackbox.py). Only what is read is eased, the tape, its
// figure and the same figure wherever else it is written or sent to the app: the alerts, the director, the
// wind, the trend and the blackbox take the pod's as it comes. It is taken as it is from nothing and to
// nothing (the tape's own floor at 20 and 15 kt) and after a second and a half without one.
struct ShownSpeed {
  static constexpr float seconds = .5f;
  float kt = NAN;
  uint32_t at = 0;
  float step(float live, uint32_t now) {
    bool asItIs = !isfinite(live) || !isfinite(kt) || live <= 0 || kt <= 0 || now - at > 1500;
    kt = asItIs ? live : kt + (1 - expf(-float(now - at) * .001f / seconds)) * (live - kt);
    at = now;
    return kt;
  }
};
ShownSpeed shownSpeed;
// The vertical speed's pill: from 50 fpm either way, kept to 40, so level flight shows none.
bool vsPillShowing = false;
// The load factor's pill: from 1.3 G up and 0.5 G down, kept to 1.25 and 0.55, so a gust on the edge does not
// flicker it. Straight and level shows none.
bool loadPillShowing = false;
void observe() {
  Shown s{};
  float gpsAglFt = NAN;
  s.sim = !live;
  s.hdgTag = "";
  s.aglWord = "INOP";
  // The same for the simulator as for the air: its sensors' reports went through the same
  // processing (AirFeed.h), and only what that made of them is shown.
  {
    // Restarted in a turn, the attitude first shown had the bank 12 degrees out: a wrong horizon is worse
    // than none, so until the filter has it (AttitudeFilter::aligning) the outside view says it is aligning.
    bool posed = freshSample(cabin.poseAt, 500);
    s.attAligning = posed && cabin.aligning;
    s.att = posed && !cabin.aligning;
    s.bank = cabin.bank;
    s.pitch = cabin.pitch;
    s.yaw = cabin.yaw;
    s.hdg = isfinite(cabinHeading.degrees);
    s.headingMagnetic = s.hdg && cabinHeading.source == NorthRef::Magnetic;
    s.heading = s.hdg ? cabinHeading.degrees : 0;
    s.legend = headingRibbon.legend;
    if (s.hdg && (cabinHeading.source != NorthRef::Magnetic || cabinHeading.gps)) s.hdgTag = cabinHeading.label();
    s.ias = isfinite(liveIas);
    s.iasKt = liveIas;
    s.iasShownKt = shownSpeed.step(liveIas, millis());
    s.tas = s.ias && isfinite(airTemp.ratio);
    s.tasKt = s.tas ? airTemp.tasKt(liveIas) : NAN;
    s.alt = isfinite(altitudeTape.value);
    s.altFt = altitudeTape.value + baroOffsetFt;
    s.vs = isfinite(verticalSpeed.fpm);
    s.vsFpm = verticalSpeed.fpm;
    vsPillShowing = s.vs && fabsf(s.vsFpm) >= (vsPillShowing ? 40 : 50);
    s.vsPill = vsPillShowing;
    speedTrend.step(s.ias && liveIas >= 20, liveIas, millis());
    s.iasPill = speedTrend.showing;
    s.iasTrendKt = speedTrend.sixSeconds();
    s.gs = gps.hasFix();
    s.gsKt = gps.knots;
    s.trk = gps.hasTrack();
    s.track = gps.track;
    s.turn = freshSample(cabin.turnAt, 200) && freshSample(cabin.poseAt, 200);
    s.turnRate = cabin.turnRate;
    s.load = freshSample(cabin.accelAt, 500);
    s.g = cabin.totalG;
    loadPillShowing = s.load && isfinite(s.g) &&
                      (loadPillShowing ? s.g >= 1.25f || s.g <= .55f : s.g >= 1.3f || s.g <= .5f);
    s.loadPill = loadPillShowing;
    if (s.load) s.slipDeg = slipAngle(mount.correction(), cabin.accel, s.slip);
    s.agl = laserHeight;
    s.aglWord = aglState;
    s.position = gps.hasFix();
    s.latitude = gps.latitude;
    s.longitude = gps.longitude;
    s.gpsAlt = gps.hasAltitude();
    s.gpsAltFt = gps.altitudeFt;
    // Only from a fix now: never the last position or dead reckoning.
    if (s.gpsAlt) gpsAglFt = s.gpsAltFt - terrainGroundFt(millis());
    s.clock = gps.hasTime();
    s.hour = gps.hour;
    s.minute = gps.minute;
    s.second = gps.second;
    // The heading against true north, for dead reckoning and for steering when stopped. Only
    // a heading that points at north will do: a relative one does not.
    bool northward = s.hdg && cabinHeading.source != NorthRef::Relative && north.magnetic;
    float headingTrue = northward ? fmodf(s.heading + north.variation + 360, 360) : NAN;
    PositionInputs p;
    p.fix = s.position;
    p.latitude = gps.latitude;
    p.longitude = gps.longitude;
    p.accuracyM = gps.horizontalAccuracyM;
    p.groundKt = s.position ? gps.knots : NAN;
    p.trackTrue = s.trk ? gps.track : NAN;
    p.tasKt = s.tas ? s.tasKt : NAN;
    p.climbFpm = s.position ? gps.climbFpm : NAN;
    p.headingTrue = headingTrue;
    p.remembered = lastFix.known;
    p.rememberedLatitude = lastFix.latitude;
    p.rememberedLongitude = lastFix.longitude;
    positionKeeper.update(p, millis());
    const PositionKeeper& k = positionKeeper;
    s.place = k.placed;
    s.placeSource = k.source;
    s.placeStale = k.source != PositionSource::Gps;
    s.placeUncertaintyNm = k.uncertaintyNm;
    s.placeLatitude = k.latitude;
    s.placeLongitude = k.longitude;
    if (s.trk) {
      s.course = true;
      s.courseTrue = gps.track;
      s.courseKt = gps.knots;
    } else if (k.source == PositionSource::DeadReckoning) {
      s.course = true;
      s.courseTrue = k.trackTrue;
      s.courseKt = k.groundKt;
    } else if (isfinite(headingTrue) && k.source != PositionSource::None && !k.flying) {
      s.course = s.courseFromNose = true;
      s.courseTrue = headingTrue;
      s.courseKt = s.position ? gps.knots : 0;
    }
    if (!s.course) s.courseTrue = s.courseKt = NAN;
  }
  s.gpsAglFt = gpsAglFt;
  heightKeeper.update(s.agl.feet, gpsAglFt, millis());
  s.heightSource = heightKeeper.source;
  s.heightFt = heightKeeper.feet;
  s.laserExpected = heightKeeper.laserExpected;
  shown = s;
  NavNow n{};
  n.nm = n.bearing = n.turn = n.eteMin = n.desiredTrack = n.crossTrackNm = n.alongNm = n.drift = n.view = NAN;
  // Drift needs a compass that can be believed. More than 40 degrees of it is not wind.
  if (s.course && !s.courseFromNose && s.headingMagnetic && north.magnetic) {
    float drift = remainderf(north.shown(s.courseTrue) - s.heading, 360);
    if (fabsf(drift) <= 40) n.drift = drift;
  }
  n.active = leg.active;
  if (leg.active && s.place) {
    // A leg selected before the first fix has no start yet. Measured from the remembered
    // position it still gives a distance and a bearing.
    ActiveLeg flown = leg;
    if (leg.originPending) {
      flown.fromLatitude = s.placeLatitude;
      flown.fromLongitude = s.placeLongitude;
    }
    LegGuidance g = guideAlong(flown, s.placeLatitude, s.placeLongitude);
    // Steered from any source but none: the fix, the parked position on the ground (where the
    // course to fly is all there is to know), and dead reckoning, marked as such.
    n.valid = s.placeSource != PositionSource::None && !leg.originPending;
    n.stale = s.placeStale;
    n.reckoned = s.placeSource == PositionSource::DeadReckoning;
    n.nm = g.nm;
    n.bearing = g.bearing;
    if (n.valid) {
      n.desiredTrack = g.desiredTrack;
      n.crossTrackNm = g.crossTrackNm;
      n.alongNm = g.alongNm;
      if (s.course && isfinite(n.bearing)) n.turn = turnTo(n.bearing, s.courseTrue);
      // Past the waypoint the distance grows again: a time to it would count down while flying away.
      n.passed = isfinite(g.alongNm) && g.alongNm < 0;
      if (s.courseKt >= 20 && !n.passed) n.eteMin = n.nm / s.courseKt * 60;
      // Against the nose when the heading can carry it, else against the track: steering
      // the mark to the centre is right either way.
      n.view = isfinite(n.drift) && isfinite(n.turn) ? n.turn + n.drift
               : isfinite(n.turn)                    ? n.turn
               : s.headingMagnetic && north.magnetic && isfinite(n.bearing)
                   ? remainderf(north.shown(n.bearing) - s.heading, 360)
                   : NAN;
    }
  }
  navNow = n;
}

// ---- Synthetic horizon ---------------------------------------------------------------------
// Glass panels that lie over the horizon. Their tint goes on while the horizon is written:
// reading the frame back afterwards to blend it costs several times as much.
struct Sheet {
  int16_t x, y, w, h;  // x and w are multiples of 4.
};
constexpr int sheetRadius = 12;
constexpr unsigned sheetStrength = 22;
// Left to right on any one row.
// The speed tape carries true airspeed and groundspeed at its foot; what is left of the shelf under it
// gives the outside air's temperature. Between it and the height, over the outside view with no glass of its own, one
// line: the director's when it has something to say, else the data line, left of the GPS chip. `telemetrySheet`
// is its place.
// Under them all, on the same 8-pixel margins and 6 under the shelf, the bar's four: the Menu key, the clock, the nav
// panel and the Direct-to key (drawBar).
constexpr Sheet speedSheet{8, 8, 96, 362}, outsideAirSheet{8, 376, 96, 26}, telemetrySheet{112, 352, 576, 50},
    altitudeSheet{696, 8, 96, 338}, heightSheet{696, 352, 96, 50}, menuSheet{8, 408, 64, 64}, clockSheet{80, 408, 152, 64},
    navSheet{240, 408, 480, 64}, directSheet{728, 408, 64, 64};
// Where the instruments end and the bar begins: nothing of the view's own (the ladder, the course, the path) is
// drawn below it.
constexpr int barTop = menuSheet.y;
const Sheet* activeSheets[8];
int activeSheetCount = 0;
bool horizonTinted = false;  // This frame's horizon already carries the tint of the active sheets.

// Sky and ground colour by distance from the horizon, plain and under glass, in 16 dither
// phases so the gradients do not band in RGB565. Indexed [glass][row & 3][distance][column & 3].
//
// In PSRAM: it is 38 KB, and internal memory is what the card and the band copies run on. A row
// of the horizon reads a few neighbouring entries of it, so it stays in the cache.
constexpr int skyReach = 320, groundReach = 272;  // The gradients are flat beyond these.
using HorizonLut = uint16_t[4][skyReach + groundReach][4];
HorizonLut* horizonLut = nullptr;
bool horizonLutReady = false;
void buildHorizonLut() {
  if (!horizonLut) horizonLut = static_cast<HorizonLut*>(psram::take(2 * sizeof(HorizonLut)));
  struct Stop {
    float at;
    uint32_t colour;
  };
  static const Stop sky[] = {{0, 0xA9DBF8}, {11, 0x3A7DB3}, {49, 0x164577}, {153, 0x0A2247}, {306, 0x040A17}};
  static const Stop ground[] = {{0, 0x3B2D20}, {30, 0x221A13}, {254, 0x0B0907}, {255, 0x0B0907}};
  static const uint8_t bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
  for (int i = 0; i < skyReach + groundReach; i++) {
    int d = i - skyReach;
    const Stop* stops = d < 0 ? sky : ground;
    int last = d < 0 ? 4 : 3;
    float at = d < 0 ? -d - .5f : d + .5f;
    int k = 0;
    while (k < last - 1 && at > stops[k + 1].at) k++;
    float t = (at - stops[k].at) / (stops[k + 1].at - stops[k].at);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float channel[3];
    for (int ch = 0; ch < 3; ch++) {
      float a = (stops[k].colour >> (16 - 8 * ch)) & 255, b = (stops[k + 1].colour >> (16 - 8 * ch)) & 255;
      channel[ch] = a + (b - a) * t;
    }
    for (int p = 0; p < 16; p++) {
      float e = (bayer[p] + .5f) / 16 - .5f;
      int r = int(floorf(channel[0] * 31 / 255 + e + .5f)), g = int(floorf(channel[1] * 63 / 255 + e + .5f)),
          b = int(floorf(channel[2] * 31 / 255 + e + .5f));
      r = r < 0 ? 0 : r > 31 ? 31 : r;
      g = g < 0 ? 0 : g > 63 ? 63 : g;
      b = b < 0 ? 0 : b > 31 ? 31 : b;
      uint16_t colour = uint16_t(r << 11 | g << 5 | b);
      horizonLut[0][p >> 2][i][p & 3] = colour;
      horizonLut[1][p >> 2][i][p & 3] = mix(colour, glassTint, sheetStrength);
    }
  }
  horizonLutReady = true;
}
struct Attitude {
  float cs, sn, pitchPx;
  Attitude(float bank, float pitch) {
    float a = bank * 0.0174532925f;
    cs = cosf(a);
    sn = sinf(a);
    pitchPx = pitch * PPD;
  }
  // World point (x right of the nose, y below the horizon), in pixels, to the screen.
  void screen(float x, float y, float& px, float& py) const {
    float off = y + pitchPx;
    px = CX + x * cs + off * sn;
    py = CY - x * sn + off * cs;
  }
  // Pixels below the horizon at a screen position. Negative in the sky.
  float below(float px, float py) const { return sn * (px - CX) + cs * (py - CY) - pitchPx; }
};
constexpr int stripFade = 76;  // Rows at the top that darken toward the edge, behind the heading strip.
// One stretch of a row, x0 and x1 multiples of 4. `d` is the distance below the horizon at
// x = 0 in 1/65536 px and `step` its change per pixel. Away from the horizon the colour
// changes too slowly to see within four pixels, so one block of four is repeated for as long
// as its centre stays at the same distance. Near it every pixel is placed exactly.
// `fade` darkens the stretch toward the top edge of the screen.
inline void horizonRun(uint16_t* row, int x0, int x1, int32_t d, int32_t step, const uint16_t (*lut)[4], unsigned fade) {
  constexpr int exactAbove = -13, exactBelow = 2, last = skyReach + groundReach - 1;  // The glow and the edge.
  constexpr uint16_t edge = rgb(0x020409);
  const int32_t stride = 4 * step, toCentre = step + (step >> 1);
  d += step * x0;
  for (int x = x0; x < x1;) {
    int32_t centre = d + toCentre;
    int at = centre >> 16;
    if (at >= exactAbove && at <= exactBelow) {
      int32_t e = d;
      for (int k = 0; k < 4; k++, e += step) {
        int i = (e >> 16) + skyReach;
        uint16_t c = lut[i < 0 ? 0 : i > last ? last : i][k];
        row[x + k] = fade ? mix(c, edge, fade) : c;
      }
      x += 4;
      d += stride;
      continue;
    }
    if (!fade && (stride > 16384 || stride < -16384)) {
      // Banked enough that a run is a few blocks at most. Copy block after block straight
      // from the table, up to the exact zone.
      for (; x < x1; x += 4, d += stride) {
        int here = (d + toCentre) >> 16;
        if (here >= exactAbove && here <= exactBelow) break;
        int i = here + skyReach;
        const PixelPair* from = reinterpret_cast<const PixelPair*>(lut[i < 0 ? 0 : i > last ? last : i]);
        PixelPair* out = reinterpret_cast<PixelPair*>(row + x);
        out[0] = from[0];
        out[1] = from[1];
      }
      continue;
    }
    int blocks = (x1 - x) >> 2;
    if (stride > 16384 || stride < -16384)
      blocks = 1;
    else if (stride > 0) {
      int32_t same = (((at + 1) * 65536) - centre - 1) / stride + 1;
      if (same < blocks) blocks = same;
    } else if (stride < 0) {
      int32_t same = (centre - at * 65536) / -stride + 1;
      if (same < blocks) blocks = same;
    }
    int i = at + skyReach;
    const uint16_t* block = lut[i < 0 ? 0 : i > last ? last : i];
    uint16_t c[4] = {block[0], block[1], block[2], block[3]};
    if (fade)
      for (uint16_t& each : c) each = mix(each, edge, fade);
    PixelPair first = c[0] | uint32_t(c[1]) << 16, second = c[2] | uint32_t(c[3]) << 16;
    PixelPair* out = reinterpret_cast<PixelPair*>(row + x);
    for (int n = blocks; n--; out += 2) {
      out[0] = first;
      out[1] = second;
    }
    x += blocks * 4;
    d += blocks * stride;
  }
}
void drawSkyAndGround(const Attitude& att) {
  if (!horizonLutReady) buildHorizonLut();
  int32_t step = int32_t(lroundf(att.sn * 65536));
  int top = clipT > 0 ? clipT : 0, bottom = clipB < horizonBottom ? clipB : horizonBottom;
  for (int y = top; y < bottom; y++) {
    int32_t d = int32_t(lroundf(att.below(0, y) * 65536));
    uint16_t* row = frame + y * W;
    unsigned fade = y < stripFade ? unsigned((stripFade - y) * 18 / stripFade) : 0;
    int x = 0;
    for (int k = 0; k < activeSheetCount; k++) {
      const Sheet& sheet = *activeSheets[k];
      if (y < sheet.y || y >= sheet.y + sheet.h) continue;
      // Rows through the rounded ends are tinted between the corners; `sheet` blends the corners.
      int inset = y < sheet.y + sheetRadius || y >= sheet.y + sheet.h - sheetRadius ? sheetRadius : 0;
      horizonRun(row, x, sheet.x + inset, d, step, horizonLut[0][y & 3], fade);
      horizonRun(row, sheet.x + inset, sheet.x + sheet.w - inset, d, step, horizonLut[1][y & 3], fade);
      x = sheet.x + sheet.w - inset;
    }
    horizonRun(row, x, W, d, step, horizonLut[0][y & 3], fade);
  }
  horizonTinted = true;
}
// A glass panel over the horizon.
inline void sheet(const Sheet& s) {
  if (horizonTinted) {
    for (int corner = 0; corner < 4; corner++) {
      Clip only(corner & 1 ? s.x + s.w - sheetRadius : s.x, corner & 2 ? s.y + s.h - sheetRadius : s.y, sheetRadius,
                sheetRadius);
      box(s.x, s.y, s.w, s.h, glassTint, sheetStrength);
    }
  } else
    box(s.x, s.y, s.w, s.h, glassTint, sheetStrength);
  box(s.x, s.y, s.w, s.h, white, 3, 1);
  span(s.x + sheetRadius, s.x + s.w - sheetRadius, s.y, white, 2);
}
inline bool underSheet(int x, int y) {
  for (int k = 0; k < activeSheetCount; k++) {
    const Sheet& s = *activeSheets[k];
    if (x >= s.x && x < s.x + s.w && y >= s.y && y < s.y + s.h) return true;
  }
  return false;
}
#include "Terrain.h"
// Feet of ground under the fix, from the last mesh the terrain worker built, while it is current.
inline float terrainGroundFt(uint32_t now) {
  const terrain::Mesh* m = terrain::front;
  return m && isfinite(m->ground) && now - m->at < 1500 ? m->ground / .3048f : NAN;
}
// Fixed world grid on the ground, clipped in world space and projected once per frame.
struct GridLine {
  float ax, ay, bx, by;
};
GridLine gridLines[202];
int gridLineCount = 0;
constexpr float gridFadeFrom = 25.2f, gridApart = 2.5f;
float gridStride = 0;  // Side of a grid square, metres.
void projectGrid(const Attitude& att, float viewHeading, float cameraHeight, float eastM, float northM) {
  gridLineCount = 0;
  // The grid stops 25 px short of the horizon, where its lines would fade below what RGB565
  // can blend without a colour cast.
  float cam = fmaxf(4, cameraHeight), far = cam * (focal / gridFadeFrom), near = cam * .45f;
  // Squares about as wide as the height, in powers of two, so the grid looks equally dense
  // from the runway and from altitude. The size changes only once the height is well past
  // the next one, so a height hovering at a boundary does not make it flicker.
  if (!(gridStride > 0)) gridStride = exp2f(floorf(log2f(cam)));
  while (cam < gridStride * .7f && gridStride > 4) gridStride /= 2;
  while (cam > gridStride * 1.5f) gridStride *= 2;
  float stride = gridStride, hd = viewHeading * 0.0174532925f;
  float sine = sinf(hd), cosine = cosf(hd);
  // `index` counts the line in the world, so the far lines that are thinned out stay the
  // same ones as the aircraft moves.
  auto grid = [&](float side, float ahead, float ds, float da, long index) {
    float lo = -far * 3, hi = far * 3;
    auto clip = [&](float p, float q) {
      if (fabsf(p) < .00001f) return q >= 0;
      float t = q / p;
      if (p > 0)
        hi = fminf(hi, t);
      else
        lo = fmaxf(lo, t);
      return lo < hi;
    };
    if (!clip(-da, ahead - near) || !clip(da, far - ahead) || !clip(ds - 2 * da, 2 * ahead - side) ||
        !clip(-ds - 2 * da, 2 * ahead + side))
      return;
    float z1 = ahead + lo * da, z2 = ahead + hi * da, nearest = fminf(z1, z2);
    // Far lines lie closer than a pixel apart. Keep every second, fourth... so that they stay
    // `gridApart` pixels apart and read as lines.
    float apart = focal * cam * stride / (nearest * nearest);
    long every = 1;
    while (every < 16 && apart * every < gridApart) every *= 2;
    if (index % every) return;
    GridLine& line = gridLines[gridLineCount++];
    att.screen(focal * (side + lo * ds) / z1, focal * cam / z1, line.ax, line.ay);
    att.screen(focal * (side + hi * ds) / z2, focal * cam / z2, line.bx, line.by);
  };
  for (int i = -50; i <= 50; i++) {
    float e = i * stride - fmodf(eastM, stride), n = i * stride - fmodf(northM, stride);
    grid(e * cosine, e * sine, -sine, cosine, i + long(eastM / stride));
    grid(-n * sine, n * cosine, cosine, sine, i + long(northM / stride));
  }
}
// One grid line, anti-aliased, brighter the further it is below the horizon. The grid is most
// of the pixels drawn over the outside view, so this steps in fixed point. Every value is
// worked out from the pixel's own position along the whole line, so a line drawn band by
// band comes out the same as one drawn at once.
void gridStroke(const GridLine& l, const Attitude& att) {
  constexpr uint16_t gridInk = rgb(0xF3E3CC);
  float dx = l.bx - l.ax, dy = l.by - l.ay;
  bool steep = fabsf(dy) > fabsf(dx);  // Step along u, the longer axis; v is the other.
  float u0 = steep ? l.ay : l.ax, v0 = steep ? l.ax : l.ay, u1 = steep ? l.by : l.bx;
  float du = steep ? dy : dx, dv = steep ? dx : dy;
  if (fabsf(du) < .01f) return;
  float slope = dv / du;
  int uMin = steep ? clipT : clipL, uMax = (steep ? clipB : clipR) - 1;
  int vMin = steep ? clipL : clipT, vMax = (steep ? clipR : clipB) - 1;
  float lo = fminf(u0, u1) - .5f, hi = fmaxf(u0, u1) + .5f;
  // Only the stretch whose v can reach the clip, with two pixels to spare.
  if (fabsf(slope) > 1e-5f) {
    float a = u0 + (vMin - 2 - v0) / slope, b = u0 + (vMax + 2 - v0) / slope;
    lo = fmaxf(lo, fminf(a, b) - 1);
    hi = fminf(hi, fmaxf(a, b) + 1);
  } else if (v0 < vMin - 2 || v0 > vMax + 2)
    return;
  if (lo < uMin) lo = uMin;
  if (hi > uMax) hi = uMax;
  if (lo > hi) return;
  int first = int(ceilf(lo)), last = int(floorf(hi));
  if (first > last) return;
  // v and the distance below the horizon at u, in 1/65536 px, from a fixed origin on the line.
  int origin = int(floorf(u0));
  float vOrigin = v0 + slope * (origin - u0);
  float below = steep ? att.below(vOrigin, origin) : att.below(origin, vOrigin);
  int32_t vStep = int32_t(lroundf(slope * 65536));
  int32_t dStep = int32_t(lroundf((steep ? att.sn * slope + att.cs : att.sn + att.cs * slope) * 65536));
  int32_t v = int32_t(int64_t(lroundf(vOrigin * 65536)) + int64_t(vStep) * (first - origin));
  int32_t d = int32_t(int64_t(lroundf(below * 65536)) + int64_t(dStep) * (first - origin));
  constexpr int from = int(gridFadeFrom) * 256, full = 100 * 256;
  for (int u = first; u <= last; u++, v += vStep, d += dStep) {
    int depth = d >> 8;  // Pixels below the horizon, times 256.
    if (depth < from) continue;
    int alpha = depth >= full ? 6 * 256 : (depth * 3932) >> 16;  // 0.06 per pixel, times 256.
    int vi = v >> 16, part = (v >> 8) & 255;
    unsigned upper = unsigned(alpha * (256 - part) + 32768) >> 16, lower = unsigned(alpha * part + 32768) >> 16;
    if (upper && vi >= vMin && vi <= vMax) {
      uint16_t* p = steep ? frame + u * W + vi : frame + vi * W + u;
      *p = mix(*p, gridInk, upper);
    }
    if (lower && vi + 1 >= vMin && vi + 1 <= vMax) {
      uint16_t* p = steep ? frame + u * W + vi + 1 : frame + (vi + 1) * W + u;
      *p = mix(*p, gridInk, lower);
    }
  }
}
void drawGrid(const Attitude& att) {
  for (int i = 0; i < gridLineCount; i++) {
    const GridLine& l = gridLines[i];
    if (fmaxf(l.ay, l.by) < clipT - 2 || fminf(l.ay, l.by) > clipB + 1) continue;
    gridStroke(l, att);
  }
}
// ---- Flight director: targets and shortcuts --------------------------------------------------
// Three targets, each set or not: the heading (or the leg), the altitude and the speed. Drag the heading
// strip or a tape to set its target there; tap a target's head, reading or scale for its sheet; tap the
// waypoint to fly direct to it. What a control will set is written on it.
FdInputs directorInputs();  // PanelActions.h
// The box and the tunnel (FdTunnel.h).
struct Attitude;
void prepareTunnel(const Shown& s, const Attitude& att);
void drawTunnel();
bool tunnelShown();
void drawBox();
// FdTunnel.h: the seconds held in the box, over the nose, and whether they are showing.
constexpr int heldCountY = CY - 27, heldCountHalfW = 18, heldCountHalfH = 8;
void drawHeldCount();
bool heldCountShown();
void stepHeldCount(const Shown& s, const Attitude& att);
float boxLit();
float boxEscape();  // FdTunnel.h: 0..1, in the escape's colour while the director escapes the ground ahead.
float boxUpset();   // FdTunnel.h: 0..1, gone while a warning asks for a recovery.
bool tunnelShown();
const char* approachCallDetail(const char* call);  // ApproachScreen.h: the line under an approach callout.
bool directorBoxAt(int& x, int& y, int& half);  // FdTunnel.h: where the director's box is drawn, if it is.
// The ink of the director's own marks on the tapes and the heading strip, as its box: magenta for the way
// to what was selected, the alert's colour for the way out of the ground ahead.
float boxUrgent();  // FdTunnel.h: 0..1, red while the escape is flown under PULL UP.
inline uint16_t directorInk() {
  return mix(mix(navInk, amber, unsigned(lroundf(boxEscape() * opaque))), warningRed, unsigned(lroundf(boxUrgent() * opaque)));
}
// An escape's own marks and words: amber under the caution, red under the warning.
inline uint16_t escapeInk() { return mix(amber, warningRed, unsigned(lroundf(boxUrgent() * opaque))); }
// Red words, on the cards: the warning's red is a fill's, too dark to read as small type.
inline uint16_t escapeWords() { return mix(amber, danger, unsigned(lroundf(boxUrgent() * opaque))); }
void chevron(float cx, float cy, float ax, float ay, float reach, float spread, float weight, uint16_t c, unsigned a);
constexpr int directorRates[] = {300, 500, 700, 1000, 1500};
constexpr int rateChoices = 1 + int(sizeof(directorRates) / sizeof(directorRates[0]));  // FLC first.
// The choice (1 on) of a rate: the nearest to `fpm` with way 0, else the next below (-1) or above (+1); 0 when
// there is none that way.
inline int rateChoice(int fpm, int way = 0) {
  int best = 0;
  for (int i = 1; i < rateChoices; i++) {
    int r = directorRates[i - 1];
    if (way < 0 ? r < fpm : way > 0 ? r > fpm && !best : !best || abs(r - fpm) < abs(directorRates[best - 1] - fpm)) best = i;
  }
  return best;
}
inline float smoothStep(float t) { return t <= 0 ? 0 : t >= 1 ? 1 : t * t * (3 - 2 * t); }
inline float normalHeading(float d) {
  float r = fmodf(d, 360);
  return r < 0 ? r + 360 : r;
}
// The heading that puts the track on the waypoint: its bearing less today's drift. Fly it and
// the aircraft goes there. NAN without a waypoint to steer to.
inline float headingToWaypoint() {
  if (!navNow.valid || !shown.hdg || !isfinite(navNow.view)) return NAN;
  return normalHeading(shown.heading + navNow.view - (isfinite(navNow.drift) ? navNow.drift : 0));
}
void flyDirect(const Waypoint& to, int planIndex);  // DirectScreen.h
void flyPlanLeg(int index);                          // DirectScreen.h
bool steeringByApproach();                           // PanelActions.h
inline void changeHeading(float degrees);
// Direct to the waypoint: a course from here to it, fixed, and the bars follow it. Wander off it and they
// bring the aircraft back to the course, not straight at the waypoint. Flying an approach, its own
// course stays, and the heading that goes there is set instead.
inline bool goDirect() {
  if (!leg.active || !navNow.valid) return false;
  if (steeringByApproach() || !shown.place || shown.placeSource == PositionSource::None) {
    float to = headingToWaypoint();
    if (!isfinite(to)) return false;
    changeHeading(to);
    return true;
  }
  Waypoint to = leg.to;  // A copy: flyDirect starts the leg afresh before it reads this.
  flyDirect(to, leg.planIndex);
  return director.selectNav(directorInputs());
}
// Back to the plan's own leg after a direct-to inside the plan, then follow it.
inline void followLeg() {
  if (leg.active && leg.direct && leg.planIndex >= 1 && leg.planIndex < plan.count) flyPlanLeg(leg.planIndex);
  director.selectNav(directorInputs());
}
// The next VFR cruising altitude above or below, by the hemispheric rule on the magnetic track:
// odd thousands and 500 eastbound, even westbound. 0 when there is none.
inline int vfrAltitude(int from, bool up) {
  float track = shown.course ? north.shown(shown.courseTrue) : shown.hdg ? shown.heading : NAN;
  if (!isfinite(track)) return 0;
  bool east = normalHeading(track) < 180;
  for (int i = 1; i <= 17; i++) {
    int k = up ? i : 18 - i, feet = k * 1000 + 500;
    if ((k % 2 == 1) == east && (up ? feet > from + 50 : feet < from - 50)) return feet;
  }
  return 0;
}
// The head whose target was just set glows a moment: the change seen where it is written.
inline void flashHead(DirectorEditor which) {
  editor.flash = which;
  editor.flashAt = frameNow ? frameNow : 1;
}
inline void changeHeading(float degrees) {
  director.selectedHeading = float(int(lroundf(normalHeading(degrees))) % 360);
  director.selectHeading(directorInputs(), false);
}
// An altitude set: from unset, the vertical axis is set and aims at it from now (askAltitude).
inline void changeAltitude(float feet) { director.setAltitude(int(lroundf(feet))); }
inline void changeSpeed(float kt) { director.setSpeed(kt); }
// An approach or a glide flown: the axes not set yet are set from what the aircraft is doing, and what the
// pilot set stays. An escape in progress goes on.
inline void setBothAxes(const FdInputs& in) {
  if (!director.lateralSet()) director.selectHeading(in, true);
  if (!director.verticalSet()) director.selectAltitude(in, true);
}
// Where a control starts from: the target set, else what the aircraft is doing now. Nothing is set by
// opening a sheet; the first touch sets it from here.
inline float headingBase() {
  return director.lateral == FlightDirector::Heading || !shown.hdg ? director.selectedHeading : shown.heading;
}
inline float altitudeBase() {
  return director.verticalSet() || !shown.alt ? float(director.selectedAltitude) : roundf(shown.altFt / 100) * 100;
}
inline float speedBase() {
  return director.speedSet() ? director.selectedSpeed : shown.ias ? roundf(fmaxf(0, shown.iasShownKt)) : float(aircraft.climbKt);
}
// The picks on an open sheet, in the phone's order (PhoneWire.h: Pick).
enum PickKind : uint8_t { PickLeft, PickRight, PickReverse, PickWaypoint, PickFollowLeg, PickHold,
                          PickLevel, PickDown1000, PickDown500, PickUp500, PickUp1000, PickVfr,
                          PickSpeedHere, PickSpeedClimb, PickSpeedGlide, PickSpeedApproach, PickSpeedDescent, PickSpeedBestRate };
static_assert(int(PickVfr) == int(phonewire::Pick::Vfr) && int(PickSpeedApproach) == int(phonewire::Pick::SpeedApproach) &&
                  int(PickSpeedBestRate) == int(phonewire::Pick::SpeedBestRate), "Pick");
// A pick says what it does and what it sets: "Left 90°" and "012°", "+500" and "3,400", "Best glide" and "88". The
// figure is the target it would set now, so nothing on a sheet is a guess. `now`: it takes what the aircraft is
// doing, and carries the gold mark the ribbon has for the aircraft. Navigation's are magenta.
struct Pick {
  PickKind kind;
  char name[16];
  char figure[12];
  uint16_t tone;
  bool now;
};
constexpr int pickCapacity = 6;
int directorPicks(DirectorEditor e, Pick* out) {
  int n = 0;
  auto add = [&](PickKind k, const char* name, const char* figure, uint16_t tone = ink, bool now = false) {
    if (n >= pickCapacity) return;
    out[n].kind = k;
    snprintf(out[n].name, sizeof(out[n].name), "%s", name);
    snprintf(out[n].figure, sizeof(out[n].figure), "%s", figure);
    out[n].tone = tone;
    out[n++].now = now;
  };
  auto headingWords = [](float d) { return fmt("%s" DEG, heading3(normalHeading(d))); };
  if (e == HeadingEditor) {
    float base = headingBase();
    add(PickLeft, "Left 90" DEG, headingWords(base - 90));
    add(PickRight, "Right 90" DEG, headingWords(base + 90));
    add(PickReverse, "Reverse", headingWords(base + 180));
    float to = headingToWaypoint();
    if (leg.active && isfinite(to)) add(PickWaypoint, "Direct", leg.to.ident, navInk);
    bool nav = director.lateral == FlightDirector::Nav;
    // Off a heading (on the leg, lost, or nothing set): the one the aircraft is on.
    if (director.lateral != FlightDirector::Heading && shown.hdg) add(PickHold, "Hold", headingWords(shown.heading), ink, true);
    // On a heading, or on a direct-to that cut into the plan: back to the plan's leg.
    if (navNow.valid && shown.course && (!nav || (leg.direct && leg.planIndex >= 1))) add(PickFollowLeg, "Follow leg", "", navInk);
  } else if (e == AltitudeEditor) {
    // Top to bottom as the tape runs: up first.
    long level = lroundf(altitudeBase());
    add(PickUp1000, "+1,000", thousands(level + 1000));
    add(PickUp500, "+500", thousands(level + 500));
    if (shown.alt) add(PickLevel, "Level", thousands(lroundf(shown.altFt / 100) * 100), ink, true);
    add(PickDown500, MINUS "500", thousands(level - 500));
    add(PickDown1000, MINUS "1,000", thousands(level - 1000));
    if (int vfr = vfrAltitude(int(level), true)) add(PickVfr, "VFR cruise", thousands(vfr));
  } else if (e == SpeedEditor) {
    // The present speed, then the aircraft's own from its profile (Settings, Aircraft), fastest first, as the
    // tape runs.
    if (shown.ias) add(PickSpeedHere, "Current", fmt("%ld", lroundf(fmaxf(0, shown.iasShownKt))), ink, true);
    struct Own {
      PickKind kind;
      const char* name;
      float kt;
    } own[] = {{PickSpeedDescent, "Descent", aircraft.descentKt},  {PickSpeedClimb, "Cruise climb", aircraft.climbKt},
               {PickSpeedGlide, "Best glide", aircraft.glideKt},   {PickSpeedBestRate, "Best rate", aircraft.vyKt},
               {PickSpeedApproach, "Approach", aircraft.approachKt}};
    constexpr int ownCount = int(sizeof(own) / sizeof(own[0]));
    for (int i = 1; i < ownCount; i++)  // Fastest first; the same speed keeps the order above.
      for (int j = i; j > 0 && own[j].kt > own[j - 1].kt; j--) {
        Own t = own[j];
        own[j] = own[j - 1];
        own[j - 1] = t;
      }
    for (const Own& o : own)
      if (isfinite(o.kt) && o.kt > 0) add(o.kind, o.name, fmt("%.0f", o.kt));
  }
  return n;
}
void applyPick(const Pick& p) {
  float base = headingBase(), level = altitudeBase();
  switch (p.kind) {
    case PickLeft: changeHeading(base - 90); break;
    case PickRight: changeHeading(base + 90); break;
    case PickReverse: changeHeading(base + 180); break;
    case PickWaypoint: goDirect(); break;
    case PickFollowLeg: followLeg(); break;
    case PickHold:
      if (shown.hdg) changeHeading(shown.heading);
      break;
    case PickLevel:
      if (shown.alt) changeAltitude(roundf(shown.altFt / 100) * 100);
      break;
    case PickDown1000: changeAltitude(level - 1000); break;
    case PickDown500: changeAltitude(level - 500); break;
    case PickUp500: changeAltitude(level + 500); break;
    case PickUp1000: changeAltitude(level + 1000); break;
    case PickVfr:
      if (int vfr = vfrAltitude(int(level), true)) changeAltitude(vfr);
      break;
    case PickSpeedHere:
      if (shown.ias) changeSpeed(fmaxf(0, shown.iasShownKt));
      break;
    case PickSpeedClimb: changeSpeed(aircraft.climbKt); break;
    case PickSpeedGlide: changeSpeed(aircraft.glideKt); break;
    case PickSpeedApproach: changeSpeed(aircraft.approachKt); break;
    case PickSpeedDescent: changeSpeed(aircraft.descentKt); break;
    case PickSpeedBestRate:
      if (isfinite(aircraft.vyKt)) changeSpeed(aircraft.vyKt);
      break;
  }
}
// What a pick sets: its sheet's target.
inline DirectorEditor pickTarget(PickKind k) {
  return k <= PickHold ? HeadingEditor : k <= PickVfr ? AltitudeEditor : SpeedEditor;
}
// The course to the active waypoint: a ribbon on the ground that ends at a beacon on the horizon.
// Angles are from the GPS track, so flying the beacon to the centre puts the track on the bearing.
// With the director on, a tap on the beacon flies direct to it.
// Whether the beacon is in view, and where across the view.
inline bool courseInView(float turn, float& vx) {
  if (!isfinite(turn) || fabsf(turn) > 62) return false;
  vx = focal * tanf(turn * 0.0174532925f);
  return true;
}
// Each frame, before the terrain's signs are placed: the name the beacon draws, so no sign's
// name lands on it and the waypoint's own post stands without one (Terrain.h).
inline void tellBeaconName(const Attitude& att) {
  terrain::BeaconName& b = terrain::beaconName;
  float vx;
  b.on = navNow.valid && !director.valid && courseInView(navNow.view, vx);
  if (!b.on) return;
  float lx, ly;
  att.screen(vx, -19, lx, ly);
  b.x = int(lroundf(lx));
  b.y = int(lroundf(ly));
  b.halfWidth = textWidth(b12, leg.to.ident, 1.2f) / 2;
}
// The vertical speed's pill beside the altitude's reading (drawVerticalSpeed): where its right edge is, its
// height, and its width for a rate.
constexpr int vsPillRight = 691, vsPillH = 24;
inline int vsPillWidth(long rate) {
  const char* figure = rate ? fmt("%s%ld", rate > 0 ? "+" : MINUS, labs(rate)) : "0";
  return 10 + (rate ? 14 : 0) + textWidth(k17, figure) + 4 + textWidth(b12, "FPM", 1.3f) + 9;
}
inline long vsShownRate(const Shown& s) { return s.vs ? lroundf(s.vsFpm / 50) * 50 : 0; }
// The time to the selected altitude (altitudeToGo), when there is one, opens the pill on its outer side, so the
// rate stays where it was: the time in ice in a slot of its own, a hairline between it and the rate. The slot
// stands still: it is as wide as the time's widest figures, and it is placed as if the rate were its widest
// (any to 1,950 fpm either way), so neither the time running down nor the rate changing moves it or the pill's
// edge. Opening and closing, the pill slides.
inline const char* clockText(float seconds);  // Below.
inline int vsTimeSlot() { return textWidth(k14, altitudeToGo.shown >= 600 ? "00:00" : "0:00"); }
inline int vsPillWidest() {
  static int widest = 0;
  if (!widest)
    for (long r = -1950; r <= 1950; r += 50)
      if (vsPillWidth(r) > widest) widest = vsPillWidth(r);
  return widest;
}
// How much more glass the time takes, on the left of the rate's own pill.
inline int vsTimeWidth(long rate) {
  float p = altitudeToGo.presence;
  int slack = vsPillWidest() > vsPillWidth(rate) ? vsPillWidest() - vsPillWidth(rate) : 0;
  return p > 0 ? int(lroundf(p * p * (3 - 2 * p) * (slack + vsTimeSlot() + 16))) : 0;
}
// The left edge of the pill beside the speed's reading: the load factor's (drawLoad), in a place of its own
// under the reading, so it does not move as the reading's figures change.
constexpr int iasPillLeft = 109;
// The load factor's pill (drawLoad).
constexpr int loadPillY = CY + vsPillH / 2 + 4;
inline const char* loadFigure(float g) { return fmt("%s%.1f", g < -.05f ? MINUS : "", fabsf(g)); }
inline int loadPillWidth(float g) { return 10 + textWidth(k17, loadFigure(g)) + 4 + textWidth(b12, "G", 1.3f) + 9; }
// And the places in the middle of the view no sign may stand on: the aircraft symbol, the path
// marker where placePathMarker puts it, the flight director's box and its count of seconds held. On a final the box flies over the threshold's post, and its name sat on the box. And the
// pitch ladder's figures, where drawLadder puts them: in a flare at Aspen the field's name lay on the "10".
inline void tellClearOf(const Shown& s, const Attitude& att) {
  terrain::ClearOf* c = terrain::clearOf;
  int n = 0;
  c[n++] = {CX, CY + 3, 84, 12};  // wingOut, and a little.
  if (s.gs && s.vs && s.gsKt >= 20) {
    float angle = atanf(s.vsFpm / (s.gsKt * 101.269f)) * 57.2957795f, x, y, drift = navNow.drift;
    float side = isfinite(drift) ? focal * tanf(fmaxf(-25, fminf(25, drift)) * 0.0174532925f) : 0;
    att.screen(side, -angle * PPD, x, y);
    c[n++] = {int(lroundf(x)), int(lroundf(y)) - 4, 24, 14};
  }
  int bx, by, half;
  if (directorBoxAt(bx, by, half)) c[n++] = {bx, by, half + 4, half + 4, true};
  if (heldCountShown()) c[n++] = {CX, heldCountY, heldCountHalfW + 4, heldCountHalfH + 4};
  // The vertical speed's pill, beside the altitude's reading.
  if (s.vsPill) {
    int vsWidth = vsPillWidth(vsShownRate(s)) + vsTimeWidth(vsShownRate(s));
    c[n++] = {vsPillRight - vsWidth / 2, CY, vsWidth / 2 + 4, vsPillH / 2 + 4};
  }
  if (s.loadPill) {
    int loadWidth = loadPillWidth(s.g);
    c[n++] = {iasPillLeft + loadWidth / 2, loadPillY + vsPillH / 2, loadWidth / 2 + 4, vsPillH / 2 + 4};
  }
  for (int p = -90; p <= 90 && s.att; p += 10) {
    if (!p || fabsf(p - s.pitch) > 28) continue;
    for (int side = -1; side <= 1; side += 2) {
      float x, y;
      att.screen(side * 48, -p * PPD, x, y);
      if (x > 310 && x < 490 && y > 106 && y < 306 && n < terrain::clearOfCapacity)
        c[n++] = {int(lroundf(x)), int(lroundf(y)), 9, 7, true};
    }
  }
  terrain::clearOfCount = n;
}
void drawCourse(const Attitude& att, float turn, const char* ident) {
  float vx;
  if (!courseInView(turn, vx)) return;
  float diamond[8];
  att.screen(vx, -8, diamond[0], diamond[1]);
  att.screen(vx + 4.5f, -3, diamond[2], diamond[3]);
  att.screen(vx, 2, diamond[4], diamond[5]);
  att.screen(vx - 4.5f, -3, diamond[6], diamond[7]);
  polygon(diamond, 4, navInk);
  if (director.on) target(int(lroundf(diamond[0])) - 20, int(lroundf(diamond[1])) - 14, 40, 40, GoToWaypoint);
  // With the flight director's bars up the name would sit under them, and the bar below
  // already carries it.
  if (director.valid) return;
  float lx, ly;
  att.screen(vx, -19, lx, ly);
  textMid(b12, int(lroundf(lx)), int(lroundf(ly)), ident, navInk, Centre, 1.2f);
}
bool alertCovers(int x0, int y0, int x1, int y1);  // Below: the banner, its line or the glide's notice is there.
bool windCovers(int x0, int y0, int x1, int y1);   // Below: the wind's figures under the wings are there.
void drawLadder(const Attitude& att, float pitch) {
  if (!rowsVisible(98, 314)) return;
  Clip window(300, 98, 200, 216);
  for (int p = -90; p <= 90; p += 10) {
    if (!p || fabsf(p - pitch) > 28) continue;
    float y = -p * PPD, ax, ay, bx, by;
    // A rung the alert would cover a piece of is left out whole: its figures cut by the banner's edge, or
    // its line alone beside it, read as fragments.
    att.screen(-56, y, ax, ay);
    att.screen(56, y, bx, by);
    int rx0 = int(fminf(ax, bx)), ry0 = int(fminf(ay, by)) - 8, rx1 = int(fmaxf(ax, bx)), ry1 = int(fmaxf(ay, by)) + 8;
    if (alertCovers(rx0, ry0, rx1, ry1) || windCovers(rx0, ry0, rx1, ry1)) continue;
    if (p > 0) {
      att.screen(-36, y, ax, ay);
      att.screen(36, y, bx, by);
      line(ax, ay, bx, by, ink, 22);
    } else {
      for (float x = -36; x < 36; x += 9) {
        att.screen(x, y, ax, ay);
        att.screen(fminf(x + 5, 36), y, bx, by);
        line(ax, ay, bx, by, ink, 22);
      }
    }
    const char* number = fmt("%d", abs(p));
    for (int side = -1; side <= 1; side += 2) {
      att.screen(side * 48, y, ax, ay);
      if (ax > 310 && ax < 490 && ay > 106 && ay < 306)
        textMid(b12, int(lroundf(ax)), int(lroundf(ay)), number, ink, Centre, 0, 26);
    }
  }
}
// The sky pointer: on the roll scale's circle, always toward the sky. `over`: drawn again over the alert
// banner, ringed in the night's colour, for when it is upside down and the banner sits where it points.
void drawSkyPointer(float bank, bool over) {
  constexpr float radius = 100;
  float a = -bank * 0.0174532925f, s = sinf(a), c = cosf(a);
  auto at = [&](float x, float y, float* o) {
    o[0] = CX + x * c - y * s;
    o[1] = CY + x * s + y * c;
  };
  float pointer[6];
  if (over) {
    at(0, -radius - 1.5f, pointer);
    at(8, -radius + 14.5f, pointer + 2);
    at(-8, -radius + 14.5f, pointer + 4);
    polygon(pointer, 3, night, 26);
  }
  at(0, -radius + 2.5f, pointer);
  at(5, -radius + 11.5f, pointer + 2);
  at(-5, -radius + 11.5f, pointer + 4);
  polygon(pointer, 3, ink);
}
void drawRollScale(float bank, bool slipValid, float slipDeg) {
  constexpr float radius = 100;
  if (!rowsVisible(CY - 114, CY + 114)) return;  // The pointer can be anywhere on the circle.
  if (rowsVisible(CY - 112, CY - 46)) {
    // The scale itself never moves: its points are worked out once.
    constexpr int arcSteps = 30, tickCount = 10;
    static const int8_t ticks[tickCount] = {-60, -45, -30, -20, -10, 10, 20, 30, 45, 60};
    static float arcAt[arcSteps + 1][2], tickAt[tickCount][4];
    static bool ready = false;
    if (!ready) {
      for (int i = 0; i <= arcSteps; i++) {
        float a = (-60 + 120.f * i / arcSteps) * 0.0174532925f;
        arcAt[i][0] = CX + radius * sinf(a);
        arcAt[i][1] = CY - radius * cosf(a);
      }
      for (int i = 0; i < tickCount; i++) {
        float a = ticks[i] * 0.0174532925f, s = sinf(a), c = cosf(a), outer = radius + (abs(ticks[i]) % 30 ? 5 : 9);
        tickAt[i][0] = CX + radius * s;
        tickAt[i][1] = CY - radius * c;
        tickAt[i][2] = CX + outer * s;
        tickAt[i][3] = CY - outer * c;
      }
      ready = true;
    }
    for (int i = 0; i < arcSteps; i++) stroke(arcAt[i][0], arcAt[i][1], arcAt[i + 1][0], arcAt[i + 1][1], .65f, ink, 25);
    for (const auto& t : tickAt) stroke(t[0], t[1], t[2], t[3], .65f, ink, 25);
    const float index[] = {CX, CY - radius - 1.f, CX - 4.5f, CY - radius - 9.f, CX + 4.5f, CY - radius - 9.f};
    outline(index, 3, ink, 25);
  }
  // The sky pointer stays under the zenith; the slip brick rides below it.
  float a = -bank * 0.0174532925f, s = sinf(a), c = cosf(a);
  auto turn = [&](float x, float y, float& ox, float& oy) {
    ox = CX + x * c - y * s;
    oy = CY + x * s + y * c;
  };
  drawSkyPointer(bank, false);
  if (!slipValid) return;
  float shift = fmaxf(-14, fminf(14, slipDeg * 1.6f)), brick[8];
  turn(shift - 6, -radius + 14, brick[0], brick[1]);
  turn(shift + 6, -radius + 14, brick[2], brick[3]);
  turn(shift + 6, -radius + 17, brick[4], brick[5]);
  turn(shift - 6, -radius + 17, brick[6], brick[7]);
  polygon(brick, 4, ink);
}
// This aircraft: two slim gold wings, drawn like the path marker (a line with a dark halo and round
// ends), each turning down toward the middle, and a gold dot between them for the nose: the point
// that is put on the horizon, on a pitch line or in the director's box when there is no path marker
// to fly there. It is small enough to sit inside the marker's ring when the two agree.
constexpr float wingOut = 78, wingIn = 34, wingTip = 27, wingDrop = 7, noseDot = 2.4f;
void drawAircraftSymbol() {
  if (!rowsVisible(CY - 5, CY + int(wingDrop) + 4)) return;
  for (int pass = 0; pass < 2; pass++) {
    float hw = pass ? 1.2f : 2.7f;
    uint16_t c = pass ? gold : night;
    unsigned a = pass ? opaque : 19;
    for (int sd = -1; sd <= 1; sd += 2) {
      stroke(CX + sd * wingOut, CY, CX + sd * wingIn, CY, hw, c, a);
      stroke(CX + sd * wingIn, CY, CX + sd * wingTip, CY + wingDrop, hw, c, a);
    }
  }
}
// The nose, last: over the path marker, whose fin crosses it a few degrees nose-up.
void drawNoseDot() {
  if (!rowsVisible(CY - 5, CY + 5)) return;
  circle(CX, CY, noseDot + 1.5f, night, 19);
  circle(CX, CY, noseDot, gold);
}
// Pitch and bank as small quiet figures, only while the aircraft is not straight and level: the bank
// under the roll pointer, the pitch off the right wing. In past 5 degrees, out under 3 (pitch 4); they
// fade, and a figure changes only once the angle has moved 0.8 degrees, so bumps don't flicker it.
struct AttitudeFigures {
  struct One {
    bool on = false;
    float lit = 0;
    int value = 0;
  } bank, pitch;
  void step(const Shown& s, float dt) {
    auto one = [&](One& o, bool known, float v, float in, float out) {
      o.on = known && fabsf(v) > (o.on ? out : in);
      if (o.on && (o.lit <= 0 || fabsf(v - o.value) > .8f)) o.value = int(lroundf(v));
      o.lit = fmaxf(0, fminf(1, o.lit + (o.on ? dt : -dt) / .4f));
    };
    one(bank, s.att, s.bank, 5, 3);
    one(pitch, s.att, s.pitch, 5, 4);
  }
};
AttitudeFigures attitudeFigures;
void drawAttitudeFigures(float bankNow) {
  auto quiet = [](int x, int y, const char* words, Align align, float a) {
    textMid(b13, x + 1, y + 1, words, night, align, 0, unsigned(a * 16));
    textMid(b13, x, y, words, ink, align, 0, unsigned(a * 25));
  };
  const AttitudeFigures& f = attitudeFigures;
  if (f.bank.lit > 0) {
    float r = 74, a = bankNow * 0.0174532925f;
    int x = int(lroundf(CX - r * sinf(a))), y = int(lroundf(CY - r * cosf(a)));
    // Not on the director's box, the thing to fly, which an escape's climb can bring up under the pointer.
    const char* words = fmt("%d" DEG, abs(f.bank.value));
    int bx, by, half, w = textWidth(b13, words) / 2 + 2;
    bool onBox = boxUpset() < .5f && directorBoxAt(bx, by, half) && abs(x - bx) < w + half + 4 && abs(y - by) < 10 + half + 4;
    if (!onBox && rowsVisible(y - 8, y + 8)) quiet(x, y, words, Centre, smoothStep(f.bank.lit));
  }
  if (f.pitch.lit > 0 && rowsVisible(CY - 8, CY + 8)) {
    int v = f.pitch.value, x = int(CX + wingOut + 9), bx, by, half;
    const char* words = fmt("%s%d" DEG, v > 0 ? "+" : v < 0 ? MINUS : "", abs(v));
    int w = textWidth(b13, words);
    bool onBox = boxUpset() < .5f && directorBoxAt(bx, by, half) && x - 2 < bx + half + 4 && x + w + 2 > bx - half - 4 && abs(CY - by) < 10 + half + 4;
    if (!onBox) quiet(x, CY, words, Left, smoothStep(f.pitch.lit));
  }
}
// Flight path marker: where the aircraft is going, against the horizon. It sits off the
// nose by the drift when the compass can show that. Where it is this frame, for the alert banner to
// keep clear of (alertTop); NAN when it is not drawn.
float pathMarkerX = NAN, pathMarkerY = NAN;
// Placed before anything is drawn, as the banner's place (alertTop) is found from it and the ladder keeps
// clear of the banner.
void placePathMarker(const Attitude& att, float gsKt, float vsFpm, float drift) {
  float angle = atanf(vsFpm / (gsKt * 101.269f)) * 57.2957795f;
  float side = isfinite(drift) ? focal * tanf(fmaxf(-25, fminf(25, drift)) * 0.0174532925f) : 0;
  att.screen(side, -angle * PPD, pathMarkerX, pathMarkerY);
}
void drawPathMarker() {
  float x = pathMarkerX, y = pathMarkerY;
  uint16_t c = director.on ? mix(ink, good, unsigned(lroundf(boxLit() * .5f * opaque))) : ink;
  // A dark surround wide enough to part it from the horizon line: in still air and level flight it
  // lies on that line, between the wings, white on white, and was not seen at all.
  constexpr float ring = 7, wing = 18, halo = 3, line = 1.15f;
  constexpr unsigned dark = 27;
  circle(x, y, ring, night, dark, halo);
  stroke(x - wing, y, x - ring - 1, y, halo, night, dark);
  stroke(x + ring + 1, y, x + wing, y, halo, night, dark);
  stroke(x, y - ring - 1, x, y - ring - 7, halo, night, dark);
  circle(x, y, ring, c, opaque, line);
  stroke(x - wing, y, x - ring - 1, y, line, c);
  stroke(x + ring + 1, y, x + wing, y, line, c);
  stroke(x, y - ring - 1, x, y - ring - 7, line, c);
}
// ---- Tapes ----------------------------------------------------------------------------------
inline void tickH(int x, int w, float y, uint16_t c, unsigned a) {
  int yi = int(floorf(y));
  float f = y - yi;
  span(x, x + w, yi, c, cover(1 - f, a));
  span(x, x + w, yi + 1, c, cover(f, a));
}
inline void tickV(float x, int y, int h, uint16_t c, unsigned a) {
  int xi = int(floorf(x));
  float f = x - xi;
  fill(xi, y, 1, h, c, cover(1 - f, a));
  fill(xi + 1, y, 1, h, c, cover(f, a));
}
// Fades a mark toward the edges of a window.
inline unsigned fade(float at, float lo, float hi, float band, unsigned a) {
  float edge = fminf(at - lo, hi - at);
  return edge <= 0 ? 0 : edge >= band ? a : unsigned(a * edge / band);
}
inline bool waitingWord(const char* word) {
  return !strcmp(word, "WAIT") || !strcmp(word, "LINKING") || !strcmp(word, "NO POD") || !strcmp(word, "NO SENSOR") ||
         !strcmp(word, "SEEK POD");
}
constexpr int tapeTop = 34, tapeHeight = 284;
constexpr int labelInset = 8;  // A figure is gone before the edge of its window would cut it.
// A source that is still being found: a short light runs down the instrument's rail.
void acquiring(int x, uint32_t now) {
  constexpr int length = 44;
  int head = tapeTop + int((now / 5) % unsigned(tapeHeight + length));
  Clip window(x, tapeTop, 2, tapeHeight);
  for (int i = 0; i < length; i++) {
    int y = head - i;
    if (y >= clipT && y < clipB) span(x, x + 2, y, ice, unsigned((length - i) * 22 / length));
  }
}
// The speed tape's references beyond best glide, each shown only when it is the speed that matters
// now, fading in and out: VR and VY for the take-off and the climb after it, VREF on an approach.
struct SpeedRefs {
  float rotate, climb, approach;  // How much of each is shown, 0 to 1.
  uint32_t steppedAt, departingAt, approachingAt;
};
SpeedRefs speedRefs{};
void stepSpeedRefs(const Shown& s, uint32_t now);  // Below, with the nearest aerodrome.
void drawLoad(const Shown& s);  // Below, with the wind.
void drawSpeedTrend(const Shown& s);  // Below.
// The targets' heads, in one row across the top (drawHeads, below).
void drawSpeedHead();
void drawAltitudeHead();
// A convex outline grown outward by `by` pixels, each corner mitred: for the rings around a value box.
inline void grown(const float* xy, int n, float by, float* out) {
  float cx = 0, cy = 0;
  for (int i = 0; i < n; i++) cx += xy[2 * i], cy += xy[2 * i + 1];
  cx /= n, cy /= n;
  auto normal = [&](int a, int b, float& nx, float& ny) {
    float dx = xy[2 * b] - xy[2 * a], dy = xy[2 * b + 1] - xy[2 * a + 1], l = sqrtf(dx * dx + dy * dy);
    nx = l > 0 ? dy / l : 0, ny = l > 0 ? -dx / l : 0;
    if (nx * ((xy[2 * a] + xy[2 * b]) / 2 - cx) + ny * ((xy[2 * a + 1] + xy[2 * b + 1]) / 2 - cy) < 0) nx = -nx, ny = -ny;
  };
  for (int i = 0; i < n; i++) {
    float ax, ay, bx, by2;
    normal((i + n - 1) % n, i, ax, ay);
    normal(i, (i + 1) % n, bx, by2);
    float k = 1 + ax * bx + ay * by2;
    k = k > .2f ? by / k : by / .2f;
    out[2 * i] = xy[2 * i] + (ax + bx) * k;
    out[2 * i + 1] = xy[2 * i + 1] + (ay + by2) * k;
  }
}
// A target held (HeldCue, GuidanceCue.h): the value box of its instrument edged in green, a line twice as
// heavy; won, it settles in with a soft ring that fades in a second; all three won together, one wider bloom
// on the three boxes at once. The figures stay white, to be read.
constexpr int boxPoints = 7;
inline void heldEdge(const float* box, int axis) {
  float lit = targetsHeld.lit[axis];
  if (lit > .01f) {
    float inner[2 * boxPoints];
    grown(box, boxPoints, -1, inner);
    outline(box, boxPoints, good, unsigned(lit * 26));
    outline(inner, boxPoints, good, unsigned(lit * 12));
  }
  float settle = targetsHeld.settling(axis, frameNow), bloom = targetsHeld.bloom(frameNow);
  float ring = fmaxf(settle * .75f, bloom);
  if (ring < .03f) return;
  float out[2 * boxPoints];
  for (int k = 1; k <= (bloom > settle * .75f ? 3 : 2); k++) {
    grown(box, boxPoints, 2.f * k, out);
    outline(out, boxPoints, good, unsigned(ring * (k == 1 ? 22 : k == 2 ? 11 : 5)));
  }
}
// A bug on a tape's scale edge, notched toward the scale: the altitude's on the left edge of its tape
// (`toward` 1), the speed's on the right edge of its own (-1). In two convex halves.
inline void tapeBug(float edge, float y, int toward, uint16_t c, unsigned a) {
  float e = edge, in = edge + 7 * toward, notch = edge + 5 * toward;
  const float upper[] = {e, y - 9, in, y - 9, in, y - 4, notch, y, e, y};
  const float lower[] = {e, y + 9, in, y + 9, in, y + 4, notch, y, e, y};
  polygon(upper, 5, c, a);
  polygon(lower, 5, c, a);
}
void drawSpeedTape(const Shown& s) {
  constexpr int x = speedSheet.x, w = speedSheet.w;
  sheet(speedSheet);
  drawSpeedHead();
  const char* word = iasState;
  // A word at the foot of the tape (IAS DISAGREE, or the outside air's stand-in): the scale stops above it,
  // as the altitude tape's does for CABIN STATIC.
  bool footWord = s.ias && (alerts.iasDisagree || (s.tas && airTempStandIn));
  const int scaleH = footWord ? 297 - tapeTop : tapeHeight;
  if (s.ias) {
    Clip window(x, tapeTop, w, scaleH);
    float v = fmaxf(0, s.iasShownKt);
    for (int k = int(ceilf((v - 50) / 5)) * 5; k <= v + 50; k += 5) {
      if (k < 0) continue;
      float y = CY - (k - v) * 3;
      unsigned a = fade(y, tapeTop, tapeTop + scaleH, 28, opaque);
      if (fabsf(y - CY) > 23) tickH(x + w - 8 - (k % 10 ? 6 : 11), k % 10 ? 6 : 11, y, ink, a * 22 / 32);
      if (k % 10 == 0 && fabsf(y - CY) > 30 && rowsVisible(int(y) - 10, int(y) + 11))
        textMid(b15, x + w - 26, int(lroundf(y)), fmt("%d", k), ink, Right, 0,
                fade(y, tapeTop + labelInset, tapeTop + scaleH - labelInset, 24, 24));
    }
    auto band = [&](float lo, float hi, uint16_t c) {
      int top = int(lroundf(CY - (hi - v) * 3)), bottom = int(lroundf(CY - (lo - v) * 3));
      if (top < tapeTop) top = tapeTop;
      if (bottom > tapeTop + scaleH) bottom = tapeTop + scaleH;
      if (bottom > top) rounded(x + w - 4, top, 3, bottom - top, 1, c);
    };
    band(aircraft.stallKt, aircraft.cautionKt, good);
    band(aircraft.cautionKt, aircraft.neverExceedKt, amber);
    band(aircraft.neverExceedKt, aircraft.neverExceedKt + 120, danger);
    // The white arc, flaps fully out, inside the green as on the instrument it stands for.
    {
      int top = int(lroundf(CY - (aircraft.flapsLimitKt - v) * 3)), bottom = int(lroundf(CY - (aircraft.flapsStallKt - v) * 3));
      if (top < tapeTop) top = tapeTop;
      if (bottom > tapeTop + scaleH) bottom = tapeTop + scaleH;
      if (bottom > top) rounded(x + w - 8, top, 3, bottom - top, 1, white, 26);
    }
    // References: a gold letter and a tick toward the scale. Not under the value box, and not cut
    // by the window's edge.
    auto reference = [&](float kt, const char* name, float shown) {
      float y = CY - (kt - v) * 3;
      if (shown < .02f || fabsf(y - CY) <= 26 || y <= tapeTop + 12 || y >= tapeTop + scaleH - 12) return;
      if (!rowsVisible(int(y) - 8, int(y) + 9)) return;
      unsigned a = unsigned(shown * opaque);
      int end = textMid(b12, x + 12, int(lroundf(y)), name, gold, Left, 0, a);
      int from = end + 3, to = x + 36;
      tickH(from, to - from > 6 ? to - from : 6, y, gold, a * 26 / 32);
    };
    reference(aircraft.rotateKt, "R", speedRefs.rotate);
    reference(aircraft.vyKt, "Y", speedRefs.climb);
    reference(aircraft.approachKt, "REF", speedRefs.approach);
    // Best glide, the speed to hold with the engine out, always.
    reference(aircraft.glideKt, "G", 1);
    // The bugs, held at the tape's end when off the scale. The director's own speed (FLC with none selected,
    // a glide, an escape's climb) in magenta, only where it is not the selected one; over it the selected
    // speed in ice, green once held. No box around either: corners and frames mean only the director's box.
    auto bugAt = [&](float kt) { return fmaxf(tapeTop + 10, fminf(tapeTop + scaleH - 10, CY - (kt - v) * 3)); };
    bool own = director.on && isfinite(director.speedTarget) &&
               !(director.speedSet() && fabsf(director.speedTarget - director.selectedSpeed) < .5f);
    if (own) {
      float y = bugAt(director.speedTarget);
      // Gone with the box in a recovery (ALR-115), as the director's notches are.
      if (rowsVisible(int(y) - 10, int(y) + 11))
        tapeBug(x + w - 1.f, y, -1, directorInk(), unsigned(guidance.presence * (1 - boxUpset()) * opaque));
    }
    if (director.speedSet()) {
      float y = bugAt(director.selectedSpeed);
      if (rowsVisible(int(y) - 10, int(y) + 11)) tapeBug(x + w - 1.f, y, -1, mix(ice, good, unsigned(guidance.speed.lit * opaque)), opaque);
    }
  } else if (waitingWord(word))
    acquiring(x + w - 4, frameNow);
  const float box[] = {15, 156.75f, 82, 156.75f, 96, 176, 82, 195.25f, 15, 195.25f, 13.75f, 194, 13.75f, 158};
  if (rowsVisible(148, 220)) {  // The value box and, without a value, the reason under it.
    polygon(box, 7, rgb(0x03060B));
    outline(box, 7, ink, 20);
    if (unsigned lit = glow(speedArrival, frameNow)) outline(box, 7, ice, lit);
    heldEdge(box, HeldCue::Speed);
    if (s.ias)
      textMid(k29, 48, CY, fmt("%ld", lroundf(fmaxf(0, s.iasShownKt))),
              alerts.iasDisagree                       ? amber
              : s.iasShownKt >= aircraft.neverExceedKt ? danger
                                                  : ink,
              Centre);
    else {
      textMid(k26, 48, CY, DASH " " DASH, faint, Centre);
      label(x + w / 2, 216, word, waitingWord(word) ? dim : amber, Centre);
    }
  }
  // The airspeed out from what the GPS and the wind make (PanelAlerts.h): flagged for as long as it is.
  if (s.ias && alerts.iasDisagree) label(x + w / 2, 312, "IAS DISAGREE", amber, Centre, 1);
  // The SHT41 gone: the true airspeed below takes its temperature from a stand-in (AirTempFeed, Ahrs.h).
  else if (footWord) label(x + w / 2, 312, airTempStandIn, amber, Centre, 1);
  rule(x + 10, x + w - 10, 318);
  label(x + 12, 336, "TAS");
  text(k17, x + w - 12, 337, s.tas ? fmt("%ld", lroundf(s.tasKt)) : DASH " " DASH, s.tas ? ink : faint, Right);
  label(x + 12, 360, "GS");
  text(k17, x + w - 12, 361, s.gs ? fmt("%ld", lroundf(s.gsKt)) : DASH " " DASH, s.gs ? ink : faint, Right);
  drawSpeedTrend(s);
  drawLoad(s);
}
// The altitude tape has the column between its head and its foot: the selected altitude in the head, as the
// speed tape's has the selected speed, and the altimeter setting at the foot, opposite the speed tape's true
// airspeed. The vertical speed floats beside the reading (drawVerticalSpeed).
// The setting GPS altitude suggests, when it says the setting is off: a pill over the foot of the tape.
inline int baroHintY(bool footWord) { return footWord ? 272 : 292; }
void drawVerticalSpeed(const Shown& s);  // Below.
void drawAltitudeTape(const Shown& s) {
  constexpr int x = 696, w = 96;
  sheet(altitudeSheet);
  drawAltitudeHead();
  // GPS altitude says the setting is off (CHECK ALTIMETER): the setting at the foot in ice, and over it the
  // setting GPS suggests. A tap on either opens the altimeter card, where one more tap takes it; having the
  // card open counts as seen, and the hint goes.
  bool suggest = gpsAltitudeCheck.advising() && gpsAltitudeCheck.suggested;
  // Not the static port: the cabin sensor is standing in, and says so at the foot of the tape. Or the
  // two static sensors disagree, and the altitude above may be wrong.
  // The pod's port found stuck (StaticVote): the cabin's reading is the one shown, and the tape says so.
  bool cabinStatic = altitudeSource == AltitudeSource::Cabin && (altitudeStandIn || staticVote.podStuck);
  bool disagree = staticNotice.showing && !staticVote.podStuck;
  bool footWord = cabinStatic || disagree;
  int bottom = suggest ? baroHintY(footWord) - 3 : footWord ? 297 : tapeTop + tapeHeight;
  int height = bottom - tapeTop;
  if (s.alt) {
    Clip window(x, tapeTop, w, height);
    for (int a = int(ceilf((s.altFt - 560) / 50)) * 50; a <= s.altFt + 500; a += 50) {
      float y = CY - (a - s.altFt) * .3f;
      bool hundred = ((a % 100) + 100) % 100 == 0;
      unsigned alpha = fade(y, tapeTop, bottom, 28, opaque);
      if (fabsf(y - CY) > 23) tickH(x + 8, hundred ? 11 : 6, y, ink, alpha * 22 / 32);
      if (hundred && fabsf(y - CY) > 30 && rowsVisible(int(y) - 10, int(y) + 11))
        textMid(b15, x + 26, int(lroundf(y)), fmt("%s%d", a < 0 ? MINUS : "", abs(a)), ink, Left, 0,
                fade(y, tapeTop + labelInset, bottom - labelInset, 24, 24));
    }
    // Where the altitude will be in six seconds at this vertical speed.
    if (s.vs) {
      int trend = int(lroundf(fmaxf(-120, fminf(120, s.vsFpm * .03f))));
      if (abs(trend) > 1) fill(x + 2, trend > 0 ? CY - trend : CY, 3, abs(trend), ink, 28);
    }
    if (director.on) {
      // The rate the bars are flying for: a magenta notch on the trend's scale. Put the trend's
      // end in it. It fills while the trend is there. Gone with the box in a recovery (ALR-115).
      float want = director.rateTarget, show = fmaxf(0, fminf(1, (fabsf(want) - 60) / 80)) * guidance.presence * (1 - boxUpset());
      if (show > 0) {
        int y = int(lroundf(CY - fmaxf(-120, fminf(120, want * .03f))));
        if (rowsVisible(y - 6, y + 7)) {
          unsigned a = unsigned(show * opaque);
          uint16_t c = directorInk();
          if (s.vs && fabsf(s.vsFpm - want) < 90) rounded(x + 1, y - 4, 7, 8, 2, c, a * 17 / 32);
          fill(x + 1, y - 6, 9, 2, c, a);
          fill(x + 8, y - 6, 2, 4, c, a);
          fill(x + 1, y + 4, 9, 2, c, a);
          fill(x + 8, y + 2, 2, 4, c, a);
        }
      }
    }
    // The selected altitude, held at the end of the tape when it is off the scale; green once
    // captured. No box around it: corners and frames mean only the director's box.
    if (director.verticalSet() && director.vertical != FlightDirector::Glide) {
      float off = director.selectedAltitude - s.altFt;
      float y = fmaxf(tapeTop + 10, fminf(bottom - 10, CY - off * .3f));
      if (rowsVisible(int(y) - 10, int(y) + 11))
        tapeBug(x + 1.f, y, 1, mix(ice, good, unsigned(guidance.altitude.lit * opaque)), unsigned(guidance.presence * opaque));
    }
  } else if (booting)
    acquiring(x + 2, frameNow);
  const float box[] = {785, 156.75f, 718, 156.75f, 704, 176, 718, 195.25f, 785, 195.25f, 786.25f, 194, 786.25f, 158};
  if (rowsVisible(148, 220)) {  // The value box and, without a value, the reason under it.
    polygon(box, 7, rgb(0x03060B));
    outline(box, 7, ink, 20);
    if (unsigned lit = glow(altitudeArrival, frameNow)) outline(box, 7, ice, lit);
    heldEdge(box, HeldCue::Altitude);
    if (s.alt) {
      long rounded10 = lroundf(s.altFt / 10) * 10, whole = labs(rounded10);
      const char* hi = fmt("%s%ld", rounded10 < 0 ? MINUS : "", whole / 100);
      const char* lo = fmt("%02ld", whole % 100);
      int width = textWidth(k26, hi) + textWidth(k19, lo), base = CY + (k26.cap + 1) / 2;
      int next = text(k26, 752 - width / 2, base, hi, ink);
      text(k19, next, base, lo, ink);
    } else {
      textMid(k26, 752, CY, DASH " " DASH, faint, Centre);
      label(x + w / 2, 216, booting ? "WAIT" : "INOP", booting ? dim : amber, Centre);
    }
  }
  if (suggest && rowsVisible(baroHintY(footWord), baroHintY(footWord) + 22)) {
    int k = gpsAltitudeCheck.suggested, y = baroHintY(footWord);
    glass::box(x + 6, y, w - 12, 22, rgb(0x0A1A24));
    glass::box(x + 6, y, w - 12, 22, ice, 20, 1);
    int pill = textWidth(b12, "GPS", 1.3f) + 6 + textWidth(k14, fmt("%d.%02d", k / 100, k % 100));
    int next = label(x + (w - pill) / 2, y + 15, "GPS", ice);
    textMid(k14, next + 6, y + 11, fmt("%d.%02d", k / 100, k % 100), ice);
  }
  if (disagree)
    label(x + w / 2, 312, "ALT DISAGREE", amber, Centre, 1);
  else if (cabinStatic)
    label(x + w / 2, 312, "CABIN STATIC", amber, Centre, 1);
  rule(x + 10, x + w - 10, 318);
  // The altimeter setting, at the foot: where the vertical speed was, opposite the true airspeed.
  if (rowsVisible(320, 346)) {
    const char* baro = fmt("%d.%02d", baroSetting / 100, baroSetting % 100);
    int total = textWidth(k17, baro) + 5 + textWidth(b12, "IN", 1.3f), left = x + (w - total) / 2;
    int end = text(k17, left, 337, baro, suggest ? ice : ink);
    label(end + 5, 337, "IN", suggest ? ice : dim);
  }
  drawVerticalSpeed(s);
}

// The vertical speed, beside the altitude's reading over the outside view: a small dark pill that floats
// against the tape, the rate signed in feet a minute, + up and minus down, with an arrowhead the way it goes. Level,
// it rests at a quiet 0. Amber while a terrain alert is up: the rate is then part of the warning.
// A trend's pill: dark glass, an arrowhead the way it goes, the signed figure and its unit. `lead` more glass on
// its left, for what goes before the arrowhead.
void trendPill(int x, long value, const char* unit, uint16_t c, int lead = 0) {
  constexpr int y = CY - vsPillH / 2;
  int w = 10 + 14 + textWidth(k17, fmt("%s%ld", value >= 0 ? "+" : MINUS, labs(value))) + 4 + textWidth(b12, unit, 1.3f) + 9;
  rounded(x - lead, y, w + lead, vsPillH, 5, rgb(0x03060B), 24);
  rounded(x - lead, y, w + lead, vsPillH, 5, white, 5, 1);
  int cx = x + 10;
  float t = cx + 4.5f, base = CY + (value > 0 ? 3.f : -3.f), tip = CY + (value > 0 ? -4.f : 4.f);
  const float head[] = {t - 5, base, t + 5, base, t, tip};
  polygon(head, 3, c);
  int end = textMid(k17, cx + 14, CY, fmt("%s%ld", value >= 0 ? "+" : MINUS, labs(value)), c);
  textMid(b12, end + 4, CY + 1, unit, dim, Left, 1.3f);
}
void drawVerticalSpeed(const Shown& s) {
  if (!s.vsPill || !rowsVisible(CY - vsPillH / 2, CY + vsPillH / 2)) return;
  long rate = vsShownRate(s);
  int x = vsPillRight - vsPillWidth(rate), lead = vsTimeWidth(rate);
  trendPill(x, rate, "FPM", alerts.terrain != PanelAlerts::Clear ? amber : ink, lead);
  if (!lead) return;
  // The time to the selected altitude, before the rate (vsTimeWidth): its slot from the pill's left edge, the
  // hairline after it.
  float p = altitudeToGo.presence;
  int slot = vsTimeSlot(), left = x - lead + 9;
  fill(left + slot + 7, CY - 6, 1, 12, ink, unsigned(p * 7));
  textMid(k14, left + slot / 2, CY, clockText(float(altitudeToGo.shown)), ice, Centre, 0, unsigned(p * p * opaque));
}
// The airspeed's trend: a bar from the pointer's tip to where the speed will be in six seconds, on the speed
// tape's scale, right of its coloured ranges (a G1000's trend vector), shown only once that is 5 kt or more
// away (SpeedTrend). The altitude tape's trend bar is its twin, in ink as it is. Amber when it heads under
// 1.2 times the stall or over never-exceed. Composed once, for the tape and the phone (PhoneLink.h).
struct SpeedTrendBar {
  bool shown;
  float kt;   // Where the speed will be in six seconds, less where it is.
  Tint tint;
};
inline SpeedTrendBar speedTrendBar(const Shown& s) {
  SpeedTrendBar t{s.ias && s.iasPill && lroundf(s.iasTrendKt) != 0, s.iasTrendKt, tint::Ink};
  float will = s.iasShownKt + s.iasTrendKt;
  if (t.shown && ((t.kt < 0 && will < aircraft.stallKt * 1.2f) || (t.kt > 0 && will > aircraft.neverExceedKt))) t.tint = tint::Amber;
  return t;
}
void drawSpeedTrend(const Shown& s) {
  const SpeedTrendBar t = speedTrendBar(s);
  if (!t.shown) return;
  int length = int(lroundf(fmaxf(-120, fminf(120, t.kt * 3))));  // 3 px a knot, as the tape.
  int top = length > 0 ? CY - length : CY;
  if (!rowsVisible(top, top + abs(length))) return;
  // Over the outside view, not the tape's glass: a dark edge each side keeps it read over a bright sky.
  fill(speedSheet.x + speedSheet.w - 1, top, 5, abs(length), night, 14);
  fill(speedSheet.x + speedSheet.w, top, 3, abs(length), t.tint, 28);
}

// ---- Heading strip --------------------------------------------------------------------------
// The strip runs between the columns. At each end a head's width is kept for the figures' fade: at the
// left the HDG head (drawHeads), at the right the same width, so the scale stands in the middle. The ticks
// run on under the head's row. A mark is drawn out to `stripReach` degrees either side.
constexpr int stripLeft = 112, stripRight = 688, headW = 96;
constexpr float stripReach = 25;
// A mark on the strip `offset` degrees right of the nose. Past the reach it becomes an arrow at
// the end, pointing the way to turn.
inline void stripBug(float offset, uint16_t c) {
  bool pegged = fabsf(offset) > stripReach;
  float x = CX + fmaxf(-stripReach, fminf(stripReach, offset)) * HPD;
  if (pegged) {
    float d = offset > 0 ? 1 : -1;
    const float arrow[] = {x + 6 * d, 31, x - 3 * d, 26, x - 3 * d, 36};
    polygon(arrow, 3, c);
  } else {
    const float l[] = {x - 7, 27, x - 3, 27, x, 32, x, 35, x - 7, 35};
    const float r[] = {x + 7, 27, x + 7, 35, x, 35, x, 32, x + 3, 27};
    polygon(l, 5, c);
    polygon(r, 5, c);
  }
}
// A rate of turn as pixels from the middle of the heading strip. Up to standard rate the bar
// ends where the nose will be in six seconds; past it a degree a second is a third as long, so
// a turn four times as fast still ends inside the strip.
inline float trueHeadingOf(const Shown& s);  // Below, with the chips.
void drawStripWind(const Shown& s);  // Below, with the wind: the whole wind's speed on the strip.
inline float turnPixels(float rate) {
  float size = fabsf(rate), p = size <= 3 ? size * 6 * HPD : 18 * HPD + (size - 3) * 2 * HPD;
  return copysignf(fminf(p, 262.f), rate);
}
void drawHeadingStrip(const Shown& s, const NavNow& n) {
  constexpr int left = stripLeft, right = stripRight;
  if (s.hdg) {
    Clip strip(left, 0, right - left, 58);
    for (int t = int(floorf((s.heading - 42) / 5)) * 5; t <= s.heading + 42; t += 5) {
      float x = CX + (t - s.heading) * HPD;
      bool ten = ((t % 10) + 10) % 10 == 0;
      tickV(x, ten ? 36 : 40, ten ? 9 : 5, ink, fade(x, left, right, 92, opaque) * 27 / 32);
      // The figures are gone before the heads at the ends.
      unsigned a = fade(x, left + headW, right - headW, 36, opaque);
      if (!ten || fabsf(x - CX) < 46 || !a) continue;
      int bearing = ((t % 360) + 360) % 360;
      const char* name = bearing == 0 ? "N" : bearing == 90 ? "E" : bearing == 180 ? "S" : bearing == 270 ? "W"
                         : fmt("%03d", bearing);
      textMid(b15, int(lroundf(x)), 14, name, ink, Centre, 0, bearing % 90 ? a * 23 / 32 : a);
    }
    // The trend and the rate come from the filtered turn (TurnCue): a held turn, not a rocked
    // wing. Both in ink: a rate of turn is not a limit. Only the standard rate's gate lights, green.
    const TurnCue& t = turnCue;
    // The rate itself, beside the heading box on the side away from the turn, where the bar never reaches: it
    // stays in one place, so it can be read while the bar moves. Beyond it, away from the box, the time to the
    // selected heading (headingToGo), in ice as the bug is. Where each goes, worked out first: the groove of
    // the standard rate's gate on that side parts under the time, so no line runs through its figures.
    const char* rateText = t.written ? fmt("%.1f", t.figure) : "";
    const char* timeText = t.written && headingToGo.presence > 0 ? clockText(float(headingToGo.shown)) : "";
    int rateWidth = textWidth(k14, rateText) + 2 + textWidth(b12, DEG "/s");
    int rateX = t.rate > 0 ? CX - 48 - rateWidth : CX + 48, timeWidth = textWidth(k14, timeText);
    // The time's place, as if the rate were its widest ("00.0"), so a rate going from 9.5 to 10 does not move it.
    int widest = textWidth(k14, "00.0") + 2 + textWidth(b12, DEG "/s"), rateRoom = rateWidth > widest ? rateWidth : widest;
    int timeX = t.rate > 0 ? CX - 48 - rateRoom - 12 - timeWidth : CX + 48 + rateRoom + 12;
    // Turning against the director, its notch is on the rate's side: the rate and the time step out past it.
    DirectorTurn against = directorTurn(s, t);
    if (t.written && against.show > 0 && (against.wanted > 0) != (t.rate > 0)) {
      int nx = int(lroundf(CX + turnPixels(against.wanted)));
      int shift = t.rate > 0 ? nx - 12 - (rateX + rateWidth) : nx + 12 - rateX;
      if (t.rate > 0 ? shift < 0 : shift > 0) rateX += shift, timeX += shift;
    }
    // Standard rate on each side: a gate from 2.5 to 3.5 degrees a second. Reaching it on the
    // side of the turn fills it green with a glow that blooms, then settles.
    for (int side = -1; side <= 1; side += 2) {
      int a = int(lroundf(CX + turnPixels(side * 2.5f))), b = int(lroundf(CX + turnPixels(side * 3.5f)));
      int l = a < b ? a : b, r = a < b ? b : a;
      float lit = (t.rate > 0) == (side > 0) ? t.standardLit * t.presence : 0;
      // Unlit, a faint groove under the bar's path; lit, a capsule of light around it.
      uint16_t groove = mix(dim, good, unsigned(lit * opaque));
      unsigned grooveAlpha = 12 + unsigned(lit * 20);
      int cutL = timeX - 4, cutR = timeX + timeWidth + 4;
      if (timeWidth && cutL < r && cutR > l) {  // What is left either side, unless too short to read as the gate.
        if (cutL - l >= 10) fill(l, 55, cutL - l, 2, groove, grooveAlpha);
        if (r - cutR >= 10) fill(cutR, 55, r - cutR, 2, groove, grooveAlpha);
      } else
        fill(l, 55, r - l, 2, groove, grooveAlpha);
      if (lit > 0) {
        float bloom = .4f + .6f * expf(-float(frameNow - t.standardAt) / 380);
        box(l - 7, 42, r - l + 14, 17, good, unsigned(lit * bloom * 7));
        rounded(l, 47, r - l, 7, 3, good, unsigned(lit * (.12f + .7f * bloom) * opaque));
      }
    }
    // Turning away from the ground ahead, the selected heading is not where the director goes: its bug and
    // the corridor to it are left out, and the bug is the reversed heading's, in red.
    bool turningAway = director.escaping() && director.escape == FlightDirector::EscapeTurn;
    if (director.on && director.lateral == FlightDirector::Heading && !turningAway) {
      // The turn still to go: a faint ice corridor from the nose to the bug, gone once there.
      float err = remainderf(director.selectedHeading - s.heading, 360);
      float strength = guidance.presence * (1 - guidance.heading.lit);
      if (fabsf(err) > 3 && strength > 0) {
        int xe = int(lroundf(CX + fmaxf(-stripReach, fminf(stripReach, err)) * HPD)), d = xe > CX ? 1 : -1, length = abs(xe - CX);
        for (int i = 0; i < length; i += 4)
          fill(d > 0 ? CX + i : CX - i - 4, 45, 4, 2, ice, unsigned(strength * 18 * i / length));
      }
    }
    // The director's turn: a magenta notch on the trend's scale. Fly the trend bar's end into it.
    // What it asks for is worked out in one place (directorTurn), for this strip and the phone.
    DirectorTurn asked = directorTurn(s, t);
    if (asked.show > 0) {
      int x = int(lroundf(CX + turnPixels(asked.wanted)));
      unsigned a = unsigned(asked.show * opaque);
      uint16_t c = directorInk();
      if (asked.met) rounded(x - 5, 45, 10, 11, 2, c, a * 17 / 32);
      fill(x - 6, 44, 4, 2, c, a);
      fill(x - 6, 44, 2, 13, c, a);
      fill(x - 6, 55, 4, 2, c, a);
      fill(x + 2, 44, 4, 2, c, a);
      fill(x + 4, 44, 2, 13, c, a);
      fill(x + 2, 55, 4, 2, c, a);
    }
    if (t.presence > 0) {
      float p = turnPixels(t.rate);
      int trend = int(lroundf(p));
      unsigned a = unsigned(t.presence * opaque);
      if (abs(trend) > 3) {
        fill(trend > 0 ? CX : CX + trend, 49, abs(trend), 3, ink, a);
        if (fabsf(t.rate) > 12.2f) {  // Off the scale: the end becomes an arrowhead.
          float x = CX + p, d = p > 0 ? 1 : -1;
          const float head[] = {x + 7 * d, 50.5f, x - 2 * d, 44.5f, x - 2 * d, 56.5f};
          polygon(head, 3, ink, a);
        } else  // The end, a little taller, to be read against the lit gate.
          fill(CX + trend - 1, 46, 3, 8, ink, a);
      }
    }
    // The rate and the time, where they were worked out above.
    if (t.written) {
      int end = textMid(k14, rateX, 51, rateText, ink);
      textMid(b12, end + 2, 51, DEG "/s", dim);
      float p = headingToGo.presence;
      if (timeWidth) textMid(k14, timeX, 51, timeText, ice, Left, 0, unsigned(p * p * opaque));
    }
    // The track over the ground: the path marker's twin, small, on the scale where the aircraft is going, so the
    // gap between it and the pointer is the drift. Only against a magnetic heading, as the marker is drawn only
    // from 20 kt: against a heading that is not the compass's the gap would mean nothing. Its figure is the
    // TRK head at the strip's right end (drawTrackHead).
    if (s.trk && s.headingMagnetic && !*s.hdgTag && s.gs && s.gsKt >= 20) {
      float drift = remainderf(s.track - trueHeadingOf(s), 360);
      if (fabsf(drift) <= stripReach) {
        float x = CX + drift * HPD, y = 40;
        unsigned a = fade(x, left, right, 92, opaque);
        // Drawn as the marker is (drawPathMarker), at half its size: a dark surround, then the line.
        constexpr float ring = 3.6f, wing = 9, fin = 4;
        for (int pass = 0; pass < 2; pass++) {
          float hw = pass ? .8f : 2.2f;
          uint16_t c = pass ? ink : night;
          unsigned pa = pass ? a : a * 24 / 32;
          circle(x, y, ring, c, pa, hw);
          stroke(x - wing, y, x - ring - .5f, y, hw, c, pa);
          stroke(x + ring + .5f, y, x + wing, y, hw, c, pa);
          stroke(x, y - ring - .5f, x, y - ring - fin, hw, c, pa);
        }
      }
    }
    drawStripWind(s);  // Under the bugs.
    // Selected heading in ice, green once captured; the waypoint in magenta.
    if (turningAway) {
      // Held at the strip's end on the side of the turn until the reversed heading comes onto the scale.
      float toGo = director.escapeToGo(s.heading);
      stripBug(toGo < 330 ? director.escapeSide * toGo : -director.escapeSide * (360 - toGo), escapeInk());
    } else if (director.on && director.lateral == FlightDirector::Heading) {
      // No box around it: corners and frames mean only the director's box.
      const CaptureTracker& h = guidance.heading;
      float off = remainderf(director.selectedHeading - s.heading, 360);
      stripBug(off, mix(ice, good, unsigned(h.lit * opaque)));
    }
    if (n.valid && isfinite(n.view)) stripBug(n.view, navInk);
  }
  glassPanel(364, 2, 72, 25, 8, 26);
  if (!s.hdg) {
    textMid(k19, CX, 14, DASH " " DASH " " DASH, booting ? faint : amber, Centre);
    return;
  }
  // Held, as the tapes' boxes are (heldEdge): edged in green, and the pointer under it green.
  float held = targetsHeld.lit[HeldCue::Heading];
  if (held > .01f) {
    rounded(364, 2, 72, 25, 8, good, unsigned(held * 26), 1);
    rounded(365, 3, 70, 23, 7, good, unsigned(held * 12), 1);
  }
  {
    float settle = targetsHeld.settling(HeldCue::Heading, frameNow), bloom = targetsHeld.bloom(frameNow);
    float ring = fmaxf(settle * .75f, bloom);
    if (ring >= .03f)
      for (int k = 1; k <= (bloom > settle * .75f ? 3 : 2); k++)
        rounded(364 - 2 * k, 2 - 2 * k, 72 + 4 * k, 25 + 4 * k, 8 + 2 * k, good, unsigned(ring * (k == 1 ? 22 : k == 2 ? 11 : 5)), 1);
  }
  const char* value = fmt("%03d" DEG, s.legend >= 0 ? s.legend : 0);
  if (*s.hdgTag) {
    int width = textWidth(k19, value) + 5 + textWidth(b12, s.hdgTag, 1);
    int end = textMid(k19, CX - width / 2, 14, value, ink);
    text(b12, end + 5, 19, s.hdgTag, amber, Left, 1);
  } else
    textMid(k19, CX + 2, 14, value, ink, Centre);
  const float pointer[] = {395.5f, 27, 404.5f, 27, 400, 32};
  polygon(pointer, 3, mix(ink, good, unsigned(held * opaque)));
}

// ---- Flight director: the targets' heads and the sheets -----------------
// No mode codes and no cards. Each target is written once, in the head of the instrument it belongs to,
// one row across the top: SPD in the speed column, HDG at the strip's left end, ALT in the altitude
// column. Ice is what the pilot asked for, turning green once held; magenta is how to get there; dashes
// in faint, nothing set. A mode lost is said by its head's label, amber; an escape by the alert and the
// box. Each head is composed in one place (speedHead, headingHead, altitudeHead) and drawn in another: the
// phone is sent the same words and tones (PhoneLink.h), so nothing is composed twice.
inline const char* clockText(float seconds) {
  if (!isfinite(seconds) || seconds < 0 || seconds > 5999) return DASH;
  int t = int(lroundf(seconds));
  return fmt("%d:%02d", t / 60, t % 60);
}
// Height to spare in a glide (Glide.h), in words: round figures, never more than there is.
inline long glideRound(float ft) {
  float step = fabsf(ft) >= 1000 ? 100 : 50;
  return lroundf(floorf(ft / step) * step);
}
inline const char* spareWords(float ft) {
  if (!isfinite(ft) || ft < -90000) return "";
  long r = glideRound(ft);
  return r >= 0 ? fmt("%s ft to spare", thousands(r)) : fmt("short by %s ft", thousands(-r));
}
bool approachFlown();    // ApproachScreen.h
float approachPathFt();  // Where the approach's path is here, NAN off it.
bool approachBelowPath();  // GLIDEPATH is up (ApproachScreen.h).
bool approachPathLost();   // On the final with the path withdrawn for want of a GPS fix (ApproachScreen.h).
// The tones that are not one colour: a mode just lost flashes, an escape's words redden, a target held greens.
inline Tint lostTint() { return {uint16_t((frameNow / 350) & 1 ? amber : faint), phonewire::Tone::Flashing}; }
inline Tint reachingTint(float lit) { return {mix(ice, good, unsigned(lit * opaque)), phonewire::Tone::Reaching}; }
// A target's head: a small label and what is set. An empty value is nothing set.
struct HeadWords {
  const char* label;
  const char* value;
  Tint labelTint, valueTint;
};
// The selected speed.
inline HeadWords speedHead() {
  HeadWords h{"SPD", "", tint::Dim, tint::Faint};
  if (director.speedSet()) {
    h.value = fmt("%ld", lroundf(director.selectedSpeed));
    h.valueTint = reachingTint(guidance.speed.lit);
  }
  return h;
}
// The selected heading; following a leg, NAV and the leg's course in magenta. A mode lost keeps what was set,
// under a label that flashes, then stays amber, while the bars hold the wings level.
inline HeadWords headingHead() {
  const FlightDirector& d = director;
  HeadWords h{"HDG", "", tint::Dim, tint::Faint};
  bool lost = d.lateral == FlightDirector::Roll && d.lateralRevertedAt;
  if (d.lateral == FlightDirector::Nav || (lost && d.lateralWas == FlightDirector::Nav)) {
    h.label = "NAV";
    h.labelTint = tint::Magenta;
    if (navNow.valid && isfinite(navNow.desiredTrack)) {
      h.value = fmt("%s" DEG "%s", heading3(north.shown(navNow.desiredTrack)), north.suffix());
      h.valueTint = tint::Magenta;
    }
  } else if (d.lateral == FlightDirector::Heading || (lost && d.lateralWas == FlightDirector::Heading)) {
    h.value = fmt("%03d" DEG, int(lroundf(d.selectedHeading)) % 360);
    h.valueTint = lost ? tint::Ice : reachingTint(guidance.heading.lit);
  }
  if (lost) h.labelTint = d.lateralFlashing(frameNow) ? lostTint() : tint::Amber;
  return h;
}
// The selected altitude. Down an approach's path, PATH in magenta over the missed approach's altitude, set
// for a go-around. Gliding, GLIDE: there is no altitude to go to, and a tap opens the emergency page.
inline HeadWords altitudeHead(bool& gliding) {
  const FlightDirector& d = director;
  HeadWords h{"ALT", "", tint::Dim, tint::Faint};
  gliding = glide::panel->active;
  if (gliding) {
    h.value = "GLIDE";
    h.valueTint = tint::Ink;
    return h;
  }
  if (!d.verticalSet() || d.vertical == FlightDirector::Glide) return h;
  h.value = thousands(d.selectedAltitude);
  h.valueTint = reachingTint(guidance.altitude.lit);
  bool fellBack = d.vertical == FlightDirector::VerticalSpeed && d.verticalRevertedAt &&
                  d.verticalWas == FlightDirector::LevelChange;  // FLC without an airspeed, by the rate.
  if (d.vertical == FlightDirector::Glidepath) {
    h.label = "PATH";
    h.labelTint = tint::Magenta;
    h.valueTint = tint::Ice;
  } else if ((d.vertical == FlightDirector::Pitch && d.verticalRevertedAt) || fellBack || approachPathLost()) {
    h.labelTint = d.verticalFlashing(frameNow) ? lostTint() : tint::Amber;
    h.valueTint = tint::Ice;
  }
  return h;
}
// How green each head is, for HeldCue: a head turning green (Reaching) gives its target's own, any other none.
inline void heldHeads(float lit[3]) {
  bool gliding;
  lit[HeldCue::Speed] = speedHead().valueTint.tone == phonewire::Tone::Reaching ? guidance.speed.lit : 0;
  lit[HeldCue::Heading] = headingHead().valueTint.tone == phonewire::Tone::Reaching ? guidance.heading.lit : 0;
  lit[HeldCue::Altitude] = altitudeHead(gliding).valueTint.tone == phonewire::Tone::Reaching ? guidance.altitude.lit : 0;
}
// The heads: one row across the top, one height, one baseline. A label at the left, what is set at the right.
// The head of a target just set glows a moment.
constexpr int headBase = 27;
// A value never runs into its label: with less than headGap between them it steps down a size, and then
// leaves out its thousands' comma (PATH over 13,500, ALT over 28,800). The widest real values fit so.
constexpr int headInset = 8, headGap = 8;
struct HeadFit {
  const Font* font;
  const char* value;
};
inline HeadFit headFit(int room, const char* value) {
  if (textWidth(k17, value) + headGap <= room) return {&k17, value};
  if (textWidth(k14, value) + headGap <= room || !strchr(value, ',')) return {&k14, value};
  static char bare[16];
  int n = 0;
  for (const char* c = value; *c && n < int(sizeof(bare)) - 1; c++)
    if (*c != ',') bare[n++] = *c;
  bare[n] = 0;
  return {&k14, bare};
}
// All three held, the three labels turn green with their values: linked, one row. Their moment blooms on them
// as on the boxes.
void drawHead(int left, int right, const HeadWords& h, DirectorEditor id) {
  if (!rowsVisible(10, 34)) return;
  float flash = editor.flash == id && editor.flashAt ? expf(-float(frameNow - editor.flashAt) / 500) : 0;
  if (flash > .03f) box(left - 6, 11, right - left + 12, 21, ice, unsigned(flash * 7));
  float bloom = targetsHeld.bloom(frameNow);
  if (bloom > .03f) box(left - 6, 11, right - left + 12, 21, good, unsigned(bloom * 6));
  bool linkable = h.labelTint.tone == phonewire::Tone::Dim && h.valueTint.tone == phonewire::Tone::Reaching;
  int end = label(left, headBase, h.label, linkable ? mix(h.labelTint, good, unsigned(targetsHeld.linked * opaque)) : uint16_t(h.labelTint));
  if (*h.value) {
    HeadFit fit = headFit(right - end, h.value);
    text(*fit.font, right, headBase + 1, fit.value, h.valueTint, Right);
  } else
    text(k17, right, headBase + 1, DASH " " DASH " " DASH, faint, Right);
}
void drawSpeedHead() {
  if (powerOn.running) return;
  drawHead(speedSheet.x + headInset, speedSheet.x + speedSheet.w - headInset, speedHead(), SpeedEditor);
}
void drawAltitudeHead() {
  if (powerOn.running) return;
  bool gliding;
  drawHead(altitudeSheet.x + headInset, altitudeSheet.x + altitudeSheet.w - headInset, altitudeHead(gliding), AltitudeEditor);
}
void drawHeadingHead() {
  if (powerOn.running) return;
  drawHead(stripLeft + headInset, stripLeft + headW - headInset, headingHead(), HeadingEditor);
}
// The track over the ground, at the heading strip's right end, the HDG head's twin: what the heading sets
// against what the aircraft makes good. A reading, so in ink. Not while the heading box itself is the GPS
// track (its GPS tag): the one figure is not written twice.
// A satellite, for what comes from the GPS: a body between two solar panels, laid along the diagonal, and a
// short antenna off the body. About 11 pixels across at `size` 1. Filled, so it reads at that size.
void satelliteGlyph(float cx, float cy, uint16_t c, unsigned a = opaque, float size = 1) {
  constexpr float r = 0.70710678f;
  const float ux = r * size, uy = -r * size, vx = r * size, vy = r * size;  // Along the panels; across them.
  auto quad = [&](float u0, float u1, float v0, float v1) {
    const float xy[] = {cx + u0 * ux + v0 * vx, cy + u0 * uy + v0 * vy, cx + u1 * ux + v0 * vx, cy + u1 * uy + v0 * vy,
                        cx + u1 * ux + v1 * vx, cy + u1 * uy + v1 * vy, cx + u0 * ux + v1 * vx, cy + u0 * uy + v1 * vy};
    polygon(xy, 4, c, a);
  };
  quad(-2, 2, -2.4f, 2.4f);         // The body.
  quad(3.1f, 7.4f, -2.3f, 2.3f);    // The panels, a gap from it.
  quad(-7.4f, -3.1f, -2.3f, 2.3f);
  stroke(cx - 2 * ux, cy - 2 * uy, cx - 3.1f * ux, cy - 3.1f * uy, .6f * size, c, a);  // Their struts.
  stroke(cx + 2 * ux, cy + 2 * uy, cx + 3.1f * ux, cy + 3.1f * uy, .6f * size, c, a);
  stroke(cx + 2.4f * vx, cy + 2.4f * vy, cx + 4.6f * vx, cy + 4.6f * vy, .7f * size, c, a);  // The antenna.
  circle(cx + 5.4f * vx, cy + 5.4f * vy, 1.1f * size, c, a);
}
inline HeadWords trackHead() {
  HeadWords h{"TRK", "", tint::Dim, tint::Faint};
  if (shown.trk) {
    h.value = fmt("%s" DEG "%s", heading3(north.shown(shown.track)), north.suffix());
    h.valueTint = tint::Ink;
  }
  return h;
}
inline bool trackHeadShown(const Shown& s) { return !powerOn.running && !(s.hdg && !strcmp(s.hdgTag, "GPS")); }
void drawTrackHead(const Shown& s) {
  if (!trackHeadShown(s) || !rowsVisible(10, 34)) return;
  const HeadWords h = trackHead();
  int left = stripRight - headW + headInset, right = stripRight - headInset;
  // A satellite before TRK: the track is the GPS's, where the heading beside it is the compass's.
  satelliteGlyph(left + 5, headBase - 5, h.labelTint, opaque, .85f);
  int end = label(left + 13, headBase, h.label, h.labelTint);
  if (*h.value) {
    HeadFit fit = headFit(right - end, h.value);
    text(*fit.font, right, headBase + 1, fit.value, h.valueTint, Right);
  } else
    text(k17, right, headBase + 1, DASH " " DASH " " DASH, faint, Right);
}
// The sheets. A tap on a target's head, reading or scale opens its sheet: a ribbon to drag, − and + to step
// (held, they run), picks that each say what they will set, and Clear, which unsets the target. Opened for a
// target that is not set, it starts from what the aircraft is doing now, and sets nothing until touched. A
// pick or Clear finishes the job and closes the sheet; the altitude's climb or descent does not.
// The heading's lies under its strip, its ribbon across: headings read sideways. The altitude's and the speed's
// are columns beside their own, mirror twins, their ribbons laid out as the tapes are.
// Three kinds of key, each its own look, so what does what is seen before it is read:
// - the steps, − and +: solid keys, the brightest edge on the sheet, by the ribbon they move;
// - the picks: one list on one ground, a hairline between rows, each with what it does and the figure it sets;
// - Clear: a key by the steps while there is a target to clear; with none, no key at all, only "Not set" in
//   faint, so whether there is anything to clear is never a question of shades.
// Ice is the target (the ribbon's window, the climb's chosen way), gold is the aircraft now (the ribbon's mark,
// and the picks that take what it is doing), magenta is navigation.
constexpr int sheetKeyH = 34, sheetPad = 8;
constexpr int columnSheetW = 240, columnSheetY = 62, ribbonColumnW = 76;
constexpr int columnPickRows = 6;               // Six picks a column at most (pickCapacity).
// The altitude's climb or descent: its caption, the mode (VS or FLC), and the mode's own row under it.
constexpr int climbCaptionH = 22, climbModeH = 32, climbValueH = 38;
inline int columnSheetH(DirectorEditor id) {
  return id == SpeedEditor ? 2 * sheetPad + (columnPickRows + 1) * sheetKeyH
                           : 2 * sheetPad + columnPickRows * sheetKeyH + climbCaptionH + climbModeH + 6 + climbValueH;
}
inline int columnSheetX(DirectorEditor id) {
  return id == SpeedEditor ? speedSheet.x + speedSheet.w + 8 : altitudeSheet.x - 8 - columnSheetW;
}
// The sheet's glass: dark, a hairline round it.
inline void sheetGlass(int x, int y, int w, int h, unsigned alpha) {
  box(x, y, w, h, rgb(0x060B12), alpha * 29 / 32);
  box(x, y, w, h, white, alpha * 3 / 32, 1);
}
// A step key, − or +: solid, its edge the brightest on the sheet. Held, it runs.
inline void stepKey(int x, int y, int w, int h, bool up, unsigned alpha, bool rows, bool live) {
  if (rows && rowsVisible(y, y + h)) {
    box(x, y, w, h, keyFill, alpha);
    box(x, y, w, h, white, alpha * 7 / 32, 1);
    textMid(b20, x + w / 2, y + h / 2, up ? "+" : MINUS, ink, Centre, 0, alpha);
  }
  if (live) target(x, y, w, h, DirectorStep, up ? 1 : 0, true);
}
// Clear, while there is a target to clear: a key, its words in ink. With none it is not a key: no box, and
// "Not set" in faint says why.
inline void clearKey(int x, int y, int w, int h, bool usable, unsigned alpha, bool rows, bool live) {
  if (rows && rowsVisible(y, y + h)) {
    if (usable) {
      box(x, y, w, h, keyFill, alpha);
      box(x, y, w, h, white, alpha * 5 / 32, 1);
      textMid(b15s, x + w / 2, y + h / 2, "Clear", ink, Centre, 0, alpha);
    } else
      textMid(b13s, x + w / 2, y + h / 2, "Not set", faint, Centre, 0, alpha);
  }
  if (live && usable) target(x, y, w, h, DirectorClear, 0);
}
// The gold mark of the aircraft now, pointing at what follows it: the ribbon's, small.
inline void nowMark(int x, int y, unsigned alpha) {
  const float mark[] = {float(x), y - 4.f, float(x), y + 4.f, x + 6.f, float(y)};
  polygon(mark, 3, gold, alpha * 29 / 32);
}
// A list of picks on one ground: the column's rows, what each does at the left and its figure at the right.
void pickRows(const Pick* picks, int count, int x, int y, int w, int rowH, unsigned alpha, bool rows, bool live) {
  if (!count) return;
  if (rows && rowsVisible(y, y + count * rowH)) {
    box(x, y, w, count * rowH, cardFill, alpha);
    box(x, y, w, count * rowH, white, alpha * 3 / 32, 1);
  }
  for (int i = 0; i < count; i++) {
    const Pick& p = picks[i];
    int ry = y + i * rowH, mid = ry + rowH / 2;
    if (rows && rowsVisible(ry, ry + rowH)) {
      if (i) span(x + 1, x + w - 1, ry, white, alpha * 3 / 32);
      int nx = x + 10;
      if (p.now) {
        nowMark(x + 8, mid, alpha);
        nx += 10;
      }
      textMid(b15s, nx, mid, p.name, p.tone == ink ? dim : p.tone, Left, 0, alpha);
      if (*p.figure) textMid(k17, x + w - 10, mid, p.figure, p.tone, Right, 0, alpha);
    }
    if (live) target(x, ry, w, rowH, DirectorPick, i);
  }
}
// The heading's picks, side by side: what each does over the figure it sets.
void pickCells(const Pick* picks, int count, int x, int y, int w, int h, unsigned alpha, bool rows, bool live) {
  if (!count) return;
  if (rows && rowsVisible(y, y + h)) {
    box(x, y, w, h, cardFill, alpha);
    box(x, y, w, h, white, alpha * 3 / 32, 1);
  }
  for (int i = 0; i < count; i++) {
    const Pick& p = picks[i];
    int cx = x + i * w / count, cw = x + (i + 1) * w / count - cx, mid = cx + cw / 2;
    if (rows && rowsVisible(y, y + h)) {
      if (i) fill(cx, y + 1, 1, h - 2, white, alpha * 3 / 32);
      if (*p.figure) {
        int nameW = textWidth(b13, p.name), left = mid - (nameW + (p.now ? 10 : 0)) / 2;
        if (p.now) nowMark(left, y + 14, alpha);
        textMid(b13, left + (p.now ? 10 : 0), y + 14, p.name, p.tone == ink ? dim : p.tone, Left, 0, alpha);
        textMid(k17, mid, y + h - 14, p.figure, p.tone, Centre, 0, alpha);
      } else
        textMid(b15s, mid, y + h / 2, p.name, p.tone, Centre, 0, alpha);
    }
    if (live) target(cx, y, cw, h, DirectorPick, i);
  }
}
// The value in the ribbon's window: ice once set, dim while it only shows where the aircraft is.
inline void readout(int cx, int cy, int w, int h, const char* value, bool set, unsigned alpha) {
  box(cx - w / 2, cy - h / 2, w, h, set ? rgb(0x16303F) : cardFill, alpha);
  box(cx - w / 2, cy - h / 2, w, h, set ? ice : white, set ? alpha / 2 : alpha * 4 / 32, 1);
  textMid(k22, cx, cy, value, set ? ice : dim, Centre, 0, alpha);
}
constexpr int headingSheetY = 60;
void drawHeadingSheet(const Shown& s, float a, bool live) {
  unsigned alpha = unsigned(a * opaque);
  constexpr int x = telemetrySheet.x, w = telemetrySheet.w, rh = 40, ph = 46, h = sheetPad + rh + sheetPad + ph + sheetPad;
  // Under the heading strip it sets, as the altitude's and the speed's stand against their tapes: it slides
  // down out of the strip.
  int y = headingSheetY - int((1 - a) * 16);
  bool rows = rowsVisible(y, y + h);
  if (rows) sheetGlass(x, y, w, h, alpha);
  constexpr int keyW = 64, clearW = 80;
  int ry = y + sheetPad;
  bool set = director.lateral == FlightDirector::Heading;
  stepKey(x + sheetPad, ry, keyW, rh, false, alpha, rows, live);
  stepKey(x + w - sheetPad - clearW - 6 - keyW, ry, keyW, rh, true, alpha, rows, live);
  clearKey(x + w - sheetPad - clearW, ry, clearW, rh, director.lateralSet(), alpha, rows, live);
  // The ribbon: the scale slides under the value. The gold mark is where the aircraft is now.
  int rx = x + sheetPad + keyW + 6, rw = w - 2 * sheetPad - 2 * keyW - clearW - 18, mid = rx + rw / 2;
  float unit = 3, value = headingBase();
  if (rows) {
    Clip ribbon(rx, ry, rw, rh);
    box(rx, ry, rw, rh, cardFill, alpha);
    float span = rw / 2 / unit;
    for (int t = int(ceilf((value - span) / 5)) * 5; t <= value + span; t += 5) {
      float tx = mid + (t - value) * unit;
      float edge = fminf(tx - rx, rx + rw - tx), fadeOut = fmaxf(0, fminf(1, edge / 50));
      bool big = ((t % 10) + 10) % 10 == 0;
      unsigned ta = unsigned(fadeOut * alpha);
      tickV(tx, ry + rh - (big ? 10 : 6), big ? 10 : 6, ink, ta / 2);
      if (((t % 30) + 30) % 30 == 0 && fabsf(tx - mid) > 50)  // Every 30 degrees: closer, they crowd.
        text(b12, int(lroundf(tx)), ry + 19, heading3(float(t)), dim, Centre, 0, ta);
    }
    if (s.hdg) {
      float nx = mid + remainderf(s.heading - value, 360) * unit;
      const float mark[] = {nx - 5, float(ry + rh), nx + 5, float(ry + rh), nx, float(ry + rh - 7)};
      polygon(mark, 3, gold, alpha * 29 / 32);
    }
    readout(mid, ry + rh / 2, textWidth(k22, "888" DEG) + 24, rh - 6, fmt("%03d" DEG, int(lroundf(value)) % 360), set, alpha);
  }
  if (live) target(rx, ry, rw, rh, DirectorRibbon);
  Pick picks[pickCapacity];
  int count = directorPicks(HeadingEditor, picks);
  pickCells(picks, count, x + sheetPad, ry + rh + sheetPad, w - 2 * sheetPad, ph, alpha, rows, live);
}
// How the altitude is reached, in figures: FLC's speed, the one it will hold now (the speed selected, else the
// profile's climb or descent speed, by which way the altitude set is), or a rate.
inline float flcSpeedShown() {
  if (director.speedSet()) return director.selectedSpeed;
  bool down = director.verticalSet() && shown.alt && director.selectedAltitude < shown.altFt - 50;
  return down ? aircraft.descentKt : aircraft.climbKt;
}
// The altitude's or the speed's sheet, against its column: the ribbon on the column's side, + over it, − under
// it and Clear at its foot; the picks in the outer column. The altitude's has under its picks the way it climbs
// or descends: FLC, holding a speed, or a rate in feet a minute, the chosen one in ice. It stays open for it.
void drawColumnSheet(const Shown& s, DirectorEditor id, float a, bool live) {
  bool speed = id == SpeedEditor;
  unsigned alpha = unsigned(a * opaque);
  const int y = columnSheetY, w = columnSheetW, h = columnSheetH(id);
  int x = columnSheetX(id) + int((1 - a) * 12) * (speed ? -1 : 1);  // Out of its column.
  bool rows = rowsVisible(y, y + h);
  if (rows) sheetGlass(x, y, w, h, alpha);
  int rx = speed ? x + sheetPad : x + w - sheetPad - ribbonColumnW;  // The ribbon's column, by its tape.
  int px = speed ? rx + ribbonColumnW + sheetPad : x + sheetPad, pw = w - 3 * sheetPad - ribbonColumnW;
  int top = y + sheetPad, foot = y + h - sheetPad;
  bool set = speed ? director.speedSet() : director.verticalSet();
  constexpr int stepH = sheetKeyH - 2;
  stepKey(rx, top, ribbonColumnW, stepH, true, alpha, rows, live);
  clearKey(rx, foot - stepH, ribbonColumnW, stepH, set, alpha, rows, live);
  stepKey(rx, foot - stepH - 6 - stepH, ribbonColumnW, stepH, false, alpha, rows, live);
  // The ribbon, as the tape runs: higher at the top. The scale slides under the value; the gold mark is
  // where the aircraft is now.
  int ry = top + stepH + 6, rh = foot - stepH - 6 - stepH - 6 - ry, mid = ry + rh / 2, cx = rx + ribbonColumnW / 2;
  float unit = speed ? 3 : .3f, value = speed ? speedBase() : altitudeBase();
  float now = speed ? (s.ias ? s.iasShownKt : NAN) : (s.alt ? s.altFt : NAN);
  if (rows && rowsVisible(ry, ry + rh)) {
    Clip ribbon(rx, ry, ribbonColumnW, rh);
    box(rx, ry, ribbonColumnW, rh, cardFill, alpha);
    int step = speed ? 5 : 50, major = speed ? 10 : 100;  // The tapes' own: a figure every 30 px.
    float span = rh / 2 / unit;
    // The scale's edge is the tape's: the speed's on the right, the altitude's on the left.
    int edge = speed ? rx + ribbonColumnW : rx;
    for (int t = int(ceilf((value - span) / step)) * step; t <= value + span; t += step) {
      float ty = mid - (t - value) * unit;
      float margin = fminf(ty - ry, ry + rh - ty), fadeOut = fmaxf(0, fminf(1, margin / 40));
      bool big = ((t % major) + major) % major == 0;
      unsigned ta = unsigned(fadeOut * alpha);
      int len = big ? 10 : 6;
      tickH(speed ? edge - len : edge, len, ty, ink, ta / 2);
      if (big && fabsf(ty - mid) > 21 && t >= 0)
        textMid(b12, speed ? edge - 14 : edge + 14, int(lroundf(ty)), fmt("%d", t), dim, speed ? Right : Left, 0, ta);
    }
    if (isfinite(now)) {
      float ny = fmaxf(ry + 6, fminf(ry + rh - 6, mid - (now - value) * unit));
      const float mark[] = {float(edge), ny - 5, float(edge), ny + 5, edge + (speed ? -7.f : 7.f), ny};
      polygon(mark, 3, gold, alpha * 29 / 32);
    }
    const char* shownValue = speed ? fmt("%ld", lroundf(value)) : thousands(long(value));
    readout(cx, mid, ribbonColumnW - 8, 30, shownValue, set, alpha);
  }
  if (live) target(rx, ry, ribbonColumnW, rh, DirectorRibbon);
  // The picks: the speed's fill their column; the altitude's leave its foot to the climb.
  Pick picks[pickCapacity];
  int count = directorPicks(id, picks);
  int listH = speed ? foot - top : columnPickRows * sheetKeyH;
  pickRows(picks, count, px, top, pw, count ? (speed ? listH / count : sheetKeyH) : 0, alpha, rows, live);
  if (speed) return;
  // How it climbs or descends, as the pilot knows it: the mode first, VS (a vertical speed) or FLC (flight
  // level change, holding a speed), the chosen one in ice; under it that mode's one setting. VS: the rate, − and +
  // stepping through the rates. FLC: the speed it holds now, set on the speed's sheet.
  int cy = top + listH;
  if (rows && rowsVisible(cy, cy + climbCaptionH)) text(b12, px + 1, cy + 16, "CLIMB / DESCENT", faint, Left, 1.3f, alpha);
  int my = cy + climbCaptionH, vy = my + climbModeH + 6;
  bool flc = director.levelChange;
  for (int i = 0; i < 2; i++) {
    bool isFlc = i == 1, chosen = isFlc == flc, usable = !isFlc || s.ias;
    int bx = px + i * pw / 2, bw = px + (i + 1) * pw / 2 - bx;
    if (rows && rowsVisible(my, my + climbModeH)) {
      box(bx, my, bw + 1 - i, climbModeH, chosen ? rgb(0x16303F) : keyFill, alpha);
      box(bx, my, bw + 1 - i, climbModeH, chosen ? ice : white, chosen ? alpha / 2 : alpha * 4 / 32, 1);
      textMid(k14, bx + bw / 2, my + climbModeH / 2, isFlc ? "FLC" : "VS", !usable ? faint : chosen ? ice : ink, Centre, 0, alpha);
    }
    // VS keeps the rate there is; FLC is choice 0.
    if (live && usable && !chosen) target(bx, my, bw, climbModeH, DirectorRateSet, isFlc ? 0 : rateChoice(director.selectedRate));
  }
  if (flc) {
    if (rows && rowsVisible(vy, vy + climbValueH)) {
      textMid(b13, px + 2, vy + climbValueH / 2, "Holds", dim, Left, 0, alpha);
      int kt = textWidth(b12, " KT", .6f);
      textMid(k17, px + pw - 2 - kt, vy + climbValueH / 2, fmt("%.0f", flcSpeedShown()), ink, Right, 0, alpha);
      textMid(b12, px + pw - 2, vy + climbValueH / 2 + 2, " KT", dim, Right, .6f, alpha);
    }
    return;
  }
  // VS: − the rate +. The ends of the rates leave their key faint and untouchable.
  constexpr int stepW = 38;
  int down = rateChoice(director.selectedRate, -1), up = rateChoice(director.selectedRate, 1);
  for (int i = 0; i < 2; i++) {
    int choice = i ? up : down, bx = i ? px + pw - stepW : px;
    if (rows && rowsVisible(vy, vy + climbValueH)) {
      box(bx, vy, stepW, climbValueH, keyFill, alpha);
      box(bx, vy, stepW, climbValueH, white, choice ? alpha * 5 / 32 : alpha * 2 / 32, 1);
      textMid(b20, bx + stepW / 2, vy + climbValueH / 2, i ? "+" : MINUS, choice ? ink : faint, Centre, 0, alpha);
    }
    if (live && choice) target(bx, vy, stepW, climbValueH, DirectorRateSet, choice);
  }
  if (rows && rowsVisible(vy, vy + climbValueH)) {
    int mid = px + pw / 2;
    textMid(k17, mid, vy + 14, thousands(director.selectedRate), ink, Centre, 0, alpha);
    textMid(b12, mid, vy + climbValueH - 9, "FPM", dim, Centre, .6f, alpha);
  }
}
void drawDirectorEditor(const Shown& s) {
  if (editor.slide <= 0 || editor.shown == NoEditor) return;
  float a = smoothStep(editor.slide);
  bool live = editor.open != NoEditor;
  if (editor.shown == HeadingEditor)
    drawHeadingSheet(s, a, live);
  else
    drawColumnSheet(s, editor.shown, a, live);
}

// ---- Lower shelf ----------------------------------------------------------------------------
// A value with its small unit, in the shelf cards.
inline void reading(int x, int y, const char* value, const char* unit, uint16_t c, const Font& font = k22) {
  int end = text(font, x, y, value, c);
  if (*unit) text(b12, end + 4, y, unit, dim, Left, 1);
}
// One quiet line of figures for checking the sensors against the picture, at the foot of the outside view.
// Each figure has a fixed width, so the line holds still while the digits change.
int gpsChipLeft(const Shown& s);  // Below: where the GPS chip begins.
void drawDataLine(const Shown& s) {
  constexpr int mid = 391, half = 10, nameGap = 5, between = 7;
  if (!rowsVisible(mid - half, mid + half)) return;
  struct Item {
    const char* name;
    const char* value;
    const char* widest;
  };
  Item items[7];
  int count = 0;
  auto add = [&](const char* name, const char* value, const char* widest) { items[count++] = {name, value, widest}; };
  auto signedDegrees = [](float v) { return fmt("%s%.1f" DEG, v < -.05f ? MINUS : "+", fabsf(v)); };
  const char* none = DASH " " DASH;
  add("ROLL", !s.att ? none : fabsf(s.bank) < .05f ? "0.0" DEG : fmt("%.1f" DEG " %c", fabsf(s.bank), s.bank < 0 ? 'L' : 'R'),
      "88.8" DEG " R");
  add("PITCH", s.att ? signedDegrees(s.pitch) : none, "+88.8" DEG);
  add("YAW", s.att ? signedDegrees(s.yaw) : none, "+188.8" DEG);
  {
    add("AHRS", s.att ? fmt("%d%%", int(lroundf(cabin.ahrsTrust * 100))) : none, "100%");
    add("MAG", freshSample(cabin.magAt, 650) ? fmt("%d/3", int(cabin.magQuality)) : none, "3/3");
  }
  if (frameRateShown && frameRate > 0) add("FPS", fmt("%d", int(lroundf(frameRate))), "88");
  // Last, so it is the one left out when the line is full: the brick under the roll pointer shows it.
  if (s.slip) add("SLIP", fabsf(s.slipDeg) < .05f ? "0.0" DEG : fmt("%.1f" DEG " %c", fabsf(s.slipDeg), s.slipDeg < 0 ? 'L' : 'R'), "8.8" DEG " R");
  auto widthOf = [&](int n) {
    int total = 0;
    for (int i = 0; i < n; i++)
      total += textWidth(b12, items[i].name, 1.3f) + nameGap + textWidth(b12, items[i].widest, .4f) + (i ? 2 * between + 2 : 0);
    return total;
  };
  // Left of the GPS chip, which shares its row.
  int room = gpsChipLeft(s) - 8 - telemetrySheet.x;
  while (count > 1 && widthOf(count) > room - 32) count--;
  int width = widthOf(count), x = telemetrySheet.x + (room - width) / 2;
  // Just enough shade to read against a bright sky.
  box(x - 14, mid - half, width + 28, 2 * half, night, 10);
  for (int i = 0; i < count; i++) {
    if (i) {
      fill(x + between, mid - 1, 2, 2, faint);
      x += 2 * between + 2;
    }
    // A figure narrower than its place sits in the middle of it, so the dots stay evenly spaced.
    int room = textWidth(b12, items[i].widest, .4f), slack = (room - textWidth(b12, items[i].value, .4f)) / 2;
    int end = textMid(b12, x + (slack > 0 ? slack : 0), mid, items[i].name, faint, Left, 1.3f) + nameGap;
    textMid(b12, end, mid, items[i].value, dim, Left, .4f);
    x += textWidth(b12, items[i].name, 1.3f) + nameGap + room;
  }
}
// The outside air's temperature, under the speed column, opposite the height: the air the true airspeed above
// is worked from, and the first figure looked at for ice. From the pod's SHT41; from a stand-in for it (the
// pod's chip or the cabin's, once compared with the SHT41) in amber, the foot of the tape saying which, as it
// does for the true airspeed. Dashes with no temperature measured: the standard day the true airspeed then
// takes is not a reading. Whole degrees, moved only once a degree from what is written.
float outsideAirKept = NAN;
inline float outsideAirShown() {
  const AirTempFeed& t = airTemp;
  bool measured = t.source == AirTempSource::Probe || (t.source == AirTempSource::PodChip && t.chipLearned) ||
                  (t.source == AirTempSource::Cabin && t.cabinLearned);
  return measured && !t.standardDay ? outsideAirC : NAN;
}
void drawOutsideAir() {
  const Sheet& c = outsideAirSheet;
  sheet(c);
  float celsius = outsideAirShown();
  int mid = c.y + c.h / 2, right = c.x + c.w - 12;
  textMid(b12, c.x + 12, mid + 1, "OAT", dim, Left, 1.3f);
  if (!isfinite(celsius)) {
    textMid(k17, right, mid, DASH " " DASH, faint, Right);
    return;
  }
  long whole = steadyFigure(outsideAirKept, celsius, 1);
  int unitW = textWidth(b13, DEG "C");
  textMid(b13, right, mid + 1, DEG "C", dim, Right);
  textMid(k17, right - unitW - 3, mid, fmt("%s%ld", whole < 0 ? MINUS : "", labs(whole)), airTempStandIn ? amber : ink, Right);
}
void drawShelf(const Shown& s) {
  if (powerOn.bar <= 0) return;
  if (rowsVisible(heightSheet.y, heightSheet.y + heightSheet.h)) {
    // At power-on the two cards drop out of the tapes above them.
    Clip drop(0, heightSheet.y, W, powerOn.bar < 1 ? int(powerOn.bar * heightSheet.h) : H);
    drawOutsideAir();

    sheet(heightSheet);
    if (unsigned lit = glow(heightArrival, frameNow))
      box(heightSheet.x, heightSheet.y, heightSheet.w, heightSheet.h, ice, lit, 1);
    label(708, 368, "AGL");
    bool laser = s.heightSource == HeightSource::Laser, gps = s.heightSource == HeightSource::Gps;
    const char* word = s.agl.tiltLimited ? "TILT LIM" : s.aglWord;
    // The source name is also its status lamp: green, the laser measuring the ground below; white, the
    // laser measuring, but tilted or over a slope, so not the ground straight below (LaserHeight::marked:
    // the tilt corrected by over 50 ft, or the beam meeting the ground over 150 ft to the side); amber,
    // GPS standing in below 3,000 ft, where the laser should see; faint, GPS above, where it cannot reach.
    // A beam straight down knows only the ground below; GPS knows only the terrain store's.
    uint16_t lamp = laser ? (s.agl.marked ? ink : good) : gps ? (s.laserExpected ? amber : faint) : waitingWord(word) ? faint : amber;
    label(781, 368, gps ? "GPS" : "LASER", lamp, Right);
    if (laser)
      reading(708, 392, fmt("%ld", lround(s.heightFt)), "FT", s.agl.closer ? amber : ink);
    else if (gps)
      reading(708, 392, fmt("%ld", lround(s.heightFt)), s.heightFt < 10000 ? "FT" : "", ink);  // Five figures fill the box.
    else
      text(b13s, 708, 391, word, waitingWord(word) ? dim : amber);
  }
  if (powerOn.running) return;
  if (page == Altimeter && alerts.text) return;  // The alert is in this row, under the altimeter card.
  if (showTelemetry) drawDataLine(s);
}

// ---- Chips, wind and load factor --------------------------------------------------------------
// The nose against true north, for the wind's arrow: a heading that is not magnetic gives way to the track.
inline float trueHeadingOf(const Shown& s) {
  if (!s.hdg) return NAN;
  if (!s.headingMagnetic && s.trk) return s.track;
  return north.magnetic ? fmodf(s.heading + north.variation + 360, 360) : s.heading;
}
// What is not as it should be, for as long as it lasts, and the modes chosen that change what the panel does.
// The faults and the pilot's modes are the alert list's, at the top left of the outside view (drawAlertList):
// an attitude GPS velocity disagrees with; the heading's references apart; the position not from the GPS while
// flying, or a receiver under interference; terrain alerting that cannot work (TerrainNotice), said once and
// kept here; the pilot's terrain inhibit and forced landing. Amber for a fault, as every lasting mark of a
// notice is (alertSpecs); ice for a mode chosen. The simulator and driving, which say what the whole panel is
// fed by rather than what is wrong, keep the top right (drawModeChips). The phone is sent the same (PhoneLink.h).
struct FlightChips {
  const char *attitude, *heading, *position, *terrain, *inhibit, *landing, *driving, *sim;
  // On the backup, or without one (AttitudeChain.h).
  const char *attitudeSource, *compassSource;
};
inline FlightChips flightChips(const Shown& s) {
  FlightChips c{};
  // Not while its own caution says it: the banner for its 8 s, then the chip for as long as it lasts.
  bool said = alerts.text && !strcmp(alerts.text, "ATT DISAGREE");
  c.attitude = positionKeeper.flying && (gpsAttitude.disagree || attitudeChain.differ) && !said ? "ATT DISAGREE" : nullptr;
  c.attitudeSource = attitudeChain.chip(millis());
  c.compassSource = s.hdg ? attitudeChain.compassChip(millis()) : nullptr;
  // The heading's references apart, or one left out (HeadingFusion.h): on the ground too, where a compass
  // that cannot be trusted is best found.
  c.heading = s.hdg ? headingFusion.chip() : nullptr;
  c.position = s.placeSource == PositionSource::DeadReckoning                   ? "DR"
               : positionKeeper.flying && s.placeSource == PositionSource::None ? "NO POSITION"
               : positionKeeper.flying && (gps.jammed() || gps.spoofed())      ? "GPS INTERFERENCE"
                                                                               : nullptr;
  c.sim = s.sim ? (paused ? "SIM PAUSED" : "SIM") : nullptr;
  // A failure is marked on the ground too, where the notice tells nothing: before the flight is when to
  // see it. So is the pilot's inhibit, in ice as a mode chosen is; a tap on it ends it.
  bool failed = terrainNotice.state == TerrainNotice::Failed || terrainSelfTest.result == TerrainSelfTest::Failed ||
                __atomic_load_n(&terrain::storeFailed, __ATOMIC_ACQUIRE);
  c.terrain = failed                                              ? "TERRAIN FAIL"
              : terrainNotice.state == TerrainNotice::Unavailable ? "TERRAIN N/A"
                                                                  : nullptr;
  c.inhibit = terrainInhibit ? "TERRAIN INHIBIT" : nullptr;
  // The pilot's forced landing (offersLandingHere): ice, a mode chosen; a tap on it ends it.
  c.landing = landingHere.on ? "LANDING HERE" : nullptr;
  // Driving, in a car (drivingMode, PanelState.h): never left on in an aircraft unseen. Ice, a mode chosen;
  // a tap on it ends it. Not sent to the phone, whose chips are the faults'.
  c.driving = drivingMode ? "DRIVING" : nullptr;
  return c;
}
// The alert log: every alert that has been on the banner and every entry of the alert list, each with when it
// came, when it went and for how long, since power-on, newest first, for the pilot to look back on: what was
// told while the eyes were elsewhere, and how long a fault has lasted. Kept in memory only, the last 64, in PSRAM
// (Psram.h): internal memory is the card's and the radio's.
// UTC seconds into the day: the receiver's while it gives the time, else carried on from the last it gave on the
// panel's own clock, so a lost fix, which takes the time with it, does not switch the log to the time since
// power-on mid-flight (17 December 2026: an event came at +0:02:25 and went at 15:02:23), nor stop the clock on the
// flight display. -1 before the receiver has given the time once. Read once a loop (AlertLog::step).
struct UtcClock {
  int32_t last = -1;
  uint32_t lastAt = 0;
  bool known() const { return last >= 0; }
  int32_t at(uint32_t now) const { return last < 0 ? -1 : int32_t((last + (now - lastAt) / 1000) % 86400); }
  int32_t read(const Shown& s, uint32_t now) {
    if (s.clock) {
      lastAt = now;
      return last = s.hour * 3600 + s.minute * 60 + s.second;
    }
    return at(now);
  }
};
UtcClock utcClock;
struct AlertEvent {
  char text[24];
  Tint tint;
  bool banner, open;            // Off the banner, or the list's; still up.
  uint32_t onAt, offAt;         // The panel's milliseconds.
  int32_t onClock, offClock;    // UTC seconds into the day; -1 without a clock.
};
struct AlertLog {
  static constexpr int capacity = 64;
  AlertEvent* events = nullptr;  // Taken at the first event.
  int count = 0, head = 0;       // The newest is at head - 1.
  const AlertEvent& newest(int i) const { return events[(head - 1 - i + 2 * capacity) % capacity]; }
  AlertEvent* openOne(const char* text, bool banner) {
    for (int i = 0; i < count; i++) {
      AlertEvent& e = events[(head - 1 - i + 2 * capacity) % capacity];
      if (e.open && e.banner == banner && !strcmp(e.text, text)) return &e;
    }
    return nullptr;
  }
  // Once a loop, after the alerts (stepPanel): opens what has come, closes what has gone.
  void step(const Shown& s, uint32_t now, const char* bannerText, Tint bannerTint, const FlightChips& c) {
    const int32_t clock = utcClock.read(s, now);
    if (!events && !(events = psram::makeArray<AlertEvent>(capacity))) return;  // No memory: no log.
    struct Up {
      const char* text;
      Tint tint;
      bool banner;
    };
    Up up[10];
    int ups = 0;
    if (bannerText) up[ups++] = {bannerText, bannerTint, true};
    for (const char* f : {c.attitude, c.attitudeSource, c.heading, c.compassSource, c.position, c.terrain})
      if (f) up[ups++] = {f, tint::Amber, false};
    for (const char* m : {c.inhibit, c.landing})
      if (m) up[ups++] = {m, tint::Ice, false};
    for (int i = 0; i < count; i++) {
      AlertEvent& e = events[(head - 1 - i + 2 * capacity) % capacity];
      if (!e.open) continue;
      bool still = false;
      for (int k = 0; k < ups && !still; k++) still = up[k].banner == e.banner && !strcmp(up[k].text, e.text);
      if (!still) e.open = false, e.offAt = now, e.offClock = clock;
    }
    for (int k = 0; k < ups; k++) {
      if (openOne(up[k].text, up[k].banner)) continue;
      AlertEvent& e = events[head];
      e = AlertEvent{};
      snprintf(e.text, sizeof(e.text), "%s", up[k].text);
      e.tint = up[k].tint;
      e.banner = up[k].banner;
      e.open = true;
      e.onAt = now ? now : 1;
      e.onClock = clock;
      e.offClock = -1;
      head = (head + 1) % capacity;
      if (count < capacity) count++;
    }
  }
};
AlertLog alertLog;
inline Tint alertTint(PanelAlerts::Level level) {
  return level == PanelAlerts::Warning ? tint::Red : level == PanelAlerts::Caution ? tint::Amber : tint::Ice;
}
// A length of time as a clock reads it: 0:42, 12:05, 1:02:33.
inline const char* durationText(uint32_t ms) {
  uint32_t t = ms / 1000;
  return t < 3600 ? fmt("%u:%02u", unsigned(t / 60), unsigned(t % 60))
                  : fmt("%u:%02u:%02u", unsigned(t / 3600), unsigned(t / 60 % 60), unsigned(t % 60));
}
// When an event came or went: on the UTC clock while there was one, else after power-on with a plus.
inline const char* eventTime(int32_t clock, uint32_t at) {
  if (clock >= 0) return fmt("%02d:%02d:%02d", int(clock / 3600), int(clock / 60 % 60), int(clock % 60));
  uint32_t t = at / 1000;
  return fmt("+%u:%02u:%02u", unsigned(t / 3600), unsigned(t / 60 % 60), unsigned(t % 60));
}

// The alert list, at the top left of the outside view, under the heading strip: each fault and mode up now, one
// row each, with how long it has been up, so the time in a condition (dead reckoning, a compass out) is read off.
// One flat panel, rows sharing hairlines; a bar of the row's colour at its left. A tap on a fault's row opens
// the log; a mode's row ends the mode, as its chip did. A small key with a clock face at its head opens the log
// whatever is up, faint while nothing is.
constexpr int alertListX = stripLeft + 8, alertListY = 62, alertRowH = 22;
struct ListRow {
  const char* text;
  Tint tint;
  Action action;
};
// A row whose words the banner says now is left out until the banner goes: said once, in the middle. Its time
// still runs from when it came.
inline int alertListRows(const FlightChips& c, ListRow* rows, const char* banner) {
  int n = 0;
  for (const char* f : {c.attitude, c.attitudeSource, c.heading, c.compassSource, c.position, c.terrain})
    if (f && !(banner && !strcmp(f, banner))) rows[n++] = {f, tint::Amber, OpenAlertLog};
  if (c.inhibit) rows[n++] = {c.inhibit, tint::Ice, EndTerrainInhibit};
  if (c.landing) rows[n++] = {c.landing, tint::Ice, NotLandingHere};
  return n;
}
// A clock face with a hand turned back: the log.
void historyGlyph(float cx, float cy, uint16_t c, unsigned a = opaque) {
  circle(cx, cy, 6.5f, c, a, 1.1f);
  stroke(cx, cy, cx, cy - 4, 1.1f, c, a);
  stroke(cx, cy, cx + 3, cy + 1.5f, 1.1f, c, a);
}
// With no attitude from the pod or the panel: the turn GPS still knows (GpsTurn.h), as a turn indicator, a bar
// from a centre. Amber as the banner under it is, headed GPS TURN, and never a horizon: no sky, no ground, no
// pitch. The marks are a standard-rate turn, 3 degrees a second, and twice it. The bank in words is what a
// coordinated turn like this one has, to 5 degrees, as it is worth no more. Gone with the GPS.
constexpr int gpsTurnW = 340, gpsTurnTop = 118, gpsTurnH = 112;
void drawGpsTurn() {
  const GpsTurn& t = gpsTurn;
  if (!t.known() || !rowsVisible(gpsTurnTop, gpsTurnTop + gpsTurnH)) return;
  constexpr int left = CX - gpsTurnW / 2, base = gpsTurnTop + 66;
  constexpr float perDps = 24, most = 6.8f;
  fill(left, gpsTurnTop, gpsTurnW, gpsTurnH, rgb(0x0E131C));
  box(left, gpsTurnTop, gpsTurnW, gpsTurnH, white, 12, 1);
  // The box stands where the ATTITUDE banner would, so it says that too: the caution goes once it is
  // acknowledged, and that there is no horizon must not go with it.
  label(CX, gpsTurnTop + 18, "NO ATTITUDE " DOT " GPS TURN", amber, Centre, 1);
  for (int d : {-6, -3, 3, 6}) {
    int x = CX + int(d * perDps);
    fill(x - 1, base - 12, 2, 24, abs(d) == 3 ? ink : dim);
    text(b12, x, base - 18, abs(d) == 3 ? "STD" : "2x", dim, Centre);
  }
  float rate = t.turning() ? fmaxf(-most, fminf(most, t.rateDps)) : 0;
  int x = CX + int(lroundf(rate * perDps));
  if (x < CX - 6) {
    fill(x + 8, base - 6, CX - x - 8, 12, amber);
    const float tip[] = {float(x - 3), float(base), float(x + 9), float(base - 11), float(x + 9), float(base + 11)};
    polygon(tip, 3, amber);
  } else if (x > CX + 6) {
    fill(CX, base - 6, x - 8 - CX, 12, amber);
    const float tip[] = {float(x + 3), float(base), float(x - 9), float(base - 11), float(x - 9), float(base + 11)};
    polygon(tip, 3, amber);
  }
  fill(CX - 1, base - 18, 3, 36, white);
  int bank = int(lroundf(fabsf(t.bankDeg) / 5)) * 5;
  const char* words = !t.turning() ? "NOT TURNING"
                      : bank ? fmt("TURNING %s " DOT " ABOUT %d" DEG " BANK", t.rateDps < 0 ? "LEFT" : "RIGHT", bank)
                             : fmt("TURNING %s", t.rateDps < 0 ? "LEFT" : "RIGHT");
  text(b15s, CX, gpsTurnTop + gpsTurnH - 10, words, ink, Centre);
}
void drawAlertList(const FlightChips& c) {
  ListRow rows[8];
  int n = alertListRows(c, rows, alerts.text);
  constexpr int x = alertListX, y = alertListY, key = alertRowH;
  // The log's key, always at the list's head, so the log opens whatever is up: as quiet as anything on the view
  // while nothing is, there for whoever looks for it; with rows beside it, of a piece with them.
  target(x - 8, y - 6, key + 7 + (n ? 0 : 8), key + 12, OpenAlertLog);
  if (rowsVisible(y, y + key)) {
    box(x, y, key, key, night, n ? 24 : 14);
    box(x, y, key, key, white, n ? 6 : 4, 1);
    historyGlyph(x + key / 2.f, y + key / 2.f, n ? dim : faint);
  }
  if (!n) return;
  // The rows, sharing the key's right edge, as wide as the longest words and the longest time need: an hour
  // in a condition takes more room than minutes.
  const char* times[6];
  int lx = x + key - 1, wordsW = 0, timeW = textWidth(k14, "00:00");
  for (int i = 0; i < n; i++) {
    const AlertEvent* e = alertLog.openOne(rows[i].text, false);
    times[i] = e ? durationText(frameNow - e->onAt) : "";
    int ww = textWidth(b12, rows[i].text, 1.3f), tw = textWidth(k14, times[i]);
    if (ww > wordsW) wordsW = ww;
    if (tw > timeW) timeW = tw;
  }
  int w = 12 + wordsW + 14 + timeW + 10;
  int h = n * alertRowH;
  // Each row's touch is its height, and more above the first and below the last, as a chip's was.
  for (int i = 0; i < n; i++) {
    int above = i ? 0 : 6, below = i == n - 1 ? 8 : 0;
    target(lx, y + i * alertRowH - above, w + 8, alertRowH + above + below, rows[i].action);
  }
  if (!rowsVisible(y, y + h)) return;
  box(lx, y, w, h, night, 24);
  box(lx, y, w, h, white, 6, 1);
  for (int i = 0; i < n; i++) {
    int ry = y + i * alertRowH, mid = ry + alertRowH / 2;
    if (i) fill(lx + 1, ry, w - 2, 1, white, 5);
    fill(lx + 1, ry + 1, 2, alertRowH - 1 - (i == n - 1), rows[i].tint);
    textMid(b12, lx + 12, mid + 1, rows[i].text, rows[i].tint, Left, 1.3f);
    textMid(k14, lx + w - 10, mid, times[i], dim, Right);
  }
}
// The top right keeps what the whole panel is fed by: the simulator, in ice, a mode chosen; driving, in ice, a
// tap on it ends it.
void drawModeChips(const FlightChips& c) {
  int chipY = 66;
  for (const char* each : {c.driving, c.sim}) {
    if (!each) continue;
    int w = textWidth(b12, each, 1.3f) + 16;
    if (rowsVisible(chipY, chipY + 20)) {
      box(684 - w, chipY, w, 20, night, 24);
      box(684 - w, chipY, w, 20, ice, 20, 1);
      label(692 - w, chipY + 14, each, ice);
    }
    if (each == c.driving) target(684 - w - 8, chipY - 8, w + 16, 36, EndDriving);
    chipY += 24;
  }
}
// The log's sheet, over the outside view from the top left: a title, a row of column heads, a page of events,
// newest first, and its keys. Times on the UTC clock, or after power-on with a plus when there was no clock. An
// event still up reads NOW and its length runs; one gone is written fainter, its times dim. A touch off it shuts
// it and does nothing else; one on it, off its keys, does nothing (touchDown, PanelActions.h).
bool alertLogOpen = false;
int alertLogPage = 0;
constexpr int alertLogX = stripLeft, alertLogY = 60, alertLogW = 400, alertLogH = 286, alertLogRows = 8;
void drawAlertLog() {
  if (!alertLogOpen || page != Instrument || menu.open) return;
  constexpr int x = alertLogX, y = alertLogY, w = alertLogW, h = alertLogH;
  constexpr int headY = y + 32, rowY = headY + 22, keyH = 36, keyY = y + h - 8 - keyH;
  constexpr int onX = x + 196, offX = x + 268;
  int pages = alertLog.count ? (alertLog.count + alertLogRows - 1) / alertLogRows : 1;
  if (alertLogPage >= pages) alertLogPage = pages - 1;
  // Its keys first, so every pass of the frame has them.
  int kw = (w - 16 + 2) / 3;
  key(x + 8, keyY, kw, keyH, "Newer", AlertLogPage, 0, alertLogPage > 0 ? Plain : Disabled);
  key(x + 8 + kw - 1, keyY, kw, keyH, "Older", AlertLogPage, 1, alertLogPage + 1 < pages ? Plain : Disabled);
  key(x + 8 + 2 * (kw - 1), keyY, w - 16 - 2 * (kw - 1), keyH, "Close", CloseAlertLog, 0, Selected);
  if (!rowsVisible(y, y + h)) return;
  // Under the keys, which were drawn first for their targets: the sheet, then the keys again over it.
  fill(x, y, w, h, rgb(0x060B12));
  edge(x, y, w, h, white, hair);
  label(x + 14, y + 21, "ALERT LOG");
  const char* clock = utcClock.known() ? "UTC" : "+ SINCE POWER-ON";
  label(x + w - 14, y + 21, pages > 1 ? fmt("%s " DOT " %d / %d", clock, alertLogPage + 1, pages) : clock, faint, Right);
  fill(x + 1, headY, w - 2, 1, white, 5);
  label(x + 14, headY + 15, "ALERT", faint);
  label(onX, headY + 15, "ON", faint);
  label(offX, headY + 15, "OFF", faint);
  label(x + w - 14, headY + 15, "FOR", faint, Right);
  if (!alertLog.count)
    textMid(b13, x + w / 2, rowY + alertLogRows * alertRowH / 2, "Nothing has been told since power-on", faint, Centre);
  for (int r = 0; r < alertLogRows; r++) {
    int i = alertLogPage * alertLogRows + r;
    if (i >= alertLog.count) break;
    const AlertEvent& e = alertLog.newest(i);
    int ry = rowY + r * alertRowH, mid = ry + alertRowH / 2;
    fill(x + 1, ry, w - 2, 1, white, 4);
    uint16_t figures = e.open ? ink : dim;
    {
      Clip words(x + 14, ry, onX - 10 - x - 14, alertRowH);
      textMid(b13, x + 14, mid + 1, e.text, e.tint, Left, 0, e.open ? opaque : 18);
    }
    textMid(k14, onX, mid, eventTime(e.onClock, e.onAt), figures, Left);
    if (e.open)
      label(offX, mid + 5, "NOW", e.tint);
    else
      textMid(k14, offX, mid, eventTime(e.offClock, e.offAt), figures, Left);
    textMid(k14, x + w - 14, mid, durationText((e.open ? frameNow : e.offAt) - e.onAt), figures, Right);
  }
  key(x + 8, keyY, kw, keyH, "Newer", AlertLogPage, 0, alertLogPage > 0 ? Plain : Disabled);
  key(x + 8 + kw - 1, keyY, kw, keyH, "Older", AlertLogPage, 1, alertLogPage + 1 < pages ? Plain : Disabled);
  key(x + 8 + 2 * (kw - 1), keyY, w - 16 - 2 * (kw - 1), keyH, "Close", CloseAlertLog, 0, Selected);
}
// The wind, under the wings. It matters most hand flying, eyes on the middle of the screen, so it is written
// there, as the two parts a pilot flies by, in quiet figures as the pitch beside the right wing is
// (drawAttitudeFigures): under the left wing the headwind, its arrow down (the air coming at the aircraft, as a
// G1000 draws it), or the tailwind, its arrow up; under the right wing the crosswind, its arrow the way the air
// goes across. Whole knots, each moved only once it is a knot from what is written; under a knot it reads 0,
// with no arrow. The two never trade places. In flight, from a learned wind of 3 kt until it is under 2 kt;
// they fade in and out, never blink. Only a recovery fades them, as it does the director's box; the path
// marker and the box are drawn over them. What fades out is the last wind shown.
float windLit = 0, windShownKt = 0, windShownAngle = 0;
bool windOn = false;
uint32_t windLitAt = 0;
float windHeadKept = NAN, windCrossKept = NAN;
// In the groove under each wing: from just outboard of where the wing turns down, outward, their middle just
// below the wing's drop, so the bend and the figure sit together.
constexpr int windFigureIn = int(wingIn) + 4, windFigureY = CY + 12, windArrowW = 10;
// Once a frame, whichever band comes first.
void stepWind(const Shown& s) {
  if (windLitAt == frameNow) return;
  const PositionKeeper& k = positionKeeper;
  float kt = k.windKt(), nose = trueHeadingOf(s);
  // Not while driving (drivingMode): the car is on the ground, and its airspeed against the GPS is no wind aloft.
  windOn = k.flying && !drivingMode && k.windKnown() && isfinite(kt) && isfinite(nose) && !powerOn.running &&
           kt >= (windOn ? 2 : 3);
  float dt = windLitAt ? fminf(.2f, (frameNow - windLitAt) * .001f) : 0;
  windLitAt = frameNow;
  windLit = fmaxf(0, fminf(1, windLit + (windOn ? dt / .6f : -dt / .4f)));
  if (windOn) {
    windShownKt = kt;
    windShownAngle = remainderf(atan2f(k.windEastKt, k.windNorthKt) / 0.0174532925f - nose, 360);
  }
}
// The headwind, positive, and the crosswind, positive blowing to the right (from the left), as written.
inline long windHeadKt() {
  return steadyFigure(windHeadKept, -windShownKt * cosf(windShownAngle * 0.0174532925f), 1);
}
inline long windCrossKt() {
  return steadyFigure(windCrossKept, windShownKt * sinf(windShownAngle * 0.0174532925f), 1);
}
// A figure's place: `side` −1 the headwind's, under the left wing, 1 the crosswind's, each from the bend outward.
inline void windFigure(int side, long value, int& x, int& w) {
  w = (value ? windArrowW + 4 : 0) + textWidth(b15, fmt("%ld", value));
  x = side < 0 ? CX - windFigureIn - w : CX + windFigureIn;
}
inline float windFigureLit() { return smoothStep(windLit) * (1 - boxUpset()); }
// Whether the figures, while they show, cover any of a box: the pitch ladder leaves out a rung they would cut.
bool windCovers(int x0, int y0, int x1, int y1) {
  if (windFigureLit() <= .3f || y1 < windFigureY - 9 || y0 > windFigureY + 9) return false;
  for (int side = -1; side <= 1; side += 2) {
    int x, w;
    windFigure(side, side < 0 ? labs(windHeadKt()) : labs(windCrossKt()), x, w);
    if (x1 >= x - 4 && x0 <= x + w + 4) return true;
  }
  return false;
}
// An arrow the way the air goes, `dx`, `dy` its direction on the screen: drawn as the wings are, a line with
// a dark halo. `reach` half its length.
void windArrow(float cx, float cy, float dx, float dy, unsigned a, float reach = 5.5f) {
  const float head = 3.6f;
  float tx = cx - dx * reach, ty = cy - dy * reach, hx = cx + dx * reach, hy = cy + dy * reach;
  for (int pass = 0; pass < 2; pass++) {
    float hw = pass ? 1.1f : 2.6f;
    uint16_t c = pass ? ink : night;
    unsigned pa = pass ? a : a * 19 / 32;
    stroke(tx, ty, hx, hy, hw, c, pa);
    stroke(hx, hy, hx - dx * head - dy * head, hy - dy * head + dx * head, hw, c, pa);
    stroke(hx, hy, hx - dx * head + dy * head, hy - dy * head - dx * head, hw, c, pa);
  }
}
void drawWindUnderWings() {
  float lit = windFigureLit();
  if (lit <= .01f || !rowsVisible(windFigureY - 9, windFigureY + 9)) return;
  long head = windHeadKt(), cross = windCrossKt();
  for (int side = -1; side <= 1; side += 2) {
    long value = side < 0 ? labs(head) : labs(cross);
    int x, w;
    windFigure(side, value, x, w);
    // Under the alert's banner or its line, gone: the alert has the pilot first.
    if (alertCovers(x - 2, windFigureY - 9, x + w + 2, windFigureY + 9)) continue;
    unsigned a = unsigned(lit * 28), shadow = unsigned(lit * 16);
    int fx = x;
    if (value) {
      float cx = x + windArrowW / 2.f;
      if (side < 0) windArrow(cx, windFigureY, 0, head > 0 ? 1 : -1, a);  // Down, coming at the aircraft: a headwind.
      else windArrow(cx, windFigureY, cross > 0 ? 1 : -1, 0, a);
      fx += windArrowW + 4;
    }
    const char* figure = fmt("%ld", value);
    textMid(b15, fx + 1, windFigureY + 1, figure, night, Left, 0, shadow);
    textMid(b15, fx, windFigureY, figure, ink, Left, 0, a);
  }
}
// The whole wind on the heading strip: its speed at the bearing it comes from, on the scale's edge where the bugs
// are, moving with the scale as they do, so where it stands says where the wind is from; no arrow. Past the strip's
// reach it is held at that end with the strip's pointer for a mark beyond it, as a bug is, its speed inward of it.
// Under the heading box's pointer it fades, the headwind being under the left wing. While the wind is shown under
// the wings, fading with them; drawn under the bugs. Its place on the scale: NAN while it is not shown.
constexpr int stripWindY = 31;
float stripWindX(const Shown& s, bool& pegged) {
  stepWind(s);
  pegged = false;
  if (windLit <= .01f) return NAN;
  float from = remainderf(windShownAngle + 180, 360);
  pegged = fabsf(from) > stripReach;
  return CX + fmaxf(-stripReach, fminf(stripReach, from)) * HPD;
}
void drawStripWind(const Shown& s) {
  bool pegged;
  float x = stripWindX(s, pegged);
  if (!isfinite(x) || !rowsVisible(stripWindY - 8, stripWindY + 8)) return;
  unsigned a = unsigned(smoothStep(windLit) * fmaxf(0, fminf(1, (fabsf(x - CX) - 8) / 12)) * opaque);
  if (!a) return;
  const char* kt = fmt("%ld", lroundf(windShownKt));
  int numW = textWidth(k14, kt), w = numW + 3 + textWidth(b12, "KT", 1), at;
  if (pegged) {
    float d = x > CX ? 1 : -1;
    const float arrow[] = {x + 6 * d, 31, x - 3 * d, 26, x - 3 * d, 36};  // As stripBug's.
    polygon(arrow, 3, dim, a);
    at = d > 0 ? int(x) - 7 - w : int(x) + 7;
  } else
    at = int(lroundf(x)) - numW / 2;
  int end = textMid(k14, at, stripWindY, kt, ink, Left, 0, a);
  textMid(b12, end + 3, stripWindY + 1, "KT", dim, Left, 1, a);
}
// The load factor, beside the speed's reading in a pill of its own under the trend's, only when it says
// something: from 1.3 G up and 0.5 G down. Ink while normal, amber from 80 % of a limit load, and the whole
// pill a red plate at the limit (loadRange, PanelActions.h).
void drawLoad(const Shown& s) {
  if (!s.loadPill || powerOn.running || !rowsVisible(loadPillY, loadPillY + vsPillH)) return;
  bool critical = loadRange == LoadCritical, caution = loadRange == LoadCaution;
  const char* figure = loadFigure(s.g);
  int x = iasPillLeft, w = loadPillWidth(s.g), mid = loadPillY + vsPillH / 2;
  if (critical)
    rounded(x, loadPillY, w, vsPillH, 5, warningRed);
  else {
    rounded(x, loadPillY, w, vsPillH, 5, rgb(0x03060B), 24);
    rounded(x, loadPillY, w, vsPillH, 5, white, 5, 1);
  }
  int end = textMid(k17, x + 10, mid, figure, critical ? white : caution ? amber : ink);
  textMid(b12, end + 4, mid + 1, "G", critical ? white : caution ? amber : dim, Left, 1.3f);
}

// ---- Alerts ---------------------------------------------------------------------------------
enum BannerStyle { WarningBanner, CautionBanner, AdvisoryBanner };
// Returns the banner's width. A warning that has only just appeared flashes twice.
// `cx` is its middle: the screen's, but for the profile, whose keys' row has less room.
int banner(int y, const char* title, BannerStyle style, const Font& font = b20, bool flash = false, int cx = CX) {
  if (!title || !*title) return 0;
  float tracking = font.size * .13f;
  int w = textWidth(font, title, tracking) + 44, h = font.size + 19, x = cx - w / 2;
  if (!rowsVisible(y, y + h)) return w;
  if (style == WarningBanner) {
    box(x, y, w, h, flash ? white : warningRed);
    textMid(font, cx, y + h / 2, title, flash ? warningRed : white, Centre, tracking);
  } else {
    // A caution in amber, an advisory in ice, as their lines are: one colour for each level.
    uint16_t c = style == CautionBanner ? amber : ice;
    box(x, y, w, h, night, 27);
    box(x, y, w, h, c, opaque, style == CautionBanner ? 2 : 1);
    textMid(font, cx, y + h / 2, title, c, Centre, tracking);
  }
  return w;
}
// One chevron centred on (cx, cy), pointing along (ax, ay): `reach` from tail to tip, `spread`
// to each side, `weight` thick.
inline void chevron(float cx, float cy, float ax, float ay, float reach, float spread, float weight, uint16_t c, unsigned a) {
  auto at = [&](float along, float across, float& x, float& y) {
    x = cx + ax * along - ay * across;
    y = cy + ay * along + ax * across;
  };
  float back = -(reach + weight) / 2, tip = back + reach;
  for (int side = -1; side <= 1; side += 2) {
    float arm[8];
    at(back, side * spread, arm[0], arm[1]);
    at(back + weight, side * spread, arm[2], arm[3]);
    at(tip + weight, 0, arm[4], arm[5]);
    at(tip, 0, arm[6], arm[7]);
    polygon(arm, 4, c, a);
  }
}
// What the glide last said (GlideScreen.h), where an alert would be and only while there is
// none: a sentence, said once, that fades in and out. Green-edged for news, amber for a caution.
void drawGlideNotice(int y, int cx = CX) {
  const glide::Panel& p = *glide::panel;
  uint32_t age = frameNow - p.noticeAt;
  constexpr int h = 34;
  constexpr uint32_t shownMs = 8000;
  if (!p.notice[0] || age >= shownMs || !rowsVisible(y, y + h)) return;
  unsigned alpha = unsigned(fminf(1, fminf(age / 200.f, (shownMs - float(age)) / 600)) * opaque);
  int w = textWidth(b15s, p.notice) + 40, x = cx - w / 2;
  box(x, y, w, h, night, alpha * 28 / 32);
  box(x, y, w, h, p.noticeCaution ? amber : good, alpha * (p.noticeCaution ? 32 : 18) / 32, p.noticeCaution ? 2 : 1);
  textMid(b15s, cx, y + h / 2, p.notice, p.noticeCaution ? amber : ink, Centre, 0, alpha);
  // What it says is acted on in Emergency: another field, or End glide.
  if (p.active) target(x - 6, y - 6, w + 12, h + 12, OpenEmergency);
}
// Why a caution or an advisory is up, in a few words under its banner: what the panel measured and
// what it held it to, so the pilot can judge it at a glance without a page to open. The banner keeps
// the familiar word and its voice; this line only explains. A warning has none: it says what to do,
// and nothing is to be read before doing it. nullptr when there is nothing to add.
// TERRAIN N/A's line says " · laser below" while the laser still watches the ground. Near the top of its
// reach the laser's return comes and goes several times a second, and the line changed with it 34 times in
// 7 s (Flights: abn-gps-final). So it is as the laser is when the alert comes up, and after that follows the
// laser only once it has had, or has lacked, the height box for 2 s.
struct LaserBelowNote {
  static constexpr uint32_t holdMs = 2000;
  bool said = false, begun = false;
  uint32_t alertSince = 0, otherSince = 0;  // The alert it was begun for, and since when the laser says otherwise.
  bool update(bool watching, uint32_t alertBegan, uint32_t now) {
    if (!begun || alertBegan != alertSince) {
      begun = true;
      alertSince = alertBegan;
      said = watching;
      otherSince = 0;
    } else if (watching == said)
      otherSince = 0;
    else if (!otherSince)
      otherSince = now ? now : 1;
    else if (now - otherSince >= holdMs)
      said = watching, otherSince = 0;
    return said;
  }
} laserBelowNote;
const char* alertDetailNow();
// An alert kept up past its condition (PanelAlerts::keepUp) keeps its last line: the figures it was up for,
// not ones worked out since. GLIDEPATH, kept its 2 s with the aircraft back on the path, read "0 ft below the
// path" and then "-10 ft below the path".
const char* alertDetail() {
  static char last[96], lastFor[24];
  static uint32_t lastSince = 0, figuresSince = 0;
  // Each showing of an alert starts its figures afresh: none is held from the time before.
  if (alerts.since != figuresSince) detailFigures = DetailFigures{}, figuresSince = alerts.since;
  bool mine = alerts.text && *last && !strcmp(alerts.text, lastFor);
  if (mine && alerts.keptPast && lastSince == alerts.since && alerts.level != PanelAlerts::Warning) return last;
  if (const char* line = alertDetailNow()) {
    snprintf(last, sizeof(last), "%s", line);
    snprintf(lastFor, sizeof(lastFor), "%s", alerts.text);
    lastSince = alerts.since;
    return last;
  }
  bool kept = mine && alerts.level != PanelAlerts::Warning;
  return kept ? last : nullptr;
}
// The ground caution's line while the director flies its escape: the way out, in the alert that says why
// the box has turned amber or red and is leading away from what was selected, from the moment the escape
// begins until it ends (PanelAlerts::carried). Short, and only what the box cannot show: which way, the
// power, and where the climb may stop. The bank and the pitch are the box's.
//   "Climb · full power", and "Climb to 6,500 · full power" once the panel knows the altitude where level
//   flight keeps the caution's clearance and 100 ft more (FlightDirector::escapeLevelFt): where the escape
//   can end, and the altitude it will leave selected
//   "Turn right · 30° bank · full power" until the half turn is round, then the climb's words
//   gliding, "Turn right · 30° bank", then "Wings level · best glide"; no heading, "No heading · wings level"
const char* escapeLine(DetailFigures& f) {
  const Shown& s = shown;
  bool gliding = director.vertical == FlightDirector::Glide || glide::panel->active;
  if (director.escape == FlightDirector::EscapeTurn) {
    if (!s.hdg) return "No heading " DOT " wings level";
    float toGo = director.escapeToGo(s.heading);
    if (toGo > 10 && toGo < 350)
      return fmt("Turn %s " DOT " %ld" DEG " bank%s", director.escapeSide < 0 ? "left" : "right",
                 lroundf(FlightDirector::escapeBank), gliding ? "" : " " DOT " full power");
  }
  if (gliding) return "Wings level " DOT " best glide";
  // To the next hundred, steady: it moves only once the altitude asked for is 75 ft from the one shown.
  if (isfinite(director.escapeLevelFt) && s.alt) {
    long to = steadyFigure(f.escapeLevelFt, director.escapeLevelFt + 50, 100);
    if (to > s.altFt + 50) return fmt("Climb to %s " DOT " full power", thousands(to));
  } else
    f.escapeLevelFt = NAN;
  return "Climb " DOT " full power";
}
const char* alertDetailNow() {
  const char* t = alerts.text;
  DetailFigures& f = detailFigures;
  const Shown& s = shown;
  if (!t || alerts.level == PanelAlerts::Warning) return nullptr;
  auto is = [&](const char* name) { return !strcmp(t, name); };
  if ((is("TERRAIN") || is("OBSTACLE")) && director.escaping()) return escapeLine(f);
  if ((is("TERRAIN") || is("OBSTACLE")) && terrainLook.looking && isfinite(terrainLook.cautionFt)) {
    const char* phase = clearance::phaseName(clearance::Phase(terrainLook.phase));
    char first[16];
    snprintf(first, sizeof(first), "%s", phase);
    first[0] = char(toupper(first[0]));
    return fmt("%s " DOT " %s ft clearance", first,
               thousands(steadyFigure(f.clearanceFt, terrainLook.cautionFt, 10)));
  }
  // The look-ahead blind, the laser's closure standing in (PanelAlerts::laserClosure): what it sees, through
  // the second the caution is held after the laser's own hold ends.
  if (is("TERRAIN") && isfinite(alerts.closureShownFpm))
    return alerts.closureShownFpm > 0
               ? fmt("Laser " DOT " ground closing %s fpm", thousands(lroundf(alerts.closureShownFpm)))
               : "Laser " DOT " ground no longer closing";
  if (is("TERRAIN") || is("OBSTACLE")) return is("TERRAIN") ? "Ground ahead" : "Obstacle ahead";
  if (is("SINK RATE") && s.vs && isfinite(s.gpsAglFt))
    return fmt("%s fpm down " DOT " %s ft above ground",
               thousands(steadyFigure(f.sinkFpm, fabsf(s.vsFpm), 50)),
               thousands(steadyFigure(f.sinkHeightFt, s.gpsAglFt, 10)));
  if (is("DON'T SINK") && s.alt && isfinite(alerts.highestFt))
    return fmt("%ld ft lost in the climb-out", steadyFigure(f.lostFt, alerts.highestFt - s.altFt, 10));
  // Below a step-down fix's altitude on the final: how far, and until where it holds.
  if (is("ALTITUDE") && s.alt && alerts.belowStep)
    return fmt("%s ft below %s until %s", thousands(steadyFigure(f.belowStepFt, alerts.stepFloorFt - s.altFt, 10)),
               thousands(lroundf(alerts.stepFloorFt)), *alerts.stepFix ? alerts.stepFix : "the step");
  // Off the altitude held on the director: which way, and the altitude to go back to.
  if (is("ALTITUDE") && s.alt && director.on) {
    long off = steadyFigure(f.offAltitudeFt, s.altFt - director.selectedAltitude, 10);
    return fmt("%s ft %s %s", thousands(labs(off)), off < 0 ? "below" : "above",
               thousands(director.selectedAltitude));
  }
  if (is("GLIDEPATH") && s.alt && isfinite(approachPathFt()))
    return fmt("%s ft below the path",
               thousands(steadyFigure(f.belowPathFt, approachPathFt() - s.altFt, 10)));
  if ((is("AIRSPEED LOW") || is("APPROACHING STALL")) && aircraft.stallKt > 0) {
    // The stall speed it is judged by: take-off flaps' in the take-off climb, flaps up's after.
    // The load to a tenth of a g, steady, and the stall speed for the load as written: taken from the load
    // as it came, "at 1.1 g" came and went at 1.05 g and the speed moved a knot with every hundredth.
    float n = alerts.heldLoad(), stall = alerts.wingStallKt(aircraft.stallKt, aircraft.flapsStallKt);
    const char* flaps = alerts.takeoffFlaps ? "Take-off flap" : "Flaps-up";
    if (!isfinite(n)) f.loadG = NAN;
    float g = isfinite(n) ? steadyValue(f.loadG, n, .1f) : NAN;
    if (g > 1.05f) return fmt("%s stall %ld kt at %.1f g", flaps, lroundf(stall * sqrtf(g)), g);
    return fmt("%s stall %ld kt", flaps, lroundf(stall));
  }
  // The attitude cautions: the attitude, and the limit it is past.
  // The nose as it is, up or down by its sign: a caution kept its 2 s after the nose came back read "Nose -1
  // degrees down".
  if ((is("PITCH HIGH") || is("PITCH LOW")) && s.att) {
    long nose = steadyFigure(f.noseDeg, s.pitch, 1),
         limit = lroundf(is("PITCH HIGH") ? PanelAlerts::pitchHighDeg : PanelAlerts::pitchLowDeg);
    if (!nose) return fmt("Nose level " DOT " limit %ld" DEG, limit);
    return fmt("Nose %ld" DEG " %s " DOT " limit %ld" DEG, labs(nose), nose > 0 ? "up" : "down", limit);
  }
  if (is("BANK ANGLE") && s.att) {
    long bank = steadyFigure(f.bankDeg, s.bank, 1);
    return fmt("Bank %ld" DEG " %s " DOT " limit %ld" DEG, labs(bank), bank < 0 ? "left" : "right",
               lroundf(PanelAlerts::bankAngleDeg));
  }
  if (is("CAUTION SPEED") && s.ias && aircraft.cautionKt > 0)
    return fmt("%ld kt " DOT " VNO %ld kt", steadyFigure(f.speedKt, s.iasKt, 1), lroundf(aircraft.cautionKt));
  if (is("ALT DISAGREE")) {
    if (staticVote.podStuck) return "GPS sides with the cabin " DOT " cabin static in use";
    if (staticVote.cabinStuck) return "GPS sides with the pod's static";
    return "Static ports apart " DOT " cross-check GPS altitude";
  }
  if (is("IAS DISAGREE")) {
    float gap = positionKeeper.airspeedGapKt;
    float ratio = shown.tas ? airTemp.ratio : NAN;  // True over indicated, here.
    if (isfinite(gap) && ratio > 0)  // The GPS's true airspeed, back to an indicated one.
      return fmt("GPS and wind say %ld kt " DOT " fly pitch and power",
                 steadyFigure(f.gpsSpeedKt, fmaxf(0, (shown.tasKt - gap) / ratio), 5));  // To 5 kt.
    return "Fly pitch and power";
  }
  if (is("ATTITUDE FAIL"))
    return gpsTurn.known() ? "No attitude " DOT " fly the standby or centre the bar"
                           : "No attitude data " DOT " fly the standby";
  if (is("POD LOST")) return "No airspeed or laser height";
  if (is("AIRSPEED FAIL")) {
    float least = podBoardFresh ? podBoard.atLeastKt() : NAN;
    if (isfinite(least)) return fmt("Past the airspeed sensor's range " DOT " over %ld kt", lroundf(floorf(least)));
    return podBoard.airState == PodLink::AirApart ? "Airspeed sensors disagree " DOT " no stall warning"
                                                  : "No airspeed " DOT " no stall warning";
  }
  // No voltage here: a line's figures are flight figures (alerting.md, Its line). It is in Settings, Systems.
  if (is("POD BATTERY")) return "Pod cell low " DOT " the laser stops before the pod";
  if (is("ATT DISAGREE")) {
    if (attitudeChain.differ && !gpsAttitude.disagree) return "Pod and panel differ " DOT " fly the standby";
    const GpsAttitude& g = gpsAttitude;
    if (isfinite(g.bankError) && isfinite(g.bank)) {
      long bank = steadyFigure(f.gpsBankDeg, g.bank, 1);
      return fmt("GPS says %ld" DEG " %s bank", labs(bank), bank < 0 ? "left" : bank > 0 ? "right" : "of");
    }
    return "Pitch outside the flight path";
  }
  // The premature descent: the height it is judged by, and how far out.
  if (is("TOO LOW") && alerts.tooLow && isfinite(alerts.lowFt))
    return fmt(alerts.lowByRunway ? "%ld ft over the runway " DOT " %.1f NM out"
                                  : "%ld ft above ground " DOT " %.1f NM from the runway",
               10 * lroundf(alerts.lowFt / 10), alerts.lowNm);
  if (is("TERRAIN TEST OK")) return "Alert rules " DOT " phrases " DOT " store checked";
  if (is("TERRAIN FAIL") && terrainSelfTest.result == TerrainSelfTest::Failed)
    return fmt("Self-test failed " DOT " %s", terrainSelfTest.failure);
  if (is("TERRAIN FAIL") && terrain::storeFault) return fmt("The store failed its checks " DOT " %s", terrain::storeFault);
  if (is("TERRAIN N/A") || is("TERRAIN FAIL")) {
    static char why[72];
    snprintf(why, sizeof(why), "%s", TerrainNotice::reason(terrainNotice.why));
    why[0] = char(toupper(why[0]));
    // In the air with the laser returning, its closure still watches the ground below (PanelAlerts.h).
    bool watching = s.heightSource == HeightSource::Laser && airGroundState.state == AirGround::Airborne;
    if (why[0] && is("TERRAIN N/A") && laserBelowNote.update(watching, alerts.since, frameNow))
      snprintf(why + strlen(why), sizeof(why) - strlen(why), " " DOT " laser below");
    return why[0] ? why : "Terrain and obstacle alerts off";
  }
  if (is("TERRAIN AVAILABLE")) return "Terrain and obstacle alerts back";
  // The height calls: what the height is over, as it is GPS height and no radio altimeter's.
  if (alerts.heightCall >= 0 && t == alerts.callText)
    return alerts.heightCallOverField ? "GPS height over the runway" : "GPS height over the ground";
  if (alerts.level == PanelAlerts::Advisory) {
    if (const char* d = approachCallDetail(t)) return d;
  }
  // What the position and an approach's path become without the receiver: the path goes after a
  // dropout's few seconds (ApproachScreen.h), the position is reckoned.
  if (is("GPS LOST") || is("GPS INTERFERENCE")) {
    bool path = approachPathLost() || isfinite(approachPathFt());
    const char* now = path                                             ? "approach path withdrawn"
                      : s.placeSource == PositionSource::DeadReckoning ? "dead reckoning"
                                                                       : nullptr;
    if (is("GPS LOST"))
      return path ? "Approach path withdrawn" : now ? "Position by dead reckoning" : "No position";
    const char* trouble = gps.spoofed() ? "Spoofing indicated" : "Jamming indicated";  // As the bar says.
    return now ? fmt("%s " DOT " %s", trouble, now) : trouble;
  }
  if (is("CHECK ALTIMETER")) {
    const GpsAltitudeCheck& c = gpsAltitudeCheck;
    if (!c.settingOff) return nullptr;
    long off = steadyFigure(f.altimeterOffFt, c.steadyFt, 1);
    // The setting only when it is good to 0.10 inHg (GpsAltitudeCheck::suggested); else how far off alone.
    if (!c.suggested) return fmt("Reads %s ft %s", thousands(labs(off)), off < 0 ? "high" : "low");
    return fmt("Reads %s ft %s " DOT " GPS suggests %d.%02d", thousands(labs(off)), off < 0 ? "high" : "low",
               c.suggested / 100, c.suggested % 100);
  }
  return nullptr;
}
// The line, in a glass pill under the banner, fading in just after it. Ice for an advisory that offers
// something to do, the caution's amber softened for a caution.
// The simulator met the ground (FlightModel::crashed): the only alert with nothing to fly. It offers the way on, a
// restart where it is, as the Simulator page does; and gives the menu back (giveWayToWarning).
inline bool simGroundContact() { return !live && flight.crashed && alerts.text && !strcmp(alerts.text, "GROUND CONTACT"); }
bool offersLandingHere() {
  const char* t = alerts.text;
  if (!t || landingHere.on || airGroundState.state != AirGround::Airborne) return false;
  float agl = isfinite(shown.gpsAglFt)                   ? shown.gpsAglFt
              : shown.heightSource != HeightSource::None ? float(shown.heightFt)
                                                         : NAN;
  // Going down, as a forced landing is: level at 850 ft toward a mast, it would only be a word to misread.
  if (!(agl < 1000) || !shown.vs || shown.vsFpm > -300) return false;
  for (const char* g : {"TERRAIN", "OBSTACLE", "PULL UP", "TOO LOW", "SINK RATE", "DON'T SINK"})
    if (!strcmp(t, g)) return true;
  return false;
}
void drawAlertDetail(int y, int cx, uint32_t age) {
  const char* d = alertDetail();
  constexpr int h = 24;
  if (!d || !rowsVisible(y, y + h)) return;
  unsigned a = unsigned(fminf(1, fmaxf(0, (float(age) - 150) / 250)) * opaque);
  if (!a) return;
  bool advisory = alerts.level == PanelAlerts::Advisory;
  uint16_t c = advisory ? ice : mix(amber, ink, 10);
  int w = textWidth(b13, d) + 28;
  box(cx - w / 2, y, w, h, night, a * 24 / 32);
  box(cx - w / 2, y, w, h, c, a * 9 / 32, 1);
  textMid(b13, cx, y + h / 2, d, c, Centre, 0, a);
}
// One alert, in one place. A warning that tells the pilot which way to move the controls has
// that direction on both sides of it: three chevrons that light in turn, the way to go. A
// caution that has a way out (ALTITUDE) shows it calmly: one steady chevron each side.
// At the middle of the outside view; the map puts it near its top, off the aircraft.
// The alert banner and its explanation line sit under the aircraft symbol, where the eye already is, but
// never over the flight path marker: the recovery from DON'T SINK, SINK RATE or a low glidepath is flown by
// it, and those come when it is low, under the symbol, where the banner covered it. Then the two move
// below the marker, or above it when there is no room below, and glide there and back in 150 ms. The
// side is kept until the marker is 10 px clear of the place the banner left, so one on the edge does not
// swap it back and forth, or until the side kept has no room left under the marker. Once a frame, whichever
// band asks first.
constexpr int alertHome = 232, alertBlock = 39 + 6 + 24, alertClear = 18, shelfLineTop = 380;
float alertY = NAN;
int8_t alertSide = 0;
uint32_t alertPlacedAt = 0;
int alertTop() {
  if (alertPlacedAt == frameNow && isfinite(alertY)) return int(lroundf(alertY));
  float dt = alertPlacedAt ? fminf(.2f, (frameNow - alertPlacedAt) * .001f) : 1;
  alertPlacedAt = frameNow;
  bool near = isfinite(pathMarkerY) && fabsf(pathMarkerX - CX) < 170;
  int margin = alertSide ? 10 : 0;
  bool covers = near && pathMarkerY > alertHome - alertClear - margin &&
                pathMarkerY < alertHome + alertBlock + alertClear + margin;
  int lowest = shelfLineTop - alertBlock - 6, highest = 60;  // Never over the data line.
  float below = pathMarkerY + alertClear, above = pathMarkerY - alertClear - alertBlock;
  if (!covers)
    alertSide = 0;
  else if (!alertSide)
    alertSide = below <= lowest ? 1 : -1;
  // The side kept, once it no longer has room: a marker sinking on in a stall took the banner down to the
  // lowest it may go and then ran into it. Over the marker there is room by then, and the banner is put
  // there at once: gliding up it would pass over the marker on the way.
  bool across = false;
  if (alertSide > 0 && below > lowest) alertSide = -1, across = true;
  float target = alertSide > 0 ? fminf(below, lowest) : alertSide < 0 ? fmaxf(above, highest) : alertHome;
  alertY = isfinite(alertY) && !across ? alertY + (target - alertY) * fminf(1, dt / .15f) : target;
  return int(lroundf(alertY));
}
// `single`: what one tap on an advisory's banner does here, when the advisory offers nothing of its own.
void drawAlerts(int y = 232, int cx = CX, Action single = NoAction) {
  if (!alerts.text) {
    drawGlideNotice(y, cx);
    return;
  }
  constexpr int h = 39;
  int middle = y + h / 2;
  bool warning = alerts.level == PanelAlerts::Warning;
  uint32_t age = frameNow - alerts.since;
  int w = banner(y, alerts.text, warning ? WarningBanner : alerts.level == PanelAlerts::Caution ? CautionBanner : AdvisoryBanner,
                 b20, warning && age < 440 && (age / 110) % 2 == 0, cx);
  drawAlertDetail(y + h + 6, cx, age);
  // A ground alert below 1,000 ft, descending, offers LANDING HERE: after an engine failure too low for the
  // Emergency page, the forced landing ahead is not a pull-up to be made. Under the line, or where a
  // warning's would be.
  if (offersLandingHere()) {
    int ky = y + h + 6 + (alertDetail() ? 30 : 0);
    if (rowsVisible(ky, ky + 34))
      key(cx - 84, ky, 168, 34, "LANDING HERE", LandHere, 0, Selected, false, b13);
  }
  if (simGroundContact()) {
    int ky = y + h + 6;
    if (rowsVisible(ky, ky + 34)) key(cx - 100, ky, 200, 34, "RESTART AT 650 FT", LowReset, 0, Selected, false, b13);
    else target(cx - 100, ky, 200, 34, LowReset);
  }
  // An advisory is put away with two taps on it (TapNotice, PanelActions.h). One tap on one that offers
  // something to do opens it: CHECK ALTIMETER, the altimeter card; on a page over the flight display, the
  // way back to it (drawPageAlert). A caution or a warning is not put away.
  if (alerts.level == PanelAlerts::Advisory) {
    bool altimeter = !strcmp(alerts.text, "CHECK ALTIMETER");
    target(cx - w / 2 - 8, y - 6, w + 16, h + 40, TapNotice, altimeter ? OpenBaro : single);
  }
  if (alerts.cue == PanelAlerts::NoCue || !rowsVisible(y - 2, y + h + 2)) return;
  bool sideways = alerts.cue == PanelAlerts::CueLeft || alerts.cue == PanelAlerts::CueRight;
  int ax = alerts.cue == PanelAlerts::CueLeft ? -1 : alerts.cue == PanelAlerts::CueRight ? 1 : 0;
  int ay = alerts.cue == PanelAlerts::CueUp ? -1 : alerts.cue == PanelAlerts::CueDown ? 1 : 0;
  if (!warning) {
    for (int side = -1; side <= 1; side += 2)
      chevron(cx + side * (w / 2 + 22), middle, ax, ay, 7, 11, 4, amber, opaque);
    return;
  }
  unsigned lit = (age / 130) % 5;  // None, one, two, three, three.
  constexpr float pitch = 13;
  for (int side = -1; side <= 1; side += 2) {
    float groupX = cx + side * (w / 2 + (sideways ? 34 : 30));
    for (int i = 0; i < 3; i++) {
      // i counts in the direction of travel.
      float cx = groupX + ax * (i - 1) * pitch, cy = middle + ay * (i - 1) * pitch * .85f;
      chevron(cx, cy, ax, ay, sideways ? 9 : 7, sideways ? 13 : 12, 5, warningRed, unsigned(i) < lit ? opaque : 9);
    }
  }
}

// Whether the alert's banner, its line or the glide's notice is drawn over any of a rectangle this frame.
bool alertCovers(int x0, int y0, int x1, int y1) {
  auto over = [&](int l, int t, int w, int h) { return x0 < l + w && x1 > l && y0 < t + h && y1 > t; };
  if (!alerts.text) {
    const glide::Panel& p = *glide::panel;
    if (!p.notice[0] || frameNow - p.noticeAt >= 8000) return false;
    int w = textWidth(b15s, p.notice) + 40;
    return over(CX - w / 2, alertTop(), w, 34);
  }
  int y = alertTop(), w = textWidth(b20, alerts.text, b20.size * .13f) + 44;
  if (over(CX - w / 2, y, w, b20.size + 19)) return true;
  const char* d = alertDetail();
  int dw = d ? textWidth(b13, d) + 28 : 0;
  return d && over(CX - dw / 2, y + 39 + 6, dw, 24);
}
// On a page over the flight display, a caution or an advisory is seen as well as heard: its banner and its
// line across the foot of the page, over whatever is there, and a tap on them is the way back to the flight
// display (CHECK ALTIMETER's, to the altimeter card, as on the flight display). A warning never shows here:
// it closes the page (giveWayToWarning, PanelActions.h).
void drawPageAlert() {
  if (!alerts.text || alerts.level == PanelAlerts::Warning) return;
  constexpr int y = H - 75;
  // On a plate of the night as wide as the banner or its line, so the rows under it don't read through, and
  // only that wide taken for the tap: the page's own buttons beside it stay theirs.
  const char* d = alertDetail();
  int bannerW = textWidth(b20, alerts.text, b20.size * .13f) + 44, lineW = d ? textWidth(b13, d) + 28 : 0;
  int w = (bannerW > lineW ? bannerW : lineW) + 24;
  box(CX - w / 2, y - 10, w, H - y + 6, night, 30);
  // The plate takes a caution's tap; an advisory's own target (drawAlerts), registered after it, takes its
  // taps over the banner: two put it away.
  if (strcmp(alerts.text, "CHECK ALTIMETER")) target(CX - w / 2, y - 10, w, H - y + 6, ShowFlight);
  drawAlerts(y, CX, ShowFlight);
}

// The descent to an aerodrome flown to, for the leg's strip: to be at its pattern altitude (1,000 ft over the
// field) 3 NM short of it, at 500 fpm and the groundspeed now. Within 10 minutes of its top, when to begin;
// past it, the rate that still makes it, amber over 1,000 fpm. nullptr off an aerodrome with an elevation,
// within 300 ft of the pattern altitude, inside 3 NM, or without an altitude or a time to go. A cruise held
// to the field arrived 4,000 ft high over it with nothing said: the panel knew the field's height and the
// groundspeed, and the pilot had to work the descent out.
const char* descentWords(const Shown& s, const NavNow& n, uint16_t& colour) {
  constexpr float rateFpm = 500, shortNm = 3, patternFt = 1000;
  if (leg.to.kind != AirportPoint || leg.to.elevationFt == unknownElevation || !s.alt || n.passed ||
      !isfinite(n.eteMin) || !(n.nm > shortNm))
    return nullptr;
  float targetFt = leg.to.elevationFt + patternFt, aboveFt = s.altFt - targetFt;
  if (aboveFt < 300) return nullptr;
  float toPointMin = n.eteMin * (n.nm - shortNm) / n.nm, untilMin = toPointMin - aboveFt / rateFpm;
  const char* to = thousands(lroundf(targetFt / 100) * 100);
  colour = ink;
  if (untilMin > 10) return nullptr;
  if (untilMin > 0) return fmt("DESCEND IN %s TO %s", clockText(untilMin * 60), to);
  float needFpm = aboveFt / fmaxf(toPointMin, .1f);
  if (needFpm > 1000) colour = amber;
  return fmt("DESCEND %s FPM TO %s", thousands(lroundf(needFpm / 50) * 50), to);
}

// ---- Bottom bar -----------------------------------------------------------------------------
// Four glass sheets floating over the foot of the outside view: the Menu key, the clock beside it (drawClock), the
// nav panel, and the Direct-to key in the right corner. The other pages are in the menu (MenuScreen.h). The nav
// panel shows where the aircraft is going; a touch on it or on the key opens Direct-to, or the plan while one is
// flown. The app's bar is the same less the clock (app/android: Instruments.kt). Each touch reaches to the middle of
// the gutter beside it and to the screen's edges: a finger landing between two sheets still has one.
constexpr int menuCellW = menuSheet.w, directCellW = directSheet.w, directCellX = directSheet.x, navLeft = navSheet.x,
              navWidth = navSheet.w;
constexpr int menuTouchW = (menuSheet.x + menuSheet.w + clockSheet.x) / 2,
              clockTouchW = (clockSheet.x + clockSheet.w + navSheet.x) / 2,
              directTouchX = (navSheet.x + navSheet.w + directSheet.x) / 2;
// The nav panel is in two halves while a leg is flown: the waypoint, and its progress. With nothing flown it is the
// nearest aerodromes', four equal columns, one to an aerodrome. The GPS
// is not the bar's: its chip is at the foot of the outside view (drawGpsChip). Words keep navPad off a column's
// lines, so the panel's wider lettering still clears them.
constexpr int navPad = 13;
constexpr int nearColumns = 4, nearColumn = navWidth / nearColumns;
static_assert(nearColumn * nearColumns == navWidth && navWidth % 2 == 0, "the nav panel's columns are whole pixels");
// Its three baselines, 18 apart: a label's, the upper line's, and the lower line's, which is the Menu and Direct
// keys' labels' line too. What stands beside a line (an arrow, the leg's line, a lamp) is centred on its capitals.
constexpr int barLabelBase = 424, barUpperBase = 442, barLowerBase = 460, barIconY = 435;
// The short rule between two of the panel's parts, from the upper line's capitals to the lower line.
inline void barRule(int x) { vline(x, barUpperBase - 12, barLowerBase + 1, 3); }
inline void barBackground() {
  sheet(menuSheet);
  sheet(clockSheet);
  sheet(navSheet);
  sheet(directSheet);
}
// The nearest aerodrome to where the aircraft is, kept current while nothing is being flown to.
struct Nearest {
  bool known;
  Waypoint airport;
  float nm, bearing, glideFt;  // True bearing. Glide margin is NAN without an altitude.
};
Nearest nearest{};
// The few nearest, nearest first, for the bar to show as many of as fit; the first is `nearest`. The phone is
// sent all of them (Words.barNear), and shows as many as fit on its own bar.
constexpr int nearCapacity = nearColumns;
Nearest nearList[nearCapacity]{};
int nearListCount = 0;
uint32_t nearestAt = 0;
// Start-up, reported where navigation will be: what the panel has, and what it is waiting for.
void drawBootStatus();  // BootScreen.h
// A distance to one decimal under ten, whole above.
// Never "±0.0": a dead-reckoned place always carries at least a tenth of a mile.
inline const char* oneFigure(float nm) { return nm < 9.95f ? fmt("%.1f", nm < 0.1f ? 0.1f : nm) : fmt("%.0f", nm); }
inline const char* minutesText(float minutes) { return minutes < 1 ? "under a minute" : fmt("%d min", int(minutes)); }
// Where the position comes from, in two lines for the right of the navigation bar. A fix is
// quiet; the last position on the ground is plain; anything that needs the pilot is amber.
struct PositionWords {
  const char *line, *detail;
  Tint lineColour, detailColour;
  bool fix;  // A GPS fix and nothing wrong with it.
};
inline const char* receiverWords() {
  return gps.fresh() ? fmt("SEARCHING " DOT " %u SAT", gps.satellites) : fmt("GPS %s", gps.status());
}
// Searching with satellites in view is the normal start; with none in view, or with the receiver
// silent, something is wrong (no sky, a bad antenna), and it is amber.
inline bool receiverQuiet() { return gps.fresh() && gps.satellites > 0; }
PositionWords positionWords(const Shown& s) {
  const PositionKeeper& k = positionKeeper;
  // Interference only in the air: indoors the receiver's monitor reports a jamming warning on
  // and off, which is the GPS page's business, not the flight display's.
  const char* trouble = !k.flying       ? nullptr
                        : gps.spoofed() ? "SPOOFING INDICATED"
                        : gps.jammed()  ? "JAMMING INDICATED"
                                        : nullptr;
  PositionWords p{};
  switch (s.placeSource) {
    case PositionSource::Gps:
      p = {fmt("GPS %s " DOT " %u SAT%s", gps.fixType == 2 ? "2D" : "3D", gps.satellites, gps.corrected ? " " DOT " SBAS" : ""),
           s.trk ? fmt("TRK %s" DEG "%s", heading3(north.shown(s.track)), north.suffix()) : "TRK " DASH " " DASH, tint::Dim,
           s.trk ? tint::Dim : tint::Faint, true};
      break;
    case PositionSource::Last:
      p = {"LAST POSITION", receiverWords(), tint::Ink, receiverQuiet() ? tint::Dim : tint::Amber};
      break;
    case PositionSource::DeadReckoning:
      p = {fmt("DR " DOT " " PLUSMINUS "%s NM", oneFigure(s.placeUncertaintyNm)),
           fmt("GPS lost %s ago", minutesText(k.minutes(frameNow))), tint::Amber, tint::Dim};
      break;
    default: p = {"NO POSITION", receiverWords(), tint::Amber, receiverQuiet() ? tint::Dim : tint::Amber};
  }
  if (trouble) {
    p.detail = trouble;
    p.detailColour = tint::Amber;
    p.fix = false;
  }
  return p;
}
// The GPS chip: the receiver and the position it gives, at the foot of the outside view beside the height, across
// from the outside air, whatever the bar is showing. A satellite in the state's colour, then what is not as it
// should be in the same colour, then the satellites used, then SBAS while its corrections are applied. A good
// fix is the satellite in ink and the count, no colour at all, as nothing else on the panel is coloured for being
// as it should be (green, tried 17 December 2026, drew the eye to it); a 3D fix is what a good fix is, so it is
// not written. Anything else is said: a 2D fix, interference (in flight only: indoors the receiver's monitor
// raises it on and off), dead reckoning with how far out it may be, a search, a receiver silent. How long the
// fix has been gone is the alert list's DR row (17 December 2026: LOST 3 MIN here as well said it twice). A
// search on the ground with satellites in view is the normal start, in dim; in the air, or with no satellite in
// view, amber. A tap on it opens what the receiver is doing (Settings, Systems, at the GPS row).
struct GpsChip {
  Tint tint;               // The satellite's and the words'.
  const char* words = "";  // What is not as it should be; empty with a good fix.
  bool count = false, sbas = false;
};
GpsChip gpsChip(const Shown& s) {
  const PositionKeeper& k = positionKeeper;
  bool fix = s.placeSource == PositionSource::Gps;
  if (k.flying && (gps.spoofed() || gps.jammed()))
    return {tint::Amber, gps.spoofed() ? "SPOOFING" : "JAMMING", fix, fix && gps.corrected};
  if (fix) return {gps.fixType == 2 ? tint::Amber : tint::Ink, gps.fixType == 2 ? "2D" : "", true, gps.corrected};
  if (s.placeSource == PositionSource::DeadReckoning)
    return {tint::Amber, fmt("DR " PLUSMINUS "%s NM", oneFigure(s.placeUncertaintyNm))};
  if (!gps.fresh()) return {tint::Amber, strcmp(gps.status(), "NO PVT") ? "NO RECEIVER" : "NO DATA"};
  if (k.flying) return {tint::Amber, "NO POSITION", true};
  return {receiverQuiet() ? tint::Dim : tint::Amber, "SEARCHING", true};
}
constexpr int gpsChipH = 20, gpsChipRight = heightSheet.x - 8, gpsChipMid = outsideAirSheet.y + outsideAirSheet.h / 2;
inline int gpsChipWidth(const GpsChip& g) {
  int w = 8 + 13;
  if (*g.words) w += 6 + textWidth(b12, g.words, 1.3f);
  if (g.count) w += 6 + textWidth(k14, fmt("%u", gps.satellites));
  if (g.sbas) w += 5 + textWidth(b12, "SBAS", 1.3f);
  return w + 9;
}
int gpsChipLeft(const Shown& s) { return gpsChipRight - gpsChipWidth(gpsChip(s)); }
// Square, as the chips over the view are; its edge in its colour while something is not as it should be, a
// hairline with a good fix.
void drawGpsChip(const Shown& s) {
  const GpsChip g = gpsChip(s);
  int w = gpsChipWidth(g), x = gpsChipRight - w, y = gpsChipMid - gpsChipH / 2;
  target(x - 6, y - 8, w + 12, gpsChipH + 12, OpenGpsDetail);
  if (!rowsVisible(y, y + gpsChipH)) return;
  bool good = g.tint.tone == phonewire::Tone::Ink;
  box(x, y, w, gpsChipH, night, 24);
  box(x, y, w, gpsChipH, good ? white : uint16_t(g.tint), good ? 6 : 20, 1);
  int at = x + 8;
  satelliteGlyph(at + 6, gpsChipMid, g.tint);
  at += 13;
  if (*g.words) at = textMid(b12, at + 6, gpsChipMid + 1, g.words, g.tint, Left, 1.3f);
  if (g.count) at = textMid(k14, at + 6, gpsChipMid, fmt("%u", gps.satellites), ink, Left);
  if (g.sbas) textMid(b12, at + 5, gpsChipMid + 1, "SBAS", dim, Left, 1.3f);
}
// The navigation bar's words. They are composed in one place (navBarWords here, approachBarWords in
// ApproachScreen.h) and drawn in another, and the phone is sent the same words and tones
// (PhoneLink.h), so nothing is composed twice. `left` and `right` say how each part is laid out
// (PhoneWire.h: BarLeft, BarRight); a text that is not written is empty.
struct BarWords {
  uint8_t left = phonewire::BarLeft::Blank, right = phonewire::BarRight::Nothing;
  const char *label = "", *title = "", *where = "", *when = "", *mark = "", *text = "";
  Tint labelTint = tint::Dim, titleTint = tint::Ink, whereTint = tint::Dim;
  const char *head = "", *line = "", *detail = "", *figure = "", *unit = "", *sideHead = "", *side = "", *then = "";
  Tint headTint = tint::Dim, lineTint = tint::Ink, detailTint = tint::Dim, figureTint = tint::Ink, sideTint = tint::Ink;
  float progress = 0;        // Progress: 0..1 along the leg.
  bool minimumsNew = false;  // Minimums: reached in the last 5 s, so the box flashes.
  const char* descent = "";  // Progress, when nothing comes after the waypoint: the descent to its aerodrome.
  Tint descentTint = tint::Ink;
  int near = 0;              // Nearest: how many of nearList to show, as many as fit.
};
// A nearby aerodrome's bearing less the way the aircraft is going, right positive; NAN without a course.
inline float nearRelative(const Nearest& a) {
  return shown.course && isfinite(a.bearing) ? remainderf(a.bearing - shown.courseTrue, 360) : NAN;
}
// The panel's two parts while a leg is flown: the waypoint with how far, which way and when, and
// the leg's progress. It shows and is not a key: the map and direct-to have their own.
constexpr int navSplit = navWidth / 2;
BarWords navBarWords(const Shown& s, const NavNow& n) {
  namespace BarLeft = phonewire::BarLeft;
  namespace BarRight = phonewire::BarRight;
  BarWords b;
  if (!leg.active) {
    // Nothing selected: where the nearest runway is.
    if (nearest.known) {
      bool old = s.placeSource == PositionSource::None, reckoned = s.placeSource == PositionSource::DeadReckoning;
      b.left = BarLeft::Nearest;
      b.label = old ? "NEAREST TO LAST POSITION" : reckoned ? "NEAREST " DOT " DR" : "NEAREST";
      b.labelTint = old || reckoned ? tint::Amber : tint::Dim;
      b.title = nearest.airport.ident;
      b.where = isfinite(nearest.bearing)
                    ? fmt("%.1f NM " DOT " %s" DEG "%s", nearest.nm, heading3(north.shown(nearest.bearing)), north.suffix())
                    : fmt("%.1f NM", nearest.nm);
      if (nearest.glideFt >= 0) b.mark = "GLIDE";
      b.near = nearListCount;
    } else {
      b.left = BarLeft::NoNearest;
      b.title = "No position yet";
      b.titleTint = tint::Dim;
      b.where = "Nearest and direct-to distances need one";
      b.whereTint = tint::Faint;
    }
    // Nothing at the right: the receiver and the position it gives are the GPS chip's (drawGpsChip), on the
    // outside view whatever the bar is showing.
    return b;
  }
  b.title = leg.to.ident;
  b.titleTint = tint::Magenta;
  if (!isfinite(n.nm)) {
    b.left = BarLeft::LegWaiting;
    b.where = "WAITING FOR A POSITION";
    b.whereTint = tint::Amber;
    return b;
  }
  b.left = BarLeft::Leg;
  b.where = isfinite(n.bearing) ? fmt("%.1f NM " DOT " %s" DEG "%s", n.nm, heading3(north.shown(n.bearing)), north.suffix())
                                : fmt("%.1f NM", n.nm);
  if (!n.valid) {
    // Dead reckoning ran out: the figures are from an old position and nothing is steered by them.
    b.right = BarRight::Lines;
    b.line = "NO POSITION";
    b.lineTint = tint::Amber;
    b.detail = "Figures from the last position";
    return b;
  }
  // When it will be reached, on the UTC clock; without a clock, the turn that points at it.
  if (n.passed) {
    b.when = "PASSED";
  } else if (s.clock && isfinite(n.eteMin)) {
    char arrival[8];
    formatArrival(arrival, sizeof(arrival), s.hour, s.minute, s.second, n.eteMin);
    b.when = fmt("ETA %sZ", arrival);
  } else if (isfinite(n.turn) && fabsf(n.turn) >= .5f) {
    b.when = fmt("TURN %ld" DEG " %s", lroundf(fabsf(n.turn)), n.turn < 0 ? "L" : "R");
  }
  if (glide::panel->active && !n.reckoned) {
    // Gliding: in place of the leg's progress, the one figure that matters.
    const glide::Panel& g = *glide::panel;
    b.right = BarRight::Glide;
    if (isfinite(g.spareFt)) {
      bool reaches = g.spareFt >= 0;
      b.figure = thousands(labs(lroundf(g.spareFt)));
      b.unit = reaches ? "FT TO SPARE" : "FT SHORT";
      b.figureTint = reaches ? tint::Green : tint::Amber;
    } else {
      b.line = "GLIDING";
      b.lineTint = tint::Magenta;
    }
    b.detail = g.judged && isfinite(g.now.secondsToGo) ? fmt("BEST GLIDE %.0f KT " DOT " %s", aircraft.glideKt, clockText(g.now.secondsToGo))
                                                       : fmt("BEST GLIDE %.0f KT", aircraft.glideKt);
    return b;
  }
  // On dead reckoning the leg's progress stays: the GPS chip says DR, how far out it may be and since when
  // (17 December 2026: the bar said it in the progress's place, the chip's words twice).
  if (n.passed) {
    // Flown past the waypoint with nothing after it: the course flown on, and no time to a place behind.
    b.right = BarRight::Lines;
    b.line = fmt("PAST %s", leg.to.ident);
    b.lineTint = tint::Magenta;
    b.detail = fmt("On along its course, %s" DEG "%s", heading3(north.shown(n.desiredTrack)), north.suffix());
    return b;
  }
  // Progress along the leg.
  b.right = BarRight::Progress;
  if (s.placeSource == PositionSource::Last) b.head = "FROM LAST POSITION";
  float done = leg.lengthNm > .05f && isfinite(n.alongNm) ? 1 - n.alongNm / leg.lengthNm : 0;
  b.progress = done < 0 ? 0 : done > 1 ? 1 : done;
  char duration[12];
  formatDuration(duration, sizeof(duration), n.eteMin);
  b.sideHead = "ETE";
  b.side = fmt("%s", duration);
  b.sideTint = isfinite(n.eteMin) ? tint::Ink : tint::Faint;
  // What comes after this waypoint, when the plan has more; on the last leg to an aerodrome, its descent.
  uint16_t descentColour = ink;
  const char* descent = descentWords(s, n, descentColour);
  if (leg.planIndex >= 0 && leg.planIndex + 1 < plan.count)
    b.then = fmt("THEN %s", plan.points[leg.planIndex + 1].ident);
  else if (descent) {
    b.descent = descent;
    b.descentTint = descentColour == amber ? tint::Amber : tint::Ink;
  }
  return b;
}
void drawApproachPanel(const Shown& s);  // ApproachScreen.h
// A small arrow turned to a bearing `relative` degrees right of the way the aircraft goes, up for ahead; a dot
// without a course to turn from. 12 long, a capital's height and a little more.
void nearPointer(int x, int y, float relative, uint16_t c) {
  if (!isfinite(relative)) {
    circle(x, y, 2, c);
    return;
  }
  float a = relative * 0.0174532925f, sn = sinf(a), cs = cosf(a);
  auto at = [&](float along, float across, float& px, float& py) {
    px = x + along * sn + across * cs;
    py = y - along * cs + across * sn;
  };
  float tx, ty, lx, ly, rx, ry, bx, by, sx, sy;
  at(6, 0, tx, ty);
  at(0, -4, lx, ly);
  at(0, 4, rx, ry);
  at(-6, 0, bx, by);
  at(1, 0, sx, sy);
  stroke(bx, by, sx, sy, .8f, c);
  const float head[] = {tx, ty, lx, ly, rx, ry};
  polygon(head, 3, c);
}
// One nearby aerodrome to a column, each column a key laid as a list row is: on the upper line the aerodrome's
// mark and its ident, the name of the thing; under it what the pilot asks of it, the arrow turned to it, the miles
// and, flush right, its bearing. A touch on a column opens direct-to with that aerodrome chosen (DirectNearest).
// NEAREST (or how the place is known) heads the first column, and GLIDE in green stands at the right of any the
// glide model reaches. The figures are the condensed face's, whose digits share one width.
constexpr int nearArrowW = 12, nearMarkW = 13;
// The chart's mark for an aerodrome, small: a ring with the runway through it.
inline void nearMark(int x, int y, uint16_t c) {
  circle(x, y, 4.5f, c, opaque, .8f);
  stroke(x, y - 7, x, y + 7, 1.1f, c);
}
// The ident in the largest face its room holds: nearly every ident is in the bar's face, and a wide one (MHWW, a
// five-letter one) steps down rather than run out of its column.
inline const Font& nearIdentFont(const char* ident, int room) {
  if (textWidth(k19, ident) <= room) return k19;
  if (textWidth(k17, ident) <= room) return k17;
  return k14;
}
void drawNearby(int columns, const BarWords& b) {
  const char* suffix = north.suffix();
  int shown = b.near < columns ? b.near : columns;
  int labelEnd = navLeft + navPad;
  if (*b.label) labelEnd = label(labelEnd, barLabelBase, b.label, b.labelTint) + 8;
  int glideW = textWidth(b12, "GLIDE", 1.3f);
  for (int i = 0; i < shown; i++) {
    const Nearest& a = nearList[i];
    int left = navLeft + i * nearColumn, x = left + navPad, right = left + nearColumn - navPad;
    if (i) barRule(left);
    // GLIDE flush right over the column; after the label instead when a long label reaches that far.
    if (a.glideFt >= 0) {
      int gx = right - glideW < labelEnd ? labelEnd : right - glideW;
      labelEnd = label(gx, barLabelBase, "GLIDE", good) + 8;
    }
    nearMark(x + nearMarkW / 2, barUpperBase - 6, dim);
    int identX = x + nearMarkW + 7, room = right - identX;
    {
      Clip c(identX, barTop, room, H - barTop);
      text(nearIdentFont(a.airport.ident, room), identX, barUpperBase, a.airport.ident, i ? ink : b.titleTint);
    }
    nearPointer(x + nearArrowW / 2, barLowerBase - 5, nearRelative(a), ink);
    int at = text(k14, x + nearArrowW + 6, barLowerBase, oneFigure(a.nm), ink);
    label(at + 3, barLowerBase, "NM");
    if (isfinite(a.bearing)) text(k14, right, barLowerBase, fmt("%s" DEG "%s", heading3(north.shown(a.bearing)), suffix), dim, Right);
  }
}
// The panel's touches with nothing flown: each nearest aerodrome's column opens direct-to with it chosen. Over the
// bar's own touch, and written on every pass of the frame, not only the one that draws the bar's rows: the frame
// is drawn in bands, a touch ends it between two, and the touch is then answered from the controls the last pass
// wrote.
void navPanelTargets(const Shown& s, const NavNow& n) {
  const BarWords b = navBarWords(s, n);
  if (b.left == phonewire::BarLeft::Nearest) {
    int shown = b.near < nearColumns ? b.near : nearColumns;
    for (int i = 0; i < shown; i++) target(navLeft + i * nearColumn, barTop, nearColumn, H - barTop, DirectNearest, i);
  }
}
void drawNavPanel(const Shown& s, const NavNow& n) {
  namespace BarLeft = phonewire::BarLeft;
  namespace BarRight = phonewire::BarRight;
  constexpr int x0 = navLeft + navPad, right = navLeft + navWidth - navPad;
  const BarWords b = navBarWords(s, n);
  if (b.left == BarLeft::Nearest) {
    drawNearby(nearColumns, b);
    return;
  }
  if (b.left == BarLeft::NoNearest) {
    text(b15s, x0, barUpperBase, b.title, b.titleTint);
    text(b13, x0, barLowerBase, b.where, b.whereTint);
    return;
  }
  iconArrow(x0 + 6, barUpperBase + 1, b.titleTint);
  text(k22, x0 + 26, barUpperBase, b.title, b.titleTint);
  if (b.left == BarLeft::LegWaiting) {
    text(b13s, x0 + 26, barLowerBase, b.where, b.whereTint);
    return;
  }
  int end = text(b13, x0 + 26, barLowerBase, b.where, b.whereTint);
  barRule(navLeft + navSplit);
  if (*b.when) {
    end = text(b13, end, barLowerBase, " " DOT " ", faint);
    text(b13s, end, barLowerBase, b.when, ink);
  }
  constexpr int from = navLeft + navSplit + navPad, to = right - 21, line = barUpperBase - 5;
  if (b.right == BarRight::Lines) {
    text(b13s, from, barUpperBase, b.line, b.lineTint);
    text(b13, from, barLowerBase, b.detail, b.detailTint);
  } else if (b.right == BarRight::Glide) {
    if (*b.figure) {
      int at = text(k22, from, barUpperBase, b.figure, b.figureTint);
      label(at + 7, barUpperBase, b.unit, b.figureTint);
    } else
      text(b13s, from, barUpperBase, b.line, b.lineTint);
    text(b12, from, barLowerBase, b.detail, b.detailTint, Left, 1);
  } else {
    if (*b.head) label(from, barLabelBase, b.head, b.headTint);
    int own = from + int(lroundf(b.progress * (to - from - 18)));
    fill(from, line - 1, own - from, 2, white, 5);
    fill(own + 8, line - 1, to - own - 8, 2, navInk);
    const float chevron[] = {own - 7.f, line - 7.5f, own + 8.f, line + .5f, own - 7.f, line + 8.f, own - 3.f, line + .5f};
    const float upper[] = {chevron[0], chevron[1], chevron[2], chevron[3], chevron[6], chevron[7]};
    const float lower[] = {chevron[6], chevron[7], chevron[2], chevron[3], chevron[4], chevron[5]};
    polygon(upper, 3, ink);
    polygon(lower, 3, ink);
    circle(to, line + .5f, 5, navInk);
    text(b13s, to, barLowerBase, b.side, b.sideTint, Centre);
    label(to, barLabelBase, b.sideHead, dim, Centre);
    // Clear of the leg's time: a line too long to be steps down to the condensed face, as a wide ident does.
    const char* under = *b.then ? b.then : b.descent;
    if (*under) {
      int room = to - textWidth(b13s, b.side) / 2 - 10 - from;
      uint16_t tone = *b.then ? dim : uint16_t(b.descentTint);
      if (textWidth(b12, under, 1) <= room)
        text(b12, from, barLowerBase, under, tone, Left, 1);
      else {
        Clip c(from, barTop, room, H - barTop);
        text(k14, from, barLowerBase, under, tone);
      }
    }
  }
}

// ---- The whole screen -----------------------------------------------------------------------
float gridHeightM = 198, gridEast = 0, gridNorth = 0;
uint32_t gridAt = 0;
// Once per frame: where the ground grid is, and which glass panels lie over the horizon.
// Which of the tape's references the moment needs. A take-off: on the ground or just off it, below
// rotation speed or climbing; R until the wheels are off, Y through the climb. An approach: descending
// below 2,000 ft within 8 NM of an aerodrome; REF holds through the flare. Each fades, and a phase
// holds a few seconds once its reason has gone, so a gust or a level-off does not flicker them.
void stepSpeedRefs(const Shown& s, uint32_t now) {
  SpeedRefs& r = speedRefs;
  float dt = r.steppedAt ? fminf(.2f, (now - r.steppedAt) * .001f) : 0;
  r.steppedAt = now;
  bool low = s.heightSource != HeightSource::None && s.heightFt < 1500;
  bool ground = s.heightSource != HeightSource::None ? s.heightFt < 50 : !s.ias || s.iasKt < aircraft.stallKt;
  bool slow = !s.ias || s.iasKt < aircraft.rotateKt + 10;
  bool climbing = s.vs && s.vsFpm > 200;
  if ((ground && slow) || (low && climbing && r.departingAt)) r.departingAt = now ? now : 1;
  bool descending = s.vs && s.vsFpm < -250;
  bool nearField = nearest.known && nearest.nm < 8;
  bool approach = descending && nearField && s.heightSource != HeightSource::None && s.heightFt < 2000 && !ground;
  if (approach) r.approachingAt = now ? now : 1;
  bool departing = r.departingAt && now - r.departingAt < 6000;
  bool approaching = r.approachingAt && now - r.approachingAt < 20000;
  if (approaching) departing = false;
  if (!departing) r.departingAt = 0;
  auto ease = [&](float& value, bool on) { value = fmaxf(0, fminf(1, value + (on ? dt / .4f : -dt / .6f))); };
  ease(r.rotate, departing && ground);  // Gone once off the ground.
  ease(r.climb, departing);
  ease(r.approach, approaching);
}
void prepareFlight(uint32_t now) {
  const Shown& s = shown;
  stepSpeedRefs(s, now);
  activeSheetCount = 0;
  for (const Sheet* each : {&speedSheet, &outsideAirSheet, &altitudeSheet, &heightSheet, &menuSheet, &clockSheet, &navSheet,
                            &directSheet})
    activeSheets[activeSheetCount++] = each;
  gridLineCount = 0;
  if (!s.att) return;
  float dt = gridAt ? fminf(.2f, (now - gridAt) * .001f) : 0;
  gridAt = now;
  {
    // The ground moves with GPS speed and sits at laser height when there is one.
    if (isfinite(s.heightFt)) gridHeightM += (float(s.heightFt) * .3048f - gridHeightM) * fminf(1, dt * 2);
    // Along the GPS track, or on dead reckoning along the estimated one, so the ground never
    // stands still under an aircraft that is flying. Stopped (a course from the nose) it rests.
    if (s.course && !s.courseFromNose && s.courseKt > 0) {
      float metres = s.courseKt * .514444f * dt, t = s.courseTrue * 0.0174532925f;
      gridEast = fmodf(gridEast + metres * sinf(t), 65536);
      gridNorth = fmodf(gridNorth + metres * cosf(t), 65536);
    }
  }
  Attitude att(s.bank, fmaxf(-90, fminf(90, s.pitch)));
  projectGrid(att, s.hdg ? s.heading : 0, gridHeightM, gridEast, gridNorth);
  prepareTunnel(s, att);
  stepHeldCount(s, att);
  tellBeaconName(att);
  tellClearOf(s, att);
  prepareTerrain(s, att);
}
constexpr uint16_t unlit = rgb(0x05080D);
// What the outside view says while there is no attitude to draw it from, in one of three states. Within
// the first seconds the attitude source is expected to be starting, not failed: the view waits, and says
// so only once the attitude is late. Restarted in a turn, the attitude is there but still being found:
// ATTITUDE ALIGNING, in ice, not a failure. Otherwise it has failed: the ATTITUDE caution, which gives way
// while the ATTITUDE FAIL alert says it (two amber boxes stacked said one thing twice). Composed here for
// the flight display and for the phone (PhoneLink.h).
struct ViewWords {
  bool waiting;   // Starting: dark, with the line the view will open from, and no caution.
  bool late;      // Waiting, and the attitude should have come by now: `line` is written.
  bool aligning;  // Restarted in a turn: `line` with the working mark, `detail` under it. No caution.
  const char *line, *detail;
  Tint tint;      // The line's.
};
inline ViewWords viewWords(const Shown& s) {
  if (booting && frameNow - bootStartedAt < 6000) {
    bool late = !s.att && frameNow - bootStartedAt > PowerOn::over + 150;
    return {true, late, false, late ? "ATTITUDE ALIGNING" : "", "", tint::Ice};
  }
  if (s.attAligning)
    return {false, false, true, "ATTITUDE ALIGNING", "Turning " DOT " fly the standby until the horizon returns", tint::Ice};
  if (alerts.text && !strcmp(alerts.text, "ATTITUDE FAIL")) return {false, false, false, "", "", tint::Amber};
  return {false, false, false, "ATTITUDE",
          attitudeChain.podExpected ? "No attitude from the pod or the panel" : "No data from the cabin attitude sensor", tint::Amber};
}
// The clock, in the bar beside the Menu key: four rows, each label dim at the left and its figures flush right in the
// condensed face's figures, which share one width, so a row holds still as it counts. Top to bottom, as an
// airliner's clock stacks them:
//   TIMER  the pilot's (StopWatch, FlightTimes.h). The whole sheet is its key: a tap starts and stops it, two quick
//          taps clear it. Ice while it runs, as what the pilot set going; ink stopped; faint at nothing.
//   UTC    the time of day (UtcClock), carried on from the receiver's last when the fix goes. Dashes before it has
//          ever been given. In the simulator, the simulator's clock.
//   T/O    when the aircraft took off (TakeoffWatch), then how long ago: in ink while flying, dim and held once
//          landed. Dashes before a take-off. The simulator, started in the air, is given one (simulated).
//   ETA    when the aircraft will be at the end of what is flown, the leg's waypoint and the plan's legs after it
//          (on an approach, its fixes to the missed approach point), then the time to go, at the groundspeed, as the nav panel's leg time is. Dashes with no time (slower
//          than 20 kt, or past the end); N/A with nothing flown.
// A clock time beside a length of time carries its Z, as the nav panel's ETA does, so the two are not mistaken. A
// time worked out from UTC is dashed until the receiver has given the time. A row with nothing to give has the
// panel's two faint dashes for none at its right, where its figure would stand.
constexpr int clockPad = 10, clockRowPitch = 14, clockFirstBase = clockSheet.y + 15;
inline const char* clockHm(int32_t seconds) {
  seconds = (seconds % 86400 + 86400) % 86400;
  return fmt("%02d:%02dZ", int(seconds / 3600), int(seconds / 60 % 60));
}
// Minutes to the end of what is flown, at the groundspeed: the leg's own time to its waypoint, then the plan's
// legs after it, or on an approach its fixes after it to the missed approach point (approachRestNm). NAN without
// the leg's time, and in the missed approach.
float approachRestNm();  // ApproachScreen.h
inline float minutesToEnd(const Shown& s, const NavNow& n) {
  if (!n.active || !isfinite(n.eteMin) || !(s.courseKt > 0)) return NAN;
  float rest = 0;
  if (approachFlown())
    rest = approachRestNm();
  else if (leg.planIndex >= 0)
    for (unsigned i = unsigned(leg.planIndex) + 1; i < plan.count; i++) rest += plan.legNm(i);
  return isfinite(rest) ? n.eteMin + rest / s.courseKt * 60 : NAN;
}
// Where the clock's middle column, the clock times, ends: the lengths of time take the widest of theirs at the right.
inline int clockTimesRight() {
  return clockSheet.x + clockSheet.w - clockPad - textWidth(k14, "00h00") - 8;
}
void drawClock(const Shown& s, const NavNow& n) {
  const uint32_t now = frameNow;
  const int left = clockSheet.x + clockPad, right = clockSheet.x + clockSheet.w - clockPad, times = clockTimesRight();
  auto row = [&](int i, const char* name, const char* when, uint16_t whenTone, const char* span, uint16_t spanTone) {
    int base = clockFirstBase + i * clockRowPitch;
    label(left, base, name, dim);
    if (*when) text(k14, times, base, when, whenTone, Right);
    if (*span) text(k14, right, base, span, spanTone, Right);
  };
  // None of a figure: the panel's dashes for a value there is none of, faint, flush right as the figure would be.
  const char* none = DASH " " DASH;
  uint32_t timer = stopWatch.ms(now);
  row(0, "TIMER", "", ink, durationText(timer), stopWatch.running ? ice : timer ? ink : faint);
  int32_t utc = utcClock.at(now);
  row(1, "UTC", "", ink, utc >= 0 ? fmt("%02d:%02d:%02d", int(utc / 3600), int(utc / 60 % 60), int(utc % 60)) : none,
      utc >= 0 ? ink : faint);
  const TakeoffWatch& t = takeoffWatch;
  if (t.known()) {
    char span[12];
    formatDuration(span, sizeof(span), t.elapsedMs(now) / 60000.f);
    bool timed = utc >= 0;
    row(2, "T/O", timed ? clockHm(utc - int32_t((now - t.takeoffAt) / 1000)) : none, timed ? ink : faint, span,
        t.flying ? ink : dim);
  } else
    row(2, "T/O", "", faint, none, faint);
  if (!n.active) {
    row(3, "ETA", "", faint, "N/A", faint);
    return;
  }
  float toGo = minutesToEnd(s, n);
  if (!isfinite(toGo)) {
    row(3, "ETA", "", faint, none, faint);
    return;
  }
  char span[12];
  formatDuration(span, sizeof(span), toGo);
  row(3, "ETA", utc >= 0 ? clockHm(utc + int32_t(lroundf(toGo * 60))) : none, utc >= 0 ? ink : faint, span, ink);
}
// The bottom bar: the Menu key, the clock, the nav panel and the Direct-to key, four sheets over the view. The same,
// less the clock, on the phone.
void drawBar(const Shown& s) {
  bool bar = rowsVisible(barTop, H);
  // At power-on the bar spreads from its middle, and what is written on it follows once it is whole.
  int barHalf = powerOn.bar < 1 ? int(powerOn.bar * (W / 2)) : W;
  bool written = bar && powerOn.bar >= 1;
  Clip spread(CX - barHalf, barTop, 2 * barHalf, H - barTop);
  if (bar) barBackground();
  target(0, barTop, menuTouchW, H - barTop, menu.open ? CloseMenu : OpenMenu);
  if (written) {
    const Sheet& k = menuSheet;
    if (menu.open) {
      fill(k.x + 1, k.y + 1, k.w - 2, k.h - 2, selectedFill);
      fill(k.x + 1, k.y + k.h - 3, k.w - 2, 2, ice);
    }
    uint16_t c = menu.open ? ice : rgb(0xC9D6E2);
    iconMenu(k.x + k.w / 2, barIconY, c);
    label(k.x + k.w / 2, barLowerBase, "MENU", c, Centre, .5f);
  }
  // The recorder has something to say: the last session crashed or browned out, or the card
  // failed. Gone once Settings -> Blackbox has been opened.
  if (written && blackbox::attention) circle(menuSheet.x + menuSheet.w - 10, menuSheet.y + 10, 3.5f, amber);
  // The clock, the timer's key the whole of it.
  target(menuTouchW, barTop, clockTouchW - menuTouchW, H - barTop, TimerTap);
  if (written) drawClock(s, navNow);
  if (booting) {
    if (written) drawBootStatus();
    target(clockTouchW, barTop, directTouchX - clockTouchW, H - barTop, OpenSystems);
  } else {
    // Direct-to, which opens on the plan while one is flown.
    target(clockTouchW, barTop, directTouchX - clockTouchW, H - barTop, leg.active && leg.planIndex >= 0 ? OpenPlan : OpenDirect);
    if (!approachFlown()) navPanelTargets(s, navNow);
    if (bar) {
      if (approachFlown())
        drawApproachPanel(s);
      else
        drawNavPanel(s, navNow);
    }
  }
  // Its own key, in the corner a right thumb reaches: the one page a pilot needs in a hurry.
  if (written) {
    iconDirect(directSheet.x + directSheet.w / 2, barIconY, navInk, 1.2f);
    label(directSheet.x + directSheet.w / 2, barLowerBase, "DIRECT", rgb(0xC9D6E2), Centre, .5f);
  }
  target(directTouchX, barTop, W - directTouchX, H - barTop, leg.active && leg.planIndex >= 0 ? OpenPlan : OpenDirect);
}

// ---- The small flight display ---------------------------------------------------------------
// At the head of every page and of the menu, in the same place: the attitude in the middle, the
// speed on its left, the altitude on its right, the heading over it, where each is on the flight
// display. A pilot in a page still has the aircraft in the corner of the eye. The phone's pages
// have the same (app/android: Instruments.kt, small).
void miniFlight(int x, int y, int w, int h) {
  if (!rowsVisible(y, y + h)) return;
  const Shown& s = shown;
  constexpr int lw = 46, rw = 56;
  int ax = x + lw, aw = w - lw - rw, mx = ax + aw / 2, my = y + h / 2;
  fill(x, y, lw, h, night);
  fill(ax + aw, y, rw, h, night);
  {
    Clip window(ax, y, aw, h);
    if (s.att) {
      constexpr float perDegree = 1.4f;
      float b = s.bank * 0.0174532925f, ux = cosf(b), uy = -sinf(b), nx = sinf(b), ny = cosf(b);
      float drop = fmaxf(-40, fminf(40, s.pitch)) * perDegree, px = mx + nx * drop, py = my + ny * drop, far = 3.f * (aw + h);
      fill(ax, y, aw, h, rgb(0x27496F));
      const float ground[] = {px - far * ux,            py - far * uy,            px + far * ux,            py + far * uy,
                              px + far * ux + far * nx, py + far * uy + far * ny, px - far * ux + far * nx, py - far * uy + far * ny};
      polygon(ground, 4, rgb(0x3B3128));
      line(px - far * ux, py - far * uy, px + far * ux, py + far * uy, ink);
      fill(mx - 17, my - 1, 11, 2, ink);
      fill(mx + 7, my - 1, 11, 2, ink);
      fill(mx - 1, my - 1, 3, 3, ink);
    } else {
      // No attitude: crossed out in red, never a level horizon that is not known.
      fill(ax, y, aw, h, night);
      stroke(ax + 8, y + 8, ax + aw - 8, y + h - 8, 1, danger);
      stroke(ax + 8, y + h - 8, ax + aw - 8, y + 8, 1, danger);
    }
    if (s.hdg) {
      const char* heading = fmt("%s" DEG, heading3(s.heading));
      int tw = textWidth(b12, heading);
      fill(mx - tw / 2 - 3, y + 2, tw + 6, 13, night, 20);
      text(b12, mx, y + 12, heading, ink, Centre);
    }
  }
  textMid(k17, x + lw - 6, my, s.ias ? fmt("%ld", lroundf(s.iasShownKt)) : DASH DASH, s.ias ? ink : faint, Right);
  textMid(k17, x + w - 6, my, s.alt ? fmt("%ld", lroundf(s.altFt / 10) * 10) : DASH DASH, s.alt ? ink : faint, Right);
}

void drawAirspaceLine();  // AirspaceMap.h: the airspace told of, in the lower shelf over the outside view.
// The rows the director's path may be drawn in: below the heading strip's lowest mark (its standard-rate
// gates), and above the data line's shade while that is shown.
constexpr int tunnelTop = 60, dataLineTop = 380;
void drawFlight() {
  targetCount = 0;
  const Shown& s = shown;
  horizonTinted = false;
  pathMarkerX = pathMarkerY = NAN;  // Until it is drawn.
  {
    Clip world(0, 0, W, horizonBottom);
    if (s.att && attitudeArrival.was) {
      Attitude att(s.bank, fmaxf(-90, fminf(90, s.pitch)));
      if (s.gs && s.vs && s.gsKt >= 20) placePathMarker(att, s.gsKt, s.vsFpm, navNow.drift);
      stepWind(s);  // Before the ladder, which leaves out a rung the wind's figures would cut, in every band alike.
      // The outside view opens upward and downward from the line across the middle, in the
      // moment the attitude arrives.
      constexpr int reach = horizonBottom - CY > CY ? horizonBottom - CY : CY;
      float opened = attitudeArrival.progress(frameNow, 600);
      bool opening = opened < 1;
      int half = opening ? int(1 + (reach - 1) * (1 - (1 - opened) * (1 - opened) * (1 - opened))) : reach;
      if (opening) {
        // The panels are tinted afterwards, over the unlit sides as well.
        int kept = activeSheetCount;
        activeSheetCount = 0;
        drawSkyAndGround(att);
        terrain::draw();
        activeSheetCount = kept;
        horizonTinted = false;
      } else {
        { PerfTimer t{20}; drawSkyAndGround(att); }
        { PerfTimer t{21}; terrain::draw(); }
      }
      PerfTimer worldTimer{22};
      float ax, ay, bx, by;
      att.screen(-1000, 0, ax, ay);
      att.screen(1000, 0, bx, by);
      lineWith(ax, ay, bx, by, rgb(0xE3F4FF), [](int x, int y) -> unsigned { return underSheet(x, y) ? 9 : 30; });
      {
        // Everything else in the outside view stays in the open window between the panels.
        Clip open(speedSheet.x + speedSheet.w, 0, altitudeSheet.x - speedSheet.x - speedSheet.w, barTop);
        if (!terrain::active) drawGrid(att);
        {
          // The airspace's walls: in the view, as the director's path is, never on an instrument.
          PerfTimer t{37};
          Clip view(0, tunnelTop, W, (showTelemetry ? dataLineTop : barTop) - tunnelTop);
          terrain::drawAirspace(airInk, amber);
        }
        if (navNow.valid) drawCourse(att, navNow.view, leg.to.ident);
        if (director.on || tunnelShown()) {  // The director's path, or the course's curtain with nothing set.
          // Under the heading strip and above the data line: the path is in the view, never on an instrument.
          Clip view(0, tunnelTop, W, (showTelemetry ? dataLineTop : barTop) - tunnelTop);
          drawTunnel();
        }
        drawLadder(att, s.pitch);
      }
      if (opening) {
        fill(0, 0, W, CY - half, unlit);
        fill(0, CY + half, W, horizonBottom - CY - half, unlit);
        fill(0, CY - half, W, 1, ice, 14);
        if (CY + half - 1 < barTop) fill(0, CY + half - 1, W, 1, ice, 14);  // Its edge goes on under the bar unlit.
      }
      Clip open(speedSheet.x + speedSheet.w, 0, altitudeSheet.x - speedSheet.x - speedSheet.w, barTop);
      PerfTimer symbolTimer{23};
      drawRollScale(s.bank, s.slip, s.slipDeg);
      drawWindUnderWings();
      drawAircraftSymbol();
      drawAttitudeFigures(s.bank);
      if (isfinite(pathMarkerY)) drawPathMarker();
      drawNoseDot();
      if (director.on) drawBox(), drawHeldCount();
    } else {
      fill(0, 0, W, horizonBottom, unlit);
      // Within the first seconds the attitude source is expected to be starting, not failed.
      const ViewWords words = viewWords(s);
      if (words.waiting) {
        // The line the outside view will open from. At power-on it lights from the centre of
        // the screen outward, with a bright head. Should the attitude be late, a light keeps
        // running out along it.
        bool late = words.late;
        if (rowsVisible(CY, CY + 1)) {
          constexpr int head = 44, tail = 90;
          int reach = int(powerOn.line * CX);
          if (reach > 0) span(CX - reach, CX + reach, CY, ice, powerOn.line < 1 ? 8 : 4);
          if (powerOn.line > 0 && powerOn.line < 1)
            for (int i = 0; i < head && i < reach; i++) {
              unsigned a = unsigned((head - i) * 30 / head);
              span(CX + reach - i - 1, CX + reach - i, CY, ice, a);
              span(CX - reach + i, CX - reach + i + 1, CY, ice, a);
            }
          if (late) {
            int lead = int((frameNow / 3) % unsigned(CX - speedSheet.x - speedSheet.w + tail));
            for (int i = 0; i < tail; i++) {
              int d = lead - i;
              if (d < 0) break;
              unsigned a = unsigned((tail - i) * 20 / tail);
              span(CX + d, CX + d + 1, CY, ice, a);
              span(CX - d, CX - d + 1, CY, ice, a);
            }
          }
        }
        Clip open(speedSheet.x + speedSheet.w, 0, altitudeSheet.x - speedSheet.x - speedSheet.w, barTop);
        if (powerOn.scales > 0) {
          // The roll scale and the aircraft symbol spread from the centre line.
          int halfWidth = powerOn.scales < 1 ? int(powerOn.scales * 124) : W;
          Clip spread(CX - halfWidth, 0, 2 * halfWidth, barTop);
          drawRollScale(0, false, 0);
          drawAircraftSymbol();
        }
        if (late && rowsVisible(214, 240)) {
          int width = textWidth(b12, words.line, 1.3f);
          iconWorking(CX - width / 2 - 14, 226, words.tint, frameNow);
          label(CX - width / 2, 230, words.line, words.tint);
        }
      } else if (words.aligning) {
        // Restarted in a turn: the attitude is there but not yet the aircraft's. Not a failure, so not amber
        // and not said: the power-on's own words, and what to fly meanwhile. The tapes, the heading and the
        // track stand.
        if (rowsVisible(200, 262)) {
          int width = textWidth(b12, words.line, 1.3f);
          iconWorking(CX - width / 2 - 14, 226, words.tint, frameNow);
          label(CX - width / 2, 230, words.line, words.tint);
          text(b13, CX, 254, words.detail, dim, Centre);
        }
      } else if (*words.line) {
        Clip open(speedSheet.x + speedSheet.w, 0, altitudeSheet.x - speedSheet.x - speedSheet.w, barTop);
        banner(160, words.line, CautionBanner);
        text(b13, CX, 222, words.detail, dim, Centre);
      }
    }
    // Each section is skipped when the rows being drawn miss it. Touch targets are not.
    if (powerOn.scales > 0 && rowsVisible(0, 58)) {
      // At power-on the heading strip fans out from its box.
      int halfWidth = powerOn.scales < 1 ? int(powerOn.scales * 292) : W;
      Clip fan(CX - halfWidth, 0, 2 * halfWidth, 58);
      PerfTimer t{24};
      drawHeadingStrip(s, navNow);
      drawHeadingHead();
      drawTrackHead(s);
    }
    if (powerOn.tapes > 0) {
      // ...and the two tapes unfold from the line across the middle, a bright edge leading.
      int halfHeight = powerOn.tapes < 1 ? int(powerOn.tapes * 174) : H;
      {
        Clip unfold(0, CY - halfHeight, W, 2 * halfHeight);
        PerfTimer t{25};
        if (rowsVisible(speedSheet.y, speedSheet.y + speedSheet.h)) drawSpeedTape(s);
        if (rowsVisible(altitudeSheet.y, altitudeSheet.y + altitudeSheet.h)) drawAltitudeTape(s);
      }
      if (powerOn.tapes < 1)
        for (const Sheet* each : {&speedSheet, &altitudeSheet})
          for (int edge : {CY - halfHeight, CY + halfHeight - 1})
            if (edge >= each->y && edge < each->y + each->h) fill(each->x + 4, edge, each->w - 8, 1, ice, 18);
    }
    // The altimeter setting at the foot of the altitude column, and the GPS's suggestion over it.
    int baroFrom = gpsAltitudeCheck.advising() ? baroHintY(true) - 4 : 316;
    target(altitudeSheet.x - 4, baroFrom, altitudeSheet.w + 8, altitudeSheet.y + altitudeSheet.h + 2 - baroFrom, OpenBaro);
    // The targets: a drag on the strip or a tape sets its bug there; a tap on it, its head or its reading
    // opens its sheet. Gliding, the altitude's head opens the emergency page: there is no altitude to set.
    if (s.hdg) target(stripLeft, 0, stripRight - stripLeft, 48, StripTouch);
    if (s.ias) target(speedSheet.x, speedSheet.y, speedSheet.w, 318 - speedSheet.y, SpeedTouch);
    if (glide::panel->active)
      target(altitudeSheet.x, altitudeSheet.y, altitudeSheet.w, 44, OpenEmergency);
    else if (s.alt)
      target(altitudeSheet.x, altitudeSheet.y, altitudeSheet.w, baroFrom - altitudeSheet.y, TapeTouch);
    { PerfTimer t{26}; drawShelf(s); }
    PerfTimer extrasTimer{27};
    // The simulator and driving at the top right; what is not as it should be, and the pilot's modes, in the alert
    // list at the top left (flightChips).
    const FlightChips chips = flightChips(s);
    drawModeChips(chips);
    drawAlertList(chips);
    // Not while the alert under the altimeter card is in its row.
    if (!powerOn.running && !(page == Altimeter && alerts.text)) drawGpsChip(s);
    { PerfTimer t{36}; drawAirspaceLine(); }  // Airspace: while no alert is up.
    drawDirectorEditor(s);  // A sheet over the chips; an alert over the sheet.
    if (!s.att && !s.attAligning && !booting) drawGpsTurn();
    drawAlertLog();
    drawAlerts(alertTop());
    // Upside down the sky pointer is at the foot of its circle, where the banner sits: drawn again over it,
    // as which way is up is the one thing an inverted pilot needs besides the roll.
    if (alerts.text && s.att && fabsf(s.bank) > 110 && rowsVisible(CY - 114, CY + 114))
      drawSkyPointer(s.bank, true);
  }
  PerfTimer t{28};
  drawBar(s);
}

// Altimeter setting, over the flight display.
constexpr int baroSteps[] = {-10, -1, 1, 10};
// Its card: a sheet against the altitude column, as the altitude's own sheet is, so the nose and the left
// wing stay in sight. A touch off it cancels the edit, as a touch off any sheet over the flight display shuts
// the sheet (touchDown, PanelActions.h). Its foot leaves the alert room under it, over the bar.
constexpr int baroCardW = 256, baroCardX = altitudeSheet.x - 8 - baroCardW, baroCardY = 60, baroCardH = 276;
// The setting GPS gives, for the card's GPS key: always one while there is a GPS altitude (SNS-166). While
// the setting check offers one (SNS-158), that one, so the card, the tape and the advisory's line agree;
// else the card's own, steadied. 0 with no GPS altitude.
inline int gpsCardSetting() {
  const GpsAltitudeCheck& c = gpsAltitudeCheck;
  if (!shown.gpsAlt) return 0;
  if (c.settingOff && c.suggested) return constrain(c.suggested, minBaro, maxBaro);
  return c.cardSetting ? constrain(c.cardSetting, minBaro, maxBaro) : 0;
}
// What qualifies the card's GPS setting, short, at its key's top right: nothing while the check offers it; a
// reason in amber while GPS altitude is doubted; else how far it may be out.
inline const char* gpsCardQualifier(Tint& tone) {
  const GpsAltitudeCheck& c = gpsAltitudeCheck;
  tone = tint::Faint;
  if (c.settingOff && c.suggested) return "";
  switch (c.why) {
    case GpsAltitudeCheck::Doubted: tone = tint::Amber; return "DOUBTED";
    case GpsAltitudeCheck::Interference: tone = tint::Amber; return "INTERFERENCE";
    case GpsAltitudeCheck::Settling: return "SETTLING";
    case GpsAltitudeCheck::AboveTransition: return "ABOVE 18,000";
    default: break;
  }
  return c.cardBound ? fmt(PLUSMINUS "%d.%02d", c.cardBound / 100, c.cardBound % 100) : "";
}
// A preset: a cell with its name at the top left, a qualifier at the top right and the setting under them.
// Lit in ice, as anything chosen is, while it is the setting being dialled.
void baroPreset(int x, int y, int w, int h, const char* name, int hundredths, const char* qualifier, Tint qualifierTone,
                uint16_t figureTone, Action action) {
  bool lit = hundredths && hundredths == draftBaro;
  fill(x, y, w, h, lit ? selectedFill : keyFill);
  edge(x, y, w, h, white, hair);
  if (lit) fill(x + 1, y + h - 3, w - 2, 2, ice);
  label(x + 10, y + 16, name, lit ? ice : dim);
  if (*qualifier) label(x + w - 10, y + 16, qualifier, qualifierTone, Right, 1);
  if (hundredths) {
    textMid(k17, x + w / 2, y + h - 15, fmt("%d.%02d", hundredths / 100, hundredths % 100), lit ? ice : figureTone, Centre);
    target(x, y, w, h, action);
  } else
    textMid(k17, x + w / 2, y + h - 15, DASH " " DASH, faint, Centre);
}
// An altitude in the card's head: its label over the figure and FT. Dashes when there is none.
void baroAltitude(int x, int y, int w, const char* name, bool known, long feet, uint16_t tone) {
  label(x + 10, y + 16, name);
  if (!known) {
    text(k17, x + w - 10, y + 37, DASH " " DASH " " DASH, faint, Right);
    return;
  }
  int unit = textWidth(b12, "FT", 1.3f);
  text(b12, x + w - 10, y + 37, "FT", dim, Right, 1.3f);
  text(k22, x + w - 10 - unit - 5, y + 38, thousands(feet), tone, Right);
}
void drawBaroEditor() {
  drawFlight();
  targetCount = 0;
  constexpr int x = baroCardX, y = baroCardY, w = baroCardW, pad = 8, ix = x + pad, iw = w - 2 * pad;
  // Opaque, unlike a director's sheet: nothing behind it reads through its figures.
  box(x, y, w, baroCardH, rgb(0x060B12));
  box(x, y, w, baroCardH, white, 3, 1);
  // In three groups, top to bottom: what the altimeter and GPS read, the setting and the ways to dial it, and
  // what to do with it. The indicated altitude is the draft's: it moves as the setting is dialled.
  label(ix + 2, y + 20, "ALTIMETER SETTING", faint);
  constexpr int altY = y + 26, altH = 46, half = iw / 2;
  bool known = isfinite(altitudeTape.value);
  float indicated = shown.altFt - baroOffsetFt + altitudeOffset(draftBaro);
  fill(ix, altY, iw, altH, cardFill);
  edge(ix, altY, iw, altH, white, hair);
  fill(ix + half, altY + 1, 1, altH - 2, white, hair);
  baroAltitude(ix, altY, half, "INDICATED", known, lroundf(indicated / 10) * 10, ink);
  baroAltitude(ix + half, altY, iw - half, "GPS", shown.gpsAlt, lroundf(shown.gpsAltFt / 10) * 10, ink);
  // Between the two, in words: how far apart they read. Amber past 300 ft, where a setting is worth a look. A
  // setting that could not be saved says so here instead: under the keys there is no room for it.
  if (baroSaveError)
    text(b13, ix + iw / 2, altY + altH + 16, "Could not save. Tap Set to retry.", amber, Centre);
  else if (known && shown.gpsAlt) {
    long apart = lroundf((shown.gpsAltFt - indicated) / 10) * 10;
    const char* words = labs(apart) < 20 ? "Indicated agrees with GPS"
                        : fmt("Indicated %s ft %s GPS", thousands(labs(apart)), apart > 0 ? "below" : "above");
    text(b13, ix + iw / 2, altY + altH + 16, words, labs(apart) > 300 ? amber : dim, Centre);
  } else
    text(b13, ix + iw / 2, altY + altH + 16, known ? "No GPS altitude" : "No altitude source", faint, Centre);
  // The setting being dialled: ice once it is not the one in use, as a target set is, until Set.
  constexpr int valueY = altY + altH + 22, valueH = 44;
  {
    bool pending = draftBaro != baroSetting;
    const char* figure = fmt("%d.%02d", draftBaro / 100, draftBaro % 100);
    int unit = textWidth(b15, "inHg"), fw = textWidth(k40, figure), left = ix + (iw - fw - 8 - unit) / 2;
    int end = text(k40, left, valueY + 38, figure, pending ? ice : ink);
    text(b15, end + 8, valueY + 38, "inHg", dim);
  }
  // Steps, then the two settings a pilot dials whole: standard pressure and the one GPS gives.
  constexpr int stepY = valueY + valueH + 2, stepH = 36;
  const char* labels[] = {MINUS "0.10", MINUS "0.01", "+0.01", "+0.10"};
  for (int i = 0; i < 4; i++) {
    int kx = ix + i * iw / 4, kw = ix + (i + 1) * iw / 4 - kx + (i < 3);
    key(kx, stepY, kw, stepH, labels[i], BaroStep, i, Plain, true, k17);
  }
  constexpr int presetY = stepY + stepH - 1, presetH = 44;
  baroPreset(ix, presetY, half + 1, presetH, "STD", standardBaro, "", tint::Faint, ink, BaroStandard);
  Tint qualifierTone;
  const char* qualifier = gpsCardQualifier(qualifierTone);
  const GpsAltitudeCheck& c = gpsAltitudeCheck;
  bool offered = c.settingOff && c.suggested;
  baroPreset(ix + half, presetY, iw - half, presetH, "GPS", gpsCardSetting(), qualifier, qualifierTone, offered ? ice : ink,
             BaroUseGps);
  constexpr int actionH = 40, actionY = y + baroCardH - pad - actionH;
  key(ix, actionY, half + 1, actionH, "Cancel", BaroCancel);
  key(ix + half, actionY, iw - half, actionH, "Set", BaroSet, 0, Selected);
  // The alert, which the card would cover in its place, below the card, where the data line and the
  // director's cards give way to it (drawFlight).
  drawAlerts(y + baroCardH + 8);
}
