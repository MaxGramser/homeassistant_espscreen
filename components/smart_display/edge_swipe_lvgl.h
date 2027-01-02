// The swipe from an edge: where a touch starts, where it goes, and what it asks for when it ends.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: tests/test_screen_input.cpp, tests/test_new_screen_swipe.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// The page dots of the tile pages' bar: a key that opens the Dock on a screen with the module, nothing without it.
inline void page_dots_open(lv_obj_t *number) {
#ifdef SD_MOD_DOCK
  dock::dots_open(number);
#else
  (void) number;
#endif
}

// That key as wide as the dots it shows, so the rest of the bar stays the chevrons'.
inline void page_dots_fit(lv_obj_t *number, int shown) {
#ifdef SD_MOD_DOCK
  dock::dots_fit(number, shown);
#else
  (void) number;
  (void) shown;
#endif
}

// The band at the foot of the glass that the Dock takes where it always stands, and that Dock for the page on the glass
// (place_page). A page built off the glass (warm_page) leaves it alone.
inline int dock_band() {
#ifdef SD_MOD_DOCK
  return dock_layout::band(dock::glass_now());
#else
  return 0;
#endif
}

inline void dock_stand(int page) {
#ifdef SD_MOD_DOCK
  if (!warming) dock::stand(page);
#else
  (void) page;
#endif
}

