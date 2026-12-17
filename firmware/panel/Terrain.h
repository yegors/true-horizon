#pragma once
// Synthetic vision terrain. Heights from the terrain store that tools/terrain.py builds (on the
// SD card in the panel) are drawn as a lit mesh in the outside view, in place of the flat
// ground grid.
//
// Around the aircraft every level of the store keeps a window of 32 x 32 cells, each level
// twice the spacing of the one inside it (geometry clipmaps), so a cell looks about the same
// size on the screen from under the nose out to the haze.
//
// The work is split between the panel's two cores. A worker on the second core takes the
// position, heading and pitch of each frame, refreshes the windows, and lists their triangles
// far to near as they would look with the wings level: the mesh. It looks along the path ahead
// for the terrain alerts at the same time. The drawing core takes the newest mesh each frame,
// turns it to the bank and pitch of that frame (a rotation and a shift on the screen, so the
// ground never lags the horizon), sorts the triangles into strips of rows, and fills them in
// each band, the two cores taking alternate strips. Without a worker, as on the desktop, the
// same work is done in turn on one core.
//
// Chunks of the store arrive from the platform's reader, on the panel a task reading the card.
// Until one has, the samples it holds are taken from the level above, so the view never waits
// for the card.
//
// Part of FlightScreen.h: it uses that file's projection (Attitude, focal) and glass panels.
#include <algorithm>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <utility>
#include "Airspace.h"
#include "Psram.h"
#include "TerrainClearance.h"

// The sketch is built for size. This is the panel's hottest code, so it is built for speed.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("O2")
#endif
// The per-frame code runs from internal RAM. From flash it shares the 128 KB cache with the
// mesh in PSRAM, which streams through every frame and keeps evicting it.
#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif
#ifndef DRAM_ATTR
#define DRAM_ATTR
#endif
#define HOT IRAM_ATTR

