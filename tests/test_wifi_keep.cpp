// The network entered on the hotspot's page, kept over an update (wifi_keep.h): when a new firmware takes the copy, when
// the YAML wins, and when the flash is written at all.
#include "components/smart_display/wifi_keep.h"
#include <cassert>
#include <cstdio>
using namespace wifi_keep;

static Copy entered(uint32_t yaml, const char *ssid, const char *password) {
  Copy c;
  c.yaml = yaml;
  strncpy(c.ssid, ssid, sizeof(c.ssid) - 1);
  strncpy(c.password, password, sizeof(c.password) - 1);
  return c;
}

int main() {
  const Copy none, home = entered(7, "Home", "secret");
  // Nothing was ever entered: ESPHome does as it always did.
  assert(at_boot(none, 7, false) == Boot::nothing);
  // A new firmware, the same networks in the YAML: the one entered by phone is taken along.
  assert(at_boot(home, 7, false) == Boot::take);
  // The same firmware again has it under its own key.
  assert(at_boot(home, 7, true) == Boot::nothing);
  // A network or a password changed in the YAML wins, and the copy goes, so it cannot come back later.
  assert(at_boot(home, 8, false) == Boot::drop);

  // Written once per network, not at every connection.
  assert(worth_keeping(none, 7, "Home", "secret"));
  assert(!worth_keeping(home, 7, "Home", "secret"));
  assert(worth_keeping(home, 7, "Home", "other"));
  assert(worth_keeping(home, 7, "Upstairs", "secret"));
  assert(worth_keeping(home, 8, "Home", "secret"));
  assert(!worth_keeping(home, 7, "", ""));

  // The longest name and password ESPHome keeps fit whole.
  const Copy longest = entered(7, "12345678901234567890123456789012",
                               "1234567890123456789012345678901234567890123456789012345678901234");
  assert(strlen(longest.ssid) == 32 && strlen(longest.password) == 64);
  assert(!worth_keeping(longest, 7, longest.ssid, longest.password));
  puts("wifi keep: a new firmware takes the phone's network, the YAML's change wins");
}
