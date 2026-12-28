// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_chip_tick.cpp -o /tmp/test_chip_tick && /tmp/test_chip_tick
// The ticks of a buzzer on a second chip (chip_tick.h): one push each, that starts and ends at rest, the press's shorter
// than the step's; they fit one frame of the line; and the steps of a quick drag keep their distance.
#include "../components/chip_link/chip_tick.h"
#include "../components/chip_link/chip_protocol.h"
#include <cassert>
#include <cstdio>

using namespace chip_tick;

static size_t pushed(Tick tick) {
  size_t count = 0;
  int peak = 0;
  for (size_t i = 0; i < SAMPLES; ++i) {
    const int value = sample(tick, i);
    assert(value >= 0);
    if (value > 0) ++count;
    if (value > peak) peak = value;
  }
  assert(peak > 32000);  // all the buzzer can give; the screen's Volume turns it down
  assert(sample(tick, 0) == 0 && sample(tick, SAMPLES - 1) == 0);
  return count;
}

int main() {
  assert(SAMPLES <= chip_protocol::AUDIO_MOST);
  assert(pushed(PRESS) == 8);   // 0.18 ms of 48 kHz
  assert(pushed(STEP) == 28);   // 0.6 ms
  assert(due(PRESS, 0));
  assert(!due(STEP, 0) && !due(STEP, STEP_SPAN_MS - 1) && due(STEP, STEP_SPAN_MS));
  std::puts("chip_tick: ok");
  return 0;
}
