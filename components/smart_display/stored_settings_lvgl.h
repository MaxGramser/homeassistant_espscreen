// What the screen remembers over a restart: its settings, the grid, the way it hangs, the number format.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what a setting does.
// What proves it: tests/test_settings_page.py, tests/test_screen_settings.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// Swiping, rotation and going back to page 1 live in settings_screen, next to the other settings the
// screen can change itself; these names stay as the way the rest of the firmware reaches them.
using settings_screen::swipe_pages;
using settings_screen::rotation;
using settings_screen::quarter_turns;
using settings_screen::auto_home;
using settings_screen::auto_home_seconds;
using settings_screen::page_buttons;
inline esphome::ESPPreferenceObject rotation_preference;
inline esphome::ESPPreferenceObject buttons_preference, loop_preference;
inline esphome::ESPPreferenceObject dock_preference;         // Dock always visible (0x44434B31, 0.87.0+)
inline esphome::ESPPreferenceObject home_button_preference;  // the home button in the top bar (0x48425431, 0.60.0+)
inline esphome::ESPPreferenceObject swipe_preference;
inline esphome::ESPPreferenceObject home_preference;
inline esphome::ESPPreferenceObject dark_preference;
inline esphome::ESPPreferenceObject debug_preference;
// Debug mode (settings_screen.h): the logger at the level the firmware is built with while it is on, warnings and
// errors alone while it is off. At boot and after every change of a setting. The host build (tools/render) keeps its
// level: it has no glass to flash and its driver reads the INFO lines.
inline void apply_debug_mode() {
#if defined(USE_LOGGER) && !defined(ESP_SCREEN_HOST) && !defined(USE_HOST)
  if (esphome::logger::global_logger != nullptr)
    esphome::logger::global_logger->set_log_level(settings_screen::debug_mode ? ESPHOME_LOG_LEVEL
                                                                              : ESPHOME_LOG_LEVEL_WARN);
#endif
}

// The grid chosen for each way the glass hangs (firmware 0.53.0+, regrid), lying down first.
struct GridChoice {
  uint8_t columns[2], rows[2];
};

inline esphome::ESPPreferenceObject grid_preference;
inline void save_grids() {
  GridChoice choice{};
  for (int i = 0; i < 2; ++i) {
    choice.columns[i] = (uint8_t) chosen_grids[i].columns;
    choice.rows[i] = (uint8_t) chosen_grids[i].rows;
  }
  grid_preference.save(&choice);
}

// Which way the glass hangs (firmware 0.53.0+): the LVGL angle the screen is turned to, before the turn its Rotation
// setting adds. A screen is built lying down or standing up (LVGL_ROTATION, its board's ROTATION_LANDSCAPE or a quarter
// further); ESP Screens may stand it up or lay it down with a layout (begin's "upright"), and the screen keeps that. A
// square screen keeps the angle it was built with: a quarter turn there is its Rotation setting and keeps the canvas.
inline int landscape_turn = 0, base_turn = 0;
inline bool square_glass = true;
inline esphome::ESPPreferenceObject upright_preference;
// At the start, before anything measures the canvas (packages/core.yaml turns LVGL to base_turn right after).
inline void hang_at_boot(int landscape, int built, bool square) {
  landscape_turn = ((landscape % 360) + 360) % 360;
  square_glass = square;
  base_turn = ((built % 360) + 360) % 360;
  if (square) return;
#ifdef USE_PASSPORT
  if (passport::the().upright) base_turn = (landscape_turn + 90) % 360;  // a prebuilt firmware is built lying down
#endif
  upright_preference = esphome::global_preferences->make_preference<uint32_t>(0x55505231);
  uint32_t upright = 0;
  if (upright_preference.load(&upright) && upright <= 1) base_turn = (landscape_turn + (upright ? 90 : 0)) % 360;
}

// When the screen was asked to hang the other way, 0 for never: it starts again a moment later (tick), standing or
// lying as asked, because every size it measures from its canvas is measured at its start. ESP Screens sends the layout
// again once it is back.
inline uint32_t turn_restart_at = 0;
inline void hang(bool upright) {
  if (square_glass) return;
  uint32_t value = upright ? 1 : 0;
  upright_preference.save(&value);
  esphome::global_preferences->sync();
  base_turn = (landscape_turn + (upright ? 90 : 0)) % 360;
  turn_restart_at = std::max<uint32_t>(1, esphome::millis());
  ESP_LOGI("grid", "the screen stands %s now: starting again", upright ? "up" : "lying down");
}

// The number format of Settings -> Language & region (app 0.2.90), kept for the next start: screen_text::number_style
// (bits 0-3), number_group_min (4-5) and number_percent (6-7) in one word.
inline esphome::ESPPreferenceObject numbers_preference;
inline uint32_t screen_text_numbers() {
  return screen_text::number_style | (uint32_t) screen_text::number_group_min << 4 |
         (uint32_t) screen_text::number_percent << 6;
}

inline void screen_text_numbers(uint32_t word) {
  screen_text::number_style = (word & 0xF) <= 3 ? word & 0xF : 0;
  screen_text::number_group_min = (word >> 4 & 3) <= 2 ? word >> 4 & 3 : 0;
  screen_text::number_percent = (word >> 6 & 3) <= 2 ? word >> 6 & 3 : 0;
}

