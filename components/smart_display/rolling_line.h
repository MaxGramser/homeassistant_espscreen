#pragma once
// A line of text wider than its room rolls by (a marquee): round and round with a pause to read it, easing in and out,
// ending softly at both sides in the colour it stands on. A line that fits stands still, and on a still glass (paper)
// a line too long ends in dots instead. One way for every label that may be too long: a tile's name and second line, a
// player's title, a plugin's line (ui::marquee), the name in the top bar of every page a tap opens (detail_bar.h).
//
//   rolling_line::roll(label);                                  // any label, its ground worked out from what is drawn
//   rolling_line::roll(label, Roll().when(picture_here));       // dots until the caller says it may roll
//   rolling_line::roll(label, Roll().ends(card_edges));         // a part that knows its own ground (a card's picture)
//   rolling_line::roll(label, Roll().at_glance());              // LVGL's own pace, no pause to read
//
// What it knows: LVGL's own circular scroll (LV_LABEL_LONG_SCROLL_CIRCULAR) and a label's offset in it
// (lvgl_private.h), whether the glass is still (screen_motion::still) and the look a part is painted in
// (theme::LookOf). What it does not know: cards, tiles, pictures or the top bar. What a line stands on is a question
// handed in (`Roll::edges`): the default, drawn_under(), looks at what LVGL draws under the line, which is right for
// any part laid out freely; a card that knows where its picture lies asks that instead (runtime_tiles' marquee() and
// on_picture()). What proves it: the host render's marquee round (tools/render/run.py --only marquee, a tile's name, a
// player and a plugin's line) and the layout audit's rule that a line wider than its box rolls or has dots
// (tests/test_layout_audit.py).
#include <algorithm>
#include <cstdint>
#include "lvgl.h"
#include "lvgl_private.h"  // a label's offset (lv_label_t), which a rolling line's soft edges follow
#include "screen_motion.h"
#include "theme.h"
#include "ui_scale.h"

