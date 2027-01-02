#pragma once
// Cable or Wi-Fi, for a board that has both (docs/ETHERNET.md). The cable first whenever it works, Wi-Fi the moment it
// does not, and back again, all without a setting.
//
// ESPHome can carry both and sends new traffic over the cable while that has a link and an address. That leaves three
// things to us. A cable with a link and an address can still lead nowhere: a switch without its router, or a network
// Home Assistant is not on. Home Assistant calls the screen, so as long as both are up it may stay on the Wi-Fi
// address. And ESPHome's Wi-Fi opens its hotspot and restarts the screen when it finds no network, cable or not. So a
// screen uses one of the two at a time: on the cable its Wi-Fi is off.
//
//   wifi    no cable; the cable is listened to
//   cable   the cable carries the screen and Wi-Fi is off
//   away    the cable is in and leads nowhere, so it is off and Wi-Fi carries the screen
//   trying  Wi-Fi carries the screen and the cable is looked at again
//
// The rules alone, free of ESPHome; network_way.cpp gives them eyes and hands. Its test: tests/test_network_way.cpp.
#include <algorithm>
#include <cstdint>

namespace network_way {

constexpr uint32_t SECOND = 1000, MINUTE = 60 * SECOND, HOUR = 60 * MINUTE;
constexpr uint32_t PATIENCE_MS = 90 * SECOND;  // a cable Home Assistant never came over, before Wi-Fi is tried
constexpr uint32_t PATIENCE_MAX_MS = 30 * MINUTE;
constexpr uint32_t NO_BETTER_MS = 2 * MINUTE;  // Wi-Fi without Home Assistant either: the cable was not to blame
constexpr uint32_t TRY_MS = 20 * SECOND;       // a cable looked at again gets this long for its link and address
constexpr uint32_t SILENT_AGAIN_MS = MINUTE, SILENT_MAX_MS = 10 * MINUTE;         // looking costs nothing: Wi-Fi stays
constexpr uint32_t STRANGER_AGAIN_MS = 10 * MINUTE, STRANGER_MAX_MS = 12 * HOUR;  // looking costs PATIENCE_MS

enum class Way : uint8_t { wifi, cable, away, trying };
// Why it went where it is, for the log and the glass.
enum class Why : uint8_t {
  start,
  plugged,    // the cable has a link and an address
  unplugged,  // it lost them
  silent,     // its router no longer answers
  stranger,   // Home Assistant does not come over it
  no_better,  // nor over Wi-Fi, so the cable again
  again,      // it works again
};

class Choice {
 public:
  Way way() const { return way_; }
  Why why() const { return why_; }
  uint32_t since() const { return since_; }
  bool wifi_on() const { return way_ != Way::cable; }
  bool cable_on() const { return way_ != Way::away; }
  // Whether the router should be asked over the cable before it carries the screen again.
  bool wants_answer() const { return way_ == Way::trying && blame_ == Why::silent; }
  // Whether to look now, `spent` after the last time: once a second, and at once when a cable comes. Whoever is connected
  // at that moment came over Wi-Fi and is told to call again. A second later Home Assistant may have come over the cable,
  // and hung up on it keeps away for five seconds (half of the restarts of a Guition 7, 2027-01-02).
  bool due(uint32_t spent, bool cable) const {
    return spent >= SECOND || (cable && (way_ == Way::wifi || (way_ == Way::trying && blame_ == Why::stranger)));
  }

  // When due() says so. `cable`: it has a link and an address. `home`: Home Assistant or Tessera is connected.
  void tick(uint32_t now, bool cable, bool home) {
    const uint32_t spent = now - since_;
    switch (way_) {
      case Way::wifi:
        if (cable) go(now, Way::cable, Why::plugged);
        return;
      case Way::cable:
        if (!cable) {
          forgive();
          return go(now, Way::wifi, Why::unplugged);
        }
        if (home) {
          came_ = true;
          forgive();
        } else if (!came_ && spent >= patience_) {
          leave(now, Why::stranger, STRANGER_AGAIN_MS, STRANGER_MAX_MS);
        }
        return;
      case Way::away:
        if (home) came_ = true;
        if (blame_ == Why::stranger && !came_ && spent >= NO_BETTER_MS) {
          patience_ = std::min(patience_ * 2, PATIENCE_MAX_MS);
          again_ = 0;
          return go(now, Way::trying, Why::no_better);  // the cable needs a moment for its link and address
        }
        if (spent >= again_) go(now, Way::trying, Why::again);
        return;
      case Way::trying:
        if (cable && blame_ == Why::stranger) return go(now, Way::cable, why_);
        if (spent < TRY_MS) return;
        // No link or no address any more: nothing is known against the next cable, so it is listened to as ever.
        if (!cable) {
          forgive();
          return go(now, Way::wifi, Why::unplugged);
        }
        return leave(now, Why::silent, SILENT_AGAIN_MS, SILENT_MAX_MS);
    }
  }
  // The cable's router stopped answering (link_guard.h).
  void silent(uint32_t now) {
    if (way_ == Way::cable) leave(now, Why::silent, SILENT_AGAIN_MS, SILENT_MAX_MS);
  }
  // What the router said over the cable that is looked at again.
  void answered(uint32_t now, bool good) {
    if (!wants_answer()) return;
    if (good) go(now, Way::cable, Why::again);
    else leave(now, Why::silent, SILENT_AGAIN_MS, SILENT_MAX_MS);
  }

 private:
  void go(uint32_t now, Way way, Why why) {
    way_ = way;
    why_ = why;
    since_ = now;
    came_ = false;
  }
  // Every time in a row it is left for the same reason, it is looked at half as soon.
  void leave(uint32_t now, Why why, uint32_t first, uint32_t most) {
    again_ = blame_ == why && again_ ? std::min(again_ * 2, most) : first;
    blame_ = why;
    go(now, Way::away, why);
  }
  void forgive() {
    blame_ = Why::start;
    again_ = 0;
    patience_ = PATIENCE_MS;
  }

  Way way_ = Way::wifi;
  Why why_ = Why::start, blame_ = Why::start;
  bool came_ = false;  // Home Assistant came since it went this way
  uint32_t since_ = 0, again_ = 0, patience_ = PATIENCE_MS;
};

// What the glass says of the cable (wifi_status.h, the settings page).
struct Cable {
  bool carries = false;  // it carries the screen now
  uint16_t mbit = 0;
  bool full = false;  // full duplex
};

// Every turn of the main loop.
void tick(uint32_t now);
const Choice &choice();
Cable cable();
// A BOOT key on the pin the port needs too (packages/features/ethernet-key.yaml): whether it is pressed, never while a
// cable is in.
bool key_pressed(int pin);

}  // namespace network_way
