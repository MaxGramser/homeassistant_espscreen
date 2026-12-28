// A timer's card: whether it runs, and its two keys. The time left counts in the top bar.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: web/wasm/layout_audit.mjs (every card on every board shape), tools/compare_glass.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
inline const char *timer_says(const Tile &t) {
  if (t.refused_at) return refused_words(t);
  return tr(t.state == "active" ? txt::timer_running : t.state == "paused" ? txt::timer_paused : txt::timer_stopped);
}

inline const char *timer_key_says(const Tile &t) {
  return tr(t.state == "active" ? txt::timer_pause : txt::timer_start);
}

inline void timer_start_pause(Tile &t, int) { command(t, t.state == "active" ? "timer.pause" : "timer.start"); }
inline void timer_cancel(Tile &t, int) { command(t, "timer.cancel"); }
// The words follow the timer in place (docs/CARD_PARTS.md): running, paused or stopped, and Pause or Start.
inline void render_timer_detail(const CardPage &page) {
  auto &t = page.t;
  const bool large = ui::large();
  const int width = page.width, pad = page.pad, top = page.top;
  const int gap = ui::px(large ? 12 : 6), w = (width - 2 * pad - gap) / 2, h = kit::main_key(),
            y = top + ui::px(large ? 50 : 30);
  card_bind(kit::words(detail_root, "", {.x = pad, .y = top, .w = width - 2 * pad, .font = detail_font}), t,
            [](lv_obj_t *words, const Tile &t, const CardPart &) { label(words, timer_says(t)); });
  auto *start = card_key({.at = {pad, y, w, h}, .words = timer_key_says(t), .tone = kit::ACCENT},
                         {timer_start_pause, 0, When::WISH});
  card_bind(start, t, [](lv_obj_t *key, const Tile &t, const CardPart &) { label(kit::face(key), timer_key_says(t)); });
  card_key({.at = {pad + w + gap, y, w, h}, .words = tr(txt::timer_cancel), .tone = kit::LINED},
           {timer_cancel, 0, When::WISH});
  card_shaped(t, entity_shape);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
