#pragma once
// One chunk of the terrain store (256 by 256 heights, TerrainPack.h) made small for the phone, and
// back, with nothing lost. The panel packs the chunks the phone asks for (PhoneLink.h, ground); the
// app keeps them packed on the phone and unpacks each as its ground is drawn (app/src/main/cpp).
//
// A height is even metres with bit 0 set over water. The water bits go first, as runs; then each
// height (halved: its metres over 2) less what its neighbours already said it would be, coded so
// that the small differences that most of the ground leaves take a few bits. On real ground around
// Seattle (web/data/terrain.bin) it is about four times smaller than the store; flat ground and
// water take almost nothing. A chunk this cannot make smaller is kept as it is (Raw), so nothing
// is ever larger than the store's own 131,072 bytes and a header.
//
//   byte 0      method: Raw (0) or Coded (1)
//   Raw:        65,536 little-endian int16, as the store has them
//   Coded:      byte 1 flags (bit 0: some water), then bits, lowest first in each byte:
//               the water runs (when flagged), then the first height in 16 bits, then the rest
//
// The prediction is a fixed blend of six neighbours, all already decoded: west, north, north-west,
// north-east, two west and two north (weights fitted on the Seattle region by least squares and
// rounded to 64ths). How busy the ground is around a height picks one of nine sets of statistics,
// each its own adaptive Golomb-Rice code (as in JPEG-LS). Where the ground is flat all round, the
// length of the flat run is coded instead of each height: open water and level fields cost a few
// bits a row.
//
// The decoder trusts nothing it is given: it reads no byte past the end and fails, without
// writing past its output, on anything that is not a chunk this encoder could have made.
#include <stdint.h>
#include <string.h>

