// The panel's code inside the app (see CMakeLists.txt): its readers of terrain regions, the
// navigation database and the approach pack, for the app's outside view, map and lists, and the
// phone's own copy of the panel's terrain store (tools/phone/GroundCache.h). The app has no
// simulator of its own: the panel's code here never flies, it only reads.
//
// One lock guards the panel's code: it is written for one thread. The ground cache has its own,
// so the outside view's builders never wait on a search of the database; it is never taken with
// the panel's held, and the panel's only inside the cache's (its region, behind it).
#include <jni.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include <Arduino.h>
#include "tools/phone/SimPanel.h"
#include "tools/phone/GroundCache.h"

namespace {
std::mutex panelLock;
groundcache::Cache ground;
// The runway and obstacle tables fetched from the panel (PackKind Runways and Obstacles), records
// only: preferred to a region's. Under panelLock.
std::vector<uint8_t> runwayTable, obstacleTable;
// A table file as the store writes it: "GNCR" or "GNCO", u16 version 1, u16 0, u32 count, u32 the
// records' CRC-32, then the records. Its records, or nothing when it is not one.
bool tableRecords(const uint8_t* p, size_t n, const char* magic, size_t size, std::vector<uint8_t>& out) {
  if (n < 16 || memcmp(p, magic, 4) || p[4] != 1 || p[5] || p[6] || p[7]) return false;
  uint32_t count, sum;
  memcpy(&count, p + 8, 4);
  memcpy(&sum, p + 12, 4);
  if (n != 16 + size_t(count) * size || (sum && checksum32(p + 16, n - 16) != sum)) return false;
  out.assign(p + 16, p + n);
  return true;
}
// Where the region has chunks, copied out of it when it is loaded: a chunk outside these boxes is
// told Missing without the panel's lock, which the drawing and the panel's readers hold for long.
// Written only while `regionOn` is false.
std::atomic<bool> regionOn{false};
struct Box {
  long row = 0, col = 0, rows = 0, cols = 0;
} regionBox[region::levels];
bool inRegionBox(int level, long row, long col) {
  if (!regionOn.load(std::memory_order_acquire) || level < 0 || level >= region::levels) return false;
  const Box& b = regionBox[level];
  return row >= b.row && col >= b.col && row < b.row + b.rows && col < b.col + b.cols;
}
// The region behind the cache: what it has of a chunk, and its heights.
uint8_t regionKind(int level, long row, long col) {
  if (!inRegionBox(level, row, col)) return groundcache::Missing;
  std::lock_guard<std::mutex> hold(panelLock);
  if (!terrain::fetch || level < 0 || level >= region::levels) return groundcache::Missing;
  const region::Level& l = region::level[level];
  long r = row - l.row, c = col - l.col;
  if (r < 0 || c < 0 || r >= l.rows || c >= l.cols) return groundcache::Missing;
  return l.index[r * l.cols + c] < 0 ? groundcache::Water : groundcache::Heights;
}
bool regionRead(int level, long row, long col, int16_t* out) {
  if (!inRegionBox(level, row, col)) return false;
  std::lock_guard<std::mutex> hold(panelLock);
  if (!terrain::fetch) return false;
  const region::Level& l = region::level[level];
  long r = row - l.row, c = col - l.col;
  if (r < 0 || c < 0 || r >= l.rows || c >= l.cols || l.index[r * l.cols + c] < 0) return false;
  memcpy(out, region::chunks + size_t(l.index[r * l.cols + c]) * 65536, groundcache::chunkBytes);
  return true;
}
struct Behind {
  Behind() {
    ground.secondaryKind = regionKind;
    ground.secondaryRead = regionRead;
  }
} behind;
std::string field(const char* text, size_t most) {
  std::string s(text, strnlen(text, most));
  for (char& c : s)
    if (c == '\t' || c == '\n') c = ' ';
  return s;
}
// Goes up with each airspace store the panel's reader takes, under panelLock: an answer about one
// store is never read against another.
std::atomic<int> airspaceStores{0};
// A string of the store's for a line of tab-separated fields: no tab or line end in it, and
// nothing JNI's strings cannot hold (a byte that is not part of a one, two or three byte UTF-8
// character becomes '?').
std::string plain(const char* text) {
  std::string s;
  for (const uint8_t* p = reinterpret_cast<const uint8_t*>(text); *p;) {
    int more = *p < 0x80 ? 0 : (*p & 0xE0) == 0xC0 && *p >= 0xC2 ? 1 : (*p & 0xF0) == 0xE0 ? 2 : -1;
    bool whole = more >= 0;
    for (int k = 1; whole && k <= more; k++) whole = (p[k] & 0xC0) == 0x80;
    if (!whole) {
      s += '?';
      p++;
      continue;
    }
    if (*p == '\t' || *p == '\n' || *p == '\r') s += ' ';
    else s.append(reinterpret_cast<const char*>(p), size_t(more) + 1);
    p += more + 1;
  }
  return s;
}
void waypointLine(std::string& out, const Waypoint& w, float nm) {
  char numbers[96];
  snprintf(numbers, sizeof(numbers), "\t%.7f\t%.7f\t%d\t%.2f\n", w.latitude, w.longitude, int(w.elevationFt), nm);
  out += std::to_string(int(w.kind)) + "\t" + field(w.ident, sizeof(w.ident)) + "\t" + field(w.name, sizeof(w.name)) + numbers;
}
}  // namespace

