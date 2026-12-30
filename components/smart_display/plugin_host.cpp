// The plugin API's core side (plugin_api.h, plugin_host.h, docs/PLUGINS.md). Apart from main.cpp, as energy_view.cpp
// and page_receiver.cpp are: main.cpp's literal pool is close to the S3's l32r range.
// USE_TESSERA_PLUGINS: set by smart_display.register_plugin() when the build has a plugin. Without one this file holds
// only the stubs at its end, and leaves runtime_tiles.h out: every file that includes it pays for its globals'
// start-up.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#ifndef ESP_SCREEN_HOST       // the WASM preview has no ESPHome defines (and no plugins)
#include "esphome/core/defines.h"
#endif
#ifdef USE_TESSERA_PLUGINS
#include "esphome/core/application.h"
#include "runtime_tiles.h"
#include "plugin_dress.h"
#include "plugin_host.h"
#include "plugin_api.h"
#include "touch_feedback_lvgl.h"
#include "plugin_action.h"
#include "capture_dot.h"
#include "camera_turn.h"
#include "glass.h"
#include "screen_motion.h"
#include "pressure.h"
#include "room_light.h"
#include "screen_standby.h"
#include "live_view.h"
#include "volume_lift.h"
#include "rolling_line.h"
#include "dissolve.h"
#include "sd_files.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>
#ifdef USE_CAMERA
#include "esphome/components/camera/camera.h"
#endif

// The documents the host parses a plugin tile's options and data into, and builds a question in: PSRAM first, as the
// texts they come from (roomy.h).
namespace {
struct RoomyJson : ArduinoJson::Allocator {
  void *allocate(size_t size) override { return roomy::allocate(size); }
  void deallocate(void *pointer) override { roomy::release(pointer); }
  void *reallocate(void *pointer, size_t size) override { return roomy::reallocate(pointer, size); }
};

RoomyJson json_memory;
}  // namespace

namespace rt = runtime_tiles;
namespace plugin_host {
extern tessera::Point tapped;
// A plugin's popup (0.18), further down.
bool popup_show(const tessera::Plugin *plugin, std::function<tessera::Popup *()> make, tessera::PopupWidth width,
                const std::string &key = {});
void popup_close(const tessera::Plugin *plugin);
bool popup_of(const tessera::Plugin *plugin);
void set_bar_key(int place, uint32_t icon, tessera::Tone tone);
}  // namespace plugin_host

// ---- The screen's own camera in use (capture_dot.h): the dot the core shows, and what it hears of the camera ----
namespace plugin_host {
void camera_dot_update(uint32_t now) { capture_dot::update(now); }
#ifdef USE_CAMERA
void watch_camera(esphome::camera::Camera *camera) { capture_dot::watch(camera); }
#endif
}  // namespace plugin_host
// ---- The register (plugin_api.h) ----
namespace tessera {

std::vector<Plugin *> &plugins() {
  static std::vector<Plugin *> list;
  return list;
}

std::vector<TileType> &tile_types() {
  static std::vector<TileType> list;
  return list;
}

const TileType *tile_type(const std::string &key) {
  for (const auto &type : tile_types())
    if (type.key == key) return &type;
  return nullptr;
}

std::vector<CardType> &card_types() {
  static std::vector<CardType> list;
  return list;
}

std::vector<TapAction> &tap_actions() {
  static std::vector<TapAction> list;
  return list;
}

std::vector<BarItemType> &bar_items() {
  static std::vector<BarItemType> list;
  return list;
}

std::vector<SaverType> &saver_types() {
  static std::vector<SaverType> list;
  return list;
}

Plugin::Plugin() { plugins().push_back(this); }

void Plugin::add_saver(const char *id, SaverStep step, std::function<Saver *()> make) {
  std::string key = std::string("plugin:") + plugin_id() + "." + id;
  for (auto &type : saver_types())
    if (type.key == key) {
      type.step = step;
      type.make = std::move(make);
      return;
    }
  saver_types().push_back({this, id, std::move(key), step, std::move(make)});
}

void Plugin::add_bar_item(const char *id, std::function<BarItem()> read) {
  std::string key = std::string("plugin:") + plugin_id() + "." + id;
  for (auto &item : bar_items())
    if (item.key == key) {
      item.read = std::move(read);
      return;
    }
  bar_items().push_back({this, id, std::move(key), std::move(read)});
}

void Plugin::add_card(const char *id, std::function<Card *()> make, bool wide) {
  std::string key = std::string("plugin:") + plugin_id() + "." + id;
  for (auto &type : card_types())
    if (type.key == key) {
      type.make = std::move(make);
      type.wide = wide;
      return;
    }
  card_types().push_back({this, id, std::move(key), wide, std::move(make)});
}

void Plugin::add_tap_action(const char *id, std::function<void(const TapContext &)> run) {
  std::string key = std::string("plugin:") + plugin_id() + "." + id;
  for (auto &action : tap_actions())
    if (action.key == key) {
      action.run = std::move(run);
      return;
    }
  tap_actions().push_back({this, id, std::move(key), std::move(run)});
}

void Plugin::add_tile(const char *id, std::function<Tile *()> make) {
  std::string key = std::string("plugin:") + plugin_id() + "." + id;
  for (auto &type : tile_types())
    if (type.key == key) {
      type.make = std::move(make);
      return;
    }
  tile_types().push_back({this, id, std::move(key), std::move(make)});
}

const char *Plugin::text(const char *key) const {
  for (const auto &pair : texts_)
    if (strcmp(pair.first, key) == 0) return pair.second;
  return "";
}

uint16_t Plugin::memory(const std::string &tile) const {
  for (const auto &pair : memory_)
    if (tile == pair.first) return pair.second;
  return 1024;
}

SettingsPage &SettingsPage::toggle(const char *label, std::function<bool()> read, std::function<void(bool)> write) {
  Item item{Item::TOGGLE};
  item.label = label ? label : "";
  item.read = [read]() { return read && read() ? 1 : 0; };
  item.write = [write](int on) {
    if (write) write(on != 0);
  };
  items.push_back(std::move(item));
  return *this;
}

SettingsPage &SettingsPage::number(const char *label, int low, int high, int step, const char *unit,
                                   std::function<int()> read, std::function<void(int)> write) {
  Item item{Item::NUMBER};
  item.label = label ? label : "";
  item.low = low;
  item.high = high;
  item.step = step > 0 ? step : 1;
  item.unit = unit ? unit : "";
  item.read = std::move(read);
  item.write = std::move(write);
  items.push_back(std::move(item));
  return *this;
}

SettingsPage &SettingsPage::choice(const char *label, std::vector<std::string> options, std::function<int()> read,
                                   std::function<void(int)> write) {
  Item item{Item::CHOICE};
  item.label = label ? label : "";
  item.options = std::move(options);
  item.read = std::move(read);
  item.write = std::move(write);
  items.push_back(std::move(item));
  return *this;
}

SettingsPage &SettingsPage::action(const char *label, const char *icon, std::function<void()> run, const char *confirm,
                                   std::function<std::string()> text) {
  Item item{Item::ACTION};
  item.label = label ? label : "";
  item.icon = icon ? icon : "";
  item.confirm = confirm ? confirm : "";
  item.run = std::move(run);
  item.text = std::move(text);
  items.push_back(std::move(item));
  return *this;
}

SettingsPage &SettingsPage::active(std::function<bool()> running) {
  if (!items.empty() && items.back().kind == Item::ACTION) items.back().active = std::move(running);
  return *this;
}

SettingsPage &SettingsPage::info(const char *label, std::function<std::string()> text) {
  Item item{Item::INFO};
  item.label = label ? label : "";
  item.text = std::move(text);
  items.push_back(std::move(item));
  return *this;
}

SettingsPage &SettingsPage::card(const char *label, const char *icon, const char *card) {
  Item item{Item::CARD};
  item.label = label ? label : "";
  item.icon = icon ? icon : "";
  item.card = card ? card : "";
  items.push_back(std::move(item));
  return *this;
}

SettingsPage &SettingsPage::group(const char *title) {
  Item item{Item::GROUP};
  item.label = title ? title : "";
  items.push_back(std::move(item));
  return *this;
}

uint32_t epoch() { return rt::now_epoch(); }

LocalTime local_time(uint32_t when) {
  const esphome::ESPTime t = esphome::ESPTime::from_epoch_local(when);
  return {t.year, t.month, t.day_of_month, t.hour, t.minute, t.second, t.day_of_week};
}

std::string clock_text(uint32_t when) {
  if (!when) return "";
  const esphome::ESPTime moment = esphome::ESPTime::from_epoch_local(when);
  return screen_text::clock_text(rt::hhmm(moment), screen_settings::current.clock_24h != 0);
}

std::string format(const char *text, long n) {
  std::string all = text ? text : "", form = all;
  if (all.find('|') != std::string::npos) {
    int wanted = screen_text::plural_index(static_cast<int>(n));
    size_t start = 0;
    for (int i = 0; i < wanted; ++i) {
      size_t bar = all.find('|', start);
      if (bar == std::string::npos) break;
      start = bar + 1;
    }
    size_t end = all.find('|', start);
    form = all.substr(start, end == std::string::npos ? std::string::npos : end - start);
    size_t first = form.find_first_not_of(' '), last = form.find_last_not_of(' ');
    form = first == std::string::npos ? std::string() : form.substr(first, last - first + 1);
  }
  return screen_text::fill(form, "n", std::to_string(n));
}

// Days since 1970 of a civil date (Howard Hinnant's days_from_civil), so two local dates subtract to whole days.
static int32_t civil_days(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int32_t>(doe) - 719468;
}

static int32_t local_day(uint32_t epoch) {
  const esphome::ESPTime t = esphome::ESPTime::from_epoch_local(epoch);
  return civil_days(t.year, t.month, t.day_of_month);
}

int32_t days_from_today(uint32_t when) {
  const uint32_t now = rt::now_epoch();
  if (!now || !when) return INT32_MIN;
  return local_day(when) - local_day(now);
}

std::string date_text(uint32_t when) {
  if (!when) return "";
  const esphome::ESPTime t = esphome::ESPTime::from_epoch_local(when);
  return header_bar::date_text(t.day_of_week, t.day_of_month, t.month);
}

std::string days_text(int32_t days) {
  if (days == 1) return screen_text::tr(screen_text::txt::time_tomorrow);
  if (days > 1) return screen_text::plural(screen_text::txt::time_in_days, days);
  return "";
}

std::string fill(const char *text, const char *name, const std::string &value) {
  return screen_text::fill(std::string(text ? text : ""), name, value);
}

// An action, with no fields or fields of any JSON type: each field as plugin_action.h writes it for Home Assistant,
// through the screen's own route as a tap's action goes (the screen must be allowed to perform actions).
bool action(const char *service, const std::string &entity, JsonVariantConst fields) {
  static const char *const TAG = "plugin_action";
  if (!service || !plugin_action::service_name(service) || (!fields.isNull() && !fields.is<JsonObjectConst>())) {
    ESP_LOGW(TAG, "Not sent: %s needs a service as domain.action and its fields as an object", service ? service : "");
    return false;
  }
  if (!entity.empty() && (!rt::entity_id(entity) || rt::domain_of(entity) == rt::Domain::SCREEN)) return false;
  std::vector<plugin_action::Field> list;
  for (JsonPairConst pair : fields.as<JsonObjectConst>()) {
    plugin_action::Field field{pair.key().c_str(), pair.value().is<const char *>(), ""};
    if (field.text) field.value = pair.value().as<const char *>();
    else serializeJson(pair.value(), field.value);
    list.push_back(std::move(field));
  }
  plugin_action::Encoded encoded;
  const char *why = "";
  if (!plugin_action::encode(entity, list, encoded, &why)) {
    ESP_LOGW(TAG, "Not sent: %s %s", service, why);
    return false;
  }
  if (!rt::fresh()) return false;
  esphome::api::HomeassistantActionRequest request;
  request.service = api_text::of(service);
  request.data.init(encoded.data.size());
  for (const auto &pair : encoded.data) {
    esphome::api::HomeassistantServiceMap entry;
    entry.key = api_text::of(pair.first);
    entry.value = api_text::of(pair.second);
    request.data.push_back(entry);
  }
  request.data_template.init(encoded.templates.size());
  for (const auto &pair : encoded.templates) {
    esphome::api::HomeassistantServiceMap entry;
    entry.key = api_text::of(pair.first);
    entry.value = api_text::of(pair.second);
    request.data_template.push_back(entry);
  }
  // With an entity its tiles wait for the answer as for a tap; without one (the fields name their own target, or
  // there is none) nobody waits.
  if (entity.empty()) esphome::api::global_api_server->send_homeassistant_action(request);
  else rt::send_action(request, entity, true);
  ESP_LOGI(TAG, "Sent service=%s entity=%s (%u values)", service, entity.c_str(),
           (unsigned) (encoded.data.size() + encoded.templates.size()));
  return true;
}

// A finger's wish (0.14, 0.31): the screensaver's player has its own (rt::saver_wish); any other goes through the one
// wish of the screen (rt::wish_entity), so every tile, card and popup that shows the entity has the value at once, a
// plugin's through its data. Where nothing on the screen knows the value now, there is nothing to show or put back: the
// action goes out alone.
bool wish(const std::string &entity, Wish field, const std::string &value) {
  using F = optimistic::Field;
  if (!rt::entity_id(entity) || rt::domain_of(entity) == rt::Domain::SCREEN || !rt::fresh()) return false;
  F f = F::ON_OFF;
  switch (field) {
    case Wish::PLAYING: f = F::PLAYING; break;
    case Wish::MUTED: f = F::MUTED; break;
    case Wish::ON_OFF: f = F::ON_OFF; break;
    case Wish::SHUFFLE: f = F::SHUFFLE; break;
    case Wish::REPEAT: f = F::REPEAT; break;
    case Wish::VOLUME: f = F::VOLUME; break;
    case Wish::OPTION: f = F::OPTION; break;
    case Wish::NUMBER: f = F::NUMBER; break;
    case Wish::TEMPERATURE: f = F::TEMPERATURE; break;
    case Wish::HVAC_MODE: f = F::HVAC_MODE; break;
    case Wish::FAN_MODE: f = F::FAN_MODE; break;
    case Wish::SWING_MODE: f = F::SWING_MODE; break;
    case Wish::HUMIDIFIER_MODE: f = F::HUMIDIFIER_MODE; break;
  }
  plugin_wish::Call c;
  if (!plugin_wish::call(f, entity.substr(0, entity.find('.')), value, c)) return false;
  if ((f == F::PLAYING || f == F::MUTED) && rt::saver_now.kind == "media" && rt::saver_now.entity == entity)
    return rt::saver_wish(f, c.value, c.service.c_str(), c.key.c_str(), c.data.c_str());
  // What the screen shows now: a tile of the entity, else a plugin's tile that hears of it.
  std::string shown, target;
  bool known = false;
  for (size_t i = 0; i < rt::model.count && !known; ++i) {
    const auto &t = rt::model.tiles[i];
    if (t.entity != entity) continue;
    shown = rt::wish_read(t, f);
    known = !shown.empty() && (f != F::ON_OFF || shown == "on" || shown == "off");
    if (f != F::ON_OFF && known) target = rt::media_entity(t);
  }
  for (size_t i = 0; i < rt::model.count && !known; ++i)
    if (rt::model.tiles[i].is_plugin()) known = plugin_host::wish_read(rt::model.tiles[i], entity, f, shown);
  if (!known) {
    rt::action(c.service, entity, c.key, c.data);
    return true;
  }
  // A thermostat's line under its mode would still say what the mode before it did (climate_mode_wish).
  if (f == F::HVAC_MODE)
    for (size_t i = 0; i < rt::model.count; ++i)
      if (rt::model.tiles[i].entity == entity)
        if (auto *x = rt::model.tiles[i].extra_ptr()) {
          x->hvac_action.clear();
          x->state_word.clear();
        }
  return rt::wish_entity(entity, f, shown, c.value, c.service, c.key, c.data, target, "", false, "", "",
                         plugin_wish::step(f) ? plugin_wish::STEP_QUIET : 0);
}

bool open_card(const char *plugin_id, const char *card, const std::string &entity, int tile, const std::string &title) {
  return plugin_host::open_card(std::string("plugin:") + (plugin_id ? plugin_id : "") + "." + (card ? card : ""),
                                entity, tile, title);
}

void close_card() { plugin_host::close_card(); }
void set_bar_key(int place, uint32_t icon, Tone tone) { plugin_host::set_bar_key(place, icon, tone); }
bool open_camera(const std::string &entity, const std::string &name) {
  if (!rt::camera_supported() || !rt::valid_entity(entity) || rt::domain_of(entity) != rt::Domain::CAMERA) return false;
  rt::camera_open(entity, name.empty() ? entity : name);
  return true;
}

bool show_popup(const Plugin *plugin, std::function<Popup *()> make, PopupWidth width) {
  return plugin_host::popup_show(plugin, std::move(make), width);
}

bool show_popup(const Plugin *plugin, const char *popup, std::function<Popup *()> make, PopupWidth width) {
  const std::string key =
      plugin && popup && *popup ? std::string("plugin:") + plugin->plugin_id() + "." + popup : std::string();
  return plugin_host::popup_show(plugin, std::move(make), width, key);
}

void close_popup(const Plugin *plugin) { plugin_host::popup_close(plugin); }
bool popup_shown(const Plugin *plugin) { return plugin_host::popup_of(plugin); }

Point tap_point() { return plugin_host::tapped; }

Point drift(uint32_t) { return {0, 0}; }  // a saver stands still (plugin_api.h)

uint32_t send(const Plugin *plugin, JsonObjectConst request) {
  static uint32_t next = 0;
  if (!plugin || rt::inbox.empty() || !esphome::api::global_api_server) return 0;
  JsonDocument doc(&json_memory);
  doc.set(request);
  const uint32_t number = ++next;
  doc["re"] = number;
  std::string body;
  serializeJson(doc, body);
  if (body.size() > 512) return 0;
  esphome::api::HomeassistantActionRequest action;
  action.service = api_text::of("esphome.screen_plugin");
  action.is_event = true;
  const std::string session = rt::protocol_key(rt::transfer.lease);
  const std::string keys[] = {"inbox", "plugin", "session", "rev", "body"};
  const std::string values[] = {rt::inbox, plugin->plugin_id(), session, rt::layout_rev, body};
  action.data.init(5);
  for (int i = 0; i < 5; ++i) {
    esphome::api::HomeassistantServiceMap entry;
    entry.key = api_text::of(keys[i]);
    entry.value = api_text::of(values[i]);
    action.data.push_back(entry);
  }
  esphome::api::global_api_server->send_homeassistant_action(action);
  return number;
}

bool emit(const Plugin *plugin, const char *event, JsonObjectConst fields) {
  JsonDocument doc(&json_memory);
  doc["event"] = event;
  if (!fields.isNull()) doc["data"] = fields;
  return send(plugin, doc.as<JsonObjectConst>()) != 0;
}

// A tone as the screen's colours (plugin API 0.8): the accent of the look, Home Assistant's amber and red made readable
// in it; false for NORMAL, which keeps what the place has.
static bool tone_color(Tone tone, uint32_t &color) {
  switch (tone) {
    case Tone::ACCENT: color = theme::hex(theme::ACCENT); return true;
    case Tone::BUSY: color = theme::foreground(theme::ha::AMBER); return true;
    case Tone::ALERT: color = theme::foreground(theme::ha::RED); return true;
    case Tone::GOOD: color = theme::foreground(theme::ha::GREEN); return true;
    default: return false;
  }
}

void refresh() {
  bool marked = false;
  for (auto &w : rt::widgets)
    if (w.drawn == rt::Drawn::PLUGIN && w.index < rt::model.count) {
      rt::mark_tile(w.index, redraw_log::TileWhy::plugin);
      marked = true;
    }
  // No plugin tile on the glass (a plugin with only a top bar item or a popup, or its tiles on other pages): the top
  // bar alone. A render that has nothing marked draws everything (mark_all), which also puts every kept page behind,
  // and each of them was then freshened in turn.
  if (marked && rt::refresh) rt::refresh();
  else if (!marked) rt::refresh_header_only();
}

// The screen wakes as Home Assistant's Wake button does (0.16): packages/core.yaml points plugin_host::wake at the
// script every wake that is not a finger takes (wake_from), which logs who asked.
void wake(const Plugin *plugin) {
  if (plugin_host::wake) plugin_host::wake(std::string("plugin ") + (plugin ? plugin->plugin_id() : "?"), true);
}

// The light in the room as a plugin measures it (0.37): the levels are room_light.h's, the glass the standby's.
void backlight(const Plugin *plugin, int awake, int standby) {
  if (plugin && room_light::ask(awake, standby)) screen_standby::the().room_light_changed();
}

// A plugin that uses the screen's own camera on the screen itself says so (0.17), watched or for sensing alone (0.20):
// the core's dot shows while one does (capture_dot.h).
void capturing(const Plugin *plugin, Capture what, bool on) {
  if (!plugin) return;
  // Someone hears the microphone (0.23): the governor's rule, no dot (pressure.h, heard).
  if (what == Capture::SOUND) {
    runtime_tiles::governor.heard(on);
    return;
  }
  if (what != Capture::CAMERA && what != Capture::SENSING) return;
  capture_dot::capturing(plugin, what == Capture::SENSING, on);
}

uint8_t squeeze(Work work) { return pressure::level_of(static_cast<pressure::Work>(static_cast<uint8_t>(work))); }

namespace audio {
bool raise_volume(const Plugin *plugin, float volume) {
  return plugin && volume_lift::the().lift(reinterpret_cast<uintptr_t>(plugin), volume_lift::on_dac(volume));
}

void restore_volume(const Plugin *plugin) { volume_lift::the().drop(reinterpret_cast<uintptr_t>(plugin)); }
}  // namespace audio

void offer_own_frames() { live_view::own_offer(); }
bool own_tile_wants() { return live_view::own_wanted(); }
void own_frame(const OwnFrame &frame) {
  live_view::own_frame(frame.data, frame.width, frame.height, frame.format == FrameFormat::YUV420);
}

int camera_turn() {
#ifndef SCREEN_CAMERA_ORIENTATION
#define SCREEN_CAMERA_ORIENTATION 0
#endif
  return camera_turn::degrees(SCREEN_CAMERA_ORIENTATION, glass::turn(), rt::landscape_turn);
}

namespace ui {
// The screen's fixed fonts (docs/RESPONSIVE.md, "Fonts"), the ones packages/core.yaml hands runtime_tiles at boot: the
// same ids on every board, sized by its look. Nothing here depends on which tiles happen to stand on the glass.
const lv_font_t *font(Font f) {
  const lv_font_t *face = nullptr;
  switch (f) {
    case Font::VALUE: face = rt::watch_value_font; break;     // watch_value
    case Font::HEADLINE: face = rt::watch_font; break;        // headline
    case Font::TITLE: face = rt::label_font; break;           // label: a tile's name
    case Font::BODY_LARGE: face = rt::control_font; break;    // sublabel_big: the words on a key
    case Font::BODY: face = rt::small_font; break;            // sublabel: a tile's value, a card's second line
    case Font::ICON: face = rt::tile_icon_font(); break;      // materialdesign_icons
    case Font::ICON_SMALL: face = rt::mini_icon_font; break;  // materialdesign_icons_mini
    case Font::ICON_LARGE: face = rt::big_icon_font; break;   // materialdesign_icons_big
    case Font::DIGITS: face = rt::setpoint_font ? rt::setpoint_font : rt::watch_value_font; break;  // setpoint_digits
    case Font::DIGITS_CARD:
      // tile_digits, a place holder of 8 px on a board with 4 MB of flash
      face = rt::tile_font && rt::setpoint_font &&
                     lv_font_get_line_height(rt::tile_font) > lv_font_get_line_height(rt::setpoint_font)
                 ? rt::tile_font
                 : font(Font::DIGITS);
      break;
    case Font::DIGITS_LARGE: face = rt::display_font ? rt::display_font : rt::setpoint_font; break;  // display_digits
    case Font::DIGITS_PAGE:
      face = rt::bedside_digits();
      break;  // bedside_digits, or display_digits where it is a place holder
  }
  // Before boot handed them over (never on a screen: plugins are made after on_boot), the nearest that is there.
  if (!face) face = rt::small_font ? rt::small_font : rt::control_font ? rt::control_font : rt::detail_font;
  return face;
}

int text_width(const std::string &text, Font f) {
  const lv_font_t *face = font(f);
  return face ? rt::text_width(text, face) : 0;
}

bool covers(const std::string &text, Font f) {
  const lv_font_t *face = font(f);
  return face && rt::face_covers(face, text);
}

lv_obj_t *label(lv_obj_t *parent, Font f, theme::Role role) {
  theme::LookOf look(parent);  // a role in the look of the card it stands in, from a plugin's own moment too
  lv_obj_t *l = kit::words(parent, "", {.font = font(f), .ink = role});
  if (plugin_dress::on_instrument(parent)) rt::set_color(l, LV_STYLE_TEXT_COLOR, plugin_dress::worn(parent, role));
  plugin_dress::note(l, plugin_note::ROLE, static_cast<uint8_t>(role));
  return l;
}

void set_text(lv_obj_t *l, const std::string &text) {
  if (l) rt::label(l, text);
}

void set_font(lv_obj_t *l, Font f) {
  const lv_font_t *face = font(f);
  if (!face || !l) return;
  // A label one line of its old font high stays one line high in the new one; a height of the plugin's own stays.
  const lv_font_t *was = lv_obj_get_style_text_font(l, LV_PART_MAIN);
  const bool one_line = was && lv_obj_get_style_height(l, LV_PART_MAIN) == lv_font_get_line_height(was);
  rt::set_font(l, face);
  if (one_line && lv_obj_get_style_height(l, LV_PART_MAIN) != lv_font_get_line_height(face))
    lv_obj_set_height(l, lv_font_get_line_height(face));
}

// A plugin's line rolls as every line does (rolling_line.h): the core's own cards know their picture, a plugin lays out
// what it likes, so its soft ends stand on what LVGL draws under the line (rolling_line::drawn_under, the default).
void marquee(lv_obj_t *l, bool on) {
  if (l && lv_obj_check_type(l, &lv_label_class)) rolling_line::roll(l, rolling_line::Roll().when(on));
}

void set_color(lv_obj_t *l, theme::Role role) {
  if (!l) return;
  l = plugin_dress::words(l);
  theme::LookOf look(l);
  rt::set_color(l, LV_STYLE_TEXT_COLOR, plugin_dress::worn(l, role));
  if (lv_obj_check_type(l, &lv_label_class)) plugin_dress::note(l, plugin_note::ROLE, static_cast<uint8_t>(role));
}

// A tone's words on a dark ground: theme::foreground makes them for the card of the look, which may be white.
static uint32_t tone_on(Tone tone, uint32_t ground) {
  const Hue hue = tone == Tone::GOOD    ? Hue::GREEN
                  : tone == Tone::BUSY  ? Hue::ORANGE
                  : tone == Tone::ALERT ? Hue::RED
                                        : Hue::BLUE;
  return theme::hue_words(static_cast<size_t>(hue), ground);
}

void set_tone(lv_obj_t *l, Tone tone, theme::Role normal) {
  if (!l) return;
  l = plugin_dress::words(l);
  theme::LookOf look(l);
  uint32_t color = 0;
  if (!::tessera::tone_color(tone, color)) return set_color(l, normal);
  if (plugin_dress::on_instrument(l)) color = tone_on(tone, theme::hex(theme::INSTRUMENT));
  rt::set_color(l, LV_STYLE_TEXT_COLOR, lv_color_hex(color));
  if (lv_obj_check_type(l, &lv_label_class))
    plugin_dress::note(l, plugin_note::TONE + static_cast<uint8_t>(tone), static_cast<uint8_t>(normal));
}

lv_color_t tone_color(Tone tone, theme::Role normal) {
  uint32_t color = 0;
  return ::tessera::tone_color(tone, color) ? lv_color_hex(color) : theme::color(normal);
}

void set_fill(lv_obj_t *block, Tone tone, theme::Role normal) {
  theme::LookOf look(block);
  if (!block) return;
  uint32_t color = 0;
  rt::set_color(
      block, LV_STYLE_BG_COLOR,
      ::tessera::tone_color(tone, color) ? lv_color_hex(color) : plugin_dress::worn(lv_obj_get_parent(block), normal));
  if (!lv_obj_check_type(block, &lv_label_class))
    plugin_dress::note(block, plugin_note::TONE + static_cast<uint8_t>(tone), static_cast<uint8_t>(normal));
}

lv_obj_t *block(lv_obj_t *parent, theme::Role fill) {
  theme::LookOf look(parent);
  lv_obj_t *b = kit::box(parent, {.ground = fill, .radius = ::ui::px(::ui::large() ? 12 : 8)});
  if (plugin_dress::on_instrument(parent)) rt::set_color(b, LV_STYLE_BG_COLOR, plugin_dress::worn(parent, fill));
  plugin_dress::note(b, plugin_note::ROLE, static_cast<uint8_t>(fill));
  return b;
}

std::string icon(uint32_t codepoint) { return tile_icon::utf8(codepoint); }

}  // namespace ui

}  // namespace tessera