namespace terrain {
constexpr int levels = 8;                      // Level k samples every base * 2^k arc-seconds.
constexpr int cells = 32, across = cells + 1;  // Cells and vertices along a window's side.
constexpr int chunkSide = 256;
constexpr float radius = 6371008.8f;           // Mean earth radius, metres.
constexpr float sightRadius = radius * 4 / 3;  // Curvature of a line of sight with standard refraction.
constexpr float degree = 0.0174532925f;
constexpr float reach = 150000;                // Metres to the far edge of the haze.
float base = 3;                                // Arc-seconds between level 0 samples, from the store.

// A difference of longitudes, in degrees, brought into -180..180.
inline double wrap(double d) {
  return d > 180 ? d - 360 : d < -180 ? d + 360 : d;
}

// ---- The store ------------------------------------------------------------------------------
// Each height is in metres, rounded to even; the low bit is set over water.
inline float metres(int16_t v) {
  return float(v & ~1);
}
enum ChunkState : uint8_t { Empty, Loading, Present, Absent };
struct Chunk {
  int level = -1;
  long row = 0, col = 0;
  uint8_t state = Empty;  // Written by the reader; read with acquire.
  uint32_t used = 0;
  int16_t* heights = nullptr;
};
// The platform's reader: fills c->heights with chunk (c->row, c->col) of level c->level and
// then sets c->state to Present, or to Absent when the store has none (open water at sea
// level), now or later from another task. It may leave the state Empty to be asked again.
// No reader, no terrain: the flight display keeps its flat grid.
void (*fetch)(Chunk* c) = nullptr;
// The card holds a store that fails its checks (TerrainCard.h): an info.txt this panel does not read, or
// in a sealed store a table, an index or heights that fail their checksum (TerrainPack.h). TERRAIN FAIL,
// with what failed in words for its line. A fault found in flight leaves the reader in place: what fails
// its sum is never used, and the look-ahead has no answer where it needs it.
bool storeFailed = false;
const char* storeFault = nullptr;
// The platform's check of the store's tables as they are in memory now, for the terrain test
// (TerrainSelfTest, PanelAlerts.h): what failed, or nullptr. Nullptr where there is nothing to check.
const char* (*checkStore)() = nullptr;
bool sealed = false;  // The store carries checksums, and what is read is checked against them.
inline uint8_t stateOf(const Chunk* c) {
  return __atomic_load_n(&c->state, __ATOMIC_ACQUIRE);
}
inline void settle(Chunk* c, bool present) {
  __atomic_store_n(&c->state, uint8_t(present ? Present : Absent), __ATOMIC_RELEASE);
}
constexpr int cachedChunks = 40;  // 5 MB.
Chunk cache[cachedChunks];
uint32_t cacheClock = 0, chunkRequests = 0;
Chunk* lastChunk[levels] = {};  // Each level's last, so a sample that falls through to the levels above finds them at once.
bool missing = false;  // A sample since this was cleared came from a chunk not yet read.
// A request's parts as the worker reaches them (terrainWork), for the panel's worker (TerrainCard.h): the
// time each took, and a pause for the idle task between them once a request has run 100 ms. In December 2026
// one request held core 0 for over 6 s as a car moved off; the idle task never ran, the task watchdog
// restarted the panel, and the dump showed only that the worker was among the obstacles at the end. Null on
// the desktop.
void (*partHook)(const char* part) = nullptr;
inline void part(const char* name) {
  if (partHook) partHook(name);
}
inline Chunk* chunkAt(int level, long row, long col) {
  Chunk* c = lastChunk[level];
  if (c && c->level == level && c->row == row && c->col == col && stateOf(c) != Empty) return c;
  Chunk* oldest = nullptr;
  for (Chunk& each : cache) {
    if (each.level == level && each.row == row && each.col == col) {
      each.used = ++cacheClock;
      if (stateOf(&each) == Empty) {
        chunkRequests++;
        fetch(&each);
      }
      return lastChunk[level] = &each;
    }
    if (stateOf(&each) != Loading && (!oldest || each.used < oldest->used)) oldest = &each;
  }
  if (!oldest) return nullptr;  // Every slot is being read.
  oldest->level = level;
  oldest->row = row;
  oldest->col = col;
  oldest->used = ++cacheClock;
  oldest->state = Empty;
  chunkRequests++;
  fetch(oldest);
  return lastChunk[level] = oldest;
}
// Samples around the world along a row of a level.
inline long around(int level) {
  return lroundf(1296000 / (base * float(1 << level)));
}
inline int16_t sample(int level, long row, long col) {
  long width = around(level);
  col %= width;
  if (col < 0) col += width;
  const Chunk* c = chunkAt(level, row >> 8, col >> 8);
  uint8_t state = c ? stateOf(c) : Loading;
  if (state == Present) return c->heights[(row & 255) * chunkSide + (col & 255)];
  if (state == Absent) return 1;
  missing = true;
  return level + 1 < levels ? sample(level + 1, row >> 1, col >> 1) : int16_t(1);
}

// ---- Memory ---------------------------------------------------------------------------------
struct Window {
  long row = -1, col = -1;  // Global sample of the north-west vertex, always even.
  bool complete = false;    // Every chunk it needs had been read.
  uint32_t tried = 0;       // Build of the last attempt while incomplete.
  int16_t height[across][across];
  uint8_t light[across][across];  // Sunlight, 0..255 for 0..1.25 of full.
};
struct Space {
  float ahead, right, down;  // Metres from the eye, along the heading, level.
};
// In a mesh, x and y are pixels right of and below the middle of a view with the wings level
// and the nose on the horizon; on the drawing core they are on the screen.
struct Vertex {
  float x, y;
  float r, g, b;  // RGB565 units: 0..31, 0..63, 0..31.
};
struct Triangle {
  uint16_t v[3];
  uint8_t top, bottom;  // First and last strip.
};
constexpr int levelVertices = across * across, runwayVertices = 192, clippedVertices = 6000;
constexpr int maxVertices = levels * levelVertices + runwayVertices + clippedVertices;  // Fits uint16_t.
constexpr int maxTriangles = 40000, stripRows = 16, strips = (horizonBottom + stripRows - 1) / stripRows;
constexpr int maxEntries = 90000;
constexpr uint16_t unplaced = 0xffff;

// Where the path flown now comes too near the stored ground, for terrain alerts that a
// downward laser cannot give. The clearances are the phase's (TerrainClearance.h).
struct Ahead {
  float cautionS = INFINITY;    // Seconds until the path is within the phase's clearance.
  float warningS = INFINITY;    // Seconds until levelling off would no longer keep the recovery margin.
  float clearanceM = INFINITY;  // The least clearance of the caution's path, over the points checked.
  // Seconds until the ground that the TSO's climb-out, begun after the pilot's reaction, would no longer
  // clear by the warning's margin (TerrainClearance.h): imminent impact. Looked for over the minute: within
  // 60 s it is a caution, within 40 s PULL UP.
  float imminentS = INFINITY;
  bool known = false;           // Every point checked lay in a window.
  bool obstacle = false;        // A mast or tower, not the ground, brought the caution's, or the climb-out's.
  clearance::Phase phase = clearance::Cruise;  // The phase the clearances were for.
  bool arriving = false;  // On the way in to a runway (clearance::arriving), or landing: the premature descent's.
  float cautionFt = NAN;  // The caution's clearance for that phase, level or descending: what it was held to.
  float thresholdNm = NAN;  // How far the runway threshold the phase is judged from is. NAN without one.
  // The nearest runway, whichever way it lies (nearestRunway), for the premature descent alert
  // (PanelAlerts::updatePremature): how far the nearest point of it is, nautical miles, 0 over it, and the
  // elevation of its nearer end, feet. NAN without one.
  float runwayNm = NAN, runwayFt = NAN;
  // The ways out, tried once an alert is due (Escape): the least height over the ground, metres, along
  // each in the next minute. NAN when they were not tried.
  float climbClearM = NAN;                    // Straight on, climbing as the manual says the aircraft can.
  float leftClearM = NAN, rightClearM = NAN;  // A half turn to each side, at the height now.
  float levelClearM = NAN;                    // On, level, along the turn now: whether an escape ends.
  float speed = NAN;                          // The groundspeed the seconds above are at, metres a second.
};
// What the ways out are flown with (lookAhead): the climb the manual gives here, or a glide's descent,
// in metres a second; the groundspeed at the climb speed; the escape turn's rate, degrees a second.
// No speed: nothing is tried. `keep`: an escape is being flown, so they are tried with no alert due,
// for the level path to say when it can end.
struct Escape {
  float climb = 0, speed = 0, turnRate = 0;
  bool keep = false;
};
// What the map page asks of the worker (MapScreen.h): a picture of the ground around a point
// at the map's scale, and the ground along the way ahead for its profile.
struct MapAsk {
  bool want = false;
  uint32_t serial = 0;                 // Raised by the drawing core for each new picture.
  double latitude = 0, longitude = 0;  // The picture's centre.
  float ppn = 10;                      // Pixels per nautical mile.
  float altitudeFt = NAN;              // Ground higher than 100 ft below this is amber. NAN: none is.
  bool profile = false;
  double fromLatitude = 0, fromLongitude = 0;
  float bearing = 0, rangeNm = 10;  // True.
};
// The ground under points the drawing core names (FdTunnel.h: the feet of the curtain's walls), read from
// the windows the worker has just refreshed around the aircraft, so no chunk is read for it.
constexpr int groundPoints = 24;
struct GroundAsk {
  uint32_t serial = 0;  // Raised by the drawing core for each new set of points.
  int count = 0;
  double latitude = 0, longitude = 0;  // The points are metres east and north of here.
  float east[groundPoints], north[groundPoints];
};
GroundAsk groundAsk;  // The drawing core's, sent with each request.
// The airspace to stand in the outside view (addAirspace), as AirspaceMap.h has it this frame.
struct AirAsk {
  bool on = false;       // Airspace is shown in the view.
  bool told = false;     // One is being told of: it, and every sector of it, stands at full strength.
  uint32_t subject = 0;  // Its record.
  bool gate = false;     // The path goes into it here.
  bool gateKeepOut = false;
  bool gateThrough = false;  // Through its floor or its top: no wall stands where the path goes in.
  double gateLatitude = 0, gateLongitude = 0;
  float gateFt = 0;
  float altFt = NAN;  // The altimeter's altitude. NAN: the GPS's stands in.
};
AirAsk airAsk;
// What the drawing core asks of the worker, once a frame.
struct Request {
  bool valid = false;    // A position and an altitude.
  bool view = false;     // The outside view is shown, with a heading and an attitude: build a mesh.
  bool look = false;     // Look along the path ahead.
  bool warning = false;  // A terrain warning is up: the marked ground turns red.
  bool alerted = false;  // A terrain caution or warning is up: the look-ahead looks further (lookAhead).
  // The simulator's own place, for its ground: never the panel's picture of where it is, which
  // lags the receiver's fixes and drifts without them.
  bool sim = false;
  bool highest = false;  // With it, the highest ground within 1 NM: a start near an airport settles.
  double simLatitude = 0, simLongitude = 0;
  double latitude = 0, longitude = 0;
  float altitude = 0;           // Metres above the geoid: GPS altitude, never barometric.
  float heading = 0, pitch = 0;  // True heading; pitch in degrees.
  float track = 0, turnRate = 0, speed = 0, climb = 0;  // True track, degrees a second, metres a second.
  uint8_t airGround = 0;  // AirGround::State (PanelAlerts.h): lift-off begins the take-off phase.
  Escape escape;          // The ways out to try when the ground comes near.
  bool to = false;  // An aerodrome being flown to.
  bool inbound = false;  // An approach is flown, not its missed approach (clearance::phaseOf).
  char toIdent[8] = {};
  double toLatitude = 0, toLongitude = 0;
  int16_t toElevationFt = -32768;
  uint32_t at = 0;  // millis().
  MapAsk map;
  glide::Ask glide;  // The engine-out glide (Glide.h): the fields reached, and the area.
  GroundAsk groundAsk;
  AirAsk air;
};
// Signs over aerodromes: an identifier on a short post that stands on the ground. Magenta for
// the one being flown to; dimmer when a ridge stands between it and the aircraft.
struct SignAt {
  float x, y;  // The foot of the post, as a mesh vertex.
  char ident[8];
  bool navigation, hidden;
};
constexpr int meshSigns = 10, maxSigns = 6;
// An obstacle near the path: a mast from the ground to its top, as mesh vertices.
struct ObstacleAt {
  float x, y, topY;
  bool warning;  // Its top is within 100 ft below the aircraft, or above it: red, else amber.
};
constexpr int maxObstacles = 24;
// A piece of an airspace's wall between two posts: each post's place across the mesh, and its
// top and foot.
struct AirWallAt {
  enum : uint8_t {
    Subject = 1,   // Of the airspace told of, or of another sector of it.
    KeepOut = 2,   // Restricted, prohibited or danger.
    Ceiling = 4,   // Its top is the airspace's ceiling: a rail.
    Floor = 8,     // Its foot is a floor in the air: a rail.
    Ground = 16,   // Its foot stands on the ground.
    Rib0 = 32,     // A rib at its first post,
    Rib1 = 64,     // and at its second.
    Told = 128,    // Of the very airspace told of: the one the path goes into.
  };
  float x[2], top[2], foot[2];
  uint8_t flags, strength;  // 0..32, by its distance.
};
struct AirGateAt {
  bool on, keepOut;
  float x, y;
};
constexpr int maxAirWalls = 224, airChosen = 12;
constexpr float airReach = 10, airSubjectReach = 20;  // Miles: what is told of stands from farther.
// What the worker hands the drawing core.
struct Mesh {
  bool active;  // There is ground to draw.
  bool looked;  // `ahead` was worked out.
  uint32_t at;  // The request's.
  float ground;  // Metres of ground under the request's position; NAN until its window is read.
  float slopeEast, slopeNorth;  // Its rise there, metres a metre.
  // The simulator's, when asked: its place, the ground there and its rise, from the store's finest
  // samples; with `highest`, the highest ground within 1 NM; and whether every sample was read
  // (else a coarser level stood in). NAN when not asked.
  double simLatitude, simLongitude;
  float simGround, simSlopeEast, simSlopeNorth, simHighest;
  bool simExact;
  bool simWater;  // The store's nearest sample under it is water, for its laser.
  int vertexCount, triangleCount, signCount, obstacleCount, airWallCount;
  Ahead ahead;
  // The ground under the request's GroundAsk points, metres; NAN where no window holds one. For its serial.
  uint32_t groundSerial;
  float groundM[groundPoints];
  SignAt sign[meshSigns];
  ObstacleAt obstacle[maxObstacles];
  AirGateAt airGate;
  AirWallAt airWall[maxAirWalls];
  Vertex vertex[maxVertices];
  uint16_t triangle[maxTriangles][3];  // Far to near.
};
// The worker's own: the windows, and the points of the mesh it is building.
struct Ground {
  Window window[levels];
  Space space[levels * levelVertices + runwayVertices];
  Vertex vertex[maxVertices];
  uint16_t place[maxVertices];  // Where each is in the mesh, or unplaced.
};
// The glass panels on a row, left to right, and how dark the row is under the heading strip.
struct RowSheets {
  uint8_t count, fade;
  int16_t left[5], right[5];
};
// The glass on the rows being filled, worked out once for all their runs. In internal memory:
// every run reads it.
constexpr int sheetRows = 80;
RowSheets sheetRow[sheetRows];
int sheetTop = 0;
// The drawing core's own.
struct View {
  Vertex vertex[maxVertices];  // On the screen.
  Triangle triangle[maxTriangles];
  uint16_t entry[maxEntries];
  int stripStart[strips + 1];
};
Ground* ground = nullptr;
View* view = nullptr;
// Three meshes: the worker builds one, the drawing core draws another, and the third is the
// newest finished. Each side swaps its own with the newest, so neither ever waits.
Mesh* meshes[3] = {};
int backIndex = 0, frontIndex = 1, middle = 2;  // `middle` carries `fresh` until it is taken.
constexpr int fresh = 4;
Mesh* building = nullptr;
const Mesh* front = nullptr;

bool active = false;  // Drawn this frame.
// The worker's state, read by the reports.
int fineLevel = 0, coarseLevel = levels - 1, vertexCount = 0, triangleCount = 0, verticesInView = 0, runwaysShown = 0;
// The drawing core's.
int entryCount = 0, drawnTriangles = 0;
// What the terrain costs, summed until the card's task reports and clears it. The worker's
// builds, on the second core:
uint32_t buildMicros = 0, buildWorstMicros = 0, builds = 0, refreshMicros = 0, vertexMicros = 0, listMicros = 0;
// and the frames drawn with terrain, on the drawing core:
uint32_t placeMicros = 0, drawMicros = 0, fillMicros = 0, timedFrames = 0, filled = 0;
uint32_t pixels = 0;  // Filled since the counter was last cleared.
uint32_t frameCount = 0;  // Builds.
float nearPlane = 1;
bool warning = false;  // Set by the alerts on the drawing core; goes to the worker with each request.
bool alerted = false;  // As `warning`, for a caution or a warning.

bool allocate() {
  if (ground) return true;
  if (!fetch) return false;
  ground = static_cast<Ground*>(malloc(sizeof(Ground)));
  for (Mesh*& m : meshes) m = static_cast<Mesh*>(malloc(sizeof(Mesh)));
  int16_t* heights = static_cast<int16_t*>(malloc(sizeof(int16_t) * chunkSide * chunkSide * cachedChunks));
  if (!ground || !meshes[0] || !meshes[1] || !meshes[2] || !heights) {
    free(ground);
    for (Mesh*& m : meshes) {
      free(m);
      m = nullptr;
    }
    free(heights);
    ground = nullptr;
    fetch = nullptr;
    return false;
  }
  for (int k = 0; k < cachedChunks; k++) cache[k].heights = heights + k * chunkSide * chunkSide;
  for (Window& w : ground->window) w.row = -1;
  for (Mesh* m : meshes) {
    m->active = m->looked = false;
    m->vertexCount = m->triangleCount = m->signCount = m->obstacleCount = m->airWallCount = 0;
    m->airGate.on = false;
  }
  building = meshes[backIndex];
  return true;
}
// The worker hands over the mesh it has built and takes the oldest to build the next.
inline void publish() {
  if (!building) return;
  backIndex = __atomic_exchange_n(&middle, backIndex | fresh, __ATOMIC_ACQ_REL) & 3;
  building = meshes[backIndex];
}
// The drawing core takes the newest finished mesh, if there is one it has not had.
inline void acquire() {
  if (!(__atomic_load_n(&middle, __ATOMIC_ACQUIRE) & fresh)) return;
  frontIndex = __atomic_exchange_n(&middle, frontIndex, __ATOMIC_ACQ_REL) & 3;
  front = meshes[frontIndex];
}

// ---- Windows --------------------------------------------------------------------------------
// The edge of a window meets the next level's cells exactly: on it, a height is the coarse
// sample there, or halfway between two of them.
inline int16_t coarseEdge(int level, long row, long col) {
  long r = row >> 1, c = col >> 1;
  if (!(row & 1) && !(col & 1)) return sample(level + 1, r, c);
  int16_t a = sample(level + 1, r, c), b = (row & 1) ? sample(level + 1, r + 1, c) : sample(level + 1, r, c + 1);
  int16_t mean = int16_t(((metres(a) + metres(b)) / 2));
  return int16_t((mean & ~1) | (a & b & 1));
}
void refresh(int level, long row, long col) {
  Window& w = ground->window[level];
  if (w.row == row && w.col == col && (w.complete || frameCount - w.tried < 6)) return;
  w.row = row;
  w.col = col;
  w.tried = frameCount;
  missing = false;
  for (int i = 0; i < across; i++)
    for (int j = 0; j < across; j++) w.height[i][j] = sample(level, row + i, col + j);
  if (level + 1 < levels)
    for (int t = 0; t < across; t++) {
      w.height[0][t] = coarseEdge(level, row, col + t);
      w.height[cells][t] = coarseEdge(level, row + cells, col + t);
      w.height[t][0] = coarseEdge(level, row + t, col);
      w.height[t][cells] = coarseEdge(level, row + t, col + cells);
    }
  w.complete = !missing;
  // Lambert light from a sun in the north-west, 40 degrees up, as on a relief map.
  constexpr float sunEast = -.5417f, sunNorth = .5417f, sunUp = .6428f;
  float spacing = base * float(1 << level) / 3600;  // Degrees between samples.
  float step = spacing * degree * radius;           // Metres between rows.
  for (int i = 0; i < across; i++) {
    float latitude = 90 - (row + i) * spacing;
    float dx = step * fmaxf(.05f, cosf(latitude * degree));
    int up = i > 0 ? i - 1 : i, down = i < cells ? i + 1 : i;
    for (int j = 0; j < across; j++) {
      int left = j > 0 ? j - 1 : j, right = j < cells ? j + 1 : j;
      float east = (metres(w.height[i][right]) - metres(w.height[i][left])) / (dx * (right - left));
      float north = (metres(w.height[up][j]) - metres(w.height[down][j])) / (step * (down - up));
      float dot = (-east * sunEast - north * sunNorth + sunUp) / sqrtf(east * east + north * north + 1);
      float light = .30f + .95f * fmaxf(0, dot);
      w.light[i][j] = uint8_t(fminf(255, light / 1.25f * 255));
    }
  }
}

// ---- Colour ---------------------------------------------------------------------------------
struct Rgb {
  float r, g, b;
};
inline Rgb lerp(Rgb a, Rgb b, float t) {
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
inline float smooth(float a, float b, float x) {
  float t = fminf(1, fmaxf(0, (x - a) / (b - a)));
  return t * t * (3 - 2 * t);
}
// Low ground a deep green, as avionics draw it, through olive scrub to stone and then snow. Kept
// dark so the symbols stay on top; the light carries the relief.
// Heights as they would be at 50 degrees north: snow lies near 2300 m there, near 5000 m in
// the tropics and near 1300 m in Alaska, and the rock and scrub below it scale with it.
float heightScale = 1;
inline Rgb albedo(float h) {
  static const Rgb low{36, 66, 38}, mid{68, 72, 48}, high{88, 85, 82}, snow{178, 184, 192};
  h *= heightScale;
  if (h < 700) return lerp(low, mid, smooth(0, 700, h));
  if (h < 1700) return lerp(mid, high, smooth(700, 1700, h));
  return lerp(high, snow, smooth(1900, 2300, h));
}
// Haze ends at the colour of the flat ground at the horizon, which shows beyond the outer window.
constexpr Rgb water{16, 36, 58}, haze{52, 66, 58};
constexpr Rgb caution{255, 178, 36}, danger{255, 90, 90};  // PanelUi's amber and red.
bool red = false;  // The request's warning, on the worker.
float hazeEnd = 1e5f;
float markStrength = 1;  // The amber mark fades out close to the ground, where all of it is near the aircraft.
// The corners' colours are held this far inside their channels, and a triangle steeper than
// `steepest` units a pixel is filled flat: together they are what lets the fill go unclamped.
// Across 800 pixels the steps' rounding adds up to under 0.01 of a unit, and the edges' to less.
constexpr float channelLow = .03f, channelTopRB = 30, channelTopG = 62, steepest = 8;
// Air between the eye and the ground, all of it by the edge of the outer window. Then into
// RGB565 units, kept inside the channel so the dithered fill never needs to clamp. Every colour
// a mesh holds comes through here, or lies between two that did.
inline void hazed(Vertex& v, Rgb c, float distance) {
  float x = distance * (1.f / 60000), thin = 1 / (1 + x + x * x * .5f);  // About e^-x.
  float far = fmaxf(1 - thin, smooth(hazeEnd * .7f, hazeEnd, distance));
  c = lerp(c, haze, far);
  v.r = fmaxf(channelLow, fminf(channelTopRB, c.r * (31.f / 255)));
  v.g = fmaxf(channelLow, fminf(channelTopG, c.g * (63.f / 255)));
  v.b = fmaxf(channelLow, fminf(channelTopRB, c.b * (31.f / 255)));
}
// A faint mottle fixed to the ground, one value per sample of the finest window: low over the
// ground it streams past and shows height and speed, as fields do. Four steps, from a hash of
// the sample's place.
inline float mottle(long row, long col) {
  uint32_t x = uint32_t(row) * 73856093u ^ uint32_t(col) * 19349663u;
  x ^= x >> 13;
  x *= 0x5bd1e995u;
  x ^= x >> 15;
  return (float(x & 3) - 1.5f) * (1 / 1.5f);
}
inline void colour(Vertex& v, int16_t encoded, uint8_t light, float relative, float distance, float grain = 1) {
  float h = metres(encoded);
  Rgb c = (encoded & 1) ? water : albedo(h);
  float lit = light * (1.25f / 255) * ((encoded & 1) ? 1 : grain);
  c = {c.r * lit, c.g * lit, c.b * lit};
  // Only ground that reaches within 100 ft of the aircraft's altitude is marked, in amber: it
  // is the ground the aircraft cannot clear by flying level. It turns red only while a terrain
  // warning is up, and then at any height above the ground.
  float above = (encoded & 1) ? 0 : smooth(-45, -15, relative) * (red ? 1 : markStrength);
  if (above > 0) c = lerp(c, red ? danger : caution, (red ? .5f : .38f) * above);
  hazed(v, c, distance);
}

// ---- The mesh, on the worker ----------------------------------------------------------------
// A point ahead to a mesh vertex.
inline void level(Vertex& v, const Space& s) {
  float k = focal / s.ahead;
  v.x = s.right * k;
  v.y = s.down * k;
}
// Every point the screen can show, at any bank, lies within this of its middle, which is at
// (0, -pitch) in a mesh. With room for the pitch to move before the mesh is drawn.
constexpr float viewReach = 464 + 100;
float middleY = 0;
// A vertex's place in the mesh, copying it there the first time.
HOT inline uint16_t placed(uint16_t i) {
  uint16_t& p = ground->place[i];
  if (p == unplaced) {
    p = uint16_t(building->vertexCount++);
    building->vertex[p] = ground->vertex[i];
  }
  return p;
}
// A triangle facing away, or wholly outside the view at any bank, is left out. Turning to the
// bank keeps which way a triangle faces, so it is known here.
HOT inline void add(uint16_t a, uint16_t b, uint16_t c) {
  Mesh& m = *building;
  if (m.triangleCount >= maxTriangles) return;
  const Vertex* v = ground->vertex;
  float area = (v[b].x - v[a].x) * (v[c].y - v[a].y) - (v[b].y - v[a].y) * (v[c].x - v[a].x);
  if (!(area < -.01f)) return;
  float minX = fminf(v[a].x, fminf(v[b].x, v[c].x)), maxX = fmaxf(v[a].x, fmaxf(v[b].x, v[c].x));
  float minY = fminf(v[a].y, fminf(v[b].y, v[c].y)), maxY = fmaxf(v[a].y, fmaxf(v[b].y, v[c].y));
  float dx = fmaxf(0, fmaxf(minX, -maxX)), dy = fmaxf(0, fmaxf(minY - middleY, middleY - maxY));
  if (dx * dx + dy * dy > viewReach * viewReach) return;
  uint16_t* t = m.triangle[m.triangleCount++];
  t[0] = placed(a);
  t[1] = placed(b);
  t[2] = placed(c);
}
// Where the edge between two vertices crosses the near plane, worked out the same way
// whichever triangle asks, so neighbours share the point exactly.
HOT uint16_t crossing(uint16_t a, uint16_t b) {
  if (a > b) {
    uint16_t t = a;
    a = b;
    b = t;
  }
  if (vertexCount >= maxVertices) return a;
  const Space &p = ground->space[a], &q = ground->space[b];
  const Vertex &u = ground->vertex[a], &w = ground->vertex[b];
  float t = (nearPlane - p.ahead) / (q.ahead - p.ahead);
  Space s{nearPlane, p.right + (q.right - p.right) * t, p.down + (q.down - p.down) * t};
  Vertex& v = ground->vertex[vertexCount];
  level(v, s);
  v.r = u.r + (w.r - u.r) * t;
  v.g = u.g + (w.g - u.g) * t;
  v.b = u.b + (w.b - u.b) * t;
  return uint16_t(vertexCount++);
}
HOT void triangle(uint16_t a, uint16_t b, uint16_t c) {
  const Space* s = ground->space;
  if (!(s[a].ahead > -1e29f && s[b].ahead > -1e29f && s[c].ahead > -1e29f)) return;  // Out of view.
  bool ia = s[a].ahead > nearPlane, ib = s[b].ahead > nearPlane, ic = s[c].ahead > nearPlane;
  if (ia && ib && ic) return add(a, b, c);
  if (!ia && !ib && !ic) return;
  // Cut off what lies behind the near plane: a triangle or a quadrilateral is left.
  uint16_t in[3] = {a, b, c}, out[4];
  bool inside[3] = {ia, ib, ic};
  int n = 0;
  for (int k = 0; k < 3; k++) {
    int next = (k + 1) % 3;
    if (inside[k]) out[n++] = in[k];
    if (inside[k] != inside[next]) out[n++] = crossing(in[k], in[next]);
  }
  add(out[0], out[1], out[2]);
  if (n == 4) add(out[0], out[2], out[3]);
}
// Every cell of a level's window that the finer window does not cover, far to near. Cells in
// different quadrants around the eye never hide one another; within one, a cell can only be
// hidden by cells nearer in both directions, which come later.
HOT void listCells(int level, float eyeRow, float eyeCol, int holeRow, int holeCol, int holeSize) {
  int er = int(fminf(cells - 1, fmaxf(0, floorf(eyeRow)))), ec = int(fminf(cells - 1, fmaxf(0, floorf(eyeCol))));
  uint16_t base = uint16_t(level * levelVertices);
  auto cell = [&](int i, int j) {
    if (i >= holeRow && i < holeRow + holeSize && j >= holeCol && j < holeCol + holeSize) return;
    uint16_t nw = uint16_t(base + i * across + j), ne = uint16_t(nw + 1), sw = uint16_t(nw + across), se = uint16_t(sw + 1);
    triangle(nw, sw, se);
    triangle(nw, se, ne);
  };
  for (int i = 0; i <= er; i++) {
    for (int j = 0; j <= ec; j++) cell(i, j);
    for (int j = cells - 1; j > ec; j--) cell(i, j);
  }
  for (int i = cells - 1; i > er; i--) {
    for (int j = 0; j <= ec; j++) cell(i, j);
    for (int j = cells - 1; j > ec; j--) cell(i, j);
  }
}
// Height of the ground under a position, from a coarse level. NAN without a store.
inline float groundUnder(double latitude, double longitude) {
  if (!fetch) return NAN;
  float per = 3600 / (base * 8);
  return metres(sample(3, lround((90 - latitude) * per), lround((longitude + 180) * per)));
}
// The ground at a point from the windows in memory: the finest whole window that holds it,
// between its four samples. NAN when none does. Reads no chunk. On the worker only: it
// refreshes the windows.
inline float heightAt(double latitude, double longitude) {
  if (!ground) return NAN;
  for (int k = fineLevel; k <= coarseLevel; k++) {
    const Window& w = ground->window[k];
    if (!w.complete || w.row < 0) continue;
    double per = 3600 / (base * double(1 << k));
    double r = (90 - latitude) * per - w.row, c = (longitude + 180) * per - w.col, width = around(k);
    if (c < 0) c += width;
    if (c >= width) c -= width;
    if (!(r >= 0 && c >= 0 && r < cells && c < cells)) continue;
    int i = int(r), j = int(c);
    float fr = float(r - i), fc = float(c - j);
    float top = metres(w.height[i][j]) * (1 - fc) + metres(w.height[i][j + 1]) * fc;
    float bottom = metres(w.height[i + 1][j]) * (1 - fc) + metres(w.height[i + 1][j + 1]) * fc;
    return top * (1 - fr) + bottom * fr;
  }
  return NAN;
}
// For the simulator, wherever it is and whatever the panel believes: the ground from the store's
// finest samples, not the windows, which are around the panel's position. A chunk not read yet
// asks the card for it and has a coarser level stand in; `exact` is then cleared. On the worker
// only, as sample() is.
inline float groundAt(double latitude, double longitude, bool& exact) {
  double per = 3600 / base, r = (90 - latitude) * per, c = (longitude + 180) * per;
  long i = long(floor(r)), j = long(floor(c));
  float fr = float(r - i), fc = float(c - j);
  bool was = missing;
  missing = false;
  float top = metres(sample(0, i, j)) * (1 - fc) + metres(sample(0, i, j + 1)) * fc;
  float bottom = metres(sample(0, i + 1, j)) * (1 - fc) + metres(sample(0, i + 1, j + 1)) * fc;
  if (missing) exact = false;
  missing = was;
  return top * (1 - fr) + bottom * fr;
}
// The highest ground within `radius` metres: the highest sample within a cell's diagonal more,
// so no ground between samples is higher. About 3,000 samples for 1 NM.
inline float highestAround(double latitude, double longitude, float radius, bool& exact) {
  double per = 3600 / base, r0 = (90 - latitude) * per, c0 = (longitude + 180) * per;
  double north = 111320.0 / per, east = north * fmax(.05, cos(latitude * 0.017453292519943295));
  double reach = radius + hypot(north, east);
  long rows = long(ceil(reach / north)), cols = long(ceil(reach / east));
  bool was = missing;
  missing = false;
  float top = -INFINITY;
  for (long i = long(floor(r0)) - rows; i <= long(ceil(r0)) + rows; i++)
    for (long j = long(floor(c0)) - cols; j <= long(ceil(c0)) + cols; j++) {
      double y = (i - r0) * north, x = (j - c0) * east;
      if (x * x + y * y <= reach * reach) top = fmaxf(top, metres(sample(0, i, j)));
    }
  if (missing) exact = false;
  missing = was;
  return top;
}
// The simulator's part of a request: its ground, the rise of it over 60 m either way (for its
// laser), and when a start asks, the highest ground within 1 NM.
inline void simulatorGround(Mesh& m, const Request& q) {
  double latitude = q.simLatitude, longitude = q.simLongitude;
  double dLat = 60 / 111320.0, dLon = 60 / (111320.0 * fmax(.05, cos(latitude * 0.017453292519943295)));
  bool exact = true;
  m.simGround = groundAt(latitude, longitude, exact);
  m.simSlopeEast = (groundAt(latitude, longitude + dLon, exact) - groundAt(latitude, longitude - dLon, exact)) / 120;
  m.simSlopeNorth = (groundAt(latitude + dLat, longitude, exact) - groundAt(latitude - dLat, longitude, exact)) / 120;
  if (q.highest) m.simHighest = fmaxf(m.simGround, highestAround(latitude, longitude, 1852, exact));
  m.simExact = exact;
  double per = 3600 / base;
  m.simWater = sample(0, lround((90 - latitude) * per), lround((longitude + 180) * per)) & 1;
}

// Where the eye is for this build, for the points placed after the ground.
float runwaySurfaceUnder(double latitude, double longitude);  // Below, with the runways.
constexpr float cockpitEyeM = 2;  // A pilot's eye over the wheels, near enough for any light aircraft.
double eyeLatitude = 0, eyeLongitude = 0;
float eyeAltitude = 0, eyeSin = 0, eyeCos = 1;
long windowRow[levels], windowCol[levels];
// The worker starts a build: the mesh to fill, emptied, and the windows around the position
// refreshed. Null when there is no position or no store.
Mesh* start(const Request& q) {
  if (!allocate()) return nullptr;
  Mesh& m = *building;
  m.active = m.looked = false;
  m.at = q.at;
  m.ground = NAN;
  m.vertexCount = m.triangleCount = m.signCount = m.obstacleCount = m.airWallCount = 0;
  m.airGate.on = false;
  m.ahead = {};
  m.simLatitude = q.simLatitude;
  m.simLongitude = q.simLongitude;
  m.simGround = m.simHighest = NAN;
  m.simSlopeEast = m.simSlopeNorth = 0;
  m.simExact = m.simWater = false;
  triangleCount = runwaysShown = 0;
  // Before the panel's own position is asked about: the simulator has ground whether or not
  // the panel knows where it is.
  if (q.sim && fetch) simulatorGround(m, q);
  if (!q.valid || !fetch) return nullptr;
  frameCount++;
  uint32_t started = micros();
  double latitude = q.latitude, longitude = q.longitude;
  float altitude = q.altitude;
  // The finest level worth drawing has cells about a thirtieth of the height, as the grid does.
  float agl = fmaxf(1, altitude - groundUnder(latitude, longitude));
  float metresPerSample = base * 30.87f;  // At level 0, north-south.
  float want = log2f(agl / (metresPerSample * 24));
  while (fineLevel < levels - 3 && want > fineLevel + .3f) fineLevel++;
  while (fineLevel > 0 && want < fineLevel - 1.3f) fineLevel--;
  nearPlane = fmaxf(.5f, fminf(20, agl * .1f));
  markStrength = smooth(90, 150, agl);  // 300 to 500 ft.
  float lat = fabsf(float(latitude)), snowLine = lat < 20 ? 5000 : fmaxf(600, 5000 - 85 * (lat - 20));
  heightScale = 2300 / snowLine;
  // As many levels as reach the haze east and west, where the windows are narrowest.
  float eastWest = cells / 2 * metresPerSample * fmaxf(.05f, cosf(float(latitude) * degree));
  coarseLevel = fineLevel + 2;
  while (coarseLevel < levels - 1 && eastWest * float(1 << coarseLevel) < reach) coarseLevel++;
  hazeEnd = fminf(reach, eastWest * float(1 << coarseLevel));
  eyeLatitude = latitude;
  eyeLongitude = longitude;
  // On a runway the eye is a cockpit's height over its surface. The position's altitude is the GPS
  // antenna's, and the store's ground there can be feet to tens of feet below the surveyed runway: lined
  // up on Boeing Field's 14R the eye was under the runway's surface, which then could not be seen at all.
  eyeAltitude = fmaxf(altitude, runwaySurfaceUnder(latitude, longitude) + cockpitEyeM);
  eyeSin = sinf(q.heading * degree);
  eyeCos = cosf(q.heading * degree);
  double eyeRow0 = (90 - latitude) * 3600 / base, eyeCol0 = (longitude + 180) * 3600 / base;
  for (int k = fineLevel; k <= coarseLevel; k++) {
    part("windows");
    double scale = exp2(-k), er = eyeRow0 * scale, ec = eyeCol0 * scale;
    windowRow[k] = 2 * long(floor((er - cells / 2) / 2));
    windowCol[k] = 2 * long(floor((ec - cells / 2) / 2));
    refresh(k, windowRow[k], windowCol[k]);
  }
  m.ground = heightAt(latitude, longitude);
  // The ground's rise there, over 60 m either way, for the simulator's laser.
  {
    double dLat = 60 / 111320.0, dLon = 60 / (111320.0 * fmax(.05, cos(latitude * 0.017453292519943295)));
    float e = heightAt(latitude, longitude + dLon), w = heightAt(latitude, longitude - dLon);
    float n = heightAt(latitude + dLat, longitude), s = heightAt(latitude - dLat, longitude);
    m.slopeEast = isfinite(e) && isfinite(w) ? (e - w) / 120 : 0;
    m.slopeNorth = isfinite(n) && isfinite(s) ? (n - s) / 120 : 0;
  }
  refreshMicros += micros() - started;
  return &m;
}

// ---- Runways --------------------------------------------------------------------------------
// A point's place from the eye, by the same sums as the ground's vertices.
inline Space spaceOf(double latitude, double longitude, float height, float& distance) {
  float north = float(latitude - eyeLatitude) * degree * radius;
  float east = float(wrap(longitude - eyeLongitude)) * degree * radius * cosf(float(latitude) * degree);
  float d2 = north * north + east * east;
  distance = sqrtf(d2);
  return {north * eyeCos + east * eyeSin, east * eyeCos - north * eyeSin, eyeAltitude - height + d2 / (2 * sightRadius)};
}
// Whether ground at a point can be seen from the eye: the line of sight is checked against
// the windows every 250 m or so. Ten metres of slack keep a runway on a rise from flickering.
inline bool seen(double latitude, double longitude, float height) {
  float distance;
  Space p = spaceOf(latitude, longitude, height, distance);
  int steps = int(fminf(48, distance / 250));
  bool clear = true;
  double east = wrap(longitude - eyeLongitude);
  for (int k = 1; k < steps && clear; k++) {
    float t = float(k) / steps, d = distance * t;
    double lat = eyeLatitude + (latitude - eyeLatitude) * t;
    double lon = eyeLongitude + east * t;
    float ground = heightAt(lat, lon);
    clear = !(eyeAltitude - ground + d * d / (2 * sightRadius) < p.down * t - 10);  // Unknown ground hides nothing.
  }
  return clear;
}

// From the card's terrain/runways.bin (tools/terrain.py runways): every open runway in the
// store's region with both ends surveyed. Runways placed from an aerodrome's reference point
// would be in the wrong place, so those are left out and the aerodrome has only its sign.
struct Runway {  // 32 bytes, little-endian, as stored.
  float latitude[2], longitude[2];
  int16_t elevationFt[2];  // -32768 when unknown: the stored ground is used.
  uint16_t widthFt;        // 0 when unknown.
  uint8_t surface;         // 0 unknown, 1 hard, 2 soft, 3 water.
  uint8_t spare;
  char ident[2][4];  // Each end, NUL-padded.
};
static_assert(sizeof(Runway) == 32, "Runway layout");
const Runway* runways = nullptr;  // Sorted by the latitude of the first end.
unsigned runwayCount = 0;
constexpr float runwayRange = 10 * 1852;
// The surface of a runway the place is on, its width and 60 m beyond each end, from its ends' surveyed
// elevations: metres, or -INFINITY on none.
float runwaySurfaceUnder(double latitude, double longitude) {
  if (!runways || !runwayCount) return -INFINITY;
  float band = 5000 / (degree * radius);  // Longer than any runway.
  unsigned lo = 0, hi = runwayCount;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    if (runways[mid].latitude[0] < latitude - band)
      lo = mid + 1;
    else
      hi = mid;
  }
  float best = -INFINITY, perLon = cosf(float(latitude) * degree) * degree * radius;
  for (unsigned i = lo; i < runwayCount && runways[i].latitude[0] <= latitude + band; i++) {
    const Runway& r = runways[i];
    if (r.surface == 3 || r.elevationFt[0] == -32768 || r.elevationFt[1] == -32768) continue;
    float ax = float(wrap(double(r.longitude[0]) - longitude)) * perLon,
          ay = float(r.latitude[0] - latitude) * degree * radius;
    float bx = float(wrap(double(r.longitude[1]) - longitude)) * perLon,
          by = float(r.latitude[1] - latitude) * degree * radius;
    float dx = bx - ax, dy = by - ay, length = hypotf(dx, dy);
    if (length < 30) continue;
    float along = (-ax * dx - ay * dy) / length, side = fabsf(-ax * dy + ay * dx) / length;
    float half = (r.widthFt ? r.widthFt : 75) * .3048f / 2;
    if (side > half + 10 || along < -60 || along > length + 60) continue;
    float t = constrain(along / length, 0.f, 1.f);
    best = fmaxf(best, (r.elevationFt[0] + (r.elevationFt[1] - r.elevationFt[0]) * t) * .3048f);
  }
  return best;
}
constexpr Rgb runwayEdge{196, 200, 206}, hardSurface{76, 80, 86}, softSurface{94, 92, 70};
// The centreline, quieter than the edges: near the eye it fills the bottom of the picture.
constexpr Rgb centreline{140, 144, 150};
// Each runway within 10 NM that can be seen: its edges in a pale quadrilateral, the surface
// a little inside them, and within 2 NM a centreline. Up to 24 of them, the vertex room there is.
void addRunways() {
  runwaysShown = 0;
  if (!runways || !runwayCount) return;
  float band = runwayRange / (degree * radius) + .05f;  // And the length of a long runway.
  unsigned lo = 0, hi = runwayCount;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    if (runways[mid].latitude[0] < eyeLatitude - band)
      lo = mid + 1;
    else
      hi = mid;
  }
  int slot = levels * levelVertices;
  float eyeLon = float(eyeLongitude), shrink = fmaxf(.05f, cosf(float(eyeLatitude) * degree));
  for (unsigned i = lo; i < runwayCount && runways[i].latitude[0] <= eyeLatitude + band; i++) {
    // A centreline takes 4 more, when there is room.
    if (slot + 8 > levels * levelVertices + runwayVertices) break;
    const Runway& r = runways[i];
    if (r.surface == 3) continue;
    float east = r.longitude[0] - eyeLon;
    east = east > 180 ? east - 360 : east < -180 ? east + 360 : east;
    if (fabsf(east) * shrink > band) continue;  // The band runs right round the world.
    float h[2];
    for (int k = 0; k < 2; k++) h[k] = r.elevationFt[k] != -32768 ? r.elevationFt[k] * .3048f : heightAt(r.latitude[k], r.longitude[k]);
    if (!isfinite(h[0]) || !isfinite(h[1])) continue;
    double midLat = (double(r.latitude[0]) + r.latitude[1]) / 2;
    double midLon = r.longitude[0] + wrap(double(r.longitude[1]) - r.longitude[0]) / 2;
    float distance, d0, d1;
    spaceOf(midLat, midLon, (h[0] + h[1]) / 2, distance);
    if (distance > runwayRange) continue;
    Space e0 = spaceOf(r.latitude[0], r.longitude[0], h[0], d0), e1 = spaceOf(r.latitude[1], r.longitude[1], h[1], d1);
    if (fmaxf(e0.ahead, e1.ahead) < nearPlane) continue;
    if (!seen(midLat, midLon, (h[0] + h[1]) / 2)) continue;
    float da = e1.ahead - e0.ahead, dr = e1.right - e0.right, length = hypotf(da, dr);
    if (length < 30) continue;
    float ua = da / length, ur = dr / length;  // Along the runway, from the first end.
    float width = (r.widthFt ? r.widthFt : 75) * .3048f;
    Rgb surface = r.surface == 1 ? hardSurface : softSurface;
    // Within 2 NM, a centreline as well, with the vertex room for it: the line to sit on, lined up on
    // the runway or on a short final, where the edges alone run off the sides of the picture.
    int quads = distance < 2 * 1852 && slot + 12 <= levels * levelVertices + runwayVertices ? 3 : 2;
    for (int q = 0; q < quads; q++) {
      // The corners anticlockwise seen from above, as the ground's cells are: left of the first
      // end, right of it, right of the second, left of it. `side` is metres to the right.
      float half = q == 2 ? .3f : width * (q ? .40f : .5f), trim = q == 2 ? fminf(.04f * length, 60.f)
                                                                   : q    ? fminf(.02f * length, 30.f)
                                                                          : 0;
      float along[4] = {trim, trim, length - trim, length - trim}, side[4] = {-half, half, half, -half};
      for (int c = 0; c < 4; c++) {
        int index = slot + q * 4 + c;
        float t = along[c] / length;
        Space& p = ground->space[index];
        p.ahead = e0.ahead + ua * along[c] - ur * side[c];
        p.right = e0.right + ur * along[c] + ua * side[c];
        p.down = e0.down + (e1.down - e0.down) * t;
        Vertex& v = ground->vertex[index];
        if (p.ahead > nearPlane) level(v, p);
        hazed(v, q == 1 ? surface : q ? centreline : runwayEdge, d0 + (d1 - d0) * t);
      }
      uint16_t a = uint16_t(slot + q * 4);
      triangle(a, a + 1, a + 2);
      triangle(a, a + 2, a + 3);
    }
    slot += quads * 4;
    runwaysShown++;
  }
}

