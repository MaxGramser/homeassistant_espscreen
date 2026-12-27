// A thermostat's modes on a small card over the page, as spot_modes.h says. The card is one object painted in its draw
// event; what a key does is the thermostat card's own (optimistic_lvgl.h climate_power, climate_mode_wish).
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_SECTIONS
#include "runtime_tiles.h"
#include "meter_paint.h"
#include "screen_motion.h"
#include "spot_modes.h"

#include <algorithm>
#include <string>
#include <vector>

namespace spot_modes {
namespace rt = runtime_tiles;

struct Key {
  std::string mode;  // "off" is the power key
  ui::Rect at;       // on the card
};

static lv_obj_t *over = nullptr, *card = nullptr;
static size_t tile = 0;
static std::string entity;
static std::vector<Key> keys;
static int disc = 0;
static lv_timer_t *rest = nullptr;
constexpr uint32_t REST_MS = 12000;  // nobody chose: the page comes back

bool visible() { return over != nullptr; }

void close() {
  if (!over) return;
  if (rest) lv_timer_delete(rest);
  rest = nullptr;
  screen_motion::hide(over, card);
  lv_obj_delete_async(over);  // also from its own tap
  over = card = nullptr;
  keys.clear();
}

static const rt::Tile *shown() {
  return tile < rt::model.count && rt::model.tiles[tile].entity == entity ? &rt::model.tiles[tile] : nullptr;
}

static bool current(const rt::Tile &t, const std::string &mode) {
  return mode == "off" ? tile_controls::climate_off(t)
                       : !tile_controls::climate_off(t) && tile_controls::current_mode(t) == mode;
}

static void draw(lv_event_t *e) {
  const rt::Tile *t = shown();
  if (!t) return;
  auto *layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(card, &a);
  for (const auto &k : keys) {
    const bool on = current(*t, k.mode), off = k.mode == "off";
    const uint32_t colour =
        off ? theme::hex(theme::OFF) : theme::foreground(tile_controls::thermostat_mode_color(*t, k.mode));
    const int cx = k.at.x + k.at.w / 2;
    meter_paint::rect(layer, a.x1 + cx - disc / 2, a.y1 + k.at.y, disc, disc, on ? colour : theme::hex(theme::KEY),
                      LV_RADIUS_CIRCLE);
    const lv_font_t *icons = rt::tile_icon_font(), *words = rt::small_font;
    meter_card::Text m;
    m.s = off ? tile_controls::glyph::POWER : tile_controls::thermostat_mode_icon(*t, k.mode);
    m.x = cx - disc / 2;
    m.y = k.at.y + (disc - lv_font_get_line_height(icons)) / 2;
    m.w = disc;
    m.align = meter_card::CENTRE;
    meter_paint::words(layer, m, icons,
                       on    ? theme::hex(theme::ON_ACCENT)
                       : off ? theme::hex(theme::INK)
                             : colour,
                       a.x1, a.y1);
    using namespace rt;
    m.s = off ? std::string(tr(txt::ha_off)) : tile_controls::thermostat_mode_text(*t, k.mode);
    m.x = k.at.x;
    m.y = k.at.y + disc + ui::px(6);
    m.w = k.at.w;
    meter_paint::words(layer, m, words, on ? theme::hex(theme::INK) : theme::hex(theme::MUTED), a.x1, a.y1);
  }
}

static void tapped(lv_event_t *e) {
  auto *input = lv_indev_active();
  if (!input) return;
  lv_point_t p;
  lv_indev_get_point(input, &p);
  lv_area_t a;
  lv_obj_get_coords(card, &a);
  if (shown() && rt::fresh())
    for (const auto &k : keys) {
      if (p.x < a.x1 + k.at.x || p.x >= a.x1 + k.at.right() || p.y < a.y1 + k.at.y || p.y >= a.y1 + k.at.bottom())
        continue;
      auto &t = rt::model.tiles[tile];
      const std::string mode = k.mode;
      const size_t index = tile;
      close();
      if (!t.available() || current(t, mode) || !rt::allowed_wish(esphome::millis(), 760 + unsigned(index), "mode"))
        return;
      if (mode == "off") rt::climate_power(t);
      else rt::climate_mode_wish(t, mode);
      rt::refresh_tile(index, redraw_log::TileWhy::finger);
      return;
    }
  close();  // beside the keys: nothing chosen
}

bool open(size_t index, int x, int y) {
  close();
  if (index >= rt::model.count || !rt::tile_grid) return false;
  const auto &t = rt::model.tiles[index];
  std::vector<std::string> modes;
  // Off stands first and only where the device can be turned off.
  using P = tile_controls::ClimatePower;
  const P power = tile_controls::climate_power(t);
  if (tile_controls::climate_off(t) || power == P::TURN_OFF || power == P::MODE_OFF) modes.push_back("off");
  for (const auto &mode : tile_controls::climate_modes(t)) modes.push_back(mode);
  if (modes.size() < 2) return false;
  tile = index;
  entity = t.entity;
  auto *parent = lv_obj_get_parent(rt::tile_grid);
  const int W = lv_obj_get_width(parent), H = lv_obj_get_height(parent), edge = ui::px(12), pad = ui::px(18);
  // A key a finger hits without looking, its word under it; as wide as the longest word, as many rows as that takes.
  disc = std::max(ui::mm(11), ui::px(48));
  int word = 0;
  {
    using namespace rt;
    for (const auto &mode : modes)
      word = std::max(
          word, text_width(mode == "off" ? std::string(tr(txt::ha_off)) : tile_controls::thermostat_mode_text(t, mode),
                           small_font));
  }
  const int n = int(modes.size()), room = W - 2 * edge - 2 * pad;
  const int cell = std::min(std::max(disc, word) + ui::px(16), room);
  const int most = std::max(1, room / cell);
  const int rows = (n + most - 1) / most, across = (n + rows - 1) / rows;
  const int tall = disc + ui::px(6) + lv_font_get_line_height(rt::small_font), step = tall + ui::px(16);
  const int w = across * cell + 2 * pad, h = rows * step - ui::px(16) + 2 * pad;
  for (int i = 0; i < n; ++i) {
    const int row = i / across, in_row = std::min(across, n - row * across);
    keys.push_back(
        {modes[i], {pad + (across - in_row) * cell / 2 + (i % across) * cell, pad + row * step, cell, tall}});
  }
  over = kit::box(parent, {{0, 0, W, H}, theme::SCRIM});
  lv_obj_add_flag(over, LV_OBJ_FLAG_FLOATING);
  lv_obj_add_flag(over, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_style_bg_opa(over, LV_OPA_40, 0);
  card = kit::card(over,
                   {std::clamp(x - w / 2, edge, std::max(edge, W - edge - w)),
                    std::clamp(y, edge, std::max(edge, H - edge - h)), w, h},
                   ui::px(28));
  lv_obj_add_event_cb(card, draw, LV_EVENT_DRAW_MAIN_END, nullptr);
  lv_obj_remove_flag(card, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(over, LV_OBJ_FLAG_CLICKABLE);
  kit::taps(over, tapped);
  lv_obj_move_foreground(over);
  screen_motion::show(over, card);
  rest = lv_timer_create([](lv_timer_t *) { close(); }, REST_MS, nullptr);
  return true;
}

void follow(size_t index) {
  if (!over || index != tile) return;
  if (!shown()) close();
  else lv_obj_invalidate(card);
}
}  // namespace spot_modes
#endif
