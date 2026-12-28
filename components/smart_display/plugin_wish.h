#pragma once
// What a plugin may wish for (plugin API 0.31, tessera::wish; docs/OPTIMISTIC.md, "A plugin's wish"): for each field
// its value in one spelling, the Home Assistant action that makes it so, and where it stands in what a plugin's tile
// hears of the entity (its `state`, or one of its `attributes`). What it knows nothing of: JSON, the tiles and the
// rules of a wish (plugin_host.cpp, optimistic_lvgl.h, optimistic.h). What proves it: tests/test_plugin_wish.cpp, and
// the host probe's round (tools/render/run.py --plugin).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "optimistic.h"

namespace plugin_wish {
using Field = optimistic::Field;

// How long a finger rests on a step (a setpoint, a number, a volume) before it goes out, as a tile's own -/+ keys.
constexpr uint32_t STEP_QUIET = 700;

// A number as a wish says it: at most three decimals and no zeros after them, so "21", "21.0" and 21 are one value.
inline std::string number(double value) {
  char b[40];
  snprintf(b, sizeof(b), "%.3f", value);
  std::string text = b;
  while (text.back() == '0') text.pop_back();
  if (text.back() == '.') text.pop_back();
  return text == "-0" ? "0" : text;
}

inline bool parse(const std::string &text, double &value) {
  if (text.empty() || text.size() > 24) return false;
  char *end = nullptr;
  value = std::strtod(text.c_str(), &end);
  return end && !*end && std::isfinite(value) && std::fabs(value) < 1e9;
}

// Where a field stands: STATE as it is, STATE_NUMBER a number in it, ON_OFF "on" or "off" and PLAYING a player's word
// in it; TEXT, FLAG (true, false), NUMBER and LEVEL (0 to 1, wished in percent) an attribute.
enum class Kind : uint8_t { NONE, STATE, STATE_NUMBER, ON_OFF, PLAYING, TEXT, FLAG, NUMBER, LEVEL };
struct Place {
  Kind kind = Kind::NONE;
  const char *attribute = "";
};

inline Place place(Field f) {
  switch (f) {
    case Field::ON_OFF: return {Kind::ON_OFF, ""};
    case Field::PLAYING: return {Kind::PLAYING, ""};
    case Field::OPTION:
    case Field::HVAC_MODE: return {Kind::STATE, ""};
    case Field::NUMBER: return {Kind::STATE_NUMBER, ""};
    case Field::MUTED: return {Kind::FLAG, "is_volume_muted"};
    case Field::SHUFFLE: return {Kind::FLAG, "shuffle"};
    case Field::REPEAT: return {Kind::TEXT, "repeat"};
    case Field::FAN_MODE: return {Kind::TEXT, "fan_mode"};
    case Field::SWING_MODE: return {Kind::TEXT, "swing_mode"};
    case Field::HUMIDIFIER_MODE: return {Kind::TEXT, "mode"};
    case Field::TEMPERATURE: return {Kind::NUMBER, "temperature"};
    case Field::VOLUME: return {Kind::LEVEL, "volume_level"};
    default: return {};
  }
}

inline bool step(Field f) { return f == Field::NUMBER || f == Field::TEMPERATURE || f == Field::VOLUME; }

// The action for `value` on an entity of `domain`, and the value in its one spelling; false when that domain has no
// such field or the value is none of it.
struct Call {
  std::string value, service, key, data;
};

inline bool call(Field f, const std::string &domain, const std::string &value, Call &out) {
  out = Call();
  out.value = value;
  const bool flag = value == "1" || value == "0";
  const std::string truth = value == "1" ? "true" : "false";
  double n = 0;
  const auto set = [&](const char *service, const char *key, const std::string &data) {
    out.service = domain + service;
    out.key = key;
    out.data = data;
    return true;
  };
  const bool player = domain == "media_player", climate = domain == "climate";
  const bool words = !value.empty() && value.size() <= 255;
  switch (f) {
    case Field::ON_OFF:
      return (value == "on" || value == "off") && set(value == "on" ? ".turn_on" : ".turn_off", "", "");
    case Field::PLAYING: return player && flag && set(".media_play_pause", "", "");
    case Field::MUTED: return player && flag && set(".volume_mute", "is_volume_muted", truth);
    case Field::SHUFFLE: return player && flag && set(".shuffle_set", "shuffle", truth);
    case Field::REPEAT:
      return player && (value == "off" || value == "all" || value == "one") && set(".repeat_set", "repeat", value);
    case Field::OPTION:
      return (domain == "select" || domain == "input_select") && words && set(".select_option", "option", value);
    case Field::HVAC_MODE: return climate && words && set(".set_hvac_mode", "hvac_mode", value);
    case Field::FAN_MODE: return climate && words && set(".set_fan_mode", "fan_mode", value);
    case Field::SWING_MODE: return climate && words && set(".set_swing_mode", "swing_mode", value);
    case Field::HUMIDIFIER_MODE: return domain == "humidifier" && words && set(".set_mode", "mode", value);
    case Field::NUMBER:
      if ((domain != "number" && domain != "input_number") || !parse(value, n)) return false;
      out.value = number(n);
      return set(".set_value", "value", out.value);
    case Field::TEMPERATURE:
      if ((!climate && domain != "water_heater") || !parse(value, n)) return false;
      out.value = number(n);
      return set(".set_temperature", "temperature", out.value);
    case Field::VOLUME:
      if (!player || !parse(value, n) || n < 0 || n > 100) return false;
      out.value = number(std::round(n));
      return set(".volume_set", "volume_level", number(std::round(n) / 100));
    default: return false;
  }
}
}  // namespace plugin_wish
