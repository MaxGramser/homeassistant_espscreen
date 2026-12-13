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
// takes: the active colour (exact HS on lit glass, status palette on paper).
struct Values {
  int hue = 0, saturation = 100, kelvin = 3000, minimum = 0, maximum = 0, brightness = 0;
  uint32_t accent = 0;
  bool color = false, temperature = false;
  // A white-shade slider needs the light's own range; until Home Assistant names it the row waits.
  bool temperature_ready() const { return minimum >= 1000 && maximum <= 15000 && maximum > minimum; }
  // Which rows show and where: what decides whether the card is laid out again.
  bool same_rows(const Values &o) const { return color == o.color && temperature == o.temperature; }
};
// A view is local to the open card, never a request to change the lamp's active colour mode.
enum class ColourView { WHITE, RGB };
inline Values view_values(Values v, bool tabs, ColourView view) {
  if (tabs && v.color && v.temperature) {
    v.color = view == ColourView::RGB;
    v.temperature = view == ColourView::WHITE;
  }
  return v;
}
// A white-only light can put its two controls beside each other. Keep both tracks a finger wide and at
// least two fingers long, and keep the translated words inside their cards. No board-specific thresholds.
struct StandingWhite {
  int column = 0, height = 0, track_width = 0, track_height = 0;
  bool fits() const { return track_width > 0; }
};
inline StandingWhite standing_columns(int width, int height, int gap, int inset, int head, int touch, int words, int columns) {
  if (columns < 2 || columns > 3) return {};
  const int column = (width - (columns - 1) * gap) / columns;
  const int inner = column - 2 * inset - 2;  // the card's one-pixel rim on either side
  const int track_height = height - head - inset - 2;
  if (touch <= 0 || inner < std::max(touch, words) || track_height < 2 * touch) return {};
  // Use the card's room, up to three finger widths, without making a short track wider than it is long.
  const int track_width = std::min({inner, 3 * touch, 3 * track_height / 5});
  return {column, height, track_width, track_height};
}
// Short lit glass can stack compact horizontal controls instead. Labels and values share
// a column beside a finger-high track. Keep at least two finger widths of travel.
struct CompactRows {
  int row_height = 0, track_width = 0, track_height = 0;
  bool fits() const { return track_width > 0; }
};
inline CompactRows compact_rows(int width, int height, int gap, int inset, int touch, int line, int words, int count) {
  if (count < 2 || count > 3 || touch <= 0 || line <= 0 || words <= 0 || inset < 0 || gap < 0) return {};
  const int row = (height - (count - 1) * gap) / count;
  const int track = width - 2 * inset - 2 - words - gap;
  if (row < std::max(touch, 2 * line + 2 * inset + 2) || track < 2 * touch) return {};
  return {row, track, std::min(touch, row - 2)};
}
// A preset row must have room for its title, a full finger-sized key and its gap. The same
// reservation is used by the selector's fit check and by the actual standing layout.
inline int standing_preset_pitch(int text_y, int line, int padding, int touch, int gap) {
  return text_y + line + 2 * padding + touch + gap;
}
inline StandingWhite standing_white(int width, int height, int gap, int inset, int head, int touch, int words) {
  return standing_columns(width, height, gap, inset, head, touch, words, 2);
}
// Position a round marker inside the capsule, without shortening the native slider's touch range.
// The proportional ring follows the value on each gradient track; brightness uses its fill alone.
inline int standing_marker_diameter(int width) { return std::max(1, width * 58 / 100); }
inline int standing_marker_top(int height, int diameter, int guard, int value, int low, int high) {
  const int span = std::max(0, height - 1);
  const int point = high > low ? static_cast<int>(static_cast<int64_t>(high - clamp(value, low, high)) * span / (high - low)) : span / 2;
  return clamp(point - diameter / 2, guard, std::max(guard, height - diameter - guard));
}
// Native vertical sliders count up towards the top. Include the actual track ends even on an inset card.
inline int standing_end(int point, int top, int bottom) {
  return point <= top ? 1 : point >= bottom ? -1 : 0;
}
}

