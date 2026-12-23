// The cover card and its parts.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: the rules themselves, which are plain C++ without LVGL in cover_tile.h, cover_paint.h,
// cover_travel.h. What proves it: web/wasm/test_cover_keys.mjs, tests/test_cover_card.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- Cover card (firmware 0.2.50+): Home Assistant's cover dialog in the style of the vacuum and climate cards ----
// A tall slider per movement: the position as a blind hanging from the top (a fully open cover shows none of it)
// and the tilt as a handle over slats, each with its value below, like Home Assistant's own sliders. Open, stop
// and close as a row of pill keys under them; the key of the direction the cover moves is filled. A slider
// sends its value when the finger lifts, and shows it while it moves.
// Home Assistant's purple for covers; the track and the slats are its tints (cover_paint.h).
inline constexpr uint32_t COVER_ACCENT = cover_paint::ACCENT;
inline uint32_t cover_track() { return cover_paint::track(); }
inline lv_obj_t *cover_values[2]{};
inline void cover_slider_event(lv_event_t *e) {
  auto *slider = lv_event_get_target_obj(e);
  auto code = lv_event_get_code(e);
  const bool tilt = (uintptr_t) lv_event_get_user_data(e) == 1;
  if (code == LV_EVENT_VALUE_CHANGED) {
    // The range reaches past 0 and 1000 only to keep the handle inside the track.
    int raw = lv_slider_get_value(slider);
    if (raw < 0 || raw > 1000) {
      raw = std::clamp(raw, 0, 1000);
      lv_slider_set_value(slider, raw, LV_ANIM_OFF);
    }
    int percent = (int) std::lround(raw / 10.0f);
    if (auto *value = cover_values[tilt ? 1 : 0]) label(value, screen_text::percent(tilt ? percent : 100 - percent));
    return;
  }
  if (code != LV_EVENT_RELEASED || detail_index >= model.count) return;
  auto &t = model.tiles[detail_index];
  if (!fresh() || !t.available() || !screen_input::touch_guard.accept_slider(esphome::millis(), 390 + (tilt ? 1 : 0)))
    return;
  const int raw = lv_slider_get_value(slider);
  const auto call = tile_controls::cover_position_action(t, raw, tilt);
  const float percent = std::lround(std::clamp(raw, 0, 1000) / 10.0f);
  cover_go(t, call, tilt ? percent : 100 - percent, 0, tilt);
}

// One slider of the card. A thin track is fine to look at, not to hit: it takes a finger a finger wide.
inline lv_obj_t *cover_slider(const kit::Rect &at, const Tile &t, bool tilt, float percent) {
  auto look = cover_paint::look(at, true, tilt, percent);
  look.reach = overlay_card::grown(at.w);
  look.on_move = cover_slider_event;
  look.user = (void *) (uintptr_t) (tilt ? 1 : 0);
  auto *slider = cover_paint::slider(detail_root, look, t.tilt_middle);
  return waits(slider);
}

// A row of pill keys with an icon each, as the climate card's modes. A key that cannot move the cover further
// is drawn disabled and left out of the keys the card enables again once Home Assistant answers.
// A key of the cover card (arg: its command): the direction the cover moves in lit, a key at its end stop faded.
inline void cover_key_paint(lv_obj_t *button, const Tile &t, const CardPart &part) {
  std::array<tile_controls::Key, 3> keys;
  unsigned n = tile_controls::cover_keys(t, keys);
  const tile_controls::Key *key = nullptr;
  for (unsigned i = 0; i < n; ++i)
    if (keys[i].command == part.arg) key = &keys[i];
  if (!key) {
    n = tile_controls::cover_tilt_keys(t, keys);
    for (unsigned i = 0; i < n; ++i)
      if (keys[i].command == part.arg) key = &keys[i];
  }
  if (!key) return;
  kit::wear(button, key->checked
                        ? kit::Tone{COVER_ACCENT, theme::ha::PURPLE_PRESSED, theme::ON_ACCENT, kit::Tone::NEVER}
                        : kit::LINED);
  paint_state(button, LV_STATE_DISABLED, card_blocked || key->disabled);
}

