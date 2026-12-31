#pragma once
// How bright the glass is, now: the person's settings, dimmed to the light in the room where something measures that
// (plugin API 0.37, tessera::backlight; Screen camera does it from its camera). Every part of the firmware that lights
// the glass asks here (the standby, an alert's blinks, an update coming in), so none of them can jump back to the
// setting in a dark room.
//
// The settings stay what the person chose and are never written: they are the most the glass gives, and what is asked
// here is a part of them, one for a lit screen and one for standby. The rules:
// - a level of 0 stays 0 (a dark standby stays dark), and any other never goes below LEAST, or below the setting where
//   that is lower still: a screen that is on stays readable;
// - night has a level of its own, chosen for the dark, so the room's light dims it no further;
// - standby is never brighter than the lit screen is.
//
// Free of LVGL and ESPHome. Its test: tests/test_room_light.cpp.
#include <algorithm>
#include "screen_settings.h"

namespace room_light {

// The dimmest a lit glass gets by the room's light, in percent: the least the brightness setting itself takes.
constexpr int LEAST = 5;
constexpr int WHOLE = 100;

// The part of the settings the glass gives, in percent: WHOLE is as set.
struct Part {
  int awake = WHOLE, standby = WHOLE;
};

inline Part part;

// Ask for another part of the settings. True when that changes anything.
inline bool ask(int awake, int standby) {
  const Part next{std::clamp(awake, 1, WHOLE), std::clamp(standby, 1, WHOLE)};
  if (next.awake == part.awake && next.standby == part.standby) return false;
  part = next;
  return true;
}

constexpr int dimmed(int set, int percent) {
  return set <= 0 ? 0 : std::max(std::min(set, LEAST), (set * percent + WHOLE / 2) / WHOLE);
}

// The level of a screen that is on.
inline int awake() { return dimmed(screen_settings::current.brightness, part.awake); }

// The level in standby at this minute of the day (-1: not known yet).
inline int standby(int minute) {
  const auto &settings = screen_settings::current;
  const int set = settings.dim_level(minute);
  return std::min(settings.night(minute) ? set : dimmed(set, part.standby), awake());
}

}  // namespace room_light
