// Where a theme's arrangement puts a tile's icon, name and value (components/smart_display/tile_arrange.h).
#include "../components/smart_display/tile_arrange.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>

using namespace tile_arrange;
using theme::Arrangement;
using theme::place_of;

// The codes theming.py writes: what | size << 2 | right << 6 | row << 7 | apart << 8.
constexpr int ICON = 1, NAME = 2, VALUE = 3, RIGHT = 1 << 6, ROW = 1 << 7, APART = 1 << 8;
constexpr int grown(int steps) { return steps << 2; }
static Arrangement made(int a, int b, int c) { return {{place_of(a), place_of(b), place_of(c)}}; }

static Sizes words(int width, int own_h, int steps) {  // each step half as large again
  Sizes s;
  s.cut = true;
  int h = own_h, w = width;
  for (int i = 0; i <= steps; ++i) { s.at[s.count++] = {w, h, h / 5}; h = h * 3 / 2; w = w * 3 / 2; }
  return s;
}
static Sizes icon(int small, int own, int big) {
  Sizes s;
  for (const int side : {small, own, big}) s.at[s.count++] = {side, side, 0};
  s.own = 1;
  return s;
}
static bool inside(const Box &b, int w, int h) { return b.x >= 0 && b.y >= 0 && b.x + b.w <= w && b.y + b.h <= h; }
static bool apart(const Box &a, const Box &b) { return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y; }

int main() {
  // "name > icon // value++": the name at the left, the icon at the right end, the value as large as it goes at the foot.
  const auto synth = made(NAME | ROW, ICON | RIGHT, VALUE | grown(9) | ROW | APART);
  {
    const Sizes s[4] = {{}, icon(20, 30, 60), words(80, 20, 3), words(40, 20, 3)};
    const Placed p = arrange(synth, s, 200, 120, 8, 2);
    assert(p.fits);
    assert(p.name.x == 0 && p.name.y >= 0 && p.icon.x + p.icon.w == 200);
    assert(p.value.size == 3 && p.value.y + p.value.h == 120);  // the last row ends at the foot
    assert(apart(p.name, p.icon) && apart(p.name, p.value) && apart(p.icon, p.value));
  }
  // Less room: the value takes the largest size that fits, never more than the room.
  {
    const Sizes s[4] = {{}, icon(20, 30, 60), words(80, 20, 3), words(40, 20, 3)};
    const Placed p = arrange(synth, s, 200, 75, 8, 2);
    assert(p.fits && p.value.size == 1);
    assert(inside(p.name, 200, 75) && inside(p.icon, 200, 75) && inside(p.value, 200, 75));
  }
  // No room even in the look's own sizes: not used, the tile keeps the standard one.
  {
    const Sizes s[4] = {{}, icon(20, 30, 60), words(80, 20, 3), words(40, 20, 3)};
    assert(!arrange(synth, s, 200, 30, 8, 2).fits);
    assert(!arrange(Arrangement{}, s, 200, 100, 8, 2).fits);
  }
  // A name longer than its row is cut, what stands at the right end keeps its place and its size.
  {
    const Sizes s[4] = {{}, icon(20, 30, 60), words(400, 20, 0), words(40, 20, 0)};
    const Placed p = arrange(synth, s, 200, 100, 8, 2);
    assert(p.fits && p.name.w == 200 - 30 - 8 && p.icon.x == 170);
  }
  // A value grown by the theme is never cut: it becomes smaller until all of it fits.
  {
    const Sizes s[4] = {{}, icon(20, 30, 60), words(80, 20, 3), words(100, 20, 3)};
    const Placed p = arrange(synth, s, 200, 300, 8, 2);
    assert(p.fits && p.value.w == 150 && p.value.size == 1);
  }
  // Without `//` the rows stand together in the middle, and words of one row share the line they stand on.
  {
    const auto together = made(ICON | ROW, NAME, VALUE | RIGHT | grown(1));
    const Sizes s[4] = {{}, icon(20, 30, 60), words(60, 20, 0), words(40, 20, 1)};
    const Placed p = arrange(together, s, 240, 100, 8, 2);
    assert(p.fits && p.name.x == 38 && p.value.x + p.value.w == 240);
    assert(p.name.y + p.name.h - 4 == p.value.y + p.value.h - 6);  // both lines of writing
    assert(std::abs((p.icon.y * 2 + p.icon.h) - 100) <= 1);
  }
  // A tile without a value leaves its place out; a theme that leaves out the icon has none.
  {
    const Sizes s[4] = {{}, icon(20, 30, 60), words(80, 20, 3), {}};
    const Placed p = arrange(synth, s, 200, 60, 8, 2);
    assert(p.fits && !p.value.there() && p.icon.there());
    const Sizes full[4] = {{}, icon(20, 30, 60), words(80, 20, 3), words(40, 20, 0)};
    assert(!arrange(made(NAME | ROW, VALUE | ROW, 0), full, 200, 60, 8, 2).icon.there());
  }
  // In any room: either everything stands inside and apart, or it is not used.
  for (int w = 20; w <= 460; w += 17)
    for (int h = 16; h <= 300; h += 13)
      for (const auto &a : {synth, made(ICON | ROW | grown(9), NAME | ROW | APART, VALUE | ROW | grown(1)), made(VALUE | ROW | grown(9), ICON | RIGHT, NAME | ROW)}) {
        const Sizes s[4] = {{}, icon(20, 30, 60), words(130, 20, 2), words(70, 18, 4)};
        const Placed p = arrange(a, s, w, h, 6, 2);
        if (!p.fits) continue;
        assert(inside(p.icon, w, h) && inside(p.name, w, h) && inside(p.value, w, h));
        assert(apart(p.name, p.icon) && apart(p.name, p.value) && apart(p.icon, p.value));
      }
  std::puts("tile_arrange: ok");
}
