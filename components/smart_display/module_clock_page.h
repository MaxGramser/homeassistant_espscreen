#pragma once
// The clock tile's own page (module clock_page, tier full; docs/CLOCK_FACES.md "The clock's page", docs/MODULES.md):
// what a tap or a hold on a clock tile opens. The time with its seconds, how far the day, the week, the month and the
// year have come, and nine facts (the ISO week, the day of the year, the month and its quarter, leap year, the time
// zone, the next change of the clock, when the clock last synchronised, Unix time, the moon). clock_page.h works the
// figures out and plans the pages; module_clock_page.cpp draws them. A lite screen has neither: its clock tile does
// nothing under a finger, as before.
#include "esphome/core/defines.h"
#ifdef SD_MOD_CLOCK_PAGE
#include "lvgl.h"

namespace runtime_tiles {
struct Tile;
}

namespace clock_view {
// A finger opened the page (a tap or a hold on the tile): it starts on its first page.
void start();
// The page of the clock tile at `index`, built into `root` (the card layer show_detail cleaned); built again on a
// change of look, a turn of its pager and every minute, on the page it was on.
void open(lv_obj_t *root, const runtime_tiles::Tile &t, unsigned index);
// Every second (every minute on a still glass): the seconds move on in place; a new minute builds the page again.
void second(bool new_minute);
}  // namespace clock_view
#endif
