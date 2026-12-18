#pragma once
// Airspace on the map and on its profile, and the word before going into one. MapScreen.h calls
// in here at a handful of places, each marked "Airspace"; everything else about it is in this file
// and in Airspace.h, which answers the questions.
//
// On the map: the outline of each airspace, with a soft band along its inside so which side is in
// is seen without reading. One colour for all of it, kept apart from the colours that mean
// something else. What is in play for this flight (its floor within 1,500 ft above the aircraft or
// its target, its ceiling no more than 500 ft below) is drawn firmly and labelled with its ceiling
// over its floor in hundreds of feet, as a chart does; the rest is faint. Class B is a heavier
// line, Class D dashed, restricted, prohibited and danger areas ticked on the inside, and the
// areas that only ask for care (warning, alert, advisory, MOA) thin dashes, close in only.
//
// On the profile: every airspace the way ahead passes over or under, as a slab between its floor
// and ceiling, so under, through or over is seen at a glance.
//
// What is told: one airspace at a time, in a strip of cells (what it is, when the path goes into
// it, its ceiling over its floor, whom to call), when the path as it is being flown will go into
// airspace that takes a clearance, or a restricted, prohibited or danger area, within five minutes;
// again, firmer, within the minute; and once it has been gone into (airspace::Watch). On the map
// it is the strip at its foot while the profile is shut and the words in the profile's header, and
// gives way to a terrain caution. It is worked out on every page and told on the flight display
// too, in the lower shelf between the wind and the height, giving way to an alert; there a tap on
// it opens the map with its sheet. The sectors of one airspace are one airspace, and one told and
// taken back is not told again for a minute. No sound: there are minutes in hand, and the chimes
// are the terrain's. In the outside view the same airspace stands as walls of light (AirspaceView.h).
//
// Laid out once a frame in the prepare step, in single precision, into PSRAM; the bands only draw.

constexpr unsigned airNearCapacity = 320, airSegCapacity = 4096, airPointCapacity = 1024, airPassCapacity = 40;
constexpr int airSlab = 32;  // Rows to a slab: a segment knows which slabs it is in, a band which it draws.

enum AirLine : uint8_t { AirSolid, AirHeavy, AirDashed, AirTicked, AirFine };
struct AirNear {
  uint32_t record;
  float emphasis;  // 0 faint to 1 in play, eased.
  bool inPlay;
  // Its label: held where it was put, on the ground, for as long as it fits there.
  bool labelHeld, labelled;
  int32_t labelLatitude, labelLongitude;
  float labelAlpha;
  int16_t labelX, labelY, tagW, limitsW;
  // The best places for one found while its outline was laid out, on the screen.
  float spotX[3], spotY[3], spotLength[3];
};
struct AirSeg {
  float x0, y0, x1, y1, ix0, iy0, ix1, iy1;  // The line, and the inner edge of its band.
  float phase;  // How far round its ring it starts, for dashes and ticks.
  uint16_t colour;
  uint8_t alpha, glow, style;
};
struct AirPoint {
  float x, y, nx, ny, length;  // The unit normal into the airspace of the side leaving it, and that side's length.
};
struct AirTimes {
  uint32_t prepare = 0, layout = 0, draw = 0, frames = 0, segments = 0, around = 0;
};
AirTimes airTimes;

// What is told, cell by cell (airTell).
struct AirTold {
  char tag[32] = "", name[44] = "", whenLabel[28] = "", when[20] = "", top[16] = "", floor[16] = "", lastLabel[12] = "", last[40] = "";
  bool keepOut = false, close = false, in = false, stale = false;
  uint16_t khz = 0;
  uint8_t unit = 0;  // 0 none, 1 tower, 2 approach, 3 another unit.
};
struct AirState {
  const airspace::Store* store = nullptr;
  AirNear *around = nullptr, *spare = nullptr;
  unsigned aroundCount = 0;
  AirSeg* segs = nullptr;
  uint8_t* slabs = nullptr;
  AirPoint* points = nullptr;
  unsigned segCount = 0;
  uint32_t gatheredAt = 0;
  double gatheredLatitude = 1e9, gatheredLongitude = 0;
  int gatheredRange = -1;
  float dt = 0;
  // The way ahead.
  airspace::Path path;
  airspace::Passage passages[airPassCapacity];
  unsigned passageCount = 0;
  bool ahead = false;  // There is a way ahead to speak of.
  float horizonNm = 0;
  airspace::Watch watch;
  long asked = -2;
  uint32_t steppedAt = 0;
  char saying[120] = "";  // What is told, as one sentence: the profile's header, and a phone that has only words.
  AirTold told;           // And cell by cell, for the strip.
  float edgeNm = NAN, edgeBearing = NAN;  // In one to keep out of: the nearest way out.
  // Away from the map: the track and climb the path follows, smoothed as the map smooths them,
  // the airspace along it, and the last answer, worked out a few times a second. Its own, so the
  // map's profile is never drawn from them.
  float track = NAN, vsFpm = 0;
  uint32_t awayAt = 0, searchedAt = 0;
  airspace::Passage awayPassages[airPassCapacity];
  unsigned awayCount = 0;
  airspace::Entry found;
  airspace::Path toldPath;  // The path it was found along, off the map.
  float foundS = 0;       // Seconds to it.
  airspace::Occupied in;  // Where the aircraft is, as of the last look.
  float turnRate = 0;     // Degrees a second, smoothed: a turn's path is not the straight one.
  // The sheet.
  bool selected = false;
  uint32_t selection = 0;
  int32_t tapLatitude = 0, tapLongitude = 0;
  uint8_t tapIndex = 0, tapCount = 0;
};
AirState* airMap = psram::make<AirState>();

bool airMemory() {
  if (airMap->around) return true;
  airMap->around = static_cast<AirNear*>(terrain::mapMalloc(sizeof(AirNear) * airNearCapacity));
  airMap->spare = static_cast<AirNear*>(terrain::mapMalloc(sizeof(AirNear) * airNearCapacity));
  airMap->segs = static_cast<AirSeg*>(terrain::mapMalloc(sizeof(AirSeg) * airSegCapacity));
  airMap->slabs = static_cast<uint8_t*>(terrain::mapMalloc(airSegCapacity));
  airMap->points = static_cast<AirPoint*>(terrain::mapMalloc(sizeof(AirPoint) * airPointCapacity));
  if (airMap->around && airMap->spare && airMap->segs && airMap->slabs && airMap->points) return true;
  free(airMap->around);
  free(airMap->spare);
  free(airMap->segs);
  free(airMap->slabs);
  free(airMap->points);
  airMap->around = airMap->spare = nullptr;
  airMap->segs = nullptr;
  airMap->slabs = nullptr;
  airMap->points = nullptr;
  return false;
}
bool airspaceSheetOpen() {
  return airMap->selected && !mapState.selected && airMap->store && airMap->selection < airMap->store->count;
}
void closeAirspaceSheet() {
  airMap->selected = false;
}
// Which kinds show at a range, and never what starts above where this aircraft flies.
inline bool airShows(const airspace::Record& r, int rangeNm) {
  if (!(r.flags & airspace::FloorAgl) && r.floorFt >= 18000) return false;
  return airspace::controlled(r.kind) || airspace::keepOut(r.kind) || rangeNm <= 10;
}
// In play: where this flight is, or is going, or just above it. Held by 200 ft once it is.
inline bool airInPlay(const airspace::Record& r, bool was) {
  if (!shown.alt) return true;
  float a = shown.altFt, t = director.verticalSet() ? float(director.selectedAltitude) : a, slack = was ? 200 : 0;
  // A limit above ground is taken over ground anywhere up to 5,000 ft: in play sooner, not later.
  float floorFt = airspace::floorAt(r, 0), ceilingFt = airspace::ceilingAt(r, r.flags & airspace::CeilingAgl ? 5000 : 0);
  return floorFt <= fmaxf(a, t) + 1500 + slack && ceilingFt >= fminf(a, t) - 500 - slack;
}
// A limit in feet for a sentence, and in hundreds for the map.
inline const char* airFeet(const airspace::Record& r, bool ceiling) {
  using namespace airspace;
  if (ceiling && (r.flags & NoCeiling)) return "unlimited";
  long ft = ceiling ? r.ceilingFt : r.floorFt;
  bool agl = r.flags & (ceiling ? CeilingAgl : FloorAgl), level = r.flags & (ceiling ? CeilingLevel : FloorLevel);
  if (agl && ft <= 0) return "surface";
  if (level) return fmt("FL%03ld", ft / 100);
  return agl ? fmt("%s ft AGL", thousands(ft)) : fmt("%s ft", thousands(ft));
}
inline const char* airHundreds(const airspace::Record& r, bool ceiling) {
  using namespace airspace;
  if (ceiling && (r.flags & NoCeiling)) return "UNL";
  long ft = ceiling ? r.ceilingFt : r.floorFt;
  bool agl = r.flags & (ceiling ? CeilingAgl : FloorAgl), level = r.flags & (ceiling ? CeilingLevel : FloorLevel);
  if (agl && ft <= 0) return "SFC";
  if (level) return fmt("FL%03ld", ft / 100);
  return agl ? fmt("%ld AGL", (ft + 50) / 100) : fmt("%ld", (ft + 50) / 100);
}
// And in feet without the unit, for the profile, whose scale is in feet.
inline const char* airLimit(const airspace::Record& r, bool ceiling) {
  using namespace airspace;
  if (ceiling && (r.flags & NoCeiling)) return "UNL";
  long ft = ceiling ? r.ceilingFt : r.floorFt;
  bool agl = r.flags & (ceiling ? CeilingAgl : FloorAgl), level = r.flags & (ceiling ? CeilingLevel : FloorLevel);
  if (agl && ft <= 0) return "SFC";
  if (level) return fmt("FL%03ld", ft / 100);
  return agl ? fmt("%s AGL", thousands(ft)) : thousands(ft);
}
inline const char* airTag(const airspace::Store& s, const airspace::Record& r) {
  static const char* const letters[] = {"B", "C", "D"};
  return airspace::controlled(r.kind) ? letters[r.kind] : airspace::words(s, r, airspace::Ident);
}
// The ground under the way ahead, for limits given above it: from the profile when it is fresh,
// else the ground under the aircraft all the way (off the map, where the profile is not built).
inline float airGround(float nm) {
  const terrain::MapProfile* p = terrain::profile;
  if (!p || frameNow - p->at >= 3000 || p->rangeNm <= 0) {
    float under = terrainGroundFt(frameNow);
    return isfinite(under) ? under : 0;
  }
  float f = fmaxf(0, fminf(1, nm / p->rangeNm)) * (terrain::profilePoints - 1);
  int i = int(f);
  if (i >= terrain::profilePoints - 1) i = terrain::profilePoints - 2;
  return p->groundFt[i] + (p->groundFt[i + 1] - p->groundFt[i]) * (f - i);
}

