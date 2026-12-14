#pragma once
// The moving map, opened by its key on the bar, and closed by Close in its corner. All of it is from the panel's own stores: the ground from the terrain store,
// runways and obstacles from the card, airports, navaids and fixes from NavData.h, the route
// from the plan and the leg being flown.
//
// Three ways up: track-up ahead of the aircraft; north-up around it; and the destination, north
// up like an approach plate, centred on the field and ranged to hold the aircraft too.
//
// MAP or PROFILE, at the top right: the view from above, or the ground along the way ahead seen
// from the side, each with the whole screen. The profile is a vertical situation display: the
// aircraft at the left with its altitude, the altitudes up the left, the miles along the foot,
// the path the director is flying over the ground, or the present climb when it is off. When
// that path does not clear the ground by enough the profile says so in words, and offers the
// one change that fixes it: a cruising altitude 1,000 ft over it, or a steeper climb. Getting
// over ground that was in question is said in green, with the chime.
//
// What the profile shows is graded with a dwell and some hysteresis, so a ridge on the edge of
// a grade does not make it flicker; a change the pilot makes is answered at once. While the map
// is shown a caution the profile would raise still shows, as one chip at the foot of the map
// with its pick, and a tap on the chip turns to the profile.

FdInputs directorInputs();  // PanelActions.h
// Airspace on the map, on the profile and in the heads-up: AirspaceMap.h, called where marked.
struct ProfileChip;
bool airspaceSheetOpen();
void closeAirspaceSheet();
void airspacePrepare(uint32_t now, float dt);
void airspaceLayout();
float airspaceFloorAbove(float ft);
bool airspaceSays();
bool airspaceChip(ProfileChip& c);
void drawAirspaceMap();
void drawAirspaceProfile(float range, float lo, float hi, bool names);
void drawAirspaceHeader(float range, float lo, float hi);
void drawAirspaceChip(const ProfileChip& c);
void drawAirspaceNote();
void drawAirspaceSheet();
void pickAirspace(int x, int y);

enum MapUp : uint8_t { TrackUp, NorthUp, DestinationUp };
constexpr int mapRanges[] = {1, 2, 5, 10, 20, 40};  // Miles from the aircraft to the range ring.
constexpr int mapRangeCount = int(sizeof(mapRanges) / sizeof(mapRanges[0]));
struct ProfileBox {
  int x, y, w, h, x0, x1, y0, y1;  // The view, then the plot inside it.
};
// The map has the whole screen, like every page but the flight display: no bar under it.
constexpr int mapBottom = H;
// The profile in the map's place: the whole screen under the keys' row, the altitudes down the
// left beside the range keys, the miles along the foot.
constexpr ProfileBox sideBox{0, 56, W, H - 56, 140, 776, 104, 432};
// Off the foot of the screen, while the map is shown.
constexpr ProfileBox sideShut{0, mapBottom, W, 0, 140, 776, mapBottom + 48, mapBottom + 376};
// Where the profile is this frame. Everything that keeps off it or draws in it reads this.
ProfileBox profileBox = sideShut;
// The keys' row is every page's head: 48 high, Close in the corner. The view keys, Map and Profile,
// are beside Close; the place sheet and the wind are under them. Which way up is at the left, and
// Re-centre beside it while the map is panned. Every key is a cell that shares its edges.
constexpr int viewKeyW = 160, viewKeyX = closeX - viewKeyW, upKeyW = 192, recentreX = upKeyW, recentreW = 100,
              keysRowBottom = headH + 6;
constexpr int sheetX = 552, sheetY = 64, sheetW = 240, sheetH = 262;
constexpr uint16_t mapBack = rgb(0x070B11), routeGrey = rgb(0x8D9AA8), towerGrey = rgb(0x9AA6B2);

enum MapPlaceKind : uint8_t { AirportPlace, NavaidPlace, FixPlace, UserPlace };
struct MapPlace {
  double latitude, longitude;
  uint32_t index;  // Into the database's airports, navaids or fixes.
  uint8_t kind, rank;
  float runway;  // True direction of the longest runway, for the airport's symbol. NAN unknown.
  char ident[8];
};
// Grades of the clearance along the profile, worst first.
enum Clearance : uint8_t { Below, Tight, Clear, Unasked };
enum MapPickKind : uint8_t { NoPick, PickAltitude, PickRate };

struct MapState {
  MapUp up = TrackUp;
  int range = 4;
  float panEast = 0, panNorth = 0;  // Miles the view has been dragged from where it belongs.
  bool panned = false;
  bool selected = false;
  MapPlace selection{};
  Waypoint selectionWaypoint{};
  char destination[8] = "";  // The waypoint the destination view was last ranged for.
  // Smoothed, so a little turbulence does not swing the map or bend the path.
  float track = NAN, vsFpm = 0;
  uint32_t steppedAt = 0;
  float windEast = 0, windNorth = 0;  // Where the wind blows to, knots.
  uint32_t windSince = 0;
  bool windSeen = false;
  // The profile's scale, eased to each new span.
  float lo = 0, hi = 6000;
  bool scaled = false;
  // The clearance in question along the profile.
  Clearance state = Unasked, wish = Unasked;
  uint32_t wishSince = 0;
  long asked = -2;  // What the director was set to when the grade was last answered.
  float fade = 0;
  bool worstKnown = false, worstTower = false;
  float worstAlong = 0, worstFt = 0, worstClearance = 0;
  bool peakKnown = false;
  double peakLatitude = 0, peakLongitude = 0;
  float peakFt = 0;
  uint32_t reportAt = 0;
  long reportFt = 0;
  MapPickKind pick = NoPick;
  int pickAltitude = 0;
  int pickX = 0, pickW = 0;  // Where the suggestion's key is drawn.
  // The picture asked of the worker.
  uint32_t serial = 0, askedAt = 0;
  double askLatitude = 0, askLongitude = 0;
  float askPpn = 0, askAltitudeFt = NAN;
  bool followLeg = false;  // Fly direct with the director on: follow the new leg once it is known.
  // The profile in the map's place, or not; shown 0 or 1, for the parts that fade with it.
  bool profileOpen = false;
  float profileShown = 0, profileEased = 0;
  bool profileAlong = false;  // The profile is cut along the leg, not the track.
};
MapState mapState;

// ---- This frame's view ----------------------------------------------------------------------
// Positions are worked out on a plane east and north of the view's centre, in miles. Over the
// map's few hundred miles that is as good as the picture under it, which is made the same way.
struct MapFrame {
  bool own = false;  // There is an aircraft to draw: a position of any kind.
  double ownLatitude = 0, ownLongitude = 0;
  float ownHeading = NAN, ownKt = 0;  // True heading; groundspeed.
  double latitude = 0, longitude = 0;  // At the anchor.
  float ox = 400, oy = 240, ring = 212, ppn = 10, rot = 0, c = 1, s = 0, cosLatitude = 1;
  void at(double lat, double lon, float& x, float& y) const {
    float dx = float(terrain::wrap(lon - longitude) * 60 * cosLatitude) * ppn, dy = -float((lat - latitude) * 60) * ppn;
    x = ox + dx * c + dy * s;
    y = oy - dx * s + dy * c;
  }
  void world(float x, float y, double& lat, double& lon) const {
    float ux = x - ox, uy = y - oy, dx = ux * c - uy * s, dy = ux * s + uy * c;
    lat = latitude - dy / ppn / 60.0;
    lon = longitude + dx / ppn / (60.0 * cosLatitude);
  }
  // Screen direction of a true bearing: radians clockwise from up.
  float screenAngle(float trueDegrees) const { return trueDegrees * terrain::degree - rot; }
};
MapFrame mapFrame;
inline float mapRangeNm() {
  return float(mapRanges[mapState.range]);
}
#include "GlideMap.h"  // The engine-out glide's layer and profile; its hooks below are marked "Glide:".

// ---- Places ---------------------------------------------------------------------------------
// What can be shown and tapped around the view, gathered now and then, not every frame.
constexpr unsigned placeCapacity = 700;
MapPlace* mapPlaces = nullptr;
unsigned mapPlaceCount = 0;
uint32_t placesAt = 0;
double placesLatitude = 1e9, placesLongitude = 0;
int placesRange = -1;
MapUp placesUp = TrackUp;
// A gathering under way (gatherPlaces). The tables are megabytes of flash that the map's own
// drawing has pushed out of the cache by the time they are wanted again, so going through them
// costs milliseconds however little is done with each entry: a share of them a frame, and the
// map shows the last whole gathering until the next is ready.
struct PlaceScan {
  bool running = false;
  bool whole = false;    // In one go: the map just opened or its range changed, and must be right at once.
  bool opened = false;   // The table's first entry in the band has been found.
  uint8_t table = 0;     // 0 aerodromes, 1 navaids, 2 fixes, 3 all gathered.
  unsigned next = 0, count = 0;
  int rangeNm = 0;
  float band = 0, wide = 0, latitude = 0, longitude = 0;
  int32_t fixSouth = 0, fixNorth = 0;
  MapPlace* found = nullptr;   // As they come: by table.
  MapPlace* ranked = nullptr;  // In order of rank, to become mapPlaces.
};
PlaceScan placeScan;
constexpr int placeSlice = 32 * 1024;  // Bytes of the tables a frame: about a millisecond.

