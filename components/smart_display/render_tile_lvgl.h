// One tile drawn on its card: its words, then its face or the form its size takes, then its colours.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: when a tile is drawn (redraw_lvgl.h) and where its card stands (place_page_lvgl.h).
// What proves it: tests/test_layout_audit.py, web/wasm/test_kept_colour.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// A slot is another tile on another page: what only the tile before it had goes.
inline void settle_card(Widgets &w, const Tile &t) {
  // A slot that showed a button under a finger stands its parts where they belong again (button_view::press).
  if (w.cap_sink && !t.is_button()) {
    lv_anim_delete(w.tile, nullptr);
    w.cap_sink = 0;
    for (auto *o : {w.circle, w.title, w.value}) lv_obj_set_style_translate_y(o, 0, 0);
  }
  // Only a card that waits for its picture keeps a spinner.
  if (w.loading && !(t.live() || t.is_map() || t.favorite())) lv_obj_add_flag(w.loading, LV_OBJ_FLAG_HIDDEN);
}

// A label whose words roll by when they are wider than their room and stand still when they fit; without the roll they
// end in dots. The mode goes before the words, which LVGL's dots write into. A still glass rolls nothing
// (screen_motion::still(), docs/MOTION.md).
inline void rolling_label(lv_obj_t *o, bool rolls, const std::string &text) {
  if (rolls) marquee(o, true);
  else if (lv_label_get_long_mode(o) != LV_LABEL_LONG_DOT) lv_label_set_long_mode(o, LV_LABEL_LONG_DOT);
  label(o, text);
}

// One card: its words, its form and its colours. Everything reads the model; nothing is created unless the card's own
// parts or its controls change kind.
inline void render_slot(size_t slot) {
  swipe_profile::SlotTimer slot_timer(slot);
  swipe_profile::Lap lap;
  auto &w = widgets[slot];
  if (!w.tile || w.index >= model.count) return;
  // A card in a section whose tiles follow its contrast (docs/PAGES.md "Sections") is painted in the other look: every
  // role it asks for while it is drawn comes in that look, and what it takes from the shared paints is set on it in
  // that look once it is drawn. Without sections it is the screen's (docs/THEME.md "A card's look").
  CardScope look(w);
  const auto &t = model.tiles[w.index];
  settle_card(w, t);
  w.face = face_for(w, t);
  const CardForm form = card_form(w, t);
  const TileLine line = tile_line(t, w.index, form.panel);
  rolling_label(w.title, t.name_scroll && !screen_motion::still(),
                t.name.empty() ? (t.is_button() ? std::string() : t.entity) : t.name);
  label(w.icon, icon_for(t));
  rolling_label(w.value, line_rolls(t), line.text);
  // Only a thermostat with controls takes a tap on its circle (climate_circle_event), and only while its power key can
  // do something (climate_power); every other card's circle is part of the card and the card's own tap.
  const bool circle_taps = form.panel && tile_controls::thermostat(t) &&
                           tile_controls::climate_power(t) != tile_controls::ClimatePower::NONE;
  if (circle_taps) lv_obj_add_flag(w.circle, LV_OBJ_FLAG_CLICKABLE);
  else lv_obj_remove_flag(w.circle, LV_OBJ_FLAG_CLICKABLE);
  lap(swipe_profile::TEXT);

  // The room, which the look's compact class makes a little larger for a card that is all picture or number.
  if (!ui::large()) pad_vertical(w.tile, w.face || form.watch || form.graph ? 2 : 4);
  // A big value that stepped up to the setpoint's digits (layout_value) keeps them until that form decides again, so a
  // card is not restyled twice a render. Only a card of that form: a full card never decides again, and kept the digits
  // of what its cell showed before, 30 px too tall, its value under the card (the layout audit on the 3.5-inch,
  // 2026-11-16; a redraw between two layouts used to hide it).
  const bool keeps_digits =
      form.watch && !w.full && setpoint_font && lv_obj_get_style_text_font(w.value, LV_PART_MAIN) == setpoint_font;
  if (!keeps_digits) set_font(w.value, form.watch && watch_value_font ? watch_value_font : w.value_font);
  // The line is one line high; its size comes from its style, not from a layout pass.
  lv_obj_set_height(w.value, line_height(w.value));
  const CardRoom room{content_width(w), content_height(w)};
  lap(swipe_profile::LAYOUT);
  w.busy_drawn = t.loading(esphome::millis()) && !t.builtin();
  // A light drawn as its glow stands where the finger left it: no sheet over it, which would take the next finger too.
  set_busy(w, w.busy_drawn && !(w.face && w.face->busy_itself));
  lap(swipe_profile::BUSY);

  for (auto *o : {w.title, w.value, w.circle, w.unit}) set_hidden(o, w.face != nullptr);
  if (!w.key) set_hidden(w.icon, false);  // a key that showed a value hid its icon
  if (w.face) {
    lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
    hide_panel(w);
    if (w.picture) lv_obj_add_flag(w.picture, LV_OBJ_FLAG_HIDDEN);
    // The hidden name back to the card's own font and alignment, so nothing of the card the slot showed before (a
    // centred tall card) stays on it for the next tile to inherit (firmware 0.3.2).
    set_font(w.title, w.title_font);
    set_text_align(w.title, LV_TEXT_ALIGN_LEFT);
    set_text_align(w.value, LV_TEXT_ALIGN_LEFT);
    w.face->render(w, t, {room.width, room.height, line.text});
    lap(swipe_profile::CUSTOM);
  } else {
    lay_out(w, t, form, line, room);
    lap(swipe_profile::GEOMETRY);
  }
  paint_card(slot, w, t);
  lap(swipe_profile::PALETTE);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
