// The dissolve (dissolve.h). Two looks of one rectangle are taken as the panel has them: the one on the glass now, read
// from the frame buffer, and the next, drawn by LVGL beside the glass (a snapshot) and turned as the panel is. From then
// on every step is one mix of the two by the PPA straight into the frame buffer, a few milliseconds, and LVGL draws
// nothing. It was told of the change quietly, so when the last step stands, the glass holds what LVGL thinks it holds.
//
// LVGL stays the owner of the glass. What it has to draw within the rectangle meanwhile (a name that rolls on the page
// under a screensaver, the clock's next minute) waits for the end, a second at most, and is drawn then. What changes the
// picture itself ends the dissolve at the next step, and LVGL draws the whole rectangle: something comes over it (an
// alert, a card), it moves (a page that turns), it goes (a finger that wakes the screen).
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "dissolve.h"
#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#include "picture_engine.h"
#if (defined(PICTURE_ENGINE_P4) || defined(PICTURE_ENGINE_S3)) && defined(SCREEN_PICTURES) && defined(USE_SD_CARD) && LV_USE_SNAPSHOT
#include <algorithm>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include "esphome/core/log.h"
#include "glass.h"
#include "screen_motion.h"

namespace dissolve {

static const char *const TAG = "dissolve";
constexpr size_t LINE = 128;                 // a cache line of the P4's PSRAM: what the PPA writes starts and ends on one
#if defined(PICTURE_ENGINE_P4)
constexpr size_t SPARE = 2u << 20;           // what it leaves free in PSRAM for everything else of the screen
#else
constexpr size_t SPARE = 512u << 10;
#endif
constexpr int ALL = 255;

static struct {
  bool running = false;
  lv_area_t area{};                          // as LVGL lays the screen out
  glass::Rect place{};                       // the same on the panel
  uint8_t *from = nullptr, *to = nullptr;    // RGB565, place.w x place.h, as the panel lies
  size_t bytes = 0;
  uint32_t steps = 0, took_us = 0, most_us = 0, dry = 0;
  int64_t began = 0;
  lv_obj_t *part = nullptr, *within = nullptr;
  uint32_t over = 0;                         // what lies over the part, as one number (laid_over)
  bool missed = false;                       // LVGL had something to draw in the rectangle
} now;
static picture_engine::Client copier = nullptr, mixer = nullptr;
static bool watching = false, rendering = false;

static uint8_t *memory(size_t bytes) {
  return static_cast<uint8_t *>(heap_caps_aligned_alloc(LINE, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}
static void gone(lv_event_t *);
// It is over. `draw`: the glass does not hold the next look, so LVGL draws it; it does so too when it had something to
// draw here meanwhile.
static void end(bool draw) {
  if (!now.running) return;
  now.running = false;
  lv_anim_delete(&now, nullptr);
  if (now.part) lv_obj_remove_event_cb(now.part, gone);
  now.part = now.within = nullptr;
  heap_caps_free(now.from);
  heap_caps_free(now.to);
  now.from = now.to = nullptr;
  const lv_area_t area = now.area;
  if (draw || now.missed) lv_obj_invalidate_area(lv_screen_active(), &area);
  ESP_LOGD(TAG, "%dx%d: %u steps in %u ms, %u us each, %u at most, the panel ran dry %u times%s%s", now.place.w, now.place.h,
           (unsigned) now.steps, (unsigned) ((esp_timer_get_time() - now.began) / 1000),
           (unsigned) (now.steps ? now.took_us / now.steps : 0), (unsigned) now.most_us, (unsigned) (glass::misses() - now.dry),
           draw ? ", broken off" : "", now.missed ? ", LVGL waited" : "");
}
static void gone(lv_event_t *) {
  now.part = now.within = nullptr;  // it is being deleted: nothing of it is touched any more
  end(true);
}
// Everything visible that lies over the part, as one number: which objects, and where. Their words are not in it.
static uint32_t laid_over(lv_obj_t *part) {
  uint32_t sum = 2166136261u;
  const auto add = [&sum](uint32_t v) { sum = (sum ^ v) * 16777619u; };
  const auto all = [&add](lv_obj_t *parent, uint32_t from) {
    for (uint32_t i = from; i < lv_obj_get_child_count(parent); ++i) {
      lv_obj_t *o = lv_obj_get_child(parent, static_cast<int32_t>(i));
      if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) continue;
      lv_area_t a;
      lv_obj_get_coords(o, &a);
      add(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(o)));
      add(static_cast<uint32_t>(a.x1) << 16 ^ static_cast<uint32_t>(a.y1));
      add(static_cast<uint32_t>(a.x2) << 16 ^ static_cast<uint32_t>(a.y2));
    }
  };
  lv_obj_t *root = part;
  for (lv_obj_t *parent = lv_obj_get_parent(root); parent; root = parent, parent = lv_obj_get_parent(root))
    all(parent, lv_obj_get_index(root) + 1);
  if (root != lv_layer_top() && root != lv_layer_sys()) all(lv_layer_top(), 0);
  if (root != lv_layer_sys()) all(lv_layer_sys(), 0);
  return sum;
}
// Whether `o`, or anything in it, paints within `area`. An object without a ground, a rim or words paints nothing itself.
static bool paints(lv_obj_t *o, const lv_area_t &area) {
  if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) || lv_obj_get_style_opa(o, LV_PART_MAIN) <= LV_OPA_MIN) return false;
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  const bool over = a.x1 <= area.x2 && a.x2 >= area.x1 && a.y1 <= area.y2 && a.y2 >= area.y1;
  if (over && (!lv_obj_check_type(o, &lv_obj_class) || lv_obj_get_style_bg_opa(o, LV_PART_MAIN) > LV_OPA_MIN ||
               (lv_obj_get_style_border_width(o, LV_PART_MAIN) > 0 && lv_obj_get_style_border_opa(o, LV_PART_MAIN) > LV_OPA_MIN)))
    return true;
  if (!over && !lv_obj_has_flag(o, LV_OBJ_FLAG_OVERFLOW_VISIBLE)) return false;
  for (uint32_t i = 0; i < lv_obj_get_child_count(o); ++i)
    if (paints(lv_obj_get_child(o, static_cast<int32_t>(i)), area)) return true;
  return false;
}
// Whether something lies over the part that `within` does not hold: a screensaver, a card, an alert. The mix goes past
// LVGL straight onto the glass, so a photo on the page under a screensaver came through it (2026-12-12).
static bool covered(lv_obj_t *within, const lv_area_t &area) {
  const auto over = [&area](lv_obj_t *parent, uint32_t from) {
    for (uint32_t i = from; i < lv_obj_get_child_count(parent); ++i)
      if (paints(lv_obj_get_child(parent, static_cast<int32_t>(i)), area)) return true;
    return false;
  };
  lv_obj_t *root = within;
  for (lv_obj_t *parent = lv_obj_get_parent(root); parent; root = parent, parent = lv_obj_get_parent(root))
    if (over(parent, lv_obj_get_index(root) + 1)) return true;
  if (root == lv_layer_sys()) return false;
  if (root != lv_layer_top() && (root != lv_screen_active() || over(lv_layer_top(), 0))) return true;
  return over(lv_layer_sys(), 0);
}
// Whether the part still lies where it lay, with the same over it.
static bool stands_still() {
  lv_area_t a;
  lv_obj_get_coords(now.part, &a);
  return a.x1 == now.area.x1 && a.y1 == now.area.y1 && a.x2 == now.area.x2 && a.y2 == now.area.y2 && lv_obj_is_visible(now.part) &&
         laid_over(now.part) == now.over;
}

