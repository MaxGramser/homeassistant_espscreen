// The network a person chose on the hotspot's page, kept over an update: the flash and ESPHome's own key (wifi_keep.h
// has the story and the rules). Its tests: tests/test_wifi_keep.cpp, tests/test_wifi_keep.py.
#include "wifi_keep.h"

#include "esphome/core/defines.h"

#include <algorithm>

#ifdef USE_WIFI_KEEP
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/application.h"
#include "esphome/core/log.h"
#include "esphome/core/preferences.h"
#include "passport.h"

namespace wifi_keep {
namespace {

using esphome::wifi::SavedWifiSettings;

constexpr const char *TAG = "wifi_keep";
constexpr uint32_t KEY = 0x574B5031;  // "WKP1"

uint32_t mark = 0;
esphome::ESPPreferenceObject kept, own;

Copy read_copy() {
  Copy copy;
  if (!kept.load(&copy)) return {};
  copy.ssid[sizeof(copy.ssid) - 1] = copy.password[sizeof(copy.password) - 1] = 0;
  return copy;
}

class Joined : public esphome::wifi::WiFiConnectStateListener {
 public:
  void on_wifi_connect_state(esphome::StringRef ssid, std::span<const uint8_t, 6>) override {
    if (ssid.size() == 0) return;  // the connection went
    SavedWifiSettings saved{};
    if (!own.load(&saved)) return;  // the network is the YAML's
    saved.ssid[sizeof(saved.ssid) - 1] = saved.password[sizeof(saved.password) - 1] = 0;
    if (!worth_keeping(read_copy(), mark, saved.ssid, saved.password)) return;
    Copy copy;
    copy.yaml = mark;
    memcpy(copy.ssid, saved.ssid, sizeof(copy.ssid));
    memcpy(copy.password, saved.password, sizeof(copy.password));
    kept.save(&copy);
    esphome::global_preferences->sync();
    ESP_LOGI(TAG, "The network entered on the hotspot's page is kept for the next firmware");
  }
};

#ifdef USE_PASSPORT
// ESPHome's own key is made of the build, and one prebuilt firmware serves every passport: installed again over USB
// with another network, it would find the one entered on the hotspot's page before. A passport with another network
// than the last start's wins, as a build of a changed YAML does.
void new_passport(uint32_t yaml) {
  auto last = esphome::global_preferences->make_preference<uint32_t>(KEY + 1, true);
  uint32_t seen = 0;
  if (last.load(&seen) && seen == yaml) return;
  SavedWifiSettings saved{};
  if (own.load(&saved)) {
    const auto &passport = passport::the();
    saved = {};
    memcpy(saved.ssid, passport.wifi_ssid.data(), std::min(passport.wifi_ssid.size(), sizeof(saved.ssid) - 1));
    memcpy(saved.password, passport.wifi_password.data(),
           std::min(passport.wifi_password.size(), sizeof(saved.password) - 1));
    own.save(&saved);
  }
  last.save(&yaml);
  esphome::global_preferences->sync();
}
#endif

}  // namespace

void begin(uint32_t yaml) {
#ifdef USE_PASSPORT
  if (passport::missing()) return;
#endif
  mark = yaml;
  kept = esphome::global_preferences->make_preference<Copy>(KEY, true);
  // ESPHome's own key, as WiFiComponent::start() makes it for a YAML with a network.
  own = esphome::global_preferences->make_preference<SavedWifiSettings>(esphome::App.get_config_version_hash(), true);
#ifdef USE_PASSPORT
  new_passport(yaml);
#endif
  static Joined joined;
  esphome::wifi::global_wifi_component->add_connect_state_listener(&joined);

  const Copy copy = read_copy();
  SavedWifiSettings saved{};
  switch (at_boot(copy, yaml, own.load(&saved))) {
    case Boot::nothing: return;
    case Boot::drop: {
      const Copy none;
      kept.save(&none);
      ESP_LOGI(TAG, "The network in the configuration changed: it wins over the one entered on the hotspot's page");
      return;
    }
    case Boot::take:
      memcpy(saved.ssid, copy.ssid, sizeof(copy.ssid));
      memcpy(saved.password, copy.password, sizeof(copy.password));
      own.save(&saved);
      ESP_LOGI(TAG, "New firmware: the network entered on the hotspot's page is still the one to join");
      return;
  }
}

}  // namespace wifi_keep
#endif
