// What every keypad of the screen is made of: the digits' font, the look of a key, the dots and their shake when a code
// was wrong. The alarm panel's and a lock tile's keypad draw with it (alarm_panel_lvgl.h), and so does the screen's own
// lock (lock_view.cpp).
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the fonts, the cards' shared helpers). ESPHome also
// includes every header of a component on its own (esphome.h): there this file is empty, which is what
// RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what a code is for, who checks it, and where the keys stand (alarm_panel.h, lock_layout.h).
// What proves it: tests/test_alarm_panel.py, tests/test_glass_lock.py and web/wasm/test_alarm_card.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
inline const lv_font_t *largest_digits(const char *text, int width, int height);

namespace code_pad {
using ui::Rect;

// The digits take the largest digit step that fits a key (looks/shared/digits.yaml), else the card's own.
inline const lv_font_t *digits(const Rect &key) {
  const lv_font_t *font = largest_digits("8", key.w * 6 / 10, key.h * 55 / 100);
  return font ? font : watch_font ? watch_font : detail_font;
}

// A key on a page: a card with its hairline. `line` off where the ground behind it is a colour of its own.
inline kit::Tone key_tone(bool line = true) {
  return {theme::CARD,      theme::KEY,   theme::INK,
          kit::Tone::NEVER, LV_OPA_COVER, line ? kit::Colour(theme::LINE) : kit::NONE};
}

// The dots of a code: one filled per digit typed, a ring for each still to come. `row` is the room they have, in
// whose middle they stand; `dot` the size of one.
struct Dots {
  Rect row;
  int dot = 16;
  unsigned typed = 0, shown = 4;
  kit::Colour full = theme::INK, empty = theme::CARD, ring = theme::TICK;
};

inline void draw_dots(lv_obj_t *room, const Dots &d) {
  if (!room) return;
  lv_obj_clean(room);
  const int gap = alarm_panel::dot_gap(d.dot), row = (int) d.shown * d.dot + ((int) d.shown - 1) * gap;
  const int width = std::max(row, d.row.w);
  lv_obj_set_size(room, width, d.dot);
  lv_obj_set_x(room, d.row.x + (d.row.w - row) / 2 - (width - d.row.w) / 2);
  for (unsigned i = 0; i < d.shown; ++i) {
    auto *dot = kit::box(
        room,
        {{(width - row) / 2 + (int) i * (d.dot + gap), 0, d.dot, d.dot}, i < d.typed ? d.full : d.empty, d.dot / 2});
    if (i >= d.typed) {
      lv_obj_set_style_border_width(dot, std::max(1, d.dot / 7), 0);
      lv_obj_set_style_border_color(dot, d.ring.color(), 0);
      lv_obj_set_style_border_opa(dot, LV_OPA_COVER, 0);
    }
  }
}

// The dots shake a few pixels either way, as a head says no: this code was wrong.
inline int shake_reach = 16;  // a dot wide
inline void shake(lv_obj_t *room, int reach) {
  shake_reach = reach;
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, room);
  lv_anim_set_values(&a, 0, 320);
  lv_anim_set_duration(&a, 320);
  lv_anim_set_exec_cb(&a, [](void *o, int32_t v) {
    lv_obj_set_style_translate_x(
        static_cast<lv_obj_t *>(o),
        v < 320 ? (int32_t) lv_trigo_sin((int16_t) (v * 1080 / 320)) * shake_reach * (320 - v) / 320 / 32767 : 0, 0);
  });
  screen_motion::start(&a);
}
}  // namespace code_pad
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
