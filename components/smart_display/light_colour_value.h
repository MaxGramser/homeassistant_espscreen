#pragma once
// A colour card's next value: one HS pair or one Kelvin value, not independent hue and saturation wishes.
// This is the pure value/HA-payload contract for the advanced colour card. It keeps no entity state, no queue and
// no UI state. The runtime adapter uses the existing optimistic::Wish (docs/OPTIMISTIC.md).
// tests/test_optimistic.cpp exercises both the value contract and its use with the existing wish queue.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace light_colour_value {
enum class Kind : uint8_t { UNKNOWN, HS, KELVIN };
struct Value {
  Kind kind = Kind::UNKNOWN;
  int hue = 0, saturation = 0, kelvin = 0;
};
// 360 and 0 are the same hue. Use one spelling so a report of red can square either slider endpoint.
inline Value hs(int hue, int saturation) {
  return {Kind::HS, std::clamp(hue, 0, 360) % 360, std::clamp(saturation, 0, 100), 0};
}
inline Value white(int kelvin) {
  return kelvin >= 1000 && kelvin <= 15000 ? Value{Kind::KELVIN, 0, 0, kelvin} : Value{};
}
// The actual colour reported by HA, independent of the page a person is looking at.
// A white light may also have an HS equivalent; only the active mode decides which value is authoritative.
// Older managers did not send color_mode: retain Kelvin-first inference only when the mode is absent.
// A reported non-colour mode, off/unknown/unavailable or an incomplete active value is not a colour report.
inline Value reported(bool on, const std::string &mode, float hue, float saturation, float kelvin) {
  if (!on) return {};
  const bool valid_kelvin = std::isfinite(kelvin) && kelvin >= 1000 && kelvin <= 15000;
  const bool valid_hs = std::isfinite(hue) && hue >= 0 && hue <= 360 &&
                        std::isfinite(saturation) && saturation >= 0 && saturation <= 100;
  if (mode == "color_temp" || (mode.empty() && valid_kelvin))
    return valid_kelvin ? white(std::lround(kelvin)) : Value{};
  if (mode.empty() || mode == "hs" || mode == "rgb" || mode == "rgbw" || mode == "rgbww" || mode == "xy")
    return valid_hs ? hs(std::lround(hue), std::lround(saturation)) : Value{};
  return {};
}
inline bool rgb_capable(const std::string &modes) {
  return modes.find("hs") != std::string::npos || modes.find("rgb") != std::string::npos || modes.find("xy") != std::string::npos;
}
inline bool supported(Value v, const std::string &modes, int low, int high) {
  if (v.kind == Kind::HS) return rgb_capable(modes);
  return v.kind == Kind::KELVIN && modes.find("color_temp") != std::string::npos &&
         low >= 1000 && high <= 15000 && high > low && v.kelvin >= low && v.kelvin <= high;
}
// Change one part of a known pair. A caller entering colour mode must supply a deliberate initial pair first;
// neither helper guesses a hue or saturation from a white/unknown state.
inline Value with_hue(Value base, int hue) {
  return base.kind == Kind::HS ? hs(hue, base.saturation) : Value{};
}
inline Value with_saturation(Value base, int saturation) {
  return base.kind == Kind::HS ? hs(base.hue, saturation) : Value{};
}
inline std::string text(Value v) {
  if (v.kind == Kind::HS) {
    v = hs(v.hue, v.saturation);
    return "h" + std::to_string(v.hue) + "," + std::to_string(v.saturation);
  }
  if (v.kind == Kind::KELVIN && white(v.kelvin).kind == Kind::KELVIN) return "k" + std::to_string(v.kelvin);
  return {};
}
// Small bounded decimal parser. No negative values, whitespace, trailing junk or overflow.
inline bool decimal(const std::string &s, size_t &i, int max, int &n) {
  const size_t start = i;
  n = 0;
  while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
    const int digit = s[i++] - '0';
    if (n > (max - digit) / 10) return false;
    n = 10 * n + digit;
  }
  return i > start && n <= max;
}
inline Value parse(const std::string &s) {
  if (s.empty()) return {};
  size_t i = 1;
  int a = 0, b = 0;
  if (s[0] == 'h' && decimal(s, i, 360, a) && i < s.size() && s[i++] == ',' &&
      decimal(s, i, 100, b) && i == s.size()) return hs(a, b);
  if (s[0] == 'k' && decimal(s, i, 15000, a) && i == s.size()) return white(a);
  return {};
}
struct Action {
  std::string key, data;
  bool rendered = false;  // Home Assistant renders the HS list, not the Kelvin number.
  bool valid() const { return !key.empty(); }
};
// This does not send anything. The runtime must also check current capabilities, availability and Kelvin bounds.
inline Action action(Value v) {
  if (v.kind == Kind::HS) {
    v = hs(v.hue, v.saturation);
    return {"hs_color", "[" + std::to_string(v.hue) + ", " + std::to_string(v.saturation) + "]", true};
  }
  if (v.kind == Kind::KELVIN && white(v.kelvin).kind == Kind::KELVIN)
    return {"color_temp_kelvin", std::to_string(v.kelvin), false};
  return {};
}
}  // namespace light_colour_value
