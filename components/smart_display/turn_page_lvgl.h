// One page to the next: a turn, the way back, and a page bar that comes or goes.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: which finger asked for it (edge_swipe_lvgl.h).
// What proves it: tests/test_new_screen_swipe.py, web/wasm/test_page_keys.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// A page switch lands whole (firmware 0.2.93+): the swipe pass places the new page (page number,
// card widths) and draws every one of its cards before the loop goes on, so the refresh after it
// puts the complete page on the glass in one frame, and the old page stays there until then. Up to
// firmware 0.2.92 the first frame showed every card as an empty skeleton and the refreshes after it
// filled two cards each, which read as a page being built up in front of you. The whole pass is
// about 60 ms of CPU on the Guition and 30 ms on the CYD (docs/SWIPE_PROFILE.md): cheaper to wait
// for than to watch. Keepalives and re-packing on the same page draw at once. Nothing is allocated.
inline void show_page(int &page, lv_obj_t *previous, lv_obj_t *next, lv_obj_t *number) {
  // The tile pages' bar is declared in the core and dressed by the pager every page shares (page_bar.h): the press
  // patch, and the chevrons' ink on the tiles' margin.
  if (!nav_prev) {
    page_bar::patch(previous);
    page_bar::patch(next);
  }
  if (!nav_prev) {
    page_bar::align(previous, true, grid_margin);
    page_bar::align(next, false, grid_margin);
  }
  nav_prev = previous;
  nav_next = next;
  nav_number = number;
  shown_page = &page;
  if (!nav_back_label && previous) {
    nav_back_label = lv_label_create(previous);
    lv_obj_set_clickable(nav_back_label, false);
    set_color(nav_back_label, LV_STYLE_TEXT_COLOR, theme::color(theme::INK));
  }
  int requested = page;
  page = std::clamp(page, 0, int(page_count()) - 1);
  // A swipe past the first or last page: the page on screen is already right, so nothing is
  // drawn again. A layout change always lands in range or on a different page.
  if (requested != page && page == applied_page) return;
  // Another page takes the glass, whoever turned it (a finger, a key, Home Assistant, Back to page 1 by itself). On a
  // glass of ink that is one whole print: printed as a part, the page before still shows in this one.
  if (applied_page >= 0 && page != applied_page) glass_moment::whole(esphome::millis());
#ifdef SD_MOD_SCENE_TILES
  scene_tiles::turned();
#endif
  if (applied_page < 0 || page == applied_page || !room_label) {
    apply_page(page);
    return;
  }
  swipe_profile::begin(applied_page, page);
  swipe_profile::FillTimer timer;
  last_turn_ms = esphome::millis();
  live_tiles_halt();  // a live tile's picture never stays where its card left
  // A page with a lock is never kept on the shelf: it is built each time it opens, and nothing of it stays behind.
  if (lock_view::page_locks(page) || lock_view::page_locks(applied_page)) {
    shelf.leave(page);
    apply_page(page);
    swipe_profile::content_complete();
    return;
  }
  const auto kept = keep_page(page, glass_synced);
  applied_page = place_page(page, kept.kept);
  // A page with a title of its own carries it into the top bar with the same frame as its tiles, not a tick later.
  // The bar is measured again in that same frame (firmware 0.2.102): a name is given to a label that still has the
  // width of the page before it, so a longer name would stand there in dots until the next render said otherwise.
  if (room_label && model.configured && model.ready() && ha_connected() && feed_alive()) {
    name_label(room_label, model.title_of(applied_page));
    render_header();
  }
  // Every card of the page, in this pass: the refresh that follows shows them together. A kept page draws only the
  // cards whose tile changed while it was away; after a minute (or a display setting) they all follow a frame later.
  const bool all = !kept.kept || changes.all_after(kept.synced);
  for (size_t slot = 0; slot < grid.slots(); ++slot) {
    const auto &w = widgets[slot];
    if (w.tile && w.index < model.count && (all || changes.tile_after(w.index, kept.synced))) render_slot(slot);
  }
  glass_synced = changes.last;
  swipe_profile::content_complete();
}

// A navigation tile (screen.page, firmware 0.2.62+): the page it names, kept within the pages the screen has.
inline void go_to_page(int page, bool remember) {
  if (!shown_page || !nav_number) return;
  if (!navigation_ready()) return;
  const int target = std::clamp(page, 0, int(page_count()) - 1);
  if (remember) navigation_history.push(model.page_data, *shown_page, target);
  else navigation_history.clear();
  *shown_page = target;
  show_page(*shown_page, nav_prev, nav_next, nav_number);
}

inline void go_back() {
  if (!shown_page || !nav_number || !navigation_ready()) return;
  *shown_page = navigation_history.pop(model.page_data, *shown_page);
  show_page(*shown_page, nav_prev, nav_next, nav_number);
}

// Page buttons or Dock always visible changed: the same page again, with what stands at its foot and the cards in their
// new places. Every card, kept ones too, is measured anew for the room that leaves.
inline void foot_changed() {
  if (!shown_page || !nav_number || applied_page < 0 || applied_foot == foot_wanted()) return;
  each_card([](Widgets &w) {
    w.paint_again();
    w.panel_dirty = true;
  });
  apply_page(applied_page);
}

// Loop pages changed: the chevrons of the page on the glass say so at once.
inline void loop_pages_changed() {
  if (!shown_page || !nav_number || applied_page < 0 || applied_loop == (settings_screen::loop_pages != 0)) return;
  show_page_keys(applied_page, applied_foot == Foot::BAR && model.page_data.detail(applied_page));
}

#ifdef SWIPE_PROFILE
inline unsigned swipe_test_left = 0, swipe_test_back = 0;
inline bool swipe_test_returning = false;
inline lv_timer_t *swipe_test_timer = nullptr;
inline void swipe_test_step(lv_timer_t *timer) {
  if (!shown_page || !swipe_test_left || page_count() < 2) {
    lv_timer_pause(timer);
    swipe_test_left = 0;
    ESP_LOGI("swipe_prof", "swipe test finished");
    return;
  }
  int pages = page_count(), from = *shown_page;
  *shown_page = swipe_test_returning ? from - 1 : (from + 1 < pages ? from + 1 : 0);
  if (*shown_page < 0) *shown_page = pages - 1;
  show_page(*shown_page, nav_prev, nav_next, nav_number);
  if (swipe_test_back && !swipe_test_returning) {
    swipe_test_returning = true;
    lv_timer_set_period(timer, swipe_test_back);
    return;
  }
  swipe_test_returning = false;
  --swipe_test_left;
  lv_timer_set_period(timer,
                      lv_timer_get_user_data(timer) ? (uint32_t) (uintptr_t) lv_timer_get_user_data(timer) : 1200);
}

inline void swipe_test(unsigned count, unsigned interval_ms, unsigned back_ms) {
  swipe_test_left = std::min(count, 200u);
  swipe_test_back = back_ms;
  swipe_test_returning = false;
  interval_ms = std::clamp(interval_ms, 200u, 10000u);
  if (!swipe_test_timer)
    swipe_test_timer = lv_timer_create(swipe_test_step, interval_ms, (void *) (uintptr_t) interval_ms);
  lv_timer_set_user_data(swipe_test_timer, (void *) (uintptr_t) interval_ms);
  lv_timer_set_period(swipe_test_timer, interval_ms);
  lv_timer_reset(swipe_test_timer);
  lv_timer_resume(swipe_test_timer);
  ESP_LOGI("swipe_prof", "swipe test: %u page switches every %u ms, back after %u ms", swipe_test_left, interval_ms,
           back_ms);
}
#endif
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