// The whole picture at `by` of it, straight onto the glass.
static bool copy(const void *in, int in_w, int in_h, const glass::Rect &block, int turn, void *out, size_t out_bytes, int out_w,
                 int out_h, int x, int y, bool swap = false) {
  picture_engine::Block b;
  b.in = in, b.in_w = in_w, b.in_rows = in_h, b.bx = block.x, b.by = block.y, b.bw = block.w, b.bh = block.h;
  b.out = out, b.out_size = out_bytes, b.out_w = out_w, b.out_h = out_h, b.x = x, b.y = y;
  b.turn = turn;
  b.swap = swap;
  return picture_engine::blit(copier, b) == 0;
}
static bool stand() {  // the next look, to the bit
  const glass::Panel p = glass::panel();
  return copy(now.to, now.place.w, now.place.h, {0, 0, now.place.w, now.place.h}, 0, glass::frame_buffer(),
              static_cast<size_t>(p.w) * p.h * 2, p.w, p.h, now.place.x, now.place.y, p.swapped);
}
static void step(void *, int32_t by) {
  if (!now.running) return;
  // A stream took the glass, the screen went dark, or the picture is not alone there any more.
  if (!glass::veilable() || !stands_still()) return end(true);
  const int64_t from = esp_timer_get_time();
  const glass::Panel p = glass::panel();
  picture_engine::Mix m;
  m.from = now.from, m.to = now.to, m.w = now.place.w, m.h = now.place.h, m.by = by;
  m.out = glass::frame_buffer(), m.out_size = static_cast<size_t>(p.w) * p.h * 2, m.out_w = p.w, m.out_h = p.h;
  m.x = now.place.x, m.y = now.place.y, m.swap = p.swapped;
  glass::hold();
  const bool done = by >= ALL ? stand() : picture_engine::mix(mixer, m) == 0;
  glass::release();
  const auto us = static_cast<uint32_t>(esp_timer_get_time() - from);
  ++now.steps;
  now.took_us += us;
  now.most_us = std::max(now.most_us, us);
  if (!done || by >= ALL) end(!done);
}

