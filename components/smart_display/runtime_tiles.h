#pragma once
#include "sd_global.h"
// The tile renderer, put together (docs/ARCHITECTURE.md, "The binder and its parts"). Nothing is drawn or decided in
// this file: it names what the renderer is made of, in the order it is read. What draws one kind of thing with LVGL
// stands in a file of its own, <thing>_lvgl.h, beside the plain rules it draws by, <thing>.h. A part has its code only
// while this is defined: ESPHome includes every header of a component on its own too, where a part must be empty.
#define RUNTIME_TILES_PARTS
#include <cmath>
#include <atomic>
#include <cstring>
#include <string_view>
#include "runtime_model.h"
#include "redraw_log.h"
#include "action_log.h"
#include "allowed_check.h"
#include "loop_stack.h"
#ifdef ESP_SCREEN_HOST
#include "host_shims.h"
#else
#include "esphome/core/preferences.h"
#include "esphome/components/json/json_util.h"
#include "esphome/components/api/api_server.h"
#ifdef USE_API_HOMEASSISTANT_ACTION_RESPONSES
#include "esphome/components/api/homeassistant_service.h"
#endif
#include "esphome/core/hal.h"
#include "esphome/core/util.h"
#include "esphome/core/time.h"
// The screen's own battery sensors (firmware 0.41.0, find_battery).
#include "esphome/core/application.h"
#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_LOGGER
#include "esphome/components/logger/logger.h"
#endif
#endif
// The words of a Home Assistant action's fields (its service, each key and value) as this ESPHome's API has them:
// StringRef up to ESPHome 2026.10, ProgmemStringRef from 2026.11, which is made from a StringRef only explicitly. Every
// field is filled through api_text::of, so the firmware builds on both. The text stays the caller's, as before.
namespace api_text {
using Text = decltype(esphome::api::HomeassistantServiceMap::key);
inline Text of(const std::string &text) { return Text(esphome::StringRef(text)); }
inline Text of(const char *text) { return Text(esphome::StringRef(text)); }
}  // namespace api_text
#include "header_bar.h"
#include "page_header.h"
#include "tile_palette.h"
#include "overlay_card.h"
#include "detail_bar.h"
#include "card_kind.h"
#include "page_bar.h"
#include "tall_tile.h"
#include "cover_tile.h"
#include "cover_paint.h"
#include "alert_overlay.h"
#include "glass_owner.h"
#include "alert_life.h"
#include "lock_view.h"
#include "screen_motion.h"
#include "still_glass.h"
#include "still_glass_lvgl.h"
#include "glass_kind.h"
#include "theme.h"
#include "tile_icon.h"
#include "screen_settings.h"
#include "screen_standby.h"
#include "settings_screen.h"
#include "climate_card.h"
#include "screen_input.h"
#include "light_controls.h"
#include "effects_page.h"
#include "media_library.h"
#include "group_page.h"
#include "tile_controls.h"
#include "history_view.h"
#include "graph_picture.h"
#include "camera_view.h"
#include "picture_fetch.h"
#include "file_fetch.h"
#include "storage_link.h"
#include "kept_sound.h"
#include "live_spots.h"
#include "pressure.h"
#include "live_view.h"
#include "talk_uplink.h"
#include "hw.h"
#include "boot_trial.h"
#include "heap_watch.h"
#include "kept_pages.h"
#include "tile_memory.h"
#include "tile_face.h"
#include "wifi_status.h"
#include "passport.h"
#include "ota_status.h"
#include "picture_store.h"
#include "picture_loader.h"
#include "tile_picture.h"
#include "media_card.h"
#include "media_large.h"
#include "media_show.h"
#include "saver_view.h"
#include "picture_motion.h"
#include "card_album.h"
#include "dissolve.h"
#include "energy_view.h"
#include "calendar_view.h"
#ifdef SD_MOD_CLOCK_PAGE
#include "module_clock_page.h"
#endif
#ifdef SD_MOD_TEXT_CARD
#include "module_text_card_view.h"
#endif
#ifdef SD_MOD_TODO
#include "module_todo_view.h"
#endif
#ifdef SD_MOD_TEXT_EDIT
#include "module_text_edit_view.h"
#endif
#include "meter_view.h"
#include "spot_modes.h"
#include "spot_view.h"
#ifdef SD_MOD_SCENE_TILES
#include "module_scene_colours.h"
#include "module_scene_tiles.h"
#endif
#include "button_view.h"
#include "module_vacuum_tile.h"
#ifdef SD_MOD_SAVER_MENU
#include "module_saver_menu.h"
#endif
#ifdef SD_MOD_CAMERA_CONTROLS
#include "module_camera_controls.h"
#endif
#ifdef SD_MOD_DOORBELL
#include "module_doorbell.h"
#ifdef SD_MOD_CALL
#include "module_call.h"
#include "module_zoom_room.h"
#endif
#endif
#include "plugin_api.h"
#include "plugin_host.h"
#include "plugin_wish.h"
#include "screen_hooks.h"
#include "touch_feedback.h"
#include "light_card.h"
#include "forecast_tile.h"
#include "weather_chart.h"
#include "climate_tile.h"
#include "swipe_profile.h"
#include "glyph_flash_font.h"
#include "lvgl.h"
#include <functional>
#include <memory>
#include <algorithm>
#include <new>
#include <cstdlib>

