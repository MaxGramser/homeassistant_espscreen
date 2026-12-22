// The climate card and its parts.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: the rules themselves, which are plain C++ without LVGL in climate_card.h, climate_tile.h.
// What proves it: tests/test_climate_card.cpp, web/wasm/test_climate_detail.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- Climate card (firmware 0.2.80): one computed card on every board ----
// Home Assistant's thermostat dialog in this look, worked out from the entity's own attributes: the state
// under the name, the setpoint on the glass's ground with a round - and a round + key beside it, a key per mode,
// and a white card with a segmented row for the fan and for the swing. Until now every board carried its own table
// of pixels for this card (six layouts in the board file) and only the Guition's table had room for the fan
// and swing rows, which is why a CYD sent them to a second page. climate_card.h works out where the parts go;
// this draws them, and the same card now stands on every board.
// The parts of the open card that a tap or a finger moves before Home Assistant answers.
struct ClimateWidgets {
  lv_obj_t *number = nullptr;    // the setpoint itself
  lv_obj_t *ends[2] = {};        // the knob of each end of the range
  lv_obj_t *now_mark = nullptr;  // the current temperature on the band, while it is outside the range
  lv_obj_t *keys[2] = {};        // the - and +, which take the chosen side's colour
};

inline ClimateWidgets climate_widgets;

// The setpoint's face: the large one where the board has room for it (packages/features/large-title.yaml), else the
// setpoint digits. A humidifier's number stands inside its ring, which the setpoint digits are measured for.
inline const lv_font_t *climate_setpoint_face(const Tile *t = nullptr) {
  if (large_setpoint_font && !(t && tile_controls::humidifier(*t))) return large_setpoint_font;
  return setpoint_font ? setpoint_font : (watch_font ? watch_font : detail_font);
}

// What the board brings to the card: its class, the fonts it writes with and where its top bar sits.
inline climate_card::Metrics climate_metrics(bool large, const Tile *t = nullptr) {
  const lv_font_t *text = large ? detail_font : (control_font ? control_font : detail_font);
  const lv_font_t *small = small_font ? small_font : text;
  const lv_font_t *number = climate_setpoint_face(t);
  const lv_font_t *icons = tile_icon_font();
  climate_card::Metrics m;
  m.large = large;
  const lv_font_t *small_number = watch_font ? watch_font : (control_font ? control_font : detail_font);
  m.number_h = lv_font_get_line_height(number);
  m.number_w = text_width("-88.8°", number);
  m.small_number_h = std::min<int>(m.number_h, lv_font_get_line_height(small_number));
  m.small_number_w = text_width("-88.8°", small_number);
  // A thermostat's own widest number, from the ends of its span: its - and + stand that far from the middle.
  if (t && std::isfinite(t->minimum) && std::isfinite(t->maximum)) {
    const float step = tile_controls::edit_step(*t);
    const char *unit = tile_controls::setpoint_suffix(*t);
    const std::string low = tile_controls::format_value(t->minimum, step, unit),
                      high = tile_controls::format_value(t->maximum, step, unit);
    m.number_w = std::max(text_width(low.c_str(), number), text_width(high.c_str(), number));
    m.small_number_w = std::max(text_width(low.c_str(), small_number), text_width(high.c_str(), small_number));
  }
  m.caption_h = lv_font_get_line_height(small);
  m.text_h = lv_font_get_line_height(text);
  m.status_h = m.text_h;  // the state line is written in the text font: on dense glass taller than the default 25 px
  m.icon_h = icons ? lv_font_get_line_height(icons) : m.text_h;
  const auto bar = detail_bar::metrics();
  m.bar = bar.key;
  m.bar_x = bar.x;
  m.bar_y = bar.y;
  m.touch = ui::touch_min();
  return m;
}

// Where the card's content begins: under the top bar.
inline int climate_top(const climate_card::Metrics &m) { return m.bar_y + m.bar + ui::px(m.large ? 8 : 4); }
// One column, or two on glass too short for the stack (a 480 x 272 panel, a wide seven-inch).
inline int climate_columns(const Tile &t) {
  const bool large = ui::large();
  const climate_card::Metrics m = climate_metrics(large);
  const int modes = (int) tile_controls::climate_modes(t).size(), rows = (int) tile_controls::climate_rows(t).size();
  if (!tile_controls::climate_setpoint(t)) return 1;  // no setpoint to stand beside the rest
  return overlay_card::columns(climate_top(m) + climate_card::need_height(m, modes, rows) + m.margin(),
                               climate_card::min_column(m));
}

inline std::string climate_number_text(const Tile &t) {
  const float shown = std::isfinite(t.edit_value) ? t.edit_value : tile_controls::edit_target(t);
  return tile_controls::format_value(shown, tile_controls::edit_step(t), tile_controls::setpoint_suffix(t));
}

