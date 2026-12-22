#pragma once
// Direction of display-only text (docs/TRANSLATING.md, "Hebrew text"). The screen's stored and transmitted strings
// stay in logical Unicode order. The root and layers provide the inherited style; LVGL resolves AUTO for text
// without mirroring flex/grid geometry (only an explicit RTL base direction mirrors those layouts).
// The preview has every language at runtime; a physical screen builds LV_USE_BIDI only for Hebrew.
#include <lvgl.h>
#include <cstring>
#include "screen_text.h"
#include "screen_text_runs.h"

namespace screen_text_direction {
inline void apply(lv_obj_t *root) {
#if LV_USE_BIDI
  if (root) {
    const auto dir = screen_text::right_to_left(screen_text::LANGUAGE) ? LV_BASE_DIR_AUTO : LV_BASE_DIR_LTR;
    lv_obj_set_style_base_dir(root, dir, LV_PART_MAIN);
  }
#else
  (void) root;
#endif
}

inline void apply_layers() {
#if LV_USE_BIDI
  apply(lv_layer_bottom());
  apply(lv_layer_top());
  apply(lv_layer_sys());
#endif
}

// Mark only display copies, never values used in commands or editable controls.
inline void label(lv_obj_t *obj, const char *text, bool force = false) {
  if (!text) return;
#if LV_USE_BIDI
  if (screen_text::right_to_left(screen_text::LANGUAGE) && screen_text_runs::has_hebrew(text)) {
    const auto marked = screen_text_runs::mark_ltr_runs(text);
    if (force || marked != lv_label_get_text(obj)) lv_label_set_text(obj, marked.c_str());
    return;
  }
#endif
  if (force || std::strcmp(text, lv_label_get_text(obj)) != 0) lv_label_set_text(obj, text);
}
inline void label(lv_obj_t *obj, const std::string &text, bool force = false) {
  label(obj, text.c_str(), force);
}

// Text painted by a card directly is not a widget and does not inherit the root's style.
inline void draw(lv_draw_label_dsc_t &dsc) {
#if LV_USE_BIDI
  if (screen_text::right_to_left(screen_text::LANGUAGE) && !dsc.has_bided)
    dsc.bidi_dir = LV_BASE_DIR_AUTO;
#else
  (void) dsc;
#endif
}
}  // namespace screen_text_direction
