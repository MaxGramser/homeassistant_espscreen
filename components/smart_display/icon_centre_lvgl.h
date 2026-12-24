// An icon that stands on the centre of its ink, and the face that fits its key.
//
// A part of the tile renderer. It belongs to runtime_tiles.h's translation unit: it is included there in its place
// and uses what stands before it there. ESPHome also includes every header of a component on its own (esphome.h):
// there this file is empty, which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: what the icon means (tile_words_lvgl.h).
// What proves it: tests/test_icon_glyphs.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// All icon fonts carry the same generated glyph set, so the first bound one answers for all.
inline bool has_icon_glyph(uint32_t codepoint) {
  for (auto &w : widgets)
    if (w.icon_font) {
      lv_font_glyph_dsc_t dsc;
      return lv_font_get_glyph_dsc(w.icon_font, &dsc, codepoint, 0);
    }
  return false;
}

// Whether `font` draws the glyph a label's UTF-8 text starts with (a four-byte Material Design icon).
inline bool font_has(const lv_font_t *font, const std::string &utf8) {
  if (!font || utf8.size() < 4) return false;
  const auto *b = reinterpret_cast<const unsigned char *>(utf8.data());
  uint32_t cp =
      (uint32_t(b[0] & 7) << 18) | (uint32_t(b[1] & 0x3F) << 12) | (uint32_t(b[2] & 0x3F) << 6) | (b[3] & 0x3F);
  lv_font_glyph_dsc_t dsc;
  return lv_font_get_glyph_dsc(font, &dsc, cp, 0);
}

// An icon in a circle or a key sits on the centre of its ink, not of its label box: a Material Design glyph's box
// carries the font's side bearings and line gap, so a box-centred icon sat a few pixels off. Some glyphs fill their
// whole box (the air conditioner, the robot) and ran into the edge of their circle: when the ink's corners reach past
// 78 % of the circle's radius, that icon takes the control keys' icon font instead, the same glyph smaller. Words and
// empty labels keep the plain centre (firmware 0.3.1).
inline bool icon_ink(lv_obj_t *icon, const lv_font_t *font, lv_font_glyph_dsc_t &g) {
  const char *text = lv_label_get_text(icon);
  if (!text || !*text || !font) return false;
  const std::string shown(text);
  size_t i = 0;
  const uint32_t cp = header_bar::next_codepoint(shown, i);
  return i == shown.size() && cp >= 0xF0000 && lv_font_get_glyph_dsc(font, &g, cp, 0) && g.box_w && g.box_h;
}

inline void center_icon(lv_obj_t *icon) {
  const lv_font_t *font = lv_obj_get_style_text_font(icon, LV_PART_MAIN);
  lv_font_glyph_dsc_t g;
  int dx = 0, dy = 0;
  if (icon_ink(icon, font, g)) {
    auto *holder = lv_obj_get_parent(icon);
    const int side = holder ? (int) std::min(lv_obj_get_style_width(holder, LV_PART_MAIN),
                                             lv_obj_get_style_height(holder, LV_PART_MAIN))
                            : 0;
    const auto reach = [&](const lv_font_glyph_dsc_t &d) {
      return 4 * ((int) d.box_w * (int) d.box_w + (int) d.box_h * (int) d.box_h);
    };  // (2 x half-diagonal)^2
    const int limit = side * 78 / 100;
    lv_font_glyph_dsc_t small;
    if (side > 0 && mini_icon_font && font != mini_icon_font && reach(g) > 4 * limit * limit &&
        icon_ink(icon, mini_icon_font, small)) {
      lv_obj_set_style_text_font(icon, mini_icon_font, 0);
      font = mini_icon_font;
      g = small;
    }
    const int top = (font->line_height - font->base_line) - (int) g.box_h - g.ofs_y;  // the ink's top in the label
    dx = (int) g.adv_w / 2 - (g.ofs_x + (int) g.box_w / 2);
    dy = (int) font->line_height / 2 - (top + (int) g.box_h / 2);
    // A play triangle looks centred on its centre of mass, a sixth of its width right of the middle of its ink:
    // Material Design draws it there in its own box and every player shows it so. On the middle of its ink it sat to
    // the left in its key (GitHub #177, firmware 0.52.0).
    if (!strcmp(lv_label_get_text(icon), tile_controls::glyph::PLAY)) dx += ((int) g.box_w + 3) / 6;
  }
  lv_obj_align(icon, LV_ALIGN_CENTER, dx, dy);
}

// The big icon font when it has this icon, else null: the one way to a large icon. A build brings what the firmware
// draws large by itself and what its screen's own pages show large (docs/ICONS.md, "The large size"), so any other icon
// keeps its usual size, never an empty box (tests/test_large_icons.py holds every use of the font to this).
inline const lv_font_t *large_icon_face(const std::string &glyph) {
  return font_has(big_icon_font, glyph) ? big_icon_font : nullptr;
}

// The icon on a tile's key grows with its key (docs/RESPONSIVE.md, "The icon on a key"): the largest of the board's
// icon faces that stays within three fifths of the key's shorter side, the small face where none does. A large glass
// has keys of 12 mm and more, on which the one small icon every key had read as a speck. No face of its own, so no
// flash.
inline const lv_font_t *key_icon_face(int w, int h, const char *glyph) {
  const lv_font_t *best = mini_icon_font ? mini_icon_font : cell_icon_face();
  for (const auto *face : {cell_icon_face(), large_icon_face(glyph)})
    if (face && best && lv_font_get_line_height(face) > lv_font_get_line_height(best) &&
        lv_font_get_line_height(face) * 5 <= std::min(w, h) * 3 && font_has(face, glyph))
      best = face;
  return best;
}

inline void key_icon(lv_obj_t *icon, int w, int h) {
  if (!icon) return;
  const char *glyph = lv_label_get_text(icon);
  if (const auto *face = glyph && *glyph ? key_icon_face(w, h, glyph) : nullptr) set_font(icon, face);
  center_icon(icon);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
