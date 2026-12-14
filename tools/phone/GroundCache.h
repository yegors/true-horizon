#pragma once
// The phone's own copy of the panel's terrain store (docs/systems/phone-link.md, Ground): the
// chunks the app has been sent, kept packed on the phone's storage (TerrainCodec.h) and unpacked
// as the ground is drawn. The app's outside view reads its ground here, and asks the panel for
// what is not here yet; until it comes, the coarser levels stand in for it, as on the panel.
//
// On the disk, under the app's own folder, one folder for each store (named by the store's tag):
//
//     <root>/<tag>/index.bin        16 bytes for each chunk put or taken away, in order
//     <root>/<tag>/<level>/<row>/<col>    a chunk's packed heights, as the panel sent them
//
// A chunk's file is written whole under another name and then renamed into place, and only then
// noted in the index: a phone that dies part way leaves at worst a file the index does not name,
// never a name with half a file. Water and chunks the store cannot have are only noted. Every
// chunk read back is unpacked and held to the CRC-32 the panel gave; one that fails is forgotten
// and asked for again.
//
// Plain C++: the app's native library and the desktop checks (tests/GroundChecks.cpp) build
// it alike. Any thread may call any function: one lock guards the index and the unpacked chunks,
// and no file is read or written while it is held.
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <list>
#include <memory>
#include <cmath>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#include <io.h>  // _commit
#include <filesystem>
#endif

#include "../../firmware/panel/Crc32.h"
#include "../../firmware/panel/TerrainCodec.h"

namespace groundcache {
// The few calls that differ on Windows, where the desktop checks also run.
#ifdef _WIN32
inline int makeDir(const char* path) { return mkdir(path); }
// The Windows C runtime cannot replace a file with rename().
inline bool replaceFile(const std::string& from, const std::string& to) {
  std::error_code error;
  std::filesystem::rename(from, to, error);
  return !error;
}
inline int statLink(const char* path, struct stat* st) { return stat(path, st); }
#else
inline int makeDir(const char* path) { return mkdir(path, 0700); }
inline bool replaceFile(const std::string& from, const std::string& to) {
  return rename(from.c_str(), to.c_str()) == 0;
}
inline int statLink(const char* path, struct stat* st) { return lstat(path, st); }
#endif
// A folder and all in it.
inline void removeTree(const std::string& path) {
  if (DIR* d = opendir(path.c_str())) {
    while (dirent* e = readdir(d)) {
      if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
      std::string p = path + "/" + e->d_name;
      struct stat st;
      if (!statLink(p.c_str(), &st) && S_ISDIR(st.st_mode)) removeTree(p);
      else unlink(p.c_str());
    }
    closedir(d);
  }
  rmdir(path.c_str());
}

constexpr int levels = 8;
constexpr int side = 256;
constexpr size_t chunkBytes = size_t(side) * side * 2;
// What is known of a chunk. The numbers are the link's GroundKind, and Missing.
enum Kind : uint8_t { Heights = 0, Water = 1, Refused = 3, Missing = 254 };
// What a read of many samples found (heights()): bits.
enum Found : int { Land = 1, Coarser = 2, Nothing = 4 };

inline uint64_t key(int level, long row, long col) {
  return uint64_t(level) << 48 | uint64_t(uint32_t(row) & 0xffffff) << 24 | (uint32_t(col) & 0xffffff);
}
inline int levelOf(uint64_t k) { return int(k >> 48); }
inline long rowOf(uint64_t k) { return long((k >> 24) & 0xffffff); }
inline long colOf(uint64_t k) { return long(k & 0xffffff); }
// Chunks around the world at a level, and from pole to pole.
inline long across(int level) { return 1296000 / (3 * 256 << level) + ((1296000 % (3 * 256 << level)) ? 1 : 0); }
inline long down(int level) { return 648000 / (3 * 256 << level) + ((648000 % (3 * 256 << level)) ? 1 : 0); }

struct Unpacked {
  int16_t h[side * side];
};
using Held = std::shared_ptr<const Unpacked>;

class Cache {
 public:
  // Release the index even when the owner leaves scope without calling close().
  ~Cache() {
    if (log) fclose(log);
  }

  // At most this many chunks unpacked in memory: 18 MB.
  static constexpr size_t mostUnpacked = 144;

