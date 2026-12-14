#pragma once
// The QR code on the Phone page: the pairing text (PhoneLink.h) as a picture the app's camera reads.
//
// One kind of code only, the one that text needs: version 5 (37 modules a side), error correction
// level M, the text as bytes. That holds 84 bytes; the pairing text is 74. Level M mends about a
// seventh of the code, enough for glare or a fingerprint on the glass.
//
// Written out here from ISO/IEC 18004 with no library, so the panel and the desktop checks share
// it. tests/QrChecks.cpp reads a code back module by module and holds it to a matrix that two
// separate readers have decoded.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace qr {
constexpr int size = 37;      // Modules a side.
constexpr int capacity = 84;  // Bytes of text it holds.
constexpr int quiet = 4;      // Light modules a reader needs on every side.

struct Code {
  uint64_t rows[size] = {};  // Bit x of rows[y] is the module at (x, y). Set is dark.
  uint8_t mask = 0;          // The mask it was written with, 0 to 7.
  bool dark(int x, int y) const { return rows[y] >> x & 1; }
};

namespace detail {
// Version 5 at level M: two blocks, each 43 bytes of text and 24 of correction.
constexpr int blocks = 2, blockData = 43, blockCheck = 24;
constexpr int dataBytes = blocks * blockData, allBytes = blocks * (blockData + blockCheck);

// The code's arithmetic: bytes as polynomials over two elements, modulo x^8 + x^4 + x^3 + x^2 + 1.
inline uint8_t multiply(uint8_t a, uint8_t b) {
  uint8_t product = 0;
  for (int bit = 7; bit >= 0; bit--) {
    product = uint8_t(product << 1 ^ (product >> 7) * 0x1D);
    if (b >> bit & 1) product ^= a;
  }
  return product;
}
// The correction bytes of one block: what is left of the block, as a polynomial, after dividing
// by (x - 1)(x - 2)(x - 4)... with one factor for each correction byte.
inline void correction(const uint8_t* data, int count, uint8_t* check) {
  uint8_t divisor[blockCheck + 1] = {1};  // Highest power first.
  uint8_t root = 1;
  for (int degree = 0; degree < blockCheck; degree++) {
    for (int k = degree + 1; k > 0; k--) divisor[k] ^= multiply(divisor[k - 1], root);
    root = multiply(root, 2);
  }
  memset(check, 0, blockCheck);
  for (int i = 0; i < count; i++) {
    uint8_t lead = data[i] ^ check[0];
    for (int k = 0; k + 1 < blockCheck; k++) check[k] = check[k + 1] ^ multiply(divisor[k + 1], lead);
    check[blockCheck - 1] = multiply(divisor[blockCheck], lead);
  }
}

// The modules, and which of them are the code's own furniture: those are never masked or written over.
struct Grid {
  uint64_t dark[size] = {}, fixed[size] = {};
  void place(int x, int y, bool on) {
    if (x < 0 || y < 0 || x >= size || y >= size) return;
    fixed[y] |= 1ull << x;
    dark[y] = on ? dark[y] | 1ull << x : dark[y] & ~(1ull << x);
  }
  bool isFixed(int x, int y) const { return fixed[y] >> x & 1; }
  bool isDark(int x, int y) const { return dark[y] >> x & 1; }
};
inline int ring(int dx, int dy) {
  dx = dx < 0 ? -dx : dx;
  dy = dy < 0 ? -dy : dy;
  return dx > dy ? dx : dy;
}
// The 15 bits that say the level and the mask: five of data, ten of their own correction.
inline unsigned formatBits(int mask) {
  unsigned data = unsigned(mask);  // Level M is 00, ahead of the mask's three bits.
  unsigned rest = data << 10;
  for (int bit = 14; bit >= 10; bit--)
    if (rest >> bit & 1) rest ^= 0x537u << (bit - 10);
  return (data << 10 | rest) ^ 0x5412;
}
// Written twice: around the top left corner, and split between the other two.
inline void placeFormat(Grid& g, int mask) {
  unsigned bits = formatBits(mask);
  // Not named `bit`: Arduino.h defines bit(b) as a macro, which made every one of these modules dark
  // on the panel and the code unreadable, while the desktop checks passed.
  auto formatBit = [bits](int i) { return bool(bits >> i & 1); };
  for (int i = 0; i < 6; i++) g.place(8, i, formatBit(i));
  g.place(8, 7, formatBit(6));
  g.place(8, 8, formatBit(7));
  g.place(7, 8, formatBit(8));
  for (int i = 9; i < 15; i++) g.place(14 - i, 8, formatBit(i));
  for (int i = 0; i < 8; i++) g.place(size - 1 - i, 8, formatBit(i));
  for (int i = 8; i < 15; i++) g.place(8, size - 15 + i, formatBit(i));
}
inline void placeFurniture(Grid& g) {
  // The three corner squares, each with a light border; the small square near the fourth corner.
  static const int corners[3][2] = {{3, 3}, {size - 4, 3}, {3, size - 4}};
  for (const int* c : corners)
    for (int dy = -4; dy <= 4; dy++)
      for (int dx = -4; dx <= 4; dx++) g.place(c[0] + dx, c[1] + dy, ring(dx, dy) != 2 && ring(dx, dy) != 4);
  for (int dy = -2; dy <= 2; dy++)
    for (int dx = -2; dx <= 2; dx++) g.place(size - 7 + dx, size - 7 + dy, ring(dx, dy) != 1);
  // The two dotted lines between the corner squares, and the one module that is always dark.
  for (int i = 8; i < size - 8; i++) {
    g.place(i, 6, !(i & 1));
    g.place(6, i, !(i & 1));
  }
  g.place(8, size - 8, true);
  placeFormat(g, 0);  // Keeps its places; the real bits follow the choice of mask.
}
// The bytes into the free modules, most significant bit first: two columns at a time from the
// right, up the first pair and down the next. The dotted column is not one of a pair.
inline void placeData(Grid& g, const uint8_t* bytes) {
  int n = 0;
  bool up = true;
  for (int right = size - 1; right > 0; right -= 2, up = !up) {
    if (right == 6) right--;
    for (int step = 0; step < size; step++) {
      int y = up ? size - 1 - step : step;
      for (int x = right; x > right - 2; x--) {
        if (g.isFixed(x, y)) continue;
        if (n < allBytes * 8 && (bytes[n >> 3] >> (7 - (n & 7)) & 1)) g.dark[y] |= 1ull << x;
        n++;
      }
    }
  }
}
// A mask turns some modules over so the code has no large blank areas and nothing that looks like
// a corner square. The reader turns them back. Eight are defined.
inline bool masked(int mask, int x, int y) {
  switch (mask) {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (x / 3 + y / 2) % 2 == 0;
    case 5: return x * y % 2 + x * y % 3 == 0;
    case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
    default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
  }
}
inline void applyMask(Grid& g, int mask) {
  for (int y = 0; y < size; y++)
    for (int x = 0; x < size; x++)
      if (!g.isFixed(x, y) && masked(mask, x, y)) g.dark[y] ^= 1ull << x;
}
// How hard a code is to read, by the standard's four counts. Lower is better.
inline int penalty(const Grid& g) {
  int total = 0, darkCount = 0;
  for (int line = 0; line < 2 * size; line++) {
    bool column = line >= size;
    int at = column ? line - size : line;
    auto module = [&](int i) { return column ? g.isDark(at, i) : g.isDark(i, at); };
    // Five or more alike in a row.
    int run = 1;
    for (int i = 1; i <= size; i++) {
      if (i < size && module(i) == module(i - 1)) {
        run++;
        continue;
      }
      if (run >= 5) total += run - 2;
      run = 1;
    }
    // What a corner square looks like along a line: dark, light, three dark, light, dark, with
    // four light before or after.
    for (int i = 0; i + 11 <= size; i++) {
      static const bool lead[11] = {1, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0};
      bool before = true, after = true;
      for (int k = 0; k < 11; k++) {
        if (module(i + k) != lead[k]) after = false;
        if (module(i + k) != lead[10 - k]) before = false;
      }
      total += 40 * (int(before) + int(after));
    }
  }
  for (int y = 0; y < size; y++)
    for (int x = 0; x < size; x++) {
      bool d = g.isDark(x, y);
      darkCount += d;
      // Two by two, all alike.
      if (x + 1 < size && y + 1 < size && g.isDark(x + 1, y) == d && g.isDark(x, y + 1) == d && g.isDark(x + 1, y + 1) == d) total += 3;
    }
  // Far from half dark: ten for each whole twentieth off.
  int off = darkCount * 2 - size * size;
  total += (off < 0 ? -off : off) * 10 / (size * size) * 10;
  return total;
}
}  // namespace detail