// ---- Around the view ------------------------------------------------------------------------
// The airspace around the view, gathered now and then. One that was there before keeps how
// strongly it was drawn and where its label was.
void airGather(uint32_t now) {
  const MapFrame& v = mapFrame;
  const airspace::Store& s = *airMap->store;
  float reach = 640 / v.ppn;
  if (airMap->gatheredRange == mapState.range && now - airMap->gatheredAt < 3000 &&
      roughNm(airMap->gatheredLatitude, airMap->gatheredLongitude, v.latitude, v.longitude) < reach * .12f)
    return;
  airMap->gatheredAt = now;
  airMap->gatheredLatitude = v.latitude;
  airMap->gatheredLongitude = v.longitude;
  airMap->gatheredRange = mapState.range;
  int rangeNm = mapRanges[mapState.range];
  float band = reach * 1.15f / 60, wide = band / v.cosLatitude;
  int32_t south = int32_t(lround((v.latitude - band) * 1e6)), north = int32_t(lround((v.latitude + band) * 1e6));
  int32_t west = int32_t(lround((v.longitude - wide) * 1e6)), east = int32_t(lround((v.longitude + wide) * 1e6));
  unsigned count = 0;
  // What matters first, should there be more than there is room for.
  for (int pass = 0; pass < 2; pass++)
    airspace::within(s, south, west, north, east, [&](uint32_t i, const airspace::Record& r) {
      bool matters = airspace::controlled(r.kind) || airspace::keepOut(r.kind);
      if (matters != (pass == 0) || !airShows(r, rangeNm) || count >= airNearCapacity) return;
      AirNear& n = airMap->spare[count++];
      n = AirNear{};
      n.record = i;
      for (unsigned k = 0; k < airMap->aroundCount; k++)
        if (airMap->around[k].record == i) {
          n = airMap->around[k];
          return;
        }
      n.inPlay = airInPlay(r, false);
      n.emphasis = n.inPlay ? 1 : 0;
    });
  AirNear* t = airMap->around;
  airMap->around = airMap->spare;
  airMap->spare = t;
  airMap->aroundCount = count;
}

// ---- What is told ---------------------------------------------------------------------------
// A keep-out area's published times, as the strip's cell has room for them. Whole when they fit. Otherwise
// what the published words give before a ';', and failing that as many whole words as fit, never ending
// on a figure; and whatever was left out, three dots at the end, so a part is not read as the whole
// ("Continuous, 0600 Mon-1900 Fri" is never "Continuous"). The sheet has them all.
constexpr int airTimesW = 168;
inline void airPublished(const char* published, char* out, size_t size) {
  char full[160], tried[164];
  snprintf(full, sizeof(full), "%s", published);
  auto fits = [&](const char* dots) {
    snprintf(tried, sizeof(tried), "%s%s", full, dots);
    return strlen(tried) < size && textWidth(b13s, tried) <= airTimesW;
  };
  auto endAt = [&](char* cut) {
    while (cut > full && (cut[-1] == ' ' || cut[-1] == ',' || cut[-1] == ';')) cut--;
    *cut = 0;
  };
  if (!fits("")) {
    // Clause by clause from the end.
    for (char* cut; !fits("...") && (cut = strrchr(full, ';')) != nullptr;) endAt(cut);
    // Then word by word, and a figure left at the end goes with the words it belonged to.
    while (!fits("...") && strlen(full) > 3) {
      char* cut = strrchr(full, ' ');
      if (!cut || cut == full) {
        full[strlen(full) - 1] = 0;
        continue;
      }
      endAt(cut);
      for (char* word; (word = strrchr(full, ' ')) != nullptr && word[1] && strspn(word + 1, "0123456789") == strlen(word + 1);) endAt(word);
    }
    fits("...");
  }
  snprintf(out, size, "%s", tried);
}

// The airspace told of, as the map marks it: the one the path goes into, and with it every lettered part of
// an area to keep out of. The other shelves of a terminal area are not marked: whether each is in reach
// of the aircraft's height is what its own line says, and a mark over all of them would hide it.
inline bool airSubject(uint32_t record) {
  if (airMap->watch.fade <= 0 || !airMap->store) return false;
  uint32_t told = airMap->watch.entry.record;
  return record == told || (airspace::keepOut(airMap->store->records[told].kind) && airspace::related(*airMap->store, told, record));
}
// Whether what is told has the profile's header or the strip at the map's foot: a terrain caution
// has them first, and the word that the last ridge was cleared.
bool airspaceSays() {
  const MapState& m = mapState;
  if (airMap->watch.fade <= 0 || !airMap->store) return false;
  bool caution = m.worstKnown && m.fade > 0 && (m.state == Below || m.state == Tight);
  return !caution && !clearanceReported();
}
// Its tower, from the airport database, when the airspace file gives no frequency of its own.
inline uint16_t airTowerKhz(const airspace::Record& r) {
  if (!r.airport[0]) return 0;
  char ident[5] = {r.airport[0], r.airport[1], r.airport[2], r.airport[3], 0};
  int lo = 0, hi = int(navdata::airportCount) - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    const navdata::Airport& a = navdata::airports[navdata::airportsByIdent[mid]];
    int order = strcmp(a.ident, ident);
    if (!order) return a.flags & 32 ? a.commKhz : 0;
    if (order < 0)
      lo = mid + 1;
    else
      hi = mid - 1;
  }
  return 0;
}
// Whom to call before going in: the frequency the airspace file gives its sector, and whose it is
// (1 a tower, 2 approach, arrival, departure or terminal, 3 another unit). Without one, the tower
// of the aerodrome it stands around, for the airspace that reaches the ground there: a shelf over
// it is approach's, which the file does not give, so nothing is said for one.
inline uint16_t airFrequency(const airspace::Store& s, const airspace::Record& r, uint8_t& unit) {
  const char* detail = airspace::words(s, r, airspace::Detail);
  unit = 0;
  if (r.khz) {
    unit = !strncmp(detail, "Tower", 5) ? 1
           : strstr(detail, "Approach") || strstr(detail, "Arrival") || strstr(detail, "Departure") || strstr(detail, "Terminal") ? 2
                                                                                                                                 : 3;
    return r.khz;
  }
  if (!airspace::controlled(r.kind) || !airspace::fromSurface(r)) return 0;
  uint16_t khz = airTowerKhz(r);
  if (khz) unit = 1;
  return khz;
}
inline const char* airUnit(uint8_t unit) {
  static const char* const names[] = {"", "TOWER", "APPROACH", "FREQUENCY"};
  return names[unit < 4 ? unit : 0];
}
// Minutes and seconds to go, in steps of five seconds: a figure to read, not one to watch.
inline const char* airClock(float seconds) {
  long s = lroundf(fmaxf(0, seconds) / 5) * 5;
  return fmt("%ld:%02ld", s / 60, s % 60);
}
bool airspaceExpired();
// What is told, cell by cell and as one sentence.
void airTell() {
  using namespace airspace;
  const Store& s = *airMap->store;
  const Watch& w = airMap->watch;
  const Entry& e = w.entry;
  const Record& r = s.records[e.record];
  AirTold& t = airMap->told;
  t = AirTold{};
  t.keepOut = keepOut(r.kind);
  t.in = w.stage == In;
  t.close = w.stage == Close;
  t.stale = airspaceExpired();
  snprintf(t.tag, sizeof(t.tag), "%s%s", t.in ? "INSIDE " DOT " " : "", kindName(r.kind));
  copyIdent(t.name, controlled(r.kind) ? words(s, r, Name) : words(s, r, Ident), sizeof(t.name));
  while (strlen(t.name) > 3 && textWidth(b15s, t.name) > 196) t.name[strlen(t.name) - 1] = 0;
  char name[64];
  spoken(s, r, name, sizeof(name));
  t.khz = airFrequency(s, r, t.unit);
  if (t.keepOut) {
    // When it is in use, as published: whether it is active now is a NOTAM's to say.
    const char* times = words(s, r, Times);
    if (times[0]) {
      snprintf(t.lastLabel, sizeof(t.lastLabel), "IN USE");
      airPublished(times, t.last, sizeof(t.last));
    }
  } else if (t.khz) {
    snprintf(t.lastLabel, sizeof(t.lastLabel), "%s", airUnit(t.unit));
    snprintf(t.last, sizeof(t.last), "%s", megahertz(t.khz));
  }
  snprintf(t.top, sizeof(t.top), "%s", airLimit(r, true));
  snprintf(t.floor, sizeof(t.floor), "%s", airLimit(r, false));
  const char* frequency = t.khz ? fmt(" " DOT " %s", megahertz(t.khz)) : "";
  if (t.in) {
    bool way = t.keepOut && isfinite(airMap->edgeNm);
    if (way) {
      snprintf(t.whenLabel, sizeof(t.whenLabel), "NEAREST EDGE");
      snprintf(t.when, sizeof(t.when), "%.1f NM %s" DEG "%s", airMap->edgeNm, heading3(north.shown(airMap->edgeBearing)), north.suffix());
    }
    snprintf(airMap->saying, sizeof(airMap->saying), "Inside %s%s%s", name, way ? fmt(" " DOT " nearest edge %s", t.when) : "",
             t.keepOut ? "" : frequency);
    return;
  }
  snprintf(t.whenLabel, sizeof(t.whenLabel), "%s " DOT " %.1f NM",
           e.how == ClimbingInto ? "CLIMBING" : e.how == DescendingInto ? "DESCENDING" : "AHEAD", e.nm);
  snprintf(t.when, sizeof(t.when), "%s", airClock(w.seconds));
  const char* lead = e.how == ClimbingInto ? "Climbing into " : e.how == DescendingInto ? "Descending into " : "";
  // The limit that is nearer the path where it goes in: the one to stay the right side of.
  const char* limit = "";
  if (e.how == DescendingInto || (e.how == Across && e.ceilingFt - e.atFt < e.atFt - e.floorFt)) {
    if (!(r.flags & NoCeiling)) limit = fmt(" " DOT " %s %s", fromSurface(r) ? "up to" : "top", airFeet(r, true));
  } else if (fromSurface(r)) {
    if (!(r.flags & NoCeiling)) limit = fmt(" " DOT " up to %s", airFeet(r, true));
  } else
    limit = fmt(" " DOT " floor %s", airFeet(r, false));
  snprintf(airMap->saying, sizeof(airMap->saying), "%s%s in %.1f NM%s%s", lead, name, e.nm, limit, frequency);
}