  // Opens (or makes) the folder of store `tag` under `root`, reading its index. The folders of
  // other stores are deleted when `others` says so: a store replaced is not wanted again. The app
  // opens a store the panel names without deleting the others, and lets go of them (dropOthers)
  // only once a chunk of it has passed the panel's signature: the store's name comes unsigned.
  bool open(const std::string& root, uint32_t tag, bool others) {
    char name[16];
    snprintf(name, sizeof(name), "%08x", tag);
    {
      std::lock_guard<std::mutex> hold(lock);
      closeLocked();
      base = root + "/" + name;
      makeDir(root.c_str());
      makeDir(base.c_str());
      struct stat st;
      if (stat(base.c_str(), &st) || !S_ISDIR(st.st_mode)) {
        base.clear();
        return false;
      }
      storeTag = tag;
      rootDir = root;
      readIndex();
      serialNow++;
    }
    sweep(root, name, others);
    return true;
  }
  // Deletes the folders of every store but the one open. Nothing when none is open.
  void dropOthers() {
    std::string root;
    char name[16];
    {
      std::lock_guard<std::mutex> hold(lock);
      if (base.empty()) return;
      root = rootDir;
      snprintf(name, sizeof(name), "%08x", storeTag);
    }
    sweep(root, name, true);
  }
  void close() {
    std::lock_guard<std::mutex> hold(lock);
    closeLocked();
    serialNow++;
  }
  bool isOpen() const {
    std::lock_guard<std::mutex> hold(lock);
    return !base.empty();
  }
  uint32_t tag() const {
    std::lock_guard<std::mutex> hold(lock);
    return base.empty() ? 0 : storeTag;
  }
  // Goes up whenever what the cache knows changes: the outside view then looks again.
  uint32_t serial() const { return serialNow.load(); }

  // A chunk from the panel, already checked against the panel's signature: packed heights, or
  // none for water and chunks the store cannot have. Unpacked and held to `sum` before it is kept.
  // False when it does not unpack to that sum, or cannot be written.
  bool put(int level, long row, long col, uint8_t kind, const uint8_t* packed, size_t bytes, uint32_t sum) {
    if (level < 0 || level >= levels || row < 0 || col < 0 || row >= down(level) || col >= across(level)) return false;
    std::string folder;
    {
      std::lock_guard<std::mutex> hold(lock);
      if (base.empty()) return false;
      folder = base;
    }
    std::shared_ptr<Unpacked> u;
    if (kind == Heights) {
      u = std::make_shared<Unpacked>();
      std::unique_ptr<int16_t[]> half(new int16_t[side * side]);
      if (!terraincodec::decode(packed, bytes, u->h, half.get()) || checksum32(u->h, chunkBytes) != sum) return false;
      std::string dir = folder + "/" + std::to_string(level);
      makeDir(dir.c_str());
      dir += "/" + std::to_string(row);
      makeDir(dir.c_str());
      std::string path = dir + "/" + std::to_string(col), part = path + ".part";
      FILE* f = fopen(part.c_str(), "wb");
      if (!f) return false;
      bool ok = fwrite(packed, 1, bytes, f) == bytes;
      ok = fflush(f) == 0 && ok;
      ok = fclose(f) == 0 && ok;
      if (!ok || !replaceFile(part, path)) {
        unlink(part.c_str());
        return false;
      }
    } else if (kind != Water && kind != Refused) {
      return false;
    }
    std::lock_guard<std::mutex> hold(lock);
    if (base != folder) return false;  // Another store meanwhile.
    uint64_t k = key(level, row, col);
    Entry& e = index[k];
    tally(k, e, -1);
    if (e.kind == Heights) total -= e.bytes;
    if (kind == Heights) total += bytes;
    e.kind = kind;
    e.bytes = kind == Heights ? uint32_t(bytes) : 0;
    e.sum = sum;
    e.used = ++clock;
    tally(k, e, +1);
    note(level, row, col, kind, e.bytes, sum);
    if (u) remember(k, u);
    misses.erase(k);
    serialNow++;
    return true;
  }

  // What is known of one chunk.
  uint8_t kind(int level, long row, long col) const {
    std::lock_guard<std::mutex> hold(lock);
    auto it = index.find(key(level, row, col));
    if (it != index.end()) return it->second.kind;
    return secondaryKind ? secondaryKind(level, row, col) : uint8_t(Missing);
  }

