// The moving part of a robot's larger tile: module_vacuum_floor.h. A unit of the module vacuum_card of its own for the
// Xtensa literal range, as its other two are.
//
// Only what moved is drawn: the box of the robot before and after a step, at 30 steps a second while it moves, and no
// clock at all while it stands. What is off the glass waits.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_VACUUM_CARD
#include <algorithm>
#include <cstring>
#include "map_robot.h"
#include "module_vacuum_floor.h"
#include "robot_floor.h"
#include "runtime_tiles.h"
#include "vacuum_live.h"

namespace vacuum_floor {
using robot_floor::Does;
using cover_scene::rgb;
constexpr uint32_t FRAME = 33, LOOK = 500, LOOKS = 20000;
constexpr float HALO = 0.55f, WAVE_STRENGTH = 0.8f;
constexpr uint8_t LANE_OWN = 80;  // a lane on a floor plan of one's own: polished, and its planks show

struct Scene {
  lv_obj_t *canvas = nullptr;
  lv_timer_t *clock = nullptr;
  uint32_t stepped = 0;
  bool on_map = false, on_card = false;
  std::string look;  // what the picture was made for: another one is made anew
  // the floor
  robot_floor::Floor floor;
  roomy::List<uint8_t> pixels;  // 5-6-5 and the round corners after it, as LVGL takes a picture with an alpha
  lv_image_dsc_t image{};
  bool dragged = false;
  lv_point_t landed{};
  // the map
  map_robot::Map map;
  std::string entity;
  uint32_t run = 0;
  size_t driven = 0;  // the cells of the lane that are on it
  roomy::List<uint8_t> sprite;
  lv_image_dsc_t lane{}, robot{};
  int x = 0, y = 0, side = 0;
  bool works = false, cleans = false, starts = false, own = false;
  vacuum_live::Spot told{};  // the place it was sent to last
};

static bool seen(const Scene &s) { return lv_obj_is_visible(s.canvas) && (s.on_card || !runtime_tiles::card_open()); }
static robot_floor::Rgb role(theme::Role r) { return rgb(theme::hex(r)); }
static void robot_colours(robot_floor::Colours &c, const std::string &state) {
  const auto &k = theme::floor_drawn[theme::dark ? 1 : 0];
  c.body = rgb(k.body);
  c.rim = rgb(k.rim);
  c.top = rgb(k.top);
  c.lens = rgb(k.lens);
  c.dock = rgb(k.dock);
  c.dock_line = rgb(k.dock_line);
  c.light = rgb(state == "error" ? theme::ha::RED : state == "paused" ? theme::ha::ORANGE : theme::FLOOR_LIGHT);
}

static void picture(lv_image_dsc_t &im, const void *data, size_t bytes, lv_color_format_t format, int w, int h,
                    int stride) {
  im.header = {};
  im.header.magic = LV_IMAGE_HEADER_MAGIC;
  im.header.cf = format;
  im.header.w = w;
  im.header.h = h;
  im.header.stride = stride;
  im.data_size = bytes;
  im.data = static_cast<const uint8_t *>(data);
}

// ---- The floor ----
static void send(Scene &s, robot_floor::Floor::Room q) {
  auto &f = s.floor;
  for (int y = q.y0; y < q.y1; ++y)
    memcpy(&s.pixels[(size_t(y) * f.w + q.x0) * 2], &f.picture[size_t(y) * f.w + q.x0], size_t(q.x1 - q.x0) * 2);
  lv_area_t a;
  lv_obj_get_coords(s.canvas, &a);
  const lv_area_t part{a.x1 + q.x0, a.y1 + q.y0, a.x1 + q.x1 - 1, a.y1 + q.y1 - 1};
  lv_obj_invalidate_area(s.canvas, &part);
}

static void floor_step(Scene &s, float dt) {
  auto &f = s.floor;
  auto a = f.room(f.at);
  f.step(dt);
  auto b = f.room(f.at);
  if (f.fresh) {
    f.fresh = false;
    f.all();
    send(s, {0, 0, f.w, f.h});
    return;
  }
  const robot_floor::Floor::Room q{std::min(a.x0, b.x0), std::min(a.y0, b.y0), std::max(a.x1, b.x1),
                                   std::max(a.y1, b.y1)};
  f.paint(q);
  send(s, q);
}

// ---- The map ----
static void sprite(Scene &s) {
  const auto &r = s.map.robot;
  // Room for its waves while it works (map_robot::wave); a robot that stands keeps the small square of its halo.
  const bool waves = r.glow > 0.02f && !screen_motion::still();
  const int side = int(r.r * (waves ? 2 * map_robot::REACH + 1 : 3.0f)) | 1;
  s.side = side;
  s.x = int(r.at.x) - side / 2;
  s.y = int(r.at.y) - side / 2;
  s.sprite.resize(size_t(side) * side * 4);
  auto *px = reinterpret_cast<uint32_t *>(s.sprite.data());
  s.map.robot.pose();
  // Drawn on black and on white: what differs is what shows through.
  for (int y = 0; y < side; ++y)
    for (int x = 0; x < side; ++x) {
      auto b = rgb(theme::scene::UNLIT), w = rgb(theme::scene::BRIGHT);
      // Its light lies on the floor around it, so a glance at the map finds it: teal at work, orange and red when it
      // stands.
      const float far = std::hypot(s.x + x + 0.5f - r.at.x, s.y + y + 0.5f - r.at.y) / r.r;
      const float halo = far < 1 ? 1 : robot_floor::smooth(1.5f, 1.0f, far);
      const float ring = waves ? map_robot::wave(far, r.t, r.r) * WAVE_STRENGTH : 0;
      const float m = std::max(halo * HALO, ring) * r.glow;
      if (m > 0) {
        b = robot_floor::mix(b, r.c.light, m);
        w = robot_floor::mix(w, r.c.light, m);
      }
      if (far < 1.6f) {
        r.robot(b, s.x + x + 0.5f, s.y + y + 0.5f);
        r.robot(w, s.x + x + 0.5f, s.y + y + 0.5f);
      }
      const int a = std::clamp(255 - (w.g - b.g), 0, 255);
      auto c = [&](int k) { return a ? uint32_t(std::min(255, k * 255 / a)) : 0u; };
      px[size_t(y) * side + x] = uint32_t(a) << 24 | c(b.r) << 16 | c(b.g) << 8 | c(b.b);
    }
}

static void map_redraw(Scene &s) {
  lv_area_t a;
  lv_obj_get_coords(s.canvas, &a);
  auto room = [&] {
    const lv_area_t part{a.x1 + s.x - 1, a.y1 + s.y - 1, a.x1 + s.x + s.side, a.y1 + s.y + s.side};
    lv_obj_invalidate_area(s.canvas, &part);
  };
  room();
  sprite(s);
  room();
}

// Somebody has this robot's map before them: the app asks a robot where it is only then (vacuum_live.py). Its maker's
// service answers so many questions and no more.
static void looks(const std::string &entity, uint32_t now) {
  static std::string last;
  static uint32_t at = 0;
  if (!runtime_tiles::awake() || (entity == last && at && now - at < LOOKS)) return;
  last = entity;
  at = now | 1;
  runtime_tiles::library_event("esphome.screen_robot", {{"entity", entity}});
}

// ---- Time ----
static void tick(lv_timer_t *timer) {
  auto &s = *static_cast<Scene *>(lv_timer_get_user_data(timer));
  if (!seen(s)) {
    s.stepped = 0;
    lv_timer_set_period(timer, LOOK);
    return;
  }
  const uint32_t now = esphome::millis(), since = s.stepped ? now - s.stepped : FRAME;
  s.stepped = now;
  const float dt = std::min<uint32_t>(100, since) / 1000.0f;
  if (s.on_map && s.works) looks(s.entity, now);
  if (s.on_map) {
    s.map.step(dt, s.works, s.starts, s.cleans, s.cleans && vacuum_live::waits(s.entity, now));
    map_redraw(s);
  } else floor_step(s, dt);
  if (screen_motion::rests() || !(s.on_map ? s.map.moving(s.works, s.starts) : s.floor.moving())) {
    lv_timer_delete(timer);
    s.clock = nullptr;
    s.stepped = 0;
    return;
  }
  lv_timer_set_period(timer, FRAME);
}

static void wake(Scene &s) {
  if (!s.clock && !screen_motion::rests()) s.clock = lv_timer_create(tick, FRAME, &s);
}

void floor(Scene *&held, lv_obj_t *canvas, const Robot &robot, bool wood, int round) {
  if (!held) held = new Scene();
  auto &s = *held;
  s.canvas = canvas;
  s.on_map = false;
  lv_obj_update_layout(canvas);
  const int w = lv_obj_get_width(canvas), h = lv_obj_get_height(canvas);
  auto &f = s.floor;
  const auto &k = theme::floor_drawn[theme::dark ? 1 : 0];
  auto &c = f.c;
  robot_colours(c, robot.state);
  c.ground = wood ? rgb(k.plank) : role(theme::TRACK);
  c.lane = wood ? rgb(k.plank_clean) : rgb(theme::field(theme::ha::TEAL, 52));
  c.lane_back = wood ? rgb(k.plank_clean_back) : rgb(theme::field(theme::ha::TEAL, 30));
  c.dust = wood ? rgb(k.plank_dust) : role(theme::OFF);
  c.shade = rgb(wood ? k.plank_shade : k.shade);
  const std::string look =
      std::to_string(w) + "x" + std::to_string(h) + (wood ? "w" : "f") + (theme::dark ? "d" : "l") + robot.entity;
  const bool fresh = look != s.look;
  if (fresh) {
    s.look = look;
    f.size(w, h, std::clamp(h * 0.145f, float(ui::mm(3)), float(ui::mm(8))), wood);
    s.pixels.assign(size_t(w) * h * 3, 255);
    uint8_t *alpha = &s.pixels[size_t(w) * h * 2];
    for (int y = 0; y < std::min(round, h); ++y)
      for (int x = 0; x < w; ++x) {
        const float dx = std::max(0.0f, std::max(round - (x + 0.5f), (x + 0.5f) - (w - round))),
                    dy = round - (y + 0.5f);
        if (dx > 0) alpha[size_t(y) * w + x] = uint8_t(robot_floor::clamp01(round + 0.5f - std::hypot(dx, dy)) * 255);
      }
  }
  const auto &state = robot.state;
  const Does now = robot.starting                         ? f.does  // where it was, until it goes
                   : state == "cleaning"                  ? Does::CLEAN
                   : state == "paused" || state == "idle" ? Does::PAUSE
                   : state == "returning"                 ? Does::HOME
                   : state == "error"                     ? Does::ERROR
                                                          : Does::REST;
  if (fresh && now != Does::REST) {
    // A run that was on its way already: the robot as far along its lanes as it is.
    f.along(robot.progress >= 0 ? std::clamp(robot.progress, 4, 96) / 100.0f : 0.38f);
    f.does = now;
    f.glow = f.glow_to();
    if (now != Does::CLEAN) f.speed = 0;
  } else f.say(now);
  f.waits = robot.starting;
  if (fresh || f.fresh || !s.clock) {
    f.fresh = false;
    f.all();
    send(s, {0, 0, f.w, f.h});
  }
  if (f.moving()) wake(s);
}

bool map(Scene *&held, lv_obj_t *canvas, const Robot &robot, bool on_card) {
  const auto *place = vacuum_live::place(robot.entity);
  if (!place) return false;
  if (!held) held = new Scene();
  auto &s = *held;
  auto &m = s.map;
  s.canvas = canvas;
  s.on_map = true;
  s.on_card = on_card;
  s.entity = robot.entity;
  s.own = robot.own;
  lv_obj_update_layout(canvas);
  const std::string look = robot.entity + (theme::dark ? "d" : "l");
  const bool made = m.size(lv_obj_get_width(canvas), lv_obj_get_height(canvas), place->ratio / 1000.0f,
                           std::max(ui::mm(17) / 10.0f, 9.0f), place->across / 10000.0f, ui::mm(4));
  robot_colours(m.robot.c, robot.state);
  m.robot.c.shade = rgb(theme::floor_drawn[theme::dark ? 1 : 0].shade);
  auto at = [&](vacuum_live::Spot p) { return m.place(p.first / 10000.0f, p.second / 10000.0f); };
  if (made || s.run != place->run || s.look != look) {
    s.run = place->run;
    s.look = look;
    s.driven = 0;
    m.clear();
    for (size_t i = 1; i < place->lane.size(); ++i)
      if (place->lane[i] != vacuum_live::BLIND && place->lane[i - 1] != vacuum_live::BLIND)
        m.wipe(at(place->lane[i - 1]), at(place->lane[i]));
    lv_obj_invalidate(canvas);
  }
  if (s.driven < place->driven.size() && place->columns) {
    for (; s.driven < place->driven.size(); ++s.driven) {
      const uint32_t i = place->driven[s.driven];
      m.dab(m.place((i % place->columns + 0.5f) / place->columns, (i / place->columns + 0.5f) / place->rows));
    }
    lv_obj_invalidate(canvas);
  }
  s.cleans = robot.state == "cleaning";
  s.works = s.cleans || robot.state == "returning";
  s.starts = robot.starting;
  m.report(place->at.first / 10000.0f, place->at.second / 10000.0f,
           m.known && vacuum_live::far(*place, s.told, place->at));
  s.told = place->at;
  map_redraw(s);
  if (m.moving(s.works, s.starts)) wake(s);
  return true;
}

void paint(Scene *held, lv_event_t *e) {
  if (!held) return;
  auto &s = *held;
  lv_area_t a;
  lv_obj_get_coords(s.canvas, &a);
  lv_draw_image_dsc_t d;
  lv_draw_image_dsc_init(&d);
  if (!s.on_map) {
    if (s.pixels.empty()) return;
    picture(s.image, s.pixels.data(), s.pixels.size(), LV_COLOR_FORMAT_RGB565A8, s.floor.w, s.floor.h, s.floor.w * 2);
    d.src = &s.image;
    lv_draw_image(lv_event_get_layer(e), &d, &a);
    return;
  }
  if (s.map.lane.empty() || !s.side) return;
  picture(s.lane, s.map.lane.data(), s.map.lane.size(), LV_COLOR_FORMAT_A8, s.map.w, s.map.h, s.map.w);
  d.src = &s.lane;
  d.recolor = lv_color_hex(theme::scene::BRIGHT);
  d.recolor_opa = LV_OPA_COVER;
  d.opa = s.own ? LANE_OWN : theme::dark ? 70 : 150;
  lv_draw_image(lv_event_get_layer(e), &d, &a);
  lv_draw_image_dsc_init(&d);
  picture(s.robot, s.sprite.data(), s.sprite.size(), LV_COLOR_FORMAT_ARGB8888, s.side, s.side, s.side * 4);
  d.src = &s.robot;
  const lv_area_t at{a.x1 + s.x, a.y1 + s.y, a.x1 + s.x + s.side - 1, a.y1 + s.y + s.side - 1};
  lv_draw_image(lv_event_get_layer(e), &d, &at);
}

// The robot comes along with the finger that took it. Out of its dock it is to start, back at its dock to stay there.
Took finger(Scene *held, lv_event_code_t code, const std::string &state) {
  if (!held || held->on_map) return Took::NOTHING;
  auto &s = *held;
  auto &f = s.floor;
  lv_point_t p{};
  if (auto *input = lv_indev_active()) lv_indev_get_point(input, &p);
  lv_area_t a;
  lv_obj_get_coords(s.canvas, &a);
  const float x = p.x - a.x1, y = p.y - a.y1;
  if (code == LV_EVENT_PRESSED) {
    s.dragged = false;
    if (!f.on_robot(x, y)) return Took::NOTHING;
    s.landed = p;
    f.hand = f.at;
    f.finger = true;
    wake(s);
    return Took::TAKEN;
  }
  if (!f.finger) return s.dragged ? Took::TAKEN : Took::NOTHING;
  if (code == LV_EVENT_PRESSING) {
    const int dx = p.x - s.landed.x, dy = p.y - s.landed.y;
    if (dx * dx + dy * dy > ui::mm(1) * ui::mm(1) * 2) s.dragged = true;
    if (s.dragged) f.hand = {x, y};
    return Took::TAKEN;
  }
  if (code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return s.dragged ? Took::TAKEN : Took::NOTHING;
  f.finger = false;
  if (!s.dragged) return Took::NOTHING;
  if (code == LV_EVENT_PRESS_LOST) return Took::TAKEN;  // something else took the finger: it finds its own way back
  if (f.by_dock()) return state == "docked" ? Took::TAKEN : Took::HOME;
  return state == "cleaning" ? Took::TAKEN : Took::START;
}

void release(Scene *&held) {
  if (!held) return;
  if (held->clock) lv_timer_delete(held->clock);
  delete held;
  held = nullptr;
}
}  // namespace vacuum_floor
#endif  // SD_MOD_VACUUM_CARD
