#pragma once
// What ESPHome's core headers give a plugin beside the shims the preview shares with it (components/smart_display/host_shims.h),
// for a plugin's module alone: build_plugin.py puts it before each of the plugin's files. It stands apart because the
// shims are part of the number a module and a preview share (toolchain.plugin_abi), and one more log macro is no reason
// to build every module again.
#include "host_shims.h"
#include "host_entities.h"
#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <string>

#ifndef ESP_LOGV
#define ESP_LOGV(...) do {} while (0)
#endif
#ifndef ESP_LOGVV
#define ESP_LOGVV(...) do {} while (0)
#endif
#ifndef ESP_LOGCONFIG
#define ESP_LOGCONFIG(...) do {} while (0)
#endif
#ifndef YESNO
#define YESNO(b) ((b) ? "YES" : "NO")
#define ONOFF(b) ((b) ? "ON" : "OFF")
#define TRUEFALSE(b) ((b) ? "TRUE" : "FALSE")
#endif

namespace esphome {
// The helpers of esphome/core/helpers.h a plugin's card is written with.
inline uint32_t fnv1_hash(const char *text) {
  uint32_t hash = 2166136261UL;
  for (; text && *text; ++text) { hash *= 16777619UL; hash ^= static_cast<uint8_t>(*text); }
  return hash;
}
inline uint32_t fnv1_hash(const std::string &text) { return fnv1_hash(text.c_str()); }
template <typename T> optional<T> parse_number(const char *text) {
  const auto value = host_number(text);
  return value ? optional<T>(static_cast<T>(*value)) : optional<T>();
}
template <typename T> optional<T> parse_number(const std::string &text) { return parse_number<T>(text.c_str()); }
inline std::string str_lower_case(std::string text) { for (char &c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return text; }
inline std::string str_upper_case(std::string text) { for (char &c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c))); return text; }
__attribute__((format(printf, 1, 2))) inline std::string str_sprintf(const char *format, ...) {
  va_list args, again;
  va_start(args, format);
  va_copy(again, args);
  std::string out(static_cast<size_t>(std::max(0, std::vsnprintf(nullptr, 0, format, args))), '\0');
  va_end(args);
  std::vsnprintf(out.data(), out.size() + 1, format, again);
  va_end(again);
  return out;
}
}  // namespace esphome