#define JNI(type, name) extern "C" JNIEXPORT type JNICALL Java_org_truehorizon_app_nat_Native_##name

// ---- Data ---------------------------------------------------------------------------------------
// A terrain region (web/refresh/region.py's layout, already unzipped). The panel's reader keeps it.
JNI(jint, loadRegion)(JNIEnv* env, jobject, jbyteArray data) {
  int chunks;
  {
    std::lock_guard<std::mutex> hold(panelLock);
    regionOn.store(false, std::memory_order_release);
    jsize size = env->GetArrayLength(data);
    uint8_t* to = regionBuffer(uint32_t(size));
    if (!to) return -1;
    env->GetByteArrayRegion(data, 0, size, reinterpret_cast<jbyte*>(to));
    chunks = regionReady();
    if (chunks > 0 && terrain::fetch) {
      for (int k = 0; k < region::levels; k++)
        regionBox[k] = {region::level[k].row, region::level[k].col, region::level[k].rows, region::level[k].cols};
      regionOn.store(true, std::memory_order_release);
    }
  }
  ground.secondaryChanged();  // Not under the panel's lock: the cache's comes first.
  return chunks;
}
JNI(void, clearRegion)(JNIEnv*, jobject) {
  {
    std::lock_guard<std::mutex> hold(panelLock);
    regionOn.store(false, std::memory_order_release);
    regionClear();
  }
  ground.secondaryChanged();
}
JNI(jint, loadAirspace)(JNIEnv* env, jobject, jbyteArray data) {
  std::lock_guard<std::mutex> hold(panelLock);
  jsize size = env->GetArrayLength(data);
  uint8_t* to = airspaceBuffer(uint32_t(size));
  if (!to) return -1;
  env->GetByteArrayRegion(data, 0, size, reinterpret_cast<jbyte*>(to));
  int count = simpanel::airspaceTaken();
  if (count > 0) airspaceStores.fetch_add(1, std::memory_order_release);
  return count;
}
// The approach pack at <root>/approach/approaches.bin. The number of aerodromes in it, or -1.
JNI(jint, loadApproaches)(JNIEnv* env, jobject, jstring root) {
  std::lock_guard<std::mutex> hold(panelLock);
  const char* path = env->GetStringUTFChars(root, nullptr);
  int count = approachpack::open(path) ? int(approachpack::pack.count) : -1;
  env->ReleaseStringUTFChars(root, path);
  return count;
}
// True when a region is loaded (Import.kt).
JNI(jboolean, hasRegion)(JNIEnv*, jobject) {
  std::lock_guard<std::mutex> hold(panelLock);
  return terrain::fetch ? JNI_TRUE : JNI_FALSE;
}

