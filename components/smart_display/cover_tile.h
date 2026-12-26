#pragma once
// Optional cover controls use measured space and physical touch sizes. Returning
// no layout leaves the primary controls intact and tilt in the detail view.
#include "tall_tile.h"
#include <cmath>
#include <cstdint>
namespace cover_tile {
using tall_tile::Rect;
// The slats of a tilt slider, seen from the side at their angle (firmware 0.57.0): fully open (100) they lie flat and
// the light passes between them, closed (0) they stand nearly upright and overlap into one surface. A standing slider
// stacks them; a lying one puts them side by side, turned a quarter. They are drawn behind the slider's handle, in a
// pale tint, so the handle stays what the eye takes first. `step` is the least distance between two slats (3 mm).
struct Slat {
  float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
};

struct Slats {
  std::array<Slat, 16> slat{};
  int count = 0;
  int width = 0;
};

// The angle the slats stand at, 0 flat (open) to 72 degrees (closed). Home Assistant's rule: 0 closed, 100 open.
// `at_half`: a blind that is open at 50 and closed at 0 and 100 (the tile's tilt_open option), its slats turning one
// way below 50 and the other way above it.
inline float slat_angle(float tilt, bool at_half = false) {
  if (!std::isfinite(tilt)) tilt = 50;
  tilt = std::max(0.0f, std::min(100.0f, tilt));
  const float closed = at_half ? (tilt - 50.0f) / 50.0f : 1.0f - tilt / 100.0f;
  return closed * 72.0f * 3.14159265f / 180.0f;
}

inline Slats slats(int w, int h, float tilt, int step, int thickness, bool at_half = false) {
  Slats out;
  if (w <= 0 || h <= 0 || step <= 0) return out;
  const bool lying = w > h;
  const int across = lying ? h : w, along = lying ? w : h;
  const int pitch = std::max(step, std::min(across * 42 / 100, along / 9));
  const float half = std::max(1.0f, std::min({across * 0.30f, pitch * 0.78f, (along - thickness) / 2.0f}));
  const int n = std::max(1, std::min(16, (along - 2 * (int) half - thickness) / pitch + 1));
  const float a = slat_angle(tilt, at_half), c = std::cos(a) * half, s = std::sin(a) * half;
  const float first = (along - (n - 1) * pitch) / 2.0f, middle = across / 2.0f;
  for (int i = 0; i < n; ++i) {
    const float at = first + i * pitch;
    out.slat[i] = lying ? Slat{at - s, middle - c, at + s, middle + c} : Slat{middle - c, at - s, middle + c, at + s};
  }
  out.count = n;
  out.width = thickness;
  return out;
}

// What a cover card draws beside its heading, from the room it has (firmware 0.57.0). Group 0 is the chosen primary
// control (the position slider or open/stop/close), group 1 the slats (their slider or their keys), group 2 the
// open/stop/close a positional blind gets beside its sliders where there is room for them too. The richest that fits:
//   COLUMNS_KEYS   the sliders standing side by side, the keys in a row under them
//   COLUMNS_SIDE   the sliders standing, the keys stacked beside them (a card wider than tall)
//   COLUMNS        the sliders (or key stacks) standing side by side, a caption under each
//   ROWS           each group lying in a row of its own, a slider as a bar (Home Assistant's tile features stacked)
//   SWAP           one row and a key that turns it from the primary control to the slats and back
// A bar or a key may be drawn at `bar` (85 % of a finger, the size of the tile's own bars) where a whole finger does
// not fit; a standing slider needs `slider_min`. A card one row high lays its groups only (`standing` false): two
// thin standing sliders beside a name read worse than two bars. Nothing fits: no layout, and the card keeps its
// primary.
enum Tier { NONE = 0, SWAP, ROWS, COLUMNS, COLUMNS_SIDE, COLUMNS_KEYS, WINDOW };
struct Group {
  Rect area, control, caption;
  int keys = 0;
  bool slider = false, horizontal = false, lying = false;
};

struct Layout {
  bool fits = false;
  Tier tier = NONE;
  std::array<Group, 3> groups{};
  Rect swap{};
};

inline int bar_height(int touch) { return touch * 85 / 100; }
// A cover's position as a window (docs/COVERS.md): the cover drawn as large as the card has room, a blind's slats in a
// narrower window beside it, and its keys in a row under them where that leaves a window worth looking at. `least` is
// the lowest one (9 mm); `chosen` says the tile chose the keys, so without room for both there is no window and the
// card keeps its keys. A window is at most `most` times as wide as high: three for one that is drawn, and as wide as
// the card for the flat form, which has no proportions to keep. `takes`: what a page bar took of the height; whether
// keys nobody chose come along is decided as without it. `alone`: a blind whose slats are all the tile shows (it only
// turns them, or only they were chosen): their window takes the cover's place, as large and in the same proportions,
// group 1 with group 0 empty.
inline Layout window_layout(Rect body, int touch, int gap, int least, bool tilt, int keys, bool chosen, bool one_row,
                            int most = 3, int takes = 0, bool alone = false) {
  Layout l;
  if (alone) {
    if (body.h < least || body.w < std::max(least, touch)) return l;
    const int w = std::min(body.w, most * body.h);
    l.groups[1].slider = true;
    l.groups[1].area = l.groups[1].control = {body.x + (body.w - w) / 2, body.y, w, body.h};
    l.tier = WINDOW;
    l.fits = true;
    return l;
  }
  const int bar = bar_height(touch), row = bar + 2 * gap,
            key_w = keys ? std::min(body.w, keys * 2 * touch + (keys - 1) * gap) : 0;
  const bool under = keys && !one_row && body.w >= keys * bar + (keys - 1) * gap && body.h - row >= least &&
                     (chosen || body.h + takes - row >= 3 * touch);
  if (chosen && !under) return l;
  const int h = body.h - (under ? row : 0);
  if (h < least || body.w < 2 * least) return l;
  const int tw = tilt && body.w >= 4 * touch ? std::min(body.w / 4, std::max(touch, h)) : 0,
            beside = tw ? tw + 2 * gap : 0;
  const int w = std::min(body.w - beside, most * h), x = body.x + (body.w - w - beside) / 2;
  l.groups[0].slider = true;
  l.groups[0].area = l.groups[0].control = {x, body.y, w, h};
  if (tw) {
    l.groups[1].slider = true;
    l.groups[1].area = l.groups[1].control = {x + w + 2 * gap, body.y, tw, h};
  }
  if (under) {
    auto &k = l.groups[2];
    k.keys = keys;
    k.horizontal = true;
    k.area = k.control = {body.x + (body.w - key_w) / 2, body.bottom() - bar, key_w, bar};
  }
  l.tier = WINDOW;
  l.fits = true;
  return l;
}

// The keys of the cover's own card beside its window (a wide, low glass): `columns` stacks of keys `w` by `h`, 0 for
// rows of keys. One stack of whole keys where it fits, as wide as `most` at most. Else rows, as long as a key in one is
// no narrower than it is high; and where they would be squeezed, stacks again: the cover's keys, and its slats' in a
// second one, each key as high as the room gives and never smaller than a finger (`touch`).
struct CardKeys {
  int columns = 0, w = 0, h = 0;
};

inline CardKeys card_keys(int width, int height, int key, int gap, int touch, int most, int keys, int tilt_keys) {
  const int all = keys + tilt_keys, longest = std::max(keys, tilt_keys);
  if (all < 1) return {};
  if (all * key + (all - 1) * gap <= height) return {1, std::min(width, most), key};
  if ((width - (longest - 1) * gap) / longest >= key) return {};
  const int columns = keys && tilt_keys ? 2 : 1, w = std::min((width - (columns - 1) * gap) / columns, most),
            h = std::min(key, (height - (longest - 1) * gap) / longest);
  return w >= touch && h >= touch ? CardKeys{columns, w, h} : CardKeys{};
}

// What a tile of sliders and keys is laid out for: the room, a finger, and the two groups (the cover's own and its
// slats'), each a slider or keys.
struct Asked {
  Rect body;
  int touch, gap, caption, slider_min;
  bool has[2], slider[2];
  int keys[3];  // of the cover, of its slats, and the three beside a slider

