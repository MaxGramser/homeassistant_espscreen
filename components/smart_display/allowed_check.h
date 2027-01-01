// Whether this screen may perform actions in Home Assistant (the ESPHome integration's option, off for a new device).
//
// Home Assistant says nothing at all to a screen that may not, so all there is to go by is an answer that never comes.
// But it also answers a call only once that is done (a script that takes a minute, a slow cloud), and never when the
// device behind it fails (esphome/manager.py, _handle_service_call_with_notification). One tap without an answer
// therefore proves nothing, and until 0.4.136 it did bring the card that sends people to that option.
//
// So any answer since the start proves that the screen may. Without one, a tap that stays unanswered makes the screen
// ask something Home Assistant is done with at once and that changes nothing. Only when that too stays unanswered over
// the same connection the card comes, once per start. Its test: tests/test_allowed_check.cpp.
#pragma once
#include <cstdint>

class AllowedCheck {
 public:
  static constexpr uint32_t PATIENCE_MS = 10000;

  // Home Assistant answered something, yes or no and however late: it listens to this screen.
  void answered() {
    proven_ = true;
    asking_ = false;
  }
  // An action stayed without an answer. True when the question should go out now.
  bool unanswered(uint64_t session, uint32_t now) {
    if (proven_ || told_ || asking_) return false;
    asking_ = true;
    session_ = session;
    since_ = now;
    return true;
  }
  // Each tick; `linked`: Home Assistant is on the line. True once, when the card should come.
  bool tell(uint64_t session, bool linked, uint32_t now) {
    if (!asking_) return false;
    if (!linked || session != session_) {  // the question or its answer may be lost with the connection
      asking_ = false;
      return false;
    }
    // Signed: `now` is the clock of the tick, taken before the question of that same tick went out. Unsigned, those few
    // milliseconds counted as an age, and the card came in the moment of the question.
    if (static_cast<int32_t>(now - since_) < static_cast<int32_t>(PATIENCE_MS)) return false;
    asking_ = false;
    told_ = true;
    return true;
  }

 private:
  bool proven_ = false, told_ = false, asking_ = false;
  uint64_t session_ = 0;
  uint32_t since_ = 0;
};
