#pragma once
// The screen's look and scale (app 0.2.94, responsive boards).
//
// A screen hangs on a wall and is used from the same distance whatever its size, so every size the firmware
// draws is a physical one. Two looks exist: `standard` (the Guition's sizes at 170 dpi) and `compact` (the CYD's
// at 143 dpi, for glass too small for the standard). A board declares its look and its pixel density
// (DISPLAY_DPI = diagonal pixels / diagonal inches); ui::configure() turns that into one scale for every pixel
// size the C++ carries, so a 7-inch at 133 dpi draws the standard look at 78 % and a 294 dpi panel at 173 %.
// On the CYD and the Guition the scale is exactly 100: their pixels are the reference.
//
// Sizes that come from the board file (the tile grid, TILE_ICON_SIZE, the fonts) are already scaled there; ui::px()
// is for the sizes the C++ decides itself (paddings, key heights, strips), in the reference look's pixels.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>

namespace ui {
enum class Look : uint8_t { standard, compact };
inline Look look = Look::standard;
inline int dpi = 170;
inline int scale_pct = 100;
inline int reference_dpi(Look l) { return l == Look::compact ? 143 : 170; }
// The glass's diagonal in tenths of an inch, from its panel's pixels and its density; 0 while unknown.
inline int glass_tenths = 0;
inline void configure(int display_dpi, const std::string &look_name, int panel_w = 0, int panel_h = 0) {
  look = look_name == "compact" ? Look::compact : Look::standard;
  dpi = display_dpi > 0 ? display_dpi : reference_dpi(look);
  scale_pct = (dpi * 100 + reference_dpi(look) / 2) / reference_dpi(look);
  glass_tenths = panel_w > 0 && panel_h > 0 ? int(std::sqrt(double(panel_w) * panel_w + double(panel_h) * panel_h) * 10 / dpi + 0.5) : 0;
}
// A size of the reference look, in this board's pixels.
inline int px(int n) {
  if (scale_pct == 100) return n;
  return n >= 0 ? (n * scale_pct + 50) / 100 : -((-n * scale_pct + 50) / 100);
}
// The large class of cards and pages belongs to the standard look; the compact look draws the small one.
inline bool large() { return look == Look::standard; }
// The air over and under a card's content. A card of the large class keeps its margin `pad` on every side, as its corner
// asks; only a low one gives of it, as two lines of words and a dimmer's track have to stand in it. By the height of
// the card itself: a card of two low rows has the room (the weather on a 5-inch of eight rows, its circle 5 px under the
// edge and 13 from the side). The small class always gives, and a card that is all picture or number a little more.
inline int card_air(int height, int pad, bool all_drawing) {
  if (!large()) return all_drawing ? 2 : 4;
  return height <= 80 ? std::min(pad, 4) : pad;
}
// The widest a card with controls may get: beyond this the keys of a thermostat stand a hand apart. A picture
// (the media card's cover, a camera) is not capped, it may fill the glass. 110 mm of the reference look.
inline int control_max_width() { return px(look == Look::compact ? 620 : 740); }
// A size in millimetres of glass, whatever the board's density: what a finger, a thumb or an arm's length asks
// for is physical, and only the pixels under it differ per board.
inline int mm(int millimetres) { return (dpi * millimetres + 12) / 25; }
// The smallest thing a finger must be able to hit: 7 mm of glass. A drawn track may be thinner; its touch area
// is grown to this (overlay_card::touchable).
inline int touch_min() { return mm(7); }
// Large glass: 8 inches and more. A tile on a 4-inch is nearly as tall in mm as one on a 10-inch, so the tile alone cannot
// tell them apart; the hand and the distance to the glass can (docs/RESPONSIVE.md, "Keys that grow on large glass").
inline bool large_glass() { return glass_tenths >= 80; }
// A tile's direct keys on large glass (firmware dev, 2026-12-04): `base` is the look's key, `room` the height the card's
// content has, `across` the width its controls have. A card of one row gives its keys half its room, a taller card 30 %,
// between `base` and 12 mm; never wider than a quarter of `across` on one row and a sixth on a taller card, so the number
// between - and +, a volume's track and a thermostat's big number keep their width. Smaller glass keeps `base`.
inline int grown_key(int base, int room, int across, bool taller) {
  if (!large_glass()) return base;
  const int grown = std::clamp(room * (taller ? 30 : 50) / 100, base, std::max(base, mm(12)));
  return std::min(grown, std::max(base, across / (taller ? 6 : 4)));
}
// The width of the - and + beside a number (docs/RESPONSIVE.md, "Wide - and +"): keys `key` high at the two ends of `reach`,
// the number, at most `text` wide, in the middle. A pill up to `air` off the number, or round where that is less than a
// quarter wider than it is high. The one rule for every row with a number between two keys.
inline int wide_key(int reach, int key, int text, int air) {
  const int w = (reach - text) / 2 - air;
  return w * 4 >= key * 5 ? w : key;
}
// The space between two columns of a card that stands in two (overlay_card::columns).
inline int column_gap() { return mm(6); }
// A card is a stack of blocks that has to fit the glass it lands on. `shrink` takes `over` pixels from the
// blocks in the order they are given, never taking one below what it needs, and returns what could not be
// taken. `weight` is how many pixels of the stack one pixel of that block is worth: a row that appears twice
// weighs two, the space between four blocks weighs three. The order is the design decision, and every card
// makes it for itself: a robot gives up its portrait before its keys, a thermostat its word before its modes.
struct Give {
  int *value;
  int least;
  int weight = 1;
};
inline int shrink(std::initializer_list<Give> parts, int over) {
  for (const auto &part : parts) {
    if (over <= 0) break;
    const int room = *part.value - part.least, weight = part.weight > 0 ? part.weight : 1;
    if (room <= 0) continue;
    const int take = std::min(room, (over + weight - 1) / weight);
    *part.value -= take;
    over -= take * weight;
  }
  return over > 0 ? over : 0;
}
// The look's cell height: what a card is designed for. A cell taller than this centres its content on it;
// one at least twice as tall stacks its icon above its name and state.
inline int cell_height() { return px(look == Look::compact ? 52 : 108); }
}  // namespace ui
