#pragma once
// The SD card in the hello and in the answer to a ping (docs/STORAGE.md, "What the screen says"): the record `storage`
// and the feature of that name. Apart from storage_link.h, as hw_hello.h is from hw.h, so that the link runs on a PC
// without ESPHome's JSON.
#include "esphome/components/json/json_util.h"
#include "storage_link.h"

namespace storage_link {
#if defined(USE_SD_CARD) && defined(SCREEN_PICTURES)
void hello(JsonObject root);
#else
inline void hello(JsonObject) {}
#endif
}  // namespace storage_link
