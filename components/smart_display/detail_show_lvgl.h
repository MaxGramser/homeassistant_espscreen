// The open card: built when it opens, painted when its entity changes, its back key and its end. The same for every
// kind.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: any one kind of card (card_kinds_lvgl.h has a row for each).
// What proves it: tests/test_optimistic_rule.py (a change paints before it builds), web/wasm/test_top_bar_cards.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// The page behind every card and the card's own root, on the glass and empty.
// The backdrop covers the page; the card itself is only as wide as a hand spans (overlay_card). LVGL looks on under an
// overlay that takes no press: a tap in the room a card leaves reached the tiles and the page keys behind it, so a miss
// beside the range keys turned the page under the open card (firmware 0.2.82).
inline void card_stage() {
  if (!detail_root) {
    detail_backdrop = kit::page(lv_screen_active(), theme::PAGE);
    detail_root = kit::room(lv_screen_active(), {0, 0, lv_pct(100), lv_pct(100)});
    lv_obj_add_flag(detail_root, LV_OBJ_FLAG_CLICKABLE);
  }
  // What pointed into the card of before goes before its objects do.
  ++card_builds;
  card_keys.clear();
  card_parts.clear();
  card_shape_of = nullptr;
  card_blocked = false;
  opened = {};
  for (const auto &kind : CARD_KINDS)
    if (kind.forget) kind.forget();
  lv_obj_clean(detail_root);
  for (auto *o : {detail_backdrop, detail_root}) {
    lv_obj_set_style_bg_color(o, theme::color(theme::PAGE), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(o);
  }
  lv_obj_set_style_bg_grad_dir(detail_root, LV_GRAD_DIR_NONE, 0);
}

// The state under the name in the top bar's capsule where both lines fit it (detail_bar::state_line), else on a line of
// its own below the bar.
inline void card_state_line(const CardPage &page) {
  const std::string state = screen_text::with_unit(card_status(page.t), page.t.unit);
  opened.bar_state = detail_bar::state_line(detail_root, page.bar, detail_font);
  opened.status = opened.bar_state;
  if (opened.status) label(opened.status, state);
  else
    opened.status = kit::words(detail_root, state,
                               {.x = page.pad,
                                .y = ui::px(ui::large() ? 80 : 50),
                                .w = page.width - 2 * page.pad,
                                .font = detail_font,
                                .ink = theme::MUTED,
                                .align = LV_TEXT_ALIGN_CENTER});
  card_bind(opened.status, page.t, detail_status_paint);
}

inline void show_detail(unsigned index) {
  if (index >= model.count && index != SENSOR_DETAIL) return;
  Tile &t = index == SENSOR_DETAIL ? detail_sensor : model.tiles[index];
  const CardKind &kind = card_kind(t);
  // Another tile's card: a keypad left open for an alarm does not come back with it.
  if (alarm_pad.open && t.entity != alarm_pad.entity) alarm_close_pad();
  if (!detail_shown() || detail_index != index) {
    // It takes the whole glass from the page: on a glass of ink one whole print (a card built again while it is open
    // asks for none).
    glass_moment::whole(esphome::millis());
    if (kind.start) kind.start(t);
  }
  detail_index = index;
  // The card's own font is the tile title's as the look gave it (style_title), not the one the first cell wears right
  // now: a wide name there switches to another step, and this is kept for every card that opens after it.
  if (!detail_font)
    detail_font =
        widgets[0].title_font ? widgets[0].title_font : lv_obj_get_style_text_font(widgets[0].title, LV_PART_MAIN);
  card_stage();
  if (kind.open) {
    kind.open(detail_root, t, index);
    return;
  }
  // The card's room: capped to what a hand spans and centred, unless it shows a picture (the media card's cover art, a
  // camera), which may fill the glass. Every size below follows from it; LVGL itself reports the new width only after
  // its next layout pass.
  const auto room = kind.room_for ? kind.room_for(t) : kind.room;
  const int columns = kind.columns ? kind.columns(t) : 1;
  overlay_card::frame(detail_root, room, columns);
  // The top bar of every page a tap opens (detail_bar): the back key and the name, on the glass's edges.
  const auto bar = detail_bar::make(detail_root, kind.title ? kind.title(t) : t.name,
                                    {detail_bar::BACK, [](lv_event_t *) { card_back(); }});
  opened.heading = bar.title;
  const CardPage page{t,  index, columns, overlay_card::content_width(room, columns), overlay_card::content_height(),
                      bar};
  if (!kind.own_state) card_state_line(page);
  if (kind.build) kind.build(page);
  // A card that leaves room sits in the middle of the glass; a picture fills it and stays where it is.
  // The back key and the name stay at the top of the card; the content under them is centred.
  if (room == overlay_card::controls && !opened.placed)
    overlay_card::centre(detail_root, detail_bar::PINNED + (opened.bar_state ? 1 : 0));
}

inline void refresh_detail(unsigned index) {
  if (!detail_shown() || detail_index != index) return;
  // A player's library or speaker menu over its card follows the player itself; the card is drawn again when they
  // close (firmware 0.24.0+).
  if (index < model.count && (media_library::visible() || media_library::menu_visible())) {
    media_library::updated(model.tiles[index].entity);
    return;
  }
  // A card that paints itself follows in place, also under a finger (docs/CARD_PARTS.md).
  if (index < model.count && card_repaint(model.tiles[index])) return;
  auto *input = lv_indev_get_next(nullptr);
  if (input && lv_indev_get_state(input) == LV_INDEV_STATE_PRESSED) return;
  show_detail(index);
}

// The back key of a card: a view of it goes back to the card, everywhere else the card closes.
inline void card_back() {
  const auto *t = detail_tile();
  if (const auto *kind = t ? &card_kind(*t) : nullptr; kind && kind->back && kind->back()) return;
  hide_detail();
}

// Every way a card closes: Back, standby, Back to page 1, another card. It also runs when none stands.
inline void hide_detail() {
  // A card that goes gives the whole glass back to the page, also when it goes by itself (Back to page 1): on a glass
  // of ink one whole print. Asked only when a card stands.
  if (detail_shown()) glass_moment::whole(esphome::millis());
  // The colour card is a card as well, and so is a plugin's (docs/PLUGINS.md).
  colour_close();
  plugin_host::close_card();
  for (auto *o : {detail_backdrop, detail_root})
    if (o) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
  // What each card kept for itself goes with it: a code half typed on an alarm's keypad never waits in memory for the
  // next person at the screen, a player's library and speaker menu close (after the card, which stays as it was).
  for (const auto &kind : CARD_KINDS)
    if (kind.closed) kind.closed();
  // Last: what waited behind an alarm's keypad shows over the page the card leaves.
  alarm_claim();
}

// ---- A sensor that is no tile of its own ----
// An energy card's circle opens its sensor (firmware 0.47.0+), and the card's next moment brings the sensor's state.
inline void open_sensor_detail(const std::string &entity, const std::string &name, const std::string &state,
                               const std::string &unit) {
  detail_sensor = Tile{};
  detail_sensor.entity = entity;
  detail_sensor.name = name;
  detail_sensor.state = state;
  detail_sensor.unit = unit;
  detail_sensor.received = true;
  show_detail(SENSOR_DETAIL);
}

inline void sensor_detail_update(const std::string &entity, const std::string &state) {
  if (detail_index != SENSOR_DETAIL || detail_sensor.entity != entity || detail_sensor.state == state) return;
  detail_sensor.state = state;
  refresh_detail(SENSOR_DETAIL);
}

inline void history_received() {
  if (detail_shown() && detail_tile() && detail_tile()->entity == history.entity && history_hours == history.hours)
    refresh_detail(detail_index);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