// ---- Obstacles ------------------------------------------------------------------------------
// From the card's terrain/obstacles.bin (tools/terrain.py obstacles): the FAA's obstacles at
// least 200 ft tall, sorted by latitude.
struct Obstacle {  // 12 bytes, little-endian, as stored.
  float latitude, longitude;
  uint16_t top;     // Bits 0-14 feet above mean sea level, bit 15 lit.
  uint16_t height;  // Bits 0-11 feet above the ground, bits 12-15 the kind.
};
static_assert(sizeof(Obstacle) == 12, "Obstacle layout");
struct Obstacles {
  const Obstacle* data;
  unsigned count;
};
// Replaced whole when a new file is loaded; the old one is kept, as the worker may be reading it.
Obstacles* obstacleSet = nullptr;
constexpr float obstacleRange = 6 * 1852;
int obstaclesShown = 0;
// The nearest obstacles ahead within 6 NM that reach to within 1,000 ft below the aircraft or
// higher, and that can be seen: the ones worth a look. Lower ones are left off, as clutter.
void addObstacles() {
  Mesh& m = *building;
  m.obstacleCount = obstaclesShown = 0;
  const Obstacles* set = __atomic_load_n(&obstacleSet, __ATOMIC_ACQUIRE);
  if (!set || !set->count) return;
  const Obstacle* data = set->data;
  float band = obstacleRange / (degree * radius);
  unsigned lo = 0, hi = set->count;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    if (data[mid].latitude < eyeLatitude - band)
      lo = mid + 1;
    else
      hi = mid;
  }
  float eyeLon = float(eyeLongitude), shrink = fmaxf(.05f, cosf(float(eyeLatitude) * degree));
  float eyeFt = eyeAltitude / .3048f;
  struct Near {
    unsigned index;
    float distance;
  } near[maxObstacles];
  int n = 0;
  for (unsigned i = lo; i < set->count && data[i].latitude <= eyeLatitude + band; i++) {
    const Obstacle& o = data[i];
    float east = o.longitude - eyeLon;
    east = east > 180 ? east - 360 : east < -180 ? east + 360 : east;
    if (fabsf(east) * shrink > band) continue;
    float topFt = float(o.top & 0x7fff);
    if (topFt < eyeFt - 1000) continue;
    float distance;
    Space p = spaceOf(o.latitude, o.longitude, topFt * .3048f, distance);
    if (distance > obstacleRange || p.ahead < 150 || fabsf(p.right) > p.ahead * 1.5f) continue;
    if (n == maxObstacles && distance >= near[n - 1].distance) continue;
    int at = n < maxObstacles ? n++ : maxObstacles - 1;
    for (; at > 0 && near[at - 1].distance > distance; at--) near[at] = near[at - 1];
    near[at] = {i, distance};
  }
  for (int k = 0; k < n; k++) {
    part("obstacles");
    const Obstacle& o = data[near[k].index];
    float topFt = float(o.top & 0x7fff), top = topFt * .3048f;
    if (!seen(o.latitude, o.longitude, top)) continue;  // Behind the ground.
    // It stands on the ground as drawn, which can differ from the survey's by a few metres.
    float ground = heightAt(o.latitude, o.longitude);
    if (!isfinite(ground)) ground = top - (o.height & 4095) * .3048f;
    if (ground > top - 10) ground = top - 10;
    float d;
    Space t = spaceOf(o.latitude, o.longitude, top, d), b = spaceOf(o.latitude, o.longitude, ground, d);
    ObstacleAt& a = m.obstacle[m.obstacleCount++];
    a.x = focal * t.right / t.ahead;
    a.topY = focal * t.down / t.ahead;
    a.y = focal * b.down / b.ahead;
    a.warning = topFt >= eyeFt - 100;
  }
  obstaclesShown = m.obstacleCount;
}
int airWallsShown = 0, airWallsWanted = 0;       // Pieces handed over, and pieces that could have stood.
uint32_t airWallMicros = 0, airWallBuilds = 0;  // For the panel's PANEL AIR line.
// ---- Airspace in the view -------------------------------------------------------------------
// The airspace about the aircraft stands in the outside view as walls of light: each side of its
// outline from its floor to its ceiling, where the altimeter puts them. The worker picks what is
// worth standing (what is told of, and every sector of it; then the nearest that takes a clearance
// or is to be kept out of, near the aircraft's height), walks its outlines, cuts them to the view
// and to the skyline of the ground before them, keeps the nearest pieces, and hands the drawing
// core their posts in the mesh's own frame. Heights are the altimeter's: an airspace's floor is flown by it, so the walls stand
// against the aircraft where it reads, not where the GPS has them.
// The worker's own room for the walls, taken from PSRAM once: every piece that could stand, before
// the nearest are kept; and the ground's skyline about the eye, which says how much of a wall the
// ground before it leaves to be seen.
constexpr int airCandidates = 640, airSkyColumns = 96, airSkyRings = 22, airSkyReads = 16;
struct AirScratch {
  AirWallAt piece[airCandidates];
  float key[airCandidates], sorted[airCandidates];
  // The ground's height, less the earth's drop, at each ring of each bearing, as it was read from where
  // the eye then was; and for this build, the lowest sight line that clears the ground out to each ring.
  float height[airSkyColumns][airSkyRings], low[airSkyColumns][airSkyRings];
  double fromLatitude[airSkyColumns], fromLongitude[airSkyColumns];
  uint32_t readAt[airSkyColumns];
  bool read[airSkyColumns], lowNow[airSkyColumns];
};
AirScratch* airScratch = nullptr;
float airSkyRingM[airSkyRings];  // 300 m, and a quarter farther each time: past 20 NM at the last.
int airSkyRead = 0;              // Ground heights read for the skyline in the last build, for the checks.
// The skyline, brought up to this build. A bearing's ground is read again once the eye has moved on from
// where it was read, or after a couple of seconds (ground not yet off the card when it was read is there
// by then), the stalest first and a few a build: reading every bearing every build asked the store for
// the ground twenty times as often as the rest of the worker's job together. A bearing never read, or
// read from more than 600 m away, hides nothing.
inline void airSkyline(AirScratch& z, double perNorth, double perEast, float side, uint32_t now) {
  const float turn = 6.2831853f, width = turn / airSkyColumns;
  if (!airSkyRingM[0])
    for (int k = 0; k < airSkyRings; k++) airSkyRingM[k] = 300 * powf(1.26f, float(k));
  float heading = atan2f(eyeSin, eyeCos), half = atanf(side) + width;
  int first = int(floorf((heading - half) / width)), count = int(ceilf(2 * half / width)) + 1;
  if (count > airSkyColumns) count = airSkyColumns;
  memset(z.lowNow, 0, sizeof(z.lowNow));
  float moved[airSkyColumns], stale[airSkyColumns];  // Metres; and metres with 50 m for each second since.
  for (int i = 0; i < count; i++) {
    int c = ((first + i) % airSkyColumns + airSkyColumns) % airSkyColumns;
    float north = float((eyeLatitude - z.fromLatitude[c]) / perNorth), east = float(wrap(eyeLongitude - z.fromLongitude[c]) / perEast);
    moved[i] = z.read[c] ? sqrtf(north * north + east * east) : 1e9f;
    stale[i] = z.read[c] ? moved[i] + (now - z.readAt[c]) * .05f : 1e9f;
  }
  airSkyRead = 0;
  for (int n = 0; n < airSkyReads; n++) {
    int most = -1;
    for (int i = 0; i < count; i++)
      if (stale[i] > 100 && (most < 0 || stale[i] > stale[most])) most = i;
    if (most < 0) break;
    int c = ((first + most) % airSkyColumns + airSkyColumns) % airSkyColumns;
    float bearing = c * width, bn = cosf(bearing), be = sinf(bearing);
    for (int k = 0; k < airSkyRings; k++) {
      float d = airSkyRingM[k], ground = heightAt(eyeLatitude + double(d * bn) * perNorth, eyeLongitude + double(d * be) * perEast);
      z.height[c][k] = isfinite(ground) ? ground - d * d / (2 * sightRadius) : NAN;  // Unknown ground hides nothing.
      airSkyRead++;
    }
    z.fromLatitude[c] = eyeLatitude, z.fromLongitude[c] = eyeLongitude;
    z.readAt[c] = now;
    z.read[c] = true;
    moved[most] = stale[most] = 0;
  }
  for (int i = 0; i < count; i++) {
    int c = ((first + i) % airSkyColumns + airSkyColumns) % airSkyColumns;
    if (!z.read[c] || moved[i] > 600) continue;
    float lowest = 1e9f;
    for (int k = 0; k < airSkyRings; k++) {
      if (isfinite(z.height[c][k])) lowest = fminf(lowest, (eyeAltitude - z.height[c][k]) / airSkyRingM[k]);
      z.low[c][k] = lowest;
    }
    z.lowNow[c] = true;
  }
}
// The ground's skyline on the way to a point `north` and `east` metres from the eye, as metres down
// for each metre out: nothing of a wall below it is seen. Between the two bearings beside it.
inline float airSkyAt(const AirScratch& z, float north, float east, float distance) {
  if (distance < airSkyRingM[0] + 150) return 1e9f;
  const float turn = 6.2831853f, width = turn / airSkyColumns;
  float bearing = atan2f(east, north);
  if (bearing < 0) bearing += turn;
  float at = bearing / width, part = at - floorf(at);
  int c0 = int(at) % airSkyColumns, c1 = (c0 + 1) % airSkyColumns;
  // The rings wholly before the point: its own ground is where it stands, not what hides it.
  int k = int(logf((distance - 150) / 300) / logf(1.26f));
  if (k >= airSkyRings) k = airSkyRings - 1;
  float a = z.lowNow[c0] ? z.low[c0][k] : 1e9f, b = z.lowNow[c1] ? z.low[c1][k] : 1e9f;
  if (!z.lowNow[c0]) return b;
  if (!z.lowNow[c1]) return a;
  return a + (b - a) * part;
}
void addAirspace(const Request& q) {
  using namespace airspace;
  Mesh& m = *building;
  m.airWallCount = 0;
  m.airGate.on = m.airGate.keepOut = false;
  const Store* s = store();
  airWallsShown = 0;
  if (!q.air.on || !s) return;
  if (!airScratch) {
    airScratch = static_cast<AirScratch*>(psram::take(sizeof(AirScratch)));
    if (!airScratch) return;
    memset(static_cast<void*>(airScratch), 0, sizeof(AirScratch));
  }
  AirScratch& z = *airScratch;
  uint32_t started = micros();
  const float metre = .3048f, eyeFt = isfinite(q.air.altFt) ? q.air.altFt : eyeAltitude / metre;
  const float lift = eyeAltitude - eyeFt * metre;  // From the altimeter's heights to the mesh's.
  const float groundFt = isfinite(m.ground) ? m.ground / metre : 0;
  const double perNorth = 1 / (double(degree) * radius), perEast = perNorth / fmax(.05, cos(eyeLatitude * double(degree)));
  // What stands: looked up twice a second, or when what is told of changes. The nearest by their
  // outlines, since it is an outline that stands in the view: the airspace told of first, its other
  // sectors as if at half their distance.
  static uint32_t chosen[airChosen];
  static uint8_t chosenFlags[airChosen];
  static int chosenCount = 0;
  static uint32_t chosenAt = 0, chosenSubject = 0;
  static bool chosenTold = false;
  static const Store* chosenOf = nullptr;
  if (chosenOf != s || q.at - chosenAt > 500 || chosenTold != q.air.told || chosenSubject != q.air.subject) {
    chosenOf = s;
    chosenAt = q.at;
    chosenTold = q.air.told;
    chosenSubject = q.air.subject;
    chosenCount = 0;
    float key[airChosen];
    bool told = q.air.told && q.air.subject < s->count;
    double reach = airSubjectReach * 1852 * perNorth, reachEast = airSubjectReach * 1852 * perEast;
    int32_t eyeLat = int32_t(lround(eyeLatitude * 1e6)), eyeLon = int32_t(lround(eyeLongitude * 1e6));
    within(*s, int32_t((eyeLatitude - reach) * 1e6), int32_t((eyeLongitude - reachEast) * 1e6), int32_t((eyeLatitude + reach) * 1e6),
           int32_t((eyeLongitude + reachEast) * 1e6), [&](uint32_t i, const Record& r) {
             if (!matters(r.kind)) return;
             bool subject = told && related(*s, q.air.subject, i), itself = told && i == q.air.subject;
             float reachNm = subject ? airSubjectReach : airReach;
             // To the nearest of its box first, as far as the eye is outside it: most are out of reach by that.
             double lat = fmin(fmax(eyeLatitude, r.south * 1e-6), r.north * 1e-6), lon = fmin(fmax(eyeLongitude, r.west * 1e-6), r.east * 1e-6);
             float north = float((lat - eyeLatitude) / perNorth), east = float((lon - eyeLongitude) / perEast);
             if (sqrtf(north * north + east * east) / 1852 > reachNm) return;
             // Near the aircraft's height: a shelf a mile overhead is not in the windscreen. What is
             // told of stands whatever its height, and its other sectors from a little farther off.
             float band = subject ? 6000 : 3500;
             if (!itself && (floorAt(r, groundFt) > eyeFt + band || ceilingAt(r, groundFt) < eyeFt - band)) return;
             float nm = edgeNm(*s, r, eyeLat, eyeLon);
             if (nm > reachNm) return;
             float rank = itself ? -1 : subject ? nm * .5f : nm;
             if (chosenCount == airChosen && rank >= key[chosenCount - 1]) return;
             int at = chosenCount < airChosen ? chosenCount++ : airChosen - 1;
             for (; at > 0 && key[at - 1] > rank; at--) key[at] = key[at - 1], chosen[at] = chosen[at - 1], chosenFlags[at] = chosenFlags[at - 1];
             key[at] = rank;
             chosen[at] = i;
             chosenFlags[at] =
               uint8_t((subject ? AirWallAt::Subject : 0) | (itself ? AirWallAt::Told : 0) | (keepOut(r.kind) ? AirWallAt::KeepOut : 0));
           });
  }
  const float near = 120, side = 1.9f;
  if (chosenCount) airSkyline(z, perNorth, perEast, side, q.at);
  // A post of a wall: where it is, and how much of it the ground before it leaves to be seen.
  struct Post {
    Space top, foot;
    float distance, sky;
    bool rib;
  };
  auto post = [&](float north, float east, float topM, float footM, bool onGround, bool rib) {
    Post p;
    double latitude = eyeLatitude + north * perNorth, longitude = eyeLongitude + east * perEast;
    p.rib = rib;
    if (onGround) {
      float under = heightAt(latitude, longitude);
      footM = isfinite(under) ? under : isfinite(m.ground) ? m.ground : 0;
      if (footM > topM - 5) footM = topM - 5;
    }
    p.top = spaceOf(latitude, longitude, topM, p.distance);
    p.foot = spaceOf(latitude, longitude, footM, p.distance);
    p.sky = airSkyAt(z, north, east, p.distance);
    return p;
  };
  // `footCut`: the ground hides its foot, so what is drawn there is the skyline and not a floor.
  auto level = [&](const Post& p, float& x, float& top, float& foot, bool& footCut) {
    // Ten metres of slack, as a runway on a rise has: a wall's foot on the ground it stands on is seen.
    float cut = p.sky * p.distance + 10, down = fminf(p.foot.down, cut), up = fminf(p.top.down, down);
    footCut = p.foot.down > cut;
    x = focal * p.top.right / p.top.ahead;
    // Kept within a few screens of the middle: the drawing core's sums stay small.
    top = fmaxf(-4000, fminf(4000, focal * up / p.top.ahead));
    foot = fmaxf(-4000, fminf(4000, focal * down / p.foot.ahead));
    return p.top.down < cut;  // Something of it stands over the skyline.
  };
  int count = 0;  // Pieces that could stand: z.piece, each with how near it is in z.key.
  for (int c = 0; c < chosenCount && count < airCandidates; c++) {
    part("airspace");  // Each airspace: a pause between them on a long request.
    const Record& r = s->records[chosen[c]];
    bool subject = chosenFlags[c] & AirWallAt::Subject, surface = fromSurface(r);
    float reachM = (subject ? airSubjectReach : airReach) * 1852;
    // Kept before others as far off: the one told of as if at a quarter of its distance, its sectors at six tenths.
    float favour = chosenFlags[c] & AirWallAt::Told ? .25f : subject ? .6f : 1;
    // Its limits, as heights in the mesh: a limit over the ground is over the ground under the
    // aircraft, as it is for what is told. One with no ceiling stands as high as the view goes, with no rail.
    bool ceiling = !(r.flags & NoCeiling);
    float topM = (ceiling ? ceilingAt(r, groundFt) : eyeFt + 30000) * metre + lift, footM = floorAt(r, groundFt) * metre + lift;
    if (topM <= footM) continue;
    uint8_t flags = uint8_t(chosenFlags[c] | (ceiling ? AirWallAt::Ceiling : 0) | (surface ? AirWallAt::Ground : AirWallAt::Floor));
    const int32_t* g = s->geometry + r.geometry / 4;
    for (unsigned ring = 0; ring < r.rings && count < airCandidates; ring++) {
      uint32_t n = uint32_t(*g++);
      const int32_t* ringAt = g;
      g += 2 * n;
      if (n < 3) continue;
      auto place = [&](uint32_t i, float& north, float& east) {
        north = float((ringAt[2 * (i % n)] * 1e-6 - eyeLatitude) / perNorth);
        east = float(wrap(ringAt[2 * (i % n) + 1] * 1e-6 - eyeLongitude) / perEast);
      };
      float along = 0, an, ae, bn, be;
      place(0, an, ae);
      place(1, bn, be);
      // A corner: the outline turns more than 40 degrees there.
      auto turns = [](float n0, float e0, float n1, float e1) {
        float l0 = sqrtf(n0 * n0 + e0 * e0), l1 = sqrtf(n1 * n1 + e1 * e1);
        return l0 > 1 && l1 > 1 && n0 * n1 + e0 * e1 < .766f * l0 * l1;
      };
      float zn, ze;
      place(n - 1, zn, ze);
      bool cornerA = turns(an - zn, ae - ze, bn - an, be - ae);
      bool have = false;  // `last` is a post already levelled, the start of the next piece.
      float lastX = 0, lastTop = 0, lastFoot = 0, lastM = 0;
      bool lastSeen = false, lastRib = false, lastCut = false;
      float lastT = -1;  // Where on this side the last post stands; under 0, on a side before it.
      bool startRib = false;  // The ring's first corner has its rib: the side that closes the ring does not stand it again.
      float ribAt = -1e9f;  // Along the outline: a corner's rib stands only clear of the last one.
      float ribX = 1e9f, ribTop = 1e9f;  // And in the view: a wall seen end on is not a fence of them.
      auto clearOfLast = [&](float x, float top) {
        if (fabsf(x - ribX) < 22 && fabsf(top - ribTop) < 22) return false;
        ribX = x, ribTop = top;
        return true;
      };
      for (uint32_t i = 0; i < n && count < airCandidates; i++, an = bn, ae = be) {
        lastT = lastT == 1 ? 0 : -1;  // The last post stands at this side's start, or somewhere before it.
        place(i + 1, bn, be);
        float cn, ce;
        place(i + 2, cn, ce);
        float dn = bn - an, de = be - ae, length = sqrtf(dn * dn + de * de);
        bool corner = cornerA, cornerB = turns(dn, de, cn - bn, ce - be);
        cornerA = cornerB;
        if (length < 1) continue;
        // The side, cut to what is before the eye, inside the view's sides and within reach.
        float t0 = 0, t1 = 1;
        auto cutBy = [&](float a, float b) {  // Keep where a + (b - a) t >= 0.
          if (a < 0 && b < 0) return false;
          if (a < 0) t0 = fmaxf(t0, a / (a - b));
          if (b < 0) t1 = fminf(t1, a / (a - b));
          return t0 < t1;
        };
        float aAhead = an * eyeCos + ae * eyeSin, aRight = ae * eyeCos - an * eyeSin;
        float bAhead = bn * eyeCos + be * eyeSin, bRight = be * eyeCos - bn * eyeSin;
        bool in = cutBy(aAhead - near, bAhead - near) && cutBy(side * aAhead - aRight, side * bAhead - bRight) &&
                  cutBy(side * aAhead + aRight, side * bAhead + bRight);
        // Within reach: where the side is inside the circle of it, and no farther. A long side with one
        // end in reach is not walked to its other end.
        if (in) {
          float qa = length * length, qb = 2 * (an * dn + ae * de), qc = an * an + ae * ae - reachM * reachM, disc = qb * qb - 4 * qa * qc;
          in = disc > 0;
          if (in) {
            float root = sqrtf(disc);
            t0 = fmaxf(t0, (-qb - root) / (2 * qa));
            t1 = fminf(t1, (-qb + root) / (2 * qa));
            in = t0 < t1;
          }
        }
        if (!in) {
          have = false;
          along += length;
          continue;
        }
        // A rib every mile of the outline, every two from 6 NM and every four from 12: some 50 px apart or more.
        float u = fmaxf(t0, fminf(t1, -(an * dn + ae * de) / (length * length)));
        float nearest = sqrtf((an + dn * u) * (an + dn * u) + (ae + de * u) * (ae + de * u));
        float spacing = nearest < 6 * 1852 ? 1852 : nearest < 12 * 1852 ? 3704 : 7408;
        float from = t0;
        if (!have || t0 > 0) have = false;
        while (from < t1 - 1e-4f && count < airCandidates) {
          // To the next rib along the outline, or the end of what is kept.
          float at = along + from * length, next = (floorf(at / spacing + 1e-3f) + 1) * spacing;
          float to = fminf(t1, (next - along) / length);
          if (to <= from) to = t1;
          bool rib = to < t1 || (t1 == 1 && cornerB && along + length - ribAt > spacing * .75f && !(i == n - 1 && startRib));
          if (rib) ribAt = along + to * length;
          auto at3 = [&](float t, bool isRib) { return post(an + dn * t, ae + de * t, topM, footM, surface, isRib); };
          if (!have) {
            bool first = from == 0 && corner && along - ribAt > spacing * .75f;
            if (first) ribAt = along;
            if (first && i == 0) startRib = true;
            Post a = at3(from, first);
            if (a.top.ahead < near * .5f) break;
            lastSeen = level(a, lastX, lastTop, lastFoot, lastCut);
            lastM = a.distance;
            lastRib = a.rib && clearOfLast(lastX, lastTop);
            lastT = from;
            have = true;
          }
          Post b = at3(to, rib);
          float x, top, foot;
          // A piece a few pixels long joins the next: an arc is a few sides, not a hundred.
          float roughX = focal * b.top.right / b.top.ahead, roughTop = focal * b.top.down / b.top.ahead;
          bool last = to >= t1 - 1e-4f;
          if (!rib && !(last && (t1 < 1 || i == n - 1)) && fabsf(roughX - lastX) < 7 && fabsf(roughTop - lastTop) < 7) {
            from = to;
            continue;
          }
          bool cutB, seenB = level(b, x, top, foot, cutB);
          rib = rib && clearOfLast(x, top);
          // A post as it is levelled: where it is in the view, how far, and what the ground leaves of it.
          struct End {
            float x, top, foot, m;
            bool seen, cut;
          };
          auto put = [&](const End& e0, bool rib0, const End& e1, bool rib1) {
            if (!(e0.seen || e1.seen) || count >= airCandidates) return false;
            AirWallAt& w = z.piece[count];
            w.x[0] = e0.x, w.top[0] = e0.top, w.foot[0] = e0.foot;
            w.x[1] = e1.x, w.top[1] = e1.top, w.foot[1] = e1.foot;
            w.flags = uint8_t(flags | (rib0 ? AirWallAt::Rib0 : 0) | (rib1 ? AirWallAt::Rib1 : 0));
            // A foot the ground hides is the skyline's line, not a floor's or the ground's: no rail there.
            // Nor along a top that goes behind the ground.
            if (e0.cut || e1.cut) w.flags &= uint8_t(~(AirWallAt::Floor | AirWallAt::Ground));
            if (!e0.seen || !e1.seen) w.flags &= uint8_t(~AirWallAt::Ceiling);
            // Full strength to 3 NM, a third of it at the reach.
            float nm = fminf(e0.m, e1.m) / 1852, reachNm = reachM / 1852;
            w.strength = uint8_t(lroundf(32 * fmaxf(.3f, fminf(1, 1 - .7f * (nm - 3) / fmaxf(1, reachNm - 3)))));
            z.key[count++] = nm * favour;
            return true;
          };
          End e0{lastX, lastTop, lastFoot, lastM, lastSeen, lastCut}, e1{x, top, foot, b.distance, seenB, cutB};
          bool stands = lastSeen || seenB, drawn = false;
          // One end's foot, or its top, behind the ground and the other's in view: the piece is cut where it
          // goes behind, so the rail is kept along what is seen of it and not lost for the whole piece.
          bool byFoot = lastCut != cutB, byTop = lastSeen != seenB;
          if (stands && lastT >= 0 && (byFoot || byTop) && count + 1 < airCandidates) {
            float lo = lastT, hi = to;
            End l = e0, h = e1;
            for (int halving = 0; halving < 3; halving++) {
              float t = (lo + hi) / 2;
              Post p = at3(t, false);
              End e;
              e.seen = level(p, e.x, e.top, e.foot, e.cut);
              e.m = p.distance;
              if (byFoot ? e.cut == lastCut : e.seen == lastSeen) lo = t, l = e;
              else hi = t, h = e;
            }
            // The last point of it found in view: on the last post's side when that is the end in view.
            bool lastInView = byFoot ? !lastCut : lastSeen;
            const End& v = lastInView ? l : h;
            if (lastInView ? lo > lastT : hi < to) {
              put(e0, lastRib, v, false);
              drawn = put(v, false, e1, rib);
            } else {
              drawn = put(e0, lastRib, e1, rib);
            }
          } else if (stands) {
            drawn = put(e0, lastRib, e1, rib);
          }
          // This post's rib is drawn with the piece that ends at it: the next piece does not draw it again.
          lastX = x, lastTop = top, lastFoot = foot, lastSeen = seenB, lastCut = cutB, lastM = b.distance, lastRib = rib && !drawn;
          lastT = to;
          from = to;
        }
        if (t1 < 1) have = false;
        along += length;
      }
    }
  }
  // The nearest of them, as many as the drawing core is handed: where there are more, as inside a
  // city's Class B, it is the farthest walls that are left out.
  float limit = 1e30f;
  if (count > maxAirWalls) {
    memcpy(z.sorted, z.key, sizeof(float) * size_t(count));
    std::nth_element(z.sorted, z.sorted + maxAirWalls - 1, z.sorted + count);
    limit = z.sorted[maxAirWalls - 1];
  }
  bool toldStands = false;
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < count && m.airWallCount < maxAirWalls; i++)
      if (pass ? z.key[i] == limit : z.key[i] < limit) {
        m.airWall[m.airWallCount++] = z.piece[i];
        toldStands |= bool(z.piece[i].flags & AirWallAt::Told);
      }
  airWallsWanted = count;
  // Where the path goes into what is told of: a mark on its wall, while a wall of it stands; or where
  // the path goes through its floor or its top, where there is no wall to stand on.
  if (q.air.gate && (toldStands || q.air.gateThrough)) {
    float d;
    float h = q.air.gateFt * metre + lift;
    Space p = spaceOf(q.air.gateLatitude, q.air.gateLongitude, h, d);
    if (p.ahead > near && fabsf(p.right) < side * p.ahead && seen(q.air.gateLatitude, q.air.gateLongitude, h)) {
      m.airGate.on = true;
      m.airGate.keepOut = q.air.gateKeepOut;
      m.airGate.x = focal * p.right / p.ahead;
      m.airGate.y = focal * p.down / p.ahead;
    }
  }
  airWallsShown = m.airWallCount;
  airWallMicros += micros() - started;
  airWallBuilds++;
}

