// Icons that move on the glass, as its header says. A unit of its own for the Xtensa literal range, as the other
// modules are (docs/RELEASING.md). Nothing here knows a thermostat or a robot: a card says whether its icon runs.
//
// Only what is seen moves. An icon on a page that is kept off the glass, or under an open card, stands as it was, and the
// clock looks twice a second whether it is back; with no icon at work there is no clock at all.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_LIVING_ICONS
#include <algorithm>
#include <cmath>
#include <vector>
#include "living_icon.h"
#include "runtime_tiles.h"

namespace living_icons {
using living_icon::Kind;
constexpr uint32_t FRAME = 33, LOOK = 500;  // ms: a step, and a look whether something is seen again

// On the glass: shown, and not under a card that is open over the page.
static bool seen(lv_obj_t *obj) {
  if (!lv_obj_is_visible(obj)) return false;
  if (!runtime_tiles::card_open()) return true;
  for (auto *o = obj; o; o = lv_obj_get_parent(o)) if (o == runtime_tiles::detail_root) return true;
  return false;
}
// Seconds since the last step: a frame that took long moves an icon no further than a tenth of a second does.
static float since(uint32_t &stepped) {
  const uint32_t now = esphome::millis(), passed = stepped ? now - stepped : FRAME;
  stepped = now;
  return std::min<uint32_t>(100, passed) / 1000.0f;
}

// ---- An icon ----
struct Icon {
  lv_obj_t *label;
  Kind kind = Kind::NONE;
  living_icon::Motion motion;
  living_icon::Mask mask;
  lv_image_dsc_t image{};
  int side = 0;
  bool alive = false;       // the moving icon stands in for the letter
  uint32_t stepped = 0;
};
static std::vector<Icon *> icons;
static lv_timer_t *clock = nullptr;
static living_icon::Raster raster;

static uint32_t glyph_of(lv_obj_t *label) {
  uint32_t i = 0;
  const char *s = lv_label_get_text(label);
  return s && *s ? lv_text_encoded_next(s, &i) : 0;
}
// The em the icon is drawn at: a Material Design glyph is one em wide.
static float em_of(lv_obj_t *label) {
  lv_font_glyph_dsc_t g;
  const lv_font_t *f = lv_obj_get_style_text_font(label, LV_PART_MAIN);
  return f && lv_font_get_glyph_dsc(f, &g, glyph_of(label), 0) ? g.adv_w : 0;
}
// The square it moves in, around the middle of its letter: a drop falls a little further than the others reach.
static lv_area_t area_of(const Icon &v, float em) {
  lv_area_t a;
  lv_obj_get_coords(v.label, &a);
  const lv_font_t *f = lv_obj_get_style_text_font(v.label, LV_PART_MAIN);
  const int cx = (a.x1 + a.x2 + 1) / 2, cy = a.y1 + lv_font_get_line_height(f) - f->base_line - int(std::lround(em * 0.375f));
  return {cx - v.side / 2, cy - v.side / 2, cx - v.side / 2 + v.side - 1, cy - v.side / 2 + v.side - 1};
}
static void redraw(Icon &v) {
  const float em = em_of(v.label);
  if (em <= 0) return;
  v.side = int(em * (v.kind == Kind::DRY ? 1.7f : 1.25f)) | 1;
  living_icon::draw(v.kind, v.motion, raster, v.mask, v.side, v.side, em, v.side / 2.0f, v.side / 2.0f);
  const lv_area_t a = area_of(v, em);
  lv_obj_invalidate_area(v.label, &a);
}
static void rest(Icon &v) {
  if (v.alive) {
    const lv_area_t a = area_of(v, em_of(v.label));
    lv_obj_invalidate_area(v.label, &a);
    lv_obj_remove_local_style_prop(v.label, LV_STYLE_TEXT_OPA, 0);
  }
  v.alive = false;
  v.motion = {};
  v.stepped = 0;
}
static void paint(lv_event_t *e) {
  auto &v = *static_cast<Icon *>(lv_event_get_user_data(e));
  if (!v.alive || v.mask.empty()) return;
  auto &im = v.image;
  im.header = {};
  im.header.magic = LV_IMAGE_HEADER_MAGIC;
  im.header.cf = LV_COLOR_FORMAT_A8;
  im.header.w = im.header.h = im.header.stride = v.side;
  im.data_size = v.mask.size();
  im.data = v.mask.data();
  lv_draw_image_dsc_t d;
  lv_draw_image_dsc_init(&d);
  d.src = &im;
  d.recolor = lv_obj_get_style_text_color(v.label, LV_PART_MAIN);
  d.recolor_opa = LV_OPA_COVER;
  d.opa = lv_obj_get_style_opa_recursive(v.label, LV_PART_MAIN);
  const lv_area_t a = area_of(v, em_of(v.label));
  lv_draw_image(lv_event_get_layer(e), &d, &a);
}
static void room(lv_event_t *e) { lv_event_set_ext_draw_size(e, static_cast<Icon *>(lv_event_get_user_data(e))->side); }
static void gone(lv_event_t *e) {
  auto *v = static_cast<Icon *>(lv_event_get_user_data(e));
  icons.erase(std::remove(icons.begin(), icons.end(), v), icons.end());
  delete v;
}
static void tick(lv_timer_t *timer) {
  bool moves = false, waits = false;
  for (auto *v : icons) {
    if (!v->alive) continue;
    if (!seen(v->label)) {
      // What stopped while nobody looked is at rest when it is seen again.
      if (v->motion.runs) waits = true; else rest(*v);
      v->stepped = 0;
      continue;
    }
    v->motion.step(living_icon::shape_of(v->kind), v->kind, since(v->stepped));
    if (v->motion.rests()) { rest(*v); continue; }
    redraw(*v);
    moves = true;
  }
  if (moves || waits) lv_timer_set_period(timer, moves ? FRAME : LOOK);
  else { lv_timer_delete(timer); clock = nullptr; }
}
void dress(lv_obj_t *label, bool runs) {
  if (!label) return;
  if (screen_motion::rests()) runs = false;
  auto at = std::find_if(icons.begin(), icons.end(), [&](const Icon *v) { return v->label == label; });
  if (at == icons.end() && !runs) return;
  const Kind kind = living_icon::kind_of(glyph_of(label));
  if (at == icons.end()) {
    if (kind == Kind::NONE) return;
    auto *v = new Icon{label};
    icons.push_back(v);
    at = icons.end() - 1;
    lv_obj_add_event_cb(label, paint, LV_EVENT_DRAW_MAIN_END, v);
    lv_obj_add_event_cb(label, room, LV_EVENT_REFR_EXT_DRAW_SIZE, v);
    lv_obj_add_event_cb(label, gone, LV_EVENT_DELETE, v);
  }
  Icon &v = **at;
  if (v.kind != kind) { rest(v); v.kind = kind; }  // another icon in this place begins at its own first drawing
  if (kind == Kind::NONE) return;
  if (screen_motion::rests()) { rest(v); return; }
  v.motion.runs = runs;
  if (!runs || v.alive) return;
  v.alive = true;
  lv_obj_set_style_text_opa(label, LV_OPA_TRANSP, 0);
  redraw(v);
  lv_obj_refresh_ext_draw_size(label);
  if (!clock) clock = lv_timer_create(tick, FRAME, nullptr);
}

// ---- The pill ----
struct Pill {
  lv_obj_t *track;
  std::string entity;
  std::vector<lv_obj_t *> keys;
  float x = 0, vx = 0, w = 0, vw = 0, to = 0, to_w = 0, show = 0, to_show = 0, mix = 1;
  int h = 0, y = 0;
  uint32_t from = 0, colour = 0, on = 0, off = 0, stepped = 0;
  theme::Dress worn;  // the chosen one as the theme has it (its ground, or none, and its line)
  void stand() { x = to; w = to_w; vx = vw = 0; show = to_show; mix = 1; }
  bool stands() const { return x == to && w == to_w && show == to_show && mix >= 1; }
};
static std::vector<Pill *> pills;
static lv_timer_t *slide = nullptr;

static uint32_t blend(uint32_t a, uint32_t b, float k) { return theme::mix(b, a, uint8_t(std::clamp(k, 0.0f, 1.0f) * 255 + 0.5f)); }
// Each key's icon and word as far on as the pill is under it.
static void ink(Pill &p) {
  for (auto *key : p.keys) {
    const float left = lv_obj_get_x(key) - lv_obj_get_x(p.track), wide = lv_obj_get_width(key), reach = wide * 0.30f;
    const float over = std::clamp((p.w / 2 + reach / 2 - std::fabs(p.x + p.w / 2 - left - wide / 2)) / reach, 0.0f, 1.0f) * p.show;
    const auto colour = lv_color_hex(blend(p.off, p.on, over));
    for (int i = 0; i < 2; ++i)
      if (auto *part = lv_obj_get_child(key, i)) runtime_tiles::set_color(part, LV_STYLE_TEXT_COLOR, colour);
  }
}
static lv_area_t pill_area(const Pill &p) {
  lv_area_t a;
  lv_obj_get_coords(p.track, &a);
  const int x = a.x1 + int(std::lround(p.x)), w = int(std::lround(p.w));
  return {x, a.y1 + p.y, x + w - 1, a.y1 + p.y + p.h - 1};
}
static void pill_paint(lv_event_t *e) {
  auto &p = *static_cast<Pill *>(lv_event_get_user_data(e));
  if (p.show <= 0) return;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = lv_color_hex(blend(p.from, p.colour, p.mix));
  d.bg_opa = lv_opa_t(p.show * p.worn.opa);
  d.radius = theme::corner(theme::Shape::segment, LV_RADIUS_CIRCLE);
  if (p.worn.rim) { d.border_width = p.worn.rim; d.border_color = lv_color_hex(p.worn.line); d.border_opa = lv_opa_t(p.show * 255); }
  const lv_area_t a = pill_area(p);
  lv_draw_rect(lv_event_get_layer(e), &d, &a);
}
static void pill_gone(lv_event_t *e) {
  auto *p = static_cast<Pill *>(lv_event_get_user_data(e));
  pills.erase(std::remove(pills.begin(), pills.end(), p), pills.end());
  delete p;
}
static void pill_tick(lv_timer_t *timer) {
  bool moves = false;
  for (auto *p : pills) {
    if (p->stands()) continue;
    if (!seen(p->track)) { p->stand(); ink(*p); lv_obj_invalidate(p->track); continue; }
    const float dt = since(p->stepped);
    // A spring that comes to rest at its place and not past it, in four small steps so a late frame stays calm.
    constexpr float K = 190, D = 27.6f;
    for (int i = 0; i < 4; ++i) {
      p->vx += ((p->to - p->x) * K - p->vx * D) * dt / 4; p->x += p->vx * dt / 4;
      p->vw += ((p->to_w - p->w) * K - p->vw * D) * dt / 4; p->w += p->vw * dt / 4;
    }
    p->show += std::clamp(p->to_show - p->show, -dt * 5, dt * 5);
    p->mix = std::min(1.0f, p->mix + dt * 10);
    if (std::fabs(p->to - p->x) < 0.4f && std::fabs(p->vx) < 8 && std::fabs(p->to_w - p->w) < 0.4f && p->show == p->to_show) p->stand();
    ink(*p);
    lv_obj_invalidate(p->track);
    if (p->stands()) p->stepped = 0; else moves = true;
  }
  if (!moves) { lv_timer_delete(timer); slide = nullptr; }
}
bool slides() { return !screen_motion::still(); }
void pill(lv_obj_t *track, const std::string &entity, lv_obj_t *const *keys, int count, int chosen, uint32_t colour, uint32_t on, uint32_t off) {
  if (!slides() || !track) return;
  auto at = std::find_if(pills.begin(), pills.end(), [&](const Pill *p) { return p->track == track; });
  bool fresh = at == pills.end();
  if (fresh) {
    auto *made = new Pill{track};
    pills.push_back(made);
    at = pills.end() - 1;
    lv_obj_add_event_cb(track, pill_paint, LV_EVENT_DRAW_MAIN_END, made);
    lv_obj_add_event_cb(track, pill_gone, LV_EVENT_DELETE, made);
  }
  Pill &p = **at;
  fresh = fresh || p.entity != entity || int(p.keys.size()) != count;
  p.entity = entity;
  p.keys.assign(keys, keys + count);
  p.worn = theme::dressed(theme::Part::choice, theme::When::on, colour, theme::hex(theme::CARD), {colour, on});
  p.on = p.worn.ink; p.off = theme::dressed(theme::Part::choice, theme::When::rest, colour, theme::hex(theme::CARD), {theme::hex(theme::CARD), off, 0}).ink;
  colour = p.worn.ground;
  lv_obj_update_layout(track);
  const lv_area_t before = pill_area(p);
  p.to_show = chosen >= 0 ? 1 : 0;
  if (chosen >= 0) {
    auto *key = keys[chosen];
    lv_obj_update_layout(key);
    const float x = lv_obj_get_x(key) - lv_obj_get_x(track), w = lv_obj_get_width(key);
    // A card of another size: its pill stands where it belongs at once.
    if (p.h != lv_obj_get_height(key)) fresh = true;
    p.to = x; p.to_w = w; p.y = lv_obj_get_y(key) - lv_obj_get_y(track); p.h = lv_obj_get_height(key);
    if (p.colour != colour) { p.from = p.show > 0 ? blend(p.from, p.colour, p.mix) : colour; p.colour = colour; p.mix = p.show > 0 ? 0 : 1; }
    if (p.show <= 0) { p.x = x; p.w = w; p.vx = p.vw = 0; }
  }
  if (fresh || screen_motion::rests() || !seen(track)) p.stand();
  ink(p);
  const lv_area_t now = pill_area(p);
  if (fresh || !p.stands() || before.x1 != now.x1 || before.x2 != now.x2) lv_obj_invalidate(track);
  if (!p.stands() && !slide) slide = lv_timer_create(pill_tick, FRAME, nullptr);
}
}  // namespace living_icons
#endif  // SD_MOD_LIVING_ICONS
