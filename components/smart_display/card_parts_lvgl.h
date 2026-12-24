// The helpers several cards share: a card's frame and its words, the round shapes, words that fit their room, a
// button's words, the segmented control, the status line under a card's name and a card's round key. Each card part
// included after this one uses them; none of them knows a card of its own.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place, before the first card, and uses what stands before it there (the model, the widgets,
// the detail card's root and keys). ESPHome also includes every header of a component on its own (esphome.h): there
// this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: a card's own layout, which each card part and its plain header (climate_card.h,
// media_card.h, ...) hold.
// What proves it: web/wasm/layout_audit.mjs through tests/test_layout_audit.py (every card on every board shape), the
// preview's card tests (web/wasm/test_*.mjs), and the builds of tools/profiles.py SAMPLE.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
inline lv_obj_t *detail_card(int x, int y, int w, int h) {
  auto *card = kit::box(detail_root, {.at = {x, y, w, h},
                                      .ground = theme::CARD,
                                      .radius = lv_obj_get_style_radius(widgets[0].tile, LV_PART_MAIN),
                                      .line = theme::LINE});
  return card;
}

// A font's line height as an int: LVGL gives an int32_t, which is a long on the ESP32 and std::max wants one type.
inline int line_of(const lv_font_t *f) { return f ? (int) lv_font_get_line_height(f) : 0; }
// The status line under a tile's name, once its room is known. LVGL cuts the end of a line that doesn't fit, which
// is where this line carries its news, so (firmware 0.2.76+):
//   `shorter`  another wording of the whole line, taken when the full one doesn't fit ("Yest. 9:15 PM");
//   `tail`     the end that has to stay readable (a robot's battery): the words in front of it take the dots,
//              "Angedockt / 10 %" becomes "Angedo… / 10 %".
// A line that fits, or a room too small for the tail itself, is left to LVGL as before. A line that rolls (`roll`,
// Tile::sub_scroll) keeps all its words: it moves to show them, so no other wording and no dots are needed.
// True when `face` has a glyph for every character of `text`: a board's fonts carry listed glyphs only, and a
// letter outside the list draws as nothing.
inline bool face_covers(const lv_font_t *face, const std::string &text) {
  size_t i = 0;
  lv_font_glyph_dsc_t dsc;
  while (uint32_t cp = header_bar::next_codepoint(text, i))
    if (!lv_font_get_glyph_dsc(face, &dsc, cp, 0)) return false;
  return true;
}

inline void fit_value(lv_obj_t *obj, const std::string &value, const std::string &shorter, const std::string &tail,
                      int room, bool roll = false) {
  const lv_font_t *font = lv_obj_get_style_text_font(obj, LV_PART_MAIN);
  if (roll || !font || room <= 0 || text_width(value, font) <= room) return;
  // `shorter` may hold several lines, a line break between them, each shorter than the one before: the first that fits.
  for (size_t at = 0; at < shorter.size();) {
    size_t end = shorter.find('\n', at);
    if (end == std::string::npos) end = shorter.size();
    const std::string candidate = shorter.substr(at, end - at);
    if (!candidate.empty() && candidate != value && text_width(candidate, font) <= room) {
      label(obj, candidate);
      return;
    }
    at = end + 1;
  }
  if (tail.empty() || value.size() <= tail.size()) return;
  static const std::string dots = "…";
  const int head_room = room - text_width(dots + tail, font);
  if (head_room <= 0) return;
  const std::string head = value.substr(0, value.size() - tail.size());
  std::string cut;
  for (size_t i = 0; i < head.size();) {
    size_t next = i + 1;
    while (next < head.size() && (static_cast<unsigned char>(head[next]) & 0xC0) == 0x80) ++next;
    if (text_width(head.substr(0, next), font) > head_room) break;
    cut = head.substr(0, next);
    i = next;
  }
  while (!cut.empty() && cut.back() == ' ') cut.pop_back();
  label(obj, cut + dots + tail);
}

