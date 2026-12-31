// A cover on the glass: how its window and its bar are drawn, held and moved, the views of cover_view_lvgl.h
// (docs/COVERS.md).
//
// Compiled on its own, as weather_view.cpp and button_view.cpp are: every header of this component lands in main.cpp,
// and on Xtensa the literal pool of one object file must stay within reach of all of its code. With this in main.cpp
// the 4-inch Guition no longer linked (2026-12-12; docs/RELEASING.md, "The Xtensa literal range"). The cover's card
// stays in main.cpp (cover_card_lvgl.h): it is what a tile's sliders and keys are made of too. What proves it:
// web/wasm/test_cover_window.mjs and the host render's cover round.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "runtime_tiles.h"
#include "glass.h"
#if defined(USE_ESP32)
#include <esp_timer.h>
#endif

namespace runtime_tiles {
namespace cover_view {
Glass glass() {
  Glass g;
  g.shades = able();
#ifdef SD_MOD_COVER_WINDOW
#if defined(USE_ESP32)
  static const bool psram = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0;
  g.pictures = psram;
#else
  // The editor's preview stands in for every board, and is built with every module: the compact look is that of the
  // boards without this one (tests/test_cover_window.py).
  g.pictures = ui::large();
#endif
#endif
  return g;
}

// Every view there is. A handful: the covers on the page, on the pages kept beside it and on an open card.
std::vector<View *> views;
lv_timer_t *clock = nullptr;
constexpr int QUICK_FROM = 120000;  // pixels: a window larger than a tile's
constexpr uint32_t FRAME = 33, DRIFT = 1400;

View *of(lv_obj_t *obj) {
  for (auto *v : views)
    if (v->obj == obj) return v;
  return nullptr;
}

// ---- where it stands ----
static int pen() { return std::max(2, ui::mm(1) / 3); }
// The flat form's handle and the room it needs at the edge that moves.
struct Grip {
  int wide, edge, stub;
};

static Grip grip(int w, int h, bool thin) {
  const int side = std::min(w, h);
  Grip g;
  g.wide = std::max(3, std::min(ui::mm(1), side / 10));
  g.edge = std::max(3, side / (thin ? 7 : 14));
  g.stub = g.wide + 2 * g.edge;
  return g;
}

// A blind's slats read in a narrower window, a finger wide, so they have the style of the window they stand beside.
static bool thin(const View &v, int w, int h) { return v.bar || std::min(w, h) < ui::mm(v.turns ? 6 : 9); }
// A bar lies down whatever the cover does: one that closes from above or below fills from the left, as Home Assistant's
// position feature does.
static Way drawn_way(const View &v) { return v.bar && !across(v.way) ? LEFT : v.way; }
static Track flat_track(const View &v, int w, int h) {
  const Way way = drawn_way(v);
  const Grip g = grip(w, h, thin(v, w, h));
  Track t;
  t.length = across(way) ? w : h;
  if (v.turns) {
    t.open = g.stub;
    t.shut = h - g.stub;
    return t;
  }
  const float gap = std::max(2, ui::mm(1) / 3);
  switch (way) {
    case SIDES:
      t.open = g.stub;
      t.shut = (t.length - gap) / 2;
      break;
    case RIGHT:
    case UP:
      t.open = t.length - g.stub;
      t.shut = 0;
      break;
    default:
      t.open = g.stub;
      t.shut = t.length;
      break;
  }
  return t;
}

// The colour of the card it stands on.
static lv_color_t ground_of(const View &v) {
  return v.on_card ? theme::color(theme::CARD) : ground_under(lv_obj_get_parent(v.obj));
}

// How far slats at this tilt stand open: at 100 as Home Assistant counts, or at 50 and shut at both ends.
static float openness(const View &v, float tilt) {
  return v.at_half ? 100 - std::fabs(tilt - 50) * 2 : std::clamp(tilt, 0.0f, 100.0f);
}
#ifdef SD_MOD_COVER_WINDOW
static bool pictured(const View &v, int w, int h) { return v.style >= WINDOW && !v.flat_only && !thin(v, w, h); }
static cover_window::Shown shown(const View &v) {
  cover_window::Shown s{v.kind, v.way, v.style, v.light, v.fabric, 0, 0, 0, 0, 0, 0};
  const lv_color_t ground = ground_of(v);
  s.ground = uint32_t(ground.red) << 16 | uint32_t(ground.green) << 8 | ground.blue;
  s.radius = std::max(6, ui::mm(v.style == REAL ? 3 : 2));
  s.covered = covered(v.kind, v.motion.drawn);
  s.tilt = v.tilt.value;
  if (v.turns) {
    s.slats = true;
    s.kind = BLIND;
    s.way = DOWN;
    s.covered = 1;
    s.tilt = openness(v, v.motion.drawn);
    return s;
  }
  s.velocity = v.motion.wave.velocity;  // opening, the cloth shrinks to its side and its hem stays behind
  s.phase = v.motion.wave.velocity != 0 ? v.motion.wave.phase : 0;
  s.quick = v.quick;
  return s;
}
#endif
Lane lane(const View &v) {
  const int w = lv_obj_get_width(v.obj), h = lv_obj_get_height(v.obj);
  const Way way = drawn_way(v);
#ifdef SD_MOD_COVER_WINDOW
  if (pictured(v, w, h)) {
    const auto m = cover_window::marks(w, h, shown(v));
    return {way, m.track, m.middle};
  }
#endif
  return {way, flat_track(v, w, h), (across(way) ? h : w) / 2.0f};
}

static Track track(const View &v) { return lane(v).track; }
// The position under a point of the glass.
static float position_at(const View &v, const lv_point_t &p, bool mirror) {
  lv_area_t a;
  lv_obj_get_coords(v.obj, &a);
  const float along = across(drawn_way(v)) ? p.x - a.x1 : p.y - a.y1;
  return position_of(v.kind, track(v).covered(along, mirror));
}

// ---- drawing ----
static void box(lv_layer_t *layer, int x, int y, int w, int h, int radius, lv_color_t color,
                lv_opa_t opa = LV_OPA_COVER) {
  if (w <= 0 || h <= 0 || !opa) return;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = color;
  d.bg_opa = opa;
  d.radius = radius;
  const lv_area_t a{x, y, x + w - 1, y + h - 1};
  lv_draw_rect(layer, &d, &a);
}

static void stroke(lv_layer_t *layer, float x1, float y1, float x2, float y2, int width, lv_color_t color,
                   lv_opa_t opa = LV_OPA_COVER) {
  lv_draw_line_dsc_t d;
  lv_draw_line_dsc_init(&d);
  d.color = color;
  d.opa = opa;
  d.width = width;
  d.round_start = d.round_end = 1;
  d.p1.x = (lv_value_precise_t) x1;
  d.p1.y = (lv_value_precise_t) y1;
  d.p2.x = (lv_value_precise_t) x2;
  d.p2.y = (lv_value_precise_t) y2;
  lv_draw_line(layer, &d);
}

// A chevron at (x, y) pointing along (dx, dy).
static void chevron(lv_layer_t *layer, float x, float y, float size, int dx, int dy, int width, lv_color_t color,
                    lv_opa_t opa) {
  stroke(layer, x - dx * size * 0.5f - dy * size, y - dy * size * 0.5f - dx * size, x + dx * size * 0.5f,
         y + dy * size * 0.5f, width, color, opa);
  stroke(layer, x - dx * size * 0.5f + dy * size, y - dy * size * 0.5f + dx * size, x + dx * size * 0.5f,
         y + dy * size * 0.5f, width, color, opa);
}

static int knob_radius(int w, int h) {
  return std::clamp(std::min(w, h) / 10, std::max(6, ui::mm(1)), std::max(9, ui::mm(7) / 2));
}

// Home Assistant's handle: a round knob with a chevron to each side it goes.
static void knob(lv_layer_t *layer, float cx, float cy, int r, bool lying) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = theme::color(theme::COVER_KNOB);
  d.bg_opa = LV_OPA_COVER;
  d.radius = LV_RADIUS_CIRCLE;
  d.shadow_color = theme::color(theme::COVER_SHADE);
  d.shadow_opa = 90;
  d.shadow_width = std::max(4, ui::mm(2));
  d.shadow_offset_y = std::max(1, ui::mm(1) / 4);
  const int x = (int) std::lround(cx), y = (int) std::lround(cy);
  const lv_area_t a{x - r, y - r, x + r - 1, y + r - 1};
  lv_draw_rect(layer, &d, &a);
  for (int s = -1; s <= 1; s += 2)
    chevron(layer, x - 0.5f + (lying ? s * r * 0.40f : 0), y - 0.5f + (lying ? 0 : s * r * 0.40f), r * 0.30f,
            lying ? s : 0, lying ? 0 : s, std::max(2, r / 6), theme::color(theme::COVER_MARK), LV_OPA_COVER);
}

// The places that stand at `covered` along the way: one edge, or the two of a pair. Edges so near that their knobs
// would lie on one another are one, in the middle.
template <class F>
static void each_edge(Way way, const Track &t, float covered, float near, F &&f) {
  const float at = t.edge(covered);
  if (way != SIDES) {
    f(at, false);
    return;
  }
  if (t.length - 2 * at < near) {
    f(t.length / 2, false);
    return;
  }
  f(at, false);
  f(t.length - at, true);
}

// Whether the two chevrons of a cover on its way show, and how far they have drifted (-1 to 1) and how strong.
static bool drifts(const View &v, float &shift, float &strength) {
  if (!v.moving || v.motion.held()) return false;
  const float p = (esphome::millis() % DRIFT) / float(DRIFT);
  shift = p * 2 - 1;
  strength = 1 - std::fabs(shift);
  return true;
}

// Where they drift: in the middle of the larger part of the way, before the place it goes to (Home Assistant's
// _movingHintAnchor), so they never lie under the handle.
static float drift_place(const View &v) {
  const float anchor = std::clamp(v.motion.goal(), 0.0f, 100.0f);
  return covered(v.kind, anchor >= 50 ? anchor / 2 : (anchor + 100) / 2);
}

static void hint(const View &v, lv_layer_t *layer, const lv_area_t &a, const Track &t, float middle, bool on_picture,
                 bool slim) {
  float shift, strength;
  if (!drifts(v, shift, strength)) return;
  const Way way = drawn_way(v);
  const bool lying = across(way);
  const int w = lv_area_get_width(&a), h = lv_area_get_height(&a), side = std::min(w, h);
  const float size = slim ? side * 0.17f : std::clamp(side * 0.045f, 4.0f, float(std::max(5, ui::mm(2))));
  const int width = std::max(2, int(size * 0.42f));
  const int closing = v.moving < 0 ? 1 : -1;
  const int sign = (t.shut > t.open ? 1 : -1) * closing * (v.kind == AWNING ? -1 : 1);
  const lv_opa_t opa = (lv_opa_t) (strength * 235);
  each_edge(way, t, drift_place(v), 0, [&](float at, bool mirror) {
    const int s = mirror ? -sign : sign;
    const float along = at + s * shift * size * 0.9f;
    for (int k = 0; k < 2; ++k) {
      const float q = along + s * (k ? 0.75f : -0.75f) * size;
      const float x = a.x1 + (lying ? q : middle), y = a.y1 + (lying ? middle : q);
      if (on_picture)
        chevron(layer, x, y + 1, size, lying ? s : 0, lying ? 0 : s, width + 2, theme::color(theme::COVER_SHADE),
                opa / 4);
      chevron(layer, x, y, size, lying ? s : 0, lying ? 0 : s, width, theme::color(theme::COVER_KNOB),
              k ? opa : opa / 2);
      if (!on_picture)
        chevron(layer, x, y, size, lying ? s : 0, lying ? 0 : s, width,
                lv_obj_get_style_bg_color(v.obj, LV_PART_INDICATOR), k ? opa / 2 : opa / 4);
    }
  });
}

// The flat form of the slats' tilt: the slats at their angle in a pale tint, and an accent handle over them
// (cover_paint.h, as the lying bar of the tilt is drawn).
static void flat_slats(const View &v, lv_layer_t *layer, const lv_area_t &a) {
  const int w = lv_area_get_width(&a), h = lv_area_get_height(&a), width = std::max(3, ui::mm(1) + 1);
  box(layer, a.x1, a.y1, w, h, lv_obj_get_style_radius(v.obj, LV_PART_MAIN),
      lv_obj_get_style_bg_color(v.obj, LV_PART_MAIN));
  const auto s = cover_tile::slats(w, h, v.motion.drawn, ui::mm(3), width, v.at_half);
  for (int i = 0; i < s.count; ++i)
    stroke(layer, a.x1 + s.slat[i].x1, a.y1 + s.slat[i].y1, a.x1 + s.slat[i].x2, a.y1 + s.slat[i].y2, width,
           lv_color_hex(cover_paint::slats()));
  if (!v.ready || !(v.motion.known() || v.motion.held() || v.motion.waiting())) return;
  const int thick = std::max(4, w / 14), lng = w * 3 / 5,
            at = (int) std::lround(flat_track(v, w, h).edge(covered(v.kind, v.motion.handle.value)));
  box(layer, a.x1 + (w - lng) / 2, a.y1 + at - thick / 2, lng, thick, thick / 2,
      lv_obj_get_style_bg_color(v.obj, LV_PART_INDICATOR));
}

// The flat form: what is covered in the cover's colour, on its pale ground, with a handle in each edge.
static void flat(const View &v, lv_layer_t *layer, const lv_area_t &a) {
  const int w = lv_area_get_width(&a), h = lv_area_get_height(&a);
  const bool slim = thin(v, w, h);
  const Way way = drawn_way(v);
  const bool lying = across(way);
  const Track t = flat_track(v, w, h);
  const Grip g = grip(w, h, slim);
  const int radius = std::min<int>(lv_obj_get_style_radius(v.obj, LV_PART_MAIN), std::min(w, h) / 2);
  const lv_color_t fill = lv_obj_get_style_bg_color(v.obj, LV_PART_INDICATOR),
                   ground = lv_obj_get_style_bg_color(v.obj, LV_PART_MAIN);
  if (!v.bar) box(layer, a.x1, a.y1, w, h, radius, ground);
  const float now = covered(v.kind, v.motion.drawn), goes = covered(v.kind, v.motion.handle.value);
  // One panel from its side to its edge.
  auto panel = [&](float edge, bool from_end) {
    const int at = (int) std::lround(edge), len = from_end ? (int) t.length - at : at;
    const int p = from_end ? at : 0;
    if (lying) box(layer, a.x1 + p, a.y1, len, h, std::min(radius, std::min(len, h) / 2), fill);
    else box(layer, a.x1, a.y1 + p, w, len, std::min(radius, std::min(len, w) / 2), fill);
  };
  if (v.motion.known() || v.motion.held()) {
    const float edge = t.edge(now);
    if (way == SIDES) {
      panel(edge, false);
      panel(t.length - edge, true);
    } else panel(edge, t.open > t.shut);
  }
  hint(v, layer, a, t, (lying ? h : w) / 2.0f, false, slim);
  if (!v.ready || !(v.motion.known() || v.motion.held() || v.motion.waiting())) return;
  // The handle lies inside the edge it belongs to. Where the cover is not there yet it stands on the bare ground, in
  // the cover's colour.
  const int lng = (lying ? h : w) * (slim ? 50 : 34) / 100;
  auto handle = [&](float edge, bool from_end) {
    const float at = from_end ? edge + g.edge : edge - g.edge - g.wide;
    const float mine = from_end && way == SIDES ? t.length - t.edge(now) : t.edge(now);
    const bool over_panel = from_end ? at >= mine : at + g.wide <= mine;
    const lv_color_t c = over_panel ? lv_obj_get_style_bg_color(v.obj, LV_PART_KNOB) : fill;
    const int p = (int) std::lround(at);
    if (lying) box(layer, a.x1 + p, a.y1 + (h - lng) / 2, g.wide, lng, g.wide / 2, c);
    else box(layer, a.x1 + (w - lng) / 2, a.y1 + p, lng, g.wide, g.wide / 2, c);
  };
  const float edge = t.edge(goes);
  if (way == SIDES) {
    handle(edge, false);
    handle(t.length - edge, true);
  } else if (way == RIGHT || way == UP) handle(edge, true);
  else handle(edge, false);
}
#ifdef SD_MOD_COVER_WINDOW
// The picture, and over it the rings, the line where it goes, the chevrons while it moves and the knobs.
// What a card's window costs, once a second in the debug log while it is drawn: its picture, and LVGL's frames around
// it
// ("cover: card window WxH ..."), the measure behind its largest size (docs/COVERS.md).
struct Cost {
  uint32_t from = 0, paints = 0, paint_us = 0, most_us = 0;
};

static Cost cost;
static void counted(const View &v, const lv_area_t &a, uint32_t us) {
#if defined(USE_ESP32)
  if (!v.on_card) return;
  const uint32_t now = esphome::millis();
  if (!cost.from || now - cost.from > 3000) {
    cost = {};
    cost.from = now;
    glass::held_since();
  }  // a card opened again: a count of its own
  ++cost.paints;
  cost.paint_us += us;
  cost.most_us = std::max(cost.most_us, us);
  if (now - cost.from < 1000) return;
  const auto h = glass::held_since();
  ESP_LOGI(
      "cover",
      "card window %dx%d: in %u ms painted %u times, %.1f ms (at most %.1f); LVGL refreshed %u times, %.1f ms (at most %.1f)",
      (int) lv_area_get_width(&a), (int) lv_area_get_height(&a), (unsigned) (now - cost.from), (unsigned) cost.paints,
      cost.paint_us / 1000.0f, cost.most_us / 1000.0f, (unsigned) h.refreshes, h.refresh_us / 1000.0f,
      h.refresh_most_us / 1000.0f);
  cost = {};
  cost.from = now;
#else
  (void) v;
  (void) a;
  (void) us;
#endif
}

static bool window(View &v, lv_layer_t *layer, const lv_area_t &a) {
  const auto s = shown(v);
  cover_window::Marks m;
#if defined(USE_ESP32)
  const int64_t began = esp_timer_get_time();
#endif
  if (!cover_window::draw(v.picture, layer, a, s, m)) return false;
#if defined(USE_ESP32)
  counted(v, a, uint32_t(esp_timer_get_time() - began));
#endif
  const bool lying = across(v.way);
  for (int i = 0; i < m.rings; ++i) {
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_TRANSP;
    d.radius = LV_RADIUS_CIRCLE;
    d.border_width = std::max(1, m.ring / 4);
    d.border_opa = LV_OPA_COVER;
    d.border_color = theme::color(v.style == REAL ? theme::COVER_RING : theme::COVER_RING_DRAWN);
    const int x = a.x1 + (int) std::lround(m.ring_x[i]), y = a.y1 + m.ring_y;
    const lv_area_t r{x - m.ring * 3 / 4, y - m.ring, x + m.ring * 3 / 4, y + m.ring};
    lv_draw_rect(layer, &d, &r);
  }
  const float goes = covered(v.kind, v.motion.handle.value);
  const int r = knob_radius(lv_area_get_width(&a), lv_area_get_height(&a));
  const bool handles = v.ready && (v.motion.known() || v.motion.held() || v.motion.waiting());
  if (handles && !v.turns && (v.motion.waiting() || v.motion.held()) && v.motion.apart()) {
    const int width = pen();
    each_edge(v.way, m.track, goes, 2.0f * r, [&](float at, bool) {
      for (int k = 0; k < 2; ++k) {
        const lv_color_t c = theme::color(k ? theme::COVER_KNOB : theme::COVER_SHADE);
        const lv_opa_t opa = k ? LV_OPA_COVER : LV_OPA_20;
        if (lying)
          stroke(layer, a.x1 + at, a.y1 + m.line_from + width, a.x1 + at, a.y1 + m.line_to - width,
                 k ? width : width + 2, c, opa);
        else
          stroke(layer, a.x1 + m.line_from + width, a.y1 + at, a.x1 + m.line_to - width, a.y1 + at,
                 k ? width : width + 2, c, opa);
      }
    });
  }
  if (v.turns) {
    const int width = (int) std::lround(m.gauge), x = a.x1 + (int) std::lround(m.middle - m.gauge / 2),
              from = (int) std::lround(m.track.open - m.gauge / 2);
    box(layer, x, a.y1 + from, width, (int) std::lround(m.track.shut - m.track.open) + width, width / 2,
        theme::color(theme::COVER_KNOB), LV_OPA_50);
  }
  hint(v, layer, a, m.track, m.middle, true, false);
  if (handles)
    each_edge(v.way, m.track, goes, 2.0f * r, [&](float at, bool) {
      // Whole, also at the end of a cover that closes against the side of its window.
      at = std::clamp(at, r + 1.0f, (lying ? lv_area_get_width(&a) : lv_area_get_height(&a)) - r - 1.0f);
      knob(layer, a.x1 + (lying ? at : m.middle), a.y1 + (lying ? m.middle : at), r, lying);
    });
  return true;
}
#endif
// A cover Home Assistant cannot reach is pale: a wash of the card's colour over all of it.
static void veil(const View &v, lv_layer_t *layer, const lv_area_t &a) {
  if (v.bar || !lv_obj_has_state(v.obj, LV_STATE_DISABLED)) return;
  box(layer, a.x1, a.y1, lv_area_get_width(&a), lv_area_get_height(&a), lv_obj_get_style_radius(v.obj, LV_PART_MAIN),
      ground_of(v), LV_OPA_60);
}
#ifdef SD_MOD_COVER_WINDOW
// A window covers its whole place, its corners in the card's colour too: LVGL need not draw the card under it first.
static void cover_event(lv_event_t *e) {
  auto *v = static_cast<View *>(lv_event_get_user_data(e));
  lv_area_t a;
  lv_obj_get_coords(v->obj, &a);
  if (!pictured(*v, lv_area_get_width(&a), lv_area_get_height(&a)) || !lv_area_is_in(lv_event_get_cover_area(e), &a, 0))
    return;
  lv_event_set_cover_res(e, LV_COVER_RES_COVER);
  lv_event_stop_processing(e);  // the object itself, which has no ground, would say otherwise
}
#endif
static void draw_event(lv_event_t *e) {
  auto *v = static_cast<View *>(lv_event_get_user_data(e));
  auto *layer = lv_event_get_layer(e);
  theme::LookScope look(
      theme::other_look(v->obj));  // drawn by LVGL, in its card's look (docs/THEME.md "A card's look")
  lv_area_t a;
  lv_obj_get_coords(v->obj, &a);
#ifdef SD_MOD_COVER_WINDOW
  if (pictured(*v, lv_area_get_width(&a), lv_area_get_height(&a))) {
    if (window(*v, layer, a)) {
      veil(*v, layer, a);
      return;
    }
    v->flat_only = true;  // no memory left for its picture: flat from now on, until the view is made again
    ESP_LOGW("cover", "No memory for a window of %dx%d: drawn flat", (int) lv_area_get_width(&a),
             (int) lv_area_get_height(&a));
  }
#endif
  if (v->turns) flat_slats(*v, layer, a);
  else flat(*v, layer, a);
  veil(*v, layer, a);
}

// ---- what changed ----
// The glass is sent only what is another picture than before: a large window is 650,000 pixels, and what a frame waits
// for is the memory. The cloth and its edge, and the handles with the line they stand on.
static void redraw(View &v) {
#ifdef SD_MOD_COVER_WINDOW
  lv_area_t a;
  lv_obj_get_coords(v.obj, &a);
  const int w = lv_area_get_width(&a), h = lv_area_get_height(&a);
  if (!v.turns && pictured(v, w, h)) {
    const auto now = shown(v);
    const auto seen = v.seen;
    const float stood = v.seen_handle, stands = v.motion.handle.value;
    const bool was_apart = v.seen_apart, apart = (v.motion.waiting() || v.motion.held()) && v.motion.apart();
    v.seen = now;
    v.seen_handle = stands;
    v.seen_apart = apart;
    lv_area_t parts[2];
    const int n = v.seen_once ? cover_window::changed(w, h, seen, now, parts) : -1;
    v.seen_once = true;
    if (n >= 0) {
      auto send = [&](lv_area_t part) {
        lv_area_move(&part, a.x1, a.y1);
        lv_area_t in;
        if (lv_area_intersect(&in, &part, &a)) lv_obj_invalidate_area(v.obj, &in);
      };
      for (int i = 0; i < n; ++i) send(parts[i]);
      const auto m = cover_window::marks(w, h, now);
      const bool lying = across(v.way);
      const int r = knob_radius(w, h), room = r + std::max(4, ui::mm(2)) + std::max(1, ui::mm(1) / 4) + 2;
      for (const auto &[at_value, line] :
           {std::pair<float, bool>{stood, was_apart}, std::pair<float, bool>{stands, apart}})
        each_edge(v.way, m.track, covered(v.kind, at_value), 2.0f * r, [&, line = line](float at, bool) {
          at = std::clamp(at, r + 1.0f, (lying ? w : h) - r - 1.0f);
          const int x = int(lying ? at : m.middle), y = int(lying ? m.middle : at), thick = pen() + 3;
          send({x - room, y - room, x + room, y + room});
          if (line) send(lying ? lv_area_t{x - thick, 0, x + thick, h - 1} : lv_area_t{0, y - thick, w - 1, y + thick});
        });
      return;
    }
  }
#endif
  lv_obj_invalidate(v.obj);
}

// It is drawn whole by something else: what was sent before says nothing any more.
static void afresh(View &v) {
#ifdef SD_MOD_COVER_WINDOW
  v.seen_once = v.quick = false;
#else
  (void) v;
#endif
}

// ---- time ----
static bool on_glass(const View &v) { return lv_obj_is_visible(v.obj); }
// A step of one view; whether it must be stepped again.
static bool advance(View &v) {
  const uint32_t now = esphome::millis();
  // A frame that took longer moves no further than a tenth of a second does, so a page being built does not make the
  // cover leap. A glass that is drawn only now and then (the editor's cards, one step a second) is given all of its
  // time.
  const uint32_t since = v.stepped ? now - v.stepped : FRAME;
  const int steps = since > 250 ? std::min<uint32_t>(30, since / 50) : 1;
  const float dt = std::min<uint32_t>(100, since / steps) / 1000.0f;
  v.stepped = now;
  if (!on_glass(v)) {
    v.motion.settle();
    v.tilt.jump(v.tilt_to);
    v.stepped = 0;
    afresh(v);
    return false;
  }
  bool moved = false;
  for (int i = 0; i < steps; ++i) {
    moved = v.motion.step(dt) || moved;
    moved = v.tilt.move(v.tilt_to, dt) || moved;
  }
  float shift, strength;
  const bool drifting = drifts(v, shift, strength);
#ifdef SD_MOD_COVER_WINDOW
  // A large window is drawn a little coarser while it moves, and whole again once it stood still for a moment.
  const bool large = lv_obj_get_width(v.obj) * lv_obj_get_height(v.obj) > QUICK_FROM;
  v.still = moved ? 0 : std::min<uint32_t>(1000, v.still + since);
  const bool sharpen = v.quick && v.still > 150;
  if (moved && large) v.quick = true;
  if (sharpen) v.quick = false;
  if (moved || sharpen) redraw(v);
  const bool more = v.quick;
#else
  if (moved) redraw(v);
  const bool more = false;
#endif
  if (drifting) {
    // The chevrons alone: the cover under them stands still, and the rest of a large window is not sent again.
    lv_area_t a;
    lv_obj_get_coords(v.obj, &a);
    const int w = lv_area_get_width(&a), h = lv_area_get_height(&a),
              room = thin(v, w, h) ? std::min(w, h) : std::max(16, std::min(w, h) / 5);
    const auto [way, t, middle] = lane(v);
    each_edge(way, t, drift_place(v), 0, [&](float at, bool) {
      const int x = a.x1 + int(across(way) ? at : middle), y = a.y1 + int(across(way) ? middle : at);
      lv_area_t part{std::max<int>(a.x1, x - room), std::max<int>(a.y1, y - room), std::min<int>(a.x2, x + room),
                     std::min<int>(a.y2, y + room)};
      lv_obj_invalidate_area(v.obj, &part);
    });
  }
  if (!moved && !drifting && !more) v.stepped = 0;
  return moved || drifting || more;
}

static void tick(lv_timer_t *) {
  bool any = false;
  for (size_t i = 0; i < views.size(); ++i) any = advance(*views[i]) || any;
  if (!any && clock) {
    lv_timer_delete(clock);
    clock = nullptr;
  }
}

static void wake() {
  if (!clock) clock = lv_timer_create(tick, FRAME, nullptr);
}

static void drop(View *v) {
  views.erase(std::remove(views.begin(), views.end(), v), views.end());
#ifdef SD_MOD_COVER_WINDOW
  cover_window::release(v->picture);
#endif
  delete v;
}

// ---- a finger on a window ----
static void let_go(View &v) {
  v.finger.cancel();
  v.motion.finger = NAN;
  v.motion.swipe = false;
  if (captured_slider == v.obj) captured_slider = nullptr;
  if (v.held) v.held(v, NAN);
  wake();
}

static void finger_event(lv_event_t *e) {
  auto &v = *static_cast<View *>(lv_event_get_user_data(e));
  const auto code = lv_event_get_code(e);
  auto *indev = lv_indev_active();
  lv_point_t p{};
  if (indev) lv_indev_get_point(indev, &p);
  lv_area_t a;
  lv_obj_get_coords(v.obj, &a);
  const bool lying = across(v.way);
  const float along = lying ? p.x - a.x1 : p.y - a.y1;
  if (code == LV_EVENT_PRESSED) {
    if (!indev || !v.ready || (!v.sets && !v.pulls)) return;
    captured_slider = v.obj;  // the page keeps this card as it is while a finger is on it
    v.landed = p;
    v.covered_landed = covered(v.kind, std::clamp(v.motion.goal(), 0.0f, 100.0f));
    v.mirror = v.way == SIDES && right_half(track(v), along, along, v.covered_landed);
    v.finger.land(v.motion, position_at(v, p, v.mirror), v.sets);
    return;
  }
  if (!v.finger.down) return;
  if (code == LV_EVENT_PRESSING) {
    if (!v.ready) {
      let_go(v);
      return;
    }  // Home Assistant went away under the finger
    if (!v.finger.dragging) {
      const int dx = p.x - v.landed.x, dy = p.y - v.landed.y;
      if (dx * dx + dy * dy < ui::mm(1) * ui::mm(1) * 2) return;
      // Two halves that meet: the finger opens the one it pulls away.
      if (v.way == SIDES) {
        const float from = v.landed.x - a.x1;
        const bool right = right_half(track(v), from, along, v.covered_landed);
        if (right != v.mirror) {
          v.mirror = right;
          v.finger.land(v.motion, position_at(v, v.landed, right), v.sets);
        }
      }
    }
    const float before = v.motion.finger, to = v.finger.drag(position_at(v, p, v.mirror));
    v.motion.finger = to;
    v.motion.swipe = !v.sets;
    if (to == before) return;
    if (v.held) v.held(v, to);
    advance(v);  // with the finger, not a frame later
    wake();
    return;
  }
  if (code == LV_EVENT_PRESS_LOST) {
    let_go(v);
    return;
  }
  if (code == LV_EVENT_LONG_PRESSED) {
    if (v.finger.dragging || !v.rests) return;
    let_go(v);
    v.rests(v);
    return;
  }
  if (code == LV_EVENT_RELEASED) {
    using End = cover_motion::Finger::End;
    const auto result = v.finger.lift(v.motion, position_at(v, p, v.mirror));
    // The handle stays where it was let go, from this moment on: the tile is drawn again a little later, and what it
    // says then (feed) takes this over, or takes it back where nothing went out.
    if (result.end != End::NOTHING)
      v.motion.asked = result.end == End::SET ? result.position : result.end == End::OPEN ? 100 : 0;
    let_go(v);
    // Refused before it went out (a bounce, a cover that just went away): nobody will say what came of it, so the
    // handle goes back by itself.
    if (result.end != End::NOTHING && !(v.said && v.said(v, result))) {
      v.motion.asked = NAN;
      wake();
    }
  }
}

static void delete_event(lv_event_t *e) {
  auto *v = static_cast<View *>(lv_event_get_user_data(e));
  if (captured_slider == v->obj) captured_slider = nullptr;
  drop(v);
}

// ---- making one ----
// A window of w by h, drawn and held by itself.
View *make(lv_obj_t *parent, int x, int y, int w, int h, bool turns) {
  auto *o = kit::room(parent, {x, y, w, h});
  lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLL_CHAIN);
  lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_radius(o, std::max(6, std::min(w, h) / 12), 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(cover_paint::track()), LV_PART_MAIN);
  lv_obj_set_style_bg_color(o, lv_color_hex(cover_paint::ACCENT), LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(o, theme::color(theme::KNOB), LV_PART_KNOB);
  auto *v = new View();
  v->obj = o;
  v->turns = turns;
  views.push_back(v);
  lv_obj_add_event_cb(o, draw_event, LV_EVENT_DRAW_MAIN, v);
#ifdef SD_MOD_COVER_WINDOW
  lv_obj_add_event_cb(o, cover_event, (lv_event_code_t) (LV_EVENT_COVER_CHECK | LV_EVENT_PREPROCESS), v);
#endif
  lv_obj_add_event_cb(o, finger_event, LV_EVENT_PRESSED, v);
  lv_obj_add_event_cb(o, finger_event, LV_EVENT_PRESSING, v);
  lv_obj_add_event_cb(o, finger_event, LV_EVENT_PRESS_LOST, v);
  lv_obj_add_event_cb(o, finger_event, LV_EVENT_RELEASED, v);
  lv_obj_add_event_cb(o, finger_event, LV_EVENT_LONG_PRESSED, v);
  lv_obj_add_event_cb(o, delete_event, LV_EVENT_DELETE, v);
  return v;
}

// The same drawing on a slider that keeps its own finger: its fill and its knob are no longer LVGL's.
static View *dress(lv_obj_t *slider) {
  if (auto *v = of(slider)) return v;
  auto *v = new View();
  v->obj = slider;
  v->bar = true;
  views.push_back(v);
  lv_obj_set_style_opa(slider, LV_OPA_TRANSP, LV_PART_INDICATOR);
  lv_obj_set_style_opa(slider, LV_OPA_TRANSP, LV_PART_KNOB);
  lv_obj_add_event_cb(slider, draw_event, LV_EVENT_DRAW_MAIN_END, v);
  lv_obj_add_event_cb(slider, delete_event, LV_EVENT_DELETE, v);
  lv_obj_invalidate(slider);
  return v;
}

// The slider is another tile's now (a light on the page turned to): LVGL's own drawing again.
static void undress(lv_obj_t *slider) {
  auto *v = of(slider);
  if (!v) return;
  lv_obj_remove_event_cb_with_user_data(slider, draw_event, v);
  lv_obj_remove_event_cb_with_user_data(slider, delete_event, v);
  lv_obj_remove_local_style_prop(slider, LV_STYLE_OPA, LV_PART_INDICATOR);
  lv_obj_remove_local_style_prop(slider, LV_STYLE_OPA, LV_PART_KNOB);
  drop(v);
  lv_obj_invalidate(slider);
}

// ---- what Home Assistant says ----
// "07:12" as minutes of the day, -1 for no time. (sscanf would do it, and brings 10 KB of its own to a 4 MB board.)
static int minutes_of(const std::string &clock) {
  const size_t colon = clock.find(':');
  if (colon == std::string::npos || !colon) return -1;
  return std::atoi(clock.c_str()) * 60 + std::atoi(clock.c_str() + colon + 1);
}

static Light light_now(const Tile &t) {
  const auto now = now_time ? now_time() : esphome::ESPTime{};
  if (!now.is_valid()) return DAY;
  return light(now.hour * 60 + now.minute, minutes_of(t.extra().sunrise), minutes_of(t.extra().sunset));
}

// Where a cover stands without a position: at the end its state names (Home Assistant's valueFromState), also one that
// has positions and did not say its own yet, so a cover that says it is open is never drawn shut.
static float stands(float position, const std::string &state) {
  if (std::isfinite(position)) return position;
  if (state == "closed" || state == "opening") return 0;
  return state == "open" || state == "closing" ? 100 : NAN;
}

void feed(View &v, const Tile &t) {
  namespace has = tile_controls::feature;
  const bool on_way = t.travelling() && t.travel.tilt == v.turns;
  const float before_real = v.motion.real, before_asked = v.motion.asked, tilt = t.extra().tilt;
  if (v.turns) v.motion.real = on_way ? t.travel.real : tilt;
  else
    v.motion.real =
        on_way ? stands(t.travel.real, cover_travel::state_word(t.travel.real_state)) : stands(t.position, t.state);
  v.motion.asked = !on_way ? NAN : std::isfinite(t.travel.to) ? t.travel.to : t.travel.dir > 0 ? 100 : 0;
  // Only what Home Assistant says: a key pressed here shows "opening" before the cover does anything.
  const auto reported = on_way ? t.travel.real_state : cover_travel::state_of(t.state);
  const int heading = v.turns                                    ? 0
                      : reported == cover_travel::State::OPENING ? 1
                      : reported == cover_travel::State::CLOSING ? -1
                                                                 : 0;
  const bool turned = heading != v.motion.heading;
  v.motion.heading = heading;
  // Slats are a blind's whatever the cover is called: they turn the same way in every style (docs/COVERS.md).
  const Kind kind = v.turns ? BLIND : cover_look::kind(t.cover_choice, t.device_class);
  const Way way = v.turns ? DOWN : cover_look::way(t.cover_choice, t.device_class);
  const Style style = cover_look::style(t.cover_choice, glass());
  const Light light = style >= WINDOW ? light_now(t) : DAY;
  const bool ready = fresh() && t.available() && !t.waiting(esphome::millis());
  const int8_t moving = v.turns ? 0 : t.state == "opening" ? 1 : t.state == "closing" ? -1 : 0;
  const bool sets =
      v.turns ? (t.supported & has::COVER_TILT_POSITION) != 0 : !t.supported || (t.supported & has::COVER_POSITION);
  const bool pulls = !v.turns && !sets && (t.supported & has::COVER_OPEN) && (t.supported & has::COVER_CLOSE);
  v.at_half = t.tilt_middle;
  v.tilt_to = std::isfinite(tilt) ? openness(v, tilt) : 35;
  const bool looks =
      kind != v.kind || way != v.way || style != v.style || light != v.light || t.cover_choice.fabric != v.fabric;
  const bool changed = looks || ready != v.ready || moving != v.moving;
  v.kind = kind;
  v.way = way;
  v.style = style;
  v.light = light;
  v.fabric = t.cover_choice.fabric;
  v.ready = ready;
  v.moving = moving;
  v.sets = sets;
  v.pulls = pulls;
  if (!v.bar) {
    if (t.available()) lv_obj_remove_state(v.obj, LV_STATE_DISABLED);
    else lv_obj_add_state(v.obj, LV_STATE_DISABLED);
    if (!ready && v.finger.down) let_go(v);
  }
  const auto other = [](float a, float b) {
    return std::isfinite(a) != std::isfinite(b) || (std::isfinite(a) && a != b);
  };
  if (!v.fed || looks) {  // a view just made, or another cover in its place: it stands where it stands
    v.fed = true;
    if (!v.motion.held()) v.motion.settle();
    v.tilt.jump(v.tilt_to);
    afresh(v);
    lv_obj_invalidate(v.obj);
    if (moving) wake();
  } else if (changed || turned || other(before_real, v.motion.real) || other(before_asked, v.motion.asked) ||
             v.tilt.value != v.tilt_to) {
    if (changed) {
      afresh(v);
      lv_obj_invalidate(v.obj);
    }
    wake();
  }
}

// A tile's slider as it is painted: a cover's takes the view's drawing, any other's is LVGL's own.
void bar(lv_obj_t *slider, const Tile &t) {
  if (t.domain() != Domain::COVER || !able()) {
    undress(slider);
    return;
  }
  feed(*dress(slider), t);
}

// A finger on a dressed slider: the value under it along the way this cover closes (a slider counts from the left), and
// the drawing with it.
void bar_finger(lv_obj_t *slider, Touch touch) {
  auto *v = of(slider);
  auto *indev = lv_indev_active();
  if (!v || !indev) return;
  lv_point_t p;
  lv_indev_get_point(indev, &p);
  if (touch != Touch::LEAVES) {
    if (v->way == SIDES && !v->motion.held()) {
      lv_area_t a;
      lv_obj_get_coords(slider, &a);
      v->mirror = p.x - a.x1 > lv_area_get_width(&a) / 2;
    }
    const float position = std::clamp(position_at(*v, p, v->mirror), 0.0f, 100.0f);
    lv_slider_set_value(slider, (int) std::lround((100 - position) / 100 * lv_slider_get_max_value(slider)),
                        LV_ANIM_OFF);
    v->motion.finger = std::round(position);
    advance(*v);
    if (touch == Touch::DROPS) {
      v->motion.asked = v->motion.finger;
      v->motion.finger = NAN;
    }
  } else {
    v->motion.finger = NAN;
  }
  wake();
}
}  // namespace cover_view
}  // namespace runtime_tiles
