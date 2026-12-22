// How a card with a name and a state is laid out in its cell: the rounds a tile without a face goes through.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what the words say (tile_line_lvgl.h), a card's colours (tile_paint_lvgl.h) and the tiles
// that draw themselves (tile_faces_lvgl.h). The larger forms have a file each: a card of two rows and more
// (tall_tile_lvgl.h), a whole page (full_tile_lvgl.h), a player (media_large_lvgl.h), a camera, a favourite. What
// proves it: tests/test_layout_audit.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// What a card shows beside its name and its line, decided once for the whole draw.
struct CardForm {
  bool watch;   // the large value, with its unit apart
  bool graph;   // a sensor's history, under the head or beside it
  bool panel;   // direct controls, beside the head or under it
  bool slider;  // the small slider under the head
  bool taller;  // more than one row of a page
};

// The room inside the card's padding.
struct CardRoom {
  int width, height;
};

// Direct controls: only a wide or a taller card has room for the panel. A small slider on a double-width card is that
// panel's slider: it stands beside the name, where every other control of a wide card stands. A single card keeps the
// strip under its head (CardForm::slider), and so does a wide card too narrow for a panel. A page at rest (calm_look)
// has neither: nothing there is worked until the screen wakes.
inline bool has_panel(const Widgets &w, const Tile &t, bool taller) {
  if (calm_look || t.builtin() || t.display == "watch" || !answers(t)) return false;
  const bool wide_or_tall = w.wide || taller;
  const bool slider = t.inline_control == "slider";
  if (slider ? !(wide_or_tall && !w.full && !tile_controls::inline_kind(t.domain()).empty()) : t.controls.empty())
    return false;
  if (!wide_or_tall && !preset_cell(w, t)) return false;
  if (w.full || taller || !w.wide) return true;
  // A panel needs its own width plus the icon and some name; a narrow wide card stays a plain card. What it needs is
  // what it takes: the cells its controls fill (layout_panel), or the toggle and the run key their own width. The
  // editor leaves them out by the same rule (ui-scale.ts panelFits), so what it draws is on the glass.
  const bool large = ui::large();
  const PanelMetrics pm = panel_metrics(large);
  const std::string kind = tile_controls::panel_kind(t);
  const int need = kind == "toggle" ? pm.toggle_w : kind == "run" ? pm.key_w * 3 / 2 : rest_content_width(w);
  return content_width(w) >= need + pm.text_gap + ui::px(large ? 54 : 36) + ui::px(60);
}

inline CardForm card_form(const Widgets &w, const Tile &t) {
  CardForm form{};
  form.watch = t.display == "watch";
  form.graph = t.domain() == Domain::SENSOR && t.display == "graph" && t.has_history;
  form.taller = t.row_span() > 1 && !w.full;
  form.panel = has_panel(w, t, form.taller);
  form.slider = !calm_look && t.inline_control == "slider" && !form.watch && t.available() && !form.panel;
  return form;
}

inline int line_height(lv_obj_t *label) {
  return lv_font_get_line_height(lv_obj_get_style_text_font(label, LV_PART_MAIN));
}

// The second line in `room`: whole, its shorter wording, or cut before the end that has to stay readable; or it rolls.
// A line wider than its room rolls by and stands still when it fits (dev, Tile::sub_scroll); with the scroll off it
// ends in dots. A big number never rolls: it takes a smaller face instead (layout_value). A still glass rolls nothing,
// so the line takes its shorter wording there instead of words nobody gets to see.
inline bool line_rolls(const Tile &t) { return t.sub_scroll && t.display != "watch" && !screen_motion::still(); }
inline void fit_line(Widgets &w, const Tile &t, const TileLine &line, int room) {
  fit_value(w.value, line.text, line.shorter, line.tail, room, line_rolls(t));
}

