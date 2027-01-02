// A page's cards in their cells: which tile each card shows, where it stands and how large it is.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what a card shows.
// What proves it: tests/test_layout_audit.py, tests/test_page_layout.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// The Previous and Next bar and the page number between them (show_page binds them).
inline lv_obj_t *nav_prev = nullptr, *nav_next = nullptr, *nav_number = nullptr, *nav_back_label = nullptr;

// The page an automation asked for (show_page), 1 up, and 0 for an id that is no page of this layout: by its id through
// the pages the app sent (page_protocol::Pages::asked), by its number as it always was (open_page holds it to the
// pages there are). A layout from before pages had ids knows numbers alone.
inline int asked_page(const page_protocol::Ask &ask) {
  if (!ask.asked) return 0;
  if (ask.by_id) return enabled ? model.page_data.asked(ask) : 0;
  return std::max(1, ask.number);
}

// A card's cell, set only when it changes: setting it always lays the whole grid out again.
inline void set_cell(lv_obj_t *obj, int32_t column, int32_t span_x, int32_t row, int32_t span_y) {
  if (lv_obj_get_style_grid_cell_column_pos(obj, LV_PART_MAIN) == column &&
      lv_obj_get_style_grid_cell_column_span(obj, LV_PART_MAIN) == span_x &&
      lv_obj_get_style_grid_cell_row_pos(obj, LV_PART_MAIN) == row &&
      lv_obj_get_style_grid_cell_row_span(obj, LV_PART_MAIN) == span_y &&
      lv_obj_get_style_grid_cell_x_align(obj, LV_PART_MAIN) == LV_GRID_ALIGN_STRETCH &&
      lv_obj_get_style_grid_cell_y_align(obj, LV_PART_MAIN) == LV_GRID_ALIGN_STRETCH)
    return;
  lv_obj_set_grid_cell(obj, LV_GRID_ALIGN_STRETCH, column, span_x, LV_GRID_ALIGN_STRETCH, row, span_y);
}

// What a page key shows: its chevron (page_bar::glyph), not its first child, which is the press patch behind it.
inline lv_obj_t *nav_glyph(lv_obj_t *key) { return page_bar::glyph(key); }
// A card turns into a bedside clock's key and back (firmware 0.8.0+): out of the grid, round and without padding, so
// the card is the key; back in the grid with the card's own shape from its styles.
inline void key_shape(Widgets &w, bool key) {
  if (key) {
    // Out of the grid's stretch first: LVGL keeps a size a layout gave (it marks it) until a layout gives another, so
    // the grid places the card once more without stretching it, and place_keys then takes it out of the grid.
    lv_obj_set_grid_cell(w.tile, LV_GRID_ALIGN_START, 0, 1, LV_GRID_ALIGN_START, 0, 1);
    set_number(w.tile, LV_STYLE_RADIUS, LV_RADIUS_CIRCLE);
    for (auto prop : {LV_STYLE_PAD_LEFT, LV_STYLE_PAD_RIGHT, LV_STYLE_PAD_TOP, LV_STYLE_PAD_BOTTOM})
      set_number(w.tile, prop, 0);
  } else {
    lv_obj_set_ignore_layout(w.tile, false);
    for (auto prop : {LV_STYLE_RADIUS, LV_STYLE_PAD_LEFT, LV_STYLE_PAD_RIGHT, LV_STYLE_PAD_TOP, LV_STYLE_PAD_BOTTOM})
      lv_obj_remove_local_style_prop(w.tile, prop, LV_PART_MAIN);
    // Everything the key's round form set, back to the card's own: its circle, its icon and its value line.
    const int circle = w.base_circle > 0 ? w.base_circle : ui::px(ui::large() ? 54 : 36);
    lv_obj_set_size(w.circle, circle, circle);
    set_hidden(w.icon, false);
    if (w.icon_font) set_font(w.icon, w.icon_font);
    if (w.value_font) set_font(w.value, w.value_font);
    set_text_align(w.value, LV_TEXT_ALIGN_LEFT);
    w.key_size = 0;
  }
  // The heartbeat of an alarm or a lock moves from the circle to the card or back (alarm_tile_look): the old one stands
  // still, the next render starts it on the new one.
  alarm_still(key ? w.circle : w.tile);
  w.alarm_look = LOOK_NONE;
  w.alarm_mark = 0;
  w.key = key;
  w.paint_again();
}

