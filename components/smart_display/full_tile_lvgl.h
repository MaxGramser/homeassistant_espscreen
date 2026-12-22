// A tile over the whole page.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: tests/test_layout_audit.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
inline void render_full(Widgets &w, const Tile &t, bool graph, bool slider, bool with_panel, const std::string &value,
                        int content_w, int content_h) {
  const bool big = ui::large();  // the look's class, never the cell's height
  lv_obj_add_flag(w.unit, LV_OBJ_FLAG_HIDDEN);
  int value_h = lv_font_get_line_height(lv_obj_get_style_text_font(w.value, LV_PART_MAIN));
  int gap = ui::px(big ? 12 : 6);
  // A media player that answers gets the media card under its head (firmware 0.2.64+); unavailable, it is the plain
  // card.
  const bool media = t.domain() == Domain::MEDIA_PLAYER && fresh() && t.available();
  if (!slider && !with_panel && !graph && !media) {
    hide_extra(w);
    hide_panel(w);
    lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
    const lv_font_t *name_font = room_label ? lv_obj_get_style_text_font(room_label, LV_PART_MAIN) : w.title_font;
    int name_h = lv_font_get_line_height(name_font), circle = ui::px(big ? 128 : 64);
    int block = circle + gap + name_h + head_gap() + value_h, top = std::max(0, (content_h - block) / 2);
    kit::place(w.circle, {std::max(0, (content_w - circle) / 2), top, circle, circle});
    tile_picture_place(w, t, circle, std::max(0, (content_w - circle) / 2), top);
    // The big icon font carries the domain icons; another chosen icon keeps its usual size in the big circle.
    const lv_font_t *icon_font = big_icon_font && font_has(big_icon_font, icon_for(t)) ? big_icon_font : w.icon_font;
    if (lv_obj_get_style_text_font(w.icon, LV_PART_MAIN) != icon_font) set_font(w.icon, icon_font);
    center_icon(w.icon);
    set_font(w.title, name_font);
    set_text_align(w.title, LV_TEXT_ALIGN_CENTER);
    set_text_align(w.value, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_height(w.title, name_h);
    lv_obj_set_pos(w.title, 0, top + circle + gap);
    lv_obj_set_width(w.title, content_w);
    lv_obj_set_pos(w.value, 0, top + circle + gap + name_h + head_gap());
    lv_obj_set_width(w.value, content_w);
    // The large value's unit stands apart on a cell; here it is part of the line.
    if (t.display == "watch" && t.extra().state_word.empty() && !t.unit.empty())
      label(w.value, screen_text::with_unit(value, t.unit));
    return;
  }
  // The head as on the double-width card: the circle at the left, name and state beside it.
  set_font(w.title, w.title_font);
  set_text_align(w.title, LV_TEXT_ALIGN_LEFT);
  set_text_align(w.value, LV_TEXT_ALIGN_LEFT);
  int title_h = lv_font_get_line_height(w.title_font);
  lv_obj_set_height(w.title, title_h);
  // The head is one cell of the look (ui::cell_height) less the card's padding, whatever grid the board has, and
  // never more than 30 % of the card: a wide 4.3 inch has 56 mm of glass under the bar, where a Guition's head would
  // take from the media card what its keys need (30 % is the share the head has on a CYD graph card, 48 of 160, so both
  // reference boards keep their pixels). The circle and the two lines stand in it by the one rule (head_row).
  // Whatever stands under the head is placed from head_h, which never ends above what the head draws.
  int head_h = std::max<int>(1, std::min<int>(ui::cell_height() - lv_obj_get_style_space_top(w.tile, LV_PART_MAIN) -
                                                  lv_obj_get_style_space_bottom(w.tile, LV_PART_MAIN),
                                              content_h * 30 / 100));
  const HeadRow head = head_row(w, big, base_circle(w), head_h, title_h, value.empty() ? 0 : value_h);
  const int circle = head.circle;
  lv_obj_set_size(w.circle, circle, circle);
  if (lv_obj_get_style_text_font(w.icon, LV_PART_MAIN) != w.icon_font) set_font(w.icon, w.icon_font);
  center_icon(w.icon);
  lv_obj_set_pos(w.circle, 0, head.circle_y);
  tile_picture_place(w, t, circle, 0, head.circle_y);
  lv_obj_set_pos(w.title, head.text_x, head.title_y);
  lv_obj_set_pos(w.value, head.text_x, head.value_y);
  lv_obj_set_width(w.title, std::max(1, content_w - head.text_x));
  lv_obj_set_width(w.value, std::max(1, content_w - head.text_x));
  head_h = std::max(head_h, std::max(head.circle_y + circle, head.value_y + value_h));
  if (media) {
    hide_panel(w);
    lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
    render_media_full(w, t, content_w, content_h, head_h);
    return;
  }
  if (slider) {
    // The small slider becomes a strip a thumb finds at the bottom; the room above it is the button.
    hide_extra(w);
    hide_panel(w);
    int strip = ui::px(big ? 64 : 40);
    kit::shape(w.slider, {.at = {0, 0, content_w, strip}});
    lv_obj_set_ext_click_area(w.slider, slider_zone(w, strip));
    lv_obj_remove_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
    travel_look(w.slider, t, false, true);
    if (!lv_obj_has_state(w.slider, LV_STATE_PRESSED) && lv_slider_get_value(w.slider) != slider_value(t))
      lv_slider_set_value(w.slider, slider_value(t), LV_ANIM_OFF);
    return;
  }
  lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
  if (graph) {
    hide_panel(w);
    render_graph(w, t, 0, head_h + gap, content_w, std::max(8, content_h - head_h - gap));
    return;
  }
  // Direct controls at the bottom, centred; the room between shows what the double-width card had no room for.
  hide_extra(w);
  if (!layout_panel(w, t, content_w, content_h)) {
    hide_panel(w);
    return;
  }
  int panel_h = lv_obj_get_style_height(w.panel, LV_PART_MAIN);
  int mid_top = head_h, mid_h = content_h - head_h - gap - panel_h;
  // The large value font carries digits, the degree sign and the percent sign; the clock font only digits and a colon.
  std::string middle;
  const lv_font_t *mid_font = watch_value_font ? watch_value_font : w.value_font;
  auto d = t.domain();
  if (tile_controls::thermostat(t) && std::isfinite(t.current)) middle = tile_controls::reading_text(t, t.current);
  else if (d == Domain::COVER && std::isfinite(t.position)) {
    middle = screen_text::percent(static_cast<int>(std::lround(t.position)));
  } else if (d == Domain::MEDIA_PLAYER && !t.extra().media_title.empty()) {
    middle = t.extra().media_title;
    mid_font = room_label ? lv_obj_get_style_text_font(room_label, LV_PART_MAIN) : w.title_font;
  }
  int mid_font_h = lv_font_get_line_height(mid_font);
  if (middle.empty() || mid_h < mid_font_h) return;
  set_font(w.unit, mid_font);
  set_text_align(w.unit, LV_TEXT_ALIGN_CENTER);
  label(w.unit, middle);
  kit::place(w.unit, {0, mid_top + std::max(0, (mid_h - mid_font_h) / 2), content_w, mid_font_h});
  lv_obj_remove_flag(w.unit, LV_OBJ_FLAG_HIDDEN);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
