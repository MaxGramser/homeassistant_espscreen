// The tile pages' top bar: what its items read, and what a tap on each opens.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: where an item stands (page_header.h, header_bar.h).
// What proves it: tests/test_header_bar.py, tests/test_header_bar.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// The page owns the header data; this adapter resolves navigation and settings.
inline const void *header_home_mark = nullptr;  // the Tessera mark of the home key, an lv_image_dsc_t
inline const lv_font_t *header_back_font = nullptr;
inline const lv_font_t *header_status_font = nullptr;  // the Wi-Fi item's bars (firmware 0.38.0)
SD_GLOBAL std::function<void()> back_home;
// The home key held for half a second (firmware 0.64.0+): the screensaver at once, the way the standby time running
// out brings it. True when the screen went to standby; core.yaml supplies it.
SD_GLOBAL std::function<bool()> hold_home;
// Standby by hand from a button tile (docs/BUTTON.md), as Home Assistant's Sleep: set by packages/core.yaml.
SD_GLOBAL std::function<void()> standby_now;
// A button's press of the screen's own (button_press::Local): back, home (the one way home, which closes everything),
// standby, the settings page.
inline void button_local(uint8_t local) {
  switch (local) {
    case button_press::BACK: go_back(); break;
    case button_press::HOME:
      if (back_home) back_home();
      break;
    case button_press::STANDBY:
      if (standby_now) standby_now();
      break;
    case button_press::SETTINGS: settings_screen::open(0); break;
    default: break;
  }
}

// The battery the top bar can show (firmware 0.41.0, docs/BATTERY.md): the first of the screen's sensors in Home
// Assistant's `battery` device class (percent), and the first binary sensor in its `battery_charging` class. Whatever
// the board measures them with, a fuel gauge, a power chip, a voltage on a pin and a formula or the Tab5's INA226, the
// firmware reads them itself, so the item stays right while Home Assistant is away. Found once at boot
// (packages/core.yaml); a screen without such a sensor has no battery, says none in its hello, and ESP Screens offers
// no item for it.
#ifndef ESP_SCREEN_HOST
inline bool has_device_class(const esphome::EntityBase *entity, const char *wanted) {
  std::array<char, esphome::MAX_DEVICE_CLASS_LENGTH> buffer{};
  const char *name = entity->get_device_class_to(buffer);
  return name != nullptr && std::strcmp(name, wanted) == 0;
}
#endif
inline void find_battery() {
#ifndef ESP_SCREEN_HOST
#ifdef USE_SENSOR
  for (auto *sensor : esphome::App.get_sensors()) {
    if (!has_device_class(sensor, "battery")) continue;
    battery_status::level = [sensor]() { return sensor->state; };
    ESP_LOGI("battery", "Top bar battery: %s", sensor->get_name().c_str());
    break;
  }
#endif
#ifdef USE_BINARY_SENSOR
  if (battery_status::level) {
    for (auto *binary : esphome::App.get_binary_sensors()) {
      if (!has_device_class(binary, "battery_charging")) continue;
      battery_status::charging = [binary]() { return binary->has_state() ? (binary->state ? 1 : 0) : -1; };
      break;
    }
  }
#endif
#endif
}

// What the screen's own top bar items read (firmware 0.38.0): its network and whether Home Assistant and Tessera are
// there, and its battery (firmware 0.41.0).
inline header_bar::Device header_device() {
  const auto link = wifi_status::link();
  return {link.connected, link.rssi, ha_connected() && feed_alive(), battery_status::read(), link.cable};
}

inline const header_bar::Bar *shown_bar() {
  const int index = shown_page ? *shown_page : 0;
  return model.configured && index >= 0 && static_cast<size_t>(index) < model.page_data.records.size() &&
                 !lock_view::page_closed(index)
             ? &model.page_data.records[index].bar
             : nullptr;
}

inline page_header::Renderer header_renderer;
inline bool header_other_look = false;  // the bar stands on a console in the other look (section_layout.h)
inline void draw_header(bool live) {
  const int index = shown_page ? *shown_page : 0;
  const auto *record = model.configured && index >= 0 && static_cast<size_t>(index) < model.page_data.records.size()
                           ? &model.page_data.records[index]
                           : nullptr;
  // While the page asks its code its bar says nothing of the house, and while the whole screen is locked a small lock
  // stands beside the time.
  header_bar::Bar own;
  const bool closed = record && lock_view::page_closed(index), locked = record && lock_view::screen_closed();
  if (closed || locked) own = record->bar;
  if (closed) header_bar::own_only(own);
  if (locked) header_bar::add_lock(own);
  using page_header::Leading;
  const auto leading = !record                                                ? Leading::none
                       : header_back()                                        ? Leading::back
                       : record->home_control && settings_screen::home_button ? Leading::home
                                                                              : Leading::none;
  page_header::View view{record && !closed && !locked ? record->bar : own,
                         header_name,
                         now_time ? now_time() : esphome::ESPTime{},
                         now_epoch(),
                         leading,
                         live,
                         screen_settings::current.clock_24h != 0,
                         header_device()};
  theme::LookScope look(header_other_look);
  header_renderer.draw({room_label, time_label, tile_grid, settings_screen::hold_area, header_text_font,
                        header_icon_font, header_home_mark, header_back_font, header_status_font},
                       view, []() {
                         // The leading key keeps its existing place in the shared action guard.
                         if (!allowed(esphome::millis(), 14, "header navigation")) return;
                         if (header_back()) go_back();
                         else if (back_home) back_home();
                       });
}

// A tap on the Wi-Fi item or the link mark opens "This screen" (firmware 0.38.0), the network and links in words.
SD_GLOBAL std::function<void()> open_this_screen;
inline void render_header() {
  if (!enabled) return;
  // Only the home key: Back held is still Back.
  header_renderer.on_leading_hold([]() { return !header_back() && hold_home && hold_home(); });
  header_renderer.on_status([]() {
    if (!allowed(esphome::millis(), 14, "header navigation")) return;
    if (open_this_screen) open_this_screen();
  });
  // An entity in the top bar (firmware 0.56.0+) opens its tile's card through hold_card, and does nothing else: a
  // switch there opens its card instead of switching. Its tile is one on a page or a tile of the top bar
  // (Tile::BAR_TILE), and an unavailable entity opens nothing, as its tile does.
  header_renderer.on_item([](size_t item) {
    const auto *bar = shown_bar();
#ifdef SD_MOD_DOORBELL
    // A missed ring (module doorbell) opens that ring's view again.
    if (bar && item < bar->count && bar->items[item].card == header_bar::DOORBELL_CARD) {
      if (allowed(esphome::millis(), 14, "header doorbell")) doorbell::reopen();
      return;
    }
#endif
    if (!bar || item >= bar->count || bar->items[item].card >= model.count || !fresh()) return;
    const auto &tile = model.tiles[bar->items[item].card];
    if (!tile.received || !tile.available() || !allowed(esphome::millis(), 14, "header item")) return;
    hold_card(bar->items[item].card);
  });
  draw_header(ha_connected() && feed_alive());
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
