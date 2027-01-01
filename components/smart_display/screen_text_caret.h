#pragma once
// A caret in a logical UTF-8 line, from LVGL's *visual* paragraph and its position conversion table.
// The text that goes to Home Assistant never contains the inserted display markers. See docs/KEYBOARD.md.
// tests/test_screen_text_caret.cpp proves the logical-to-visual caret mapping.
#include "screen_text_runs.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace screen_text_caret {
// LVGL 9.6's position table stores the logical character index in the low 15 bits and the run direction in bit 15.
// A caret at a run boundary follows the trailing edge of the preceding logical character. Before the first character
// it follows that character's leading edge. There can be two logical positions at one pixel in mixed text.
inline constexpr uint16_t RTL = 0x8000, INDEX = 0x7fff;

inline std::vector<uint32_t> codepoints(std::string_view s) {
  std::vector<uint32_t> out;
  for (size_t i = 0; i < s.size();) out.push_back(screen_text_runs::next(s, i));
  return out;
}

// advance(cp, next): the exact font's glyph advance, including kerning. The display marks have no ink or advance.
// An empty result signals an inconsistent mapping; the caller may fall back to its logical measurement.
template <class Advance>
inline std::vector<int> offsets(std::string_view logical, std::string_view marked, std::string_view visual,
                                const std::vector<uint16_t> &conversion, Advance advance) {
  const auto original = codepoints(logical), source = codepoints(marked), drawn = codepoints(visual);
  if (source.size() != drawn.size() || source.size() != conversion.size()) return {};
  std::vector<int> original_of(source.size(), -1);
  size_t at = 0;
  for (size_t i = 0; i < source.size(); ++i) {
    if (at < original.size() && source[i] == original[at]) original_of[i] = int(at++);
    else if (source[i] != 0x200e) return {};  // the only character the adapter inserts
  }
  if (at != original.size()) return {};

  std::vector<int> out(original.size() + 1, -1);
  std::vector<bool> seen(source.size(), false);
  int x = 0;
  if (original.empty()) return {0};
  for (size_t i = 0; i < drawn.size(); ++i) {
    const size_t logical_index = conversion[i] & INDEX;
    if (logical_index >= source.size() || seen[logical_index]) return {};
    seen[logical_index] = true;
    const uint32_t cp = drawn[i], next = i + 1 < drawn.size() ? drawn[i + 1] : 0;
    const int w = cp == 0x200e || cp == 0x200f ? 0 : advance(cp, next);
    if (w < 0) return {};
    const int original_index = original_of[logical_index];
    if (original_index >= 0) {
      const bool rtl = (conversion[i] & RTL) != 0;
      if (original_index == 0) out[0] = rtl ? x + w : x;
      out[original_index + 1] = rtl ? x : x + w;
    }
    x += w;
  }
  for (const int p : out)
    if (p < 0) return {};
  return out;
}
}  // namespace screen_text_caret
