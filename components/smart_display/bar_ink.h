#pragma once
// The ink of a bar that stands on a drawing (docs/PLUGINS.md "Takeover"): dark or light, by what is behind its words. A
// plugin's radar, a photo, a sky: the bar's words have to read on any of it, and still belong to it.
//
//   1. An ink that reads at every point behind the words needs no help: of the two the one that stands out most.
//   2. Only where neither does (bright and dark side by side, as in a photo) the drawing goes away into the dark
//   towards
//      the edge of the glass, as a player's cover does behind its keys, and the ink is the light one.
//
// Reading is a difference in tone: L*, 0 black to 100 white, the lightness an eye sees. HSL's is a sum of numbers, by
// which pure yellow and pure blue are as light as each other (50 %); their tones are 97 and 32. A difference of 40
// tones is at least WCAG's contrast of 3, its rule for large and bold words, wherever on the scale the two stand.
//
// Pure: no LVGL, no screen (tests/test_bar_ink.cpp).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bar_ink {

struct Rgb {
  uint8_t r = 0, g = 0, b = 0;
};

constexpr Rgb rgb(uint32_t hex) { return {uint8_t(hex >> 16), uint8_t(hex >> 8), uint8_t(hex)}; }
constexpr uint32_t hex(Rgb c) { return uint32_t(c.r) << 16 | uint32_t(c.g) << 8 | c.b; }
// `by` 0 to 10 tenths of `to` over `from`, as a layer of that opacity mixes.
constexpr uint8_t mix(uint8_t from, uint8_t to, int by) { return uint8_t((from * (10 - by) + to * by + 5) / 10); }
constexpr Rgb mix(Rgb from, Rgb to, int by) {
  return {mix(from.r, to.r, by), mix(from.g, to.g, by), mix(from.b, to.b, by)};
}

inline float tone(Rgb c) {
  static const auto linear = [] {
    std::array<float, 256> t{};
    for (int i = 0; i < 256; ++i) {
      const float s = i / 255.0f;
      t[i] = s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
    }
    return t;
  }();
  const float y = 0.2126f * linear[c.r] + 0.7152f * linear[c.g] + 0.0722f * linear[c.b];
  return y <= 0.008856f ? 903.3f * y : 116.0f * std::cbrt(y) - 16.0f;
}

constexpr float READS = 40;   // tones between ink and ground
constexpr float WELL = 52;    // and what a dusk aims for, once there is one: the bar's quieter words read too
constexpr float LEAVES = 44;  // a dusk that stands goes at this, so a drawing that moves does not make it come and go
constexpr float TURNS = 12;   // and an ink that reads stays until the other stands out by this much more
constexpr float MISSES = 0.05f;     // of the points that may read worse: a line that crosses the words, a star
constexpr int DARK = 0, LIGHT = 1;  // the ink of the light look, and of the dark

// What is behind a bar's words, for both inks.
struct Ground {
  float stands[2] = {0, 0};  // the tones between the ink and the worst twentieth of the points
  Rgb dusk;                  // the drawing's own colour, gone dark
  int strength = 0;          // tenths of it over the drawing by which the light ink reads well
  bool seen = false;
};

// The tones between `ink` and what is behind all but the worst twentieth of its words, under `by` tenths of `over`. On
// its wrong side (light ink on a ground lighter still) a point is no contrast at all, not a large one.
inline float stands(const std::vector<Rgb> &points, Rgb ink, Rgb over = {}, int by = 0) {
  const float own = tone(ink);
  std::vector<float> apart;
  apart.reserve(points.size());
  for (const Rgb &c : points) {
    const float t = tone(mix(c, over, by));
    apart.push_back(own > 50 ? own - t : t - own);
  }
  const size_t worst = size_t(points.size() * MISSES);
  std::nth_element(apart.begin(), apart.begin() + worst, apart.end());
  return apart[worst];
}

inline Ground read(const std::vector<Rgb> &points, Rgb dark, Rgb light) {
  Ground out;
  if (points.empty()) return out;
  out.seen = true;
  out.stands[DARK] = stands(points, dark), out.stands[LIGHT] = stands(points, light);
  if (std::max(out.stands[DARK], out.stands[LIGHT]) >= LEAVES) return out;
  uint32_t r = 0, g = 0, b = 0;
  for (const Rgb &c : points) r += c.r, g += c.g, b += c.b;
  const auto n = uint32_t(points.size());
  out.dusk = mix({uint8_t(r / n), uint8_t(g / n), uint8_t(b / n)}, {0, 0, 0}, 8);
  for (out.strength = 1; out.strength < 9 && stands(points, light, out.dusk, out.strength) < WELL;) ++out.strength;
  return out;
}

struct Choice {
  int ink = -1;  // DARK or LIGHT, -1 before anything was read
  bool dusk = false;
};

// One bar. What stands now stays while it reads and the other is not clearly better.
inline Choice choose(const Ground &g, Choice now) {
  if (!g.seen) return {now.ink, false};
  const float need = now.dusk ? LEAVES : READS;
  int ink = g.stands[LIGHT] > g.stands[DARK] ? LIGHT : DARK;
  if (now.ink >= 0 && !now.dusk && g.stands[now.ink] >= need && g.stands[ink] <= g.stands[now.ink] + TURNS)
    ink = now.ink;
  if (g.stands[ink] >= need) return {ink, false};
  return {LIGHT, true};
}

// The top bar and the page bar together: one ink for both where it reads under both, for a page is one picture; else
// each its own. A dusk is never laid for that alone.
inline std::array<Choice, 2> choose(const Ground &top, const Ground &foot, std::array<Choice, 2> now) {
  const std::array<Choice, 2> own{choose(top, now[0]), choose(foot, now[1])};
  // A bar without words (a page alone has no page bar) goes with the other.
  if (!top.seen) return {Choice{own[1].ink, false}, own[1]};
  if (!foot.seen) return {own[0], Choice{own[0].ink, false}};
  if (own[0].ink == own[1].ink) return own;
  const auto least = [&](int ink) {
    const float a = own[0].dusk ? (ink == LIGHT ? WELL : 0) : top.stands[ink];
    const float b = own[1].dusk ? (ink == LIGHT ? WELL : 0) : foot.stands[ink];
    return std::min(a, b);
  };
  const int first = now[0].ink >= 0 && now[0].ink == now[1].ink ? now[0].ink
                    : least(LIGHT) > least(DARK)                ? LIGHT
                                                                : DARK;
  for (int ink : {first, 1 - first})
    if (least(ink) >= READS) return {Choice{ink, own[0].dusk}, Choice{ink, own[1].dusk}};
  return own;
}

}  // namespace bar_ink
