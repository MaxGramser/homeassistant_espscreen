#pragma once
// What a second chip's air sensors read (chip_protocol.h, READINGS), as the screen uses it: which of them Home Assistant
// gets, when a reading goes there, and what the app is told of the loose sensor's plug (docs/SECOND_CHIP.md, "The
// sensors"). Pure; chip_air.cpp has the line, the memory and the entities. tests/test_chip_readings.cpp proves it.
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "chip_protocol.h"

namespace chip_readings {

using namespace chip_protocol;

enum Kind : uint8_t { CO2 = 0, VOC, TEMPERATURE, HUMIDITY, KINDS };

struct Readings {
  uint8_t which = 0;                            // READS_* and OTHER_PORT
  float value[KINDS] = {NAN, NAN, NAN, NAN};  // NAN: nothing to say yet, or no more
};

inline bool parse(const uint8_t *p, size_t size, Readings &out) {
  if (size < READINGS_SIZE) return false;
  const uint16_t co2 = u16(p + 1), voc = u16(p + 3), temperature = u16(p + 5), humidity = u16(p + 7);
  out.which = p[0];
  out.value[CO2] = co2 ? co2 : NAN;
  out.value[VOC] = voc ? voc : NAN;
  out.value[TEMPERATURE] = temperature == NO_TEMPERATURE ? NAN : static_cast<int16_t>(temperature) / 100.0f;
  out.value[HUMIDITY] = humidity == NO_HUMIDITY ? NAN : humidity / 100.0f;
  return true;
}

// The sensors this screen has, kept over a restart as READS_* bits. ESPHome takes an entity's place in Home Assistant
// only while it starts, so a screen shows what it knew then: one that finds more keeps that and restarts once. A plug
// that is out stays known, so its entities do not come and go.
constexpr uint8_t SENSORS = READS_CO2 | READS_VOC | READS_CLIMATE;
constexpr uint8_t learned(uint8_t known, uint8_t which) { return (known | which) & SENSORS; }

// Whether the entity of a kind is there. The loose sensor lies in the box of every screen with the CO2 sensor, so its two
// come together with that one's: unknown until it is plugged in, without another restart then.
constexpr bool shown(uint8_t known, Kind kind) {
  return kind == CO2 ? (known & READS_CO2) != 0
         : kind == VOC ? (known & READS_VOC) != 0
                       : (known & (READS_CLIMATE | READS_CO2)) != 0;
}
constexpr bool shows_the_same(uint8_t a, uint8_t b) {
  return shown(a, CO2) == shown(b, CO2) && shown(a, VOC) == shown(b, VOC) && shown(a, TEMPERATURE) == shown(b, TEMPERATURE);
}

// What the app is told of the loose sensor (the step `climate`, docs/BOARD_STEPS.md): found once, in the port beside its
// own, or not seen yet. Nothing on a screen that has no such sensor in its box.
constexpr const char *plug(uint8_t known, uint8_t which) {
  return (known & READS_CLIMATE)  ? "found"
         : !(known & READS_CO2)   ? nullptr
         : (which & OTHER_PORT)   ? "other_port"
                                  : "missing";
}

// When a reading goes to Home Assistant: at once when it comes or goes, else every half minute. The chip has one every
// second, and Home Assistant keeps each.
constexpr uint32_t EVERY_MS = 30000;
struct Pace {
  bool said = false, had = false;
  uint32_t at = 0;
  bool now(float value, uint32_t ms) {
    const bool has = !std::isnan(value);
    if (said && has == had && (!has || ms - at < EVERY_MS)) return false;
    said = true;
    had = has;
    at = ms;
    return true;
  }
};

}  // namespace chip_readings