void finish() {
  if (now.running) step(nullptr, ALL);
}

// LVGL wants to draw in the rectangle. Wholly within it, that waits: LVGL draws one corner pixel instead, which the next
// step paints over. Across its edge something moves or comes over it: the dissolve ends and LVGL draws all of it.
static void drawn_over(lv_event_t *e) {
  // While it renders LVGL sends this event too, for an area of no place: it asks how many rows a driver takes at a time
  // (get_max_row). An answer of ours would cut its drawing into slivers.
  if (!now.running || rendering) return;
  auto *area = static_cast<lv_area_t *>(lv_event_get_param(e));
  const lv_area_t &mine = now.area;
  if (!area || area->x1 > mine.x2 || area->x2 < mine.x1 || area->y1 > mine.y2 || area->y2 < mine.y1) return;
  if (area->x1 >= mine.x1 && area->y1 >= mine.y1 && area->x2 <= mine.x2 && area->y2 <= mine.y2) {
    now.missed = true;
    *area = {mine.x1, mine.y1, mine.x1 + 1, mine.y1 + 1};
    return;
  }
  *area = {std::min(area->x1, mine.x1), std::min(area->y1, mine.y1), std::max(area->x2, mine.x2), std::max(area->y2, mine.y2)};
  end(false);
}