  // A square of samples at one level, `n` by `n`, every `step`th from (row, col): each the store's
  // own number (even metres, bit 0 over water). Where the level's chunk is not here, its samples
  // come from the levels above, as the panel's do. Bits of Found. The chunks of `level` that were
  // missing go into `missed` (up to `most` of them).
  int heights(int level, long row, long col, int n, int step, int16_t* out, uint64_t* missed = nullptr, int most = 0, int* missedCount = nullptr) {
    Reading r(*this);
    int found = 0, misses = 0;
    for (int y = 0; y < n; y++)
      for (int x = 0; x < n; x++) {
        int16_t h = r.at(level, row + long(y) * step, col + long(x) * step, found);
        out[y * n + x] = h;
        if (h != 1) found |= Land;
      }
    // Every chunk missed, at any level: a coarser one stood in for a missing one only if it was here.
    if (missed)
      for (uint64_t k : r.missedHere)
        if (misses < most) missed[misses++] = k;
    if (missedCount) *missedCount = misses;
    return found;
  }
  // Metres above the geoid at a point, between level 0's samples (as the panel's terrain::height).
  // Not a number where nothing is known.
  float metres(double latitude, double longitude) {
    Reading r(*this);
    double per = 1200, rr = (90 - latitude) * per, cc = (longitude + 180) * per;
    long i = long(floor(rr)), j = long(floor(cc));
    float fr = float(rr - i), fc = float(cc - j);
    int found = 0;
    float a = m(r.at(0, i, j, found)), b = m(r.at(0, i, j + 1, found));
    float c = m(r.at(0, i + 1, j, found)), d = m(r.at(0, i + 1, j + 1, found));
    if (found & Nothing) return NAN;
    return (a * (1 - fc) + b * fc) * (1 - fr) + (c * (1 - fc) + d * fc) * fr;
  }

  // The missing chunks of a level nearest a chunk of it, ring by ring outwards: at most `most`,
  // and the ring that reaches `most` is finished, so nothing nearer is left out. `reach` is in the
  // level's chunks down the rows; across, a ring is `wide` times as many (wider than tall away
  // from the equator, so a ring is about as far east as north). With `landUnder`, only chunks
  // whose chunk of the level above is known land: under water, or under what has not come yet,
  // there is nothing to ask for. The lock is let go between rings, so a reader waits one ring at most.
  // It looks from ring `from` (the rings inside it known to be done), and `first` is the ring of
  // the first it found: the rings inside that one had nothing to ask for.
  int nearestMissing(int level, long row, long col, int from, int reach, double wide, bool landUnder, uint64_t* out, int most,
                     int* first = nullptr) const {
    if (first) *first = reach + 1;
    if (level < 0 || level >= levels || most <= 0 || reach < 0) return 0;
    if (!(wide >= 1)) wide = 1;
    long rows = down(level), cols = across(level);
    col = ((col % cols) + cols) % cols;
    auto width = [&](int d) { return std::min(long(std::ceil(d * wide)), cols); };
    int n = 0;
    for (int d = std::max(0, from); d <= reach && n < most; d++) {
      std::lock_guard<std::mutex> hold(lock);
      if (base.empty()) return 0;
      // Columns either side: west at most (cols - 1) / 2 and east at most cols / 2, so a ring
      // that goes all the way round names each column once.
      long west = std::min(width(d), (cols - 1) / 2), east = std::min(width(d), cols / 2);
      long innerWest = d ? std::min(width(d - 1), (cols - 1) / 2) : -1, innerEast = d ? std::min(width(d - 1), cols / 2) : -1;
      auto look = [&](long r, long dc) {
        long cw = ((col + dc) % cols + cols) % cols;
        uint64_t k = key(level, r, cw);
        if (index.count(k)) return;
        if (secondaryKind && secondaryKind(level, r, cw) != Missing) return;  // An imported region has it.
        if (landUnder && level + 1 < levels) {
          auto up = index.find(key(level + 1, r >> 1, (((col + dc) % cols + cols) % cols) >> 1));
          if (up == index.end() || up->second.kind != Heights) return;
        }
        if (n < most) out[n] = k;
        if (!n && first) *first = d;
        n++;
      };
      for (long r = row - d; r <= row + d; r++) {
        if (r < 0 || r >= rows) continue;
        if (r == row - d || r == row + d) {
          for (long dc = -west; dc <= east; dc++) look(r, dc);
        } else {
          for (long dc = -west; dc < -innerWest; dc++) look(r, dc);
          for (long dc = innerEast + 1; dc <= east; dc++) look(r, dc);
        }
      }
    }
    return std::min(n, most);
  }
  // The chunks the outside view wanted and did not find, since the last call: at most `most`.
  int takeMisses(uint64_t* out, int most) {
    std::lock_guard<std::mutex> hold(lock);
    int n = 0;
    for (uint64_t k : misses.order)
      if (n < most && misses.in.count(k) && !index.count(k)) out[n++] = k;
    misses = Misses();  // The rest are found again by the next read that wants them.
    return n;
  }

