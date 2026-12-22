// The parts of kit.h, made of LVGL's objects. Every setter of a part stands here once.
//
// Compiled on its own, as button_view.cpp is: one copy of each for main.cpp and the modules, out of main.cpp's literal
// pools (docs/ARCHITECTURE.md, "What is a file of its own").
#include "kit.h"
#include <algorithm>
#include <cstring>
#include "detail_bar.h"
#include "tile_icon.h"

namespace kit {

lv_obj_t *box(lv_obj_t *parent, const Box &props) {
  auto *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_remove_flag(o, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_pos(o, props.at.x, props.at.y);
  lv_obj_set_size(o, props.at.w, props.at.h);
  if (props.ground) {
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, props.ground.color(), 0);
  }
  if (props.stands && props.ground.by_role()) theme::rim(o, theme::rimmed(props.ground.role()));
  if (props.radius) lv_obj_set_style_radius(o, props.radius, 0);
  if (props.line) {
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_color(o, props.line.color(), 0);
  }
  return o;
}

lv_obj_t *page(lv_obj_t *parent, Colour ground, lv_opa_t strength) {
  auto *o = box(parent, {.at = {0, 0, lv_pct(100), lv_pct(100)}, .ground = ground});
  if (strength != LV_OPA_COVER) lv_obj_set_style_bg_opa(o, strength, 0);
  lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
  return o;
}

// The one label words, icons and the faces of keys are.
static lv_obj_t *letters(lv_obj_t *parent, const char *text, const lv_font_t *font, const Colour &ink) {
  auto *l = lv_label_create(parent);
  lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
  if (font) lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, ink.color(), 0);
  lv_label_set_text(l, text);
  return l;
}

lv_obj_t *words(lv_obj_t *parent, const std::string &text, const Words &props) {
  auto *l = letters(parent, text.c_str(), props.font, props.ink);
  lv_label_set_long_mode(l, props.lines ? LV_LABEL_LONG_DOT : LV_LABEL_LONG_WRAP);
  if (props.align != LV_TEXT_ALIGN_LEFT) lv_obj_set_style_text_align(l, props.align, 0);
  if (props.x || props.y) lv_obj_set_pos(l, props.x, props.y);
  if (props.w != CONTENT) lv_obj_set_width(l, props.w > 1 ? props.w : 1);
  if (props.lines) lv_obj_set_height(l, props.lines * lv_font_get_line_height(lv_obj_get_style_text_font(l, LV_PART_MAIN)));
  return l;
}

lv_obj_t *icon(lv_obj_t *parent, const std::string &glyph, const Icon &props) {
  auto *l = letters(parent, glyph.c_str(), props.font, props.ink);
  if (props.x || props.y) lv_obj_set_pos(l, props.x, props.y);
  return l;
}

lv_obj_t *disc(lv_obj_t *parent, const Disc &props) {
  auto *o = box(parent, {.at = props.at, .ground = props.ground, .radius = ROUND, .stands = props.stands});
  if (props.strength != LV_OPA_COVER) lv_obj_set_style_bg_opa(o, props.strength, 0);
  if (props.icon) lv_obj_center(letters(o, props.icon, props.font, props.ink));
  return o;
}

std::string glyph_in(const lv_font_t *font, uint32_t icon, const char *otherwise) {
  lv_font_glyph_dsc_t dsc;
  return icon && font && lv_font_get_glyph_dsc(font, &dsc, icon, 0) ? tile_icon::utf8(icon) : otherwise;
}