  int bar() const { return bar_height(this->touch); }
  int count() const { return this->has[0] + this->has[1]; }
  // `n` things of `size` with the gaps between them, and the size `n` of them get in a room.
  int along(int n, int size) const { return n * size + (n - 1) * this->gap; }
  int share(int room, int n) const { return (room - (n - 1) * this->gap) / n; }
};

// Where the keys that go with a slider stand.
enum class Extra : uint8_t { NONE, UNDER, BESIDE };

// How wide each group of a standing tile is, and how its keys lie: a stack as long as each key keeps a bar's height,
// else a row as high as the room. False where one would be narrower than a finger.
struct Columns {
  int height = 0;  // of the controls, above their captions
  int width[2] = {0, 0}, key[2] = {0, 0};
  bool row[2] = {false, false};
  int total = 0;
};

inline bool measure_columns(const Asked &a, Extra extra, Columns &c) {
  const auto &body = a.body;
  const int bar = a.bar(), apart = 2 * a.gap, beside = extra == Extra::BESIDE ? a.touch + apart : 0;
  c.height = body.h - a.caption - a.gap - (extra == Extra::UNDER ? bar + a.gap : 0);
  if (c.height < bar || ((a.slider[0] || a.slider[1]) && c.height < a.slider_min)) return false;
  const int preferred = std::min((body.w - beside - apart * (a.count() - 1)) / a.count(), 2 * a.touch);
  if (beside && preferred < a.touch * 3 / 2) return false;
  for (int i = 0; i < 2; ++i) {
    if (!a.has[i]) continue;
    const int n = a.keys[i];
    c.row[i] = n && a.share(c.height, n) < bar;
    if (n) c.key[i] = std::min(a.touch, c.row[i] ? c.height : a.share(c.height, n));
    c.width[i] = c.row[i] ? a.along(n, c.key[i]) : preferred;
    if (c.width[i] < a.touch && !(c.row[i] && c.width[i] >= n * bar)) return false;
  }
  c.total = c.width[0] + c.width[1] + (a.count() == 2 ? apart : 0) + beside;
  if (c.total > body.w) return false;
  const int least = 3 * bar + 2 * a.gap;  // of the three keys with a slider
  return !(extra == Extra::BESIDE && body.h < least) && !(extra == Extra::UNDER && body.w < least);
}

// Standing: the groups side by side, each with its caption under it.
inline Layout columns(const Asked &a, Extra extra) {
  Layout l;
  Columns c;
  if (!measure_columns(a, extra, c)) return l;
  const auto &body = a.body;
  const int gap = a.gap, tall = c.height + gap + a.caption;
  int x = body.x + (body.w - c.total) / 2;
  for (int i = 0; i < 2; ++i) {
    if (!a.has[i]) continue;
    auto &g = l.groups[i];
    g.slider = a.slider[i];
    g.keys = g.slider ? 0 : a.keys[i];
    g.horizontal = c.row[i];
    const int h = g.slider ? c.height : g.horizontal ? c.key[i] : a.along(g.keys, c.key[i]);
    g.area = {x, body.y, c.width[i], tall};
    g.control = {x, body.y + (c.height - h) / 2, c.width[i], h};
    g.caption = {x, body.y + c.height + gap, c.width[i], a.caption};
    x += c.width[i] + 2 * gap;
  }
  auto &g = l.groups[2];
  if (extra == Extra::BESIDE) {
    const int h = a.along(3, std::min(a.touch, a.share(body.h, 3)));
    g.keys = a.keys[2];
    g.area = g.control = {x, body.y + (tall - h) / 2, a.touch, h};
  } else if (extra == Extra::UNDER) {
    const int bar = a.bar(),
              w = std::min(body.w, a.along(3, std::max(bar, std::min(a.touch * 3 / 2, a.share(body.w, 3)))));
    g.keys = a.keys[2];
    g.horizontal = true;
    g.area = g.control = {body.x + (body.w - w) / 2, body.bottom() - bar, w, bar};
  }
  l.tier = extra == Extra::UNDER ? COLUMNS_KEYS : extra == Extra::BESIDE ? COLUMNS_SIDE : COLUMNS;
  l.fits = true;
  return l;
}

// Lying: each group a row of its own, a slider as a bar across the row; or one row with a key that swaps the two.
inline Layout rows(const Asked &a, bool swap) {
  Layout l;
  const auto &body = a.body;
  const int count = swap ? 1 : a.count(), row = std::min(a.touch, a.share(body.h, count));
  if (row < a.bar()) return l;
  const int w = swap ? body.w - row - a.gap : body.w;
  for (int i = 0; i < 2; ++i)
    if (a.has[i] && (a.slider[i] || !a.keys[i] ? 2 * a.touch : a.along(a.keys[i], row)) > w) return l;
  int y = body.y + (body.h - a.along(count, row)) / 2;
  for (int i = 0; i < 2; ++i) {
    if (!a.has[i]) continue;
    auto &g = l.groups[i];
    g.slider = g.lying = a.slider[i];
    g.keys = g.slider ? 0 : a.keys[i];
    g.horizontal = true;
    const int wide =
        g.slider ? w : std::min(w, a.along(g.keys, std::max(row, std::min(a.touch * 3 / 2, a.share(w, g.keys)))));
    g.area = {body.x, y, w, row};
    g.control = {body.x + (w - wide) / 2, y, wide, row};
    if (!swap) y += row + a.gap;
  }
  if (swap) l.swap = {body.right() - row, y, row, row};
  l.tier = swap ? SWAP : ROWS;
  l.fits = true;
  return l;
}

// The first form that fits, the richest first: a slider with its keys, the groups side by side (on a wide body only
// where the rows do not fit), a row for each, and at last one row with a key that swaps the two.
inline Layout layout(Rect body, int touch, int gap, int caption, int slider_min, bool position, int primary_keys,
                     bool tilt, int tilt_keys, int extra_keys = 0, bool standing = true) {
  if (touch <= 0 || gap < 0 || caption <= 0 || (!tilt && !tilt_keys && !position && !primary_keys)) return {};
  const Asked a{body,
                touch,
                gap,
                caption,
                slider_min,
                {position || primary_keys, tilt || tilt_keys > 0},
                {position, tilt},
                {primary_keys, tilt_keys, extra_keys}};
  const bool wide = body.w >= 2 * body.h, with_keys = standing && extra_keys && position;
  Layout l;
  if (with_keys && !wide && (l = columns(a, Extra::UNDER)).fits) return l;
  if (with_keys && body.w > body.h && (l = columns(a, Extra::BESIDE)).fits) return l;
  if (standing && !wide && (l = columns(a, Extra::NONE)).fits) return l;
  if ((l = rows(a, false)).fits) return l;
  if (standing && wide && (l = columns(a, Extra::NONE)).fits) return l;
  if (a.count() == 2 && (l = rows(a, true)).fits) return l;
  return {};
}
}  // namespace cover_tile