// What is drawn this frame, laid out once so every band of the frame draws the same.
enum MarkKind : uint8_t { AirportMark, VorMark, NdbMark, FixMark, TowerMark };
struct MapMark {
  float x, y, angle;
  uint8_t kind, alpha;
  uint16_t colour;
  bool labelled;
  uint8_t align;
  int16_t labelX, labelY;
  char text[8];
};
constexpr unsigned markCapacity = 320;
MapMark* mapMarks = nullptr;
unsigned mapMarkCount = 0;
struct RouteMark {
  float x, y;
  bool fix, to, labelled;
  uint8_t align;
  int16_t labelX, labelY;
  char ident[8];
};
RouteMark routeMarks[planCapacity + 1];
unsigned routeMarkCount = 0;
struct RunwayQuad {
  float xy[8];
  float ax, ay, bx, by;  // The two ends.
  uint8_t surface;
  bool mine;  // The destination's.
  char a[4], b[4];
  float sideX, sideY;  // Its numbers move out this way when it has a parallel.
};
constexpr unsigned runwayCapacity = 40;
RunwayQuad* mapRunways = nullptr;
unsigned mapRunwayCount = 0;
struct Box {
  int16_t x, y, w, h;
};
constexpr unsigned boxCapacity = 420;
Box* mapBoxes = nullptr;
unsigned mapBoxCount = 0;
// The obstacles that may be worth a mark, by their place in the set. The set holds half a
// million in order of latitude, and the band of it across the continent at the map's latitude
// is thousands long: gone through whole every frame, it cost the panel 6 ms of each. So it is
// gone through a slice a frame, a second or so for the lot, and the frames between place the
// last whole pass: a tower is a second late at the edge of the map and never late where it is.
// A pass keeps a little more than the map shows (a margin round it, and 150 ft below the
// thousand), so what comes onto the map or into reach within the second is already there.
struct TowerScan {
  const terrain::Obstacles* set = nullptr;
  int rangeNm = -1;
  bool ground = false;    // Passed for the ground's rule: the tall ones only.
  uint32_t passedAt = 0;  // The last frame that used it.
  bool whole = false;     // `kept` is a whole pass at this range.
  bool running = false;
  unsigned next = 0;      // The pass in progress: the next of the set to look at.
  float south = 0, north = 0, middle = 0, wide = 0;
  unsigned foundCount = 0, keptCount = 0;
  uint32_t* found = nullptr;
  uint32_t* kept = nullptr;
};
TowerScan towerScan;
constexpr unsigned towerSlice = 2500;  // Of the set a frame: about half a millisecond.
constexpr unsigned towerCapacity = 2000;  // More than the map can mark: what it marks of them changes with height.
bool mapMemory() {
  if (mapPlaces) return true;
  mapPlaces = static_cast<MapPlace*>(terrain::mapMalloc(sizeof(MapPlace) * placeCapacity));
  mapMarks = static_cast<MapMark*>(terrain::mapMalloc(sizeof(MapMark) * markCapacity));
  mapRunways = static_cast<RunwayQuad*>(terrain::mapMalloc(sizeof(RunwayQuad) * runwayCapacity));
  mapBoxes = static_cast<Box*>(terrain::mapMalloc(sizeof(Box) * boxCapacity));
  towerScan.found = static_cast<uint32_t*>(terrain::mapMalloc(sizeof(uint32_t) * towerCapacity));
  towerScan.kept = static_cast<uint32_t*>(terrain::mapMalloc(sizeof(uint32_t) * towerCapacity));
  if (!towerScan.found || !towerScan.kept) towerScan.found = towerScan.kept = nullptr;  // Then every frame passes the lot, as before.
  placeScan.found = static_cast<MapPlace*>(terrain::mapMalloc(sizeof(MapPlace) * placeCapacity));
  placeScan.ranked = static_cast<MapPlace*>(terrain::mapMalloc(sizeof(MapPlace) * placeCapacity));
  if (mapPlaces && mapMarks && mapRunways && mapBoxes && placeScan.found && placeScan.ranked) return true;
  free(mapPlaces);
  free(mapMarks);
  free(mapRunways);
  free(mapBoxes);
  free(placeScan.found);
  free(placeScan.ranked);
  placeScan.found = placeScan.ranked = nullptr;
  mapPlaces = nullptr;
  mapMarks = nullptr;
  mapRunways = nullptr;
  mapBoxes = nullptr;
  return false;
}
inline void copyIdent(char* out, const char* in, size_t size) {
  strncpy(out, in, size - 1);
  out[size - 1] = 0;
}
// The surveyed runways within `nm` of a point, from the card's runways.bin, through `each`.
// In single precision, as everything here that looks through a table is: the P4 does doubles in
// software, and a place is found to a metre without them. The map gathers its places every
// few seconds, and in doubles that one frame took 32 ms longer than the rest.
template <class F>
void runwaysNear(double latitude, double longitude, float nm, F each) {
  const terrain::Runway* r = terrain::runways;
  if (!r || !terrain::runwayCount) return;
  float across = fmaxf(.05f, cosf(float(latitude) * terrain::degree));
  float band = nm / 60 + .05f, wide = band / across;
  float south = float(latitude) - band, north = float(latitude) + band, middle = float(longitude);
  unsigned lo = 0, hi = terrain::runwayCount;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    if (r[mid].latitude[0] < south)
      lo = mid + 1;
    else
      hi = mid;
  }
  for (unsigned i = lo; i < terrain::runwayCount && r[i].latitude[0] <= north; i++) {
    if (r[i].surface == 3) continue;
    float east = r[i].longitude[0] - middle;
    east = east > 180 ? east - 360 : east < -180 ? east + 360 : east;
    if (east > wide || east < -wide) continue;
    // To the runway's middle.
    float along = r[i].longitude[1] - r[i].longitude[0];
    along = along > 180 ? along - 360 : along < -180 ? along + 360 : along;
    float dx = (east + along / 2) * 60 * across, dy = ((r[i].latitude[0] + r[i].latitude[1]) / 2 - float(latitude)) * 60;
    if (dx * dx + dy * dy < nm * nm) each(r[i]);
  }
}
// A runway's length and its true bearing from the first end to the second. Over a mile or two the
// ground is flat to a hundredth of a degree, and a great circle costs a hundred times this.
inline void runwayLine(const terrain::Runway& r, float& nm, float& bearing) {
  float east = r.longitude[1] - r.longitude[0];
  east = east > 180 ? east - 360 : east < -180 ? east + 360 : east;
  float dx = east * 60 * cosf((r.latitude[0] + r.latitude[1]) / 2 * terrain::degree), dy = (r.latitude[1] - r.latitude[0]) * 60;
  nm = sqrtf(dx * dx + dy * dy);
  bearing = atan2f(dx, dy) / terrain::degree;
  if (bearing < 0) bearing += 360;
}
inline float runwayNm(const terrain::Runway& r) {
  float nm, bearing;
  runwayLine(r, nm, bearing);
  return nm;
}
// Which places show at this range: big airports and VORs far out, the rest closer in, fixes
// only very close.
inline bool placeShows(uint8_t kind, uint8_t rank, int rangeNm) {
  if (kind == AirportPlace) return rangeNm <= 10 || (rank >= 1 && rangeNm <= 20) || rank >= 2;
  if (kind == NavaidPlace) return rank >= 2 ? rangeNm <= 40 : rangeNm <= 10;
  return rangeNm <= 2;
}
void gatherPlaces(uint32_t now) {
  const MapFrame& v = mapFrame;
  PlaceScan& s = placeScan;
  float reach = 640 / v.ppn;  // Past the farthest corner of the screen from the anchor.
  bool changed = placesRange != mapState.range || placesUp != mapState.up;
  if (changed || !s.running) {
    if (!changed && now - placesAt < 3000 && roughNm(placesLatitude, placesLongitude, v.latitude, v.longitude) < reach * .12f)
      return;
    placesAt = now;
    placesLatitude = v.latitude;
    placesLongitude = v.longitude;
    placesRange = mapState.range;
    placesUp = mapState.up;
    s.running = true;
    s.whole = changed;
    s.opened = false;
    s.table = 0;
    s.next = s.count = 0;
    s.rangeNm = mapRanges[mapState.range];
    s.band = reach / 60;
    s.wide = reach / (60 * v.cosLatitude);
    s.latitude = float(v.latitude);
    s.longitude = float(v.longitude);
    // The band of latitude as the fixes store theirs (Navigation.h), a count either way to spare.
    s.fixSouth = int32_t((s.latitude - s.band + 90) / 180 * 16777215) - 2;
    s.fixNorth = int32_t((s.latitude + s.band + 90) / 180 * 16777215) + 2;
  }
  int budget = s.whole ? INT32_MAX : placeSlice;
  auto inside = [&](float latitude, float longitude) {
    if (fabsf(latitude - s.latitude) >= s.band) return false;
    float east = longitude - s.longitude;
    east = east > 180 ? east - 360 : east < -180 ? east + 360 : east;
    return fabsf(east) < s.wide;
  };
  auto add = [&](double latitude, double longitude, unsigned index, uint8_t kind, uint8_t rank) -> MapPlace* {
    if (s.count >= placeCapacity) return nullptr;
    MapPlace& p = s.found[s.count++];
    p = MapPlace{latitude, longitude, index, kind, rank, NAN, {}};
    return &p;
  };
  // Each table ends when it runs out, or the room does; a table left with the frame's share
  // spent is taken up again in the next frame.
  if (s.table == 0) {
    // Aerodromes on land, sorted by latitude.
    if (!s.opened) {
      unsigned lo = 0, hi = navdata::airportCount;
      while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (navdata::airports[mid].latitude < s.latitude - s.band)
          lo = mid + 1;
        else
          hi = mid;
      }
      s.next = lo;
      s.opened = true;
    }
    float bandTop = s.latitude + s.band;
    for (; budget > 0 && s.next < navdata::airportCount && navdata::airports[s.next].latitude <= bandTop; s.next++) {
      budget -= int(sizeof(navdata::Airport));
      const navdata::Airport& a = navdata::airports[s.next];
      if ((a.flags & 3) == 3 || !inside(a.latitude, a.longitude)) continue;
      uint8_t rank = (a.flags & 3) >= 1 || (a.flags & 32) ? 2 : a.runwayHundredsFt >= 20 && ((a.flags >> 2) & 3) == 1 ? 1 : 0;
      if (!placeShows(AirportPlace, rank, s.rangeNm)) continue;
      MapPlace* p = add(a.latitude, a.longitude, s.next, AirportPlace, rank);
      if (!p) break;
      copyIdent(p->ident, a.ident, sizeof(p->ident));
      // Its symbol's runway: the longest surveyed one, else the database's, by its number.
      float longest = 0;
      if (s.rangeNm <= 20)
        runwaysNear(a.latitude, a.longitude, 1, [&](const terrain::Runway& r) {
          float nm, bearing;
          runwayLine(r, nm, bearing);
          if (nm > longest) {
            longest = nm;
            p->runway = bearing;
          }
        });
      if (!isfinite(p->runway) && (a.runway & 63)) p->runway = (a.runway & 63) * 10 + (north.magnetic ? north.variation : 0);
    }
    if (budget > 0) {
      s.table = 1;
      s.next = 0;
    }
  }
  if (s.table == 1) {
    for (; budget > 0 && s.next < navdata::navaidCount; s.next++) {
      budget -= int(sizeof(navdata::Navaid));
      const navdata::Navaid& n = navdata::navaids[s.next];
      if (n.kind > 3) continue;
      uint8_t rank = n.kind == 0 ? 0 : 2;
      if (!placeShows(NavaidPlace, rank, s.rangeNm) || !inside(n.latitude, n.longitude)) continue;
      MapPlace* p = add(n.latitude, n.longitude, s.next, NavaidPlace, rank);
      if (!p) break;
      copyIdent(p->ident, n.ident, sizeof(p->ident));
    }
    if (budget > 0) {
      s.table = placeShows(FixPlace, 0, s.rangeNm) ? 2 : 3;
      s.next = 0;
    }
  }
  if (s.table == 2) {
    for (; budget > 0 && s.next < navdata::fixCount; s.next++) {
      budget -= int(sizeof(navdata::Fix));
      const navdata::Fix& f = navdata::fixes[s.next];
      // Its latitude as stored, in whole numbers, before anything is worked out for it: there
      // are 67,000.
      int32_t stored = f.latitude[0] | f.latitude[1] << 8 | f.latitude[2] << 16;
      if (stored < s.fixSouth || stored > s.fixNorth) continue;
      double latitude = fixLatitude(f), longitude = fixLongitude(f);
      if (!inside(float(latitude), float(longitude))) continue;
      MapPlace* p = add(latitude, longitude, s.next, FixPlace, 0);
      if (!p) break;
      memcpy(p->ident, f.ident, 5);
      p->ident[5] = 0;
    }
    if (budget > 0) s.table = 3;
  }
  if (s.table < 3) return;
  // Highest rank first, so labels go to the places that matter when there is not room for all;
  // within a rank as they were found: aerodromes, navaids, fixes.
  unsigned count = 0;
  for (int rank = 2; rank >= 0; rank--)
    for (unsigned i = 0; i < s.count; i++)
      if (s.found[i].rank == rank) s.ranked[count++] = s.found[i];
  std::swap(mapPlaces, s.ranked);
  mapPlaceCount = count;
  s.running = false;
}

// ---- Smoothing and the view -----------------------------------------------------------------
// The range that holds both the aircraft and the destination, for the destination view.
int destinationRange() {
  if (!leg.active || !shown.place) return 3;
  float nm = roughNm(shown.placeLatitude, shown.placeLongitude, leg.to.latitude, leg.to.longitude);
  int r = 0;
  while (r < mapRangeCount - 1 && mapRanges[r] < nm * 1.1f + .3f) r++;
  return r;
}
MapPlace placeOfWaypoint(const Waypoint& w);
void setMapUp(int up) {
  MapState& m = mapState;
  m.up = MapUp(constrain(up, 0, int(DestinationUp)));
  if (m.up == DestinationUp && !leg.active) m.up = NorthUp;
  m.panned = false;
  m.panEast = m.panNorth = 0;
  if (m.up == DestinationUp) {
    m.range = destinationRange();
    copyIdent(m.destination, leg.to.ident, sizeof(m.destination));
    m.selection = placeOfWaypoint(leg.to);
    m.selectionWaypoint = leg.to;
    m.selected = true;
  } else if (m.selected && leg.active && !strcmp(m.selection.ident, leg.to.ident))
    m.selected = false;
}
// The map or the profile, at once: one page for the other, as avionics do.
void placeProfile() {
  MapState& m = mapState;
  m.profileShown = m.profileEased = m.profileOpen ? 1 : 0;
  profileBox = m.profileOpen ? sideBox : sideShut;
}
void openMap() {
  MapState& m = mapState;
  page = MapPage;
  editor.open = NoEditor;
  m.selected = false;
  closeAirspaceSheet();
  m.panned = false;
  m.panEast = m.panNorth = 0;
  m.track = NAN;
  m.steppedAt = 0;
  m.scaled = false;
  m.windSeen = false;
  m.vsFpm = shown.vs ? shown.vsFpm : 0;
  placeProfile();
  if (m.up == DestinationUp) setMapUp(DestinationUp);
  mapMemory();
}
void closeMap() {
  page = Instrument;
}
// Where the view is this frame: its centre, its scale and which way is up.
void placeView() {
  const Shown& s = shown;
  MapState& m = mapState;
  MapFrame& v = mapFrame;
  v.own = s.place;
  v.ownLatitude = s.placeLatitude;
  v.ownLongitude = s.placeLongitude;
  v.ownHeading = trueHeadingOf(s);
  v.ownKt = s.course && isfinite(s.courseKt) ? s.courseKt : 0;
  if (m.up == DestinationUp && !leg.active) m.up = NorthUp;
  // Without a position there is nothing to be around but the destination.
  if (!v.own && leg.active && m.up != DestinationUp) setMapUp(DestinationUp);
  if (m.up == DestinationUp && strcmp(m.destination, leg.to.ident)) setMapUp(DestinationUp);
  v.ox = m.up == DestinationUp ? 276 : 400;
  v.oy = m.up == TrackUp ? 386 : 240;
  v.ring = m.up == TrackUp ? 212 : 124;
  v.ppn = v.ring / mapRangeNm();
  float up = m.up == TrackUp && isfinite(m.track) ? m.track : 0;
  v.rot = up * terrain::degree;
  v.c = cosf(v.rot);
  v.s = sinf(v.rot);
  if (m.up == DestinationUp) {
    v.latitude = leg.to.latitude;
    v.longitude = leg.to.longitude;
  } else {
    v.latitude = v.ownLatitude;
    v.longitude = v.ownLongitude;
  }
  v.cosLatitude = float(fmax(.05, cos(v.latitude * double(terrain::degree))));
  if (m.panned) {
    v.latitude += m.panNorth / 60.0;
    v.longitude += m.panEast / (60.0 * v.cosLatitude);
  }
}

