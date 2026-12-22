// The card of what is run: a script, a scene, a button and an automation. One large round key does what the entity is
// for, with Home Assistant's word for it under it; a script that is running is stopped by the same key, as Home
// Assistant's own dialog offers (more-info-script.ts), and an automation has its switch in the top bar.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: which action runs an entity (tile_controls::run_action), and how a large round key stands
// on its card (hero_key, card_parts_lvgl.h, the lock's too). What proves it: web/wasm/test_run_card.mjs,
// tests/test_tile_controls.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// Whether the key said Cancel when a finger came down on it. A script that ends under that finger makes the key say
// Run: letting go then does nothing, instead of starting what was to be stopped.
inline bool run_key_stops = false;

// Everything on this card that a state changes: the key's colour and icon, and the word under it.
inline void run_key_paint(lv_obj_t *key, const Tile &t, const CardPart &) {
  const bool stops = tile_controls::run_stops(t);
  const theme::Dress dress = theme::state_disc(tile_controls::accent(t), t.available(), stops);
  kit::wear(key,
            {dress.ground, theme::pressed(dress.ground), dress.ink, dress.rim ? kit::Tone::ALWAYS : kit::Tone::NEVER});
  hero_key_face(key, stops ? tile_controls::glyph::STOP : icon_for(t), dress.ink);
}

inline void run_word_paint(lv_obj_t *word, const Tile &t, const CardPart &) {
  label(word, !t.available()                ? tr(txt::ha_unavailable)
              : tile_controls::run_stops(t) ? tr(txt::timer_cancel)
                                            : tile_controls::run_label(t.domain()));
}

inline void run_last_paint(lv_obj_t *line, const Tile &t, const CardPart &) { label(line, last_run_text(t.last_run)); }

// The key, let go: it does what it showed as the finger came down, or nothing when the script ended meanwhile.
inline void run_tap(Tile &t, int) {
  if (run_key_stops != tile_controls::run_stops(t)) return;
  action(run_key_stops ? "script.turn_off" : tile_controls::run_action(t.domain()), t.entity);
}

inline void render_run_detail(const CardPage &page) {
  auto &t = page.t;
  const bool large = ui::large();
  const int width = page.width, height = page.height;
  opened.placed = true;
  const bool automation = t.domain() == Domain::AUTOMATION;
  const lv_font_t *text = large ? detail_font : (control_font ? control_font : detail_font);
  const int gap = ui::px(large ? 12 : 6), pad = overlay_card::pad(), word_h = line_of(text);
  // Below the bar, or below the line under it where the bar has no room for the state.
  const int top = (opened.bar_state ? detail_bar::bottom() : ui::px(large ? 80 : 50) + line_of(detail_font)) + gap,
            bottom = height - ui::px(large ? 18 : 8);
  const int room = width - 2 * pad, w = std::min(room, ui::px(large ? 440 : 300)),
            h = std::min(bottom - top, ui::px(large ? 300 : 190));
  const Rect card{(width - w) / 2, top + (bottom - top - h) / 2, w, h};
  detail_card(card.x, card.y, card.w, card.h);
  // The top bar says when a script, a scene or a button last ran. An automation says there whether it is on, so the
  // last time stands under its key, where the card has the height for it.
  const bool last = automation && hero_key(card, 2 * word_h, 0).d >= ui::touch_min() * 3 / 2;
  const HeroKey k = hero_key(card, (last ? 2 : 1) * word_h, 0);
  auto *key = card_key({.at = {k.cx - k.d / 2, k.cy - k.d / 2, k.d, k.d}, .icon = ""}, {run_tap});
  lv_obj_add_event_cb(
      key,
      [](lv_event_t *) {
        if (const Tile *t = detail_tile()) run_key_stops = tile_controls::run_stops(*t);
      },
      LV_EVENT_PRESSED, nullptr);
  card_bind(key, t, run_key_paint);
  const int inner = ui::px(large ? 10 : 6);
  card_bind(
      kit::words(
          detail_root, "",
          {.x = card.x + inner, .y = k.word_y, .w = card.w - 2 * inner, .font = text, .align = LV_TEXT_ALIGN_CENTER}),
      t, run_word_paint);
  if (last)
    card_bind(kit::words(detail_root, "",
                         {.x = card.x + inner,
                          .y = k.word_y + word_h,
                          .w = card.w - 2 * inner,
                          .font = text,
                          .ink = theme::MUTED,
                          .align = LV_TEXT_ALIGN_CENTER}),
              t, run_last_paint);
  if (automation) power_key(t);
  card_shaped(t, entity_shape);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
