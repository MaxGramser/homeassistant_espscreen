// A tile's panel (layout_panel, runtime_tiles.h): the direct controls at the right of a wide card or under a taller
// card's name, built once per control set and laid out on every render.
//
// Compiled on its own, as page_receiver.cpp is: on Xtensa the literal pool of one object file must stay within reach of
// all of its code (docs/RELEASING.md, "The Xtensa literal range"), and main.cpp, where every inline header lands, is at
// that edge.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/log.h"
#include "runtime_tiles.h"

namespace runtime_tiles {

// The panel as this render wants it: which control, at what sizes, in what room.
struct Panel {
  Widgets &w;
  const Tile &t;
  int content_w, content_h;
  std::string mode = tile_controls::panel_kind(t);  // which control
  bool large = ui::large();
  // A card of more than one row takes the taller card's control sizes, and so does a full card that draws its setpoint
  // and mode keys as rows (render_tall).
  bool taller = t.row_span() > 1 && (!w.full || tile_controls::climate_modes_selected(t));
  PanelMetrics m{};
  const lv_font_t *icon_font = nullptr, *text_font = nullptr;
  int fill = 0;       // the width a control fills
  int keys_room = 0;  // what a row of keys has
  int key_w = 0;      // one key of three in it
  int track = 0;      // a slider's length
  // A player's volume with its keys, as wide as each other. Its form is 1, 2 where the volume stands at the
  // card's right, 3 where there is no room for it and the keys are alone, or 4 and 5 where it is - and +, over the keys
  // or at their right.
  int pair_w = 0;
  uint8_t pair_form = 0;
  int knob_pad = 0;
  int width = 0, height = 0;  // what the control takes, once it is laid out; no width: there is none

