#pragma once
// The engine-out glide on the map and its profile (Glide.h). Part of MapScreen.h, which calls
// in here and nowhere else for it:
//   prepareMap    glideProfileAsk()    the profile is cut along the line to the field
//                 layoutGlideReach()   the area's edge on this frame's map, once for every band
//   layoutMap     glideMarkInk()       an aerodrome the glide reaches is green
//   drawMap       drawGlideReach()     the area, over the ground and under everything else
//   pathFt        glidePathFt()        the path the profile draws and scales to
//   gradeProfile  glideProfileFloorFt(), and no clearance grade: the glide says its own
//   drawProfile   drawGlideProfile()   the glide path, the arrival and the height to spare
//
// The area is a thin green line with a dark edge: where the glide reaches the ground with the
// arrival height in hand, shaped by the terrain and the wind. Green is "made". It is a line
// and not a tint so the ground's own colours, and the amber of ground near the aircraft's
// altitude, read as they always do. While a glide is declared the map outside the line is
// also dimmed: what cannot be reached steps back, and nothing is added to what can.

struct GlideLayer {
  bool shown = false;
  unsigned edge = 0, veil = 0;  // Alphas.
  float xy[2 * glide::radials];
  float top = 0, bottom = 0;  // The rows the area spans.
  bool best = false;          // Ring the best field: the one the GLIDE key would go to.
  float bestX = 0, bestY = 0;
};
GlideLayer* glideLayer = psram::make<GlideLayer>();
float glideVeil = 0;  // 0..1, eased: the dimming outside the area while gliding.
constexpr unsigned glideVeilFull = opaque / 2;  // Half-way to the map's dark: what a shift gives.

