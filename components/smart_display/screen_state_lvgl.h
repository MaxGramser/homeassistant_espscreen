// What the screen knows of itself: its tiles (the model), the page it shows, the transfer that brings a layout, the
// time, and whether anybody looks.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: how anything is drawn.
// What proves it: tests/test_page_protocol.cpp, web/wasm/test_protocol.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// What the screen says, in the language its firmware was built for (screen_text.h, app 0.2.90).
using screen_text::fill;
using screen_text::plural;
using screen_text::tr;
namespace txt = screen_text::txt;

// ---- The tiles, and the app that sends them ----
inline bool enabled = false;
SD_GLOBAL Model model;
SD_GLOBAL std::string inbox;
// The transfer that brings a layout, and why there is none when the screen and the app cannot talk.
inline page_protocol::Transfer transfer;
enum class ProtocolProblem : uint8_t { none, old_addon, unsupported };
inline ProtocolProblem protocol_problem = ProtocolProblem::none;
inline std::string protocol_key(uint64_t value) {
  char text[17];
  snprintf(text, sizeof(text), "%08x%08x", static_cast<unsigned>(value >> 32), static_cast<unsigned>(value));
  return text;
}

inline uint32_t last_received = 0;
// Seconds between the manager's full repeats; every layout message declares it (app
// 0.2.26+). Older managers get the 120 s that app 0.2.20 introduced.
inline uint32_t keepalive_seconds = 120;
// Revision of the layout the manager sent last (app 0.2.39+). A keepalive ping carries the
// manager's revision; a mismatch (a restart, a demo layout) asks for the whole layout again.
SD_GLOBAL std::string layout_rev;
SD_GLOBAL std::function<void()> layout_changed, refresh, dismiss, settings_changed;
// One page of a picker's names (op "options", app 0.2.83+), for the light's effects page.
SD_GLOBAL std::function<void(const std::string &, unsigned, unsigned, std::vector<std::string> &&)> options_received;
// The number of the last question of each kind, so an answer to an older one is dropped.
inline uint32_t history_view_id = 0, options_view_id = 0, camera_view_id = 0, cover_view_id = 0, vacuum_map_view_id = 0;
// A tap on a short calendar event (calendar_view.cpp): the question asked last.
inline uint32_t calendar_view_id = 0;
// A player's library (firmware 0.24.0+): the folder asked for last, and the covers of its page.
inline uint32_t library_view_id = 0, library_art_view_id = 0;
inline void cancel_layout_input(bool invalidate_widgets = true);

// ---- The page on the glass, and the way to another ----
// Page shown by the navigation bar and the swipe (the profile's tile_page), remembered by show_page.
inline int *shown_page = nullptr;
inline void go_to_page(int page, bool remember = true);
inline void go_back();
inline page_protocol::NavigationHistory navigation_history;
// Pages prepared ahead (firmware 0.3.2+): after a layout the pages are built off the glass one by one, the first layout
// since the start under a "Preparing pages" screen, a later one in the background while the screen is idle.
struct Preparing {
  bool active = false, foreground = false;
  unsigned done = 0, total = 0;
  lv_timer_t *timer = nullptr;
};

inline Preparing preparing;
inline bool prepare_busy() { return preparing.active; }
// Pages turn once the layout is whole (transfer.whole, the same rule as fresh()), and not while the "Preparing pages"
// screen covers them.
inline bool navigation_ready() {
  return protocol_problem == ProtocolProblem::none && transfer.whole(model.ready()) && !preparing.foreground;
}

// A page Home Assistant asked for (show_page) before the layout was ready, by its id or its number
// (page_protocol::Ask), not asked for none: a layout that came while the screen stood dark is prepared once it is
// lit, and the page opens then (core.yaml's open_page, from the 1 s interval).
inline page_protocol::Ask wanted_page;
inline uint64_t previous_page_id = 0;
inline bool had_previous_page = false;
inline int home_page() { return model.page_data.home; }
inline int sequential_page(int page, int step) {
  return navigation_ready() ? model.page_data.step(page, step, settings_screen::loop_pages != 0) : page;
}

inline int previous_button_page(int page) {
  if (!navigation_ready()) return page;
  return model.page_data.detail(page) ? navigation_history.pop(model.page_data, page) : sequential_page(page, -1);
}

inline unsigned page_count() {
  std::array<Placement, TILES_MAX> placement;
  return place(model, placement);
}

// Whether the Dock stands under the tiles, in the place of the page bar: the setting, on a glass that can have it
// (grid_bind), where there are pages to choose from (Pages::has_dock).
inline bool dock_stands() {
  return settings_screen::dock_can_stand && settings_screen::dock_standing && model.page_data.has_dock(page_count());
}

