// The Phone page's QR code (firmware/panel/QrCode.h), checked three ways with no other software:
// a known text makes the matrix that zxing-cpp and OpenCV both decoded when it was written (and
// that python-qrcode makes for the same mask); any text reads back out of its code module by
// module, as a reader would take it, with every correction byte agreeing; and a text too long is
// refused.
//
//   QrChecks                  check
//   QrChecks <file.pgm>       check, and write the known code as a picture to try with a reader
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
// Arduino.h defines bit(b) as a macro. With a helper of that name the panel drew every format module
// dark and no reader could decode its code, while these checks passed: so they run with it defined.
#define bit(b) (1UL << (b))
#include "../firmware/panel/QrCode.h"

static const char knownText[] = "TH1:TH-Panel-C0DE;abcdefghjkmnpqrs;00112233445566778899aabbccddeeff;7AC0DE";
static const int knownMask = 2;
static const char* const known[qr::size] = {
    "#######...#..#..#....####...#.#######",
    "#.....#..##....#.##.#.#.#.##..#.....#",
    "#.###.#.#.#.#.#......###......#.###.#",
    "#.###.#.###..###.##.#.#.#.##..#.###.#",
    "#.###.#.#.#.#....#.##..#...##.#.###.#",
    "#.....#.###.#.####......##.#..#.....#",
    "#######.#.#.#.#.#.#.#.#.#.#.#.#######",
    "........#...#.######.###...#.........",
    "#.#####..#.....##.......####..#####..",
    "##.###.#.#..#.##.##.#.##....##.....#.",
    ".#..#########.######.#..#.###.####..#",
    "###.....###..#.#...###.#..##.###.#..#",
    "##....#..##.#.#######.#.##.####.#.#..",
    "##..#...#.#...#....###.#..#....#.#.#.",
    "#.#####.####..##..#.#.#..#.##.......#",
    ".....#.#.#.#..#......##...#...#..#..#",
    "#...####.##....#..#..##.####..###.###",
    "...##..#...##..##......#.#..##......#",
    "..###.##.#.#......#.#....#.###.##..##",
    "..##.#.###...##.#.#.##....##...#.#..#",
    "#..#..######.##.###.#.#.####.###..###",
    "###.#...##.####..#.###.#...##..#.###.",
    "..##.##..#..#..#.#...#..##.##..#.##.#",
    ".#####.#.#.#.#...##..##...###.###..#.",
    "#.#.#.#....##.###....##.###...###...#",
    "####...#.#.#.###..#.#..#....##.....##",
    "#.##..#.####.####.#........####.#..##",
    "#..###.#.###.###..#.###...##.###.#...",
    "#.#.######..#..####.#.#.###.#####.#..",
    "........#.##..#....###.#...##...#..#.",
    "#######.......###.#.......#.#.#.##..#",
    "#.....#.#...#..#...######..##...#..#.",
    "#.###.#.#..#..##..##....##########..#",
    "#.###.#.##.##..##...#.##...#.##.#...#",
    "#.###.#.#.#.......#..##.##..#....####",
    "#.....#..#.#.#..#....##.....#....#..#",
    "#######.##...##.###...#.####.##.#.###",
};

