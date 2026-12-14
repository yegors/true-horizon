// The terrain store's checksums, between tools/terrain.py, which writes them, and TerrainPack.h, which
// reads the store on the panel. In two steps, with the tool between them (tests/run.sh):
//   TerrainStoreChecks write <root>   a small store as it was before the sums, and that it reads as it did
//   python3 tools/terrain.py seal <root>
//   TerrainStoreChecks read <root>    sealed, everything read is checked and passes; then a byte changed in
//                                     the heights, an index, a header and a table, each of which is found,
//                                     named and never handed over as terrain
// The last step leaves the store damaged, for `terrain.py verify` to refuse.
#include "../firmware/panel/TerrainPack.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#if defined(_WIN32)
#include <direct.h>
#define makeFolder(path) _mkdir(path)
#else
#include <sys/stat.h>
#define makeFolder(path) mkdir(path, 0755)
#endif

#define CHECK(condition)                                                                 \
  do {                                                                                   \
    if (!(condition)) {                                                                  \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
      std::exit(1);                                                                      \
    }                                                                                    \
  } while (0)

namespace {
std::string root;
std::string under(const char* name) {
  return root + "/terrain/" + name;
}
// The height the small store holds at a sample: even, as the store's heights are, and different everywhere.
int16_t heightAt(int level, long row, long col, int i) {
  return int16_t(((level * 7919 + row * 131 + col * 31 + i * 3) % 4000) & ~1);
}
void put32(std::vector<uint8_t>& to, uint32_t v) {
  for (int i = 0; i < 4; i++) to.push_back(uint8_t(v >> (8 * i)));
}
void writeFile(const std::string& path, const std::vector<uint8_t>& bytes) {
  FILE* f = fopen(path.c_str(), "wb");
  CHECK(f && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
  fclose(f);
}
// A row file as tools/terrain.py wrote it before the sums: the columns from `first`, without `missing`.
void writeRow(int level, long row, long first, int count, int missing) {
  std::vector<uint8_t> file = {'G', 'N', 'C', 'T', 1, 0, uint8_t(level), 0};
  put32(file, uint32_t(row));
  put32(file, uint32_t(first));
  put32(file, uint32_t(count));
  file.resize(32);
  uint32_t offset = 4096, next = offset;
  for (int k = 0; k < count; k++) {
    put32(file, k == missing ? 0 : next);
    if (k != missing) next += uint32_t(terrainpack::chunkBytes);
  }
  file.resize(offset);
  for (int k = 0; k < count; k++) {
    if (k == missing) continue;
    for (int i = 0; i < terrainpack::chunkSide * terrainpack::chunkSide; i++) {
      int16_t h = heightAt(level, row, first + k, i);
      file.push_back(uint8_t(h));
      file.push_back(uint8_t(h >> 8));
    }
  }
  makeFolder(under(std::to_string(level).c_str()).c_str());
  writeFile(under((std::to_string(level) + "/" + std::to_string(row) + ".pk").c_str()), file);
}
void writeTable(const std::string& path, const char* magic, int size, int count) {
  std::vector<uint8_t> file(magic, magic + 4);
  file.insert(file.end(), {1, 0, 0, 0});
  put32(file, uint32_t(count));
  put32(file, 0);
  for (int i = 0; i < size * count; i++) file.push_back(uint8_t(i * 37 + size));
  writeFile(path, file);
}
void closeRows() {
  for (terrainpack::RowFile& r : terrainpack::rows) terrainpack::forget(r);
  terrainpack::faulty = nullptr;
  terrainpack::checked = terrainpack::rereads = terrainpack::reads = terrainpack::failures = 0;
}
// Every chunk of the small store reads as it was written, and the column left out as open water.
void readAll(bool sealed) {
  std::vector<int16_t> heights(terrainpack::chunkSide * terrainpack::chunkSide);
  std::vector<uint8_t> bounce(8192);
  int read = 0;
  for (int pass = 0; pass < 2; pass++)  // Whole, then through the panel's bounce buffer in pieces.
    for (int level = 0; level < 2; level++) {
      long row = level ? 50 : 100, first = level ? 20 : 40;
      for (int k = 0; k < 3; k++) {
        auto result = pass ? terrainpack::read(level, row, first + k, heights.data(), bounce.data(), bounce.size())
                           : terrainpack::read(level, row, first + k, heights.data());
        if (level == 0 && k == 1) {
          CHECK(result == terrainpack::Water);
          continue;
        }
        CHECK(result == terrainpack::Read);
        for (int i = 0; i < int(heights.size()); i += 997) CHECK(heights[i] == heightAt(level, row, first + k, i));
        read++;
      }
    }
  CHECK(terrainpack::read(0, 100, 39, heights.data()) == terrainpack::Water);  // Outside the file's columns.
  CHECK(terrainpack::read(0, 101, 40, heights.data()) == terrainpack::Water);  // No file: open water.
  CHECK(read == 10 && !terrainpack::faulty && !terrainpack::failures);
  CHECK(terrainpack::checked == (sealed ? 10u : 0u) && !terrainpack::rereads);
}
// One byte of a file changed, and back.
struct Changed {
  std::string path;
  long at;
  uint8_t was = 0;
  Changed(const std::string& p, long where) : path(p), at(where) {
    FILE* f = fopen(path.c_str(), "r+b");
    CHECK(f && !fseek(f, at, SEEK_SET) && fread(&was, 1, 1, f) == 1);
    uint8_t now = uint8_t(was ^ 0x10);
    CHECK(!fseek(f, at, SEEK_SET) && fwrite(&now, 1, 1, f) == 1);
    fclose(f);
  }
  void restore() {
    FILE* f = fopen(path.c_str(), "r+b");
    CHECK(f && !fseek(f, at, SEEK_SET) && fwrite(&was, 1, 1, f) == 1);
    fclose(f);
  }
};
bool faultIs(const char* what) {
  return terrainpack::faulty && !strcmp(terrainpack::faulty, what);
}
}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::puts("usage: TerrainStoreChecks write|read <folder>");
    return 2;
  }
  root = argv[2];
  bool write = !strcmp(argv[1], "write");
  std::vector<int16_t> heights(terrainpack::chunkSide * terrainpack::chunkSide);
  // The CRC-32 everyone else computes, and one carried on over two pieces.
  CHECK(checksum32("123456789", 9) == 0xCBF43926u && checksum32("6789", 4, checksum32("12345", 5)) == 0xCBF43926u);
  if (write) {
    makeFolder(root.c_str());
    makeFolder(under("").c_str());
    const char* info = "gnc-terrain 1\nbase 3\nlevels 8\nchunk 256\ntiles 1\nbuilt 2026-01-01\n";
    writeFile(under("info.txt"), std::vector<uint8_t>(info, info + strlen(info)));
    writeRow(0, 100, 40, 3, 1);
    writeRow(1, 50, 20, 3, -1);
    // The runways where tools/terrain.py writes them now, the obstacles where a card of before
    // 12 December 2026 has them: the panel reads both places.
    makeFolder((root + "/navdata").c_str());
    writeTable(root + "/navdata/runways.bin", "GNCR", 32, 5);
    writeTable(under("obstacles.bin"), "GNCO", 12, 7);
    // Built before the sums: it reads as it always did, and nothing is checked.
    CHECK(terrainpack::open(root.c_str()) && !terrainpack::store.sealed);
    readAll(false);
    unsigned n = 0;
    CHECK(terrainpack::loadRunways(n) && n == 5 && !terrainpack::runwayTable);
    CHECK(!strcmp(terrainpack::runwayPath, "navdata/runways.bin"));
    CHECK(terrainpack::loadObstacles(n) && n == 7 && !terrainpack::obstacleTable && !terrainpack::checkTables());
    CHECK(!strcmp(terrainpack::obstaclePath, "terrain/obstacles.bin"));
    std::puts("Terrain store, before the sums: read as it was.");
    return 0;
  }
  // Sealed by tools/terrain.py: every chunk read is checked, the tables too, and all of it passes.
  CHECK(terrainpack::open(root.c_str()) && terrainpack::store.sealed);
  readAll(true);
  unsigned n = 0;
  const void* runways = terrainpack::loadRunways(n);
  CHECK(runways && n == 5 && terrainpack::runwayTable && !terrainpack::faulty);
  void* obstacles = const_cast<void*>(terrainpack::loadObstacles(n));
  CHECK(obstacles && n == 7 && terrainpack::obstacleTable && !terrainpack::checkTables());
  // A table changed in memory after it was read is found by the test of the copy in memory.
  static_cast<uint8_t*>(obstacles)[20] ^= 4;
  CHECK(terrainpack::checkTables() && !strcmp(terrainpack::checkTables(), "the obstacle table"));
  static_cast<uint8_t*>(obstacles)[20] ^= 4;
  CHECK(!terrainpack::checkTables());

  // One bit of one height: the chunk is read twice, fails twice, and is not handed over; its neighbour is.
  closeRows();
  {
    Changed c(under("0/100.pk"), 4096 + 5000);
    CHECK(terrainpack::read(0, 100, 40, heights.data()) == terrainpack::Failed && faultIs("terrain heights"));
    CHECK(terrainpack::failures == 1 && !terrainpack::checked);
    CHECK(terrainpack::read(0, 100, 42, heights.data()) == terrainpack::Read && terrainpack::checked == 1);
    c.restore();
    closeRows();
    CHECK(terrainpack::read(0, 100, 40, heights.data()) == terrainpack::Read && !terrainpack::faulty);
  }
  // The index (where a column's heights are), the header (which columns these are), and the sums themselves.
  for (long at : {32L + 4, 12L, 28L}) {
    closeRows();
    Changed c(under("1/50.pk"), at);
    CHECK(terrainpack::read(1, 50, 20, heights.data()) == terrainpack::Failed && faultIs("a terrain file's index"));
    c.restore();
  }
  // A file under another row's name, and one that is not a row file at all.
  closeRows();
  {
    Changed c(under("1/50.pk"), 8);
    CHECK(terrainpack::read(1, 50, 20, heights.data()) == terrainpack::Failed && faultIs("a terrain file's header"));
    c.restore();
    closeRows();
    Changed magic(under("1/50.pk"), 0);
    CHECK(terrainpack::read(1, 50, 20, heights.data()) == terrainpack::Failed && faultIs("a terrain file's header"));
    magic.restore();
  }
  // A sealed store's file that has lost its sums (a file of an older build copied over it).
  closeRows();
  writeRow(1, 51, 20, 2, -1);
  CHECK(terrainpack::read(1, 51, 20, heights.data()) == terrainpack::Failed && faultIs("a terrain file's index"));
  remove(under("1/51.pk").c_str());
  // A file the store lists and no longer has: never open water. One it does not list still is.
  closeRows();
  {
    CHECK(terrainpack::listedCount == 2 && terrainpack::inList(1, 50) && !terrainpack::inList(0, 101));
    CHECK(!rename(under("1/50.pk").c_str(), under("1/50.gone").c_str()));
    CHECK(terrainpack::read(1, 50, 20, heights.data()) == terrainpack::Failed && faultIs("a terrain file is missing"));
    CHECK(!rename(under("1/50.gone").c_str(), under("1/50.pk").c_str()));
    closeRows();
    CHECK(terrainpack::read(1, 50, 20, heights.data()) == terrainpack::Read && !terrainpack::faulty);
    CHECK(terrainpack::read(0, 101, 40, heights.data()) == terrainpack::Water && !terrainpack::faulty);
  }
  // The list itself changed, or gone from a sealed store: the store is failed as it is opened.
  closeRows();
  {
    Changed c(under("files.bin"), 16 + 5);
    CHECK(terrainpack::open(root.c_str()) && faultIs("the store's list of files") && !terrainpack::listed);
    c.restore();
    closeRows();
    CHECK(!rename(under("files.bin").c_str(), under("files.gone").c_str()));
    CHECK(terrainpack::open(root.c_str()) && faultIs("the store's list of files"));
    CHECK(!rename(under("files.gone").c_str(), under("files.bin").c_str()));
    closeRows();
    CHECK(terrainpack::open(root.c_str()) && !terrainpack::faulty && terrainpack::listedCount == 2);
  }
  // A table: not loaded, and named.
  closeRows();
  {
    Changed c(root + "/navdata/runways.bin", 16 + 70);
    CHECK(!terrainpack::loadRunways(n) && n == 0 && faultIs("the runway table") && !terrainpack::runwayTable);
    c.restore();
    closeRows();
    CHECK(terrainpack::loadRunways(n) && n == 5 && !terrainpack::faulty);
  }
  // Everything put back reads clean; then one height is left changed, for `terrain.py verify` to find.
  closeRows();
  readAll(true);
  Changed left(under("0/100.pk"), 4096 + 5000);
  std::puts("Terrain store, sealed: every read checked; changed heights, index, header and table, and a file lost, each found.");
  return 0;
}