// ---- The strip ------------------------------------------------------------------------------
// What is told, as a row of cells on the grid: what it is over its name; where and when the path
// goes into it; its ceiling over its floor, as a chart prints them; whom to call, or when it is in
// use. The colour of airspace for what takes a call, amber for what is to be kept out of. Within
// the minute, and inside one to keep out of, its edge is firmer and a bar stands at its left.
constexpr int airStripH = 50, airStripPad = 14;
struct AirStrip {
  int w = 0, cell[4] = {};
};
AirStrip airStripSize() {
  const AirTold& t = airMap->told;
  AirStrip z;
  int tag = textWidth(b12, t.tag, 1.3f) + (t.stale ? textWidth(b12, "  DATA EXPIRED", 1.3f) : 0);
  z.cell[0] = (tag > textWidth(b15s, t.name) ? tag : textWidth(b15s, t.name)) + 2 * airStripPad + 4;
  int label = textWidth(b12, t.whenLabel, 1.3f), value = textWidth(k19, t.when);
  z.cell[1] = t.when[0] ? (label > value ? label : value) + 2 * airStripPad : 0;
  int top = textWidth(k14, t.top), floor = textWidth(k14, t.floor);
  z.cell[2] = (top > floor ? top : floor) + 2 * airStripPad;
  label = textWidth(b12, t.lastLabel, 1.3f);
  value = textWidth(t.keepOut ? b13s : k17, t.last);
  z.cell[3] = t.last[0] ? (label > value ? label : value) + 2 * airStripPad : 0;
  for (int c : z.cell) z.w += c;
  return z;
}
void drawAirStrip(int x, int y, const AirStrip& z, float alpha) {
  if (alpha <= 0 || !rowsVisible(y, y + airStripH)) return;
  const AirTold& t = airMap->told;
  uint16_t c = t.keepOut ? amber : airInk;
  bool firm = t.close || (t.in && t.keepOut);
  unsigned a = unsigned(lroundf(32 * alpha));
  box(x, y, z.w, airStripH, rgb(0x0B111A), unsigned(lroundf(30 * alpha)));
  box(x, y, z.w, airStripH, c, unsigned(lroundf((firm ? 28 : 14) * alpha)), 1);
  if (firm) fill(x, y, 3, airStripH, c, a);
  int cx = x, top = y + 19, foot = y + 40;
  // What it is, and its name.
  int end = text(b12, cx + airStripPad + 2, top, t.tag, c, Left, 1.3f, a);
  if (t.stale) text(b12, end, top, "  DATA EXPIRED", amber, Left, 1.3f, a);
  text(b15s, cx + airStripPad + 2, foot, t.name, ink, Left, 0, a);
  cx += z.cell[0];
  auto divider = [&](int at) { fill(at, y + 8, 1, airStripH - 16, white, unsigned(lroundf(hair * alpha))); };
  // Where and when.
  if (z.cell[1]) {
    divider(cx);
    text(b12, cx + airStripPad, top, t.whenLabel, dim, Left, 1.3f, a);
    text(k19, cx + airStripPad, foot + 1, t.when, t.keepOut ? amber : ink, Left, 0, a);
    cx += z.cell[1];
  }
  // Its ceiling over its floor.
  divider(cx);
  int mid = cx + z.cell[2] / 2;
  text(k14, mid, y + 21, t.top, ink, Centre, 0, a);
  fill(cx + airStripPad - 2, y + 25, z.cell[2] - 2 * airStripPad + 4, 1, c, unsigned(lroundf(18 * alpha)));
  text(k14, mid, y + 41, t.floor, ink, Centre, 0, a);
  cx += z.cell[2];
  // Whom to call, or when it is in use.
  if (z.cell[3]) {
    divider(cx);
    text(b12, cx + airStripPad, top, t.lastLabel, dim, Left, 1.3f, a);
    text(t.keepOut ? b13s : k17, cx + airStripPad, foot, t.last, ink, Left, 0, a);
  }
}

// Five minutes at this speed, out to 40 NM; nothing under 40 kt. In a turn, a minute and a half:
// the path ahead is drawn straight, and what a turn sweeps it across is not where the aircraft goes.
inline float airHorizon(float kt) {
  if (kt < 40) return 0;
  return fminf(40, kt / (fabsf(airMap->turnRate) > 2 ? 40 : 12));
}
// A position to tell from: a fix, or one reckoned that has not yet drifted a mile.
inline bool airPlaced() {
  return shown.place && shown.placeSource != PositionSource::None && !(shown.placeUncertaintyNm > 1);
}
// The airspace the path passes over, into `out`: what takes a clearance or is to be kept out of
// first, so that it is never what there is no room for; and with a range, what else the map shows
// at it, for the profile's slabs.
unsigned airPassages(const airspace::Path& path, airspace::Passage* out, int rangeNm = 0) {
  const airspace::Store& s = *airMap->store;
  unsigned count = 0;
  int32_t south, west, north, east;
  path.box(south, west, north, east);
  for (int pass = 0; pass < (rangeNm > 0 ? 2 : 1); pass++)
    airspace::within(s, south, west, north, east, [&](uint32_t i, const airspace::Record& r) {
      if (count >= airPassCapacity || airspace::matters(r.kind) != (pass == 0) || (pass && !airShows(r, rangeNm)) ||
          (!(r.flags & airspace::FloorAgl) && r.floorFt >= 18000))
        return;
      if (airspace::passage(s, i, path, out[count])) count++;
    });
  return count;
}
// The watch stepped with this moment's answer. Once a frame, from the map or from away from it,
// never both: one clock for its waits whichever page is up. `looked`: the answer is new this
// frame, so where the aircraft is is looked at again too.
bool airspaceSeen();  // Below: what is told is on the screen.
void airStep(uint32_t now, float dt, const airspace::Entry& found, float kt, bool looked, bool atOnce) {
  using namespace airspace;
  const Store& s = *airMap->store;
  Watch& w = airMap->watch;
  bool placed = airPlaced() && shown.alt;
  int32_t latitude = int32_t(lround(shown.placeLatitude * 1e6)), longitude = int32_t(lround(shown.placeLongitude * 1e6));
  // Without a position the aircraft is where it last was: an airspace is not left, nor gone into
  // again, by losing the fix.
  // The watch's first look is a look: handed what was there before one, it would take the airspace the
  // flight starts in for one just gone into.
  if ((looked || !w.inKnown) && placed) {
    float under = terrainGroundFt(frameNow);
    airMap->in = occupied(s, latitude, longitude, shown.altFt, isfinite(under) ? under : 0, w.in);
  }
  airMap->foundS = found.found && kt > 1 ? found.nm / kt * 3600 : 0;
  // A climb or descent the director is not flying wanders: it has to hold longer before it is believed.
  uint32_t dwell = found.found && found.how != Across && !director.verticalSet() ? 4000 : 1500;
  w.step(s, now, dt, found, airMap->foundS, placed ? &airMap->in : nullptr, atOnce, dwell, airspaceSeen());
  // In one to keep out of: the nearest way out of it.
  if (w.on && w.stage == In && keepOut(s.records[w.entry.record].kind)) {
    if ((looked || !isfinite(airMap->edgeNm)) && placed)
      airMap->edgeNm = edgeNm(s, s.records[w.entry.record], latitude, longitude, airMap->edgeBearing);
  } else
    airMap->edgeNm = NAN;
}
// The turn, smoothed over a second: once a frame, on every page.
inline void airTurn(float dt) {
  float rate = shown.turn ? shown.turnRate : 0;
  airMap->turnRate += (rate - airMap->turnRate) * fminf(1, dt);
}
// The way ahead over the airspace, and what is to be told of it.
void airAhead(uint32_t now, float dt) {
  const MapFrame& v = mapFrame;
  const terrain::MapAsk& a = terrain::mapAsk;
  airMap->passageCount = 0;
  airMap->ahead = a.profile && v.own;
  long asked = askedOf();
  bool atOnce = asked != airMap->asked;
  airMap->asked = asked;
  airTurn(dt);
  airspace::Entry found;
  if (airMap->ahead) {
    // Five minutes at this speed, and the profile's length whatever the speed.
    airMap->horizonNm = airHorizon(v.ownKt);
    // On a final the path looked along ends past the runway, as it does away from the map (airspaceAway).
    if (shown.place && shown.alt && isfinite(a.bearing) && !glideProfiled()) {
      float landNm = terrain::finalNm(shown.placeLatitude, shown.placeLongitude, shown.altFt * .3048f, a.bearing);
      if (isfinite(landNm)) airMap->horizonNm = fminf(airMap->horizonNm, landNm + .3f);
    }
    airMap->path = airspace::Path(v.ownLatitude, v.ownLongitude, a.bearing, fmaxf(mapRangeNm(), airMap->horizonNm * 1.1f));
    airMap->passageCount = airPassages(airMap->path, airMap->passages, mapRanges[mapState.range]);
    if (shown.alt && airMap->horizonNm > 0 && airPlaced())
      found = airspace::firstEntry(*airMap->store, airMap->passages, airMap->passageCount, airMap->horizonNm, pathFt, airGround,
                                   airMap->watch);
  }
  airMap->found = found;
  airStep(now, dt, found, v.ownKt, true, atOnce);
  if (airMap->watch.fade > 0) airTell();
}
// The lowest floor not far above a height, among the airspace ahead on the profile, for its
// scale: a shelf just overhead is worth the room. Below zero when there is none.
float airspaceFloorAbove(float ft) {
  if (!airMap->store) return -1;
  float best = -1, range = mapRangeNm();
  for (unsigned i = 0; i < airMap->passageCount; i++) {
    const airspace::Passage& p = airMap->passages[i];
    const airspace::Record& r = airMap->store->records[p.record];
    if (p.from[0] > range || !airspace::matters(r.kind)) continue;
    float floorFt = airspace::floorAt(r, airGround(p.from[0]));
    if (floorFt > ft && floorFt <= ft + 2500 && (best < 0 || floorFt < best)) best = floorFt;
  }
  return best;
}