// Once a frame.
void layoutGlideReach(float dt) {
  const glide::Panel& p = *glide::panel;
  const MapFrame& v = mapFrame;
  GlideLayer& g = *glideLayer;
  glideVeil = fmaxf(0, fminf(1, glideVeil + (p.active ? dt / .5f : -dt / .5f)));
  g.shown = p.area && p.areaLit > 0 && v.own;
  g.best = false;
  if (!g.shown) return;
  float ax, ay;
  v.at(v.ownLatitude, v.ownLongitude, ax, ay);
  g.top = 1e9f, g.bottom = -1e9f;
  for (int i = 0; i < glide::radials; i++) {
    float a = v.screenAngle(i * (360.f / glide::radials)), r = p.shownNm[i] * v.ppn;
    float x = ax + sinf(a) * r, y = ay - cosf(a) * r;
    g.xy[2 * i] = x;
    g.xy[2 * i + 1] = y;
    g.top = fminf(g.top, y);
    g.bottom = fmaxf(g.bottom, y);
  }
  g.edge = unsigned(p.areaLit * 29);
  g.veil = unsigned(p.areaLit * glideVeil * glideVeilFull);
  if (p.known && p.inReach && !p.active && p.best.airport != glide::noAirport) {
    const navdata::Airport& a = navdata::airports[p.best.airport];
    v.at(a.latitude, a.longitude, g.bestX, g.bestY);
    g.best = true;
  }
}
// A run of a row at half brightness, two pixels a store. The veil at full strength is this and
// not a blend: on the panel a blend of most of the map would cost several milliseconds a frame.
inline void glideDim(int x0, int x1, int y) {
  if (y < clipT || y >= clipB) return;
  if (x0 < clipL) x0 = clipL;
  if (x1 > clipR) x1 = clipR;
  int n = x1 - x0;
  if (n <= 0) return;
  uint16_t* p = frame + y * W + x0;
  if (uintptr_t(p) & 2) {
    *p = (*p >> 1) & 0x7bef;
    p++;
    n--;
  }
  PixelPair* pair = reinterpret_cast<PixelPair*>(p);
  for (; n >= 2; n -= 2, pair++) *pair = (*pair >> 1) & 0x7bef7bef;
  if (n) {
    p = reinterpret_cast<uint16_t*>(pair);
    *p = (*p >> 1) & 0x7bef;
  }
}
// Each band.
void drawGlideReach() {
  const GlideLayer& g = *glideLayer;
  if (!g.shown) return;
  constexpr int n = glide::radials;
  if (g.veil) {
    // Row by row: where the row crosses the edge, and dark between the crossings that are outside.
    bool half = g.veil >= glideVeilFull;  // Faded in: from here on the cheap way.
    auto dark = [&](int from, int to, int y) {
      if (half)
        glideDim(from, to, y);
      else
        span(from, to, y, mapBack, g.veil);
    };
    for (int y = clipT; y < clipB; y++) {
      float yc = y + .5f, cross[n];
      int count = 0;
      if (yc >= g.top && yc <= g.bottom)
        for (int i = 0; i < n; i++) {
          int j = i + 1 == n ? 0 : i + 1;
          float y0 = g.xy[2 * i + 1], y1 = g.xy[2 * j + 1];
          if ((y0 <= yc) == (y1 <= yc)) continue;
          float x = g.xy[2 * i] + (yc - y0) * (g.xy[2 * j] - g.xy[2 * i]) / (y1 - y0);
          int k = count++;
          for (; k > 0 && cross[k - 1] > x; k--) cross[k] = cross[k - 1];
          cross[k] = x;
        }
      int from = clipL;
      for (int k = 0; k + 1 < count; k += 2) {
        int to = int(floorf(cross[k]));
        if (to > from) dark(from, to < clipR ? to : clipR, y);
        from = int(ceilf(cross[k + 1]));
        if (from < clipL) from = clipL;
      }
      if (from < clipR) dark(from, clipR, y);
    }
  }
  // The dark edges sit 1.25 px off the line and are smoothed past that: a margin of 4 holds them.
  if (g.bottom >= clipT - 4 && g.top <= clipB + 4)
    for (int i = 0; i < n; i++) {
      int j = i + 1 == n ? 0 : i + 1;
      float y0 = g.xy[2 * i + 1], y1 = g.xy[2 * j + 1];
      if ((y0 < clipT - 4 && y1 < clipT - 4) || (y0 > clipB + 4 && y1 > clipB + 4)) continue;
      // A dark line either side keeps the green apart from amber ground and pale snow.
      float x0 = g.xy[2 * i], x1 = g.xy[2 * j], dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
      if (len > .01f) {
        float nx = dy / len * 1.25f, ny = -dx / len * 1.25f;
        line(x0 + nx, y0 + ny, x1 + nx, y1 + ny, mapBack, g.edge * 3 / 8);
        line(x0 - nx, y0 - ny, x1 - nx, y1 - ny, mapBack, g.edge * 3 / 8);
      }
      line(x0, y0, x1, y1, good, g.edge);
    }
  if (g.best) circle(g.bestX, g.bestY, 8.5f, good, 24, .7f);
}
// An aerodrome's colour among the map's places: green when the glide reaches it.
inline uint16_t glideMarkInk(uint32_t airport) {
  return glide::panel->known && glide::panel->reaches(uint16_t(airport)) ? good : ink;
}

