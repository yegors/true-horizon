#pragma once
// Reads the terrain store that tools/terrain.py writes: <root>/terrain/info.txt and one file
// per row of chunks of each level, <root>/terrain/<level>/<row>.pk. Plain stdio, so the desktop
// and the panel (root "/sdcard") read the same way. Not thread-safe: one reader at a time.
//
// A store with "sums crc32" in its info.txt is sealed: every row file carries a CRC-32 of its index and of
// each chunk, and each table one of its records (tools/terrain.py). What is read is then checked against
// them, and what fails is never used: a chunk is read once more, and failing again it is a failed read, the
// store is `faulty` and the panel says TERRAIN FAIL. A wrong height in a store that reads without error is
// the one fault the look-ahead cannot notice by itself. A store built before the sums reads as it did.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#include "Crc32.h"

namespace terrainpack {
constexpr int chunkSide = 256;
constexpr size_t chunkBytes = chunkSide * chunkSide * sizeof(int16_t);

struct Store {
  char root[96] = "";
  float base = 0;  // Arc-seconds between level 0 samples.
  int levels = 0;
  char built[16] = "";
  unsigned tiles = 0;
  bool sealed = false;  // "sums crc32": every file carries its checksums, and one without fails.
};
Store store;
// What of a sealed store failed its checksum, or nullptr: the first fault, kept. `checked` counts the
// chunks that passed, `rereads` those that passed at the second reading.
const char* faulty = nullptr;
uint32_t checked = 0, rereads = 0;
inline void fault(const char* what) {
  if (!faulty) faulty = what;
}

// A sealed store's list of its row files (terrain/files.bin: u32 level, u32 row each, sorted), read when
// the store is opened. A row with no file is open water; a row that is listed and has no file is a file
// lost, and must never pass for water.
const uint32_t* listed = nullptr;
unsigned listedCount = 0;
inline bool inList(int level, long row) {
  unsigned lo = 0, hi = listedCount;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;
    uint32_t l = listed[2 * mid], r = listed[2 * mid + 1];
    if (l == uint32_t(level) && r == uint32_t(row)) return true;
    if (l < uint32_t(level) || (l == uint32_t(level) && r < uint32_t(row)))
      lo = mid + 1;
    else
      hi = mid;
  }
  return false;
}

// An open row file and its index. A few are kept open: a window crosses at most two rows of
// chunks, and every level has its own.
struct RowFile {
  int level = -1;
  long row = -1;
  FILE* file = nullptr;  // Null when the row has no file: all open water.
  bool broken = false;   // The file is there but could not be read: no chunk of it is water.
  long first = 0, count = 0;
  uint32_t* offsets = nullptr;
  uint32_t* sums = nullptr;  // Each chunk's CRC-32, in a sealed store.
  uint32_t used = 0;
};
// The card is mounted with room for more open files than this (TerrainCard.h): a row that
// cannot be opened for want of room must never pass for open water.
constexpr int openRows = 12;
RowFile rows[openRows];
uint32_t clock = 0;
uint32_t reads = 0, failures = 0, bytesRead = 0;

// The chunks and indexes are read straight from the file, not through stdio: on the panel,
// stdio reads an unbuffered stream a byte at a time, 4 KB in 50 ms where the card takes 2.
inline size_t readRaw(FILE* f, void* to, size_t n) {
  int fd = fileno(f);
  size_t got = 0;
  while (got < n) {
    long r = long(::read(fd, static_cast<char*>(to) + got, unsigned(n - got)));
    if (r <= 0) break;
    got += size_t(r);
  }
  return got;
}
inline bool seekRaw(FILE* f, long at) {
  return long(lseek(fileno(f), at, SEEK_SET)) == at;
}

// A table of the store in memory, with the sum it was loaded with (loadTable).
struct Table {
  const void* data;
  size_t bytes;
  uint32_t sum;
};
inline const void* loadTable(const char* name, const char* magic, size_t size, uint32_t most, unsigned& count,
                             const Table*& kept, const char* what);
