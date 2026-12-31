// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_closed_connections.cpp -o /tmp/test_closed_connections && /tmp/test_closed_connections
//
// When a connection the screen closed and nobody answers is dropped (components/smart_display/closed_connections.h).
#include "../components/smart_display/closed_connections.h"
#include <cassert>
#include <cstdio>

using namespace closed_connections;

static bool look(Waiting &w, const Name &n, uint32_t now, uint32_t answered = 0) {
  w.begin();
  const bool due = w.waited(n, answered, now);
  w.end();
  return due;
}

int main() {
  const Name home{0x7592A8C0, 36690, 6053}, again{0x7592A8C0, 36702, 6053};
  {
    Waiting w;
    assert(!look(w, home, 5000));                  // just closed: its last words may still arrive
    assert(!look(w, home, 5000 + GRACE_MS - 1));
    assert(look(w, home, 5000 + GRACE_MS));        // not a word back in all that time
  }
  {
    Waiting w;  // each its own time, also from one address
    w.begin(); assert(!w.waited(home, 0, 0)); w.end();
    w.begin(); assert(!w.waited(home, 0, 10000)); assert(!w.waited(again, 0, 10000)); w.end();
    w.begin(); assert(w.waited(home, 0, GRACE_MS)); assert(!w.waited(again, 0, GRACE_MS)); w.end();
    w.begin(); assert(w.waited(again, 0, 10000 + GRACE_MS)); w.end();
  }
  {
    Waiting w;  // answered in time and gone: the same name later is a new connection
    assert(!look(w, home, 0));
    w.begin(); w.end();
    assert(!look(w, home, GRACE_MS + 1));
  }
  {
    Waiting w;  // slow, but still taking its last words: the time starts anew with each
    assert(!look(w, home, 0, 100));
    assert(!look(w, home, GRACE_MS - 1, 400));
    assert(!look(w, home, GRACE_MS + 5000, 400));
    assert(!look(w, home, 2 * GRACE_MS - 2, 400));
    assert(look(w, home, 2 * GRACE_MS - 1, 400));
  }
  {
    Waiting w;  // the clock that starts over after 49 days
    assert(!look(w, home, UINT32_MAX - 1000));
    assert(!look(w, home, GRACE_MS - 1002));
    assert(look(w, home, GRACE_MS - 1001));
  }
  {
    Waiting w;  // more than there is room for: never dropped early, and in line once there is room
    w.begin();
    for (uint16_t i = 0; i < MOST; i++) assert(!w.waited(Name{1, i, 6053}, 0, 0));
    assert(!w.waited(home, 0, 0));
    w.end();
    w.begin();
    for (uint16_t i = 0; i < MOST; i++) assert(w.waited(Name{1, i, 6053}, 0, GRACE_MS));
    assert(!w.waited(home, 0, GRACE_MS));
    w.end();
    assert(!look(w, home, GRACE_MS + 1000));  // the others are gone in this look, so it has a place from the next
    assert(!look(w, home, GRACE_MS + 2000));
    assert(!look(w, home, 2 * GRACE_MS + 1999));
    assert(look(w, home, 2 * GRACE_MS + 2000));
  }
  printf("test_closed_connections: ok\n");
  return 0;
}
