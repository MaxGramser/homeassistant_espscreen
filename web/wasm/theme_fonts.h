#pragma once
// The letters of a screen's theme in the preview (docs/THEMES.md, "In the editor"). A board is built with its theme's
// font; the preview is one program for every screen and has the standard letters built in, so the app draws the theme's
// at the sizes this kind of glass has (screen_manager/app/theme_letters.py, with the calculations of ESPHome's own font
// component) and hands them over as one pack. Each becomes an ESPHome font as the generated ones are, and stands in
// their place before the first widget is made.
//
// The pack, in little-endian words: 0x32544654 ("TFT2"), the number of fonts, and per font its name (32 bytes, filled
// with zeros), baseline, height, descender, x-height, capital height, bits per pixel, the number of glyphs, and per glyph
// its code point, the place of its pixels (bytes from the start of the pack), advance, offset x, offset y, width, height.
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>
#include "generated/font.h"

namespace theme_fonts {
using esphome::font::Font;
using esphome::font::Glyph;
inline std::vector<uint32_t> pack;
inline size_t bytes = 0;
inline std::vector<std::unique_ptr<std::vector<Glyph>>> glyphs;
inline std::vector<std::unique_ptr<Font>> fonts;

inline uint8_t *room(int size) {
  if (size < 8 || size > 16 * 1024 * 1024) return nullptr;
  bytes = size_t(size);
  pack.assign((bytes + 3) / 4, 0);
  return reinterpret_cast<uint8_t *>(pack.data());
}

// Every place is checked: a pack that is cut short leaves the letters it had no room for as they are.
inline void take(const lv_font_t **(*named)(const char *)) {
  constexpr size_t NAME = 8, HEAD = NAME + 7, GLYPH = 7;
  if (pack.size() < 2 || pack[0] != 0x32544654) return;
  const auto *pixels = reinterpret_cast<const uint8_t *>(pack.data());
  size_t at = 2;
  for (uint32_t left = pack[1]; left && at + HEAD <= pack.size(); left--) {
    char name[NAME * 4 + 1] = {};
    memcpy(name, &pack[at], NAME * 4);
    const uint32_t *head = &pack[at + NAME];
    const size_t count = head[6];
    const int bpp = int(head[5]);
    at += HEAD;
    if (count > (pack.size() - at) / GLYPH || bpp < 1 || bpp > 8) return;
    const lv_font_t **place = named(name);
    auto table = std::make_unique<std::vector<Glyph>>();
    // What the pack does not have (the hearts, a sign the theme's font lacks) stays the built-in font's.
    const Font *own = place ? static_cast<const Font *>((*place)->dsc) : nullptr;
    if (own) for (const Glyph &glyph : own->get_glyphs()) table->push_back(glyph);
    std::vector<Glyph> all;
    all.reserve(table->size() + count);
    size_t kept = 0;
    for (size_t i = 0; i < count; i++, at += GLYPH) {
      const uint32_t *g = &pack[at];
      const int wide = int(g[5]), high = int(g[6]);
      if (wide < 0 || high < 0 || wide > 4096 || high > 4096 || g[1] > bytes || (size_t(wide) * high * bpp + 7) / 8 > bytes - g[1]) return;
      while (kept < table->size() && (*table)[kept].code_point < g[0]) all.push_back((*table)[kept++]);
      if (kept < table->size() && (*table)[kept].code_point == g[0]) kept++;
      all.push_back(Glyph(g[0], pixels + g[1], int(g[2]), int(g[3]), int(g[4]), wide, high));
    }
    while (kept < table->size()) all.push_back((*table)[kept++]);
    // One font has one number of bits a pixel, and the glyphs it keeps have the built-in font's.
    if (!own || const_cast<Font *>(own)->get_bpp() != bpp) continue;
    glyphs.push_back(std::make_unique<std::vector<Glyph>>(std::move(all)));
    fonts.push_back(std::make_unique<Font>(glyphs.back()->data(), int(glyphs.back()->size()), int(head[0]), int(head[1]),
                                           int(head[2]), int(head[3]), int(head[4]), uint8_t(bpp)));
    *place = fonts.back()->get_lv_font();
  }
}
}  // namespace theme_fonts