// ---- Once a frame ---------------------------------------------------------------------------
// Before the profile is graded and the chip sized: what is near, what is ahead, what to say.
// A card just read, or another one: nothing of the last store's stands.
void airNewStore(const airspace::Store* s) {
  airMap->store = s;
  airMap->aroundCount = airMap->segCount = airMap->passageCount = 0;
  airMap->gatheredRange = -1;
  airMap->selected = false;
  airMap->watch.clear();
  airMap->in = airspace::Occupied{};
  airMap->found = airspace::Entry{};
  airMap->edgeNm = NAN;
  airMap->asked = askedOf();  // Not a change the pilot made: what is found waits its 1.5 s.
}
// Not worked out for a while (the panel was on another task, or the simulator moved the aircraft):
// nothing told before still stands, and where the aircraft is is looked at afresh.
inline void airStale(uint32_t now) {
  if (now - airMap->steppedAt > 2000) {
    airMap->watch.clear();
    airMap->in = airspace::Occupied{};
  }
  airMap->steppedAt = now;
}
// The aircraft put somewhere else in one step (the simulator's): nothing was flown into or out of,
// and what was told of there is not what is ahead here.
void airspaceMoved() {
  if (!airMap) return;
  airMap->watch.clear();
  airMap->in = airspace::Occupied{};
  airMap->found = airspace::Entry{};
  airMap->edgeNm = NAN;
}
void airspacePrepare(uint32_t now, float dt) {
  uint32_t t0 = micros();
  const airspace::Store* s = airspace::store();
  if (s != airMap->store) airNewStore(s);
  airMap->dt = dt;
  airStale(now);
  if (mapState.selected) airMap->selected = false;
  if (!s || !airMemory()) {
    airMap->aroundCount = airMap->segCount = airMap->passageCount = 0;
    return;
  }
  airGather(now);
  for (unsigned i = 0; i < airMap->aroundCount; i++) {
    AirNear& n = airMap->around[i];
    n.inPlay = airInPlay(s->records[n.record], n.inPlay);
    n.emphasis = fmaxf(0, fminf(1, n.emphasis + (n.inPlay ? dt : -dt) / .6f));
  }
  airAhead(now, dt);
  airTimes.prepare += micros() - t0;
}
// The strip at the map's foot, while the profile is shut and nothing of the terrain's has it.
bool airspaceChip(ProfileChip& c) {
  if (!airspaceSays()) return false;
  c.airspace = true;
  c.alpha = airMap->watch.fade * (1 - mapState.profileEased);
  c.w = airStripSize().w + 30;  // And the way up to the profile.
  c.y = mapBottom - airStripH - 10;
  return true;
}

