// The pictures of the covers drawn as a window (module cover_window, docs/COVERS.md): the palette of a style, the memory
// of a picture and its way to LVGL. The pixels are cover_scene.h's.
//
// Two pictures a window: what stands still behind the cover, worked out once (a few tens of milliseconds), and the whole
// at this moment, worked out again only when the cover moved. Both in PSRAM, both gone with their object.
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
// The loops over the pixels are most of what a moving cover costs: this unit is built for speed.
#pragma GCC optimize("O2")
#endif
#include "cover_scene.h"
#include "module_cover_window.h"
#include "theme.h"
#include "ui_scale.h"

namespace cover_window {
using namespace cover_look;

struct Picture {
  cover_scene::Scene scene;
  uint16_t *now = nullptr;
  size_t room = 0;
  bool whole = false;  // `now` shows `moment`
  cover_scene::Moment moment;
  lv_image_dsc_t image{};
  ~Picture() { if (now) { lv_image_cache_drop(&image); roomy::release(now); } }
};

static cover_scene::Palette palette(const Shown &s) {
  namespace tone = theme::scene;
  cover_scene::Palette p;
  const bool real = s.style == REAL;
  tone::View v = (real ? tone::SEEN : tone::DRAWN)[s.light];
  // In the dark look the day outside is a little quieter, so a window is no lamp on a dark page.
  if (theme::dark && s.light != NIGHT)
    for (uint32_t *c : {&v.high, &v.low, &v.far, &v.near, &v.orb, &v.cloud, &v.road}) *c = theme::mix(*c, tone::UNLIT, real ? 214 : 205);
  p.high = v.high; p.low = v.low; p.far = v.far; p.near = v.near; p.orb = v.orb; p.cloud = v.cloud; p.road = v.road;
  p.lamp = tone::LAMP;
  const uint32_t own = s.kind == SHUTTER ? tone::ALUMINIUM : s.kind == GARAGE ? tone::DOOR : s.kind == GATE ? tone::GATE : tone::CLOTH;
  if (real) {
    auto room = [&](uint32_t c) { return theme::dark ? theme::mix(c, tone::UNLIT, 188) : c; };  // a dark look is a dark room
    p.wall = room(tone::PLASTER);
    p.frame = room(tone::PAINT);
    p.cloth = room(s.fabric ? s.fabric : own);
    p.second = room(tone::CANVAS);
    p.metal = room(across(s.way) ? tone::STEEL : s.kind == SHUTTER ? tone::ALUMINIUM : tone::PAINT);
  } else {
    const uint32_t cloth = s.fabric ? s.fabric : theme::ha::PURPLE;
    p.frame = theme::dark ? tone::FRAME_DARK : tone::FRAME;
    p.frame_low = theme::dark ? tone::FRAME_DARK_LOW : tone::FRAME_LOW;
    p.cloth = cloth;
    p.cloth_dark = theme::mix(cloth, tone::UNLIT, 165);
    p.cloth_light = theme::mix(cloth, tone::BRIGHT, 214);
    p.second = theme::dark ? tone::FRAME_LOW : tone::FRAME;
    p.metal = tone::ROD; p.metal_dark = tone::ROD_DARK; p.metal_light = tone::ROD_LIGHT;
  }
  return p;
}
static cover_scene::Spec spec_of(int w, int h, const Shown &s) {
  cover_scene::Spec spec;
  spec.w = w; spec.h = h; spec.radius = s.radius;
  spec.mm = ui::mm(10) / 10.0f;
  spec.kind = s.kind; spec.way = s.way; spec.light = s.light; spec.real = s.style == REAL;
  spec.ground = s.ground;
  spec.slats = s.slats;
  spec.colors = palette(s);
  return spec;
}
static Marks marks_of(const cover_scene::Geometry &g, Kind kind, Way way) {
  Marks m;
  m.track = g.track;
  m.middle = g.middle;
  m.gauge = g.gauge; m.gauge_from = g.glass.y; m.gauge_to = g.glass.bottom();
  if (across(way)) m.line_from = kind == GATE ? g.top : g.frame.y, m.line_to = kind == GATE ? g.hem : g.frame.bottom();
  else m.line_from = g.run.x, m.line_to = g.run.right();
  return m;
}
Marks marks(int w, int h, const Shown &s) { return marks_of(cover_scene::layout(spec_of(w, h, s)), s.kind, s.way); }

bool draw(Picture *&p, lv_layer_t *layer, const lv_area_t &area, const Shown &s, Marks &marks) {
  const int w = lv_area_get_width(&area), h = lv_area_get_height(&area);
  if (!p) p = new Picture();
  const auto spec = spec_of(w, h, s);
  if (p->scene.back() && p->scene.spec.ground != spec.ground) {
    auto same = spec;
    same.ground = p->scene.spec.ground;
    if (p->scene.spec == same) p->scene.reground(spec.ground), p->whole = false;
  }
  if (!p->scene.back() || !(p->scene.spec == spec)) {
#ifndef ESP_SCREEN_HOST
    const uint32_t from = esphome::millis();
#endif
    if (!p->scene.build(spec)) return false;
    p->whole = false;
#ifndef ESP_SCREEN_HOST
    ESP_LOGD("cover", "Window %dx%d made in %u ms, %u KB", w, h, (unsigned) (esphome::millis() - from), (unsigned) (size_t(w) * h * 4 / 1024));
#endif
  }
  const size_t pixels = size_t(w) * h;
  if (p->room < pixels) {
    if (p->now) { lv_image_cache_drop(&p->image); roomy::release(p->now); }
    p->now = static_cast<uint16_t *>(roomy::allocate(pixels * 2));
    p->room = p->now ? pixels : 0;
    p->whole = false;
    if (!p->now) { p->scene.release(); return false; }
  }
  const cover_scene::Moment m{s.covered, s.tilt, s.velocity, s.phase};
  const bool same = p->whole && m.covered == p->moment.covered && m.tilt == p->moment.tilt && m.velocity == p->moment.velocity && m.phase == p->moment.phase;
  if (!same) {
    lv_image_cache_drop(&p->image);
    p->scene.paint(p->now, m);
    p->moment = m;
    p->whole = true;
  }
  p->image.header.magic = LV_IMAGE_HEADER_MAGIC;
  p->image.header.cf = LV_COLOR_FORMAT_RGB565;
  p->image.header.w = w; p->image.header.h = h; p->image.header.stride = w * 2;
  p->image.data = reinterpret_cast<const uint8_t *>(p->now);
  p->image.data_size = uint32_t(pixels * 2);
  lv_draw_image_dsc_t d;
  lv_draw_image_dsc_init(&d);
  d.src = &p->image;
  lv_draw_image(layer, &d, &area);
  marks = marks_of(p->scene.at, s.kind, s.way);
  marks.ring = std::max(3, int(p->scene.at.rail.h * 0.95f));
  marks.ring_y = int(p->scene.at.rail.y + p->scene.at.rail.h / 2);
  marks.rings = p->scene.rings(s.covered, marks.ring_x, 40);
  return true;
}
void release(Picture *&p) { delete p; p = nullptr; }
}  // namespace cover_window
#endif  // SD_MOD_COVER_WINDOW
