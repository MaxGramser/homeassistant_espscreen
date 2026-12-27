// The climate card's full screen on the glass (what a tap on a thermostat or a humidifier opens, climate_card_lvgl.h):
// the setpoint with its - and +, a range's band, a key per mode, and the fan's and the swing's rows or their lists.
//
// Compiled on its own, as weather_view.cpp and button_view.cpp are: every header of this component lands in main.cpp,
// and on Xtensa the literal pool of one object file must stay within reach of all of its code. With ESPHome 2026.12
// (GCC 15) the link of the SenseCAP Indicator failed on this card's climate_scale (2026-12-23; docs/RELEASING.md, "The
// Xtensa literal range"). What stays in main.cpp is what the card's parts follow and what a tap on them does.
// What proves it: tests/test_climate_card.cpp, web/wasm/test_climate_detail.mjs.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "runtime_tiles.h"

namespace runtime_tiles {
// A row's list while one is open: the select card's rows under the top bar, which has the row's name (climate_title).
static void climate_open_list(const CardPage &page, const tile_controls::ClimateRow &row, int top) {
  render_choice_list(page.t, row.values, row.labels, row.current, {climate_choose, choice_of(row.kind, 0), When::WISH},
                     climate_list_paint, row.kind, ui::large(), page.width, page.height, overlay_card::pad(), top);
}

// How large the knob of a range's end is: a touch smaller than its row, so it keeps clear of the digits above it.
static int climate_knob(const climate_card::Metrics &m) {
  return std::clamp(m.min_row() - ui::px(6), ui::px(18), ui::px(26));
}

// Every block's place. A range's band takes the place of the word under the number: the knob, a hair of air, and the
// degrees under the knobs where they stay clear of them. On glass so short that the number would get the small digits,
// the rows go to a second page (climate_page). Without a temperature to set there is no setpoint: the state line, the
// modes and the rows (tile_controls::climate_setpoint).
static climate_card::Layout climate_layout(const CardPage &page, const climate_card::Metrics &m, int top, int modes,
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
static lv_obj_t *climate_scale(lv_obj_t *layer, const Tile &t, int height, int thick) {
  auto *scale = lv_scale_create(layer);
  lv_obj_remove_style_all(scale);
  kit::place(scale, {climate_track_x - thick / 2, climate_track_y - thick / 2, climate_track_w + thick,
                     height - climate_knob_d / 2 - ui::px(2) + thick / 2});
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
// outside the range: the device has work to do then, and the room's mark shows.
static void climate_band(lv_obj_t *layer, lv_obj_t *scale, const Tile &t, int thick) {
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
    kit::box(layer, {{x, climate_track_y - thick / 2, thick, thick},
                     theme::mix(tile_controls::mode_color(sides[i]), theme::hex(theme::CARD), 128),
                     kit::ROUND});
  }
  if (climate_widgets.now_mark) lv_obj_set_flag(climate_widgets.now_mark, LV_OBJ_FLAG_HIDDEN, !(cold || hot));
}

// The band with its two knobs, the number and the keys' tint, as the range stands (arg: the height of its room).
static void climate_range_paint(lv_obj_t *layer, const Tile &t, const CardPart &part) {
  using namespace tile_controls;
  if (climate_redraws(layer, t, {range_end(t, RANGE_LOW), range_end(t, RANGE_HIGH), t.current})) {
    const int thick = std::max(ui::px(6), climate_knob_d / 3);
    climate_band(layer, climate_scale(layer, t, (int) part.arg, thick), t, thick);
  }
  climate_paint_ends(t);
}

// A range: one number, the end last chosen, and under it the band with a knob for each end (climate_paint_ends).
static void climate_range_band(const Tile &t, const climate_card::Metrics &m, const climate_card::Rect &at) {
  climate_knob_d = climate_knob(m);
  climate_track_x = at.x + climate_knob_d / 2;
  climate_track_w = at.w - climate_knob_d;
  climate_track_y = at.y + climate_knob_d / 2 + ui::px(2);
  const int thick = std::max(ui::px(6), climate_knob_d / 3);
  auto *layer = climate_layer();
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
  card_bind(layer, t, climate_range_paint, "", at.h);
}

// The setpoint: the number between the two keys, and under it the word or, for a range, the band. On the glass's
// ground, no card of its own: white is what a finger touches. The - and + are the mode keys' kind.
static void climate_setpoint(const Tile &t, const climate_card::Metrics &m, const climate_card::Layout &l) {
  const ClimateFaces face;
  const kit::Tone tone{theme::CARD, theme::KEY_PRESSED, theme::INK, kit::Tone::NEVER, LV_OPA_COVER, theme::LINE};
  const auto step = [&](const climate_card::Rect &at, const char *icon, int way) {
    auto *key = card_key({.at = at, .icon = icon, .font = face.icons(l.minus.h - ui::px(8)), .tone = tone},
                         {climate_step, way, When::SERIES, true, climate_hold});
    // A range stops at the other end in climate_step; a single setpoint fades the key at the end of the span.
    card_bind(key, t, climate_limit_paint, "", way);
    return key;
  };
  auto *down = step(l.minus, tile_controls::glyph::MINUS, -1);
  auto *up = step(l.plus, tile_controls::glyph::PLUS, 1);
  const bool range = tile_controls::climate_range(t);
  if (!range && tile_controls::humidifier(t)) {
    humidity_ring_at = {l.setpoint, l.minus, l.plus};
    card_bind(climate_layer(), t, humidity_ring);
  }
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
static void climate_mode_row(const Tile &t, const climate_card::Layout &l, const std::vector<std::string> &modes) {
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
static void climate_setting_rows(const Tile &t, const climate_card::Metrics &m, const climate_card::Layout &l,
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
    int chosen = -1;
    for (size_t v = 0; v < row.values.size(); ++v)
      if (row.values[v] == row.current) chosen = (int) v;
    const kit::Segments look{
        .at = l.row_tracks[i], .labels = row.labels, .chosen = chosen, .font = face.text, .smaller = face.small};
    if (row.listed() || !kit::segments_fit(look)) {
      climate_list_key(t, row, l.row_tracks[i], face.text);
      continue;
    }
    const auto made = card_segments(look, {climate_choose, choice_of(row.kind, 0), When::WISH});
    for (size_t v = 0; v < made.size() && v < row.values.size(); ++v)
      card_bind(made[v], t, climate_row_paint, row.values[v], row.kind);
  }
}

void render_climate_detail(const CardPage &page) {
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
