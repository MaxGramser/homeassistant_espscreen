#include "components/smart_display/touch_retry.h"
#include <cassert>
#include <cstdio>
using namespace touch_retry;

// A panel that answers from its `good`-th try on; -1: never. Each try takes a tick, as the driver's reset does.
// Returns the tries made, and how many of them reset the chip.
static int run(int good, int &resets, bool &started, uint32_t start, uint32_t &took) {
  Retry retry;
  bool failed = true, ready = false, busy = false;
  resets = 0;
  started = false;
  for (uint32_t at = 0; at < 600000; at += 250) {
    if (busy) {
      busy = false;
      ready = good > 0 && retry.tries() >= good;
      failed = !ready;
    }
    const Step step = retry.step(start + at, failed, ready);
    if (step == Step::RESET || step == Step::PLAIN) {
      assert(!started);
      resets += step == Step::RESET;
      failed = false;
      busy = true;
    }
    if (step == Step::STARTED || step == Step::GIVE_UP) {
      // Said once, then quiet whatever the driver says.
      assert(!took);
      took = at;
      started = step == Step::STARTED;
      failed = !started;
    }
  }
  return retry.tries();
}

int main() {
  int resets = 0;
  bool started = false;
  uint32_t took = 0;
  // Up at the first try, well within two seconds.
  assert(run(1, resets, started, 0, took) == 1 && started && resets == 1 && took <= 2000);
  // A chip that only answers when it is left alone: the resets stop after three.
  took = 0;
  assert(run(WITH_RESET + 1, resets, started, 0, took) == WITH_RESET + 1 && started && resets == WITH_RESET);
  // A chip that never answers: every try made, then it stops.
  took = 0;
  assert(run(-1, resets, started, 0, took) == TRIES && !started && resets == WITH_RESET && took > 60000);
  // The clock running over changes nothing.
  took = 0;
  assert(run(2, resets, started, 0xFFFFFE00u, took) == 2 && started && took <= 5000);
  // No pause before its time, and the second pause is the longer one.
  Retry retry;
  assert(retry.step(100, true, false) == Step::WAIT);
  assert(retry.step(100 + PAUSE_MS - 1, true, false) == Step::WAIT);
  assert(retry.step(100 + PAUSE_MS, true, false) == Step::RESET);
  assert(retry.step(5000, false, false) == Step::WAIT);
  assert(retry.step(6000, true, false) == Step::WAIT);
  assert(retry.step(6000 + PAUSE_MS, true, false) == Step::WAIT);
  assert(retry.step(6000 + 2 * PAUSE_MS, true, false) == Step::RESET);
  puts("touch_retry: ok");
}