// ---- The profile ----------------------------------------------------------------------------
// Where the path goes: toward the director's altitude at its rate, then level; otherwise where
// the present climb or descent is taking the aircraft. At a groundspeed and a smoothed climb, so
// that the heads-up off the map (AirspaceMap.h) draws the same path from its own.
// The director flies an approach's glidepath down to its runway.
inline bool onGlidepath() {
  const approach::Procedure& pr = flown.flyer.procedure;
  return director.on && director.vertical == FlightDirector::Glidepath && approachFlown() && flown.guide.valid &&
         isfinite(flown.guide.thresholdNm) && pr.pathAngle > 0 && isfinite(pr.thresholdCrossFt);
}
// Where the path ends: at the threshold on a glidepath, where the landing is. Nothing is asked of the
// ground past it.
inline float pathEndNm() {
  return onGlidepath() ? fmaxf(0, flown.guide.thresholdNm) : INFINITY;
}
float pathFtAt(float nm, float groundKt, float vsFpm) {
  if (glideProfiled()) return glidePathFt(nm);  // Glide: the path is the glide to the field.
  const Shown& s = shown;
  float gs = fmaxf(groundKt, 40), perNm = 60 / gs;
  // On a glidepath the path is the glidepath, down to the threshold, not a climb to the altitude set
  // for the missed approach: on Paine's ILS it showed a climb to 3,000 ft at 6 NM.
  if (onGlidepath()) {
    const approach::Procedure& pr = flown.flyer.procedure;
    float slope = 6076 * tanf(pr.pathAngle * terrain::degree);
    return pr.thresholdCrossFt + (flown.guide.thresholdNm - fminf(nm, pathEndNm())) * slope;
  }
  if (director.verticalSet()) {
    float toGo = director.selectedAltitude - s.altFt;
    float rate = director.selectedRate;
    if (director.levelChange) rate = vsFpm * toGo > 0 && fabsf(vsFpm) > 300 ? fabsf(vsFpm) : 500;
    float climb = fminf(fabsf(toGo), fmaxf(rate, 100) * perNm * nm);
    return s.altFt + copysignf(climb, toGo);
  }
  // Hand flown, held level in light turbulence the rate wanders 200 fpm either way, and five minutes of that
  // is 1,000 ft: flown level under Seattle's 3,000 ft shelf, the heads-up swapped between the shelf
  // ("Climbing into") and the zone ahead every few seconds. Under 300 fpm the path is level.
  return s.altFt + (fabsf(vsFpm) < 300 ? 0 : vsFpm * perNm * nm);
}
float pathFt(float nm) {
  return pathFtAt(nm, mapFrame.ownKt, mapState.vsFpm);
}
// The profile runs along the leg while the director follows it closely, else along the track.
inline bool alongLeg(float track) {
  return director.on && director.lateral == FlightDirector::Nav && navNow.valid && isfinite(track) &&
         fabsf(navNow.crossTrackNm) < 1 && fabsf(remainderf(track - navNow.desiredTrack, 360)) < 30;
}
// The VFR cruising altitude for a magnetic track at or above `atLeast`: odd thousands and a half
// going east, even going west. 0 when there is none below 17,500.
int vfrAltitude(float trueTrack, float atLeast) {
  bool east = north.shown(trueTrack) < 180;
  for (int t = 1000; t <= 17000; t += 1000)
    if (((t / 1000) % 2 == 1) == east && t + 500 >= atLeast) return t + 500;
  return 0;
}
inline long askedOf() {
  return director.verticalSet() ? long(director.selectedAltitude) * 8192 + director.selectedRate / 50 * 2 + director.levelChange : -1;
}
// Settled once a frame: the grade of the clearance, the ground in question, the report when it
// is passed, and the profile's scale.
void gradeProfile(uint32_t now, float dt) {
  const Shown& s = shown;
  MapState& m = mapState;
  const terrain::MapProfile* p = terrain::profile;
  // On the ground, no clearance is asked: the path is level along the runway, and every hill is "above
  // it".
  bool usable = p && s.alt && mapFrame.own && now - p->at < 3000 && airGroundState.state != AirGround::Ground;
  float top = -1;
  bool found = false;
  float worstC = 0, worstD = 0, worstFt = 0;
  bool worstTower = false;
  if (usable) {
    auto consider = [&](float d, float ft, bool tower) {
      if (d < .3f || d > pathEndNm()) return;
      float c = pathFt(d) - ft;
      if (!found || c < worstC) {
        found = true;
        worstC = c;
        worstD = d;
        worstFt = ft;
        worstTower = tower;
      }
    };
    for (int i = 0; i < terrain::profilePoints; i++) {
      float d = p->rangeNm * i / (terrain::profilePoints - 1);
      consider(d, p->groundFt[i], false);
      top = fmaxf(top, p->groundFt[i]);
    }
    for (int i = 0; i < p->towerCount; i++) {
      consider(p->tower[i].along, p->tower[i].topFt, true);
      top = fmaxf(top, p->tower[i].topFt);
    }
    if (glideProfiled()) found = false;  // Glide: it says its own height to spare; no second opinion.
  }
  // Grades at 0, 500 and 1,000 ft of clearance. Getting better than the grade shown takes 100 ft
  // more, so a clearance hovering on a line holds its grade.
  Clearance wish = Unasked;
  if (found) {
    static const float limit[3] = {0, 500, 1000};
    int g = 0;
    while (g < 3 && worstC >= limit[g] + (g >= int(m.state) ? 100 : 0)) g++;
    wish = Clearance(g);
    // A glidepath comes down to the runway by design: the only question is whether it meets the ground
    // first.
    if (onGlidepath()) wish = worstC < 0 ? Below : Unasked;
  }
  long asked = askedOf();
  if (asked != m.asked) {  // The pilot changed something: answered at once.
    m.asked = asked;
    m.state = m.wish = wish;
  } else if (wish == m.state)
    m.wish = wish;
  else {
    if (m.wish != wish) {
      m.wish = wish;
      m.wishSince = now;
    }
    if (now - m.wishSince >= 1200) m.state = wish;
  }
  if (found && m.state != Unasked) {
    m.worstKnown = true;
    m.worstAlong = worstD;
    m.worstFt = worstFt;
    m.worstClearance = worstC;
    m.worstTower = worstTower;
  }
  // The ground in question is remembered, and reported once it has been passed.
  if (found && (m.state == Below || m.state == Tight)) {
    float ub = sinf(p->bearing * terrain::degree), vb = cosf(p->bearing * terrain::degree);
    m.peakKnown = true;
    m.peakLatitude = p->latitude + vb * worstD / 60.0;
    m.peakLongitude = p->longitude + ub * worstD / (60.0 * fmax(.05, cos(p->latitude * double(terrain::degree))));
    m.peakFt = worstFt;
  }
  if (m.peakKnown && mapFrame.own && isfinite(m.track)) {
    DirectLeg to = directLeg(mapFrame.ownLatitude, mapFrame.ownLongitude, m.peakLatitude, m.peakLongitude);
    float along = float(to.nauticalMiles) * cosf((float(to.trueBearing) - m.track) * terrain::degree);
    if (along < 0) {
      float by = s.altFt - m.peakFt;
      if (s.alt && by > 0) {
        m.reportAt = now ? now : 1;
        m.reportFt = lroundf(by / 10) * 10;
        if (soundLevel) playChime();
      }
      m.peakKnown = false;
    } else if (along > mapRangeNm() * 1.5f)
      m.peakKnown = false;
  }
  m.fade = fmaxf(0, fminf(1, m.fade + (m.state != Unasked ? dt : -dt) / .4f));
  // The one thing to do about it: the cruising altitude that clears it by 1,000 ft, or once that
  // is set and the path only just makes it, a steeper climb.
  m.pick = NoPick;
  // On a glidepath there is no altitude to pick: the answer to ground on the path is the missed approach.
  if (m.worstKnown && (m.state == Below || m.state == Tight) && isfinite(m.track) && !onGlidepath()) {
    int to = vfrAltitude(m.track, m.worstFt + 1000);
    bool set = director.verticalSet() && to && director.selectedAltitude >= to;
    bool steeper = set && (director.levelChange || director.selectedRate < 1000);
    if (to && !set) {
      m.pick = PickAltitude;
      m.pickAltitude = to;
    } else if (steeper)
      m.pick = PickRate;
  }
  // The scale spends its height where it matters: from 1,500 ft under the lowest of the
  // aircraft, its target and the highest ground, to 700 ft over the highest. Eased, not jumped.
  if (s.alt) {
    float target = glideProfiled() ? glideProfileFloorFt() : director.verticalSet() ? float(director.selectedAltitude) : s.altFt;  // Glide: down to the field.
    float highest = fmaxf(fmaxf(s.altFt, top), fmaxf(target, pathFt(mapRangeNm())));
    highest = fmaxf(highest, airspaceFloorAbove(fmaxf(s.altFt, target)) + 300);  // Airspace: a shelf just overhead.
    float hi = ceilf((highest + 700) / 500) * 500;
    float lowest = fminf(fminf(s.altFt, target), top >= 0 ? top : s.altFt);
    float lo = fmaxf(0, fminf(floorf((lowest - 1500) / 500) * 500, hi - 3000));
    float k = m.scaled ? fminf(1, dt / .8f) : 1;
    m.lo += (lo - m.lo) * k;
    m.hi += (hi - m.hi) * k;
    m.scaled = true;
  }
}

// What the clearance in question is, in words, and the pick, for the header and the chip.
inline const char* clearanceWords() {
  const MapState& m = mapState;
  const char* what = m.worstTower ? "Tower" : "Terrain";
  long ft = lroundf(m.worstFt / 10) * 10;
  return m.state == Below ? fmt("%s %s ft in %.1f NM " DOT " above your path", what, thousands(ft), m.worstAlong)
                          : fmt("Clears %s %s ft by %s ft", m.worstTower ? "tower" : "terrain", thousands(ft),
                                thousands(lroundf(fmaxf(0, m.worstClearance) / 10) * 10));
}
inline const char* pickWords() {
  const MapState& m = mapState;
  return m.pick == PickAltitude ? fmt("Climb to %s", thousands(m.pickAltitude)) : m.pick == PickRate ? "Climb at 1,000 fpm" : nullptr;
}
inline bool clearanceReported() {
  const MapState& m = mapState;
  return m.reportAt && frameNow - m.reportAt < 5000 && m.state != Below && m.state != Tight;
}
// The chip at the foot of the map while the profile is shut: a caution and its pick, or the
// all-clear. Where it is, and how strongly it shows; 0 when it does not.
struct ProfileChip {
  float alpha;
  bool caution;
  bool airspace;  // Airspace: the heads-up has it.
  bool glide;     // Glide: the field and the height to spare.
  int x, y, w, wordsW, pickW;
};
ProfileChip chipNow{};  // This frame's, worked out once in prepareMap.
ProfileChip profileChip() {
  const MapState& m = mapState;
  ProfileChip c{};
  float shut = 1 - m.profileEased;
  if (shut <= 0 || !mapFrame.own) return c;
  c.y = mapBottom - 46;
  if (m.worstKnown && m.fade > 0 && (m.state == Below || m.state == Tight)) {
    c.caution = true;
    c.alpha = m.fade * shut;
    c.wordsW = textWidth(b13, clearanceWords());
    const char* pick = pickWords();
    c.pickW = pick ? textWidth(b13s, pick) + 26 : 0;
    c.w = 14 + c.wordsW + (pick ? 12 + c.pickW : 0) + 40;
  } else if (glideProfiled()) {  // Glide: what the profile's header says, while the map is shown.
    bool reaches;
    c.glide = true;
    c.alpha = shut;
    c.wordsW = textWidth(b13, glideWords(reaches));
    c.w = 14 + c.wordsW + 40;
  } else if (clearanceReported()) {
    uint32_t age = frameNow - m.reportAt;
    c.alpha = fmaxf(0, fminf(1, fminf(age / 300.f, (5000 - age) / 600.f))) * shut;
    c.wordsW = textWidth(b13, fmt("Cleared by %s ft", thousands(m.reportFt)));
    c.w = 40 + c.wordsW + 14;
  } else
    airspaceChip(c);  // Airspace: the heads-up, when the terrain has nothing to say.
  c.x = CX - c.w / 2;
  return c;
}
inline bool windShown() {
  const MapState& m = mapState;
  float windKt = sqrtf(m.windEast * m.windEast + m.windNorth * m.windNorth);
  return m.windSeen && windKt >= 3 && !m.selected && !airspaceSheetOpen();
}

