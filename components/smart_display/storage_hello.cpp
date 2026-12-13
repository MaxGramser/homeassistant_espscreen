// The hello's record of the SD card (storage_hello.h), in a file of its own so main.cpp stays free of its texts.
// Its test: tests/test_storage_link.py checks the record; the app reads it in storage.py (card_of).
#include "storage_hello.h"
#if defined(USE_SD_CARD) && defined(SCREEN_PICTURES)
#include <cstring>

namespace storage_link {
void hello(JsonObject root) {
  Record card;
  if (!record(card)) return;
  root["features"].as<JsonArray>().add("storage");
  root["features"].as<JsonArray>().add("saver_card");  // the screensaver shows the card's album (card_album.h)
  auto out = root["storage"].to<JsonObject>();
  out["state"] = card.state;
  out["n"] = card.n;
  if (std::strcmp(card.state, "ready") != 0) return;
  out["fs"] = card.exfat ? "exfat" : "fat";
  out["mb"] = card.mb;
  out["free_mb"] = card.free_mb;
}
}  // namespace storage_link
#endif
