#pragma once
// The drawings a theme can choose (docs/THEMES.md, `drawings`): the form of a slider, a switch, a dial, a graph and the
// page behind it all. Each is one function that gets what it draws as a small struct (where, how far, in which colours)
// and draws it; nothing here knows an entity, a card or what a finger does.
//
//   Level   a slider: how far it is filled        theme_draw::slider
//   Switch  a switch, on or off                   theme_draw::toggle
//   Dial    one stretch of an arc                 theme_draw::dial
//   Graph   a run of points and what is under it  theme_draw::graph
//   Page    the page's own ground                 theme_draw::page
//
// Whoever makes such a thing says so once (as_slider, as_toggle, as_dial, as_page) and goes on as if it were the standard
// one: the object keeps its size, its value and its touch, and only what it draws is replaced. In a theme that chooses no
// drawing those calls are empty and nothing below is in the build. A glass of ink has its own forms (still_glass_lvgl.h).
//
// A theme may bring a drawing of its own: `slider: own` calls theme_own::slider() of the theme's drawings.h, with the same
// struct and the helpers box(), dot() and line().
#include "theme_design.h"
#ifndef THEME_TEST
#include <algorithm>
#include <cmath>
#include "level_bar.h"
#include "lvgl.h"
#include "theme.h"
#include "ui_scale.h"