// ---- Layout ---------------------------------------------------------------------------------
inline bool underKeys(float x, float y) {
  const MapState& m = mapState;
  return (x < 66 && y < profileBox.y) || (x < upKeyW + 6 && y < keysRowBottom) || (x > viewKeyX - 6 && y < keysRowBottom) ||
         (m.panned && x > recentreX - 6 && x < recentreX + recentreW + 6 && y < keysRowBottom) ||
         ((m.selected || airspaceSheetOpen()) && x > sheetX - 6 && y < sheetY + sheetH + 6);
}
inline bool onMap(float x, float y, float margin = 0) {
  return x > -margin && x < W + margin && y > -margin && y < profileBox.y + margin && !underKeys(x, y);
}
inline void reserve(int x, int y, int w, int h) {
  if (mapBoxCount < boxCapacity) mapBoxes[mapBoxCount++] = {int16_t(x), int16_t(y), int16_t(w), int16_t(h)};
}
// True, and kept, when the box overlaps nothing placed before it.
bool freeBox(int x, int y, int w, int h) {
  if (x < 2 || x + w > W - 2 || y < 0 || y + h > profileBox.y) return false;  // Whole, above the profile.
  for (unsigned i = 0; i < mapBoxCount; i++) {
    const Box& b = mapBoxes[i];
    if (x < b.x + b.w && x + w > b.x && y < b.y + b.h && y + h > b.y) return false;
  }
  reserve(x, y, w, h);
  return true;
}
// A label beside a symbol: to its right, else its left, else none.
bool placeLabel(const char* s, const Font& f, float x, float y, int gap, int16_t& lx, int16_t& ly, uint8_t& align) {
  int w = textWidth(f, s, .4f) + 2, h = f.size + 2;
  int top = int(y) - h / 2;
  if (freeBox(int(x) + gap, top, w, h)) {
    lx = int16_t(x + gap);
    align = Left;
  } else if (freeBox(int(x) - gap - w, top, w, h)) {
    lx = int16_t(x - gap);
    align = Right;
  } else
    return false;
  ly = int16_t(y + (f.cap + 1) / 2);
  return true;
}
inline bool isDestinationRunway(const terrain::Runway& r) {
  if (!leg.active || leg.to.kind != AirportPoint) return false;
  double midLatitude = (double(r.latitude[0]) + r.latitude[1]) / 2;
  double midLongitude = r.longitude[0] + terrain::wrap(double(r.longitude[1]) - r.longitude[0]) / 2;
  return roughNm(leg.to.latitude, leg.to.longitude, midLatitude, midLongitude) < 1.5f;
}
// Everything with a label, placed once a frame: the route's labels first, then the obstacles
// that matter, then the places by rank. A label that would overlap another is left off.
// The map's parts are timed into perfParts 0 to 14, for the PANEL MAPX line.
void layoutMap() {
  const MapState& m = mapState;
  const MapFrame& v = mapFrame;
  int rangeNm = mapRanges[m.range];
  mapBoxCount = mapMarkCount = mapRunwayCount = routeMarkCount = 0;
  reserve(0, 0, 66, profileBox.y);
  if (windShown()) reserve(728, keysRowBottom, 72, 66);
  {
    const ProfileChip& c = chipNow;
    if (c.alpha > 0) reserve(c.x - 6, c.y - 6, c.w + 12, 46);
  }
  reserve(0, 0, upKeyW + 6, keysRowBottom);
  reserve(viewKeyX - 6, 0, W - viewKeyX + 6, keysRowBottom);
  if (m.up == TrackUp) reserve(350, 0, 100, 32);
  if (m.panned) reserve(recentreX - 6, 0, recentreW + 12, keysRowBottom);
  if (m.selected || airspaceSheetOpen()) reserve(sheetX - 6, 0, W - sheetX + 6, sheetY + sheetH + 30);
  if (v.own) {  // The aircraft, and the first of its track line.
    float ax, ay;
    v.at(v.ownLatitude, v.ownLongitude, ax, ay);
    reserve(int(ax) - 15, int(ay) - 16, 30, 32);
  }
  // Runways to scale up close, and the destination's, whose area keeps labels off it.
  float reach = 640 / v.ppn;
  uint32_t perfT = micros();
  runwaysNear(v.latitude, v.longitude, rangeNm <= 10 ? reach : 0, [&](const terrain::Runway& r) {
    if (mapRunwayCount >= runwayCapacity) return;
    RunwayQuad& q = mapRunways[mapRunwayCount];
    v.at(r.latitude[0], r.longitude[0], q.ax, q.ay);
    v.at(r.latitude[1], r.longitude[1], q.bx, q.by);
    float dx = q.bx - q.ax, dy = q.by - q.ay, length = sqrtf(dx * dx + dy * dy);
    if (length < 3 || !onMap(q.ax, q.ay, 40)) return;
    q.mine = isDestinationRunway(r);
    float half = fmaxf(q.mine ? 1.8f : 1.1f, (r.widthFt ? r.widthFt : 75) / 6076.f * v.ppn / 2);
    float nx = -dy / length * half, ny = dx / length * half;
    float xy[8] = {q.ax + nx, q.ay + ny, q.bx + nx, q.by + ny, q.bx - nx, q.by - ny, q.ax - nx, q.ay - ny};
    memcpy(q.xy, xy, sizeof(xy));
    q.surface = r.surface;
    copyIdent(q.a, r.ident[0], sizeof(q.a));
    copyIdent(q.b, r.ident[1], sizeof(q.b));
    q.sideX = q.sideY = 0;
    mapRunwayCount++;
  });
  int mine = 0;
  for (unsigned i = 0; i < mapRunwayCount; i++) mine += mapRunways[i].mine;
  float fieldX = 0, fieldY = 0;
  if (leg.active) v.at(leg.to.latitude, leg.to.longitude, fieldX, fieldY);
  for (unsigned i = 0; i < mapRunwayCount; i++) {
    RunwayQuad& q = mapRunways[i];
    if (!q.mine) continue;
    reserve(int(fminf(q.ax, q.bx)) - 16, int(fminf(q.ay, q.by)) - 16, int(fabsf(q.bx - q.ax)) + 32, int(fabsf(q.by - q.ay)) + 32);
    // Parallel runways: each one's numbers go to its outer side.
    float dx = q.bx - q.ax, dy = q.by - q.ay, length = sqrtf(dx * dx + dy * dy);
    float ux = dx / length, uy = dy / length, mx = (q.ax + q.bx) / 2 - fieldX, my = (q.ay + q.by) / 2 - fieldY;
    float across = mx * uy - my * ux;
    if (mine > 1 && fabsf(across) > 1.5f) {
      float side = across < 0 ? 9 : -9;
      q.sideX = -uy * side;
      q.sideY = ux * side;
    }
  }
  // The route's waypoints.
  auto routeMark = [&](const Waypoint& w, bool to) {
    if (routeMarkCount >= planCapacity + 1) return;
    RouteMark& r = routeMarks[routeMarkCount];
    v.at(w.latitude, w.longitude, r.x, r.y);
    if (!onMap(r.x, r.y, 10)) return;
    r.fix = w.kind == FixPoint || w.kind == UserPoint;
    r.to = to;
    copyIdent(r.ident, w.ident, sizeof(r.ident));
    const Font& f = to ? k17 : b12;
    r.labelled = placeLabel(r.ident, f, r.x, r.y, 10, r.labelX, r.labelY, r.align);
    if (!r.labelled) {  // Under it, or over it near the bottom.
      r.labelX = int16_t(r.x);
      r.labelY = int16_t(r.y + (r.y < profileBox.y - 60 ? 26 : -18));
      r.align = Centre;
      r.labelled = true;
    }
    routeMarkCount++;
  };
  bool toInPlan = false;
  for (int i = 0; i < plan.count; i++) {
    bool to = leg.active && leg.planIndex == i;
    toInPlan = toInPlan || to;
    routeMark(plan.points[i], to);
  }
  if (leg.active && !toInPlan) routeMark(leg.to, true);
  perfParts.part[11] += micros() - perfT;
  perfT = micros();
  // Obstacles: those within 1,000 ft below the aircraft or above it at any range; tall ones up close.
  // On the ground, as the ground picture (prepareMap), there is no altitude to measure them from: every
  // tower stood above a car at 280 ft and all of them were red, 950 at 20 NM by the QEW, the map's layout
  // doubled (road test). There the ones 300 ft tall or more are shown, grey.
  bool onGround = airGroundState.state == AirGround::Ground;
  float altFt = shown.alt && !onGround ? shown.altFt : NAN;
  const terrain::Obstacles* set = __atomic_load_n(&terrain::obstacleSet, __ATOMIC_ACQUIRE);
  unsigned firstTower = mapMarkCount;
  if (set && set->count && (isfinite(altFt) || onGround)) {
    TowerScan& t = towerScan;
    // One of the set onto the map, if it is worth a mark from here and now.
    auto mark = [&](const terrain::Obstacle& o) {
      float topFt = o.top & 0x7fff, heightFt = o.height & 0xfff;
      bool near = !onGround && topFt >= altFt - 1000, warn = !onGround && topFt >= altFt - 100;
      if (!near && !((onGround || rangeNm <= 5) && heightFt >= 300)) return;
      float x, y;
      v.at(o.latitude, o.longitude, x, y);
      if (!onMap(x, y, 8) || mapMarkCount >= markCapacity) return;
      MapMark& k = mapMarks[mapMarkCount++];
      // The top rides in the angle a tower has no use for, to rank them below.
      k = MapMark{x, y, topFt, TowerMark, uint8_t(near ? 32 : 19), warn ? danger : near ? amber : towerGrey, false, Left, 0, 0, {}};
      if (near) copyIdent(k.text, thousands(lroundf(topFt)), sizeof(k.text));
    };
    // A pass of the set, or as much of one as `most` allows. In single precision: it passes
    // thousands, and the P4 does doubles in software.
    auto pass = [&](unsigned most) {
      if (!t.running) {
        float band = fminf(reach, 60) / 60;
        t.wide = band / v.cosLatitude;
        t.south = float(v.latitude) - band;
        t.north = float(v.latitude) + band;
        t.middle = float(v.longitude);
        unsigned lo = 0, hi = set->count;
        while (lo < hi) {
          unsigned mid = (lo + hi) / 2;
          if (set->data[mid].latitude < t.south)
            lo = mid + 1;
          else
            hi = mid;
        }
        t.next = lo;
        t.foundCount = 0;
        t.running = true;
      }
      unsigned end = most < set->count - t.next ? t.next + most : set->count;
      unsigned i = t.next;
      for (; i < end && set->data[i].latitude <= t.north && t.foundCount < towerCapacity; i++) {
        const terrain::Obstacle& o = set->data[i];
        float east = o.longitude - t.middle;  // The band spans the continent.
        east = east > 180 ? east - 360 : east < -180 ? east + 360 : east;
        if (east > t.wide || east < -t.wide) continue;
        float topFt = o.top & 0x7fff, heightFt = o.height & 0xfff;
        if (onGround ? heightFt < 300 : topFt < altFt - 1150 && !(rangeNm <= 5 && heightFt >= 300)) continue;
        float x, y;
        v.at(o.latitude, o.longitude, x, y);
        if (x < -60 || x > W + 60 || y < -60 || y > H + 60) continue;
        t.found[t.foundCount++] = i;
      }
      t.next = i;
      if (i < end || i >= set->count || t.foundCount >= towerCapacity) {  // Past the band, the set or the room: done.
        uint32_t* swap = t.kept;
        t.kept = t.found;
        t.found = swap;
        t.keptCount = t.foundCount;
        t.whole = true;
        t.running = false;
      }
    };
    if (!t.kept) {
      // No memory for the list: every frame passes the lot.
      unsigned lo = 0, hi = set->count;
      float band = fminf(reach, 60) / 60, wide = band / v.cosLatitude;
      float south = float(v.latitude) - band, north = float(v.latitude) + band, middle = float(v.longitude);
      while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (set->data[mid].latitude < south)
          lo = mid + 1;
        else
          hi = mid;
      }
      for (unsigned i = lo; i < set->count && set->data[i].latitude <= north && mapMarkCount < markCapacity; i++) {
        float east = set->data[i].longitude - middle;
        east = east > 180 ? east - 360 : east < -180 ? east + 360 : east;
        if (east <= wide && east >= -wide) mark(set->data[i]);
      }
    } else {
      // A new set, another range, or the map just opened: a whole pass now, so what is shown is
      // true of this map from its first frame. Otherwise a slice.
      if (t.set != set || t.rangeNm != rangeNm || t.ground != onGround || frameNow - t.passedAt > 1500) {
        t.set = set;
        t.rangeNm = rangeNm;
        t.ground = onGround;
        t.whole = t.running = false;
      }
      t.passedAt = frameNow;
      pass(t.whole ? towerSlice : set->count);
      for (unsigned i = 0; i < t.keptCount; i++) mark(set->data[t.kept[i]]);
    }
  }
  // A city's towers stand in crowds: each crowd shows as its tallest, labelled if it fits.
  for (unsigned i = firstTower + 1; i < mapMarkCount; i++) {
    MapMark k = mapMarks[i];
    unsigned j = i;
    for (; j > firstTower && mapMarks[j - 1].angle < k.angle; j--) mapMarks[j] = mapMarks[j - 1];
    mapMarks[j] = k;
  }
  unsigned towersKept = firstTower;
  for (unsigned i = firstTower; i < mapMarkCount; i++) {
    MapMark k = mapMarks[i];
    bool crowded = false;
    for (unsigned j = firstTower; j < towersKept && !crowded; j++) {
      float dx = k.x - mapMarks[j].x, dy = k.y - mapMarks[j].y;
      crowded = dx * dx + dy * dy < 28 * 28;
    }
    if (crowded) continue;
    if (k.text[0]) k.labelled = placeLabel(k.text, b12, k.x, k.y - 2, 8, k.labelX, k.labelY, k.align);
    mapMarks[towersKept++] = k;
  }
  mapMarkCount = towersKept;
  perfParts.part[12] += micros() - perfT;
  PerfTimer perfPlaces{13};
  // Places, quietly, the route's own left to the route.
  for (unsigned i = 0; i < mapPlaceCount && mapMarkCount < markCapacity; i++) {
    const MapPlace& p = mapPlaces[i];
    bool routed = leg.active && !strcmp(p.ident, leg.to.ident);
    for (int j = 0; j < plan.count && !routed; j++) routed = !strcmp(p.ident, plan.points[j].ident);
    if (routed || !placeShows(p.kind, p.rank, rangeNm)) continue;
    float x, y;
    v.at(p.latitude, p.longitude, x, y);
    if (!onMap(x, y)) continue;
    MapMark& k = mapMarks[mapMarkCount];
    k = MapMark{x, y, 0, AirportMark, 20, ink, false, Left, 0, 0, {}};
    copyIdent(k.text, p.ident, sizeof(k.text));
    if (p.kind == AirportPlace) {
      k.colour = glideMarkInk(p.index);  // Glide: green when the glide reaches it.
      bool towered = navdata::airports[p.index].flags & 32;
      k.alpha = towered ? 29 : 20;
      k.angle = isfinite(p.runway) ? v.screenAngle(p.runway) : NAN;
      if (rangeNm <= 20 || p.rank >= 2) k.labelled = placeLabel(k.text, b12, x + 2, y, 8, k.labelX, k.labelY, k.align);
    } else if (p.kind == NavaidPlace) {
      k.kind = navdata::navaids[p.index].kind == 0 ? NdbMark : VorMark;
      k.colour = dim;
      k.alpha = 22;
      if (rangeNm <= 20) k.labelled = placeLabel(k.text, b12, x + 2, y, 8, k.labelX, k.labelY, k.align);
    } else {
      // A fix shows only where its name fits.
      k.kind = FixMark;
      k.colour = dim;
      k.alpha = 18;
      k.labelled = placeLabel(k.text, b12, x, y, 7, k.labelX, k.labelY, k.align);
      if (!k.labelled) continue;
    }
    mapMarkCount++;
  }
}

// ---- Once a frame ---------------------------------------------------------------------------
void prepareMap(uint32_t now) {
  const Shown& s = shown;
  MapState& m = mapState;
  float dt = m.steppedAt ? fminf(.5f, (now - m.steppedAt) * .001f) : 0;
  m.steppedAt = now;
  placeProfile();
  terrain::acquireMap();
  // The track the map turns with, and the climb the path follows, smoothed.
  float heading = trueHeadingOf(s);
  float track = s.course ? s.courseTrue : heading;
  if (isfinite(track))
    m.track = isfinite(m.track) ? fmodf(m.track + remainderf(track - m.track, 360) * fminf(1, dt / .8f) + 360, 360) : track;
  m.vsFpm += ((s.vs ? s.vsFpm : 0) - m.vsFpm) * fminf(1, dt / 2);
  // The wind: the one the glide works with (Position.h), so the map, the flight display and
  // Emergency never give two.
  m.windSeen = positionKeeper.flying && positionKeeper.windKnown();  // Measured only in flight (drawWind).
  m.windEast = positionKeeper.windEastKt;
  m.windNorth = positionKeeper.windNorthKt;
  if (!mapMemory()) return;
  placeView();
  const MapFrame& v = mapFrame;
  // The picture of the ground: centred on the aircraft in track-up, and on the middle of the
  // map otherwise. A new one when the map has moved 48 pixels, changed scale or the altitude has
  // changed by 50 ft, though not before the last one asked for is done, unless that is slow.
  {
    double latitude, longitude;
    if (m.up == TrackUp)
      v.world(v.ox, v.oy, latitude, longitude);
    else
      v.world(400, 205, latitude, longitude);
    // On the ground there is no path yet to judge the ground against: lined up at Boeing Field
    // every hill around was amber. The relief alone until the wheels leave.
    float altFt = s.alt && airGroundState.state != AirGround::Ground ? s.altFt : NAN;
    bool rescaled = v.ppn != m.askPpn;
    float movedPx = roughNm(latitude, longitude, m.askLatitude, m.askLongitude) * v.ppn;
    bool climbed = isfinite(altFt) != isfinite(m.askAltitudeFt) || fabsf(altFt - m.askAltitudeFt) >= 50;
    const terrain::MapPicture* p = terrain::picture;
    bool idle = (p && p->serial == m.serial) || now - m.askedAt > 2500;
    if (!m.serial || rescaled || (idle && (movedPx > 48 || climbed))) {
      m.serial++;
      m.askedAt = now;
      m.askLatitude = latitude;
      m.askLongitude = longitude;
      m.askPpn = v.ppn;
      m.askAltitudeFt = altFt;
    }
    terrain::MapAsk& a = terrain::mapAsk;
    a.want = true;
    a.serial = m.serial;
    a.latitude = m.askLatitude;
    a.longitude = m.askLongitude;
    a.ppn = m.askPpn;
    a.altitudeFt = m.askAltitudeFt;
    // The profile: along the leg while the director follows it closely, else along the track.
    m.profileAlong = alongLeg(m.track);
    float bearing = m.profileAlong ? navNow.desiredTrack : m.track;
    a.profile = v.own && isfinite(bearing);
    a.fromLatitude = v.ownLatitude;
    a.fromLongitude = v.ownLongitude;
    a.bearing = isfinite(bearing) ? bearing : 0;
    a.rangeNm = mapRangeNm();
    glideProfileAsk(a);  // Glide: along the line to the field.
  }
  // Fly direct with a heading or leg set: it follows the new leg once the leg has a course.
  if (m.followLeg && director.lateralSet() && navNow.valid) {
    director.selectNav(directorInputs());
    m.followLeg = false;
  }
  { PerfTimer t{0}; airspacePrepare(now, dt); }  // Airspace: what is near and ahead, before the profile and the chip are settled.
  { PerfTimer t{1}; gradeProfile(now, dt); }
  { PerfTimer t{2}; gatherPlaces(now); }
  chipNow = profileChip();
  layoutGlideReach(dt);  // Glide: the area's edge on this frame's map.
  if (m.profileOpen) return;  // The profile has the screen: nothing of the map to lay out.
  { PerfTimer t{3}; layoutMap(); }
  { PerfTimer t{4}; airspaceLayout(); }  // Airspace: its outlines, and its labels in the room the map's own leave.
}

