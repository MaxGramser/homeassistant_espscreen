// A finger on the glass, in the screen's coordinates: what it stands on, and whether a page may turn under it.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: tests/test_screen_input.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
namespace touch_input {
// A finger arrived or left: the standby clock, the "back to page 1" clock and the finger itself
// (screen_standby::contact).
SD_GLOBAL std::function<void(bool down)> contact;
// A touchscreen's report in the screen's own coordinates: ESPHome's LvglComponent::rotate_coordinates,
// which already carries the board's quarter turn and the turn the user chose.
SD_GLOBAL std::function<void(int &x, int &y)> to_screen;
// Why no edge swipe may do anything now, or nullptr when one may. Reads what only the YAML knows (a dimmed screen, a
// calibration, an alert).
SD_GLOBAL std::function<const char *()> swipe_blocked;
// What lies over the tiles, or nullptr when they are seen: a page stays where it is under it. Whatever counts as away
// from page 1 (screen_hooks::away) counts here too: a plugin's card, and what a feature brings next.
inline const char *covered() {
  return camera_visible()                                        ? "camera open"
         : settings_screen::visible()                            ? "settings page open"
         : runtime_tiles::card_open() || screen_hooks::is_away() ? "card open"
                                                                 : nullptr;
}

// One page further or back, and draw it.
SD_GLOBAL std::function<void(int target)> turn_page;
// Capacitive edge swipes, resistive LVGL gestures and a board's page keys resolve one target
// here. An edge or excluded page neither glows nor logs a move that did not run, and nothing turns out of sight.
inline bool step_page(int step) {
  if (!navigation_ready() || !shown_page || !turn_page) return false;
  if (lock_view::code_first()) return false;  // a board's own key on a locked screen asks the code, as a tap does
  if (const char *what = covered()) {
    ESP_LOGI("touch", "page swipe ignored: %s", what);
    return false;
  }
  const int target = sequential_page(*shown_page, step);
  if (target == *shown_page) return false;
  ESP_LOGI("touch", "page swipe: page %d -> %d", *shown_page, target);
  swipe_glow(step > 0 ? Edge::right : Edge::left);
  turn_page(target);
  return true;
}

// The same point as the screen draws with, so a band along the glass means the glass and not the panel.
inline void screen_point(int &x, int &y) {
  if (to_screen) to_screen(x, y);
}

// How far a finger that only rests may wander before its lift is no tap, quick or slow.
constexpr int TAP_SLACK_MM = 5;

// Whether the finger came down on a slider or a dial: a drag that starts there is that control's, also in the band
// along an edge (on small glass a lamp's brightness bar reaches down into the bottom one). The camera and other
// views over everything live on the top layer, the rest on the page.
inline bool starts_on_control(int x, int y) {
  lv_point_t point{x, y};
  lv_obj_t *hit = lv_indev_search_obj(lv_layer_top(), &point);
  if (!hit || hit == lv_layer_top()) hit = lv_indev_search_obj(lv_screen_active(), &point);
  for (auto *o = hit; o; o = lv_obj_get_parent(o))
    if (lv_obj_check_type(o, &lv_slider_class) || lv_obj_check_type(o, &lv_arc_class)) return true;
  return false;
}

// Whether the press under way is a drag of a slider or a dial, so LVGL's gesture (a quick flick) leaves it alone: the
// core's captured slider, or any lv_slider or lv_arc that has the press, a plugin's too. Without it a quick drag on a
// plugin's dial was taken for a flick over the tiles and cut off, and only a slow one moved it. What lies in a dial
// without passing its events on (a key in its middle) is its own: a flick over that is still no tap.
inline bool dragging_control() {
  if (captured_slider) return true;
  for (auto *o = lv_indev_get_active_obj(); o; o = lv_obj_get_parent(o)) {
    if (lv_obj_check_type(o, &lv_slider_class) || lv_obj_check_type(o, &lv_arc_class)) return true;
    if (!lv_obj_is_event_bubble(o)) return false;
  }
  return false;
}

// A slow press is a tap too (screen_input::SlowPress). LVGL tells the pointer of each of these before the part under
// the finger, so the rule stands here once and no key has to know of it.
inline void slow_press_event(lv_event_t *e) {
  auto *input = lv_indev_active();
  auto *part = static_cast<lv_obj_t *>(lv_event_get_param(e));
  if (!input || !part) return;
  auto &press = screen_input::slow_press;
  lv_point_t at;
  lv_indev_get_point(input, &at);
  const auto code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) return press.down(at.x, at.y);
  if (code == LV_EVENT_LONG_PRESSED) return press.rests();
  using Lift = screen_input::SlowPress::Lift;
  const auto lift = press.lifts(at.x, at.y, lv_obj_hit_test(part, &at), ui::mm(TAP_SLACK_MM));
  if (lift == Lift::TAP) return;
  lv_indev_stop_processing(input);
  if (lift == Lift::SHORT_TAP) lv_obj_send_event(part, LV_EVENT_SHORT_CLICKED, input);
}

// Every pointer the screen has, each once: a board has one, a test adds its own.
inline void listen() {
  for (auto *input = lv_indev_get_next(nullptr); input; input = lv_indev_get_next(input)) {
    if (lv_indev_get_type(input) != LV_INDEV_TYPE_POINTER) continue;
    lv_indev_remove_event_cb_with_user_data(input, slow_press_event, nullptr);
    for (auto code : {LV_EVENT_PRESSED, LV_EVENT_LONG_PRESSED, LV_EVENT_SHORT_CLICKED, LV_EVENT_CLICKED})
      lv_indev_add_event_cb(input, slow_press_event, code, nullptr);
  }
}

}  // namespace touch_input
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
