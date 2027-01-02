// Pages prepared ahead: built off the glass while nobody uses the screen, so a turn finds them ready.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: tests/test_kept_pages.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- Pages prepared ahead (firmware 0.3.2+) ----
// A page is built off the glass in one pass: its set of cards takes the glass's place with LVGL's invalidation off, is
// laid out by the grid (a hidden card gets no size, lv_grid.c skips LV_OBJ_FLAG_HIDDEN) and drawn into its objects,
// and goes back onto the shelf before anything reaches the panel. The glass keeps showing what it showed; the page on
// it gets its own cards back untouched. Its cards ask for no pictures (`warming`): a cover is fetched ahead later.
inline bool camera_visible();
inline bool card_open();
// Whether a kept page lacks a change: one of its tiles, everything or the time took a number after its cards were
// drawn.
inline bool page_behind(int page, const std::array<Placement, TILES_MAX> &placement) {
  const size_t at = shelf.held(page);
  if (at == kept_pages::NONE) return false;
  const uint32_t synced = shelf.entries[at].synced;
  if (changes.all_after(synced)) return true;
  for (size_t i = 0; i < model.count; ++i)
    if (placement[i].page == page && changes.tile_after(i, synced)) return true;
  return false;
}

// Builds `page` off the glass, or brings its kept cards up to date (only the ones behind are drawn).
inline bool warm_page(int page) {
  if (applied_page < 0 || page == applied_page || !room_label) return false;
  auto *display = lv_display_get_default();
  const int glass = applied_page;
  lv_display_enable_invalidation(display, false);
  warming = true;
  const auto visit = keep_page(page, glass_synced);
  if (visit.entry != kept_pages::NONE) {
    applied_page = place_page(page, visit.kept);
    const bool all = !visit.kept || changes.all_after(visit.synced);
    for (size_t slot = 0; slot < grid.slots(); ++slot) {
      const auto &w = widgets[slot];
      if (w.tile && w.index < model.count && (all || changes.tile_after(w.index, visit.synced))) render_slot(slot);
    }
    if (preparing.active)
      for (size_t slot = 0; slot < grid.slots(); ++slot) glyph_flash::ahead(widgets[slot].tile);
    keep_page(glass, changes.last);  // the glass's own cards come back; the page stays on the shelf, drawn up to now
    applied_page = place_page(glass, true);
  }
  warming = false;
  lv_display_enable_invalidation(display, true);
  // The page bar was set for the other page and back: drawn again, the rest of the glass never changed. Its own keys,
  // never their parent: that is the whole screen, and a freshen drew the whole glass again each time (300 ms on a
  // 10-inch, and the sound that played meanwhile stuttered).
  for (lv_obj_t *part : {nav_prev, nav_next, nav_number})
    if (part) lv_obj_invalidate(part);
  return visit.entry != kept_pages::NONE;
}

// The next page to work on: first one that is neither on the glass nor kept (while there is room to keep it), then,
// unless `build_only`, a kept page that is behind, in turn so no page waits on a busy one.
inline int prepare_cursor = 0;
inline int next_to_prepare(bool build_only) {
  const int pages = (int) page_count();
  // While a page with a lock is on the glass none is built: its cards must not land on the shelf.
  if (applied_page < 0 || pages < 2 || lock_view::page_locks(applied_page)) return -1;
  if (shelf.pages() < kept_capacity())
    for (int page = 0; page < pages; ++page)
      if (page != applied_page && !shelf.keeps(page) && !lock_view::page_locks(page)) return page;
  if (build_only) return -1;
  std::array<Placement, TILES_MAX> placement;
  place(model, placement);
  for (int k = 0; k < pages; ++k) {
    const int page = (prepare_cursor + k) % pages;
    if (page != applied_page && page_behind(page, placement)) {
      prepare_cursor = page + 1;
      return page;
    }
  }
  return -1;
}

