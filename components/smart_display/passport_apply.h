#pragma once
// passport.cpp's call for the generated setup(), apart from passport.h because it names ESPHome's components, which
// only a prebuilt firmware is sure to have (ESPHome includes every header of a component in every build).
#ifdef USE_PASSPORT
#include "esphome/components/api/api_server.h"
#include "esphome/components/esphome/ota/ota_esphome.h"
#include "esphome/components/wifi/wifi_component.h"
#include "passport.h"

namespace passport {
void apply(esphome::wifi::WiFiComponent *wifi, esphome::api::APIServer *api, esphome::ESPHomeOTAComponent *ota);
}
#endif
