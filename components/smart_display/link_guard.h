// A Wi-Fi link that is joined and carries nothing.
//
// Seen on a Guition 4848S040 (2026-12-29): ESPHome said "connected" and small messages still came through, but every
// larger one was lost. Home Assistant connected again and again and never got the list of entities, for 18 minutes,
// until the screen was restarted. Nothing looked at it: ESPHome joins again only once the network says goodbye, and it
// looks for a better access point three times in the first quarter of an hour, then never again.
//
// So the screen looks itself, and only when there is a reason: a connection sent its words again and again without an
// answer. Then it sends the router a few pings as large as a full message. A router that answers clears the link: it
// was that one client. When none or one of them comes back, twice in a row, the screen joins its network anew, and
// after some of those in vain it restarts, once. A router that never answered such a ping since the start says nothing
// about the link, and then the screen does nothing; that also keeps a restart from following a restart.
// Its test: tests/test_link_guard.cpp.
#pragma once
#include <cstdint>

namespace link_guard {

constexpr uint32_t EVERY_MS = 1000;         // how often the main loop looks
constexpr uint32_t SETTLE_MS = 20000;       // after joining, before the first check
constexpr uint32_t AGAIN_MS = 10000;        // from a bad check to the next
constexpr uint32_t REST_MS = 20000;         // from a good check to the next one
constexpr uint32_t UNKNOWN_MS = 2 * 60000;  // from one check to the next, for a router that never answered
constexpr uint8_t PINGS = 5, FEW = 1;       // FEW of PINGS answered, or none, is a bad check
constexpr uint8_t BAD_CHECKS = 2;           // in a row, before anything is done
constexpr uint8_t REJOINS = 3;              // in vain, before the restart
constexpr uint8_t RESENDS = 3;              // a connection that sent its words this often again gives a reason

enum class Do : uint8_t { nothing, check, rejoin, restart };

class Guard {
 public:
  // Once a second. `stuck`: some connection's words find no answer.
  Do tick(uint32_t now, bool joined, bool stuck) {
    if (!joined) {
      joined_ = checking_ = false;
      bad_ = 0;
      return Do::nothing;
    }
    if (!joined_) {
      joined_ = true;
      next_ = now + SETTLE_MS;
    }
    if (checking_ || static_cast<int32_t>(now - next_) < 0) return Do::nothing;
    if (bad_ >= BAD_CHECKS) {
      bad_ = 0;
      if (rejoins_ >= REJOINS) return Do::restart;
      rejoins_++;
      next_ = now + SETTLE_MS;
      return Do::rejoin;
    }
    // The first check learns whether the router answers at all; a doubt stays until a good check.
    if (known_ && !stuck && bad_ == 0 && rejoins_ == 0) return Do::nothing;
    checking_ = true;
    return Do::check;
  }
  // How many of PINGS came back. One that was asked for before the network went says nothing any more.
  void answered(uint32_t now, uint8_t count) {
    if (!checking_) return;
    checking_ = false;
    if (count > FEW) {
      known_ = true;
      bad_ = rejoins_ = 0;
      next_ = now + REST_MS;
    } else if (known_) {
      bad_++;
      next_ = now + (bad_ >= BAD_CHECKS ? 0 : AGAIN_MS);
    } else {
      next_ = now + UNKNOWN_MS;
    }
  }
  // The check could not be made (no memory for it): nothing is known, so later again.
  void failed(uint32_t now) {
    checking_ = false;
    next_ = now + AGAIN_MS;
  }
  uint8_t rejoins() const { return rejoins_; }

 private:
  bool joined_ = false, checking_ = false, known_ = false;
  uint8_t bad_ = 0, rejoins_ = 0;
  uint32_t next_ = 0;
};

// Every turn of the main loop.
void tick(uint32_t now);

// The same question over the cable of a board that has one, once a second (network_way.cpp). `carries`: the screen is
// on the cable; `home`: Home Assistant is connected, so there is no reason to ask; `ask`: the cable is looked at again
// and its router has to answer before it carries the screen. A silent cable makes way for Wi-Fi, so nothing is joined
// anew and nothing restarts.
enum class Said : uint8_t { nothing, silent, good, bad };
Said cable(uint32_t now, bool carries, bool home, bool ask);

}  // namespace link_guard
