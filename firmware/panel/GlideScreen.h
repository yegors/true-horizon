#pragma once
// The engine-out glide on the panel: what Glide.h works out, kept for the screens once a
// frame, and the one action that declares a glide.
//
// Emergency (from the menu, or the right card while gliding) is one page for an engine out,
// laid out as the drill pilots learn it: A, airspeed, best glide and how near it the aircraft
// is; B, the best field, the fields the glide reaches, the best first, each with how far, which
// way, its runway, its frequency and the height to spare; C, the calls. Opening it declares
// nothing. A tap on a field declares the glide, and the page goes back to where it came from:
//  - direct to it, the director on, following the leg and holding best-glide speed by pitch;
//  - on the map: track up, re-centred, ranged to hold the field, the profile open, cut along
//    the line to the field with the glide path on it. On the flight display nothing is taken
//    away: the bars, the two cards and the bar say it;
//  - a chime, and nothing written: the bar already names the field and the height to spare.
// From then the panel answers one question, is the field still made (glide::Watch), and speaks
// only when the answer changes. The page then has End glide, which puts back the leg that was
// being flown, levels the director on the present heading and altitude (or turns it off, if
// it was off), and puts the map back as it was.
// A direct-to chosen during a glide is a change of field: the glide goes there. The glide ends
// by itself when the route is ended, or on the ground at the field.
struct GlideBefore {
  ActiveLeg leg;
  bool directorOn = false;
  bool map = false;  // The map's own was changed, and is to be put back.
  MapUp up = TrackUp;
  int range = 0;
  bool profileOpen = false;
};
GlideBefore glideBefore;
bool glideFollow = false;  // Follow the leg once it has a course.
bool glideMapFitted = false;
// The Emergency page's field list: its rows, from the top of the first.
// The Emergency page: its left column, then the fields' list to the right of the line, a row each.
constexpr int emergencySplit = 272, emergencyListX = emergencySplit + 1, emergencyListW = W - emergencyListX,
              emergencyRowsTop = headH + 41, emergencyRowH = 76;

