// The faces the screen writes with, one name for each step. packages/core.yaml binds them at boot; the sizes are the
// look's (docs/RESPONSIVE.md).
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: who writes with them.
// What proves it: tests/test_layout.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
inline const lv_font_t *watch_font = nullptr;
inline const lv_font_t *mini_icon_font = nullptr;
// The large icons (firmware 0.2.62+): the domains' own, and every icon on a board with more than 4 MB of flash. Ask
// large_icon_face (icon_centre_lvgl.h) for it, which knows whether it has the icon.
inline const lv_font_t *big_icon_font = nullptr;
inline const lv_font_t *watch_value_font = nullptr, *watch_icon_font = nullptr;
// The title of a player's cover tile grown large (media_large.h), on a board whose glass has room for one
// (packages/features/large-title.yaml); elsewhere the large value's face.
inline const lv_font_t *large_title_font = nullptr;
// The thermostat card's setpoint on the same boards, half as large again (packages/features/large-title.yaml);
// elsewhere the setpoint digits themselves.
inline const lv_font_t *large_setpoint_font = nullptr;
// Big digits for the clock card; the board profile sets it with the local time source.
inline const lv_font_t *clock_font = nullptr;
// The climate card's setpoint, big enough to read across the room (FONT_SETPOINT_SIZE in the board file).
inline const lv_font_t *setpoint_font = nullptr;
// The bedside clock's own digit step (firmware 0.8.0+), where the board has one (FONT_BEDSIDE_SIZE,
// looks/shared/digits.yaml).
inline const lv_font_t *bedside_font = nullptr;
// The clock tile's own step (module clock_tiles, FONT_TILE_SIZE, looks/shared/digits.yaml): the time a clock card of
// two cells takes; an 8 px place holder on a board with 4 MB of flash.
inline const lv_font_t *tile_font = nullptr;
// The display step (firmware 0.17.0+, packages/looks/shared/digits.yaml): digits as large as half a page's width.
inline const lv_font_t *display_font = nullptr;
// Text in the -/+ pill and the run key of direct controls; the board profile sets it.
inline const lv_font_t *control_font = nullptr;
// A tile's name (the `label` font): the plugin API's Font::TITLE (plugin_host.cpp).
inline const lv_font_t *label_font = nullptr;
// The smallest regular text (sublabel): axis labels and the legend of the history card.
inline const lv_font_t *small_font = nullptr;
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
