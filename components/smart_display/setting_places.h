#pragma once
// Where each setting is seen: written by tools/setting_places.py from SETTING_PLACES in
// screen_manager/app/core/settings.py. Change it there (docs/SETTINGS.md, "Where a setting is seen").
// tests/test_setting_places.py.
#include <cstdint>

namespace setting_places {
enum class Place : uint8_t {
  BOTH,            // on the screen's own settings page and in Tessera
  SCREEN,          // on the screen alone
  HOME,            // in Tessera alone: the screen has no row for it
  HOME_WITH_CODE,  // both, until the screen has a code (docs/LOCK.md): then in Tessera alone
};

// Whether the screen's own settings page may show it. `code`: the screen has one.
constexpr bool on_glass(Place place, bool code) {
  return place != Place::HOME && !(place == Place::HOME_WITH_CODE && code);
}

constexpr Place standby_enabled = Place::HOME_WITH_CODE;
constexpr Place standby_seconds = Place::HOME_WITH_CODE;
constexpr Place brightness = Place::BOTH;
constexpr Place standby_brightness = Place::BOTH;
constexpr Place night_enabled = Place::BOTH;
constexpr Place night_start = Place::BOTH;
constexpr Place night_end = Place::BOTH;
constexpr Place night_brightness = Place::BOTH;
constexpr Place show_clock = Place::HOME;
constexpr Place clock_24h = Place::HOME;
constexpr Place home_on_standby = Place::BOTH;
constexpr Place swipe_pages = Place::BOTH;
constexpr Place rotation = Place::BOTH;
constexpr Place auto_home = Place::BOTH;
constexpr Place auto_home_seconds = Place::BOTH;
constexpr Place dark_mode = Place::BOTH;
constexpr Place page_buttons = Place::BOTH;
constexpr Place loop_pages = Place::BOTH;
constexpr Place home_button = Place::BOTH;
constexpr Place dock_standing = Place::BOTH;
constexpr Place debug_mode = Place::BOTH;
constexpr Place lock = Place::HOME;
}  // namespace setting_places