// A key that shows its value instead of an icon (firmware 0.8.0+): what is read, not switched, such as a temperature.
inline bool key_shows_value(const Tile &t) {
  const auto d = t.domain();
  if (!answers(t)) return false;
  if (d == Domain::WEATHER) return std::isfinite(t.current);
  return (d == Domain::SENSOR || d == Domain::NUMBER || d == Domain::INPUT_NUMBER) && !t.state.empty() &&
         t.state != "unknown";
}

// The value in a key: a temperature as its number and degree sign ("19,5°"), a percentage with its sign, any other
// number alone; the name under the key says what it is.
inline std::string key_value(const Tile &t) {
  if (t.domain() == Domain::WEATHER) return screen_text::decimal(t.current, 1) + "°";
  char *end = nullptr;
  const float number = strtof(t.state.c_str(), &end);
  if (!end || *end || !std::isfinite(number)) return t.state;
  const std::string text = screen_text::localize(t.state);
  if (t.unit.rfind("°", 0) == 0) return text + "°";
  if (t.unit == "%") return screen_text::percent((int) std::lround(number));
  return text;
}

// A key of a bedside clock: the card is the key, round, with the tile's icon in the middle, or its value where the
// value is what it is for (a temperature). Its name stands under it, drawn by its clock (render_bedside).
inline void layout_key(Widgets &w, const Tile &t, CardRoom room) {
  lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
  hide_panel(w);
  hide_extra(w);
  for (auto *o : {w.title, w.unit}) set_hidden(o, true);
  const int d = std::max(1, std::min(room.width, room.height));
  kit::place(w.circle, {(room.width - d) / 2, (room.height - d) / 2, d, d});
  set_hidden(w.circle, false);
  const std::string shown = key_shows_value(t) ? key_value(t) : std::string();
  set_hidden(w.icon, !shown.empty());
  set_hidden(w.value, shown.empty());
  if (shown.empty()) {
    set_font(w.icon, w.icon_font);
    center_icon(w.icon);
    return;
  }
  const lv_font_t *face =
      control_font && text_width(shown, control_font) <= d - ui::px(8) ? control_font : w.value_font;
  set_font(w.value, face);
  set_text_align(w.value, LV_TEXT_ALIGN_CENTER);
  label(w.value, shown);
  const int h = lv_font_get_line_height(face);
  kit::place(w.value, {(room.width - d) / 2, (room.height - h) / 2, d, h});
}

// A single cell at least twice the look's height shows its icon above its name and state, like a full card does.
inline bool stacks(const Widgets &w, const CardForm &form) {
  return !form.watch && !form.slider && !form.graph && !form.panel && !w.wide &&
         tile_height(w) >= 2 * ui::cell_height();
}

inline void layout_stacked(Widgets &w, const Tile &t, const TileLine &line, CardRoom room) {
  lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
  hide_panel(w);
  hide_extra(w);
  lv_obj_add_flag(w.unit, LV_OBJ_FLAG_HIDDEN);
  set_font(w.title, w.title_font);
  const int title_h = lv_font_get_line_height(w.title_font), value_h = line_height(w.value);
  lv_obj_set_height(w.title, title_h);
  const bool large = ui::large();
  const int circle = std::min(room.width, room.height * (large ? 45 : 40) / 100), gap = ui::px(large ? 10 : 6);
  const int block =
      circle + gap + title_h + head_gap() + value_h;  // the state head_gap() under the name, as in head_row
  const int x = (room.width - circle) / 2, top = std::max(0, (room.height - block) / 2);
  kit::place(w.circle, {x, top, circle, circle});
  set_font(w.icon, w.icon_font);
  center_icon(w.icon);
  tile_picture_place(w, t, circle, x, top);
  set_text_align(w.title, LV_TEXT_ALIGN_CENTER);
  set_text_align(w.value, LV_TEXT_ALIGN_CENTER);
  lv_obj_set_pos(w.title, 0, top + circle + gap);
  lv_obj_set_width(w.title, room.width);
  lv_obj_set_pos(w.value, 0, top + circle + gap + title_h + head_gap());
  lv_obj_set_width(w.value, room.width);
  fit_line(w, t, line, room.width);
}

