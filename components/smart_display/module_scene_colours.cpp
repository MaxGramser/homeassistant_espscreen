// A scene's colours under its tile, as the header says (docs/SCENES.md). The pixels are scene_colours.h's and the ink
// is ground_ink.h's choice; this finds where the words stand, keeps the picture beside its object and runs one wave of
// light over it when Home Assistant says the scene was turned on. Nothing runs while nothing moves.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_SCENE_TILES
#ifdef USE_ESP32
#pragma GCC optimize("O2")  // the loops over the pixels are most of what a frame costs
#endif
#include <algorithm>
#include <cmath>
#include <vector>
#include "runtime_tiles.h"
#include "scene_colours.h"
#include "straight_paint.h"

namespace runtime_tiles {
namespace scene_tiles {
namespace tone = theme::scene;
constexpr uint32_t STEP = 33;         // ms between two pictures of a wave
constexpr float TAKES = 1.1f;         // seconds a wave is under way
constexpr float PALE = 90;            // a ground lighter than this shows no white disc: it takes a shade
constexpr int GLASS = 65, SHADE = 8;  // how much of white, or of that shade, a whole card's disc is, in hundredths

// The picture under one object: a card, or the disc of its sign. Made when it first needs one, gone with its object.
struct Under : roomy::InPsram {
  lv_obj_t *obj = nullptr;
  Coat coat = PLAIN;
  scene_colours::Light light;
  scene_colours::Form form = scene_colours::Form::DISC;
  int w = 0, h = 0, radius = 0;
  lv_area_t words{};  // where they stand on it
  scene_colours::Painting painting;
  scene_colours::Calm calm;
  scene_colours::Scene scene;
  straight_paint::Corners corners;
  straight_paint::Copy copy;
  uint32_t ink = 0, sign = 0;  // of the words, and of the sign
  bool pale = false, rim = false;
  // The wave: 1 once it has run out.
  float far = 1, from_x = 0.5f, from_y = 0.5f;
  uint32_t stepped = 0, turned_on = 0;
  std::string entity;
};

static std::vector<Under *> all;
static lv_timer_t *clock = nullptr;

static Under *of(const lv_obj_t *obj) {
  for (auto *u : all)
    if (u->obj == obj) return u;
  return nullptr;
}

Coat coat_of(const Widgets &w, const Tile &t) {
  if (t.domain() != Domain::SCENE || (t.display != "disc" && t.display != "colours")) return PLAIN;
  if (w.face || w.key || w.spot || screen_motion::still() || !t.extra().light.count || !fresh() || !t.available())
    return PLAIN;
  // Without a card there is nothing to colour but its sign.
  return t.display == "colours" && !t.transparent && !t.takeover ? CARD : DISC;
}

bool coloured(const lv_obj_t *card) {
  const auto *u = of(card);
  return u && u->coat == CARD;
}

static bool seen(const Under &u) { return tiles_seen() && awake() && !card_open() && lv_obj_is_visible(u.obj); }

// ---- the drawing ----
static void draw(lv_event_t *e) {
  auto &u = *static_cast<Under *>(lv_event_get_user_data(e));
  lv_area_t area;
  lv_obj_get_coords(u.obj, &area);
  if (!u.scene.ready(lv_area_get_width(&area), lv_area_get_height(&area))) return;
  auto *layer = lv_event_get_layer(e);
  // A card that waits for Home Assistant breathes: its sign is drawn see-through, and so are its colours.
  const lv_opa_t opa = lv_obj_get_style_opa_recursive(u.obj, LV_PART_MAIN);
  const bool laid = opa >= LV_OPA_MAX && straight_paint::into(layer, area, [&](const rgb565::Into &into) {
                      u.corners.keep(into, u.w, u.h);
                      u.scene.paint(into);
                      u.corners.round(into, u.w, u.h);
                    });
  if (!laid) u.copy.draw(layer, area, u.radius, opa, [&](const rgb565::Into &into) { u.scene.paint(into); });
  const bool pressed = u.coat == CARD && lv_obj_has_state(u.obj, LV_STATE_PRESSED);
  if (!pressed && !u.rim) return;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = u.radius;
  d.bg_color = d.border_color = lv_color_hex(tone::ON_LIGHT);
  d.bg_opa = pressed ? LV_OPA_10 : LV_OPA_TRANSP;
  // White light on a white card: a hairline keeps the disc round.
  d.border_width = u.rim ? 1 : 0;
  d.border_opa = lv_opa_t(opa * 12 / 100);
  lv_draw_rect(layer, &d, &area);
}

static void gone(lv_event_t *e) {
  auto *u = static_cast<Under *>(lv_event_get_user_data(e));
  all.erase(std::remove(all.begin(), all.end(), u), all.end());
  delete u;
}

static void take_off(lv_obj_t *obj) {
  auto *u = of(obj);
  if (!u) return;
  lv_obj_remove_event_cb_with_user_data(obj, draw, u);
  lv_obj_remove_event_cb_with_user_data(obj, gone, u);
  all.erase(std::remove(all.begin(), all.end(), u), all.end());
  delete u;
  lv_obj_invalidate(obj);
}

static Under &put_on(lv_obj_t *obj) {
  if (auto *u = of(obj)) return *u;
  auto *u = new Under();
  u->obj = obj;
  all.push_back(u);
  lv_obj_add_event_cb(obj, draw, LV_EVENT_DRAW_MAIN_END, u);
  lv_obj_add_event_cb(obj, gone, LV_EVENT_DELETE, u);
  return *u;
}

// ---- the wave ----
static void stage(Under &u) {
  scene_colours::Wave wave;
  if (u.far < 1) {
    const float out = 1 - std::pow(1 - u.far, 3.0f), size = std::hypot(float(u.w), float(u.h)) / 253;
    wave = {u.from_x, u.from_y, (20 + 260 * out) * size, (34 + 30 * out) * size, 0.8f * std::pow(1 - u.far, 1.4f)};
  }
  u.scene.set(u.painting, u.calm, wave);
  lv_obj_invalidate(u.obj);
}

static void tick(lv_timer_t *timer) {
  bool runs = false;
  for (auto *u : all) {
    if (u->far >= 1) continue;
    const uint32_t now = esphome::millis();
    u->far = seen(*u) ? std::min(1.0f, u->far + std::min<uint32_t>(120, now - u->stepped) / 1000.0f / TAKES) : 1;
    u->stepped = now;
    stage(*u);
    runs |= u->far < 1;
  }
  if (runs) return;
  lv_timer_delete(timer);
  clock = nullptr;
}

static void shine(Under &u) {
  u.far = 0;
  u.stepped = esphome::millis();
  if (!clock) clock = lv_timer_create(tick, STEP, nullptr);
}

// ---- the words ----
// What of a label holds letters, on the card.
static void add_words(lv_obj_t *label, const lv_area_t &card, lv_area_t &all_words) {
  if (!label || lv_obj_is_hidden(label)) return;
  const std::string text = lv_label_get_text(label);
  if (text.empty()) return;
  lv_area_t a;
  lv_obj_get_coords(label, &a);
  const int room = lv_area_get_width(&a),
            wide = std::min(room, text_width(text, lv_obj_get_style_text_font(label, LV_PART_MAIN)));
  const auto align = lv_obj_get_style_text_align(label, LV_PART_MAIN);
  a.x1 += align == LV_TEXT_ALIGN_CENTER ? (room - wide) / 2 : align == LV_TEXT_ALIGN_RIGHT ? room - wide : 0;
  a.x2 = a.x1 + wide - 1;
  lv_area_move(&a, -card.x1, -card.y1);
  if (all_words.x2 < all_words.x1) all_words = a;
  else
    all_words = {std::min(all_words.x1, a.x1), std::min(all_words.y1, a.y1), std::max(all_words.x2, a.x2),
                 std::max(all_words.y2, a.y2)};
}

// The ink of what stands on the picture, a deep tint of what is behind it, and how far the picture gives way to it.
// `sign`: where the icon is on it.
static void choose_ink(Under &u, const lv_area_t &sign) {
  using namespace ground_ink;
  // The middle half of its disc, which the icon fills.
  const float d = lv_area_get_width(&sign);
  auto under = u.painting.behind(sign.x1 + d / 4, sign.y1 + d / 4, d / 2, d / 2, 14, 14);
  if (u.coat == CARD) {
    // A whole card keeps the disc every tile has, as glass over its colours: the icon stands on what shows through.
    float light = 0;
    for (const auto &p : under) light += ground_ink::tone(p);
    u.pale = light / under.size() > PALE;
    const auto glass = ground_ink::rgb(u.pale ? tone::ON_LIGHT : tone::BRIGHT);
    const int much = u.pale ? SHADE : GLASS;
    auto through = [&](uint8_t from, uint8_t to) { return uint8_t((from * (100 - much) + to * much + 50) / 100); };
    for (auto &p : under) p = {through(p.r, glass.r), through(p.g, glass.g), through(p.b, glass.b)};
  }
  u.sign = ground_ink::hex(deep(under, DEEP_SIGN));
  u.calm = {};
  if (u.coat == DISC) return;
  const auto box = u.words;
  const float x = box.x1, y = box.y1, w = lv_area_get_width(&box), h = lv_area_get_height(&box);
  // The card's second line is small, and the two lines have one ink. Where not even the darkest reads, the picture gets
  // lighter under them, and the tint is that of what is there then.
  auto points = u.painting.behind(x, y, w, h, 24, 8);
  const Ground ground =
      read(points, ground_ink::rgb(tone::ON_LIGHT), ground_ink::rgb(tone::ON_LIGHT), SMALL, Way::LIGHTER);
  if (ground_ink::choose(ground, {}).dusk) {
    u.calm.to = ground.dusk;
    u.calm.much = ground.strength / 10.0f;
    if (u.form == scene_colours::Form::ROW) u.calm.whole = (x + w) / u.w, u.calm.from = u.calm.whole + 0.3f;
    else u.calm.whole = y / u.h, u.calm.from = u.calm.whole - 0.34f;
    for (auto &p : points) p = ground_ink::mix(p, ground.dusk, ground.strength);
  }
  u.ink = ground_ink::hex(deep(points, DEEP_WORDS));
}

void dress(Widgets &w, const Tile &t) {
  if (all.empty() && t.domain() != Domain::SCENE) return;
  const Coat coat = coat_of(w, t);
  if (coat != CARD) take_off(w.tile);
  if (coat != DISC) take_off(w.circle);
  if (coat == PLAIN) return;
  auto *obj = coat == CARD ? w.tile : w.circle;
  lv_obj_update_layout(w.tile);
  lv_area_t card, sign, words{0, 0, -1, -1};
  lv_obj_get_coords(obj, &card);
  lv_obj_get_coords(w.circle, &sign);
  const int width = lv_area_get_width(&card), height = lv_area_get_height(&card);
  if (width < 8 || height < 8) return;
  if (coat == CARD) {
    for (auto *label : {w.title, w.value}) add_words(label, card, words);
    if (words.x2 < words.x1) words = {0, 0, width - 1, height - 1};
  } else words = {width / 4, height / 4, width - width / 4 - 1, height - height / 4 - 1};
  // Words beside the sign are read from left to right, words under it from top to foot.
  const auto form = coat == DISC                    ? scene_colours::Form::DISC
                    : words.x1 >= sign.x2 - card.x1 ? scene_colours::Form::ROW
                                                    : scene_colours::Form::TALL;
  auto &u = put_on(obj);
  const bool same_scene = u.entity == t.entity && u.coat == coat;
  const bool same = same_scene && u.light == t.extra().light && u.form == form && u.w == width && u.h == height &&
                    lv_area_is_equal(&u.words, &words);
  const int radius = std::min<int>(lv_obj_get_style_radius(obj, LV_PART_MAIN), std::min(width, height) / 2);
  const bool rim = coat == DISC && !theme::dark;
  if (!same || u.radius != radius || u.rim != rim) {
    u.entity = t.entity, u.coat = coat, u.light = t.extra().light, u.form = form;
    u.w = width, u.h = height, u.words = words, u.radius = radius, u.rim = rim;
    u.corners.of(radius);
    lv_area_move(&sign, -card.x1, -card.y1);
    const float across = lv_area_get_width(&sign), x = sign.x1 + across / 2, y = sign.y1 + across / 2;
    u.painting.lay(u.light, form, width, height);
    u.from_x = x / width, u.from_y = y / height;
    choose_ink(u, sign);
    stage(u);
  }
  // Turned on, here or anywhere else in the house, for the first time ever too (0 until then): its light goes over it
  // once.
  const bool anew = same_scene && t.last_run > u.turned_on;
  u.turned_on = t.last_run;
  if (anew && seen(u) && !screen_motion::rests()) shine(u);
  // Over what paint_card gave them: that paints only what changed (PaintedFrom::coat).
  set_color(w.icon, LV_STYLE_TEXT_COLOR, lv_color_hex(u.sign));
  if (coat == DISC) return;
  for (auto *label : {w.title, w.value, w.unit}) set_color(label, LV_STYLE_TEXT_COLOR, lv_color_hex(u.ink));
  set_color(w.circle, LV_STYLE_BG_COLOR, lv_color_hex(u.pale ? tone::ON_LIGHT : tone::BRIGHT));
  set_number(w.circle, LV_STYLE_BG_OPA, LV_OPA_COVER * (u.pale ? SHADE : GLASS) / 100);
}
}  // namespace scene_tiles
}  // namespace runtime_tiles
#endif  // SD_MOD_SCENE_TILES