// The ground of a started build, its runways, as the mesh. False while the outermost window
// is not whole: the horizon must not be missing, so nothing is drawn until it is.
HOT bool buildView(const Request& q) {
  if (!ground->window[coarseLevel].complete) return false;
  part("vertices");
  uint32_t started = micros();
  red = q.warning;
  middleY = -fmaxf(-90, fminf(90, q.pitch)) * PPD;
  memset(ground->place, 0xff, sizeof(ground->place));
  double latitude = q.latitude, longitude = q.longitude;
  float altitude = q.altitude, hs = eyeSin, hc = eyeCos;
  vertexCount = levels * levelVertices + runwayVertices;
  verticesInView = 0;
  for (int k = fineLevel; k <= coarseLevel; k++) {
    const Window& w = ground->window[k];
    float spacing = base * float(1 << k) / 3600;  // Degrees.
    float margin = 4 * spacing * degree * radius;
    // The mottle, in the finest window only: it fades out before that window's edge, and where
    // its cells look smaller than about two degrees, so no level boundary or far ground shows it.
    float cellMetres = spacing * degree * radius, reach = cellMetres * (across / 2);
    float east[across];
    for (int j = 0; j < across; j++)
      east[j] = float(wrap(-180 + (windowCol[k] + j) * double(spacing) - longitude)) * degree * radius;
    for (int i = 0; i < across; i++) {
      double lat = 90 - (windowRow[k] + i) * double(spacing);
      float north = float(lat - latitude) * degree * radius, shrink = cosf(float(lat) * degree);
      for (int j = 0; j < across; j++) {
        int index = k * levelVertices + i * across + j;
        float e = east[j] * shrink, d2 = e * e + north * north;
        float h = metres(w.height[i][j]);
        Space& s = ground->space[index];
        s.ahead = north * hc + e * hs;
        s.right = e * hc - north * hs;
        // Well outside the view, with room for a triangle that is partly in it: left out.
        if (s.ahead < -margin || fabsf(s.right) > s.ahead * 2.4f + margin) {
          s.ahead = -1e30f;
          continue;
        }
        s.down = altitude - h + d2 / (2 * sightRadius);
        verticesInView++;
        Vertex& v = ground->vertex[index];
        if (s.ahead > nearPlane) level(v, s);
        float distance = sqrtf(d2), grain = 1;
        if (k == fineLevel) {
          float slant = sqrtf(d2 + s.down * s.down) + 1;
          float strength = smooth(.02f, .05f, cellMetres / slant) * (1 - smooth(.5f, .8f, distance / reach));
          if (strength > 0) grain = 1 + .14f * strength * mottle(windowRow[k] + i, windowCol[k] + j);
        }
        colour(v, w.height[i][j], w.light[i][j], h - altitude, distance, grain);
      }
    }
  }
  uint32_t listed = micros();
  vertexMicros += listed - started;
  double eyeRow0 = (90 - latitude) * 3600 / base, eyeCol0 = (longitude + 180) * 3600 / base;
  for (int k = coarseLevel; k >= fineLevel; k--) {
    double scale = exp2(-k);
    int holeRow = 0, holeCol = 0, holeSize = 0;
    if (k > fineLevel) {
      // The hole is a cell smaller all round than the finer window, which is drawn over the
      // overlap. The finer edge bends a little off the coarse one with the earth's curvature,
      // and the overlap fills the hairline cracks that would leave.
      holeRow = int(windowRow[k - 1] / 2 - windowRow[k]) + 1;
      holeCol = int(windowCol[k - 1] / 2 - windowCol[k]) + 1;
      holeSize = cells / 2 - 2;
    }
    part("triangles");
    listCells(k, float(eyeRow0 * scale - windowRow[k]), float(eyeCol0 * scale - windowCol[k]), holeRow, holeCol, holeSize);
  }
  part("runways");
  addRunways();
  part("obstacles");
  addObstacles();
  listMicros += micros() - listed;
  triangleCount = building->triangleCount;
  building->active = true;
  return true;
}
// A sign over an aerodrome, for the drawing core to place on the screen.
// Whether it was put up.
inline bool addSign(const char* ident, double latitude, double longitude, float height, bool navigation) {
  Mesh& m = *building;
  if (m.signCount >= meshSigns || !m.active || !isfinite(height)) return false;
  float distance;
  Space p = spaceOf(latitude, longitude, height, distance);
  if (p.ahead < 400 || fabsf(p.right) > p.ahead * 1.3f) return false;  // Behind, beside or under the aircraft.
  SignAt& g = m.sign[m.signCount++];
  g.x = focal * p.right / p.ahead;
  g.y = focal * p.down / p.ahead;
  strncpy(g.ident, ident, sizeof(g.ident) - 1);
  g.ident[sizeof(g.ident) - 1] = 0;
  g.navigation = navigation;
  g.hidden = !seen(latitude, longitude, height);
  return true;
}

// ---- Terrain ahead --------------------------------------------------------------------------
// Each second of the next minute is checked at three points across a corridor that widens
// ahead, following the present turn, against the windows: 90 m cells near the aircraft,
// coarser further out; and against the masts and towers in the corridor, at their tops. On the
// worker, after the windows are refreshed.
// An aerodrome's own ground raises no alert: the path of a landing meets it on purpose.
// The caution and the warning each follow the present climb, or a descent that levels off:
// on at the present rate for the margin's lead, then a pull of a quarter g to level flight.
// The caution comes where that path is within the phase's clearance of the ground, the
// warning where the later level-off of a pilot's reaction would not keep the recovery margin.
struct Keepout {
  double latitude, longitude;
  float radius, ground;  // Metres.
};
// A runway's final that the path ahead is about to join (joiningFinal): `metres` along the track to where it
// meets the extended centreline, and the runway's true course from there. The caution's and the warning's
// path turn onto it there instead of flying on straight across it.
struct JoinFinal {
  float metres = NAN, course = 0;
};
inline Ahead lookAhead(double latitude, double longitude, float altitude, float track, float turnRate,
                       float speed, float climb, const Keepout* keep, int keeps,
                       const clearance::Margins& margin = clearance::Margins{},
                       const Escape& escape = Escape{}, const JoinFinal& join = JoinFinal{},
                       int horizonS = 60) {
  Ahead a;
  a.speed = speed;
  if (!fetch || !ground || !(speed > 0)) return a;
  bool whole = true;
  constexpr float metresPerDegree = 111320;
  // The height of the path `t` seconds on, levelling off after `lead` seconds of descent.
  float sink = fmaxf(0, -climb), stopS = sink / clearance::pullMps2;
  // A climb above the one the aircraft can keep (the manual's here, `escape.climb`) is a zoom: it trades
  // speed, which lasts seconds, not the minute. Followed for the minute, a pull to 2,500 fpm at the CN Tower
  // cleared the caution 3 s on, and it came back as the speed went. The excess fades as the speed above the
  // climb speed's is spent: as long as that kinetic height lasts at the excess rate, from 2 s to 20.
  float kept = climb, excess = 0, zoomS = 1;
  if (escape.speed > 0 && escape.climb >= 0 && climb > escape.climb) {
    kept = escape.climb;
    excess = climb - kept;
    float spare = fmaxf(0, speed * speed - escape.speed * escape.speed) / (2 * 9.81f);
    zoomS = fminf(20, fmaxf(2, spare / excess));
  }
  auto risen = [&](float t) { return kept * t + excess * zoomS * (1 - expf(-t / zoomS)); };
  // The climb-out of imminent impact keeps a climb steeper than its 6 degrees only as far as it can be kept.
  float outClimb =
      excess > 0 ? fmaxf(kept, fminf(climb, speed * tanf(clearance::climbOutDeg * degree))) : climb;
  auto levelled = [&](float t, float lead) {
    if (climb >= 0) return altitude + risen(t);
    float pulling = fminf(fmaxf(t - lead, 0), stopS);
    return altitude - sink * fminf(t, lead) - (sink - .5f * clearance::pullMps2 * pulling) * pulling;
  };
  // Taking off or landing: within half as far again as an aerodrome's own ground and below
  // 400 ft above it, nothing is looked for, as a TAWS does near a runway. A climb that has
  // not begun would otherwise meet the ground past the aerodrome.
  for (int j = 0; j < keeps; j++) {
    float dy = float(latitude - keep[j].latitude) * metresPerDegree;
    float dx = float(wrap(longitude - keep[j].longitude)) * metresPerDegree * cosf(float(latitude) * degree);
    float reach = keep[j].radius * 1.5f;
    if (dx * dx + dy * dy < reach * reach && altitude < keep[j].ground + 122) {
      a.known = true;
      return a;
    }
  }
  float turn = fmaxf(-3, fminf(3, isfinite(turnRate) ? turnRate : 0));
  // The masts and towers the next minute could reach, whose tops come within the caution's
  // clearance of the lowest the path could be: north and east of the aircraft, and their
  // tops, in metres.
  struct Mast {
    float north, east, top;
    float away() const { return north * north + east * east; }
  } mast[32], behind[32];
  int masts = 0, behinds = 0;
  // Of more than 32, the 32 nearest are kept. The store is in order of latitude, and the first 32 met were
  // kept: over a city or a wind farm those are the most southerly in reach, not the ones in the way.
  auto keepNearest = [](Mast* list, int& count, const Mast& m) {
    if (count < 32) {
      list[count++] = m;
      return;
    }
    int farthest = 0;
    for (int j = 1; j < 32; j++)
      if (list[j].away() > list[farthest].away()) farthest = j;
    if (m.away() < list[farthest].away()) list[farthest] = m;
  };
  if (const Obstacles* set = __atomic_load_n(&obstacleSet, __ATOMIC_ACQUIRE)) {
    // As far as the faster of the path and the climb out of it, which is flown at the climb speed.
    float reach = fmaxf(speed, escape.speed) * horizonS + 500, band = reach / metresPerDegree;
    float shrink = fmaxf(.05f, cosf(float(latitude) * degree));
    // The lowest the path could be, or the escape's glide, whichever is lower.
    float reserve = fmaxf(margin.cautionM, margin.warningM);
    float lowest = fminf(altitude - clearance::levelOffLoss(sink, margin.cautionLeadS) - reserve,
                         altitude + fminf(0, escape.climb) * 60 - 45);
    float aheadNorth = cosf(track * degree), aheadEast = sinf(track * degree);
    unsigned lo = 0, hi = set->count;
    while (lo < hi) {
      unsigned mid = (lo + hi) / 2;
      if (set->data[mid].latitude < latitude - band)
        lo = mid + 1;
      else
        hi = mid;
    }
    for (unsigned i = lo; i < set->count && set->data[i].latitude <= latitude + band; i++) {
      const Obstacle& o = set->data[i];
      float top = float(o.top & 0x7fff) * .3048f;
      if (top < lowest) continue;
      float de = float(wrap(o.longitude - longitude)) * metresPerDegree * shrink;
      float dn = float(o.latitude - latitude) * metresPerDegree;
      if (fabsf(de) > reach) continue;
      // Behind: the path turns a quarter of the way round at most, so never comes back, but the
      // escape's half turn does. Those ahead come first; those behind fill what room is left.
      if (dn * aheadNorth + de * aheadEast < -1000) {
        keepNearest(behind, behinds, {dn, de, top});
        continue;
      }
      keepNearest(mast, masts, {dn, de, top});
    }
    // The nearest of those behind first, into the room left.
    if (escape.speed > 0)
      while (masts < 32 && behinds) {
        int nearest = 0;
        for (int j = 1; j < behinds; j++)
          if (behind[j].away() < behind[nearest].away()) nearest = j;
        mast[masts++] = behind[nearest];
        behind[nearest] = behind[--behinds];
      }
  }
  // The ground under one point of a path, metres: the highest of three points across the corridor
  // there, and of the masts standing near it, between this point and the last one `step` metres back,
  // so as wide along the path as half of that. `byMast`: a mast set it. -1e9 where nothing could be
  // read, and `read` falls for each point that could not.
  auto groundAt = [&](float north, float east, float sn, float cs, float half, float step, bool& byMast, bool& read) {
    float ground = -1e9f;
    for (int k = -1; k <= 1; k++) {
      double lat = latitude + (north - k * half * sn) / metresPerDegree;
      double lon = longitude + (east + k * half * cs) / (metresPerDegree * cosf(float(lat) * degree));
      float h = heightAt(lat, lon);
      if (!isfinite(h)) {
        read = false;
        continue;
      }
      bool own = false;
      for (int j = 0; j < keeps && !own; j++) {
        float dy = float(lat - keep[j].latitude) * metresPerDegree;
        float dx = float(wrap(lon - keep[j].longitude)) * metresPerDegree * cosf(float(lat) * degree);
        own = dx * dx + dy * dy < keep[j].radius * keep[j].radius && h < keep[j].ground + 45;
      }
      if (!own) ground = fmaxf(ground, h);
    }
    float terrainGround = ground, near = fmaxf(half, step * .6f) + 30;
    for (int j = 0; j < masts; j++) {
      float dn = mast[j].north - north, de = mast[j].east - east;
      if (dn * dn + de * de < near * near) ground = fmaxf(ground, mast[j].top);
    }
    byMast = ground > terrainGround;
    return ground;
  };
  // The corridor widens ahead, and more in a turn (TSO-C151c Appendix 1 §3.1: the search volume "should
  // expand as necessary to accommodate turning flight"): a turn's rate is not held to the degree, and what
  // it is out by moves the path sideways with the square of the time. Half as wide again at 1.5 degrees a
  // second, twice as wide at the standard rate's 3 and beyond. Not onto a final being joined: that path is
  // the runway's own line.
  float widening = isfinite(join.metres) ? 0 : .05f * fminf(1, fabsf(turn) / 3);
  float north = 0, east = 0;
  for (int t = 1; t <= horizonS; t++) {
    // Along the turn, a quarter of the way round at most; or on to a final being joined, and down it.
    float heading = (track + fmaxf(-90, fminf(90, turn * t))) * degree;
    if (isfinite(join.metres)) heading = (speed * t < join.metres ? track : join.course) * degree;
    float sn = sinf(heading), cs = cosf(heading);
    north += speed * cs;
    east += speed * sn;
    float half = 60 + speed * t * (.05f + widening);
    bool byMast = false;
    float ground = groundAt(north, east, sn, cs, half, speed, byMast, whole);
    float clear = levelled(float(t), margin.cautionLeadS) - ground;
    a.clearanceM = fminf(a.clearanceM, clear);
    if (clear <= margin.cautionM && !isfinite(a.cautionS)) {
      a.cautionS = float(t);
      a.obstacle = byMast;
    }
    // The caution's path is never above the warning's and its clearance never smaller, so
    // the caution has come by now.
    if (!isfinite(a.warningS) && levelled(float(t), margin.warningLeadS) - ground <= margin.warningM)
      a.warningS = float(t);
    // The climb-out is never below the levelled path, so its point is never nearer than the
    // warning's: once it is found, there is nothing more to find.
    if (t <= fmaxf(clearance::imminentCautionS, float(horizonS)) &&
        altitude + clearance::climbOutGain(outClimb, speed, float(t), margin.warningLeadS) - ground <=
            margin.imminentM) {
      a.imminentS = float(t);
      if (!isfinite(a.cautionS)) a.obstacle = byMast;
      break;
    }
  }
  // Held (`horizonS` past the minute: an alert is up), a mast is also looked for straight on along the track:
  // a tower is a point, and a heading correction of 0.3 degrees a second bent the path 150 m off the CN Tower
  // 40 s ahead, and PULL UP went for a second and came back. Raising is by the path along the turn alone.
  if (horizonS > clearance::horizonS) {
    float sn = sinf(track * degree), cs = cosf(track * degree);
    for (int j = 0; j < masts; j++) {
      float along = mast[j].north * cs + mast[j].east * sn,
            across = fabsf(mast[j].east * cs - mast[j].north * sn);
      float t = ceilf(along / speed);
      if (!(t >= 1 && t <= horizonS) || across > 60 + along * .05f + speed * .6f + 30) continue;
      float top = mast[j].top, clear = levelled(t, margin.cautionLeadS) - top;
      a.clearanceM = fminf(a.clearanceM, clear);
      if (clear <= margin.cautionM && t < a.cautionS) a.cautionS = t, a.obstacle = true;
      if (levelled(t, margin.warningLeadS) - top <= margin.warningM) a.warningS = fminf(a.warningS, t);
      if (altitude + clearance::climbOutGain(outClimb, speed, t, margin.warningLeadS) - top <=
          margin.imminentM)
        a.imminentS = fminf(a.imminentS, t);
    }
  }
  a.known = whole;
  // The ground near: the ways out. Straight on, climbing from the climb now to the manual's in six
  // seconds, the time the pitch and the power take, at the climb speed's groundspeed; and a half turn
  // to each side at the escape's rate, at the speed now, at the height now (gliding, going down as the
  // glide does: no climb is credited to a turn). Each is followed for the whole minute, whatever it
  // meets, for the least height over the ground along it. What could not be read is left out.
  if ((isfinite(a.cautionS) || isfinite(a.imminentS) || escape.keep) && escape.speed > 0) {
    auto least = [&](float rate, float most, float pace, bool climbing, int seconds = 60) {
      float n = 0, e = 0, low = INFINITY, v0 = climb, va = escape.climb;
      bool read = true;
      for (int t = 1; t <= seconds; t++) {
        float heading = (track + fmaxf(-most, fminf(most, rate * t))) * degree;
        float sn = sinf(heading), cs = cosf(heading);
        n += pace * cs;
        e += pace * sn;
        float ramp = fminf(float(t), 6), rise = fminf(0, va) * t;
        if (climbing) rise = v0 * ramp + (va - v0) * ramp * ramp / 12 + va * (t - ramp);
        bool byMast = false;
        float g = groundAt(n, e, sn, cs, 60 + pace * t * .05f, pace, byMast, read);
        if (g > -1e8f) low = fminf(low, altitude + rise - g);
      }
      return low;
    };
    // The climb is followed as far as the path that raised the alert looks, at the climb's slower pace: a
    // minute of it fell short of the CN Tower, met by the look ahead at 53 s and the speed then. The climb
    // was chosen, cleared nothing, and 28 s on the same tower was OBSTACLE again with the turn.
    int climbS = int(ceilf(fminf(120, fmaxf(60, horizonS * speed / escape.speed))));
    a.climbClearM = least(0, 0, escape.speed, true, climbS);
    a.leftClearM = least(-escape.turnRate, 180, speed, false);
    a.rightClearM = least(escape.turnRate, 180, speed, false);
    // Level along the turn the aircraft is in, as the caution looks: measured straight on, an escape ended
    // in a turn at a waypoint and the caution came back four seconds later. Gliding, as the glide goes down.
    a.levelClearM = least(turn, 90, speed, false);
  }
  return a;
}

