// The ink of a bar on a drawing (components/smart_display/bar_ink.h): c++ -std=c++17 tests/test_bar_ink.cpp
#include "../components/smart_display/bar_ink.h"
#include <cassert>
#include <cstdio>
using namespace bar_ink;
static const Rgb INK_DARK = rgb(0x1C1C1E), INK_LIGHT = rgb(0xE6E6E6);
static Ground on(const std::vector<Rgb> &points) { return read(points, INK_DARK, INK_LIGHT); }
static Ground plain(uint32_t color) { return on(std::vector<Rgb>(100, rgb(color))); }
static bool is(Choice c, int ink, bool dusk) { return c.ink == ink && c.dusk == dusk; }
int main() {
  assert(std::fabs(tone(rgb(0xFFFFFF)) - 100) < 0.1f && tone(rgb(0)) == 0);
  // HSL calls these two as light as each other.
  assert(tone(rgb(0xFFFF00)) > 90 && tone(rgb(0x0000FF)) < 35);
  // Every plain colour reads with one of the two inks, and never takes a dusk.
  for (int r = 0; r < 256; r += 15) for (int g = 0; g < 256; g += 15) for (int b = 0; b < 256; b += 15) {
    const Ground ground = on(std::vector<Rgb>(40, Rgb{uint8_t(r), uint8_t(g), uint8_t(b)}));
    const Choice c = choose(ground, {});
    assert(!c.dusk && ground.stands[c.ink] >= READS);
  }
  assert(is(choose(plain(0x000000), {}), LIGHT, false) && is(choose(plain(0xFFFFFF), {}), DARK, false));
  assert(is(choose(plain(0xFFE000), {}), DARK, false) && is(choose(plain(0x0000FF), {}), LIGHT, false));
  // A thin line across the words is no reason for a dusk (the radar's cross).
  std::vector<Rgb> line(100, rgb(0x0E1621));
  line[40] = line[41] = rgb(0xFFFFFF);
  assert(is(choose(on(line), {}), LIGHT, false));
  // Bright and dark side by side: into the dark, in the picture's own colour, under light words that read well.
  for (int bright : {30, 50, 70}) {
    std::vector<Rgb> photo;
    for (int i = 0; i < 100; ++i) photo.push_back(rgb(i % 100 < bright ? 0x9CC8F0 : 0x16324C));
    const Ground g = on(photo);
    assert(is(choose(g, {}), LIGHT, true));
    assert(stands(photo, INK_LIGHT, g.dusk, g.strength) >= WELL);
    assert(tone(g.dusk) < 25 && g.dusk.b > g.dusk.r);
  }
  // A dusk that stands goes when an ink does well without it, not at the first point that reads.
  const Ground nearly = plain(0x757575);
  assert(nearly.stands[DARK] < LEAVES && nearly.stands[LIGHT] < LEAVES);
  assert(!choose(nearly, {}).dusk && choose(nearly, {LIGHT, true}).dusk && !choose(plain(0x303030), {LIGHT, true}).dusk);
  // Around the middle the words keep the ink they have, while it reads.
  const Ground middle = plain(0x7A7A7A);
  assert(middle.stands[DARK] >= READS && choose(middle, {DARK, false}).ink == DARK);
  assert(is(choose(plain(0x101010), {DARK, false}), LIGHT, false) && is(choose(plain(0xF0F0F0), {LIGHT, false}), DARK, false));
  // One ink for the page where it reads under both bars, else each its own; never a dusk for that alone.
  const auto both = [](uint32_t top, uint32_t foot) { return choose(plain(top), plain(foot), {}); };
  assert(is(both(0xBFE3FF, 0x10240F)[0], DARK, false) && is(both(0xBFE3FF, 0x10240F)[1], LIGHT, false));
  assert(is(both(0x000000, 0x303030)[0], LIGHT, false) && is(both(0x000000, 0x303030)[1], LIGHT, false));
  // A page alone has no page bar: no dusk there, and the ink of the top bar.
  const auto alone = choose(plain(0xFFFFFF), on({}), {});
  assert(is(alone[0], DARK, false) && is(alone[1], DARK, false));
  puts("bar_ink: ok");
}