inline void cover_key_row(const Tile &t, const std::array<tile_controls::Key, 3> &keys, unsigned count, int x, int y,
                          int w, int h, int gap, const lv_font_t *icons) {
  int key_w = count ? (w - gap * ((int) count - 1)) / (int) count : 0;
  for (unsigned i = 0; i < count; ++i) {
    const auto &key = keys[i];
    card_bind(
        card_key(
            {.at = {x + (int) i * (key_w + gap), y, key_w, h}, .icon = key.icon, .font = icons, .tone = kit::LINED},
            {cover_key, key.command}),
        t, cover_key_paint, "", key.command);
  }
}

// A battery-powered cover shows its level at the top right, across from the back key: the meter over the
// percentage, red below 20 % (the battery sensor of its device, app 0.2.58+).
inline void cover_battery(const Tile &t, bool large, int width) {
  if (!std::isfinite(t.battery)) return;
  const lv_font_t *font = large ? detail_font : (control_font ? control_font : detail_font);
  // In the top bar's place for a key at the right (detail_bar), on the glass's edge.
  const auto slot = bar_key();
  int bar = slot.w, bar_y = slot.y, meter_w = ui::px(large ? 30 : 22), meter_h = ui::px(large ? 15 : 11),
      gap = ui::px(large ? 4 : 2);
  int level = (int) std::lround(std::clamp(t.battery, 0.0f, 100.0f));
  int line = lv_font_get_line_height(font), block = meter_h + gap + line, cx = slot.x + bar / 2,
      y = bar_y + (bar - block) / 2;
  vacuum_battery(detail_root, cx - meter_w / 2 - 1, y, meter_w, meter_h, t.battery);
  kit::words(detail_root, screen_text::percent(level),
             {.x = cx - bar / 2 - 8,
              .y = y + meter_h + gap,
              .w = bar + 16,
              .font = font,
              .ink = theme::MUTED,
              .align = LV_TEXT_ALIGN_CENTER});
}

// A blind's slider is dragged, so it needs millimetres of glass, not a share of it: a panel that is wide and
// short (800 x 480 at 217 dpi, a 480 x 272 strip) cannot give a stack of slider, value and keys that height
// while half its width stays empty. Such a card stands in two columns instead: the sliders at their full
// height on the left, the keys beside them.
inline int cover_slider_min(bool large) { return ui::mm(large ? 22 : 16); }
inline int cover_need_height(const Tile &t, bool large) {
  auto card = tile_controls::cover_card(t);
  std::array<tile_controls::Key, 3> keys, tilt_keys;
  const unsigned key_count = card.keys ? tile_controls::cover_keys(t, keys) : 0;
  const unsigned tilt_count = card.tilt_keys ? tile_controls::cover_tilt_keys(t, tilt_keys) : 0;
  const int rows = (key_count ? 1 : 0) + (tilt_count ? 1 : 0), gap = ui::px(large ? 12 : 6);
  const int text_h = lv_font_get_line_height(large ? detail_font : (control_font ? control_font : detail_font));
  const int value_h = lv_font_get_line_height(watch_font ? watch_font : detail_font);
  const int box = cover_slider_min(large) + (large ? value_h + text_h : 0) + 2 * ui::px(large ? 16 : 6);
  return ui::px(large ? 108 : 72) + box + gap + rows * kit::main_key() + (rows > 1 ? gap : 0) + ui::px(large ? 18 : 6);
}

inline int cover_columns(const Tile &t) {
  const bool large = ui::large();
  const auto card = tile_controls::cover_card(t);
  if (!card.position && !card.tilt) return 1;  // a garage door has no slider to make tall
  return overlay_card::columns(cover_need_height(t, large), ui::mm(30));
}

