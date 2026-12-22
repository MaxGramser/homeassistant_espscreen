// A tile over the whole page.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: tests/test_layout_audit.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
inline void full_icon(Widgets &w, const lv_font_t *font) {
  if (lv_obj_get_style_text_font(w.icon, LV_PART_MAIN) != font) set_font(w.icon, font);
  center_icon(w.icon);
}

// A tile with nothing to set: its icon large in the middle, its name and its value under it.
inline void full_plain(Widgets &w, const Tile &t, const std::string &value, int content_w, int content_h, int value_h) {
  const bool big = ui::large();
  hide_extra(w);
  hide_panel(w);
  lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
  const lv_font_t *name_font = room_label ? lv_obj_get_style_text_font(room_label, LV_PART_MAIN) : w.title_font;
  const int name_h = lv_font_get_line_height(name_font), circle = ui::px(big ? 128 : 64), gap = ui::px(big ? 12 : 6);
  const int block = circle + gap + name_h + head_gap() + value_h;
  const int top = std::max(0, (content_h - block) / 2), left = std::max(0, (content_w - circle) / 2);
  kit::place(w.circle, {left, top, circle, circle});
  tile_picture_place(w, t, circle, left, top);
  // The big icon font carries the domain icons; another chosen icon keeps its usual size in the big circle.
  full_icon(w, big_icon_font && font_has(big_icon_font, icon_for(t)) ? big_icon_font : w.icon_font);
  set_font(w.title, name_font);
  set_text_align(w.title, LV_TEXT_ALIGN_CENTER);
  set_text_align(w.value, LV_TEXT_ALIGN_CENTER);
  kit::place(w.title, {0, top + circle + gap, content_w, name_h});
  lv_obj_set_pos(w.value, 0, top + circle + gap + name_h + head_gap());
  lv_obj_set_width(w.value, content_w);
  // The large value's unit stands apart on a cell; here it is part of the line.
  if (t.display == "watch" && t.extra().state_word.empty() && !t.unit.empty())
    label(w.value, screen_text::with_unit(value, t.unit));
}

// The head as on the double-width card: the circle at the left, name and state beside it. Gives its height; what stands
// under it is placed from there, which never ends above what the head draws.
inline int full_head(Widgets &w, const Tile &t, bool value, int content_w, int content_h, int value_h) {
  const int title_h = lv_font_get_line_height(w.title_font);
  set_font(w.title, w.title_font);
  set_text_align(w.title, LV_TEXT_ALIGN_LEFT);
  set_text_align(w.value, LV_TEXT_ALIGN_LEFT);
  // One cell of the look (ui::cell_height) less the card's padding, whatever grid the board has, and never more than
  // 30 % of the card: a wide 4.3 inch has 56 mm of glass under the bar, where a Guition's head would take from the
  // media card what its keys need (30 % is the share the head has on a CYD graph card, 48 of 160, so both reference
  // boards keep their pixels). The circle and the two lines stand in it by the one rule (head_row).
  const int cell = ui::cell_height() - lv_obj_get_style_space_top(w.tile, LV_PART_MAIN) -
                   lv_obj_get_style_space_bottom(w.tile, LV_PART_MAIN);
  const int room = std::max<int>(1, std::min<int>(cell, content_h * 30 / 100));
  const HeadRow head = head_row(w, ui::large(), base_circle(w), room, title_h, value ? value_h : 0);
  const int words_w = std::max(1, content_w - head.text_x);
  kit::place(w.circle, {0, head.circle_y, head.circle, head.circle});
  full_icon(w, w.icon_font);
  tile_picture_place(w, t, head.circle, 0, head.circle_y);
  kit::place(w.title, {head.text_x, head.title_y, words_w, title_h});
  lv_obj_set_pos(w.value, head.text_x, head.value_y);
  lv_obj_set_width(w.value, words_w);
  return std::max(room, std::max(head.circle_y + head.circle, head.value_y + value_h));
}

// The small slider becomes a strip a thumb finds at the bottom; the room above it is the button.
inline void full_slider(Widgets &w, const Tile &t, int content_w) {
  hide_extra(w);
  hide_panel(w);
  const int strip = ui::px(ui::large() ? 64 : 40);
  kit::shape(w.slider, {.at = {0, 0, content_w, strip}});
  lv_obj_set_ext_click_area(w.slider, slider_zone(w, strip));
  lv_obj_remove_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
  travel_look(w.slider, t, false, true);
  if (!lv_obj_has_state(w.slider, LV_STATE_PRESSED) && lv_slider_get_value(w.slider) != slider_value(t))
    lv_slider_set_value(w.slider, slider_value(t), LV_ANIM_OFF);
}

// What the double-width card had no room for, between the head and the controls: what a thermostat reads, how far a
// cover is, what a player plays. The large value font carries digits, the degree sign and the percent sign; the clock
// font only digits and a colon.
inline void full_middle(Widgets &w, const Tile &t, int content_w, int top, int height) {
  const auto d = t.domain();
  const lv_font_t *font = watch_value_font ? watch_value_font : w.value_font;
  std::string words;
  if (tile_controls::thermostat(t) && std::isfinite(t.current)) words = tile_controls::reading_text(t, t.current);
  else if (d == Domain::COVER && std::isfinite(t.position))
    words = screen_text::percent(static_cast<int>(std::lround(t.position)));
  else if (d == Domain::MEDIA_PLAYER && !t.extra().media_title.empty()) {
    words = t.extra().media_title;
    font = room_label ? lv_obj_get_style_text_font(room_label, LV_PART_MAIN) : w.title_font;
  }
  const int font_h = lv_font_get_line_height(font);
  if (words.empty() || height < font_h) return;
  set_font(w.unit, font);
  set_text_align(w.unit, LV_TEXT_ALIGN_CENTER);
  label(w.unit, words);
  kit::place(w.unit, {0, top + (height - font_h) / 2, content_w, font_h});
  lv_obj_remove_flag(w.unit, LV_OBJ_FLAG_HIDDEN);
}

inline void render_full(Widgets &w, const Tile &t, bool graph, bool slider, bool with_panel, const std::string &value,
                        int content_w, int content_h) {
  const int gap = ui::px(ui::large() ? 12 : 6);  // the look's class, never the cell's height
  lv_obj_add_flag(w.unit, LV_OBJ_FLAG_HIDDEN);
  const int value_h = lv_font_get_line_height(lv_obj_get_style_text_font(w.value, LV_PART_MAIN));
  // A media player that answers gets the media card under its head (firmware 0.2.64+); unavailable, it is the plain
  // card.
  const bool media = t.domain() == Domain::MEDIA_PLAYER && fresh() && t.available();
  if (!slider && !with_panel && !graph && !media) {
    full_plain(w, t, value, content_w, content_h, value_h);
    return;
  }
  const int head_h = full_head(w, t, !value.empty(), content_w, content_h, value_h);
  if (slider && !media) {
    full_slider(w, t, content_w);
    return;
  }
  lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
  if (media) {
    hide_panel(w);
    render_media_full(w, t, content_w, content_h, head_h);
    return;
  }
  if (graph) {
    hide_panel(w);
    render_graph(w, t, 0, head_h + gap, content_w, std::max(8, content_h - head_h - gap));
    return;
  }
  // Direct controls at the bottom, centred.
  hide_extra(w);
  if (!layout_panel(w, t, content_w, content_h)) {
    hide_panel(w);
    return;
  }
  const int panel_h = lv_obj_get_style_height(w.panel, LV_PART_MAIN);
  full_middle(w, t, content_w, head_h, content_h - head_h - gap - panel_h);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