// ---- Layout ---------------------------------------------------------------------------------
struct AirLook {
  uint16_t colour;
  uint8_t alpha, glow, style;
  float width;  // Of the band inside the line.
};
inline AirLook airLook(const airspace::Record& r, const AirNear& n) {
  using namespace airspace;
  float e = n.emphasis;
  AirLook k{airInk, 0, 0, AirSolid, 5};
  if (controlled(r.kind) || keepOut(r.kind)) {
    k.alpha = uint8_t(8 + 17 * e);
    k.glow = uint8_t(lroundf(4 * e));
    k.style = r.kind == ClassB ? AirHeavy : r.kind == ClassD ? AirDashed : keepOut(r.kind) ? AirTicked : AirSolid;
    if (r.kind == ClassB) k.width = 7;
  } else {
    k.alpha = uint8_t(7 + 8 * e);
    k.style = AirFine;
  }
  // What is being spoken of, and what the sheet is about, stand out from the rest.
  if (airSubject(n.record) && airspaceSays()) {
    float f = airMap->watch.fade;
    if (keepOut(r.kind)) k.colour = mix(airInk, amber, unsigned(32 * f));
    k.alpha = uint8_t(k.alpha + (32 - k.alpha) * f);
    k.glow = uint8_t(k.glow + (7 - k.glow) * f);
  }
  if (airspaceSheetOpen() && airMap->selection == n.record) {
    k.colour = ice;
    k.alpha = 32;
    k.glow = 6;
    if (k.style == AirFine) k.style = AirDashed;
  }
  return k;
}
struct AirProjection {
  int32_t latitude, longitude;
  float kx, ky, c, s, ox, oy;
  explicit AirProjection(const MapFrame& v)
      : latitude(int32_t(lround(v.latitude * 1e6))), longitude(int32_t(lround(v.longitude * 1e6))),
        kx(6e-5f * v.cosLatitude * v.ppn), ky(6e-5f * v.ppn), c(v.c), s(v.s), ox(v.ox), oy(v.oy) {}
  void at(int32_t lat, int32_t lon, float& x, float& y) const {
    float dx = float(lon - longitude) * kx, dy = -float(lat - latitude) * ky;
    x = ox + dx * c + dy * s;
    y = oy - dx * s + dy * c;
  }
};
// One ring's outline into segments: thinned to what the screen can show, cut to the screen, each
// with the inner edge of its band, mitred at the corners so the band is one ribbon.
void airRing(const AirProjection& q, const int32_t* p, uint32_t n, const AirLook& look, AirNear& item, int bottom) {
  AirPoint* pt = airMap->points;
  float least = 2.5f * ((n + airPointCapacity - 1) / airPointCapacity), least2 = least * least;
  unsigned kept = 0;
  float l = 1e9f, r = -1e9f, t = 1e9f, b = -1e9f;
  auto keep = [&](float x, float y) {
    pt[kept].x = x;
    pt[kept++].y = y;
    l = fminf(l, x);
    r = fmaxf(r, x);
    t = fminf(t, y);
    b = fmaxf(b, y);
  };
  // A point is kept once the one after it is known: one closer than the screen can show to the
  // last kept is dropped, and so is one on an arc, a third of a pixel or less off the straight
  // line past it, while the chord stays short. A corner is far off that line, and stays.
  bool waiting = false;
  float wx = 0, wy = 0;
  for (uint32_t i = 0; i < n && kept < airPointCapacity - 1; i++) {
    float x, y;
    q.at(p[2 * i], p[2 * i + 1], x, y);
    if (!kept) {
      keep(x, y);
      continue;
    }
    float ax = pt[kept - 1].x, ay = pt[kept - 1].y;
    if (!waiting) {
      if ((x - ax) * (x - ax) + (y - ay) * (y - ay) < least2) continue;
      waiting = true;
      wx = x;
      wy = y;
      continue;
    }
    float ux = x - ax, uy = y - ay, vx = wx - ax, vy = wy - ay, cross = ux * vy - uy * vx;
    bool onArc = vx * vx + vy * vy < 36 * least2 / 6.25f && cross * cross < .1225f * (ux * ux + uy * uy) &&
                 vx * (x - wx) + vy * (y - wy) > 0;
    if (!onArc) keep(wx, wy);
    wx = x;
    wy = y;
  }
  if (waiting) keep(wx, wy);
  if (kept > 1) {
    float dx = pt[0].x - pt[kept - 1].x, dy = pt[0].y - pt[kept - 1].y;
    if (dx * dx + dy * dy < least2) kept--;
  }
  if (kept < 3 || r < -12 || l > W + 12 || b < -12 || t > bottom + 12) return;
  for (unsigned i = 0; i < kept; i++) {
    const AirPoint& to = pt[(i + 1) % kept];
    float dx = to.x - pt[i].x, dy = to.y - pt[i].y, length = sqrtf(dx * dx + dy * dy);
    pt[i].length = length;
    pt[i].nx = dy / length;  // The airspace is on the left of the way round, on a chart: on the screen, this side.
    pt[i].ny = -dx / length;
  }
  float w = look.width, phase = 0;
  auto inner = [&](unsigned i, float& x, float& y) {
    const AirPoint& a = pt[(i + kept - 1) % kept];
    const AirPoint& c = pt[i];
    float k = 1 + a.nx * c.nx + a.ny * c.ny;
    k = w / fmaxf(k, .4f);  // A sharp corner's mitre is kept short.
    x = c.x + (a.nx + c.nx) * k;
    y = c.y + (a.ny + c.ny) * k;
  };
  for (unsigned i = 0; i < kept; i++) {
    const AirPoint& a = pt[i];
    const AirPoint& c = pt[(i + 1) % kept];
    float from = phase;
    phase += a.length;
    if (fmaxf(a.x, c.x) < -12 || fminf(a.x, c.x) > W + 12 || fmaxf(a.y, c.y) < -12 || fminf(a.y, c.y) > bottom + 12) continue;
    if (airMap->segCount >= airSegCapacity) return;
    AirSeg& g = airMap->segs[airMap->segCount];
    g.x0 = a.x;
    g.y0 = a.y;
    g.x1 = c.x;
    g.y1 = c.y;
    if (!cutLine(g.x0, g.y0, g.x1, g.y1, -16, -16, W + 16, bottom + 16)) continue;
    bool cut0 = g.x0 != a.x || g.y0 != a.y, cut1 = g.x1 != c.x || g.y1 != c.y;
    if (cut0) {
      g.ix0 = g.x0 + a.nx * w;
      g.iy0 = g.y0 + a.ny * w;
      from += sqrtf((g.x0 - a.x) * (g.x0 - a.x) + (g.y0 - a.y) * (g.y0 - a.y));
    } else
      inner(i, g.ix0, g.iy0);
    if (cut1) {
      g.ix1 = g.x1 + a.nx * w;
      g.iy1 = g.y1 + a.ny * w;
    } else
      inner((i + 1) % kept, g.ix1, g.iy1);
    g.phase = from;
    g.colour = look.colour;
    g.alpha = look.alpha;
    g.style = look.style;
    // A band whose inner edge runs backwards, at a short side by a sharp corner, is left out.
    g.glow = (g.ix1 - g.ix0) * (g.x1 - g.x0) + (g.iy1 - g.iy0) * (g.y1 - g.y0) > 0 ? look.glow : 0;
    float top = fminf(fminf(g.y0, g.y1), fminf(g.iy0, g.iy1)) - 7, foot = fmaxf(fmaxf(g.y0, g.y1), fmaxf(g.iy0, g.iy1)) + 7;
    int first = constrain(int(floorf(top / airSlab)), 0, 15), last = constrain(int(floorf(foot / airSlab)), 0, 15);
    airMap->slabs[airMap->segCount++] = uint8_t(first << 4 | last);
    // A long side well on the screen is somewhere its label could go, a little way in.
    float sx = (g.x0 + g.x1) / 2 + a.nx * 24, sy = (g.y0 + g.y1) / 2 + a.ny * 24;
    float on = sqrtf((g.x1 - g.x0) * (g.x1 - g.x0) + (g.y1 - g.y0) * (g.y1 - g.y0));
    if (on > 40 && sx > 70 && sx < W - 40 && sy > 60 && sy < bottom - 20) {
      int worst = 0;
      for (int k = 1; k < 3; k++)
        if (item.spotLength[k] < item.spotLength[worst]) worst = k;
      if (on > item.spotLength[worst]) {
        item.spotLength[worst] = on;
        item.spotX[worst] = sx;
        item.spotY[worst] = sy;
      }
    }
  }
}
// A label for one airspace: its class or its name, and its ceiling over its floor. Where it was
// while that still fits; else the point well inside it; else just inside one of its longer sides.
void airLabel(const AirProjection& q, const airspace::Record& r, AirNear& n) {
  const airspace::Store& s = *airMap->store;
  const MapFrame& v = mapFrame;
  n.labelled = false;
  n.tagW = int16_t(textWidth(airspace::controlled(r.kind) ? b13s : b12, airTag(s, r)));
  n.limitsW = int16_t(fmaxf(textWidth(b12, airHundreds(r, true)), textWidth(b12, airHundreds(r, false))));
  int w = n.tagW + 6 + n.limitsW + 4, h = 30;
  auto fits = [&](float x, float y) {
    if (underKeys(x, y) || !freeBox(int(x) - w / 2, int(y) - h / 2, w, h)) return false;
    n.labelX = int16_t(int(x) - w / 2);
    n.labelY = int16_t(int(y) - h / 2);
    return true;
  };
  float x, y;
  if (n.labelHeld) {
    q.at(n.labelLatitude, n.labelLongitude, x, y);
    n.labelled = fits(x, y);
  }
  if (!n.labelled) {
    n.labelHeld = false;
    // The point well inside it; an aerodrome often sits there, so then just above or below it.
    q.at(r.labelLatitude, r.labelLongitude, x, y);
    for (float dy : {0.f, -30.f, 30.f}) {
      if (n.labelled) break;
      int32_t lat = r.labelLatitude, lon = r.labelLongitude;
      if (dy != 0) {
        double latitude, longitude;
        v.world(x, y + dy, latitude, longitude);
        lat = int32_t(lround(latitude * 1e6));
        lon = int32_t(lround(longitude * 1e6));
        if (!airspace::contains(s, r, lat, lon)) continue;
      }
      if (!fits(x, y + dy)) continue;
      n.labelled = n.labelHeld = true;
      n.labelLatitude = lat;
      n.labelLongitude = lon;
    }
    for (int k = 0; k < 3 && !n.labelled; k++) {
      if (n.spotLength[k] <= 0) continue;
      double latitude, longitude;
      v.world(n.spotX[k], n.spotY[k], latitude, longitude);
      int32_t lat = int32_t(lround(latitude * 1e6)), lon = int32_t(lround(longitude * 1e6));
      if (!airspace::contains(s, r, lat, lon) || !fits(n.spotX[k], n.spotY[k])) continue;
      n.labelled = n.labelHeld = true;
      n.labelLatitude = lat;
      n.labelLongitude = lon;
    }
  }
  n.labelAlpha = n.labelled ? fminf(1, n.labelAlpha + airMap->dt / .3f) : 0;
}
// After the map's own labels are placed: the outlines, then a label for each that has room.
void airspaceLayout() {
  airMap->segCount = 0;
  if (!airMap->store || !airMap->around || !mapMemory()) return;
  uint32_t t0 = micros();
  const airspace::Store& s = *airMap->store;
  const MapFrame& v = mapFrame;
  AirProjection q(v);
  int bottom = profileBox.y, rangeNm = mapRanges[mapState.range];
  // Faint ones first, so what is in play is drawn over them.
  for (int pass = 0; pass < 2; pass++)
    for (unsigned i = 0; i < airMap->aroundCount; i++) {
      AirNear& n = airMap->around[i];
      const airspace::Record& r = s.records[n.record];
      bool strong = n.emphasis >= .5f || airSubject(n.record) || (airspaceSheetOpen() && airMap->selection == n.record);
      if (strong != (pass == 1)) continue;
      for (int k = 0; k < 3; k++) n.spotLength[k] = 0;
      // Off the screen altogether, by its box.
      float cx, cy;
      q.at(r.south / 2 + r.north / 2, r.west / 2 + r.east / 2, cx, cy);
      float halfX = float(r.east - r.west) * q.kx / 2, halfY = float(r.north - r.south) * q.ky / 2, radius = sqrtf(halfX * halfX + halfY * halfY);
      if (cx < -radius || cx > W + radius || cy < -radius || cy > bottom + radius) continue;
      AirLook look = airLook(r, n);
      const int32_t* p = s.geometry + r.geometry / 4;
      for (unsigned k = 0; k < r.rings; k++) {
        uint32_t count = uint32_t(*p++);
        airRing(q, p, count, look, n, bottom);
        p += 2 * count;
      }
    }
  // Labels: what is spoken of or chosen, then what is in play; the rest only close in.
  for (int pass = 0; pass < 3; pass++)
    for (unsigned i = 0; i < airMap->aroundCount; i++) {
      AirNear& n = airMap->around[i];
      const airspace::Record& r = s.records[n.record];
      bool first = airSubject(n.record) || (airspaceSheetOpen() && airMap->selection == n.record);
      int rank = first ? 0 : n.emphasis >= .5f ? 1 : 2;
      if (rank != pass) continue;
      bool matters = airspace::controlled(r.kind) || airspace::keepOut(r.kind);
      float halfX = float(r.east - r.west) * q.kx / 2, halfY = float(r.north - r.south) * q.ky / 2;
      bool wanted = rank == 0 || (rank == 1 && (matters ? rangeNm <= 20 : rangeNm <= 5)) || (matters && rangeNm <= 5);
      if (!wanted || fminf(halfX, halfY) < 26) {
        n.labelled = n.labelHeld = false;
        n.labelAlpha = 0;
        continue;
      }
      airLabel(q, r, n);
    }
  airTimes.layout += micros() - t0;
  airTimes.segments += airMap->segCount;
  airTimes.around += airMap->aroundCount;
}