// ---- Drawing --------------------------------------------------------------------------------
// A line a few pixels wide, as a quadrilateral: thick strokes cost their bounding box.
inline void band(float x0, float y0, float x1, float y1, float half, uint16_t c, unsigned a = opaque) {
  float dx = x1 - x0, dy = y1 - y0, length = sqrtf(dx * dx + dy * dy);
  if (length < .01f) return;
  float nx = -dy / length * half, ny = dx / length * half;
  const float q[8] = {x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny};
  polygon(q, 4, c, a);
}
// Cuts a line to a rectangle. False when none of it is inside.
inline bool cutLine(float& x0, float& y0, float& x1, float& y1, float l, float t, float r, float b) {
  float t0 = 0, t1 = 1, dx = x1 - x0, dy = y1 - y0;
  const float p[4] = {-dx, dx, -dy, dy}, q[4] = {x0 - l, r - x0, y0 - t, b - y0};
  for (int i = 0; i < 4; i++) {
    if (p[i] == 0) {
      if (q[i] < 0) return false;
      continue;
    }
    float u = q[i] / p[i];
    if (p[i] < 0) {
      if (u > t1) return false;
      if (u > t0) t0 = u;
    } else {
      if (u < t0) return false;
      if (u < t1) t1 = u;
    }
  }
  float ax = x0 + t0 * dx, ay = y0 + t0 * dy;
  x1 = x0 + t1 * dx;
  y1 = y0 + t1 * dy;
  x0 = ax;
  y0 = ay;
  return true;
}
// Dashes along a line, `on` pixels drawn and `off` left, counted from its start.
void dashed(float x0, float y0, float x1, float y1, float on, float off, uint16_t c, unsigned a) {
  float dx = x1 - x0, dy = y1 - y0, length = sqrtf(dx * dx + dy * dy);
  if (length < 1) return;
  float ux = dx / length, uy = dy / length;
  float cx0 = x0, cy0 = y0, cx1 = x1, cy1 = y1;
  if (!cutLine(cx0, cy0, cx1, cy1, float(clipL) - 4, float(clipT) - 4, float(clipR) + 4, float(clipB) + 4)) return;
  float from = (cx0 - x0) * ux + (cy0 - y0) * uy, to = (cx1 - x0) * ux + (cy1 - y0) * uy, period = on + off;
  for (float d = floorf(from / period) * period; d < to; d += period) {
    float s = fmaxf(d, from), e = fminf(d + on, to);
    if (e > s) line(x0 + ux * s, y0 + uy * s, x0 + ux * e, y0 + uy * e, c, a);
  }
}
// The picture of the ground, turned and moved under this frame's view. Outside it, the map's dark.
void drawMapGround() {
  int top = clipT, bottom = clipB < mapBottom ? clipB : mapBottom;
  if (top >= bottom) return;
  const terrain::MapPicture* p = terrain::picture;
  if (!p || !p->pixels || !mapFrame.own) {
    for (int y = top; y < bottom; y++) span(0, W, y, mapBack);
    return;
  }
  // Screen to picture is affine: both are flat projections of the same ground.
  const MapFrame& v = mapFrame;
  float cosP = float(fmax(.05, cos(p->latitude * double(terrain::degree))));
  auto toPicture = [&](float x, float y, float& u, float& w) {
    double latitude, longitude;
    v.world(x, y, latitude, longitude);
    u = terrain::mapSide / 2 + float(terrain::wrap(longitude - p->longitude) * 60 * cosP) * p->ppn;
    w = terrain::mapSide / 2 - float((latitude - p->latitude) * 60) * p->ppn;
  };
  // From the frame's corner, not the band's, so every band steps from the same numbers.
  float u0, w0, u1, w1, u2, w2;
  toPicture(.5f, .5f, u0, w0);
  toPicture(W + .5f, .5f, u1, w1);
  toPicture(.5f, H + .5f, u2, w2);
  const uint16_t* pixels = p->pixels;
  constexpr float side = terrain::mapSide;
  float du = (u1 - u0) / W, dw = (w1 - w0) / W, ru = (u2 - u0) / H, rw = (w2 - w0) / H;
  // A row's columns whose pixel lies inside the picture: 0 <= u, w < side, both linear in x.
  auto inside = [&](int y, int& inFrom, int& inTo) {
    float uA = u0 + ru * y, wA = w0 + rw * y;  // At x = 0.
    float from = float(clipL), to = float(clipR);
    auto narrow = [&](float a, float d) {
      if (fabsf(d) < 1e-6f) {
        if (a < .5f || a >= side - 1.5f) to = from;
        return;
      }
      float x0 = (.5f - a) / d, x1 = (side - 1.5f - a) / d;
      if (x0 > x1) std::swap(x0, x1);
      from = fmaxf(from, ceilf(x0));
      to = fminf(to, floorf(x1) + 1);
    };
    narrow(uA, du);
    narrow(wA, dw);
    inFrom = int(from), inTo = int(to);
  };
  // Outside them, the map's own ground.
  for (int y = top; y < bottom; y++) {
    int inFrom, inTo;
    inside(y, inFrom, inTo);
    if (inTo <= inFrom) {
      span(clipL, clipR, y, mapBack);
      continue;
    }
    if (inFrom > clipL) span(clipL, inFrom, y, mapBack);
    if (inTo < clipR) span(inTo, clipR, y, mapBack);
  }
  // Read in blocks 32 columns wide, every row of the band through one block before the next. A row read
  // whole walks the picture along the track: north up that is along the picture's rows, but turned it
  // crosses them, each pixel 2 KB from the last in PSRAM and a cache miss of its own. Track-up at 260°
  // the ground took 206 ms a frame on the panel, against 20 ms north up. A block's rows touch a patch of
  // the picture a few dozen pixels across, which stays in the cache whatever the angle.
  // Within about 37 degrees of north or south up, a row read whole stays near the picture's own rows and
  // its blocks only cost: blocks doubled the first-level cache's misses there (a model of the P4's caches,
  // road test: 24,600 second-level misses a frame at 150 degrees in blocks, 12,700 whole).
  // So rows are read whole when the screen's row runs mostly along the picture's, in blocks otherwise.
  int32_t stepU = int32_t(du * 65536), stepW = int32_t(dw * 65536);
  constexpr uint32_t sideInt = terrain::mapSide;
  const int block = fabsf(dw) > .6f * hypotf(du, dw) ? 32 : W;
  for (int bx = clipL; bx < clipR; bx += block) {
    int bEnd = bx + block < clipR ? bx + block : clipR;
    for (int y = top; y < bottom; y++) {
      int inFrom, inTo;
      inside(y, inFrom, inTo);
      int from = inFrom > bx ? inFrom : bx, to = inTo < bEnd ? inTo : bEnd;
      if (to <= from) continue;
      uint16_t* out = frame + y * W;
      float uA = u0 + ru * y, wA = w0 + rw * y;
      // From the row's first column inside, as a row read whole steps: every block picks the same pixels.
      int32_t u = int32_t((uA + du * inFrom) * 65536) + (from - inFrom) * stepU,
              w = int32_t((wA + dw * inFrom) * 65536) + (from - inFrom) * stepW;
      int x = from;
      for (; x + 4 <= to; x += 4) {
        uint16_t a = pixels[(uint32_t(w) >> 16) * sideInt + (uint32_t(u) >> 16)];
        uint16_t b = pixels[(uint32_t(w + stepW) >> 16) * sideInt + (uint32_t(u + stepU) >> 16)];
        uint16_t c = pixels[(uint32_t(w + 2 * stepW) >> 16) * sideInt + (uint32_t(u + 2 * stepU) >> 16)];
        uint16_t d = pixels[(uint32_t(w + 3 * stepW) >> 16) * sideInt + (uint32_t(u + 3 * stepU) >> 16)];
        out[x] = a;
        out[x + 1] = b;
        out[x + 2] = c;
        out[x + 3] = d;
        u += 4 * stepU;
        w += 4 * stepW;
      }
      for (; x < to; x++, u += stepU, w += stepW)
        out[x] = pixels[(uint32_t(w) >> 16) * sideInt + (uint32_t(u) >> 16)];
    }
  }
}
// Track-up: a compass arc at the range, magnetic like the heading strip, with the half range
// dashed, the director's heading bug and the waypoint's bearing. Otherwise a ring and north.
void drawMapRings() {
  const MapState& m = mapState;
  const MapFrame& v = mapFrame;
  int rangeNm = mapRanges[m.range];
  if (!v.own && m.up != DestinationUp) return;
  if (m.up == TrackUp && isfinite(m.track)) {
    constexpr float span = 62;
    arc(v.ox, v.oy, v.ring, -span, span, .6f, ink, 10);
    dashes(v.ox, v.oy, v.ring / 2, -span, span, 5, 2, .5f, ink, 7);
    float trackShown = north.shown(m.track);
    for (int a = int(ceilf((trackShown - span) / 5)) * 5; a <= trackShown + span; a += 5) {
      float rel = (a - trackShown) * terrain::degree, sx = sinf(rel), sy = -cosf(rel);
      float length = a % 10 ? 4 : 8;
      line(v.ox + sx * v.ring, v.oy + sy * v.ring, v.ox + sx * (v.ring + length), v.oy + sy * (v.ring + length), ink, 14);
      int n = ((a % 360) + 360) % 360;
      if (n % 30 == 0 && fabsf(a - trackShown) > 8) {
        const char* s = n == 0 ? "N" : n == 90 ? "E" : n == 180 ? "S" : n == 270 ? "W" : fmt("%d", n / 10);
        textMid(b12, int(v.ox + sx * (v.ring - 14)), int(v.oy + sy * (v.ring - 14)), s, n % 90 ? dim : ink, Centre, 0, 27);
      }
    }
    float ex = v.ox + sinf(span * terrain::degree) * v.ring, ey = v.oy - cosf(span * terrain::degree) * v.ring;
    text(b12, int(ex + 8), int(ey + 6), fmt("%d NM", rangeNm), dim, Left, .5f, 29);
    float hx = v.ox + sinf(span * terrain::degree) * v.ring / 2, hy = v.oy - cosf(span * terrain::degree) * v.ring / 2;
    text(b12, int(hx + 6), int(hy + 6), rangeNm == 1 ? "0.5" : rangeNm == 5 ? "2.5" : fmt("%d", rangeNm / 2), dim, Left, 0, 24);
    // The heading the director is flying, on the arc.
    auto onArc = [&](float rel, auto drawAt) {
      if (fabsf(rel) < 60) drawAt(v.ox + sinf(rel * terrain::degree) * v.ring, v.oy - cosf(rel * terrain::degree) * v.ring, rel * terrain::degree);
    };
    auto turned = [](float x, float y, float angle, const float* shape, int count, float* out) {
      float c = cosf(angle), s = sinf(angle);
      for (int i = 0; i < count; i++) {
        out[2 * i] = x + shape[2 * i] * c - shape[2 * i + 1] * s;
        out[2 * i + 1] = y + shape[2 * i] * s + shape[2 * i + 1] * c;
      }
    };
    if (director.on && director.lateral == FlightDirector::Heading)
      onArc(remainderf(director.selectedHeading - trackShown, 360), [&](float x, float y, float angle) {
        static const float bug[] = {-6, -9, 6, -9, 6, -1, 0, 4, -6, -1};
        float q[10];
        turned(x, y, angle, bug, 5, q);
        polygon(q, 5, ice);
      });
    if (navNow.active && isfinite(navNow.bearing))
      onArc(remainderf(navNow.bearing - m.track, 360), [&](float x, float y, float angle) {
        static const float diamond[] = {0, 6, 5, 12, 0, 18, -5, 12};
        float q[8];
        turned(x, y, angle, diamond, 4, q);
        polygon(q, 4, navInk);
      });
  } else {
    dashes(v.ox, v.oy, v.ring, 0, 360, 8, 3, .5f, ink, 8);
    text(b12, int(v.ox + v.ring * .72f + 6), int(v.oy - v.ring * .72f), fmt("%d NM", rangeNm), dim, Left, .5f, 29);
    const float northMark[] = {v.ox, v.oy - v.ring - 9, v.ox + 5, v.oy - v.ring + 1, v.ox - 5, v.oy - v.ring + 1};
    polygon(northMark, 3, ink, 22);
  }
}
// The destination's runways, extended 5 NM out, dashed; then every runway up close, to scale.
void drawMapRunways() {
  const MapFrame& v = mapFrame;
  for (unsigned i = 0; i < mapRunwayCount; i++) {
    const RunwayQuad& q = mapRunways[i];
    if (!q.mine) continue;
    float dx = q.bx - q.ax, dy = q.by - q.ay, length = sqrtf(dx * dx + dy * dy);
    if (length < .5f) continue;
    float out = 5 * v.ppn, ux = dx / length, uy = dy / length;
    dashed(q.ax, q.ay, q.ax - ux * out, q.ay - uy * out, 5, 6, ink, 9);
    dashed(q.bx, q.by, q.bx + ux * out, q.by + uy * out, 5, 6, ink, 9);
  }
  if (mapRanges[mapState.range] > 10) return;
  for (unsigned i = 0; i < mapRunwayCount; i++) {
    const RunwayQuad& q = mapRunways[i];
    uint16_t c = q.surface == 2 ? rgb(0x7D7656) : q.mine ? rgb(0xDCE3EA) : rgb(0x8C97A3);
    polygon(q.xy, 4, c, q.mine ? opaque : 27);
    if (q.mine && mapRanges[mapState.range] <= 5) {
      float dx = q.bx - q.ax, dy = q.by - q.ay, length = sqrtf(dx * dx + dy * dy), ux = dx / length, uy = dy / length;
      textMid(b12, int(q.ax - ux * 11 + q.sideX), int(q.ay - uy * 11 + q.sideY), q.a, ink, Centre);
      textMid(b12, int(q.bx + ux * 11 + q.sideX), int(q.by + uy * 11 + q.sideY), q.b, ink, Centre);
    }
  }
}
void drawMapMarks() {
  for (unsigned i = 0; i < mapMarkCount; i++) {
    const MapMark& k = mapMarks[i];
    float x = k.x, y = k.y;
    if (k.kind == TowerMark) {
      line(x - 4, y + 3.5f, x, y - 6, k.colour, k.alpha);
      line(x, y - 6, x + 4, y + 3.5f, k.colour, k.alpha);
      fill(int(x) - 1, int(y) - 1, 2, 2, k.colour);
    } else if (k.kind == AirportMark) {
      circle(x, y, 4.5f, k.colour, k.alpha, .65f);
      if (isfinite(k.angle)) {
        float ux = sinf(k.angle) * 8, uy = -cosf(k.angle) * 8;
        band(x - ux, y - uy, x + ux, y + uy, 1, k.colour, k.alpha);
      }
    } else if (k.kind == VorMark) {
      for (int j = 0; j < 6; j++) {
        float a0 = j * 1.0472f, a1 = a0 + 1.0472f;
        line(x + 6 * cosf(a0), y + 6 * sinf(a0), x + 6 * cosf(a1), y + 6 * sinf(a1), dim, k.alpha);
      }
      fill(int(x) - 1, int(y) - 1, 2, 2, dim, 29);
    } else if (k.kind == NdbMark) {
      dashes(x, y, 5, 0, 360, 30, 10, .6f, dim, k.alpha);
      fill(int(x) - 1, int(y) - 1, 2, 2, dim, 29);
    } else {
      const float t[] = {x, y - 4, x + 3.5f, y + 2.5f, x - 3.5f, y + 2.5f};
      outline(t, 3, dim, k.alpha);
    }
    if (k.labelled)
      text(b12, k.labelX, k.labelY, k.text, k.kind == TowerMark || k.kind == AirportMark ? k.colour : dim,
           Align(k.align), .4f, k.kind == FixMark ? 22 : k.kind == AirportMark ? k.alpha : 27);
  }
}
// The route: the leg being flown magenta with a glow, the rest of the plan grey.
void drawMapRoute() {
  const MapFrame& v = mapFrame;
  for (int i = 1; i < plan.count; i++) {
    if (leg.active && leg.planIndex == i) continue;
    float ax, ay, bx, by;
    v.at(plan.points[i - 1].latitude, plan.points[i - 1].longitude, ax, ay);
    v.at(plan.points[i].latitude, plan.points[i].longitude, bx, by);
    if (cutLine(ax, ay, bx, by, -20, -20, W + 20, profileBox.y + 20)) band(ax, ay, bx, by, 1, routeGrey, 18);
  }
  if (leg.active) {
    float ax, ay, bx, by;
    bool pending = leg.originPending;
    v.at(pending ? v.ownLatitude : leg.fromLatitude, pending ? v.ownLongitude : leg.fromLongitude, ax, ay);
    v.at(leg.to.latitude, leg.to.longitude, bx, by);
    if (cutLine(ax, ay, bx, by, -20, -20, W + 20, profileBox.y + 20)) {
      band(ax, ay, bx, by, 4.5f, navInk, 5);
      band(ax, ay, bx, by, 1.5f, navInk);
    }
  }
  for (unsigned i = 0; i < routeMarkCount; i++) {
    const RouteMark& r = routeMarks[i];
    uint16_t c = r.to ? navInk : routeGrey;
    if (r.fix) {
      const float t[] = {r.x, r.y - 7, r.x + 6, r.y + 4.5f, r.x - 6, r.y + 4.5f};
      outline(t, 3, c);
    } else
      circle(r.x, r.y, r.to ? 6 : 5, c, opaque, r.to ? 1.1f : .8f);
    if (r.labelled) text(r.to ? k17 : b12, r.labelX, r.labelY, r.ident, c, Align(r.align), .6f, r.to ? opaque : 26);
  }
}
// The aircraft, with two minutes of its track ahead and a dot at one; off the map, an arrow at
// the edge toward it with its distance.
void drawMapAircraft() {
  const MapState& m = mapState;
  const MapFrame& v = mapFrame;
  if (!v.own) return;
  float ax, ay;
  v.at(v.ownLatitude, v.ownLongitude, ax, ay);
  if (ax > 10 && ax < W - 10 && ay > 10 && ay < profileBox.y - 10) {
    if (isfinite(m.track) && v.ownKt > 5) {
      float reach = v.ownKt / 30 * v.ppn, angle = v.screenAngle(m.track), tx = sinf(angle), ty = -cosf(angle);
      band(ax, ay, ax + tx * reach, ay + ty * reach, .8f, ink, 18);
      circle(ax + tx * reach / 2, ay + ty * reach / 2, 2.5f, ink, 24);
    }
    float heading = isfinite(v.ownHeading) ? v.ownHeading : isfinite(m.track) ? m.track : 0;
    float angle = v.screenAngle(heading), c = cosf(angle), s = sinf(angle);
    auto shape = [&](float scale, uint16_t colour, unsigned alpha) {
      static const float body[] = {0, -12, 8, 9, 0, 4, -8, 9};
      float q[8];
      for (int i = 0; i < 4; i++) {
        float x = body[2 * i] * scale, y = body[2 * i + 1] * scale + (scale - 1) * 2;
        q[2 * i] = ax + x * c - y * s;
        q[2 * i + 1] = ay + x * s + y * c;
      }
      const float right[] = {q[0], q[1], q[2], q[3], q[4], q[5]}, left[] = {q[0], q[1], q[4], q[5], q[6], q[7]};
      polygon(right, 3, colour, alpha);
      polygon(left, 3, colour, alpha);
    };
    shape(1.3f, night, 24);
    shape(1, ink, opaque);
    return;
  }
  // Off the map: an arrow at its edge pointing to the aircraft.
  float angle = atan2f(ax - v.ox, -(ay - v.oy));
  float ex = fmaxf(80, fminf(W - 30, ax)), ey = fmaxf(66, fminf(profileBox.y - 30, ay));
  float c = cosf(angle), s = sinf(angle);
  const float arrow[] = {ex + 9 * s, ey - 9 * c, ex + 7 * c - 6 * s, ey + 7 * s + 6 * c, ex - 7 * c - 6 * s, ey - 7 * s + 6 * c};
  polygon(arrow, 3, ink);
  float nm = roughNm(v.ownLatitude, v.ownLongitude, v.latitude, v.longitude);
  text(b12, int(ex), int(ey + 22), fmt("%.0f NM", nm), ink, Centre);
}