#ifdef SD_MOD_SECTIONS
// Sections on a page (module sections, module_sections.h at the module site at the end of this file).
namespace runtime_tiles {
struct Widgets;
}

namespace sections {
inline void place(runtime_tiles::Widgets &w, int page, int32_t column, int32_t span_x, int32_t row, int32_t span_y);
inline void show(int page);
inline void away();
inline void summaries(int page);
inline void forget();
inline void restyle();
}  // namespace sections
#endif
#ifdef SD_MOD_TAKEOVER
// A tile that takes the page over, a plugin's or a player's (module takeover, module_takeover.h at the module site).
namespace takeover {
inline lv_obj_t *make();
inline void drop(lv_obj_t *room);
inline void show(int page, bool placed);
inline void look();
}  // namespace takeover
namespace runtime_tiles {
struct Widgets;
struct Tile;
// The player's (media_show_lvgl.h, media_show_picture_lvgl.h): its backdrop and the colour that has, and its cover, as
// a tile's own picture.
namespace media_show_view {
inline lv_obj_t *backdrop(const Widgets &w);
inline uint32_t ground(const Widgets &w);
inline lv_obj_t *picture(const Widgets &w);
inline bool picture_ask(const Widgets &w, const Tile &t, tile_picture::Ask &a);
inline void picture_place(Widgets &w, const Tile &t);
inline void key_tapped(Widgets &w);
}  // namespace media_show_view
}  // namespace runtime_tiles
#endif

// ---- What the screen is and knows ----
#include "saver_choice_lvgl.h"
#include "screen_state_lvgl.h"
#include "fonts_lvgl.h"
#include "promises_lvgl.h"
#include "card_bind_lvgl.h"
#include "history_state_lvgl.h"
#include "stored_settings_lvgl.h"

// ---- A card on the glass, and the cells the cards stand in ----
#include "widgets_lvgl.h"
#include "wait_sign_lvgl.h"
#include "tile_grid_lvgl.h"
#include "icon_centre_lvgl.h"

// ---- What goes out to Home Assistant and the app, and what comes in ----
#include "may_act_lvgl.h"
#include "page_receiver.h"
#include "actions_lvgl.h"
#include "app_requests_lvgl.h"
#include "card_state_lvgl.h"
#include "optimistic_lvgl.h"
#include "travel_stripe_lvgl.h"
#ifdef SD_MOD_LIVING_ICONS
#include "module_living_icons.h"
#endif