// A range (firmware 0.19.0): its two ends side by side in the number's place, as on Home Assistant's thermostat card.
// A tap picks the end the -/+ move (Tile::range_end, the same one the tile's chip shows); that one is drawn in full,
// the other at 70 %.
// A range (heat/cool, firmware 0.25.0): under the number the device's whole span as an LVGL scale, the range on it as
// Home Assistant's dual thermostat draws it (ha-control-circular-slider, renderArc): the low end's colour runs from
// the minimum up to the low target, the high end's from the high target up to the maximum, both at half opacity, and
// the bare track between the two targets. Where the room lies outside the range, the part the device has to cover
// (current to target) is drawn in full, with a mark at the current temperature; inside it nothing marks the room, the
// state line says it. A knob stands on each end; a tap on one chooses the end the -/+ move, and the number shows that
// end. The -/+ and the chosen knob take that side's tint, so what a key moves is always in sight.
inline int climate_track_x = 0, climate_track_w = 1, climate_track_y = 0, climate_knob_d = 24;
SD_GLOBAL std::vector<std::string> climate_tick_words;
SD_GLOBAL std::vector<const char *> climate_tick_src;
inline lv_style_t climate_sec_style[5];
inline bool climate_sec_init = false;  // heat 50 %, cool 50 %, heat full, cool full, the bare track
// The swatch a side of a range is drawn in: Home Assistant's heat and cool, as the tiles' own card colours.
inline uint32_t range_tint(uint8_t end) {
  return theme::surface(theme::swatch(end == tile_controls::RANGE_HIGH ? "blue" : "orange"));
}

inline int range_units(const Tile &t, float v) {
  return (int) std::lround((v - t.minimum) / tile_controls::edit_step(t));
}

inline int range_x(const Tile &t, float v) {
  const float span = std::max(0.01f, t.maximum - t.minimum);
  return climate_track_x + (int) std::lround(std::clamp((v - t.minimum) / span, 0.f, 1.f) * climate_track_w);
}

// The parts that follow the chosen end and the values: the number, the keys' tint, the knobs and the room's mark.
inline void climate_paint_ends(const Tile &t) {
  const float step = tile_controls::edit_step(t);
  const float low = tile_controls::range_end(t, tile_controls::RANGE_LOW),
              high = tile_controls::range_end(t, tile_controls::RANGE_HIGH);
  if (climate_widgets.number)
    label(climate_widgets.number, tile_controls::format_value(tile_controls::range_end(t, t.range_end), step, "°"));
  for (auto *key : climate_widgets.keys)
    if (key) lv_obj_set_style_bg_color(key, lv_color_hex(range_tint(t.range_end)), 0);
  for (uint8_t i = 0; i < 2; ++i) {
    if (!climate_widgets.ends[i]) continue;
    const uint8_t end = i ? tile_controls::RANGE_HIGH : tile_controls::RANGE_LOW;
    const bool chosen = end == t.range_end;
    const int d = chosen ? climate_knob_d : climate_knob_d * 3 / 4;
    kit::place(climate_widgets.ends[i], {range_x(t, i ? high : low) - d / 2, climate_track_y - d / 2, d, d});
    lv_obj_set_style_border_width(climate_widgets.ends[i], chosen ? ui::px(3) : ui::px(2), 0);
    lv_obj_set_style_bg_color(climate_widgets.ends[i],
                              chosen ? lv_color_hex(range_tint(end)) : theme::color(theme::CARD), 0);
  }
  if (climate_widgets.now_mark && std::isfinite(t.current))
    lv_obj_set_x(climate_widgets.now_mark, range_x(t, t.current) - ui::px(2) / 2);
}

// One step of a range's chosen end, never past the other end: the number follows the finger at once, tick() sends both
// ends after a short pause.
inline void range_step(Tile &t, int direction) {
  const float step = tile_controls::edit_step(t);
  const float low = tile_controls::range_end(t, tile_controls::RANGE_LOW),
              high = tile_controls::range_end(t, tile_controls::RANGE_HIGH);
  if (t.range_end == tile_controls::RANGE_HIGH)
    t.edit_high = tile_controls::step_value(high, step, low, t.maximum, direction);
  else t.edit_value = tile_controls::step_value(low, step, t.minimum, high, direction);
  t.edit_since = esphome::millis();
  t.edit_sent = false;
}

// A -/+ tap: the number follows the finger at once, tick() sends the last value after a short pause, exactly
// as the -/+ pill on a wide tile does. On a range it moves the chosen end.
inline void climate_step(Tile &t, int direction) {
  if (tile_controls::climate_range(t)) {
    range_step(t, direction);
    climate_paint_ends(t);
    if (detail_index < model.count) refresh_tile(detail_index, redraw_log::TileWhy::finger);
    return;
  }
  const uint32_t now = esphome::millis();
  const float current = std::isfinite(t.edit_value) ? t.edit_value : tile_controls::edit_target(t);
  t.edit_value = tile_controls::step_value(current, tile_controls::edit_step(t), t.minimum, t.maximum, direction);
  t.edit_since = now;
  t.edit_sent = false;
  // The number and the keys at the ends of the span follow in place (docs/CARD_PARTS.md).
  if (!card_repaint(t) && climate_widgets.number) label(climate_widgets.number, climate_number_text(t));
}

// Holding a key steps three times a second.
inline void climate_hold(lv_event_t *e) {
  const int direction = (int) (intptr_t) lv_event_get_user_data(e);
  if (detail_index >= model.count) return;
  auto &t = model.tiles[detail_index];
  if (!fresh() || !t.available() || esphome::millis() - t.edit_since < 300) return;
  climate_step(t, direction);
  touch_feedback::step(direction);  // each step of a held key clicks, as a detent (touch_feedback.h)
}

