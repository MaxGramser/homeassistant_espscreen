// The one sign that a tile waits: its icon breathes, softly, until something is heard of what a finger asked for
// (docs/OPTIMISTIC.md, "The wait"). The value stands where the finger left it and every key keeps working, so nothing
// covers the tile. A glass of ink does not move and says it in words (tile_line_lvgl.h).
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: how long a wait may take (optimistic.h, runtime_model.h) and what happens after it.
// What proves it: web/wasm/test_slow_lamp.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
namespace wait_sign {
// Down and up again take 1.6 s, the pace of a breath at rest; at its lowest the icon is still read at a glance.
constexpr uint32_t HALF = 800, SETTLE = 200;
constexpr lv_opa_t LOW = LV_OPA_40;

inline void breathe(void *part, int32_t opa) { lv_obj_set_style_opa(static_cast<lv_obj_t *>(part), (lv_opa_t) opa, 0); }
// The same on the way out: another function, so a breath that ends is told from one that goes on.
inline void settle(void *part, int32_t opa) { breathe(part, opa); }

inline lv_anim_t motion(lv_obj_t *part, lv_anim_exec_xcb_t step, int32_t from, int32_t to, uint32_t ms) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, part);
  lv_anim_set_exec_cb(&a, step);
  lv_anim_set_values(&a, from, to);
  lv_anim_set_duration(&a, ms);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
  return a;
}

// Called as often as a tile is drawn: a breath goes on where it was, and one that ends rises to the whole colour.
inline void show(lv_obj_t *part, bool on) {
  if (!part || screen_motion::still()) return;
  const bool breathing = lv_anim_get(part, breathe) != nullptr;
  if (on == breathing) return;
  if (on) {
    lv_anim_delete(part, settle);
    lv_anim_t a = motion(part, breathe, LV_OPA_COVER, LOW, HALF);
    lv_anim_set_reverse_duration(&a, HALF);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    screen_motion::start(&a);
    return;
  }
  lv_anim_delete(part, breathe);
  lv_anim_t a = motion(part, settle, lv_obj_get_style_opa(part, LV_PART_MAIN), LV_OPA_COVER, SETTLE);
  lv_anim_set_completed_cb(
      &a, [](lv_anim_t *done) { lv_obj_remove_local_style_prop(static_cast<lv_obj_t *>(done->var), LV_STYLE_OPA, 0); });
  screen_motion::start(&a);
}
}  // namespace wait_sign

// Whether a tile shows that it waits: a wish nothing was heard of for a second, or an action that has no value to show
// (a scene, a robot sent home) and is as long without a word.
inline bool tile_waits(const Tile &t, uint32_t now) {
  return !t.builtin() && (t.loading(now) || wish_slow(t.entity, now));
}

// The words of it on a glass that keeps still.
inline bool says_wait(const Tile &t) { return screen_motion::still() && tile_waits(t, esphome::millis()); }

// The part of a card that breathes: its icon's circle, or the picture in its place; a key's icon; what a tile that
// draws itself names (TileFace::waits), or all it draws.
inline lv_obj_t *wait_part(const Widgets &w) {
  if (w.face) return w.face->waits ? w.face->waits(w) : w.extra;
  if (w.key) return w.icon;
  return w.picture && !lv_obj_has_flag(w.picture, LV_OBJ_FLAG_HIDDEN) ? w.picture : w.circle;
}

inline void show_wait(Widgets &w) {
  auto *part = w.waits ? wait_part(w) : nullptr;
  if (w.breathes && w.breathes != part) wait_sign::show(w.breathes, false);
  w.breathes = part;
  wait_sign::show(part, true);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