// ---- Plugin tiles in cards (plugin_host.h) ----
namespace plugin_host {

// A place for a picture on a plugin tile's card (plugin API 0.10, ui::picture): the block the plugin laid out, the
// image object that draws its piece of the card's atlas once that is here, and what it shows.
struct Place {
  lv_obj_t *place = nullptr, *image = nullptr;
  std::string url;
  bool contain = false;
  uint8_t turn = 0;  // tessera::Turn
  bool mirror = false;
  bool block = true;      // tessera::Placeholder::BLOCK: its soft block shows until its picture is here (0.17)
  bool laid = false;      // its piece of the atlas is on it now
  int8_t told = -1;       // the PictureState the plugin last heard for this address (0.17, on_picture), -1 none yet
  bool live = false;      // a tile's place that streams its camera on a P4 (0.17, ui::live; runtime_tiles live places)
  bool by_shape = false;  // tessera::Fit::AUTO (0.33)
  uint32_t dissolve_ms = 0;  // its next photo comes through the one before it in this time (0.34, ui::dissolve)
  std::string file_key;      // the photo of the SD card on it now (0.33, "Photos of the SD card" below), "" for none
  // A photo of the SD card is no part of the card's atlas: the screen makes it itself, the app never hears of it.
  bool on_sd() const { return sd_files::is_address(url); }
};

struct Card : rt::FaceState, tessera::InPsram {  // PSRAM first, as the plugin's own objects (roomy.h)
  std::unique_ptr<tessera::Tile> tile;
  size_t made = 0;            // what it was made from (made_from): a tile that differs in any of it makes a new card
  size_t index = SIZE_MAX;    // the tile of the layout, for marking it to be drawn again
  size_t state = 0;           // the data it was last given (a hash), 0 for none yet
  uint32_t ground = 0;        // the card's colour its words and blocks were last coloured for (plugin_dress.h)
  bool dark = false;          // the look it last coloured itself for
  theme::Face face;           // the colour the tile gave its card (0.26): a swatch, an instrument's face, or none
  lv_obj_t *room = nullptr;   // the area the tile makes its parts in
  lv_obj_t *line = nullptr;   // the hairline over it in the column of widgets (0.36)
  std::vector<Place> places;  // its places for pictures, in the order the tile made them
  lv_obj_t *pager = nullptr;  // its pager (0.36) and what that shows, drawn again in another look
  int page = 0, pages = 0;
  tessera::Backdrop backdrop;  // the glass behind it, for a tile that takes the page over (0.38, module takeover)
#ifdef SD_MOD_TAKEOVER
  ~Card() { ::takeover::drop(backdrop.room); }
#endif
};

// The plugin's tile on this card, or null.
static Card *card_on(const rt::Widgets &w) { return rt::state_of<Card>(w, rt::Drawn::PLUGIN); }

// A text's hash, never 0 (0 is "nothing yet"), for a string of any allocator (roomy.h).
template <class S>
static size_t hash(const S &text) {
  return std::hash<std::string_view>{}(std::string_view(text.data(), text.size())) | 1;
}

// What a card is made from, as one number: everything of its tile that create() reads (the tile type, and every field
// of TileContext but its parent). A tile that differs in any of it gets a new card, so a rename, another option or
// another size reaches the plugin. A new field of TileContext is read here too, or tests/test_plugins.py fails: a list
// of compared fields beside the context forgot the name until 0.29.
static size_t made_from(const rt::Widgets &w, const rt::Tile &t, int width, int height) {
  const auto &extra = t.extra();
  size_t made = hash(t.entity);
  for (size_t part :
       {static_cast<size_t>(width), static_cast<size_t>(height), static_cast<size_t>(t.column_span()),
        static_cast<size_t>(t.row_span()), hash(t.name), hash(extra.plugin_entity), w.index, hash(extra.plugin_options),
        static_cast<size_t>(t.full), static_cast<size_t>(w.spot), static_cast<size_t>(t.takeover)})
    made = made * 1000003u ^ part;
  // Once more, so the last part is in more than the lowest bit, which is given away: 0 is no card.
  return made * 1000003u | 1;
}

// The card whose tile is in a call of the host (create, on_state, on_tick, on_theme, on_tap): a place the tile makes
// in that call is this card's. Nothing else of a tile's runs (a plugin's own moments are the plugin's, not a tile's).
static Card *making = nullptr;
// The places a call of the host makes pictures in (ui::picture): the tile's in a call of a tile, the open card's in a
// call of a card (0.13), nullptr outside both.
static std::vector<Place> *placing = nullptr;
// The card's Widgets in that call, for its colours (runtime_tiles::card_surface, card_ground): nullptr outside one.
static const rt::Widgets *making_widgets = nullptr;
struct Making {
  Card *was;
  std::vector<Place> *had;
  const rt::Widgets *widgets_were;
  explicit Making(Card *card, const rt::Widgets *w = nullptr)
      : was(making), had(placing), widgets_were(making_widgets) {
    making = card;
    placing = card ? &card->places : nullptr;
    making_widgets = w;
  }
  ~Making() {
    making = was;
    placing = had;
    making_widgets = widgets_were;
  }
};

// The places of the plugin card open over the page (0.13), nullptr when none is (defined with the cards below).
static std::vector<Place> *card_places();
// The places of the popup shown now (0.27), nullptr when none is (defined with the popup below).
static std::vector<Place> *popup_places();
// The places of the plugin's screensaver on the glass (0.14), nullptr when none is.
static std::vector<Place> *saver_places();

bool known(const rt::Tile &t) { return tessera::tile_type(t.entity) != nullptr; }

theme::Face face(const rt::Widgets &w) { return card_on(w) ? card_on(w)->face : theme::Face{}; }

lv_obj_t *backdrop(const rt::Widgets &w) { return card_on(w) ? card_on(w)->backdrop.room : nullptr; }

// Whether the host is inside render(): the card's palette is painted right after it, so a colour the tile sets there
// needs no second pass.
static bool rendering = false;

// A room a plugin draws in: words stand in it whole, and a letter's tail (a comma, a g) may hang into the card's margin
// under it. LVGL draws a child over its parent's edge only as far as the parent's own drawing reaches out.
static lv_obj_t *plugin_room(lv_obj_t *room) {
  lv_obj_add_flag(room, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  lv_obj_add_event_cb(
      room, [](lv_event_t *e) { lv_event_set_ext_draw_size(e, ::ui::px(::ui::large() ? 12 : 8)); },
      LV_EVENT_REFR_EXT_DRAW_SIZE, nullptr);
  lv_obj_refresh_ext_draw_size(room);
  return room;
}

// A card's margin is the same on every side, and it is the card's, not the plugin's: the compact look gives a card that
// is all drawing more height than that (pad_vertical in render_tile), which had a plugin's words 2 pixels under the top
// edge and 8 from the side. What is missing at the top and the foot of a room `height` high; on a card of one low row
// it gives way until three lines of words stand in it, as far from the top as from the foot.
static int card_margin(const rt::Widgets &w, int height) {
  const int body = tessera::ui::line_height(tessera::Font::BODY),
            least = std::max(3 * body, tessera::ui::line_height(tessera::Font::TITLE) + body);
  return std::clamp<int>(
      lv_obj_get_style_pad_left(w.tile, LV_PART_MAIN) - lv_obj_get_style_pad_top(w.tile, LV_PART_MAIN), 0,
      std::max(0, (height - least) / 2));
}

// Another look, or another colour of the card: what the plugin's words and blocks wear is worked out anew on it.
static void dress(Card &card) {
  const uint32_t ground = theme::of(tessera::ui::card_color());
  if (card.dark == theme::dark && card.ground == ground) return;
  card.ground = ground;
  plugin_dress::paint(card.room);
  if (card.backdrop.room) plugin_dress::paint(card.backdrop.room);
}

static void follow_look(Card &card) {
  dress(card);
  if (card.dark == theme::dark) return;
  card.dark = theme::dark;
  if (card.line) rt::set_color(card.line, LV_STYLE_BG_COLOR, theme::color(theme::TICK));
  card.tile->on_theme();
  if (card.pager) tessera::ui::set_pages(card.pager, card.page, card.pages);
  // The blocks under the pictures follow the look as every block does; the pictures themselves are asked again in it
  // (the look is in their key), with the card's ground of that look behind their corners.
  for (auto &p : card.places) rt::set_color(p.place, LV_STYLE_BG_COLOR, theme::color(theme::TRACK));
  dress(card);  // on_theme may have given the card another colour
}

void render(rt::Widgets &w, const rt::Tile &t, int width, int height) {
  const tessera::TileType *type = tessera::tile_type(t.entity);
  if (!type || !type->make) return;
  struct Rendering {
    Rendering() { rendering = true; }
    ~Rendering() { rendering = false; }
  } in_render;
  const bool column = w.spot == spot_view::WIDGET;
  const int margin = column ? 0 : card_margin(w, height);
  height -= 2 * margin;
  rt::begin_extra(w, rt::Drawn::PLUGIN, width, height, margin);
  // In the column of widgets its room is the one Tessera's own have, under the same hairline (0.36).
  spot_view::ColumnRoom in{};
#ifdef SD_MOD_SECTIONS
  if (column) {
    in = spot_view::column_room(w, t, width, height);
    kit::place(w.extra, {-in.left, -in.top, in.wide, in.tall});
    width = in.w;
    height = in.h;
  }
#endif
  const auto &extra = t.extra();
  const size_t made = made_from(w, t, width, height);
  Card *card = card_on(w);
  if (card && card->made != made) {
    w.face_state.reset();
    card = nullptr;
  }
  if (!card) {
    lv_obj_clean(w.extra);
    std::unique_ptr<tessera::Tile> tile(type->make());
    if (!tile) return;
    card = &rt::state_on<Card>(w);
    card->tile = std::move(tile);
    card->made = made;
    card->index = w.index;
    card->dark = theme::dark;
    JsonDocument doc(&json_memory);
    if (extra.plugin_options.empty() || deserializeJson(doc, extra.plugin_options.data(), extra.plugin_options.size()))
      doc.to<JsonObject>();
    card->room = w.extra;
    if (column) {
      card->room = kit::room(w.extra, {in.x, in.y, in.w, in.h});
      if (in.line) card->line = kit::box(w.extra, {.at = {in.x, 0, in.w, 1}, .ground = theme::TICK});
    }
#ifdef SD_MOD_TAKEOVER
    if (t.takeover) {
      auto &s = card->backdrop;
      s.room = ::takeover::make();
      lv_area_t glass, own;
      lv_obj_update_layout(s.room);
      lv_obj_get_coords(s.room, &glass);
      lv_obj_get_content_coords(w.tile, &own);
      s.width = lv_area_get_width(&glass);
      s.height = lv_area_get_height(&glass);
      s.x = own.x1 - glass.x1;
      s.y = own.y1 + margin - glass.y1;
    }
#endif
    tessera::TileContext context{card->room,
                                 width,
                                 height,
                                 static_cast<uint8_t>(t.column_span()),
                                 static_cast<uint8_t>(t.row_span()),
                                 t.name.c_str(),
                                 extra.plugin_entity.c_str(),
                                 static_cast<int>(w.index),
                                 doc.as<JsonObjectConst>(),
                                 t.full,
                                 column                         ? tessera::Place::COLUMN
                                 : w.spot == spot_view::CONSOLE ? tessera::Place::CONSOLE
                                                                : tessera::Place::GRID,
                                 card->backdrop};
    Making call(card, &w);
    card->tile->create(context);
  }
  Making call(card, &w);
  const size_t state = hash(extra.plugin_state);
  if (card->state != state) {
    card->state = state;
    JsonDocument doc(&json_memory);
    if (extra.plugin_state.empty() || deserializeJson(doc, extra.plugin_state.data(), extra.plugin_state.size()))
      doc.to<JsonObject>();
    card->tile->on_state(doc.as<JsonObjectConst>());
    card->tile->on_tick(rt::now_epoch());
  }
  follow_look(*card);
#ifdef SD_MOD_TAKEOVER
  // Its backdrop on the glass, and the bars over it in the look that reads on what it drew.
  if (card->backdrop) ::takeover::show(rt::applied_page, false);
#endif
  // Its pictures, from the store when it has them (a page that comes back, a card made anew for the same tile).
  if (!card->places.empty()) rt::tile_picture_place(w, t, 0, 0, 0);
}

// Where the finger of the tap under way was, in the tile's own pixels (tessera::tap_point).
tessera::Point tapped;

static void point_at(rt::Widgets &w, int x, int y) {
  tapped = {-1, -1};
  if (x < 0 || y < 0 || !card_on(w) || !card_on(w)->room) return;
  lv_area_t area;
  lv_obj_get_coords(card_on(w)->room, &area);
  tapped = {x - area.x1, y - area.y1};
}

bool tap_repeats(rt::Widgets &w, int x, int y) {
  if (!card_on(w) || !card_on(w)->tile) return false;
  point_at(w, x, y);
  rt::CardScope look(w);
  Making call(card_on(w), &w);
  return card_on(w)->tile->tap_repeats();
}

void tap(rt::Widgets &w, int x, int y) {
  if (!card_on(w) || !card_on(w)->tile) return;
  point_at(w, x, y);
  rt::CardScope look(w);  // a tap comes outside render_slot: the card's look (docs/THEME.md "A card's look")
  Making call(card_on(w), &w);
  card_on(w)->tile->on_tap();
}

static void tick_card(uint32_t epoch);
static void saver_tick(uint32_t epoch);
static void popup_tick(uint32_t epoch);

void tick_cards(uint32_t epoch) {
  saver_tick(epoch);  // a plugin's screensaver (0.14) counts on its own clock too, on every board
  tick_card(epoch);
  popup_tick(epoch);
  for (auto &w : rt::widgets) {
    if (!card_on(w) || !w.tile || !w.extra || w.index >= rt::model.count) continue;
    if (lv_obj_has_flag(w.tile, LV_OBJ_FLAG_HIDDEN) || lv_obj_has_flag(w.extra, LV_OBJ_FLAG_HIDDEN)) continue;
    rt::CardScope look(w);  // once a second, outside render_slot: the card's look
    Making call(card_on(w), &w);
    card_on(w)->tile->on_tick(epoch);
  }
#ifdef SD_MOD_TAKEOVER
  // What the tick drew, or a picture that came since, may be another ground under the bars.
  if (::takeover::shown) ::takeover::show(rt::applied_page, false);
#endif
}

// ---- A plugin tile's pictures (plugin API 0.10, tile_picture.h "parts") ----
// The places with an address that lie within the card, as the parts of one picture, in the order the tile made them,
// and the place each part is; the atlas's scale for them (a card over the cap comes smaller as a whole). The card's
// layout is brought up to date first, so a place moved in on_tick is measured where it is now.
// `frame` is what the places are measured from: a tile's card, or a plugin card's room (0.13).
static int measure(lv_obj_t *frame, std::vector<Place> &places, std::vector<tile_picture::Part> &parts,
                   std::vector<Place *> &owners) {
  parts.clear();
  owners.clear();
  if (!frame) return picture_store::SCALE_ONE;
  lv_obj_update_layout(frame);
  lv_area_t card;
  lv_obj_get_coords(frame, &card);
  const int cw = lv_area_get_width(&card), ch = lv_area_get_height(&card);
  int right = 0, bottom = 0;
  for (auto &p : places) {
    if (p.url.empty() || p.on_sd() || !p.place || lv_obj_has_flag(p.place, LV_OBJ_FLAG_HIDDEN)) continue;
    lv_area_t at;
    lv_obj_get_coords(p.place, &at);
    tile_picture::Part part;
    // Where the tile laid the place out: a slide (ui::slide_pictures) moves it only until its next picture is here.
    part.x = at.x1 - card.x1 - lv_obj_get_style_translate_x(p.place, LV_PART_MAIN);
    part.y = at.y1 - card.y1;
    part.w = lv_area_get_width(&at);
    part.h = lv_area_get_height(&at);
    // A place outside the card, or over its edge, is not asked for: the app refuses a frame beyond the glass, and
    // the card would cut it anyway.
    if (part.w <= 0 || part.h <= 0 || part.x < 0 || part.y < 0 || part.x + part.w > cw || part.y + part.h > ch)
      continue;
    part.radius = lv_obj_get_style_radius(p.place, LV_PART_MAIN);
    part.url = p.url;
    part.contain = p.contain;
    part.turn = p.turn;
    part.mirror = p.mirror;
    parts.push_back(std::move(part));
    owners.push_back(&p);
    right = std::max(right, part.x + part.w);
    bottom = std::max(bottom, part.y + part.h);
    if (parts.size() == tile_picture::MAX_PARTS) break;
  }
  return picture_store::fit_scale(right, bottom, rt::picture_cap());
}

static int measure(const rt::Widgets &w, std::vector<tile_picture::Part> &parts, std::vector<Place *> &owners) {
  if (!card_on(w) || !w.tile) {
    parts.clear();
    owners.clear();
    return picture_store::SCALE_ONE;
  }
  // A tile that takes the page over may have its places anywhere on the glass: its backdrop is what they are measured
  // on.
  lv_obj_t *over = card_on(w)->backdrop.room;
  return measure(over ? over : w.tile, card_on(w)->places, parts, owners);
}

void live_places(const rt::Widgets &w, const std::function<void(lv_obj_t *, const std::string &, bool)> &each) {
  if (!card_on(w)) return;
  for (const auto &p : card_on(w)->places)
    if (p.live && p.place && !lv_obj_has_flag(p.place, LV_OBJ_FLAG_HIDDEN) && p.url.rfind("camera:", 0) == 0)
      each(p.place, p.url.substr(7), p.contain);
}

bool pictured(const rt::Widgets &w) {
  if (!card_on(w)) return false;
  for (const auto &p : card_on(w)->places)
    if (!p.url.empty() && !p.on_sd() && p.place) return true;
  return false;
}

bool picture_ask(const rt::Widgets &w, const rt::Tile &t, tile_picture::Ask &a) {
  rt::CardScope look(w);  // the question's look is the card's (a.dark below), as its corners' ground is
  std::vector<tile_picture::Part> parts;
  std::vector<Place *> owners;
  measure(w, parts, owners);
  if (parts.empty()) return false;
  // Behind the pictures' corners the card's own colour, as behind a tile's picture over its whole card.
  // The colour behind the pictures' corners: the card's own, which may be the tile's (0.26, ui::set_card_color).
  const uint32_t ground = rt::card_behind(w, t.transparent);
  tile_picture::set_parts(a, std::move(parts), ground, rt::picture_cap());
  a.index = w.index;
  a.entity = t.entity;
  a.dark = theme::dark;
  return true;
}

// A place without its picture: its block again (or nothing, for a place without one), drawing nothing of the store.
static void place_clear(Place &p) {
#if LV_USE_IMAGE
  if (p.image) {
    lv_image_set_src(p.image, nullptr);
    lv_obj_add_flag(p.image, LV_OBJ_FLAG_HIDDEN);
  }
#endif
  p.laid = false;
  if (!p.file_key.empty())
    rt::picture_retire(p.file_key);  // a photo of the SD card: made again when it is asked for again
  p.file_key.clear();
  if (p.place) rt::set_number(p.place, LV_STYLE_BG_OPA, p.block ? LV_OPA_COVER : LV_OPA_TRANSP);
}

// What came of each place's picture (0.17, on_picture), told once per address: SHOWN for a place its picture lies on,
// and `missing` (NONE, FAILED) for a place with an address whose picture did not come. `on` calls the tile, card or
// saver.
template <typename On>
static void tell_shown(std::vector<Place> &places, On &&on) {
  for (auto &p : places) {
    if (!p.place || p.url.empty() || p.on_sd() || !p.laid ||
        p.told == static_cast<int8_t>(tessera::PictureState::SHOWN))
      continue;
    p.told = static_cast<int8_t>(tessera::PictureState::SHOWN);
    on(p.place, tessera::PictureState::SHOWN);
  }
}

template <typename On>
static void tell_missing(std::vector<Place> &places, tessera::PictureState missing, On &&on) {
  for (auto &p : places) {
    if (!p.place || p.url.empty() || p.on_sd() || p.laid || p.told == static_cast<int8_t>(missing)) continue;
    p.told = static_cast<int8_t>(missing);
    on(p.place, missing);
  }
}

static tessera::PictureState missing_of(picture_loader::Outcome o) {
  return o == picture_loader::Outcome::FAILED ? tessera::PictureState::FAILED : tessera::PictureState::NONE;
}

// The places back where the tile laid them out, the moment another picture (or none) takes the place of what they
// showed during a slide.
static void slide_back(std::vector<Place> &places) {
  for (auto &p : places) {
    if (!p.place) continue;
    lv_anim_delete(p.place, nullptr);
    if (lv_obj_get_style_translate_x(p.place, LV_PART_MAIN)) lv_obj_set_style_translate_x(p.place, 0, 0);
  }
}

// The places of `frame` each with their piece of the atlas `picture` (nullptr: none, the blocks again).
static void lay(lv_obj_t *frame, std::vector<Place> &places, void *picture) {
#if LV_USE_IMAGE
  auto *src = static_cast<lv_image_dsc_t *>(picture);
  std::vector<tile_picture::Part> parts;
  std::vector<Place *> owners;
  const int scale = measure(frame, places, parts, owners);
  for (auto &p : places) {
    if (p.on_sd()) continue;
    const auto at = std::find(owners.begin(), owners.end(), &p);
    if (!src || !src->data || at == owners.end()) {
      place_clear(p);
      continue;
    }
    const tile_picture::Piece f = tile_picture::piece(parts[at - owners.begin()], scale);
    if (f.x + f.w > static_cast<int>(src->header.w) || f.y + f.h > static_cast<int>(src->header.h)) {
      place_clear(p);
      continue;
    }
    if (!p.image) {
      p.image = lv_image_create(p.place);
      lv_obj_remove_flag(p.image, LV_OBJ_FLAG_CLICKABLE);
      // The offset counts from the atlas's top left, as the library's covers do: LVGL's default aligns a picture larger
      // than its object in the middle, and the piece would lie outside the place.
      lv_image_set_inner_align(p.image, LV_IMAGE_ALIGN_TOP_LEFT);
    }
    // Its piece of the atlas, in the middle of its place: a piece over the cap is smaller than the place.
    lv_image_set_src(p.image, src);
    lv_image_set_offset_x(p.image, -f.x);
    lv_image_set_offset_y(p.image, -f.y);
    kit::place(p.image, {(lv_obj_get_width(p.place) - f.w) / 2, (lv_obj_get_height(p.place) - f.h) / 2, f.w, f.h});
    lv_obj_remove_flag(p.image, LV_OBJ_FLAG_HIDDEN);
    // The block goes under its picture: the piece carries the card's colour behind its corners already.
    rt::set_number(p.place, LV_STYLE_BG_OPA, LV_OPA_TRANSP);
    p.laid = true;
    p.file_key.clear();
    lv_obj_invalidate(p.image);
  }
#else
  (void) frame;
  for (auto &p : places)
    if (!p.on_sd()) place_clear(p);
  (void) picture;
#endif
}

// The picture the places draw now (their last atlas), nullptr for none.
static const void *drawn(const std::vector<Place> &places) {
#if LV_USE_IMAGE
  for (const auto &p : places)
    if (p.image && p.file_key.empty() && !lv_obj_has_flag(p.image, LV_OBJ_FLAG_HIDDEN))
      if (const void *src = lv_image_get_src(p.image)) return src;
#else
  (void) places;
#endif
  return nullptr;
}

static bool draws(const std::vector<Place> &places, const void *picture) {
  if (!picture) return false;
  for (const auto &p : places)
    if (p.image && rt::draws(p.image, static_cast<const lv_image_dsc_t *>(picture))) return true;
  return false;
}

void picture_place(rt::Widgets &w, void *picture) {
  if (!card_on(w)) return;
  if (picture != picture_drawn(w)) slide_back(card_on(w)->places);
  lay(w.tile, card_on(w)->places, picture);
  Card *card = card_on(w);
  rt::CardScope look(w);  // a picture's arrival, outside render_slot: the card's look
  Making call(card, &w);
  tell_shown(card->places, [card](lv_obj_t *place, tessera::PictureState s) { card->tile->on_picture(place, s); });
}

void picture_outcome(rt::Widgets &w, picture_loader::Outcome outcome) {
  if (!card_on(w) || rt::shows(outcome)) return;
  Card *card = card_on(w);
  rt::CardScope look(w);
  Making call(card, &w);
  tell_missing(card->places, missing_of(outcome),
               [card](lv_obj_t *place, tessera::PictureState s) { card->tile->on_picture(place, s); });
}

const void *picture_drawn(const rt::Widgets &w) { return card_on(w) ? drawn(card_on(w)->places) : nullptr; }

bool picture_draws(const rt::Widgets &w, const void *picture) {
  return card_on(w) && draws(card_on(w)->places, picture);
}

bool picture_let_go(rt::Widgets &w, const void *picture) {
  if (!card_on(w)) return false;
  bool took = false;
  for (auto &p : card_on(w)->places) {
    if (!p.image || (picture && !rt::draws(p.image, static_cast<const lv_image_dsc_t *>(picture)))) continue;
    place_clear(p);
    took = true;
  }
  return took;
}

// The place `obj` is, of the tile or card in a call of the host first, else on any tile's card or the open card (a
// plugin that kept the place and sets its picture from on_message); nullptr for an object that is no place.
static Place *find_place(lv_obj_t *obj) {
  if (!obj) return nullptr;
  if (placing)
    for (auto &p : *placing)
      if (p.place == obj) return &p;
  Place *found = nullptr;
  rt::each_card([&](rt::Widgets &w) {
    if (found || !card_on(w)) return;
    for (auto &p : card_on(w)->places)
      if (p.place == obj) {
        found = &p;
        return;
      }
  });
  if (!found)
    if (auto *places = card_places())
      for (auto &p : *places)
        if (p.place == obj) return &p;
  if (!found)
    if (auto *places = saver_places())
      for (auto &p : *places)
        if (p.place == obj) return &p;
  if (!found)
    if (auto *places = popup_places())
      for (auto &p : *places)
        if (p.place == obj) return &p;
  return found;
}

uint16_t bytes(const std::string &entity) {
  const tessera::TileType *type = tessera::tile_type(entity);
  return type ? type->plugin->memory(type->id) : PLACEHOLDER_BYTES;
}

// ---- A plugin's card over the page ----
struct OpenCard {
  std::unique_ptr<tessera::Card> card;
  std::string key, entity;
  int tile = -1;
  size_t state = 0;
  bool dark = false;
  lv_obj_t *backdrop = nullptr, *root = nullptr;
  lv_obj_t *room = nullptr;   // the card's own room (CardContext::parent), what its places are measured from
  std::vector<Place> places;  // its places for pictures (0.13), in the order the card made them
  std::string art_key;        // the picture its places want (tile_picture::card_key), "" for none
  struct BarKey {
    uint32_t icon = 0;
    tessera::Tone tone = tessera::Tone::NORMAL;
    lv_obj_t *key = nullptr;
  };
  detail_bar::Bar bar;
  std::array<BarKey, tessera::BAR_KEYS> bar_keys;  // at the right of its top bar (0.40)
};

static OpenCard *shown = nullptr;
static std::vector<Place> *card_places() { return shown ? &shown->places : nullptr; }
static void card_pictures_end(OpenCard &open);
// The touch guard's keys of a card's spots (card_tap), apart from the tiles' (rt::TILE_TOUCH) and the keys'.
constexpr int CARD_TOUCH = 300000;
// A card may close itself, or open another in its place, from any call the host makes into it (tessera::close_card,
// tessera::open_card in its open, on_state, on_tick, on_theme or on_back). A card that closes while such a call is
// under way leaves the glass at once and waits here until the outermost call returns, so neither the card's own code
// nor the host's after it runs on in freed memory.
static std::vector<OpenCard *> retired;
static int calling = 0;

static void destroy(OpenCard *open) {
  ++calling;           // a card's destructor is a call into it too: what it closes waits as well
  open->card.reset();  // its parts are the root's children: deleted with it, never by the card
  --calling;
  if (open->root) lv_obj_delete(open->root);
  if (open->backdrop) lv_obj_delete(open->backdrop);
  delete open;
}

static void bury() {
  while (!retired.empty() && !calling) {
    OpenCard *open = retired.back();
    retired.pop_back();
    destroy(open);
  }
}

// One call into the card `open`: true when it is still the card shown afterwards, so the caller may go on with it.
template <typename Run>
static bool call(OpenCard *open, Run &&run) {
  ++calling;
  std::vector<Place> *had = placing;
  placing = &open->places;  // a place the card makes in this call is its own (ui::picture, 0.13)
  run(*open->card);
  placing = had;
  --calling;
  const bool still = shown == open;  // `open` is not deleted yet: the card waits in `retired` until this point
  bury();
  return still;
}

// What the tile a card was opened from says now: a plugin tile's data, or an entity's state and name.
static roomy::Text card_data(int tile) {
  if (tile < 0 || static_cast<size_t>(tile) >= rt::model.count) return {};
  const auto &t = rt::model.tiles[tile];
  if (t.is_plugin()) return t.extra().plugin_state;
  JsonDocument doc(&json_memory);
  doc["state"] = t.state;
  doc["name"] = t.name;
  roomy::Text out;
  serializeJson(doc, out);
  return out;
}

// ---- A finger's wish in a plugin tile's data (0.31) ----
// Every part of the data that is `entity`: the tile's own, and those its entity options chose (x.entities.<option>).
template <class Run>
static void entity_parts(const rt::Tile &t, JsonObject data, const std::string &entity, Run run) {
  const auto &x = t.extra();
  if (x.plugin_entity == entity) run(data);
  JsonObject entities = data["entities"];
  if (entities.isNull() || x.plugin_options.empty()) return;
  JsonDocument options(&json_memory);
  if (deserializeJson(options, x.plugin_options.data(), x.plugin_options.size())) return;
  for (JsonPair part : entities)
    if (entity == (options[part.key()] | "") && part.value().is<JsonObject>()) run(part.value().as<JsonObject>());
}

// Whether the data may hold the entity at all, before it is parsed.
static bool hears_of(const rt::Tile &t, const std::string &entity) {
  const auto &x = t.extra();
  if (x.plugin_state.empty()) return false;
  return x.plugin_entity == entity ||
         std::string_view(x.plugin_options.data(), x.plugin_options.size()).find(entity) != std::string_view::npos;
}

static bool part_read(JsonObject part, optimistic::Field field, std::string &value) {
  using K = plugin_wish::Kind;
  const auto at = plugin_wish::place(field);
  const std::string state = part["state"] | "";
  if (state.empty() || state == "unavailable" || state == "unknown") return false;
  JsonVariant a = part["attributes"][at.attribute];
  double n = 0;
  switch (at.kind) {
    case K::STATE: value = state; return true;
    case K::STATE_NUMBER:
      if (!plugin_wish::parse(state, n)) return false;
      value = plugin_wish::number(n);
      return true;
    case K::ON_OFF: value = state; return state == "on" || state == "off";
    case K::PLAYING: value = media_card::playing(state) ? "1" : "0"; return state != "off" && state != "standby";
    case K::TEXT: value = a | ""; return !value.empty();
    case K::FLAG:
      if (!a.is<bool>()) return false;
      value = a.as<bool>() ? "1" : "0";
      return true;
    case K::NUMBER:
      if (!a.is<double>()) return false;
      value = plugin_wish::number(a.as<double>());
      return true;
    case K::LEVEL:
      if (!a.is<double>()) return false;
      value = plugin_wish::number(std::round(a.as<double>() * 100));
      return true;
    default: return false;
  }
}

bool wish_read(const rt::Tile &t, const std::string &entity, optimistic::Field field, std::string &value) {
  if (!hears_of(t, entity)) return false;
  JsonDocument doc(&json_memory);
  const auto &state = t.extra().plugin_state;
  if (deserializeJson(doc, state.data(), state.size())) return false;
  bool found = false;
  entity_parts(t, doc.as<JsonObject>(), entity, [&](JsonObject part) {
    if (!found) found = part_read(part, field, value);
  });
  return found;
}

bool wish_write(rt::Tile &t, const std::string &entity, optimistic::Field field, const std::string &value) {
  using K = plugin_wish::Kind;
  const auto at = plugin_wish::place(field);
  if (at.kind == K::NONE || !hears_of(t, entity)) return false;
  JsonDocument doc(&json_memory);
  const auto &state = t.extra().plugin_state;
  if (deserializeJson(doc, state.data(), state.size())) return false;
  bool changed = false;
  entity_parts(t, doc.as<JsonObject>(), entity, [&](JsonObject part) {
    std::string now;
    if (!part_read(part, field, now) || now == value) return;
    JsonObject a = part["attributes"];
    const double n = std::strtod(value.c_str(), nullptr);
    switch (at.kind) {
      case K::PLAYING: part["state"] = value == "1" ? "playing" : "paused"; break;
      case K::TEXT: a[at.attribute] = value; break;
      case K::FLAG: a[at.attribute] = value == "1"; break;
      case K::NUMBER: a[at.attribute] = n; break;
      case K::LEVEL: a[at.attribute] = n / 100; break;
      default: part["state"] = value; break;
    }
    changed = true;
  });
  if (!changed) return false;
  roomy::Text out;
  serializeJson(doc, out);
  t.edit_extra().plugin_state = std::move(out);
  return true;
}

static void card_state(OpenCard &open, bool force) {
  const roomy::Text data = card_data(open.tile);
  const size_t state = hash(data);
  if (!force && state == open.state) return;
  open.state = state;
  JsonDocument doc(&json_memory);
  if (data.empty() || deserializeJson(doc, data.data(), data.size())) doc.to<JsonObject>();
  open.card->on_state(doc.as<JsonObjectConst>());
}

bool card_open() { return shown != nullptr; }

// A tap on the open card's room (Card::on_tap, 0.12). The guard is a tile's (rt::allowed: the finger did not move, was
// long enough, and no bounce), with the spot as its key: a cell of 8 mm, so a bounce on one row is one tap and the next
// row right after it is its own. Where the finger let go must be on the room, as for a tile (LVGL clicks an object
// wherever a finger that pressed it lets go when the board sets no limit to a finger's drift).
static bool tap_allowed(bool repeats, int key, const char *what) {
  return repeats ? rt::allowed_wish(esphome::millis(), key, what) : rt::allowed(esphome::millis(), key, what);
}

static void card_tap(lv_event_t *event) {
  auto *room = static_cast<lv_obj_t *>(lv_event_get_current_target(event));
  lv_point_t at{-1, -1};
  if (!rt::finger_at(at)) at = {-1, -1};
  lv_area_t area;
  lv_obj_get_coords(room, &area);
  const bool known = at.x >= 0 && at.y >= 0;
  if (known && (at.x < area.x1 || at.x > area.x2 || at.y < area.y1 || at.y > area.y2)) return;
  const int cell = std::max(1, ::ui::mm(8));
  const int spot = known ? ((at.y - area.y1) / cell) * 64 + (at.x - area.x1) / cell : 0;
  if (!shown) return;
  tapped = known ? tessera::Point{at.x - area.x1, at.y - area.y1} : tessera::Point{-1, -1};
  bool repeats = false;
  OpenCard *open = shown;
  if (!call(open, [&](tessera::Card &card) { repeats = card.tap_repeats(); })) return;
  if (!tap_allowed(repeats, CARD_TOUCH + spot, "plugin card")) return;
  call(open, [](tessera::Card &card) { card.on_tap(); });
}

// The touch guard's keys of the keys in a card's top bar, just before its spots.
constexpr int BAR_TOUCH = CARD_TOUCH - tessera::BAR_KEYS;
static void bar_key_tap(lv_event_t *event) {
  const int place = int(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
  if (!shown || !rt::allowed(esphome::millis(), BAR_TOUCH + place, "plugin card key")) return;
  call(shown, [place](tessera::Card &card) { card.on_bar_key(place); });
}

// The key anew: in another tone, with another icon, or in the other look.
static void bar_key_make(int place) {
  auto &is = shown->bar_keys[place];
  if (is.key) {
    lv_obj_add_flag(is.key, LV_OBJ_FLAG_HIDDEN);
    lv_obj_delete_async(is.key);  // it may be the key whose own tap asks for this
    is.key = nullptr;
  }
  if (!is.icon) return;
  const std::string glyph = tile_icon::utf8(is.icon);
  is.key = kit::key(shown->root, {.at = detail_bar::right_slot(shown->root, place),
                                  .icon = glyph.c_str(),
                                  .font = rt::mini_icon_font ? rt::mini_icon_font : detail_bar::icon_font,
                                  .tone = is.tone == tessera::Tone::ACCENT ? rt::power_tone(true) : kit::GREY,
                                  .on_tap = bar_key_tap,
                                  .user = reinterpret_cast<void *>(static_cast<intptr_t>(place))});
  if (is.tone != tessera::Tone::NORMAL && is.tone != tessera::Tone::ACCENT)
    // Read on the key's grey, where the tone's own amber is too pale.
    rt::set_color(lv_obj_get_child(is.key, 0), LV_STYLE_TEXT_COLOR,
                  lv_color_hex(tessera::ui::tone_on(is.tone, theme::hex(theme::KEY))));
}

void set_bar_key(int place, uint32_t icon, tessera::Tone tone) {
  if (!shown || !shown->root || place < 0 || place >= tessera::BAR_KEYS) return;
  auto &is = shown->bar_keys[place];
  if (is.icon == icon && is.tone == tone) return;
  is.icon = icon, is.tone = tone;
  const bool stood = is.key;
  bar_key_make(place);
  if (stood == bool(is.key)) return;
  int count = 0;
  for (int i = 0; i < tessera::BAR_KEYS; ++i)
    if (shown->bar_keys[i].key) count = i + 1;
  detail_bar::place_title(shown->bar.title, shown->root, count);
}

void close_card() {
  if (!shown) return;
  OpenCard *open = shown;
  card_pictures_end(*open);
  shown = nullptr;  // first: a card that closes or opens a card from its destructor finds nothing open
  if (!calling) return destroy(open);
  if (open->backdrop) lv_obj_add_flag(open->backdrop, LV_OBJ_FLAG_HIDDEN);
  if (open->root) lv_obj_add_flag(open->root, LV_OBJ_FLAG_HIDDEN);
  retired.push_back(open);
}

bool open_card(const std::string &key, const std::string &entity, int tile, const std::string &title) {
  // A copy of what makes it: a plugin may register while the cards close (on_cards_closed), which moves the list.
  std::function<tessera::Card *()> make;
  bool wide = false;
  for (const auto &t : tessera::card_types())
    if (t.key == key) {
      make = t.make;
      wide = t.wide;
    }
  if (!make) return false;
  // One card at a time, as Tessera's own: the one open now, and a detail card of a tile, go first.
  close_card();
  if (rt::dismiss) rt::dismiss();
  ++calling;
  std::unique_ptr<tessera::Card> card(make());
  --calling;
  // A plugin that opened a card while the others closed (on_cards_closed), or from this card's constructor: this one
  // takes its place, as the card asked last.
  close_card();
  bury();
  if (!card) return false;
  auto *open = new OpenCard();
  open->card = std::move(card);
  open->key = key;
  open->entity = entity;
  open->tile = tile;
  open->dark = theme::dark;
  // The page's ground over everything, taking every press so nothing reaches the page under it.
  open->backdrop = kit::page(lv_screen_active(), theme::PAGE);
  open->root = kit::room(lv_screen_active());
  lv_obj_add_flag(open->root, LV_OBJ_FLAG_CLICKABLE);
  // The whole glass high, as every card's root (detail_root): overlay_card::frame gives the width only, and a root of
  // LVGL's default height cut off what the card draws under its top bar (GitHub #226).
  lv_obj_set_height(open->root, lv_pct(100));
  const auto kind = wide ? overlay_card::picture : overlay_card::controls;
  overlay_card::frame(open->root, kind, 1);
  const int width = overlay_card::content_width(kind, 1), height = overlay_card::screen_height();
  // The top bar of every page a tap opens (detail_bar): the back key, which a card may take for a step back of its own
  // (on_back), and the title in the middle.
  std::string words = title;
  if (words.empty() && tile >= 0 && static_cast<size_t>(tile) < rt::model.count) words = rt::model.tiles[tile].name;
  open->bar = detail_bar::make(open->root, words,
                               {detail_bar::BACK, [](lv_event_t *) {
                                  if (!shown || !rt::allowed(esphome::millis(), 14, "plugin card back")) return;
                                  // on_back may close the card or open another: only the card still shown closes
                                  // when it lets go.
                                  OpenCard *open = shown;
                                  bool keep = false;
                                  if (call(open, [&](tessera::Card &card) { keep = card.on_back(); }) && !keep)
                                    close_card();
                                }});
  // The card's own room, under the bar, with the card's padding on every side.
  const int pad = overlay_card::pad(), top = detail_bar::bottom() + pad;
  auto *area =
      plugin_room(kit::room(open->root, {pad, top, std::max(1, width - 2 * pad), std::max(1, height - top - pad)}));
  lv_obj_add_flag(area, LV_OBJ_FLAG_CLICKABLE);
  // A tap on the room goes to the card (0.12), through the guard every tile's tap passes.
  lv_obj_add_flag(area, LV_OBJ_FLAG_CLICKABLE);
  kit::taps(area, card_tap);
  open->room = area;
  shown = open;
  tessera::CardContext context{area, std::max(1, width - 2 * pad), std::max(1, height - top - pad),
                               open->entity.c_str(), tile};
  // Each step goes to the card only while it is still the one shown: it may have closed itself in the step before.
  if (!call(open, [&](tessera::Card &card) { card.open(context); })) return true;
  if (!call(open, [&](tessera::Card &) { card_state(*open, true); })) return true;
  call(open, [](tessera::Card &card) { card.on_tick(rt::now_epoch()); });
  return true;
}

static void tick_card(uint32_t epoch) {
  OpenCard *open = shown;
  if (!open) return;
  // As in open_card: the card may close itself (or open another) in on_state or on_theme.
  if (!call(open, [&](tessera::Card &) { card_state(*open, false); })) return;
  if (open->dark != theme::dark) {
    open->dark = theme::dark;
    plugin_dress::paint(open->room);
    for (int i = 0; i < tessera::BAR_KEYS; ++i)
      if (open->bar_keys[i].key) bar_key_make(i);
    if (!call(open, [](tessera::Card &card) { card.on_theme(); })) return;
    // The blocks under its pictures follow the look; the pictures are asked again in it (the look is in their key).
    for (auto &p : open->places) rt::set_color(p.place, LV_STYLE_BG_COLOR, theme::color(theme::TRACK));
  }
  call(open, [&](tessera::Card &card) { card.on_tick(epoch); });
}

// ---- A plugin's popup (plugin API 0.18, docs/PLUGINS.md "A popup") ----
// The alert's card (screen_alert::plain: its size on this glass; the alert card's corners, its colours) in the middle
// of the glass over the alert's scrim, on the top layer: over the page, every card, the settings and the screensaver,
// which lies at the bottom of that layer. It claims the glass (glass_owner.h), so under an alert, a call, a ring and an
// alarm's keypad it waits, hidden and alive, and is there again after them. The scrim takes every press, so nothing
// reaches what is under it.
struct OpenPopup {
  std::unique_ptr<tessera::Popup> popup;
  const tessera::Plugin *plugin = nullptr;
  bool dark = false;
  lv_obj_t *scrim = nullptr, *card = nullptr, *room = nullptr, *close = nullptr;
  std::string key;            // plugin:<plugin>.<popup id> of the manifest's `popups` (0.27), "" for a popup without
  std::vector<Place> places;  // its places for pictures (0.27), in the order it made them
  std::string art_key;        // the picture its places want, "" for none
  int tile = -1;              // the tile it was shown from, whose data it hears (0.31), -1 for none
  size_t state = 0;           // the data it was last given (a hash), 0 for none yet
};

static OpenPopup *popup_open = nullptr;
std::vector<Place> *popup_places() { return popup_open ? &popup_open->places : nullptr; }
static void popup_pictures_end(OpenPopup &open);
// A popup that went during one of its own calls, as a card that closed in one (retired): deleted once it returned.
static std::vector<OpenPopup *> popup_retired;
static int popup_calling = 0;
// The touch guard's keys of a popup's spots, and of a tap beside it, apart from the tiles', the keys' and a card's.
constexpr int POPUP_TOUCH = 310000;
constexpr const char *CLOSE_GLYPH = "\U000F0156";  // mdi:close

static void popup_destroy(OpenPopup *open) {
  ++popup_calling;  // its destructor is a call into it too
  open->popup.reset();
  --popup_calling;
  if (open->scrim && open->card) screen_motion::hide(open->scrim, open->card);
  if (open->scrim) lv_obj_delete(open->scrim);  // the card, its room and the popup's parts are the scrim's children
  delete open;
}

static void popup_bury() {
  while (!popup_retired.empty() && !popup_calling) {
    OpenPopup *open = popup_retired.back();
    popup_retired.pop_back();
    popup_destroy(open);
  }
}

// One call into the popup `open`: true when it is still the popup shown afterwards.
template <typename Run>
static bool popup_call(OpenPopup *open, Run &&run) {
  ++popup_calling;
  std::vector<Place> *had = placing;
  placing = &open->places;  // a place the popup makes in this call is its own (ui::picture, 0.27)
  run(*open->popup);
  placing = had;
  --popup_calling;
  const bool still = popup_open == open;
  popup_bury();
  return still;
}

// What the tile it was shown from says now (0.31), when that changed; false when the popup went in its call.
static bool popup_state(OpenPopup *open) {
  if (open->tile < 0) return true;
  const roomy::Text data = card_data(open->tile);
  const size_t state = hash(data);
  if (data.empty() || state == open->state) return true;
  open->state = state;
  JsonDocument doc(&json_memory);
  if (deserializeJson(doc, data.data(), data.size())) return true;
  return popup_call(open, [&](tessera::Popup &p) { p.on_state(doc.as<JsonObjectConst>()); });
}

// The open card and popup hear a wish's value after the call that wished, never within it.
static void wish_views(void *) {
  if (OpenCard *open = shown) call(open, [&](tessera::Card &) { card_state(*open, false); });
  if (popup_open) popup_state(popup_open);
}

void wish_shown() {
  if (!shown && !popup_open) return;
  lv_async_call_cancel(wish_views, nullptr);
  lv_async_call(wish_views, nullptr);
}

static void popup_paint(OpenPopup &open) {
  rt::set_color(open.scrim, LV_STYLE_BG_COLOR, theme::color(theme::SCRIM));
  rt::set_color(open.card, LV_STYLE_BG_COLOR, theme::color(theme::RAISED));
  rt::set_color(open.card, LV_STYLE_BORDER_COLOR, theme::color(theme::RAISED_LINE));
  if (open.close) {  // as detail_bar::key paints it
    rt::set_color(open.close, LV_STYLE_BG_COLOR, theme::color(theme::KEY));
    rt::set_color(open.close, LV_STYLE_BG_COLOR, theme::color(theme::KEY_PRESSED), LV_STATE_PRESSED);
    if (lv_obj_t *glyph = lv_obj_get_child(open.close, 0))
      rt::set_color(glyph, LV_STYLE_TEXT_COLOR, theme::color(theme::INK));
  }
}

// The popup leaves the glass. `dismissed`: it goes by itself, and hears on_dismiss first (which may close it, or show
// another in its place: then that is the end of it here).
static void popup_end(bool dismissed, const char *why) {
  OpenPopup *open = popup_open;
  if (!open) return;
  ESP_LOGI("plugins", "Popup of %s goes: %s", open->plugin->plugin_id(), why);
  if (dismissed && !popup_call(open, [](tessera::Popup &p) { p.on_dismiss(); })) return;
  popup_open = nullptr;
  popup_pictures_end(*open);
  glass_owner::the().release(glass_owner::View::POPUP);
  if (!popup_calling) return popup_destroy(open);
  screen_motion::hide(open->scrim, open->card);
  popup_retired.push_back(open);
}

// A tap on the card (Popup::on_tap), through the guard a card's tap passes, keyed by an 8 mm spot of the room.
static void popup_tap(lv_event_t *) {
  OpenPopup *open = popup_open;
  if (!open) return;
  lv_point_t at{-1, -1};
  if (!rt::finger_at(at)) at = {-1, -1};
  lv_area_t card, room;
  lv_obj_get_coords(open->card, &card);
  lv_obj_get_coords(open->room, &room);
  const bool known = at.x >= 0 && at.y >= 0;
  // Where the finger let go must be on the card (LVGL clicks what a finger pressed wherever it lets go).
  if (known && (at.x < card.x1 || at.x > card.x2 || at.y < card.y1 || at.y > card.y2)) return;
  const int cell = std::max(1, ::ui::mm(8));
  const int spot = known ? (std::max<int>(0, at.y - card.y1) / cell) * 64 + std::max<int>(0, at.x - card.x1) / cell : 0;
  tapped = known ? tessera::Point{at.x - room.x1, at.y - room.y1} : tessera::Point{-1, -1};
  bool repeats = false;
  if (!popup_call(open, [&](tessera::Popup &p) { repeats = p.tap_repeats(); })) return;
  if (!tap_allowed(repeats, POPUP_TOUCH + 1 + spot, "plugin popup")) return;
  popup_call(open, [](tessera::Popup &p) { p.on_tap(); });
}

// Its close key, the round key of every card's top bar.
static void popup_close_key(lv_event_t *) {
  if (!popup_open || !rt::allowed(esphome::millis(), POPUP_TOUCH - 2, "plugin popup close")) return;
  popup_end(true, "its close key");
}

// A tap beside the card: the popup goes, as a tap beside a sheet closes it on a phone.
static void popup_beside(lv_event_t *) {
  if (!popup_open || !rt::allowed(esphome::millis(), POPUP_TOUCH, "plugin popup beside")) return;
  popup_end(true, "a tap beside it");
}

// A popup's card in numbers. As wide as the alert's card on this glass, or the glass less the alert's edge on each side
// (WIDE); on large glass (a 7 or 10 inch), where the alert's width in millimetres is a small card in a wide field, at
// least two fifths of the glass. As high as the room's parts: the room grows with them up to the most this glass gives
// a card (the glass less that edge, at most a little more than the alert's own height), and the card is the room with
// its edge around it.
struct PopupShape {
  int card_w, pad, width, height;  // the card, its edge, and the room inside it at its highest
  explicit PopupShape(tessera::PopupWidth wide) {
    const bool large = ::ui::large();
    const int glass_w = overlay_card::screen_width(), glass_h = overlay_card::screen_height();
    const auto alert = screen_alert::plain(glass_w, glass_h, 0, 0);
    const int edge = alert.button_inset, widest = std::max(0, glass_w - 2 * edge);
    const bool page = wide == tessera::PopupWidth::PAGE;
    const int tallest =
        std::max(0, page ? glass_h - 2 * edge
                         : std::min(glass_h - 2 * edge, std::max(::ui::px(large ? 480 : 300), glass_h * 3 / 5)));
    this->card_w = page                                ? std::min(widest, std::max(::ui::mm(150), glass_w * 4 / 5))
                   : wide == tessera::PopupWidth::WIDE ? widest
                                                       : std::min(std::max(alert.card_w, glass_w * 2 / 5), widest);
    this->pad = ::ui::px(large ? 22 : 16);
    this->width = std::max(1, this->card_w - 2 * this->pad - 2);
    this->height = std::max(1, tallest - 2 * this->pad - 2);
  }
};

// The dim over the page. Hidden until the popup has made its parts, so LVGL draws no dim over the whole glass:
// screen_motion::show lays it.
static lv_obj_t *popup_scrim() {
  auto *scrim = kit::page(lv_layer_top(), kit::NONE);
  lv_obj_add_flag(scrim, LV_OBJ_FLAG_HIDDEN);
  rt::set_number(scrim, LV_STYLE_BG_OPA, LV_OPA_60);  // the alert's scrim (alert_overlay: 60 %)
  kit::taps(scrim, popup_beside);
  return scrim;
}

// The card, dressed as the alert's. The room inside its edge (the alert's icon stands as far in) takes no tap itself: a
// tap on the popup's own parts reaches the card, unless the plugin made one of them clickable.
static lv_obj_t *popup_card(lv_obj_t *scrim, const PopupShape &shape) {
  auto *card = kit::room(scrim);
  lv_obj_set_width(card, shape.card_w);
  lv_obj_set_height(card, LV_SIZE_CONTENT);
  lv_obj_center(card);
  lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
  rt::set_number(card, LV_STYLE_BG_OPA, LV_OPA_COVER);
  rt::set_number(card, LV_STYLE_BORDER_WIDTH, 1);
  rt::set_number(card, LV_STYLE_BORDER_OPA, LV_OPA_COVER);
  rt::set_number(card, LV_STYLE_RADIUS,
                 rt::alert_parts.card ? lv_obj_get_style_radius(rt::alert_parts.card, LV_PART_MAIN) : 18);
  for (auto side : {LV_STYLE_PAD_TOP, LV_STYLE_PAD_BOTTOM, LV_STYLE_PAD_LEFT, LV_STYLE_PAD_RIGHT})
    rt::set_number(card, side, shape.pad);
  kit::taps(card, popup_tap);
  return card;
}

// The close key: the round key of every card's top bar (detail_bar::key, its size and paint), with the close glyph, in
// the room's top right corner, as far from the card's top and side as the room is, so a part of the popup's own of the
// key's size in the room's top left corner (a disc, an icon) stands on the same line; it floats over the room.
static lv_obj_t *popup_close_make(lv_obj_t *card, int size) {
  auto *key = kit::key(card, {.at = {0, 0, size, size}, .icon = CLOSE_GLYPH, .on_tap = popup_close_key});
  lv_obj_add_flag(key, LV_OBJ_FLAG_FLOATING);
  lv_obj_align(key, LV_ALIGN_TOP_RIGHT, 0, 0);
  return key;
}

static void popup_reach(lv_event_t *e) {
  lv_event_set_ext_draw_size(e, static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))));
}

