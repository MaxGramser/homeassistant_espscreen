// The sun's card: when it rises and when it sets.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What proves it: web/wasm/layout_audit.mjs (every card on every board shape), tools/compare_glass.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
inline void sunrise_paint(lv_obj_t *words, const Tile &t, const CardPart &) {
  label(words, fill(txt::sun_sunrise, "time",
                    screen_text::clock_text(t.extra().sunrise, screen_settings::current.clock_24h != 0)));
}

inline void sunset_paint(lv_obj_t *words, const Tile &t, const CardPart &) {
  label(words, fill(txt::sun_sunset, "time",
                    screen_text::clock_text(t.extra().sunset, screen_settings::current.clock_24h != 0)));
}

inline void render_sun_detail(const CardPage &page) {
  auto &t = page.t;
  const bool large = ui::large();
  const int width = page.width, pad = page.pad, top = page.top;
  const int w = width - 2 * pad, below = top + line_of(detail_font) + ui::px(large ? 10 : 4);
  card_bind(kit::words(detail_root, "", {.x = pad, .y = top, .w = w, .font = detail_font}), t, sunrise_paint);
  card_bind(kit::words(detail_root, "", {.x = pad, .y = below, .w = w, .font = detail_font}), t, sunset_paint);
  card_shaped(t, entity_shape);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
