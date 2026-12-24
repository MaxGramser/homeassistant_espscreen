// The keys of the open card: what each does, and when it may.
//
// A key says what it does by naming the function, as a component is given its handler, so a click on the name in an
// editor goes there:
//
//   card_key({.at = l.plus, .icon = glyph::PLUS, .font = icons}, {climate_step, +1, When::SERIES});
//
// The function gets the card's tile and the key's own number. What it needs to be sure of is asked before it is called
// (`When`): that Home Assistant is there, that the last command has landed, that the finger meant it.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: how a key looks (kit.h) and what the cards show.
// What proves it: web/wasm/test_runtime.mjs (every key of every card tapped), tools/compare_glass.py (what each sends).
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
using CardTap = void (*)(Tile &t, int arg);

// When a tap counts. The touch guard drops the bounce of a finger in every case (screen_input::TouchGuard).
enum class When : uint8_t {
  LOCAL,    // it changes only what the screen shows: a digit of a code, the end of a range, another period
  SERIES,   // every clean tap counts, also while the last is on its way: - and +, the arrows of a remote
  VIEW,     // it opens a view of the card or a page over it, also while a command is on its way or the entity is away
  DIRECT,   // also while a command is on its way: it sends what can't wait for the last
  WISH,     // its change shows at once (docs/OPTIMISTIC.md), so taps that follow fast fold into one action
  COMMAND,  // one at a time: nothing goes out while Home Assistant has the last
};

struct Does {
  CardTap tap;
  int arg = 0;
  When when = When::COMMAND;
  bool waits = true;         // faded while the card waits for Home Assistant
  CardTap repeat = nullptr;  // held, the key goes on with this
};

struct CardKey {
  lv_obj_t *obj;
  Does does;
};

// Of the card that is open; show_detail empties it before it builds one.
SD_GLOBAL std::vector<CardKey> card_keys;

inline bool card_key_may(const Does &does, const Tile &t) {
  const uint32_t now = esphome::millis();
  if (does.when != When::LOCAL && !fresh()) return false;
  if (does.when != When::LOCAL && does.when != When::VIEW && !t.available()) return false;
  if ((does.when == When::WISH || does.when == When::COMMAND) && t.waiting(now)) return false;
  // The guard knows a key by what it does, so a key that was drawn anew under the finger is still the same one.
  const auto what = reinterpret_cast<uintptr_t>(does.tap) * 31 + static_cast<unsigned>(does.arg);
  const int touch = 1 << 28 | static_cast<int>(what & 0x0FFFFFFF);
  const std::string name = "card key " + t.entity;
  return does.when == When::VIEW || does.when == When::DIRECT || does.when == When::COMMAND
             ? allowed(now, touch, name)
             : allowed_wish(now, touch, name);
}

inline void card_key_event(lv_event_t *e) {
  const size_t i = reinterpret_cast<uintptr_t>(lv_event_get_user_data(e));
  if (i >= card_keys.size()) return;
  const Does does = card_keys[i].does;  // a copy: what it does may build the card again
  if (Tile *t = detail_tile(); t && card_key_may(does, *t)) does.tap(*t, does.arg);
}

// The same key held: it goes on without the guard, which counts a finger once; `repeat` keeps its own pace.
inline void card_key_repeat(lv_event_t *e) {
  const size_t i = reinterpret_cast<uintptr_t>(lv_event_get_user_data(e));
  if (i >= card_keys.size()) return;
  const Does does = card_keys[i].does;
  if (Tile *t = detail_tile(); t && fresh() && t->available()) does.repeat(*t, does.arg);
}

// Makes any part of the card a key. One that is disabled from the start stays so until its card says otherwise.
inline lv_obj_t *answers(lv_obj_t *obj, Does does) {
  does.waits = does.waits && !lv_obj_has_state(obj, LV_STATE_DISABLED);
  lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
  auto *user = reinterpret_cast<void *>(card_keys.size());
  if (does.repeat) kit::repeats(obj, card_key_event, user, card_key_repeat);
  else kit::taps(obj, card_key_event, user);
  card_keys.push_back({obj, does});
  return obj;
}

// A key of the card, or of a part of it.
inline lv_obj_t *card_key(lv_obj_t *parent, kit::Key look, const Does &does) {
  look.faded = LV_OPA_50;
  if (look.words && !look.font) look.font = detail_font;
  return answers(kit::key(parent, look), does);
}

inline lv_obj_t *card_key(const kit::Key &look, const Does &does) { return card_key(detail_root, look, does); }

// A row of a list: it answers as a key and keeps its size under a finger, as the rows above and under it do.
inline lv_obj_t *card_row(lv_obj_t *parent, kit::Key look, const Does &does) {
  look.row = true;
  return card_key(parent, look, does);
}

