// A button tile on the glass (docs/BUTTON.md): its key drawn in the card's draw event, the push into its edge, and its
// icon, name and second line laid out on the key's face and painted in the ink its colour reads with (theme::cap), and
// what a tap or a hold on it does.
//
// Compiled on its own, as meter_view.cpp is: every header of this component lands in main.cpp, and on Xtensa the
// literal pool of one object file must stay within reach of all of its code. In render_slot the button pushed the
// 4-inch Guition (ESP32-S3) out of reach (2026-12-10, "l32r: literal target out of range"); here it costs main.cpp a
// call. What proves it: tests/test_button_cap.cpp (its colours), tools/render/button_pages.py (the glass).
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "runtime_tiles.h"

namespace button_view {
using namespace runtime_tiles;

// A button's key (docs/BUTTON.md): the card is the key. Its face over the whole card but its foot, as flat as a card
// with a card's hairline, on a low edge of its own colour made deeper: half a millimetre of glass, no light from above
// and no shadow, so the key stands no higher than the cards round it (a foot of 1 to 1.5 mm with a shadow, firmware
// 0.74.0, stood out of the page). A finger pushes the face down into its edge (cap_sink, animated by press). Drawn
// under what the card holds (its icon and words stand on the face and go down with it).
int foot_of() { return std::max(ui::px(2), (ui::mm(1) + 1) / 2); }
static int32_t color_of(const Widgets &w) {
  const auto &t = model.tiles[w.index];
  return t.button ? t.button->paint() : theme::NEUTRAL;
}

static bool strong_of(const Widgets &w) {
  const auto &t = model.tiles[w.index];
  return t.button && theme::cap_strong(t.button->paint(), t.button->bold);
}

void draw(lv_event_t *e) {
  const unsigned slot = (uintptr_t) lv_event_get_user_data(e);
  if (slot >= widgets.size()) return;
  auto &w = widgets[slot];
  if (w.index >= model.count || !model.tiles[w.index].is_button()) return;
  auto *tile = w.tile;
  CardScope look(tile);
  const int foot = foot_of(), sink = std::clamp<int>(w.cap_sink, 0, foot);
  const theme::Cap c = theme::cap(color_of(w), sink * 2 > foot, strong_of(w));
  const int radius = lv_obj_get_style_radius(tile, LV_PART_MAIN);
  lv_area_t box;
  lv_obj_get_coords(tile, &box);
  if (box.y2 - box.y1 <= 2 * foot) return;
  // The edge: the key's whole shape, as deep as the card, under the face.
  lv_area_t base = box;
  base.y1 += foot;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.radius = radius;
  d.bg_opa = LV_OPA_COVER;
  d.bg_color = lv_color_hex(c.foot);
  if (c.rim) {
    d.border_width = c.rim;
    d.border_color = lv_color_hex(c.line);
    d.border_opa = LV_OPA_COVER;
  }
  lv_draw_rect(lv_event_get_layer(e), &d, &base);
  // The face, `sink` down from the top.
  lv_area_t face = box;
  face.y2 -= foot;
  face.y1 += sink;
  face.y2 += sink;
  lv_draw_rect_dsc_init(&d);
  d.radius = radius;
  d.bg_opa = LV_OPA_COVER;
  d.bg_color = lv_color_hex(c.face);
  if (c.rim) {
    d.border_width = c.rim;
    d.border_color = lv_color_hex(c.line);
    d.border_opa = LV_OPA_COVER;
  }
  lv_draw_rect(lv_event_get_layer(e), &d, &face);
}

bool face_under(lv_obj_t *label, lv_color_t &ground) {
  for (auto &w : widgets) {
    if (!w.tile || w.index >= model.count || !model.tiles[w.index].is_button()) continue;
    bool inside = false;
    for (lv_obj_t *o = lv_obj_get_parent(label); o && !inside; o = lv_obj_get_parent(o)) inside = o == w.tile;
    if (!inside) continue;
    const int foot = foot_of(), sink = std::clamp<int>(w.cap_sink, 0, foot);
    ground = lv_color_hex(theme::cap(color_of(w), sink * 2 > foot, strong_of(w)).face);
    return true;
  }
  return false;
}

// The push: down at once under a finger (in 60 ms), up a little slower as it lets go (140 ms), and what stands on the
// face goes with it. A glass where nothing moves (theme::Cap::sinks) keeps the key standing.
static void sink_to(lv_anim_t *a, int32_t value) {
  const unsigned slot = (uintptr_t) lv_anim_get_user_data(a);
  if (slot >= widgets.size()) return;
  auto &w = widgets[slot];
  w.cap_sink = int16_t(value);
  for (auto *o : {w.circle, w.title, w.value, w.picture})
    if (o) lv_obj_set_style_translate_y(o, value, 0);
  lv_obj_invalidate(w.tile);
}

void press(lv_event_t *e) {
  const unsigned slot = (uintptr_t) lv_event_get_user_data(e);
  if (slot >= widgets.size()) return;
  auto &w = widgets[slot];
  if (w.index >= model.count || !model.tiles[w.index].is_button()) return;
  if (!theme::cap(color_of(w), false, strong_of(w)).sinks) return;
  const bool down = lv_event_get_code(e) == LV_EVENT_PRESSED;
  lv_anim_delete(w.tile, nullptr);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, w.tile);
  lv_anim_set_user_data(&a, (void *) (uintptr_t) slot);
  lv_anim_set_custom_exec_cb(&a, sink_to);
  lv_anim_set_values(&a, w.cap_sink, down ? foot_of() : 0);
  lv_anim_set_duration(&a, down ? 60 : 140);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  screen_motion::start(&a);
}