  struct Stats {
    uint32_t chunks[levels] = {}, water = 0, refused = 0;
    uint64_t bytes = 0;
    uint32_t unpacked = 0, unpackFailures = 0;
  };
  Stats stats() const {
    std::lock_guard<std::mutex> hold(lock);
    Stats s = counts;  // Kept as the index changes: no walk of it under the lock.
    s.bytes = total;
    s.unpacked = uint32_t(lru.size());
    s.unpackFailures = failures;
    return s;
  }

  // Keeps the cache within `budget` bytes: the chunks of the finest levels farthest from (latitude,
  // longitude) go first, and none of `keepFrom` and coarser. How many bytes were let go.
  uint64_t trim(uint64_t budget, double latitude, double longitude, int keepFrom) {
    std::vector<std::pair<double, uint64_t>> order;
    std::string folder;
    {
      std::lock_guard<std::mutex> hold(lock);
      // A trim that lets nothing go leaves the horizon where the last one put it: the ground past
      // it still would not fit, and asking for it would only see it let go again.
      if (base.empty() || total <= budget) return 0;
      folder = base;
      for (auto& [k, e] : index) {
        int l = levelOf(k);
        if (e.kind != Heights || l >= keepFrom) continue;
        order.push_back({chunksAway(k, latitude, longitude), k});
      }
    }
    std::sort(order.begin(), order.end(), [](auto& a, auto& b) { return a.first > b.first; });
    uint64_t freed = 0, over;
    {
      std::lock_guard<std::mutex> hold(lock);
      // Read again: a reader may have let go of a spoilt chunk meanwhile.
      over = total > budget ? total - budget : 0;
    }
    double nearest = INFINITY;
    for (auto& [d, k] : order) {
      if (freed >= over) break;
      std::string path = folder + "/" + std::to_string(levelOf(k)) + "/" + std::to_string(rowOf(k)) + "/" + std::to_string(colOf(k));
      std::lock_guard<std::mutex> hold(lock);
      if (base != folder) break;
      auto it = index.find(k);
      if (it == index.end() || it->second.kind != Heights) continue;
      freed += it->second.bytes;
      nearest = std::min(nearest, d);
      total -= it->second.bytes;
      tally(k, it->second, -1);
      index.erase(it);
      forget(k);
      note(levelOf(k), rowOf(k), colOf(k), gone, 0, 0);
      unlink(path.c_str());
    }
    if (freed) {
      std::lock_guard<std::mutex> hold(lock);
      serialNow++;
      lastHorizon = nearest;
    }
    return freed;
  }
  // How far the last trim that let anything go had to reach in: the nearest it let go, in chunks of
  // that one's level (chunksAway). Ground farther than this does not fit the budget; infinite until
  // a trim of this store, opened, has let something go.
  double horizon() const {
    std::lock_guard<std::mutex> hold(lock);
    return lastHorizon;
  }
  // How far a chunk's middle is from a place, in widths of a chunk of its level: what trim lets go
  // of first (the farthest, and so the finest at any distance), and what a plan asks for first.
  static double chunksAway(uint64_t k, double latitude, double longitude) {
    int l = levelOf(k);
    double span = 3.0 * 256 * (1 << l) / 3600;
    double lat = 90 - (rowOf(k) + .5) * span, lon = -180 + (colOf(k) + .5) * span;
    double dLon = fmod(fabs(lon - longitude), 360);
    if (dLon > 180) dLon = 360 - dLon;
    dLon *= cos((lat + latitude) / 2 * M_PI / 180);
    double dLat = lat - latitude;
    return sqrt(dLat * dLat + dLon * dLon) / span;
  }
  // Lets go of everything of this store, on the disk too.
  void clear() {
    std::string aside;
    {
      std::lock_guard<std::mutex> hold(lock);
      if (base.empty()) return;
      std::string folder = base;
      closeLocked();
      // Put aside under another name at once, and deleted off the lock: the readers wait for a
      // rename, not for tens of thousands of files. A phone stopped part way finds it at its next open.
      aside = folder + "." + std::to_string(++clears) + ".gone";
      if (rename(folder.c_str(), aside.c_str())) {
        aside.clear();
        removeTree(folder);
      }
      makeDir(folder.c_str());
      base = folder;
      readIndex();
      serialNow++;
    }
    if (!aside.empty()) removeTree(aside);
  }

