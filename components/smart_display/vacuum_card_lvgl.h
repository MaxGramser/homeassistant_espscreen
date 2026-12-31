// The vacuum card every board has (the module's card with the map is module_vacuum_card).
//
// What the rest of the tile renderer sees of it; it is drawn in vacuum_view.cpp, a unit of its own. It belongs to
// runtime_tiles.h's translation unit: it is included there in its place and uses what stands before it there (the
// model, the widgets, the cards' shared helpers). ESPHome also includes every header of a component on its own
// (esphome.h): there this file is empty, which is what RUNTIME_TILES_PARTS is for. What it knows nothing of: the rules
// themselves, which are plain C++ without LVGL in vacuum_model.h. What proves it: tests/test_vacuum_model.cpp,
// tests/test_vacuum_card.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// The state colour (`accent`: a dot, the robot's light bar), and the halo under the robot (`tint`).
struct VacuumLook {
  uint32_t accent, tint;
};

VacuumLook vacuum_look(const std::string &state);
// A robot seen from above on a halo, its light bar in the state colour.
void vacuum_robot(lv_obj_t *parent, int x, int y, int size, const VacuumLook &look);
// A battery like a phone's, filled to `level`.
void vacuum_battery(lv_obj_t *parent, int x, int y, int w, int h, float level);
// Battery meter, level and a bolt while charging, in one row from `x`; returns its width. Without a parent it only
// measures.
int vacuum_power(lv_obj_t *parent, const Tile &t, int x, int y, const lv_font_t *font, bool large);

// The robot's keys: the first in blue, the others beside it. `arg`: the action, by its place in VACUUM_ACTIONS.
enum VacuumAction : int { VACUUM_START, VACUUM_PAUSE, VACUUM_DOCK, VACUUM_LOCATE };
void vacuum_tap(Tile &t, int what);
// A row of choices (the mode, the suction, the water), showing the value just tapped while Home Assistant has not
// answered.
void vacuum_segments(const Tile &t, const Choice &row, const Rect &at, const lv_font_t *font,
                     kit::Colour track = theme::TRACK, kit::Colour line = kit::NONE);

// What the card's state line says: Home Assistant's word, or on a still glass the wait.
std::string vacuum_badge_text(const Tile &t);
// Its line on the open card, or null.
inline lv_obj_t *vacuum_badge = nullptr;
void vacuum_badge_tick(Tile &t);
// What a robot asks of its people (Extra::notices, docs/VACUUM.md): the badge on its tile's icon, the words in its
// line, and the list a key in its card's bar opens (vacuum_view.cpp). Every board has them.
namespace vacuum_notices {
inline bool open = false;  // the card of a board without the module shows the list
constexpr const char *ALERT = "\U000F0028";
// The notice a tile and a card say, none while the robot cannot be reached.
inline const Extra::Notice *shown(const Tile &t) {
  return t.domain() == Domain::VACUUM && t.available() ? t.extra().notice() : nullptr;
}

// The same where its words say it too (Extra::notice_said).
inline const Extra::Notice *said(const Tile &t) { return t.extra().notice_said(t.state) ? shown(t) : nullptr; }
uint32_t ink(int level);           // its words and signs on a card
kit::Tone tone(int level);         // a key or a disc of it
std::string words(const Tile &t);  // the first, and how many more
int badge_size();                  // on a tile
void badge(lv_layer_t *layer, int right, int top, int d, int level, uint32_t ground);
void disc_badge(lv_layer_t *layer, int cx, int cy, int disc, int level, uint32_t ground);
void draw_tile(lv_event_t *e);
void list(const Tile &t, int x, int y, int w, int h);
void tick();    // a row that asked for a second tap says again what is due
void forget();  // the card is taken down
// What of them a card is laid out by (card_shape).
template <class Hash>
inline void shape(const Tile &t, Hash &f) {
  if (!t.extra().notices) return;
  for (auto &n : t.extra().notices->rows) {
    f.write(static_cast<uint8_t>(n.level));
    for (const auto *text : {&n.title, &n.note, &n.act}) f.add(*text);
  }
}
}  // namespace vacuum_notices
// The whole card (vacuum_view.cpp), on a board without the module's card.
void render_vacuum_detail(const CardPage &page);
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