// Makes the code for `count` bytes of text. False when there are more than it holds. `mask` picks
// one of the eight masks for the checks; left out, the easiest to read is chosen.
inline bool encode(const void* text, size_t count, Code& out, int mask = -1) {
  using namespace detail;
  if (count > size_t(capacity) || mask > 7) return false;
  // The text's bytes behind what kind they are and how many, closed with four zero bits and
  // filled to the end with two bytes in turn.
  uint8_t data[dataBytes] = {};
  int bits = 0;
  auto put = [&](unsigned value, int width) {
    for (int bit = width - 1; bit >= 0; bit--, bits++)
      if (value >> bit & 1) data[bits >> 3] |= uint8_t(0x80 >> (bits & 7));
  };
  put(4, 4);  // Bytes.
  put(unsigned(count), 8);
  for (size_t i = 0; i < count; i++) put(static_cast<const uint8_t*>(text)[i], 8);
  put(0, dataBytes * 8 - bits < 4 ? dataBytes * 8 - bits : 4);
  for (int i = (bits + 7) / 8, turn = 0; i < dataBytes; i++, turn ^= 1) data[i] = turn ? 0x11 : 0xEC;
  // The two blocks byte about, then their correction bytes the same way.
  uint8_t all[allBytes];
  for (int b = 0; b < blocks; b++) {
    uint8_t check[blockCheck];
    correction(data + b * blockData, blockData, check);
    for (int i = 0; i < blockData; i++) all[i * blocks + b] = data[b * blockData + i];
    for (int i = 0; i < blockCheck; i++) all[dataBytes + i * blocks + b] = check[i];
  }
  Grid g;
  placeFurniture(g);
  placeData(g, all);
  if (mask < 0) {
    int least = -1;
    for (int m = 0; m < 8; m++) {
      applyMask(g, m);
      placeFormat(g, m);
      int p = penalty(g);
      if (least < 0 || p < least) {
        least = p;
        mask = m;
      }
      applyMask(g, m);  // Turned back: masking twice is not masking.
    }
  }
  applyMask(g, mask);
  placeFormat(g, mask);
  out.mask = uint8_t(mask);
  memcpy(out.rows, g.dark, sizeof(out.rows));
  return true;
}
}  // namespace qr
