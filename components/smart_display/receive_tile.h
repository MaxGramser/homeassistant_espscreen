#pragma once
// A tile as the app sends it: `tile` with a new layout, `state` whenever Home Assistant reports something, `value` for
// a sensor's new state alone. What someone chose for it is read by receive_options.h, what its type brings by
// receive_types.h; here is what every tile has.
//
// Part of page_receiver.cpp, which includes it in its place and says what a message is; ESPHome also includes every
// header of a component on its own, and this one is empty there (PAGE_RECEIVER). Proven by tools/compare_glass.py and
// tests/test_layout_audit.py, whose every tile and card arrives through it.
#ifdef PAGE_RECEIVER
namespace runtime_tiles::receiver {

// A key of a bedside clock (firmware 0.8.0+) names its clock (`in`) and its place under it (`k`) instead of a slot. It
// is a tile in every other way: its state, its tap, its hold and its card are a tile's.
inline bool place_key(Message &msg, unsigned index, const std::string &entity) {
  if (!msg["k"].is<unsigned>() || page_entity(entity) || domain_of(entity) == Domain::SCREEN) return false;
  const unsigned parent = msg["in"].as<unsigned>(), key = msg["k"].as<unsigned>();
  if (parent >= model.count || parent == index || key >= BEDSIDE_KEYS) return false;
  for (size_t i = 0; i < model.count; ++i) {
    const Tile &other = model.tiles[i];
    if (i != index && other.received && other.parent == static_cast<int16_t>(parent) && other.key == key) return false;
  }
  model.tiles[index].parent = static_cast<int16_t>(parent);
  model.tiles[index].key = static_cast<uint8_t>(key);
  return true;
}

// A tile of the top bar (firmware 0.56.0+): no cell and no clock, only its card, which a tap on its item opens.
inline bool place_in_bar(unsigned index, const std::string &entity) {
  if (page_entity(entity) || domain_of(entity) == Domain::SCREEN || entity.rfind("plugin:", 0) == 0) return false;
  model.tiles[index].parent = Tile::BAR_TILE;
  return true;
}

inline bool place_on_page(Message &msg, unsigned index, const std::string &entity, const std::string &size) {
  if (!msg["slot"].is<unsigned>() || !page_protocol::accepts_size(size, grid.columns, grid.rows)) return false;
  const unsigned slot = msg["slot"].as<unsigned>();
  const bool square = size == "square";
  unsigned columns = 0, rows = 0;
  const bool placed = page_protocol::span_of(size, columns, rows)
                          ? model.valid_placement(index, slot, false, columns > 1, rows, columns)
                          : model.valid_placement(index, slot, size == "full", size == "wide" || square,
                                                  size == "tall" || square ? 2 : 1, 0);
  if (!placed || (page_entity(entity) && page_number(entity) > model.pages)) return false;
  model.slots[index] = slot;
  return true;
}

// Where a tile of a new layout stands. It has no other place until the next layout.
OWN_STACK bool place(Message &msg, unsigned index, const std::string &entity) {
  // A layout past this screen's memory (firmware 0.34.0+): an app that does not ask the screen's budget can send more
  // than it holds, and a screen that runs out halfway loses its Wi-Fi link while it runs on, out of reach until someone
  // resets it (bench 2026-10-03). Below the floor the transfer stops here: the screen lets go of the tiles it took,
  // refuses the layout and stays reachable.
  if (!transfer.active && heap_room && heap_room() < tile_memory::LOW_WATER) {
    abandon_layout();
    return msg.refuse("Error: insufficient layout memory");
  }
  if (transfer.active || index >= model.count || model.tiles[index].received || !valid_entity(entity) ||
      !msg["o"].is<JsonObject>())
    return false;
  const std::string size = string(msg["o"]["size"]);
  const bool key = msg["in"].is<unsigned>(), bar = !key && is_one(msg["bar"]);
  if ((key || bar) && !size.empty()) return false;
  if (!(key   ? place_key(msg, index, entity)
        : bar ? place_in_bar(index, entity)
              : place_on_page(msg, index, entity, size)))
    return false;
  // Any entity may stand on several tiles (firmware 0.16.0+), each its own index; the bedside clock stays one, as its
  // keys name it.
  if (entity == "screen.nightstand")
    for (size_t i = 0; i < model.count; ++i)
      if (i != index && model.tiles[i].received && model.tiles[i].entity == entity) return false;
  model.tiles[index].entity = entity;
  return true;
}

// The state's word. A text's value is its state (text, input_text, docs/TEXT_ENTITY.md): kept whole where its field can
// send it back (module text_edit), up to Home Assistant's 255 characters, so it never sends a value cut short. A board
// without the field keeps what any tile keeps: its tile shows no more.
inline std::string state_of(Message &msg, const Tile &tile) {
#ifdef SD_MOD_TEXT_EDIT
  if (tile_controls::text_entity(tile.domain())) return string(msg["state"], tile_controls::TEXT_BYTES);
#endif
  return string(msg["state"]);
}

// Whether what a finger asked for has come: the fingerprint of state, attributes and extras (a vacuum's mode or water
// select changes only there), hashed while serializing so no copy of the message stays behind.
inline void observe(Message &msg, Tile &tile, const std::string &state) {
  Fingerprint hash;
  hash.add(state);
  hash.write('\n');
  serializeJson(msg["a"], hash);
  if (!msg["x"].isNull()) serializeJson(msg["x"], hash);
  const bool was_confirmed = tile.confirmed;
  tile.observe(hash.value);
  if (tile.pending && !tile.local_feedback && !was_confirmed && tile.confirmed)
    ESP_LOGI("runtime_action", "HA state received entity=%s elapsed=%u ms", tile.entity.c_str(),
             (unsigned) (esphome::millis() - tile.pending_since));
}

// A tap's own Home Assistant action (app 0.2.67+): {"s": action, "d": [[key, text]], "t": [[key, template]]}.
OWN_STACK void read_action(Extra &next, JsonVariant action) {
  std::string service = string(action["s"], 64);
  if (!valid_action(service)) return;
  const auto read_pairs = [](JsonVariant list, std::vector<std::pair<std::string, std::string>> &out) {
    for (JsonVariant pair : items(list)) {
      if (out.size() == 8 || !pair.is<JsonArray>() || pair.size() != 2) continue;
      std::string key = string(pair[0], 32);
      if (!key.empty()) out.emplace_back(std::move(key), string(pair[1], 400));
    }
  };
  next.action = std::move(service);
  read_pairs(action["d"], next.action_data);
  read_pairs(action["t"], next.action_templates);
}

// What came with the layout and a state does not repeat.
inline void keep_from_layout(Extra &saved, Extra &next) {
  next.action = std::move(saved.action);
  next.action_data = std::move(saved.action_data);
  next.action_templates = std::move(saved.action_templates);
  next.plugin_options = std::move(saved.plugin_options);
  next.plugin_entity = std::move(saved.plugin_entity);
}

#ifdef USE_TESSERA_PLUGINS
// A plugin tile (docs/PLUGINS.md): its options come with the layout, its data with every state; both stay as the JSON
// they came in, for the plugin to read (plugin_host::render). A plugin's data is what the add-on mapped from the
// plugin's fetch, bounded there; the 4 KB message bounds it here.
inline void read_plugin(Extra &next, JsonVariant options, JsonVariant extra) {
  if (!options.isNull()) {
    if (options["plugin"].is<JsonObject>()) serializeJson(options["plugin"], next.plugin_options);
    // Of any domain the plugin's manifest names, also one Tessera draws no tile for (plant.*): the app checked it.
    const std::string bound = string(options["pe"], 120);
    if (entity_id(bound) && domain_of(bound) != Domain::SCREEN) next.plugin_entity = bound;
  }
  if (extra.is<JsonObject>()) serializeJson(extra, next.plugin_state);
}
#endif

// The last hours of a value, for the line on its tile.
inline void read_history(Tile &tile, JsonVariant history) {
  tile.has_history = false;
  if (history["values"].is<JsonArray>()) {
    tile.history.assign(24, NAN);
    unsigned i = 0;
    for (JsonVariant value : items(history["values"])) {
      if (i == 24) break;
      tile.history[i++] = number(value);
    }
    tile.has_history = i > 0;
    tile.history_hours = std::clamp(history["hours"].as<unsigned>(), 1u, 24u);
  } else if (!tile.history.empty()) {
    tile.history.clear();
    tile.history.shrink_to_fit();
  }
}

inline void read_choices(std::vector<std::string> &out, JsonVariant list) {
  for (JsonVariant option : items(list)) {
    if (out.size() == 16) break;
    out.push_back(string(option, 48));
  }
}

// The attributes, as Home Assistant names them. Every type is asked for all of them: one that is missing is no value.
OWN_STACK void read_attributes(Tile &tile, Extra &next, JsonObject a) {
  tile.supported = a["supported_features"].as<uint32_t>();
  tile.device_class = string(a["device_class"], 24);
  tile.unit = string(a["unit_of_measurement"], 20);
  tile.battery = number(a["battery_level"]);
  tile.volume = number(a["volume_level"]);
  tile.muted = yes(a["is_volume_muted"]);
  tile.brightness = number(a["brightness"]);
  tile.percentage = number(a["percentage"]);
  tile.position = number(a["current_position"]);
  tile.current = number(a["current_temperature"]);
  tile.target = number(a["temperature"]);
  tile.humidity = number(a["current_humidity"]);
  tile.minimum = number(a["min_temp"], 7);
  tile.maximum = number(a["max_temp"], 35);
  tile.step = number(a["target_temp_step"], 0.5f);
  tile.secret = false;
  tile.modes = list(a["supported_color_modes"]);
  read_light_colour(tile, a);
  next.tilt = number(a["current_tilt_position"]);
  next.media_title = string(a["media_title"], 80);
  next.hvac_action = string(a["hvac_action"], 24);
  next.hvac_modes = list(a["hvac_modes"]);
  next.fan_modes = list(a["fan_modes"]);
  next.swing_modes = list(a["swing_modes"]);
  next.fan_mode = string(a["fan_mode"], 48);
  next.swing_mode = string(a["swing_mode"], 48);
  next.target_low = number(a["target_temp_low"]);
  next.target_high = number(a["target_temp_high"]);
  // Sixteen options at most (firmware 0.3.3, eight before): the select card pages through what it cannot show at once.
  // A remote's activities and the one it runs (firmware 0.22.0+) are listed as a select's options, and Home Assistant
  // names them only where the remote supports ACTIVITY.
  read_choices(next.options, a["options"]);
  if (tile_controls::list_supported("activity_list", tile.supported)) read_choices(next.options, a["activity_list"]);
  next.activity = string(a["current_activity"], 48);
  next.fan_speed = string(a["fan_speed"], 48);
  if (tile_controls::list_supported("fan_speed_list", tile.supported))
    for (JsonVariant speed : items(a["fan_speed_list"])) {
      if (next.fan_speeds.size() == 4) break;
      next.fan_speeds.push_back(string(speed, 48));
    }
}

// The extras any type may bring: what the app works out for the screen, as it converts time zones and reads the device
// behind the entity.
OWN_STACK void read_extras(Tile &tile, Extra &next, JsonVariant extra) {
  tile.last_run = whole(extra["last"]);
  tile.running = extra["run"].as<bool>();  // an automation whose actions run right now (firmware 0.7.0+)
  tile.energy_device = is_one(extra["eh"]);
  if (!std::isfinite(tile.battery)) tile.battery = number(extra["bat"]);
  next.charging = is_one(extra["chg"]);
  next.sunrise = string(extra["rise"], 5);
  next.sunset = string(extra["set"], 5);
#ifdef SD_MOD_SCENE_TILES
  next.air = air_of(extra["air"]);
#endif
  next.timer_end = whole(extra["end"]);
  next.duration = string(extra["dur"], 16);
  next.remaining = string(extra["rem"], 16);
  // A remote's keypad (firmware 0.22.0+): eleven commands, an empty one for a key the remote lacks.
  for (JsonVariant key : items(extra["keys"])) {
    if (next.keypad.size() == 11) break;
    next.keypad.push_back(string(key, 32));
  }
  if (next.keypad.size() != 11) next.keypad.clear();
  // The media card (firmware 0.2.64+, app 0.2.77+): the artist, the album, the track's length and position, and a mark
  // of the cover picture; an app from before sends none of them and the card shows what it has.
  next.media_artist = string(extra["artist"], 80);
  next.media_album = string(extra["album"], 80);
  next.media_picture = string(extra["pic"], 16);
  next.media_duration = whole(extra["dur"]);
  next.media_position = whole(extra["pos"]);
  next.media_position_at = whole(extra["at"]);
  next.room = string(extra["room"], 32);
  next.state_word = string(extra["w"], 32);
  // A value of this entity the second line was set to: the finished line, or seconds for a moment in time.
  next.subtitle = string(extra["s"], 64);
  next.subtitle_at = whole(extra["sm"]);
  // A map card's movement mark (app 0.4.33): a hash, never a place. A changed mark is a changed picture.
  next.map_mark = string(extra["mk"], 16);
}

// The name and the state's word, and what follows from a change of either.
inline void take_state(Tile &tile, std::string name, std::string state, bool initial) {
  if (!initial && tile.is_key() && name != tile.name) refresh_tile(tile.parent, redraw_log::TileWhy::appearance);
  tile.name = std::move(name);
  const std::string before = std::move(tile.state);
  tile.state = std::move(state);
  if (tile.domain() == Domain::VACUUM) {
    vacuum_live::said(tile.entity, tile.state);  // it answered: a start is over, whatever it says
    if (tile.state == "cleaning" && !before.empty() && before != "cleaning" && before != "paused" && before != "error")
      vacuum_live::begins(tile.entity);
  }
  if (!initial && tile.received && before != tile.state) tile.changed_at = std::max<uint32_t>(1, esphome::millis());
}

// What a finger changed stays in front of a message from before it, and ends with Home Assistant's own word
// (docs/OPTIMISTIC.md).
inline void settle_changes(Tile &tile) {
  wish_reported(tile);
  // A held slider keeps its value in front of the fade (after the wish: an off light a slider turned on stays on).
  tile.slider_reported(esphome::millis());
  // A cover on its way keeps its target in front of the reports from the way (cover_travel.h).
  tile.travel_reported(esphome::millis());
  // Home Assistant reports the edited value: the -/+ pill follows its state again. A range does so end by end.
  if (!tile.edit_sent) return;
  const auto arrived = [](float reported, float edited) { return std::fabs(reported - edited) < 0.051f; };
  if (tile_controls::climate_range(tile)) {
    if (arrived(tile.extra().target_low, tile.edit_value)) tile.edit_value = NAN;
    if (arrived(tile.extra().target_high, tile.edit_high)) tile.edit_high = NAN;
  } else if (std::isfinite(tile.edit_value) && arrived(tile_controls::edit_target(tile), tile.edit_value)) {
    tile.edit_value = NAN;
  }
}

// Reads what only some tiles carry and gives it to the tile in one go (Tile::set_extra).
//
// Short of memory inside the chip (tile_memory.h, firmware 0.34.0+) the state and its attributes still arrive, but the
// extras wait, and a tile without a block of extras gets none, so a layout past what the screen holds makes tiles
// plainer instead of restarting the screen. Whether an alarm or a lock asks for a code is never left out (coded()):
// without it the screen would offer no keypad and send the action bare.
OWN_STACK bool read_tile(Message &msg, Tile &tile, bool initial) {
  const bool short_now = heap_room && heap_room() < tile_memory::LOW_WATER;
  const bool lean = short_now && !tile.coded();
  if (short_now) {
    memory_short_at = std::max<uint32_t>(1, esphome::millis());
    shed_extras();
  }
  // On the heap, not in this frame: an Extra takes 1,284 bytes on a P4 (docs/ARCHITECTURE.md, "The loop's stack").
  std::unique_ptr<Extra> next(new (std::nothrow) Extra());
  if (!next) return msg.refuse("Error: no memory for " + tile.entity);
  const JsonObject a = msg["a"].as<JsonObject>();
  const JsonVariant extra = lean ? JsonVariant() : msg["x"].as<JsonVariant>();
  const JsonVariant options = initial ? msg["o"].as<JsonVariant>() : JsonVariant();
  if (initial) read_action(*next, options["act"]);
  else if (Extra *saved = tile.extra_ptr()) keep_from_layout(*saved, *next);
#ifdef USE_TESSERA_PLUGINS
  if (tile.is_plugin()) read_plugin(*next, options, extra);
#endif
  read_history(tile, msg["history"]);
  read_attributes(tile, *next, a);
  read_extras(tile, *next, extra);
  read_forecast(*next, extra);
  read_effects(*next, a, extra);
  read_type(tile, *next, a, extra);
  const bool wanted = !next->empty();
  tile.set_extra(std::move(*next), !lean);
  if (wanted && !tile.extra_ptr()) memory_short_at = std::max<uint32_t>(1, esphome::millis());
  return true;
}

// The tile again, where it stands and on its open card.
inline void show_tile(unsigned index) {
  Tile &tile = model.tiles[index];
  refresh_tile(index, redraw_log::TileWhy::state);
  if (active_index == static_cast<int>(index)) detail_update(tile);
}

// Its cards draw it anew the next time they stand on the glass.
inline void heard(unsigned index) {
  for (auto &w : widgets)
    if (w.index == index) w.paint_again();
  last_received = esphome::millis();
}

// A tile of a new layout (`tile`: its place, its options and its state), or a new state of one that stands (`state`).
OWN_STACK bool on_tile(Message &msg) {
  const bool initial = msg.op == "tile";
  if (!msg["i"].is<unsigned>() || !msg["a"].is<JsonObject>() || !msg["state"].is<const char *>() ||
      !msg["name"].is<const char *>())
    return false;
  const unsigned index = msg["i"].as<unsigned>();
  const std::string entity = string(msg["entity"], 120);
  if (initial) {
    if (!place(msg, index, entity)) return false;
  } else if (!msg["o"].isNull() || !msg["slot"].isNull() || !model.accepts(index, entity)) {
    return msg.refuse("Error: outdated tile or configuration in state");
  }
  Tile &tile = model.tiles[index];
  std::string state = state_of(msg, tile);
  const std::string before = tile.state;
  observe(msg, tile, state);
  if (initial) read_options(tile, msg["o"]);
  else tile.icon = icon_text(msg["icon"]);
  take_state(tile, string(msg["name"], 80), std::move(state), initial);
  if (!read_tile(msg, tile, initial)) return false;
  settle_changes(tile);
  tile.received = true;
  heard(index);
  if (initial) {
    transfer.tile(index);
    return msg.answer("Loading tiles");
  }
  show_tile(index);
  if (tile.domain() == Domain::ALARM_CONTROL_PANEL) {
    alarm_state_arrived(index, before);
    // Why the integration did not do what was asked, where it says (the app's alarm_screens.refusal): a message of its
    // own beside the state, so nothing of it is kept on the tile.
    JsonVariant af = msg["x"]["af"];
    if (af[0].is<uint32_t>()) alarm_told(tile.entity, af[0].as<uint32_t>(), string(af[1], 8), string(af[2], 48));
  }
  if (tile.domain() == Domain::LOCK) lock_state_arrived(index, before);
  refresh_detail(index);
  return msg.taken();
}

// A sensor's new state alone (the hello's "short_values"; docs/PAGES.md "A value alone"): the app sends it in place of
// a whole state message when nothing but the state, and perhaps the icon, changed since the last one this screen
// acknowledged. Every message is an action that Home Assistant's recorder keeps, so a power sensor's second-by-second
// reports now cost it a short line instead of the tile's name, attributes and day of history each time (GitHub #539).
// The rest of the tile stays as that last state message left it.
OWN_STACK bool on_value(Message &msg) {
  if (!msg["i"].is<unsigned>() || !msg["state"].is<const char *>()) return false;
  const unsigned index = msg["i"].as<unsigned>();
  const std::string entity = string(msg["entity"], 120);
  if (!model.accepts(index, entity) || !model.tiles[index].received || domain_of(entity) != Domain::SENSOR)
    return msg.refuse("Error: outdated tile or configuration in state");
  Tile &tile = model.tiles[index];
  if (!msg["icon"].isNull()) tile.icon = icon_text(msg["icon"]);
  std::string state = string(msg["state"]);
  // A new fingerprint for a new state, as a state message gives one (a sensor has no wish waiting on it).
  Fingerprint hash;
  hash.add(state);
  hash.write('\n');
  hash.add(std::to_string(tile.revision));
  tile.observe(hash.value);
  take_state(tile, std::string(tile.name), std::move(state), false);
  heard(index);
  show_tile(index);
  refresh_detail(index);
  return msg.taken();
}

}  // namespace runtime_tiles::receiver
#endif  // PAGE_RECEIVER