// The keys of the bedside clock on this page where its layout puts them, once the grid has placed the clock's card.
inline void place_keys() {
  auto &clock = widgets[0];
  if (!clock.tile || clock.index >= model.count || !model.tiles[clock.index].is_bedside() || !clock.full) return;
  const int pad = lv_obj_get_style_space_top(clock.tile, LV_PART_MAIN);
  const auto l = bedside_layout(content_width(clock), content_height(clock), pad, bedside_names(clock.index));
  const int x0 = lv_obj_get_x(clock.tile) + lv_obj_get_style_space_left(clock.tile, LV_PART_MAIN);
  const int y0 = lv_obj_get_y(clock.tile) + pad;
  for (size_t slot = 1; slot < widgets.size(); ++slot) {
    auto &w = widgets[slot];
    if (!w.key || !w.tile || w.index >= model.count) continue;
    const unsigned k = model.tiles[w.index].key;
    if (k >= l.keys) {
      lv_obj_set_hidden(w.tile, true);
      continue;
    }
    w.key_size = l.key;
    lv_obj_set_ignore_layout(w.tile, true);
    kit::place(w.tile, {x0 + l.key_x[k], y0 + l.key_y[k], l.key, l.key});
  }
}

// What stands at the foot of the glass for this layout and these settings. The page on the glass remembers what it was
// placed with (applied_foot, applied_loop), so the settings being applied, as they are every minute, place it again
// only after a real change (foot_changed, loop_pages_changed).
inline Foot foot_wanted() {
  if (!model.configured) return Foot::NONE;
  return dock_stands() ? Foot::DOCK : model.page_data.footer(page_bar_wanted()) ? Foot::BAR : Foot::NONE;
}

inline bool applied_loop = true;
// Whether each chevron leads somewhere from this page: past the ends too when the pages loop (docs/SETTINGS.md).
inline void show_page_keys(int page, bool detail) {
  const bool loop = applied_loop = settings_screen::loop_pages != 0;
  const int previous = detail ? navigation_history.target(model.page_data, page) : model.page_data.step(page, -1, loop);
  page_bar::enable(nav_prev, previous != page);
  page_bar::enable(nav_next, model.page_data.step(page, 1, loop) != page);
}

inline void page_dots_fit(lv_obj_t *number, int shown);
inline void dock_stand(int page);
// The page bar for `page`: the two chevrons and the dots, or Back alone on a detail page. A page at rest has none (its
// room stays, so no tile moves when the screen wakes), nor has one the Dock lies over.
inline bool page_bar_covered = false;
inline void show_page_bar(int page) {
  const int count = model.page_data.count();
  const bool bar = applied_foot == Foot::BAR, detail = bar && model.page_data.detail(page);
  const bool sequential = bar && !detail && count > 1, away = calm_look || page_bar_covered;
  set_hidden(nav_prev, away || !(sequential || detail));
  for (auto *control : {nav_next, nav_number}) set_hidden(control, away || !sequential);
  if (nav_back_label) {
    set_hidden(nav_back_label, away || !detail);
    if (detail && !away) {
      label(nav_back_label, tr(txt::navigation_back));
      set_color(nav_back_label, LV_STYLE_TEXT_COLOR, theme::color(theme::INK));
      if (header_text_font) set_font(nav_back_label, header_text_font);
      if (auto *chevron = nav_glyph(nav_prev))
        lv_obj_align_to(nav_back_label, chevron, LV_ALIGN_OUT_RIGHT_MID, ui::px(4), 0);
    }
  }
  // Paint the document's destinations even while an error overlay blocks input.
  // Settings can re-place this page under that overlay; using the action guard
  // here would leave the arrows disabled when the same document recovers.
  show_page_keys(page, detail);
  // The dots between the two chevrons (firmware 0.2.69+): the page on screen in ink.
  if (sequential && nav_number)
    page_dots_fit(nav_number, page_bar::dots(nav_number, model.page_data.ordinal(page), count));
}

inline void cover_page_bar(bool covered) {
  if (page_bar_covered == covered) return;
  page_bar_covered = covered;
  if (applied_page >= 0) show_page_bar(applied_page);
}

