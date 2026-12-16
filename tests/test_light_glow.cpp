// A light as its glow (light_glow.h): the edge stands where the level is, every strip of the glass is the same picture, and
// nothing is written outside it.
#include "components/smart_display/light_glow.h"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace light_glow;
using rgb565::Into;

static int bright(uint16_t p) { return (p >> 11) + (p >> 5 & 63) / 2 + (p & 31); }
static std::vector<uint16_t> paint(const Scene &s, int w, int h, int strip) {
  std::vector<uint16_t> px(size_t(w) * (h + 2), 0xABCD);
  for (int y = 0; y < h; y += strip) {
    Into out;
    out.pixels = px.data() + size_t(y + 1) * w; out.stride = w; out.x0 = 0; out.y0 = y; out.x1 = w; out.y1 = std::min(h, y + strip);
    s.paint(out);
  }
  for (int i = 0; i < w; ++i) assert(px[i] == 0xABCD && px[px.size() - 1 - i] == 0xABCD);
  return px;
}

int main() {
  for (bool dark : {true, false}) for (auto [w, h] : {std::pair{60, 40}, {216, 128}, {448, 118}, {200, 420}, {1200, 700}}) {
    Scene s;
    assert(s.build({w, h, dark ? 0x1C1C1Eu : 0xFFFFFFu, 0xFFFFFF, dark}));
    for (int fine : {260000, 4000}) for (float level : {0.0f, 0.01f, 0.33f, 0.68f, 1.0f}) for (float press : {0.0f, 1.0f}) {
      Moment m;
      assert(s.build({w, h, dark ? 0x1C1C1Eu : 0xFFFFFFu, 0xFFFFFF, dark, fine}));
      m.level = level; m.press = press; m.from = 0xFFC670; m.to = 0x5078FF; m.sweep = 0.5f; m.x = w * level; m.y = h / 2;
      s.set(m);
      const auto whole = paint(s, w, h, h);
      assert(whole == paint(s, w, h, 17));  // LVGL draws the glass in strips
      if (dark && level > 0.3f && level < 0.7f && press == 0) {
        assert(std::abs(s.edge - level * w) <= 2);
        const uint16_t *row = &whole[size_t(h / 2 + 1) * w];
        assert(bright(row[s.edge - 4]) > bright(row[s.edge + 4]) + 15);
      }
    }
  }
  // A lamp goes to a level on its spring and rests there; a finger has it at once.
  Motion m;
  m.goal = 0.6f;
  assert(!m.rests());
  int steps = 0;
  while (!m.rests() && ++steps < 200) m.step(0.033f);
  assert(steps < 60 && std::fabs(m.level.at - 0.6f) < 0.005f);
  m.finger = 0.2f;
  assert(std::fabs(m.target() - 0.2f) < 1e-6f);
  m.finger = NAN; m.goal = 0;
  m.stand();
  assert(m.rests() && m.level.at == 0);
  // A new colour runs over it, unless nothing may move.
  m.color(0xFF0000, false); m.stand();
  m.color(0x0000FF, true);
  assert(!m.rests());
  puts("light glow: ok");
}
