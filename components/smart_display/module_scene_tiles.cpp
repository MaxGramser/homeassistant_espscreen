// A light's glow and a weather tile's sky on the glass, as the header says (docs/SCENES.md). The pixels are light_glow.h's
// and weather_sky.h's; this gives them their colours, their words, their moments and a finger. A unit of its own for the
// Xtensa literal range, as the other modules are (docs/RELEASING.md).
//
// One object a card, as large as the card, painted in its draw event: the scene straight into LVGL's buffer, then the words
// over it. Only what is seen moves: with nothing under way there is no clock at all, and what a page off the glass or an
// open card hides makes no frames.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_SCENE_TILES
#ifdef USE_ESP32
#pragma GCC optimize("O2")  // the loops over the pixels are most of what a frame costs
#endif
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>
#include "glass.h"
#include "light_glow.h"
#include "picture_engine.h"
#include "runtime_tiles.h"
#include "straight_paint.h"
#include "weather_mood.h"

namespace runtime_tiles {
namespace scene_tiles {
namespace tone = theme::scene;
constexpr uint32_t FRAME = 33, LOOK = 500;                // ms: a step, and a look whether something is seen again
constexpr uint32_t FALLING[] = {33, 66, 130}, DRIFTING[] = {80, 160, 400};  // by what the governor leaves the background

struct Word {
  std::string text;
  const lv_font_t *font = nullptr;
  int x = 0, y = 0, w = 0;
  lv_text_align_t align = LV_TEXT_ALIGN_LEFT;
  uint32_t ink = 0, lit = 0;  // on the card, and where the lamp's light lies
};
// A sky and what it is drawn from.
struct Weather {
  weather_sky::Scene scene;
  std::string word;
  weather_mood::Air air;
  int rise = -1, set = -1;  // today's, in minutes
  int minute = -1;          // of the day it was last looked at
};
struct View {
  lv_obj_t *obj = nullptr;
  int tag = -1;
  std::string entity;
  bool sky = false, dims = false, fed = false, row = false;
  int w = 0, h = 0, radius = 0;
  std::vector<Word> words;
  int percent = -1;           // the word that says how bright, -1 without one
  int disc_x = 0, disc_y = 0, disc = 0;
  uint32_t disc_ground = 0;
  // a light
  std::unique_ptr<light_glow::Scene> glow;
  light_glow::Motion motion;
  uint32_t ground = 0;
  bool dark = false;
  lv_point_t landed{};
  int fx = 0, fy = 0;
  bool dragging = false;
  // a sky
  std::unique_ptr<Weather> air;
  bool saver = false;         // over the whole glass, under the screensaver's clock
  bool large = false;         // its sky is painted at half the size (Enlarger)
  lv_obj_t *under = nullptr;  // the page's screen, which is not drawn under it meanwhile
  uint32_t stepped = 0, cost = 0;  // `cost`: microseconds the last picture took
  straight_paint::Corners corners;
  uint16_t *picture = nullptr;  // where LVGL's own pixels are others
  size_t room = 0;
  lv_image_dsc_t image{};
  ~View() { if (picture) { lv_image_cache_drop(&image); roomy::release(picture); } }
};
static std::vector<View *> views;
static lv_timer_t *clock = nullptr;
// The sky under a screensaver on an ESP32-P4: painted at half the glass's size in the chip's own memory, a band at a time,
// and laid down at twice that by the picture engine, turned as the glass is. Straight onto the glass, as a live tile's
// picture; LVGL draws what stands over it, the clock, with the same sky under it. The processor and LVGL's own way to
// the glass move every pixel through PSRAM four times, 117 ms for a 10-inch glass; the engine needs 13 (2026-12-16).
struct Enlarger {
  static constexpr int ROWS = 16, EVEN = 32;  // rows of the sky at a time; pixels of the glass that fill the cache's lines
  picture_engine::Client client = nullptr;
  uint16_t *band = nullptr;
  bool make(int w, int h) {
#if defined(PICTURE_ENGINE_P4) && defined(SCREEN_PICTURES)
    if (band) return true;
    if (w % 2 || h % 2) return false;
    band = static_cast<uint16_t *>(heap_caps_aligned_alloc(64, size_t(w / 2) * ROWS * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    if (band) client = picture_engine::client();
    if (!client) drop();
#endif
    return client != nullptr;
  }
  void drop() {
#if defined(PICTURE_ENGINE_P4) && defined(SCREEN_PICTURES)
    if (client) picture_engine::drop(client);
    heap_caps_free(band);
#endif
    client = nullptr; band = nullptr;
  }
  // The columns and rows of `r`, even ones, in the frame `to` says.
  bool lay(const weather_sky::Scene &sky, const glass::Rect &r, picture_engine::Block b, int turn) const {
    const int wide = r.w / 2, pw = b.out_w, ph = b.out_h, x0 = b.x, y0 = b.y;
    for (int y = r.y; y < r.y + r.h; y += ROWS * 2) {
      const int rows = std::min(ROWS * 2, r.y + r.h - y);
      sky.paint({band, wide, r.x / 2, y / 2, r.x / 2 + wide, (y + rows) / 2});
      const auto at = glass::on_panel({r.x - x0, y - y0, r.w, rows}, turn, pw, ph);
      b.in = band; b.in_w = b.bw = wide; b.in_rows = b.bh = rows / 2; b.scale = 2 * picture_engine::AS_IS; b.turn = turn;
      b.x = at.x; b.y = at.y;
      if (picture_engine::blit(client, b)) return false;
    }
    return true;
  }
  // Into what LVGL draws now.
  void into(const weather_sky::Scene &sky, const rgb565::Into &out) const {
    picture_engine::Block b;
    b.out = out.pixels; b.out_w = out.stride; b.out_h = out.y1 - out.y0; b.x = out.x0; b.y = out.y0;
    b.out_size = size_t(b.out_h) * out.stride * 2;
    const bool even = !((out.x0 | out.y0 | out.x1 | out.y1) & 1) && !((reinterpret_cast<uintptr_t>(b.out) | b.out_size) & 63);
    if (even && lay(sky, {out.x0, out.y0, out.x1 - out.x0, b.out_h}, b, 0)) return;
    // A part the engine cannot take: each pixel twice, by the processor.
    for (int y = out.y0; y < out.y1; ++y) {
      const int from = out.x0 / 2;
      sky.paint({band, (out.x1 + 1) / 2 - from, from, y / 2, (out.x1 + 1) / 2, y / 2 + 1});
      uint16_t *row = &out.at(out.x0, y);
      for (int x = out.x0; x < out.x1; ++x) *row++ = band[x / 2 - from];
    }
  }
  // Onto the glass itself, all but the parts LVGL draws.
  bool onto(const weather_sky::Scene &sky, int w, int h, const std::vector<glass::Rect> &keep) const {
    auto *buffer = glass::frame_buffer();
    const auto panel = glass::panel();
    if (!buffer || panel.swapped) return false;
    picture_engine::Block b;
    b.out = buffer; b.out_w = panel.w; b.out_h = panel.h; b.out_size = size_t(panel.w) * panel.h * 2;
    const int turn = glass::turn();
    bool done = true;
    glass::hold();
    for (int y = 0; y < h && done; y += EVEN) {
      const int rows = std::min(EVEN, h - y);
      for (int x = 0; x < w && done;) {
        int end = w, past = x;
        for (const auto &k : keep) {
          if (y >= k.y + k.h || y + rows <= k.y || x >= k.x + k.w) continue;
          if (k.x <= x) past = std::max(past, k.x + k.w); else end = std::min(end, k.x);
        }
        if (past == x) { done = lay(sky, {x, y, end - x, rows}, b, turn); past = end; }
        x = past;
      }
    }
    glass::release();
    return done;
  }
};
static Enlarger enlarger;
Laid laid;
static weather_sky::Clouds clouds;

bool shows(const Tile &t) {
  if (screen_motion::still()) return false;
  const auto d = t.domain();
  return (d == "light" && t.display == "glow") || (d == "weather" && t.display == "sky");
}

// ---- what is seen ----
static bool seen(const View &v) {
  if (v.saver) return saver_lit;
  if (!tiles_seen() || !awake() || !lv_obj_is_visible(v.obj)) return false;
  if (!card_open()) return true;
  for (auto *o = v.obj; o; o = lv_obj_get_parent(o)) if (o == detail_root) return true;
  return false;
}
static float since(uint32_t &stepped, float most) {
  const uint32_t now = esphome::millis(), passed = stepped ? now - stepped : FRAME;
  stepped = now;
  return std::min(most, passed / 1000.0f);
}

// ---- the drawing ----
static void words(const View &v, lv_layer_t *layer, const lv_area_t &card, int edge) {
  const lv_area_t clip = layer->_clip_area;
  for (const auto &word : v.words) {
    if (word.text.empty() || !word.font) continue;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = word.font;
    d.align = word.align;
    d.text = word.text.c_str();
    d.flag = LV_TEXT_FLAG_EXPAND;
    const lv_area_t a = {card.x1 + word.x, card.y1 + word.y, card.x1 + word.x + word.w - 1, card.y1 + word.y + lv_font_get_line_height(word.font) - 1};
    // Where the lamp's light ends the words change colour, a letter in two if it must.
    for (int side = 0; side < 2; ++side) {
      const lv_area_t half = {side ? card.x1 + edge : card.x1, card.y1, side ? card.x2 : card.x1 + edge - 1, card.y2};
      if (half.x1 > half.x2 || !lv_area_intersect(&layer->_clip_area, &clip, &half)) continue;
      d.color = lv_color_hex(side ? word.ink : word.lit);
      draw_text::label(layer, d, a);
    }
  }
  layer->_clip_area = clip;
}
// A picture of its own, for a layer with other pixels than the glass (the editor's preview draws in 32 bits).
template <class Paint> static void copied(View &v, lv_layer_t *layer, const lv_area_t &area, Paint &&paint) {
  const size_t pixels = size_t(v.w) * v.h;
  if (v.room < pixels) {
    if (v.picture) { lv_image_cache_drop(&v.image); roomy::release(v.picture); }
    v.picture = static_cast<uint16_t *>(roomy::allocate(pixels * 2));
    v.room = v.picture ? pixels : 0;
    if (!v.picture) return;
  }
  lv_image_cache_drop(&v.image);
  rgb565::Into all;
  all.pixels = v.picture; all.stride = v.w; all.x1 = v.w; all.y1 = v.h;
  paint(all);
  v.image.header = {};
  v.image.header.magic = LV_IMAGE_HEADER_MAGIC;
  v.image.header.cf = LV_COLOR_FORMAT_RGB565;
  v.image.header.w = v.w; v.image.header.h = v.h; v.image.header.stride = v.w * 2;
  v.image.data = reinterpret_cast<const uint8_t *>(v.picture);
  v.image.data_size = uint32_t(pixels * 2);
  lv_draw_image_dsc_t d;
  lv_draw_image_dsc_init(&d);
  d.src = &v.image;
  d.clip_radius = v.radius;
  lv_draw_image(layer, &d, &area);
}
static View *of(lv_event_t *e) { return static_cast<View *>(lv_event_get_user_data(e)); }
static bool lit(const View &v) { return v.motion.level.at > 0.002f || v.motion.press.at > 0.01f; }
static void draw(lv_event_t *e) {
  View &v = *of(e);
  auto *layer = lv_event_get_layer(e);
  lv_area_t area;
  lv_obj_get_coords(v.obj, &area);
  if (lv_area_get_width(&area) != v.w || lv_area_get_height(&area) != v.h) return;
  auto scene = [&](auto &s) {
    const bool done = straight_paint::into(layer, area, [&](const rgb565::Into &into) {
      v.corners.keep(into, v.w, v.h);
      s.paint(into);
      v.corners.round(into, v.w, v.h);
    });
    if (!done) copied(v, layer, area, [&](const rgb565::Into &into) { s.paint(into); });
  };
  int edge = 0;
  if (v.sky) {
    const uint32_t begun = esphome::micros();
    if (v.air) {
      auto &sky = v.air->scene;
      if (!sky.fresh) sky.compose(clouds);
      struct { const weather_sky::Scene &sky; bool large; void paint(const rgb565::Into &out) const { if (large) enlarger.into(sky, out); else sky.paint(out); } } picture{sky, v.large};
      scene(picture);
    }
    v.cost += esphome::micros() - begun;
  } else {
    if (v.glow && lit(v)) { scene(*v.glow); edge = std::min(v.w, v.glow->edge + (v.glow->part > 0.5f ? 1 : 0)); }
    if (v.disc) {
      // The disc of its sign: as any tile's while the lamp is off, a pale one while it is on.
      const uint8_t on = uint8_t(255 * rgb565::clamp01(v.motion.level.at * 8));
      lv_draw_rect_dsc_t d;
      lv_draw_rect_dsc_init(&d);
      d.radius = LV_RADIUS_CIRCLE;
      const lv_area_t a = {area.x1 + v.disc_x, area.y1 + v.disc_y, area.x1 + v.disc_x + v.disc - 1, area.y1 + v.disc_y + v.disc - 1};
      d.bg_color = lv_color_hex(theme::mix(tone::BRIGHT, v.disc_ground, on));
      d.bg_opa = lv_opa_t(255 - on * 95 / 255);
      lv_draw_rect(layer, &d, &a);
    }
  }
  words(v, layer, area, edge);
}

// ---- time ----
static void wake();
// The light as it stands now, for the next drawing.
static void stage(View &v) {
  if (!v.glow) return;
  light_glow::Moment m;
  m.level = std::clamp(v.motion.level.at, 0.0f, 1.0f); m.press = std::clamp(v.motion.press.at, 0.0f, 1.0f); m.sweep = v.motion.sweep;
  m.from = v.motion.from; m.to = v.motion.to; m.x = v.fx; m.y = v.fy;
  v.glow->set(m);
  const uint32_t ink = v.glow->bright() ? tone::ON_LIGHT : tone::BRIGHT;
  for (auto &word : v.words) word.lit = ink;
  if (v.disc) v.words.front().lit = tone::ON_LIGHT;  // the sign stands on its pale disc
}
// Which sky it is now.
static weather_sky::Look look_of(const Weather &w) {
  const auto now = now_time ? now_time() : esphome::ESPTime{};
  const bool known = now.is_valid();
  auto m = weather_mood::of(w.word, w.air, known ? weather_mood::hour(now.hour * 60 + now.minute, w.rise, w.set) : weather_mood::Hour{},
                            known ? weather_mood::moon_phase(now.timestamp) : 0.3f);
  auto tint = [&](uint32_t tone::Sky::*part) {
    weather_sky::Tone c;
    for (int i = 0; i < weather_mood::LIGHTS; ++i) for (int k = 0; k < weather_mood::KINDS; ++k) {
      const float much = m.hour.part[i] * m.part[k];
      if (much <= 0) continue;
      const auto q = weather_sky::tone(tone::SKY[i][k].*part);
      c.r += q.r * much; c.g += q.g * much; c.b += q.b * much;
    }
    return c;
  };
  auto &l = m.look;
  l.high = tint(&tone::Sky::high); l.deep = tint(&tone::Sky::deep); l.shade = tint(&tone::Sky::shade); l.top = tint(&tone::Sky::top); l.mist = tint(&tone::Sky::mist);
  l.sun = m.hour.moon ? weather_sky::tone(tone::STAR) : weather_sky::mix(weather_sky::tone(tone::LOW_SUN), weather_sky::tone(tone::SUNLIGHT), m.hour.part[weather_mood::DAY]);
  return l;
}
static int minute_now() {
  const auto now = now_time ? now_time() : esphome::ESPTime{};
  return now.is_valid() ? now.hour * 60 + now.minute : -1;
}
// What Home Assistant says of it now; the rest of it comes with the clock.
static void tell(Weather &w, const std::string &word, const weather_mood::Air &air, int rise, int set, bool moves) {
  w.word = word; w.air = air; w.rise = rise; w.set = set;
  w.minute = minute_now();
  w.scene.show(look_of(w), moves ? weather_sky::Scene::WEATHER : 0);
}
// Another minute: around sunset and sunrise the light goes on a little, all through that minute. A glass that was away
// for longer catches up as with another weather.
static void look_at_clock(Weather &w) {
  const int now = minute_now();
  if (now == w.minute || (w.scene.turn < 1 && w.scene.takes < 5)) return;
  const bool next = w.minute >= 0 && now == (w.minute + 1) % (24 * 60);
  w.minute = now;
  w.scene.show(look_of(w), next ? weather_sky::Scene::MINUTE : weather_sky::Scene::WEATHER);
}
// A picture of the sky under the screensaver straight onto the glass; LVGL draws the parts something stands on. False
// where that cannot be, or is hardly less: LVGL draws it all then.
static bool straight(View &v) {
  if (!v.large || !glass::direct() || !glass::drawing()) return false;
  std::vector<glass::Rect> keep;
  int taken = 0;
  auto stands = [&](lv_obj_t *parent, uint32_t from) {
    for (uint32_t i = from; i < lv_obj_get_child_count(parent); ++i) {
      auto *o = lv_obj_get_child(parent, i);
      if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) continue;
      lv_area_t a;
      lv_obj_get_coords(o, &a);
      constexpr int E = Enlarger::EVEN;
      const int x0 = std::max<int>(0, a.x1) / E * E, y0 = std::max<int>(0, a.y1) / E * E;
      const int x1 = std::min<int>(v.w, (a.x2 + E) / E * E), y1 = std::min<int>(v.h, (a.y2 + E) / E * E);
      if (x1 <= x0 || y1 <= y0) continue;
      keep.push_back({x0, y0, x1 - x0, y1 - y0});
      taken += (x1 - x0) * (y1 - y0);
    }
  };
  auto *root = lv_obj_get_parent(v.obj);
  stands(root, lv_obj_get_index(v.obj) + 1);
  stands(lv_layer_top(), lv_obj_get_index(root) + 1);
  stands(lv_layer_sys(), 0);
  if (taken > v.w * v.h / 2) return false;
  const uint32_t begun = esphome::micros();
  auto &sky = v.air->scene;
  if (!sky.fresh) sky.compose(clouds);
  if (!enlarger.onto(sky, v.w, v.h, keep)) return false;
  for (const auto &k : keep) {
    const lv_area_t a = {k.x, k.y, k.x + k.w - 1, k.y + k.h - 1};
    lv_obj_invalidate_area(v.obj, &a);
  }
  v.cost = esphome::micros() - begun;
  ++laid.pictures; laid.us += v.cost;
  return true;
}
// One step of it; whether it goes on.
static bool advance(View &v) {
  if (v.sky) {
    if (!v.air) return false;
    auto &scene = v.air->scene;
    look_at_clock(*v.air);
    if (scene.to.cover > 0.01f && !clouds.whole()) { clouds.make(6); return true; }  // in pieces, between the frames
    if (scene.pace() == weather_sky::Scene::STILL) { v.stepped = 0; return false; }
    scene.step(since(v.stepped, 0.5f));
    v.cost = 0;
    if (!straight(v)) lv_obj_invalidate(v.obj);
    return true;
  }
  if (v.motion.rests()) { v.stepped = 0; return false; }
  v.motion.step(since(v.stepped, 0.1f));
  stage(v);
  lv_obj_invalidate(v.obj);
  if (v.motion.rests()) { v.stepped = 0; return false; }
  return true;
}
static void tick(lv_timer_t *timer) {
  uint32_t next = 0;
  auto want = [&](uint32_t ms) { next = next ? std::min(next, ms) : ms; };
  const uint8_t level = std::min<uint8_t>(2, pressure::level_of(pressure::BACKGROUND));
  // A finger that drags, and a page that just turned, have the glass to themselves.
  const bool busy = captured_slider || !camera_view::settled(esphome::millis(), last_turn_ms);
  for (auto *v : views) {
    if (!seen(*v)) {
      if (!v->sky) { if (!v->motion.rests()) { v->motion.stand(); stage(*v); lv_obj_invalidate(v->obj); } }
      else if (!lv_obj_has_flag(lv_obj_get_parent(v->obj), LV_OBJ_FLAG_HIDDEN) && v->air) want(LOOK);
      v->stepped = 0;
      continue;
    }
    if (v->sky && busy) { v->stepped = 0; want(120); continue; }
    const uint32_t drawn = v->cost;
    if (!advance(*v)) { if (v->sky && v->air) want(LOOK); continue; }  // a still sky is looked at for its hour alone
    // A large sky takes what is left of the time: never more than half of it goes into the picture, or two thirds under
    // a screensaver, where nobody waits for anything else.
    const uint32_t cost = std::max(drawn, v->cost) * (v->saver ? 3 : 4) / 2000;
    want(!v->sky || !clouds.whole() ? FRAME : std::max(cost, v->air->scene.pace() == weather_sky::Scene::FALLS ? FALLING[level] : DRIFTING[level]));
  }
  if (next) lv_timer_set_period(timer, next);
  else { lv_timer_delete(timer); clock = nullptr; }
}
static void wake() {
  if (!clock) clock = lv_timer_create(tick, FRAME, nullptr);
  else lv_timer_set_period(clock, FRAME);
}

// ---- a finger on a light ----
static void say_percent(View &v, float level) {
  if (v.percent < 0) return;
  v.words[v.percent].text = level > 0 ? screen_text::percent(std::max(1, int(std::lround(level * 100)))) : std::string();
}
static void let_go(View &v) {
  v.motion.finger = NAN;
  v.motion.down = v.dragging = false;
  if (captured_slider == v.obj) captured_slider = nullptr;
  wake();
}
static void finger(lv_event_t *e) {
  View &v = *of(e);
  const auto code = lv_event_get_code(e);
  auto *owner = extra_owner(lv_obj_get_parent(v.obj));
  auto *input = lv_indev_active();
  if (!owner || !owner->tile) return;
  if (code == LV_EVENT_LONG_PRESSED || code == LV_EVENT_SHORT_CLICKED) {
    // A tap and a hold are the card's own.
    if (v.dragging) return;
    if (code == LV_EVENT_LONG_PRESSED) let_go(v);
    lv_obj_send_event(owner->tile, code, nullptr);
    return;
  }
  if (!input) return;
  lv_point_t p;
  lv_indev_get_point(input, &p);
  lv_area_t a;
  lv_obj_get_coords(v.obj, &a);
  auto level = [&] { const int rim = v.w / 24; return std::clamp((p.x - a.x1 - rim) / float(v.w - 2 * rim), 0.0f, 1.0f); };
  if (code == LV_EVENT_PRESSED) {
    if (owner->index >= model.count || !fresh() || !model.tiles[owner->index].available()) return;
    v.landed = p; v.dragging = false;
    v.motion.down = true;
    v.fx = p.x - a.x1; v.fy = p.y - a.y1;
    if (v.dims) captured_slider = v.obj;  // the page keeps this card as it is while a finger is on it
    wake();
    return;
  }
  if (!v.motion.down) return;
  if (code == LV_EVENT_PRESSING) {
    if (!fresh()) { let_go(v); return; }
    if (!v.dragging) {
      const int dx = std::abs(p.x - v.landed.x), dy = std::abs(p.y - v.landed.y), far = ui::mm(1) * 7 / 5;
      if (dx < far && dy < far) return;
      if (!v.dims || dy > dx) { let_go(v); return; }  // up or down is no dimming: the screen's own
      v.dragging = true;
    }
    const float to = level();
    v.fx = p.x - a.x1; v.fy = std::clamp<int>(p.y - a.y1, 0, v.h);
    if (to == v.motion.finger) return;
    v.motion.finger = to;
    say_percent(v, std::max(0.01f, to));
    advance(v);  // with the finger, not a frame later
    wake();
    return;
  }
  if (code == LV_EVENT_PRESS_LOST) { const bool held = v.dragging; let_go(v); if (held) refresh_tile(owner->index, redraw_log::TileWhy::finger); return; }
  if (code != LV_EVENT_RELEASED) return;
  if (!v.dragging) { let_go(v); return; }
  const unsigned index = owner->index;
  const int raw = int(std::lround(v.motion.finger * 1000));
  // It stays where it was let go; what the tile says next takes it over, or takes it back where nothing went out.
  v.motion.goal = std::max(0.01f, v.motion.finger);
  let_go(v);
  v.dragging = true;  // the tap LVGL sends after this is the end of the drag
  if (screen_input::touch_guard.accept_slider(esphome::millis(), 200 + index)) commit_slider(index, raw);
  refresh_tile(index, redraw_log::TileWhy::finger);
}
// LVGL draws the page's ground and the screensaver's under the top layer every time, whatever lies over them: two whole
// glasses of pixels nobody sees, a third of a picture's time on a 10-inch board (2026-12-16). Not under a sky.
static void unseen(lv_event_t *e) { if (of(e)->air) lv_event_stop_processing(e); }
static void gone(lv_event_t *e) {
  View *v = of(e);
  if (v->saver) for (auto *ground : {v->under, lv_obj_get_parent(v->obj)})
    if (lv_obj_is_valid(ground)) lv_obj_remove_event_cb_with_user_data(ground, unseen, v);
  if (v->saver) enlarger.drop();
  if (captured_slider == v->obj) captured_slider = nullptr;
  views.erase(std::remove(views.begin(), views.end(), v), views.end());
  delete v;
}

// ---- what stands on it ----
static int high(const lv_font_t *f) { return lv_font_get_line_height(f); }
// `text` cut to `w`, with dots where something went.
static std::string fit(std::string text, const lv_font_t *f, int w) {
  if (text_width(text, f) <= w) return text;
  while (!text.empty()) {
    do text.pop_back(); while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80);
    if (!text.empty() && (static_cast<unsigned char>(text.back()) & 0x80)) {  // half a letter
      size_t i = text.size() - 1;
      const auto lead = static_cast<unsigned char>(text[i]);
      if (lead >= 0xC0) text.pop_back();
    }
    while (!text.empty() && text.back() == ' ') text.pop_back();
    if (text_width(text + "...", f) <= w) return text + "...";
  }
  return text;
}
// The largest of the board's faces that writes `text` in this room.
static const lv_font_t *largest(const std::string &text, int w, int h, const lv_font_t *least) {
  for (const lv_font_t *f : {large_setpoint_font, setpoint_font, watch_value_font, watch_font})
    if (f && face_covers(f, text) && text_width(text, f) <= w && high(f) <= h) return f;
  return least && high(least) <= h && text_width(text, least) <= w ? least : nullptr;
}
// The lamp's light as it is: Home Assistant's own colour of it, a cold white white and a warm one warm. A tile's fill
// lifts a pale colour to 40 % (tile_controls::lamp_color), which is right for a small sign and not for a card of light.
static uint32_t light_of(const Tile &t) {
  if (!t.has_hs_color) return tone::LAMPLIGHT;
  return tile_controls::hsv_rgb(unsigned(((t.hue % 360) + 360) % 360), unsigned(std::clamp(t.saturation, 0, 88)), 100);
}
static void lay_light(View &v, Widgets &w, const Tile &t, const std::string &value, int pad, float level) {
  const lv_font_t *name = w.title_font, *note = w.value_font, *sign = w.icon_font;
  const uint32_t ink = theme::hex(theme::INK), soft = theme::hex(theme::MUTED);
  const bool available = fresh() && t.available();
  const int gap = ui::px(ui::large() ? 10 : 6), lines = high(name) + high(note);
  const int c = std::min({w.base_circle > 0 ? w.base_circle : ui::px(ui::large() ? 54 : 36), v.h - 2 * ui::px(4), v.w - 2 * pad});
  const std::string icon = lv_label_get_text(w.icon);
  const int beside = v.w - 2 * pad - c - gap;
  // A card of one row keeps everything on a line; a taller one has its words at the top and how bright large at the foot.
  const bool row = v.h < std::max(c, lines) + 2 * pad + high(watch_font ? watch_font : name) * 4 / 5;
  const bool stacked = !row && beside < text_width("Mmmmmm", name);
  const int top = row ? (v.h - c) / 2 : pad, left = row ? std::min(pad, std::max(ui::px(6), top)) : pad;
  v.disc = c; v.disc_x = left; v.disc_y = top;
  const auto look = theme::tile_disc(theme::STATE_OFF, available, false, false);
  v.disc_ground = look.ground;
  v.words.clear();
  v.percent = -1;
  // The sign on the middle of its ink (center_icon).
  lv_font_glyph_dsc_t g{};
  uint32_t i = 0;
  const uint32_t cp = icon.empty() ? 0 : lv_text_encoded_next(icon.c_str(), &i);
  int dy = (c - high(sign)) / 2;
  if (cp && lv_font_get_glyph_dsc(sign, &g, cp, 0)) dy = c / 2 - (sign->line_height - sign->base_line - g.box_h - g.ofs_y + g.box_h / 2);
  v.words.push_back({icon, sign, left, top + dy, c, LV_TEXT_ALIGN_CENTER, look.ink, tone::ON_LIGHT});
  const int x = stacked ? pad : left + c + gap, room = v.w - x - (row ? std::max(left, ui::px(8)) : pad);
  const int y = row ? (v.h - lines) / 2 : stacked ? v.h - pad - lines : pad + (c - lines) / 2;
  const bool says = v.dims && level > 0;
  const std::string percent = says ? screen_text::percent(std::max(1, int(std::lround(level * 100)))) : std::string();
  v.words.push_back({fit(lv_label_get_text(w.title), name, room), name, x, y, room, LV_TEXT_ALIGN_LEFT, ink, 0});
  // How bright it is stands once: large at the foot, or as the second line where there is no room for that.
  const std::string widest = screen_text::percent(100);
  const int foot = v.h - pad - std::max(top + c, y + lines);
  const auto *big = v.dims && !row && !stacked ? largest(widest, v.w - 2 * pad, foot + pad / 2, nullptr) : nullptr;
  if (big && says) v.words.back().y = pad + (c - high(name)) / 2;
  else v.words.push_back({says && !big ? percent : fit(value, note, room), note, x, y + high(name), room, LV_TEXT_ALIGN_LEFT, soft, 0});
  if (!v.dims) return;
  if (big) v.words.push_back({percent, big, pad, v.h - pad - high(big) + big->base_line * 2 / 3, v.w - 2 * pad, LV_TEXT_ALIGN_LEFT, ink, 0});
  v.percent = int(v.words.size()) - 1;
}
static void lay_sky(View &v, Widgets &w, const Tile &t, const std::string &value, int pad) {
  const lv_font_t *name = w.title_font, *note = w.value_font;
  const bool available = fresh() && t.available();
  const uint32_t ink = available ? tone::BRIGHT : theme::hex(theme::INK), soft = available ? tone::BRIGHT : theme::hex(theme::MUTED);
  const std::string now = available && std::isfinite(t.current) ? degrees(t.current) : std::string(), says = available ? weather_text(t.state) : value;
  const int lines = high(name) + high(note), room = v.w - 2 * pad;
  v.disc = 0; v.percent = -1; v.row = v.h < lines + 2 * pad + high(name);
  v.words.clear();
  // A low card says it on one line, the temperature at its right. Any other from the top: the name, the temperature as large
  // as there is room for, and the weather at the foot; the sun and the moon have the right side.
  const bool row = v.row;
  const int gap = ui::px(ui::large() ? 10 : 6);
  const lv_font_t *big = now.empty() ? nullptr : row ? largest(now, room / 2, v.h - ui::px(4), note) : largest(now, room, v.h - 2 * pad - lines + pad / 2, note);
  const int wide = big && row ? text_width(now, big) + gap : 0, top = row ? (v.h - lines) / 2 : pad;
  v.words.push_back({fit(lv_label_get_text(w.title), name, room - wide), name, pad, top, room - wide, LV_TEXT_ALIGN_LEFT, ink, 0});
  v.words.push_back({fit(says, note, room - wide), note, pad, row ? top + high(name) : v.h - pad - high(note), room - wide, LV_TEXT_ALIGN_LEFT, soft, 0});
  if (!big) return;
  const int from = top + high(name), space = v.h - pad - high(note) - from;
  v.words.push_back({now, big, pad, row ? (v.h - high(big)) / 2 : from + std::min((space - high(big)) / 2, ui::px(4)), room, row ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT, ink, 0});
}

// ---- which sky ----
static int minutes_of(const std::string &hhmm) {
  return hhmm.size() == 5 && hhmm[2] == ':' ? std::atoi(hhmm.c_str()) * 60 + std::atoi(hhmm.c_str() + 3) : -1;
}

static void fill_spec(View &v, int width, int height, weather_sky::Spec::Words words) {
  const int each = v.large ? 2 : 1;
  if (!v.air) {
    v.air = std::make_unique<Weather>();
    v.air->scene.drift = std::fmod(esphome::millis() * 0.000055f, float(weather_sky::Clouds::AROUND));
  }
  if (!v.air->scene.build({width / each, height / each, tone::DROP, tone::BRIGHT, tone::STAR, tone::SPARK, words, each})) v.air.reset();
  else if (screen_motion::rests()) clouds.make(weather_sky::Clouds::H);
}

void render(Widgets &w, const Tile &t, const std::string &value, int content_w, int content_h) {
  begin_extra(w, "scene", content_w, content_h);
  auto *&obj = w.parts[0];
  View *v = nullptr;
  if (!obj) {
    obj = lv_obj_create(w.extra);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    v = new View();
    v->obj = obj;
    views.push_back(v);
    lv_obj_add_event_cb(obj, draw, LV_EVENT_DRAW_MAIN, v);
    lv_obj_add_event_cb(obj, gone, LV_EVENT_DELETE, v);
    for (auto code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_SHORT_CLICKED, LV_EVENT_LONG_PRESSED})
      lv_obj_add_event_cb(obj, finger, code, v);
  } else {
    for (auto *known : views) if (known->obj == obj) v = known;
    if (!v) return;
  }
  const int left = lv_obj_get_style_space_left(w.tile, LV_PART_MAIN), above = lv_obj_get_style_space_top(w.tile, LV_PART_MAIN);
  const int width = content_w + left + lv_obj_get_style_space_right(w.tile, LV_PART_MAIN), height = content_h + above + lv_obj_get_style_space_bottom(w.tile, LV_PART_MAIN);
  lv_obj_set_pos(obj, -left, -above);
  lv_obj_set_size(obj, width, height);
  const bool sky = t.domain() == "weather", available = fresh() && t.available();
  const bool other = !v->fed || v->entity != t.entity || v->sky != sky || v->w != width || v->h != height;
  if (v->sky != sky) { v->glow.reset(); v->air.reset(); }
  if (other && captured_slider == obj) let_go(*v);
  v->fed = true; v->tag = int(w.index); v->entity = t.entity; v->sky = sky; v->w = width; v->h = height;
  v->radius = std::min<int>(lv_obj_get_style_radius(w.tile, LV_PART_MAIN), std::min(width, height) / 2);
  v->corners.of(v->radius);
  const int pad = std::max<int>(left, ui::px(ui::large() ? 14 : 8));
  const bool moves = !other && !screen_motion::rests() && seen(*v);
  if (sky) {
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);  // a finger finds the card under it
    lay_sky(*v, w, t, value, pad);
    if (!available) v->air.reset();
    else {
      fill_spec(*v, width, height, v->row ? weather_sky::Spec::ROW : weather_sky::Spec::LEFT);
      const auto &x = t.extra();
      if (v->air) tell(*v->air, t.state, x.air, minutes_of(x.sunrise), minutes_of(x.sunset), moves);
    }
  } else {
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    v->dims = available && tile_controls::light_dims(t);
    v->ground = card_surface(w); v->dark = theme::dark;
    const bool on = available && t.state == "on";
    const float level = !on ? 0 : v->dims && std::isfinite(t.brightness) ? std::clamp(t.brightness / 255, 0.01f, 1.0f) : 1;
    v->motion.goal = level;
    v->motion.color(light_of(t), moves && on);
    lay_light(*v, w, t, value, pad, v->motion.held() ? std::max(0.01f, v->motion.finger) : level);
    if (!available && v->motion.down) let_go(*v);
    if (!v->glow) v->glow = std::make_unique<light_glow::Scene>();
    if (!v->glow->build({width, height, v->ground, tone::BRIGHT, v->dark})) v->glow.reset();
    if (!moves && !v->motion.held()) v->motion.stand();
    stage(*v);
  }
  lv_obj_invalidate(obj);
  if (!screen_motion::rests()) wake();
}
void saver(lv_obj_t *root, const SaverFace &face) {
  View *v = nullptr;
  for (auto *known : views) if (known->saver && lv_obj_get_parent(known->obj) == root) v = known;
  const bool made = !v;
  if (made) {
    auto *obj = lv_obj_create(root);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    lv_obj_move_to_index(obj, 0);
    v = new View();
    v->obj = obj; v->sky = v->saver = v->fed = true;
    v->w = overlay_card::screen_width(); v->h = overlay_card::screen_height();
    lv_obj_set_size(obj, v->w, v->h);
    v->under = lv_screen_active();
    v->large = enlarger.make(v->w, v->h);
    for (auto *ground : {v->under, root}) lv_obj_add_event_cb(ground, unseen, (lv_event_code_t) (LV_EVENT_DRAW_MAIN | LV_EVENT_PREPROCESS), v);
    views.push_back(v);
    lv_obj_add_event_cb(obj, draw, LV_EVENT_DRAW_MAIN, v);
    lv_obj_add_event_cb(obj, gone, LV_EVENT_DELETE, v);
  }
  fill_spec(*v, v->w, v->h, face.alone ? weather_sky::Spec::NONE : weather_sky::Spec::MIDDLE);
  if (v->air) tell(*v->air, face.sky, face.air, minutes_of(face.rise), minutes_of(face.set), !made && !screen_motion::rests());
  lv_obj_invalidate(v->obj);
  if (!screen_motion::rests()) wake();
}
std::string describe() {
  std::string out = clock ? "clock=1 " : "clock=0 ";
  for (const auto *v : views) {
    if (!lv_obj_is_visible(v->obj)) continue;
    lv_area_t a;
    lv_obj_get_coords(v->obj, &a);
    char line[120];
    snprintf(line, sizeof line, "%d:%s:%d,%d,%d,%d:%d:%d;", v->tag, v->sky ? "sky" : "light", int(a.x1), int(a.y1), v->w, v->h,
             int(std::lround(v->motion.level.at * 1000)), v->sky ? int(v->air ? v->air->scene.pace() : 0) : int(!v->motion.rests()));
    out += line;
  }
  return out;
}
}  // namespace scene_tiles
}  // namespace runtime_tiles
#endif  // SD_MOD_SCENE_TILES
