#pragma once
// Where a tile's icon, name and value stand when the theme says so (docs/THEMES.md, `tiles`): the theme's arrangement
// (theme_design.h, Arrangement) and the sizes there are, worked out to places inside a room. The rules, free of LVGL;
// tile_arrange_lvgl.h measures the letters and puts the tile's own labels there. tests/test_tile_arrange.cpp.
//
// The theme asks, the room decides: what does not fit becomes a step smaller, the largest thing first, and an arrangement
// that does not even fit in the look's own sizes is not used at all. The tile then keeps the standard one, so a theme can
// never cut a value or push a word off a card.
#include <algorithm>
#include <cstdint>
#include "theme_design.h"

namespace tile_arrange {

// One of the sizes a thing can have: its box, and for words how much of it lies under the line they stand on.
struct Size { int w = 0, h = 0, below = 0; };
// The sizes there are, smallest first. `own` is the look's own; a thing that may be `cut` ends in dots at that size
// when its room is short, and then needs only a part of its width.
struct Sizes {
  static constexpr int MOST = 8;
  Size at[MOST];
  int count = 0, own = 0;
  bool cut = false;
};
struct Box { int x = 0, y = 0, w = 0, h = 0, size = -1; constexpr bool there() const { return size >= 0; } };
struct Placed { bool fits = false; Box icon, name, value; };

// `sizes` in the order of theme::Place::What: [1] the icon, [2] the name, [3] the value. A value with nothing to say has
// no sizes, and its place is left out.
inline Placed arrange(const theme::Arrangement &wanted, const Sizes (&sizes)[4], int width, int height, int gap, int row_gap) {
  Placed out;
  if (!wanted.given() || width <= 0 || height <= 0) return out;
  int step[4] = {-1, -1, -1, -1};
  for (const auto &p : wanted.at)
    if (p.what && sizes[p.what].count) step[p.what] = std::min(sizes[p.what].own + p.size, sizes[p.what].count - 1);
  const auto size = [&](int what) -> const Size & { return sizes[what].at[step[what]]; };
  const auto may_cut = [&](int what) { return sizes[what].cut && step[what] <= sizes[what].own; };
  const auto needs = [&](int what) { return may_cut(what) ? std::min(size(what).w, width * 2 / 5) : size(what).w; };
  struct Row { int first = 0, last = 0, above = 0, under = 0, h = 0; bool apart = false; } rows[3];
  for (int tries = 0; tries < 32; ++tries) {
    int count = 0, total = 0, tight = -1;
    for (int i = 0; i < 3; ++i) {
      const auto &p = wanted.at[i];
      if (!p.what || step[p.what] < 0) continue;
      const bool starts = !count || p.row;
      if (starts) { rows[count] = Row{i, i, 0, 0, 0, p.apart}; if (count) total += row_gap; ++count; }
      Row &r = rows[count - 1];
      r.last = i;
      const Size &s = size(p.what);
      if (p.what == theme::Place::ICON) r.h = std::max(r.h, s.h);
      else { r.above = std::max(r.above, s.h - s.below); r.under = std::max(r.under, s.below); }
    }
    if (!count) return out;
    for (int n = 0; n < count; ++n) {
      Row &r = rows[n];
      r.h = std::max(r.h, r.above + r.under);
      total += r.h;
      int used = -gap;
      for (int i = r.first; i <= r.last; ++i) if (wanted.at[i].what && step[wanted.at[i].what] >= 0) used += gap + needs(wanted.at[i].what);
      if (used > width && tight < 0) tight = n;
    }
    if (tight < 0 && total <= height) {
      const int spare = height - total;
      int apart = 0;
      for (int n = 1; n < count; ++n) apart += rows[n].apart;
      int y = apart ? 0 : spare / 2, given = 0;
      for (int n = 0; n < count; ++n) {
        const Row &r = rows[n];
        if (n) { y += row_gap; if (r.apart) { ++given; y += spare * given / apart - spare * (given - 1) / apart; } }
        // What each may take: its own width, and one that can be cut gives way until the row fits.
        int widths[3] = {0, 0, 0}, used = -gap, split = -1;
        for (int i = r.first; i <= r.last; ++i) {
          const auto &p = wanted.at[i];
          if (!p.what || step[p.what] < 0) continue;
          widths[i] = size(p.what).w;
          used += gap + widths[i];
          if (p.right && split < 0) split = i;
        }
        for (const int what : {theme::Place::NAME, theme::Place::VALUE})
          for (int i = r.first; i <= r.last && used > width; ++i)
            if (wanted.at[i].what == what && widths[i] && may_cut(what)) {
              const int less = std::min(used - width, widths[i] - needs(what));
              widths[i] -= less;
              used -= less;
            }
        int x = 0;
        for (int i = r.first; i <= r.last; ++i) {
          const auto &p = wanted.at[i];
          if (!p.what || step[p.what] < 0) continue;
          if (i == split) x += width - used;
          const Size &s = size(p.what);
          // Words of one row stand on one line; an icon stands in the middle of the row.
          const int top = p.what == theme::Place::ICON ? y + (r.h - s.h) / 2 : y + (r.h - r.above - r.under) / 2 + r.above - (s.h - s.below);
          Box &box = p.what == theme::Place::ICON ? out.icon : p.what == theme::Place::NAME ? out.name : out.value;
          box = Box{x, top, widths[i], s.h, step[p.what]};
          x += widths[i] + gap;
        }
        y += r.h;
      }
      out.fits = true;
      return out;
    }
    // Too wide: something of that row gives way. Too high: the highest thing of all. Words before the icon stays small.
    int most = -1;
    for (int what = 1; what < 4; ++what) {
      if (step[what] < 0 || step[what] <= (what == theme::Place::ICON ? 0 : sizes[what].own)) continue;
      if (tight >= 0) {
        bool in_row = false;
        for (int i = rows[tight].first; i <= rows[tight].last; ++i) in_row |= wanted.at[i].what == what;
        if (!in_row) continue;
      }
      if (most < 0 || size(what).h > size(most).h) most = what;
    }
    if (most < 0) return out;
    --step[most];
  }
  return out;
}

}  // namespace tile_arrange