// A humidifier's dial (firmware 0.42.0+): Home Assistant's humidity ring (ha-control-circular-slider) round the number,
// as a picture and not a control (the - and + set it, a finger on a small ring would not): a 270 degree track, the part
// from the minimum to the target filled at half strength (from the target to the maximum for a dehumidifier), the part
// still to go from the humidity now to the target in full while the device has work to do, a dot at the humidity now
// and a white knob at the target.
inline void humidity_ring(const Tile &t, const Rect &card, const Rect &minus, const Rect &plus, bool large) {
#if LV_USE_ARC
  // Only on a glass that shades: the ring is a track and a part at half strength, and where those are rasters the
  // number and the line above it say the same.
  if (!theme::shades()) return;
  const int d = std::min(plus.x - minus.right() - ui::px(large ? 16 : 8), card.h - ui::px(large ? 16 : 8));
  if (d < ui::px(70)) return;
  const int cx = card.cx(), cy = card.cy(), w = std::max(ui::px(large ? 10 : 6), d / 14);
  const bool off = tile_controls::climate_off(t), dry = t.device_class == "dehumidifier";
  const uint32_t colour = off ? theme::hex(theme::OFF) : theme::state(tile_controls::accent(t));
  auto arc = [&](int a0, int a1, uint32_t c, lv_opa_t opa) {
    if (a1 <= a0) return;
    auto *o = lv_arc_create(detail_root);
    lv_obj_remove_style_all(o);
    kit::place(o, {cx - d / 2, cy - d / 2, d, d});
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(o, w, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(o, true, LV_PART_MAIN);
    lv_obj_set_style_arc_color(o, lv_color_hex(c), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(o, opa, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(o, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_arc_set_bg_angles(o, a0 % 360, a1 % 360);
  };
  const float span = std::max(1.0f, t.maximum - t.minimum);
  auto angle = [&](float v) { return 135 + (int) std::lround(std::clamp((v - t.minimum) / span, 0.0f, 1.0f) * 270); };
  auto point = [&](int a, int size, uint32_t c, lv_opa_t opa, bool knob) {
    const int r = d / 2 - w / 2;
    const int x = cx + (int) std::lround(r * std::cos(a * 3.14159265f / 180)),
              y = cy + (int) std::lround(r * std::sin(a * 3.14159265f / 180));
    auto *o = kit::box(detail_root, {{x - size / 2, y - size / 2, size, size}, c, LV_RADIUS_CIRCLE});
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(o, opa, 0);
    if (knob) {
      lv_obj_set_style_shadow_width(o, ui::px(6), 0);
      lv_obj_set_style_shadow_opa(o, LV_OPA_30, 0);
    }
  };
  arc(135, 405, theme::hex(theme::TRACK), LV_OPA_COVER);
  const float target = std::isfinite(t.edit_value) ? t.edit_value : t.target;
  if (std::isfinite(target)) {
    if (!off) arc(dry ? angle(target) : 135, dry ? 405 : angle(target), colour, LV_OPA_50);
    const bool work = !off && std::isfinite(t.current) && (dry ? t.current > target : t.current < target);
    if (work) arc(dry ? angle(target) : angle(t.current), dry ? angle(t.current) : angle(target), colour, LV_OPA_COVER);
    if (!off && std::isfinite(t.current))
      point(angle(t.current), std::max(ui::px(6), w * 2 / 3), theme::hex(theme::INK), LV_OPA_50, false);
    point(angle(target), w + ui::px(large ? 8 : 4), theme::hex(theme::CARD), LV_OPA_COVER, true);
  }
#else
  (void) t;
  (void) card;
  (void) minus;
  (void) plus;
  (void) large;
#endif
}

// ---- The climate card's parts (docs/CARD_PARTS.md): each paints itself from the tile ----
// The mode keys a card shows: the first `count` modes, and the mode in use in the last key when it lies beyond them,
// so the card always says where it stands.
inline std::vector<std::string> climate_shown_keys(const std::vector<std::string> &modes, int count,
                                                   const std::string &mode) {
  std::vector<std::string> keys(modes.begin(), modes.begin() + std::min<int>(count, (int) modes.size()));
  if ((int) modes.size() > count && count > 0)
    for (int i = count; i < (int) modes.size(); ++i)
      if (modes[i] == mode) keys.back() = mode;
  return keys;
}

inline int climate_card_mode_keys = 0;  // how many mode keys the open card has
// The power key: lit while the device runs in any mode.
inline void climate_power_paint(lv_obj_t *key, const Tile &t, const CardPart &) {
  const bool off = tile_controls::climate_off(t);
  kit::wear(key, power_tone(!off));
}

// The number between - and +: the value being set, grey while the device is off.
inline void climate_number_paint(lv_obj_t *number, const Tile &t, const CardPart &) {
  label(number, climate_number_text(t));
  set_color(number, LV_STYLE_TEXT_COLOR,
            tile_controls::climate_off(t) ? lv_color_hex(theme::absent()) : theme::color(theme::INK));
}

// - or + (arg -1 or 1): faded at the end of the device's span.
inline void climate_limit_paint(lv_obj_t *key, const Tile &t, const CardPart &part) {
  const float shown = std::isfinite(t.edit_value) ? t.edit_value : tile_controls::edit_target(t);
  const bool known = std::isfinite(shown) && !tile_controls::climate_range(t);
  const bool end = known && (part.arg < 0 ? shown <= t.minimum : shown >= t.maximum);
  paint_state(key, LV_STATE_DISABLED, card_blocked || end);
}

// A mode key (value: its mode), in Home Assistant's colour for its mode while it is the one in use.
inline kit::Tone climate_mode_tone(bool selected, uint32_t colour) {
  if (selected) return {theme::chosen(colour), theme::KEY, theme::ON_ACCENT, kit::Tone::NEVER};
  return {theme::CARD, theme::KEY, theme::SLATE, kit::Tone::NEVER, LV_OPA_COVER, theme::LINE};
}

inline void climate_mode_paint(lv_obj_t *key, const Tile &t, const CardPart &part) {
  const bool selected = !tile_controls::climate_off(t) && part.value == tile_controls::current_mode(t);
  const uint32_t colour = tile_controls::thermostat_mode_color(t, part.value);
  kit::wear(key, climate_mode_tone(selected, colour));
#ifdef SD_MOD_LIVING_ICONS
  if (auto *glyph = kit::face(key)) living_icons::dress(glyph, selected && tile_controls::at_work(t));
#endif
}

// A segment of the fan or swing row (arg: the row's kind, value: its choice).
inline void climate_row_paint(lv_obj_t *segment, const Tile &t, const CardPart &part) {
  // The rows are worked out once per paint of the card, not once per segment.
  static uint32_t pass = 0;
  static std::vector<tile_controls::ClimateRow> rows;
  if (pass != card_pass) {
    pass = card_pass;
    rows = tile_controls::climate_rows(t);
  }
  for (const auto &row : rows)
    if (row.kind == (char) part.arg) {
      kit::choose(segment, row.current == part.value);
      return;
    }
}

// A card of two pages (climate_card::paged_layout): the pager's chevrons turn it.
inline void climate_pager_step(int step) {
  climate_page = std::clamp(climate_page + step, 0, 1);
  redraw_detail();
}

// ---- A row with more choices than its segments hold (tile_controls::ClimateRow::listed) ----
// On the card it is one key across the row's track: its name at the left, the choice it is on at the right with a
// chevron, as a row of a lamp's effects page. A tap opens its list (climate_list): every choice in the select card's
// rows under the top bar, which names the row; a choice or Back returns to the card.
// The row whose list is open, or none: a list whose row is gone, or holds its choices as segments now, closes.
inline bool climate_list_open(const Tile &t, tile_controls::ClimateRow *out = nullptr) {
  if (!climate_list) return false;
  for (auto &row : tile_controls::climate_rows(t))
    if (row.kind == climate_list && row.listed()) {
      if (out) *out = row;
      return true;
    }
  climate_list = 0;
  return false;
}

// The choice on the row's key (arg: the row's kind), in the words of its list.
inline void climate_list_value_paint(lv_obj_t *value, const Tile &t, const CardPart &part) {
  for (const auto &row : tile_controls::climate_rows(t))
    if (row.kind == (char) part.arg) {
      label(value, row.current_label());
      return;
    }
}

// A row of the open list (arg: the row's kind, value: its choice): the select card's tint and tick on the chosen one.
inline void climate_list_paint(lv_obj_t *row, const Tile &t, const CardPart &part) {
  static uint32_t pass = 0;
  static std::vector<tile_controls::ClimateRow> rows;
  if (pass != card_pass) {
    pass = card_pass;
    rows = tile_controls::climate_rows(t);
  }
  for (const auto &r : rows)
    if (r.kind == (char) part.arg) {
      choice_row_paint(row, r.current == part.value);
      return;
    }
}

inline void climate_list_open_tap(Tile &t, int kind) {
  for (const auto &row : tile_controls::climate_rows(t))
    if (row.kind == (char) kind && row.listed()) {
      climate_list = row.kind;
      select_page = -1;
      redraw_detail();
    }
}

// A choice of a row, from its segment or from its open list, as a wish (docs/OPTIMISTIC.md): a mode as the mode keys
// send it, the fan, the swing and the away mode as their own action. `arg`: choice_of(the row's kind, its place).
inline void climate_choose(Tile &t, int arg) {
  for (const auto &row : tile_controls::climate_rows(t)) {
    if (row.kind != row_of(arg) || place_of(arg) >= row.values.size()) continue;
    const std::string &value = row.values[place_of(arg)];
    if (value == row.current) break;
    if (row.kind == 'm') {
      climate_mode_wish(t, value);
      break;
    }
    const auto a = tile_controls::climate_row_action(t, row.kind, value);
    using F = optimistic::Field;
    wish(t,
         row.kind == 'a'   ? F::AWAY_MODE
         : row.kind == 'f' ? F::FAN_MODE
                           : F::SWING_MODE,
         value, a.service, a.key, a.value);
    break;
  }
  if (!climate_list) return;
  climate_list = 0;
  redraw_detail();
}

inline void climate_mode_tap(Tile &t, int i) {
  const auto modes = tile_controls::climate_modes(t);
  if (i < (int) modes.size() && modes[i] != tile_controls::current_mode(t)) climate_mode_wish(t, modes[i]);
}

inline void climate_power_tap(Tile &t, int) {
  climate_power(t);
  redraw_detail();
}

// An end of a range, tapped: - and + move that one from now on, on the tile too.
inline void climate_end_tap(Tile &t, int end) {
  t.range_end = (uint8_t) end;
  climate_paint_ends(t);
  refresh_tile(detail_index, redraw_log::TileWhy::finger);
}

inline void climate_list_key(const Tile &t, const tile_controls::ClimateRow &row, const Rect &r,
                             const lv_font_t *font) {
  auto *key = card_row(detail_root,
                       {.at = r,
                        .tone = {theme::TRACK, theme::KEY_PRESSED, theme::INK},
                        .radius = r.h / 2,
                        .reach = overlay_card::grown(r.h)},
                       {climate_list_open_tap, row.kind, When::VIEW});
  const lv_font_t *glyphs = mini_icon_font ? mini_icon_font : font;
  const int side = std::max(ui::px(10), r.h / 3), text_y = (r.h - line_of(font)) / 2, chevron = line_of(glyphs);
  // The choice comes first: it keeps the width of the row's widest choice, so no choice is cut and it never moves; the
  // name takes what is left, and only where it fits whole (a narrow standing glass shows the icon and the choice).
  const int value_right = r.w - side / 2 - chevron - ui::px(2), room = value_right - side;
  int widest = 0;
  for (const auto &label : row.labels) widest = std::max(widest, (int) text_width(label.c_str(), font));
  const int value_w = std::min(room, widest + ui::px(2));
  const std::string row_name = tile_controls::climate_row_name(t, row.kind);
  const int name_w = room - value_w - ui::px(8);
  if (name_w >= (int) text_width(row_name.c_str(), font))
    kit::words(key, row_name, {.x = side, .y = text_y, .w = name_w, .font = font});
  auto *value =
      kit::words(key, row.current_label(),
                 {.x = value_right - value_w, .y = text_y, .w = value_w, .font = font, .align = LV_TEXT_ALIGN_RIGHT});
  lv_label_set_long_mode(value, LV_LABEL_LONG_DOT);
  kit::words(key, "\U000F0142",
             {.x = value_right,
              .y = (r.h - chevron) / 2,
              .w = chevron,
              .font = glyphs,
              .ink = theme::CHEVRON,
              .align = LV_TEXT_ALIGN_RIGHT});
  card_bind(value, t, climate_list_value_paint, "", row.kind);
}

// The line that says what the device does (arg 1: the short words of the caption under the number).
inline void card_status_paint(lv_obj_t *line, const Tile &t, const CardPart &part) {
  label(line, card_status(t, part.arg != 0));
}

// What decides the climate card's parts: its modes and rows, a range's band and a humidifier's ring, which draw their
// values into their shape. A mode, a fan speed, the number, on and off are painted.
inline uint32_t climate_card_shape(const Tile &t) {
  Fingerprint f;
  auto add = [&](const std::string &text) {
    f.add(text);
    f.write('|');
  };
  auto number = [&](float v) {
    char b[24];
    snprintf(b, sizeof(b), "%.2f", v);
    add(b);
  };
  add(t.entity);
  f.write(fresh() && t.available());
  add(t.unit);
  add(t.device_class);
  number(t.minimum);
  number(t.maximum);
  number(t.step);
  add(std::to_string(t.supported));
  // A power key that comes and goes with the state (no TURN_ON: none while off) is another card.
  f.write(tile_controls::climate_power(t) != tile_controls::ClimatePower::NONE);
  const auto modes = tile_controls::climate_modes(t);
  for (const auto &m : modes) add(m);
  f.write('|');
  for (const auto &k : climate_shown_keys(modes, climate_card_mode_keys, tile_controls::current_mode(t))) add(k);
  for (const auto &row : tile_controls::climate_rows(t)) {
    f.write(row.kind);
    add(row.icon);
    for (const auto &v : row.values) add(v);
    for (const auto &w : row.labels) add(w);
  }
  const bool range = tile_controls::climate_range(t), wet = tile_controls::humidifier(t);
  f.write(range);
  f.write(wet);
  // A row's list instead of the card, and the page of it; the card's own page.
  f.write(climate_list);
  if (climate_list) add(std::to_string(select_page));
  f.write((char) climate_page);
  if (range) {
    number(tile_controls::range_end(t, tile_controls::RANGE_LOW));
    number(tile_controls::range_end(t, tile_controls::RANGE_HIGH));
    number(t.current);
    number(t.edit_value);
    number(t.edit_high);
    f.write(t.range_end);
  }
  if (wet) {
    number(t.current);
    number(tile_controls::edit_target(t));
    number(t.edit_value);
    add(t.extra().hvac_action);
    f.write(tile_controls::climate_off(t));
  }
  return f.value;
}

// The top bar names the row whose list is open, else the thermostat.
inline std::string climate_title(const Tile &t) {
  tile_controls::ClimateRow row;
  return climate_list_open(t, &row) ? tile_controls::climate_row_name(t, row.kind) : t.name;
}

// Back from a row's list to the card.
inline bool climate_list_close() {
  if (!climate_list) return false;
  climate_list = 0;
  redraw_detail();
  return true;
}

// The faces the card's words and glyphs take.
struct ClimateFaces {
  const lv_font_t *text = !ui::large() && control_font ? control_font : detail_font;
  const lv_font_t *small = small_font ? small_font : text;
  const lv_font_t *mini = mini_icon_font ? mini_icon_font : detail_font;
  // The tiles' larger icons on a key with the height for them.
  const lv_font_t *icons(int room) const {
    const lv_font_t *tile = tile_icon_font();
    return tile && lv_font_get_line_height(tile) <= room ? tile : mini;
  }
};

// A row's list while one is open: the select card's rows under the top bar, which has the row's name (climate_title).
inline void climate_open_list(const CardPage &page, const tile_controls::ClimateRow &row, int top) {
  render_choice_list(page.t, row.values, row.labels, row.current, {climate_choose, choice_of(row.kind, 0), When::WISH},
                     climate_list_paint, row.kind, ui::large(), page.width, page.height, overlay_card::pad(), top);
}

// How large the knob of a range's end is: a touch smaller than its row, so it keeps clear of the digits above it.
inline int climate_knob(const climate_card::Metrics &m) {
  return std::clamp(m.min_row() - ui::px(6), ui::px(18), ui::px(26));
}

// Every block's place. A range's band takes the place of the word under the number: the knob, a hair of air, and the
// degrees under the knobs where they stay clear of them. On glass so short that the number would get the small digits,
// the rows go to a second page (climate_page). Without a temperature to set there is no setpoint: the state line, the
// modes and the rows (tile_controls::climate_setpoint).
inline climate_card::Layout climate_layout(const CardPage &page, const climate_card::Metrics &m, int top, int modes,
                                           int rows) {
  const auto &t = page.t;
  const bool range = tile_controls::climate_range(t);
  climate_card::Metrics taken = m;
  if (range) taken.caption_h = climate_knob(m) + ui::px(4) + m.caption_h;
  auto l =
      climate_card::paged_layout(taken, page.width, top, page.height, page_bar::height(), climate_page, modes, rows,
                                 page.columns, range, tile_controls::climate_setpoint(t), opened.bar_state != nullptr);
  // A humidifier's ring takes the setpoint's height, its - and + (a mode key's height, as on every card) beside it.
  if (tile_controls::humidifier(t) && !l.setpoint.empty()) {
    const auto &c = l.setpoint;
    const int key = l.minus.h, ring = c.h - ui::px(ui::large() ? 16 : 8);
    climate_card::keys_beside(m, l, c.x, c.w, c.cy() - key / 2, key, ring);
    l.number.y = c.cy() - (l.number.h + (l.caption.empty() ? 0 : l.caption.h)) / 2;
    if (!l.caption.empty()) l.caption.y = l.number.bottom();
  }
  return l;
}

// A range's band: the scale with its degrees, coloured by its sections. The band's centre line is climate_track_y: the
// scale draws its main line just inside its top edge. Its side padding holds the band's round ends, which reach half a
// width past the first and last value.
inline lv_obj_t *climate_scale(const Tile &t, const climate_card::Rect &at, int thick) {
  auto *scale = lv_scale_create(detail_root);
  lv_obj_remove_style_all(scale);
  kit::place(scale, {climate_track_x - thick / 2, climate_track_y - thick / 2, climate_track_w + thick,
                     at.h - climate_knob_d / 2 - ui::px(2) + thick / 2});
  lv_obj_set_style_pad_left(scale, thick / 2, LV_PART_MAIN);
  lv_obj_set_style_pad_right(scale, thick / 2, LV_PART_MAIN);
  lv_scale_set_mode(scale, LV_SCALE_MODE_HORIZONTAL_BOTTOM);
  lv_obj_remove_flag(scale, LV_OBJ_FLAG_CLICKABLE);
  lv_scale_set_range(scale, 0, std::max(1, range_units(t, t.maximum)));
  // A tick a degree places the labels; only the ticks with a degree under them are drawn, every 5 or 10 degrees.
  const int degrees = std::max(1, (int) std::lround(t.maximum - t.minimum)), every = degrees > 40 ? 10 : 5;
  lv_scale_set_total_tick_count(scale, degrees + 1);
  lv_scale_set_major_tick_every(scale, every);
  lv_scale_set_label_show(scale, true);
  climate_tick_words.clear();
  climate_tick_src.clear();
  for (int d = 0; d <= degrees; d += every)
    climate_tick_words.push_back(tile_controls::format_value(t.minimum + d, 1, "°"));
  for (auto &word : climate_tick_words) climate_tick_src.push_back(word.c_str());
  climate_tick_src.push_back(nullptr);
  lv_scale_set_text_src(scale, climate_tick_src.data());
  // The main line only sets the band's place; the sections draw it, so no two lines mix at the ends.
  lv_obj_set_style_line_width(scale, thick, LV_PART_MAIN);
  lv_obj_set_style_line_opa(scale, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_line_opa(scale, LV_OPA_TRANSP, LV_PART_ITEMS);
  lv_obj_set_style_length(scale, 0, LV_PART_ITEMS);
  lv_obj_set_style_line_width(scale, 1, LV_PART_INDICATOR);
  lv_obj_set_style_line_color(scale, theme::color(theme::LINE), LV_PART_INDICATOR);
  lv_obj_set_style_length(scale, thick / 2 + ui::px(4), LV_PART_INDICATOR);
  // The degrees start under the knobs: the gap after the tick is what the knob reaches past the tick. (pad_bottom of
  // the indicator part is that gap in a straight scale; pad_radial only counts in a round one.)
  lv_obj_set_style_pad_bottom(scale, std::max(0, climate_knob_d / 2 - (thick / 2 + ui::px(4)) + ui::px(2)),
                              LV_PART_INDICATOR);
  lv_obj_set_style_text_font(scale, ClimateFaces().small, LV_PART_INDICATOR);
  lv_obj_set_style_text_color(scale, theme::color(theme::SUBTLE), LV_PART_INDICATOR);
  return scale;
}

// Its colours: half of heat under the range and half of cool over it, the track between, and whole where the room is
// outside the range. Whether it is, is the answer: the device has work to do then.
inline bool climate_band(lv_obj_t *scale, const Tile &t, int thick) {
  enum Part : uint8_t { HEAT_SIDE, COOL_SIDE, HEATING, COOLING, BETWEEN };
  if (!climate_sec_init) {
    for (auto &style : climate_sec_style) lv_style_init(&style);
    climate_sec_init = true;
  }
  const char *sides[2] = {"heat", "cool"};
  for (int i = 0; i < 5; ++i) {
    auto *style = &climate_sec_style[i];
    lv_style_set_line_width(style, thick);
    lv_style_set_line_color(
        style, i == BETWEEN ? theme::color(theme::TRACK) : lv_color_hex(tile_controls::mode_color(sides[i % 2])));
    lv_style_set_line_opa(style, i <= COOL_SIDE ? LV_OPA_50 : LV_OPA_COVER);
  }
  const auto band = [&](Part part, int from, int to) {
    if (to < from) return;
    auto *section = lv_scale_add_section(scale);
    lv_scale_set_section_range(scale, section, from, to);
    lv_scale_set_section_style_main(scale, section, &climate_sec_style[part]);
  };
  const int units = std::max(1, range_units(t, t.maximum));
  const int low = range_units(t, tile_controls::range_end(t, tile_controls::RANGE_LOW));
  const int high = range_units(t, tile_controls::range_end(t, tile_controls::RANGE_HIGH));
  const int now = std::isfinite(t.current) ? std::clamp(range_units(t, t.current), 0, units) : -1;
  const bool cold = now >= 0 && now <= low, hot = now >= 0 && now >= high;
  band(BETWEEN, low, high);
  band(HEAT_SIDE, 0, low);
  band(COOL_SIDE, high, units);
  if (cold) band(HEATING, now, low);
  if (hot) band(COOLING, high, now);
  // A section's line has square ends (the scale reads only its width, colour and opacity): the band's two round ends
  // are two discs, opaque in the half-mixed colour, so where they overlap the section's end nothing darkens.
  for (int i = 0; i < 2; ++i) {
    const int x = climate_track_x + (i ? climate_track_w : 0) - thick / 2;
    kit::box(detail_root, {{x, climate_track_y - thick / 2, thick, thick},
                           theme::mix(tile_controls::mode_color(sides[i]), theme::hex(theme::CARD), 128),
                           kit::ROUND});
  }
  return cold || hot;
}

// A range: one number, the end last chosen, and under it the band with a knob for each end (climate_paint_ends).
inline void climate_range_band(const Tile &t, const climate_card::Metrics &m, const climate_card::Rect &at) {
  climate_knob_d = climate_knob(m);
  climate_track_x = at.x + climate_knob_d / 2;
  climate_track_w = at.w - climate_knob_d;
  climate_track_y = at.y + climate_knob_d / 2 + ui::px(2);
  const int thick = std::max(ui::px(6), climate_knob_d / 3);
  const bool works = climate_band(climate_scale(t, at, thick), t, thick);
  for (const int end : {tile_controls::RANGE_LOW, tile_controls::RANGE_HIGH}) {
    const bool high = end == tile_controls::RANGE_HIGH;
    auto *knob = card_key({.at = {0, 0, climate_knob_d, climate_knob_d},
                           .tone = {theme::CARD, range_tint(end), theme::INK},
                           .reach = ui::touch_min() / 2},
                          {climate_end_tap, end, When::LOCAL});
    lv_obj_set_style_border_color(knob, lv_color_hex(tile_controls::mode_color(high ? "cool" : "heat")), 0);
    lv_obj_set_style_shadow_width(knob, ui::px(6), 0);
    lv_obj_set_style_shadow_opa(knob, LV_OPA_20, 0);
    climate_widgets.ends[high] = knob;
  }
  // The room's mark: a line a little taller than the band, only while the device has work to do. Home Assistant cuts a
  // gap in its arc of 24 px; in a band this thin a gap reads as a stain, a line reads.
  climate_widgets.now_mark = kit::box(
      detail_root, {{0, climate_track_y - thick / 2 - ui::px(2), ui::px(2), thick + ui::px(4)}, theme::INK, ui::px(1)});
  if (!works) lv_obj_add_flag(climate_widgets.now_mark, LV_OBJ_FLAG_HIDDEN);
  climate_paint_ends(t);
}

// The setpoint: the number between the two keys, and under it the word or, for a range, the band. On the glass's
// ground, no card of its own: white is what a finger touches. The - and + are the mode keys' kind.
inline void climate_setpoint(const Tile &t, const climate_card::Metrics &m, const climate_card::Layout &l) {
  const ClimateFaces face;
  const kit::Tone tone{theme::CARD, theme::KEY_PRESSED, theme::INK, kit::Tone::NEVER, LV_OPA_COVER, theme::LINE};
  const auto step = [&](const climate_card::Rect &at, const char *icon, int way) {
    auto *key = card_key({.at = at, .icon = icon, .font = face.icons(l.minus.h - ui::px(8)), .tone = tone},
                         {climate_step, way, When::SERIES});
    // A range stops at the other end in climate_step; a single setpoint fades the key at the end of the span.
    card_bind(key, t, climate_limit_paint, "", way);
    lv_obj_add_event_cb(key, climate_hold, LV_EVENT_LONG_PRESSED_REPEAT, (void *) (intptr_t) way);
    return key;
  };
  auto *down = step(l.minus, tile_controls::glyph::MINUS, -1);
  auto *up = step(l.plus, tile_controls::glyph::PLUS, 1);
  const bool range = tile_controls::climate_range(t);
  if (!range && tile_controls::humidifier(t)) humidity_ring(t, l.setpoint, l.minus, l.plus, ui::large());
  const lv_font_t *digits = l.small_number && watch_font ? watch_font : climate_setpoint_face(&t);
  climate_widgets.number = kit::words(detail_root, "",
                                      {.x = l.number.x,
                                       .y = l.number.y,
                                       .w = l.number.w,
                                       .font = digits,
                                       .ink = tile_controls::climate_off(t) ? theme::OFF : theme::INK,
                                       .align = LV_TEXT_ALIGN_CENTER});
  if (range) {
    climate_widgets.keys[0] = down;
    climate_widgets.keys[1] = up;
    climate_range_band(t, m, l.caption);
    return;
  }
  card_bind(climate_widgets.number, t, climate_number_paint);
  if (l.caption.empty()) return;
  // The word under the number, or what the thermostat is doing when the glass had no room for a line of its own.
  auto *caption = kit::words(detail_root, l.caption_is_status ? "" : tr(txt::climate_target),
                             {.x = l.caption.x,
                              .y = l.caption.y,
                              .w = l.caption.w,
                              .font = face.small,
                              .ink = theme::SUBTLE,
                              .align = LV_TEXT_ALIGN_CENTER});
  if (!l.caption_is_status) return;
  opened.status = card_bind(caption, t, card_status_paint, "", 1);
  opened.status_brief = true;
}

// One key per mode, in Home Assistant's colour for the one in use. A device with one mode shows none: the power key
// already turns it on and off. More modes than keys: the mode in use takes the last key, so the card always says where
// it stands.
inline void climate_mode_row(const Tile &t, const climate_card::Layout &l, const std::vector<std::string> &modes) {
  const int count = std::min<int>(l.mode_count, (int) modes.size());
  climate_card_mode_keys = count;
  if (!count) return;
  const int w = (l.modes.w - (count - 1) * l.mode_gap) / count;
  const auto shown = climate_shown_keys(modes, count, tile_controls::current_mode(t));
  const lv_font_t *icons = ClimateFaces().icons(l.modes.h - ui::px(6));
  for (int i = 0; i < count; ++i) {
    const int place = (int) (std::find(modes.begin(), modes.end(), shown[i]) - modes.begin());
    auto *key = card_key({.at = {l.modes.x + i * (w + l.mode_gap), l.modes.y, w, l.modes.h},
                          .icon = tile_controls::thermostat_mode_icon(t, shown[i]),
                          .font = icons,
                          .tone = climate_mode_tone(false, 0)},
                         {climate_mode_tap, place, When::WISH});
    card_bind(key, t, climate_mode_paint, shown[i]);
  }
}

// The fan and the swing, each a row of choices behind its icon, on one white card.
inline void climate_setting_rows(const Tile &t, const climate_card::Metrics &m, const climate_card::Layout &l,
                                 const std::vector<tile_controls::ClimateRow> &rows) {
  if (!l.row_count) return;
  const ClimateFaces face;
  const int icon_h = face.mini ? lv_font_get_line_height(face.mini) : m.text_h;
  detail_card(l.settings.x, l.settings.y, l.settings.w, l.settings.h);
  for (int i = 0; i < l.row_count && i < (int) rows.size(); ++i) {
    const auto &row = rows[i];
    const auto &icon = l.row_icons[i];
    kit::words(
        detail_root, row.icon,
        {.x = icon.x, .y = icon.y + (icon.h - icon_h) / 2, .w = icon.w, .font = face.mini, .ink = theme::SUBTLE});
    if (row.listed()) {
      climate_list_key(t, row, l.row_tracks[i], face.text);
      continue;
    }
    int chosen = -1;
    for (size_t v = 0; v < row.values.size(); ++v)
      if (row.values[v] == row.current) chosen = (int) v;
    const auto made = card_segments(
        {.at = l.row_tracks[i], .labels = row.labels, .chosen = chosen, .font = face.text, .smaller = face.small},
        {climate_choose, choice_of(row.kind, 0), When::WISH});
    for (size_t v = 0; v < made.size() && v < row.values.size(); ++v)
      card_bind(made[v], t, climate_row_paint, row.values[v], row.kind);
  }
}

inline void render_climate_detail(const CardPage &page) {
  auto &t = page.t;
  const auto m = climate_metrics(ui::large(), &t);
  const int top = climate_top(m);
  tile_controls::ClimateRow listed;
  if (climate_list_open(t, &listed)) {
    climate_open_list(page, listed, top);
    card_shaped(t, climate_card_shape);
    return;
  }
  // Its state stands under the name where the bar has the height for it; the stack leaves it out then.
  opened.bar_state = detail_bar::state_line(detail_root, page.bar, detail_font);
  const auto modes = tile_controls::climate_modes(t);
  const auto rows = tile_controls::climate_rows(t);
  const auto l = climate_layout(page, m, top, (int) modes.size(), (int) rows.size());
  climate_page = l.page;
  opened.placed = true;  // the layout has already put every block where the glass has room for it

  // The power key, across from the back key: lit while the device runs in any mode. It is there while it can do
  // something (tile_controls::climate_power): a card is built again when that changes (climate_shape).
  if (tile_controls::climate_power(t) != tile_controls::ClimatePower::NONE)
    card_bind(card_key({.at = bar_key(),
                        .icon = tile_controls::glyph::POWER,
                        .font = ClimateFaces().mini,
                        .tone = power_tone(!tile_controls::climate_off(t))},
                       {climate_power_tap, 0, When::WISH}),
              t, climate_power_paint);
  if (opened.bar_state) opened.status = card_bind(opened.bar_state, t, card_status_paint);  // in the top bar's capsule
  else if (!l.status.empty())
    opened.status = card_bind(kit::words(detail_root, "",
                                         {.x = l.status.x,
                                          .y = l.status.y,
                                          .w = l.status.w,
                                          .font = ClimateFaces().text,
                                          .ink = theme::MUTED,
                                          .align = LV_TEXT_ALIGN_CENTER}),
                              t, card_status_paint);
  if (tile_controls::climate_setpoint(t) && !l.setpoint.empty()) climate_setpoint(t, m, l);
  climate_mode_row(t, l, modes);
  climate_setting_rows(t, m, l, rows);
  // The pager every page shares (page_bar.h), across the foot of the glass, on a card of two pages.
  if (l.pages > 1) page_bar::show(page_bar::make(detail_root, climate_pager_step), l.page, l.pages);
  // Everything that changes with a mode, a choice, the number or on and off paints itself from here on.
  card_shaped(t, climate_card_shape);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
