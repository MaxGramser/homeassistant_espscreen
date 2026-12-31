// The instruments of the console and the widgets of the column, as spot_view.h says: one object a card, painted in its
// draw event. A unit of its own for the Xtensa literal range (docs/RELEASING.md).
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_SECTIONS
#include "runtime_tiles.h"
#include "meter_paint.h"
#ifdef SD_MOD_LIVING_ICONS
#include "module_living_icons.h"
#endif
#include "pressure.h"
#include "screen_motion.h"
#include "spot_modes.h"
#include "spot_rule.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <string>
#include <vector>

namespace spot_view {
namespace rt = runtime_tiles;
using rt::Domain;
using rt::Tile;
using rt::Widgets;

struct Word {
  std::string s;
  const lv_font_t *font = nullptr;
  int x = 0, y = 0, w = 0;
  uint32_t ink = 0;
  lv_text_align_t align = LV_TEXT_ALIGN_LEFT;
};

struct Bar {
  int x, y, w, h;
  uint32_t ink;
  uint32_t to = 0;  // its colour at the right end, where it runs from one to another
  bool runs = false;
  int radius = LV_RADIUS_CIRCLE;
  int rim = 0;  // a ring this thick, not a disc
};

constexpr uint32_t GLIDE_MS = 600;  // a glide is as good as there

struct View : rt::FaceState {
  lv_obj_t *obj = nullptr;
  int w = 0, h = 0;
  std::vector<Word> words;
  std::vector<Bar> bars;
  std::vector<float> day;  // a sensor's day, a line in this box
  int day_x = 0, day_y = 0, day_w = 0, day_h = 0;
  // A widget: how far under its line its words begin, and whether it has one (the first of a column has none).
  int pad = 0, inset = 0;
  bool line = false;
  // The instrument: a ring of 270 degrees that turns, a whole one that says a state, or none.
  bool dial = false, turns = false, whole = false, face = false;
  int cx = 0, cy = 0, d = 0, thick = 0, disc = 0;
  int foot = 0;         // the round key in the opening of a thermostat's ring, as wide as this; 0 for none
  bool cover = false;   // the player's cover lies in its disc
  int notice = -1;      // what a robot asks for: how grave (Extra::Notice::level), -1 for nothing
  uint32_t ground = 0;  // what the console stands on, the rim of its badge
  uint32_t ring = 0, rail = 0, disc_ink = 0;
  float level = NAN, now = NAN;  // 0 to 1: what it is set to, and where the room is
  // A finger on it.
  bool down = false, dragging = false, on_foot = false;
  float finger = NAN;
  // What moves by itself: the ring glides to a new level, a light goes round while a robot or a lock is at work, and a
  // player that plays has its bars.
  std::string entity;
  float from = NAN, phase = 0;  // `from`: where the ring stood when the glide began, NAN at rest
  uint32_t began = 0;
  bool works = false, plays = false;
  uint32_t stepped = 0, light = 0;
  bool rests() const { return !this->works && !this->plays && !this->glides(); }
  bool glides() const { return std::isfinite(this->from) && std::isfinite(this->level); }
  // Where the ring stands at this moment. By the clock and not by steps, so a glide that nobody saw is simply over.
  float shown(uint32_t now) const {
    if (this->dragging) return this->finger;
    if (!this->glides() || now - this->began >= GLIDE_MS) return this->level;
    return this->level + (this->from - this->level) * std::exp(-0.009f * float(now - this->began));
  }
  // The level has changed: from `at` on its way to it.
  void glide(float at, uint32_t now) {
    this->from = at == this->level ? NAN : at;
    this->began = now;
  }
};

static View *view_of(lv_obj_t *canvas) { return rt::state_under<View>(canvas, rt::Drawn::SPOT); }
static int line_of(const lv_font_t *f) { return f ? lv_font_get_line_height(f) : 0; }

static bool covers(const lv_font_t *f, const std::string &s) {
  if (!f || line_of(f) < 12) return false;
  lv_font_glyph_dsc_t g;
  uint32_t i = 0;
  while (i < s.size()) {
    const uint32_t cp = lv_text_encoded_next(s.c_str(), &i);
    if (cp != ' ' && !lv_font_get_glyph_dsc(f, &g, cp, 0)) return false;
  }
  return true;
}

// The largest of the board's fonts that has these characters and fits.
static const lv_font_t *largest(const std::string &s, int width, int height) {
  const lv_font_t *best = nullptr;
  for (const lv_font_t *f : {rt::bedside_font, rt::tile_font, rt::display_font, rt::large_setpoint_font,
                             rt::setpoint_font, rt::clock_font, rt::watch_value_font, rt::watch_font, rt::control_font})
    if (covers(f, s) && line_of(f) * 3 / 4 <= height && rt::text_width(s, f) <= width &&
        (!best || line_of(f) > line_of(best)))
      best = f;
  return best ? best : rt::small_font;
}

// ---- Painting
static float point_angle(float f) { return 135 + 270 * f; }
static int foot_y(const View &v) { return v.cy + v.d * 43 / 100; }

// The cover stands in the disc once it is here; until then the disc is the plain key.
static bool cover_here(const View &v) {
  if (!v.cover) return false;
  const Widgets *w = rt::extra_owner(lv_obj_get_parent(v.obj));
  return w && w->picture && !lv_obj_has_flag(w->picture, LV_OBJ_FLAG_HIDDEN);
}

// A sensor's day as one line in the ink of the words, without a ground under it: it is read as a word is.
static void paint_day(lv_layer_t *layer, const View &v, int ox, int oy) {
  meter_paint::Look look;
  look.history = v.day;
  look.own = theme::hex(theme::INK);
  look.plan.line = {v.day_x, v.day_y, v.day_w, v.day_h};
  look.plan.stroke = std::max(2, ui::px(3));
  meter_paint::paint_graph(layer, look, ox, oy, false);
}

// A whole ring: as full as it is, or with the light that goes round while something is at work.
static void paint_whole(lv_layer_t *layer, const View &v, int cx, int cy, float level) {
  meter_paint::arc(layer, cx, cy, v.d, v.thick, 0, 359.9f, v.rail);
  if (std::isfinite(level) && level > 0.004f)
    meter_paint::arc(layer, cx, cy, v.d, v.thick, 270, 270 + 359.9f * level, v.ring);
  if (v.works) {
    // The light and its tail, the last of it hardly there; its pieces cut straight, its head round.
    constexpr int TAIL = 14, STEP = 9;
    const float head = 630 + 360 * v.phase;
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.width = v.thick;
    d.center = {cx, cy};
    d.radius = v.d / 2;
    for (int i = TAIL; i > 0; --i) {
      d.color = lv_color_hex(theme::mix(v.light, v.rail, uint8_t(255 * (TAIL + 1 - i) / (TAIL + 1))));
      d.start_angle = lv_value_precise_t(std::fmod(head - i * STEP - 1, 360.0f));
      d.end_angle = lv_value_precise_t(std::fmod(head - (i - 1) * STEP, 360.0f));
      lv_draw_arc(layer, &d);
    }
    meter_paint::arc(layer, cx, cy, v.d, v.thick, head - 2, head, v.light);
  }
}

// The open ring of what is turned: how far it is set, where the room is, and its handle.
static void paint_open(lv_layer_t *layer, const View &v, int cx, int cy, float level) {
  meter_paint::arc(layer, cx, cy, v.d, v.thick, 135, 405, v.rail);
  const float r = v.d / 2.0f - v.thick / 2.0f;
  const auto on = [&](float f, float radius, int size, uint32_t ink) {
    const float t = point_angle(f) * 3.14159265f / 180;
    const int x = cx + int(std::lround(radius * std::cos(t))), y = cy + int(std::lround(radius * std::sin(t)));
    meter_paint::rect(layer, x - size / 2, y - size / 2, size, size, ink, LV_RADIUS_CIRCLE);
  };
  if (std::isfinite(level)) {
    // A thermostat lights the way from the room to what it is set to, any other from the start.
    const float from = std::isfinite(v.now) ? std::min(v.now, level) : 0,
                to = std::isfinite(v.now) ? std::max(v.now, level) : level;
    if ((to - from) * 270 > 1)
      meter_paint::arc(layer, cx, cy, v.d, v.thick, point_angle(from), point_angle(to), v.ring);
  }
  if (std::isfinite(v.now)) on(v.now, r, std::max(4, v.thick / 2), theme::hex(theme::INK));
  if (std::isfinite(level) && v.turns) {
    on(level, r, v.thick * 2, theme::hex(theme::KNOB));
    on(level, r, v.thick * 2 - 2 * std::max(2, v.thick / 4), v.ring);
  }
}

// What stands in the ring and in its opening.
static void paint_keys(lv_layer_t *layer, const View &v, int cx, int cy, int oy) {
  if (cover_here(v)) {
    // A breath of dark over the cover, so the key on it reads on every cover there is.
    lv_draw_rect_dsc_t shade;
    lv_draw_rect_dsc_init(&shade);
    shade.radius = LV_RADIUS_CIRCLE;
    shade.bg_color = lv_color_hex(theme::hex(theme::CAMERA_PAGE));
    shade.bg_opa = LV_OPA_40;
    const lv_area_t at{cx - v.disc / 2, cy - v.disc / 2, cx + v.disc / 2 - 1, cy + v.disc / 2 - 1};
    lv_draw_rect(layer, &shade, &at);
  } else if (v.disc)
    meter_paint::rect(layer, cx - v.disc / 2, cy - v.disc / 2, v.disc, v.disc, v.disc_ink, LV_RADIUS_CIRCLE);
  if (v.foot)
    meter_paint::rect(layer, cx - v.foot / 2, oy + foot_y(v) - v.foot / 2, v.foot, v.foot, theme::hex(theme::KEY),
                      LV_RADIUS_CIRCLE);
}

// The bars of a player that plays, in the opening of its ring.
static void paint_playing(lv_layer_t *layer, const View &v, int ox, int oy) {
  constexpr int BARS = 4;
  const int bar = std::max(3, v.thick * 2 / 5), step = bar * 2, tall = v.d / 7;
  const int x = ox + v.cx - (BARS * step - (step - bar)) / 2, y = oy + v.cy + v.d * 43 / 100;
  for (int i = 0; i < BARS; ++i) {
    const float t = v.phase * 2 * 3.14159265f;
    const float up = 0.55f + 0.45f * std::sin(t * float(2 + i % 2) + i * 1.9f);
    const int h = std::max(bar, int(tall * up));
    meter_paint::rect(layer, x + i * step, y - h / 2, bar, h, v.ring, LV_RADIUS_CIRCLE);
  }
}

// A widget's bars: the days of the weather, a calendar's marks.
static void paint_bars(lv_layer_t *layer, const View &v, int ox, int oy) {
  for (const auto &b : v.bars) {
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = b.radius;
    d.bg_color = lv_color_hex(b.ink);
    if (b.rim) {
      d.bg_opa = LV_OPA_TRANSP;
      d.border_color = lv_color_hex(b.ink);
      d.border_width = b.rim;
    } else if (b.runs) {
      d.bg_grad.dir = LV_GRAD_DIR_HOR;
      d.bg_grad.stops_count = 2;
      d.bg_grad.stops[0] = {lv_color_hex(b.ink), LV_OPA_COVER, 0};
      d.bg_grad.stops[1] = {lv_color_hex(b.to), LV_OPA_COVER, 255};
    }
    const lv_area_t at{ox + b.x, oy + b.y, ox + b.x + b.w - 1, oy + b.y + b.h - 1};
    lv_draw_rect(layer, &d, &at);
  }
}

static void paint_words(lv_layer_t *layer, const View &v, int ox, int oy) {
  for (const auto &t : v.words) {
    meter_card::Text m;
    m.s = t.s;
    m.x = t.x;
    m.y = t.y;
    m.w = t.w;
    m.align = t.align == LV_TEXT_ALIGN_CENTER  ? meter_card::CENTRE
              : t.align == LV_TEXT_ALIGN_RIGHT ? meter_card::RIGHT
                                               : meter_card::LEFT;
    const bool on_cover = v.cover && &t == v.words.data() && cover_here(v);
    meter_paint::words(layer, m, t.font, on_cover ? theme::hex(theme::CAMERA_INK) : t.ink, ox, oy);
  }
}

static void paint(lv_event_t *e) {
  auto *canvas = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  rt::CardScope look(canvas);  // drawn by LVGL, in its card's look (docs/THEME.md "A card's look")
  View *v = view_of(canvas);
  if (!v) return;
  lv_layer_t *layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(canvas, &a);
  if (v->line) meter_paint::rect(layer, a.x1 + v->inset, a.y1, v->w, 1, theme::hex(theme::TICK));
  const int ox = a.x1 + v->inset, oy = a.y1 + v->pad;
  if (v->dial) {
    const int cx = ox + v->cx, cy = oy + v->cy;
    const float level = v->shown(esphome::millis());
    if (v->whole) paint_whole(layer, *v, cx, cy, level);
    else paint_open(layer, *v, cx, cy, level);
    paint_keys(layer, *v, cx, cy, oy);
    // On the icon's disc, at its top right, as on a tile.
    if (v->notice >= 0) rt::vacuum_notices::disc_badge(layer, cx, cy, v->disc, v->notice, v->ground);
  }
  if (v->plays) paint_playing(layer, *v, ox, oy);
  paint_bars(layer, *v, ox, oy);
  if (!v->day.empty()) paint_day(layer, *v, ox, oy);
  paint_words(layer, *v, ox, oy);
}

// ---- What an instrument sets
static bool can_turn(const Tile &t) {
  switch (t.domain()) {
    case Domain::LIGHT: return tile_controls::light_dims(t);
    case Domain::CLIMATE:
    case Domain::WATER_HEATER: return std::isfinite(t.target) && t.state != "off";
    case Domain::MEDIA_PLAYER: return std::isfinite(t.volume);
    case Domain::COVER: return std::isfinite(t.position);
    case Domain::FAN: return std::isfinite(t.percentage);
    case Domain::HUMIDIFIER: return std::isfinite(t.target);
    case Domain::NUMBER:
    case Domain::INPUT_NUMBER: return t.maximum > t.minimum;
    default: return false;
  }
}

static bool warm(const Tile &t) { return t.domain() == Domain::CLIMATE || t.domain() == Domain::WATER_HEATER; }
static float set_point(const Tile &t, float f) {
  const float step = tile_controls::edit_step(t);
  return std::clamp(t.minimum + std::round(f * (t.maximum - t.minimum) / step) * step, t.minimum, t.maximum);
}

static float share(const Tile &t, float value) {
  return t.maximum > t.minimum ? std::clamp((value - t.minimum) / (t.maximum - t.minimum), 0.0f, 1.0f) : NAN;
}

static float level_of(const Tile &t) {
  if (warm(t)) return t.state == "off" ? NAN : share(t, t.target);
  const float raw = rt::slider_value(t) / 1000.0f;
  return t.domain() == Domain::COVER ? 1 - raw : raw;  // open is full, as the word under it says
}

static std::string degrees(float v) {
  char b[16];
  snprintf(b, sizeof b, std::fabs(v - std::round(v)) < 0.05f ? "%.0f" : "%.1f", static_cast<double>(v));
  return screen_text::localize(b) + "°";
}

static std::string said(const Tile &t, float f) {
  if (warm(t)) return degrees(set_point(t, f));
  if (t.domain() == Domain::NUMBER || t.domain() == Domain::INPUT_NUMBER)
    return screen_text::localize(plugin_wish::number(set_point(t, f)));
  return screen_text::percent(int(std::lround(f * 100)));
}

// The icon by itself in a ring, large where the large font has it.
static const lv_font_t *glyph_alone(const std::string &icon) {
  const lv_font_t *big = rt::large_icon_face(icon);
  return big ? big : rt::tile_icon_font();
}

// The disc in a ring, with air between the two for a badge on its edge.
static int disc_in(const View &v) { return v.d * 52 / 100; }

// The icon on a disc: the large one where it leaves a rim of the disc's own size round it.
static const lv_font_t *glyph_on(int disc, const std::string &icon) {
  const lv_font_t *big = rt::large_icon_face(icon);
  return big && line_of(big) <= disc * 62 / 100 ? big : rt::tile_icon_font();
}

std::string shortened(std::string s, const lv_font_t *font, int width) {
  if (s.empty() || !font || rt::text_width(s, font) <= width + 1) return s;
  while (!s.empty() && rt::text_width(s + "…", font) > width) {
    while (s.size() > 1 && (uint8_t(s.back()) & 0xC0) == 0x80) s.pop_back();
    s.pop_back();
  }
  while (!s.empty() && s.back() == ' ') s.pop_back();
  return s + "…";
}

static void shorten(View &v) {
  for (auto &t : v.words) t.s = shortened(std::move(t.s), t.font, t.w);
}

// The font of the number in a ring: one for every value it can have, measured on the widest (a half degree, a hundred
// per cent), so it has air inside the ring and never changes size while a finger turns it.
static const lv_font_t *number_font(const View &v, const Tile &t, const std::string &s) {
  std::string widest = warm(t) ? degrees(20.5f) : screen_text::percent(100);
  if (s.size() > widest.size()) widest = s;
  return largest(widest, v.d * 54 / 100, v.d * 30 / 100);
}

static void centre(View &v, const std::string &s, const lv_font_t *f, uint32_t ink) {
  v.words[0] = {s, f, v.cx - v.d / 2, v.cy - line_of(f) / 2, v.d, ink, LV_TEXT_ALIGN_CENTER};
}

// ---- What moves by itself
static lv_timer_t *beat = nullptr;

// Whether somebody sees this ring change: not on a page that is only just opening, nor under a card.
static bool in_sight(lv_obj_t *ring, uint32_t now) {
  return lv_obj_is_visible(ring) && !rt::card_open() && now - rt::last_turn_ms >= 400;
}

static void tick(lv_timer_t *timer) {
  constexpr uint32_t STEP[] = {66, 130, 260}, LOOK = 500;  // ms, by what the governor leaves the background
  const uint32_t now = esphome::millis();
  bool moves = false, waits = false;
  rt::each_card([&](Widgets &w) {
    if (w.spot != CONSOLE || w.drawn != rt::Drawn::SPOT || !w.parts[0]) return;
    View *v = view_of(w.parts[0]);
    if (!v || v->rests()) return;
    // A page that turns, a card over the page and a finger on another ring have the glass to themselves.
    if (!in_sight(v->obj, now) || rt::captured_slider) {
      v->stepped = 0;
      waits = true;
      return;
    }
    const float dt = std::min<uint32_t>(200, v->stepped ? now - v->stepped : STEP[0]) / 1000.0f;
    v->stepped = now;
    if (v->glides() && now - v->began >= GLIDE_MS) v->from = NAN;  // drawn once more, at its level
    v->phase = std::fmod(v->phase + dt / 2.4f, 1.0f);
    lv_area_t a;
    lv_obj_get_coords(v->obj, &a);
    const int half = v->d / 2 + v->thick;
    const lv_area_t ring{a.x1 + v->cx - half, a.y1 + v->cy - half, a.x1 + v->cx + half, a.y1 + v->cy + half};
    lv_obj_invalidate_area(v->obj, &ring);
    moves = true;
  });
  if (moves) lv_timer_set_period(timer, STEP[std::min<uint8_t>(2, pressure::level_of(pressure::BACKGROUND))]);
  else if (waits) lv_timer_set_period(timer, LOOK);
  else {
    lv_timer_delete(timer);
    beat = nullptr;
  }
}

// An icon of the instrument that moves while it is at work (docs/MOTION.md): an object of its own, over the canvas.
static void living(Widgets &w, const std::string &glyph, const lv_font_t *f, uint32_t ink, int cx, int cy, bool runs) {
  auto *&label = w.parts[1];
  if (!label) label = kit::icon(w.extra, glyph, {.font = f});
  lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_style_text_font(label, f, 0);
  lv_obj_set_style_text_color(label, lv_color_hex(ink), 0);
  lv_label_set_text(label, glyph.c_str());
  lv_obj_set_width(label, line_of(f) * 2);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t *canvas = w.parts[0];
  lv_obj_set_pos(label, lv_obj_get_style_x(canvas, LV_PART_MAIN) + cx - line_of(f),
                 lv_obj_get_style_y(canvas, LV_PART_MAIN) + cy - line_of(f) / 2);
#ifdef SD_MOD_LIVING_ICONS
  living_icons::dress(label, runs);
#endif
}

// Each kind of instrument sets its ring and what stands in it, and says its state in words.
static std::string thermostat(Widgets &w, const Tile &t, View &v, uint32_t ink, uint32_t muted) {
  v.level = level_of(t);
  v.now = share(t, t.current);
  const bool off = t.state == "off";
  const std::string big = degrees(off ? t.current : t.target);
  centre(v, big, number_font(v, t, big), ink);
  using namespace rt;
  const std::string state = off ? std::string(tr(txt::ha_off)) : fill(txt::climate_now, "value", degrees(t.current));
  // The one key in the opening of its ring: the mode it is in, in its colour and moving while it is at work, and a
  // tap opens every mode and off.
  const std::string mode = tile_controls::current_mode(t);
  const bool works = !off && tile_controls::at_work(t);
  const bool cools = works && t.extra().hvac_action == "cooling", heats = works && t.extra().hvac_action == "heating";
  v.foot = v.d * 27 / 100;
  living(w,
         off     ? tile_controls::glyph::POWER
         : cools ? tile_controls::glyph::SNOWFLAKE
         : heats ? tile_controls::glyph::FIRE
                 : tile_controls::thermostat_mode_icon(t, mode),
         line_of(tile_icon_font()) <= v.foot * 3 / 4 ? tile_icon_font() : mini_icon_font, works ? v.ring : muted, v.cx,
         foot_y(v), works);
  return state;
}

static std::string player(Widgets &w, const Tile &t, View &v) {
  const std::string icon = media_card::playing(t.state) ? "\U000F03E4" : "\U000F040A";
  v.level = v.turns ? level_of(t) : NAN;
  v.plays = media_card::playing(t.state);
  v.disc = disc_in(v);
  v.disc_ink = theme::hex(theme::INK);
  v.cover = !t.extra().media_picture.empty() && theme::shades();
  centre(v, icon, glyph_on(v.disc, icon), theme::hex(theme::CARD));
  return t.extra().media_title;
}

// A lock is a ring that is closed or not, in the colours of its own card.
static std::string lock(Widgets &w, const Tile &t, View &v) {
  const std::string icon = rt::icon_for(t);
  const bool shut = t.state == "locked";
  v.works = t.state == "locking" || t.state == "unlocking";
  v.whole = shut || v.works;
  v.light = theme::foreground(rt::lock_accent(t));  // orange while it waits for the second tap, as on its tile
  v.level = 1;
  v.ring = v.works ? v.rail : v.light;
  v.disc = disc_in(v);
  v.disc_ink = shut ? theme::hex(theme::KEY) : v.ring;
  centre(v, icon, glyph_on(v.disc, icon), shut ? v.ring : theme::hex(theme::ON_ACCENT));
  return rt::tile_line(t, w.index, false).text;
}

// One round key: its ring is lit while it is on, or as full as its battery.
static std::string round_key(Widgets &w, const Tile &t, View &v, bool on, uint32_t own, uint32_t ink) {
  const std::string icon = rt::icon_for(t);
  const float battery = t.domain() == Domain::VACUUM ? t.battery : NAN;
  v.level = std::isfinite(battery) ? battery / 100 : on ? 1 : 0;
  if (std::isfinite(battery)) v.ring = theme::foreground(battery < 20 ? theme::ha::RED : theme::ha::GREEN);
  v.disc = disc_in(v);
  const bool runs = rt::says_last_run(t) || t.is_button();
  v.disc_ink = on || runs || std::isfinite(battery) ? ink : theme::hex(theme::KEY);
  const uint32_t glyph = on || runs || std::isfinite(battery) ? theme::hex(theme::CARD) : theme::hex(theme::MUTED);
  v.works = t.domain() == Domain::VACUUM && tile_controls::at_work(t);  // from the tap that starts it
  v.light = theme::mix(theme::scene::BRIGHT, theme::foreground(own), 60);
  if (v.works) v.ring = v.rail;  // the light goes round where the battery stands at rest
  if (t.domain() == Domain::VACUUM) living(w, icon, glyph_on(v.disc, icon), glyph, v.cx, v.cy, v.works);
  else centre(v, icon, glyph_on(v.disc, icon), glyph);
  if (runs) {
    v.level = 0;
    v.rail = theme::hex(theme::KEY);
    return "";
  }
  if (std::isfinite(battery) && (!on || v.works)) return screen_text::percent(int(std::lround(battery)));
  return rt::tile_line(t, w.index, false).text;
}

// The line under a ring. Air at both sides, so the lines of rings beside each other never run together; one that is
// wider rolls by (rolling_line.h), in a label of its own over the canvas, and ends in dots where `rolls` is off or the
// glass is still.
static void line_under(Widgets &w, View &v, const std::string &s, const lv_font_t *f, int y, uint32_t ink, bool rolls) {
  const int air = ui::px(14), room = v.w - 2 * air;
  if (rt::text_width(s, f) <= room || !rolls) {
    v.words.push_back({s, f, air, y, room, ink, LV_TEXT_ALIGN_CENTER});
    return;
  }
  auto *&label = w.parts[2];
  if (!label) label = kit::words(w.extra, "", {.font = f});
  lv_obj_remove_flag(label, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_style_text_font(label, f, 0);
  lv_obj_set_style_text_color(label, lv_color_hex(ink), 0);
  lv_obj_t *canvas = w.parts[0];
  kit::place(label, {int(lv_obj_get_style_x(canvas, LV_PART_MAIN)) + air,
                     int(lv_obj_get_style_y(canvas, LV_PART_MAIN)) + y, room, line_of(f)});
  rolling_line::roll(label);
  rt::label(label, s);
}

// What came of a finger (docs/OPTIMISTIC.md), where the ring cannot show it: "No response", "Refused", a lock that asks
// for its second tap, a robot on its way to what it was told, and the wait on a glass that keeps still. Empty when
// there is nothing to say.
static std::string told(const Widgets &w, const Tile &t) {
  const bool asks = t.domain() == Domain::LOCK && (rt::lock_asking(t, false) || rt::lock_noting(t));
  const bool sent = t.domain() == Domain::VACUUM && rt::state_said(t) != t.state;
  return asks || sent || t.refused_at || rt::says_wait(t) ? rt::tile_line(t, w.index, false).text : std::string();
}

// Under the ring its name, and its state in the quieter ink: always words, never the drawing alone.
// `news`: the state is what came of a finger, which is read before the name where the two do not fit side by side.
// `asks`: the colour of what a robot asks for, where that is the state it says; 0 for any other.
static void caption(Widgets &w, const Tile &t, View &v, const std::string &state, const lv_font_t *f, int y, bool live,
                    bool news, uint32_t asks) {
  const std::string name = t.name.empty() ? t.entity : t.name;
  const int space = ui::px(6), room = v.w - 2 * ui::px(14);
  const uint32_t ink = theme::hex(theme::INK), muted = theme::hex(theme::MUTED);
  // Something is wrong with it: that is what to read, before its name (its icon says what it is).
  const bool wrong = !live || t.state == "error" || t.state == "jammed" || t.state == "problem" || asks;
  const uint32_t state_ink = !live || news || !wrong ? muted : asks ? asks : theme::foreground(theme::ha::RED);
  const int name_w = rt::text_width(name, f), state_w = state.empty() ? 0 : rt::text_width(state, f);
  // Side by side where both fit, else the name alone: a ring already says how much.
  if (state_w && name_w + space + state_w <= room) {
    const int x = (v.w - name_w - space - state_w) / 2;
    v.words.push_back({name, f, x, y, name_w + 1, ink});
    v.words.push_back({state, f, x + name_w + space, y, state_w + 1, state_ink});
  } else if ((wrong || news) && state_w) line_under(w, v, state, f, y, state_ink, true);
  else line_under(w, v, name, f, y, ink, t.name_scroll);
}

static void instrument(Widgets &w, const Tile &t, View &v) {
  const bool live = rt::fresh() && t.available(), on = live && t.active();
  const uint32_t ink = theme::hex(theme::INK), muted = theme::hex(theme::MUTED);
  const uint32_t own = t.domain() == Domain::LIGHT && on ? tile_controls::lamp_accent(t) : tile_controls::accent(t);
  const lv_font_t *f = v.w >= ui::px(150) ? rt::control_font : rt::small_font;
  const int foot = line_of(f), gap = ui::px(6);
  v.dial = true;
  v.turns = live && can_turn(t);
  // A player is its play key, also one that says no volume: its ring then has nothing to turn, and what a tap does
  // shows on it all the same. One that is off and says none is a round key.
  const bool plays = live && t.domain() == Domain::MEDIA_PLAYER && (v.turns || !rt::media_off(t));
  v.whole = !can_turn(t) && !warm(t) && !plays;
  // Every ring of a console is the same size on the same line, open or whole, with room for a handle outside it.
  const int room = v.h - foot - 2 * gap, across = std::min(v.w - 2 * gap, room);
  v.thick = std::max(6, across * 9 / 100);
  v.d = across - v.thick;
  v.cx = v.w / 2;
  const int top = (room - across) / 2;  // the ring and its caption stand together, in the middle of the console
  v.cy = top + across / 2;
  v.rail = theme::hex(theme::KEY);
  v.ring = on || (live && t.slider_active()) ? theme::foreground(own) : theme::hex(theme::OFF);
  v.words.resize(1);
  std::string state;
  const std::string icon = rt::icon_for(t);
  if (!live) {
    v.level = NAN;
    centre(v, icon, glyph_alone(icon), theme::hex(theme::OFF));
    using namespace rt;
    state = tr(txt::ha_unavailable);
  } else if (warm(t)) state = thermostat(w, t, v, ink, muted);
  else if (plays) state = player(w, t, v);
  else if (v.turns) {
    v.level = level_of(t);
    if (v.level > 0.004f) centre(v, said(t, v.level), number_font(v, t, said(t, v.level)), ink);
    else {
      // Just switched on, its level still to come from Home Assistant: on, in its own colour.
      centre(v, icon, glyph_alone(icon), t.state == "on" ? v.ring : theme::hex(theme::OFF));
      state = rt::tile_line(t, w.index, false).text;
    }
  } else if (t.domain() == Domain::LOCK) state = lock(w, t, v);
  else state = round_key(w, t, v, on, own, ink);
  if (screen_motion::rests()) v.works = v.plays = false;
  if (t.domain() == Domain::VACUUM && live && t.state == "error") {
    using namespace rt;
    state = tr(txt::ha_vacuum_error);  // one word under a ring; the card a hold opens says the rest
  }
  // What a robot asks for: its badge, and the words of it under the ring.
  uint32_t asks = 0;
  if (const auto *n = live ? rt::vacuum_notices::shown(t) : nullptr) {
    v.notice = n->level;
    if (rt::vacuum_notices::said(t)) {
      state = rt::vacuum_notices::words(t);
      asks = rt::vacuum_notices::ink(n->level);
    }
  }
  const std::string news = live ? told(w, t) : std::string();
  caption(w, t, v, news.empty() ? state : news, f, v.cy + across / 2 + gap, live, !news.empty(), asks);
}

// ---- A finger on the ring
static float level_at(const View &v, const lv_point_t &p, const lv_area_t &a) {
  float t = std::atan2(float(p.y - a.y1 - v.cy), float(p.x - a.x1 - v.cx)) * 180 / 3.14159265f - 135;
  while (t < 0) t += 360;
  if (t > 270) t = t > 315 ? 0 : 270;  // in the opening: the end it is nearer to
  return t / 270;
}

static void let_go(View &v) {
  if (v.dragging) v.glide(v.finger, esphome::millis());  // from where the finger left it, never from the value before
  v.down = v.dragging = false;
  if (rt::captured_slider == v.obj) rt::captured_slider = nullptr;
}

static void finger(lv_event_t *e) {
  auto *canvas = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  View *view = view_of(canvas);
  Widgets *w = rt::extra_owner(lv_obj_get_parent(canvas));
  if (!view || !w || !w->tile || w->index >= rt::model.count) return;
  View &v = *view;
  Tile &t = rt::model.tiles[w->index];
  const auto code = lv_event_get_code(e);
  if (code == LV_EVENT_SHORT_CLICKED && v.on_foot) {
    if (!rt::fresh() || !t.available()) return;
    lv_area_t at;
    lv_obj_get_coords(canvas, &at);
    const unsigned index = w->index;
    if (spot_modes::open(index, {at.x1 + v.cx - v.foot / 2, at.y1 + foot_y(v) - v.foot / 2, v.foot, v.foot})) return;
    // Nothing to choose between: the key is the device's power key.
    if (tile_controls::climate_power(t) != tile_controls::ClimatePower::NONE) {
      rt::climate_power(t);
      rt::refresh_tile(index, redraw_log::TileWhy::finger);
    }
    return;
  }
  if (code == LV_EVENT_SHORT_CLICKED || code == LV_EVENT_LONG_PRESSED) {
    if (!v.down) lv_obj_send_event(w->tile, code, nullptr);  // a tap and a hold are the tile's own
    return;
  }
  auto *input = lv_indev_active();
  if (!input) return;
  lv_point_t p;
  lv_indev_get_point(input, &p);
  lv_area_t a;
  lv_obj_get_coords(canvas, &a);
  if (code == LV_EVENT_PRESSED) {
    const float far = std::hypot(float(p.x - a.x1 - v.cx), float(p.y - a.y1 - v.cy));
    // On the ring and a finger's width inside it; the middle is the tile's tap.
    // The key at its foot is a finger wide, however small it is drawn.
    const int reach = std::max(v.foot / 2, ui::mm(4));
    v.on_foot = v.foot && std::hypot(float(p.x - a.x1 - v.cx), float(p.y - a.y1 - foot_y(v))) <= reach;
    v.down = !v.on_foot && v.turns && rt::fresh() && far > v.d * 0.3f && far < v.d * 0.7f;
    v.dragging = false;
    if (v.down) rt::captured_slider = canvas;  // the page keeps this card as it is while a finger is on it
  } else if (code == LV_EVENT_PRESSING && v.down) {
    const float to = level_at(v, p, a);
    if (v.dragging && std::fabs(to - v.finger) > 0.5f) return;  // never over the opening from one end to the other
    if (v.dragging && to == v.finger) return;
    v.dragging = true;
    v.finger = to;
    if (t.domain() != Domain::MEDIA_PLAYER) {
      rt::CardScope look(*w);
      const std::string s = said(t, to);
      centre(v, s, number_font(v, t, s), theme::hex(theme::INK));
    }
    lv_obj_invalidate(canvas);
  } else if (code == LV_EVENT_PRESS_LOST) {
    let_go(v);
    rt::refresh_tile(w->index, redraw_log::TileWhy::finger);
  } else if (code == LV_EVENT_RELEASED && v.down) {
    const unsigned index = w->index;
    const float to = v.finger;
    const bool moved = v.dragging;
    let_go(v);
    if (moved && screen_input::touch_guard.accept_slider(esphome::millis(), 200 + index)) {
      if (warm(t)) {
        const std::string s = plugin_wish::number(set_point(t, to));
        rt::wish(t, optimistic::Field::TEMPERATURE, s, t.service("set_temperature"), "temperature", s);
      } else rt::commit_slider(index, int(std::lround((t.domain() == Domain::COVER ? 1 - to : to) * 1000)));
    }
    rt::refresh_tile(index, redraw_log::TileWhy::finger);
  }
}

// A tap on a player plays or pauses it, as the play key of its card does (rt::media_play): at once on the glass. One
// that is off is asked the same without a wish, for what it does then only the player knows.
static bool plays_on_tap(const Widgets &w, const Tile &t) {
  return w.spot == CONSOLE && t.domain() == Domain::MEDIA_PLAYER && t.tap == "auto";
}

bool tap_wishes(const Widgets &w, const Tile &t) { return plays_on_tap(w, t) && !rt::media_off(t); }

bool tap(Widgets &w, const Tile &t) {
  if (!plays_on_tap(w, t)) return false;
  if (rt::media_off(t)) rt::action("media_player.media_play_pause", rt::media_entity(t));
  else rt::media_play(rt::model.tiles[w.index]);
  return true;
}

// ---- The widgets: words on the page
// A tile in a look of its own (its `display`) that the column takes (the catalogue's `column`) is drawn as on any tile,
// straight on the page.
static bool own_look(const Tile &t) {
  if (t.domain() == Domain::SCREEN && !t.is_clock()) return false;
  for (const auto &look : tile_catalogue::COLUMN)
    if (look.domain == t.domain() && t.display == look.key) return true;
  return false;
}

bool widget(const Tile &t) {
  if (own_look(t)) return false;
  return t.domain() == Domain::WEATHER || t.is_clock() || t.domain() == Domain::SENSOR ||
#ifdef SD_MOD_TODO
         t.domain() == Domain::TODO ||
#endif
         (t.domain() == Domain::CALENDAR && !t.calendar_room);
}

static int digits_height(const lv_font_t *f) {
  lv_font_glyph_dsc_t g;
  return f && lv_font_get_glyph_dsc(f, &g, '0', 0) ? g.box_h : line_of(f);
}

// A line whose digits' top stands at `y`; gives the bottom of its digits.
static int digits(View &v, const std::string &s, const lv_font_t *f, int x, int y, uint32_t ink) {
  int top = 0, h = 0;
  rt::digit_box(f, top, h);
  lv_font_glyph_dsc_t g;
  if (!s.empty() && lv_font_get_glyph_dsc(f, &g, uint8_t(s[0]), 0)) x -= g.ofs_x;  // its ink starts at x
  v.words.push_back({s, f, x, y - top, v.w - x, ink});
  return y + h;
}

// The height for a widget's large digits: what one row of the page leaves over the line under them, also where the
// widget has more rows, so the numbers of a column keep their order of size.
static int head_room(const View &v) {
  const int rows = std::max<int>(1, rt::grid.rows);
  const int row = rt::tile_grid ? lv_obj_get_content_height(rt::tile_grid) / rows - ui::px(30) : v.h;
  return std::min(v.h, row) - line_of(rt::control_font) - ui::px(14);
}

// The column reads from top to bottom: a few large numbers, each with one quiet line under it, on one left edge with
// air between them. No cards, no headings, no colours but a calendar's own, and a fine line only where the time and the
// weather end and the house begins.
static int under() { return ui::px(12); }  // between a number and its line
// A number and the line under it; gives the bottom of that line.
// `over`: how far a picture beside the number stands out above it and under it.
static int headline(View &v, const std::string &number, const lv_font_t *f, const std::string &line, int over = 0) {
  // A letter stands a little in from its edge, a digit is laid on it: this far in both start on one line.
  const int y = digits(v, number, f, ui::px(2), over, theme::hex(theme::INK)) + std::max(under(), over + ui::px(4));
  v.words.push_back({line, rt::control_font, 0, y, v.w, theme::hex(theme::MUTED)});
  return y + line_of(rt::control_font);
}

static void clock(View &v) {
  using namespace rt;
  const auto now = now_time ? now_time() : esphome::ESPTime{};
  const std::string time = time_text(now);
  std::string date;
  if (now.is_valid()) {
    date = fill(fill(fill(txt::date_full, "weekday", tr(txt::date_weekdays + now.day_of_week - 1)), "day",
                     std::to_string(now.day_of_month)),
                "month", tr(txt::date_months + now.month - 1));
    if (!date.empty()) date[0] = char(std::toupper(static_cast<unsigned char>(date[0])));
  }
  headline(v, time, largest(time, v.w * 9 / 10, head_room(v)), date);
}

static std::string round_degrees(float x) { return std::to_string(int(std::lround(x))) + "°"; }

static void weather(View &v, const Tile &t) {
  using namespace rt;
  const uint32_t ink = theme::hex(theme::INK), muted = theme::hex(theme::MUTED);
  const auto &days = t.extra().forecast;
  // How warm it is with the sky beside it, and what that sky is under them.
  const std::string now = std::isfinite(t.current) ? round_degrees(t.current) : "--";
  const lv_font_t *f = largest(now, v.w * 9 / 20, head_room(v) * 17 / 20);
  const lv_font_t *text = v.w >= ui::px(300) ? control_font : small_font;
  const int gap = ui::px(28), least = line_of(text) + ui::px(6);
  const lv_font_t *large = large_icon_face(weather_icon(t.state));
  const int side = line_of(large), x = text_width(now, f) + ui::px(16);
  const bool sky = side && t.available() && x + side <= v.w;
  const int over = sky ? std::max(0, (side - digits_height(f) + 1) / 2) : 0;
  const int head = over + digits_height(f) + std::max(under(), over + ui::px(4)) + line_of(control_font);
  constexpr int DAYS = 5;  // a week in rows this close is a table, not something to read in passing
  const int rows = std::min<int>(std::min<int>(DAYS, days.size()), std::max(0, (v.h - head - gap) / least));
  std::string says = t.available() ? weather_text(t.state) : std::string(tr(txt::ha_unavailable));
  // Between what it stays today, where the days under it do not say so.
  if (rows < 2 && !days.empty() && std::isfinite(days[0].high) && std::isfinite(days[0].low))
    says += " · " + round_degrees(days[0].low) + " – " + round_degrees(days[0].high);
  int y = headline(v, now, f, says, over) + gap;
  if (sky) v.words.push_back({weather_icon(t.state), large, x, over + (digits_height(f) - side) / 2, side + 4, ink});
  // The days ahead, as many as fit: each day's range on the week's, and the rain where it is likely.
  if (rows < 2) return;
  float low = INFINITY, high = -INFINITY;
  bool wet = false;
  for (int i = 0; i < rows; ++i) {
    low = std::fmin(low, days[i].low);
    high = std::fmax(high, days[i].high);
    wet |= rains(days[i]);
  }
  const int step = std::min((v.h - y) / rows, line_of(text) + ui::px(16));
  const int number = text_width("-88°", text), day_w = text_width("Wed ", text) + ui::px(12),
            glyph = line_of(mini_icon_font), rain = wet ? text_width("100%", text) + ui::px(8) : 0;
  const int from = day_w + glyph + ui::px(10) + number + ui::px(10), to = v.w - rain - number - ui::px(4);
  for (int i = 0; i < rows; ++i, y += step) {
    const auto &d = days[i];
    const int centre = y + line_of(text) / 2;
    v.words.push_back(
        {d.weekday >= 0 ? std::string(tr(txt::date_weekdays_short + d.weekday)) : d.day, text, 0, y, day_w, ink});
    v.words.push_back({weather_icon(d.condition), mini_icon_font, day_w, centre - glyph / 2, glyph + 4, ink});
    if (rains(d)) v.words.push_back({rain_words(d), text, v.w - rain, y, rain, muted, LV_TEXT_ALIGN_RIGHT});
    if (!std::isfinite(d.low) || !std::isfinite(d.high)) continue;
    v.words.push_back({round_degrees(d.low), text, from - ui::px(10) - number, y, number, muted, LV_TEXT_ALIGN_RIGHT});
    v.words.push_back({round_degrees(d.high), text, to + ui::px(4), y, number, ink, LV_TEXT_ALIGN_RIGHT});
    const int bar = std::max(4, ui::px(7)), wide = to - from;
    if (wide < ui::px(20)) continue;
    v.bars.push_back({from, centre - bar / 2, wide, bar, theme::hex(theme::TICK)});
    const float span = std::max(1.0f, high - low);
    const int x0 = int(wide * (d.low - low) / span), x1 = int(wide * (d.high - low) / span);
    v.bars.push_back({from + x0, centre - bar / 2, std::max(bar, x1 - x0), bar, ink});
  }
}

// What is next, as a day's listing: when it begins, a line in its calendar's colour, and what and where it is. As many
// as fit; the whole calendar is a tap away, as on the card.
static void calendar(View &v, const Tile &t) {
  namespace cc = calendar_card;
  const auto &w = calendar_view::texts();
  const auto data = calendar_view::events_of(t);
  const cc::Moment now = calendar_view::now_on(*data);
  const uint32_t ink = theme::hex(theme::INK), muted = theme::hex(theme::MUTED);
  const lv_font_t *title = rt::control_font, *small = rt::small_font, *head_font = rt::small_font;
  const int bar = std::max(3, ui::px(3)), step = ui::px(12);
  int y = 0, day = INT_MIN;
  for (const auto &e : data->events) {
    if (e.end <= now.at()) continue;
    const int on = std::max(cc::day_of(e.start), now.day);
    const int head = on == day ? 0 : line_of(head_font) + ui::px(8);
    const int event_h = line_of(title) + line_of(small);
    if (y + head + event_h > v.h) break;
    if (head) v.words.push_back({cc::short_day(w, *data, on, now.day), head_font, 0, y, v.w, muted});
    y += head;
    day = on;
    v.bars.push_back({0, y + ui::px(3), bar, event_h - ui::px(6),
                      e.cal < data->colors.size() ? theme::foreground(data->colors[e.cal]) : muted});
    const int x = bar + ui::px(12);
    v.words.push_back({cc::title_of(e, w), title, x, y, v.w - x, ink});
    std::string line = cc::all_day(e) ? w.all_day : cc::span_of(w, *data, e);
    if (!e.place.empty() && !(e.flags & cc::PRIVATE)) line += " · " + e.place;
    v.words.push_back({line, small, x, y + line_of(title), v.w - x, muted});
    y += event_h + step;
  }
  if (day == INT_MIN) v.words.push_back({w.nothing, title, 0, 0, v.w, muted});
}

#ifdef SD_MOD_TODO
// What is still to do, as many as fit, and how many in all: read here, ticked off on the card a tap opens.
static void list(View &v, const Tile &t) {
  using namespace rt;
  const uint32_t ink = theme::hex(theme::INK), muted = theme::hex(theme::MUTED);
  const auto &data = t.extra().todo;
  std::vector<std::string> open;
  if (data)
    for (const auto &item : data->items)
      if (!(item.flags & todo::DONE)) open.push_back(std::string(item.text.c_str()));
  v.words.push_back({t.name.empty() ? t.entity : t.name, control_font, 0, 0, v.w * 3 / 4, muted});
  v.words.push_back({std::to_string(open.size()), control_font, v.w * 3 / 4, 0, v.w / 4, muted, LV_TEXT_ALIGN_RIGHT});
  int y = line_of(control_font) + ui::px(8);
  if (open.empty()) {
    v.words.push_back({tr(txt::todo_all_done), control_font, 0, y, v.w, muted});
    return;
  }
  const int line = line_of(control_font), least = line + ui::px(4);
  const size_t fit = std::max(1, (v.h - y + ui::px(4)) / least), rows = std::min(open.size(), fit);
  const int step = std::min<int>(line + ui::px(12), (v.h - y + ui::px(4)) / int(rows));
  for (size_t i = 0; i < rows; ++i, y += step) {
    const bool last = i + 1 == rows && open.size() > rows;
    v.words.push_back({last ? fill(txt::todo_more, "n", int(open.size() - i)) : open[i], control_font, 0, y, v.w,
                       last ? muted : ink});
  }
}
#endif

// What it says now with its name under it, and its day beside them.
static void sensor(View &v, const Tile &t) {
  using namespace rt;
  const bool live = fresh() && t.available();
  const uint32_t muted = theme::hex(theme::MUTED);
  std::string value = live ? screen_text::localize(t.state) : "--";
  if (live && t.unit.rfind("°", 0) == 0) value += "°";
  const std::string name = t.name.empty() ? t.entity : t.name;
  // Words of its own instead of a number: a line of them, the whole width theirs.
  if (live && (value.empty() || !(std::isdigit(uint8_t(value[0])) || value[0] == '-'))) {
    v.words.push_back({value, watch_font, 0, 0, v.w, theme::hex(theme::INK)});
    v.words.push_back({name, control_font, 0, line_of(watch_font) + ui::px(4), v.w, muted});
    return;
  }
  const lv_font_t *f = largest(value, v.w * 9 / 20, std::min(head_room(v) * 14 / 20, v.h - line_of(control_font)));
  const int bottom = headline(v, value, f, name), wide = text_width(value, f);
  int x = wide;
  if (live && t.unit.rfind("°", 0) != 0 && !t.unit.empty()) {
    const int h = digits_height(f), line = line_of(control_font);
    v.words.push_back({t.unit, control_font, wide + ui::px(6), h - line * 4 / 5, v.w / 3, muted});
    x += ui::px(6) + text_width(t.unit, control_font);
  }
  if (!live || !t.has_history) return;
  v.day.assign(t.history.begin(), t.history.end());
  v.day_x = std::max(v.w * 2 / 5, x + ui::px(20));
  v.day_w = v.w - v.day_x;
  v.day_h = std::min(v.h, bottom) - ui::px(8);
}

ColumnRoom column_room(const Widgets &w, const Tile &t, int width, int height) {
  const auto side = [&](lv_style_prop_t p) { return int(lv_obj_get_style_prop(w.tile, LV_PART_MAIN, p).num); };
  ColumnRoom r{};
  r.left = side(LV_STYLE_PAD_LEFT);
  r.top = side(LV_STYLE_PAD_TOP);
  r.wide = width + r.left + side(LV_STYLE_PAD_RIGHT);
  r.tall = height + r.top + side(LV_STYLE_PAD_BOTTOM);
  // Air all round: words without a card carry their own margin, or they look cut off at the glass's edge.
  r.x = std::min(ui::mm(4), r.wide / 12);
  r.w = r.wide - r.x - std::min(ui::mm(5), r.wide / 10);
  // The time and the weather belong together: air parts them, a line what comes after.
  r.line =
      lv_obj_get_style_grid_cell_row_pos(w.tile, LV_PART_MAIN) > 0 && !t.is_clock() && t.domain() != Domain::WEATHER;
  r.y = r.line ? ui::px(20) : ui::px(8);
  r.h = r.tall - r.y - ui::px(14);
  return r;
}

void render(Widgets &w, const Tile &t, int width, int height) {
  rt::begin_extra(w, rt::Drawn::SPOT, width, height);
  auto *&canvas = w.parts[0];
  if (!canvas) {
    canvas = kit::canvas(w.extra, paint);
    lv_obj_add_event_cb(canvas, finger, LV_EVENT_ALL, nullptr);
  }
  // The whole of its cells is its own: a ring is as large as they allow, and a widget starts where the page's cards do.
  const bool widget = w.spot == WIDGET;
  const ColumnRoom room = column_room(w, t, width, height);
  const int left = room.left, top = room.top, wide = room.wide, tall = room.tall;
  lv_obj_add_flag(w.extra, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  lv_obj_refresh_ext_draw_size(w.extra);
  kit::place(canvas, {-left, -top, wide, tall});
  View &v = rt::state_on<View>(w);
  if (v.down) return;  // a finger holds it: what it shows is the finger's
  const View before = v;
  v = View();
  v.obj = canvas;
  v.w = wide;
  v.h = tall;
  v.entity = t.entity;
  v.ground = rt::card_ground(w);
  for (auto *part : {w.parts[1], w.parts[2]})
    if (part) lv_obj_add_flag(part, LV_OBJ_FLAG_HIDDEN);
  if (widget) {
    v.inset = room.x;
    v.w = room.w;
    v.pad = room.y;
    v.h = room.h;
    v.line = room.line;
  }
  if (!widget) {
    instrument(w, t, v);
    v.phase = before.phase;
    v.stepped = before.stepped;
    // A value that changes in sight glides there; a page that opens shows what is, at once.
    const uint32_t now = esphome::millis();
    const float at = before.shown(now);
    if (before.entity == t.entity && std::isfinite(at) && !screen_motion::rests() && in_sight(canvas, now))
      v.glide(at, now);
    if (!v.rests() && !beat) beat = lv_timer_create(tick, 33, nullptr);
    else if (!v.rests()) lv_timer_set_period(beat, 33);
  } else if (t.is_clock()) clock(v);
  else if (t.domain() == Domain::WEATHER) weather(v, t);
  else if (t.domain() == Domain::CALENDAR) calendar(v, t);
#ifdef SD_MOD_TODO
  else if (t.domain() == Domain::TODO) list(v, t);
#endif
  else sensor(v, t);
  shorten(v);
  // The player's cover, painted round by the app for exactly the disc, under what the canvas draws on it.
  if (v.cover) {
    kit::place(w.circle, {v.cx - left - v.disc / 2, v.cy - top - v.disc / 2, v.disc, v.disc});
    rt::tile_picture_place(w, t, v.disc, v.cx - left - v.disc / 2, v.cy - top - v.disc / 2);
  } else if (w.picture) lv_obj_add_flag(w.picture, LV_OBJ_FLAG_HIDDEN);
  spot_modes::follow(w.index);
  if (v.turns || v.foot) lv_obj_add_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
  else lv_obj_remove_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_invalidate(canvas);
}
}  // namespace spot_view
#endif
