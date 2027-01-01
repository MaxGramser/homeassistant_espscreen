#pragma once
// LVGL 9.6's BiDi can reverse colon-, slash-, sign- and percent-separated numeric runs in Hebrew paragraphs.
// This display-only adapter surrounds Latin/numeric runs by U+200E (LEFT-TO-RIGHT MARK). LVGL treats it as a
// zero-width, non-rendered marker. Never use the result as an entity value or as a text-area's editable text.
// The input is logical UTF-8; no characters are reordered, and existing surrounding markers are not duplicated.
// tests/test_screen_text_runs.cpp and tools/probe_hebrew_bidi.py.
#include <cstdint>
#include <string>
#include <string_view>

namespace screen_text_runs {
inline constexpr std::string_view LRM = "\xE2\x80\x8E";

// The next UTF-8 codepoint, consuming a single byte on malformed input. Do not split a valid multibyte character.
inline uint32_t next(std::string_view s, size_t &i) {
  const auto first = static_cast<uint8_t>(s[i++]);
  if (first < 0x80) return first;
  unsigned count = 0;
  uint32_t c = 0;
  if ((first & 0xE0) == 0xC0) {
    count = 1;
    c = first & 0x1F;
  } else if ((first & 0xF0) == 0xE0) {
    count = 2;
    c = first & 0x0F;
  } else if ((first & 0xF8) == 0xF0) {
    count = 3;
    c = first & 0x07;
  } else return 0xFFFD;
  if (count > s.size() - i) return 0xFFFD;
  for (unsigned n = 0; n < count; ++n) {
    const auto b = static_cast<uint8_t>(s[i + n]);
    if ((b & 0xC0) != 0x80) return 0xFFFD;
    c = (c << 6) | (b & 0x3F);
  }
  if ((count == 1 && c < 0x80) || (count == 2 && c < 0x800) || (count == 3 && c < 0x10000) || c > U'\U0010FFFF' ||
      (c >= 0xD800 && c <= 0xDFFF))
    return 0xFFFD;
  i += count;
  return c;
}

inline bool has_hebrew(std::string_view s) {
  for (size_t i = 0; i < s.size();) {
    const auto c = next(s, i);
    if ((c >= 0x0590 && c <= 0x05FF) || (c >= 0xFB1D && c <= 0xFB4F)) return true;
  }
  return false;
}

inline bool anchor(uint32_t c) {
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
         (c >= 0x00C0 && c <= 0x024F && c != 0xD7 && c != 0xF7) || (c >= 0x1E00 && c <= 0x1EFF) || c == 0x00B5;
}

inline bool currency(uint32_t c) {
  return c == '$' || c == 0x00A2 || c == 0x00A3 || c == 0x00A5 || c == 0x20AA || c == 0x20AC;
}

inline bool prefix(uint32_t c) { return currency(c) || c == '-' || c == '+' || c == 0x2212 || c == '#'; }
inline bool suffix(uint32_t c) { return currency(c) || c == '%' || c == 0x00B0 || c == 0x00B2 || c == 0x00B3; }
inline bool space(uint32_t c) { return c == ' ' || c == 0x00A0 || c == 0x202F; }
inline bool joined(uint32_t c) {
  return anchor(c) || prefix(c) || suffix(c) || space(c) || c == '.' || c == ',' || c == ':' || c == '/' || c == '_' ||
         c == '@' || c == '&' || c == '=' || c == 0x00D7 || c == 0x00F7;
}

// A run needs at least one Latin letter or decimal digit. Join internal punctuation and spaces so AC 2, 12:30 and
// 19/12/2026 stay together; include a leading sign/currency and a trailing percent/degree/currency, but do not pull
// adjacent Hebrew punctuation or parentheses into the run.
inline std::string mark_ltr_runs(std::string_view s) {
  if (!has_hebrew(s)) return std::string(s);
  std::string result;
  size_t copied = 0, first = s.npos, last = s.npos, pending_prefix = s.npos;
  auto flush = [&] {
    if (first != s.npos) {
      const bool left = first >= LRM.size() && s.substr(first - LRM.size(), LRM.size()) == LRM;
      const bool right = s.substr(last, LRM.size()) == LRM;
      if (!left || !right) {
        result.append(s.substr(copied, first - copied));
        if (!left) result.append(LRM);
        result.append(s.substr(first, last - first));
        if (!right) result.append(LRM);
        copied = last;
      }
    }
    first = last = pending_prefix = s.npos;
  };
  bool suffix_reachable = false;
  for (size_t i = 0; i < s.size();) {
    const size_t at = i;
    const auto c = next(s, i);
    if (!joined(c)) {
      flush();
      suffix_reachable = false;
    } else if (anchor(c)) {
      if (first == s.npos) first = pending_prefix == s.npos ? at : pending_prefix;
      last = i;
      suffix_reachable = true;
    } else if (first == s.npos) {
      if (prefix(c)) {
        if (pending_prefix == s.npos) pending_prefix = at;
      } else if (!space(c)) pending_prefix = s.npos;
    } else if (suffix(c) && suffix_reachable) {
      last = i;
    } else if (!space(c)) {
      suffix_reachable = false;
    }
  }
  flush();
  result.append(s.substr(copied));
  return result;
}
}  // namespace screen_text_runs
