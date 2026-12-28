// Whether a finger's action may go out now: Home Assistant is there, the values are fresh, and the tap is no bounce.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what the action is (actions_lvgl.h).
// What proves it: tests/test_screen_input.cpp, tests/test_page_protocol.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// Home Assistant's API link as ESPHome itself tracks it: gone the moment the socket drops,
// back the moment HA reconnects, no guessing from message age.
#ifdef SCREEN_HOST_LINK
// The host renders draw the starting screen's steps without Home Assistant: -1 follows the API, 0 and 1 say it.
inline int host_ha = -1;
inline bool ha_connected() { return host_ha >= 0 ? host_ha != 0 : esphome::api_is_connected(); }
#else
inline bool ha_connected() { return esphome::api_is_connected(); }
#endif
// The manager repeats the whole layout every keepalive; one missed round plus its 20 s
// loop slack and the sending itself are tolerated before the feed counts as gone.
inline bool feed_alive() { return esphome::millis() - last_received < keepalive_seconds * 2000 + 60000; }
// Values may be trusted and actions sent: a whole layout (transfer.whole, the same rule as navigation_ready()), Home
// Assistant connected and the app's feed alive. Not transfer.begun: a hello from an app that starts again clears it
// while the layout held stays true, and asking it greyed every value and drew every card twice at each start of the
// app (docs/PAGES.md, "A hello"; the host render's hello_again round).
inline bool fresh() {
  return protocol_problem == ProtocolProblem::none && transfer.whole(model.ready()) && ha_connected() && feed_alive();
}

// The number a tile's own tap is known by to the bounce guard: far above the numbers of the buttons on a card or a
// control (300+, 400+, 2000+ ...), so a screen of hundreds of tiles never shares one with them (firmware 0.34.0+).
constexpr int TILE_TOUCH = 100000;
// A part of a card that a finger taps and that is drawn, no object of its own (a to-do item, a calendar's booking
// key, an energy card's sensor): a button of its own to the guard, known by its place, so a tap on the next item
// within the guard's window is no bounce of the last. With the tile's number, a to-do list dropped every item
// ticked within 600 ms of the one before (a reTerminal Sticky, 2026-12-04).
constexpr int PART_TOUCH = 1000000;
inline int part_touch(int x, int y) { return PART_TOUCH + (std::max(0, y) & 0xFFF) * 4096 + (std::max(0, x) & 0xFFF); }
// A dropped tap is logged with its reason, so a missed touch can be read from the ESPHome log
// instead of guessed: moved too far, too short, already used by this contact, or bounce.
inline bool allowed(uint32_t now, int tile, const std::string &what) {
  if (screen_input::touch_guard.accept(now, tile)) return true;
  ESP_LOGI("touch", "tap on %s ignored: %s", what.c_str(), screen_input::touch_guard.reason().c_str());
  return false;
}

// A control that wishes (docs/OPTIMISTIC.md) takes every clean tap, as the -/+ keys do: the wish folds a burst into
// one action, so only a bounce of the same key is dropped, never a second tap of the finger.
inline bool allowed_wish(uint32_t now, int tile, const std::string &what) {
  if (screen_input::touch_guard.accept_repeat(now, tile)) return true;
  ESP_LOGI("touch", "tap on %s ignored: %s", what.c_str(), screen_input::touch_guard.reason().c_str());
  return false;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