// ---- The ground: the phone's copy of the panel's terrain store (tools/phone/GroundCache.h) -------
// Opens the store `tag`'s folder under `root`; the folders of other stores go when `others`.
JNI(jboolean, groundOpen)(JNIEnv* env, jobject, jstring root, jint tag, jboolean others) {
  const char* path = env->GetStringUTFChars(root, nullptr);
  bool ok = ground.open(path, uint32_t(tag), others);
  env->ReleaseStringUTFChars(root, path);
  return ok;
}
JNI(void, groundClose)(JNIEnv*, jobject) { ground.close(); }
// The other stores' folders, once a chunk of the open one has passed the panel's signature.
JNI(void, groundDropOthers)(JNIEnv*, jobject) { ground.dropOthers(); }
JNI(jint, groundTag)(JNIEnv*, jobject) { return jint(ground.tag()); }
JNI(jint, groundSerial)(JNIEnv*, jobject) { return jint(ground.serial()); }
// A chunk from the panel, its signature already checked: `kind` is the link's GroundKind.
JNI(jboolean, groundPut)(JNIEnv* env, jobject, jint level, jint row, jint col, jint kind, jbyteArray packed, jint bytes, jint sum) {
  std::vector<uint8_t> data(size_t(bytes > 0 ? bytes : 0));
  if (bytes > 0) {
    if (env->GetArrayLength(packed) < bytes) return JNI_FALSE;
    env->GetByteArrayRegion(packed, 0, bytes, reinterpret_cast<jbyte*>(data.data()));
  }
  return ground.put(level, row, col, uint8_t(kind), data.data(), data.size(), uint32_t(sum));
}
// What is known of a chunk: GroundKind, or 254 when nothing.
JNI(jint, groundKind)(JNIEnv*, jobject, jint level, jint row, jint col) { return ground.kind(level, row, col); }
// A square of samples at one level: `n` by `n`, every `step`th from (row, col). Each the store's own
// number: even metres, with bit 0 set over water. Bits: 1 land, 2 some from a coarser level than
// asked (its chunk is not here yet), 4 some from no level at all. The chunks of `level` not here go
// into `missed` (as GroundCache keys), when it is given; `missed[0]` is set to how many first, at
// index 0, and they follow.
JNI(jint, heights)(JNIEnv* env, jobject, jint level, jint row, jint col, jint n, jint step, jshortArray out, jlongArray missed) {
  if (level < 0 || level >= groundcache::levels || n <= 0 || env->GetArrayLength(out) < n * n) return 4;
  std::vector<int16_t> v(size_t(n) * n);
  // The chunks missed: a count, then the keys, as many as `missed` has room for (32 at most).
  constexpr int room = 32;
  uint64_t keys[room];
  int most = missed ? std::min(room, int(env->GetArrayLength(missed)) - 1) : 0;
  int count = 0;
  int found = ground.heights(level, row, col, n, step, v.data(), most > 0 ? keys : nullptr, most, &count);
  env->SetShortArrayRegion(out, 0, n * n, v.data());
  if (most > 0) {
    jlong w[room + 1];
    w[0] = count;
    for (int i = 0; i < count; i++) w[i + 1] = jlong(keys[i]);
    env->SetLongArrayRegion(missed, 0, count + 1, w);
  }
  return found;
}
// Metres above the geoid at a point; not a number where nothing is known.
JNI(jfloat, groundM)(JNIEnv*, jobject, jdouble latitude, jdouble longitude) { return ground.metres(latitude, longitude); }
// The missing chunks of `level` nearest (row, col), ring by ring from ring `from` to `reach`, at
// most `most` (and the array's length), as keys into `out` (groundcache::Cache::nearestMissing).
// How many, with the ring of the first of them above it: (first << 32) | count.
JNI(jlong, groundNearestMissing)(JNIEnv* env, jobject, jint level, jint row, jint col, jint from, jint reach, jdouble wide,
                                 jboolean landUnder, jlongArray out, jint most) {
  jsize room = env->GetArrayLength(out);
  if (most > room) most = room;
  if (most <= 0) return 0;
  std::vector<uint64_t> keys(static_cast<size_t>(most));
  int first = 0;
  int n = ground.nearestMissing(level, row, col, from, reach, wide, landUnder, keys.data(), most, &first);
  env->SetLongArrayRegion(out, 0, n, reinterpret_cast<const jlong*>(keys.data()));
  return (jlong(first) << 32) | jlong(n);
}
// The chunks the outside view looked for and did not find since the last call, as keys.
JNI(jint, groundMisses)(JNIEnv* env, jobject, jlongArray out) {
  jsize most = env->GetArrayLength(out);
  std::vector<uint64_t> keys(size_t(most > 0 ? most : 0));
  int n = ground.takeMisses(keys.data(), most);
  env->SetLongArrayRegion(out, 0, n, reinterpret_cast<const jlong*>(keys.data()));
  return n;
}
// Chunks of each level (8), water, refused, bytes on the phone, chunks unpacked, chunks spoilt.
JNI(void, groundStats)(JNIEnv* env, jobject, jlongArray out) {
  groundcache::Cache::Stats st = ground.stats();
  jlong v[13];
  for (int k = 0; k < 8; k++) v[k] = st.chunks[k];
  v[8] = st.water, v[9] = st.refused, v[10] = jlong(st.bytes), v[11] = st.unpacked, v[12] = st.unpackFailures;
  env->SetLongArrayRegion(out, 0, 13, v);
}
JNI(jlong, groundTrim)(JNIEnv*, jobject, jlong budget, jdouble latitude, jdouble longitude, jint keepFrom) {
  return jlong(ground.trim(uint64_t(budget), latitude, longitude, keepFrom));
}
// How far the last trim had to reach in, in widths of a chunk of each one's level; infinite when all fitted.
JNI(jdouble, groundHorizon)(JNIEnv*, jobject) { return ground.horizon(); }
JNI(void, groundClear)(JNIEnv*, jobject) { ground.clear(); }