// ---- The cover card's parts (docs/CARD_PARTS.md) ----
// A position (arg 0) or tilt (arg 1) slider follows the blind as it moves, unless a finger holds it.
inline float cover_value(const Tile &t, bool tilt) { return tilt ? t.extra().tilt : t.position; }
inline void cover_slider_paint(lv_obj_t *slider, const Tile &t, const CardPart &part) {
  travel_look(slider, t, part.arg, !part.arg);
  if (lv_obj_has_state(slider, LV_STATE_PRESSED)) return;
  const float v = cover_value(t, part.arg);
  const int raw = part.arg ? (std::isfinite(v) ? (int) std::lround(std::clamp(v, 0.0f, 100.0f) * 10) : 500)
                           : (std::isfinite(v) ? (int) std::lround((100.0f - std::clamp(v, 0.0f, 100.0f)) * 10) : 0);
  if (lv_slider_get_value(slider) != raw) lv_slider_set_value(slider, raw, LV_ANIM_OFF);
}

inline void cover_value_paint(lv_obj_t *value, const Tile &t, const CardPart &part) {
  const float v = cover_value(t, part.arg);
  label(value,
        std::isfinite(v) ? screen_text::percent((int) std::lround(std::clamp(v, 0.0f, 100.0f))) : std::string("--"));
}

// A door that only opens and closes: its icon in the field follows its state.
inline void cover_icon_paint(lv_obj_t *icon, const Tile &t, const CardPart &) { label(icon, icon_for(t)); }
// The line under the name, Home Assistant's words for the state (with the unit where there is one).
inline void detail_status_paint(lv_obj_t *line, const Tile &t, const CardPart &) {
  label(line, screen_text::with_unit(card_status(t), t.unit));
}

// What decides the cover card's parts: its sliders and keys, and the battery at the top. The position, the tilt,
// the direction it moves in and its end stops are painted.
inline uint32_t cover_card_shape(const Tile &t) {
  Fingerprint f;
  auto add = [&](const std::string &text) {
    f.add(text);
    f.write('|');
  };
  const auto card = tile_controls::cover_card(t);
  add(t.entity);
  add(std::to_string(t.supported));
  add(t.device_class);
  f.write(t.cover_choice.kind);
  f.write(t.cover_choice.way);
  f.write(t.cover_choice.style);
  add(std::to_string(t.cover_choice.fabric));
  f.write(card.position);
  f.write(card.tilt);
  f.write(card.keys);
  f.write(card.tilt_keys);
  add(std::isfinite(t.battery) ? std::to_string((int) std::lround(t.battery)) : "");
  return f.value;
}

// ---- What stands where on the card ----
// Glass with room past the window's largest and a stack of keys beside it (a 10-inch glass).
inline bool cover_roomy(int inner) { return ui::large() && inner >= ui::mm(110 + 45 + 20); }
struct CoverPlan {
  tile_controls::CoverCard card;  // what the cover can do
  bool alone = false;             // slats without a cover: their window stands in the cover's place
  bool window = false;            // the card shows the cover itself (docs/COVERS.md), not a slider
  bool split = false;             // the keys stand beside it, not under it
  bool under = false;             // a value stands under its slider or its window, not beside it
  std::array<tile_controls::Key, 3> keys, tilt_keys;
  unsigned key_count = 0, tilt_count = 0;
  int gap, key_h, edge, slider_w, slider_gap, side_label;
  ui::Rect box;                 // the white card with the cover on it
  ui::Rect rows;                // the keys' room
  const lv_font_t *text, *big;  // the words, and a value
  int text_h() const { return lv_font_get_line_height(text); }
  int value_h() const { return lv_font_get_line_height(big); }
};

