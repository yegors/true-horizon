// The phone's ground, checked on the desktop: the codec the panel packs each chunk with
// (firmware/panel/TerrainCodec.h), on every kind of ground it may meet and on damaged input, and the
// app's cache of the chunks (tools/phone/GroundCache.h): what it keeps, what it reads back, what it
// does without, and what it does when the phone's storage lets it down. Run by tests/run.sh.
//
//   GroundChecks <folder>            the cache works in <folder>, which it empties first
//   GroundChecks <folder> <region>   and the codec is measured on a region too (web/data/terrain.bin, unzipped)
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include <chrono>
#include <cmath>
#include <random>
#include <string>
#include <unordered_set>
#include <vector>

#include "../tools/phone/GroundCache.h"
#include "../web/TerrainRegion.h"

namespace codec = terraincodec;
using groundcache::Cache;

static std::mt19937 rng(7);
using Chunk = std::vector<int16_t>;

// Ground of a few kinds: rolling hills with water in the hollows, a cliff, flat water, the extremes
// of the numbers, and noise nothing can pack (which must go as it is).
static Chunk hills(int seed, bool water) {
  Chunk h(65536);
  for (int y = 0; y < 256; y++)
    for (int x = 0; x < 256; x++) {
      double v = 800 + 500 * sin((x + seed) * .031) * cos((y - seed) * .023) + 120 * sin(x * .17 + y * .11) + (x * 7 + y * 13 + seed) % 5;
      int m = int(v) & ~1;
      bool wet = water && v < 520;
      h[y * 256 + x] = int16_t(wet ? (500 | 1) : m);
    }
  return h;
}
static Chunk cliff() {
  Chunk h(65536);
  for (int y = 0; y < 256; y++)
    for (int x = 0; x < 256; x++) h[y * 256 + x] = int16_t(x < 100 ? 0 | 1 : x < 101 ? 2400 : 2400 + (y % 9) * 2);
  return h;
}
static Chunk flat(int16_t v) { return Chunk(65536, v); }
static Chunk extremes() {
  Chunk h(65536);
  for (int i = 0; i < 65536; i++) h[i] = int16_t(i % 3 == 0 ? -32768 : i % 3 == 1 ? 32767 : (i * 2654435761u) >> 16);
  return h;
}
static Chunk noise() {
  Chunk h(65536);
  for (auto& v : h) v = int16_t(rng());
  return h;
}

static size_t roundTrip(const Chunk& h, const char* what) {
  std::vector<uint8_t> packed(codec::maxBytes);
  std::vector<int16_t> back(65536), half(65536);
  size_t n = codec::encode(h.data(), packed.data(), half.data());
  assert(n > 0 && n <= codec::maxBytes);
  if (!codec::decode(packed.data(), n, back.data(), half.data()) || memcmp(back.data(), h.data(), codec::rawBytes)) {
    printf("FAIL the codec does not give back %s\n", what);
    exit(1);
  }
  // Every length short of the whole fails, and never reads or writes out of bounds (run under a
  // sanitizer to be sure of the second); a byte more than the whole fails too.
  for (size_t cut = 0; cut < n; cut += n > 4000 ? 61 : 1) assert(!codec::decode(packed.data(), cut, back.data(), half.data()));
  packed.resize(n + 1);
  assert(!codec::decode(packed.data(), n + 1, back.data(), half.data()));
  // Bits flipped anywhere: a failure, or some heights; never a crash.
  for (int i = 0; i < 300; i++) {
    std::vector<uint8_t> spoilt(packed.begin(), packed.begin() + long(n));
    spoilt[rng() % n] ^= uint8_t(1 << (rng() % 8));
    codec::decode(spoilt.data(), n, back.data(), half.data());
  }
  return n;
}