lv_obj_t *key(lv_obj_t *parent, const Key &props) {
  auto *k = room(parent, props.at);
  lv_obj_add_flag(k, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_radius(k, props.radius, 0);
  if (props.sinks) {
    lv_obj_set_style_transform_width(k, -2, LV_STATE_PRESSED);
    lv_obj_set_style_transform_height(k, -2, LV_STATE_PRESSED);
  }
  if (props.reach) lv_obj_set_ext_click_area(k, props.reach);
  if (props.faded != LV_OPA_COVER) lv_obj_set_style_opa(k, props.faded, LV_STATE_DISABLED);
  if (props.words) {
    words(k, props.words, {.w = props.at.w - 12, .font = props.font, .align = LV_TEXT_ALIGN_CENTER});
  } else {
    letters(k, props.icon ? props.icon : "", props.font ? props.font : detail_bar::icon_font, props.tone.ink);
  }
  lv_obj_center(face(k));
  wear(k, props.tone);
  if (!props.enabled) lv_obj_add_state(k, LV_STATE_DISABLED);
  if (props.on_tap) {
    lv_obj_add_event_cb(k, props.on_tap, props.when, props.user);
    if (props.repeats) lv_obj_add_event_cb(k, props.on_tap, LV_EVENT_LONG_PRESSED_REPEAT, props.user);
  }
  return k;
}

void again(lv_obj_t *key, const Key &props) {
  lv_obj_set_pos(key, props.at.x, props.at.y);
  lv_obj_set_size(key, props.at.w, props.at.h);
  wear(key, props.tone);
  auto *on = face(key);
  const char *shows = props.icon ? props.icon : props.words ? props.words : "";
  if (props.font && lv_obj_get_style_text_font(on, LV_PART_MAIN) != props.font) lv_obj_set_style_text_font(on, props.font, 0);
  if (strcmp(lv_label_get_text(on), shows)) lv_label_set_text(on, shows);
  if (lv_obj_has_state(key, LV_STATE_DISABLED) != props.enabled) return;
  if (props.enabled) lv_obj_remove_state(key, LV_STATE_DISABLED);
  else lv_obj_add_state(key, LV_STATE_DISABLED);
}

void wear(lv_obj_t *key, const Tone &tone) {
  theme::put(key, LV_STYLE_BG_COLOR, tone.ground.color(), 0);
  theme::put(key, LV_STYLE_BG_COLOR, tone.pressed.color(), LV_STATE_PRESSED);
  theme::put(key, LV_STYLE_BG_OPA, tone.strength, 0);
  if (tone.strength != LV_OPA_COVER) theme::put(key, LV_STYLE_BG_OPA, LV_OPA_COVER, LV_STATE_PRESSED);
  theme::rim(key, tone.rim == Tone::ALWAYS || (tone.rim == Tone::BY_ROLE && tone.ground.by_role() && theme::rimmed(tone.ground.role())));
  if (auto *on = face(key)) theme::put(on, LV_STYLE_TEXT_COLOR, tone.ink.color(), 0);
}

// A BAR of a slider of this thickness: how thick its handle is, how far its middle stands from the end of the fill, and
// how much fill is left where the value is at its lowest.
struct BarGrip {
  int handle, inset, stub;
  BarGrip(const Slider &props, int thick)
      : handle(props.handle ? props.handle : thick > 20 ? 4 : 2), inset(std::max(1, thick / 8) + handle / 2),
        stub(std::max(thick / 3, 2 * std::max(1, thick / 8) + handle)) {}
};
// A LEVER of a slider this wide.
struct LeverGrip {
  int w, h, inset;
  explicit LeverGrip(int thick) : w(thick * 2 / 5), h(std::max(4, thick / 18)), inset(std::max(6, thick / 9)) {}
};
// A MARK of a slider this thick: half its thickness, and how far it stays from either end.
struct MarkGrip {
  int half, inset;
  MarkGrip(int thick, bool standing)
      : half(std::max(4, thick / (standing ? 18 : 9))), inset(standing ? std::max(6, thick / 9) : std::max(4, thick / 6)) {}
};
static int bar_corner(int thick) { return thick > 20 ? thick * 12 / 42 : ROUND; }  // a thinner one would not show them
static int lever_corner(int thick) { return std::max(8, thick / 7); }
// LVGL centres the knob on the end of the fill, in a square as wide as the slider is thick; the pads make a handle of it.
static void knob_pads(lv_obj_t *slider, int before, int after, int side, bool standing) {
  theme::put(slider, standing ? LV_STYLE_PAD_BOTTOM : LV_STYLE_PAD_LEFT, before, LV_PART_KNOB);
  theme::put(slider, standing ? LV_STYLE_PAD_TOP : LV_STYLE_PAD_RIGHT, after, LV_PART_KNOB);
  theme::put(slider, standing ? LV_STYLE_PAD_LEFT : LV_STYLE_PAD_TOP, side, LV_PART_KNOB);
  theme::put(slider, standing ? LV_STYLE_PAD_RIGHT : LV_STYLE_PAD_BOTTOM, side, LV_PART_KNOB);
}
// Track and fill share one radius: a fill rounded less than its track makes LVGL draw it into a buffer of its own on
// every redraw (15 KB on a CYD's card, tens of KB on a standing slider), which a small board's heap can't spare.
static void corners(lv_obj_t *slider, int radius) {
  theme::put(slider, LV_STYLE_RADIUS, radius, LV_PART_MAIN);
  theme::put(slider, LV_STYLE_RADIUS, radius, LV_PART_INDICATOR);
}
static void range(lv_obj_t *slider, int low, int high) {
  if (lv_slider_get_min_value(slider) != low || lv_slider_get_max_value(slider) != high) lv_slider_set_range(slider, low, high);
}

void shape(lv_obj_t *slider, const Slider &props) {
  const Rect &at = props.at;
  lv_obj_set_pos(slider, at.x, at.y);
  lv_obj_set_size(slider, at.w, at.h);
  const int thick = props.standing ? at.w : at.h, length = props.standing ? at.h : at.w;
  const int span = props.high - props.low;
  // How far the range reaches past its ends: room for the handle alone, the events snap back.
  int under = 0, over = 0;
  switch (props.grip) {
    case Grip::BAR: {
      const BarGrip grip(props, thick);
      const int half = thick / 2;
      corners(slider, props.corner >= 0 ? props.corner : bar_corner(thick));
      knob_pads(slider, grip.inset + grip.handle / 2 - (props.standing ? thick - half : half),
                grip.handle / 2 - grip.inset - (props.standing ? half : thick - half), -(thick / 4), props.standing);
      if (props.stub && length > grip.stub) under = span * grip.stub / (length - grip.stub);
      break;
    }
    case Grip::LEVER: {
      const LeverGrip grip(thick);
      const int side = -(thick - grip.w) / 2;
      corners(slider, lever_corner(thick));
      if (props.reversed) {
        const int stub = grip.inset + grip.h + grip.inset;
        knob_pads(slider, 1 - grip.inset - thick / 2, grip.inset + grip.h - thick / 2, side, props.standing);
        under = span * stub / std::max(1, length - stub);
        break;
      }
      knob_pads(slider, grip.inset - (thick - grip.h) / 2, -grip.inset - (thick - grip.h) / 2, side, props.standing);
      // Past the foot alone: a range that ran past the top as well showed 100 % a handle short of it.
      under = span * (grip.inset + grip.h) / std::max(1, length - (grip.inset + grip.h));
      break;
    }
    case Grip::MARK: {
      const MarkGrip grip(thick, props.standing);
      const int along = -(thick - 2 * grip.half) / 2;
      corners(slider, props.standing ? lever_corner(thick) : bar_corner(thick));
      knob_pads(slider, along, along, -(thick - thick * 3 / 5) / 2, props.standing);
      under = over = span * (grip.inset + grip.half) / std::max(1, length - 2 * (grip.inset + grip.half));
      break;
    }
    case Grip::ROUND: corners(slider, ROUND);  // and its knob as a ring's
    case Grip::RING: knob_pads(slider, props.handle, props.handle, props.handle, props.standing); break;
  }
  if (props.reversed) range(slider, props.high + over, props.low - under);
  else range(slider, props.low - under, props.high + over);
}

// The track of a RING: its colours one into the next, round at both ends.
static void colours(lv_obj_t *parent, const Slider &props) {
  const Rect &at = props.at;
  const int steps = props.colour_count - 1, span = at.w - at.h;
  box(parent, {{at.x, at.y, at.h, at.h}, props.colours[0], ROUND});
  box(parent, {{at.right() - at.h, at.y, at.h, at.h}, props.colours[steps], ROUND});
  for (int n = 0; n < steps; ++n) {
    const int from = n * span / steps, to = (n + 1) * span / steps;
    auto *stripe = box(parent, {{at.x + at.h / 2 + from, at.y, to - from, at.h}, props.colours[n]});
    lv_obj_set_style_bg_grad_color(stripe, lv_color_hex(props.colours[n + 1]), 0);
    lv_obj_set_style_bg_grad_dir(stripe, LV_GRAD_DIR_HOR, 0);
  }
}

lv_obj_t *slider(lv_obj_t *parent, const Slider &props) {
  const bool ring = props.grip == Grip::RING, mark = props.grip == Grip::MARK, filled = !ring && !mark;
  if (ring && props.colours) colours(parent, props);
  if (mark) {
    const int thick = props.standing ? props.at.w : props.at.h;
    box(parent, {props.at, props.track, props.standing ? lever_corner(thick) : bar_corner(thick)});
  }
  auto *s = lv_slider_create(parent);
  lv_obj_remove_style_all(s);
  lv_obj_remove_flag(s, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE));
  lv_slider_set_orientation(s, props.standing ? LV_SLIDER_ORIENTATION_VERTICAL : LV_SLIDER_ORIENTATION_HORIZONTAL);
  if (filled) {
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_INDICATOR);
  }
  if (props.track && filled) lv_obj_set_style_bg_color(s, props.track.color(), LV_PART_MAIN);
  if (props.fill) lv_obj_set_style_bg_color(s, props.fill.color(), LV_PART_INDICATOR);
  // A handle in the theme's own colour is its paint, so it follows the look by itself.
  if (props.knob.is(theme::KNOB)) lv_obj_add_style(s, theme::style(theme::Paint::knob), LV_PART_KNOB);
  else lv_obj_set_style_bg_color(s, props.knob.color(), LV_PART_KNOB);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_radius(s, props.grip == Grip::BAR ? 2 : ROUND, LV_PART_KNOB);
  Slider placed = props;
  if (ring) {
    lv_obj_set_style_border_width(s, props.handle, LV_PART_KNOB);
    lv_obj_set_style_border_color(s, theme::color(theme::KNOB), LV_PART_KNOB);
    // A faint dark edge lifts the white ring off a pale end of the track.
    lv_obj_set_style_outline_width(s, 1, LV_PART_KNOB);
    lv_obj_set_style_outline_color(s, lv_color_black(), LV_PART_KNOB);
    lv_obj_set_style_outline_opa(s, LV_OPA_20, LV_PART_KNOB);
    // The knob travels between the centres of the two round ends.
    placed.at = {props.at.x + props.at.h / 2, props.at.y, props.at.w - props.at.h, props.at.h};
  }
  shape(s, placed);
  lv_slider_set_value(s, props.value, LV_ANIM_OFF);
  if (props.reach) lv_obj_set_ext_click_area(s, props.reach);
  if (props.faded != LV_OPA_COVER) lv_obj_set_style_opa(s, props.faded, LV_STATE_DISABLED);
  if (!props.enabled) lv_obj_add_state(s, LV_STATE_DISABLED);
  if (props.on_move) lv_obj_add_event_cb(s, props.on_move, LV_EVENT_ALL, props.user);
  return s;
}

}  // namespace kit