inline void glideSay(const char* words, bool caution) {
  glide::Panel& p = *glide::panel;
  snprintf(p.notice, sizeof(p.notice), "%s", words);
  p.noticeCaution = caution;
  p.noticeAt = frameNow ? frameNow : 1;
  if (soundLevel) playChime();
}
inline const char* airportIdent(uint16_t airport) {
  return airport == glide::noAirport ? "" : navdata::airports[airport].ident;
}
// The map as a glide wants it: the aircraft in the middle, its track up, the field and the area
// reached on it. The height to spare is in the chip at its foot; the profile is a tap away.
void fitGlideMap() {
  glide::Panel& p = *glide::panel;
  MapState& m = mapState;
  if (!glideBefore.map) {
    glideBefore.map = true;
    glideBefore.up = m.up;
    glideBefore.range = m.range;
    glideBefore.profileOpen = m.profileOpen;
  }
  m.up = TrackUp;
  m.panned = m.selected = false;
  m.panEast = m.panNorth = 0;
  m.profileOpen = false;
  float nm = p.judged ? p.now.nm : shown.place ? roughNm(shown.placeLatitude, shown.placeLongitude, p.to.latitude, p.to.longitude) : 5;
  int r = 0;
  while (r < mapRangeCount - 1 && mapRanges[r] < nm * 1.08f) r++;
  m.range = r;
  glideMapFitted = true;
}
// Declare the glide: direct to the field, steered there at best glide. For the Emergency
// page's rows, and for any other page that lists a field.
void glideTo(const Waypoint& w) {
  glide::Panel& p = *glide::panel;
  if (!p.active) {
    glideBefore = GlideBefore();
    glideBefore.leg = leg;
    glideBefore.directorOn = director.lateralSet() || director.verticalSet();  // An escape is not something set.
  }
  int index = findAirport(w);
  p.active = true;
  p.to = w;
  p.airport = index >= 0 ? uint16_t(index) : glide::noAirport;
  p.watch.begin();
  p.spare = glide::Rounded();
  p.others = glide::Chooser();
  p.another = false;
  p.declaredAt = frameNow ? frameNow : 1;
  p.slowSince = 0;
  p.holdingSince = p.holdingAt = 0;
  p.holdingFpm = NAN;
  p.holdingSaid = false;
  // What is known of it already: the worker's judgement, or wind and height alone until it has one.
  const glide::Field* known = p.known && index >= 0 ? glide::fieldOf(*glide::result, uint16_t(index)) : nullptr;
  p.judged = known != nullptr;
  if (known) p.now = *known;
  float spare = known ? known->spare.ft : glide::spareFor(w);
  p.spareFt = isfinite(spare) && spare > -90000 ? p.spare.update(spare) : NAN;
  flyDirect(w, -1);
  observe();
  FdInputs in = directorInputs();
  setBothAxes(in);
  in.glideKt = aircraft.glideKt;
  director.selectGlide(in);
  glideFollow = !director.selectNav(directorInputs());
  editor.open = NoEditor;
  glideMapFitted = false;
  if (page == MapPage) fitGlideMap();
  // Nothing written: the field and the height to spare are the bar's, from now on. The chime says it began.
  p.notice[0] = 0;
  if (soundLevel) playChime();
}
// The glide is over. `restore` puts back what was being flown; without it the leg stays.
void endGlide(bool restore) {
  glide::Panel& p = *glide::panel;
  if (!p.active) return;
  p.active = p.judged = p.another = false;
  p.notice[0] = 0;  // What it last said was about the glide: it goes with it.
  glideFollow = false;
  if (restore) {
    leg = glideBefore.leg;
    observe();
  }
  if (director.on) {
    if (!glideBefore.directorOn)
      director.disengage();  // The glide turned the bars on: they go with it.
    else {
      // The present heading and the present attitude, with the altitude bug brought down to
      // where the aircraft is. Never a held altitude, and never the one from before: the
      // panel cannot know the engine is back, and bars that hold an altitude without one
      // fly the aircraft up to the stall.
      FdInputs in = directorInputs();
      if (!director.selectHeading(in, true)) {
        director.lateral = FlightDirector::Roll;
        director.lateralRevertedAt = 0;  // Chosen here, so nothing from before comes back.
      }
      if (isfinite(in.altitudeFt)) director.setAltitude(int(lroundf(in.altitudeFt)));
      director.vertical = FlightDirector::Pitch;
      director.verticalRevertedAt = 0;
      director.aimedAltitude = director.selectedAltitude;
      director.pitchReference = isfinite(in.pitch) ? in.pitch : 0;
    }
  }
  if (glideBefore.map && restore) {
    mapState.up = glideBefore.up;
    mapState.range = glideBefore.range;
    mapState.profileOpen = glideBefore.profileOpen;
    if (mapState.up == DestinationUp && !leg.active) mapState.up = NorthUp;
  }
  glideBefore.map = false;
}

// Once a frame, before the terrain is asked: what the worker is to work out next, and what it
// last worked out, made ready for the screens.
// The fields to offer for a glide: the best, then the next best in reach. `offer` takes
// Panel::offers of them, noAirport where there are fewer. The Emergency page's rows, and the list
// the phone is sent (PhoneLink.h).
inline int glideOffers(const glide::Panel& p, const glide::Result& r, uint16_t* offer) {
  using namespace glide;
  for (int i = 0; i < Panel::offers; i++) offer[i] = noAirport;
  int count = 0;
  if (p.known && !p.active && p.anyField) offer[count++] = p.best.airport;
  int most = p.active ? Panel::offers - 2 : Panel::offers;  // Gliding: its own row and End glide take two.
  while (p.known && count < most) {
    const Field* next = nullptr;
    for (int i = 0; i < r.fieldCount; i++) {
      const Field& f = r.field[i];
      bool taken = p.active && f.airport == p.airport;
      for (int k = 0; k < count; k++) taken = taken || f.airport == offer[k];
      if (f.spare.ft < 0 || taken) continue;
      if (!next || better(f.airport, f.spare.ft, next->airport, next->spare.ft)) next = &f;
    }
    if (!next) break;
    offer[count++] = next->airport;
  }
  return count;
}

