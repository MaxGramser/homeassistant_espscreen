// A tile's second line: what it says of its state, and what it falls back to where the card is too narrow for it.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: the card, its size and its fonts (render_tile_lvgl.h fits the line into its room).
// What proves it: tests/test_layout_audit.py and tools/compare_glass.py (every type of tile, in every state it has).
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
struct TileLine {
  std::string text;
  std::string shorter;  // another wording of the whole line for a card without room for it, or empty
  std::string tail;     // the end of `text` that stays readable whatever happens to the words before it, or empty
};

// "Last 14:32", or that it runs now: what a script, a scene and a button say, and an automation that runs on a tap.
inline bool says_last_run(const Tile &t) {
  const auto d = t.domain();
  return d == Domain::SCRIPT || d == Domain::SCENE || d == Domain::BUTTON || d == Domain::INPUT_BUTTON;
}

// From sunrise to sunset, or where the sun stands while Home Assistant sent neither.
inline std::string sun_line(const Tile &t) {
  const auto &x = t.extra();
  if (x.sunrise.empty() || x.sunset.empty())
    return tr(t.state == "above_horizon" ? txt::ha_sun_above_horizon : txt::ha_sun_below_horizon);
  const bool clock_24h = screen_settings::current.clock_24h != 0;
  return screen_text::clock_text(x.sunrise, clock_24h, true) + " - " +
         screen_text::clock_text(x.sunset, clock_24h, true);
}

// The state of an entity that answers, in the screen's own words; `watch` for the large value, whose unit stands apart.
inline std::string state_words(const Tile &t, bool watch) {
  // A text's value as it is (docs/TEXT_ENTITY.md): "on" is no On here, and an empty value leaves the line empty.
  if (tile_controls::text_value(t)) return tile_controls::text_shown(t);
  // A thermostat says the parts its tile chose, its mode, the temperature it is set to and the room's by default:
  // "Cool · 19° · Now 22.5°", or Off and the room's temperature (firmware 0.68.0, tile_controls::climate_tile_line).
  if (tile_controls::degrees(t))
    return tile_controls::climate_tile_line(t, tile_controls::climate_parts(t.subtitle), false);
  if (says_last_run(t)) return t.state == "on" ? std::string(tr(txt::script_running)) : last_run_text(t.last_run);
  // An automation that runs on a tap says what a script's button says, and Off while it is switched off: its actions
  // still run on a tap then, but nothing starts them on their own (firmware 0.7.0+).
  if (t.runs())
    return t.running          ? std::string(tr(txt::script_running))
           : t.state == "off" ? std::string(tr(txt::ha_off))
                              : last_run_text(t.last_run);
  const bool on = t.state == "on";
  switch (t.domain()) {
    case Domain::LIGHT:
      if (on && tile_controls::effect_running(t.extra().effect)) return t.extra().effect;
      if (on && std::isfinite(t.brightness))
        return screen_text::percent(static_cast<int>(std::lround(std::clamp(t.brightness, 0.0f, 255.0f) * 100 / 255)));
      break;
    // A humidifier says what it is doing (or On, Off) and the humidity it measures: Home Assistant's tile line for it,
    // state and current_humidity, with its action in the state's place, as its dialog writes it (firmware 0.42.0+).
    case Domain::HUMIDIFIER: return tile_controls::climate_card_status(t, true);
    case Domain::PERSON:
      return t.state == "home"       ? tr(txt::ha_person_home)
             : t.state == "not_home" ? tr(txt::ha_person_not_home)
                                     : t.state.c_str();
    case Domain::SUN: return sun_line(t);
    case Domain::TIMER: return timer_text(t);
    case Domain::VACUUM:
      if (t.available() && t.extra().notice_said(t.state)) return vacuum_notices::words(t);
      if (const char *word = tile_controls::vacuum_text(t.state)) return word;
      if (t.state == "error" && t.extra().state_word.empty()) return tr(txt::vacuum_check_robot);
      break;
    // A remote that runs an activity names it, as the Harmony hub does (firmware 0.22.0+); otherwise On or Off.
    case Domain::REMOTE:
      if (on && !t.extra().activity.empty()) return t.extra().activity;
      break;
    case Domain::CAMERA:
      return tr(t.state == "streaming"   ? txt::camera_live
                : t.state == "recording" ? txt::camera_recording
                                         : txt::camera_tap_to_view);
    case Domain::IMAGE: return tr(t.last_run ? txt::camera_tap_to_view : txt::camera_no_image_yet);
    case Domain::BINARY_SENSOR:
      if (on || t.state == "off") return tile_controls::binary_state_text(t.device_class, on);
      break;
    case Domain::ALARM_CONTROL_PANEL: return alarm_status(t, false);
    case Domain::LOCK: return lock_status(t, false);
    case Domain::WEATHER:
      if (std::isfinite(t.current)) {
        const std::string degrees = screen_text::decimal(t.current, 1);
        return watch ? degrees : screen_text::with_unit(degrees, t.unit);
      }
      break;
    default: break;
  }
  if (on) return tr(txt::ha_on);
  if (t.state == "off") return tr(txt::ha_off);
  // A favourite says what it plays and where (firmware 0.24.0+), never the player's state.
  if (t.favorite()) return favorite_line(t);
  // Home Assistant's word where the screen has none of its own (firmware 0.2.58+): a cover says Open, a washer Rinsing.
  if (!t.extra().state_word.empty()) return t.extra().state_word;
  // A player's state in the screen's own words where Home Assistant sent none (firmware 0.2.64+).
  if (t.domain() == Domain::MEDIA_PLAYER) return tile_controls::media_state_text(t.state);
  // A measurement in the screen's number format ("21,5 °C" in Dutch), as Home Assistant writes a state with a unit; a
  // number without one (a code, a year) stays as it is, as there.
  if (!t.unit.empty())
    return watch ? screen_text::localize(t.state) : screen_text::with_unit(screen_text::localize(t.state), t.unit);
  if (t.domain() == Domain::NUMBER || t.domain() == Domain::INPUT_NUMBER) return screen_text::localize(t.state);
  return t.state;
}