// Reads info.txt, and a sealed store's list of files. False when there is no store under `root` or it is
// not one we understand.
inline bool open(const char* root) {
  store = Store{};
  snprintf(store.root, sizeof(store.root), "%s", root);
  char path[128];
  snprintf(path, sizeof(path), "%s/terrain/info.txt", root);
  FILE* f = fopen(path, "r");
  if (!f) return false;
  char line[200];
  bool known = false;
  int chunk = 0;
  while (fgets(line, sizeof(line), f)) {
    int version;
    if (sscanf(line, "gnc-terrain %d", &version) == 1) known = version == 1;
    sscanf(line, "base %f", &store.base);
    sscanf(line, "levels %d", &store.levels);
    sscanf(line, "chunk %d", &chunk);
    sscanf(line, "tiles %u", &store.tiles);
    sscanf(line, "built %15s", store.built);
    if (!strncmp(line, "sums crc32", 10)) store.sealed = true;
  }
  fclose(f);
  if (!(known && chunk == chunkSide && store.base > 0 && store.levels > 0)) return false;
  free(const_cast<uint32_t*>(listed));
  listed = nullptr, listedCount = 0;
  if (store.sealed) {
    const Table* unused = nullptr;
    listed = static_cast<const uint32_t*>(loadTable("terrain/files.bin", "GNCF", 8, 1000000, listedCount, unused, "the store's list of files"));
    delete unused;
    if (!listed) fault("the store's list of files");
  }
  return true;
}
inline void forget(RowFile& r) {
  if (r.file) fclose(r.file);
  free(r.offsets);
  free(r.sums);
  r = RowFile{};
}
inline RowFile* rowFile(int level, long row) {
  RowFile* oldest = &rows[0];
  for (RowFile& r : rows) {
    if (r.level == level && r.row == row) {
      r.used = ++clock;
      return &r;
    }
    if (r.used < oldest->used) oldest = &r;
  }
  forget(*oldest);
  oldest->level = level;
  oldest->row = row;
  oldest->used = ++clock;
  char path[128];
  snprintf(path, sizeof(path), "%s/terrain/%d/%ld.pk", store.root, level, row);
  errno = 0;
  FILE* f = fopen(path, "rb");
  if (!f) {
    // No file: the whole row is open water, unless a sealed store lists it: then it is a file lost. Any
    // other failure (no room for another open file, a card error) is a failed read, tried again later.
    bool lost = errno == ENOENT && store.sealed && inList(level, row);
    if (lost) fault("a terrain file is missing");
    if (errno != ENOENT || lost) {
      failures++;
      oldest->broken = true;
      oldest->level = -1;
    }
    return oldest;
  }
  uint8_t header[32];
  size_t headed = readRaw(f, header, 32);
  uint32_t first, count, inRow;
  memcpy(&inRow, header + 8, 4);
  memcpy(&first, header + 12, 4);
  memcpy(&count, header + 16, 4);
  // Read whole and not a row file, or in a sealed store not this row's: the file is damaged or misplaced,
  // which reading it again will not mend.
  bool wrong = headed == 32 && (memcmp(header, "GNCT", 4) || (store.sealed && (header[6] != level || long(inRow) != row)));
  if (headed != 32 || wrong) {
    fclose(f);
    failures++;
    if (wrong && store.sealed) fault("a terrain file's header");
    oldest->broken = true;
    oldest->level = -1;
    return oldest;
  }
  uint32_t* offsets = static_cast<uint32_t*>(malloc(count * sizeof(uint32_t)));
  if (!offsets || readRaw(f, offsets, count * sizeof(uint32_t)) != count * sizeof(uint32_t)) {
    free(offsets);
    fclose(f);
    failures++;
    oldest->broken = true;
    oldest->level = -1;
    return oldest;
  }
  // Sealed: the index against its sum, then the chunks' sums from the end of the file against theirs.
  // A sealed store's file without them has lost its header: as bad as one that fails them.
  uint32_t indexSum, sumsAt, sumsSum;
  memcpy(&indexSum, header + 20, 4);
  memcpy(&sumsAt, header + 24, 4);
  memcpy(&sumsSum, header + 28, 4);
  uint32_t* sums = nullptr;
  if (sumsAt || store.sealed) {
    size_t bytes = count * sizeof(uint32_t);
    sums = static_cast<uint32_t*>(malloc(bytes));
    // The index's sum takes in the header's first 20 bytes: which row this is and where its columns start.
    bool good = sumsAt && sums && checksum32(offsets, bytes, checksum32(header, 20)) == indexSum && seekRaw(f, long(sumsAt)) &&
                readRaw(f, sums, bytes) == bytes && checksum32(sums, bytes) == sumsSum;
    if (!good) {
      free(offsets);
      free(sums);
      fclose(f);
      failures++;
      fault("a terrain file's index");
      oldest->broken = true;
      oldest->level = -1;
      return oldest;
    }
  }
  oldest->file = f;
  oldest->first = first;
  oldest->count = count;
  oldest->offsets = offsets;
  oldest->sums = sums;
  return oldest;
}
// One chunk into `out`, read in pieces of `piece` bytes through `bounce` when one is given (on
// the panel, internal memory the card's DMA can reach), calling `between` after each piece.
// 1: read. 0: the store has none there, open water at sea level. -1: the card failed.
// `sum`, when given, is set to the heights' CRC-32 when a sealed store's sum was checked, and to
// 0 otherwise (a store with no sums: the caller works it out if it needs it).
enum Result { Failed = -1, Water = 0, Read = 1 };
inline Result read(int level, long row, long col, int16_t* out, uint8_t* bounce = nullptr, size_t piece = 0,
                   void (*between)() = nullptr, uint32_t* sum = nullptr) {
  if (sum) *sum = 0;
  RowFile* r = rowFile(level, row);
  if (r->broken) return Failed;
  if (!r->file || col < r->first || col >= r->first + r->count) return Water;
  uint32_t offset = r->offsets[col - r->first];
  if (!offset) return Water;
  reads++;
  bool ok = false;
  // Twice at most: a chunk that fails its sum is read once more, as a transfer can go wrong where the card
  // is sound, and failing again is a fault of the store.
  for (int attempt = 0; attempt < 2; attempt++) {
    if (!bounce) {
      ok = seekRaw(r->file, long(offset)) && readRaw(r->file, out, chunkBytes) == chunkBytes;
    } else {
      // From the start of the sector the chunk begins in, so every piece is whole sectors into
      // the aligned buffer: the card then moves each piece in one transfer, not sector by sector
      // through a buffer of its own.
      uint32_t start = offset & ~uint32_t(511), skip = offset - start, end = skip + uint32_t(chunkBytes);
      ok = seekRaw(r->file, long(start));
      for (uint32_t at = 0; ok && at < end; at += uint32_t(piece)) {
        size_t want = end - at < piece ? ((end - at + 511) & ~size_t(511)) : piece;
        size_t got = readRaw(r->file, bounce, want);
        // Past the end of the chunk the file may end: only the chunk's own bytes must be there.
        uint32_t from = at < skip ? skip - at : 0, to = end - at < got ? end - at : uint32_t(got);
        ok = at + got >= (end < at + want ? end : at + want);
        if (ok && to > from) memcpy(reinterpret_cast<uint8_t*>(out) + (at + from - skip), bounce + from, to - from);
        if (between) between();
      }
    }
    if (!ok || !r->sums) break;
    if (checksum32(out, chunkBytes) == r->sums[col - r->first]) {
      if (sum) *sum = r->sums[col - r->first];
      checked++;
      rereads += attempt;
      break;
    }
    ok = false;
    if (attempt) fault("terrain heights");
  }
  if (!ok) {
    failures++;
    forget(*r);
    return Failed;
  }
  bytesRead += chunkBytes;
  return Read;
}

