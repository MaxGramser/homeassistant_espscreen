// When the card "may this screen perform actions?" comes, and above all when it does not (allowed_check.h).
#include "components/smart_display/allowed_check.h"
#include <cassert>
#include <cstdio>

int main() {
  constexpr uint32_t WAIT = AllowedCheck::PATIENCE_MS;
  {  // the screen may not perform actions: the tap and the question both stay unanswered, one card per start
    AllowedCheck c;
    assert(!c.tell(1, true, 0));
    assert(c.unanswered(1, 100));
    assert(!c.unanswered(1, 200));  // one question at a time
    assert(!c.tell(1, true, 100 + WAIT - 1));
    assert(c.tell(1, true, 100 + WAIT));
    assert(!c.tell(1, true, 100 + WAIT + 1));
    assert(!c.unanswered(1, 90000));
  }
  {  // a slow script or a device that fails: the question is answered, so no card, not later either
    AllowedCheck c;
    assert(c.unanswered(1, 0));
    c.answered();
    assert(!c.tell(1, true, WAIT * 2));
    assert(!c.unanswered(1, WAIT * 3));
  }
  {  // an earlier tap was answered (a refusal counts): not even a question
    AllowedCheck c;
    c.answered();
    assert(!c.unanswered(1, 0));
  }
  {  // the connection went, or came back as another: nothing is known, and the next tap may ask again
    AllowedCheck c;
    assert(c.unanswered(1, 0));
    assert(!c.tell(1, false, WAIT));
    assert(c.unanswered(1, WAIT));
    assert(!c.tell(2, true, WAIT * 2));
    assert(c.unanswered(2, WAIT * 2));
    assert(c.tell(2, true, WAIT * 3));
  }
  {  // the question goes out within a tick, so its time lies past that tick's own: still ten seconds of patience
    AllowedCheck c;
    assert(c.unanswered(1, 5003));
    assert(!c.tell(1, true, 5000));
    c.answered();
    assert(!c.tell(1, true, 5000 + WAIT * 2));
  }
  {  // over the end of the clock
    AllowedCheck c;
    assert(c.unanswered(1, 0xFFFFFF00u));
    assert(!c.tell(1, true, 0xFFFFFF00u + WAIT - 1));
    assert(c.tell(1, true, 0xFFFFFF00u + WAIT));
  }
  std::puts("test_allowed_check: ok");
}
