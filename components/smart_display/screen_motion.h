#pragma once
// Motion: the one layer the UI asks for anything that moves or changes over the whole glass (docs/MOTION.md). A card,
// the Dock or a plugin says what happens (an overlay shows, a sheet is let go) and this layer
// picks how this screen does it. It knows LVGL's objects, the glass and the capability record; nothing of a board, a
// chip or what an overlay holds.
//
// The hard rule: a screen has motion only when hw::caps().motion says so (hw.h: a full-tier screen with a frame buffer
// a task may write). Every other screen, the CYD first, gets the plain LVGL way from the same calls, with no cost in
// time and none it could avoid in flash. A new board takes its side of the rule from its hardware, never by name.
//
// The blocks:
//   show / hide   an overlay with a card over a dimmed page: the card first and whole, then the page dims around it on
//                 the glass itself (glass::veil), and the way back in the same order
//   dim           the dim alone, for an overlay that moves its own part (the Dock's drawer)
//   settle        what a finger let go travels on at the finger's speed and comes to rest (sheet_motion.h)
// The sums are pure (glass.h, sheet_motion.h; tests/test_sheet_motion.cpp); the rule is hw.h's (tests/test_hw.cpp).
#include <algorithm>
#include <cstdint>
#include <functional>

#include "dissolve.h"
#include "glass.h"
#include "glass_kind.h"
#include "hw.h"
#include "lvgl.h"
#include "sheet_motion.h"
#ifdef USE_ESP32
#include "esphome/core/helpers.h"  // HighFrequencyLoopRequester
#endif

