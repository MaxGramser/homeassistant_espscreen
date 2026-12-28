// The energy card on the glass (firmware 0.47.0). It paints the flow of energy_flow.h: the scene
// energy_card.h builds in one object's draw event, with its dots on a timer of their own.
//
// Compiled on its own, as page_receiver.cpp is: every header of this component lands in main.cpp, and on Xtensa the
// literal pool of one object file must stay within reach of all of its code (page_receiver.cpp says how that broke).
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#include "esphome/core/log.h"
#include "runtime_tiles.h"
#include "draw_text.h"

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
    case ec::Paint::INK:
    default: return theme::INK;
  }
}

static lv_color_t paint(ec::Paint p) { return theme::color(role(p)); }
// The same for a glyph or words, which are ink on a glass of ink: a circle's ring may be a tone, its number may not.
static lv_color_t words(ec::Paint p) { return lv_color_hex(theme::mark(theme::hex(role(p)))); }

static bool meets(const lv_area_t &clip, int x1, int y1, int x2, int y2) {
  return x1 <= clip.x2 && x2 >= clip.x1 && y1 <= clip.y2 && y2 >= clip.y1;
}

struct View;
static View *view_of(lv_obj_t *canvas) { return rt::state_under<View>(canvas, rt::Drawn::ENERGY); }

// The sensor behind a circle as the card a tap opens shows it: Home Assistant's own state and unit, and the circle's
// word (a source) or the device's name for a heading. False when the card has no such sensor.
struct Sensor {
  std::string entity, name, state, unit;
};

static bool reading(const ec::Data &data, const std::string &entity, Sensor &out) {
  if (entity.empty()) return false;
  const ec::Reading *found = nullptr;
  for (auto &r : data.readings)
    if (r.entity == entity) found = &r;
  if (!found) return false;
  out.entity = entity;
  out.state = found->state;
  out.unit = found->unit;
  out.name = entity == data.solar_entity     ? rt::tr(rt::txt::energy_solar)
             : entity == data.grid_entity    ? rt::tr(rt::txt::energy_grid)
             : entity == data.battery_entity ? rt::tr(rt::txt::energy_battery)
                                             : entity;
  for (auto &d : data.devices)
    if (d.entity == entity) out.name = d.name;
  return true;
}

#define ENERGY_VIEW_PARTS
#include "energy_flow.h"
#undef ENERGY_VIEW_PARTS
}  // namespace energy_view