inline CoverPlan cover_plan(const CardPage &page) {
  namespace f = tile_controls::feature;
  const auto &t = page.t;
  const bool large = ui::large();
  const int inner = page.width - 2 * page.pad, column = ui::column_gap();
  CoverPlan p{.card = tile_controls::cover_card(t)};
  auto &card = p.card;
  // Where a stack of keys has room, a blind's slats have theirs too, Home Assistant's open, stop and close of them.
  if (card.tilt && !card.tilt_keys && cover_view::able() && cover_roomy(inner) &&
      (t.supported & (f::COVER_OPEN_TILT | f::COVER_CLOSE_TILT | f::COVER_STOP_TILT)))
    card.tilt_keys = true;
  if (card.keys) p.key_count = tile_controls::cover_keys(t, p.keys);
  if (card.tilt_keys) p.tilt_count = tile_controls::cover_tilt_keys(t, p.tilt_keys);
  const int rows = (p.key_count ? 1 : 0) + (p.tilt_count ? 1 : 0),
            sliders = (card.position ? 1 : 0) + (card.tilt ? 1 : 0);
  // On a lit glass the card shows the cover itself, as large as it has room, and its slats in a window beside it. A
  // cover that only opens and closes is drawn at the end its state names, and takes a pull from one end to the other. A
  // blind that only turns its slats has their window alone, in the cover's place, where its style draws one: Flat keeps
  // its slider with the slats, that style's own form of them.
  const bool pulls = (t.supported & f::COVER_OPEN) && (t.supported & f::COVER_CLOSE);
  p.alone = card.tilt && !card.position && !pulls &&
            cover_look::style(t.cover_choice, cover_view::glass()) >= cover_look::WINDOW;
  p.window = cover_view::able() && (card.position || pulls || p.alone);
  // Two columns on glass that is wide and short, and beside a window at its largest: the cover keeps the whole height
  // on the left, the keys stand beside it. A card in one column is a stack.
  p.split = sliders > 0 && (page.columns >= 2 || (p.window && rows && cover_roomy(inner)));
  p.text = !large && control_font ? control_font : detail_font;
  p.big = watch_font ? watch_font : detail_font;
  p.gap = ui::px(large ? 12 : 6);
  p.key_h = kit::main_key();
  p.edge = p.split ? ui::px(16) : large ? 16 : 6;
  p.slider_w = p.split ? ui::px(76) : ui::px(large ? (sliders == 2 ? 120 : 140) : (sliders == 2 ? 48 : 56));
  p.slider_gap = p.split ? ui::px(32) : large ? ui::px(48) : sliders == 2 ? 16 : 0;
  p.side_label = ui::px(sliders == 2 ? 76 : 96);
  // The value and the name go under a slider, or beside it on a small screen where that fits. Two sliders beside their
  // values need more width than a 240 px panel in portrait has, and the card then stacks them.
  p.under = large || p.split ||
            sliders * (p.slider_w + ui::px(8) + p.side_label) + (sliders - 1) * p.slider_gap + 2 * ui::px(6) > inner;

  const int top = ui::px(large ? 108 : 72), bottom = page.height - ui::px(large ? 18 : 6);
  if (!p.split) {
    const int keys_h = rows * p.key_h + (rows > 1 ? p.gap : 0);
    p.rows = {page.pad, bottom - keys_h, inner, keys_h};
    p.box = {page.pad, top, inner, p.rows.y - p.gap - top};
    if (p.window && large) {
      const auto reach = overlay_card::reach(page.width, inner);
      p.rows.x = reach.x;
      p.rows.w = reach.w;
    }
    return p;
  }
  // The keys keep a hand's width at the right and a window takes the rest; without keys it takes all of it.
  const int side = !rows ? 0 : std::clamp(inner / 4, ui::mm(22), ui::mm(45));
  const int box_w = !p.window ? std::min(inner - ui::mm(30) - column,
                                         sliders * p.slider_w + (sliders - 1) * p.slider_gap + 2 * p.edge)
                    : side    ? inner - side - column
                              : inner;
  p.box = {page.pad, top, box_w, bottom - top};
  p.rows = {page.pad + box_w + column, top, p.window ? side : inner - box_w - column, bottom - top};
  return p;
}

