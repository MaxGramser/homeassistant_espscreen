// An update coming in, over everything.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: tests/test_glass_owner.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// An update coming in, over everything (ota_status.h): drawn at once, since ESPHome's update loop holds LVGL's own. It
// stands on LVGL's top layer, over the screensaver, a card and the settings page, and the screen wakes for it first
// (ota_status::wake): an update that ran under a screensaver showed nothing until the screen restarted.
inline lv_obj_t *ota_panel = nullptr, *ota_label = nullptr;
inline void ota_forget() {
  if (ota_panel) lv_obj_delete(ota_panel);
  ota_panel = ota_label = nullptr;
}
inline void ota_draw() {
  const auto &p = ota_status::now;
  if (p.phase == ota_status::Phase::none) { ota_forget(); return; }
  if (!ota_panel) {
    if (ota_status::wake) ota_status::wake();
    ota_panel = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(ota_panel);
    lv_obj_set_size(ota_panel, lv_pct(100), lv_pct(100));
    lv_obj_remove_flag(ota_panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ota_panel, LV_OBJ_FLAG_CLICKABLE);  // nothing under it takes a tap meanwhile
    lv_obj_set_style_bg_color(ota_panel, theme::color(theme::PAGE), 0);
    lv_obj_set_style_bg_opa(ota_panel, LV_OPA_COVER, 0);
    ota_label = lv_label_create(ota_panel);
    lv_obj_add_style(ota_label, theme::style(theme::Paint::ink), 0);
    if (watch_font) lv_obj_set_style_text_font(ota_label, watch_font, 0);
    lv_obj_set_style_text_align(ota_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(ota_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(ota_label, lv_pct(86));
    lv_obj_center(ota_label);
  }
  lv_obj_move_foreground(ota_panel);
  const std::string text = p.phase == ota_status::Phase::done ? std::string(tr(txt::status_update_restart))
                         : p.phase == ota_status::Phase::failed ? std::string(tr(txt::status_update_failed))
                         : fill(txt::status_updating, "percent", screen_text::percent(p.percent));
  lv_label_set_text(ota_label, text.c_str());
  lv_refr_now(nullptr);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