// ---- The phase of flight --------------------------------------------------------------------
// The clearances the look-ahead is given depend on the phase (TerrainClearance.h), worked out
// on the worker from the nearest runway threshold: TSO-C151c Appendix 1 §10.
struct Threshold {
  double latitude = 0, longitude = 0;
  float elevationFt = NAN;  // NAN: none known.
  float nm = INFINITY;      // From where it was looked up.
  // The runway it is an end of: its other end, from the runway store. Without one (an aerodrome's reference
  // point standing in), half the length of its longest runway, nautical miles.
  bool paired = false;
  double otherLatitude = 0, otherLongitude = 0;
  float halfNm = 0;
};
// How far the runway of a threshold is, nautical miles: to the nearest point of it, 0 over it. From an
// aerodrome's reference point, to the point less half its longest runway. The premature descent alert's
// distance: measured to the threshold alone, a landing rolling out on a long runway would be a mile "short"
// of the far end with no height at all.
inline float runwayNm(const Threshold& t, double latitude, double longitude) {
  if (!isfinite(t.elevationFt)) return NAN;
  float shrink = cosf(float(latitude) * degree);
  float north = float(t.latitude - latitude) * 60, east = float(wrap(t.longitude - longitude)) * 60 * shrink;
  if (!t.paired) return fmaxf(0, sqrtf(north * north + east * east) - t.halfNm);
  float alongNorth = float(t.otherLatitude - t.latitude) * 60,
        alongEast = float(wrap(t.otherLongitude - t.longitude)) * 60 * shrink;
  float length2 = alongNorth * alongNorth + alongEast * alongEast;
  // The aircraft from the threshold, along the runway as a share of its length, held to the runway.
  float share = length2 > 0 ? fmaxf(0, fminf(1, -(north * alongNorth + east * alongEast) / length2)) : 0;
  float dn = north + share * alongNorth, de = east + share * alongEast;
  return sqrtf(dn * dn + de * de);
}
// The nearest end of a runway on land within 16 NM, from the runway store, with its surveyed
// elevation, or the stored ground there when it has none. A seaplane base would lower the
// clearance over the water around it, so water runways are left out.
// In single precision, as the panel's other scans of the store: a hundred-thousandth of a
// degree is a metre.
// Given the track, one behind the aircraft counts `behindNm` farther: a strip passed under a final is
// not the runway being flown to, and the field ahead keeps the approach's phase.
constexpr float behindNm = clearance::trafficNm;
inline float rankNm(float nm, double latitude, double longitude, double toLatitude, double toLongitude,
                    float track) {
  if (!isfinite(track)) return nm;
  float north = float(toLatitude - latitude);
  float east = float(toLongitude - longitude);
  east = (east > 180 ? east - 360 : east < -180 ? east + 360 : east) * cosf(float(latitude) * degree);
  float off = fabsf(remainderf(track - atan2f(east, north) / degree, 360));
  return off < 90 ? nm : nm + behindNm;
}
inline Threshold nearestThreshold(double latitude, double longitude, float track = NAN) {
  if (!runways || !runwayCount) return Threshold{};
  Threshold best;
  float bestNm = clearance::arrivalNm + 1;
  float band = bestNm / 60 + .1f;  // And the length of a long runway: the list is sorted by one end.
  float bestRank = bestNm + (isfinite(track) ? behindNm : 0);
  float lat = float(latitude), lon = float(longitude), shrink = cosf(lat * degree);
  float from = lat - band, to = lat + band;
  unsigned lo = 0, hi = runwayCount;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    if (runways[mid].latitude[0] < from)
      lo = mid + 1;
    else
      hi = mid;
  }
  for (unsigned i = lo; i < runwayCount && runways[i].latitude[0] <= to; i++) {
    const Runway& r = runways[i];
    if (r.surface == 3) continue;
    for (int e = 0; e < 2; e++) {
      float east = r.longitude[e] - lon;
      east = east > 180 ? east - 360 : east < -180 ? east + 360 : east;
      float north = (r.latitude[e] - lat) * 60;
      east *= 60 * shrink;
      float nm = sqrtf(north * north + east * east);
      if (!(nm < clearance::arrivalNm + 1)) continue;
      float rank = rankNm(nm, latitude, longitude, r.latitude[e], r.longitude[e], track);
      if (!(rank < bestRank)) continue;
      float elevationFt = float(r.elevationFt[e]);
      if (r.elevationFt[e] == -32768) elevationFt = heightAt(r.latitude[e], r.longitude[e]) / .3048f;
      if (!isfinite(elevationFt)) continue;
      bestRank = rank;
      best = {r.latitude[e], r.longitude[e], elevationFt, nm, true, r.latitude[1 - e], r.longitude[1 - e], 0};
    }
  }
  return best;
}
// The nearest runway on land, whichever way the aircraft points, by the nearest point of it: the runway
// the premature descent alert measures from. Not the phase's threshold above, which is the nearest one
// ahead: over a runway just landed on, or on a short final beside a parallel, that is another runway's,
// half a mile off, and the height over this one would be "too low" for it. Its `nm` is to the runway, and
// the elevation is its nearer end's.
inline Threshold nearestRunway(double latitude, double longitude) {
  if (!runways || !runwayCount) return Threshold{};
  Threshold best;
  float bestNm = clearance::arrivalNm + 1;
  float band = bestNm / 60 + .1f;
  float lat = float(latitude), from = lat - band, to = lat + band, shrink = cosf(lat * degree);
  unsigned lo = 0, hi = runwayCount;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    if (runways[mid].latitude[0] < from)
      lo = mid + 1;
    else
      hi = mid;
  }
  for (unsigned i = lo; i < runwayCount && runways[i].latitude[0] <= to; i++) {
    const Runway& r = runways[i];
    if (r.surface == 3) continue;
    float east = float(wrap(double(r.longitude[0]) - longitude));
    if (fabsf(east) * 60 * shrink > bestNm + 4) continue;  // Too far east or west, whatever its length.
    Threshold t{r.latitude[0], r.longitude[0], 0, 0, true, r.latitude[1], r.longitude[1], 0};
    float nm = runwayNm(t, latitude, longitude);
    if (!(nm < bestNm)) continue;
    // The nearer end, for the elevation.
    float n0 = (r.latitude[0] - lat) * 60, n1 = (r.latitude[1] - lat) * 60;
    float e0 = east * 60 * shrink, e1 = float(wrap(double(r.longitude[1]) - longitude)) * 60 * shrink;
    int e = n1 * n1 + e1 * e1 < n0 * n0 + e0 * e0;
    float elevationFt = float(r.elevationFt[e]);
    if (r.elevationFt[e] == -32768) elevationFt = heightAt(r.latitude[e], r.longitude[e]) / .3048f;
    if (!isfinite(elevationFt)) continue;
    bestNm = nm;
    best = {r.latitude[e], r.longitude[e], elevationFt, nm, true, r.latitude[1 - e], r.longitude[1 - e], 0};
  }
  return best;
}
// The final the path ahead is about to join, for the look-ahead: a circuit's base leg points across the
// runway's extended centreline, and the ground and the towers past it are not where a landing goes. At
// Billy Bishop the base for 26 points at downtown Toronto 1 NM on: straight on, the 1,000 ft towers past
// the centreline were OBSTACLE on every circuit, with the turn to final a few seconds away. A final is
// joined when the track crosses a land runway's extended centreline ahead, within 2 NM of the aircraft and
// between 0.1 and 4 NM short of its threshold, at 20 to 130 degrees to its course, from within 4 NM of the
// threshold and 1,500 ft above it, coming down at 300 fpm or more. Level, it is not a base: level at
// 1,000 ft north across the 26 final toward the CN Tower, the path turned down the final and the tower,
// 1,000 ft over it, went unseen for 20 s. The nearest such crossing is the one flown. Once past the
// centreline, or overshooting it, the path is straight again and what lies beyond is looked at.
// Once joined (`joined`), the descent asked for is any at all: the vertical speed is a baro's, and on the
// base for 26 at 400 to 800 fpm down it read 265 fpm for 0.7 s in the roll onto final, the path went
// straight into the towers for those frames, and OBSTACLE, PULL UP and a go-around followed (Flights:
// cytz-circuit).
inline JoinFinal joiningFinal(double latitude, double longitude, float altitudeM, float track, float climb,
                              bool joined = false) {
  JoinFinal best;
  if (!runways || !runwayCount || !(climb < (joined ? 0 : -1.5f))) return best;
  constexpr float nm = 1852, metresPerDegree = 111320;
  float lat = float(latitude), lon = float(longitude), shrink = cosf(lat * degree);
  float band = 4.5f / 60, dn = cosf(track * degree), de = sinf(track * degree);
  unsigned lo = 0, hi = runwayCount;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    if (runways[mid].latitude[0] < lat - band - .1f)
      lo = mid + 1;
    else
      hi = mid;
  }
  for (unsigned i = lo; i < runwayCount && runways[i].latitude[0] <= lat + band + .1f; i++) {
    const Runway& r = runways[i];
    if (r.surface == 3) continue;
    for (int e = 0; e < 2; e++) {
      float tn = (r.latitude[e] - lat) * metresPerDegree,
            te = (r.longitude[e] - lon) * metresPerDegree * shrink;
      if (tn * tn + te * te > 4 * nm * 4 * nm) continue;
      float elevation =
          r.elevationFt[e] != -32768 ? r.elevationFt[e] * .3048f : heightAt(r.latitude[e], r.longitude[e]);
      if (!isfinite(elevation) || altitudeM - elevation > 1500 * .3048f) continue;
      float fn = (r.latitude[1 - e] - r.latitude[e]) * metresPerDegree,
            fe = (r.longitude[1 - e] - r.longitude[e]) * metresPerDegree * shrink,
            length = sqrtf(fn * fn + fe * fe);
      if (!(length > 100)) continue;
      float cn = fn / length, ce = fe / length;  // The landing's direction.
      float det = de * cn - dn * ce;             // The sine of the angle from the course to the track.
      float angle = fabsf(asinf(fmaxf(-1, fminf(1, det)))) / degree;
      if (dn * cn + de * ce < 0) angle = 180 - angle;
      if (angle < 20 || angle > 130) continue;
      float along = (cn * te - ce * tn) / det;  // Metres along the track to the centreline.
      float before =
          (dn * te - de * tn) / det;  // Where it meets it: metres past the threshold, negative short.
      if (!(along > 0 && along < 2 * nm && before < -.1f * nm && before > -4 * nm)) continue;
      if (!(along < best.metres) && isfinite(best.metres)) continue;
      best.metres = along;
      best.course = atan2f(ce, cn) / degree;
    }
  }
  return best;
}
// Miles to the far end of the runway being landed on, by eye or by any approach: up to 4 NM short of a
// land runway's threshold or over the runway, within 1,000 ft above the threshold, the track within 20
// degrees of its course and within 0.3 NM of its extended centreline. NAN on no final. The airspace past
// it is not where the landing goes (AirspaceMap.h).
inline float finalNm(double latitude, double longitude, float altitudeM, float track) {
  float best = NAN;
  if (!runways || !runwayCount) return best;
  constexpr float nm = 1852, metresPerDegree = 111320;
  float lat = float(latitude), lon = float(longitude), shrink = cosf(lat * degree);
  float band = 4.5f / 60, dn = cosf(track * degree), de = sinf(track * degree);
  unsigned lo = 0, hi = runwayCount;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    if (runways[mid].latitude[0] < lat - band - .1f)
      lo = mid + 1;
    else
      hi = mid;
  }
  for (unsigned i = lo; i < runwayCount && runways[i].latitude[0] <= lat + band + .1f; i++) {
    const Runway& r = runways[i];
    if (r.surface == 3) continue;
    for (int e = 0; e < 2; e++) {
      float tn = (r.latitude[e] - lat) * metresPerDegree,
            te = (r.longitude[e] - lon) * metresPerDegree * shrink;
      if (tn * tn + te * te > 5 * nm * 5 * nm) continue;
      float elevation =
          r.elevationFt[e] != -32768 ? r.elevationFt[e] * .3048f : heightAt(r.latitude[e], r.longitude[e]);
      if (!isfinite(elevation) || altitudeM - elevation > 1000 * .3048f) continue;
      float fn = (r.latitude[1 - e] - r.latitude[e]) * metresPerDegree,
            fe = (r.longitude[1 - e] - r.longitude[e]) * metresPerDegree * shrink,
            length = sqrtf(fn * fn + fe * fe);
      if (!(length > 100)) continue;
      float cn = fn / length, ce = fe / length;
      if (dn * cn + de * ce < cosf(20 * degree) || fabsf(tn * ce - te * cn) > .3f * nm) continue;
      float past = -(tn * cn + te * ce);  // Metres past the threshold, negative short of it.
      if (past < -4 * nm || past > length) continue;
      float left = (length - past) / nm;
      if (!(left >= best)) best = left;
    }
  }
  return best;
}

// The phase as the aircraft flies: the take-off from lift-off, the nearest threshold, and the
// phase and the level or descending figure last given, each held against its edges.
struct Phasing {
  Threshold threshold;  // Looked up with the keep-outs, every 2 s or after a jump of a mile.
  Threshold runway;     // The nearest runway (nearestRunway), looked up with it: the premature descent's.
  uint8_t airGround = AirGround::Unknown;  // The last known.
  bool departing = false;
  // Where the aircraft last stood, by GPS: a lift-off is from there, never a jump into the air.
  bool groundSeen = false;
  double groundLatitude = 0, groundLongitude = 0;
  float groundFt = 0;
  // Climbing near a runway with no lift-off seen since power-on: a take-off before the fix or the card,
  // or a go-around. Flown as a departure; held until the climb stops.
  bool climbingOut = false;
  float climbFromFt = NAN;     // Where the present climb began: NAN while not climbing.
  bool liftOffSeen = false;    // Since power-on.
  uint32_t goingAroundAt = 0;  // A climb from the landing phase began, not yet a go-around.
  uint32_t descendedAt = 0;    // The last descent seen in the landing phase.
  double fromLatitude = 0, fromLongitude = 0;
  float fromElevationFt = 0;
  clearance::Phase phase = clearance::Cruise;
  bool arriving = false;  // On the way in to a runway: the premature descent is watched.
  bool down = false;

