#pragma once
// What main.cpp and the diagnostics call of glyph_flash.cpp. Only a build whose fonts font_flash.py moved has it.
#include "esphome/core/defines.h"
#ifdef SCREEN_GLYPHS_IN_FLASH
#include <cstdint>
#include <initializer_list>
namespace esphome::font {
class Font;
}

namespace glyph_flash {
// Every font of the build, once, before anything is drawn (font_flash.py writes the call).
void hook(std::initializer_list<esphome::font::Font *> fonts);
struct Counts {
  uint32_t read = 0, kept = 0, failed = 0, bytes = 0, micros = 0, longest = 0;  // longest: microseconds of one glyph
};

Counts counts();
}  // namespace glyph_flash
#endif