  // Another source of chunks behind this one, for samples it does not have: a region file in the
  // app's memory (Import.kt). `secondaryKind` says what it knows of a chunk; `secondaryRead` gives
  // its heights. Called with this cache's lock held: they must not call back into it.
  std::function<uint8_t(int, long, long)> secondaryKind;
  std::function<bool(int, long, long, int16_t*)> secondaryRead;
  // The secondary source changed: what was read from it is let go.
  void secondaryChanged() {
    std::lock_guard<std::mutex> hold(lock);
    for (auto it = lru.begin(); it != lru.end();) {
      if (!index.count(it->first)) {
        held.erase(it->first);
        it = lru.erase(it);
      } else {
        ++it;
      }
    }
    serialNow++;
  }

 private:
  struct Entry {
    uint8_t kind = Missing;
    uint32_t bytes = 0, sum = 0;
    uint64_t used = 0;
  };
  static constexpr uint8_t gone = 0xff;  // An index record of a chunk taken away.
  struct Record {
    uint8_t level, kind;
    uint16_t pad;
    uint32_t rowCol;  // Row in the high 16 bits: no level has more than 65,535 of either.
    uint32_t bytes, sum;
  };
  static_assert(sizeof(Record) == 16, "index record");

  mutable std::mutex lock;
  // Other stores' folders (when `others`) and what a Clear left to delete, under `root`; `name` is
  // the open store's. Off the lock, as they may be many files.
  static void sweep(const std::string& root, const char* name, bool others) {
    DIR* d = opendir(root.c_str());
    if (!d) return;
    std::vector<std::string> doomed;
    while (dirent* e = readdir(d)) {
      size_t n = strlen(e->d_name);
      bool store = n == 8 && strcmp(e->d_name, name);
      bool leftover = n > 5 && !strcmp(e->d_name + n - 5, ".gone");
      if (e->d_name[0] != '.' && ((others && store) || leftover)) doomed.push_back(root + "/" + e->d_name);
    }
    closedir(d);
    for (auto& path : doomed) removeTree(path);
  }
  std::string rootDir;  // Where the stores' folders are: open()'s `root`.
  std::string base;
  uint32_t storeTag = 0;
  std::unordered_map<uint64_t, Entry> index;
  uint64_t total = 0, clock = 0;
  Stats counts;  // What stats() says of the index, kept as it changes.
  double lastHorizon = INFINITY;
  void tally(uint64_t k, const Entry& e, int by) {
    if (e.kind == Heights) counts.chunks[levelOf(k)] += by;
    else if (e.kind == Water) counts.water += by;
    else if (e.kind == Refused) counts.refused += by;
  }
  uint32_t records = 0, failures = 0, clears = 0;
  // Goes up when the store is opened, closed or cleared: a chunk read off the lock under one
  // generation is not kept under another.
  uint64_t generation = 0;
  FILE* log = nullptr;
  std::atomic<uint32_t> serialNow{1};
  std::list<std::pair<uint64_t, Held>> lru;
  std::unordered_map<uint64_t, std::list<std::pair<uint64_t, Held>>::iterator> held;
  // The chunks the outside view wanted and did not find, in the order it wanted them.
  struct Misses {
    std::vector<uint64_t> order;
    std::unordered_set<uint64_t> in;
    void insert(uint64_t k) {
      if (in.size() < 4096 && order.size() < 8192 && in.insert(k).second) order.push_back(k);
    }
    void erase(uint64_t k) { in.erase(k); }
  } misses;

  static float m(int16_t v) { return float(v & ~1); }