  // Every request with a place. The take-off (Appendix 3 §1.1) begins at lift-off seen after
  // the ground, within a mile and 200 ft of where it stood (not a simulator's jump), never at
  // a start in the air, and ends 1,000 ft above the runway left, 5 NM from where it lifted
  // off, or back on the ground.
  void watch(const Request& q) {
    float altitudeFt = q.altitude / .3048f;
    bool fromGround = groundSeen && roughNm(groundLatitude, groundLongitude, q.latitude, q.longitude) <= 1 &&
                      altitudeFt - groundFt < 200;
    if (q.airGround == AirGround::Ground) {
      groundSeen = true;
      groundLatitude = q.latitude;
      groundLongitude = q.longitude;
      groundFt = altitudeFt;
    }
    if (q.airGround == AirGround::Airborne && airGround == AirGround::Ground && fromGround) {
      departing = liftOffSeen = true;
      fromLatitude = q.latitude;
      fromLongitude = q.longitude;
      // The runway lifted off from, else the ground there, else just below the aircraft.
      Threshold t = nearestThreshold(q.latitude, q.longitude);
      float under = heightAt(q.latitude, q.longitude) / .3048f;
      fromElevationFt = t.nm < 2 ? t.elevationFt : isfinite(under) ? under : altitudeFt - 10;
    }
    if (q.airGround != AirGround::Unknown) airGround = q.airGround;
    if (!departing) return;
    float awayNm = roughNm(fromLatitude, fromLongitude, q.latitude, q.longitude);
    if (airGround == AirGround::Ground || altitudeFt > fromElevationFt + clearance::takeoffEndFt ||
        awayNm > clearance::takeoffNm)
      departing = false;
  }
  // Every look: the clearances for the phase.
  clearance::Margins margins(const Request& q) {
    clearance::Place p;
    if (isfinite(threshold.elevationFt)) {
      p.nm = roughNm(q.latitude, q.longitude, threshold.latitude, threshold.longitude);
      p.aboveFt = q.altitude / .3048f - threshold.elevationFt;
      float north = float(threshold.latitude - q.latitude);
      float east = float(wrap(threshold.longitude - q.longitude)) * cosf(float(q.latitude) * degree);
      float bearing = atan2f(east, north) / degree;
      p.offDeg = fabsf(remainderf(q.track - bearing, 360));
    }
    // The take-off also covers a climb out with no lift-off seen: within 5 NM of the nearest
    // threshold and under 1,000 ft above it, climbing over 500 fpm, or over 300 fpm once 100 ft up since
    // the climb began: at 300 fpm alone, a gust in level flight near a field made it a take-off, with a
    // clearance of 100 ft, for a few seconds at a time. It begins from the landing phase,
    // or while no lift-off has been seen since power-on (a take-off before the fix): a climb that
    // passes near another field after the take-off has ended is cruise, and was flipped back to the
    // take-off's 100 ft. Begun from the landing phase after its descent, held 3 s, it is a go-around
    // or a missed approach, a take-off from that runway as any other: to 1,000 ft above it, 5 NM
    // away or the ground. Held only while it climbs, a go-around that sank again lost the take-off's
    // clearance, and was told TERRAIN and PULL UP by the cruise's before Mode 3's
    // DON'T SINK, the alert that is for it. Without a lift-off seen it holds until the climb stops.
    bool near = p.nm <= clearance::takeoffNm && p.aboveFt <= clearance::takeoffEndFt;
    float altitudeFt = q.altitude / .3048f;
    climbFromFt = q.climb <= 0 ? NAN : isfinite(climbFromFt) ? climbFromFt : altitudeFt;
    bool climbingFast = q.climb > 2.54f || (q.climb > 1.5f && altitudeFt - climbFromFt >= 100);
    // A go-around follows the approach's descent: a climb near a field with none before it, as after a
    // simulator's jump into the air, is not one.
    if (phase == clearance::Landing && q.climb < -1.5f) descendedAt = q.at ? q.at : 1;
    bool climbing = near && q.climb > 1.5f, followsDescent = descendedAt && q.at - descendedAt < 120000;
    if (climbing && !departing && (goingAroundAt || (phase == clearance::Landing && followsDescent))) {
      if (!goingAroundAt) goingAroundAt = q.at ? q.at : 1;
      if (q.at - goingAroundAt >= 3000) {
        departing = true;
        fromLatitude = q.latitude;
        fromLongitude = q.longitude;
        fromElevationFt = threshold.elevationFt;
      }
    } else
      goingAroundAt = 0;
    climbingOut = near && (climbingOut ? q.climb > 0 : !liftOffSeen && climbingFast);
    // The take-off roll is the take-off's too: the look-ahead runs from flying speed, before lift-off,
    // and the nearest threshold is behind or ahead on the runway, so the roll read landing, then
    // cruise, with each figure but the take-off's.
    bool rolling = airGround == AirGround::Ground;
    phase = clearance::phaseOf(p, departing || climbingOut || rolling, phase, q.inbound);
    arriving = phase == clearance::Landing ||
               (phase != clearance::Takeoff && clearance::arriving(p, arriving, q.inbound));
    down = clearance::descending(q.climb * (60 / .3048f), down);
    clearance::Margins m = clearance::margins(phase, down);
    if (q.warning) m.imminentM += clearance::heldM;  // PULL UP is up: it holds until the climb clears.
    return m;
  }
};
Phasing phasing;

// ---- Once per frame, on the drawing core ----------------------------------------------------
// ceilf without the library call, for screen coordinates.
inline int ceiling(float x) {
  int i = int(x);
  return i + (x > float(i));
}
struct Sign {
  float x, y, topX, topY;
  char ident[8];
  bool navigation, hidden;
  bool named;  // Its name is drawn: not on the waypoint's post while the course beacon names it.
};
Sign signs[maxSigns];
int signCount = 0;
// No name is drawn on another, and the waypoint being flown to is named once. The signs come
// nearest first after the waypoint's, and a sign whose name would touch one already up is left
// out, post and all; it comes back only once it is 6 px clear, so none flickers at the edge
// of another. The flight display's own name for the waypoint, over the course beacon on the
// horizon, is told to place() each frame. The beacon and the waypoint's post stand on the same
// bearing, so far out the two names lay on each other and nearer in they stood one over the
// other. The beacon's name is the one kept: it holds its place clear above the aircraft
// symbol, where the post's sinks behind the symbol as the waypoint nears. The post then
// stands without a name, and has it back when the beacon does not name the waypoint (the
// flight director is on), unless the name would stand on a place kept clear (the director's
// box: the card under it names the waypoint). Any other sign gives way to the beacon's name.
struct BeaconName {
  bool on = false;  // The flight display draws it this frame.
  int x = 0, y = 0, halfWidth = 0;
};
BeaconName beaconName;
// The middle of the view is kept clear of other signs as well: the aircraft symbol, the flight path
// marker, the box and its count of seconds held over the nose. A strip's name sat on the marker as the
// aircraft flew toward it. Told each frame, as the beacon's name is.
struct ClearOf {
  int x, y, halfWidth, halfHeight;
  bool nameOnly = false;  // Only the name is kept off it, not the post under the name.
};
constexpr int clearOfCapacity = 14;  // The symbol, the marker, the box, its count, the pills, the ladder's figures.
ClearOf clearOf[clearOfCapacity];
int clearOfCount = 0;
char signsLeftOut[meshSigns][8];  // Last frame's.
int signsLeftOutCount = 0;
inline bool namesMeet(int ax, int ay, int aHalf, int bx, int by, int bHalf, int margin) {
  return abs(ax - bx) < aHalf + bHalf + 4 + margin && abs(ay - by) < 14 + margin;
}
struct Mast {
  float x, y, topX, topY;
  bool warning;
};
Mast masts[maxObstacles];
int mastCount = 0;
// The airspace's walls (addAirspace), on the screen at this frame's attitude.
struct AirWall {
  float x[2], top[2], footX[2], foot[2];
  uint8_t flags, strength;
};
AirWall* airWalls = nullptr;  // maxAirWalls of them, from PSRAM at the first: internal memory is the scarce one.
int airWallCount = 0;
bool airGateOn = false, airGateKeepOut = false;
float airGateX = 0, airGateY = 0;
void placeAirspace(const Mesh& m, const Attitude& att) {
  airWallCount = 0;
  airGateOn = false;
  if (!m.airWallCount) return;
  if (!airWalls) airWalls = static_cast<AirWall*>(psram::take(sizeof(AirWall) * maxAirWalls));
  if (!airWalls) return;
  for (int k = 0; k < m.airWallCount; k++) {
    const AirWallAt& a = m.airWall[k];
    AirWall& w = airWalls[airWallCount];
    for (int e = 0; e < 2; e++) {
      att.screen(a.x[e], a.top[e], w.x[e], w.top[e]);
      att.screen(a.x[e], a.foot[e], w.footX[e], w.foot[e]);
    }
    // Wholly off the view: no band draws it.
    if ((w.x[0] < 0 && w.x[1] < 0 && w.footX[0] < 0 && w.footX[1] < 0) ||
        (w.x[0] > W && w.x[1] > W && w.footX[0] > W && w.footX[1] > W) ||
        (w.top[0] < 0 && w.top[1] < 0 && w.foot[0] < 0 && w.foot[1] < 0) ||
        (w.top[0] > barTop && w.top[1] > barTop && w.foot[0] > barTop && w.foot[1] > barTop))
      continue;
    w.flags = a.flags;
    w.strength = a.strength;
    airWallCount++;
  }
  airGateOn = m.airGate.on;
  airGateKeepOut = m.airGate.keepOut;
  if (airGateOn) att.screen(m.airGate.x, m.airGate.y, airGateX, airGateY);
}
// The light a rail sheds down or up its wall: a few lines beside it, each fainter and farther
// than the last, between the posts. They follow the wall as it banks and nears, and cost a few
// lines, where a pane of glass would cost the whole wall.
inline void airGlow(const AirWall& w, bool fromTop, uint16_t c, unsigned full) {
  float ux[2], uy[2], room = 1e9f;
  for (int e = 0; e < 2; e++) {
    float dx = w.footX[e] - w.x[e], dy = w.foot[e] - w.top[e], length = sqrtf(dx * dx + dy * dy);
    if (length < 1) return;
    float sign = fromTop ? 1 : -1;
    ux[e] = sign * dx / length, uy[e] = sign * dy / length;
    room = fminf(room, length);
  }
  // Not along a piece a few pixels long, where the lines would lie on one another.
  float across = fabsf(w.x[1] - w.x[0]) + fabsf(w.top[1] - w.top[0]);
  if (across < 10) return;
  static const float step[] = {3, 6, 10, 15, 21, 28}, share[] = {.38f, .29f, .21f, .14f, .09f, .05f};
  for (int k = 0; k < 6 && step[k] < room * .5f; k++) {
    unsigned a = unsigned(lroundf(full * share[k]));
    if (!a) break;
    float x0 = (fromTop ? w.x[0] : w.footX[0]) + ux[0] * step[k], y0 = (fromTop ? w.top[0] : w.foot[0]) + uy[0] * step[k];
    float x1 = (fromTop ? w.x[1] : w.footX[1]) + ux[1] * step[k], y1 = (fromTop ? w.top[1] : w.foot[1]) + uy[1] * step[k];
    line(x0, y0, x1, y1, c, a);
  }
}
// Walls of light: a rail along the ceiling and one along the floor, a line where a wall stands on
// the ground, and ribs between them that are brightest at the rails. In the colour of airspace,
// amber for what is to be kept out of. What is told of at full strength, its rails shedding light
// along its walls; the rest at half; all of it fainter with distance. Under the director's path
// and the ladder, and nothing of it filled: the ground behind a wall is seen as it was.
void drawAirspace(uint16_t ink, uint16_t keepOutInk) {
  if (!active) return;
  for (int k = 0; k < airWallCount; k++) {
    const AirWall& w = airWalls[k];
    float t = fminf(fminf(w.top[0], w.top[1]), fminf(w.foot[0], w.foot[1])), b = fmaxf(fmaxf(w.top[0], w.top[1]), fmaxf(w.foot[0], w.foot[1]));
    if (!rowsVisible(int(t) - 2, int(b) + 3)) continue;
    // What the path goes into at full strength, and its rails shed light; its other sectors a little under;
    // the rest at half. One wall is the one to read, however many stand about it.
    bool subject = w.flags & AirWallAt::Told;
    bool glow = subject && w.strength >= 20;  // Within some 8 NM: farther, the light it sheds is too faint to see.
    uint16_t c = w.flags & AirWallAt::KeepOut ? keepOutInk : ink;
    float k32 = w.strength * (subject ? 1.f : w.flags & AirWallAt::Subject ? .7f : .5f);
    unsigned rail = unsigned(lroundf(k32 * .85f));
    if (w.flags & AirWallAt::Ceiling) {
      line(w.x[0], w.top[0], w.x[1], w.top[1], c, rail);
      if (glow) airGlow(w, true, c, rail);
    }
    if (w.flags & (AirWallAt::Floor | AirWallAt::Ground)) {
      line(w.footX[0], w.foot[0], w.footX[1], w.foot[1], c, w.flags & AirWallAt::Floor ? rail : rail * 3 / 4);
      if (glow) airGlow(w, false, c, rail);
    }
    for (int e = 0; e < 2; e++) {
      if (!(w.flags & (e ? AirWallAt::Rib1 : AirWallAt::Rib0))) continue;
      float x0 = w.x[e], y0 = w.top[e], dx = w.footX[e] - x0, dy = w.foot[e] - y0, d2 = dx * dx + dy * dy;
      if (d2 < 4) continue;
      // Brightest at the rails, a third of it half way between.
      unsigned full = rail * 3 / 4;
      lineWith(x0, y0, x0 + dx, y0 + dy, c, [=](int x, int y) -> unsigned {
        float u = ((x - x0) * dx + (y - y0) * dy) / d2, edge = fabsf(2 * u - 1);
        return unsigned(full * (.3f + .7f * edge * edge));
      });
    }
  }
  // Where the path goes into it: the mark the profile has there.
  if (airGateOn && rowsVisible(int(airGateY) - 8, int(airGateY) + 8)) {
    const float x = airGateX, y = airGateY, mark[] = {x, y - 6, x + 6, y, x, y + 6, x - 6, y};
    polygon(mark, 4, night, opaque * 3 / 4);
    outline(mark, 4, airGateKeepOut ? keepOutInk : ink);
  }
}
// The newest mesh, turned to this frame's bank and pitch and sorted into strips of rows. `now`
// is millis(): a mesh more than a second old is not drawn.
HOT void place(const Attitude& att, uint32_t now) {
  active = false;
  signCount = mastCount = airWallCount = 0;
  airGateOn = false;
  acquire();
  const Mesh* m = front;
  if (!m || !m->active || int32_t(now - m->at) > 1000) return;
  if (!view) {
    view = static_cast<View*>(malloc(sizeof(View)));
    if (!view) return;
  }
  uint32_t started = micros();
  Vertex* v = view->vertex;
  for (int i = 0; i < m->vertexCount; i++) {
    const Vertex& p = m->vertex[i];
    att.screen(p.x, p.y, v[i].x, v[i].y);
    v[i].r = p.r;
    v[i].g = p.g;
    v[i].b = p.b;
  }
  // Off the outside view, or holding no pixel centre (most of the slivers near the horizon):
  // left out here, it costs no setup in any band.
  int n = 0;
  for (int k = 0; k < m->triangleCount; k++) {
    const uint16_t* t = m->triangle[k];
    const Vertex &a = v[t[0]], &b = v[t[1]], &c = v[t[2]];
    float minX = fminf(a.x, fminf(b.x, c.x)), maxX = fmaxf(a.x, fmaxf(b.x, c.x));
    float minY = fminf(a.y, fminf(b.y, c.y)), maxY = fmaxf(a.y, fmaxf(b.y, c.y));
    if (maxX < 0 || minX > W || maxY < 0 || !(minY < horizonBottom)) continue;
    if (ceiling(minY - .5f) >= ceiling(maxY - .5f) || ceiling(minX - .5f) >= ceiling(maxX - .5f)) continue;
    float top = fmaxf(0, minY), bottom = fminf(horizonBottom - 1, maxY);
    Triangle& out = view->triangle[n++];
    out.v[0] = t[0];
    out.v[1] = t[1];
    out.v[2] = t[2];
    out.top = uint8_t(int(top) / stripRows);
    out.bottom = uint8_t(int(bottom) / stripRows);
  }
  drawnTriangles = n;
  // Sort into strips of rows, keeping the order within each.
  int* start = view->stripStart;
  for (int s = 0; s <= strips; s++) start[s] = 0;
  for (int t = 0; t < n; t++)
    for (int s = view->triangle[t].top; s <= view->triangle[t].bottom; s++) start[s + 1]++;
  for (int s = 0; s < strips; s++) start[s + 1] += start[s];
  entryCount = start[strips] < maxEntries ? start[strips] : maxEntries;
  int fill[strips];
  for (int s = 0; s < strips; s++) fill[s] = start[s];
  for (int t = 0; t < n; t++)
    for (int s = view->triangle[t].top; s <= view->triangle[t].bottom; s++)
      if (fill[s] < maxEntries) view->entry[fill[s]++] = uint16_t(t);
  // The signs: the post stands up in the world, and leans with a bank. Clear of the tapes and
  // the other glass, the identifier and the foot of the post both.
  int half[maxSigns], leftOut = 0;
  char leftOutNow[meshSigns][8];
  for (int k = 0; k < m->signCount && signCount < maxSigns; k++) {
    const SignAt& s = m->sign[k];
    Sign& g = signs[signCount];
    att.screen(s.x, s.y, g.x, g.y);
    att.screen(s.x, s.y - 26, g.topX, g.topY);
    int tx = int(g.topX), ty = int(g.topY);
    if (tx < 24 || tx > W - 24 || ty < 30 || ty > barTop || underSheet(tx - 22, ty - 14) ||
        underSheet(tx + 22, ty - 14) || underSheet(int(g.x), int(g.y)))
      continue;
    int nx = int(lroundf(g.topX)), ny = int(lroundf(g.topY)) - 9, width = textWidth(b13s, s.ident) / 2;
    if (!s.navigation) {
      bool was = false;
      for (int i = 0; i < signsLeftOutCount; i++) was = was || !strcmp(signsLeftOut[i], s.ident);
      int margin = was ? 6 : 0;
      bool meets = beaconName.on && namesMeet(nx, ny, width, beaconName.x, beaconName.y, beaconName.halfWidth, margin);
      // The name and the post under it, against each place kept clear.
      for (int i = 0; i < clearOfCount && !meets; i++) {
        const ClearOf& c = clearOf[i];
        meets = abs(nx - c.x) < width + c.halfWidth + margin &&
                (c.nameOnly ? abs(ny - c.y) < c.halfHeight + 8 + margin
                            : ny - 8 < c.y + c.halfHeight + margin && int(g.y) > c.y - c.halfHeight - margin);
      }
      for (int i = 0; i < signCount && !meets; i++)
        meets = signs[i].named &&
                namesMeet(nx, ny, width, int(lroundf(signs[i].topX)), int(lroundf(signs[i].topY)) - 9, half[i], margin);
      if (meets) {
        memcpy(leftOutNow[leftOut++], s.ident, sizeof(s.ident));
        continue;
      }
    }
    half[signCount] = width;
    memcpy(g.ident, s.ident, sizeof(g.ident));
    g.navigation = s.navigation;
    g.hidden = s.hidden;
    g.named = !(s.navigation && beaconName.on);
    for (int i = 0; i < clearOfCount && g.named && s.navigation; i++) {
      const ClearOf& c = clearOf[i];
      g.named = !(abs(nx - c.x) < width + c.halfWidth && abs(ny - c.y) < c.halfHeight + 8);
    }
    signCount++;
  }
  memcpy(signsLeftOut, leftOutNow, sizeof(signsLeftOut[0]) * leftOut);
  signsLeftOutCount = leftOut;
  // The obstacles, in the open window between the glass.
  for (int k = 0; k < m->obstacleCount; k++) {
    const ObstacleAt& o = m->obstacle[k];
    Mast& g = masts[mastCount];
    // Never shorter than 9 px, so a distant one still reads as a mast.
    float topY = fminf(o.topY, o.y - 9);
    att.screen(o.x, o.y, g.x, g.y);
    att.screen(o.x, topY, g.topX, g.topY);
    int tx = int(g.topX), ty = int(g.topY);
    if (tx < 8 || tx > W - 8 || ty < 8 || ty > barTop - 2 || underSheet(tx, ty) || underSheet(int(g.x), int(g.y)))
      continue;
    // A farm of masts reads as one: the nearest stands for those within a few pixels of it,
    // turned red if any of them is.
    bool crowded = false;
    for (int j = 0; j < mastCount && !crowded; j++)
      if (fabsf(masts[j].x - g.x) < 6 && fabsf(masts[j].y - g.y) < 12) {
        masts[j].warning |= o.warning;
        if (g.topY < masts[j].topY) {
          masts[j].topX = g.topX;
          masts[j].topY = g.topY;
        }
        crowded = true;
      }
    if (crowded) continue;
    g.warning = o.warning;
    mastCount++;
  }
  placeAirspace(*m, att);
  placeMicros += micros() - started;
  timedFrames++;
  active = true;
}
// A mast as a slender wedge from the ground to its top, the shape of a tower, with a dark edge
// so it holds against snow and haze. Amber within 1,000 ft below the aircraft, red within 100.
void drawMasts() {
  for (int k = 0; k < mastCount; k++) {
    const Mast& g = masts[k];
    uint16_t c = g.warning ? ::danger : ::amber;
    float dx = g.x - g.topX, dy = g.y - g.topY, length = sqrtf(dx * dx + dy * dy);
    if (length < 1) continue;
    // Across the mast, a little either side of its foot.
    float half = fminf(4, fmaxf(1.5f, length * .09f)), ax = -dy / length * half, ay = dx / length * half;
    line(g.x - ax + 1, g.y - ay + 1, g.topX + 1, g.topY + 1, night, opaque / 2);
    line(g.x + ax + 1, g.y + ay + 1, g.topX + 1, g.topY + 1, night, opaque / 2);
    line(g.x - ax, g.y - ay, g.topX, g.topY, c);
    line(g.x + ax, g.y + ay, g.topX, g.topY, c);
    line(g.x - ax, g.y - ay, g.x + ax, g.y + ay, c);
  }
}
void drawSigns() {
  for (int k = 0; k < signCount; k++) {
    const Sign& g = signs[k];
    uint16_t c = g.navigation ? navInk : g.hidden ? faint : ink;
    line(g.x, g.y, g.topX, g.topY, c, g.hidden ? opaque / 2 : opaque * 3 / 4);
    if (!g.named) continue;
    int x = int(lroundf(g.topX)), y = int(lroundf(g.topY)) - 9;
    textMid(b13s, x + 1, y + 1, g.ident, night, Centre);  // A shadow, for snow and haze behind.
    textMid(b13s, x, y, g.ident, c, Centre);
  }
}