namespace theme_draw {

#ifdef THEME_HAS_DRAWINGS
// ---- what a drawing is given
struct Level {
  lv_area_t at;           // the slider's own box; it stands where it is higher than wide
  bool upright = false, reversed = false;
  bool shown = true;      // false for a slider of something off, or without a value
  float reach = 0;        // how much of it is filled, 0 to 1
  uint32_t lit = 0, quiet = 0, mark = 0, ground = 0;  // the filled part, the rest, where it stands, what is behind it
};
struct Switch {
  lv_area_t at;
  bool on = false;
  uint32_t lit = 0, quiet = 0, mark = 0, ground = 0;
};
struct Dial {
  int cx = 0, cy = 0, across = 0, width = 0;  // the middle, the outer diameter, how thick the standard arc is
  float from = 0, to = 0;                     // degrees, clockwise from three o'clock
  uint32_t color = 0;
};
struct Graph {
  const lv_point_precise_t *points = nullptr;  // from left to right, in pixels of the glass
  int count = 0, base = 0, stroke = 1;         // the foot of the graph, and how thick its line is
  uint32_t color = 0, under = 0;               // the line, and the even tone under it
};
struct Page {
  lv_area_t at, seen;  // the page, and the part of it that is drawn now
  uint32_t ground = 0, line = 0;
};

// ---- what a drawing is made with
inline void box(lv_layer_t *layer, int x, int y, int w, int h, uint32_t color, int corner = 0, int rim = 0) {
  if (w <= 0 || h <= 0) return;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_opa = rim ? LV_OPA_TRANSP : LV_OPA_COVER;
  d.bg_color = lv_color_hex(color);
  d.radius = corner;
  if (rim) { d.border_width = rim; d.border_color = d.bg_color; d.border_opa = LV_OPA_COVER; }
  const lv_area_t a{x, y, x + w - 1, y + h - 1};
  lv_draw_rect(layer, &d, &a);
}
inline void dot(lv_layer_t *layer, int cx, int cy, int across, uint32_t color, int rim = 0) {
  box(layer, cx - across / 2, cy - across / 2, across, across, color, LV_RADIUS_CIRCLE, rim);
}
inline void line(lv_layer_t *layer, float x1, float y1, float x2, float y2, int width, uint32_t color, bool round = false) {
  lv_draw_line_dsc_t d;
  lv_draw_line_dsc_init(&d);
  d.color = lv_color_hex(color);
  d.width = width;
  d.round_start = d.round_end = round;
  d.p1 = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
  d.p2 = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
  lv_draw_line(layer, &d);
}
// A stretch of a level lying down or standing up: `from` and `to` along it from its low end, `in` left free at each side.
inline void stretch(lv_layer_t *layer, const Level &l, int from, int to, int in, uint32_t color, int corner = 0) {
  const int w = lv_area_get_width(&l.at), h = lv_area_get_height(&l.at), along = l.upright ? h : w;
  if (l.reversed != l.upright) { const int turned = along - to; to = along - from; from = turned; }
  if (l.upright) box(layer, l.at.x1 + in, l.at.y1 + from, w - 2 * in, to - from, color, corner);
  else box(layer, l.at.x1 + from, l.at.y1 + in, to - from, h - 2 * in, color, corner);
}
inline int along(const Level &l) { return l.upright ? lv_area_get_height(&l.at) : lv_area_get_width(&l.at); }
inline int across(const Level &l) { return l.upright ? lv_area_get_width(&l.at) : lv_area_get_height(&l.at); }

}  // namespace theme_draw
#ifdef THEME_OWN_DRAWINGS
#include "theme_own_drawings.h"  // the theme's drawings.h (__init__.py puts it here)
#endif
namespace theme_draw {

// ---- a slider
// A scale of thin lines, lit up to a longer one where it stands.
inline void scale(lv_layer_t *layer, const Level &l) {
  const int room = along(l), side = across(l), thin = std::max(1, ui::px(2)), step = thin + std::max(2, ui::px(5));
  const int count = std::max(2, (room - thin) / step + 1), in = side >= 12 ? side / 6 : 0;
  const int here = l.shown ? static_cast<int>(std::lround(l.reach * (count - 1))) : -1;
  for (int n = 0; n < count; ++n) {
    int from = static_cast<int>(static_cast<long>(room - thin) * n / (count - 1)), wide = thin;
    if (n == here && side >= 12) { wide = 2 * thin; from = std::clamp(from - thin / 2, 0, room - wide); }
    stretch(layer, l, from, from + wide, n == here ? 0 : in, n == here ? l.mark : n < here ? l.lit : l.quiet);
  }
}
// A row of dots, the one where it stands larger.
inline void dots(lv_layer_t *layer, const Level &l) {
  const int room = along(l), side = across(l), big = std::min(side, ui::px(18)), small = std::max(2, std::min(side / 3, ui::px(7)));
  const int step = std::max(small + 2, small * 2), count = std::max(2, (room - big) / step + 1);
  const int here = l.shown ? static_cast<int>(std::lround(l.reach * (count - 1))) : -1;
  for (int n = 0; n < count; ++n) {
    const int d = n == here ? big : small;
    int at = big / 2 + static_cast<int>(static_cast<long>(room - big) * n / (count - 1));
    if (l.reversed != l.upright) at = room - at;
    const int cx = l.upright ? (l.at.x1 + l.at.x2 + 1) / 2 : l.at.x1 + at, cy = l.upright ? l.at.y1 + at : (l.at.y1 + l.at.y2 + 1) / 2;
    dot(layer, cx, cy, d, n == here ? l.mark : n < here ? l.lit : l.quiet);
  }
}
// Loose blocks, filled up to where it stands.
inline void blocks(lv_layer_t *layer, const Level &l) {
  const int room = along(l), gap = std::max(1, ui::px(3)), count = std::clamp(room / std::max(ui::px(14), across(l) / 2), 4, 20);
  const int here = l.shown ? static_cast<int>(std::ceil(l.reach * count - 0.001f)) : 0;
  const int corner = std::min(theme::corner(theme::Shape::slider, ui::px(3)), across(l) / 2);
  for (int n = 0; n < count; ++n)
    stretch(layer, l, room * n / count + (n ? gap : 0), room * (n + 1) / count, 0, n < here ? l.lit : l.quiet, corner);
}
// A mixing desk's fader: a thin rail and a cap across it.
inline void fader(lv_layer_t *layer, const Level &l) {
  const int room = along(l), side = across(l), cap = std::clamp(side / 2, ui::px(6), ui::px(22)), rail = std::max(2, std::min(side / 5, ui::px(5)));
  const int at = cap / 2 + static_cast<int>(l.reach * (room - cap)), in = (side - rail) / 2;
  stretch(layer, l, 0, room, in, l.quiet, rail / 2);
  if (!l.shown) return;
  stretch(layer, l, 0, at, in, l.lit, rail / 2);
  stretch(layer, l, at - cap / 2, at - cap / 2 + cap, 0, l.mark, std::min(theme::corner(theme::Shape::knob, ui::px(4)), cap / 2));
  const int notch = std::max(1, ui::px(2));
  stretch(layer, l, at - notch / 2, at - notch / 2 + notch, side / 5, l.ground);
}
inline void slider(lv_layer_t *layer, const Level &l) {
  switch (theme::DRAWINGS.slider) {
    case theme::SliderForm::scale: return scale(layer, l);
    case theme::SliderForm::dots: return dots(layer, l);
    case theme::SliderForm::blocks: return blocks(layer, l);
    case theme::SliderForm::fader: return fader(layer, l);
#ifdef THEME_OWN_SLIDER
    case theme::SliderForm::own: return theme_own::slider(layer, l);
#endif
    default: return;
  }
}

// ---- a switch
inline void toggle(lv_layer_t *layer, const Switch &s) {
  const int w = lv_area_get_width(&s.at), h = lv_area_get_height(&s.at), line_w = std::max(1, ui::px(2));
  switch (theme::DRAWINGS.toggle) {
    case theme::ToggleForm::box: {
      // A box that is filled in, at the end of the switch's room.
      const int side = std::min(w, h), x = s.at.x1 + (w - side) / 2, in = std::max(line_w + 1, side / 5);
      box(layer, x, s.at.y1, side, side, s.on ? s.lit : s.quiet, 0, line_w);
      if (s.on) box(layer, x + in, s.at.y1 + in, side - 2 * in, side - 2 * in, s.lit);
      return;
    }
    case theme::ToggleForm::lamp: {
      // A round lamp, lit or not.
      const int side = std::min(w, h), cx = (s.at.x1 + s.at.x2 + 1) / 2, cy = (s.at.y1 + s.at.y2 + 1) / 2;
      dot(layer, cx, cy, side, s.on ? s.lit : s.quiet, line_w);
      if (s.on) dot(layer, cx, cy, side - 2 * std::max(line_w + 1, side / 5), s.lit);
      return;
    }
#ifdef THEME_OWN_TOGGLE
    case theme::ToggleForm::own: return theme_own::toggle(layer, s);
#endif
    default: return;
  }
}

// ---- a dial
// One stretch of an arc, in short lines or dots. The marks stand on fixed angles, so a rail and the value over it meet.
inline void dial(lv_layer_t *layer, const Dial &d) {
#ifdef THEME_OWN_DIAL
  if (theme::DRAWINGS.dial == theme::DialForm::own) return theme_own::dial(layer, d);
#endif
  const bool ticks = theme::DRAWINGS.dial == theme::DialForm::ticks;
  const float middle = (d.across - d.width) / 2.0f, round = 3.14159265f / 180;
  const int size = ticks ? std::max(1, ui::px(2)) : std::max(2, std::min(d.width, ui::px(7)));
  const int count = std::clamp(static_cast<int>(2 * 3.14159265f * middle / (size * (ticks ? 3.2f : 2.2f))), 24, 120);
  const float step = 360.0f / count;
  float end = d.to;
  while (end < d.from) end += 360;
  for (float at = std::ceil(d.from / step - 0.01f) * step; at <= end + 0.01f; at += step) {
    const float x = std::cos(at * round), y = std::sin(at * round);
    if (ticks) {
      const float outer = d.across / 2.0f, inner = outer - d.width;
      line(layer, d.cx + x * inner, d.cy + y * inner, d.cx + x * outer, d.cy + y * outer, size, d.color);
    } else dot(layer, static_cast<int>(std::lround(d.cx + x * middle)), static_cast<int>(std::lround(d.cy + y * middle)), size, d.color);
  }
}

// ---- a graph
inline float height_at(const Graph &g, float x) {
  int n = 1;
  while (n < g.count - 1 && g.points[n].x < x) ++n;
  const auto &a = g.points[n - 1], &b = g.points[n];
  const float w = std::max(0.001f, static_cast<float>(b.x - a.x));
  return a.y + (b.y - a.y) * std::clamp((x - a.x) / w, 0.0f, 1.0f);
}
inline void graph(lv_layer_t *layer, const Graph &g) {
  if (g.count < 2) return;
#ifdef THEME_OWN_GRAPH
  if (theme::DRAWINGS.graph == theme::GraphForm::own) return theme_own::graph(layer, g);
#endif
  const float left = g.points[0].x, wide = g.points[g.count - 1].x - left;
  const bool fine = theme::DRAWINGS.graph == theme::GraphForm::dots;
  const int count = std::clamp(static_cast<int>(wide / ui::px(fine ? 6 : 10)), 6, 48), gap = std::max(1, ui::px(2));
  int before = 0;
  for (int n = 0; n < count; ++n) {
    const int x1 = static_cast<int>(left + wide * n / count), x2 = static_cast<int>(left + wide * (n + 1) / count);
    const int y = std::min(g.base - 1, static_cast<int>(std::lround(height_at(g, left + wide * (n + 0.5f) / count))));
    switch (theme::DRAWINGS.graph) {
      case theme::GraphForm::bars: box(layer, x1, y, x2 - x1 - gap, g.base - y, g.color); break;
      case theme::GraphForm::dots: dot(layer, (x1 + x2) / 2, y, std::max(2, g.stroke + 1), g.color); break;
      default:
        if (g.under != g.color) box(layer, x1, y, x2 - x1, g.base - y, g.under);
        if (n) box(layer, x1, std::min(before, y), g.stroke, std::abs(before - y) + g.stroke, g.color);
        box(layer, x1, y, x2 - x1 + g.stroke, g.stroke, g.color);
    }
    before = y;
  }
}

// ---- the page's ground: a pattern on one raster over the whole glass, so what is drawn again meets what stands
inline void page(lv_layer_t *layer, const Page &p) {
#ifdef THEME_OWN_PAGE
  if (theme::DRAWINGS.page == theme::PageForm::own) return theme_own::page(layer, p);
#endif
  const int step = std::max(8, ui::px(24)), thin = 1, first_y = p.at.y1 + step / 2, first_x = p.at.x1 + step / 2;
  const auto from = [step](int first, int seen) { return first + std::max(0, (seen - first) / step) * step; };
  if (theme::DRAWINGS.page == theme::PageForm::dots) {
    const int size = std::max(1, ui::px(2));
    for (int y = from(first_y, p.seen.y1); y <= p.seen.y2; y += step)
      for (int x = from(first_x, p.seen.x1); x <= p.seen.x2; x += step) box(layer, x, y, size, size, p.line);
    return;
  }
  for (int y = from(first_y, p.seen.y1); y <= p.seen.y2; y += step) box(layer, p.at.x1, y, lv_area_get_width(&p.at), thin, p.line);
  if (theme::DRAWINGS.page == theme::PageForm::grid)
    for (int x = from(first_x, p.seen.x1); x <= p.seen.x2; x += step) box(layer, x, p.at.y1, thin, lv_area_get_height(&p.at), p.line);
}

// ---- LVGL's own objects drawn by the functions above
constexpr lv_event_code_t before(lv_event_code_t code) { return static_cast<lv_event_code_t>(code | LV_EVENT_PREPROCESS); }
// Two sliders keep their own drawing: one that shows no fill, whose knob runs over a picture of its own (a hue, a blind's
// slats), and one with a fade in its track.
inline bool own_picture(lv_obj_t *s) {
  return lv_obj_get_style_bg_grad_dir(s, LV_PART_MAIN) != LV_GRAD_DIR_NONE || lv_obj_get_style_bg_image_src(s, LV_PART_MAIN) != nullptr ||
         (lv_obj_get_style_bg_opa(s, LV_PART_INDICATOR) == LV_OPA_TRANSP && lv_obj_get_style_bg_opa(s, LV_PART_KNOB) > LV_OPA_TRANSP);
}
inline uint32_t behind(lv_obj_t *o) {
  for (o = lv_obj_get_parent(o); o; o = lv_obj_get_parent(o))
    if (lv_obj_get_style_bg_opa(o, LV_PART_MAIN) > LV_OPA_50) return theme::of(lv_obj_get_style_bg_color(o, LV_PART_MAIN));
  return theme::hex(theme::PAGE);
}
inline void uncovered(lv_event_t *e) {
  static_cast<lv_cover_check_info_t *>(lv_event_get_param(e))->res = LV_COVER_RES_NOT_COVER;
  lv_event_stop_processing(e);
}
inline void slider_event(lv_event_t *e) {
  auto *s = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  if (own_picture(s)) return;
  if (lv_event_get_code(e) == LV_EVENT_COVER_CHECK) return uncovered(e);
  if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) { lv_obj_invalidate(s); return; }  // more than the strip its own knob crossed
  lv_event_stop_processing(e);  // the slider's own track, fill and knob
  const theme::LookOf look(s);
  Level l;
  lv_obj_get_coords(s, &l.at);
  l.upright = lv_area_get_height(&l.at) > lv_area_get_width(&l.at);
  const int low = lv_slider_get_min_value(s), high = lv_slider_get_max_value(s);
  l.reversed = low > high;
  const int least = level_bar::real_end(std::min(low, high), std::max(low, high)), most = level_bar::real_end(std::max(low, high), std::min(low, high));
  l.shown = lv_obj_get_style_bg_opa(s, LV_PART_INDICATOR) > LV_OPA_TRANSP;
  l.reach = std::clamp(static_cast<float>(lv_slider_get_value(s) - least) / std::max(1, most - least), 0.0f, 1.0f);
  l.ground = behind(s);
  l.lit = theme::of(lv_obj_get_style_bg_color(s, LV_PART_INDICATOR));
  l.quiet = theme::hex(theme::GRID);
  l.mark = theme::hex(theme::INK);
  // On a tile in the colour of its state both are tones of what stands on it.
  if (theme::contrast(l.quiet, l.ground) < 1.12f || theme::contrast(l.mark, l.ground) < 2.5f) { l.quiet = theme::mix(l.lit, l.ground, 90); l.mark = l.lit; }
  slider(lv_event_get_layer(e), l);
}
inline void toggle_event(lv_event_t *e) {
  auto *o = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  if (lv_event_get_code(e) == LV_EVENT_COVER_CHECK) return uncovered(e);
  lv_event_stop_processing(e);
  const theme::LookOf look(o);
  Switch s;
  lv_obj_get_coords(o, &s.at);
  const bool native = lv_obj_check_type(o, &lv_switch_class);
  s.on = lv_obj_has_state(o, LV_STATE_CHECKED) || lv_obj_has_flag(o, LV_OBJ_FLAG_USER_4);
  s.ground = behind(o);
  s.lit = s.on ? theme::of(lv_obj_get_style_bg_color(o, native ? LV_PART_INDICATOR : LV_PART_MAIN)) : theme::hex(theme::ACCENT);
  if (theme::contrast(s.lit, s.ground) < 1.5f) s.lit = theme::hex(theme::INK);
  s.quiet = theme::hex(theme::OFF);
  s.mark = theme::hex(theme::INK);
  toggle(lv_event_get_layer(e), s);
}
inline void dial_event(lv_event_t *e) {
  auto *o = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  lv_event_stop_processing(e);
  const theme::LookOf look(o);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  for (const lv_part_t part : {static_cast<lv_part_t>(LV_PART_MAIN), static_cast<lv_part_t>(LV_PART_INDICATOR)}) {
    if (lv_obj_get_style_arc_opa(o, part) == LV_OPA_TRANSP) continue;
    const bool main = part == LV_PART_MAIN;
    const float turn = lv_arc_get_rotation(o);
    Dial d{(a.x1 + a.x2 + 1) / 2, (a.y1 + a.y2 + 1) / 2, static_cast<int>(lv_area_get_width(&a)), static_cast<int>(lv_obj_get_style_arc_width(o, part)),
           turn + static_cast<float>(main ? lv_arc_get_bg_angle_start(o) : lv_arc_get_angle_start(o)),
           turn + static_cast<float>(main ? lv_arc_get_bg_angle_end(o) : lv_arc_get_angle_end(o)), theme::of(lv_obj_get_style_arc_color(o, part))};
    if (d.from != d.to) dial(lv_event_get_layer(e), d);
  }
}
inline void page_event(lv_event_t *e) {
  auto *o = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  auto *layer = lv_event_get_layer(e);
  const uint32_t ground = theme::of(lv_obj_get_style_bg_color(o, LV_PART_MAIN));
  if (lv_obj_get_style_bg_opa(o, LV_PART_MAIN) < LV_OPA_COVER || ground != theme::hex(theme::PAGE)) return;  // it shows something else now
  Page p;
  lv_obj_get_coords(o, &p.at);
  if (!lv_area_intersect(&p.seen, &p.at, &layer->_clip_area)) return;
  p.ground = ground;
  p.line = theme::hex(theme::GRID);
  page(layer, p);
}
#endif  // THEME_HAS_DRAWINGS

