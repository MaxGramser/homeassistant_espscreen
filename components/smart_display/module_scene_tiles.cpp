// A light's glow and a weather tile's sky on the glass, as the header says (docs/SCENES.md). The pixels are
// light_glow.h's and weather_sky.h's; this gives them their colours, their words, their moments and a finger. A unit of
// its own for the Xtensa literal range, as the other modules are (docs/RELEASING.md).
//
// One object a card, as large as the card, painted in its draw event: the scene straight into LVGL's buffer, then the
// words over it. Only what is seen moves: with nothing under way there is no clock at all, and what a page off the
// glass or an open card hides makes no frames.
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
#include "light_glow.h"
#include "runtime_tiles.h"
#include "sky_glass.h"
#include "straight_paint.h"
#include "weather_mood.h"

namespace runtime_tiles {
namespace scene_tiles {
namespace tone = theme::scene;
constexpr uint32_t FRAME = 33, LOOK = 500;  // ms: a step, and a look whether something is seen again
constexpr uint32_t TURNED = 150;            // ms after a page turn that are the page's own, should another follow
constexpr uint32_t FALLING[] = {33, 66, 130},
                   DRIFTING[] = {80, 160, 400};  // by what the governor leaves the background
// Pixels of a sky up to which every one is worked out, above that two by two.
#ifdef USE_ESP32_VARIANT_ESP32S3
constexpr int FINE = 120000;
#else
constexpr int FINE = 260000;
#endif

struct Word {
  std::string text;
  const lv_font_t *font = nullptr;
  int x = 0, y = 0, w = 0;
  lv_text_align_t align = LV_TEXT_ALIGN_LEFT;
  uint32_t ink = 0, lit = 0;  // on the card, and where the lamp's light lies
};

// A sky and what it is drawn from.
struct Weather : roomy::InPsram {
  weather_sky::Scene scene;
  std::string word;
  weather_mood::Air air;
  int rise = -1, set = -1;  // today's, in minutes
  int minute = -1;          // of the day it was last looked at
};

struct View {
  lv_obj_t *obj = nullptr, *sign = nullptr;
  int tag = -1;
  std::string entity;
  bool sky = false, dims = false, fed = false, row = false;
  int w = 0, h = 0, radius = 0;
  std::vector<Word> words;
  int percent = -1;  // the word that says how bright, -1 without one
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
  bool saver = false;              // over the whole glass, under the screensaver's clock
  bool large = false;              // its sky is painted at half the size (sky_glass.h)
  sky_glass::Rects away;           // what lay over the screensaver then
  uint32_t began = 0;              // when the painter took its last picture
  lv_obj_t *under = nullptr;       // the page's screen, which is not drawn under it meanwhile
  uint32_t stepped = 0, cost = 0;  // `cost`: microseconds the last picture took
  straight_paint::Corners corners;
  uint16_t *picture = nullptr;  // where LVGL's own pixels are others
  size_t room = 0;
  lv_image_dsc_t image{};
  ~View() {
    if (picture) {
      lv_image_cache_drop(&image);
      roomy::release(picture);
    }
  }
};

static std::vector<View *> views;
static lv_timer_t *clock = nullptr;
static uint32_t sky_due = 0;        // when the skies LVGL draws take their next step, all at once
static sky_glass::Painter painter;  // the sky under a screensaver, on a board whose engine can
Laid laid;
static weather_sky::Clouds clouds;
static bool sky_comes = false;  // a page of this screen, or its screensaver, has a sky

bool shows(const Tile &t) {
  if (screen_motion::still()) return false;
  const auto d = t.domain();
  return (d == Domain::LIGHT && t.display == "glow") || (d == Domain::WEATHER && t.display == "sky");
}

// ---- what is seen ----
static bool seen(const View &v) {
  if (v.saver) return saver_lit;
  if (!tiles_seen() || !awake() || !lv_obj_is_visible(v.obj)) return false;
  if (!card_open()) return true;
  for (auto *o = v.obj; o; o = lv_obj_get_parent(o))
    if (o == detail_root) return true;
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
    if (v.disc && &word == &v.words.front()) d.opa = lv_obj_get_style_opa(v.sign, LV_PART_MAIN);
    const lv_area_t a = {card.x1 + word.x, card.y1 + word.y, card.x1 + word.x + word.w - 1,
                         card.y1 + word.y + lv_font_get_line_height(word.font) - 1};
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
template <class Paint>
static void copied(View &v, lv_layer_t *layer, const lv_area_t &area, Paint &&paint) {
  const size_t pixels = size_t(v.w) * v.h;
  if (v.room < pixels) {
    if (v.picture) {
      lv_image_cache_drop(&v.image);
      roomy::release(v.picture);
    }
    v.picture = static_cast<uint16_t *>(roomy::allocate(pixels * 2));
    v.room = v.picture ? pixels : 0;
    if (!v.picture) return;
  }
  lv_image_cache_drop(&v.image);
  rgb565::Into all;
  all.pixels = v.picture;
  all.stride = v.w;
  all.x1 = v.w;
  all.y1 = v.h;
  paint(all);
  v.image.header = {};
  v.image.header.magic = LV_IMAGE_HEADER_MAGIC;
  v.image.header.cf = LV_COLOR_FORMAT_RGB565;
  v.image.header.w = v.w;
  v.image.header.h = v.h;
  v.image.header.stride = v.w * 2;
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
      if (!sky.fresh && painter.idle()) sky.compose(clouds);
      struct {
        const weather_sky::Scene &sky;
        bool large;
        void paint(const rgb565::Into &out) const {
          if (large) painter.into(sky, out);
          else sky.paint(out);
        }
      } picture{sky, v.large};
      scene(picture);
    }
    v.cost += esphome::micros() - begun;
  } else {
    if (v.glow && lit(v)) {
      scene(*v.glow);
      edge = std::min(v.w, v.glow->edge + (v.glow->part > 0.5f ? 1 : 0));
    }
    if (v.disc) {
      // The disc of its sign: as any tile's while the lamp is off, a pale one while it is on.
      const uint8_t on = uint8_t(255 * rgb565::clamp01(v.motion.level.at * 8));
      lv_draw_rect_dsc_t d;
      lv_draw_rect_dsc_init(&d);
      d.radius = LV_RADIUS_CIRCLE;
      const lv_area_t a = {area.x1 + v.disc_x, area.y1 + v.disc_y, area.x1 + v.disc_x + v.disc - 1,
                           area.y1 + v.disc_y + v.disc - 1};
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
  m.level = std::clamp(v.motion.level.at, 0.0f, 1.0f);
  m.press = std::clamp(v.motion.press.at, 0.0f, 1.0f);
  m.sweep = v.motion.sweep;
  m.from = v.motion.from;
  m.to = v.motion.to;
  m.x = v.fx;
  m.y = v.fy;
  v.glow->set(m);
  const uint32_t ink = v.glow->bright() ? tone::ON_LIGHT : tone::BRIGHT;
  for (auto &word : v.words) word.lit = ink;
  if (v.disc) v.words.front().lit = tone::ON_LIGHT;  // the sign stands on its pale disc
}

// Which sky it is now.
static weather_sky::Look look_of(const Weather &w) {
  const auto now = now_time ? now_time() : esphome::ESPTime{};
  const bool known = now.is_valid();
  auto m = weather_mood::of(
      w.word, w.air, known ? weather_mood::hour(now.hour * 60 + now.minute, w.rise, w.set) : weather_mood::Hour{},
      known ? weather_mood::moon_phase(now.timestamp) : 0.3f);
  auto tint = [&](uint32_t tone::Sky::*part) {
    weather_sky::Tone c;
    for (int i = 0; i < weather_mood::LIGHTS; ++i)
      for (int k = 0; k < weather_mood::KINDS; ++k) {
        const float much = m.hour.part[i] * m.part[k];
        if (much <= 0) continue;
        const auto q = weather_sky::tone(tone::SKY[i][k].*part);
        c.r += q.r * much;
        c.g += q.g * much;
        c.b += q.b * much;
      }
    return c;
  };
  auto &l = m.look;
  l.high = tint(&tone::Sky::high);
  l.deep = tint(&tone::Sky::deep);
  l.shade = tint(&tone::Sky::shade);
  l.top = tint(&tone::Sky::top);
  l.mist = tint(&tone::Sky::mist);
  l.sun = m.hour.moon ? weather_sky::tone(tone::STAR)
                      : weather_sky::mix(weather_sky::tone(tone::LOW_SUN), weather_sky::tone(tone::SUNLIGHT),
                                         m.hour.part[weather_mood::DAY]);
  return l;
}

static int minute_now() {
  const auto now = now_time ? now_time() : esphome::ESPTime{};
  return now.is_valid() ? now.hour * 60 + now.minute : -1;
}

// What Home Assistant says of it now; the rest of it comes with the clock.
static void tell(Weather &w, const std::string &word, const weather_mood::Air &air, int rise, int set, bool moves) {
  w.word = word;
  w.air = air;
  w.rise = rise;
  w.set = set;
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

// The next picture of the sky under the screensaver to the painter. False where that cannot be, with something large
// over the screensaver: LVGL draws it then.
static bool straight(View &v) {
  if (!v.large || painter.failed || !glass::drawing()) return false;
  sky_glass::Rects away;
  auto over = [&](lv_obj_t *layer, uint32_t from) {
    for (uint32_t i = from; i < lv_obj_get_child_count(layer); ++i) {
      auto *o = lv_obj_get_child(layer, i);
      if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) continue;
      lv_area_t a;
      lv_obj_get_coords(o, &a);
      const int x0 = std::max<int>(0, a.x1) / 32 * 32, y0 = std::max<int>(0, a.y1) / 32 * 32;
      const int x1 = std::min<int>(v.w, (a.x2 + 32) / 32 * 32), y1 = std::min<int>(v.h, (a.y2 + 32) / 32 * 32);
      if (x1 <= x0 || y1 <= y0) continue;
      if ((x1 - x0) * (y1 - y0) > v.w * v.h / 8) return false;
      away.push_back({x0, y0, x1 - x0, y1 - y0});
    }
    return true;
  };
  auto *root = lv_obj_get_parent(v.obj);
  if (!over(lv_layer_top(), lv_obj_get_index(root) + 1) || !over(lv_layer_sys(), 0)) return false;
  // Something came or went while the painter was at it, and may lie under what it painted.
  if (away != v.away) lv_obj_invalidate(v.obj);
  v.away = away;
  return painter.keep(root, v.obj) && painter.start(v.air->scene, clouds, away);
}

// One step of it; whether it goes on.
static bool advance(View &v) {
  if (v.sky) {
    if (!v.air) return false;
    auto &scene = v.air->scene;
    look_at_clock(*v.air);
    if (scene.to.cover > 0.01f && !clouds.whole()) {
      sky_comes = true;
      return true;
    }
    if (scene.pace() == weather_sky::Scene::STILL) {
      v.stepped = 0;
      return false;
    }
    scene.step(since(v.stepped, 0.5f));
    const bool laid = straight(v);
    v.began = laid ? std::max<uint32_t>(1, esphome::millis()) : 0;
    v.cost = 0;
    if (!laid) lv_obj_invalidate(v.obj);
    return true;
  }
  if (v.motion.rests()) {
    v.stepped = 0;
    return false;
  }
  v.motion.step(since(v.stepped, 0.1f));
  stage(v);
  lv_obj_invalidate(v.obj);
  if (v.motion.rests()) {
    v.stepped = 0;
    return false;
  }
  return true;
}

static void tick(lv_timer_t *timer) {
  uint32_t next = 0;
  auto want = [&](uint32_t ms) { next = next ? std::min(next, ms) : ms; };
  const uint8_t level = std::min<uint8_t>(2, pressure::level_of(pressure::BACKGROUND));
  // A finger that drags, and a page that just turned, have the glass to themselves.
  const uint32_t turned = esphome::millis() - last_turn_ms;
  const uint32_t busy = captured_slider ? 120 : turned < TURNED ? TURNED - turned : 0;
  // The clouds, once for all skies, in pieces between the frames; before any of them is seen.
  if (sky_comes && !clouds.whole()) {
    clouds.make(4);
    want(FRAME);
  }
  // The skies LVGL draws step together, and all of them take no more than half of the time.
  const uint32_t now = esphome::millis();
  const int32_t left = int32_t(sky_due - now);
  uint32_t spent = 0, pause = 0;
  for (auto *v : views)
    if (v->sky && v->stepped && !v->began && seen(*v)) spent += v->cost;
  for (auto *v : views) {
    if (!seen(*v)) {
      if (!v->sky) {
        if (!v->motion.rests()) {
          v->motion.stand();
          stage(*v);
          lv_obj_invalidate(v->obj);
        }
      } else if (!lv_obj_has_flag(lv_obj_get_parent(v->obj), LV_OBJ_FLAG_HIDDEN) && v->air) want(LOOK);
      v->stepped = 0;
      continue;
    }
    if (v->sky && busy) {
      v->stepped = 0;
      want(busy);
      continue;
    }
    const uint32_t rhythm =
        v->air && v->air->scene.pace() != weather_sky::Scene::FALLS ? DRIFTING[level] : FALLING[level];
    if (v->large && v->began) {
      // The painter's own rhythm: the next picture once the last is there, and a little rest for its core.
      const uint32_t passed = esphome::millis() - v->began, least = std::max(rhythm, painter.last * 9 / 8000);
      if (!painter.idle()) {
        want(5);
        continue;
      }
      if (passed < least) {
        want(least - passed);
        continue;
      }
      ++laid.pictures;
      laid.us += painter.last;
    }
    if (v->sky && v->stepped && !v->began && clouds.whole() && left > 0) {
      want(left);
      continue;
    }
    if (!advance(*v)) {
      if (v->sky && v->air) want(LOOK);
      continue;
    }  // a still sky is looked at for its hour alone
    if (v->began) {
      want(5);
      continue;
    }
    if (!v->sky || !clouds.whole()) {
      want(FRAME);
      continue;
    }
    pause = std::max(spent * 2 / 1000, pause ? std::min(pause, rhythm) : rhythm);
  }
  if (pause) {
    sky_due = now + pause;
    want(pause);
  }
  if (next) lv_timer_set_period(timer, next);
  else {
    lv_timer_delete(timer);
    clock = nullptr;
  }
}

static void wake() {
  if (!clock) clock = lv_timer_create(tick, FRAME, nullptr);
  else lv_timer_set_period(clock, FRAME);
}

// ---- a finger on a light ----
static void say_percent(View &v, float level) {
  if (v.percent < 0) return;
  v.words[v.percent].text =
      level > 0 ? screen_text::percent(std::max(1, int(std::lround(level * 100)))) : std::string();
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
  auto level = [&] {
    const int rim = v.w / 24;
    return std::clamp((p.x - a.x1 - rim) / float(v.w - 2 * rim), 0.0f, 1.0f);
  };
  if (code == LV_EVENT_PRESSED) {
    if (owner->index >= model.count || !fresh() || !model.tiles[owner->index].available()) return;
    v.landed = p;
    v.dragging = false;
    v.motion.down = true;
    v.fx = p.x - a.x1;
    v.fy = p.y - a.y1;
    if (v.dims) captured_slider = v.obj;  // the page keeps this card as it is while a finger is on it
    wake();
    return;
  }
  if (!v.motion.down) return;
  if (code == LV_EVENT_PRESSING) {
    if (!fresh()) {
      let_go(v);
      return;
    }
    if (!v.dragging) {
      const int dx = std::abs(p.x - v.landed.x), dy = std::abs(p.y - v.landed.y), far = ui::mm(1) * 7 / 5;
      if (dx < far && dy < far) return;
      if (!v.dims || dy > dx) {
        let_go(v);
        return;
      }  // up or down is no dimming: the screen's own
      v.dragging = true;
    }
    const float to = level();
    v.fx = p.x - a.x1;
    v.fy = std::clamp<int>(p.y - a.y1, 0, v.h);
    if (to == v.motion.finger) return;
    v.motion.finger = to;
    say_percent(v, std::max(0.01f, to));
    advance(v);  // with the finger, not a frame later
    wake();
    return;
  }
  if (code == LV_EVENT_PRESS_LOST) {
    const bool held = v.dragging;
    let_go(v);
    if (held) refresh_tile(owner->index, redraw_log::TileWhy::finger);
    return;
  }
  if (code != LV_EVENT_RELEASED) return;
  if (!v.dragging) {
    let_go(v);
    return;
  }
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
static void unseen(lv_event_t *e) {
  if (of(e)->air) lv_event_stop_processing(e);
}

static void gone(lv_event_t *e) {
  View *v = of(e);
  if (v->saver)
    for (auto *ground : {v->under, lv_obj_get_parent(v->obj)})
      if (lv_obj_is_valid(ground)) lv_obj_remove_event_cb_with_user_data(ground, unseen, v);
  if (v->saver) painter.drop();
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
    do text.pop_back();
    while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80);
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
  const int c =
      std::min({w.base_circle > 0 ? w.base_circle : ui::px(ui::large() ? 54 : 36), v.h - 2 * ui::px(4), v.w - 2 * pad});
  const std::string icon = lv_label_get_text(w.icon);
  const int beside = v.w - 2 * pad - c - gap;
  // A card of one row keeps everything on a line; a taller one has its words at the top and how bright large at the
  // foot.
  const bool row = v.h < std::max(c, lines) + 2 * pad + high(watch_font ? watch_font : name) * 4 / 5;
  const bool stacked = !row && beside < text_width("Mmmmmm", name);
  const int top = row ? (v.h - c) / 2 : pad, left = row ? std::min(pad, std::max(ui::px(6), top)) : pad;
  v.disc = c;
  v.disc_x = left;
  v.disc_y = top;
  kit::place(v.sign, {left, top, c, c});
  const auto look = theme::tile_disc(theme::STATE_OFF, available, false, false);
  v.disc_ground = look.ground;
  v.words.clear();
  v.percent = -1;
  // The sign on the middle of its ink (center_icon).
  lv_font_glyph_dsc_t g{};
  uint32_t i = 0;
  const uint32_t cp = icon.empty() ? 0 : lv_text_encoded_next(icon.c_str(), &i);
  int dy = (c - high(sign)) / 2;
  if (cp && lv_font_get_glyph_dsc(sign, &g, cp, 0))
    dy = c / 2 - (sign->line_height - sign->base_line - g.box_h - g.ofs_y + g.box_h / 2);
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
  else
    v.words.push_back(
        {says && !big ? percent : fit(value, note, room), note, x, y + high(name), room, LV_TEXT_ALIGN_LEFT, soft, 0});
  if (!v.dims) return;
  if (big)
    v.words.push_back(
        {percent, big, pad, v.h - pad - high(big) + big->base_line * 2 / 3, v.w - 2 * pad, LV_TEXT_ALIGN_LEFT, ink, 0});
  v.percent = int(v.words.size()) - 1;
}

static void lay_sky(View &v, Widgets &w, const Tile &t, const std::string &value, int pad) {
  const lv_font_t *name = w.title_font, *note = w.value_font;
  const bool available = fresh() && t.available();
  const uint32_t ink = available ? tone::BRIGHT : theme::hex(theme::INK),
                 soft = available ? tone::BRIGHT : theme::hex(theme::MUTED);
  const std::string now = available && std::isfinite(t.current) ? degrees(t.current) : std::string(),
                    says = available ? weather_text(t.state) : value;
  const int lines = high(name) + high(note), room = v.w - 2 * pad;
  v.disc = 0;
  v.percent = -1;
  v.row = v.h < lines + 2 * pad + high(name);
  v.words.clear();
  // A low card says it on one line, the temperature at its right. Any other from the top: the name, the temperature as
  // large as there is room for, and the weather at the foot; the sun and the moon have the right side.
  const bool row = v.row;
  const int gap = ui::px(ui::large() ? 10 : 6);
  const lv_font_t *big = now.empty() ? nullptr
                         : row       ? largest(now, room / 2, v.h - ui::px(4), note)
                                     : largest(now, room, v.h - 2 * pad - lines + pad / 2, note);
  const int wide = big && row ? text_width(now, big) + gap : 0, top = row ? (v.h - lines) / 2 : pad;
  v.words.push_back(
      {fit(lv_label_get_text(w.title), name, room - wide), name, pad, top, room - wide, LV_TEXT_ALIGN_LEFT, ink, 0});
  v.words.push_back({fit(says, note, room - wide), note, pad, row ? top + high(name) : v.h - pad - high(note),
                     room - wide, LV_TEXT_ALIGN_LEFT, soft, 0});
  if (!big) return;
  const int from = top + high(name), space = v.h - pad - high(note) - from;
  v.words.push_back({now, big, pad, row ? (v.h - high(big)) / 2 : from + std::min((space - high(big)) / 2, ui::px(4)),
                     room, row ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT, ink, 0});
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
  if (!v.air->scene.build(
          {width / each, height / each, tone::DROP, tone::BRIGHT, tone::STAR, tone::SPARK, words, each, FINE}))
    v.air.reset();
  else if (screen_motion::rests()) clouds.make(weather_sky::Clouds::STEPS);
}

void render(Widgets &w, const Tile &t, const std::string &value, int content_w, int content_h) {
  begin_extra(w, Drawn::SCENE, content_w, content_h);
  auto *&obj = w.parts[0];
  View *v = nullptr;
  if (!obj) {
    obj = kit::room(w.extra);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    v = new View();
    v->obj = obj;
    v->sign = w.parts[SIGN] = kit::room(obj);
    views.push_back(v);
    lv_obj_add_event_cb(obj, draw, LV_EVENT_DRAW_MAIN, v);
    lv_obj_add_event_cb(obj, gone, LV_EVENT_DELETE, v);
    for (auto code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST,
                      LV_EVENT_SHORT_CLICKED, LV_EVENT_LONG_PRESSED})
      lv_obj_add_event_cb(obj, finger, code, v);
  } else {
    for (auto *known : views)
      if (known->obj == obj) v = known;
    if (!v) return;
  }
  const int left = lv_obj_get_style_space_left(w.tile, LV_PART_MAIN),
            above = lv_obj_get_style_space_top(w.tile, LV_PART_MAIN);
  const int width = content_w + left + lv_obj_get_style_space_right(w.tile, LV_PART_MAIN),
            height = content_h + above + lv_obj_get_style_space_bottom(w.tile, LV_PART_MAIN);
  kit::place(obj, {-left, -above, width, height});
  const bool sky = t.domain() == Domain::WEATHER, available = fresh() && t.available();
  const bool other = !v->fed || v->entity != t.entity || v->sky != sky || v->w != width || v->h != height;
  if (v->sky != sky) {
    v->glow.reset();
    v->air.reset();
  }
  if (other && captured_slider == obj) let_go(*v);
  v->fed = true;
  v->tag = int(w.index);
  v->entity = t.entity;
  v->sky = sky;
  v->w = width;
  v->h = height;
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
    v->ground = card_surface(w);
    v->dark = theme::dark;
    const bool on = available && t.state == "on";
    const float level = !on                                      ? 0
                        : v->dims && std::isfinite(t.brightness) ? std::clamp(t.brightness / 255, 0.01f, 1.0f)
                                                                 : 1;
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
  for (auto *known : views)
    if (known->saver && lv_obj_get_parent(known->obj) == root) v = known;
  const bool made = !v;
  if (made) {
    auto *obj = kit::room(root);
    lv_obj_move_to_index(obj, 0);
    v = new View();
    v->obj = obj;
    v->sky = v->saver = v->fed = true;
    v->w = overlay_card::screen_width();
    v->h = overlay_card::screen_height();
    lv_obj_set_size(obj, v->w, v->h);
    v->under = lv_screen_active();
    v->large = painter.make(v->w, v->h);
    for (auto *ground : {v->under, root})
      lv_obj_add_event_cb(ground, unseen, (lv_event_code_t) (LV_EVENT_DRAW_MAIN | LV_EVENT_PREPROCESS), v);
    views.push_back(v);
    lv_obj_add_event_cb(obj, draw, LV_EVENT_DRAW_MAIN, v);
    lv_obj_add_event_cb(obj, gone, LV_EVENT_DELETE, v);
  }
  painter.settle();
  painter.forget();
  fill_spec(*v, v->w, v->h, face.alone ? weather_sky::Spec::NONE : weather_sky::Spec::MIDDLE);
  if (v->air)
    tell(*v->air, face.sky, face.air, minutes_of(face.rise), minutes_of(face.set), !made && !screen_motion::rests());
  lv_obj_invalidate(v->obj);
  if (!screen_motion::rests()) wake();
}

void turned() {
  if (!sky_comes)
    for (size_t i = 0; i < model.count && !sky_comes; ++i)
      sky_comes = model.tiles[i].domain() == Domain::WEATHER && shows(model.tiles[i]);
  if ((sky_comes && !clouds.whole()) || !views.empty()) wake();
}

std::string describe() {
  std::string out = clock ? "clock=1 " : "clock=0 ";
  for (const auto *v : views) {
    if (!lv_obj_is_visible(v->obj)) continue;
    lv_area_t a;
    lv_obj_get_coords(v->obj, &a);
    char line[120];
    snprintf(line, sizeof line, "%d:%s:%d,%d,%d,%d:%d:%d;", v->tag, v->sky ? "sky" : "light", int(a.x1), int(a.y1),
             v->w, v->h, int(std::lround(v->motion.level.at * 1000)),
             v->sky ? int(v->air ? v->air->scene.pace() : 0) : int(!v->motion.rests()));
    out += line;
  }
  return out;
}
}  // namespace scene_tiles
}  // namespace runtime_tiles
#endif  // SD_MOD_SCENE_TILES
