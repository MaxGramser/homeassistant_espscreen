// The ink of words on a drawing (components/smart_display/ground_ink.h): c++ -std=c++17 tests/test_ground_ink.cpp
#include "../components/smart_display/ground_ink.h"
#include <cassert>
#include <cstdio>
using namespace ground_ink;
static const Rgb INK_DARK = rgb(0x1C1408), INK_LIGHT = rgb(0xFFFFFF);
static std::vector<Rgb> halves(uint32_t a, uint32_t b) {
  std::vector<Rgb> out;
  for (int i = 0; i < 100; ++i) out.push_back(rgb(i % 2 ? a : b));
  return out;
}
int main() {
  // A lamp's colours under small words: every pair of them reads, and a light drawing never turns dark for it.
  const uint32_t lamps[] = {0xFF9A3B, 0xFFC670, 0xFF2E1F, 0xFF6E54, 0xFFE4CE, 0x1F1FFF, 0xFF1F9F, 0x571FFF, 0xB31FFF, 0xFFF71F, 0x55FF1F, 0xFF1FF0, 0xFFFFFF, 0xD797FF};
  int helped = 0;
  for (uint32_t a : lamps) for (uint32_t b : lamps) {
    const auto points = halves(a, b);
    const Ground g = read(points, INK_DARK, INK_LIGHT, SMALL, Way::LIGHTER);
    const Choice c = choose(g, {});
    if (!c.dusk) {
      assert(g.stands[c.ink] >= SMALL.reads);
      continue;
    }
    ++helped;
    assert(c.ink == DARK && stands(points, INK_DARK, g.dusk, g.strength) >= SMALL.well);
    float before = 0;
    for (const Rgb &p : points) before = std::max(before, tone(p));
    assert(tone(g.dusk) > 50 && before > 0);
  }
  assert(helped > 0);
  // The same halves under light words go dark, as a player's cover does.
  const Ground dark = read(halves(0x9CC8F0, 0x16324C), INK_DARK, INK_LIGHT, SMALL);
  assert(choose(dark, {}).ink == LIGHT && choose(dark, {}).dusk && tone(dark.dusk) < 25);
  // Small words ask more of their ground than large ones.
  const std::vector<Rgb> red(40, rgb(0xFF2E1F));
  const auto needs = [&](Need n) { return choose(read(red, INK_DARK, INK_LIGHT, n, Way::LIGHTER), {}).dusk; };
  assert(!needs(LARGE) && needs(SMALL));
  // A sign in the colour it stands on: as deep as it takes, of the same hue, and grey on white.
  const Rgb rose = deep(std::vector<Rgb>(40, rgb(0xFFC0CB)), DEEP_SIGN), grey = deep(std::vector<Rgb>(40, rgb(0xFFFFFF)), DEEP_SIGN);
  assert(stands(std::vector<Rgb>(40, rgb(0xFFC0CB)), rose) >= DEEP_SIGN && rose.r > rose.b && rose.b >= rose.g);
  assert(grey.r == grey.g && grey.g == grey.b && tone(grey) > 45);
  printf("ground_ink: ok (%d of 196 pairs need help)\n", helped);
}