// ---- The card a tile opens, one file for each kind ----
#include "cover_view_lvgl.h"
#include "detail_lvgl.h"
#include "card_keys_lvgl.h"
#include "card_parts_lvgl.h"
#include "weather_card_lvgl.h"
#include "select_card_lvgl.h"
#include "vacuum_card_lvgl.h"
#include "cover_card_lvgl.h"
#include "remote_card_lvgl.h"
#include "light_card_lvgl.h"
#include "climate_card_lvgl.h"
#include "code_pad_lvgl.h"
#include "alarm_panel_lvgl.h"
#include "lock_panel_lvgl.h"
#include "run_card_lvgl.h"
#include "timer_card_lvgl.h"
#include "sun_card_lvgl.h"
#include "history_card_lvgl.h"
#include "media_card_lvgl.h"
#include "card_kinds_lvgl.h"
#include "detail_show_lvgl.h"

// ---- A tile: what it says, what it is made of, and the forms its size takes ----
#include "tile_words_lvgl.h"
#include "colour_card_lvgl.h"
#include "tile_tap_lvgl.h"
#include "tile_widgets_lvgl.h"
#ifdef SD_MOD_CLOCK_FACES
// The library of clock faces the tile shares with the screensaver (module_clock_faces.cpp).
#include "module_clock_faces.h"
#endif
#include "clock_tile_lvgl.h"
#include "bedside_clock_lvgl.h"
#include "weather_tile_lvgl.h"
#include "tile_controls_lvgl.h"
#include "media_large_lvgl.h"
#include "media_show_lvgl.h"
#include "favorite_tile_lvgl.h"
#include "camera_tile_lvgl.h"
#include "tall_tile_lvgl.h"
#include "full_tile_lvgl.h"
#include "tile_line_lvgl.h"
#include "tile_faces_lvgl.h"
#include "tile_layout_lvgl.h"
#include "tile_paint_lvgl.h"
#include "render_tile_lvgl.h"

// ---- The page around the tiles, and when it is drawn ----
#include "boot_view_lvgl.h"
#include "ota_view_lvgl.h"
#include "redraw_lvgl.h"
#include "top_bar_lvgl.h"
#include "place_page_lvgl.h"
#include "geometry_check_lvgl.h"

// ---- Pages: their memory, the ones kept, the turn to the next ----
#include "layout_memory_lvgl.h"
#include "kept_pages_lvgl.h"
#include "turn_page_lvgl.h"
#include "prepared_pages_lvgl.h"
#include "tick_lvgl.h"

// ---- Pictures: a camera full screen, the covers and photos on tiles, live video ----
// A camera or image tile, and an alert's image, open the camera full screen: the image as large as fits, the round back
// key at the top left like on every card, the name beside it. ESP Screen Manager fetches the snapshot, sizes it for
// this screen and serves it on its own port; the loader decides when to ask for a link and when to load it again
// (picture_loader.h, with the rhythm's constants of camera_view.h). The
// board binds the two online_images (the full view and the alert's frame) through ImageHooks; a board without them (the
// CYD) never opens the view. Nothing here exists while no camera is open, apart from the alert's small frame.
#include "camera_view_lvgl.h"
#include "picture_store_lvgl.h"
#include "media_show_picture_lvgl.h"
#include "tile_picture_lvgl.h"
#include "live_view_lvgl.h"
#include "live_spots_lvgl.h"
#include "full_view_lvgl.h"
#include "pressure_lvgl.h"
#include "camera_answer_lvgl.h"
#include "card_photos_lvgl.h"
#include "picture_rounds_lvgl.h"

// ---- The screensaver ----
#include "saver_state_lvgl.h"
#include "saver_lvgl.h"

// ---- A finger on the glass ----
#include "swipe_glow_lvgl.h"
#include "touch_input_lvgl.h"
// The modules of the tier (docs/MODULES.md): only their define brings their code in, so a lite screen has none of it.
#define SMART_DISPLAY_MODULE_SITE
#ifdef SD_MOD_DOCK
#include "module_dock.h"
#endif
#ifdef SD_MOD_SECTIONS
#include "module_sections.h"
#endif
#ifdef SD_MOD_TAKEOVER
#include "bar_ink.h"
#include "module_takeover.h"
#endif
#undef SMART_DISPLAY_MODULE_SITE
#include "edge_swipe_lvgl.h"
#include "glass_views_lvgl.h"
#undef RUNTIME_TILES_PARTS
