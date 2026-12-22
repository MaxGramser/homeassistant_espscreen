// What is drawn next, and drawing it: a change names a tile, the minute or everything, and render() draws only that.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: how a tile looks (render_tile_lvgl.h).
// What proves it: tests/test_redraw_log.cpp, web/wasm/test_quiet_resync.mjs, web/wasm/test_settings_redraw.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// What the next render() draws besides the name and the top bar: the cards of the tiles a state
// message or a tick named, or every card. A refresh that names nothing draws every card.
inline TileSet dirty_tiles;
inline bool dirty_all = false, dirty_header = false;
// The screen went to standby or woke (mark_settings): every card on the glass is drawn, and a kept page's only where it
// shows the time.
inline bool dirty_glass = false;
// How many cards render() drew since the start, for the preview's tests: a card drawn again the same shows nowhere
// else.
inline uint32_t cards_drawn = 0;
// A card whose text or drawing moves on with the clock: a clock, a timer, the sun's arc, a graph's window, a playing
// track's bar, "5 min ago" under a script or a scene, a second line that names a moment, and a calendar's now and
// minutes left. A forecast changes with its entity, which Home Assistant updates on its own; its today and its hours'
// window follow the clock once an hour (mark_minute).
inline bool shows_time(const Tile &t) {
  const auto d = t.domain();
  return t.is_clock() || t.is_bedside() || t.display == "graph" || t.extra().subtitle_at || d == Domain::TIMER ||
         d == Domain::SUN || (d == Domain::MEDIA_PLAYER && media_card::playing(t.state)) || d == Domain::SCRIPT ||
         d == Domain::SCENE || d == Domain::BUTTON || d == Domain::INPUT_BUTTON || d == Domain::AUTOMATION ||
         d == Domain::CALENDAR;
}

// The page whose cells are placed right now, -1 before the first one. It lives here and not beside show_page
// because the top bar reads it: a page with a title of its own says that title (Model::title_of), so render()
// has to know which page it is drawing.
inline int applied_page = -1;
// Why every card is drawn next (mark_all's `why`): the render's log names it, so a page that seems to load again can be
// traced to its cause (a 10.1 inch, 2026-11-15). The first reason since the last render is kept; the reasons and their
// words live in redraw_log.h, log words the translations' lint leaves alone by rule.
inline const char *all_why = nullptr;
inline void mark_all(redraw_log::Why why = redraw_log::Why::unnamed) {
  dirty_all = true;
  changes.mark_all();
  if (!all_why) all_why = redraw_log::words(why);
}

// What last asked for each card to be drawn (redraw_log::TileWhy), for render()'s slow-pass line: a byte a tile.
inline std::array<uint8_t, TILES_MAX> tile_why{};
inline void mark_tile(size_t index, redraw_log::TileWhy why = redraw_log::TileWhy::unnamed) {
  changes.mark_tile(index);
  if (index < dirty_tiles.size()) dirty_tiles.set(index);
  else dirty_all = true;
  if (index < tile_why.size()) tile_why[index] = static_cast<uint8_t>(why);
}

inline void refresh_tile(size_t index, redraw_log::TileWhy why) {
  mark_tile(index, why);
  if (refresh) refresh();
}

inline void refresh_header_only() {
  dirty_header = true;
  if (refresh) refresh();
}

// The minute turned, or Home Assistant set the clock: the top bar's clock and the cards that show the time, on the
// glass now and on a kept page when it comes back. Not every card: on a 10-inch that redrew the whole glass twice a
// minute (200 ms each), and a sound that played meanwhile stuttered.
inline void mark_minute() {
  dirty_header = true;
  const bool hour = minute_of_day() % 60 == 0;
  for (size_t i = 0; i < model.count; ++i)
    if (shows_time(model.tiles[i]) || (hour && model.tiles[i].domain() == Domain::WEATHER))
      mark_tile(i, redraw_log::TileWhy::minute);
}

// The settings were applied (apply_screen_settings in packages/core.yaml): what they change of the drawing. The top bar
// always, for its clock and its house. A card reads one setting only, the clock's 12 or 24 hours, and besides that
// whether anybody looks (awake(): a waiting picture's spinner, a second hand); every other setting leaves the cards as
// they stand. Dark mode, the page buttons and paper's page at rest draw their own change (restyle,
// page_buttons_changed, calm). Every step of the brightness drew every card until 2026-12-22: 0.7 s a step on a 10.1
// inch, so a held key crawled. A setting that a card starts to read gets its line here.
inline void mark_settings() {
  static int clock_drawn = -1, awake_drawn = -1;
  dirty_header = true;
  if (const int clock = screen_settings::current.clock_24h; std::exchange(clock_drawn, clock) != clock)
    mark_all(redraw_log::Why::clock_format);
  if (const int looked_at = awake(); std::exchange(awake_drawn, looked_at) != looked_at) {
    dirty_glass = true;
    for (size_t i = 0; i < model.count; ++i)
      if (shows_time(model.tiles[i])) changes.mark_tile(i);
  }
}

inline void refresh_all(redraw_log::Why why) {
  mark_all(why);
  if (refresh) refresh();
}

