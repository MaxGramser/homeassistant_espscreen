#pragma once
// A lamp whose card is its light (the display Glow of a light tile, module scene_tiles, docs/SCENES.md): the card is
// filled with the lamp's own colour as far as it is dimmed, and past that edge its light falls off over the card.
//
// What it knows: sizes in pixels, the lamp's colour, the card's colour and how bright the lamp is. What it does not
// know: LVGL, an entity, the theme. Pure, so tests/test_light_glow.cpp runs it on a PC.
//
// A frame costs a few table reads a pixel. Right of the edge a colour depends on its column alone, so each of the four
// rows of the dither is worked out once and copied down. Left of it a pixel is the lamp's colour with more or less white
// in it: how much is looked up from how far the pixel is from the light's heart and from the finger, and the colour from
// a ramp of 64 steps that holds the dither.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "rgb565.h"
#include "roomy.h"

namespace light_glow {
using namespace rgb565;

// A spring that comes to rest at `to`: `response` in seconds, `bounce` 0 (none) to 1.
struct Spring {
  float at = 0, v = 0;
  void move(float to, float dt, float response, float bounce = 0) {
    const float k = 2 * PI / response, stiff = k * k, damp = 2 * k * (1 - bounce);
    const int n = std::max(1, int(std::ceil(dt / std::min(0.008f, response / 12))));
    for (int i = 0; i < n; ++i) { v += ((to - at) * stiff - v * damp) * dt / n; at += v * dt / n; }
  }
  bool rests(float to, float near) const { return std::fabs(to - at) < near && std::fabs(v) < near * 12; }
  void stand(float to) { at = to; v = 0; }
};

// ---- how it moves
struct Motion {
  Spring level, press;   // how bright it is drawn, 0 to 1, and how far the finger's light has spread
  float goal = 0;        // where it goes when no finger holds it
  float finger = NAN;    // where a finger holds it
  bool down = false;
  uint32_t from = 0, to = 0;  // the colour that leaves and the one that comes
  float sweep = 1;            // how far the new colour has crossed the card
  bool held() const { return std::isfinite(finger); }
  float target() const { return held() ? finger : goal; }
  void color(uint32_t next, bool moves) {
    if (next == to) return;
    from = sweep < 0.5f ? from : to; to = next; sweep = moves ? 0 : 1;
    if (!moves) from = next;
  }
  void step(float dt) {
    level.move(target(), dt, held() ? 0.10f : 0.50f);
    press.move(down ? 1 : 0, dt, 0.28f);
    sweep = std::min(1.0f, sweep + dt / 0.8f);
    if (rests()) stand();
  }
  bool rests() const { return level.rests(target(), 0.0015f) && press.rests(down, 0.01f) && sweep >= 1; }
  void stand() { level.stand(target()); press.stand(down); sweep = 1; from = to; }
};

struct Spec {
  int w = 0, h = 0;
  uint32_t ground = 0, white = 0;  // the card's colour; what a light is mixed with at its heart
  bool dark = false;                      // a dark card takes the light on it, a pale one is coloured by it
  int fine = 260000;  // pixels up to which every one is worked out; a larger card takes its light two by two
  bool operator==(const Spec &o) const { return w == o.w && h == o.h && ground == o.ground && white == o.white && dark == o.dark && fine == o.fine; }
};
struct Moment {
  float level = 0, press = 0, sweep = 1;
  uint32_t from = 0, to = 0;
  int x = 0, y = 0;  // the finger
};

constexpr int STEPS = 64;   // of white in the lamp's colour
constexpr uint8_t GRAIN[4][4] = {{0, 2, 1, 3}, {3, 1, 2, 0}, {1, 3, 0, 2}, {2, 0, 3, 1}};  // which pixel takes the step above
constexpr int TONES = 13;   // on the way from one colour to the next

struct Scene {
  Spec spec;
  Moment now;
  int edge = 0;        // the column the light's edge is in
  float part = 0;      // how much of that column is lit
  // The right side: four rows of the dither. The left: which tone a column has, and the ramps.
  roomy::List<uint16_t> falls;
  roomy::List<uint8_t> tone, across, down;
  struct Ramp { uint16_t px[STEPS][4][4]; };
  roomy::List<Ramp> ramps;
  std::array<uint8_t, 257> heart{}, under{};  // in quarters of a step, by the square of a distance
  int reach = 0;       // pixels: how far the finger's light reaches
  float amount = 0;