// The room the plugin makes its parts in. A part that moves (a ripple, a turning ring) may reach over its edge into the
// card's: only its layout counts. LVGL draws a child over its parent's edge only as far as the parent's own drawing
// reaches out, so the room says it reaches as far as the card's edge.
static lv_obj_t *popup_room(lv_obj_t *card, const PopupShape &shape) {
  auto *room = kit::room(card);
  lv_obj_set_width(room, shape.width);
  lv_obj_set_height(room, LV_SIZE_CONTENT);
  lv_obj_add_flag(room, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  lv_obj_add_event_cb(room, popup_reach, LV_EVENT_REFR_EXT_DRAW_SIZE,
                      reinterpret_cast<void *>(static_cast<intptr_t>(shape.pad)));
  lv_obj_refresh_ext_draw_size(room);
  rt::set_number(room, LV_STYLE_MAX_HEIGHT, shape.height);
  return room;
}

// The plugin's popup, once the one before it is gone. The popup shown now goes first: another plugin's hears
// on_dismiss, this plugin's own was replaced by its plugin. And whatever that on_dismiss showed in its place, as this
// one is the popup asked for last; and one that `make` showed itself.
static std::unique_ptr<tessera::Popup> popup_made(const tessera::Plugin *plugin,
                                                  const std::function<tessera::Popup *()> &make) {
  if (popup_open) popup_end(popup_open->plugin != plugin, "another popup");
  popup_end(false, "another popup");
  ++popup_calling;
  std::unique_ptr<tessera::Popup> popup(make());
  --popup_calling;
  popup_end(false, "another popup");
  popup_bury();
  return popup;
}

bool popup_show(const tessera::Plugin *plugin, std::function<tessera::Popup *()> make, tessera::PopupWidth wide,
                const std::string &popup_key) {
  if (!plugin || !make) return false;
  // The tile or the card whose call this is: the popup hears that tile's data (0.31).
  const int from = making ? static_cast<int>(making->index) : calling && shown ? shown->tile : -1;
  // A dark screen lights up first, as tessera::wake does (a lit one counts its standby time from now): a popup is
  // something to see, so it is no sensing and lights a standby by hand too (screen_standby.h).
  if (plugin_host::wake) plugin_host::wake(std::string("plugin ") + plugin->plugin_id(), false);
  auto popup = popup_made(plugin, make);
  if (!popup) return false;
  const PopupShape shape(wide);
  const auto bar = detail_bar::metrics();
  auto *open = new OpenPopup();
  open->popup = std::move(popup);
  open->plugin = plugin;
  open->dark = theme::dark;
  open->key = popup_key;
  open->tile = from;
  open->scrim = popup_scrim();
  open->card = popup_card(open->scrim, shape);
  popup_paint(*open);
  open->close = popup_close_make(open->card, bar.key);
  open->room = popup_room(open->card, shape);
  popup_open = open;
  const tessera::PopupContext context{open->room, shape.width, shape.height, bar.key, bar.key + bar.gap};
  if (!popup_call(open, [&](tessera::Popup &p) { p.open(context); })) return true;
  if (!popup_state(open)) return true;
  // Where the close key stands once the card is as high as what the popup made, for the log (and the render's taps).
  lv_obj_update_layout(open->scrim);
  if (glass_owner::the().claim(glass_owner::View::POPUP)) screen_motion::show(open->scrim, open->card);
  lv_area_t key;
  lv_obj_get_coords(open->close, &key);
  ESP_LOGI("plugins", "Popup of %s shows, %dx%d, close key at %d,%d", plugin->plugin_id(), shape.width, shape.height,
           (int) (key.x1 + key.x2) / 2, (int) (key.y1 + key.y2) / 2);
  popup_call(open, [](tessera::Popup &p) { p.on_tick(rt::now_epoch()); });
  return true;
}

void popup_turn(bool on) {
  if (!popup_open) return;
  if (on) screen_motion::show(popup_open->scrim, popup_open->card);
  else lv_obj_add_flag(popup_open->scrim, LV_OBJ_FLAG_HIDDEN);
}

void popup_close(const tessera::Plugin *plugin) {
  if (popup_open && popup_open->plugin == plugin) popup_end(false, "closed by its plugin");
}

bool popup_of(const tessera::Plugin *plugin) { return popup_open && popup_open->plugin == plugin; }

// Every 250 ms: its own interval, after a change of the look its colours and on_theme.
static void popup_interval(uint32_t now_ms) {
  OpenPopup *open = popup_open;
  if (!open) return;
  if (open->dark != theme::dark) {
    open->dark = theme::dark;
    popup_paint(*open);
    plugin_dress::paint(open->room);
    if (!popup_call(open, [](tessera::Popup &p) { p.on_theme(); })) return;
  }
  popup_call(open, [&](tessera::Popup &p) { p.on_interval(now_ms); });
}

static void popup_tick(uint32_t epoch) {
  OpenPopup *open = popup_open;
  if (!open || !popup_state(open)) return;
  popup_call(open, [&](tessera::Popup &p) { p.on_tick(epoch); });
}

// ---- Pictures in places that are not a tile's: a card's, a popup's, a screensaver's (plugin API 0.13, 0.14, 0.27)
// ---- All three go one way. The places lay out in a room of their own; one question covers every place (the atlas of
// their frames from the room's top left, tile_picture::set_parts), the app fetches each address within the manifest's
// rights and paints the frames, the loader downloads it as the media card's cover goes (Rank::CARD, the full view's
// slot), and the store keeps it beside the page's pictures. When the card, the popup or the saver goes, its picture
// goes with it, as a tile's goes with its tile. What differs between them is a PictureSide: the loader's owner, the
// kind of question and its answer, and the count its questions are numbered by. Each is an owner of the loader of its
// own, so a popup over a card leaves the card's pictures where they are.
struct PictureSide {
  picture_loader::Owner owner;
  picture_question::Owner asks;  // PLUGIN_CARD for a card and a popup, PLUGIN_SAVER for a screensaver
  const char *answer;            // the answer's kind ("pcard", "psaver")
  const char *what;              // for the log
  uint32_t *count;               // the questions' count: cards and popups share one, so an answer finds its asker
  uint32_t asked = 0;            // the number of the last question; its answer carries it
};

static uint32_t card_count = 0, saver_count = 0;
static PictureSide card_side{
    {picture_loader::Kind::CARD, 1}, picture_question::Owner::PLUGIN_CARD, "pcard", "card", &card_count};
static PictureSide saver_side{
    {picture_loader::Kind::CARD, 2}, picture_question::Owner::PLUGIN_SAVER, "psaver", "screensaver", &saver_count};
static PictureSide popup_side{
    {picture_loader::Kind::CARD, 3}, picture_question::Owner::PLUGIN_CARD, "pcard", "popup", &card_count};

// What came of each place's picture, told to the plugin one place at a time through its own guard (`tell`: call,
// popup_call, saver_call), which says whether the card, popup or saver is still open afterwards. One that closed itself
// in on_picture hears nothing more, and its places are not read again: they went with it.
template <typename Tell>
static void pictures_tell(std::vector<Place> &places, tessera::PictureState state, Tell &&tell) {
  const bool shown_state = state == tessera::PictureState::SHOWN;
  for (size_t i = 0; i < places.size(); ++i) {  // by index: a place made in on_picture is added to the end
    Place &p = places[i];
    if (!p.place || p.url.empty() || p.on_sd() || p.laid != shown_state || p.told == static_cast<int8_t>(state))
      continue;
    p.told = static_cast<int8_t>(state);
    lv_obj_t *place = p.place;
    if (!tell([place, state](auto &plugin) { plugin.on_picture(place, state); })) return;
  }
}

// The places' picture onto them, when it is the one they want now (`key`). Until the next is here they keep the one
// they show of the same layout (a card that steps to the next item), as a tile's do. The plugin hears of it last.
template <typename Tell>
static void pictures_show(const PictureSide &side, lv_obj_t *room, std::vector<Place> &places, const std::string &key,
                          const std::string &name, Tell &&tell) {
  lv_image_dsc_t *src = rt::picture_of(key);
  if (!src) return;
  if (src != drawn(places)) slide_back(places);
  lay(room, places, src);
  ESP_LOGI("picture", "%s %s: its pictures are shown", side.what, name.c_str());
  pictures_tell(places, tessera::PictureState::SHOWN, tell);
}

template <typename Tell>
static void pictures_missing(std::vector<Place> &places, picture_loader::Outcome outcome, Tell &&tell) {
  pictures_tell(places, missing_of(outcome), tell);
}

// What the places want this round. `ask` is their question (tile_picture::Ask, its parts measured), `key` and `tag` the
// loader's, `entity` the entity the app reads the pictures of ("" for none). `show` lays a picture the store has
// already and tells the plugin; `here` says whether the same card, popup or saver is still open after that (it may
// close itself in on_picture): the one place that guard lives. `done` places or tells what is missing when a download
// ends.
static void pictures_want(PictureSide &side, std::string &art_key, const tile_picture::Ask &ask, const std::string &key,
                          const std::string &tag, const std::string &entity, const std::function<void()> &show,
                          const std::function<bool()> &here, std::function<void(picture_loader::Outcome)> done) {
  if (key != art_key) {
    art_key = key;
    if (rt::picture_of(key)) show();
    if (!here() || art_key != key) return;
  }
  picture_loader::Want want;
  want.key = key;
  want.tag = tag;
  want.slot = picture_loader::Slot::FULL;
  want.rank = picture_loader::Rank::CARD;
  want.drawn = true;  // the app fetches them: an answer without a picture (a slow host) is asked again, later each time
  PictureSide *s = &side;
  want.ask = [s, ask, entity] {
    if (rt::inbox.empty() || !esphome::api::global_api_server) return;
    auto q = tile_picture::question(ask, s->asks, ask.entity, entity);
    q.cap = rt::picture_cap().bytes;
    s->asked = ++*s->count;
    rt::picture_ask(q, s->answer, ask.entity, s->asked);
    ESP_LOGI("camera", "asked for the pictures of the %s %s", s->what, ask.entity.c_str());
  };
  want.done = std::move(done);
  rt::loader.want(side.owner, std::move(want));
}

// No place with an address now (it took its picture away): its last picture goes.
static void pictures_none(PictureSide &side, std::string &art_key) {
  if (art_key.empty()) return;
  rt::loader.release(side.owner);
  art_key.clear();
}

// The card, popup or saver goes: its places let go of their picture and the loader of its question, so the store frees
// it.
static void pictures_end(PictureSide &side, std::vector<Place> &places, std::string &art_key) {
  for (auto &p : places) place_clear(p);
  if (art_key.empty()) return;
  rt::loader.release(side.owner);
  art_key.clear();
  rt::pictures_collect();
}

// Measured into a question: the places' frames over `ground` (the colour behind their corners), drawn in `dark`.
static bool pictures_ask(lv_obj_t *room, std::vector<Place> &places, uint32_t ground, bool dark,
                         const std::string &name, size_t index, tile_picture::Ask &a) {
  std::vector<tile_picture::Part> parts;
  std::vector<Place *> owners;
  measure(room, places, parts, owners);
  if (parts.empty()) return false;
  tile_picture::set_parts(a, std::move(parts), ground, rt::picture_cap());
  a.index = index;
  a.entity = name;
  a.dark = dark;
  return true;
}

// ---- A card's pictures (0.13): over the page's ground ----
static void card_place(OpenCard &open) {
  pictures_show(card_side, open.room, open.places, open.art_key, open.key,
                [&open](auto &&on) { return call(&open, on); });
}

static void card_missing(OpenCard &open, picture_loader::Outcome outcome) {
  pictures_missing(open.places, outcome, [&open](auto &&on) { return call(&open, on); });
}

// ---- A popup's pictures (0.27) ----
// A popup shown with its id of the manifest's `popups` lays out places as a card does, and they are asked for the same
// way: a card's question of the key plugin:<plugin>.<popup id>, which the app answers within the rights the manifest
// gives that popup (its `pictures`, the hosts of permissions.network), as `pcard`. The popup lies on the alert's raised
// card, so that is the colour behind its pictures' corners. A popup without an id has no pictures.
static void popup_place(OpenPopup &open) {
  pictures_show(popup_side, open.room, open.places, open.art_key, open.key,
                [&open](auto &&on) { return popup_call(&open, on); });
}

static void popup_missing(OpenPopup &open, picture_loader::Outcome outcome) {
  pictures_missing(open.places, outcome, [&open](auto &&on) { return popup_call(&open, on); });
}

static void popup_picture_want() {
  OpenPopup *open = popup_open;
  if (!open || open->key.empty() || !open->room || !rt::tile_pictures_supported() || !rt::tiles_seen()) return;
  lv_obj_update_layout(open->scrim);
  tile_picture::Ask a;
  if (!pictures_ask(open->room, open->places, theme::hex(theme::RAISED), theme::dark, open->key, 0, a)) {
    pictures_none(popup_side, open->art_key);
    return;
  }
  const std::string key = tile_picture::card_key(a, open->key, std::string());
  pictures_want(
      popup_side, open->art_key, a, key, tile_picture::card_tag(a.entity), std::string(),
      [open] { popup_place(*open); }, [open, key] { return popup_open == open && open->art_key == key; },
      [](picture_loader::Outcome o) {
        if (!popup_open) return;
        if (rt::shows(o)) popup_place(*popup_open);
        else popup_missing(*popup_open, o);
      });
}

static void popup_pictures_end(OpenPopup &open) { pictures_end(popup_side, open.places, open.art_key); }

void card_picture_want() {
  popup_picture_want();
  OpenCard *open = shown;
  if (!open || !open->room || !rt::tile_pictures_supported()) return;
  // Not while the screen is dark: what it wants waits, and a download of it breaks off (not wanted this round).
  if (!rt::tiles_seen()) return;
  tile_picture::Ask a;
  if (!pictures_ask(open->room, open->places, theme::hex(theme::PAGE), theme::dark, open->key,
                    open->tile >= 0 ? static_cast<size_t>(open->tile) : 0, a)) {
    pictures_none(card_side, open->art_key);
    return;
  }
  const std::string key = tile_picture::card_key(a, open->key, open->entity);
  pictures_want(
      card_side, open->art_key, a, key, tile_picture::card_tag(open->key), open->entity, [open] { card_place(*open); },
      [open, key] { return shown == open && open->art_key == key; },
      [](picture_loader::Outcome o) {
        if (!shown) return;
        if (rt::shows(o)) card_place(*shown);
        else card_missing(*shown, o);
      });
}

void card_picture_answer(const std::string &card, const std::string &url, uint32_t number) {
  // A popup's (0.27): the same answer, by its own key and question.
  if (popup_open && card == popup_open->key && number == popup_side.asked) {
    if (url.empty()) ESP_LOGI("picture", "popup %s: no pictures now", card.c_str());
    rt::loader.answer(tile_picture::card_tag(card), url, esphome::millis());
    return;
  }
  if (!shown || card != shown->key || number != card_side.asked) return;
  if (url.empty()) ESP_LOGI("picture", "card %s: no pictures now", card.c_str());
  rt::loader.answer(tile_picture::card_tag(card), url, esphome::millis());
}

bool card_question(uint32_t number) {
  return (shown && number == card_side.asked) || (popup_open && !popup_open->key.empty() && number == popup_side.asked);
}

static bool saver_draws(const void *picture);
static void saver_letgo(const void *download);
// The open card's places, and a screensaver's (plugin API 0.14): the store frees nothing either draws.
bool card_draws(const void *picture) {
  return (shown && draws(shown->places, picture)) || (popup_open && draws(popup_open->places, picture)) ||
         saver_draws(picture);
}

void card_letgo(const void *download) {
  saver_letgo(download);
  if (popup_open && download)
    for (auto &p : popup_open->places)
      if (p.image && rt::draws(p.image, static_cast<const lv_image_dsc_t *>(download))) place_clear(p);
  if (!shown || !download) return;
  for (auto &p : shown->places)
    if (p.image && rt::draws(p.image, static_cast<const lv_image_dsc_t *>(download))) place_clear(p);
}

// The card closes: its places let go of their picture and the loader of its question, so the store frees it now.
static void card_pictures_end(OpenCard &open) { pictures_end(card_side, open.places, open.art_key); }

// ---- A plugin's screensaver (plugin API 0.14, docs/PLUGINS.md "A screensaver") ----
// runtime_tiles shows the screensaver (saver_show, saver_hide, saver_sync); when the app's word names a plugin's saver
// this screen has, it hands the glass here. The saver draws in a stage over the whole glass, which stands still at 0,0,
// edge to edge. Its places for pictures are asked for as a card's are, with `saver` instead of `card`; the
// address "step:" is the step's own picture, which the app cuts to the place, and the key carries the step's
// mark of it, so the next cover or photo is another picture.
struct OpenSaver : tessera::InPsram {
  std::unique_ptr<tessera::Saver> saver;
  std::string key;
  tessera::SaverStep step = tessera::SaverStep::OWN;
  lv_obj_t *stage = nullptr;  // what the saver draws in (SaverContext::parent), a child of the glass rt made
  std::vector<Place> places;  // its places for pictures, in the order the saver made them
  std::string art_key;        // the picture its places want, "" for none
  roomy::Text data;           // the app's word for it ({"o", "x"}), as it came
  std::string mark, entity;   // the step's picture's mark (its `mark`), and the entity it belongs to (pictures)
  size_t state = 0;           // the data it was last given (a hash)
};

static OpenSaver *saver_open = nullptr;
static std::vector<Place> *saver_places() { return saver_open ? &saver_open->places : nullptr; }
static int saver_calling = 0;
static bool saver_gone = false;  // saver_hide during one of its own calls: deleted once that call returns
static void saver_end();
template <typename Run>
static void saver_call(Run &&run) {
  if (!saver_open) return;
  ++saver_calling;
  std::vector<Place> *had = placing;
  placing = &saver_open->places;  // a place the saver makes in this call is its own (ui::picture)
  // The dark look in every call of a saver, whatever the screen's (plugin_api.h): its roles are white on black. A
  // scope, so a call that ends early still gives the look back. LookScope takes "the other look than the screen's": the
  // other one exactly when the screen is light, so !screen_dark is dark in either case.
  {
    theme::LookScope look(!theme::screen_dark);
    run(*saver_open->saver);
  }
  placing = had;
  --saver_calling;
  if (!saver_calling && saver_gone) saver_end();
}

constexpr int SAVER_TOUCH = 400000;  // the touch guard's keys of a saver's parts, apart from tiles' and cards'

bool saver_known(const std::string &key) {
  for (const auto &type : tessera::saver_types())
    if (type.key == key && type.make) return true;
  return false;
}

bool saver_backdrop(const std::string &key) {
  for (const auto &type : tessera::saver_types())
    if (type.key == key) return type.plugin->backdrop(type.id);
  return false;
}

static const char *step_name(tessera::SaverStep step) {
  switch (step) {
    case tessera::SaverStep::CLOCK: return "clock";
    case tessera::SaverStep::MEDIA: return "media";
    case tessera::SaverStep::PHOTOS: return "photos";
    default: return "own";
  }
}

// What the saver draws from: the app's `x`, with the wish of a finger on the player in front (rt::saver_wish), so a
// face's play key turns at once as Tessera's own does.
static void saver_feed(bool force) {
  OpenSaver *open = saver_open;
  if (!open) return;
  JsonDocument doc(&json_memory);
  if (open->data.empty() || deserializeJson(doc, open->data.data(), open->data.size())) doc.to<JsonObject>();
  JsonObject x = doc["x"].is<JsonObject>() ? doc["x"].as<JsonObject>() : doc["x"].to<JsonObject>();
  if (open->step == tessera::SaverStep::MEDIA && rt::saver_now.kind == "media") {
    x["state"] = rt::saver_now.state;
    x["muted"] = rt::saver_now.muted;
  }
  open->mark = x["mark"].is<const char *>() ? x["mark"].as<std::string>() : std::string();
  open->entity = x["entity"].is<const char *>() ? x["entity"].as<std::string>() : std::string();
  roomy::Text fed;
  serializeJson(x, fed);
  const size_t state = hash(fed);
  if (!force && state == open->state) return;
  open->state = state;
  saver_call([&](tessera::Saver &saver) { saver.on_state(x); });
}

void saver_show(lv_obj_t *root, const std::string &key, const roomy::Text &data, int level, bool night) {
  saver_hide();
  const tessera::SaverType *type = nullptr;
  for (const auto &t : tessera::saver_types())
    if (t.key == key) type = &t;
  if (!type || !type->make || !root) return;
  const auto make = type->make;  // a copy: the plugin may register while it is made
  const tessera::SaverStep step = type->step;
  ++saver_calling;
  std::unique_ptr<tessera::Saver> saver(make());
  --saver_calling;
  if (!saver) return;
  auto *open = new OpenSaver();
  open->saver = std::move(saver);
  open->key = key;
  open->step = step;
  open->data = data;
  open->stage = kit::room(root);
  const int width = overlay_card::screen_width(), height = overlay_card::screen_height();
  lv_obj_set_size(open->stage, width, height);
  saver_open = open;
  saver_gone = false;
  JsonDocument doc(&json_memory);
  if (data.empty() || deserializeJson(doc, data.data(), data.size())) doc.to<JsonObject>();
  JsonObjectConst options = doc["o"].is<JsonObject>() ? doc["o"].as<JsonObjectConst>() : JsonObjectConst();
  tessera::SaverContext context{open->stage, width,  height, step, static_cast<uint8_t>(std::clamp(level, 1, 100)),
                                night,       options};
  ESP_LOGI("plugins", "screensaver %s (%s) on the glass", key.c_str(), step_name(step));
  saver_call([&](tessera::Saver &s) { s.show(context); });
  saver_feed(true);
  saver_call([](tessera::Saver &s) { s.on_tick(rt::now_epoch()); });
}

void saver_state(const roomy::Text &data) {
  if (!saver_open || data == saver_open->data) return;
  saver_open->data = data;
  saver_feed(false);
}

void saver_refresh() { saver_feed(false); }

static void saver_end() {
  OpenSaver *open = saver_open;
  saver_open = nullptr;
  saver_gone = false;
  if (!open) return;
  pictures_end(saver_side, open->places, open->art_key);
  ++saver_calling;
  open->saver.reset();  // its parts are the stage's children, deleted with the glass by runtime_tiles
  --saver_calling;
  delete open;
}

void saver_hide() {
  if (!saver_open) return;
  ESP_LOGI("plugins", "screensaver %s leaves the glass", saver_open->key.c_str());
  if (saver_calling) {
    saver_gone = true;
    return;
  }
  saver_end();
}

static void saver_tick(uint32_t epoch) {
  if (!saver_open) return;
  saver_call([&](tessera::Saver &s) { s.on_tick(epoch); });
}

// A tap or a hold on a part the saver made with ui::takes_taps: the guard every key passes, the screen stays in
// standby.
static uint32_t saver_pressed = 0;
static void saver_touch(lv_event_t *event) {
  auto *part = static_cast<lv_obj_t *>(lv_event_get_current_target(event));
  const auto code = lv_event_get_code(event);
  const uint32_t now = esphome::millis();
  if (!saver_open) return;
  if (code == LV_EVENT_PRESSED) {
    saver_pressed = now ? now : 1;
    return;
  }
  lv_point_t at{-1, -1};
  if (!rt::finger_at(at)) at = {-1, -1};
  const int spot = static_cast<int>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
  if (code == LV_EVENT_PRESSING) {
    if (!saver_pressed || now - saver_pressed < rt::SAVER_MUTE_HOLD_MS) return;
    saver_pressed = 0;  // this contact is used up: its release taps nothing
    if (!rt::allowed(now, SAVER_TOUCH + 2 * spot + 1, "plugin screensaver hold")) return;
    tapped = {at.x, at.y};
    saver_call([](tessera::Saver &s) { s.on_hold(); });
    return;
  }
  if (!saver_pressed) return;  // the hold took it
  saver_pressed = 0;
  if (!rt::allowed(now, SAVER_TOUCH + 2 * spot, "plugin screensaver")) return;
  (void) part;
  tapped = {at.x, at.y};
  saver_call([](tessera::Saver &s) { s.on_tap(); });
}

// ---- A screensaver's pictures (0.14), the way a card's go: drawn in the dark look over the camera page's ground ----
static void saver_place(OpenSaver &open) {
  OpenSaver *self = &open;
  pictures_show(saver_side, open.stage, open.places, open.art_key, open.key, [self](auto &&on) {
    saver_call(on);
    return saver_open == self && !saver_gone;
  });
}

static void saver_missing(OpenSaver &open, picture_loader::Outcome outcome) {
  OpenSaver *self = &open;
  pictures_missing(open.places, outcome, [self](auto &&on) {
    saver_call(on);
    return saver_open == self && !saver_gone;
  });
}

void saver_picture_want() {
  OpenSaver *open = saver_open;
  if (!open || !open->stage || !rt::tile_pictures_supported()) return;
  tile_picture::Ask a;
  if (!pictures_ask(open->stage, open->places, theme::hex(theme::CAMERA_PAGE), true, open->key, 0, a)) {
    pictures_none(saver_side, open->art_key);
    return;
  }
  // The step's picture changes under the same address ("step:"): its mark is part of the key.
  const std::string key = "psaver|" + tile_picture::card_key(a, open->key, open->entity) + "|" + open->mark;
  const std::string entity = open->step == tessera::SaverStep::OWN ? open->entity : std::string();
  pictures_want(
      saver_side, open->art_key, a, key, "psaver|" + open->key, entity, [open] { saver_place(*open); },
      [open, key] { return saver_open == open && open->art_key == key; },
      [](picture_loader::Outcome o) {
        if (!saver_open) return;
        if (rt::shows(o)) saver_place(*saver_open);
        else saver_missing(*saver_open, o);
      });
}

void saver_picture_answer(const std::string &key, const std::string &url, uint32_t number) {
  if (!saver_open || key != saver_open->key || number != saver_side.asked) return;
  if (url.empty()) ESP_LOGI("picture", "screensaver %s: no pictures now", key.c_str());
  rt::loader.answer("psaver|" + key, url, esphome::millis());
}

bool saver_question(uint32_t number) { return saver_open && number == saver_side.asked; }
static bool saver_draws(const void *picture) { return saver_open && draws(saver_open->places, picture); }
static void saver_letgo(const void *download) {
  if (!saver_open || !download) return;
  for (auto &p : saver_open->places)
    if (p.image && rt::draws(p.image, static_cast<const lv_image_dsc_t *>(download))) place_clear(p);
}

// ---- Photos of the SD card (plugin API 0.33, docs/SD_CARD.md) ----
// A place with an address `sd:/...` is no part of its card's question: the board's slot reads and decodes the file
// beside the main loop (sd_files.h), one at a time, at exactly the place's size and with its corners, and the store
// keeps the result beside every other picture, within the same budget. So it needs neither the app nor the network, and
// the place keeps what it showed until the next is here, as every place does.
struct PhotoMade {
  std::shared_ptr<sd_files::Job> job;
  std::string key;
  bool wanted = false;  // this round: a place still shows this address
};

static PhotoMade photo_made;
// What did not come, with the card it was asked of: asked again only once a card came up anew.
static sd_files::Missed<tessera::PictureState> photos_missed;
static void photo_missed(const std::string &key, tessera::PictureState state, bool again = false) {
  photos_missed.add(key, sd_files::slot ? sd_files::slot->mounts() : 0, state, again, esphome::millis());
}

static void photo_make(const std::string &key, const std::string &path, const sd_files::Box &box) {
  auto job = std::make_shared<sd_files::Job>();
  job->kind = sd_files::Kind::PHOTO;
  job->path = path;
  job->box = box;
  job->done = [key](sd_files::Job &j) {
    photo_made = {};
    photos_missed.forget(key);
    if (j.outcome != sd_files::Outcome::DONE || !j.data) {
      photo_missed(
          key, j.outcome == sd_files::Outcome::MISSING ? tessera::PictureState::NONE : tessera::PictureState::FAILED,
          j.outcome == sd_files::Outcome::SHORT);
      return;
    }
#if LV_USE_IMAGE
    lv_image_dsc_t photo{};
    photo.header.magic = LV_IMAGE_HEADER_MAGIC;
    photo.header.cf = LV_COLOR_FORMAT_RGB565;
    photo.header.w = j.box.width;
    photo.header.h = j.box.height;
    photo.header.stride = j.box.width * 2;
    photo.data_size = j.size;
    photo.data = j.data;
    if (rt::pictures_kept() && rt::pictures.adopt(key, photo, esphome::millis())) {
      j.data = nullptr;  // the store's now
      return;            // the next round lays it on its place
    }
#endif
    photo_missed(key, tessera::PictureState::FAILED, true);  // the store had no room for it
  };
  photo_made = {job, key, true};
  sd_files::slot->submit(std::move(job));
}

static void photo_lay(Place &p, lv_image_dsc_t *src, const std::string &key) {
#if LV_USE_IMAGE
  if (!p.image) {
    p.image = lv_image_create(p.place);
    lv_obj_remove_flag(p.image, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_inner_align(p.image, LV_IMAGE_ALIGN_TOP_LEFT);
  }
  lv_anim_delete(p.place, nullptr);
  if (lv_obj_get_style_translate_x(p.place, LV_PART_MAIN)) lv_obj_set_style_translate_x(p.place, 0, 0);
  const std::string before = p.file_key;
  const int w = src->header.w, h = src->header.h;
  const auto change = [&] {
    lv_image_set_src(p.image, src);
    lv_image_set_offset_x(p.image, 0);
    lv_image_set_offset_y(p.image, 0);
    kit::place(p.image, {(lv_obj_get_width(p.place) - w) / 2, (lv_obj_get_height(p.place) - h) / 2, w, h});
    lv_obj_remove_flag(p.image, LV_OBJ_FLAG_HIDDEN);
    rt::set_number(p.place, LV_STYLE_BG_OPA, LV_OPA_TRANSP);
    lv_obj_invalidate(p.image);
  };
  // Only a photo that fills its place to the edge: what lies under a smaller one would come through (dissolve.h).
  if (p.dissolve_ms && w == lv_obj_get_width(p.place) && h == lv_obj_get_height(p.place))
    dissolve::run(p.place, lv_obj_get_parent(p.place), p.dissolve_ms, change);
  else change();
  p.laid = true;
  p.file_key = key;
  // The photo it showed goes now and not when the store runs full: a photo frame would fill it with photos gone by.
  if (!before.empty() && before != key) rt::picture_retire(before);
#else
  (void) p;
  (void) src;
  (void) key;
#endif
}

// One owner's places: what is here is laid, what is missing is asked for, and the plugin hears what came of each, as
// for every picture. `tell` says whether the owner is still there after its call.
template <typename Tell>
static void photos_want(std::vector<Place> &places, uint32_t ground, Tell &&tell) {
  for (size_t i = 0; i < places.size(); ++i) {  // by index: a place made in on_picture is added to the end
    Place &p = places[i];
    if (!p.on_sd() || !p.place || lv_obj_has_flag(p.place, LV_OBJ_FLAG_HIDDEN)) continue;
    lv_obj_update_layout(p.place);
    sd_files::Box box;
    const int width = lv_obj_get_width(p.place), height = lv_obj_get_height(p.place);
    if (width <= 0 || height <= 0) continue;
    // A place over the cap gets a smaller photo in its middle, as a piece of an atlas does.
    const int scale = picture_store::fit_scale(width, height, rt::picture_cap());
    box.width = std::max(1, picture_store::scaled(width, scale));
    box.height = std::max(1, picture_store::scaled(height, scale));
    box.radius = picture_store::scaled(std::min<int>(lv_obj_get_style_radius(p.place, LV_PART_MAIN), 4096), scale);
    box.contain = p.contain;
    box.by_shape = p.by_shape;
    box.ground = ground;
    char look[64];
    snprintf(look, sizeof look, "%dx%d|%d|%d|%06x|", box.width, box.height, box.radius,
             box.by_shape  ? 2
             : box.contain ? 1
                           : 0,
             (unsigned) ground);
    const std::string key = "sd|" + std::string(look) + p.url;
    if (key == photo_made.key) photo_made.wanted = true;
    lv_obj_t *place = p.place;
    tessera::PictureState state = tessera::PictureState::SHOWN;
    if (p.file_key != key) {
      const std::string path = sd_files::path_of(p.url);
      const auto card = sd_files::state();
      if (lv_image_dsc_t *src = rt::picture_of(key)) {
        photo_lay(p, src, key);
      } else if (const auto *missed =
                     photos_missed.find(key, sd_files::slot ? sd_files::slot->mounts() : 0, esphome::millis())) {
        state = *missed;
      } else if (!sd_files::path_ok(path) || (card != sd_files::State::READY && card != sd_files::State::STARTING)) {
        state = tessera::PictureState::NONE;
      } else {
        if (!photo_made.job) photo_make(key, path, box);
        continue;
      }
    }
    if (p.told == static_cast<int8_t>(state)) continue;
    p.told = static_cast<int8_t>(state);
    if (!tell([place, state](auto &plugin) { plugin.on_picture(place, state); })) return;
  }
}

static bool photos_on(const std::vector<Place> &places) {
  for (const auto &p : places)
    if (p.on_sd()) return true;
  return false;
}

void photo_picture_want() {
  if (!rt::tile_pictures_supported()) return;
  photo_made.wanted = false;
  if (OpenSaver *open = saver_open; open && photos_on(open->places))
    photos_want(open->places, theme::hex(theme::CAMERA_PAGE), [open](auto &&on) {
      saver_call(on);
      return saver_open == open && !saver_gone;
    });
  if (rt::tiles_seen()) {
    if (OpenPopup *open = popup_open; open && photos_on(open->places))
      photos_want(open->places, theme::hex(theme::RAISED), [open](auto &&on) { return popup_call(open, on); });
    if (OpenCard *open = shown; open && photos_on(open->places))
      photos_want(open->places, theme::hex(theme::PAGE), [open](auto &&on) { return call(open, on); });
    for (auto &w : rt::widgets) {
      if (!card_on(w) || !w.tile || w.index >= rt::model.count || lv_obj_has_flag(w.tile, LV_OBJ_FLAG_HIDDEN) ||
          !photos_on(card_on(w)->places))
        continue;
      Card *card = card_on(w);
      rt::CardScope look(w);
      const uint32_t ground = rt::card_behind(w, rt::model.tiles[w.index].transparent);
      photos_want(card->places, ground, [&w, card](auto &&on) {
        Making making_it(card, &w);
        on(*card->tile);
        return card_on(w) == card;
      });
    }
  }
  // Nothing shows it any more (the saver went, the plugin is at the next photo): what is still on its way is dropped.
  if (photo_made.job && !photo_made.wanted) {
    photo_made.job->dropped = true;
    photo_made = {};
  }
}

bool tap_action(size_t index) {
  if (index >= rt::model.count) return false;
  const auto &t = rt::model.tiles[index];
  for (const auto &action : tessera::tap_actions())
    if (action.key == t.tap && action.run) {
      // The action and the tile's words are copies: what the action does (a layout it asks for, an action it adds)
      // may move the list it came from, or the tile.
      const auto run = action.run;
      const std::string entity = t.entity, name = t.name;
      tessera::TapContext context{entity.c_str(), name.c_str(), static_cast<int>(index)};
      run(context);
      return true;
    }
  return false;
}

// ---- The plugins' pages on the settings page ----
// Built once: the rows point into these, so nothing here moves afterwards.
struct SettingsStore {
  std::vector<std::unique_ptr<tessera::SettingsPage>> pages;  // what each plugin added
  std::vector<std::unique_ptr<std::vector<settings_screen::Row>>> rows;
  std::vector<std::unique_ptr<std::vector<const char *>>> options;
  std::vector<std::unique_ptr<settings_screen::Own>> owns;       // each plugin row's words and functions
  std::vector<std::pair<tessera::Plugin *, std::string>> cards;  // a card row: its plugin and card
};

static SettingsStore &settings_store() {
  static SettingsStore store;
  return store;
}

using PluginPage = std::pair<tessera::Plugin *, tessera::SettingsPage *>;

static settings_screen::Own *new_own(const char *words = nullptr) {
  auto &owns = settings_store().owns;
  owns.push_back(std::make_unique<settings_screen::Own>());
  if (words) owns.back()->words = words;
  return owns.back().get();
}

// Asks every plugin for its page; one that has nothing to set has none.
static std::vector<PluginPage> ask_settings() {
  std::vector<PluginPage> added;
  for (auto *p : tessera::plugins()) {
    auto page = std::make_unique<tessera::SettingsPage>();
    if (!p->settings(*page) || page->items.empty()) continue;
    if (page->title.empty()) page->title = *p->text("name") ? p->text("name") : p->plugin_id();
    if (page->icon.empty()) page->icon = "\U000F0A66";
    added.push_back({p, page.get()});
    settings_store().pages.push_back(std::move(page));
  }
  return added;
}

// The list of plugins: one row per plugin, opening its page. In the colour of the Plugins part: a plugin's row is one
// of its rows, as in the app.
static void settings_list(const std::vector<PluginPage> &added) {
  auto list = std::make_unique<std::vector<settings_screen::Row>>();
  for (size_t i = 0; i < added.size(); ++i) {
    settings_screen::Row row{};
    row.kind = settings_screen::Kind::page;
    row.own = new_own(added[i].second->title.c_str());
    row.icon = added[i].second->icon.c_str();
    row.tone = settings_screen::Tone::plugins;
    row.opens = static_cast<uint8_t>(settings_screen::PLUGINS_PAGE + 1 + i);
    list->push_back(row);
  }
  // A page is a uint8_t of rows and pages beside the plugins' own: past that a plugin's page is out of reach. The pager
  // shows any number below it (settings_screen::paginate).
  constexpr size_t MOST = settings_screen::BOARD_PAGE - settings_screen::PLUGINS_PAGE - 1;
  if (list->size() > MOST)
    ESP_LOGW("plugins", "%u plugins have settings; the settings page lists the first %u", (unsigned) list->size(),
             (unsigned) MOST);
  settings_screen::plugin_pages.push_back({screen_text::txt::settings_plugins, list->data(),
                                           static_cast<uint8_t>(std::min<size_t>(list->size(), MOST)), 0, nullptr});
  settings_store().rows.push_back(std::move(list));
}

using SettingsItem = tessera::SettingsPage::Item;

// What a row asks, by the kind of the plugin's item.
static void settings_kind(settings_screen::Row &row, settings_screen::Own &own, const SettingsItem &item) {
  using settings_screen::Kind;
  switch (item.kind) {
    case SettingsItem::TOGGLE: row.kind = Kind::toggle; break;
    case SettingsItem::NUMBER:
      row.kind = Kind::number;
      row.low = item.low;
      row.high = item.high;
      row.step = item.step;
      row.unit = item.unit.c_str();
      break;
    case SettingsItem::CHOICE: {
      row.kind = Kind::choice;
      auto words = std::make_unique<std::vector<const char *>>();
      for (auto &option : item.options) words->push_back(option.c_str());
      row.options = words->data();
      row.option_count = static_cast<uint8_t>(std::min<size_t>(words->size(), 255));
      settings_store().options.push_back(std::move(words));
      break;
    }
    case SettingsItem::ACTION:
    case SettingsItem::CARD:
      row.kind = Kind::action;
      row.icon = item.icon.c_str();
      if (!item.confirm.empty()) own.confirm = item.confirm.c_str();
      break;
    case SettingsItem::INFO: row.kind = Kind::info; break;
    case SettingsItem::GROUP: row.kind = Kind::group; break;
  }
}

// The item's functions as the settings page calls them: plain ones that get the item back.
static void settings_calls(settings_screen::Own &own, SettingsItem &item) {
  own.ctx = &item;
  own.read = [](void *c) -> int32_t {
    auto *i = static_cast<SettingsItem *>(c);
    return i->read ? i->read() : 0;
  };
  own.write = [](void *c, int32_t v) {
    auto *i = static_cast<SettingsItem *>(c);
    if (i->write) i->write(v);
  };
  own.run = [](void *c) {
    auto *i = static_cast<SettingsItem *>(c);
    if (i->run) i->run();
  };
  if (item.text) own.text = [](void *c) -> std::string { return static_cast<SettingsItem *>(c)->text(); };
  if (item.active) own.active = [](void *c) { return static_cast<SettingsItem *>(c)->active(); };
}

static settings_screen::Row settings_row(tessera::Plugin *plugin, SettingsItem &item) {
  settings_screen::Row row{};
  auto *own = new_own(item.label.c_str());
  settings_kind(row, *own, item);
  if (item.kind == SettingsItem::CARD) {
    settings_store().cards.push_back({plugin, item.card});
    item.run = [plugin, card = item.card]() {
      settings_screen::close();
      tessera::open_card(plugin->plugin_id(), card.c_str());
    };
  }
  settings_calls(*own, item);
  row.own = own;
  return row;
}

static void settings_page(tessera::Plugin *plugin, tessera::SettingsPage *page) {
  constexpr size_t MOST = 255;  // a page counts its rows in a uint8_t
  auto rows = std::make_unique<std::vector<settings_screen::Row>>();
  for (auto &item : page->items) {
    if (rows->size() == MOST) {
      ESP_LOGW("plugins", "%s added %u settings rows; the page shows the first 255", plugin->plugin_id(),
               (unsigned) page->items.size());
      break;
    }
    rows->push_back(settings_row(plugin, item));
  }
  // The plugin's own summary under its name in the list (0.32), or the rule every page follows.
  settings_screen::Own *said = nullptr;
  if (page->summary) {
    said = new_own();
    said->ctx = page;
    said->text = [](void *c) -> std::string { return static_cast<tessera::SettingsPage *>(c)->summary(); };
  }
  settings_screen::plugin_pages.push_back({0, rows->data(), static_cast<uint8_t>(rows->size()),
                                           settings_screen::PLUGINS_PAGE, page->title.c_str(), nullptr, said});
  settings_store().rows.push_back(std::move(rows));
}

static void build_settings() {
  const auto added = ask_settings();
  if (added.empty()) return;
  settings_list(added);
  for (auto &[plugin, page] : added) settings_page(plugin, page);
}

static header_bar::Shown bar_item(const std::string &key) {
  header_bar::Shown shown;
  auto &items = tessera::bar_items();
  for (size_t i = 0; i < items.size(); ++i)
    if (items[i].key == key && items[i].read) {
      const auto read = items[i].read;  // a copy: a plugin that adds an item while it reads moves the list
      const tessera::BarItem now = read();
      shown.shown = now.shown && (now.icon || !now.text.empty());
      shown.icon = now.icon && rt::has_icon_glyph(now.icon) ? now.icon : 0;
      // At most the bar's bytes and never half a character, as runtime_tiles::string cuts what the app sends.
      size_t size = std::min(now.text.size(), header_bar::TEXT_BYTES);
      while (size > 0 && size < now.text.size() && (static_cast<unsigned char>(now.text[size]) & 0xC0) == 0x80) --size;
      shown.text = now.text.substr(0, size);
      shown.has_color = tessera::tone_color(now.tone, shown.color);
      break;
    }
  return shown;
}

void message(const std::string &plugin, JsonObjectConst body) {
  for (auto *p : tessera::plugins())
    if (plugin == p->plugin_id()) {
      // An action of an automation is no answer to a send(): it carries no number.
      if (body["action"].is<const char *>() && body["re"].isNull()) p->on_action(body["action"], body["data"]);
      else p->on_message(body);
    }
}

// The plugins' moments start once ESPHome has set up every component, not at on_boot. packages/core.yaml calls ready()
// in on_boot at priority -100, the setup priority LATE that a plugin with hardware of its own takes as well (a sound, a
// camera, a microphone), and ESPHome sets up the components of one priority in the order they were registered: the
// on_boot automation is registered before any plugin's component (ESPHome generates automations before components), so
// on_ready() and settings() ran before such a plugin's setup(), where it adds its tiles, cards and items. The first
// tick after setup (every 250 ms) starts them instead; until then no moment reaches a plugin, on_interval included,
// which a slow component could otherwise call during setup.
static bool asked = false, started = false;
static void start() {
  started = true;
  header_bar::plugin_item = bar_item;
  // The plugins in the screen's moments (screen_hooks.h), beside the board's own features: a card of a plugin counts as
  // away from page 1, as a camera full screen does, so Back to page 1 closes it in time.
  screen_hooks::cards_closed().push_back([]() {
    for (auto *p : tessera::plugins()) p->on_cards_closed();
  });
  screen_hooks::alert_show().push_back([]() {
    for (auto *p : tessera::plugins()) p->on_alert();
  });
  // Feedback the moment a finger lands or a value under it steps (touch_feedback.h), heard by the plugins only.
  touch_feedback::pressed().push_back([]() {
    for (auto *p : tessera::plugins()) p->on_press();
  });
  touch_feedback::stepped().push_back([](const touch_feedback::Step &s) {
    const tessera::Step step{s.direction, s.edge};
    for (auto *p : tessera::plugins()) p->on_step(step);
  });
  touch_feedback::lvgl::listen();
  screen_hooks::away().push_back([]() { return card_open(); });
  build_settings();
  for (auto *p : tessera::plugins()) p->on_ready();
}

static bool set_up() {
  if (!started && asked && esphome::App.is_setup_complete()) start();
  return started;
}

void ready() {
  asked = true;
  set_up();
}

void tick(uint32_t now_ms, bool dimmed) {
  if (!set_up()) return;
  // The camera's dot goes once its last picture is old and no plugin uses it, and takes the look's colour.
  camera_dot_update(now_ms);
  static bool was_dimmed = false;
  if (dimmed != was_dimmed) {
    was_dimmed = dimmed;
    standby(dimmed);
  }
  for (auto *p : tessera::plugins()) p->on_interval(now_ms);
  popup_interval(now_ms);
  // A plugin's page of the settings says again what its rows read (a test that runs, a level), once a second.
  static uint32_t said = 0;
  if (settings_screen::root && settings_screen::current_page >= settings_screen::PAGE_COUNT && now_ms - said >= 1000) {
    said = now_ms;
    settings_screen::refresh();
  }
}

void standby(bool dark) {
  for (auto *p : tessera::plugins()) p->on_standby(dark);
  if (dark) popup_end(true, "the screen went dark");  // a card closes in standby as well
}

void before_update() {
  for (auto *p : tessera::plugins()) p->before_update();
  volume_lift::the().drop_all();  // a raised volume never outlives the firmware it was raised in
  popup_end(true, "an update");
}

void hello(JsonObject root) {
  char api[8];
  snprintf(api, sizeof api, "%u.%u", tessera::PLUGIN_API_MAJOR, tessera::PLUGIN_API_MINOR);
  root["plugin_api"] = std::string(api);
  auto list = root["plugins"].to<JsonArray>();
  for (auto *p : tessera::plugins()) {
    auto item = list.add<JsonObject>();
    item["id"] = std::string(p->plugin_id());
    item["version"] = std::string(p->plugin_version());
    auto tiles = item["tiles"].to<JsonArray>();
    for (const auto &type : tessera::tile_types())
      if (type.plugin == p) tiles.add(type.id);
    // Its screensavers (plugin API 0.14): what the app may pick for this screen.
    bool any = false;
    for (const auto &type : tessera::saver_types()) any = any || type.plugin == p;
    if (any) {
      auto savers = item["savers"].to<JsonArray>();
      for (const auto &type : tessera::saver_types())
        if (type.plugin == p) savers.add(type.id);
    }
  }
}

}  // namespace plugin_host

namespace tessera::ui {
size_t turns_count();
lv_obj_t *text(lv_obj_t *parent, Font f, theme::Role role) {
  // A label's dots (LV_LABEL_LONG_DOT) wrap at the width and end the last line that fits the height with dots: two
  // lines to start with, the plugin's height after that.
  lv_obj_t *l = label(parent, f, role);
  if (const lv_font_t *face = font(f)) lv_obj_set_height(l, 2 * lv_font_get_line_height(face));
  return l;
}

bool pictures() { return rt::tile_pictures_supported(); }

// The plugin API's card colours by the name of their swatch in theme::SWATCHES, never by position: reordering the
// swatches cannot rename a colour, and a swatch the API does not name yet (a tenth) is simply not offered. Checked when
// it compiles: every colour names a swatch that exists, and every colour between NONE and INSTRUMENT has its line.
struct CardSwatch {
  CardColor color;
  const char *name;
};

constexpr CardSwatch CARD_SWATCHES[] = {
    {CardColor::RED, "red"},       {CardColor::ORANGE, "orange"}, {CardColor::YELLOW, "yellow"},
    {CardColor::GREEN, "green"},   {CardColor::MINT, "mint"},     {CardColor::BLUE, "blue"},
    {CardColor::PURPLE, "purple"}, {CardColor::PINK, "pink"},     {CardColor::GRAY, "gray"},
};

constexpr bool same_name(const char *a, const char *b) {
  while (*a && *a == *b) {
    ++a;
    ++b;
  }
  return *a == *b;
}

constexpr int swatch_index(const char *name) {
  for (size_t i = 0; i < theme::SWATCH_COUNT; ++i)
    if (same_name(theme::SWATCHES[i].name, name)) return static_cast<int>(i);
  return -1;
}

constexpr bool card_swatches_whole() {
  bool seen[static_cast<size_t>(CardColor::INSTRUMENT)] = {};
  for (const auto &c : CARD_SWATCHES) {
    const auto at = static_cast<size_t>(c.color);
    if (c.color == CardColor::NONE || c.color == CardColor::INSTRUMENT || seen[at] || swatch_index(c.name) < 0)
      return false;
    seen[at] = true;
  }
  for (size_t at = 1; at < static_cast<size_t>(CardColor::INSTRUMENT); ++at)
    if (!seen[at]) return false;
  return true;
}

static_assert(card_swatches_whole(), "every CardColor names a swatch of theme::SWATCHES by its name, once");

// A named card colour as the card's colour (theme::Face): one of the swatches by its name, an instrument's face, or the
// card for NONE.
static theme::Face face_of(CardColor color) {
  if (color == CardColor::INSTRUMENT) return theme::Face::instrument();
  for (const auto &c : CARD_SWATCHES)
    if (c.color == color) return {theme::Face::SWATCH, static_cast<uint8_t>(swatch_index(c.name))};
  return {};
}

void set_card_color(CardColor color) {
  plugin_host::Card *card = plugin_host::making;
  if (!card || plugin_host::placing != &card->places) {
    ESP_LOGW("plugins", "ui::set_card_color outside a call of a tile: no card is coloured");
    return;
  }
  const theme::Face face = face_of(color);
  if (card->face == face) return;
  card->face = face;
  // In render() the card's palette comes right after the tile's call. From any other call (a tick, a tap) the card is
  // drawn again in the next pass.
  if (!plugin_host::rendering && card->index < rt::model.count) {
    rt::mark_tile(card->index, redraw_log::TileWhy::plugin);
    if (rt::refresh) rt::refresh();
  }
}

lv_color_t card_color() {
  const plugin_host::Card *card = plugin_host::making;
  if (!card || plugin_host::placing != &card->places || card->index >= rt::model.count)
    return theme::color(theme::CARD);
  const rt::Tile &t = rt::model.tiles[card->index];
  if (plugin_host::making_widgets) return lv_color_hex(rt::card_behind(*plugin_host::making_widgets, t.transparent));
  if (t.transparent) return theme::color(theme::PAGE);
  return lv_color_hex(
      theme::surface(card->face.kind != theme::Face::CARD ? card->face : theme::Face::of(t.background)));
}

lv_color_t card_color(CardColor color) { return lv_color_hex(theme::surface(face_of(color))); }

}  // namespace tessera::ui

bool plugin_dress::on_instrument(lv_obj_t *obj) { return theme::of(ground(obj)) == theme::hex(theme::INSTRUMENT); }

lv_color_t plugin_dress::worn(lv_obj_t *obj, theme::Role role) {
  if (on_instrument(obj)) switch (role) {
      case theme::INK:
      case theme::INK_SOFT: return theme::color(theme::INSTRUMENT_INK);
      case theme::MUTED: return theme::color(theme::INSTRUMENT_MUTED);
      case theme::LINE:
      case theme::TRACK: return theme::color(theme::INSTRUMENT_LINE);
      default: break;
    }
  return theme::color(role);
}

lv_color_t plugin_dress::ground(lv_obj_t *obj) {
  const plugin_host::Card *card = plugin_host::making;
  for (; obj; obj = lv_obj_get_parent(obj)) {
    if (card && obj == card->room) return tessera::ui::card_color();
    if (lv_obj_get_style_bg_opa(obj, LV_PART_MAIN) >= LV_OPA_MAX) return lv_obj_get_style_bg_color(obj, LV_PART_MAIN);
  }
  return theme::color(theme::CARD);
}

namespace tessera::ui {
// A key of a plugin on a tile, a card or a popup (0.31): an object that takes the finger itself, as the keys of
// Tessera's own tiles, so it lights and what it stands on does not; its tap goes on to the tile, the card or the popup
// it is on.
static void key_touch(lv_event_t *event) {
  auto *part = static_cast<lv_obj_t *>(lv_event_get_current_target(event));
  if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
    theme::LookOf look(part);
    lv_obj_remove_local_style_prop(part, LV_STYLE_BG_COLOR, LV_PART_MAIN | LV_STATE_PRESSED);
    const lv_color_t rest = lv_obj_get_style_bg_color(part, LV_PART_MAIN);
    const lv_color_t held = lv_color_hex(theme::pressed(lv_color_to_int(rest)));
    if (!lv_color_eq(rest, held)) lv_obj_set_style_bg_color(part, held, LV_PART_MAIN | LV_STATE_PRESSED);
    return;
  }
  lv_point_t at;
  if (rt::finger_at(at) && !lv_obj_hit_test(part, &at)) return;  // the finger slid off it
  for (lv_obj_t *on = lv_obj_get_parent(part); on; on = lv_obj_get_parent(on))
    if (lv_obj_has_flag(on, LV_OBJ_FLAG_CLICKABLE)) {
      kit::tap(on);
      return;
    }
}

// The part under the finger of a drag (ui::takes_drag), there is one finger: where it came down and was last, on the
// glass.
static struct {
  lv_obj_t *part = nullptr;
  lv_point_t from{}, at{};
  bool moved = false;
} dragged;

// Hands the drag to whose part it is: the popup, the card or the tile whose room it lies in. That may close and delete
// the part, so nothing touches it after this.
static void hand_drag(Drag::Phase phase) {
  using namespace plugin_host;
  lv_obj_t *part = dragged.part;
  lv_area_t area;
  lv_obj_get_coords(part, &area);
  const auto in = [&](lv_point_t p) { return Point{int(p.x - area.x1), int(p.y - area.y1)}; };
  const Drag drag{phase, part, in(dragged.at), in(dragged.from), dragged.moved};
  if (phase == Drag::UP || phase == Drag::LOST) {
    dragged.part = nullptr;
    if (rt::captured_slider == part) rt::captured_slider = nullptr;
  }
  for (lv_obj_t *on = lv_obj_get_parent(part); on; on = lv_obj_get_parent(on)) {
    if (popup_open && on == popup_open->room) {
      popup_call(popup_open, [&](tessera::Popup &p) { p.on_drag(drag); });
      return;
    }
    if (shown && on == shown->room) {
      plugin_host::call(shown, [&](tessera::Card &c) { c.on_drag(drag); });
      return;
    }
    for (auto &w : rt::widgets) {
      auto *card = card_on(w);
      if (!card || card->room != on || !card->tile) continue;
      rt::CardScope look(w);
      Making own(card, &w);
      card->tile->on_drag(drag);
      return;
    }
  }
}

// Whether the touch guard takes the contact that ends now, as it does for Tessera's own controls: a drag by a slider's
// rule, a finger that did not move by a tap's. Bounce on resistive glass or a contact something else used moves
// nothing.
static bool drag_counts(lv_obj_t *part) {
  lv_area_t area;
  lv_obj_get_coords(part, &area);
  const int key = rt::part_touch(area.x1, area.y1);
  if (!dragged.moved) return rt::allowed(esphome::millis(), key, "a part to drag");
  if (screen_input::touch_guard.accept_slider(esphome::millis(), key)) return true;
  ESP_LOGI("touch", "drag ignored: %s", screen_input::touch_guard.reason().c_str());
  return false;
}

static void drag_touch(lv_event_t *event) {
  auto *part = static_cast<lv_obj_t *>(lv_event_get_current_target(event));
  const auto way = static_cast<Drags>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
  const auto code = lv_event_get_code(event);
  if (code == LV_EVENT_DELETE) {
    if (dragged.part == part) dragged.part = nullptr;
    if (rt::captured_slider == part) rt::captured_slider = nullptr;
    return;
  }
  lv_point_t at;
  const bool known = rt::finger_at(at);
  if (code == LV_EVENT_PRESSED) {
    if (!known) return;
    dragged = {part, at, at, false};
    rt::captured_slider = part;  // the page keeps this card as it is, and no flick turns it, while a finger is on it
    hand_drag(Drag::DOWN);
    return;
  }
  if (dragged.part != part) return;
  // LVGL sends no PRESSING for the last stretch when the finger moves and lets go between two readings, which are far
  // apart while a chip draws: the end is a movement first, so UP stands where the finger was.
  if (known && (code == LV_EVENT_PRESSING || code == LV_EVENT_RELEASED) &&
      (at.x != dragged.at.x || at.y != dragged.at.y)) {
    const int dx = std::abs(at.x - dragged.from.x), dy = std::abs(at.y - dragged.from.y), far = ::ui::mm(1) * 7 / 5;
    if (dragged.moved || dx >= far || dy >= far) {  // a finger that lands is never quite still
      if (!dragged.moved && ((way == Drags::ACROSS && dy > dx) || (way == Drags::UP_DOWN && dx > dy)))
        return hand_drag(Drag::LOST);
      dragged.moved = true;
      dragged.at = at;
      hand_drag(Drag::MOVE);
      if (dragged.part != part) return;  // the plugin closed what it lies in
    }
  }
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST)
    hand_drag(code == LV_EVENT_RELEASED && drag_counts(part) ? Drag::UP : Drag::LOST);
}

