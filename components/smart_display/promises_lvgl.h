// What a part needs of one that stands after it: names promised here, defined in the part the comment names.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
struct Widgets;
// ---- Drawing (redraw_lvgl.h, tile_widgets_lvgl.h) ----
inline void tick();
inline void refresh_tile(size_t index, redraw_log::TileWhy why = redraw_log::TileWhy::unnamed);
inline void refresh_all(redraw_log::Why why = redraw_log::Why::unnamed);
inline void refresh_detail(unsigned index);
// Style setters that only touch a property when it changes.
inline void set_color(lv_obj_t *obj, lv_style_prop_t prop, lv_color_t color, lv_style_selector_t selector = 0);
inline void set_number(lv_obj_t *obj, lv_style_prop_t prop, int32_t number, lv_style_selector_t selector = 0);
inline void set_font(lv_obj_t *obj, const lv_font_t *value);
inline void set_hidden(lv_obj_t *obj, bool hidden);
inline void label(lv_obj_t *obj, const std::string &text);
inline const lv_font_t *cell_icon_face();
// ---- What a finger changed (optimistic_lvgl.h, docs/OPTIMISTIC.md) ----
// Home Assistant's answers reach a wish from watch_call.
SD_GLOBAL optimistic::Pool<6> wishes;
inline lv_timer_t *wish_timer{};
inline void wish_answered(const std::string &target, bool ok);
inline void wish_revert(const optimistic::Wish &w, bool refused, bool unanswered);
inline void wish_refresh(const std::string &entity, bool card = true);
// A wish of the entity is still under way (ready to go out, or sent and not yet squared).
inline bool wish_live(const std::string &entity) {
  for (const auto &w : wishes.wishes)
    if (w.entity == entity && w.live()) return true;
  return false;
}

// A wish of the entity went out a while ago and nothing was heard of it: its tile shows that it waits
// (wait_sign_lvgl.h).
inline bool wish_slow(const std::string &entity, uint32_t now) {
  for (const auto &w : wishes.wishes)
    if (w.entity == entity && optimistic::slow(w, now)) return true;
  return false;
}

// ---- A slider and its tile (detail_lvgl.h) ----
inline int slider_value(const Tile &t);
// Set while a value comes back (wish_revert): sliders glide to it, so it is seen where the value went.
inline bool levels_glide = false;
// The slider at the tile's value, unless a finger is on it.
inline void slider_follow(lv_obj_t *slider, const Tile &t);
// ---- A tile's words and icon (tile_words_lvgl.h) ----
inline const char *icon_for(const Tile &tile);
inline const char *weather_text(const std::string &condition);
inline std::string timer_text(const Tile &t);
inline std::string countdown(uint32_t seconds);
inline std::string last_run_text(uint32_t epoch, bool compact = false);
// ---- What a control does (alarm_panel_lvgl.h, favorite_tile_lvgl.h) ----
inline void alarm_refused(const std::string &entity);
inline void favorite_tap(size_t index);
// ---- Pictures (picture_store_lvgl.h, full_view_lvgl.h) ----
// Every picture goes one way (picture_loader.h): an owner says what it wants, and draws what picture_of() has for its
// key.
inline lv_image_dsc_t *picture_of(const std::string &key);
inline std::string album_key(const std::string &entity, const std::string &mark, int size, uint32_t background);
inline bool pictures_kept();
// Whether the store still holds this picture (a board without the store: always), and whether anything draws it.
inline bool picture_kept_here(const lv_image_dsc_t *image);
inline bool picture_shown(const lv_image_dsc_t *image);
// A camera full screen (the boards with a picture engine bind it, packages/features/camera.yaml).
inline void camera_open(const std::string &entity, const std::string &name, int map_index = -1,
                        const std::string &focus = "");
inline void camera_link_now(const std::string &url);
inline bool camera_supported();
// The album cover a media card or tile wants: the player, the mark of its picture, the size and the colour behind the
// rounded corners, which the app bakes in.
struct CoverAsk {
  std::string entity, mark;
  int size = 0;
  uint32_t ground = 0;
  bool valid() const { return !entity.empty() && !mark.empty() && size > 0; }
};

// The cover the open media card wants (media_face_follow sets it while it paints; empty while it wants none).
SD_GLOBAL CoverAsk media_card_cover;
// The parts of the player's open card that move by themselves or that others look for.
struct MediaWidgets {
  lv_obj_t *fill = nullptr, *elapsed = nullptr,
           *total = nullptr;                  // the progress bar and its times, moved once a second
  lv_obj_t *knob = nullptr, *pill = nullptr;  // the seek knob, and the time over it while it is dragged
  lv_obj_t *picture = nullptr;                // the cover; it goes with the picture that it draws
  lv_obj_t *library_key = nullptr, *input_key = nullptr;
};

inline MediaWidgets media_widgets;
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
