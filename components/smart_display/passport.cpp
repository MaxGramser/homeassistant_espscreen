// A prebuilt firmware takes its passport (passport.h) at its start: the generated setup() has made ESPHome's components
// with the build's placeholders, and apply() puts this screen's own values in their place before any of them starts.
// Its tests: tests/test_passport.cpp and tests/test_passport.py (the block it reads).
#include "passport.h"

#ifdef USE_PASSPORT
#include "passport_apply.h"

#include <esp_flash.h>
#include <esp_random.h>

#include "esphome/core/application.h"
#include "esphome/core/log.h"
#include "screen_text.h"

namespace passport {
namespace {
constexpr const char *TAG = "passport";

Passport read() {
  auto *block = new uint8_t[SIZE];
  Passport found;
  if (esp_flash_read(nullptr, block, ADDRESS, SIZE) == ESP_OK) found = parse(block, SIZE);
  memset(block, 0, SIZE);
  delete[] block;
  return found;
}

// What the components point into for as long as the screen runs.
Passport &kept() {
  static Passport passport = read();
  return passport;
}
}  // namespace

const Passport &the() { return kept(); }

bool speaks(const char *code) {
  static const std::string language = [] {
    screen_text::choose(kept().language.c_str());
    return std::string(screen_text::LANGUAGE);
  }();
  return language == code;
}

void apply(esphome::wifi::WiFiComponent *wifi, esphome::api::APIServer *api, esphome::ESPHomeOTAComponent *ota) {
  Passport &own = kept();
  if (!own.valid) {
    // The placeholders are in a firmware anyone can download, so they never guard a screen: keys nobody knows, and no
    // network at all, not even the hotspot.
    esp_fill_random(own.api_key, sizeof(own.api_key));
    char password[2 * 16 + 1];
    uint8_t random[16];
    esp_fill_random(random, sizeof(random));
    for (size_t i = 0; i < sizeof(random); ++i) snprintf(password + 2 * i, 3, "%02x", random[i]);
    own.ota_password = password;
    wifi->clear_sta();
    wifi->set_enable_on_boot(false);
  }
  api->set_noise_psk(own.api_key);
  ota->set_noise_psk(own.api_key);
  ota->set_auth_password(own.ota_password);
  if (!own.valid) {
    ESP_LOGE(TAG, "This screen has no passport: install it again over USB");
    return;
  }
  // The name a second time: the generated setup() gave the build's. Its other work (this task's watchdog) is done
  // already.
  esphome::App.pre_setup(own.name.c_str(), own.name.size(), own.friendly_name.c_str(), own.friendly_name.size());
  esphome::wifi::WiFiAP network;
  network.set_ssid(own.wifi_ssid);
  network.set_password(own.wifi_password);
  wifi->set_sta(network);
  esphome::wifi::WiFiAP hotspot;
  hotspot.set_ssid(own.hotspot_ssid);
  hotspot.set_password(own.hotspot_password);
  wifi->set_ap(hotspot);
  screen_text::choose(own.language.c_str());
  ESP_LOGI(TAG, "This screen is %s", own.name.c_str());
}

}  // namespace passport
#endif