void stepGlide(uint32_t now) {
  using namespace glide;
  const Shown& s = shown;
  Panel& p = *panel;
  // What to ask. A glide is only worked out from a fix, or dead reckoning still within a mile,
  // and an altitude: the GPS's or the simulator's where there is one, so it compares with the
  // stored ground, else the altimeter's.
  Ask a;
  a.at = now;
  bool sure = s.placeSource == PositionSource::Gps || (s.placeSource == PositionSource::DeadReckoning && s.placeUncertaintyNm < 1);
  float geometric = s.gpsAlt ? terrainAltitudeFt(s) : NAN;
  a.altitudeFt = isfinite(geometric) ? geometric : s.alt ? s.altFt : NAN;
  a.want = s.place && sure && isfinite(a.altitudeFt);
  if (!a.want) a.altitudeFt = 0;
  a.latitude = s.placeLatitude;
  a.longitude = s.placeLongitude;
  a.trackDeg = s.course && !s.courseFromNose && isfinite(s.courseKt) && s.courseKt >= 30 ? s.courseTrue : NAN;
  a.indicatedKt = s.ias ? s.iasKt : NAN;
  if (positionKeeper.windKnown()) {
    a.windNorthKt = positionKeeper.windNorthKt;
    a.windEastKt = positionKeeper.windEastKt;
  }
  a.glideKt = aircraft.glideKt;
  a.ratio = aircraft.glideRatio;
  a.arriveFt = aircraft.arriveFt;
  a.reach = page == MapPage || p.active || page == Emergency;
  const Waypoint* to = p.active ? &p.to : leg.active ? &leg.to : nullptr;
  if (to) {
    a.to = true;
    a.toLatitude = to->latitude;
    a.toLongitude = to->longitude;
    a.toElevationFt = to->elevationFt;
  }
  ask = a;
  // No terrain store: the fields are judged here, by wind and height alone.
  if (!terrain::fetch) {
    NoGround none;
    work(ask, none, 0);
  }
  bool fresh = acquire();
  const Result& r = *result;
  p.known = a.want && r.valid && now - r.at < 5000;
  if (!p.known) p.anyField = p.inReach = p.another = false;

  // A direct-to chosen while gliding is a change of field; a route ended is the glide ended.
  if (p.active && !leg.active)
    endGlide(false);
  else if (p.active && !sameWaypoint(leg.to, p.to)) {
    Waypoint next = leg.to;
    glideTo(next);
  }
  if (!p.known) p.reachedCount = 0;
  if (fresh && p.known) {
    p.noteReached(r);
    int best = p.chooser.update(r, now);
    p.anyField = best >= 0 && r.field[best].spare.ft > -90000;
    if (p.anyField) p.best = r.field[best];
    p.inReach = p.anyField && p.best.spare.ft >= 0;
    if (p.active) {
      const Field* target = r.toIs(p.to.latitude, p.to.longitude) ? &r.toField
                            : p.airport != noAirport              ? fieldOf(r, p.airport)
                                                                  : nullptr;
      p.judged = target && target->spare.ft > -90000;
      if (p.judged) {
        p.now = *target;
        int other = p.others.update(r, now, p.airport);
        p.another = other >= 0 && r.field[other].spare.ft >= 0;
        if (p.another) p.other = r.field[other];
        Event e = p.watch.update(p.now.spare.ft, p.now.secondsToGo, p.another ? p.other.airport : noAirport,
                                 p.another ? p.other.spare.ft : 0, now);
        p.spareFt = p.spare.update(p.watch.spareFt);
        if (e == OutOfReach)
          glideSay(p.another ? fmt("%s out of reach " DOT " %s is in reach", p.to.ident, airportIdent(p.other.airport))
                             : fmt("%s out of reach", p.to.ident),
                   true);
        else if (e == Better)
          glideSay(fmt("%s is the better field " DOT " %s", airportIdent(p.other.airport), spareWords(p.other.spare.ft)), false);
        else if (e == Shrinking)
          glideSay("Margin shrinking", true);  // How much is left is the bar's.
      }
    }
  }
  if (p.active) {
    // The bars: best glide by pitch for as long as there is an airspeed, and along the leg
    // once it has a course. A heading the pilot picks afterwards is the pilot's.
    FdInputs in = directorInputs();
    float off = s.ias ? fabsf((isfinite(director.iasSmooth) ? director.iasSmooth : s.iasKt) - aircraft.glideKt) : NAN;
    p.onSpeed = isfinite(off) && off < (p.onSpeed ? 5 : 3);
    if (director.on && director.vertical != FlightDirector::Glide) director.selectGlide(in);
    // An escape from the ground ahead ends on a heading: the glide goes back to its field after it.
    if (p.escaping && !director.escaping()) glideFollow = true;
    p.escaping = director.escaping();
    if (glideFollow && director.on && navNow.valid && director.selectNav(in)) glideFollow = false;
    // Over the field with height still to lose, the leg would carry the aircraft on past it and out of reach.
    // Once it is going away from the field, more than 0.6 NM past it, the leg starts again from here: the
    // bars turn back, and the glide comes down in passes over the field rather than miles beyond it.
    if (s.place && s.course && !s.courseFromNose && leg.active && sameWaypoint(leg.to, p.to)) {
      float nm = roughNm(s.placeLatitude, s.placeLongitude, p.to.latitude, p.to.longitude);
      float bearing =
          float(directLeg(s.placeLatitude, s.placeLongitude, p.to.latitude, p.to.longitude).trueBearing);
      bool away = fabsf(remainderf(bearing - s.courseTrue, 360)) > 100;
      if (nm > .6f && nm < 3 && away && now - p.turnedBackAt > 20000) {
        leg.fromLatitude = s.placeLatitude;
        leg.fromLongitude = s.placeLongitude;
        leg.lengthNm = nm;
        p.turnedBackAt = now ? now : 1;
      }
    }
    if (page == MapPage && !glideMapFitted) fitGlideMap();
    // A glide cannot hold its height at best glide or faster: if it does for 20 s, the engine is giving
    // power again. The panel cannot know that it will go on doing so, so it asks, once, and the notice
    // opens Emergency, where End glide is; it never ends the glide by itself.
    float held = p.holdingAt ? fminf(.5f, (now - p.holdingAt) * .001f) : 0;
    p.holdingAt = now ? now : 1;
    if (s.vs) p.holdingFpm = isfinite(p.holdingFpm) ? p.holdingFpm + (s.vsFpm - p.holdingFpm) * held / 8 : s.vsFpm;
    bool holding = s.vs && s.ias && p.holdingFpm > -200 && s.iasKt > aircraft.glideKt - 5 &&
                   airGroundState.state == AirGround::Airborne;
    if (!holding)
      p.holdingSince = 0;
    else if (!p.holdingSince)
      p.holdingSince = now ? now : 1;
    else if (!p.holdingSaid && now - p.holdingSince > 20000) {
      p.holdingSaid = true;
      glideSay("Holding height " DOT " end the glide?", false);
    }
    // On the ground at the field: done.
    bool slow = s.gs && s.gsKt < 30 && p.judged && p.now.nm < 1.5f && now - p.declaredAt > 20000;
    if (!slow)
      p.slowSince = 0;
    else if (!p.slowSince)
      p.slowSince = now ? now : 1;
    else if (now - p.slowSince > 5000) {
      endGlide(false);
      director.disengage();
    }
  }

  // The area, eased toward the newest result so its edge moves and never jumps.
  float dt = p.easedAt ? fminf(.5f, (now - p.easedAt) * .001f) : 0;
  p.easedAt = now;
  bool area = p.known && r.reach;
  if (area) {
    float k = p.area ? fminf(1, dt / 1.2f) : 1;
    for (int i = 0; i < radials; i++) p.shownNm[i] += (r.reachNm[i] - p.shownNm[i]) * k;
    p.area = true;
  } else if (p.areaLit <= 0)
    p.area = false;
  p.areaLit = fmaxf(0, fminf(1, p.areaLit + (area ? dt / .4f : -dt / .6f)));

  if (p.notice[0] && now - p.noticeAt > 9000) p.notice[0] = 0;
  // The fields the page's rows glide to (glideOffers).
  bool listing = page == Emergency;
  if (listing) {
    uint16_t offer[Panel::offers];
    glideOffers(p, r, offer);
    // The rows are worked out as the page opens and then hold still, so a field never moves
    // under the finger: they change only when one of them is no longer a field at all, or the
    // glide was declared or ended under the open page.
    bool settle = !p.listing || p.offeredActive != p.active || p.offer[0] == noAirport;
    for (int i = 0; i < Panel::offers && !settle; i++) settle = p.offer[i] != noAirport && !fieldOf(r, p.offer[i]);
    if (settle) {
      for (int i = 0; i < Panel::offers; i++) p.offer[i] = offer[i];
      p.offeredActive = p.active;
    }
  }
  p.listing = listing;
}