// ---- Drawing on the map ---------------------------------------------------------------------
// Dashes along a segment, in step with the rest of its ring.
inline void airDashes(const AirSeg& g, float on, float off, unsigned alpha) {
  float dx = g.x1 - g.x0, dy = g.y1 - g.y0, length = sqrtf(dx * dx + dy * dy);
  if (length < .01f) return;
  float ux = dx / length, uy = dy / length, period = on + off;
  for (float d = floorf(g.phase / period) * period - g.phase; d < length; d += period) {
    float a = fmaxf(d, 0), b = fminf(d + on, length);
    if (b > a) line(g.x0 + ux * a, g.y0 + uy * a, g.x0 + ux * b, g.y0 + uy * b, g.colour, alpha);
  }
}
// The band inside a line: a faint tint, filled plainly. Its outer edge lies under the line and its
// inner one is too faint to show a stair, so no pixel is measured against the edges, which is
// most of what a polygon costs. Pixel centres decide, each edge worked from its upper end, so the
// bands of two sides that meet share no pixel and leave none out.
inline void airTint(const AirSeg& g) {
  const float px[4] = {g.x0, g.x1, g.ix1, g.ix0}, py[4] = {g.y0, g.y1, g.iy1, g.iy0};
  int y0 = int(ceilf(fminf(fminf(py[0], py[1]), fminf(py[2], py[3]))));
  int y1 = int(ceilf(fmaxf(fmaxf(py[0], py[1]), fmaxf(py[2], py[3])))) - 1;
  if (y0 < clipT) y0 = clipT;
  if (y1 > clipB - 1) y1 = clipB - 1;
  if (y0 > y1) return;
  float ax[4], ay[4], by[4], slope[4];
  for (int i = 0; i < 4; i++) {
    int n = (i + 1) & 3, upper = py[i] <= py[n] ? i : n, lower = upper == i ? n : i;
    float dy = py[lower] - py[upper];
    ax[i] = px[upper];
    ay[i] = py[upper];
    by[i] = py[lower];
    slope[i] = dy > 0 ? (px[lower] - px[upper]) / dy : 0;
  }
  for (int y = y0; y <= y1; y++) {
    float l = 1e6f, r = -1e6f;
    for (int i = 0; i < 4; i++) {
      if (ay[i] > y || by[i] <= y) continue;
      float x = ax[i] + (y - ay[i]) * slope[i];
      l = fminf(l, x);
      r = fmaxf(r, x);
    }
    if (l <= r) span(int(ceilf(l)), int(ceilf(r)), y, g.colour, g.glow);
  }
}
void drawAirspaceMap() {
  if (!airMap->segCount && !airMap->aroundCount) return;
  uint32_t t0 = micros();
  for (unsigned i = 0; i < airMap->segCount; i++) {
    uint8_t slab = airMap->slabs[i];
    if ((slab >> 4) * airSlab >= clipB || ((slab & 15) + 1) * airSlab <= clipT) continue;
    const AirSeg& g = airMap->segs[i];
    if (g.glow) {
      uint32_t perfT = micros();
      airTint(g);
      perfParts.part[14] += micros() - perfT;
    }
    switch (g.style) {
      case AirHeavy: {  // Two lines side by side, the second on the inside: a polygon this thin is all edge.
        line(g.x0, g.y0, g.x1, g.y1, g.colour, g.alpha);
        float dx = g.x1 - g.x0, dy = g.y1 - g.y0, length = sqrtf(dx * dx + dy * dy);
        if (length < .01f) break;
        float nx = dy / length, ny = -dx / length;
        line(g.x0 + nx, g.y0 + ny, g.x1 + nx, g.y1 + ny, g.colour, g.alpha);
        break;
      }
      case AirDashed: airDashes(g, 8, 5, g.alpha); break;
      case AirFine: airDashes(g, 3, 4, g.alpha); break;
      case AirTicked: {
        line(g.x0, g.y0, g.x1, g.y1, g.colour, g.alpha);
        float dx = g.x1 - g.x0, dy = g.y1 - g.y0, length = sqrtf(dx * dx + dy * dy);
        if (length < .01f) break;
        float ux = dx / length, uy = dy / length;
        for (float d = ceilf(g.phase / 12) * 12 - g.phase; d < length; d += 12) {
          float x = g.x0 + ux * d, y = g.y0 + uy * d;
          line(x, y, x + (uy - ux * .5f) * 6, y + (-ux - uy * .5f) * 6, g.colour, g.alpha);
        }
        break;
      }
      default: line(g.x0, g.y0, g.x1, g.y1, g.colour, g.alpha);
    }
  }
  const airspace::Store& s = *airMap->store;
  for (unsigned i = 0; i < airMap->aroundCount; i++) {
    const AirNear& n = airMap->around[i];
    if (!n.labelled || n.labelAlpha <= 0 || !rowsVisible(n.labelY - 2, n.labelY + 34)) continue;
    const airspace::Record& r = s.records[n.record];
    AirLook look = airLook(r, n);
    unsigned a = unsigned((look.alpha < 20 ? 20 : look.alpha) * n.labelAlpha);
    int x = n.labelX, mid = n.labelY + 15, lx = x + n.tagW + 6;
    textMid(airspace::controlled(r.kind) ? b13s : b12, x, mid, airTag(s, r), look.colour, Left, 0, a);
    text(b12, lx + n.limitsW / 2, mid - 3, airHundreds(r, true), look.colour, Centre, 0, a);
    span(lx, lx + n.limitsW, mid, look.colour, a / 2);
    text(b12, lx + n.limitsW / 2, mid + 12, airHundreds(r, false), look.colour, Centre, 0, a);
  }
  airTimes.draw += micros() - t0;
}

// ---- On the profile -------------------------------------------------------------------------
// Each airspace the way ahead passes: a slab from its floor to its ceiling over the miles it is
// overhead, drawn before the ground so one that starts at the surface stands on it. Then, in a
// second call once the ground is drawn, their names.
void drawAirspaceProfile(float range, float lo, float hi, bool names) {
  if (!airMap->store || !airMap->passageCount || !airMap->ahead) return;
  uint32_t t0 = micros();
  const airspace::Store& s = *airMap->store;
  const ProfileBox& P = profileBox;
  Clip inside(P.x0, P.y0 - 2, P.x1 - P.x0, P.y1 - P.y0 + 3);
  auto X = [&](float d) { return P.x0 + d / range * (P.x1 - P.x0); };
  auto Y = [&](float ft) { return P.y1 - (ft - lo) / (hi - lo) * (P.y1 - P.y0); };
  struct Placed {
    int x, y, w;
  } placed[10];
  int placedCount = 0;
  float ownY = Y(shown.altFt);
  for (unsigned i = 0; i < airMap->passageCount; i++) {
    const airspace::Passage& p = airMap->passages[i];
    const airspace::Record& r = s.records[p.record];
    bool matters = airspace::controlled(r.kind) || airspace::keepOut(r.kind);
    bool subject = airSubject(p.record) && airspaceSays(), chosen = airspaceSheetOpen() && airMap->selection == p.record;
    bool inPlay = airInPlay(r, false);
    uint16_t c = chosen ? ice : subject && airspace::keepOut(r.kind) ? mix(airInk, amber, unsigned(32 * airMap->watch.fade)) : airInk;
    unsigned edge = chosen || subject ? 30 : !matters ? 10 : inPlay ? 22 : 12, wash = chosen || subject ? 6 : !matters ? 1 : inPlay ? 4 : 2;
    bool followsGround = ((r.flags & airspace::FloorAgl) && r.floorFt > 0) || (r.flags & airspace::CeilingAgl);
    for (int k = 0; k < p.count; k++) {
      if (p.from[k] >= range) break;
      float from = p.from[k], to = fminf(p.to[k], range);
      int x0 = int(lroundf(X(from))), x1 = int(lroundf(X(to)));
      if (x1 - x0 < 2) continue;
      float floorFt = airspace::floorAt(r, 0), ceilingFt = airspace::ceilingAt(r, 0);
      float yFloor = fminf(Y(floorFt), P.y1 + 4.f), yCeiling = fmaxf(Y(ceilingFt), P.y0 - 6.f);
      if (!names) {
        if (!followsGround) {
          if (yFloor <= yCeiling || yCeiling > P.y1 || yFloor < P.y0) continue;
          int top = int(lroundf(yCeiling)), foot = int(lroundf(yFloor));
          fill(x0, top, x1 - x0, foot - top, c, wash);
          if (r.kind == airspace::ClassD || !matters) {
            dashed(float(x0), float(foot), float(x1), float(foot), 6, 4, c, edge);
            dashed(float(x0), float(top), float(x1), float(top), 6, 4, c, edge);
          } else {
            span(x0, x1, foot, c, edge);
            span(x0, x1, top, c, edge);
          }
        } else {
          // Limits above the ground follow it, column by column.
          for (int x = x0 < clipL ? clipL : x0; x < x1 && x < clipR; x++) {
            float g = airGround((x + .5f - P.x0) / (P.x1 - P.x0) * range);
            int top = int(lroundf(fmaxf(Y(airspace::ceilingAt(r, g)), P.y0 - 6.f))), foot = int(lroundf(fminf(Y(airspace::floorAt(r, g)), P.y1 + 4.f)));
            if (foot <= top) continue;
            fill(x, top, 1, foot - top, c, wash);
            plot(x, top, c, edge);
            plot(x, foot, c, edge);
          }
        }
        // Its sides, where it begins and ends ahead.
        if (!followsGround && from > 0) fill(x0, int(lroundf(yCeiling)), 1, int(lroundf(yFloor)) - int(lroundf(yCeiling)), c, edge * 2 / 3);
        if (!followsGround && p.to[k] < range) fill(x1 - 1, int(lroundf(yCeiling)), 1, int(lroundf(yFloor)) - int(lroundf(yCeiling)), c, edge * 2 / 3);
        continue;
      }
      // Its name, on its floor where that shows, else under its ceiling, else at the top of the
      // plot: with its limits when there is room, clear of the path and of the names before it,
      // and not at all when there is no such place.
      if (followsGround) {
        float g = airGround((from + to) / 2);
        yFloor = fminf(Y(airspace::floorAt(r, g)), P.y1 + 4.f);
        yCeiling = fmaxf(Y(airspace::ceilingAt(r, g)), P.y0 - 6.f);
      }
      if (yFloor <= yCeiling + 14 || yCeiling > P.y1 - 12 || yFloor < P.y0 + 12 || (!matters && !chosen)) continue;
      int left = x0 + 6, room = x1 - x0 - 12;
      char name[64], full[112];
      airspace::spoken(s, r, name, sizeof(name));
      snprintf(full, sizeof(full), "%s  %s" DASH "%s", name, airLimit(r, false), airLimit(r, true));
      const char* tries[3] = {full, name, airTag(s, r)};
      const int rows[3] = {yFloor <= P.y1 - 2 ? int(yFloor) - 5 : 0, yCeiling >= P.y0 ? int(yCeiling) + 14 : 0, P.y0 + 12};
      bool done = false;
      for (int t = 0; t < 3 && !done; t++) {
        int w = textWidth(b12, tries[t], .3f);
        if (w > room) continue;
        for (int y : rows) {
          if (!y || y - 10 < yCeiling || y > yFloor) continue;
          bool clear = true;
          for (float f : {0.f, .5f, 1.f}) {  // The path, where the name would be.
            float d = (left + w * f - P.x0) / (P.x1 - P.x0) * range;
            clear = clear && fabsf(Y(pathFt(d)) - (y - 5)) > 11;
          }
          clear = clear && !(left < P.x0 + 18 && fabsf(ownY - (y - 5)) < 16);  // And the aircraft.
          for (int j = 0; j < placedCount && clear; j++)
            clear = !(abs(placed[j].y - y) < 14 && left < placed[j].x + placed[j].w + 8 && left + w + 8 > placed[j].x);
          if (!clear) continue;
          text(b12, left, y, tries[t], c, Left, .3f, chosen || subject ? 32 : inPlay ? 26 : 17);
          if (placedCount < 10) placed[placedCount++] = {left, y, w};
          done = true;
          break;
        }
      }
    }
  }
  airTimes.draw += micros() - t0;
}
// What is told, in the profile's header: the words over where the path goes in, a mark on the path
// there, and a line between. The same place and shape as the terrain's.
void drawAirspaceHeader(float range, float lo, float hi) {
  if (!airspaceSays()) return;
  const ProfileBox& P = profileBox;
  const airspace::Watch& w = airMap->watch;
  const airspace::Entry& e = w.entry;
  const airspace::Record& r = airMap->store->records[e.record];
  float f = w.fade;
  unsigned a = unsigned(32 * f);
  bool out = airspace::keepOut(r.kind), in = w.stage == airspace::In;
  uint16_t c = out ? amber : airInk;
  float nm = in ? 0 : fminf(e.nm, range), at = in ? shown.altFt : e.atFt;
  float x = P.x0 + nm / range * (P.x1 - P.x0), y = P.y1 - (at - lo) / (hi - lo) * (P.y1 - P.y0);
  int tw = textWidth(b13, airMap->saying), bw = tw + 22;
  int bx = int(fmaxf(P.x0 + 4, fminf(x - bw / 2, P.x1 - bw))), by = P.y + 4;
  box(bx, by, bw, 28, rgb(0x0B111A), unsigned(31 * f));
  box(bx, by, bw, 28, c, unsigned((w.stage == airspace::Ahead ? 18 : 28) * f), 1);
  textMid(b13, bx + 11, by + 14, airMap->saying, out ? amber : ink, Left, 0, a);
  if (!in && e.nm <= range && y > P.y0 - 4 && y < P.y1 + 4) {
    const float mark[] = {x, y - 5, x + 5, y, x, y + 5, x - 5, y};
    polygon(mark, 4, rgb(0x0B111A), a);
    outline(mark, 4, c, a);
    if (y > by + 36) line(x, by + 28, x, y - 6, c, unsigned(12 * f));
  }
}
void drawAirspaceChip(const ProfileChip& c) {
  AirStrip z = airStripSize();
  if (rowsVisible(c.y - 4, c.y + airStripH + 4)) {
    drawAirStrip(c.x, c.y, z, c.alpha);
    // Up: the profile shows it.
    unsigned a = unsigned(32 * c.alpha);
    box(c.x + z.w - 1, c.y, 31, airStripH, rgb(0x0B111A), unsigned(30 * c.alpha));
    box(c.x + z.w - 1, c.y, 31, airStripH, airMap->told.keepOut ? amber : airInk, unsigned(14 * c.alpha), 1);
    float ax = c.x + z.w + 14.f, ay = c.y + airStripH / 2.f;
    stroke(ax - 5, ay + 2.5f, ax, ay - 2.5f, .8f, dim, a);
    stroke(ax, ay - 2.5f, ax + 5, ay + 2.5f, .8f, dim, a);
  }
  if (c.alpha > .5f) target(c.x, c.y - 4, c.w, airStripH + 8, MapProfile, 2);
}

