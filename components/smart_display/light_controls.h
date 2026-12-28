#pragma once
#include "sd_global.h"
// The colour card's three rows: a light's colour, white shade and brightness (firmware 0.2.80+). Since dev the card is
// built the way the pages over a card are (group_page.h, effects_page.h): made when it opens and thrown away when it
// closes (runtime_tiles::colour_open, colour_close), painted from the light's tile on every change (paint), and a
// slider let go is a wish the runtime makes through `commits` (docs/OPTIMISTIC.md). It keeps no state of Home Assistant
// of its own. The values part stays free of LVGL for tests/test_light_controls.cpp.
//
// On a still glass (docs/PAPER.md) the first two rows are not sliders: a spectrum in ink says nothing, so the colour
// and the white shade are keys with names (light_choices.h), the one the light has now filled. The brightness stays
// the slider it is, which that glass draws as a level like every slider (still_glass_lvgl.h).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "screen_text.h"
#include "ui_scale.h"

namespace light_controls {
inline int clamp(int value, int low, int high) { return std::max(low, std::min(high, value)); }
// What the rows show: the light as its tile holds it, a wish included. `color` and `temperature` say which of the
// first two rows it has (its colour modes); brightness is 0 while it is off. `accent` is the colour its brightness
// takes: the lamp's own where it has one, as on its tile (tile_controls::lamp_accent).
struct Values {
  int hue = 0, kelvin = 3000, minimum = 0, maximum = 0, brightness = 0;
  uint32_t accent = 0;
  bool color = false, temperature = false;
  // A white-shade slider needs the light's own range; until Home Assistant names it the row waits.
  bool temperature_ready() const { return minimum >= 1000 && maximum <= 15000 && maximum > minimum; }
  // Which rows show and where: what decides whether the card is laid out again.
  bool same_rows(const Values &o) const { return color == o.color && temperature == o.temperature; }
};
}  // namespace light_controls

#ifndef LIGHT_CONTROLS_TEST
#include "esphome/core/log.h"
#include "lvgl.h"
#include "detail_bar.h"
#include "display_shape.h"
#include "kit.h"
#include "esphome/core/hal.h"
#include "light_choices.h"
#include "screen_input.h"
#include "screen_motion.h"
#include "theme.h"
#include "tile_controls.h"
#include <functional>
namespace light_controls {
struct Row {
  lv_obj_t *box{}, *slider{}, *name{}, *value{}, *icon{};
  int text_x = 0;
  bool dirty = false;
  unsigned index{};
  bool off = false;
  int held = 0;
  int h = 0;  // the height of its card
  // On a still glass the colour and the white shade are keys with names, and no slider: the keys, how many, and
  // which one stands filled (-1: none).
  lv_obj_t *keys[light_choices::COLOURS]{};
  int count = 0, chosen = -1;
};

inline Row rows[3];
// The card the rows stand on: a hand's width, in the middle of the overlay that covers the glass.
inline lv_obj_t *card = nullptr;
SD_GLOBAL std::function<void(int)> commits[3];
inline bool demo = false;
// What the rows show now (paint): a white shade let go is held to the light's own range.
inline Values shown;
// Where the three rows start, their pitch, the gap between them and the height of the glass they were built
// for: place() puts the rows that show in the middle of the room under the title with them.
inline int top, spacing, row_gap, glass_h;
// Rows a card adds under the three (a light's presets, module light_presets): counted when the rows share the room, and
// the place and size of a row, for the card to draw its own in the same shape (place() returns where it goes).
inline int extra = 0;
inline int row_x = 0, row_w = 0, row_h = 0, row_inset = 0, row_text_y = 0;
// A row's own white card, as each of the three has one (a change of look builds the card again).
inline lv_obj_t *row_card(lv_obj_t *parent, int x, int y, int w, int h) {
  return kit::box(
      parent,
      {.at = {x, y, w, h}, .ground = theme::CARD, .radius = ui::px(ui::large() ? 18 : 10), .line = theme::LINE});
}

// The picker's own spectrum: the colours a light can take, not a look, so they stay the same in dark.
constexpr uint32_t WARM = 0xFF9C32, COOL = 0xC6E6FF;
inline constexpr uint32_t RAINBOW[] = {0xFF0000, 0xFFFF00, 0x00FF00, 0x00FFFF, 0x0000FF, 0xFF00FF, 0xFF0000};
// Temperature knob colour: the same warm-to-cool blend as the track under it.
inline lv_color_t kelvin_color(int value, int low, int high) {
  int mix = high > low ? clamp((value - low) * 255 / (high - low), 0, 255) : 128;
  return lv_color_hex(theme::mix(COOL, WARM, static_cast<uint8_t>(mix)));
}

// A row of named keys: the one the light has now stands filled, the others are paper with a rim.
inline void choose(Row &row, int chosen) {
  row.chosen = chosen;
  for (int n = 0; n < row.count; ++n) {
    auto *key = row.keys[n];
    if (!key) continue;
    const bool on = n == chosen;
    theme::ground(key, on ? theme::KEY_ON : theme::KEY);
    lv_obj_set_style_text_color(key, theme::color(on ? theme::KEY_ON_ICON : theme::INK), 0);
  }
}

inline void choice_tapped(lv_event_t *e) {
  auto &row = *static_cast<Row *>(lv_event_get_user_data(e));
  const int n = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_target_obj(e))));
  if (n < 0 || n >= row.count) return;
  if (row.index == 1 && !shown.temperature_ready()) return;
  if (!screen_input::touch_guard.accept_repeat(esphome::millis(), 360 + static_cast<int>(row.index) * 10 + n)) return;
  choose(row, n);
  const int value =
      row.index == 0 ? light_choices::HUES[n] : light_choices::shade_kelvin(n, shown.minimum, shown.maximum);
  if (row.index == 1) lv_label_set_text_fmt(row.value, "%d K", value);
  if (!demo && commits[row.index]) commits[row.index](value);
}

