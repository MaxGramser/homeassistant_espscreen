// The tile area: an LVGL grid of the page's columns and rows, from the top bar down to the page bar.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: which tile takes which cell (place_page_lvgl.h).
// What proves it: tests/test_layout_audit.py, tests/test_grid_orientation.cpp.
#ifdef RUNTIME_TILES_PARTS
#include "display_shape.h"
namespace runtime_tiles {
// The tile area. Its cells are an LVGL grid of grid.columns by grid.rows free units: LVGL divides the room
// over the cells and keeps the gaps (the container's pad_row and pad_column) and the side margin (its padding),
// so a board states columns and rows and nothing here computes a coordinate. place_page only says which cell a
// card takes and how many it spans. The descriptors live as long as the grid does.
inline lv_obj_t *tile_grid = nullptr;
inline int grid_margin = 0, grid_base_height = 0;
inline std::array<int32_t, DIM_MAX + 1> grid_columns_dsc{};
inline std::array<int32_t, DIM_MAX + 1> grid_rows_dsc{};
// Bind the tile area and lay out its cells (firmware 0.2.92+: from the canvas, not from the board file). The
// canvas LVGL hands us says which way the glass hangs, so it picks the grid; the area then runs the full width
// and from under the top bar down to where the page bar starts. A board states a margin, a gap and the height of
// that bar, all of them a look and not an orientation, and no pixel here comes from a substitution.
inline void grid_cells();
inline int round_edge = 9;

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
  // Where the area starts is the height of the top bar, which the board states as the object's y. It has to be
  // laid out before that coordinate means anything: read straight after boot it is still zero, and the tile
  // area then runs a top bar too far down, over the page bar.
  lv_obj_update_layout(container);
#if SCREEN_ROUND
  // Circular glass: the tile area is the safe chord of the circle, centered,
  // and the page bar sits on the chord above the bottom edge (display_shape.h).
  round_edge = margin > 0 ? margin : 8;
  const int touch = std::max(page_bar_height, round_edge * 4);
  const int line = std::max(16, page_bar_height / 2);
  const auto frame = display_shape::home(canvas_w, canvas_h, round_edge, touch, line, line, round_edge, round_edge);
  lv_obj_set_pos(container, frame.grid.x, frame.grid.y);
  lv_obj_set_size(container, frame.grid.w, frame.grid.h);
  grid_base_height = frame.grid.h;
  grid_margin = std::max(margin, frame.footer.x);
  page_bar::band = frame.footer.h;
  page_bar::margin = grid_margin;
#else
  lv_obj_set_width(container, canvas_w);
  grid_base_height = canvas_h - lv_obj_get_y(container) - page_bar_height;
  lv_obj_set_height(container, grid_base_height);
#endif
  grid_cells();
}

// Place the top bar on the safe chord of circular glass. Rectangular glass
// leaves the YAML positions alone.
inline void round_header(lv_obj_t *room, lv_obj_t *time) {
#if SCREEN_ROUND
  if (!room || !time) return;
  auto *display = lv_display_get_default();
  const int canvas_w = lv_display_get_horizontal_resolution(display);
  const int canvas_h = lv_display_get_vertical_resolution(display);
  const int edge = round_edge > 0 ? round_edge : 8;
  const int touch = std::max(page_bar::band, edge * 4);
  const int line = std::max(16, page_bar::band / 2);
  const auto frame = display_shape::home(canvas_w, canvas_h, edge, touch, line, line, edge, edge);
  lv_obj_set_pos(room, frame.heading.x, frame.heading.y);
  lv_obj_align(time, LV_ALIGN_TOP_RIGHT, -frame.heading.x, frame.heading.y);
#else
  (void) room;
  (void) time;
#endif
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

// The pixels of a card's height that the page bar takes: its rows' share of the band, less the margin that is there
// without one (place_page). 0 on a layout of one page.
inline bool applied_bar = true;  // whether the layout on the glass has a page bar (place_page)
inline int page_bar_takes(const Tile &t) {
  const int rows = t.full ? (int) grid.rows : (int) t.row_span();
  return applied_bar && grid.rows ? std::max(0, page_bar::band - grid_margin) * rows / (int) grid.rows : 0;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