namespace rolling_line {

// Each round of a rolling text eases in and out (dev): it starts gently, is quickest in the middle and slows down to
// stand still where it began, instead of LVGL's even pace that starts and stops with a jolt. LVGL makes the scroll's
// animation anew whenever the text or the label's size changes, always even (lv_label.c takes only the delays from the
// style's template, not the curve), so the curve is put on the running one each time the label is about to draw: the
// moment a new one shows its first step. The circular scroll is the only animation LVGL runs on a label itself (from 0
// to minus its width and a gap); anything else is left alone.
inline void ease(lv_event_t *e) {
  auto *label = static_cast<lv_obj_t *>(lv_event_get_target(e));
  lv_anim_t *a = lv_anim_get(label, nullptr);
  if (!a || a->start_value != 0 || a->end_value >= 0 || a->path_cb == lv_anim_path_ease_in_out) return;
  a->path_cb = lv_anim_path_ease_in_out;
  // A roll under way that LVGL made anew (a style refreshed around it, as a press of the card does) has its offset on
  // the even pace: drawn so, the words jumped for one frame. They stand where the curve has them, in this frame
  // already.
  if (a->act_time > 0) reinterpret_cast<lv_label_t *>(label)->offset.x = lv_anim_path_ease_in_out(a);
}

// A soft edge (dev, 11-29): a band in the colour of the ground a part stands on, solid at the edge and clear inwards,
// drawn over the part so it fades out there instead of being cut. No layer, no mask, no object: one line of a pixel
// a step, each at its own share. A gradient rectangle whose stops go from solid to clear did it in one draw, but on the
// 16 bits a panel takes LVGL rounds that blend down, and the band was a step darker than the card it fades into: a dark
// edge at both sides of every graph (12-09, tools/render/graph_study.py). `from_edge`: solid at the area's first side
// (left, or top), clear at its last. A graph's sides fade with it too (tile_widgets_lvgl.h).
inline void soft_edge(lv_layer_t *layer, const lv_area_t &area, lv_color_t ground, lv_grad_dir_t dir, bool from_edge) {
  if (area.x2 < area.x1 || area.y2 < area.y1) return;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = ground;
  const bool across = dir == LV_GRAD_DIR_HOR;
  const int32_t length = across ? area.x2 - area.x1 + 1 : area.y2 - area.y1 + 1;
  for (int32_t i = 0; i < length; ++i) {
    const int32_t share = 255 * (2 * i + 1) / (2 * length);  // clear at the far side, solid at the near one
    d.bg_opa = static_cast<lv_opa_t>(from_edge ? 255 - share : share);
    if (d.bg_opa <= LV_OPA_MIN) continue;
    const lv_area_t piece = across ? lv_area_t{area.x1 + i, area.y1, area.x1 + i, area.y2}
                                   : lv_area_t{area.x1, area.y1 + i, area.x2, area.y1 + i};
    lv_draw_rect(layer, &d, &piece);
  }
}

// The width of a soft edge: about 3 mm on every glass.
inline int soft_edge_width() { return ui::px(ui::large() ? 24 : 16); }

// ---- What a line stands on ----
// A line's band is drawn in one colour, so it needs a plain ground under the whole line: a card, a capsule, the page.
// On a picture, a gradient or a part that covers it only half, a band would be a pale smear where there was a clean
// cut, so such a line keeps its cut.
enum class Under : uint8_t { NOTHING, PLAIN, MIXED };
inline Under part_under(lv_obj_t *o, const lv_area_t &line, lv_color_t &ground);
// What `o` itself paints under `line`.
inline Under painted(lv_obj_t *o, const lv_area_t &line, lv_color_t &ground) {
  lv_area_t r;
  lv_obj_get_coords(o, &r);
  if (r.x1 > line.x2 || line.x1 > r.x2 || r.y1 > line.y2 || line.y1 > r.y2) return Under::NOTHING;
#if LV_USE_IMAGE
  if (lv_obj_check_type(o, &lv_image_class)) return Under::MIXED;
#endif
  if (lv_obj_get_style_bg_image_src(o, LV_PART_MAIN)) return Under::MIXED;
  const lv_opa_t opa = lv_obj_get_style_bg_opa(o, LV_PART_MAIN);
  if (opa <= LV_OPA_MIN) return Under::NOTHING;
  // A line that reaches into a rounded corner is not wholly on it: a straight band would draw the corner square.
  const int corner = std::min<int>(lv_obj_get_style_radius(o, LV_PART_MAIN),
                                   std::min(lv_area_get_width(&r), lv_area_get_height(&r)) / 2);
  const bool straight = line.y1 >= r.y1 + corner && line.y2 <= r.y2 - corner;
  const int in = straight ? 0 : corner * 3 / 10;  // a corner's arc is this far in on its diagonal
  const bool whole = r.x1 + in <= line.x1 && line.x2 <= r.x2 - in && r.y1 <= line.y1 && line.y2 <= r.y2;
  if (opa < LV_OPA_MAX || !whole || lv_obj_get_style_bg_grad_dir(o, LV_PART_MAIN) != LV_GRAD_DIR_NONE)
    return Under::MIXED;
  ground = lv_obj_get_style_bg_color(o, LV_PART_MAIN);
  return Under::PLAIN;
}

// What a part drawn before the line paints under it: its topmost child first, then itself.
inline Under part_under(lv_obj_t *o, const lv_area_t &line, lv_color_t &ground) {
  if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return Under::NOTHING;
  for (uint32_t i = lv_obj_get_child_count(o); i-- > 0;)
    if (const Under under = part_under(lv_obj_get_child(o, i), line, ground); under != Under::NOTHING) return under;
  return painted(o, line, ground);
}

// The ground under a label from what LVGL draws there: the parts before it, each from its topmost child down, then
// its parent, and so on up. True with `ground` set when it is one plain colour under the whole line.
inline bool drawn_under(lv_obj_t *label, lv_color_t &ground) {
  lv_area_t line;
  lv_obj_get_coords(label, &line);
  for (lv_obj_t *o = label, *parent; (parent = lv_obj_get_parent(o)); o = parent) {
    for (int32_t i = lv_obj_get_index(o); i-- > 0;)
      if (const Under under = part_under(lv_obj_get_child(parent, i), line, ground); under != Under::NOTHING)
        return under == Under::PLAIN;
    if (const Under under = painted(parent, line, ground); under != Under::NOTHING) return under == Under::PLAIN;
  }
  return false;
}

// ---- The soft ends ----
// A rolling line ends softly at both sides (dev, 11-29), as a phone's does: while it stands still in its reading pause
// only its end fades, where the words go on past the line; once it rolls its start fades too, the band growing in as
// the words leave their place and going again as they come back to it, so no letter pops in or out. A line that fits
// has no animation and so no band. The roll is LVGL's own: its offset is the label's, its round the animation's.
// `find` says what the line stands on (drawn_under, or a part's own rule), false to keep its clean cut. Drawn in the
// look of the card the label stands in (theme::LookOf), as every draw callback is (tests/test_card_look.py).
template <class Ground>
inline void edges(lv_event_t *e, Ground find) {
  auto *label = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  theme::LookOf look(label);
  lv_anim_t *a = lv_anim_get(label, nullptr);
  lv_color_t ground;
  if (!a || a->start_value != 0 || a->end_value >= 0 || !theme::shades() || !find(label, ground)) return;
  const int band = soft_edge_width(), distance = -a->end_value;
  const int shift = std::clamp<int>(-reinterpret_cast<lv_label_t *>(label)->offset.x, 0, distance);
  lv_area_t r;
  lv_obj_get_coords(label, &r);
  if (lv_area_get_width(&r) < 3 * band) return;
  auto *layer = lv_event_get_layer(e);
  const int lead = std::min({shift, distance - shift, band});
  if (lead > 0) soft_edge(layer, {r.x1, r.y1, r.x1 + lead - 1, r.y2}, ground, LV_GRAD_DIR_HOR, true);
  soft_edge(layer, {r.x2 - band + 1, r.y1, r.x2, r.y2}, ground, LV_GRAD_DIR_HOR, false);
}

// The soft ends of a line on whatever LVGL draws under it.
inline void edges_drawn_under(lv_event_t *e) { edges(e, drawn_under); }

// ---- Rolling ----
struct Roll {
  // A pause at the start of each round to read the words, and a calm pace (a name, a title); off: LVGL's own pace and
  // no pause, for a line that is read at a glance as it passes.
  bool reading_pause = true;
  // False: the line ends in dots for now (a picture still on its way under it); a later call with true rolls it.
  bool ready = true;
  // The draw callback of its soft ends: edges_drawn_under, or a part's own that calls edges() with its rule.
  // Each has its setter below, so a call says only what differs: roll(label, Roll().when(ready).ends(card_edges)).
  lv_event_cb_t edges = edges_drawn_under;
  Roll &at_glance() {
    reading_pause = false;
    return *this;
  }
  Roll &when(bool now) {
    ready = now;
    return *this;
  }
  Roll &ends(lv_event_cb_t draw) {
    edges = draw;
    return *this;
  }
};

// Let `label` roll by when it is wider than its room, from now on: a text set later rolls or stands by the same rule.
// Called again it changes nothing, so a part that lays itself out anew may call it each time.
inline void roll(lv_obj_t *label, const Roll &how = {}) {
  if (!label) return;
  const lv_event_cb_t edges = how.edges;
  // A line that rolls is motion: on a still glass it is cut with dots.
  if (!how.ready || screen_motion::still()) {
    lv_obj_remove_event_cb(label, edges);
    if (lv_label_get_long_mode(label) != LV_LABEL_LONG_DOT) lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    return;
  }
  if (lv_label_get_long_mode(label) == LV_LABEL_LONG_SCROLL_CIRCULAR) return;
  if (how.reading_pause) {
    static const lv_anim_t timing = []() {
      lv_anim_t a;
      lv_anim_init(&a);
      lv_anim_set_delay(&a, 1400);
      lv_anim_set_repeat_delay(&a, 1800);
      lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
      return a;
    }();
    lv_obj_set_style_anim(label, &timing, 0);
    lv_obj_set_style_anim_duration(label, lv_anim_speed(ui::px(24)), 0);
  }
  // Once per label: a label that rolled before already eases.
  lv_obj_remove_event_cb(label, ease);
  lv_obj_add_event_cb(label, ease, LV_EVENT_DRAW_MAIN_BEGIN, nullptr);
  lv_obj_remove_event_cb(label, edges);
  lv_obj_add_event_cb(label, edges, LV_EVENT_DRAW_POST, nullptr);
  // LVGL cancels the old animation when long mode is assigned, even unchanged.
  lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
}

}  // namespace rolling_line
