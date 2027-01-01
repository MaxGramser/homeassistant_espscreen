// The tile area: an LVGL grid of the page's columns and rows, from the top bar down to the page bar.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: which tile takes which cell (place_page_lvgl.h).
// What proves it: tests/test_layout_audit.py, tests/test_grid_orientation.cpp.
#ifdef RUNTIME_TILES_PARTS
#ifdef SD_MOD_DOCK
#include "dock_layout.h"
#endif
namespace runtime_tiles {
// The tile area. Its cells are an LVGL grid of grid.columns by grid.rows free units: LVGL divides the room
// over the cells and keeps the gaps (the container's pad_row and pad_column) and the side margin (its padding),
// so a board states columns and rows and nothing here computes a coordinate. place_page only says which cell a
// card takes and how many it spans. The descriptors live as long as the grid does.
inline lv_obj_t *tile_grid = nullptr;
inline int grid_margin = 0;
inline std::array<int32_t, DIM_MAX + 1> grid_columns_dsc{};
inline std::array<int32_t, DIM_MAX + 1> grid_rows_dsc{};
// Bind the tile area and lay out its cells (firmware 0.2.92+: from the canvas, not from the board file). The
// canvas LVGL hands us says which way the glass hangs, so it picks the grid; the area then runs the full width
// and from under the top bar down to where the page bar starts. A board states a margin, a gap and the height of
// that bar, all of them a look and not an orientation, and no pixel here comes from a substitution.
inline void grid_cells();
inline void grid_bind(lv_obj_t *container, int margin, int page_bar_height) {
  tile_grid = container;
  grid_margin = margin;
  // Every page's pager is the band under the tiles, its chevrons on their margin (page_bar.h).
  page_bar::band = page_bar_height;
  page_bar::margin = margin;
  page_bar::allowed = [](int key) { return screen_input::touch_guard.accept_repeat(esphome::millis(), key); };
  auto *display = lv_display_get_default();
  const int canvas_w = lv_display_get_horizontal_resolution(display);
  const int canvas_h = lv_display_get_vertical_resolution(display);
  grid_select(canvas_w, canvas_h);
  lv_obj_set_width(container, canvas_w);
  // Where the area starts is the height of the top bar, which the board states as the object's y. It has to be
  // laid out before that coordinate means anything: read straight after boot it is still zero, and the tile
  // area then runs a top bar too far down, over the page bar.
  lv_obj_update_layout(container);
  lv_obj_set_height(container, canvas_h - lv_obj_get_y(container) - page_bar_height);
#ifdef SD_MOD_DOCK
  // A Dock that always stands takes a glass with room for it, and one that is lit: on ink nothing glides.
  settings_screen::dock_can_stand = dock_layout::large_enough() && !screen_motion::still();
#endif
  grid_cells();
}

// The tile area's columns and rows as free units, for the grid in use (grid_bind, regrid).
inline void grid_cells() {
  if (!tile_grid) return;
  for (size_t c = 0; c < grid.columns; ++c) grid_columns_dsc[c] = LV_GRID_FR(1);
  grid_columns_dsc[grid.columns] = LV_GRID_TEMPLATE_LAST;
  for (size_t r = 0; r < grid.rows; ++r) grid_rows_dsc[r] = LV_GRID_FR(1);
  grid_rows_dsc[grid.rows] = LV_GRID_TEMPLATE_LAST;
  lv_obj_set_grid_dsc_array(tile_grid, grid_columns_dsc.data(), grid_rows_dsc.data());
  lv_obj_update_layout(tile_grid);
}

// What stands at the foot of the glass, under the tiles, of the layout on it (place_page): the margin alone, the page
// bar with its chevrons and dots, or the Dock.
enum class Foot : uint8_t { NONE, BAR, DOCK };
inline Foot applied_foot = Foot::BAR;
inline int dock_band();  // module dock; 0 without it
inline int foot_height(Foot foot) {
  return foot == Foot::DOCK ? dock_band() : foot == Foot::BAR ? page_bar::band : grid_margin;
}

// The pixels of a card's height that the page bar or the Dock takes: its rows' share of that band, less the margin that
// is there without one. 0 on a layout of one page.
inline int page_bar_takes(const Tile &t) {
  const int rows = t.full ? (int) grid.rows : (int) t.row_span();
  return grid.rows ? std::max(0, foot_height(applied_foot) - grid_margin) * rows / (int) grid.rows : 0;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