inline int next_to_prepare() { return next_to_prepare(false); }
// In the background a page is worked on only while nobody uses the screen: no finger for a moment, the pages standing
// still, no card, camera or slider in use. Building one takes 70 to 250 ms of the loop on an S3 (2026-09-26), bringing
// one up to date less; a kept page is brought up to date at most once a second, so a sensor that changes every second
// keeps the loop free most of the time.
constexpr uint32_t PREPARE_QUIET_MS = 1500;  // before a page is built in the background
constexpr uint32_t FRESHEN_QUIET_MS = 3000;  // before a kept page is brought up to date
constexpr uint32_t FRESHEN_GAP_MS = 1000;    // between two kept pages brought up to date
// The "Preparing pages" screen stays at most this long after the last page is built, while the data ESP Screens sends
// after a layout (a graph's history, a player's details) lands on the cards it belongs to.
constexpr uint32_t SETTLE_MAX_MS = 3000;
inline bool prepare_idle(uint32_t now, uint32_t quiet) {
  if (captured_slider || card_open() || camera_visible()) return false;
  if (!camera_view::settled(now, last_turn_ms) || now - touched_at < quiet) return false;
  auto *input = lv_indev_get_next(nullptr);
  return !(input && lv_indev_get_state(input) == LV_INDEV_STATE_PRESSED);
}

inline uint32_t prepare_built_at = 0, last_freshen = 0;
inline void prepare_done() {
  const bool shown = preparing.foreground;
  preparing.active = preparing.foreground = false;
  // A glass of ink printed nothing of the pages being built (prepare_start): the first page is one whole print.
  glass_moment::whole(esphome::millis());
  glass_moment::hold(false, esphome::millis());
  if (preparing.timer) lv_timer_set_period(preparing.timer, 300);  // from now on: kept pages up to date, when idle
  ESP_LOGI("kept", "pages prepared: %u of %u, PSRAM free %u B", preparing.done, preparing.total,
           (unsigned) psram_free());
  // The render takes the "Preparing pages" screen away; the header alone, as nothing on the cards changed.
  if (shown) refresh_header_only();
}

inline void prepare_step(lv_timer_t *) {
  if (protocol_problem != ProtocolProblem::none || !transfer.whole(model.ready())) return;
  const uint32_t now = esphome::millis();
  int page = next_to_prepare(true);
  if (page >= 0) {
    if (!preparing.foreground && !prepare_idle(now, PREPARE_QUIET_MS)) return;
    warm_page(page);
    ++preparing.done;
    ESP_LOGI("kept", "page %d prepared in %u ms (%u of %u)", page + 1, (unsigned) (esphome::millis() - now),
             preparing.done, preparing.total);
    if (preparing.foreground) prepare_status();
    return;
  }
  if (preparing.foreground) {
    // Every page is built: bring up to date what the data after the layout changed, for a moment at most.
    if (!prepare_built_at) prepare_built_at = now;
    page = next_to_prepare();
    if (page < 0 || now - prepare_built_at > SETTLE_MAX_MS) {
      prepare_done();
      return;
    }
    warm_page(page);
    ESP_LOGD("kept", "page %d brought up to date in %u ms", page + 1, (unsigned) (esphome::millis() - now));
    return;
  }
  if (preparing.active) prepare_done();
  if (now - last_freshen < FRESHEN_GAP_MS || !prepare_idle(now, FRESHEN_QUIET_MS)) return;
  page = next_to_prepare();
  if (page < 0) return;
  warm_page(page);
  last_freshen = esphome::millis();
  ESP_LOGD("kept", "page %d brought up to date in %u ms", page + 1, (unsigned) (last_freshen - now));
}

// A layout was applied: build its other pages under the "Preparing pages" screen, which goes the moment they are
// ready, so the glass shows the loading screen and then the finished layout and nothing in between (every layout;
// before, only the first since the start was, and a save in the editor flickered). From then on
// kept pages are brought up to date while the screen is idle. A board that keeps no pages (the CYD) builds each page
// when it is shown, as before.
inline void prepare_start() {
  const unsigned pages = page_count();
  if (!room_label || applied_page < 0 || pages < 2 || !kept_capacity()) return;
  preparing.active = true;
  preparing.foreground = true;
  // A glass of ink waits with printing until the pages stand (paper_print.h: a hold ends by itself after a while).
  glass_moment::hold(true, esphome::millis());
  glyph_flash::layout();
  preparing.done = 0;
  preparing.total = pages - 1;
  prepare_built_at = 0;
  if (!preparing.timer) preparing.timer = lv_timer_create(prepare_step, 10, nullptr);
  lv_timer_set_period(preparing.timer, 10);
  lv_timer_reset(preparing.timer);
  ESP_LOGI("kept", "preparing %u pages before the first page opens", preparing.total);
  prepare_status();
}

// Another layout is on its way: its pages are built once it is complete (prepare_start).
inline void prepare_cancel() {
  preparing.active = preparing.foreground = false;
  glass_moment::hold(false, esphome::millis());
  if (preparing.timer) lv_timer_set_period(preparing.timer, 300);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