// The large value ("watch"): a small icon and the name over the number, its unit beside it.
inline void layout_value(Widgets &w, const Tile &t, const TileLine &line, CardRoom room) {
  const bool large = ui::large();
  const std::string &value = line.text;
  // Home Assistant's own words for the value (a duration in hours and minutes, firmware 0.56.0+) carry their units.
  const std::string unit = t.extra().state_word.empty() ? t.unit : "";
  lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
  hide_panel(w);
  hide_extra(w);
  const lv_font_t *title_face = name_font(w, room.width);
  set_font(w.title, title_face);
  set_text_align(w.title, LV_TEXT_ALIGN_LEFT);
  set_text_align(w.value, LV_TEXT_ALIGN_LEFT);
  const int title_h = lv_font_get_line_height(title_face);
  lv_obj_set_height(w.title, title_h);
  const int base = base_circle(w), circle = large ? base * 26 / 54 : base / 2;
  lv_obj_set_size(w.circle, circle, circle);
  set_font(w.icon, watch_icon_font ? watch_icon_font : w.icon_font);
  center_icon(w.icon);
  tile_picture_place(w, t, circle, 0, 0);
  const int gap = ui::px(large ? 6 : 2), header = std::max(circle, title_h);
  const int unit_h = lv_font_get_line_height(w.value_font);
  set_font(w.unit, w.value_font);
  set_text_align(w.unit, LV_TEXT_ALIGN_LEFT);
  label(w.unit, unit);
  const int unit_w = unit.empty() ? 0 : std::min(text_width(unit, w.value_font), room.width - 20);
  const int unit_gap = unit_w ? unit_w + ui::px(large ? 6 : 3) : 0;
  int number_x = 0, number_w = room.width - unit_gap, unit_x = room.width - unit_w, value_h = 0;
  const lv_font_t *face = nullptr;
  const auto write = [&](const lv_font_t *with) {
    if (lv_obj_get_style_text_font(w.value, LV_PART_MAIN) != with) {
      set_font(w.value, with);
      label(w.value, value);
    }
    face = with;
    value_h = lv_font_get_line_height(with);
    lv_obj_set_height(w.value, value_h);
  };
  const auto stands = [&](const lv_font_t *with) {
    return with && header + gap + lv_font_get_line_height(with) <= room.height && text_width(value, with) <= number_w &&
           face_covers(with, value);
  };
  // A big value grows into a cell taller than the look was drawn for (a 10.1 inch draws 162 px where the look wants
  // 108): the number takes the setpoint's digits, the largest face a board carries, when they fit under the icon and
  // the name and beside the unit, and the value has no letter that face lacks (it carries digits, a sign, a point, a
  // comma and a degree; a word keeps the value's own face). A 4-inch Guition has no such room and keeps its face.
  write(stands(setpoint_font) ? setpoint_font : watch_value_font ? watch_value_font : w.value_font);
  // The icon and the name above the number while the three fit the cell, the number in the largest watch face that lets
  // them (firmware 0.35.0): a lower cell keeps its icon with a smaller number before it gives the icon up. Only a cell
  // too short even for the smaller face (three rows on a 4.3 inch before, 65 px) stands the number in the middle of the
  // card with the name small in the top-left corner, and the icon goes.
  bool under_head = header + gap + value_h <= room.height;
  if (!under_head && watch_font != face && stands(watch_font)) {
    write(watch_font);
    under_head = true;
  }
  fit_line(w, t, line, room.width);
  set_hidden(w.circle, !under_head);
  int value_y = 0;
  if (under_head) {
    const int top = std::max(0, (room.height - header - gap - value_h) / 2), name_x = circle + ui::px(large ? 6 : 4);
    value_y = top + header + gap;
    lv_obj_set_pos(w.circle, 0, top + (header - circle) / 2);
    lv_obj_set_pos(w.title, name_x, top + (header - title_h) / 2);
    lv_obj_set_width(w.title, room.width - name_x);
  } else {
    set_font(w.title, w.value_font);
    kit::place(w.title, {0, 0, room.width, unit_h});
    // The number under the name, never in its box (firmware 0.35.0): the largest of the board's faces that fits the
    // rest of the card, so a lower cell (a 4-inch with four rows, eleven millimetres) gets a smaller number with air
    // above it instead of the big one pressed against the name. The line may end in the padding, never past the border.
    const int below = unit_h + ui::px(2),
              floor_y = room.height + lv_obj_get_style_space_bottom(w.tile, LV_PART_MAIN) - 2;
    const lv_font_t *fitted = w.value_font;
    for (const lv_font_t *step : {face, watch_font}) {
      if (!step || (step != w.value_font && !face_covers(step, value))) continue;
      if (below + lv_font_get_line_height(step) <= floor_y && text_width(value, step) <= number_w) {
        fitted = step;
        break;
      }
    }
    write(fitted);
    value_y = std::min(std::max(below, (room.height - value_h) / 2), floor_y - value_h);
    fit_line(w, t, line, number_w);
    number_w = std::max(1, std::min(number_w, text_width(lv_label_get_text(w.value), face) + 2));
    number_x = std::max(0, (room.width - number_w - unit_gap) / 2);
    unit_x = number_x + number_w + (unit_gap - unit_w);
  }
  lv_obj_set_pos(w.value, number_x, value_y);
  lv_obj_set_width(w.value, number_w);
  kit::place(w.unit, {unit_x, value_y + value_h - unit_h, unit_w, unit_h});
  set_hidden(w.unit, !unit_w);
}

