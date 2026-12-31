// A button tile on the glass (docs/BUTTON.md): its key drawn in the card's draw event, the push into its edge, and its
// icon, name and second line laid out on the key's face and painted in the ink its colour reads with (theme::cap), and
// what a tap or a hold does that someone chose for a tile, a button or any other.
//
// Compiled on its own, as meter_view.cpp is: every header of this component lands in main.cpp, and on Xtensa the
// literal pool of one object file must stay within reach of all of its code. In render_slot the button pushed the
// 4-inch Guition (ESP32-S3) out of reach (2026-12-10, "l32r: literal target out of range"); here it costs main.cpp a
// call. What proves it: tests/test_button_cap.cpp (its colours), tools/render/button_pages.py (the glass).
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "runtime_tiles.h"

namespace button_view {
using namespace runtime_tiles;

// What a press of someone's choice costs a tile (catalogue/_tile.yaml `press`): the block and its counts, and the
// heap's own header. The texts it keeps are short enough to live inside it. The chip's sizes, so only its build holds
// it.
#ifdef ESP_PLATFORM
static_assert(sizeof(Tile::Button) + 24 <= tile_catalogue::PRESS_BYTES, "catalogue/_tile.yaml press");
#endif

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
  if (w.spot || w.index >= model.count || !model.tiles[w.index].is_button()) return;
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

void stand(Widgets &w) {
  if (!w.cap_sink) return;
  lv_anim_delete(w.tile, nullptr);
  w.cap_sink = 0;
  for (auto *o : {w.circle, w.title, w.value, w.picture})
    if (o) lv_obj_set_style_translate_y(o, 0, 0);
}

// The side of the square an icon of a font of line height `ih` stands in on a key. center_icon takes the smaller keys'
// font for a glyph whose corners reach past 78 % of its box, which is right for a disc and not for a key's face: a
// glyph's diagonal is at most 1.5 times its font's size, so twice the size keeps every one (tests/test_icon_glyphs.py).
// At 1.5 times, four in ten icons stepped down (GitHub #565).
inline int icon_box(int ih) { return ih * 2; }

// A button (docs/BUTTON.md): its icon, name and second line, each where it has one, on the face of its key (draw),
// which is the card less its foot. In the middle by default, or to the left or the right: a key at least twice as wide
// as it is tall puts its icon beside its words there, any other key above them.
struct Face {
  Widgets &w;
  const Tile &t;
  const Tile::Button &b;
  int width, height;  // the key's face
  int top;            // of the face in the card's room
  const lv_font_t *name_font = nullptr, *icon_font = nullptr;
  bool icon, name, line;  // what stands on it
  bool beside;            // the icon beside its words
  int gap = 0, name_h = 0, line_h = 0;
  int icon_h = 0;  // the height the icon takes above the words

  int glyph_h() const { return lv_font_get_line_height(this->icon_font); }
  int words_h() const { return (this->name ? this->name_h : 0) + (this->line ? this->line_h : 0); }
  int total() const {
    if (this->beside) return std::max(this->icon_h, this->words_h());
    const int words = this->words_h();
    return (this->icon ? this->icon_h : 0) + words + (this->icon && words ? this->gap : 0);
  }
  lv_text_align_t align() const {
    return this->b.align == 1 || (this->beside && !this->b.align) ? LV_TEXT_ALIGN_LEFT
           : this->b.align == 2                                   ? LV_TEXT_ALIGN_RIGHT
                                                                  : LV_TEXT_ALIGN_CENTER;
  }