// A row of choices, one chosen: choice `i` answers with `first` + i.
inline std::vector<lv_obj_t *> card_segments(const kit::Segments &look, Does does) {
  const auto made = kit::segments(detail_root, look);
  for (auto *segment : made) {
    answers(segment, does);
    ++does.arg;
  }
  return made;
}

// A part that is no key and waits with them: a slider, a switch.
inline lv_obj_t *waits(lv_obj_t *obj) {
  card_keys.push_back({obj, {nullptr}});
  return obj;
}

inline void card_keys_wait(bool wait) {
  for (const auto &key : card_keys) {
    if (!key.does.waits) continue;
    if (wait) lv_obj_add_state(key.obj, LV_STATE_DISABLED);
    else lv_obj_remove_state(key.obj, LV_STATE_DISABLED);
  }
}

// A key in the last row of a card that fills the glass also takes the strip between it and the glass's bottom edge:
// a finger aimed at a key that low lands on that strip as often as on the key (a 10.1 inch read taps on the history
// card's week as 787-794 of 800, below the key's touch area that ended at 786). An invisible catcher from the key's
// foot to `bottom` gives that strip to the key: it presses the key, so the key shows the press, and its tap is the
// key's, through the same guard.
inline void reach_down(lv_obj_t *key, int bottom) {
  const auto known = std::find_if(card_keys.begin(), card_keys.end(), [key](const CardKey &k) { return k.obj == key; });
  if (known == card_keys.end()) return;
  lv_obj_update_layout(key);
  lv_area_t a, root;
  lv_obj_get_coords(key, &a);
  lv_obj_get_coords(detail_root, &root);
  const int top = a.y2 + 1 - root.y1;
  if (bottom <= top) return;
  auto *catcher = kit::room(detail_root, {a.x1 - root.x1, top, a.x2 - a.x1 + 1, bottom - top});
  lv_obj_add_flag(catcher, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_user_data(catcher, key);
  lv_obj_add_event_cb(
      catcher,
      [](lv_event_t *e) {
        auto *k = static_cast<lv_obj_t *>(lv_obj_get_user_data(lv_event_get_current_target_obj(e)));
        switch (lv_event_get_code(e)) {
          case LV_EVENT_PRESSED: lv_obj_add_state(k, LV_STATE_PRESSED); break;
          case LV_EVENT_RELEASED:
          case LV_EVENT_PRESS_LOST: lv_obj_remove_state(k, LV_STATE_PRESSED); break;
          case LV_EVENT_CLICKED: card_key_event(e); break;
          default: break;
        }
      },
      LV_EVENT_ALL, reinterpret_cast<void *>(static_cast<uintptr_t>(known - card_keys.begin())));
}

// ---- What a key's number says where one is not enough ----
// Choice `i` of the row `kind` (a robot's suction, a thermostat's fan).
constexpr int choice_of(char kind, int i) { return kind << 8 | i; }
constexpr char row_of(int arg) { return static_cast<char>(arg >> 8); }
constexpr unsigned place_of(int arg) { return arg & 0xFF; }

// ---- Keys that more than one card has ----
// On or off, as a tap on the tile does.
inline void power_tap(Tile &t, int) { toggle_wish(t); }
// Lit while it is on. Of a light, a fan, a remote, an automation and a thermostat.
inline kit::Tone power_tone(bool on) {
  return on ? kit::Tone{theme::KEY_ON, theme::KEY_PRESSED, theme::KEY_ON_ICON}
            : kit::Tone{theme::KEY, theme::KEY_PRESSED, theme::ICON_OFF};
}

inline void power_key_paint(lv_obj_t *key, const Tile &t, const CardPart &) {
  kit::wear(key, power_tone(t.state == "on"));
}

inline lv_obj_t *power_key(const Tile &t, const Rect &at, const lv_font_t *icons) {
  return card_bind(
      card_key({.at = at, .icon = tile_controls::glyph::POWER, .font = icons, .tone = power_tone(t.state == "on")},
               {power_tap, 0, When::WISH}),
      t, power_key_paint);
}

// In the top bar, across from the back key.
inline lv_obj_t *power_key(const Tile &t) {
  return power_key(t, bar_key(), mini_icon_font ? mini_icon_font : detail_font);
}

// A group's own page over the card: of its covers, or of its lamps.
inline void group_tap(Tile &t, int) { group_page::open(t.entity); }
inline void group_key(const char *icon, int place) {
  card_key({.at = bar_key(place), .icon = icon, .font = mini_icon_font ? mini_icon_font : detail_font},
           {group_tap, 0, When::LOCAL});
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
