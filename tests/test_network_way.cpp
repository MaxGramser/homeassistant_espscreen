// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_network_way.cpp -o /tmp/test_network_way && /tmp/test_network_way
//
// Cable or Wi-Fi on a board that has both (components/smart_display/network_way.h).
#include "../components/smart_display/network_way.h"
#include <cassert>
#include <cstdio>

using namespace network_way;

// A house: whether the cable is in, whether its router answers, and over which of the two Home Assistant can come. It
// takes a few seconds to come after every change.
struct House {
  Choice choice;
  uint32_t now;
  bool plugged = false, router = true, home_by_cable = true, home_by_wifi = true;
  uint32_t up = 0, settled = 0, offline = 0, longest = 0;
  Way last = Way::wifi;
  int changes = 0;
  explicit House(uint32_t start = 1000) : now(start) {}
  bool home() const {
    const bool can = choice.wifi_on() ? home_by_wifi : plugged && router && home_by_cable;
    return can && settled >= 5;
  }
  void run(uint32_t seconds) {
    for (; seconds; --seconds, now += 1000) {
      up = plugged && choice.cable_on() ? up + 1 : 0;
      settled++;
      offline = home() ? 0 : offline + 1;
      longest = offline > longest ? offline : longest;
      choice.tick(now, up >= 3, home());
      // Home Assistant is away and the router silent: link_guard.h says so after about 40 seconds.
      if (choice.way() == Way::cable && !router && offline > 40) choice.silent(now);
      if (choice.wants_answer() && up >= 5) choice.answered(now, router);
      if (choice.wifi_on() != (last != Way::cable)) settled = 0;
      if (choice.way() != last) changes++;
      last = choice.way();
    }
  }
};

int main() {
  {
    // The cable is seen the moment it comes and after that once a second, so nobody can have called it before.
    Choice c;
    assert(!c.due(999, false) && c.due(1000, false) && c.due(0, true));
    c.tick(5000, true, false);
    assert(c.way() == Way::cable && !c.due(0, true) && !c.due(999, true) && c.due(1000, true));
    // Nor when it is looked at again after Home Assistant did not come over it. One whose router was silent is asked first.
    for (const bool silent : {false, true}) {
      Choice again;
      again.tick(0, true, false);
      uint32_t now = PATIENCE_MS;
      if (silent) again.silent(now);
      else again.tick(now, true, false);
      assert(again.way() == Way::away && !again.due(0, true));
      again.tick(now += STRANGER_AGAIN_MS, false, true);
      assert(again.way() == Way::trying && again.due(0, true) == !silent);
    }
  }
  {
    House h;  // no cable, ever: Wi-Fi, and nothing else happens
    h.run(48 * 3600);
    assert(h.choice.way() == Way::wifi && h.changes == 0 && h.choice.wifi_on() && h.choice.cable_on());
  }
  {
    House h;  // plugged in, out and in again
    h.run(60);
    h.plugged = true;
    h.run(5);
    assert(h.choice.way() == Way::cable && !h.choice.wifi_on() && h.choice.why() == Why::plugged);
    h.run(48 * 3600);
    assert(h.choice.way() == Way::cable && h.changes == 1);
    h.plugged = false;
    h.run(2);
    assert(h.choice.way() == Way::wifi && h.choice.wifi_on() && h.choice.why() == Why::unplugged);
    h.plugged = true;
    h.run(5);
    assert(h.choice.way() == Way::cable);
  }
  {
    House h;  // the router behind the cable dies: Wi-Fi within a minute, and the cable once it answers again
    h.plugged = true;
    h.run(600);
    h.router = false;
    h.longest = 0;
    h.run(3600);
    assert(h.choice.wifi_on() && h.home() && h.longest < 60);
    h.router = true;
    h.run(11 * 60);
    assert(h.choice.way() == Way::cable && h.choice.why() == Why::again && h.longest < 60);
  }
  {
    House h;  // a network without Home Assistant: Wi-Fi after the patience, and ever fewer looks at the cable
    h.plugged = true;
    h.home_by_cable = false;
    h.run(PATIENCE_MS / 1000 + 20);
    assert(h.choice.way() == Way::away && h.choice.why() == Why::stranger && h.home());
    h.changes = 0;
    h.run(24 * 3600);
    assert(h.choice.why() == Why::stranger && h.changes <= 3 * 8);
    h.home_by_cable = true;  // repaired: found again by itself
    h.run(13 * 3600);
    assert(h.choice.way() == Way::cable && h.home());
  }
  {
    House h;  // Home Assistant starts five minutes after the screen (a power cut): on the cable, whoever was first
    h.plugged = true;
    h.home_by_cable = h.home_by_wifi = false;
    h.run(300);
    h.home_by_cable = h.home_by_wifi = true;
    h.run(20 * 60);
    assert(h.choice.way() == Way::cable && h.home());
  }
  {
    House h;  // Home Assistant restarts for ten minutes: the cable brought it before, so nothing moves
    h.plugged = true;
    h.run(600);
    h.changes = 0;
    h.home_by_cable = h.home_by_wifi = false;
    h.run(600);
    h.home_by_cable = h.home_by_wifi = true;
    h.run(60);
    assert(h.changes == 0 && h.home());
  }
  {
    House h;  // no Wi-Fi at all and Home Assistant away for a day: back on the cable most of the time, no restless hops
    h.plugged = true;
    h.home_by_cable = h.home_by_wifi = false;
    h.run(24 * 3600);
    assert(h.changes <= 3 * 50);  // off it, a look, on it again: once in the half hour
    h.home_by_cable = true;
    h.run(5 * 60);
    assert(h.choice.way() == Way::cable && h.home());
  }
  {
    House h;  // left alone with a cable that is pulled out meanwhile: the next one is taken at once
    h.plugged = true;
    h.run(600);
    h.router = false;
    h.run(60);
    assert(h.choice.way() == Way::away);
    h.plugged = false;
    h.run(3 * 60);
    assert(h.choice.way() == Way::wifi);
    h.router = true;
    h.plugged = true;
    h.run(5);
    assert(h.choice.way() == Way::cable);
  }
  {
    House h(0xFFFFFFFF - 30000);  // the clock comes round
    h.plugged = true;
    h.home_by_cable = false;
    h.run(PATIENCE_MS / 1000 + 20);
    assert(h.choice.way() == Way::away && h.home());
  }
  std::puts("network way: cable first, Wi-Fi when it leads nowhere, back by itself");
}