// ---- The profile ----------------------------------------------------------------------------
// The profile's length while gliding: a round figure a little past the field, and it only
// steps down when the field is well inside the next one, so the picture does not keep rescaling.
float glideProfileRange = 0;
inline bool glideProfiled() {
  return glide::panel->active && glide::panel->judged && glide::panel->now.nm > .05f;
}
void glideProfileAsk(terrain::MapAsk& a) {
  if (!glideProfiled()) {
    glideProfileRange = 0;
    return;
  }
  static const float steps[] = {1, 1.5f, 2, 2.5f, 3, 4, 5, 6, 8, 10, 12, 15, 20, 25, 30, 40, 50, 60};
  float nm = glide::panel->now.nm, fit = 60;
  for (float each : steps)
    if (each >= nm * 1.1f) {
      fit = each;
      break;
    }
  if (glideProfileRange <= 0 || fit > glideProfileRange || nm * 1.35f < glideProfileRange) glideProfileRange = fit;
  a.bearing = glide::panel->now.bearing;
  a.rangeNm = glideProfileRange;
  a.profile = mapFrame.own;
}
// The glide path as the profile draws it, feet at so many miles along the line to the field:
// the height the turn and the speed cost comes off in the first half mile, then the glide in
// this wind, and level from the field on. In the altimeter's feet, as the rest of the profile
// is: the height lost is the model's, the altitude it is lost from is the one on the tape.
float glidePathFt(float nm) {
  const glide::Panel& p = *glide::panel;
  const glide::Ask& a = glide::ask;
  float to = p.now.nm, bearing = p.now.bearing, loss = a.lossPerNm(bearing);
  float first = a.altitudeFt - a.startFt(bearing), d = fminf(nm, to);
  float floor = p.to.elevationFt != unknownElevation ? p.to.elevationFt - 500.f : -500;
  if (!isfinite(loss)) return nm > 0 ? floor : shown.altFt;
  return fmaxf(floor, shown.altFt - first * fminf(1, d / fmaxf(.05f, fminf(.5f, to))) - d * loss);
}
// The lowest thing the profile's scale has to hold: the field.
inline float glideProfileFloorFt() {
  return glide::panel->to.elevationFt != unknownElevation ? float(glide::panel->to.elevationFt) : shown.altFt;
}
// The field and the height to spare, in words: in the profile's header and the map's chip.
const char* glideWords(bool& reaches) {
  const glide::Panel& p = *glide::panel;
  reaches = p.now.spare.ft >= 0;
  bool limited = p.now.spare.ground && p.now.spare.atNm < glideProfileRange;
  return !limited  ? fmt("%s " DOT " %s", p.to.ident, spareWords(p.spareFt))
         : reaches ? fmt("%s " DOT " %s over the ground in %s NM", p.to.ident, spareWords(p.spareFt), oneFigure(p.now.spare.atNm))
                   : fmt("%s " DOT " %s at the ground in %s NM", p.to.ident, spareWords(p.spareFt), oneFigure(p.now.spare.atNm));
}
// The glide's own picture on the profile. False when there is no glide to draw, and the
// profile draws what it always does.
bool drawGlideProfile(const ProfileBox& P, const terrain::MapProfile* ground, float range, float lo, float hi) {
  if (!glideProfiled()) return false;
  const glide::Panel& p = *glide::panel;
  auto X = [&](float d) { return P.x0 + d / range * (P.x1 - P.x0); };
  auto Y = [&](float ft) { return P.y1 - (ft - lo) / (hi - lo) * (P.y1 - P.y0); };
  float to = fminf(p.now.nm, range);
  bool reaches = p.now.spare.ft >= 0;
  uint16_t c = reaches ? good : amber;
  // The path, magenta: it is the way to the field.
  float px = X(0), py = Y(glidePathFt(0));
  for (int i = 1; i <= 48; i++) {
    float d = to * i / 48, x = X(d), y = Y(glidePathFt(d));
    stroke(px, py, x, y, 3.4f, navInk, 5);
    stroke(px, py, x, y, 1.1f, navInk, 30);
    px = x;
    py = y;
  }
  // At the field: the height the glide arrives with, against the height it has to arrive
  // with. The gap is what is to spare.
  if (p.to.elevationFt != unknownElevation && p.now.nm <= range) {
    float need = Y(p.to.elevationFt + glide::arriveFor(p.now.nm, glide::ask.arriveFt)), x = X(p.now.nm);
    fill(int(x) - 7, int(lroundf(need)), 15, 1, ink, 20);
    if (fabsf(py - need) > 3) stroke(x, need, x, py, .8f, c, 30);
    circle(x, py, 3, navInk);
  }
  // Where the ground comes closest, when it is the ground that sets the figure.
  bool limited = p.now.spare.ground && p.now.spare.atNm < range;
  if (limited && ground) {
    float f = p.now.spare.atNm / range * (terrain::profilePoints - 1);
    int i = int(f) < terrain::profilePoints - 1 ? int(f) : terrain::profilePoints - 2;
    float ft = ground->groundFt[i] + (ground->groundFt[i + 1] - ground->groundFt[i]) * (f - i);
    circle(X(p.now.spare.atNm), fminf(Y(ft), float(P.y1)), 5, c, 30, .8f);
  }
  // In words, in the header.
  const char* words = glideWords(reaches);
  int bw = textWidth(b13, words) + 22, bx = P.x0 + 4, by = P.y + 4;
  box(bx, by, bw, 28, rgb(0x0B111A), 31);
  box(bx, by, bw, 28, c, 16, 1);
  textMid(b13, bx + 11, by + 14, words, reaches ? ink : amber);
  return true;
}