namespace screen_motion {

// The rule, in one place.
inline bool able() { return hw::caps().motion; }

// ---- A still glass ----
// The other end of the same rule (hw.h, docs/PAPER.md "A still glass"): a glass of ink prints, and a print takes a
// part of a second, so nothing on it moves. Whoever draws again by itself, once a second or once a frame, asks still()
// and does it at a pace a print keeps up with (still_glass.h) or not at all.
GLASS_KIND_ANSWER bool still() { return glass_kind::still(); }
// The editor shows a page nobody points at as a picture (web/wasm: preview_still): what would move stands at its first
// drawing, so the picture is the same each time. A screen never holds.
inline bool held = false;
// Whether what moves by itself stands: a still glass, or a picture being taken.
inline bool rests() { return held || still(); }
// For the next `ms` the main loop takes no rest between two rounds. It rests until 16 ms after it began and LVGL draws
// every 16 ms, so a round a hair early left the drawing to the next: a drawing of 5 ms reached a D1001's glass 42 times
// a second, and 61 times without the rest (the Dock's own log). A timer ends it, so a movement that is
// stopped halfway keeps no loop awake.
inline void hurry(uint32_t ms) {
#ifdef USE_ESP32
  static esphome::HighFrequencyLoopRequester loop;
  static uint32_t ends = 0;
  static lv_timer_t *watch = nullptr;
  const uint32_t now = lv_tick_get(), until = now + ms;
  if (!watch) {
    watch = lv_timer_create(
        [](lv_timer_t *t) {
          if (static_cast<int32_t>(ends - lv_tick_get()) > 0) return;
          loop.stop();
          lv_timer_pause(t);
        },
        50, nullptr);
    ends = until;
  } else if (lv_timer_get_paused(watch) || static_cast<int32_t>(until - ends) > 0) {
    ends = until;
  }
  loop.start();
  lv_timer_resume(watch);
#endif
}

// What an eye follows from one place to another is over within a second; what runs for ever, or creeps, can do without.
constexpr uint32_t FOLLOWED_MS = 1000;

// An animation, started the way this glass does it: LVGL's own on a glass that is lit. On a still glass it does not
// run: what would run for ever (a heartbeat, a ring that turns) is left standing as it was made, and what would end
// stands at its end at once, with its last call made, so whatever the end hides or opens still happens. An animation
// that keeps time for something (a key held long enough) is not motion and is started with LVGL's own call.
inline void start(lv_anim_t *a) {
  if (!still()) {
    const uint32_t ms = a->duration + lv_anim_get_delay(a);
    if (a->repeat_cnt != LV_ANIM_REPEAT_INFINITE && ms <= FOLLOWED_MS) hurry(ms + 50);
    lv_anim_start(a);
    return;
  }
  if (a->repeat_cnt == LV_ANIM_REPEAT_INFINITE) return;
  // One that goes there and back rests where it began.
  const int32_t rest = a->reverse_duration ? a->start_value : a->end_value;
  if (a->exec_cb) {
    lv_anim_delete(a->var, a->exec_cb);
    a->exec_cb(a->var, rest);
  }
  if (a->custom_exec_cb) a->custom_exec_cb(a, rest);
  if (a->completed_cb) a->completed_cb(a);
}

// ---- An overlay over a dimmed page ----
// What LVGL is told while the pixels already show it: it draws nothing for this, and whatever changes later is drawn
// under the dim as it should be.
template <typename Change>
inline void quietly(lv_obj_t *over, Change &&change) {
  auto *display = lv_obj_get_display(over);
  lv_display_enable_invalidation(display, false);
  change();
  lv_display_enable_invalidation(display, true);
}

// The room LVGL draws for `o`, which is what the dim keeps off: its place through the display's own rounding (ESPHome's
// draw_rounding, as glass_core.cpp's rooms go through it), because that is the area LVGL redraws when the card is
// invalidated. A card on an odd pixel has a rim of a pixel around it that LVGL drew, dim and all; with the card's bare
// place kept, the veil dimmed that rim a second time and it stood as a dark line around the card (a Guition 10.1,
// 2026-11-22).
inline glass::Rect room_of(lv_obj_t *o) {
  lv_obj_update_layout(lv_obj_get_screen(o));
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  lv_display_send_event(lv_obj_get_display(o), LV_EVENT_INVALIDATE_AREA, &a);
  return {a.x1, a.y1, lv_area_get_width(&a), lv_area_get_height(&a)};
}

// What lies over the overlay was darkened with the rest: LVGL draws it again.
inline void redraw_above(lv_obj_t *over) {
  auto *parent = lv_obj_get_parent(over);
  for (uint32_t i = lv_obj_get_index(over) + 1; i < lv_obj_get_child_count(parent); ++i)
    lv_obj_invalidate(lv_obj_get_child(parent, i));
  for (uint32_t i = 0; i < lv_obj_get_child_count(lv_layer_sys()); ++i)
    lv_obj_invalidate(lv_obj_get_child(lv_layer_sys(), i));
}

// Whether the dim can go on the glass now: this screen has motion, and nothing else writes the glass.
inline bool dims() { return able() && glass::veilable(); }
// The dim of `over`'s colour at `opa` goes on the glass or comes off it, all of it but `keep`; false, with nothing
// done, when it cannot. The caller tells LVGL (quietly).
inline bool dim(lv_obj_t *over, lv_opa_t opa, const glass::Rect &keep, bool on) {
  dissolve::finish();  // a picture on its way into the next stands first: its steps would paint over the dim
  if (!able() || !glass::veil(keep, lv_color_to_u16(lv_obj_get_style_bg_color(over, LV_PART_MAIN)), opa, on))
    return false;
  redraw_above(over);
  return true;
}

// What was invalidated is drawn now, and nothing else. lv_refr_now first runs every animation, and what moves on the
// page (a weather icon) then joins the drawing: under an overlay that LVGL already knows and the glass does not yet
// show, that part got the scrim here and the dim after it, a dark block beside a news article (a Guition 10.1,
// 2026-12-27).
inline void draw_only(lv_display_t *display) { lv_display_refr_timer(lv_display_get_refr_timer(display)); }

// A hidden layer over the whole glass, with `card` on it, shows. The card first and whole, drawn at once by LVGL over
// what will be dim, and then the glass dims around it: the dim takes longer than a frame and a card drawn after it
// comes in pieces of it.
inline void show(lv_obj_t *over, lv_obj_t *card) {
  if (!lv_obj_has_flag(over, LV_OBJ_FLAG_HIDDEN)) return;
  dissolve::finish();  // a picture on its way into the next stands before the card comes over it
  if (!dims()) {
    lv_obj_remove_flag(over, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  // What LVGL still has to draw is drawn first, with the overlay still hidden. A wake from standby leaves it the whole
  // screen (the sheet that took the waking tap goes); drawn after the overlay is revealed, that redraw carried the
  // overlay's own scrim over the whole glass, and the dim laid on the glass then darkened the page a second time (an
  // alert that arrived in standby, a Guition 10.1 in the light look, 2026-11-24). With nothing left to draw this is
  // free.
  lv_refr_now(lv_obj_get_display(over));
  lv_obj_update_layout(
      over);  // what it holds has its place, so LVGL has nothing of it to draw over the whole glass later
  quietly(over, [&] { lv_obj_remove_flag(over, LV_OBJ_FLAG_HIDDEN); });
  lv_obj_invalidate(card);
  draw_only(lv_obj_get_display(over));
  if (!dim(over, lv_obj_get_style_bg_opa(over, LV_PART_MAIN), room_of(card), true)) lv_obj_invalidate(over);
}

// The way back in the same order: the card goes first, whole, then the page comes back bright around where it stood.
// LVGL's redraw of the whole glass that follows puts the last bits of each colour right, and the eye has nothing to see
// in it.
inline void hide(lv_obj_t *over, lv_obj_t *card) {
  if (lv_obj_has_flag(over, LV_OBJ_FLAG_HIDDEN)) return;
  if (!dims()) {
    lv_obj_add_flag(over, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  const glass::Rect room = room_of(card);
  const lv_opa_t opa = lv_obj_get_style_bg_opa(over, LV_PART_MAIN);
  auto *display = lv_obj_get_display(over);
  quietly(over, [&] { lv_obj_add_flag(over, LV_OBJ_FLAG_HIDDEN); });
  lv_area_t area = {room.x, room.y, room.x + room.w - 1, room.y + room.h - 1};
  lv_obj_invalidate_area(lv_display_get_screen_active(display), &area);
  draw_only(display);
  dim(over, opa, room, false);
  lv_obj_invalidate(lv_display_get_screen_active(display));
}

// ---- What a finger let go ----
// `o` goes from `from` to `to` through `set`, starting at `speed` (px a second, towards `to` positive) and coming to
// rest there: `full` is the whole way such a part can go, and the time lies between `shortest` and the share of
// `longest` that the part left is of it. Plain LVGL, so every screen has it.
inline int32_t settled_at(const lv_anim_t *a) {
  return sheet_motion::at(a->start_value, a->end_value, static_cast<int32_t>(reinterpret_cast<intptr_t>(a->user_data)),
                          a->act_time, a->duration);
}

inline void settle(lv_obj_t *o, lv_anim_exec_xcb_t set, int32_t from, int32_t to, int speed, int full,
                   uint32_t shortest, uint32_t longest, lv_anim_completed_cb_t done = nullptr) {
  const auto s = sheet_motion::settle(std::abs(to - from), speed, full, shortest, longest);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, o);
  lv_anim_set_exec_cb(&a, set);
  lv_anim_set_values(&a, from, to);
  lv_anim_set_duration(&a, s.ms);
  lv_anim_set_path_cb(&a, settled_at);
  lv_anim_set_user_data(&a, reinterpret_cast<void *>(static_cast<intptr_t>(s.lead)));
  if (done) lv_anim_set_completed_cb(&a, done);
  set(o, from);
  start(&a);  // on a still glass the sheet stands at its end at once (start)
}

}  // namespace screen_motion
