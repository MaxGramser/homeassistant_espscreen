#pragma once
// A player that takes the whole page (docs/MEDIA_SHOW.md): where its cover, its words and its keys go on the glass, and
// the colours they take from the cover. Pure arithmetic, free of LVGL and ESPHome, so tests/test_media_show.cpp checks
// every glass on a PC; media_show_lvgl.h draws it, in the editor too (its firmware preview).
//
// The glass's own shape decides. About as wide as it is high, the cover is the glass: at rest there is the cover, the
// track and one key, and a tap brings the other keys over it. On a wide glass the cover stands against three edges and
// goes over into one dark colour of its own, with the words and the keys on that; on an upright one it stands at the
// top and goes over downwards.
//
// What it does not know: which keys a player has (tile_controls.h), and how the cover is painted (picture_paint.py
// _on_stage, by the shade tile_picture.h asks for).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "media_card.h"

namespace media_show {
using media_card::Rect;

enum class Shape : uint8_t { GLASS, SIDE, FOOT };

// Five to four either way is about square, as a cover on the screensaver has it (saver_view.h SQUARE).
inline Shape shape(int width, int height) {
  return width * 4 > height * 5 ? Shape::SIDE : height * 4 > width * 5 ? Shape::FOOT : Shape::GLASS;
}

struct Metrics {
  int width = 0, height = 0;                       // the glass
  int left = 0, right = 0, top = 0, foot = 0;      // where the card's content begins and ends on it, between the bars
  int gap = 0;                                     // between two parts: 2 mm
  int key = 0, play = 0, disc = 0;                 // a key, the play key, the one key at rest
  int bar = 0;                                     // the bar's height, and half of it that of the line at rest
  int title_h = 0, artist_h = 0, time_h = 0, time_w = 0;  // the title whole, one line of the others, a time's width
  bool keys = false;                               // the keys are over the cover; always so beside or under it
  bool volume = false;                             // the player takes the two volume keys
};

struct Layout {
  Shape shape = Shape::GLASS;
  Rect picture;                                    // on the glass, as all of them
  Rect title, artist, elapsed, total, bar, previous, play, next, minus, plus, line;
  int dusk = 0;                                    // where the dark behind the keys over the cover begins, 0 for none
};

// Where the cover stands. It leaves the words two fifths of a glass that is wide or high by little.
inline Rect picture(int width, int height) {
  switch (shape(width, height)) {
    case Shape::SIDE: return {0, 0, std::min(height, width * 3 / 5), height};
    case Shape::FOOT: return {0, 0, width, std::min(width, height * 3 / 5)};
    default: return {0, 0, width, height};
  }
}

// The column the words and the keys stand in: from the cover's last dark strip where they stand beside it.
inline Rect column(const Metrics &m) {
  const Rect cover = picture(m.width, m.height);
  const int x = shape(m.width, m.height) == Shape::SIDE ? cover.w - m.gap : m.left;
  return {x, m.top, std::max(1, m.right - x), std::max(1, m.foot - m.top)};
}

inline bool with_keys(const Metrics &m) { return m.keys || shape(m.width, m.height) != Shape::GLASS; }

// The room a title has: less the one key at rest beside it.
inline int words_w(const Metrics &m) {
  return std::max(1, column(m).w - (with_keys(m) ? 0 : m.disc + 2 * m.gap));
}

inline Layout layout(const Metrics &m) {
  Layout l;
  l.shape = shape(m.width, m.height);
  l.picture = picture(m.width, m.height);
  const Rect c = column(m);
  const int words = words_w(m);
  if (!with_keys(m)) {
    const int block = std::max(m.title_h + m.artist_h, m.disc), y = m.foot - block;
    l.title = {c.x, y + (block - m.title_h - m.artist_h) / 2, words, m.title_h};
    l.artist = {c.x, l.title.bottom(), words, m.artist_h};
    l.play = {c.x + c.w - m.disc, y + (block - m.disc) / 2, m.disc, m.disc};
    const int thin = std::max(3, m.bar / 2);
    l.line = {0, m.height - thin, m.width, thin};
    return l;
  }
  // The three keys around the middle. The volume's stand at the ends of their row, or under them where the row has no
  // room for five.
  const int main = std::max(m.key, std::min(m.play, c.w - 2 * (m.key + 1)));  // smaller in a narrow column
  const int half = c.w / 2, reach = (m.key + 1) / 2, least = (main + 1) / 2 + reach;
  const int beside = half - m.key - m.gap / 2 - reach;
  const bool five = m.volume && beside >= least;
  const int off = std::clamp(main * 23 / 20, least, std::max(least, five ? beside : half - reach));
  const int time_h = std::max(m.time_h, m.bar);
  const auto high = [&](int gap, bool below) {
    return m.title_h + m.artist_h + gap + time_h + gap + main + (below ? gap / 2 + m.key : 0);
  };
  // From the cover's dark on: an upright glass has that under the cover.
  const int from = l.shape == Shape::FOOT ? std::max(m.top, l.picture.h * 9 / 10) : m.top, room = m.foot - from;
  int gap = l.shape == Shape::GLASS ? m.gap : 2 * m.gap;
  bool below = m.volume && !five;
  if (high(gap, below) > room) gap = m.gap;
  if (high(gap, below) > room) below = false;
  if (high(gap, below) > room) gap = std::max(0, m.gap / 3);
  const int spare = std::max(0, room - high(gap, below));
  int y = from + (l.shape == Shape::GLASS ? spare : spare / 2);
  l.title = {c.x, y, words, m.title_h};
  l.artist = {c.x, l.title.bottom(), words, m.artist_h};
  y = l.artist.bottom() + gap;
  l.elapsed = {c.x, y + (time_h - m.time_h) / 2, m.time_w, m.time_h};
  l.total = {c.x + c.w - m.time_w, l.elapsed.y, m.time_w, m.time_h};
  l.bar = {l.elapsed.right() + m.gap, y + (time_h - m.bar) / 2, std::max(1, c.w - 2 * (m.time_w + m.gap)), m.bar};
  y += time_h + gap;
  const int middle = c.x + half, row = y + main / 2;
  const auto key = [&](int x, int at_y, int side) { return Rect{x - side / 2, at_y - side / 2, side, side}; };
  l.play = key(middle, row, main);
  l.previous = key(middle - off, row, m.key);
  l.next = key(middle + off, row, m.key);
  if (five) {
    l.minus = {c.x, row - m.key / 2, m.key, m.key};
    l.plus = {c.x + c.w - m.key, row - m.key / 2, m.key, m.key};
  } else if (below) {
    const int under = y + main + gap / 2 + m.key / 2;
    l.minus = key(middle - off, under, m.key);
    l.plus = key(middle + off, under, m.key);
  }
  if (l.shape == Shape::GLASS) l.dusk = std::max(0, l.title.y - m.height / 5);
  return l;
}

// ---- The colours, from the one the cover went over into (0xRRGGBB) ----
struct Hsl {
  float hue = 0, vivid = 0, light = 0;  // of 1
};

inline Hsl hsl(uint32_t rgb) {
  const float r = (rgb >> 16 & 255) / 255.0f, g = (rgb >> 8 & 255) / 255.0f, b = (rgb & 255) / 255.0f;
  const float high = std::max({r, g, b}), low = std::min({r, g, b}), span = high - low;
  Hsl c;
  c.light = (high + low) / 2;
  if (span <= 0) return c;
  c.vivid = span / (1 - std::fabs(2 * c.light - 1));
  c.hue = high == r ? (g - b) / span + (g < b ? 6 : 0) : high == g ? (b - r) / span + 2 : (r - g) / span + 4;
  c.hue /= 6;
  return c;
}

inline uint32_t rgb(const Hsl &c) {
  const float reach = c.vivid * std::min(c.light, 1 - c.light);
  const auto channel = [&](int n) {
    const float k = std::fmod(n + c.hue * 12, 12.0f);
    return uint32_t(std::lround(255 * (c.light - reach * std::max(-1.0f, std::min({k - 3, 9 - k, 1.0f})))));
  };
  return channel(0) << 16 | channel(8) << 8 | channel(4);
}

// The play key and the bar: the cover's colour, light enough for a dark glyph and to stand out on its own dark.
constexpr float TINT_LIGHT = 0.90f, TINT_VIVID = 0.75f;
inline uint32_t tint(uint32_t ground) {
  const Hsl c = hsl(ground);
  return rgb({c.hue, std::min(TINT_VIVID, c.vivid * 1.3f), TINT_LIGHT});
}

// How long the keys stay over a cover after the last touch of one.
constexpr uint32_t KEYS_MS = 6000;
// How long the line under the title says the volume after it changed.
constexpr uint32_t VOLUME_MS = 2500;
}  // namespace media_show
