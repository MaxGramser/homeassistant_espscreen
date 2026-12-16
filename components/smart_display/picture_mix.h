#pragma once
// Two pictures of one size mixed by the CPU (picture_engine_s3.cpp, dissolve.cpp): a row at a time, two pixels a turn. Pure:
// tests/test_picture_mix.cpp compares it with the mix a pixel at a time, under a check of every byte it touches.
#include <cstddef>
#include <cstdint>

namespace picture_mix {

// `n` RGB565 pixels of `a` and `b` into `out`, `by` of 255 from a to b. All three on four bytes, with room for an even
// number of pixels. `swap`: out's two bytes of each pixel swapped.
inline void row(const uint16_t *a, const uint16_t *b, uint16_t *out, int n, int by, bool swap) {
  const uint32_t t = static_cast<uint32_t>(by * 32 + 127) / 255, u = 32 - t;
  // Words read straight from the rows: through std::memcpy, or a byte swap the compiler knows by name, an ESP32-S3 calls a
  // function for every two pixels, and a step of 64 ms over 480 x 480 took 117 (2026-12-13).
  using Pair = uint32_t __attribute__((__may_alias__));
  const auto *pa = reinterpret_cast<const Pair *>(a), *pb = reinterpret_cast<const Pair *>(b);
  auto *po = reinterpret_cast<Pair *>(out);
  for (int i = 0; i < (n + 1) / 2; ++i) {
    const uint32_t p = pa[i], q = pb[i];
    // The upper pixel's green with the lower one's red and blue, then the other three.
    const uint32_t one = ((p & 0x07E0F81Fu) * u + (q & 0x07E0F81Fu) * t) >> 5 & 0x07E0F81Fu;
    const uint32_t two = ((p >> 5 & 0x07C0F83Fu) * u + (q >> 5 & 0x07C0F83Fu) * t) & 0xF81F07E0u;
    uint32_t v = one | two;
    if (swap) {
      uint32_t high = (v & 0x00FF00FFu) << 8;
      __asm__("" : "+r"(high));
      v = high | (v >> 8 & 0x00FF00FFu);
    }
    po[i] = v;
  }
}

}  // namespace picture_mix
