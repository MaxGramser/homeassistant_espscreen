// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_link_guard.cpp -o /tmp/test_link_guard && /tmp/test_link_guard
//
// When a screen whose Wi-Fi is joined and carries nothing joins again (components/smart_display/link_guard.h).
#include "../components/smart_display/link_guard.h"
#include <cassert>
#include <cstdio>

using namespace link_guard;

struct Screen {
  Guard guard;
  uint32_t now;
  int checks = 0, rejoins = 0, restarts = 0, away = 0;
  explicit Screen(uint32_t start = 1000) : now(start) {}
  // `answers`: how many pings the router answers. A check takes 5 seconds, joining again 4.
  void run(uint32_t seconds, bool stuck, uint8_t answers, bool joined = true) {
    for (uint32_t end = now + seconds * 1000; static_cast<int32_t>(now - end) < 0; now += 1000) {
      const bool here = joined && away == 0;
      if (away > 0) away--;
      switch (guard.tick(now, here, stuck)) {
        case Do::nothing: break;
        case Do::check: checks++; now += 5000; guard.answered(now, answers); break;
        case Do::rejoin: rejoins++; away = 4; break;
        case Do::restart: restarts++; guard = Guard(); break;
      }
    }
  }
};

int main() {
  {
    Screen s;  // a healthy screen: one check after joining, then none
    s.run(24 * 3600, false, 5);
    assert(s.checks == 1 && s.rejoins == 0);
  }
  {
    Screen s;  // a client that is gone: the router answers, so nothing is done, and a few checks a minute at most
    s.run(60, false, 5);
    s.run(3600, true, 5);
    assert(s.rejoins == 0 && s.checks <= 150);
  }
  {
    Screen s;  // the wallbox of 2026-12-29: joined again within a minute, and well after it
    s.run(120, false, 5);
    s.run(45, true, 0);
    assert(s.rejoins == 1);
    s.run(60, false, 5);
    const int checks = s.checks;
    s.run(3600, false, 5);
    assert(s.rejoins == 1 && s.restarts == 0 && s.checks == checks);
  }
  {
    Screen s;  // one bad check is no reason: a burst of noise
    s.run(120, false, 5);
    while (s.checks < 2) s.run(1, true, 1);
    s.run(600, true, 3);
    assert(s.rejoins == 0);
  }
  {
    Screen s;  // joining does not help: one restart, and after it a router that never answers is left alone
    s.run(120, false, 5);
    s.run(6 * 3600, true, 0);
    assert(s.rejoins == REJOINS && s.restarts == 1);
  }
  {
    Screen s;  // a router that never answers pings
    s.run(24 * 3600, true, 0);
    assert(s.rejoins == 0 && s.restarts == 0 && s.checks <= 30 * 24 + 1);
  }
  {
    Screen s;  // no network: ESPHome's own work
    s.run(120, false, 5);
    s.run(3600, true, 0, false);
    assert(s.rejoins == 0);
  }
  {
    Screen s;  // the network went during a check: its count says nothing about the new one
    s.run(120, false, 5);
    s.now += REST_MS;
    assert(s.guard.tick(s.now, true, true) == Do::check);
    s.guard.tick(s.now + 1000, false, true);
    s.guard.answered(s.now + 2000, 0);
    s.now += 3000;
    s.run(60, false, 5);
    assert(s.rejoins == 0);
  }
  {
    Screen s(0xFFFFFFFF - 60000);  // the clock goes round after 49 days
    s.run(120, false, 5);
    s.run(45, true, 0);
    assert(s.rejoins == 1);
  }
  printf("test_link_guard: ok\n");
}
