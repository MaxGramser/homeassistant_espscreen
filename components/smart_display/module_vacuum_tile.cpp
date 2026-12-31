// A robot vacuum's larger tile on the glass (docs/VACUUM.md, "A larger tile"), of the module vacuum_card (tier full):
// vacuum_tile.h places the parts, this file paints them and takes their taps.
//
// Three objects in the card's extra layer, each a card's padding larger than its content so the ground runs to the
// card's edges: a canvas under the map (the ground), the map's picture (the tile's own, the app paints it through the
// source vacuum:<entity> at the map's exact size, docs/PICTURES.md), and a canvas over it (the rooms, the routines, how
// far a run is, and the line with the robot's icon, name, state and keys). The canvas over it takes the finger: a part
// under it acts and is drawn pressed; anywhere else the tap is the card's own (its card opens).
//
// What a robot has decides what is drawn, as Home Assistant's own dialog does: its keys (vacuum_model::first_key,
// tile_second_key), its map, its rooms linked to areas, its routines. The rooms picked are the tile's own, for its
// robot, until they are cleaned or the robot is another. The cleaning mode is the card's.
//
// Compiled on its own, as module_vacuum_card.cpp is: on Xtensa the literal pool of one object file must stay within
// reach of all of its code.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_VACUUM_CARD
#include "esphome/core/log.h"
#include "runtime_tiles.h"
#include "draw_text.h"
#include "vacuum_tile.h"
#include "battery_status.h"
#include "module_vacuum_floor.h"