// Whether the page bar may stand there: its own setting, and no Dock in its place.
inline bool page_bar_wanted() { return settings_screen::page_buttons && !dock_stands(); }

inline bool header_back() { return !page_bar_wanted() && shown_page && model.page_data.detail(*shown_page); }

// The tile whose card a tap or a hold opened, -1 for none.
inline int active_index = -1;

// ---- The top bar ----
inline lv_obj_t *room_label = nullptr;  // remembered by render() so page switches can render synchronously
// The name the top bar was given, as we gave it (firmware 0.2.101+). The name ends in dots when it does not fit
// (LV_LABEL_LONG_DOT), and LVGL writes those dots into the label's own text: lv_label_set_dots() saves the letters
// it covers and puts "..." in their place, so lv_label_get_text() answers "Ha..." from then on. The bar measures the
// name to decide how wide the label may be, and measuring the dotted answer made that room a little smaller every
// time, until one letter and dots were left (GitHub #27). It measures this copy instead, which no dot ever touches.
SD_GLOBAL std::string header_name;
// False until the bar carries a name of ours: before that the label still says the profile's ${ROOM_NAME}, which
// an empty first name has to replace.
inline bool header_named = false;
// Top bar (0.2.32+): the profile's clock label only lends its place and margin; values use the
// profile's text font, icons its small icon font. Set by the board profile at boot.
inline lv_obj_t *time_label = nullptr;
inline const lv_font_t *header_text_font = nullptr, *header_icon_font = nullptr;
inline void render_header();

// ---- The time ----
SD_GLOBAL std::function<esphome::ESPTime()> now_time;
// When the clock last took Home Assistant's time (millis; 0: not yet), for the clock's page (packages/core.yaml).
inline uint32_t time_synced_ms = 0;
// "07:12": a time of day as Home Assistant and ESP Screens send it, for screen_text::clock_text.
inline std::string hhmm(const esphome::ESPTime &time) {
  char b[8];
  snprintf(b, sizeof(b), "%02d:%02d", time.hour, time.minute);
  return b;
}

// The seconds left of something, as this glass shows them: each one, or in the steps of a still glass (still_glass.h).
inline uint32_t shown_left(uint32_t seconds) {
  return screen_motion::still() ? still_glass::counted(seconds) : seconds;
}

// How often a picture that is fetched again and again is fetched on this glass.
inline uint32_t picture_pace(uint32_t every) {
  return every && screen_motion::still() ? still_glass::picture_every(every) : every;
}

inline uint32_t now_epoch() {
  if (!now_time) return 0;
  auto t = now_time();
  return t.is_valid() ? static_cast<uint32_t>(t.timestamp) : 0;
}

// The minute of the day on the screen's clock, -1 until Home Assistant has given the time.
inline int minute_of_day() {
  const auto now = now_time ? now_time() : esphome::ESPTime{};
  return now.is_valid() ? now.hour * 60 + now.minute : -1;
}

// ---- Whether anybody looks ----
// True while the screen is in use: the profile reports standby (also the night level) as not awake.
// The analog clock's second hand runs only then; a standby screen stays on its minute redraws.
SD_GLOBAL std::function<bool()> screen_awake;
inline bool awake() { return !screen_awake || screen_awake(); }
// The screensaver (firmware 0.29.0+) shows a cover or a camera in standby: those two load their picture while the
// screen is not awake, everything else keeps waiting for a touch.
inline bool saver_pictures = false;
inline bool pictures_awake() { return awake() || saver_pictures; }
// The level of the glass in standby right now, 0 to 100: the night level at night, else the standby level,
// dimmed to the light in the room where something measures it (room_light.h). The backlight (apply_screen_settings) and
// what is seen in standby (tiles_seen) both go by it (firmware 0.40.0+).
inline int standby_level() { return room_light::standby(minute_of_day()); }
// The tiles are there to be seen, so their pictures load (camera_view::tiles_seen, firmware 0.40.0+).
inline bool tiles_seen() { return camera_view::tiles_seen(awake(), saver_root || saver_camera, standby_level()); }
// The calm look of a page at rest on a glass that keeps its picture (docs/PAPER.md, "Standby is rest"; calm() below
// sets it): a tile shows what it tells and nothing a finger works, and the page bar is gone. The top bar stays as it
// is: a page without it sat out of balance (the owner at the first paper screen, 2026-11-27).
inline bool calm_look = false;
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