void takes_drag(lv_obj_t *part, Drags way) {
  if (!part) return;
  if (!plugin_host::placing || (plugin_host::saver_open && plugin_host::placing == &plugin_host::saver_open->places)) {
    ESP_LOGW("plugins", "ui::takes_drag outside a call of a plugin's tile, card or popup: the part takes no drag");
    return;
  }
  lv_obj_add_flag(part, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(part, LV_OBJ_FLAG_PRESS_LOCK);  // a finger that slides off it still holds it
  lv_obj_remove_flag(part, LV_OBJ_FLAG_CLICK_FOCUSABLE);
  lv_obj_remove_flag(part, LV_OBJ_FLAG_SCROLL_CHAIN);
  for (auto code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_DELETE})
    lv_obj_add_event_cb(part, drag_touch, code, reinterpret_cast<void *>(static_cast<uintptr_t>(way)));
}

void detent(const Drag &drag, int value, int low, int high) { touch_feedback::moved(drag.part, value, low, high); }

lv_obj_t *scroller(lv_obj_t *parent) { return kit::scroller(parent); }

// Its three parts, in the order pager() makes them: back, the dots, forward.
lv_obj_t *pager(lv_obj_t *parent) {
  theme::LookOf look(parent);
  auto *o = kit::room(parent, {0, 0, lv_pct(100), page_bar::height()});
  page_bar::chevron_on(kit::room(o, {0, 0, lv_pct(50), lv_pct(100)}), true, 0);
  kit::room(o, {0, 0, lv_pct(100), lv_pct(100)});
  page_bar::chevron_on(kit::room(o, {lv_pct(50), 0, lv_pct(50), lv_pct(100)}), false, 0);
  lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
  return o;
}