// The line of the tile at `index`. `with_panel`: its card has a control beside the line, so the line says what that
// control is doing and leaves out what the control already shows.
inline TileLine tile_line(const Tile &t, size_t index, bool with_panel) {
  TileLine line;
  std::string chosen;
  const bool by_hand = chosen_subtitle(t, chosen);
  // A tile of a plugin this screen does not have (docs/PLUGINS.md) is a plain card that says so; one it has draws
  // itself.
  if (t.is_plugin()) line.text = plugin_host::known(t) ? "" : tr(txt::plugin_missing);
  // Any tile says "Tap again" while its tap waits for the second one (docs/BUTTON.md, Ask first).
  else if (t.button && button_view::asking(index)) return {tr(txt::tile_tap_again), "", ""};
  // A button says its own second line or none.
  else if (t.is_button()) line.text = chosen;
  // Nothing in Home Assistant stands behind a built-in card, so it says its own line with the link down too.
#ifdef SD_MOD_CALL
  else if (!by_hand && t.is_call() && t.call_to == zoom_room::NEXT && !zoom_room::next_line().empty())
    line.text = zoom_room::next_line();
#endif
  else if (t.is_settings() || t.is_page() || t.is_call())
    line.text = by_hand       ? chosen
                : t.is_page() ? fill(txt::tile_page, "n", t.page_target())
                              : std::string(tr(txt::tile_tap_to_open));
  // The two lines that say the screen cannot answer win over the line set by hand (firmware 0.2.90+).
  else if (!fresh() || !t.available()) line.text = tr(txt::ha_unavailable);
  else if (t.refused_at) line.text = refused_words(t);
  else if (by_hand) line.text = chosen;
  else {
    line.text = state_words(t, t.display == "watch");
    if ((says_last_run(t) && t.state != "on") || (t.runs() && !t.running && t.state == "on"))
      line.shorter = last_run_text(t.last_run, true);
    // A lock-only tile's word where the whole of it does not fit.
    if (t.domain() == Domain::LOCK && lock_noting(t)) line.shorter = tr(txt::lock_lock_only_short);
    // A humidifier's humidity stays readable when its action word does not fit ("Humidif… · 38%").
    if (t.domain() == Domain::HUMIDIFIER && std::isfinite(t.current))
      line.tail = " · " + tile_controls::humidity_text(t.current);
    if (tile_controls::degrees(t)) {
      const unsigned parts = tile_controls::climate_parts(t.subtitle);
      const bool setpoint_shown = with_panel && tile_controls::panel_kind(t) == "setpoint";
      if (with_panel) line.text = tile_controls::climate_tile_line(t, parts, setpoint_shown);
      line.shorter = tile_controls::climate_tile_shorter(t, parts, setpoint_shown);
    } else if (const std::string status = with_panel ? tile_controls::status_text(t) : std::string(); !status.empty()) {
      line = {status, "", ""};
    } else {
      // A vacuum's status ends on its battery (#293).
      const std::string battery = tile_controls::vacuum_tail(t);
      if (!battery.empty() && !t.extra().notice_said(t.state)) {
        line.text += battery;
        line.tail = battery;
      }
    }
  }
  if (says_wait(t)) line = {tr(txt::tile_updating), "", ""};
  return line;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
