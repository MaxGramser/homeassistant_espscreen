// What network_way.h decides, on ESPHome's Ethernet and Wi-Fi. The question to the cable's router is link_guard.cpp's.
// Its tests: tests/test_network_way.cpp, tests/test_ethernet.py.
#include "network_way.h"
#include "esphome/core/defines.h"
#if defined(USE_ESP32) && defined(USE_ETHERNET) && defined(USE_WIFI)
#include "esphome/components/api/api_server.h"
#include "esphome/components/ethernet/ethernet_component.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/log.h"
#include "esphome/core/helpers.h"
#include "esphome/core/util.h"
#include "link_guard.h"
#include <atomic>
#include <driver/gpio.h>
#include <esp_eth.h>
#include <esp_event.h>
#include <esp_netif.h>
#include <esp_private/gpio.h>
#include <lwip/dns.h>
#include <soc/io_mux_reg.h>

namespace network_way {
namespace {

constexpr const char *TAG = "network";
Choice the_choice;
Cable the_cable;
uint32_t looked_at = 0;
constexpr uint32_t GOODBYE_MS = 2 * SECOND;  // for Home Assistant to hang up before its network goes
bool wifi_goes = false;                      // the cable took over and Wi-Fi is about to be switched off

const char *words(Why why) {
  switch (why) {
    case Why::start: return "start";
    case Why::plugged: return "the cable has a link and an address";
    case Why::unplugged: return "the cable lost its link";
    case Why::silent: return "the router on the cable does not answer";
    case Why::stranger: return "Home Assistant does not come over the cable";
    case Why::no_better: return "Home Assistant does not come over Wi-Fi either";
    case Why::again: return "the cable is looked at again";
  }
  return "";
}

uint16_t speed(eth_speed_t speed) { return speed == ETH_SPEED_10M ? 10 : speed == ETH_SPEED_100M ? 100 : 1000; }

// The pin the key and the port share: the port's from the moment a cable has a link, the key's without one. The port
// needs no transmit pin to see a link, its chip reports that over two pins of its own.
int key_pin = -1;
std::atomic<bool> linked{false};

void key_gets_pin() {
  gpio_config_t config{};
  config.pin_bit_mask = 1ULL << key_pin;
  config.mode = GPIO_MODE_INPUT;
  config.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&config);
}

void port_gets_pin() {
#ifdef FUNC_GPIO35_EMAC_PHY_TXD1_PAD
  if (key_pin != 35) return;
  gpio_iomux_output(static_cast<gpio_num_t>(key_pin), FUNC_GPIO35_EMAC_PHY_TXD1_PAD);
  gpio_set_pull_mode(static_cast<gpio_num_t>(key_pin), GPIO_FLOATING);
#endif
}

// A cable that was in before anyone listened for it. The bit holds on to a link that was lost, so it is read twice.
bool link_now() {
  uint32_t status = 0;
  esp_eth_phy_reg_rw_data_t basic_status{.reg_addr = 1, .reg_value_p = &status};
  auto *port = esphome::ethernet::global_eth_component->get_eth_handle();
  for (int i = 0; i < 2; i++) {
    if (port == nullptr || esp_eth_ioctl(port, ETH_CMD_READ_PHY_REG, &basic_status) != ESP_OK) return false;
  }
  return status & (1u << 2);
}

void on_link(void *, esp_event_base_t, int32_t id, void *) {
  if (id == ETHERNET_EVENT_CONNECTED) {
    linked = true;
    port_gets_pin();
  } else if (id == ETHERNET_EVENT_DISCONNECTED || id == ETHERNET_EVENT_STOP) {
    linked = false;
    key_gets_pin();
  }
}

// ESP-IDF forgets every name server whenever Wi-Fi or the cable asks for an address, those of the other one too, and a
// port without a cable asks every 15 seconds (esphome/esphome#19805). So the last ones go back at once; the network
// that comes brings its own. ESPHome 2026.12.3 lets a port without a cable be.
void keep_name_servers() {
  static ip_addr_t known[2];
  static bool have = false;
  if (!ip_addr_isany(dns_getserver(0))) {
    for (u8_t i = 0; i < 2; i++) known[i] = *dns_getserver(i);
    have = true;
  } else if (have) {
    esphome::LwIPLock lock;
    for (u8_t i = 0; i < 2; i++) dns_setserver(i, &known[i]);
  }
}

// Home Assistant called the address that is about to go. Told goodbye it looks for the new one at once; otherwise it
// waits a minute and a half for an answer first. One that is still introducing itself may have called the cable already
// (Choice::due), so it is left to finish.
void say_goodbye() {
  for (auto &client : esphome::api::global_api_server->active_clients()) {
    if (!client->is_authenticated()) continue;
    esphome::api::DisconnectRequest request;
    if (!client->send_message(request)) ESP_LOGW(TAG, "No room to say goodbye");
  }
}

void say() {
  static const char *const WAYS[] = {"Wi-Fi", "Ethernet", "Wi-Fi, the cable is off", "Wi-Fi, trying the cable"};
  ESP_LOGI(TAG, "Now over %s: %s", WAYS[static_cast<int>(the_choice.way())], words(the_choice.why()));
}

}  // namespace