// ---- The cover itself ----
inline std::string cover_percent(float value) {
  return std::isfinite(value) ? screen_text::percent((int) std::lround(std::clamp(value, 0.0f, 100.0f)))
                              : std::string("--");
}

inline const char *cover_word(bool tilt) { return tr(tilt ? txt::cover_tilt : txt::cover_position); }
// A window on the cover, or on its slats, that follows a finger and says where it was let go.
inline void cover_window(const Tile &t, const ui::Rect &at, bool turns) {
  auto *view = cover_view::make(detail_root, at.x, at.y, at.w, at.h, turns);
  view->on_card = true;
  view->said = [](cover_view::View &v, cover_motion::Finger::Result r) {
    if (detail_index >= model.count || !fresh()) return false;
    auto &t = model.tiles[detail_index];
    if (!t.available() || !screen_input::touch_guard.accept_slider(esphome::millis(), 390 + (v.turns ? 1 : 0)))
      return false;
    cover_said(t, v, r);
    return true;
  };
  view->held = [](cover_view::View &v, float position) {
    auto *value = cover_values[v.turns ? 1 : 0];
    if (!value || detail_index >= model.count) return;
    label(value, cover_percent(std::isfinite(position) ? position : cover_value(model.tiles[detail_index], v.turns)));
  };
  card_bind(view->obj, t, [](lv_obj_t *o, const Tile &t, const CardPart &) {
    if (auto *v = cover_view::of(o)) cover_view::feed(*v, t);
  });
}

// A window's number, and its word where there are two of them. One without a position has no number; the slats alone
// have theirs, with its word.
inline void cover_number(const Tile &t, const CoverPlan &p, bool below, bool tilt, int x, int y, int w) {
  // No wider than its words: a number as wide as the window is one area with it to LVGL, which then draws the card
  // under both first, a sixth of a large window's frame (10-inch glass, 2026-12-12).
  if (below) {
    const int own = std::min(w, ui::mm(32));
    x += (w - own) / 2;
    w = own;
  }
  const auto align = below ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT;
  cover_values[tilt] = card_bind(kit::words(detail_root, "", {.x = x, .y = y, .w = w, .font = p.big, .align = align}),
                                 t, cover_value_paint, "", tilt);
  if ((below && p.card.tilt) || p.alone)
    kit::words(
        detail_root, cover_word(tilt),
        {.x = x, .y = y + p.value_h() - ui::px(4), .w = w, .font = p.text, .ink = theme::SUBTLE, .align = align});
}

