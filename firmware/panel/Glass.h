#pragma once
// Anti-aliased drawing straight into the RGB565 frame buffer. Every primitive clips to
// the current clip rectangle, which never extends past the frame. No Arduino dependency,
// so the desktop checks render the same screens.
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "GlassFonts.h"

namespace glass {
constexpr int W = 800, H = 480;
constexpr unsigned opaque = 32;  // Alpha runs 0..32.
inline uint16_t* frame = nullptr;
inline int clipL = 0, clipT = 0, clipR = W, clipB = H;  // Right and bottom are exclusive.

// True when any of the rows top..bottom-1 can be drawn. Lets a screen skip a whole section.
inline bool rowsVisible(int top, int bottom) {
  return top < clipB && bottom > clipT;
}
// Narrows the clip rectangle for a scope.
struct Clip {
  int l, t, r, b;
  Clip(int x, int y, int w, int h) : l(clipL), t(clipT), r(clipR), b(clipB) {
    clipL = x > l ? x : l;
    clipT = y > t ? y : t;
    clipR = x + w < r ? x + w : r;
    clipB = y + h < b ? y + h : b;
  }
  ~Clip() {
    clipL = l;
    clipT = t;
    clipR = r;
    clipB = b;
  }
};

typedef uint32_t __attribute__((may_alias)) PixelPair;  // Two pixels stored as one word.
constexpr uint16_t rgb(uint32_t hex) {
  return uint16_t(((hex >> 8) & 0xf800) | ((hex >> 5) & 0x07e0) | ((hex >> 3) & 0x1f));
}
// Blends all three channels in one multiply. Each is rounded to nearest: truncating would
// move only green at the faintest alphas, since green has the extra bit, and tint faint lines.
inline uint16_t mix(uint16_t under, uint16_t over, unsigned a) {
  uint32_t u = (under | uint32_t(under) << 16) & 0x07e0f81f;
  uint32_t o = (over | uint32_t(over) << 16) & 0x07e0f81f;
  u = (u + (((o - u) * a + 0x02008010) >> 5)) & 0x07e0f81f;
  return uint16_t(u | u >> 16);
}
inline unsigned cover(float coverage, unsigned a) {
  return coverage <= 0 ? 0 : coverage >= 1 ? a : unsigned(coverage * a + .5f);
}
inline void plot(int x, int y, uint16_t c, unsigned a) {
  if (!a || x < clipL || x >= clipR || y < clipT || y >= clipB) return;
  uint16_t* p = frame + y * W + x;
  *p = a >= opaque ? c : mix(*p, c, a);
}
inline void span(int x0, int x1, int y, uint16_t c, unsigned a = opaque) {
  if (!a || y < clipT || y >= clipB) return;
  if (x0 < clipL) x0 = clipL;
  if (x1 > clipR) x1 = clipR;
  uint16_t* p = frame + y * W + x0;
  int n = x1 - x0;
  if (n <= 0) return;
  if (a < opaque) {
    for (; n--; p++) *p = mix(*p, c, a);
    return;
  }
  if (uintptr_t(p) & 2) {  // Reach a word boundary, then two pixels per store.
    *p++ = c;
    n--;
  }
  PixelPair both = c | uint32_t(c) << 16;
  PixelPair* pair = reinterpret_cast<PixelPair*>(p);
  for (; n >= 2; n -= 2) *pair++ = both;
  if (n) *reinterpret_cast<uint16_t*>(pair) = c;
}
inline void fill(int x, int y, int w, int h, uint16_t c, unsigned a = opaque) {
  for (int j = 0; j < h; j++) span(x, x + w, y + j, c, a);
}
// Dims a rectangle to a quarter of what is there over three quarters of `c`: a blend at 24 of
// 32, done with a shift and an add on two pixels a store. A blend proper of the whole screen
// costs the panel about 25 ms; this costs about 2.
inline void veil(int x, int y, int w, int h, uint16_t c) {
  int x0 = x < clipL ? clipL : x, x1 = x + w > clipR ? clipR : x + w;
  int y0 = y < clipT ? clipT : y, y1 = y + h > clipB ? clipB : y + h;
  if (x1 <= x0) return;
  uint16_t add = mix(0, c, 24);
  PixelPair both = add | uint32_t(add) << 16;
  for (int j = y0; j < y1; j++) {
    uint16_t* p = frame + j * W + x0;
    int n = x1 - x0;
    if (uintptr_t(p) & 2) {
      *p = uint16_t(((*p >> 2) & 0x39e7) + add);
      p++;
      n--;
    }
    PixelPair* pair = reinterpret_cast<PixelPair*>(p);
    for (; n >= 2; n -= 2, pair++) *pair = ((*pair >> 2) & 0x39e739e7) + both;
    if (n) {
      p = reinterpret_cast<uint16_t*>(pair);
      *p = uint16_t(((*p >> 2) & 0x39e7) + add);
    }
  }
}
// A square plate. stroke > 0 draws only its edge, that wide, inside it.
inline void box(int x, int y, int w, int h, uint16_t c, unsigned a = opaque, int stroke = 0) {
  if (w <= 0 || h <= 0) return;
  if (!stroke || stroke * 2 >= h || stroke * 2 >= w) {
    fill(x, y, w, h, c, a);
    return;
  }
  fill(x, y, w, stroke, c, a);
  fill(x, y + h - stroke, w, stroke, c, a);
  fill(x, y + stroke, stroke, h - 2 * stroke, c, a);
  fill(x + w - stroke, y + stroke, stroke, h - 2 * stroke, c, a);
}
// Rounded rectangle. stroke > 0 draws only an outline of that width.
inline void rounded(int x, int y, int w, int h, int r, uint16_t c, unsigned a = opaque, int stroke = 0) {
  if (w <= 0 || h <= 0) return;
  if (r * 2 > h) r = h / 2;
  if (r * 2 > w) r = w / 2;
  for (int j = 0; j < h; j++) {
    int yy = y + j;
    if (yy < clipT || yy >= clipB) continue;
    int depth = j < r ? r - j : j >= h - r ? j - (h - r) + 1 : 0;
    bool edge = stroke && (j < stroke || j >= h - stroke);
    if (depth) {
      float fy = depth - .5f;
      for (int i = 0; i < r; i++) {
        float fx = r - i - .5f, d = sqrtf(fx * fx + fy * fy);
        float outer = r - d + .5f;
        if (outer <= 0) continue;
        if (outer > 1) outer = 1;
        if (stroke) {
          float inner = r - stroke - d + .5f;
          outer -= inner <= 0 ? 0 : inner >= 1 ? 1 : inner;
        }
        unsigned aa = cover(outer, a);
        plot(x + i, yy, c, aa);
        plot(x + w - 1 - i, yy, c, aa);
      }
    }
    if (!stroke || edge)
      span(x + (depth ? r : 0), x + w - (depth ? r : 0), yy, c, a);
    else if (!depth) {
      span(x, x + stroke, yy, c, a);
      span(x + w - stroke, x + w, yy, c, a);
    }
  }
}
// One-pixel anti-aliased line. alphaAt(x, y) returns 0..32 for each pixel.
template <class F>
inline void lineWith(float x0, float y0, float x1, float y1, uint16_t c, F alphaAt) {
  // Cut to two pixels outside the clip rectangle: one for the second pixel of each pair, and
  // one because the ends reach half a step past the line. Most lines of a frame drawn in bands
  // are wholly outside the band, and most of the rest wholly inside: neither needs dividing.
  float cl = clipL - 2, cr = clipR + 1, ct = clipT - 2, cb = clipB + 1;
  if ((x0 < cl && x1 < cl) || (x0 > cr && x1 > cr) || (y0 < ct && y1 < ct) || (y0 > cb && y1 > cb)) return;
  float t0 = 0, t1 = 1, dx = x1 - x0, dy = y1 - y0;
  if (!(x0 >= cl && x0 <= cr && x1 >= cl && x1 <= cr && y0 >= ct && y0 <= cb && y1 >= ct && y1 <= cb)) {
    // Liang-Barsky.
    float p[4] = {-dx, dx, -dy, dy};
    float q[4] = {x0 - cl, cr - x0, y0 - ct, cb - y0};
    for (int i = 0; i < 4; i++) {
      if (p[i] == 0) {
        if (q[i] < 0) return;
      } else {
        float t = q[i] / p[i];
        if (p[i] < 0) {
          if (t > t1) return;
          if (t > t0) t0 = t;
        } else {
          if (t < t0) return;
          if (t < t1) t1 = t;
        }
      }
    }
  }
  // Step along the longer axis (u). The other (v) is taken from the unclipped line, so a
  // pixel comes out the same wherever the clip rectangle cuts the line.
  bool steep = fabsf(dy) > fabsf(dx);
  float u0 = steep ? y0 : x0, v0 = steep ? x0 : y0, du = steep ? dy : dx, dv = steep ? dx : dy;
  float slope = fabsf(du) < 1e-4f ? 0 : dv / du;
  float from = u0 + t0 * du, to = u0 + t1 * du;
  if (from > to) {
    float s = from;
    from = to;
    to = s;
  }
  int first = int(ceilf(from - .5f)), last = int(floorf(to + .5f));
  if (first > last) return;
  // The other coordinate in 1/65536 of a pixel, stepped in whole numbers: the map draws a
  // thousand of these a frame, and floating point for every pixel cost several times this.
  // Stepped from an anchor the clip does not move, the whole number along the line nearest the
  // middle of the screen, so a pixel still comes out the same wherever the clip cuts the line,
  // and the steps' rounding has at most a screen to add up over. The fraction, in 256ths, is
  // the share of the second pixel of each pair.
  float low = du < 0 ? u0 + du : u0, high = du < 0 ? u0 : u0 + du, middle = steep ? H / 2 : W / 2;
  float nearest = middle < low ? low : middle > high ? high : middle;
  int origin = int(nearest + (nearest < 0 ? -.5f : .5f));
  float there = v0 + slope * (origin - u0);
  if (!(fabsf(there) < 16000)) return;  // Nowhere near the screen: nothing of it can be inside the clip.
  int32_t step = int32_t(slope * 65536 + (slope < 0 ? -.5f : .5f));
  int32_t v = int32_t(there * 65536 + (there < 0 ? -.5f : .5f)) + step * (first - origin);
  auto share = [](unsigned part, unsigned a) { return (part * a + 128) >> 8; };
  for (int u = first; u <= last; u++, v += step) {
    int vi = v >> 16;
    unsigned f = (v >> 8) & 255;
    if (steep) {
      plot(vi, u, c, share(256 - f, alphaAt(vi, u)));
      plot(vi + 1, u, c, share(f, alphaAt(vi + 1, u)));
    } else {
      plot(u, vi, c, share(256 - f, alphaAt(u, vi)));
      plot(u, vi + 1, c, share(f, alphaAt(u, vi + 1)));
    }
  }
}
inline void line(float x0, float y0, float x1, float y1, uint16_t c, unsigned a = opaque) {
  lineWith(x0, y0, x1, y1, c, [a](int, int) { return a; });
}
// Thick line with round ends. Each row visits only the pixels the line can reach on it: a long
// slanted stroke costs its length, not the box around it.
inline void stroke(float x0, float y0, float x1, float y1, float halfWidth, uint16_t c, unsigned a = opaque) {
  float pad = halfWidth + 1;
  int l = int(floorf(fminf(x0, x1) - pad)), r = int(ceilf(fmaxf(x0, x1) + pad));
  int t = int(floorf(fminf(y0, y1) - pad)), b = int(ceilf(fmaxf(y0, y1) + pad));
  if (l < clipL) l = clipL;
  if (t < clipT) t = clipT;
  if (r > clipR - 1) r = clipR - 1;
  if (b > clipB - 1) b = clipB - 1;
  float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
  bool slanted = fabsf(dy) > .01f;
  float perRow = slanted ? 1 / dy : 0, inverse = len2 > 0 ? 1 / len2 : 0;
  for (int y = t; y <= b; y++) {
    int from = l, to = r;
    if (slanted) {
      // The part of the line within `pad` rows of this one: a pixel it colours is within `pad`
      // of that part, across as well as down.
      float ta = (y - pad - y0) * perRow, tb = (y + pad - y0) * perRow;
      if (ta > tb) {
        float s = ta;
        ta = tb;
        tb = s;
      }
      if (ta < 0) ta = 0;
      if (tb > 1) tb = 1;
      if (ta > tb) continue;
      float xa = x0 + ta * dx, xb = x0 + tb * dx;
      if (xa > xb) {
        float s = xa;
        xa = xb;
        xb = s;
      }
      int first = int(floorf(xa - pad)), last = int(ceilf(xb + pad));
      if (first > from) from = first;
      if (last < to) to = last;
    }
    uint16_t* row = frame + y * W;
    float py = y - y0;
    for (int x = from; x <= to; x++) {
      float px = x - x0;
      float u = (px * dx + py * dy) * inverse;
      u = u < 0 ? 0 : u > 1 ? 1 : u;
      float ex = px - u * dx, ey = py - u * dy;
      unsigned aa = cover(halfWidth - sqrtf(ex * ex + ey * ey) + .5f, a);
      if (aa) row[x] = aa >= opaque ? c : mix(row[x], c, aa);
    }
  }
}
// Filled disc, or a ring when halfWidth > 0.
inline void circle(float cx, float cy, float radius, uint16_t c, unsigned a = opaque, float halfWidth = 0) {
  float pad = radius + halfWidth + 1;
  int l = int(floorf(cx - pad)), r = int(ceilf(cx + pad)), t = int(floorf(cy - pad)), b = int(ceilf(cy + pad));
  if (l < clipL) l = clipL;
  if (t < clipT) t = clipT;
  if (r > clipR - 1) r = clipR - 1;
  if (b > clipB - 1) b = clipB - 1;
  // Nothing is coloured beyond `outer` of the centre, and a ring colours nothing within `inner`:
  // each row visits what lies between, with a pixel to spare.
  float outer = radius + (halfWidth > 0 ? halfWidth : 0) + .5f, inner = halfWidth > 0 ? radius - halfWidth - .5f : 0;
  for (int y = t; y <= b; y++) {
    float down = y - cy, reach2 = outer * outer - down * down;
    if (reach2 <= 0) continue;
    float reach = sqrtf(reach2);
    int from = int(floorf(cx - reach)) - 1, to = int(ceilf(cx + reach)) + 1;
    if (from < l) from = l;
    if (to > r) to = r;
    int holeFrom = to + 1, holeTo = to;
    if (inner > 2 && fabsf(down) < inner) {
      float hole = sqrtf(inner * inner - down * down) - 1;
      if (hole > 1) {
        holeFrom = int(ceilf(cx - hole));
        holeTo = int(floorf(cx + hole));
      }
    }
    uint16_t* row = frame + y * W;
    for (int x = from; x <= to; x++) {
      if (x >= holeFrom && x < holeTo) x = holeTo;
      float d = sqrtf((x - cx) * (x - cx) + down * down);
      unsigned aa = cover(halfWidth > 0 ? halfWidth - fabsf(d - radius) + .5f : radius - d + .5f, a);
      if (aa) row[x] = aa >= opaque ? c : mix(row[x], c, aa);
    }
  }
}
// Dashes round a circle: one of `on` degrees every `every`, from a0 until a1, clockwise from
// straight up. Each point is the one before it turned, so a ring of dashes costs four sines and
// cosines and not four for every dash, and a ring wholly outside the clip costs none. Every
// point is worked out whatever the clip, so a dash comes out the same wherever the clip cuts it.
inline void dashes(float cx, float cy, float radius, float a0, float a1, float every, float on, float halfWidth, uint16_t c,
                   unsigned a = opaque) {
  float reach = radius + halfWidth + 1;
  if (cy + reach < clipT || cy - reach >= clipB || cx + reach < clipL || cx - reach >= clipR) return;
  constexpr float degrees = 0.0174532925f;
  int parts = int(ceilf(fabsf(on) / 4));
  if (parts < 1) parts = 1;
  float part = on / parts * degrees, pc = cosf(part), ps = sinf(part);
  float ec = cosf(every * degrees), es = sinf(every * degrees);
  // From the centre to the start of the dash: x is the sine of the angle, y is minus the cosine.
  float sx = radius * sinf(a0 * degrees), sy = -radius * cosf(a0 * degrees);
  for (float at = a0; at < a1; at += every) {
    float x = sx, y = sy;
    for (int i = 0; i < parts; i++) {
      float nx = x * pc - y * ps, ny = y * pc + x * ps;
      float top = (y < ny ? y : ny) + cy, bottom = (y < ny ? ny : y) + cy;
      if (bottom + halfWidth + 1 >= clipT && top - halfWidth - 1 < clipB) stroke(cx + x, cy + y, cx + nx, cy + ny, halfWidth, c, a);
      x = nx;
      y = ny;
    }
    float tx = sx * ec - sy * es;
    sy = sy * ec + sx * es;
    sx = tx;
    if (every <= 0) break;
  }
}
// Arc from degrees a0 to a1, clockwise from straight up.
inline void arc(float cx, float cy, float radius, float a0, float a1, float halfWidth, uint16_t c,
                unsigned a = opaque) {
  dashes(cx, cy, radius, a0, a0 + 1, 2, a1 - a0, halfWidth, c, a);
}
// Convex polygon, either winding. alphaAt(x, y) returns 0..32 for each pixel.
template <class F>
inline void polygonWith(const float* xy, int count, uint16_t c, F alphaAt) {
  float l = xy[0], r = xy[0], t = xy[1], b = xy[1], area = 0;
  for (int i = 0; i < count; i++) {
    float x = xy[2 * i], y = xy[2 * i + 1], nx = xy[2 * ((i + 1) % count)], ny = xy[2 * ((i + 1) % count) + 1];
    l = fminf(l, x);
    r = fmaxf(r, x);
    t = fminf(t, y);
    b = fmaxf(b, y);
    area += x * ny - nx * y;
  }
  if (count < 3 || count > 8 || area == 0) return;
  float ex[8], ey[8], ec[8], inverse[8], sign = area > 0 ? 1 : -1;
  for (int i = 0; i < count; i++) {
    float x = xy[2 * i], y = xy[2 * i + 1], nx = xy[2 * ((i + 1) % count)], ny = xy[2 * ((i + 1) % count) + 1];
    float dx = nx - x, dy = ny - y, len = sqrtf(dx * dx + dy * dy);
    if (len < 1e-6f) len = 1;
    ex[i] = -dy / len * sign;  // Inward normal.
    ey[i] = dx / len * sign;
    ec[i] = -(ex[i] * x + ey[i] * y);
    inverse[i] = fabsf(ex[i]) < .01f ? 0 : 1 / ex[i];  // 0 marks an edge too level to solve for x.
  }
  int x0 = int(floorf(l - 1)), x1 = int(ceilf(r + 1)), y0 = int(floorf(t - 1)), y1 = int(ceilf(b + 1));
  if (x0 < clipL) x0 = clipL;
  if (y0 < clipT) y0 = clipT;
  if (x1 > clipR - 1) x1 = clipR - 1;
  if (y1 > clipB - 1) y1 = clipB - 1;
  if (x0 > x1) return;
  for (int y = y0; y <= y1; y++) {
    // Along the row: the stretch every edge covers fully (solid), inside the stretch any edge
    // might touch (some). Only the pixels between the two are measured against the edges.
    float solidL = x0, solidR = x1, someL = x0, someR = x1;
    bool empty = false;
    for (int i = 0; i < count && !empty; i++) {
      float k = ey[i] * y + ec[i] + .5f;
      if (inverse[i] == 0) {
        float a = ex[i] * x0 + k, b = ex[i] * x1 + k;
        if (fmaxf(a, b) <= 0) empty = true;
        if (fminf(a, b) < 1) solidR = -4;
      } else if (ex[i] > 0) {
        solidL = fmaxf(solidL, (1 - k) * inverse[i]);
        someL = fmaxf(someL, -k * inverse[i]);
      } else {
        solidR = fminf(solidR, (1 - k) * inverse[i]);
        someR = fminf(someR, -k * inverse[i]);
      }
    }
    if (empty) continue;
    // A pixel of margin on every bound, so rounding never decides a pixel.
    int from = int(fminf(someL, x1 + 2.f)) - 1, to = int(fmaxf(someR, x0 - 2.f)) + 2;
    int solid0 = int(fminf(solidL, x1 + 2.f)) + 2, solid1 = int(fmaxf(solidR, x0 - 4.f)) - 1;
    if (from < x0) from = x0;
    if (to > x1) to = x1;
    if (solid0 < from) solid0 = from;
    if (solid1 > to) solid1 = to;
    uint16_t* row = frame + y * W;
    auto measured = [&](int first, int last) {
      for (int x = first; x <= last; x++) {
        float inside = 1;
        for (int i = 0; i < count && inside > 0; i++) {
          float d = ex[i] * x + ey[i] * y + ec[i] + .5f;
          if (d < inside) inside = d;
        }
        if (inside <= 0) continue;
        unsigned aa = cover(inside, alphaAt(x, y));
        if (aa) row[x] = aa >= opaque ? c : mix(row[x], c, aa);
      }
    };
    if (solid0 > solid1) {
      measured(from, to);
      continue;
    }
    measured(from, solid0 - 1);
    for (int x = solid0; x <= solid1; x++) {
      unsigned aa = alphaAt(x, y);
      if (aa) row[x] = aa >= opaque ? c : mix(row[x], c, aa);
    }
    measured(solid1 + 1, to);
  }
}
inline void polygon(const float* xy, int count, uint16_t c, unsigned a = opaque) {
  polygonWith(xy, count, c, [a](int, int) { return a; });
}
inline void outline(const float* xy, int count, uint16_t c, unsigned a = opaque) {
  for (int i = 0; i < count; i++) {
    int n = (i + 1) % count;
    line(xy[2 * i], xy[2 * i + 1], xy[2 * n], xy[2 * n + 1], c, a);
  }
}

// ---- Text -------------------------------------------------------------------------------
inline const Glyph* findGlyph(const Font& f, unsigned code) {
  // A font that holds the printable characters in a row from its first is not searched.
  unsigned at = code - f.glyphs[0].code;
  if (at < f.count && f.glyphs[at].code == code) return &f.glyphs[at];
  int lo = 0, hi = f.count - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    unsigned at = f.glyphs[mid].code;
    if (at == code) return &f.glyphs[mid];
    if (at < code)
      lo = mid + 1;
    else
      hi = mid - 1;
  }
  return nullptr;
}
inline unsigned nextCode(const char*& s) {
  unsigned c = uint8_t(*s++);
  if (c < 0x80) return c;
  int extra = c >= 0xe0 ? 2 : 1;
  c &= extra == 2 ? 0x0f : 0x1f;
  while (extra-- && (uint8_t(*s) & 0xc0) == 0x80) c = c << 6 | (uint8_t(*s++) & 0x3f);
  return c;
}
// Width in pixels. tracking adds space after every glyph, in pixels.
inline int textWidth(const Font& f, const char* s, float tracking = 0) {
  int quarters = 0, glyphs = 0;
  while (*s) {
    const Glyph* g = findGlyph(f, nextCode(s));
    if (!g) continue;
    quarters += g->advance;
    glyphs++;
  }
  return (quarters + 2) / 4 + int(lroundf(tracking * (glyphs ? glyphs - 1 : 0)));
}
enum Align { Left, Centre, Right };
// Draws with the baseline at y. Returns the x just past the text.
inline int text(const Font& f, int x, int y, const char* s, uint16_t c, Align align = Left, float tracking = 0,
                unsigned a = opaque) {
#ifdef GLASS_TEXT_SEEN
  GLASS_TEXT_SEEN(
      s);  // The desktop flights read every word drawn (tests/Flights.cpp); the panel defines none.
#endif
  if (align != Left) {
    int w = textWidth(f, s, tracking);
    x -= align == Centre ? w / 2 : w;
  }
  int pen = x * 4, track = int(lroundf(tracking * 4));
  bool hidden = y + f.size < clipT || y - 2 * f.size >= clipB;  // Wholly above or below the clip: measure only.
  uint8_t level[16];  // The alpha each step of coverage comes to.
  if (!hidden)
    for (unsigned v = 0; v < 16; v++) level[v] = uint8_t((v * a + 7) / 15);
  while (*s) {
    const Glyph* g = findGlyph(f, nextCode(s));
    if (!g) continue;
    if (hidden) {
      pen += g->advance + track;
      continue;
    }
    int gx = (pen + 2) / 4 + g->dx, gy = y + g->dy, stride = (g->w + 1) / 2, w = g->w;
    // The rows inside the clip, and whether every column is: most glyphs are whole.
    int j0 = gy < clipT ? clipT - gy : 0, j1 = gy + g->h > clipB ? clipB - gy : g->h;
    bool whole = gx >= clipL && gx + w <= clipR;
    const uint8_t* row = f.data + g->offset + j0 * stride;
    for (int j = j0; j < j1; j++, row += stride) {
      uint16_t* p = frame + (gy + j) * W + gx;
      for (int i = 0; i < w; i += 2) {
        unsigned both = row[i >> 1];
        if (!both) continue;  // Both pixels of this byte are empty.
        unsigned aa = level[both >> 4];
        if (aa && (whole || (gx + i >= clipL && gx + i < clipR))) p[i] = aa >= opaque ? c : mix(p[i], c, aa);
        aa = level[both & 15];
        if (aa && i + 1 < w && (whole || (gx + i + 1 >= clipL && gx + i + 1 < clipR)))
          p[i + 1] = aa >= opaque ? c : mix(p[i + 1], c, aa);
      }
    }
    pen += g->advance + track;
  }
  return (pen + 2) / 4;
}
// Capitals and figures centred on y.
inline int textMid(const Font& f, int x, int y, const char* s, uint16_t c, Align align = Left, float tracking = 0,
                   unsigned a = opaque) {
  return text(f, x, y + (f.cap + 1) / 2, s, c, align, tracking, a);
}
}  // namespace glass