namespace runtime_tiles {
namespace vacuum_face {
namespace vt = vacuum_tile;
using vacuum_model::Key;

const char *const PLAY = "\U000F040A", *const PAUSE = "\U000F03E4", *const STOP = "\U000F04DB",
                  *const DOCK = "\U000F05F8", *const MORE = "\U000F01D8", *const AREA = "\U000F0FE6",
                  *const ROBOT = "\U000F070D", *const CHARGING = "\U000F0084";

struct View : FaceState {
  ~View() override {
    if (scene) vacuum_floor::release(scene);
  }
  std::string entity;          // the robot the picks are for
  std::vector<uint8_t> picks;  // rooms in the order of the taps
  vt::Input input;
  vt::Layout plan;
  vt::Hit pressed;  // the part under the finger, drawn pressed
  std::shared_ptr<const vacuum_model::Data> data;
  vacuum_floor::Scene *scene = nullptr;  // the floor it drives on, or the robot on its map
};

// The tile's parts (Widgets::parts), from the ground up.
constexpr unsigned UNDER = 0, MAP = 1, OVER = 2, SCENE = 3;
static bool floors(const std::string &face) { return face == "floor" || face == "floor_wood"; }

// ---- What the robot has ----
inline const vacuum_model::Data *data_of(const Tile &t) { return t.extra().vacuum.get(); }
bool shows(const Tile &t) {
  return t.domain() == Domain::VACUUM && (floors(t.controls) || t.controls == "map" || t.controls == "rooms" ||
                                          t.controls == "routines" || t.controls == "map_rooms");
}

static bool has_map(const Tile &t) {
  const auto *d = data_of(t);
  return d && d->has_map() && camera_supported() && (t.controls == "map" || t.controls == "map_rooms");
}

static vacuum_model::Can can_of(const Tile &t) { return vacuum_model::can(t.supported); }
static bool starting(const Tile &t) { return vacuum_live::starting(t.state); }
// The second key; while the robot starts it is Dock, so it can still be called back.
static Key second_of(const Tile &t) { return vacuum_model::tile_second_key(t.state, can_of(t)); }

// ---- Words and the board's faces ----
static const lv_font_t *face(vt::Face f) {
  switch (f) {
    case vt::LABEL: return label_font ? label_font : detail_font;
    case vt::SMALL: return small_font ? small_font : detail_font;
    case vt::MINI: return mini_icon_font ? mini_icon_font : detail_font;
    case vt::ICON: return tile_icon_font();
    default: return watch_icon_font ? watch_icon_font : (mini_icon_font ? mini_icon_font : detail_font);
  }
}

static vt::Measure measure() {
  vt::Measure m;
  for (int i = 0; i < vt::FACES; ++i) m.line[i] = lv_font_get_line_height(face(static_cast<vt::Face>(i)));
  m.circle = widgets[0].base_circle > 0 ? widgets[0].base_circle : ui::px(ui::large() ? 54 : 36);
  m.width = [](vt::Face f, const std::string &s) { return text_width(s, face(f)); };
  return m;
}

// A line that never leaves its box: too long ends in three dots, as a label of LVGL's does.
static std::string fit(vt::Face f, const std::string &s, int w) {
  const lv_font_t *font = face(f);
  if (w <= 0) return "";
  if (text_width(s, font) <= w) return s;
  std::string out = s;
  while (!out.empty()) {
    do out.pop_back();
    while (!out.empty() && (static_cast<uint8_t>(out.back()) & 0xC0) == 0x80);
    if (!out.empty() && (static_cast<uint8_t>(out.back()) & 0x80)) {
      out.pop_back();
      continue;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (text_width(out + "...", font) <= w) return out + "...";
  }
  return "";
}

static std::string room_glyph(uint32_t icon) {
  lv_font_glyph_dsc_t g;
  const lv_font_t *f = face(vt::MINI);
  return icon && f && lv_font_get_glyph_dsc(f, &g, icon, 0) ? tile_icon::utf8(icon) : AREA;
}

// Home Assistant's battery icon for the level, in tens (battery_status::LEVEL_GLYPHS, tile icons all of them).
static std::string battery_glyph(float level) {
  const int round = battery_status::tens(level);
  return tile_icon::utf8(battery_status::LEVEL_GLYPHS[round < 1 ? 1 : round > 10 ? 10 : round]);
}

static const char *key_icon(Key k) {
  switch (k) {
    case Key::PAUSE: return PAUSE;
    case Key::STOP: return STOP;
    case Key::DOCK: return DOCK;
    default: return PLAY;
  }
}

static std::string state_words(const Tile &t, const View &v) {
  const auto *d = v.data.get();
  if (t.available() && t.extra().notice_said(t.state)) return vacuum_notices::words(t);
  // Why it stopped where the robot says, else Home Assistant's word.
  if (t.state == "error" && d && !d->error.empty()) return d->error;
  std::string words = vacuum_badge_text(t);
  // How far it is, and the room it is in.
  if ((t.state == "cleaning" || t.state == "paused") && v.input.progress >= 0)
    words += "  ·  " + screen_text::percent(v.input.progress);
  if (t.state == "cleaning" && !t.extra().room.empty()) words += "  ·  " + t.extra().room;
  return words;
}

// ---- Painting: the plan's boxes in the canvas's coordinates (the card's content) ----
struct Pen {
  lv_layer_t *layer;
  int ox, oy;
  void box(const vt::Box &b, uint32_t colour, int radius, int border = 0, uint32_t line = 0) const {
    if (b.empty()) return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(colour);
    d.bg_opa = LV_OPA_COVER;
    d.radius = radius;
    if (border) {
      d.border_width = border;
      d.border_color = lv_color_hex(line);
      d.border_opa = LV_OPA_COVER;
    }
    lv_area_t a{ox + b.x, oy + b.y, ox + b.x + b.w - 1, oy + b.y + b.h - 1};
    lv_draw_rect(layer, &d, &a);
  }
  // A key's ground, or the rail a row of keys stands on. Where its colour is the card's own it is a shape only by a
  // line around it: none on a glass that is lit, whose key is a shade away from its frame, and a rim on a glass of ink
  // (theme::shape_rim), where a room or a mode stood as a loose glyph without it.
  void key(const vt::Box &b, uint32_t colour, int radius) const {
    const bool paper = colour == theme::hex(theme::CARD) || colour == theme::hex(theme::TRACK);
    box(b, colour, radius, paper ? theme::shape_rim() : 0, theme::hex(theme::INK));
  }
  void text(vt::Face f, const std::string &s, int x, int y, int w, uint32_t colour,
            lv_text_align_t align = LV_TEXT_ALIGN_LEFT) const {
    const lv_font_t *font = face(f);
    if (s.empty() || w <= 0 || !font) return;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = font;
    d.color = lv_color_hex(colour);
    d.text = s.c_str();
    // The string here is often a temporary (fit(), std::to_string): draw_text::label has LVGL copy it.
    d.align = align;
    if (align == LV_TEXT_ALIGN_LEFT) d.flag = LV_TEXT_FLAG_EXPAND;
    const int h = lv_font_get_line_height(font);
    lv_area_t a{ox + x, oy + y, ox + x + w - 1, oy + y + h - 1};
    draw_text::label(layer, d, a);
  }
  // A glyph in the middle of a box.
  void glyph(vt::Face f, const std::string &g, const vt::Box &b, uint32_t colour) const {
    const lv_font_t *font = face(f);
    if (!font) return;
    text(f, g, b.x, b.y + (b.h - lv_font_get_line_height(font)) / 2, b.w, colour, LV_TEXT_ALIGN_CENTER);
  }
};

static View *view_of(lv_obj_t *canvas) { return state_under<View>(canvas, Drawn::VACUUM); }
static const Tile *tile_of(lv_obj_t *canvas) {
  const Widgets *owner = card_of(canvas);
  return owner && owner->index < model.count ? &model.tiles[owner->index] : nullptr;
}

static uint32_t pressed(uint32_t colour, bool on) { return on ? theme::pressed(colour) : colour; }

// The canvases are a card's padding larger than its content on every side: the plan's boxes are the content's.
static Pen pen_of(lv_event_t *e, lv_obj_t *canvas, const View &v) {
  lv_area_t a;
  lv_obj_get_coords(canvas, &a);
  return Pen{lv_event_get_layer(e), a.x1 + v.input.pad, a.y1 + v.input.pad_top};
}

// Under the map: the ground, out to the card's edges, round where the card is.
static void draw_under(lv_event_t *e) {
  auto *canvas = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  runtime_tiles::CardScope look(canvas);  // drawn by LVGL, in its card's look (docs/THEME.md "A card's look")
  View *v = view_of(canvas);
  if (!v || v->plan.hero.empty()) return;
  const Pen pen = pen_of(e, canvas, *v);
  const vt::Box &h = v->plan.hero;
  const uint32_t track = theme::hex(theme::TRACK);
  const int r = std::min(v->input.radius, h.h / 2);
  pen.box(h, track, r);
  pen.box({h.x, h.y + r, h.w, h.h - r}, track, 0);
}

// Over the map: everything else, a function for each part of the plan.
struct TilePainter {
  const Pen pen;
  const Tile &t;
  const View &v;
  const vt::Layout &l = v.plan;
  const vacuum_model::Data *d = v.data.get();
  const uint32_t ink = theme::hex(theme::INK), muted = theme::hex(theme::MUTED), card = theme::hex(theme::CARD),
                 track = theme::hex(theme::TRACK), slate = theme::hex(theme::SLATE), accent = theme::hex(theme::ACCENT),
                 on_accent = theme::hex(theme::ON_ACCENT), off = theme::hex(theme::OFF);
  const int label_h = lv_font_get_line_height(face(vt::LABEL)), small_h = lv_font_get_line_height(face(vt::SMALL));
  const int gap = ui::px(3);  // between a room's disc and its name

  bool down(vt::HitKind kind, int arg = 0) const { return v.pressed.kind == kind && v.pressed.arg == arg; }
  bool shows(const char *a, const char *b) const { return v.input.face == a || v.input.face == b; }
  static int middle(const vt::Box &b, int h) { return b.y + (b.h - h) / 2; }
  // Small words on the middle line of a box, cut to it.
  void line(const vt::Box &b, int x, int w, const std::string &words, uint32_t colour,
            lv_text_align_t align = LV_TEXT_ALIGN_LEFT) const {
    pen.text(vt::SMALL, fit(vt::SMALL, words, w), x, middle(b, small_h), w, colour, align);
  }
  // A number on a disc of its own: a room's place in the order, how many rooms are picked.
  void number(const vt::Box &b, size_t n, bool filled) const {
    if (filled) pen.box(b, accent, b.w / 2);
    else pen.box(b, card, b.w / 2, 2, accent);
    pen.text(vt::SMALL, std::to_string(n), b.x, middle(b, small_h), b.w, filled ? on_accent : accent,
             LV_TEXT_ALIGN_CENTER);
  }

  // The map is the picture's own; a robot without its map shows itself. Nothing is written over the map: the room the
  // robot is in stands in the state.
  void no_map() const {
    if (shows("map", "map_rooms") && l.map.empty() && l.rooms.empty() && l.more.empty())
      pen.glyph(vt::ICON, ROBOT, l.inner, slate);
  }

  // The rooms: a disc with its icon over its name, or its name alone beside a map; picked in blue with its place in
  // the order.
  vt::Face room_icon() const { return l.big_icons ? vt::ICON : vt::MINI; }
  int badge() const { return small_h + ui::px(2); }
  vt::Box disc_of(const vt::Box &p) const {
    const int c = l.room_circle;
    return {p.x + (p.w - c) / 2, p.y + (p.h - c - gap - small_h) / 2, c, c};
  }
  void rooms() const {
    if (!d) return;
    for (const auto &p : l.rooms) {
      if (p.index >= static_cast<int>(d->rooms.size())) continue;
      const int place = vacuum_model::place(v.picks, static_cast<uint8_t>(p.index));
      if (l.words) room_name(p, d->rooms[p.index].name, place, down(vt::HIT_ROOM, p.index));
      else room_disc(p, d->rooms[p.index], place, down(vt::HIT_ROOM, p.index));
    }
  }
  void room_name(const vt::Box &p, const std::string &name, int place, bool held) const {
    if (held) pen.box(p, theme::pressed(track), p.h / 2);
    int x = p.x + ui::px(6);
    if (place) {
      number({x, middle(p, badge()), badge(), badge()}, place, true);
      x += badge() + ui::px(5);
    }
    line(p, x, p.x + p.w - ui::px(6) - x, name, ink);
  }
  void room_disc(const vt::Box &p, const vacuum_model::Room &room, int place, bool held) const {
    const vt::Box disc = disc_of(p);
    pen.key(disc, pressed(place ? accent : card, held), disc.w / 2);
    pen.glyph(room_icon(), room_glyph(room.icon), disc, place ? on_accent : slate);
    const int w = p.w - ui::px(4);
    pen.text(vt::SMALL, fit(vt::SMALL, room.name, w), p.x + ui::px(2), disc.y + disc.h + gap, w, ink,
             LV_TEXT_ALIGN_CENTER);
    const int n = badge();
    if (place) number({disc.x + disc.w - n * 3 / 4, disc.y - n / 4, n, n}, place, false);
  }
  // The rest of the rooms are on the card: a pick among them says so in blue.
  void more_rooms() const {
    if (l.more.empty()) return;
    const bool hides = std::any_of(v.picks.begin(), v.picks.end(), [&](uint8_t k) { return k >= l.rooms.size(); });
    const bool held = down(vt::HIT_MORE, 0);
    const std::string words = "+" + std::to_string(l.more.count);
    if (l.words) {
      if (held) pen.box(l.more, theme::pressed(track), l.more.h / 2);
      pen.text(vt::SMALL, words, l.more.x + ui::px(6), middle(l.more, small_h), l.more.w - ui::px(12),
               hides ? accent : muted);
      return;
    }
    const vt::Box disc = disc_of(l.more);
    pen.box(disc, pressed(card, held), disc.w / 2, hides ? 2 : theme::shape_rim(), hides ? accent : ink);
    pen.glyph(room_icon(), MORE, disc, hides ? accent : slate);
    pen.text(vt::SMALL, words, l.more.x, disc.y + disc.h + gap, l.more.w, hides ? accent : muted, LV_TEXT_ALIGN_CENTER);
  }
  // A robot that cleans by area with no room linked yet: Home Assistant's own words, which the card explains.
  void no_rooms() const {
    if (v.input.face == "rooms" && d && d->rooms.empty() && !l.inner.empty())
      line(l.inner, l.inner.x, l.inner.w, tr(txt::vacuum_no_rooms), muted, LV_TEXT_ALIGN_CENTER);
  }

  // The routines: a play mark and the name; a tap runs one.
  void routines() const {
    const int mark = text_width(PLAY, face(vt::MINI));
    for (const auto &p : l.routines) {
      if (!d || p.index >= static_cast<int>(d->routines.size())) continue;
      if (down(vt::HIT_ROUTINE, p.index)) pen.box(p, theme::pressed(track), p.h / 2);
      pen.glyph(vt::MINI, PLAY, {p.x + ui::px(4), p.y, mark, p.h}, slate);
      const int x = p.x + ui::px(4) + mark + ui::px(8);
      line(p, x, p.x + p.w - ui::px(6) - x, d->routines[p.index].name, ink);
    }
    const auto &p = l.routines_more;
    if (p.empty()) return;
    if (down(vt::HIT_MORE, 1)) pen.box(p, theme::pressed(track), p.h / 2);
    pen.text(vt::SMALL, "+" + std::to_string(p.count), p.x + ui::px(6), middle(p, small_h), p.w - ui::px(12), muted);
  }

  // How far the run is, on the seam: the way still to go a hairline, the way done the thick part, so a glass of ink,
  // where both are ink, says it too. Blue while it cleans and grey while it waits.
  void progress() const {
    if (l.seam.empty()) return;
    const int hair = std::min(theme::hairline(), l.seam.h - 2);
    pen.box({l.seam.x, l.seam.y + l.seam.h - hair, l.seam.w, hair}, theme::hex(theme::LINE), 0);
    pen.box({l.seam.x, l.seam.y, l.seam_fill, l.seam.h}, t.state == "cleaning" ? accent : off, 0);
  }

  // The line under it all: the circle as every tile has it, the name with the battery, the state.
  bool error() const { return t.state == "error"; }
  int name_y() const { return l.text.y + (l.text.h - label_h - ui::px(2) - small_h) / 2; }
  void circle() const {
    if (l.circle.empty()) return;
    const uint32_t colour = error() ? theme::ha::RED : t.active() ? tile_controls::accent(t) : theme::STATE_OFF;
    pen.box(l.circle, t.available() ? theme::field(colour, 38) : track, l.circle.w / 2);
    pen.glyph(vt::ICON, icon_for(t), l.circle, t.available() ? theme::icon(colour) : off);
    if (const auto *n = vacuum_notices::shown(t))
      vacuum_notices::badge(pen.layer, pen.ox + l.circle.x + l.circle.w + ui::px(3), pen.oy + l.circle.y - ui::px(1),
                            vacuum_notices::badge_size(), n->level, card);
  }
  void name_and_battery() const {
    std::string level;
    int room = l.text.w;
    if (l.battery && std::isfinite(t.battery)) {
      level = screen_text::percent(static_cast<int>(std::lround(t.battery)));
      room -= ui::px(8) + text_width("M", face(vt::WATCH_ICON)) + ui::px(3) + text_width(level, face(vt::SMALL));
    }
    const std::string name = fit(vt::LABEL, t.name.empty() ? t.entity : t.name, std::max(room, 0));
    pen.text(vt::LABEL, name, l.text.x, name_y(), l.text.w, ink);
    if (!level.empty() && room > 0) battery(l.text.x + text_width(name, face(vt::LABEL)) + ui::px(8), level);
  }
  void battery(int x, const std::string &level) const {
    const bool charging = t.extra().charging;
    const std::string icon = charging ? CHARGING : battery_glyph(t.battery);
    const uint32_t colour = charging          ? theme::foreground(theme::ha::CHARGING)
                            : t.battery <= 20 ? theme::foreground(theme::ha::RED)
                                              : slate;
    const int w = text_width(icon, face(vt::WATCH_ICON)), y = name_y();
    pen.glyph(vt::WATCH_ICON, icon, {x, y, w, label_h}, colour);
    pen.text(vt::SMALL, level, x + w + ui::px(3), y + (label_h - small_h) / 2, l.text.x + l.text.w - x - w, muted);
  }
  void state() const {
    std::string words = state_words(t, v);
    if (error() && text_width(words, face(vt::SMALL)) > l.text.w) words = tr(txt::ha_vacuum_error);
    pen.text(vt::SMALL, fit(vt::SMALL, words, l.text.w), l.text.x, name_y() + label_h + ui::px(2), l.text.w,
             vacuum_notices::shown(t) && t.extra().notice_said(t.state) ? vacuum_notices::ink(t.extra().notice()->level)
             : error()                                                  ? theme::foreground(theme::ha::RED)
                                                                        : muted);
  }

  // The keys: a robot that is not there has none. The word that opens the rooms and the second key stand quiet on
  // grey, the first in blue, with the rooms picked on it.
  void keys() const {
    if (!t.available()) return;
    const bool wait = t.loading(esphome::millis()) || !fresh(), begins = starting(t);
    if (!l.pill.empty()) {
      pen.key(l.pill, pressed(track, v.pressed.kind == vt::HIT_PILL), l.pill.h / 2);
      pen.text(vt::LABEL, v.input.pill, l.pill.x, middle(l.pill, label_h), l.pill.w, ink, LV_TEXT_ALIGN_CENTER);
    }
    const Key second = second_of(t), first = vacuum_model::first_key(t.state, can_of(t));
    if (!l.second.empty() && second != Key::NONE) {
      pen.key(l.second, pressed(track, v.pressed.kind == vt::HIT_SECOND), l.second.h / 2);
      pen.glyph(vt::MINI, key_icon(second), l.second, wait ? muted : ink);
    }
    if (first == Key::NONE) return;
    if (begins) pen.key(l.first, track, l.first.h / 2);  // it was pressed: nothing to press until the robot answers
    else pen.box(l.first, wait ? off : pressed(accent, v.pressed.kind == vt::HIT_FIRST), l.first.h / 2);
    pen.glyph(vt::MINI, key_icon(first), l.first, begins ? muted : on_accent);
    if (first != Key::START || v.picks.empty() || !shows("rooms", "map_rooms")) return;
    const int n = std::max(small_h, l.first.h * 2 / 5);
    number({l.first.x + l.first.w - n, l.first.y, n, n}, v.picks.size(), false);
  }
};

static void draw_over(lv_event_t *e) {
  auto *canvas = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  runtime_tiles::CardScope look(canvas);  // drawn by LVGL, in its card's look (docs/THEME.md "A card's look")
  const View *v = view_of(canvas);
  const Tile *t = tile_of(canvas);
  if (!v || !t) return;
  const TilePainter p{pen_of(e, canvas, *v), *t, *v};
  p.no_map();
  p.rooms();
  p.more_rooms();
  p.no_rooms();
  p.routines();
  p.progress();
  p.circle();
  p.name_and_battery();
  p.state();
  p.keys();
}

static void draw_scene(lv_event_t *e) {
  auto *canvas = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  runtime_tiles::CardScope look(canvas);
  if (View *v = view_of(canvas)) vacuum_floor::paint(v->scene, e);
}

// ---- The finger ----
static vt::Hit hit_at(Widgets &w, lv_obj_t *canvas) {
  View *v = state_of<View>(w, Drawn::VACUUM);
  auto *input = lv_indev_active();
  if (!v || !input) return {};
  lv_point_t p;
  lv_indev_get_point(input, &p);
  lv_area_t a;
  lv_obj_get_coords(canvas, &a);
  return vt::hit(v->plan, p.x - a.x1 - v->input.pad, p.y - a.y1 - v->input.pad_top);
}

static void finger(lv_event_t *e) {
  auto *canvas = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  Widgets *w = card_of(canvas);
  View *view = w ? state_of<View>(*w, Drawn::VACUUM) : nullptr;
  if (!view || !w->tile) return;
  View &v = *view;
  const lv_event_code_t code = lv_event_get_code(e);
  if (code == LV_EVENT_PRESSED) v.pressed = hit_at(*w, canvas);
  // The robot on its floor may be taken along by the finger; the page and the card keep off it meanwhile.
  if (w->index < model.count && v.pressed.kind == vt::HIT_NONE && model.tiles[w->index].available()) {
    Tile &t = model.tiles[w->index];
    const auto took = vacuum_floor::finger(v.scene, code, t.state);
    if (took != vacuum_floor::Took::NOTHING) {
      captured_slider = code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING ? canvas : nullptr;
      if (took == vacuum_floor::Took::START && fresh()) command(t, "vacuum.start");
      if (took == vacuum_floor::Took::HOME && fresh() && can_of(t).dock) command(t, "vacuum.return_to_base");
      return;
    }
    if (captured_slider == canvas) captured_slider = nullptr;
  }
  if (code == LV_EVENT_PRESSING) return;
  if (code == LV_EVENT_PRESSED) {
    // A part shows its own press; anywhere else the card does, as every card.
    if (v.pressed.kind == vt::HIT_NONE) lv_obj_add_state(w->tile, LV_STATE_PRESSED);
    lv_obj_invalidate(canvas);
    return;
  }
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    if (v.pressed.kind == vt::HIT_NONE) lv_obj_remove_state(w->tile, LV_STATE_PRESSED);
    v.pressed = {};
    lv_obj_invalidate(canvas);
    return;
  }
  // A tap beside the parts and every hold are the card's own: its card opens.
  if (code == LV_EVENT_LONG_PRESSED || hit_at(*w, canvas).kind == vt::HIT_NONE) {
    lv_obj_send_event(w->tile, code, nullptr);
    return;
  }
  if (code == LV_EVENT_SHORT_CLICKED && w->index < model.count) card_tap(*w, model.tiles[w->index]);
}

// ---- Drawing the face ----
static lv_obj_t *canvas(lv_obj_t *parent, lv_event_cb_t draw, bool takes_finger) {
  auto *o = kit::canvas(parent, draw);
  if (!takes_finger) return o;
  lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
  for (auto code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_SHORT_CLICKED,
                    LV_EVENT_LONG_PRESSED})
    lv_obj_add_event_cb(o, finger, code, nullptr);
  return o;
}

static void replan(Widgets &w, const Tile &t, int width, int height) {
  View &v = state_on<View>(w);
  const auto *d = data_of(t);
  v.data = t.extra().vacuum;
  vt::Input &in = v.input;
  in = vt::Input();
  in.face = t.controls;
  in.width = width;
  in.height = height;
  if (d) {
    for (const auto &r : d->rooms) in.rooms.push_back(r.name);
    for (const auto &r : d->routines) in.routines.push_back(r.name);
  }
  // Cleaning per room only where the robot can (Home Assistant's CLEAN_AREA).
  if (!can_of(t).by_area) in.rooms.clear();
  in.map = has_map(t);
  in.second = t.available() && second_of(t) != Key::NONE;
  // Beside a map alone, a word opens the rooms on the card, where the robot cleans by area.
  if (in.face == "map" && d && can_of(t).by_area && d->by_room()) in.pill = tr(txt::vacuum_by_room);
  in.state = t.state;
  in.battery = std::isfinite(t.battery) ? static_cast<int>(std::lround(t.battery)) : -1;
  in.progress = d && (t.state == "cleaning" || t.state == "paused") ? d->progress : -1;
  in.radius = lv_obj_get_style_radius(w.tile, LV_PART_MAIN);
  in.pad = lv_obj_get_style_pad_left(w.tile, LV_PART_MAIN);
  // A low card keeps less padding over and under its content (pad_vertical): the ground reaches the card's edge there.
  in.pad_top = lv_obj_get_style_pad_top(w.tile, LV_PART_MAIN);
  v.plan = vt::plan(measure(), in);
}

// What moves in the ground: the floor over all of it, or the robot over its map.
static void stand_scene(Widgets &w, const Tile &t) {
  View &v = state_on<View>(w);
  auto *scene = w.parts[SCENE];
  const bool floor = floors(v.input.face);
  const vt::Box &b = floor ? v.plan.hero : v.plan.map;
  const vacuum_floor::Robot robot{t.entity, t.state, v.data ? v.data->progress : -1, starting(t),
                                  v.data && v.data->own_map()};
  bool shown = false;
  if (!b.empty()) {
    lv_obj_remove_flag(scene, LV_OBJ_FLAG_HIDDEN);
    kit::place(scene, {b.x, b.y, b.w, b.h});
    if (floor) {
      vacuum_floor::floor(v.scene, scene, robot, v.input.face == "floor_wood", v.input.radius);
      shown = true;
    } else shown = vacuum_floor::map(v.scene, scene, robot);
  }
  if (!shown) lv_obj_add_flag(scene, LV_OBJ_FLAG_HIDDEN);
}

// A robot's place came: its maps on this page follow.
void moved(const std::string &entity) {
  for (auto &w : widgets) {
    const View *v = state_of<View>(w, Drawn::VACUUM);
    if (v && w.index < model.count && model.tiles[w.index].entity == entity && !floors(v->input.face))
      stand_scene(w, model.tiles[w.index]);
  }
}

void render(Widgets &w, const Tile &t, int width, int height) {
  begin_extra(w, Drawn::VACUUM, width, height);
  View &v = state_on<View>(w);
  // The picks are the robot's: another robot in this slot starts without any, rooms gone are dropped.
  if (v.entity != t.entity) {
    v.entity = t.entity;
    v.picks.clear();
    v.pressed = {};
  }
  if (const auto *d = data_of(t)) vacuum_model::keep_valid(v.picks, d->rooms.size());
  auto *&under = w.parts[UNDER];
  auto *&map = w.parts[MAP];
  auto *&over = w.parts[OVER];
  if (!under) under = canvas(w.extra, draw_under, false);
#if LV_USE_IMAGE
  if (!map) {
    map = lv_image_create(w.extra);
    lv_obj_remove_flag(map, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(map, LV_OBJ_FLAG_HIDDEN);
  }
#endif
  auto *&scene = w.parts[SCENE];
  if (!scene) scene = canvas(w.extra, draw_scene, false);
  if (!over) over = canvas(w.extra, draw_over, true);
  replan(w, t, width, height);
  // The ground runs to the card's edges: the canvases take the card's padding too, and the layer shows them there.
  const int pad = v.input.pad, top = v.input.pad_top;
  for (auto *o : {under, over}) {
    kit::place(o, {-pad, -top, width + 2 * pad, height + 2 * top});
  }
  lv_obj_add_flag(w.extra, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  lv_obj_refresh_ext_draw_size(w.extra);
  stand_scene(w, t);
  picture_place(w, t);
  lv_obj_invalidate(under);
  lv_obj_invalidate(over);
}

// ---- The map's picture ----
bool map_place(const Widgets &w, int &x, int &y, int &width, int &height) {
  const View *v = state_of<View>(w, Drawn::VACUUM);
  if (!v || v->plan.map.empty()) return false;
  const auto &m = v->plan.map;
  x = m.x;
  y = m.y;
  width = m.w;
  height = m.h;
  return true;
}

lv_obj_t *picture(const Widgets &w) { return w.face_state && w.drawn == Drawn::VACUUM ? w.parts[MAP] : nullptr; }
void picture_place(Widgets &w, const Tile &t) {
#if LV_USE_IMAGE
  lv_obj_t *image = picture(w);
  if (!image) return;
  const auto &m = state_of<View>(w, Drawn::VACUUM)->plan.map;
  const bool mine = !m.empty() && tile_picture::belongs(w.art_key, w.index, t.entity);
  lv_image_dsc_t *src = mine ? picture_of(w.art_key) : nullptr;
  // Until the robot's next map is here the tile keeps the one it shows of the same place.
  if (!src && mine && pictures_kept()) {
    auto *held = pictures.holder(static_cast<const lv_image_dsc_t *>(lv_image_get_src(image)));
    if (held && tile_picture::place_of(held->key) == tile_picture::place_of(w.art_key)) src = &held->image;
  }
  if (!src) {
    lv_image_set_src(image, nullptr);
    lv_obj_add_flag(image, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  if (lv_image_get_src(image) != src) lv_image_set_src(image, src);
  const int pw = src->header.w, ph = src->header.h;
  kit::place(image, {m.x + (m.w - pw) / 2, m.y + (m.h - ph) / 2, pw, ph});
  lv_obj_remove_flag(image, LV_OBJ_FLAG_HIDDEN);
  lv_obj_invalidate(image);
#else
  (void) w;
  (void) t;
#endif
}

std::string describe(const Widgets &w) {
  const View *v = state_of<View>(w, Drawn::VACUUM);
  auto *over = w.drawn == Drawn::VACUUM ? w.parts[OVER] : nullptr;
  if (!v || !over) return "";
  lv_area_t a;
  lv_obj_get_coords(over, &a);
  std::string out = v->input.face + "|";
  auto add = [&](int kind, int arg, const vt::Box &b) {
    if (b.empty()) return;
    out += std::to_string(kind) + ":" + std::to_string(arg) + "@" +
           std::to_string(a.x1 + v->input.pad + b.x + b.w / 2) + "," +
           std::to_string(a.y1 + v->input.pad_top + b.y + b.h / 2) + ";";
  };
  const auto &l = v->plan;
  add(vt::HIT_FIRST, 0, l.first);
  add(vt::HIT_SECOND, 0, l.second);
  for (const auto &r : l.rooms) add(vt::HIT_ROOM, r.index, r);
  for (const auto &r : l.routines) add(vt::HIT_ROUTINE, r.index, r);
  add(vt::HIT_MORE, 0, l.more);
  add(vt::HIT_MORE, 1, l.routines_more);
  add(vt::HIT_PILL, 0, l.pill);
  out += "|picks=";
  for (uint8_t k : v->picks) out += std::to_string(k) + ",";
  out += "|map=" + std::to_string(l.map.x) + "," + std::to_string(l.map.y) + "," + std::to_string(l.map.w) + "," +
         std::to_string(l.map.h);
  return out;
}

// ---- A tap on a part ----
bool card_tap(Widgets &w, const Tile &tile) {
  View *v = state_of<View>(w, Drawn::VACUUM);
  auto *over = w.parts[OVER];
  if (!v || !over || w.index >= model.count) return false;
  const vt::Hit h = hit_at(w, over);
  if (h.kind == vt::HIT_NONE) {
    // Beside a room or a routine a finger meant one of them: that never sends the robot off through the whole house.
    if (tile.tap != "auto" || (v->plan.rooms.empty() && v->plan.routines.empty())) return false;
    hold_card(w.index);
    return true;
  }
  const uint32_t now = esphome::millis();
  Tile &t = model.tiles[w.index];
  (void) tile;
  // The guard every key has: a second tap of one contact, drift and bounce go (touch_guard).
  if (!allowed(now, 3200 + static_cast<int>(w.index) * 8 + static_cast<int>(h.kind), t.entity)) return true;
  if (h.kind == vt::HIT_MORE) {
    hold_card(w.index);
    return true;
  }
  // The word beside the map: the card, on its rooms.
  if (h.kind == vt::HIT_PILL) {
    hold_card(w.index);
    vacuum_card::open_rooms();
    return true;
  }
  if (!fresh() || !t.available() || t.waiting(now)) return true;
  const auto *d = v->data.get();
  const auto can = can_of(t);
  switch (h.kind) {
    case vt::HIT_ROOM: vacuum_model::toggle(v->picks, static_cast<uint8_t>(h.arg)); break;
    case vt::HIT_ROUTINE:
      if (d && h.arg < static_cast<int>(d->routines.size())) action("button.press", d->routines[h.arg].entity);
      break;
    case vt::HIT_FIRST: {
      if (starting(t)) break;
      const Key k = vacuum_model::first_key(t.state, can);
      // Start with rooms picked cleans those, in the order of the taps (vacuum.clean_area, Home Assistant 2026.3+).
      if (k == Key::START && !v->picks.empty() && can.by_area && d) {
        const std::string areas = vacuum_model::areas_template(*d, v->picks);
        if (!areas.empty()) command(t, "vacuum.clean_area", "cleaning_area_id", areas);
        v->picks.clear();
      } else if (k != Key::NONE) {
        command(t, vacuum_model::service(k));
      }
      break;
    }
    case vt::HIT_SECOND: {
      const Key k = second_of(t);
      if (k != Key::NONE) command(t, vacuum_model::service(k));
      break;
    }
    default: break;
  }
  ESP_LOGI("vacuum", "tile %u: part %d (%d)", (unsigned) w.index, static_cast<int>(h.kind), h.arg);
  replan(w, t, v->input.width, v->input.height);
  lv_obj_invalidate(over);
  return true;
}

}  // namespace vacuum_face
}  // namespace runtime_tiles
#endif