// The cover in its window, and its slats in one of their own beside it.
inline void cover_windows(const Tile &t, const CoverPlan &p) {
  const bool large = ui::large(), numbered = p.card.position || p.alone;
  // Its number stands under it where there is height, beside it on a small screen; two windows have theirs in the line
  // under the name there.
  const bool below = (large || p.split) && numbered, slats = p.card.tilt && !p.alone;
  const int word_h = p.text_h() - ui::px(4), foot = below ? p.value_h() + (p.card.tilt ? word_h : 0) : 0;
  // Every window starts and ends on an even pixel: a panel that is sent pairs of them (draw_rounding) would otherwise
  // be sent a line of the card with every frame, and LVGL would draw the card under all of it for that line.
  const auto even = [](int v) { return v & ~1; };
  // At most a window worth looking at, 110 by 70 mm (docs/COVERS.md): a larger one is no clearer, and LVGL draws all of
  // it, every slat on the sky, with each frame a finger or the cover moves (10-inch glass, 2026-12-20: 1190 by 580
  // pixels, slow to come and to move). It stands in the middle of the room it leaves.
  const int room_h = even(p.box.h - 2 * p.edge - foot), h = even(std::min(room_h, ui::mm(70)));
  const int gap = slats ? even(ui::px(large ? 28 : 10)) : 0;
  const int slats_w = slats ? even(std::min((p.box.w - 2 * p.edge) / 4, std::max(p.slider_w, h * 3 / 5))) : 0;
  const int beside = !below && !slats && numbered ? p.side_label * 3 / 4 : 0;
  const int w = even(std::min({p.box.w - 2 * p.edge - slats_w - gap - beside, h * 21 / 10, ui::mm(110)}));
  const int x = even(p.box.x + (p.box.w - w - slats_w - gap - beside) / 2),
            y = even(p.box.y + p.edge + (room_h - h) / 2 + 1);
  cover_window(t, {x, y, w, h}, p.alone);
  if (below) cover_number(t, p, below, p.alone, x, y + h + 2, w);
  else if (beside)
    cover_number(t, p, below, p.alone, x + w + ui::px(8),
                 p.box.y + (p.box.h - p.value_h() - (p.alone ? word_h : 0)) / 2, beside - ui::px(8));
  if (!slats) return;
  cover_window(t, {x + w + gap, y, slats_w, h}, true);
  if (below) cover_number(t, p, below, true, x + w + gap - gap / 2, y + h + 2, slats_w + gap);
}

// A slider for the position and one for the slats, each with its value and name below it, or beside it on a small
// screen.
inline void cover_sliders(const Tile &t, const CoverPlan &p) {
  const int count = (p.card.position ? 1 : 0) + (p.card.tilt ? 1 : 0), words_h = p.value_h() + p.text_h();
  const int column = p.under ? p.slider_w : p.slider_w + 8 + p.side_label;
  const int h = p.box.h - 2 * p.edge - (p.under ? words_h - 4 : 0), y = p.box.y + p.edge;
  int x = p.box.x + (p.box.w - (count * column + (count - 1) * p.slider_gap)) / 2;
  for (const bool tilt : {false, true}) {
    if (!(tilt ? p.card.tilt : p.card.position)) continue;
    const float value = tilt ? t.extra().tilt : t.position;
    card_bind(cover_slider({x, y, p.slider_w, h}, t, tilt, value), t, cover_slider_paint, "", tilt);
    const int room = p.slider_w + p.slider_gap - 4;
    const ui::Rect words = p.under
                               ? ui::Rect{x - (room - p.slider_w) / 2, y + h + 2, room, words_h}
                               : ui::Rect{x + p.slider_w + 8, p.box.y + (p.box.h - words_h) / 2, p.side_label, words_h};
    const auto align = p.under ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT;
    cover_values[tilt] =
        card_bind(kit::words(detail_root, cover_percent(value),
                             {.x = words.x, .y = words.y, .w = words.w, .font = p.big, .align = align}),
                  t, cover_value_paint, "", tilt);
    kit::words(
        detail_root, cover_word(tilt),
        {.x = words.x, .y = words.y + p.value_h(), .w = words.w, .font = p.text, .ink = theme::SUBTLE, .align = align});
    x += column + p.slider_gap;
  }
}

// Open and close only (a garage door, a gate): the cover's icon on a halo and its state, as the vacuum's hero.
inline void cover_emblem(const Tile &t, const CoverPlan &p) {
  const lv_font_t *font = widgets[0].icon_font ? widgets[0].icon_font : mini_icon_font;
  const int side = std::min(p.box.h - 24, ui::px(ui::large() ? 120 : 72));
  auto *halo =
      kit::box(detail_root,
               {{p.box.x + (p.box.w - side) / 2, p.box.y + (p.box.h - side) / 2, side, side}, cover_track(), side / 2});
  if (!font) return;
  card_bind(kit::words(halo, icon_for(t),
                       {.y = (side - lv_font_get_line_height(font)) / 2,
                        .w = side,
                        .font = font,
                        .ink = theme::foreground(COVER_ACCENT),
                        .align = LV_TEXT_ALIGN_CENTER}),
            t, cover_icon_paint);
}