// Slot assignment plus card places, sizes and visibility for a page; contents are untouched. `kept`: the cards already
// show this page (kept_pages.h), so a card that keeps its tile keeps what it knows about its own colours too.
inline int place_page(int page, bool kept = false) {
  swipe_profile::Lap lap;
  std::array<Placement, TILES_MAX> placement;
  int pages = place(model, placement);
  page = std::clamp(page, 0, pages - 1);
  applied_foot = foot_wanted();
  // Footer space belongs to the whole layout, not the current page. Switching
  // between a sequential page and a detail page never changes tile geometry.
  if (auto *screen = tile_grid ? lv_obj_get_parent(tile_grid) : nullptr) {
    const int height = lv_obj_get_height(screen) - lv_obj_get_y(tile_grid) - foot_height(applied_foot);
    if (lv_obj_get_style_height(tile_grid, LV_PART_MAIN) != height) lv_obj_set_height(tile_grid, height);
  }
  std::array<size_t, CELLS_MAX> shown;
  shown.fill(grid.max_tiles());
  // A page with a lock has no tiles until its code is given: none is drawn, and nothing of them is fetched.
  if (!warming) lock_view::turned(page);
  const bool closed = lock_view::page_closed(page);
  for (size_t i = 0; model.configured && !closed && i < model.count; ++i)
    if (placement[i].page == page && placement[i].slot < shown.size()) shown[placement[i].slot] = i;
  // A bedside clock takes the whole page; its keys take the cards of the cells it covers (firmware 0.8.0+).
  if (model.configured && shown[0] < model.count && model.tiles[shown[0]].is_bedside() && model.tiles[shown[0]].full)
    for (size_t i = 0; i < model.count; ++i) {
      const auto &k = model.tiles[i];
      if (k.is_key() && (size_t) k.parent == shown[0] && k.key < bedside_key_room()) shown[1 + k.key] = i;
    }
  for (size_t slot = 0; slot < widgets.size(); ++slot) {
    auto &w = widgets[slot];
    if (!kept || w.index != shown[slot]) w.paint_again();
    w.index = shown[slot];
    w.wide = w.index < model.count && model.tiles[w.index].wide;
    w.full = w.index < model.count && model.tiles[w.index].full;
    const bool key = w.index < model.count && model.tiles[w.index].is_key();
    if (w.tile && key != w.key) key_shape(w, key);
  }
  for (size_t slot = 0; slot < widgets.size(); ++slot) {
    auto &w = widgets[slot];
    if (!w.tile) continue;
    if (w.key) {
      lv_obj_set_hidden(w.tile, false);
      continue;
    }  // placed by place_keys below
    if (slot < grid.slots() && w.index < model.count) {
      // A wide card takes two cells of its row (one on a single-column board), a full card the whole page.
      const int32_t column = w.full ? 0 : (int32_t) (slot % grid.columns),
                    row = w.full ? 0 : (int32_t) (slot / grid.columns);
      const auto &tile = model.tiles[w.index];
      const int32_t span_x = tile.column_span(), span_y = tile.row_span();
#ifdef SD_MOD_SECTIONS
      ::sections::place(w, page, column, span_x, row, span_y);
#else
      set_cell(w.tile, column, span_x, row, span_y);
#endif
      lv_obj_set_hidden(w.tile, false);
    } else {
      lv_obj_set_hidden(w.tile, true);
      hide_extra(w);
      hide_panel(w);
    }
  }
  show_page_bar(page);
#ifdef SD_MOD_SECTIONS
  if (closed) ::sections::away();
  else ::sections::show(page);
#endif
#ifdef SD_MOD_TAKEOVER
  ::takeover::show(page, true);
#endif
  dock_stand(page);
  // The cards are drawn from the sizes the grid gives them, so it lays out before anything reads one.
  if (tile_grid) lv_obj_update_layout(tile_grid);
  if (widgets[0].tile && widgets[0].index < model.count && model.tiles[widgets[0].index].is_bedside()) {
    place_keys();
    if (tile_grid) lv_obj_update_layout(tile_grid);
  }
  if (!warming) lock_view::page_placed(page);
  lap(swipe_profile::PLACE);
  return page;
}

inline void apply_page(int page) {
  applied_page = place_page(page);
  if (room_label) {
    mark_all(redraw_log::Why::page_placed);
    render(room_label);
  } else refresh_all(redraw_log::Why::page_placed);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