// ---- A reader, written apart from the encoder ---------------------------------------------------
constexpr int N = qr::size;
// The modules that are not data: the corner squares with their borders and the format bits beside
// them, the two dotted lines, and the small square.
static bool furniture(int x, int y) {
  return (x < 9 && y < 9) || (x >= N - 8 && y < 9) || (x < 9 && y >= N - 8) || x == 6 || y == 6 || (x >= 28 && x <= 32 && y >= 28 && y <= 32);
}
static bool maskAt(int mask, int x, int y) {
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
// The format words the standard lists for level M, one for each mask.
static const unsigned formatWords[8] = {0x5412, 0x5125, 0x5E7C, 0x5B4B, 0x45F9, 0x40CE, 0x4F97, 0x4AA0};
// Powers of two in the code's arithmetic, and their logarithms.
static uint8_t power[255], logOf[256];
static void buildField() {
  unsigned v = 1;
  for (int i = 0; i < 255; i++) {
    power[i] = uint8_t(v);
    logOf[v] = uint8_t(i);
    v <<= 1;
    if (v & 0x100) v ^= 0x11D;
  }
}
static uint8_t times(uint8_t a, uint8_t b) {
  return a && b ? power[(logOf[a] + logOf[b]) % 255] : 0;
}
// Reads the text out of a code. False, with why, when anything in it is not as the standard has it.
static bool readBack(const qr::Code& c, std::string& text, int& mask, std::string& why) {
  // Both copies of the format bits, and they name a mask at level M.
  unsigned first = 0, second = 0;
  for (int i = 0; i < 15; i++) {
    int x1 = i < 8 ? 8 : i == 8 ? 7 : 14 - i, y1 = i < 6 ? i : i == 6 ? 7 : 8;
    int x2 = i < 8 ? N - 1 - i : 8, y2 = i < 8 ? 8 : N - 15 + i;
    first |= unsigned(c.dark(x1, y1)) << i;
    second |= unsigned(c.dark(x2, y2)) << i;
  }
  mask = -1;
  for (int m = 0; m < 8; m++)
    if (first == formatWords[m]) mask = m;
  if (mask < 0 || second != first) return why = "format bits", false;
  // The furniture: the corner squares (dark, a light ring, a dark ring) in their light borders,
  // the small square, and the two dotted lines.
  for (int y = 0; y < N; y++)
    for (int x = 0; x < N; x++) {
      bool corner = (x < 8 || x >= N - 8) && (y < 8 || y >= N - 8) && !(x >= N - 8 && y >= N - 8);
      bool want;
      if (corner) {
        int dx = abs(x - (x < 8 ? 3 : N - 4)), dy = abs(y - (y < 8 ? 3 : N - 4)), ring = dx > dy ? dx : dy;
        want = ring != 2 && ring != 4;
      } else if (x >= 28 && x <= 32 && y >= 28 && y <= 32) {
        int dx = abs(x - 30), dy = abs(y - 30);
        want = (dx > dy ? dx : dy) != 1;
      } else if (x == 6 || y == 6) {
        want = !((x + y) & 1);
      } else
        continue;
      if (c.dark(x, y) != want) return why = "furniture at " + std::to_string(x) + "," + std::to_string(y), false;
    }
  if (!c.dark(8, N - 8)) return why = "the dark module", false;
  // The data, unmasked, in the order it is laid.
  uint8_t all[134] = {};
  int n = 0;
  bool up = true;
  for (int right = N - 1; right > 0; right -= 2, up = !up) {
    if (right == 6) right--;
    for (int step = 0; step < N; step++) {
      int y = up ? N - 1 - step : step;
      for (int x = right; x > right - 2; x--) {
        if (furniture(x, y)) continue;
        bool bit = c.dark(x, y) != maskAt(mask, x, y);
        if (n < 134 * 8 && bit) all[n >> 3] |= uint8_t(0x80 >> (n & 7));
        if (n >= 134 * 8 && bit) return why = "the spare bits after the last byte", false;
        n++;
      }
    }
  }
  if (n != 134 * 8 + 7) return why = "module count", false;
  // Two blocks, byte about. A block with no errors is a polynomial that is zero at each of the
  // 24 powers of two the correction was built on.
  uint8_t data[86];
  for (int b = 0; b < 2; b++) {
    uint8_t block[67];
    for (int i = 0; i < 43; i++) data[b * 43 + i] = block[i] = all[2 * i + b];
    for (int i = 0; i < 24; i++) block[43 + i] = all[86 + 2 * i + b];
    for (int root = 0; root < 24; root++) {
      uint8_t value = 0;
      for (uint8_t byte : block) value = times(value, power[root]) ^ byte;
      if (value) return why = "correction bytes", false;
    }
  }
  if (data[0] >> 4 != 4) return why = "not bytes", false;
  int count = (data[0] & 15) << 4 | data[1] >> 4;
  if (count > qr::capacity) return why = "count", false;
  text.clear();
  for (int i = 0; i < count; i++) text += char((data[1 + i] & 15) << 4 | data[2 + i] >> 4);
  // After the text: four zero bits, then 0xEC and 0x11 in turn to the end.
  if (count < qr::capacity && (data[1 + count] & 15)) return why = "terminator", false;
  for (int i = count + 2, turn = 0; i < 86; i++, turn ^= 1)
    if (data[i] != (turn ? 0x11 : 0xEC)) return why = "padding", false;
  return true;
}

static int failures = 0;
static void fail(const char* what, const std::string& detail) {
  printf("FAIL %s: %s\n", what, detail.c_str());
  failures++;
}

int main(int argc, char** argv) {
  buildField();
  // The known text makes the known matrix, with the mask the scoring picks.
  qr::Code code;
  assert(qr::encode(knownText, strlen(knownText), code));
  if (code.mask != knownMask) fail("known code", "mask " + std::to_string(code.mask) + ", was " + std::to_string(knownMask));
  for (int y = 0; y < N; y++)
    for (int x = 0; x < N; x++)
      if (code.dark(x, y) != (known[y][x] == '#')) {
        fail("known code", "module " + std::to_string(x) + "," + std::to_string(y) + " differs");
        y = N;
        break;
      }
  // The format words are the standard's own table.
  for (int m = 0; m < 8; m++)
    if (qr::detail::formatBits(m) != formatWords[m]) fail("format bits", "mask " + std::to_string(m));

  // Texts of every length read back, under the chosen mask and under each of the eight.
  uint32_t seed = 0x7AE5C0DE;
  auto random = [&] {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
  };
  int read = 0;
  for (int length = 0; length <= qr::capacity; length++)
    for (int mask = -1; mask < 8; mask++) {
      std::string text(size_t(length), ' ');
      for (char& ch : text) ch = char(random() >> 24);  // Any byte: the code holds bytes, not letters.
      if (length == 74 && mask < 0) text = knownText;
      qr::Code c;
      if (!qr::encode(text.data(), text.size(), c, mask)) {
        fail("encode", "length " + std::to_string(length) + " refused");
        continue;
      }
      std::string back, why;
      int found;
      if (!readBack(c, back, found, why))
        fail("read back", "length " + std::to_string(length) + " mask " + std::to_string(mask) + ": " + why);
      else if (back != text || (mask >= 0 && found != mask) || found != c.mask)
        fail("read back", "length " + std::to_string(length) + " mask " + std::to_string(mask) + ": another text or mask");
      else
        read++;
      // The mask chosen is the one that scores least.
      if (mask < 0) {
        int least = -1, best = 0;
        for (int m = 0; m < 8; m++) {
          qr::Code one;
          qr::encode(text.data(), text.size(), one, m);
          qr::detail::Grid g;
          memcpy(g.dark, one.rows, sizeof(g.dark));
          int p = qr::detail::penalty(g);
          if (least < 0 || p < least) least = p, best = m;
        }
        if (best != c.mask) fail("mask choice", "length " + std::to_string(length));
      }
    }
  // One byte too many is refused, and so is a mask there is not.
  char tooLong[qr::capacity + 1] = {};
  qr::Code none;
  if (qr::encode(tooLong, sizeof(tooLong), none) || qr::encode("a", 1, none, 8)) fail("limits", "accepted");

  if (argc > 1) {
    // The known code, 8 pixels a module with its quiet border, as a plain grey picture.
    constexpr int px = 8, side = (N + 2 * qr::quiet) * px;
    FILE* f = fopen(argv[1], "wb");
    assert(f);
    fprintf(f, "P5\n%d %d\n255\n", side, side);
    for (int y = 0; y < side; y++)
      for (int x = 0; x < side; x++) {
        int mx = x / px - qr::quiet, my = y / px - qr::quiet;
        fputc(mx >= 0 && my >= 0 && mx < N && my < N && code.dark(mx, my) ? 0 : 255, f);
      }
    fclose(f);
  }
  if (failures) return 1;
  printf("QrChecks: the known code is unchanged, and %d codes read back\n", read);
  return 0;
}