// The side of the square an icon of a font of line height `ih` stands in on a key. center_icon takes the smaller keys'
// font for a glyph whose corners reach past 78 % of its box, which is right for a disc and not for a key's face: a
// glyph's diagonal is at most 1.5 times its font's size, so twice the size keeps every one (tests/test_icon_glyphs.py).
// At 1.5 times, four in ten icons stepped down (GitHub #565).
inline int icon_box(int ih) { return ih * 2; }

void layout(Widgets &w, const Tile &t, const std::string &value, int content_w, int content_h) {
  const int value_height = lv_font_get_line_height(lv_obj_get_style_text_font(w.value, LV_PART_MAIN));
  // The icon's box: a square round its glyph, wide enough that center_icon keeps the size of every glyph (icon_box).
  auto place_glyph = [&](Widgets &w, int cx, int cy, int ih) {
    const int side = icon_box(ih);
    kit::place(w.circle, {cx - side / 2, cy - side / 2, side, side});
    center_icon(w.icon);
  };
  // A button (docs/BUTTON.md): its icon, name and second line, each where it has one, on the face of its key
  // (draw), which is the card less its foot. In the middle by default, or to the left or the right: a key at
  // least twice as wide as it is tall puts its icon beside its words there, any other key above them. What does not
  // fit goes: the second line first, then the icon.
  lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
  hide_panel(w);
  hide_extra(w);
  set_hidden(w.unit, true);
  // A photo of its own lies on the key's face (tile_picture_place, which knows a button's place); any other has none.
  if (t.photo_button()) tile_picture_place(w, t, 0, 0, 0);
  else if (w.picture) lv_obj_add_flag(w.picture, LV_OBJ_FLAG_HIDDEN);
  const auto &b = *t.button;
  const int foot = foot_of(), face_h = content_h - foot, top = -foot / 2;
  // Its name in the size chosen for it (Button::size), one of the text steps every board has: the tile name's, the
  // headline, the large value, the large title where the board has one. A name wider than its key rolls by
  // (render_slot's marquee, dots on a still glass); a step taller than the face takes the largest step that stands on
  // it. Without a choice a key says its name in the tile name's size, and a key two rows tall in the page's headline
  // size where the whole name fits, as a big key does.
  const bool tall_key = t.row_span() >= 2 && !w.full;
  const lv_font_t *name_font = w.title_font;
  if (b.size) {
    const lv_font_t *steps[] = {w.title_font, watch_font, watch_value_font,
                                large_title_font ? large_title_font : watch_value_font};
    for (int i = std::min<int>(b.size, 4) - 1; i >= 0; --i)
      if (steps[i] && (i == 0 || lv_font_get_line_height(steps[i]) <= face_h - ui::px(4))) {
        name_font = steps[i];
        break;
      }
  } else if (tall_key && room_label) {
    const lv_font_t *headline = lv_obj_get_style_text_font(room_label, LV_PART_MAIN);
    if (headline && text_width(t.name, headline) <= content_w) name_font = headline;
  }
  set_font(w.title, name_font);
  const int title_height = lv_font_get_line_height(name_font);
  const bool has_icon = !t.icon.empty(), has_name = !t.name.empty(), has_line = !value.empty();
  const lv_text_align_t align = b.align == 1   ? LV_TEXT_ALIGN_LEFT
                                : b.align == 2 ? LV_TEXT_ALIGN_RIGHT
                                               : LV_TEXT_ALIGN_CENTER;
  const bool beside = b.align != 0 && has_icon && (has_name || has_line) && content_w >= 2 * content_h;
  const int gap = ui::px(beside ? 10 : 4);
  // The icon in the tile's size on every key, whatever the icon and whatever stands beside it, so keys beside each
  // other match (GitHub #565). Set to large (Button::large_icon) it takes the big font, where the face holds it with
  // its words and the font has the glyph: the boards with more than 4 MB of flash carry every icon in it
  // (large-icons.yaml).
  const lv_font_t *icon_font = w.icon_font;
  // The height a large icon takes above its words: its font's less the twelfth that a Material Design icon leaves empty
  // at either side, or a one-row key on a 4-inch glass would have no room for a large icon over a name by a few pixels.
  int icon_h = lv_font_get_line_height(icon_font);
  if (b.large_icon && has_icon && big_icon_font && font_has(big_icon_font, icon_for(t))) {
    const int words_h = (has_name ? title_height : 0) + (has_line ? value_height : 0);
    const int big = lv_font_get_line_height(big_icon_font), row = beside || !words_h ? big : big - big / 6;
    if (row + (beside || !words_h ? 0 : words_h + gap) <= face_h) {
      icon_font = big_icon_font;
      icon_h = row;
    }
  }
  const int ih = lv_font_get_line_height(icon_font);
  bool icon = has_icon, line = has_line;
  auto total = [&] {
    return beside ? std::max(ih, (has_name ? title_height : 0) + (line ? value_height : 0))
                  : (icon ? icon_h : 0) + (has_name ? title_height : 0) + (line ? value_height : 0) +
                        ((icon && (has_name || line)) ? gap : 0);
  };
  // While Ask first waits for its second tap, its line says so: the icon goes before it does.
  if (asking(w.index) && total() > face_h) icon = false;
  if (total() > face_h) line = false;
  if (total() > face_h && has_name) icon = false;
  set_hidden(w.circle, !icon);
  set_hidden(w.icon, !icon);
  set_hidden(w.title, !has_name);
  set_hidden(w.value, !line);
  if (line) label(w.value, value);
  set_font(w.icon, icon_font);
  if (beside) {
    // [icon] name / line, against the side it is set to.
    const int iw = icon ? ih : 0, text_h = (has_name ? title_height : 0) + (line ? value_height : 0);
    const int text_w = content_w - iw - (icon ? gap : 0);
    const int x0 = b.align == 1 ? 0 : content_w - iw;
    if (icon) place_glyph(w, x0 + iw / 2, top + face_h / 2, ih);
    const int tx = b.align == 1 ? iw + (icon ? gap : 0) : 0;
    int y = top + (face_h - text_h) / 2;
    if (has_name) {
      set_text_align(w.title, align);
      kit::place(w.title, {tx, y, text_w, title_height});
      y += title_height;
    }
    if (line) {
      set_text_align(w.value, align);
      kit::place(w.value, {tx, y, text_w, value_height});
    }
  } else {
    int y = top + (face_h - total()) / 2;
    if (icon) {
      // The icon's box as wide as its glyph, against the side the words stand on.
      place_glyph(w, b.align == 1 ? ih / 2 : b.align == 2 ? content_w - ih / 2 : content_w / 2, y + icon_h / 2, ih);
      y += icon_h + ((has_name || line) ? gap : 0);
    }
    if (has_name) {
      set_text_align(w.title, align);
      kit::place(w.title, {0, y, content_w, title_height});
      y += title_height;
    }
    if (line) {
      set_text_align(w.value, align);
      kit::place(w.value, {0, y, content_w, value_height});
    }
  }
  // What stands on the face goes down with it (press); a card drawn again stands where its key stands now.
  for (auto *o : {w.circle, w.title, w.value}) lv_obj_set_style_translate_y(o, w.cap_sink, 0);
}

