#pragma once
// A press someone chose for a tile, a button's or any other's (docs/BUTTON.md): what the app's words for a tap or a
// hold mean on this screen.
//
// The app sends each press as a few parts joined by "+": "e" tells the app, which runs the Home Assistant action it
// keeps for the tile (esphome.screen_button); "p<n>" goes to page n, counted from one; "back", "home", "standby" and
// "settings" are the screen's own (standby shows the screensaver where one is set); "card" opens the tile's own card,
// "toggle" switches its entity as its own On / off tap does, and "none" does nothing, all three on a tile of an entity.
// "e+p3" runs a scene and then shows page 3. What this firmware does not know is left out, so a newer app's part does
// nothing here instead of refusing the tile. Free of LVGL and of the model: tests/test_button_press.cpp.
#include <cstdint>
#include <string>

namespace button_press {
enum Local : uint8_t { NONE = 0, BACK, HOME, STANDBY, SETTINGS, CARD, TOGGLE, NOTHING };

struct Parsed {
  bool event = false;
  uint8_t page = 0;
  uint8_t local = NONE;
};

inline uint8_t local_of(const std::string &word) {
  if (word == "back") return BACK;
  if (word == "home") return HOME;
  if (word == "standby") return STANDBY;
  if (word == "settings") return SETTINGS;
  if (word == "card") return CARD;
  if (word == "toggle") return TOGGLE;
  if (word == "none") return NOTHING;
  return NONE;
}

// `pages`: how many pages this screen holds; a page past it is left out.
inline Parsed parse(const std::string &text, unsigned pages) {
  Parsed out;
  size_t start = 0;
  while (start <= text.size()) {
    size_t end = text.find('+', start);
    if (end == std::string::npos) end = text.size();
    const std::string part = text.substr(start, end - start);
    if (part == "e") out.event = true;
    else if (part.size() >= 2 && part.size() <= 3 && part[0] == 'p' && part[1] >= '1' && part[1] <= '9' &&
             (part.size() == 2 || (part[2] >= '0' && part[2] <= '9'))) {
      const unsigned n =
          part.size() == 2 ? unsigned(part[1] - '0') : unsigned(part[1] - '0') * 10 + unsigned(part[2] - '0');
      if (n <= pages) out.page = uint8_t(n);
    } else if (uint8_t l = local_of(part)) out.local = l;
    start = end + 1;
  }
  return out;
}

// A tap that asks first acts on a second tap within this time; after it the tile asks again.
constexpr uint32_t ASK_MS = 4000;
inline bool armed(uint32_t armed_at, uint32_t now) { return armed_at && now - armed_at < ASK_MS; }
}  // namespace button_press