  bool build(const Spec &s) {
    if (s.w < 8 || s.h < 8) return false;
    if (spec == s && !falls.empty()) return true;
    spec = s;
    falls.assign(size_t(s.w) * 4, 0);
    tone.assign(s.w, 0);
    across.assign(s.w, 0);
    down.assign(s.h, 0);
    ramps.resize(TONES);
    for (int i = 0; i <= 256; ++i) {
      const float d = std::sqrt(i / 256.0f);
      heart[i] = uint8_t(STEPS * 4 * (0.14f + 0.40f * smooth(1, 0, d)));
      under[i] = uint8_t(STEPS * 4 * 0.40f * (1 - d) * (1 - d));
    }
    for (int y = 0; y < s.h; ++y) { const float v = (y / float(s.h) - 0.3f) * 0.6f / 0.75f; down[y] = uint8_t(std::min(128.0f, v * v * 256)); }
    return true;
  }
  static float over_card(float level) { return clamp01(level * 6); }
  Rgb tone_at(int i) const { return mix(rgb(now.from), rgb(now.to), i / float(TONES - 1)); }
  // What of the light falls on the card this far past its edge, and the card's colour under it.
  Rgb fallen(Rgb c, float far) const {
    const float f = amount * (0.07f + 0.11f * now.level + 0.34f * std::exp(-far * 16) + 0.12f * std::exp(-far * 4.5f));
    const Rgb g = rgb(spec.ground);
    if (!spec.dark) return mix(g, mix(c, rgb(spec.white), 0.25f), f * 1.1f);
    auto add = [&](uint8_t a, uint8_t b) { return uint8_t(std::min(255.0f, a + b * f * 0.80f)); };
    return {add(g.r, c.r), add(g.g, c.g), add(g.b, c.b)};
  }
  // Works this moment out; paint() then lays any part of it down.
  void set(const Moment &m) {
    const bool recolor = m.from != now.from || m.to != now.to || over_card(m.level) != amount || ramps_for != spec.ground + spec.dark;
    now = m;
    amount = over_card(m.level);
    const float w = float(spec.w), e = clamp01(m.level) * w;
    edge = std::min(spec.w, int(e)); part = e - edge;
    reach = m.press > 0.01f ? int(std::min(spec.w, spec.h) * (0.30f + 0.40f * m.press)) : 0;
    // The new colour comes from the corner the lamp's sign is in.
    const float r = smooth(0, 1, m.sweep) * w * 1.5f, soft = std::max(1.0f, w * 0.4f);
    uint32_t used = 0;
    for (int x = 0; x < spec.w; ++x) {
      tone[x] = m.sweep >= 1 ? TONES - 1 : uint8_t(std::lround(smooth(r, r - soft, float(x)) * (TONES - 1)));
      if (x <= edge) used |= 1u << tone[x];
      const float u = (x - e) / w / 0.75f;
      across[x] = uint8_t(std::min(128.0f, u * u * 256));
    }
    if (recolor) made = 0;
    ramps_for = spec.ground + spec.dark;
    for (int i = 0; i < TONES; ++i) if ((used & ~made) >> i & 1) ramp(i);
    made |= used;
    for (int x = edge; x < spec.w; ++x) {
      const Rgb c = fallen(tone_at(tone[x]), std::max(0.0f, x - e) / w);
      for (int y = 0; y < 4; ++y) falls[size_t(y) * spec.w + x] = pack(c, x, y);
    }
  }
  void paint(const Into &out) const {
    const int right = std::max(out.x0, edge), left = std::min(out.x1, edge);
    const bool coarse = spec.w * spec.h > spec.fine;
    std::vector<uint8_t> steps(coarse && left > out.x0 ? size_t(left + 1) / 2 : 0);
    int worked = -1;
    for (int y = out.y0; y < out.y1; ++y) {
      const auto row = out.row(y);
      const int dy = down[y];
      const uint8_t *grain = GRAIN[y & 3];
      if (!steps.empty()) {
        // How white it is, once for two pixels of two rows; the colours keep the dither of every pixel.
        if (worked != y / 2) whites(steps, out.x0 / 2, worked = y / 2);
        for (int x = out.x0; x < left;) {
          const auto &ramp = ramps[tone[x]].px;
          for (const uint8_t same = tone[x]; x < left && tone[x] == same; ++x) row[x] = ramp[steps[x / 2]][y & 3][x & 3];
        }
      } else for (int x = out.x0; x < left;) {
        // A run of one tone, and the finger's light over part of it.
        int end = x + 1;
        while (end < left && tone[end] == tone[x]) ++end;
        const auto &ramp = ramps[tone[x]].px;
        int from = end, to = end;
        const int ly = y - now.y;
        if (reach && std::abs(ly) < reach) {
          const int half = int(std::sqrt(float(reach * reach - ly * ly)));
          from = std::clamp(now.x - half, x, end); to = std::clamp(now.x + half, from, end);
        }
        for (; x < from; ++x) row[x] = ramp[(heart[across[x] + dy] + grain[x & 3]) >> 2][y & 3][x & 3];
        const uint32_t scale = reach ? (256u << 12) / uint32_t(reach * reach) : 0;
        for (; x < to; ++x) {
          const int lx = x - now.x;
          const uint32_t d = std::min<uint32_t>(256, uint32_t(lx * lx + ly * ly) * scale >> 12);
          row[x] = ramp[std::min(STEPS - 1, (heart[across[x] + dy] + under[d] + grain[x & 3]) >> 2)][y & 3][x & 3];
        }
        for (; x < end; ++x) row[x] = ramp[(heart[across[x] + dy] + grain[x & 3]) >> 2][y & 3][x & 3];
      }
      if (right < out.x1) {
        std::memcpy(&row[right], &falls[size_t(y & 3) * spec.w + right], size_t(out.x1 - right) * 2);
        const int ly = y - now.y;
        if (reach && std::abs(ly) < reach) {
          const int half = int(std::sqrt(float(reach * reach - ly * ly)));
          const uint16_t white = pack(rgb(spec.white), 0, 0);
          const uint32_t scale = (256u << 12) / uint32_t(reach * reach);
          for (int x = std::max(right, now.x - half); x < std::min(out.x1, now.x + half); ++x) {
            const int lx = x - now.x;
            const uint32_t d = std::min<uint32_t>(256, uint32_t(lx * lx + ly * ly) * scale >> 12);
            if (const uint32_t k = (under[d] * (spec.dark && now.level < 0.02f ? 1 : 2) + BAYER[y & 3][x & 3]) >> 4) row[x] = over(white, row[x], k);
          }
        }
        // The edge runs through this column.
        if (right == edge && edge < spec.w && part > 0.02f)
          row[edge] = over(ramps[tone[edge]].px[heart[across[edge] + dy] >> 2][y & 3][edge & 3], row[edge], uint32_t(part * 32));
      }
    }
  }
  // Whether dark words read on the lit side.
  bool bright() const {
    const Rgb c = mix(rgb(now.to), rgb(spec.white), 0.3f);
    return c.r * 0.299f + c.g * 0.587f + c.b * 0.114f > 118;
  }
 private:
  uint32_t made = 0, ramps_for = ~0u;
  // The steps of white of one row of blocks, two pixels wide and high, from block `first` on.
  void whites(std::vector<uint8_t> &steps, int first, int block) const {
    const int y = block * 2, ly = y - now.y, dy = down[y], many = int(steps.size());
    const uint8_t *grain = GRAIN[block & 3];
    int from = many, to = many;
    if (reach && std::abs(ly) < reach) {
      const int half = int(std::sqrt(float(reach * reach - ly * ly)));
      from = std::clamp((now.x - half) / 2, first, many); to = std::clamp((now.x + half) / 2, from, many);
    }
    const uint32_t scale = reach ? (256u << 12) / uint32_t(reach * reach) : 0;
    for (int i = first; i < many; ++i) {
      int white = heart[across[i * 2] + dy] + grain[i & 3];
      if (i >= from && i < to) {
        const int lx = i * 2 - now.x;
        white += under[std::min<uint32_t>(256, uint32_t(lx * lx + ly * ly) * scale >> 12)];
      }
      steps[i] = uint8_t(std::min(STEPS - 1, white >> 2));
    }
  }
  void ramp(int i) {
    const Rgb c = tone_at(i), dim = fallen(c, 0);
    for (int s = 0; s < STEPS; ++s) {
      const Rgb on = mix(dim, mix(c, rgb(spec.white), s / float(STEPS)), amount);
      for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) ramps[i].px[s][y][x] = pack(on, x, y);
    }
  }
};
}  // namespace light_glow