// What the profile is cut along, for the keys' row: the leg, the track, or the line to the field.
// Its bearing goes beside it.
inline const char* profileAlongWords() {
  const terrain::MapProfile* p = terrain::profile;
  if (!p || !mapFrame.own || frameNow - p->at >= 3000) return nullptr;
  return glideProfiled() ? fmt("TO %s", glide::panel->to.ident) : mapState.profileAlong ? "ALONG LEG" : "ALONG TRACK";
}
// The profile: the ground along the way ahead, the path asked for over it, and what it means.
// The ground coloured by height as on the map, on the map's own dark: a gradient there would
// step visibly in the panel's 16-bit colour.
void drawProfile() {
  const Shown& s = shown;
  const MapState& m = mapState;
  const ProfileBox& P = profileBox;
  if (m.profileEased <= 0) return;
  fill(0, clipT, W, clipB - clipT, mapBack);
  const int midX = (P.x0 + P.x1) / 2;
  if (!s.alt || !mapFrame.own) {
    text(b15, midX, 250, !mapFrame.own ? "The profile needs a position" : "The profile needs an altitude", dim, Centre);
    return;
  }
  const terrain::MapProfile* p = terrain::profile;
  bool ground = p && frameNow - p->at < 3000;
  float range = ground ? p->rangeNm : mapRangeNm(), lo = m.lo, hi = fmaxf(m.hi, m.lo + 500);
  auto X = [&](float d) { return P.x0 + d / range * (P.x1 - P.x0); };
  auto Y = [&](float ft) { return P.y1 - (ft - lo) / (hi - lo) * (P.y1 - P.y0); };
  float ownY = Y(s.altFt);
  // Altitudes every 500 to 5,000 ft, as many as sit well apart, and the miles in quarters.
  int step = 10000;
  for (int each : {500, 1000, 2000, 5000})
    if (each / (hi - lo) * (P.y1 - P.y0) >= 44) {
      step = each;
      break;
    }
  for (int a = int(ceilf(lo / step)) * step; a <= hi; a += step) {
    int y = int(lroundf(Y(float(a))));
    if (y < P.y0 - 2 || y > P.y1) continue;
    span(P.x0 - 6, P.x1, y, white, 3);
    // The aircraft's own tag says its height there: no scale figure peeks out from behind it.
    if (fabsf(y - ownY) >= 20) textMid(b13, P.x0 - 14, y, thousands(a), faint, Right);
  }
  for (int q = 1; q <= 4; q++) fill(int(lroundf(X(range * q / 4))), P.y0, 1, P.y1 - P.y0, white, 2);
  drawAirspaceProfile(range, lo, hi, false);  // Airspace: slabs, under the ground.
  if (ground) {
    // The ground in columns: amber where flight level with the aircraft would not clear it by
    // 100 ft, as on the map; its top edge smooth.
    float capY = airGroundState.state == AirGround::Ground ? float(P.y0 - 1) : Y(s.altFt - 100);  // On the ground: no path yet.
    uint16_t rowColour[sideBox.y1 - sideBox.y0 + 1];
    for (int y = P.y0; y <= P.y1; y++) {
      float r, g, b, ft = lo + (P.y1 - y) / float(P.y1 - P.y0) * (hi - lo);
      terrain::hypso(fmaxf(0, ft) * .3048f, r, g, b);
      uint16_t c = rgb(uint32_t(fminf(255, r * 1.2f)) << 16 | uint32_t(fminf(255, g * 1.2f)) << 8 | uint32_t(fminf(255, b * 1.2f)));
      rowColour[y - P.y0] = y < capY ? mix(c, rgb(0xA86A14), 26) : c;
    }
    int y0 = clipT > P.y0 ? clipT : P.y0, y1 = clipB < P.y1 + 1 ? clipB : P.y1 + 1;
    for (int x = P.x0 > clipL ? P.x0 : clipL; x < P.x1 && x < clipR; x++) {
      float f = (x + .5f - P.x0) / (P.x1 - P.x0) * (terrain::profilePoints - 1);
      int i = int(f);
      if (i >= terrain::profilePoints - 1) i = terrain::profilePoints - 2;
      float t = f - i, ft = p->groundFt[i] + (p->groundFt[i + 1] - p->groundFt[i]) * t;
      float gy = fminf(Y(ft), float(P.y1));
      int first = int(floorf(gy));
      uint16_t* q = frame + (first < y0 ? y0 : first) * W + x;
      for (int y = first < y0 ? y0 : first; y < y1; y++, q += W) {
        uint16_t c = rowColour[y - P.y0];
        *q = y == first ? mix(*q, c, unsigned((1 - (gy - first)) * 32)) : c;
      }
    }
    for (int i = 1; i < terrain::profilePoints; i++) {
      float d0 = range * (i - 1) / (terrain::profilePoints - 1), d1 = range * i / (terrain::profilePoints - 1);
      line(X(d0), fminf(Y(p->groundFt[i - 1]), float(P.y1)), X(d1), fminf(Y(p->groundFt[i]), float(P.y1)), rgb(0xC9D4DE), 16);
    }
    // Water, flat and blue.
    if (lo <= 0)
      for (int i = 1; i < terrain::profilePoints; i++)
        if (p->water[i] && p->water[i - 1])
          band(X(range * (i - 1) / (terrain::profilePoints - 1)), Y(0) - 1, X(range * i / (terrain::profilePoints - 1)), Y(0) - 1, 1.4f,
               rgb(0x2D6FA8), 29);
    // Towers in the corridor, the colours of the map's.
    for (int i = 0; i < p->towerCount; i++) {
      const terrain::ProfileTower& t = p->tower[i];
      bool near = t.topFt >= s.altFt - 1000, warn = t.topFt >= s.altFt - 100;
      uint16_t c = warn ? danger : near ? amber : towerGrey;
      float x = X(t.along), yTop = Y(t.topFt);
      band(x, fminf(Y(float(t.topFt) - t.heightFt), float(P.y1)), x, yTop, .8f, c, near ? opaque : 19);
      line(x - 4, yTop + 5, x, yTop, c);
      line(x, yTop, x + 4, yTop + 5, c);
    }
  }
  drawAirspaceProfile(range, lo, hi, true);  // Airspace: their names.
  span(P.x0, P.x1, P.y1, ink, 8);
  for (int q = 1; q <= 4; q++) {
    float d = range * q / 4;
    int x = int(lroundf(X(d)));
    fill(x, P.y1, 1, 5, dim, 18);
    text(b13, x, P.y1 + 22, q == 4 ? fmt("%g NM", d) : fmt("%g", d), faint, q == 4 ? Right : Centre);
  }
  // The waypoint, where it falls ahead: a magenta line, and its runway at field elevation.
  if (ground && leg.active) {
    DirectLeg to = directLeg(p->latitude, p->longitude, leg.to.latitude, leg.to.longitude);
    float along = float(to.nauticalMiles) * cosf((float(to.trueBearing) - p->bearing) * terrain::degree);
    if (along > .2f && along < range) {
      float x = X(along);
      bool runway = leg.to.kind == AirportPoint && leg.to.elevationFt != unknownElevation && Y(leg.to.elevationFt) < P.y1;
      dashed(x, P.y0, x, runway ? Y(leg.to.elevationFt) - 3 : float(P.y1), 3, 5, navInk, 16);
      bool right = x > P.x1 - 60;
      text(b13, int(right ? x - 6 : x + 6), P.y0 + 12, leg.to.ident, navInk, right ? Right : Left, .6f);
      if (runway) rounded(int(x) - 12, int(Y(leg.to.elevationFt) - 2), 24, 4, 2, navInk);
    }
  }
  // Glide: its own path, arrival and words in place of the director's.
  bool gliding = drawGlideProfile(P, ground ? p : nullptr, range, lo, hi);
  // The director's altitude: a line across in ice, faint, and its bug at the scale, green once held.
  if (director.verticalSet() && !gliding) {
    float y = Y(float(director.selectedAltitude));
    bool held = director.vertical == FlightDirector::Altitude && fabsf(s.altFt - director.selectedAltitude) < 100;
    if (y > P.y0 - 2 && y < P.y1) dashed(float(P.x0), y, float(P.x1), y, 8, 6, held ? good : ice, 9);
    const float bug[] = {P.x0 - 11.f, y - 6, P.x0 - 4.f, y - 6, P.x0 + 1.f, y, P.x0 - 4.f, y + 6, P.x0 - 11.f, y + 6};
    polygon(bug, 5, held ? good : ice);
  }
  // The path: what was asked for, in ice, while the director is on; else where the climb goes.
  if (!gliding) {
    float px = X(0), py = Y(pathFt(0)), end = pathEndNm();
    for (int i = 1; i <= 64 && range * (i - 1) / 64 < end; i++) {
      float d = fminf(range * i / 64, end), x = X(d), y = Y(pathFt(d));
      if (director.verticalSet()) {
        band(px, py, x, y, 4, ice, 5);
        band(px, py, x, y, 1.2f, ice, 30);
      } else if (i % 2)
        band(px, py, x, y, 1.1f, ink, 20);
      px = x;
      py = y;
    }
    // Where the climb or descent levels at the director's altitude, the top or bottom of it.
    if (director.verticalSet() && !onGlidepath() && fabsf(director.selectedAltitude - s.altFt) > 100)
      for (int i = 1; i <= 96; i++) {
        float d = range * i / 96;
        if (fabsf(pathFt(d) - director.selectedAltitude) < .5f) {
          circle(X(d), Y(float(director.selectedAltitude)), 5, ice, opaque, 1);
          break;
        }
      }
  }
  // The clearance in question: ringed where it is, said in words in the header.
  // The last ridge's all-clear gives way to the next one's caution.
  bool reporting = clearanceReported();
  if (m.fade > 0 && m.worstKnown && !(reporting && m.state == Clear) && !airspaceSays() && ground) {
    bool caution = m.state == Below || m.state == Tight;
    unsigned a = unsigned(m.fade * 32);
    uint16_t c = caution ? amber : dim;
    float x = X(m.worstAlong), y = Y(m.worstFt);
    circle(x, y, 6, c, a, .9f);
    const char* words = clearanceWords();
    const char* pick = pickWords();
    int tw = textWidth(b13, words), pw = pick ? textWidth(b13s, pick) + 26 : 0, bw = tw + pw + (pick ? 30 : 22);
    int bx = int(fmaxf(P.x0 + 4, fminf(x - bw / 2, P.x1 - bw))), by = P.y + 4;
    box(bx, by, bw, 28, rgb(0x0B111A), unsigned(31 * m.fade));
    box(bx, by, bw, 28, c, unsigned(16 * m.fade), 1);
    textMid(b13, bx + 11, by + 14, words, caution ? amber : ink, Left, 0, a);
    if (y > by + 34) line(x, by + 28, x, y - 7, c, unsigned(11 * m.fade));
    if (pick) {
      int px = bx + tw + 20;
      box(px, by + 3, pw, 22, rgb(0x16303F), a);
      box(px, by + 3, pw, 22, ice, unsigned(22 * m.fade), 1);
      textMid(b13s, px + pw / 2, by + 14, pick, ice, Centre, 0, a);
      if (m.profileEased >= 1) target(px - 6, by - 2, pw + 12, 34, MapPick);
    }
  }
  drawAirspaceHeader(range, lo, hi);  // Airspace: the heads-up, when the terrain is not in question.
  // The reward for getting over it.
  if (reporting) {
    uint32_t age = frameNow - m.reportAt;
    float a = fmaxf(0, fminf(1, fminf(age / 300.f, (5000 - age) / 600.f)));
    const char* words = fmt("Cleared by %s ft", thousands(m.reportFt));
    int tw = textWidth(b13, words) + 40, bx = P.x1 - tw;
    box(bx - 2, P.y + 2, tw + 4, 32, good, unsigned(3 * a));
    box(bx, P.y + 4, tw, 28, rgb(0x0B111A), unsigned(31 * a));
    box(bx, P.y + 4, tw, 28, good, unsigned(16 * a), 1);
    if (a > .5f) iconCheck(bx + 16, P.y + 18, good);
    textMid(b13, bx + 28, P.y + 18, words, good, Left, 0, unsigned(32 * a));
  }
  // The aircraft, side on, nose up or down with the climb, and its altitude in a box beside it.
  {
    float y = ownY, x = float(P.x0);
    float pitch = -atanf(m.vsFpm / fmaxf(mapFrame.ownKt * 101.27f, 1)) * .8f, c = cosf(pitch), sn = sinf(pitch);
    auto side = [&](const float* shape, int count, float k, uint16_t colour, unsigned alpha) {
      float q[12];
      for (int i = 0; i < count; i++) {
        q[2 * i] = x + k * (shape[2 * i] * c - shape[2 * i + 1] * sn);
        q[2 * i + 1] = y + k * (shape[2 * i] * sn + shape[2 * i + 1] * c);
      }
      polygon(q, count, colour, alpha);
    };
    static const float fuselage[] = {8, 0, -7, -2.2f, -7, 2.2f}, fin[] = {-7, -2.2f, -9, -6.5f, -10.5f, -6.5f, -9.8f, 1.5f, -7, 2.2f};
    side(fuselage, 3, 1.75f, night, 22);
    side(fin, 5, 1.75f, night, 22);
    side(fuselage, 3, 1.45f, ink, opaque);
    side(fin, 5, 1.45f, ink, opaque);
    int ty = int(lroundf(y)), tr = P.x0 - 20, tl = tr - 62;
    box(tl, ty - 13, tr - tl, 26, rgb(0x05080D), 30);
    box(tl, ty - 13, tr - tl, 26, ink, 10, 1);
    textMid(k17, tr - 7, ty, thousands(lroundf(s.altFt / 10) * 10), ink, Right);
  }
  if (!ground) text(b13, midX, P.y0 + 40, "No terrain for the profile", faint, Centre);
}
// Converts a height on the profile's plot to feet.
inline float profileFeet(int y) {
  const ProfileBox& P = profileBox;
  return mapState.lo + float(P.y1 - y) / (P.y1 - P.y0) * (fmaxf(mapState.hi, mapState.lo + 500) - mapState.lo);
}