  bool over_card() const { return w.full || taller; }  // under the name, over the card's width; else beside the name
  bool presets() const { return mode == "presets" || mode == "brightness_presets"; }
  bool steps() const { return mode == "setpoint" || mode == "stepper" || mode == "volume_stepper"; }
};

// On large glass the keys grow with the card, as render_tall's (ui::grown_key, the same room and width).
static void size_for_taller(Panel &p) {
  const Tile &t = p.t;
  p.m.key_h = kit::chip();
  p.m.key_w = p.m.key_h;
  p.m.key_h = ui::grown_key(p.m.key_h, p.content_h, std::min(p.content_w, ui::control_max_width()), true);
  p.m.key_w = p.m.key_h;
  if (t.domain() == Domain::MEDIA_PLAYER) {
    p.m.key_h = media_tall_key(p.m.key_h, p.content_h);
    p.m.key_w = p.m.key_h;
  }
  p.m.pill_w = std::min(p.content_w, ui::control_max_width());
  p.m.pill_key = p.m.key_h;
  p.m.slider_h = p.m.key_h;
  p.m.toggle_h = p.m.key_h;
  p.m.ext = 0;
  if (p.mode == "toggle") p.m.toggle_w = tall_tile::toggle(p.content_w, p.m.toggle_h).w;
  p.m.slider_w = std::max(ui::touch_min(), p.m.pill_w - p.m.key_h - p.m.gap);
}

// A card of one row on large glass: its keys, pill and slider grow with the card (ui::grown_key); a switch keeps its
// size, which decides whether the panel fits at all (runtime_tiles with_panel).
static void size_for_row(Panel &p) {
  Widgets &w = p.w;
  const int was = p.m.key_h, now = ui::grown_key(was, p.content_h, rest_content_width(w), false);
  if (now != was) {
    auto grow = [&](int v) { return v * now / was; };
    p.m.key_w = grow(p.m.key_w);
    p.m.pill_key = grow(p.m.pill_key);
    p.m.slider_h = grow(p.m.slider_h);
    p.m.radius = grow(p.m.radius);
    p.m.key_h = now;
  }
}

// A full card's sizes are the look's, but its glass can be narrower than they are (a small screen standing up): every
// width stays inside the card, and a key never below the touch minimum.
static void size_for_page(Panel &p) {
  p.m.pill_w = std::min(p.m.pill_w, p.content_w);
  p.m.slider_w = std::min(p.m.slider_w, std::max(ui::touch_min(), p.content_w - p.m.key_h - p.m.gap));
  p.m.toggle_w = std::min(p.m.toggle_w, p.content_w);
}

static Panel plan_panel(Widgets &w, const Tile &t, int content_w, int content_h, int standing) {
  Panel p{w, t, content_w, content_h};
  p.icon_font = !w.full && mini_icon_font ? mini_icon_font : w.icon_font;
  p.text_font = control_font ? control_font : w.title_font;
  // A full-page card fills the glass whatever the grid under it, so its keys follow the room the card has on the glass:
  // large keys once its content runs 56 mm along its longer side, the way the keys stand in a row. Before (firmware
  // 0.35.0) the height of one cell decided, so more rows chosen (a 10.1-inch with eight) gave the whole page the small
  // keys. Every board keeps what it had: the CYD's card (at most 51 mm) the small keys, every other the large.
  p.m = w.full ? panel_metrics_full(std::max(content_w, content_h) >= ui::mm(56)) : panel_metrics(p.large);
  if (p.taller) size_for_taller(p);
  else if (!w.full) size_for_row(p);
  if (w.full) size_for_page(p);
  // A wide card's controls fill every cell after its first (rest_content_width); a card over the whole page keeps the
  // wide sizes of panel_metrics_full, centred under it. A row of keys divides that room between three of them, and
  // never takes a key above the size the look gives it.
  p.fill = p.over_card() ? p.m.pill_w : rest_content_width(w);
  p.keys_room = w.full ? content_w : p.fill;
  p.key_w = std::min(p.m.key_w, std::max(ui::touch_min(), (p.keys_room - 2 * p.m.gap) / 3));
  // A player's volume shares that room with its mute key; every other slider takes it whole.
  if (p.mode != "volume") p.track = p.over_card() ? p.m.pill_w : p.fill;
  else p.track = p.over_card() ? p.m.slider_w : std::max(ui::touch_min(), p.fill - p.m.gap - p.m.key_h);
  // A player's volume over its playback keys (volume_playback) on a taller card: one panel, the slider a row above.
  if (p.taller && p.mode == "playback" && tile_controls::media_volume_selected(t)) {
    p.pair_form = standing > 0                           ? 2
                  : standing == VOLUME_BESIDE            ? 5
                  : standing < 0                         ? 3
                  : tile_controls::media_volume_steps(t) ? 4
                                                         : 1;
    // The two are as wide as each other, as a thermostat's number and its modes are (climate_tile.h): from edge to edge
    // over each other, or half the card each. The keys are as wide as that makes them.
    if ((p.pair_form == 1 || p.pair_form >= 4) && tile_controls::media_volume_able(t)) {
      p.key_w = p.pair_form == 5 ? volume_beside_key(content_w, p.m.gap) : (p.m.pill_w - 2 * p.m.gap) / 3;
      p.m.key_h = p.m.slider_h = std::min(p.m.key_h, p.key_w);
    }
    p.pair_w = 3 * p.key_w + 2 * p.m.gap;
  }
  p.knob_pad = p.taller ? ui::px(p.large ? 4 : 3) : 4;
  p.height = p.m.key_h;
  return p;
}

// A panel's parts are built once and laid out on every render. Where the room changed (a card resized, or a slot that
// showed a card of another width, GitHub #250), they are built again, once.
static void drop_if_resized(Panel &p) {
  Widgets &w = p.w;
  if (w.full && !p.taller) return;
  const int width = p.taller ? p.content_w : p.fill, height = p.taller ? p.content_h : 0;
  if (w.panel_layout_w != width || w.panel_layout_h != height) {
    end_panel(w);
    w.panel_mode.clear();
  }
  w.panel_layout_w = width;
  w.panel_layout_h = height;
}

// ---- What each control is made of, once

static void make_slider(Panel &p, int width) {
  p.w.control_slider = kit::slider(p.w.panel, {.at = {0, 0, width, p.m.slider_h},
                                               .reach = p.m.ext + 2,
                                               .on_move = slider_event,
                                               .user = (void *) (uintptr_t) p.w.index});
}

// The grey pill of a stepper, `width` by `height`: - and + at its ends, keys `first` and the next of the card's, and
// the number between them. Holding -/+ keeps stepping (LVGL repeats while pressed); one call goes out after the finger
// rests.
static void make_pill(Panel &p, int width, int height, unsigned first) {
  Widgets &w = p.w;
  w.pill = panel_obj(w.panel, false);
  lv_obj_set_size(w.pill, width, height);
  lv_obj_set_style_radius(w.pill, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(w.pill, LV_OPA_COVER, 0);
  for (unsigned n = 0; n < 2; ++n) {
    panel_key(w, first + n, w.pill, p.m, p.m.pill_key, height, true, true);
    panel_icon(w, first + n, p.icon_font);
    lv_label_set_text(w.key_icons[first + n], n ? tile_controls::glyph::PLUS : tile_controls::glyph::MINUS);
    lv_obj_set_pos(w.keys[first + n], n ? width - p.m.pill_key : 0, 0);
    w.key_commands[first + n] = n ? tile_controls::STEP_UP : tile_controls::STEP_DOWN;
  }
  const int line = lv_font_get_line_height(p.text_font);
  w.pill_value = lv_label_create(w.pill);
  lv_obj_remove_flag(w.pill_value, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_text_font(w.pill_value, p.text_font, 0);
  lv_obj_set_style_text_align(w.pill_value, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(w.pill_value, LV_LABEL_LONG_CLIP);
  kit::place(w.pill_value, {p.m.pill_key, (height - line) / 2, std::max(1, width - 2 * p.m.pill_key), line});
}

static void make_key_row(Panel &p) {
  Widgets &w = p.w;
  for (unsigned n = 0; n < 3; ++n) {
    panel_key(w, n, w.panel, p.m, p.key_w, p.m.key_h, false);
    panel_icon(w, n, p.icon_font);
  }
  // Standing at the card's right (form 2), the volume is one of the card's own parts (render_tall, media_standing).
  if (p.pair_form == 1) make_slider(p, p.pair_w);
  if (p.pair_form >= 4) make_pill(p, p.pair_w, p.m.slider_h, Widgets::VOLUME_KEYS);
}

// A thermostat's range (firmware 0.19.0): in the number's place the end the -/+ move, its heat or cool icon
// before the temperature, on the pill as a single temperature stands there; a tap switches it and lights it up
// while the finger is down. The third key of the panel, on the panel above the pill, so the pill's own children
// stay.
static void make_range_key(Panel &p) {
  Widgets &w = p.w;
  panel_key(w, 2, w.panel, p.m, p.m.pill_key, p.m.key_h, true);
  panel_icon(w, 2, p.icon_font);
  auto *value = lv_label_create(w.keys[2]);
  lv_obj_remove_flag(value, LV_OBJ_FLAG_CLICKABLE);
  set_color(w.keys[2], LV_STYLE_BG_COLOR, theme::color(theme::STEPPER_KEY), LV_STATE_PRESSED);
  lv_obj_add_flag(w.keys[2], LV_OBJ_FLAG_HIDDEN);
}

static void make_stepper(Panel &p) {
  make_pill(p, p.fill, p.m.key_h + 2, 0);
  if (p.t.domain() == Domain::CLIMATE) make_range_key(p);
}

static void make_track(Panel &p) {
  make_slider(p, p.track);
  if (p.mode != "volume") return;
  panel_key(p.w, 0, p.w.panel, p.m, p.m.key_h, p.m.key_h, false);
  panel_icon(p.w, 0, p.icon_font);
  p.w.key_commands[0] = tile_controls::MEDIA_MUTE;
}

static void make_toggle(Panel &p) {
  Widgets &w = p.w;
  panel_key(w, 0, w.panel, p.m, p.m.toggle_w, p.m.toggle_h, false);
  lv_obj_set_style_radius(w.keys[0], LV_RADIUS_CIRCLE, 0);
  w.knob = panel_obj(w.keys[0], false);
  lv_obj_set_size(w.knob, p.m.toggle_h - 2 * p.knob_pad, p.m.toggle_h - 2 * p.knob_pad);
  lv_obj_set_y(w.knob, p.knob_pad);
  lv_obj_set_style_radius(w.knob, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(w.knob, LV_OPA_COVER, 0);
  lv_obj_add_style(w.knob, theme::style(theme::Paint::knob), 0);
  w.key_commands[0] = tile_controls::TOGGLE;
}

static void make_run_key(Panel &p) {
  Widgets &w = p.w;
  const Tile &t = p.t;
  const char *text = tile_controls::run_label(t.domain());
  lv_point_t size;
  lv_text_get_size(&size, text, p.text_font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
  panel_key(w, 0, w.panel, p.m, std::max(p.m.key_w * 3 / 2, (int) size.x + 2 * p.m.run_pad), p.m.key_h, false);
  lv_obj_set_style_radius(w.keys[0], LV_RADIUS_CIRCLE, 0);
  panel_icon(w, 0, p.text_font);
  lv_label_set_text(w.key_icons[0], text);
  w.key_commands[0] = tile_controls::RUN;
}

static bool make_panel(Panel &p) {
  if (tile_controls::is_key_row(p.mode)) make_key_row(p);
#ifdef SD_MOD_LIGHT_PRESETS
  // The keys are made per render (preset_keys), as many as the room holds; the slider of the pair once.
  else if (p.mode == "brightness_presets") make_slider(p, p.m.pill_w);
  else if (p.mode == "presets") return true;
#endif
  // Drawn per render (draw_mode_bar): the track and a segment per mode, as many as its width holds.
  else if (p.mode == "mode") return true;
  else if (p.steps()) make_stepper(p);
  else if (tile_controls::is_slider(p.mode)) make_track(p);
  else if (p.mode == "toggle") make_toggle(p);
  else if (p.mode == "run") make_run_key(p);
  else return false;
  return true;
}

// ---- What each control shows, on every render: its keys, their icons and states, and the room it takes

static void set_checked(Widgets &w, unsigned n, bool checked) {
  if (w.key_checked[n] == (int) checked) return;
  w.key_checked[n] = checked;
  if (checked) lv_obj_add_state(w.keys[n], LV_STATE_CHECKED);
  else lv_obj_remove_state(w.keys[n], LV_STATE_CHECKED);
  if (w.key_icons[n])
    lv_obj_set_style_text_color(w.key_icons[n], checked ? theme::color(theme::ON_ACCENT) : w.panel_text, 0);
}

static void set_disabled(Widgets &w, unsigned n, bool disabled) {
  if (disabled) lv_obj_add_state(w.keys[n], LV_STATE_DISABLED);
  else lv_obj_remove_state(w.keys[n], LV_STATE_DISABLED);
}

// The slider at the entity's value.
static void show_value(Panel &p, int y) {
  auto *slider = p.w.control_slider;
  lv_obj_set_pos(slider, 0, y);
  travel_look(slider, p.t, false, true);
  slider_follow(slider, p.t);
}

// The number on a stepper's pill, and its keys beside it; a thermostat's on a taller card are climate_controls' to
// place.
static void show_pill(Panel &p, int width, int height, unsigned first) {
  const Tile &t = p.t;
  // A range: the chip says the chosen end (range_chip); the number keeps it too, which the tall form measures by.
  label(p.w.pill_value,
        tile_controls::step_text(t, tile_controls::climate_range(t) ? tile_controls::range_end(t, t.range_end)
                                                                    : tile_controls::edit_target(t)));
  if (!p.taller || p.mode != "setpoint") stepper_keys(p.w, width, height, p.text_font, t, p.taller, first);
}

static void show_key_row(Panel &p) {
  Widgets &w = p.w;
  const Tile &t = p.t;
  std::array<tile_controls::Key, 3> keys;
  unsigned count = tile_controls::keys_for(t, keys, esphome::millis());
  // With the volume above them, the keys stand centred under it, a row lower; beside it they start the row.
  auto *level = p.pair_form == 1 ? w.control_slider : p.pair_form >= 4 ? w.pill : nullptr;
  const bool volume = level && tile_controls::media_volume_able(t), over = volume && p.pair_form != 5;
  const int row_w = count ? count * p.key_w + (count - 1) * p.m.gap : 0;
  const int key_x = over ? (p.pair_w - row_w) / 2 : 0, key_y = over ? p.m.slider_h + p.m.gap : 0;
  for (unsigned n = 0; n < 3; ++n) {
    if (n >= count) {
      lv_obj_add_flag(w.keys[n], LV_OBJ_FLAG_HIDDEN);
      w.key_commands[n] = tile_controls::NONE;
      continue;
    }
    lv_obj_remove_flag(w.keys[n], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(w.keys[n], key_x + n * (p.key_w + p.m.gap), key_y);
    label(w.key_icons[n], keys[n].icon);
    if (w.full) center_icon(w.key_icons[n]);
    else key_icon(w.key_icons[n], p.key_w, p.m.key_h);
    w.key_commands[n] = keys[n].command;
    w.key_args[n] = keys[n].arg;
    // The active mode key carries the accent; "off" stays neutral grey.
    if (keys[n].checked && w.key_checked[n] != 1)
      lv_obj_set_style_bg_color(w.keys[n], keys[n].arg == "off" ? theme::color(theme::OFF) : w.panel_accent,
                                LV_STATE_CHECKED);
    set_checked(w, n, keys[n].checked);
    set_disabled(w, n, keys[n].disabled);
  }
  p.width = row_w;
  if (level) {
    set_hidden(level, !volume);
    if (volume) {
      if (level == w.pill) show_pill(p, p.pair_w, p.m.slider_h, Widgets::VOLUME_KEYS);
      else show_value(p, 0);
      p.width = over ? p.pair_w : p.content_w;
      if (!over) lv_obj_set_x(level, p.width - p.pair_w);
      p.height = key_y + p.m.key_h;
    }
  }
}

// A thermostat's modes (firmware 0.19.0): the bar under its -/+ in "Temperature and mode", with the same rule for how
// many fit (climate_tile::bar_room) and the same modes (climate_bar_keys). Over the card's reach on a card of more than
// one row or the whole page, a finger per segment beside the name on a card of one row.
static void show_mode_bar(Panel &p) {
  Widgets &w = p.w;
  const Tile &t = p.t;
  const auto cm = bar_metrics(p.m, p.large);
  const int reach = std::min(p.keys_room, ui::control_max_width());
  std::array<tile_controls::Key, climate_tile::SEGMENTS> modes;
  // A key grown on large glass makes the bar taller, never a mode fewer: its segments are counted at the look's
  // finger.
  auto look_finger = cm;
  if (!w.full) look_finger.touch = std::min(cm.touch, p.taller ? kit::chip() : panel_metrics(p.large).key_h);
  const int room = climate_tile::bar_room(look_finger, reach, (int) tile_controls::climate_bar_keys(t, modes));
  p.width = climate_tile::bar_width(look_finger, reach, room, p.over_card());
  p.height = cm.touch;
  if (p.width) draw_mode_bar(w, t, w.panel, w.pill, w.segments.data(), {0, 0, p.width, p.height}, room, cm, p.large);
}

static void show_stepper(Panel &p) {
  p.width = p.fill;
  p.height = p.m.key_h + 2;
  show_pill(p, p.width, p.height, 0);
}

static void show_track(Panel &p) {
  Widgets &w = p.w;
  const bool volume = p.mode == "volume";
  const bool slides = !volume || tile_controls::media_volume_able(p.t);
  set_hidden(w.control_slider, !slides);
  if (slides) {
    show_value(p, (p.height - p.m.slider_h) / 2);
    p.width = p.track;
  }
  if (!volume) return;
  const bool mutes = p.t.supported & tile_controls::feature::MEDIA_VOLUME_MUTE;
  set_hidden(w.keys[0], !mutes);
  if (!mutes) return;
  const int x = p.width ? p.width + p.m.gap : 0;
  lv_obj_set_pos(w.keys[0], x, 0);
  label(w.key_icons[0], p.t.muted ? tile_controls::glyph::MUTED : tile_controls::glyph::VOLUME);
  if (!w.full) key_icon(w.key_icons[0], p.m.key_h, p.m.key_h);
  if (p.t.muted && w.key_checked[0] != 1) lv_obj_set_style_bg_color(w.keys[0], w.panel_accent, LV_STATE_CHECKED);
  set_checked(w, 0, p.t.muted);
  p.width = x + p.m.key_h;
}

static void show_toggle(Panel &p) {
  Widgets &w = p.w;
  const Tile &t = p.t;
  bool on = t.state == "on";
  if (on && w.key_checked[0] != 1) lv_obj_set_style_bg_color(w.keys[0], w.panel_accent, LV_STATE_CHECKED);
  set_checked(w, 0, on);
  if (w.knob_on != (int) on) {
    w.knob_on = on;
    lv_obj_set_x(w.knob, on ? p.m.toggle_w - p.m.toggle_h + p.knob_pad : p.knob_pad);
  }
  // The pill's rim and the knob as every switch has them (theme::toggle): the pill's own colour is its CHECKED
  // state's.
  theme::rim(w.keys[0], !on);
  theme::knob(w.knob, on);
  p.width = p.m.toggle_w;
  p.height = p.m.toggle_h;
}

static void show_panel(Panel &p) {
  if (tile_controls::is_key_row(p.mode)) show_key_row(p);
#ifdef SD_MOD_LIGHT_PRESETS
  else if (p.presets()) p.width = preset_panel(p.w, p.t, p.m, p.taller, p.content_w, p.content_h, p.fill, p.height);
#endif
  else if (p.mode == "mode") show_mode_bar(p);
  else if (p.steps()) show_stepper(p);
  else if (tile_controls::is_slider(p.mode)) show_track(p);
  else if (p.mode == "toggle") show_toggle(p);
  // The requested width: a key created in this pass has no coordinates before LVGL's layout.
  else if (p.mode == "run") p.width = lv_obj_get_style_width(p.w.keys[0], LV_PART_MAIN);
}

int layout_panel(Widgets &w, const Tile &t, int content_w, int content_h, int standing) {
  Panel p = plan_panel(w, t, content_w, content_h, standing);
  if (p.taller && p.mode == "toggle" && p.m.toggle_w <= 0) {
    hide_panel(w);
    return 0;
  }
  drop_if_resized(p);
  if (!w.panel) w.panel = panel_obj(w.tile, false);
  if (w.panel_mode != p.mode || w.panel_full != w.full || w.panel_tall != p.taller || w.panel_pair != p.pair_form) {
    end_panel(w);
    w.panel_mode = p.mode;
    w.panel_full = w.full;
    w.panel_tall = p.taller;
    w.panel_pair = p.pair_form;
    w.panel_dirty = true;
    if (!make_panel(p)) {
      end_panel(w);
      return 0;
    }
  }
  show_panel(p);
  if (!p.width) {
    hide_panel(w);
    return 0;
  }
  // A panel shown again kept the colours of the card it last served.
  if (lv_obj_has_flag(w.panel, LV_OBJ_FLAG_HIDDEN)) {
    lv_obj_remove_flag(w.panel, LV_OBJ_FLAG_HIDDEN);
    w.panel_dirty = true;
  }
  // Under the name in the middle of the card, or beside it at the card's right.
  const int right = content_w - p.width, below = std::max(0, content_h - p.height);
  if (p.over_card()) kit::place(w.panel, {std::max(0, right / 2), below, p.width, p.height});
  else kit::place(w.panel, {right, below / 2, p.width, p.height});
  w.panel_w = p.width + p.m.text_gap;
  return w.panel_w;
}

}  // namespace runtime_tiles