// The runway (32 bytes each) and obstacle (12 bytes each) tables fetched from the panel, as its card
// has them. True when each given is one.
JNI(jboolean, loadTables)(JNIEnv* env, jobject, jbyteArray runways, jbyteArray obstacles) {
  std::lock_guard<std::mutex> hold(panelLock);
  bool ok = true;
  auto take = [&](jbyteArray a, const char* magic, size_t size, std::vector<uint8_t>& to) {
    if (!a) return;
    std::vector<uint8_t> bytes(size_t(env->GetArrayLength(a)));
    env->GetByteArrayRegion(a, 0, jsize(bytes.size()), reinterpret_cast<jbyte*>(bytes.data()));
    std::vector<uint8_t> records;
    if (tableRecords(bytes.data(), bytes.size(), magic, size, records)) to.swap(records);
    else ok = false;
  };
  take(runways, "GNCR", 32, runwayTable);
  take(obstacles, "GNCO", 12, obstacleTable);
  return ok;
}
// The runways, 32 bytes each, and the obstacles, 12 bytes each, as the store has them: the panel's
// when they have been fetched, else the region's.
JNI(jbyteArray, runways)(JNIEnv* env, jobject) {
  std::lock_guard<std::mutex> hold(panelLock);
  const void* from = runwayTable.empty() ? static_cast<const void*>(terrain::runways) : runwayTable.data();
  jsize bytes = !runwayTable.empty() ? jsize(runwayTable.size()) : terrain::runways ? jsize(terrain::runwayCount * sizeof(terrain::Runway)) : 0;
  jbyteArray out = env->NewByteArray(bytes);
  if (bytes) env->SetByteArrayRegion(out, 0, bytes, reinterpret_cast<const jbyte*>(from));
  return out;
}
JNI(jbyteArray, obstacles)(JNIEnv* env, jobject) {
  std::lock_guard<std::mutex> hold(panelLock);
  const terrain::Obstacles* set = terrain::obstacleSet;
  const void* from = !obstacleTable.empty() ? static_cast<const void*>(obstacleTable.data()) : set ? static_cast<const void*>(set->data) : nullptr;
  jsize bytes = !obstacleTable.empty() ? jsize(obstacleTable.size()) : set ? jsize(set->count * sizeof(terrain::Obstacle)) : 0;
  jbyteArray out = env->NewByteArray(bytes);
  if (bytes) env->SetByteArrayRegion(out, 0, bytes, reinterpret_cast<const jbyte*>(from));
  return out;
}