// ---- The keys and the place sheet ------------------------------------------------------------
inline void mapKey(int x, int y, int w, int h, bool lit = false) {
  fill(x, y, w, h, glassTint, 28);
  edge(x, y, w, h, lit ? ice : white, lit ? 16 : hair);
}
// One of a row of choices in the head, over the map: the one in use lit in ice, as a key Selected.
inline void mapChoice(int x, int w, const char* name, bool on, Action action, int arg, bool usable = true) {
  mapKey(x, 0, w + 1, headH + 1);
  if (on) {
    fill(x + 1, 1, w - 1, headH - 1, selectedFill, 26);
    fill(x + 1, headH - 2, w - 1, 2, ice);
  }
  textMid(b15s, x + w / 2, headH / 2, name, !usable ? faint : on ? ice : ink, Centre);
  if (usable) target(x, 0, w, keysRowBottom, action, arg);
}
void drawMapKeys() {
  const MapState& m = mapState;
  const MapFrame& v = mapFrame;
  bool side = m.profileOpen;
  // Close, in the corner as on every page, and beside it the map or its profile: two cells,
  // the one shown lit in ice.
  mapKey(closeX, 0, closeW, headH + 1);
  closeKey(CloseMap);
  mapChoice(viewKeyX, viewKeyW / 2, "Map", !side, MapProfile, 1);
  mapChoice(viewKeyX + viewKeyW / 2, viewKeyW / 2, "Profile", side, MapProfile, 2);
  if (side) {
    // What the profile is cut along, where the map has its way up, and its bearing.
    if (const char* along = profileAlongWords()) {
      textMid(b12, 16, headH / 2, along, dim, Left, 1.2f);
      textMid(k14, 24 + textWidth(b12, along, 1.2f), headH / 2, fmt("%s" DEG, heading3(north.shown(terrain::profile->bearing))), ink);
    }
  } else {
    // Which way up: three cells, the one in use lit in ice. The destination needs a leg.
    static const char* const names[] = {"Track", "North", "Dest"};
    for (int i = 0; i < 3; i++)
      mapChoice(i * (upKeyW / 3), upKeyW / 3, names[i], m.up == i, MapUpSet, i, i != DestinationUp || leg.active);
    if (m.panned) {
      mapKey(recentreX, 0, recentreW + 1, headH + 1, true);
      textMid(b13s, recentreX + recentreW / 2, headH / 2, "Re-centre", ice, Centre);
      target(recentreX, 0, recentreW + 4, keysRowBottom, MapRecentre);
    }
    // Track-up: the track, where the arc meets the top.
    if (m.up == TrackUp && isfinite(m.track) && v.own) {
      box(356, 4, 88, 24, rgb(0x05080D), 30);
      box(356, 4, 88, 24, ink, 8, 1);
      label(365, 21, "TRK", dim);
      textMid(k17, 436, 16, fmt("%s" DEG, heading3(north.shown(m.track))), ink, Right);
    }
  }
  // Range: the map's ring, and the profile's length.
  mapKey(8, 72, 44, 44);
  fill(22, 93, 16, 2, ink);
  fill(29, 86, 2, 16, ink);
  if (m.range > 0) target(4, 68, 52, 52, MapRange, 0);
  textMid(k17, 30, 130, fmt("%d", mapRanges[m.range]), ink, Centre);
  label(30, 151, "NM", dim, Centre);
  mapKey(8, 160, 44, 44);
  fill(22, 181, 16, 2, ink);
  if (m.range < mapRangeCount - 1) target(4, 156, 52, 52, MapRange, 1);
  // The altitude the terrain alerts are judged by: GPS altitude above mean sea level, "GSL" as AC 20-163
  // has it (TSO-C151c Appendix 3 §1.2), under the range on the map and on the profile, which are drawn
  // by the altimeter. Amber while it is doubted and the alerts do not take it; dashes without one.
  {
    bool doubted = gpsAltitudeCheck.failing();
    textMid(k17, 30, 230, shown.gpsAlt ? thousands(lroundf(shown.gpsAltFt / 10) * 10) : DASH DASH, doubted ? amber : shown.gpsAlt ? ink : faint, Centre);
    label(30, 251, "GSL", dim, Centre);
  }
  // Wind, the way it blows, once it has been known for a few seconds, under the view keys. The
  // sheet covers it.
  if (!side && windShown()) {
    float windKt = sqrtf(m.windEast * m.windEast + m.windNorth * m.windNorth);
    mapKey(736, 64, 56, 56);
    float to = atan2f(m.windEast, m.windNorth) / terrain::degree, a = v.screenAngle(to), c = cosf(a), s = sinf(a);
    float x = 764, y = 84;
    band(x - 9 * s, y + 9 * c, x + 4 * s, y - 4 * c, .8f, ink);
    const float head[] = {x + 10 * s, y - 10 * c, x + 3 * s + 4.5f * c, y - 3 * c + 4.5f * s, x + 3 * s - 4.5f * c, y - 3 * c - 4.5f * s};
    polygon(head, 3, ink);
    textMid(b12, 764, 108, fmt("%ld kt", lroundf(windKt)), ink, Centre);
  }
}
// The chip, while the map is shown. A tap on it turns to the profile; its pick does the pick.
void drawProfileChip() {
  const MapState& m = mapState;
  const ProfileChip& c = chipNow;
  if (c.alpha <= 0) return;
  if (c.airspace) {  // Airspace: its heads-up.
    drawAirspaceChip(c);
    return;
  }
  unsigned a = unsigned(32 * c.alpha);
  if (c.glide) {  // Glide: the field and the height to spare, and up to the profile for the rest.
    bool reaches;
    const char* words = glideWords(reaches);
    if (rowsVisible(c.y - 4, c.y + 38)) {
      box(c.x, c.y, c.w, 34, rgb(0x0B111A), unsigned(31 * c.alpha));
      box(c.x, c.y, c.w, 34, reaches ? good : amber, unsigned(16 * c.alpha), 1);
      textMid(b13, c.x + 14, c.y + 17, words, reaches ? ink : amber, Left, 0, a);
      float ax = c.x + c.w - 20.f, ay = c.y + 17.f;
      stroke(ax - 5, ay + 2.5f, ax, ay - 2.5f, .8f, dim);
      stroke(ax, ay - 2.5f, ax + 5, ay + 2.5f, .8f, dim);
    }
    if (c.alpha > .5f) target(c.x, c.y - 4, c.w, 42, MapProfile, 2);
    return;
  }
  uint16_t edge = c.caution ? amber : good;
  if (rowsVisible(c.y - 4, c.y + 38)) {
    box(c.x, c.y, c.w, 34, rgb(0x0B111A), unsigned(31 * c.alpha));
    box(c.x, c.y, c.w, 34, edge, unsigned(16 * c.alpha), 1);
    if (c.caution) {
      textMid(b13, c.x + 14, c.y + 17, clearanceWords(), amber, Left, 0, a);
      if (const char* pick = pickWords()) {
        int px = c.x + 14 + c.wordsW + 12;
        box(px, c.y + 5, c.pickW, 24, rgb(0x16303F), a);
        box(px, c.y + 5, c.pickW, 24, ice, unsigned(22 * c.alpha), 1);
        textMid(b13s, px + c.pickW / 2, c.y + 17, pick, ice, Centre, 0, a);
      }
      // Up: the profile has more to say.
      float ax = c.x + c.w - 20.f, ay = c.y + 17.f;
      stroke(ax - 5, ay + 2.5f, ax, ay - 2.5f, .8f, dim);
      stroke(ax, ay - 2.5f, ax + 5, ay + 2.5f, .8f, dim);
    } else {
      if (c.alpha > .5f) iconCheck(c.x + 20, c.y + 17, good);
      textMid(b13, c.x + 34, c.y + 17, fmt("Cleared by %s ft", thousands(m.reportFt)), good, Left, 0, a);
    }
  }
  if (c.alpha > .5f) {
    target(c.x, c.y - 4, c.w, 42, MapProfile, 2);
    if (c.caution && c.pickW) target(c.x + 14 + c.wordsW + 6, c.y - 4, c.pickW + 12, 42, MapPick);
  }
}
inline const char* megahertz(uint16_t khzAbove100) {
  float mhz = 100 + khzAbove100 / 1000.f;
  return khzAbove100 % 10 ? fmt("%.3f", mhz) : fmt("%.2f", mhz);
}
void drawPlaceSheet() {
  const MapState& m = mapState;
  if (!m.selected) return;
  const MapPlace& q = m.selection;
  const int x = sheetX, y = sheetY, w = sheetW, h = sheetH, l = x + 16, r = x + w - 16;
  if (!rowsVisible(y, y + h)) {
    target(x, y + h - 48, w, 48, MapFlyDirect);
    target(r - 26, y + 4, 34, 34, MapCloseSheet);
    return;
  }
  box(x, y, w, h, rgb(0x060A11), 27);
  box(x, y, w, h, white, 4, 1);
  bool destination = leg.active && !strcmp(q.ident, leg.to.ident);
  text(k22, l, y + 32, q.ident, destination ? navInk : ink);
  const char* kind = q.kind == AirportPlace ? "AIRPORT"
                     : q.kind == NavaidPlace ? navaidKindName(navdata::navaids[q.index].kind)
                                             : "WAYPOINT";
  label(r - 30, y + 26, kind, dim, Right);
  iconCross(r - 8, y + 20, dim);
  target(r - 26, y + 4, 34, 34, MapCloseSheet);
  char name[40];
  copyIdent(name, q.kind == AirportPlace   ? navdata::airportNames + navdata::airports[q.index].name
                  : q.kind == NavaidPlace ? navdata::navaidNames + navdata::navaids[q.index].name
                                          : m.selectionWaypoint.name[0] ? m.selectionWaypoint.name : "Waypoint",
            sizeof(name));
  while (strlen(name) > 3 && textWidth(b13, name) > w - 32) name[strlen(name) - 1] = 0;
  text(b13, l, y + 54, name, dim);
  rule(l, r, y + 68);
  auto row = [&](int yy, const char* name, const char* value, const Font& f = k17) {
    label(l, yy, name, dim);
    text(f, r, yy, value, ink, Right);
  };
  int yy = y + 90;
  if (mapFrame.own) {
    DirectLeg d = directLeg(mapFrame.ownLatitude, mapFrame.ownLongitude, q.latitude, q.longitude);
    float minutes = float(d.nauticalMiles) / fmaxf(mapFrame.ownKt, 20) * 60;
    char duration[12];
    formatDuration(duration, sizeof(duration), minutes);
    row(yy, "FROM HERE", fmt("%.1f NM " DOT " %s" DEG " " DOT " %s", d.nauticalMiles, heading3(north.shown(float(d.trueBearing))), duration),
        b13s);
    yy += 22;
  }
  if (q.kind == AirportPlace) {
    const navdata::Airport& a = navdata::airports[q.index];
    if (a.elevationFt != -32768) {
      row(yy, "ELEVATION", fmt("%s ft", thousands(a.elevationFt)));
      yy += 22;
    }
    if (a.commKhz) {
      row(yy, a.flags & 32 ? "TOWER" : "CTAF", megahertz(a.commKhz));
      yy += 22;
    }
    if (a.weatherKhz) {
      row(yy, "WEATHER", megahertz(a.weatherKhz));
      yy += 22;
    }
    // Surveyed runways, the two longest; else the database's longest.
    const terrain::Runway* longest[2] = {nullptr, nullptr};
    float lengths[2] = {0, 0};
    runwaysNear(a.latitude, a.longitude, 1.5f, [&](const terrain::Runway& rw) {
      float nm = runwayNm(rw);
      if (nm > lengths[0]) {
        longest[1] = longest[0];
        lengths[1] = lengths[0];
        longest[0] = &rw;
        lengths[0] = nm;
      } else if (nm > lengths[1]) {
        longest[1] = &rw;
        lengths[1] = nm;
      }
    });
    for (int i = 0; i < 2 && longest[i] && yy < y + h - 66; i++) {
      const terrain::Runway& rw = *longest[i];
      char a0[4], b0[4];
      copyIdent(a0, rw.ident[0], sizeof(a0));
      copyIdent(b0, rw.ident[1], sizeof(b0));
      long feet = lroundf(lengths[i] * 6076.12f / 10) * 10;
      label(l, yy, fmt("%s/%s", a0, b0), dim);
      text(b13s, r, yy, rw.widthFt ? fmt("%s x %u ft", thousands(feet), unsigned(rw.widthFt)) : fmt("%s ft", thousands(feet)), ink, Right);
      yy += 22;
    }
    if (!longest[0] && a.runwayHundredsFt && yy < y + h - 66) {
      int n = a.runway & 63;
      row(yy, "RUNWAY", n ? fmt("%02d/%02d " DOT " %s ft", n, n > 18 ? n - 18 : n + 18, thousands(a.runwayHundredsFt * 100L))
                          : fmt("%s ft", thousands(a.runwayHundredsFt * 100L)));
      yy += 22;
    }
  } else if (q.kind == NavaidPlace) {
    const navdata::Navaid& n = navdata::navaids[q.index];
    row(yy, "FREQUENCY", n.kind == 0 ? fmt("%u kHz", unsigned(n.frequency)) : fmt("%.2f", n.frequency / 100.f));
    yy += 22;
  }
  // Fly there from here, as a direct leg.
  int by = y + h - 48;  // The whole foot of the sheet is the key.
  box(x, by, w, 48, navInk);
  const char* fly = destination && leg.planIndex < 0 ? "Fly direct again" : "Fly direct";
  int flyLeft = l + (w - 32 - textWidth(b15s, fly) - 36) / 2;
  iconDirect(flyLeft + 13, by + 24, night);
  textMid(b15s, flyLeft + 36, by + 24, fly, night);
  target(x, by, w, 48, MapFlyDirect);
}