// Both looks taken and the change made. False when the change still has to be drawn (it is made in any case).
static bool take(lv_obj_t *part, lv_obj_t *within, const std::function<void()> &change) {
  const glass::Panel p = glass::panel();
  now.place = glass::on_panel({now.area.x1, now.area.y1, lv_area_get_width(&now.area), lv_area_get_height(&now.area)},
                              glass::turn(), p.w, p.h);
  now.bytes = (static_cast<size_t>(now.place.w) * now.place.h * 2 + LINE - 1) & ~(LINE - 1);
  if (!copier) copier = picture_engine::client();
  if (!mixer) mixer = picture_engine::mixer();
  const bool room = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > now.bytes * 3 + SPARE;
  now.from = copier && mixer && room ? memory(now.bytes) : nullptr;
  now.to = now.from ? memory(now.bytes) : nullptr;
  bool taken = false;
  if (now.to) {
    glass::hold();
    taken = copy(glass::frame_buffer(), p.w, p.h, now.place, 0, now.from, now.bytes, now.place.w, now.place.h, 0, 0, p.swapped);
    glass::release();
  }
  auto *display = lv_obj_get_display(part);
  // LVGL counts these: an "on" without its "off" would stay for good, and every quiet change of the firmware after it
  // (a turned page, another theme) would draw. Only in pairs, then.
  if (taken) lv_display_enable_invalidation(display, false);
  change();
  lv_obj_update_layout(part);
  lv_draw_buf_t *next = taken ? lv_snapshot_take(within, LV_COLOR_FORMAT_RGB565) : nullptr;
  if (taken) lv_display_enable_invalidation(display, true);
  bool ready = false;
  if (next) {
    // A snapshot holds the object and what it draws around itself, as far on every side.
    lv_area_t box;
    lv_obj_get_coords(within, &box);
    const int around = (static_cast<int>(next->header.w) - lv_area_get_width(&box)) / 2;
    glass::hold();
    ready = copy(next->data, next->header.stride / 2, next->header.h,
                 {now.area.x1 - box.x1 + around, now.area.y1 - box.y1 + around, lv_area_get_width(&now.area),
                  lv_area_get_height(&now.area)},
                 glass::turn(), now.to, now.bytes, now.place.w, now.place.h, 0, 0);
    glass::release();
    lv_draw_buf_destroy(next);
  }
  if (!ready) {
    heap_caps_free(now.from);
    heap_caps_free(now.to);
    now.from = now.to = nullptr;
    lv_obj_invalidate(part);
  }
  return ready;
}

void run(lv_obj_t *part, lv_obj_t *within, uint32_t ms, const std::function<void()> &change) {
  finish();
#if defined(PICTURE_ENGINE_S3)
  if (glass::turn()) ms = 0;  // this engine copies and mixes, it does not turn
#endif
  if (!ms || !screen_motion::able() || !glass::veilable()) {
    change();
    return;
  }
  auto *display = lv_obj_get_display(part);
  if (!watching) {
    lv_display_add_event_cb(display, drawn_over, LV_EVENT_INVALIDATE_AREA, nullptr);
    lv_display_add_event_cb(display, [](lv_event_t *) { rendering = true; }, LV_EVENT_RENDER_START, nullptr);
    lv_display_add_event_cb(display, [](lv_event_t *) { rendering = false; }, LV_EVENT_RENDER_READY, nullptr);
    watching = true;
  }
  lv_refr_now(display);  // what LVGL still had to draw is on the glass, so the look read from it is whole
  lv_obj_update_layout(part);
  lv_obj_get_coords(part, &now.area);
  // Only a part that lies on the glass whole, with nothing over it: one half out of sight (a page on its way) or under a
  // screensaver changes at once, and LVGL draws what of it is to be seen.
  if (!lv_obj_is_visible(part) || covered(within, now.area) || now.area.x1 < 0 || now.area.y1 < 0 || now.area.x2 >= lv_display_get_horizontal_resolution(display) ||
      now.area.y2 >= lv_display_get_vertical_resolution(display)) {
    change();
    return;
  }
  const int64_t from = esp_timer_get_time();
  if (!take(part, within, change)) return;
  ESP_LOGD(TAG, "both looks taken in %d ms", static_cast<int>((esp_timer_get_time() - from) / 1000));
  now.steps = now.took_us = now.most_us = 0;
  now.dry = glass::misses();
  now.began = esp_timer_get_time();
  now.missed = false;
  now.part = part;
  now.within = within;
  now.over = laid_over(part);
  lv_obj_add_event_cb(part, gone, LV_EVENT_DELETE, nullptr);
  now.running = true;
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, &now);
  lv_anim_set_values(&a, 1, ALL);
  lv_anim_set_duration(&a, ms);
  lv_anim_set_exec_cb(&a, step);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
  screen_motion::start(&a);
}

}  // namespace dissolve
#else
namespace dissolve {
void run(lv_obj_t *, lv_obj_t *, uint32_t, const std::function<void()> &change) { change(); }
void finish() {}
}  // namespace dissolve
#endif