// A map with no airspace on it is not a place with none: said under the keys, in amber, when the
// card has no store (or one that was refused), and when the store's cycle is over. An alert's
// banner, in the same place, covers it.
void drawAirspaceNote() {
  const char* note = !airMap->store ? "NO AIRSPACE DATA" : airspaceExpired() ? "AIRSPACE DATA EXPIRED" : nullptr;
  int y = keysRowBottom + 8;
  if (!note || alerts.text || !rowsVisible(y, y + 20)) return;
  int w = textWidth(b12, note, 1.3f) + 16;
  box(CX - w / 2, y, w, 20, night, 24);
  box(CX - w / 2, y, w, 20, amber, 20, 1);
  label(CX - w / 2 + 8, y + 14, note, amber);
}

// ---- Away from the map ----------------------------------------------------------------------
// What is told is worked out on every page, not only the map's. Off the map the path is the one
// the profile would draw: from the aircraft along its track, or along the leg the director follows
// closely, or the glide's line to its field, with the same climb or descent, out to the horizon.
// The search runs four times a second, and at once when the director is asked for something else
// or the map has just been shut; the watch is stepped every frame, so it keeps its waits.
void airspaceAway(uint32_t now) {
  const airspace::Store* s = airspace::store();
  if (s != airMap->store) airNewStore(s);
  const Shown& v = shown;
  float dt = airMap->steppedAt ? fminf(.5f, (now - airMap->steppedAt) * .001f) : 0;
  airStale(now);
  bool back = now - airMap->awayAt > 500;  // From the map, or from nothing.
  airMap->awayAt = now;
  if (!s) return;
  airTurn(dt);
  float track = v.course ? v.courseTrue : trueHeadingOf(v), climb = v.vs ? v.vsFpm : 0;
  if (back) {
    airMap->track = NAN;
    airMap->vsFpm = climb;
  }
  if (isfinite(track))
    airMap->track = isfinite(airMap->track) ? fmodf(airMap->track + remainderf(track - airMap->track, 360) * fminf(1, dt / .8f) + 360, 360)
                                            : track;
  airMap->vsFpm += (climb - airMap->vsFpm) * fminf(1, dt / 4);  // A gust's few seconds are not a climb.
  long asked = askedOf();
  bool atOnce = asked != airMap->asked, searched = back || atOnce || now - airMap->searchedAt >= 250;
  airMap->asked = asked;
  float kt = v.course && isfinite(v.courseKt) ? v.courseKt : 0;
  if (searched) {
    airMap->searchedAt = now;
    airMap->found = airspace::Entry{};
    float vs = airMap->vsFpm;
    float bearing = glideProfiled() ? glide::panel->now.bearing : alongLeg(airMap->track) ? navNow.desiredTrack : airMap->track;
    float horizon = airHorizon(kt);
    // On a final, and over the runway, the path ends at the runway's far end: on every landing on Billy
    // Bishop's 26 the line said Pearson's zone 5 NM on, past the island, down to the flare.
    if (v.place && v.alt && isfinite(airMap->track) && !glideProfiled()) {
      float landNm = terrain::finalNm(v.placeLatitude, v.placeLongitude, v.altFt * .3048f, airMap->track);
      if (isfinite(landNm)) horizon = fminf(horizon, landNm + .3f);
    }
    airMap->awayCount = 0;
    if (airPlaced() && v.alt && isfinite(bearing) && horizon > 0) {
      airMap->toldPath = airspace::Path(v.placeLatitude, v.placeLongitude, bearing, horizon * 1.1f);
      airMap->awayCount = airPassages(airMap->toldPath, airMap->awayPassages);
      airMap->found = airspace::firstEntry(*s, airMap->awayPassages, airMap->awayCount, horizon,
                                           [&](float nm) { return pathFtAt(nm, kt, vs); }, airGround, airMap->watch);
    }
  }
  const airspace::Watch& w = airMap->watch;
  bool was = w.on;
  uint32_t record = w.entry.record;
  uint8_t stage = w.stage;
  airStep(now, dt, airMap->found, kt, searched, atOnce);
  // The words change only with a new answer.
  if (w.fade > 0 && (searched || w.on != was || w.entry.record != record || w.stage != stage)) airTell();
}
// What stands in the outside view (terrain::addAirspace), told to the worker with the frame's
// request: the airspace told of and where the path goes into it, by the altimeter. Once a frame,
// after what is told is worked out.
void airspaceView() {
  terrain::AirAsk& a = terrain::airAsk;
  a = terrain::AirAsk{};
  if (!airMap || !airMap->store || page != Instrument || !showAirspaceView) return;
  const airspace::Watch& w = airMap->watch;
  a.on = true;
  a.altFt = shown.alt ? shown.altFt : NAN;
  a.told = w.on;
  a.subject = w.entry.record;
  const airspace::Entry& f = airMap->found;
  if (w.on && w.stage != airspace::In && f.found && airspace::related(*airMap->store, f.record, w.entry.record)) {
    const airspace::Path& path = airMap->toldPath;
    a.gate = true;
    a.gateKeepOut = airspace::keepOut(airMap->store->records[w.entry.record].kind);
    a.gateThrough = f.how != airspace::Across;
    a.gateLatitude = (path.latitude + path.cosB * f.nm / 6e-5f) * 1e-6;
    a.gateLongitude = (path.longitude + path.sinB * f.nm / path.kx) * 1e-6;
    a.gateFt = f.atFt;
  }
}
// On the flight display the strip stands in the lower shelf, between the outside air and the GPS chip, over
// the outside view (above the data line when that is shown). An alert or the glide's word has the
// pilot first; the director's card and the menu, which cover that place, hide it.
bool airspaceOnFlight() {
  if (airMap->watch.fade <= 0 || !airMap->store || page != Instrument) return false;
  const glide::Panel& g = *glide::panel;
  bool glideSays = g.notice[0] && frameNow - g.noticeAt < 8000;
  return !alerts.text && !glideSays && editor.slide <= 0 && !menu.open;
}
// What is told is on the screen: the strip on the flight display, or the map, whose chip and profile
// show it. On any other page, and under an alert, it waits (Watch::read).
bool airspaceSeen() {
  return airMap && airMap->store && airMap->watch.fade > 0 && (page == MapPage || (page == Instrument && airspaceOnFlight()));
}
// Its place: centred under the aircraft, slid left clear of the GPS chip, which shares the row. A row up, as over
// the data line, when it is too long to clear the chip there: drawn over the chip it hid half of it.
void airFlightPlace(int w, int& x, int& y) {
  int chip = gpsChipLeft(shown) - 8;
  x = CX - w / 2;
  if (x + w > chip) x = chip - w;
  y = telemetrySheet.y;
  if (showTelemetry || x < telemetrySheet.x) x = CX - w / 2, y = telemetrySheet.y - airStripH - 8;
}
void drawAirspaceLine() {
  if (!airspaceOnFlight()) return;
  AirStrip z = airStripSize();
  int x, y;
  airFlightPlace(z.w, x, y);
  drawAirStrip(x, y, z, airMap->watch.fade);
  // A tap on it: the map, with this airspace's sheet. Two put it away (TapNotice, PanelActions.h).
  if (airMap->watch.fade > .5f) target(x, y - 4, z.w, airStripH + 8, TapNotice, OpenAirspace);
}
// The pilot has put what is told away: two taps on the strip.
void dismissAirspace() {
  if (!airMap || !airMap->store || !airMap->watch.on) return;
  logNote("Airspace put away: %s", airMap->saying);
  airMap->watch.dismiss(*airMap->store, millis());
}
// The map, opened on what is being told of: its sheet, and its outline in ice.
void openAirspaceTold() {
  if (!airMap->store || airMap->watch.fade <= 0) return;
  uint32_t record = airMap->watch.entry.record;
  openMap();
  mapState.selected = false;
  airMap->selected = true;
  airMap->selection = record;
  airMap->tapIndex = 0;
  airMap->tapCount = 1;
  const airspace::Record& r = airMap->store->records[record];
  airMap->tapLatitude = r.labelLatitude;
  airMap->tapLongitude = r.labelLongitude;
}