// ---- Each band ------------------------------------------------------------------------------
constexpr uint16_t topEdge = rgb(0x020409);  // As the horizon darkens toward the top of the screen.
// One stretch of a row in one treatment. Channels step in 1/65536 of an RGB565 unit and are
// dithered. The triangle keeps them inside their channels, so the loop needs no clamping, and
// the arithmetic is unsigned so that a step may be negative and still add.
template <bool Tinted, bool Faded>
HOT inline void shade(uint16_t* p, const uint32_t* dither, int x0, int x1, uint32_t r, uint32_t g, uint32_t b, uint32_t dr,
                    uint32_t dg, uint32_t db, unsigned fade) {
  for (int x = x0; x < x1; x++, r += dr, g += dg, b += db) {
    uint32_t d = dither[x & 3];
    uint16_t c = uint16_t(((r + d) >> 16) << 11 | ((g + d) >> 16) << 5 | ((b + d) >> 16));
    if (Tinted) c = mix(c, glassTint, sheetStrength);
    if (Faded) c = mix(c, topEdge, fade);
    p[x] = c;
  }
}
template <bool Tinted>
HOT inline void stretch(uint16_t* p, const uint32_t* dither, int x0, int x1, uint32_t r, uint32_t g, uint32_t b, uint32_t dr,
                    uint32_t dg, uint32_t db, unsigned fade) {
  if (fade)
    shade<Tinted, true>(p, dither, x0, x1, r, g, b, dr, dg, db, fade);
  else
    shade<Tinted, false>(p, dither, x0, x1, r, g, b, dr, dg, db, 0);
}
// One core's share of a band: its clip and what it filled.
struct Fill {
  int l, t, r, b;
  uint32_t pixels, triangles;
};
// One run of a row, tinted under the glass panels as the horizon is. The colours are those of
// its first pixel, in 1/65536 of a unit, and the step to the next.
HOT inline void run(int y, int x0, int x1, uint32_t r, uint32_t g, uint32_t b, uint32_t dr, uint32_t dg, uint32_t db) {
  static const DRAM_ATTR uint32_t bayer[16] = {2048,  34816, 10240, 43008, 51200, 18432, 59392, 26624,
                                     14336, 47104, 6144,  38912, 63488, 30720, 55296, 22528};  // (n + .5) / 16.
  const uint32_t* dither = bayer + (y & 3) * 4;
  const RowSheets& sheets = sheetRow[y - sheetTop];
  unsigned fade = sheets.fade;
  uint16_t* p = frame + y * W;
  if (!sheets.count) {  // Most rows of most triangles: no glass on the row at all.
    stretch<false>(p, dither, x0, x1, r, g, b, dr, dg, db, fade);
    return;
  }
  int x = x0;
  for (int k = 0; k < sheets.count; k++) {
    int a = sheets.left[k] > x ? sheets.left[k] : x, e = sheets.right[k] < x1 ? sheets.right[k] : x1;
    if (e <= a) continue;
    if (a > x) stretch<false>(p, dither, x, a, r + dr * (x - x0), g + dg * (x - x0), b + db * (x - x0), dr, dg, db, fade);
    stretch<true>(p, dither, a, e, r + dr * (a - x0), g + dg * (a - x0), b + db * (a - x0), dr, dg, db, fade);
    x = e;
  }
  if (x < x1) stretch<false>(p, dither, x, x1, r + dr * (x - x0), g + dg * (x - x0), b + db * (x - x0), dr, dg, db, fade);
}
// An edge's x across one row, from its upper end and worked out the same way by both triangles
// on it, so they agree on every pixel between them.
HOT inline float slope(const Vertex& top, const Vertex& bottom) {
  return bottom.y > top.y ? (bottom.x - top.x) / (bottom.y - top.y) : 0;
}
// Fills pixels whose centres lie inside, within the clip. Shared edges leave no gap.
HOT void fillTriangle(const Vertex* a, const Vertex* b, const Vertex* c, Fill& f) {
  if (b->y < a->y) std::swap(a, b);
  if (c->y < a->y) std::swap(a, c);
  if (c->y < b->y) std::swap(b, c);
  float area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
  if (fabsf(area) < 1e-3f) return;
  int y0 = ceiling(a->y - .5f), y1 = ceiling(c->y - .5f);
  if (y0 < f.t) y0 = f.t;
  if (y1 > f.b) y1 = f.b;
  if (y0 >= y1) return;
  float inv = 1 / area, ux = b->x - a->x, uy = b->y - a->y, vx = c->x - a->x, vy = c->y - a->y;
  auto grad = [&](float ca, float cb, float cc, float& dx, float& dy) {
    dx = ((cb - ca) * vy - (cc - ca) * uy) * inv;
    dy = ((cc - ca) * ux - (cb - ca) * vx) * inv;
  };
  float rdx = 0, rdy = 0, gdx = 0, gdy = 0, bdx = 0, bdy = 0;
  if (fabsf(area) >= 2) {
    grad(a->r, b->r, c->r, rdx, rdy);
    grad(a->g, b->g, c->g, gdx, gdy);
    grad(a->b, b->b, c->b, bdx, bdy);
  }
  // A sliver's gradients are wild, so it takes the colour of its middle. So does a triangle whose
  // colours cross a channel in a few pixels: it is no wider than that, and a step that large
  // could not be trusted to stay in its channel.
  Vertex m {a->x, a->y, (a->r + b->r + c->r) / 3, (a->g + b->g + c->g) / 3, (a->b + b->b + c->b) / 3};
  const Vertex* o = a;
  if (fabsf(area) < 2 || !(fabsf(rdx) <= steepest && fabsf(rdy) <= steepest && fabsf(gdx) <= steepest &&
                           fabsf(gdy) <= steepest && fabsf(bdx) <= steepest && fabsf(bdy) <= steepest)) {
    o = &m;
    rdx = rdy = gdx = gdy = bdx = bdy = 0;
  }
  // A colour, or a step of one, in 1/65536 of a unit. Steps are small and may be negative.
  auto fixed = [](float v) { return uint32_t(int32_t(v * 65536)); };
  // The first pixel's colour, held in its channel whatever the arithmetic before it did.
  auto first = [](float v, int32_t top) {
    int32_t i = int32_t(v * 65536);
    top = top * 65536 + 2047;  // Room for the largest dither.
    return uint32_t(i < 0 ? 0 : i > top ? top : i);
  };
  bool longLeft = area > 0;  // The long edge, a to c, is on the left.
  uint32_t dr = fixed(rdx), dg = fixed(gdx), db = fixed(bdx), drY = fixed(rdy), dgY = fixed(gdy), dbY = fixed(bdy);
  float ac = slope(*a, *c), ab = slope(*a, *b), bc = slope(*b, *c);
  // The colour is worked out once, at the first pixel filled, and stepped from there in whole
  // numbers: down a row, and along to where each row starts. Every pixel filled has its centre
  // inside the triangle, so its colour lies between the corners', which place() keeps a little
  // inside their channels: more than the steps' rounding can add up to across the screen.
  // Working each row's colour out afresh, in floating point and clamped, cost three times the
  // filling itself.
  bool begun = false;
  int firstX = 0;
  uint32_t rowR = 0, rowG = 0, rowB = 0;
  for (int y = y0; y < y1; y++) {
    float yc = y + .5f;
    float xl = a->x + (yc - a->y) * ac, xr = yc < b->y ? a->x + (yc - a->y) * ab : b->x + (yc - b->y) * bc;
    if (!longLeft) std::swap(xl, xr);
    int x0 = ceiling(xl - .5f), x1 = ceiling(xr - .5f);
    if (x0 < f.l) x0 = f.l;
    if (x1 > f.r) x1 = f.r;
    if (x0 < x1) {
      f.pixels += unsigned(x1 - x0);
      if (!begun) {
        begun = true;
        firstX = x0;
        float px = x0 + .5f - a->x, py = yc - a->y;
        rowR = first(o->r + rdx * px + rdy * py, 31);
        rowG = first(o->g + gdx * px + gdy * py, 63);
        rowB = first(o->b + bdx * px + bdy * py, 31);
      }
      uint32_t along = uint32_t(x0 - firstX);
      run(y, x0, x1, rowR + dr * along, rowG + dg * along, rowB + db * along, dr, dg, db);
    }
    if (begun) {
      rowR += drY;
      rowG += dgY;
      rowB += dbY;
    }
  }
}
// The strips of the band in `f` with this parity (0 even, 1 odd, -1 all), each clipped to
// its rows.
HOT void fillStrips(Fill& f, int parity) {
  const Vertex* v = view->vertex;
  int top = f.t, bottom = f.b;
  for (int s = top / stripRows; s < strips && s * stripRows < bottom; s++) {
    if (parity >= 0 && (s & 1) != parity) continue;
    f.t = s * stripRows > top ? s * stripRows : top;
    f.b = s * stripRows + stripRows < bottom ? s * stripRows + stripRows : bottom;
    for (int e = view->stripStart[s]; e < view->stripStart[s + 1] && e < entryCount; e++) {
      const Triangle& t = view->triangle[view->entry[e]];
      fillTriangle(v + t.v[0], v + t.v[1], v + t.v[2], f);
      f.triangles++;
    }
  }
  f.t = top;
  f.b = bottom;
}
// The platform's second core, when it has one: helpStart has it fill the even strips of the
// band (left, top, right, bottom) with fillStrips(helped, 0), and helpWait returns once it has.
void (*helpStart)(int l, int t, int r, int b) = nullptr;
void (*helpWait)() = nullptr;
Fill helped{};
HOT void draw() {
  if (!active) return;
  uint32_t started = micros();
  int clipTop = clipT > 0 ? clipT : 0, clipBottom = clipB < horizonBottom ? clipB : horizonBottom;
  uint32_t filling = 0;
  for (int top = clipTop; top < clipBottom; top += sheetRows) {
    int bottom = top + sheetRows < clipBottom ? top + sheetRows : clipBottom;
    // The glass on each row, left to right.
    sheetTop = top;
    for (int y = top; y < bottom; y++) {
      RowSheets& r = sheetRow[y - top];
      r.count = 0;
      r.fade = uint8_t(y < stripFade ? (stripFade - y) * 18 / stripFade : 0);
      for (int k = 0; k < activeSheetCount && r.count < 5; k++) {
        const Sheet& s = *activeSheets[k];
        if (y < s.y || y >= s.y + s.h) continue;
        int inset = y < s.y + sheetRadius || y >= s.y + s.h - sheetRadius ? sheetRadius : 0;
        int at = r.count++;
        while (at > 0 && r.left[at - 1] > s.x + inset) {
          r.left[at] = r.left[at - 1];
          r.right[at] = r.right[at - 1];
          at--;
        }
        r.left[at] = int16_t(s.x + inset);
        r.right[at] = int16_t(s.x + s.w - inset);
      }
    }
    uint32_t started = micros();
    // The other core fills every other strip when the platform lends it.
    Fill mine{clipL, top, clipR, bottom, 0, 0};
    if (helpStart && helpWait) {
      helpStart(clipL, top, clipR, bottom);
      {
        PerfTimer t{33};
        fillStrips(mine, 1);
      }
      {
        PerfTimer t{34};
        helpWait();
      }
      pixels += helped.pixels;
      filled += helped.triangles;
    } else {
      fillStrips(mine, -1);
    }
    pixels += mine.pixels;
    filled += mine.triangles;
    filling += micros() - started;
  }
  fillMicros += filling;
  drawMasts();
  drawSigns();
  drawMicros += micros() - started;
}

// The platform's worker, when it has one: post hands it a request and returns at once; the
// worker then calls work() (below, outside the namespace) with the newest. Without one, the
// request is worked out at once.
void (*post)(const Request& q) = nullptr;

// ---- The map page's ground ------------------------------------------------------------------
// A picture of the ground, north up, at the map's own scale: coloured by height and lit from
// the north-west as the flight display is, water flat and blue, and ground that level flight
// would not clear amber. The worker builds it a slice at a time between its other work and
// hands it over whole; the drawing core turns and moves it under the map each frame, so the
// worker only starts another when the map has moved far, changed scale or the altitude has
// changed by 50 ft. Every request also reads the ground along the way ahead for the profile.
// The map's memory lives in PSRAM, whatever its size: internal DMA memory is for the card reads
// and the band copies, and a few small blocks taken from it fail both.
inline void* mapMalloc(size_t bytes) {
#ifdef MALLOC_CAP_SPIRAM
  if (void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM)) return p;
#endif
  return malloc(bytes);
}
constexpr int mapSide = 1024;  // Pixels each way: the map's farthest corner from its centre, and room to move.
constexpr int mapStep = 4;     // Pixels between the heights the picture is shaded from.
constexpr int mapNodes = mapSide / mapStep + 3;
struct MapPicture {
  uint32_t serial = 0;
  bool complete = false;  // Every chunk it needed had been read.
  double latitude = 0, longitude = 0;
  float ppn = 0, altitudeFt = NAN;
  uint16_t* pixels = nullptr;  // mapSide x mapSide, RGB565.
};
constexpr int profilePoints = 141, profileTowers = 24;
struct ProfileTower {
  float along;  // Miles ahead.
  uint16_t topFt, heightFt;
};
struct MapProfile {
  uint32_t at = 0;
  double latitude = 0, longitude = 0;  // Where it starts.
  float bearing = 0, rangeNm = 0;
  float groundFt[profilePoints];  // The highest of the store's samples around each point, across a wingspan or so.
  bool water[profilePoints];
  int towerCount = 0;
  ProfileTower tower[profileTowers];  // The tallest in a corridor 0.4 NM either side.
};
// Three of each, as for the meshes: the worker fills one, the drawing core reads another.
MapPicture pictures[3];
int pictureBack = 0, pictureFront = 1, pictureMiddle = 2;
const MapPicture* picture = nullptr;
MapProfile* profiles = nullptr;  // Three, in PSRAM.
int profileBack = 0, profileFront = 1, profileMiddle = 2;
const MapProfile* profile = nullptr;
MapAsk mapAsk;  // The drawing core's, sent with each request (MapScreen.h fills it).
bool askHighest = false;  // The drawing core's: Request::highest, while a start near an airport settles.
// The worker's: the heights the picture is shaded from, and one row of them between two rows.
struct MapNode {
  float r, g, b, shade, height, land;
};
MapNode* mapNode = nullptr;
MapNode* mapRow = nullptr;
bool mapAllocated = false, mapFailed = false;
struct MapBuild {
  bool running = false, retry = false, missing = false;
  int phase = 0, row = 0, level = 0;
  uint32_t serial = 0, startedAt = 0;
  float nodeMetres = 0;
  MapAsk ask;
  // What the nodes now hold, so a change of altitude alone only colours the picture again.
  bool nodesKnown = false;
  double nodeLatitude = 0, nodeLongitude = 0;
  float nodePpn = 0;
};
MapBuild mapBuild;
uint32_t mapBuildMicros = 0, mapBuildStart = 0;  // The last whole picture's, for the reports; when this one began.

bool allocateMap() {
  if (mapAllocated) return true;
  if (mapFailed) return false;
  mapNode = static_cast<MapNode*>(mapMalloc(sizeof(MapNode) * mapNodes * mapNodes));
  mapRow = static_cast<MapNode*>(mapMalloc(sizeof(MapNode) * mapNodes));
  profiles = static_cast<MapProfile*>(mapMalloc(sizeof(MapProfile) * 3));
  bool ok = mapNode && mapRow && profiles;
  if (profiles)
    for (int i = 0; i < 3; i++) new (&profiles[i]) MapProfile();
  for (MapPicture& p : pictures) ok = ok && (p.pixels = static_cast<uint16_t*>(mapMalloc(sizeof(uint16_t) * mapSide * mapSide)));
  if (!ok) {
    free(mapNode);
    free(mapRow);
    free(profiles);
    mapNode = mapRow = nullptr;
    profiles = nullptr;
    for (MapPicture& p : pictures) {
      free(p.pixels);
      p.pixels = nullptr;
    }
    mapFailed = true;
    return false;
  }
  return mapAllocated = true;
}
// The drawing core takes the newest picture and profile, if there are any it has not had.
inline void acquireMap() {
  if (__atomic_load_n(&pictureMiddle, __ATOMIC_ACQUIRE) & fresh) {
    pictureFront = __atomic_exchange_n(&pictureMiddle, pictureFront, __ATOMIC_ACQ_REL) & 3;
    picture = &pictures[pictureFront];
  }
  if (__atomic_load_n(&profileMiddle, __ATOMIC_ACQUIRE) & fresh) {
    profileFront = __atomic_exchange_n(&profileMiddle, profileFront, __ATOMIC_ACQ_REL) & 3;
    profile = &profiles[profileFront];
  }
}
// Metres between the samples of a level, north-south.
inline float levelMetres(int k) {
  return base * float(1 << k) * 30.87f;
}
// The coarsest level with samples no farther apart than `metres`.
inline int levelFor(float metres) {
  int k = 0;
  while (k + 1 < levels && levelMetres(k + 1) <= metres) k++;
  return k;
}
// Height in metres between the four samples around a point, and how much of it is water.
inline float storeHeight(int k, double latitude, double longitude, float& wet) {
  double per = 3600 / (base * double(1 << k));
  double r = (90 - latitude) * per, c = (longitude + 180) * per;
  long i = long(floor(r)), j = long(floor(c));
  float fr = float(r - i), fc = float(c - j);
  int16_t a = sample(k, i, j), b = sample(k, i, j + 1), d = sample(k, i + 1, j), e = sample(k, i + 1, j + 1);
  float top = metres(a) + (metres(b) - metres(a)) * fc, bottom = metres(d) + (metres(e) - metres(d)) * fc;
  float wa = float(a & 1) + float((b & 1) - (a & 1)) * fc, wb = float(d & 1) + float((e & 1) - (d & 1)) * fc;
  wet = wa + (wb - wa) * fr;
  return top + (bottom - top) * fr;
}
// The highest of the four samples around a point: the profile never shaves a peak. Water when
// all four are.
inline float storeHighest(int k, double latitude, double longitude, bool& wet) {
  double per = 3600 / (base * double(1 << k));
  long i = long(floor((90 - latitude) * per)), j = long(floor((longitude + 180) * per));
  int16_t s[4] = {sample(k, i, j), sample(k, i, j + 1), sample(k, i + 1, j), sample(k, i + 1, j + 1)};
  float top = -1e9f;
  wet = true;
  for (int16_t v : s) {
    top = fmaxf(top, metres(v));
    wet = wet && (v & 1);
  }
  return top;
}
// The map's colours by height, in metres: dark, so magenta, amber and ice stay the loudest.
inline void hypso(float m, float& r, float& g, float& b) {
  static const float table[][4] = {{0, 28, 38, 31},       {150, 33, 44, 32},     {450, 45, 50, 36},  {900, 60, 59, 45},
                                   {1500, 80, 77, 68},    {2100, 104, 104, 104}, {2900, 150, 158, 168}};
  constexpr int n = sizeof(table) / sizeof(table[0]);
  int i = 1;
  while (i < n - 1 && table[i][0] < m) i++;
  const float *lo = table[i - 1], *hi = table[i];
  float t = fmaxf(0, fminf(1, (m - lo[0]) / (hi[0] - lo[0])));
  r = lo[1] + (hi[1] - lo[1]) * t;
  g = lo[2] + (hi[2] - lo[2]) * t;
  b = lo[3] + (hi[3] - lo[3]) * t;
}

// The ground along the way ahead, every request: 141 points over the range, each the highest of
// the store around it and 0.25 NM either side; and the tallest towers within 0.4 NM of the line.
void buildProfile(const MapAsk& a, uint32_t at) {
  MapProfile& p = profiles[profileBack];
  p.at = at;
  p.latitude = a.fromLatitude;
  p.longitude = a.fromLongitude;
  p.bearing = a.bearing;
  p.rangeNm = a.rangeNm;
  int k = levelFor(a.rangeNm * 1852 / (profilePoints - 1));
  float ub = sinf(a.bearing * degree), vb = cosf(a.bearing * degree);
  double toLongitude = 1 / (60 * fmax(.05, cos(a.fromLatitude * double(degree))));
  for (int i = 0; i < profilePoints; i++) {
    float d = a.rangeNm * i / (profilePoints - 1), top = -1e9f;
    bool wet = true;
    for (float side : {-.25f, 0.f, .25f}) {
      float east = ub * d + vb * side, north = vb * d - ub * side;
      bool w;
      top = fmaxf(top, storeHighest(k, a.fromLatitude + north / 60.0, a.fromLongitude + east * toLongitude, w));
      wet = wet && w;
    }
    p.groundFt[i] = top / .3048f;
    p.water[i] = wet;
  }
  p.towerCount = 0;
  const Obstacles* set = __atomic_load_n(&obstacleSet, __ATOMIC_ACQUIRE);
  if (set && set->count) {
    float north = vb * a.rangeNm;
    double south = a.fromLatitude + fminf(0, north) / 60.0 - .5 / 60, top = a.fromLatitude + fmaxf(0, north) / 60.0 + .5 / 60;
    unsigned lo = 0, hi = set->count;
    while (lo < hi) {
      unsigned mid = (lo + hi) / 2;
      if (set->data[mid].latitude < south)
        lo = mid + 1;
      else
        hi = mid;
    }
    float shrink = float(1 / toLongitude);
    for (unsigned i = lo; i < set->count && set->data[i].latitude <= top; i++) {
      const Obstacle& o = set->data[i];
      float east = float(wrap(o.longitude - a.fromLongitude)) * shrink, northNm = float(o.latitude - a.fromLatitude) * 60;
      float along = east * ub + northNm * vb, side = east * vb - northNm * ub;
      if (along < .2f || along > a.rangeNm || fabsf(side) > .4f) continue;
      ProfileTower t{along, uint16_t(o.top & 0x7fff), uint16_t(o.height & 0xfff)};
      if (p.towerCount < profileTowers)
        p.tower[p.towerCount++] = t;
      else {
        int low = 0;
        for (int j = 1; j < profileTowers; j++)
          if (p.tower[j].topFt < p.tower[low].topFt) low = j;
        if (t.topFt > p.tower[low].topFt) p.tower[low] = t;
      }
    }
  }
  profileBack = __atomic_exchange_n(&profileMiddle, profileBack | fresh, __ATOMIC_ACQ_REL) & 3;
}

