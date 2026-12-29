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
// The whole card (vacuum_view.cpp), on a board without the module's card.
void render_vacuum_detail(const CardPage &page);
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
