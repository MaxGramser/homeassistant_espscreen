// The energy card on the glass (firmware 0.47.0). A full screen paints the flow of module energy_flow
// (its header: the scene energy_card.h builds, with its dots on a timer of their own); a lite screen paints
// the same moment as rows (energy_rows.h), in one object's draw event both.
//
// Compiled on its own, as page_receiver.cpp is: every header of this component lands in main.cpp, and on Xtensa the
// literal pool of one object file must stay within reach of all of its code (page_receiver.cpp says how that broke).
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"  // the tier's modules: SD_MOD_ENERGY_FLOW
#include "esphome/core/log.h"
#include "runtime_tiles.h"
#include "draw_text.h"
#ifndef SD_MOD_ENERGY_FLOW
#include "energy_rows.h"
#endif

#include <unordered_map>

namespace energy_view {
using runtime_tiles::Tile;
using runtime_tiles::Widgets;
namespace rt = runtime_tiles;
namespace ec = energy_card;

static theme::Role role(ec::Paint p) {
  switch (p) {
    case ec::Paint::SOLAR: return theme::ENERGY_SOLAR;
    case ec::Paint::GRID_IN: return theme::ENERGY_GRID;
    case ec::Paint::GRID_OUT: return theme::ENERGY_RETURN;
    case ec::Paint::BATTERY_OUT: return theme::ENERGY_BATTERY_OUT;
    case ec::Paint::BATTERY_IN: return theme::ENERGY_BATTERY_IN;
    case ec::Paint::DEVICE0: return theme::ENERGY_DEVICE_1;
    case ec::Paint::DEVICE1: return theme::ENERGY_DEVICE_2;
    case ec::Paint::DEVICE2: return theme::ENERGY_DEVICE_3;
    case ec::Paint::DEVICE3: return theme::ENERGY_DEVICE_4;
    case ec::Paint::REST: return theme::ENERGY_REST;
    case ec::Paint::MUTED: return theme::MUTED;
    case ec::Paint::IDLE: return theme::LINE;
    case ec::Paint::ACCENT: return theme::ACCENT;
    case ec::Paint::INK: default: return theme::INK;
  }
}
static lv_color_t paint(ec::Paint p) { return theme::color(role(p)); }
// The same for a glyph or words, which are ink on a glass of ink: a circle's ring may be a tone, its number may not.
static lv_color_t words(ec::Paint p) { return lv_color_hex(theme::mark(theme::hex(role(p)))); }

static bool meets(const lv_area_t &clip, int x1, int y1, int x2, int y2) {
  return x1 <= clip.x2 && x2 >= clip.x1 && y1 <= clip.y2 && y2 >= clip.y1;
}

struct View;
static View *view_of(lv_obj_t *canvas) {
  auto *extra = canvas ? lv_obj_get_parent(canvas) : nullptr;
  auto *owner = extra ? rt::extra_owner(extra) : nullptr;
  return owner ? owner->energy : nullptr;
}

// The sensor behind a circle as the card a tap opens shows it: Home Assistant's own state and unit, and the circle's
// word (a source) or the device's name for a heading. False when the card has no such sensor.
struct Sensor { std::string entity, name, state, unit; };
static bool reading(const ec::Data &data, const std::string &entity, Sensor &out) {
  if (entity.empty()) return false;
  const ec::Reading *found = nullptr;
  for (auto &r : data.readings) if (r.entity == entity) found = &r;
  if (!found) return false;
  out.entity = entity; out.state = found->state; out.unit = found->unit;
  out.name = entity == data.solar_entity ? rt::tr(rt::txt::energy_solar) : entity == data.grid_entity ? rt::tr(rt::txt::energy_grid)
           : entity == data.battery_entity ? rt::tr(rt::txt::energy_battery) : entity;
  for (auto &d : data.devices) if (d.entity == entity) out.name = d.name;
  return true;
}

#ifdef SD_MOD_ENERGY_FLOW
#define ENERGY_VIEW_PARTS
#include "module_energy_flow.h"
#undef ENERGY_VIEW_PARTS
#else
// A lite screen's energy card (module energy_flow has the flow): the moment as rows, energy_rows.h's plan painted in
// one object, as the flow is. A new moment plans the rows again and redraws that object; nothing is built again.
struct View {
  energy_rows::Plan plan;
  std::shared_ptr<const ec::Data> data;
  std::array<const lv_font_t *, ec::FACES> faces{};
};

static void draw(lv_event_t *e) {
  auto *canvas = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  rt::CardScope look(canvas);  // drawn by LVGL, in its card's look (docs/THEME.md "A card's look")
  View *view = view_of(canvas);
  if (!view) return;
  auto *layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(canvas, &a);
  const lv_area_t clip = layer->_clip_area;
  for (auto &t : view->plan.scene.texts) {
    const lv_font_t *font = view->faces[t.face];
    if (!font) continue;
    const int h = lv_font_get_line_height(font);
    const int x1 = a.x1 + t.x, y1 = a.y1 + t.y;
    if (t.w <= 0 || !meets(clip, x1, y1, x1 + t.w - 1, y1 + h - 1)) continue;
    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.font = font; dsc.color = words(t.paint); dsc.text = t.s.c_str();
    dsc.align = t.centre ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT;
    lv_area_t box{x1, y1, x1 + t.w - 1, y1 + h - 1};
    draw_text::label(layer, dsc, box);
  }
}

void release(Widgets &w) {
  delete w.energy;
  w.energy = nullptr;
}

void render(Widgets &w, const Tile &t, int width, int height) {
  rt::begin_extra(w, "energy", width, height);
  if (!w.energy) w.energy = new View();
  View &view = *w.energy;
  auto *&canvas = w.parts[0];
  if (!canvas) {
    canvas = lv_obj_create(w.extra);
    lv_obj_remove_style_all(canvas);
    lv_obj_remove_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(canvas, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(canvas, draw, LV_EVENT_DRAW_MAIN, nullptr);
  }
  lv_obj_set_pos(canvas, 0, 0);
  lv_obj_set_size(canvas, width, height);
  view.faces = {rt::watch_value_font, rt::watch_font, rt::control_font, rt::small_font, rt::tile_icon_font(), rt::mini_icon_font, rt::watch_icon_font};
  ec::Measure m;
  for (int f = 0; f < ec::FACES; ++f) m.line[f] = view.faces[f] ? lv_font_get_line_height(view.faces[f]) : 0;
  const auto faces = view.faces;
  m.width = [faces](ec::Face f, const std::string &s) { return faces[f] ? rt::text_width(s, faces[f]) : 1 << 20; };
  ec::Words words;
  words.solar = rt::tr(rt::txt::energy_solar); words.grid = rt::tr(rt::txt::energy_grid); words.battery = rt::tr(rt::txt::energy_battery);
  words.home = rt::tr(rt::txt::energy_home); words.other = rt::tr(rt::txt::energy_other);
  words.untracked = rt::tr(rt::txt::energy_untracked);
  words.decimal = screen_text::decimal_mark(); words.percent = screen_text::percent_sign();
  if (t.extra().energy && !t.extra().energy->home_name.empty()) words.home = t.extra().energy->home_name;
  view.data = t.extra().energy;
  // A row's sensor open over the card follows the card's moment.
  Sensor sensor;
  if (rt::detail_index == rt::SENSOR_DETAIL && view.data && reading(*view.data, rt::detail_sensor.entity, sensor))
    rt::sensor_detail_update(sensor.entity, sensor.state);
  view.plan = energy_rows::Plan{};
  if (view.data && view.data->any()) view.plan = energy_rows::plan(*view.data, m, width, height, words);
  else if (view.data)
    // Home Assistant knows no power sensor in its Energy settings: say where to add them, as it hides its own view.
    view.plan.scene.texts.push_back({rt::tr(rt::txt::energy_no_power), ec::SMALL, 0, std::max(0, height / 2 - m.line[ec::SMALL]), width, true, ec::Paint::MUTED});
  lv_obj_invalidate(canvas);
}

bool part_at(const Widgets &w, const lv_point_t &point, lv_area_t &area) {
  View *view = w.energy;
  auto *canvas = w.parts[0];
  if (!view || !canvas) return false;
  lv_area_t a;
  lv_obj_get_coords(canvas, &a);
  const energy_rows::Row *row = energy_rows::hit(view->plan, point.y - a.y1, ui::touch_min());
  Sensor sensor;
  if (!row || !view->data || !reading(*view->data, row->entity, sensor)) return false;
  area = {a.x1, a.y1 + row->y, a.x2, a.y1 + row->y + row->h - 1};
  return true;
}
bool tap(Widgets &w, const Tile &t, const lv_point_t &point) {
  (void) t;
  View *view = w.energy;
  auto *canvas = w.parts[0];
  if (!view || !canvas) return false;
  lv_area_t a;
  lv_obj_get_coords(canvas, &a);
  const energy_rows::Row *row = energy_rows::hit(view->plan, point.y - a.y1, ui::touch_min());
  Sensor sensor;
  if (!row || !view->data || !reading(*view->data, row->entity, sensor)) return false;
  rt::open_sensor_detail(sensor.entity, sensor.name, sensor.state, sensor.unit);
  return true;
}
#endif
}  // namespace energy_view