// A table of the store, terrain/<name>.bin, whole, in memory from malloc: a 16-byte header
// (four letters, u16 version 1, u16 0, u32 count, u32 the records' CRC-32, 0 in a file written before
// the sums), then `count` records of `size` bytes. Nullptr without one (a card made before it), when it is
// not one this reader understands, or when it fails its sum: then `faulty` says so. The sum of each table
// loaded is kept, to check the copy in memory again (checkTables).
// Each published whole, as a new table may be loaded on the card's task while the display's checks the
// last (a new obstacle file sent over USB). Nullptr for a table with no sum. One replaced is kept.
const Table *runwayTable = nullptr, *obstacleTable = nullptr;
inline const void* loadTable(const char* name, const char* magic, size_t size, uint32_t most, unsigned& count,
                             const Table*& kept, const char* what) {
  count = 0;
  const Table* summed = nullptr;
  char path[128];
  snprintf(path, sizeof(path), "%s/%s", store.root, name);
  FILE* f = fopen(path, "rb");
  if (!f) return nullptr;
  uint8_t head[16];
  uint32_t n = 0;
  void* data = nullptr;
  if (readRaw(f, head, sizeof(head)) == sizeof(head) && !memcmp(head, magic, 4) && head[4] == 1 && !head[5]) {
    memcpy(&n, head + 8, 4);
    data = n && n < most ? malloc(size_t(n) * size) : nullptr;
    if (data && readRaw(f, data, size_t(n) * size) != size_t(n) * size) {
      free(data);
      data = nullptr;
    }
    uint32_t sum;
    memcpy(&sum, head + 12, 4);
    if (data && (sum || store.sealed)) {
      if (checksum32(data, size_t(n) * size) != sum) {
        free(data);
        data = nullptr;
        fault(what);
      } else
        summed = new Table{data, size_t(n) * size, sum};
    }
  }
  fclose(f);
  __atomic_store_n(&kept, summed, __ATOMIC_RELEASE);
  if (data) count = n;
  return data;
}
// The tables in memory against the sums they were loaded with: what failed, or nullptr. For the terrain
// test (TerrainSelfTest, PanelAlerts.h): memory that has changed since the card was read.
inline const char* checkTables() {
  const Table* r = __atomic_load_n(&runwayTable, __ATOMIC_ACQUIRE);
  const Table* o = __atomic_load_n(&obstacleTable, __ATOMIC_ACQUIRE);
  if (r && checksum32(r->data, r->bytes) != r->sum) return "the runway table";
  if (o && checksum32(o->data, o->bytes) != o->sum) return "the obstacle table";
  return nullptr;
}
// Where a table is, under the store's root: its own folder, else terrain/, where cards of before
// 12 December 2026 had it. A file that is there and fails is a fault; the older place is looked at
// only when the newer has no file.
inline const char* tablePath(const char* newer, const char* older) {
  char path[128];
  struct stat st;
  snprintf(path, sizeof(path), "%s/%s", store.root, newer);
  return stat(path, &st) == 0 ? newer : older;
}
// Where the runways and obstacles were read from, under the root: for their sizes, and the phone.
inline const char* runwayPath = "navdata/runways.bin";
inline const char* obstaclePath = "obstacles/obstacles.bin";
// navdata/runways.bin: 32-byte runways.
inline const void* loadRunways(unsigned& count) {
  runwayPath = tablePath("navdata/runways.bin", "terrain/runways.bin");
  return loadTable(runwayPath, "GNCR", 32, 200000, count, runwayTable, "the runway table");
}
// obstacles/obstacles.bin: 12-byte obstacles.
inline const void* loadObstacles(unsigned& count) {
  obstaclePath = tablePath("obstacles/obstacles.bin", "terrain/obstacles.bin");
  return loadTable(obstaclePath, "GNCO", 12, 2000000, count, obstacleTable, "the obstacle table");
}
}  // namespace terrainpack
