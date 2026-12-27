#pragma once
// How a tile looks in one of a page's two special places (docs/PAGES.md "The console and the widgets"): on the console,
// the dark block at the top of a page, it is an instrument (a ring a finger turns, or one round key); in the widget
// column, on a large glass, it is words and lines on the page itself, without a card. The place decides the form, the
// tile stays the tile it is. What it knows nothing of: where the places are (module_sections.h).
#include <cstdint>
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
// A tap on an instrument that is more than the tile's own (a player plays or pauses).
bool tap(runtime_tiles::Widgets &w, const runtime_tiles::Tile &t);
}  // namespace spot_view
