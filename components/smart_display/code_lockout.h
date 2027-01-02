#pragma once
// A keypad's wait after wrong codes. Every keypad of the screen counts with this and brings its own table: the alarm's
// and the lock tiles' together (alarm_panel.h), and the screen's own lock (glass_lock.h). It counts on the screen's
// clock (millis); what is left is saved by whoever owns it, so a restart does not open it (remaining_s and resume).
// Free of LVGL and ESPHome. Proven by tests/test_alarm_panel.cpp and tests/test_glass_lock.cpp.
#include <cstdint>

namespace code_lockout {
struct Lockout {
  uint32_t (*wait)(unsigned failures);  // the seconds a keypad waits after so many wrong codes in a row
  uint32_t failures = 0, until = 0;     // until: millis() when the lock ends, while `closed`
  bool closed = false;
  bool locked(uint32_t now) const { return closed && (int32_t) (until - now) > 0; }
  uint32_t remaining_s(uint32_t now) const { return locked(now) ? (until - now + 999) / 1000 : 0; }
  // A wrong code; returns the seconds the keypad is now locked for (0: still open).
  uint32_t fail(uint32_t now) {
    ++failures;
    const uint32_t seconds = wait(failures);
    closed = seconds > 0;
    until = now + seconds * 1000;
    return seconds;
  }
  void success() {
    failures = 0;
    until = 0;
    closed = false;
  }
  // After a restart: the failures and the seconds that were left when it was saved, never more than they ever were.
  void resume(uint32_t saved_failures, uint32_t seconds_left, uint32_t now) {
    failures = saved_failures;
    const uint32_t longest = wait(failures);
    closed = seconds_left > 0 && longest > 0;
    until = now + (seconds_left > longest ? longest : seconds_left) * 1000;
  }
  // Every so often: a wait that ran out is over for good. millis() comes round, and 25 days after its end the same
  // `until` would read as still to come.
  void tick(uint32_t now) {
    if (closed && !locked(now)) closed = false;
  }
};
}  // namespace code_lockout
