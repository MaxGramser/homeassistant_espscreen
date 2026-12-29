#pragma once
// The note plugin_dress keeps on a word or a block of a plugin: what it wears (a role, a hue, or a tone over a role)
// and the colour that gave it, in the 32 bits of the object's user data. The colour stands there as the panel shows it,
// in 16 bits: an object that has another one by now was coloured by the plugin itself, and stays as the plugin made it.
// Pure: tests/test_plugin_note.cpp.
#include <cstdint>

namespace plugin_note {
// A role or a hue; from TONE on a tone (tessera::Tone) over the role in `value`.
enum Wears : uint8_t { ROLE = 0, HUE = 1, TONE = 2 };
struct Note {
  uint8_t wears = ROLE, value = 0;
  uint16_t color = 0;
};

// The first five bits say it is a note: no address of an ESP32 of any kind lies from 0x78000000 to 0x7FFFFFFF, so what
// a plugin keeps there itself is never taken for one.
constexpr uintptr_t MARK = 0x78000000, OF_MARK = ~uintptr_t(0x07FFFFFF);

constexpr uint16_t shown(uint8_t r, uint8_t g, uint8_t b) { return uint16_t((r >> 3) << 11 | (g >> 2) << 5 | b >> 3); }
constexpr bool is_note(uintptr_t data) { return (data & OF_MARK) == MARK; }
constexpr uintptr_t pack(const Note &n) {
  return MARK | uintptr_t(n.wears & 7) << 24 | uintptr_t(n.value) << 16 | n.color;
}

constexpr Note unpack(uintptr_t data) {
  return {uint8_t(data >> 24 & 7), uint8_t(data >> 16 & 0xFF), uint16_t(data & 0xFFFF)};
}
}  // namespace plugin_note