void paint(Widgets &w, const Tile &t, bool strong) {
  theme::Cap c = theme::cap(t.button ? t.button->paint() : theme::NEUTRAL, false, strong);
  // On its photo, darkened by the app until white words read on it (button_images.py), its words and icon are the
  // words on a picture.
  if (t.photo_button() && w.picture && !lv_obj_has_flag(w.picture, LV_OBJ_FLAG_HIDDEN))
    c.ink = c.soft = c.icon = theme::hex(theme::CAMERA_INK);
  set_number(w.tile, LV_STYLE_BG_OPA, LV_OPA_TRANSP);
  set_number(w.tile, LV_STYLE_BG_OPA, LV_OPA_TRANSP, LV_STATE_PRESSED);
  set_number(w.tile, LV_STYLE_BORDER_OPA, LV_OPA_TRANSP);
  set_color(w.title, LV_STYLE_TEXT_COLOR, lv_color_hex(c.ink));
  set_color(w.value, LV_STYLE_TEXT_COLOR, lv_color_hex(c.soft));
  set_color(w.icon, LV_STYLE_TEXT_COLOR, lv_color_hex(c.icon));
}

// A button tile (screen.button, docs/BUTTON.md): a tap or a hold does what its press says. A tap that asks first only
// arms the button, which says so on its second line for button_press::ASK_MS; a second tap in that time acts. What the
// press says runs in one order: the app hears it (it runs the Home Assistant action it keeps), then the screen's own,
// then the page.
static int armed_index = -1;
static uint32_t armed_at = 0;
static lv_timer_t *disarm = nullptr;
bool asking(size_t index) { return armed_index == int(index) && button_press::armed(armed_at, esphome::millis()); }
void pressed(size_t index, bool hold) {
  if (index >= model.count || !model.tiles[index].button) return;
  auto &card = model.tiles[index];
  const auto b = card.button;
  const Tile::Press &press = hold ? b->hold : b->tap;
  if (!press.any() || (!hold && card.tap == "none")) return;
  const uint32_t now = esphome::millis();
  if (!allowed(now, TILE_TOUCH + static_cast<int>(index), card.entity)) return;
  if (!hold && b->ask && !asking(index)) {
    const int before = armed_index;
    armed_index = int(index);
    armed_at = std::max<uint32_t>(1, now);
    if (before >= 0 && before != int(index)) refresh_tile(size_t(before));
    refresh_tile(index);
    if (disarm) lv_timer_delete(disarm);
    disarm = lv_timer_create(
        [](lv_timer_t *) {
          disarm = nullptr;
          const int was = armed_index;
          armed_index = -1;
          if (was >= 0 && size_t(was) < model.count) refresh_tile(size_t(was));
        },
        button_press::ASK_MS, nullptr);
    lv_timer_set_repeat_count(disarm, 1);
    return;
  }
  if (armed_index == int(index)) {
    armed_index = -1;
    refresh_tile(index);
  }
  if (press.event) library_event("esphome.screen_button", {{"key", b->key}, {"press", hold ? "hold" : "tap"}});
  if (press.local) button_local(press.local);
  if (press.page) go_to_page(press.page - 1);
}
}  // namespace button_view
