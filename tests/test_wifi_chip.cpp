// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_wifi_chip.cpp -o /tmp/test_wifi_chip && /tmp/test_wifi_chip
// The Wi-Fi co-processor's firmware (components/smart_display/wifi_chip.h, FirmwareOnce): asked once, never before Wi-Fi
// is up, and never again once it answered. And the scan an older C6 refuses while it joins a network by itself
// (scan_or_leave): its attempt is ended and the scan asked again, a few times at most, never under a connection of the
// screen's own.
#include "../components/smart_display/wifi_chip.h"
#include <cassert>
#include <cstdio>

int main() {
  wifi_chip::FirmwareOnce once;
  bool up = false;
  int asks = 0;
  auto ask = [&asks] { ++asks; return std::string("ESP-Hosted 2.3.2 (host 2.12.12)"); };
  // Before Wi-Fi is up: "unknown", and the C6 is not asked (the question goes over the link Wi-Fi brings up).
  for (int i = 0; i < 3; ++i) assert(once.get([&up] { return up; }, ask) == "unknown");
  assert(asks == 0 && once.asked == 0);
  // Up: asked once, and its words are the answer from then on, also when Wi-Fi goes again.
  up = true;
  assert(once.get([&up] { return up; }, ask) == "ESP-Hosted 2.3.2 (host 2.12.12)");
  up = false;
  for (int i = 0; i < 5; ++i) assert(once.get([&up] { return up; }, ask) == "ESP-Hosted 2.3.2 (host 2.12.12)");
  assert(asks == 1 && once.asked == 1);
  // A scan the C6 refuses while it joins a network by itself.
  constexpr int OK = 0, REFUSED = 0x3006, OTHER = -1;
  int scans = 0, left = 0, refusals = 0, then = OK;
  const auto scan = [&] { return scans++ < refusals ? REFUSED : then; };
  const auto leave = [&] { ++left; };
  const auto run = [&](bool up, int refuse, int after) {
    scans = left = 0, refusals = refuse, then = after;
    return wifi_chip::scan_or_leave(up, REFUSED, scan, leave);
  };
  assert(run(false, 0, OK) == OK && scans == 1 && left == 0);        // taken at once: the C6 is left alone
  assert(run(false, 1, OK) == OK && scans == 2 && left == 1);        // refused once: its attempt ended, asked again
  assert(run(false, 0, OTHER) == OTHER && scans == 1 && left == 0);  // another fault is ESPHome's, as before
  assert(run(false, 99, OK) == REFUSED && left == wifi_chip::SCAN_AGAIN && scans == left + 1);  // and it ends
  assert(run(true, 99, OK) == REFUSED && scans == 1 && left == 0);   // the screen's own connection is never left
  std::puts("wifi chip: asked once, never before Wi-Fi; a refused scan asked again");
  return 0;
}