// A pass that drew a few cards slowly (30 ms, 10 in Debug mode; docs/open-issues/slow-single-cards.md): its slowest
// card, the steps of its paint in ms (render_slot's laps), what asked for it to be drawn (tile_why), and how many
// objects stand on the screen, which every invalidation walks (LVGL 9.5 looks for a blurred object over the area it
// invalidates). The words and the count are made only here, in statics, for a slow pass.
inline void slow_pass_log(unsigned drawn, uint32_t took, size_t index, uint32_t slowest, const uint32_t *steps) {
  static char line[128];
  size_t at = 0;
  line[0] = 0;
  for (unsigned i = 0; i < swipe_profile::PARTS && at < sizeof(line); ++i)
    if (steps[i])
      at += snprintf(line + at, sizeof(line) - at, "%s%s %u", at ? ", " : "", swipe_profile::PART_NAMES[i],
                     (unsigned) steps[i]);
  static uint32_t objects;
  objects = 0;
  lv_obj_tree_walk(
      lv_screen_active(),
      [](lv_obj_t *, void *) -> lv_obj_tree_walk_res_t {
        ++objects;
        return LV_OBJ_TREE_WALK_NEXT;
      },
      nullptr);
  ESP_LOGI("render",
           "%u cards drawn in %u ms, slowest tile %u (%s), %u ms: %s ms, marked by %s; %u objects on the screen", drawn,
           (unsigned) took, (unsigned) index, index < model.count ? model.tiles[index].entity.c_str() : "",
           (unsigned) slowest, at ? line : redraw_log::NO_STEP,
           redraw_log::words(static_cast<redraw_log::TileWhy>(index < tile_why.size() ? tile_why[index] : 0)),
           (unsigned) objects);
}

inline void render(lv_obj_t *room) {
  if (!enabled) return;
  room_label = room;
  swipe_profile::Lap lap;
  ota_status::watch();
  ota_status::draw = ota_draw;
  if (const auto wifi = wifi_status::problem(); wifi.shown) {
    const auto link = wifi_status::link();
    std::string facts = link.ssid;
    if (const std::string why = trouble_text(link); !why.empty()) facts += (facts.empty() ? "" : "\n") + why;
    boot_status(lv_obj_get_parent(room), tr(txt::status_wifi_problem), false, true, facts, wifi_fix_text(wifi),
                hotspot_qr(wifi));
    return;
  }
  if (protocol_problem != ProtocolProblem::none) {
    boot_status(lv_obj_get_parent(room),
                tr(protocol_problem == ProtocolProblem::old_addon ? txt::status_configuration_problem
                                                                  : txt::status_configuration_version),
                false);
    return;
  }
  if (!model.configured && !model.refusal.empty()) boot_status(lv_obj_get_parent(room), tr(txt::tile_refused), false);
  else if (!model.configured) {
    // A layout on its way (transfer.begun) covers everything until it is complete and its pages are prepared: the
    // cards of the new layout are drawn as their tiles arrive, and through a see-through screen they showed one by
    // one over the words, with the page flickering under them.
    const auto view = boot_view(esphome::millis());
    boot_status(lv_obj_get_parent(room), view.title.c_str(), view.steps.empty(), transfer.begun, view.facts, view.hint,
                std::string(), view.steps);
  } else if (preparing.foreground) prepare_status();
  else if (boot_panel) boot_forget();
  name_label(room, !model.configured ? std::string()
                   : !model.ready()  ? tr(txt::status_loading_tiles)
                   : !ha_connected() ? tr(txt::status_ha_not_connected)
                   : !feed_alive()   ? tr(txt::status_manager_not_active)
                                     : model.title_of(applied_page));
  render_header();
  lap(swipe_profile::HEADER);
  // A refresh that names nothing draws every card (and counts as a change of everything); a screen that woke says it is
  // only what is on the glass (dirty_glass), the minute marks its own cards (mark_minute).
  if (!dirty_all && dirty_tiles.none() && !dirty_header && !dirty_glass) mark_all(redraw_log::Why::nothing_named);
  const bool all = dirty_all || dirty_glass;
  const char *why = dirty_all ? (all_why ? all_why : redraw_log::words(redraw_log::Why::unnamed))
                              : redraw_log::words(redraw_log::Why::standby);
  all_why = nullptr;
  const uint32_t upto = changes.last;  // every change asked for so far is drawn below, for the cards on the glass
  const TileSet tiles = dirty_tiles;
  dirty_all = dirty_header = dirty_glass = false;
  dirty_tiles.reset();
  // What was drawn and how long it took, said when it was every card or a slow pass: a page that seems to load again
  // is a pass over every card (its reason) or one card built anew (the slowest slot).
  const uint32_t began = esphome::millis();
  unsigned drawn = 0;
  uint32_t slowest = 0;
  size_t slowest_index = 0;
  // The steps of the slowest card's paint (swipe_profile's laps, in statics: nothing more on the loop task's stack).
  static uint32_t slowest_steps[swipe_profile::PARTS];
  for (size_t slot = 0; slot < grid.slots(); ++slot) {
    const auto &w = widgets[slot];
    if (w.index >= model.count) continue;
    if (!(all || tiles.test(w.index))) continue;
    const uint32_t from = esphome::millis();
    render_slot(slot);
    ++drawn;
    if (esphome::millis() - from > slowest) {
      slowest = esphome::millis() - from;
      slowest_index = w.index;
      std::copy(std::begin(swipe_profile::slot_steps), std::end(swipe_profile::slot_steps), std::begin(slowest_steps));
    }
  }
  cards_drawn += drawn;
  const uint32_t took = esphome::millis() - began;
  if (all)
    ESP_LOGI("render", "every card drawn: %s, %u cards in %u ms (slowest tile %u, %u ms)", why, drawn, (unsigned) took,
             (unsigned) slowest_index, (unsigned) slowest);
  // In Debug mode a pass of 10 ms already says its slowest card, so a card that drew in 33 ms once and now under 30 is
  // still seen; without it the logger stands at WARN and the line is never written anyway.
  else if (took >= (settings_screen::debug_mode ? 10u : 30u))
    slow_pass_log(drawn, took, slowest_index, slowest, slowest_steps);
  // Kept pages learn nothing here: what they lack follows from the change numbers when they come back (kept_pages.h).
  glass_synced = upto;
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
