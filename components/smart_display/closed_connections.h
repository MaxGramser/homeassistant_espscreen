// Connections the screen has closed and the other side never answers.
//
// A connection that is closed with words still on their way stays with the network stack until they are answered or its
// retries are up (lwIP: twelve, some minutes), and it holds them inside the chip all that time. The API gives a silent
// client up after two and a half minutes, and that client comes back with a new connection: on a bad link the old ones
// pile up. Measured on a Guition 4848S040 (2026-12-29): six of them held 5760 bytes each and took 85 KB of free
// internal RAM to 43 KB, 27 KB at the lowest. An ESP32-S3 with a full layout has under 40 KB to start with.
//
// So a connection that nothing here uses any more and whose last words found no answer for GRACE_MS is dropped (a
// reset, should the other side ever look). lwIP gives the step after this one, where only the other side's goodbye is
// missing, the same 20 seconds (CONFIG_LWIP_TCP_FIN_WAIT_TIMEOUT). A connection in use is never touched, however slow,
// and each word the other side still takes starts the 20 seconds anew.
// Its test: tests/test_closed_connections.cpp.
#pragma once
#include <cstddef>
#include <cstdint>

namespace closed_connections {

constexpr uint32_t GRACE_MS = 20000;
constexpr uint32_t EVERY_MS = 1000;  // how often the main loop looks
constexpr size_t MOST = 16;          // CONFIG_LWIP_MAX_ACTIVE_TCP

// One connection as the stack knows it: no two at once are the same.
struct Name {
  uint32_t address;
  uint16_t port, own_port;
  bool operator==(const Name &o) const { return address == o.address && port == o.port && own_port == o.own_port; }
};

// Since when each closed connection waits for its answer. A look is begin(), waited() for each one there is, end().
class Waiting {
 public:
  void begin() {
    for (auto &w : list_) w.seen = false;
  }
  // True once this one has waited GRACE_MS since the last answer; `answered` is how far the other side has got. One
  // that finds no room here is looked at again when another has gone.
  bool waited(const Name &name, uint32_t answered, uint32_t now) {
    Entry *room = nullptr;
    for (auto &w : list_) {
      if (w.used && w.name == name) {
        w.seen = true;
        if (w.answered != answered) {
          w.answered = answered;
          w.since = now;
        }
        return now - w.since >= GRACE_MS;
      }
      if (!w.used && room == nullptr) room = &w;
    }
    if (room != nullptr) *room = Entry{name, answered, now, true, true};
    return false;
  }
  // What is no longer there is forgotten, so the same name later starts anew.
  void end() {
    for (auto &w : list_) w.used = w.used && w.seen;
  }

 private:
  struct Entry {
    Name name{};
    uint32_t answered = 0, since = 0;
    bool used = false, seen = false;
  };
  Entry list_[MOST];
};

// Every turn of the main loop.
void tick(uint32_t now);

}  // namespace closed_connections
