#pragma once
// A tile's options: what someone chose for it in the editor (docs/CATALOGUE.md), which comes with the layout and stays
// until the next one. A choice this firmware does not know reads as no choice.
//
// Part of page_receiver.cpp, which includes it in its place and says what a message is; ESPHome also includes every
// header of a component on its own, and this one is empty there (PAGE_RECEIVER). Proven by tools/compare_glass.py and
// tests/test_layout_audit.py, whose every tile and card arrives through it.
#ifdef PAGE_RECEIVER
namespace runtime_tiles::receiver {

// A calendar card's choices (firmware 0.56.0+): its look, when an event "starts soon", its full screen's first view, a
// week from Monday, fixed hours in the week and the month's week numbers.
inline void read_calendar_options(Tile &tile, JsonVariant options) {
  tile.calendar_busy_free = string(options["style"], 12) == "busy_free";
  tile.calendar_soon = options["soon"].is<int>() ? (uint8_t) std::clamp(options["soon"].as<int>(), 0, 120) : 0;
  tile.calendar_view = string(options["start_view"], 8);
  tile.calendar_room = string(options["style"], 12) == "room";
  tile.calendar_monday = string(options["week_start"], 8) == "monday";
  tile.calendar_hours_from = tile.calendar_hours_to = 0;
  if (options["hours"].is<JsonArray>()) {
    const int a = options["hours"][0] | 0, b = options["hours"][1] | 0;
    if (a >= 0 && b <= 24 && b - a >= 4) {
      tile.calendar_hours_from = (uint8_t) a;
      tile.calendar_hours_to = (uint8_t) b;
    }
  }
  tile.calendar_week_numbers = yes(options["week_numbers"]);
}
#ifdef SD_MOD_LIGHT_PRESETS
// A setting of the lamp's device that goes with a preset, as the app sends it: a select's option or a number's value.
inline bool read_setting(JsonVariant pair, light_presets::Setting &out) {
  out.entity = string(pair[0], 120);
  if (!valid_entity(out.entity)) return false;
  switch (domain_of(out.entity)) {
    case Domain::NUMBER:
      if (!pair[1].is<float>()) return false;
      out.number = pair[1].as<float>();
      out.text = effects_page::number_text(out.number);
      return true;
    case Domain::SELECT: out.text = string(pair[1], 64); return !out.text.empty();
    default: return false;
  }
}

// A light's presets (module light_presets): at most four, as the app keeps them; one the screen cannot take is left
// out.
OWN_STACK void read_presets(Tile &tile, JsonVariant options) {
  tile.presets.reset();
  if (tile.domain() != Domain::LIGHT) return;
  auto ps = std::make_shared<light_presets::Presets>();
  for (JsonVariant p : items(options["presets"])) {
    if (ps->count == light_presets::MAX) break;
    auto preset =
        light_presets::make(p["b"] | 0, p["k"] | 0, p["h"] | -1, p["s"] | -1, !p["k"].isNull(), !p["h"].isNull());
    preset.effect = string(p["fx"], 64);
    for (JsonVariant pair : items(p["rw"])) {
      light_presets::Setting setting;
      if (preset.settings.size() == 4) break;
      if (read_setting(pair, setting)) preset.settings.push_back(std::move(setting));
    }
    if (preset.valid()) ps->items[ps->count++] = preset;
  }
  ps->levels = yes(options["preset_levels"]);
  if (ps->count) tile.presets = ps;
}
#endif

inline Tile::Press press_of(const std::string &text) {
  const auto p = button_press::parse(text, grid.pages());
  Tile::Press out;
  out.event = p.event;
  out.page = p.page;
  out.local = p.local;
  return out;
}

// The presses someone chose (docs/BUTTON.md), a button's or any other tile's: the tap, the hold, whether a tap asks
// first and the tile's key in the app; and a button's look. A tile without a word for either has its own tap and hold.
OWN_STACK void read_button(Tile &tile, JsonVariant options) {
  tile.button.reset();
  if (!tile.is_button() && !options["bt"].is<const char *>() && !options["bh"].is<const char *>()) return;
  auto b = std::make_shared<Tile::Button>();
  b->tap = press_of(string(options["bt"], 48));
  b->hold = press_of(string(options["bh"], 48));
  b->ask = yes(options["ask"]);
  b->key = string(options["bk"], 64);
  if (!tile.is_button()) {
    if (b->tap.any() || b->hold.any()) tile.button = b;
    return;
  }
  b->colored = options["kc"].is<uint32_t>();
  b->color = b->colored ? (options["kc"].as<uint32_t>() & 0xFFFFFF) : 0;
  b->bold = yes(options["bold"]);
  b->image = string(options["bi"], 24);
  const std::string align = string(options["al"], 8);
  b->align = align == "left" ? 1 : align == "right" ? 2 : 0;
  const std::string size = string(options["ts"], 4);
  b->size = size == "s" ? 1 : size == "m" ? 2 : size == "l" ? 3 : size == "xl" ? 4 : 0;
  b->large_icon = string(options["is"], 4) == "l";
  tile.button = b;
}

// A sensor's meter (firmware 0.56.0, meter_card.h): a ring, a tape or a bar, its own range, one to three colours.
OWN_STACK void read_meter(Tile &tile, JsonVariant options) {
  tile.meter.reset();
  if (tile.display != "meter") return;
  auto m = std::make_shared<Tile::Meter>();
  const std::string style = string(options["meter"], 8);
  m->style = style == "tape" ? 1 : style == "bar" ? 2 : 0;
  if (options["min"].is<float>() && options["max"].is<float>()) {
    const float low = options["min"].as<float>(), high = options["max"].as<float>();
    if (std::isfinite(low) && std::isfinite(high) && low < high) {
      m->low = low;
      m->high = high;
    }
  }
  m->segments = (uint8_t) std::clamp(options["segments"] | 1, 1, 3);
  if (options["colors"].is<JsonArray>()) {
    size_t i = 0;
    for (JsonVariant c : items(options["colors"])) {
      if (i == 3) break;
      m->colors[i++] = (c | 0u) & 0xFFFFFF;
    }
  }
  if (options["thresholds"].is<JsonArray>()) {
    size_t i = 0;
    for (JsonVariant v : items(options["thresholds"])) {
      if (i == 2) break;
      m->thresholds[i++] = v.is<float>() ? v.as<float>() : NAN;
    }
  }
  tile.meter = std::move(m);
}

// How many cells it takes. Geometry belongs to a layout and never changes with a value.
inline void read_size(Tile &tile, const std::string &size) {
  tile.full = size == "full";
  tile.wide = tile.full || size == "wide" || size == "square";
  tile.height = (size == "tall" || size == "square") ? 2 : 1;
  // A span (firmware 0.19.0) is as wide and as high as it says; more than one column draws the wide layouts.
  unsigned span_columns = 0, span_rows = 0;
  tile.span = 0;
  if (page_protocol::span_of(size, span_columns, span_rows)) {
    tile.span = static_cast<uint8_t>(span_columns);
    tile.wide = span_columns > 1;
    tile.height = static_cast<uint8_t>(span_rows);
  }
}

// What someone chose for the tile in the editor, one line each.
OWN_STACK void read_options(Tile &tile, JsonVariant options) {
  std::string background = string(options["background"], 16);
  tile.background = tile_palette::color(background);
  tile.transparent = tile_palette::transparent(background);
  tile.icon = icon_text(options["icon"]);
  tile.tap = string(options["tap"]);
  if (tile.tap.empty()) tile.tap = "auto";
  tile.display = string(options["display"]);
  if (tile.display.empty()) tile.display = "standard";
  // How far a lock's tile may go (firmware 0.5.0+): "confirm" unlocks after a second tap, "lock_only" never unlocks.
  tile.guard = string(options["guard"], 16);
  if (tile.guard.empty()) tile.guard = "confirm";
  // Where a cover's slats stand open: "50" for a blind closed at 0 and at 100, else Home Assistant's 100.
  tile.tilt_middle = string(options["tilt_open"], 4) == "50";
  // How a cover is drawn (docs/COVERS.md): its kind where Home Assistant's device class is not it, the side it closes
  // from, its style and its cloth. A word this firmware does not know is as if the tile chose nothing.
  tile.cover_choice = cover_look::choice_of(string(options["cover_kind"], 8), string(options["closes"], 8),
                                            string(options["cover_look"], 8));
  tile.cover_choice.fabric = theme::fabric(string(options["fabric"], 8));
  // An alarm's choices from the Events page (the app's alarm_screens): its code sends itself after this many digits (4
  // to 8; missing, "off" or anything else keeps OK), and "off" for alarm_wake keeps this screen quiet when it goes off.
  tile.send_after = (uint8_t) alarm_panel::send_after((unsigned) std::atoi(string(options["send_after"], 4).c_str()));
  tile.alarm_quiet = string(options["alarm_wake"], 4) == "off";
  tile.alarm_after = alarm_panel::after(string(options["alarm_after"], 8));
  // A live picture's pace (0.2.91+): 5, 10, 15 or 30 s (5 and 10 from app 0.3.13); a missing or odd value keeps the
  // default. 0 is Live (firmware dev, live_view.h): a camera that streams on its tile, which only a screen whose hello
  // says `live` is sent. Firmware before it read 0 as 15.
  const int refresh = options["refresh"].is<int>() ? options["refresh"].as<int>() : 15;
  tile.refresh = refresh == 0 || (refresh >= 5 && refresh <= 3600) ? refresh : 15;
  tile.overlay = string(options["overlay"], 8) != "none";
  tile.energy_lines = string(options["flow"], 8) == "lines";
  tile.clock_seconds = yes(options["seconds"]);
  // The Call tile (module call): whom a tap calls, and whether it is sound alone (docs/CALLS.md).
  tile.call_to = string(options["call_to"], 40);
  tile.call_sound_only = string(options["call_kind"], 8) == "sound";
  read_calendar_options(tile, options);
#ifdef SD_MOD_LIGHT_PRESETS
  read_presets(tile, options);
#endif
  read_button(tile, options);
  read_meter(tile, options);
  tile.inline_control = string(options["inline"]);
  if (tile.inline_control.empty()) tile.inline_control = "none";
  // What the second line says (firmware 0.2.90+); "auto" is the line the screen works out itself, as before.
  tile.subtitle = string(options["sub"], 96);
  if (tile.subtitle.empty()) tile.subtitle = "auto";
  // Whether a name and a second line too wide for their room roll by (dev): anything but "off", a missing key too,
  // rolls.
  tile.name_scroll = string(options["name_scroll"], 4) != "off";
  tile.sub_scroll = string(options["sub_scroll"], 4) != "off";
  // Direct controls (0.2.19+): the manager sends only the set a wide card really shows.
  tile.controls = string(options["controls"], 24);  // the longest, brightness_presets, is 18
  read_size(tile, string(options["size"]));
#ifdef SD_MOD_TAKEOVER
  // A plugin's or a player's, and the app says it only to a glass that draws it (docs/MEDIA_SHOW.md).
  tile.takeover = tile.full && yes(options["takeover"]) && (tile.is_plugin() || tile.domain() == Domain::MEDIA_PLAYER);
#endif
}

}  // namespace runtime_tiles::receiver
#endif  // PAGE_RECEIVER
