#pragma once
// The Dock in numbers (module dock, docs/MODULES.md): for a glass, its tile grid and a number of pages, how wide the
// floating shelf is, where it stands and how much room a page has on it. Free of LVGL: the module that draws the
// Dock knows no size of its own.
//
// The rules:
// - The shelf is as wide as a whole number of tiles, two at least and one more until every page fits, and always in the
//   middle of the glass, a little off its foot: it floats, over the page or under the tiles.
// - A page has an icon with its name under it, and at least a finger's width with air around it: 14 mm on a shelf that
//   stands, 12 mm on one that lies over the page for a moment.
// - More pages than fit: a shelf that stands keeps a key's width free at both sides, for an arrow at each, and shows
//   whole pages. One that lies over the page shows the last page half, as a phone does, so the eye sees that there is
//   more, and a flick goes on. A glass where nothing moves (paper) has the arrows on the shelf itself.
//
// What proves it: tests/test_dock_layout.cpp, on every glass that has a Dock.
#include <algorithm>
#include "ui_scale.h"

namespace dock_layout {

// The glass and the grid its tiles stand in; `icon`, `mini` and `line`: the heights of the two icon fonts and of a
// name.
struct Glass {
  int w = 0, h = 0, margin = 0, gap = 0, columns = 1;
  int icon = 0, mini = 0, line = 0;
};

enum class Kind : uint8_t {
  STANDS,  // under the tiles, which leave it room
  OVER,    // over the page, brought up by a finger
  PAPER,   // over the page on a glass where nothing moves
};

struct Shelf {
  int x = 0, y = 0, w = 0, h = 0;  // on the glass
  int pad = 0, corner = 0;         // the air between the shelf's edge and the patch, and the shelf's corner
  int from = 0, window = 0;        // where the pages begin on the shelf, and the width they show in
  int cell = 0, pages = 0;         // a page's width, and how many there are
  int step = 1;                    // the pages a flick or an arrow goes on by
  int key = 0;                     // the width of an arrow: beside a shelf that stands, on one of paper; 0: none
  bool more = false;               // whether the pages take more than the window
  bool large = false;              // the large icons, or the mini ones where the glass is low
  int icon_y = 0, name_y = 0;      // on the shelf
  int belt() const { return cell * pages; }
  int most() const { return std::max(0, belt() - window); }  // how far the pages go
  // The page a finger at `at` px from the shelf's left end means, with the pages `gone` px on; -1 beside the shelf.
  int page_at(int at, int gone) const {
    if (at < 0 || at >= w) return -1;
    return std::clamp((std::clamp(at - from, 0, window - 1) + gone) / cell, 0, pages - 1);
  }
};

inline Shelf shelf(const Glass &g, int pages, Kind kind) {
  Shelf s;
  s.pages = std::max(1, pages);
  const bool stands = kind == Kind::STANDS;
  const int mm1 = ui::mm(1), columns = std::max(1, g.columns);
  int least = ui::mm(stands ? 14 : 12);
  s.pad = std::max(3, mm1 * 9 / 10);
  // High enough for the icon, the name and air; the large icons only where the shelf stays a small part of the glass.
  const int air = mm1 * 13 / 10, between = mm1 * 35 / 100;
  const auto high = [&](int icon) { return icon + between + g.line + 2 * air; };
  s.large = high(g.icon) * 1000 <= g.h * (stands ? 145 : 250);
  const int icon = s.large ? g.icon : g.mini;
  s.h = high(icon);
  s.icon_y = air;
  s.name_y = air + icon + between;
  s.corner = s.h * 34 / 100;
  s.y = g.h - s.h - (stands ? std::min(g.gap, ui::mm(2)) : g.margin);

  const int inner = g.w - 2 * g.margin, tile = (inner - (columns - 1) * g.gap) / columns;
  const auto wide = [&](int k) { return k >= columns ? inner : k * tile + (k - 1) * g.gap; };
  const auto fits = [&](int k) { return (wide(k) - 2 * s.pad) / least; };
  const int fewest = std::min(2, columns);
  // On a grid of four columns and more the shelf never spans the glass: it would be a bar again.
  const int widest = columns >= 4 ? columns - 1 : columns;
  int k = fewest;
  while (k < widest && fits(k) < s.pages) ++k;
  s.more = fits(k) < s.pages;
  if (s.more && stands) {
    // Room for an arrow at each side, on the tiles' margin.
    const int arrow = std::max(ui::touch_min(), ui::mm(7));
    while (k > fewest && (g.w - wide(k)) / 2 < arrow + g.margin / 2) --k;
    s.key = (g.w - wide(k)) / 2;
    if (s.key < arrow) {
      // A narrow glass has no room for two tiles with an arrow at each side: seen on a 4.3-inch stood up, where one
      // tile was left, and so one page of five. There the pages stand a little closer, and where they still do not all
      // fit the shelf itself gives way to the arrows.
      least = ui::mm(12);
      s.more = fits(k) < s.pages;
      s.key = s.more ? arrow : 0;
      s.w = s.more ? g.w - 2 * arrow : 0;
    }
  }
  if (!s.w) s.w = wide(k);
  s.x = (g.w - s.w) / 2;

  if (!s.more) {
    s.cell = (s.w - 2 * s.pad) / s.pages;
    s.window = s.cell * s.pages;
    s.step = s.pages;
  } else {
    // The pages' window, as high as the patch, starts where the round corner leaves that height free, with a pixel to
    // spare all around: LVGL widens what it draws to even pixels.
    int side = s.pad;
    const int r = s.corner, rise = r - s.pad + 1;
    while (side < r && (r - side) * (r - side) + rise * rise > r * r) ++side;
    ++side;
    if (kind == Kind::PAPER) side = s.key = ui::touch_min();
    s.window = s.w - 2 * side;
    const int whole = std::max(1, s.window / least);
    if (kind == Kind::OVER) {
      // Half a page less than fits, so the last one shows by half.
      s.cell = whole > 1 ? s.window * 2 / (2 * whole - 1) : s.window * 2 / 3;
      if (whole > 1) s.window = s.cell * (2 * whole - 1) / 2;
      s.step = std::max(1, whole - 1);
    } else {
      s.cell = s.window / whole;
      s.window = s.cell * whole;
      s.step = whole;
    }
  }
  s.from = (s.w - s.window) / 2;
  return s;
}

// The height at the foot of the glass that a shelf that stands takes from the tiles, with more air above it than below.
inline int band(const Glass &g) {
  const Shelf s = shelf(g, 2, Kind::STANDS);
  return g.h - s.y + std::min(ui::mm(7) / 2, g.h / 24);
}

// Whether a glass is large enough for a Dock that always stands: really larger than 4 inches.
inline bool large_enough() { return ui::glass_tenths >= 42; }
}  // namespace dock_layout