  void closeLocked() {
    generation++;
    if (log) fclose(log);
    log = nullptr;
    base.clear();
    index.clear();
    lru.clear();
    held.clear();
    misses = Misses();
    total = records = 0;
    counts = Stats();
    lastHorizon = INFINITY;
  }
  void note(int level, long row, long col, uint8_t kind, uint32_t bytes, uint32_t sum) {
    if (!log) return;
    Record r{uint8_t(level), kind, 0, uint32_t(row) << 16 | uint32_t(col & 0xffff), bytes, sum};
    fwrite(&r, sizeof(r), 1, log);
    fflush(log);
    records++;
  }
  void readIndex() {
    std::string path = base + "/index.bin";
    bool torn = false;
    if (FILE* f = fopen(path.c_str(), "rb")) {
      Record r;
      while (fread(&r, sizeof(r), 1, f) == 1) {
        records++;
        if (r.level >= levels) continue;
        uint64_t k = key(r.level, long(r.rowCol >> 16), long(r.rowCol & 0xffff));
        auto it = index.find(k);
        if (it != index.end()) {
          if (it->second.kind == Heights) total -= it->second.bytes;
          tally(k, it->second, -1);
          index.erase(it);
        }
        if (r.kind == gone) continue;
        if (r.kind != Heights && r.kind != Water && r.kind != Refused) continue;
        Entry& e = index[k];
        e.kind = r.kind;
        e.bytes = r.kind == Heights ? r.bytes : 0;
        e.sum = r.sum;
        total += e.bytes;
        tally(k, e, +1);
      }
      // Part of a record at the end (the phone died, or the storage was full, as it was written):
      // what comes after it must not be appended out of step, so the index is written again whole.
      torn = ftell(f) % long(sizeof(Record)) != 0;  // The last read took what there was of it.
      fclose(f);
    }
    // Written again when most of it no longer says anything: what is known, a record each.
    if (torn || (records > 1024 && records > 2 * index.size())) {
      std::string next = path + ".new";
      if (FILE* f = fopen(next.c_str(), "wb")) {
        bool ok = true;
        for (auto& [k, e] : index) {
          Record r{uint8_t(levelOf(k)), e.kind, 0, uint32_t(rowOf(k)) << 16 | uint32_t(colOf(k) & 0xffff), e.bytes, e.sum};
          ok = fwrite(&r, sizeof(r), 1, f) == 1 && ok;
        }
        // On the storage before it takes the old one's place: an index lost is the whole cache lost.
        ok = fflush(f) == 0 && ok;
#ifdef _WIN32
        ok = _commit(_fileno(f)) == 0 && ok;
#else
        ok = fsync(fileno(f)) == 0 && ok;
#endif
        ok = fclose(f) == 0 && ok;
        if (ok && replaceFile(next, path)) records = uint32_t(index.size());
        else unlink(next.c_str());
      }
    }
    log = fopen(path.c_str(), "ab");
  }
  void remember(uint64_t k, Held u) {
    auto it = held.find(k);
    if (it != held.end()) lru.erase(it->second);
    lru.push_front({k, std::move(u)});
    held[k] = lru.begin();
    while (lru.size() > mostUnpacked) {
      held.erase(lru.back().first);
      lru.pop_back();
    }
  }
  void forget(uint64_t k) {
    auto it = held.find(k);
    if (it == held.end()) return;
    lru.erase(it->second);
    held.erase(it);
  }