// ---- said once by whoever makes the object
inline void as_slider(lv_obj_t *s) {
#ifdef THEME_HAS_DRAWINGS
  if (!s || theme::drawings().slider == theme::SliderForm::bar) return;
  lv_obj_add_event_cb(s, slider_event, before(LV_EVENT_COVER_CHECK), nullptr);
  lv_obj_add_event_cb(s, slider_event, before(LV_EVENT_DRAW_MAIN), nullptr);
  lv_obj_add_event_cb(s, slider_event, LV_EVENT_VALUE_CHANGED, nullptr);
#endif
}
// `knob`: the object of its own a drawn switch has for its knob, which this form does not show.
inline void as_toggle(lv_obj_t *track, lv_obj_t *knob = nullptr) {
#ifdef THEME_HAS_DRAWINGS
  if (!track || theme::drawings().toggle == theme::ToggleForm::pill) return;
  lv_obj_add_event_cb(track, toggle_event, before(LV_EVENT_COVER_CHECK), nullptr);
  lv_obj_add_event_cb(track, toggle_event, before(LV_EVENT_DRAW_MAIN), nullptr);
  if (knob) lv_obj_set_style_opa(knob, LV_OPA_TRANSP, 0);
#endif
}
// Whether a switch that is no lv_switch is on, for its drawing.
inline void toggled(lv_obj_t *track, bool on) {
#ifdef THEME_HAS_DRAWINGS
  if (!track || theme::drawings().toggle == theme::ToggleForm::pill || lv_obj_has_flag(track, LV_OBJ_FLAG_USER_4) == on) return;
  if (on) lv_obj_add_flag(track, LV_OBJ_FLAG_USER_4); else lv_obj_remove_flag(track, LV_OBJ_FLAG_USER_4);
  lv_obj_invalidate(track);
#endif
}
inline void as_dial(lv_obj_t *arc) {
#ifdef THEME_HAS_DRAWINGS
  if (arc && theme::drawings().dial != theme::DialForm::arc) lv_obj_add_event_cb(arc, dial_event, before(LV_EVENT_DRAW_MAIN), nullptr);
#endif
}
// A page, or a card that fills the glass: the theme's pattern goes over its ground while that is the page's.
inline void as_page(lv_obj_t *o) {
#ifdef THEME_HAS_DRAWINGS
  if (o && theme::drawings().page != theme::PageForm::plain) lv_obj_add_event_cb(o, page_event, LV_EVENT_DRAW_MAIN, nullptr);
#endif
}
// For a card that draws its arc or its graph itself: whether the theme did it, and the card has nothing left to draw.
inline bool dial_drawn(lv_layer_t *layer, int cx, int cy, int across, int width, float from, float to, uint32_t color) {
#ifdef THEME_HAS_DRAWINGS
  if (theme::drawings().dial != theme::DialForm::arc) { dial(layer, Dial{cx, cy, across, width, from, to, color}); return true; }
#endif
  return false;
}
inline bool graph_chosen() {
#ifdef THEME_HAS_DRAWINGS
  return theme::drawings().graph != theme::GraphForm::line;
#else
  return false;
#endif
}
inline bool graph_drawn(lv_layer_t *layer, const lv_point_precise_t *points, int count, int base, int stroke, uint32_t color, uint32_t under) {
#ifdef THEME_HAS_DRAWINGS
  if (graph_chosen()) { graph(layer, Graph{points, count, base, stroke, color, under}); return true; }
#endif
  return false;
}
// A word in a graph: a drawing may be solid where the standard one is a line over a tint, so the word brings the card along.
inline void on_graph(lv_obj_t *words) {
#ifdef THEME_HAS_DRAWINGS
  if (!words || !graph_chosen()) return;
  lv_obj_set_style_bg_color(words, theme::color(theme::CARD), 0);
  lv_obj_set_style_bg_opa(words, LV_OPA_COVER, 0);
#endif
}
// A glyph that rides on a slider: where the slider is no bar its drawing stops for it, as it would for a word.
inline void carried(lv_obj_t *glyph, uint32_t ink) {
#ifdef THEME_HAS_DRAWINGS
  if (!glyph || theme::drawings().slider == theme::SliderForm::bar) return;
  lv_obj_set_style_bg_color(glyph, theme::color(theme::CARD), 0);
  lv_obj_set_style_bg_opa(glyph, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(glyph, lv_color_hex(ink), 0);
#endif
}

}  // namespace theme_draw
#endif  // THEME_TEST