namespace terraincodec {
constexpr int side = 256;
constexpr int count = side * side;
constexpr size_t rawBytes = count * sizeof(int16_t);
constexpr size_t maxBytes = 1 + rawBytes;  // The most a packed chunk can take: Raw.
enum Method : uint8_t { Raw = 0, Coded = 1 };
enum Flag : uint8_t { SomeWater = 1 };

namespace detail {
constexpr int contexts = 9, runContext = contexts, interruptContext = contexts + 1, allContexts = contexts + 2;
constexpr int escapeQuotient = 32;  // A code this long gives the value in plain bits instead.
constexpr int reset = 64;           // Halve a context's counts at this many: it follows the ground as it changes.

struct Context {
  uint32_t a, n;  // Sum of the values coded, and how many.
  inline int k() const {
    int k = 0;
    while ((n << k) < a && k < 24) k++;
    return k;
  }
  inline void add(uint32_t v) {
    a += v;
    if (++n >= reset) a = (a + 1) >> 1, n >>= 1;
  }
};
inline void start(Context* c) {
  for (int i = 0; i < allContexts; i++) c[i] = {4, 1};
  c[runContext] = {32, 1};
}
// Which of the contexts: how much the neighbours already decoded differ.
inline int activity(int a, int b, int c, int d) {
  int s = (a > c ? a - c : c - a) + (b > c ? b - c : c - b) + (d > b ? d - b : b - d);
  return s == 0 ? 0 : s < 2 ? 1 : s < 4 ? 2 : s < 8 ? 3 : s < 16 ? 4 : s < 32 ? 5 : s < 64 ? 6 : s < 128 ? 7 : 8;
}
inline uint32_t zigzag(int32_t v) { return v >= 0 ? uint32_t(v) << 1 : (uint32_t(-v) << 1) - 1; }
inline int32_t unzigzag(uint32_t u) { return (u & 1) ? -int32_t((u + 1) >> 1) : int32_t(u >> 1); }

struct Writer {
  uint8_t* out;
  size_t capacity, at = 0;
  uint64_t bits = 0;
  int held = 0;
  bool full = false;
  inline void put(uint32_t v, int n) {  // n <= 32
    bits |= uint64_t(v) << held;
    held += n;
    while (held >= 8) {
      if (at < capacity) out[at++] = uint8_t(bits);
      else full = true;
      bits >>= 8;
      held -= 8;
    }
  }
  inline void ones(int n) {
    while (n > 24) put(0xffffff, 24), n -= 24;
    put((1u << n) - 1, n);
  }
  inline void rice(uint32_t v, int k) {
    uint32_t q = v >> k;
    if (q < uint32_t(escapeQuotient)) {
      ones(int(q));
      put(0, 1);
      if (k) put(v & ((1u << k) - 1), k);
    } else {
      ones(escapeQuotient);
      put(v, 24);
    }
  }
  inline size_t finish() {
    if (held) put(0, 8 - held);
    return full ? 0 : at;
  }
};
struct Reader {
  const uint8_t* in;
  size_t size, at = 0;
  uint64_t bits = 0;
  int held = 0;
  bool bad = false;
  inline void fill() {
    while (held <= 56 && at < size) {
      bits |= uint64_t(in[at++]) << held;
      held += 8;
    }
  }
  inline uint32_t get(int n) {
    if (held < n) fill();
    if (held < n) {
      bad = true;
      return 0;
    }
    uint32_t v = uint32_t(bits & ((uint64_t(1) << n) - 1));
    bits >>= n;
    held -= n;
    return v;
  }
  inline uint32_t rice(int k) {
    uint32_t q = 0;
    for (;;) {
      if (held < 1) fill();
      if (held < 1) {
        bad = true;
        return 0;
      }
      // The ones at the bottom of what is held, counted at once.
      // No more ones than an escape has: the bits after an escape's ones are its value's.
      uint64_t inverse = ~bits;
      int run = inverse ? __builtin_ctzll(inverse) : 64;
      if (run > held) run = held;
      if (run > escapeQuotient - int(q)) run = escapeQuotient - int(q);
      q += uint32_t(run);
      bits >>= run;
      held -= run;
      if (q == uint32_t(escapeQuotient)) return get(24);
      if (held) break;
    }
    bits >>= 1;  // The zero that ends the ones.
    held -= 1;
    return k ? (q << k) | get(k) : q;
  }
};

// The six neighbours of (y, x), all before it in reading order. Off the chunk, the nearest that is on it.
struct Around {
  int a, b, c, d, aa, bb;
};
inline Around around(const int16_t* h, int y, int x) {
  const int16_t* row = h + y * side;
  const int16_t* up = row - side;
  Around n;
  n.a = row[x - 1];
  n.b = up[x];
  n.c = up[x - 1];
  n.d = x + 1 < side ? up[x + 1] : n.b;
  n.aa = x >= 2 ? row[x - 2] : n.a;
  n.bb = y >= 2 ? up[x - side] : n.b;
  return n;
}
inline int predict(const Around& n) {
  int p = (70 * n.a + 27 * n.b - 19 * n.c + 12 * n.d - 18 * n.aa - 8 * n.bb + 32) >> 6;
  // Never past the neighbours' own range by much: a cliff does not throw the guess off the scale.
  int lo = n.a < n.b ? n.a : n.b, hi = n.a < n.b ? n.b : n.a;
  if (n.d < lo) lo = n.d;
  if (n.d > hi) hi = n.d;
  int slack = hi - lo + 2;
  if (p < lo - slack) p = lo - slack;
  if (p > hi + slack) p = hi + slack;
  return p;
}
}  // namespace detail

// Packs `heights` (count of them) into `out`, which must have room for maxBytes. Returns its length.
// `half` is room for count int16 of the caller's (on the panel, PSRAM: not the stack).
inline size_t encode(const int16_t* heights, uint8_t* out, int16_t* half) {
  using namespace detail;
  // Halved heights: the store's metres over 2, with the water bit taken off. Arithmetic shift.
  bool water = false;
  for (int i = 0; i < count; i++) {
    half[i] = int16_t(heights[i] >> 1);
    water |= heights[i] & 1;
  }
  out[0] = Coded;
  out[1] = water ? SomeWater : 0;
  Writer w{out + 2, maxBytes - 2};
  if (water) {
    // Runs, land first, each coded by an adaptive Rice code of its own.
    Context runs{256, 1};
    int i = 0, wet = 0;
    while (i < count) {
      int start = i;
      while (i < count && (heights[i] & 1) == wet) i++;
      uint32_t length = uint32_t(i - start);
      w.rice(length, runs.k());
      runs.add(length);
      wet ^= 1;
    }
  }
  Context ctx[allContexts];
  start(ctx);
  w.put(uint16_t(half[0]), 16);
  for (int y = 0; y < side; y++) {
    const int16_t* row = half + y * side;
    for (int x = y ? 0 : 1; x < side;) {
      int p, c;
      if (y == 0) {
        p = row[x - 1];
        c = 1;
      } else if (x == 0) {
        p = row[x - side];
        c = 1;
      } else {
        Around n = around(half, y, x);
        if (n.a == n.b && n.b == n.c && n.c == n.d) {
          // Flat all round: how many more heights in this row are the same.
          int length = 0;
          while (x + length < side && row[x + length] == n.a) length++;
          w.rice(uint32_t(length), ctx[runContext].k());
          ctx[runContext].add(uint32_t(length));
          x += length;
          if (x >= side) break;
          // The height that ended it, which differs from the run's.
          int e = row[x] - n.a;
          uint32_t u = zigzag(e > 0 ? e - 1 : e);
          w.rice(u, ctx[interruptContext].k());
          ctx[interruptContext].add(u);
          x++;
          continue;
        }
        p = predict(n);
        c = activity(n.a, n.b, n.c, n.d);
      }
      uint32_t u = zigzag(row[x] - p);
      w.rice(u, ctx[c].k());
      ctx[c].add(u);
      x++;
    }
    // No smaller than it is already: no use coding the rest, it is kept as it is.
    if (w.full || w.at + 2 >= rawBytes) break;
  }
  size_t n = w.full ? 0 : w.finish();
  if (!n || n + 2 >= rawBytes) {
    out[0] = Raw;
    memcpy(out + 1, heights, rawBytes);  // Little-endian, as everything this runs on.
    return 1 + rawBytes;
  }
  return n + 2;
}

// Unpacks `size` bytes into `heights` (count of them). False when they are not a packed chunk.
// `half` is room for count int16 of the caller's.
inline bool decode(const uint8_t* in, size_t size, int16_t* heights, int16_t* half) {
  using namespace detail;
  if (size < 1) return false;
  if (in[0] == Raw) {
    if (size != 1 + rawBytes) return false;
    memcpy(heights, in + 1, rawBytes);
    return true;
  }
  if (in[0] != Coded || size < 4 || (in[1] & ~uint8_t(SomeWater))) return false;
  Reader r{in + 2, size - 2};
  // The water bits first, into bit 0 of each height; the halved heights are then put above them.
  if (in[1] & SomeWater) {
    Context runs{256, 1};
    int i = 0, wet = 0;
    while (i < count) {
      uint32_t length = r.rice(runs.k());
      if (r.bad || length > uint32_t(count - i)) return false;
      runs.add(length);
      for (uint32_t k = 0; k < length; k++) heights[i++] = int16_t(wet);
      wet ^= 1;
    }
  } else
    memset(heights, 0, rawBytes);
  // Decoded heights, halved, as the encoder saw them; then merged with the water bits.
  Context ctx[allContexts];
  start(ctx);
  half[0] = int16_t(r.get(16));
  if (half[0] < -16384 || half[0] > 16383) return false;  // Not a halved height.
  for (int y = 0; y < side; y++) {
    int16_t* row = half + y * side;
    for (int x = y ? 0 : 1; x < side;) {
      int p, c;
      if (y == 0) {
        p = row[x - 1];
        c = 1;
      } else if (x == 0) {
        p = row[x - side];
        c = 1;
      } else {
        Around n = around(half, y, x);
        if (n.a == n.b && n.b == n.c && n.c == n.d) {
          uint32_t length = r.rice(ctx[runContext].k());
          if (r.bad || length > uint32_t(side - x)) return false;
          ctx[runContext].add(length);
          for (uint32_t k = 0; k < length; k++) row[x++] = int16_t(n.a);
          if (x >= side) break;
          uint32_t u = r.rice(ctx[interruptContext].k());
          if (r.bad) return false;
          ctx[interruptContext].add(u);
          int e = unzigzag(u);
          int v = n.a + (e >= 0 ? e + 1 : e);
          if (v < -16384 || v > 16383) return false;
          row[x++] = int16_t(v);
          continue;
        }
        p = predict(n);
        c = activity(n.a, n.b, n.c, n.d);
      }
      uint32_t u = r.rice(ctx[c].k());
      if (r.bad) return false;
      ctx[c].add(u);
      int v = p + unzigzag(u);
      if (v < -16384 || v > 16383) return false;
      row[x++] = int16_t(v);
    }
  }
  // Every byte used, and what is left of the last only the zeros the encoder filled it with.
  if (r.bad || r.at != r.size || r.held >= 8 || r.bits) return false;
  for (int i = 0; i < count; i++) heights[i] = int16_t(uint16_t(half[i]) << 1 | (heights[i] & 1));
  return true;
}
}  // namespace terraincodec
