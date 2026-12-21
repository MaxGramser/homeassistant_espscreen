#pragma once
// The top bar of every page a tap opens: a tile's card, the effects page and its picker, a light group, the media
// library and its folders, a plugin's card, a camera and a map. One bar, built here: a capsule across the glass (a
// card's ground, rounded at both ends, firmware dev 2026-12-04), a round back key at its left end, the page's name in
// the middle with the state under it where both lines fit, and at most two keys at its right end (a power key, the
// picker's check, the speakers). Each key fills the capsule's height but for a thin inset, so the capsule's ends are
// what a finger aims at. On large glass (8 inches and more, ui::large_glass) the keys are 11 mm; elsewhere the look's,
// and the capsule takes the band the round keys took before it.
//
// **The bar stands on the glass, not on the card.** A card of controls is only a hand wide and stands in the middle of
// wide glass, a card in two columns is wider, a picture fills the glass (overlay_card), but the back key keeps the
// glass's top left corner and the keys at the right its top right one on every one of them. A finger that goes a page
// deeper (a group, one of its lights, that light's effects) and back again finds the key where it left it, on a CYD and
// on a ten-inch panel alike. Its parent may be any page's root: the bar works out where the edge of the glass lies in
// that root's own coordinates (glass_left), so a root that is capped by its padding or by its place needs no help.
//
// What a card puts in the bar of its own, a key that follows its entity or a battery's meter, takes the bar's place for
// it (right_slot) and the room between the keys (middle), so it lines up with the rest without a number of its own.
//
// A name or a state too long for the room between the keys rolls by (rolling_line.h): "Air conditioner living room"
// stood as "Air conditioner livi" under a 4.3-inch glass's power key (2026-12-09). On a still glass it ends in dots.
#include <algorithm>
#include <string>
#include "ui_scale.h"
#ifndef DETAIL_BAR_TEST
#include "lvgl.h"
#include "overlay_card.h"
#include "rolling_line.h"
#include "theme.h"
#endif

