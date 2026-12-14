// The views that fill the glass by themselves, tied to its owner (glass_owner.h): who hides and shows which, and the
// rest the glass takes when another one comes under a finger.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: which view goes before which, and when one comes back, which is glass_owner.h's.
// What proves it: tests/test_glass_owner.py (the wiring), tools/render/run.py guition --only owner (on the firmware).
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {

// The glass takes no touch for `ms`: a sheet over everything, on LVGL's system layer, which nobody sees and which takes
// every press. The finger that is down now lets go for nothing, and so does one that came down on the sheet.
inline lv_obj_t *glass_rest_sheet = nullptr;
inline lv_timer_t *glass_rest_timer = nullptr;
inline void glass_fingers_let_go() {
  for (auto *indev = lv_indev_get_next(nullptr); indev; indev = lv_indev_get_next(indev))
    if (lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED) lv_indev_wait_release(indev);
}
inline void glass_rest(uint32_t ms) {
  screen_input::touch_guard.consume();
  screen_input::edge_swipe.end();
  glass_fingers_let_go();
  if (!glass_rest_sheet) {
    glass_rest_sheet = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(glass_rest_sheet);
    lv_obj_set_size(glass_rest_sheet, lv_pct(100), lv_pct(100));
    lv_obj_remove_flag(glass_rest_sheet, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(glass_rest_sheet, LV_OBJ_FLAG_CLICKABLE);
  }
  if (glass_rest_timer) lv_timer_delete(glass_rest_timer);
  glass_rest_timer = lv_timer_create([](lv_timer_t *timer) {
    glass_fingers_let_go();
    if (glass_rest_sheet) lv_obj_delete(glass_rest_sheet);
    glass_rest_sheet = nullptr;
    glass_rest_timer = nullptr;
    lv_timer_delete(timer);
  }, ms, nullptr);
}

// Once at boot (packages/core.yaml), before any view can come.
inline void glass_owner_bind() {
  using glass_owner::View;
  auto &owner = glass_owner::the();
  const auto turns = [&owner](View view, void (*turn)(bool)) { owner.turn[static_cast<int>(view)] = turn; };
  turns(View::ALERT, [](bool on) { alert_life::the().turn(on); });
  turns(View::POPUP, [](bool on) { plugin_host::popup_turn(on); });
  turns(View::CAMERA, full_view_turn);
#ifdef SD_MOD_DOORBELL
  turns(View::DOORBELL, full_view_turn);
#endif
#ifdef SD_MOD_CALL
  turns(View::CALL, call::turn);
  turns(View::LIST, call::turn_list);
#endif
  // The alarm's card has no turn: nothing goes before it.
  owner.came = [](uint32_t ms) {
#ifdef SD_MOD_DOCK
    dock::close();  // a drawer someone pulled up goes; it would lie over the view
#endif
    glass_rest(ms);
  };
  owner.log = [](const char *line) { ESP_LOGI("glass", "%s", line); };
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