static void codecChecks(const char* regionPath) {
  assert(roundTrip(flat(1), "open water") < 1024);
  assert(roundTrip(flat(0), "flat ground at sea level") < 1024);
  assert(roundTrip(flat(4400), "a plateau") < 1024);
  size_t hill = roundTrip(hills(0, false), "hills");
  size_t lake = roundTrip(hills(40, true), "hills and lakes");
  assert(hill < codec::rawBytes / 3 && lake < codec::rawBytes / 3);
  assert(roundTrip(cliff(), "a cliff") < codec::rawBytes / 4);
  assert(roundTrip(extremes(), "the extremes") <= codec::maxBytes);
  assert(roundTrip(noise(), "noise") == codec::maxBytes);  // Nothing to gain: sent as it is.
  // Garbage of every length fails or decodes; nothing else.
  std::vector<int16_t> back(65536), half(65536);
  for (int i = 0; i < 2000; i++) {
    std::vector<uint8_t> junk(1 + rng() % 3000);
    for (auto& b : junk) b = uint8_t(rng());
    junk[0] = uint8_t(rng() % 3);
    codec::decode(junk.data(), junk.size(), back.data(), half.data());
  }
  assert(!codec::decode(nullptr, 0, back.data(), half.data()));
  if (!regionPath) return;
  FILE* f = fopen(regionPath, "rb");
  if (!f) {
    printf("FAIL no region at %s\n", regionPath);
    exit(1);
  }
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  fseek(f, 0, SEEK_SET);
  region::blob = static_cast<uint8_t*>(malloc(size_t(size)));
  region::blobSize = size_t(fread(region::blob, 1, size_t(size), f));
  fclose(f);
  assert(region::decode());
  std::vector<uint8_t> packed(codec::maxBytes);
  size_t total = 0;
  double encodeMs = 0, decodeMs = 0;
  for (uint32_t k = 0; k < region::chunkCount; k++) {
    const int16_t* h = region::chunks + size_t(k) * 65536;
    auto t0 = std::chrono::steady_clock::now();
    size_t n = codec::encode(h, packed.data(), half.data());
    auto t1 = std::chrono::steady_clock::now();
    assert(codec::decode(packed.data(), n, back.data(), half.data()) && !memcmp(back.data(), h, codec::rawBytes));
    auto t2 = std::chrono::steady_clock::now();
    total += n;
    encodeMs += std::chrono::duration<double, std::milli>(t1 - t0).count();
    decodeMs += std::chrono::duration<double, std::milli>(t2 - t1).count();
  }
  double ratio = double(codec::rawBytes) * region::chunkCount / double(total);
  printf("GroundChecks: region of %u chunks packed %.2f times smaller, %.2f ms to pack and %.2f to unpack each\n", region::chunkCount,
         ratio, encodeMs / region::chunkCount, decodeMs / region::chunkCount);
  assert(ratio > 3.5);
}

// ---- The cache -----------------------------------------------------------------------------------
static std::vector<uint8_t> pack(const Chunk& h) {
  std::vector<uint8_t> out(codec::maxBytes);
  std::vector<int16_t> half(65536);
  out.resize(codec::encode(h.data(), out.data(), half.data()));
  return out;
}
static uint32_t sum(const Chunk& h) { return checksum32(h.data(), codec::rawBytes); }
static bool put(Cache& c, int level, long row, long col, const Chunk& h) {
  std::vector<uint8_t> p = pack(h);
  return c.put(level, row, col, groundcache::Heights, p.data(), p.size(), sum(h));
}
static std::string chunkPath(const std::string& root, uint32_t tag, int level, long row, long col) {
  char name[16];
  snprintf(name, sizeof(name), "%08x", tag);
  return root + "/" + name + "/" + std::to_string(level) + "/" + std::to_string(row) + "/" + std::to_string(col);
}
static bool exists(const std::string& path) {
  struct stat st;
  return !stat(path.c_str(), &st);
}

