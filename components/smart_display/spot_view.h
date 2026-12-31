#pragma once
// How a tile looks in one of a page's two special places (docs/PAGES.md "The console and the widgets"): on the console,
// the dark block at the top of a page, it is an instrument (a ring a finger turns, or one round key); in the widget
// column, on a large glass, it is words and lines on the page itself, without a card. The place decides the form, the
// tile stays the tile it is. What it knows nothing of: where the places are (section_layout.h).
#include <cstdint>
#include <string>
#include "lvgl.h"

namespace runtime_tiles {
struct Widgets;
struct Tile;
}  // namespace runtime_tiles

namespace spot_view {
constexpr uint8_t CARD = 0, CONSOLE = 1, WIDGET = 2;  // Widgets::spot
// Whether the widget column draws this tile itself; any other keeps its own face there, without its card.
bool widget(const runtime_tiles::Tile &t);
void render(runtime_tiles::Widgets &w, const runtime_tiles::Tile &t, int width, int height);
// The room a widget has in its cells in the column: the page's margins at its sides, air above and below, and a
// hairline over its whole width at the top when something of another kind stands above it.
struct ColumnRoom {
  int left, top;   // the cells' own corner, seen from the card's inside (its padding, negative)
  int wide, tall;  // the cells
  int x, y, w, h;  // the room in them
  bool line;
};

ColumnRoom column_room(const runtime_tiles::Widgets &w, const runtime_tiles::Tile &t, int width, int height);
// A tap on an instrument that is more than the tile's own (a player plays or pauses).
bool tap(runtime_tiles::Widgets &w, const runtime_tiles::Tile &t);
// Whether that tap is a wish (docs/OPTIMISTIC.md), which takes every clean tap.
bool tap_wishes(const runtime_tiles::Widgets &w, const runtime_tiles::Tile &t);
// `s` in `width` pixels: whole, or ending in dots, never in half a letter.
std::string shortened(std::string s, const lv_font_t *font, int width);
}  // namespace spot_view