// Where node (a, b) is: a column and a row of mapStep pixels, the first just outside the picture.
inline void nodePlace(const MapAsk& m, float cosLatitude, int a, int b, double& latitude, double& longitude) {
  float east = ((a - 1) * mapStep - mapSide / 2) / m.ppn, north = (mapSide / 2 - (b - 1) * mapStep) / m.ppn;
  latitude = m.latitude + north / 60.0;
  longitude = m.longitude + east / (60.0 * cosLatitude);
}
void startPicture(const MapAsk& a, uint32_t at) {
  MapBuild& b = mapBuild;
  bool same = b.nodesKnown && b.nodeLatitude == a.latitude && b.nodeLongitude == a.longitude && b.nodePpn == a.ppn;
  b.ask = a;
  b.serial = a.serial;
  b.running = true;
  b.retry = false;
  b.startedAt = at;
  b.row = 0;
  b.phase = same ? 2 : 0;  // The same place and scale: the heights are known, only the colours change.
  if (!same) {
    b.missing = false;
    b.nodesKnown = false;
    b.nodeMetres = mapStep / a.ppn * 1852;
    b.level = levelFor(b.nodeMetres);
  }
  mapBuildStart = micros();
}
// A slice of the picture: node rows, then their shading, then picture rows, for about `budget`
// microseconds. Returns when the slice is done or the picture is.
void slicePicture(uint32_t budget) {
  MapBuild& b = mapBuild;
  const MapAsk& m = b.ask;
  float cosLatitude = float(fmax(.05, cos(m.latitude * double(degree))));
  uint32_t started = micros();
  bool missed = missing;
  missing = false;
  while (b.running && micros() - started < budget) {
    if (b.phase == 0) {
      // Heights at the nodes, a row of them at a time, between the store's own samples.
      for (int a = 0; a < mapNodes; a++) {
        double latitude, longitude;
        nodePlace(m, cosLatitude, a, b.row, latitude, longitude);
        MapNode& n = mapNode[b.row * mapNodes + a];
        n.height = storeHeight(b.level, latitude, longitude, n.land);  // `land` holds the water for now.
      }
      if (++b.row == mapNodes) {
        b.phase = 1;
        b.row = 0;
      }
    } else if (b.phase == 1) {
      // Light and colour at the nodes, slopes made a little steeper, as the mockup and the
      // flight display have it.
      float span = 2 * b.nodeMetres;
      for (int a = 0; a < mapNodes; a++) {
        int row = b.row, west = a ? a - 1 : a, east = a + 1 < mapNodes ? a + 1 : a;
        int north = row ? row - 1 : row, south = row + 1 < mapNodes ? row + 1 : row;
        MapNode& n = mapNode[row * mapNodes + a];
        float gx = 2.2f * (mapNode[row * mapNodes + east].height - mapNode[row * mapNodes + west].height) / span;
        float gy = 2.2f * (mapNode[north * mapNodes + a].height - mapNode[south * mapNodes + a].height) / span;
        float lit = (.5f * gx - .5f * gy + .7071f) / sqrtf(gx * gx + gy * gy + 1) / .7071f;
        float shade = .5f + .62f * fmaxf(0, fminf(1.5f, lit));
        float wet = n.land, w = fmaxf(0, fminf(1, wet * 1.6f - .3f));
        float r, g, bl;
        hypso(fmaxf(0, n.height), r, g, bl);
        n.r = r * shade * (1 - w) + 9 * w;
        n.g = g * shade * (1 - w) + 22 * w;
        n.b = bl * shade * (1 - w) + 38 * w;
        n.shade = shade * (1 - w) + w;
        n.land = w > .5f ? 0 : 1;
      }
      if (++b.row == mapNodes) {
        b.phase = 2;
        b.row = 0;
        b.nodesKnown = true;
        b.nodeLatitude = m.latitude;
        b.nodeLongitude = m.longitude;
        b.nodePpn = m.ppn;
      }
    } else {
      // Picture rows: the two node rows either side blended once, then along the row. Amber
      // ground blends in over 60 ft, so its edge is a smooth line, not steps. Dithered, as
      // RGB565 has few steps this dark.
      static const float order[4][4] = {{0, .5f, .125f, .625f}, {.75f, .25f, .875f, .375f},
                                        {.1875f, .6875f, .0625f, .5625f}, {.9375f, .4375f, .8125f, .3125f}};
      bool amberOn = isfinite(m.altitudeFt);
      float edge = (m.altitudeFt - 100) * .3048f, soft = 1 / (60 * .3048f);
      int y = b.row;
      float fy = (y + .5f) / mapStep + 1;
      int r0 = int(fy);
      float t = fy - r0;
      const MapNode *up = mapNode + r0 * mapNodes, *down = up + mapNodes;
      for (int a = 0; a < mapNodes; a++) {
        MapNode& o = mapRow[a];
        o.r = up[a].r + (down[a].r - up[a].r) * t;
        o.g = up[a].g + (down[a].g - up[a].g) * t;
        o.b = up[a].b + (down[a].b - up[a].b) * t;
        o.shade = up[a].shade + (down[a].shade - up[a].shade) * t;
        o.height = up[a].height + (down[a].height - up[a].height) * t;
        o.land = up[a].land + (down[a].land - up[a].land) * t;
      }
      uint16_t* out = pictures[pictureBack].pixels + y * mapSide;
      const float* dither = order[y & 3];
      for (int x = 0; x < mapSide; x++) {
        float fx = (x + .5f) / mapStep + 1;
        int a = int(fx);
        float u = fx - a;
        const MapNode &p = mapRow[a], &q = mapRow[a + 1];
        float r = p.r + (q.r - p.r) * u, g = p.g + (q.g - p.g) * u, bl = p.b + (q.b - p.b) * u;
        if (amberOn) {
          float h = p.height + (q.height - p.height) * u;
          float k = (h - edge) * soft + .5f;
          if (k > 0) {
            float land = p.land + (q.land - p.land) * u, s = p.shade + (q.shade - p.shade) * u;
            k = (k > 1 ? 1 : k) * .62f * land;
            r += (168 * s - r) * k;
            g += (106 * s - g) * k;
            bl += (20 * s - bl) * k;
          }
        }
        float d = dither[x & 3];
        int ri = int(r * (31 / 255.f) + d), gi = int(g * (63 / 255.f) + d), bi = int(bl * (31 / 255.f) + d);
        out[x] = uint16_t((ri > 31 ? 31 : ri) << 11 | (gi > 63 ? 63 : gi) << 5 | (bi > 31 ? 31 : bi));
      }
      if (++b.row == mapSide) {
        MapPicture& p = pictures[pictureBack];
        p.serial = b.serial;
        p.complete = !b.missing && !missing;
        p.latitude = m.latitude;
        p.longitude = m.longitude;
        p.ppn = m.ppn;
        p.altitudeFt = m.altitudeFt;
        b.retry = !p.complete;
        b.running = false;
        mapBuildMicros = micros() - mapBuildStart;
        pictureBack = __atomic_exchange_n(&pictureMiddle, pictureBack | fresh, __ATOMIC_ACQ_REL) & 3;
      }
    }
  }
  if (b.phase < 2) b.missing = b.missing || missing;
  missing = missed || missing;
}
// The map's share of a request, on the worker.
void mapWork(const Request& q) {
  const MapAsk& a = q.map;
  if (!a.want || !fetch || !allocate() || !allocateMap()) return;
  if (a.profile) buildProfile(a, q.at);
  // A new picture when one is asked for; the same again when chunks were missing from the last,
  // as they will have been read by now.
  if (a.serial != mapBuild.serial)
    startPicture(a, q.at);
  else if (!mapBuild.running && mapBuild.retry && q.at - mapBuild.startedAt > 500) {
    mapBuild.nodesKnown = false;
    startPicture(a, q.at);
  }
  // On the worker a slice at a time; without one, as on the desktop and in the browser, about
  // as much each frame.
  // Off the flight display the worker builds no view and has the time to spare.
  if (mapBuild.running) slicePicture(!post ? 8000 : q.view ? 15000 : 45000);
}

// ---- The glide (Glide.h) --------------------------------------------------------------------
// The store as the glide asks for it: the highest of the four samples around a point, so a
// crest is never shaved, and only from the three finest levels: the ones above are averages,
// which lower a ridge.
struct GlideGround {
  int level = 0;
  long row0 = 0, col0 = 0;
  float rowAt = 0, colAt = 0, perMetre = 0, cos0 = 1, sin0 = 0;
  bool was = false;
  bool known() const { return fetch && allocate(); }
  float start(double latitude, double longitude, float spacing) {
    level = levelFor(spacing + 1);
    if (level > 2) level = 2;
    double per = 3600 / (base * double(1 << level));
    double r = (90 - latitude) * per, c = (longitude + 180) * per;
    row0 = long(floor(r));
    col0 = long(floor(c));
    rowAt = float(r - row0);
    colAt = float(c - col0);
    perMetre = float(per / 111194.9);
    cos0 = cosf(float(latitude) * degree);
    sin0 = sinf(float(latitude) * degree);
    was = missing;
    missing = false;
    return levelMetres(level);
  }
  // Feet, so many metres north and east of the start. A degree of longitude is shorter toward
  // the pole: the cosine is the point's, not the start's.
  float operator()(float north, float east) const {
    float r = rowAt - north * perMetre, c = colAt + east * perMetre / (cos0 - sin0 * north * (1 / radius));
    long i = row0 + long(floorf(r)), j = col0 + long(floorf(c));
    float top = fmaxf(fmaxf(metres(sample(level, i, j)), metres(sample(level, i, j + 1))),
                      fmaxf(metres(sample(level, i + 1, j)), metres(sample(level, i + 1, j + 1))));
    glide::sweepSamples++;
    return top * (1 / .3048f);
  }
  // Some of it came from a chunk not read yet. The flag goes back as it was found for the map.
  bool partial() {
    bool some = missing;
    missing = was || some;
    return some;
  }
};
// The glide's share of a request: the fields, then the area a few bearings at a time, so the
// view and the map never wait for it.
inline void glideWork(const Request& q) {
  uint32_t started = micros();
  GlideGround store;
  uint32_t before = glide::sweepSamples;
  if (glide::work(q.glide, store, post ? 16 : 32)) glide::sweeps++;
  if (glide::sweepSamples == before) return;
  uint32_t took = micros() - started;
  glide::sweepMicros += took;
  if (took > glide::sweepWorstMicros) glide::sweepWorstMicros = took;
}
}  // namespace terrain

// Where the terrain is seen from: the GPS fix and GPS altitude, or the simulator. Without a
// position, an altitude or a heading there is no terrain and the flat grid stays.
// Height above the geoid for the terrain: GPS, the simulator's included. Never barometric.
// The synthetic view stands on the last position while the aircraft is parked without a fix:
// it is where the aircraft is. Never while flying without one: ground drawn from a guess
// would look like a clearance.
inline bool viewPlaced(const Shown& s) { return s.position || (s.placeSource == PositionSource::Last && s.place); }
inline float terrainAltitudeFt(const Shown& s) {
  if (s.gpsAlt) return s.gpsAltFt;
  if (s.position || s.placeSource != PositionSource::Last) return NAN;
  // Parked: eye height over the ground under the aircraft, once the terrain there has been
  // read. Until then the altimeter, which is near enough to read the ground.
  const terrain::Mesh* m = terrain::front;
  if (m && isfinite(m->ground)) return m->ground / .3048f + 6;
  return s.alt ? s.altFt : 0;
}
// The worker's whole job for one request, on the panel's second core: the windows, the mesh
// and its signs, and the path ahead.
inline void terrainWork(const terrain::Request& q) {
  uint32_t started = micros();
  terrain::Mesh* m = terrain::start(q);
  bool viewed = m && q.view && terrain::buildView(q);
  terrain::part("signs");
  if (viewed) {
    // The one being flown to, out to 40 NM, then the nearest within 12 NM. The nearest are
    // looked up again each second, or after a jump of half a mile.
    auto ground = [](double latitude, double longitude, int16_t elevationFt) {
      return elevationFt != -32768 ? elevationFt * .3048f : terrain::heightAt(latitude, longitude);
    };
    bool toSigned = q.to && roughNm(q.latitude, q.longitude, q.toLatitude, q.toLongitude) < 40 &&
                    terrain::addSign(q.toIdent, q.toLatitude, q.toLongitude,
                                     ground(q.toLatitude, q.toLongitude, q.toElevationFt), true);
    static NearAirport near[8];
    static unsigned nearCount = 0;
    static uint32_t nearAt = 0;
    static double nearLatitude = 1e9, nearLongitude = 0;
    if (q.at - nearAt > 1000 || roughNm(nearLatitude, nearLongitude, q.latitude, q.longitude) > .5f) {
      nearAt = q.at;
      nearLatitude = q.latitude;
      nearLongitude = q.longitude;
      nearCount = nearestAirports(q.latitude, q.longitude, near, 8, 0, true);
    }
    for (unsigned k = 0; k < nearCount && near[k].nauticalMiles < 12; k++) {
      const navdata::Airport& a = navdata::airports[near[k].index];
      if (q.to && !strcmp(a.ident, q.toIdent)) continue;
      // A waypoint on the aerodrome (a runway's threshold on the final) is its sign: the two
      // names would stand on each other all the way in, and part only over the fence.
      if (toSigned &&
          roughNm(a.latitude, a.longitude, q.toLatitude, q.toLongitude) < fmaxf(1, a.runwayHundredsFt * (100 / 6076.f)))
        continue;
      terrain::addSign(a.ident, a.latitude, a.longitude, ground(a.latitude, a.longitude, a.elevationFt), false);
    }
  }
  if (q.valid) terrain::phasing.watch(q);
  terrain::part("ground points");
  if (m) {
    const terrain::GroundAsk& g = q.groundAsk;
    // As the mesh places its points (spaceOf).
    double perNorth = 1 / (double(terrain::degree) * terrain::radius),
           perEast = perNorth / fmax(.05, cos(g.latitude * 0.017453292519943295));
    for (int i = 0; i < g.count && i < terrain::groundPoints; i++)
      m->groundM[i] =
          terrain::heightAt(g.latitude + g.north[i] * perNorth, g.longitude + g.east[i] * perEast);
    m->groundSerial = g.serial;
  }
  terrain::part("look ahead");
  if (m && q.look) {
    // The three nearest aerodromes within 5 NM are kept out: a landing meets their ground on
    // purpose. Every 2 s, and at once after a jump of a mile (a fix regained somewhere else).
    static terrain::Keepout keep[3];
    static int keeps = 0;
    static uint32_t keptAt = 0;
    static double keptLatitude = 1e9, keptLongitude = 0;
    if (q.at - keptAt > 2000 || roughNm(keptLatitude, keptLongitude, q.latitude, q.longitude) > 1) {
      keptAt = q.at;
      keptLatitude = q.latitude;
      keptLongitude = q.longitude;
      NearAirport near[3];
      unsigned n = nearestAirports(q.latitude, q.longitude, near, 3);
      keeps = 0;
      for (unsigned k = 0; k < n; k++) {
        if (near[k].nauticalMiles > 5) break;
        const navdata::Airport& a = navdata::airports[near[k].index];
        float elevation = a.elevationFt != -32768 ? a.elevationFt * .3048f : terrain::heightAt(a.latitude, a.longitude);
        if (!isfinite(elevation)) continue;
        // Out to the far end of the longest runway from the reference point, wherever it lies.
        keep[keeps++] = {a.latitude, a.longitude, fmaxf(1852, a.runwayHundredsFt * 30.48f), elevation};
      }
      // The nearest runway threshold for the phase. An aerodrome on land a mile nearer than
      // any surveyed threshold (a strip the runway store lacks, or no store) stands in for one
      // at its reference point.
      // Each ranked by terrain::rankNm, a field behind the aircraft as if farther.
      terrain::Threshold& t = terrain::phasing.threshold;
      t = terrain::nearestThreshold(q.latitude, q.longitude, q.track);
      float rank = terrain::rankNm(t.nm, q.latitude, q.longitude, t.latitude, t.longitude, q.track);
      for (unsigned k = 0; k < n; k++) {
        const navdata::Airport& a = navdata::airports[near[k].index];
        if (!onLand(a)) continue;
        float nearRank =
            terrain::rankNm(near[k].nauticalMiles, q.latitude, q.longitude, a.latitude, a.longitude, q.track);
        if (nearRank + 1 < rank) {
          float elevationFt = float(a.elevationFt);
          if (a.elevationFt == -32768) elevationFt = terrain::heightAt(a.latitude, a.longitude) / .3048f;
          if (isfinite(elevationFt))
            t = {a.latitude, a.longitude, elevationFt, near[k].nauticalMiles, false, 0, 0,
                 a.runwayHundredsFt * (100 / 6076.f) / 2};
        }
        break;
      }
      // The nearest runway, for the premature descent. An aerodrome on land half a mile nearer than any
      // runway of the store has none in it: its reference point stands in, with half its longest runway
      // about it.
      terrain::Threshold& r = terrain::phasing.runway;
      r = terrain::nearestRunway(q.latitude, q.longitude);
      for (unsigned k = 0; k < n; k++) {
        const navdata::Airport& a = navdata::airports[near[k].index];
        if (!onLand(a)) continue;
        if (!(near[k].nauticalMiles + .5f >= r.nm)) {
          float elevationFt = float(a.elevationFt);
          if (a.elevationFt == -32768) elevationFt = terrain::heightAt(a.latitude, a.longitude) / .3048f;
          if (isfinite(elevationFt))
            r = {a.latitude, a.longitude, elevationFt, near[k].nauticalMiles, false, 0, 0,
                 a.runwayHundredsFt * (100 / 6076.f) / 2};
        }
        break;
      }
    }
    clearance::Margins margin = terrain::phasing.margins(q);
    static uint32_t joinedAt = 0;  // The last look that joined a final; 0 for none.
    terrain::JoinFinal join = terrain::joiningFinal(q.latitude, q.longitude, q.altitude, q.track, q.climb,
                                                    joinedAt && q.at - joinedAt <= 2000);
    if (isfinite(join.metres)) joinedAt = q.at ? q.at : 1;
    m->ahead = terrain::lookAhead(q.latitude, q.longitude, q.altitude, q.track, q.turnRate, q.speed, q.climb,
                                  keep, keeps, margin, q.escape, join,
                                  q.alerted ? clearance::heldHorizonS : clearance::horizonS);
    m->ahead.phase = terrain::phasing.phase;
    m->ahead.arriving = terrain::phasing.arriving;
    m->ahead.cautionFt = margin.cautionM / .3048f;
    const terrain::Threshold& t = terrain::phasing.threshold;
    m->ahead.thresholdNm =
        isfinite(t.elevationFt) ? roughNm(q.latitude, q.longitude, t.latitude, t.longitude) : NAN;
    m->ahead.runwayNm = terrain::runwayNm(terrain::phasing.runway, q.latitude, q.longitude);
    m->ahead.runwayFt = terrain::phasing.runway.elevationFt;
    m->looked = true;
  }
  // The airspace's walls, after the path ahead: an alert is not kept waiting for them.
  terrain::part("airspace");
  if (viewed) terrain::addAirspace(q);
  terrain::part("map");
  if (q.map.want) terrain::mapWork(q);
  terrain::part("glide");
  if (q.glide.want) terrain::glideWork(q);
  uint32_t took = micros() - started;
  terrain::buildMicros += took;
  if (took > terrain::buildWorstMicros) terrain::buildWorstMicros = took;
  terrain::builds++;
  terrain::publish();
}
// Whether the look-ahead looks: at the aircraft's flying speed (flyingSpeedKt, PanelState.h) by the
// airspeed or the groundspeed, as the airborne state judges it, and with a GPS track, which needs some
// groundspeed: 20 kt, so a headwind that holds the groundspeed under the flying speed still looks.
inline bool terrainSpeed(const Shown& s) {
  float flying = flyingSpeedKt();
  return s.gs && s.gsKt >= 20 && (s.gsKt >= flying || (s.ias && s.iasKt >= flying));
}
inline bool terrainLooking(const Shown& s) {
  return s.trk && terrainSpeed(s);
}
// The ways out of the ground ahead the worker tries (Terrain.h, Escape): the manual's climb here, or the
// glide's descent while the director glides; the groundspeed at the climb speed, in today's wind; the rate
// of the director's escape turn at the speed now. Nothing without an altitude or a speed.
inline terrain::Escape escapeFor(const Shown& s) {
  terrain::Escape e;
  if (!s.alt || !s.gs || s.gsKt < 20) return e;
  float tas = s.tas && s.tasKt > 40 ? s.tasKt : s.gsKt;
  bool gliding = glide::panel->active || (director.on && director.vertical == FlightDirector::Glide);
  if (gliding) {
    e.climb = s.vs ? s.vsFpm * (.3048f / 60) : -tas * 101.269f / aircraft.glideRatio * (.3048f / 60);
    e.speed = s.gsKt * .5144f;
  } else {
    float rate = climbRateFpm(s.altFt - baroOffsetFt);  // The manual's table is by pressure altitude.
    if (!isfinite(rate)) return e;
    e.climb = rate * (.3048f / 60);
    // The climb speed as true airspeed here, and the wind along the track as it is now.
    float ratio = s.tas && s.ias && s.iasKt > 40 ? s.tasKt / s.iasKt : 1 + .02f * fmaxf(0, s.altFt) / 1000;
    float wind = s.tas && s.tasKt > 40 ? s.gsKt - s.tasKt : 0;
    e.speed = fmaxf(20, aircraft.climbKt * ratio + wind) * .5144f;
  }
  e.turnRate = 1091 * tanf(FlightDirector::escapeBank * .0174533f) / fmaxf(tas, 40);
  e.keep = director.escaping();
  return e;
}
// Once a frame, on every page, from stepPanel: asks the worker for the ground of the next
// frame and the path ahead, and returns the path ahead it last worked out. Nothing ahead under
// the flying speed (terrainLooking), or without a fix, a GPS track and an altitude.
bool approachInbound();  // ApproachScreen.h.
inline terrain::Ahead terrainAhead(const Shown& s, uint32_t now) {
  if (!terrain::fetch) return {};
  terrain::Request q;
  q.at = now;
  float altitudeFt = terrainAltitudeFt(s);
  q.valid = viewPlaced(s) && isfinite(altitudeFt);
  q.view = q.valid && s.hdg && s.att && (page == Instrument || page == Altimeter);
  q.look = q.valid && terrainLooking(s);
  q.warning = terrain::warning;
  q.alerted = terrain::alerted;
  q.latitude = s.position ? s.latitude : s.placeLatitude;
  q.longitude = s.position ? s.longitude : s.placeLongitude;
  q.altitude = altitudeFt * .3048f;
  // The terrain needs a true heading. An estimated or relative one gives way to the GPS track.
  q.heading = !s.headingMagnetic && s.trk ? s.track
              : north.magnetic                      ? s.heading + north.variation
                                                    : s.heading;
  q.pitch = s.pitch;
  q.track = s.track;
  // On a final, lined up within 20 degrees and 0.3 NM, the path goes on down it: the pilot's corrections
  // are turns of a degree or two a second, and carried on for 45 s the one at 1.4 NM on Billy Bishop's 26
  // final in a northerly and moderate turbulence curved the path into the towers north of the runway,
  // OBSTACLE on 8 of 12 such days and on none in still air.
  bool lined = isfinite(q.altitude) && isfinite(s.track) &&
               isfinite(terrain::finalNm(q.latitude, q.longitude, q.altitude, s.track));
  q.turnRate = s.turn && !lined ? s.turnRate : 0;
  q.speed = s.gsKt * .5144f;
  q.climb = s.vs ? s.vsFpm * (.3048f / 60) : 0;
  q.airGround = airGroundState.state;
  q.escape = escapeFor(s);
  q.inbound = approachInbound();
  if (leg.active) {
    q.to = true;
    strncpy(q.toIdent, leg.to.ident, sizeof(q.toIdent) - 1);
    q.toLatitude = leg.to.latitude;
    q.toLongitude = leg.to.longitude;
    q.toElevationFt = leg.to.elevationFt;
  }
  q.sim = !live;
  q.simLatitude = simLatitudeNow();
  q.simLongitude = simLongitudeNow();
  q.highest = q.sim && terrain::askHighest;
  q.map = terrain::mapAsk;
  q.map.want = q.map.want && page == MapPage;
  q.glide = glide::ask;
  q.groundAsk = terrain::groundAsk;
  q.air = terrain::airAsk;
  if (terrain::post)
    terrain::post(q);
  else
    terrainWork(q);
  terrain::acquire();
  const terrain::Mesh* m = terrain::front;
  if (!q.look || !m || !m->looked || int32_t(now - m->at) > 1500) return {};
  return m->ahead;
}
// Once a frame of the outside view, after its glass panels are known: the newest mesh at this
// frame's attitude.
inline void prepareTerrain(const Shown& s, const Attitude& att) {
  terrain::active = false;
  if (!terrain::fetch || !viewPlaced(s) || !s.hdg) return;
  terrain::place(att, frameNow);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