// Where a map frame's time goes, summed over its bands, for the panel's report.
struct MapTimes {
  uint32_t prepare = 0, ground = 0, overlay = 0, profile = 0, rest = 0, frames = 0;
};
MapTimes mapTimes;
void drawMap() {
  targetCount = 0;
  const MapState& m = mapState;
  uint32_t t0 = micros();
  if (clipT == 0) mapTimes.frames++;
  if (m.profileOpen) {
    // The profile in the map's place. A tap or a drag on it sets the altitude; its pick and the
    // keys, painted later, are on top.
    const ProfileBox& P = profileBox;
    if (!glide::panel->active) target(P.x0 - 40, P.y0 - 24, W - P.x0 + 40, P.y1 - P.y0 + 40, ProfileTouch);  // Glide: no altitude to set.
    drawProfile();
    uint32_t t1 = micros();
    mapTimes.profile += t1 - t0;
    drawMapKeys();
    // In the keys' row, in the room between what the profile is cut along and the view keys:
    // the profile's own words are under it.
    drawAlerts(8, (176 + viewKeyX - 8) / 2);
    mapTimes.rest += micros() - t1;
    return;
  }
  {
    Clip area(0, 0, W, mapBottom);
    drawMapGround();
    uint32_t t1 = micros();
    mapTimes.ground += t1 - t0;
    t0 = t1;
    if (mapMemory() && rowsVisible(0, mapBottom)) {
      // Taps on the map: a place, or a drag to look elsewhere.
      Clip above(0, 0, W, profileBox.y);
      { PerfTimer t{5}; drawGlideReach(); }  // Glide: the area reached, under everything but the ground.
      { PerfTimer t{6}; drawAirspaceMap(); }  // Airspace: under everything else that is on the ground.
      { PerfTimer t{7}; drawMapRings(); }
      { PerfTimer t{8}; drawMapRunways(); }
      { PerfTimer t{9}; drawMapMarks(); }
      { PerfTimer t{10}; drawMapRoute(); }
      if (m.selected) {
        float x, y;
        mapFrame.at(m.selection.latitude, m.selection.longitude, x, y);
        circle(x, y, 12, ice, opaque, 1);
      }
      drawMapAircraft();
      if (!mapFrame.own && !leg.active)
        text(b15, CX, 150, "No position yet: the map has nothing to centre on", dim, Centre);
    }
    // Controls painted later are on top.
    target(0, 0, W, mapBottom, MapTouch);
    t0 = micros();
    mapTimes.overlay += t0 - t1;
    drawProfileChip();
    drawMapKeys();
    drawAirspaceNote();  // Airspace: none to show, or its cycle over.
    drawPlaceSheet();
    drawAirspaceSheet();  // Airspace: in the place sheet's place.
    drawAlerts(keysRowBottom + 2);
  }
  mapTimes.rest += micros() - t0;
}

// ---- Touch ----------------------------------------------------------------------------------
enum MapDrag : uint8_t { NoMapDrag, PanDrag, ProfileDrag };
MapDrag mapDrag = NoMapDrag;
bool mapMoved = false;
int mapDownX = 0, mapDownY = 0;
float panEastFrom = 0, panNorthFrom = 0;
void startMapDrag(int x, int y) {
  mapDrag = PanDrag;
  mapMoved = false;
  mapDownX = x;
  mapDownY = y;
  panEastFrom = mapState.panEast;
  panNorthFrom = mapState.panNorth;
}
void dragMap(int x, int y) {
  float dx = float(x - mapDownX), dy = float(y - mapDownY);
  if (!mapMoved && dx * dx + dy * dy < 64) return;
  mapMoved = true;
  const MapFrame& v = mapFrame;
  float east = (dx * v.c - dy * v.s) / v.ppn, northNm = -(dx * v.s + dy * v.c) / v.ppn;
  mapState.panEast = panEastFrom - east;
  mapState.panNorth = panNorthFrom - northNm;
  mapState.panned = true;
}
MapPlace placeOfWaypoint(const Waypoint& w) {
  MapPlace p{w.latitude, w.longitude, 0, UserPlace, 0, NAN, {}};
  copyIdent(p.ident, w.ident, sizeof(p.ident));
  if (w.kind == AirportPoint) {
    int i = findAirport(w);
    if (i >= 0) {
      p.kind = AirportPlace;
      p.index = uint32_t(i);
    }
  } else if (w.kind == NavaidPoint) {
    for (unsigned i = 0; i < navdata::navaidCount; i++)
      if (!strcmp(navdata::navaids[i].ident, w.ident) && roughNm(navdata::navaids[i].latitude, navdata::navaids[i].longitude, w.latitude, w.longitude) < .5f) {
        p.kind = NavaidPlace;
        p.index = i;
        break;
      }
  } else if (w.kind == FixPoint)
    p.kind = FixPlace;
  return p;
}
inline Waypoint waypointOfPlace(const MapPlace& p) {
  if (p.kind == AirportPlace) return airportWaypoint(p.index);
  if (p.kind == NavaidPlace) return navaidWaypoint(p.index);
  if (p.kind == FixPlace && p.index < navdata::fixCount && !strncmp(navdata::fixes[p.index].ident, p.ident, 5)) return fixWaypoint(p.index);
  return mapState.selectionWaypoint;
}
// A tap on the map: the nearest place within 22 pixels, or the route's own waypoints. The same
// one again, or nothing, closes the sheet.
void pickPlace(int x, int y) {
  MapState& m = mapState;
  const MapFrame& v = mapFrame;
  float best = 22 * 22;
  bool found = false;
  MapPlace chosen{};
  Waypoint chosenWaypoint{};
  auto consider = [&](const MapPlace& p, const Waypoint* w) {
    float sx, sy;
    v.at(p.latitude, p.longitude, sx, sy);
    float d = (sx - x) * (sx - x) + (sy - y) * (sy - y);
    if (d < best) {
      best = d;
      found = true;
      chosen = p;
      chosenWaypoint = w ? *w : waypointOfPlace(p);
    }
  };
  for (unsigned i = 0; i < mapPlaceCount; i++)
    if (placeShows(mapPlaces[i].kind, mapPlaces[i].rank, mapRanges[m.range])) consider(mapPlaces[i], nullptr);
  for (int i = 0; i < plan.count; i++) consider(placeOfWaypoint(plan.points[i]), &plan.points[i]);
  if (leg.active) consider(placeOfWaypoint(leg.to), &leg.to);
  if (!found || (m.selected && !strcmp(chosen.ident, m.selection.ident))) {
    bool open = m.selected;
    m.selected = false;
    if (!found && !open) pickAirspace(x, y);  // Airspace: no place there, and no sheet to shut.
    return;
  }
  m.selected = true;
  m.selection = chosen;
  m.selectionWaypoint = chosenWaypoint;
  if (soundLevel) playTick();
}
// The profile under a finger: the altitude there, the director engaged if it was off.
void setAltitudeFromProfile(int y) {
  const ProfileBox& P = profileBox;
  changeAltitude(profileFeet(y < P.y0 ? P.y0 : y > P.y1 ? P.y1 : y));
  flashHead(AltitudeEditor);
}
void flyDirectFromMap() {
  MapState& m = mapState;
  if (!m.selected) return;
  Waypoint w = m.selectionWaypoint;
  flyDirect(w, planIndexOf(w));
  recentCount = rememberWaypoint(recents, recentCount, recentCapacity, w);
  storeRecents();
  m.followLeg = director.lateralSet();
  m.selected = false;
  m.panned = false;
  m.panEast = m.panNorth = 0;
  m.peakKnown = false;
  if (m.up == DestinationUp) setMapUp(DestinationUp);
}
