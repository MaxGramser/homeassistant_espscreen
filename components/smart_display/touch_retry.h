#pragma once
// A touch panel that did not start gets another start (GitHub #257). ESPHome asks a GT911 once, while the screen
// boots: no answer and the driver is marked failed ("Calibration error" in the log) and touch stays dead until the
// next restart, while the rest of the screen works. Seen on the Waveshare ESP32-S3-Touch-LCD-7B, whose touch reset
// hangs on an expander, also with ESPHome 2026.11.1's reworked reset. The chip itself is up a moment later: the bus
// scan of the same boot finds it at 0x5D.
//
// Retry says when to try and how, free of ESPHome: PAUSE_MS after the failure, each pause twice the one before up to
// LONGEST_MS, TRIES in all. The first WITH_RESET of them reset the chip as ESPHome's setup does; the ones after leave it
// running, for a chip that needs longer after its reset than the driver waits. watch() hands it the panel, and costs a
// screen whose touch started nothing: no tick is added. It knows the GT911 only; another driver keeps its one start.
// Its test: tests/test_touch_retry.cpp.
#include <cstdint>
#if __has_include("esphome/components/touchscreen/touchscreen.h")
#include "esphome/components/touchscreen/touchscreen.h"
#define TOUCH_RETRY_PANEL
#endif
#if __has_include("esphome/components/gt911/touchscreen/gt911_touchscreen.h")
#include "esphome/components/gt911/touchscreen/gt911_touchscreen.h"
#include "esphome/core/log.h"
#include "screen_hooks.h"
#define TOUCH_RETRY_GT911
#endif

namespace touch_retry {

constexpr uint32_t PAUSE_MS = 1000, LONGEST_MS = 30000;
constexpr int TRIES = 10, WITH_RESET = 3;

enum class Step : uint8_t { WAIT, RESET, PLAIN, STARTED, GIVE_UP };

class Retry {
 public:
  // `failed` and `ready`: what the driver says now. Neither while a start is under way.
  Step step(uint32_t now, bool failed, bool ready) {
    if (over_) return Step::WAIT;
    if (ready && !failed) {
      over_ = true;
      return Step::STARTED;
    }
    if (!failed) return Step::WAIT;
    if (!waiting_) {
      if (tries_ == TRIES) {
        over_ = true;
        return Step::GIVE_UP;
      }
      waiting_ = true;
      since_ = now;
      return Step::WAIT;
    }
    if (now - since_ < pause_) return Step::WAIT;
    waiting_ = false;
    pause_ = pause_ * 2 < LONGEST_MS ? pause_ * 2 : LONGEST_MS;
    return ++tries_ <= WITH_RESET ? Step::RESET : Step::PLAIN;
  }
  int tries() const { return tries_; }

 private:
  uint32_t since_ = 0, pause_ = PAUSE_MS;
  int tries_ = 0;
  bool waiting_ = false, over_ = false;
};

// Any other driver: nothing to do. The driver's own class and no template: a template took the pointer id() gives for
// a panel it did not know, and left the GT911 out of the firmware without a word.
#ifdef TOUCH_RETRY_PANEL
inline void watch(esphome::touchscreen::Touchscreen *) {}
#endif

#ifdef TOUCH_RETRY_GT911
inline void watch(esphome::gt911::GT911Touchscreen *panel) {
  if (!panel->is_failed()) return;
  screen_hooks::tick().push_back([panel](uint32_t now) {
    static Retry retry;
    const Step step = retry.step(now, panel->is_failed(), panel->can_proceed());
    switch (step) {
      case Step::WAIT:
        return;
      case Step::PLAIN:
        panel->set_reset_pin(nullptr);  // for good: the resets did not help
        [[fallthrough]];
      case Step::RESET:
        ESP_LOGW("touch", "The touch panel did not start: try %d of %d", retry.tries(), TRIES);
        panel->reset_to_construction_state();
        // The driver moved on to 0x14 when 0x5D did not answer, and tries no other address from there.
        panel->set_i2c_address(0x5D);
        // Not call(): that would read the display's size again, which a turned screen has swapped by now.
        panel->setup();
        return;
      case Step::STARTED:
        // A failed component was taken out of the loop; these two put it back in.
        panel->start_poller();
        panel->disable_loop();
        panel->enable_loop();
        ESP_LOGW("touch", "The touch panel started at try %d", retry.tries());
        return;
      case Step::GIVE_UP:
        ESP_LOGE("touch", "The touch panel did not start in %d tries", TRIES);
        return;
    }
  });
}
#endif

}  // namespace touch_retry