namespace detail_bar {


struct Metrics {
  int key, x, y, gap;          // a key's size, its distance from the glass's side and top, the gap between two keys
  int bar_x, bar_y, bar_h, inset;  // the capsule's distance from the glass's side and top, its height, a key's inset in it
};
inline Metrics metrics() {
  const bool large = ui::large();
  const int inset = ui::px(large ? 4 : 3), bar_x = ui::px(large ? 12 : 7), bar_y = ui::px(large ? 8 : 4);
  const int key = std::max(ui::px(large ? 60 : 40), ui::large_glass() ? ui::mm(11) : 0);
  return {key, bar_x + inset, bar_y + inset, ui::px(large ? 10 : 6), bar_x, bar_y, key + 2 * inset, inset};
}
// The bar's foot: where a page's own content may start.
inline int bottom() { const auto m = metrics(); return m.bar_y + m.bar_h; }
// How many children a page's root keeps above its content for the bar that make() built: the capsule, the back key and
// the name (overlay_card::centre leaves them where they are).
constexpr uint32_t PINNED = 3;
#ifndef DETAIL_BAR_TEST  // the sizes above are free of LVGL, for the model tests

// The round keys' glyphs and the name, set once by the core (packages/core.yaml).
inline const lv_font_t *icon_font = nullptr, *title_font = nullptr;
constexpr const char *BACK = "\U000F004D";  // mdi:arrow-left

struct Rect { int x, y, w, h; };

using overlay_card::glass_left;

// The back key's place, and the `i`-th key's from the right (0 at the edge), in `parent`'s coordinates.
// The capsule's place, in `parent`'s coordinates.
inline Rect capsule_slot(const lv_obj_t *parent) {
  const auto m = metrics();
  return {glass_left(parent) + m.bar_x, m.bar_y, overlay_card::screen_width() - 2 * m.bar_x, m.bar_h};
}
inline Rect back_slot(const lv_obj_t *parent) {
  const auto m = metrics();
  return {glass_left(parent) + m.x, m.y, m.key, m.key};
}
inline Rect right_slot(const lv_obj_t *parent, int i = 0) {
  const auto m = metrics();
  return {glass_left(parent) + overlay_card::screen_width() - m.x - m.key - i * (m.key + m.gap), m.y, m.key, m.key};
}
// The room for the name, or for what a card shows there instead (the media card's speaker): between the back key and
// `right` keys at the right, and as much at the left as at the right, so its middle is the glass's middle.
inline Rect middle(const lv_obj_t *parent, int right = 1) {
  const auto m = metrics();
  const int keys = std::max(1, right), side = m.x + keys * m.key + (keys - 1) * m.gap + ui::px(8);
  return {glass_left(parent) + side, m.y, std::max(1, overlay_card::screen_width() - 2 * side), m.key};
}

// A round key of the bar: the key's grey, a little darker under a finger, the glyph in ink in its middle (the glyph is
// its first child, for a card that paints the key its own way).
// The capsule: a card's ground and rim (theme Paint::card), rounded at both ends. Made before the keys, so it lies under
// them; a page on a ground of its own (the media card, a camera) paints it again in its own tone.
inline lv_obj_t *capsule(lv_obj_t *parent) {
  auto *bar = lv_obj_create(parent);
  lv_obj_remove_style_all(bar);
  const Rect at = capsule_slot(parent);
  lv_obj_set_pos(bar, at.x, at.y);
  lv_obj_set_size(bar, at.w, at.h);
  lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_radius(bar, theme::corner(theme::Shape::round_key), 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_add_style(bar, theme::style(theme::Paint::card), 0);
  lv_obj_set_style_border_width(bar, theme::bar_line(), 0);  // a card's hairline (card_parts_lvgl.h)
  return bar;
}
// A capsule on a ground of its own colour (the media card's stage, a camera's dark page): a haze of the words' colour
// over that ground instead of a card's paper, fainter than the keys in it (the media card's are a haze of 40).
inline void hazy(lv_obj_t *bar, uint32_t words) {
  if (!bar) return;
  lv_obj_remove_style(bar, theme::style(theme::Paint::card), 0);
  lv_obj_set_style_border_width(bar, 0, 0);
  theme::wear(bar, theme::haze(words, 22));
}
inline lv_obj_t *key(lv_obj_t *parent, const Rect &at, const char *glyph, lv_event_cb_t handler, void *user = nullptr) {
  auto *key = lv_obj_create(parent);
  lv_obj_remove_style_all(key);
  lv_obj_set_pos(key, at.x, at.y);
  lv_obj_set_size(key, at.w, at.h);
  lv_obj_remove_flag(key, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(key, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_radius(key, theme::corner(theme::Shape::round_key), 0);
  lv_obj_set_style_bg_opa(key, LV_OPA_COVER, 0);
  // On a glass of ink the key's grey is the card's own paper: the rim is what shows where a finger taps.
  theme::ground(key, theme::KEY);
  lv_obj_set_style_bg_color(key, theme::color(theme::KEY_PRESSED), LV_STATE_PRESSED);
  auto *label = lv_label_create(key);
  lv_obj_remove_flag(label, LV_OBJ_FLAG_CLICKABLE);
  if (icon_font) lv_obj_set_style_text_font(label, icon_font, 0);
  lv_obj_set_style_text_color(label, theme::color(theme::INK), 0);
  lv_label_set_text(label, glyph);
  lv_obj_center(label);
  theme::dress(key, theme::Part::key);
  if (handler) lv_obj_add_event_cb(key, handler, LV_EVENT_SHORT_CLICKED, user);
  return key;
}

// The name's room between the back key and `right` keys at the right, on the keys' middle line.
inline Rect title_room(lv_obj_t *title, const lv_obj_t *parent, int right) {
  auto room = middle(parent, right);
  const lv_font_t *font = lv_obj_get_style_text_font(title, LV_PART_MAIN);
  // A name too long for the room that keeps its middle on the glass's takes all there is between the back key and the
  // keys at the right: beside two keys "Living room" stood as "L..." on a narrow glass, with a key's width unused. With
  // no key at the right it takes the room a key would have there ("Heat pump energy" stood as "Heat Pump Ene..." on a
  // standing 4-inch glass, the energy history's device, firmware dev 2026-12-06).
  if (font && right != 1 && lv_obj_check_type(title, &lv_label_class)) {
    lv_point_t need;
    lv_text_get_size(&need, lv_label_get_text(title), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (need.x > room.w) {
      const auto m = metrics();
      const int from = middle(parent, 1).x;
      const int end = right > 1 ? room.x + room.w : glass_left(parent) + overlay_card::screen_width() - m.x - ui::px(8);
      room.x = from;
      room.w = end - from;
    }
  }
  return room;
}
// Put the name in the room between the keys, on the keys' middle line; a name longer than the room rolls by.
inline void place_title(lv_obj_t *title, const lv_obj_t *parent, int right = 1) {
  if (!title) return;
  const auto room = title_room(title, parent, right);
  const lv_font_t *font = lv_obj_get_style_text_font(title, LV_PART_MAIN);
  const int line = font ? lv_font_get_line_height(font) : room.h;
  lv_obj_set_align(title, LV_ALIGN_TOP_LEFT);
  lv_obj_set_pos(title, room.x, room.y + (room.h - line) / 2);
  lv_obj_set_size(title, room.w, line);
  if (lv_obj_check_type(title, &lv_label_class)) rolling_line::roll(title);
}
// A key a page puts in its bar after make() built it (a card's power key, its lamps key: runtime_tiles' bar_key): the
// name and the state under it (state_line) give up the room the key takes and keep their lines, so neither runs under
// it. A thermostat's name stood under its power key, cut there, as the bar had given it the whole width (2026-12-09).
// `right`: how many keys stand at the right now. Only ever narrows: a key at the second place before the first's
// leaves the room the second gave.
inline void make_room(const lv_obj_t *parent, lv_obj_t *title, lv_obj_t *state, int right) {
  if (!title) return;
  const auto room = title_room(title, parent, right);
  if (room.w >= lv_obj_get_style_width(title, LV_PART_MAIN)) return;
  for (auto *line : {title, state})
    if (line) {
      lv_obj_set_x(line, room.x);
      lv_obj_set_width(line, room.w);
    }
}

struct Key { const char *glyph = nullptr; lv_event_cb_t handler = nullptr; void *user = nullptr; };
struct Bar { lv_obj_t *capsule = nullptr, *back = nullptr, *title = nullptr, *right[2] = {nullptr, nullptr}; };

inline void put(lv_obj_t *obj, const Rect &at) {
  lv_obj_set_align(obj, LV_ALIGN_TOP_LEFT);
  lv_obj_set_pos(obj, at.x, at.y);
  lv_obj_set_size(obj, at.w, at.h);
}
// Put a bar's parts in their places: the back key, the keys at the right that show (the first at the edge), and the
// name in the room they leave. make() builds a bar and places it; a bar whose parts are declared elsewhere (the colour
// card's, in packages/core.yaml) is placed the same way, again whenever a key at the right comes or goes.
inline void place(lv_obj_t *parent, const Bar &bar) {
  if (bar.back) put(bar.back, back_slot(parent));
  int count = 0;
  for (auto *k : bar.right)
    if (k && !lv_obj_has_flag(k, LV_OBJ_FLAG_HIDDEN)) put(k, right_slot(parent, count++));
  place_title(bar.title, parent, count);
}

// The whole bar: the capsule, the back key and the name first (a card centred under its bar keeps these PINNED children
// where they are, overlay_card::centre), then the keys at the right, the first at the edge.
inline Bar make(lv_obj_t *parent, const std::string &title, Key back, Key right = {}, Key right2 = {}) {
  Bar bar;
  bar.capsule = capsule(parent);
  bar.back = key(parent, back_slot(parent), back.glyph ? back.glyph : BACK, back.handler, back.user);
  bar.title = lv_label_create(parent);
  lv_obj_remove_flag(bar.title, LV_OBJ_FLAG_CLICKABLE);
  if (title_font) lv_obj_set_style_text_font(bar.title, title_font, 0);
  lv_obj_set_style_text_color(bar.title, theme::color(theme::INK), 0);
  lv_obj_set_style_text_align(bar.title, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(bar.title, title.c_str());
  int count = 0;
  for (const Key &k : {right, right2})
    if (k.glyph) { bar.right[count] = key(parent, right_slot(parent, count), k.glyph, k.handler, k.user); ++count; }
  place(parent, bar);
  return bar;
}

// The state under the name, in the capsule (firmware dev, 2026-12-04): a card that says its state ("Eco · Now 48.5°")
// says it here when the name and it fit the capsule's height one above the other, and the line under the bar it had
// before goes. nullptr where they do not fit: the card keeps its own line under the bar. The name moves up so the two
// stand together in the capsule's middle; the line takes the name's room and is painted by the card (card_bind).
inline lv_obj_t *state_line(lv_obj_t *parent, Bar &bar, const lv_font_t *font) {
  if (!bar.title || !font || !title_font) return nullptr;
  const auto m = metrics();
  const int name = lv_font_get_line_height(title_font), line = lv_font_get_line_height(font);
  if (name + line > m.bar_h - 2 * m.inset) return nullptr;
  auto *state = lv_label_create(parent);
  lv_obj_remove_flag(state, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_text_font(state, font, 0);
  lv_obj_set_style_text_color(state, theme::color(theme::MUTED), 0);
  lv_obj_set_style_text_align(state, LV_TEXT_ALIGN_CENTER, 0);
  // The name's place as place_title set it (its style: LVGL lays the page out only after this).
  const int x = lv_obj_get_style_x(bar.title, LV_PART_MAIN), y = lv_obj_get_style_y(bar.title, LV_PART_MAIN);
  const int w = lv_obj_get_style_width(bar.title, LV_PART_MAIN), top = y + name / 2 - (name + line) / 2;
  lv_obj_set_y(bar.title, top);
  lv_obj_set_pos(state, x, top + name);
  lv_obj_set_size(state, w, line);
  rolling_line::roll(state);
  lv_obj_set_user_data(state, bar.title);  // drop_state() puts the name back
  return state;
}
// A card that says its state in a way of its own (the weather, a light, a remote, an alarm) takes the line away again:
// hidden, and the name back in the capsule's middle. Any other line is only hidden.
inline void drop_state(lv_obj_t *state) {
  if (!state) return;
  lv_obj_add_flag(state, LV_OBJ_FLAG_HIDDEN);
  auto *title = static_cast<lv_obj_t *>(lv_obj_get_user_data(state));
  if (!title || !title_font) return;
  const auto m = metrics();
  lv_obj_set_y(title, m.y + (m.key - lv_font_get_line_height(title_font)) / 2);
}

#endif  // DETAIL_BAR_TEST
}  // namespace detail_bar
