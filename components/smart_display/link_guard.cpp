// What link_guard.h says, on lwIP's connections, ESP-IDF's ping and ESPHome's Wi-Fi. Its test:
// tests/test_link_guard.cpp.
#include "link_guard.h"
#include "esphome/core/defines.h"
#if defined(USE_ESP32) && defined(USE_WIFI)
#include <atomic>
#include <esp_heap_caps.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <ping/ping_sock.h>
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/application.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "lwip/priv/tcp_priv.h"

namespace link_guard {
namespace {

constexpr const char *TAG = "network";
constexpr uint32_t PING_SIZE = 1200;  // with its headers under one frame on every network, and a full message's size
constexpr int NONE = -1;
constexpr const char *WIFI = "WIFI_STA_DEF", *CABLE = "ETH_DEF";  // the names ESPHome gives them

Guard guard;
uint32_t looked_at = 0;
const char *asked = nullptr;  // whose router the running ping asks
esp_ping_handle_t session = nullptr;
std::atomic<int> count{NONE};  // written by the ping's own task when it is through

void through(esp_ping_handle_t hdl, void *) {
  uint32_t replies = 0;
  esp_ping_get_profile(hdl, ESP_PING_PROF_REPLY, &replies, sizeof(replies));
  count = static_cast<int>(replies);
}

bool ask_router(const char *line) {
  esp_netif_t *netif = esp_netif_get_handle_from_ifkey(line);
  esp_netif_ip_info_t ip{};
  if (netif == nullptr || esp_netif_get_ip_info(netif, &ip) != ESP_OK || ip.gw.addr == 0) return false;
  esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
  config.count = PINGS;
  config.data_size = PING_SIZE;
  config.timeout_ms = 1500;
  config.interface = esp_netif_get_netif_impl_index(netif);
  ip_addr_set_ip4_u32(&config.target_addr, ip.gw.addr);
  esp_ping_callbacks_t calls{};
  calls.on_ping_end = through;
  count = NONE;
  if (esp_ping_new_session(&config, &calls, &session) != ESP_OK) {
    session = nullptr;
    return false;
  }
  asked = line;
  if (esp_ping_start(session) == ESP_OK) return true;
  esp_ping_delete_session(session);
  session = nullptr;
  return false;
}

// How many pings this line's router answered, once; NONE while they run, or for the other line's.
int replies_over(const char *line) {
  if (session == nullptr || asked != line || count == NONE) return NONE;
  esp_ping_delete_session(session);
  session = nullptr;
  return count;
}

bool words_unanswered() {
  esphome::LwIPLock lock;  // the list and its connections are the network task's
  for (const tcp_pcb *p = tcp_active_pcbs; p != nullptr; p = p->next)
    if (p->nrtx >= RESENDS) return true;
  return false;
}

}  // namespace

void tick(uint32_t now) {
  if (now - looked_at < EVERY_MS) return;
  looked_at = now;
  auto *wifi = esphome::wifi::global_wifi_component;
  const int replies =
      replies_over(WIFI);  // also of a Wi-Fi that was switched off meanwhile: the next ping needs it gone
  if (wifi == nullptr || wifi->is_disabled()) return;
  if (replies != NONE) {
    guard.answered(now, replies);
    if (replies <= FEW)
      ESP_LOGW(TAG, "The router answered %d of %u large pings, signal %d dBm, %u bytes free inside", replies, PINGS,
               wifi->wifi_rssi(), (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  }
  switch (guard.tick(now, wifi->is_connected(), words_unanswered())) {
    case Do::nothing: return;
    case Do::check:
      if (session != nullptr || !ask_router(WIFI)) guard.failed(now);
      return;
    case Do::rejoin:
      ESP_LOGW(TAG, "Wi-Fi is joined and carries nothing: joining again (%u of %u)", guard.rejoins(), REJOINS);
      esp_wifi_disconnect();  // ESPHome hears it as a network that went, and looks for the best access point
      return;
    case Do::restart:
      ESP_LOGE(TAG, "Wi-Fi still carries nothing after joining %u times: restarting", REJOINS);
      esphome::App.safe_reboot();
      return;
  }
}

#ifdef USE_ETHERNET
Said cable(uint32_t now, bool carries, bool home, bool ask) {
  static Guard wire;
  static bool asking = false;
  const int replies = replies_over(CABLE);
  if (replies != NONE) {
    if (replies <= FEW) ESP_LOGW(TAG, "The router on the cable answered %d of %u large pings", replies, PINGS);
    if (asking) {
      asking = false;
      return replies > FEW ? Said::good : Said::bad;
    }
    wire.answered(now, replies);
  }
  if (ask) {
    if (!asking && session == nullptr) asking = ask_router(CABLE);
    return Said::nothing;
  }
  asking = false;
  switch (wire.tick(now, carries, !home || words_unanswered())) {
    case Do::nothing: break;
    case Do::check:
      if (session != nullptr || !ask_router(CABLE)) wire.failed(now);
      break;
    case Do::rejoin:
    case Do::restart: return Said::silent;
  }
  return Said::nothing;
}
#endif

}  // namespace link_guard
#else
namespace link_guard {
void tick(uint32_t) {}
}  // namespace link_guard
#endif