  // One chunk's heights, unpacked: from memory, else from the disk, else from the secondary source.
  // Null with its kind when it has none: water, refused, or missing.
  Held chunk(int level, long row, long col, uint8_t& kindOut) {
    uint64_t k = key(level, row, col);
    std::string path;
    uint32_t sum = 0, bytes = 0;
    uint64_t seen = 0;
    {
      std::lock_guard<std::mutex> hold(lock);
      auto it = index.find(k);
      if (it == index.end()) {
        auto h = held.find(k);
        if (h != held.end()) {  // From the secondary source, earlier.
          lru.splice(lru.begin(), lru, h->second);
          kindOut = Heights;
          return h->second->second;
        }
        kindOut = secondaryKind ? secondaryKind(level, row, col) : uint8_t(Missing);
        if (kindOut == Heights) {
          auto u = std::make_shared<Unpacked>();
          if (secondaryRead && secondaryRead(level, row, col, u->h)) {
            remember(k, u);
            return u;
          }
          kindOut = Missing;
        }
        if (kindOut == Missing && !base.empty()) misses.insert(k);
        return nullptr;
      }
      it->second.used = ++clock;
      kindOut = it->second.kind;
      if (kindOut != Heights) return nullptr;
      auto h = held.find(k);
      if (h != held.end()) {
        lru.splice(lru.begin(), lru, h->second);
        return h->second->second;
      }
      path = base + "/" + std::to_string(level) + "/" + std::to_string(row) + "/" + std::to_string(col);
      sum = it->second.sum;
      bytes = it->second.bytes;
      seen = generation;
    }
    // Off the lock: the disk and the unpacking.
    std::unique_ptr<uint8_t[]> packed(new uint8_t[bytes ? bytes : 1]);
    bool ok = false;
    if (FILE* f = fopen(path.c_str(), "rb")) {
      ok = fread(packed.get(), 1, bytes, f) == bytes && fgetc(f) == EOF;
      fclose(f);
    }
    auto u = std::make_shared<Unpacked>();
    if (ok) {
      std::unique_ptr<int16_t[]> half(new int16_t[side * side]);
      ok = terraincodec::decode(packed.get(), bytes, u->h, half.get()) && checksum32(u->h, chunkBytes) == sum;
    }
    std::lock_guard<std::mutex> hold(lock);
    // The store was opened, closed or cleared meanwhile, or this chunk put again or let go: what
    // was read is of another time. Not kept, not judged; the next read looks afresh.
    auto now = index.find(k);
    bool same = seen == generation && now != index.end() && now->second.kind == Heights && now->second.sum == sum &&
                now->second.bytes == bytes;
    if (!same) {
      kindOut = Missing;
      return nullptr;
    }
    if (!ok) {
      // Lost or spoilt on the phone: forgotten, and asked for again.
      failures++;
      total -= now->second.bytes;
      tally(k, now->second, -1);
      index.erase(now);
      note(level, row, col, gone, 0, 0);
      misses.insert(k);
      serialNow++;
      unlink(path.c_str());
      kindOut = Missing;
      return nullptr;
    }
    remember(k, u);
    return u;
  }

  // Samples read in one call, with the chunks they came from held for the length of it.
  struct Reading {
    Cache& c;
    struct Last {
      long row = -1, col = -1;
      uint8_t kind = Missing;
      Held h;
    } last[levels];
    std::vector<uint64_t> missedHere;
    explicit Reading(Cache& cache) : c(cache) {}
    int16_t at(int level, long row, long col, int& found) {
      long around = 1296000 / (3 << level);
      col = ((col % around) + around) % around;
      if (row < 0) row = 0;
      long most = 648000 / (3 << level);
      if (row > most) row = most;
      long cr = row >> 8, cc = col >> 8;
      Last& l = last[level];
      if (l.row != cr || l.col != cc) {
        l.row = cr, l.col = cc;
        l.h = c.chunk(level, cr, cc, l.kind);
        if (l.kind == Missing) {
          uint64_t k = key(level, cr, cc);
          // A read along a chunk's edge comes back to it many times: named once.
          if (std::find(missedHere.begin(), missedHere.end(), k) == missedHere.end()) missedHere.push_back(k);
        }
      }
      if (l.kind == Heights) return l.h->h[(row & 255) * side + (col & 255)];
      if (l.kind == Water) return 1;
      if (l.kind == Missing) found |= Coarser;
      if (level + 1 >= levels) {
        found |= Nothing;
        return 1;
      }
      // Between the samples of the level above, as the panel's own reader joins its levels.
      long r2 = row >> 1, c2 = col >> 1;
      int16_t a = at(level + 1, r2, c2, found);
      if (!(row & 1) && !(col & 1)) return a;
      float sum = m(a), n = 1;
      if (row & 1) sum += m(at(level + 1, r2 + 1, c2, found)), n++;
      if (col & 1) sum += m(at(level + 1, r2, c2 + 1, found)), n++;
      if ((row & 1) && (col & 1)) sum += m(at(level + 1, r2 + 1, c2 + 1, found)), n++;
      int16_t mean = int16_t(lroundf(sum / n / 2) * 2);
      return int16_t(mean | (a & 1));
    }
  };
};
}  // namespace groundcache
