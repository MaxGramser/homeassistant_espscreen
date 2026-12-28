// The CPU's mix of two pictures (components/smart_display/picture_mix.h) against one that takes its pixels one by one.
#include <initializer_list>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include "../components/smart_display/picture_mix.h"

static uint16_t slow(uint16_t a, uint16_t b, int by, bool swap) {
  const int t = (by * 32 + 127) / 255, u = 32 - t;
  const auto one = [&](int shift, int most) { return ((a >> shift & most) * u + (b >> shift & most) * t) / 32 << shift; };
  const auto v = static_cast<uint16_t>(one(11, 31) | one(5, 63) | one(0, 31));
  return swap ? static_cast<uint16_t>(v << 8 | v >> 8) : v;
}

int main() {
  std::srand(5);
  for (const int n : {1, 2, 7, 64, 480, 799, 800}) {
    // Of exactly the size it may touch, so the address sanitizer sees a pixel too far.
    const auto size = static_cast<size_t>((n + 1) / 2 * 2);
    const std::unique_ptr<uint16_t[]> a(new uint16_t[size]()), b(new uint16_t[size]()), out(new uint16_t[size]());
    for (int i = 0; i < n; ++i) a[i] = static_cast<uint16_t>(std::rand()), b[i] = static_cast<uint16_t>(std::rand());
    for (int by = 0; by <= 255; ++by)
      for (const bool swap : {false, true}) {
        picture_mix::row(a.get(), b.get(), out.get(), n, by, swap);
        for (int i = 0; i < n; ++i) assert(out[i] == slow(a[i], b[i], by, swap));
      }
    // At its ends it is the picture itself, to the bit.
    picture_mix::row(a.get(), b.get(), out.get(), n, 0, false);
    for (int i = 0; i < n; ++i) assert(out[i] == a[i]);
    picture_mix::row(a.get(), b.get(), out.get(), n, 255, false);
    for (int i = 0; i < n; ++i) assert(out[i] == b[i]);
  }
  std::puts("picture mix ok");
}
