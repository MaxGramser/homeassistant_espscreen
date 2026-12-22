// The card that is open: its objects, the tile it is of, and the numbers its keys are known by.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what a card shows (detail_show_lvgl.h).
// What proves it: web/wasm/test_card_parts.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// Small shared native-LVGL detail cards. No images, canvas buffers or free scrolling.
inline lv_obj_t *detail_root=nullptr,*detail_backdrop=nullptr;
// The open card's name in its top bar, and the state line under it in the bar's capsule (detail_bar::state_line);
// nullptr where the card says its state below the bar.
inline lv_obj_t *detail_heading=nullptr,*detail_bar_state=nullptr;
// A place in the open card, in the screen's coordinates: what a finger's point may be compared with.
// Everything a card draws is placed in detail_root's room, which overlay_card::frame puts in the middle
// of the glass, so the two only agree on a board whose cards fill their screen.
inline int detail_screen_x(int in_card){
  if(!detail_root)return in_card;
  lv_area_t a;lv_obj_get_content_coords(detail_root,&a);return int(a.x1)+in_card;
}
// The place of the `i`-th key from the right in an open card's top bar (detail_bar), in the card's own coordinates: the
// one way a card puts a key there, so the name and its state make room for it (detail_bar::make_room).
inline climate_card::Rect bar_key(int i=0){
  detail_bar::make_room(detail_root,detail_heading,detail_bar_state,i+1);
  const auto r=detail_bar::right_slot(detail_root,i);return {r.x,r.y,r.w,r.h};
}
// A card that works out its own room says so, and the frame then leaves it where it put itself.
inline bool detail_placed=false;
// What the climate card's keys answer with: a mode, a fan or swing choice, the power key and the setpoint's
// - and + (the card itself is further down, beside the vacuum's and the cover's).
inline constexpr int CLIMATE_MODE_FIRST=200,CLIMATE_ROW_FIRST=210,CLIMATE_POWER=230,CLIMATE_DOWN=231,CLIMATE_UP=232,CLIMATE_END_LOW=233,CLIMATE_END_HIGH=234;
// A row with more choices than its segments hold (tile_controls::ClimateRow::listed) is one key, CLIMATE_LIST_OPEN plus
// its place among the rows, which opens its choices as a list; choice i of that list is CLIMATE_LIST_FIRST + i.
// climate_list is the kind of the row whose list is open ('f', 's', 'm'), 0 while the card shows itself; Back and a
// choice return to the card, and another card opens on itself.
inline constexpr int CLIMATE_LIST_OPEN=222,CLIMATE_LIST_FIRST=1000;
inline char climate_list=0;
// The page a thermostat's card shows where it has two (climate_card::paged_layout): 0 when a card opens.
inline int climate_page=0;
inline void climate_paint_ends(const Tile &t);
// The power key of a light or fan card (firmware 0.2.80), in the same top bar.
inline constexpr int LIGHT_POWER=240;
// The large key of what is run (run_card_lvgl.h): a script, a scene, a button, an automation.
inline constexpr int RUN_KEY=710;
// A group's key in a card's top bar: its page over the card, of covers (the cover card, firmware 0.57.0) or of lamps (the
// light card of a group that only dims or switches, GitHub #458). Handled in detail_lvgl.h.
inline constexpr int GROUP_PAGE=720;
// The rows of the select card (render_select_detail): option i is SELECT_OPTION_FIRST + i.
inline constexpr int SELECT_OPTION_FIRST=900;
// The page of a list of choices that shows (render_choice_list); -1 when a card or a thermostat's list opens, for the
// page of the choice it is on.
inline int select_page=-1;
// A remote's keypad (firmware 0.22.0+): key i of Extra::keypad is REMOTE_KEY_FIRST + i.
inline constexpr int REMOTE_KEY_FIRST=260;
enum RemoteKey : int { RK_UP, RK_DOWN, RK_LEFT, RK_RIGHT, RK_OK, RK_BACK, RK_HOME, RK_PLAY, RK_VOLUME_UP, RK_VOLUME_DOWN, RK_MUTE, RK_COUNT };
inline void climate_step(Tile &t,int direction);
inline const lv_font_t *tile_icon_font();
inline unsigned detail_index=0;
// A sensor that is no tile of its own, on the card a tap opened (firmware 0.47.0+): an energy card's circle opens its
// sensor's history, as a node of Home Assistant's own live view opens its more-info. Its index lies past every tile, so
// what works on a tile's card (its keys, its tile) finds nothing to do; what reads the open card asks detail_tile().
inline constexpr unsigned SENSOR_DETAIL=0xFFFFu;
SD_GLOBAL Tile detail_sensor;
inline Tile *detail_tile(){return detail_index<model.count?&model.tiles[detail_index]:detail_index==SENSOR_DETAIL?&detail_sensor:nullptr;}
// The open card painted for the tile as it is now; false when it must be built again (another shape, or none).
inline bool card_repaint(const Tile &t) {
  if (!card_shape_of || !detail_root || lv_obj_has_flag(detail_root, LV_OBJ_FLAG_HIDDEN)) return false;
  if (card_shape_of(t) != card_shape) return false;
  ++card_pass;
  for (const auto &part : card_parts) part.paint(part.obj, t, part);
  return true;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