inline esphome::ESPPreferenceObject settings_preference;
// The two extra values of 0.2.44+ in one record: going back to page 1 by itself, and after how long.
struct HomeTimeout {
  uint32_t enabled = 1, seconds = 120;
};

inline void alarm_load_lock();
inline void load_settings() {
  settings_preference = esphome::global_preferences->make_preference<screen_settings::Settings>(0x53435231);
  swipe_preference = esphome::global_preferences->make_preference<uint32_t>(0x53575031);
  home_preference = esphome::global_preferences->make_preference<HomeTimeout>(0x484F4D31);
  dark_preference = esphome::global_preferences->make_preference<uint32_t>(0x44524B31);
  buttons_preference = esphome::global_preferences->make_preference<uint32_t>(0x50474231);
  debug_preference = esphome::global_preferences->make_preference<uint32_t>(0x44424731);
  numbers_preference = esphome::global_preferences->make_preference<uint32_t>(0x4E554D31);
  uint32_t numbers_saved = 0;
  if (numbers_preference.load(&numbers_saved)) screen_text_numbers(numbers_saved);
  uint32_t swipe_saved = 1;
  if (swipe_preference.load(&swipe_saved)) swipe_pages = swipe_saved == 1;
  uint32_t dark_saved = 0;
  if (dark_preference.load(&dark_saved)) settings_screen::dark_mode = dark_saved == 1;
  uint32_t buttons_saved = 1;
  if (buttons_preference.load(&buttons_saved)) page_buttons = buttons_saved != 0;
  // Loop pages: on until someone turns it off, so a screen with no record of it starts on.
  loop_preference = esphome::global_preferences->make_preference<uint32_t>(0x4C4F5031);
  uint32_t loop_saved = 1;
  if (loop_preference.load(&loop_saved)) settings_screen::loop_pages = loop_saved != 0;
  // The home button (0.2.122+) had no record of its own until 0.60.0, so a screen forgot it was off (GitHub #319).
  home_button_preference = esphome::global_preferences->make_preference<uint32_t>(0x48425431);
  uint32_t house_saved = 1;
  if (home_button_preference.load(&house_saved)) settings_screen::home_button = house_saved != 0;
  dock_preference = esphome::global_preferences->make_preference<uint32_t>(0x44434B31);
  uint32_t dock_saved = 0;
  if (dock_preference.load(&dock_saved)) settings_screen::dock_standing = dock_saved == 1;
  uint32_t debug_saved = 0;
  if (debug_preference.load(&debug_saved)) settings_screen::debug_mode = debug_saved == 1;
  apply_debug_mode();
  HomeTimeout home;
  if (home_preference.load(&home) && home.seconds >= 30 && home.seconds <= 3600) {
    auto_home = home.enabled ? 1 : 0;
    auto_home_seconds = (int32_t) home.seconds;
  }
  // The turn the screen was left at (every board since firmware 0.2.80, the Guition before that). A quarter turn
  // saved on glass that cannot take one (a board file that changed) is left where it is.
  // The grids ESP Screens gave this screen (firmware 0.53.0+); one this firmware cannot take (a screen's YAML that
  // narrowed GRID_MAX_*) leaves the board's own for that way of the glass.
  grid_preference = esphome::global_preferences->make_preference<GridChoice>(0x47524431);
  GridChoice grids{};
  if (grid_preference.load(&grids))
    for (int i = 0; i < 2; ++i)
      if (GRID_RANGES[i].takes(grids.columns[i], grids.rows[i]))
        chosen_grids[i] = Grid{grids.columns[i], grids.rows[i]};
  rotation_preference = esphome::global_preferences->make_preference<uint32_t>(0x524F5431);
  uint32_t saved_turn = 0;
  if (rotation_preference.load(&saved_turn) && saved_turn <= 270 && saved_turn % 90 == 0 &&
      (saved_turn % 180 == 0 || quarter_turns))
    rotation = (int32_t) saved_turn;
  screen_settings::Settings saved;
  if (settings_preference.load(&saved) && saved.valid()) screen_settings::current = saved;
  alarm_load_lock();
}

// Everything the screen remembers, written in one go. ESPHome batches the flash writes, so a row of
// taps on -/+ costs one write, and a value that did not change costs nothing.
inline void persist_settings() {
  if (screen_settings::current.valid()) settings_preference.save(&screen_settings::current);
  uint32_t swipe = swipe_pages ? 1 : 0;
  swipe_preference.save(&swipe);
  HomeTimeout home{(uint32_t) (auto_home ? 1 : 0), (uint32_t) std::clamp<int32_t>(auto_home_seconds, 30, 3600)};
  home_preference.save(&home);
  uint32_t dark = settings_screen::dark_mode ? 1 : 0;
  dark_preference.save(&dark);
  uint32_t buttons = page_buttons ? 1 : 0;
  buttons_preference.save(&buttons);
  uint32_t looping = settings_screen::loop_pages ? 1 : 0;
  loop_preference.save(&looping);
  uint32_t house = settings_screen::home_button ? 1 : 0;
  home_button_preference.save(&house);
  uint32_t dock = settings_screen::dock_standing ? 1 : 0;
  dock_preference.save(&dock);
  uint32_t debug = settings_screen::debug_mode ? 1 : 0;
  debug_preference.save(&debug);
  uint32_t turned = (uint32_t) rotation;
  rotation_preference.save(&turned);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