// Feet to spare for the GLIDE tag beside a field: at or above zero when the glide reaches it,
// steadied as the map's marks are. NAN when it cannot be told.
inline float glideTagFt(const Waypoint& w) {
  float spare = glide::spareFor(w);
  int index = findAirport(w);
  if (!isfinite(spare) || index < 0 || !glide::panel->known || !glide::fieldOf(*glide::result, uint16_t(index))) return spare;
  return glide::panel->reaches(uint16_t(index)) ? fmaxf(spare, 0) : fminf(spare, -1);
}

// ---- The Emergency page ---------------------------------------------------------------------
inline const char* runwayWords(uint16_t airport) {
  const navdata::Airport& a = navdata::airports[airport];
  unsigned surface = (a.flags >> 2) & 3;
  return fmt("%s ft%s", thousands(long(a.runwayHundredsFt) * 100), surface == 1 ? " hard" : surface == 2 ? " soft" : "");
}
// Which way the field is from the track: an arrow in a ring, up for straight ahead, as the
// bearing pointers of other avionics. A dot without a track to turn from.
void fieldPointer(int x, int y, float bearing, uint16_t c) {
  const Shown& s = shown;
  circle(x, y, 15, white, 4, 1);
  if (!s.course || !isfinite(bearing)) {
    circle(x, y, 2, faint);
    return;
  }
  float a = remainderf(bearing - s.courseTrue, 360) * 0.0174532925f, sn = sinf(a), cs = cosf(a);
  auto at = [&](float along, float across, float& px, float& py) {
    px = x + along * sn + across * cs;
    py = y - along * cs + across * sn;
  };
  float tx, ty, bx, by, lx, ly, rx, ry;
  at(10, 0, tx, ty);
  at(-9, 0, bx, by);
  at(4, -5, lx, ly);
  at(4, 5, rx, ry);
  stroke(bx, by, tx, ty, 1.2f, c);
  stroke(lx, ly, tx, ty, 1.2f, c);
  stroke(rx, ry, tx, ty, 1.2f, c);
}
// The words under a field: the turn to it, its runway and its frequency.
const char* fieldDetail(const glide::Field& f) {
  const Shown& s = shown;
  const char* turn = "";
  if (s.course && isfinite(f.bearing)) {
    long t = lroundf(remainderf(f.bearing - s.courseTrue, 360));
    turn = labs(t) <= 10 ? "Ahead" : fmt("Turn %ld" DEG " %s", labs(t), t < 0 ? "left" : "right");
  }
  if (f.airport == glide::noAirport) return turn;
  const navdata::Airport& a = navdata::airports[f.airport];
  const char* radio = a.commKhz ? fmt(" " DOT " %s %s", a.flags & 32 ? "Twr" : "CTAF", frequencyText(a.commKhz)) : "";
  return fmt("%s%s%s%s", turn, *turn ? " " DOT " " : "", runwayWords(f.airport), radio);
}
// One field, a row of the list: `style` 0 the best, the one to tap first; 1 another; 2 the one being
// glided to (not a key). The best in reach and the one flown to carry the director's magenta.
void emergencyRow(int y, const glide::Field& f, const char* ident, int style, int arg) {
  constexpr int x = emergencyListX, w = emergencyListW, h = emergencyRowH - 1, right = W - 16;
  bool reaches = f.spare.ft >= 0, primary = style == 0 && reaches;
  rowGround(x, y, w, h, primary || style == 2, navInk);
  uint16_t main = style == 2 ? navInk : ink, quiet = dim;
  fieldPointer(x + 34, y + h / 2, f.bearing, main);
  text(k22, x + 64, y + 32, ident, main);
  const char* where = fmt("%s NM " DOT " %s" DEG "%s", oneFigure(f.nm), heading3(north.shown(f.bearing)), north.suffix());
  text(b15s, x + 156, y + 31, where, ink);
  {
    Clip words(x + 64, y, w - 64 - 132, h);
    text(b13, x + 64, y + 56, fieldDetail(f), quiet);
  }
  long figure = glideRound(f.spare.ft);
  text(k22, right, y + 32, thousands(labs(figure)), reaches ? good : amber, Right);
  label(right, y + 56, reaches ? "FT TO SPARE" : "FT SHORT", reaches ? quiet : amber, Right);
  if (style != 2) target(x, y, w, emergencyRowH, GlideTo, arg);
}
// End glide, in the head beside Close while a glide is flown.
constexpr int endGlideW = 124;
void drawEmergency() {
  using namespace glide;
  const Shown& s = shown;
  Panel& p = *panel;
  const Result& r = *result;
  // Only this page's own controls: none of the page under it, nor the last frame's.
  targetCount = 0;
  backdrop();
  // The head: what is flown, and Close in the corner as on every page, back to where it was opened from.
  const char* about = p.active ? (isfinite(p.now.secondsToGo) && p.judged
                                      ? fmt("Engine out " DOT " %s to %s at %.0f kt", clockText(p.now.secondsToGo), p.to.ident, aircraft.glideKt)
                                      : fmt("Engine out " DOT " gliding to %s", p.to.ident))
                               : "Engine out";
  pageHead("EMERGENCY", about, CloseEmergency, p.active ? closeX - endGlideW : closeX);
  if (p.active) headKey(closeX, endGlideW, "End glide", GlideEnd);
  constexpr int split = emergencySplit, left = 16, right = split - 16;
  vline(split, headH + 1, H);

  // A: airspeed.
  constexpr int a = headH;
  label(left, a + 25, "A " DOT " AIRSPEED");
  const char* best = fmt("%.0f", aircraft.glideKt);
  text(k40, left - 2, a + 80, best, gold);
  int after = left - 2 + textWidth(k40, best);
  label(after + 10, a + 60, "KT", ink);
  label(after + 10, a + 78, "BEST GLIDE");
  rule(left, right, a + 96);
  text(b13, left, a + 121, "Indicated", dim);
  if (s.ias) {
    float off = s.iasShownKt - aircraft.glideKt;
    bool on = fabsf(off) < 5;
    text(b15s, right, a + 121,
         on ? fmt("%.0f kt " DOT " on speed", s.iasShownKt) : fmt("%.0f kt " DOT " %s %.0f", s.iasShownKt, off < 0 ? "slow" : "fast", fabsf(off)),
         on ? good : amber, Right);
  } else {
    text(b15s, right, a + 121, "No airspeed", faint, Right);
  }
  rule(left, right, a + 134);
  text(b13, left, a + 159, "Glide ratio", dim);
  text(b15s, right, a + 159, fmt("%.1f : 1", aircraft.glideRatio), ink, Right);

  // C: the calls.
  constexpr int c = a + 176;
  hline(0, split, c);
  label(left, c + 25, "C " DOT " CALL");
  auto call = [&](int y, const char* name, const char* value) {
    text(b13, left, y, name, dim);
    text(k29, right, y + 4, value, ink, Right);
  };
  call(c + 62, "Squawk", "7700");
  rule(left, right, c + 78);
  call(c + 112, "Guard", "121.5");
  rule(left, right, c + 128);
  // The field's own frequency: the one being glided to, else the best.
  uint16_t field = p.active ? p.airport : p.known && p.anyField ? p.best.airport : noAirport;
  if (field != noAirport && navdata::airports[field].commKhz) {
    const navdata::Airport& ap = navdata::airports[field];
    call(c + 162, fmt("%s %s", ap.ident, ap.flags & 32 ? "Tower" : "CTAF"), frequencyText(ap.commKhz));
  } else {
    text(b13, left, c + 162, "Mayday " DOT " position " DOT " intentions", faint);
  }
  // What the figures stand on, at the foot of the column. Only what is short of the best is amber:
  // the terrain not read yet, never the wind.
  constexpr int foot = c + 180;
  hline(0, split, foot);
  label(left, foot + 24, positionKeeper.windKnown()
                             ? fmt("WIND %s" DEG " %.0f KT", heading3(north.shown(positionKeeper.windFrom())), positionKeeper.windKt())
                             : "STILL AIR");
  // What the figures were checked against: "OVER TERRAIN" read as where the aircraft was, mid-lake.
  if (p.known) label(left, foot + 44, r.terrain ? "TERRAIN CHECKED" : "TERRAIN NOT CHECKED", r.terrain ? dim : amber);

  // B: the fields.
  int fields = 0;
  while (fields < Panel::offers && p.offer[fields] != noAirport) fields++;
  const char* title = !p.known     ? "B " DOT " BEST FIELD"
                      : p.active   ? "B " DOT " GLIDING TO"
                      : p.inReach  ? "B " DOT " FIELDS IN REACH"
                      : p.anyField ? "B " DOT " NO FIELD IN REACH " DOT " GLIDE TOWARD"
                                   : "B " DOT " NO FIELD NEAR";
  constexpr int listMid = emergencyListX + emergencyListW / 2;
  label(emergencyListX + 16, headH + 25, title, p.known && !p.active && !p.inReach ? amber : dim);
  hline(emergencyListX, W, emergencyRowsTop - 1);
  if (!p.known) {
    textMid(b15, listMid, 252, "A glide needs a position and an altitude", dim, Centre);
    textMid(b13, listMid, 278, !s.place ? "No GPS fix, and no position reckoned" : "No altitude to glide from", faint, Centre);
    return;
  }
  if (fields) label(W - 16, headH + 25, p.active ? "TAP ANOTHER TO CHANGE" : "TAP A FIELD TO GLIDE", faint, Right);
  int y = emergencyRowsTop;
  if (p.active) {
    Field now = p.now;
    if (!p.judged) now.spare.ft = glide::spareFor(p.to);
    if (isfinite(p.spareFt)) now.spare.ft = p.spareFt;  // The figure the bar shows, not a second one.
    if (now.airport == noAirport) now.airport = p.airport;  // Its runway and frequency, when it is an aerodrome.
    emergencyRow(y, now, p.to.ident, 2, 0);
    y += emergencyRowH;
  }
  for (int i = 0; i < fields; i++)
    if (const Field* f = fieldOf(r, p.offer[i])) {
      emergencyRow(y, *f, airportIdent(f->airport), p.active ? 1 : i == 0 ? 0 : 1, i);
      y += emergencyRowH;
    }
  if (!p.active && !fields) textMid(b15, listMid, 262, "No runway of 1,500 ft or more is near", dim, Centre);
}
