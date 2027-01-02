#pragma once
// What each type of tile brings with its state: a player's speakers, a robot's rooms, a calendar's events. One reader
// per type, in read_type at the foot of the file; what every type is asked for is in receive_tile.h. The app's side of
// a type is its file in catalogue/ and the module named at its reader.
//
// Part of page_receiver.cpp, which includes it in its place and says what a message is; ESPHome also includes every
// header of a component on its own, and this one is empty there (PAGE_RECEIVER). Proven by tools/compare_glass.py and
// tests/test_layout_audit.py, whose every tile and card arrives through it.
#ifdef PAGE_RECEIVER
namespace runtime_tiles::receiver {

#ifdef SD_MOD_SCENE_TILES
// What is measured beside a weather's word (the app's weather_air.py): what it does not say is not known.
inline weather_mood::Air air_of(JsonVariant air) {
  if (!air.is<JsonObject>()) return {};
  return {number(air["r"]), number(air["c"]), number(air["w"]), number(air["b"]), number(air["u"]), number(air["t"])};
}

// What a scene's lamps shine in (the app's scene_light.py): each colour and its weight, the strongest first.
inline scene_colours::Light light_of(JsonVariant from) {
  scene_colours::Light out;
  if (!from.is<JsonObject>()) return out;
  const auto parts = from["c"].as<JsonArray>();
  for (size_t i = 0; i + 1 < parts.size() && out.count < scene_colours::MOST; i += 2) {
    const std::string hex = string(parts[i], 6);
    const int weight = parts[i + 1].as<int>();
    if (hex.size() != 6 || hex.find_first_not_of("0123456789ABCDEF") != std::string::npos || weight <= 0) continue;
    out.colours[out.count++] = {uint32_t(std::strtoul(hex.c_str(), nullptr, 16)), uint16_t(std::min(weight, 60000))};
  }
  out.level = uint8_t(std::clamp(from["l"].as<int>(), 0, 100));
  return out;
}
#endif

// A forecast's days and hours.
OWN_STACK void read_forecast(Extra &next, JsonVariant extra) {
  for (JsonVariant day : items(extra["days"])) {
    if (next.forecast.size() == weather_week::DAYS) break;
    next.forecast.emplace_back();
    auto &f = next.forecast.back();
    f.day = string(day["d"], 8);
    f.condition = string(day["c"], 20);
    f.high = number(day["h"]);
    f.low = number(day["l"]);
    f.rain = number(day["p"]);
    f.mm = number(day["r"]);
    if (day["w"].is<int>()) f.weekday = (int8_t) std::clamp(day["w"].as<int>(), 0, 6);
  }
  for (JsonVariant hour : items(extra["hours"])) {
    if (next.hours.size() == weather_week::HOURS) break;
    next.hours.emplace_back();
    auto &h = next.hours.back();
    h.time = string(hour["t"], 5);
    h.condition = string(hour["c"], 20);
    h.temp = number(hour["h"]);
    h.rain = number(hour["p"]);
    h.mm = number(hour["r"]);
    if (hour["o"].is<int>()) h.at = (int16_t) std::clamp(hour["o"].as<int>(), 0, 24 * 8);
  }
}

// A weather's numbers in the units its integration speaks.
inline void read_weather(Tile &tile, Extra &next, JsonObject a) {
  tile.current = number(a["temperature"]);
  tile.unit = string(a["temperature_unit"], 12);
  tile.humidity = number(a["humidity"]);
  next.wind = number(a["wind_speed"]);
  next.wind_unit = string(a["wind_speed_unit"], 8);
  next.feels = number(a["apparent_temperature"]);
  // What Home Assistant's more-info dialog shows beside them (the weather card's week): the wind's bearing, the air
  // pressure, the visibility, and the unit the rain comes in.
  next.bearing = number(a["wind_bearing"]);
  next.pressure = number(a["pressure"]);
  next.visibility = number(a["visibility"]);
  next.pressure_unit = string(a["pressure_unit"], 8);
  next.visibility_unit = string(a["visibility_unit"], 8);
  next.rain_unit = string(a["precipitation_unit"], 8);
}

// Where it plays (firmware 0.26.0+): each speaker's flags and volume, its inputs and the speaker it follows.
inline void read_speakers(Extra &next, JsonVariant extra) {
  if (!extra["sf"].is<JsonArray>()) return;
  for (JsonVariant flags : items(extra["sf"])) {
    if (next.speaker_flags.size() == next.media_sources.size()) break;
    next.speaker_flags.push_back(static_cast<uint8_t>(flags.as<unsigned>() & 0xFF));
  }
  next.speaker_flags.resize(next.media_sources.size(), 0);
  for (JsonVariant volume : items(extra["sv"])) {
    if (next.speaker_volumes.size() == next.media_sources.size()) break;
    const int v = volume.is<int>() ? volume.as<int>() : -1;
    next.speaker_volumes.push_back(static_cast<int8_t>(v < 0 || v > 100 ? -1 : v));
  }
  next.speaker_volumes.resize(next.media_sources.size(), -1);
}

// A favourite (firmware 0.24.0+): what its tile says, and its picture's mark.
inline void read_favourite(Extra &next, JsonVariant extra) {
  next.fav_kind = string(extra["fk"], 24);
  next.fav_source = string(extra["fo"], 48);
  next.fav_mark = string(extra["fm"], 16);
  next.fav_playing = is_one(extra["fp"]);
  next.fav_glyph = icon_text(extra["fi"]);
}

// More of a media player (firmware 0.24.0+, app 0.4.42+): its speaker and the ones it may play on, shuffle, repeat, the
// features it had at its widest, its cover's two colours and whether its library opens.
OWN_STACK void read_player(Extra &next, JsonVariant extra) {
  next.media_source = string(extra["so"], 48);
  for (JsonVariant source : items(extra["sl"])) {
    if (next.media_sources.size() == 16) break;
    std::string name = string(source, 48);
    if (!name.empty()) next.media_sources.push_back(std::move(name));
  }
  read_speakers(next, extra);
  for (JsonVariant input : items(extra["in"])) {
    if (next.media_inputs.size() == 16) break;
    std::string name = string(input, 48);
    if (!name.empty()) next.media_inputs.push_back(std::move(name));
  }
  next.media_input = string(extra["ic"], 48);
  next.media_target = string(extra["ct"], 64);
  next.media_shuffle = extra["sh"].is<int>() ? static_cast<int8_t>(extra["sh"].as<int>() ? 1 : 0) : -1;
  next.media_repeat = string(extra["rp"], 4);
  if (next.media_repeat != "off" && next.media_repeat != "all" && next.media_repeat != "one") next.media_repeat.clear();
  next.media_features = extra["mf"].is<uint32_t>() ? extra["mf"].as<uint32_t>() : 0;
  const std::string ground = string(extra["g"], 13);
  next.has_ground = media_card::ground(ground, next.ground);
  next.ground_known = !ground.empty();
  next.media_library = is_one(extra["lb"]);
  read_favourite(next, extra);
}

// A text (firmware 0.61.0): the fewest and the most characters its field takes (Home Assistant's defaults 0 and 255)
// and whether it is a password.
inline void read_text_field(Tile &tile, JsonObject a) {
  tile.minimum = number(a["min"], 0);
  tile.maximum = number(a["max"], 255);
  tile.secret = string(a["mode"], 10) == "password";
}

// A number's range, with Home Assistant's defaults.
inline void read_number(Tile &tile, JsonObject a) {
  tile.minimum = number(a["min"], 0);
  tile.maximum = number(a["max"], 100);
  tile.step = number(a["step"], 1);
}

// A humidifier (firmware 0.42.0+) in a thermostat's fields: the humidity it measures and the one it is set to, its
// range (Home Assistant's defaults 0 and 100) and step, its modes and what it is doing.
OWN_STACK void read_humidifier(Tile &tile, Extra &next, JsonObject a) {
  tile.current = number(a["current_humidity"]);
  tile.target = number(a["humidity"]);
  tile.humidity = NAN;
  tile.minimum = number(a["min_humidity"], 0);
  tile.maximum = number(a["max_humidity"], 100);
  tile.step = std::max(1.0f, number(a["target_humidity_step"], 1));
  // Its modes only with the flag for them, as Home Assistant's card (tile_controls::list_supported).
  next.hvac_modes =
      tile_controls::list_supported("available_modes", tile.supported) ? list(a["available_modes"]) : std::string();
  next.hvac_action = string(a["action"], 24);
  next.humidifier_mode = string(a["mode"], 48);
}

// A water heater (firmware 0.72.0+) in a thermostat's fields, with its operation modes only with the flag for them.
inline void read_water_heater(Tile &tile, Extra &next, JsonObject a) {
  tile.minimum = number(a["min_temp"]);
  tile.maximum = number(a["max_temp"]);
  next.hvac_modes =
      tile_controls::list_supported("operation_list", tile.supported) ? list(a["operation_list"]) : std::string();
  next.away_mode = string(a["away_mode"], 4);
}

// Vacuum rows (app 0.2.46+): the cleaning mode and water selects of the robot's device and the suction speeds to offer,
// each at most six; the battery sensor when the vacuum has no attribute. A chip just tapped keeps its choice while Home
// Assistant is still busy with it, so another update of the robot (its battery, say) does not flip the row back for a
// moment.
inline void read_choice(Extra &next, JsonVariant c, char kind) {
  if (!c["o"].is<JsonArray>()) return;
  Choice row;
  row.kind = kind;
  row.entity = string(c["e"], 120);
  row.current = string(c["s"], 48);
  row.roles = string(c["r"], 6);
  if (kind != 's' && !valid_entity(row.entity)) return;
  for (JsonVariant value : items(c["o"])) {
    if (row.values.size() == 6) break;
    row.values.push_back(string(value, 48));
  }
  for (JsonVariant label : items(c["l"])) {
    if (row.labels.size() == row.values.size()) break;
    row.labels.push_back(string(label, 24));
  }
  while (row.labels.size() < row.values.size()) row.labels.push_back(row.values[row.labels.size()]);
  if (!row.values.empty()) next.choices.push_back(std::move(row));
}
#ifdef SD_MOD_VACUUM_CARD
// A vacuum's card of the module (module_vacuum_card.h, vacuum_model.h, app vacuum_card.py): its map and its mark, the
// areas linked to its segments with their icons and floors, its routines, and why it stopped or how far it is.
OWN_STACK void read_vacuum_card(const Tile &tile, Extra &next, JsonVariant c) {
  auto d = std::make_shared<vacuum_model::Data>();
  if (c["map"].is<JsonObject>()) {
    d->map_entity = string(c["map"]["e"], 120);
    if (!valid_entity(d->map_entity)) d->map_entity.clear();
    d->map_mark = string(c["map"]["m"], 40);
  }
  for (JsonVariant f : items(c["floors"])) {
    if (d->floors.size() == vacuum_model::MAX_FLOORS) break;
    d->floors.push_back(string(f, 24));
  }
  for (JsonVariant r : items(c["rooms"])) {
    if (d->rooms.size() == vacuum_model::MAX_ROOMS) break;
    vacuum_model::Room room;
    room.area = string(r[0], 40);
    if (!vacuum_model::area_id(room.area)) continue;
    room.name = string(r[1], 24);
    room.icon = tile_icon::codepoint(string(r[2], 8));
    room.floor = (uint8_t) std::clamp(r[3] | 0, 0, (int) vacuum_model::MAX_FLOORS - 1);
    if (room.floor >= d->floors.size() && d->floors.size() > 1) room.floor = 0;
    d->rooms.push_back(std::move(room));
  }
  d->unmapped = is_one(c["unmapped"]);
  for (JsonVariant r : items(c["rt"])) {
    if (d->routines.size() == vacuum_model::MAX_ROUTINES) break;
    vacuum_model::Routine routine{string(r[0], 120), string(r[1], 32)};
    if (domain_of(routine.entity) == Domain::BUTTON && valid_entity(routine.entity))
      d->routines.push_back(std::move(routine));
  }
  d->error = string(c["err"], 48);
  d->progress = c["pg"].is<int>() ? std::clamp(c["pg"].as<int>(), 0, 100) : -1;
  d->area = c["ar"].is<float>() ? c["ar"].as<float>() : NAN;
  // Where it is on its map (app vacuum_live.py); without it the map is the picture's alone, robot and all.
  if (c["at"].is<JsonArray>() && c["at"].size() >= 3)
    vacuum_live::found(tile.entity, c["at"][0] | 0u, c["at"][1] | 0u, std::max(100u, c["at"][2] | 1000u), false,
                       esphome::millis(), c["at"][3] | 0u);
  else vacuum_live::lost(tile.entity);
  next.vacuum = std::move(d);
}
#endif

inline void read_vacuum(Tile &tile, Extra &next, JsonVariant extra) {
  read_choice(next, extra["mode"], 'm');
  read_choice(next, extra["water"], 'w');
  read_choice(next, extra["fan"], 's');
  tile_controls::settle_suction(next);
  next.notices = nullptr;
  if (JsonVariant nt = extra["nt"]; nt.is<JsonObject>()) {
    auto all = std::make_shared<Extra::Notices>();
    all->title = string(nt["t"], 32);
    all->now = string(nt["n"], 32);
    all->care = string(nt["c"], 32);
    for (JsonVariant n : items(nt["l"])) {
      if (all->rows.size() == Extra::MOST_NOTICES) break;
      all->rows.push_back({static_cast<uint8_t>(n[0] | 1), tile_icon::codepoint(string(n[1], 8)), string(n[2], 64),
                           string(n[3], 96), string(n[4], 120), string(n[5], 32)});
    }
    if (!all->rows.empty()) next.notices = std::move(all);
  }
#ifdef SD_MOD_VACUUM_CARD
  if (extra["vc"].is<JsonObject>()) read_vacuum_card(tile, next, extra["vc"]);
#endif
}

// A light's effects page (app 0.2.83+): the effect it runs, and the selects and numbers of its device.
OWN_STACK void read_effects(Extra &next, JsonObject a, JsonVariant extra) {
  next.effect = string(a["effect"], 48);
  for (JsonVariant r : items(extra["rows"])) {
    if (next.option_rows.size() == 3) break;
    OptionRow row;
    row.entity = string(r["e"], 120);
    if (!valid_entity(row.entity)) continue;
    row.name = string(r["n"], 32);
    row.current = string(r["s"], 48);
    row.count = static_cast<uint16_t>(std::min(r["c"] | 0u, 65535u));
    row.icon = tile_icon::codepoint(string(r["i"], 8));
    next.option_rows.push_back(std::move(row));
  }
  for (JsonVariant r : items(extra["nums"])) {
    if (next.number_rows.size() == 2) break;
    NumberRow row;
    row.entity = string(r["e"], 120);
    if (!valid_entity(row.entity)) continue;
    row.name = string(r["n"], 32);
    row.value = number(r["v"]);
    row.low = number(r["lo"], 0);
    row.high = number(r["hi"], 100);
    row.step = number(r["st"], 1);
    if (!(row.high > row.low)) continue;
    row.icon = tile_icon::codepoint(string(r["i"], 8));
    next.number_rows.push_back(std::move(row));
  }
}

inline uint16_t kelvin_of(unsigned k) { return static_cast<uint16_t>(k >= 1000 && k <= 15000 ? k : 0); }

// A light group's lamps (app 0.3.16+, firmware 0.3.9+): what its lamp page shows, in Home Assistant's order.
OWN_STACK void read_lamps(Extra &next, JsonVariant extra) {
  for (JsonVariant l : items(extra["lamps"])) {
    if (next.lamps.size() == MAX_LAMPS) break;
    Lamp lamp;
    lamp.entity = string(l["e"], 120);
    if (!valid_entity(lamp.entity) || domain_of(lamp.entity) != Domain::LIGHT) continue;
    lamp.name = string(l["n"], 32);
    lamp.on = is_one(l["s"]);
    lamp.unavailable = is_one(l["u"]);
    lamp.dimmable = is_one(l["d"]);
    const unsigned caps = l["c"] | 0u;
    lamp.color = caps & 1;
    lamp.temperature = caps & 2;
    lamp.level = static_cast<uint8_t>(std::min(100u, l["b"] | 0u));
    lamp.hue = static_cast<uint16_t>(std::min(360u, l["h"] | 0u));
    lamp.saturation = static_cast<uint8_t>(std::min(100u, l["sa"] | 0u));
    lamp.kelvin = kelvin_of(l["k"] | 0u);
    lamp.low = kelvin_of(l["lo"] | 0u);
    lamp.high = kelvin_of(l["hi"] | 0u);
    if (!(lamp.high > lamp.low)) lamp.low = lamp.high = 0;
    next.lamps.push_back(std::move(lamp));
  }
}
#ifdef SD_MOD_COVER_GROUPS
// A cover group's covers (firmware 0.57.0, app's cover_groups.py): what its page shows, in Home Assistant's order.
OWN_STACK void read_blinds(Extra &next, JsonVariant extra) {
  for (JsonVariant c : items(extra["covers"])) {
    if (next.blinds.size() == MAX_LAMPS) break;
    Blind blind;
    blind.entity = string(c["e"], 120);
    if (!valid_entity(blind.entity) || domain_of(blind.entity) != Domain::COVER) continue;
    blind.name = string(c["n"], 32);
    blind.state = string(c["s"], 16);
    blind.device_class = string(c["dc"], 16);
    blind.unavailable = is_one(c["u"]);
    blind.assumed = is_one(c["as"]);
    blind.supported = c["f"] | 0u;
    blind.position = number(c["p"]);
    blind.tilt = number(c["t"]);
    next.blinds.push_back(std::move(blind));
  }
}
#endif

inline void read_light_colour(Tile &tile, JsonObject a) {
  float hue = number(a["hs_color"][0]);
  float saturation = number(a["hs_color"][1]);
  tile.has_hs_color = std::isfinite(hue) && std::isfinite(saturation);
  tile.saturation = tile.has_hs_color ? std::lround(std::clamp(saturation, 0.0f, 100.0f)) : 0;
  if (std::isfinite(hue)) tile.hue = std::lround(std::clamp(hue, 0.0f, 360.0f));
  float kelvin = number(a["color_temp_kelvin"]);
  tile.white = std::isfinite(kelvin);
  if (std::isfinite(kelvin)) tile.kelvin = std::lround(std::clamp(kelvin, 1000.0f, 15000.0f));
  tile.min_kelvin = std::clamp(number(a["min_color_temp_kelvin"], 0), 0.0f, 15000.0f);
  tile.max_kelvin = std::clamp(number(a["max_color_temp_kelvin"], 0), 0.0f, 15000.0f);
}

// The energy card (app 0.4.77, firmware 0.47.0): the house now, split as Home Assistant's own live view splits it
// (screen_manager/app/energy_flow.py): which sources it has, their power, the flows between them, the batteries'
// charge, the sensor behind each source and the devices drawing power, biggest first.
OWN_STACK void read_energy(Extra &next, JsonVariant extra) {
  auto e = std::make_shared<energy_card::Data>();
  const unsigned has = extra["h"].is<unsigned>() ? extra["h"].as<unsigned>() : 0;
  e->solar = has & 1;
  e->grid = has & 2;
  e->battery = has & 4;
  auto watts = [](JsonVariant list, unsigned i) {
    const float v = number(list[i], 0);
    return std::isfinite(v) ? std::max(0.f, v) : 0.f;
  };
  JsonVariant p = extra["p"], f = extra["f"];
  e->solar_w = watts(p, 0);
  e->from_grid = watts(p, 1);
  e->to_grid = watts(p, 2);
  e->from_battery = watts(p, 3);
  e->to_battery = watts(p, 4);
  e->home = watts(p, 5);
  if (f.is<JsonArray>()) {
    e->s2h = watts(f, 0);
    e->s2g = watts(f, 1);
    e->s2b = watts(f, 2);
    e->g2h = watts(f, 3);
    e->g2b = watts(f, 4);
    e->b2h = watts(f, 5);
    e->b2g = watts(f, 6);
  }
  e->soc = extra["c"].is<int>() ? std::clamp(extra["c"].as<int>(), 0, 100) : -1;
  if (extra["e"].is<JsonArray>()) {
    e->solar_entity = string(extra["e"][0], 64);
    e->grid_entity = string(extra["e"][1], 64);
    e->battery_entity = string(extra["e"][2], 64);
    for (auto *id : {&e->solar_entity, &e->grid_entity, &e->battery_entity})
      if (!valid_entity(*id)) id->clear();
  }
  if (extra["u"].is<JsonArray>()) {
    const std::string *ids[3] = {&e->solar_entity, &e->grid_entity, &e->battery_entity};
    for (unsigned i = 0; i < 3; ++i)
      if (!ids[i]->empty())
        e->readings.push_back({*ids[i], string(extra["u"][i][0], 32), string(extra["u"][i][1], 16)});
  }
  for (JsonVariant dev : items(extra["d"])) {
    if (e->devices.size() == 8) break;
    energy_card::Device d;
    d.name = string(dev["n"], 48);
    d.entity = string(dev["e"], 64);
    if (!valid_entity(d.entity)) d.entity.clear();
    const uint32_t icon = tile_icon::codepoint(string(dev["i"], 8));
    d.icon = icon && has_icon_glyph(icon) ? icon : 0;
    d.w = std::max(0.f, number(dev["w"], 0));
    if (d.name.empty() || d.w <= 0) continue;
    if (!d.entity.empty()) e->readings.push_back({d.entity, string(dev["s"], 32), string(dev["u"], 16)});
    e->devices.push_back(std::move(d));
  }
  e->rest = std::max(0.f, number(extra["o"], 0));
  e->home_name = string(extra["n"], 32);
  next.energy = std::move(e);
}
#ifdef SD_MOD_ENERGY_HISTORY
// Used today or Solar today (module energy_history, app energy_history.tile): today's hours from the bottom up.
OWN_STACK void read_today(const Tile &tile, Extra &next, JsonVariant et) {
  namespace eh = energy_history;
  auto d = std::make_shared<eh::Data>();
  d->what = tile.entity == "screen.solar_today" ? eh::SOLAR : eh::USAGE;
  d->span = eh::DAY;
  d->used = number(et["u"], 0);
  for (JsonVariant key : items(et["k"])) {
    if (d->layers.size() == eh::MAX_SERIES) break;
    d->layers.push_back(eh::layer_of(string(key, 8)));
  }
  for (JsonVariant series : items(et["s"])) {
    if (d->series.size() == d->layers.size()) break;
    std::vector<float> values;
    if (series.is<JsonArray>())
      for (JsonVariant v : series.as<JsonArray>()) {
        if (values.size() == eh::MAX_BUCKETS) break;
        values.push_back(number(v));
      }
    d->series.push_back(std::move(values));
  }
  d->layers.resize(d->series.size());
  for (const auto &s : d->series) d->n = static_cast<uint8_t>(std::max<size_t>(d->n, s.size()));
  d->now = static_cast<int8_t>(std::clamp(et["now"] | -1, -1, int(d->n) - 1));
  if (et["f"].is<JsonArray>()) {
    d->forecast.assign(d->n, NAN);
    unsigned i = 0;
    for (JsonVariant v : items(et["f"])) {
      if (i == d->n) break;
      d->forecast[i++] = number(v);
    }
  }
  next.today = std::move(d);
}
#endif

// Which of the events sent it keeps: as many as fit (80 with PSRAM, 48 without: the app's budget of the message bounds
// what they hold), the nearest to now first, as the app orders them; the rest are counted with the ones the app left
// out, never dropped in silence. The app (calendar_feed.keeps) sends no more than that, so this only cuts an older
// app's message.
inline std::vector<bool> events_kept(JsonArray sent) {
  const size_t most = has_psram() ? 80 : 48;
  std::vector<bool> keep(sent.size(), true);
  if (sent.size() <= most) return keep;
  // Now as minutes of the day the app calls today (its messages are fresh: the screen's clock is on that day).
  const auto clock = now_time ? now_time() : esphome::ESPTime{};
  const long now_ = clock.is_valid() ? clock.hour * 60 + clock.minute : 0;
  std::vector<std::pair<long, size_t>> order;
  order.reserve(sent.size());
  size_t i = 0;
  for (JsonVariant e : sent) {
    const int s = e[0] | 0, f = e[1] | 0;
    order.emplace_back(f > now_ ? std::abs((long) s - now_) : 1000000000L + now_ - f, i++);
  }
  in_order(order, std::less<>());
  for (size_t k = most; k < order.size(); ++k) keep[order[k].second] = false;
  return keep;
}

// A calendar card (firmware 0.56.0+, calendar_card.h): today, the calendars' colours and names, the events the app
// filtered for this card (minutes from today 00:00), how many it left out, the notes of the event of the moment, and a
// mask a day for the month's glance. A board without PSRAM keeps 24 events (catalogue/calendar.yaml prices them).
OWN_STACK void read_calendar(Extra &next, JsonVariant c) {
  auto d = std::make_shared<calendar_card::Data>();
  if (c["d"].is<JsonArray>()) {
    d->year = c["d"][0] | 0;
    d->month = std::clamp(c["d"][1] | 1, 1, 12);
    d->day = std::clamp(c["d"][2] | 1, 1, 31);
    d->weekday = std::clamp(c["d"][3] | 0, 0, 6);
  }
  if (c["r"].is<JsonArray>()) {
    d->from = std::clamp(c["r"][0] | 0, -62, 0);
    d->to = std::clamp(c["r"][1] | 7, 0, 62);
  }
  for (JsonVariant k : items(c["c"])) {
    if (d->colors.size() == 8) break;
    d->colors.push_back(k[0].is<uint32_t>() ? (k[0].as<uint32_t>() & 0xFFFFFF) : 0);
    d->names.push_back(string(k[1], 32));
  }
  const JsonArray sent = c["e"].as<JsonArray>();
  const std::vector<bool> keep = events_kept(sent);
  size_t at = 0;
  for (JsonVariant e : sent) {
    if (!keep[at++]) continue;
    calendar_card::Event ev;
    ev.start = e[0] | 0;
    ev.end = e[1] | 0;
    ev.flags = (uint8_t) (e[2] | 0);
    ev.cal = (uint8_t) std::clamp(e[3] | 0, 0, 7);
    ev.title = string(e[4], 64);
    ev.place = string(e[5], 40);
    if (ev.end <= ev.start) ev.end = ev.start + 1;
    d->events.push_back(std::move(ev));
  }
  in_order(d->events, [](const calendar_card::Event &a, const calendar_card::Event &b) { return a.start < b.start; });
  d->left_out = std::max(0, c["m"] | 0) + (int) std::count(keep.begin(), keep.end(), false);
  d->asks = is_one(c["a"]);
  d->notes = string(c["n"], 200);
  if (c["g"].is<JsonArray>()) {
    d->glance_from = std::clamp(c["g"][0] | 0, -62, 0);
    for (JsonVariant mask : items(c["g"][1])) {
      if (d->glance.size() == 62) break;
      d->glance.push_back((uint8_t) (mask | 0));
    }
  }
  if (c["b"].is<JsonArray>()) {
    d->book_on = string(c["b"][0], 128);
    if (domain_of(d->book_on) != Domain::CALENDAR) d->book_on.clear();
    d->book_place = string(c["b"][1], 48);
    d->book_title = string(c["b"][2], 48);
  }
  next.calendar = std::move(d);
}
#ifdef SD_MOD_TEXT_CARD
// A template tile (module text_card, firmware 0.58.0+, app text_tile.py): {"v":1,"r":[rows]} or {"v":1,"e":why}. A row
// is [kind, runs], a table row [kind, [runs per cell]]; a run is [tone, text]. Whatever a message says, a tile keeps
// text_card's caps: rows, cells, runs and bytes, in PSRAM.
OWN_STACK void read_text_card(Extra &next, JsonVariant md) {
  auto d = std::make_shared<text_card::Data>();
  const unsigned most = text_card::bytes_for(hw::caps().psram_bytes);
  unsigned bytes = 0;
  auto runs_of = [&](JsonVariant list, text_card::Runs &out) {
    if (!list.is<JsonArray>()) return;
    for (JsonVariant r : list.as<JsonArray>()) {
      if (out.size() == text_card::MAX_RUNS || bytes >= most) break;
      const char *s = r[1].is<const char *>() ? r[1].as<const char *>() : "";
      const size_t n = std::min<size_t>(strlen(s), most - bytes);
      bytes += n;
      out.push_back({static_cast<uint8_t>(std::min<unsigned>(r[0] | 0u, text_card::TONES - 1)), roomy::Text(s, n)});
    }
  };
  if (md["e"].is<const char *>()) {
    d->failed = true;
    d->error = roomy::text(string(md["e"], 160));
  } else if (md["r"].is<JsonArray>()) {
    for (JsonVariant r : items(md["r"])) {
      if (d->rows.size() == text_card::MAX_ROWS || bytes >= most) break;
      const std::string kind = string(r[0], 4);
      text_card::Row row;
      row.kind = kind == "h"    ? text_card::HEAD
                 : kind == "li" ? text_card::BULLET
                 : kind == "t"  ? text_card::ROW
                 : kind == "th" ? text_card::HEAD_ROW
                                : text_card::TEXT;
      if (row.kind == text_card::ROW || row.kind == text_card::HEAD_ROW) {
        for (JsonVariant cell : items(r[1])) {
          if (row.cells.size() == text_card::MAX_CELLS) break;
          row.cells.emplace_back();
          runs_of(cell, row.cells.back());
        }
      } else {
        row.cells.emplace_back();
        runs_of(r[1], row.cells.back());
      }
      if (!row.cells.empty()) d->rows.push_back(std::move(row));
    }
  }
  next.text = std::move(d);
}
#endif

#ifdef SD_MOD_TODO
// A to-do card (module todo, firmware 0.61.0+, app todo_feed.py): {"v":1,"f":may,"n":open,"d":done,"i":[items],
// "s":[names to offer]}, or {"v":1,"w":1} while the app has no list yet. An item is [number, flags, name, days?].
// Whatever a message says, a card keeps todo's caps, in PSRAM.
OWN_STACK void read_todo(Extra &next, JsonVariant list) {
  auto d = std::make_shared<todo::Data>();
  d->waiting = is_one(list["w"]);
  d->may = static_cast<uint8_t>(list["f"] | 0u);
  d->open = static_cast<uint16_t>(std::min<unsigned>(list["n"] | 0u, 65535));
  d->done = static_cast<uint16_t>(std::min<unsigned>(list["d"] | 0u, 65535));
  for (JsonVariant row : items(list["i"])) {
    if (d->items.size() == todo::MAX_ITEMS) break;
    if (!row.is<JsonArray>() || !row[2].is<const char *>()) continue;
    todo::Item item;
    item.id = row[0] | 0u;
    item.flags = static_cast<uint8_t>((row[1] | 0u) & (todo::DONE | todo::LATE));
    if (row[3].is<int>()) {
      item.days = static_cast<int16_t>(std::clamp<int>(row[3] | 0, -9999, 9999));
      item.flags |= todo::HAS_DUE;
    }
    item.text = roomy::text(string(row[2], todo::SUMMARY_BYTES));
    d->items.push_back(std::move(item));
  }
  for (JsonVariant name : items(list["s"])) {
    if (d->offers.size() == todo::MAX_OFFERS) break;
    if (name.is<const char *>()) d->offers.push_back(roomy::text(string(name, 48)));
  }
  next.todo = std::move(d);
}
#endif

#ifdef SD_MOD_CAMERA_CONTROLS
// An entity of the type a control needs, or none.
inline std::string of_domain(JsonVariant value, Domain domain) {
  std::string entity = string(value, 120);
  return domain_of(entity) == domain && valid_entity(entity) ? entity : std::string();
}

// A select of the camera's device: [entity, the one chosen, its options (each with its words, as `pairs`), its name].
inline void read_select(JsonVariant v, std::string &entity, int &chosen, std::vector<camera_controls::Choice> &list,
                        std::string &name, bool pairs) {
  if (!v.is<JsonArray>() || v.size() < 3 || !v[2].is<JsonArray>()) return;
  entity = of_domain(v[0], Domain::SELECT);
  if (entity.empty()) return;
  for (JsonVariant o : items(v[2])) {
    if (list.size() == camera_controls::MOST_CHOICES) break;
    if (pairs) list.push_back({string(o[0], 40), string(o[1], 24)});
    else list.push_back({string(o, 24), string(o, 24)});
  }
  chosen = std::clamp(v[1] | -1, -1, (int) list.size() - 1);
  name = string(v[3], 32);
}

// A camera's controls (module camera_controls, camera_controls.h, app camera_card.py): the entities its device is
// steered and switched with, each checked here, and where its keys and its panel stand.
OWN_STACK void read_camera_controls(Extra &next, JsonVariant c) {
  auto d = std::make_shared<camera_controls::Data>();
  for (size_t i = 0; i < 4 && i < c["mv"].size(); ++i) d->move[i] = of_domain(c["mv"][i], Domain::BUTTON);
  d->stop = of_domain(c["st"], Domain::BUTTON);
  d->home = of_domain(c["hm"], Domain::BUTTON);
  if (c["z"].is<JsonArray>() && c["z"].size() >= 5) {
    d->zoom = of_domain(c["z"][0], Domain::NUMBER);
    d->zoom_min = c["z"][1] | 0.0f;
    d->zoom_max = c["z"][2] | 0.0f;
    d->zoom_step = c["z"][3] | 1.0f;
    d->zoom_value = c["z"][4] | 0.0f;
  }
  if (c["zk"].is<JsonArray>() && c["zk"].size() >= 2) {
    d->zoom_in = of_domain(c["zk"][0], Domain::BUTTON);
    d->zoom_out = of_domain(c["zk"][1], Domain::BUTTON);
  }
  read_select(c["pr"], d->presets, d->preset, d->preset_list, d->presets_name, false);
  read_select(c["md"], d->mode, d->mode_chosen, d->modes, d->mode_name, true);
  for (JsonVariant r : items(c["sw"])) {
    if (d->switches.size() == camera_controls::MOST_SWITCHES) break;
    camera_controls::Switch sw;
    sw.entity = string(r[0], 120);
    // A switch of the panel: a switch, a light or a siren of the camera's device (a siren is no tile's domain).
    const auto domain = sw.entity.substr(0, sw.entity.find('.'));
    if (!entity_id(sw.entity) ||
        (domain != "switch" && domain != "input_boolean" && domain != "light" && domain != "siren"))
      continue;
    sw.role = string(r[1], 12);
    sw.name = string(r[2], 32);
    sw.on = is_one(r[3]);
    sw.kind = static_cast<camera_controls::Kind>(std::clamp(r[4] | 0, 0, 3));
    d->switches.push_back(std::move(sw));
  }
  d->privacy = is_one(c["pv"]);
  d->panel = (c["pn"] | 1) != 0;
  d->tile_keys = static_cast<uint8_t>(std::clamp(c["tk"] | 0, 0, 2));
  if (d->any()) next.camera_controls = std::move(d);
}
#endif

// An alarm panel (app 0.3.8+, firmware 0.3.3+): how it takes codes, who changed it, and a delay's end.
inline void read_alarm(Extra &next, JsonObject a, JsonVariant extra) {
  next.code_format = string(a["code_format"], 8);
  next.changed_by = string(a["changed_by"], 48);
  next.arm_code_free = a["code_arm_required"].is<bool>() && !a["code_arm_required"].as<bool>();
  next.code_saved = is_one(extra["dc"]);
  next.alarm_end = whole(extra["ae"]);
  next.alarm_delay = whole(extra["ad"]);
}

// A lock (firmware 0.5.0+): its code_format (a regular expression), who changed it and whether Home Assistant keeps a
// default code for it (never the code).
inline void read_lock(Extra &next, JsonObject a, JsonVariant extra) {
  next.code_format = string(a["code_format"], 48);
  next.changed_by = string(a["changed_by"], 48);
  next.code_saved = is_one(extra["dc"]);
}

// What this type of tile brings besides the attributes every type is asked for.
inline void read_type(Tile &tile, Extra &next, JsonObject a, JsonVariant extra) {
  switch (tile.domain()) {
    case Domain::ALARM_CONTROL_PANEL: return read_alarm(next, a, extra);
    case Domain::CALENDAR:
      if (extra["cal"].is<JsonObject>()) read_calendar(next, extra["cal"]);
      return;
#ifdef SD_MOD_CAMERA_CONTROLS
    case Domain::CAMERA:
      if (extra["cc"].is<JsonObject>()) read_camera_controls(next, extra["cc"]);
      return;
#endif

#ifdef SD_MOD_COVER_GROUPS
    case Domain::COVER: return read_blinds(next, extra);
#endif
    case Domain::HUMIDIFIER: return read_humidifier(tile, next, a);
    case Domain::LIGHT: return read_lamps(next, extra);
    case Domain::LOCK: return read_lock(next, a, extra);
    case Domain::MEDIA_PLAYER: return read_player(next, extra);
    case Domain::NUMBER:
    case Domain::INPUT_NUMBER: return read_number(tile, a);
#ifdef SD_MOD_TODO
    case Domain::TODO:
      if (is_one(extra["todo"]["v"])) read_todo(next, extra["todo"]);
      return;
#endif
    case Domain::VACUUM: return read_vacuum(tile, next, extra);
    case Domain::WATER_HEATER: return read_water_heater(tile, next, a);
    case Domain::WEATHER: return read_weather(tile, next, a);
    default: break;
  }
  if (tile_controls::text_entity(tile.domain())) return read_text_field(tile, a);
  if (tile.is_energy() && extra["p"].is<JsonArray>()) return read_energy(next, extra);
#ifdef SD_MOD_ENERGY_HISTORY
  if (tile.is_energy_today() && extra["et"].is<JsonObject>()) return read_today(tile, next, extra["et"]);
#endif

#ifdef SD_MOD_TEXT_CARD
  if (tile.is_text() && is_one(extra["md"]["v"])) return read_text_card(next, extra["md"]);
#endif
}

}  // namespace runtime_tiles::receiver
#endif  // PAGE_RECEIVER
