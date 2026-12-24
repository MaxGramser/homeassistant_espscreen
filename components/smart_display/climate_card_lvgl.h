// The climate card and its parts.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// The full screen a tap opens is drawn in climate_view.cpp, a unit of its own; what stays here is what the parts of the
// open card follow and do.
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
  return tile_controls::format_value(tile_controls::edit_target(t), tile_controls::edit_step(t),
                                     tile_controls::setpoint_suffix(t));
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

// A -/+ key of the card, exactly as on the tile (step_wish): a range moves its chosen end. Held, it steps on.
inline void climate_step(Tile &t, int direction) { step_wish(t, direction); }
inline void climate_hold(Tile &t, int direction) {
  if (!step_held()) return;
  climate_step(t, direction);
  touch_feedback::step(direction);  // each step of a held key clicks, as a detent (touch_feedback.h)
}

// ---- A part of the card that is a picture of its values ----
// A range's band and a humidifier's ring stand on a layer of their own under the keys. The layer is drawn again when
// one of its values changed, so a step moves the picture while the key under the finger stays (docs/CARD_PARTS.md).
inline uint32_t climate_picture = 0;  // what the layer shows now
inline lv_obj_t *climate_layer() {
  climate_picture = 0;
  return kit::room(detail_root, {0, 0, LV_PCT(100), LV_PCT(100)});
}

// Whether the layer has to be drawn again for these values; it is empty then.
inline bool climate_redraws(lv_obj_t *layer, const Tile &t, std::initializer_list<float> values) {
  Fingerprint f;
  for (const float v : values) f.add(plugin_wish::number(std::isfinite(v) ? v : -999) + "|");
  f.add(std::to_string(tile_controls::accent(t)));
  f.write(tile_controls::climate_off(t));
  if (f.value == climate_picture) return false;
  climate_picture = f.value;
  lv_obj_clean(layer);
  return true;
}

// A humidifier's dial (firmware 0.42.0+): Home Assistant's humidity ring (ha-control-circular-slider) round the number,
// as a picture and not a control (the - and + set it, a finger on a small ring would not): a 270 degree track, the part
// from the minimum to the target filled at half strength (from the target to the maximum for a dehumidifier), the part
// still to go from the humidity now to the target in full while the device has work to do, a dot at the humidity now
// and a white knob at the target.
struct HumidityRing {
  Rect card, minus, plus;
};

inline HumidityRing humidity_ring_at;
inline void humidity_ring(lv_obj_t *layer, const Tile &t, const CardPart &) {
#if LV_USE_ARC
  const auto &[card, minus, plus] = humidity_ring_at;
  const bool large = ui::large();
  // Only on a glass that shades: the ring is a track and a part at half strength, and where those are rasters the
  // number and the line above it say the same.
  if (!theme::shades()) return;
  if (!climate_redraws(layer, t, {t.target, t.current, t.minimum, t.maximum})) return;
  const int d = std::min(plus.x - minus.right() - ui::px(large ? 16 : 8), card.h - ui::px(large ? 16 : 8));
  if (d < ui::px(70)) return;
  const int cx = card.cx(), cy = card.cy(), w = std::max(ui::px(large ? 10 : 6), d / 14);
  const bool off = tile_controls::climate_off(t), dry = t.device_class == "dehumidifier";
  const uint32_t colour = off ? theme::hex(theme::OFF) : theme::state(tile_controls::accent(t));
  auto arc = [&](int a0, int a1, uint32_t c, lv_opa_t opa) {
    if (a1 <= a0) return;
    auto *o = lv_arc_create(layer);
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
    auto *o = kit::box(layer, {{x - size / 2, y - size / 2, size, size}, c, LV_RADIUS_CIRCLE});
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(o, opa, 0);
    if (knob) {
      lv_obj_set_style_shadow_width(o, ui::px(6), 0);
      lv_obj_set_style_shadow_opa(o, LV_OPA_30, 0);
    }
  };
  arc(135, 405, theme::hex(theme::TRACK), LV_OPA_COVER);
  const float target = t.target;
  if (std::isfinite(target)) {
    if (!off) arc(dry ? angle(target) : 135, dry ? 405 : angle(target), colour, LV_OPA_50);
    const bool work = !off && std::isfinite(t.current) && (dry ? t.current > target : t.current < target);
    if (work) arc(dry ? angle(target) : angle(t.current), dry ? angle(t.current) : angle(target), colour, LV_OPA_COVER);
    if (!off && std::isfinite(t.current))
      point(angle(t.current), std::max(ui::px(6), w * 2 / 3), theme::hex(theme::INK), LV_OPA_50, false);
    point(angle(target), w + ui::px(large ? 8 : 4), theme::hex(theme::CARD), LV_OPA_COVER, true);
  }
#else
  (void) layer;
  (void) t;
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
  const float shown = tile_controls::edit_target(t);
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
  auto *key = card_key({.at = r,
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

// What decides the climate card's parts: its modes and rows, and whether it has a range's band or a humidifier's ring.
// A mode, a fan speed, the number, the band, the ring, on and off are painted.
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

// The card's drawing (climate_view.cpp, a unit of its own for the Xtensa literal range): a row's list, or the setpoint
// with its keys, the modes and the rows.
void render_climate_detail(const CardPage &page);
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