// The head of a card with a strip under it: the slider, or the graph of a single card. A strip that leaves the two
// lines no room takes what is left instead: a board with more rows than the look was drawn for has short cells, and the
// name and the value were drawn over the slider (or the graph). When even that leaves the strip below its least, the
// head keeps the room its circle and one line need, and the name and the value share that line. The strip and the head
// were drawn for the look's cell (ui::cell_height). A cell taller than that has surplus, and a graph, which is the
// card's picture and not a control, takes all of it: on a 10.1 inch (162 px where the look wants 108) the name and the
// value keep the look's place at the top and the graph runs under them to the bottom of the card, instead of standing
// thin under a head centred in the air. A slider keeps its thumb-thick strip and its head stands in the room that is
// left. A cell of the look's height, or a shorter one, is laid out as the look draws it.
inline int strip_height(const Widgets &w, bool graph, int height, int circle, int title_h, int lines_h) {
  const bool large = ui::large();
  const int least = ui::px(large ? 14 : 6), gap = ui::px(large ? 6 : 3);
  const int look_h = std::min<int>(height, ui::cell_height() - lv_obj_get_style_space_top(w.tile, LV_PART_MAIN) -
                                               lv_obj_get_style_space_bottom(w.tile, LV_PART_MAIN));
  const int head = look_h - lines_h - gap >= least ? lines_h : std::max(title_h, circle);
  const int strip = std::max(least, std::min(ui::px(large ? 28 : 8), look_h - head - gap));
  return graph ? strip + height - look_h : strip;
}

