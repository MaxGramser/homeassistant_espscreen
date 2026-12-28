#pragma once
// The SD card in this screen, managed from the app (docs/STORAGE.md). The app knocks with a link (the op "storage",
// page_receiver.cpp), and a task of its own fetches jobs there, does them on the card and posts the answers, until
// there are none. One job and one connection at a time.
//
// What it knows: the jobs and their rules (storage_wire.h), the network (http_get.h) and the few things one can do with
// a card (storage_volume.h). What it does not: FatFs, pins, the memory of the chip (components/sd_card), what a photo
// is, and who asked. No file's name ever goes to Home Assistant: the hello, the ping and the event carry numbers.
//
// Memory, for the smallest board with a slot: one buffer of 8 KB and the task's stack, both in PSRAM and only while
// there are jobs. A file and a list are sent on as they are read.
//
// Built only where the board's files name a slot and the screen downloads pictures (USE_SD_CARD, SCREEN_PICTURES);
// everywhere else these calls are empty and nothing is added.
// Proof: tests/test_storage_wire.cpp (the rules) and tests/test_storage_link.py (this file against the app's service).
#include <cstdint>
#include <functional>
#include <string>

#if defined(USE_ESP32) || __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif

namespace storage_link {

#if defined(USE_SD_CARD) && defined(SCREEN_PICTURES)
// The app has something to ask at `url`, or someone has the Storage tab open. False when it is no link, or there is no
// slot.
bool knock(const std::string &url);
// The main loop, every 50 ms: the next round of jobs, when the slot is looked at, and what to say of a card that
// changed.
void tick();
// A card came or went (its state as the hello says it, and the count of changes): bound at boot to the event
// esphome.screen_storage (packages/core.yaml).
inline std::function<void(const char *state, uint32_t n)> report;
// What the hello and the ping say (storage_hello.cpp): false on a screen whose slot cannot be managed.
struct Record {
  const char *state = "";  // empty, starting, ready or unreadable
  bool exfat = false;
  uint32_t mb = 0, free_mb = 0, n = 0;
};

bool record(Record &out);
#else
inline bool knock(const std::string &) { return false; }
inline void tick() {}
#endif

}  // namespace storage_link