#ifndef LIGHT_CONTROLS_TEST
#include "esphome/core/log.h"
#include "lvgl.h"
#include "esphome/core/hal.h"
#include "light_choices.h"
#include "screen_input.h"
#include "screen_motion.h"
#include "theme.h"
#include "tile_controls.h"
#include <functional>
namespace light_controls {
struct Row {
  lv_obj_t *box{}, *slider{}, *value{}, *icon{}, *spectrum{}; bool dirty = false; unsigned index{}; bool off = false; int held = 0;
  int h = 0;  // the height of its card
  bool vertical = false;
  lv_obj_t *marker{};  // standing cards draw a round, non-interactive marker over the unchanged slider
  int marker_head = 0, marker_height = 0, marker_diameter = 0;
  // On a still glass the colour and the white shade are keys with names, and no slider: the keys, how many, and
  // which one stands filled (-1: none).
  lv_obj_t *keys[light_choices::COLOURS]{}; int count = 0, chosen = -1;
};
inline Row rows[4];  // hue, Kelvin, brightness, saturation
// The card the rows stand on: a hand's width, in the middle of the overlay that covers the glass.
inline lv_obj_t *card = nullptr;
SD_GLOBAL std::function<void(int)> commits[4];
inline bool demo = false;
// What the rows show now (paint): a white shade let go is held to the light's own range.
inline Values shown;
// Where the three rows start, their pitch, the gap between them and the height of the glass they were built
// for: place() puts the rows that show in the middle of the room under the title with them.
inline int top, spacing, row_gap, glass_h;
// Rows a card adds under the three (a light's presets, module light_presets): counted when the rows share the room, and
// the place and size of a row, for the card to draw its own in the same shape (place() returns where it goes).
inline int extra = 0;
inline int content_top() { return ui::px(ui::large() ? 100 : 52); }
inline int mode_height() { return ui::touch_min(); }
inline int mode_gap() { return ui::px(ui::large() ? 12 : 5); }
inline int mode_space() { return mode_height() + mode_gap(); }
inline int word_width(const char *word, const lv_font_t *font) {
  lv_point_t size;
  lv_text_get_size(&size, word, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return static_cast<int>(size.x);
}
// The standing cards use smaller insets than horizontal rows, leaving more room for their tracks.
inline int standing_inset() { return ui::px(ui::large() ? 10 : 6); }
inline int standing_text_y() { return ui::px(ui::large() ? 10 : 4); }
inline int standing_head(const lv_font_t *font) { return standing_text_y() + 2 * lv_font_get_line_height(font) + ui::px(8); }
// The two standing layouts share the same dimensions, including translated headings, with setup().
inline StandingWhite standing_fit(int width, int room, const lv_font_t *font, bool rgb) {
  const bool large = ui::large();
  const int margin = ui::px(large ? 20 : 12), inset = standing_inset();
  const int head = standing_head(font);
  int words = 0;
  for (const char *word : {screen_text::tr(screen_text::txt::light_brightness),
                           rgb ? screen_text::tr(screen_text::txt::light_hue) : screen_text::tr(screen_text::txt::light_color_temperature),
                           rgb ? screen_text::tr(screen_text::txt::light_saturation) : screen_text::tr(screen_text::txt::light_waiting),
                           rgb ? "360°" : "15000 K", "100%"})
    words = std::max(words, word_width(word, font));
  return standing_columns(width - 2 * margin, room, mode_gap(), inset, head, ui::touch_min(), words, rgb ? 3 : 2);
}
inline int preset_pitch(const lv_font_t *font) {
  return standing_preset_pitch(ui::px(ui::large() ? 14 : 5), lv_font_get_line_height(font),
                               ui::px(ui::large() ? 8 : 4), ui::touch_min(), mode_gap());
}
inline int standing_room(int room, const lv_font_t *font) { return room - extra * preset_pitch(font); }
inline int compact_inset() { return ui::px(ui::large() ? 6 : 3); }
inline CompactRows compact_fit(int width, int room, const lv_font_t *font, bool rgb) {
  const int margin = ui::px(ui::large() ? 20 : 12);
  int words = 0;
  for (const char *word : {screen_text::tr(screen_text::txt::light_brightness),
                           rgb ? screen_text::tr(screen_text::txt::light_hue) : screen_text::tr(screen_text::txt::light_color_temperature),
                           rgb ? screen_text::tr(screen_text::txt::light_saturation) : screen_text::tr(screen_text::txt::light_waiting),
                           rgb ? "360°" : "15000 K", "100%"})
    words = std::max(words, word_width(word, font));
  return compact_rows(width - 2 * margin, room, mode_gap(), compact_inset(), ui::touch_min(),
                      lv_font_get_line_height(font), words, rgb ? 3 : 2);
}
inline bool mode_tabs_fit(int width, int height, const lv_font_t *font) {
  // Paper keeps its named keys; lit glass can reserve the preset row before testing both views.
  if (screen_motion::still()) return false;
  const int margin = ui::px(ui::large() ? 20 : 12);
  const int tab_width = (width - 2 * margin - mode_gap()) / 2;
  const int words = std::max(word_width(screen_text::tr(screen_text::txt::light_white), font),
                             word_width(screen_text::tr(screen_text::txt::light_color), font));
  if (tab_width < std::max(ui::touch_min(), words + 2 * ui::px(8))) return false;
  const int room = height - content_top() - mode_space() - ui::px(ui::large() ? 18 : 8);
  const int available = standing_room(room, font);
  const auto fits = [&](bool rgb) { return standing_fit(width, available, font, rgb).fits() || compact_fit(width, available, font, rgb).fits(); };
  return fits(false) && fits(true);
}
inline int row_x = 0, row_w = 0, row_h = 0, row_inset = 0, row_text_y = 0;
inline int compact_bottom = 0;
// A row's own white card, as each of the three has one (a change of look builds the card again).
inline lv_obj_t *row_card(lv_obj_t *parent, int x, int y, int w, int h) {
  auto *box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_remove_flag(box, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_pos(box, x, y); lv_obj_set_size(box, w, h);
  lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(box, ui::px(ui::large() ? 18 : 10), 0);
  lv_obj_set_style_border_width(box, 1, 0);
  lv_obj_set_style_bg_color(box, theme::color(theme::CARD), 0);
  lv_obj_set_style_border_color(box, theme::color(theme::LINE), 0);
  return box;
}
// The picker's own spectrum: the colours a light can take, not a look, so they stay the same in dark.
constexpr uint32_t WARM = tile_controls::LAMP_WARM, COOL = tile_controls::LAMP_COOL;
inline constexpr uint32_t RAINBOW[] = {0xFF0000, 0xFFFF00, 0x00FF00, 0x00FFFF, 0x0000FF, 0xFF00FF, 0xFF0000};
// Temperature knob colour: the same warm-to-cool blend as the track under it.
inline lv_color_t kelvin_color(int value, int low, int high) {
  return lv_color_hex(tile_controls::lamp_kelvin_color(value, low, high));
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
  const int value = row.index == 0 ? light_choices::HUES[n] : light_choices::shade_kelvin(n, shown.minimum, shown.maximum);
  if (row.index == 1) lv_label_set_text_fmt(row.value, "%d K", value);
  if (!demo && commits[row.index]) commits[row.index](value);
}
inline void paint_standing_marker(Row &row, int value) {
  if (!row.marker) return;
  if (row.index == 1 && !shown.temperature_ready()) {
    lv_obj_add_flag(row.marker, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_remove_flag(row.marker, LV_OBJ_FLAG_HIDDEN);
  const int low = lv_slider_get_min_value(row.slider), high = lv_slider_get_max_value(row.slider);
  const int pos = row.marker_head + standing_marker_top(row.marker_height, row.marker_diameter, 2,
      row.vertical ? value : high - clamp(value, low, high) + low, low, high);
  if (row.vertical) lv_obj_set_y(row.marker, pos);
  else lv_obj_set_x(row.marker, pos);
}
inline void level_colours(Row &row, uint32_t accent) {
  const bool still = screen_motion::still();
  const bool outline = !still && !row.off && tile_controls::detail_lamp_outline(accent);
  lv_obj_set_style_bg_color(row.slider, lv_color_hex(accent), LV_PART_INDICATOR);
  const auto track = still ? tile_controls::lamp_track(accent) : tile_controls::detail_lamp_track(accent);
  lv_obj_set_style_bg_color(row.slider, row.off ? theme::color(theme::TRACK) : lv_color_hex(track), LV_PART_MAIN);
  if (!still) {
    lv_obj_set_style_outline_width(row.slider, outline ? 1 : 0, LV_PART_MAIN);
    lv_obj_set_style_outline_color(row.slider, theme::color(theme::MUTED), LV_PART_MAIN);
    lv_obj_set_style_outline_opa(row.slider, LV_OPA_COVER, LV_PART_MAIN);
  }
}
inline void preview(Row &row) {
  if (!row.slider) return;
  int value = lv_slider_get_value(row.slider);
  if (row.index == 0) {
    lv_label_set_text_fmt(row.value, "%d°", value);
    if (!row.vertical) lv_obj_set_style_bg_color(row.slider, lv_color_hsv_to_rgb(clamp(value, 0, 360) % 360, 100, 100), LV_PART_KNOB);
  } else if (row.index == 3) {
    lv_label_set_text(row.value, screen_text::percent(value).c_str());
  } else if (row.index == 1) {
    lv_label_set_text_fmt(row.value, "%d K", value);
    if (row.vertical) {
      if (!shown.temperature_ready()) lv_label_set_text(row.value, screen_text::tr(screen_text::txt::light_waiting));
    } else lv_obj_set_style_bg_color(row.slider, kelvin_color(value, lv_slider_get_min_value(row.slider), lv_slider_get_max_value(row.slider)), LV_PART_KNOB);
  } else {
    // The range reaches below 1 only to draw the short stub that holds the handle at 1 %.
    if (value < 1) { lv_slider_set_value(row.slider, 1, LV_ANIM_OFF); value = 1; }
    // An off light shows only the track, as in Home Assistant, until the slider moves.
    lv_obj_set_style_bg_opa(row.slider, row.off ? LV_OPA_TRANSP : LV_OPA_COVER, LV_PART_INDICATOR);
    if (!row.vertical && !compact_bottom) lv_obj_set_style_bg_opa(row.slider, row.off ? LV_OPA_TRANSP : LV_OPA_COVER, LV_PART_KNOB);
    // The picker shows the exact active colour; the track remains distinguishable from a near-white fill.
    level_colours(row, shown.accent);
    if (row.off) lv_label_set_text(row.value, screen_text::tr(screen_text::txt::ha_off));
    else lv_label_set_text(row.value, screen_text::percent(value).c_str());
  }
  paint_standing_marker(row, value);
}
// Keep the spectrum and the level's accent together during a local drag, without changing the model.
// A state paint restores the actual lamp accent. The view selector alone never previews a new colour.
inline void preview_level_accent(uint32_t accent) {
  auto &level = rows[2];
  if (!level.slider || level.off) return;
  level_colours(level, accent);
}
inline void preview_rgb(bool dragging) {
  auto &hue = rows[0], &sat = rows[3];
  if (!hue.slider) return;
  const int h = lv_slider_get_value(hue.slider) % 360;
  const int s = sat.slider ? lv_slider_get_value(sat.slider) : shown.saturation;
  if (sat.spectrum) {
    if (sat.vertical) lv_obj_set_style_bg_color(sat.spectrum, lv_color_hsv_to_rgb(h, 100, 100), 0);
    else lv_obj_set_style_bg_grad_color(sat.spectrum, lv_color_hsv_to_rgb(h, 100, 100), 0);
  }
  if (dragging) preview_level_accent(tile_controls::detail_lamp_color(h, s));
}
inline void preview_white() {
  if (!rows[1].slider || !shown.temperature_ready()) return;
  preview_level_accent(tile_controls::lamp_kelvin_color(lv_slider_get_value(rows[1].slider), shown.minimum, shown.maximum));
}
inline void paint(const Values &v, bool fresh_card);
inline void event(lv_event_t *e) {
  auto &row = *static_cast<Row *>(lv_event_get_user_data(e));
  auto code = lv_event_get_code(e);
  if (code == LV_EVENT_VALUE_CHANGED) {
    // On release LVGL sets the value once more from the last touch point; say so when that throws
    // a dragged slider to one of its ends, so a stray touch sample shows up in the log.
    auto *indev = lv_indev_active();
    const int value = lv_slider_get_value(row.slider);
    if (!indev || lv_indev_get_state(indev) != LV_INDEV_STATE_RELEASED) row.held = value;
    else if (row.dirty && screen_input::release_jump(row.held, value, lv_slider_get_min_value(row.slider), lv_slider_get_max_value(row.slider))) {
      static const char *const names[] = {"Color", "Color temperature", "Brightness", "Saturation"};
      lv_point_t point;
      lv_indev_get_point(indev, &point);
      ESP_LOGW("slider", "%s slider jumped on release: %d -> %d (touch x=%d y=%d)", names[row.index], row.held, value, (int) point.x, (int) point.y);
    }
    row.dirty = true; row.off = false; preview(row);
    if (row.index == 0 || row.index == 3) preview_rgb(true);
    else if (row.index == 1) preview_white();
  }
  if (code == LV_EVENT_PRESS_LOST) {
    row.dirty = false;
    if (rows[3].slider || row.index != 2) paint(shown, true);
  }
  if (code == LV_EVENT_RELEASED && row.dirty) {
    row.dirty = false;
    // A finger let go within the edge band of the glass meant the slider's end (screen_input::edge_snap).
    if (auto *indev = lv_indev_active()) {
      lv_point_t p;
      lv_indev_get_point(indev, &p);
      lv_area_t a;
      lv_obj_get_coords(row.slider, &a);
      const int screen = row.vertical ? lv_display_get_vertical_resolution(lv_obj_get_display(row.slider))
                                      : lv_display_get_horizontal_resolution(lv_obj_get_display(row.slider));
      const int point = row.vertical ? p.y : p.x;
      const int edge = screen_input::edge_snap(point, row.vertical ? a.y1 : a.x1, row.vertical ? a.y2 : a.x2,
                                                screen, screen_input::edge_snap_band);
      // On a standing slider the upper edge is its maximum, the lower edge its minimum.
      const int end_of_track = row.vertical ? standing_end(point, a.y1, a.y2) : 0;
      const int snap = end_of_track ? end_of_track : (row.vertical ? -edge : edge);
      if (snap) {
        const int end = snap > 0 ? lv_slider_get_max_value(row.slider) : lv_slider_get_min_value(row.slider);
        if (edge) ESP_LOGI("slider", "Let go %d px from the %s edge: slider %d -> %d", edge > 0 ? screen - 1 - point : point,
                 row.vertical ? (edge > 0 ? "bottom" : "top") : (edge > 0 ? "right" : "left"), (int) lv_slider_get_value(row.slider), end);
        lv_slider_set_value(row.slider, end, LV_ANIM_OFF);
        preview(row);
        if (row.index == 0 || row.index == 3) preview_rgb(true);
        else if (row.index == 1) preview_white();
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
inline lv_obj_t *plain(lv_obj_t *parent, int x, int y, int w, int h) {
  auto *obj = lv_obj_create(parent);
  lv_obj_remove_style_all(obj);
  lv_obj_remove_flag(obj, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_pos(obj, x, y); lv_obj_set_size(obj, w, h);
  return obj;
}
inline lv_obj_t *round_end(lv_obj_t *parent, int x, int y, int size, uint32_t color) {
  auto *end = plain(parent, x, y, size, size);
  lv_obj_set_style_radius(end, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(end, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(end, lv_color_hex(color), 0);
  return end;
}
// A capsule made of two round ends and six native gradient rectangles, as on the older horizontal
// picker. Its parent is transparent: no child clipping or offscreen layer, even on a CYD.
// The hue runs between the centres of the red ends; the slider and its ring keep their full travel.
inline void hue_spectrum(lv_obj_t *spectrum, int w, int h, bool vertical) {
  const int diameter = vertical ? w : h, length = vertical ? h : w;
  const int radius = diameter / 2, span = length - diameter;
  round_end(spectrum, 0, 0, diameter, RAINBOW[0]);
  round_end(spectrum, vertical ? 0 : span, vertical ? span : 0, diameter, RAINBOW[6]);
  for (int n = 0; n < 6; ++n) {
    const int start = n * span / 6, end = (n + 1) * span / 6;
    if (end <= start) continue;
    auto *stripe = plain(spectrum, vertical ? 0 : radius + start, vertical ? radius + start : 0,
                         vertical ? w : end - start, vertical ? end - start : h);
    lv_obj_set_style_bg_opa(stripe, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(stripe, lv_color_hex(RAINBOW[vertical ? 6 - n : n]), 0);
    lv_obj_set_style_bg_grad_color(stripe, lv_color_hex(RAINBOW[vertical ? 5 - n : n + 1]), 0);
    lv_obj_set_style_bg_grad_dir(stripe, vertical ? LV_GRAD_DIR_VER : LV_GRAD_DIR_HOR, 0);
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
  if (row.marker) lv_obj_set_style_border_color(row.marker, theme::color(theme::KNOB), 0);
  if (row.index < 2 && !row.vertical) lv_obj_set_style_border_color(row.slider, theme::color(theme::KNOB), LV_PART_KNOB);
  else lv_obj_set_style_bg_color(row.slider, theme::color(theme::KNOB), LV_PART_KNOB);
}
// Standing white or RGB cards: the same callbacks and paint path as the horizontal rows. Presets keep their own room.
inline void setup_standing(lv_obj_t *parent, const lv_font_t *font, const char *const *names,
                           const StandingWhite &g, int margin, int inset, int text_y, int head, bool rgb) {
  const int line = lv_font_get_line_height(font), w = g.track_width, h = g.track_height;
  const unsigned white_indices[] = {1, 2}, rgb_indices[] = {0, 3, 2};
  const unsigned *indices = rgb ? rgb_indices : white_indices;
  for (unsigned n = 0; n < (rgb ? 3u : 2u); ++n) {
    const unsigned i = indices[n];
    auto &row = rows[i]; row.index = i; row.vertical = true; row.h = g.height;
    row.box = row_card(parent, margin + n * (g.column + row_gap), top, g.column, g.height);
    lv_obj_set_style_text_font(row.box, font, 0);
    const int inner = g.column - 2;
    auto *name = lv_label_create(row.box); lv_label_set_text(name, names[i]);
    lv_obj_set_width(name, inner - 2 * inset); lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(name, inset, text_y);
    row.value = lv_label_create(row.box);
    lv_obj_set_width(row.value, inner - 2 * inset); lv_obj_set_style_text_align(row.value, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(row.value, inset, text_y + line + ui::px(4));
    const int x = (inner - w) / 2;
    if (i != 2) {
      auto *spectrum = row.spectrum = plain(row.box, x, head, w, h);
      if (i == 0) {
        hue_spectrum(spectrum, w, h, true);
      } else {
        lv_obj_set_style_radius(spectrum, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(spectrum, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(spectrum, i == 1 ? lv_color_hex(COOL) : lv_color_hsv_to_rgb(0, 100, 100), 0);
        lv_obj_set_style_bg_grad_color(spectrum, i == 1 ? lv_color_hex(WARM) : lv_color_white(), 0);
        lv_obj_set_style_bg_grad_dir(spectrum, LV_GRAD_DIR_VER, 0);
      }
    }
    row.slider = lv_slider_create(row.box);
    lv_obj_remove_style_all(row.slider);
    lv_obj_remove_flag(row.slider, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_set_pos(row.slider, x, head); lv_obj_set_size(row.slider, w, h);
    lv_slider_set_orientation(row.slider, LV_SLIDER_ORIENTATION_VERTICAL);
    // Keep the native knob geometry for touch handling; gradient tracks draw their own ring.
    lv_obj_set_style_bg_opa(row.slider, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_radius(row.slider, 2, LV_PART_KNOB);
    const int handle = std::max(3, ui::px(5));
    lv_obj_set_style_pad_left(row.slider, -(w / 6), LV_PART_KNOB);
    lv_obj_set_style_pad_right(row.slider, -(w / 6), LV_PART_KNOB);
    const int half = w / 2;
    if (i != 2) {
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_TRANSP, LV_PART_MAIN);
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_TRANSP, LV_PART_INDICATOR);
      lv_obj_set_style_pad_top(row.slider, handle / 2 - half, LV_PART_KNOB);
      lv_obj_set_style_pad_bottom(row.slider, handle - handle / 2 - (w - half), LV_PART_KNOB);
      if (i == 1) lv_slider_set_range(row.slider, 2000, 6500);  // paint replaces this before enabling a real light
      else lv_slider_set_range(row.slider, 0, i == 0 ? 360 : 100);
    } else {
      // The brightness track and fill have the same pill outline as the spectra.
      lv_obj_set_style_radius(row.slider, LV_RADIUS_CIRCLE, LV_PART_MAIN);
      lv_obj_set_style_radius(row.slider, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_COVER, LV_PART_MAIN);
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_COVER, LV_PART_INDICATOR);
      const int back = std::max(1, w / 8) + handle / 2;
      lv_obj_set_style_pad_top(row.slider, handle / 2 - back - half, LV_PART_KNOB);
      lv_obj_set_style_pad_bottom(row.slider, back + handle / 2 - (w - half), LV_PART_KNOB);
      const int stub = std::max(w / 3, 2 * std::max(1, w / 8) + handle);
      lv_slider_set_range(row.slider, 1 - 99 * stub / (h - stub), 100);
    }
    // Brightness is already indicated by its fill; only gradient tracks need a ring.
    if (i != 2) {
      // A separate non-clickable ring keeps its full shape even at either end of the pill.
      // At 58% of track width, the ring remains legible; the selected colour shows through it.
      // No extra masked layer, and no change to the slider's range, input geometry or callbacks.
      row.marker_diameter = standing_marker_diameter(w);
      row.marker_head = head; row.marker_height = h;
      row.marker = plain(row.box, x + (w - row.marker_diameter) / 2, head, row.marker_diameter, row.marker_diameter);
      lv_obj_set_style_radius(row.marker, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_opa(row.marker, LV_OPA_TRANSP, 0);
      lv_obj_set_style_border_width(row.marker, std::max(2, row.marker_diameter / 12), 0);
      lv_obj_set_style_border_opa(row.marker, LV_OPA_COVER, 0);
      lv_obj_set_style_border_color(row.marker, theme::color(theme::KNOB), 0);
      lv_obj_set_style_outline_width(row.marker, 1, 0);
      lv_obj_set_style_outline_color(row.marker, lv_color_black(), 0);
      lv_obj_set_style_outline_opa(row.marker, LV_OPA_60, 0);
    }
    lv_obj_add_event_cb(row.slider, event, LV_EVENT_ALL, &row);
    colours(row);
  }
}
// A short glass gets labels beside the tracks rather than above them. This is only used
// if the standing layout cannot fit. All four controls keep the same wish and state paths.
inline void setup_compact(lv_obj_t *parent, const lv_font_t *font, const char *const *names,
                          const CompactRows &g, int margin, int width, bool rgb) {
  const int inset = compact_inset(), line = lv_font_get_line_height(font), w = g.track_width, h = g.track_height;
  const unsigned white_indices[] = {1, 2}, rgb_indices[] = {0, 3, 2};
  const unsigned *indices = rgb ? rgb_indices : white_indices;
  const int count = rgb ? 3 : 2, inner = width - 2, x = inner - inset - w;
  const int y = (g.row_height - 2 - h) / 2;
  for (int n = 0; n < count; ++n) {
    const unsigned i = indices[n];
    auto &row = rows[i]; row.index = i; row.h = g.row_height;
    row.box = row_card(parent, margin, top + n * (g.row_height + row_gap), width, g.row_height);
    lv_obj_set_style_text_font(row.box, font, 0);
    auto *name = lv_label_create(row.box); lv_label_set_text(name, names[i]);
    lv_obj_set_pos(name, inset, (g.row_height - 2 - 2 * line) / 2);
    row.value = lv_label_create(row.box);
    lv_obj_set_pos(row.value, inset, (g.row_height - 2) / 2);
    if (i != 2) {
      auto *spectrum = row.spectrum = plain(row.box, x, y, w, h);
      if (i == 0) {
        hue_spectrum(spectrum, w, h, false);
      } else {
        lv_obj_set_style_radius(spectrum, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(spectrum, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(spectrum, i == 1 ? lv_color_hex(WARM) : lv_color_white(), 0);
        lv_obj_set_style_bg_grad_color(spectrum, i == 1 ? lv_color_hex(COOL) : lv_color_hsv_to_rgb(0, 100, 100), 0);
        lv_obj_set_style_bg_grad_dir(spectrum, LV_GRAD_DIR_HOR, 0);
      }
    }
    row.slider = lv_slider_create(row.box);
    lv_obj_remove_style_all(row.slider);
    lv_obj_remove_flag(row.slider, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
    lv_obj_set_pos(row.slider, x, y); lv_obj_set_size(row.slider, w, h);
    lv_obj_set_ext_click_area(row.slider, std::max(0, (ui::touch_min() - h + 1) / 2));
    lv_slider_set_orientation(row.slider, LV_SLIDER_ORIENTATION_HORIZONTAL);
    lv_obj_set_style_bg_opa(row.slider, LV_OPA_TRANSP, LV_PART_KNOB);
    if (i != 2) {
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_TRANSP, LV_PART_MAIN);
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_TRANSP, LV_PART_INDICATOR);
      lv_slider_set_range(row.slider, i == 1 ? 2000 : 0, i == 1 ? 6500 : i == 0 ? 360 : 100);
      row.marker_diameter = standing_marker_diameter(h);
      row.marker_head = x; row.marker_height = w;
      row.marker = plain(row.box, x, y + (h - row.marker_diameter) / 2, row.marker_diameter, row.marker_diameter);
      lv_obj_set_style_radius(row.marker, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_opa(row.marker, LV_OPA_TRANSP, 0);
      lv_obj_set_style_border_width(row.marker, std::max(2, row.marker_diameter / 12), 0);
      lv_obj_set_style_border_opa(row.marker, LV_OPA_COVER, 0);
      lv_obj_set_style_outline_width(row.marker, 1, 0);
      lv_obj_set_style_outline_color(row.marker, lv_color_black(), 0);
      lv_obj_set_style_outline_opa(row.marker, LV_OPA_60, 0);
    } else {
      lv_obj_set_style_radius(row.slider, LV_RADIUS_CIRCLE, LV_PART_MAIN);
      lv_obj_set_style_radius(row.slider, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_COVER, LV_PART_MAIN);
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_COVER, LV_PART_INDICATOR);
      const int stub = std::max(1, h / 3);
      lv_slider_set_range(row.slider, 1 - 99 * stub / (w - stub), 100);
    }
    lv_obj_add_event_cb(row.slider, event, LV_EVENT_ALL, &row);
    colours(row);
  }
  compact_bottom = top + count * (g.row_height + row_gap);
}
// Three white cards like the tiles: an icon, the name and the value, then a pill-shaped track.
// Colour and temperature are gradient pills with a round knob in the chosen colour; brightness
// is filled like the tile sliders, without an additional marker.
//
// `width` is the card's room, not the glass: a hue slider is dragged, so it keeps a hand's width like every
// other control (overlay_card::content_width). The board profile gives this the card it centred on the glass;
// before firmware 0.2.82 it got the whole screen and a ten-inch panel drew three sliders twenty-one
// centimetres wide across the top with two thirds of the glass empty under them.
inline void setup(lv_obj_t *parent, const lv_font_t *font, int width, int height, const Values &v, const lv_font_t *icon_font = nullptr, int reserved_top = 0) {
  // The look decides the class, never the glass: a wide panel draws the same rows, only at its own density.
  const bool large = ui::large();
  compact_bottom = 0;
  top = content_top() + reserved_top;
  // The three rows share the room under the title. A row wants the look's pitch, keeps at least a finger and
  // its words, and the three together never take more than what is left, so the card fits any glass it lands
  // on (a 800 x 480 panel at 217 dpi asked for 122 x 1.28 = 156 px a row and ran off the bottom). Three rows
  // are two pitches and one card: the last row needs no gap under it, which is why the gap counts once more.
  const int wanted = ui::px(large ? 122 : 60), gap = ui::px(large ? 12 : 5);
  const int least = ui::touch_min() + lv_font_get_line_height(font) + ui::px(12);
  const int room = height - top - ui::px(large ? 18 : 8);
  spacing = std::max(least, std::min(wanted, (room + gap) / (3 + extra)));
  row_gap = gap; glass_h = height;
  int margin = ui::px(large ? 20 : 12), w = width - 2 * margin, card_h = spacing - gap;
  int inset = ui::px(large ? 18 : 10), text_y = ui::px(large ? 14 : 5), track_h = ui::px(large ? 32 : 18);
  row_x = margin; row_w = w; row_h = card_h; row_inset = inset; row_text_y = text_y;
  int track_x = inset, track_w = w - 2 * inset, track_y = card_h - inset + (ui::px(large ? 2 : 3)) - track_h;
  // A still glass: keys with names for the colour and the white shade, a level thick enough for a key at each end,
  // and so each row as high as what it holds. What the glass lacks in height the keys give up, down to their words.
  const bool still = screen_motion::still();
  const int line_h = lv_font_get_line_height(font), head = text_y + line_h + ui::px(large ? 8 : 4), under = inset;
  const int key_gap = std::max(4, ui::px(large ? 8 : 4)), key_pad = ui::px(large ? 14 : 8);
  int key_h = std::max(ui::mm(6), line_h + ui::px(14)), level_h = ui::mm(6);
  light_choices::Grid grids[2];
  if (still) {
    for (unsigned i = 0; i < 2; ++i) {
      const int count = i == 0 ? light_choices::COLOURS : light_choices::SHADES;
      int widest = 0;
      for (int n = 0; n < count; ++n) {
        lv_point_t size;
        lv_text_get_size(&size, screen_text::tr((i == 0 ? screen_text::txt::light_color_red : screen_text::txt::light_shade_warm) + n), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        widest = std::max(widest, static_cast<int>(size.x));
      }
      grids[i] = light_choices::grid(count, track_w, widest + 2 * key_pad, key_gap);
    }
    const auto all = [&]() {
      int sum = 3 * (head + under) + 2 * gap + level_h;
      for (const auto &g : grids) sum += g.rows * key_h + (g.rows - 1) * key_gap;
      return sum;
    };
    if (all() > room - extra * spacing) {
      key_h = line_h + ui::px(6);
      level_h = ui::mm(5);
    }
  }
  // A row squeezed by a short screen keeps its words: the track moves right under them and gets thinner,
  // never thinner than something a finger can still drag.
  const int lowest = text_y + lv_font_get_line_height(font) + ui::px(large ? 6 : 3), foot = ui::px(large ? 8 : 4);
  if (track_y < lowest) {
    track_h = std::max(ui::px(large ? 18 : 10), card_h - lowest - foot);
    track_y = card_h - track_h - foot;
  }
  const int radius = track_h / 2;
  const char *names[] = {screen_text::tr(screen_text::txt::light_color), screen_text::tr(screen_text::txt::light_color_temperature), screen_text::tr(screen_text::txt::light_brightness), screen_text::tr(screen_text::txt::light_saturation)};
  const char *icons[] = {"\U000F03D8", "\U000F050F", "\U000F0335"};
  if (!still && v.color != v.temperature) {
    const bool rgb = v.color;
    const auto g = standing_fit(width, standing_room(room, font), font, rgb);
    if (g.fits()) {
      // place() returns the bottom of the standing cards plus the gap; the preset module
      // draws its row there, using row_h rather than the height of a vertical control.
      if (extra) row_h = preset_pitch(font) - row_gap;
      const char *rgb_names[] = {screen_text::tr(screen_text::txt::light_hue), names[1], names[2], names[3]};
      setup_standing(parent, font, rgb ? rgb_names : names, g, margin, standing_inset(), standing_text_y(), standing_head(font), rgb);
      return;
    }
    const auto compact = compact_fit(width, standing_room(room, font), font, rgb);
    if (compact.fits()) {
      if (extra) row_h = preset_pitch(font) - row_gap;
      const char *rgb_names[] = {screen_text::tr(screen_text::txt::light_hue), names[1], names[2], names[3]};
      setup_compact(parent, font, rgb ? rgb_names : names, compact, margin, w, rgb);
      return;
    }
  }
  for (unsigned i = 0; i < 3; ++i) {
    auto &row = rows[i]; row.index = i;
    row.h = !still ? card_h : head + under + (i < 2 ? grids[i].rows * key_h + (grids[i].rows - 1) * key_gap : level_h);
    row.box = plain(parent, margin, top + i * spacing, w, row.h);
    lv_obj_set_style_bg_opa(row.box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(row.box, ui::px(large ? 18 : 10), 0);
    lv_obj_set_style_border_width(row.box, 1, 0);
    lv_obj_set_style_text_font(row.box, font, 0);
    int text_x = inset;
    if (icon_font) {
      auto *icon = row.icon = lv_label_create(row.box); lv_label_set_text(icon, icons[i]);
      lv_obj_set_style_text_font(icon, icon_font, 0);
      int icon_h = lv_font_get_line_height(icon_font), text_h = lv_font_get_line_height(font);
      lv_obj_set_pos(icon, inset - (ui::px(large ? 2 : 1)), text_y + (text_h - icon_h) / 2);
      text_x += icon_h + (ui::px(large ? 6 : 4));
    }
    auto *label = lv_label_create(row.box); lv_label_set_text(label, names[i]);
    lv_obj_set_pos(label, text_x, text_y);
    row.value = lv_label_create(row.box); lv_obj_align(row.value, LV_ALIGN_TOP_RIGHT, -inset, text_y);
    if (still && i < 2) {
      // The names, as many beside each other as the row has room for, each a key.
      const auto &g = grids[i];
      row.count = i == 0 ? light_choices::COLOURS : light_choices::SHADES;
      const int key_w = (track_w - (g.columns - 1) * key_gap) / g.columns;
      for (int n = 0; n < row.count; ++n) {
        auto *key = row.keys[n] = plain(row.box, track_x + (n % g.columns) * (key_w + key_gap), head + (n / g.columns) * (key_h + key_gap), key_w, key_h);
        lv_obj_add_flag(key, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_opa(key, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(key, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_user_data(key, reinterpret_cast<void *>(static_cast<intptr_t>(n)));
        auto *word = lv_label_create(key);
        lv_label_set_text(word, screen_text::tr((i == 0 ? screen_text::txt::light_color_red : screen_text::txt::light_shade_warm) + n));
        lv_obj_center(word);
        lv_obj_add_event_cb(key, choice_tapped, LV_EVENT_SHORT_CLICKED, &row);
      }
      colours(row);
      choose(row, -1);
      continue;
    }
    if (still) {
      // The brightness: its track as thick as a key, right under its words (still_glass_lvgl.h draws the level).
      track_h = level_h;
      track_y = head;
    }
    row.slider = lv_slider_create(row.box);
    lv_obj_remove_style_all(row.slider);
    lv_obj_remove_flag(row.slider, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_ext_click_area(row.slider, ui::px(large ? 12 : 8));
    if (i < 2) {
      // The knob travels between the centres of the two round ends.
      round_end(row.box, track_x, track_y, track_h, i == 0 ? RAINBOW[0] : WARM);
      round_end(row.box, track_x + track_w - track_h, track_y, track_h, i == 0 ? RAINBOW[6] : COOL);
      unsigned segments = i == 0 ? 6 : 1;
      int span = track_w - track_h;
      for (unsigned n = 0; n < segments; ++n) {
        int start = n * span / segments, end = (n + 1) * span / segments;
        auto *stripe = plain(row.box, track_x + radius + start, track_y, end - start, track_h);
        lv_obj_set_style_bg_opa(stripe, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(stripe, lv_color_hex(i == 0 ? RAINBOW[n] : WARM), 0);
        lv_obj_set_style_bg_grad_color(stripe, lv_color_hex(i == 0 ? RAINBOW[n + 1] : COOL), 0);
        lv_obj_set_style_bg_grad_dir(stripe, LV_GRAD_DIR_HOR, 0);
      }
      lv_obj_move_foreground(row.slider);
      lv_obj_set_pos(row.slider, track_x + radius, track_y); lv_obj_set_size(row.slider, span, track_h);
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_TRANSP, LV_PART_MAIN);
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_TRANSP, LV_PART_INDICATOR);
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_COVER, LV_PART_KNOB);
      lv_obj_set_style_radius(row.slider, LV_RADIUS_CIRCLE, LV_PART_KNOB);
      lv_obj_set_style_pad_all(row.slider, ui::px(large ? 4 : 3), LV_PART_KNOB);
      lv_obj_set_style_border_width(row.slider, ui::px(large ? 4 : 3), LV_PART_KNOB);
      lv_obj_set_style_outline_width(row.slider, 1, LV_PART_KNOB);
      // A faint dark edge that lifts the white ring off a pale end of the track.
      lv_obj_set_style_outline_color(row.slider, lv_color_black(), LV_PART_KNOB);
      lv_obj_set_style_outline_opa(row.slider, LV_OPA_20, LV_PART_KNOB);
      lv_slider_set_range(row.slider, i == 0 ? 0 : 2000, i == 0 ? 360 : 6500);
    } else {
      // Corners, handle and shortest fill as in Home Assistant's 42 px control slider. The fill keeps
      // the track's radius: a smaller one makes LVGL draw the fill into its own full-size buffer on
      // every redraw (20 KB on the CYD) and clip it to the track.
      lv_obj_set_pos(row.slider, track_x, track_y); lv_obj_set_size(row.slider, track_w, track_h);
      int corner = track_h * 12 / 42;
      lv_obj_set_style_radius(row.slider, corner, LV_PART_MAIN);
      lv_obj_set_style_radius(row.slider, corner, LV_PART_INDICATOR);
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_COVER, LV_PART_MAIN);
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_COVER, LV_PART_INDICATOR);
      // Its fill and its track take the lamp's colour as the light is painted (preview), not here.
      // White handle inside the end of the fill, as on the tiles (runtime_tiles::slider_handle).
      int handle = ui::px(large ? 4 : 3), back = std::max(1, track_h / 8) + handle / 2, half = track_h >> 1;
      lv_obj_set_style_bg_opa(row.slider, LV_OPA_COVER, LV_PART_KNOB);
      lv_obj_set_style_radius(row.slider, 2, LV_PART_KNOB);
      lv_obj_set_style_pad_left(row.slider, back + handle / 2 - half, LV_PART_KNOB);
      lv_obj_set_style_pad_right(row.slider, handle / 2 - back - (track_h - half), LV_PART_KNOB);
      lv_obj_set_style_pad_top(row.slider, -(track_h / 4), LV_PART_KNOB);
      lv_obj_set_style_pad_bottom(row.slider, -(track_h / 4), LV_PART_KNOB);
      // 1 % still shows a stub a third of the height wide: the range starts that far below 1.
      int stub = std::max(track_h / 3, 2 * std::max(1, track_h / 8) + handle), below = track_w > stub ? 99 * stub / (track_w - stub) : 0;
      // A level has no stub to hold: it counts from nothing in whole tenths.
      lv_slider_set_range(row.slider, still ? 0 : 1 - below, 100);
    }
    lv_obj_add_event_cb(row.slider, event, LV_EVENT_ALL, &row);
    colours(row);
    preview(row);
  }
}
// The rows the light has, in the middle of the room under the title, and only when that leaves more than a finger
// over: on a CYD and a Guition three rows already fill the glass, so nothing there moves. The way every card centres
// what it draws (overlay_card::centre).
inline int place(const Values &v) {
  if (compact_bottom) return compact_bottom;
  if (rows[1].vertical) return top + rows[1].h + row_gap;
  if (rows[0].vertical) return top + rows[0].h + row_gap;
  const int showing = (v.color ? 1 : 0) + (v.temperature ? 1 : 0) + 1 + extra;
  // Each row that shows with its own height (all the same on a glass that is lit), and a gap between two.
  int block = extra * spacing - row_gap;
  for (unsigned i = 0; i < 3; ++i)
    if (i == 0 ? v.color : i == 1 ? v.temperature : true) block += rows[i].h + row_gap;
  (void) showing;
  const int over = glass_h - top - ui::px(ui::large() ? 18 : 8) - block;
  int y = over > ui::touch_min() ? top + over / 2 : top;
  for (unsigned i = 0; i < 3; ++i) {
    auto &row = rows[i];
    const bool visible = i == 0 ? v.color : i == 1 ? v.temperature : true;
    if (!visible) { lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN); continue; }
    lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN); lv_obj_set_y(row.box, y); y += row.h + row_gap;
  }
  return y;
}
// The light as it is now: each slider where the tile says, unless a finger holds it or has just let it go (its wish
// is on its way and comes back through the tile). A white shade waits for the light's range; an off light shows only
// the brightness track, as in Home Assistant.
inline void paint(const Values &v, bool fresh_card) {
  shown = v;
  const int values[4] = {clamp(v.hue, 0, 360), v.temperature_ready() ? clamp(v.kelvin, v.minimum, v.maximum) : v.kelvin,
                         clamp(v.brightness, 1, 100), clamp(v.saturation, 0, 100)};
  for (unsigned i = 0; i < 4; ++i) {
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
    preview(row); row.dirty = false;
    if (i == 1 && !v.temperature_ready()) lv_label_set_text(row.value, screen_text::tr(screen_text::txt::light_waiting));
  }
  preview_rgb(rows[0].dirty || rows[3].dirty);
  if (rows[1].dirty) preview_white();
}
// The card is gone with its page (runtime_tiles::colour_close): nothing here points into it any more.
inline void forget() {
  for (auto &row : rows) row = Row{};
  card = nullptr;
  compact_bottom = 0;
}

}
#endif