// ---- The sheet ------------------------------------------------------------------------------
inline uint32_t airToday() {
  return gps.hasDate() ? uint32_t(gps.year) * 10000 + gps.month * 100 + gps.day : 0;
}
bool airspaceExpired() {
  const airspace::Store* s = airspace::store();
  return s && airspace::expired(*s, airToday());
}
const char* airDate(uint32_t yyyymmdd) {
  return fmt("%04lu-%02lu-%02lu", (unsigned long)(yyyymmdd / 10000), (unsigned long)(yyyymmdd / 100 % 100), (unsigned long)(yyyymmdd % 100));
}
void drawAirspaceSheet() {
  if (!airspaceSheetOpen()) return;
  using namespace airspace;
  const Store& s = *airMap->store;
  const Record& q = s.records[airMap->selection];
  const int x = sheetX, y = sheetY, w = sheetW, h = sheetH, l = x + 16, r = x + w - 16;
  target(r - 26, y + 4, 34, 34, MapCloseSheet);
  if (!rowsVisible(y, y + h)) return;
  box(x, y, w, h, rgb(0x060A11), 27);
  box(x, y, w, h, white, 4, 1);
  const char* kind = q.kind > ClassD ? fmt("%s AREA", kindName(q.kind))
                     : fmt("%s%s", kindName(q.kind), q.flags & ControlZone ? " " DOT " CONTROL ZONE" : q.flags & TerminalArea ? " " DOT " TERMINAL AREA" : "");
  label(l, y + 24, q.kind == Moa ? "MILITARY OPERATIONS AREA" : kind, airInk);
  iconCross(r - 8, y + 20, dim);
  // Its name, in the largest of three sizes it fits in.
  char title[48];
  copyIdent(title, controlled(q.kind) ? words(s, q, Name) : words(s, q, Ident), sizeof(title));
  const Font* f = &k22;
  if (textWidth(*f, title) > w - 32) f = &k17;
  if (textWidth(*f, title) > w - 32) f = &b13s;
  while (strlen(title) > 3 && textWidth(*f, title) > w - 32) title[strlen(title) - 1] = 0;
  text(*f, l, y + 52, title, ink);
  char second[80];
  const char* name = words(s, q, Name);
  const char* detail = words(s, q, Detail);
  if (controlled(q.kind) || !strcmp(name, words(s, q, Ident)))
    copyIdent(second, detail, sizeof(second));
  else
    snprintf(second, sizeof(second), "%s%s%s", name, detail[0] ? " " DOT " " : "", detail);
  while (strlen(second) > 3 && textWidth(b13, second) > w - 32) second[strlen(second) - 1] = 0;
  text(b13, l, y + 72, second, dim);
  rule(l, r, y + 84);
  int yy = y + 106;
  auto row = [&](const char* name, const char* value, uint16_t c = ink, const Font& font = k17) {
    label(l, yy, name, dim);
    text(font, r, yy, value, c, Right);
    yy += 22;
  };
  row("CEILING", airFeet(q, true));
  row("FLOOR", airFeet(q, false));
  if (uint16_t khz = q.khz ? q.khz : airTowerKhz(q))
    row(!q.khz || !strncmp(detail, "Tower", 5) ? "TOWER" : strstr(detail, "Approach") ? "APPROACH" : "FREQUENCY", megahertz(khz));
  // Where the aircraft is by it.
  if (mapFrame.own) {
    int32_t lat = int32_t(lround(mapFrame.ownLatitude * 1e6)), lon = int32_t(lround(mapFrame.ownLongitude * 1e6));
    if (contains(s, q, lat, lon)) {
      float lo = floorAt(q, 0), hi = ceilingAt(q, 0);
      bool agl = (q.flags & CeilingAgl) || ((q.flags & FloorAgl) && q.floorFt > 0);
      if (shown.alt && !agl)
        row("YOU ARE", shown.altFt < lo   ? fmt("%s ft below it", thousands(lroundf((lo - shown.altFt) / 10) * 10))
                       : shown.altFt > hi ? fmt("%s ft above it", thousands(lroundf((shown.altFt - hi) / 10) * 10))
                                          : "Inside it",
            ink, b13s);
      else
        row("YOU ARE", "Over or under it", ink, b13s);
    } else
      row("ITS EDGE", fmt("%.1f NM", edgeNm(s, q, lat, lon)), ink, b13s);
  }
  const char* times = words(s, q, Times);
  if (times[0]) {
    char line[48];
    copyIdent(line, times, sizeof(line));
    while (strlen(line) > 3 && textWidth(b12, line) > w - 32) line[strlen(line) - 1] = 0;
    text(b12, l, yy, line, dim);
    yy += 20;
  }
  if (airMap->tapCount > 1) text(b12, l, y + h - 46, fmt("%d of %d here " DOT " tap again for the next", airMap->tapIndex + 1, airMap->tapCount), dim);
  // What this is and is not.
  bool expired = airspaceExpired();
  text(b12, l, y + h - 28, expired ? fmt("Expired %s", airDate(s.expires)) : fmt("Published limits, %s", airDate(s.effective)), expired ? amber : faint);
  text(b12, l, y + h - 12, "No NOTAMs or temporary restrictions", faint);
}
// A tap on the map that found no place: the airspace under it. Where several lie over one
// another, what is in play first and the smallest first; a second tap in the same spot goes on to
// the next, and past the last, or on the one already shown, shuts the sheet.
void pickAirspace(int x, int y) {
  if (!airMap->store || !airMap->aroundCount) {
    airMap->selected = false;
    return;
  }
  const airspace::Store& s = *airMap->store;
  double latitude, longitude;
  mapFrame.world(float(x), float(y), latitude, longitude);
  int32_t lat = int32_t(lround(latitude * 1e6)), lon = int32_t(lround(longitude * 1e6));
  constexpr int most = 8;
  uint32_t found[most];
  float rank[most];
  int count = 0;
  for (unsigned i = 0; i < airMap->aroundCount; i++) {
    const AirNear& n = airMap->around[i];
    const airspace::Record& r = s.records[n.record];
    if (!airspace::contains(s, r, lat, lon)) continue;
    bool matters = airspace::controlled(r.kind) || airspace::keepOut(r.kind);
    float size = float(r.north - r.south) * float(r.east - r.west) * 1e-12f + (n.inPlay ? 0 : 1000) + (matters ? 0 : 2000);
    if (count == most && size >= rank[most - 1]) continue;
    int at = count < most ? count++ : most - 1;
    for (; at > 0 && rank[at - 1] > size; at--) {
      rank[at] = rank[at - 1];
      found[at] = found[at - 1];
    }
    rank[at] = size;
    found[at] = n.record;
  }
  bool was = airMap->selected;
  airMap->selected = false;
  if (!count) return;
  float lastX, lastY;
  mapFrame.at(airMap->tapLatitude * 1e-6, airMap->tapLongitude * 1e-6, lastX, lastY);
  bool again = was && (lastX - x) * (lastX - x) + (lastY - y) * (lastY - y) < 30 * 30;
  int index = again ? airMap->tapIndex + 1 : 0;
  if (index >= count || (was && !again && found[0] == airMap->selection)) return;
  airMap->selected = true;
  airMap->selection = found[index];
  airMap->tapIndex = uint8_t(index);
  airMap->tapCount = uint8_t(count);
  airMap->tapLatitude = lat;
  airMap->tapLongitude = lon;
  if (soundLevel) playTick();
}