  void choose_name_font();
  void choose_icon_font();
  void leave_out();
  void place_glyph(int cx, int cy) const;
  void place_words(int x, int y, int room) const;
  void place() const;
};

// Its name in the size chosen for it (Button::size), one of the text steps every board has: the tile name's, the
// headline, the large value, the large title where the board has one. A name wider than its key rolls by (render_slot's
// marquee, dots on a still glass); a step taller than the face takes the largest step that stands on it. Without a
// choice a key says its name in the tile name's size, and a key two rows tall in the page's headline size where the
// whole name fits, as a big key does.
void Face::choose_name_font() {
  this->name_font = this->w.title_font;
  if (this->b.size) {
    const lv_font_t *steps[] = {this->w.title_font, watch_font, watch_value_font,
                                large_title_font ? large_title_font : watch_value_font};
    for (int i = std::min<int>(this->b.size, 4) - 1; i > 0; --i)
      if (steps[i] && lv_font_get_line_height(steps[i]) <= this->height - ui::px(4)) {
        this->name_font = steps[i];
        break;
      }
  } else if (this->t.row_span() >= 2 && !this->w.full && room_label) {
    const lv_font_t *headline = lv_obj_get_style_text_font(room_label, LV_PART_MAIN);
    if (headline && text_width(this->t.name, headline) <= this->width) this->name_font = headline;
  }
  this->name_h = lv_font_get_line_height(this->name_font);
}

// The icon in the tile's size on every key, whatever the icon and whatever stands beside it, so keys beside each other
// match (GitHub #565). Set to large (Button::large_icon) it takes the big font, where the face holds it with its words
// and the font has the glyph: a board with 4 MB of flash has only the domains' own there (docs/ICONS.md).
void Face::choose_icon_font() {
  this->icon_font = this->w.icon_font;
  this->icon_h = this->glyph_h();
  if (this->beside) {
    // Beside its words an icon counts without the twelfth it leaves empty above and below; on a key lower than that it
    // is the small one, never none.
    this->icon_h -= this->icon_h / 6;
    if (this->icon_h > this->height && mini_icon_font) {
      this->icon_font = mini_icon_font;
      this->icon_h = lv_font_get_line_height(mini_icon_font);
    }
  }
  const lv_font_t *const large = this->b.large_icon && this->icon ? large_icon_face(icon_for(this->t)) : nullptr;
  if (!large) return;
  // Above words a large icon takes its font's height less the twelfth that a Material Design icon leaves empty at
  // either side, or a one-row key on a 4-inch glass would have no room for one over a name by a few pixels.
  const int words = this->beside ? 0 : this->words_h(), big = lv_font_get_line_height(large),
            high = words ? big - big / 6 : big;
  if (high + (words ? words + this->gap : 0) > this->height) return;
  this->icon_font = large;
  this->icon_h = high;
}

// What does not fit goes: the second line first, then the icon. While Ask first waits for its second tap, its line says
// so: the icon goes before it does.
void Face::leave_out() {
  if (asking(this->w.index) && this->total() > this->height) this->icon = false;
  if (this->total() > this->height) this->line = false;
  if (this->total() > this->height && this->name) this->icon = false;
}

// The icon's box: a square round its glyph, wide enough that center_icon keeps the size of every glyph (icon_box).
void Face::place_glyph(int cx, int cy) const {
  const int side = icon_box(this->glyph_h());
  kit::place(this->w.circle, {cx - side / 2, cy - side / 2, side, side});
  center_icon(this->w.icon);
}

void Face::place_words(int x, int y, int room) const {
  if (this->name) {
    set_text_align(this->w.title, this->align());
    kit::place(this->w.title, {x, y, room, this->name_h});
    y += this->name_h;
  }
  if (this->line) {
    set_text_align(this->w.value, this->align());
    kit::place(this->w.value, {x, y, room, this->line_h});
  }
}

void Face::place() const {
  const int side = this->glyph_h();
  if (this->beside) {
    // [icon] name / line, against the side it is set to.
    const bool left = this->b.align != 2;
    const int taken = this->icon ? side + this->gap : 0;
    if (this->icon) this->place_glyph(left ? side / 2 : this->width - side + side / 2, this->top + this->height / 2);
    this->place_words(left ? taken : 0, this->top + (this->height - this->words_h()) / 2, this->width - taken);
    return;
  }
  int y = this->top + (this->height - this->total()) / 2;
  if (this->icon) {
    // The icon's box as wide as its glyph, against the side the words stand on.
    const int cx = this->b.align == 1 ? side / 2 : this->b.align == 2 ? this->width - side / 2 : this->width / 2;
    this->place_glyph(cx, y + this->icon_h / 2);
    y += this->icon_h + (this->words_h() ? this->gap : 0);
  }
  this->place_words(0, y, this->width);
}

void layout(Widgets &w, const Tile &t, const std::string &value, int content_w, int content_h) {
  lv_obj_add_flag(w.slider, LV_OBJ_FLAG_HIDDEN);
  hide_panel(w);
  hide_extra(w);
  set_hidden(w.unit, true);
  // A photo of its own lies on the key's face (tile_picture_place, which knows a button's place); any other has none.
  if (t.photo_button()) tile_picture_place(w, t, 0, 0, 0);
  else if (w.picture) lv_obj_add_flag(w.picture, LV_OBJ_FLAG_HIDDEN);
  const auto &b = *t.button;
  const bool icon = !t.icon.empty(), name = !t.name.empty(), line = !value.empty();
  Face face{.w = w,
            .t = t,
            .b = b,
            .width = content_w,
            .height = content_h - foot_of(),
            .top = -foot_of() / 2,
            .icon = icon,
            .name = name,
            .line = line,
            .beside = icon && (name || line) && content_w >= 2 * content_h};
  face.gap = ui::px(face.beside ? 10 : 4);
  face.line_h = lv_font_get_line_height(lv_obj_get_style_text_font(w.value, LV_PART_MAIN));
  face.choose_name_font();
  face.choose_icon_font();
  face.leave_out();
  set_font(w.title, face.name_font);
  set_font(w.icon, face.icon_font);
  set_hidden(w.circle, !face.icon);
  set_hidden(w.icon, !face.icon);
  set_hidden(w.title, !face.name);
  set_hidden(w.value, !face.line);
  if (face.line) label(w.value, value);
  face.place();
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

// The press someone chose for a tile, a button's or any other's (docs/BUTTON.md): a tap or a hold does what its press
// says. A tap that asks first only arms the tile, which says so on its second line for button_press::ASK_MS; a second
// tap in that time acts. What the press says runs in one order: the app hears it (it runs the Home Assistant action it
// keeps), then the screen's own, then the page.
static int armed_index = -1;
static uint32_t armed_at = 0;
static lv_timer_t *disarm = nullptr;
bool asking(size_t index) { return armed_index == int(index) && button_press::armed(armed_at, esphome::millis()); }

static lv_obj_t *sign = nullptr;
void ask_sign(Widgets &w, const Tile &t) {
  const bool asks = asking(w.index) && !t.is_button() &&
                    (w.face || lv_obj_has_flag(w.value, LV_OBJ_FLAG_HIDDEN) || t.live() || t.is_map());
  if (sign && lv_obj_get_parent(sign) == w.tile) lv_obj_delete(sign);  // forgets itself (below)
  if (!asks) return;
  if (sign) lv_obj_delete(sign);
  // Over the whole card, to its very edge, in the card's own ground, its words in the ink that reads on it.
  lv_area_t card, room;
  lv_obj_get_coords(w.tile, &card);
  lv_obj_get_content_coords(w.tile, &room);
  sign = kit::room(w.tile);
  lv_obj_add_flag(sign, LV_OBJ_FLAG_FLOATING);
  lv_obj_add_event_cb(sign, [](lv_event_t *) { sign = nullptr; }, LV_EVENT_DELETE, nullptr);
  kit::place(sign, {card.x1 - room.x1, card.y1 - room.y1, lv_area_get_width(&card), lv_area_get_height(&card)});
  lv_obj_set_style_radius(sign, lv_obj_get_style_radius(w.tile, LV_PART_MAIN), 0);
  lv_obj_set_style_bg_color(sign, theme::color(theme::CARD), 0);
  lv_obj_set_style_bg_opa(sign, LV_OPA_COVER, 0);
  lv_obj_center(kit::words(sign, tr(txt::tile_tap_again),
                           {.w = lv_area_get_width(&room), .font = w.title_font, .align = LV_TEXT_ALIGN_CENTER}));
}

// The tile's own card, as a hold opens it: a camera, an image and a map their full view, everything else its card.
static void open_own(size_t index) {
  auto &t = model.tiles[index];
  if (!fresh() || t.builtin() || t.is_plugin()) return;
  const auto d = t.domain();
  if (d == Domain::CAMERA || d == Domain::IMAGE || t.is_map()) {
    if (camera_supported()) camera_open(t.entity, t.name.empty() ? t.entity : t.name, t.is_map() ? int(index) : -1);
    return;
  }
  if (t.available()) hold_card(index);
}

// The tile's own On / off, with its new stand at once, as its tap set to On / off has it.
static void toggle_own(size_t index) {
  auto &t = model.tiles[index];
  if (!fresh() || t.builtin() || t.is_plugin() || !t.available() || t.waiting(esphome::millis())) return;
  follow_route(index, t, {tile_controls::TapRoute::ACTION, t.service("toggle"), false});
}

void pressed(size_t index, bool hold) {
  if (index >= model.count || !model.tiles[index].button) return;
  auto &card = model.tiles[index];
  const auto b = card.button;
  const Tile::Press &press = hold ? b->hold : b->tap;
  if (!press.any() || press.local == button_press::NOTHING || (!hold && card.is_button() && card.tap == "none")) return;
  const uint32_t now = esphome::millis();
  const int guard = TILE_TOUCH + static_cast<int>(index);
  // A switch takes every clean tap, as the tile's own On / off does (take_entity_tap); anything else keeps the guard.
  const bool switches = press.local == button_press::TOGGLE && !press.event && !(b->ask && !hold);
  if (!(switches ? allowed_wish(now, guard, card.entity) : allowed(now, guard, card.entity))) return;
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
  if (press.local == button_press::CARD) open_own(index);
  else if (press.local == button_press::TOGGLE) toggle_own(index);
  else if (press.local) button_local(press.local);
  if (press.page) go_to_page(press.page - 1);
}
}  // namespace button_view