static void cacheChecks(const std::string& root) {
  groundcache::removeTree(root);
  const uint32_t tag = 0x1234abcd;
  // Level 6 chunk (5, 14) and level 7 chunk (2, 7), which covers it.
  Chunk six = hills(3, true), seven = hills(9, false);
  {
    Cache c;
    int16_t out[16];
    // Closed: nothing known, nothing kept.
    assert(!c.isOpen() && c.kind(7, 2, 7) == groundcache::Missing);
    assert(!put(c, 7, 2, 7, seven));
    assert(c.heights(7, 512, 1792, 4, 1, out) & groundcache::Nothing);
    assert(isnan(c.metres(47.5, -122)));
    assert(c.open(root, tag, true) && c.isOpen() && c.tag() == tag);
    uint32_t serial = c.serial();
    // Off the world, or a sum that is not the heights': refused.
    assert(!put(c, 7, 200, 7, seven) && !put(c, 8, 2, 7, seven) && !put(c, -1, 2, 7, seven));
    std::vector<uint8_t> p = pack(seven);
    assert(!c.put(7, 2, 7, groundcache::Heights, p.data(), p.size(), sum(seven) ^ 1));
    p[p.size() / 2] ^= 0x10;
    assert(!c.put(7, 2, 7, groundcache::Heights, p.data(), p.size(), sum(seven)));
    assert(!c.put(7, 2, 7, 2, nullptr, 0, 0));  // Failed is not a thing to keep.
    assert(c.serial() == serial && c.kind(7, 2, 7) == groundcache::Missing);
    // Nothing yet: a read finds nothing, and says which chunks it missed.
    uint64_t missed[8];
    int count = 0;
    int found = c.heights(6, 5 * 256 + 10, 14 * 256 + 20, 4, 1, out, missed, 8, &count);
    // Both missed: level 6's own, and level 7's that would have stood in for it.
    assert((found & groundcache::Nothing) && (found & groundcache::Coarser) && count == 2 && missed[0] == groundcache::key(6, 5, 14) &&
           missed[1] == groundcache::key(7, 2, 7));
    uint64_t asked[16];
    int n = c.takeMisses(asked, 16);
    assert(n == 2 && asked[0] == groundcache::key(6, 5, 14) && asked[1] == groundcache::key(7, 2, 7));
    assert(c.takeMisses(asked, 16) == 0);
    // A read along a chunk's edge names each chunk it missed once, however often it came back to it.
    {
      int16_t many[64 * 64];
      int edge = 0;
      c.heights(6, 5 * 256 + 200, 14 * 256 + 200, 64, 1, many, missed, 8, &edge);
      std::unordered_set<uint64_t> named(missed, missed + edge);
      assert(edge >= 4 && int(named.size()) == edge);
    }
    c.takeMisses(asked, 16);
    // Level 7 alone: level 6 is read from it, between its samples, and said to be coarser.
    assert(put(c, 7, 2, 7, seven) && c.serial() > serial && c.kind(7, 2, 7) == groundcache::Heights);
    found = c.heights(6, 5 * 256 + 10, 14 * 256 + 20, 4, 1, out);
    assert((found & groundcache::Coarser) && !(found & groundcache::Nothing) && (found & groundcache::Land));
    // Row 5*256+10 of level 6 is row (5*256+10)/2 = 645 of level 7, its row 645-512 = 133 in the chunk.
    assert(out[0] == seven[133 * 256 + (14 * 256 + 20) / 2 - 7 * 256]);
    // Level 6 itself: its own samples, exactly.
    assert(put(c, 6, 5, 14, six));
    found = c.heights(6, 5 * 256 + 10, 14 * 256 + 20, 4, 2, out);
    assert(!(found & (groundcache::Coarser | groundcache::Nothing)));
    for (int y = 0; y < 4; y++)
      for (int x = 0; x < 4; x++) assert(out[y * 4 + x] == six[(10 + 2 * y) * 256 + 20 + 2 * x]);
    // Water and a chunk the store cannot have: kept as known, nothing on the disk.
    assert(c.put(5, 10, 28, groundcache::Water, nullptr, 0, 0) && c.put(4, 0, 0, groundcache::Refused, nullptr, 0, 0));
    assert(c.kind(5, 10, 28) == groundcache::Water && c.kind(4, 0, 0) == groundcache::Refused);
    found = c.heights(5, 10 * 256, 28 * 256, 4, 1, out);
    assert(!found && out[0] == 1);
    assert(!exists(chunkPath(root, tag, 5, 10, 28)) && exists(chunkPath(root, tag, 6, 5, 14)));
    groundcache::Cache::Stats st = c.stats();
    assert(st.chunks[6] == 1 && st.chunks[7] == 1 && st.water == 1 && st.refused == 1 && st.bytes == pack(six).size() + pack(seven).size());
    // The nearest missing, ring by ring: of level 6's 3 by 3 around (5, 14), all but the one there.
    uint64_t box[256];
    int first = -1;
    assert(c.nearestMissing(6, 5, 14, 0, 1, 1.0, false, box, 16, &first) == 8 && first == 1);
    for (int i = 0; i < 8; i++) assert(box[i] != groundcache::key(6, 5, 14));
    // Only under known land: the three whose chunk of level 7 is (2, 7).
    assert(c.nearestMissing(6, 5, 14, 0, 1, 1.0, true, box, 16) == 3);
    for (int i = 0; i < 3; i++) assert(groundcache::rowOf(box[i]) >> 1 == 2 && groundcache::colOf(box[i]) >> 1 == 7);
    // Fewer wanted: the nearest, and never a farther ring before a nearer.
    assert(c.nearestMissing(6, 5, 14, 0, 5, 1.0, false, box, 4) == 4);
    for (int i = 0; i < 4; i++) assert(labs(long(groundcache::rowOf(box[i])) - 5) <= 1 && labs(long(groundcache::colOf(box[i])) - 14) <= 1);
    // From ring 2: its 16 alone.
    assert(c.nearestMissing(6, 5, 14, 2, 2, 1.0, false, box, 64, &first) == 16 && first == 2);
    // Wider than tall: ring 1 twice as wide, 10 above and below and 4 beside.
    assert(c.nearestMissing(6, 5, 14, 1, 1, 2.0, false, box, 64) == 14);
    // Around the world: column -1 is the last.
    int n7 = c.nearestMissing(7, 4, 0, 0, 1, 1.0, false, box, 64);
    assert(n7 == 9);
    bool last = false;
    for (int i = 0; i < n7; i++) last |= groundcache::colOf(box[i]) == groundcache::across(7) - 1;
    assert(last);
    // A ring all the way round names each column once.
    long cols = groundcache::across(7);
    int all = c.nearestMissing(7, 4, 0, 0, 1, 1000.0, false, box, 256);
    assert(all == 3 * cols);
    std::unordered_set<uint64_t> once(box, box + all);
    assert(long(once.size()) == 3 * cols);
    // Nothing missing within reach: none, and the first ring is past it.
    assert(c.nearestMissing(6, 5, 14, 0, 0, 1.0, false, box, 16, &first) == 0 && first == 1);
  }
  {
    // Opened again: all of it still known, and read from the disk.
    Cache c;
    assert(c.open(root, tag, true));
    assert(c.kind(6, 5, 14) == groundcache::Heights && c.kind(5, 10, 28) == groundcache::Water && c.kind(4, 0, 0) == groundcache::Refused);
    int16_t out[4];
    assert(!(c.heights(6, 5 * 256, 14 * 256, 2, 1, out) & groundcache::Coarser) && out[0] == six[0] && out[1] == six[1]);
    // A chunk spoilt on the phone: found, forgotten, missed, and asked for again.
    FILE* f = fopen(chunkPath(root, tag, 7, 2, 7).c_str(), "r+b");
    assert(f);
    fseek(f, 300, SEEK_SET);
    fputc(0x5a, f);
    fclose(f);
    int found = c.heights(7, 2 * 256, 7 * 256, 2, 1, out);
    assert((found & groundcache::Nothing) && c.kind(7, 2, 7) == groundcache::Missing && c.stats().unpackFailures == 1);
    assert(!exists(chunkPath(root, tag, 7, 2, 7)));
    uint64_t asked[4];
    assert(c.takeMisses(asked, 4) >= 1 && asked[0] == groundcache::key(7, 2, 7));
    // A chunk's file gone: the same.
    assert(!unlink(chunkPath(root, tag, 6, 5, 14).c_str()));
    Cache d;  // Opened afresh, so it is not still in memory.
    assert(d.open(root, tag, false));
    d.heights(6, 5 * 256, 14 * 256, 2, 1, out);
    assert(d.kind(6, 5, 14) == groundcache::Missing);
  }
  {
    // Kept within a budget: the finest and farthest go first, the coarse levels never.
    Cache c;
    assert(c.open(root, tag, true));
    c.clear();
    assert(c.stats().bytes == 0 && c.kind(5, 10, 28) == groundcache::Missing);
    Chunk g = hills(1, false);
    size_t one = pack(g).size();
    // Level 0 chunks along a row near 47.5 N, 122 W, and one of level 5.
    long row = long((90 - 47.5) * 1200 / 256), col0 = long((180 - 122.0) * 1200 / 256);
    for (int i = 0; i < 10; i++) assert(put(c, 0, row, col0 + i, g));
    assert(put(c, 5, 10, 28, g));
    uint64_t freed = c.trim(6 * one, 47.5, -122, 4);
    assert(freed >= 5 * one && c.stats().bytes <= 6 * one);
    // The counts kept as it changed, and how far in it had to reach: the nearest let go is the
    // sixth along, about 3.1 widths of a level-0 chunk away (a chunk is 0.67 of a width across
    // at 47.5° N, a width being its height).
    int kept = 0;
    for (int i = 0; i < 10; i++) kept += c.kind(0, row, col0 + i) == groundcache::Heights;
    assert(int(c.stats().chunks[0]) == kept && c.stats().chunks[5] == 1);
    assert(c.horizon() > 2.5 && c.horizon() < 4.5);
    // A trim that lets nothing go keeps the horizon where it was: within the budget now, the ground
    // past it still would not fit, and the phone must not ask for it again (it would be let go again).
    double reach = c.horizon();
    assert(c.trim(c.stats().bytes, 47.5, -122, 4) == 0 && c.horizon() == reach);
    assert(c.trim(100 * one, 47.5, -122, 4) == 0 && c.horizon() == reach);
    assert(c.kind(0, row, col0) == groundcache::Heights && c.kind(0, row, col0 + 9) == groundcache::Missing);
    assert(c.kind(5, 10, 28) == groundcache::Heights);
    assert(!exists(chunkPath(root, tag, 0, row, col0 + 9)));
    // What was trimmed stays gone when the cache is opened again, and is counted so.
    Cache d;
    assert(d.open(root, tag, false) && d.kind(0, row, col0 + 9) == groundcache::Missing && d.kind(0, row, col0) == groundcache::Heights);
    assert(int(d.stats().chunks[0]) == kept && d.stats().chunks[5] == 1 && d.stats().bytes == c.stats().bytes);
    // Across 180°: a chunk just east of it is near a place just west of it.
    uint64_t east = groundcache::key(0, row, 0), west = groundcache::key(0, row, groundcache::across(0) - 1);
    assert(Cache::chunksAway(east, 47.5, 179.99) < 2 && Cache::chunksAway(west, 47.5, -179.99) < 2);
  }
  {
    // A store of its own for each tag; opening another lets go of the others, when asked to.
    Cache c;
    assert(c.open(root, 0x0badf00d, false));
    assert(c.kind(0, 0, 0) == groundcache::Missing);
    char other[16];
    snprintf(other, sizeof(other), "/%08x", tag);
    assert(exists(root + other));
    assert(c.open(root, 0x0badf00d, true) && !exists(root + other));
  }
  {
    // A store only named (the panel's GroundStore is not signed) is opened without letting go of
    // the others; once a chunk of it has passed the signature, dropOthers lets them go, not it.
    Cache c;
    assert(c.open(root, 0x1111aaaa, true));
    assert(put(c, 3, 2, 2, hills(4, false)));
    assert(c.open(root, 0x2222bbbb, false));
    assert(exists(root + "/1111aaaa") && exists(root + "/2222bbbb"));
    assert(c.kind(3, 2, 2) == groundcache::Missing);
    // The forged name gone, the real store comes back whole.
    assert(c.open(root, 0x1111aaaa, false) && c.kind(3, 2, 2) == groundcache::Heights);
    c.dropOthers();
    assert(exists(root + "/1111aaaa") && !exists(root + "/2222bbbb") && c.kind(3, 2, 2) == groundcache::Heights);
    // With nothing open there is nothing to keep, and nothing is let go.
    Cache none;
    none.dropOthers();
    assert(exists(root + "/1111aaaa"));
  }
  {
    // An index written with half a record at its end (the phone died writing it): the rest is read.
    Cache c;
    assert(c.open(root, 7, true));
    assert(put(c, 3, 1, 1, hills(2, false)));
    c.close();
    std::string index = root + "/00000007/index.bin";
    FILE* f = fopen(index.c_str(), "ab");
    fwrite("\x03\x00\x00", 1, 3, f);
    fclose(f);
    Cache d;
    assert(d.open(root, 7, false) && d.kind(3, 1, 1) == groundcache::Heights);
    int16_t out[1];
    assert(!(d.heights(3, 256, 256, 1, 1, out) & groundcache::Nothing));
    // And what is put after it is read back too: not out of step behind the half record.
    assert(put(d, 3, 1, 2, hills(3, false)) && d.put(3, 1, 3, groundcache::Water, nullptr, 0, 0));
    d.close();
    struct stat st;
    assert(!stat(index.c_str(), &st) && st.st_size % 16 == 0);
    Cache e;
    assert(e.open(root, 7, false) && e.kind(3, 1, 1) == groundcache::Heights && e.kind(3, 1, 2) == groundcache::Heights &&
           e.kind(3, 1, 3) == groundcache::Water);
  }
  {
    // Cleared: what was there is gone, from memory and the disk, and the folder put aside to
    // delete is gone too; one left by a phone stopped part way is deleted at the next open.
    Cache c;
    assert(c.open(root, 10, true));
    assert(put(c, 3, 2, 2, hills(4, false)));
    c.clear();
    assert(c.kind(3, 2, 2) == groundcache::Missing && c.stats().bytes == 0 && c.stats().chunks[3] == 0);
    assert(!exists(root + "/0000000a.1.gone") && exists(root + "/0000000a"));
    groundcache::makeDir((root + "/0000000a.7.gone").c_str());
    assert(exists(root + "/0000000a.7.gone"));
    Cache d;
    assert(d.open(root, 10, false) && !exists(root + "/0000000a.7.gone"));
  }
  {
    // Many changes to the same few chunks: the index is written afresh, and says the same.
    Cache c;
    assert(c.open(root, 8, true));
    for (int i = 0; i < 1500; i++) assert(c.put(2, 3, 4, i % 2 ? groundcache::Water : groundcache::Refused, nullptr, 0, 0));
    c.close();
    Cache d;
    assert(d.open(root, 8, false) && d.kind(2, 3, 4) == groundcache::Water);
    struct stat st;
    assert(!stat((root + "/00000008/index.bin").c_str(), &st) && st.st_size == 16);
  }
  {
    // A secondary source (a region file): read where the cache has nothing, and let go when it changes.
    Cache c;
    assert(c.open(root, 9, true));
    Chunk r = hills(5, false);
    bool there = true;
    c.secondaryKind = [&](int level, long row, long col) {
      return uint8_t(there && level == 2 && row == 1 && col == 1 ? groundcache::Heights : groundcache::Missing);
    };
    c.secondaryRead = [&](int, long, long, int16_t* out) {
      memcpy(out, r.data(), codec::rawBytes);
      return true;
    };
    int16_t out[1];
    assert(!(c.heights(2, 256 + 3, 256 + 4, 1, 1, out) & groundcache::Coarser) && out[0] == r[3 * 256 + 4]);
    there = false;
    c.secondaryChanged();
    assert(c.heights(2, 256 + 3, 256 + 4, 1, 1, out) & groundcache::Nothing);
  }
  groundcache::removeTree(root);
}

int main(int argc, char** argv) {
  std::string folder = argc > 1 ? argv[1] : ".build/ground-checks";
  codecChecks(argc > 2 ? argv[2] : nullptr);
  cacheChecks(folder);
  printf("GroundChecks: the codec on every kind of ground and on damage, and the phone's cache of it\n");
  return 0;
}
