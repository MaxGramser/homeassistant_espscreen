#pragma once
// The answer to a message of the app (packages/core.yaml, action screen_message): its JSON, written where PSRAM is.
//
// ESPHome's own api.respond writes it inside the chip, 1280 bytes and then 2560, for every message and every ping. A
// Waveshare 4 inch short of memory there restarted on the 1280 (TR-W153F2, 2026-12-26). What sends it, ESPHome's own
// buffer, takes PSRAM first already.
#include "esphome/components/api/api_server.h"
#include "esphome/components/json/json_util.h"
#include "esphome/core/log.h"
#include "roomy.h"

namespace app_answer {

// The same words api.respond sends, in one piece of their own size. Where no memory has room there is no answer: the
// app sends that message once more (page_delivery.py), where an abort would restart the screen.
inline void send(uint32_t call_id, JsonObject root) {
  const size_t size = measureJson(root);
  auto *text = static_cast<char *>(roomy::allocate(size + 1));
  if (!text) {
    ESP_LOGW("app_answer", "No room for an answer of %u bytes", static_cast<unsigned>(size));
    return;
  }
  serializeJson(root, text, size + 1);
  esphome::api::global_api_server->send_action_response(call_id, true, esphome::StringRef(),
                                                        reinterpret_cast<const uint8_t *>(text), size);
  roomy::release(text);
}

}  // namespace app_answer
