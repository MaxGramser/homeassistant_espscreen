// The Wi-Fi co-processor's restart and firmware (wifi_chip.h says why).
// Its tests: tests/test_wifi_chip.cpp and tests/test_wifi_chip.py.
#include "wifi_chip.h"
#include "esphome/core/defines.h"

#ifdef USE_ESP32_HOSTED
#include <cinttypes>
#include <cstdio>

#include <esp_hosted.h>
#include <esp_hosted_host_fw_ver.h>
#include <esp_rom_sys.h>
#include <esp_system.h>
#include <esp_wifi.h>

#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/log.h"

namespace wifi_chip {

namespace {

constexpr const char *TAG = "wifi_chip";

void reset_whole_system() { esp_rom_software_reset_system(); }

// Before app_main, so before every other handler: esp_restart() runs them newest first, this one last.
__attribute__((constructor)) void restart_whole() { esp_register_shutdown_handler(reset_whole_system); }

FirmwareOnce once;

// One RPC over the link: the C6's own version, beside the host driver's this firmware was built with.
std::string ask_c6() {
  esp_hosted_coprocessor_fwver_t ver{};
  char text[64];
  if (esp_hosted_get_coprocessor_fwversion(&ver) == ESP_OK) {
    snprintf(text, sizeof(text), "ESP-Hosted %" PRIu32 ".%" PRIu32 ".%" PRIu32 " (host %d.%d.%d)", ver.major1,
             ver.minor1, ver.patch1, ESP_HOSTED_VERSION_MAJOR_1, ESP_HOSTED_VERSION_MINOR_1,
             ESP_HOSTED_VERSION_PATCH_1);
  } else {
    snprintf(text, sizeof(text), "ESP-Hosted unknown (host %d.%d.%d)", ESP_HOSTED_VERSION_MAJOR_1,
             ESP_HOSTED_VERSION_MINOR_1, ESP_HOSTED_VERSION_PATCH_1);
  }
  ESP_LOGI(TAG, "Wi-Fi co-processor: %s", text);
  return text;
}

}  // namespace

static bool wifi_up() {
  auto *wifi = esphome::wifi::global_wifi_component;
  return wifi != nullptr && wifi->is_connected();
}

std::string firmware() { return once.get(wifi_up, ask_c6); }

}  // namespace wifi_chip

extern "C" {
esp_err_t __real_esp_wifi_scan_start(const wifi_scan_config_t *config, bool block);
esp_err_t __wrap_esp_wifi_scan_start(const wifi_scan_config_t *config, bool block) {
  return wifi_chip::scan_or_leave(
      wifi_chip::wifi_up(), ESP_ERR_WIFI_STATE, [&] { return __real_esp_wifi_scan_start(config, block); },
      [] {
        ESP_LOGI(wifi_chip::TAG,
                 "The Wi-Fi co-processor was joining a network by itself: ended, for the screen's own scan");
        esp_wifi_disconnect();
      });
}
}

#else

namespace wifi_chip {

std::string firmware() { return "unknown"; }

}  // namespace wifi_chip

#endif