namespace touch_input {

// The edge swipe of every board, in the touchscreen's own coordinates: where a touch starts, where it goes, and when
// it ends. The capacitive boards feed it from pressed, moved and released below; the resistive ones call these three
// from their own triggers (features/resistive-touch.yaml), where only the top and the bottom band are armed.
// Where and when the touch started, on the glass: the Dock rises from there under the finger.
inline int edge_start_y = 0;
inline uint32_t edge_pressed_ms = 0;
inline void edge_press(int x, int y) {
  int sx = x, sy = y;
  screen_point(sx, sy);
  edge_start_y = sy;
  edge_pressed_ms = lv_tick_get();
  screen_input::edge_swipe.begin(sx, sy, overlay_card::screen_width(), overlay_card::screen_height());
  if (screen_input::edge_swipe.armed() && starts_on_control(sx, sy)) {
    ESP_LOGI("touch", "edge swipe off: the touch starts on a slider");
    screen_input::edge_swipe.end();
  }
}

inline void edge_move(int x, int y) {
  int sx = x, sy = y;
  screen_point(sx, sy);
  using Gesture = screen_input::EdgeSwipe::Gesture;
#ifdef SD_MOD_DOCK
  // The finger that opened the Dock carries it until it lets go.
  if (dock::lifting()) {
    dock::lift_move(sy);
    return;
  }
#endif
  const auto gesture = screen_input::edge_swipe.update(sx, sy);
  if (gesture == Gesture::none) return;
#ifdef SD_MOD_DOCK
  // While the Dock is open a page turns only by a tap in it, and up from the bottom once more goes home: one swipe up
  // shows the Dock, a second one goes further out, as on a tablet. The Dock closes on the way (go_home closes every
  // card).
  if (dock::open() && gesture != Gesture::settings) {
    screen_input::touch_guard.consume();
    if (gesture == Gesture::home) {
      ESP_LOGI("touch", "edge swipe up over the Dock: back home");
      for (auto *indev = lv_indev_get_next(nullptr); indev; indev = lv_indev_get_next(indev))
        lv_indev_wait_release(indev);
      swipe_glow(Edge::bottom);
      if (back_home) back_home();
      else dock::close();
    }
    return;
  }
#endif
  // Up from the bottom and down from the top work wherever the person is, over a card, a camera or the settings page,
  // as on a phone (firmware 0.28.0+). A page turns only over the tiles.
  const bool page = gesture == Gesture::previous || gesture == Gesture::next;
  const char *held = swipe_blocked ? swipe_blocked() : nullptr;
  const char *blocked = !enabled              ? "no runtime tiles"
                        : !swipe_pages        ? "setting off"
                        : captured_slider     ? "a slider is being dragged"
                        : held                ? held
                        : !page               ? nullptr
                        : !navigation_ready() ? "configuration not ready"
                                              : covered();
  if (blocked) {
    ESP_LOGI("touch", "edge swipe ignored: %s", blocked);
    return;
  }
  screen_input::touch_guard.consume();
  for (auto *indev = lv_indev_get_next(nullptr); indev; indev = lv_indev_get_next(indev)) lv_indev_wait_release(indev);
  // Up from the bottom edge closes whatever is open and goes home (firmware 0.2.100+, over everything 0.28.0+), in
  // from a side edge is one page. Either way the edge it came from lights up for a moment, so the gesture is answered
  // before the new page is drawn.
  if (gesture == Gesture::home) {
#ifdef SD_MOD_DOCK
    // Full: up from the bottom opens the dock once the pages are there to show, but only from a page of tiles. Over
    // anything that covers the page (a detail card, a camera, the settings page, a list of effects or of a group, a
    // plugin's card) the swipe is Back alone: it closes that and goes home, and a second swipe up opens the Dock.
    const bool over_page = covered() != nullptr;
    if (over_page) ESP_LOGI("touch", "edge swipe up over an open card: back home, no dock");
    if (!over_page && navigation_ready() && dock::show(true, edge_start_y, sy, edge_pressed_ms)) {
      // No glow: the drawer under the finger is the answer, and a haze fading under it would draw its area anew.
      ESP_LOGI("touch", "edge swipe up: dock");
      return;
    }
#endif
    ESP_LOGI("touch", "edge swipe up: close everything, back home");
    swipe_glow(Edge::bottom);
    if (back_home) back_home();
    return;
  }
  // Down from the top edge opens the settings page (GitHub #133); holding the top bar still does too. Whatever card
  // was open closes first, as it does when the page opens from that hold.
  if (gesture == Gesture::settings) {
    if (settings_screen::visible()) return;
    if (dismiss) dismiss();
    if (settings_screen::may_open && !settings_screen::may_open()) {
      ESP_LOGI("touch", "edge swipe down: settings page may not open");
      return;
    }
    ESP_LOGI("touch", "edge swipe down: settings page");
    settings_screen::open();
    return;
  }
  step_page(gesture == Gesture::next ? 1 : -1);
}

inline void edge_release() {
#ifdef SD_MOD_DOCK
  dock::lift_release();
#endif
  if (screen_input::edge_swipe.armed() && screen_input::edge_swipe.inward() > 0)
    ESP_LOGI("touch", "edge swipe not fired: %d px travelled, %d px across", screen_input::edge_swipe.inward(),
             screen_input::edge_swipe.sideways());
  screen_input::edge_swipe.end();
}

inline void pressed(int x, int y, int id, bool calibrating) {
  if (contact) contact(true);
  pressure_finger(true, false);
  screen_input::touch_guard.begin(esphome::millis(), x, y, id);
  int sx = x, sy = y;
  screen_point(sx, sy);
  edge_press(x, y);
  // Where a finger lands while a code is typed is the code: the log says only that it did.
  if (lock_view::code_asked()) ESP_LOGI("touch", "press on a keypad id=%d", id);
  else ESP_LOGI("touch", "press x=%d y=%d id=%d test=%d screen=%d,%d", x, y, id, calibrating ? 1 : 0, sx, sy);
}

// One contact of one report. Only the contact that started the touch counts.
inline void moved(int x, int y, int id, int state) {
  if (contact) contact(true);
  touched_at = esphome::millis();
  // Trace every sample of an edge touch: the log then shows how often the panel delivers.
  if (screen_input::edge_swipe.armed() && !lock_view::code_asked())
    ESP_LOGI("touch", "swipe id=%d st=%d x=%d y=%d", id, state, x, y);
  // The stray (0, 0) contact (screen_input::GhostTouch) is not where the finger went.
  if (x == 0 && y == 0) return;
  screen_input::touch_guard.update(x, y, id);
  if (id != screen_input::touch_guard.contact()) return;
  // Past a tap's reach it is a drag (a slider, a list, a page swipe): the live tiles give way too.
  pressure_finger(true, screen_input::touch_guard.distance() > ui::touch_min() / 2);
  // Swiping in from an edge ("Swiping between pages"); the tap under the finger is consumed and LVGL waits for the
  // release. LVGL 9.5 sends no PRESSING to the input device, hence the touchscreen trigger.
  edge_move(x, y);
}

inline void released() {
  if (contact) contact(false);
  pressure_finger(false, false);
  touched_at = esphome::millis();
  edge_release();
}
}  // namespace touch_input
// Invalidate contacts and asynchronous views before their old tile records are freed.
inline void cancel_layout_input(bool invalidate_widgets) {
  prepare_cancel();
  screen_input::touch_guard.consume();
  screen_input::edge_swipe.end();
  for (auto *indev = lv_indev_get_next(nullptr); indev; indev = lv_indev_get_next(indev)) lv_indev_wait_release(indev);
  captured_slider = nullptr;
  slider_changed = false;
  active_index = -1;
  if (dismiss) dismiss();
  saver_forget();
  camera_close();
  // Every picture is asked for anew by what the next layout draws; what the store kept for this one goes (forget,
  // below).
  media_card_cover = CoverAsk{};
  tile_pictures_reset();
  history_asked_entity.clear();
  history = History{};
  if (invalidate_widgets) {
    for (auto &w : widgets) {
      w.index = grid.max_tiles();
      w.paint_again();
    }
    // The next layout's cover cards start at their primary control: an index may be another cover's now.
    cover_swapped.fill(0);
    forget_kept();
    if (layout_changed) layout_changed();
  }
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