// ---- Airspace -----------------------------------------------------------------------------------
// The airspace store, asked as the panel's map asks it (Airspace.h, AirspaceMap.h). The app draws
// what the panel's reader finds and reads nothing of the store's file itself.
//
// Which store is in: 0 without one, else a number that changes with each store taken. Takes no
// lock, so the drawing may ask it every frame.
JNI(jint, airspaceSerial)(JNIEnv*, jobject) {
  return airspace::store() ? jint(airspaceStores.load(std::memory_order_acquire)) : 0;
}
// The airspace whose box touches the given one, as numbers: the store's serial, its first day and
// the day it expires (yyyymmdd), how many airspaces follow, and for each of them its number in
// the store, its kind (airspace::Kind), its flags (airspace::Flag), its floor and its ceiling in
// feet, its frequency above 100 MHz in kHz, its box (south, west, north, east), the point well
// inside it (latitude, longitude), how many rings it has, and each ring as a count and that many
// (latitude, longitude). Every place is in millionths of a degree. A ring inside another is a
// hole, and rings are turned with the airspace on their left, as the store has them.
//
// Which kinds show at a range is the panel's rule (airShows): `rangeNm` 0 asks for every kind it
// ever shows. One whose box is under `least` millionths of a degree both ways is left out, for a
// wide view, and at most `most` are given: what takes a clearance or is to be kept out of first,
// as the panel gathers them. Null without a store.
JNI(jintArray, airspaceIn)(JNIEnv* env, jobject, jdouble south, jdouble west, jdouble north, jdouble east, jint rangeNm, jint least,
                           jint most) {
  std::lock_guard<std::mutex> hold(panelLock);
  const airspace::Store* s = airspace::store();
  if (!s) return nullptr;
  auto millionths = [](double v, double lo, double hi) { return int32_t(lround(fmin(hi, fmax(lo, v)) * 1e6)); };
  int32_t bs = millionths(south, -90, 90), bn = millionths(north, -90, 90), bw = millionths(west, -180, 180), be = millionths(east, -180, 180);
  std::vector<jint> out{jint(airspaceStores.load(std::memory_order_acquire)), jint(s->effective), jint(s->expires), 0};
  int count = 0;
  for (int pass = 0; pass < 2; pass++)
    airspace::within(*s, bs, bw, bn, be, [&](uint32_t i, const airspace::Record& r) {
      bool matters = airspace::controlled(r.kind) || airspace::keepOut(r.kind);
      if (matters != (pass == 0) || count >= most || !airShows(r, int(rangeNm))) return;
      if (r.north - r.south < least && r.east - r.west < least) return;
      count++;
      for (jint v : {jint(i), jint(r.kind), jint(r.flags), jint(r.floorFt), jint(r.ceilingFt), jint(r.khz), jint(r.south), jint(r.west),
                     jint(r.north), jint(r.east), jint(r.labelLatitude), jint(r.labelLongitude), jint(r.rings)})
        out.push_back(v);
      const int32_t* p = s->geometry + r.geometry / 4;
      for (unsigned k = 0; k < r.rings; k++) {
        uint32_t n = uint32_t(*p);
        out.insert(out.end(), p, p + 1 + 2 * n);
        p += 1 + 2 * n;
      }
    });
  out[3] = count;
  jintArray a = env->NewIntArray(jsize(out.size()));
  if (a) env->SetIntArrayRegion(a, 0, jsize(out.size()), out.data());
  return a;
}
// The words of the airspaces with the given numbers in the store `serial`, a line each, in that
// order: its ident on the map, its name, its detail (the unit and sector, or who controls it), its
// times of use, how the panel says it in a sentence (airspace::spoken: "Seattle Class B",
// "Restricted area R-6714A"), and its tower's frequency above 100 MHz in kHz from the navigation
// database, which the panel's sheet shows when the store gives none (airTowerKhz; 0 when there is
// none). Null when the store in use is no longer that one: ask airspaceIn again.
JNI(jstring, airspaceWords)(JNIEnv* env, jobject, jint serial, jintArray records) {
  std::lock_guard<std::mutex> hold(panelLock);
  const airspace::Store* s = airspace::store();
  if (!s || serial != jint(airspaceStores.load(std::memory_order_acquire))) return nullptr;
  jsize n = env->GetArrayLength(records);
  std::vector<jint> index(size_t(n > 0 ? n : 0));
  if (n > 0) env->GetIntArrayRegion(records, 0, n, index.data());
  std::string out;
  for (jint i : index) {
    if (i < 0 || uint32_t(i) >= s->count) {
      out += "\t\t\t\t\t0\n";
      continue;
    }
    const airspace::Record& r = s->records[i];
    char said[96];
    airspace::spoken(*s, r, said, sizeof(said));
    out += plain(airspace::words(*s, r, airspace::Ident)) + "\t" + plain(airspace::words(*s, r, airspace::Name)) + "\t" +
           plain(airspace::words(*s, r, airspace::Detail)) + "\t" + plain(airspace::words(*s, r, airspace::Times)) + "\t" + plain(said) +
           "\t" + std::to_string(unsigned(airTowerKhz(r))) + "\n";
  }
  return env->NewStringUTF(out.c_str());
}