// ---- Its keys ----
// Beside the cover the keys stand under each other, like the switch on the wall next to a blind; under it they keep
// their rows. Where a stack of whole keys does not fit they get lower, or two stacks, before they get narrow
// (cover_tile::card_keys; a blind's slats get a stack of their own beside the cover's there).
inline void cover_card_keys(const Tile &t, const CoverPlan &p) {
  // The tile icons' own size where it fits the keys (42 px on the Guition, 28 on the CYD).
  const lv_font_t *own = widgets[0].icon_font, *small = mini_icon_font ? mini_icon_font : detail_font;
  const lv_font_t *icons = own && lv_font_get_line_height(own) <= p.key_h - 6 ? own : small;
  const auto &room = p.rows;
  const auto stack = p.split ? cover_tile::card_keys(room.w, room.h, p.key_h, p.gap, ui::touch_min(), ui::mm(45),
                                                     p.key_count, p.tilt_count)
                             : cover_tile::CardKeys{};
  if (!stack.columns) {
    const int rows = (p.key_count ? 1 : 0) + (p.tilt_count ? 1 : 0), all = rows * p.key_h + (rows > 1 ? p.gap : 0);
    int y = room.y + (room.h - all) / 2;
    if (p.key_count) {
      cover_key_row(t, p.keys, p.key_count, room.x, y, room.w, p.key_h, p.gap, icons);
      y += p.key_h + p.gap;
    }
    if (p.tilt_count) cover_key_row(t, p.tilt_keys, p.tilt_count, room.x, y, room.w, p.key_h, p.gap, icons);
    return;
  }
  const int left = room.x + (room.w - stack.columns * stack.w - (stack.columns - 1) * p.gap) / 2;
  // `count` keys under each other in a column of `of`, after the `before` that stand there already.
  const auto put = [&](const std::array<tile_controls::Key, 3> &from, unsigned count, int column, int before, int of) {
    int y = room.y + (room.h - (of * stack.h + (of - 1) * p.gap)) / 2 + before * (stack.h + p.gap);
    for (unsigned i = 0; i < count; ++i, y += stack.h + p.gap)
      cover_key_row(t, {from[i], {}, {}}, 1, left + column * (stack.w + p.gap), y, stack.w, stack.h, p.gap, icons);
  };
  const bool two = stack.columns == 2;
  const int all = p.key_count + p.tilt_count;
  put(p.keys, p.key_count, 0, 0, two ? p.key_count : all);
  put(p.tilt_keys, p.tilt_count, two ? 1 : 0, two ? 0 : p.key_count, two ? p.tilt_count : all);
}

inline void render_cover_detail(const CardPage &page) {
  auto &t = page.t;
  if (opened.status && !opened.bar_state && control_font) {
    lv_obj_set_style_text_font(opened.status, control_font, 0);
    lv_obj_set_height(opened.status, lv_font_get_line_height(control_font));
  }
  cover_battery(t, ui::large(), page.width);
  // A cover group's key (firmware 0.57.0): in the top bar at the right, where a light group's lamps key stands, it
  // opens the group's page with a card per cover (group_page.h); after the battery where the cover has one.
  if (group_page::available(t)) group_key(tile_controls::glyph::SLATS, std::isfinite(t.battery) ? 1 : 0);
  cover_values[0] = cover_values[1] = nullptr;
  const auto plan = cover_plan(page);
  detail_card(plan.box.x, plan.box.y, plan.box.w, plan.box.h);
  if (plan.window) cover_windows(t, plan);
  else if (plan.card.position || plan.card.tilt) cover_sliders(t, plan);
  else cover_emblem(t, plan);
  cover_card_keys(t, plan);
  card_shaped(t, cover_card_shape);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
