// The pictures of the covers drawn as a window (module cover_window, docs/COVERS.md): the palette of a style, the
// memory of a picture and its way to LVGL. The pixels are cover_scene.h's.
//
// One picture a window: what stands still behind the cover, worked out once (a few tens of milliseconds) and kept in
// PSRAM until its object goes. The cover is laid over it as LVGL draws.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#ifndef ESP_SCREEN_HOST
#include "esphome/core/defines.h"
#endif
#ifdef SD_MOD_COVER_WINDOW
#ifndef ESP_SCREEN_HOST
#include "esphome/core/log.h"
#include "esphome/core/hal.h"
#endif
#ifdef USE_ESP32
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "psram_task.h"
// The loops over the pixels are most of what a moving cover costs: this unit is built for speed.
#pragma GCC optimize("O2")
#endif
#include "cover_scene.h"
#include "module_cover_window.h"
#include "straight_paint.h"
#include "theme.h"
#include "ui_scale.h"

namespace cover_window {
using namespace cover_look;

struct Picture {
  cover_scene::Scene scene;
  uint16_t *now = nullptr;
  size_t room = 0;
  bool whole = false;  // `now` (only where LVGL's own pixels are others, copied()) shows `moment`
  cover_scene::Moment moment;
  lv_image_dsc_t image{};
  ~Picture() {
    if (now) {
      lv_image_cache_drop(&image);
      roomy::release(now);
    }
  }
};

static cover_scene::Palette palette(const Shown &s) {
  namespace tone = theme::scene;
  cover_scene::Palette p;
  const bool real = s.style == REAL;
  tone::View v = (real ? tone::SEEN : tone::DRAWN)[s.light];
  // In the dark look the day outside is a little quieter, so a window is no lamp on a dark page.
  if (theme::dark && s.light != NIGHT)
    for (uint32_t *c : {&v.high, &v.low, &v.far, &v.near, &v.orb, &v.cloud, &v.road})
      *c = theme::mix(*c, tone::UNLIT, real ? 214 : 205);
  p.high = v.high;
  p.low = v.low;
  p.far = v.far;
  p.near = v.near;
  p.orb = v.orb;
  p.cloud = v.cloud;
  p.road = v.road;
  p.lamp = tone::LAMP;
  const uint32_t own = s.kind == SHUTTER    ? tone::ALUMINIUM
                       : s.kind == GARAGE   ? tone::DOOR
                       : s.kind == GATE     ? tone::GATE
                       : s.kind == CASEMENT ? tone::PAINT
                                            : tone::CLOTH;
  if (real) {
    auto room = [&](uint32_t c) {
      return theme::dark ? theme::mix(c, tone::UNLIT, 188) : c;
    };  // a dark look is a dark room
    p.wall = room(tone::PLASTER);
    p.frame = room(tone::PAINT);
    p.cloth = room(s.fabric ? s.fabric : own);
    p.second = room(tone::CANVAS);
    p.metal = room(across(s.way) ? tone::STEEL : s.kind == SHUTTER ? tone::ALUMINIUM : tone::PAINT);
  } else {
    p.frame = theme::dark ? tone::FRAME_DARK : tone::FRAME;
    // A window's sash has the colour of the frame it swings in.
    const uint32_t cloth = s.fabric ? s.fabric : s.kind == CASEMENT ? p.frame : theme::ha::PURPLE;
    p.frame_low = theme::dark ? tone::FRAME_DARK_LOW : tone::FRAME_LOW;
    p.cloth = cloth;
    p.cloth_dark = theme::mix(cloth, tone::UNLIT, 165);
    p.cloth_light = theme::mix(cloth, tone::BRIGHT, 214);
    p.second = theme::dark ? tone::FRAME_LOW : tone::FRAME;
    p.metal = tone::ROD;
    p.metal_dark = tone::ROD_DARK;
    p.metal_light = tone::ROD_LIGHT;
  }
  return p;
}

static cover_scene::Spec spec_of(int w, int h, const Shown &s) {
  cover_scene::Spec spec;
  spec.w = w;
  spec.h = h;
  spec.radius = s.radius;
  spec.mm = ui::mm(10) / 10.0f;
  spec.kind = s.kind;
  spec.way = s.way;
  spec.light = s.light;
  spec.real = s.style == REAL;
  spec.ground = s.ground;
  spec.slats = s.slats;
  spec.colors = palette(s);
  return spec;
}

static Marks marks_of(const cover_scene::Geometry &g, Kind kind, Way way) {
  Marks m;
  m.track = g.track;
  m.middle = g.middle;
  m.gauge = g.gauge;
  m.gauge_from = g.glass.y;
  m.gauge_to = g.glass.bottom();
  if (across(way)) m.line_from = kind == GATE ? g.top : g.frame.y, m.line_to = kind == GATE ? g.hem : g.frame.bottom();
  else m.line_from = g.run.x, m.line_to = g.run.right();
  return m;
}

Marks marks(int w, int h, const Shown &s) { return marks_of(cover_scene::layout(spec_of(w, h, s)), s.kind, s.way); }

// Or as a picture of its own, for a layer with other pixels (the editor's preview draws in 32 bits).
static bool copied(Picture &p, lv_layer_t *layer, const lv_area_t &area, const cover_scene::Moment &m) {
  const int w = lv_area_get_width(&area), h = lv_area_get_height(&area);
  const size_t pixels = size_t(w) * h;
  if (p.room < pixels) {
    if (p.now) {
      lv_image_cache_drop(&p.image);
      roomy::release(p.now);
    }
    p.now = static_cast<uint16_t *>(roomy::allocate(pixels * 2));
    p.room = p.now ? pixels : 0;
    p.whole = false;
    if (!p.now) {
      p.scene.release();
      return false;
    }
  }
  if (!p.whole || !(m == p.moment)) {
    lv_image_cache_drop(&p.image);
    p.scene.paint(p.now, m);
    p.moment = m;
    p.whole = true;
  }
  p.image.header.magic = LV_IMAGE_HEADER_MAGIC;
  p.image.header.cf = LV_COLOR_FORMAT_RGB565;
  p.image.header.w = w;
  p.image.header.h = h;
  p.image.header.stride = w * 2;
  p.image.data = reinterpret_cast<const uint8_t *>(p.now);
  p.image.data_size = uint32_t(pixels * 2);
  lv_draw_image_dsc_t d;
  lv_draw_image_dsc_init(&d);
  d.src = &p.image;
  lv_draw_image(layer, &d, &area);
  return true;
}
#if defined(USE_ESP32) && !CONFIG_FREERTOS_UNICORE
// The view of a window worked out by both cores (cover_scene's Scene::split): every other row on the other core, in a
// task of its own while it runs, the rest here. A card's window of 656 by 416 on the 10-inch glass took 231 ms for its
// view on one core (2026-12-20). Where the task cannot start, this core does all of it.
struct Band {
  cover_scene::Scene::Rows fn = nullptr;
  void *ctx = nullptr;
  SemaphoreHandle_t done = nullptr;
  psram_task::Task task;
};

static Band band;
static void band_main(void *) {
  band.fn(band.ctx, 0, 2);
  const bool in_psram = psram_task::in_psram(band.task);
  xSemaphoreGive(band.done);
  psram_task::finish(in_psram);
}

static void both_cores(cover_scene::Scene::Rows fn, void *ctx) {
  if (!band.done) band.done = xSemaphoreCreateBinary();
  band.fn = fn;
  band.ctx = ctx;
  const BaseType_t other = xPortGetCoreID() == 0 ? 1 : 0;
  if (!band.done ||
      !psram_task::start(band.task, band_main, "cover_view", 4096, nullptr, uxTaskPriorityGet(nullptr), other)) {
    fn(ctx, 0, 1);
    return;
  }
  fn(ctx, 1, 2);
  xSemaphoreTake(band.done, portMAX_DELAY);
  psram_task::reap(band.task);
}
#endif
// The last picture whose window went, kept for the next one that asks for the same: a cover's card closed and opened
// again shows at once, without working its picture out anew (a 10-inch glass: 200 ms and more). One at most, the
// larger, and given up as soon as a picture finds no memory.
static Picture *spare = nullptr;
static void forget_spare() {
  delete spare;
  spare = nullptr;
}

bool draw(Picture *&p, lv_layer_t *layer, const lv_area_t &area, const Shown &s, Marks &marks) {
#ifdef USE_ESP32
  cover_scene::Scene::clock = [] { return uint32_t(esp_timer_get_time()); };
#if !CONFIG_FREERTOS_UNICORE
  cover_scene::Scene::split = both_cores;
#endif
#endif
  const int w = lv_area_get_width(&area), h = lv_area_get_height(&area);
  const auto spec = spec_of(w, h, s);
  if (!p && spare && spare->scene.back() && spare->scene.spec == spec) {
    p = spare;
    spare = nullptr;
  }
  if (!p) p = new Picture();
  if (p->scene.back() && p->scene.spec.ground != spec.ground) {
    auto same = spec;
    same.ground = p->scene.spec.ground;
    if (p->scene.spec == same) p->scene.reground(spec.ground), p->whole = false;
  }
  if (!p->scene.back() || !(p->scene.spec == spec)) {
#ifndef ESP_SCREEN_HOST
    const uint32_t from = esphome::millis();
#endif
    if (!p->scene.build(spec)) {
      if (!spare) return false;
      forget_spare();
      if (!p->scene.build(spec)) return false;
    }
    p->whole = false;
#ifndef ESP_SCREEN_HOST
    const auto &t = p->scene.took;
    ESP_LOGI("cover",
             "Window %dx%d made in %u ms, %u KB (memory %u, tables %u, wall %u, frame %u, view %u, the rest %u ms)", w,
             h, (unsigned) (esphome::millis() - from), (unsigned) (size_t(w) * h * 2 / 1024), (unsigned) (t[0] / 1000),
             (unsigned) (t[1] / 1000), (unsigned) (t[2] / 1000), (unsigned) (t[3] / 1000), (unsigned) (t[4] / 1000),
             (unsigned) (t[5] / 1000));
#endif
  }
  const cover_scene::Moment m{s.covered, s.tilt, s.velocity, s.phase, s.quick};
  if (!straight_paint::into(layer, area, [&](const rgb565::Into &into) { p->scene.paint(into, m); }) &&
      !copied(*p, layer, area, m))
    return false;
  marks = marks_of(p->scene.at, s.kind, s.way);
  marks.ring = std::max(3, int(p->scene.at.rail.h * 0.95f));
  marks.ring_y = int(p->scene.at.rail.y + p->scene.at.rail.h / 2);
  marks.rings = p->scene.rings(s.covered, marks.ring_x, 40);
  return true;
}

int changed(int w, int h, const Shown &a, const Shown &b, lv_area_t *parts) {
  if (a.kind != b.kind || a.way != b.way || a.style != b.style || a.light != b.light || a.fabric != b.fabric ||
      a.ground != b.ground || a.radius != b.radius || a.slats != b.slats || a.quick != b.quick || b.slats)
    return -1;
  const auto spec = spec_of(w, h, b);
  using cover_scene::Scene;
  if (Scene::dimmed(Scene::gloom(spec, std::clamp(a.covered, 0.0f, 1.0f), a.tilt)) !=
      Scene::dimmed(Scene::gloom(spec, std::clamp(b.covered, 0.0f, 1.0f), b.tilt)))
    return -1;
  const auto g = cover_scene::layout(spec);
  const float one = g.track.edge(a.covered), two = g.track.edge(b.covered);
  // Beside the edge: its shade, how far the cloth swings past it (Scene::sway), and the bar of what falls.
  const int beside = int(spec.mm * 5 + (g.hem - g.top) * 14 / 180 + g.bar) + 4;
  const int near = int(std::min(one, two)) - beside, far = int(std::max(one, two)) + beside;
  switch (b.way) {
    case LEFT: parts[0] = {0, 0, far, h - 1}; return far < w - 1 ? 1 : -1;
    case RIGHT: parts[0] = {near, 0, w - 1, h - 1}; return near > 0 ? 1 : -1;
    case SIDES:
      parts[0] = {0, 0, far, h - 1};
      parts[1] = {w - 1 - far, 0, w - 1, h - 1};
      return far < w / 2 ? 2 : -1;
    case DOWN: parts[0] = {0, 0, w - 1, far}; return far < h - 1 ? 1 : -1;
    default: parts[0] = {0, near, w - 1, h - 1}; return near > 0 ? 1 : -1;
  }
}

void release(Picture *&p) {
  if (!p) return;
  // The larger of two is kept: a card's window costs the most to make again, a tile's going with it should not push it
  // out.
  if (p->scene.back() && (!spare || p->scene.bytes() >= spare->scene.bytes())) {
    forget_spare();
    spare = p;
  } else delete p;
  p = nullptr;
}
}  // namespace cover_window
#endif  // SD_MOD_COVER_WINDOW