// The card of the look: the circle at the left, the name and the state beside it, and at the right its panel, its graph
// or a navigation tile's chevron; or a strip under all of it.
inline void layout_row(Widgets &w, const Tile &t, const CardForm &form, const TileLine &line, CardRoom room) {
  const bool large = ui::large();
  const bool graph_strip = form.graph && !w.wide, graph_side = form.graph && w.wide, strip = form.slider || graph_strip;
  const int chart_w = graph_side ? room.width * 55 / 100 : 0;
  const int panel_w = form.panel && !form.graph ? layout_panel(w, t, room.width, room.height) : 0;
  if (!panel_w) hide_panel(w);
  // A slot that just held a full card gets its own name font, one-line box and left-aligned text back. A name with room
  // gets bigger letters (name_font).
  const lv_font_t *title_face = name_font(w, room.width - chart_w - panel_w);
  set_font(w.title, title_face);
  set_text_align(w.title, LV_TEXT_ALIGN_LEFT);
  set_text_align(w.value, LV_TEXT_ALIGN_LEFT);
  const int title_h = lv_font_get_line_height(title_face), value_h = line_height(w.value),
            lines_h = title_h + head_gap() + value_h;
  lv_obj_set_height(w.title, title_h);
  // The circle follows the board's icon size (TILE_ICON_SIZE), so a 73 pt icon on a 294 dpi panel gets its disc; over a
  // strip it keeps its ratio to it.
  int circle = strip ? base_circle(w) * 2 / 3 : base_circle(w);
  lv_obj_set_size(w.circle, circle, circle);
  const int strip_gap = ui::px(large ? 6 : 3),
            strip_h = strip ? strip_height(w, graph_strip, room.height, circle, title_h, lines_h) : 0;
  const int head_h = strip ? room.height - strip_h - strip_gap : room.height;
  set_font(w.icon, strip && mini_icon_font ? mini_icon_font : w.icon_font);
  center_icon(w.icon);
  // Two lines stay while the value's letters keep two pixels of air above the strip (its line box may hang into the
  // gap, as on a CYD); when the strip would touch them, the name and the value share one line, the value at the right
  // as in a row of Home Assistant (three rows on a 4.3 inch: 39 px above the strip for 58 px of lines). A card without
  // a strip shares the line the same way when its room is too low for two (head_shares_line): a card in a section one
  // row high, whose title takes its room from that one row (a reTerminal D1001, 2026-11-29).
  int text_x, title_y, value_y, circle_y;
  bool one_line;
  if (strip) {
    // The strip card places its own head: a lone name is centred by the branch a head squeezed by its strip takes too.
    const int text_y = std::max(0, (head_h - lines_h) / 2);
    const lv_font_t *value_face = lv_obj_get_style_text_font(w.value, LV_PART_MAIN);
    one_line = line.text.empty() ||
               text_y + title_h + head_gap() + value_h - value_face->base_line + ui::px(2) > head_h + strip_gap;
    text_x = circle + ui::px(large ? 8 : 6);
    title_y = one_line ? std::max(0, (head_h - title_h) / 2) : text_y;
    value_y = title_y + title_h + head_gap();
    circle_y = std::max<int>(2 - lv_obj_get_style_space_top(w.tile, LV_PART_MAIN), (head_h - circle) / 2);
  } else {
    // The plain head stands by the one rule, head_row, centred on the room it got on this grid.
    one_line =
        !line.text.empty() && head_shares_line(head_h, lv_obj_get_style_pad_bottom(w.tile, LV_PART_MAIN), lines_h);
    const HeadRow head = head_row(w, large, circle, head_h, title_h, line.text.empty() || one_line ? 0 : value_h);
    circle = head.circle;
    lv_obj_set_size(w.circle, circle, circle);
    text_x = head.text_x;
    title_y = head.title_y;
    value_y = head.value_y;
    circle_y = head.circle_y;
  }
  lv_obj_set_pos(w.circle, 0, circle_y);
  tile_picture_place(w, t, circle, 0, circle_y);
  // A navigation tile ends in a chevron, as a row in Home Assistant's settings does.
  const lv_font_t *chevron_font = mini_icon_font ? mini_icon_font : w.icon_font;
  const int chevron_w = t.is_page() ? lv_font_get_line_height(chevron_font) : 0;
  // Use the requested coordinates: LVGL getters still return the previous layout until its next pass when a slot
  // changes from one form to another.
  const int text_end = room.width - chart_w - (graph_side ? ui::px(large ? 10 : 6) : 0) - panel_w -
                       (chevron_w ? chevron_w + ui::px(large ? 8 : 4) : 0);
  const int text_w = std::max(1, text_end - text_x);
  lv_obj_set_pos(w.title, text_x, title_y);
  lv_obj_set_width(w.title, text_w);
  lv_obj_set_pos(w.value, text_x, value_y);
  lv_obj_set_width(w.value, text_w);
  fit_line(w, t, line, text_w);
  if (one_line) {
    const int need = text_width(lv_label_get_text(w.value), lv_obj_get_style_text_font(w.value, LV_PART_MAIN));
    const int value_w = std::max(1, std::min(need + 2, text_w * 55 / 100)), y = std::max(0, (head_h - title_h) / 2);
    set_text_align(w.value, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_pos(w.value, text_end - value_w, y + title_h - value_h);
    lv_obj_set_width(w.value, value_w);
    lv_obj_set_width(w.title, std::max(1, text_w - value_w - ui::px(large ? 6 : 3)));
    fit_line(w, t, line, value_w);
  }
  if (chevron_w) {
    set_font(w.unit, chevron_font);
    set_text_align(w.unit, LV_TEXT_ALIGN_RIGHT);
    label(w.unit, "\U000F0142");
    kit::place(w.unit, {room.width - chevron_w, std::max(0, (head_h - chevron_w) / 2), chevron_w, chevron_w});
  }
  set_hidden(w.unit, !chevron_w);
  set_hidden(w.slider, !form.slider);
  if (form.slider) {
    kit::shape(w.slider, {.at = {0, 0, room.width, strip_h}});
    lv_obj_set_ext_click_area(w.slider, slider_zone(w, strip_h));
    travel_look(w.slider, t, false, true);
    if (!lv_obj_has_state(w.slider, LV_STATE_PRESSED) && lv_slider_get_value(w.slider) != slider_value(t))
      lv_slider_set_value(w.slider, slider_value(t), LV_ANIM_OFF);
  }
  if (graph_strip) render_graph(w, t, 0, room.height - strip_h, room.width, strip_h);
  else if (graph_side) render_graph(w, t, room.width - chart_w, 0, chart_w, room.height);
  else hide_extra(w);
}

// The forms of a card, the most particular first; the last one fits every tile.
inline void lay_out(Widgets &w, const Tile &t, const CardForm &form, const TileLine &line, CardRoom room) {
  if (w.key) return layout_key(w, t, room);
  if (t.is_button()) return button_view::layout(w, t, line.text, room.width, room.height);
  if ((t.live() || t.is_map()) && render_camera_card(w, t, room.width, room.height)) return;
  if (t.favorite() && render_favorite_card(w, t, room.width, room.height)) {
    label(w.value, line.text);
    return;
  }
  if (media_large_card(w, t)) return render_media_large(w, t, room.width, room.height);
  // A card of two rows and more; and on fewer the few that take its form: a cover's window or slats, a thermostat's
  // modes, a light's presets.
  const bool windowed = w.full && (tile_controls::cover_tilt_selected(t) || cover_windowed(t) ||
                                   tile_controls::climate_modes_selected(t));
  const bool one_row = !calm_look && !w.full && t.row_span() == 1 && t.inline_control != "slider" &&
                       (cover_row_card(t) || preset_cell(w, t));
  if ((form.taller || windowed || one_row) && !form.watch && !form.graph &&
      render_tall(w, t, form.panel, room.width, room.height))
    return;
  if (w.full) return render_full(w, t, form.graph, form.slider, form.panel, line.text, room.width, room.height);
  if (stacks(w, form)) return layout_stacked(w, t, line, room);
  if (form.watch) return layout_value(w, t, line, room);
  layout_row(w, t, form, line, room);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
