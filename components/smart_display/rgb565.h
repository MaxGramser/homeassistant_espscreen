#pragma once
// Pixels of 5-6-5 bits, for what is painted straight into the glass's own buffer (cover_scene.h, light_glow.h,
// weather_sky.h): colours mixed and spread over four by four pixels, so a slow run of tones shows no bands, and the
// part of a picture a strip of the glass asks for. Pure: no LVGL, no theme.
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace rgb565 {
struct Rgb {
  uint8_t r = 0, g = 0, b = 0;
};

inline Rgb rgb(uint32_t c) { return {uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c)}; }
inline Rgb mix(Rgb a, Rgb b, float k) {
  // Most pixels of a picture take all of one or none of it (a hill's edge, the sun's halo): those need no sum, and come
  // out the same (a cover's window is made 3 times as fast on the ESP32-P4, 2026-12-20).
  if (k <= 0) return a;
  if (k >= 1) return b;
  auto m = [&](uint8_t p, uint8_t q) { return uint8_t(p + (q - p) * k + 0.5f); };
  return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b)};
}

inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
inline float smooth(float a, float b, float v) {
  const float t = clamp01((v - a) / (b - a));
  return t * t * (3 - 2 * t);
}

constexpr float PI = 3.14159265f;

// ---- pixels of 5-6-5 bits
constexpr uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
// A colour with the glass's missing bits spread over four by four pixels, so a slow run of tones shows no bands.
inline uint16_t pack(Rgb c, int x, int y) {
  const int d = BAYER[y & 3][x & 3] * 2 + 1;  // of 32: how much of a step is a step here
  auto step = [&](int v, int most) { return (v * most * 32 / 255 + d) >> 5; };
  return uint16_t(step(c.r, 31) << 11 | step(c.g, 63) << 5 | step(c.b, 31));
}

constexpr uint32_t SPREAD = 0x07E0F81Fu;
inline uint32_t spread(uint16_t p) { return (p | uint32_t(p) << 16) & SPREAD; }
inline uint16_t join(uint32_t e) {
  e &= SPREAD;
  return uint16_t(e | e >> 16);
}

constexpr uint32_t HALF = 16u | 16u << 11 | 16u << 21;  // rounds each colour: cut off, a grey wall dims to green
inline uint16_t dim(uint16_t p, uint32_t k) { return join((spread(p) * k + HALF) >> 5); }  // k of 32
// The same in 64 steps: every other pixel takes the step above, so a soft shade has no stripes.
// And each pixel of two by two rounds at a place of its own: green has a bit more than red and blue, so rounded alike a
// grey wall turned to green or to pink from one step to the next.
constexpr uint32_t ROUND[4] = {HALF / 4, HALF * 5 / 4, HALF * 7 / 4, HALF * 3 / 4};
inline uint16_t dim(uint16_t p, uint32_t k64, int x, int y) {
  return join((spread(p) * ((k64 + ((x ^ y) & 1)) >> 1) + ROUND[(y & 1) * 2 + (x & 1)]) >> 5);
}

inline uint16_t over(uint16_t top, uint16_t under, uint32_t k) {
  return join((spread(top) * k + spread(under) * (32 - k) + HALF) >> 5);
}

// Where the pixels go: a buffer that holds the part x0..x1, y0..y1 of the picture (the ends not in it). A glass is
// drawn in strips, and only what changed, so this is often not the whole picture.
struct Into {
  uint16_t *pixels = nullptr;  // of (x0, y0)
  int stride = 0;              // pixels from one row to the next
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  uint16_t &at(int x, int y) const { return pixels[ptrdiff_t(y - y0) * stride + (x - x0)]; }
  // A row to write columns x0..x1 of, by their own numbers.
  struct Row {
    uint16_t *first;
    int x0;
    uint16_t &operator[](int x) const { return first[x - x0]; }
  };
  Row row(int y) const { return {pixels + ptrdiff_t(y - y0) * stride, x0}; }
};
}  // namespace rgb565
