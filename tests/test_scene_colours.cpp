// The colours of a scene under its tile (components/smart_display/scene_colours.h): c++ -std=c++17 tests/test_scene_colours.cpp
#include "../components/smart_display/scene_colours.h"
#include <cassert>
#include <cstdio>
#include <random>
using namespace scene_colours;
static Light light(std::initializer_list<uint32_t> colours, int level) {
  Light out;
  for (uint32_t c : colours) out.colours[out.count++] = {c, 100};
  out.level = uint8_t(level);
  return out;
}
static std::vector<uint16_t> drawn(const Scene &s, int from, int to) {
  std::vector<uint16_t> pixels(size_t(s.w) * s.h, 0);
  rgb565::Into into;
  into.pixels = pixels.data() + size_t(from) * s.w;
  into.stride = s.w, into.x1 = s.w, into.y0 = from, into.y1 = to;
  s.paint(into);
  return pixels;
}
static int part(uint16_t v, int shift, int most) { return ((v >> shift) & most) * 255 / most; }
// The ink as module_scene_colours.cpp chooses it, and how well it stands once the picture gave way.
static float stands_after(const Painting &p, Form form, float x, float y, float w, float h, ground_ink::Need need) {
  using namespace ground_ink;
  const auto points = p.behind(x, y, w, h, 24, 8);
  if (form == Form::DISC) {
    // A tint, not black (ON_LIGHT is at tone 6): deep enough to read and hardly deeper.
    const Rgb ink = deep(points, DEEP_SIGN);
    assert(tone(ink) > 12 && stands(points, ink) < DEEP_SIGN + 6);
    return stands(points, ink);
  }
  const Ground g = read(points, rgb(0x1C1408), rgb(0x1C1408), need, Way::LIGHTER);
  if (!choose(g, {}).dusk) return stands(points, deep(points, DEEP_WORDS));
  Calm calm{g.dusk, g.strength / 10.0f, 0, 0};
  if (form == Form::ROW) calm.whole = (x + w) / p.w, calm.from = calm.whole + 0.3f;
  else calm.whole = y / p.h, calm.from = calm.whole - 0.34f;
  for (float at : {0.0f, 0.5f, 1.0f}) assert(p.calm_at(calm, x + w * at, y + h * at) > calm.much * 0.99f);
  auto under = points;
  for (Rgb &p : under) p = mix(p, g.dusk, g.strength);
  return stands(under, deep(under, DEEP_WORDS));
}
int main() {
  struct Case { Form form; int w, h; float x, y, tw, th; };
  const Case cases[] = {{Form::DISC, 44, 44, 11, 11, 22, 22}, {Form::ROW, 232, 92, 76, 24, 120, 42},
                        {Form::ROW, 479, 92, 76, 24, 200, 42}, {Form::TALL, 232, 196, 20, 130, 190, 46}};
  float darkest = 1;
  std::mt19937 dice(7);
  const uint32_t lamps[] = {0xFF9A3B, 0xFFC670, 0xFF2E1F, 0xFFE4CE, 0x1F1FFF, 0xFF1F9F, 0x571FFF, 0xFFF71F, 0x55FF1F, 0xFFFFFF};
  for (int n = 0; n < 400; ++n) {
    Light l;
    l.count = uint8_t(1 + dice() % MOST), l.level = uint8_t(dice() % 101);
    for (int i = 0; i < l.count; ++i) l.colours[i] = {lamps[dice() % 10], uint16_t(1 + dice() % 300)};
    for (const Case &c : cases) {
      Painting p;
      p.lay(l, c.form, c.w, c.h);
      // The icon of a whole card, on its glass disc (65 % white) where the card is not pale already.
      if (c.form != Form::DISC) {
        const float d = c.form == Form::ROW ? 54 : 84, x = c.form == Form::ROW ? 13 : (c.w - d) / 2, y = c.form == Form::ROW ? (c.h - d) / 2 : 24;
        auto points = p.behind(x + d / 4, y + d / 4, d / 2, d / 2, 14, 14);
        for (auto &q : points) q = ground_ink::mix(ground_ink::mix(q, {255, 255, 255}, 5), {255, 255, 255}, 3);
        assert(ground_ink::stands(points, ground_ink::deep(points, ground_ink::DEEP_SIGN)) >= ground_ink::LARGE.reads);
      }
      const auto need = c.form == Form::DISC ? ground_ink::LARGE : ground_ink::SMALL;
      assert(stands_after(p, c.form, c.x, c.y, c.tw, c.th, need) >= need.reads);
      // No dark anywhere, in the shade of little light neither: some part of every place shines at nearly half or more.
      for (int y = 0; y < c.h; y += 7) for (int x = 0; x < c.w; x += 7) {
        const Field f = p.at(float(x), float(y));
        darkest = std::min(darkest, std::max({f.r, f.g, f.b}));
        assert(std::max({f.r, f.g, f.b}) > 0.45f && std::max({f.r, f.g, f.b}) <= 1.0001f);
      }
    }
  }
  // The cells say what the picture says, to a few steps, and strips join without a seam.
  for (const Case &c : cases) {
    Painting p;
    Scene s;
    p.lay(light({0xFF9A3B, 0x571FFF, 0xFF1F9F}, 60), c.form, c.w, c.h);
    s.set(p, {});
    const auto whole = drawn(s, 0, c.h);
    int worst = 0;
    for (int y = 0; y < c.h; ++y) for (int x = 0; x < c.w; ++x) {
      const Field f = p.at(float(x), float(y));
      const uint16_t v = whole[size_t(y) * c.w + x];
      worst = std::max({worst, std::abs(part(v, 11, 31) - int(f.r * 255)), std::abs(part(v, 5, 63) - int(f.g * 255)),
                        std::abs(part(v, 0, 31) - int(f.b * 255))});
    }
    assert(worst <= 14);
    const int cut = c.h / 3 + 1;
    const auto above = drawn(s, 0, cut), below = drawn(s, cut, c.h);
    for (size_t i = 0; i < whole.size(); ++i) assert(whole[i] == (i < size_t(cut) * c.w ? above[i] : below[i]));
    printf("form %d: at most %d of 255 off\n", int(c.form), worst);
  }
  // White is white and a colour at its end stays whole: nothing runs over.
  Painting p;
  Scene s;
  p.lay(light({0xFFFFFF}, 100), Form::ROW, 200, 90);
  s.set(p, {});
  for (uint16_t v : drawn(s, 0, 90)) assert(v == 0xFFFF);
  // A wave lightens what it passes and leaves the rest.
  p.lay(light({0x571FFF}, 20), Form::ROW, 232, 92);
  const Wave wave{0.1f, 0.5f, 40, 20, 0.8f};
  assert(p.at(63, 46, wave).g > p.at(63, 46).g + 0.1f && p.at(230, 46, wave).g < p.at(230, 46).g + 0.01f);
  // Little light is calmer than much of it, whose colours stay as they are, and has its shade at the foot; its top is light.
  Painting much;
  for (const Case &c : cases) {
    much.lay(light({0xFFC670, 0xFF2E1F}, 90), c.form, c.w, c.h), p.lay(light({0xFFC670, 0xFF2E1F}, 30), c.form, c.w, c.h);
    auto apart = [&](const Painting &q) {  // the strongest difference between two of its parts, over its upper half
      float most = 0;
      for (int y = 0; y < c.h / 2; y += 3) for (int x = 0; x < c.w; x += 3) {
        const Field f = q.at(float(x), float(y));
        most = std::max(most, std::max({f.r, f.g, f.b}) - std::min({f.r, f.g, f.b}));
      }
      return most;
    };
    assert(apart(p) < apart(much) - 0.05f);
    assert(p.at(c.w * 0.1f, c.h - 1.0f).r < much.at(c.w * 0.1f, c.h - 1.0f).r - 0.1f && p.at(c.w * 0.5f, 0).r > 0.9f);
  }
  // It comes by degrees: no level at which a card jumps.
  for (int level = 1; level <= 100; ++level) {
    p.lay(light({0xFFC670, 0x1F1FFF}, level), Form::ROW, 232, 92), much.lay(light({0xFFC670, 0x1F1FFF}, level - 1), Form::ROW, 232, 92);
    for (float x : {20.0f, 210.0f}) assert(std::abs(p.at(x, 85).b - much.at(x, 85).b) < 0.02f);
  }
  printf("scene_colours: ok, nowhere darker than %.2f\n", darkest);
}