// A key's glyph set again only when it is another one: centring a glyph measures its ink (center_icon).
inline void paint_glyph(lv_obj_t *key, const char *glyph) {
  auto *icon = lv_obj_get_child(key, 0);
  if (!icon || !strcmp(lv_label_get_text(icon), glyph)) return;
  lv_label_set_text(icon, glyph);
  center_icon(icon);
}

// A state on or off, set only when it changes.
inline void paint_state(lv_obj_t *obj, lv_state_t state, bool on) {
  if (lv_obj_has_state(obj, state) == on) return;
  if (on) lv_obj_add_state(obj, state);
  else lv_obj_remove_state(obj, state);
}

inline std::string alarm_card_line(const Tile &t);
inline std::string lock_card_line(const Tile &t);
inline std::string cover_status_line(const Tile &t) {
  return t.available() ? tile_controls::cover_card_status(t) : tr(txt::ha_unavailable);
}

// Why the value a finger asked for is not there: nothing was heard of it, or Home Assistant said no.
inline const char *refused_words(const Tile &t) { return tr(t.unanswered ? txt::tile_no_response : txt::tile_refused); }

// The line under a card's name: the domain that writes its own says it here, so the card, its refresh and the
// second-by-second tick all show the same words.
inline std::string card_status(const Tile &t, bool brief = false) {
  if (says_wait(t)) return tr(txt::tile_updating);
  if (!brief && t.refused_at) return refused_words(t);
  const auto d = t.domain();
  if (d == Domain::COVER) return cover_status_line(t);
  if (tile_controls::thermostat(t)) return tile_controls::climate_card_status(t, brief);
  if (d == Domain::ALARM_CONTROL_PANEL) return alarm_card_line(t);
  if (d == Domain::LOCK) return lock_card_line(t);
  return detail_state(t);
}

// Set while the state line lives in a smaller place than its own line (the climate card's caption), so the
// second-by-second refresh writes the same short form the card drew.
// A card whose control is one large round key in its middle with a line or two under it: a lock's, and what is run (a
// script, a scene, a button, an automation). `words_h`: the height of those lines; `ring`: the room kept round the key
// for a ring (the lock's own, while it waits), 0 for none. The key grows with its card, to four times its icon.
struct HeroKey {
  int d, cx, cy, word_y;
};

inline HeroKey hero_key(const Rect &card, int words_h, int ring) {
  const bool large = ui::large();
  const int icon_h = line_of(tile_icon_font()), inner = ui::px(large ? 10 : 6), gap = ui::px(large ? 8 : 4);
  const int least =
      std::max(ui::touch_min(), line_of(large ? detail_font : (control_font ? control_font : detail_font)) + ui::px(8));
  int d = std::min({card.h - 2 * inner - words_h - gap - 2 * ring, card.w * 11 / 20, icon_h * 4});
  d = std::max(d, std::max(icon_h + ui::px(8), least));
  const int cy = card.y + (card.h - (d + 2 * ring + gap + words_h)) / 2 + ring + d / 2;
  return {d, card.x + card.w / 2, cy, cy + d / 2 + ring + gap};
}

// What stands on it, in the large icon font where the key has room for it and that font has the glyph.
inline void hero_key_face(lv_obj_t *key, const char *glyph, uint32_t ink) {
  auto *face = lv_obj_get_child(key, 0);
  const lv_font_t *icons = tile_icon_font();
  if (!face || !icons) return;
  const bool big = big_icon_font && font_has(big_icon_font, glyph) &&
                   line_of(big_icon_font) <= lv_obj_get_style_width(key, LV_PART_MAIN) * 3 / 5;
  set_color(face, LV_STYLE_TEXT_COLOR, lv_color_hex(ink));
  set_color(face, LV_STYLE_TEXT_COLOR, lv_color_hex(ink), LV_STATE_DISABLED);
  if (!strcmp(lv_label_get_text(face), glyph)) return;
  set_font(face, big ? big_icon_font : icons);
  lv_label_set_text(face, glyph);
  lv_obj_set_size(face, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_center(face);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
