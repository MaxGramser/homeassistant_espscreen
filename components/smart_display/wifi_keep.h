#pragma once
// The network a person chose on the hotspot's page, kept over an update (report TR-7K0ZCF).
//
// ESPHome keeps the network entered on the page of its fallback hotspot (captive_portal) under a key made of the
// configuration's hash and ESPHome's version, whenever the YAML names a network of its own (WiFiComponent::start). So
// every new firmware lost it: a screen that got its network by phone came back from each update looking for the one in
// secrets.yaml, and opened its hotspot again. ESPHome does that on purpose, so that a network changed in the YAML wins.
//
// This keeps a copy under a key that stays, with a mark of the YAML's own networks (wifi_keep_hash.py). At boot, before
// Wi-Fi starts, a firmware that finds no network under its own key takes the copy, but only while the YAML still names
// the same networks: a network or a password changed there wins, and the copy goes. The copy is made whenever Wi-Fi
// connects. Only a build with a hotspot page has any of this (smart_display's __init__.py, USE_WIFI_KEEP).
// Its tests: tests/test_wifi_keep.cpp, tests/test_wifi_keep.py.
#include <cstdint>
#include <cstring>

namespace wifi_keep {

struct Copy {
  uint32_t yaml = 0;  // the mark of the networks in the YAML when this one was entered
  char ssid[33] = {};
  char password[65] = {};
  bool filled() const { return ssid[0] != 0; }
  bool same(const char *name, const char *pass) const {
    return strncmp(ssid, name, sizeof(ssid)) == 0 && strncmp(password, pass, sizeof(password)) == 0;
  }
};

enum class Boot : uint8_t { nothing, take, drop };
// `own` says whether this firmware has a network under ESPHome's own key.
inline Boot at_boot(const Copy &copy, uint32_t yaml, bool own) {
  if (!copy.filled()) return Boot::nothing;
  if (copy.yaml != yaml) return Boot::drop;
  return own ? Boot::nothing : Boot::take;
}

// Whether the flash needs writing: only for another network than the copy already holds.
inline bool worth_keeping(const Copy &copy, uint32_t yaml, const char *ssid, const char *password) {
  return ssid[0] != 0 && (copy.yaml != yaml || !copy.same(ssid, password));
}

// From the generated setup(), before any component starts; `yaml` is the mark of the YAML's networks.
void begin(uint32_t yaml);

}  // namespace wifi_keep