// ---- The navigation database ------------------------------------------------------------------
// Lines of: kind, identifier, name, latitude, longitude, elevation in feet, distance in NM.
JNI(jstring, search)(JNIEnv* env, jobject, jstring query, jboolean havePosition, jdouble latitude, jdouble longitude) {
  const char* text = env->GetStringUTFChars(query, nullptr);
  char upper[16];
  size_t n = 0;
  for (; text[n] && n < sizeof(upper) - 1; n++) upper[n] = char(toupper(uint8_t(text[n])));
  upper[n] = 0;
  env->ReleaseStringUTFChars(query, text);
  SearchHit hits[40];
  unsigned count = searchWaypoints(upper, hits, 40, havePosition, latitude, longitude);
  std::string out;
  for (unsigned i = 0; i < count; i++) waypointLine(out, hitWaypoint(hits[i]), havePosition ? hits[i].nauticalMiles : NAN);
  return env->NewStringUTF(out.c_str());
}
JNI(jstring, nearest)(JNIEnv* env, jobject, jdouble latitude, jdouble longitude, jint most) {
  NearAirport near[40];
  unsigned count = nearestAirports(latitude, longitude, near, unsigned(most > 40 ? 40 : most));
  std::string out;
  for (unsigned i = 0; i < count; i++) waypointLine(out, airportWaypoint(near[i].index), near[i].nauticalMiles);
  return env->NewStringUTF(out.c_str());
}
// Every aerodrome in a box, for the map: lines as above, with the longest runway in hundreds of
// feet and the database's flags added. Larger fields first when there are more than `most`.
JNI(jstring, airportsIn)(JNIEnv* env, jobject, jdouble south, jdouble west, jdouble north, jdouble east, jint minRunway, jint most) {
  std::string out;
  int count = 0;
  for (unsigned i = 0; i < navdata::airportCount && count < most; i++) {
    const navdata::Airport& a = navdata::airports[i];
    if (a.latitude < south || a.latitude > north || a.longitude < west || a.longitude > east) continue;
    if (a.runwayHundredsFt < minRunway) continue;
    Waypoint w = airportWaypoint(i);
    char more[48];
    snprintf(more, sizeof(more), "\t%.6f\t%.6f\t%d\t%d\t%d\n", w.latitude, w.longitude, int(w.elevationFt), int(a.runwayHundredsFt), int(a.flags));
    out += field(w.ident, sizeof(w.ident)) + "\t" + field(w.name, sizeof(w.name)) + more;
    count++;
  }
  return env->NewStringUTF(out.c_str());
}
JNI(jstring, navdataDate)(JNIEnv* env, jobject) {
  return env->NewStringUTF(navdata::airportsDate);
}