void set_pages(lv_obj_t *pager, int page, int pages) {
  if (!pager || lv_obj_get_child_count(pager) != 3) return;
  if (auto *card = plugin_host::making) {
    card->pager = pager;
    card->page = page;
    card->pages = pages;
  }
  theme::LookOf look(pager);
  if (pages > 1) lv_obj_remove_flag(pager, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(pager, LV_OBJ_FLAG_HIDDEN);
  page_bar::show({lv_obj_get_child(pager, 0), lv_obj_get_child(pager, 1), lv_obj_get_child(pager, 2)}, page, pages);
}

int pager_step(lv_obj_t *pager) {
  if (!pager || lv_obj_has_flag(pager, LV_OBJ_FLAG_HIDDEN) || lv_obj_get_child_count(pager) != 3) return 0;
  // A finger beside or under it, in the tile's own margin, means it as well.
  lv_area_t room, own;
  lv_obj_get_coords(lv_obj_get_parent(pager), &room);
  lv_obj_get_coords(pager, &own);
  const int x = plugin_host::tapped.x + room.x1, y = plugin_host::tapped.y + room.y1;
  if ((plugin_host::tapped.x == -1 && plugin_host::tapped.y == -1) || y < own.y1) return 0;
  const bool back = x < (own.x1 + own.x2) / 2;
  return lv_obj_has_state(lv_obj_get_child(pager, back ? 0 : 2), LV_STATE_DISABLED) ? 0 : back ? -1 : 1;
}

void takes_taps(lv_obj_t *part) {
  using plugin_host::saver_open;
  if (!part) return;
  if (!saver_open || plugin_host::placing != &saver_open->places) {
    if (!plugin_host::placing) {
      ESP_LOGW("plugins",
               "ui::takes_taps outside a call of a plugin's tile, card, popup or screensaver: the part takes no tap");
      return;
    }
    lv_obj_add_flag(part, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(part, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    kit::gives(part);
    lv_obj_add_event_cb(part, key_touch, LV_EVENT_PRESSED, nullptr);
    kit::taps(part, key_touch);
    return;
  }
  bool taps = false;
  for (const auto &type : tessera::saver_types())
    if (type.key == saver_open->key) taps = type.plugin->taps(type.id);
  if (!taps) {
    ESP_LOGW("plugins", "ui::takes_taps on %s, whose manifest has no `taps: true`: the part takes no tap",
             saver_open->key.c_str());
    return;
  }
  static uintptr_t spots = 0;
  const uintptr_t spot = ++spots % 64;
  lv_obj_add_flag(part, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(part, ::ui::px(6));
  lv_obj_add_event_cb(part, plugin_host::saver_touch, LV_EVENT_PRESSED, reinterpret_cast<void *>(spot));
  lv_obj_add_event_cb(part, plugin_host::saver_touch, LV_EVENT_PRESSING, reinterpret_cast<void *>(spot));
  kit::taps(part, plugin_host::saver_touch, reinterpret_cast<void *>(spot));
}

lv_obj_t *picture(lv_obj_t *parent, Placeholder placeholder) {
  lv_obj_t *place = block(parent, theme::TRACK);
  lv_obj_remove_flag(place, LV_OBJ_FLAG_SCROLLABLE);
  plugin_host::Place p;
  p.place = place;
  p.block = placeholder == Placeholder::BLOCK;
  if (!p.block) rt::set_number(place, LV_STYLE_BG_OPA, LV_OPA_TRANSP);
  if (plugin_host::placing) plugin_host::placing->push_back(p);
  else ESP_LOGW("plugins", "ui::picture outside a call of a tile, a card or a screensaver: the place shows no picture");
  return place;
}

static void slide_exec(void *obj, int32_t x) { lv_obj_set_style_translate_x(static_cast<lv_obj_t *>(obj), x, 0); }

void slide_pictures(int dx, uint32_t ms) {
  std::vector<plugin_host::Place> *places = plugin_host::placing;
  if (!places) {
    ESP_LOGW("plugins", "ui::slide_pictures outside a call of a tile or a card");
    return;
  }
  for (auto &p : *places) {
    if (!p.place || lv_obj_has_flag(p.place, LV_OBJ_FLAG_HIDDEN)) continue;
    lv_anim_delete(p.place, nullptr);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, p.place);
    lv_anim_set_values(&a, lv_obj_get_style_translate_x(p.place, LV_PART_MAIN), dx);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_exec_cb(&a, slide_exec);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    screen_motion::start(&a);
  }
}

// A part's turn (ui::rotate, in tenths of a degree): kept apart from LVGL's rotation, which a spin also writes, so the
// turn holds through ui::animate and ui::still. Forgotten with the part.
static std::vector<std::pair<const lv_obj_t *, int32_t>> turns;
static int32_t turn_of(const lv_obj_t *part) {
  for (const auto &t : turns)
    if (t.first == part) return t.second;
  return 0;
}

static void set_turn(lv_obj_t *part, int32_t tenths) {
  for (auto &t : turns)
    if (t.first == part) {
      t.second = tenths;
      return;
    }
  if (!tenths) return;
  turns.emplace_back(part, tenths);
  lv_obj_add_event_cb(
      part,
      [](lv_event_t *e) {
        const auto *gone = static_cast<const lv_obj_t *>(lv_event_get_current_target(e));
        turns.erase(std::remove_if(turns.begin(), turns.end(), [gone](const auto &t) { return t.first == gone; }),
                    turns.end());
      },
      LV_EVENT_DELETE, nullptr);
}

static bool spinning(lv_obj_t *part);

// The motions of ui::animate (0.18), each an LVGL animation of the part's own style, deleted with the part. A spin
// turns from the part's own turn; a pulse and a ripple leave it as it is.
static void pulse_exec(void *obj, int32_t opa) { lv_obj_set_style_opa(static_cast<lv_obj_t *>(obj), opa, 0); }
static void spin_exec(void *obj, int32_t angle) {
  auto *part = static_cast<lv_obj_t *>(obj);
  lv_obj_set_style_transform_rotation(part, (turn_of(part) + angle) % 3600, 0);
}

static bool spinning(lv_obj_t *part) { return lv_anim_get(part, spin_exec) != nullptr; }
static void ripple_exec(void *obj, int32_t step) {  // step 0 to 1000: half again its size, and from whole to gone
  auto *part = static_cast<lv_obj_t *>(obj);
  lv_obj_set_style_transform_scale(part, LV_SCALE_NONE + step * LV_SCALE_NONE / 2000, 0);
  lv_obj_set_style_opa(part, static_cast<lv_opa_t>(LV_OPA_COVER * (1000 - step) / 1000), 0);
}

void rotate(lv_obj_t *part, float degrees) {
  if (!part || !std::isfinite(degrees)) return;
  int32_t tenths = static_cast<int32_t>(lroundf(std::fmod(degrees, 360.0f) * 10));
  if (tenths < 0) tenths += 3600;
  if (tenths >= 3600) tenths -= 3600;
  if (turn_of(part) == tenths && (spinning(part) || lv_obj_get_style_transform_rotation(part, LV_PART_MAIN) == tenths))
    return;
  set_turn(part, tenths);
  // Around its middle, whatever its size: LVGL takes the pivot as a part of the object's own width and height.
  lv_obj_set_style_transform_pivot_x(part, lv_pct(50), 0);
  lv_obj_set_style_transform_pivot_y(part, lv_pct(50), 0);
  // A part that spins takes the new turn at its next frame (spin_exec).
  if (!spinning(part)) lv_obj_set_style_transform_rotation(part, tenths, 0);
}

void still(lv_obj_t *part) {
  if (!part) return;
  for (auto exec : {pulse_exec, spin_exec, ripple_exec}) lv_anim_delete(part, exec);
  lv_obj_set_style_opa(part, LV_OPA_COVER, 0);
  lv_obj_set_style_transform_rotation(part, turn_of(part), 0);  // its own turn (ui::rotate), upright without one
  lv_obj_set_style_transform_scale(part, LV_SCALE_NONE, 0);
}

void animate(lv_obj_t *part, Motion motion, uint32_t period_ms, uint32_t delay_ms) {
  if (!part) return;
  still(part);
  const uint32_t period = std::max<uint32_t>(2, period_ms);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, part);
  lv_anim_set_delay(&a, delay_ms);
  lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
  // Turning and growing around the part's middle.
  lv_obj_set_style_transform_pivot_x(part, lv_pct(50), 0);
  lv_obj_set_style_transform_pivot_y(part, lv_pct(50), 0);
  switch (motion) {
    case Motion::PULSE:
      lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_20);
      lv_anim_set_duration(&a, period / 2);
      lv_anim_set_reverse_duration(&a, period / 2);
      lv_anim_set_exec_cb(&a, pulse_exec);
      lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
      break;
    case Motion::SPIN:
      lv_anim_set_values(&a, 0, 3600);
      lv_anim_set_duration(&a, period);
      lv_anim_set_exec_cb(&a, spin_exec);
      lv_anim_set_path_cb(&a, lv_anim_path_linear);
      break;
    case Motion::RIPPLE:
      lv_anim_set_values(&a, 0, 1000);
      lv_anim_set_duration(&a, period);
      lv_anim_set_exec_cb(&a, ripple_exec);
      lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
      // Gone until it starts: a ripple that waits its turn shows nothing.
      lv_obj_set_style_opa(part, LV_OPA_TRANSP, 0);
      break;
  }
  screen_motion::start(&a);
}

void set_picture(lv_obj_t *place, const std::string &url, Fit fit, Turn turn, bool mirror) {
  plugin_host::Place *p = plugin_host::find_place(place);
  if (!p) return;
  const bool contain = fit == Fit::CONTAIN;
  const uint8_t turned = static_cast<uint8_t>(turn);
  const bool by_shape = fit == Fit::AUTO;
  if (p->url == url && p->contain == contain && p->by_shape == by_shape && p->turn == turned && p->mirror == mirror)
    return;
  if (p->url != url) p->told = -1;  // another address: what comes of it is told anew (on_picture)
  p->url = url;
  p->contain = contain;
  p->by_shape = by_shape;
  p->turn = turned;
  p->mirror = mirror;
  // Another picture: the next round asks for it (the address is in the picture's key), and the place keeps what it
  // showed until it is here (tile_picture_place), so a row of posters turns without a flash of blocks; "" takes the
  // picture away at once, and a place that showed none keeps its block.
  if (url.empty()) plugin_host::place_clear(*p);
}

void dissolve(lv_obj_t *place, uint32_t ms) {
  if (plugin_host::Place *p = plugin_host::find_place(place)) p->dissolve_ms = ms;
}

void live(lv_obj_t *place, bool on) {
  plugin_host::Place *p = plugin_host::find_place(place);
  if (!p) return;
  // A tile's places only: a card over the page and a screensaver have every stream stop (nothing lies over one).
  if (!plugin_host::making || plugin_host::placing != &plugin_host::making->places) {
    ESP_LOGW("plugins", "ui::live on a place that is not a tile's: it shows its stills");
    return;
  }
  p->live = on;
}

size_t turns_count() { return turns.size(); }
}  // namespace tessera::ui
namespace plugin_host {
size_t turns_kept() { return tessera::ui::turns_count(); }
}  // namespace plugin_host
#else
#include <cstdio>
#include "plugin_host.h"
#include "plugin_api.h"
// A build without a plugin (docs/PLUGINS.md, "What it costs"): the core only says it offers the plugin API and draws a
// plugin's tile as a plain card that says the plugin is missing. Everything else of the API is left out, so a screen
// pays nothing for plugins it does not have (21 KB on the CYD otherwise).
namespace plugin_host {
bool known(const runtime_tiles::Tile &) { return false; }
void render(runtime_tiles::Widgets &, const runtime_tiles::Tile &, int, int) {}
theme::Face face(const runtime_tiles::Widgets &) { return {}; }
lv_obj_t *backdrop(const runtime_tiles::Widgets &) { return nullptr; }
void tap(runtime_tiles::Widgets &, int, int) {}
bool tap_repeats(runtime_tiles::Widgets &, int, int) { return false; }
void tick_cards(uint32_t) {}
uint16_t bytes(const std::string &) { return PLACEHOLDER_BYTES; }
bool pictured(const runtime_tiles::Widgets &) { return false; }
void live_places(const runtime_tiles::Widgets &, const std::function<void(lv_obj_t *, const std::string &, bool)> &) {}
bool picture_ask(const runtime_tiles::Widgets &, const runtime_tiles::Tile &, tile_picture::Ask &) { return false; }
void picture_place(runtime_tiles::Widgets &, void *) {}
void picture_outcome(runtime_tiles::Widgets &, picture_loader::Outcome) {}
const void *picture_drawn(const runtime_tiles::Widgets &) { return nullptr; }
bool picture_draws(const runtime_tiles::Widgets &, const void *) { return false; }
bool picture_let_go(runtime_tiles::Widgets &, const void *) { return false; }
void card_picture_want() {}
void card_picture_answer(const std::string &, const std::string &, uint32_t) {}
bool card_question(uint32_t) { return false; }
bool card_draws(const void *) { return false; }
void card_letgo(const void *) {}
bool open_card(const std::string &, const std::string &, int, const std::string &) { return false; }
void close_card() {}
bool card_open() { return false; }
void popup_turn(bool) {}
bool saver_known(const std::string &) { return false; }
bool saver_backdrop(const std::string &) { return false; }
void saver_show(lv_obj_t *, const std::string &, const roomy::Text &, int, bool) {}
void saver_state(const roomy::Text &) {}
void saver_refresh() {}
bool wish_read(const runtime_tiles::Tile &, const std::string &, optimistic::Field, std::string &) { return false; }
bool wish_write(runtime_tiles::Tile &, const std::string &, optimistic::Field, const std::string &) { return false; }
void wish_shown() {}
size_t turns_kept() { return 0; }
void saver_hide() {}
void saver_picture_want() {}
void photo_picture_want() {}
void saver_picture_answer(const std::string &, const std::string &, uint32_t) {}
bool saver_question(uint32_t) { return false; }
bool tap_action(size_t) { return false; }
void message(const std::string &, JsonObjectConst) {}
void ready() {}
void tick(uint32_t, bool) {}
void standby(bool) {}
void before_update() {}
void hello(JsonObject root) {
  char api[8];
  snprintf(api, sizeof api, "%u.%u", tessera::PLUGIN_API_MAJOR, tessera::PLUGIN_API_MINOR);
  root["plugin_api"] = std::string(api);
  root["plugins"].to<JsonArray>();
}
}  // namespace plugin_host
#endif
