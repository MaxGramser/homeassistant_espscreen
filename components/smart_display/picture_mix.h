#pragma once
// Two pictures of one size mixed by the CPU (picture_engine_s3.cpp, dissolve.cpp): a row at a time, two pixels a turn. Pure:
// tests/test_picture_mix.cpp compares it with the mix a pixel at a time, under a check of every byte it touches.
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace picture_mix {

// `n` RGB565 pixels of `a` and `b` into `out`, `by` of 255 from a to b. All three on four bytes, with room for an even
// number of pixels. `swap`: out's two bytes of each pixel swapped.
inline void row(const uint16_t *a, const uint16_t *b, uint16_t *out, int n, int by, bool swap) {
  const uint32_t t = static_cast<uint32_t>(by * 32 + 127) / 255, u = 32 - t;
  // Said aloud: without it the compiler takes these apart byte by byte on an ESP32-S3, and a step of 64 ms took 117.
  const auto *pa = static_cast<const uint8_t *>(__builtin_assume_aligned(a, 4)), *pb = static_cast<const uint8_t *>(__builtin_assume_aligned(b, 4));
  auto *po = static_cast<uint8_t *>(__builtin_assume_aligned(out, 4));
  for (int i = 0; i < (n + 1) / 2; ++i) {
    uint32_t p, q;
    std::memcpy(&p, __builtin_assume_aligned(pa + 4 * i, 4), 4);
    std::memcpy(&q, __builtin_assume_aligned(pb + 4 * i, 4), 4);
    // The upper pixel's green with the lower one's red and blue, then the other three.
    const uint32_t one = ((p & 0x07E0F81Fu) * u + (q & 0x07E0F81Fu) * t) >> 5 & 0x07E0F81Fu;
    const uint32_t two = ((p >> 5 & 0x07C0F83Fu) * u + (q >> 5 & 0x07C0F83Fu) * t) & 0xF81F07E0u;
    uint32_t v = one | two;
    if (swap) v = (v & 0x00FF00FFu) << 8 | (v >> 8 & 0x00FF00FFu);
    std::memcpy(__builtin_assume_aligned(po + 4 * i, 4), &v, 4);
  }
}

}  // namespace picture_mix
