#pragma once
// The ink of words that stand on a drawing: dark or light, by what is behind them. A cover under the page's title, a
// scene in the colours of its lamps, a photo, a radar: the words have to read on any of it, and still belong to it.
// One rule for all of them; who draws says where the words are and gives the points behind them (docs/THEME.md).
//
//   1. An ink that reads at every point behind the words needs no help: of the two the one that stands out most.
//   2. Only where neither does (bright and dark side by side) the drawing gives way behind the words, in its own
//   colour:
//      into the dark under light words (a photo, a cover), or into the light under dark ones (`Way`), for a drawing
//      that is light itself and should not turn dark.
//
// On a drawing that is light all over, words and signs need neither of the two: `deep` gives them the drawing's own
// colour, only as deep as it takes to read, which is kinder to look at than near black.
//
// Reading is a difference in tone: L*, 0 black to 100 white, the lightness an eye sees. HSL's is a sum of numbers, by
// which pure yellow and pure blue are as light as each other (50 %); their tones are 97 and 32. A difference of 40
// tones is at least WCAG's contrast of 3, its rule for large and bold words and for signs; 52 is about 4.5, its rule
// for small ones (`SMALL`).
//
// Pure: no LVGL, no screen (tests/test_ground_ink.cpp, and tests/test_bar_ink.cpp for the bars).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ground_ink {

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
// What words ask of their ground: from where they read, what a dusk aims for, and when one that stands may go.
struct Need {
  float reads = READS, well = WELL, leaves = LEAVES;
};

constexpr Need LARGE{}, SMALL{52, 56, 54};
enum class Way : uint8_t { DARKER, LIGHTER };  // where a drawing goes behind words that do not read on it
constexpr float TURNS = 12;         // and an ink that reads stays until the other stands out by this much more
constexpr float MISSES = 0.05f;     // of the points that may read worse: a line that crosses the words, a star
constexpr int DARK = 0, LIGHT = 1;  // the ink of the light look, and of the dark

// What is behind the words, for both inks.
struct Ground {
  float stands[2] = {0, 0};  // the tones between the ink and the worst twentieth of the points
  Rgb dusk;                  // the drawing's own colour, gone dark, or light
  int strength = 0;          // tenths of it over the drawing by which that way's ink reads well
  bool seen = false;
  Need need;
  Way way = Way::DARKER;
  constexpr int helped() const { return way == Way::DARKER ? LIGHT : DARK; }  // the ink a dusk is for
};

// The tones between `ink` and what is behind all but the worst twentieth of its words, under `by` tenths of `over`. On
// its wrong side (light ink on a ground lighter still) a point is no contrast at all, not a large one.
inline float stands(const std::vector<Rgb> &points, Rgb ink, Rgb over = {}, int by = 0) {
  const float own = tone(ink);
  const bool light = own > 50;
  std::vector<float> apart;
  apart.reserve(points.size());
  for (const Rgb &c : points) {
    const float t = tone(mix(c, over, by));
    apart.push_back(light ? own - t : t - own);
  }
  const size_t worst = size_t(points.size() * MISSES);
  std::nth_element(apart.begin(), apart.begin() + worst, apart.end());
  return apart[worst];
}

inline Ground read(const std::vector<Rgb> &points, Rgb dark, Rgb light, Need need = LARGE, Way way = Way::DARKER) {
  Ground out;
  out.need = need, out.way = way;
  if (points.empty()) return out;
  out.seen = true;
  out.stands[DARK] = stands(points, dark), out.stands[LIGHT] = stands(points, light);
  if (std::max(out.stands[DARK], out.stands[LIGHT]) >= need.leaves) return out;
  uint32_t r = 0, g = 0, b = 0;
  for (const Rgb &c : points) r += c.r, g += c.g, b += c.b;
  const auto n = uint32_t(points.size());
  out.dusk =
      mix({uint8_t(r / n), uint8_t(g / n), uint8_t(b / n)}, way == Way::DARKER ? Rgb{0, 0, 0} : Rgb{255, 255, 255}, 8);
  const Rgb ink = way == Way::DARKER ? light : dark;
  for (out.strength = 1; out.strength < 9 && stands(points, ink, out.dusk, out.strength) < need.well;) ++out.strength;
  return out;
}

constexpr float DEEP_SIGN = 46, DEEP_WORDS = 56;  // the tones between a light drawing and ink in its own colour
constexpr float COLOURFUL = 0.72f;                // as full as that colour gets (HSL): pure red on pink hurts

// Ink in the colour of what it stands on: the points' average, deeper step by step until it stands out this much.
inline Rgb deep(const std::vector<Rgb> &points, float apart) {
  if (points.empty()) return {};
  float sum[3] = {0, 0, 0};
  for (const Rgb &c : points) sum[0] += c.r, sum[1] += c.g, sum[2] += c.b;
  for (float &v : sum) v /= 255.0f * points.size();
  const float top = std::max({sum[0], sum[1], sum[2]}), low = std::min({sum[0], sum[1], sum[2]}), span = top - low;
  const float full = span < 0.004f ? 0 : std::min(COLOURFUL, span / (1 - std::fabs(top + low - 1)));
  Rgb out;
  for (float light = 0.6f; light > 0; light -= 0.01f) {
    // The same hue at another lightness: each part keeps its place between the lowest and the highest.
    const float reach = full * (1 - std::fabs(2 * light - 1));
    auto part = [&](float v) {
      return uint8_t(255 * (light - reach / 2 + (span > 0 ? (v - low) / span * reach : reach / 2)) + 0.5f);
    };
    out = {part(sum[0]), part(sum[1]), part(sum[2])};
    if (stands(points, out) >= apart) break;
  }
  return out;
}

struct Choice {
  int ink = -1;  // DARK or LIGHT, -1 before anything was read
  bool dusk = false;
};

// One piece of words. What stands now stays while it reads and the other is not clearly better.
inline Choice choose(const Ground &g, Choice now) {
  if (!g.seen) return {now.ink, false};
  const float need = now.dusk ? g.need.leaves : g.need.reads;
  int ink = g.stands[LIGHT] > g.stands[DARK] ? LIGHT : DARK;
  if (now.ink >= 0 && !now.dusk && g.stands[now.ink] >= need && g.stands[ink] <= g.stands[now.ink] + TURNS)
    ink = now.ink;
  if (g.stands[ink] >= need) return {ink, false};
  return {g.helped(), true};
}
}  // namespace ground_ink
