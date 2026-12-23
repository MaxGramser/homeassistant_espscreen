// The icons that move (living_icon.h): the first drawing is the icon of the font, and so is the one it comes to rest on.
#include "components/smart_display/living_icon.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>

using namespace living_icon;
constexpr float DT = 1 / 30.0f;
constexpr int SIDE = 81;
static Mask drawn(Kind k, const Motion &m) {
  static Raster r;
  Mask mask;
  draw(k, m, r, mask, SIDE, SIDE, 48, SIDE / 2.0f, SIDE / 2.0f);
  assert(mask.size() == size_t(SIDE) * SIDE);
  return mask;
}
static long apart(const Mask &a, const Mask &b) {
  long sum = 0;
  for (size_t i = 0; i < a.size(); ++i) sum += std::abs(int(a[i]) - int(b[i]));
  return sum / 255;
}
static long ink(const Mask &a) { long sum = 0; for (auto v : a) sum += v; return sum / 255; }

int main() {
  const Kind all[] = {Kind::FIRE, Kind::SNOW, Kind::HEATCOOL, Kind::AUTO, Kind::DRY, Kind::FAN, Kind::ROBOT, Kind::AC};
  for (const Kind k : all) {
    const Shape s = shape_of(k);
    const Mask icon = drawn(k, {});
    const long size = ink(icon);
    assert(size > 150);
    // It starts from the icon: the first step is nearly it.
    Motion m;
    m.runs = true;
    assert(!m.rests());
    m.step(s, k, DT);
    assert(apart(drawn(k, m), icon) <= size / 12 + 4);
    // At work it moves, a little at a time: never more than a fifth of its ink from one step to the next
    // (a drop that falls, half of it).
    long most = 0, far = 0;
    Mask before = drawn(k, m);
    for (int i = 0; i < 400; ++i) {
      m.step(s, k, DT);
      const Mask now = drawn(k, m);
      most = std::max(most, apart(now, before));
      far = std::max(far, apart(now, icon));
      before = now;
    }
    assert(far > size / 40);
    if (most > size * (k == Kind::DRY ? 5 : 2) / 10) { printf("kind %d: %ld of %ld in one step\n", int(k), most, size); return 1; }
    // Nothing is added to it: its ink stays about what it was (a drop falls while the next one grows).
    if (k != Kind::DRY) assert(ink(before) > size * 7 / 10 && ink(before) < size * 12 / 10);
    // It stops on the icon, within a few seconds and without a jump at the end.
    m.runs = false;
    int steps = 0;
    Mask last = before;
    while (!m.rests()) {
      last = drawn(k, m);
      m.step(s, k, DT);
      assert(++steps < 240);
    }
    assert(apart(last, icon) <= size / 12 + 4);
    assert(apart(drawn(k, m), icon) == 0);
  }
  // The flame breathes one round in two seconds and a little (the pace chosen on 2026-12-15).
  {
    Motion m;
    m.runs = true;
    const Mask icon = drawn(Kind::FIRE, {});
    float t = 0;
    while (t < round_of(Kind::FIRE) - DT / 2) { m.step(shape_of(Kind::FIRE), Kind::FIRE, DT); t += DT; }
    assert(round_of(Kind::FIRE) > 1.9f && round_of(Kind::FIRE) < 2.2f);
    assert(apart(drawn(Kind::FIRE, m), icon) <= 12);
    // The foot stands while the rest draws in.
    for (int i = 0; i < 24; ++i) m.step(shape_of(Kind::FIRE), Kind::FIRE, DT);
    auto foot = [](const Mask &mask) { int y = SIDE - 1; for (; y > 0; --y) for (int x = 0; x < SIDE; ++x) if (mask[size_t(y) * SIDE + x] > 100) return y; return 0; };
    auto top = [](const Mask &mask) { for (int y = 0; y < SIDE; ++y) for (int x = 0; x < SIDE; ++x) if (mask[size_t(y) * SIDE + x] > 100) return y; return SIDE; };
    const Mask low = drawn(Kind::FIRE, m);
    assert(std::abs(foot(low) - foot(icon)) <= 1 && top(low) > top(icon) + 2);
  }
  // An icon without drawings of its own has none.
  assert(kind_of(0xF0335) == Kind::NONE && kind_of(0xF0238) == Kind::FIRE && kind_of(0xF070D) == Kind::ROBOT);
  puts("living icon: the icon first and last, small steps, nothing added, the flame's round and its foot");
}
