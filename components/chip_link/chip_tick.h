#pragma once
// The two ticks of a buzzer on a second chip under a finger (docs/SECOND_CHIP.md, "The tick under a finger"): what they
// are made of and when one is left out. chip_speaker.cpp plays them.
//
// Each is one half of a sine and then nothing: a single push of the buzzer's coil, which then rings by itself. How long
// the push lasts is the whole character. 0.18 ms is half a turn of the pitch the buzzer rings at (2.77 kHz), so it
// answers with all it has: the sharp tick of a press. 0.6 ms is slower than it can ring: lower, softer and without a
// peep, for the steps of a slider. Chosen by ear on a SenseCAP Indicator among ten, on 2026-12-23.
//
// Free of ESPHome, so tests/test_chip_tick.cpp walks it on this computer.
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace chip_tick {

enum Tick : uint8_t {
  PRESS,  // a finger landed on something that takes it, or a slider reached its end
  STEP,   // a value under the finger passed a step
};

constexpr uint32_t RATE = 48000;
constexpr size_t SAMPLES = 96;  // 2 ms, the push and the quiet after it
constexpr uint32_t STEP_SPAN_MS = 30;

constexpr float push_ms(Tick tick) { return tick == PRESS ? 0.18f : 0.6f; }

// Sample `i` of a tick, 16 bits.
inline int16_t sample(Tick tick, size_t i) {
  const float turn = static_cast<float>(i) * 1000.0f / static_cast<float>(RATE) / push_ms(tick);
  return turn < 1.0f ? static_cast<int16_t>(32767.0f * std::sin(3.14159265f * turn)) : 0;
}

// Whether a tick is due `since_ms` after the one before it: a press always is; the steps of a quick drag keep 30 ms
// between them, or they run together into a buzz.
constexpr bool due(Tick tick, uint32_t since_ms) { return tick == PRESS || since_ms >= STEP_SPAN_MS; }

}  // namespace chip_tick