// ---- The approach pack ------------------------------------------------------------------------
// What the app's approach page shows of an approach before it is flown, as the panel's own brief
// works it out (ApproachBrief.h): tab-separated, each empty when unknown. The minimums for this
// aircraft's category ("DA 770 · RVR 1800"), their height ("HAT 250"), the line they are from,
// the category's letter, the vertical path ("GP 3.00° · TCH 50"), the final approach fix and its
// altitude in feet, the touchdown zone's elevation, the navaid or WAAS channel, the runway and its
// length in feet, and "Authorization required" for an RNP AR or special approach.
static std::string approachFacts(const approachpack::Airport& a, const approachpack::Approach& p) {
  using namespace approachpack;
  std::string out;
  auto add = [&](const char* s) { out += "\t" + field(s, 64); };
  char text[64];
  const unsigned cat = approachCategory();
  minimumsLine(text, sizeof(text), a, p);
  add(text);
  approach::Minimums m = approach::chooseMinimums(a, p, cat, flownVertically(p));
  bool circling = strstr(m.label, "CIRCL") != nullptr;
  float base = circling ? a.entry().elevationFt : approachFieldFt(a, p);
  if (isfinite(m.altitudeFt) && isfinite(base)) snprintf(text, sizeof(text), "%s %ld", circling ? "HAA" : "HAT", lroundf(m.altitudeFt - base));
  else *text = 0;
  add(text);
  add(m.label);
  snprintf(text, sizeof(text), "%c", 'A' + cat);
  add(text);
  if (p.pathAngle100)
    snprintf(text, sizeof(text), "%s %.2f" DEG "%s", p.type == Ils ? "GS" : flownVertically(p) ? "GP" : "VDA", p.pathAngle100 / 100.f,
             p.tchFt ? fmt(" " DOT " TCH %u", unsigned(p.tchFt)) : "");
  else
    *text = 0;
  add(text);
  if (const approachpack::Leg* faf = brief::finalFix(a, p)) {
    char fix[7];
    name<6>(fix, faf->fix);
    add(fix);
    snprintf(text, sizeof(text), "%d", faf->altitude1 != noAltitude ? int(faf->altitude1) : 0);
    add(faf->altitude1 != noAltitude ? text : "");
  } else {
    add(a.text(p.finalFix));
    add("");
  }
  float tdze = approachFieldFt(a, p);
  if (isfinite(tdze)) snprintf(text, sizeof(text), "%ld", lroundf(tdze));
  else *text = 0;
  add(text);
  char ident[7];
  name<6>(ident, p.navIdent);
  bool localizer = p.type == Ils || p.type == Loc || p.type == LocBackCourse || p.type == Lda || p.type == Sdf;
  if (p.navFrequency && *ident) {
    bool ndb = p.navFrequency & 0x8000;
    if (ndb) snprintf(text, sizeof(text), "NDB %s %u kHz", ident, unsigned(p.navFrequency & 0x7FFF));
    else snprintf(text, sizeof(text), "%s %s %u.%02u", localizer ? "LOC" : typeName(p.type), ident, unsigned(p.navFrequency / 100), unsigned(p.navFrequency % 100));
  } else if (p.waasChannel) {
    snprintf(text, sizeof(text), "WAAS %05lu", (unsigned long)p.waasChannel);
  } else *text = 0;
  add(text);
  if (const Runway* r = brief::runwayOf(a, p)) {
    add(brief::runwayName(*r));
    snprintf(text, sizeof(text), "%u", unsigned(r->lengthFt));
    add(r->lengthFt ? text : "");
  } else {
    add("");
    add("");
  }
  add(p.flags & NeedsAuthorization ? "Authorization required" : "");
  return out;
}

// An aerodrome's approaches: a first line with its name, then a line each of: number, name,
// whether the panel can fly it, final course in degrees, the usual join, the join choices
// separated by '|', and then approachFacts' fields. Empty when the pack has none for it.
JNI(jstring, approaches)(JNIEnv* env, jobject, jstring ident) {
  std::lock_guard<std::mutex> hold(panelLock);
  const char* text = env->GetStringUTFChars(ident, nullptr);
  int index = approachpack::pack.open ? approachpack::find(text) : -1;
  env->ReleaseStringUTFChars(ident, text);
  std::string out;
  if (index < 0 || !browse(index)) return env->NewStringUTF("");
  out += field(browsed.name(), 64) + "\n";
  for (unsigned k = 0; k < browsed.block->approaches; k++) {
    const approachpack::Approach& p = browsed.approaches[k];
    bool can = flyable(browsed, k);
    char numbers[64];
    snprintf(numbers, sizeof(numbers), "\t%d\t%.1f\t%d\t", can ? 1 : 0, p.finalCourse10 * .1f, can ? defaultJoin(browsed, p) : 0);
    out += std::to_string(k) + "\t" + field(browsed.text(p.name), 64) + numbers;
    if (can)
      for (int j = 0; j < joinChoices(p); j++) out += (j ? "|" : "") + field(joinName(browsed, p, j), 32);
    out += approachFacts(browsed, p) + "\n";
  }
  return env->NewStringUTF(out.c_str());
}
JNI(jstring, approachCycle)(JNIEnv* env, jobject) {
  std::lock_guard<std::mutex> hold(panelLock);
  char cycle[9] = "";
  if (approachpack::pack.open) snprintf(cycle, sizeof(cycle), "%.8s", approachpack::pack.header.faaCycle);
  return env->NewStringUTF(cycle);
}