bool key_pressed(int pin) {
  auto *eth = esphome::ethernet::global_eth_component;
  if (key_pin < 0) {
    if (eth == nullptr || !(eth->is_ready() || eth->is_failed())) return false;  // the port sets its pins up first
    key_pin = pin;
    esp_event_handler_instance_register(ETH_EVENT, ESP_EVENT_ANY_ID, on_link, nullptr, nullptr);
    if (link_now()) linked = true;
    if (!linked) key_gets_pin();
    if (linked) port_gets_pin();  // a cable that came in meanwhile
  }
  return !linked && gpio_get_level(static_cast<gpio_num_t>(key_pin)) == 0;
}

const Choice &choice() { return the_choice; }
Cable cable() { return the_cable; }

void tick(uint32_t now) {
  auto *eth = esphome::ethernet::global_eth_component;
  auto *wifi = esphome::wifi::global_wifi_component;
  if (eth == nullptr || wifi == nullptr || eth->is_failed()) return;
  keep_name_servers();
  if (wifi_goes && (!esphome::api_is_connected() || now - the_choice.since() >= GOODBYE_MS)) {
    wifi_goes = false;
    wifi->disable();
  }
  const bool up = eth->is_enabled() && eth->is_connected();
  if (!the_choice.due(now - looked_at, up)) return;
  looked_at = now;
  const Way before = the_choice.way();
  // Whoever is still saying goodbye over Wi-Fi did not come over the cable.
  const bool home = !wifi_goes && esphome::api_is_connected();
  the_choice.tick(now, up, home);
  switch (link_guard::cable(now, up && the_choice.way() == Way::cable, home, up && the_choice.wants_answer())) {
    case link_guard::Said::nothing: break;
    case link_guard::Said::silent: the_choice.silent(now); break;
    case link_guard::Said::good: the_choice.answered(now, true); break;
    case link_guard::Said::bad: the_choice.answered(now, false); break;
  }
  const Way way = the_choice.way();
  if (way == before) return;
  say();
  // The cable first and then Wi-Fi off, or Wi-Fi on and then the cable: never a moment without both on purpose.
  if (the_choice.wifi_on()) wifi->enable();
  if (the_choice.cable_on()) eth->enable();
  else eth->disable();
  wifi_goes = !the_choice.wifi_on();
  if (wifi_goes) say_goodbye();
  the_cable = {};
  if (way == Way::cable) the_cable = {true, speed(eth->get_link_speed()), eth->get_duplex_mode() == ETH_DUPLEX_FULL};
}

}  // namespace network_way
#else
namespace network_way {
void tick(uint32_t) {}
const Choice &choice() {
  static const Choice none;
  return none;
}

Cable cable() { return {}; }
bool key_pressed(int) { return false; }
}  // namespace network_way
#endif