// Keep the row's title label clear of its right-aligned value label (e.g. long French labels beside "2000 K").
inline void fit_name(Row &row) {
  if (!row.name || !row.value || !row.box) return;
  const lv_font_t *font = lv_obj_get_style_text_font(row.box, LV_PART_MAIN);
  lv_point_t val_sz{0, 0};
  const char *val_txt = lv_label_get_text(row.value);
  if (font && val_txt && *val_txt)
    lv_text_get_size(&val_sz, val_txt, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  const int gap = val_sz.x > 0 ? ui::px(ui::large() ? 10 : 6) : 0;
  const int max_w = std::max(20, row_w - row.text_x - row_inset - static_cast<int>(val_sz.x) - gap);
  lv_obj_set_width(row.name, max_w);
}

inline void preview(Row &row) {
  if (!row.slider) return;
  int value = lv_slider_get_value(row.slider);
  if (row.index == 0) {
    lv_label_set_text_fmt(row.value, "%d°", value);
    lv_obj_set_style_bg_color(row.slider, lv_color_hsv_to_rgb(clamp(value, 0, 360) % 360, 100, 100), LV_PART_KNOB);
  } else if (row.index == 1) {
    lv_label_set_text_fmt(row.value, "%d K", value);
    lv_obj_set_style_bg_color(
        row.slider, kelvin_color(value, lv_slider_get_min_value(row.slider), lv_slider_get_max_value(row.slider)),
        LV_PART_KNOB);
  } else {
    // The range reaches below 1 only to draw the short stub that holds the handle at 1 %.
    if (value < 1) {
      lv_slider_set_value(row.slider, 1, LV_ANIM_OFF);
      value = 1;
    }
    // An off light shows only the track, as in Home Assistant, until the slider moves.
    lv_obj_set_style_bg_opa(row.slider, row.off ? LV_OPA_TRANSP : LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(row.slider, row.off ? LV_OPA_TRANSP : LV_OPA_COVER, LV_PART_KNOB);
    // The fill in the lamp's own colour on that colour's pale track, as its tile and a group's lamp page draw it
    // (tile_controls::lamp_accent, lamp_track): a lamp is one colour wherever it is shown.
    lv_obj_set_style_bg_color(row.slider, lv_color_hex(shown.accent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(
        row.slider, row.off ? theme::color(theme::TRACK) : lv_color_hex(tile_controls::lamp_track(shown.accent)),
        LV_PART_MAIN);
    if (row.off) lv_label_set_text(row.value, screen_text::tr(screen_text::txt::ha_off));
    else lv_label_set_text(row.value, screen_text::percent(value).c_str());
  }
  fit_name(row);
}

inline void event(lv_event_t *e) {
  auto &row = *static_cast<Row *>(lv_event_get_user_data(e));
  auto code = lv_event_get_code(e);
  if (code == LV_EVENT_VALUE_CHANGED) {
    // On release LVGL sets the value once more from the last touch point; say so when that throws
    // a dragged slider to one of its ends, so a stray touch sample shows up in the log.
    auto *indev = lv_indev_active();
    const int value = lv_slider_get_value(row.slider);
    if (!indev || lv_indev_get_state(indev) != LV_INDEV_STATE_RELEASED) row.held = value;
    else if (row.dirty && screen_input::release_jump(row.held, value, lv_slider_get_min_value(row.slider),
                                                     lv_slider_get_max_value(row.slider))) {
      static const char *const names[] = {"Color", "Color temperature", "Brightness"};
      lv_point_t point;
      lv_indev_get_point(indev, &point);
      ESP_LOGW("slider", "%s slider jumped on release: %d -> %d (touch x=%d y=%d)", names[row.index], row.held, value,
               (int) point.x, (int) point.y);
    }
    row.dirty = true;
    row.off = false;
    preview(row);
  }
  if (code == LV_EVENT_PRESS_LOST) row.dirty = false;
  if (code == LV_EVENT_RELEASED && row.dirty) {
    row.dirty = false;
    // A finger let go within the edge band of the glass meant the slider's end (screen_input::edge_snap).
    if (auto *indev = lv_indev_active()) {
      lv_point_t p;
      lv_indev_get_point(indev, &p);
      lv_area_t a;
      lv_obj_get_coords(row.slider, &a);
      const int screen = lv_display_get_horizontal_resolution(lv_obj_get_display(row.slider));
      const int snap = screen_input::edge_snap(p.x, a.x1, a.x2, screen, screen_input::edge_snap_band);
      if (snap) {
        const int end = snap > 0 ? lv_slider_get_max_value(row.slider) : lv_slider_get_min_value(row.slider);
        ESP_LOGI("slider", "Let go %d px from the %s edge: slider %d -> %d",
                 snap > 0 ? screen - 1 - (int) p.x : (int) p.x, snap > 0 ? "right" : "left",
                 (int) lv_slider_get_value(row.slider), end);
        lv_slider_set_value(row.slider, end, LV_ANIM_OFF);
        preview(row);
      }
    }
    int value = lv_slider_get_value(row.slider);
    if (row.index == 1) {
      if (!shown.temperature_ready()) return;
      value = clamp(value, shown.minimum, shown.maximum);
    }
    if (row.index == 2) value = clamp(value, 1, 100);
    if (!demo && commits[row.index]) commits[row.index](value);
  }
}

// The colours of a row's card, set when it is built (a change of look builds the card again).
inline void colours(Row &row) {
  lv_obj_set_style_bg_color(row.box, theme::color(theme::CARD), 0);
  lv_obj_set_style_border_color(row.box, theme::color(theme::LINE), 0);
  lv_obj_set_style_text_color(row.box, theme::color(theme::INK), 0);
  lv_obj_set_style_text_color(row.value, theme::color(theme::MUTED), 0);
  if (row.icon) lv_obj_set_style_text_color(row.icon, theme::color(theme::MUTED), 0);
  if (!row.slider) return;
  if (row.index < 2) lv_obj_set_style_border_color(row.slider, theme::color(theme::KNOB), LV_PART_KNOB);
  else lv_obj_set_style_bg_color(row.slider, theme::color(theme::KNOB), LV_PART_KNOB);
}

// A hue or a white shade: a gradient pill with a round knob in the chosen colour, on the colour card and in a group's
// panel of one lamp.
inline lv_obj_t *gradient_slider(lv_obj_t *parent, const kit::Rect &at, bool hue, int low, int high,
                                 lv_event_cb_t moved, void *user) {
  static constexpr uint32_t SHADES[] = {WARM, COOL};
  const bool large = ui::large();
  return kit::slider(parent, {.at = at,
                              .grip = kit::Grip::RING,
                              .colours = hue ? RAINBOW : SHADES,
                              .colour_count = hue ? 7 : 2,
                              .low = low,
                              .high = high,
                              .handle = ui::px(large ? 4 : 3),
                              .reach = ui::px(large ? 12 : 8),
                              .on_move = moved,
                              .user = user});
}

// The first two rows' keys on a still glass: how many each has, and the words of the first of them (the others follow).
inline int choices_of(int row) { return row == 0 ? light_choices::COLOURS : light_choices::SHADES; }
inline const char *choice_name(int row, int n) {
  return screen_text::tr((row == 0 ? screen_text::txt::light_color_red : screen_text::txt::light_shade_warm) + n);
}

// What stands where in a row: worked out once for the three of them.
struct RowPlan {
  const lv_font_t *font, *icon_font;
  const bool large = ui::large(), still = screen_motion::still();
  const int line_h = lv_font_get_line_height(font), inset = ui::px(large ? 18 : 10), text_y = ui::px(large ? 14 : 5);
  int x = ui::px(large ? 20 : 12), w = 0, h = 0;  // a row on the card
  kit::Rect track;                                // the slider in it
  // On a still glass: the names' keys under the words, and the level.
  int head = text_y + line_h + ui::px(large ? 8 : 4), key_h = 0, level_h = 0;
  const int key_gap = std::max(4, ui::px(large ? 8 : 4));
  light_choices::Grid grids[2];

  int keys_h(int row) const { return grids[row].rows * (key_h + key_gap) - key_gap; }
  int row_height(int row) const { return !still ? h : head + inset + (row < 2 ? keys_h(row) : level_h); }
};

// The slider at the foot of its row, under the words. A row squeezed by a short screen keeps its words: the track moves
// right under them and gets thinner, never thinner than something a finger can still drag.
inline kit::Rect track_in(const RowPlan &r) {
  const int w = r.w - 2 * r.inset, lowest = r.text_y + r.line_h + ui::px(r.large ? 6 : 3);
  int h = ui::px(r.large ? 32 : 18), y = r.h - r.inset + ui::px(r.large ? 2 : 3) - h;
  if (y < lowest) {
    const int foot = ui::px(r.large ? 8 : 4);
    h = std::max(ui::px(r.large ? 18 : 10), r.h - lowest - foot);
    y = r.h - h - foot;
  }
  return {r.inset, y, w, h};
}

// A still glass: keys with names for the colour and the white shade, as many beside each other as the row has room for,
// a level thick enough for a key at each end, and so each row as high as what it holds. What the glass lacks in height
// (`room` for the three) the keys give up, down to their words.
inline void plan_still(RowPlan &r, int room) {
  const int pad = ui::px(r.large ? 14 : 8);
  for (int row = 0; row < 2; ++row) {
    int widest = 0;
    for (int n = 0; n < choices_of(row); ++n) {
      lv_point_t size;
      lv_text_get_size(&size, choice_name(row, n), r.font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
      widest = std::max(widest, static_cast<int>(size.x));
    }
    r.grids[row] = light_choices::grid(choices_of(row), r.w - 2 * r.inset, widest + 2 * pad, r.key_gap);
  }
  r.key_h = std::max(ui::mm(6), r.line_h + ui::px(14));
  r.level_h = ui::mm(6);
  if (r.row_height(0) + r.row_height(1) + r.row_height(2) + 2 * row_gap > room) {
    r.key_h = r.line_h + ui::px(6);
    r.level_h = ui::mm(5);
  }
  r.track = {r.inset, r.head, r.w - 2 * r.inset, r.level_h};
}

// A row's icon and name at the left and its value at the right.
inline void row_words(Row &row, const RowPlan &r) {
  static constexpr const char *ICONS[] = {"\U000F03D8", "\U000F050F", "\U000F0335"};
  static constexpr decltype(screen_text::txt::light_color) NAMES[] = {
      screen_text::txt::light_color, screen_text::txt::light_color_temperature, screen_text::txt::light_brightness};
  int text_x = r.inset;
  if (r.icon_font) {
    const int icon_h = lv_font_get_line_height(r.icon_font);
    row.icon = kit::words(
        row.box, ICONS[row.index],
        {.x = r.inset - ui::px(r.large ? 2 : 1), .y = r.text_y + (r.line_h - icon_h) / 2, .font = r.icon_font});
    text_x += icon_h + ui::px(r.large ? 6 : 4);
  }
  row.text_x = text_x;
  row.name = kit::words(row.box, screen_text::tr(NAMES[row.index]),
                        {.x = text_x, .y = r.text_y, .w = std::max(20, r.w - text_x - r.inset)});
  lv_label_set_long_mode(row.name, LV_LABEL_LONG_DOT);
  row.value = lv_label_create(row.box);
  lv_obj_align(row.value, LV_ALIGN_TOP_RIGHT, -r.inset, r.text_y);
}

// The names as keys, on a still glass.
inline void row_keys(Row &row, const RowPlan &r) {
  const int i = static_cast<int>(row.index), columns = r.grids[i].columns;
  const int w = (r.w - 2 * r.inset - (columns - 1) * r.key_gap) / columns;
  row.count = choices_of(i);
  for (int n = 0; n < row.count; ++n) {
    auto *key = row.keys[n] = kit::room(
        row.box, {r.inset + n % columns * (w + r.key_gap), r.head + n / columns * (r.key_h + r.key_gap), w, r.key_h});
    lv_obj_add_flag(key, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(key, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(key, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_user_data(key, reinterpret_cast<void *>(static_cast<intptr_t>(n)));
    auto *word = lv_label_create(key);
    lv_label_set_text(word, choice_name(i, n));
    lv_obj_center(word);
    kit::taps(key, choice_tapped, &row);
  }
}

// The brightness: corners, handle and shortest fill as in Home Assistant's 42 px control slider. Its fill and its track
// take the lamp's colour as the light is painted (preview), not here. A level (still_glass_lvgl.h draws it) has no stub
// to hold: it counts from nothing in whole tenths.
inline lv_obj_t *brightness_slider(Row &row, const RowPlan &r) {
  return kit::slider(row.box, {.at = r.track,
                               .low = r.still ? 0 : 1,
                               .high = 100,
                               .stub = !r.still,
                               .handle = ui::px(r.large ? 4 : 3),
                               .corner = r.track.h * 12 / 42,
                               .reach = ui::px(r.large ? 12 : 8),
                               .on_move = event,
                               .user = &row});
}

inline void build_row(lv_obj_t *parent, Row &row, unsigned index, const RowPlan &r) {
  row.index = index;
  row.h = r.row_height(static_cast<int>(index));
  row.box = row_card(parent, r.x, top + static_cast<int>(index) * spacing, r.w, row.h);
  lv_obj_set_style_text_font(row.box, r.font, 0);
  row_words(row, r);
  const bool keys = r.still && index < 2;
  if (keys) row_keys(row, r);
  else if (index == 2) row.slider = brightness_slider(row, r);
  else row.slider = gradient_slider(row.box, r.track, index == 0, index ? 2000 : 0, index ? 6500 : 360, event, &row);
  colours(row);
  if (keys) choose(row, -1);
  else preview(row);
}

// Three white cards like the tiles: an icon, the name and the value, then a pill-shaped track.
// Colour and temperature are gradient pills with a round knob in the chosen colour; brightness
// is filled like the tile sliders, with the white handle inside the fill.
//
// `width` is the card's room, not the glass: a hue slider is dragged, so it keeps a hand's width like every
// other control (overlay_card::content_width). The board profile gives this the card it centred on the glass;
// before firmware 0.2.82 it got the whole screen and a ten-inch panel drew three sliders twenty-one
// centimetres wide across the top with two thirds of the glass empty under them.
inline void setup(lv_obj_t *parent, const lv_font_t *font, int width, int height,
                  const lv_font_t *icon_font = nullptr) {
  // The look decides the class, never the glass: a wide panel draws the same rows, only at its own density.
  RowPlan r{font, icon_font};
  int room = 0;
  if (ui::round()) {
    r.x = ui::px(r.large ? 10 : 5);
    top = std::max(ui::px(r.large ? 100 : 52), detail_bar::bottom() + ui::px(4));
    row_gap = ui::px(r.large ? 10 : 4);
    glass_h = height;
    const int wanted = ui::px(r.large ? 122 : 60), least = r.line_h + ui::px(r.large ? 40 : 28);
    room = std::max(0, height - top);
    spacing = std::max(least, std::min(wanted, (room + row_gap) / (3 + extra)));
  } else {
    top = ui::px(r.large ? 100 : 52);
    row_gap = ui::px(r.large ? 12 : 5);
    glass_h = height;
    // The three rows share the room under the title. A row wants the look's pitch, keeps at least a finger and
    // its words, and the three together never take more than what is left, so the card fits any glass it lands
    // on (a 800 x 480 panel at 217 dpi asked for 122 x 1.28 = 156 px a row and ran off the bottom). Three rows
    // are two pitches and one card: the last row needs no gap under it, which is why the gap counts once more.
    const int wanted = ui::px(r.large ? 122 : 60), least = ui::touch_min() + r.line_h + ui::px(12);
    room = height - top - ui::px(r.large ? 18 : 8);
    spacing = std::max(least, std::min(wanted, (room + row_gap) / (3 + extra)));
  }
  row_x = r.x;
  row_w = r.w = width - 2 * r.x;
  row_h = r.h = spacing - row_gap;
  row_inset = r.inset;
  row_text_y = r.text_y;
  if (r.still) plan_still(r, room - extra * spacing);
  else r.track = track_in(r);
  for (unsigned i = 0; i < 3; ++i) build_row(parent, rows[i], i, r);
}

// The rows the light has, in the middle of the room under the title, and only when that leaves more than a finger
// over: on a CYD and a Guition three rows already fill the glass, so nothing there moves. The way every card centres
// what it draws (overlay_card::centre).
inline int place(const Values &v) {
  // Each row that shows with its own height (all the same on a glass that is lit), and a gap between two.
  int block = extra * spacing - row_gap;
  for (unsigned i = 0; i < 3; ++i)
    if (i == 0 ? v.color : i == 1 ? v.temperature : true) block += rows[i].h + row_gap;
  const int over = ui::round() ? glass_h - top - block : glass_h - top - ui::px(ui::large() ? 18 : 8) - block;
  int y = over > ui::touch_min() ? top + over / 2 : top;
  for (unsigned i = 0; i < 3; ++i) {
    auto &row = rows[i];
    const bool visible = i == 0 ? v.color : i == 1 ? v.temperature : true;
    if (!visible) {
      lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN);
      continue;
    }
    lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_y(row.box, y);
    y += row.h + row_gap;
  }
  return y;
}

// The light as it is now: each slider where the tile says, unless a finger holds it or has just let it go (its wish
// is on its way and comes back through the tile). A white shade waits for the light's range; an off light shows only
// the brightness track, as in Home Assistant.
inline void paint(const Values &v, bool fresh_card) {
  shown = v;
  const int values[3] = {clamp(v.hue, 0, 360), v.temperature_ready() ? clamp(v.kelvin, v.minimum, v.maximum) : v.kelvin,
                         clamp(v.brightness, 1, 100)};
  for (unsigned i = 0; i < 3; ++i) {
    auto &row = rows[i];
    // Only a still glass has the keys (setup): asked first, so a glass that moves carries none of what paints them.
    if (screen_motion::still() && row.count) {
      // Named keys: the name nearest to what the light has; a white shade waits for the light's own range.
      if (i == 0) {
        lv_label_set_text(row.value, "");
        choose(row, light_choices::colour_of(values[0]));
      } else if (v.temperature_ready()) {
        lv_label_set_text_fmt(row.value, "%d K", values[1]);
        choose(row, light_choices::shade_of(values[1], v.minimum, v.maximum));
      } else {
        lv_label_set_text(row.value, screen_text::tr(screen_text::txt::light_waiting));
        choose(row, -1);
      }
      continue;
    }
    if (!row.slider || (!fresh_card && (row.dirty || lv_obj_has_state(row.slider, LV_STATE_PRESSED)))) continue;
    if (i == 1) {
      if (v.temperature_ready()) {
        lv_obj_remove_state(row.slider, LV_STATE_DISABLED);
        lv_slider_set_range(row.slider, v.minimum, v.maximum);
      } else lv_obj_add_state(row.slider, LV_STATE_DISABLED);
    }
    if (lv_slider_get_value(row.slider) != values[i]) lv_slider_set_value(row.slider, values[i], LV_ANIM_OFF);
    row.off = i == 2 && v.brightness <= 0;
    preview(row);
    row.dirty = false;
    if (i == 1 && !v.temperature_ready()) {
      lv_label_set_text(row.value, screen_text::tr(screen_text::txt::light_waiting));
      fit_name(row);
    }
  }
}

// The card is gone with its page (runtime_tiles::colour_close): nothing here points into it any more.
inline void forget() {
  for (auto &row : rows) row = Row{};
  card = nullptr;
}

}  // namespace light_controls
#endif
