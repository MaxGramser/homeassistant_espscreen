// The card that is open: its objects, the tile it is of, and the numbers its keys are known by.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what a card shows (detail_show_lvgl.h).
// What proves it: web/wasm/test_card_parts.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
using ui::Rect;
// Small shared native-LVGL detail cards. No images, canvas buffers or free scrolling.
inline lv_obj_t *detail_root = nullptr, *detail_backdrop = nullptr;
inline bool detail_shown() { return detail_root && !lv_obj_has_flag(detail_root, LV_OBJ_FLAG_HIDDEN); }
// What every card has: its name in the top bar and the line that says its state. A card built again starts without.
struct OpenedCard {
  lv_obj_t *heading = nullptr;
  lv_obj_t *status = nullptr;  // the state, wherever it stands; nullptr where the card draws it itself
  lv_obj_t *bar_state =
      nullptr;  // the line under the name in the bar's capsule (detail_bar::state_line), where both fit it
  bool status_brief = false;  // the line has room for the short form of the state
  bool placed = false;        // the card put its parts where they belong: it is not centred (overlay_card::centre)
};

inline OpenedCard opened;
// A place in the open card, in the screen's coordinates: what a finger's point may be compared with.
// Everything a card draws is placed in detail_root's room, which overlay_card::frame puts in the middle
// of the glass, so the two only agree on a board whose cards fill their screen.
inline int detail_screen_x(int in_card) {
  if (!detail_root) return in_card;
  lv_area_t a;
  lv_obj_get_content_coords(detail_root, &a);
  return int(a.x1) + in_card;
}

// The place of the `i`-th key from the right in an open card's top bar (detail_bar), in the card's own coordinates: the
// one way a card puts a key there, so the name and its state make room for it (detail_bar::make_room).
inline Rect bar_key(int i = 0) {
  detail_bar::make_room(detail_root, opened.heading, opened.bar_state, i + 1);
  return detail_bar::right_slot(detail_root, i);
}

// A row with more choices than its segments hold (tile_controls::ClimateRow::listed) is one key, which opens its
// choices as a list.
// climate_list is the kind of the row whose list is open ('f', 's', 'm'), 0 while the card shows itself; Back and a
// choice return to the card, and another card opens on itself.
inline constexpr int CLIMATE_LIST_OPEN = 222, CLIMATE_LIST_FIRST = 1000;
inline char climate_list = 0;
// The page a thermostat's card shows where it has two (climate_card::paged_layout): 0 when a card opens.
inline int climate_page = 0;
inline void climate_paint_ends(const Tile &t);
// The page of a list of choices that shows (render_choice_list); -1 when a card or a thermostat's list opens, for the
// page of the choice it is on.
inline int select_page = -1;
inline const lv_font_t *tile_icon_font();
inline unsigned detail_index = 0;
// A sensor that is no tile of its own, on the card a tap opened (firmware 0.47.0+): an energy card's circle opens its
// sensor's history, as a node of Home Assistant's own live view opens its more-info. Its index lies past every tile, so
// what works on a tile's card (its keys, its tile) finds nothing to do; what reads the open card asks detail_tile().
inline constexpr unsigned SENSOR_DETAIL = 0xFFFFu;
SD_GLOBAL Tile detail_sensor;
inline Tile *detail_tile() {
  return detail_index < model.count      ? &model.tiles[detail_index]
         : detail_index == SENSOR_DETAIL ? &detail_sensor
                                         : nullptr;
}

// The open card painted for the tile as it is now; false when it must be built again (another shape, or none).
inline bool card_repaint(const Tile &t) {
  if (!card_shape_of || !detail_shown()) return false;
  if (card_shape_of(t) != card_shape) return false;
  ++card_pass;
  for (const auto &part : card_parts) part.paint(part.obj, t, part);
  return true;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
